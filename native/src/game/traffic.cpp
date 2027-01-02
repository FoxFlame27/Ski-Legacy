#include "game/traffic.h"
#include "game/car_dyn.h"
#include "game/scenefx.h"
#include "core/log.h"
#include "game/drive.h"
#include "game/people.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace sl {

namespace {
constexpr int N_CARS = 12, N_SCENIC = 6;
constexpr double SIM_R = 600, SHOW_R = 300, LOD_R = 70, LANE = 1.6, END_KEEP = 95, TURN_LEAD = 8.5, TURN_OUT = 10, OFF_TURN = 0.22, NEAR_WANT = 6, STUCK_T = 300;
constexpr double PEOPLE_R = 70;   // (traffic.js: the people go with the detailed model)
constexpr double HEAD = 1.7, BRK = 3.0, V_MAX = 150 / 3.6;
double lookFor(double v) { return 30 + v * HEAD + (v * v) / (2 * BRK); }
double followV(double room, double vl = 0) {
  if (room <= 0) return 0;
  double q = vl * vl + 2 * BRK * (room - HEAD * vl);
  return std::min(vl + room * 0.7, q > 0 ? std::sqrt(q) : 0.0);
}
// cars.js CAR_WEIGHT (the user's spawn rates)
double weightOf(const std::string& n) {
  if (n == "car_lamborghini_huracan") return 1.0 / 240;
  if (n == "car_mercedes_sls") return 1.0 / 225;
  if (n == "car_toyota_gr_yaris") return 1.0 / 80;
  if (n == "car_mercedes_gls") return 1.0 / 50;
  if (n == "car_porsche_taycan") return 1.0 / 40;
  if (n == "car_audi_rs6" || n == "car_audi_etron_gt") return 1.0 / 25;
  if (n == "car_bmw_x3") return 0.15;
  return (1 - (1.0 / 240 + 1.0 / 225 + 1.0 / 80 + 1.0 / 50 + 1.0 / 40 + 2.0 / 25 + 0.15)) / 2;
}
// mulberry32 (noise.js): seeded draws, the same cars every session
double mulberry(uint32_t a) {
  a += 0x6D2B79F5u;
  uint32_t t = a;
  t = (t ^ (t >> 15)) * (t | 1u);
  t ^= t + (t ^ (t >> 7)) * (t | 61u);
  return double((t ^ (t >> 14)) & 0xffffffffu) / 4294967296.0;
}
// the speed a driver wants (speedlimits.js roadTarget); bend: the grip's share of the planned bend speed (car_dyn.h, as
// your own tyres have it)
double roadTarget(const Road& r, double s, int dir, double f, double bend) {
  if (r.limF.empty()) return 13.9 * f;
  int i = r.indexAt(s), j = dir > 0 ? i : std::min(r.n - 1, i + 1);
  return std::min({V_MAX, double(dir > 0 ? r.limF[size_t(j)] : r.limB[size_t(j)]) * f, double(dir > 0 ? r.vcF[size_t(j)] : r.vcB[size_t(j)]) * bend});
}
} // namespace

void Traffic::setIcy(double icy) { bend_ = bendFactor(icy); pace_ = paceFactor(icy); }

void Traffic::init() {
  for (size_t i = 0; i < t_.roads.size(); i++) {
    const Road& r = t_.roads[i];
    if (r.n < 4 || r.depot) continue;
    if (r.scenic) { if (!r.ring && r.length > 300) scenic_.push_back(int(i)); continue; }   // (the scenic network: its own cars)
    (r.access ? access_ : main_).push_back(int(i));
  }
  // main roads whose ends meet (the village's Dorfstrasse runs on from the Legacy Village stop's end of the valley road)
  links_.assign(t_.roads.size() * 2, {});
  for (int a : main_)
    for (int b : main_) {
      if (a == b || !(t_.roads[size_t(a)].village || t_.roads[size_t(b)].village)) continue;
      const Road& A = t_.roads[size_t(a)];
      const Road& B = t_.roads[size_t(b)];
      for (int ea = 0; ea < 2; ea++)
        for (int eb = 0; eb < 2; eb++) {
          const size_t ia = ea ? size_t(A.n - 1) : 0, ib = eb ? size_t(B.n - 1) : 0;
          if (std::hypot(A.X[ia] - B.X[ib], A.Z[ia] - B.Z[ib]) < 3) links_[size_t(a) * 2 + size_t(ea)] = {b, eb != 0};
        }
    }
  for (size_t i = 0; i < t_.lots.size(); i++) { const Lot& L = t_.lots[i]; if (!L.building && !L.scenic && !L.impound && !L.bays.empty()) lots_.push_back(int(i)); }
  // junctions: where each access road meets a bus road (traffic.js constructor)
  for (int ai : access_) {
    const Road& r = t_.roads[size_t(ai)];
    if (r.heli) continue;
    double jx = r.X[size_t(r.n - 1)], jz = r.Z[size_t(r.n - 1)], bd = 1e18, bs = 0;
    int bm = -1;
    for (int mi : main_) { const Road& m = t_.roads[size_t(mi)]; for (int i = 0; i < m.n; i++) { double d = std::hypot(m.X[size_t(i)] - jx, m.Z[size_t(i)] - jz); if (d < bd) { bd = d; bm = mi; bs = m.S[size_t(i)]; } } }
    int lot = -1;
    for (int li : lots_) if (std::hypot(t_.lots[size_t(li)].ex - r.X[0], t_.lots[size_t(li)].ez - r.Z[0]) < 12) lot = li;
    if (bm >= 0 && bd < 8) junctions_.push_back({ai, bm, bs, lot});
  }
  std::vector<std::string> names;
  for (const CarSpec& c : t_.cars) if (models_.car(c.name)) names.push_back(c.name);
  if (names.empty() || main_.empty()) { SL_WARN("traffic: no roads / car models"); return; }
  auto draw = [&](uint32_t k) {
    double sum = 0;
    for (auto& n : names) sum += weightOf(n);
    double a = mulberry(k * 7919 + 17) * sum;
    for (auto& n : names) { a -= weightOf(n); if (a < 0) return n; }
    return names.back();
  };
  int nCars = N_CARS + (scenic_.empty() ? 0 : N_SCENIC);   // (traffic.js: every car; the preset's share is how many stay round you)
  for (int k = 0; k < nCars; k++) {
    Car c;
    c.name = draw(uint32_t(k < N_CARS ? k : 1000 + k - N_CARS));
    c.vm = models_.car(c.name);
    const CarSpec* sp = t_.car(c.name);
    c.l = sp ? sp->length : 4.7; c.w = sp ? sp->size.x : 1.9;
    c.drv = 0.92 + mulberry(uint32_t(k * 131 + 7)) * 0.34;   // traffic.js DRV: this driver's own pace
    c.vmax = 30;
    c.scenic = k >= N_CARS;
    c.crew = uint32_t(k) * 2654435761u + 99u;
    list.push_back(c);
  }
  for (size_t k = 0; k < list.size(); k++) spawn(list[k], dvec3(1e9), true);
  SL_INFO("traffic: %zu cars on %zu roads (%zu access roads, %zu junctions, %zu scenic roads)", list.size(), main_.size(), access_.size(), junctions_.size(), scenic_.size());
}

// seen from the camera? (traffic.js inSight: within d m and not behind it; the camera's own facing)
bool Traffic::inSight(double x, double z, double d) const {
  double dx = x - cam_.x, dz = z - cam_.z, dist = std::hypot(dx, dz);
  if (dist > d) return false;
  return dist < 40 || (dx * camFwd_.x + dz * camFwd_.z) / dist > -0.15;
}

// on a bus road somewhere around you (150-420 m away), out of sight, clear of the other cars (traffic.js recycle)
bool Traffic::recycle(Car& c, const dvec3& player) {
  if (main_.empty()) return false;
  for (int tries = 0; tries < 90; tries++) {
    int ri = main_[size_t(rnd() * main_.size()) % main_.size()];
    const Road& r = t_.roads[size_t(ri)];
    if (r.length < 2 * END_KEEP + 30) continue;
    double s = END_KEEP + 10 + rnd() * std::max(1.0, r.length - 2 * END_KEEP - 20);
    RoadPoint p = roadAt(r, s);
    double d = std::hypot(p.x - player.x, p.z - player.z);
    if (d < 150 || d > 420 || inSight(p.x, p.z)) continue;
    bool crowded = false;
    for (const Car& o : list) crowded = crowded || (&o != &c && o.mode != Car::Mode::Gone && std::hypot(o.x - p.x, o.z - p.z) < 45);
    if (crowded) continue;
    putOnRoad(c, ri, s, rnd() < 0.5 ? 1 : -1, c.vmax * 0.8);
    return true;
  }
  return false;
}
void Traffic::putOnRoad(Car& c, int ri, double s, int dir, double v) {
  const Road& r = t_.roads[size_t(ri)];
  c.mode = Car::Mode::Road; c.road = ri; c.s = clamp(s, 2, r.length - 2); c.dir = dir; c.v = v; c.nextJ = -2; c.lot = c.bay = -1;
  c.legs.clear(); c.uturn = false; c.fixT = 0; c.yield = 0;
  c.off = c.offT = c.offQ = 0; c.pass = 0; c.trip = 120 + rnd() * 180; c.wdT = 0; c.wdX = c.wdZ = 1e18; c.crew = c.crew * 1664525u + 1013904223u;
  placeOnRoad(c);
}
// off the map for a moment (it comes back elsewhere, out of sight)
void Traffic::clearNear(const dvec3& p, double r, double wait) {
  for (Car& c : list)
    if (c.mode == Car::Mode::Road && std::hypot(c.x - p.x, c.z - p.z) < r) despawn(c, wait);
}

