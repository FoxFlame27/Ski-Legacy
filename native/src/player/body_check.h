// Is a body still the shape it was made in? A character's skinned mesh is cut into rings (the trunk by height, the
// upper arms, forearms, thighs and shins along their bones, the head), and every ring's girth in a pose is measured
// against the same ring at rest: a back that swells, a waist that is pinched thin, a limb stretched or torn.
//   ski_legacy --verify-bodies            every character through skiing, falls, stops and jumps, near and far copies
//   SKI_LEGACY_BODYLOG=1 ski_legacy ...   every body the game really draws, while it plays (game/people.cpp drawRig)
#pragma once
#include "engine/model.h"
#include <memory>
#include <string>
#include <vector>

namespace sl {
class AssetManager;
struct RigModel;
class SkierRig;

class BodyCheck {
public:
  enum Part { Trunk, Head, LArm, RArm, LFore, RFore, LThigh, RThigh, LShin, RShin, Parts };
  static const char* partName(int p);
  struct Result {
    double girth[Parts][2];      // the thinnest and the thickest ring of the part, 1 = as made
    double at[Parts][2];         // where along the part that ring is (0 .. 1; the trunk from the seat up)
    double scale = 0;            // the worst bone: how far its matrix is from a clean turn (0: rigid)
    double joint = 0;            // the farthest a bone has come away from its parent (m)
    double tear = 1;             // the longest any edge of the skin has been pulled (1 = as made)
    bool nan = false;
  };
  /// prim: which copy of the body (0 near, 1 beyond 18 m, 2 beyond 50 m)
  bool build(const RigModel& m, int prim);
  Result measure(const Pose& p) const;
  int vertices() const { return int(V_.size()); }

private:
  struct Vert { vec3 p; int j[4]; float w[4]; vec3 rest; };
  struct Ring { int part = 0; double at = 0; std::vector<int> v; double r = 0; };
  struct Edge { int a, b; float len; };
  static vec3 skin(const Vert& v, const std::vector<mat4>& J);
  std::vector<Vert> V_;
  std::vector<Ring> rings_;
  std::vector<Edge> edges_;
  std::vector<int> joints_, parent_;
  std::vector<mat4> restJ_;
  std::vector<vec3> restT_;
};

/// (debug, SKI_LEGACY_BODYLOG=1) every body the game poses, measured as it plays: what is out of shape or twitches is logged
struct BodyLog {
  static bool on();
  static void see(const void* who, const SkierRig& rig, const Pose& p);
  static void report();
};

/// `--verify-bodies`: 0 every body keeps its shape, 1 some do not (listed), 2 nothing to check
int verifyBodies(AssetManager& assets);

} // namespace sl
