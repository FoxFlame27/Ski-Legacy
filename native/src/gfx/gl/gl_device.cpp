// OpenGL 4.1 core backend of gfx::Device (desktop: macOS caps at 4.1, so nothing newer is used: no DSA, no
// glTexStorage requirement, no compute; explicit uniform block bindings are set from the API side).
#include "gfx/gfx.h"
#include "core/log.h"
#include "engine/texcompress.h"

#include <atomic>
#include <utility>
#include <array>
#include <cstring>
#include <glad/glad.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <chrono>
#include <string>

namespace sl::gfx {

namespace {
struct GLTex { GLuint id = 0; GLenum target = GL_TEXTURE_2D; size_t bytes = 0; int tag = 0; };
struct GLRT { GLuint fbo = 0; Texture color, depth; int w = 0, h = 0; GLuint rbColor = 0, rbDepth = 0; int samples = 1; int cf = -1, df = -1; };   // (cf, df: the formats, -1 none)
// (a uniform: its name, where the name stood when it was last asked for, its place, the value it has: `have` bytes of v)
struct Uni { std::string n; const char* p = nullptr; GLint l = -1; size_t have = 0; float v[16] = {}; };
struct GLProg {
  static constexpr size_t SLOTS = 256;
  GLuint id = 0;
  std::string name;
  std::vector<Uni> unis;
  std::array<int, SLOTS> slot;   // (by the name's address: which of them)
  GLProg() { slot.fill(-1); }
};
// (a buffer: its room on the card, whether it holds 16-bit indices, and what replaceBuffer put in last: so many bytes, their sum)
struct GLBuf { GLuint id = 0; GLenum target = GL_ARRAY_BUFFER; size_t size = 0; int tag = 0; bool half = false; size_t used = 0; uint64_t sum = 0; };
// What is looked up for every draw and every picture bound, by its handle: an array. (A hash map missed the caches for each
// of them, with tens of thousands of things in it: near a millisecond a frame.)
template <class T> class ByHandle {
public:
  struct Slot { T second{}; bool on = false; };
  T& operator[](uint32_t h) { if (h >= v_.size()) v_.resize(std::max(size_t(h) + 1, v_.size() + v_.size() / 2)); v_[h].on = true; return v_[h].second; }
  Slot* find(uint32_t h) { return h < v_.size() && v_[h].on ? &v_[h] : nullptr; }
  Slot* end() { return nullptr; }
  void erase(Slot* s) { *s = Slot{}; }
  template <class F> void each(F&& f) { for (Slot& s : v_) if (s.on) f(s.second); }
private:
  std::vector<Slot> v_;
};
uint64_t sumOf(const void* data, size_t n) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  uint64_t h[4] = {0x9E3779B97F4A7C15ull ^ n, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull, 0x27D4EB2F165667C5ull};
  auto mix = [](uint64_t& a, uint64_t w) { a = (a ^ w) * 0x9FB21C651E98DF25ull; a ^= a >> 32; };
  uint64_t w;
  for (; n >= 32; n -= 32) for (int k = 0; k < 4; k++, p += 8) { std::memcpy(&w, p, 8); mix(h[k], w); }
  for (; n >= 8; n -= 8, p += 8) { std::memcpy(&w, p, 8); mix(h[0], w); }
  if (n) { w = 0; std::memcpy(&w, p, n); mix(h[1], w); }
  mix(h[0], h[1]); mix(h[2], h[3]); mix(h[0], h[2]);
  return h[0];
}

GLenum attribType(AttribType t) {
  switch (t) {
    case AttribType::Float: return GL_FLOAT;
    case AttribType::UByte: return GL_UNSIGNED_BYTE;
    case AttribType::UShort: return GL_UNSIGNED_SHORT;
    case AttribType::Short: return GL_SHORT;
    case AttribType::Byte: return GL_BYTE;
    case AttribType::Int1010102: return GL_INT_2_10_10_10_REV;
  }
  return GL_FLOAT;
}

void texFormat(TexFormat f, GLint& internal, GLenum& format, GLenum& type) {
  internal = GL_RGBA8; format = GL_RGBA; type = GL_UNSIGNED_BYTE;
  switch (f) {
    case TexFormat::RGBA8: internal = GL_RGBA8; format = GL_RGBA; type = GL_UNSIGNED_BYTE; break;
    case TexFormat::SRGBA8: internal = GL_SRGB8_ALPHA8; format = GL_RGBA; type = GL_UNSIGNED_BYTE; break;
    case TexFormat::RGBA16F: internal = GL_RGBA16F; format = GL_RGBA; type = GL_HALF_FLOAT; break;
    case TexFormat::R8: internal = GL_R8; format = GL_RED; type = GL_UNSIGNED_BYTE; break;
    case TexFormat::Depth24: internal = GL_DEPTH_COMPONENT24; format = GL_DEPTH_COMPONENT; type = GL_UNSIGNED_INT; break;
    case TexFormat::Depth32F: internal = GL_DEPTH_COMPONENT32F; format = GL_DEPTH_COMPONENT; type = GL_FLOAT; break;
    case TexFormat::R16F: internal = GL_R16F; format = GL_RED; type = GL_HALF_FLOAT; break;
    case TexFormat::RG16F: internal = GL_RG16F; format = GL_RG; type = GL_HALF_FLOAT; break;
    case TexFormat::R11G11B10F: internal = GL_R11F_G11F_B10F; format = GL_RGB; type = GL_HALF_FLOAT; break;
    case TexFormat::RG8: internal = GL_RG8; format = GL_RG; type = GL_UNSIGNED_BYTE; break;
  }
}
} // namespace

