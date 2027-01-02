// A hand closed round a button lift's stick (Jan 2 2027, the user: "the womans grip on the button luft looks very weird"):
// the characters' own hands are one rough mitten each, which no bending of its few joints ever closes round a thin stick.
// While somebody holds one, the driver's sculpted glove (player/cabin_driver.h, closed on a 27 mm stick) is drawn in the
// place of the left hand, in that character's own glove colour; the wrist goes where that glove has it.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <memory>

namespace sl {
class CabinDriver;
class Renderer;
class SkierRig;
struct RigModel;

/// the glove on a stick: its frame (x the back of the hand, y up the stick, z the way the knuckles look) and the wrist's place.
/// sh: the shoulder, at: the middle of the fist, ua / fa: the arm's two halves, pole: where the elbow goes
struct StickGrip { glm::dmat3 q{1}; dvec3 wrist{0}; };
StickGrip stickGrip(const dvec3& sh, const dvec3& at, const dvec3& up, const dvec3& ahead, double ua, double fa, const dvec3& pole);
/// the middle of the fist, seen from a wrist that holds like that
dvec3 stickFromWrist(const dvec3& wrist, const glm::dmat3& q);

class StickGlove {
public:
  static StickGlove& shared();
  /// the closed, the half open and the open left glove of the driver (loaded by then)
  void take(const CabinDriver& from);
  bool ok() const { return bool(glove_[0]); }
  /// that character's glove colour, looked up once while the game loads (it opens their picture)
  void prepare(const RigModel& m) const;
  /// `body` in `pose` with the left hand folded away into its wrist and the glove there instead; false: nothing drawn (they
  /// hold no stick, or there is no glove for them)
  bool submit(Renderer& r, const SkierRig& rig, const RigModel& m, const Model& body, const dvec3& o, const mat4& B, const Pose& pose, bool shadow, bool visible = true) const;

private:
  std::shared_ptr<Model> glove_[3];
};

} // namespace sl
