// A police officer of flesh and blood round player/officer_pose: he sits at the wheel, gets out, shuts the door, walks
// (round the cars and the houses, never through them), stands, runs, and gets back in. police.cpp tells him what to do
// next; how he gets there is his own business. He only ever moves the way he faces, picks up speed and loses it like a
// man of 80 kg, and turns before he sets off.
#pragma once
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "player/officer_pose.h"
#include "world/scenery.h"
#include <memory>
#include <vector>

namespace sl {
class World;
struct PeopleKind;

/// what he carries: the ticket pad and its pen, the slip he tears off, the handcuffs
struct OfficerProps {
  std::shared_ptr<Model> pad, pen, slip, cuffs;
  void build(gfx::Device& dev);
};

class Officer {
public:
  enum class At : uint8_t { Car, Out, Shut, Foot, ToDoor, Open, StepIn, In };
  void init(World& world, const Scenery& scenery, const PeopleKind& kind);
  bool ready() const { return body_ && body_->ready(); }

  // ---- his car
  void car(const glm::dmat4& M, double yaw, double steer) { car_ = M; carYaw_ = yaw; steer_ = steer; }
  /// straight back at the wheel (nobody was looking)
  void sit();
  /// out he gets; in a hurry he leaves the door open
  void getOut(bool hurry);
  /// back to the car and in, from wherever he is
  void getIn(bool hurry);
  At at() const { return at_; }
  bool inCar() const { return at_ == At::Car; }
  bool onFoot() const { return at_ == At::Foot; }
  bool away() const { return at_ != At::Car; }      // (his car stays where it is)
  double door() const { return door_; }             // how far his door is open, 0 .. 1

  // ---- on his feet
  void go(const dvec3& to, double speed, double stop) {
    goal_ = to; vmax_ = speed; stop_ = stop; walk_ = true;
    arrived_ = std::hypot(to.x - pos.x, to.z - pos.z) < stop + (arrived_ ? 0.22 : 0.0);
  }
  void stay() { walk_ = false; }
  bool there() const { return !walk_ || arrived_; }
  void face(const dvec3& p) { hasFace_ = true; face_ = p; }
  void noFace() { hasFace_ = false; }
  void look(const dvec3& p) { hasLook_ = true; look_ = p; }
  void noLook() { hasLook_ = false; }
  void hands(OfficerHands h) { hands_ = h; hasHandAt_ = false; }
  void hands(OfficerHands h, const dvec3& where) { hands_ = h; hasHandAt_ = true; handAt_ = where; if (h == OfficerHands::Cuff) cuffAt_ = where; }
  void bend(double b) { bend_ = b; }
  /// he talks for so long
  void speak(double s) { speakT_ = s; }
  bool speaking() const { return speakT_ > 0; }

  /// the car you drive (no collider of the world's while you sit in it): he walks round it
  void yours(const Collider* c) { hasYours_ = c != nullptr; if (c) yours_ = *c; }

  void update(double dt, const dvec3& cam);
  void draw(Renderer& r, const OfficerProps& props, const dvec3& cam) const;

  dvec3 pos{0};
  double yaw = 0, v = 0;
  bool slip = false, cuffs = false;     // the torn off slip / the handcuffs in his right hand
  dvec3 eyes() const { return body_ && posed_ ? dvec3(body_->headPos()) : pos + dvec3(0, 1.65, 0); }

private:
  void step(double h);
  void walk(double h, const dvec3& goal, double vmax, double stop, bool hurry);
  void turnTo(double h, double yaw, double rate);
  void pushOut();
  dvec3 way(const dvec3& goal, double& left);       // the next corner on the way there, and how far it is in all
  dvec3 spot(const three::V3& local) const { return dvec3(car_ * glm::dvec4(local, 1)); }

  World* world_ = nullptr;
  const Scenery* scenery_ = nullptr;
  const PeopleKind* kind_ = nullptr;
  std::unique_ptr<OfficerPose> body_;
  bool posed_ = false;
  double poseAcc_ = 0;

  At at_ = At::Car;
  double t_ = 0, door_ = 0;
  bool hurry_ = false;
  glm::dmat4 car_{1};
  double carYaw_ = 0, steer_ = 0;

  Collider yours_;
  bool hasYours_ = false;
  bool walk_ = false, arrived_ = false, turning_ = false;
  dvec3 goal_{0};
  double vmax_ = 1.5, stop_ = 0.4, yawV_ = 0, planT_ = 0, planLeft_ = 0, stuck_ = 0, dodge_ = 0, dodgeS_ = 1;
  dvec3 planGoal_{0}, corner_{0};
  bool hasFace_ = false, hasLook_ = false, hasHandAt_ = false;
  dvec3 face_{0}, look_{0}, handAt_{0}, cuffAt_{0};
  OfficerHands hands_ = OfficerHands::Free;
  double bend_ = 0, speakT_ = 0;
};

} // namespace sl
