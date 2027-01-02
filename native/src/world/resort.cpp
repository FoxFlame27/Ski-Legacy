#include "world/rail_sweep.h"
#include "world/viaducts.h"
#include "world/resort.h"
#include <set>
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/shadow_shell.h"
#include "engine/mesh_kit.h"
#include "engine/texcompress.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "world/gondola_station.h"
#include "world/house_windows.h"
#include "world/transport.h"
#include "world/village_ends.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <zstd.h>

namespace sl {

namespace {
constexpr double PROP_CELL = 512;
constexpr uint8_t OFF = 250, DOWN = 251;   // (a prop's band: too far to draw / knocked over)

// base64 + zlib (the cobble texture's alpha plane): inflate is done with a tiny stored/fixed/dynamic decoder
std::vector<uint8_t> b64(const std::string& s) {
  std::vector<uint8_t> out;
  int val = 0, bits = -8;
  for (char c : s) {
    int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (d < 0) continue;
    val = (val << 6) + d; bits += 6;
    if (bits >= 0) { out.push_back(uint8_t((val >> bits) & 0xff)); bits -= 8; }
  }
  return out;
}
// minimal zlib inflate (RFC 1950/1951)
struct Inflate {
  const uint8_t* p; size_t n, pos = 0; uint32_t bitbuf = 0; int bitcnt = 0;
  std::vector<uint8_t> out;
  int bit() { if (!bitcnt) { if (pos >= n) return 0; bitbuf = p[pos++]; bitcnt = 8; } int b = bitbuf & 1; bitbuf >>= 1; bitcnt--; return b; }
  int bits(int k) { int v = 0; for (int i = 0; i < k; i++) v |= bit() << i; return v; }
  struct Huff { std::vector<int> count, sym; };
  static Huff build(const int* len, int n) {
    Huff h; h.count.assign(16, 0); h.sym.assign(size_t(n), 0);
    for (int i = 0; i < n; i++) h.count[size_t(len[i])]++;
    h.count[0] = 0;
    std::vector<int> offs(16, 0);
    for (int i = 1; i < 16; i++) offs[size_t(i)] = offs[size_t(i) - 1] + h.count[size_t(i) - 1];
    for (int i = 0; i < n; i++) if (len[i]) h.sym[size_t(offs[size_t(len[i])]++)] = i;
    return h;
  }
  int decode(const Huff& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
      code |= bit();
      int count = h.count[size_t(len)];
      if (code - count < first) return h.sym[size_t(index + (code - first))];
      index += count; first += count; first <<= 1; code <<= 1;
    }
    return -1;
  }
  bool codes(const Huff& lit, const Huff& dist) {
    static const int lbase[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int lext[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const int dbase[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const int dext[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
      int s = decode(lit);
      if (s < 0) return false;
      if (s < 256) out.push_back(uint8_t(s));
      else if (s == 256) return true;
      else {
        s -= 257;
        if (s >= 29) return false;
        int len = lbase[s] + bits(lext[s]);
        int ds = decode(dist);
        if (ds < 0 || ds >= 30) return false;
        size_t d = size_t(dbase[ds] + bits(dext[ds]));
        if (d > out.size()) return false;
        for (int i = 0; i < len; i++) out.push_back(out[out.size() - d]);
      }
    }
  }
  bool run() {
    pos = 2;   // zlib header
    int last;
    do {
      last = bit();
      int type = bits(2);
      if (type == 0) {
        bitcnt = 0;
        if (pos + 4 > n) return false;
        int len = p[pos] | (p[pos + 1] << 8);
        pos += 4;
        for (int i = 0; i < len && pos < n; i++) out.push_back(p[pos++]);
      } else if (type == 1) {
        int l[288 + 30];
        for (int i = 0; i < 144; i++) l[i] = 8;
        for (int i = 144; i < 256; i++) l[i] = 9;
        for (int i = 256; i < 280; i++) l[i] = 7;
        for (int i = 280; i < 288; i++) l[i] = 8;
        for (int i = 0; i < 30; i++) l[288 + i] = 5;
        if (!codes(build(l, 288), build(l + 288, 30))) return false;
      } else if (type == 2) {
        int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
        static const int order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        int lengths[320] = {0};
        for (int i = 0; i < ncode; i++) lengths[order[i]] = bits(3);
        Huff lencode = build(lengths, 19);
        int idx = 0;
        while (idx < nlen + ndist) {
          int sym = decode(lencode);
          if (sym < 0) return false;
          if (sym < 16) lengths[idx++] = sym;
          else {
            int len = 0, rep;
            if (sym == 16) { if (!idx) return false; len = lengths[idx - 1]; rep = 3 + bits(2); }
            else if (sym == 17) rep = 3 + bits(3);
            else rep = 11 + bits(7);
            while (rep-- && idx < nlen + ndist) lengths[idx++] = len;
          }
        }
        if (!codes(build(lengths, nlen), build(lengths + nlen, ndist))) return false;
      } else return false;
    } while (!last);
    return true;
  }
};

gfx::Texture replayCanvas(gfx::Device& dev, const nlohmann::json& c, const FontSet& fonts, int cap, bool compress) {
  Canvas2D g(c.value("w", 300), c.value("h", 150), &fonts);
  auto F = [](const nlohmann::json& a, size_t i, float d = 0) { return i < a.size() && a[i].is_number() ? a[i].get<float>() : d; };
  // (a canvas recorded `exact` (the trail map on the village's notice board) is replayed with the rest of the canvas
  // API it uses: line caps, dashes, putImageData's pixels and the fonts it names, as the browser draws them)
  const bool exact = c.value("exact", false);
  const bool grad = c.value("grad", false);
  bool masked = false;
  // (the rooms' signs and tags are set in Georgia / a hand: the platform's serif; a board outdoors painted in Georgia
  // (village.js makeSign: SKI SHOP, the hotels' names): its serif too, the other faces as before)
  const bool serif = c.value("serif", false);
  g.systemFonts(exact || grad || serif, !(exact || grad));
  for (auto& op : c["ops"]) {
    if (!op.is_array() || op.empty()) continue;
    const std::string n = op[0].get<std::string>();
    // (a compositing mask, destination-in / -out: the Autohaus yard's faded sides, a tag's punched hole. Canvas2D
    // only paints source-over: what is drawn under another mode is left out, not painted over the whole canvas in the
    // last fill colour, which turned the yard in front of the Autohaus yellow)
    if (masked && n != "set" && n != "save" && n != "restore") continue;
    if (n == "set") {
      const std::string k = op[1].get<std::string>();
      const auto& v = op[2];
      if (k == "globalCompositeOperation" && v.is_string()) masked = v.get<std::string>() != "source-over";
      if (k == "fillStyle" && v.is_string()) g.fillStyle(v.get<std::string>());
      else if (k == "fillStyle" && grad && v.is_object() && v.contains("s") && v["s"].is_array() && !v["s"].empty()) {
        // (a gradient, the rooms' canvases: the paper tags, the signs' fields, the vignettes)
        std::vector<std::pair<float, vec4>> stops;
        for (auto& q : v["s"]) if (q.is_array() && q.size() >= 2 && q[0].is_number() && q[1].is_string()) stops.push_back({q[0].get<float>(), Canvas2D::parseColor(q[1].get<std::string>())});
        const auto& A = v["a"];
        const bool radial = v.value("g", std::string()) == "radial";
        if (!stops.empty() && A.is_array() && A.size() >= (radial ? 6u : 4u)) {
          if (radial) g.fillGradient(true, F(A, 0), F(A, 1), F(A, 2), F(A, 3), F(A, 4), F(A, 5), std::move(stops));
          else g.fillGradient(false, F(A, 0), F(A, 1), 0, F(A, 2), F(A, 3), 1, std::move(stops));
        }
      }
      else if (k == "strokeStyle" && v.is_string()) g.strokeStyle(v.get<std::string>());
      else if (k == "lineWidth" && v.is_number()) g.lineWidth(v.get<float>());
      else if (k == "globalAlpha" && v.is_number()) g.globalAlpha(v.get<float>());
      else if (k == "font" && v.is_string()) g.font(v.get<std::string>());
      else if (k == "textAlign" && v.is_string()) g.textAlign(v.get<std::string>());
      else if (k == "letterSpacing" && v.is_string() && grad) g.letterSpacing(float(std::atof(v.get<std::string>().c_str())));
      else if (k == "textBaseline" && v.is_string()) g.textBaseline(v.get<std::string>());
      else if (k == "lineCap" && v.is_string() && exact) g.lineCap(v.get<std::string>());
    } else if (n == "setLineDash" && exact && op.size() >= 2 && op[1].is_array()) {
      std::vector<float> d;
      for (auto& x : op[1]) if (x.is_number()) d.push_back(x.get<float>());
      g.setLineDash(std::move(d));
    } else if (n == "fillRect") g.fillRect(F(op, 1), F(op, 2), F(op, 3), F(op, 4));
    else if (n == "strokeRect") g.strokeRect(F(op, 1), F(op, 2), F(op, 3), F(op, 4));
    else if (n == "clearRect") g.clearRect(F(op, 1), F(op, 2), F(op, 3), F(op, 4));
    else if (n == "fillText" && op.size() >= 4) g.fillText(op[1].is_string() ? op[1].get<std::string>() : op[1].dump(), F(op, 2), F(op, 3));
    else if (n == "beginPath") g.beginPath();
    else if (n == "closePath") g.closePath();
    else if (n == "moveTo") g.moveTo(F(op, 1), F(op, 2));
    else if (n == "lineTo") g.lineTo(F(op, 1), F(op, 2));
    else if (n == "rect") g.rect(F(op, 1), F(op, 2), F(op, 3), F(op, 4));
    else if (n == "roundRect") {
      float r = op.size() > 5 ? (op[5].is_array() && !op[5].empty() ? op[5][0].get<float>() : F(op, 5)) : 0;
      g.roundRect(F(op, 1), F(op, 2), F(op, 3), F(op, 4), r);
    } else if (n == "arc") g.arc(F(op, 1), F(op, 2), F(op, 3), F(op, 4), F(op, 5), op.size() > 6 && op[6].is_boolean() && op[6].get<bool>());
    else if (n == "arcTo") g.arcTo(F(op, 1), F(op, 2), F(op, 3), F(op, 4), F(op, 5));
    else if (n == "ellipse") g.ellipse(F(op, 1), F(op, 2), F(op, 3), F(op, 4), F(op, 5), F(op, 6), F(op, 7), op.size() > 8 && op[8].is_boolean() && op[8].get<bool>());
    else if (n == "quadraticCurveTo") g.quadraticCurveTo(F(op, 1), F(op, 2), F(op, 3), F(op, 4));
    else if (n == "bezierCurveTo") g.bezierCurveTo(F(op, 1), F(op, 2), F(op, 3), F(op, 4), F(op, 5), F(op, 6));
    else if (n == "fill") g.fill();
    else if (n == "stroke") g.stroke();
    else if (n == "clip") g.clip();
    else if (n == "save") g.save();
    else if (n == "restore") g.restore();
    else if (n == "translate") g.translate(F(op, 1), F(op, 2));
    else if (n == "rotate") g.rotate(F(op, 1));
    else if (n == "scale") g.scale(F(op, 1), F(op, 2, F(op, 1)));
    else if (n == "setTransform" && op.size() >= 7) g.setTransform(F(op, 1), F(op, 2), F(op, 3), F(op, 4), F(op, 5), F(op, 6));
    else if (n == "resetTransform") g.setTransform(1, 0, 0, 1, 0, 0);
    else if (n == "putAlpha" && op.size() >= 6) {
      auto z = b64(op[5].get<std::string>());
      Inflate inf{z.data(), z.size()};
      if (inf.run()) g.putAlpha(int(F(op, 1)), int(F(op, 2)), int(F(op, 3)), int(F(op, 4)), inf.out);
    } else if (n == "putImage" && exact && op.size() >= 6 && op[5].is_string()) {
      auto z = b64(op[5].get<std::string>());
      Inflate inf{z.data(), z.size()};
      if (inf.run()) g.putImage(int(F(op, 1)), int(F(op, 2)), int(F(op, 3)), int(F(op, 4)), inf.out);
    }
  }
  const auto& px = g.pixels();
  int W = g.width(), H = g.height();
  std::vector<uint8_t> flip(px.size());   // (CanvasTexture flipY)
  for (int y = 0; y < H; y++) std::memcpy(&flip[size_t(y) * W * 4], &px[size_t(H - 1 - y) * W * 4], size_t(W) * 4);
  // (Phase 7) the quality preset's texture cap (512 on Switch): box-halved until it fits
  while ((W > cap || H > cap) && W > 1 && H > 1) {
    int w2 = W / 2, h2 = H / 2;
    std::vector<uint8_t> o(size_t(w2) * h2 * 4);
    for (int y = 0; y < h2; y++) for (int x = 0; x < w2; x++) for (int k = 0; k < 4; k++)
      o[(size_t(y) * w2 + x) * 4 + k] = uint8_t((flip[(size_t(2 * y) * W + 2 * x) * 4 + k] + flip[(size_t(2 * y) * W + 2 * x + 1) * 4 + k] +
                                                 flip[(size_t(2 * y + 1) * W + 2 * x) * 4 + k] + flip[(size_t(2 * y + 1) * W + 2 * x + 1) * 4 + k] + 2) / 4);
    flip.swap(o); W = w2; H = h2;
  }
  gfx::TextureDesc d;
  d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.anisotropy = exact ? 16 : 8;   // (village.js: the map's anisotropy 16)
  if (compress && W >= 4 && H >= 4 && dev.supportsBC(true)) {   // (Phase 7, the switch preset: BC1 / BC3)
    std::vector<std::vector<uint8_t>> levels;
    bool bc3 = false;
    compressBC(flip.data(), W, H, levels, bc3);
    return dev.createCompressedTexture(d, bc3, true, levels);
  }
  return dev.createTexture(d, flip.data());
}

glm::dmat4 mat34(const nlohmann::json& a) {
  glm::dmat4 m(1);
  for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) m[c][r] = a[size_t(r * 4 + c)].get<double>();
  return m;
}
// an instance list: inline (`inst`: rows of 12) or in the bin (`instOff` / `instN`: float32 x 12 each)
std::vector<glm::dmat4> instList(const nlohmann::json& e, const std::vector<uint8_t>& bin) {
  std::vector<glm::dmat4> out;
  if (e.contains("inst")) { for (auto& a : e["inst"]) out.push_back(mat34(a)); return out; }
  size_t off = e.value("instOff", size_t(0)), n = e.value("instN", size_t(0));
  if (off + n * 48 > bin.size()) return out;
  const float* f = reinterpret_cast<const float*>(bin.data() + off);
  for (size_t i = 0; i < n; i++, f += 12) {
    glm::dmat4 m(1);
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) m[c][r] = f[r * 4 + c];
    out.push_back(m);
  }
  return out;
}

// (a packed mesh whole, as engine/lighten takes it: place, normal, picture, colour)
ShellPart wholePart(const uint8_t* bin, const nlohmann::json& m, Primitive& p, const Material& mat, const std::vector<float>& errs) {
  ShellPart s;
  const size_t verts = m["verts"], tris = m["tris"], vOff = m["vOff"], iOff = m["iOff"];
  s.stride = 11; s.col = 8; s.uv = mat.baseTex || mat.normalTex || mat.mrTex || mat.emissiveTex ? 6 : -1;
  s.verts.resize(verts * 11);
  for (size_t i = 0; i < verts; i++) {
    const uint8_t* q = bin + vOff + i * 28;
    float* o = &s.verts[i * 11];
    std::memcpy(o, q, 12);
    for (int k = 0; k < 3; k++) o[3 + k] = float(int8_t(q[12 + k])) / 127.f;
    std::memcpy(o + 6, q + 16, 8);
    for (int k = 0; k < 3; k++) { const float c = float(q[24 + k]) / 255.f; o[8 + k] = c * c; }
  }
  std::vector<uint32_t> idx(tris * 3);
  if (m.value("i16", false)) { const uint16_t* s16 = reinterpret_cast<const uint16_t*>(bin + iOff); for (size_t i = 0; i < idx.size(); i++) idx[i] = s16[i]; }
  else std::memcpy(idx.data(), bin + iOff, idx.size() * 4);
  s.lods.push_back(std::move(idx));
  s.errs = errs;
  s.ibo = p.ibo;
  s.light = p.light = std::make_shared<std::vector<Primitive::Lod>>();
  return s;
}

std::shared_ptr<Model> modelFromBin(gfx::Device& dev, const uint8_t* bin, size_t binSize, const nlohmann::json& m, const Material& mat,
                                    dvec3* bmin = nullptr, dvec3* bmax = nullptr, bool solid = false) {
  size_t verts = m["verts"], tris = m["tris"], vOff = m["vOff"], iOff = m["iOff"];
  bool i16 = m.value("i16", false);
  if (vOff + verts * 28 > binSize || iOff + tris * 3 * (i16 ? 2 : 4) > binSize || !verts || !tris) return nullptr;
  auto model = std::make_shared<Model>();
  Primitive p;
  // 28 bytes a vertex (export_resort.mjs packGeo): position f32 x3, normal i8 x3, uv f32 x2, colour u8 x3 (sqrt)
  for (size_t i = 0; i < verts; i++) {
    vec3 q;
    std::memcpy(&q, bin + vOff + i * 28, 12);
    p.bmin = glm::min(p.bmin, q); p.bmax = glm::max(p.bmax, q);
  }
  std::vector<uint32_t> idx(tris * 3);
  if (i16) { const uint16_t* s16 = reinterpret_cast<const uint16_t*>(bin + iOff); for (size_t i = 0; i < idx.size(); i++) idx[i] = s16[i]; }
  else std::memcpy(idx.data(), bin + iOff, idx.size() * 4);
  if (solid) {
    auto so = std::make_shared<SolidTris>();
    so->p.resize(verts);
    for (size_t i = 0; i < verts; i++) std::memcpy(&so->p[i], bin + vOff + i * 28, 12);
    so->i = idx;
    p.solid = std::move(so);
  }
  p.stride = 28; p.hasColor = true; p.packed = true;
  p.vbo = dev.createBuffer(gfx::BufferUsage::Vertex, bin + vOff, verts * 28);
  p.ibo = dev.createIndices(idx.data(), idx.size());
  p.lods.push_back({0, uint32_t(idx.size())});
  const uint32_t st = 28;
  p.input = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, st}, {1, 0, 3, gfx::AttribType::Byte, true, 12, st},
                                   {2, 0, 2, gfx::AttribType::Float, false, 16, st}, {7, 0, 3, gfx::AttribType::UByte, true, 24, st}},
                                  {p.vbo}, p.ibo);
  p.material = 0;
  model->materials.push_back(mat);
  model->materials.back().colorSqrt = true;
  model->bmin = p.bmin; model->bmax = p.bmax;
  if (bmin) *bmin = dvec3(p.bmin);
  if (bmax) *bmax = dvec3(p.bmax);
  Mesh mesh;
  mesh.primitives.push_back(std::move(p));
  model->meshes.push_back(std::move(mesh));
  Node n; n.mesh = 0;
  model->nodes.push_back(n);
  model->roots.push_back(0);
  return model;
}
} // namespace

