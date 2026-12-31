// A device that only takes orders: what a worker thread makes with it (buffers, pictures, vertex layouts) gets its real
// number at once and is made by the real device later, on the main thread, a little in every frame. So a car's whole
// inside can be loaded beside the game instead of in one frame (Dec 30 2026, the user: "main important thing is no
// stutters"; "Buy" stood still for 0.7 s).
#pragma once
#include "engine/texcompress.h"
#include "gfx/gfx.h"
#include <chrono>
#include <deque>
#include <functional>
#include <mutex>

namespace sl::gfx {

class DeferDevice final : public Device {
public:
  explicit DeferDevice(Device& real) : real_(real) {}

  /// (the worker) something else for the main thread, in its turn; bytes: how much it sends to the graphics card
  void later(size_t bytes, std::function<void(Device&)> f) {
    std::lock_guard<std::mutex> l(mu_);
    todo_.push_back({bytes, std::move(f)});
  }
  uint32_t reserveId() override { return real_.reserveId(); }
  /// (the main thread) makes what waits, for so long and so many bytes at most (always one); true: nothing left
  bool bring(double seconds, size_t bytes) {
    const auto t0 = std::chrono::steady_clock::now();
    size_t sent = 0;
    for (;;) {
      Order o;
      {
        std::lock_guard<std::mutex> l(mu_);
        if (todo_.empty()) return true;
        if (sent && (sent + todo_.front().bytes > bytes || std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() > seconds)) return false;
        o = std::move(todo_.front());
        todo_.pop_front();
      }
      o.f(real_);
      sent += o.bytes + 1;
    }
  }

  const DeviceInfo& info() const override { return real_.info(); }
  bool supportsBC(bool srgb) const override { return real_.supportsBC(srgb); }
  bool supportsRG() const override { return real_.supportsRG(); }

  Buffer createBuffer(BufferUsage usage, const void* data, size_t bytes, bool dynamic) override {
    const uint32_t id = reserveId();
    auto d = data ? std::make_shared<std::vector<uint8_t>>(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + bytes) : nullptr;
    later(bytes, [=](Device& r) { r.nextId(id); r.createBuffer(usage, d ? d->data() : nullptr, bytes, dynamic); });
    return Buffer{id};
  }
  Buffer createIndices(const uint32_t* idx, size_t n) override {
    const uint32_t id = reserveId();
    auto d = std::make_shared<std::vector<uint32_t>>(idx, idx + n);
    later(n * 4, [=](Device& r) { r.nextId(id); r.createIndices(d->data(), n); });
    return Buffer{id};
  }
  void replaceIndices(Buffer b, const uint32_t* idx, size_t n) override {
    auto d = std::make_shared<std::vector<uint32_t>>(idx, idx + n);
    later(n * 4, [=](Device& r) { r.replaceIndices(b, d->data(), n); });
  }
  void updateBuffer(Buffer b, const void* data, size_t bytes, size_t offset) override {
    auto d = std::make_shared<std::vector<uint8_t>>(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + bytes);
    later(bytes, [=](Device& r) { r.updateBuffer(b, d->data(), bytes, offset); });
  }
  void replaceBuffer(Buffer b, const void* data, size_t bytes) override {
    auto d = std::make_shared<std::vector<uint8_t>>(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + bytes);
    later(bytes, [=](Device& r) { r.replaceBuffer(b, d->data(), bytes); });
  }
  void destroy(Buffer b) override { later(0, [=](Device& r) { r.destroy(b); }); }
  bool packing() const override { return real_.packing(); }
  Texture createTexture(const TextureDesc& d, const void* pixels) override {
    // (a picture that goes over compressed: compressed here, not on the main thread. The same test as GLDevice::createTexture)
    const bool srgb = d.format == TexFormat::SRGBA8;
    if (d.pack && packing() && pixels && d.mipmaps && d.filter == Filter::Trilinear && (srgb || d.format == TexFormat::RGBA8) && d.width >= 16 && d.height >= 16) {
      std::vector<std::vector<uint8_t>> levels;
      bool bc3 = false;
      compressBC(static_cast<const uint8_t*>(pixels), d.width, d.height, levels, bc3, 1);
      return createCompressedTexture(d, bc3, srgb, levels);
    }
    const uint32_t id = reserveId();
    const size_t px = d.format == TexFormat::R8 ? 1 : d.format == TexFormat::RG8 || d.format == TexFormat::R16F ? 2 : d.format == TexFormat::RGBA16F ? 8 : 4;
    const size_t bytes = size_t(d.width) * size_t(d.height) * px;
    auto p = pixels ? std::make_shared<std::vector<uint8_t>>(static_cast<const uint8_t*>(pixels), static_cast<const uint8_t*>(pixels) + bytes) : nullptr;
    later(bytes, [=](Device& r) { r.nextId(id); r.createTexture(d, p ? p->data() : nullptr); });
    return Texture{id};
  }
  Texture createCompressedTexture(const TextureDesc& d, bool bc3, bool srgb, const std::vector<std::vector<uint8_t>>& levels) override {
    const uint32_t id = reserveId();
    auto l = std::make_shared<std::vector<std::vector<uint8_t>>>(levels);
    later(sizeOf(*l), [=](Device& r) { r.nextId(id); r.createCompressedTexture(d, bc3, srgb, *l); });
    return Texture{id};
  }
  Texture createCompressedTextureRG(const TextureDesc& d, const std::vector<std::vector<uint8_t>>& levels) override {
    const uint32_t id = reserveId();
    auto l = std::make_shared<std::vector<std::vector<uint8_t>>>(levels);
    later(sizeOf(*l), [=](Device& r) { r.nextId(id); r.createCompressedTextureRG(d, *l); });
    return Texture{id};
  }
  void destroy(Texture t) override { later(0, [=](Device& r) { r.destroy(t); }); }
  VertexInput createVertexInput(const std::vector<VertexAttrib>& attribs, const std::vector<Buffer>& buffers, Buffer indexBuffer) override {
    const uint32_t id = reserveId();
    later(0, [=](Device& r) { r.nextId(id); r.createVertexInput(attribs, buffers, indexBuffer); });
    return VertexInput{id};
  }
  void destroy(VertexInput v) override { later(0, [=](Device& r) { r.destroy(v); }); }
  void generateMipmaps(Texture t) override { later(0, [=](Device& r) { r.generateMipmaps(t); }); }
  void setSampling(Texture t, Filter f, Wrap w, float a) override { later(0, [=](Device& r) { r.setSampling(t, f, w, a); }); }
  void updateTexture(Texture t, int w, int h, const void* rgba8) override {
    const size_t bytes = size_t(w) * size_t(h) * 4;
    auto p = std::make_shared<std::vector<uint8_t>>(static_cast<const uint8_t*>(rgba8), static_cast<const uint8_t*>(rgba8) + bytes);
    later(bytes, [=](Device& r) { r.updateTexture(t, w, h, p->data()); });
  }

