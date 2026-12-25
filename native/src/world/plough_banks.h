// The snow the ploughs push aside: a bank along both edges of every road and village lane, cut steep towards the
// roadway, lumpy on top, running out into the deep snow behind it. You walk (and slide) over it, not through it.
#pragma once
#include "engine/model.h"
#include "engine/renderer.h"
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
class PloughBanks {
public:
  struct Line { std::vector<dvec2> pts; double half = 3, low = 0.4, high = 1.0; };   // (half: from the middle to the bank's foot)
  /// blocked(x, z): no bank here (a door, a junction, a car park, a crossing road, a bridge or a tunnel)
  void build(gfx::Device& dev, const std::vector<Line>& lines, const std::function<double(double, double)>& ground,
             const std::function<bool(double, double)>& blocked);
  void submit(Renderer& r, const dvec3& cam) const;
  /// the bank's height over the ground at (x, z), 0 beside it
  double over(double x, double z) const;
  double metres() const { return metres_; }
private:
  struct Cell { std::shared_ptr<Model> model; dvec3 at{0}, lo{1e30}, hi{-1e30}; };
  std::vector<Cell> cells_;
  std::unordered_map<int64_t, float> grid_;   // (half-metre raster of the heights)
  double metres_ = 0;
};
} // namespace sl