bool Resort::load(platform::Platform& plat, const AssetPaths& paths, Scenery& scenery) {
  { std::vector<uint8_t> f; if (plat.readFile(paths.data("fonts/barlow-condensed-500.ttf"), f)) fonts_.regular.load(std::move(f)); }
  { std::vector<uint8_t> f; if (plat.readFile(paths.data("fonts/barlow-condensed-700.ttf"), f)) fonts_.bold.load(std::move(f)); }
  std::vector<Collider> cols;
  size_t nSurf = 0;
  struct Keep { Keep() { keepSolid = true; } ~Keep() { keepSolid = false; } } keep;   // (the stations and towers built here are solid: world/solid_map)
  if (!loadPack(plat, paths, "resort", cols, nSurf)) return false;
  size_t nResort = nProps_;
  if (!loadPack(plat, paths, "transport", cols, nSurf)) SL_WARN("transport: native/data/transport.json missing (Phase 3 data; node native/tools/export_resort.mjs)");
  if (!loadPack(plat, paths, "play", cols, nSurf)) SL_WARN("play: native/data/play.json missing (Phase 5 data; node native/tools/export_resort.mjs)");
  scenery.setColliders(std::move(cols));
  SL_INFO("resort + transport: %zu props (%zu resort), %zu mesh chunks, %zu gondola stations, %zu colliders, %zu surfaces", nProps_, nResort, chunks_.size(),
          stations_.size(), scenery.colliders().size(), nSurf);
  return true;
}

const nlohmann::json* Resort::playData() const {
  if (!pjson_ || !pjson_->contains("play")) return nullptr;
  return &(*pjson_)["play"];
}

const nlohmann::json* Resort::transportNet() const {
  if (!tjson_ || !tjson_->contains("net")) return nullptr;
  return &(*tjson_)["net"];
}

std::shared_ptr<Model> Resort::roomModel(const std::string& id) const {
  for (auto& [k, m] : rooms_) if (k == id) return m;
  return nullptr;
}

std::shared_ptr<Model> Resort::transportModel(const nlohmann::json& parts) { return partsModel(parts, tbin_, tmats_); }

std::shared_ptr<Model> Resort::partsModel(const nlohmann::json& parts, const std::vector<uint8_t>& bin, const std::vector<Material>& mats, bool light) {
  auto model = std::make_shared<Model>();
  Mesh mesh;
  std::vector<const nlohmann::json*> of;
  for (auto& p : parts) {
    int mi = p["mat"];
    auto m = modelFromBin(dev_, bin.data(), bin.size(), p, mi >= 0 && size_t(mi) < mats.size() ? mats[size_t(mi)] : Material{});
    if (!m) continue;
    Primitive pr = std::move(m->meshes[0].primitives[0]);
    pr.material = int(model->materials.size());
    model->materials.push_back(m->materials[0]);
    model->bmin = glm::min(model->bmin, pr.bmin); model->bmax = glm::max(model->bmax, pr.bmax);
    mesh.primitives.push_back(std::move(pr));
    of.push_back(&p);
  }
  if (mesh.primitives.empty()) return nullptr;
  model->meshes.push_back(std::move(mesh));
  Node n; n.mesh = 0;
  model->nodes.push_back(n);
  model->roots.push_back(0);
  if (light) {
    const vec3 e = model->bmax - model->bmin;
    std::vector<float> errs = STRAYS;
    for (float& q : errs) q *= std::max({e.x, e.y, e.z});
    std::vector<ShellPart> sp;
    for (size_t i = 0; i < of.size(); i++) { Primitive& p = model->meshes[0].primitives[i]; sp.push_back(wholePart(bin.data(), *of[i], p, model->materials[size_t(p.material)], errs)); }
    shells::want(model, std::move(sp), 0, errs);
  }
  return model;
}

void Resort::groundCheck() {
  // (debug) SKI_LEGACY_GROUNDCHECK: everything laid on the ground (paving, lots, roads: flat see-through or road-snow
  // meshes) and every prop's foot against the ground it stands on, over the whole map: what hovers or is buried.
  // Only once the roads are cut into the ground (World::roadLevel)
  for (const CheckPack& pack : checkPacks_) {
    const std::string& name = pack.name;
    const nlohmann::json& j = pack.j;
    const std::vector<uint8_t>& bin = pack.bin;
    std::map<std::pair<int, int>, std::array<double, 5>> cells;   // 12 m cell: count, worst gap, x, z, material
    size_t nFlat = 0;
    for (auto& mj : j["meshes"]) {
      const auto& mat = j["materials"][mj["mat"].get<size_t>()];
      const bool laid = mat.value("transparent", false) || mat.contains("tag");
      if (!laid || mat.value("tag", std::string()) == "express-info") continue;
      const size_t verts = mj["verts"], tris = mj["tris"], vOff = mj["vOff"], iOff = mj["iOff"];
      const bool i16 = mj.value("i16", false);
      const dvec3 o(mj["origin"][0].get<double>(), mj["origin"][1].get<double>(), mj["origin"][2].get<double>());
      auto pos = [&](size_t k) {
        uint32_t v; if (i16) { uint16_t q; std::memcpy(&q, bin.data() + iOff + k * 2, 2); v = q; } else std::memcpy(&v, bin.data() + iOff + k * 4, 4);
        float q[3]; std::memcpy(q, bin.data() + vOff + size_t(std::min<uint32_t>(v, uint32_t(verts - 1))) * 28, 12); return dvec3(q[0], q[1], q[2]) + o;
      };
      for (size_t t = 0; t < tris; t++) {
        const dvec3 A = pos(t * 3), B = pos(t * 3 + 1), C = pos(t * 3 + 2), n = glm::cross(B - A, C - A), c = (A + B + C) / 3.0;
        const double area = glm::length(n) / 2;
        if (area < 0.05 || std::fabs(n.y) / (2 * area) < 0.85) continue;
        nFlat++;
        const double gap = c.y - world_.meshHeight(c.x, c.z);
        if ((gap < 0.14 && gap > -0.06) || std::fabs(gap) > 1.6) continue;   // (over 1.6 m: a roof, a window sill, a bridge)
        auto& e = cells[{int(std::floor(c.x / 12)), int(std::floor(c.z / 12))}];
        e[0]++; if (std::fabs(gap) > std::fabs(e[1])) { e[1] = gap; e[2] = c.x; e[3] = c.z; e[4] = mj["mat"].get<double>(); }
      }
    }
    size_t np = 0, bad = 0;
    std::map<std::string, std::array<double, 6>> props;   // model: instances off, worst float, x, z, worst sunk, instances
    for (auto& p : j["props"]) {
      if (!p.contains("inst")) continue;
      auto m = assets_.model(p["model"].get<std::string>(), pack.opt(p["model"].get<std::string>()));
      if (!m) continue;
      for (auto& r : p["inst"]) {
        np++;
        const double sy = std::hypot(r[1].get<double>(), r[5].get<double>(), r[9].get<double>()), x = r[3], z = r[11], base = r[7].get<double>() + double(m->bmin.y) * sy;
        const double hx = 0.3 * double(m->bmax.x - m->bmin.x) * std::hypot(r[0].get<double>(), r[8].get<double>()), hz = 0.3 * double(m->bmax.z - m->bmin.z) * std::hypot(r[2].get<double>(), r[10].get<double>());
        double lo = 1e30, hi = -1e30;
        for (int a = -1; a <= 1; a++) for (int b = -1; b <= 1; b++) { const double g = world_.groundHeight(x + a * std::min(hx, hz), z + b * std::min(hx, hz), base + 0.5); lo = std::min(lo, g); hi = std::max(hi, g); }
        auto& e = props[p["model"].get<std::string>()]; e[5]++;
        const double fl = base - lo, sink = hi - base;
        if (fl > 0.12) { e[0]++; bad++; if (fl > e[1]) { e[1] = fl; e[2] = x; e[3] = z; } }
        if (sink > e[4]) e[4] = sink;
      }
    }
    SL_INFO("[groundcheck] %s: %zu flat triangles laid on the ground, %zu cells of 12 m off it; %zu props, %zu hover", name.c_str(), nFlat, cells.size(), np, bad);
    std::vector<std::pair<std::pair<int, int>, std::array<double, 5>>> v(cells.begin(), cells.end());
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return std::fabs(a.second[1]) > std::fabs(b.second[1]); });
    for (size_t i = 0; i < std::min<size_t>(v.size(), 60); i++) { const auto& e = v[i].second; SL_INFO("[groundcheck]   %s paving %+.2f m at (%.1f, %.1f), %d triangles, material %d", name.c_str(), e[1], e[2], e[3], int(e[0]), int(e[4])); }
    for (auto& [m, e] : props) if (e[0] > 0 || e[4] > 0.6) SL_INFO("[groundcheck]   %s prop %s: %d of %d hover, worst %.2f m at (%.1f, %.1f); deepest sunk %.2f m", name.c_str(), m.c_str(), int(e[0]), int(e[5]), e[1], e[2], e[3], e[4]);
  }
  checkPacks_.clear();
}

