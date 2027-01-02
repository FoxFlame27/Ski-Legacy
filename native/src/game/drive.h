// The car you drive and the cars parked round the resort: a port of src/game/drive.js (the physics, collisions,
// damage, cameras) with parking.js's parked cars and carrental.js's Autohaus (buy a car: it waits in your bay, nose to
// the road; only your own cars let you in). See vehicles.h for the list of what Phase 3 ports.
#pragma once
#include "game/car_springs.h"
#include "game/car_dyn.h"
#include "game/cockpit.h"
#include "game/vehicles.h"
#include "game/wipers.h"
#include "player/car_seat.h"
#include "world/rail_bend.h"
#include "world/scenery.h"
#include <array>

namespace sl {

struct DriveInput {
  float throttle = 0, brake = 0, steer = 0;   // steer: +1 left .. -1 right (analog)
  bool handbrake = false, lookBack = false, horn = false;
};
struct DriveFrameInput {
  bool toggleView = false, toggleLights = false, unstuck = false, flip = false;
  float lookX = 0, lookY = 0;
  double now = 0;
  float fovSetting = 65;   // SETTINGS: field of view (drive.js: the cockpit and chase cameras follow it)
  double between = 1;      // (0..1) how far this picture is from the last step but one to the last
};

/// a car without a driver, sliding: its place and heading, how it moves and turns, its size and weight
struct Sliding { double x = 0, y = 0, z = 0, yaw = 0, vx = 0, vz = 0, w = 0, width = 1.94, half = 2.35, mass = 1700; };
/// another body the car can hit (traffic, a bus, a parked car): drive.js bash()
struct OtherBody { Obb box; double vx = 0, vz = 0, w = 0, mass = 1500; int kind = 0; int id = -1; };   // kind 0 traffic, 1 bus, 2 parked

class Drive {
public:
  Drive(World& w, Scenery& s, Transport& t, VehicleModels& m) : world_(w), scenery_(s), t_(t), models_(m) {}
  void init();

  // ---- getting in / out
  /// the prompt beside a car (drive.js interaction / the Autohaus), empty if none
  std::string prompt(const dvec3& p, bool canUse);
  /// E: get in; true if something happened
  bool interact(const dvec3& p);
  bool active() const { return d_.on; }
  /// E while driving: out at a standstill; fills the spot to stand on (x, z, heading)
  bool exit(dvec3& out);
  /// where you would stand after getting out of a car there; false: shut in on all sides (then beside its door all the same)
  bool exitSpot(double x, double z, double yaw, double w, double half, int own, dvec3& out) const;
  bool standsClear(double x, double z, double r, int own = -1) const { return clearAt(x, z, r, own); }
  /// (drive.js wreckOut) wrecked and come to rest: out beside it (the side that's up), the wreck left lying as it is
  bool wreckOut(dvec3& out);
  /// (debug wrecktest) a crash at v m/s into something on the car's left (wrecked at EXTREME_V), rolling to rollTo
  void debugCrash(double v, double rollTo) { crash(v, std::cos(d_.yaw), -std::sin(d_.yaw)); if (d_.crash) d_.crashRollTo = rollTo; }
  /// (debug wrecktest) a dent on a parked car of yours, as a knock there would leave it (impact from dirX / dirZ, car frame)
  void debugDent(int idx, double dirX, double dirZ, double hard) {
    if (idx < 0 || size_t(idx) >= parked.size()) return;
    Parked& e = parked[size_t(idx)];
    addDent(e.dents, dirX, dirZ, hard, e.vm ? e.vm->size : vec3(1.9f, 1.5f, 4.7f), rnd() * 100);
  }
  /// the car nearest p you may drive (autotest)
  int nearestOwned(const dvec3& p) const;
  bool enter(int parkedIndex);
  /// (autotest) brought to a stop at once
  void stopNow() { d_.vx = d_.vz = d_.vy = 0; d_.yawRate = 0; d_.offT = 0; d_.crash = false; }
  /// (Phase 4) a car of yours: a new owned car of `model` in a free bay of the Autohaus car park (your garage)
  /// -> parked index, -1 if the model is unknown
  int addOwned(const std::string& model, const std::string& plate, double damage);
  /// the car you may soon drive: its inside and its instruments loaded beside the game
  void fetch(const std::string& model);
  void readyInstruments();
  /// (carconfig.js dressCar) a parked car's paint and rims (carconfig.js PAINTS / RIMS ids)
  void dress(int parkedIndex, const std::string& paint, const std::string& rims);
  /// (the debug switches) a car of `model` of yours in a bay of the Autohaus car park, added the first time (-1: unknown)
  int debugCar(const std::string& model);
  /// your car wrecked (the tow + repair bill, the tow truck): the parked index
  std::function<void(int)> onWreck;
  /// where your garage's cars stand (the Autohaus car park's bays)
  bool freeBay(double& x, double& z, double& yaw) const;

