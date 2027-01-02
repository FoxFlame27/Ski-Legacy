// Player controller: a port of src/player/player.js.
//
// Skiing model (fixed 1/120 s steps, exactly as the web game since its multiplayer fix): gravity along the snow,
// glide friction and drag (a tuck halves it), steering that turns the skis at a rate a carve can hold at that speed,
// edge grip pulling the velocity onto the skis' line (carve) or scrubbing speed beyond it (skid), snowplow / hockey
// stop braking, edges holding a stopped skier, push-off (W while slow), ground following with take-off over crests
// (STICK), pops charged with Space, landings judged on impact and on how sideways they are, crashes (tumble / roll /
// slam, slide, lie, get up). On foot: walking with grade limits (30 / 50 degrees), sprint, jump.
// Freestyle tricks (spins, flips, grabs, their scoring): player/tricks. Simplifications: no park features; colliders are the village buildings, lamp posts and tree trunks / crowns.
#pragma once
#include "player/body_solids.h"
#include "core/math.h"
#include "engine/renderer.h"
#include "player/tricks.h"
#include "world/scenery.h"
#include <string>
#include <vector>

namespace sl {
class World;
class Scenery;
class SolidMap;

/// Controls sampled for one fixed tick.
struct PlayerControls {
  float steer = 0;            // +1 = left (A) .. -1 = right (D); analog from a stick
  bool front = false, back = false, grab = false;
  bool jumpPressed = false, jumpDown = false, jumpReleased = false;
  float moveX = 0, moveY = 0; // on foot: right / forward
  bool sprint = false;
  bool frozen = false;
};

/// Per rendered frame.
struct PlayerFrameControls {
  bool toggleView = false, toggleSkis = false;
  float lookX = 0, lookY = 0, wheel = 0;
  double now = 0, lastLook = -1e9;
  float fovSetting = 65;     // (SETTINGS · Field of view: live.fov)
  bool camShake = true;      // (SETTINGS · Camera shake: live.camShake)
  float aspect = 16 / 9.f;   // (the picture's width over its height)
};

enum class PlayerMode : uint8_t { Walk, Ski, Fall, Sit };   // Sit: riding a lift (lifts.js / player.js sitOn)

struct PlayerEvent { enum class Type : uint8_t { Crash, Bump, Land, Pop, Step, TooSteep, SkisOn, SkisOff, Spin, Trick, SkiGone, SkiMissing, SkisMoving, SkiClick } type; float amount = 0; };

/// Crash state (player.js `fall`): drives the body's tumble in the rig.
struct FallState {
  double t = 0; enum class State : uint8_t { None, Tumble, Lie, GetUp } state = State::None;
  enum class Kind : uint8_t { Slam, Tumble, Roll } kind = Kind::Slam;
  double axisHeading = 0, pitch = 0, pitchVel = 0, roll = 0, rollVel = 0;
  bool hasPitchTarget = false, hasRollTarget = false;
  double pitchTarget = 0, rollTarget = 0, rollRest = 0, ball = 0, getUp = 0, lieT = 0, upTime = 0;
  bool belly = false;   // sliding head first on the belly, till it has slowed down
};

class Player {
public:
  Player(World& world, Scenery* scenery);
  bool noWalls = false;          // (in a shop: its walls are game/shop_walk's, the house's own box is round you)
  bool steadyStraight = false;   // (the autotest's scripted skier runs straight: no flutter, no fall for it)

