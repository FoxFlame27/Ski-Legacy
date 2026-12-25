// The snow against the walls: along every house's foot the snow banks up in an uneven drift that runs out into the
// ground, so no building stands on the snow like a box put down on it. Left free: the doors, the streets and car parks,
// other houses.
#pragma once
#include "engine/model.h"
#include "engine/renderer.h"
#include <functional>
#include <memory>
#include <vector>

namespace sl {
struct Collider;
class SnowDrifts {
public:
  /// free(x, z): nothing may lie here (a door, a street, a car park)
  void build(gfx::Device& dev, const std::vector<Collider>& cols, const std::function<double(double, double)>& ground,
             const std::function<bool(double, double)>& free);
  void submit(Renderer& r, const dvec3& cam) const;
  size_t walls() const { return walls_; }
private:
  struct Cell { std::shared_ptr<Model> model; dvec3 at{0}, lo{1e30}, hi{-1e30}; };
  std::vector<Cell> cells_;
  size_t walls_ = 0;
};
} // namespace sl
