#include "player/idle_life.h"
#include "player/skier_rig.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace three;

namespace {
double ss(double e0, double e1, double x) { const double t = std::min(1.0, std::max(0.0, (x - e0) / (e1 - e0))); return t * t * (3 - 2 * t); }
/// a spring without overshoot towards `to`, w: how quick
void ease(double& x, double& v, double to, double w, double dt) {
  const double e = std::exp(-w * dt), d = x - to, k = v + w * d;
  x = to + (d + k * dt) * e;
  v = (v - w * k * dt) * e;
}
} // namespace

void IdleLife::begin(uint32_t sd, Who who) {
  *this = IdleLife();
  on = true;
  seed = sd * 2654435761u + 12345u;
  for (int i = 0; i < 3; i++) rnd();
  static const uint8_t GROWN[8] = {Pockets, Hang, Pockets, Folded, OnePocket, Hold, Hips, Back}, OLD[6] = {Back, Hold, Pockets, Hang, Folded, Back},
                       CHILD[4] = {Hang, Pockets, Hang, OnePocket}, SKIS[6] = {Hang, Hips, Hang, Folded, Hang, Hips};
  const uint8_t* L = who == Old ? OLD : who == Child ? CHILD : who == OnSkis ? SKIS : GROWN;
  const int n = who == Old ? 6 : who == Child ? 4 : who == OnSkis ? 6 : 8;
  for (int i = 0; i < 3; i++) habit[i] = L[std::min(n - 1, int(rnd() * n))];
  if (habit[1] == habit[0]) habit[1] = habit[0] == Hang ? uint8_t(Pockets) : uint8_t(Hang);
  from = to = habit[rnd() < 0.7 ? 0 : 1];
  hold = 4 + rnd() * 16;
  side = sideTo = rnd() < 0.5 ? -0.8 : 0.8; sideIn = 2 + rnd() * 9;
  yaw = yawTo = (rnd() - 0.5) * 0.7; lookIn = rnd() * 4;
  breath = rnd() * 6.28; t = rnd() * 50;
  actIn = 3 + rnd() * 20;
}

void IdleLife::step(double dt, bool free, double still) {
  dt = std::min(dt, 0.5);
  t += dt;
  breath += dt * (1.35 + 0.2 * std::sin(t * 0.07));
  // ---- the posture: one of his own, for a good while
  if (mix < 1) mix = std::min(1.0, mix + dt / mixT);
  else if (still > 0.9) hold -= dt;
  if (hold <= 0 && mix >= 1 && act == None) {
    uint8_t k = habit[std::min(2, int(rnd() * 3))];
    if (k == to) k = to == habit[0] ? habit[1] : habit[0];
    from = to; to = k; mix = 0; mixT = 1.0 + rnd() * 0.6; hold = 8 + rnd() * 18;
  }
  // ---- the weight on the other leg, or nearly on both
  sideIn -= dt;
  if (sideIn <= 0) { sideTo = rnd() < 0.18 ? (rnd() - 0.5) * 0.4 : (sideTo > 0 ? -1 : 1) * (0.6 + 0.4 * rnd()); sideIn = 5 + rnd() * 10; }
  ease(side, sideV, sideTo, 2.6, dt);
  // ---- the eyes: on something for a while, then quickly to something else; mostly near ahead
  lookIn -= dt;
  if (lookIn <= 0) {
    const double r = rnd();
    yawTo = r < 0.45 ? (rnd() - 0.5) * 0.35 : r < 0.85 ? (rnd() - 0.5) * 1.1 : (rnd() < 0.5 ? -1 : 1) * (0.6 + rnd() * 0.35);
    pitchTo = rnd() < 0.2 ? 0.22 + rnd() * 0.15 : (rnd() - 0.6) * 0.14;
    lookIn = 1.2 + rnd() * (r < 0.45 ? 6 : 3.2);
  }
  ease(yaw, yawV, yawTo, 7.5, dt);
  ease(pitch, pitchV, pitchTo, 6.5, dt);
  turn += (yaw * 0.28 - turn) * (1 - std::exp(-dt * 1.6));
  // ---- now and then the hands do something
  if (act == None) {
    if (free && still > 0.95 && mix >= 1) actIn -= dt;
    if (actIn <= 0) {
      static const double DUR[ACTS] = {3.4, 3.8, 2.3, 2.7, 11, 3.2};
      int k = std::min(int(ACTS) - 1, int(rnd() * double(int(ACTS))));
      if (k == last) k = (k + 1) % ACTS;
      if (k == Phone) k = Round;   // (nobody looks into an empty hand: who has a phone is the townsfolk's own business)
      act = last = int8_t(k); actT = 0; actDur = DUR[k] * (0.85 + 0.35 * rnd()); actIn = 9 + rnd() * 18;
    }
  } else {
    actT += dt;
    if ((!free || still < 0.9) && actDur - actT > 0.45) actDur = actT + 0.45;
    if (actT >= actDur) act = None;
  }
  actW = act == None ? 0 : ss(0, 0.55, actT) * (1 - ss(actDur - 0.55, actDur, actT));
}

