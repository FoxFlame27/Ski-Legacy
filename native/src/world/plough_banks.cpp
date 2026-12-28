#include "world/plough_banks.h"
#include "core/log.h"
#include "engine/mesh_kit.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <utility>

namespace sl {
namespace {
double h1(double x) { const double s = std::sin(x * 127.1 + 311.7) * 43758.5453; return s - std::floor(s); }
double wave(double x, double z) {
  const double i = std::floor(x), j = std::floor(z), f = x - i, g = z - j, u = f * f * f * (f * (f * 6 - 15) + 10), v = g * g * g * (g * (g * 6 - 15) + 10);
  auto H = [&](double a, double b) { return h1(a + b * 57.31); };
  return (H(i, j) * (1 - u) + H(i + 1, j) * u) * (1 - v) + (H(i, j + 1) * (1 - u) + H(i + 1, j + 1) * u) * v;
}
constexpr double CELL = 96, RASTER = 0.5;
int64_t cell(double x, double z) { return (int64_t(std::floor(x / RASTER)) << 32) ^ (int64_t(std::floor(z / RASTER)) & 0xffffffff); }
// across the bank, from its foot at the road's edge outwards (m for a bank 1 m high, share of its height)
constexpr int R = 14;
// (two shapes, the bank goes from one to the other along its way: pushed up high, and slumped, its crest far back. Both round
// on top with a soft foot, and never so steep that the ground's shader, which lays its snow on from above, draws it out
// into streaks)
constexpr double OUT[R] = {0.0, 0.16, 0.34, 0.54, 0.75, 0.97, 1.20, 1.45, 1.72, 2.02, 2.36, 2.76, 3.26, 3.95};
constexpr double UP[2][R] = {{0.0, 0.09, 0.27, 0.50, 0.71, 0.87, 0.97, 1.0, 0.95, 0.82, 0.62, 0.38, 0.15, 0.0},
                             {0.0, 0.05, 0.15, 0.28, 0.43, 0.58, 0.72, 0.83, 0.88, 0.84, 0.70, 0.46, 0.19, 0.0}};
constexpr int RIM = 7;
// lumps of shovelled snow, long since rounded: 0..1, about 0.5 on the whole
double clods(double x0, double z0) {
  // (turned and bent, so the lumps never line up with a wall or a street)
  const double x = x0 * 0.79 - z0 * 0.61 + 0.8 * wave(x0 * 0.45 + 3, z0 * 0.45), z = x0 * 0.61 + z0 * 0.79 + 0.8 * wave(x0 * 0.45 - 9, z0 * 0.45 + 5);
  return clamp(wave(x, z) * 0.72 + wave(x * 2.1 + 7.7, z * 2.1 - 3.1) * 0.28, 0, 1);
}
}

// the place `off` from the line's middle, or further out where the asphalt is broader there
dvec2 PloughBanks::Line::foot(const dvec2& middle, const dvec2& out, double off) const {
  double at = off;
  if (gap)
    for (int k = 0; k < 6; k++) {
      const dvec2 p = middle + out * at;
      const double miss = off - road - gap(p.x, p.y);
      if (miss < 0.02) break;
      if ((at += miss) > off + 4) return middle + out * off;   // (another road altogether: a junction)
    }
  return middle + out * at;
}

void PloughBanks::build(gfx::Device& dev, const std::vector<Line>& lines, const std::function<double(double, double)>& ground,
                        const std::function<bool(double, double)>& blocked, const std::function<double(double, double)>& room, const Rims& rims) {
  const auto began = std::chrono::steady_clock::now();
  std::map<std::pair<int, int>, std::pair<dvec3, Geo>> geo;
  // even steps along a line's middle, S how far along it each is. Twice as long away from the village, where one drives past
  // (75 km of road: finer, it was five million triangles)
  auto even = [](const Line& ln, double step, std::vector<double>& S) {
    std::vector<dvec2> P;
    S.clear();
    double carry = 0, along = 0;
    for (size_t i = 0; i + 1 < ln.pts.size(); i++) {
      const dvec2 a = ln.pts[i], b = ln.pts[i + 1];
      const double l = glm::length(b - a), k = glm::length(a) < 400 || ln.half < 3 ? 1 : 2;
      double t = carry;
      for (; t < l; t += step * k) { P.push_back(a + (b - a) * (t / l)); S.push_back(along + t); }
      carry = t - l; along += l;
    }
    return P;
  };
  std::vector<double> S;
  for (const Line& ln : lines) {
    const double step = ln.half < 3 ? 0.42 : 0.6;
    const std::vector<dvec2> P = even(ln, step, S);
    const int n = int(P.size());
    if (n < 6) continue;
    for (int side = -1; side <= 1; side += 2) {
      if (ln.side && side != ln.side) continue;
      std::vector<double> H(static_cast<size_t>(n));
      std::vector<dvec2> F(static_cast<size_t>(n)), D(static_cast<size_t>(n));
      for (int i = 0; i < n; i++) {
        const dvec2 t = glm::normalize(P[size_t(std::min(n - 1, i + 4))] - P[size_t(std::max(0, i - 4))]);
        const dvec2 o = dvec2(-t.y, t.x) * double(side);
        // the plough's edge is never a ruler's: it wanders a little
        const double off = ln.half + 0.45 * wave(P[size_t(i)].x * 0.12 + 9 * side, P[size_t(i)].y * 0.12) + 0.22 * wave(P[size_t(i)].x * 0.7 + 4 * side, P[size_t(i)].y * 0.7);
        const dvec2 f = ln.foot(P[size_t(i)], o, off);
        D[size_t(i)] = o; F[size_t(i)] = f;
        // (thrown up unevenly, load by load; here and there it has slid down again)
        const double w = 0.55 * wave(f.x * 0.055, f.y * 0.055) + 0.45 * wave(f.x * 0.23 + 3, f.y * 0.23) - 0.45 * smoothstep(0.70, 0.86, wave(f.x * 0.14 - 31, f.y * 0.14 + 17));
        const bool no = blocked(f.x + o.x * 0.3, f.y + o.y * 0.3) || blocked(f.x + o.x * 1.4, f.y + o.y * 1.4) || (ln.stop && ln.stop(f.x, f.y));
        H[size_t(i)] = no ? 0 : ln.low + (ln.high - ln.low) * smoothstep(0.15, 0.85, w);
      }
      // it runs down to its openings and to its own ends, round like a heap, not in a straight ramp
      H[0] = H[size_t(n - 1)] = 0;
      std::vector<double> gap(static_cast<size_t>(n), 1e9), tip(static_cast<size_t>(n), 0.0);   // (tip: how wide it is there, round in plan at its ends)
      std::vector<double> full0 = H;   // (its height before the ends: how broad it is goes by that, or the ends draw out into a sharp ridge)
      for (int i = 0; i < n; i++) gap[size_t(i)] = H[size_t(i)] <= 0 ? 0 : i ? gap[size_t(i - 1)] + S[size_t(i)] - S[size_t(i - 1)] : 0;
      for (int i = n - 2; i >= 0; i--) gap[size_t(i)] = std::min(gap[size_t(i)], gap[size_t(i + 1)] + S[size_t(i + 1)] - S[size_t(i)]);
      for (int i = 0; i < n; i++) if (H[size_t(i)] > 0) {
        const double run = (2.4 + 2.6 * H[size_t(i)]) * (0.8 + 0.5 * wave(F[size_t(i)].x * 0.11, F[size_t(i)].y * 0.11 + 70)), k = std::min(1.0, gap[size_t(i)] / run);
        tip[size_t(i)] = std::sqrt(std::max(0.0, 1 - (1 - k) * (1 - k)));
        H[size_t(i)] *= k * (2 - k);
      }
      for (int pass = 0; pass < 3; pass++) for (int i = 1; i + 1 < n; i++) if (H[size_t(i)] > 0) H[size_t(i)] = 0.25 * H[size_t(i - 1)] + 0.5 * H[size_t(i)] + 0.25 * H[size_t(i + 1)];
      for (int i = 1; i < n; i++) if (full0[size_t(i)] <= 0) full0[size_t(i)] = full0[size_t(i - 1)];
      for (int pass = 0; pass < 3; pass++) for (int i = 1; i + 1 < n; i++) full0[size_t(i)] = 0.25 * full0[size_t(i - 1)] + 0.5 * full0[size_t(i)] + 0.25 * full0[size_t(i + 1)];
      // (a scrap left between two openings: the plough took that along)
      for (int i = 0; i < n;) {
        if (H[size_t(i)] <= 0.02) { i++; continue; }
        int e = i;
        while (e < n && H[size_t(e)] > 0.02) e++;
        if (S[size_t(e - 1)] - S[size_t(i)] < 7.0) for (int q = i; q < e; q++) H[size_t(q)] = 0;
        i = e;
      }
      int row = -1;                          // (the first vertex of the row before, -1: none)
      std::pair<int, int> in{1 << 30, 0};    // (the cell it went into)
      std::pair<dvec3, Geo>* G = nullptr;
      auto put = [&](int i) {
        dvec2 f = F[size_t(i)];
        const dvec2 o = D[size_t(i)];
        const double h = H[size_t(i)], w0 = tip[size_t(i)];
        const int base = int(G->second.pos.size());
        // (each push of the plough leaves it a little wider or narrower)
        const double full = 0.30 + (0.62 + 0.70 * wave(f.x * 0.16 - 11, f.y * 0.16) + 0.35 * wave(f.x * 0.47 + 21, f.y * 0.47)) * std::max(h, full0[size_t(i)]), wide = std::max(0.02, full * w0);
        f += o * ((full - wide) * OUT[R - 1] * 0.42);
        const double slid = smoothstep(0.30, 0.72, 0.65 * wave(f.x * 0.12 + 51, f.y * 0.12 - 8) + 0.35 * wave(f.x * 0.41 - 3, f.y * 0.41 + 29)), along = S[size_t(i)], far = i ? S[size_t(i)] - S[size_t(i - 1)] : step;
        double prof[R], face = 0;
        for (int j = 0; j < R; j++) prof[j] = UP[0][j] + (UP[1][j] - UP[0][j]) * slid;
        for (int j = 0; j < R; j++) {
          if (j) face += std::hypot((OUT[j] - OUT[j - 1]) * wide, (prof[j] - prof[j - 1]) * h);
          const double reach = OUT[j] * wide;
          const dvec2 p = f + o * reach;
          // broken lumps on the cut side and the top, long since smoothed towards the back
          const double k = double(j) / (R - 1), rough = j == 0 || j == R - 1 ? 0 : k < 0.5 ? 1 : 1 - 0.75 * smoothstep(0.5, 0.95, k);
          // (measured along the bank and up its face: by the place on the map they ran down the steep side as folds;
          // never finer than the mesh's own steps: finer relief is the shader's)
          const double u = along + (side > 0 ? 0.0 : 377.0) + ln.pts[0].x, v = face + ln.pts[0].y;
          const double lump = ln.half < 3 ? (clods(u * 0.62, v * 0.80) - 0.5) * 0.36
                            : far > 1 ? (wave(u * 0.27, v * 0.40) - 0.5) * 0.34 : (clods(u * 0.42, v * 0.55) - 0.5) * 0.44;
          const double may = room(p.x, p.y);
          const double up = h < 0.02 || may <= 0 ? -0.3 : (prof[j] * h + lump * rough * std::min(1.0, h * 1.25)) * may + (j == 0 ? -0.06 : j == R - 1 ? -0.12 : 0);
          const double g = ground(p.x, p.y);
          G->second.pos.push_back(vec3(dvec3(p.x, g + up, p.y) - G->first));
          G->second.nor.push_back(vec3(0, 1, 0));
          // (the road's grit in its foot; its thin back edge takes the ground's own normal: the two run into each other)
          const double grit = j < 5 ? (1 - 0.17 * j) * (0.4 + 0.6 * wave(p.x * 0.8, p.y * 0.8)) * std::min(1.0, ln.half / 3.4) : 0, thin = std::max(0.0, double(j - (R - 5)) / 4) + (1 - std::min(1.0, h * 2.5)) * 0.6;
          G->second.uv.push_back(vec2(float(grit), float(std::min(1.0, thin))));
          if (up > 0.03 && j > 0) {
            // (between this point and the one before it across the bank)
            const double r0 = OUT[j - 1] * wide;
            for (double s = r0; s < reach + 1e-9; s += 0.2) {
              const double k = reach > r0 ? (s - r0) / (reach - r0) : 1, y = (prof[j - 1] + (prof[j] - prof[j - 1]) * k) * h * may;
              for (double a = -far * 0.5; a <= far * 0.5; a += 0.4) {
                const dvec2 q = f + o * s + dvec2(o.y, -o.x) * a;
                float& v = grid_[cell(q.x, q.y)];
                v = std::max(v, float(y));
              }
            }
          }
        }
        return base;
      };
      for (int i = 0; i < n; i++) {
        const bool here = H[size_t(i)] > 0.02, next = i + 1 < n && H[size_t(i + 1)] > 0.02, was = i > 0 && H[size_t(i - 1)] > 0.02;
        if (!here && !next && !was) { row = -1; continue; }
        const std::pair<int, int> c{int(std::floor(F[size_t(i)].x / CELL)), int(std::floor(F[size_t(i)].y / CELL))};
        if (c != in || !G) {
          // (a row on the seam goes into both cells)
          const bool join = row >= 0;
          G = &geo[c]; in = c;
          if (G->second.pos.empty()) G->first = dvec3(F[size_t(i)].x, ground(F[size_t(i)].x, F[size_t(i)].y), F[size_t(i)].y);
          row = join ? put(i - 1) : -1;
        }
        const int now = put(i);
        if (row >= 0) {
          metres_ += S[size_t(i)] - S[size_t(i - 1)];
          for (int j = 0; j + 1 < R; j++) {
            const uint32_t p = uint32_t(row + j), q = uint32_t(now + j);
            // (its front up: the ground is drawn from that side only)
            if (side > 0) for (uint32_t v : {p, p + 1, q, q, p + 1, q + 1}) G->second.idx.push_back(v);
            else for (uint32_t v : {p, q, p + 1, q, q + 1, p + 1}) G->second.idx.push_back(v);
          }
        }
        row = now;
      }
    }
  }
  // ---- the rims over the asphalt's edge
  double rimmed = 0;
  for (const Line& ln : rims.lines) {
    const double step = 0.75;
    const std::vector<dvec2> P = even(ln, step, S);
    const int n = int(P.size());
    if (n < 4) continue;
    for (int side = -1; side <= 1; side += 2) {
      if (ln.side && side != ln.side) continue;
      std::vector<double> K(static_cast<size_t>(n));
      std::vector<dvec2> E(static_cast<size_t>(n)), D(static_cast<size_t>(n));
      for (int i = 0; i < n; i++) {
        const dvec2 t = glm::normalize(P[size_t(std::min(n - 1, i + 2))] - P[size_t(std::max(0, i - 2))]);
        const dvec2 o = dvec2(-t.y, t.x) * double(side);
        E[size_t(i)] = ln.foot(P[size_t(i)], o, ln.half); D[size_t(i)] = o;
        const dvec2 q = E[size_t(i)] + o * 0.6;
        K[size_t(i)] = rims.bare(q.x, q.y) ? 0 : 1;
      }
      K[0] = K[size_t(n - 1)] = 0;
      for (int i = 1; i < n; i++) K[size_t(i)] = std::min(K[size_t(i)], K[size_t(i - 1)] + 0.6 * (S[size_t(i)] - S[size_t(i - 1)]));
      for (int i = n - 2; i >= 0; i--) K[size_t(i)] = std::min(K[size_t(i)], K[size_t(i + 1)] + 0.6 * (S[size_t(i + 1)] - S[size_t(i)]));
      int row = -1;
      std::pair<int, int> in{1 << 30, 0};
      std::pair<dvec3, Geo>* G = nullptr;
      auto put = [&](int i) {
        const dvec2 e = E[size_t(i)], o = D[size_t(i)];
        const double k = K[size_t(i)];
        // (it has crept in over the edge here more, there less, and is thicker where the plough let it lie)
        const double onto = (0.06 + 0.40 * smoothstep(0.35, 1.0, wave(e.x * 0.23 + 5, e.y * 0.23)) + 0.12 * (wave(e.x * 1.1 - 9, e.y * 1.1) - 0.5)) * k, thick = 0.030 + 0.075 * wave(e.x * 0.5 + 13, e.y * 0.5 - 4);
        const double at[RIM] = {-onto - 0.10, -onto * 0.6, -0.03, 0.22, 0.52, 0.95, 1.55}, up[RIM] = {-0.03, 0.55, 1.0, 1.05, 0.85, 0.5, -0.05};
        const int base = int(G->second.pos.size());
        for (int j = 0; j < RIM; j++) {
          const dvec2 p = e + o * at[j];
          const double g = ground(p.x, p.y), top = rims.top(p.x, p.y), s = std::isnan(top) ? g : std::max(g, top);
          const double y = j == 0 || j == RIM - 1 || k <= 0 ? s - 0.05 : s + up[j] * thick * k - 0.03 * (1 - k);
          G->second.pos.push_back(vec3(dvec3(p.x, y, p.y) - G->first));
          G->second.nor.push_back(vec3(0, 1, 0));
          // (the road's dirt in its thin inner edge)
          G->second.uv.push_back(vec2(float(j < 3 ? (0.62 - 0.18 * j) * (0.35 + 0.65 * wave(p.x * 0.9 + 2, p.y * 0.9)) : 0.0), float(j >= RIM - 2 ? 0.5 + 0.5 * (j - RIM + 2) : 0.0)));
        }
        return base;
      };
      for (int i = 0; i < n; i++) {
        if (K[size_t(i)] <= 0 && (i + 1 >= n || K[size_t(i + 1)] <= 0) && (i == 0 || K[size_t(i - 1)] <= 0)) { row = -1; continue; }
        const std::pair<int, int> c{int(std::floor(E[size_t(i)].x / CELL)), int(std::floor(E[size_t(i)].y / CELL))};
        if (c != in || !G) {
          const bool join = row >= 0;
          G = &geo[c]; in = c;
          if (G->second.pos.empty()) G->first = dvec3(E[size_t(i)].x, ground(E[size_t(i)].x, E[size_t(i)].y), E[size_t(i)].y);
          row = join ? put(i - 1) : -1;
        }
        const int now = put(i);
        if (row >= 0) {
          rimmed += S[size_t(i)] - S[size_t(i - 1)];
          for (int j = 0; j + 1 < RIM; j++) {
            const uint32_t p = uint32_t(row + j), q = uint32_t(now + j);
            if (side > 0) for (uint32_t v : {p, p + 1, q, q, p + 1, q + 1}) G->second.idx.push_back(v);
            else for (uint32_t v : {p, q, p + 1, q, q + 1, p + 1}) G->second.idx.push_back(v);
          }
        }
        row = now;
      }
    }
  }
  constexpr size_t FLOATS = 11;
  size_t tris = 0;
  for (auto& kv : geo) {
    const dvec3 at = kv.second.first;
    Geo& g = kv.second.second;
    if (g.idx.empty()) continue;
    g.smoothNormals();
    std::vector<float> v(g.pos.size() * FLOATS, 0.f);
    Cell c;
    c.at = dvec3(at.x, 0, at.z);
    for (size_t k = 0; k < g.pos.size(); k++) {
      const dvec3 p = at + dvec3(g.pos[k]);
      vec3 n = g.nor[k].y < 0 ? -g.nor[k] : g.nor[k];
      if (g.uv[k].y > 0) {
        const vec3 gn = glm::normalize(vec3(float(ground(p.x - 0.8, p.z) - ground(p.x + 0.8, p.z)), 1.6f, float(ground(p.x, p.z - 0.8) - ground(p.x, p.z + 0.8))));
        n = glm::normalize(glm::mix(n, gn, g.uv[k].y));
      }
      // (never as steep as it stands: from 55 degrees the ground's shader shows bare rock)
      // (eased, not cut off: a cut gives whole flanks one and the same light, as if they were flat boards)
      { const float a = std::hypot(n.x, n.z) / std::max(1e-3f, n.y * 1.15f), k = 1.f / std::sqrt(1.f + a * a); n.x *= k; n.z *= k; n = glm::normalize(n); }
      float* o = &v[k * FLOATS];
      o[0] = g.pos[k].x; o[1] = float(p.y); o[2] = g.pos[k].z;
      o[3] = n.x; o[4] = n.y; o[5] = n.z;
      o[6] = 0.62f * g.uv[k].x;     // (terrain.cpp's forest: close by it only greys the snow, as under trees)
      c.lo = glm::min(c.lo, p); c.hi = glm::max(c.hi, p);
    }
    const uint32_t st = FLOATS * 4;
    const gfx::Buffer vb = dev.createBuffer(gfx::BufferUsage::Vertex, v.data(), v.size() * sizeof(float)), ib = dev.createBuffer(gfx::BufferUsage::Index, g.idx.data(), g.idx.size() * sizeof(uint32_t));
    c.vi = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, st}, {1, 0, 3, gfx::AttribType::Float, false, 12, st},
                                  {2, 0, 4, gfx::AttribType::Float, false, 24, st}, {3, 0, 1, gfx::AttribType::Float, false, 40, st}}, {vb}, ib);
    c.count = uint32_t(g.idx.size());
    tris += g.idx.size() / 3;
    cells_.push_back(c);
  }
  SL_INFO("ploughed snow: %zu triangles in %zu cells, over %.1f km of the asphalt's edge, %.1f s", tris, cells_.size(), rimmed / 1000, std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
}

double PloughBanks::over(double x, double z) const {
  if (grid_.empty()) return 0;
  const double fx = x / RASTER - 0.5, fz = z / RASTER - 0.5, i = std::floor(fx), j = std::floor(fz), u = fx - i, v = fz - j;
  auto at = [&](double a, double b) { auto it = grid_.find(cell((a + 0.5) * RASTER, (b + 0.5) * RASTER)); return it == grid_.end() ? 0.0 : double(it->second); };
  return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
}

void PloughBanks::submit(Renderer& r, const dvec3& cam) const {
  for (const Cell& c : cells_) {
    if (glm::length(glm::clamp(cam, c.lo, c.hi) - cam) > 270 || !r.visible(c.lo, c.hi)) continue;
    r.submitTerrain(c.vi, c.count, c.at, false, true, c.lo, c.hi);
  }
}
} // namespace sl