  // nothing is drawn with it
  Program createProgram(const char*, const std::string&, const std::string&) override { return {}; }
  void destroy(Program) override {}
  RenderTarget createRenderTarget(int, int, bool, TexFormat, bool, TexFormat, bool) override { return {}; }
  RenderTarget createRenderTargetMS(int, int, int, TexFormat, TexFormat) override { return {}; }
  void resolve(RenderTarget, RenderTarget, int, int, bool, bool) override {}
  Texture renderTargetColor(RenderTarget) const override { return {}; }
  Texture renderTargetDepth(RenderTarget) const override { return {}; }
  void destroy(RenderTarget) override {}
  void bindRenderTarget(RenderTarget, int, int) override {}
  void clear(float, float, float, float, bool, bool) override {}
  void setViewport(int, int, int, int, bool) override {}
  void setScissor(int, int, int, int) override {}
  void setPipeline(const PipelineState&) override {}
  void useProgram(Program) override {}
  void bindTexture(int, Texture) override {}
  void bindUniformBuffer(int, Buffer) override {}
  void setInt(const char*, int) override {}
  void setFloat(const char*, float) override {}
  void setVec2(const char*, const float*) override {}
  void setVec3(const char*, const float*) override {}
  void setVec4(const char*, const float*) override {}
  void setMat4(const char*, const float*, int) override {}
  void setUniformBlock(const char*, int) override {}
  void draw(VertexInput, uint32_t, uint32_t) override {}
  void drawIndexed(VertexInput, IndexType, uint32_t, uint32_t, uint32_t) override {}
  void drawIndexedMulti(VertexInput, const MultiDraw*, uint32_t) override {}
  void readPixels(int, int, std::vector<uint8_t>& rgba) override { rgba.clear(); }
  uint32_t drawCallsThisFrame() const override { return 0; }
  void resetFrameStats() override {}
  uint64_t trianglesThisFrame() const override { return 0; }
  size_t textureBytes() const override { return 0; }
  size_t bufferBytes() const override { return 0; }

private:
  struct Order { size_t bytes = 0; std::function<void(Device&)> f; };
  static size_t sizeOf(const std::vector<std::vector<uint8_t>>& l) { size_t n = 0; for (const auto& q : l) n += q.size(); return n; }
  Device& real_;
  std::mutex mu_;
  std::deque<Order> todo_;
};

} // namespace sl::gfx
