// The skier rig and the ragdoll (player/ragdoll): reading the joints off the posed body when a fall begins, and laying the
// skeleton over the ragdoll's points while it lasts. The limbs keep their own lengths (two-bone reach to the hands and
// feet), the trunk bends over the spine's three bones, the skull follows the neck's line.
#include "player/skier_rig.h"
#include <cmath>

namespace sl {
using namespace three;
namespace {
constexpr double SKI_LENGTH = 1.68;   // (skier_rig.cpp's)
/// a rotation taking the model's axes (-x its right, y up, z out of the chest) to these
Q frame(const V3& R, const V3& U, const V3& F) { return glm::quat_cast(glm::dmat3(-R, U, F)); }
V3 unit(const V3& a, const V3& or_) { const double l = glm::length(a); return l > 1e-6 ? a / l : or_; }
}

void SkierRig::readDoll(DollPose& o) const {
  const RigModel& R = *M_;
  const int* b = R.b;
  for (int i = 0; i < 2; i++) {
    const int foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    o.hip[i] = wpos(b[i == 0 ? RigModel::lUp : RigModel::rUp]); o.knee[i] = wpos(b[i == 0 ? RigModel::lLeg : RigModel::rLeg]); o.ankle[i] = wpos(foot);
    const Q q = mul(wquat(foot), R.footRestInv[i]);
    const V3 f = applyQ(V3(0, 0, 1), q), u = applyQ(V3(0, 1, 0), q);
    o.toe[i] = o.ankle[i] + f * 0.2;
    o.sh[i] = wpos(b[i == 0 ? RigModel::lArm : RigModel::rArm]); o.el[i] = wpos(b[i == 0 ? RigModel::lFore : RigModel::rFore]); o.hand[i] = wpos(b[i == 0 ? RigModel::lHand : RigModel::rHand]);
    o.ski[i] = hasSkis_ && skis[i].visible && !carry_;
    const V3 m = o.ankle[i] - u * (R.ankleH + 0.03);
    o.tip[i] = m + f * (SKI_LENGTH / 2); o.tail[i] = m - f * (SKI_LENGTH / 2); o.skiUp[i] = u;
  }
  o.pelvis = (o.hip[0] + o.hip[1]) * 0.5; o.chest = (o.sh[0] + o.sh[1]) * 0.5;
  const V3 hd = wpos(b[RigModel::head]);
  o.head = hd + unit(hd - o.chest, UP) * 0.10;
}

void SkierRig::poseDoll(const RigState& st) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const DollPose& p = st.dollPose;
  // ---- how the bones stand at rest, in the model's own axes
  const Q root = axisAngle(UP, rootHeading), back = glm::conjugate(root);
  static const RigModel::B TRUNK[6] = {RigModel::hips, RigModel::spine0, RigModel::spine1, RigModel::spine2, RigModel::neck, RigModel::head};
  Q rest[6];
  for (int i = 0; i < 6; i++) rest[i] = mul(back, wquat(b[TRUNK[i]]));
  const V3 hipMid = (wpos(b[RigModel::lUp]) + wpos(b[RigModel::rUp])) * 0.5, shMid = (wpos(b[RigModel::lArm]) + wpos(b[RigModel::rArm])) * 0.5;
  const V3 hipOff = applyQ(wpos(b[RigModel::hips]) - hipMid, back);
  const V3 u0 = normalize(applyQ(shMid - hipMid, back)), h0 = normalize(applyQ(wpos(b[RigModel::head]) - shMid, back));
  const V3 r0(-1, 0, 0);
  const V3 u1 = normalize(u0 - r0 * glm::dot(u0, r0));
  const Q B0i = glm::conjugate(frame(r0, u1, glm::cross(u1, r0)));
  // ---- the trunk: the pelvis across the hip joints, the chest across the shoulders, rounded when the knees are drawn up
  const V3 U = unit(p.chest - p.pelvis, UP);
  auto across = [&](const V3& a) { return unit(a - U * glm::dot(a, U), unit(glm::cross(U, V3(0.31, 0.2, 0.93)), V3(1, 0, 0))); };
  const V3 Rh = across(p.hip[1] - p.hip[0]), Rs = across(p.sh[1] - p.sh[0]);
  const V3 Fh = glm::cross(U, Rh), Fs = glm::cross(U, Rs);
  double tuck = 0;
  for (int i = 0; i < 2; i++) tuck += 0.5 * clamp(glm::dot(unit(p.knee[i] - p.hip[i], -U), Fh), 0, 1);
  const V3 Uh = normalize(U - Fh * (0.34 * tuck)), Us = normalize(U + Fs * (0.30 * tuck + 0.06));
  const Q qh = mul(frame(Rh, Uh, glm::cross(Uh, Rh)), B0i), qs = mul(frame(Rs, Us, glm::cross(Us, Rs)), B0i);
  setWorldQuat(b[RigModel::hips], mul(qh, rest[0]));
  setWorldPos(b[RigModel::hips], p.pelvis + applyQ(hipOff, qh));
  static const double PART[3] = {0.35, 0.7, 1.0};
  for (int i = 0; i < 3; i++) setWorldQuat(b[TRUNK[1 + i]], mul(three::slerp(qh, qs, PART[i]), rest[1 + i]));
  // ---- the neck and the head, towards where the skull is
  const V3 hd = unit(p.head - p.chest, U);
  const Q lean = fromUnitVectors(normalize(applyQ(h0, qs)), hd);
  setWorldQuat(b[RigModel::neck], mul(three::slerp(Q(1, 0, 0, 0), lean, 0.55), mul(qs, rest[4])));
  setWorldQuat(b[RigModel::head], mul(lean, mul(qs, rest[5])));
  // ---- legs: to the ankles, the knees where the points have them (never through the joint)
  for (int i = 0; i < 2; i++) {
    const int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    const V3 toe = unit(p.toe[i] - p.ankle[i], Fh), line = unit(p.ankle[i] - p.hip[i], -U);
    V3 k = p.knee[i] - p.hip[i];
    k = k - line * glm::dot(k, line);
    V3 f = toe - line * glm::dot(toe, line);
    if (glm::length(f) < 0.15) f = Fh - line * glm::dot(Fh, line);
    f = unit(f, Fh);
    if (glm::dot(k, f) < 0.02) k = k + f * (0.04 - glm::dot(k, f));
    solveTwoBone(up, leg, foot, p.ankle[i], normalize(k));
    V3 sh = unit(p.knee[i] - p.ankle[i], U);
    sh = unit(sh - toe * glm::dot(sh, toe), Uh);
    setWorldQuat(foot, mul(glm::quat_cast(glm::dmat3(glm::cross(sh, toe), sh, toe)), R.footRest[i]));
  }
  relaxShoulders();
  for (int i = 0; i < 2; i++) {
    const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    const double s = i == 0 ? -1 : 1;
    const V3 sh = wpos(arm), line = unit(p.hand[i] - p.sh[i], -U);
    V3 e = p.el[i] - p.sh[i];
    e = e - line * glm::dot(e, line) + (Rs * (0.5 * s) - Fs * 0.6 - U * 0.3) * 0.03;
    solveTwoBone(arm, fore, hand, sh + (p.hand[i] - p.sh[i]), unit(e - line * glm::dot(e, line), Rs * s));
    relaxHand(i, unit(p.pelvis - p.hand[i], -U), 0.18);
  }
  skiPosOk_ = false;
}
} // namespace sl
