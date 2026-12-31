// On foot or on skis you are hit by the cars and the buses (vehiclehits.js), and your car hits the village's people
// (peoplehits.js): under 35 km/h you are only knocked over, from there it is a hard fall, from 45 km/h on the mountain
// rescue comes for you. The people are thrown along your line, lie a while and get up again.
#pragma once
#include "game/play.h"
#include "game/vehicles.h"
#include <string>
#include <vector>

namespace sl {
class Interiors;

class RoadHits {
public:
  RoadHits(PlayCtx& c, const Interiors& rooms) : c_(c), rooms_(rooms) {}
  /// once a frame: the vehicles against you (`buses`: where they are now)
  void vehicles(double dt, const std::vector<Obb>& buses);
  /// once a frame: your car against the people
  void people();
  /// what hit you, told once
  struct Hit { bool pending = false, rescue = false; int kmh = 0; std::string what; };
  Hit takeHit() { Hit h = hit_; hit_ = Hit{}; return h; }

private:
  PlayCtx& c_;
  const Interiors& rooms_;
  Hit hit_;
  double safeUntil_ = -1e9, toldT_ = -1e9;
  std::vector<dvec2> busPrev_;
  std::vector<int> near_;
};

} // namespace sl