void Traffic::despawn(Car& c, double wait) {
  c.mode = Car::Mode::Gone; c.legs.clear(); c.uturn = false; c.wait = wait; c.lot = c.bay = -1; c.v = 0; c.kvx = c.kvz = c.kw = 0; c.wdT = 0; c.wdX = c.wdZ = 1e18;
}
// stuck: taken off and parked in a free bay of a car park out of your sight (it drives off from there later)
bool Traffic::toLot(Car& c) {
  despawn(c, 1 + rnd() * 4);
  std::vector<int> free;
  for (int li : lots_) {
    const Lot& L = t_.lots[size_t(li)];
    if (inSight(L.x, L.z)) continue;
    for (size_t b = 0; b < L.bays.size(); b++) {
      if (L.bays[b].taken) continue;
      bool busy = false;
      for (const Car& o : list) busy = busy || (&o != &c && o.lot == li && o.bay == int(b));
      if (!busy) { free.push_back(li); break; }
    }
  }
  if (free.empty()) return false;
  int li = free[size_t(rnd() * free.size()) % free.size()];
  const Lot& L = t_.lots[size_t(li)];
  for (size_t b = 0; b < L.bays.size(); b++) {
    if (L.bays[b].taken) continue;
    bool busy = false;
    for (const Car& o : list) busy = busy || (&o != &c && o.lot == li && o.bay == int(b));
    if (busy) continue;
    const Bay& bay = L.bays[b];
    c.mode = Car::Mode::Parked; c.lot = li; c.bay = int(b);
    c.x = bay.x; c.z = bay.z; c.yaw = std::atan2(bay.hx, bay.hz); c.y = world_.height(c.x, c.z) + 0.03;
    c.wait = 20 + rnd() * 40; c.v = 0;
    return true;
  }
  return false;
}

void Traffic::spawn(Car& c, const dvec3& player, bool first) {
  // a car park now and then (parked a while, then it drives out), else on a road away from you (never popping up)
  // (traffic.js spawn: at the start every other car parked, later 6 in 10; the scenic network's cars on their roads)
  if (!c.scenic && !lots_.empty() && (first ? ((&c - list.data()) % 2 == 1) : rnd() < 0.6)) {
    int li = lots_[size_t(rnd() * lots_.size()) % lots_.size()];
    Lot& L = t_.lots[size_t(li)];
    if (first || !inSight(L.x, L.z, 400)) for (size_t b = 0; b < L.bays.size(); b++) {
      Bay& bay = L.bays[b];
      if (bay.taken) continue;
      bool busy = false;
      for (auto& o : list) if (&o != &c && o.lot == li && o.bay == int(b)) busy = true;
      if (busy) continue;
      c.mode = Car::Mode::Parked; c.lot = li; c.bay = int(b);
      c.x = bay.x; c.z = bay.z; c.yaw = std::atan2(bay.hx, bay.hz); c.y = world_.height(c.x, c.z) + 0.03;
      c.wait = first ? 8 + rnd() * 40 : 4 + rnd() * 10; c.v = 0;
      return;
    }
  }
  const std::vector<int>& pool = c.scenic && !scenic_.empty() ? scenic_ : main_;
  for (int tries = 0; tries < 30; tries++) {
    int ri = pool[size_t(rnd() * pool.size()) % pool.size()];
    const Road& r = t_.roads[size_t(ri)];
    if (r.length < 2 * END_KEEP + 30) continue;
    double s = END_KEEP + 10 + rnd() * std::max(1.0, r.length - 2 * END_KEEP - 20);
    RoadPoint p = roadAt(r, s);
    double dp = std::hypot(p.x - player.x, p.z - player.z);
    if (!first && (dp < (c.scenic ? 150 : 220) || (c.scenic && dp > 700) || inSight(p.x, p.z))) continue;
    putOnRoad(c, ri, s, rnd() < 0.5 ? 1 : -1, c.vmax * 0.5);
    return;
  }
  c.mode = Car::Mode::Gone; c.wait = 5;
}

int Traffic::movingCount() const { int n = 0; for (auto& c : list) if (c.mode == Car::Mode::Road && c.v > 1) n++; return n; }

void Traffic::update(double dt, const dvec3& player, const Drive* you, const std::vector<Obb>& buses, const Camera& cam) {
  if (list.empty() || dt <= 0) return;
  cam_ = cam.pos;
  camFwd_ = dvec3(cam.forward());   // (the way the camera looks: what you see is never popped in or out)
  dt_ = dt;
  busV_.assign(buses.size(), dvec2(0));
  for (size_t i = 0; i < buses.size(); i++)
    if (busWas_.size() == buses.size() && glm::length(dvec2(buses[i].x, buses[i].z) - busWas_[i]) < 200 * std::max(dt, 0.02)) busV_[i] = (dvec2(buses[i].x, buses[i].z) - busWas_[i]) / dt;
  busWas_.resize(buses.size());
  for (size_t i = 0; i < buses.size(); i++) busWas_[i] = dvec2(buses[i].x, buses[i].z);
  dvec3 me = you && you->active() ? you->pos() : player;
  // traffic.js update, every 2 s: trips end out of sight, the watchdog, about six cars on the roads round you (the rest
  // spread over the network); the scenic network's cars come back on it near you when they are far out of sight
  recycleT_ -= dt;
  if (recycleT_ <= 0) {
    recycleT_ = 2;
    for (auto& c : list) {
      double dP = std::hypot(c.x - me.x, c.z - me.z);
      if (c.scenic) {
        if ((c.mode == Car::Mode::Knocked || c.mode == Car::Mode::Wreck || (dP > 900 && c.mode == Car::Mode::Road)) && !inSight(c.x, c.z)) spawn(c, me, false);
        continue;
      }
      if (c.mode == Car::Mode::Gone) continue;
      c.trip -= 2;
      // no headway (3 m) for 5 minutes (boxed in, blocked; not a parked car): taken off, parked in a car park
      if (c.mode == Car::Mode::Parked || std::hypot(c.x - c.wdX, c.z - c.wdZ) > 3) { c.wdX = c.x; c.wdZ = c.z; c.wdT = 0; }
      else c.wdT += 2;
      if (c.wdT >= STUCK_T && !inSight(c.x, c.z)) { if (!toLot(c)) despawn(c, 5); continue; }
      if (!inSight(c.x, c.z) && c.trip <= 0 && c.mode == Car::Mode::Road) despawn(c, 1 + rnd() * 4);
    }
    int near = 0;
    // (cars on the road, and one about to pull out: those parked in the car parks round the village used to count as its
    // traffic, and a single car drove through it)
    for (auto& c : list) if (!c.scenic && (c.mode == Car::Mode::Road || (c.mode == Car::Mode::Parked && c.wait < 8)) && std::hypot(c.x - me.x, c.z - me.z) < 420) near++;
    int nearWant = std::max(2, int(std::lround(NEAR_WANT * density)));
    for (auto& c : list) {
      if (c.scenic) continue;
      if (near >= nearWant) break;
      double d = std::hypot(c.x - me.x, c.z - me.z);
      if ((c.mode == Car::Mode::Gone || d > 520) && !inSight(c.x, c.z) && recycle(c, me)) near++;
    }
  }
  for (auto& c : list) {
    double d = std::hypot(c.x - me.x, c.z - me.z);
    if (d > SIM_R && c.mode != Car::Mode::Gone) continue;   // (not simulated far away)
    // distance-based update rate: past 300 m a quarter of the rate
    c.simAcc += dt;
    double every = d > 300 ? 0.1 : 0;
    if (c.simAcc < every) continue;
    double h = std::min(c.simAcc, 0.1);
    c.simAcc = 0;
    switch (c.mode) {
      case Car::Mode::Gone: c.wait -= h; if (c.wait <= 0) spawn(c, me, false); break;
      case Car::Mode::Parked:
        c.wait -= h;
        if (c.wait <= 0 && d > c.l + 2) {
          // out of the bay onto the access road's car park end, toward the junction (traffic.js leaveBay)
          int ai = -1;
          for (auto& j : junctions_) if (j.lot == c.lot) ai = j.access;
          if (ai >= 0) { leaveBay(c, ai); c.trip = 120 + rnd() * 180; c.crew = c.crew * 1664525u + 1013904223u; }
          else c.wait = 5;
        }
        break;
      case Car::Mode::Knocked: {
        double sp = std::hypot(c.kvx, c.kvz), dec = 0.6 * 9.81 * h;
        if (sp > dec) { c.kvx -= c.kvx / sp * dec; c.kvz -= c.kvz / sp * dec; } else { c.kvx = c.kvz = 0; }
        c.kw *= std::exp(-h * 2.6);
        if (slide) { Sliding b{c.x, c.y, c.z, c.yaw, c.kvx, c.kvz, c.kw, c.w, c.l / 2, 1700}; if (const CarSpec* sp1 = t_.car(c.name)) b.mass = sp1->mass; slide(b, h); c.x = b.x; c.z = b.z; c.yaw = b.yaw; c.kvx = b.vx; c.kvz = b.vz; c.kw = b.w; }
        else { c.x += c.kvx * h; c.z += c.kvz * h; c.yaw = wrapPi(c.yaw + c.kw * h); }
        c.y = world_.groundHeight(c.x, c.z, c.y + 1) + 0.02;
        c.kt += h;
        // (traffic.js slide: come to rest it is a wreck: it stays where it stopped, crooked, the hazards flashing, the
        // traffic queueing behind it, until the watchdog takes it away out of sight (no headway for 5 minutes))
        if (sp < 0.1 && std::fabs(c.kw) < 0.05) { c.mode = Car::Mode::Wreck; c.kvx = c.kvz = c.kw = 0; c.v = 0; c.brake = 0; }
        break;
      }
      case Car::Mode::Wreck: c.v = 0; c.brake = 0; break;
      case Car::Mode::Road: {
        const double y0 = c.yaw, o0 = c.odo;
        drive(c, h, player, you, buses);
        const double ds = c.odo - o0;   // (the front wheels: turned as the body's own turning needs, a 2.7 m wheelbase)
        const double want = std::fabs(ds) > 0.004 && ds < 5 ? clamp(std::atan(2.7 * wrapPi(c.yaw - y0) / ds), -0.6, 0.6) : c.steer;
        c.steer += (want - c.steer) * std::min(1.0, h * 9);
        break;
      }
    }
  }
}

