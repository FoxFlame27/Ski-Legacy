#include "engine/vertex_pack.h"
#include "world/snow_drifts.h"
#include "engine/mesh_kit.h"
#include "world/scenery.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace sl {
namespace {
double h1(double x) { const double s = std::sin(x * 127.1 + 311.7) * 43758.5453; return s - std::floor(s); }
double wave(double x, double z) {   // (by the place on the map, so two walls meeting at a corner have the same bank there)
  const double i = std::floor(x), j = std::floor(z), f = x - i, g = z - j, u = f * f * f * (f * (f * 6 - 15) + 10), v = g * g * g * (g * (g * 6 - 15) + 10);
  auto H = [&](double a, double b) { return h1(a + b * 57.31); };
  return (H(i, j) * (1 - u) + H(i + 1, j) * u) * (1 - v) + (H(i, j + 1) * (1 - u) + H(i + 1, j + 1) * u) * v;
}
constexpr double RASTER = 0.3;
int64_t cell(double i, double j) { return (int64_t(i) << 32) ^ (int64_t(j) & 0xffffffff); }
bool inBox(const Collider& c, double x, double z, double pad) {
  if (c.r >= 0) return false;
  const double dx = x - c.x, dz = z - c.z, cs = std::cos(c.rot), sn = std::sin(c.rot);
  return std::fabs(dx * cs + dz * sn) < c.hw + pad && std::fabs(-dx * sn + dz * cs) < c.hd + pad;
}
}

