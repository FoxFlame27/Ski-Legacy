// People: every person the game draws besides you, all built and animated like the JS does it — the skier rig
// (player/skier_rig.h, skier.js) on each character's own rigged Meshy model, one rig per person (its own skeleton,
// skinning and smoothing state; no shared poses):
//  - People: whatever the game systems put there each frame (the race field, the job people, the taxi's passengers,
//    the doctors, the other players): a Person says what it does (standing, walking, running,
//    skiing, the tuck, seated, lying), the rig poses it. A person keeps its rig from frame to frame (matched by
//    character and position), so the walk cycles, blends and springs run on as in the JS.
//  - Npcs (game/npcs.js): the resort's skiers carving down the pistes near you (S-turns along the piste lines, speed
//    from the slope, pole plants at each turn, fewer at night), the walkers in the village (to and from the gondola with
//    their skis on the back, the shop, the market, the trail map, the hotels, along the plaza's path ring), and the far
//    skiers all over the mountain (one instanced draw of small figures beyond 160 m), at the preset's densities
//    (quality.js npcs: skiers, walkers, animNear: the distance within which rigs are posed every frame).
//  - PeopleSim: the townsfolk on the plaza (townsfolk.js / peoplesim.js, game/townsfolk.cpp): the fan_* characters as
//    the web game's crowd people (fans.js: player/fans_rig, their own keyframed walk, stances, gestures, jacket colours,
//    LODs), coming and going between the hotels, the shop, the gondola, the market, the fire pit, the tree, the map.
#pragma once
#include "player/step_pose.h"
#include "player/body_solids.h"
#include "core/math.h"
#include "engine/model.h"
#include "engine/renderer.h"
#include "player/body_check.h"
#include "player/skier_rig.h"
#include <memory>
#include <string>
#include <vector>

