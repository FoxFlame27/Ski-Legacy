// The skier rig: a port of src/player/skier.js (SkierRig) — the procedurally animated Meshy character every skier in
// the game is (you, the resort's skiers and walkers, the race field, the job people).
//
// Same as the JS, operation for operation, in double precision and three.js's own math (player/three_math.h): every
// frame the skeleton is reset to the bind (A-)pose and built again by the mode's poser — on foot the Meshy clips
// (Idle / Casual_Walk / Run_02 of the character's _anims.glb) through an AnimationMixer emulation (weights normalised,
// time scale from the ground speed, the hips' root motion stripped) and the hand-tuned standing pose; skiing the
// stance, carving inclination with angulation and counter-rotation, the edge-change spring, the body-on-a-spring
// inertia, tuck, snowplough, hockey stop, the jump phases (load, pop, air, landing prep), grabs, spins, flips about the
// centre of mass, pole plants and the poles swinging from the wrist straps; crashes (the tucked ball, lying, getting
// up, laid on the snow by a ground solver that bounces); seated on a chair, a bench / car seat or astride a
// snowmobile; the skis on the feet or strapped to the back. Mode changes blend over 0.3 s (smoothstep) from a snapshot.
// The same constants, blend times, bone names and axis conventions: `--verify-poses` replays the JS reference
// timelines (tools/ref_poses.mjs) and compares every bone.
#pragma once
#include "player/idle_life.h"
#include "player/step_pose.h"
#include "player/snow_coat.h"
#include "player/ragdoll.h"
#include "core/math.h"
#include "engine/model.h"
#include "player/car_seat.h"
#include "player/outfits.h"
#include "player/ski_clips.h"
#include "player/three_math.h"
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {
class AssetManager;
class Renderer;
struct Camera;
namespace platform { class Platform; }
class Player;
class World;
enum class PlayerMode : uint8_t;

enum class RigMode : uint8_t { Idle, Walk, Ski, Fall, Sit };
enum class GrabType : uint8_t { None, Mute, Safety, Japan };

/// skier.js update(dt, st): the state a caller poses the rig with (NPCs leave most of it at the defaults)
struct RigState {
  RigMode mode = RigMode::Idle;
  double heading = 0, speed = 0, crouch = 0, lean = 0;
  bool hasEdge = false; double edge = 0;          // (st.edge undefined: lean * 0.6)
  bool tuck = false;
  double plow = 0, skid = 0;
  double rattle = 0;   // 0 .. 1: boughs beating at you: the body shakes
  bool hasNormal = false; three::V3 normal{0, 1, 0};
  bool air = false;
  double flip = 0;
  bool hasFlipHeading = false; double flipHeading = 0;
  double grab = 0; GrabType grabType = GrabType::None;
  double spinVel = 0, charge = 0;
  bool ownSeat = false;                           // (on a bus or train seat, seen through your own eyes) sitting still and upright: no leaning, nodding or looking about by itself
  bool fpBody = false;                            // (first person) your own whole body is what you see: its arms and poles too, only the head left out
  double tow = 0;                                 // (0 .. 1) on a button lift: the seat plate behind the thighs (SkierRig::towLayer)
  bool hasFall = false;
  struct Fall { double ball = 0, getUp = 0, pitch = 0, roll = 0; } fall;
  int fallSide = 1;
  bool hasFallHeading = false; double fallHeading = 0;
  bool fallAir = false;
  double fallT = 0, flail = 0;
  double lookYaw = 0, lookPitch = 0;
  bool faces = false; double drift = 0;          // (on foot) heading is where you look, wherever you go: first person; the way you go from there (+: to the right)
  bool hasSeat = false; three::V3 seat{0};
  /// a bench / a chair / a car or train seat (seating.js): along the facing from the seat point (m); NaN = none
  bool hasBench = false;
  struct Bench { double back = std::nan(""), front = std::nan(""), floorY = std::nan(""), recline = 0; bool legsOut = false; int wall = 0; bool hangs = false; } bench;   // (hangs: a lift's cabin, the ground outside is not its floor)
  void cabinBench(double floorY) { hasBench = true; bench = Bench(); bench.back = -0.16; bench.front = 0.24; bench.floorY = floorY; bench.hangs = true; }
    // (wall: a carriage's side right beside you, -1 left, 1 right: that arm and leg close in)
  /// astride a snowmobile (snowmobile.js): seat-relative grip / foot (x left, y up, z forward), steering column
  bool hasSled = false;
  struct Sled { three::V3 grip{0}, foot{0}; double pivot = 0, turn = 0, steer = 0; three::V3 up{0, 1, 0}; } sled;   // (up: the machine lies along the slope and you with it)
  bool carry = false;
  double airY = 0;
  /// (native) a jump on foot with its own body language (player/foot_jump.cpp) layered over the walk / stand: the
  /// anticipation crouch before the take-off (0 .. 1), then the push-off, the air, the fall and the landing from airY.
  /// Off: the web game's jump (the walk carries on in the air): --verify-poses' timelines
  bool footJump = false;
  double footWind = 0;
  bool dangle = false; // (native) seated with nothing under the feet: a chairlift, the skis on (poseSitLive)
  double barGrip[2]{-0.31, 0.39};   // (where along it, metres right of the middle of the seat: between its pads)
  double bar = 0;      // (0 .. 1) on a chairlift: its safety bar is down, the hands on it
  /// (native) the body as the ragdoll has it (player/ragdoll): the crash poses are not used
  bool doll = false; DollPose dollPose;
  /// a ski lying in the snow (its binding opened): where, whatever the rest of the gear does
  bool skiLies[2] = {false, false}; three::V3 skiLiesP[2]{}; three::V3 skiLiesF[2]{}, skiLiesU[2]{};
  /// skis and poles stood in a tube on a cabin's door (0 .. 1: from the back into it): its bottom, its axis, the way out from the cabin
  /// (0 on the back, 0.4 upright in the hand, 1 in the tube: SkierRig::rackLayer), which hand has them (1: the right one)
  double rack = 0; three::V3 rackAt{0}, rackUp{0, 1, 0}, rackOut{1, 0, 0}; int rackHand = 1;
  bool wave = false;   // (native) standing and waving (body_polish.cpp)
  /// taking the skis off or stepping into them (0 .. 1, below 0: neither): SkierRig::changeLayer
  double change = -1; bool changeOff = true;
  /// (0 .. 1) the left hand reaching back for a button lift's stick, and the place on it
  double reach = 0; three::V3 reachP{0}, reachDn{0, -1, 0};
  double drawn = 0;        // (0 .. 1: that stick drawn down in front, its plate in between the legs)
  StepPose step;           // (stepping into a cabin or out of it: SkierRig::stepLayer)
  bool ease = false;       // (a seat one sits down on and gets up from for real: a lift's; SkierRig::easeSeat)
  bool polesOne = false;   // (both poles in the right hand, the left one free for it)
  int fp = -1;   // -1: undefined (NPCs), 0 / 1 (the player)
};

/// Per character model: the skeleton, its measurements (skier.js BODY_CACHE + the constructor's rest-pose values) and
/// the clips. Shared by every rig of that character.
struct RigModel {
  std::shared_ptr<Model> body;
  std::string name;
  std::vector<int> bones;                     // three's allBones: the skin's joints in traversal order
  std::vector<std::vector<int>> below;        // per node: itself and every node under it
  mutable std::shared_ptr<void> gloves;       // (player/stick_glove.h: the sculpted gloves in this character's colour)
  std::vector<uint8_t> coatRegion;            // per joint of the skin: the body part (B) it belongs to (player/snow_coat.h)
  int skinPrim = -1, skinMesh = -1;           // the skinned primitive the measurements read
  enum B { hips, spine0, spine1, spine2, neck, head, lSh, rSh, lArm, lFore, lHand, rArm, rFore, rHand, lUp, lLeg, lFoot, rUp, rLeg, rFoot, NB };
  int b[NB];
  // rest-pose measurements (root at the origin, unrotated)
  three::V3 hipRest{0};
  double ankleH = 0, hipDrop = 0, hipHalfW = 0.17, legLen = 0, thighLen = 0, shinLen = 0, shoulderW = 0, armLen = 0, hipWidth = 0;
  double crotch = 0.17;   // (how far under the hip joints the trousers' legs meet)
  double thighBack = 0.10;   // (how thick the trousers are behind the thigh's bone, half way down it)
  double upLegDrop = 0, footFwd = 0, armRaise = 0, postureFix = 0, backDepth = 0.2, seatDepth = 0.2;
  three::Q footRest[2], footRestInv[2];
  int toe[2] = {-1, -1};   // (our own people's toe joints: a boot bends over the ball of the foot as it pushes off)
  struct Hand { bool ok = false; three::V3 dir{0}, normal{0}; } hand[2];
  /// the finger and thumb joints of a hand and how each is turned when the hand is shut round a pole (its own local turn)
  struct Finger { int node; three::Q open, shut; };
  std::vector<Finger> fingers[2];
  three::V3 eyeOffset{0, 0.08, 0.07};
  // clips (skier.js setupClips): idle, walk, run
  struct Clip { AnimClip clip; std::vector<int> node; double speed = 0; bool ok = false; };
  Clip clips[4];   // (idle, walk, run; 3: the animator's walk, the poles in the hands)
  Clip jump;       // (the jump on foot, when the character's clips have one: played by foot_jump.cpp)
  // (the walk / run clip's arms set right, per side (l, r): a rotation (axis * angle, the model's space) of the upper arm.
  // The auto-rigger fitted the clips to each model's own bind pose, and where that was no clean T-pose the arms walk
  // held out to the sides, or in front of the body)
  three::Q headRest{1, 0, 0, 0}, headRestInv{1, 0, 0, 0};   // (the head as the model was made, looking straight ahead)
  double madeLook = 0;   // (how far that face looks up: a head modelled bent down, radians)
  three::V3 clipArms[4][2] = {}, clipFores[4][2] = {};   // (the upper arm; then the forearm)
  bool hasClips = false;
  /// the hand-animated clips (player/ski_clips.h) on this character: skiBase[k] = its rest pose with the limbs laid on
  /// the reference pose's directions (a clip's turn D goes on top: world = D * skiBase); the walk / run clips become
  /// the mixer's (clips[1], clips[2])
  std::shared_ptr<const SkiClips> ski;
  three::Q skiBase[NB];
  void bindSkiClips(std::shared_ptr<const SkiClips> set);
  /// (skier.js measureCarry / measureHips / measureHand need the skinned vertices: keepCpu at load)
  bool build(std::shared_ptr<Model> body, const Model* anims, const std::function<double(double, double, double)>& ground,
             const std::function<double()>& random = nullptr);
};

/// The ski / pole models oriented like skier.js makeSki (fileFrameSki) / makePole (fitModel, grip at the origin).
struct RigGear {
  std::shared_ptr<Model> ski, pole;
  glm::dmat4 skiFit{1}, poleFit{1};   // model -> the ski's / pole's own frame (node globals included for the ski)
  void build(std::shared_ptr<Model> ski, std::shared_ptr<Model> pole);
};

class SkierRig {
public:
  SnowCoat coat;   // (the snow on the clothes: written with the pose)
  using Ground = std::function<double(double x, double z, double yHint)>;
  SkierRig() = default;
  /// (skier.js constructor) a rig of `model` with `gear` (skis: may be null; poles: may be null)
  void init(std::shared_ptr<RigModel> model, std::shared_ptr<RigGear> gear, bool skis, bool poles, Ground ground);
  bool ready() const { return bool(M_); }
  void setGround(Ground g) { ground_ = std::move(g); }
  /// (--verify-poses) the constructor's random phases, as the JS reference sets them
  void setPhases(double gaitPhase, double gaitT, double idleT, double skT) { gait_.phase = gaitPhase; gait_.t = gaitT; idle_.t = idleT; sk_.t = skT; }
  const RigModel& model() const { return *M_; }

  // ---- skier.js API
  void update(double dt, const RigState& st);
  void startPolePlant(int side, const three::V3& fwd, const three::V3& right);
  void snapPose();
  void setCarry(bool c) { carry_ = c; }
  void setSkisVisible(bool v);
  void setHeadHidden(bool h) { headHidden_ = h; }
  bool headHidden() const { return headHidden_; }
  /// it has a neck to be cut at (writePose: Pose::cut)
  bool cutsHead() const { return M_ && M_->b[RigModel::neck] >= 0 && M_->b[RigModel::spine2] >= 0 && M_->body && !M_->body->skins.empty(); }
  bool dollOn() const { return hadDoll_; }
  bool armsFolded() const { return s_[size_t(M_->b[RigModel::lArm])].x < 0.5; }
  bool polesHidden = false;
  vec4 coatEdge{0};        // (engine/own_limbs.h coat)
  bool legsOnly = false;   // (your own eyes, on skis: engine/own_limbs.h)
  /// random source (Math.random): the verify mode feeds the JS sequence
  std::function<double()> random;
  /// AI skiers' seeded style (aistate.js makeStyle; null = the player's own stance)
  struct Style { double sway = 1, stance = 0, plantDur = 1, plantReach = 1, armF = 0, armU = 0, armO = 0; double race = 0; };   // (race, 0 .. 1: carves as deep as the animator made them, a racer's; the others ski on longer legs)
  bool hasStyle = false; Style style;
  three::V3 rootPos{0};        // the root (feet) position: set before update (poseFootClips moves it onto the ground)
  double rootHeading = 0;
  three::V3 bonePos(RigModel::B k) const { return wpos(M_->b[k]); }
  /// a closed hand (0 left) as it stands: the middle of what it holds, the way that runs through it to the thumb's end, the
  /// way the knuckles look
  bool fist(int i, three::V3& at, three::V3& along, three::V3& ahead) const;
  /// the left hand while it holds a button lift's stick or reaches for it: the middle of its fist and its frame (player/stick_glove.h)
  bool stickHand(three::V3& at, glm::dmat3& q) const;
  double shutHand(int i) const { return shut_[i]; }   // (0 open .. 1 closed)

  // ---- results
  three::V3 eyeStable{0};
  three::V3 eyeWorld() const;
  /// local TRS of bone / node i (three's bone.position / quaternion / scale)
  const three::V3& localT(int i) const { return t_[size_t(i)]; }
  const three::Q& localR(int i) const { return r_[size_t(i)]; }
  const three::V3& localScale(int i) const { return s_[size_t(i)]; }
  three::M4 worldMatrix(int i) const { return W(i); }
  /// where a ski (0 left, 1 right) is drawn this frame and the way it points; false: not on the feet
  bool skiAt(int i, three::V3& at, three::V3& fwd) const { if (!skiPosOk_) return false; at = skiPos_[i]; fwd = three::applyQ(V3(0, 0, 1), skiQ_[i]); return true; }
  /// the clips' playback (k: idle / walk / run): the mixer action's time and the blend weight (skier.js clips[k])
  double clipTime(int k) const { for (auto& a : actions_) if (a.clip == k) return a.time; return -1; }
  double clipWeight(int k) const { return clipW_[k]; }
  const char* modeName() const { static const char* n[] = {"foot", "move", "sit", "ski", "fall"}; return n[int(mode_)]; }
  double blendT() const { return blend_; }
  double clock() const { return time_; }   // (s posed so far)
  /// the joints as they stand now, for a ragdoll to take over (player/rig_doll.cpp)
  void readDoll(DollPose& o) const;
  struct GearObj { three::V3 p{0}; three::Q q{1, 0, 0, 0}; bool visible = true; };
  GearObj skis[2], poles[2];
  bool hasSkis() const { return hasSkis_; }
  bool hasPoles() const { return hasPoles_; }
  /// somebody of the world's own: stands about like a person (postures of his own, glances, cold hands)
  bool lively() const { return life_.on; }
  IdleLife& lifeForTest() { return life_; }
  void giveLife(uint32_t seed, IdleLife::Who who) { life_.begin(seed, who); gait_.t = life_.t; }
  bool gearVisible = true, bodyVisible = true;
  bool firstPerson() const { return fp_; }
  /// the pole plants' timers (0 .. 1 over the plant, 1: none; the first-person camera and hands follow them)
  double plantT(int i) const { return plant_[i].t; }
  /// where the seat plate of a button lift sits on this body: the middle of its disc, up against the seat of the trousers
  three::V3 plateSpot(const three::V3& fwd) const;
  /// ... and its stick, running up to the drum on the rope (world/drag_lifts): the point s metres up it, and its way down
  three::V3 stickSpot(const three::V3& fwd, const three::V3& normal, double s, three::V3& down) const;
  /// (first person) the point a flip turns the body about (the hips, 8 cm up; skier.js fpFlipC), valid once set
  three::V3 fpFlipC{0};
  bool hasFpFlipC = false;

  // ---- the root's rotation (a car seat: the whole body takes the car's pitch and roll, drive.js placeRig); update()
  // sets it back to the heading
  void setRootQuat(const three::Q& q);
  const three::Q& rootQuat() const { return rootQ_; }

  // ---- first person: the view model (skier.js buildFpView / updateFpView): the gloved hands holding their poles,
  // carried in the camera's frame. Per frame after the camera.
  struct FpViewState { bool skiing = false, air = false; double speed = 0, absorb = 0, brake = 0, rough = 0.5; double edge = 0, tuck = 0, charge = 0; bool foot = false; double down = 0; double aisle = 0, step = 0; double tow = 0; three::V3 stick{0}, stickDown{0, -1, 0}, fwd{0, 0, 1}; };   // (tow: on a button lift, one hand on its stick, the poles in the other; foot: on foot in first person: your hands swing; aisle: the same up the steps and along the aisle of a train or bus, how much of a walk it is (0..1), step: how far through your stride)
  struct FpHand { three::V3 p{0}, v{0}, d{0}, e{0}, ev{0}, dv{0}; bool init = false; three::V3 rootP{0}, cuffP{0}; three::Q rootQ{1, 0, 0, 0}, cuffQ{1, 0, 0, 0}; };
  struct FpView {
    bool built = false, visible = false, arms = true, poles = true, both = false;   // arms: the glove and sleeve are loaded; poles: in the fists
    double edge = 0, tuck = 0, air = 0, load = 0, foot = 0;           // (eased)
    three::V3 pos{0}; three::Q quat{1, 0, 0, 0};       // the group: the camera
    double t = 0, raise = 0; bool init = false;
    three::Q q{1, 0, 0, 0}; three::V3 e{0}, ev{0}, acc{0}, lag{0}, lagV{0}, w{0};
    FpHand hands[2];
  } fpView;
  /// show: (skier.js) the player in first person, skiing, poles loaded, not tumbling, skis on
  void updateFpView(double dt, const three::V3& camPos, const three::Q& camQ, const FpViewState& st, bool armsLoaded = true);

  // ---- sitting in a car (car_seat.cpp: carpeople.js / seatpose.js), after update() with the 'sit' pose
  /// carpeople.js leanBack: the spine back by rec about R (world: the figure's right), the neck and head levelling the eyes
  void leanBack(const three::V3& R, double rec, double neck, double head);
  /// carpeople.js underRoof: the head top kept under the car's roof (g: the car's frame, null: the rig's world is it);
  /// returns how far it is still over (m)
  double underRoof(const glm::dmat4* g, const CarTemplate* t, int seat, bool wheel);
  struct SeatLegsOpt { bool driver = false, hands = false, roof = true, hasFloor = false; double floor = 0; };
  /// carpeople.js seatLegs: the legs into the footwell, the heels on the car's floor (and the hands on the thighs)
  void seatLegs(const glm::dmat4* g, const CarTemplate* t, int seat, const SeatLegsOpt& o);
  enum class SeatedKind : uint8_t { Thighs, Lap, Crossed, Phone };
  /// seatpose.js poseSeated (the rig at the origin facing +z, its seat at the origin)
  void poseSeated(SeatedKind kind, double look, double rnd, int wall = 0);   // (wall: as RigState::Bench)
  /// after poseSeated: the bus's driver, hands on the wheel (c, tilt, rim in the seat's frame), the right foot on the pedal
  void poseAtWheel(const three::V3& c, double tilt, double rim, double steer);
  /// carpeople.js bakeOne + fill: one of the traffic's seated figures, posed at the origin (heading 0) after a 'sit'
  /// update there; carFig: where its seat point goes in the car (originAt, under the roof), its head top
  void poseCarFigure(const CarSeatRef& c);
  struct CarFig { three::V3 O{0}, hip{0}, chest{0}, eye{0}; bool hasChest = false; double top = 0; int key = -1; } carFig;
  /// fill(): where the posed figure's seat point goes on the seat c (car frame)
  three::V3 carFigureOrigin(const CarSeatRef& c) const;
  /// drive.js placeRig: you at the wheel (after update() seated at the seat point): the root turned with the car g, leant
  /// back, under the roof (the chase view), hands on the wheel at ten to two turning with it (steer: rad of the front
  /// wheels), the legs to the pedals. Returns your eyes in the car's frame (the cockpit camera: d.eyeRig).
  three::V3 placeDriver(const glm::dmat4& g, const CarTemplate& t, double steer, bool inside);
  /// at the helicopter's controls: the hips on its seat, a hand on the lever and one on the stick, the feet on the pedals
  void placePilot(const glm::dmat4& g, const glm::dvec3& hip, const glm::dvec3 (&at)[2], const glm::dvec3 (&along)[2], const glm::dvec3 (&ahead)[2], const glm::dvec3 (&ball)[2]);
  /// (hospitalroom.js bedArms) a patient lying in bed, after the fall pose: the trunk level on the mattress (`floor`: the
  /// fall pose's floor), the arms by the side, the legs straight along the bed; bedEye: the eyes over the pillow
  void bedPose(double floor);
  three::V3 bedEye{0}, bedBody{0};
  /// (carpeople.js) twoBone: the middle joint toward `pole`, the hand at `target` (world)
  void carTwoBone(int a, int b, int c, const three::V3& target, const three::V3& pole);
  /// the skinned mesh's vertex i as posed (world)
  three::V3 skinnedVertex(size_t i) const;
  size_t skinnedCount() const;
  /// (Dec 31 2026) a lamp on the front of the helmet: where it sits, the way the head looks, its crown (world)
  bool headLamp(three::V3& at, three::V3& ahead, three::V3& crown);
  /// the pose for drawing (model space floats: Pose::global / joints); body matrix = translate(rootPos) * rotY(heading)
  void writePose(Pose& out) const;
  /// one-shot effects (skierFX: 'land' | 'pole' | 'impact' | 'crash' | 'slide')
  struct Fx { int type; three::V3 p; double amount; };
  std::vector<Fx> fx;
  enum FxType { FxLand, FxPole, FxImpact, FxCrash, FxSlide };
  /// how the body holds itself, seen from the side: the head's look over the horizon, the trunk's lean forward (radians)
  void carriage(const three::V3& fwd, double& look, double& lean) const;

private:
  using V3 = three::V3; using Q = three::Q; using M4 = three::M4;
  // scene graph
  M4 W(int i) const;
  V3 wpos(int i) const { return V3(W(i)[3]); }
  Q wquat(int i) const { return three::decomposeQ(W(i)); }
  void touch(int i) const;
  void setLocalR(int i, const Q& q) { r_[size_t(i)] = q; touch(i); }
  void setLocalT(int i, const V3& p) { t_[size_t(i)] = p; touch(i); }
  void setWorldQuat(int bone, const Q& q);
  void rotateWorld(int bone, const V3& axis, double angle);
  V3 worldToLocal(int node, const V3& p) const { return V3(glm::inverse(W(node)) * glm::dvec4(p, 1)); }
  void setWorldPos(int bone, const V3& p) { setLocalT(bone, worldToLocal(M_->body->nodes[size_t(bone)].parent, p)); }
  void setRoot(const V3& p, double heading);
  void aimBone(int bone, const V3& from, const V3& to, const V3& pivot);
  void solveTwoBone(int a, int b, int c, const V3& target, const V3& pole);
  double ground(double x, double z, double y) const { return ground_(x, z, y); }

  /// on foot: the chest up, the eyes to the way ahead (a walker's head hung on its chest: the user, Dec 26 2026)
  void walkTall(double dt, const V3& fwd, const V3& right, double run);
  double tallLook_ = 0, tallLean_ = 0; bool tallOn_ = false;
  void resetPose();
  void poseFootClips(double dt, const RigState& st);
  void poseFootClassic(double dt, const RigState& st, const V3& fwd, const V3& right);
  void poseSit(double dt, const RigState& st, const V3& fwd, const V3& right);
  void poseSled(double dt, const RigState& st, const V3& fwd, const V3& right);
  void poseBench(double dt, const RigState& st, const V3& fwd, const V3& right);
  void poseSki(double dt, const RigState& st, const V3& fwd, const V3& right);
  void poseFall(double dt, const RigState& st, const V3& fwd, const V3& right);
  void poseDoll(const RigState& st);
  bool hadDoll_ = false;
  double upT_ = 1;                                     // (getting up out of the ragdoll's last pose: 0 .. 1)
  struct WorldSnap { std::vector<Q> q; V3 hips{0}; } wsnap_;
  struct Ease { std::vector<Q> q; V3 hips{0}, foot[2]{}, from{0}; double t = 1; bool down = true, was = false, fresh = false; } ease_;   // (down onto a lift's seat, up off it)
  void stepLayer(const RigState& st, const V3& fwd, const V3& right);
  void rackLayer(double dt, const RigState& st, const three::V3& fwd, const three::V3& right);   // (the skis off the back by hand, into the tube on a cabin's door)
  void easeSeat(double dt, const RigState& st, const V3& fwd, const V3& right);
  // (body_polish.cpp) what the body does between the animator's clips
  static constexpr V3 X_AXIS_{1, 0, 0};
  enum { WarmHands, Goggles, HandsOnHips, LookRound, Stamp, Wave };
  struct GestureS { int type = -1, last = -1; double t = 0, dur = 1, next = 3, w = 0; } ges_;
  double legUp_ = 0, seatPh_ = -1, runPh_ = 0;
  std::vector<three::Q> runR_; std::vector<three::V3> runT_;
  bool live() const;
  void gestureClock(double dt, double stand, bool wave);
  void gestureLayer(const V3& fwd, const V3& right);
  IdleLife life_;   // (everybody but the player: how they stand about, player/idle_life.cpp)
  void lifeLayer(const V3& fwd, const V3& right, double stand, bool handsFree);
  void straightLegs(double dt, double w, const V3& fwd);
  void runLive(double dt, double w, const RigState& st);
  void poseSitLive(double dt, const RigState& st, const V3& fwd, const V3& right);
  void raiseEyes(const V3& right, double nod);
  void seatWay(double t, bool chair, double v[8], double& yaw, double& nod) const;   // (how somebody sits just now: body_polish.cpp)
  void benchArmsLive(const RigState& st, const V3& fwd, const V3& right, double lean);
  void footJumpLayer(double dt, const RigState& st, const V3& fwd, const V3& right);   // (foot_jump.cpp)
  /// (ski_clips_rig.cpp) the animator's clips over poseSki's pose: the carve by its lean, the idle, the jump's phases,
  /// the 360; the skis and so the feet stay poseSki's (the terrain, the edges)
  struct SkiLayerIn { V3 sf{0, 0, 1}, sr{-1, 0, 0}; double h = 0, weight = 0, tuck = 0, plow = 0, aw = 0, charge = 0, spd = 0, tl = 9, nf = 0, inc = 0, spinVel = 0, legLean = 0, tuckA = 0, pop = 0, prep = 0; bool air = false; V3 pole[2]; };
  double mvPoleW_[2]{0, 0};   // (a move has the arm: the pole goes where the fist takes it, up in the air too)
  three::V3 clipPole_[2]{three::V3(0, -1, 0), three::V3(0, -1, 0)}; double clipPoleW_ = 0;   // (the poles as the clip's fists hold them)
  void skiClipLayer(const RigState& st, const SkiLayerIn& in);
  void towLayer(const RigState& st, const V3& fwd, const V3& right);
  const std::vector<uint8_t>& regions() const;
  void poseFootJump(double dt, const RigState& st, const V3& fwd, const V3& right);
  void placeFallen(double dt, const RigState& st);
  void flipBody(const RigState& st);
  void rotateBody(const Q& q, const V3& C, bool gear);
  Q skiQuat(const V3& fwd, const V3& n, double edge) const;
  void placeOnBack(const V3& fwd);
  void updateGear(double dt, const RigState& st, const V3& fwd, const V3& right);
  void relaxShoulders(double amount = 1);
  void fixPosture(const V3& right);
  void aimHand(int i, const V3& dir, const V3& palm, double w = 1);   // (w: how far from how it is now)
  void relaxHand(int i, const V3& palm, double curl = 0.12);
  void changeLayer(const RigState& st, const V3& fwd, const V3& right);
  void changeGear(const RigState& st, const V3& fwd, const V3& right);
  void reachLayer(const RigState& st, const V3& fwd, const V3& right);
  // (the skis coming off: a pole on a binding; the hands down at the skis and the poles laid to them (lay), the pair stood up at
  // your side (lift), round the arm onto the back (round); where the poles are as part of that bundle)
  struct Change { bool on = false; double pole[2]{0, 0}, press[2]{0, 0}, front = 0, lay = 0, lift = 0, round = 0; V3 ankle[2]; GearObj with[2]; } chg_;   // (front: both poles upright before you, on their way to the snow or from it)
  void settlePoles(double dt, const RigState& st, const V3& fwd, const V3& right);   // (the poles sit in the fists that hold them, turn only as fast as a wrist does, and pass beside the body)
  struct PoleShow { int own = -1; V3 d{0, -1, 0}, p0{0}; Q q0{1, 0, 0, 0}; double t = 1, h = 0; } poleShow_[2];   // (whose hand it is in: 0 left, 1 right, 2 on the back; the way it points, in the body's frame; on its way from one hand to the other)
  V3 poleHips_{0};
  double headWas_ = 0, turnR_ = 0, turnW_ = 0, turnPh_ = 0;   // (turning on the spot on skis: the heading a tick ago, rad/s, how much, the steps' clock)
  bool headOk_ = false;
  void shutHands(double dt, const RigState& st);   // (the fingers round what the hand holds: a pole, a lift's stick, its safety bar)
  double shut_[2]{0, 0};
  bool onStick_ = false;   // (on a button lift, or reaching for its stick)
  void pushFx(int type, const V3& p, double amount) { if (fx.size() < 24) fx.push_back({type, p, amount}); }
  double rnd() { return random ? random() : rnd01(); }
  double rnd01();

  std::shared_ptr<RigModel> M_;
  std::shared_ptr<RigGear> G_;
  Ground ground_;
  bool hasSkis_ = false, hasPoles_ = false;
  // the skeleton (locals) and its lazily updated world matrices
  std::vector<V3> t_, s_;
  std::vector<Q> r_;
  mutable std::vector<M4> W_;
  mutable std::vector<uint8_t> dirty_;
  M4 rootM_{1};
  Q rootQ_{1, 0, 0, 0};
  std::vector<V3> headTop_;   // (carpeople.js headTopOf: the crown's points in the head bone's frame, once per rig)
  bool headTopDone_ = false;
  three::V3 lampAt_{0, 0.17, 0.12};   // (headLamp: over the head's joint, in the head's own axes)
  bool lampDone_ = false;
  // skier.js state
  enum class Mode : uint8_t { Foot, Move, Sit, Ski, Fall } mode_ = Mode::Foot, prevMode_ = Mode::Foot;
  double blend_ = 1;
  struct Snap { Q q; V3 p; };
  std::vector<Snap> snapshot_;
  struct Plant { double t = 1; V3 tip{0}; bool rel = false; } plant_[2];
  bool headHidden_ = false, carry_ = false, fp_ = false, fpGearHidden_ = false, benchGearHidden_ = false, snapNext_ = false;
  double time_ = 0;
  int frame_ = 0;
  Q skiQ_[2];
  V3 skiPos_[2];
  bool skiPosOk_ = false;
  struct { Q q; V3 p; bool valid = false; } hipsBase_;
  double fallLift_ = 0, fallLiftV_ = 0, airW_ = 0;
  double flail_ = 0; bool fallFresh_ = true;   // (poseFall: the flailing, eased)
  struct { double phase = 0, move = 0, run = 0, t = 0; bool own = false, back = false, round = false; double legs = 0, turn = 0, stepUp = 0; } gait_;
  struct { double w = 0, side = 1, t = 5; } idle_;
  struct ArmS { double F = 0.26, U = -0.36, O = 0.2, vF = 0, vU = 0, vO = 0; } armS_[2];
  struct Sk {
    double inc = 0, incV = 0, trans = 0, ab = 0, abv = 0, abVy = 0, pushC = 0, pushR = 0, low = 0, airP = 0, nx = 0, nz = 0, nInit = 0, jwS = 0, rS = 0.9, rV = 0, pwS[2]{0, 0}, cr = 0.2, tk = 0, plow = 0, skid = 0, twist = 0, y = 0, vy = 0, o = 0, ov = 0;
    double chg = 0, popT = 9, popS = 0, airT = 0, prep = 0, t = 0, spd = 0;
    bool wasAir = false, init = false, armInit = false;
    int frame = -10;
    // the clip layer (skiClipLayer): the carve's lean and way out, the jump clip's clock, the landing, the spin
    double cu = 0, cOut = 0, cJt = 0, cLand = 9, cLandW = 0, cSpin = 0, cSpinDir = 1, cIdleT = 0, cAirMax = 0, cW = 0, cIncUp = 0, cVar = 1, cVarT = 1, mvT = 0, mvDur = 1, mvSide = 1, mvAmp = 1, mvNext = 1.5, mvCool = 0, pushW = 0, pushPh = 0; int cSideWas = 0, mvType = -1; double cIncUp2 = 0, cHold = 0;
    bool cWasAir = false;
    three::V3 jArm[2]{}, jArmV[2]{}; bool jInit = false;   // (the arms of a jump: forward, up, out from the shoulder, in arm lengths)
  } sk_;
  V3 torsoF_{0, 0, 1}, torsoR_{-1, 0, 0};
  V3 poleDir_[2] = {V3(0, -1, 0), V3(0, -1, 0)};
  bool poleDirOk_ = false;
  V3 poleTip_[2]{}, poleTipV_[2]{}; bool poleTipOk_ = false;   // (a fall: the tips hang and drag from limp hands)
  // the mixer (three's AnimationMixer, as skier.js drives it)
  struct Binding { int node; int path; double buf[5][4]; double cum = 0; };   // buf: incoming, accu0, accu1, orig, work
  struct Action { int clip; double time = 0, timeScale = 1, weight = 0; std::vector<int> bind; };
  std::vector<Binding> bindings_;
  std::vector<Action> actions_;
  double clipW_[4] = {0, 1, 0, 0};
  // the jump on foot (foot_jump.cpp): the layer's weight, the phases' clocks, springs on the limbs
  struct FootJumpS {
    double w = 0, airT = 0, landT = -1, peak = 0, landH = 0, run = 0, lead = 1, prevY = 0, vy = 0, wind = 0, hold = 0.2, strideD = 0;
    bool wasAir = false, init = false;
    double crouch = 0, crouchV = 0, tuck = 0, tuckV = 0, prep = 0, prepV = 0, point = 0, pointV = 0, pitch = 0, pitchV = 0;
    V3 arm[2], armV[2];
    std::vector<Q> baseR; std::vector<V3> baseT;
  } fj_;
  double trunkBottom() const;
  double bedBack_ = std::nan("");
  int accuIndex_ = 0;
  bool mixerOk_ = false;
  void setupMixer();
  void mixerUpdate(double dt);
  unsigned rngState_ = 0x9e3779b9u;
  friend struct RigModel;
};

/// The player's body (game.cpp's): a SkierRig of your character, fed from Player exactly as player.js does, plus the
/// outfits (outfits.js baked looks) and the skis / poles models.
class PlayerSkier {
public:
  bool load(AssetManager& assets, const std::string& colour = "red", const std::string& skiModel = "ski_rental");
  void update(double dt, Player& p, World& world);
  /// (interior.js poseMannequin) your skier on the ski shop's OUTFITS podium: standing relaxed at `pos` (the podium's
  /// top), turned to `heading`, no skis, no poles; instead of update() while you walk the shop
  /// the snow on your clothes; sheltered: indoors or in a cabin (it melts off); coatHeld: (tests) left as set
  void updateCoat(double dt, Player& p, World& world);
  bool sheltered = false, coatHeld = false;
  void updateStanding(double dt, const dvec3& pos, double heading, World& world);
  /// the garment zones the outfits can recolour on this model ("jacket jacketAccent trousers ... lens")
  std::string zones() const;
  /// first person on skis: the gloves-and-poles view model rides on the camera (player.js after the camera:
  /// rig.updateFpView with fpViewState); loads the arm the first time
  void updateFpView(double dt, const Camera& cam, const Player& p, gfx::Device& dev, AssetManager& assets);
  void submit(Renderer& r, bool hideBody) const;
  struct { double on = 0, step = 0; } aisle;   // (on your way in or out of a train or bus, with your own eyes: FpViewState::aisle, step)
  /// the arms of the first person, before you need them (they took a moment to load as you first set off)
  void readyHands(gfx::Device& dev, AssetManager& assets);
  std::shared_ptr<Model> wornBody() const { return dressed_; }   // (your body in the clothes you put on; none: as it comes)
  /// (drive.js placeRig) you at the wheel of your car: set by the game every frame while you drive (on = false when
  /// out); the rig is posed in the seat after its update, its eyes (in the car's frame) come back in eyeRig
  /// at the helicopter's controls, seen through your own eyes (game/heli_cockpit): your arms, lap and legs
  /// (shown: seen from outside through its panes instead, your whole figure in that seat)
  struct PilotSeat { bool on = false, shown = false; glm::dmat4 g{1}; std::shared_ptr<CabinShape> cabin; glm::dvec3 hip{0}, at[2] = {{0, 0, 0}, {0, 0, 0}}, along[2] = {{0, 1, 0}, {0, 1, 0}}, ahead[2] = {{0, 0, 1}, {0, 0, 1}}, ball[2] = {{0, 0, 0}, {0, 0, 0}}; } pilot;
  struct CarSeat { bool on = false, inside = false, passenger = false; glm::dmat4 g{1}; CarTemplate t; double steer = 0, wheel = 0; int seat = 1; } car;   // (steer: the front wheels; wheel: the steering wheel itself)
  bool eyeRigOk = false;
  three::V3 eyeRig{0};
  bool loaded() const { return rig.ready(); }
  /// (hospitalroom.js poseBody) lying in a hospital bed: set by the game every frame while you rest
  struct Bed { bool on = false, hideHead = true, hideBody = false; double floor = 0; } bed;   // (hideBody: through your own eyes you lie under the blanket)
  /// (presentation/cinecam.js lockRig / poseRig) a race cinematic (the podium, a replay) owns the rig: posed where and
  /// how it says instead of from the Player (dtScale: the replay's playback rate; ground: the podium's blocks under the
  /// feet, unset = the world's)
  struct Cine { bool on = false, visible = true, skis = true, snap = false; RigState st; three::V3 pos{0}; double dtScale = 1; SkierRig::Ground ground; } cine;
  bool forceThird = false;   // (a race's intro: the racer is on show, never the first-person body)
  StepPose step;                  // (into a cabin and out of it)
  double glance = 0, squat = 0;   // (getting on a chairlift: the look back, the knees)
  double reach = 0, drawn = 0; dvec3 reachP{0}, reachDn{0, -1, 0}; bool polesOne = false;   // (the left hand back to a button lift's stick, and the place on it)
  bool seatBodyHidden = false;   // (a chair whose eye sits within your own jacket, the ward's: only your shadow is drawn)
  bool seatHeadHidden = false;   // (a bus / train seat view: your own seated body below the eye, the head folded away)
  double chairGrip[2]{-0.31, 0.39};
  double chairBar = 0;      // (native) how far down the chair's safety bar is (0 .. 1)
  bool onChair = false;     // (native) on a chairlift: the legs hang (RigState::dangle)
  double trainSeat = 0;   // (on a seat in a train or a bus: how high it is over the floor; 0 anywhere else)
  int trainWall = 0;   // (its side wall right beside you: RigState::Bench::wall)
  double rack = 0; dvec3 rackAt{0}, rackUp{0, 1, 0}, rackOut{1, 0, 0}; int rackHand = 1;   // (in a gondola: your skis in a tube on the cabin's door, RigState::rack)
  bool skisInRide = true;   // riding: skis on the feet (a chairlift) or in the cabin's outside rack (a gondola: hidden)
  /// (outfits.js) the shop's garments: jacket base / accent, trousers base / accent, helmet, lens (sRGB 0..1, a = 0:
  /// the original piece). Baked once into the albedo (UV space, like the JS bake), the texture's shading kept.
  void applyOutfit(gfx::Device& dev, const vec4& jacket, const vec4& trousers, const vec4& helmet);
  /// outfits.js applyOutfit(rig, charId, getEquipped(...)): the equipped item ids per slot ("" = the original)
  /// (now: waits for it, behind a loading screen; else what you wore stays on until the new look is ready)
  void applyOutfitIds(gfx::Device& dev, const std::string& jacket, const std::string& trousers, const std::string& helmet, const std::string& lens, bool now = true);
  void changeClothes();   // (every frame: the new look on, once it is ready)
  /// (showcase.js) the skier select's skier: the athletic ski stance on its skis, looking about, no poles
  bool showcase = false;
  int generation() const { return gen_; }
  bool dressed() const { return bool(dressed_); }
  bool polesVisible() const { return rig.hasPoles() && rig.poles[0].visible && rig.gearVisible; }
  SkierRig rig;
  RigState state;
  /// (snowmobile.js) the seat's shape while astride one; set by the game
  bool sled = false;
  RigState::Sled sledShape{three::V3(0.4, 0.67, 0.49), three::V3(0.33, -0.21, 0.27), 0.46, 0.2, 0};   // (snowmobile.js RIDER)
private:
  std::shared_ptr<RigModel> model_;
  bool woman_ = false;   // (which of the two characters: her jacket is the shorter one)
  std::shared_ptr<RigGear> gear_;
  std::shared_ptr<Model> dressed_;
  const Model& ownView(const Model& whole) const;
  mutable std::shared_ptr<Model> ownView_;   // (the body through your own eyes, of which model, in which look)
  mutable const Model* ownOf_ = nullptr;
  mutable std::string ownGen_;
  std::vector<gfx::Texture> outfitTex_;
  std::string lookKey_, wornKey_;   // (the look asked for, the one that is on)
  std::shared_ptr<class DressJob> dressing_;
  gfx::Device* dev_ = nullptr;
  double showT_ = 0;
  Pose pose_;
  mutable double dumpT_ = 0;   // (debug: game/pageexport.h)
  int gen_ = 0;
  double grabVis_ = 0, spinVis_ = 0;
  int lastTeleport_ = -1;
  int carFrames_ = 0;                  // (drive.js rigFrames: hidden until posed seated)
  OutfitLook look_;
  std::shared_ptr<class FpHands> fpHands_;
  bool fpTow_ = false;    // (first person on a button lift: your own whole body)
  bool fpArms_ = false;   // (... its arms drawn by FpHands::arms; the body's own folded away)
  mutable Pose armless_;
  const Pose& armless() const;
  bool fpFoot_ = false;   // (first person on foot, looking ahead: only your shadow is drawn)
  bool footEyes_ = false, footBody_ = false;   // (first person on foot; looking down, so that your own body is there)
  double fpBack_ = 0, towW_ = 0;
  std::string fpColourKey_;
};

/// Rig models / gear shared by every rig of a character (loaded once: keepCpu for the measurements).
/// charId: skier_red ... (file / anims default to <charId>_rigged / <charId>_anims; anims "" = no clips: fan_*)
std::shared_ptr<RigModel> rigModel(AssetManager& assets, const std::string& charId, const SkierRig::Ground& ground,
                                   const std::string& file = std::string(), const std::string& anims = std::string("-"));
/// The same for a worker beside the game (engine/beside.h): made anew, kept nowhere. The hand-animated clips have to be there already
std::shared_ptr<RigModel> rigModelApart(AssetManager& assets, const std::string& charId, const std::string& file);
std::shared_ptr<RigGear> rigGear(AssetManager& assets, const std::string& skiModel, bool poles);

/// `ski_legacy --verify-poses [ref.json]`: replays the JS reference timelines and compares bone by bone.
int verifyPoses(AssetManager& assets, const std::string& refPath);
/// `ski_legacy --rig-shots out.png`: the characters posed on their own (out_<what>.png), for checking by eye.
int rigShots(platform::Platform& plat, gfx::Device& dev, Renderer& renderer, AssetManager& assets, const std::string& png);

} // namespace sl
