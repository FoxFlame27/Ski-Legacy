// What a body does between the animator's clips (native, Dec 2026): standing about (the weight over the feet, small
// gestures), the walk on straight legs, passengers on a chairlift and a bench. Only on characters with the animator's
// clips bound (RigModel::ski): --verify-poses compares the web game's own poses and never sees any of this.
// The run is here too (runLive). His carve, jump and 360: ski_clips_rig.cpp.
#include "player/skier_rig.h"
#include "world/chair_station.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace three;

namespace {
double ss(double e0, double e1, double x) { double t = std::min(1.0, std::max(0.0, (x - e0) / (e1 - e0))); return t * t * (3 - 2 * t); }
} // namespace

bool SkierRig::live() const { return bool(M_->ski); }

// The clock of the small gestures: one now and then while standing, never twice the same in a row, gone the moment the
// feet move. `wave`: somebody hailing a taxi or cheering keeps waving.
void SkierRig::gestureClock(double dt, double stand, bool wave) {
  GestureS& G = ges_;
  if (wave && G.type != Wave) { G.type = Wave; G.t = 0; G.dur = 1e9; }
  if (!wave && G.type == Wave && G.dur > 1e8) G.dur = G.t + 0.4;
  if (stand < 0.6 && G.type >= 0 && G.dur - G.t > 0.3) G.dur = G.t + 0.3;
  if (G.type < 0) {
    if (stand > 0.95) G.next -= dt;
    if (G.next <= 0) {
      int k = std::min(4, int(rnd() * 5));
      if (k == G.last) k = (k + 1) % 5;
      static const double DUR[5] = {3.2, 1.9, 5.5, 2.6, 3.4};
      G.type = G.last = k; G.t = 0; G.dur = DUR[k] * (0.85 + 0.3 * rnd()); G.next = 3.5 + rnd() * 6;
    }
  } else {
    G.t += dt;
    if (G.t >= G.dur) G.type = -1;
  }
  G.w = G.type < 0 ? 0 : ss(0, 0.4, G.t) * (1 - ss(G.dur - 0.4, G.dur, G.t));
}

