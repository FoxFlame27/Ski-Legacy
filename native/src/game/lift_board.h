// Getting on and off a lift as in real life: at a chairlift you ski through the queue and the ticket gate to the red
// WAIT board, slide onto the loading mat behind the chair in front, and the next chair comes round the wheel from behind
// and takes you; at the top the bar goes up and you ski off down the ramp. At a gondola you wait on the platform with the
// doors open in front of you and step in. While you ride, cameras beside the line watch you until you look round yourself.
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include "world/lifts.h"
#include <functional>
#include <vector>

namespace sl {
class Player;
class World;

class LiftBoarding {
public:
  LiftBoarding(Player& p, World& w, Lifts& l) : player_(p), world_(w), lifts_(l) {}
  /// to the line's next car (up from the bottom, or a chairlift down from its top). onSeat(car): the ride starts there
  void start(LiftLine& line, bool up, std::function<void(int car)> onSeat);
  /// multiplayer: the shared car `car` was given to you; the game seats you itself (then stop())
  void startShared(LiftLine& line, bool up, int car);
  /// off the chair at the unloading line: a glide to e, then the skis are yours again
  void unload(const LiftExit& e, double lineYaw);
  void stop() { phase_ = Phase::None; }
  void seated() { phase_ = Phase::None; sitT_ = 0; from_ = lastPos_; blendSeat_ = true; }
  bool active() const { return phase_ != Phase::None; }
  bool boarding() const { return phase_ == Phase::Ski || phase_ == Phase::Wait || phase_ == Phase::Load; }
  bool shared() const { return shared_; }
  bool waiting() const { return phase_ == Phase::Wait; }
  LiftLine* line() const { return line_; }
  bool up() const { return up_; }
  double eta() const { return eta_; }
  int car() const { return boarding() ? car_ : -1; }
  void step(double dt);                                       // one simulation tick in place of the player's own
  dvec3 seat(const dvec3& seat, double dt);                    // the seat you are drawn at: sitting down takes a moment
  bool camera(Camera& cam, double dt, bool looking);           // (true: it placed the camera)
  void rideStarted() { rideT_ = 0; camOn_ = false; lookT_ = 99; }

private:
  enum class Phase { None, Ski, Wait, Load, Off };
  void path(LiftLine& line, bool up);
  dvec3 local(double x, double z) const;
  bool go(const dvec3& to, double speed, double dt);           // (true: there)
  Player& player_;
  World& world_;
  Lifts& lifts_;
  LiftLine* line_ = nullptr;
  bool up_ = true, shared_ = false, blendSeat_ = false, camOn_ = false;
  Phase phase_ = Phase::None;
  std::vector<dvec3> way_;                                     // (z: the speed to it)
  size_t at_ = 0;
  int car_ = -1;
  double ox_ = 0, oy_ = 0, oz_ = 0, yaw_ = 0, floor_ = -1e30, speed_ = 0, eta_ = 0, t_ = 0, sitT_ = 1, rideT_ = 0, lookT_ = 99, offYaw_ = 0;
  dvec3 load_{0}, wait_{0}, from_{0}, lastPos_{0}, camP_{0}, camL_{0};
  int shot_ = -1;
  std::function<void(int)> onSeat_;
};

} // namespace sl
