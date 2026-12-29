// Flying the helicopter through your own eyes: its cockpit round you (public/models/heli/*.glb, modelled after
// photographs of an H125), the stick, the lever and the pedals moving with your keys, your hands and feet on them, and
// gauges that show the flight as it is (game/cockpit). R goes in and out, the mouse looks round.
#pragma once
#include "engine/renderer.h"
#include "game/cockpit.h"
#include "game/heli_flight.h"
#include "player/skier_rig.h"
#include <memory>

namespace sl {
class AssetManager;

class HeliCockpit {
public:
  HeliCockpit(VehicleModels& m, const World& w, const Transport& t) : gauges_(m, w, t) {}
  bool load(AssetManager& assets);   // (once, the first time you sit in it)
  bool ok() const { return ok_; }
  void boarded() { start_ = 0; yaw_ = 0; pitch_ = LOOK; idle_ = 9; gauges_.use("heli_h125", nullptr); }
  void look(double dx, double dy);   // (rad)
  void aim(double yaw, double pitch) { yaw_ = yaw; pitch_ = pitch; idle_ = 0; }   // (debug)
  void update(double dt, const HeliFlight& f, const HeliCtl& ctl, double rpm, double hour, bool flying);
  void camera(const HeliFlight& f, dvec3& eye, dvec3& dir, vec3& up) const;
  void pilot(const HeliFlight& f, PlayerSkier::PilotSeat& p) const;
  void draw(Renderer& r, const HeliFlight& f);
  /// the pilot's place, from the model's origin (the hips), and the model's frame
  static glm::dmat4 frameAt(const HeliFlight& f);
  static dvec3 pilotHip();

private:
  static constexpr double LOOK = -0.17;
  glm::dmat4 frame(const HeliFlight& f) const;
  glm::dmat4 stick() const;
  glm::dmat4 lever() const;
  glm::dmat4 pedal(int i) const;
  Cockpit gauges_;
  std::shared_ptr<Model> shell_, panel_, seat_, stick_, lever_, pedal_[2];
  std::shared_ptr<CabinShape> shape_;
  bool tried_ = false, ok_ = false;
  double t_ = 0, start_ = 0, fwd_ = 0, side_ = 0, lift_ = 0, turn_ = 0, rpm_ = 0, fuel_ = 0.86;
  double yaw_ = 0, pitch_ = LOOK, idle_ = 9;
  dvec3 sway_{0}, vel_{0};
};

} // namespace sl
