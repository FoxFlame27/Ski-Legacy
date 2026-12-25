// The police officer's body (see officer_pose.h). Everything is worked out in one frame: the world while he is on his
// feet, the car's own while he sits in it or gets in and out (the car stands on y 0 there); the root goes to the world
// last. "right" is the figure's right, i = 0 his left side, i = 1 his right.
#include "player/officer_pose.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace three;

namespace {
const V3 X_AXIS(1, 0, 0);
// the driver's place in the patrol car (car1 measured: the cushion, the backrest, the steering wheel, the footwell)
const V3 SEAT_HIP(0.385, 0.600, 0.120), SILL_HIP(0.640, 0.620, 0.230), WHEEL_C(0.366, 0.957, 0.540);
constexpr double WHEEL_R = 0.185, WHEEL_TILT = 0.38, FLOOR_Y = 0.366;
constexpr double STANCE = 0.115;   // (the feet's half distance as poseFootClassic stands)

double wrap(double a) { return wrapPi(a); }
/// up and down again between a, b and c
double bump(double x, double a, double b, double c) { return smoothT(x, a, b) * (1 - smoothT(x, b, c)); }
V3 nlerp(const V3& a, const V3& b, double k) {
  const V3 m = a + (b - a) * k;
  return lengthSq(m) > 1e-6 ? normalize(m) : b;
}
} // namespace

void OfficerPose::init(const std::shared_ptr<RigModel>& model, Ground g) {
  // (his own copy without the skiers' clips: those bring the skiers' small gestures with them, goggles and all)
  auto m = std::make_shared<RigModel>(*model);
  m->ski = nullptr;
  M_ = m;
  ground_ = std::move(g);
  rig_.init(M_, nullptr, false, false, [this](double x, double z, double y) { return ground(x, z, y); });
  const Model& md = *M_->body;
  const size_t n = md.nodes.size();
  t_.assign(n, V3(0)); s_.assign(n, V3(1)); r_.assign(n, Q(1, 0, 0, 0)); W_.assign(n, M4(1)); dirty_.assign(n, 1);
  for (size_t i = 0; i < n; i++) { const Node& nd = md.nodes[i]; t_[i] = V3(nd.t); s_[i] = V3(nd.s); r_[i] = Q(nd.r.w, nd.r.x, nd.r.y, nd.r.z); }
  rootM_ = M4(1);
  headRest_ = wquat(M_->b[B::head]);
  fresh_ = true;
}

// ------------------------------------------------------------------- the skeleton
const OfficerPose::M4& OfficerPose::W(int i) const {
  const size_t k = size_t(i);
  if (dirty_[k]) {
    const int p = M_->body->nodes[k].parent;
    W_[k] = (p >= 0 ? W(p) : rootM_) * compose(t_[k], r_[k], s_[k]);
    dirty_[k] = 0;
  }
  return W_[k];
}
void OfficerPose::setWorldQuat(int i, const Q& q) {
  const int p = M_->body->nodes[size_t(i)].parent;
  setR(i, mul(conj(p >= 0 ? wquat(p) : rootQ_), q));
}
void OfficerPose::rotateWorld(int i, const V3& axis, double angle) {
  if (i < 0 || std::fabs(angle) < 1e-9) return;
  setWorldQuat(i, mul(axisAngle(axis, angle), wquat(i)));
}
void OfficerPose::setWorldPos(int i, const V3& p) {
  const int q = M_->body->nodes[size_t(i)].parent;
  t_[size_t(i)] = mulPoint(glm::inverse(q >= 0 ? W(q) : rootM_), p);
  touch(i);
}
void OfficerPose::aimBone(int i, const V3& from, const V3& to, const V3& pivot) {
  const V3 u = normalize(from - pivot), w = normalize(to - pivot);
  if (lengthSq(u) < 1e-8 || lengthSq(w) < 1e-8) return;
  setWorldQuat(i, mul(fromUnitVectors(u, w), wquat(i)));
}
void OfficerPose::twoBone(int a, int b, int c, const V3& target, const V3& pole) {
  const V3 pa = wpos(a), pb = wpos(b), pc = wpos(c);
  const double lab = glm::distance(pa, pb), lbc = glm::distance(pb, pc);
  V3 dir = target - pa;
  const double d = three::clamp(glm::length(dir), std::fabs(lab - lbc) + 1e-3, (lab + lbc) * 0.9992);
  dir = normalize(dir);
  const double ca = three::clamp((lab * lab + d * d - lbc * lbc) / (2 * lab * d), -1, 1), sa = std::sqrt(1 - ca * ca);
  V3 pp = pole + dir * (-glm::dot(pole, dir));
  if (lengthSq(pp) < 1e-8) pp = V3(0, 0, 1) + dir * (-dir.z);
  pp = normalize(pp);
  aimBone(a, pb, pa + dir * (lab * ca) + pp * (lab * sa), pa);
  aimBone(b, wpos(c), pa + dir * d, wpos(b));
}
void OfficerPose::aimHand(int i, const V3& dir, const V3& palm) {
  const RigModel::Hand& hg = M_->hand[i];
  if (!hg.ok) return;
  const int h = M_->b[i == 0 ? B::lHand : B::rHand];
  Q q = wquat(h);
  const V3 d = normalize(dir);
  q = mul(fromUnitVectors(applyQ(hg.dir, q), d), q);
  const V3 n = applyQ(hg.normal, q), pn = normalize(n + d * (-glm::dot(n, d))), pt = normalize(palm + d * (-glm::dot(palm, d)));
  if (lengthSq(pn) > 1e-6 && lengthSq(pt) > 1e-6) q = mul(axisAngle(d, std::atan2(glm::dot(glm::cross(pn, pt), d), glm::dot(pn, pt))), q);
  setWorldQuat(h, q);
}