bool Resort::loadPack(platform::Platform& plat, const AssetPaths& paths, const std::string& name, std::vector<Collider>& cols, size_t& nSurf) {
  auto jp = std::make_shared<nlohmann::json>();
  std::vector<uint8_t> jb, bin;
  if (!paths.readData(plat, name + ".json", jb) || !paths.readData(plat, name + ".bin", bin)) {
    SL_WARN("%s: native/data/%s.json / .bin missing (node native/tools/export_resort.mjs)", name.c_str(), name.c_str());
    return false;
  }
  *jp = nlohmann::json::parse(jb.begin(), jb.end(), nullptr, false);
  nlohmann::json& j = *jp;
  if (j.is_discarded()) return false;
  jb.clear(); jb.shrink_to_fit();
  // (Dec 26, the user: nothing blurred or smeared) the huts on the mountain: the village's own farmhouse and a log hut of
  // the mountain rescue instead of the two old scanned-looking ones, standing where those stood, their doors the same way
  if (j.contains("props"))
    for (auto& p : j["props"]) {
      if (!p.contains("inst") || !p["inst"].is_array()) continue;
      const std::string mn = p["model"].get<std::string>();
      const bool big = mn == "mountain_hut";
      if (!big && mn != "patrol_hut") continue;
      p["model"] = big ? "village/chalet_small" : "huts/rescue_hut";
      for (auto& r : p["inst"]) {
        const double was = std::hypot(r[0].get<double>(), r[4].get<double>(), r[8].get<double>()), to = big ? 0.92 : 1.0;
        for (int k : {0, 1, 2, 4, 5, 6, 8, 9, 10}) r[k] = r[k].get<double>() * to / was;
        r[7] = r[7].get<double>() - (big ? 0.692 : 0.56) * was - (big ? 0.0 : 0.10);   // (their feet: the old models had their middle at the origin)
      }
    }
  if (j.contains("colliders"))
    for (auto& c : j["colliders"]) if (c.contains("hd") && c["hd"].is_number() && std::fabs(c["hd"].get<double>() - 4.6308) < 1e-3 && std::fabs(c["hw"].get<double>() - 4.2) < 1e-3) c["hd"] = 5.35;   // (the farmhouse is a little longer)
  size_t props0 = nProps_, chunks0 = chunks_.size(), cols0 = cols.size();

  ModelLoadOptions mo;
  mo.maxTextureSize = 1024;
  mo.lodErrs = STRAYS;   // lighter copies for props seen from some way off / from afar
  // (the buildings you walk up to on the plaza keep their 2048 px colour maps: +17 MB each over the 1024 px copies,
  // four of them; everything else stays in the 1024 px budget)
  auto optFor = [mo, this](const std::string& name) {
    ModelLoadOptions o = mo;
    o.solid = true;
    if (name == "rental_shop" || name == "hotel_chalet" || name == "market_stall") o.colorTextureSize = 2048;
    // (Nov 17, the user: "all buildings glitch and overlap when you're far away") the native village's Meshy houses:
    // their far copy at 8% fell to the sloppy simplifier (the UV seams stop the clean one) and melted into shards;
    // a gentler copy by the clean simplifier only
    if (name.rfind("trees/", 0) == 0) { ModelLoadOptions t; t.maxTextureSize = 2048; return t; }   // (as world/scenery loads them)
    if (name.rfind("rail/", 0) == 0) {   // (the railway stations: tools/rail_station_kit.mjs)
      ModelLoadOptions t = mo;
      const int cap = textureCap < 2048 ? 2048 : 4096;
      const bool house = name.rfind("rail/station_", 0) == 0;
      t.solid = true; t.keepShape = true; t.lodSloppy = false;
      if (house && name.find("_lit") == std::string::npos) { t.colorTextureSize = 4096; t.capFloor = cap; }
      else if (name == "rail/platform_roof") { t.colorTextureSize = 4096; t.capFloor = 2048; }
      else if (name == "rail/shelter") t.colorTextureSize = 2048;
      return t;
    }
    if (name == "village/clinic" || name == "village/autohaus_out" || name.rfind("village/skishop_", 0) == 0) { o.lodSloppy = false; o.colorTextureSize = 4096; }   // (modelled, baked at 4096)
    // (Dec 26, the user: the hotel's front "smeared into stripes") no house is thinned past what moves its shape or its
    // texture by a few cm, whatever the preset's triangle budget, and the baked sheets keep enough pixels to be sharp:
    // 4096 px (75 a metre on the big hotel; it was cut to 2048 by the preset's cap), 2048 on the small presets (it was 512)
    if (name.rfind("village/", 0) == 0) o.keepShape = true;
    if (const WindowPlan* w = windowPlan(name)) o.part = [w](const std::string& mat, std::vector<float>& vb, int stride, std::vector<uint32_t>& ix) { return windowPart(*w, mat, vb, stride, ix); };
    const int sheet = textureCap < 2048 ? 2048 : 4096;
    if (name == "village/clinic" || name == "village/autohaus_out" || name == "village/skishop_out") o.capFloor = sheet;
    if (name.rfind("village/", 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, "_lit") == 0 && name != "village/skishop_lit") { o.lodSloppy = false; o.colorTextureSize = 4096; o.capFloor = 2048; }   // (the shops' rooms behind their windows)
    if (name == "huts/rescue_hut") { o.colorTextureSize = 4096; o.capFloor = sheet; }   // (it brings its own far copies)
    if (name == "village/sports_shop") o.ignoreEmissive = false;   // (its display windows are lit)
    if (name == "decor/tub_spruce") { o.lodSloppy = false; o.colorTextureSize = 2048; }
    for (const VillageBuilding& b : world_.village().buildings())
      if ("village/" + b.id == name) {   // (it compared without the folder: no house ever got these, all stood in 1024 px with a melted far copy)
        o.lodSloppy = false;
        // (Nov 19, the user: "big models from Meshy look not HD") their 2048 px maps were cut to 1024 px: a 20 m
        // house got 50 px a metre; full size now (under the preset's own cap)
        o.colorTextureSize = 2048;
        if (name == "village/sports_shop" || name == "village/chalet_classic" || name == "village/skischool" || name == "village/fire_station" || name == "village/schirmbar" || name == "village/hotel_tyrol" || name == "village/chalet_small" || name == "village/chalet_stone" || name == "village/shop_timber") { o.colorTextureSize = 4096; o.capFloor = sheet; }   // (modelled, baked at 4096)
        break;
      }
    return o;
  };
  // (Nov 2026) the native village's own layout over the exported one (world/village.h)
  world_.village().applyToPack(name, j, bin, world_, [&](const std::string& m) { return assets_.model(m, optFor(m)); });

  // the paving of the squares and footpaths lies on the ground as it is drawn (it was laid out on the older, smoother
  // ground: up to 30 cm over it or under it), its layers still one over the other; its long strips cut into pieces of a
  // good metre first, or only their corners would
  if (name == "resort")
    for (auto& mj : j["meshes"]) {
      const auto& mat = j["materials"][mj["mat"].get<size_t>()];
      if (!mat.value("transparent", false)) continue;
      const dvec3 o(mj["origin"][0].get<double>(), mj["origin"][1].get<double>(), mj["origin"][2].get<double>());
      const size_t verts = mj["verts"], tris = mj["tris"], vOff = mj["vOff"], iOff = mj["iOff"];
      const bool i16 = mj.value("i16", false);
      if (!verts || !tris) continue;
      struct V { float p[3]; int8_t n[4]; float uv[2]; uint8_t c[4]; };
      static_assert(sizeof(V) == 28);
      std::vector<V> vs(verts);
      std::memcpy(vs.data(), bin.data() + vOff, verts * 28);
      std::vector<uint32_t> ix(tris * 3);
      for (size_t k = 0; k < ix.size(); k++) {
        if (i16) { uint16_t q; std::memcpy(&q, bin.data() + iOff + k * 2, 2); ix[k] = q; } else std::memcpy(&ix[k], bin.data() + iOff + k * 4, 4);
        ix[k] = std::min<uint32_t>(ix[k], uint32_t(verts - 1));
      }
      auto at = [&](uint32_t v) { return dvec3(vs[v].p[0], vs[v].p[1], vs[v].p[2]); };
      auto flatTri = [&](size_t t) {
        const dvec3 A = at(ix[t]), n = glm::cross(at(ix[t + 1]) - A, at(ix[t + 2]) - A);
        const double len = glm::length(n);
        return len > 1e-6 && std::fabs(n.y) / len > 0.8;
      };
      bool any = false;
      for (size_t t = 0; t < ix.size() && !any; t += 3) any = flatTri(t);
      if (!any) continue;
      for (int pass = 0; pass < 7; pass++) {
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> mids;   // (an edge is cut or not whatever triangle asks: no cracks)
        std::vector<uint32_t> out;
        out.reserve(ix.size() * 2);
        for (size_t t = 0; t < ix.size(); t += 3) {
          const uint32_t q[3] = {ix[t], ix[t + 1], ix[t + 2]};
          uint32_t m[3]; int cut = 0; bool has[3];
          for (int k = 0; k < 3; k++) {
            const uint32_t a = std::min(q[k], q[(k + 1) % 3]), b = std::max(q[k], q[(k + 1) % 3]);
            has[k] = std::hypot(vs[a].p[0] - vs[b].p[0], vs[a].p[2] - vs[b].p[2]) > 1.3f;
            if (!has[k]) continue;
            cut++;
            auto it = mids.find({a, b});
            if (it == mids.end()) {
              V v = vs[a]; const V w = vs[b];
              for (int c = 0; c < 3; c++) v.p[c] = (v.p[c] + w.p[c]) * 0.5f;
              for (int c = 0; c < 2; c++) v.uv[c] = (v.uv[c] + w.uv[c]) * 0.5f;
              for (int c = 0; c < 4; c++) { v.n[c] = int8_t((int(v.n[c]) + int(w.n[c])) / 2); v.c[c] = uint8_t((int(v.c[c]) + int(w.c[c]) + 1) / 2); }
              vs.push_back(v);
              it = mids.emplace(std::make_pair(a, b), uint32_t(vs.size() - 1)).first;
            }
            m[k] = it->second;
          }
          auto tri = [&](uint32_t a, uint32_t b, uint32_t c) { out.push_back(a); out.push_back(b); out.push_back(c); };
          if (cut == 0) tri(q[0], q[1], q[2]);
          else if (cut == 3) { tri(q[0], m[0], m[2]); tri(m[0], q[1], m[1]); tri(m[2], m[1], q[2]); tri(m[0], m[1], m[2]); }
          else if (cut == 1) { const int k = has[0] ? 0 : has[1] ? 1 : 2; tri(q[k], m[k], q[(k + 2) % 3]); tri(m[k], q[(k + 1) % 3], q[(k + 2) % 3]); }
          else { const int k = !has[0] ? 0 : !has[1] ? 1 : 2, a = (k + 1) % 3, b = (k + 2) % 3;   // (edge k whole: its opposite corner cut off)
            tri(q[k], q[a], m[a]); tri(q[k], m[a], m[b]); tri(m[a], q[b], m[b]); }
        }
        const bool more = out.size() != ix.size();
        ix.swap(out);
        if (!more || vs.size() > 400000) break;
      }
      std::vector<char> flat(vs.size(), 0);
      for (size_t t = 0; t < ix.size(); t += 3) if (flatTri(t)) flat[ix[t]] = flat[ix[t + 1]] = flat[ix[t + 2]] = 1;
      for (size_t v = 0; v < vs.size(); v++) {
        if (!flat[v]) continue;
        const dvec3 p = at(uint32_t(v)) + o;
        const double g = world_.meshHeight(p.x, p.z), gap = p.y - g;
        if (gap > 0.75 || gap < -0.6) continue;
        // (over a hump the ground came through between two points: as much higher as it bulges there)
        double bulge = 0;
        for (const dvec2& d : {dvec2(0.65, 0), dvec2(0, 0.65), dvec2(0.46, 0.46), dvec2(0.46, -0.46)})
          bulge = std::max(bulge, g - 0.5 * (world_.meshHeight(p.x + d.x, p.z + d.y) + world_.meshHeight(p.x - d.x, p.z - d.y)));
        bulge = std::min(0.09, bulge);
        if (gap > 0.02 + bulge && gap < 0.08) continue;
        vs[v].p[1] = float(g + bulge + (gap >= 0.08 ? 0.06 + 0.06 * gap : 0.035 + 0.02 * gap) - o.y);
      }
      while (bin.size() % 4) bin.push_back(0);
      const size_t vo = bin.size(), io = vo + vs.size() * 28;
      bin.resize(io + ix.size() * 4);
      std::memcpy(bin.data() + vo, vs.data(), vs.size() * 28);
      std::memcpy(bin.data() + io, ix.data(), ix.size() * 4);
      mj["verts"] = vs.size(); mj["tris"] = ix.size() / 3; mj["vOff"] = vo; mj["iOff"] = io; mj["i16"] = false;
    }

  // ---- the villages' garden trees: the forest's own spruces (tools/trees/make_trees.py) in the places of the old models
  if (j.contains("props")) {
    std::map<std::string, nlohmann::json> grown;
    nlohmann::json kept = nlohmann::json::array();
    for (auto& p : j["props"]) {
      const std::string m = p["model"].get<std::string>();
      if ((m != "pine_tree" && m != "pine_tree2") || !p.contains("inst")) { kept.push_back(p); continue; }
      auto old = assets_.model(m, optFor(m));
      const dvec3 lo = old ? dvec3(old->bmin) : dvec3(-0.5, -0.94, -0.5), hi = old ? dvec3(old->bmax) : dvec3(0.5, 0.94, 0.5);
      for (auto& r : p["inst"]) {
        double e[12];
        for (int k = 0; k < 12; k++) e[k] = r[size_t(k)].get<double>();
        const double cx = (lo.x + hi.x) * 0.5, cz = (lo.z + hi.z) * 0.5;
        const dvec3 foot(e[0] * cx + e[1] * lo.y + e[2] * cz + e[3], e[4] * cx + e[5] * lo.y + e[6] * cz + e[7], e[8] * cx + e[9] * lo.y + e[10] * cz + e[11]);
        const double tall = std::hypot(e[1], e[5], e[9]) * (hi.y - lo.y), yaw = std::atan2(e[2], e[0]);
        const double pick = std::fabs(std::sin(foot.x * 12.9898 + foot.z * 78.233) * 43758.5453), u = pick - std::floor(pick);
        const char* kind = tall < 4.5 ? "trees/young" : u < 0.34 ? "trees/spruce_a" : u < 0.62 ? "trees/spruce_b" : u < 0.82 ? "trees/laden" : "trees/fir";
        glm::dmat4 T = glm::scale(glm::rotate(glm::translate(glm::dmat4(1), foot + dvec3(0, tall * 0.012, 0)), yaw, dvec3(0, 1, 0)), dvec3(tall));
        auto& g = grown[kind];
        if (g.is_null()) g = {{"model", kind}, {"glow", 0}, {"inst", nlohmann::json::array()}};
        nlohmann::json row = nlohmann::json::array();
        for (int a = 0; a < 3; a++) for (int b = 0; b < 4; b++) row.push_back(T[b][a]);
        g["inst"].push_back(row);
      }
    }
    if (!grown.empty()) {
      size_t n = 0;
      for (auto& kv : grown) { n += kv.second["inst"].size(); kept.push_back(kv.second); }
      j["props"] = std::move(kept);
      SL_INFO("%s: %zu garden trees grown from the forest's spruces", name.c_str(), n);
    }
  }

  // (a street lamp on the edge of a bank, its foot in the air: down onto the slope)
  if (name == "transport")
    for (auto& p : j["props"]) {
      if (p["model"].get<std::string>() != "lamp_post" || !p.contains("inst")) continue;
      auto m = assets_.model("lamp_post", optFor("lamp_post"));
      if (!m) continue;
      for (auto& r : p["inst"]) {
        const double sy = std::hypot(r[1].get<double>(), r[5].get<double>(), r[9].get<double>()), over = r[7].get<double>() + double(m->bmin.y) * sy - world_.meshHeight(r[3].get<double>(), r[11].get<double>());
        if (over > 0.5 && over < 3.0) r[7] = r[7].get<double>() - over - 0.5;
      }
    }
  // the raised snow beside the runs (World::groomedRise) is trodden flat round what stands there: these packs were laid
  // out on the ground without it
  for (auto& p : j["props"]) {
    const std::string mn = p["model"].get<std::string>();
    if (!p.contains("inst") || mn.rfind("trees/", 0) == 0 || mn.rfind("piste/", 0) == 0 || mn.rfind("snow/", 0) == 0 || mn.find("wall") != std::string::npos || mn.find("pine") != std::string::npos) continue;
    auto m = assets_.model(mn, optFor(mn));
    if (!m) continue;
    for (auto& r : p["inst"]) {
      const double hx = 0.5 * double(m->bmax.x - m->bmin.x) * std::hypot(r[0].get<double>(), r[8].get<double>()), hz = 0.5 * double(m->bmax.z - m->bmin.z) * std::hypot(r[2].get<double>(), r[10].get<double>());
      world_.treadSnow(r[3].get<double>(), r[11].get<double>(), glm::clamp(std::hypot(hx, hz), 0.5, 14.0));
    }
  }
  if (name == "play") {
    std::set<std::pair<int, int>> at;   // (the start houses, stands, boards: every 4 m a vertex of theirs)
    for (auto& mj : j["meshes"]) {
      const auto& mat = j["materials"][mj["mat"].get<size_t>()];
      if (mat.value("transparent", false) || mat.contains("tag")) continue;
      const dvec3 o(mj["origin"][0].get<double>(), mj["origin"][1].get<double>(), mj["origin"][2].get<double>());
      if (std::fabs(o.x) > 5000 || std::fabs(o.z) > 5000) continue;
      const size_t verts = mj["verts"], vOff = mj["vOff"];
      for (size_t i = 0; i < verts; i++) { float q[3]; std::memcpy(q, bin.data() + vOff + i * 28, 12); at.insert({int(std::floor((q[0] + o.x) / 4)), int(std::floor((q[2] + o.z) / 4))}); }
    }
    for (auto& [a, b] : at) world_.treadSnow(a * 4 + 2, b * 4 + 2, 3.0);
  }

  if (std::getenv("SKI_LEGACY_GROUNDCHECK")) checkPacks_.push_back({name, j, bin, optFor});

  // (two rooms of the web game this one has no use for: not built, nor the materials and pictures only they are made of)
  std::set<int> idle;
  if (name == "play" && j.contains("play") && j["play"].contains("rooms")) {
    nlohmann::json& rooms = j["play"]["rooms"];
    for (const char* id : {"prison", "prison_outside"}) if (rooms.contains(id)) {
      for (const auto& p : rooms[id]["parts"]) idle.insert(p.value("mat", -1));
      rooms.erase(id);
    }
    std::function<void(const nlohmann::json&)> used = [&](const nlohmann::json& o) {
      if (o.is_object() && o.contains("mat") && o["mat"].is_number_integer()) idle.erase(o["mat"].get<int>());
      if (o.is_structured()) for (const auto& e : o) used(e);
    };
    for (const char* key : {"meshes", "instanced", "play"}) used(j[key]);
  }

  // ---- canvas textures (on demand) and materials
  std::map<int, gfx::Texture> canvasTex;
  auto canvas = [&](const nlohmann::json& ref) -> gfx::Texture {
    if (!ref.is_object()) return {};
    int id = ref["canvas"];
    auto it = canvasTex.find(id);
    if (it != canvasTex.end()) return it->second;
    gfx::Texture t;
    auto c = j["canvases"].find(std::to_string(id));
    if (c != j["canvases"].end()) t = replayCanvas(dev_, *c, fonts_, std::min(textureCap, 2048), compressTextures);
    canvasTex[id] = t;
    return t;
  };
  std::vector<Material> mats;
  std::vector<std::string> matWhat;   // (sweepClearance's log: the material as the pack describes it)
  for (auto& m : j["materials"]) {
    if (idle.count(int(mats.size()))) { mats.emplace_back(); matWhat.emplace_back(); continue; }
    Material M;
    matWhat.push_back(m["glb"].is_object() ? "glb " + m["glb"]["model"].get<std::string>() : m.contains("color") ? "colour " + m["color"].dump() + (m["map"].is_null() || !m.contains("map") ? "" : " map " + m["map"].dump()) : std::string());
    if (m["glb"].is_object()) {
      auto gm = assets_.model(m["glb"]["model"].get<std::string>(), optFor(m["glb"]["model"].get<std::string>()));
      int idx = m["glb"]["index"];
      if (gm && idx >= 0 && size_t(idx) < gm->materials.size()) M = gm->materials[size_t(idx)];
    } else {
      auto& c = m["color"];
      M.baseColor = vec4(c[0].get<float>(), c[1].get<float>(), c[2].get<float>(), m.value("opacity", 1.f));
      M.roughness = m.value("rough", 0.8f);
      M.metallic = m.value("metal", 0.f);
      M.baseTex = canvas(m["map"]);
    }
    M.doubleSided = m.value("double", false) || M.doubleSided;
    M.vertexColor = m.value("vc", false);
    auto& e = m["emissive"];
    // (a GLB material with its own emissive map keeps it: three multiplies the map by the factor the pack carries; the
    // pack's factor alone, without the map, would light the whole piece)
    // (Dec 31 2026, the user: "why is this pole completely white": that map was looked for where the loader no longer puts it)
    const gfx::Texture glbEm = !m["glb"].is_object() ? gfx::Texture{} : M.emissiveTex ? M.emissiveTex : M.glbEmissiveTex;
    M.emissive = vec3(e[0].get<float>(), e[1].get<float>(), e[2].get<float>());
    M.emissiveTex = canvas(m["emissiveMap"]);
    if (glbEm && !M.emissiveTex) M.emissiveTex = glbEm;
    if (m["glb"].is_object() && !M.emissiveTex && M.baseTex && M.emissive.x > 0.99f && M.emissive.y > 0.99f && M.emissive.z > 0.99f) M.emissiveTex = M.baseTex;   // (lit at night in its own colours, not white)
    if (m["night"].is_array()) { float d = m["night"][0], n = m["night"][1]; M.emissiveNight = vec2(d, n - d); }
    float ne = m.value("nightEmissive", 0.f);
    if (ne > 0) { M.emissive = vec3(1); M.emissiveNight = vec2(0, ne); }
    M.glow = m.value("glow", 0.f);
    if (m.contains("tag") && m["tag"].is_string()) M.name = m["tag"].get<std::string>();   // (a material redrawn at run time: the Express's info screens)
    if (M.name.rfind("roadsnow-", 0) == 0) { M.shading = 8; M.roadSnow = M.name == "roadsnow-road" ? 1 : 2; }   // (bus.js snowCover: the snow on the roads)
    // (the streets' cobbles, decor.js: a double-sided strip whose picture repeats along the way only)
    if (m.value("transparent", false) && m.value("double", false) && m.contains("map") && m["map"].is_object() && m["map"].value("wrapT", false) && !m["map"].value("wrapS", false)) M.shading = 11;
    // (the mountain railway's tunnels, railtrack.js: their painted picture ran its streaks along the tube. Concrete instead,
    // the same as the Express's: engine/shaders.h kind 19, its uv in metres, below)
    if (name == "transport" && M.baseTex && M.vertexColor && std::fabs(M.roughness - 0.92f) < 1e-4f && M.metallic == 0 && !m["glb"].is_object()) { M.baseTex = {}; M.shading = 19; }
    if (m.value("alphaTest", 0.f) > 0) { M.alpha = Material::Alpha::Mask; M.alphaCutoff = m["alphaTest"]; }
    else if (m.value("transparent", false)) M.alpha = Material::Alpha::Blend;
    if (m.value("basic", false)) { M.roughness = 1; M.metallic = 0; }
    mats.push_back(M);
  }
  auto matAt = [&](int i) { return i >= 0 && size_t(i) < mats.size() ? mats[size_t(i)] : Material{}; };

  // what stands in the shops' display windows: photographs of real goods (tools/buildings/displays); else the model's own
  std::map<std::string, gfx::Texture> shown;
  auto displayPicture = [&](const std::string& what, gfx::Texture own) {
    const auto it = shown.find(what);
    if (it != shown.end()) return it->second ? it->second : own;
    std::vector<uint8_t> file, px;
    gfx::TextureDesc td;
    gfx::Texture t;
    if (plat.readFile(paths.publicRoot + "/textures/windows/" + what + ".webp", file) && decodeImageRGBA(file, td.width, td.height, px)) {
      td.format = gfx::TexFormat::SRGBA8; td.pack = true; td.anisotropy = float(dev_.info().maxAnisotropy);
      t = dev_.createTexture(td, px.data());
    } else SL_WARN("resort: textures/windows/%s.webp missing (tools/buildings/displays)", what.c_str());
    shown[what] = t;
    return t ? t : own;
  };

  // ---- instanced sets (GLB props and repeated procedural pieces), split into 512 m cells
  auto addSet = [&](std::shared_ptr<Model> model, const std::vector<glm::dmat4>& inst, float glow, bool shadow) {
    if (!model) return;
    if (model->name.find("spruce") != std::string::npos || model->name.find("young") != std::string::npos || model->name.find("laden") != std::string::npos || model->name == "fir" || model->name == "trees/fir")
      for (auto* mats : {&model->materials, &model->lodMaterials}) for (Material& m : *mats) { m.shading = 1; m.lumNorm = 1.f / 0.08f; m.emissive = vec3(0); m.emissiveTex = {}; m.metallic = 0; }
    // (the modelled houses' panes: see-through, with the sky in them; the lit rooms and curtains are behind)
    for (Material& q : model->materials) if (q.name.rfind("glass", 0) == 0) {
      q.baseColor = vec4(0.30f, 0.38f, 0.42f, 0.34f); q.roughness = 0.05f; q.metallic = 0.05f; q.shading = model->name.rfind("village/", 0) == 0 ? 12 : 7; q.alpha = Material::Alpha::Blend; q.doubleSided = true;
      // (the Autohaus's glass front, the ski shop's windows: one clear sheet, what stands behind it is what one looks at)
      if (model->name == "village/autohaus_out" || model->name == "village/sports_shop") { q.baseColor = vec4(0.10f, 0.13f, 0.14f, 0.12f); q.shading = 7; q.roughness = 0.04f; q.metallic = 0; q.doubleSided = false; }
    }
    // (Dec 30 2026, the user: "lots of buildings are looking weird/glithed things are missing": flat grey and black panes)
    // the houses' windows: solid glass with a room of its own behind each (engine/shaders.h houseWindow, world/house_windows)
    if (const WindowPlan* w = windowPlan(model->name))
      for (auto* mats : {&model->materials, &model->lodMaterials}) for (Material& q : *mats) {
        if (!windowGlass(q.name)) continue;
        const gfx::Texture show = q.name.rfind("kit_show_", 0) == 0 ? displayPicture(q.name.substr(9), q.baseTex) : w->displays ? displayPicture("sport", {}) : gfx::Texture{};
        const std::string nm = q.name;
        q = Material{};
        q.name = nm; q.shading = 18; q.baseTex = show; q.baseColor = vec4(1); q.roughness = 0.05f; q.metallic = 0; q.roadSnow = w->displays ? 1 : 0; q.doubleSided = true;
        if (w->room) q.alpha = Material::Alpha::Blend;   // (clear down at the street: its real room behind)
      }
    // (the ski shop: clear windows on its real room (game/shoproom drawOutside), its lanterns, the lit rooms upstairs)
    if (model->name.rfind("village/skishop_", 0) == 0) {
      const bool lit = model->name == "village/skishop_lit";
      for (auto* mats : {&model->materials, &model->lodMaterials}) for (Material& q : *mats) {
        const std::string n = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
        if (n.rfind("glass", 0) == 0) { q.baseColor = vec4(0.10f, 0.13f, 0.14f, 0.12f); q.roughness = 0.04f; q.metallic = 0; q.shading = 7; q.alpha = Material::Alpha::Blend; q.doubleSided = false; }
        else if (n.rfind("lamp", 0) == 0) { q.emissive = hexColor("#ffdfae") * 2.4f; q.emissiveNight = vec2(0.22f, 1.0f); }
        else if (n.rfind("sign", 0) == 0) { q.emissive = hexColor("#ffeacb") * 1.35f; q.emissiveNight = vec2(0.34f, 0.95f); }   // (the letters over the door)
        else if (lit) { q.shading = 7; q.emissiveTex = q.baseTex; q.emissive = hexColor("#ffe2b4") * 1.15f; q.emissiveNight = vec2(0.16f, 0.95f); }
      }
    }
    // (the shops' rooms behind their windows: tools/buildings/bake_lit_room.py, their lamps' light baked in. Lit all day, as a
    // shop is; the daylight outside is brighter than that)
    const bool room = model->name.rfind("village/", 0) == 0 && model->name.size() > 4 && model->name.compare(model->name.size() - 4, 4, "_lit") == 0 && model->name != "village/skishop_lit";
    if (room)
      for (auto* mats : {&model->materials, &model->lodMaterials}) for (Material& q : *mats) {
        q.roughness = 0.9f; q.metallic = 0; q.shading = 7;
        if (q.name.rfind("own_lamp", 0) == 0) { q.emissive = hexColor("#ffe3ba") * 1.9f; q.emissiveNight = vec2(0.55f, 0.75f); }
        else { q.emissiveTex = q.baseTex; q.emissive = vec3(1.0f, 0.98f, 0.95f) * 1.05f; q.emissiveNight = vec2(0.60f, 0.55f); q.baseColor = vec4(0.10f, 0.10f, 0.10f, 1); }
      }
    if (model->name.rfind("rail/", 0) == 0) {   // (the stations: clear panes, lanterns, the lit rooms behind their windows)
      const bool lit = model->name.find("_lit") != std::string::npos;
      for (auto* mats : {&model->materials, &model->lodMaterials}) for (Material& q : *mats) {
        const std::string n = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
        if (n.rfind("glass", 0) == 0) { q.baseColor = vec4(0.16f, 0.20f, 0.22f, 0.20f); q.roughness = 0.05f; q.metallic = 0.05f; q.shading = 7; q.alpha = Material::Alpha::Blend; q.doubleSided = true; }
        else if (n.rfind("lamp", 0) == 0) { q.emissive = hexColor("#ffdfae") * 2.4f; q.emissiveNight = vec2(0.22f, 1.0f); }
        else if (lit) { q.shading = 7; q.emissiveTex = q.baseTex; q.emissive = hexColor("#ffe2b4") * 1.15f; q.emissiveNight = vec2(0.16f, 0.95f); }
      }
      if (model->name == "rail/lamp") for (const glm::dmat4& M : inst) lamps_.push_back(dvec3(M * glm::dvec4(0, 3.36, 0.80, 1)));
      if (model->name == "rail/platform_roof") for (const glm::dmat4& M : inst) for (double x : {-12.0, -4.5, 4.5, 12.0}) lamps_.push_back(dvec3(M * glm::dvec4(x, 2.95, 2.0, 1)));
      if (model->name == "rail/station_halt") for (const glm::dmat4& M : inst) for (double x : {-5.6, 1.6, 7.0}) lamps_.push_back(dvec3(M * glm::dvec4(x, 2.7, 1.6, 1)));
      if (model->name == "rail/shelter") for (const glm::dmat4& M : inst) lamps_.push_back(dvec3(M * glm::dvec4(0, 2.35, 0.1, 1)));
    }
    if (glow > 0) { auto m2 = std::make_shared<Model>(*model); m2->sameShape(); for (auto& mt : m2->materials) mt.glow = glow; model = m2; }
    if (model->name == "lamp_post") {   // (lit at night, and seen to be: the panes stayed a dull beige beside a dark post)
      for (Material& q : model->materials) {
        if (q.name == "lit_pane") { q.emissive = hexColor("#ffd9a0") * 1.9f; q.emissiveNight = vec2(0.10f, 1.0f); }
        else if (q.name == "lit_flame") { q.emissive = hexColor("#ffe6bd") * 3.2f; q.emissiveNight = vec2(0.10f, 1.0f); }
      }
    }
    if (model->name == "christmas_tree") {   // (tools/village/christmas_tree.mjs: our own spruce, its string of lights and its star on from dusk)
      for (auto* mats : {&model->materials, &model->lodMaterials}) for (Material& q : *mats) {
        const std::string n = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
        if (n == "needles") { q.shading = 1; q.lumNorm = 1.f / 0.08f; q.emissive = vec3(0); q.emissiveTex = {}; q.metallic = 0; }
        else if (n == "lamp_fairy") { q.emissive = hexColor("#ffb765") * 2.6f; q.emissiveNight = vec2(0.22f, 1.0f); }
        else if (n == "lamp_star") { q.emissive = hexColor("#ffcf8a") * 1.6f; q.emissiveNight = vec2(0.10f, 1.0f); }
      }
      for (const glm::dmat4& M : inst) glows_.push_back(dvec3(M * glm::dvec4(0, -0.30, 0, 1)));   // (the light it throws on the snow round it)
    }
    if (model->name == "lamp_post") {   // (Phase 7) the head: the top of the bounds, over the box's centre
      vec3 c = (model->bmin + model->bmax) * 0.5f;
      for (const glm::dmat4& M : inst) lamps_.push_back(dvec3(M * glm::dvec4(c.x, model->bmax.y * 0.96, c.z, 1)));
    }
    if (model->name == "snow_cannon") for (const glm::dmat4& M : inst) cannons_.push_back(M);
    PropSet ps;
    ps.model = model;
    ps.what = name + " prop " + model->name;
    ps.shadow = shadow && !room;
    if (room) ps.until = 66;   // (from 57 m on the glass itself shows how it looks: engine/shaders.h houseWindow; worked out again every 4 m)
    vec3 dim = model->bmax - model->bmin;
    std::map<int64_t, size_t> cellOf;
    for (const glm::dmat4& M : inst) {
      double sc = std::cbrt(std::fabs(glm::determinant(glm::dmat3(M))));
      ps.radius = std::max(ps.radius, float(glm::length(dim) * 0.5 * sc));
      ps.reach = std::max(ps.reach, glm::length(glm::max(glm::abs(model->bmin), glm::abs(model->bmax))) * float(sc));   // (from where it stands to its furthest corner)
      int64_t cx = int64_t(std::floor(M[3][0] / PROP_CELL)), cz = int64_t(std::floor(M[3][2] / PROP_CELL));
      int64_t k = (cx << 32) ^ (cz & 0xffffffff);
      auto it = cellOf.find(k);
      if (it == cellOf.end()) {
        it = cellOf.emplace(k, ps.cells.size()).first;
        ps.cells.emplace_back();
        ps.cells.back().origin = dvec3((double(cx) + 0.5) * PROP_CELL, M[3][1], (double(cz) + 0.5) * PROP_CELL);
      }
      Cell& c = ps.cells[it->second];
      ps.loc.push_back(uint64_t(it->second) << 20 | c.inst.size());
      c.inst.push_back(M);
      c.bmin = glm::min(c.bmin, dvec3(M[3])); c.bmax = glm::max(c.bmax, dvec3(M[3]));
      nProps_++;
    }
    for (Cell& c : ps.cells) {
      c.radius = std::max(ps.radius, ps.reach);
    }
    for (const Mesh& m : model->meshes) for (const Primitive& p : m.primitives) ps.levels = std::clamp(int(p.lods.size()), ps.levels, 4);
    props_.push_back(std::move(ps));
  };
  // (the lifts' towers, terminals and cars are our own models: world/chair_station.h)
  auto ownLift = [](const std::string& m) { return m == "lift_tower" || m == "chair_terminal" || m == "chair_bullwheel"; };
  for (auto& p : j["props"]) if (!ownLift(p["model"].get<std::string>())) addSet(assets_.model(p["model"].get<std::string>(), optFor(p["model"].get<std::string>())), instList(p, bin), p.value("glow", 0.f), true);
  std::vector<int> instSet;   // (the pack's instanced set k -> props_ index, -1: not drawn)
  // the Wolkenspitzbahn's platforms (world/platforms.cpp builds them): how far in from the edge a point lies on one
  Line railLine;
  std::vector<RailStop> railStops;
  if (name == "transport" && j.contains("net")) Transport::readRailLine(j["net"], bin, railLine, railStops);
  auto platformAt = [&](double x, double z, double& over, double y) {
    if (railStops.empty()) return -1.0;
    const Line::Near q = railLine.nearest(x, z, 12);
    if (q.d > 9) return -1.0;
    const Line::P p = railLine.at(q.s);
    for (const RailStop& t : railStops) if (q.s > t.s0 + 1 && q.s < t.s1 - 1) { over = y - p.y; return ((x - p.x) * -p.dz + (z - p.z) * p.dx) * t.side; }
    return -1.0;
  };
  // (their lamps: the packed ones are the street lamp's snow cap and lantern only, the post was lost: the whole model)
  // (the Legacy Express's great viaducts are built by world/viaducts.cpp: the packed ones and their piers out)
  Line fastLine;
  std::vector<Span> great;
  if (name == "transport" && j.contains("net")) great = Viaducts::tall(fastLine, Transport::readExpressLine(j["net"], bin, fastLine), world_);
  auto onGreat = [&](double x, double z, double reach, Line::P& p) {
    if (great.empty()) return false;
    const Line::Near q = fastLine.nearest(x, z, reach);
    if (q.d > reach) return false;
    p = fastLine.at(q.s);
    for (const Span& b : great) if (q.s > b.s0 - 14 && q.s < b.s1 + 14) return true;
    return false;
  };
  int greatOut = 0, piersOut = 0;
  std::shared_ptr<Model> lampModel = railStops.empty() ? nullptr : assets_.model("lamp_post", optFor("lamp_post"));
  size_t platformLamps = 0;
  for (auto& m : j["instanced"]) {
    const size_t n0 = props_.size();
    std::vector<glm::dmat4> at = instList(m, bin);
    if (lampModel && !at.empty() && at.size() < 80) {
      size_t on = 0;
      for (const glm::dmat4& M : at) { double over = 0; const double l = platformAt(M[3][0], M[3][2], over, M[3][1]); if (l > 5.0 && l < 5.6 && std::fabs(over - 0.06) < 0.12) on++; }
      if (on == at.size()) {
        std::shared_ptr<Model> part = modelFromBin(dev_, bin.data(), bin.size(), m, matAt(m["mat"]), nullptr, nullptr, true);
        if (part && part->bmin.y > 3) { instSet.push_back(-1); continue; }   // (the lantern: in the whole model)
        const double k = 4.3 / std::max(0.1, double(lampModel->bmax.y - lampModel->bmin.y));
        for (glm::dmat4& M : at) M = M * glm::translate(glm::dmat4(1), dvec3(0, Transport::PLATFORM_TOP - 0.06 - double(lampModel->bmin.y) * k, 0)) * glm::scale(glm::dmat4(1), dvec3(k));
        platformLamps += at.size();
        addSet(lampModel, at, 0, true);
        instSet.push_back(props_.size() > n0 ? int(n0) : -1);
        continue;
      }
    }
    {   // (the railway tunnels' floodlight heads: world/tunnel_lamps.cpp hangs proper luminaires in their place)
      const int mi = m["mat"];
      if (!railStops.empty() && mi >= 0 && size_t(mi) < matWhat.size() && matWhat[size_t(mi)] == "glb floodlight_head_c") { instSet.push_back(-1); continue; }
    }
    addSet(modelFromBin(dev_, bin.data(), bin.size(), m, matAt(m["mat"]), nullptr, nullptr, true), at, 0, true);
    instSet.push_back(props_.size() > n0 ? int(n0) : -1);
  }

  // ---- (tunnelview.js) the roads' snow stops inside the road tunnels: no outdoor snow on the tube's road (the web game
  // lays its dark decal over it). Each road vertex's colour g (r = aEnd, sqrt-packed) carries how much snow it keeps:
  // g = r x sqrt(keep), 1 outside, fading to 0 from 4 to 16 m in (the shader: keep = (g / r)^2)
  struct TubeLine { std::vector<dvec3> pts; double wi, hc; dvec2 bmin{1e30}, bmax{-1e30}; double total = 0; };
  std::vector<TubeLine> tubes;
  if (name == "transport" && j.contains("net") && j["net"].contains("roadTunnels"))
    for (auto& t : j["net"]["roadTunnels"]) {
      TubeLine T;
      T.wi = t.value("wi", 4.6); T.hc = t.value("hc", 6.6);
      for (auto& q : t["pts"]) {
        const dvec3 v(q[0].get<double>(), q[2].get<double>(), q[1].get<double>());
        if (!T.pts.empty()) T.total += std::hypot(v.x - T.pts.back().x, v.z - T.pts.back().z);
        T.pts.push_back(v);
        T.bmin = glm::min(T.bmin, dvec2(v.x, v.z) - dvec2(T.wi + 4)); T.bmax = glm::max(T.bmax, dvec2(v.x, v.z) + dvec2(T.wi + 4));
      }
      if (T.pts.size() > 1) tubes.push_back(std::move(T));
    }
  auto tubeDepth = [&](double x, double y, double z) {   // (Transport::roadTunnelDepth)
    double best = 0;
    for (const TubeLine& t : tubes) {
      if (x < t.bmin.x || x > t.bmax.x || z < t.bmin.y || z > t.bmax.y) continue;
      double bestD = 1e30, at = 0, fl = 0, run = 0;
      for (size_t i = 0; i + 1 < t.pts.size(); i++) {
        const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
        const double ex = b.x - a.x, ez = b.z - a.z, l2 = ex * ex + ez * ez, l = std::sqrt(l2);
        if (l2 < 1e-9) continue;
        const double u = std::min(1.0, std::max(0.0, ((x - a.x) * ex + (z - a.z) * ez) / l2));
        const double d = std::hypot(a.x + ex * u - x, a.z + ez * u - z);
        if (d < bestD) { bestD = d; at = run + u * l; fl = a.y + (b.y - a.y) * u; }
        run += l;
      }
      if (bestD > t.wi + 0.6 || y > fl + t.hc + 0.6 || y < fl - 3) continue;
      best = std::max(best, std::min(at, t.total - at));
    }
    return best;
  };
  int tubeVerts = 0;

  if (platformLamps) SL_INFO("%s: %zu platform lamps", name.c_str(), platformLamps);
  size_t oldPlatform = 0, oldPortal = 0;
  // (the tunnels' packed entrances: plain slabs; world/tunnel_portals.cpp has stone ones: their walls and snow out)
  std::vector<TunnelMouth> mouths;
  if (!railStops.empty() && j["net"]["rail"].contains("tunnels")) {
    auto spansOf = [](const nlohmann::json& a) { std::vector<Span> v; for (auto& t : a) v.push_back({t["s0"], t["s1"], t.value("end", false)}); return v; };
    std::vector<Span> rt = spansOf(j["net"]["rail"]["tunnels"]);
    for (Span& t : rt) if (std::fabs(t.s0 - RAIL_MOUTH_OLD) < 1) t.s0 = RAIL_MOUTH;
    if (assets_.model("rail/portal_one", optFor("rail/portal_one"))) mouths = tunnelMouths(railLine, rt, false);
    Line ex;
    Transport::readExpressLine(j["net"], bin, ex);   // (it gives back the bridges)
    const std::vector<Span> et = ex.length > 0 && j["net"]["express"].contains("tunnels") ? spansOf(j["net"]["express"]["tunnels"]) : std::vector<Span>{};
    if (!et.empty() && assets_.model("rail/portal_two", optFor("rail/portal_two"))) for (const TunnelMouth& t : tunnelMouths(ex, et, true)) mouths.push_back(t);
  }
  auto portalMat = [&](int mi) {
    if (mouths.empty() || mi < 0 || size_t(mi) >= j["materials"].size()) return false;
    const auto& m = j["materials"][size_t(mi)];
    const double r = m.value("rough", 1.0);
    const bool map = m.contains("map") && m["map"].is_object(), vc = m.contains("vc") && m["vc"].is_boolean() && m["vc"].get<bool>();
    if (m.contains("basic") && m["basic"].is_boolean() && m["basic"].get<bool>()) return false;
    return (std::fabs(r - 0.82) < 0.001 && map && !vc) || (std::fabs(r - 0.9) < 0.001 && vc && !map) || (std::fabs(r - 0.7) < 0.001 && !map && !vc && m["color"][0].get<double>() > 0.85 && m["color"][0].get<double>() < 0.9);
  };
  // ---- baked procedural meshes
  // (Phase 7) kept packed on the CPU and uploaded when the camera comes near (streamChunks)
  for (auto& m : j["meshes"]) {
    Chunk c;
    Material M = matAt(m["mat"]);
    size_t verts = m["verts"], tris = m["tris"], vOff = m["vOff"], iOff = m["iOff"];
    bool i16 = m.value("i16", false);
    size_t ib = tris * 3 * (i16 ? 2 : 4);
    if (vOff + verts * 28 > bin.size() || iOff + ib > bin.size() || !verts || !tris) continue;
    std::vector<uint8_t> rawb(verts * 28 + ib);
    std::memcpy(rawb.data(), bin.data() + vOff, verts * 28);
    c.origin = dvec3(m["origin"][0].get<double>(), m["origin"][1].get<double>(), m["origin"][2].get<double>());
    if (!great.empty() && verts > 900) {
      bool all = true, deep = false;
      for (size_t i = 0; i < verts && all; i += std::max<size_t>(1, verts / 60)) {
        vec3 q; std::memcpy(&q, rawb.data() + i * 28, 12);
        Line::P p;
        all = onGreat(c.origin.x + q.x, c.origin.z + q.z, 26, p);
        deep |= all && c.origin.y + q.y < p.y - 30;
      }
      if (all && deep) { viaductMat_ = M; greatOut++; continue; }
    }
    if (!railStops.empty() && verts < 1200) {   // (the first tunnel's portal, its dark mouth and its name: meshes of their own, moved to where the tunnel begins now)
      const Line::P a = railLine.at(RAIL_MOUTH_OLD), b = railLine.at(RAIL_MOUTH);
      auto get = [&](size_t i) { vec3 q; std::memcpy(&q, rawb.data() + i * 28, 12); return c.origin + dvec3(q); };
      bool all = true;
      for (size_t i = 0; i < verts && all; i++) { const dvec3 q = get(i); all = std::hypot(q.x - a.x, q.z - a.z) < 20 && std::fabs(q.y - a.y) < 14; }
      if (all) {
        for (size_t i = 0; i < verts; i++) {
          const dvec3 q = get(i);
          const double u = (q.x - a.x) * a.dx + (q.z - a.z) * a.dz, l = (q.x - a.x) * -a.dz + (q.z - a.z) * a.dx;
          const vec3 w = vec3(dvec3(b.x + b.dx * u - b.dz * l, q.y - a.y + b.y, b.z + b.dz * u + b.dx * l) - c.origin);
          std::memcpy(rawb.data() + i * 28, &w, 12);
        }
        SL_INFO("%s: a part of the first tunnel's portal (%zu vertices) moved to its new mouth", name.c_str(), verts);
      }
    }
    if (!mouths.empty() && m["mat"].get<int>() >= 0) {   // (the dark: no black disc any more, the day fades out behind the mouth: shaders.h slDay; the first railway's name boards 35 cm up, into their recess)
      const auto& mj = j["materials"][m["mat"].get<size_t>()];
      const bool dark = mj.contains("basic") && mj["basic"].is_boolean() && mj["basic"].get<bool>(), board = verts <= 8 && mj.contains("map") && mj["map"].is_object();
      if (dark || board) for (size_t i = 0; i < verts; i++) {
        vec3 q; std::memcpy(&q, rawb.data() + i * 28, 12);
        const dvec3 g = c.origin + dvec3(q);
        for (const TunnelMouth& t : mouths) {
          const dvec3 d = g - t.p;
          const double z = d.x * t.fx + d.z * t.fz, x = d.x * t.fz - d.z * t.fx;
          if (std::fabs(z) > 0.6 || std::fabs(x) > 7 || d.y < -3 || d.y > 12) continue;
          if (dark || (t.express && std::fabs(t.s - VILLAGE_MOUTH) < 2)) q = vec3(t.p - c.origin); else if (!t.express) q.y += 0.35f;
          std::memcpy(rawb.data() + i * 28, &q, 12);
          break;
        }
      }
    }
    if (!railStops.empty() && M.emissive.x > 4.9f && M.emissive.x < 5.1f) {   // (their glowing glasses go with them; the top station's hall keeps its lamps)
      const double hall = railStops.back().s0 - 10;
      std::vector<size_t> out;
      size_t near = 0;
      vec3 keep(0);
      bool kept = false;
      for (size_t i = 0; i < verts; i++) {
        vec3 q; std::memcpy(&q, rawb.data() + i * 28, 12);
        const Line::Near k = railLine.nearest(c.origin.x + q.x, c.origin.z + q.z, 12);
        if (k.d < 4) near++;
        if (k.d < 4 && k.s < hall) out.push_back(i); else if (!kept) { keep = q; kept = true; }
      }
      if (near && !kept) continue;
      if (near) for (size_t i : out) std::memcpy(rawb.data() + i * 28, &keep, 12);
    }
    vec3 mn(1e30f), mx(-1e30f);
    for (size_t i = 0; i < verts; i++) { vec3 q; std::memcpy(&q, rawb.data() + i * 28, 12); mn = glm::min(mn, q); mx = glm::max(mx, q); }
    c.bmin = c.origin + dvec3(mn); c.bmax = c.origin + dvec3(mx);
    c.shadow = M.alpha != Material::Alpha::Blend;
    if (M.shading == 19) for (size_t i = 0; i < verts; i++) {   // (6 m a tile)
      vec2 uv; std::memcpy(&uv, rawb.data() + i * 28 + 16, 8);
      uv *= 6.f; std::memcpy(rawb.data() + i * 28 + 16, &uv, 8);
    }
    c.mat = M; c.verts = verts; c.tris = tris; c.i16 = i16; c.raw = verts * 28 + ib;
    { const int mi = m["mat"]; c.what = name + " mesh, mat " + std::to_string(mi) + (mi >= 0 && size_t(mi) < matWhat.size() ? " " + matWhat[size_t(mi)] : std::string()); }
    if (!tubes.empty() && M.roadSnow == 1)
      for (size_t i = 0; i < verts; i++) {
        float q[3];
        std::memcpy(q, rawb.data() + i * 28, 12);
        const double dep = tubeDepth(c.origin.x + q[0], c.origin.y + q[1], c.origin.z + q[2]);
        if (dep <= 4) continue;
        const double t = std::min(1.0, (dep - 4) / 12), keep = 1 - t * t * (3 - 2 * t);
        uint8_t* col = rawb.data() + i * 28 + 24;
        col[1] = uint8_t(std::lround(col[0] * std::sqrt(keep)));
        tubeVerts++;
      }
    std::memcpy(rawb.data() + verts * 28, bin.data() + iOff, ib);
    if (portalMat(m["mat"])) {
      std::vector<uint8_t> in(verts, 0);
      for (size_t i = 0; i < verts; i++) {
        vec3 q; std::memcpy(&q, rawb.data() + i * 28, 12);
        const dvec3 g = c.origin + dvec3(q);
        for (const TunnelMouth& t : mouths) {
          const dvec3 d = g - t.p;
          if (std::fabs(d.x) > 20 || std::fabs(d.z) > 20) continue;
          const double z = d.x * t.fx + d.z * t.fz, x = d.x * t.fz - d.z * t.fx;
          if (std::fabs(x) < 14.2 && d.y > -4.5 && d.y < 13.5 && z > -6 && z < (t.express ? 13.8 : 7.5)) { in[i] = 1; break; }
        }
      }
      uint8_t* ix = rawb.data() + verts * 28;
      auto at = [&](size_t k) -> size_t { if (i16) { uint16_t v; std::memcpy(&v, ix + k * 2, 2); return v; } uint32_t v; std::memcpy(&v, ix + k * 4, 4); return v; };
      for (size_t t = 0; t < tris; t++) if (in[at(t * 3)] && in[at(t * 3 + 1)] && in[at(t * 3 + 2)]) { std::memset(ix + t * 3 * (i16 ? 2 : 4), 0, 3 * (i16 ? 2 : 4)); oldPortal++; }
    }
    if (!railStops.empty()) {   // (the packed platforms: out; the lamps' light pools up onto the new ones)
      std::vector<int8_t> on(verts, 0);   // (1: of a platform's slab, 2: a light pool on it)
      bool any = false;
      for (size_t i = 0; i < verts; i++) {
        float q[3];
        std::memcpy(q, rawb.data() + i * 28, 12);
        double over = 0;
        const double l = platformAt(c.origin.x + q[0], c.origin.z + q[2], over, c.origin.y + q[1]);
        if (l < 1.6) continue;
        if (M.alpha == Material::Alpha::Blend) { if (std::fabs(over - 0.09) < 0.03) { q[1] += float(Transport::PLATFORM_TOP - 0.06); std::memcpy(rawb.data() + i * 28, q, 12); } }
        else if ((l < 7.5) && (std::fabs(over - 0.06) < 0.012 || std::fabs(over + 0.62) < 0.012 || std::fabs(over + 2.74) < 0.012)) { on[i] = 1; any = true; }
      }
      if (any) {
        uint8_t* ix = rawb.data() + verts * 28;
        auto at = [&](size_t k) -> size_t { if (i16) { uint16_t v; std::memcpy(&v, ix + k * 2, 2); return v; } uint32_t v; std::memcpy(&v, ix + k * 4, 4); return v; };
        for (size_t t = 0; t < tris; t++) {
          const size_t a = at(t * 3), b = at(t * 3 + 1), d = at(t * 3 + 2);
          if (!on[a] || !on[b] || !on[d]) continue;
          std::memset(ix + t * 3 * (i16 ? 2 : 4), 0, 3 * (i16 ? 2 : 4));
          oldPlatform++;
        }
      }
    }
    c.packed.resize(ZSTD_compressBound(c.raw));
    size_t n = ZSTD_compress(c.packed.data(), c.packed.size(), rawb.data(), rawb.size(), 1);
    if (ZSTD_isError(n)) continue;
    c.packed.resize(n);
    c.packed.shrink_to_fit();
    stream_.packedBytes += n; stream_.rawBytes += c.raw;
    chunks_.push_back(std::move(c));
  }
  stream_.chunks = chunks_.size();
  if (oldPortal) SL_INFO("%s: %zu triangles of the packed tunnel entrances left out for the %zu stone ones", name.c_str(), oldPortal, mouths.size());
  if (oldPlatform) SL_INFO("%s: %zu triangles of the packed platforms taken out", name.c_str(), oldPlatform);
  if (tubeVerts) SL_INFO("%s: %d road vertices in the road tunnels (no snow on them)", name.c_str(), tubeVerts);

  // ---- the gondola stations (gondolastation.js, built here)
  struct End { double x, z, c, s, y, yaw; };
  std::vector<End> ends;   // (the end stations: public/models/lift/gs_*.glb, placed by the lifts; the ground shaped to them first)
  for (auto& s : j["stations"]) if (s["kind"] != "mid") {
    const double yaw = s["yaw"];
    ends.push_back({s["x"], s["z"], std::cos(yaw), std::sin(yaw), s["y"], yaw});
    const End& e = ends.back();
    double lo = 1e9, hi = -1e9;
    for (double a = -9; a <= 9; a += 3) for (double b = -20; b <= 7; b += 3) { const double h = world_.height(e.x + a * e.c + b * e.s, e.z - a * e.s + b * e.c) - e.y; lo = std::min(lo, h); hi = std::max(hi, h); }
    if (lo < -1.2 || hi > 1.2) SL_INFO("gondola station %s%s: the ground %.1f .. %.1f m round its floor", s.value("name", std::string()).c_str(), s.value("top", false) ? " (top)" : "", lo, hi);
  }
  for (const End& e : ends) world_.addStationFloor(e.x, e.z, e.yaw, e.y);
  auto atEnd = [&](double x, double z, double side, double z0, double z1) {
    for (const End& e : ends) { const double dx = x - e.x, dz = z - e.z, a = dx * e.c - dz * e.s, b = dx * e.s + dz * e.c; if (std::fabs(a) < side && b > z0 && b < z1) return true; }
    return false;
  };
  for (auto& s : j["stations"]) {
    if (s["kind"] != "mid") continue;
    GondolaStationParams p;
    p.mid = true;
    p.top = s.value("top", false);
    p.x = s["x"]; p.y = s["y"]; p.z = s["z"]; p.yaw = s["yaw"];
    p.mx = s.value("mx", 1);
    p.side = s["side"]; p.ropeY = s["ropeY"]; p.carH = s["carH"];
    p.name = s.value("name", std::string()); p.place = s.value("place", std::string());
    p.up = s.value("up", std::string()); p.down = s.value("down", std::string());
    for (auto& r : s["rope"]) {
      float a = r[0].is_number() ? r[0].get<float>() : std::nanf(""), b = r[1].is_number() ? r[1].get<float>() : std::nanf("");
      p.rope.push_back(vec2(a, b));
    }
    auto m = buildGondolaStation(dev_, world_, fonts_, p);
    if (!m) continue;
    Placed pl;
    pl.model = m;
    pl.pos = dvec3(p.x, p.y, p.z);
    pl.local = glm::rotate(mat4(1), float(p.yaw), vec3(0, 1, 0));
    pl.radius = glm::length(m->bmax - m->bmin) * 0.5f + 2;
    stations_.push_back(pl);
  }

  // ---- lifts, colliders, walkable surfaces
  if (j.contains("lifts")) {
    lifts_.load(dev_, j["lifts"], &fonts_, &assets_);
    for (auto& l : lifts_.lines()) if (!l.gondola) world_.addStationFloor(l.bottom.x, l.bottom.z, l.yaw, l.bottom.y, glm::dvec4(-14.6, -1.0, -2.6, 15.6));
    lifts_.buildStations(dev_, world_, fonts_);
    for (auto& t : lifts_.takeTowers()) addSet(t.model, t.at, 0, true);
    for (auto& l : lifts_.lines()) if (!l.gondola) for (int top = 0; top < 2; top++) {   // (the terminals' second column)
      const dvec3 o = top ? l.top : l.bottom;
      Collider k;
      k.x = o.x + l.dir.x * (top ? -5.2 : 5.2); k.z = o.z + l.dir.y * (top ? -5.2 : 5.2); k.r = 0.8;
      cols.push_back(k);
      // the boarding station (lift/cb_*.glb): the operator's cabin; at the bottom the roof's posts and rails, the gates,
      // benches, bins, the boards and the nets
      const double yaw = l.yaw + (top ? PI : 0), c = std::cos(yaw), s = std::sin(yaw);
      auto wall = [&](double x0, double z0, double x1, double z1, double half, double h) {
        Collider w;
        const double x = (x0 + x1) / 2, z = (z0 + z1) / 2, dx = x1 - x0, dz = z1 - z0;
        w.x = o.x + x * c + z * s; w.z = o.z - x * s + z * c; w.hw = half; w.hd = std::hypot(dx, dz) / 2 + half;
        w.rot = -(yaw + std::atan2(dx, dz)); w.top = o.y + h;
        cols.push_back(w);
      };
      wall(-8.1, -0.1, -8.1, 1.2, 1.25, 3.0);
      if (top) continue;
      for (double x : {-9.1, -4.4}) { wall(x, 5.2, x, 7.5, 0.12, 1.3); wall(x, 9.1, x, 11.4, 0.12, 1.3); wall(x, 13.1, x, 13.4, 0.15, 3.0); }
      wall(-6.63, 6.5, -6.63, 7.5, 0.16, 1.3); wall(-6.63, 9.1, -6.63, 9.3, 0.12, 1.3); wall(-6.63, 11.2, -6.63, 13.2, 0.08, 1.2);
      wall(-13.0, 4.0, -10.9, 5.0, 0.35, 1.2); wall(-12.4, 6.95, -10.3, 6.95, 0.35, 0.9); wall(-12.4, 10.45, -10.3, 10.45, 0.35, 0.9); wall(-12.7, 12.8, -10.9, 12.8, 0.2, 1.1);
      wall(-12.8, 15.1, -9.8, 15.1, 0.12, 2.4);
      const size_t net = cols.size();   // (the nets: a soft bump)
      wall(-9.1, 13.4, -9.45, 19.5, 0.07, 6.0); wall(-9.45, 19.5, -9.6, 23.3, 0.07, 9.0);
      wall(-6.63, 13.4, -6.95, 21.3, 0.07, 8.0); wall(-4.3, 13.4, -4.05, 23.3, 0.07, 9.0);
      for (size_t i = net; i < cols.size(); i++) cols[i].soft = true;
    }
  }
  // the end stations' walls, balustrades, the edge of the cabins' trench, the operator's cabin and the gates; their floor
  for (const End& e : ends) {
    using namespace gondgeo;
    const double deck = e.y + DECK;
    auto wall = [&](double a, double b, double hw, double hd, double top = 1e30, double turn = 0) {
      Collider k;
      k.x = e.x + a * e.c + b * e.s; k.z = e.z - a * e.s + b * e.c; k.hw = hw; k.hd = hd; k.rot = -(e.yaw + turn); k.top = top;
      cols.push_back(k);
    };
    for (double q : {-1.0, 1.0}) {
      wall(q * 8.15, -4.7, 0.12, 10.3);
      wall(q * 6.5, FRONT_Z - 0.05, 1.6, 0.08, deck + 1.1);
      wall(q * 4.85, 2.8, 0.08, 2.8, deck + 1.0);
      for (double x : {1.75, 3.15, 4.55, 5.95, 7.35}) if (q < 0 || x == 1.75 || x == 4.55 || x == 7.35) wall(q * x, -8.7, 0.14, 0.5, deck + 1.1);
      wall(q * 7.55, -12.6, 0.4, 1.7, deck + 1.6);
    }
    for (int i = 0; i < 6; i++) { const double t = PI * (i + 0.5) / 6; wall(4.85 * std::cos(t), -4.85 * std::sin(t), 1.29, 0.08, deck + 1.0, PI / 2 - t); }
    wall(0, RAMP_Z, 1.65, 0.1); wall(0, -10.25, 1.45, 1.4);
    for (double x : {-2.8, -4.5, -6.2}) wall(x, -11.7, 0.05, 2.4, deck + 1.0);
    SampledSurface S;
    S.step = 0.25; S.base = e.y; S.nx = S.nz = 161; S.x0 = e.x - 20; S.z0 = e.z - 20;
    S.h.resize(size_t(S.nx) * size_t(S.nz), int16_t(-32768));
    for (int n = 0; n < S.nz; n++) for (int m = 0; m < S.nx; m++) {
      const double dx = m * S.step - 20, dz = n * S.step - 20, a = dx * e.c - dz * e.s, b = dx * e.s + dz * e.c;
      if (std::fabs(a) > HALF_W || b < RAMP_Z - 0.1 || b > FRONT_Z) continue;
      const double r = b > 0 ? std::fabs(a) : std::hypot(a, b);
      S.h[size_t(n) * size_t(S.nx) + size_t(m)] = int16_t(r > 2.1 && r < 4.7 ? 8 : 50);
    }
    world_.addSurface(std::move(S));
    nSurf++;
  }
  for (auto& c : j["colliders"]) {
    if (!ends.empty() && atEnd(c["x"], c["z"], 8.6, -14, 7.2)) continue;   // (the old hall's)
    if (Line::P p; !great.empty() && c.contains("hw") && c.contains("top") && !c.contains("soft") && std::max(c["hw"].get<double>(), c["hd"].get<double>()) > 1.2 && onGreat(c["x"], c["z"], 3, p) &&
        c["top"].get<double>() < p.y - 3 && c["top"].get<double>() > p.y - 9) { piersOut++; continue; }   // (a great viaduct's old pier)
    Collider k;
    k.x = c["x"]; k.z = c["z"];
    if (c.contains("r")) k.r = c["r"];
    else { k.hw = c["hw"]; k.hd = c["hd"]; k.rot = c.value("rot", 0.0); }
    if (c.contains("top")) k.top = c["top"];
    k.soft = c.value("soft", 0) != 0;
    k.rail = c.value("rail", 0) != 0;
    k.brk = c.value("brk", 0.0);
    k.lamp = c.value("lamp", 0) != 0;
    if (k.brk > 0 && (c.contains("bp") || c.contains("bprop") || c.contains("nid"))) {   // (a breakable's own drawn parts: hideParts)
      BreakParts b;
      b.prop = c.value("bprop", 0) != 0;
      if (c.contains("nid") && c["nid"].is_string()) b.nid = c["nid"].get<std::string>();
      if (c.contains("bp") && c["bp"].is_array())
        for (size_t q = 0; q + 1 < c["bp"].size(); q += 2) {
          const int set = c["bp"][q], inst = c["bp"][q + 1];
          if (set < 0 || size_t(set) >= instSet.size() || instSet[size_t(set)] < 0) continue;
          const PropSet& ps = props_[size_t(instSet[size_t(set)])];
          if (inst < 0 || size_t(inst) >= ps.loc.size()) continue;
          b.parts.push_back(int64_t(uint64_t(instSet[size_t(set)]) << 40 | ps.loc[size_t(inst)]));
        }
      if (b.parts.empty()) b.prop = true;   // (nothing of its own: the prop at the collider, as before)
      brk_[int(cols.size())] = std::move(b);
    }
    cols.push_back(k);
  }
  for (auto& s : j["surfaces"]) {
    SampledSurface S;
    if (!ends.empty() && atEnd(s["x0"].get<double>() + s["step"].get<double>() * s["nx"].get<double>() / 2, s["z0"].get<double>() + s["step"].get<double>() * s["nz"].get<double>() / 2, 6, -9, 5)) continue;   // (the old hall's floor)
    S.x0 = s["x0"]; S.z0 = s["z0"]; S.step = s["step"]; S.nx = s["nx"]; S.nz = s["nz"]; S.base = s["base"];
    if (name == "transport" && std::hypot(double(S.nx), double(S.nz)) * S.step > 200) continue;   // (the Express's platforms, 240 m and all at one height: Transport::platformHeight, as they are drawn)
    size_t off = s["off"], n = size_t(S.nx) * size_t(S.nz);
    if (off + n * 2 > bin.size()) continue;
    S.h.resize(n);
    std::memcpy(S.h.data(), bin.data() + off, n * 2);
    world_.addSurface(std::move(S));
    nSurf++;
  }
  SL_INFO("%s: %zu props, %zu mesh chunks, %zu canvases, %zu colliders", name.c_str(), nProps_ - props0, chunks_.size() - chunks0, canvasTex.size(), cols.size() - cols0);
  if (greatOut || piersOut) SL_INFO("%s: %d great viaducts of %zu and %d of their piers taken out (world/viaducts builds them)", name.c_str(), greatOut, great.size(), piersOut);
  if (name == "transport") { tjson_ = jp; tbin_ = std::move(bin); tmats_ = mats; }
  if (name == "play") {
    // (the rooms you walk into: one model each, export_rooms.mjs)
    if (j.contains("play") && j["play"].contains("rooms") && j["play"]["rooms"].is_object())
      for (auto it = j["play"]["rooms"].begin(); it != j["play"]["rooms"].end(); ++it)
        if (it.value().contains("parts")) {
          // (the parts that cast no shadow in the web room, the shop's walls, floor and ceiling: a model of their own,
          // "<room>:noshadow", drawn without casting; the daylight comes in over the walls as there)
          nlohmann::json cast = nlohmann::json::array(), lit = nlohmann::json::array();
          // (Dec 31 2026, the user: "make the garage look a lot better its so plane") the Werkstatt is a building of its own
          // now (game/werkstatt: rooms/werk_*): of the exported one only the
          // sign at the road stays (ramp and forecourt: world/village_paving)
          if (it.key() == "werkstatt" && it.value().contains("site")) {
            const nlohmann::json& S = it.value()["site"];
            const double ax = S["ax"], az = S["az"], fx = S["fx"], fz = S["fz"], rot = it.value().value("atRot", 0.0), c = std::cos(rot), s = std::sin(rot);
            for (auto& p : it.value()["parts"]) {
              const size_t vOff = p["vOff"], iOff = p["iOff"], tris = p["tris"], w = p.value("i16", false) ? 2 : 4;
              if (vOff + p["verts"].get<size_t>() * 28 > bin.size() || iOff + tris * 3 * w > bin.size()) continue;
              size_t kept = 0;
              for (size_t t = 0; t < tris; t++) {
                bool stays = true;
                for (int k = 0; k < 3 && stays; k++) {
                  uint32_t i = 0;
                  std::memcpy(&i, bin.data() + iOff + (t * 3 + size_t(k)) * w, w);
                  vec3 v;
                  std::memcpy(&v, bin.data() + vOff + size_t(i) * 28, 12);
                  const double x = v.x * c + v.z * s, z = v.z * c - v.x * s, lx = x * ax + z * az, lz = x * fx + z * fz;
                  stays = std::hypot(lx - 1.5, lz - 9.1) < 1.6;
                }
                if (stays) { std::memmove(bin.data() + iOff + kept * 3 * w, bin.data() + iOff + t * 3 * w, 3 * w); kept++; }
              }
              p["tris"] = kept;
            }
          }
          // (the chalets' plates: the numbers by the old houses' doors go (game/chalet_houses has the new ones), the mailboxes'
          // and the parking signs' stay, 8 mm before their metal: at 2 mm they sank into it from a few metres off)
          if (it.key() == "chalet_village" && !it.value()["parts"].empty()) {
            auto& p = it.value()["parts"].back();
            const size_t vOff = p["vOff"], iOff = p["iOff"], verts = p["verts"], tris = p["tris"];
            if (verts % 6 == 0 && tris * 3 == verts && p.value("i16", false) && vOff + verts * 28 <= bin.size() && iOff + tris * 6 <= bin.size()) {
              size_t kept = 0;
              for (size_t q = 0; q < verts / 6; q++) {
                vec3 lo(1e9f), hi(-1e9f);
                for (size_t k = 0; k < 6; k++) { vec3 v; std::memcpy(&v, bin.data() + vOff + (q * 6 + k) * 28, 12); lo = glm::min(lo, v); hi = glm::max(hi, v); }
                const float h = hi.y - lo.y;
                if (std::fabs(h - 0.17f) < 0.006f) continue;
                for (size_t k = 0; k < 6; k++) {
                  uint8_t* at = bin.data() + vOff + (q * 6 + k) * 28;
                  vec3 v; std::memcpy(&v, at, 12);
                  int8_t n[3]; std::memcpy(n, at + 12, 3);
                  v += vec3(n[0], n[1], n[2]) / 127.f * 0.008f; std::memcpy(at, &v, 12);
                  const uint16_t i = uint16_t(q * 6 + k); std::memcpy(bin.data() + iOff + kept * 2, &i, 2); kept++;
                }
              }
              p["tris"] = kept / 3;
            }
          }
          for (auto& p : it.value()["parts"]) (p.value("noShadow", 0) ? lit : cast).push_back(p);
          for (int pass = 0; pass < 2; pass++) {
            const nlohmann::json& parts = pass ? lit : cast;
            if (parts.empty()) continue;
            auto rm = partsModel(parts, bin, mats, it.key() == "towtruck" || it.key() == "shop_skis" || it.key() == "chalet_village");   // (seen from outside, from far too)
            if (!rm) continue;
            // (three.js draws a Meshy prop's emissive map x its factor 1: the GLB's own map. Not always a copy of the
            // albedo: the jacket rail's is black but for a few labels; lit by their own colours the jackets went pale)
            for (Material& q : rm->materials) if (q.baseTex && !q.emissiveTex && q.emissive.x > 0.99f && q.emissive.y > 0.99f && q.emissive.z > 0.99f) q.emissiveTex = q.glbEmissiveTex ? q.glbEmissiveTex : q.baseTex;
            // (the shop's boards painted on canvases, the walls', the floor's, the ceiling's: large, no lettering; their
            // relief from their own shading, Material::bump)
            if (it.key() == "shop") {
              std::vector<uint32_t> boards;
              for (auto& p : parts) {
                const int mi = p.value("mat", -1);
                if (mi < 0 || size_t(mi) >= j["materials"].size()) continue;
                const auto& m = j["materials"][size_t(mi)];
                if (m["glb"].is_object() || !m.contains("map") || !m["map"].is_object()) continue;
                const int id = m["map"]["canvas"];
                auto c = j["canvases"].find(std::to_string(id));
                if (c == j["canvases"].end() || c->value("w", 0) < 512 || c->value("h", 0) < 512 || (*c)["ops"].dump().find("\"fillText\"") != std::string::npos) continue;
                if (size_t(mi) < mats.size() && mats[size_t(mi)].baseTex) boards.push_back(mats[size_t(mi)].baseTex.id);
              }
              for (Material& q : rm->materials) if (q.baseTex && std::find(boards.begin(), boards.end(), q.baseTex.id) != boards.end()) q.bump = 2.5f;
            }
            rooms_.push_back({pass ? it.key() + ":noshadow" : it.key(), rm});
          }
        }
    pjson_ = jp; pbin_ = std::move(bin); pmats_ = mats;
  }
  return true;
}

