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
  // ---- the carve by its lean: in on the way down into the turn, out on the way up
  // (the animator's carve is a racer's: at its deepest the seat is down at the boots and the fists are on the snow.
  // Skied that deep at every speed it reads as a squat, so only so much of it is used: more the faster the run)
  const double u = clamp(std::fabs(in.inc), 0, 1) * (0.55 + 0.3 * smoothT(in.spd, 9, 27));
  const int side = in.inc > 0 ? 1 : 0;   // (lean > 0: to the right)
  const double du = h > 1e-5 ? (u - K.cu) / h : 0;
  K.cu = u;
  K.cOut += ((du < -0.2 ? 1 : 0) - K.cOut) * ek(h, 6);
  F P;
  C.sampleTurn(side, u, K.cOut * smoothT(u, 0.03, 0.3), P);
  // (quiet arms: deep in his carve the animator's inside fist is down on the snow with its pole up in the air and the
  // outside arm reaches out ahead. The arms and the fists stay nearer his stance: only so much of the carve reaches them)
  {
    static const double af = std::getenv("SKI_LEGACY_ARMF") ? std::atof(std::getenv("SKI_LEGACY_ARMF")) : 1.0;   // (the animator's own arms, whole)
    F A;
    C.sampleTurn(side, u * af, 0, A);   // (and none of his reach coming out of the turn)
    for (int k : {RigModel::lArm, RigModel::lFore, RigModel::lHand, RigModel::rArm, RigModel::rFore, RigModel::rHand}) P.d[k] = A.d[k];
  }
  // (a skier, not a machine: the legs lead the turn and the trunk, the head and the arms follow a moment later and
  // lean less: a quiet upper body over working legs. One pose for the whole body off one number read as a robot)
  {
    if (K.cW < 0) K.cIncUp = in.inc;
    K.cIncUp += (in.inc - K.cIncUp) * ek(h, 3.6);
    const double uu = clamp(std::fabs(K.cIncUp), 0, 1) * (0.55 + 0.3 * smoothT(in.spd, 9, 27)) * 0.8;
    F U;
    C.sampleTurn(K.cIncUp > 0 ? 1 : 0, uu, 0, U);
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
  const double landEnv = K.cLand < 9 ? K.cLandW * (1 - smoothT(K.cLand, 0.35, J_END - J_TOUCH)) : 0;
  const double jw = std::max({in.aw, smoothT(in.charge, 0, 0.12), landEnv});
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
    const double r = glm::length(P.hip) / std::max(0.3, C.leg), fl = 0.82;
    if (r > 1e-3 && r < fl && gw > 0) P.hip *= 1 + ((fl - (fl - r) * 0.4) / r - 1) * gw;
    const V3 up = applyQ(V3(0, 1, 0), P.d[RigModel::spine2]);
    sit = 0.75 * std::max(0.0, std::atan2(up.z, up.y) - 0.45) * gw;
  }
  // (the slope under the skis: the body stays square to it, as poseSki's flex does)
  const Q pre = mul(axisAngle(in.sr, sit - std::asin(clamp(in.nf, -0.6, 0.6)) * 0.5), yawQ);
  auto toWorld = [&](const V3& v) { return in.sf * v.z + UP * v.y - in.sr * v.x; };
  auto clipQ = [&](int k) { return qnormalize(mul(pre, mul(P.d[k], R.skiBase[k]))); };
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
  const double sc = R.legLen / std::max(0.3, C.leg);
  const V3 off = toWorld(P.hip) * sc;
  V3 want = (ankle[0] + ankle[1]) * 0.5 + off + in.sf * (off.y * in.nf * 0.72) + UP * K.o;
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
    pw[i] = pl.t < 0.55 && !pl.rel && !in.air ? smoothT(pl.t, 0, 0.1) * (1 - smoothT(pl.t, 0.36, 0.55)) : 0;
  }
  for (int k : upper) {
    const int side = k == RigModel::lArm || k == RigModel::lFore ? 0 : k == RigModel::rArm || k == RigModel::rFore ? 1 : -1;
    setWorldQuat(b[k], three::slerp(was[k], clipQ(k), side < 0 ? w : w * (1 - 0.9 * pw[side])));
  }
  for (int i = 0; i < 2; i++) {
    const int k = i == 0 ? RigModel::lHand : RigModel::rHand;
    clipPole_[i] = applyQ(V3(0, 0, -1), mul(pre, P.d[k]));   // (the tip leaves the fist on the little finger's side)
    if (R.hand[i].ok) {
      aimHand(i, applyQ(C.refDir[k], mul(pre, P.d[k])), applyQ(C.refNrm[k], mul(pre, P.d[k])));
      setWorldQuat(b[k], three::slerp(was[k], wquat(b[k]), w * (1 - 0.9 * pw[i])));
    } else setWorldQuat(b[k], three::slerp(was[k], clipQ(k), w * (1 - 0.9 * pw[i])));
  }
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
    V3 pole = vlerp(in.pole[i], applyQ(toWorld(P.knee[i]), axisAngle(in.sr, -std::asin(clamp(in.nf, -0.6, 0.6)) * 0.5)), w);
    if (lengthSq(pole) < 1e-8) pole = in.pole[i];
    solveTwoBone(up, leg, foot, ankle[i], normalize(pole));
    setWorldQuat(foot, mul(skiQ_[i], R.footRest[i]));
  }
}

} // namespace sl
