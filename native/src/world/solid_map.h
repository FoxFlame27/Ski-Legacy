// What is drawn, as what stops and carries somebody on foot. The hand-set collider boxes leave out many houses, porches
// and walls (standcheck: half a million cells you could stand in); here the shapes come from the drawn triangles
// themselves: points every 10 cm on every upright face at body height, and the level faces as floors, in tiles of 32 m
// round the player, built on a worker thread from the models' own geometry (Resort::solidSources).
#pragma once
#include "core/math.h"
#include <functional>
#include <future>
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {

class SolidMap {
public:
  static constexpr double TILE = 32, STEP = 0.40, BODY_LO = 0.45, BODY_HI = 1.65, CLIMB = 0.42;
  /// one tile's geometry: feeds every triangle that may reach into [lo, hi] (big: part of a building, stops skiers too)
  using Sink = std::function<void(const dvec3& a, const dvec3& b, const dvec3& c, bool big)>;
  struct Source { std::function<void(const Sink&)> feed; };
  /// gathers a tile's sources on the main thread (their feed runs on a worker)
  std::function<Source(const dvec2& lo, const dvec2& hi)> gather;
  std::function<double(double, double)> ground;                          // the bare ground (called on the worker)
  std::function<bool(double x, double z, double y)> covered;             // stopped by a collider box already (on the worker)

  bool on = true;          // off inside a room, in a vehicle
  bool floorsOn = true;    // the floors carry somebody on foot (on skis: the run's own surface)
  void update(const dvec3& p);
  /// everything within reach of p, now (checks)
  void finish(const dvec3& p);
  void clear();
  /// the highest floor at (x, z) not above yMax, NaN: none
  double floor(double x, double z, double yMax) const;
  /// pushes (x, z) out of the walls somebody of radius R with the feet at `feet` stands in; false: nothing touched
  bool push(double& x, double& z, double feet, double R, bool bigOnly, dvec2& n) const;
  /// metres to the nearest wall point at body height (up to 2)
  double dist(double x, double z, double feet, bool bigOnly = false) const;
  size_t points() const;
  double lastMs = 0;

private:
  struct Pt { float x, z, y; float big; };
  static constexpr int N = 32;             // 1 m cells across a tile
  struct Tile { std::vector<uint32_t> wallAt, floorAt; std::vector<Pt> wall, floor; double ms = 0; };   // sorted by cell, wallAt[N * N + 1]
  static int64_t key(int64_t i, int64_t j) { return (i << 32) ^ (j & 0xffffffff); }
  static std::shared_ptr<Tile> build(int64_t i, int64_t j, const Source& s, const std::function<double(double, double)>& ground, const std::function<bool(double, double, double)>& covered);
  std::unordered_map<int64_t, std::shared_ptr<Tile>> tiles_;
  std::unordered_map<int64_t, std::future<std::shared_ptr<Tile>>> work_;
};
} // namespace sl