void Resort::releaseLoadData() {
  tjson_.reset(); pjson_.reset();
  std::vector<uint8_t>().swap(tbin_);
  std::vector<uint8_t>().swap(pbin_);
  std::vector<Material>().swap(tmats_);
  std::vector<Material>().swap(pmats_);
}

void Resort::rebuild(const dvec3& cam) {
  lastBuild_ = cam;
  strayBuilt_ = stray_;
  buildIn_ = 60;
  for (PropSet& ps : props_) {
    const double R = double(ps.radius), farD = std::max(900.0, R * 120) * lodScale;
    if (!ps.known && ps.model) {
      const std::vector<float> e = ps.model->strays();
      if (!e.empty()) {
        ps.known = true;
        ps.levels = std::min(int(e.size()), LEVELS);
        ps.parts = 0;
        for (int l = 0; l < ps.levels; l++) { ps.err[l] = e[size_t(l)]; ps.tris[l] = 0; }
        for (const Node& n : ps.model->nodes) if (n.mesh >= 0) for (const Primitive& p : ps.model->meshes[size_t(n.mesh)].primitives) {
          const auto& L = p.levels();
          for (int l = 0; l < ps.levels; l++) ps.tris[l] += L[std::min(size_t(l), L.size() - 1)].count / 3;
          ps.parts++;
        }
      }
    }
    if (ps.known) {
      // (each as light as it can be without the difference being seen: engine/lighten. Measured from the nearest point of it
      // four metres on, by then this is worked out again)
      for (Cell& c : ps.cells) {
        if (c.band.size() != c.inst.size()) c.band.assign(c.inst.size(), 255);
        if (c.size.size() != c.inst.size()) {
          c.size.clear();
          for (const glm::dmat4& M : c.inst) c.size.push_back(float(std::max({glm::length(dvec3(M[0])), glm::length(dvec3(M[1])), glm::length(dvec3(M[2]))})));
        }
        for (size_t i = 0; i < c.inst.size(); i++) {
          if (c.band[i] == DOWN) continue;
          const double d = glm::length(dvec3(c.inst[i][3]) - cam), can = (d - double(ps.reach) - 4) * double(stray_);
          uint8_t b = 0;
          if (d > farD || (ps.until > 0 && d - double(ps.reach) > ps.until)) b = OFF;
          else while (b + 1 < ps.levels && double(ps.err[b + 1] * c.size[i]) <= can) b++;
          c.band[i] = b;
        }
      }
      continue;
    }
    double D[3] = {std::max(150.0, R * 12) * lodScale, farD, farD};   // (up to where each level is drawn)
    // (the detailed ones - a house of a hundred thousand triangles, a street lamp of twenty-five thousand: full detail
    // while you stand before them, then their lighter copies step by step, each where what it leaves out is a pixel or
    // two; a village street of forty houses and sixty lamps was several million triangles a frame, and again for each shadow map)
    if (ps.model) {
      size_t t0 = 0, n = 1;
      for (const Mesh& m : ps.model->meshes) for (const Primitive& p : m.primitives) if (!p.lods.empty()) { t0 += p.lods[0].count / 3; n = std::max(n, p.lods.size()); }
      const double k = std::max(0.8, double(lodScale));
      if (n > 2) {
        // (a prop's third level is a coarse one: only where it always was; a house has a fourth for the far slopes)
        const bool own = ps.model->ownLods;
        const double near0 = t0 > 60000 ? std::max(45.0, R * 2.5) * k : t0 > 3000 ? std::max(22.0, R * 6) * k : D[0], far0 = D[0];
        D[0] = std::min(D[0], near0);
        D[1] = n > 3 || own ? std::max(D[0] * 2.4, R * 9 * k) : far0;
        D[2] = n > 3 ? std::max(D[1] * 2.4, R * 28 * k) : farD;
      } else if (n == 2 && t0 > 60000) D[0] = std::min(D[0], std::max(45.0, R * 2.5) * k);
    }
    for (Cell& c : ps.cells) {
      if (c.band.size() != c.inst.size()) c.band.assign(c.inst.size(), 255);
      for (size_t i = 0; i < c.inst.size(); i++) {
        if (c.band[i] == DOWN) continue;   // (knocked over: knockProp)
        const double d = glm::length(dvec3(c.inst[i][3]) - cam);
        const uint8_t b = d > farD || (ps.until > 0 && d - double(ps.reach) > ps.until) ? OFF : d < D[0] ? 0 : d < D[1] ? 1 : d < D[2] ? 2 : 3;
        c.band[i] = b;
      }
    }
  }
}