  // ---- per tick / frame
  void fixedUpdate(double h, const DriveInput& in, double now);
  void frame(double dt, const DriveFrameInput& in);
  void seat(dvec3& pos, dvec3& fwd) const;
  /// the car you drive: its frame (car -> world, on its springs: drawn so) and its seats / height (carpeople.js `t`)
  glm::dmat4 carMatrix() const;
  CarTemplate carTemplate() const;
  /// (drive.js d.eyeRig) your own eyes in the car's frame, from your seated pose (player_skier: placeRig); the cockpit
  /// camera sits there
  static dvec3 eyeAt(const CarTemplate& T, double lookYaw, double lookPitch, double lat, double along);
  void setEyeRig(bool ok, const dvec3& local) { eyeRigOk_ = ok; eyeRig_ = local; }
  /// (the frame you get in the car has no camera yet: the one you had stays. Until Dec 31 2026 that frame was seen, and its
  /// ground loaded, from the middle of the map or from where you left your last car)
  void cameraFor(Camera& cam) const { if (!camPlaced_) return; cam.lookAt(camPos_, camLook_); cam.fovY = float(camFov_); cam.nearZ = view_ == View::Cockpit ? 0.05f : 0.1f; }
  void addDraw(VehicleDraw& draw, const dvec3& cam) const;
  /// (Phase 7) the cars to light / plate (yours: headlights with L or at night, brake lights)
  void carPoses(std::vector<CarPose>& out, const dvec3& cam, double maxD, bool night) const;
  void fillColliders(std::vector<Collider>& out) const;
  /// (drive.js repair: the Werkstatt, every tow) no damage, no dents, no steam: every look of it as new
  void repair(int parkedIndex);
  /// once a frame: the steam / smoke from the bonnets (drive.js effects, updateWrecks); wind: atmosphere.js windUniform
  void effects(double dt, const dvec3& cam, double windX, double windZ);
  /// their puffs into the renderer's particles
  void addFx(Renderer& r) const;