// traffic.js drive(): the road's target, junctions, dead ends, lane offsets steered, the clearance ahead
void Traffic::drive(Car& c, double dt, const dvec3& player, const Drive* you, const std::vector<Obb>& buses) {
  const Road& r = t_.roads[size_t(c.road)];
  if (!c.legs.empty()) { driveLegs(c, dt, player, you, buses); return; }
  if (c.fixT > 0) c.fixT = std::max(0.0, c.fixT - dt / 0.6);
  double end = c.dir > 0 ? r.length : 0;
  double vt = roadTarget(r, c.s, c.dir, c.drv, bend_);
  double toEnd = std::fabs(end - c.s);
  const bool acc = r.access && !r.scenic;   // (the scenic roads are planned as access roads: driven as roads here)
  if (c.nextJ == -2) {
    c.nextJ = -1;
    if (!acc && rnd() <= 0.45) {
      double best = 1e18;
      for (size_t k = 0; k < junctions_.size(); k++) {
        const Junction& j = junctions_[k];
        if (j.road != c.road || j.lot < 0) continue;
        double ahead = (j.s - c.s) * c.dir;
        if (ahead > TURN_LEAD + 2 && ahead < best) { best = ahead; c.nextJ = int(k); }
      }
    }
  }
  const Junction* J = c.nextJ >= 0 ? &junctions_[size_t(c.nextJ)] : nullptr;
  double toJ = J ? (J->s - c.s) * c.dir : 1e18;
  if (J) vt = std::min(vt, std::sqrt(2.6 * 2.6 + 2 * 2.4 * std::max(0.0, toJ - TURN_LEAD)));
  if (J && toJ < 30) vt = std::min(vt, 2.6 + std::max(0.0, toJ - TURN_LEAD) * 0.3);
  const Link* link = acc ? nullptr : linkAt(c.road, c.dir);
  bool keepOut = !acc && !link && !(J && toJ <= toEnd + 0.5);
  const double keep = r.village ? 12 : END_KEEP;   // (a village street is driven to its end; a bus road's end is the stop: kept clear)
  if (keepOut) vt = std::min(vt, std::sqrt(1.5 * 1.5 + 2 * 2.4 * std::max(0.0, toEnd - keep)));
  if (keepOut && toEnd < keep + 45) vt = std::min(vt, 1.5 + std::max(0.0, toEnd - keep) * 0.3);
  if (keepOut && toEnd <= keep + 1) { deadEnd(c, player); return; }
  // the road that runs on from this one: down to the pace its first metres are driven at before the join
  if (link) {
    const Road& b = t_.roads[size_t(link->road)];
    // (a bend where they meet is driven round, below: at the pace of a corner)
    const RoadPoint e0 = roadAt(r, end), e1 = roadAt(b, link->far ? b.length : 0);
    const double kd = link->far ? -1 : 1, kink = std::acos(clamp((e0.dx * e1.dx + e0.dz * e1.dz) * c.dir * kd, -1.0, 1.0));
    if (kink > 0.12) {
      vt = std::min(vt, std::sqrt((kink > 0.6 ? 12.0 : 36.0) + 2 * 2.0 * std::max(0.0, toEnd - 7)));
      if (toEnd <= 7) { placeOnRoad(c); turnOnto(c, link->road, link->far ? b.length - 8 : 8, link->far ? -1 : 1); return; }
    }
    const double ve = std::min(roadTarget(b, link->far ? b.length - 2 : 2, link->far ? -1 : 1, c.drv, bend_), roadTarget(b, link->far ? b.length - 10 : 10, link->far ? -1 : 1, c.drv, bend_));
    vt = std::min(vt, std::sqrt(ve * ve + 2 * 2.0 * toEnd));
  }
  if (acc && c.dir < 0) vt = std::min(vt, 3.5 + toEnd * 0.15);
  if (acc && c.dir > 0) vt = std::min(vt, 2.6 + std::max(0.0, toEnd - TURN_LEAD) * 0.3);
  // giving way: up to the bus road (both ways), and turning left off it (what comes the other way); after 14 s it goes
  // as soon as nobody is right there
  bool hold = false;
  if (acc && c.dir > 0 && toEnd < TURN_LEAD + 14) {
    for (auto& j : junctions_) if (j.access == c.road) { hold = !mayJoin(c, j.road, j.s, true, you, buses); break; }
    if (hold) vt = std::min(vt, std::sqrt(2 * 2.4 * std::max(0.0, toEnd - TURN_LEAD - 0.4)));
  } else if (J && toJ < TURN_LEAD + 16) {
    const Road& a = t_.roads[size_t(J->access)];
    const RoadPoint q = roadAt(a, a.length - 12), jp = roadAt(r, J->s);
    const bool left = (q.x - jp.x) * -jp.dz * c.dir + (q.z - jp.z) * jp.dx * c.dir < 0;
    if (left) hold = !mayJoin(c, c.road, J->s, false, you, buses);
    if (hold) vt = std::min(vt, std::sqrt(2 * 2.4 * std::max(0.0, toJ - TURN_LEAD - 0.4)));
  }
  c.yield = hold && c.v < 0.5 ? c.yield + dt : hold ? c.yield : 0;
  // a crash or a car stopped on the road ahead: round it (into the other lane, or up to 1 m beyond the plowed edge)
  // when there's room and nothing beside the road there (guardrail, tree, wall); else it waits behind it (planPass)
  c.passT -= dt;
  if (c.passT <= 0) { c.passT = 0.4; planPass(c, you, buses); }
  // a lane change / swerve is steered: the body angled off the lane line, turning only as it drives
  const bool corner = std::fabs(c.offQ) > 0.3 && !c.pass;   // (still round a junction's corner: a tighter wheel at walking pace)
  double err = c.offT - c.off, q = c.offQ, k = std::min(corner ? 0.35 : OFF_TURN, (corner ? 3.2 : 1.8) / std::max(1.0, c.v * c.v));
  double turnBy = k * c.v * dt, qMax = std::min(0.28, std::sqrt(2 * k * std::fabs(err)));
  double qT = std::fabs(err) < 0.02 ? 0 : clamp(err * 0.5, -qMax, qMax);
  c.offQ = q + clamp(qT - q, -turnBy, turnBy);
  if (c.pass) vt = std::min(vt, 4.5);   // (round it slowly)
  if (!c.pass && (std::fabs(c.offQ) > 0.06 || std::fabs(err) > 0.7)) vt = std::min(vt, 3.0);   // (round a junction's corner at walking pace: it steers back onto its lane before it speeds up)
  vt = std::min(vt, clearance(c, player, you, buses));
  double dv = vt - c.v;
  c.brake = dv < -0.5 ? clamp(-dv / 4, 0, 1) : 0;
  c.v = std::min(V_MAX, std::max(0.0, c.v + clamp(dv, -std::min(6.0, 0.9 * 9.81 * pace_) * dt, (c.v < 20 ? 2.4 : 1.6) * pace_ * dt)));
  c.s = clamp(c.s + c.dir * c.v * dt, 0, r.length);
  c.odo += c.v * dt;
  c.off += c.offQ * c.v * dt;
  // the turn into a car park's access road (its bay booked), round onto its lane
  if (J && !hold && (J->s - c.s) * c.dir <= TURN_LEAD) {
    placeOnRoad(c);
    turnOnto(c, J->access, t_.roads[size_t(J->access)].length - TURN_OUT, -1);
    return;
  }
  // up the access road to the junction: round onto the bus road, either way
  if (acc && c.dir > 0 && !hold && c.s >= r.length - TURN_LEAD) {
    for (auto& j : junctions_) if (j.access == c.road) {
      int d = rnd() < 0.5 ? 1 : -1;
      placeOnRoad(c);
      turnOnto(c, j.road, clamp(j.s + d * TURN_OUT, 4, t_.roads[size_t(j.road)].length - 4), d);
      return;
    }
  }
  // down the access road into the car park: into a free bay for a while (traffic.js enterLot / manoeuvre)
  if (acc && c.dir < 0 && c.s <= 7.5) {
    for (auto& j : junctions_) if (j.access == c.road && j.lot >= 0) {
      Lot& L = t_.lots[size_t(j.lot)];
      for (size_t b = 0; b < L.bays.size(); b++) {
        if (L.bays[b].taken) continue;
        bool busy = false;
        for (auto& o : list) if (&o != &c && o.lot == j.lot && o.bay == int(b)) busy = true;
        if (busy) continue;
        // (driven in, nose first: a curve onto the bay's own line, then straight into it)
        c.lot = j.lot; c.bay = int(b);
        placeOnRoad(c);
        const Bay& bay = L.bays[b];
        const double by = std::atan2(bay.hx, bay.hz) + PI;
        const dvec2 bp(bay.x, bay.z), bf(std::sin(by), std::cos(by)), mouth = bp - bf * 5.5;
        addLeg(c, {c.x, c.z}, c.yaw, mouth, by, false);
        addLeg(c, mouth, by, bp, by, false);
        c.legPark = true;
        return;
      }
    }
    deadEnd(c, player);
    return;
  }
  if (link && (c.dir > 0 ? c.s >= r.length - 0.05 : c.s <= 0.05)) {
    // on into the road that continues here, away from its end: the same lane carried over (the two centre lines
    // meet there); what their kink would jump (a step sideways, a turn of the body) is eased out over 0.6 s
    const Road& b = t_.roads[size_t(link->road)];
    placeOnRoad(c);
    const double x0 = c.x, z0 = c.z, yaw0 = c.yaw;
    c.road = link->road; c.dir = link->far ? -1 : 1; c.s = link->far ? b.length - 0.05 : 0.05; c.nextJ = -2;
    c.fixT = 0;
    placeOnRoad(c);
    c.fixX = x0 - c.x; c.fixZ = z0 - c.z; c.fixYaw = wrapPi(yaw0 - c.yaw); c.fixT = 1;
    placeOnRoad(c);
    return;
  }
  if (!link && (c.dir > 0 ? c.s >= r.length - 0.5 : c.s <= 0.5)) { deadEnd(c, player); return; }
  placeOnRoad(c);
}

