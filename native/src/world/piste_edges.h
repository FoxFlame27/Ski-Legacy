// The runs' edges (user, Dec 30 2026: "some pistes their guard rails are on the wrong place, look at every piste ... it
// should be very clear where the piste is"). The exported poles and nets stood at one fixed distance from a run's middle,
// while these runs widen and narrow all the way down: three poles in four stood in the woods. Here every pole, net and
// number is set on the edge the run really has at that spot: a pole in the run's colour on both sides (orange top on the
// right, looking down), closer together where the ground beside it is open; its number every few hundred metres; a net
// only where the ground falls away or a fast bend runs out and no forest catches you.
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include "world/scenery.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace sl {
class World;
struct FontSet;

class PisteEdges {
public:
  struct Run { std::string name; int diff = 0, number = 0; std::vector<dvec2> pts; };
  /// where everything goes; before the trees are planted. free(x, z, r): no road, track, station, house or race there
  void plan(const World& world, const std::vector<Run>& runs, const std::function<bool(double, double, double)>& free);
  /// a pole, a number or a net stands there: no tree, no rock
  bool keepsFree(double x, double z) const;
  /// on a run's own groomed snow (not a station's or the village's wide plaza)
  bool onRun(double x, double z) const;
  void build(gfx::Device& dev, const World& world, const FontSet& fonts);
  void addColliders(std::vector<Collider>& all) const { all.insert(all.end(), cols_.begin(), cols_.end()); }
  /// somebody at p with speed v (m/s, level): the poles they brush give way and swing back
  struct Touch { bool on = false, fresh = false; dvec2 away{0}; double depth = 0; };
  /// -> the pole you ran against: which way it pushes you, how deep you are in it (slow: you go round it), fresh: just now
  Touch brush(const dvec3& p, const dvec2& v, double dt);
  void update(double dt);
  void submit(Renderer& r, const dvec3& cam);
  /// (tests) every pole and net against the runs' edges: how many stand on a run or over 2 m off it
  int check(const World& world) const;
  size_t poles() const { return poles_.size(); }
  void pole(size_t i, dvec3& at, dvec2& along) const { at = poles_[i].at; along = poles_[i].along; }

private:
  struct Pole { dvec3 at; dvec2 along; float yaw = 0, lean = 0; uint8_t kind = 0; float bend = 0, rate = 0; dvec2 to{0, 1}; };   // kind: diff * 2 + right
  struct Number { dvec3 at; float yaw = 0; int run = 0; };
  struct Net { std::vector<dvec3> line; std::vector<dvec2> out; };                                                              // a post every POST m; out: away from the run
  struct Piece { size_t net = 0, a = 0, b = 0; dvec3 at{0}; double rad = 30; std::shared_ptr<Model> m; };
  std::vector<Run> runs_;
  std::vector<Pole> poles_;
  std::vector<Number> numbers_;
  std::vector<Net> nets_;
  std::vector<Piece> pieces_;
  std::vector<Collider> cols_;
  std::vector<size_t> bent_;
  std::unordered_map<int64_t, std::vector<dvec3>> taken_;   // (4 m cells: x, z, radius)
  std::unordered_map<int64_t, std::vector<int>> poleGrid_;  // (16 m cells)
  std::unordered_map<int64_t, std::vector<int>> segs_;      // (64 m cells: the pieces of the runs, without the wide plazas)
  std::shared_ptr<Model> pole_[8][3];                       // (near, further off, far)
  MatrixInstanceBatch batch_[24];
  std::vector<MatrixInstanceBatch::Inst> inst_[24];
  std::vector<std::shared_ptr<Model>> disc_;                // (a run's number)
  gfx::Texture mesh_, sheet_;
  gfx::Device* dev_ = nullptr;
  const World* world_ = nullptr;

  void take(double x, double z, double r);
  void buildPiece(Piece& p);
};

} // namespace sl
