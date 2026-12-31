#include "engine/tex_stream.h"
#include "core/log.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>

namespace sl {

namespace {
constexpr uint32_t MAGIC = 0x53544331;   // 'STC1'
}

bool readTexFile(const std::string& file, TexFile& t, int maxPx) {
  std::ifstream f(std::filesystem::path(file), std::ios::binary);
  if (!f) return false;
  uint32_t hd[6] = {};
  if (!f.read(reinterpret_cast<char*>(hd), sizeof hd) || hd[0] != MAGIC || hd[5] > 20 || hd[5] < 1) return false;
  TexFile o;
  o.w = int(hd[1]); o.h = int(hd[2]); o.bc3 = hd[3] & 1; o.bc5 = (hd[3] & 2) != 0; o.count = int(hd[5]);
  const int big = std::max(o.w, o.h);
  if (maxPx > 0 && big > maxPx * 2) while (o.first + 1 < o.count && (big >> o.first) > maxPx) o.first++;
  for (int l = 0; l < o.count; l++) {
    uint32_t n = 0;
    if (!f.read(reinterpret_cast<char*>(&n), 4) || n > (64u << 20)) return false;
    if (l < o.first) { if (!f.seekg(std::streamoff(n), std::ios::cur)) return false; continue; }
    std::vector<uint8_t> v(n);
    if (!f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n))) return false;
    o.levels.push_back(std::move(v));
  }
  t = std::move(o);
  return true;
}

bool writeTexFile(const std::string& file, int w, int h, bool bc3, bool bc5, const std::vector<std::vector<uint8_t>>& levels) {
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(file).parent_path(), ec);
  const std::string tmp = file + ".tmp" + std::to_string(std::hash<std::thread::id>{}(std::this_thread::get_id()));
  {
    std::ofstream f(std::filesystem::path(tmp), std::ios::binary);
    if (!f) return false;
    uint32_t hd[6] = {MAGIC, uint32_t(w), uint32_t(h), uint32_t((bc3 ? 1 : 0) | (bc5 ? 2 : 0)), 0, uint32_t(levels.size())};
    f.write(reinterpret_cast<const char*>(hd), sizeof hd);
    for (const auto& l : levels) { uint32_t n = uint32_t(l.size()); f.write(reinterpret_cast<const char*>(&n), 4); f.write(reinterpret_cast<const char*>(l.data()), std::streamsize(n)); }
    f.flush();
    if (!f) { f.close(); std::filesystem::remove(std::filesystem::path(tmp), ec); return false; }
  }
  std::filesystem::rename(std::filesystem::path(tmp), std::filesystem::path(file), ec);
  return !ec;
}

void TexStream::start(gfx::Device& dev, size_t pool, bool wait) {
  stop();
  dev_ = &dev; pool_ = pool; wait_ = wait;
  quit_ = false;
  thread_ = std::thread([this] { work(); });
}

void TexStream::stop() {
  if (!dev_) return;
  { std::lock_guard<std::mutex> l(mu_); quit_ = true; todo_.clear(); }
  wake_.notify_all();
  if (thread_.joinable()) thread_.join();
  ready_.clear(); pics_.clear(); slot_.clear(); asked_.clear();
  bytes_ = coming_ = most_ = 0; working_ = 0; bias_ = 1; hurry_ = 0;
  dev_ = nullptr;
}