// turning round before a dead end (a bus stop): out of sight it leaves; in sight a three-point turn across the road:
// forward to the far edge, back, and off in the other lane
bool Traffic::busComing(const Car& c) const {
  for (size_t i = 0; i < busWas_.size(); i++) {
    const dvec2 to = dvec2(c.x, c.z) - busWas_[i];
    const double d = glm::length(to), v = glm::length(busV_[i]);
    if (d < 13) return true;                                  // (right beside it: its turn takes the whole road)
    if (v < 0.3 || glm::dot(busV_[i], to) < 0) continue;      // (at its stop, or driving away)
    if (d < 30 + std::min(v, 22.0) * std::min(v, 22.0) / 3.6) return true;   // (as far as a bus needs to stop)
  }
  return false;
}

void Traffic::deadEnd(Car& c, const dvec3&) {
  if (!inSight(c.x, c.z)) { despawn(c, 1 + rnd() * 4); return; }
  if (c.turnT < 25 && busComing(c)) {   // (it waits in its lane until the bus is past: it used to swing out right in front of one)
    c.turnT += dt_;
    c.v = std::max(0.0, c.v - 5 * dt_); c.brake = 0.5;
    c.s = clamp(c.s + c.dir * c.v * dt_, 0.1, t_.roads[size_t(c.road)].length - 0.1);
    placeOnRoad(c);
    return;
  }
  c.turnT = 0;
  placeOnRoad(c);
  const double R = 5.0, A = 70 * PI / 180, B = 40 * PI / 180;
  // (its frame: f ahead, l to its left; a point and heading after each leg)
  const dvec2 f(std::sin(c.yaw), std::cos(c.yaw)), l(f.y, -f.x), p0(c.x, c.z);
  const dvec2 p1 = p0 + f * (R * std::sin(A)) + l * (R * (1 - std::cos(A)));
  const dvec2 p2 = p1 - l * (2 * R * std::sin(B / 2));
  const int ri = c.road, dir = -c.dir;
  const double y1 = c.yaw + A, y2 = c.yaw + A + B;   // (to its left: the yaw grows toward +x, l = +x for f = +z)
  addLeg(c, p0, c.yaw, p1, y1, false);
  addLeg(c, p1, y1, p2, y2, true);
  // ... and round into its new lane, where that leg ends along the road
  const Road& r = t_.roads[size_t(ri)];
  Car t = c;
  t.legs.clear(); t.road = ri; t.dir = dir; t.s = clamp(c.s, 1, r.length - 1); t.off = t.offQ = t.offT = 0; t.fixT = 0;
  placeOnRoad(t);
  // (as far back as one even arc needs: its two tangents equally long. It used to be a fixed 4 m: all the turning came at the start)
  const dvec2 h2(std::sin(y2), std::cos(y2));
  const double across = glm::dot(dvec2(t.x, t.z) - p2, l), tan2 = across / std::max(0.3, glm::dot(h2, l));
  const double back = tan2 * (1 - glm::dot(h2, f)) - glm::dot(p2 - dvec2(t.x, t.z), f);
  const double s = clamp(t.s + dir * clamp(back, 0.0, 8.0), 1, r.length - 1);
  t.s = s;
  placeOnRoad(t);
  addLeg(c, p2, y2, {t.x, t.z}, t.yaw, false);
  c.dir = dir; c.s = s; c.nextJ = -2; c.off = c.offT = c.offQ = 0; c.pass = 0; c.fixT = 0; c.legPark = false; c.uturn = true;
}

// a cubic curve from one pose to another; its handles as for a round arc where the two directions meet ahead
void Traffic::addLeg(Car& c, dvec2 a, double ya, dvec2 b, double yb, bool rev) const {
  if (c.legs.empty()) { c.legI = 0; c.legU = c.legD = 0; }
  const double sg = rev ? -1 : 1;
  const dvec2 ta = dvec2(std::sin(ya), std::cos(ya)) * sg, tb = dvec2(std::sin(yb), std::cos(yb)) * sg, d = b - a;
  const double dist = glm::length(d), cr = ta.x * tb.y - ta.y * tb.x, ang = std::acos(clamp(glm::dot(ta, tb), -1.0, 1.0));
  double h0 = dist * 0.38, h1 = h0;
  if (ang > 0.2 && std::fabs(cr) > 0.05) {
    const double u = (d.x * tb.y - d.y * tb.x) / cr, w = (d.x * ta.y - d.y * ta.x) / cr;   // (a + ta u = b - tb w', w' = -w ... below)
    const double k = 4.0 / 3 * std::tan(ang / 4) / std::tan(ang / 2), v = -w;
    if (u > 0.5 && v > 0.5 && u < dist * 2.5 && v < dist * 2.5) { h0 = u * k; h1 = v * k; }
  }
  Car::Leg L;
  L.p[0] = a; L.p[1] = a + ta * h0; L.p[2] = b - tb * h1; L.p[3] = b; L.rev = rev;
  dvec2 q = a;
  for (int i = 1; i <= 24; i++) {
    const double t = i / 24.0, m = 1 - t;
    const dvec2 n = L.p[0] * (m * m * m) + L.p[1] * (3 * m * m * t) + L.p[2] * (3 * m * t * t) + L.p[3] * (t * t * t);
    L.len += glm::length(n - q); q = n;
  }
  if (L.len > 0.05) c.legs.push_back(L);
}