// (band DOWN: knocked over, not drawn until standProp)
int64_t Resort::knockProp(double x, double z, double reach, double maxR, KnockedProp& out) {
  int64_t best = -1;
  double bd = reach * reach;
  for (size_t si = 0; si < props_.size(); si++) {
    const PropSet& ps = props_[si];
    if (!ps.model) continue;
    const double half = glm::length(dvec3(ps.model->bmax - ps.model->bmin)) * 0.5;
    for (size_t ci = 0; ci < ps.cells.size(); ci++) {
      const Cell& c = ps.cells[ci];
      if (x < c.bmin.x - reach || x > c.bmax.x + reach || z < c.bmin.z - reach || z > c.bmax.z + reach) continue;
      for (size_t i = 0; i < c.inst.size(); i++) {
        const double dx = c.inst[i][3][0] - x, dz = c.inst[i][3][2] - z, d2 = dx * dx + dz * dz;
        if (d2 >= bd || (i < c.band.size() && c.band[i] == DOWN)) continue;
        if (half * std::cbrt(std::fabs(glm::determinant(glm::dmat3(c.inst[i])))) > maxR) continue;   // (a pole, a sign, a lamp: not a building)
        bd = d2; best = int64_t((si << 40) | (ci << 20) | i);
      }
    }
  }
  if (best < 0) return -1;
  return hideHandle(best, out);
}

