#include "game/lift_crowd.h"
#include "game/people.h"
#include "world/chair_station.h"
#include "world/lifts.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
constexpr double NEAR = 260, SLOT = 1.75;
constexpr int SLOTS = 5;
const double LANE_X[2] = {-7.7, -4.42};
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
dvec2 slotAt(int lane, int slot) { return {LANE_X[lane], liftgeo::GATE_Z + 0.9 + SLOT * slot}; }
struct Frame { dvec3 o; double yaw, c, s; dvec2 out(const dvec2& p) const { return {o.x + p.x * c + p.y * s, o.z - p.x * s + p.y * c}; } dvec2 in(double X, double Z) const { const double x = X - o.x, z = Z - o.z; return {x * c - z * s, x * s + z * c}; } };
Frame frameOf(const LiftLine& l, bool top) { const double y = l.yaw + (top ? PI : 0); return {top ? l.top : l.bottom, y, std::cos(y), std::sin(y)}; }
}

void LiftCrowd::update(double dt, Lifts& lifts, World& world, const dvec3& cam, double quiet, int playerLine, int playerCar) {
  (void)world;
  playerLine_ = playerLine; playerCar_ = playerCar;
  auto& L = lifts.lines();
  dt = std::min(dt, 0.1);
  clock_ += dt;
  for (int li = 0; li < int(L.size()); li++) {
    LiftLine& l = L[size_t(li)];
    if (l.gondola) continue;
    // (the line within reach: its nearest point)
    const dvec2 a(l.B.x, l.B.z), d = l.dir;
    const double u = std::clamp(glm::dot(dvec2(cam.x, cam.z) - a, d), 0.0, l.L);
    const bool near = glm::length(dvec2(cam.x, cam.z) - (a + d * u)) < NEAR;
    auto it = lines_.find(li);
    if (!near) { if (it != lines_.end()) lines_.erase(it); continue; }
    const bool fresh = it == lines_.end();
    Line& Q = lines_[li];
    const double busy = busyAt(li, quiet);
    auto riders = [&](int c) { return hash1(c + 31, li) < 0.25 + 1.1 * busy ? ridersOf(li, c) : 0; };
    if (fresh) {
      for (int lane = 0; lane < 2; lane++) for (int k = 0; k < waitersOf(busy, lane); k++) {
        Agent g; g.look = int(rnd() * 6); g.lane = lane; g.slot = k; g.p = slotAt(lane, k); g.h = PI + (rnd() - 0.5) * 0.5;
        Q.agents.push_back(g);
      }
      for (int c = 0; c < int(l.s.size()); c++) {
        const int n = riders(c);
        if (l.s[size_t(c)] < l.L) for (int k = 0; k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), SEATS[n][k]});
      }
      Q.last = l.s;
    }
    const double target = Lifts::boardTarget(l, true, false), L2 = 2 * l.L, off = l.L - l.loopAt(3.2);
    const Frame top = frameOf(l, true);
    const bool atBottom = glm::length(cam - l.bottom) < NEAR;
    // a car is coming: the next ones go onto the mat
    for (int c = 0; atBottom && c < int(l.s.size()); c++) {
      const double to = pm(target - l.s[size_t(c)], L2);
      if (to > 60 || (li == playerLine && c == playerCar)) continue;
      const double eta = l.travelTime(l.s[size_t(c)], to);
      if (eta > 4.2 || eta < 3.4) continue;
      bool taken = false;
      for (const Agent& g : Q.agents) taken |= g.state == Agent::Load && g.car == c;
      const int n = riders(c);
      if (taken) continue;
      const int lane = c & 1;
      for (int k = 0; k < n; k++) {
        Agent* best = nullptr;
        for (int pass = 0; pass < 2 && !best; pass++) for (Agent& g : Q.agents) if (g.state == Agent::Queue && g.lane == (pass ? 1 - lane : lane) && g.slot < 2 && (!best || g.slot < best->slot)) best = &g;
        if (!best) break;
        best->state = Agent::Load; best->car = c; best->seat = SEATS[n][k]; best->t = eta - 0.35;
      }
    }
    for (int c = 0; c < int(l.s.size()); c++) {
      const double q = l.s[size_t(c)], p = c < int(Q.last.size()) ? Q.last[size_t(c)] : q;
      auto crossed = [&](double at) { const double x = pm(q - at, L2), y = pm(at - p, L2); return x < 12 && y < 12 && q != p; };
      if (crossed(target)) {
        std::vector<std::pair<int, int>> r;
        for (size_t i = 0; i < Q.agents.size();) if (Q.agents[i].state == Agent::Load && Q.agents[i].car == c) { r.push_back({Q.agents[i].look, Q.agents[i].seat}); Q.agents.erase(Q.agents.begin() + long(i)); } else i++;
        if (!r.empty()) Q.riders[c] = r;
        else if (!atBottom && !(li == playerLine && c == playerCar)) for (int k = 0, n = riders(c); k < n; k++) Q.riders[c].push_back({int(hash1(c * 7 + k, li) * 6), SEATS[n][k]});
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
    Q.last = l.s;
    // up a place when the one in front is free
    for (Agent& g : Q.agents) if (g.state == Agent::Queue && g.slot > 0) {
      bool free = true;
      for (const Agent& o : Q.agents) free &= !(o.state == Agent::Queue && o.lane == g.lane && o.slot == g.slot - 1);
      if (free && glm::length(slotAt(g.lane, g.slot) - g.p) < 0.4) g.slot--;
    }
    // newcomers ski in to the end of the queue
    Q.spawn -= dt;
    if (Q.spawn <= 0 && atBottom) {
      Q.spawn = 2.2 + rnd() * 5 + 9 * (1 - busy);
      const int lane = rnd() < 0.5;
      int worst = -1;
      for (const Agent& g : Q.agents) if (g.state == Agent::Queue && g.lane == lane) worst = std::max(worst, g.slot);
      if (worst + 1 < waitersOf(busy, lane)) {
        Agent g; g.look = int(rnd() * 6); g.lane = lane; g.slot = worst + 1; g.p = dvec2(-14 + rnd() * 12, 46 + rnd() * 10); g.h = PI; g.v = 5;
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
        if (g.p.y > 19) { to = dvec2(LANE_X[g.lane], 17.5); want = 4.5; }
        else want = 1.5;
      } else if (g.state == Agent::Load) {
        const double lat = (g.seat - 1.5) * 0.62;
        const dvec2 load(-l.cfg.side - lat, liftgeo::LOAD_Z + 0.3);
        g.t -= dt;
        to = g.p.y > liftgeo::GATE_Z - 0.6 ? dvec2(LANE_X[g.lane] + 0.25, liftgeo::GATE_Z - 0.9) : load;
        const double left = glm::length(to - g.p) + (to == load ? 0 : glm::length(load - to));
        want = std::clamp(left / std::max(0.35, g.t), 0.6, 3.6);
        if (to == load && glm::length(load - g.p) < 1.4) face = 0; else turn = false;
      } else {
        const double x = 3.4 + (g.seat - 1.5) * 1.15;
        to = g.p.y > -12 ? dvec2(x, -13) : dvec2(x * 2.2 + 3, -60);
        want = g.p.y > -12 ? 4.4 : 7.5;
        g.t += dt;
        if (g.p.y < -52 || g.t > 30) { Q.agents.erase(Q.agents.begin() + long(i)); continue; }
      }
      const dvec2 dl = to - g.p;
      const double dist = glm::length(dl);
      g.v += std::clamp(want * std::min(1.0, dist / 0.5) - g.v, -5 * dt, 3 * dt);
      if (dist > 0.03) g.p += dl / dist * std::min(dist, g.v * dt); else g.v = 0;
      const double hd = dist > 0.35 && !(turn && face == 0) ? std::atan2(dl.x, dl.y) : face;
      g.h += std::clamp(wrapPi(hd - g.h), -(g.v < 0.25 ? 0.9 : 3.2) * dt, (g.v < 0.25 ? 0.9 : 3.2) * dt);
      i++;
    }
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
      p.skis = p.poles = true; p.speed = g.v;
      p.anim = g.state == Agent::Queue && g.v < 0.25 ? PAnim::Idle : PAnim::Ski;   // (waiting: upright, looking about, stamping the cold out)
      people.add(p);
    }
    for (const auto& [c, r] : Q.riders) {
      if (c >= int(l.pos.size()) || glm::length(l.pos[size_t(c)] - cam) > 130) continue;
      const bool mine = li == playerLine_ && c == playerCar_;
      for (auto& [look, seat] : r) {
        if (mine && (seat == 1 || seat == 2)) continue;
        const Seat st = l.seatInto(size_t(c), seat);
        Person p;
        p.kind = kind(look); p.pos = st.pos - dvec3(0, 0.45, 0); p.yaw = std::atan2(st.fwd.x, st.fwd.z);
        p.skis = true; p.anim = PAnim::Sit; p.speed = 0;
        people.add(p);
      }
    }
    // the operator, by the mat, watching the chairs
    if (glm::length(l.bottom - cam) < 120 && !people.fanKinds.empty()) {
      const dvec2 w = F[0].out(dvec2(-l.cfg.side - 2.6, 0.4));
      Person p;
      p.kind = people.fanKinds[0]; p.pos = dvec3(w.x, world.groundHeight(w.x, w.y), w.y); p.yaw = F[0].yaw + PI / 2; p.anim = PAnim::Idle; p.speed = 0;
      people.add(p);
    }
  }
}

} // namespace sl
