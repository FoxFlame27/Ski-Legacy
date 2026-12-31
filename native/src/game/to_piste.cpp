#include "game/to_piste.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl::to_piste {

namespace {
/// nothing within r of the spot that you would stand in
bool clear(const Scenery& sc, double x, double z, double y, double r) {
  if (const std::vector<int>* cell = sc.collidersNear(x, z))
    for (int i : *cell) {
      const Collider& c = sc.colliders()[size_t(i)];
      if (c.top < y - 0.3 || c.low > y + 2.2) continue;
      double d;
      if (c.r >= 0) d = std::hypot(c.x - x, c.z - z) - c.r;
      else {
        const double dx = x - c.x, dz = z - c.z, cs = std::cos(c.rot), sn = std::sin(c.rot);
        const double u = std::max(0.0, std::fabs(dx * cs + dz * sn) - c.hw), v = std::max(0.0, std::fabs(-dx * sn + dz * cs) - c.hd);
        d = std::hypot(u, v);
      }
      if (d < r) return false;
    }
  return !sc.treeAt(x, z, r, true) && !sc.rockAt(x, z, r, 0.3);
}
} // namespace

Spot find(World& world, const Scenery& scenery, const std::vector<Line>& runs, const dvec3& from) {
  // every point of every run by how far it is, a run above you by half as much again as it lies higher
  struct At { double cost; int run; size_t i; };
  std::vector<At> at;
  for (size_t r = 0; r < runs.size(); r++) {
    if (!runs[r].open || !runs[r].pts || runs[r].pts->size() < 3) continue;
    const auto& P = *runs[r].pts;
    double best = 1e18;
    size_t bi = 0;
    for (size_t i = 0; i + 1 < P.size(); i++) {
      const double d = std::hypot(P[i].x - from.x, P[i].y - from.z);
      if (d >= best) continue;   // (it can only cost more than it is far)
      const double c = d + 1.5 * std::max(0.0, world.height(P[i].x, P[i].y) - from.y);
      if (c < best) { best = c; bi = i; }
    }
    at.push_back({best, int(r), bi});
  }
  std::sort(at.begin(), at.end(), [](const At& a, const At& b) { return a.cost < b.cost; });
  for (size_t k = 0; k < at.size() && k < 6; k++) {
    const auto& P = *runs[size_t(at[k].run)].pts;
    // from that point on down the run (then up it) to the first place that is free
    for (int n = 0; n < 60; n++) {
      const long i = long(at[k].i) + (n % 2 ? -(n + 1) / 2 : n / 2);
      if (i < 0 || size_t(i) + 1 >= P.size()) continue;
      dvec2 a = P[size_t(i)], b = P[std::min(P.size() - 1, size_t(i) + 3)];
      if (glm::length(b - a) < 0.5) { b = a; a = P[size_t(std::max(0L, i - 3))]; }
      dvec2 dir = b - a;
      if (glm::length(dir) < 1e-6) continue;
      dir = glm::normalize(dir);
      const dvec2 mid = P[size_t(i)], out(-dir.y, dir.x);
      const CorridorHit c = world.corridorAt(mid.x, mid.y);
      if (!c.any || !c.groomed || c.island || world.height(mid.x, mid.y) > from.y + 400) continue;
      // (toward your side of the run, not into its edge)
      const double side = (from.x - mid.x) * out.x + (from.z - mid.y) * out.y, w = std::max(0.0, c.w * 0.45);
      for (const double q : {std::clamp(side, -w, w), std::clamp(side, -w, w) * 0.4, 0.0, -std::clamp(side, -w, w) * 0.5}) {
        const double x = mid.x + out.x * q, z = mid.y + out.y * q;
        const CorridorHit h = world.corridorAt(x, z);
        if (!h.any || !h.groomed || h.island || h.d > -1) continue;
        const double y = world.pisteHeight(x, z);
        // (under a bridge or in a tunnel the snow you would stand on is not the run)
        if (std::fabs(world.groundHeight(x, z, y + 0.5) - y) > 0.6 || !clear(scenery, x, z, y, 1.5)) continue;
        // (down the hill, whichever way the line was drawn)
        const double down = world.pisteHeight(x - dir.x * 6, z - dir.y * 6) - world.pisteHeight(x + dir.x * 6, z + dir.y * 6);
        const dvec2 f = down >= -0.4 ? dir : -dir;
        Spot s;
        s.ok = true; s.x = x; s.z = z; s.heading = std::atan2(f.x, f.y); s.away = std::hypot(x - from.x, z - from.z); s.run = at[k].run;
        return s;
      }
    }
  }
  return {};
}

} // namespace sl::to_piste