// The gesture on the arms and the head, over the standing pose
void SkierRig::gestureLayer(const V3& fwd, const V3& right) {
  const GestureS& G = ges_;
  if (G.type < 0 || G.w < 0.001) return;
  const RigModel& R = *M_;
  const int* b = R.b;
  const double w = G.w, t = G.t;
  const V3 chest = wpos(b[RigModel::spine2]), hips = wpos(b[RigModel::hips]);
  auto arm = [&](int i, const V3& tgt, const V3& elbow, const V3& dir, const V3& palm) {
    const int a = b[i == 0 ? RigModel::lArm : RigModel::rArm], f = b[i == 0 ? RigModel::lFore : RigModel::rFore], h = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    const Q q0 = wquat(a), q1 = wquat(f), q2 = wquat(h);
    solveTwoBone(a, f, h, tgt, normalize(elbow));
    aimHand(i, dir, palm);
    const Q p0 = wquat(a), p1 = wquat(f), p2 = wquat(h);
    setWorldQuat(a, three::slerp(q0, p0, w));
    setWorldQuat(f, three::slerp(q1, p1, w));
    setWorldQuat(h, three::slerp(q2, p2, w));
  };
  switch (G.type) {
    case WarmHands:
      for (int i = 0; i < 2; i++) {
        const double s = i == 0 ? -1 : 1, rub = std::sin(t * 13 + i * PI) * 0.022;
        arm(i, chest + fwd * (R.backDepth + 0.13 + rub) + UP * (-0.1) + right * (s * 0.05), right * s + UP * (-0.9) + fwd * (-0.2), fwd * 0.55 + UP * 0.7 + right * (-s * 0.35), right * (-s));
      }
      rotateWorld(b[RigModel::neck], right, -0.16 * w);
      rotateWorld(b[RigModel::spine1], right, -0.05 * w);
      break;
    case Goggles: {
      const V3 hd = wpos(b[RigModel::head]);
      const double push = std::sin(ss(0.45, G.dur - 0.5, t) * PI * 3) * 0.012;
      arm(1, hd + fwd * 0.17 + right * 0.16 + UP * (0.02 + push), right + UP * (-0.7) + fwd * 0.25, right * (-0.75) + UP * 0.5 + fwd * (-0.1), fwd * (-1.0) + right * (-0.3));
      rotateWorld(b[RigModel::neck], right, -0.1 * w);
    } break;
    case HandsOnHips:
      for (int i = 0; i < 2; i++) {
        const double s = i == 0 ? -1 : 1;
        arm(i, hips + right * (s * (R.hipHalfW * 0.75 + 0.1)) + UP * 0.12 + fwd * 0.07, right * s + fwd * (-0.55), right * (-s * 0.5) + fwd * 0.75 + UP * (-0.35), UP * (-0.5) + right * (-s));
      }
      rotateWorld(b[RigModel::spine1], right, 0.05 * w);
      rotateWorld(b[RigModel::head], UP, 0.45 * std::sin((t / G.dur) * PI * 2) * w);
      break;
    case LookRound:
      rotateWorld(b[RigModel::spine1], UP, 0.22 * std::sin((t / G.dur) * PI * 2) * w);
      rotateWorld(b[RigModel::head], UP, 0.6 * std::sin((t / G.dur) * PI * 2) * w);
      break;
    case Stamp:   // (the feet are poseFootClassic's; the shoulders come up against the cold)
      for (int i = 0; i < 2; i++) {
        const double s = i == 0 ? -1 : 1;
        rotateWorld(b[i == 0 ? RigModel::lSh : RigModel::rSh], fwd, s * -0.1 * w);
        const V3 sh = wpos(b[i == 0 ? RigModel::lArm : RigModel::rArm]);
        arm(i, sh + UP * (-R.armLen * 0.8) + fwd * (0.12 + 0.05 * std::sin(t * 9 + i * PI)) + right * (s * 0.12), right * s * 0.4 + fwd * (-1.0), fwd * 0.5 + UP * (-0.8), right * (-s));
      }
      break;
    case Wave: {
      const V3 sh = wpos(b[RigModel::rArm]);
      const double wv = std::sin(t * 7.5);
      arm(1, sh + UP * (R.armLen * 0.72) + right * (0.17 + 0.09 * wv) + fwd * 0.1, right + UP * (-0.25), UP + right * (0.35 * wv), fwd);
      rotateWorld(b[RigModel::spine1], fwd, -0.05 * w);
      rotateWorld(b[RigModel::neck], right, 0.08 * w);
    } break;
    default: break;
  }
}

// The walk's legs: the clip walks with the knees bent all the way round (it was fitted from other legs), which reads as
// sneaking. The hips ride as high as the planted leg allows (a leg is all but straight as the body passes over it), the
// feet stay exactly where the clip has them. `w`: the walk's share against the run.
void SkierRig::straightLegs(double dt, double w, const V3& fwd) {
  if (w < 0.01) { legUp_ = 0; return; }
  const RigModel& R = *M_;
  const int* b = R.b;
  const int ups[2] = {b[RigModel::lUp], b[RigModel::rUp]}, legs[2] = {b[RigModel::lLeg], b[RigModel::rLeg]}, feet[2] = {b[RigModel::lFoot], b[RigModel::rFoot]};
  V3 ank[2], pole[2];
  Q fq[2];
  double rise = 0.09;
  for (int i = 0; i < 2; i++) {
    ank[i] = wpos(feet[i]); fq[i] = wquat(feet[i]);
    const V3 J = wpos(ups[i]), K = wpos(legs[i]);
    V3 p = K - (J + ank[i]) * 0.5;
    pole[i] = normalize(p + fwd * 0.05);
    const V3 d = J - ank[i];
    const double L = R.legLen * 0.982, dxz2 = d.x * d.x + d.z * d.z;
    const double room = std::sqrt(std::max(0.0, L * L - dxz2)) - d.y;
    // (a foot in the air asks for nothing: only as it comes near the snow does its leg hold the hips down)
    const double off = ss(0.05, 0.14, ank[i].y - rootPos.y - R.ankleH);
    rise = std::min(rise, room + off * 0.2);
  }
  rise = std::max(-0.01, rise);
  legUp_ += (rise - legUp_) * (1 - std::exp(-dt * 14));
  setWorldPos(b[RigModel::hips], wpos(b[RigModel::hips]) + UP * (std::min(legUp_, rise + 0.012) * w));
  for (int i = 0; i < 2; i++) { solveTwoBone(ups[i], legs[i], feet[i], ank[i], pole[i]); setWorldQuat(feet[i], fq[i]); }
}

