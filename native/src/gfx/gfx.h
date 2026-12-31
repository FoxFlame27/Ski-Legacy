// gfx: the thin rendering interface the engine draws through.
//
// It mirrors what modern explicit APIs have in common (buffers, textures, programs, vertex input layouts, render
// targets, fixed-function state, indexed / instanced draws) at the level the game needs, so that an NVN (Nintendo
// Switch) or Vulkan backend can replace the OpenGL 4.1 one (gfx/gl/) without touching the renderer above it.
// Handles are plain integers; 0 is "none". Programs are created from GLSL 410 sources today; another backend would
// take precompiled shader binaries keyed by the same program names.
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sl::gfx {

struct Buffer { uint32_t id = 0; explicit operator bool() const { return id != 0; } };
struct Texture { uint32_t id = 0; explicit operator bool() const { return id != 0; } };
struct Program { uint32_t id = 0; explicit operator bool() const { return id != 0; } };
struct VertexInput { uint32_t id = 0; explicit operator bool() const { return id != 0; } };
struct RenderTarget { uint32_t id = 0; explicit operator bool() const { return id != 0; } }; // 0 = the window

enum class BufferUsage : uint8_t { Vertex, Index, Uniform };
enum class AttribType : uint8_t { Float, UByte, UShort, Short, Byte, Int1010102 };   // (Int1010102: 4 components in 4 bytes, 10 10 10 2 bits)
enum class IndexType : uint8_t { U16, U32 };
enum class TexFormat : uint8_t { RGBA8, SRGBA8, RGBA16F, R8, Depth24, Depth32F, R16F, RG16F, R11G11B10F, RG8 };
enum class Filter : uint8_t { Nearest, Linear, Trilinear };
enum class Wrap : uint8_t { Repeat, Clamp };
enum class Cull : uint8_t { None, Back, Front };
// Max: per-channel max (trail stamps); Multiply: dst * src (fades); Premul: premultiplied alpha
enum class Blend : uint8_t { Opaque, Alpha, Additive, Max, Multiply, Premul };
enum class DepthTest : uint8_t { Off, Less, LessEqual, Equal };

struct VertexAttrib {
  uint32_t location = 0;      // shader input location
  uint32_t buffer = 0;        // index into the buffers given to createVertexInput
  int components = 3;
  AttribType type = AttribType::Float;
  bool normalized = false;
  uint32_t offset = 0, stride = 0;
  bool perInstance = false;   // advances once per instance (instancing)
};

struct TextureDesc {
  int width = 1, height = 1;
  TexFormat format = TexFormat::RGBA8;
  Filter filter = Filter::Trilinear;
  Wrap wrap = Wrap::Repeat;
  bool mipmaps = true;
  float anisotropy = 4;
  bool depthCompare = false;  // shadow map sampler (sampler2DShadow)
  bool pack = false;          // a picture that stays as it is (a sign, a board, a ground texture): block-compressed if packPictures() is on
};

struct PipelineState {
  DepthTest depth = DepthTest::Less;
  bool depthWrite = true;
  Cull cull = Cull::Back;
  Blend blend = Blend::Opaque;
  bool colorWrite = true;
  float depthBiasFactor = 0, depthBiasUnits = 0;  // polygon offset (shadow maps)
  bool alphaToCoverage = false; // MSAA: alpha-tested foliage gets smooth edges
};

struct DeviceInfo { std::string api, renderer, version; int maxAnisotropy = 1; int maxSamples = 1; int maxTextureSize = 4096; };

class Device {
public:
  virtual ~Device() = default;
  virtual const DeviceInfo& info() const = 0;

  // resources
  virtual Buffer createBuffer(BufferUsage usage, const void* data, size_t bytes, bool dynamic = false) = 0;
  /// an index buffer: kept in 16 bits where the indices fit (draw it as U32 all the same: the device knows)
  virtual Buffer createIndices(const uint32_t* idx, size_t n) = 0;
  /// other indices into the same vertices, in the same buffer (the vertex inputs made with it go on): as wide as it was made
  virtual void replaceIndices(Buffer b, const uint32_t* idx, size_t n) = 0;
  virtual void updateBuffer(Buffer b, const void* data, size_t bytes, size_t offset = 0) = 0;
  /// the same for a stretch no picture still in the making reads (its last one is some frames old): without waiting for them
  virtual void writeFresh(Buffer b, const void* data, size_t bytes, size_t offset) { updateBuffer(b, data, bytes, offset); }
  /// (gfx/defer_device) a number kept for something made later; nextId: what is made next gets that one
  virtual uint32_t reserveId() { return 0; }
  virtual void nextId(uint32_t id) { (void)id; }
  /// pictures finished so far (Renderer::endFrame)
  uint64_t frame = 0;
  /// The graphics driver makes the machine code for a program only when something is first drawn with it, once more for
  /// every way of blending, kind of picture drawn into and layout of the points: 20 to 200 ms in the middle of a run, each
  /// time something new comes into view. warm(): the ways in `list` (engine/warm_list.h) drawn once, nothing of it to be
  /// seen, for `seconds` at a time, from the `at`-th on; true once all are through. noteWays / ways: what has been drawn with
  /// so far, as such a list
  virtual bool warm(const char* list, size_t& at, double seconds) { (void)list; (void)at; (void)seconds; return true; }
  virtual void noteWays(bool on) { (void)on; }
  virtual std::string ways() const { return {}; }
  /// Replace the whole contents (orphans the old storage: safe while the GPU still reads it).
  virtual void replaceBuffer(Buffer b, const void* data, size_t bytes) = 0;
  virtual void destroy(Buffer b) = 0;
  /// (game/cardamage: a car body dented from its own vertices) the whole contents back on the CPU; false if unsupported
  virtual bool readBuffer(Buffer b, std::vector<uint8_t>& out) { (void)b; out.clear(); return false; }

  virtual Texture createTexture(const TextureDesc& d, const void* pixels) = 0;
  /// TextureDesc::pack pictures go to the graphics card block-compressed (BC1 / BC3 with their mips)
  virtual void packPictures(bool on) { (void)on; }
  virtual bool packing() const { return false; }
  /// (Phase 7) a block-compressed texture: BC1 (8 bytes a 4x4 block) or BC3 (16), sRGB or linear, every mip level given
  /// (d.format / d.mipmaps are ignored). supportsBC(srgb): whether the device takes them (else upload RGBA8).
  virtual bool supportsBC(bool srgb) const = 0;
  virtual Texture createCompressedTexture(const TextureDesc& d, bool bc3, bool srgb, const std::vector<std::vector<uint8_t>>& levels) = 0;
  /// a two-channel block-compressed texture (BC5 / RGTC2, 8 bits a pixel: tangent-space normal maps, x and y; the
  /// shader rebuilds z), every mip level given. supportsRG(): whether the device takes it
  virtual bool supportsRG() const { return false; }
  virtual Texture createCompressedTextureRG(const TextureDesc& d, const std::vector<std::vector<uint8_t>>& levels) { (void)d; (void)levels; return Texture{}; }
  /// a block-compressed texture's levels exchanged for others (w x h the first one's size; kind 0 BC1, 1 BC3, 2 BC5), its handle and
  /// its sampling kept: engine/tex_stream
  virtual void replaceCompressed(Texture t, int w, int h, int kind, bool srgb, const std::vector<std::vector<uint8_t>>& levels) { (void)t; (void)w; (void)h; (void)kind; (void)srgb; (void)levels; }
  virtual void destroy(Texture t) = 0;

  /// GLSL 410 sources; returns 0 (and logs) on a compile / link error.
  virtual Program createProgram(const char* name, const std::string& vs, const std::string& fs) = 0;
  int badPrograms = 0;   // how many didn't compile or link (the self-test fails with any: what they draw is simply missing)
  virtual void destroy(Program p) = 0;

  virtual VertexInput createVertexInput(const std::vector<VertexAttrib>& attribs, const std::vector<Buffer>& buffers,
                                        Buffer indexBuffer) = 0;
  virtual void destroy(VertexInput v) = 0;

  /// Off-screen target: optional colour texture (format) and depth texture. Either may be "none" via `withColor`.
  virtual RenderTarget createRenderTarget(int w, int h, bool withColor, TexFormat color, bool withDepth, TexFormat depth,
                                          bool depthCompare = false) = 0;
  /// Multisampled target (renderbuffers: not sampleable): draw into it, then resolve() into a plain target.
  virtual RenderTarget createRenderTargetMS(int w, int h, int samples, TexFormat color, TexFormat depth) = 0;
  /// Copies (resolves) colour and / or depth of src into dst (same size).
  virtual void resolve(RenderTarget src, RenderTarget dst, int w, int h, bool color, bool depth) = 0;
  /// Mip chain of a texture from its level 0 (render targets: after drawing).
  virtual void generateMipmaps(Texture t) = 0;
  /// New pixels for a whole RGBA8 texture without mips, in place (its size as it was created).
  virtual void updateTexture(Texture t, int w, int h, const void* rgba8) = 0;
  /// Change a texture's sampling (filter, wrap, anisotropy); Trilinear needs mips (generateMipmaps).
  virtual void setSampling(Texture t, Filter f, Wrap w, float anisotropy) = 0;
  virtual Texture renderTargetColor(RenderTarget rt) const = 0;
  virtual Texture renderTargetDepth(RenderTarget rt) const = 0;
  virtual void destroy(RenderTarget rt) = 0;

  // frame
  virtual void bindRenderTarget(RenderTarget rt, int w, int h) = 0;
  virtual void clear(float r, float g, float b, float a, bool color, bool depth) = 0;
  /// Sub-rectangle of the bound target (shadow cascades in an atlas); scissored clears stay inside it.
  virtual void setViewport(int x, int y, int w, int h, bool scissor = false) = 0;
  /// Only this rectangle of the bound target is drawn (the viewport stays); w <= 0: the whole of it again.
  virtual void setScissor(int x, int y, int w, int h) = 0;
  virtual void setPipeline(const PipelineState& s) = 0;
  virtual void useProgram(Program p) = 0;
  virtual void bindTexture(int unit, Texture t) = 0;
  /// a depth texture read as plain values (no comparison, nearest) on this unit, beside its comparing binding
  /// elsewhere (PCSS's blocker search); a later bindTexture on the unit restores its own sampling
  virtual void bindDepthRaw(int unit, Texture t) { bindTexture(unit, t); }
  virtual void bindUniformBuffer(int binding, Buffer b) = 0;

  // uniforms of the program in use (looked up by name, cached)
  virtual void setInt(const char* name, int v) = 0;
  virtual void setFloat(const char* name, float v) = 0;
  virtual void setVec2(const char* name, const float* v) = 0;
  virtual void setVec3(const char* name, const float* v) = 0;
  virtual void setVec4(const char* name, const float* v) = 0;
  virtual void setMat4(const char* name, const float* m, int count = 1) = 0;
  virtual void setUniformBlock(const char* name, int binding) = 0;

  virtual void draw(VertexInput v, uint32_t vertexCount, uint32_t firstVertex = 0) = 0;
  virtual void drawIndexed(VertexInput v, IndexType t, uint32_t indexCount, uint32_t firstIndex = 0,
                           uint32_t instances = 1) = 0;

  /// Read back the window's pixels (RGBA8, bottom-up). For tests / screenshots.
  /// several runs of one vertex input's indices in one call, each with the vertex its indices count from (the ground's
  /// tiles, which all lie in one buffer: world/terrain)
  struct MultiDraw { uint32_t first = 0, count = 0, base = 0; };
  virtual void drawIndexedMulti(VertexInput v, const MultiDraw* d, uint32_t n) = 0;
  virtual void readPixels(int w, int h, std::vector<uint8_t>& rgba) = 0;
  virtual uint32_t drawCallsThisFrame() const = 0;
  virtual void resetFrameStats() = 0;
  // (Phase 7) the performance numbers the autotest prints: triangles drawn since the reset, GPU memory held
  virtual uint64_t trianglesThisFrame() const = 0;
  virtual size_t textureBytes() const = 0;
  virtual size_t bufferBytes() const = 0;
  /// (debug, the memory table) resources created from now on are counted under this tag; returns the tag before
  virtual std::string memTag(const std::string& tag) { (void)tag; return {}; }
  struct MemRow { std::string tag; size_t textures = 0, buffers = 0; int nTex = 0, nBuf = 0; };
  virtual std::vector<MemRow> memByTag() const { return {}; }
  /// (debug, the hitch hunt) GPU time per pass: gpuPass("shadow") ends the pass before and starts this one (nullptr:
  /// ends); the times come back a few frames later (timer queries). Off (and free) unless gpuTiming(true).
  virtual void gpuTiming(bool on) { (void)on; }
  /// a mark behind the orders given so far (0: this driver has none)
  virtual uint64_t mark() { return 0; }
  /// is the chip past it? seconds > 0: waits that long at most. (true: the mark is gone)
  virtual bool passed(uint64_t mark, double seconds) { (void)mark; (void)seconds; return true; }
  virtual void gpuPass(const char* name) { (void)name; }
  /// occlusion queries (does anything of what is drawn between begin and end pass the depth test?), a small ring of
  /// slots: occlusionResult is non-blocking: -1 while the GPU has not got there yet, else 0 / 1
  virtual void occlusionBegin(int slot) { (void)slot; }
  virtual void occlusionEnd() {}
  virtual int occlusionResult(int slot) { (void)slot; return 1; }
  struct GpuTime { std::string name; double mean = 0, max = 0; int n = 0; };
  virtual std::vector<GpuTime> gpuTimes() const { return {}; }
  virtual double gpuLastFrameMs() const { return 0; }
};

using GetProc = void* (*)(const char*);
/// Creates the OpenGL 4.1 core device on the current context. (Other backends: createNvnDevice / createVulkanDevice.)
std::unique_ptr<Device> createGLDevice(GetProc loader);

} // namespace sl::gfx
