// SNOWMOBILES (Phase 5, game/snowmobile.js condensed): fifteen parked round the resort each session (five round Legacy
// Village, the rest at the huts and the lifts' bottom stations, on clear snow, never two within 40 m); E beside one
// rides it (your skis on your back), E at a standstill gets off. SLED's arcade handling: throttle to 35 m/s (Shift: 40),
// brake / reverse, steering that tightens at low speed, traction-limited climbing (it slides back off faces it can't
// grip), side slopes and the groomed pistes' ice let it skid, the snow followed with a little bounce; it bumps off
// trees and colliders, and a hard hit (12.5 m/s straight in) throws you off (a wipeout: the two-strike rule). The
// rider sits on the seat with the handlebar pose (the seated rig, arms forward); the chase camera.
#pragma once
#include "game/play.h"
#include "game/vehicles.h"
#include <map>
#include <memory>
#include <vector>
#include "world/scenery.h"

namespace sl {

/// where another player's snowmobile is: ridden, or parked where they left it
struct SledSeen { int pid = 0; bool on = false, parked = false; dvec3 p{0}; double yaw = 0; int which = -1; };   // (which: the one of the fifteen)

/// how a snowmobile lies on the snow: along the slope, not level through it
struct SledPose {
  dvec3 up{0, 1, 0};
  double lift = 0;   // (m: over a dip it rests on its ends)
  static SledPose on(World& w, const dvec3& p, double yaw);
  glm::dmat4 frame(const dvec3& p, double yaw) const;
  static dvec3 seat() { return dvec3(0, 0.74, -0.32); }
};

class Snowmobiles {
public:
  explicit Snowmobiles(PlayCtx& c) : c_(c) {}
  void load(AssetManager& assets);
  void place();
  bool interact(std::string& prompt, bool pressed);   // E: get on
  bool active() const { return cur_ >= 0; }
  double speed() const { return cur_ >= 0 ? std::fabs(sleds_[size_t(cur_)].v) : 0; }
  struct In { float throttle = 0, brake = 0, steer = 0; bool boost = false, handbrake = false; };
  /// per frame while riding (sub-stepped); true when you were thrown off (a wipeout)
  bool update(double dt, const In& in);
  bool getOff();                                         // E at a standstill
  void abort() { if (cur_ >= 0) sleds_[size_t(cur_)].v = sleds_[size_t(cur_)].vs = 0; cur_ = -1; }   // (main.js mpRaceStart: sleds.abort)
  /// (debug, SKI_LEGACY_DEBUG=sledtest) the first sled put at a spot, facing yaw, with you on it
  void debugRide(const dvec3& at, double yaw) { if (sleds_.empty()) return; Sled& s = sleds_[0]; s.pos = at; s.yaw = yaw; s.v = s.vs = s.vy = 0; s.air = false; cur_ = 0; camReady_ = false; }
  void seat(dvec3& pos, dvec3& fwd) const;
  void camera(Camera& cam, double dt);
  void addDraw(VehicleDraw& vd, const dvec3& cam) const;
  void fillColliders(std::vector<Collider>& out) const;
  size_t count() const { return sleds_.size(); }
  /// (Dec 29 2026) online: whoever rides one takes it along, and it stays where they leave it (it stood at its old place as
  /// well, so everyone else saw two); per frame, empty off line
  void others(const std::vector<SledSeen>& seen);
  /// their parked one is one of these: not drawn again
  bool isTheirs(int pid, const dvec3& p) const { auto it = theirs_.find(pid); return it != theirs_.end() && glm::length(it->second - p) < 0.6; }
  dvec3 pos(size_t i) const { return sleds_[i].pos; }
  /// (Phase 6) the snowmobile model and its fit, for the other players' sleds
  const Model* model() const { return model_.get(); }
  const mat4& fit() const { return fit_; }
  /// the sled you ride: its pose (presence: x / y / z / yaw are the snowmobile's, flag F.sled)
  bool current(dvec3& p, double& yaw) const { if (cur_ < 0) return false; p = sleds_[size_t(cur_)].pos; yaw = sleds_[size_t(cur_)].yaw; return true; }
  /// where you leave it goes out as its yaw plus a full turn for each number: older games just see the yaw
  double yawOut(double yaw) const { return cur_ < 0 ? yaw : std::remainder(yaw, 2 * PI) + 2 * PI * (cur_ + 1); }
  dvec3 up() const { return cur_ < 0 ? dvec3(0, 1, 0) : sleds_[size_t(cur_)].lie.up; }
  bool mineTaken = false;   // (somebody else rode off on the one you had left: no longer yours to report)
private:
  struct Sled { dvec3 pos{0}; double yaw = 0, v = 0, vs = 0, vy = 0, bounce = 0; bool air = false; int by = 0; bool ridden = false, mine = false; SledPose lie; };   // (by: the other player who took it; ridden: they are on it now)
  std::map<int, dvec3> theirs_;
  std::map<int, bool> wasOn_;
  PlayCtx& c_;
  std::shared_ptr<Model> model_;
  mat4 fit_{1};
  std::vector<Sled> sleds_;
public:
  std::vector<TreeBump> treeHits;   // (trees ridden into: game/treefx breaks them; drained each frame)
private:
  int cur_ = -1;
  dvec3 camPos_{0};
  bool camReady_ = false;
};

} // namespace sl