// The run (over the clip's, which jogs with one fist stuck out in front and shuffling feet): a runner's stride by hand.
// The foot lands just ahead of the hips, stays where it is put while the body travels over it, rolls onto the toes and
// pushes off; the heel folds up behind, the knee drives through; the arms swing bent from the shoulder against the legs,
// shoulders against hips, a lean that grows with the speed, and a moment in the air between the steps.
void SkierRig::runLive(double dt, double w, const RigState& st) {
  const double v = std::max(0.0, st.speed), h = clamp(dt, 0.0, 0.1);
  const double f = 1.1 + 0.12 * v;   // strides a second (two steps)
  if (w < 0.002) return;
  runPh_ = std::fmod(runPh_ + h * f, 1.0);
  // (the jump on foot reads the stride off the run's action: the same foot pushes off)
  for (Action& a : actions_) if (a.clip == 2) a.time = runPh_ * M_->clips[2].clip.duration;
  const RigModel& R = *M_;
  const int* b = R.b;
  runR_.resize(r_.size()); runT_.resize(t_.size());
  for (int i : R.bones) { runR_[size_t(i)] = r_[size_t(i)]; runT_[size_t(i)] = t_[size_t(i)]; }
  setRoot(rootPos, st.heading);
  resetPose();
  const V3 fwd(std::sin(st.heading), 0, std::cos(st.heading)), right = normalize(glm::cross(fwd, UP));
  const double LL = R.legLen, u = LL / 0.736, fast = clamp((v - 1.6) / 4.4, 0.0, 1.0);
  const double toeL = 0.13 * u, front = 0.25 * u, travel = (0.6 + 0.1 * fast) * u;
  const double duty = clamp(travel * f / std::max(0.5, v), 0.22, 0.52), slide = v * duty / f;   // (how far the body goes over a planted foot)
  const double sw = std::cos(2 * PI * (runPh_ - (duty + 0.68 * (1 - duty))));   // (+1: the left knee and the right fist ahead)
  const double bob = -std::cos(4 * PI * (runPh_ - duty * 0.5));                 // (lowest over the planted foot, highest in the air)
  const double lean = 0.1 + 0.16 * fast;
  // ---- hips and trunk
  const V3 root = rootPos;
  V3 hip = root;
  hip.y = root.y + R.ankleH + LL * (0.925 - 0.02 * fast) + R.upLegDrop + bob * (0.022 + 0.016 * fast) * u;
  hip = hip + fwd * (0.02 * u);
  setWorldPos(b[RigModel::hips], hip);
  rotateWorld(b[RigModel::hips], UP, -sw * (0.07 + 0.07 * fast));
  rotateWorld(b[RigModel::hips], right, -lean * 0.55);
  rotateWorld(b[RigModel::hips], fwd, 0.035 * std::sin(2 * PI * (runPh_ - duty * 0.5) + PI * 0.5));
  fixPosture(right);
  rotateWorld(b[RigModel::spine1], right, -lean * 0.45 + 0.015 * bob);
  rotateWorld(b[RigModel::spine1], UP, sw * (0.16 + 0.12 * fast));
  rotateWorld(b[RigModel::spine2], UP, sw * 0.06);
  rotateWorld(b[RigModel::neck], UP, -sw * (0.11 + 0.05 * fast));
  rotateWorld(b[RigModel::neck], right, lean * 0.5);
  rotateWorld(b[RigModel::head], right, lean * 0.3);
  rotateWorld(b[RigModel::head], UP, st.lookYaw * 0.7);
  // ---- legs: {time through the swing, ahead of the hip, over the snow, toes down}
  const double up = 0.6 + 0.5 * fast;
  for (int i = 0; i < 2; i++) {
    const int ul = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    const double side = i == 0 ? -1 : 1, ph = std::fmod(runPh_ + (i == 0 ? 0 : 0.5), 1.0);
    const double offT = 0.7 + 0.15 * fast;
    double x, y, toes;
    if (ph < duty) {
      const double s = ph / duty;
      toes = -0.12 * (1 - ss(0, 0.2, s)) + offT * ss(0.5, 1.0, s);
      const double toe = front + toeL - slide * s;   // (the ball of the foot stays put; the heel rolls up off it)
      x = toe - toeL * std::cos(toes);
      y = toeL * std::max(0.0, std::sin(toes));
    } else {
      const double s = (ph - duty) / (1 - duty);
      const double x0 = front + toeL - slide - toeL * std::cos(offT), y0 = toeL * std::sin(offT), ve = -slide / duty * (1 - duty);
      const double K[6][4] = {{0, x0, y0, offT}, {0.2, x0 - 0.02 * u, 0.27 * u * up, 1.15}, {0.45, -0.08 * u, 0.36 * u * up, 0.8},
                              {0.7, 0.3 * u, 0.26 * u * up, 0.25}, {0.88, 0.37 * u, 0.1 * u * up, -0.08}, {1, front + toeL - toeL * std::cos(0.12), 0, -0.12}};
      int k = 0;
      while (k < 4 && s > K[k + 1][0]) k++;   // (k + 1 <= 5)
      auto val = [&](int c) {
        auto slope = [&](int j) {
          if (j == 0) return c == 1 ? ve * 0.6 : (K[1][c] - K[0][c]) / (K[1][0] - K[0][0]);
          if (j == 5) return c == 1 ? ve : c == 2 ? -0.35 * u : 0.0;
          const int a = std::max(0, j - 1), z = std::min(5, j + 1);
          return (K[z][c] - K[a][c]) / (K[z][0] - K[a][0]);
        };
        const double d = K[k + 1][0] - K[k][0], q = clamp((s - K[k][0]) / d, 0.0, 1.0), q2 = q * q, q3 = q2 * q;
        return (2 * q3 - 3 * q2 + 1) * K[k][c] + (q3 - 2 * q2 + q) * d * slope(k) + (3 * q2 - 2 * q3) * K[k + 1][c] + (q3 - q2) * d * slope(k + 1);
      };
      x = val(1); y = std::max(0.0, val(2)); toes = val(3);
    }
    V3 a = root + fwd * x + right * (side * (0.085 - 0.02 * fast) * u);
    const double g = st.airY > 0.004 ? root.y : clamp(ground(a.x, a.z, root.y + 0.4), root.y - 0.35, root.y + 0.35);
    a.y = g + R.ankleH + y;
    solveTwoBone(ul, leg, foot, a, normalize(fwd + right * (side * 0.08) + UP * 0.1));
    setWorldQuat(foot, mul(mul(axisAngle(UP, st.heading - side * 0.05), axisAngle(X_AXIS_, toes)), R.footRest[i]));
  }
  // ---- arms: bent at the elbow, swung from the shoulder: the fist from beside the hip to the chest
  relaxShoulders(1);
  for (int i = 0; i < 2; i++) {
    const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    const double side = i == 0 ? -1 : 1, q = side * sw, k = 0.5 + 0.5 * q;
    const double th = lerp(-0.62 - 0.35 * fast, 0.2 + 0.25 * fast, k), el = th + lerp(1.4, 1.85, k);
    const double l1 = glm::distance(wpos(arm), wpos(fore)), l2 = glm::distance(wpos(fore), wpos(hand));
    const V3 sh = wpos(arm);
    const V3 e = sh + normalize(fwd * std::sin(th) + UP * (-std::cos(th)) + right * (side * 0.26)) * l1;
    const V3 hd = e + normalize(fwd * std::sin(el) + UP * (-std::cos(el)) + right * (-side * (0.12 + 0.28 * k))) * l2;
    solveTwoBone(arm, fore, hand, hd, normalize(e - (sh + hd) * 0.5));
    relaxHand(i, normalize(right * (-side) + UP * (-0.25)), 0.12);
  }
  skiPosOk_ = false;
  const double ww = w * w * (3 - 2 * w);
  for (int i : R.bones) {
    r_[size_t(i)] = three::slerp(runR_[size_t(i)], r_[size_t(i)], ww);
    t_[size_t(i)] = vlerp(runT_[size_t(i)], t_[size_t(i)], ww);
  }
  std::fill(dirty_.begin(), dirty_.end(), uint8_t(1));
}

