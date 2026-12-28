// The village's streets, lanes and door paths as ONE paved surface: every path of village.json joined in a single distance
// field, so each junction, corner and door path flows round into the next (they used to be strips laid across each other,
// with torn sides and square ends). The field also carries the paths on into the road where they end beside it (over the
// road's own snowy edge and line, a flush row of setts between stone and asphalt), paves the square inside its ring, and
// tells the snow heaps (drifts, ploughed banks) where they may not lie.
// Drawn on the ground's own 2 m triangles (nothing flickers or sinks). Along its edge lies a low rounded lip of snow, drawn
// as a piece of the ground itself (the terrain's shader); the setts and the trodden snow on them are engine/shaders.h's
// kind 13, which lets that snow grow in over the stones.
#pragma once
#include "engine/model.h"
#include "engine/renderer.h"
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
class World;
class Village;
class AssetPaths;
namespace platform { class Platform; }

class VillagePaving {
public:
  using At = std::function<double(double, double)>;
  struct Stop { dvec2 at, out; };                // (a road's free end: where, and which way it points)
  struct Spot { dvec2 at, out; double w = 3; };  // (a door that is not one of the village's houses': before it, the way out of it, how wide)
  /// The field alone (what the heaps ask before the mesh is there). road(x, z): metres to the edge of the next road (< 0 on it)
  /// (set before build) how much broader than on the straight the asphalt is at a place, where two roads' corner is rounded
  At rounding = nullptr;
  void plan(const Village& village, At road, std::vector<Stop> stops, const std::vector<Spot>& spots);
  /// roadTop(x, z): the road's surface, NaN away from it
  void build(gfx::Device& dev, const platform::Platform& plat, const AssetPaths& paths, World& world, const At& roadTop);
  void submit(Renderer& r, const dvec3& cam) const;
  /// how far inside the paving's edge (x, z) lies in metres, < 0 beside it (true to a few metres out)
  double depth(double x, double z) const { return -field(x, z).d; }
  /// the end of a way that leads nowhere (there should be none: plan() warns): only trodden, no bank beside it
  bool trodden(double x, double z) const { const Hit h = field(x, z); return h.d < 4 && h.stone < 0.3; }
  /// the lip's height over the ground (you stand on it), 0 beside it
  double over(double x, double z) const;
  /// the edge itself, `out` metres outside it, as lines with the paving on the right as you walk along them
  std::vector<std::vector<dvec2>> outline(double out) const;
  bool empty() const { return ways_.empty(); }
private:
  struct Way { std::vector<dvec2> p; std::vector<double> half, stone; double fillet = 3; };   // (stone: how much of it is kept clear, 1 a street .. 0 a trodden end)
  struct Mouth { dvec2 at, n; double half; };    // (where a way crosses a road's edge, the way off the road there)
  struct Hit { double d = 1e9, half = 1, stone = 1, road = 1e9, along = 0; };   // (along: metres along the road's edge from the mouth's middle, OPEN at a road's free end)
  struct Cell { std::shared_ptr<Model> model; gfx::VertexInput lip{}; uint32_t lipCount = 0; dvec3 at{0}, lo{1e30}, hi{-1e30}; };
  Hit field(double x, double z) const;
  double drifted(double x, double z) const;
  double edge(double x, double z, double* open = nullptr) const;   // (road(), with the roads' free ends)
  void addYards(gfx::Device& dev, const Material& m, World& world, const At& roadTop);
  struct Vert { vec3 p, n; vec2 uv; vec3 c; };   // (whole floats: the field's metres go below 0 and beyond 1)
  void addCell(gfx::Device& dev, const Material& m, Cell c, const std::vector<Vert>& v, const std::vector<uint32_t>& idx);
  double lip(double x, double z, const Hit& h) const;
  std::vector<std::pair<int64_t, int64_t>> blocks() const;   // (every 8 m block the ways come near)
  std::vector<Way> ways_;                        // (widest first)
  std::unordered_map<int64_t, std::vector<std::pair<int, int>>> near_;   // (8 m cells: the way, its piece)
  std::vector<dvec2> doors_;
  dvec2 square_{0}; double squareR_ = 0;
  At road_;
  std::vector<Stop> stops_;
  std::vector<Mouth> mouths_;
  std::unordered_map<int64_t, float> lips_;      // (its height every 0.25 m)
  std::vector<Cell> cells_;
};
} // namespace sl