// ------------------------------------------------------------------- the car: out and in
OfficerPose::CarKey OfficerPose::carKey(const OfficerDo& d) const {
  CarKey K;
  const double t = d.carT, ah = M_->ankleH, ff = M_->footFwd;
  const V3 inL(0.470, FLOOR_Y + ah, 0.790), inR(0.300, FLOOR_Y + ah, 0.830);
  K.hips = SEAT_HIP;
  K.footPitch[0] = K.footPitch[1] = 0.42;
  if (d.carMode == OfficerDo::Sit) {
    K.root = V3(SEAT_HIP.x, 0, SEAT_HIP.z);
    K.lean = 0.24; K.seated = 1;
    K.foot[0] = inL; K.foot[1] = inR;
    return K;
  }
  if (d.carMode == OfficerDo::Out) {
    // the door, a quarter turn on the seat, the left leg out, the right after it; forward out from under the roof, up
    K.root = outAt();
    K.heading = smoothT(t, 0.42, 1.20) * PI / 2;
    K.hips = vlerp(SEAT_HIP, SILL_HIP, smoothT(t, 0.65, 1.30));
    K.hipsXZ = smoothT(t, 1.10, 1.90); K.hipsY = smoothT(t, 1.32, 2.10);
    K.lean = 0.24 * (1 - smoothT(t, 0.35, 0.95)) - 0.82 * bump(t, 0.80, 1.42, 2.20);
    K.seated = 1 - smoothT(t, 1.30, 2.0);
    // (standing he faces +x: his left foot toward the back of the car, his right toward the front)
    const V3 outL(K.root.x + ff, ah, K.root.z - STANCE), outR(K.root.x + ff, ah, K.root.z + STANCE);
    const double kl = smoothT(t, 0.50, 1.02), kr = smoothT(t, 0.82, 1.36);
    K.foot[0] = vlerp(inL, outL, kl) + UP * (0.17 * std::sin(PI * kl));
    K.foot[1] = vlerp(inR, outR, kr) + UP * (0.18 * std::sin(PI * kr));
    K.footYaw[0] = (PI / 2 + 0.10) * kl; K.footYaw[1] = (PI / 2 - 0.10) * kr;
    K.footPitch[0] = 0.42 * (1 - kl) - 0.25 * std::sin(PI * kl); K.footPitch[1] = 0.42 * (1 - kr) - 0.25 * std::sin(PI * kr);
    return K;
  }
  // in: the right leg over the sill, down onto the seat with the head under the roof, the left leg after
  K.root = inAt();
  K.hipsXZ = 1 - smoothT(t, 0.42, 1.24); K.hipsY = 1 - smoothT(t, 0.55, 1.36);
  K.lean = 0.24 * smoothT(t, 1.25, 1.95) - 0.52 * bump(t, 0.32, 0.95, 1.55);
  K.side = 0.34 * bump(t, 0.38, 0.92, 1.46);
  K.seated = smoothT(t, 0.45, 1.30);
  const V3 stL(K.root.x + STANCE, ah, K.root.z + ff), stR(K.root.x - STANCE, ah, K.root.z + ff);
  const double kr = smoothT(t, 0.12, 0.72), kl = smoothT(t, 1.08, 1.68);
  K.foot[0] = vlerp(stL, inL, kl) + UP * (0.19 * std::sin(PI * kl));
  K.foot[1] = vlerp(stR, inR, kr) + UP * (0.24 * std::sin(PI * kr));
  K.footYaw[0] = 0.10 * (1 - kl); K.footYaw[1] = -0.10 * (1 - kr);
  K.footPitch[0] = 0.42 * kl - 0.2 * std::sin(PI * kl); K.footPitch[1] = 0.42 * kr - 0.2 * std::sin(PI * kr);
  return K;
}

// from one frame to the other: where the feet stood goes along
void OfficerPose::rebase(const M4& now) {
  const M4 k = glm::inverse(now) * frame_;
  const V3 f = V3(k * glm::dvec4(0, 0, 1, 0));
  const double turn = std::atan2(f.x, f.z);
  for (Foot& F : foot_) {
    F.p = mulPoint(k, F.p); F.from = mulPoint(k, F.from); F.out = mulPoint(k, F.out);
    F.yaw = wrap(F.yaw + turn); F.fromYaw = wrap(F.fromYaw + turn); F.outYaw = wrap(F.outYaw + turn);
    F.off = V3(0); F.offYaw = 0;
  }
}