void Traffic::turnOnto(Car& c, int ri, double s, int dir) {
  Car t = c;   // (exactly where it will stand on the lane there)
  t.legs.clear(); t.road = ri; t.s = s; t.dir = dir; t.off = t.offQ = t.offT = 0; t.fixT = 0;
  placeOnRoad(t);
  c.legs.clear();
  addLeg(c, {c.x, c.z}, c.yaw, {t.x, t.z}, t.yaw, false);
  c.road = ri; c.s = s; c.dir = dir; c.nextJ = -2; c.off = c.offT = c.offQ = 0; c.pass = 0; c.fixT = 0; c.yield = 0; c.legPark = false; c.uturn = false;
}

// out of a parking bay: nose in, it backs out turning its tail away from the way out; then round onto the access road
void Traffic::leaveBay(Car& c, int access) {
  const Road& r = t_.roads[size_t(access)];
  c.trip = 120 + rnd() * 180; c.crew = c.crew * 1664525u + 1013904223u;
  c.lot = c.bay = -1; c.uturn = false;
  if (!inSight(c.x, c.z)) { toRoad(c, access, 6, 1, 0); return; }
  c.mode = Car::Mode::Road; c.v = 0; c.legs.clear();
  Car t = c;
  t.road = access; t.dir = 1; t.s = std::min(r.length * 0.5, 9.0); t.off = t.offQ = t.offT = 0; t.fixT = 0;
  placeOnRoad(t);
  dvec2 p(c.x, c.z);
  double y = c.yaw;
  const double toOut = wrapPi(std::atan2(t.x - p.x, t.z - p.y) - y);
  if (std::fabs(toOut) > 0.9) {
    const double y1 = y + clamp(toOut, -1.2, 1.2);
    const dvec2 f0(std::sin(y), std::cos(y)), f1(std::sin(y1), std::cos(y1)), q = p - f0 * 4.6 - f1 * 3.4;
    addLeg(c, p, y, q, y1, true);
    p = q; y = y1;
  } else { const dvec2 q = p + dvec2(std::sin(y), std::cos(y)) * 4.0; addLeg(c, p, y, q, y, false); p = q; }
  addLeg(c, p, y, {t.x, t.z}, t.yaw, false);
  c.road = access; c.dir = 1; c.s = t.s; c.nextJ = -2; c.off = c.offT = c.offQ = 0; c.pass = 0; c.fixT = 0; c.legPark = false;
}

// nobody coming through the junction at s of `road`: cars within 4.5 s of it (both ways, or only the ones coming toward
// this one), the buses, you; having waited long, only what is right there counts
bool Traffic::mayJoin(const Car& c, int road, double s, bool both, const Drive* you, const std::vector<Obb>& buses) const {
  const RoadPoint J = roadAt(t_.roads[size_t(road)], s);
  const double T = c.yield > 14 ? 1.2 : 4.5, near = c.yield > 14 ? 9 : 15;
  for (const Car& o : list) {
    if (&o == &c || o.mode != Car::Mode::Road) continue;
    const double d = std::hypot(o.x - J.x, o.z - J.z);
    if (!o.legs.empty()) { if (d < 13) return false; continue; }
    if (o.road != road || (!both && o.dir == c.dir)) continue;
    const double to = (s - o.s) * o.dir;
    if (to > -4 && to < near + o.v * T && !(o.v < 0.3 && to > 9)) return false;
  }
  for (const Obb& b : buses) if (std::hypot(b.x - J.x, b.z - J.z) < near + 12) return false;
  if (you && you->active()) {
    const dvec3 p = you->pos();
    const dvec2 v = you->vel(), d(J.x - p.x, J.z - p.z);
    const double l = glm::length(d), in = l > 0.1 ? glm::dot(v, d) / l : 0;
    if (l < 9 || (in > 1 && l < near + in * T)) return false;
  }
  return true;
}

void Traffic::driveLegs(Car& c, double dt, const dvec3& player, const Drive* you, const std::vector<Obb>& buses) {
  const Car::Leg& L = c.legs[c.legI];
  auto B = [&](double t) { const double m = 1 - t; return L.p[0] * (m * m * m) + L.p[1] * (3 * m * m * t) + L.p[2] * (3 * m * t * t) + L.p[3] * (t * t * t); };
  auto D = [&](double t) { const double m = 1 - t; return (L.p[1] - L.p[0]) * (3 * m * m) + (L.p[2] - L.p[1]) * (6 * m * t) + (L.p[3] - L.p[2]) * (3 * t * t); };
  auto D2 = [&](double t) { return (L.p[2] - L.p[1] * 2.0 + L.p[0]) * (6 * (1 - t)) + (L.p[3] - L.p[2] * 2.0 + L.p[1]) * (6 * t); };
  // as fast as the curve ahead lets it (2.2 m/s2 sideways), slowly backwards, to a stop where it changes direction or parks
  double vt = L.rev ? 1.7 : 7.0;
  for (int i = 0; i <= 5; i++) {
    const double t = std::min(1.0, c.legU + i * 0.1 * std::min(1.0, 7 / L.len));
    const dvec2 a = D(t), b = D2(t);
    const double sp = std::max(0.05, glm::length(a)), k = std::fabs(a.x * b.y - a.y * b.x) / (sp * sp * sp);
    vt = std::min(vt, std::max(1.8, std::sqrt(2.2 / std::max(k, 0.01))));
  }
  const double rem = std::max(0.0, L.len - c.legD);
  const bool last = c.legI + 1 >= c.legs.size(), stops = (last && c.legPark) || (!last && c.legs[c.legI + 1].rev != L.rev);
  if (c.legPark) vt = std::min(vt, 3.0);
  if (stops) vt = std::min(vt, std::sqrt(2 * 1.4 * rem) + 0.15);
  if (!L.rev) vt = std::min(vt, std::max(0.0, clearance(c, player, you, buses)));
  else if (std::hypot(player.x - c.x + std::sin(c.yaw) * 3, player.z - c.z + std::cos(c.yaw) * 3) < 2.4) vt = 0;   // (somebody behind it)
  if (L.rev)   // (nor back into a bus that has pulled up behind it)
    for (const Obb& b : buses) {
      const double back = c.l / 2 + 1.4, dx = c.x - std::sin(c.yaw) * back - b.x, dz = c.z - std::cos(c.yaw) * back - b.z, sy = std::sin(b.yaw), cy = std::cos(b.yaw);
      if (std::fabs(dx * sy + dz * cy) < b.hd + c.w / 2 + 0.3 && std::fabs(dx * cy - dz * sy) < b.hw + c.w / 2 + 0.3) vt = 0;
    }
  const double dv = vt - c.v;
  c.brake = dv < -0.5 ? clamp(-dv / 4, 0, 1) : 0;
  c.v = std::max(0.0, c.v + clamp(dv, -5 * dt, 1.9 * dt));
  const double ds = c.v * dt;
  c.legD += ds; c.odo += L.rev ? -ds : ds;
  c.legU = std::min(1.0, c.legU + ds / std::max(0.4, glm::length(D(std::min(1.0, c.legU + 0.5 * ds / std::max(0.4, glm::length(D(c.legU))))))));
  const dvec2 p = B(c.legU), t = D(c.legU) * (L.rev ? -1.0 : 1.0);
  c.x = p.x; c.z = p.y;
  if (glm::length(t) > 1e-3) c.yaw = std::atan2(t.x, t.y);
  const double fx = std::sin(c.yaw) * c.l * 0.38, fz = std::cos(c.yaw) * c.l * 0.38;
  const double yf = world_.groundHeight(c.x + fx, c.z + fz, c.y + 1), yb = world_.groundHeight(c.x - fx, c.z - fz, c.y + 1);
  c.y = (yf + yb) / 2 + 0.02;
  c.pitch = std::atan2(yb - yf, c.l * 0.76);
  if (c.legU < 0.9995 && rem > 0.02) return;
  if (!last) { c.legI++; c.legU = c.legD = 0; return; }
  const bool park = c.legPark;
  c.legs.clear(); c.legPark = false; c.uturn = false;
  if (park) { c.mode = Car::Mode::Parked; c.wait = 20 + rnd() * 40; c.v = 0; c.brake = 0; c.steer = 0; return; }
  placeOnRoad(c);
}

