// The transport network's data (Phase 3), from transport.json's `net` (native/tools/export_net.mjs runs the game's own
// planning: game/bus/roads.js, speedlimits.js, railroute.js, expressroute.js, ...):
//   roads        centre lines (x, y, z, arc length every ~4 m) with the stops at their ends and speedlimits.js's
//                profile (signed limit, braked envelopes of the limit and the bends, both ways); roads.js roadAt
//   lots, junctions, lay-bys, guardrail lines (busRoads.rails: the cars slide along them, break through over
//                100 km/h), road tunnels (the tubes: inside, the ground is the road)
//   the queries the vehicles and the player need: laneDistance, the road's smooth surface (world.roadSurface),
//                tarmac (drive.js onTarmac), the speed limit where you are, the railway and Legacy Express track
//                decks (railroute.js railDeckHeight / expressroute.js expressDeckHeight)
//   Line         a railway's centre line sampled every STEP m (railAt / expressAt, nearest point)
//   the vehicles' descriptors: car models (fit, specs), the Micruss bus, the railcar
#pragma once
#include "core/math.h"
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <unordered_map>
#include <functional>
#include <vector>

namespace sl {
class World;

struct Road {
  int n = 0;
  std::vector<float> X, Y, Z, S;
  double length = 0;
  int from = -1, to = -1;
  bool access = false, scenic = false, depot = false, heli = false, ring = false, loop = false, chalet = false;
  bool village = false;   // (a road of the native village's own: world/village.h addRoads)
  std::vector<int16_t> kmh;
  std::vector<float> limF, limB, vcF, vcB;
  int indexAt(double s) const;
};
struct RoadPoint { double x = 0, y = 0, z = 0, dx = 0, dz = 1, grade = 0; int i = 0; };
/// roads.js roadAt: the point at arc length s (heading over ~10 m)
RoadPoint roadAt(const Road& r, double s);

struct Bay { double x, z, hx, hz; bool taken = false; };
struct Lot {
  std::string name;
  double x = 0, z = 0, y = 0, ux = 1, uz = 0, vx = 0, vz = 1, hw = 0, hd = 0, ex = 0, ez = 0;
  bool building = false, impound = false, scenic = false, hospital = false, depot = false;
  bool paved = false;   // (the native village's own: its paving draws it, world/village_paving.h)
  std::vector<Bay> bays;
};
struct Guardrail { double ax, az, bx, bz; bool tunnel = false; double offUntil = -1; int seg = -1; };   // (seg: its drawn section in railSegs)
struct RoadTunnel { std::vector<dvec3> pts; double wi = 4.6, hc = 6.6; dvec2 bmin{1e30}, bmax{-1e30}; };
struct StopInfo { std::string name; double x = 0, z = 0, heading = 0; bool noRoad = false; };

/// A railway centre line sampled every `step` m (railroute.js RAIL / expressroute.js EXPRESS)
struct Line {
  double step = 2, length = 0;
  int n = 0;
  bool ring = false;
  std::vector<double> X, Y, Z;
  struct P { double x, y, z, dx, dz, grade; };
  P at(double s) const;
  double wrap(double s) const { return ring ? std::fmod(std::fmod(s, length) + length, length) : s; }
  struct Near { double d = 1e18, s = 0; };
  Near nearest(double x, double z, double maxD = 12) const;
  void index();
private:
  std::unordered_map<int64_t, std::vector<int>> grid_;
};
struct Span { double s0, s1; bool end = false; };
struct RailStop { double s0 = 0, s1 = 0, side = 1; };
/// The Wolkenspitzbahn's first tunnel was exported from 350 m on; the hillside over the line begins 36 m earlier. Its
/// mouth stands there now: the portal moved (Resort::loadPack), the tube between built (RailSweep), the ground cut to it.
constexpr double RAIL_MOUTH_OLD = 350, RAIL_MOUTH = 314;

struct CarSpec {
  std::string name, label, kind, drive = "awd";
  double accel = 5, top = 55, rev = 1, mass = 1700, length = 4.7, price = 0;
  bool electric = false;
  vec3 size{1.9f, 1.5f, 4.7f};
  mat4 fit{1};
  std::vector<std::string> hide;
  struct Glass { int i; bool red, clear; };
  std::vector<Glass> glass;
  /// (carconfig.js plateSpots) where its number plates go, in the car's frame (x along the plate, y up it, z out of
  /// its face); hasPlates false: not exported (the plates at the bumpers' height as before)
  bool hasPlates = false;
  std::vector<glm::dmat4> plates;
  // (cars.js carTemplate, exported by tools/export_net.mjs) the car's own lamps: each part's triangles in the car's
  // frame (nose +z, wheels on y 0) with the kind LAMP_RULES gave them, the tier and boost carInstance gives its
  // material, the GLB material whose base colour map they glow through; and where the halos go, per kind and side
  struct LampPart { std::string kind; int tier = 2; float boost = 1, alpha = 1; int mat = -1; bool map = false; std::vector<float> pos, uv; std::vector<uint32_t> idx; };
  struct LampAnchor { vec3 c{0}, size{0}; };
  std::vector<LampPart> lampParts;
  std::vector<std::pair<std::string, std::vector<LampAnchor>>> lampHalo;
  float lampHalfL = 0;
  bool hasLamps() const { return !lampParts.empty() || !lampHalo.empty(); }
  // (cars.js splitWheels / findSteering, exported) the steering wheel: its centre and the column's axis in the car's
  // frame, and the middles of the model's triangles that are the wheel (x, y, z each)
  bool hasSteer = false;
  vec3 steerC{0}, steerAxis{0, -0.37f, 0.93f};
  float steerTilt = 0.38f, steerRimR = 0.185f;   // the column's rake, the rim's radius (the driver's hands go by them)
  std::vector<float> steerTris;
  bool steerFit = false; float steerAlong = 0;   // (measured: the rim's middle plane lies this far along the column from steerC)
  // (cars.js dropPlates, exported) the middles of the model's own number plate triangles (isPlateMat materials and the
  // PLATE_PIECES boxes): left out of the car as the web game leaves them out of its template (ours go on instead)
  std::vector<float> plateTris;
};

class Transport {
public:
  bool load(const nlohmann::json& net, const std::vector<uint8_t>& bin);
  bool loaded() const { return !roads.empty(); }

