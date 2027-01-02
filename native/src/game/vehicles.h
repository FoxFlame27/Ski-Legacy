// Phase 3: everything that moves on the roads and the rails, ported from the web game:
//   VehicleModels   the car GLBs fitted as cars.js fitCar does (nose +z, wheels on y 0, real length; stray planes
//                   hidden; glass tinted as carTemplate), the Micruss bus (bus.js buildMicruss), the railcar (train.js:
//                   the Meshy body stretched as setCarModel, the procedural underframe / bogies / cabin from the export)
//   VehicleDraw     per-frame instancing: every visible car / bus / railcar of a model in one draw per LOD
//   Drive           drive.js: get in / out (E), the bicycle-model car physics on the snow (engine through the gears,
//                   grip per surface, slip angles, handbrake, ESC, hill hold), springs, terrain walls, colliders,
//                   guardrails (slide along, break through over 100 km/h), breakable poles and lamps, other cars
//                   (impulses), damage (knock / crash / wreck), unstuck (U), flip back (F), lights, horn, the chase and
//                   cockpit cameras with look back; the Autohaus (carrental.js: buy a car, it waits in your bay)
//   Traffic         traffic.js: cars on the roads (right-hand lane, speedlimits.js targets and bends, following at a
//                   time gap, braking for you / your car / the buses, junctions onto the car parks' access roads,
//                   parking a while, turning at dead ends, knocked aside by you); parking.js's parked cars
//   BusLine         bus.js: the fleet on its rounds between the stops, riding as a passenger (board with E at a stop,
//                   the bus drives the legs, Space x8, off at the door)
//   Railway         railway.js / railroute.js: the Wolkenspitzbahn's two trains on the timetable (crossing on the
//                   passing loop), boarding at the stations, riding, halts, Space x6
//   Express         express.js: the Legacy Express's 16 trains round the ring (8 each way), boarding at any station for
//                   a chosen destination, the ride, Space x10
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include "game/cardamage.h"
#include "world/transport.h"
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace sl {
class World;
class Scenery;
class AssetManager;
class Resort;
struct FontSet;
class Player;
struct Collider;
struct CarPose;   // (Phase 7, game/scenefx.h)

struct VehicleModel {
  std::shared_ptr<Model> model;
  // the car as you see it past 70 m, in the car's own frame: one part a picture, the plain colours together (farCar)
  std::shared_ptr<Model> far;
  mat4 fit{1};
  vec3 size{1.9f, 1.5f, 4.7f};
  bool ok() const { return bool(model); }
  bool hasPlates = false;              // (carconfig.js plateSpots) the plates' places in the car's frame, exported
  std::vector<glm::dmat4> plates;
  // (Phase 7, cars.js splitWheels) the body without its wheels (in the fitted space: nose +z, wheels on y 0) and the
  // four wheels as their own pieces centred on their axles (they roll; the front ones steer), for the near LOD
  std::shared_ptr<Model> body;
  // the body for where a car is small in the picture (from about 14 m), only on a preset with a triangle budget: near by
  // a car is always whole, never thinned to a budget (that made shards of its chrome and its cabin)
  std::shared_ptr<Model> bodyMid;
  // (hub: its brake caliper, up and down and steered with the wheel, but it doesn't turn; null where the model has none)
  struct Wheel { std::shared_ptr<Model> model, hub; vec3 c{0}; float r = 0.33f; bool front = false;
    int at() const { return (front ? 0 : 2) + (c.x < 0 ? 1 : 0); } };   // (front left, front right, rear left, rear right)
  std::vector<Wheel> wheels;
  bool split() const { return body && wheels.size() == 4; }
  // (cars.js t.steering) the steering wheel as its own piece round its centre (it turns about the column's axis in the
  // car you drive: drive.js updateBody), null where the model has none / the car is not split
  std::shared_ptr<Model> steer;
  vec3 steerC{0}, steerAxis{0, -0.37f, 0.93f};
  std::vector<float> steerHub;   // the hub's face over the wheel's centre (m toward you), 17 x 17 over +-4.5 cm: a badge lies on it
  // the wheel as cars.js measured it on this model (t.steering: centre, rake, rim radius), whether or not it is split
  // off: where the driver's seat slides to and where the hands hold it (drive.js placeRig, carpeople.js)
  bool steerKnown = false;
  float steerTilt = 0.38f, steerRimR = 0.185f;
  std::shared_ptr<const std::vector<float>> steerRim;   // (player/car_seat.h CarTemplate::rim)
  vec3 steerGrip{0};   // (the rim cut at a quarter to three, felt on its own triangles: its middle out from the hub and along the column, half its thickness)
  const VehicleModel* lampsFrom = nullptr;   // (the full-detail model of a car: its own model, which knows its lamps)
  vec3 lampF{0.7f, 0.68f, 2.3f}, lampR{0.68f, 0.85f, -2.3f};   // a headlamp / tail lamp (right side; mirrored in x)
  const CarSpec* spec = nullptr;          // (the exported lamps: world/transport)
  std::shared_ptr<struct WiperSet> wipers;   // its windscreen and its wipers (game/wipers)
  std::vector<gfx::Texture> matTex;       // the GLB materials' base colour maps (the lamps glow through them)
};

/// (cars.js dropPlates) leaves the triangles whose middles (car frame: fit * node) are in cen out of m's primitives
/// (their CPU copy needed: keepCpu; the far LODs simplified again); the number left out
size_t dropTriangles(gfx::Device& dev, Model& m, const mat4& fit, const std::vector<float>& cen);
/// (Phase 7) car paint colours (carconfig.js PAINTS, linear) by id, and a traffic / parked car's by its index
vec4 paintColor(const std::string& id);
vec4 paintForIndex(uint32_t k);
/// carconfig.js RIMS by id (linear; a = 0: the factory alloys, 0.5 gloss black, 1 the other colours)
vec4 rimColor(const std::string& id);

class VehicleModels {
public:
  void load(gfx::Device& dev, AssetManager& assets, Transport& t, Resort& resort);
  /// (load, one car at a time; also the car viewer, game/car_shots, which has no world)
  void init(gfx::Device& dev, AssetManager& assets, Transport& t, const FontSet& fonts);
  bool loadCar(const CarSpec& s);
  const VehicleModel* car(const std::string& name) const;
  /// (game/cockpit) what the instruments are made with
  gfx::Device* device() const { return dev_; }
  const FontSet* fonts() const { return fonts_; }
  /// (drive.js FULL) the full-detail model of a car (its interior), loaded the first time you get into one; null if
  /// the car has none
  const VehicleModel* full(const std::string& baseName);
  /// the same beside the game: a worker thread loads it, it goes to the graphics card bit by bit.
  /// also: made on that thread with it (its instruments: game/cockpit), whether or not the car has such a model
  void fetchFull(const std::string& baseName, std::function<void(gfx::Device&, const VehicleModel*, AssetManager&)> also);
  AssetManager* assets() const { return assets_; }
  class Beside* beside = nullptr;   // (engine/beside; none: full() loads it on the spot)
  bool late = false;   // (the game runs: nothing big in one frame any more)
  /// (carconfig.js dressCar) a car's model dressed as a config: its paint's finish on the body (`finish`: carconfig.js
  /// FINISH, 0 solid, 1 metallic, 2 pearl, 3 matte: roughness, metalness, clear coat; -1: the model's own paint as it
  /// is, a parked / traffic / display car) and its wheels' metal tinted (`rims`: a RIMS id; the tyres and brakes stay
  /// black; "orig" or a car whose wheels are not split off: as they are). The model itself when nothing changes.
  const VehicleModel* dressed(const VehicleModel* vm, int finish, const std::string& rims) const;
  /// (train.js trainUniforms.uCabin: 0.3 by day .. 1.2 at night and in a tunnel) the railcars' cabins lit by their
  /// own strips: the strips' emission x (0.8 + 3.2 k); the surfaces' warm share of it comes from the lamps the game
  /// puts along the ceiling of the car you ride in (cabinLight(): k)
  void setCabinLight(float k);
  float cabinLight() const { return cabinK_; }
  /// (bus.js busGlass) the bus's windows: dark privacy glass from outside, light (16 %, #6f8796) while you sit inside
  void setBusGlassInside(bool in);
  /// (cardamage.js applyDents) a car's model with its dents in the body: a copy of the body with its own vertices
  /// pushed in (built when the dents change, kept per owner and model); the model itself without dents or where the
  /// body is not split off (the far LOD stays whole)
  /// (game/cabin) the car you sit in as it looks from its seat (the model itself where no cabin is described)
  const VehicleModel* cabinView(const VehicleModel* vm, const std::string& car) const;
  const VehicleModel* dented(const VehicleModel* vm, uint64_t owner, const std::vector<Dent>& dents) const;
  /// the car you drive: its corners fetched ahead, a piece a frame, so that the first dent finds them there
  void readyToDent(const VehicleModel* vm) const;
  /// once a frame: the dented copies nobody drew for a while, and the replaced ones, freed (a few frames late: never
  /// while a batch still holds one)
  void endFrame();
  size_t dentedCount() const { return dented_.size(); }
  /// (rail_car.cpp) one carriage at M (the train's own frame, its front towards +z): from outside with what is behind its
  /// windows, or as you sit in it; the doors on the platform's side (side: +1 / -1 along x, 0: none) open so far (0..1)
  void drawCoach(class VehicleDraw& draw, const glm::dmat4& M, const dvec3& cam, bool express, bool inside, double doors, int side) const;
  VehicleModel bus;
  /// (bus_inside.cpp) the ski bus's inside, in its own frame; yours: the bus you ride (its screens show your trip)
  struct BusIn { std::shared_ptr<Model> shell, seats, front, fittings, live, idle; bool ok() const { return shell && seats && front && fittings; } } busIn;
  void drawBusInside(class VehicleDraw& draw, const glm::dmat4& M, const dvec3& cam, bool yours) const;
  std::shared_ptr<Model> busDoor;   // (its front door, tools/bus/split_door.mjs: opens at the stops, game/buses.cpp)
  struct Rail { VehicleModel body, express; std::shared_ptr<Model> cabin, cabinExpress, frame, bogie, lo, loExpress;
    // (Dec 29 2026, the user: "better train model", "the whole train mechanic better inside") the carriage by Astra
    // (public/models/train/car_*.glb), its nose at -z as exported: the shell with real glass, the inside, a pair of seats and
    // its mirror image, the two leaves of a door, a bogie; X: the Legacy Express's blue
    struct Coach {
      std::shared_ptr<Model> out, outX, shell, fittings, seat, seatM, leaf[2], leafX[2], bogie, info, infoX, stepLow, stepUp, coupler;   // (the folding steps under a door; what joins two units nose to nose)
      struct Place { bool mirror; glm::dmat4 at; };
      std::vector<Place> seats;
      bool ok() const { return out && shell && fittings && seat && seatM && leaf[0] && leaf[1] && bogie; }
    } coach;
  } rail;   // cabinExpress: the Legacy Express's furnished cabin (expressinterior.js)
  //   // express: (Phase 7) the blue livery
private:
  std::unordered_map<std::string, VehicleModel> cars_;
  std::unordered_map<std::string, VehicleModel> full_;
  VehicleModel loadFull(gfx::Device& dev, AssetManager& assets, const std::string& baseName) const;
  mutable std::unordered_map<std::string, std::unique_ptr<VehicleModel>> rimmed_;
  mutable std::unordered_map<const VehicleModel*, const VehicleModel*> rimBase_;
  struct CabinMat { Model* model; size_t i; vec3 lamp; };
  std::vector<CabinMat> cabinMats_;
  struct CoachLamp { Model* model; size_t i; vec3 lamp; float day, dark; };
  std::vector<CoachLamp> coachLamps_;   // (head and tail lamps, the ones at the doors: brighter at night and in a tunnel)
  std::vector<CabinMat> busInMats_;   // (the ski bus's inside: its walls, seats and fittings)
  void loadBusInside();
  std::shared_ptr<struct CopyJobs> copies_;   // (the cars' lighter copies while they are worked out)
  void takeCopies();
  float cabinK_ = -1;
  int busGlassIn_ = -1;
  std::vector<int> busGlassMats_;
  std::vector<int> busCabinMats_;   // (the Micruss's cabin: seats, racks, panels; lit by setCabinLight)
  struct DentCopy { std::unique_ptr<VehicleModel> vm; std::vector<gfx::Buffer> bufs; std::vector<gfx::VertexInput> ins; uint64_t at = 0; };
  // (the corners pushed in are worked out beside the game: a car's body has up to half a million of them)
  struct DentJob { uint64_t sig = 0; size_t n = 0; std::future<std::vector<std::pair<size_t, std::vector<uint8_t>>>> work; };   // (a primitive's number, its corners as they stand now)
  struct DentEntry { uint64_t sig = 0; size_t n = 0; DentCopy c; std::unique_ptr<DentJob> job; uint64_t used = 0; };
  using Corners = std::shared_ptr<const std::vector<uint8_t>>;
  mutable std::map<std::pair<const Model*, size_t>, Corners> corners_;   // a body's own corners, read once
  Corners cornersOf(const Model* body, size_t n, const Primitive& p) const;
  mutable std::map<std::pair<uint64_t, const VehicleModel*>, DentEntry> dented_;
  mutable std::vector<DentCopy> dentGrave_;   // (at: the frame it was let go)
  struct CabinCopy { std::shared_ptr<Model> body, steer; std::unique_ptr<VehicleModel> vm; uint64_t used = 0; };
  mutable std::vector<CabinCopy> cabins_;
  uint64_t frameNo_ = 0;
  void freeDented(DentCopy& c);
  gfx::Device* dev_ = nullptr;
  const FontSet* fonts_ = nullptr;
  AssetManager* assets_ = nullptr;
  const Transport* t_ = nullptr;
  size_t nPlate_ = 0;
  void loadCoach();
};

class VehicleDraw {
public:
  void begin() { mid_.clear(); for (auto& [m, b] : batches_) for (auto& l : b.inst) l.clear(); }
  /// One instance this frame (world matrix incl. the model's fit). lod 0: near, 1: far, 2: further (a model with three)
  void add(const Model* m, const glm::dmat4& M, int lod = 0, const vec4& tint = vec4(1, 1, 1, 0));
  /// (Phase 7) a car: M its pose (without the model's fit); near (lod 0) with its wheels turning (spin: the roll angle,
  /// steer: the front wheels' angle; wheelTurn: the steering wheel's angle about its column), else the whole model;
  /// tint: its paint (a = 0: the model's own); rim: the configurator's rim colour (rimColor; a = 0: the factory alloys)
  /// up: how far each wheel stands from its place in the body (m, by Wheel::at(); game/car_springs.h)
  void addCar(const VehicleModel& vm, const glm::dmat4& M, int lod, const vec4& tint, double spin = 0, double steer = 0, double wheelTurn = 0,
              const vec4& rim = vec4(1, 1, 1, 0), const double* up = nullptr);
  void submit(Renderer& r, gfx::Device& dev, const dvec3& cam);
  /// how thick the snow falls, the time and where you look from: the wipers of the cars round you (game/wipers)
  struct Falling { double snow = 0, t = 0; dvec3 eye{1e9}; } falling;
  bool ownWipers = false;   // (the car you drive: it draws its own, game/drive)
  bool driven = false;      // (the cars given now have somebody at the wheel: their wipers run)
private:
  struct Batch { std::vector<std::pair<glm::dmat4, vec4>> inst[3]; MatrixInstanceBatch gpu[3]; uint32_t cap[3] = {0, 0, 0}; uint64_t id = 0; int idle = 0; };
  std::unordered_map<const Model*, Batch> batches_;
  std::unordered_map<const Model*, const Model*> mid_;   // (this frame's bodies and their lighter ones)
};

/// A collision box for vehicles (drive.js obb): centre, heading, half width / half length
struct Obb { double x, z, yaw, hw, hd; };

/// Rumble / sound events the game turns into controller vibration (and later audio)
struct VehicleEvent {
  enum class Type : uint8_t { Bump, Crash, Land, Knock, RailHit, Break } type;
  float amount = 0;   // how hard, 0..1
  enum class On : uint8_t { None, Wall, Tree, Rock, Car, Rail, Lamp, Pole, Snow, Net } on = On::None;   // what it hit
  std::string text;   // (only what you have to know: "Unstuck again in 5 s")
};

} // namespace sl