// ------------------------------------------------------------------- the frame
void OfficerPose::update(double dt, const OfficerDo& d) {
  if (!M_) return;
  dt = three::clamp(dt, 1e-4, 0.25);
  t_s_ += dt;
  const bool car = d.carMode != OfficerDo::None;
  const M4 F = car ? M4(d.car) : M4(1);
  const bool flip = car != inCar_ && !fresh_;
  if (flip) rebase(F);
  frame_ = F;
  inCar_ = car;
  if (fresh_) {
    rig_.snapPose();
    for (Foot& f : foot_) f = Foot{};
    for (Arm& a : arm_) a = Arm{};
    lookW_ = gy_ = gp_ = gyV_ = gpV_ = 0; bend_ = 0; drop_ = 0;
    resP_ = V3(0); resQ_ = Q(1, 0, 0, 0);
  }

  // ---- the gait
  V3 root = d.pos;
  double head = d.heading;
  if (car) { const CarKey K = carKey(d); root = K.root; head = K.heading; }
  RigState st;
  st.mode = !car && d.speed > 0.05 ? RigMode::Walk : RigMode::Idle;
  st.heading = head;
  st.speed = car ? 0 : std::max(0.0, d.speed);
  rig_.rootPos = root;
  rig_.update(dt, st);
  for (size_t i = 0; i < t_.size(); i++) { t_[i] = rig_.localT(int(i)); r_[i] = rig_.localR(int(i)); s_[i] = rig_.localScale(int(i)); }
  rootP_ = rig_.rootPos; rootQ_ = yaw(head);
  rootM_ = compose(rootP_, rootQ_, V3(1));
  std::fill(dirty_.begin(), dirty_.end(), uint8_t(1));

  bend_ += (d.bend - bend_) * ek(dt, 4.5);
  feet(dt, d, head);
  gaze(dt, d, head);
  arms(dt, d, head);

  // ---- to the world; what is left of the step between the two frames runs out in a moment
  const Q fq = car ? decomposeQ(F) : Q(1, 0, 0, 0);
  const V3 p = mulPoint(F, rootP_);
  const Q q = mul(fq, rootQ_);
  if (flip) { resP_ = outP_ - p; if (glm::length(resP_) > 0.5) resP_ = V3(0); resQ_ = mul(outQ_, conj(q)); }
  const double k = std::exp(-dt * 7);
  outP_ = p + resP_; outQ_ = mul(resQ_, q);
  resP_ *= k; resQ_ = slerp(Q(1, 0, 0, 0), resQ_, k);
  fresh_ = false;

  const Model& md = *M_->body;
  const size_t n = md.nodes.size();
  pose_.t.resize(n); pose_.r.resize(n); pose_.s.resize(n);
  for (size_t i = 0; i < n; i++) {
    pose_.t[i] = vec3(t_[i]); pose_.s[i] = vec3(s_[i]);
    pose_.r[i] = quat(float(r_[i].w), float(r_[i].x), float(r_[i].y), float(r_[i].z));
  }
  md.finishPose(pose_);
}

