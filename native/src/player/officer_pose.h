// The police officer's body. The legs' walk, jog and run are the skier rig's own measured gait (skier_rig.cpp
// poseFootClassic: heel strike, roll, push-off, the arms against the legs); on top of it this layer does what a
// policeman does with the rest of himself:
//   feet      standing, each foot stays where it was put down; turning or shifting place he lifts one and sets it down
//             again, then the other: nothing slides
//   gaze      the eyes go to what he looks at: the head most, the neck, the chest a little, on a spring
//   hands     on the belt, a raised palm (stop), waving you aside, talking, a pad and a pen, handing over the slip,
//             two fingers to the cap, the radio on the shoulder, a hand on a shoulder, handcuffs: each arm's wrist
//             travels on a spring from wherever it is, so one thing runs into the next
//   the car   sat at the wheel; swinging the legs out over the sill, ducking under the roof and standing up; and back
//             in, right leg first (all in the car's own frame, so it is right on a slope too)
#pragma once
#include "engine/model.h"
#include "player/skier_rig.h"
#include <functional>
#include <memory>
#include <vector>

namespace sl {

enum class OfficerHands : uint8_t { Free, Belt, Stop, Aside, Talk, Write, Give, Salute, Radio, Reach, Cuff, Hold, Door };

/// what he is to do this frame
struct OfficerDo {
  three::V3 pos{0};                          // his feet
  double heading = 0, speed = 0;             // the way he faces; m/s over the ground along it
  OfficerHands hands = OfficerHands::Free;
  bool hasAt = false;   three::V3 at{0};     // what the hands go to (Give, Reach, Cuff, Hold, Door), world
  bool hasLook = false; three::V3 look{0};   // what he looks at, world
  double bend = 0;                           // 0 .. 1: stooped to a car's window
  double speak = 0;                          // 0 .. 1: talking
  enum CarMode : uint8_t { None, Sit, Out, In } carMode = None;
  double carT = 0;                           // s since he began to get out / in
  double steer = 0;                          // the front wheels' angle (his hands on the wheel)
  glm::dmat4 car{1};                         // the car: nose +z, +x the driver's side, the wheels on y 0
};

class OfficerPose {
public:
  using Ground = SkierRig::Ground;
  OfficerPose() = default;
  OfficerPose(const OfficerPose&) = delete;
  OfficerPose& operator=(const OfficerPose&) = delete;

  void init(const std::shared_ptr<RigModel>& model, Ground ground);
  bool ready() const { return bool(M_); }
  /// he was somewhere else: no blend, no steps from there
  void snap() { fresh_ = true; }
  void update(double dt, const OfficerDo& d);

  // ---- drawing
  const Pose& pose() const { return pose_; }
  dvec3 rootPos() const { return outP_; }
  const three::Q& rootQuat() const { return outQ_; }
  /// a hand as a place to hold things (world): the origin in the palm, y along the fingers, z out of the palm
  glm::dmat4 hand(int i) const;
  /// the ticket pad lying in his left hand (world): x across the page, y up it, z out of the paper
  glm::dmat4 pad() const;
  double writing() const { return writeW_; }          // 0 .. 1: the pad is out
  three::V3 headPos() const;

