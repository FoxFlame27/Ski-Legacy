// Gondolas and chairlifts in motion: a port of src/world/lifts.js (LiftLine / Lifts) on the lines export_resort.mjs
// writes from the JavaScript layout (the stations, the supports after lifts.js fitted its towers for clearance, the
// cars' starting places after spreadByTime). Same haul rope (sagging spans, levelled through the mid-station), the
// same speeds, car spacing and mid-station crawl, the gentle swing, the cabins / chairs drawn instanced with three
// detail levels; boarding at a station (the next car brought to the boarding point, the loop shifted as lifts.js
// does), riding in your seat, getting off at the mid-station or at the far end at lifts.js's exit spot.
// The static parts (towers, haul ropes, bullwheels, chair terminals, padding) are in the exported resort meshes.
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json_fwd.hpp>

namespace sl {
class World;
struct FontSet;

struct LiftExit { double x = 0, z = 0, heading = 0; };
struct Seat { dvec3 pos{0}, fwd{0, 0, 1}; };

struct LiftLine {
  std::string name, type, bottomName, topName;
  bool main = false, gondola = true;
  int price = 0;
  dvec3 bottom{0}, top{0}, B{0}, T{0};
  double L = 1, yaw = 0;
  dvec2 dir{0, 1}, sideV{1, 0};
  struct Cfg { double stationH = 7.5, side = 3.4, speed = 18, carGap = 64, carH = 3.1, seatDrop = 2.5, stationSize = 14; } cfg;
  bool hasMid = false;
  struct Mid { double u = 0, x = 0, y = 0, z = 0; int side = 1; std::string name; } mid;
  std::vector<dvec2> supports;   // (u, y)
  std::vector<double> s;         // each car's place on the loop [0, 2L)
  std::vector<int> side;
  std::vector<dvec3> pos;
  std::vector<dvec2> fwd;        // each car's way of travel (x, z)
  LiftExit exitUp, exitDown, midExit;
  dvec2 carSize{2, 1};
  struct Tower { double x, z, ground, rope; bool pad = false; };
  std::vector<Tower> towers;
  bool near = true;

  double uOf(double q) const { return q < L ? q : 2 * L - q; }
  double speedAt(double q) const;
  bool inStation(double q) const;
  dvec3 cableAt(double u, int sd) const;
  int carState(double q, dvec3& out, dvec2& f) const;
  /// a car goes round the bullwheel in a half circle: the loop's length on either side of an end that the turn takes,
  /// and the loop position (from the end) of a spot `z` metres out of the terminal
  double turnA() const { return PI * 0.5 * cfg.side; }
  static constexpr double TURN_W = 16;
  double loopAt(double z) const { return turnA() + z * TURN_W / (turnA() + TURN_W); }
  /// how far (m along the loop) car position q is from the nearest end
  double endDist(double q) const { const double r = std::fmod(q, L); return std::min(r, L - r); }
  void advance(size_t i, double t);
  /// T (s): multiplayer, every car placed from the line's shared timeline (placeAt); null: the cars run on by dt
  void update(double dt, double timeScale, const double* T = nullptr);
  // ---- multiplayer (lifts.js setDwell / loopTimes / placeAt / nextCar / seatCount / preferredSeat / seatInto)
  /// the end-station crawl (multiplayer: you wait for the real cabin, so it slows through both end stations)
  struct Dwell { double half = 0, ramp = 0, slow = 1; } dwell;
  bool hasDwell = false;
  std::vector<double> s0;        // the cars' single-player places (as loaded: back to them when multiplayer ends)
  struct LoopT { double P = 1; int steps = 0; std::vector<double> times; } loopT;
  void setDwell(bool on);
  void loopTimes();
  double sAfter(double tau) const;
  void placeAt(double T);
  /// the car next at loop position `target`: t s until it is there (< 0: it passed a moment ago); nothing is moved
  struct Next { int idx = -1; double t = 0; };
  Next nextCar(double target) const;
  int seatCount() const;
  int preferredSeat() const;
  Seat seatInto(size_t idx, int n) const;
  double travelTime(double s0, double dist) const;
  struct Pick { size_t idx; double t; };
  Pick pickCar(double target) const;
  Seat seatFor(size_t idx) const;
};

class Lifts {
public:
  bool load(gfx::Device& dev, const nlohmann::json& lifts, const FontSet* fonts, class AssetManager* assets = nullptr);
  void update(double dt, const dvec3& viewer);
  void submit(Renderer& r, const dvec3& viewer);
  /// the chairlifts' terminals, wheels and all the lines' towers (world/chair_station.h); after load
  void buildStations(gfx::Device& dev, World& world, const FontSet& fonts);
  /// the towers as instances (segment / head / foot models with their places), drawn by the resort's prop sets
  struct TowerSet { std::shared_ptr<Model> model; std::vector<glm::dmat4> at; };
  std::vector<TowerSet> takeTowers() { return std::move(towerSets_); }