  /// yHint: only floors up to about here count (a bridge overhead is not the ground); none given: the highest there is
  void teleport(double x, double z, double heading, double yHint = 1e30);
  /// Riding: seated in a cabin / chair (player.js sitOn / updateSit / standUp). The seat moves with the car: the game
  /// sets it every frame after the lifts moved.
  void sitOn(const dvec3& seat, const dvec3& fwd);
  void setSeat(const dvec3& seat, const dvec3& fwd);
  void standUp(double x, double z, double heading);
  /// moved by the game for a moment (getting on and off a lift): one tick to p, sliding on the skis at `speed` or on foot
  void scriptTo(const dvec3& p, double heading, double speed, bool ski);
  void standInPlace() { mode = skisOn ? PlayerMode::Ski : PlayerMode::Walk; fall = FallState{}; parked = false; }
  void release(double speed) { vel = dvec3(std::sin(heading), 0, std::cos(heading)) * speed; parked = false; prevVelYaw_ = heading; }
  void setSkisOn(bool on);
  /// taking the skis off, or stepping into them, by hand: it takes its time (SkierRig::changeLayer), standing still
  static constexpr double SKIS_OFF_T = 5.6, SKIS_ON_T = 4.3;
  bool changing() const { return changeT_ >= 0; }
  void changeSkis(bool off);                                   // (a lift's scene: start it; changeTick runs it on)
  void changeTick(double h);
  bool changingOff() const { return changeOff_; }
  double changeK() const { return changeT_ < 0 ? -1 : clamp(changeT_ / (changeOff_ ? SKIS_OFF_T : SKIS_ON_T), 0, 1); }
  void fixedUpdate(double h, const PlayerControls& c);
  void frameUpdate(double dt, double alpha, const PlayerFrameControls& f, const PlayerControls& c);
  void cameraFor(Camera& cam) const;
  /// the frame's final camera (whatever placed it: a vehicle, a ride): player.js's `camera`, which a first-person mode
  /// change eases over from and the crash camera starts behind
  void noteCamera(const Camera& cam);
  /// (player.js updateFpCrash) first person, wiping out: the third-person camera watches the tumble
  bool fpCrash() const { return fpCrash_; }
  /// first person and not watching a crash (player.js `fp`: the rig's head folded away, its eyes the camera)
  bool firstPerson() const { return view == View::First && !fpCrash_; }
  /// (player_skier.cpp, after the rig's pose) what the first-person camera takes from your own body: the posed eye
  /// (eyeStable) relative to the feet, the pole plants' timers, the point a flip turns about relative to the feet
  struct FpRigFeed { bool ok = false; dvec3 eyeOff{0, 1.26, 0}; double plantT[2] = {1, 1}; bool hasFlipC = false; dvec3 flipCOff{0}; int bindings = 0; dvec3 binding[4]{}; } fpRig;   // (binding: both ends of each one, relative to the feet)
  double skidAmt() const { return skidAmt_; }
  /// (Phase 5, vehiclehits.js / peoplehits.js knock) thrown over by a vehicle or a person: velocity v, kind 0 slam,
  /// 1 tumble, 2 roll; `strike`: a Crash event (counts toward the rescue), else a Bump (you just get up)
  void knockDown(int side, const dvec3& v, int kind, bool strike);
  /// somebody or something soft beside you (a person, a pole along the piste): never a fall, never a strike. depth > 0:
  /// moved out of it, you slide round; else you go over it at speed: a knock, a little slower, a touch to the side
  void softBump(const dvec2& away, double depth, bool fresh, bool heard);
  /// somebody skied into you: pushed, knocked over by a hard one
  void bumped(const dvec3& push, double speed);
  /// (online) another player and you ran into each other, `speed` between you: over 60 km/h a wipeout that counts
  void met(const dvec3& push, double speed);
  void debugCrash(int kind) { crash(rnd() < 0.5 ? -1 : 1, FallState::Kind(kind), true); }
  void debugWipeout() { crash(1, FallState::Kind::Tumble, true); }   // (debug: a ski wipeout at whatever speed it is going)
  /// (heli.js jumpOut) dropped from the helicopter's skid: in the air at height y over where you stand, falling
  void dropFrom(double y);
  /// (world/solid_map) what is drawn as what stops you: the whole body stays out of every wall, the feet on every step
  const SolidMap* solids = nullptr;
  double inBoxes(double x, double z, double feetY) const;   // how deep a body there is in a collider box (<= 0: clear of all)
  /// (Phase 5) the camera shake / FOV punch of a hit
  void shake(double amount) { shake_ = std::max(shake_, amount); }
  /// 0 .. 1: boughs beating at you this moment: the body is shaken, the view rattles (Dec 29 2026, the user: "you should kinda vibrate")
  double rattle() const { return rattle_; }

