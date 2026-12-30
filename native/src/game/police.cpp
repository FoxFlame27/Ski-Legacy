#include "game/police.h"
#include "game/police_tuning.h"
#include "game/scenefx.h"
#include "game/policehud.h"
#include "core/log.h"
#include "core/noise.h"
#include "core/prompts.h"
#include "engine/asset_manager.h"
#include "engine/renderer.h"
#include "engine/ui.h"
#include "game/drive.h"
#include "game/economy.h"
#include "game/menus.h"
#include "game/people.h"
#include "game/play_data.h"
#include "game/shapes.h"
#include "game/traffic.h"
#include "player/player.h"
#include "world/transport.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <algorithm>

namespace sl {
using namespace police;

namespace {
constexpr double LEN = 5.0;
const char* COMPASS[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
// vehiclehits.js / peoplehits.js
constexpr double V_MIN = 10 / 3.6, SOFT = 35 / 3.6, HARD = 45 / 3.6, SAFE_S = 2, PERSON_R = 0.3;
// a circle (player) against an oriented box: penetration and the push-out normal
bool circleObb(double px, double pz, double r, double bx, double bz, double yaw, double hw, double hd, double& nx, double& nz, double& pen) {
  double c = std::cos(yaw), s = std::sin(yaw);
  double dx = px - bx, dz = pz - bz;
  double lx = dx * c - dz * s, lz = dx * s + dz * c;   // (local: x across, z along the nose)
  double qx = std::clamp(lx, -hw, hw), qz = std::clamp(lz, -hd, hd);
  double ex = lx - qx, ez = lz - qz, d = std::hypot(ex, ez);
  if (d > r) return false;
  if (d < 1e-6) { if (hw - std::fabs(lx) < hd - std::fabs(lz)) { ex = lx >= 0 ? 1 : -1; ez = 0; } else { ex = 0; ez = lz >= 0 ? 1 : -1; } d = 0; }
  else { ex /= d; ez /= d; }
  nx = ex * c + ez * s; nz = -ex * s + ez * c;
  pen = r - d;
  return true;
}
} // namespace

Police::Police(PlayCtx& c, Interiors& rooms, WindowView& win) : c_(c), rooms_(rooms), win_(win) {}

void Police::load(AssetManager& assets) {
  ModelLoadOptions o;
  o.maxTextureSize = 512;
  o.lodRatios = {0.15f};
  {
    // (police.js car1Template: carTemplate leaves its German plates out, cars.js dropPlates; ours go on: plates())
    ModelLoadOptions oc = o;
    oc.keepCpu = true;
    // (car1 welded into whole panels, its livery redrawn at 4096 px, its levels of detail made offline: tools/vehicles)
    oc.maxTextureSize = 1024; oc.colorTextureSize = 4096; oc.capFloor = assets.textureCap < 2048 ? 2048 : 4096;
    if (auto base = assets.model("police/patrol_car", oc)) {
      auto m = std::make_shared<Model>(*base);
      if (c_.dev && c_.transport && c_.transport->hasPoliceFit) {
        const size_t n = dropTriangles(*c_.dev, *m, c_.transport->policeFit, c_.transport->policePlateTris);
        SL_INFO("police: car1: %zu triangles of its own number plates left out", n);
      }
      // (in pieces while its triangles are still at hand: the driver's door, the wheels)
      if (c_.dev) model_.build(*c_.dev, m, c_.transport && c_.transport->hasPoliceFit ? glm::dmat4(c_.transport->policeFit) : glm::dmat4(m->fitTransform(float(LEN), 2)));
      for (auto& mesh : base->meshes) for (auto& p : mesh.primitives) { p.cpuVerts.reset(); p.cpuIdx.reset(); }
      for (auto& mesh : m->meshes) for (auto& p : mesh.primitives) { p.cpuVerts.reset(); p.cpuIdx.reset(); }
      base->images.clear(); m->images.clear();
      car_ = m;
    }
  }
  car1_ = bool(car_);
  if (!car_) car_ = assets.model("police/police_car", o);
  if (car_) carFit_ = car_->fitTransform(float(LEN), 2);
  heliModel_ = assets.model("heli_body", o);
  if (heliModel_) heliFit_ = heliModel_->fitTransform(11.5f, 3, true);
  if (c_.dev) props_.build(*c_.dev);
  station_ = assets.model("prison/prison_station", o);
  if (station_) stationFit_ = station_->fitTransform(18.0f, 3);
  {
    // the station's house (made in metres, its origin the lot's): the exported yard keeps only the ground and the sign
    ModelLoadOptions h;
    h.colorTextureSize = 4096; h.lodRatios = {0.3f, 0.08f, 0.025f}; h.lodSloppy = false; h.keepShape = true; h.capFloor = assets.textureCap < 2048 ? 2048 : 4096;
    house_ = assets.model("village/police_station", h);
    if (house_) { auto lit = std::make_shared<Model>(*house_); lit->sameShape(); for (auto& mt : lit->materials) mt.glow = 3; house_ = lit; }
  }
}

int Police::arrests() const {
  const nlohmann::json& r = c_.save->data("policeRecord");
  return r.value("arrests", 0);
}

// ---------------------------------------------------------------- somebody calls them
void Police::callFor(const std::string& why, double kmh) {
  if (kmh < TRIGGER_KMH || rooms_.inside() || jailed() || arrestT_ >= 0 || (!wanted_ && c_.now < coolUntil_)) return;
  const bool again = c_.now - hitT_ < 1;   // (police.js reportHit: once a second)
  hitT_ = c_.now;
  if (wanted_) {
    if (again || rideMirror_) return;
    offence(why, kmh);
    if (fleeing_) heat_ = std::min(5.0, heat_ + HEAT_HIT);
    return;
  }
  // (a dented parked car calls nobody: somebody has to have seen it)
  if (why.find("parked") != std::string::npos && !witness(you())) {
    if (!again) c_.flash("Nobody saw that", 0);
    return;
  }
  wanted_ = true; fleeing_ = false; heat_ = 1; wantedT_ = 0; spotted_ = false; reachT_ = -1; stopT_ = 0; escT_ = 0; searching_ = false; pulled_ = false;
  askT_ = 0; asked_ = 0; reinT_ = 0; holdT_ = 0; unseenT_ = seenT_ = 0; witnessT_ = 0; talk_ = Talk::None; lead_ = -1; fineShutT_ = -1;
  noticeAt_ = -100;
  offences_.clear();
  offence(why, kmh);
  // the first small thing is let off with a warning
  const nlohmann::json& r = c_.save->data("policeRecord");
  warnOnly_ = offences_[0].minor && r.value("fines", 0) + r.value("arrests", 0) == 0 && c_.now - warnedAt_ > 600;
  lastSeen_ = you();
  for (Unit& u : units_) if (u.patrol && u.sees) { u.patrol = false; u.goal = -1; spotted_ = true; }
  radio_ = "All units: " + why + " \xC2\xB7 near " + (std::hypot(lastSeen_.x, lastSeen_.z) < 400 ? std::string("Legacy Village") : std::string("the valley road"));
  radioT_ = c_.now;
  if (!spotted_) c_.flash("Somebody called the police", 1);
  prevStars_ = 1;
  SL_INFO("police: called (%s, %.0f km/h)", why.c_str(), kmh);
}

void Police::hitCop(int id, double kmh) {
  if (kmh < COP_RAM_KMH || jailed() || arrestT_ >= 0) return;
  Unit* u = id >= 0 && size_t(id) < units_.size() ? &units_[size_t(id)] : nullptr;
  // (a patrol car driving off after a stop (a fine paid) that brushes your car is no ram of yours: before, it made you
  // wanted and fleeing at once, stopped beside it: arrested right after paying, Nov 16 the user)
  if (u && u->leaving) return;
  // (nor one that runs into the back of you as you pull over)
  if (u && !fleeing_ && c_.driving) {
    const dvec3 d = c_.drive->pos() - u->car.pos;
    const double l = std::max(0.1, std::hypot(d.x, d.z)), it = u->car.v * (std::sin(u->car.yaw) * d.x + std::cos(u->car.yaw) * d.z) / l, me = -(c_.drive->vel().x * d.x + c_.drive->vel().y * d.z) / l;
    if (it > me) return;
  }
  if (!wanted_) {
    coolUntil_ = -1e9; hitT_ = -1e9;
    callFor("a patrol car rammed", std::max(kmh, TRIGGER_KMH));
    if (!wanted_) return;
    if (u) { u->patrol = false; u->goal = -1; spotted_ = true; }
    warnOnly_ = false; fleeing_ = true; heat_ = 2; copHitT_ = c_.now;
    slam("WANTED", "YOU HIT A POLICE CAR", 0.3);
    prevStars_ = 2;
  } else if (c_.now - copHitT_ > 1.5) {
    copHitT_ = c_.now;
    warnOnly_ = false;
    offence("a patrol car rammed", kmh);
    if (!fleeing_) flee(true);
    else { heat_ = std::min(5.0, heat_ + HEAT_HIT_COP); slam("PATROL CAR HIT", "", 0.15); }
  }
}

void Police::clear(const char* why) {
  rideMirror_ = false;
  if (!wanted_) return;
  wanted_ = false; fleeing_ = false; searching_ = false; pulled_ = false; heat_ = 0;
  coolUntil_ = c_.now + 6;
  if (fineCard_ && c_.menus && c_.menus->customOpen("ticket")) c_.menus->close();
  fineOpen_ = fineCard_ = false;
  talk_ = Talk::None; lead_ = -1; asked_ = 0; askT_ = 0; spotted_ = false;
  offences_.clear();
  for (Unit& u : units_) {
    if (u.patrol) continue;
    u.leaving = true; u.siren = false; u.goal = -1;
    if (u.duty != Duty::Farewell) u.duty = Duty::Back;
  }
  heli_.on = false;
  SL_INFO("police: %s", why);
}

void Police::passenger(int ds, const std::string& driver) {
  if (ds == -2 || jailed() || arrestT_ >= 0) return;
  if (ds > 0) {
    if (!wanted_) {
      wanted_ = true; wantedT_ = 0; reachT_ = -1; stopT_ = 0; escT_ = 0; pulled_ = false; prevStars_ = ds;
      radio_ = "All units: a passenger in the suspect's car"; radioT_ = c_.now;
      c_.flash("WANTED \xC2\xB7 you're riding with " + driver + " \xC2\xB7 caught, you go to prison too", 1);
      SL_INFO("police: wanted as %s's passenger (%d stars)", driver.c_str(), ds);
    }
    if (!rideMirror_) {   // (a stop of your own, the helicopter over you: theirs now)
      if (fineCard_ && c_.menus && c_.menus->customOpen("ticket")) c_.menus->close();
      fineOpen_ = fineCard_ = pulled_ = false; talk_ = Talk::None; lead_ = -1; heli_.on = false;
    }
    rideMirror_ = true; rideDriver_ = driver; fleeing_ = true; heat_ = ds; spotted_ = true; searching_ = false; unseenT_ = 0;
    lastSeen_ = c_.player->pos;
    return;
  }
  if (!rideMirror_) return;
  rideMirror_ = false;
  const std::string who = driver.empty() ? rideDriver_ : driver;
  if (ds == 0) { c_.flash("You got away with " + who, 2); clear("escaped with the driver"); return; }
  // out of the car mid-chase: wanted on your own from here (police.js chase at their level, fleeing)
  reinT_ = 0; escT_ = 0; wantedT_ = 0; lastSeen_ = c_.player->pos;
  c_.flash("Still WANTED \xC2\xB7 you rode with " + who, 1);
  SL_INFO("police: out of %s's car, still wanted (%d stars)", who.c_str(), stars());
}

bool Police::snapshot(double& heat, double& esc, double& t, bool& fleeing) const {
  if (!wanted_ || jailed() || arrestT_ >= 0) return false;
  heat = std::clamp(heat_, 1.0, 5.99); esc = std::clamp(escT_, 0.0, 600.0); t = std::clamp(wantedT_, 0.0, 86400.0); fleeing = fleeing_;
  return true;
}
void Police::resume(double heat, double esc, double t, bool fleeing) {
  if (wanted_ || jailed()) return;
  wanted_ = true; fleeing_ = fleeing; heat_ = std::clamp(heat, 1.0, 5.0); escT_ = esc; wantedT_ = t; spotted_ = true; searching_ = false; unseenT_ = 0;
  reachT_ = -1; stopT_ = 0; reinT_ = 0; askT_ = 0; asked_ = 0; pulled_ = false; talk_ = Talk::None; lead_ = -1; warnOnly_ = false;
  prevStars_ = stars(); lastSeen_ = c_.player->pos;
  offences_.clear();
  offence("", 0);
  c_.flash("Still WANTED \xC2\xB7 the chase carries on", 1);
  SL_INFO("police: the chase resumed (%d stars, %s)", stars(), fleeing ? "fleeing" : "called");
}

// ---------------------------------------------------------------- a patrol, or the car at the station, sees you speeding
void Police::notice(double dt) {
  if (wanted_ || !c_.driving || !c_.drive || rooms_.inside() || c_.now < coolUntil_) { seeSpeedT_ = 0; return; }
  const dvec3 p = you();
  const double kmh = c_.drive->speed() * 3.6;
  const int lim = std::abs(c_.transport->speedLimitAt(p.x, p.z));
  const double over = lim ? kmh - lim : 0;
  bool seen = false;
  for (const Unit& u : units_) seen = seen || (!u.leaving && u.sees);
  if (!seen && c_.data && c_.data->prison.ok) {
    const Site& P = c_.data->prison;
    seen = std::hypot(p.x - P.ex, p.z - P.ez) < 80;
  }
  auto stop = [&]() {
    noticeKmh_ = std::max(noticeKmh_, int(std::lround(kmh))); noticeLim_ = lim ? lim : noticeLim_; seeSpeedT_ = 0;
    callFor("speeding", TRIGGER_KMH);
  };
  if (c_.now - noticeAt_ < 7) {   // (told a moment ago: time enough to brake)
    if (c_.now - noticeAt_ > 3.8 && seen && over > 14) stop();
    return;
  }
  seeSpeedT_ = seen && over > 20 && c_.now - noticeAt_ > 20 ? seeSpeedT_ + dt : std::max(0.0, seeSpeedT_ - dt * 2);
  if (seeSpeedT_ < 0.9) return;
  noticeKmh_ = int(std::lround(kmh)); noticeLim_ = lim;
  if (over > 60) { stop(); return; }   // (that is past any warning)
  noticeAt_ = c_.now; seeSpeedT_ = 0;
}

// ---------------------------------------------------------------- the frame
void Police::update(double dt) {
  guard(dt);
  if (dt <= 0) return;
  if (arrestT_ >= 0) { arrestStep(dt); return; }
  poseYouEnd();
  // ---- the prison sentence
  if (jailLeft_ > 0) {
    jailLeft_ -= dt;
    saveT_ -= dt;
    if (saveT_ <= 0) { saveT_ = 1; c_.save->data("jail") = {{"left", std::max(0.0, jailLeft_)}, {"reason", jailReason_}}; c_.save->markDirty(); }
    if (jailLeft_ <= 0) {
      jailLeft_ = 0;
      c_.save->data("jail") = nlohmann::json::object();
      rooms_.leave();
    }
    return;
  }
  const double got = std::hypot(c_.player->pos.x - youWas_.x, c_.player->pos.z - youWas_.z) / dt;
  youWas_ = c_.player->pos;
  if (got < 40) youV_ += (got - youV_) * (1 - std::exp(-dt * 8));
  looks(dt);
  if (!wanted_) {
    notice(dt);
    // now and then a patrol on its round (not in the tests: nothing there may come by chance; nor online, where the
    // others would not see it)
    size_t rounds = 0;
    for (const Unit& u : units_) rounds += u.patrol;
    if (!c_.autotest && !c_.online && !rounds && !rooms_.inside() && !aboard() && (patrolT_ -= dt) <= 0) { patrolT_ = 45; spawnPatrol(); }
  }
  if (wanted_ && rideMirror_) {   // (a passenger in a wanted car: the driver's patrol cars chase it, none of yours)
    wantedT_ += dt;
    for (Unit& u : units_) if (!u.patrol && !u.leaving) { u.leaving = true; u.goal = -1; if (u.duty != Duty::None) u.duty = Duty::Back; }
  } else if (wanted_) think(dt);
  if (arrestT_ < 0) stepUnits(dt);
}

// the helicopter (police.js heliStep): flies in, then keeps 72 m over you with its light on
void Police::helicopter(double dt, const dvec3& p, bool& seen) {
  if ((level(stars()).heli || (fleeing_ && fleeT_ > HELI_CALL_S)) && !heli_.on) {
    heli_.on = true;
    heli_.pos = lastSeen_ + dvec3(-600, 0, -400);
    heli_.pos.y = c_.world->height(heli_.pos.x, heli_.pos.z) + HELI_ALT + 40;
    heli_.vel = dvec3(0);
    radio_ = "Air support on the way"; radioT_ = c_.now;
  }
  if (!heli_.on) return;
  const dvec3 aim = spotted_ && !searching_ ? p : lastSeen_;
  const dvec3 goal(aim.x - std::sin(heli_.yaw) * 22, std::max(c_.world->height(aim.x, aim.z), c_.world->height(heli_.pos.x, heli_.pos.z)) + HELI_ALT, aim.z - std::cos(heli_.yaw) * 22);
  const dvec3 dv = goal - heli_.pos;
  const double dl = glm::length(dv);
  dvec3 acc = (dl > 1 ? dv / dl * std::min(HELI_V, dl * 0.6) : dvec3(0)) - heli_.vel;
  const double al = glm::length(acc);
  if (al > HELI_A * dt) acc *= HELI_A * dt / al;
  heli_.vel += acc;
  heli_.pos += heli_.vel * dt;
  if (glm::length(dvec2(heli_.vel.x, heli_.vel.z)) > 2) heli_.yaw = dampAngle(heli_.yaw, std::atan2(heli_.vel.x, heli_.vel.z), dt * 2);
  heli_.rotor += dt * 40;
  const double hd = std::hypot(heli_.pos.x - p.x, heli_.pos.z - p.z);
  const bool inView = hd < HELI_SEE && !rooms_.inside() && !c_.transport->inRoadTunnel(p.x, p.z, p.y + 1);
  heli_.hideT = inView ? 0 : heli_.hideT + dt;
  heli_.sees = heli_.hideT < HELI_HIDE && hd < 400;
  if (heli_.sees && inView) seen = true;
}

// ---- while they are after you: who sees you, what stage it has come to
void Police::think(double dt) {
  wantedT_ += dt;
  const Level& L = level(stars());
  const bool inside = rooms_.inside(), onFoot = !c_.driving, away = inside || aboard();
  const dvec3 p = you();
  const double v = yourSpeed();
  if (c_.driving != wasDriving_) { wasDriving_ = c_.driving; swapT_ = c_.now; }
  // ---- the level's cars: a patrol out there anyway comes first
  int active = 0;
  for (const Unit& u : units_) active += !u.leaving && !u.patrol;
  for (Unit& u : units_) if (u.patrol && active < L.cars && glm::length(u.car.pos - p) < 420) { u.patrol = false; u.goal = -1; active++; reinT_ = L.reinS; }
  reinT_ -= dt;
  if (!inside && active < L.cars && (active == 0 || reinT_ <= 0) && units_.size() < 8) { spawnUnit(); reinT_ = L.reinS; }
  else if (active < L.cars && units_.size() >= 8 && logT_ <= 0) SL_WARN("police: no unit sent: %zu units still out (leaving)", units_.size());
  // ---- who sees you
  bool seen = false;
  double nearest = 1e9, nearSees = 1e9, foot = 1e9;
  int nearI = -1, seesI = -1;
  for (size_t i = 0; i < units_.size(); i++) {
    const Unit& u = units_[i];
    if (u.leaving || u.patrol) continue;
    const double d = std::hypot(u.car.pos.x - p.x, u.car.pos.z - p.z);
    if (d < nearest) { nearest = d; nearI = int(i); }
    if (u.sees && d < nearSees) { nearSees = d; seesI = int(i); }
    if (u.sees && u.man->onFoot()) foot = std::min(foot, glm::length(u.man->pos - p));
    seen = seen || u.sees;
  }
  if (away) seen = false;
  helicopter(dt, p, seen);
  if ((logT_ -= dt) <= 0) {   // (where the chase stands, every 5 s: the user saw no patrol car come)
    logT_ = 5;
    SL_INFO("police: %s %.0f s, %d of %d units out, nearest %.0f m, %s%s", status().c_str(), wantedT_, active, L.cars, nearest, seen ? "they see you" : "nobody sees you", heli_.on ? ", the helicopter up" : "");
    for (Unit& u : units_) if (!u.patrol) {
      PatrolCar::Doing& g = u.car.doing;
      SL_INFO("police:   unit %d at (%.0f, %.0f), %.0f km/h of %.0f%s, %s", u.id, u.car.pos.x, u.car.pos.z, u.car.v * 3.6, g.want * 3.6, g.lane ? " in its lane" : "",
              g.bumped ? ("up against something at (" + std::to_string(int(std::lround(g.hx))) + ", " + std::to_string(int(std::lround(g.hz))) + ")").c_str()
              : g.gap < 60 ? (std::string(g.man ? "behind somebody on foot at (" : "behind a car at (") + std::to_string(int(std::lround(g.bx))) + ", " + std::to_string(int(std::lround(g.bz))) + "), " + std::to_string(int(g.gap)) + " m off").c_str() : "free road");
      if (g.gap < 12 && std::fabs(u.car.v) < 1.5) {
        blockers(u, true, near_);
        for (const Blocker& b : near_) if (std::hypot(b.x - u.car.pos.x, b.z - u.car.pos.z) < 26)
          SL_INFO("police:     round it: %s at (%.1f, %.1f) heading %.2f, %.1f x %.1f m, %.1f m/s (the car at (%.1f, %.1f) heading %.2f, swinging %.1f)", b.person ? "somebody" : "a vehicle", b.x, b.z, b.yaw, b.hw * 2, b.hl * 2, b.v,
                  u.car.pos.x, u.car.pos.z, u.car.yaw, u.car.swing());
      }
      if (!u.sees && std::hypot(u.car.pos.x - p.x, u.car.pos.z - p.z) < 90) {
        hider_ = {};
        const bool clear = clearLine(u.car.pos + dvec3(0, 1.35, 0), p + dvec3(0, 1.0, 0));
        SL_INFO("police:     cannot see you: %s at (%.1f, %.1f), %.2f m over the line, %.1f x %.1f", clear ? "nothing between, too far or behind it" : hider_.kind == 1 ? "the ground" : hider_.kind == 2 ? "trees" : "something built", hider_.x, hider_.z, hider_.by, hider_.hw * 2, hider_.hd * 2);
      }
      g.bumped = false;
    }
  }
  if (seen) {
    if (searching_) { escT_ *= KEEP_ESC; searching_ = false; radio_ = "There they are!"; radioT_ = c_.now; }
    spotted_ = true; unseenT_ = 0; lastSeen_ = p; seenT_ += dt;
    if (fleeing_) heat_ = std::min(5.0, heat_ + HEAT_PER_S * dt);
  } else {
    unseenT_ += dt;
    if (unseenT_ > LOSE_S && spotted_ && !searching_ && !pulled_) { searching_ = true; radio_ = "We lost them \xC2\xB7 searching the area"; radioT_ = c_.now; }
    // (before they have found you: people along the road tell them where you went)
    if (!spotted_ && !away && (witnessT_ += dt) > 9) { witnessT_ = 0; if (witness(p)) { lastSeen_ = p; for (Unit& u : units_) u.goal = -1; radio_ = "Somebody saw them go by"; radioT_ = c_.now; } }
  }
  if (searching_) {
    escT_ += dt / (inside ? 1.8 : onFoot ? FOOT_ESC_K : fleeing_ ? 1.0 : 1.6);
    if (escT_ >= L.escS) { c_.flash(fleeing_ ? "You got away" : "They gave up looking for you", 2); clear("escaped"); return; }
  }
  if ((!spotted_ && wantedT_ > NO_SPOT_S) || (!fleeing_ && !pulled_ && wantedT_ > 240)) { c_.flash("The police did not find you", 0); clear("gave up"); return; }
  if (fleeing_) fleeT_ += dt; else fleeT_ = 0;
  footAgainT_ = std::max(0.0, footAgainT_ - dt);
  const bool stands = !away && v * 3.6 < STOP_KMH;
  stopT_ = stands ? stopT_ + dt : 0;
  // ---- asked to stop: over the loudspeaker, three times; you stand: the stop
  if (!fleeing_ && !pulled_ && !away) {
    const bool close = nearSees < STOP_R || (seesI >= 0 && nearSees < STOP_FAR && units_[size_t(seesI)].car.there());
    if (stopT_ > 0.8 && close) {
      pulled_ = true; lead_ = seesI; next(Talk::Coming);
      units_[size_t(lead_)].sided = false;
      asked_ = std::max(asked_, 1);
    } else if (nearSees < ASK_R && !stands) {
      const double was = askT_;
      askT_ += dt * (v * 3.6 < 14 ? 0.5 : 1.0);   // (you are braking, or walking up to them)
      Unit* w = &units_[size_t(seesI)];
      if (asked_ == 0) { asked_ = 1; say(w, c_.driving ? "Police. Pull over at the side of the road." : "Police. Stop where you are, please.", 3.0); }
      else if (was < 4.6 && askT_ >= 4.6) say(w, c_.driving ? "You there in front: pull over and stop." : "You there: stand still.", 2.8);
      else if (was < 8.6 && askT_ >= 8.6) say(w, "Last warning. Stop now.", 2.4);
      if (askT_ > GRACE_S) {
        flee(false);
        const dvec2 g = c_.driving ? c_.drive->vel() : dvec2(c_.player->vel.x, c_.player->vel.z);
        radio_ = std::string("They will not stop, heading ") + COMPASS[int(std::fmod(std::atan2(g.x, -g.y) / TAU * 8 + 8.5, 8.0))]; radioT_ = c_.now;
      }
    }
  }
  // ---- the stop
  // (police.js: driving off > 4.5 m/s, running off > 4 m/s; getting in / out of the car is not running off (2.5 s);
  // on foot only a run counts (sprint: walking up to the officer to pay is not fleeing), or walking well away from him)
  if (pulled_) {
    // (rolling on at a crawl: told once to stay, then it counts as driving off)
    const double crept = creepT_;
    creepT_ = c_.driving && !stands ? creepT_ + dt : 0;
    if (crept < 2.5 && creepT_ >= 2.5 && lead_ >= 0) say(&units_[size_t(lead_)], "Stay where you are.", 1.8);
    const bool runOff = inside || creepT_ > 8 || (c_.now - swapT_ > 2.5 && (c_.driving ? v > 4.5 : v > 4.8 || aboard() || (talk_ > Talk::Greet && lead_ >= 0 && units_[size_t(lead_)].man->onFoot() && glm::length(units_[size_t(lead_)].man->pos - p) > 24)));
    if (runOff) flee(true);
    else {
      // the ticket put aside (Esc) while the officer waits: in the car it comes back, on foot E opens it (interact)
      if (fineOpen_ && fineCard_ && c_.menus && !c_.menus->customOpen("ticket")) { fineCard_ = false; fineShutT_ = c_.now; }
      if (fineOpen_ && !fineCard_ && c_.driving && fineShutT_ >= 0 && c_.now - fineShutT_ > 6 && c_.menus && !c_.menus->isOpen()) openFine();
      stop(dt);
    }
    if (!wanted_) return;
  }
  if (!fleeing_ || away) return;
  // ---- the arrest: boxed in, or stopped with them right there
  int close = 0;
  for (const Unit& u : units_) close += !u.leaving && !u.patrol && std::hypot(u.car.pos.x - p.x, u.car.pos.z - p.z) < HOLD_R;
  if (close >= 2 && v < 6) holdT_ += dt * (1 + HOLD_MORE * (close - 2)) * (onFoot ? 0.5 : 1); else holdT_ = std::max(0.0, holdT_ - dt * 0.5);
  if (holdT_ > HOLD_S) { arrest("boxed in by the police"); return; }
  if (c_.driving && stopT_ > 3 && nearSees < 15) { arrest("caught fleeing the police"); return; }
  // ---- on foot: an officer after you (one at a time, as police.js has one scene: two were out at once, the second ahead)
  if (onFoot && nearI >= 0 && seen && footAgainT_ <= 0) {
    bool out = false;
    for (const Unit& u : units_) out = out || u.duty == Duty::Run;
    Unit& u = units_[size_t(nearI)];
    if (!out && u.sees && (!c_.sledding || v < 6) && u.car.stopped() && u.man->inCar() && (nearest < 24 || (u.car.there() && nearest < STOP_FAR))) sendRunner(u);
  }
}

// ---------------------------------------------------------------- the cars in the world
void Police::others(std::vector<OtherBody>& out, const dvec3& near) const {
  for (size_t i = 0; i < units_.size(); i++) {
    const PatrolCar& q = units_[i].car;
    if (glm::length(q.pos - near) > 30) continue;
    OtherBody o;
    o.box = {q.pos.x, q.pos.z, q.yaw, 0.97, LEN / 2};
    o.vx = std::sin(q.yaw) * q.v; o.vz = std::cos(q.yaw) * q.v;
    o.mass = 1900; o.kind = 3; o.id = int(i);
    out.push_back(o);
  }
}

void Police::vehicles(std::vector<PeopleSim::Vehicle>& out) const {
  for (const Unit& u : units_) out.push_back({u.car.pos.x, u.car.pos.z, u.car.yaw, PatrolCar::HALF_W, PatrolCar::HALF_L, u.car.v, 1.2, u.siren});
}

void Police::boxes(std::vector<Obb>& out) const {
  for (const Unit& u : units_) {
    out.push_back({u.car.pos.x, u.car.pos.z, u.car.yaw, 0.97, LEN / 2});
    if (u.man->away()) out.push_back({u.man->pos.x, u.man->pos.z, 0, 0.45, 0.45});
  }
}

void Police::knockUnit(int id, double vx, double vz) {
  if (id >= 0 && id < int(units_.size())) units_[size_t(id)].car.knock(vx, vz);
}

void Police::fillColliders(std::vector<Collider>& out) const {
  // (prisonoutside.js: the house, the lamp, the signs' posts, the planters)
  if (c_.data && c_.data->prisonDef.hasOutside && !rooms_.inside() && std::hypot(c_.player->pos.x - c_.data->prisonDef.doorX, c_.player->pos.z - c_.data->prisonDef.doorZ) < 80)
    for (const PrisonDef::Col& q : c_.data->prisonDef.colliders) {
      Collider c;
      c.x = q.x; c.z = q.z;
      if (q.r >= 0) c.r = q.r; else { c.hw = q.hw; c.hd = q.hd; c.rot = q.rot; }
      out.push_back(c);
    }
  for (const Unit& u : units_) {
    if (glm::length(u.car.pos - c_.player->pos) > 40 && !u.man->away()) continue;
    Collider c;
    c.x = u.car.pos.x; c.z = u.car.pos.z; c.hw = 0.97; c.hd = LEN / 2; c.rot = -u.car.yaw; c.top = u.car.pos.y + 1.6;
    out.push_back(c);
  }
}

std::vector<std::array<double, 5>> Police::mpCars() const {
  std::vector<std::array<double, 5>> out;
  for (const Unit& u : units_) if (!u.patrol && out.size() < 8) out.push_back({u.car.pos.x, u.car.pos.y, u.car.pos.z, u.car.yaw, std::clamp(u.car.v, -75.0, 75.0)});
  return out;
}

glm::dmat4 Police::carFit() const { return car1_ && c_.transport && c_.transport->hasPoliceFit ? glm::dmat4(c_.transport->policeFit) : glm::dmat4(carFit_); }

void Police::addDrawAt(VehicleDraw& vd, const dvec3& pos, double yaw, double dist) const {
  if (!car_ || dist > 600) return;
  const glm::dmat4 M = glm::translate(glm::dmat4(1), pos) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0));
  if (model_.ok()) model_.add(vd, M, dist, 0, 0, 0); else vd.add(car_.get(), M * carFit(), dist > 70 ? 1 : 0);
}

