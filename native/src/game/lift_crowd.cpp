#include "game/lift_crowd.h"
#include "game/people.h"
#include "world/chair_station.h"
#include "world/gondola_station.h"
#include "world/lifts.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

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
double busyAt(int line, double quiet) {
  const double t = clock_ / 95 + line * 7.31, k = std::floor(t), u = t - k, e = u * u * (3 - 2 * u);
  const double a = hash1(line + 11, int(k)), b = hash1(line + 11, int(k) + 1), v = a + (b - a) * e;
  return std::pow(v, 1.5) * (1 - 0.8 * quiet);
}
int waitersOf(double busy, int lane) { return std::clamp(int(busy * 7.5 - 0.6 - lane * 1.3), 0, SLOTS); }
int ridersOf(int line, int car) { const double h = hash1(line, car); return h < 0.34 ? 0 : h < 0.55 ? 1 : h < 0.85 ? 2 : 3; }
const int SEATS[4][3] = {{0, 0, 0}, {1, 0, 0}, {1, 2, 0}, {0, 1, 3}};
// who comes along in your chair / your cabin: often nobody, sometimes one, two or three
int alongOf(int line, int car) { const double h = hash1(line * 3 + 5, car + 17); return h < 0.38 ? 0 : h < 0.66 ? 1 : h < 0.88 ? 2 : 3; }
int inCabin(int line, int car) { const double h = hash1(line * 5 + 1, car); return h < 0.34 ? 0 : h < 0.52 ? 1 : h < 0.72 ? 2 : h < 0.86 ? 3 : h < 0.95 ? 4 : 5; }
const int CABIN_SEATS[5] = {4, 0, 2, 3, 5};   // (beside and opposite seat 1)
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

void LiftCrowd::join(int li, bool gondola, int lane) {
  mine_ = Mine{};
  const int a = lastSlot(li, 0) + 1, b = gondola ? 99 : lastSlot(li, 1) + 1;
  mine_.line = li; mine_.gondola = gondola; mine_.lane = lane >= 0 && !gondola ? lane : a <= b ? 0 : 1; mine_.slot = mine_.lane ? b : a; mine_.p = dvec2(1e6);
}
dvec2 LiftCrowd::place() const { return placeOf(mine_.gondola, mine_.lane, std::max(0, mine_.slot)); }
bool LiftCrowd::taken(int li, int car) const {
  auto it = lines_.find(li);
  if (it == lines_.end()) return false;
  for (const Agent& g : it->second.agents) if (g.state == Agent::Load && g.car == car) return true;
  return it->second.called == car;
}
bool LiftCrowd::slotFree(int li, const Line& Q, int lane, int slot) const {
  for (const Agent& o : Q.agents) if (o.state == Agent::Queue && o.lane == lane && o.slot == slot) return false;
  return !(mine_.line == li && mine_.slot == slot && mine_.lane == lane);
}
// up a place when the one in front is free
void LiftCrowd::moveUp(int li, Line& Q, bool gondola) {
  for (Agent& g : Q.agents) if (g.state == Agent::Queue && g.slot > 0 && slotFree(li, Q, g.lane, g.slot - 1) && glm::length(placeOf(gondola, g.lane, g.slot) - g.p) < (gondola ? 0.7 : 0.5)) g.slot--;
  if (mine_.line == li && mine_.slot > 0 && slotFree(li, Q, mine_.lane, mine_.slot - 1) && glm::length(placeOf(gondola, mine_.lane, mine_.slot) - mine_.p) < 0.8) mine_.slot--;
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
        else for (int k = 0, n = hash1(c + 31, li) < 0.25 + 1.1 * busy ? ridersOf(li, c) : 0; k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), SEATS[n][k]});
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
static void stride(dvec2& p, double& h, double& v, const dvec2& to, double want, double face, bool turn, double dt) {
  const dvec2 dl = to - p;
  const double dist = glm::length(dl);
  v += std::clamp(want * std::min(1.0, dist / 0.5) - v, -5 * dt, 3 * dt);
  if (dist > 0.03) p += dl / dist * std::min(dist, v * dt); else v = 0;
  const double hd = dist > 0.35 && turn ? std::atan2(dl.x, dl.y) : face;
  h += std::clamp(wrapPi(hd - h), -(v < 0.25 ? 0.9 : 3.2) * dt, (v < 0.25 ? 0.9 : 3.2) * dt);
}

