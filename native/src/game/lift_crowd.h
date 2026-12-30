// The people at the lifts: a queue that moves up as the chairs and cabins take them. Everybody who waits gets in, as many
// as there are seats (four to a chair, six to a cabin), the riders all the way up the line, everyone skiing off the ramp
// (or walking out of the hall) at the top, and the operator by the mat. You stand in the same queue: at its end first, a
// place further each time the ones in front go; when there is a seat for you in the next car you ride with all of them.
#pragma once
#include "game/cabin_step.h"
#include "core/math.h"
#include "world/world.h"
#include <algorithm>
#include <map>
#include <vector>

namespace sl {
class Lifts;
class People;
struct LiftLine;

class LiftCrowd {
public:
  /// (Dec 29 2026, the user: "the turning by the chairlift is bad, you dont turn smooth": one glided up to the mat, stopped
  /// and spun round on the spot.) The way from the queue onto the mat, in the terminal's frame: straight on, then one round
  /// bend that ends in your place facing up the line, always turning the same way; the skis run along it.
  struct LoadArc {
    dvec2 c1{0}, c2{0};
    double R = 1, th = 0, ph = 0, l1 = 0, l2 = 0, l3 = 0;
    static LoadArc make(const dvec2& p, double h, const dvec2& load);
    double length() const { return l1 + l2 + l3; }
    void at(double s, dvec2& p, double& h) const;   // s metres along it
  };
  /// dt s on; quiet: the night (fewer). playerCar: the car the player has or waits for on `playerLine` (-1: none)
  void update(double dt, Lifts& lifts, World& world, const dvec3& cam, double quiet, int playerLine, int playerCar, int playerSeat);
  void add(People& people, Lifts& lifts, World& world, const dvec3& cam) const;
  void clear() { lines_.clear(); }
  size_t count() const { size_t n = 0; for (auto& [k, l] : lines_) n += l.agents.size(); return n; }

  // ---- you in the queue (places in the bottom station's own frame: x across, z up the line)
  dvec2 tail(int line, bool gondola, int lane = -1) const;                    // the place the next one to come would take
  void join(int line, bool gondola, int lane, const dvec2& me);              // at the end of the queue; by the cabins already: beside where you stand (me: in the station's frame)
  void leave() { mine_ = Mine{}; }
  void at(const dvec2& p) { mine_.p = p; }                      // where you are now
  dvec2 place() const;                                         // the place you have
  int ahead() const { return std::max(0, mine_.slot); }         // how many stand before you in your lane
  /// (a gondola) the seat that is left for you in that cabin (-1: full), and after: how long until the last of those who are
  /// getting in now is through its doors, s
  int freeSeat(int line, int car, int seats, double& after) const;
  bool filled(int line, int car) const { auto it = lines_.find(line); return it != lines_.end() && it->second.called == car; }   // (those who wait have been sorted into it)
  bool taken(int line, int car) const;                         // (others are on their way to that car, or fill it)
  void take(int car) { mine_.car = car; mine_.before = -1; }    // this car is yours, and theirs who wait with you
  void drop() { mine_.car = -1; mine_.before = -1; }            // (it went by)
  void go() { mine_.slot = -1; }                                // out of the queue, to the car
  bool called() const { return mine_.before >= 0; }             // the first of you are getting in
  int before() const { return called() ? mine_.before : ahead(); }   // how many get in before you
  static dvec2 slot(bool gondola, int k);                       // where the k-th in the queue stands, in the station's own frame
  static constexpr double TURN = 0.48, LEAD = 2.20;             // (Dec 29 2026: at 0.70 the doors shut on the fifth) s between two at a cabin's doors; the first one's start before it is level with them (first to the tubes with the skis)
  static constexpr double EARLY = 1.40;                         // (called that long before the first one's start: time to get to one's place)
  /// where one stands `wait` s before one's own turn: where the tube for one's skis will come by
  static dvec3 beside(const LiftLine& l, size_t car, double wait, int seat);
  /// (that long before one's turn the skis come off the back: s, and how long that takes)
  static constexpr double TAKE = 1.15, TAKES = 0.95;
  void hold(int line, int car) { holdLine_ = line; holdCar_ = car; }   // (the cabin you step out of: its floor stays walkable)
  static World::CabinFloor floorOf(const LiftLine& l, size_t car);

private:
  struct Agent {
    enum State { Queue, Load, Off } state = Queue;
    int look = 0, lane = 0, slot = 0, car = -1, seat = 0, leg = 0;
    dvec2 p{0}, from{0};   // in the terminal's frame (the bottom's; Off: the top's)
    double h = 0, v = 0, t = 0;
    // (Dec 30 2026, the user: "when people get on the chairlift they all kinda get on it at the same time, same for the gondola")
    // everybody in their own time: how fast they are, how long until they react, when and how quickly they sit down
    double pace = 0, wake = -1, delay = 0, sitAt = 0, sitFor = 0.6, rate = 1.18, face = 0;
    bool onSkis = true;
    bool arcOn = false; double arcS = 0, turnV = 0; LoadArc arc;   // (a chair: on the curve onto the mat)
    CabinStep step;        // (into the cabin, out of it)
    double rack = 0; int rackCar = -1, rackHand = 1;   // (the skis off the back into the tube on the door and back: RigState::rack)
  };
  struct Line {
    std::vector<Agent> agents;
    std::map<int, std::vector<std::pair<int, int>>> riders;   // car -> (look, seat)
    std::vector<double> last;                                  // the cars' places a tick ago
    double spawn = 0;
    int called = -1;                                           // (gondola: the cabin that was filled last)
  };
  World* world_ = nullptr;   // (its ground, for the steps into a cabin)
  struct Mine { int line = -1, lane = 0, slot = -1, car = -1, before = -1; bool gondola = false; dvec2 p{0}; } mine_;
  void chairs(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom);
  void cabins(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom);
  void moveUp(double dt, int li, Line& Q, bool gondola);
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
