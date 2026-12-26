#include "player/body_solids.h"
#include <algorithm>
#include <cmath>

namespace sl {
using three::V3;

double BodySolids::ground(double x, double z, double y, V3& n) const {
  const double h = world->standHeight(x, z, y + 0.35);
  if (y - h > 1.5) { n = V3(0, 1, 0); return h; }
  constexpr double E = 0.25;
  const double hx = world->standHeight(x + E, z, h + 0.35), hz = world->standHeight(x, z + E, h + 0.35);
  n = V3(-std::clamp((hx - h) / E, -2.0, 2.0), 1, -std::clamp((hz - h) / E, -2.0, 2.0));
  n = n / glm::length(n);
  return h;
}

void BodySolids::look(const V3& c) {
  at = c;
  trees = rocks = boxes = walls = false;
  if (scenery) {
    trees = scenery->treeAt(c.x, c.z, 1.8, false) != nullptr;
    rocks = scenery->rockAt(c.x, c.z, 1.8, 2.6) != nullptr;
    boxes = true;
  }
  walls = solids && solids->dist(c.x, c.z, c.y - 0.9) < 1.8;
}

bool BodySolids::push(V3& p, double r, V3& n) const {
  bool any = false;
  auto round = [&](double cx, double cz, double R) {
    double dx = p.x - cx, dz = p.z - cz, d = std::hypot(dx, dz);
    if (d >= R + r) return;
    if (d < 1e-6) { dx = 1; d = 1; }
    n = V3(dx / d, 0, dz / d);
    p.x = cx + n.x * (R + r); p.z = cz + n.z * (R + r);
    any = true;
  };
  if (trees) if (const Tree* t = scenery->treeAt(p.x, p.z, r, false)) if (t->type != 4) round(t->x, t->z, t->trunk);
  if (rocks) if (const Rock* k = scenery->rockAt(p.x, p.z, r, 2.6)) if (p.y < double(k->y) + 0.75 * k->s) round(k->x, k->z, k->r);
  if (boxes) {
    auto test = [&](const Collider& c) {
      if (c.soft || (c.top < 1e29 && p.y > c.top)) return;
      const double reach = (c.r >= 0 ? c.r : std::hypot(c.hw, c.hd)) + r;
      if (std::fabs(p.x - c.x) > reach || std::fabs(p.z - c.z) > reach) return;
      if (c.r >= 0) { round(c.x, c.z, c.r); return; }
      const double cs = std::cos(-c.rot), sn = std::sin(-c.rot);
      const double lx = (p.x - c.x) * cs - (p.z - c.z) * sn, lz = (p.x - c.x) * sn + (p.z - c.z) * cs;
      const double ox = c.hw + r - std::fabs(lx), oz = c.hd + r - std::fabs(lz);
      if (ox <= 0 || oz <= 0) return;
      double nlx = 0, nlz = 0;
      if (ox < oz) nlx = lx >= 0 ? 1 : -1; else nlz = lz >= 0 ? 1 : -1;
      const double c2 = std::cos(c.rot), s2 = std::sin(c.rot);
      n = V3(nlx * c2 - nlz * s2, 0, nlx * s2 + nlz * c2);
      p += n * std::min(ox, oz);
      any = true;
    };
    if (scenery->hasResort()) { if (const std::vector<int>* near = scenery->collidersNear(p.x, p.z)) for (int i : *near) test(scenery->colliders()[size_t(i)]); }
    else for (const Collider& c : scenery->colliders()) test(c);
    for (const Collider& c : scenery->dynamic) test(c);
  }
  if (walls) {
    double x = p.x, z = p.z;
    dvec2 nw{0};
    if (solids->push(x, z, p.y - 0.9, r, false, nw) && std::hypot(x - p.x, z - p.z) < 0.6) { p.x = x; p.z = z; n = V3(nw.x, 0, nw.y); any = true; }
  }
  return any;
}
} // namespace sl