  // ---- state for the HUD, the traffic, the autotest
  double speed() const { return std::hypot(d_.vx, d_.vz); }
  /// (as this picture shows it: between the last two steps. Until Dec 31 2026 it stood where the last step had left it, and
  /// a picture that took one step more or less than the one before threw it 20 cm forward or back against the camera)
  dvec3 pos() const { return d_.on ? dvec3(at_.x, at_.y, at_.z) : dvec3(d_.x, d_.y, d_.z); }
  double yaw() const { return d_.on ? at_.yaw : d_.yaw; }
  dvec2 vel() const { return dvec2(d_.vx, d_.vz); }
  double halfLen() const { return d_.half; }
  double halfWidth() const { return d_.w / 2; }
  /// a bus pushing through (bus.js ramContact 'drive'): your car moved out of its way and given some of its speed
  /// (tests: rolling at this speed, a gear in)
  void debugRoll(double vx, double vz) { if (!d_.on) return; d_.gear = 'D'; d_.vx = vx; d_.vz = vz; d_.yawRate = 0; }
  void push(double dx, double dz, double vx, double vz) { if (!d_.on) return; d_.x += dx; d_.z += dz; d_.vx += (vx - d_.vx) * 0.5; d_.vz += (vz - d_.vz) * 0.5; }
  bool air() const { return d_.air; }
  double damage() const;
  std::string label() const;
  bool cockpit() const { return view_ == View::Cockpit; }
  void setCockpit(bool c) { view_ = c ? View::Cockpit : View::Chase; camReady_ = false; }   // (debug cockpittest)
  void setLook(double yaw, double pitch) { lookYaw_ = yaw; lookPitch_ = pitch; }             // (debug cockpittest: the mouse look)
  dvec3 debugEye() const { return eyeRigOk_ ? eyeRig_ : dvec3(0); }
  double debugSteer() const { return d_.steer; }
  double rpm() const { return d_.rpm; }
  char gear() const { return d_.gear; }
  bool lights() const { return d_.lights; }
  /// (Dec 31 2026, the user) it gets light: headlights you had switched on go off by themselves
  void lightsOff() { d_.lights = false; }
  // (Phase 7) for the audio and the wheels
  bool electric() const { return d_.spec && d_.spec->electric; }
  float crank() const { return d_.spec && !d_.spec->electric && d_.start < 0.85 ? 1.f : 0.f; }
  float firing() const { return d_.crash ? 0.f : d_.spec && !d_.spec->electric && d_.start < 0.85 ? (d_.start > 0.62 ? 0.5f : 0.f) : 1.f; }
  const CarDyn& dyn() const { return *d_.dyn; }
  int gearIndex() const { return d_.gi; }
  double load() const { return d_.load; }
  double squeal() const { return d_.squeal; }
  /// (weather.h icy, 0..1) the roads iced over
  void setIcy(double k) { icy_ = k; }
  /// how thick the snow falls on your car (0 under a roof, in a tunnel): its wipers start by themselves
  void setSnowfall(double k) { snowfall_ = k; }
  const Wipers& wipers() const { return wipers_; }
  /// (the clocks on the dashboards) the time of day
  void setHour(double h) { hour_ = h; }
  /// what the car's screen tells beside its own (the weather up here), and the key that turns its pages
  struct ScreenInfo { std::string weather, later, key; double wind = 0, snow = 0, wet = 0, icy = 0; } screen;
  bool nextScreen() { if (!active() || !cockpit() || !cockpit_) return false; cockpit_->nextPage(); return true; }
  /// how much the tyres slide or spin, 0..1, on any surface; what they roll on (the sound of it)
  double slip() const { return d_.air ? 0 : d_.slip; }
  float brakePedal() const { return d_.gear == 'D' ? float(d_.brkP) : 0.f; }
  Grip surface() const { Grip g = d_.gf; gripToward(g, d_.gr, 0.5); return g; }
  bool shifting() const { return d_.shiftT > 0; }
  bool hornOn() const { return d_.horn; }
  double steerAngle() const { return d_.on ? at_.steer : d_.steer; }
  /// how far the steering wheel itself is turned (clockwise from the seat, whole turns too)
  double wheelAngle() const { return wheelA_; }
  std::string carName() const { return d_.on ? parked[size_t(d_.e)].name : std::string(); }
  /// the wheels' roll angle (rad), integrated from the speed along the car (drive.js wheel spin)
  double wheelSpin() const { return wheelSpin_; }
  std::vector<VehicleEvent> events;
  /// (world/breakables.js) what this car knocked down since the game last took them: the colliders' indices (poles,
  /// signs, lamps: game/breakfx.cpp hides the prop and throws a copy) and the guardrail sections broken through
  /// (Guardrail indices), each with the car's velocity then
  struct Knocked { int idx; bool rail; double vx, vz; };
  std::vector<TreeBump> treeHits;   // (trees driven into: game/treefx breaks them; drained each frame)
  std::vector<Knocked> knocked;
  /// the guard rails this car has bent (drawn so by world/rail_sweep)
  RailBend bend;
  /// (online) another player's car of this width and half length stands at (x, z): what it presses gives; returns how much further, m, and where
  double pressRails(double x, double z, double yaw, double w, double half, double now, dvec2& at);
  /// a car nobody drives any more, knocked or shoved away, h seconds further: it slides and turns, and guard rails, trees,
  /// rocks and walls hold it (game/car_crash.cpp)
  void slide(Sliding& b, double h, double now);
  double time() const { return now_; }
  /// where a blow throws off glass, plastic and snow (game/crash_fx shows it; drained each frame): `away` from what was
  /// hit; end: 1 at the nose, -1 at the tail, 0 on a side
  struct Bits { dvec3 at, vel, away; double hard; VehicleEvent::On on; int end; };
  std::vector<Bits> bits;
  /// scraping along a guard rail: how fast (m/s, 0: it does not), where, and the way off the rail
  double scrape() const { return d_.on && d_.railT > 0 ? d_.railSlide : 0; }
  const dvec3& scrapeAt() const { return scrapeAt_; }
  const dvec3& scrapeAway() const { return scrapeN_; }
  /// s since the last blow that left a dent; how badly each eighth of it is hurt (0..1), from the nose on round over its
  /// left side
  double sinceHit() const { return d_.on ? now_ - hitT_ : 1e9; }
  std::array<float, 8> hurt() const;
  /// the colour of the car you drive (linear)
  vec3 paint() const;

