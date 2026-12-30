#include "game/lift_crowd.h"
#include "game/people.h"
#include "world/chair_station.h"
#include "world/gondola_station.h"
#include "world/lifts.h"
#include "world/world.h"
#include "core/log.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sl {
namespace {
constexpr double NEAR = 260, SLOT = 1.75;
constexpr int SLOTS = 5;
constexpr const double (&LANE_X)[2] = liftgeo::LANES;
double pm(double a, double m) { return std::fmod(std::fmod(a, m) + m, m); }
double hash1(int a, int b) { const double s = std::sin(a * 127.1 + b * 311.7 + 3.1) * 43758.5453; return s - std::floor(s); }
// How busy a lift is, 0 (nobody waits) .. 1 (both lanes full): it comes and goes over some minutes, each lift in its
// own time; mostly a few people, now and then a crowd, often none.
double clock_ = 0;
// (debug, SKI_LEGACY_CROWDLOG=1: every queue full, and the log says when each one sets off, sits down and gets up)
bool watched() { static const bool on = std::getenv("SKI_LEGACY_CROWDLOG") != nullptr; return on; }
void tell(int line, const char* what, int car, int seat) { if (watched()) SL_INFO("[crowd] %.2f line %d car %d seat %d %s", clock_, line, car, seat, what); }
double busyAt(int line, double quiet) {
  if (watched()) return 1;
  const double t = clock_ / 95 + line * 7.31, k = std::floor(t), u = t - k, e = u * u * (3 - 2 * u);
  const double a = hash1(line + 11, int(k)), b = hash1(line + 11, int(k) + 1), v = a + (b - a) * e;
  return std::pow(v, 1.2) * (1 - 0.8 * quiet);
}
int waitersOf(double busy, int lane) { return std::clamp(int(busy * 7.5 - 0.6 - lane * 1.3), 0, SLOTS); }
int ridersOf(int line, int car) { const double h = hash1(line, car); return h < 0.24 ? 0 : h < 0.42 ? 1 : h < 0.68 ? 2 : h < 0.84 ? 3 : 4; }
const int SEATS[5][4] = {{0, 0, 0, 0}, {1, 0, 0, 0}, {1, 2, 0, 0}, {0, 1, 3, 0}, {1, 2, 0, 3}};
int inCabin(int line, int car) { const double h = hash1(line * 5 + 1, car); return h < 0.34 ? 0 : h < 0.52 ? 1 : h < 0.72 ? 2 : h < 0.86 ? 3 : h < 0.95 ? 4 : 5; }
const int CABIN_SEATS[5] = {4, 0, 3, 2, 5};   // (beside and opposite seat 1; the front and the rear door leaf's tubes in turn, nobody in the other's way)
// a cabin's queue: from the platform's edge back through the ticket gate and down the ramp
constexpr int CAB_SLOTS = 8;
dvec2 cabSlot(int k) {
  static const dvec2 P[6] = {{-gondgeo::PLAT_X, gondgeo::BOARD_Z}, {-6.65, -1.1}, {-5.75, -2.5}, {-6.6, -3.9}, {-5.7, -5.4}, {gondgeo::LANE_X, -7.1}};
  return k < 6 ? P[std::max(k, 0)] : dvec2(gondgeo::LANE_X, -10.0 - 1.5 * (k - 6));
}
dvec2 slotAt(int lane, int slot) { return {LANE_X[lane], liftgeo::GATE_Z + 0.9 + SLOT * slot}; }
dvec2 placeOf(bool gondola, int lane, int slot) { return gondola ? cabSlot(slot) : slotAt(lane, slot); }
struct Frame { dvec3 o; double yaw, c, s; dvec2 out(const dvec2& p) const { return {o.x + p.x * c + p.y * s, o.z - p.x * s + p.y * c}; } dvec2 in(double X, double Z) const { const double x = X - o.x, z = Z - o.z; return {x * c - z * s, x * s + z * c}; } };
Frame frameOf(const LiftLine& l, bool top) { const double y = l.yaw + (top ? PI : 0); return {top ? l.top : l.bottom, y, std::cos(y), std::sin(y)}; }
}

int LiftCrowd::lastSlot(int li, int lane) const {
  int worst = -1;
  if (auto it = lines_.find(li); it != lines_.end()) for (const Agent& g : it->second.agents) if (g.state == Agent::Queue && g.lane == lane) worst = std::max(worst, g.slot);
  if (mine_.line == li && mine_.lane == lane) worst = std::max(worst, mine_.slot);
  return worst;
}
dvec2 LiftCrowd::tail(int li, bool gondola, int lane) const {
  if (gondola) return cabSlot(lastSlot(li, 0) + 1);
  if (lane >= 0) return slotAt(lane, lastSlot(li, lane) + 1);
  const int a = lastSlot(li, 0) + 1, b = lastSlot(li, 1) + 1;
  return a <= b ? slotAt(0, a) : slotAt(1, b);
}
int LiftCrowd::nextLook() { look_ = (look_ + 1 + int(rnd() * 5)) % 6; return look_; }

