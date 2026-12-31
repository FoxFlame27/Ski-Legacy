// The animator's clips on a character and in the skiing pose (see ski_clips.h).
#include "player/skier_rig.h"
#include "core/log.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sl {
using namespace three;

namespace {
// the jump and the 360 share their timing (s into the clip): crouched, off the snow, the highest point, the
// touch-down, the end (up again in the stance the carve starts from)
constexpr double J_CROUCH = 0.45, J_OFF = 0.55, J_APEX = 1.15, J_TOUCH = 1.5, J_END = 2.3;
} // namespace

void RigModel::bindSkiClips(std::shared_ptr<const SkiClips> set) {
  ski = nullptr;
  if (!set || !body) return;
  const Model& md = *body;
  const size_t n = md.nodes.size();
  // the rest pose (the nodes are stored parents first)
  std::vector<M4> W(n);
  std::vector<Q> rq(n), wq(n);
  for (size_t i = 0; i < n; i++) {
    const Node& nd = md.nodes[i];
    rq[i] = Q(nd.r.w, nd.r.x, nd.r.y, nd.r.z);
    M4 Lm = compose(V3(nd.t), rq[i], V3(nd.s));
    W[i] = nd.parent >= 0 ? W[size_t(nd.parent)] * Lm : Lm;
    wq[i] = decomposeQ(W[i]);
  }
  auto pos = [&](int i) { return V3(W[size_t(i)][3]); };
  const int toe[2] = {md.findNode("LeftToeBase"), md.findNode("RightToeBase")};
  const int child[NB] = {-1, -1, -1, -1, -1, -1, b[lArm], b[rArm], b[lFore], b[lHand], -2, b[rFore], b[rHand], -2,
                         b[lLeg], b[lFoot], toe[0], b[rLeg], b[rFoot], toe[1]};
  for (int k = 0; k < NB; k++) {
    const Q q0 = wq[size_t(b[k])];
    Q A(1, 0, 0, 0);
    V3 dir(0);
    if (child[k] >= 0) dir = pos(child[k]) - pos(b[k]);
    else if (child[k] == -2) { const Hand& hg = hand[k == lHand ? 0 : 1]; if (hg.ok) dir = applyQ(hg.dir, q0); }
    // (the trunk: this model's own rest lean taken out, as fixPosture does for the procedural poses)
    // (the trunk: the animator's turns straight onto this model's own upright rest pose)
    if (lengthSq(dir) > 1e-10 && lengthSq(set->refDir[k]) > 1e-10) A = fromUnitVectors(normalize(dir), normalize(set->refDir[k]));
    skiBase[k] = qnormalize(mul(A, q0));
  }
  ski = set;
  if (!hasClips) return;
  // ---- the walk and the run: the mixer's clips (local turns per bone, the hips' bob)
  std::vector<int> boneOf(n, -1);
  for (int k = 0; k < NB; k++) boneOf[size_t(b[k])] = k;
  const int hp = b[hips], hpParent = md.nodes[size_t(hp)].parent;
  const glm::dmat3 toHipsParent = hpParent >= 0 ? glm::inverse(glm::dmat3(W[size_t(hpParent)])) : glm::dmat3(1);
  const double sc = hipRest.y / std::max(0.3, set->hipY);
  const double floorSpeed[2] = {0.9, 2.3};   // (the cycles are slow on the spot: played no faster than this asks)
  for (int w = 0; w < 1; w++) {   // (the walk only: the run stays the model's own)
    const SkiClips::Clip& S = set->c[SkiClips::Walk + w];
    if (!S.ok()) continue;
    Clip& C = clips[3];
    C.clip = AnimClip();
    C.clip.name = w == 0 ? "walk" : "run";
    C.clip.channels.resize(NB + 1);
    for (int k = 0; k < NB; k++) { C.clip.channels[size_t(k)].node = md.nodes[size_t(b[k])].name; C.clip.channels[size_t(k)].path = AnimChannel::Path::R; }
    AnimChannel& T = C.clip.channels[NB];
    T.node = md.nodes[size_t(hp)].name; T.path = AnimChannel::Path::T;
    std::vector<Q> cur(n);
    for (size_t fi = 0; fi < S.f.size(); fi++) {
      const SkiClips::Frame& F = S.f[fi];
      const float t = float(double(fi) / S.fps);
      for (size_t i = 0; i < n; i++) {
        const int k = boneOf[i], p = md.nodes[i].parent;
        cur[i] = k >= 0 ? qnormalize(mul(F.d[k], skiBase[k])) : p >= 0 ? mul(cur[size_t(p)], rq[i]) : rq[i];
        if (k < 0) continue;
        const Q lq = p >= 0 ? qnormalize(mul(conj(cur[size_t(p)]), cur[i])) : cur[i];
        AnimChannel& ch = C.clip.channels[size_t(k)];
        ch.times.push_back(t);
        ch.values.insert(ch.values.end(), {float(lq.x), float(lq.y), float(lq.z), float(lq.w)});
      }
      const V3 d = (F.hipsPos - V3(0, set->hipY, 0)) * sc;
      const V3 lt = V3(md.nodes[size_t(hp)].t) + toHipsParent * V3(d.x, d.y, 0);
      T.times.push_back(t);
      T.values.insert(T.values.end(), {float(lt.x), float(lt.y), float(lt.z)});
    }
    C.clip.duration = float(S.dur());
    C.speed = std::max(S.speed, floorSpeed[w]);
    C.node = bindClip(md, C.clip);
    C.ok = true;
  }
}

