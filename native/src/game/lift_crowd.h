// The people at the chairlifts: a queue between the ropes that moves up as the chairs take them, two or three to a chair
// (or nobody), the riders all the way up the line, everyone skiing off the ramp at the top, and the operator by the mat.
#pragma once
#include "core/math.h"
#include <map>
#include <vector>

namespace sl {
class Lifts;
class People;
class World;

class LiftCrowd {
public:
  /// dt s on; quiet: the night (fewer). playerCar: the car the player has or waits for on `playerLine` (-1: none)
  void update(double dt, Lifts& lifts, World& world, const dvec3& cam, double quiet, int playerLine, int playerCar);
  void add(People& people, Lifts& lifts, World& world, const dvec3& cam) const;
  void clear() { lines_.clear(); }
  size_t count() const { size_t n = 0; for (auto& [k, l] : lines_) n += l.agents.size(); return n; }
private:
  struct Agent {
    enum State { Queue, Load, Off } state = Queue;
    int look = 0, lane = 0, slot = 0, car = -1, seat = 0;
    dvec2 p{0};            // in the terminal's frame (the bottom's; Off: the top's)
    double h = 0, v = 0, t = 0;
  };
  struct Line {
    std::vector<Agent> agents;
    std::map<int, std::vector<std::pair<int, int>>> riders;   // car -> (look, seat)
    std::vector<double> last;                                  // the cars' places a tick ago
    double spawn = 0, sway = 0;
  };
  std::map<int, Line> lines_;
  int playerLine_ = -1, playerCar_ = -1;
  unsigned seed_ = 77;
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return double(seed_ >> 8) / double(1u << 24); }
};

} // namespace sl