void LiftCrowd::join(int li, bool gondola, int lane, const dvec2& me) {
  mine_ = Mine{};
  const int a = lastSlot(li, 0) + 1, b = gondola ? 99 : lastSlot(li, 1) + 1;
  mine_.line = li; mine_.gondola = gondola; mine_.lane = lane >= 0 && !gondola ? lane : a <= b ? 0 : 1; mine_.slot = mine_.lane ? b : a; mine_.p = dvec2(1e6);
  // (the user, Dec 29 2026: "you walk to the gondola close by and then ... walk all the way back": by the cabins already
  // you take the place beside you, whoever stands behind it moves up by one)
  if (gondola && mine_.slot > 0 && lines_.count(li)) {
    int k = mine_.slot; double d = glm::length(cabSlot(k) - me) - 1.2;
    for (int i = 0; i < mine_.slot; i++) if (const double e = glm::length(cabSlot(i) - me); e < d) { d = e; k = i; }
    if (k < mine_.slot) {
      for (Agent& g : lines_[li].agents) if (g.state == Agent::Queue && g.lane == 0 && g.slot >= k) g.slot++;
      mine_.slot = k;
    }
  }
}
dvec2 LiftCrowd::slot(bool gondola, int k) { return placeOf(gondola, 0, std::max(0, k)); }
dvec2 LiftCrowd::place() const { return placeOf(mine_.gondola, mine_.lane, std::max(0, mine_.slot)); }
int LiftCrowd::freeSeat(int li, int car, int seats, double& after) const {
  after = -1e9;
  unsigned used = 0;
  if (auto it = lines_.find(li); it != lines_.end()) {
    if (auto r = it->second.riders.find(car); r != it->second.riders.end()) for (auto& [look, seat] : r->second) used |= 1u << seat;
    for (const Agent& g : it->second.agents) if (g.car == car && g.state != Agent::Queue) { used |= 1u << g.seat; after = std::max(after, g.leg ? -9.0 : (g.step.on ? -g.step.t : -g.t) + TURN); }
  }
  static const int BEST[6] = {1, 4, 0, 3, 2, 5};
  for (int k : BEST) if (k < seats && !(used >> k & 1)) return k;
  return -1;
}
bool LiftCrowd::taken(int li, int car) const {
  auto it = lines_.find(li);
  if (it == lines_.end()) return false;
  for (const Agent& g : it->second.agents) if (g.state == Agent::Load && g.car == car) return true;
  return it->second.called == car;
}
dvec3 LiftCrowd::beside(const LiftLine& l, size_t car, double wait, int seat) {
  const Frame f = frameOf(l, false);
  const double target = Lifts::boardTarget(l, true, false), L2 = 2 * l.L, v = l.speedAt(target);
  double past = pm(l.s[car] - target, L2);
  if (past > l.L) past -= L2;
  const double z = gondgeo::BOARD_Z + past + v * wait + CabinStep::spotZ(seat) + 0.40;
  const dvec2 w = f.out(dvec2(-l.cfg.side - 2.05 - 0.35 * std::min(1.0, wait * 5), z));
  return dvec3(w.x, 0, w.y);
}
bool LiftCrowd::slotFree(int li, const Line& Q, int lane, int slot) const {
  for (const Agent& o : Q.agents) if (o.state == Agent::Queue && o.lane == lane && o.slot == slot) return false;
  return !(mine_.line == li && mine_.slot == slot && mine_.lane == lane);
}
// up a place when the one in front is free
// (not all in the same instant: each one notices the gap a moment after it opened)
void LiftCrowd::moveUp(double dt, int li, Line& Q, bool gondola) {
  for (Agent& g : Q.agents) {
    if (g.pace <= 0) g.pace = 0.84 + rnd() * 0.32;
    if (g.state != Agent::Queue || g.slot <= 0 || !slotFree(li, Q, g.lane, g.slot - 1) || glm::length(placeOf(gondola, g.lane, g.slot) - g.p) >= (gondola ? 0.7 : 0.5)) { g.wake = -1; continue; }
    if (g.wake < 0) g.wake = g.v > 0.35 ? 0 : 0.15 + rnd() * 0.7;   // (who is walking up already just walks on)
    if ((g.wake -= dt) <= 0) { g.slot--; g.wake = -1; }
  }
  if (mine_.line == li && mine_.slot > 0 && slotFree(li, Q, mine_.lane, mine_.slot - 1) && (gondola || glm::length(placeOf(gondola, mine_.lane, mine_.slot) - mine_.p) < 0.8)) mine_.slot--;
}