namespace {
/// where the patrol car stands parked at the station (prisonoutside.js: built with the world, in the first bay)
bool stationCar(const PlayCtx& c, dvec3& p, double& yaw) {
  if (!c.data || !c.data->prison.ok) return false;
  const Site& P = c.data->prison;
  p = dvec3(P.ex + (P.x - P.ex) * 0.35 + P.dirx * 6, 0, P.ez + (P.z - P.ez) * 0.35 + P.dirz * 6);
  yaw = std::atan2(P.dirx, P.dirz);
  if (c.data->prisonDef.hasPatrol) { p = dvec3(c.data->prisonDef.patrolX, 0, c.data->prisonDef.patrolZ); yaw = c.data->prisonDef.patrolYaw + PI; }   // (its nose to the house)
  p.y = c.world->groundHeight(p.x, p.z, P.y + 2);
  return true;
}
}

void Police::carPoses(std::vector<CarPose>& out, const dvec3& cam) const {
  if (!plateVm_.hasPlates && c_.transport && !c_.transport->policePlates.empty()) { plateVm_.hasPlates = true; plateVm_.plates = c_.transport->policePlates; }
  if (!car_ || !car1_ || !plateVm_.hasPlates) return;
  auto add = [&](const glm::dmat4& M, const std::string& plate) {
    if (glm::length(dvec3(M[3]) - cam) > 45) return;   // (as the other cars' plates: scenefx.cpp)
    CarPose c;
    c.vm = &plateVm_; c.plate = plate; c.M = M;
    out.push_back(c);
  };
  for (const Unit& u : units_) add(u.car.matrix(), u.plate);
  dvec3 p;
  double yaw = 0;
  if (c_.data && c_.data->prisonDef.hasPatrol && stationCar(c_, p, yaw)) add(glm::translate(glm::dmat4(1), p) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)), "VS 11700");
}

