// The village's streets, lanes and door paths as ONE paved surface: every path of village.json joined in a single distance
// field, so each junction, corner and door path flows round into the next (they used to be strips laid across each other,
// with torn sides and square ends). The field also carries the paths on into the road where they end beside it, paves the
// square inside its ring, and tells the snow heaps (drifts, ploughed banks) where they may not lie.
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
  /// The field alone (what the heaps ask before the mesh is there). road(x, z): metres to the edge of the next road (< 0 on it)
  void plan(const Village& village, At road);
  /// roadTop(x, z): the road's surface, NaN away from it
  void build(gfx::Device& dev, const platform::Platform& plat, const AssetPaths& paths, World& world, const At& roadTop);
  void submit(Renderer& r, const dvec3& cam) const;
  /// how far inside the paving's edge (x, z) lies in metres, < 0 beside it (true to a few metres out)
  double depth(double x, double z) const { return -field(x, z).d; }
  /// the end of a way that leads nowhere: only trodden, no bank beside it
  bool trodden(double x, double z) const { const Hit h = field(x, z); return h.d < 4 && h.stone < 0.3; }
  /// the lip's height over the ground (you stand on it), 0 beside it
  double over(double x, double z) const;
  /// the edge itself, `out` metres outside it, as lines with the paving on the right as you walk along them
  std::vector<std::vector<dvec2>> outline(double out) const;
  bool empty() const { return ways_.empty(); }
private:
  struct Way { std::vector<dvec2> p; std::vector<double> half, stone; double fillet = 3; };   // (stone: how much of it is kept clear, 1 a street .. 0 a trodden end)
  struct Hit { double d = 1e9, half = 1, stone = 1, road = 1e9; };
  struct Cell { std::shared_ptr<Model> model; gfx::VertexInput lip{}; uint32_t lipCount = 0; dvec3 at{0}, lo{1e30}, hi{-1e30}; };
  Hit field(double x, double z) const;
  double lip(double x, double z, const Hit& h) const;
  std::vector<std::pair<int64_t, int64_t>> blocks() const;   // (every 8 m block the ways come near)
  std::vector<Way> ways_;                        // (widest first)
  std::unordered_map<int64_t, std::vector<std::pair<int, int>>> near_;   // (8 m cells: the way, its piece)
  std::vector<dvec2> doors_;
  dvec2 square_{0}; double squareR_ = 0;
  At road_;
  std::unordered_map<int64_t, float> lips_;      // (its height every 0.25 m)
  std::vector<Cell> cells_;
};
} // namespace sl