  // ---- getting in and out (seconds; the car's frame)
  static constexpr double OUT_S = 2.25, IN_S = 2.35, DOOR_OPEN = 1.0;   // (DOOR_OPEN: rad)
  static three::V3 outAt() { return three::V3(1.13, 0, 0.24); }   // he stands here, facing away from the car
  static three::V3 inAt() { return three::V3(1.12, 0, 0.04); }    // from here he gets in, facing the way the car does
  static three::V3 besideDoor() { return three::V3(1.52, 0, -0.44); }   // clear of the door's swing
  /// how far the door is open, 0 .. 1
  static double doorOut(double t) { return three::smoothT(t, 0.12, 0.62); }
  static double doorIn(double t) { return 1 - three::smoothT(t, 1.62, 2.12); }

private:
  using V3 = three::V3; using Q = three::Q; using M4 = three::M4; using B = RigModel::B;
  // ---- his skeleton (the rig's locals, worked on)
  const M4& W(int i) const;
  V3 wpos(int i) const { return V3(W(i)[3]); }
  Q wquat(int i) const { return three::decomposeQ(W(i)); }
  void touch(int i) { for (int k : M_->below[size_t(i)]) dirty_[size_t(k)] = 1; }
  void setR(int i, const Q& q) { r_[size_t(i)] = q; touch(i); }
  void setWorldQuat(int i, const Q& q);
  void rotateWorld(int i, const V3& axis, double angle);
  void setWorldPos(int i, const V3& p);
  void aimBone(int i, const V3& from, const V3& to, const V3& pivot);
  void twoBone(int a, int b, int c, const V3& target, const V3& pole);
  void aimHand(int i, const V3& dir, const V3& palm);
  double ground(double x, double z, double y) const { return inCar_ ? 0.0 : ground_(x, z, y); }

  struct CarKey { V3 root{0}; double heading = 0; V3 hips{0}; double hipsXZ = 0, hipsY = 0, lean = 0, side = 0, seated = 0; V3 foot[2]; double footYaw[2] = {0, 0}, footPitch[2] = {0, 0}; };
  CarKey carKey(const OfficerDo& d) const;
  void rebase(const M4& now);
  void feet(double dt, const OfficerDo& d, double head);
  void gaze(double dt, const OfficerDo& d, double head);
  void arms(double dt, const OfficerDo& d, double head);

  struct Aim { bool on = false; V3 wrist{0}, dir{0}, palm{0}, pole{0}, fine{0}; double k = 90; };
  void aimsFor(const OfficerDo& d, double dt, const V3& fwd, const V3& right, Aim out[2]);
  Aim belt(int i, const V3& fwd, const V3& right) const;

  std::shared_ptr<RigModel> M_;
  SkierRig rig_;
  Ground ground_;
  std::vector<V3> t_, s_;
  std::vector<Q> r_;
  mutable std::vector<M4> W_;
  mutable std::vector<uint8_t> dirty_;
  M4 rootM_{1};
  V3 rootP_{0};
  Q rootQ_{1, 0, 0, 0}, headRest_{1, 0, 0, 0};
  bool inCar_ = false, fresh_ = true;
  M4 frame_{1};
  double t_s_ = 0;

  struct Foot {
    V3 p{0}, from{0}, off{0};       // where it stands; where the step began; (walking) how far off the gait it still is
    double yaw = 0, fromYaw = 0, offYaw = 0, t = 0, T = 0.3, lift = 0;
    bool plant = false, step = false;
    V3 out{0}; double outYaw = 0;
  } foot_[2];
  double drop_ = 0, sway_ = 0, bend_ = 0;

  double lookW_ = 0, gy_ = 0, gp_ = 0, gyV_ = 0, gpV_ = 0;
  struct Arm { double w = 0; V3 p{0}, v{0}, dir{0, -1, 0}, palm{0, 0, 1}, pole{0, 0, -1}; bool live = false; } arm_[2];
  double writeW_ = 0, writeT_ = 0, talkT_ = 0, actT_ = 0, glance_ = 0;
  int talkK_ = 0;
  OfficerHands was_ = OfficerHands::Free;
  V3 padC_{0}, padN_{0, 1, 0}, padX_{1, 0, 0};

  // what is drawn: the world's, with what is left of a jump between two frames run out over a moment
  V3 outP_{0}, resP_{0};
  Q outQ_{1, 0, 0, 0}, resQ_{1, 0, 0, 0};
  Pose pose_;
  unsigned seed_ = 7193;
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return double(seed_ >> 8) / double(1u << 24); }
};

} // namespace sl