// ------------------------------------------------------------------- the feet and the hips over them
void OfficerPose::feet(double dt, const OfficerDo& d, double head) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const V3 fwd(std::sin(head), 0, std::cos(head)), right = normalize(glm::cross(fwd, UP));
  const int hips = b[B::hips];
  V3 ankle[2], want[2];
  Q rest[2];
  for (int i = 0; i < 2; i++) { const int f = b[i == 0 ? B::lFoot : B::rFoot]; ankle[i] = wpos(f); rest[i] = wquat(f); }
  V3 hip = wpos(hips);
  V3 pole[2];
  bool solve = false;
  double pitchL[2] = {0, 0}, yawL[2] = {0, 0};
  double sway = 0;

  if (inCar_) {
    const CarKey K = carKey(d);
    hip = V3(lerp(K.hips.x, hip.x, K.hipsXZ), lerp(K.hips.y, hip.y, K.hipsY), lerp(K.hips.z, hip.z, K.hipsXZ));
    setWorldPos(hips, hip);
    rotateWorld(hips, right, K.lean * 0.55);
    rotateWorld(b[B::spine0], right, K.lean * 0.25);
    rotateWorld(b[B::spine1], right, K.lean * 0.20);
    rotateWorld(hips, fwd, K.side * 0.5);
    rotateWorld(b[B::spine1], fwd, K.side * 0.5);
    // (the eyes stay level)
    rotateWorld(b[B::neck], right, -K.lean * 0.55);
    rotateWorld(b[B::head], right, -K.lean * 0.25);
    setWorldPos(hips, hip);
    for (int i = 0; i < 2; i++) {
      const double side = i == 0 ? -1 : 1;
      want[i] = K.foot[i];
      const V3 ff(std::sin(K.footYaw[i]), 0, std::cos(K.footYaw[i]));
      pole[i] = normalize(ff * lerp(1.0, 0.55, K.seated) + UP * (0.9 * K.seated) + right * (side * 0.10));
      setWorldQuat(b[i == 0 ? B::lFoot : B::rFoot], mul(mul(axisAngle(UP, K.footYaw[i]), axisAngle(X_AXIS, -K.footPitch[i])), R.footRest[i]));
      rest[i] = wquat(b[i == 0 ? B::lFoot : B::rFoot]);
      foot_[i].p = foot_[i].out = V3(want[i].x, 0, want[i].z);
      foot_[i].yaw = foot_[i].outYaw = K.footYaw[i];
      foot_[i].plant = true; foot_[i].step = false; foot_[i].off = V3(0); foot_[i].offYaw = 0; foot_[i].lift = 0;
    }
    solve = true;
  } else {
    // where the gait has them: walking it is right as it is; standing, the soles stay where they were set down
    const bool stand = d.speed < 0.12;
    double g[2], over[2], yawB[2];
    for (int i = 0; i < 2; i++) {
      g[i] = ground(ankle[i].x, ankle[i].z, rootP_.y + 0.4);
      over[i] = ankle[i].y - g[i];
      yawB[i] = head + (i == 0 ? 0.10 : -0.10);
    }
    const bool busy = foot_[0].step || foot_[1].step;
    int next = -1;
    double worst = 0.11;
    for (int i = 0; i < 2; i++) {
      Foot& f = foot_[i];
      const V3 B0(ankle[i].x, 0, ankle[i].z);
      if (fresh_) { f.p = B0; f.yaw = yawB[i]; f.plant = stand; }
      if (stand && !f.plant) {
        // (come to a stop: down where it is, or the step finished if it is still in the air)
        f.plant = true; f.p = V3(f.out.x, 0, f.out.z); f.yaw = f.outYaw;
        if (f.lift > 0.03) { f.step = true; f.t = 0; f.T = 0.26; f.from = f.p; f.fromYaw = f.yaw; }
      } else if (!stand && f.plant) {
        f.plant = false; f.step = false;
        f.off = V3(f.out.x - B0.x, 0, f.out.z - B0.z); f.offYaw = wrap(f.outYaw - yawB[i]);
        if (glm::length(f.off) > 0.6) f.off = V3(0);
      }
      if (!f.plant) continue;
      const double away = std::hypot(f.p.x - B0.x, f.p.z - B0.z), e = away + 0.30 * std::fabs(wrap(yawB[i] - f.yaw));
      if (away > 0.9) { f.p = B0; f.yaw = yawB[i]; f.step = false; }
      else if (!f.step && !busy && e > worst) { worst = e; next = i; }
    }
    if (next >= 0 && !(foot_[0].step || foot_[1].step)) {
      Foot& f = foot_[next];
      f.step = true; f.t = 0; f.from = f.p; f.fromYaw = f.yaw;
      f.T = three::clamp(0.25 + 0.45 * worst, 0.28, 0.44);
    }
    for (int i = 0; i < 2; i++) {
      Foot& f = foot_[i];
      const V3 B0(ankle[i].x, 0, ankle[i].z);
      double lift = 0;
      if (f.plant) {
        if (f.step) {
          f.t += dt;
          const double q = three::clamp(f.t / f.T, 0, 1), k = q * q * (3 - 2 * q);
          f.p = vlerp(f.from, B0, k);
          f.yaw = f.fromYaw + wrap(yawB[i] - f.fromYaw) * k;
          const double far = std::hypot(f.from.x - B0.x, f.from.z - B0.z);
          lift = std::sin(PI * q) * (0.035 + 0.10 * std::min(0.6, far));
          pitchL[i] = -0.30 * std::sin(PI * q) * (1 - q) * 1.6 + 0.10 * std::sin(PI * q) * q;
          sway += (i == 0 ? 1 : -1) * 0.030 * std::sin(PI * q);   // (over the other leg meanwhile)
          if (q >= 1) f.step = false;
        }
        want[i] = V3(f.p.x, ground(f.p.x, f.p.z, rootP_.y + 0.4) + over[i] + lift, f.p.z);
        yawL[i] = wrap(f.yaw - yawB[i]);
        solve = true;
      } else {
        // (setting off: the foot still off the gait's line goes over to it while it is in the air)
        const double air = over[i] - R.ankleH, r = air > 0.035 ? 12 : 1.6;
        f.off *= std::exp(-dt * r); f.offYaw *= std::exp(-dt * r);
        want[i] = ankle[i] + f.off;
        yawL[i] = f.offYaw;
        solve = solve || glm::length(f.off) > 0.002 || std::fabs(f.offYaw) > 0.004;
        f.lift = air;
      }
      if (f.plant) f.lift = lift;
      f.out = V3(want[i].x, 0, want[i].z);
      f.outYaw = wrap(yawB[i] + yawL[i]);
      pole[i] = normalize(V3(std::sin(f.outYaw), 0, std::cos(f.outYaw)) + right * ((i == 0 ? -1 : 1) * 0.08));
    }
    // stooping to a window: from the hips, the seat going back over the heels
    if (bend_ > 0.002) {
      hip = hip + fwd * (-0.13 * bend_) + UP * (-0.035 * bend_);
      rotateWorld(hips, right, -0.34 * bend_);
      rotateWorld(b[B::spine0], right, -0.16 * bend_);
      rotateWorld(b[B::spine1], right, -0.10 * bend_);
      rotateWorld(b[B::neck], right, 0.26 * bend_);
      solve = true;
    }
    sway_ += (sway - sway_) * ek(dt, 16);
    if (std::fabs(sway_) > 1e-4) { hip = hip + right * sway_; solve = true; }
    if (solve) setWorldPos(hips, hip);
  }
  if (!solve) { drop_ = 0; return; }

  // the hips come down when a foot stands further off than the leg is long
  double need = 0;
  for (int i = 0; i < 2; i++) {
    const V3 j = wpos(b[i == 0 ? B::lUp : B::rUp]), v = j - want[i];
    const double L = R.legLen * 0.997, xz = std::hypot(v.x, v.z), room = L > xz ? std::sqrt(L * L - xz * xz) : 0.05;
    if (!foot_[i].step) need = std::max(need, v.y - room);
  }
  drop_ += (three::clamp(need, 0, 0.35) - drop_) * ek(dt, need > drop_ ? 30 : 9);
  if (drop_ > 1e-4) setWorldPos(hips, hip - UP * drop_);
  for (int i = 0; i < 2; i++) {
    const int up = b[i == 0 ? B::lUp : B::rUp], leg = b[i == 0 ? B::lLeg : B::rLeg], foot = b[i == 0 ? B::lFoot : B::rFoot];
    twoBone(up, leg, foot, want[i], pole[i]);
    Q fq = mul(axisAngle(UP, yawL[i]), rest[i]);
    if (pitchL[i] != 0) fq = mul(axisAngle(right, pitchL[i]), fq);
    setWorldQuat(foot, fq);
  }
}

