#include "engine/vertex_pack.h"
#include "engine/model.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {
namespace {
int16_t s16(float v) { return int16_t(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f)); }
uint16_t u16(float v) { return uint16_t(std::lround(std::clamp(v, 0.f, 1.f) * 65535.f)); }
uint32_t n1010102(const float* n) {
  uint32_t o = 0;
  for (int k = 0; k < 3; k++) o |= (uint32_t(int32_t(std::lround(std::clamp(n[k], -1.f, 1.f) * 511.f))) & 1023u) << (10 * k);
  return o;
}
using gfx::AttribType;
} // namespace

PackedVerts packVertices(const float* v, size_t n, const VertexShape& s) {
  PackedVerts P;
  // (whole tiles off: the texture repeats)
  float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
  for (size_t i = 0; i < n; i++) for (int k = 0; k < 2; k++) { const float t = v[i * size_t(s.floats) + 6 + size_t(k)]; lo[k] = std::min(lo[k], t); hi[k] = std::max(hi[k], t); }
  float off[2] = {0, 0};
  bool sheet = n > 0 && !s.codes;
  if (sheet) for (int k = 0; k < 2; k++) { if (!(hi[k] - lo[k] <= 1.f)) { sheet = false; continue; } if (lo[k] < 0 || hi[k] > 1) off[k] = std::floor(lo[k]); if (hi[k] - off[k] > 1.f) sheet = false; }
  uint32_t at = 12;
  auto put = [&](uint32_t loc, int comps, AttribType t, bool norm, uint32_t bytes) { P.layout.push_back({loc, 0, comps, t, norm, at, 0}); at += bytes; };
  P.layout.push_back({0, 0, 3, AttribType::Float, false, 0, 0});
  const uint32_t oN = at;
  if (s.fine) put(1, 3, AttribType::Short, true, 8); else put(1, 4, AttribType::Int1010102, true, 4);
  const uint32_t oT = at;
  if (sheet) put(2, 2, AttribType::UShort, true, 4); else put(2, 2, AttribType::Float, false, 8);
  const uint32_t oJ = at;
  if (s.joints >= 0) { put(3, 4, AttribType::UByte, false, 4); put(4, 4, AttribType::UShort, true, 8); }
  const uint32_t oC = at;
  if (s.colour >= 0) { P.layout.push_back({7, 0, 3, AttribType::UShort, true, at, 0}); if (s.mask >= 0) P.layout.push_back({8, 0, 1, AttribType::UShort, true, at + 6, 0}); at += 8; }
  P.stride = at;
  for (auto& a : P.layout) a.stride = at;
  P.data.assign(n * at, 0);
  for (size_t i = 0; i < n; i++) {
    const float* q = v + i * size_t(s.floats);
    uint8_t* o = &P.data[i * at];
    std::memcpy(o, q, 12);
    if (s.fine) { const int16_t t[4] = {s16(q[3]), s16(q[4]), s16(q[5]), 0}; std::memcpy(o + oN, t, 8); } else { const uint32_t t = n1010102(q + 3); std::memcpy(o + oN, &t, 4); }
    if (sheet) { const uint16_t t[2] = {u16(q[6] - off[0]), u16(q[7] - off[1])}; std::memcpy(o + oT, t, 4); } else std::memcpy(o + oT, q + 6, 8);
    if (s.joints >= 0) {
      const float* j = q + s.joints;
      uint8_t b[4]; int w[4], sum = 0, big = 0;
      for (int k = 0; k < 4; k++) { b[k] = uint8_t(std::clamp(int(j[k] + 0.5f), 0, 255)); w[k] = int(std::lround(std::clamp(j[4 + k], 0.f, 1.f) * 65535.f)); sum += w[k]; if (w[k] > w[big]) big = k; }
      if (sum > 0) w[big] = std::clamp(w[big] + 65535 - sum, 0, 65535);   // (they still add up to one)
      const uint16_t t[4] = {uint16_t(w[0]), uint16_t(w[1]), uint16_t(w[2]), uint16_t(w[3])};
      std::memcpy(o + oJ, b, 4); std::memcpy(o + oJ + 4, t, 8);
    }
    if (s.colour >= 0) { const float* c = q + s.colour; const uint16_t t[4] = {u16(c[0]), u16(c[1]), u16(c[2]), s.mask >= 0 ? u16(q[s.mask]) : uint16_t(0)}; std::memcpy(o + oC, t, 8); }
  }
  return P;
}

PackedVerts packGround(const float* v, size_t n, int floats) {
  PackedVerts P;
  P.stride = 28;
  P.layout = {{0, 0, 3, AttribType::Float, false, 0, 28}, {1, 0, 4, AttribType::Int1010102, true, 12, 28}, {2, 0, 4, AttribType::Short, true, 16, 28}, {3, 0, 2, AttribType::UShort, true, 24, 28}};
  P.data.assign(n * 28, 0);
  for (size_t i = 0; i < n; i++) {
    const float* q = v + i * size_t(floats);
    uint8_t* o = &P.data[i * 28];
    std::memcpy(o, q, 12);
    const uint32_t nn = n1010102(q + 3);
    std::memcpy(o + 12, &nn, 4);
    const int16_t d[4] = {s16(q[6]), s16(q[7]), s16(q[8] / 8.f), s16(q[9] / 8.f)};   // (the shader takes the last two times 8)
    std::memcpy(o + 16, d, 8);
    const uint16_t m[2] = {u16(q[10]), u16(floats > 11 ? q[11] : 0.5f)};
    std::memcpy(o + 24, m, 4);
  }
  return P;
}
float uvSpanOf(const uint32_t* idx, size_t n, const std::function<vec3(uint32_t)>& at, const std::function<vec2(uint32_t)>& uv) {
  // the surface by what a picture's width covers there, in quarter octaves (a sample of a big mesh is enough)
  constexpr int B = 104;
  double h[B] = {}, all = 0;
  const size_t step = std::max<size_t>(1, n / 3 / 12000) * 3;
  for (size_t t = 0; t + 2 < n; t += step) {
    const vec3 a = at(idx[t]), b = at(idx[t + 1]), c = at(idx[t + 2]);
    const vec2 p = uv(idx[t]), q = uv(idx[t + 1]) - p, r = uv(idx[t + 2]) - p;
    const double A = 0.5 * double(glm::length(glm::cross(b - a, c - a))), U = 0.5 * std::abs(double(q.x) * r.y - double(q.y) * r.x);
    if (!(A > 1e-14)) continue;
    // (all three corners on one spot of the picture: a swatch of colour, which a small copy would mix with its neighbours)
    const double span = U > A * 1e-9 ? std::sqrt(A / U) : 1e9;
    h[std::clamp(int((std::log2(span) + 12) * 4), 0, B - 1)] += A;
    all += A;
  }
  double sum = 0;
  for (int k = B - 1; k >= 0; k--) { sum += h[k]; if (sum > all / 6) return k == B - 1 ? 0.f : float(std::exp2((k + 0.5) / 4 - 12)); }
  return 0;
}

} // namespace sl
