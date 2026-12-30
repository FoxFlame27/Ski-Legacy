// POLICE, the PRISON (prison.js), getting hit by vehicles (vehiclehits.js) and knocking people over (peoplehits.js).
//   Noticed      somebody has to have seen it: the driver you hit, a passer-by, a patrol car. A patrol on its round (or
//                the car at the station) that sees you well over the limit gives you a moment to slow down first
//   Asked to     they come along the roads from out of sight; near you with a clear view they ask you over the loud-
//   stop         speaker to pull over: three times, twelve seconds. Going on counts as running away
//   The stop     you stand: the car pulls up a few metres behind you, the officer gets out, walks to your window (or up
//                to you on foot), greets, says what it is about. A small thing the first time stays a warning; else he
//                writes the ticket ($ by what you did), hands it over once it is paid, walks back and drives on. Getting
//                out of your car is no running off; driving off is
//   Chase        the WANTED level (1-5 stars) goes up with the time they have you in sight and with every patrol car
//                you hit; each level brings more cars (LEVELS). On foot one officer runs after you. At 3+ stars or 45 s
//                into it the helicopter, 72 m up with its searchlight; a road tunnel hides you from it
//   Escape       out of everybody's sight (their range, less by night and in snowfall; hills, houses and forest are
//                between you): SEARCHING after 2.5 s, escaped after the level's time (x 2.2 on foot)
//   Arrest       boxed in (two cars within 12 m for 10 s), stopped while fleeing, caught on foot: he turns you round,
//                the handcuffs click, then the cell: the fine is what you did plus running away ($8,000 at most), 45 s
//   Prison       the cell behind the bars; out when the time is up, or at the cell's door for bail. E at the station's
//                door visits it (the visitors' book: a local leaderboard of jail visits, arrests and fines)
//   Hits         a car / bus / patrol car into you on foot or on skis: under 35 km/h just knocked over (a bump),
//                35-45 km/h a strike (two: the rescue helicopter), 45+ km/h the rescue at once; your car into the
//                village's people: thrown along your line, they lie a while and get up; they call the police
// The officers: game/officer (player/officer_pose); how the cars drive: game/patrol_drive; the car: game/patrol_car
#pragma once
#include "game/people.h"
#include "game/interiors.h"
#include "game/officer.h"
#include "game/patrol_car.h"
#include "game/patrol_drive.h"
#include "game/window_view.h"
#include "game/play.h"
#include "game/vehicles.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace sl {
class Renderer;
class People;
class Shapes;
struct OtherBody;
class Interiors;
struct UiNav;

