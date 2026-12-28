// The snow the ploughs push aside: a bank along both edges of every road and along the village's paving, cut steep towards
// the roadway, lumpy on top, running out into the deep snow behind it. You walk (and slide) over it, not through it.
// Between the bank and the asphalt a rim of packed snow comes in over the road's edge (and round the forecourts and car
// parks), so nowhere the bare side of the roadway shows.
// Drawn as pieces of the ground itself (terrain.cpp's vertices): the same snow and light as what it runs out into.
#pragma once
#include "engine/renderer.h"
#include <functional>
#include <unordered_map>
#include <vector>

namespace sl {
class PloughBanks {
public:
  // (half: from the middle to the bank's foot; side: 0 both, else only the one, 1 on the right as you walk along it, -1 on the left)
  struct Line { std::vector<dvec2> pts; double half = 3, low = 0.4, high = 1.0; int side = 0;
    std::function<bool(double, double)> stop = nullptr;   // (stop(x, z): nothing of this line's bank here)
    // (a road's: gap(x, z) is how far outside its drawn asphalt a place lies, `road` the asphalt's half width on the straight.
    // Where a corner is rounded the asphalt is broader than that, and bank and rim keep to its edge there)
    std::function<double(double, double)> gap = nullptr; double road = 0;
    dvec2 foot(const dvec2& middle, const dvec2& out, double off) const; };
  /// blocked(x, z): no bank here (a door, a junction, a car park, a crossing road, a bridge or a tunnel); room(x, z): how
  /// much of its height it may have there, 0 on a paved way .. 1
  /// rims: lines of the same kind, `half` at the asphalt's edge; top(x, z): the asphalt's height, eased down to the ground
  /// beside it (NaN away from it); bare(x, z): no rim here (a junction, a street's mouth, a bridge)
  struct Rims { std::vector<Line> lines; std::function<double(double, double)> top; std::function<bool(double, double)> bare; };
  void build(gfx::Device& dev, const std::vector<Line>& lines, const std::function<double(double, double)>& ground,
             const std::function<bool(double, double)>& blocked, const std::function<double(double, double)>& room, const Rims& rims);
  void submit(Renderer& r, const dvec3& cam) const;
  /// the bank's height over the ground at (x, z), 0 beside it
  double over(double x, double z) const;
  double metres() const { return metres_; }
private:
  struct Cell { gfx::VertexInput vi{}; uint32_t count = 0; dvec3 at{0}, lo{1e30}, hi{-1e30}; };
  std::vector<Cell> cells_;
  std::unordered_map<int64_t, float> grid_;   // (half-metre raster of the heights)
  double metres_ = 0;
};
} // namespace sl