namespace sl {
class DragLifts;
class AssetManager;
class Renderer;
class World;
class Scenery;
class FanKit;
struct Quality;

enum class PAnim : uint8_t { Idle, Walk, Run, Ski, Tuck, Sit, Lie, Wave, Count };

struct Person {
  int kind = 0;
  dvec3 pos{0};
  double yaw = 0;        // facing (atan2(dx, dz))
  PAnim anim = PAnim::Idle;
  double phase = 0;      // (legacy: cycles / seconds; the rig keeps its own clocks)
  float scale = 1;
  bool skis = false, pack = false;
  float lean = 0;        // skiing: into the turn (-1..1, + right, npcs.js s.lean)
  bool poles = false;    // carries poles (race bots)
  float rack = 0; int rackHand = 1; dvec3 rackAt{0}, rackUp{0, 1, 0}, rackOut{1, 0, 0};   // (with pack: the skis in a tube on a cabin's door, RigState::rack)
  double speed = -1;     // m/s (-1: from the motion)
  float cabin = 0;       // sat on the bench of a lift's cabin: its cushion over its floor, m
  StepPose step;         // (into a cabin, out of it: game/cabin_step.h)
  std::shared_ptr<Model> worn;   // (you yourself: your body in the clothes you put on)
  /// in a car (player/car_seat.h): Figure, one of the traffic's seated people (posed as carpeople.js bakes them, placed
  /// on its seat; pos: about there); Seated, sat at the seat point pos, the legs into the footwell (taxi.js / remote.js)
  CarSeatRef car;
};

/// One character for the rigs: its rig model (bones, measurements, clips) and the model drawn (the fans' textured
/// LOD only: their vertex-coloured stand-ins are separate primitives of the same mesh)
struct PeopleKind {
  std::string name;
  std::shared_ptr<RigModel> rig;
  std::shared_ptr<Model> draw;
  std::shared_ptr<Model> step;      // (our own people: their textured copy of a quarter of the triangles, for beyond 18 m)
  bool skier = false;
};

/// A posed rig and how it is drawn (shared by People, Npcs and PeopleSim).
struct RigInst {
  SkierRig rig;
  Pose pose;
  int kind = -1, gear = 0;
  double animAcc = 0;
  bool posed = false;
  // where the root stood when the pose was taken: the skis' and poles' transforms are in world space, so between poses
  // (the animation LOD: every 0.06-0.12 s) they move on with the body instead of staying behind on the snow
  three::V3 posedRoot{0};
  void pose_() { rig.writePose(pose); posed = true; posedRoot = rig.rootPos; if (BodyLog::on()) BodyLog::see(this, rig, pose); }
};
void drawRig(Renderer& r, const RigInst& R, const PeopleKind& K, const RigGear* gear, double scale, bool shadow, double dist = 0);

class People {
public:
  bool load(AssetManager& assets, World& world);
  int kind(const std::string& name) const;     // skier_red ... fan_man ... nurse (-1 if missing)
  /// the body of a player's own man or woman (skier_red, skier_blue), as they see themselves: the skiers on the slopes go
  /// by the same names, but are somebody else
  int own(const std::string& character);
  int kindCount() const { return int(kinds_.size()); }
  const std::string& kindName(int k) const { return kinds_[size_t(k)].name; }
  const PeopleKind& kindOf(int k) const { return kinds_[size_t(k)]; }
  std::vector<int> fanKinds, skierKinds;
  /// the ski racers in race suits, bibs and helmets: only fetched, beside the game, when somebody comes near a race
  std::vector<int> racerKinds;
  /// more people for the trains, buses and shops (Dec 30 2026, the user: "always the same people in the train ... all their
  /// faces should be different"): fetched beside the game right after the start
  std::vector<int> travellerKinds;
  void fetchTravellers(class Beside& beside);
  /// everybody who may sit in a train, a bus or a shop; order: a carriage's own (nobody twice before all have had their turn)
  std::vector<int> riders(uint32_t order, bool skiers = true) const;
  void fetchRacers(class Beside& beside);
  /// a racer with a start number on the bib (its cloth: material "number")
  static std::shared_ptr<PeopleKind> numbered(const PeopleKind& racer, const gfx::Texture& number);
  /// the townsfolk's characters as fans.js bakes them (player/fans_rig: PeopleSim draws them), FAN_MODELS order
  std::vector<std::shared_ptr<FanKit>> fanKits;
  void begin(double dt = 1.0 / 60) { list_.clear(); solid_.clear(); dt_ = dt; }
  void add(const Person& p) {
    list_.push_back(p);
    if (!me_.on || (p.anim != PAnim::Idle && p.anim != PAnim::Walk && p.anim != PAnim::Wave) || p.cabin > 0) return;
    const double dx = p.pos.x - me_.at.x, dz = p.pos.z - me_.at.z, l2 = dx * dx + dz * dz;
    if (l2 > 2.25 || std::fabs(p.pos.y - me_.at.y) > 1.5) return;
    solid_.push_back(p.pos);
    if (const double l = std::sqrt(l2); l < 0.72 && l > 1e-4) {   // (they lean out of your way as you squeeze past)
      const double k = (0.72 - l) * 0.55 / l;
      list_.back().pos.x += dx * k; list_.back().pos.z += dz * k;
    }
  }
  /// where you are, on your feet: those beside you make room, and stand in your way (game/people_bump.h)
  void me(bool on, const dvec3& at) { me_ = {on, at}; }
  const std::vector<dvec3>& solid() const { return solid_; }
  size_t count() const { return list_.size(); }
  std::vector<dvec3> solid_;
  struct Me { bool on = false; dvec3 at{0}; } me_;
  const std::vector<Person>& listed() const { return list_; }   // (debug shots: this frame's people)
  /// poses and draws the nearest `maxDraw` within `view` m (shadows within 40 m)
  void submit(Renderer& r, const dvec3& cam, int maxDraw = 48, double view = 220);
  size_t drawn() const { return drawn_; }
  double animNear = 90;      // (quality.js npcs.animNear)
  std::shared_ptr<RigGear> gear(int i) const { return gears_[size_t(i)]; }
  World* world() const { return world_; }
  size_t drawnExtra = 0;      // (Npcs / PeopleSim add theirs: the autotest's count)
private:
  struct Slot { RigInst R; dvec3 last{0}, move{0}; int seen = -100, gear = 0; double speed = 0; bool used = false; PAnim anim = PAnim::Idle; };
  AssetManager* assets_ = nullptr;
  bool racersAsked_ = false, travellersAsked_ = false;
  std::vector<PeopleKind> kinds_;
  std::vector<std::shared_ptr<RigGear>> gears_;   // rental / sport / pro skis with their poles (the fourth: rental again)
  std::vector<Person> list_;
  std::vector<std::unique_ptr<Slot>> slots_;
  World* world_ = nullptr;
  double dt_ = 1.0 / 60;
  int frame_ = 0;
  size_t drawn_ = 0;
};

/// npcs.js: the resort's skiers and walkers, and the far skiers.
class Npcs {
public:
  struct Path { std::vector<dvec2> p; };
  void init(People& people, gfx::Device& dev, World& world, const std::vector<std::vector<dvec2>>& pistes, const Quality& q);
  void update(double dt, const dvec3& playerPos, const dvec3& camPos, double dayFactor);
  void submit(Renderer& r, const dvec3& cam);
  bool off = false;            // (multiplayer: nobody but real players)
  size_t skiers() const { return skiers_.size(); }
  const auto& paths() const { return paths_; }
  size_t walkers() const { return walkers_.size(); }
  size_t drawn() const { return drawn_; }
  int maxSkiers = 1 << 30;
  /// people near a point (the player's soft bumps): positions
  void near(const dvec3& p, double r, std::vector<dvec3>& out) const;   // (the player's soft bumps: people_bump.h)
  /// (debug npcseq) the first skier from i on who is really skiing (none: i)
  size_t debugMoving(size_t i) const { for (size_t k = 0; k < skiers_.size(); k++) { const size_t q = (i + k) % skiers_.size(); if (!skiers_[q].rest && !skiers_[q].fall && skiers_[q].v > 4) return q; } return i; }
  /// (debug npcseq) skier i is knocked over
  void debugKnock(size_t i, const dvec3& dv) { if (i < skiers_.size() && !skiers_[i].fall) { skiers_[i].knock(dv, 1); fallen++; } }
  /// (debug npcshot) skier i on the pistes: where, which way; false past the last
  bool debugSkier(size_t i, dvec3& pos, double& heading) const { if (i >= skiers_.size()) return false; pos = skiers_[i].pos; heading = skiers_[i].heading; return true; }
private:
  struct Skier {
    std::unique_ptr<RigInst> R;
    int path = -1, gear = 0;
    double skid = 0, skidSide = 1;   // how far the skis are turned across the way they go
    double u = 0, v = 3, amp = 4, wave = 26, phase = 0, maxV = 7, heading = 0, lean = 0, lastTurn = 0;
    dvec3 pos{0}, vel{0};
    bool rest = false; double side = 0, face = 0;   // standing at the edge of the run
    double stay = 0;                                // (down at the lift: how long it has been standing there)
    double rate = 0, brake = 0, edge = 0;           // turning (rad/s), how hard it brakes 0..1, the edge set
    int fall = 0; double ft = 0, fspin = 0, fside = 1, cool = 0, nervous = 0;   // 0 skiing, 1 tumbling / sliding, 2 lying, 3 getting up
    double towK = 0;                                // (how far the hand has got to the lift's stick, 0..1)
    double low = 1e9;                               // (debug SKI_LEGACY_UPHILL: the lowest it has been since it last climbed)
    int drag = -1, plate = -1;                      // at a button lift: which one; its plate (-1: still queueing)
    void knock(const dvec3& dv, double spin);
    /// the fall as a ragdoll when it happens near you (player/ragdoll); 4: on foot to a ski that came off
    struct Doll { Ragdoll d; BodySolids b; double acc = 0; };
    std::unique_ptr<Doll> doll;
    dvec3 thrown{0}; bool fresh = false; double upT = 0;
    int hurt = 0; bool hung = false;                // (badly hurt: its number, lying there until the helicopter comes; in the harness on its rope. fall 5: helped up, standing)
  };
  bool hitByYou(Skier& s, const dvec3& player);
  Skier* hurtOne(int id) { for (Skier& s : skiers_) if (s.hurt == id) return &s; return nullptr; }
  int hurts_ = 0;
  void startDoll(Skier& s, const dvec3& player);
  void moveDoll(Skier& s, double dt);
  struct Walker {
    std::unique_ptr<RigInst> R;
    dvec3 pos{0};
    bool hasTarget = false;
    dvec2 target{0};
    std::vector<dvec2> route;
    double wait = 0, heading = 0, speed = 0, pace = 1.35;
    bool carry = false;
  };
  void moveSkier(Skier& s, double dt, const dvec3& player);
  void moveDrag(size_t i, double dt, const dvec3& player);   // queueing at a button lift, being pulled up
  int dragOf(int path) const;                                 // the button lift beside this run, or -1
public:
  DragLifts* drags = nullptr;
  /// (Dec 25 2026, the user: "make sure npcs have the same properties": the bots ski by the player's own rules: gravity
  /// along the slope, the edge's sideways pull setting how tight a turn may be at that speed, braking for the turn;
  /// they keep clear of each other, of you and of the trees, fall when they are hit, and get up again)
  const Scenery* scenery = nullptr;
  const SolidMap* solids = nullptr;
  dvec3 playerVel{0};
  bool playerSkis = false;
  struct Bump { bool on = false; dvec3 push{0}; double speed = 0; } bump;   // this frame: somebody and you ran into each other
  int fallen = 0, bumps = 0, hitTree = 0, hitSkier = 0; double worstLat = 0;   // (autotest)
  /// (Dec 31 2026, the user: "if you crash into someone above 100 km/h the other person should be taken by the helicopter")
  /// whom you hit that fast stays down, onHurt says who; game/bot_rescue flies in, helps them up and takes them along
  std::function<void(int id)> onHurt;
  bool lies(int id, dvec3& at, bool& down) { const Skier* s = hurtOne(id); if (!s) return false; at = s->pos; down = s->fall >= 2; return true; }
  void helpUp(int id);
  bool stands(int id) { const Skier* s = hurtOne(id); return s && s->fall == 5; }
  void hang(int id, const dvec3& seat, double yaw);
  void taken(int id);
  /// (debug: hurttest) skier i hit at v
  void debugHurt(size_t i, const dvec3& v) { if (i < skiers_.size()) { Skier& s = skiers_[i]; s.knock(v * 0.55, 3); s.hurt = ++hurts_; if (onHurt) onHurt(s.hurt); } }
  /// (debug shots) the walker ("gear": the skis on the back, "plain": none) or skier ("ski") nearest `ref`
  bool debugFind(const std::string& what, const dvec3& ref, double within, dvec3& pos, double& yaw) const {
    double bd = within; bool ok = false;
    if (what.rfind("idx", 0) == 0) {   // ("idx<n>": the n-th walker, whatever it does)
      const size_t n = size_t(std::atoi(what.c_str() + 3));
      if (n >= walkers_.size()) return false;
      pos = walkers_[n].pos; yaw = walkers_[n].heading;
      return true;
    }
    if (what == "ski") { for (const Skier& s : skiers_) { const double d = glm::distance(s.pos, ref); if (d < bd) { bd = d; pos = s.pos; yaw = s.heading; ok = true; } } }
    else for (const Walker& w : walkers_) { if (w.speed < 0.3 || w.carry != (what == "gear")) continue; const double d = glm::distance(w.pos, ref); if (d < bd) { bd = d; pos = w.pos; yaw = w.heading; ok = true; } }
    return ok;
  }
private:
  std::unique_ptr<RigInst> takeRig(int k, int& gear);
  void releaseRig(std::unique_ptr<RigInst> r);
  /// (room: at most so many at once; path / from .. to: on this run and between these metres of it only, e.g. somebody
  /// coming down behind you; pace: how fast they ski, 0: as people do)
  struct Where { int room = 5, path = -1; double from = 0, to = 0, pace = 0; };
  void spawnSkier(const dvec3& p, bool filling, const Where& w);
  /// how many skiers belong round here just now: most runs a few, some nearly empty, a few of them busy, and each of them
  /// fuller and emptier as the day goes on. mine: the run you are on (-1: none), at: how far down it
  int crowd(int mine) const;
  int runAt(const dvec3& p, double& at) const;
  double clock_ = 0, alone_ = 0;   // (seconds; how long you have had nobody near you)
  dvec3 fillAt_{1e9};   // (where the player was at the last update)
  std::vector<dvec2> route(const dvec2& from, const dvec2& to);
  void ensureWalkers(const dvec3& p);
  People* people_ = nullptr;
  World* world_ = nullptr;
  std::vector<std::vector<dvec2>> paths_;
  std::vector<std::vector<dvec2>> down_, farDown_;   // the pieces of each that go down: from point, to point
  static constexpr double CLIMB = 1.2;                // m a run may rise on its way down: a bump the speed carries them over
  double downEnd(int path, double u) const;
  std::vector<Skier> skiers_;
  std::vector<Walker> walkers_;
  std::vector<std::unique_ptr<RigInst>> pool_;
  double spawnTimer_ = 0, animNear_ = 90, logT_ = 0;
  int qSkiers_ = 10, qWalkers_ = 4;
  size_t drawn_ = 0;
  unsigned seed_ = 20261113;
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return double(seed_ >> 8) / double(1u << 24); }
  // far skiers (npcs.js FarSkiers): one instanced batch per jacket colour
  struct Far { int path = -1; double from = 0, to = 0, u = 0, v = 4, amp = 3, wave = 22, phase = 0, heading = 0; int colour = 0; };
  std::vector<Far> far_;
  std::vector<std::vector<dvec2>> farPaths_;
  std::vector<std::vector<vec3>> farY_;   // (the ground at each point: left edge, middle, right edge, asked for once)
  std::vector<std::shared_ptr<Model>> farModels_;
  std::vector<MatrixInstanceBatch> farBatches_;
  std::vector<std::vector<MatrixInstanceBatch::Inst>> farInst_;
  std::vector<uint32_t> farCap_;
  gfx::Device* dev_ = nullptr;
  double dayFactor_ = 1;
  dvec3 cam_{0};
  void spawnFar(Far& o, bool anywhere);
};

