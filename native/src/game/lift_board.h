// Getting on and off a lift as in real life. You take the last place in the queue and move up as the people in front go
// (game/lift_crowd.h). At a chairlift: through the ticket gate to the red WAIT board, onto the loading mat behind the
// chair in front; the next one comes round the wheel from behind, you look back for it, your knees bend and it takes you.
// At a gondola the skis come off first (the bindings pressed open with a pole), then up the ramp and through the gate onto
// the platform; a cabin comes creeping round the wheel with its doors open and you step in while it moves. At the top it
// is the same the other way round. Short scenes show the moments of getting on and off; while you ride, cameras beside
// the line watch you until you look round yourself.
#pragma once
#include "game/lift_crowd.h"
#include "core/math.h"
#include "engine/renderer.h"
#include "game/cabin_step.h"
#include "world/lifts.h"
#include <functional>
#include <vector>

namespace sl {
class Player;
class World;

class LiftBoarding {
public:
  LiftBoarding(Player& p, World& w, Lifts& l, LiftCrowd& c) : player_(p), world_(w), lifts_(l), crowd_(c) {}
  /// at the end of that lift's queue? (only there you can join it; from the side or from far away nobody gets in)
  bool atQueue(const LiftLine& line, bool up, const dvec3& p) const;
  /// the way in from p (level): up the ramp to a gondola's gates, along the nets to a chairlift's mat
  dvec2 inward(const LiftLine& line, bool up, const dvec3& p) const;
  static int laneAt(const dvec2& q);   // (a chairlift's lane at a place in the station's frame; -1 before the nets part)
  /// to the line's next car (up from the bottom, or a chairlift down from its top). onSeat(car): the ride starts there
  void start(LiftLine& line, bool up, std::function<void(int car)> onSeat);
  /// multiplayer: the shared car `car` was given to you; the game seats you itself (then stop())
  /// (multiplayer) for the car and the seat the server gave you; `rank`: how many of you go through a cabin's doors first
  void startShared(LiftLine& line, bool up, int car, int seat, int rank, std::function<void(int)> onSeat);
  /// (multiplayer) how long you take from here until you can get on, s
  double needs(const LiftLine& line, bool up) const;
  int seatNo() const { return (shared_ || (line_ && line_->gondola)) && seat_ >= 0 ? seat_ : line_ && line_->gondola ? line_->preferredSeat() : 1; }
  /// off the chair at the unloading line: a glide to e, then the skis are yours again
  void unload(const LiftExit& e, double lineYaw, LiftLine* line = nullptr, bool up = true, int car = -1);
  /// out of the cabin at the top: onto the platform while it creeps on, out of the hall and back into the skis
  void stepOut(LiftLine& line, bool up, int car, int seat = 1);
  void stop();
  void seated();
  bool active() const { return phase_ != Phase::None; }
  bool boarding() const { return phase_ == Phase::Gear || phase_ == Phase::Queue || phase_ == Phase::Wait || phase_ == Phase::Load; }
  bool queueing() const { return phase_ == Phase::Queue; }
  int ahead() const;                                           // how many stand before you in your lane
  bool leaving() const { return phase_ == Phase::Off || phase_ == Phase::GearOn; }
  bool onFoot() const { return onPlat_ && leaving(); }          // (out of the cabin: the stick takes over at any time)
  void takeOver();                                             // you walk on yourself
  /// the short scenes of getting on and off: a camera beside the machine (true: it placed the camera)
  bool scene(Camera& cam, double dt);
  bool inScene() const { return sceneOn_; }
  const StepPose& stepping() const { return stepper_.pose; }   // (the feet, stepping into a cabin or out of it)
  double glance() const { return glance_; }                    // 0 .. 1: the look back over the left shoulder for the chair
  double squat() const { return squat_; }                      // 0 .. 1: the knees as the seat comes
  bool shared() const { return shared_; }
  bool waiting() const { return phase_ == Phase::Wait; }
  LiftLine* line() const { return line_; }
  bool up() const { return up_; }
  double eta() const { return eta_; }
  int car() const { return boarding() ? car_ : -1; }
  /// your skis in a tube on the cabin's door as you step in or out: how far (0 .. 1), and which cabin
  double racking(const LiftLine*& line, int& car, int& seat, int& hand) const;
  void step(double dt);                                       // one simulation tick in place of the player's own
  dvec3 seat(const dvec3& seat, double dt);                    // the seat you are drawn at: sitting down takes a moment
  bool camera(Camera& cam, double dt, bool looking);           // (true: it placed the camera)
  void rideStarted() { rideT_ = 0; camOn_ = false; lookT_ = 99; }

private:
  enum class Phase { None, Gear, Queue, Wait, Load, Off, GearOn };
  void path(LiftLine& line, bool up);
  void frame(const LiftLine& line, bool up);
  dvec2 mine() const;
  dvec2 into(const dvec3& p) const;
  dvec3 local(double x, double z) const;
  bool go(const dvec3& to, double speed, double dt);           // (true: there)
  Player& player_;
  World& world_;
  Lifts& lifts_;
  LiftCrowd& crowd_;
  LiftLine* line_ = nullptr;
  bool up_ = true, shared_ = false, camOn_ = false, onPlat_ = false, sceneOn_ = false, skisAfter_ = false;
  Phase phase_ = Phase::None;
  std::vector<dvec3> way_;                                     // (z: the speed to it)
  size_t at_ = 0;
  int car_ = -1, seat_ = -1, rank_ = 0;
  LiftCrowd::LoadArc arc_;                                    // (a chair: your curve onto the mat)
  bool arcOn_ = false; double arcS_ = 0, turnV_ = 0;          // how far along it; how fast you are turning, rad/s
  double turned(double want, double most, double dt);         // your heading a tick on: eased into the turn and out of it
  double ox_ = 0, oy_ = 0, oz_ = 0, yaw_ = 0, floor_ = -1e30, speed_ = 0, eta_ = 0, t_ = 0, rideT_ = 0, lookT_ = 99, offYaw_ = 0, glance_ = 0, squat_ = 0, sceneT_ = 99, after_ = 99;
  dvec3 load_{0}, wait_{0}, camP_{0}, camL_{0};
  CabinStep stepper_;
  void stand0(double heading, double dt);
  dvec3 stood() const;                                        // (where you stand, on the floor there)
  bool gearDue_ = false;                                      // (the skis still to come off, once you stand)
  void toCabin(double dt);                                    // (from the queue to the next cabin's doors)
  double left_ = 99;                                          // (s until you start to step in)
  void carrySkis(double dt);                                   // (off your back by hand, into the tube, out of it: rack_)
  double rack_ = 0; int rackCar_ = -1, rackSeat_ = 1, rackHand_ = 1;
  dvec3 sceneAt_{0};
  LiftLine* sceneLine_ = nullptr;                              // (the machine the scene is at)
  int shot_ = -1, sceneCar_ = -1;
  bool sceneTop_ = false;
  std::function<void(int)> onSeat_;
};

} // namespace sl