  struct Station { LiftLine* line = nullptr; bool up = true, mid = false; double dist = 1e18; };
  /// lifts.js nearestStation: the closest bottom (up) / chairlift's top (down) / gondola's mid-station (up)
  Station nearestStation(const dvec3& p);
  /// how tall a tree on ground height `ground` may be at (x, z) without coming near a cabin, a chair, a tower or a station
  double roomUnder(double x, double z, double ground) const;
  /// pickIdx >= 0 (multiplayer): the cabin you waited for and the seat the server gave you; the loop is not moved
  Seat board(LiftLine& line, bool up, bool atMid, int pickIdx = -1, int seat = -1);
  /// lifts.js boardTarget: the loop position a rider boards at
  static double boardTarget(const LiftLine& line, bool up, bool atMid) { return atMid && line.hasMid ? (up ? line.mid.u : 2 * line.L - line.mid.u) : (up ? 0 : line.L) + line.loopAt(line.gondola ? 2.0 : 2.4); }
  /// multiplayer (net/transit.js hooks.lifts): s on line i's shared timeline; unset: single player. Every line crawls
  /// through its end stations while it is set
  void setMp(std::function<double(size_t line)> time);
  bool mp() const { return bool(mpTime_); }
  int rideSeat() const { return ride_.seat; }
  size_t rideIdx() const { return ride_.idx; }
  struct RideState { bool riding = false; Seat seat; bool atStop = false; std::string stopName; bool arrived = false; LiftExit exit; };
  RideState updateRide();
  bool leaveAtStop(LiftExit& out);
  bool riding() const { return ride_.line != nullptr; }
  void abort() { ride_ = Ride{}; }   // (main.js mpRaceStart: lifts.ride = null)
  LiftLine* rideLine() const { return ride_.line; }
  void skipRide();               // (single player) on to just before the far end
  double rideProgress() const;   // 0..1 along the ride
  /// (Phase 6) the cabin / chair you ride as the server's vehicle id ('L<line>-<car>'), its kind and seats; "" if none
  std::string rideVehicle(std::string& kind, int& seats) const {
    if (!ride_.line) return "";
    kind = ride_.line->gondola ? "gondola" : "chair";
    seats = ride_.line->seatCount();
    return "L" + std::to_string(ride_.line - lines_.data()) + "-" + std::to_string(ride_.idx);
  }
  std::vector<LiftLine>& lines() { return lines_; }
  double timeScale = 1;

private:
  std::vector<LiftLine> lines_;
  struct CarKind { std::shared_ptr<Model> model, far; mat4 fit{1}; InstanceBatch lod[3]; };   // far: a plain one of a few hundred triangles, down the line
  CarKind cabin_, chair_;
  std::shared_ptr<Model> bar_, door_[2], wheel_;
  AssetManager* assets_ = nullptr;
  /// a modelled part (public/models/lift/<name>.glb), or null: then the part built in chair_station.cpp is used
  std::shared_ptr<Model> part(const std::string& name, std::vector<float> lods, int tex = 2048);
  struct Terminal { std::shared_ptr<Model> model; dvec3 pos; mat4 local; float radius; };
  std::vector<Terminal> terminals_;
  std::vector<TowerSet> towerSets_;
  double wheelA_ = 0;
  bool hasCars_ = false;
  struct Ride { LiftLine* line = nullptr; size_t idx = 0; bool up = true, clearOfStop = true; int seat = -1; } ride_;
  std::function<double(size_t)> mpTime_;
};

} // namespace sl