// onto road ri from wherever it is: what is left over (beside the lane line, another heading) becomes a lane offset
// and an angle it steers out (traffic.js toRoad)
void Traffic::toRoad(Car& c, int ri, double s, int dir, double v) {
  const Road& r = t_.roads[size_t(ri)];
  c.mode = Car::Mode::Road; c.road = ri; c.dir = dir; c.v = v; c.nextJ = -2; c.offT = 0; c.pass = 0;
  c.legs.clear(); c.uturn = false; c.fixT = 0; c.yield = 0;
  RoadPoint p = roadAt(r, clamp(s, 1, r.length - 1));
  double tx = p.dx * dir, tz = p.dz * dir, dx = c.x - p.x, dz = c.z - p.z;
  if (c.x != 0 || c.z != 0) {
    c.s = clamp(s + (dx * tx + dz * tz) * dir, 1, r.length - 1);
    c.off = clamp(dx * -tz + dz * tx - LANE, -3.5, 1.8);
    double e = wrapPi(c.yaw - std::atan2(tx, tz));
    c.offQ = clamp(-std::tan(e), -1, 1);
  } else { c.s = s; c.off = 0; c.offQ = 0; }
  placeOnRoad(c);
}

// on the lane line (or swerving), the body along the road between its axles, on the drawn road
void Traffic::placeOnRoad(Car& c) {
  const Road& r = t_.roads[size_t(c.road)];
  static const bool tlog = std::getenv("SKI_LEGACY_TRAFLOG") != nullptr;   // (debug: every placed car near the camera)
  double half = c.l * 0.38;
  RoadPoint P = roadAt(r, clamp(c.s + c.dir * half, 0, r.length)), Q = roadAt(r, clamp(c.s - c.dir * half, 0, r.length));
  double tx = (P.x - Q.x) != 0 ? P.x - Q.x : c.dir * P.dx, tz = (P.z - Q.z) != 0 ? P.z - Q.z : c.dir * P.dz, tl = std::hypot(tx, tz);
  if (tl < 1e-9) tl = 1;
  double rx = -tz / tl, rz = tx / tl, w = LANE + c.off;
  dvec3 a(P.x + rx * w, 0, P.z + rz * w), b(Q.x + rx * w, 0, Q.z + rz * w);
  a.y = world_.groundHeight(a.x, a.z, P.y + 1); b.y = world_.groundHeight(b.x, b.z, Q.y + 1);
  c.x = (a.x + b.x) / 2; c.z = (a.z + b.z) / 2; c.y = (a.y + b.y) / 2 + 0.02;
  double ux = a.x - b.x, uz = a.z - b.z, ul = std::hypot(ux, uz);
  if (ul < 1e-9) ul = 1;
  c.yaw = std::atan2(ux / ul + rx * c.offQ, uz / ul + rz * c.offQ);
  c.pitch = std::atan2(b.y - a.y, std::hypot(a.x - b.x, a.z - b.z));
  if (c.fixT > 0) { const double k = c.fixT * c.fixT * (3 - 2 * c.fixT); c.x += c.fixX * k; c.z += c.fixZ * k; c.yaw = wrapPi(c.yaw + c.fixYaw * k); }
  if (tlog && std::hypot(c.x - cam_.x, c.z - cam_.z) < 400) SL_INFO("[traf] %d road %d s %.1f dir %d x %.1f z %.1f y %.2f gy %.2f off %.2f offT %.2f v %.1f", int(&c - list.data()), c.road, c.s, c.dir, c.x, c.z, c.y, world_.height(c.x, c.z), c.off, c.offT, c.v);
}

// traffic.js clearance(): the speed that still stops short of whatever is ahead (a time gap behind a moving one)
double Traffic::clearance(const Car& c, const dvec3& player, const Drive* you, const std::vector<Obb>& buses) const {
  double fx = std::sin(c.yaw), fz = std::cos(c.yaw), lim = 1e18, look = lookFor(c.v);
  auto check = [&](double x, double z, double gap, double stopAt, double vl) {
    double dx = x - c.x, dz = z - c.z, ahead = dx * fx + dz * fz, side = std::fabs(dx * fz - dz * fx);
    if (ahead > 0 && ahead < gap && side < 3.2) lim = std::min(lim, followV(ahead - stopAt, std::max(0.0, vl)));
  };
  auto box = [&](const Obb& o, double gap, double mm, double vl) {
    double dx = o.x - c.x, dz = o.z - c.z;
    if (std::fabs(dx) > gap + o.hd || std::fabs(dz) > gap + o.hd) return;
    double ahead = dx * fx + dz * fz, side = std::fabs(dx * fz - dz * fx);
    double along = o.hd * std::fabs(std::sin(o.yaw) * fx + std::cos(o.yaw) * fz) + o.hw * std::fabs(std::cos(o.yaw) * fx - std::sin(o.yaw) * fz);
    double across = o.hd * std::fabs(std::sin(o.yaw) * fz - std::cos(o.yaw) * fx) + o.hw * std::fabs(std::cos(o.yaw) * fz + std::sin(o.yaw) * fx);
    if (ahead + along > 0.5 && ahead - along < gap && side < c.w / 2 + across + 0.3) lim = std::min(lim, followV(ahead - along - c.l / 2 - mm, vl));
  };
  double gapW = std::max(36.0, look);
  // (a wreck: never up against it: it waits 14 m back (room to swing out round it later), unless it is going round it
  // now, c.pass)
  const double mW = c.pass ? 2.5 : 14;
  for (const Car& o : list) {
    if (&o == &c || o.mode == Car::Mode::Gone || o.mode == Car::Mode::Parked) continue;
    // (a wreck / a knocked car by its footprint: never up against it, it waits 14 m back)
    if (o.mode == Car::Mode::Knocked || o.mode == Car::Mode::Wreck) { box({o.x, o.z, o.yaw, o.w / 2, o.l / 2}, gapW, mW, 0); continue; }
    if (o.road == c.road && o.dir == c.dir) {
      double ds = (o.s - c.s) * c.dir;
      if (ds > 0 && ds < look && std::fabs(o.off - c.off) < 2.6) lim = std::min(lim, followV(ds - (c.l + o.l) / 2 - 3, o.v));
      continue;
    }
    double vl = (std::sin(o.yaw) * fx + std::cos(o.yaw) * fz) * o.v;
    if (o.road == c.road && o.dir != c.dir && (o.pass == 2 || c.pass == 2)) {
      // (round a wreck through the other lane, traffic.js planPass: a car coming the other way waits well back for
      // the one coming round it (room for it to get back into its own lane); the one going round only stops short of
      // a car actually in its way, not one waiting in its own lane beside its path)
      if (o.pass == 2) {
        const double dx = o.x - c.x, dz = o.z - c.z, ahead = dx * fx + dz * fz, side = std::fabs(dx * fz - dz * fx);
        if (ahead > 0 && ahead < 60 && side < 3.2) lim = std::min(lim, followV(ahead - (c.l + o.l) / 2 - 22, 0));
        continue;
      }
      const double dx = o.x - c.x, dz = o.z - c.z, ahead = dx * fx + dz * fz, side = std::fabs(dx * fz - dz * fx);
      if (ahead > 0 && ahead < 32 && side < (c.w + o.w) / 2 + 0.3) lim = std::min(lim, followV(ahead - (c.l + o.l) / 2 - 3, std::max(0.0, vl)));
      continue;
    }
    check(o.x, o.z, 32, (c.l + o.l) / 2 + 3, vl);
  }
  if (you && you->active()) {
    dvec3 p = you->pos();
    dvec2 v = you->vel();
    if (std::hypot(v.x, v.y) < 0.8) box({p.x, p.z, you->yaw(), you->halfWidth(), you->halfLen()}, gapW, 2.5, 0);
    else { double vl = v.x * fx + v.y * fz; check(p.x, p.z, vl > -1 ? look : 32, (c.l + you->halfLen() * 2) / 2 + 3, vl); }
  } else check(player.x, player.z, std::max(26.0, look), c.l / 2 + 3, 0);
  // (traffic.js: parked cars, wrecks and shoved cars in the way: your wreck by its footprint as it lies (its heading,
  // rolled or not), 14 m back; a car left on the road by its footprint)
  if (you)
    for (const Drive::Parked& e : you->parked) {
      if (e.driving || std::fabs(e.x - c.x) > gapW + 4 || std::fabs(e.z - c.z) > gapW + 4) continue;
      if (e.wrecked) {
        const double hy = e.wreckPose ? std::atan2(e.wreckM[2][0], e.wreckM[2][2]) : e.yaw;
        box({e.x, e.z, hy, 1.0, e.length / 2}, gapW, mW, 0);
      } else box({e.x, e.z, e.yaw, 0.97, e.length / 2}, 30, 2.5, 0);
    }
  for (const Obb& b : buses) box(b, gapW, 2.5, 0);
  for (const dvec2& q : onFoot) {
    const double dx = q.x - c.x, dz = q.y - c.z;
    if (std::fabs(dx) > 34 || std::fabs(dz) > 34) continue;
    const double ahead = dx * fx + dz * fz, side = std::fabs(dx * fz - dz * fx);
    if (ahead > c.l / 2 && ahead < std::min(32.0, look + 6) && side < c.w / 2 + 0.55) lim = std::min(lim, followV(ahead - c.l / 2 - 2.2, 0));
  }
  return lim;
}