void LiftCrowd::update(double dt, Lifts& lifts, World& world, const dvec3& cam, double quiet, int playerLine, int playerCar, int playerSeat) {
  playerLine_ = playerLine; playerCar_ = playerCar; playerSeat_ = playerSeat;
  auto& L = lifts.lines();
  dt = std::min(dt, 0.1);
  clock_ += dt;
  for (int li = 0; li < int(L.size()); li++) {
    LiftLine& l = L[size_t(li)];
    // (the line within reach: its nearest point)
    const dvec2 a(l.B.x, l.B.z), d = l.dir;
    const double u = std::clamp(glm::dot(dvec2(cam.x, cam.z) - a, d), 0.0, l.L);
    const bool near = glm::length(dvec2(cam.x, cam.z) - (a + d * u)) < NEAR;
    auto it = lines_.find(li);
    if (!near) { if (it != lines_.end()) lines_.erase(it); continue; }
    const bool fresh = it == lines_.end();
    Line& Q = lines_[li];
    const double busy = busyAt(li, quiet);
    if (fresh) {
      if (l.gondola) for (int k = 0; k < std::min(CAB_SLOTS, int(busy * 9)); k++) {
        if (!slotFree(li, Q, 0, k)) break;
        Agent g; g.look = nextLook(); g.slot = k; g.p = cabSlot(k); g.h = k < 4 ? PI / 2 : 0; g.onSkis = false;
        Q.agents.push_back(g);
      }
      else for (int lane = 0; lane < 2; lane++) for (int k = 0; k < waitersOf(busy, lane); k++) {
        if (!slotFree(li, Q, lane, k)) break;
        Agent g; g.look = nextLook(); g.lane = lane; g.slot = k; g.p = slotAt(lane, k); g.h = PI + (rnd() - 0.5) * 0.5;
        Q.agents.push_back(g);
      }
      for (int c = 0; c < int(l.s.size()); c++) if (l.s[size_t(c)] < l.L && !(li == playerLine && c == playerCar)) {
        if (l.gondola) for (int k = 0, n = inCabin(li, c); k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), CABIN_SEATS[k]});
        else for (int k = 0, n = hash1(c + 31, li) < 0.25 + 1.1 * busy ? std::min(ridersOf(li, c), l.seatCount()) : 0; k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), SEATS[n][k]});
      }
      Q.last = l.s;
    }
    const bool atBottom = glm::length(cam - l.bottom) < NEAR;
    if (l.gondola) cabins(dt, li, l, Q, cam, busy, atBottom); else chairs(dt, li, l, Q, cam, busy, atBottom);
    Q.last = l.s;
  }
  // (the floors of the cabins somebody steps into or out of)
  world_ = &world;
  world.cabinFloors.clear();
  auto floor = [&](int li, int car) {
    if (li < 0 || li >= int(L.size()) || car < 0 || car >= int(L[size_t(li)].s.size()) || !L[size_t(li)].gondola) return;
    const World::CabinFloor f = floorOf(L[size_t(li)], size_t(car));
    for (const auto& o : world.cabinFloors) if (o.x == f.x && o.z == f.z) return;
    world.cabinFloors.push_back(f);
  };
  floor(mine_.line, mine_.car);
  floor(holdLine_, holdCar_);
  for (const auto& [li, Q] : lines_) for (const Agent& g : Q.agents) if (g.state == Agent::Load || (g.state == Agent::Off && g.leg == 0)) floor(li, g.car);
}
World::CabinFloor LiftCrowd::floorOf(const LiftLine& l, size_t car) {
  const dvec3 p = l.cabinAt(car, 0, 0);
  const double a = std::atan2(l.fwd[car].x, l.fwd[car].y);
  return {p.x, p.z, std::cos(a), std::sin(a), p.y};
}

// a step towards `to` at up to `want` m/s, turning as one goes, or towards `face` standing still
LiftCrowd::LoadArc LiftCrowd::LoadArc::make(const dvec2& p, double h, const dvec2& load) {
  static const dvec2 POST(-4.45, 1.15);   // (the light barrier's post beside the mat)
  LoadArc A;
  h = std::max(0.2, h < 0 ? PI : h);
  for (double R = 1.7;; R -= 0.05) {   // (as wide a bend as there is room for)
    const bool last = R < 0.42;
    A.R = R; A.c2 = dvec2(load.x - R, load.y); A.th = h;
    A.c1 = p + R * dvec2(-std::cos(h), std::sin(h));
    dvec2 d = A.c2 - A.c1;
    A.l2 = glm::length(d); A.ph = std::atan2(d.x, d.y);
    if (A.ph < 0 || A.ph > h) {        // (straight away along the tangent)
      d = A.c2 - p;
      const double D = glm::length(d);
      if (D < R + 0.01 && !last) continue;
      A.l2 = std::sqrt(std::max(0.0, D * D - R * R));
      A.ph = A.th = std::atan2(d.x, d.y) + std::asin(std::min(1.0, R / std::max(D, R)));
      A.c1 = p + R * dvec2(-std::cos(A.ph), std::sin(A.ph));
    }
    bool ok = A.ph >= 0 && A.ph - h <= 0.35;
    for (int q = 0; ok && q <= 20; q++) { const double t = A.ph * q / 20; ok = glm::length(A.c2 + R * dvec2(std::cos(t), -std::sin(t)) - POST) > 0.62; }
    if (ok || last) break;
  }
  A.l1 = A.R * (A.th - A.ph); A.l3 = A.R * A.ph;
  return A;
}
void LiftCrowd::LoadArc::at(double s, dvec2& p, double& h) const {
  s = std::clamp(s, 0.0, length());
  auto on = [&](const dvec2& c, double t) { p = c + R * dvec2(std::cos(t), -std::sin(t)); h = t; };
  if (s < l1) return on(c1, th - s / R);
  s -= l1;
  if (s < l2) { on(c1, ph); p += s * dvec2(std::sin(ph), std::cos(ph)); return; }
  on(c2, ph - (s - l2) / R);
}

static void stride(dvec2& p, double& h, double& v, const dvec2& to, double want, double face, bool turn, double dt) {
  const dvec2 dl = to - p;
  const double dist = glm::length(dl);
  v += std::clamp(want * std::min(1.0, dist / 0.5) - v, -5 * dt, 3 * dt);
  if (dist > 0.03) p += dl / dist * std::min(dist, v * dt); else v = 0;
  const double hd = dist > 0.35 && turn ? std::atan2(dl.x, dl.y) : face;
  // (quick while the difference is large, gently out of it: no turn that stops dead)
  const double dh = wrapPi(hd - h), most = (v < 0.25 ? 1.1 : 2.8) * dt;
  h += std::clamp(dh * (1 - std::exp(-dt * (v < 0.25 ? 2.6 : 5.0))), -most, most);
}