  std::function<void(std::vector<OtherBody>&)> gatherOthers;
  std::vector<Collider> around;   // what stands fast near the car beside the map's own colliders (the chalets, the workshop, the dealer's yard)
  std::function<void(const OtherBody&, double vx, double vz, double w)> onKnock;

  struct Parked {
    std::string name;
    const CarSpec* spec = nullptr;
    const VehicleModel* vm = nullptr;
    double x = 0, y = 0, z = 0, yaw = 0, length = 4.7, damage = 0;
    std::string plate;                  // (Phase 4) your car's plate (save.garage)
    bool owned = false, driving = false, wrecked = false;
    double svx = 0, svz = 0, sw = 0;   // shoved: sliding to a stop
    int impoundDay = -1;               // (Phase 5, impound.js) towed: locked until this game day
    vec4 paint{1, 1, 1, 0};            // (Phase 7) its paint (a = 0: the model's own colour)
    double pitch = 0, roll = 0;        // how it stands on the slope you left it on
    bool wreckPose = false;            // (drive.js wreckOut) a wreck lies as it came to rest: wreckM (car -> world)
    glm::dmat4 wreckM{1};
    std::vector<Dent> dents;           // (cardamage.js e.dents) its dents, car frame, kept until it is repaired
    std::shared_ptr<CarSmoke> smoke;   // (carlights.js Smoke) steam from its bonnet (badly damaged / a wreck)
    double wreckT = 0;                 // (drive.js W.t) s since it was left a wreck (the plume for its first minute)
    uint64_t uid = 0;                  // (its dented model's key)
  };
  std::vector<Parked> parked;
  glm::dmat4 parkedMatrix(const Parked& e) const;   // (car -> world, as it stands)
  /// (Phase 5, impound.js lockReason) a car of yours that doesn't let you in: the reason shown, "" when free
  std::function<std::string(const Parked&)> locked;

private:
  void step(double h, double thr, double brk, double steerIn, bool hb, bool thrKey, bool brkKey);
  // what it runs into (game/car_crash.cpp)
  struct Touch; struct RailTouch;
  void terrainHit(double g1);
  void collide(double now, double dt);
  void strike(const Touch* t, int n);
  bool railAt(double cx, double cz, double R, const dvec2& mid, double now, RailTouch& best) const;   // (mid: the car's middle: its side of the rail)
  void railHit(const RailTouch& T, double cx, double cz, double R, double now, double dt);
  void tear(double x, double z, double now);
  void bash();
  void blow(double dvx, double dvz, double into, double x, double z, VehicleEvent::On on, double harm);
  void crash(double v, double nx, double nz);
  void wreck(double v, double nx, double nz);
  void crashStep(double h);
  void dentOf(Parked& e, double yaw, double rx, double rz, double hard);
  double turnMass() const;
  void springs(double dt);
  void wheelsAt(dvec2 at[4], double ground[4], double* line = nullptr) const;
  void settle();
  void placeCamera(double dt, const DriveFrameInput& in);
  void unstuck();
  void unflip();
  void slideParked(double h);
  bool clearAt(double x, double z, double r, int own) const;

