// What stops a falling body: the ground, trunks, rocks, collider boxes, vehicles and the drawn walls, for one ball at a
// time (player/ragdoll). Shared by the player's falls and the other skiers'.
#pragma once
#include "player/ragdoll.h"
#include "world/scenery.h"
#include "world/solid_map.h"
#include "world/world.h"

namespace sl {
struct BodySolids {
  World* world = nullptr;
  Scenery* scenery = nullptr;
  const SolidMap* solids = nullptr;
  Ragdoll::V3 at{0};   // the body's middle: what lies further than 1.8 m from it is not asked for
  bool trees = false, rocks = false, boxes = false, walls = false;
  /// once a tick: what stands near enough to matter
  void look(const Ragdoll::V3& c);
  double ground(double x, double z, double y, Ragdoll::V3& n) const;
  bool push(Ragdoll::V3& p, double r, Ragdoll::V3& n) const;
  void bind(Ragdoll& d) {
    d.ground = [this](double x, double z, double y, Ragdoll::V3& n) { return ground(x, z, y, n); };
    d.solid = [this](Ragdoll::V3& p, double r, Ragdoll::V3& n) { return push(p, r, n); };
  }
};
} // namespace sl