// On a chairlift (or in a gondola's seat): leant back into the seat, the legs hanging and swinging a little, both fists
// on the thighs round the poles; a look down at the piste or across to the neighbour now and then.
void SkierRig::poseSitLive(double dt, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  if (seatPh_ < 0) seatPh_ = rnd() * 50;
  gait_.t += dt;
  const double t = gait_.t + seatPh_;
  const V3 seat = st.seat;
  setWorldPos(b[RigModel::hips], seat + UP * 0.1 + fwd * (-0.02));
  rotateWorld(b[RigModel::hips], right, 0.1);
  fixPosture(right);
  const double br = std::sin(t * 1.5) * 0.008, down = ss(0.55, 0.9, std::sin(t * 0.17));
  const double k = st.bar * st.bar * (3 - 2 * st.bar);
  rotateWorld(b[RigModel::spine1], right, 0.05 + br - 0.16 * down * (1 - k) + 0.10 * k);   // (a little forward, to the bar)
  rotateWorld(b[RigModel::spine1], fwd, 0.035 * std::sin(t * 0.31));
  for (int i = 0; i < 2; i++) {
    const int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    const double side = i == 0 ? -1 : 1, sw = std::sin(t * 0.95 + i * 1.9) * 0.05 + std::sin(t * 0.41 + i) * 0.02;
    const V3 ankle = seat + fwd * (R.thighLen + 0.04 + sw) + UP * (-R.shinLen * 0.97 + 0.08 + 0.02 * std::fabs(sw)) + right * (side * 0.125);
    solveTwoBone(up, leg, foot, ankle, normalize(fwd + UP * 0.35 + right * (side * 0.12)));
    setWorldQuat(foot, mul(mul(axisAngle(UP, st.heading - side * 0.05), axisAngle(X_AXIS_, -0.13 - sw * 1.1)), R.footRest[i]));
  }
  relaxShoulders();
  for (int i = 0; i < 2; i++) {
    const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    const double side = i == 0 ? -1 : 1;
    const V3 J = wpos(b[i == 0 ? RigModel::lUp : RigModel::rUp]), K = wpos(b[i == 0 ? RigModel::lLeg : RigModel::rLeg]);
    // (the safety bar down: a hand on it either side, the arms reaching out; up: the hands on the thighs)
    const double held = hasPoles_ && !carry_ ? 1 : 0;   // (a pole in it: beside the thigh, so that it runs past the knee's outside)
    const V3 lap = vlerp(J, K, i == 0 ? 0.70 : 0.62) + UP * (0.115 - 0.035 * held) + right * (side * (0.03 + 0.10 * held)), fing = normalize(fwd * 0.90 - UP * 0.43), palm = normalize(fwd * -0.43 - UP * 0.90),
             bar = seat + fwd * liftgeo::BAR_AHEAD + UP * liftgeo::BAR_UP + right * st.barGrip[i] - fing * 0.07 - palm * 0.035;
    solveTwoBone(arm, fore, hand, vlerp(lap, bar, k), normalize(right * side + UP * (-0.8) + fwd * (-0.5)));
    aimHand(i, vlerp(fwd + UP * (-0.3) + right * (-side * 0.15), fing, k), vlerp(UP * (-0.35) + right * (-side), palm, k));
  }
  double way[8], yaw = 0, nod = 0;   // (they look about: at the slope, at whoever sits beside them, down at their skis)
  if (st.fp < 1) seatWay(t, true, way, yaw, nod);
  rotateWorld(b[RigModel::spine1], UP, yaw * 0.12);
  rotateWorld(b[RigModel::neck], right, -0.06 - 0.12 * down - nod * 0.4);
  rotateWorld(b[RigModel::neck], UP, yaw * 0.32);
  rotateWorld(b[RigModel::head], right, -nod * 0.5);
  rotateWorld(b[RigModel::head], UP, yaw * 0.52 + st.lookYaw * 0.7);
  if (st.fp < 1) raiseEyes(right, nod + 0.25 * down);
}