void TexStream::work() {
  std::unique_lock<std::mutex> l(mu_);
  while (true) {
    wake_.wait(l, [this] { return quit_ || !todo_.empty(); });
    if (quit_) return;
    Job j = std::move(todo_.front());
    todo_.pop_front();
    working_++;
    l.unlock();
    // (from: the first level wanted; the file is read past the bigger ones)
    TexFile t;
    std::ifstream f(std::filesystem::path(j.file), std::ios::binary);
    uint32_t hd[6] = {};
    if (f && f.read(reinterpret_cast<char*>(hd), sizeof hd) && hd[0] == MAGIC && int(hd[5]) > j.from && hd[5] <= 20) {
      t.w = int(hd[1]); t.h = int(hd[2]); t.count = int(hd[5]); t.first = j.from;
      j.ok = true;
      for (int i = 0; i < t.count && j.ok; i++) {
        uint32_t n = 0;
        if (!f.read(reinterpret_cast<char*>(&n), 4) || n > (64u << 20)) { j.ok = false; break; }
        if (i < j.from) { j.ok = bool(f.seekg(std::streamoff(n), std::ios::cur)); continue; }
        std::vector<uint8_t> v(n);
        j.ok = bool(f.read(reinterpret_cast<char*>(v.data()), std::streamsize(n)));
        t.levels.push_back(std::move(v));
      }
    }
    j.got = std::move(t);
    l.lock();
    working_--;
    ready_.push_back(std::move(j));
    done_.notify_all();
  }
}

size_t TexStream::bytesFrom(const Pic& p, int level) const {
  size_t s = 0;
  for (int l = level; l < p.count; l++) {
    const int w = std::max(1, p.w >> l), h = std::max(1, p.h >> l);
    s += size_t((w + 3) / 4) * size_t((h + 3) / 4) * size_t(p.block);
  }
  return s;
}

int TexStream::levelFor(const Pic& p, double pixels) const {
  if (pixels <= 1) return p.small;
  const double l = std::log2(double(std::max(p.w, p.h)) / pixels);
  return std::clamp(int(std::floor(l)), 0, int(p.small));
}

gfx::Texture TexStream::add(const gfx::TextureDesc& d, bool srgb, const std::string& file, const TexFile& t) {
  gfx::TextureDesc s = d;
  s.width = std::max(1, t.w >> t.first); s.height = std::max(1, t.h >> t.first);
  const gfx::Texture tex = t.bc5 ? dev_->createCompressedTextureRG(s, t.levels) : dev_->createCompressedTexture(s, t.bc3, srgb, t.levels);
  Pic p;
  p.tex = tex; p.file = file; p.w = t.w; p.h = t.h; p.count = uint8_t(t.count); p.small = p.have = p.need = uint8_t(t.first);
  p.kind = t.bc5 ? 2 : t.bc3 ? 1 : 0; p.block = p.kind ? 16 : 8; p.srgb = srgb;
  if (tex.id >= slot_.size()) slot_.resize(size_t(tex.id) + 4096, -1);
  slot_[tex.id] = int32_t(pics_.size());
  bytes_ += bytesFrom(p, p.have);
  most_ = std::max(most_, bytes_);
  pics_.push_back(std::move(p));
  return tex;
}

void TexStream::ask(int32_t i, int level) {
  Pic& p = pics_[size_t(i)];
  p.busy = true;
  const size_t now = bytesFrom(p, p.have), then = bytesFrom(p, level);
  if (then > now) coming_ += then - now;
  Job j;
  j.pic = i; j.from = level; j.file = p.file;
  { std::lock_guard<std::mutex> l(mu_); todo_.push_back(std::move(j)); }
  wake_.notify_one();
}

void TexStream::bringIn(size_t budget, double ms) {
  size_t used = 0;
  const auto t0 = std::chrono::steady_clock::now();
  while (used < budget && (!used || std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() < ms)) {
    Job j;
    { std::lock_guard<std::mutex> l(mu_); if (ready_.empty()) return; j = std::move(ready_.front()); ready_.pop_front(); }
    Pic& p = pics_[size_t(j.pic)];
    p.busy = false;
    const size_t was = bytesFrom(p, p.have), is = bytesFrom(p, j.from);
    if (is > was) coming_ -= std::min(coming_, is - was);
    if (!j.ok || j.got.w != p.w || j.got.h != p.h) {
      if (!p.lost) SL_WARN("pictures: %s cannot be read again: its small copy stays", p.file.c_str());
      p.lost = true;
      continue;
    }
    dev_->replaceCompressed(p.tex, std::max(1, p.w >> j.from), std::max(1, p.h >> j.from), p.kind, p.srgb, j.got.levels);
    p.have = uint8_t(j.from);
    bytes_ += is; bytes_ -= std::min(bytes_, was);
    most_ = std::max(most_, bytes_);
    used += is; loads_++;
  }
}