// ------------------------------------------------------------------- the eyes, the head after them, a little of the chest
void OfficerPose::gaze(double dt, const OfficerDo& d, double head) {
  const int* b = M_->b;
  const V3 at = wpos(b[B::head]) + UP * 0.08;
  bool on = d.hasLook;
  V3 to = on ? mulPoint(glm::inverse(frame_), d.look) : at;
  // (writing: the pad, a glance up at you now and then; the cuffs: his hands)
  if (d.hands == OfficerHands::Write) {
    glance_ -= dt;
    if (glance_ < -1.0) glance_ = 2.2 + 1.6 * rnd();
    if (glance_ > 0) { to = padC_; on = true; }
  } else if (d.hands == OfficerHands::Cuff && d.hasAt) { to = mulPoint(glm::inverse(frame_), d.at); on = true; }
  if (d.hands != OfficerHands::Write) glance_ = 1.5;
  double y = 0, p = 0;
  if (on) {
    const V3 v = to - at;
    const double xz = std::hypot(v.x, v.z);
    y = wrap(std::atan2(v.x, v.z) - head);
    // (behind him: he does not wring his neck, he turns: officer.cpp)
    y = std::fabs(y) > 2.4 ? 0 : three::clamp(y, -1.30, 1.30);
    p = three::clamp(std::atan2(v.y, std::max(0.15, xz)), -0.85, 0.5);
  }
  lookW_ += ((on ? 1 : 0) - lookW_) * ek(dt, 4);
  const int n = std::max(1, int(std::ceil(dt * 120)));
  const double h = dt / n, w0 = 8.5;
  for (int i = 0; i < n; i++) {
    gyV_ += (w0 * w0 * (y - gy_) - 1.9 * w0 * gyV_) * h; gy_ += gyV_ * h;
    gpV_ += (w0 * w0 * (p - gp_) - 1.9 * w0 * gpV_) * h; gp_ += gpV_ * h;
  }
  // speaking: small nods with the words
  const double nod = d.speak * (0.035 * std::sin(t_s_ * 6.3) * (0.5 + 0.5 * std::sin(t_s_ * 1.7)) + 0.02 * std::sin(t_s_ * 2.9));
  if (lookW_ < 0.003 && std::fabs(nod) < 1e-4) return;
  rotateWorld(b[B::spine1], UP, gy_ * 0.10 * lookW_);
  rotateWorld(b[B::spine2], UP, gy_ * 0.14 * lookW_);
  auto err = [&](double& ey, double& ep) {
    const V3 f = applyQ(V3(0, 0, 1), mul(wquat(b[B::head]), conj(headRest_)));
    ey = wrap(head + gy_ - std::atan2(f.x, f.z));
    ep = gp_ + nod - std::atan2(f.y, std::hypot(f.x, f.z));
  };
  double ey, ep;
  err(ey, ep);
  V3 r = normalize(glm::cross(V3(std::sin(head + gy_), 0, std::cos(head + gy_)), UP));
  rotateWorld(b[B::neck], UP, ey * 0.42 * lookW_);
  rotateWorld(b[B::neck], r, ep * 0.35 * lookW_);
  err(ey, ep);
  rotateWorld(b[B::head], UP, ey * lookW_);
  rotateWorld(b[B::head], r, ep * lookW_);
  // (a head turned far leans a little to that side)
  rotateWorld(b[B::head], V3(std::sin(head + gy_), 0, std::cos(head + gy_)), -0.10 * gy_ * std::fabs(gy_) * lookW_);
}

// ------------------------------------------------------------------- the arms
OfficerPose::Aim OfficerPose::belt(int i, const V3& fwd, const V3& right) const {
  const double side = i == 0 ? -1 : 1, br = std::sin(t_s_ * 1.6 + i) * 0.003;
  const V3 hc = wpos(M_->b[B::hips]), s = right * side;
  Aim a;
  a.on = true;
  a.wrist = hc + s * (M_->hipHalfW + 0.045) + fwd * 0.135 + UP * (0.075 + br);
  a.dir = normalize(-s * 0.55 - UP * 0.75 + fwd * 0.12);
  a.palm = normalize(-fwd * 0.75 - s * 0.55);
  a.pole = normalize(s * 0.95 - fwd * 0.75 - UP * 0.15);
  a.k = 60;
  return a;
}

