// How the patrol cars drive. RoadNet: the roads joined up where they meet, so a car finds its way along them, on the
// right-hand side. PatrolCar: one car with its front wheels, its grip and its springs: it follows the lane, brakes for
// the bend before the bend, waits behind or pulls round what stands in its way, turns round in three goes on a narrow
// road and comes to a stop where it was told to, straight behind you.
#pragma once
#include "core/math.h"
#include <unordered_map>
#include <vector>

namespace sl {
class Scenery;
class Transport;
class World;

class RoadNet {
public:
  struct Node { double x, y, z, dx, dz; int road, prev, next; std::vector<int> links; };
  void build(const Transport& t);
  bool ready() const { return !nodes_.empty(); }
  size_t roads() const { return roads_; }
  const std::vector<Node>& nodes() const { return nodes_; }
  int nearest(double x, double z, double maxD) const;
  /// the way from node a (setting off along yaw) to node b, as points in the right-hand lane
  bool route(int a, double yaw, int b, std::vector<dvec3>& out) const;
private:
  std::vector<Node> nodes_;
  std::unordered_map<int64_t, std::vector<int>> grid_;
  size_t roads_ = 0;
  static int64_t key(double x, double z) { return (int64_t(std::floor(x / 24)) << 32) ^ (int64_t(std::floor(z / 24)) & 0xffffffff); }
};

/// something on the road: a car, a bus, somebody on foot
struct Blocker { double x, z, yaw, hw, hl, v; bool person = false; };

class PatrolCar {
public:
  struct Order {
    dvec3 goal{0};
    double speed = 14, stop = 0;            // m/s at most; stands within `stop` of the goal
    bool hasFace = false; double face = 0;  // the way to stand there
    bool hot = false;                       // a chase: everything the car has
    bool direct = false;                    // straight at it, no roads
    double pass = 0;                        // the speed to keep at the goal (it moves on)
    bool stay = false;                      // waits behind what is in front, never round it
  };
  void place(const dvec3& p, double yaw, double v) { pos = p; this->yaw = yaw; this->v = v; route_.clear(); steer = 0; turn_ = 0; rev_ = 0; stuck_ = side_ = sideWant_ = routeT_ = kvx_ = kvz_ = 0; there_ = false; fresh_ = true; }
  void drive(double dt, const Order& o, const RoadNet& net, World& world, const Scenery& scenery, const std::vector<Blocker>& near);
  /// stands, or rolls to a stop
  void hold(double dt, World& world);
  void knock(double vx, double vz) { kvx_ += vx; kvz_ += vz; v *= 0.6; }
  /// the car as it stands on its springs: nose +z, the wheels on y 0
  glm::dmat4 matrix() const;
  bool there() const { return there_; }
  double swing() const { return side_; }   // (how far out to the left it is steering round something)
  bool stopped() const { return std::fabs(v) < 0.15; }
  double braking() const { return acc_ < -1.2 ? 1 : 0; }
  /// (the log) what it is doing: the speed it wants, the gap to what stands before it and where that is, up against a wall
  struct Doing { double want = 0, gap = 1e9, bx = 0, bz = 0, hx = 0, hz = 0; bool lane = false, bumped = false, man = false; int turn = 0; } doing;

  dvec3 pos{0};
  double yaw = 0, v = 0, steer = 0, spin = 0, pitch = 0, roll = 0;
  static constexpr double HALF_W = 0.94, HALF_L = 2.5, WB = 2.9;

private:
  void settle(double dt, World& world, double yawRate);
  void plan(const Order& o, const RoadNet& net);
  bool along(double look, dvec3& at, double& vmax);
  void collide(const Scenery& scenery);
  std::vector<dvec3> route_;
  std::vector<double> vmax_;
  size_t seg_ = 0;
  double routeT_ = 0, stuck_ = 0, rev_ = 0, revSteer_ = 0, turnT_ = 0, side_ = 0, sideWant_ = 0, acc_ = 0, dive_ = 0, lean_ = 0, kvx_ = 0, kvz_ = 0; double manT_ = 0;
  int turn_ = 0, turnSign_ = 1;
  bool there_ = false, hot_ = false, bumped_ = false, fresh_ = true, onRoad_ = false;
  dvec3 routeGoal_{0};
};

} // namespace sl
