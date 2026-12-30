// A small hash table for the work done while something loads: keys and values in one flat array, no allocation per entry
// (std::unordered_map took most of the 2.7 s a car's detailed model needed).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sl {
template <class V> class FlatMap {
public:
  explicit FlatMap(size_t expect = 0) { if (expect) grow(expect * 2); }
  size_t size() const { return n_; }
  bool empty() const { return n_ == 0; }
  V* find(uint64_t key) {
    if (!n_) return nullptr;
    for (size_t i = spot(key);; i = (i + 1) & mask_) { if (!cells_[i].used) return nullptr; if (cells_[i].key == key) return &cells_[i].v; }
  }
  const V* find(uint64_t key) const { return const_cast<FlatMap*>(this)->find(key); }
  /// the key's value, made if it is not there yet (fresh)
  V& at(uint64_t key, bool& fresh) {
    if ((n_ + 1) * 10 > cells_.size() * 7) grow(cells_.empty() ? 16 : cells_.size() * 2);
    for (size_t i = spot(key);; i = (i + 1) & mask_) {
      Cell& c = cells_[i];
      if (!c.used) { c.used = true; c.key = key; n_++; fresh = true; return c.v; }
      if (c.key == key) { fresh = false; return c.v; }
    }
  }
  V& operator[](uint64_t key) { bool f; return at(key, f); }

private:
  struct Cell { uint64_t key = 0; V v{}; bool used = false; };
  std::vector<Cell> cells_;
  size_t mask_ = 0, n_ = 0;
  int shift_ = 64;
  size_t spot(uint64_t key) const { return size_t((key * 0x9E3779B97F4A7C15ull) >> shift_); }
  void grow(size_t want) {
    size_t cap = 16; int bits = 4;
    while (cap < want) { cap *= 2; bits++; }
    std::vector<Cell> old(cap);
    old.swap(cells_);
    mask_ = cap - 1; shift_ = 64 - bits; n_ = 0;
    for (Cell& c : old) if (c.used) { bool f; at(c.key, f) = std::move(c.v); }
  }
};
}  // namespace sl