void SnowDrifts::build(gfx::Device& dev, const std::vector<Collider>& cols, const std::function<double(double, double)>& ground,
                       const std::function<bool(double, double)>& free, const std::function<bool(double, double)>& room) {
  std::vector<const Collider*> houses;
  for (const Collider& c : cols)
    if (c.r < 0 && !c.soft && !c.rail && c.brk <= 0 && c.hw > 2.2 && c.hd > 2.2 && c.hw < 40 && c.hd < 40 && c.top > ground(c.x, c.z) + 2.5) houses.push_back(&c);
  const double CELL = 96;
  std::map<std::pair<int, int>, std::pair<dvec3, Geo>> geo;
  constexpr int R = 9;                                                       // points across the bank
  const double out[R] = {-0.6, 0.0, 0.10, 0.22, 0.36, 0.52, 0.68, 0.84, 1.0}, up[R] = {1.0, 1.0, 0.95, 0.80, 0.58, 0.34, 0.16, 0.05, 0.0};
  for (size_t hi = 0; hi < houses.size(); hi++) {
    const Collider& c = *houses[hi];
    const double cs = std::cos(c.rot), sn = std::sin(c.rot);
    auto at = [&](double lx, double lz) { return dvec2(c.x + lx * cs - lz * sn, c.z + lx * sn + lz * cs); };
    const dvec2 corner[4] = {{-c.hw, -c.hd}, {c.hw, -c.hd}, {c.hw, c.hd}, {-c.hw, c.hd}};
    std::pair<dvec3, Geo>& G = geo[{int(std::floor(c.x / CELL)), int(std::floor(c.z / CELL))}];
    if (G.second.pos.empty()) G.first = dvec3(c.x, ground(c.x, c.z), c.z);
    for (int e = 0; e < 4; e++) {
      const dvec2 a = corner[e], b = corner[(e + 1) % 4], t = glm::normalize(b - a), n(t.y, -t.x);
      const double L = glm::length(b - a);
      const int N = std::max(2, int(std::ceil(L / 0.6)));
      std::vector<double> H(size_t(N) + 1), W(size_t(N) + 1);
      for (int i = 0; i <= N; i++) {
        const double s = L * i / N;
        const dvec2 foot = at((a + t * s).x, (a + t * s).y);
        const dvec2 p = at((a + t * s + n * 0.5).x, (a + t * s + n * 0.5).y), q = at((a + t * s + n * 1.3).x, (a + t * s + n * 1.3).y);
        bool no = free(p.x, p.y) || free(q.x, q.y);
        double room = 9;   // (how far to the next house: in a narrow gap the bank stays low and narrow)
        for (size_t o = 0; o < houses.size() && !no; o++) {
          if (o == hi || std::hypot(houses[o]->x - foot.x, houses[o]->z - foot.y) > 60) continue;
          no = inBox(*houses[o], p.x, p.y, 0.1);
          for (double m = 1.0; m < room && !no; m += 0.5) { const dvec2 k = at((a + t * s + n * m).x, (a + t * s + n * m).y); if (inBox(*houses[o], k.x, k.y, 0)) room = m; }
        }
        // never quite even: long, soft swells along the wall
        H[size_t(i)] = no ? 0 : 0.14 + 0.30 * wave(foot.x * 0.21, foot.y * 0.21);
        W[size_t(i)] = std::min(1.1 + 1.1 * wave(foot.x * 0.17 + 40, foot.y * 0.17), std::max(0.3, room * 0.5));
        if (room < 4) H[size_t(i)] *= 0.35 + 0.65 * room / 4;
      }
      // (it runs out softly towards a free place)
      for (int pass = 0; pass < 4; pass++) for (int i = 0; i <= N; i++) {
        const double l = i ? H[size_t(i - 1)] : H[0], r = i < N ? H[size_t(i + 1)] : H[size_t(N)];
        H[size_t(i)] = std::min(H[size_t(i)], std::min(l, r) + 0.09);
      }
      const uint32_t base = uint32_t(G.second.pos.size());
      for (int i = 0; i <= N; i++) {
        const double s = L * i / N;
        // (round the corner: the ends lean out diagonally, so two walls' banks meet)
        const double lean = i == 0 ? -1 : i == N ? 1 : 0;
        double least = out[0] * W[size_t(i)];
        if (room) for (; least < 0.9; least += 0.06) { const dvec2 q = at((a + t * s + n * least).x, (a + t * s + n * least).y); if (!room(q.x, q.y)) break; }
        for (int j = 0; j < R; j++) {
          const double o = std::max(least, out[j] * W[size_t(i)]);
          const dvec2 l = a + t * (s + lean * std::max(0.0, o) * std::min(1.0, H[size_t(i)] / 0.14)) + n * o, w = at(l.x, l.y);
          const double g = ground(w.x, w.y), y = H[size_t(i)] < 0.02 ? g - 0.25 : g + up[j] * H[size_t(i)] - (j == R - 1 ? 0.05 : 0.0);
          G.second.pos.push_back(vec3(dvec3(w.x, y, w.y) - G.first));
          G.second.nor.push_back(vec3(0, 1, 0));
          G.second.uv.push_back(vec2(j == R - 1 ? 1.f : j == R - 2 ? 0.75f : j == R - 3 ? 0.4f : 0.f, 0));
        }
      }
      for (int i = 0; i < N; i++) {
        if (H[size_t(i)] < 0.02 && H[size_t(i + 1)] < 0.02) continue;
        for (int j = 0; j + 1 < R; j++) {
          const uint32_t p = base + uint32_t(i * R + j), q = p + uint32_t(R);
          // (no snow up a step of metres: a bridge's deck over the wall counts as ground, and hung a sheet of snow down from it)
          const float y0 = G.second.pos[p].y, y1 = G.second.pos[q].y, y2 = G.second.pos[p + 1].y, y3 = G.second.pos[q + 1].y;
          if (std::max({y0, y1, y2, y3}) - std::min({y0, y1, y2, y3}) > 2.5f) continue;
          for (uint32_t v : {p, q, p + 1, q, q + 1, p + 1}) G.second.idx.push_back(v);
        }
      }
      walls_++;
    }
  }
  // (drawn as pieces of the ground itself, terrain.cpp's vertices: the same snow, light and shadow as what lies beside
  // them; at the outer edge the ground's own normal, so no line shows where they end)
  constexpr size_t FLOATS = 11;
  for (auto& kv : geo) {
    const dvec3 at0 = kv.second.first;
    Geo& g = kv.second.second;
    if (g.idx.empty()) continue;
    g.smoothNormals();
    for (size_t t = 0; t + 2 < g.idx.size(); t += 3) {
      const dvec3 A = at0 + dvec3(g.pos[g.idx[t]]), B = at0 + dvec3(g.pos[g.idx[t + 1]]), C = at0 + dvec3(g.pos[g.idx[t + 2]]);
      const int n = std::max(1, int(std::ceil(std::max(glm::length(B - A), std::max(glm::length(C - A), glm::length(C - B))) / 0.15)));
      for (int i = 0; i <= n; i++) for (int j = 0; i + j <= n; j++) {
        const dvec3 p = A + (B - A) * (double(i) / n) + (C - A) * (double(j) / n);
        const double h = p.y - ground(p.x, p.z);
        if (h < 0.01) continue;
        float& v = grid_[cell(std::floor(p.x / RASTER), std::floor(p.z / RASTER))];
        v = std::max(v, float(h));
      }
    }
    std::vector<float> v(g.pos.size() * FLOATS, 0.f);
    Cell c;
    c.at = dvec3(at0.x, 0, at0.z);
    for (size_t k = 0; k < g.pos.size(); k++) {
      const dvec3 p = at0 + dvec3(g.pos[k]);
      const double hl = ground(p.x - 0.8, p.z), hr = ground(p.x + 0.8, p.z), hd = ground(p.x, p.z - 0.8), hu = ground(p.x, p.z + 0.8);
      const vec3 gn = glm::normalize(vec3(float(hl - hr), 1.6f, float(hd - hu)));
      vec3 n = g.nor[k].y < 0 ? -g.nor[k] : g.nor[k];
      n = glm::normalize(glm::mix(n, gn, g.uv[k].x));
      float* o = &v[k * FLOATS];
      o[0] = g.pos[k].x; o[1] = float(p.y); o[2] = g.pos[k].z;
      o[3] = n.x; o[4] = n.y; o[5] = n.z;
      c.lo = glm::min(c.lo, p); c.hi = glm::max(c.hi, p);
    }
    const PackedVerts pv = packGround(v.data(), g.pos.size(), FLOATS);
    c.vbo = dev.createBuffer(gfx::BufferUsage::Vertex, pv.data.data(), pv.data.size());
    c.ibo = dev.createIndices(g.idx.data(), g.idx.size());
    c.vi = dev.createVertexInput(pv.layout, {c.vbo}, c.ibo);
    c.count = uint32_t(g.idx.size());
    cells_.push_back(c);
  }
}

double SnowDrifts::over(double x, double z) const {
  if (grid_.empty()) return 0;
  const double fx = x / RASTER - 0.5, fz = z / RASTER - 0.5, i = std::floor(fx), j = std::floor(fz), u = fx - i, v = fz - j;
  auto at = [&](double a, double b) { auto it = grid_.find(cell(a, b)); return it == grid_.end() ? 0.0 : double(it->second); };
  return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
}

void SnowDrifts::submit(Renderer& r, const dvec3& cam) const {
  for (const Cell& c : cells_) {
    if (glm::length(glm::clamp(cam, c.lo, c.hi) - cam) > 260 || !r.visible(c.lo, c.hi)) continue;
    r.submitTerrain(c.vi, c.count, c.at, false, true, c.lo, c.hi);
  }
}
} // namespace sl