/// The townsfolk (world/townsfolk.js + peoplesim.js, drawn and posed as world/fans.js's crowd people: player/fans_rig):
/// the village's people come out of the hotels' doors, the ski shop and the gondola with something to do: skiers carry
/// their skis over the shoulder to the gondola (and back from it), others browse the market stalls, warm their hands at
/// the fire pit, stop at the Christmas tree for a photo (a phone), read the trail map and point out a run, look in the
/// shop's window, wait for the bus; a third come in twos and stop together, people standing
/// at the same place chat (turned to each other, the hands going); they walk the plaza's path ring at their own pace
/// (turning smoothly, slowing for the last metres, stepping round the people in front, the lamps, stalls and walls,
/// and you), fade in at a door and out where they go in. Fewer out at night. Simulated while the camera is within
/// 260 m of the plaza; drawn within 170 m (the three LODs at 18 / 50 m, cross-faded), no shadows (a soft contact shade
/// under each), posed less often further out. Knocked over by your car: thrown, tumbling, lying, getting up.
class PeopleSim {
public:
  class Shapes* shapes = nullptr;   // (for the phone in the hands of whoever looks at one)
  struct Place { double x, z; int kind; };
  PeopleSim();
  ~PeopleSim();
  PeopleSim(const PeopleSim&) = delete;
  PeopleSim& operator=(const PeopleSim&) = delete;
  void setKinds(const std::vector<int>& fans, const std::vector<int>& skiers) { fanKinds_ = fans; skierKinds_ = skiers; }
  /// the crowd characters (People::fanKits)
  void setKits(const std::vector<std::shared_ptr<FanKit>>& kits);
  /// n people (townsfolk.js: 56) on the plaza
  void init(World& world, const std::vector<std::vector<dvec2>>& pistes, int fans, int skiers);
  void update(double dt, const dvec3& cam, double night, const Scenery* scenery);
  /// (the townsfolk draw themselves: submit; nothing goes through People any more)
  void add(People&, const dvec3&) const {}
  /// poses (LODs, fades, the posing rate) and draws the people in view
  void submit(Renderer& r, const dvec3& cam);
  /// walking people step round the player (peoplesim.js PeopleSim.player)
  void setPlayer(const dvec3& p) { player_ = dvec2(p.x, p.z); hasPlayer_ = true; }
  /// what drives about in the village (the game fills it each frame): people step out of its way, and wait at the side
  /// until it is past (late: how soon they see it coming, 1 the traffic, less for you)
  struct Vehicle { double x, z, yaw, hw, hl, v, late = 1; };
  std::vector<Vehicle> vehicles;
  /// people near a point (peoplehits.js: knocked down by your car): index list
  void near(const dvec3& p, double r, std::vector<int>& out) const;
  /// knock person i (thrown along v, tumbling, lying a while, then getting up)
  void knock(int i, double vx, double vz);
  size_t count() const { return pos_.size(); }
  const dvec3& pos(int i) const { return pos_[size_t(i)]; }
  bool down(int i) const;
  /// (debug shots) the walking townsperson nearest `ref` within `within` (of the character `kit`, e.g. "fan_kid", or any when
  /// empty): its feet, heading, speed, index and character
  bool debugFind(const std::string& kit, const dvec3& ref, double within, dvec3& pos, double& yaw, double& v, int& idx, std::string& name) const;
  size_t drawn() const { return drawn_; }
  int knocked = 0;
private:
  struct Impl;
  std::unique_ptr<Impl> I_;
  std::vector<dvec3> pos_;          // (on stage: the feet; off stage: far away)
  std::vector<int> fanKinds_, skierKinds_;
  dvec2 player_{1e9};
  bool hasPlayer_ = false;
  size_t drawn_ = 0;
};

} // namespace sl