class GLDevice final : public Device {
public:
  GLDevice() {
    info_.api = "OpenGL";
    info_.renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    info_.version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    if (GLAD_GL_EXT_texture_filter_anisotropic || GLAD_GL_ARB_texture_filter_anisotropic) {
      GLfloat m = 1;
      glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &m);
      info_.maxAnisotropy = int(m);
    }
    // (Phase 7) block compression (S3TC / BC1-3, and its sRGB variants)
    GLint ne = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &ne);
    for (GLint i = 0; i < ne; i++) {
      const char* e = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)));
      if (!e) continue;
      std::string x = e;
      if (x == "GL_EXT_texture_compression_s3tc") s3tc_ = true;
      if (x == "GL_EXT_texture_sRGB" || x == "GL_EXT_texture_compression_s3tc_srgb") s3tcSrgb_ = true;
    }
    {   // (macOS core profile lists neither sRGB extension: sRGB textures are core there. Ask for the formats themselves)
      GLint nf = 0;
      glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &nf);
      std::vector<GLint> fm(size_t(std::max(nf, 1)), 0);
      if (nf > 0) glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, fm.data());
      bool d1 = false, d5 = false, s1 = false, s5 = false;
      for (GLint f : fm) { d1 = d1 || f == 0x83F0; d5 = d5 || f == 0x83F3; s1 = s1 || f == 0x8C4C; s5 = s5 || f == 0x8C4F; }
      if (d1 && d5) s3tc_ = true;
      if (s1 && s5) s3tcSrgb_ = true;
      // (Apple's GL on Metal lists the three linear S3TC formats only, yet takes the sRGB ones (core with the
      // extension since GL 2.1) and RGTC (core since 3.0): asked directly with a 4x4 block. Without this every
      // texture stayed RGBA8 on a Mac: 2.7 GB of them on an 8 GB machine)
      auto takes = [](GLenum f, int bytes) {
        static const unsigned char blk[16] = {0};
        GLuint t = 0;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D, t);
        while (glGetError() != GL_NO_ERROR) {}
        glCompressedTexImage2D(GL_TEXTURE_2D, 0, f, 4, 4, 0, bytes, blk);
        const bool ok = glGetError() == GL_NO_ERROR;
        glBindTexture(GL_TEXTURE_2D, 0);
        glDeleteTextures(1, &t);
        return ok;
      };
      if (s3tc_ && !s3tcSrgb_) s3tcSrgb_ = takes(0x8C4C, 8) && takes(0x8C4F, 16);
      rgtc_ = takes(0x8DBD, 16);
      if (std::getenv("SKI_LEGACY_GLINFO")) {
        std::string l;
        char hx[16];
        for (GLint f : fm) { std::snprintf(hx, sizeof hx, " %04x", unsigned(f)); l += hx; }
        SL_INFO("gl: %d compressed formats:%s", int(nf), l.c_str());
        l.clear();
        for (GLint i = 0; i < ne; i++) if (const char* e = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)))) { l += ' '; l += e; }
        SL_INFO("gl: extensions:%s", l.c_str());
        // (the formats tried directly: a 4x4 block of each)
        static const unsigned char blk[16] = {0};
        for (GLenum f : {0x83F0u, 0x83F3u, 0x8C4Cu, 0x8C4Fu, 0x8DBBu, 0x8DBDu, 0x8E8Cu, 0x8E8Du}) {
          GLuint t = 0;
          glGenTextures(1, &t);
          glBindTexture(GL_TEXTURE_2D, t);
          while (glGetError() != GL_NO_ERROR) {}
          const bool bc1 = f == 0x83F0u || f == 0x8C4Cu || f == 0x8DBBu;
          glCompressedTexImage2D(GL_TEXTURE_2D, 0, f, 4, 4, 0, bc1 ? 8 : 16, blk);
          SL_INFO("gl: compressed format %04x: %s", unsigned(f), glGetError() == GL_NO_ERROR ? "accepted" : "refused");
          glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
          glDeleteTextures(1, &t);
        }
      }
    }
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    GLint ms = 1, mt = 4096;
    glGetIntegerv(GL_MAX_SAMPLES, &ms);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &mt);
    info_.maxSamples = ms; info_.maxTextureSize = mt;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
  }
  ~GLDevice() override {
    vaos_.each([](Vao& v) { glDeleteVertexArrays(1, &v.id); });
    texs_.each([](GLTex& t) { glDeleteTextures(1, &t.id); });
    bufs_.each([](GLBuf& b) { glDeleteBuffers(1, &b.id); });
    for (auto& [k, p] : progs_) glDeleteProgram(p.id);
    for (auto& [k, r] : rts_) glDeleteFramebuffers(1, &r.fbo);
  }
  const DeviceInfo& info() const override { return info_; }
  uint32_t reserveId() override { return next_++; }
  void nextId(uint32_t id) override { given_ = id; }

  Buffer createBuffer(BufferUsage usage, const void* data, size_t bytes, bool dynamic) override {
    GLuint b = 0;
    glGenBuffers(1, &b);
    GLenum target = usage == BufferUsage::Index ? GL_ELEMENT_ARRAY_BUFFER : usage == BufferUsage::Uniform ? GL_UNIFORM_BUFFER : GL_ARRAY_BUFFER;
    if (target == GL_ELEMENT_ARRAY_BUFFER) noVao();
    glBindBuffer(target, b);
    glBufferData(target, GLsizeiptr(bytes), data, dynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
    glBindBuffer(target, 0);
    uint32_t h = newId();
    GLBuf& q = bufs_[h];
    q.id = b; q.target = target; q.size = bytes; q.tag = tag_;
    bufBytes_ += bytes;
    rows_[size_t(tag_)].buffers += bytes; rows_[size_t(tag_)].nBuf++;
    return Buffer{h};
  }
  Buffer createIndices(const uint32_t* idx, size_t n) override {
    uint32_t top = 0;
    for (size_t i = 0; i < n; i++) top = std::max(top, idx[i]);
    if (top >= 0xffff || !n) return createBuffer(BufferUsage::Index, idx, n * 4, false);
    std::vector<uint16_t> s(n + (n & 1), 0);
    for (size_t i = 0; i < n; i++) s[i] = uint16_t(idx[i]);
    const Buffer b = createBuffer(BufferUsage::Index, s.data(), s.size() * 2, false);
    bufs_[b.id].half = true;
    return b;
  }
  void replaceIndices(Buffer b, const uint32_t* idx, size_t n) override {
    auto it = bufs_.find(b.id);
    if (it == bufs_.end() || !n) return;
    GLBuf& q = it->second;
    std::vector<uint16_t> s;
    if (q.half) { s.assign(n + (n & 1), 0); for (size_t i = 0; i < n; i++) s[i] = uint16_t(idx[i]); }
    const size_t bytes = q.half ? s.size() * 2 : n * 4;
    bufBytes_ += bytes; bufBytes_ -= std::min(bufBytes_, q.size);
    MemRow& r = rows_[size_t(q.tag)];
    r.buffers += bytes; r.buffers -= std::min(r.buffers, q.size);
    q.size = bytes; q.used = 0; q.sum = 0;
    noVao();
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, q.id);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(bytes), q.half ? static_cast<const void*>(s.data()) : static_cast<const void*>(idx), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  }
  void updateBuffer(Buffer b, const void* data, size_t bytes, size_t offset) override {
    auto it = bufs_.find(b.id);
    if (it == bufs_.end()) return;
    GLBuf& q = it->second;
    if (q.target == GL_ELEMENT_ARRAY_BUFFER) noVao();
    q.used = 0;
    glBindBuffer(q.target, q.id);
    // (a shader's block, new with every picture: into fresh room. Written over, the picture before it had to be finished
    // first, and this thread stood and waited for it)
    if (q.target == GL_UNIFORM_BUFFER && offset == 0) glBufferData(q.target, GLsizeiptr(q.size), nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(q.target, GLintptr(offset), GLsizeiptr(bytes), data);
    glBindBuffer(q.target, 0);
  }
  void writeFresh(Buffer b, const void* data, size_t bytes, size_t offset) override {
    auto it = bufs_.find(b.id);
    if (it == bufs_.end()) return;
    GLBuf& q = it->second;
    if (q.target == GL_ELEMENT_ARRAY_BUFFER) noVao();
    q.used = 0;
    glBindBuffer(q.target, q.id);
    void* p = glMapBufferRange(q.target, GLintptr(offset), GLsizeiptr(bytes), GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (p) std::memcpy(p, data, bytes);
    if (!p || !glUnmapBuffer(q.target)) glBufferSubData(q.target, GLintptr(offset), GLsizeiptr(bytes), data);
    glBindBuffer(q.target, 0);
  }
  void replaceBuffer(Buffer b, const void* data, size_t bytes) override {
    auto it = bufs_.find(b.id);
    if (it == bufs_.end() || !bytes) return;
    GLBuf& q = it->second;
    // (the very same as it holds: the lamps and houses in view that stand where they stood in the last picture)
    const uint64_t sum = sumOf(data, bytes);
    if (q.used == bytes && q.sum == sum) return;
    q.used = bytes; q.sum = sum;
    if (q.target == GL_ELEMENT_ARRAY_BUFFER) noVao();
    // new room for it, the old one may still be read by the picture before: as much as it needs, in steps (the driver has
    // one of that size ready again); it used to ask for the most the buffer could ever hold, every time
    size_t room = 256;
    while (room < bytes) room *= 2;
    if (room != q.size) {
      bufBytes_ += room; bufBytes_ -= std::min(bufBytes_, q.size);
      MemRow& r = rows_[size_t(q.tag)];
      r.buffers += room; r.buffers -= std::min(r.buffers, q.size);
      q.size = room;
    }
    glBindBuffer(q.target, q.id);
    glBufferData(q.target, GLsizeiptr(room), nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(q.target, 0, GLsizeiptr(bytes), data);
    glBindBuffer(q.target, 0);
  }
  bool readBuffer(Buffer b, std::vector<uint8_t>& out) override {
    out.clear();
    auto it = bufs_.find(b.id);
    if (it == bufs_.end()) return false;
    out.resize(it->second.size);
    glBindBuffer(GL_COPY_READ_BUFFER, it->second.id);
    glGetBufferSubData(GL_COPY_READ_BUFFER, 0, GLsizeiptr(out.size()), out.data());
    glBindBuffer(GL_COPY_READ_BUFFER, 0);
    return true;
  }
  void destroy(Buffer b) override {
    auto it = bufs_.find(b.id);
    if (it == bufs_.end()) return;
    GLBuf& q = it->second;
    glDeleteBuffers(1, &q.id);
    bufBytes_ -= std::min(bufBytes_, q.size);
    { MemRow& r = rows_[size_t(q.tag)]; r.buffers -= std::min(r.buffers, q.size); r.nBuf--; }
    bufs_.erase(it);
  }

  void packPictures(bool on) override { pack_ = on; }
  bool packing() const override { return pack_ && supportsBC(true) && supportsBC(false); }
  Texture createTexture(const TextureDesc& d, const void* pixels) override {
    const bool srgb = d.format == TexFormat::SRGBA8;
    if (d.pack && pack_ && pixels && d.mipmaps && d.filter == Filter::Trilinear && (srgb || d.format == TexFormat::RGBA8) && d.width >= 16 && d.height >= 16 && supportsBC(srgb)) {
      std::vector<std::vector<uint8_t>> levels;
      bool bc3 = false;
      compressBC(static_cast<const uint8_t*>(pixels), d.width, d.height, levels, bc3, packThreads_);
      return createCompressedTexture(d, bc3, srgb, levels);
    }
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    GLint internal; GLenum format, type;
    texFormat(d.format, internal, format, type);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, d.width, d.height, 0, format, type, pixels);
    bool mips = d.mipmaps && d.filter == Filter::Trilinear;
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    GLint minF = d.filter == Filter::Nearest ? GL_NEAREST : mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR;
    GLint magF = d.filter == Filter::Nearest ? GL_NEAREST : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minF);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magF);
    GLint wrap = d.wrap == Wrap::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    if (mips && info_.maxAnisotropy > 1 && d.anisotropy > 1)
      glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(d.anisotropy, float(info_.maxAnisotropy)));
    if (d.depthCompare) {
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    }
    glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
    uint32_t h = newId();
    size_t bpp = d.format == TexFormat::RGBA16F ? 8 : d.format == TexFormat::R8 ? 1 : (d.format == TexFormat::R16F || d.format == TexFormat::RG8) ? 2 : 4;
    size_t bytes = size_t(d.width) * d.height * bpp * (mips ? 4 : 3) / 3;
    texs_[h] = {t, GL_TEXTURE_2D, bytes, tag_};
    texBytes_ += bytes; rows_[size_t(tag_)].textures += bytes; rows_[size_t(tag_)].nTex++;
    texLog(d, bytes, "plain");
    return Texture{h};
  }
  void updateTexture(Texture t, int w, int h, const void* rgba8) override {
    auto it = texs_.find(t.id);
    if (it == texs_.end()) return;
    glBindTexture(GL_TEXTURE_2D, it->second.id);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba8);
    glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
  }
  bool supportsBC(bool srgb) const override { return s3tc_ && (!srgb || s3tcSrgb_); }
  Texture createCompressedTexture(const TextureDesc& d, bool bc3, bool srgb, const std::vector<std::vector<uint8_t>>& levels) override {
    // GL_COMPRESSED_(SRGB_)RGB(A)_S3TC_DXT1 / DXT5 (EXT_texture_compression_s3tc, EXT_texture_sRGB)
    GLenum fmt = bc3 ? (srgb ? 0x8C4F : 0x83F3) : (srgb ? 0x8C4C : 0x83F0);
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    size_t bytes = 0;
    int w = d.width, h = d.height;
    for (size_t l = 0; l < levels.size(); l++) {
      glCompressedTexImage2D(GL_TEXTURE_2D, GLint(l), fmt, w, h, 0, GLsizei(levels[l].size()), levels[l].data());
      bytes += levels[l].size();
      w = std::max(1, w / 2); h = std::max(1, h / 2);
    }
    bool mips = levels.size() > 1;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, GLint(levels.size()) - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, d.filter == Filter::Nearest ? GL_NEAREST : mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, d.filter == Filter::Nearest ? GL_NEAREST : GL_LINEAR);
    GLint wrap = d.wrap == Wrap::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    if (mips && info_.maxAnisotropy > 1 && d.anisotropy > 1)
      glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(d.anisotropy, float(info_.maxAnisotropy)));
    glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
    uint32_t hnd = newId();
    texs_[hnd] = {t, GL_TEXTURE_2D, bytes, tag_};
    texBytes_ += bytes; rows_[size_t(tag_)].textures += bytes; rows_[size_t(tag_)].nTex++;
    texLog(d, bytes, bc3 ? "bc3" : "bc1");
    return Texture{hnd};
  }
  bool supportsRG() const override { return rgtc_; }
  Texture createCompressedTextureRG(const TextureDesc& d, const std::vector<std::vector<uint8_t>>& levels) override {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    size_t bytes = 0;
    int w = d.width, h = d.height;
    for (size_t l = 0; l < levels.size(); l++) {
      glCompressedTexImage2D(GL_TEXTURE_2D, GLint(l), 0x8DBD /* GL_COMPRESSED_RG_RGTC2 */, w, h, 0, GLsizei(levels[l].size()), levels[l].data());
      bytes += levels[l].size();
      w = std::max(1, w / 2); h = std::max(1, h / 2);
    }
    const bool mips = levels.size() > 1;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, GLint(levels.size()) - 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    const GLint wrap = d.wrap == Wrap::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    if (mips && info_.maxAnisotropy > 1 && d.anisotropy > 1)
      glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::min(d.anisotropy, float(info_.maxAnisotropy)));
    glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
    uint32_t hnd = newId();
    texs_[hnd] = {t, GL_TEXTURE_2D, bytes, tag_};
    texBytes_ += bytes; rows_[size_t(tag_)].textures += bytes; rows_[size_t(tag_)].nTex++;
    texLog(d, bytes, "bc5");
    return Texture{hnd};
  }
  void replaceCompressed(Texture t, int w, int h, int kind, bool srgb, const std::vector<std::vector<uint8_t>>& levels) override {
    auto it = texs_.find(t.id);
    if (it == texs_.end() || levels.empty()) return;
    GLTex& x = it->second;
    static const GLenum WHAT[4] = {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T};
    GLint par[4] = {GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_REPEAT, GL_REPEAT};
    GLfloat an = 1;
    glBindTexture(GL_TEXTURE_2D, x.id);
    for (int i = 0; i < 4; i++) glGetTexParameteriv(GL_TEXTURE_2D, WHAT[i], &par[i]);
    if (info_.maxAnisotropy > 1) glGetTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, &an);
    const GLenum fmt = kind == 2 ? 0x8DBD : kind == 1 ? (srgb ? 0x8C4F : 0x83F3) : (srgb ? 0x8C4C : 0x83F0);
    GLuint n = 0;
    glGenTextures(1, &n);
    glBindTexture(GL_TEXTURE_2D, n);
    size_t bytes = 0;
    for (size_t l = 0; l < levels.size(); l++) {
      glCompressedTexImage2D(GL_TEXTURE_2D, GLint(l), fmt, w, h, 0, GLsizei(levels[l].size()), levels[l].data());
      bytes += levels[l].size();
      w = std::max(1, w / 2); h = std::max(1, h / 2);
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, GLint(levels.size()) - 1);
    for (int i = 0; i < 4; i++) glTexParameteri(GL_TEXTURE_2D, WHAT[i], par[i]);
    if (info_.maxAnisotropy > 1 && an > 1) glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, an);
    glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
    for (GLuint& b : boundTex_) if (b == x.id) b = 0;
    glDeleteTextures(1, &x.id);
    texBytes_ += bytes; texBytes_ -= std::min(texBytes_, x.bytes);
    { MemRow& r = rows_[size_t(x.tag)]; r.textures += bytes; r.textures -= std::min(r.textures, x.bytes); }
    x.id = n; x.bytes = bytes;
  }
  void destroy(Texture t) override {
    auto it = texs_.find(t.id);
    if (it == texs_.end()) return;
    for (GLuint& b : boundTex_) if (b == it->second.id) b = 0;   // (GL unbinds a deleted texture; a new one may reuse the name)
    glDeleteTextures(1, &it->second.id);
    texBytes_ -= std::min(texBytes_, it->second.bytes);
    { MemRow& r = rows_[size_t(it->second.tag)]; r.textures -= std::min(r.textures, it->second.bytes); r.nTex--; }
    texs_.erase(it);
  }

  Program createProgram(const char* name, const std::string& vs, const std::string& fs) override {
    auto compile = [&](GLenum type, const std::string& src) -> GLuint {
      GLuint s = glCreateShader(type);
      const char* p = src.c_str();
      glShaderSource(s, 1, &p, nullptr);
      glCompileShader(s);
      GLint ok = 0;
      glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
      if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        SL_ERROR("shader '%s' (%s): %s", name, type == GL_VERTEX_SHADER ? "vs" : "fs", log);
        glDeleteShader(s);
        return 0;
      }
      return s;
    };
    GLuint v = compile(GL_VERTEX_SHADER, vs), f = compile(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) { badPrograms++; return Program{}; }
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
      char log[4096];
      glGetProgramInfoLog(p, sizeof log, nullptr, log);
      SL_ERROR("program '%s' link: %s", name, log); badPrograms++;
      glDeleteProgram(p);
      return Program{};
    }
    uint32_t h = newId();
    GLProg& made = progs_[h];
    made.id = p; made.name = name;
    return Program{h};
  }
  void destroy(Program p) override {
    auto it = progs_.find(p.id);
    if (it == progs_.end()) return;
    if (cur_ == &it->second) { cur_ = nullptr; curProg_ = 0; glUseProgram(0); }
    glDeleteProgram(it->second.id);
    progs_.erase(it);
  }

  VertexInput createVertexInput(const std::vector<VertexAttrib>& attribs, const std::vector<Buffer>& buffers,
                                Buffer index) override {
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    curVao_ = vao;
    for (const auto& a : attribs) {
      glBindBuffer(GL_ARRAY_BUFFER, bufs_[buffers[a.buffer].id].id);
      glEnableVertexAttribArray(a.location);
      glVertexAttribPointer(a.location, a.components, attribType(a.type), a.normalized ? GL_TRUE : GL_FALSE,
                            GLsizei(a.stride), reinterpret_cast<const void*>(uintptr_t(a.offset)));
      glVertexAttribDivisor(a.location, a.perInstance ? 1 : 0);
    }
    if (index) glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, bufs_[index.id].id);
    glBindVertexArray(0); curVao_ = 0;
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    uint32_t h = newId();
    vaos_[h] = {vao, index && bufs_[index.id].half, layoutOf(attribs)};
    return VertexInput{h};
  }
  void destroy(VertexInput v) override {
    auto it = vaos_.find(v.id);
    if (it == vaos_.end()) return;
    if (curVao_ == it->second.id) curVao_ = 0;
    glDeleteVertexArrays(1, &it->second.id);
    vaos_.erase(it);
  }

  RenderTarget createRenderTarget(int w, int h, bool withColor, TexFormat color, bool withDepth, TexFormat depth,
                                  bool depthCompare) override {
    GLRT rt;
    rt.w = w; rt.h = h; rt.cf = withColor ? int(color) : -1; rt.df = withDepth ? int(depth) : -1;
    glGenFramebuffers(1, &rt.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, rt.fbo);
    if (withColor) {
      TextureDesc d; d.width = w; d.height = h; d.format = color; d.filter = Filter::Linear; d.wrap = Wrap::Clamp; d.mipmaps = false;
      rt.color = createTexture(d, nullptr);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texs_[rt.color.id].id, 0);
    } else {
      glDrawBuffer(GL_NONE);
      glReadBuffer(GL_NONE);
    }
    if (withDepth) {
      TextureDesc d; d.width = w; d.height = h; d.format = depth; d.filter = Filter::Linear; d.wrap = Wrap::Clamp;
      d.mipmaps = false; d.depthCompare = depthCompare;
      rt.depth = createTexture(d, nullptr);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, texs_[rt.depth.id].id, 0);
    }
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) SL_ERROR("framebuffer incomplete: 0x%x", st);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    uint32_t hd = newId();
    rts_[hd] = rt;
    return RenderTarget{hd};
  }
  RenderTarget createRenderTargetMS(int w, int h, int samples, TexFormat color, TexFormat depth) override {
    GLRT rt;
    rt.w = w; rt.h = h; rt.samples = samples; rt.cf = int(color); rt.df = int(depth);
    glGenFramebuffers(1, &rt.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, rt.fbo);
    GLint ci, di; GLenum f, t;
    texFormat(color, ci, f, t);
    texFormat(depth, di, f, t);
    glGenRenderbuffers(1, &rt.rbColor);
    glBindRenderbuffer(GL_RENDERBUFFER, rt.rbColor);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GLenum(ci), w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rt.rbColor);
    glGenRenderbuffers(1, &rt.rbDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, rt.rbDepth);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GLenum(di), w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rt.rbDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (st != GL_FRAMEBUFFER_COMPLETE) SL_ERROR("multisampled framebuffer incomplete: 0x%x", st);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    size_t bytes = size_t(w) * h * size_t(samples) * ((color == TexFormat::RGBA16F ? 8 : 4) + 4);
    const uint32_t hd = newId();
    rtBytes_[hd] = bytes;
    texBytes_ += bytes; msBytes_ += bytes;
    rts_[hd] = rt;
    return RenderTarget{hd};
  }
  void resolve(RenderTarget src, RenderTarget dst, int w, int h, bool color, bool depth) override {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, src ? rts_[src.id].fbo : 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, dst ? rts_[dst.id].fbo : 0);
    if (color) glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (depth) glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }
  void generateMipmaps(Texture t) override {
    auto it = texs_.find(t.id);
    if (it == texs_.end()) return;
    glBindTexture(GL_TEXTURE_2D, it->second.id);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
  }
  void setSampling(Texture t, Filter f, Wrap w, float aniso) override {
    auto it = texs_.find(t.id);
    if (it == texs_.end()) return;
    glBindTexture(GL_TEXTURE_2D, it->second.id);
    GLint minF = f == Filter::Nearest ? GL_NEAREST : f == Filter::Trilinear ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minF);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, f == Filter::Nearest ? GL_NEAREST : GL_LINEAR);
    GLint wr = w == Wrap::Repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wr);
    if (info_.maxAnisotropy > 1)
      glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, std::max(1.f, std::min(aniso, float(info_.maxAnisotropy))));
    glBindTexture(GL_TEXTURE_2D, 0); boundTex_[active_] = 0;
  }
  void setViewport(int x, int y, int w, int h, bool scissor) override {
    glViewport(x, y, w, h);
    if (scissor) { glEnable(GL_SCISSOR_TEST); glScissor(x, y, w, h); } else glDisable(GL_SCISSOR_TEST);
  }
  void setScissor(int x, int y, int w, int h) override {
    if (w > 0 && h > 0) { glEnable(GL_SCISSOR_TEST); glScissor(x, y, w, h); } else glDisable(GL_SCISSOR_TEST);
  }
  Texture renderTargetColor(RenderTarget rt) const override { auto it = rts_.find(rt.id); return it == rts_.end() ? Texture{} : it->second.color; }
  Texture renderTargetDepth(RenderTarget rt) const override { auto it = rts_.find(rt.id); return it == rts_.end() ? Texture{} : it->second.depth; }
  void destroy(RenderTarget rt) override {
    auto it = rts_.find(rt.id);
    if (it == rts_.end()) return;
    destroy(it->second.color);
    destroy(it->second.depth);
    if (it->second.rbColor) glDeleteRenderbuffers(1, &it->second.rbColor);
    if (it->second.rbDepth) glDeleteRenderbuffers(1, &it->second.rbDepth);
    if (auto b = rtBytes_.find(rt.id); b != rtBytes_.end()) { texBytes_ -= std::min(texBytes_, b->second); msBytes_ -= std::min(msBytes_, b->second); rtBytes_.erase(b); }
    glDeleteFramebuffers(1, &it->second.fbo);
    rts_.erase(it);
  }

  void bindRenderTarget(RenderTarget rt, int w, int h) override {
    glBindFramebuffer(GL_FRAMEBUFFER, rt ? rts_[rt.id].fbo : 0);
    into_ = rt.id;
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
  }
  void clear(float r, float g, float b, float a, bool color, bool depth) override {
    GLbitfield m = 0;
    if (color) { glClearColor(r, g, b, a); glColorMask(1, 1, 1, 1); m |= GL_COLOR_BUFFER_BIT; state_.colorWrite = true; }
    if (depth) { glDepthMask(GL_TRUE); glClearDepth(1.0); m |= GL_DEPTH_BUFFER_BIT; state_.depthWrite = true; }
    glClear(m);
  }
  // (only what changed reaches the driver: a few thousand draws a frame each set the whole state, and every call is
  // a pipeline-state lookup in the GL-on-Metal layer)
  void setPipeline(const PipelineState& s) override {
    const bool all = !pipeValid_;
    const PipelineState& o = state_;
    if (all || s.depth != o.depth) {
      if (s.depth == DepthTest::Off) glDisable(GL_DEPTH_TEST);
      else { glEnable(GL_DEPTH_TEST); glDepthFunc(s.depth == DepthTest::Less ? GL_LESS : s.depth == DepthTest::Equal ? GL_EQUAL : GL_LEQUAL); }
    }
    if (all || s.depthWrite != o.depthWrite) glDepthMask(s.depthWrite ? GL_TRUE : GL_FALSE);
    if (all || s.cull != o.cull) {
      if (s.cull == Cull::None) glDisable(GL_CULL_FACE);
      else { glEnable(GL_CULL_FACE); glCullFace(s.cull == Cull::Back ? GL_BACK : GL_FRONT); }
    }
    if (all || s.blend != o.blend) {
      switch (s.blend) {
        case Blend::Opaque: glDisable(GL_BLEND); break;
        case Blend::Alpha: glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); break;
        case Blend::Additive: glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); break;
        case Blend::Max: glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); break;
        case Blend::Multiply: glEnable(GL_BLEND); glBlendFunc(GL_ZERO, GL_SRC_COLOR); break;
        case Blend::Premul: glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
      }
      glBlendEquation(s.blend == Blend::Max ? GL_MAX : GL_FUNC_ADD);
    }
    if (all || s.alphaToCoverage != o.alphaToCoverage) { if (s.alphaToCoverage) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE); else glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); }
    if (all || s.colorWrite != o.colorWrite) {
      GLboolean cw = s.colorWrite ? GL_TRUE : GL_FALSE;
      glColorMask(cw, cw, cw, cw);
    }
    if (all || s.depthBiasFactor != o.depthBiasFactor || s.depthBiasUnits != o.depthBiasUnits) {
      if (s.depthBiasFactor != 0 || s.depthBiasUnits != 0) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(s.depthBiasFactor, s.depthBiasUnits);
      } else glDisable(GL_POLYGON_OFFSET_FILL);
    }
    state_ = s;
    pipeValid_ = true;
  }
  void useProgram(Program p) override {
    cur_ = p.id ? &progs_[p.id] : nullptr;
    const GLuint id = cur_ ? cur_->id : 0;
    if (id == curProg_) return;
    curProg_ = id;
    glUseProgram(id);
  }
  void bindDepthRaw(int unit, Texture t) override {
    if (unit < 0 || unit >= MAX_UNITS) return;
    if (!rawSampler_) {
      glGenSamplers(1, &rawSampler_);
      glSamplerParameteri(rawSampler_, GL_TEXTURE_COMPARE_MODE, GL_NONE);
      glSamplerParameteri(rawSampler_, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glSamplerParameteri(rawSampler_, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glSamplerParameteri(rawSampler_, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glSamplerParameteri(rawSampler_, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    bindTexture(unit, t);
    if (!(rawUnits_ & (1u << unit))) { glBindSampler(GLuint(unit), rawSampler_); rawUnits_ |= 1u << unit; }
  }
  void bindTexture(int unit, Texture t) override {
    if (unit >= 0 && unit < MAX_UNITS && (rawUnits_ & (1u << unit))) { glBindSampler(GLuint(unit), 0); rawUnits_ &= ~(1u << unit); }
    auto it = texs_.find(t.id);
    const GLuint id = it == texs_.end() ? 0 : it->second.id;
    if (unit >= 0 && unit < MAX_UNITS && boundTex_[unit] == id && id != 0) return;
    if (active_ != unit) { glActiveTexture(GL_TEXTURE0 + GLenum(unit)); active_ = unit; }
    glBindTexture(GL_TEXTURE_2D, id);
    if (unit >= 0 && unit < MAX_UNITS) boundTex_[unit] = id;
  }
  void bindUniformBuffer(int binding, Buffer b) override { glBindBufferBase(GL_UNIFORM_BUFFER, binding, bufs_[b.id].id); }

  // (a value the program has already is not sent again: a driver takes every one as a change, and gives the next draw a
  // fresh copy of all of them)
  void setInt(const char* n, int v) override { Uni* u = uni(n); if (u && !same(*u, &v, sizeof v)) glUniform1i(u->l, v); }
  void setFloat(const char* n, float v) override { Uni* u = uni(n); if (u && !same(*u, &v, sizeof v)) glUniform1f(u->l, v); }
  void setVec2(const char* n, const float* v) override { Uni* u = uni(n); if (u && !same(*u, v, 8)) glUniform2fv(u->l, 1, v); }
  void setVec3(const char* n, const float* v) override { Uni* u = uni(n); if (u && !same(*u, v, 12)) glUniform3fv(u->l, 1, v); }
  void setVec4(const char* n, const float* v) override { Uni* u = uni(n); if (u && !same(*u, v, 16)) glUniform4fv(u->l, 1, v); }
  void setMat4(const char* n, const float* m, int count) override {
    Uni* u = uni(n);
    if (!u) return;
    if (count == 1) { if (same(*u, m, 64)) return; }
    else u->have = 0;
    glUniformMatrix4fv(u->l, count, GL_FALSE, m);
  }
  void noteWays(bool on) override { noting_ = on; }
  std::string ways() const override { std::vector<std::string> w = ways_; std::sort(w.begin(), w.end()); std::string s; for (auto& l : w) s += l + "\n"; return s; }
  bool warm(const char* list, size_t& at, double seconds) override {
    const auto t0 = std::chrono::steady_clock::now();
    if (!warmBuf_) {
      const std::vector<uint8_t> none(4096, 0);
      glGenBuffers(1, &warmBuf_); glBindBuffer(GL_ARRAY_BUFFER, warmBuf_); glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(none.size()), none.data(), GL_STATIC_DRAW); glBindBuffer(GL_ARRAY_BUFFER, 0);
      noVao();
      glGenBuffers(1, &warmIdx_); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, warmIdx_); glBufferData(GL_ELEMENT_ARRAY_BUFFER, 64, none.data(), GL_STATIC_DRAW); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    }
    bool more = false;
    const char* p = list + std::min(at, std::strlen(list));
    while (*p) {
      const char* e = std::strchr(p, '\n');
      if (!e) e = p + std::strlen(p);
      const std::string l(p, e);
      p = *e ? e + 1 : e;
      const size_t a = l.find('|'), b = a == std::string::npos ? a : l.find('|', a + 1), c = b == std::string::npos ? b : l.find('|', b + 1);
      if (c == std::string::npos) continue;
      GLuint prog = 0;
      for (auto& [h, g] : progs_) if (g.name.size() == a && l.compare(0, a, g.name) == 0) prog = g.id;
      int cf = -1, df = -1, ms = 0, st = 0;
      if (!prog || std::sscanf(l.c_str() + b + 1, "%d %d %d|%d", &cf, &df, &ms, &st) != 4) continue;
      GLuint fbo = 0; bool there = cf == -2, isMs = false;
      for (auto& [h, r] : rts_) if (r.cf == cf && r.df == df && (!there || (r.samples > 1) == (ms != 0))) { fbo = r.fbo; isMs = r.samples > 1; there = true; }
      if (!there) continue;
      GLuint vao = 0;
      glGenVertexArrays(1, &vao); glBindVertexArray(vao);
      glBindBuffer(GL_ARRAY_BUFFER, warmBuf_);
      const std::string lay = l.substr(a + 1, b - a - 1);
      for (size_t q = 0; q < lay.size();) {
        unsigned loc = 0, buf = 0, off = 0, stride = 0; int n = 0, ty = 0, norm = 0, inst = 0;
        const size_t s = lay.find(';', q);
        if (std::sscanf(lay.c_str() + q, "%u %u %d %d %d %u %u %d", &loc, &buf, &n, &ty, &norm, &off, &stride, &inst) == 8) {
          glEnableVertexAttribArray(loc);
          glVertexAttribPointer(loc, n, attribType(AttribType(ty)), norm ? GL_TRUE : GL_FALSE, GLsizei(stride), reinterpret_cast<const void*>(uintptr_t(off)));
          glVertexAttribDivisor(loc, inst ? 1 : 0);
        }
        if (s == std::string::npos) break;
        q = s + 1;
      }
      glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, warmIdx_);
      glBindFramebuffer(GL_FRAMEBUFFER, fbo);
      glViewport(0, 0, 4, 4); glEnable(GL_SCISSOR_TEST); glScissor(0, 0, 1, 1);
      PipelineState ps; ps.depth = DepthTest::Off; ps.depthWrite = false; ps.cull = Cull::None;
      ps.blend = Blend(st & 15); ps.colorWrite = (st & 16) != 0; ps.alphaToCoverage = (st & 32) != 0 && isMs;
      pipeValid_ = false; setPipeline(ps);
      glUseProgram(prog);
      if (st & 64) glDrawElements(GL_TRIANGLES, 3, GL_UNSIGNED_SHORT, nullptr); else glDrawArrays(GL_TRIANGLES, 0, 3);
      glBindVertexArray(0);
      glDeleteVertexArrays(1, &vao);
      if (std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() > seconds && *p) { more = true; break; }
    }
    at = size_t(p - list);
    glFlush();
    while (glGetError() != GL_NO_ERROR) {}   // (a way this quality has no use for)
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0); into_ = 0;
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glUseProgram(0); cur_ = nullptr; curProg_ = 0; curVao_ = 0; pipeValid_ = false;
    return !more;
  }
  void setUniformBlock(const char* n, int binding) override {
    if (!cur_) return;
    GLuint idx = glGetUniformBlockIndex(cur_->id, n);
    if (idx != GL_INVALID_INDEX) glUniformBlockBinding(cur_->id, idx, GLuint(binding));
  }

  void draw(VertexInput v, uint32_t count, uint32_t first) override {
    bindVao(vaos_[v.id].id);
    if (noting_) note(vaos_[v.id].layout, false);
    glDrawArrays(GL_TRIANGLES, GLint(first), GLsizei(count));
    draws_++;
    tris_ += count / 3;
  }
  void drawIndexed(VertexInput v, IndexType t, uint32_t count, uint32_t first, uint32_t instances) override {
    const Vao vao = vaos_[v.id];
    bindVao(vao.id);
    if (noting_) note(vao.layout, true);
    const bool half = t == IndexType::U16 || vao.half;
    const GLenum it = half ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
    const void* off = reinterpret_cast<const void*>(uintptr_t(first) * (half ? 2 : 4));
    if (instances == 1) glDrawElements(GL_TRIANGLES, GLsizei(count), it, off);
    else glDrawElementsInstanced(GL_TRIANGLES, GLsizei(count), it, off, GLsizei(instances));
    draws_++;
    tris_ += uint64_t(count / 3) * instances;
  }
  void drawIndexedMulti(VertexInput v, const MultiDraw* d, uint32_t n) override {
    if (!n) return;
    const Vao vao = vaos_[v.id];
    bindVao(vao.id);
    if (noting_) note(vao.layout, true);
    mCount_.resize(n); mAt_.resize(n); mBase_.resize(n);
    for (uint32_t i = 0; i < n; i++) {
      mCount_[i] = GLsizei(d[i].count); mAt_[i] = reinterpret_cast<const void*>(uintptr_t(d[i].first) * (vao.half ? 2 : 4)); mBase_[i] = GLint(d[i].base);
      tris_ += d[i].count / 3;
    }
    glMultiDrawElementsBaseVertex(GL_TRIANGLES, mCount_.data(), vao.half ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT, mAt_.data(), GLsizei(n), mBase_.data());
    draws_++;
  }
  void readPixels(int w, int h, std::vector<uint8_t>& rgba) override {
    rgba.resize(size_t(w) * h * 4);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  }
  uint32_t drawCallsThisFrame() const override { return draws_; }
  void resetFrameStats() override { draws_ = 0; tris_ = 0; }
  uint64_t trianglesThisFrame() const override { return tris_; }
  size_t textureBytes() const override { return texBytes_; }
  size_t bufferBytes() const override { return bufBytes_; }
  void gpuTiming(bool on) override { timing_ = on; }
  uint64_t mark() override {
    if (!glFenceSync || !glClientWaitSync || !glDeleteSync) return 0;
    return uint64_t(uintptr_t(glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0)));
  }
  bool passed(uint64_t m, double seconds) override {
    if (!m) return true;
    GLsync s = reinterpret_cast<GLsync>(uintptr_t(m));
    const GLenum r = glClientWaitSync(s, seconds > 0 ? GL_SYNC_FLUSH_COMMANDS_BIT : 0, GLuint64(std::max(0.0, seconds) * 1e9));
    if (r == GL_TIMEOUT_EXPIRED) return false;
    glDeleteSync(s);
    return true;
  }
  void gpuPass(const char* name) override {
    if (!timing_) return;
    if (inPass_) { glEndQuery(GL_TIME_ELAPSED); inPass_ = false; }
    if (!name) {   // (the frame's end: the results of the frame three before, the ring moves on)
      passFrame_++;
      const int slot = passFrame_ % RING;
      double total = 0;
      for (GpuPass& p : passes_) {
        if (!p.pending[slot]) continue;
        GLuint64 ns = 0;
        glGetQueryObjectui64v(p.q[slot], GL_QUERY_RESULT, &ns);
        p.pending[slot] = false;
        const double ms = double(ns) / 1e6;
        p.sum += ms; p.max = std::max(p.max, ms); p.n++;
        total += ms;
      }
      gpuLast_ = total;
      return;
    }
    GpuPass* p = nullptr;
    for (GpuPass& q : passes_) if (q.name == name) { p = &q; break; }
    if (!p) { passes_.push_back(GpuPass{}); p = &passes_.back(); p->name = name; glGenQueries(RING, p->q); }
    const int slot = passFrame_ % RING;
    if (p->pending[slot]) return;   // (a pass named twice in a frame: the first one counts)
    glBeginQuery(GL_TIME_ELAPSED, p->q[slot]);
    p->pending[slot] = true;
    inPass_ = true;
  }
  void occlusionBegin(int slot) override {
    if (!occ_[0]) glGenQueries(8, occ_);
    glBeginQuery(GL_ANY_SAMPLES_PASSED, occ_[slot & 7]);
  }
  void occlusionEnd() override { glEndQuery(GL_ANY_SAMPLES_PASSED); }
  int occlusionResult(int slot) override {
    if (!occ_[0]) return -1;
    GLuint ready = 0, any = 0;
    glGetQueryObjectuiv(occ_[slot & 7], GL_QUERY_RESULT_AVAILABLE, &ready);
    if (!ready) return -1;
    glGetQueryObjectuiv(occ_[slot & 7], GL_QUERY_RESULT, &any);
    return any ? 1 : 0;
  }
  std::vector<GpuTime> gpuTimes() const override {
    std::vector<GpuTime> r;
    for (const GpuPass& p : passes_) r.push_back(GpuTime{p.name, p.n ? p.sum / p.n : 0.0, p.max, p.n});
    return r;
  }
  double gpuLastFrameMs() const override { return gpuLast_; }
  std::string memTag(const std::string& tag) override {
    std::string prev = rows_[size_t(tag_)].tag;
    for (size_t i = 0; i < rows_.size(); i++) if (rows_[i].tag == tag) { tag_ = int(i); return prev; }
    rows_.push_back(MemRow{tag, 0, 0, 0, 0});
    tag_ = int(rows_.size()) - 1;
    return prev;
  }
  std::vector<MemRow> memByTag() const override {
    std::vector<MemRow> r = rows_;
    r.push_back(MemRow{"(multisampled render buffers)", msBytes_, 0, 0, 0});
    return r;
  }

