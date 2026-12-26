// Your own body as you see it from the driver's seat. Looking ahead there are only your sleeves and hands at the wheel;
// chest, lap and legs come in, softly, once you look down at yourself (Dec 26 2026, the user: "make sure the body doesn't
// take up the full screen, only if you look down"). The figure is one skinned mesh: its triangles are split here into
// the arms (skinned to the arm bones and what hangs on them) and the rest, over the same vertices.
#pragma once
#include "engine/model.h"
#include <memory>

namespace sl {
struct RigModel;

struct DriverView {
  std::shared_ptr<Model> arms, body;
  const Model* of = nullptr;   // the figure they were split from (another outfit: split again)
  bool ok() const { return arms && body; }
  /// splits `m` (once per figure); false: it has no CPU copy to split
  bool make(gfx::Device& dev, const Model& m, const RigModel& rig);
  void clear(gfx::Device& dev);
  /// how much of the body shows (0 .. 1) with the head `down` radians below the level
  static float share(double down);
};
} // namespace sl