  World& world_;
  Scenery& scenery_;
  Transport& t_;
  VehicleModels& models_;
  bool wreckDone_ = false;
  const VehicleModel* fullVm_ = nullptr;   // the full-detail model of the car you drive (drive.js FULL), null: its own
  struct D {
    bool on = false;
    int e = -1;                         // the parked entry being driven
    const CarSpec* spec = nullptr;
    double x = 0, y = 0, z = 0, yaw = 0, vx = 0, vz = 0, vy = 0, yawRate = 0, steer = 0;
    char gear = 'P';
    double rpm = 800;
    int gi = 0;
    double shiftT = 0, holdR = 0;
    bool air = false;
    double la = 0, lat = 0, steerV = 0;
    bool lights = false, horn = false, hand = false;
    double squeal = 0, offT = 0, wheelBase = 2.8, half = 2.35, w = 1.9, start = 0, load = 0, thrP = 0, brkP = 0;
    bool restSet = false;
    double restX = 0, restZ = 0;
    double flipT = 0, stuckT = 0, railT = 0, footT = 0, railSlide = 0, downhill = 0;
    bool thruSet = false;
    double thruX = 0, thruZ = 0, thruT = 0;
    bool crash = false;
    double crashT = 0, crashRoll = 0, crashRollTo = 0, crashRate = 3;
    double rough = 0;
    const CarDyn* dyn = &carDyn("");
    Grip gf = gripOf(Ground::Road, 0), gr = gf;   // under the front and the rear axle, eased from surface to surface
    bool gripSet = false;
    double gxS = 0, gzS = 0, fly = 0, flyV = 0; bool flySet = false;   // (the road's slope, eased; how high it would be thrown the way it goes)
    double dragC = 0.5, ltX = 0, ltY = 0, fyF = 0, fyR = 0, boost = 0, spin = 0, lock = 0, slip = 0, sport = 0, sinceShift = 9;
  } d_;
  CarSprings body_;            // the body over its wheels
  /// where it is after a step, and (at_) in this picture: between the last two
  struct Pose { double x = 0, y = 0, z = 0, yaw = 0, pitch = 0, roll = 0, over = 0, steer = 0; double wheel[4] = {0, 0, 0, 0}; } was_, is_, at_;
  double wheelA_ = 0, wheelV_ = 0;   // (the steering wheel)
  Pose now() const;
  void snap() { was_ = is_ = at_ = now(); }
  double icy_ = 0, hour_ = 12;
  Wipers wipers_;
  double snowfall_ = 0;
  std::unique_ptr<Cockpit> cockpit_;       // its instruments (none in the car that brings its own)
  enum class View : uint8_t { Chase, Cockpit } view_ = View::Chase;
  dvec3 camPos_{0}, camLook_{0}, camWant_{0};
  double camFov_ = 62, camYaw_ = 0, camPitch_ = 0.17, lastMouse_ = -1e9, lookYaw_ = 0, lookPitch_ = -0.05, shake_ = 0;
  bool camPlaced_ = false, camReady_ = false, lookBackPrev_ = false, eyeRigOk_ = false;
  dvec3 eyeRig_{0};
  double wheelSpin_ = 0;
  struct Blow { double t0 = 0, in = 0; double t = -1e9, dv = 0, paid = 0, dent = -1e9, bang = -1e9; } blow_;   // (the blow it is in: a rail's comes in many steps)
  /// the ground under the car at (x, z): pressed against a guard rail, the road beside it, not the bank of snow behind the beam
  double footing(double x, double z, double y) const;
  dvec3 scrapeAt_{0}, scrapeN_{0};
  double hitT_ = -1e9, unstuckT_ = -1e9, now_ = 0;
  unsigned seed_ = 12345;
  uint64_t nextUid_ = 1;
  double rnd() { seed_ = seed_ * 1103515245u + 12345u; return double((seed_ >> 8) & 0xffffff) / double(0x1000000); }
};

} // namespace sl
