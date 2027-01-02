// You at the wheel, seen through your own eyes: the arms of your jacket, gloves that hold the rim, your lap and legs in
// the seat. A body of its own for this one view (public/models/drive_*.glb, sculpted by tools/gear/driver_body.py): the
// skier's body, bent into a car seat, filled the picture with its chest, tore at the hip and held its hands in the air.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include "player/car_seat.h"
#include "player/wheel_hands.h"
#include <memory>
#include <string>
#include <vector>

namespace sl {
class AssetManager;
class Renderer;
namespace gfx { class Device; }

class CabinDriver {
public:
  bool load(gfx::Device& dev, AssetManager& assets);
  bool loaded() const { return tried_; }
  bool ok() const { return glove_[0] && glove_[1] && body_; }
  /// the left glove on a thin stick: closed (0), half open (1), open (2): player/stick_glove.h
  std::shared_ptr<Model> stickGlove(int k) const { return k == 0 ? thin_[0] : open_[0][k - 1]; }
  /// linear colours: the jacket, the trousers, the gloves (no darker and no lighter than that)
  void setColours(const vec3& jacket, const vec3& trousers, const vec3& glove, float least = 0.145f, float most = 0.19f);
  /// g: the car's frame, turn: the steering wheel's angle about its column (as drawn: clockwise from the seat, whole turns too)
  void pose(double dt, const glm::dmat4& g, const CarTemplate& t, double turn, double lat);
  /// at the controls of a helicopter: g its frame, the hips, the two grips (left first: the middle of the fist, the rod's
  /// way through it with the thumb's end up, the way the knuckles look), the balls of the feet
  struct Grip { dvec3 at{0}, along{0, 1, 0}, ahead{0, 0, 1}; };
  void posePilot(double dt, const glm::dmat4& g, const std::shared_ptr<CabinShape>& cabin, const dvec3& hip, const Grip (&grip)[2], const dvec3 (&ball)[2]);
  void submit(Renderer& r, bool inside) const;
  /// out of doors, only the two arms of it (`from` has loaded them): on your own body, where it is seen from half a metre
  /// (on a button lift: Jan 1 2027, the user: "your sleeve looks a bit blocky"). o: where they are drawn from, the joints
  /// and the grips from there; up: the way from the hips to the neck
  bool takeArms(const CabinDriver& from);
  struct Arm { dvec3 shoulder{0}, pole{0, -1, 0}; Grip grip; };
  void poseArms(double dt, const dvec3& o, const dvec3& up, const Arm (&a)[2]);
  void hide() { shown_ = set_ = false; }
  bool shown() const { return shown_; }

private:
  void hand(int i, const dvec3& sh, const dvec3& grip, const glm::dmat3& B, const dvec3& pole, double dt, std::vector<glm::dmat4>& J, double quick = 12, double wrist = 0.7);
  void leg(int i, const dvec3& H, const dvec3& ankle, const dvec3& pole, std::vector<glm::dmat4>& J) const;
  void dress(const CabinShape& c);
  void finish(const std::vector<glm::dmat4>& J, const glm::dmat4& g);
  bool tried_ = false, set_ = false, shown_ = false;
  std::shared_ptr<Model> open_[2][2];   // (the gloves half open and open: on their way from one place of the rim to the next)
  int opened_[2] = {0, 0};
  WheelHands hands_;
  std::shared_ptr<Model> glove_[2], body_, sleeves_, thin_[2];   // (sleeves_: the jacket's two arms alone, for takeArms; thin_: the gloves closed on a thin stick)
  bool outdoors_ = false;
  std::shared_ptr<CabinShape> shape_;   // (the cabin round it, with the place of its hips)
  std::string car_;
  glm::dmat4 g_{1}, gloveM_[2] = {glm::dmat4(1), glm::dmat4(1)};
  double alpha_[2] = {0, 0};
  Pose pose_;
};

} // namespace sl
