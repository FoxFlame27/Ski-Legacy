#include "world/solid_map.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_set>

namespace sl {

std::shared_ptr<SolidMap::Tile> SolidMap::build(int64_t ti, int64_t tj, const Source& s, const std::function<double(double, double)>& ground,
                                                const std::function<bool(double, double, double)>& covered) {
  const auto t0 = std::chrono::steady_clock::now();
  auto T = std::make_shared<Tile>();
  const double X0 = double(ti) * TILE, Z0 = double(tj) * TILE, X1 = X0 + TILE, Z1 = Z0 + TILE;
  // the bare ground on a 2 m grid (what is far over or under it nobody meets)
  constexpr int G = int(TILE / 2) + 1;
  std::vector<double> g(size_t(G) * G);
  double gLo = 1e9, gHi = -1e9;
  for (int j = 0; j < G; j++) for (int i = 0; i < G; i++) { const double h = ground(X0 + i * 2, Z0 + j * 2); g[size_t(j) * G + i] = h; gLo = std::min(gLo, h); gHi = std::max(gHi, h); }
  auto over = [&](double x, double z) { return g[size_t(std::clamp(int((z - Z0) / 2 + 0.5), 0, G - 1)) * G + size_t(std::clamp(int((x - X0) / 2 + 0.5), 0, G - 1))]; };
  std::unordered_map<uint64_t, uint32_t> seenW, seenF;
  constexpr double CELL = 0.10, FCELL = 0.16;
  auto wallPt = [&](double x, double z, int k, double y, bool big) {
    if (x < X0 || x >= X1 || z < Z0 || z >= Z1) return;
    const uint64_t id = (uint64_t(uint32_t(int((x - X0) / CELL))) << 40) | (uint64_t(uint32_t(int((z - Z0) / CELL))) << 24) | uint64_t(uint32_t(k + (1 << 22)) & 0xffffffu);
    auto [it, fresh] = seenW.emplace(id, uint32_t(T->wall.size()));
    if (!fresh) { if (big) T->wall[it->second].big = 1; return; }
    T->wall.push_back({float(x - X0), float(z - Z0), float(y), big ? 1.f : 0.f});
  };
  s.feed([&](const dvec3& a, const dvec3& b, const dvec3& c, bool big) {
    const double loX = std::min({a.x, b.x, c.x}), hiX = std::max({a.x, b.x, c.x}), loZ = std::min({a.z, b.z, c.z}), hiZ = std::max({a.z, b.z, c.z});
    if (hiX < X0 || loX > X1 || hiZ < Z0 || loZ > Z1) return;
    const double lo = std::min({a.y, b.y, c.y}), hi = std::max({a.y, b.y, c.y});
    if (hi < gLo - 1 || lo > gHi + 9) return;
    const dvec3 n = glm::cross(b - a, c - a);
    const double A = glm::length(n);
    if (A < 1e-7) return;
    const double up = std::fabs(n.y) / A;
    if (up < 0.75) {
      // where the levels (every 40 cm) cut it: a line, a point every 9 cm
      for (int k = int(std::ceil(std::max(lo, gLo - 1) / STEP)); k * STEP <= std::min(hi, gHi + 9); k++) {
        const double y = k * STEP;
        dvec2 q[3]; int m = 0;
        const dvec3* v[3] = {&a, &b, &c};
        for (int e = 0; e < 3 && m < 2; e++) {
          const dvec3 &p = *v[e], &r = *v[(e + 1) % 3];
          if ((p.y <= y) == (r.y <= y)) continue;
          const double t = (y - p.y) / (r.y - p.y);
          q[m++] = {p.x + (r.x - p.x) * t, p.z + (r.z - p.z) * t};
        }
        if (m < 2) continue;
        const int s2 = std::clamp(int(std::ceil(glm::length(q[1] - q[0]) / 0.09)), 1, 2000);
        for (int i = 0; i <= s2; i++) { const dvec2 p = q[0] + (q[1] - q[0]) * (double(i) / s2); wallPt(p.x, p.y, k, y, big); }
      }
      // (a rail, a board's edge: between two levels, along its three edges at its own height)
      if (std::floor(lo / STEP) == std::floor(hi / STEP)) {
        const double y = (lo + hi) / 2;
        const int k = 1000000 + int(std::floor(y / 0.1));
        const dvec3* v[3] = {&a, &b, &c};
        for (int e = 0; e < 3; e++) {
          const dvec3 &p = *v[e], &r = *v[(e + 1) % 3];
          const int s2 = std::clamp(int(std::ceil(std::hypot(r.x - p.x, r.z - p.z) / 0.09)), 1, 2000);
          for (int i = 0; i <= s2; i++) wallPt(p.x + (r.x - p.x) * i / s2, p.z + (r.z - p.z) * i / s2, k, y, big);
        }
      }
    } else if (up > 0.88) {
      const double d = n.y;
      for (int j = std::max(0, int(std::floor((loZ - Z0) / FCELL))); j <= std::min(int(TILE / FCELL), int((hiZ - Z0) / FCELL)); j++)
        for (int i = std::max(0, int(std::floor((loX - X0) / FCELL))); i <= std::min(int(TILE / FCELL), int((hiX - X0) / FCELL)); i++) {
          const double x = X0 + (i + 0.5) * FCELL, z = Z0 + (j + 0.5) * FCELL;
          auto side = [&](const dvec3& p, const dvec3& r) { return (r.x - p.x) * (z - p.z) - (r.z - p.z) * (x - p.x); };
          const double e0 = side(a, b), e1 = side(b, c), e2 = side(c, a);
          if (!((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0))) continue;
          const double y = a.y - (n.x * (x - a.x) + n.z * (z - a.z)) / d, h = y - over(x, z);
          if (h < -1 || h > 9 || x >= X1 || z >= Z1) continue;
          const uint64_t id = (uint64_t(uint32_t(i)) << 40) | (uint64_t(uint32_t(j)) << 24) | uint64_t(uint32_t(int(std::floor(y / 0.12)) + (1 << 22)) & 0xffffffu);
          auto [it, fresh] = seenF.emplace(id, uint32_t(T->floor.size()));
          if (fresh) T->floor.push_back({float(x - X0), float(z - Z0), float(y), 0});
          else if (float(y) > T->floor[it->second].y) T->floor[it->second].y = float(y);
        }
    }
  });
  // (what a collider box stops already stays with the box: its smooth faces)
  T->wall.erase(std::remove_if(T->wall.begin(), T->wall.end(), [&](const Pt& p) {
    const double h = p.y - over(X0 + p.x, Z0 + p.z);
    return h < -0.6 || h > 9 || (covered && covered(X0 + p.x, Z0 + p.z, p.y));
  }), T->wall.end());
  auto sortInto = [](std::vector<Pt>& v, std::vector<uint32_t>& at) {
    auto cell = [](const Pt& p) { return uint32_t(std::clamp(int(p.z), 0, N - 1) * N + std::clamp(int(p.x), 0, N - 1)); };
    at.assign(size_t(N) * N + 1, 0);
    for (const Pt& p : v) at[cell(p) + 1]++;
    for (size_t i = 0; i < size_t(N) * N; i++) at[i + 1] += at[i];
    std::vector<Pt> out(v.size());
    std::vector<uint32_t> w(at.begin(), at.end() - 1);
    for (const Pt& p : v) out[w[cell(p)]++] = p;
    v.swap(out);
  };
  sortInto(T->wall, T->wallAt);
  sortInto(T->floor, T->floorAt);
  T->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return T;
}

void SolidMap::update(const dvec3& p) {
  if (!gather || !ground) return;
  for (auto it = work_.begin(); it != work_.end();) {
    if (it->second.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
    auto t = it->second.get();
    lastMs = t->ms;
    tiles_[it->first] = std::move(t);
    it = work_.erase(it);
  }
  const int64_t ci = int64_t(std::floor(p.x / TILE)), cj = int64_t(std::floor(p.z / TILE));
  for (auto it = tiles_.begin(); it != tiles_.end();) {
    const int64_t i = it->first >> 32, j = int64_t(int32_t(it->first & 0xffffffff));
    if (std::llabs(i - ci) > 2 || std::llabs(j - cj) > 2) it = tiles_.erase(it); else ++it;
  }
  static const int NEAR[9][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
  for (auto& o : NEAR) {
    if (work_.size() >= 2) break;
    const int64_t i = ci + o[0], j = cj + o[1], k = key(i, j);
    if (tiles_.count(k) || work_.count(k)) continue;
    Source s = gather(dvec2(double(i) * TILE, double(j) * TILE), dvec2(double(i + 1) * TILE, double(j + 1) * TILE));
    auto G = ground; auto C = covered;
    work_[k] = std::async(std::launch::async, [i, j, s = std::move(s), G, C] { return build(i, j, s, G, C); });
  }
}

void SolidMap::finish(const dvec3& p) {
  for (int n = 0; n < 40; n++) {
    update(p);
    if (work_.empty()) break;
    for (auto& [k, w] : work_) w.wait();
  }
}

void SolidMap::clear() {
  for (auto& [k, w] : work_) w.wait();
  work_.clear(); tiles_.clear();
}

size_t SolidMap::points() const { size_t n = 0; for (auto& [k, t] : tiles_) n += t->wall.size() + t->floor.size(); return n; }

double SolidMap::floor(double x, double z, double yMax) const {
  double best = std::nan("");
  if (!on || !floorsOn || tiles_.empty()) return best;
  // the nearest point of the raster on each side: within 15 cm (the foot rests on an edge too)
  for (int64_t i = int64_t(std::floor((x - 0.15) / TILE)); i <= int64_t(std::floor((x + 0.15) / TILE)); i++)
    for (int64_t j = int64_t(std::floor((z - 0.15) / TILE)); j <= int64_t(std::floor((z + 0.15) / TILE)); j++) {
      auto it = tiles_.find(key(i, j));
      if (it == tiles_.end() || it->second->floor.empty()) continue;
      const Tile& T = *it->second;
      const double lx = x - double(i) * TILE, lz = z - double(j) * TILE;
      for (int cz = std::max(0, int(std::floor(lz - 0.15))); cz <= std::min(N - 1, int(std::floor(lz + 0.15))); cz++)
        for (int cx = std::max(0, int(std::floor(lx - 0.15))); cx <= std::min(N - 1, int(std::floor(lx + 0.15))); cx++)
          for (uint32_t q = T.floorAt[size_t(cz * N + cx)]; q < T.floorAt[size_t(cz * N + cx) + 1]; q++) {
            const Pt& p = T.floor[q];
            if (p.y > yMax || std::fabs(p.x - lx) > 0.15 || std::fabs(p.z - lz) > 0.15) continue;
            if (std::isnan(best) || p.y > best) best = p.y;
          }
    }
  return best;
}

double SolidMap::dist(double x, double z, double feet, bool bigOnly) const {
  double best = 2;
  dvec2 n{0};
  (void)n;
  for (int64_t i = int64_t(std::floor((x - 2) / TILE)); i <= int64_t(std::floor((x + 2) / TILE)); i++)
    for (int64_t j = int64_t(std::floor((z - 2) / TILE)); j <= int64_t(std::floor((z + 2) / TILE)); j++) {
      auto it = tiles_.find(key(i, j));
      if (it == tiles_.end()) continue;
      const Tile& T = *it->second;
      const double lx = x - double(i) * TILE, lz = z - double(j) * TILE;
      for (int cz = std::max(0, int(std::floor(lz - best))); cz <= std::min(N - 1, int(std::floor(lz + best))); cz++)
        for (int cx = std::max(0, int(std::floor(lx - best))); cx <= std::min(N - 1, int(std::floor(lx + best))); cx++)
          for (uint32_t q = T.wallAt[size_t(cz * N + cx)]; q < T.wallAt[size_t(cz * N + cx) + 1]; q++) {
            const Pt& p = T.wall[q];
            if (p.y < feet + BODY_LO || p.y > feet + BODY_HI || (bigOnly && p.big == 0)) continue;
            best = std::min(best, std::hypot(p.x - lx, p.z - lz));
          }
    }
  return best;
}

bool SolidMap::push(double& x, double& z, double feet, double R, bool bigOnly, dvec2& n) const {
  if (!on || tiles_.empty()) return false;
  bool hit = false;
  for (int round = 0; round < 6; round++) {
    double best = R - 1e-4; dvec2 at{0}; bool any = false;
    for (int64_t i = int64_t(std::floor((x - R) / TILE)); i <= int64_t(std::floor((x + R) / TILE)); i++)
      for (int64_t j = int64_t(std::floor((z - R) / TILE)); j <= int64_t(std::floor((z + R) / TILE)); j++) {
        auto it = tiles_.find(key(i, j));
        if (it == tiles_.end() || it->second->wall.empty()) continue;
        const Tile& T = *it->second;
        const double ox = double(i) * TILE, oz = double(j) * TILE, lx = x - ox, lz = z - oz;
        for (int cz = std::max(0, int(std::floor(lz - R))); cz <= std::min(N - 1, int(std::floor(lz + R))); cz++)
          for (int cx = std::max(0, int(std::floor(lx - R))); cx <= std::min(N - 1, int(std::floor(lx + R))); cx++)
            for (uint32_t q = T.wallAt[size_t(cz * N + cx)]; q < T.wallAt[size_t(cz * N + cx) + 1]; q++) {
              const Pt& p = T.wall[q];
              if (p.y < feet + BODY_LO || p.y > feet + BODY_HI || (bigOnly && p.big == 0)) continue;
              const double d = std::hypot(p.x - lx, p.z - lz);
              if (d < best) { best = d; at = {ox + p.x, oz + p.z}; any = true; }
            }
      }
    if (!any) break;
    dvec2 d(x - at.x, z - at.y);
    const double l = glm::length(d);
    d = l > 1e-6 ? d / l : dvec2(1, 0);
    x = at.x + d.x * R; z = at.y + d.y * R;
    n = d; hit = true;
  }
  return hit;
}
} // namespace sl
