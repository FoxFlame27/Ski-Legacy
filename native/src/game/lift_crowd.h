// The people at the lifts: a queue that moves up as the chairs and cabins take them, two or three to a chair (or nobody),
// up to five in a cabin, the riders all the way up the line, everyone skiing off the ramp (or walking out of the hall)
// at the top, and the operator by the mat. You stand in the same queue: at its end first, a place further each time the
// one in front goes, and now and then somebody takes the seat beside you.
#pragma once
#include "game/cabin_step.h"
#include "core/math.h"
#include "world/world.h"
#include <map>
#include <vector>

namespace sl {
class Lifts;
class People;
struct LiftLine;

class LiftCrowd {
public:
  /// dt s on; quiet: the night (fewer). playerCar: the car the player has or waits for on `playerLine` (-1: none)
  void update(double dt, Lifts& lifts, World& world, const dvec3& cam, double quiet, int playerLine, int playerCar, int playerSeat);
  void add(People& people, Lifts& lifts, World& world, const dvec3& cam) const;
  void clear() { lines_.clear(); }
  size_t count() const { size_t n = 0; for (auto& [k, l] : lines_) n += l.agents.size(); return n; }

  // ---- you in the queue (places in the bottom station's own frame: x across, z up the line)
  dvec2 tail(int line, bool gondola, int lane = -1) const;                    // the place the next one to come would take
  void join(int line, bool gondola, int lane = -1);                           // at the end of the queue
  void leave() { mine_ = Mine{}; }
  void at(const dvec2& p) { mine_.p = p; }                      // where you are now
  dvec2 place() const;                                         // the place you have
  int ahead() const { return mine_.slot; }                      // how many stand before you in your lane
  bool taken(int line, int car) const;                         // (others are on their way to that car, or fill it)
  void take(int car) { mine_.car = car; mine_.slot = -1; }      // your turn: out of the queue, to this car
  void hold(int line, int car) { holdLine_ = line; holdCar_ = car; }   // (the cabin you step out of: its floor stays walkable)
  static World::CabinFloor floorOf(const LiftLine& l, size_t car);

private:
  struct Agent {
    enum State { Queue, Load, Off } state = Queue;
    int look = 0, lane = 0, slot = 0, car = -1, seat = 0, leg = 0;
    dvec2 p{0}, from{0};   // in the terminal's frame (the bottom's; Off: the top's)
    double h = 0, v = 0, t = 0;
    bool onSkis = true;
    CabinStep step;        // (into the cabin, out of it)
  };
  struct Line {
    std::vector<Agent> agents;
    std::map<int, std::vector<std::pair<int, int>>> riders;   // car -> (look, seat)
    std::vector<double> last;                                  // the cars' places a tick ago
    double spawn = 0;
    int called = -1;                                           // (gondola: the cabin that was filled last)
  };
  World* world_ = nullptr;   // (its ground, for the steps into a cabin)
  struct Mine { int line = -1, lane = 0, slot = -1, car = -1; bool gondola = false; dvec2 p{0}; } mine_;
  void chairs(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom);
  void cabins(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom);
  void moveUp(int li, Line& Q, bool gondola);
  bool slotFree(int li, const Line& Q, int lane, int slot) const;
  int lastSlot(int li, int lane) const;
  std::map<int, Line> lines_;
  int playerLine_ = -1, playerCar_ = -1, playerSeat_ = -1;
  unsigned seed_ = 77;
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return double(seed_ >> 8) / double(1u << 24); }
  int look_ = 0, holdLine_ = -1, holdCar_ = -1;
  int nextLook();   // (never the same jacket twice in a row)
};

} // namespace sl
