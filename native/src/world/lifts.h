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
  // ---- a gondola's cabin in its own frame (x across: its doors at -1.1; z the way it runs)
  static constexpr double CABIN_FLOOR = 2.81, CABIN_SEAT = 2.29;   // (under the rope)
  dvec3 cabinAt(size_t car, double x, double z) const {
    return hung(car, x, -CABIN_FLOOR, z);
  }
  /// a spot of a car in its own frame (y from the rope), as the car hangs there just now: it sways about the rope
  dvec3 hung(size_t car, double x, double y, double z) const {
    const double a = std::atan2(fwd[car].x, fwd[car].y), c = std::cos(a), s = std::sin(a), r = swayOf(car), cr = std::cos(r), sr = std::sin(r);
    const double X = x * cr - y * sr, Y = x * sr + y * cr;
    return pos[car] + dvec3(X * c + z * s, Y, -X * s + z * c);
  }
  dvec2 inCabin(size_t car, const dvec3& p) const {
    const double a = std::atan2(fwd[car].x, fwd[car].y), c = std::cos(a), s = std::sin(a), dx = p.x - pos[car].x, dz = p.z - pos[car].z;
    const double r = swayOf(car);
    return {(dx * c - dz * s - CABIN_FLOOR * std::sin(r)) / std::cos(r), dx * s + dz * c};
  }
  /// in through the middle of its open doors as it creeps on, k 0 (from, on the platform) .. 1 (stood inside at z)
  dvec3 stepIn(size_t car, const dvec3& from, double k, double z = 0) const;
  /// and out again: k 0 (inside, stood at `in`) .. 1 (on the platform beside it)
  dvec3 stepOut(size_t car, const dvec2& in, double k) const;
  /// a cabin as it hangs there (it sways a little); one of the six tubes for skis on its door side, by seat: its bottom, its axis, the way out from the cabin
  float swayOf(size_t car) const;
  void rackOf(size_t car, int seat, dvec3& at, dvec3& up, dvec3& out) const;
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
  static double boardTarget(const LiftLine& line, bool up, bool atMid) { return atMid && line.hasMid ? (up ? line.mid.u : 2 * line.L - line.mid.u) : (up ? 0 : line.L) + line.loopAt(line.gondola ? 0.3 : 2.4); }
  /// multiplayer (net/transit.js hooks.lifts): s on line i's shared timeline; unset: single player. Every line crawls
  /// through its end stations while it is set
  void setMp(std::function<double(size_t line)> time);
  bool mp() const { return bool(mpTime_); }
  int rideSeat() const { return ride_.seat; }
  size_t rideIdx() const { return ride_.idx; }
  bool rideUp() const { return ride_.up; }
  struct RideState { bool riding = false; Seat seat; bool atStop = false; std::string stopName; bool arrived = false; LiftExit exit; };
  RideState updateRide();
  bool leaveAtStop(LiftExit& out);
  void setLate(double s) { ride_.late = s; }                   // (multiplayer: out of the cabin one after the other)
  bool riding() const { return ride_.line != nullptr; }
  void abort() { ride_ = Ride{}; }   // (main.js mpRaceStart: lifts.ride = null)
  LiftLine* rideLine() const { return ride_.line; }
  double rideGrip(int hand) const;   // where your left (0) / right (1) hand holds it: the bare tube between two pads, metres right of your seat
  double rideBar() const;        // the safety bar of the chair you ride: 0 up .. 1 down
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
  static constexpr int CAR_LEVELS = 6;
  struct CarKind { std::shared_ptr<Model> model, far; mat4 fit{1}; InstanceBatch lod[CAR_LEVELS + 1]; std::vector<float> err; };   // lod: by how far it may stray (err, m; engine/lighten), the last: far
    // far: a plain one of a few hundred triangles, down the line
  CarKind cabin_, chair_;
  bool clearPanes_ = false;   // (you sit in a cabin: its panes clear)
  std::shared_ptr<Model> bar_, door_[2], wheel_, wheelG_, strip_;   // (strip_: the lamp under a cabin's ceiling)
  AssetManager* assets_ = nullptr;
  /// a modelled part (public/models/lift/<name>.glb), or null: then the part built in chair_station.cpp is used
  std::shared_ptr<Model> part(const std::string& name, std::vector<float> lods, int tex = 2048);
  struct Terminal { std::shared_ptr<Model> model; dvec3 pos; mat4 local; float radius; };
  std::vector<Terminal> terminals_;
  std::vector<TowerSet> towerSets_;
  double wheelA_ = 0;
  bool hasCars_ = false;
  struct Ride { LiftLine* line = nullptr; size_t idx = 0; bool up = true, clearOfStop = true; int seat = -1; double late = 0; } ride_;
  std::function<double(size_t)> mpTime_;
};

} // namespace sl
