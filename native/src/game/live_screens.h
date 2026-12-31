// The screens in the halls and shops, live (Dec 31 2026, the user: "make all screens function too"): in every gondola
// station the lift's own (open, how long the ride is, the weather below and at the top, the runs from there), the
// attendants' monitors, the turnstiles; the race halls and the timekeepers' tower; in the village the lift hall, the bus
// station's departures (the real buses' and trains' timetables), the sports shop, the Autohaus's big wall with the cars
// for sale, the ski shop's till. Where they hang: world/screen_spot. Each picture is painted beside the game
// (engine/live_picture) when what it says has changed, and only while you are near enough to see it.
#pragma once
#include "core/math.h"
#include "engine/live_picture.h"
#include "engine/renderer.h"
#include "game/play.h"
#include "world/screen_spot.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace sl {
class BusLine;
class Railway;
class Express;

class LiveScreens {
public:
  LiveScreens(PlayCtx& c, BusLine& b, Railway& r, Express& e) : c_(c), bus_(b), rail_(r), express_(e) {}
  /// the ones every gondola station and chairlift has
  void place();
  void update(double dt, const dvec3& cam);
  void submit(Renderer& r, const dvec3& cam) const;
  /// (the tests) how many hang in the world, how many pictures are painted
  size_t count() const { return screenSpots().size() + own_.size(); }
  size_t painted() const { return pics_.size(); }

private:
  struct Row { const char* dot; std::string name, value; };
  struct Pic { LivePicture live; std::shared_ptr<Model> quad; double next = 0; };
  struct Lines { std::vector<std::vector<std::string>> rows; };
  void show(const std::string& what, Pic& p, float aspect);
  const std::vector<Row>& departures(int from);
  std::string clock() const;
  void rooms(const class Interiors& in);
public:
  /// the ones in the rooms you walk into (they stand wherever the room is drawn)
  const class Interiors* inside = nullptr;
  /// the repair garage's screens: the car in its box
  const class Werkstatt* garage = nullptr;
private:
  int room_ = -1;
  std::vector<ScreenSpot> room_spots_;
  PlayCtx& c_;
  BusLine& bus_;
  Railway& rail_;
  Express& express_;
  std::vector<ScreenSpot> own_;
  std::map<std::string, Pic> pics_;
  double t_ = 0;
};

} // namespace sl
