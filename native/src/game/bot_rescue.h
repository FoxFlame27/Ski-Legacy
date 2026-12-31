// (Dec 31 2026, the user: "if you crash into someone above 100 km/h the other person should be taken by the helicopter,
// only in singleplayer so just for bots") Mountain rescue for a skier you ran into at speed: they stay down in the snow,
// a rescue helicopter comes in over the trees, hovers beside them, a rescuer in red comes down on the winch, helps them
// up and into the harness, and the two of them go up into the cabin and away. Nothing to do or to read: it happens by
// itself while you ski on. One helicopter; whoever else lies there waits their turn.
#pragma once
#include "game/heli_flight.h"
#include <functional>
#include <vector>

namespace sl {
class Heli;
class People;
class Renderer;

class BotRescue {
public:
  explicit BotRescue(Heli& h) : h_(h) {}
  /// the people it is for (game/people.h Npcs): where somebody lies (false: gone), helped up, on their feet by now, hung in
  /// the harness at a seat point, taken along (gone)
  struct Hooks {
    std::function<bool(int id, dvec3& at, bool& down)> lies;
    std::function<void(int id)> helpUp;
    std::function<bool(int id)> stands;
    std::function<void(int id, const dvec3& seat, double yaw)> hang;
    std::function<void(int id)> taken;
  } who;
  void call(int id);
  bool active() const { return phase_ != Phase::None; }
  void update(double dt, const dvec3& player);
  void draw(Renderer& r, const dvec3& cam) const;
  void addPeople(People& people, const dvec3& cam) const;
  /// the rotor heard from outside
  bool rotorAt(dvec3& out) const;
  /// (away, back in the menu, online: nobody else's helicopter)
  void clear();
  const char* stage() const;

private:
  enum class Phase : uint8_t { None, Inbound, Hover, Down, Help, Up, Away };
  void go(Phase p) { phase_ = p; pt_ = 0; }
  void start(const dvec3& at);
  void spot(const dvec3& at);
  void wash(double dt);
  dvec3 door() const;
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return (seed_ >> 8) / 16777216.0; }
  Heli& h_;
  HeliFlight f_;
  std::vector<int> waiting_;
  int id_ = -1;
  Phase phase_ = Phase::None;
  int tries_ = 0;
  double near_ = 0;
  double pt_ = 0, t_ = 0, rope_ = 0, clock_ = 0, hoverY_ = 0, away_ = 0, awayYaw_ = 0, faces_ = 0;
  dvec3 at_{0}, foot_{0}, hover_{0}, from_{0}, side_{1, 0, 0};   // where they lie; where the rescuer stands; the hover; ...
  dvec3 crew_{0}, seat_{0};
  double crewYaw_ = 0;
  bool crewOut_ = false, crewSits_ = true, hung_ = false, inside_ = false;
  struct Puff { dvec3 p{0}, v{0}; double age = 1e9, life = 1, s0 = 1, s1 = 2; };
  std::vector<Puff> puffs_;
  size_t next_ = 0;
  double acc_ = 0;
  unsigned seed_ = 0x51f15e5u;
};

} // namespace sl