void SkierRig::skiClipLayer(const RigState& st, const SkiLayerIn& in) {
  const RigModel& R = *M_;
  const SkiClips& C = *R.ski;
  const int* b = R.b;
  auto& K = sk_;
  const double h = in.h;
  using F = SkiClips::Frame;
  (void)st;
  // ---- the legs as suspension: over a bump the snow comes up and the knees fold, in the dip behind it they reach, and
  // the head hardly moves. (a spring under the hips that is slower than the bumps are; a landing keeps its own give)
  {
    const double dv = clamp(K.vy - K.abVy, -2.5, 2.5);
    K.abVy = K.vy;
    if (!in.air) K.abv -= dv * (K.cLand < 9 ? 0.5 : 0.95);
    const int n = std::max(1, int(std::ceil(h * 120)));
    for (int i = 0; i < n; i++) { K.abv += (-70 * K.ab - 10 * K.abv) * h / n; K.ab += K.abv * h / n; }
    if (K.ab < -0.22) { K.ab = -0.22; K.abv = std::max(K.abv, 0.0); } else if (K.ab > 0.1) { K.ab = 0.1; K.abv = std::min(K.abv, 0.0); }
  }
  // (how much of an athlete's stance: none standing about, all of it from 40 km/h, lower still at real speed or with W)
  const double ath = smoothT(in.spd, 2.5, 11), fastS = smoothT(in.spd, 13, 27);
  K.low += ((st.tuck && !in.air && in.spd > 7 ? 1 : 0) - K.low) * ek(h, 4);
  // ---- the carve by its lean: in on the way down into the turn, out on the way up
  // (the animator's carve is a racer's: at its deepest the seat is down at the boots and the fists are on the snow.
  // Skied that deep at every speed it reads as a squat, so only so much of it is used: more the faster the run)
  // (the lean's size rounded off about upright: |lean| has a corner where the edges change, and the whole body turned
  // that corner in one frame; and the two carves are mixed across it, so nothing steps from one clip to the other)
  auto soft = [](double x) { const double e = 0.07; return std::sqrt(x * x + e * e) - e; };
  // (no two turns alike: each one a little deeper or shallower than the last)
  {
    const int sd = in.inc > 0.12 ? 1 : in.inc < -0.12 ? -1 : 0;
    if (sd != 0 && sd != K.cSideWas) { K.cSideWas = sd; K.cVarT = 0.8 + 0.36 * rnd(); }
    K.cVar += (K.cVarT - K.cVar) * ek(h, 4);
  }
  const double race = hasStyle ? style.race : 0;
  const double depth = lerp(0.6 + 0.3 * smoothT(in.spd, 9, 27), 0.86 + 0.14 * smoothT(in.spd, 9, 20), race) * lerp(K.cVar, 1, 0.5 * race);
  auto carve = [&](double inc, double uu, double outW, F& o) {
    const double sw = smoothT(inc, -0.09, 0.09);   // (lean > 0: to the right)
    if (sw >= 0.999) C.sampleTurn(1, uu, outW, o);
    else if (sw <= 0.001) C.sampleTurn(0, uu, outW, o);
    else { F o2; C.sampleTurn(0, uu, outW, o); C.sampleTurn(1, uu, outW, o2); SkiClips::mix(o, o2, sw); }
  };
  // (a turn is never held still: the skier goes on sinking into it for as long as it lasts, and comes up out of it at
  // the change of edges; the body breathes a little all the time)
  const bool turning = std::fabs(in.inc) > 0.22;
  K.cHold += ((turning ? 1 : 0) - K.cHold) * ek(h, turning ? 1.3 : 7);
  const double live = std::sin(K.t * 1.7) * 0.6 + std::sin(K.t * 2.9 + 1.3) * 0.4, live2 = std::sin(K.t * 1.1 + 0.7) * 0.6 + std::sin(K.t * 2.3 + 2.9) * 0.4;
  const double gnd = 1 - in.aw;
  double u = clamp(soft(in.inc), 0, 1) * depth * (0.84 + 0.16 * K.cHold);
  u = clamp(u + 0.022 * live * smoothT(u, 0.04, 0.25) * gnd, 0, 1);
  const double du = h > 1e-5 ? (u - K.cu) / h : 0;
  K.cu = u;
  K.cOut += ((du < -0.2 ? 1 : 0) - K.cOut) * ek(h, 6);
  F P;
  carve(in.inc, u, K.cOut * smoothT(u, 0.03, 0.3), P);
  // (a skier, not a machine: the legs lead the turn and the trunk, the head and the arms follow a moment later and
  // lean less: a quiet upper body over working legs. One pose for the whole body off one number read as a robot.
  // The animator's own arms, whole, and none of his reach coming out of the turn)
  {
    if (K.cW < 0) K.cIncUp = in.inc;
    K.cIncUp += (in.inc - K.cIncUp) * ek(h, 3.6);
    const double uu = clamp(clamp(soft(K.cIncUp), 0, 1) * depth * (0.84 + 0.16 * K.cHold) * 0.8 + 0.018 * live2 * smoothT(u, 0.04, 0.25) * gnd, 0, 1);
    F U;
    carve(K.cIncUp, uu, 0, U);
    for (int k : {RigModel::spine0, RigModel::spine1, RigModel::spine2, RigModel::neck, RigModel::head, RigModel::lSh, RigModel::rSh,
                  RigModel::lArm, RigModel::lFore, RigModel::lHand, RigModel::rArm, RigModel::rFore, RigModel::rHand}) P.d[k] = U.d[k];
  }
  // ---- standing about: the idle
  K.cIdleT += h;
  const double iw = (1 - smoothT(in.spd, 0.5, 2.5)) * (1 - in.aw) * (1 - u);
  if (iw > 0.001 && C.c[SkiClips::Idle].ok()) { F I; C.sample(SkiClips::Idle, K.cIdleT, true, I); SkiClips::mix(P, I, iw); }
  // ---- the tuck (W, running straight): the animator's crouch, the poles back under the arms
  // (the deepest he folds is coming up out of the landing, 2 s in: the chest low over the thighs, the fists at the knees)
  if (in.tuck > 0.01 && C.c[SkiClips::Jump].ok()) { F T; C.sample(SkiClips::Jump, 2.03, false, T); SkiClips::mix(P, T, clamp(in.tuck, 0, 1)); }
  // ---- the jump: crouching while it charges, off the snow, tucked at the top, reaching for the landing, absorbing it
  if (!in.air && K.cWasAir) { K.cLand = 0; K.cLandW = smoothT(K.cAirMax, 0.12, 0.55); }
  if (in.air) { K.cAirMax = K.cWasAir ? std::max(K.cAirMax, K.airT) : K.airT; K.cLand = 9; }
  K.cWasAir = in.air;
  if (K.cLand < 9) { K.cLand += h; if (K.cLand > J_END - J_TOUCH) K.cLand = 9; }
  const double landEnv = K.cLand < 9 ? K.cLandW * (1 - smoothT(K.cLand, 0.24, 0.66)) : 0;   // (absorbed and up again: nobody sits in the landing)
  // (never in one frame: the charge is gone the moment he leaves the snow, before the air has him, and for that frame the
  // body stood up straight again. A 20 cm skip at every take-off)
  const double jwT = std::max({in.air ? 1.0 : 0.0, in.aw, smoothT(in.charge, 0, 0.12), landEnv});
  K.jwS += clamp(jwT - K.jwS, -h * 6, h * 9);
  const double jw = K.jwS * K.jwS * (3 - 2 * K.jwS);
  double jt = in.charge * J_CROUCH;
  if (in.air) jt = K.airT > 0.1 && in.tl < 0.35 ? J_TOUCH - clamp(in.tl, 0, 0.35) : std::min(J_OFF + K.airT, J_APEX);
  else if (K.cLand < 9) jt = J_TOUCH + K.cLand;
  if (jw < 0.002) K.cJt = jt;
  else K.cJt += clamp(jt - K.cJt, -h * 5, h * 5);
  const double spinT = in.air ? clamp((std::fabs(in.spinVel) - 0.6) / 2.4, 0, 1) : K.cLand < 9 ? K.cSpin : 0;
  K.cSpin += (spinT - K.cSpin) * ek(h, in.air ? 7 : 12);
  if (in.air && std::fabs(in.spinVel) > 0.6) K.cSpinDir = in.spinVel > 0 ? 1 : -1;
  if (jw > 0.002 && C.c[SkiClips::Jump].ok()) {
    F J;
    C.sample(SkiClips::Jump, K.cJt, false, J);
    if (K.cSpin > 0.01 && C.c[SkiClips::Spin].ok()) {
      F S;
      C.sample(SkiClips::Spin, K.cJt, false, S);
      if (K.cSpinDir < 0) SkiClips::mirror(S);   // (the clip spins to the left)
      SkiClips::mix(J, S, K.cSpin);
    }
    SkiClips::mix(P, J, jw);
  }
  // ---- onto the body: the weight eased (a tuck, a plough, a grab take the body back)
  if (K.cW < 0) K.cW = in.weight;
  K.cW += (in.weight - K.cW) * ek(h, 10);
  const double w = K.cW * K.cW * (3 - 2 * K.cW);
  clipPoleW_ = w;
  if (w < 0.002) return;
  const Q yawQ = axisAngle(UP, std::atan2(in.sf.x, in.sf.z));
  // (a skier's carve, not a racer's: the seat stays up off the boots (the legs longer than the clip folds them) and
  // the chest off the knees (the trunk tipped back by most of what it bows past 26 degrees); in the air and through a
  // landing the clip is left as it is)
  double sit = 0;
  {
    const double gw = (1 - in.aw) * (1 - jw) * (1 - clamp(in.tuck, 0, 1));
    // (an ordinary turn is skied on long legs: the knees give, nobody sits down; only at speed does the seat come
    // lower. The clip's hips-over-ankles distance (0.9 of the leg standing, 0.55 at its deepest) laid onto a skier's:
    // tall between turns, sinking into them)
    const double r = glm::length(P.hip) / std::max(0.3, C.leg), fast = smoothT(in.spd, 12, 27);
    // (running straight he rides low and springy over his boots, ready; the deeper a turn already has him, the less
    // of this comes on top)
    const double inTurn = clamp((0.9 - r) / 0.25, 0, 1), sinkS = (0.07 * ath + 0.055 * fastS + 0.05 * K.low) * (1 - 0.75 * inTurn);
    const double hi = 0.94 - 0.02 * fast - 0.035 * race * ath - sinkS + 0.007 * live * ath, kq = lerp(0.4 + 0.17 * fast, 0.86, race);
    const double rr = r < 0.9 ? hi - (0.9 - r) * kq : r + (hi - 0.9) * (1 - smoothT(r, 0.9, 1.0));
    if (r > 1e-3 && gw > 0) P.hip *= 1 + (rr / r - 1) * gw;
    // (the snowplough has no clip of the animator's: the straight run's stance, sunk into the knees and pressed
    // against the skis; nothing else is touched)
    // (pressing: the skis pushed out against the snow, eased, pushed again; a hockey stop sits down against its edges
    // and shudders over the ridges it scrapes up; both poles pushing, the whole body drops onto them)
    const double ask = clamp(std::fabs(K.skid), 0, 1);
    const double sink = clamp(in.plow, 0, 1) * (0.13 + 0.022 * std::sin(K.t * 3.1) + 0.01 * live) + ask * (0.075 + 0.012 * std::sin(K.t * 27) * smoothT(in.spd, 2, 7))
      + K.pushC * 0.1 - K.pushR * 0.015;
    if (sink > 1e-3) { P.hip *= 1 - sink * gw; P.hip.z -= sink * 0.3 * C.leg * gw; }
    if (static const bool dbg = std::getenv("SKI_LEGACY_SKILOG") != nullptr; dbg && frame_ % 10 == 0)
      SL_INFO("[skilog] f %d spd %.1f inc %.2f u %.2f r %.2f -> %.2f gw %.2f hip %.2f %.2f %.2f leg %.2f", frame_, in.spd, in.inc, u, r, glm::length(P.hip) / std::max(0.3, C.leg), gw, P.hip.x, P.hip.y, P.hip.z, C.leg);
    // (a jump: long legs off the lip, the knees up under the body at the top, long again for the snow, and a landing
    // that gives as much as the drop asks for, not a squat after every hop)
    if (jw <= 0.002) { K.rS = glm::length(P.hip) / std::max(0.3, C.leg); K.rV = 0; }
    else {
      const double r1 = glm::length(P.hip) / std::max(0.3, C.leg);
      double want = r1;
      if (in.air) want = lerp(0.95, 0.6, in.tuckA * (1 - in.prep));
      else if (K.cLand < 9) want = std::max(r1, lerp(0.86, 0.66, K.cLandW));
      else want = std::max(r1, 0.66);
      // (the legs push off and give over a tenth of a second, they do not switch)
      const int n = std::max(1, int(std::ceil(h * 120)));
      for (int i = 0; i < n; i++) { const double om = 24, hh = h / n; K.rV += ((want - K.rS) * om * om - 2 * om * 0.85 * K.rV) * hh; K.rS += K.rV * hh; }
      if (r1 > 1e-3) P.hip *= 1 + (clamp(K.rS, 0.5, 0.98) / r1 - 1) * jw * (1 - 0.5 * K.cSpin);
    }
    const V3 up = applyQ(V3(0, 1, 0), P.d[RigModel::spine2]);
    sit = lerp(0.75, 0.25, race) * std::max(0.0, std::atan2(up.z, up.y) - 0.45) * gw - clamp(in.plow, 0, 1) * (0.16 + 0.02 * live2) * gw
      - ((0.07 * ath + 0.1 * fastS + 0.07 * K.low) * (1 - smoothT(u, 0.08, 0.5) * 0.8) + 0.8 * std::max(0.0, -K.ab)) * gw;
  }
  // (the slope under the skis: the body stays square to it, as poseSki's flex does)
  const Q pre = mul(axisAngle(in.sr, sit - std::asin(clamp(in.nf, -0.6, 0.6)) * 0.5), yawQ);
  auto toWorld = [&](const V3& v) { return in.sf * v.z + UP * v.y - in.sr * v.x; };
  // (the arms are not tipped back with the trunk: they hang where the animator has them, the fists ahead of the hips
  // and not up at the chin)
  const Q preArm = mul(axisAngle(in.sr, sit * 0.25 - std::asin(clamp(in.nf, -0.6, 0.6)) * 0.5), yawQ);
  auto isArm = [](int k) { return k == RigModel::lArm || k == RigModel::lFore || k == RigModel::lHand || k == RigModel::rArm || k == RigModel::rFore || k == RigModel::rHand; };
  const double sc = R.legLen / std::max(0.3, C.leg);
  V3 off = toWorld(P.hip) * sc;
  // (the carve's lean: the body goes over to the inside by the whole of what the turn pulls, hips first, on the line the
  // skis' edges are set to (poseSki); the pelvis follows the legs, the chest stays nearer upright: angulation)
  const double lean0 = std::atan2(glm::dot(off, in.sr), std::max(0.05, off.y));
  const double dLean = (in.legLean - lean0) * gnd * (1 - jw) * (1 - clamp(in.plow, 0, 1));
  off = applyAxisAngle(off, in.sf, dLean);
  auto share = [](int k) {
    switch (k) {
      case RigModel::hips: return 0.8;
      case RigModel::spine0: return 0.62;
      case RigModel::spine1: return 0.46;
      case RigModel::spine2: case RigModel::lSh: case RigModel::rSh: return 0.36;
      case RigModel::neck: return 0.25;
      case RigModel::head: return 0.12;
      default: return 0.3;
    }
  };
  auto clipQ = [&](int k) { return qnormalize(mul(axisAngle(in.sf, dLean * share(k)), mul(isArm(k) ? preArm : pre, mul(P.d[k], R.skiBase[k])))); };
  static const int upper[] = {RigModel::spine0, RigModel::spine1, RigModel::spine2, RigModel::neck, RigModel::head, RigModel::lSh, RigModel::lArm,
                              RigModel::lFore, RigModel::rSh, RigModel::rArm, RigModel::rFore};
  Q was[RigModel::NB];
  for (int k = 0; k < RigModel::NB; k++) was[k] = wquat(b[k]);
  const V3 hipWas = wpos(b[RigModel::hips]);
  // the hips: turned, then carried over the ankles as the clip has them (the legs' own length the measure)
  setWorldQuat(b[RigModel::hips], three::slerp(was[RigModel::hips], clipQ(RigModel::hips), w));
  V3 ankle[2];
  for (int i = 0; i < 2; i++) {
    const Q& q = skiQ_[i];
    ankle[i] = skiPos_[i] + applyQ(V3(0, 1, 0), q) * (R.ankleH + 0.05) + applyQ(V3(0, 0, 1), q) * (R.footFwd - 0.03);
  }
  // (up at the change of edges: the legs stretch as the body crosses over the skis, and fold again into the new turn)
  V3 want = (ankle[0] + ankle[1]) * 0.5 + off + in.sf * (off.y * in.nf * 0.72) + UP * (lerp(K.ab, K.o, in.aw) + R.legLen * 0.055 * K.trans * gnd * smoothT(in.spd, 3, 9));
  const int ups[2] = {b[RigModel::lUp], b[RigModel::rUp]};
  V3 hip = wpos(b[RigModel::hips]) + (want - (wpos(ups[0]) + wpos(ups[1])) * 0.5);
  hip = vlerp(hipWas, hip, w);
  setWorldPos(b[RigModel::hips], hip);
  for (int i = 0; i < 2; i++) {
    const double d = glm::distance(wpos(ups[i]), ankle[i]);
    if (d > R.legLen * 0.985) { hip.y -= d - R.legLen * 0.985; setWorldPos(b[RigModel::hips], hip); }
  }
  // (a pole plant: that arm goes back to the reach poseSki gave it, so the fist comes forward and the pole goes into
  // the snow beside the turn; the clip's own arms never plant)
  double pw[2];
  for (int i = 0; i < 2; i++) {
    const Plant& pl = plant_[i];
    const double t = pl.t < 0.55 && !pl.rel && !in.air ? smoothT(pl.t, 0, 0.1) * (1 - smoothT(pl.t, 0.36, 0.55)) : 0;
    K.pwS[i] += clamp(t - K.pwS[i], -h * 4.5, h * 9);   // (the pole pulled out of the snow: the arm comes back, it does not snap back)
    pw[i] = K.pwS[i] * K.pwS[i] * (3 - 2 * K.pwS[i]);
  }
  for (int k : upper) {
    const int side = k == RigModel::lArm || k == RigModel::lFore ? 0 : k == RigModel::rArm || k == RigModel::rFore ? 1 : -1;
    setWorldQuat(b[k], three::slerp(was[k], clipQ(k), side < 0 ? w : w * (1 - 0.9 * pw[side])));
  }
  // (alive: the arms ride the bumps a beat behind the body and are never quite still; the trunk sways a little; the
  // head stays nearer level than the leaning trunk and looks into the turn)
  {
    const double q = w * gnd;
    for (int i = 0; i < 2; i++) {
      const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm];
      const double k = q * (1 - pw[i]) * smoothT(in.spd, 1, 6);
      rotateWorld(arm, in.sr, (0.035 * std::sin(K.t * 1.3 + i * 2.1) + clamp(K.abv * 0.09, -0.13, 0.13)) * k);
      rotateWorld(arm, in.sf, 0.025 * std::sin(K.t * 0.9 + i * 2.6) * k);
    }
    // (between turns the fists ride ahead of the knees and a little apart, the elbows off the ribs: ready for the next one,
    // not hanging at the pockets)
    const double rd = q * ath * (1 - smoothT(u, 0.1, 0.45)) * (1 - jw) * (1 - clamp(in.plow, 0, 1) * 0.5) * (1 - smoothT(K.trans, 0.08, 0.4));
    for (int i = 0; i < 2; i++) {
      const double sd = i == 0 ? -1 : 1, k = rd * (1 - pw[i]);
      rotateWorld(b[i == 0 ? RigModel::lArm : RigModel::rArm], in.sr, (0.24 + 0.1 * fastS) * k);
      rotateWorld(b[i == 0 ? RigModel::lArm : RigModel::rArm], in.sf, -sd * 0.13 * k);
      rotateWorld(b[i == 0 ? RigModel::lFore : RigModel::rFore], in.sr, 0.2 * k);
    }
    // (coming out of a turn the animator's fist flies up to the chin: no higher than the ribs, eased into the limit)
    for (int i = 0; i < 2; i++) {
      const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], hnd = b[i == 0 ? RigModel::lHand : RigModel::rHand];
      const V3 a = wpos(hnd) - wpos(arm);
      const double hi = a.y / R.armLen + 0.5, over = hi > 0 ? hi * hi / (hi + 0.08) : 0;
      if (over <= 1e-4 || q <= 0) continue;
      V3 ax = glm::cross(a, V3(0, -1, 0));
      if (lengthSq(ax) < 1e-8) continue;
      rotateWorld(arm, normalize(ax), std::min(0.7, over * 1.05) * q * (1 - pw[i]) * (1 - jw) * (1 - 0.7 * iw));
    }
    rotateWorld(b[RigModel::spine1], in.sf, 0.012 * live2 * q * smoothT(in.spd, 1, 6));
    const V3 hu = normalize(wpos(b[RigModel::head]) - wpos(b[RigModel::neck]));
    const double roll = std::asin(clamp(glm::dot(hu, in.sr), -1, 1));
    rotateWorld(b[RigModel::neck], in.sf, -roll * 0.2 * q);
    rotateWorld(b[RigModel::head], in.sf, -roll * 0.3 * q);
    rotateWorld(b[RigModel::head], UP, -clamp(in.inc, -1, 1) * 0.2 * q);
  }
  for (int i = 0; i < 2; i++) {
    const int k = i == 0 ? RigModel::lHand : RigModel::rHand;
    clipPole_[i] = applyQ(V3(0, 0, -1), mul(preArm, P.d[k]));   // (the tip leaves the fist on the little finger's side)
    if (R.hand[i].ok) {
      aimHand(i, applyQ(C.refDir[k], mul(preArm, P.d[k])), applyQ(C.refNrm[k], mul(preArm, P.d[k])));
      setWorldQuat(b[k], three::slerp(was[k], wquat(b[k]), w * (1 - 0.9 * pw[i])));
    } else setWorldQuat(b[k], three::slerp(was[k], clipQ(k), w * (1 - 0.9 * pw[i])));
  }
  // ---- the moves a real skier makes besides the turn: caught off balance and saving it with the arms (the poles up
  // in the air), thrown into the back seat by a bump, a pole swung forward, a look to the side, the arms shaken
  // out, an arm thrown wide in a turn; pushing off with both poles when there is no speed yet (W)
  mvPoleW_[0] = mvPoleW_[1] = 0;
  if (!fp_) {
    const double gq = w * gnd;
    const bool moving = in.spd > 4 && !in.air && w > 0.5;
    const double turnS = in.inc > 0 ? 1 : -1;
    const bool turningNow = std::fabs(in.inc) > 0.25;
    auto start = [&](int type, double side, double amp, double dur) { K.mvType = type; K.mvT = 0; K.mvDur = dur; K.mvSide = side; K.mvAmp = amp; K.mvCool = dur + 0.5; };
    K.mvCool -= h;
    if (K.mvType < 0 && K.mvCool <= 0) {
      const bool landed = !in.air && K.cLand > 0 && K.cLand <= h * 1.01 && K.cLandW > 0.3;
      if (landed && K.cLandW > 0.8 && rnd() < 0.35) start(0, rnd() < 0.5 ? -1 : 1, 0.35, 0.9);   // (a big drop, now and then)
      else if (moving && std::fabs(K.ov) > 1.4) start(rnd() < 0.4 ? 1 : 0, rnd() < 0.5 ? -1 : 1, clamp(0.2 * std::fabs(K.ov), 0.25, 0.5), 0.8);
      else if (moving) {
        K.mvNext -= h * (0.7 + 0.7 * smoothT(in.spd, 6, 25));
        if (K.mvNext <= 0) {
          // (clean skiing: quiet hands. Fists flying up beside the shoulders in every other turn read as broken)
          K.mvNext = 4 + 5 * rnd();
          const double r = rnd(), amp = 0.25 + 0.2 * rnd(), sd = rnd() < 0.5 ? -1 : 1;
          if (turningNow) {
            if (r < 0.6) start(5, turnS, amp, 1.1);               // the outside arm a little wider
            else start(2, -turnS, amp, 0.65);                     // the outside pole swung forward
          } else {
            if (r < 0.55) start(3, sd, amp * 2, 1.4);             // a look to the side
            else if (r < 0.8) start(2, sd, amp, 0.7);
            else start(4, sd, amp, 1.1);                          // the arms shaken out
          }
        }
      }
    }
    double out[2] = {0, 0}, fw[2] = {0, 0}, eb[2] = {0, 0}, fr[2] = {0, 0}, roll = 0, pitch = 0, yaw = 0;
    if (K.mvType >= 0) {
      K.mvT += h;
      const double ph = K.mvT / K.mvDur;
      if (ph >= 1 || in.air) K.mvType = -1;
      else {
        const double e = smoothT(ph, 0, 0.22) * (1 - smoothT(ph, 0.5, 1)), a = K.mvAmp, s = K.mvSide;
        switch (K.mvType) {
          case 0: {   // falling to side s: the trunk goes over and comes back, the far arm flies up, the near one out
            const int hi = s > 0 ? 0 : 1;
            roll = s * a * 0.3 * std::sin(ph * 6.283) * (1 - ph);
            pitch = 0.07 * a * e;
            out[hi] = a * 0.95 * e; eb[hi] = 0.3 * a * e; fr[hi] = e;
            out[1 - hi] = a * 0.4 * e; fr[1 - hi] = 0.6 * e;
          } break;
          case 1:     // the back seat: the trunk tips back, both arms come up ahead, then a bow forward to get over the skis again
            pitch = a * (0.3 * e - 0.14 * smoothT(ph, 0.55, 0.8) * (1 - smoothT(ph, 0.8, 1)));
            for (int i = 0; i < 2; i++) { fw[i] = a * 0.95 * e; out[i] = a * 0.35 * e; eb[i] = a * 0.5 * e; fr[i] = e; }
            break;
          case 2: { const int i = s > 0 ? 1 : 0; fw[i] = a * 0.8 * std::sin(ph * 3.1416); eb[i] = 0.35 * a * e; fr[i] = e; } break;
          case 3: yaw = -s * a * 0.75 * e; break;
          case 4:
            for (int i = 0; i < 2; i++) { out[i] = a * (0.18 * e + 0.1 * e * std::sin(ph * 18.85 + i * 3.14)); fw[i] = -0.15 * a * e; fr[i] = 0.7 * e; }
            pitch = 0.07 * a * e;
            break;
          case 5: {   // (s: the turn's side) the outside arm wide and high, the inside one back
            const int o = s > 0 ? 0 : 1;
            out[o] = a * 0.85 * e; eb[o] = 0.25 * a * e; fr[o] = e;
            fw[1 - o] = -0.3 * a * e; fr[1 - o] = 0.5 * e;
            roll = -s * 0.05 * a * e;
          } break;
        }
      }
    }
    K.pushW += ((st.tuck && !in.air && in.spd < 4.5 ? 1 : 0) - K.pushW) * ek(h, 5);
    if (K.pushW > 0.01) {
      K.pushPh = std::fmod(K.pushPh + h / 1.05, 1.0);
      const double p = K.pushPh, reach = smoothT(p, 0, 0.3) * (1 - smoothT(p, 0.3, 0.62)), push = smoothT(p, 0.35, 0.62) * (1 - smoothT(p, 0.75, 1));
      for (int i = 0; i < 2; i++) { fw[i] += K.pushW * (0.85 * reach - 0.5 * push); eb[i] += K.pushW * 0.4 * reach; fr[i] = std::max(fr[i], K.pushW * 0.9); }
      pitch -= K.pushW * (0.42 * push + 0.06 * reach);
      K.pushC = K.pushW * push; K.pushR = K.pushW * reach;
    } else K.pushPh = K.pushC = K.pushR = 0;
    Q h0[2];
    for (int i = 0; i < 2; i++) h0[i] = wquat(b[i == 0 ? RigModel::lHand : RigModel::rHand]);
    if (roll != 0) rotateWorld(b[RigModel::spine1], in.sf, roll * gq);
    if (pitch != 0) rotateWorld(b[RigModel::spine1], in.sr, pitch * gq);
    if (yaw != 0) { rotateWorld(b[RigModel::neck], UP, yaw * 0.35 * gq); rotateWorld(b[RigModel::head], UP, yaw * 0.65 * gq); }
    for (int i = 0; i < 2; i++) {
      const double sd = i == 0 ? -1 : 1, pk = 1 - pw[i];
      const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore];
      if (out[i] != 0) rotateWorld(arm, in.sf, -sd * out[i] * gq * pk);
      if (fw[i] != 0) rotateWorld(arm, in.sr, fw[i] * gq * pk);
      if (eb[i] != 0) rotateWorld(fore, in.sr, eb[i] * gq * pk);
      const Q h1 = wquat(b[i == 0 ? RigModel::lHand : RigModel::rHand]);
      clipPole_[i] = normalize(applyQ(clipPole_[i], qnormalize(mul(h1, conj(h0[i])))));   // (the pole goes with the fist)
      mvPoleW_[i] = clamp(fr[i] * gq * pk, 0, 1);
      // (pushed through, the pole still points down at the snow it came out of, not out level behind)
      if (K.pushW > 0.01) {
        const V3 d = normalize(in.sf * (-0.8) + UP * (-0.62) + in.sr * (sd * 0.1));
        clipPole_[i] = normalize(vlerp(clipPole_[i], d, K.pushW * smoothT(K.pushPh, 0.38, 0.55) * (1 - smoothT(K.pushPh, 0.88, 1)) * gq));
      }
    }
  }
  // (a jump's arms, for the clip's: loaded low and back while it charges, driven up and forward with the pop, then the
  // fists wide and quiet ahead of the hips, and low in front to meet the snow; the poles always trail down and back. The
  // clip swings them out level behind and then straight ahead. The 360 keeps the animator's own arms)
  if (const double ja = jw * w * (1 - K.cSpin); ja > 0.002) {
    const V3 A_LOAD(-0.1, -0.86, 0.2), A_POP(0.66, -0.2, 0.3), A_FLY(0.52, -0.5, 0.5), A_REACH(0.56, -0.58, 0.4), A_ABSORB(0.56, -0.62, 0.3);
    V3 T;
    if (in.air) T = vlerp(vlerp(A_POP, A_FLY, smoothT(K.airT, 0.12, 0.4)), A_REACH, in.prep);
    else if (K.cLand < 9) T = A_ABSORB;
    else T = vlerp(A_FLY, A_LOAD, smoothT(in.charge, 0, 0.7));
    for (int i = 0; i < 2; i++) {
      const double sd = i == 0 ? -1 : 1;
      const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hnd = b[i == 0 ? RigModel::lHand : RigModel::rHand];
      if (!K.jInit) { K.jArm[i] = T; K.jArmV[i] = V3(0); }
      const double om = in.air && K.airT < 0.2 ? 17 : 12, hh = std::min(h, 0.04);
      K.jArmV[i] += ((T - K.jArm[i]) * (om * om) - K.jArmV[i] * (1.7 * om)) * hh;
      K.jArm[i] += K.jArmV[i] * hh;
      const V3 a = K.jArm[i];
      const double wob = in.air ? 0.03 * std::sin(K.t * 5 + i * 2.2) : 0;
      const V3 sh = wpos(arm), tgt = sh + in.sf * (a.x * R.armLen) + UP * ((a.y + wob) * R.armLen) + in.sr * (sd * a.z * R.armLen);
      const Q hq = wquat(hnd);
      solveTwoBone(arm, fore, hnd, vlerp(wpos(hnd), tgt, ja), normalize(in.sr * (sd * 0.6) + UP * (-0.8) + in.sf * (-0.35)));
      setWorldQuat(hnd, hq);
      aimHand(i, in.sf + in.sr * (-sd * 0.35) + UP * (-0.2), in.sr * (-sd));
      setWorldQuat(hnd, three::slerp(hq, wquat(hnd), ja));
      clipPole_[i] = normalize(vlerp(clipPole_[i], normalize(in.sf * (-0.8) + UP * (-0.62) + in.sr * (sd * 0.24)), ja));
      mvPoleW_[i] *= 1 - ja;
    }
    K.jInit = true;
  } else K.jInit = false;
  // (the tuck: the clip's arms hang to the boots; the fists come up ahead of the knees, the elbows in, the poles back
  // under the arms)
  if (const double tk = clamp(in.tuck, 0, 1) * w; tk > 0.01) for (int i = 0; i < 2; i++) {
    const double sd = i == 0 ? -1 : 1;
    const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hnd = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    const Q hq = wquat(hnd);
    const V3 tgt = wpos(arm) + in.sf * (R.armLen * 0.62) + UP * (-R.armLen * 0.5) + in.sr * (-sd * 0.05);
    solveTwoBone(arm, fore, hnd, vlerp(wpos(hnd), tgt, tk), normalize(UP * (-0.8) + in.sr * (sd * 0.35) + in.sf * (-0.3)));
    setWorldQuat(hnd, hq);
    clipPole_[i] = normalize(vlerp(clipPole_[i], normalize(in.sf * (-1.0) + UP * 0.22 + in.sr * (sd * 0.1)), tk));
  }
  // the legs again from the moved hips: the knees where the clip points them
  for (int i = 0; i < 2; i++) {
    const int up = ups[i], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    V3 pole = vlerp(in.pole[i], applyAxisAngle(applyQ(toWorld(P.knee[i]), axisAngle(in.sr, -std::asin(clamp(in.nf, -0.6, 0.6)) * 0.5)), in.sf, dLean), w);
    if (lengthSq(pole) < 1e-8) pole = in.pole[i];
    solveTwoBone(up, leg, foot, ankle[i], normalize(pole));
    setWorldQuat(foot, mul(skiQ_[i], R.footRest[i]));
  }
}

} // namespace sl
