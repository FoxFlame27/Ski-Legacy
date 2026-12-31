// First person: the arms you see (native, Dec 2026; the web game's were two rigid pieces nailed to the camera). Two
// gloved fists on their poles, carried in the camera's frame, each with a hand and an elbow on springs, so an arm is an
// arm: the fists sit ahead and to the sides like a skier's, poles trailing back;
//  - a turn: the outside hand comes up and forward, the inside one drops towards the snow, both trailing the head's roll;
//  - a pole plant (the rig's own timer): the arm reaches forward, the pole swings to the snow, and falls back past you;
//  - a jump: loaded low while it charges, thrown up with the pop, wide in the air, giving with the landing;
//  - bumps, the wind's buzz at speed, breathing when you stand;
//  - on foot: open hands, at ease; walking, the one in front comes up into the bottom corner of the view and goes again,
//    at a run a little higher, in step with your legs, never both at a time; also up the steps of a train or bus and along
//    its aisle.
// The meshes: player/fp_hands.cpp.
#include "player/skier_rig.h"

namespace sl {
using namespace three;

namespace {
const V3 FP_HAND(0.262, -0.262, -0.475), FP_ELBOW(0.375, -0.455, -0.02);   // (camera frame: x right, y up, -z ahead; the left mirrored)
const V3 FP_POLE(0.20, -0.93, 0.26);                                       // the pole from the fist down
const V3 G_ARM = normalize(V3(0.06, -0.42, -0.90)), G_WRIST(0.020, -0.010, -0.083);   // tools/gear/fp_glove.py ARM, WRIST (a left hand)
const V3 O_ARM = normalize(V3(0.02, -0.10, -0.99));                         // (the open one's ARM, at_ease)
// exact critically damped spring step of x (velocity v) toward t at angular frequency w (stable at any h)
void springTo(V3& x, V3& v, const V3& t, double w, double h) {
  const double e = std::exp(-w * h);
  for (int k = 0; k < 3; k++) {
    const double d = x[k] - t[k], c = v[k] + w * d;
    x[k] = t[k] + (d + c * h) * e;
    v[k] = (v[k] - c * w * h) * e;
  }
}
V3 clampLength(const V3& v, double mx) { double l = glm::length(v); return l > mx ? v * (mx / l) : v; }
// the frame of a direction and a second one near it
glm::dmat3 frame(const V3& a, const V3& b) {
  const V3 z = normalize(a), x = normalize(glm::cross(b, z));
  return glm::dmat3(x, glm::cross(z, x), z);
}
} // namespace

void SkierRig::updateFpView(double dt, const V3& camPos, const Q& camQ, const FpViewState& st, bool armsLoaded) {
  FpView& S = fpView;
  // (Dec 30 2026, the user: "in 1st person mode you should see your hands when you run": they waited for the models' own run
  // clip, which nobody has walked with since the gait of our own, poseFootClassic. Now they go with that)
  double going = 0, run = 0, turn = 0;
  const bool aisle = st.aisle > 0;
  if (aisle) { going = st.aisle; turn = st.step; }
  else if (st.foot && fp_ && (mode_ == Mode::Foot || mode_ == Mode::Move)) { going = st.air ? S.foot : gait_.move; run = gait_.run; turn = gait_.phase; }
  const bool ski = fp_ && hasPoles_ && st.skiing && !fpGearHidden_ && (!hasSkis_ || skis[0].visible);
  const double h = clamp(dt, 0, 0.05);
  S.foot += ((ski ? 0 : going) - S.foot) * ek(h, 7);
  const bool foot = !ski && (aisle || (st.foot && fp_)) && armsLoaded && S.foot * (1 - st.down) > 0.01;
  if (!ski && !foot) { if (S.built) { S.visible = false; S.raise = 0; S.init = false; } return; }
  if (!S.built) { S.built = true; S.t = 0; }
  if (S.poles != ski) { S.poles = ski; S.init = false; S.raise = 0; }
  S.visible = true;
  S.both = st.tow > 0.5;
  S.arms = armsLoaded;
  S.pos = camPos;
  S.quat = camQ;
  S.t += h;
  if (!S.init) {
    S.init = true; S.q = camQ; S.e = camPos; S.ev = V3(0); S.acc = V3(0);
    S.lag = V3(0); S.lagV = V3(0); S.w = V3(0);
    for (FpHand& H : S.hands) H.init = false;
  }
  S.raise = std::min(1.0, S.raise + h / 0.45);
  const double rise = foot ? 1 - S.foot * (1 - st.down) : 1 - S.raise * S.raise * (3 - 2 * S.raise);   // (looking down: out of the way of your own, player_skier.cpp footBody_)
  S.edge += (clamp(st.edge, -1, 1) * (st.air ? 0 : 1) - S.edge) * ek(h, 6);
  S.tuck += (st.tuck * (st.air ? 0 : 1) - S.tuck) * ek(h, 5);
  S.air += ((st.air ? 1 : 0) - S.air) * ek(h, st.air ? 9 : 12);
  S.load += (st.charge - S.load) * ek(h, 14);
  // ---- inertia: the head's turn rate and acceleration in its own frame
  if (h > 1e-4) {
    Q dq = mul(conj(S.q), camQ);
    if (dq.w < 0) { dq.x = -dq.x; dq.y = -dq.y; dq.z = -dq.z; dq.w = -dq.w; }
    const double k = 2 / h;
    S.w = vlerp(S.w, V3(clamp(dq.x * k, -6, 6), clamp(dq.y * k, -6, 6), clamp(dq.z * k, -6, 6)), ek(h, 10));
    V3 vel = (camPos - S.e) / h;
    V3 acc = (vel - S.ev) / h;
    if (lengthSq(vel) > 2500 || lengthSq(S.ev) > 2500) acc = V3(0);   // (a teleport, not a motion)
    S.ev = vel;
    acc = clampLength(applyQ(acc, conj(camQ)), 60);
    S.acc = vlerp(S.acc, acc, ek(h, 25));
    const double W = 12, Z = 0.5, g = foot ? 0.02 : 0.09;
    const V3 a = S.acc;
    S.lagV += (S.lag * (-W * W) - S.lagV * (2 * Z * W) - a * g) * h;
    S.lag = clampLength(S.lag + S.lagV * h, 0.075);
  }
  S.q = camQ; S.e = camPos;
  // (the arms follow the head's turning a moment late)
  const V3 swing(clamp(S.w.y * 0.016, -0.035, 0.035), clamp(-S.w.x * 0.016, -0.03, 0.03), 0);
  const double al = std::fabs(S.edge), spd = smoothT(st.speed, 3, 20), still = 1 - smoothT(st.speed, 0.3, 3);
  for (int i = 0; i < 2; i++) {
    const double s = i == 0 ? -1 : 1, pt = plant_[i].t;
    FpHand& H = S.hands[i];
    V3 p, e, d;   // the hand, the elbow, the pole's way down: a right arm's
    if (foot) {
      // (poseFootClassic's swing: against the leg of its own side)
      // (Dec 31 2026, the user: "you walk with 2 fists, it looks like you're boxing": two closed fists held up before you,
      // both in the picture most of the time. An arm swings from its shoulder: the hand low, the thumb in and on top, the
      // wrist loose, and it is behind you as long as it is in front)
      const double k = 0.5 + 0.5 * s * std::cos(2 * PI * turn - 0.15);
      p = vlerp(vlerp(V3(0.315, -0.60, -0.08), V3(0.245, -0.292, -0.43), k), vlerp(V3(0.32, -0.56, -0.10), V3(0.200, -0.240, -0.42), k), run);
      e = vlerp(vlerp(V3(0.345, -0.40, 0.14), V3(0.335, -0.445, -0.09), k), vlerp(V3(0.37, -0.42, 0.18), V3(0.345, -0.475, -0.07), k), run);
      const double front = smoothT(k, 0.45, 1);
      p.y += 0.007 * std::sin(4 * PI * turn + 0.6) * (1 + run);   // (each step gives it a little jolt)
      d = V3(0.30 + 0.10 * front, -0.92, -0.16 - 0.10 * front);
    } else {
      p = FP_HAND; e = FP_ELBOW; d = FP_POLE;
      // the turn: s * edge > 0: this is the inside hand
      const double in = std::max(0.0, s * S.edge), out = std::max(0.0, -s * S.edge);
      p += V3(0.015 * in + 0.045 * out, -0.055 * in + 0.045 * out, 0.045 * in - 0.055 * out);
      e += V3(0.05 * out, -0.03 * in + 0.05 * out, 0);
      d += V3(0.25 * out - 0.06 * in, 0, 0.12 * al);
      // speed: a little lower and closer, the poles laid back
      p += V3(-0.018, -0.012, 0.01) * spd;
      d += V3(0, 0.05, 0.16) * spd;
      p = vlerp(p, V3(0.155, -0.235, -0.45), 0.6 * S.tuck); e = vlerp(e, V3(0.28, -0.47, -0.08), 0.6 * S.tuck); d = vlerp(d, V3(0.14, -0.72, 0.62), 0.6 * S.tuck);
      // the plant: reach, the tip to the snow ahead, and the pole falls back as you go by
      if (pt < 1) {
        const double reach = smoothT(pt, 0, 0.24) * (1 - smoothT(pt, 0.34, 0.66)), past = smoothT(pt, 0.34, 0.6) * (1 - smoothT(pt, 0.68, 1));
        p += V3(-0.01, 0.05, -0.12) * reach + V3(0.02, -0.075, 0.13) * past;
        e += V3(-0.02, 0.05, -0.12) * reach + V3(0.03, -0.01, 0.13) * past;
        d = vlerp(d, V3(0.16, -0.97, -0.24), reach); d = vlerp(d, V3(0.2, -0.62, 0.8), 0.7 * past);
      }
      // the jump
      p += V3(0.02, -0.07, 0.06) * S.load; d += V3(0, 0.1, 0.3) * S.load;
      p += V3(0.045, 0.06, -0.03) * S.air; e += V3(0.05, 0.06, 0) * S.air; d += V3(0.2, 0.12, 0.1) * S.air;
      p.y -= 0.06 * st.absorb;
      // breathing, and never quite still
      p += V3(0.004 * std::sin(S.t * 1.1 + i * 2), (0.005 + 0.004 * still) * std::sin(S.t * 1.7 + i * 0.6), 0.004 * std::sin(S.t * 0.8 + i * 1.4));
    }
    p.x *= s; e.x *= s; d.x *= s;
    p += S.lag * 0.55 + swing; e += S.lag * 0.3;
    p.y -= 0.34 * rise; e.y -= 0.3 * rise;
    if (st.tow > 0) {   // on a button lift: the left hand holds its stick, the right one, low beside you, both poles
      const V3 rt = normalize(glm::cross(st.fwd, UP)), body = camPos;
      auto cam = [&](const V3& w) { return applyQ(w - camPos, conj(camQ)); };
      const V3 hw = i ? body + rt * 0.30 - UP * 0.66 + st.fwd * 0.10 : st.stick - st.stickDown * 0.005, ew = i ? body + rt * 0.37 - UP * 0.42 - st.fwd * 0.12 : body - rt * 0.36 - UP * 0.16 - st.fwd * 0.16;   // (the left arm nearly straight from the shoulder: its sleeve ends outside the picture however far down you look)
      p = vlerp(p, cam(hw), st.tow); e = vlerp(e, cam(ew), st.tow);
      d = vlerp(normalize(d), applyQ(i ? normalize(st.fwd * -0.80 - UP * 0.52 + rt * 0.10) : st.stickDown, conj(camQ)), st.tow);
    }
    d = normalize(d);
    if (!H.init) { H.init = true; H.p = p; H.v = V3(0); H.e = e; H.ev = V3(0); H.d = d; H.dv = V3(0); }
    springTo(H.p, H.v, p, foot ? 40 : 17, h);
    springTo(H.e, H.ev, e, foot ? 32 : 12, h);
    springTo(H.d, H.dv, d, 15, h);
    if (st.tow > 0) { H.p = vlerp(H.p, p, st.tow); H.e = vlerp(H.e, e, st.tow); H.d = vlerp(H.d, d, st.tow); }   // (it does not slip along the stick as you look about)
    V3 q = H.p;
    if (!foot) {   // the buzz up the poles: with the speed, more on rough snow and when skidding
      const double amp = st.air ? 0 : smoothT(st.speed, 2, 24) * (0.0010 + 0.0032 * st.rough) + 0.0022 * clamp(st.brake, 0, 1), tt = S.t + i * 0.37;
      q.y += amp * (std::sin(tt * 61) * 0.6 + std::sin(tt * 37.3 + 1.1) * 0.4);
      q.z += amp * 0.5 * std::sin(tt * 47.1 + 2.3);
    }
    // ---- the glove: its cuff towards the elbow, its grip as near the pole's line as a wrist lets it
    const V3 fore = normalize(H.e - q), dn = normalize(H.d);
    V3 cuff = fore;
    {   // (the wrist gives a little towards the pole, no further than one likes to bend)
      const V3 ax = glm::cross(fore, dn);
      const double have = std::acos(clamp(glm::dot(fore, dn), -1, 1)), want = std::acos(-(foot ? O_ARM : G_ARM).y);
      if (lengthSq(ax) > 1e-6) cuff = applyAxisAngle(fore, normalize(ax), 0.34 * std::tanh((have - want) / 0.34));
    }
    const V3 ga = foot ? O_ARM : G_ARM, arm(ga.x * -s, ga.y, ga.z);
    const glm::dmat3 M = frame(cuff, dn) * glm::transpose(frame(arm, V3(0, -1, 0)));
    H.rootP = q;
    H.rootQ = qnormalize(glm::quat_cast(M));
    // ---- the sleeve with the glove's cuff: from the wrist joint to the elbow, so the bend is in the wrist
    const V3 wrist = q + M * V3(G_WRIST.x * -s, G_WRIST.y, G_WRIST.z), up = normalize(H.e + fore * 0.12 - wrist);
    H.cuffP = wrist + up * 0.05;
    H.cuffQ = qnormalize(glm::quat_cast(frame(up, dn) * glm::transpose(frame(UP, V3(0, 0, 1)))));
  }
}

} // namespace sl