void Police::addDraw(VehicleDraw& vd, const dvec3& cam) const {
  if (!car_) return;
  for (const Unit& u : units_) {
    const double d = glm::length(u.car.pos - cam);
    if (d > 600) continue;
    if (model_.ok()) model_.add(vd, u.car.matrix(), d, u.man->door() * OfficerPose::DOOR_OPEN, u.car.spin, u.car.steer);
    else vd.add(car_.get(), u.car.matrix() * carFit(), d > 70 ? 1 : 0);
  }
  dvec3 p;
  double yaw = 0;
  if (stationCar(c_, p, yaw) && glm::length(p - cam) < 500) addDrawAt(vd, p, yaw, glm::length(p - cam));
}

void Police::draw(Renderer& r, const dvec3& cam) {
  Shapes& sh = *c_.shapes;
  // the station (prisonoutside.js: the POLIZEI house on its lot, its door toward the road)
  if (!outside_ && c_.roomModel && c_.data && c_.data->prisonDef.hasOutside) outside_ = c_.roomModel("prison_outside");
  const bool out = !rooms_.inside() || win_.outdoors();   // (outdoors, or the world drawn for a room's windows)
  if (outside_ && out) {
    // (the alpine POLIZEI house on its lot as the web game builds it; left out of its own windows' view)
    const dvec3 p = c_.data->prisonDef.outsideAt;
    if (!(rooms_.room() == Interiors::Room::Prison && win_.outdoors()) && glm::length(p - cam) < 1500 && r.visible(p - dvec3(30, 2, 30), p + dvec3(30, 16, 30)))
    {
      r.submitModel(*outside_, p, glm::rotate(mat4(1), float(c_.data->prisonDef.outsideRot), vec3(0, 1, 0)), nullptr, glm::length(p - cam) < 300);
      const double hd = glm::length(p - cam);
      if (house_) r.submitModel(*house_, p, glm::rotate(mat4(1), float(c_.data->prisonDef.doorYaw), vec3(0, 1, 0)), nullptr, hd < 300, hd < 48 ? 0 : hd < 130 ? 1 : hd < 400 ? 2 : 3);
    }
  } else if (station_ && c_.data && c_.data->prison.ok && out) {
    const Site& P = c_.data->prison;
    dvec3 p(P.x, c_.world->height(P.x, P.z), P.z);
    if (glm::length(p - cam) < 1500 && r.visible(p - dvec3(12, 0, 12), p + dvec3(12, 14, 12)))
      r.submitModel(*station_, p, glm::rotate(mat4(1), float(std::atan2(P.ex - P.x, P.ez - P.z)), vec3(0, 1, 0)) * stationFit_, nullptr, glm::length(p - cam) < 300);
  }
  // the patrol cars' lamps, the officers
  if (out) for (const Unit& u : units_) {
    PatrolModel::Lamps l;
    l.blue = u.blue; l.head = c_.night > 0.2f || c_.snowing > 0.3f; l.brake = u.car.braking() > 0 || (u.car.stopped() && u.man->inCar()); l.t = u.flash;
    model_.lamps(r, sh, u.car.matrix(), cam, c_.night, l);
    u.man->draw(r, props_, cam);
  }
  // the guard in the station
  if (guard_ && guard_->ready() && rooms_.prisonExported() && !win_.outdoors() && c_.people->kindOf(c_.people->officer).draw) {
    const three::Q q = guard_->rootQuat();
    auto put = [&](const std::shared_ptr<Model>& m, const glm::dmat4& M) {
      if (!m) return;
      glm::dmat4 L0 = M;
      L0[3] = glm::dvec4(0, 0, 0, 1);
      r.submitModel(*m, dvec3(M[3]), mat4(L0), nullptr, false);
    };
    r.submitModel(*c_.people->kindOf(c_.people->officer).draw, guard_->rootPos(), glm::mat4_cast(quat(float(q.w), float(q.x), float(q.y), float(q.z))), &guard_->pose(), true);
    if (guard_->writing() > 0.35) put(props_.pad, guard_->pad() * glm::translate(glm::dmat4(1), dvec3(0, 0, 0.004)));
    if (guard_->writing() > 0.5) put(props_.pen, guard_->hand(1) * glm::translate(glm::dmat4(1), dvec3(0, 0.050, 0.012)) * glm::rotate(glm::dmat4(1), 0.75 - PI, dvec3(1, 0, 0)));
  }
  // the helicopter and its searchlight
  if (heli_.on && heliModel_) {
    r.submitModel(*heliModel_, heli_.pos, glm::rotate(mat4(1), float(heli_.yaw), vec3(0, 1, 0)) * heliFit_, nullptr, true);
    mat4 rot = glm::rotate(mat4(1), float(heli_.rotor), vec3(0, 1, 0)) * glm::scale(mat4(1), vec3(5.6f, 0.02f, 5.6f));
    sh.oriented(r, Shapes::Kind::Cylinder, heli_.pos + dvec3(0, 2.6, 0), rot, vec4(0.1f, 0.1f, 0.1f, 0.35f), 0, false);
    dvec3 g = heli_.sees ? (c_.driving ? c_.drive->pos() : c_.player->pos) : lastSeen_;
    g.y = c_.world->groundHeight(g.x, g.z, g.y + 1);
    sh.beam(r, heli_.pos - dvec3(0, 0.5, 0), g, 7.5, vec4(1.0f, 0.97f, 0.85f, 0.16f), 2.5f);
  }
}

