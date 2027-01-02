// What hangs together (the pieces of a mesh): every corner points at a parent, a piece's own root at itself.
// Its own function and never inlined, on purpose: inlined, Visual C++ read two neighbouring 32-bit numbers with one 64-bit
// load and then used all 64 bits as the index, so the game crashed on every Windows PC while the cars loaded (Jan 2 2027).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#if defined(_MSC_VER)
#define SL_NOINLINE __declspec(noinline)
#else
#define SL_NOINLINE __attribute__((noinline))
#endif

namespace sl {
/// the root of a's piece; the way there gets shorter each time
SL_NOINLINE inline uint32_t pieceRoot(std::vector<uint32_t>& up, uint32_t a) {
  uint32_t* const p = up.data();
  for (;;) {
    const size_t i = a;
    const uint32_t b = p[i];
    if (b == a) return a;
    a = p[i] = p[size_t(b)];
  }
}
} // namespace sl