void TexStream::frame(double now) {
  if (!dev_) return;
  // (at most 6 MB a frame, and nothing more once 2 ms have gone: a slow driver took 18 ms for what a quick one does in one)
  if (wait_ || hurry_ > 0) bringIn(size_t(1) << 40, 1e9); else bringIn(size_t(6) << 20, 2.0);
  // what the frame before showed, and from how near
  size_t wanted = 0;
  blurred_ = false;
  std::vector<std::pair<double, int32_t>> up;   // (how many of the screen's pixels each picture's pixel covers now)
  for (int32_t i : asked_) {
    Pic& p = pics_[size_t(i)];
    const int l = levelFor(p, p.pixels * bias_);
    p.need = uint8_t(l);
    if (l <= p.have) p.seen = now;
    wanted += bytesFrom(p, l);
    blurred_ = blurred_ || (l < p.have && !p.lost);
    if (l < p.have && !p.busy && !p.lost) up.push_back({double(p.pixels) / std::max(1, std::max(p.w, p.h) >> p.have), i});
  }
  // (more wanted at once than fits: everything a little coarser)
  if (wanted > pool_) bias_ = std::max(0.05, bias_ * 0.93);
  else if (bias_ < 1 && double(wanted) / (bias_ * bias_) < double(pool_)) bias_ = std::min(1.0, bias_ * 1.02);
  std::sort(up.begin(), up.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  int open = 0;
  { std::lock_guard<std::mutex> l(mu_); open = int(todo_.size()) + working_ + int(ready_.size()); }
  const bool now_ = wait_ || hurry_ > 0;
  for (const auto& u : up) { if (!now_ && open >= 24) break; ask(u.second, pics_[size_t(u.second)].need); open++; }
  // no room: what has gone unneeded the longest gives way
  if (bytes_ + coming_ > pool_) {
    std::vector<std::pair<double, int32_t>> old;
    for (size_t i = 0; i < pics_.size(); i++) {
      const Pic& p = pics_[i];
      const int least = p.pixels > 0 ? p.need : p.small;
      if (!p.busy && !p.lost && least > p.have && p.seen < now - 2.0) old.push_back({p.seen, int32_t(i)});
    }
    std::sort(old.begin(), old.end());
    size_t over = bytes_ + coming_ - pool_;
    for (const auto& o : old) {
      const Pic& p = pics_[size_t(o.second)];
      const int least = p.pixels > 0 ? p.need : p.small;
      const size_t won = bytesFrom(p, p.have) - bytesFrom(p, least);
      ask(o.second, least);
      if (won >= over) break;
      over -= won;
    }
  }
  if (now_) {
    std::unique_lock<std::mutex> l(mu_);
    done_.wait_for(l, std::chrono::seconds(8), [this] { return todo_.empty() && working_ == 0; });
    l.unlock();
    bringIn(size_t(1) << 40, 1e9);
  }
  for (int32_t i : asked_) pics_[size_t(i)].pixels = 0;
  asked_.clear();
  if (hurry_ > 0) hurry_--;
}

TexStream::Stats TexStream::stats() const {
  Stats s;
  s.pictures = int(pics_.size()); s.bytes = bytes_; s.most = most_; s.bias = bias_; s.loads = loads_;
  for (const Pic& p : pics_) { s.near += p.have < p.small; s.lost += p.lost; }
  std::lock_guard<std::mutex> l(mu_);
  s.waiting = int(todo_.size()) + working_ + int(ready_.size());
  return s;
}

} // namespace sl
