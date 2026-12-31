// The guarded crossing at the village (user, Dec 30 2026: "it should be very clear where the piste is"): four runs come down
// to Legacy Village and cross the Legacy Express beside its station. The snow lies level with the rails there
// (world/ski_bridges, tools/pistes/ends.py); this is what stands round it: a St Andrew's cross with two red lamps and a board on
// both sides of the lane, a pair of half barriers in front of the track on either side, larch fences that lead to them.
// Before a train the lamps blink and the bell rings, then the barriers come down; the other skiers wait at the red light.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include "world/scenery.h"
#include "world/ski_bridges.h"
#include <functional>
#include <memory>
#include <vector>

namespace sl {
class Renderer;
struct FontSet;

class SkiCrossing {
public:
  void build(gfx::Device& dev, const FontSet& fonts, const SkiBridges::Lane& lane, const std::function<double(double, double)>& ground);
  bool ok() const { return lane_.ok; }
  /// comes(s0, s1, ahead): a train is on that stretch of the line or will be within so many seconds
  void update(double dt, const std::function<bool(double, double, double)>& comes);
  /// red: for somebody at p on the way across, the metres to where they have to stop; 1e9: they may go
  double halt(const dvec2& p, const dvec2& way) const;
  bool red() const { return red_; }
  double down() const { return down_; }          // the barriers: 0 up, 1 down
  /// a stroke of the bell since the last call: where
  bool rang(dvec3& at) { if (!ring_) return false; ring_ = false; at = bell_; return true; }
  void addColliders(std::vector<Collider>& out) const { out.insert(out.end(), cols_.begin(), cols_.end()); }
  void fillColliders(std::vector<Collider>& out, const dvec3& who) const;   // (the barrier in front of somebody while it is down)
  void submit(Renderer& r, const dvec3& cam) const;
  bool keepsFree(double x, double z) const;

private:
  static constexpr double STOP = 13.5, POST = 10.4, BOOM = 9.75, PIVOT = 1.02;   // along the lane from the track's middle to a barrier; its posts out from the lane's middle; a boom's length; its height
  struct Arm { dvec3 at{0}; float yaw = 0; };
  SkiBridges::Lane lane_;
  std::shared_ptr<Model> fixed_, boom_, boomLit_, litA_, litB_;
  dvec3 origin_{0}, bell_{0};
  std::vector<Arm> arms_;
  std::vector<dvec3> lampA_, lampB_;
  std::vector<Collider> cols_;
  double t_ = 0, hold_ = 0, down_ = 0, bellT_ = 0, since_ = 0, ask_ = 0;
  bool red_ = false, ring_ = false;
};

} // namespace sl