  // ---- roads.js queries
  /// distance from (x, z) to the nearest road centre line (Infinity beyond ~16 m)
  double laneDistance(double x, double z) const;
  /// (x, z) lies over one of the road tunnels
  /// ground at y that lies in a road tunnel (not on the hill over it), or close in front of one of its mouths
  bool tunnelFloor(double x, double z, double y) const;
  bool overTunnel(double x, double z, double pad = 3) const;
  /// nearest point on any road: road index, arc length, distance, and which side
  struct RoadHit { int road = -1; double s = 0, d = 1e18; };
  RoadHit nearestRoad(double x, double z, double maxD = 16) const;
  /// world.roadSurface: the road's surface (height + 3.5 cm) across the plowed width, eased back to the drawn terrain
  /// (`mesh`) over 1.5 m of shoulder; NaN away from the roads. In a road tunnel (below its crown) the tube's floor.
  double roadSurface(const World& world, double x, double z, double mesh, double yHint) const;
  /// drive.js onTarmac: the ploughed road, car parks, junctions, lay-bys
  bool onTarmac(double x, double z) const;
  /// beside a road and inside the mouth of another one that joins it (where no snow may be heaped: a car could not see past it)
  bool inMouth(double x, double z, double reach) const;
  /// speedlimits.js speedLimitAt: the signed limit (km/h) at the nearest road sample within maxD, 0 if none
  int speedLimitAt(double x, double z, double maxD = 3.4 + 2.5) const;
  /// busRoads.tunnelAt: inside a road tunnel's tube?
  const RoadTunnel* inRoadTunnel(double x, double z, double y, double pad = 0.4) const;
  /// tunnels.js depth: how deep (x, y, z) is inside a road tunnel's tube, m from the nearer portal (<= 0: outside)
  double roadTunnelDepth(double x, double y, double z) const;
  /// a vehicle at p heading fwd in a road tunnel's tube (or its approaches, 3 m past the portals): the point `back` m
  /// behind it along the tube's centre line, at the floor's level there (a chase camera that never leaves the tube)
  bool roadTunnelBehind(const dvec3& p, const dvec3& fwd, double back, dvec3& out) const;
  /// the ceiling lamps of the road tunnel the camera is in (every `every` m along it, the `n` nearest to p): their places
  void roadTunnelLamps(const dvec3& p, double every, int n, std::vector<dvec3>& out) const;
  /// guardrail segments near (x, z) (16 m grid)
  const std::vector<int>* railsNear(double x, double z) const;