class Police {
public:
  Police(PlayCtx& c, Interiors& rooms, WindowView& win);
  void load(AssetManager& assets);
  // ---- triggers
  void callFor(const std::string& why, double kmh);          // a hit with your car at kmh closing speed
  void hitCop(int unit, double kmh);                          // your car into a patrol car
  bool wanted() const { return wanted_; }
  /// (trail map, police.js mapMarkers) the patrol cars while you are wanted, the helicopter while it is out
  struct MapMark { double x, z; bool heli, sees; };
  std::vector<MapMark> mapMarks() const;
  int stars() const { return wanted_ ? std::clamp(int(heat_), 1, 5) : 0; }
  bool fleeing() const { return fleeing_; }
  bool arrestedNow() const { return arrestT_ >= 0; }
  void clear(const char* why);                                // wanted cleared (escaped, fined, jailed)
  /// (multiplayer, the user's rule) riding in another player's car: `stars` their wanted level (0: not wanted, -1: not
  /// aboard, -2: their row unknown this frame). Aboard a wanted car you are wanted with them at their level (the
  /// WANTED box; their patrol cars chase the car, none of yours); out of it you stay wanted on your own, at that level,
  /// until you escape or are caught; still aboard when they get away, you got away with them.
  void passenger(int stars, const std::string& driver);
  bool passengerWanted() const { return rideMirror_; }
  /// (police.js chaseSnap / resume, multiplayer: the profile's 'wanted') a chase under way: heat, escape time, chase
  /// time, fleeing; false when not wanted. resume() carries one on at the next login.
  bool snapshot(double& heat, double& esc, double& t, bool& fleeing) const;
  void resume(double heat, double esc, double t, bool fleeing);
  void update(double dt);
  /// patrol cars as bodies for drive.js bash (kind 3) and for the player's collisions
  void others(std::vector<OtherBody>& out, const dvec3& near) const;
  void knockUnit(int id, double vx, double vz);
  void fillColliders(std::vector<Collider>& out) const;
  void addDraw(VehicleDraw& vd, const dvec3& cam) const;
  /// (multiplayer, police.js netFrame) your patrol cars for the other players: [x, y, z, yaw, v] each (8 at most)
  std::vector<std::array<double, 5>> mpCars() const;
  /// (net/vehicles.js updatePolice) another player's patrol car, drawn with the same model at pos (on the ground)
  void addDrawAt(VehicleDraw& vd, const dvec3& pos, double yaw, double dist) const;
  /// the patrol cars' number plates (police.js buildPoliceCar: setPlates(inst, C.t, policePlate())): the cars near the
  /// camera as poses for SceneFx::plates
  void carPoses(std::vector<CarPose>& out, const dvec3& cam) const;
  void draw(Renderer& r, const dvec3& cam);
  void addPeople(People& p, const dvec3& cam) const;
  void hud(Ui& ui, float u);
  bool interact(std::string& prompt, bool pressed);           // the station's door: visit; inside: leave
  // ---- the prison
  void jail(double seconds, const std::string& reason);
  bool jailed() const { return jailLeft_ > 0; }
  /// (the view this frame: what you look at inside the station)
  void setView(const dvec3& eye, const vec3& dir) { camPos_ = eye; camDir_ = dir; }
  /// going in (the fade, the windows' photographs): you stand still
  bool busy() const { return entering_; }
  /// (tests) in as a visitor
  void debugVisit() { if (!rooms_.inside() && !entering_) enterStation(false); }
  double jailLeft() const { return jailLeft_; }
  std::string objective() const;
  // ---- vehicle hits (vehiclehits.js) and people hits (peoplehits.js)
  struct Hit { bool pending = false; bool strike = false, rescue = false; int kmh = 0; std::string what; };
  void vehicleHits(double dt, const std::vector<Obb>& buses);
  void peopleHits(double dt);
  Hit takeHit() { Hit h = hit_; hit_ = Hit{}; return h; }
  int arrests() const;
  // (autotest)
  size_t units() const { size_t n = 0; for (const Unit& u : units_) n += !u.patrol; return n; }
  /// (debug, poltest) the nearest officer running after you on foot: his distance (-1: none), the fine's card up
  double footGap() const;
  bool fineAsked() const { return fineOpen_; }
  std::string status() const;
  /// you sit in your car at the roadside and their car stands behind you: until the ticket is paid
  bool stopScene() const { return wanted_ && pulled_ && !fleeing_ && c_.driving && lead_ >= 0 && size_t(lead_) < units_.size() && !units_[size_t(lead_)].front && yourSpeed() < 0.7; }
  bool heliUp() const { return heli_.on; }
  /// (Phase 7, audio) the nearest patrol car sounding its siren (on its way to you, in a chase; off at a stop) and the
  /// helicopter
  bool sirenNear(const dvec3& p, dvec3& out) const {
    double best = 1e18;
    for (const Unit& u : units_) if (wanted_ && u.siren) { double d = glm::length(u.car.pos - p); if (d < best) { best = d; out = u.car.pos; } }
    return best < 1e17;
  }
  /// the patrol cars and the officers on foot as boxes: the traffic waits behind one that stands on the road
  void boxes(std::vector<Obb>& out) const;
  void vehicles(std::vector<PeopleSim::Vehicle>& out) const;   // (people get out of the way of a patrol car)
  bool heliAt(dvec3& out) const { if (!heli_.on) return false; out = heli_.pos; return true; }
  void skipJail(double left) { if (jailLeft_ > left) jailLeft_ = left; }
private:
  /// what an officer is busy with
  enum class Duty : uint8_t { None, Stop, Run, Cuffs, Farewell, Back };
  struct Unit {
    PatrolCar car;
    std::unique_ptr<Officer> man;
    std::string plate;   // (police.js policePlate: a Swiss plate of its own for every patrol car built)
    int id = 0;
    bool leaving = false, patrol = false, siren = false, blue = false, sees = false;
    bool front = false, sided = false;    // (the stop: it came towards you, so it stands in front of you)
    bool gone = false;                    // (driven off out of sight)
    double flash = 0, ramT = 0, losT = 0;
    Duty duty = Duty::None;
    double dutyT = 0, runBest = 1e18;     // (runBest: the nearest he got to you, running after you)
    double backT = 0;                     // (how long he has been on his way back to the car)
    int goal = -1;                        // (a point of the road net: searching, on its round, driving off)
    double goalT = 0;
    double cutT = 0;   // (over the snow round a jam, for so long yet)
    int cuts = 0;
    double jamT = 0, jamX = 1e18, jamZ = 1e18;   // (how long it has been wanting to get on and has not, and from where)
  };
  // ---- the units
  void addUnit(const dvec3& p, double yaw, double v, bool patrol);
  void spawnUnit();
  void spawnPatrol();
  void ensureNet();
  int randomNode(const dvec3& p, double dMin, double dMax, const dvec3* away);
  void stepUnits(double dt);
  void drive(Unit& u, size_t i, int rank, double dt);
  void pullUp(Unit& u, double dt);
  void leave(Unit& u, double dt);
  void round(Unit& u, double dt);
  void blockers(const Unit& me, bool withYou, std::vector<Blocker>& out) const;
  void looks(double dt);
  void think(double dt);
  void helicopter(double dt, const dvec3& p, bool& seen);
  void to(Unit& u, const PatrolCar::Order& o, double dt, bool withYou);
  bool canSee(const Unit& u, const dvec3& p, double range) const;
  bool clearLine(const dvec3& a, const dvec3& b) const;
  bool witness(const dvec3& p) const;
  bool inView(const dvec3& p) const;    // (on your screen: nothing appears or vanishes there)
  void notice(double dt);
  bool offRoad() const;                 // (you, more than a verge away from any road)
  void sendRunner(Unit& u);
  dvec3 you() const;
  double yourYaw() const, yourSpeed() const;
  bool aboard() const { return c_.riding && !c_.sledding && !c_.driving; }   // (in a gondola, a bus, a train: nobody sees you; in your own car, on a snowmobile they do)
  bool besideYou(dvec3& at, double& half) const;              // (seated in your car / on your snowmobile: where he stands, how wide it is)
  void runner(Unit& u, double dt);
  void farewell(Unit& u, double dt);
  // ---- what you did
  struct Offence { std::string text; int fine = 0; bool minor = false; };
  std::vector<Offence> offences_;
  void offence(const std::string& why, double kmh);
  int fineTotal(int* extra = nullptr) const;
  int arrestFine() const { return std::min(8000, fineTotal() + 1500 + 500 * std::max(1, stars())); }
  // ---- the stop: the officer who comes over, and what he is doing
  enum class Talk : uint8_t { None, Coming, Greet, Reason, Warn, Write, Ask };
  Talk talk_ = Talk::None;
  int lead_ = -1;
  double talkT_ = 0;
  bool warnOnly_ = false;
  double warnedAt_ = -1e9;
  void stop(double dt);
  void next(Talk t) { talk_ = t; talkT_ = 0; }
  void paid(int fine);
  /// somebody says something: under the picture, and his lips and hands move with it
  void say(Unit* who, const std::string& text, double s);
  std::string sayText_, sayWho_;
  double sayAt_ = -100, sayS_ = 0;
  // ---- the arrest: he takes hold of you, turns you round, the handcuffs
  int cuffer_ = -1;
  double cuffT_ = -1, bannerT_ = -1, youYaw_ = 0;
  double armK_ = 0;
  bool cineOn_ = false;
  void arrestStep(double dt);
  void poseYou(double dt, bool cuffed);
  void poseYouEnd();
  void arrest(const char* how);
  void openFine();
  void ticketFrame(const UiNav& nav, double now);
  int ticketFocus_ = 0, ticketFrames_ = 0;
  double ticketAt_ = -1;
  vec4 ticketBtn_[2] = {vec4(0), vec4(0)};
  PlayCtx& c_;
  Interiors& rooms_;
  WindowView& win_;
  void enterStation(bool jailed);   // in behind the fade (the windows photographed on the way)
  std::shared_ptr<Model> outside_;  // the station outdoors as prisonoutside.js builds it (exported)
  bool entering_ = false;
  dvec3 camPos_{0};
  vec3 camDir_{0, 0, 1};
  std::shared_ptr<Model> car_, heliModel_, station_, house_;
  mat4 carFit_{1}, heliFit_{1}, stationFit_{1};
  bool car1_ = false;   // car_ is car1 (police.js car1Template), not the fallback model
  /// the patrol car's fit: car1 as the web game's car template fits it (Transport::policeFit), else measured here
  glm::dmat4 carFit() const;
  struct Hider { double x = 0, z = 0; int kind = 0; double by = 0, hw = 0, hd = 0; };
  mutable Hider hider_;   // (the log) what came between them and you last: 1 the ground, 2 a wood, 3 a building
  std::vector<Unit> units_;
  PatrolModel model_;
  OfficerProps props_;
  RoadNet net_;
  mutable std::vector<Blocker> near_;
  bool rideMirror_ = false;
  std::string rideDriver_;
  double logT_ = 0;
  bool wanted_ = false, fleeing_ = false, searching_ = false, spotted_ = false, pulled_ = false, fineOpen_ = false;
  // (the fine: the card open (our dialog), when you got in / out of the car last (police.js _swapT: getting out is not
  // running off), when the card was dismissed (opened again))
  bool fineCard_ = false, wasDriving_ = false;
  double swapT_ = -1e9, fineShutT_ = -1;
  void flee(bool dropOfficers);
  double coolUntil_ = -1e9;   // (police.js cool / cooldownS: no new chase for 6 s after one ends (a fine paid, escaped))
  double footAgainT_ = 0, askT_ = 0, patrolT_ = 25, seeSpeedT_ = 0, noticeAt_ = -100;
  double witnessT_ = 0, creepT_ = 0;
  dvec3 youWas_{0};
  double youV_ = 0;                     // (how fast you really get along, measured)
  int asked_ = 0, noticeKmh_ = 0, noticeLim_ = 0, unitId_ = 0;
  // (footAgainT_: after an officer gave up on foot, s before the next one gets out; askT_: how long you went on after
  // they asked you to stop; seeSpeedT_: how long a patrol has watched you speeding; creepT_: rolling on at the stop)
  double hitT_ = -1e9, copHitT_ = -1e9;   // (police.js w.hitT / w.copHitT: the same hit's next frames add no heat)
  double heat_ = 0, wantedT_ = 0, seenT_ = 0, unseenT_ = 0, escT_ = 0, stopT_ = 0, reachT_ = -1, holdT_ = 0, reinT_ = 0, arrestT_ = -1, fleeT_ = 0;
  dvec3 lastSeen_{0};
  std::string arrestHow_;
  struct Heli { bool on = false; dvec3 pos{0}, vel{0}; double yaw = 0, rotor = 0; bool sees = false; double hideT = 0; } heli_;
  // the prison
  double jailLeft_ = 0, jailTotal_ = 0, saveT_ = 0;
  std::string jailReason_;
  bool visiting_ = false;
  std::unique_ptr<OfficerPose> guard_;   // (the guard at his desk: the uniform, eyes on whoever comes in)
  double guardT_ = 0;
  void guard(double dt);
  int bail() const { return std::max(50, int(std::ceil(jailLeft_)) * 10); }
  // hits
  Hit hit_;
  double safeUntil_ = -1e9, fineT_ = -1e9;
  std::vector<dvec2> busPrev_;
  std::vector<Obb> buses_;      // (where the buses are: the patrol cars drive round them)
  mutable std::vector<int> nearTmp_;
  std::string radio_;
  // the big word on the screen for a moment (police.js slam): the text, the line under it, the flash's strength
  std::string slamText_, slamSub_;
  double slamAt_ = -100, slamK_ = 0;
  double slowT_ = -100;   // (police.js slowT: the last slow-motion hit; TUNING.slowMoS = 5 s between two)
  // (police.js unit(k) builds patrol car k once and keeps it, policePlate() giving it the next plate; plateN 0 went to
  // the car parked at the station, built with the world): the plate of each unit slot
  int plateN_ = 1;
  std::vector<std::string> slotPlates_;
  mutable VehicleModel plateVm_;   // (the plates' places on the patrol car: Transport::policePlates)
  int prevStars_ = 0;
  void slam(const std::string& text, const std::string& sub, double k) { slamText_ = text; slamSub_ = sub; slamK_ = k; slamAt_ = c_.now; }
  double radioT_ = -1;
  unsigned seed_ = 31337;
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return double(seed_ >> 8) / double(1u << 24); }
};

} // namespace sl