void LiftCrowd::cabins(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom) {
  using namespace gondgeo;
  const double target = Lifts::boardTarget(l, true, false), L2 = 2 * l.L, off = l.L - l.loopAt(ALIGHT_Z);
  const Frame bot = frameOf(l, false), top = frameOf(l, true);
  const CabinStep::Ground ground = [&](double x, double z, double y) { return world_ ? world_->groundHeight(x, z, y) : y; };
  // a cabin comes past the platform with its doors open: the first ones step in, one after the other
  for (int c = 0; atBottom && c < int(l.s.size()); c++) {
    const double gone = pm(l.s[size_t(c)] - target, L2);
    if (gone > 1.2 || Q.called == c) continue;
    Q.called = c;
    const bool mine = (li == playerLine_ && c == playerCar_) || (mine_.line == li && mine_.car == c);
    if (!mine && mine_.line == li && mine_.slot == 0) continue;   // (your turn next: the one behind you doesn't push past)
    int n = mine ? alongOf(li, c) : 1 + int(hash1(c + 3, li + int(clock_ / 60)) * 2.4), k = 0;
    for (int slot = 0; slot < 5 && k < n; slot++) for (Agent& g : Q.agents) if (g.state == Agent::Queue && g.slot == slot && g.p.y > -6.5) {
      if (!mine && mine_.line == li && mine_.slot >= 0 && mine_.slot < slot) break;
      g.state = Agent::Load; g.car = c; g.seat = mine ? CABIN_SEATS[k] : k ? CABIN_SEATS[k - 1] : 1; g.t = -0.10 - 0.85 * (k + (mine ? 1 : 0)); k++;
      break;
    }
  }
  for (int c = 0; c < int(l.s.size()); c++) {
    const double q = l.s[size_t(c)], p = c < int(Q.last.size()) ? Q.last[size_t(c)] : q;
    auto crossed = [&](double at) { const double x = pm(q - at, L2), y = pm(at - p, L2); return x < 12 && y < 12 && q != p; };
    if (crossed(target) && !atBottom && !(li == playerLine_ && c == playerCar_)) { Q.riders.erase(c); for (int k = 0, n = inCabin(li, c); k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), CABIN_SEATS[k]}); }
    if (crossed(off) || (q > off && q < l.L + 8)) {   // the top: out onto the platform, one after the other
      auto r = Q.riders.find(c);
      if (r != Q.riders.end()) {
        int k = li == playerLine_ && c == playerCar_ ? 1 : 0;
        if (glm::length(cam - l.top) < NEAR) for (auto& [look, seat] : r->second) {
          Agent g; g.state = Agent::Off; g.look = look; g.seat = seat; g.car = c; g.t = -0.6 * k++; g.p = top.in(l.pos[size_t(c)].x, l.pos[size_t(c)].z); g.h = PI / 2; g.onSkis = false;
          Q.agents.push_back(g);
        }
        Q.riders.erase(r);
      }
    }
  }
  moveUp(li, Q, true);
  Q.spawn -= dt;
  if (Q.spawn <= 0 && atBottom) {   // newcomers come up the ramp, their skis on their backs
    Q.spawn = 2.6 + rnd() * 5 + 10 * (1 - busy);
    const int next = lastSlot(li, 0) + 1;
    if (next < std::min(CAB_SLOTS, int(busy * 9))) {
      Agent g; g.look = nextLook(); g.slot = next; g.p = dvec2(-9 + rnd() * 8, -34 - rnd() * 8); g.h = 0; g.v = 1.2; g.onSkis = false;
      Q.agents.push_back(g);
    }
  }
  for (size_t i = 0; i < Q.agents.size();) {
    Agent& g = Q.agents[i];
    if (g.state == Agent::Load) {   // into the cabin as it creeps by
      g.t += dt;
      if (g.t < 0) { stride(g.p, g.h, g.v, cabSlot(0) + (cabSlot(1) - cabSlot(0)) * 0.35, 1.3, PI / 2, true, dt); i++; continue; }
      const dvec2 wf = bot.out(g.p);
      if (!g.step.on) g.step.in(l, size_t(g.car), dvec3(wf.x, ground(wf.x, wf.y, 1e30), wf.y), bot.yaw + g.h, g.seat, 1.18);
      const bool done = g.step.tick(l, dt, ground);
      g.p = bot.in(g.step.root.x, g.step.root.z); g.h = wrapPi(g.step.heading - bot.yaw); g.v = std::min(1.6, g.step.speed);
      if (done) { Q.riders[g.car].push_back({g.look, g.seat}); Q.agents.erase(Q.agents.begin() + long(i)); continue; }
    } else if (g.state == Agent::Off) {
      static const dvec2 W[6] = {{PLAT_X + 0.5, 0.4}, {6.3, -4.6}, {OUT_X, GATE_Z}, {5.2, RAMP_Z}, {5.6, FOOT_Z - 2.5}, {13, -70}};
      g.t += dt;
      if (g.leg == 0 && g.car >= 0) {   // (up off the seat and out of the doors, in turn)
        if (!g.step.on) g.step.out(l, size_t(g.car), g.seat, 1.12);
        const bool done = g.step.tick(l, g.t < 0 ? 0 : dt, ground);
        g.p = top.in(g.step.root.x, g.step.root.z); g.h = wrapPi(g.step.heading - top.yaw); g.v = std::min(1.6, g.step.speed);
        if (done) { g.car = -1; g.v = 0.9; }
        i++; continue;
      }
      g.step.fade(dt);
      if (g.leg == 5 && g.t > 0 && g.v < 0.05 && !g.onSkis) { g.onSkis = true; }
      const dvec2 to = W[std::min(g.leg, 5)] + dvec2((hash1(g.look, g.seat) - 0.5) * 0.7, 0);
      if (glm::length(to - g.p) < 0.45 && g.leg < 5) { g.leg++; if (g.leg == 5) { g.t = 0; g.v = 0; g.from = g.p; } }
      if (g.leg == 5 && g.t < 3.5) { g.v = 0; g.onSkis = g.t > 1.8; i++; continue; }   // (into the skis)
      stride(g.p, g.h, g.v, to, g.leg == 5 ? 6.5 : 1.35, g.h, true, dt);
      if (g.p.y < -62 || g.t > 60) { Q.agents.erase(Q.agents.begin() + long(i)); continue; }
    } else {
      dvec2 to = cabSlot(g.slot);
      const double me = hash1(int(g.look * 17 + g.seat), g.slot * 3 + li), turnT = std::floor(clock_ / 9 + me * 7), look = hash1(int(turnT), int(me * 997));
      double face = g.slot < 4 ? PI / 2 : 0;
      face += look < 0.4 ? 0 : look < 0.7 ? -0.8 : (me - 0.5) * 1.2;
      // (round the operator's cabin, through the gate)
      if (g.p.y < FOOT_Z - 0.6) to = dvec2(gondgeo::LANE_X, FOOT_Z);
      else if (g.p.y < GATE_Z - 0.4 && to.y > GATE_Z) to = dvec2(gondgeo::LANE_X, GATE_Z + 0.2);
      stride(g.p, g.h, g.v, to, 1.3, face, true, dt);
    }
    i++;
  }
}