void Police::addPeople(People& p, const dvec3&) const {
  // (the officers draw themselves: draw())
  const int k = p.officer >= 0 ? p.officer : p.kind("skier_black");
  if (rooms_.prisonExported()) {
    if (guard_) return;
    Person q; q.kind = k; q.anim = PAnim::Idle; q.phase = c_.now;
    if (rooms_.prisonGuard(q.pos, q.yaw)) p.add(q);
  } else if (rooms_.room() == Interiors::Room::Prison) {
    // the desk officer and the guard inside the plain station
    Person q; q.kind = k; q.pos = rooms_.toWorld(13 - 5.8, 0, -1.6 - 0.8); q.yaw = 0; q.anim = PAnim::Idle; q.phase = c_.now; p.add(q);
    Person g = q; g.pos = rooms_.toWorld(7.4 - 5.8, 0, 2.0 - 0.8); g.yaw = PI; p.add(g);
  }
}

bool Police::interact(std::string& prompt, bool pressed) {
  if (rooms_.prisonExported()) {
    // prison.js frame(): the way out (a visitor), your cell's door
    const int t = rooms_.prisonTarget(camPos_, camDir_);
    if (t == 1 && !jailed()) { prompt = "Leave the prison"; if (pressed) rooms_.leave(); return true; }
    if (t == 2 && jailed()) {
      if (c_.online) { prompt = "Cell door \xC2\xB7 locked"; if (pressed) c_.flash("Locked \xC2\xB7 " + mmss(jailLeft_) + " to go", 1); return true; }   // (the server keeps the time)
      const int b = bail();
      prompt = "Pay " + fmtMoney(b) + " bail and leave";
      if (pressed && c_.spend && c_.spend(b)) { c_.flash("Bail paid \xC2\xB7 " + fmtMoney(b), 0); jailLeft_ = 1e-6; }
      return true;
    }
    return false;
  }
  if (rooms_.room() == Interiors::Room::Prison) {
    if (jailed()) return false;
    if (rooms_.atExit(c_.player->pos)) { prompt = "Leave the police station"; if (pressed) rooms_.leave(); return true; }
    return false;
  }
  if (wanted_ && fineOpen_ && !fleeing_ && !fineCard_ && !c_.driving) {   // (the ticket put aside: E takes it out again)
    prompt = "Pay the " + fmtMoney(fineTotal()) + " fine";
    if (pressed) openFine();
    return true;
  }
  if (!c_.data || !c_.data->prison.ok || rooms_.inside() || wanted_ || entering_) return false;
  if (c_.data->prisonDef.ok && c_.data->prisonDef.hasOutside) {
    // prison.js interaction(): within 2.6 m of the spot in front of the door
    const PrisonDef& D = c_.data->prisonDef;
    if (std::hypot(c_.player->pos.x - D.doorX, c_.player->pos.z - D.doorZ) >= 2.6) return false;
    prompt = "Visit the prison";
    if (pressed) {
      nlohmann::json& r = c_.save->data("policeRecord");
      r["visits"] = r.value("visits", 0) + 1;
      c_.save->markDirty();
      visiting_ = true;
      enterStation(false);
    }
    return true;
  }
  const Site& P = c_.data->prison;
  dvec3 door(P.x + (P.ex - P.x) * 0.55, 0, P.z + (P.ez - P.z) * 0.55);
  if (std::hypot(c_.player->pos.x - door.x, c_.player->pos.z - door.z) < 4.5) {
    prompt = "Polizei \xC2\xB7 visit the prison";
    if (pressed) {
      nlohmann::json& r = c_.save->data("policeRecord");
      r["visits"] = r.value("visits", 0) + 1;
      c_.save->markDirty();
      visiting_ = true;
      if (c_.fade) c_.fade();
      dvec3 out(door.x + (P.ex - P.x) * 0.15, 0, door.z + (P.ez - P.z) * 0.15);
      double h = std::atan2(P.ex - P.x, P.ez - P.z);
      rooms_.enter(Interiors::Room::Prison, [this, out, h]() { visiting_ = false; if (c_.fade) c_.fade(); c_.teleport(out.x, out.z, h, false); });
    }
    return true;
  }
  return false;
}

