// What flies when a car runs into something (Dec 31 2026, the user: "make crashing more realistic"): sparks off a guard rail as
// long as the car slides along it, the glass of its lamps, shards of its bumpers and flakes of its paint, chips of the tree,
// the snow it throws up. Little solid things with a weight: they fly on with the car, fall, jump once or twice and lie there.
#pragma once
#include "game/drive.h"
#include <vector>

namespace sl {

class Renderer;
class SnowTrails;
struct Camera;

class CrashFx {
public:
  explicit CrashFx(World& world) : world_(world) {}
  /// the car hit something (Drive::bits); paint: its colour
  void hit(const Drive::Bits& b, const vec3& paint, SnowTrails& trails);
  /// this frame it slides along a rail at v m/s, touching it at `at`, which pushes it `away`; vel: the car's
  void scrape(const dvec3& at, const dvec3& away, const dvec3& vel, double v, double dt);
  void update(double dt);
  void draw(Renderer& r, const Camera& cam) const;
  size_t flying() const { return bits_.size(); }
  void clear() { bits_.clear(); }

private:
  enum Kind : uint8_t { Spark, Glass, Hard };   // (Hard: plastic, paint, wood)
  struct Bit { dvec3 p, v; vec3 col; float size, life, age = 0, rot = 0, turn = 0, spin = 0, seed = 0; Kind kind; uint8_t jumps = 0; };
  void add(const Bit& b) { if (bits_.size() < 500) bits_.push_back(b); }
  void spark(const dvec3& at, const dvec3& vel);
  void shard(const dvec3& at, const dvec3& vel, Kind k, const vec3& col, float size);
  dvec3 about(double r);
  World& world_;
  std::vector<Bit> bits_;
  double owed_ = 0;       // sparks still to come (part of one)
  double glow_ = 0;       // how brightly the shower lights what is round it
  dvec3 glowAt_{0};
};

} // namespace sl