int64_t Resort::hideHandle(int64_t h, KnockedProp& out) {
  if (h < 0 || size_t(h >> 40) >= props_.size()) return -1;
  PropSet& ps = props_[size_t(h >> 40)];
  if (size_t((h >> 20) & 0xfffff) >= ps.cells.size()) return -1;
  Cell& c = ps.cells[size_t((h >> 20) & 0xfffff)];
  const size_t i = size_t(h & 0xfffff);
  if (i >= c.inst.size()) return -1;
  if (c.band.size() != c.inst.size()) c.band.assign(c.inst.size(), 255);
  if (c.band[i] == DOWN) return -1;   // (down already)
  out.model = ps.model; out.M = c.inst[i]; out.radius = ps.radius; out.handle = h;
  c.band[i] = DOWN;
  return h;
}

int64_t Resort::hideAt(const std::string& model, const dvec3& at) {
  for (size_t p = 0; p < props_.size(); p++) {
    const PropSet& ps = props_[p];
    if (!ps.model || ps.model->name != model) continue;
    for (size_t c = 0; c < ps.cells.size(); c++) for (size_t i = 0; i < ps.cells[c].inst.size(); i++)
      if (glm::length(dvec3(ps.cells[c].inst[i][3]) - at) < 0.5) { KnockedProp kp; const int64_t h = hideHandle(int64_t(p) << 40 | int64_t(c) << 20 | int64_t(i), kp); lastBuild_ = dvec3(1e18); return h; }
  }
  return -1;
}

