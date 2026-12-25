// Turn by turn to the trail map's mark: along the roads when you drive, down the runs and up the lifts when you ski.
// The ways (their names, their middles) come from the trail map; they are joined wherever two of them meet. One search
// from the mark gives every point of the network its next step, so leaving the way needs no new search: the guide goes
// on from wherever you are now.
#pragma once
#include "core/math.h"
#include <string>
#include <unordered_map>
#include <vector>

namespace sl {

class NavGuide {
public:
  enum class Kind : uint8_t { Road, Ring, Run, Lift };
  struct Way { std::string name; Kind kind = Kind::Road; std::vector<dvec2> pts; };   // (runs top to bottom, lifts bottom to top)
  enum class Mode : uint8_t { Off, Drive, Ski };
  enum class Step : uint8_t { None, Ahead, Turn, Round, Lift, Arrive };   // Round: turn the other way
  struct State {
    Step step = Step::None;
    double turn = 0, dist = 0;    // rad (+ = right), m to it
    std::string onto, here;       // the way it takes you on to, the one you are on
    double left = 0;              // m to the mark along the way
  };
  void load(std::vector<Way> ways);
  /// every frame; `fwd` the way you face, `mark` false: nothing to go to (only `here` is kept)
  const State& update(double now, Mode mode, const dvec2& pos, const dvec2& fwd, bool mark, const dvec2& to);
  const State& state() const { return st_; }
  /// the way ahead, from you to the mark (the map draws it); empty without one
  const std::vector<dvec2>& route() const { return route_; }
  /// the name of the road within `maxD` m ("" none, or it has no name)
  std::string roadAt(const dvec2& p, double maxD = 9) const;

private:
  struct Node { dvec2 p; int way; };
  struct Edge { int to; float cost; };
  int nearest(const dvec2& p, Mode m, double maxD) const;
  bool usable(int way, Mode m) const;
  void search(Mode m, int goal);
  void follow(const dvec2& pos, const dvec2& fwd, const dvec2& to);
  std::vector<Way> ways_;
  std::vector<Node> nodes_;
  std::vector<std::vector<Edge>> out_, in_;
  std::unordered_map<int64_t, std::vector<int>> grid_;   // 64 m cells
  std::vector<int> next_;         // towards the mark (-1: no way there)
  std::vector<float> cost_;
  std::vector<dvec2> route_;
  State st_;
  Mode mode_ = Mode::Off;
  dvec2 to_{1e18};
  int way_ = -1, lift_ = -1;      // the way you were on at the last look (a skier's choice of two does not waver)
  bool has_ = false;
  double at_ = -1;
};

} // namespace sl