private:
  // (debug: SKI_LEGACY_TEXLOG=<MB>: every picture of at least that size, and whose it is)
  void texLog(const TextureDesc& d, size_t bytes, const char* kind) {
    static const char* e = std::getenv("SKI_LEGACY_TEXLOG");
    if (e && double(bytes) >= std::atof(e) * 1048576) SL_INFO("[tex] %.2f MB %d x %d %s, %s", double(bytes) / 1048576, d.width, d.height, kind, rows_[size_t(tag_)].tag.c_str());
  }
  void bindVao(GLuint vao) { if (vao != curVao_) { glBindVertexArray(vao); curVao_ = vao; } }
  void noVao() { glBindVertexArray(0); curVao_ = 0; }   // (binding an index buffer would change the vertex input in use)
  // a uniform of the program in use: found by its name's address, no string built or hashed per uniform per draw (the
  // name compared as well: a caller may format several names into one buffer). nullptr: the program has none of that name
  Uni* uni(const char* n) {
    if (!cur_) return nullptr;
    const size_t slot = ((reinterpret_cast<uintptr_t>(n) >> 1) ^ (reinterpret_cast<uintptr_t>(n) >> 8)) & (GLProg::SLOTS - 1);
    int& at = cur_->slot[slot];
    if (at >= 0 && cur_->unis[size_t(at)].p == n && cur_->unis[size_t(at)].n == n) return cur_->unis[size_t(at)].l >= 0 ? &cur_->unis[size_t(at)] : nullptr;
    int k = -1;
    for (size_t i = 0; i < cur_->unis.size() && k < 0; i++) if (cur_->unis[i].n == n) k = int(i);
    if (k < 0) { k = int(cur_->unis.size()); Uni u; u.n = n; u.l = glGetUniformLocation(cur_->id, n); cur_->unis.push_back(std::move(u)); }
    Uni& u = cur_->unis[size_t(k)];
    u.p = n; at = k;
    return u.l >= 0 ? &u : nullptr;
  }
  static bool same(Uni& u, const void* v, size_t bytes) {
    if (u.have == bytes && std::memcmp(u.v, v, bytes) == 0) return true;
    std::memcpy(u.v, v, bytes); u.have = bytes;
    return false;
  }

  // ---- (Device::warm) a way of drawing: "program|layout of the points|picture drawn into|state"
  std::vector<std::string> layouts_{std::string()};   // (each "location buffer components type normalised offset stride instanced;...")
  uint32_t into_ = 0;
  bool noting_ = false;
  std::vector<std::string> ways_;
  std::unordered_set<uint64_t> wayKeys_;
  GLuint warmBuf_ = 0, warmIdx_ = 0;
  uint16_t layoutOf(const std::vector<VertexAttrib>& at) {
    std::string s;
    char b[80];
    for (const auto& a : at) { std::snprintf(b, sizeof b, "%u %u %d %d %d %u %u %d;", a.location, a.buffer, a.components, int(a.type), int(a.normalized), a.offset, a.stride, int(a.perInstance)); s += b; }
    for (size_t i = 0; i < layouts_.size(); i++) if (layouts_[i] == s) return uint16_t(i);
    layouts_.push_back(s);
    return uint16_t(layouts_.size() - 1);
  }
  void note(uint16_t layout, bool indexed) {
    if (!cur_) return;
    const GLRT* rt = nullptr;
    if (into_) if (auto it = rts_.find(into_); it != rts_.end()) rt = &it->second;
    const int cf = rt ? rt->cf : -2, df = rt ? rt->df : -2, ms = rt && rt->samples > 1;
    const int st = int(state_.blend) | int(state_.colorWrite) << 4 | int(state_.alphaToCoverage) << 5 | int(indexed) << 6;
    const uint64_t key = uint64_t(cur_->id) << 40 | uint64_t(layout) << 24 | uint64_t((cf + 3) & 15) << 20 | uint64_t((df + 3) & 15) << 16 | uint64_t(ms) << 15 | uint64_t(st);
    if (!wayKeys_.insert(key).second) return;
    char b[64];
    std::snprintf(b, sizeof b, "|%d %d %d|%d", cf, df, ms, st);
    ways_.push_back(cur_->name + "|" + layouts_[layout] + b);
  }

  DeviceInfo info_;
  std::atomic<uint32_t> next_{1};   // (numbers are kept for worker threads too: gfx/defer_device)
  uint32_t given_ = 0;
  uint32_t newId() { return given_ ? std::exchange(given_, 0u) : next_++; }
  struct Vao { GLuint id = 0; bool half = false; uint16_t layout = 0; };   // (half: its indices are 16-bit, createIndices)
  ByHandle<GLBuf> bufs_;
  ByHandle<Vao> vaos_;
  ByHandle<GLTex> texs_;
  std::unordered_map<uint32_t, GLProg> progs_;
  std::unordered_map<uint32_t, GLRT> rts_;
  std::unordered_map<uint32_t, size_t> rtBytes_;
  GLProg* cur_ = nullptr;
  PipelineState state_;
  bool pipeValid_ = false;
  enum { MAX_UNITS = 32 };
  GLuint boundTex_[MAX_UNITS] = {0};
  GLuint rawSampler_ = 0;
  uint32_t rawUnits_ = 0;   // (units read through rawSampler_)
  int active_ = 0;
  GLuint curProg_ = 0, curVao_ = 0;
  uint32_t draws_ = 0;
  uint64_t tris_ = 0;
  size_t texBytes_ = 0, bufBytes_ = 0, msBytes_ = 0;
  std::vector<MemRow> rows_{MemRow{"(untagged)", 0, 0, 0, 0}};
  int tag_ = 0;
  std::vector<GLsizei> mCount_;   // (drawIndexedMulti's lists)
  std::vector<const void*> mAt_;
  std::vector<GLint> mBase_;
  enum { RING = 4 };
  struct GpuPass { std::string name; GLuint q[RING] = {0, 0, 0, 0}; bool pending[RING] = {false, false, false, false}; double sum = 0, max = 0; int n = 0; };
  std::vector<GpuPass> passes_;
  bool timing_ = false, inPass_ = false;
  GLuint occ_[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  int passFrame_ = 0;
  double gpuLast_ = 0;
public:
  bool s3tc_ = false, s3tcSrgb_ = false, rgtc_ = false;
  bool pack_ = false;   // (packPictures)
  int packThreads_ = std::clamp(int(std::thread::hardware_concurrency()), 2, 8);
};

std::unique_ptr<Device> createGLDevice(GetProc loader) {
  if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(loader))) {
    SL_ERROR("could not load OpenGL functions");
    return nullptr;
  }
  if (GLVersion.major < 4) { SL_ERROR("only OpenGL %d.%d here", GLVersion.major, GLVersion.minor); return nullptr; }   // (no driver: Windows' own 1.1)
  if (!GLAD_GL_VERSION_4_1) SL_WARN("OpenGL 4.1 not reported; continuing (%d.%d)", GLVersion.major, GLVersion.minor);
  return std::make_unique<GLDevice>();
}

} // namespace sl::gfx
