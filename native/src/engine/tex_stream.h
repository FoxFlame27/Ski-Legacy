// Pictures by distance (what other games call texture streaming).
//
// A model's 2048 px map earns its memory only while you stand near the thing: 30 m away every pixel of the screen
// covers several of its own. So each big picture lies on the graphics card as a small copy (256 px), and the rest of it
// comes from the disk cache (AssetManager::texCacheDir: the block-compressed levels) as soon as something wearing it is
// near enough to show it. It stays while the pool has room; when there is none, whatever has gone unneeded the longest
// goes back to its small copy. The world's models held 1,320 MB of pictures before; the near ones need a fifth of that.
#pragma once
#include "gfx/gfx.h"
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace sl {

/// a picture's block-compressed levels as the disk cache keeps them; first: the level levels[0] is, of count in the file
struct TexFile {
  int w = 0, h = 0, first = 0, count = 0;
  bool bc3 = false, bc5 = false;
  std::vector<std::vector<uint8_t>> levels;
};
/// maxPx > 0: of a picture more than twice that big, only the levels up to maxPx
bool readTexFile(const std::string& file, TexFile& t, int maxPx = 0);
bool writeTexFile(const std::string& file, int w, int h, bool bc3, bool bc5, const std::vector<std::vector<uint8_t>>& levels);

class TexStream {
public:
  static constexpr int SMALL = 256;   // px: the copy that always lies there
  ~TexStream() { stop(); }
  /// pool: the bytes the near pictures may take; wait: every picture is there in the frame that first shows it (tests, photos)
  void start(gfx::Device& dev, size_t pool, bool wait);
  void stop();
  bool on() const { return dev_ != nullptr; }
  bool waits() const { return wait_; }
  /// a picture of which only the small levels were read (t.first > 0): those go to the graphics card now
  gfx::Texture add(const gfx::TextureDesc& d, bool srgb, const std::string& file, const TexFile& t);
  /// (the renderer, for every draw) its whole width would cover so many pixels of the screen
  void want(gfx::Texture t, float pixels) {
    const int32_t i = t.id < slot_.size() ? slot_[t.id] : -1;
    if (i < 0) return;
    Pic& p = pics_[size_t(i)];
    if (p.pixels <= 0) asked_.push_back(i);
    if (pixels > p.pixels) p.pixels = pixels;
  }
  /// once a frame: brings in what is there by now, asks the disk for what the frame wants
  void frame(double now);
  /// the next so many frames wait for their pictures (the first one after loading)
  void hurry(int frames) { hurry_ = frames; }
  /// something in the frame just drawn wore a smaller copy than it should
  bool blurred() const { return blurred_; }
  struct Stats { int pictures = 0, near = 0, waiting = 0, lost = 0; size_t bytes = 0, most = 0; double bias = 1; uint64_t loads = 0; };
  Stats stats() const;

private:
  struct Pic {
    gfx::Texture tex;
    std::string file;
    int w = 0, h = 0, block = 8;
    uint8_t count = 1, small = 0, have = 0, need = 0;   // (levels: 0 the whole picture)
    int8_t kind = 0;                                    // 0 BC1, 1 BC3, 2 BC5
    bool srgb = false, busy = false, lost = false;
    float pixels = 0;
    double seen = -1e9;   // (when it last needed the level it has)
  };
  struct Job { int32_t pic = 0; int from = 0; std::string file; TexFile got; bool ok = false; };
  size_t bytesFrom(const Pic& p, int level) const;
  int levelFor(const Pic& p, double pixels) const;
  void ask(int32_t i, int level);
  void bringIn(size_t budget, double ms);
  void work();
  gfx::Device* dev_ = nullptr;
  std::vector<int32_t> slot_;   // (by the texture's handle)
  std::vector<Pic> pics_;
  std::vector<int32_t> asked_;
  size_t pool_ = 0, bytes_ = 0, coming_ = 0, most_ = 0;
  double bias_ = 1;
  bool wait_ = false, blurred_ = false;
  int hurry_ = 0;
  uint64_t loads_ = 0;
  std::thread thread_;
  mutable std::mutex mu_;
  std::condition_variable wake_, done_;
  std::deque<Job> todo_, ready_;
  int working_ = 0;
  bool quit_ = false;
};

} // namespace sl