  // ---- the railways' track decks (walkable: the ballast, sleepers, viaduct decks, platforms)
  double railDeckHeight(double x, double z) const;
  /// the platforms' top over the rail (world/platforms.cpp), and how far in from the edge a point lies on one (< 0: none)
  static constexpr double PLATFORM_TOP = 0.15, EXPRESS_TOP = 0.25;
  /// (Resort::loadPack) the packed net's Wolkenspitzbahn alone: its line and stations
  static void readRailLine(const nlohmann::json& net, const std::vector<uint8_t>& bin, Line& line, std::vector<RailStop>& stops);
  /// ... and the Legacy Express's line; its viaducts
  static std::vector<Span> readExpressLine(const nlohmann::json& net, const std::vector<uint8_t>& bin, Line& line);
  double expressDeckHeight(double x, double z) const;
  /// what one stands on on either railway's platforms as they are drawn: the top, the ramps at the ends, the snow swept up
  /// along the back (world/platforms.cpp); NaN beside them. They stand on the ground, there is nothing under them: whoever is
  /// inside their outline is on top of them, also from the ground beside them, which lies up to 1.3 m lower (World::addDeck)
  double platformHeight(double x, double z) const;
  static constexpr double PLATFORM_REACH = 1.5;
  bool inRailTunnel(double s) const;
  bool inExpressTunnel(double s) const;
  double loopOffset(double s) const;

  std::vector<Road> roads, legs;   // legs: busRoads.busLegs (the chalet village's and the scenic stops')
  std::vector<StopInfo> stops;
  std::vector<Lot> lots;
  std::vector<dvec2> junctions;
  std::vector<dvec3> laybys;       // x, z, yaw
  std::vector<Guardrail> rails;
  /// no guard rail where a run crosses the road (run: on its groomed snow there); the ends beside the gap come down into
  /// the snow. How many sections went.
  int openRails(const std::function<bool(double x, double z)>& run);
  void flareRails(const std::vector<dvec2>& ends);
  /// (bus.js Guardrails) the drawn 4 m sections: 12 floats each (a: x, y, z, sink; b: x, y, z, sink; tangents ta, tb in xz)
  std::vector<float> railSegs;
  std::vector<RoadTunnel> tunnels;
  struct Parked { std::string name; dvec3 pos; double yaw, length; };
  std::vector<Parked> parked;
  bool hasAutohaus = false;
  dvec3 autohaus{0};
  dvec2 autohausDir{0, 1};

  std::vector<CarSpec> cars;
  /// (drive.js FULL) the full-detail models of some cars (their interiors): shown for the car you drive; `kind` holds
  /// the base model's name
  std::vector<CarSpec> carsFull;
  const CarSpec* car(const std::string& name) const;
  std::vector<int> busGlass, busPaint;   // the Micruss's glass and paint materials
  struct BusSpec { std::string model; mat4 fit{1}; double len = 9.3, width = 2.55, floor = 0.95, lane = 1.55, cruise = 26, acc = 1.7, brake = 2.0, lat = 2.6, wheelBase = 6.8; int fleet = 8;
                   struct S { vec3 p; bool window; int side, row; }; std::vector<S> seats; bool ok = false; } bus;
  /// (bus.js buildFleet / fleetDir, exported at full precision) the fleet's timetable: bus:1..7 on their rounds, each
  /// round its own shared timeline online ('bus|R<round>'); each bus its two ways (out from the village to the
  /// terminus, back to its bay at the depot): the joined trips, the speed profile, the stops' marks, the knots
  struct FleetWay {
    struct Mark { double s = 0, dwell = 0, t = 0; int stop = -1; bool depot = false; };
    std::vector<float> X, Y, Z, S, V, ks;
    std::vector<double> kt;
    std::vector<Mark> marks;
    double length = 0, sA = 0, sB = 0, dur = 0;
  };
  struct FleetBus { std::string id, line; int round = 0, to = -1; double cycle = 0, phase = 0; FleetWay out, back; };
  struct FleetData { std::vector<FleetBus> buses; std::vector<float> parkX, parkY, parkZ, parkS; double parkS1 = 0; bool ok = false; } fleet;