// ---- traffic.js planPass: round a crash. The nearest thing standing in its lane ahead (a wreck, a shoved or abandoned
// car, the car you drive stopped on the road) -> c.offT, the lateral shift off its lane line (+ toward its own edge).
// Its own edge first, else the other lane (when nothing comes the other way: no car on its road coming toward it
// within the wreck + 80 m, no bus there); never beyond the plowed edge + 1 m, never into a guardrail, tree or wall
// beside the road. No room: c.offT 0 and it waits behind (14 m back; the watchdog takes it after 5 min).
void Traffic::planPass(Car& c, const Drive* you, const std::vector<Obb>& buses) {
  const Road& r = t_.roads[size_t(c.road)];
  const double fx = std::sin(c.yaw), fz = std::cos(c.yaw), EDGE = Transport::ROAD_HALF + 2, M = EDGE - c.w / 2;   // (Nov 19: 2 m into the snow beside the road: a wreck lying across the middle left 2.1 m each side, no car fitted and the queue waited for good)
  struct Best { double u, so, w, gap, along, berth; } best{0, 0, 0, 0, 0, 0};
  bool have = false;
  auto consider = [&](double x, double z, double yaw, double hw, double hd, double berth) {
    const double dx = x - c.x, dz = z - c.z;
    if (std::fabs(dx) > 40 || std::fabs(dz) > 40) return;
    const double ca = std::fabs(std::sin(yaw) * fx + std::cos(yaw) * fz), sa = std::sqrt(std::max(0.0, 1 - ca * ca));
    const double across = hw * ca + hd * sa, along = hw * sa + hd * ca, u = dx * fx + dz * fz;
    if (u < -(along + c.l / 2 + 4) || u > 36) return;   // (behind it (4 m past it, Nov 19: back in at 1 m its tail clipped the wreck), or still beside it)
    const double so = clamp(c.s + c.dir * u, 0, r.length);
    const RoadPoint p = roadAt(r, so);
    const double rx = -p.dz * c.dir, rz = p.dx * c.dir;
    // (Nov 19) its four corners, each against the road where it lies: on a bend the lane line curves while the wreck is
    // straight, and measured from its middle alone its far end stood into the path of the car going round it
    double wLo = 1e9, wHi = -1e9;
    const double hx = std::sin(yaw), hz = std::cos(yaw);
    for (double a : {-1.0, 1.0}) for (double b : {-1.0, 1.0}) {
      const double qx = x + hx * hd * a + hz * hw * b, qz = z + hz * hd * a - hx * hw * b;
      const double qu = (qx - c.x) * fx + (qz - c.z) * fz;
      const RoadPoint q = roadAt(r, clamp(c.s + c.dir * qu, 0, r.length));
      const double qw = (qx - q.x) * (-q.dz * c.dir) + (qz - q.z) * (q.dx * c.dir);
      wLo = std::min(wLo, qw); wHi = std::max(wHi, qw);
    }
    const double w = (wLo + wHi) / 2, acrossR = std::max(across, (wHi - wLo) / 2), gap = acrossR + c.w / 2 + 0.7;
    (void)rx; (void)rz;
    if (std::fabs(w) > EDGE + across) return;   // (not on the road)
    if (std::fabs(w - LANE - c.off) > gap && std::fabs(w - LANE) > gap) return;   // (clear of the lane)
    if (!have || u < best.u) { best = {u, so, w, gap, along, berth}; have = true; }
  };
  for (const Car& o : list) if (&o != &c && (o.mode == Car::Mode::Wreck || o.mode == Car::Mode::Knocked)) consider(o.x, o.z, o.yaw, o.w / 2, o.l / 2, 1.2);
  if (you) {
    for (const Drive::Parked& e : you->parked) {
      if (e.driving) continue;
      const double hy = e.wrecked && e.wreckPose ? std::atan2(e.wreckM[2][0], e.wreckM[2][2]) : e.yaw;   // (rolled: its heading)
      consider(e.x, e.z, hy, 0.97, e.length / 2, e.wrecked ? 1.2 : 0.4);
    }
    if (you->active()) { const dvec2 v = you->vel(); if (std::hypot(v.x, v.y) < 0.8) consider(you->pos().x, you->pos().z, you->yaw(), you->halfWidth(), you->halfLen(), 0.4); }
  }
  static const bool dbg = [] { const char* e = std::getenv("SKI_LEGACY_DEBUG"); return e && std::strstr(e, "wrecktest"); }();
  if (!have) {   // (nothing in the way: back on its lane line)
    if (dbg && c.pass) SL_INFO("[pass] car %d: %d -> 0 (nothing in its way now; off %.2f, %.1f km/h)", int(&c - list.data()), c.pass, c.off, c.v * 3.6);
    c.pass = 0; c.offT = 0; return;
  }
  // a lateral position (from the centre line) free beside it: on the road + 1 m, nothing standing there
  auto free = [&](double wT) {
    if (std::fabs(wT) > M) return false;
    for (int k : {-1, 0, 1}) {
      const RoadPoint q = roadAt(r, clamp(best.so + c.dir * k * (best.along + c.l / 2), 0, r.length));
      const double x = q.x - q.dz * c.dir * wT, z = q.z + q.dx * c.dir * wT;
      if (hardAt && hardAt(x, z, c.w / 2)) return false;
    }
    return true;
  };
  // (round a wreck through the other lane: a wide berth, 1.2 m)
  // (the extra berth only where there is room for it: a wreck lying across the middle left just the car's width)
  const double right = best.w + best.gap, left = std::max(-M, best.w - best.gap - std::max(0.0, best.berth - 0.4)) < best.w - best.gap + 1e-9
                                                    ? std::max(-M, best.w - best.gap - std::max(0.0, best.berth - 0.4)) : best.w - best.gap;
  // (beside it already: keep to the side it chose)
  if (c.pass && best.u < best.along + c.l / 2) return;
  // (out in the other lane already: it carries on round it. The JS gave up there when a car came the other way, and
  // stood nose to nose with it in that lane, neither able to move: the one coming now waits for it, clearance)
  if (c.pass == 2 && c.off < -1.0 && free(left)) { c.offT = left - LANE; return; }
  // (the other lane clear: nothing coming on its road within the wreck + 80 m, nor near enough to get there before
  // it is round it at 4.5 m/s; no bus on the road there)
  const double tRound = (std::max(0.0, best.u) + 2 * best.along + c.l + 15) / 4.5 + 2;
  bool oncoming = false;
  for (const Car& o : list) {
    if (&o == &c || o.mode != Car::Mode::Road || o.road != c.road || o.dir == c.dir) continue;
    const double ahead = (o.s - c.s) * c.dir;
    if (ahead > -10 && (ahead < best.u + 80 || ahead - o.v * tRound < best.u + best.along + 25)) oncoming = true;
  }
  for (size_t i = 0; i < buses.size(); i++) {
    const Obb& b = buses[i];
    const double dx = b.x - c.x, dz = b.z - c.z, u = dx * fx + dz * fz;
    if (u < -10 || u > best.u + 80 || std::fabs(dx * fz - dz * fx) > 9) continue;
    const dvec2 v = i < busV_.size() ? busV_[i] : dvec2(0);
    if (v.x * fx + v.y * fz < -0.5) { oncoming = true; continue; }   // (it comes this way)
    // (one standing at its stop closes the other lane only where it stands; before, it held up the whole street)
    const RoadPoint q = roadAt(r, clamp(c.s + c.dir * u, 0, r.length));
    const double w = (b.x - q.x) * (-q.dz * c.dir) + (b.z - q.z) * (q.dx * c.dir);
    if (std::fabs(w - left) < b.hw + c.w / 2 + 0.3 && u - b.hd < best.u + best.along + c.l + 5 && u + b.hd > -c.l) oncoming = true;
  }
  const int was = c.pass;
  const bool fr = free(right), fl = free(left);
  // (Nov 19) a side once chosen is kept while it stays free: by a guardrail the edge side came and went every 0.4 s
  // (right free, blocked, free...) and the car swung between the two lanes until it stood still
  if (!fr && !fl) noRoom++;
  if (was == 1 && fr) { c.offT = right - LANE; return; }
  if (was == 2 && fl) { c.offT = left - LANE; return; }
  if (fr) { c.pass = 1; c.offT = right - LANE; }
  else if (!oncoming && fl) { c.pass = 2; c.offT = left - LANE; }
  else { c.pass = 0; c.offT = 0; }
  if (c.pass && !was) passes++;
  if (dbg && c.pass != was)
    SL_INFO("[pass] car %d: %d -> %d (wreck %.1f m ahead, %.1f m across; right %.1f %s, left %.1f %s, oncoming %d; off %.2f, %.1f km/h)", int(&c - list.data()), was, c.pass, best.u, best.w,
            right, fr ? "free" : "blocked", left, fl ? "free" : "blocked", int(oncoming), c.off, c.v * 3.6);
}