void Police::jail(double seconds, const std::string& reason) {
  // (the server's sentence can come in the middle of a chase, a stop or an arrest of your own: all that is over)
  if (arrestT_ >= 0) { poseYouEnd(); arrestT_ = cuffT_ = bannerT_ = -1; cuffer_ = -1; }
  if (wanted_) { clear("in prison"); units_.clear(); }
  if (c_.leaveRide) c_.leaveRide();   // (else your seat would hold on to you, out there)
  jailLeft_ = jailTotal_ = std::clamp(seconds, 1.0, 300.0);
  jailReason_ = reason;
  if (c_.data->prisonDef.ok && c_.data->prisonDef.hasOutside) {
    if (rooms_.inside()) rooms_.leave();   // (a visit when the sentence came)
    enterStation(true);
    nlohmann::json& r = c_.save->data("policeRecord");
    r["longest"] = std::max(r.value("longest", 0.0), seconds);
    c_.save->data("jail") = {{"left", seconds}, {"reason", reason}};
    c_.save->markDirty();
    if (c_.onJail) c_.onJail(seconds, reason, !c_.driving);   // (Phase 6: the server's sentence, your passengers too)
    SL_INFO("prison: %.0f s (%s)", seconds, reason.c_str());
    return;
  }
  if (c_.fade) c_.fade();
  const Site& P = c_.data->prison;
  dvec3 out(P.x + (P.ex - P.x) * 0.7, 0, P.z + (P.ez - P.z) * 0.7);
  double h = std::atan2(P.ex - P.x, P.ez - P.z);
  rooms_.enter(Interiors::Room::Prison, [this, out, h]() {
    if (c_.fade) c_.fade();
    c_.teleport(out.x, out.z, h, false);
    c_.flash("Released \xC2\xB7 behave yourself", 0);
  });
  // in the middle cell, behind the bars
  dvec3 cell = rooms_.toWorld(0 - 5.8, 0, -2.2 - 0.8);
  c_.player->teleport(cell.x, cell.z, 0);
  c_.player->pos.y = rooms_.toWorld(0, 0, 0).y;
  c_.player->prevPos = c_.player->renderPos = c_.player->pos;
  nlohmann::json& r = c_.save->data("policeRecord");
  r["longest"] = std::max(r.value("longest", 0.0), seconds);
  c_.save->data("jail") = {{"left", seconds}, {"reason", reason}};
  c_.save->markDirty();
  if (c_.onJail) c_.onJail(seconds, reason, !c_.driving);   // (Phase 6: the server's sentence, your passengers too)
  SL_INFO("prison: %.0f s (%s)", seconds, reason.c_str());
}

