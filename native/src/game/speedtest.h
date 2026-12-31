// (debug: SKI_LEGACY_DEBUG=speedtest) the car really driven, fast, down the longest roads, in both views, at a picture
// rate that is never quite even: how much does what you see shake? Everything faster than about 4 Hz counts as shaking (a
// value against its own mean over the 11 pictures round it), in pixels of a picture 1080 high. SKI_LEGACY_SPEEDS=100,150,200
#pragma once
#include "game/drive.h"
#include <functional>
#include <vector>
namespace sl {
class World;
class Scenery;
class Transport;
struct Camera;
struct Road;
/// a driver for a road: throttle, brake and steering to stay in its lane at `kmh`, slower for the bends. `s`: how far along
DriveInput roadDriver(const Drive& drive, const Road& r, double& s, double kmh);
/// (debug: SKI_LEGACY_DEBUG=fastdrive) the same in the real game, every picture as it is shown (its camera after everything
/// that moves it): half the way from outside, half from the driver's seat
class FastDrive {
public:
  /// before the steps: what to press; false: done
  bool press(Drive& drive, World& world, const Transport& t, const std::function<bool(const dvec3&, double)>& seat, DriveInput& out);
  void seen(const Camera& cam, const Drive& drive);

private:
  int f_ = 0, road_ = -1; double s_ = 12; bool cockpit_ = false;
  std::vector<double> S_[2][5];
  void report();
};
/// (debug: SKI_LEGACY_DEBUG=exittest) a car put down close along every thin fence, wall and house: where you get out
void exitTest(const Drive& drive, const Scenery& scenery);
void speedTest(Drive& drive, World& world, const Transport& transport, const std::function<bool(const dvec3&, double)>& seat);
}