  // state
  PlayerMode mode = PlayerMode::Walk;
  bool hasSkis = true, skisOn = false;
  dvec3 pos{0}, vel{0}, prevPos{0}, renderPos{0};
  dvec3 normal{0, 1, 0};
  double heading = PI;       // facing -Z (toward the mountain)
  bool air = false, ballistic = false, parked = false, hold = false;
  double airTime = 0;
  /// predicted flight time of the current air (player.js airEnd; the presentation's big-air slow motion reads it)
  double airEnd() const { return airEnd_; }
  double steer = 0, lean = 0, edge = 0, crouch = 0.2, plow = 0, absorb = 0, absorbV = 0, sideslip = 0, skidYaw = 0;
  bool tuck = false;
  double snowHold = 1;   // (a race on hard snow or ice, game/race_settings.h: that much of the edges' grip)
  double skiSpeed = 1, skiGrip = 1;   // (Phase 7) the equipped skis (economy.js SKIS: speed / grip), as player.js this.ski
  double charge = 0;
  bool charging = false;
  double flip = 0, yawFx = 0, yawFxV = 0;
  double footJumpY = 0;
  /// on foot: the jump's anticipation (0 .. 1 while the knees load before the take-off), in the air
  double footWindK() const { return footWind_ > 0 ? 1 - footWind_ / footWind0_ : 0; }
  bool footAirborne() const { return footAir_; }
  /// still in a jump, on foot or on skis: nothing else can take you along until you are down
  bool airborne() const { return mode == PlayerMode::Ski ? air : mode == PlayerMode::Walk && footAir_; }
  FallState fall;
  // the fall as a ragdoll (player_fall.cpp)
  Ragdoll doll;
  std::function<bool(DollPose&)> dollPose;   // the body as it stands now, in the world (player_skier.cpp)
  struct DollHit { dvec3 at; double v; };
  std::vector<DollHit> dollHits;             // where it struck the snow (puffs), drained by the game
  double renderAlpha = 1;                    // (between the last two physics steps: the frame's)
  bool canLoseSkis = true;                   // (a race: they stay on)
  bool skiOut[2] = {false, false};           // off its binding, lying somewhere (skiAt)
  bool missingSki() const { return skiOut[0] || skiOut[1]; }
  dvec3 skiAt(int s) const;
  int skiNear(double reach) const;           // the lost ski in reach (-1: none)
  bool pickUpSki(int s);
  void skisBack();                           // (a ride, a teleport: nobody stays without)
  int fallSide = 1;
  double distance = 0, topSpeed = 0;
  enum class View : uint8_t { Third, First } view = View::Third;
  struct TreeHit { Tree tree; dvec3 at, v; bool trunk; bool bend = false; };   // (bend: too slow to break its boughs)
  std::vector<TreeHit> treeHits;     // trees skied into (game/treefx breaks or bends their boughs), drained each frame too
  std::vector<Tree> boughs_;        // (whose boughs you are in, this step)
  std::vector<PlayerEvent> events;   // drained by the game each frame (audio, rumble, HUD)
  // freestyle tricks (player/tricks: spins, flips, grabs after a deliberate jump; judged and scored on landing)
  Tricks tricks;
  TrickResult lastTrick;             // the last judged landing with a name (a PlayerEvent::Trick says when)
  std::string trickName() const { return air ? tricks.describe() : std::string(); }
  double towEye_ = 0;
  bool liftSeat = false;  // (on a chairlift or in a gondola: the first-person eye clear of your own collar, your whole body in view)
  double liftPitch = 0;   // (how far down you look when you look ahead there: the safety bar and your hands on it in the picture)
  bool towed = false;  // (on a button lift: the first-person eye stays over the boots)
  /// where the stick or the keys push you on foot (world x, z; its length how hard)
  dvec2 walkWish() const { return mode == PlayerMode::Walk ? walkWish_ : dvec2(0); }
  double fpBack = 0;   // (first person) how far the eye sits behind the posed head on skis
  double speed() const { return glm::length(vel); }
  // (the skier rig's feed, player.js update(): skier_rig / player_skier.cpp)
  std::vector<int8_t> polePlants;   // pole plants asked for this frame (0 left, 1 right), drained by the rig
  int teleportCount = 0;            // bumped by every teleport (the rig snaps to the new pose: rig.snapPose)
  double airTravel() const { return airTravel_; }
  double lookYaw() const { return lookYaw_; }
  double lookPitch() const { return lookPitch_; }
  /// the first-person view turned to a heading and a pitch at once (the autotest's stand-in for the mouse)
  void debugLookPitch(double p) { lookPitch_ = p; }   // (debug shots: looking down in first person)
  void debugLookYaw(double y) { lookYaw_ = y; }
  void debugCrash(int side, FallState::Kind k, double pitchVel) { crash(side, k, true, 0, pitchVel); }
  double camYaw() const { return camYaw_; }
  double camPitch() const { return camPitch_; }
  void debugCamYaw(double y) { camYaw_ = y; }   // (debug shots: the third-person camera round to the side)
  void setLook(double yaw, double pitch) { heading = yaw; lookYaw_ = 0; lookPitch_ = pitch; }
  bool fallAir() const { return fallAir_; }
  bool groomedAt(double x, double z) const { return onGroomedRun(x, z); }   // (Phase 7: the powder loop off the runs)
  const char* modeName() const;

private:
  // skiing
  void skiTick(double h, const PlayerControls& c);
  void steerToward(double target, double dt);
  void updatePop(double h, const PlayerControls& c);
  void pop(double charge);
  void skiStep(double h);
  void brakeStop(double h, bool brake);
  void followGround(double h);
  bool onGroomedRun(double x, double z) const;
  void liftOff(double h);
  void takeoff(bool pop);
  void reportTrick(const TrickResult& res);
  double predictAirLeft();
  void airStep(double h);
  void reattach(double gy);
  void land(double gy);
  void absorbImpact(double impact);
  dvec3 surfNormal(double x, double z, double h0);
  double turnRateAt(double sp, bool tuck, bool brake) const;
  void animateSki(double dt);
  // crashes
  void crash(int side, FallState::Kind kind, bool ski, double flipAngle = 0, double pitchVel = 0);
  void fallTick(double h);
  bool startDoll(const dvec3& v, FallState::Kind kind, int side, double pitchVel);
  void dollTick(double h);
  void dollUp(const DollPose& p);
  void looseSkis(double h);
  double changeT_ = -1; bool changeOff_ = true;
  static double rnd() { return double(std::rand()) / (double(RAND_MAX) + 1); }
  static three::V3 V3d(const dvec3& a) { return three::V3(a); }
  BodySolids bodies_;
  double lastBlow_ = -1;
  dvec3 fallV_{0}; bool hasFallV_ = false;     // (what a stem left you of your speed)
  dvec3 before_{0}; bool hasBefore_ = false;   // (the speed before a bounce took it)
  double metAt_ = 0;                          // (met(): the speed between you and the other player)
  // walking
  void walkTick(double h, const PlayerControls& c);
  // collisions
  void collide(double speed, double feetY, double above, double h);
  void throughBoughs(double above, double h);   // (h: the step, s)
  struct Brush { float x, z; bool breaks; };
  std::vector<Brush> brush_, brushed_;          // the trees whose boughs you are in and were in a step ago: do they break or bend
  void bounce(double nx, double nz, double speed, bool soft, bool stem = false);
  void wallsOnFoot(const dvec3& was);
  double stepY_ = 0; bool stepInit_ = false;
  // camera
  void updateCamera(double dt, const PlayerFrameControls& f);
  void updateFirstPerson(double dt, const PlayerFrameControls& f, double sp);
  void updateFpCrash();

