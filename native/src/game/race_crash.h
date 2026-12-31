// A racer's crash: thrown over by a caught edge, by another racer or by you. Near the camera the body is the same ragdoll
// the player falls with (it slides, tumbles, a ski may come off); further off it slides out on its side. Then it lies a
// moment, gets up, fetches a lost ski on foot and races on.
#pragma once
#include "player/body_solids.h"
#include "player/ragdoll.h"
#include "player/skier_rig.h"
#include <functional>
#include <memory>

namespace sl::racebots {

struct CrashPlace {
  World* world = nullptr;
  Scenery* scenery = nullptr;
  const SolidMap* solids = nullptr;
  std::function<bool(int side, double s)> fenced;   // (a net at the course's side there: 0 left, 1 right)
};

class Crash {
public:
  enum class Stage { Tumble, Lie, GetUp, Fetch, Done };
  /// `rig`: posed and near enough to be seen falling as a body (null: the plain slide). `patience`: 0 up at once .. 1
  Crash(const CrashPlace& at, SkierRig* rig, const dvec3& pos, const dvec3& vel, double heading, double side, double patience, unsigned seed);
  ~Crash();
  Crash(const Crash&) = delete;
  Crash& operator=(const Crash&) = delete;
  void update(double dt);
  bool done() const { return stage == Stage::Done; }
  /// the course's nets: pushes a ball of radius r back onto the run, the way it pushed in n; false: free
  std::function<bool(three::V3& p, double r, three::V3& n)> net;
  /// lying across the run or sliding down it: others look out for it
  bool lying() const { return stage == Stage::Tumble || stage == Stage::Lie; }
  /// the pose of this moment; the rig carries its skis while it fetches one
  void pose(RigState& st, SkierRig& rig) const;

  Stage stage = Stage::Tumble;
  dvec3 pos, vel;
  bool met = false;   // (you have run into them already)
  double heading, v, side, t = 0;
private:
  void slide(double dt);
  void body(double dt);
  void next(Stage s) { stage = s; t = 0; }
  double floorAt(double x, double z) const { return at_.world->groundHeight(x, z, pos.y + 1.0); }
  CrashPlace at_;
  double patience_, spin_, acc_ = 0;
  struct Doll { Ragdoll d; BodySolids b; };
  std::unique_ptr<Doll> doll_;
  static int bodies_;   // (ragdolls at once: not a whole field of them)
};

} // namespace sl::racebots