// prison.js toCell() / visit(): into the station's own scene behind a fade: a prisoner in the middle cell, a visitor in
// at the front door. On the way the world is photographed for its windows (the web game's live view: the cell block
// and the office carried onto the house outdoors, Prison.buildOutside), one frame for each wall with glass.
void Police::enterStation(bool jailed) {
  const PrisonDef& D = c_.data->prisonDef;
  entering_ = true;
  if (c_.fade) c_.fade();
  c_.player->vel = dvec3(0);
  // (prison.js setWorld / renderPortal: the live view out of whichever wing you are in, the gate between them at x
  // FRONT.x0; the station's own house is not drawn in it: draw())
  std::vector<WindowView::Pane> panes;
  for (const RoomDef::Pane& p : D.panes) panes.push_back({p.m, p.w, p.h});
  const glm::dmat4 cells = D.cellsFrame, office = D.officeFrame;
  const double gate = D.frontX0;
  win_.begin(std::move(panes), [cells, office, gate](const dvec3& eye) { WindowView::Place P; P.frame = eye.x < gate ? cells : office; return P; });
  {
    entering_ = false;
    const PrisonDef& P = c_.data->prisonDef;
    rooms_.setPrisonRole(jailed, 1);
    rooms_.enter(Interiors::Room::Prison, [this, jailed, &P]() {
      // prison.js outside(): out of the door into the village
      visiting_ = false;
      win_.clear();
      if (c_.fade) c_.fade();
      c_.teleport(P.doorX, P.doorZ, P.doorYaw, false);
      if (jailed) c_.flash("Released \xC2\xB7 the village is down the road", 0);
    });
  }
}