void Resort::showAgain(int64_t h) {
  if (h < 0 || size_t(h >> 40) >= props_.size()) return;
  PropSet& ps = props_[size_t(h >> 40)];
  if (size_t((h >> 20) & 0xfffff) >= ps.cells.size()) return;
  Cell& c = ps.cells[size_t((h >> 20) & 0xfffff)];
  if (const size_t i = size_t(h & 0xfffff); i < c.band.size()) { c.band[i] = 255; lastBuild_ = dvec3(1e18); }
}

bool Resort::partMatrix(int64_t h, glm::dmat4& M, vec3& bmin, vec3& bmax) const {
  if (h < 0 || size_t(h >> 40) >= props_.size()) return false;
  const PropSet& ps = props_[size_t(h >> 40)];
  if (size_t((h >> 20) & 0xfffff) >= ps.cells.size() || !ps.model) return false;
  const Cell& c = ps.cells[size_t((h >> 20) & 0xfffff)];
  if (size_t(h & 0xfffff) >= c.inst.size()) return false;
  M = c.inst[size_t(h & 0xfffff)]; bmin = ps.model->bmin; bmax = ps.model->bmax;
  return true;
}

void Resort::hideParts(const BreakParts& b, std::vector<KnockedProp>& out) {
  for (int64_t h : b.parts) {
    KnockedProp kp;
    if (hideHandle(h, kp) >= 0) out.push_back(std::move(kp));
  }
}

void Resort::standProp(int64_t h) {
  if (h < 0 || size_t(h >> 40) >= props_.size()) return;
  PropSet& ps = props_[size_t(h >> 40)];
  if (size_t((h >> 20) & 0xfffff) >= ps.cells.size()) return;
  Cell& c = ps.cells[size_t((h >> 20) & 0xfffff)];
  const size_t i = size_t(h & 0xfffff);
  if (i >= c.band.size() || c.band[i] != DOWN) return;
  c.band[i] = 0;   // (its band again at the next rebuild; near you: the full model at once)
}

void Resort::update(double dt, const dvec3& cam) {
  (void)dt;   // (the lifts are moved by the game before the rider is seated: Lifts::update)
  if (--buildIn_ <= 0) {   // (the lighter copies come one by one from the workers)
    buildIn_ = 60;
    for (const PropSet& ps : props_) if (!ps.known && ps.model && !ps.model->strays().empty()) { lastBuild_ = dvec3(1e18); break; }
  }
  if (glm::length(cam - lastBuild_) > 4 || std::fabs(stray_ - strayBuilt_) > strayBuilt_ * 0.12f) rebuild(cam);
  streamChunks(cam, false);
}