// ---- the same on the skiers' rig (stations, lifts, races): over its standing pose
void SkierRig::lifeLayer(const V3& fwd, const V3& right, double stand, bool handsFree) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const IdleLife& L = life_;
  const V3 chest = wpos(b[RigModel::spine2]), hips = wpos(b[RigModel::hips]);
  const Q q0[6] = {wquat(b[RigModel::lArm]), wquat(b[RigModel::lFore]), wquat(b[RigModel::lHand]), wquat(b[RigModel::rArm]), wquat(b[RigModel::rFore]), wquat(b[RigModel::rHand])};
  const double D = R.backDepth, W = R.hipHalfW, t = L.actT;
  const double T = R.armLen / 0.56;   // (a child's arms are shorter: all measures with them)
  struct Goal { V3 at, elbow, dir, palm; bool on = false; };
  auto stance = [&](int k, int i) {
    const double s = i == 0 ? -1 : 1;
    Goal g; g.on = true;
    if (k == IdleLife::OnePocket) { if (i == 1) k = IdleLife::Pockets; else { g.on = false; return g; } }
    switch (k) {
      case IdleLife::Pockets:   // the hands in the jacket's side pockets, the elbows a little out behind
        g = {hips + right * (s * (W * 0.72 + 0.02)) + UP * (0.09 * T) + fwd * (D * 0.22), right * s + fwd * -0.9, right * (-s * 0.35) + UP * -0.85 + fwd * 0.12, right * -s + fwd * -0.35, true}; break;
      case IdleLife::Folded:    // the arms folded: one hand over the other arm, one tucked under
        if (i == 1) g = {chest + right * (-0.045 * T) + fwd * (D + 0.07) + UP * (-0.10 * T), right + UP * -1.1 + fwd * 0.35, right * -1.0 + UP * 0.16 + fwd * -0.42, fwd * -1.0, true};
        else g = {chest + right * (0.045 * T) + fwd * (D + 0.03) + UP * (-0.155 * T), right * -1.0 + UP * -1.1 + fwd * 0.3, right + UP * 0.05 + fwd * -0.62, fwd * -1.0, true};
        break;
      case IdleLife::Hips:
        g = {hips + right * (s * (W * 0.75 + 0.1)) + UP * (0.12 * T) + fwd * 0.05, right * s + fwd * -0.55, right * (-s * 0.5) + fwd * 0.75 + UP * -0.35, UP * -0.5 + right * -s, true}; break;
      case IdleLife::Back:      // the hands held together behind the back
        g = {hips + right * (s * 0.035) + UP * (0.03 * T) + fwd * (-D - 0.045 - (i ? 0.03 : 0)), right * s + fwd * -0.5, right * (-s * 0.75) + UP * -0.65, fwd * -1.0, true}; break;
      case IdleLife::Hold:      // loosely together in front of the belly
        g = {hips + right * (s * 0.04) + UP * (0.075 * T) + fwd * (D + 0.05 + (i ? 0.025 : 0)), right * s + UP * -0.4 + fwd * -0.6, right * (-s * 0.75) + UP * -0.5 + fwd * 0.3, fwd * -1.0 + UP * 0.2, true}; break;
      default: g.on = false;
    }
    return g;
  };
  auto reach = [&](int i, const Goal& g, double w) {
    if (!g.on || w < 0.002) return;
    const int a = b[i == 0 ? RigModel::lArm : RigModel::rArm], f = b[i == 0 ? RigModel::lFore : RigModel::rFore], h = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    const Q p0 = wquat(a), p1 = wquat(f), p2 = wquat(h);
    solveTwoBone(a, f, h, g.at, normalize(g.elbow));
    aimHand(i, g.dir, g.palm);
    const Q n0 = wquat(a), n1 = wquat(f), n2 = wquat(h);
    setWorldQuat(a, three::slerp(p0, n0, w)); setWorldQuat(f, three::slerp(p1, n1, w)); setWorldQuat(h, three::slerp(p2, n2, w));
  };
  if (handsFree) {
    const double m = L.blend(), rest = (1 - L.actW) * stand;
    for (int i = 0; i < 2; i++) {
      // (out of the one posture, into the other: by way of the arms hanging)
      const Goal A = stance(L.from, i), B = stance(L.to, i);
      const bool same = L.from == L.to || (A.on == B.on && glm::length(A.at - B.at) < 1e-4);
      if (same) reach(i, B, rest);
      else { reach(i, A, rest * (1 - ss(0, 0.62, m))); reach(i, B, rest * ss(0.38, 1, m)); }
    }
  }
  if (L.act != IdleLife::None && L.actW > 0.001) {
    const double w = L.actW * stand;
    const V3 hd = wpos(b[RigModel::head]);
    (void)q0;
    switch (L.act) {
      case IdleLife::Rub: case IdleLife::Blow: {
        const bool blow = L.act == IdleLife::Blow;
        for (int i = 0; i < 2; i++) {
          const double s = i == 0 ? -1 : 1, rub = blow ? 0 : std::sin(t * 12 + i * PI) * 0.02;
          Goal g{blow ? hd + fwd * (0.19 * T) + UP * (-0.14 * T) + right * (s * 0.04) : chest + fwd * (D + 0.11 + rub) + UP * (-0.11 * T) + right * (s * 0.036),
                 right * s + UP * -1.0 + fwd * 0.1, blow ? UP * 0.9 + right * (-s * 0.22) + fwd * -0.3 : fwd * 0.55 + UP * 0.75 + right * (-s * 0.25), right * -s, true};
          if (handsFree) reach(i, g, w);
        }
        rotateWorld(b[RigModel::neck], right, (blow ? -0.10 : -0.14) * w);
        rotateWorld(b[RigModel::spine1], right, -0.04 * w);
      } break;
      case IdleLife::Hat: {
        const double push = std::sin(ss(0.5, L.actDur - 0.6, t) * PI * 2) * 0.012;
        Goal g{hd + fwd * (0.08 * T) + right * (0.15 * T) + UP * (0.04 * T + push), right + UP * -0.6 + fwd * 0.3, right * -0.3 + UP * 0.85 + fwd * -0.05, right * -1.0 + fwd * -0.2, true};
        if (handsFree) reach(1, g, w);
        rotateWorld(b[RigModel::neck], right, -0.08 * w);
      } break;
      case IdleLife::Watch: {
        Goal g{chest + fwd * (D + 0.13) + UP * (-0.10 * T) + right * (-0.01), right * -1.0 + UP * -0.9, right + fwd * 0.15 + UP * 0.05, UP * -1.0 + fwd * -0.2, true};
        if (handsFree) reach(0, g, w);
        rotateWorld(b[RigModel::neck], right, -0.34 * w); rotateWorld(b[RigModel::head], UP, 0.16 * w);
      } break;
      case IdleLife::Phone: {
        Goal g{chest + fwd * (D + 0.14) + UP * (-0.14 * T) + right * (0.05), right + UP * -1.0, fwd * 0.6 + UP * 0.65 + right * -0.25, UP * 0.5 + fwd * -0.8 + right * -0.3, true};
        if (handsFree) reach(1, g, w);
        rotateWorld(b[RigModel::neck], right, -0.36 * w);
      } break;
      case IdleLife::Round: {
        const double a = std::sin(ss(0, L.actDur, t) * PI * 2);
        rotateWorld(b[RigModel::spine1], UP, 0.24 * a * w); rotateWorld(b[RigModel::head], UP, 0.5 * a * w);
      } break;
      default: break;
    }
  }
  // the chest after the eyes, a breath
  rotateWorld(b[RigModel::spine1], UP, L.turn * stand);
  const double bw = L.act == IdleLife::Phone || L.act == IdleLife::Watch ? 1 - 0.8 * L.actW : 1;
  rotateWorld(b[RigModel::neck], right, -L.pitch * 0.5 * stand * bw);
  rotateWorld(b[RigModel::neck], UP, L.yaw * 0.34 * stand * bw);
  rotateWorld(b[RigModel::head], UP, L.yaw * 0.5 * stand * bw);
  rotateWorld(b[RigModel::head], right, -L.pitch * 0.5 * stand * bw);
}

} // namespace sl