void LiftCrowd::chairs(double dt, int li, LiftLine& l, Line& Q, const dvec3& cam, double busy, bool atBottom) {
  auto riders = [&](int c) { return hash1(c + 31, li) < 0.25 + 1.1 * busy ? ridersOf(li, c) : 0; };
  const double target = Lifts::boardTarget(l, true, false), L2 = 2 * l.L, off = l.L - l.loopAt(3.2);
  const Frame top = frameOf(l, true);
  // a car is coming: the next ones go onto the mat
  for (int c = 0; atBottom && c < int(l.s.size()); c++) {
    const double to = pm(target - l.s[size_t(c)], L2);
    if (to > 60) continue;
    const double eta = l.travelTime(l.s[size_t(c)], to);
    if (eta > 4.2 || eta < 3.4) continue;
    bool taken = false;
    for (const Agent& g : Q.agents) taken |= g.state == Agent::Load && g.car == c;
    if (taken) continue;
    const bool mine = (li == playerLine_ && c == playerCar_) || (mine_.line == li && mine_.car == c);
    const int n = mine ? std::min(l.seatCount() - 1, alongOf(li, c)) : riders(c), lane = c & 1, my = l.preferredSeat();
    for (int k = 0; k < n; k++) {
      Agent* best = nullptr;
      for (int pass = 0; pass < 2 && !best; pass++) for (Agent& g : Q.agents) if (g.state == Agent::Queue && g.lane == (pass ? 1 - lane : lane) && g.slot < 2 && (!best || g.slot < best->slot)) best = &g;
      if (!best) break;
      // (beside you: the seats next to yours first)
      int seat = SEATS[n][k];
      if (mine) { seat = -1; for (int r = 1, q = 0; r < l.seatCount() && seat < 0; r++) for (int s : {my - r, my + r}) if (s >= 0 && s < l.seatCount() && q++ == k) { seat = s; break; } if (seat < 0) break; }
      best->state = Agent::Load; best->car = c; best->seat = seat; best->t = eta - 0.35;
    }
  }
  for (int c = 0; c < int(l.s.size()); c++) {
    const double q = l.s[size_t(c)], p = c < int(Q.last.size()) ? Q.last[size_t(c)] : q;
    auto crossed = [&](double at) { const double x = pm(q - at, L2), y = pm(at - p, L2); return x < 12 && y < 12 && q != p; };
    if (crossed(target)) {
      std::vector<std::pair<int, int>> r;
      for (size_t i = 0; i < Q.agents.size();) if (Q.agents[i].state == Agent::Load && Q.agents[i].car == c) { r.push_back({Q.agents[i].look, Q.agents[i].seat}); Q.agents.erase(Q.agents.begin() + long(i)); } else i++;
      if (!r.empty()) Q.riders[c] = r;
      else if (!atBottom && !(li == playerLine_ && c == playerCar_)) for (int k = 0, n = riders(c); k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), SEATS[n][k]});
    }
    if (crossed(off) || (q > off && q < l.L + 30)) {
      auto r = Q.riders.find(c);
      if (r != Q.riders.end()) {
        if (glm::length(cam - l.top) < NEAR) for (auto& [look, seat] : r->second) {
          const Seat st = l.seatInto(size_t(c), seat);
          Agent g; g.state = Agent::Off; g.look = look; g.seat = seat; g.p = top.in(st.pos.x, st.pos.z); g.h = PI; g.v = 1.8;
          Q.agents.push_back(g);
        }
        Q.riders.erase(r);
      }
    }
  }
  moveUp(li, Q, false);
  // newcomers ski in to the end of the queue
  Q.spawn -= dt;
  if (Q.spawn <= 0 && atBottom) {
    Q.spawn = 2.2 + rnd() * 5 + 9 * (1 - busy);
    const int lane = rnd() < 0.5, next = lastSlot(li, lane) + 1;
    if (next < waitersOf(busy, lane)) {
      Agent g; g.look = nextLook(); g.lane = lane; g.slot = next; g.p = dvec2(-14 + rnd() * 12, 46 + rnd() * 10); g.h = PI; g.v = 5;
      Q.agents.push_back(g);
    }
  }
  for (size_t i = 0; i < Q.agents.size();) {
    Agent& g = Q.agents[i];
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
      else want = 1.5;
    } else if (g.state == Agent::Load) {
      const double lat = (g.seat - 1.5) * 0.62;
      const dvec2 load(-l.cfg.side - lat, liftgeo::LOAD_Z + 0.3);
      g.t -= dt;
      to = g.p.y > liftgeo::GATE_Z - 0.6 ? dvec2(LANE_X[g.lane], liftgeo::GATE_Z - 1.0) : load;
      const double left = glm::length(to - g.p) + (to == load ? 0 : glm::length(load - to));
      want = std::clamp(left / std::max(0.35, g.t), 0.6, 3.6);
      if (to == load && glm::length(load - g.p) < 1.4) { face = 0; turn = false; }
    } else {
      const double x = 3.4 + (g.seat - 1.5) * 1.15;
      to = g.p.y > -12 ? dvec2(x, -13) : dvec2(x * 2.2 + 3, -60);
      want = g.p.y > -12 ? 4.4 : 7.5;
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
    for (const Agent& g : Q.agents) {
      const Frame& f = F[g.state == Agent::Off];
      const dvec2 w = f.out(g.p);
      if (std::hypot(w.x - cam.x, w.y - cam.z) > 160) continue;
      Person p;
      p.kind = kind(g.look); p.pos = dvec3(w.x, world.groundHeight(w.x, w.y), w.y); p.yaw = f.yaw + g.h;
      p.speed = g.v;
      if (g.step.on) { p.step = g.step.pose; if (g.car >= 0) p.pos.y = g.step.root.y; }
      if (l.gondola && !g.onSkis) {   // (on foot, the skis on the back; into the tube on the door as they step in, out of it at the top)
        p.pack = true; p.anim = g.v < 0.2 ? PAnim::Idle : PAnim::Walk;
        const double k = g.state == Agent::Load ? glm::smoothstep(0.08, 0.78, g.step.t) : g.state == Agent::Off && g.leg == 0 && g.car >= 0 ? 1 - glm::smoothstep(1.55, 2.30, g.step.t) : 0;
        if (k > 0 && g.car >= 0 && g.car < int(l.pos.size())) { p.rack = float(k); l.rackOf(size_t(g.car), g.seat, p.rackAt, p.rackUp, p.rackOut); }
      }
      else { p.skis = p.poles = true; p.anim = g.state == Agent::Queue && g.v < 0.25 ? PAnim::Idle : PAnim::Ski; }   // (waiting: upright, looking about, stamping the cold out)
      people.add(p);
    }
    for (const auto& [c, r] : Q.riders) {
      if (c >= int(l.pos.size()) || glm::length(l.pos[size_t(c)] - cam) > 130) continue;
      const bool mine = li == playerLine_ && c == playerCar_;
      for (auto& [look, seat] : r) {
        if (mine && seat == playerSeat_) continue;
        const Seat st = l.seatInto(size_t(c), seat);
        Person p;
        p.kind = kind(look); p.pos = st.pos - dvec3(0, 0.45, 0); p.yaw = std::atan2(st.fwd.x, st.fwd.z);
        p.skis = !l.gondola; p.anim = PAnim::Sit; p.speed = 0;
        if (l.gondola) { p.pack = true; p.rack = 1; l.rackOf(size_t(c), seat, p.rackAt, p.rackUp, p.rackOut); }   // (a cabin's skis are in the tubes on its door)
        people.add(p);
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