void LiftCrowd::cabins(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom) {
  using namespace gondgeo;
  const double target = Lifts::boardTarget(l, true, false), L2 = 2 * l.L, off = l.L - l.loopAt(ALIGHT_Z);
  const Frame bot = frameOf(l, false), top = frameOf(l, true);
  const CabinStep::Ground ground = [&](double x, double z, double y) { return world_ ? world_->groundHeight(x, z, y) : y; };
  // a cabin comes past the platform with its doors open: all who wait step in, one after the other, as many as it seats
  for (int c = 0; atBottom && c < int(l.s.size()); c++) {
    double past = pm(l.s[size_t(c)] - target, L2);
    if (past > l.L) past -= L2;
    if (past > 1.2 || past < -(LEAD + EARLY) * l.speedAt(l.s[size_t(c)]) || Q.called == c) continue;
    Q.called = c;
    const bool mine = (li == playerLine_ && c == playerCar_) || (mine_.line == li && mine_.car == c);
    std::vector<Agent*> go;
    for (Agent& g : Q.agents) if (g.state == Agent::Queue && g.slot < 6 && glm::length(cabSlot(g.slot) - g.p) < 1.3) go.push_back(&g);
    std::sort(go.begin(), go.end(), [](const Agent* a, const Agent* b) { return a->slot < b->slot; });
    int n = 0, before = 0;
    for (Agent* g : go) {
      const bool behind = mine_.line == li && mine_.slot >= 0 && g->slot > mine_.slot;
      if (n >= l.seatCount() - int(mine) || (!mine && behind)) break;   // (nobody behind you pushes past you)
      if (mine && !behind && mine_.slot > 0) before++;
      {   // (too far back to be at the doors before they close: the next cabin)
        const int turn = n + int(mine && (behind || mine_.slot <= 0));
        const dvec3 b = beside(l, size_t(c), EARLY + TURN * turn, 1);
        if (glm::length(bot.in(b.x, b.z) - g->p) > 1.6 * (EARLY + TURN * turn + 0.5)) break;
      }
      g->state = Agent::Load; g->leg = 0; g->car = c; g->seat = mine ? CABIN_SEATS[n] : n ? CABIN_SEATS[n - 1] : 1;
      const int turn = n + int(mine && (behind || mine_.slot <= 0));
      g->t = -EARLY - TURN * turn + (turn ? (rnd() - 0.5) * 0.26 : 0.0);   // (never like clockwork; the last ones a little quicker, the doors are closing)
      g->rate = turn < 3 ? 1.08 + rnd() * 0.24 : 1.18 + rnd() * 0.16;
      n++;
    }
    if (mine) mine_.before = before;
  }
  for (int c = 0; c < int(l.s.size()); c++) {
    const double q = l.s[size_t(c)], p = c < int(Q.last.size()) ? Q.last[size_t(c)] : q;
    auto crossed = [&](double at) { const double x = pm(q - at, L2), y = pm(at - p, L2); return x < 12 && y < 12 && q != p; };
    if (watched() && crossed(target) && atBottom) { int in = 0; for (const Agent& g : Q.agents) in += g.car == c && g.state == Agent::Load; auto r = Q.riders.find(c); SL_INFO("[cabin] %.2f line %d car %d at the platform: %d aboard, %d getting in%s", clock_, li, c, r == Q.riders.end() ? 0 : int(r->second.size()), in, li == playerLine_ && c == playerCar_ ? ", yours" : ""); }
    if (crossed(target) && !atBottom && !(li == playerLine_ && c == playerCar_)) { Q.riders.erase(c); for (int k = 0, n = inCabin(li, c); k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), CABIN_SEATS[k]}); }
    if (crossed(off) || (q > off && q < l.L + 8)) {   // the top: out onto the platform, one after the other
      auto r = Q.riders.find(c);
      if (r != Q.riders.end()) {
        int k = li == playerLine_ && c == playerCar_ ? 1 : 0;
        if (glm::length(cam - l.top) < NEAR) for (auto& [look, seat] : r->second) {
          Agent g; g.state = Agent::Off; g.look = look; g.seat = seat; g.car = c; g.t = k ? -0.75 * k + (rnd() - 0.5) * 0.4 : 0; g.rate = k < 3 ? 1.02 + rnd() * 0.22 : 1.12 + rnd() * 0.16; k++; g.p = top.in(l.pos[size_t(c)].x, l.pos[size_t(c)].z); g.h = PI / 2; g.onSkis = false;
          Q.agents.push_back(g);
        }
        Q.riders.erase(r);
      }
    }
  }
  moveUp(dt, li, Q, true);
  Q.spawn -= dt;
  if (Q.spawn <= 0 && atBottom) {   // newcomers come up the ramp, their skis on their backs
    const bool you = mine_.line == li && mine_.slot >= 0;
    Q.spawn = (2.6 + rnd() * 5 + 10 * (1 - busy)) * (you ? 0.6 : 1);
    const int most = std::min(CAB_SLOTS, std::max(int(busy * 9), you ? mine_.slot + 1 + int(hash1(li, int(clock_ / 40)) * 5) : 0));
    const double x = -9 + rnd() * 8, z = -34 - rnd() * 8;
    for (int k = 0, n = 1 + int(rnd() * 3.6); k < n; k++) {   // (on their own or a few together)
      const int next = lastSlot(li, 0) + 1;
      if (next >= most) break;
      Agent g; g.look = nextLook(); g.slot = next; g.p = dvec2(x + (k & 1 ? 0.9 : 0) + rnd() * 0.3, z - 0.9 * k); g.h = 0; g.v = 1.2; g.onSkis = false;
      Q.agents.push_back(g);
    }
  }
  for (size_t i = 0; i < Q.agents.size();) {
    Agent& g = Q.agents[i];
    {   // (the skis: off the back in time for one's turn, into the tube; at the top out of it and onto the back)
      double want = 0;
      if (g.state == Agent::Load) { want = g.step.on ? g.step.rack() : g.t > -TAKE ? 0.4 : 0; g.rackCar = g.car; g.rackHand = CabinStep::hand(g.seat, false); }
      else if (g.state == Agent::Off && g.leg == 0 && g.car >= 0) { want = g.step.on ? g.step.rack() : 1; g.rack = std::max(g.rack, g.step.on ? 0.0 : 1.0); g.rackCar = g.car; g.rackHand = CabinStep::hand(g.seat, true); }
      const double most = dt * (want > 0.4 || g.rack > 0.4 ? 1.6 : 0.4 / TAKES);
      g.rack += std::clamp(want - g.rack, -most, most);
    }
    if (g.state == Agent::Load) {   // into the cabin as it creeps by
      g.t += dt;
      if (g.leg == 1) {   // (stood inside: down onto the seat)
        if (g.t > g.sitFor) { tell(li, "sits", g.car, g.seat); Q.riders[g.car].push_back({g.look, g.seat}); Q.agents.erase(Q.agents.begin() + long(i)); } else i++;
        continue;
      }
      if (!g.step.on) {   // your turn is coming: along beside the doors, behind the one who steps in before you
        const dvec3 b = beside(l, size_t(g.car), std::max(0.0, -g.t), g.seat);
        dvec2 at = bot.in(b.x, b.z);
        const double far = glm::length(at - g.p), e = l.endDist(l.s[size_t(g.car)]);
        if (e > 8.9 && g.t > 0) { tell(li, "too late, waits for the next", g.car, g.seat); g.state = Agent::Queue; g.slot = std::min(CAB_SLOTS - 1, lastSlot(li, 0) + 1); g.car = -1; i++; continue; }   // (the doors are closing: the next one, then)
        if (std::fabs(at.y - g.p.y) > 0.9) at.x = std::min(at.x, -6.75);   // (behind those who stand at the doors already)
        if (g.t < 0 || far > 0.45) { stride(g.p, g.h, g.v, at, std::clamp(far / std::max(0.4, -g.t) + 0.6, 0.9, 2.0), -g.t > 0.5 && far > 0.12 ? 0.7 : PI / 2, true, dt); i++; continue; }
      }
      const dvec2 wf = bot.out(g.p);
      if (!g.step.on) tell(li, "steps in", g.car, g.seat);
      if (!g.step.on) g.step.in(l, size_t(g.car), dvec3(wf.x, ground(wf.x, wf.y, 1e30), wf.y), bot.yaw + g.h, g.seat, g.rate);
      const bool done = g.step.tick(l, dt, ground);
      g.p = bot.in(g.step.root.x, g.step.root.z); g.h = wrapPi(g.step.heading - bot.yaw); g.v = std::min(1.6, g.step.speed);
      if (done) { tell(li, "stands inside", g.car, g.seat); g.from = l.inCabin(size_t(g.car), g.step.root); g.leg = 1; g.t = rnd() < 0.35 ? 0 : -rnd() * 0.9; g.sitFor = 0.42 + rnd() * 0.4; g.face = wrapPi(g.step.heading - std::atan2(l.fwd[size_t(g.car)].x, l.fwd[size_t(g.car)].y)); }   // (one drops onto the seat, the next stands a moment and looks round first)
    } else if (g.state == Agent::Off) {
      static const dvec2 W[6] = {{PLAT_X + 0.5, 0.4}, {6.3, -4.6}, {OUT_X, GATE_Z}, {5.2, RAMP_Z}, {5.6, FOOT_Z - 2.5}, {13, -70}};
      g.t += dt;
      if (g.leg == 0 && g.car >= 0) {   // (up off the seat and out of the doors, in turn)
        if (g.t >= 0 && g.t < dt) tell(li, "gets up", g.car, g.seat);
        if (!g.step.on) g.step.out(l, size_t(g.car), g.seat, g.rate);
        const bool done = g.step.tick(l, g.t < 0 ? 0 : dt, ground);
        g.p = top.in(g.step.root.x, g.step.root.z); g.h = wrapPi(g.step.heading - top.yaw); g.v = std::min(1.6, g.step.speed);
        if (done) { tell(li, "is out", g.car, g.seat); g.car = -1; g.v = 0.9; }
        i++; continue;
      }
      g.step.fade(dt);
      if (g.leg == 5 && g.t > 0 && g.v < 0.05 && !g.onSkis) { g.onSkis = true; }
      // (everybody in a lane of their own, and nobody walks into the one in front: who is behind waits a moment, who stands too
      // close steps aside)
      const dvec2 to = W[std::min(g.leg, 5)] + dvec2((g.seat % 3 - 1) * 0.52 + (g.seat >= 3 ? 0.24 : 0) + (hash1(g.look, g.seat) - 0.5) * 0.12, 0);
      double room = 1; dvec2 aside(0);
      for (const Agent& o : Q.agents) if (&o != &g && o.state == Agent::Off && !g.onSkis) {
        const dvec2 d = o.p - g.p; const double far = std::max(0.02, glm::length(d));
        if (far > 1.1) continue;
        if (far < 0.72) aside -= d / far * (0.72 - far);
        const dvec2 go = to - g.p; const double gl = glm::length(go);
        if (gl > 0.1 && glm::dot(d, go) / (far * gl) > 0.55) room = std::min(room, std::clamp((far - 0.62) / 0.4, 0.0, 1.0));
      }
      g.p += aside * std::min(1.0, dt * 2.6);
      if (glm::length(to - g.p) < 0.45 && g.leg < 5) { g.leg++; if (g.leg == 5) { g.t = 0; g.v = 0; g.from = g.p; } }
      if (g.leg == 5 && g.t < 3.5) { g.v = 0; g.onSkis = g.t > 1.8; i++; continue; }   // (into the skis)
      stride(g.p, g.h, g.v, to, g.leg == 5 ? 6.5 * g.pace : 1.35 * g.pace * room, g.h, true, dt);
      if (g.p.y < -62 || g.t > 60) { Q.agents.erase(Q.agents.begin() + long(i)); continue; }
    } else {
      dvec2 to = cabSlot(g.slot);
      const double me = hash1(int(g.look * 17 + g.seat), g.slot * 3 + li), turnT = std::floor(clock_ / 9 + me * 7), look = hash1(int(turnT), int(me * 997));
      double face = g.slot < 4 ? PI / 2 : 0;
      face += look < 0.4 ? 0 : look < 0.7 ? -0.8 : (me - 0.5) * 1.2;
      // (round the operator's cabin, through the gate)
      if (g.p.y < FOOT_Z - 0.6) to = dvec2(gondgeo::LANE_X, FOOT_Z);
      else if (g.p.y < GATE_Z - 0.4 && to.y > GATE_Z) to = dvec2(gondgeo::LANE_X, GATE_Z + 0.2);
      stride(g.p, g.h, g.v, to, 1.3 * g.pace, face, true, dt);
    }
    i++;
  }
}

