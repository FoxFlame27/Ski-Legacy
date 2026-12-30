// A picture that changes while you look at it (the screens in the buses and trains): painted beside the game and put up
// when it is ready. Painted in the frame itself it held the game up for 50 ms, each time the speed on it changed.
#pragma once
#include "gfx/gfx.h"
#include <chrono>
#include <functional>
#include <future>
#include <string>
#include <vector>

namespace sl {

class LivePicture {
public:
  using Paint = std::function<std::vector<uint8_t>()>;   // RGBA8, the lowest row first; called on another thread
  /// what it is to show: `key` says it in short, a new one is painted when it changes (the one asked for last, once the
  /// one being painted is done). True in the frame a new picture is ready: texture() is another one from then on
  bool show(gfx::Device& dev, const std::string& key, int w, int h, const Paint& paint) {
    bool fresh = false;
    if (job_.valid() && job_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      const std::vector<uint8_t> px = job_.get();
      if (px.size() == size_t(w) * size_t(h) * 4) {
        gfx::TextureDesc d;
        d.width = w; d.height = h; d.format = gfx::TexFormat::SRGBA8; d.anisotropy = 8; d.wrap = gfx::Wrap::Clamp;
        if (tex_) dev.destroy(tex_);
        tex_ = dev.createTexture(d, px.data());
        fresh = true;
      }
    }
    if (key != key_ && !job_.valid()) { key_ = key; job_ = std::async(std::launch::async, paint); }
    return fresh;
  }
  gfx::Texture texture() const { return tex_; }
  const std::string& key() const { return key_; }

private:
  gfx::Texture tex_{};
  std::string key_;
  std::future<std::vector<uint8_t>> job_;
};

} // namespace sl