void OfficerPose::aimsFor(const OfficerDo& d, double dt, const V3& fwd, const V3& right, Aim out[2]) {
  const int* b = M_->b;
  const double L = M_->armLen / 0.55, t = t_s_;   // (the reaches below are for an arm of 0.55 m)
  const V3 sh[2] = {wpos(b[B::lArm]), wpos(b[B::rArm])};
  const V3 chest = (sh[0] + sh[1]) * 0.5;
  const V3 at = d.hasAt ? mulPoint(glm::inverse(frame_), d.at) : chest + fwd * (0.45 * L);
  auto side = [&](int i) { return right * (i == 0 ? -1.0 : 1.0); };

  if (inCar_) {
    // at the wheel, ten to two, turning with it; the door's handle and its frame on the way out and in
    const double turn = three::clamp(d.steer * 3, -1.75, 1.75), ca = std::cos(WHEEL_TILT), sa = std::sin(WHEEL_TILT), T = d.carT;
    const V3 A(0, -sa, ca), U(0, ca, sa);
    auto wheel = [&](int i) {
      const double phi = (i == 0 ? 1 : -1) * 1.05 + turn;
      const V3 rad = V3(std::sin(phi), 0, 0) + U * std::cos(phi);
      Aim a;
      a.on = true; a.wrist = WHEEL_C + rad * (WHEEL_R + 0.03) + A * (-0.075);
      a.dir = normalize(A * 0.8 + rad * (-0.45)); a.palm = normalize(rad * (-0.75) + A * 0.35);
      a.pole = normalize(V3(i == 0 ? 0.7 : -0.7, -1, -0.3)); a.k = 130;
      return a;
    };
    auto hold = [&](const V3& p, const V3& dir, const V3& palm, const V3& pole) {
      Aim a;
      a.on = true; a.wrist = p; a.dir = normalize(dir); a.palm = normalize(palm); a.pole = normalize(pole); a.k = 80;
      return a;
    };
    const V3 handle(0.70, 0.86, 0.52), frameTop(1.24, 1.00, 0.80), pillar(0.70, 1.02, -0.02);
    if (d.carMode == OfficerDo::Sit) { out[0] = wheel(0); out[1] = wheel(1); }
    else if (d.carMode == OfficerDo::Out) {
      if (T < 0.60) out[0] = hold(handle, V3(0.75, -0.1, 0.5), V3(0.3, -0.2, 1), V3(0.4, -1, -0.4));
      else if (T < 1.55) out[0] = hold(pillar, V3(0.3, 0.5, -0.8), V3(-0.4, 0, -0.9), V3(0.5, -0.8, 0.2));
      if (T < 0.75) out[1] = wheel(1);
      else if (T < 1.75) out[1] = hold(frameTop, V3(0.5, -0.1, 0.7), V3(0, -1, 0.1), V3(0.2, -0.9, -0.3));
    } else {
      if (T < 1.05) out[0] = hold(V3(1.36, 1.02, 0.72), V3(0.6, -0.15, 0.6), V3(0, -1, 0.1), V3(0.7, -0.8, -0.2));
      else if (T < 2.10) out[0] = hold(V3(lerp(1.02, 0.72, smoothT(T, 1.62, 2.10)), 0.84, lerp(0.78, 0.54, smoothT(T, 1.62, 2.10))), V3(0.8, -0.1, 0.4), V3(0.3, -0.2, 1), V3(0.4, -1, -0.4));
      else out[0] = wheel(0);
      if (T > 0.40) out[1] = wheel(1);
    }
    return;
  }

  switch (d.hands) {
    case OfficerHands::Free: break;
    case OfficerHands::Belt: out[0] = belt(0, fwd, right); out[1] = belt(1, fwd, right); break;
    case OfficerHands::Stop: {
      // the flat of the hand straight at you; it goes in with weight and then stands
      const double push = 0.05 * std::exp(-actT_ * 3.2) * std::cos(actT_ * 11);
      Aim& a = out[1];
      a.on = true; a.k = 120;
      a.wrist = sh[1] + fwd * (0.44 * L + push) + UP * (0.10 * L) + right * (0.02 * L);
      a.dir = normalize(UP * 0.96 - fwd * 0.14 + right * 0.05); a.palm = fwd;
      a.pole = normalize(right * 0.6 - UP * 0.9 + fwd * 0.1);
      out[0] = belt(0, fwd, right);
      break;
    }
    case OfficerHands::Aside: {
      // over to the side: the forearm swings out, the palm leading, and comes back quicker than it went
      const double q = std::fmod(actT_ * 0.85, 1.0), sw = q < 0.58 ? smoothT(q, 0, 0.58) : 1 - smoothT(q, 0.58, 1);
      Aim& a = out[1];
      a.on = true; a.k = 150;
      a.wrist = sh[1] + right * ((0.16 + 0.30 * sw) * L) + fwd * ((0.36 - 0.14 * sw) * L) + UP * ((0.02 + 0.10 * std::sin(PI * sw)) * L);
      a.dir = normalize(right * (0.35 + 0.75 * sw) + fwd * (0.7 - 0.5 * sw) + UP * 0.15);
      a.palm = normalize(right * 0.8 + UP * 0.35 - fwd * 0.2 + right * (-0.9 * (q >= 0.58 ? 1.0 : 0.0)));
      a.pole = normalize(-UP + right * 0.5 - fwd * 0.2);
      out[0] = belt(0, fwd, right);
      break;
    }
    case OfficerHands::Talk: {
      // one hand says it with him: open, pointing down the road, a small beat, down again; never twice the same
      talkT_ -= dt * (0.35 + 0.65 * d.speak);
      if (talkT_ <= 0) { const int k = int(rnd() * 4) % 4; talkK_ = k == talkK_ ? (k + 1) % 4 : k; talkT_ = 0.75 + 1.15 * rnd(); }
      const double beat = std::sin(t * 7.1) * 0.012 * d.speak;
      Aim& a = out[1];
      a.on = true; a.k = 42;
      a.pole = normalize(-UP + right * 0.55 - fwd * 0.35);
      if (d.speak < 0.15 || talkK_ == 3) a = belt(1, fwd, right);
      else if (talkK_ == 0) { a.wrist = sh[1] + fwd * (0.30 * L) - UP * ((0.29 + beat) * L) + right * (0.05 * L); a.dir = normalize(fwd * 0.9 + right * 0.25 + UP * 0.1); a.palm = normalize(UP * 0.85 - right * 0.4); }
      else if (talkK_ == 1) { a.wrist = sh[1] + fwd * (0.36 * L) - UP * ((0.16 + beat) * L) + right * (0.15 * L); a.dir = normalize(fwd * 0.75 + right * 0.55 + UP * 0.12); a.palm = normalize(-right * 0.55 - UP * 0.75); }
      else { a.wrist = sh[1] + fwd * (0.29 * L) - UP * ((0.24 + 2.2 * beat) * L) - right * (0.03 * L); a.dir = normalize(fwd * 0.75 + UP * 0.45 - right * 0.2); a.palm = normalize(-right * 0.95 + UP * 0.1); }
      out[0] = belt(0, fwd, right);
      break;
    }
    case OfficerHands::Write: case OfficerHands::Give: {
      // the pad lies in the left hand before the chest; the pen runs along the lines
      const bool give = d.hands == OfficerHands::Give;
      padC_ = chest + fwd * (give ? 0.24 : 0.29) * L - UP * ((give ? 0.30 : 0.22) * L) - right * (0.03 * L);
      padN_ = normalize(UP * 0.84 - fwd * 0.52);
      padX_ = normalize(right + padN_ * (-glm::dot(right, padN_)));
      const V3 up = glm::cross(padN_, padX_);
      Aim& l = out[0];
      l.on = true; l.k = 80;
      l.dir = normalize(right * 0.62 + fwd * 0.55 + UP * 0.12); l.palm = padN_;
      l.wrist = padC_ - l.dir * 0.085 - padN_ * 0.022;
      l.pole = normalize(-UP - right * 0.35 - fwd * 0.3);
      Aim& r = out[1];
      r.on = true;
      if (give) {
        // the slip, held out to you
        const V3 v = at - sh[1];
        const double far = std::min(glm::length(v) - 0.06, 0.95 * M_->armLen);
        const V3 dir = normalize(v);
        r.k = 38;
        r.dir = normalize(dir + UP * 0.12 - right * 0.1); r.palm = normalize(UP * 0.55 - right * 0.8);
        r.wrist = sh[1] + dir * std::max(0.18, far - 0.09);
        r.pole = normalize(-UP + right * 0.5 - fwd * 0.2);
      } else {
        writeT_ += dt;
        const double line = writeT_ * 0.44, q = line - std::floor(line);
        const double x = q < 0.84 ? -0.040 + 0.085 * (q / 0.84) : 0.045 - 0.085 * smoothT(q, 0.84, 1.0);
        const double y = 0.045 - 0.014 * double(int(std::floor(line)) % 6);
        const double pen = (q < 0.84 ? 1 : 0) * smoothT(std::sin(writeT_ * 1.9) + 0.9, 0, 0.5);
        const V3 tip = padC_ + padX_ * x + up * y;
        r.k = 170;
        r.dir = normalize(-padX_ * 0.42 + up * 0.55 - padN_ * 0.72); r.palm = normalize(-padX_ * 0.75 - padN_ * 0.55 + up * 0.1);
        r.wrist = tip - r.dir * 0.125 + padX_ * 0.018 + padN_ * 0.018 + padN_ * (q >= 0.84 ? 0.014 : 0.0);
        r.fine = (up * (std::sin(writeT_ * 31) * 0.0034) + padX_ * (std::sin(writeT_ * 23 + 1) * 0.0026)) * pen;
        r.pole = normalize(-UP + right * 0.85 - fwd * 0.25);
      }
      break;
    }
    case OfficerHands::Salute: {
      // two fingers to the peak of the cap
      const V3 hd = wpos(b[B::head]);
      Aim& a = out[1];
      a.on = true; a.k = 110;
      a.wrist = hd + right * (0.175 * L) + UP * (0.085 * L) + fwd * (0.105 * L);
      a.dir = normalize(-right * 0.62 + UP * 0.66 + fwd * 0.12); a.palm = normalize(-UP * 0.45 + fwd * 0.55 - right * 0.3);
      a.pole = normalize(right * 0.9 - UP * 0.45 + fwd * 0.25);
      break;
    }
    case OfficerHands::Radio: {
      // the set clipped on the left shoulder
      Aim& a = out[0];
      a.on = true; a.k = 85;
      a.wrist = sh[0] + right * (0.085 * L) + fwd * (0.175 * L) - UP * (0.115 * L);
      a.dir = normalize(UP * 0.85 - right * 0.25 - fwd * 0.12); a.palm = normalize(-fwd * 0.9 - UP * 0.1);
      a.pole = normalize(-UP - right * 0.45);
      break;
    }
    case OfficerHands::Reach: case OfficerHands::Hold: {
      // a hand on your shoulder, the other at your arm
      for (int i = 0; i < 2; i++) {
        const V3 goal = at + side(i) * (0.17 * L) + UP * (i == 0 ? -0.24 * L : 0.02);
        const V3 v = goal - sh[i];
        const V3 dir = normalize(v);
        Aim& a = out[i];
        a.on = true; a.k = d.hands == OfficerHands::Reach ? 60 : 75;
        a.wrist = sh[i] + dir * std::min(glm::length(v) - 0.07, 0.93 * M_->armLen);
        a.dir = normalize(dir - side(i) * 0.15 + UP * 0.1); a.palm = normalize(-side(i) * 0.55 - UP * 0.75);
        a.pole = normalize(-UP + side(i) * 0.65);
      }
      break;
    }
    case OfficerHands::Cuff: {
      // the wrists brought together behind the back: one ring, then the other, a tug to see that they hold
      const double c = actT_, work = 0.010 * std::sin(c * 8.3) + 0.007 * std::sin(c * 13.1 + 1), tug = -0.035 * bump(c, 1.55, 1.68, 1.95);
      for (int i = 0; i < 2; i++) {
        const V3 goal = at + side(i) * (0.072 + (i == 1 ? work : -0.5 * work)) + UP * (0.02 + (i == 1 ? 0.6 : -0.4) * work) + fwd * (-0.06 + tug);
        const V3 v = goal - sh[i];
        Aim& a = out[i];
        a.on = true; a.k = 110;
        a.wrist = sh[i] + normalize(v) * std::min(glm::length(v), 0.955 * M_->armLen);
        a.dir = normalize(fwd * 0.85 - side(i) * 0.4 - UP * 0.12); a.palm = normalize(-side(i) * 0.85 - UP * 0.3);
        a.pole = normalize(-UP * 0.7 + side(i) * 0.9 - fwd * 0.2);
      }
      break;
    }
    case OfficerHands::Door: {
      // one hand on the car's door
      const int i = 1;
      const V3 v = at - sh[i];
      Aim& a = out[i];
      a.on = true; a.k = 120;
      a.wrist = sh[i] + normalize(v) * std::min(glm::length(v) - 0.05, 0.96 * M_->armLen);
      a.dir = normalize(normalize(v) + UP * 0.25); a.palm = normalize(normalize(v) * 0.7 - UP * 0.5);
      a.pole = normalize(-UP + side(i) * 0.5);
      break;
    }
  }
}

