// The snow against the walls: along every house's foot the snow banks up in an uneven drift that runs out into the
// ground, so no building stands on the snow like a box put down on it. Left free: the doors, the streets and car parks,
// other houses.
#pragma once
#include "engine/model.h"
#include "engine/renderer.h"
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
struct Collider;
class SnowDrifts {
public:
  /// free(x, z): nothing may lie here (a door, a street, a car park); room(x, z): inside a room you can walk into (none of
  /// it reaches through the wall)
  void build(gfx::Device& dev, const std::vector<Collider>& cols, const std::function<double(double, double)>& ground,
             const std::function<bool(double, double)>& free, const std::function<bool(double, double)>& room = {});
  void submit(Renderer& r, const dvec3& cam) const;
  size_t walls() const { return walls_; }
  /// how high the drift lies over the ground at a place (you stand on it, not in it); 0 beside them
  double over(double x, double z) const;
private:
  struct Cell { gfx::Buffer vbo{}, ibo{}; gfx::VertexInput vi{}; uint32_t count = 0; dvec3 at{0}, lo{1e30}, hi{-1e30}; };
  std::vector<Cell> cells_;
  std::unordered_map<int64_t, float> grid_;   // (its height every 0.3 m)
  size_t walls_ = 0;
};
} // namespace sl
