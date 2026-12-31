// The groomed lanes between the lifts and the runs (Dec 30 2026, the user: "the pistes are kinda far away of the ski
// lift"). The runs begin and end 35 to 75 m from the lifts, and the round place at a station was all one white field with
// nothing on it that showed where to go. Now every top has a combed lane with an edge and poles from its exit into every
// run that starts there, every bottom one from the runs' ends to the queue (native/tools/pistes/lift_lanes.py works them
// out: clear of the station, the towers and the huts), and where you come out stands a board with the runs' numbers,
// names and arrows.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {
namespace gfx { class Device; }
class Renderer;
class World;
class Lifts;
struct FontSet;
struct Collider;

class LiftLanes {
public:
  struct Lane { int lift = 0; bool top = true; int diff = 1, number = 0; std::string run; std::vector<dvec3> line; };   // (line: x, z, half its width, from the top down; diff 4: to the next lift)
  static const std::vector<Lane>& all();
  /// into the world: before the ground is made and the trees are planted
  static void lay(World& world);
  /// a run's line with its way from the lift and to the next one (for the map)
  static std::vector<dvec2> whole(const std::string& run, const std::vector<dvec2>& pts);

  /// where the boards stand. free(x, z, r): nothing solid, no road, no track there
  void plan(World& world, Lifts& lifts, const std::function<bool(double, double, double)>& free);
  bool keepsFree(double x, double z) const;   // (no tree in front of a board)
  void build(gfx::Device& dev, const FontSet& fonts, World& world);
  void submit(Renderer& r, const dvec3& cam) const;
  void addColliders(std::vector<Collider>& out) const;

private:
  struct Row { int diff = 1, number = 0; std::string name; float turn = 0; };   // (turn: where its lane goes, seen by who reads it: 0 straight on, + to the right)
  struct Board { dvec3 at{0}; dvec2 face{0, 1}, from{0}; std::string head; std::vector<Row> rows; std::shared_ptr<Model> model; double half = 1, high = 3; };
  std::vector<Board> boards_;
};

} // namespace sl