void OfficerPose::arms(double dt, const OfficerDo& d, double head) {
  const int* b = M_->b;
  if (d.hands != was_) { was_ = d.hands; actT_ = 0; if (d.hands == OfficerHands::Write) writeT_ = 0; } else actT_ += dt;
  // (the chest's own facing: what he does with his hands turns with it)
  const double hd = head + gy_ * 0.2 * lookW_;
  const V3 fwd(std::sin(hd), 0, std::cos(hd)), right = normalize(glm::cross(fwd, UP));
  Aim aim[2];
  aimsFor(d, dt, fwd, right, aim);
  const bool pad = d.hands == OfficerHands::Write || d.hands == OfficerHands::Give;
  writeW_ += ((pad ? 1 : 0) - writeW_) * ek(dt, pad ? 6 : 9);
  auto to = [&](const V3& v) { return V3(glm::dot(v, right), v.y, glm::dot(v, fwd)); };
  auto from = [&](const V3& v) { return right * v.x + UP * v.y + fwd * v.z; };
  for (int i = 0; i < 2; i++) {
    Arm& A = arm_[i];
    const Aim& m = aim[i];
    const int clav = b[i == 0 ? B::lSh : B::rSh], up = b[i == 0 ? B::lArm : B::rArm], fore = b[i == 0 ? B::lFore : B::rFore], hand = b[i == 0 ? B::lHand : B::rHand];
    const double side = i == 0 ? -1 : 1;
    const V3 sh = wpos(up), wr = wpos(hand);
    const RigModel::Hand& hg = M_->hand[i];
    const Q hq = wquat(hand);
    const V3 restP = to(wr - sh), restDir = to(applyQ(hg.dir, hq)), restPalm = to(applyQ(hg.normal, hq)), restPole = to(normalize(wpos(fore) - (sh + wr) * 0.5));
    if (!A.live && !m.on) continue;
    if (!A.live) { A.live = true; A.w = 0; A.p = restP; A.v = V3(0); A.dir = restDir; A.palm = restPalm; A.pole = restPole; }
    A.w = three::clamp(A.w + (m.on ? dt / 0.30 : -dt / 0.38), 0, 1);
    if (!m.on && A.w <= 0) { A.live = false; continue; }
    const V3 goal = m.on ? to(m.wrist - sh) : restP;
    const double k = m.on ? m.k : 60, c = 2 * std::sqrt(k) * 0.92;
    const int n = std::max(1, int(std::ceil(dt * 120)));
    for (int s = 0; s < n; s++) { A.v += ((goal - A.p) * k - A.v * c) * (dt / n); A.p += A.v * (dt / n); }
    const double far = glm::length(A.p), Lm = M_->armLen * 0.985;
    if (far > Lm) A.p *= Lm / far;
    const double e = ek(dt, std::sqrt(k) * 1.15);
    A.dir = nlerp(A.dir, m.on ? to(m.dir) : restDir, e); A.palm = nlerp(A.palm, m.on ? to(m.palm) : restPalm, e); A.pole = nlerp(A.pole, m.on ? to(m.pole) : restPole, e);
    // the arm there, then as much of it as counts over the gait's own
    const Q q0[4] = {r_[size_t(clav)], r_[size_t(up)], r_[size_t(fore)], r_[size_t(hand)]};
    const double lift = three::clamp((A.p.y + 0.12) / M_->armLen, 0, 1);
    rotateWorld(clav, fwd, -side * 0.30 * lift);
    twoBone(up, fore, hand, wpos(up) + from(A.p) + m.fine * (m.on ? 1.0 : 0.0), from(A.pole));
    aimHand(i, from(A.dir), from(A.palm));
    const double w = A.w * A.w * (3 - 2 * A.w);
    if (w < 0.9999) {
      const int bn[4] = {clav, up, fore, hand};
      for (int j = 0; j < 4; j++) setR(bn[j], slerp(q0[j], r_[size_t(bn[j])], w));
    }
  }
  if (!pad && writeW_ > 0.01) return;   // (the pad goes away with the hand: pad())
}