// (Phase 7) chunks within loadRadius uploaded (nearest first, up to ~6 MB a frame unless `all`), past +400 m released
void Resort::streamChunks(const dvec3& cam, bool all) {
  const double inR = loadRadius(), outR = inR + 400;
  std::vector<std::pair<double, size_t>> want;
  for (size_t i = 0; i < chunks_.size(); i++) {
    Chunk& c = chunks_[i];
    double d = glm::length(glm::clamp(cam, c.bmin, c.bmax) - cam);
    if (c.model && d > outR) {
      for (auto& mesh : c.model->meshes)
        for (auto& p : mesh.primitives) { dev_.destroy(p.input); dev_.destroy(p.vbo); dev_.destroy(p.ibo); }
      c.model.reset();
      stream_.loaded--; stream_.gpuBytes -= c.verts * 28 + c.tris * 12; stream_.releases++;
    } else if (!c.model && d < inR) want.push_back({d, i});
  }
  std::sort(want.begin(), want.end());
  auto make = [&](size_t i, const std::vector<uint8_t>& raw) {
    Chunk& c = chunks_[i];
    nlohmann::json m = {{"verts", c.verts}, {"tris", c.tris}, {"vOff", 0}, {"iOff", c.verts * 28}, {"i16", c.i16}};
    c.model = modelFromBin(dev_, raw.data(), raw.size(), m, c.mat);
    if (!c.model) return false;
    c.model->name = c.what;
    stream_.loaded++; stream_.gpuBytes += c.verts * 28 + c.tris * 12; stream_.uploads++;
    return true;
  };
  if (all) {   // (the load: everything in range now, here)
    std::vector<uint8_t> raw;
    for (auto& [d, i] : want) {
      Chunk& c = chunks_[i];
      auto u = unpacking_.find(i);
      if (u != unpacking_.end()) { raw = u->second.get(); unpacking_.erase(u); }
      else { raw.resize(c.raw); if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), c.packed.data(), c.packed.size()))) continue; }
      make(i, raw);
    }
    return;
  }
  // in play: the zstd frames are unpacked on worker threads (a few ahead, nearest first); what is ready is uploaded,
  // up to ~6 MB a frame (the decompression on this thread took up to tens of ms in one frame)
  for (auto& [d, i] : want) {
    if (unpacking_.size() >= 8) break;
    if (unpacking_.count(i)) continue;
    const Chunk& c = chunks_[i];
    const uint8_t* src = c.packed.data();
    const size_t n = c.packed.size(), rawN = c.raw;
    unpacking_[i] = std::async(std::launch::async, [src, n, rawN]() {
      std::vector<uint8_t> raw(rawN);
      if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), src, n))) raw.clear();
      return raw;
    });
  }
  size_t spent = 0;
  for (auto it = unpacking_.begin(); it != unpacking_.end();) {
    if (spent > (size_t(6) << 20)) break;
    if (it->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
    const size_t i = it->first;
    std::vector<uint8_t> raw = it->second.get();
    it = unpacking_.erase(it);
    Chunk& c = chunks_[i];
    if (raw.empty() || c.model || glm::length(glm::clamp(cam, c.bmin, c.bmax) - cam) >= inR) continue;   // (out of range again meanwhile)
    if (make(i, raw)) spent += c.raw;
  }
}

void Resort::sweepClearance(const std::function<bool(const dvec3&, const dvec3&)>& near, const std::function<bool(const dvec3&)>& inside,
                            const std::function<void(const dvec3&, const std::string&)>& hit) const {
  std::vector<uint8_t> raw;
  std::set<int64_t> seen;
  auto report = [&](const dvec3& p, const std::string& what, size_t id) {
    const int64_t k = (int64_t(std::floor(p.x / 4)) * 73856093) ^ (int64_t(std::floor(p.z / 4)) * 19349663) ^ int64_t(id * 83492791u);
    if (seen.insert(k).second) hit(p, what);
  };
  for (size_t ci = 0; ci < chunks_.size(); ci++) {
    const Chunk& c = chunks_[ci];
    if (!near(c.bmin, c.bmax)) continue;
    raw.resize(c.raw);
    if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), c.packed.data(), c.packed.size()))) continue;
    auto vert = [&](uint32_t i) { vec3 q; std::memcpy(&q, raw.data() + size_t(i) * 28, 12); return c.origin + dvec3(q); };
    const uint8_t* ib = raw.data() + c.verts * 28;
    for (size_t t = 0; t < c.tris; t++) {
      uint32_t i0, i1, i2;
      if (c.i16) { const uint16_t* s = reinterpret_cast<const uint16_t*>(ib) + t * 3; i0 = s[0]; i1 = s[1]; i2 = s[2]; }
      else { const uint32_t* s = reinterpret_cast<const uint32_t*>(ib) + t * 3; i0 = s[0]; i1 = s[1]; i2 = s[2]; }
      const dvec3 a = vert(i0), b = vert(i1), d = vert(i2);
      if (!near(glm::min(a, glm::min(b, d)), glm::max(a, glm::max(b, d)))) continue;
      // points over the triangle every ~0.3 m
      const double e = std::max({glm::length(b - a), glm::length(d - a), glm::length(d - b)});
      const int n = std::clamp(int(std::ceil(e / 0.3)), 1, 200);
      bool any = false;
      for (int u = 0; u <= n && !any; u++)
        for (int v = 0; u + v <= n && !any; v++) {
          const dvec3 p = a + (b - a) * (double(u) / n) + (d - a) * (double(v) / n);
          if (inside(p)) { report(p, c.what, ci); any = true; }
        }
    }
  }
  for (size_t pi = 0; pi < props_.size(); pi++) {
    const PropSet& ps = props_[pi];
    if (!ps.model) continue;
    const vec3 lo = ps.model->bmin, hi = ps.model->bmax;
    for (const Cell& cell : ps.cells)
      for (const glm::dmat4& M : cell.inst) {
        // the instance's box (model bounds) sampled every ~0.3 m
        const dvec3 o(M[3]);
        const double r = glm::length(dvec3(hi - lo)) * std::max({glm::length(dvec3(M[0])), glm::length(dvec3(M[1])), glm::length(dvec3(M[2]))});
        if (!near(o - dvec3(r), o + dvec3(r))) continue;
        int nx = std::clamp(int(std::ceil((hi.x - lo.x) / 0.3f)), 1, 60), ny = std::clamp(int(std::ceil((hi.y - lo.y) / 0.3f)), 1, 60), nz = std::clamp(int(std::ceil((hi.z - lo.z) / 0.3f)), 1, 60);
        bool any = false;
        for (int x = 0; x <= nx && !any; x++) for (int y = 0; y <= ny && !any; y++) for (int z = 0; z <= nz && !any; z++) {
          const dvec3 p = dvec3(M * glm::dvec4(lo.x + (hi.x - lo.x) * x / nx, lo.y + (hi.y - lo.y) * y / ny, lo.z + (hi.z - lo.z) * z / nz, 1));
          if (inside(p)) { report(p, ps.what, 1000000 + pi); any = true; }
        }
      }
  }
}

// a window's view: the props in its frustum (or casting into it: their box stretched away from the sun as far as a
// shadow of their height falls), one batch per prop set, each in the LOD band it has outdoors (the cells' batches
// hold every instance of a set in a cell, whichever way you look: the village's 20k-triangle props by the hundred)
void Resort::submitPropsView(Renderer& r) {
  if (viewProps_.size() != props_.size()) viewProps_.resize(props_.size());
  const dvec3 cam = r.camera().pos, o = glm::floor(cam);
  const vec3 L = r.lighting().sunDir;
  const vec3 sh = L.y > 0.05f ? -L / std::max(0.25f, L.y) : vec3(0);
  static std::vector<MatrixInstanceBatch::Inst> l[LEVELS];
  for (size_t si = 0; si < props_.size(); si++) {
    const PropSet& ps = props_[si];
    if (!ps.model) continue;
    for (auto& v : l) v.clear();
    const dvec3 e(ps.radius);
    for (const Cell& c : ps.cells) {
      if (c.band.size() != c.inst.size()) continue;
      const dvec3 mn = c.bmin - e, mx = c.bmax + e;
      const bool cellVis = r.visible(mn, mx), cellCast = ps.shadow && r.castsShadow(mn, mx);
      if (!cellVis && !cellCast) continue;
      for (size_t i = 0; i < c.inst.size(); i++) {
        if (c.band[i] >= LEVELS) continue;
        const dvec3 p(c.inst[i][3]);
        bool in = cellVis && r.visible(p - e, p + e);
        if (!in && cellCast && sh != vec3(0)) {
          const dvec3 d = dvec3(sh * float(2 * ps.radius));
          in = r.visible(glm::min(p - e, p - e + d), glm::max(p + e, p + e + d));
        }
        if (!in) continue;
        l[c.band[i]].push_back(MatrixInstanceBatch::pack(c.inst[i], o));
      }
    }
    ViewProps& v = viewProps_[si];
    size_t need = 0;
    for (const auto& q : l) need = std::max(need, q.size());
    if (need > v.cap) {   // (grown in steps; the old batches' buffers freed)
      for (MatrixInstanceBatch& b : v.lod) b.release(dev_);
      v.cap = uint32_t(std::max<size_t>(64, need * 2));
      for (MatrixInstanceBatch& b : v.lod) b.init(dev_, *ps.model, v.cap);
    }
    if (!v.cap) continue;
    for (int k = 0; k < LEVELS; k++) {
      v.lod[k].upload(dev_, l[k]);
      if (!l[k].empty()) r.submitInstances(v.lod[k], o, k, ps.shadow);
    }
  }
}

void Resort::drawGather(Renderer& r, const PropSet& ps, Gather& g, const std::vector<uint32_t>& ids, const dvec3& o, int level, int cascade) {
  if (ids.empty()) return;
  const dvec3 cam = r.camera().pos;
  double best = 1e30;
  for (uint32_t id : ids) { const dvec3 d = dvec3(ps.cells[id >> 20].inst[id & 0xfffff][3]) - cam; best = std::min(best, glm::dot(d, d)); }
  if (g.at != o || g.ids != ids) {
    if (ids.size() > g.cap) {
      g.b.release(dev_);
      g.cap = uint32_t(std::max<size_t>(4, ids.size() * 3 / 2));
      g.b.init(dev_, *ps.model, g.cap);
    }
    static std::vector<MatrixInstanceBatch::Inst> pk;
    pk.clear();
    for (uint32_t id : ids) pk.push_back(MatrixInstanceBatch::pack(ps.cells[id >> 20].inst[id & 0xfffff], o));
    g.b.upload(dev_, pk);
    g.ids = ids; g.at = o;
  }
  g.b.off = std::max(0.f, float(std::sqrt(best)) - ps.reach);
  r.submitInstances(g.b, o, level, cascade >= 0, nullptr, cascade < 0, cascade);
}

void Resort::submitProps(Renderer& r) {
  if (propDraw_.size() != props_.size()) { propDraw_.clear(); propDraw_.resize(props_.size()); }
  const dvec3 cam = r.camera().pos, o = glm::floor(cam / 64.0) * 64.0;
  const int nC = std::min(4, r.shadowCascades());
  stray_ = r.strayPerMetre();
  static std::vector<uint32_t> see[LEVELS], cast[LEVELS][4];
  for (size_t si = 0; si < props_.size(); si++) {
    const PropSet& ps = props_[si];
    if (!ps.model) continue;
    for (int l = 0; l < LEVELS; l++) { see[l].clear(); for (int c = 0; c < 4; c++) cast[l][c].clear(); }
    // (Dec 23) buildings cast into every cascade, near and far copies alike: small props stop at the near cascades, and
    // with Balanced's two that left the houses unshadowed beyond ~17 m, with a half-lit weave of pixels where the near
    // cascade hands over
    const bool big = ps.radius > 4;
    const int nK = big ? nC : std::min(nC, nC >= 3 ? 2 : 1);
    const float R = std::max(ps.radius, ps.reach), castR = std::max(150.f, ps.radius * 12) * lodScale;
    bool any = false;
    for (size_t ci = 0; ci < ps.cells.size(); ci++) {
      const Cell& c = ps.cells[ci];
      if (c.band.size() != c.inst.size()) continue;
      const dvec3 e(c.radius), mn = c.bmin - e, mx = c.bmax + e;
      const bool vis = r.visible(mn, mx), sh = ps.shadow && r.castsShadow(mn, mx);
      if (!vis && !sh) continue;
      for (size_t i = 0; i < c.inst.size(); i++) {
        if (c.band[i] >= LEVELS) continue;
        const int b = std::min(int(c.band[i]), ps.levels - 1);
        const vec3 p = vec3(dvec3(c.inst[i][3]) - cam);
        const uint32_t id = uint32_t(ci << 20 | i);
        if (vis && r.sphereVisible(p, R)) { see[b].push_back(id); any = true; }
        // (a small prop's second level still stands within the near cascades: it casts as the full one does)
        if (sh && (big || (ps.known ? glm::dot(p, p) < castR * castR : c.band[i] <= 1))) for (int k = 0; k < nK; k++) if (r.sphereInCascade(p, R, k)) { cast[b][k].push_back(id); any = true; }
      }
    }
    if (!any) continue;
    if (!propDraw_[si]) propDraw_[si] = std::make_unique<PropDraw>();
    PropDraw& D = *propDraw_[si];
    if (ps.known) {
      // (each level is an order for each of the parts: only where it saves two thousand triangles an order; else they go along with the finer one)
      auto fewer = [&](auto&& list, int parts) {
        for (int b = ps.levels - 1; b > 0; b--) {
          std::vector<uint32_t>& q = list(b);
          int a = b - 1;
          while (a > 0 && list(a).empty()) a--;
          if (q.empty() || list(a).empty() || double(q.size()) * double(ps.tris[a] - ps.tris[b]) > 2000.0 * parts) continue;
          list(a).insert(list(a).end(), q.begin(), q.end());
          q.clear();
        }
      };
      fewer([&](int l) -> std::vector<uint32_t>& { return see[l]; }, ps.parts);
      for (int k = 0; k < nK; k++) fewer([&](int l) -> std::vector<uint32_t>& { return cast[l][k]; }, 1);
    }
    for (int l = 0; l < LEVELS; l++) {
      drawGather(r, ps, D.see[l], see[l], o, l, -1);
      for (int k = 0; k < nK; k++) drawGather(r, ps, D.cast[l][k], cast[l][k], o, big && !ps.known ? l + 1 : l, k);   // (a building's lighter copy casts, as submitModel)
    }
  }
}

void Resort::submit(Renderer& r, bool props, bool meshes, bool view) {
  const dvec3 cam = r.camera().pos;
  if (props) { if (view) submitPropsView(r); else submitProps(r); }
  if (meshes) {
    for (const Chunk& c : chunks_) {
      if (!c.model) continue;
      dvec3 q = glm::clamp(cam, c.bmin, c.bmax);
      double d = glm::length(q - cam);
      if (d > 1800 * lodScale) continue;
      bool vis = r.visible(c.bmin, c.bmax), cast = c.shadow && d < 300 && r.castsShadow(c.bmin, c.bmax);
      if (!vis && !cast) continue;
      r.submitModel(*c.model, c.origin, mat4(1), nullptr, cast, 0, vis);
    }
    for (const Placed& p : stations_) {
      double d = glm::length(p.pos - cam);
      if (d > 3000 * lodScale) continue;
      dvec3 ext(p.radius);
      bool vis = r.visible(p.pos - ext, p.pos + ext), cast = r.castsShadow(p.pos - ext, p.pos + ext);
      if (!vis && !cast) continue;
      r.submitModel(*p.model, p.pos, p.local, nullptr, cast, 0, vis);
    }
  }
  lifts_.submit(r, cam);
}

} // namespace sl