void LiftCrowd::chairs(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom) {
  auto riders = [&](int c) { return hash1(c + 31, li) < 0.25 + 1.1 * busy ? std::min(ridersOf(li, c), l.seatCount()) : 0; };
  const bool you = mine_.line == li && mine_.slot >= 0;
  const double target = Lifts::boardTarget(l, true, false), L2 = 2 * l.L, off = l.L - l.loopAt(3.2);
  const Frame top = frameOf(l, true);
  // a car is coming: the next ones go onto the mat
  for (int c = 0; atBottom && c < int(l.s.size()); c++) {
    const double to = pm(target - l.s[size_t(c)], L2);
    if (to > 60) continue;
    const double eta = l.travelTime(l.s[size_t(c)], to);
    const bool mine = (li == playerLine_ && c == playerCar_) || (mine_.line == li && mine_.car == c);
    if (eta > (mine && mine_.line == li && mine_.slot < 0 ? 9.0 : 5.6) || eta < 4.6) continue;
    bool taken = false;
    for (const Agent& g : Q.agents) taken |= g.state == Agent::Load && g.car == c;
    if (taken) continue;
    // everybody who waits at the gate, as many as it seats, the front row first
    std::vector<Agent*> go;
    for (Agent& g : Q.agents) if (g.state == Agent::Queue && g.slot < 2 && glm::length(slotAt(g.lane, g.slot) - g.p) < 1.0) go.push_back(&g);
    std::sort(go.begin(), go.end(), [&](const Agent* a, const Agent* b) { return a->slot != b->slot ? a->slot < b->slot : (a->lane == (c & 1)) > (b->lane == (c & 1)); });
    // (while you are on your way up to the gate a few of them stay, and ride with you)
    int n = std::min(int(go.size()), std::min(l.seatCount(), 4) - int(mine)), my = l.preferredSeat();
    if (!mine && you) n = std::min(n, std::max(0, int(go.size()) - 3));
    const int a0 = int(rnd() * 4);   // (each has a share of the time of their own: never two by chance in the same instant)
    for (int k = 0, put = 0; put < n && k < int(go.size()); k++) {
      Agent& g = *go[size_t(k)];
      if (!mine && you && g.lane == mine_.lane && g.slot > mine_.slot) continue;   // (nobody behind you pushes past you)
      // (beside you: the seats next to yours first)
      int seat = SEATS[n][put];
      if (mine) { seat = -1; for (int r = 1, q = 0; r < l.seatCount() && seat < 0; r++) for (int s : {my - r, my + r}) if (s >= 0 && s < l.seatCount() && q++ == put) { seat = s; break; } if (seat < 0) break; }
      g.state = Agent::Load; g.car = c; g.seat = seat; g.arcOn = false; g.leg = 0;
      g.delay = std::min(0.95, put * 0.2 + rnd() * 0.5); g.sitAt = -0.55 + 0.62 * ((put * 3 + a0) % 4 + rnd()) / 4; g.sitFor = 0.44 + 0.62 * ((put * 3 + a0) % 4 + rnd()) / 4;   // (who starts first, who feels the seat first, who drops onto it and who lets themselves down)
      g.t = eta - 0.4 - rnd() * 0.6 - (eta > 5.6 ? 1.2 : 0);   // (called early, because you start from further back: out of your way)
      put++;
    }
  }
  for (int c = 0; c < int(l.s.size()); c++) {
    const double q = l.s[size_t(c)], p = c < int(Q.last.size()) ? Q.last[size_t(c)] : q;
    auto crossed = [&](double at) { const double x = pm(q - at, L2), y = pm(at - p, L2); return x < 12 && y < 12 && q != p; };
    double past = pm(q - target, L2);
    if (past > l.L) past -= L2;
    bool boards = false;
    for (Agent& g : Q.agents) if (g.state == Agent::Load && g.car == c) {   // (the seat at your knees: down onto it, everyone in their own moment)
      boards = true;
      if (g.leg == 0 && past > g.sitAt) { tell(li, "feels the seat", g.car, g.seat); g.leg = 1; g.t = 0; g.from = frameOf(l, false).out(g.p); g.face = l.yaw + g.h; }
    }
    if (crossed(target) && !boards && !atBottom && !(li == playerLine_ && c == playerCar_)) { Q.riders.erase(c); for (int k = 0, n = riders(c); k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), SEATS[n][k]}); }
    if (crossed(off) || (q > off && q < l.L + 30)) {
      auto r = Q.riders.find(c);
      if (r != Q.riders.end()) {
        if (glm::length(cam - l.top) < NEAR) for (auto& [look, seat] : r->second) {
          const Seat st = l.seatInto(size_t(c), seat);
          Agent g; g.state = Agent::Off; g.look = look; g.seat = seat; g.p = top.in(st.pos.x, st.pos.z); g.h = PI; g.v = 1.8;
          g.car = c; g.t = -rnd() * 0.6; g.pace = 0.84 + rnd() * 0.3;   // (up off the seat one a little after the other)
          Q.agents.push_back(g);
        }
        Q.riders.erase(r);
      }
    }
  }
  moveUp(dt, li, Q, false);
  // newcomers ski in to the end of the queue
  Q.spawn -= dt;
  if (Q.spawn <= 0 && atBottom) {
    Q.spawn = (2.2 + rnd() * 5 + 9 * (1 - busy)) * (you ? 0.6 : 1);
    const double x = -14 + rnd() * 12, z = 46 + rnd() * 10;
    for (int k = 0, n = 1 + int(rnd() * 3.6); k < n; k++) {   // (on their own or a few together, in both lanes)
      const int a = lastSlot(li, 0) + 1, b = lastSlot(li, 1) + 1, lane = a == b ? rnd() < 0.5 : b < a, next = lane ? b : a;
      if (next >= (you ? std::max(waitersOf(busy, lane), 1 + int(hash1(li * 2 + lane, int(clock_ / 40)) * 3)) : waitersOf(busy, lane))) break;
      Agent g; g.look = nextLook(); g.lane = lane; g.slot = next; g.p = dvec2(x + (k & 1 ? 1.6 : 0), z + 2.6 * k); g.h = PI; g.v = 5;
      Q.agents.push_back(g);
    }
  }
  for (size_t i = 0; i < Q.agents.size();) {
    Agent& g = Q.agents[i];
    if (g.state == Agent::Load && g.leg == 1) {   // (on the way down onto the seat)
      if ((g.t += dt) < g.sitFor) i++; else { tell(li, "sits", g.car, g.seat); Q.riders[g.car].push_back({g.look, g.seat}); Q.agents.erase(Q.agents.begin() + long(i)); }
      continue;
    }
    if (g.state == Agent::Off && g.car >= 0) {   // (still on it, until one gets up; fast-forwarded: at once)
      const Seat st = l.seatInto(size_t(g.car), g.seat);
      g.p = top.in(st.pos.x, st.pos.z);
      if ((g.t += dt) < 0 && pm(l.s[size_t(g.car)] - off, L2) < 1.5) { i++; continue; }
      tell(li, "gets up", g.car, g.seat); g.t = 0; g.car = -1;
    }
    dvec2 to;
    double want = 2.0, face = PI;
    bool turn = true;
    if (g.state == Agent::Queue) {
      to = slotAt(g.lane, g.slot);
      const double me = hash1(int(g.look * 17 + g.lane * 5 + g.seat), g.slot * 3 + li), turnT = std::floor(clock_ / 9 + me * 7);
      to += dvec2((me - 0.5) * 0.34, (hash1(g.look + 3, g.slot + li) - 0.5) * 0.45);
      const double look = hash1(int(turnT), int(me * 997));
      face = PI + (look < 0.35 ? 0.0 : look < 0.65 ? (g.lane ? -1.0 : 1.0) * (0.7 + 0.5 * me) : look < 0.85 ? (me - 0.5) * 0.9 : (g.lane ? 1.0 : -1.0) * 0.6);
      if (g.p.y > liftgeo::MOUTH_Z + 1) { to = dvec2(LANE_X[g.lane], liftgeo::MOUTH_Z + 0.6); want = 4.5; }   // (in by the nets' mouth)
      else if (g.p.y > 19) { to = dvec2(LANE_X[g.lane], 17.5); want = 3.6; }
      else want = 1.5 * g.pace;
    } else if (g.state == Agent::Load) {
      const double lat = (g.seat - 1.5) * 0.62;
      const dvec2 load(-l.cfg.side - lat, liftgeo::LOAD_Z + 0.3);
      g.t -= dt;
      if (g.delay > 0) { if (g.delay <= dt) tell(li, "sets off", g.car, g.seat); g.delay -= dt; stride(g.p, g.h, g.v, g.p, 0, PI, false, dt); i++; continue; }   // (the one in front goes first)
      const dvec2 gate(LANE_X[g.lane], liftgeo::GATE_Z - 1.0);
      if (!g.arcOn && g.p.y > gate.y + 0.35) {   // (out through the gate)
        to = gate;
        want = std::clamp((g.p.y - gate.y + LoadArc::make(gate, PI, load).length()) / std::max(0.35, g.t), 0.8, 3.0);
      } else {   // (and round onto the mat in one curve)
        if (!g.arcOn) { g.arc = LoadArc::make(g.p, g.h, load); g.arcS = 0; g.arcOn = true; g.turnV = 0; }
        const double left = g.arc.length() - g.arcS, v = std::clamp(left / std::max(0.35, g.t), 0.5, 3.0) * std::min(1.0, 0.12 + left / 0.8);
        g.v += std::clamp(v - g.v, -5 * dt, 3 * dt);
        g.arcS = std::min(g.arc.length(), g.arcS + g.v * dt);
        if (left < 0.02) g.v = 0;
        double h = g.h;
        dvec2 q;
        g.arc.at(std::min(g.arc.length(), g.arcS + 0.22 * g.v), q, h);   // (the body a moment ahead of the bend: it begins and ends softly)
        const double dh = wrapPi(h - g.h), rate = std::clamp(dh * 6.0, -3.0, 3.0);
        g.turnV += std::clamp(rate - g.turnV, -9.0 * dt, 9.0 * dt);
        g.h += g.turnV * dt;
        g.arc.at(g.arcS, g.p, h);
        i++; continue;
      }
    } else {
      const double x = 3.4 + (g.seat - 1.5) * 1.15;
      to = g.p.y > -12 ? dvec2(x, -13) : dvec2(x * 2.2 + 3, -60);
      want = (g.p.y > -12 ? 4.4 : 7.5) * g.pace;
      g.t += dt;
      if (g.p.y < -52 || g.t > 30) { Q.agents.erase(Q.agents.begin() + long(i)); continue; }
    }
    stride(g.p, g.h, g.v, to, want, face, turn, dt);
    i++;
  }
}

