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
bool inBox(const Collider& c, double x, double z, double pad) {
  if (c.r >= 0) return false;
  const double dx = x - c.x, dz = z - c.z, cs = std::cos(c.rot), sn = std::sin(c.rot);
  return std::fabs(dx * cs + dz * sn) < c.hw + pad && std::fabs(-dx * sn + dz * cs) < c.hd + pad;
}
}

void SnowDrifts::build(gfx::Device& dev, const std::vector<Collider>& cols, const std::function<double(double, double)>& ground,
                       const std::function<bool(double, double)>& free) {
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
        for (size_t o = 0; o < houses.size() && !no; o++) no = o != hi && inBox(*houses[o], p.x, p.y, 0.1);
        // never quite even: long, soft swells along the wall
        H[size_t(i)] = no ? 0 : 0.14 + 0.30 * wave(foot.x * 0.21, foot.y * 0.21);
        W[size_t(i)] = 1.1 + 1.1 * wave(foot.x * 0.17 + 40, foot.y * 0.17);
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
        for (int j = 0; j < R; j++) {
          const double o = out[j] * W[size_t(i)];
          const dvec2 l = a + t * (s + lean * std::max(0.0, o)) + n * o, w = at(l.x, l.y);
          const double g = ground(w.x, w.y), y = H[size_t(i)] < 0.02 ? g - 0.25 : g + up[j] * H[size_t(i)] - (j == R - 1 ? 0.05 : 0.0);
          G.second.pos.push_back(vec3(dvec3(w.x, y, w.y) - G.first));
          G.second.nor.push_back(vec3(0, 1, 0));
          G.second.uv.push_back(vec2(0));
          G.second.col.push_back(vec3(0.90f, 0.888f, 0.87f));
        }
      }
      for (int i = 0; i < N; i++) {
        if (H[size_t(i)] < 0.02 && H[size_t(i + 1)] < 0.02) continue;
        for (int j = 0; j + 1 < R; j++) {
          const uint32_t p = base + uint32_t(i * R + j), q = p + uint32_t(R);
          for (uint32_t v : {p, q, p + 1, q, q + 1, p + 1}) G.second.idx.push_back(v);
        }
      }
      walls_++;
    }
  }
  Material m;
  m.baseColor = vec4(1); m.vertexColor = true; m.roughness = 0.82f; m.metallic = 0; m.shading = 10; m.doubleSided = true;
  for (auto& kv : geo) {
    Geo& g = kv.second.second;
    if (g.idx.empty()) continue;
    g.smoothNormals();
    for (vec3& n : g.nor) if (n.y < 0) n = -n;
    Cell c;
    c.at = kv.second.first;
    for (const vec3& p : g.pos) { c.lo = glm::min(c.lo, c.at + dvec3(p)); c.hi = glm::max(c.hi, c.at + dvec3(p)); }
    c.model = buildModel(dev, {{std::move(g), m}}, "snow_drifts");
    cells_.push_back(std::move(c));
  }
}

void SnowDrifts::submit(Renderer& r, const dvec3& cam) const {
  for (const Cell& c : cells_) {
    if (glm::length(glm::clamp(cam, c.lo, c.hi) - cam) > 260 || !r.visible(c.lo, c.hi)) continue;
    r.submitModel(*c.model, c.at, mat4(1), nullptr, false);
  }
}
} // namespace sl