void Traffic::knock(int id, double vx, double vz, double w) {
  if (id < 0 || size_t(id) >= list.size()) return;
  Car& c = list[size_t(id)];
  c.mode = Car::Mode::Knocked; c.kvx = vx; c.kvz = vz; c.kw = w; c.kt = 0; c.v = 0; c.lot = c.bay = -1;
}

void Traffic::takeOff(int id) {
  if (id < 0 || size_t(id) >= list.size()) return;
  Car& c = list[size_t(id)];
  if ((c.mode == Car::Mode::Wreck || c.mode == Car::Mode::Knocked) && inSight(c.x, c.z)) return;   // (traffic.js: never a wreck in view)
  despawn(c, 1 + rnd() * 4);
}

void Traffic::others(std::vector<OtherBody>& out, const dvec3& near) const {
  for (size_t i = 0; i < list.size(); i++) {
    const Car& c = list[i];
    if (c.mode == Car::Mode::Gone || std::fabs(c.x - near.x) > 14 || std::fabs(c.z - near.z) > 14) continue;
    OtherBody o;
    o.box = {c.x, c.z, c.yaw, c.w / 2, c.l / 2};
    if (c.mode == Car::Mode::Knocked) { o.vx = c.kvx; o.vz = c.kvz; o.w = c.kw; }
    else { o.vx = std::sin(c.yaw) * c.v; o.vz = std::cos(c.yaw) * c.v; }
    const CarSpec* sp = t_.car(c.name);
    o.mass = sp ? sp->mass : 1700; o.kind = 0; o.id = int(i);
    out.push_back(o);
  }
}

void Traffic::cars(std::vector<CarView>& out) const {
  for (const Car& c : list) if (c.mode == Car::Mode::Road || c.mode == Car::Mode::Knocked || c.mode == Car::Mode::Wreck) out.push_back({dvec3(c.x, c.y, c.z), c.yaw, c.v, c.l, c.w, c.mode == Car::Mode::Road ? c.road : -1, c.s, c.dir});
}

void Traffic::fillColliders(std::vector<Collider>& out) const {
  for (const Car& c : list) {
    if (c.mode == Car::Mode::Gone) continue;
    Collider k;
    k.x = c.x; k.z = c.z; k.hw = c.w / 2; k.hd = c.l / 2; k.rot = -c.yaw; k.top = c.y + 1.6; k.soft = true;
    out.push_back(k);
  }
}

void Traffic::carPoses(std::vector<CarPose>& out, const dvec3& cam, double maxD, bool night) const {
  for (const Car& c : list) {
    if (c.mode == Car::Mode::Gone || !c.vm || !c.vm->ok()) continue;
    if (std::hypot(c.x - cam.x, c.z - cam.z) > maxD) continue;
    CarPose p;
    p.vm = c.vm;
    p.M = glm::translate(glm::dmat4(1), dvec3(c.x, c.y, c.z)) * glm::rotate(glm::dmat4(1), c.yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), c.pitch, dvec3(1, 0, 0));
    // (traffic.js: live = not parked, not a wreck: the engine runs. Its lamps are on at night and in a road tunnel;
    // by day a driving car shows its daytime running lights (scenefx: live && !lights), a knocked one does not)
    const bool driving = c.mode == Car::Mode::Road;
    p.lights = driving && (night || t_.inRoadTunnel(c.x, c.z, c.y) != nullptr);
    p.live = driving;
    p.brake = driving && c.brake > 0.2;
    if (c.mode == Car::Mode::Knocked) { p.hazard = true; p.lights = night; }   // (traffic.js: knocked aside, its lights stay on and the hazards flash)
    if (c.mode == Car::Mode::Wreck) { p.hazard = true; p.lights = night; }     // (a wreck: hazards, dim tails, the headlights on at night)
    p.plate = "SKI LEGACY BOT";   // (Dec 25 2026, the user)
    out.push_back(p);
  }
}

void Traffic::addDraw(VehicleDraw& draw, const dvec3& cam) const {
  for (const Car& c : list) {
    if (c.mode == Car::Mode::Gone || !c.vm || !c.vm->ok()) continue;
    double d = std::hypot(c.x - cam.x, c.z - cam.z);
    if (d > SHOW_R) continue;
    glm::dmat4 M = glm::translate(glm::dmat4(1), dvec3(c.x, c.y, c.z)) * glm::rotate(glm::dmat4(1), c.yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), c.pitch, dvec3(1, 0, 0));
    draw.driven = c.mode != Car::Mode::Parked && c.mode != Car::Mode::Wreck;
    draw.addCar(*c.vm, M, d < LOD_R ? 0 : 1, paintForIndex(uint32_t(&c - list.data())), c.odo / 0.34, c.steer);
    draw.driven = false;
  }
}

} // namespace sl

namespace sl {

// carpeople.js CarPeople.fill: a driver in every car that drives (left front seat, hands on the wheel at ten to two),
// now and then a front passenger, sometimes one or two in the back: the game's own skiers seated as the bake poses them
// (the rig's 'sit' pose, relaxed by seatpose.js and leant back into the seat's backrest; the driver's arms then reach for
// the wheel, the legs go into the footwell, the heels on the car's floor: seatLegs), placed by the model's own seats
// (SEATS: the hips on the cushion, the back against the backrest, under the roof) in the car's frame (pitched with it)
void Traffic::addPeople(People& people, const dvec3& cam, const std::vector<int>& kinds) const {
  peopleShown = 0;
  if (kinds.empty()) return;
  static const char* LOOKS[] = {"skier_blue", "skier_red", "skier_black", "skier_green"};
  for (const Car& c : list) {
    if (c.mode != Car::Mode::Road && c.mode != Car::Mode::Knocked && c.mode != Car::Mode::Wreck) continue;   // (parked traffic cars show nobody)
    if (std::hypot(c.x - cam.x, c.z - cam.z) > PEOPLE_R) continue;
    const CarSeats* S = carSeatsFor(c.name);
    const glm::dmat4 M = glm::translate(glm::dmat4(1), dvec3(c.x, c.y, c.z)) * glm::rotate(glm::dmat4(1), c.yaw, dvec3(0, 1, 0)) *
                         glm::rotate(glm::dmat4(1), c.pitch, dvec3(1, 0, 0));
    CarTemplate T = CarTemplate::of(S, c.vm ? double(c.vm->size.y) : 1.5);
    if (c.vm && c.vm->steerKnown) { const double a = c.vm->steerGrip.x > 0 ? double(c.vm->steerGrip.y) : 0, tl = c.vm->steerTilt; T.wheel(three::V3(c.vm->steerC.x, c.vm->steerC.y - std::sin(tl) * a, c.vm->steerC.z + std::cos(tl) * a), tl, c.vm->steerRimR); }
    const double dx = S ? S->d[0] : 0.36;
    uint32_t h = c.crew;
    auto rnd = [&h]() { h ^= h << 13; h ^= h >> 17; h ^= h << 5; return double(h & 0xffffff) / double(0x1000000); };
    auto put = [&](double x, int seat) {
      Person p;
      p.kind = kinds[size_t(rnd() * double(kinds.size())) % kinds.size()];
      int look = p.kind % 4;
      for (int k = 0; k < 4; k++) if (people.kindName(p.kind) == LOOKS[k]) look = k;
      p.car.how = CarSeatRef::Figure;
      p.car.car = M; p.car.t = T; p.car.seat = seat; p.car.driver = seat == 0; p.car.look = look; p.car.x = x;
      // (where it sits, near enough: the rig is posed in the seat by People)
      const double sz = !S ? -0.2 : seat < 2 ? S->d[2] : S->r[2];
      p.pos = dvec3(M * glm::dvec4(x, S ? (seat < 2 ? S->d[1] : S->r[1]) : 0.45, sz, 1));
      p.yaw = c.yaw;
      p.anim = PAnim::Sit;
      people.add(p);
      peopleShown++;
    };
    put(dx, 0);   // the driver, left front
    if (rnd() < 0.45) put(-dx, 1);
    double back = !S || S->hasR ? rnd() : 1;   // (a two-seater: nobody in the back)
    double rx = S && S->hasR ? S->r[0] : dx;
    if (back < 0.22) put((rnd() < 0.5 ? 1 : -1) * rx, 2);
    else if (back < 0.3) { put(rx, 2); put(-rx, 2); }
  }
}

} // namespace sl