void LiftCrowd::add(People& people, Lifts& lifts, World& world, const dvec3& cam) const {
  if (people.skierKinds.empty()) return;
  auto& L = lifts.lines();
  for (const auto& [li, Q] : lines_) {
    if (li >= int(L.size())) continue;
    const LiftLine& l = L[size_t(li)];
    const Frame F[2] = {frameOf(l, false), frameOf(l, true)};
    auto kind = [&](int look) { return people.skierKinds[size_t(look) % people.skierKinds.size()]; };
    // (sat in a cabin or on a chair; k < 1: on the way down onto the seat from where one stood in the cabin)
    auto sat = [&](int look, int c, int seat, double k, const dvec2& from, double face = 0) {
      const Seat st = l.seatInto(size_t(c), seat);
      Person p;
      p.kind = kind(look); p.pos = st.pos - dvec3(0, 0.45, 0); p.yaw = std::atan2(st.fwd.x, st.fwd.z);
      if (k < 1 && !l.gondola) {   // (a chair: from where the skis stand on the mat)
        const double e = k * k * (3 - 2 * k), y = world.groundHeight(from.x, from.y);
        p.pos = dvec3(from.x, y, from.y) + (p.pos - dvec3(from.x, y, from.y)) * e; p.yaw = face + wrapPi(p.yaw - face) * e;
      } else if (k < 1) { const dvec3 a = l.cabinAt(size_t(c), from.x, from.y); const double e = k * k * (3 - 2 * k); p.pos.x = a.x + (p.pos.x - a.x) * e; p.pos.z = a.z + (p.pos.z - a.z) * e; }
      p.skis = !l.gondola; p.anim = PAnim::Sit; p.speed = 0;
      if (l.gondola) p.cabin = float(LiftLine::CABIN_FLOOR - LiftLine::CABIN_SEAT);
      if (l.gondola) { p.pack = true; p.rack = 1; l.rackOf(size_t(c), seat, p.rackAt, p.rackUp, p.rackOut); }   // (a cabin's skis are in the tubes on its door)
      people.add(p);
    };
    for (const Agent& g : Q.agents) {
      if (g.car >= 0 && g.car < int(l.pos.size()) && ((g.state == Agent::Off && g.leg == 0 && g.t < 0) || (g.state == Agent::Load && g.leg == 1))) {
        if (glm::length(l.pos[size_t(g.car)] - cam) >= 130) continue;
        if (g.state == Agent::Load && g.t < 0 && l.gondola) {   // (inside, still standing in front of one's seat)
          Person p;
          const dvec2& fw = l.fwd[size_t(g.car)];
          p.kind = kind(g.look); p.pos = l.cabinAt(size_t(g.car), g.from.x, g.from.y); p.yaw = std::atan2(fw.x, fw.y) + g.face; p.anim = PAnim::Idle; p.speed = 0;
          p.pack = true; p.rack = 1; l.rackOf(size_t(g.car), g.seat, p.rackAt, p.rackUp, p.rackOut);
          people.add(p);
        } else sat(g.look, g.car, g.seat, g.state == Agent::Load ? std::min(1.0, g.t / g.sitFor) : 1, g.from, g.face);   // (in turn: still on the seat)
        continue;
      }
      const Frame& f = F[g.state == Agent::Off];
      const dvec2 w = f.out(g.p);
      if (std::hypot(w.x - cam.x, w.y - cam.z) > 160) continue;
      Person p;
      p.kind = kind(g.look); p.pos = dvec3(w.x, world.groundHeight(w.x, w.y), w.y); p.yaw = f.yaw + g.h;
      p.speed = g.v;
      if (g.step.on) { p.step = g.step.pose; if (g.car >= 0) p.pos.y = g.step.root.y; }
      if (l.gondola && !g.onSkis) {   // (on foot, the skis on the back; into the tube on the door as they step in, out of it at the top)
        p.pack = true; p.anim = g.v < 0.2 ? PAnim::Idle : PAnim::Walk;
        if (g.rack > 0 && g.rackCar >= 0 && g.rackCar < int(l.pos.size())) { p.rack = float(g.rack); p.rackHand = g.rackHand; l.rackOf(size_t(g.rackCar), g.seat, p.rackAt, p.rackUp, p.rackOut); }
      }
      else { p.skis = p.poles = true; p.anim = g.state == Agent::Queue && g.v < 0.25 ? PAnim::Idle : PAnim::Ski; }   // (waiting: upright, looking about, stamping the cold out)
      people.add(p);
    }
    for (const auto& [c, r] : Q.riders) {
      if (c >= int(l.pos.size()) || glm::length(l.pos[size_t(c)] - cam) > 130) continue;
      const bool mine = li == playerLine_ && c == playerCar_;
      for (auto& [look, seat] : r) {
        if (mine && seat == playerSeat_) continue;
        sat(look, c, seat, 1, dvec2(0));
      }
    }
    // the operator, by the mat, watching the chairs
    if (glm::length(l.bottom - cam) < 120 && !people.fanKinds.empty()) {
      const dvec2 w = F[0].out(l.gondola ? dvec2(-7.35, -3.6) : dvec2(-l.cfg.side - 2.6, 0.4));
      Person p;
      p.kind = people.fanKinds[0]; p.pos = dvec3(w.x, world.groundHeight(w.x, w.y), w.y); p.yaw = F[0].yaw + PI / 2; p.anim = PAnim::Idle; p.speed = 0;
      people.add(p);
    }
  }
}

} // namespace sl