// How somebody sits just now (the user, Dec 29 2026: "how people sit in the gondola looks so weird, like so stale"):
// everyone in a way of their own, breathing, looking about, now and then shifting to another one.
//   v: back (< 0) / forward, lean aside, turned, knees apart, left foot forward, right foot forward, where along the
//   thighs the hands are, the hands together (1) or one on each; yaw, nod: where they look
void SkierRig::seatWay(double t, bool chair, double v[8], double& yaw, double& nod) const {
  static constexpr double WAYS[6][8] = {{-0.10, 0.03, 0.06, 0.10, 0.20, 0.06, 0.55, 0}, {0.30, 0, 0, 0.17, -0.14, -0.05, 0.86, 1}, {-0.05, -0.04, 0.10, 0.03, 0.05, 0.26, 0.34, 1},
                                        {0.12, 0.05, 0.24, 0.12, -0.18, 0.12, 0.62, 0}, {-0.13, 0, -0.05, 0.13, 0.30, 0.28, 0.30, 1}, {0.20, -0.03, -0.10, 0.14, 0.02, -0.16, 0.74, 0}};
  const double seed = seatPh_;
  auto R = [seed](double n) { const double x = std::sin(seed * 12.9898 + n * 78.233) * 43758.5453; return x - std::floor(x); };
  // (held for `len` seconds, then over to the next one within a second)
  auto step = [&](double len, double n, double& i, double& w) { const double u = t / len + R(n) * 9; i = std::floor(u); w = ss(0, 1, (u - i) * len / 1.1); };
  double i, w;
  for (int k = 0; k < 8; k++) v[k] = 0;
  if (!chair) {
    step(13 + 6 * R(1), 2, i, w);
    const int a = int(R(i - 1 + 200) * 6) % 6, b = int(R(i + 200) * 6) % 6;
    for (int k = 0; k < 8; k++) v[k] = lerp(WAYS[a][k], WAYS[b][k], w);
  }
  const double side = R(3) < 0.5 ? -1 : 1;
  auto look = [&](double n, double& y, double& d) {
    const double u = R(n + 500), q = R(n + 500.5);
    if (u < 0.30) { y = 0; d = 0.10 + 0.1 * q; } else if (u < 0.62) { y = side * (0.55 + 0.35 * q); d = -0.05; }
    else if (u < 0.85) { y = -side * (0.4 + 0.4 * q); d = 0.02; } else { y = 0.15 * (q - 0.5); d = 0.42; }
  };
  step(3.1 + 2.4 * R(4), 5, i, w);
  double y0, d0, y1, d1;
  look(i - 1, y0, d0); look(i, y1, d1);
  yaw = lerp(y0, y1, w); nod = lerp(d0, d1, w);
  v[1] *= side; v[2] *= side;
  if (side < 0) std::swap(v[4], v[5]);
}

