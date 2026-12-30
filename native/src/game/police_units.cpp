// The patrol cars of the police system: what they can see, where they come from, where they drive.
#include "game/police.h"
#include "game/police_tuning.h"
#include "core/log.h"
#include "game/drive.h"
#include "game/people.h"
#include "game/traffic.h"
#include "player/player.h"
#include "world/scenery.h"
#include "world/snowtrails.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>

namespace sl {
using namespace police;

namespace {
double flat(const dvec3& a, const dvec3& b) { return std::hypot(a.x - b.x, a.z - b.z); }
dvec3 ahead(double yaw) { return dvec3(std::sin(yaw), 0, std::cos(yaw)); }
dvec3 left(double yaw) { return dvec3(std::cos(yaw), 0, -std::sin(yaw)); }
}

dvec3 Police::you() const { return c_.driving && c_.drive ? c_.drive->pos() : c_.player->pos - dvec3(0, c_.sledding ? 0.55 : 0, 0); }   // (on the ground: on a snowmobile your place is the seat)
double Police::yourYaw() const { return c_.driving && c_.drive ? c_.drive->yaw() : c_.player->heading; }
double Police::yourSpeed() const { return c_.driving && c_.drive ? c_.drive->speed() : c_.sledding ? youV_ : c_.riding ? 0 : c_.player->speed(); }
bool Police::besideYou(dvec3& at, double& half) const {
  const bool car = c_.driving && c_.drive;
  if (!car && !c_.sledding) return false;
  half = car ? c_.drive->halfWidth() : 0.55;
  at = you() + left(yourYaw()) * (half + 0.55) + ahead(yourYaw()) * 0.05;
  return true;
}
bool Police::offRoad() const { const dvec3 p = you(); return net_.nearest(p.x, p.z, 20) < 0; }

// ------------------------------------------------------------------- what they see
bool Police::clearLine(const dvec3& a, const dvec3& b) const {
  const double L = glm::length(b - a);
  if (L < 1) return true;
  // (inside the same tunnel, or both outside)
  const RoadTunnel *ta = c_.transport->inRoadTunnel(a.x, a.z, a.y), *tb = c_.transport->inRoadTunnel(b.x, b.z, b.y);
  if (ta != tb) return false;
  if (ta) return true;
  const int n = std::clamp(int(L / 3.5), 2, 90);
  int veil = 0;
  const Tree* last = nullptr;
  for (int i = 1; i < n; i++) {
    const dvec3 q = glm::mix(a, b, double(i) / n);
    if (c_.world->height(q.x, q.z) > q.y + 0.15) { hider_ = {q.x, q.z, 1, c_.world->height(q.x, q.z) - q.y}; return false; }
    // a tree or two hide nobody, a wood does
    const Tree* t = c_.scenery->treeAt(q.x, q.z, 1.6, false);
    if (t && t != last && q.y < double(t->y) + 12) { last = t; if (++veil >= 4) { hider_ = {q.x, q.z, 2, 0}; return false; } }
    if (const auto* near = c_.scenery->collidersNear(q.x, q.z)) for (int k : *near) {
      const Collider& c = c_.scenery->colliders()[size_t(k)];
      if (c.r >= 0 || c.soft || c.rail || std::min(c.hw, c.hd) < 0.9 || c.top < q.y) continue;
      const double co = std::cos(c.rot), si = std::sin(c.rot), dx = q.x - c.x, dz = q.z - c.z;   // (rot = -yaw)
      if (std::fabs(dx * co + dz * si) < c.hw && std::fabs(-dx * si + dz * co) < c.hd) { hider_ = {c.x, c.z, 3, c.top - q.y, c.hw, c.hd}; return false; }
    }
  }
  return true;
}

bool Police::canSee(const Unit& u, const dvec3& p, double range) const {
  // (at night and in thick snowfall not as far; a lit car shows up)
  range *= (1 - (c_.driving ? 0.18 : 0.38) * double(c_.night)) * (1 - 0.45 * double(c_.snowing));
  const bool foot = u.man && u.man->onFoot();
  const dvec3 e = foot ? u.man->eyes() : u.car.pos + dvec3(0, 1.35, 0), t = p + dvec3(0, 1.0, 0);
  const double d = glm::length(t - e);
  if (d < 3) return true;
  const double y = foot ? u.man->yaw : u.car.yaw, front = ((t.x - e.x) * std::sin(y) + (t.z - e.z) * std::cos(y)) / d;
  if (front < -0.1 && !fleeing_) range *= 0.35;   // (behind them: only the mirrors)
  return d < range && clearLine(e, t);
}

void Police::looks(double dt) {
  const bool away = rooms_.inside() || aboard();   // (in a house, a gondola, a train: out of sight)
  const dvec3 p = you();
  for (Unit& u : units_) {
    if ((u.losT -= dt) > 0) continue;
    u.losT = 0.18 + rnd() * 0.08;
    u.sees = !u.leaving && !away && canSee(u, p, level(std::max(1, stars())).sightR);
  }
}

// somebody near enough to have seen it: a passer-by, a driver, a patrol
bool Police::witness(const dvec3& p) const {
  const dvec3 at = p + dvec3(0, 1.2, 0);
  for (const Unit& u : units_) if (!u.leaving && u.sees) return true;
  if (c_.folk) {
    c_.folk->near(p, 45, nearTmp_);
    for (size_t i = 0; i < nearTmp_.size() && i < 8; i++) if (!c_.folk->down(nearTmp_[i]) && clearLine(c_.folk->pos(nearTmp_[i]) + dvec3(0, 1.6, 0), at)) return true;
  }
  if (c_.traffic) for (const Traffic::Car& c : c_.traffic->list) {
    if (c.mode != Traffic::Car::Mode::Road || std::hypot(c.x - p.x, c.z - p.z) > 70) continue;
    if (clearLine(dvec3(c.x, c.y + 1.3, c.z), at)) return true;
  }
  return false;
}

bool Police::inView(const dvec3& p) const {
  const dvec3 e = p + dvec3(0, 1.2, 0) - camPos_;
  const double d = glm::length(e);
  if (d < 40) return true;
  if (d > 600 || glm::dot(e / d, dvec3(camDir_)) < 0.5) return false;
  return clearLine(camPos_, p + dvec3(0, 1.2, 0));
}

// ------------------------------------------------------------------- where they come from
void Police::ensureNet() {
  if (net_.roads() == c_.transport->roads.size()) return;
  net_.build(*c_.transport);
  SL_INFO("police: %zu roads joined up, %zu points", net_.roads(), net_.nodes().size());
}

int Police::randomNode(const dvec3& p, double dMin, double dMax, const dvec3* away) {
  const std::vector<RoadNet::Node>& N = net_.nodes();
  if (N.empty()) return -1;
  const int from = net_.nearest(p.x, p.z, 120);
  std::vector<dvec3> way;
  for (int t = 0; t < 4; t++) {
    int best = -1;
    double bs = -1e18;
    for (int k = 0; k < 60; k++) {
      const int i = std::min(int(rnd() * double(N.size())), int(N.size()) - 1);
      const double d = std::hypot(N[size_t(i)].x - p.x, N[size_t(i)].z - p.z);
      double s = rnd() * 60;
      if (d < dMin) s -= (dMin - d) * 2;
      if (d > dMax) s -= d - dMax;
      if (away) s += 0.5 * std::min(400.0, std::hypot(N[size_t(i)].x - away->x, N[size_t(i)].z - away->z));
      if (s > bs) { bs = s; best = i; }
    }
    if (from < 0 || net_.route(from, 0, best, way)) return best;
  }
  return -1;
}

void Police::addUnit(const dvec3& p, double yaw, double v, bool patrol) {
  units_.emplace_back();
  Unit& u = units_.back();
  u.id = ++unitId_;
  u.patrol = patrol;
  u.flash = rnd();
  u.car.place(p, yaw, v);
  static const PeopleKind NOBODY{};
  u.man = std::make_unique<Officer>();
  u.man->init(*c_.world, *c_.scenery, c_.people && c_.people->officer >= 0 ? c_.people->kindOf(c_.people->officer) : NOBODY);
  u.man->car(u.car.matrix(), yaw, 0);
  u.man->sit();
  while (slotPlates_.size() < units_.size()) slotPlates_.push_back("VS " + std::to_string(11700 + (plateN_++ * 37) % 300));   // (police.js policePlate)
  // (a plate no other car out there has)
  for (const std::string& q : slotPlates_) {
    bool used = false;
    for (size_t i = 0; i + 1 < units_.size(); i++) used = used || units_[i].plate == q;
    if (!used) { u.plate = q; break; }
  }
}

// a car on its way to you: along the roads, from out of your sight, behind you if there is a road
void Police::spawnUnit() {
  ensureNet();
  const dvec3 p = you();
  const bool first = !fleeing_;   // (called to a stop: from round the corner)
  const double dMin = first ? 130 : 240, dMax = first ? 280 : 420;
  const dvec3 f = ahead(yourYaw());
  const std::vector<RoadNet::Node>& N = net_.nodes();
  std::vector<std::pair<double, int>> cs;
  for (size_t i = 0; i < N.size(); i += 2) {
    const double dx = N[i].x - p.x, dz = N[i].z - p.z, d = std::hypot(dx, dz);
    if (d < dMin || d > 2500) continue;
    cs.push_back({-(dx * f.x + dz * f.z) / d * 1.2 + rnd() * 0.6 - (d > dMax ? 4 + (d - dMax) / 200 : first ? d / 250 : 0), int(i)});
  }
  std::sort(cs.begin(), cs.end(), [](const std::pair<double, int>& a, const std::pair<double, int>& b) { return a.first > b.first; });
  const int goal = net_.nearest(p.x, p.z, 500);
  std::vector<dvec3> way;
  dvec3 at(p.x - f.x * 240, 0, p.z - f.z * 240);
  double yaw = std::atan2(f.x, f.z);
  bool road = false;
  for (int pass = 0; pass < 2 && !road; pass++)
    for (size_t k = 0; k < cs.size() && k < 30 && !road; k++) {
      const RoadNet::Node& q = N[size_t(cs[k].second)];
      const dvec3 o(q.x, q.y, q.z);
      if (pass == 0 && inView(o)) continue;
      bool taken = false;
      for (const Unit& u : units_) taken = taken || flat(u.car.pos, o) < 14;
      if (c_.traffic) for (const Traffic::Car& c : c_.traffic->list) taken = taken || (c.mode != Traffic::Car::Mode::Gone && std::hypot(c.x - o.x, c.z - o.z) < 14);
      if (taken) continue;
      if (goal >= 0) {
        if (!net_.route(cs[k].second, std::atan2(p.x - o.x, p.z - o.z), goal, way) || way.size() < 3) continue;
        double l = 0;
        for (size_t i = 1; i < way.size(); i++) l += flat(way[i], way[i - 1]);
        if (pass == 0 && l > 2.4 * flat(o, p) + 120) continue;   // (the long way round the mountain)
        at = way[0]; yaw = std::atan2(way[1].x - way[0].x, way[1].z - way[0].z);
      } else { at = o; yaw = std::atan2(q.dx, q.dz); }
      road = true;
    }
  at.y = c_.world->groundHeight(at.x, at.z, (road ? at.y : p.y + 50) + 1);
  addUnit(at, yaw, 14, false);
  SL_INFO("police: unit %zu out %s at (%.0f, %.0f), %.0f m from you at (%.0f, %.0f)%s", units_.size(), road ? "on the roads" : "over the snow", at.x, at.z, flat(at, p), p.x, p.z,
          N.empty() ? " - NO ROADS LOADED" : "");
}

// a patrol on its round, some way off
void Police::spawnPatrol() {
  ensureNet();
  const dvec3 p = you();
  if (net_.nearest(p.x, p.z, 350) < 0) return;
  for (int k = 0; k < 6; k++) {
    const int i = randomNode(p, 190, 420, nullptr);
    if (i < 0) return;
    const RoadNet::Node& q = net_.nodes()[size_t(i)];
    dvec3 o(q.x - q.dz * 1.6, q.y, q.z + q.dx * 1.6);
    bool taken = flat(o, p) < 150 || inView(o);
    if (c_.traffic) for (const Traffic::Car& c : c_.traffic->list) taken = taken || (c.mode != Traffic::Car::Mode::Gone && std::hypot(c.x - o.x, c.z - o.z) < 16);
    if (taken) continue;
    o.y = c_.world->groundHeight(o.x, o.z, o.y + 1);
    addUnit(o, std::atan2(q.dx, q.dz), 10, true);
    return;
  }
}

// ------------------------------------------------------------------- where they drive
void Police::blockers(const Unit& me, bool withYou, std::vector<Blocker>& out) const {
  out.clear();
  const dvec3& o = me.car.pos;
  auto near = [&](double x, double z, double r) { return std::hypot(x - o.x, z - o.z) < r; };
  if (c_.traffic) for (const Traffic::Car& c : c_.traffic->list)
    if (c.mode != Traffic::Car::Mode::Gone && near(c.x, c.z, 90)) out.push_back({c.x, c.z, c.yaw, c.w / 2, c.l / 2, c.v});
  for (const Obb& b : buses_) if (near(b.x, b.z, 90)) out.push_back({b.x, b.z, b.yaw, b.hw, b.hd, 4});
  if (c_.drive) for (const Drive::Parked& e : c_.drive->parked) if (!e.driving && near(e.x, e.z, 60)) out.push_back({e.x, e.z, e.yaw, 0.97, e.length / 2, 0});
  for (const Unit& u : units_) {
    if (&u == &me) continue;
    if (near(u.car.pos.x, u.car.pos.z, 80)) out.push_back({u.car.pos.x, u.car.pos.z, u.car.yaw, PatrolCar::HALF_W, PatrolCar::HALF_L, u.car.v});
    if (u.man && u.man->away() && near(u.man->pos.x, u.man->pos.z, 60)) out.push_back({u.man->pos.x, u.man->pos.z, 0, 0.35, 0.35, 0, true});
  }
  if (c_.driving && c_.drive) {
    if (withYou) { const dvec3 p = c_.drive->pos(); out.push_back({p.x, p.z, c_.drive->yaw(), c_.drive->halfWidth(), c_.drive->halfLen(), c_.drive->speed()}); }
  } else if (c_.sledding) out.push_back({c_.player->pos.x, c_.player->pos.z, yourYaw(), 0.55, 1.5, youV_, true});
  else if (!c_.riding && !rooms_.inside()) out.push_back({c_.player->pos.x, c_.player->pos.z, 0, 0.4, 0.4, 0, true});
  if (c_.folk) {
    c_.folk->near(o, 40, nearTmp_);
    for (int i : nearTmp_) if (!c_.folk->down(i)) out.push_back({c_.folk->pos(i).x, c_.folk->pos(i).z, 0, 0.3, 0.3, 0, true});
  }
}

void Police::to(Unit& u, const PatrolCar::Order& o, double dt, bool withYou) {
  blockers(u, withYou, near_);
  u.car.drive(dt, o, net_, *c_.world, *c_.scenery, near_);
}

// up behind you (it came from behind) or nose to nose on its own side of the road, and there it stands
void Police::pullUp(Unit& u, double dt) {
  PatrolCar::Order o;
  const dvec3 p = you();
  o.goal = p;
  const double far = flat(u.car.pos, p);
  o.hot = far > 80 || (far < 30 && u.car.v > 7);   // (or you stopped short in front of it: hard on the brakes)
  if (!c_.driving) { o.stop = 9.5; o.speed = far < 40 ? 8 : far < 100 ? 16 : 25; to(u, o, dt, true); return; }
  const double Y = c_.drive->yaw(), L = c_.drive->halfLen() + PatrolCar::HALF_L;
  const dvec3 f = ahead(Y), s = left(Y), d = u.car.pos - p;
  const double along = d.x * f.x + d.z * f.z, side = d.x * s.x + d.z * s.z;
  if (!u.sided) { u.sided = true; u.front = along > L * 0.6 && std::cos(u.car.yaw - Y) < 0.2; }
  // (close up already: it stays where it is, no shunting back and forth for a tidy gap)
  const double gap = std::fabs(along) - L;
  const bool straight = std::fabs(std::sin(u.car.yaw - Y)) < 0.14 && std::fabs(side) < 2.6;
  if (gap > 0.6 && std::fabs(side) < 3.4 && (gap < 2.6 || (gap < 5.4 && straight))) { u.car.hold(dt, *c_.world); return; }
  o.goal = u.front ? p + f * (L + 5.0) + s * 2.2 : p - f * (L + 4.6) + s * 0.35;
  o.hasFace = true; o.face = u.front ? Y + PI : Y;
  o.stay = u.front || along <= 0;   // (behind you it stays behind you)
  o.stop = 0.5; o.speed = far > 110 ? 26 : far > 45 ? 17 : 11;
  to(u, o, dt, true);
}

void Police::drive(Unit& u, size_t i, int rank, double dt) {
  u.ramT -= dt;
  if (arrestT_ >= 0) { u.siren = false; u.blue = true; u.car.hold(dt, *c_.world); return; }
  if (u.leaving) { leave(u, dt); return; }
  if (u.patrol) { u.siren = u.blue = false; round(u, dt); return; }
  u.blue = true;
  if (u.man->away()) { u.siren = false; u.car.hold(dt, *c_.world); return; }
  const Level& L = level(std::max(1, stars()));
  const dvec3 p = you();
  const double d = flat(u.car.pos, p), v = yourSpeed();
  const bool known = spotted_ && !searching_;   // (they know where you are)
  PatrolCar::Order o;
  if (!known) {
    // to where it happened / where you were seen last, then the roads round about it
    u.siren = !spotted_;
    if (u.goal < 0 || (u.goalT -= dt) <= 0 || (u.goal < int(net_.nodes().size()) && std::hypot(net_.nodes()[size_t(u.goal)].x - u.car.pos.x, net_.nodes()[size_t(u.goal)].z - u.car.pos.z) < 14)) {
      const bool there = flat(u.car.pos, lastSeen_) < 26 || u.car.there();
      if (u.goal < 0 && rank == 0 && !there) { o.goal = lastSeen_; o.stop = 11; }
      else { u.goal = randomNode(lastSeen_, 50, 240, nullptr); u.goalT = 25; }
    }
    if (u.goal >= 0) { const RoadNet::Node& q = net_.nodes()[size_t(u.goal)]; o.goal = dvec3(q.x, q.y, q.z); o.stop = 6; }
    else if (o.stop <= 0) { o.goal = lastSeen_; o.stop = 11 + 5.0 * rank; }
    o.hot = !spotted_;
    o.speed = spotted_ ? 15 : 27;
    if (!c_.driving && d < 30) o.speed = std::min(o.speed, 7.0);
    to(u, o, dt, true);
    return;
  }
  u.goal = -1;
  if (!fleeing_) {
    if (pulled_ || v * 3.6 < STOP_KMH) {
      u.siren = d > 80;
      if (!pulled_ || int(i) == lead_) { pullUp(u, dt); return; }
      if (d < 32) { u.car.hold(dt, *c_.world); return; }
      o.goal = p; o.stop = 24; o.speed = 12;
      to(u, o, dt, true);
      return;
    }
    u.sided = false;
    // behind you at a distance, at your speed
    u.siren = d > 90 || asked_ > 0;
    if (!c_.driving) { o.goal = p; o.stop = 10; o.speed = d < 40 ? 7 : 24; o.hot = d > 80; to(u, o, dt, true); return; }
    const double gap = std::max(11.0, 5 + 0.9 * v);
    const dvec2 w = c_.drive->vel();
    o.goal = p + (v > 1 ? dvec3(w.x, 0, w.y) / v : ahead(yourYaw())) * 3.0;
    o.pass = std::max(1.0, v);
    o.speed = std::clamp(v + std::min(16.0, (d - gap) * (d < gap ? 1.1 : 0.35)), 0.0, std::min(V_TOP, L.vRoad));
    o.hot = d > 50 || v > 16;
    o.direct = d < 120 && offRoad();
    to(u, o, dt, false);
    return;
  }
  // ---- the chase
  u.sided = false;
  u.siren = true;
  o.hot = true;
  o.goal = p;
  if (!c_.driving) {
    // (never into you on foot: it stops short, and the officer gets out)
    o.stop = 9 + 4.0 * rank; o.speed = d < 30 ? 7 : d < 70 ? 14 : std::min(V_TOP, L.vRoad);
    if (d < 14 && rank == 0) { u.car.hold(dt, *c_.world); return; }
    if (u.cutT > 0) u.cutT -= dt;
    else if (u.jamT > 6 && u.cuts < 3 && d > 30 && d < 260) { u.cutT = 9; u.jamT = 0; u.cuts++; SL_INFO("police: unit %d has its way shut by the traffic at (%.0f, %.0f): over the snow", u.id, u.car.pos.x, u.car.pos.z); }
    if (u.cutT > 0) { o.direct = true; o.speed = std::min(o.speed, 11.0); }
    to(u, o, dt, true);
    return;
  }
  if (v < 2 && d < 28) { o.stop = 5.4 + 1.6 * rank; o.speed = 9; to(u, o, dt, true); return; }   // (you stand: round your car)
  // the road speed far off, the rubber band closing in, rams when close (a PIT at the rear quarter)
  // (police.js chase: the road speed with the rubber band (boost: far behind you, faster), V_OFF over the snow; close
  // in, the speed it needs to stop by you: it never crawled in at your speed from 200 m away, Nov 2026 the user:
  // "I waited 1 min and didn't see them")
  const bool off = offRoad();
  double want = off && d < 130 ? V_OFF : std::min(V_TOP, L.vRoad * (1 + L.catchUp * std::clamp((d - 90) / 220, 0.0, 1.0)));
  if (d < 60) want = std::min(want, v + L.ramExtra + std::sqrt(10 * std::max(0.0, d - 8)));
  if (d < 25 && u.ramT <= 0) {
    const double y = c_.drive->yaw();
    o.goal = p - ahead(y) * 1.6 + left(y) * (i % 2 ? 1.2 : -1.2);
    if (d < 6) {
      u.ramT = L.ramGap;
      const double k = std::clamp((u.car.v - v) / 12, 0.0, 1.0);
      if (k > 0.15) slam("RAMMED", "", 0.2 + 0.5 * k);
      // (police.js impact: a big one: a short slow motion, single player only)
      if (!c_.online && std::clamp((u.car.v - 8) / 26.0, 0.0, 1.0) > 0.38 && c_.now - slowT_ > 5 && c_.slowMo && c_.slowMo(0.3, 0.03, 0.25, 0.22, "police")) slowT_ = c_.now;
    }
  } else if (d < 25) want = std::min(want, v + 1);   // (after a ram it drops back before the next)
  o.speed = want;
  o.pass = std::max(1.0, v);
  o.direct = off && d < 130;
  // (its way shut by standing traffic, a queue behind a bus right across the junction: they backed up and tried the same
  // way again for two minutes. Off the road then and over the snow to you, for a while)
  if (u.cutT > 0) u.cutT -= dt;
  else if (u.jamT > 6 && u.cuts < 3 && d < 260) { u.cutT = 9; u.jamT = 0; u.cuts++; SL_INFO("police: unit %d has its way shut by the traffic at (%.0f, %.0f): over the snow", u.id, u.car.pos.x, u.car.pos.z); }
  if (u.cutT > 0) { o.direct = true; o.speed = std::min(o.speed, V_OFF); }
  to(u, o, dt, false);
}

// it is over: the officer in, the lights off, and off down the road like anybody else
void Police::leave(Unit& u, double dt) {
  u.siren = false;
  if (u.man->away()) { u.car.hold(dt, *c_.world); return; }
  u.blue = false;
  const dvec3 p = you();
  if (u.goal < 0 || (u.goalT -= dt) <= 0 || u.car.there()) { u.goal = randomNode(u.car.pos, 250, 900, &p); u.goalT = 60; }
  PatrolCar::Order o;
  o.speed = 12.5;
  if (u.goal >= 0) { const RoadNet::Node& q = net_.nodes()[size_t(u.goal)]; o.goal = dvec3(q.x, q.y, q.z); o.stop = 4; }
  else { dvec3 w = u.car.pos - p; w.y = 0; const double l = glm::length(w); o.goal = u.car.pos + (l > 1 ? w / l : ahead(u.car.yaw)) * 80.0; o.direct = true; }
  to(u, o, dt, true);
  const double d = std::min(glm::length(u.car.pos - camPos_), glm::length(u.car.pos - p));
  u.gone = d > 420 || (d > 140 && !inView(u.car.pos));
}

void Police::round(Unit& u, double dt) {
  if (u.goal < 0 || (u.goalT -= dt) <= 0 || u.car.there()) { u.goal = randomNode(you(), 80, 420, nullptr); u.goalT = 70; }
  if (u.goal < 0) { u.gone = true; return; }
  const RoadNet::Node& q = net_.nodes()[size_t(u.goal)];
  PatrolCar::Order o;
  o.goal = dvec3(q.x, q.y, q.z); o.stop = 5;
  const int lim = std::abs(c_.transport->speedLimitAt(u.car.pos.x, u.car.pos.z));
  o.speed = std::clamp((lim ? lim : 50) * 0.9 / 3.6, 7.0, 17.0);
  to(u, o, dt, true);
  const double d = glm::length(u.car.pos - you());
  if (d > 700 || (d > 480 && !inView(u.car.pos))) u.gone = true;
}

void Police::stepUnits(double dt) {
  const dvec3 p = you();
  std::vector<std::pair<double, size_t>> by;
  for (size_t i = 0; i < units_.size(); i++) if (!units_[i].leaving && !units_[i].patrol) by.push_back({flat(units_[i].car.pos, p), i});
  std::sort(by.begin(), by.end());
  std::vector<int> rank(units_.size(), 9);
  for (size_t k = 0; k < by.size(); k++) rank[by[k].second] = int(k);
  Collider mine;
  if (c_.sledding) { mine.x = p.x; mine.z = p.z; mine.hw = 0.55; mine.hd = 1.4; mine.rot = -yourYaw(); mine.top = p.y + 1.1; }
  if (c_.driving && c_.drive) { mine.x = p.x; mine.z = p.z; mine.hw = c_.drive->halfWidth(); mine.hd = c_.drive->halfLen(); mine.rot = -c_.drive->yaw(); mine.top = p.y + 1.5; }
  for (size_t i = 0; i < units_.size(); i++) {
    Unit& u = units_[i];
    u.flash += dt;
    drive(u, i, rank[i], dt);
    u.man->car(u.car.matrix(), u.car.yaw, u.car.steer);
    u.man->yours(c_.driving || c_.sledding ? &mine : nullptr);
    if (u.duty == Duty::Run) runner(u, dt);
    if (arrestT_ >= 0 && u.duty != Duty::Cuffs && u.man->onFoot()) { u.man->stay(); u.man->look(p + dvec3(0, 1.3, 0)); u.man->hands(OfficerHands::Belt); }
    else if (u.duty == Duty::Farewell) farewell(u, dt);
    else if ((u.duty == Duty::None || u.duty == Duty::Back) && u.man->away()) {
      u.man->getIn(u.duty == Duty::Back && fleeing_);
      // (a long way back and nobody looking)
      u.backT += dt;
      if (((glm::length(u.man->pos - camPos_) > 60 && flat(u.man->pos, u.car.pos) > 25) || u.backT > 40) && !inView(u.man->pos)) u.man->sit();
    } else u.backT = 0;
    if (u.duty == Duty::Back && u.man->inCar()) u.duty = Duty::None;
    // (shut in by the traffic, far from you and where you cannot see it: another one comes in its place)
    if (u.car.there() || u.man->away() || arrestT_ >= 0 || std::hypot(u.car.pos.x - u.jamX, u.car.pos.z - u.jamZ) > 8) { u.jamT = 0; u.jamX = u.car.pos.x; u.jamZ = u.car.pos.z; }
    else if ((u.jamT += dt) > 12 && flat(u.car.pos, p) > 60 && !inView(u.car.pos)) {
      SL_INFO("police: unit %d shut in at (%.0f, %.0f) for %.0f s, taken off", u.id, u.car.pos.x, u.car.pos.z, u.jamT);
      u.gone = true;
    }
    u.man->update(dt, camPos_);
    if (c_.trails && glm::length(u.car.pos - camPos_) < 70) {
      if (std::fabs(u.car.v) > 0.2) c_.trails->vehicle(700 + u.id % 200, u.car.pos, u.car.yaw, 0);
      if (u.man->onFoot() && u.man->v < 3) c_.trails->npc(90000 + u.id % 200, u.man->pos, false);   // (faster than that it takes him for a skier)
    }
  }
  for (size_t i = 0; i < units_.size();) {
    if (!units_[i].gone) { i++; continue; }
    units_.erase(units_.begin() + long(i));
    for (int* k : {&lead_, &cuffer_}) { if (*k == int(i)) *k = -1; else if (*k > int(i)) (*k)--; }
  }
}

} // namespace sl
