#include "game/traincam_test.h"
#include "core/log.h"
#include "engine/renderer.h"
#include "world/scenery.h"
#include "world/world.h"
#include <cmath>
#include <cstdio>

namespace sl {

void TrainCamTest::see(const Camera& cam, const World& world, const Scenery& sc, bool underground, const dvec3& train) {
  frames_++;
  const dvec3 p = cam.pos;
  const double g = world.height(p.x, p.z);
  bool in[4] = {!underground && g > p.y - 0.15, underground && g < p.y, false, false};
  if (const Tree* t = sc.treeAt(p.x, p.z, 0.25, true); t && !underground) in[2] = p.y < double(t->y) + double(t->s) * 0.9;
  if (const std::vector<int>* near = sc.collidersNear(p.x, p.z); near && !underground)
    for (int ci : *near) {
      const Collider& c = sc.colliders()[size_t(ci)];
      if (c.soft || c.rail || c.brk > 0) continue;
      const double top = c.top < 1e6 ? c.top : world.height(c.x, c.z) + 5;
      if (p.y > top) continue;
      if (c.r >= 0) in[3] = in[3] || std::hypot(p.x - c.x, p.z - c.z) < c.r;
      else { const double cs = std::cos(-c.rot), sn = std::sin(-c.rot), lx = (p.x - c.x) * cs - (p.z - c.z) * sn, lz = (p.x - c.x) * sn + (p.z - c.z) * cs; in[3] = in[3] || (std::fabs(lx) < c.hw && std::fabs(lz) < c.hd); }
    }
  for (int i = 0; i < 4; i++) {
    Kind& k = k_[i];
    if (in[i]) { k.n++; if (!k.in && ++k.runs <= 5) { char b[120]; std::snprintf(b, sizeof b, " (%.0f, %.0f, %.0f; train %.0f, %.0f)", p.x, p.y, p.z, train.x, train.z); k.where += b; } }
    k.in = in[i];
  }
}

void TrainCamTest::report(const char* what) {
  static const char* N[4] = {"in the ground", "mountain left out though outside", "in a tree", "in a house or post"};
  for (int i = 0; i < 4; i++) SL_INFO("[traincam] %s, %d pictures: %s %d (%d times)%s%s", what, frames_, N[i], k_[i].n, k_[i].runs, k_[i].runs ? " at" : "", k_[i].where.c_str());
  *this = TrainCamTest{};
}

} // namespace sl