// ------------------------------------------------------------------- what he holds
glm::dmat4 OfficerPose::hand(int i) const {
  const int h = M_->b[i == 0 ? B::lHand : B::rHand];
  const RigModel::Hand& hg = M_->hand[i];
  const Q q = wquat(h);
  const V3 y = normalize(applyQ(hg.dir, q));
  V3 z = applyQ(hg.normal, q);
  z = normalize(z + y * (-glm::dot(z, y)));
  M4 m(1);
  m[0] = glm::dvec4(glm::cross(y, z), 0); m[1] = glm::dvec4(y, 0); m[2] = glm::dvec4(z, 0);
  m[3] = glm::dvec4(wpos(h) + y * 0.085 + z * 0.022, 1);
  // (from the frame he is posed in to where he is drawn)
  return compose(outP_, outQ_, V3(1)) * glm::inverse(rootM_) * m;
}

glm::dmat4 OfficerPose::pad() const {
  const int h = M_->b[B::lHand];
  const RigModel::Hand& hg = M_->hand[0];
  const Q q = wquat(h);
  const V3 y0 = normalize(applyQ(hg.dir, q));
  V3 n = applyQ(hg.normal, q);
  n = normalize(n + y0 * (-glm::dot(n, y0)));
  const V3 rt = applyQ(V3(-1, 0, 0), rootQ_);
  V3 x = rt + n * (-glm::dot(rt, n));
  x = lengthSq(x) > 1e-6 ? normalize(x) : padX_;
  M4 m(1);
  m[0] = glm::dvec4(x, 0); m[1] = glm::dvec4(glm::cross(n, x), 0); m[2] = glm::dvec4(n, 0);
  m[3] = glm::dvec4(wpos(h) + y0 * 0.085 + n * 0.024, 1);
  return compose(outP_, outQ_, V3(1)) * glm::inverse(rootM_) * m;
}

three::V3 OfficerPose::headPos() const {
  return mulPoint(compose(outP_, outQ_, V3(1)) * glm::inverse(rootM_), wpos(M_->b[B::head]) + UP * 0.08);
}

} // namespace sl