  struct Station { std::string id, name, course; double s = 0, s0 = 0, s1 = 0, side = 1, heading = 0; bool halt = false, underground = false;
                   dvec3 pos{0}; dvec2 board{0}; bool hasBoard = false; dvec3 exit{0}; bool hasExit = false; };
  struct RailData {
    bool ok = false;
    std::string name;
    Line line;
    std::vector<Station> stations;
    std::vector<Span> tunnels, bridges;
    struct Cut { double s0, s1; dvec2 lo, hi; };
    std::vector<Cut> cuts;   // (where the ground is cut back to the line: railCut)
    struct { double s0 = 2410, s1 = 2650, off = 4.6, ease = 46; } loop;
    std::vector<float> V, T;
    int i0 = 0, i1 = 0;
    double trip = 0, dwellMid = 20, dwellEnd = 40, dwellBot = 40, cycle = 600, tripS0 = 0, tripS1 = 0;
    std::vector<std::pair<std::string, int>> stops;
    int units = 2, price = 50;
    struct { double len = 17.2, half = 8.6, hw = 1.32, floor = 1.04, bogie = 5.9, gap = 1.0, roofTop = 3.64; } car;
    mat4 bodyFit{1};
    bool hasBody = false;
    vec3 seat{0.6f, 1.5f, 5.4f};
    double seatYaw = 0;
    // (railway.js seatPassengers, exported) every seat of a car (x, y, z, the way it faces) and the skiers sat on them,
    // per car of the train you board
    std::vector<vec4> seats;
    // (train.js CABIN, CAR.cabZ) the cabin's inner half width (to the wall panels: W; the shell: HW), its bays, the
    // ceiling's edge height, the cab partition
    struct { double W = 1.19, HW = 1.26, BAYS_Z0 = -6.6, BAY = 1.9, CEIL_Y = 3.44, cabZ = 7.32; int BAYS_N = 5; } cabin;
    struct Pax { int seat = 0, look = 0, pose = 0, head = 0; float yaw = 0, scale = 1, turn = 0, vary = 0.5f; };
    std::vector<std::vector<Pax>> passengers;
    std::vector<std::string> passengerLooks;
    std::vector<vec3> bogies;
  } rail;
  struct ExpressData {
    bool ok = false;
    std::string name;
    Line line;
    double trackOff = 2.3, loop = 0, dwell = 30, vmax = 125, fast = 10;
    int price = 75;
    std::vector<Span> tunnels, bridges;
    std::vector<Span> covered;   // (under a ski bridge: a roof over the line, the camera behind the train keeps under it)
    std::vector<float> V, T;
    /// the speed profile at full precision (export_net.mjs V64; the shared timelines' loop must match the web game's
    /// to well under a microsecond, or a train drifts seconds off after ~10^6 loops of the server clock)
    std::vector<double> V64;
    std::vector<Station> stations;
    std::vector<RailData::Cut> cuts;   // (short places where the hillside lay over the rails)
    std::unordered_map<int64_t, std::vector<int>> cutGrid;   // (and which of them reach into a 128 m square)
  } express;
  /// the procedural railcar parts (local meshes in transport.bin): name -> json list (built by Vehicles)
  const nlohmann::json* railModels = nullptr;

  static constexpr double ROAD_HALF = 3.4;
  /// the level of the nearest exported road's middle at (x, z), d its distance; false: none within its grid's reach
  bool roadLevel(double x, double z, double& d, double& y) const;
  /// the ground at (x, z), h as it is without the railway: cut back where it lay over the line (World::railCut)
  double railCut(double x, double z, double h) const;
  /// finds the places where `ground` (everything on it) lies over the Express's open line, for railCut
  void clearExpress(const std::function<double(double, double)>& ground);

  // ---- the roads as one surface: where one runs into another (or into a car park) their edges meet in a rounded kerb,
  // and the one that joins takes on the other's level and slope before it gets there
  struct Joint { int side = -1, host = -1; dvec2 at{0}, in{0}; double lean = 1, turn = 1; bool butt = false; };   // (in: the way the side road leads off; lean: sine of the angle they meet at; turn: which side of the host it comes from; butt: end to end)
  struct LotGate { int lot = -1, road = -1; dvec2 at{0}; };
  std::vector<Joint> joints;
  std::vector<LotGate> gates;
  static constexpr double KERB = 6.0;   // (the corners' radius)
  /// a point of road `ri` nearest to (x, z): d away, its level, arc length and direction, lat metres to its right
  struct OnRoad { double d = 1e18, y = 0, s = 0, lat = 0; dvec2 t{0, 1}; };
  OnRoad onRoad(int ri, double x, double z) const;
  /// that road's own surface at (x, z), o the nearest point of it there
  double levelOn(int ri, const OnRoad& o, double x, double z) const;
  /// metres inside the edge of roads and car parks taken as one surface (< 0: beside it; -1e9 far away); single: the same with
  /// every road and car park for itself (less, where a corner is rounded or one runs over another's edge)
  double inside(double x, double z, double* single = nullptr) const;
  /// How far outside the roads' drawn asphalt a place lies, their rounded corners included (below 0: on it; car parks left out).
  double asphaltGap(double x, double z) const;
  double corners(double x, double z, double one) const;
  /// how far (0..1) a lane of road `ri` is its own at o: 0 where it runs into another road
  double ownLane(int ri, double x, double z) const;
  double lotInside(const Lot& L, double x, double z) const;

private:
  void findJoints();
  struct Seg { float ax, az, bx, bz; int ri; float s; };
  std::unordered_map<int64_t, std::vector<Seg>> laneGrid_;     // 16 m cells
  std::unordered_map<int64_t, std::vector<int>> railGrid_;     // 16 m cells -> rails
  std::unordered_map<int64_t, std::vector<std::pair<int, int>>> limitGrid_;  // 24 m cells -> (road, sample)
  std::vector<std::string> keep_;
};

} // namespace sl