std::string Police::objective() const {
  if (jailLeft_ > 0) return c_.online || !rooms_.prisonExported() ? "Wait in the cell until your time is up" : "Wait until your time is up, or pay the bail at the cell door";
  if (rooms_.room() == Interiors::Room::Prison) return "Visiting the prison \xC2\xB7 the way out: the front door past the counter";
  if (!wanted_ || fleeing_) return "";
  if (fineOpen_) return "Pay the ticket and you can go";
  return "";   // (their own panel says what to do: the same line twice was one too many)
}

std::string Police::status() const {
  if (arrestT_ >= 0) return "arrested";
  if (jailLeft_ > 0) return "jail " + mmss(jailLeft_);
  if (!wanted_) return "clear";
  return std::string(fleeing_ ? "fleeing" : pulled_ ? "pulled over" : "called") + " " + std::to_string(stars()) + "*" + (searching_ ? " searching" : "");
}

std::vector<Police::MapMark> Police::mapMarks() const {
  std::vector<MapMark> out;
  if (wanted_) for (const Unit& u : units_) if (!u.leaving && !u.patrol) out.push_back({u.car.pos.x, u.car.pos.z, false, u.sees});
  if (heli_.on) out.push_back({heli_.pos.x, heli_.pos.z, true, heli_.sees});
  return out;
}

void Police::hud(Ui& ui, float) {
  // the wanted level going up (police.js: the stars slam in with what it brings)
  if (wanted_ && stars() > prevStars_) {
    prevStars_ = stars();
    if (prevStars_ == 3) slam("\xE2\x98\x85\xE2\x98\x85\xE2\x98\x85", "MORE PATROL CARS", 0);
    else if (prevStars_ == 4) slam("\xE2\x98\x85\xE2\x98\x85\xE2\x98\x85\xE2\x98\x85", "HELICOPTER", 0);
    else if (prevStars_ == 5) slam("\xE2\x98\x85\xE2\x98\x85\xE2\x98\x85\xE2\x98\x85\xE2\x98\x85", "EVERY CAR THEY HAVE", 0);
  }
  if (!wanted_) prevStars_ = 0;
  if (jailLeft_ > 0) {
    if (rooms_.room() != Interiors::Room::Prison) return;
    JailView J;
    J.left = mmss(jailLeft_); J.reason = jailReason_.empty() ? "Arrested" : std::string(1, char(std::toupper(static_cast<unsigned char>(jailReason_[0])))) + jailReason_.substr(1);
    J.frac = jailTotal_ > 0 ? 1 - jailLeft_ / jailTotal_ : 1; J.age = jailTotal_ - jailLeft_;
    J.tip = "You are let out when the time is up.";
    if (!c_.online && rooms_.prisonExported()) J.tip += " Sooner: " + fmtMoney(bail()) + " bail, at the cell door.";
    drawJail(ui, J);
    return;
  }
  if (c_.now - slamAt_ < 1.7 && arrestT_ < 0) drawPoliceSlam(ui, slamText_, slamSub_, c_.now - slamAt_, slamK_);
  if (c_.now - sayAt_ < sayS_) drawSaid(ui, sayWho_, sayText_, c_.now - sayAt_, sayS_);
  if (!wanted_ && c_.driving && c_.now - noticeAt_ < 7) {
    const double age = c_.now - noticeAt_, kmh = c_.drive->speed() * 3.6;
    drawSpeedNotice(ui, int(std::lround(kmh)), noticeLim_, kmh < noticeLim_ + 14, age, 7 - age);
  }
  if (fineCard_ && c_.menus && c_.menus->customOpen("ticket")) {
    TicketView T;
    int more = 0;
    const int sum = fineTotal(&more);
    for (const Offence& o : offences_) T.lines.push_back({o.text, fmtMoney(o.fine)});
    if (more) T.lines.push_back({"Not the first time", fmtMoney(more)});
    T.total = fmtMoney(sum);
    char clock[8];
    std::snprintf(clock, sizeof clock, "%02d:%02d", int(c_.hour) % 24, int((c_.hour - std::floor(c_.hour)) * 60));
    T.when = clock;
    if (c_.save->money < sum) T.note = "You have " + fmtMoney(c_.save->money) + ": the rest goes on your account.";
    T.run = c_.driving ? "Drive off" : "Run off";
    T.runSub = "They come after you. Caught, it is prison.";
    T.focus = ticketFocus_; T.age = c_.now - ticketAt_;
    T.selectKey = prompts::K(*c_.input, "confirm"); T.laterKey = prompts::K(*c_.input, "cancel");
    drawTicket(ui, T);
    ticketBtn_[0] = T.btn[0]; ticketBtn_[1] = T.btn[1];
  } else if (wanted_ && arrestT_ < 0) {
    // the WANTED box (police.js hudFrame / setHud); before a chase: how far it has come
    const Level& L = level(stars());
    PoliceHudState H;
    H.now = c_.now; H.shownFor = wantedT_;
    H.t = mmss(wantedT_);
    H.stars = stars();
    for (const Unit& q : units_) H.cars += !q.leaving && !q.patrol;
    H.air = heli_.on;
    H.heli = !heli_.on ? "" : heli_.sees ? "Police helicopter is tracking you" : heli_.hideT > 0 ? "The helicopter lost you" : "Police helicopter on its way";
    H.heliCls = !heli_.on || heli_.sees ? "" : heli_.hideT > 0 ? "lost" : "come";
    if (!radio_.empty() && c_.now - radioT_ < 5.2) { H.radio = radio_; H.radioAge = c_.now - radioT_; }
    const bool foot = !c_.driving, runs = footGap() >= 0;
    double nearest = 1e9;
    for (const Unit& q : units_) if (!q.leaving && !q.patrol) nearest = std::min(nearest, glm::length(q.car.pos - you()));
    const std::string m = nearest > 1e8 ? "" : std::to_string(int(std::lround(nearest / 5)) * 5) + " m";
    if (rideMirror_) { H.msg = "You're riding with " + rideDriver_ + " \xC2\xB7 wanted too"; H.tip = "Caught, you go to prison with them.\nOut of the car you stay wanted."; H.state = "PURSUIT"; H.stateCls = "hot"; H.hot = true; }
    else if (!fleeing_) {
      H.stage = fineOpen_ ? 2 : pulled_ || asked_ ? 1 : 0;
      H.near = m;
      H.state = fineOpen_ ? "TICKET" : pulled_ ? "STOPPED" : asked_ ? "ASKED TO STOP" : searching_ ? "LOOKING FOR YOU" : "NOTICED";
      if (searching_) { H.msg = "They lost sight of you"; H.tip = "Keep out of sight and they give up."; }
      else if (fineOpen_) { H.msg = foot ? "Press " + c_.K(Action::Interact) + " to pay the " + fmtMoney(fineTotal()) + " ticket" : "The officer is at your window"; H.tip = foot ? "Running off makes it a chase." : "Driving off makes it a chase."; }
      else if (pulled_) {
        const bool here = talk_ >= Talk::Greet;
        H.msg = here ? "The officer is talking to you" : "Good. The officer comes to you";
        H.tip = here ? "" : foot ? "Stay where you are." : "Stay in the car, or get out and wait beside it.";
      } else if (asked_) {
        H.msg = foot ? "Stand still" : "Pull over and stop";
        H.tip = askT_ > 8.6 ? "Last warning: go on and it's a chase." : foot ? "Wait for the officer." : "At the side of the road. Go on and it's a chase.";
        H.hot = askT_ > 8.6;
      } else { H.msg = "The police are on their way"; H.tip = "Wait for them, or be gone before they come."; }
    } else {
      H.near = nearest > 1e8 ? "NO POLICE NEAR" : std::string(searching_ ? "LOST YOU" : unseenT_ <= 0 ? "SEEN" : "OUT OF SIGHT") + " \xC2\xB7 " + std::to_string(int(std::lround(nearest / 5)) * 5) + " M";
      if (runs && !searching_) { H.near = "SEEN \xC2\xB7 " + std::to_string(int(std::lround(footGap()))) + " M"; H.msg = "An officer is running after you"; H.tip = "Outrun him, or he arrests you."; H.state = "ON FOOT"; H.hot = true; }
      else if (searching_) { H.msg = "They lost you \xC2\xB7 stay out of sight"; H.tip = "Hidden until the bar is full, and you are away."; H.state = "SEARCHING"; H.stateCls = "lost"; }
      else {
        const bool seen = unseenT_ <= 0;
        H.msg = seen ? "Get out of their sight" : "Out of sight \xC2\xB7 keep going";
        H.tip = !seen ? "" : heli_.on && heli_.sees ? "The helicopter only loses you in a tunnel or indoors." : "Behind a ridge, houses or a wood they lose you.";
        H.state = "CHASE"; H.stateCls = "hot"; H.hot = true;
      }
      H.search = H.gain = searching_;
      H.esc = mmss(L.escS - escT_); H.escOf = ""; H.frac = L.escS > 0 ? escT_ / L.escS : 0;
    }
    drawPoliceHud(ui, H);
  }
  // the ARRESTED moment (police.js bustedBanner)
  if (arrestT_ >= 0 && bannerT_ >= 0) drawBusted(ui, "ARRESTED", "You were " + arrestHow_, bannerT_);
}