  World& world_;
  Scenery* scenery_;
  struct Ctl { double steer = 0, steerIn = 0; bool tuck = false, brake = false, go = false, move = false; } ctl_;
  // linked turns on their own (no key held): the line they swing about, the side of the turn under way
  double heldL_ = 0, heldR_ = 0;
  TrickKeys keys_, preHeld_;   // the trick keys this tick; those already held when the pop was charged
  int rotSnd_ = 0;
  bool popped_ = false;
  double popT_ = 1, liftT_ = 0, airEnd_ = 0;
  double airHeading_ = 0, airTravel_ = 0, airSteer_ = 0;
  dvec3 lastGroundNormal_{0, 1, 0};
  bool stepRound_ = false, goNow_ = false;   // (stepping round on the spot until the skis run; forward held)
  double brakeStopT_ = 0, launch_ = 0;
  double wobble_ = 0, wobbleT_ = 0;   // (straight down at speed: the skis' flutter, 0 .. 1, a fall at 1)
  double skidAmt_ = 0, skidSide_ = 1, turnRate_ = 0, prevVelYaw_ = PI, lastTurnSide_ = 1;
  double floatT_ = 0, carveSkid_ = 0, gLoad_ = 1;   // (the float between two edges (s left); how far the skis slide sideways in a turn; the snow's push in g)
  double carveLoad_ = 0, carveSide_ = 1, carvePop_ = 0;   // (the edge: how far a held turn has dug in; the release push)
  bool footAir_ = false;
  double footJumpV_ = 0, walkSlip_ = 0, steepT_ = 0, steepOkT_ = 0, footT_ = 0;
  double footWind_ = 0, footWind0_ = 1;   // (the load before a jump on foot: time left, its length)
  bool steepWarned_ = false;
  bool fallAir_ = false;
  // camera
  dvec2 walkWish_{0};
  double camYaw_ = 0, camPitch_ = -0.12, camDist_ = 4.6, lookYaw_ = 0, lookPitch_ = 0, camRoll_ = 0;
  dvec3 camPos_{0, 3, 6}, camLook_{0}, camFocus_{0};
  double camFocusY_ = 0;
  bool camFocusInit_ = false, camShake_ = true;
  dvec3 treeDodge_{0}, treeCam_{0}; double treeDodgeT_ = 0;   // (through a tree's boughs: the camera swings out to the open side)
  double camDip_ = 0, camDipV_ = 0, fovKick_ = 0, airBlend_ = 0, travelYaw_ = PI, shake_ = 0, rattle_ = 0, hitCool_ = 0, thick_ = 0, camFov_ = 65;
  // first person (player.js fpCam / fpBase / fpSlope / fpCrash)
  struct FpCam {
    dvec3 off{0}, offV{0}; bool init = false;
    double lead = 0, leadV = 0, roll = 0, rollV = 0, blend = 1, t = 0;
    int mode = -1;   // (-1: none yet; the PlayerMode; 99: back from the crash camera)
    double back = 0, held = 0;   // (how far behind the head the eye is, how long it stays that near)
    glm::dquat fromQ{1, 0, 0, 0}; dvec3 fromP{0};
  } fpCam_;
  double fpBase_ = 0, fpSlope_ = 0;
  glm::dquat fpQ_{1, 0, 0, 0};
  bool fpCrash_ = false, followNow_ = false;
  glm::dquat lastCamQ_{1, 0, 0, 0};
  dvec3 lastCamP_{0};
  double time_ = 0;
  double lastSteerSign_ = 0, skatePhase_ = 0.7, tuckPoleT_ = 0.5;   // (player.js pole plants)
};

} // namespace sl