// On a bench, a train seat or in a cabin, after poseBench has put the seat, the back and the legs where they go: each
// person their own way (seatWay), the hands on top of the thighs, or together between the knees; the elbows down and
// close (out to the sides they went through whoever sits beside you).
void SkierRig::benchArmsLive(const RigState& st, const V3& fwd, const V3& right, double lean) {
  const RigModel& R = *M_;
  const int* b = R.b;
  if (seatPh_ < 0) seatPh_ = rnd() * 50;
  const double t = gait_.t + seatPh_;
  double P[8], yaw, nod;
  seatWay(t, st.bench.recline >= 0.3 || st.bench.legsOut, P, yaw, nod);
  const bool own = st.fp >= 1 || st.ownSeat;
  if (own) { P[0] = std::min(P[0], -0.02); P[1] = P[2] = 0; yaw = nod = 0; }
  if (st.bench.wall) { P[1] *= 0.35; P[2] *= 0.4; }
  const double br = std::sin(t * 1.55) * 0.012, sway = own ? 0 : std::sin(t * 0.83) * 0.014;
  rotateWorld(b[RigModel::spine0], right, -(P[0] * 0.55 + br));
  rotateWorld(b[RigModel::spine0], UP, (P[2] + yaw * 0.10) * 0.6);
  rotateWorld(b[RigModel::spine0], fwd, P[1] + sway);
  rotateWorld(b[RigModel::spine1], right, -(P[0] * 0.45 + br));
  rotateWorld(b[RigModel::spine1], UP, (P[2] + yaw * 0.16) * 0.6);
  rotateWorld(b[RigModel::neck], right, P[0] * 0.45 - nod * 0.4 + 0.02);
  rotateWorld(b[RigModel::neck], UP, yaw * 0.30);
  relaxShoulders();
  const V3 lK = wpos(b[RigModel::lLeg]), rK = wpos(b[RigModel::rLeg]), lJ = wpos(b[RigModel::lUp]), rJ = wpos(b[RigModel::rUp]);
  for (int i = 0; i < 2; i++) {
    const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    const double side = i == 0 ? -1 : 1;
    const V3 J = i == 0 ? lJ : rJ, K = i == 0 ? lK : rK, along = normalize(K - J);
    const double u = lean > 0.4 ? 0.5 : std::max(0.36, P[6]) + 0.05 * (std::sin(seatPh_ * 7 + i * 2.4) * 0.5), j = lean > 0.4 ? 0 : clamp(P[7], 0, 1);
    const V3 rest = vlerp(J, K, u) + UP * (0.115 + br * 0.4) + right * (side * 0.012);
    const V3 mid = vlerp((lJ + rJ) * 0.5, (lK + rK) * 0.5, std::min(0.98, u + 0.10)) + UP * (u > 0.7 ? 0.075 : 0.145) + right * (side * 0.085);
    solveTwoBone(arm, fore, hand, vlerp(rest, mid, j), normalize(right * (side * (side == st.bench.wall ? 0.10 : 0.72)) + UP * (-1.0) + fwd * (-0.38)));
    aimHand(i, normalize(vlerp(normalize(along + right * (-side * 0.26) + UP * (-0.10)), normalize(fwd * 0.6 + right * (-side * 0.78) + UP * (-0.12)), j)), normalize(vlerp(-UP, normalize(right * (-side * 0.55) + UP * (-0.55) - fwd * 0.6), j)));
  }
  rotateWorld(b[RigModel::head], right, P[0] * 0.40 - nod * 0.6);
  rotateWorld(b[RigModel::head], UP, yaw * 0.50 + st.lookYaw * 0.7);
  if (lean < 0.4) raiseEyes(right, nod);
}
// However the trunk leans: the eyes level, or as far down as they mean to look (each character's rounded back let the
// head hang, everybody on a seat looked asleep).
void SkierRig::raiseEyes(const V3& right, double nod) {
  const int* b = M_->b;
  const V3 f = applyQ(V3(0, 0, 1), mul(wquat(b[RigModel::head]), M_->headRestInv));
  const double up = clamp(-(nod * 0.8 + 0.03) - std::asin(clamp(f.y, -1, 1)) - M_->madeLook, -0.3, 0.8);
  if (b[RigModel::neck] >= 0) rotateWorld(b[RigModel::neck], right, up * 0.5);
  rotateWorld(b[RigModel::head], right, up * (b[RigModel::neck] >= 0 ? 0.5 : 1.0));
}

} // namespace sl