// ---------------------------------------------------------------- getting hit (vehiclehits.js), hitting people (peoplehits.js)
void Police::vehicleHits(double dt, const std::vector<Obb>& buses) {
  buses_ = buses;
  Player& pl = *c_.player;
  if (c_.driving || c_.riding || rooms_.inside() || pl.mode == PlayerMode::Sit || pl.mode == PlayerMode::Fall || c_.now < safeUntil_) {
    busPrev_.clear();
    for (auto& b : buses) busPrev_.push_back(dvec2(b.x, b.z));
    return;
  }
  struct V { Obb box; double vx, vz; const char* what; bool calm; };
  std::vector<V> vs;
  for (const auto& c : c_.traffic->list) {
    if (c.mode == Traffic::Car::Mode::Gone || c.mode == Traffic::Car::Mode::Parked) continue;
    if (std::hypot(c.x - pl.pos.x, c.z - pl.pos.z) > 15) continue;
    vs.push_back({{c.x, c.z, c.yaw, c.w / 2, c.l / 2}, std::sin(c.yaw) * c.v + c.kvx, std::cos(c.yaw) * c.v + c.kvz, "car", false});
  }
  for (size_t i = 0; i < buses.size(); i++) {
    const Obb& b = buses[i];
    if (std::hypot(b.x - pl.pos.x, b.z - pl.pos.z) > 15) continue;
    dvec2 v = i < busPrev_.size() && dt > 0 ? (dvec2(b.x, b.z) - busPrev_[i]) / dt : dvec2(0);
    if (glm::length(v) > 70) v = dvec2(0);
    vs.push_back({b, v.x, v.y, "bus", false});
  }
  busPrev_.clear();
  for (auto& b : buses) busPrev_.push_back(dvec2(b.x, b.z));
  for (const Unit& u : units_) {
    const PatrolCar& q = u.car;
    if (std::hypot(q.pos.x - pl.pos.x, q.pos.z - pl.pos.z) > 15) continue;
    vs.push_back({{q.pos.x, q.pos.z, q.yaw, 0.97, LEN / 2}, std::sin(q.yaw) * q.v, std::cos(q.yaw) * q.v, "police car", std::fabs(q.v) < 3 || arrestT_ >= 0});
  }
  for (const V& v : vs) {
    double nx, nz, pen;
    if (!circleObb(pl.pos.x, pl.pos.z, 0.35 + 0.15, v.box.x, v.box.z, v.box.yaw, v.box.hw, v.box.hd, nx, nz, pen)) continue;
    double closing = std::max(0.0, -(v.vx * nx + v.vz * nz));   // (the vehicle's speed into you)
    if (v.calm || closing < V_MIN) continue;
    // knock: out of the box, thrown along its line and up (peoplehits.js launchFor), a strike from 35, the rescue at 45
    pl.pos.x += nx * (pen + 0.05); pl.pos.z += nz * (pen + 0.05);
    double vs2 = std::hypot(v.vx, v.vz) + 1e-6;
    double tx = v.vx / vs2 * 0.8 + nx * 0.2, tz = v.vz / vs2 * 0.8 + nz * 0.2, tl = std::hypot(tx, tz);
    tx /= tl; tz /= tl;
    double kmh = closing * 3.6;
    double vy = std::sqrt(2 * 9.81 * clamp((kmh - 8) * 0.045, 0, 3.4)), vh = std::min(10.0, 1.2 + closing * 0.36);
    int side = (v.vx / vs2) * nz - (v.vz / vs2) * nx >= 0 ? 1 : -1;
    bool strike = closing >= SOFT;
    pl.knockDown(side, dvec3(tx * std::max(3.0, vh), std::max(1.6, vy), tz * std::max(3.0, vh)), kmh >= 25 ? 1 : kmh >= 15 ? 2 : 0, strike);
    pl.shake(clamp(0.8 + closing / 18, 1, 2.3));
    safeUntil_ = c_.now + SAFE_S;
    hit_.pending = true; hit_.strike = strike; hit_.rescue = closing >= HARD; hit_.kmh = int(std::round(kmh)); hit_.what = v.what;
    SL_INFO("hit by a %s at %.0f km/h (%s)", v.what, kmh, hit_.rescue ? "rescue" : strike ? "strike" : "bump");
    return;
  }
}
// (they call the police, and what it costs stands on the ticket)
void Police::peopleHits(double) {
  if (!c_.driving || !c_.folk) return;
  Drive& d = *c_.drive;
  double sp = d.speed();
  if (sp < 8 / 3.6) return;
  c_.folk->near(d.pos(), 6, nearTmp_);
  for (int i : nearTmp_) {
    const dvec3& p = c_.folk->pos(i);
    double nx, nz, pen;
    if (!circleObb(p.x, p.z, PERSON_R, d.pos().x, d.pos().z, d.yaw(), d.halfWidth(), d.halfLen(), nx, nz, pen)) continue;
    dvec2 v = d.vel();
    double kmh = sp * 3.6;
    c_.folk->knock(i, v.x * 0.8 + nx * 2, v.y * 0.8 + nz * 2);
    if (c_.now - fineT_ > 5) {
      fineT_ = c_.now;
      c_.flash("You knocked somebody over", 1);
      hitT_ = -1e9;
      callFor("a pedestrian was hit", std::max(kmh, TRIGGER_KMH));
    }
  }
}

} // namespace sl
