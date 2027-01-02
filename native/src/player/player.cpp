#include "player/player.h"
#include "player/three_math.h"
#include "core/log.h"
#include "world/scenery.h"
#include "world/solid_map.h"
#include "world/world.h"
#include <cstdlib>
#include <algorithm>

namespace sl {

namespace {
// ---- ski physics tuning (SI units), player.js
const double G = 9.81;
const double MU = 0.04;
const double DRAG = (0.5 * 1.15) / 80;
const double CDA_STAND = 0.42, CDA_TUCK = 0.2, CDA_AIR = 0.38;
// (the carve, Dec 2026: a turn is the edge's, not a steering wheel's. The skis hold A_TURN of sideways pull (1.5 g, as a
// good skier's legs do) however fast: the radius is the speed squared over it, 6 m at 30 km/h, 19 m at 60, 51 m at 100;
// below 36 km/h the skis are pivoted, TURN_MAX. A held edge digs in and asks for a little more than the snow gives
// (A_GRIP): the tails wash out, a skid, which scrubs speed (SKID_MU))
const double TURN_MAX = 1.5, A_TURN = 15, STEER_TAU = 0.1, STEER_TAU_OFF = 0.07, TUCK_TURN = 0.8, SKID_TURN = 1.6;
const double A_GRIP = 15.5, CARVE_DRAG = 0.012, SKID_MU = 0.5;
const double AIR_STEER_MAX = 20 * DEG;
const double STEER_HELD = 0.3;   // A / D held this long before Space is a turn, not a pre-wound spin (s)
const double V_HOLD = 0.5, G_GO = 0.6;
const double COS_GO = std::cos(55 * DEG);
const double PUSH_A = 2.6, W_PUSH_V = 5;
const double LAUNCH_A = 6.6, LAUNCH_V = 12.5;
const double PUSH_UP0 = std::sin(7 * DEG), PUSH_UP1 = std::sin(9 * DEG);
const double CLIMB_V = 1.3, CLIMB_UP0 = std::sin(12 * DEG), CLIMB_UP1 = std::sin(17 * DEG), STEP_ROUND = 1.7;   // (from standing: up a rise in small steps, m/s; from how steep on you step round instead, rad/s)
const double BRAKE_LOW = 6, BRAKE_HIGH = 8, BRAKE_HOLD_V = 0.6;
const double STICK = 10;
const double POP_MIN = 2.8, POP_MAX = 5.2, CHARGE_TIME = 0.55, COYOTE = 0.16;
const double IMPACT_FRICTION = 0.3, IMPACT_FREE = 3.5;
const double BODY_SLIDE = 8.5, GETUP_TIME = 1.35;
const double CRASH_IMPACT = 16;
const double CRASH_HIT = 11, SURE_FALL = 9.5;   // m/s into something solid: above it you always go down
// ---- on foot
const double FOOT_SPEED = 4.2, SPRINT_K = 1.5;
const double WALK_FULL = std::tan(30 * DEG), WALK_MAX = std::tan(50 * DEG);
// ---- first person (player.js FP_*)
const double FP_PITCH = -21 * DEG;     // default look-down while skiing
const double FP_SLOPE_PITCH = 0.7;     // share of the snow's pitch the view follows (looks down a steep run)
const double FACE = 0.07;             // from the neck's axis to the eyes (m, SkierRig::eyeOffset)
const double FP_EYE_H = 1.26;          // eye over the snow in the athletic stance (m), until the rig has one
const double FP_NEAR = 0.08;
const double FP_FOV = 78;              // vertical field of view at rest (deg)...
const double FP_FOV_SPEED = 0.35;      // ...+ this per m/s over 10 m/s (up to +10.5 deg)
const double FP_LEAD = 0.13;           // the head looks this many seconds of turning ahead into a turn...
const double FP_LEAD_MAX = 0.2;        // ...at most this far (rad)
const double FP_BANK = 0.34;           // head roll per radian of body inclination...
const double FP_BANK_MAX = 16 * DEG;   // ...at most (the horizon tips as you lay a carve over: 6 degrees felt like sliding on rails)
// player.js spring(): exact critically damped step of x (velocity v) toward target at angular frequency w
void spring(double& x, double& v, double target, double w, double dt) {
  double d = x - target, e = std::exp(-w * dt), c = v + w * d;
  x = target + (d + c * dt) * e;
  v = (v - c * w * dt) * e;
}
// noise.js smoothstep(a, b, x) (either order of the edges)
double sstep(double a, double b, double x) { double t = std::min(1.0, std::max(0.0, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
// THREE.Quaternion.setFromEuler, order 'YXZ'
glm::dquat eulerYXZ(double x, double y, double z) {
  double c1 = std::cos(x / 2), c2 = std::cos(y / 2), c3 = std::cos(z / 2), s1 = std::sin(x / 2), s2 = std::sin(y / 2), s3 = std::sin(z / 2);
  return glm::dquat(c1 * c2 * c3 + s1 * s2 * s3, s1 * c2 * c3 + c1 * s2 * s3, c1 * s2 * c3 - s1 * c2 * s3, c1 * c2 * s3 - s1 * s2 * c3);
}

double rnd01() { return double(std::rand()) / RAND_MAX; }
double approachAngleDamp(double a, double b, double k) { return dampAngle(a, b, k); }
} // namespace

Player::Player(World& world, Scenery* scenery) : world_(world), scenery_(scenery) {}

const char* Player::modeName() const {
  switch (mode) { case PlayerMode::Walk: return "walk"; case PlayerMode::Ski: return air ? "air" : "ski"; case PlayerMode::Fall: return "crash"; case PlayerMode::Sit: return "ride"; }
  return "";
}

void Player::teleport(double x, double z, double h, double yHint) {
  stepInit_ = false; changeT_ = -1;
  teleportCount++;
  pos = dvec3(x, world_.groundHeight(x, z, yHint), z);
  prevPos = renderPos = pos;
  vel = dvec3(0);
  heading = h;
  camYaw_ = h + PI;
  if (mode == PlayerMode::Fall) mode = skisOn ? PlayerMode::Ski : PlayerMode::Walk;
  fall = FallState{};
  fallAir_ = false;
  doll.stop(); skiOut[0] = skiOut[1] = false;
  camPos_ = pos + dvec3(-std::sin(h) * 5, 3, -std::cos(h) * 5);
  camFocusInit_ = false; camLook_ = dvec3(0); travelYaw_ = h; camDip_ = camDipV_ = 0;
  shake_ = fovKick_ = airBlend_ = 0; fpSlope_ = 0;
  prevVelYaw_ = h;
  air = ballistic = false; flip = yawFx = yawFxV = airSteer_ = 0; charging = false; charge = 0; popT_ = 1;
  tricks.cancel();
  absorb = absorbV = 0; steer = edge = lean = skidAmt_ = skidYaw = turnRate_ = 0; wobble_ = 0; carveLoad_ = carvePop_ = 0; floatT_ = carveSkid_ = 0; gLoad_ = 1;
  crouch = 0.2; plow = 0; sideslip = 0; tuck = false;
  footAir_ = false; footJumpY = footJumpV_ = 0; footWind_ = 0; walkSlip_ = 0; steepT_ = 0; brakeStopT_ = 0;
  parked = true;
  launch_ = 0;
  normal = dvec3(world_.groundNormal(x, z, pos.y + 0.5));
}

void Player::sitOn(const dvec3& seat, const dvec3& fwd) {
  doll.stop(); skiOut[0] = skiOut[1] = false;
  mode = PlayerMode::Sit;
  vel = dvec3(0);
  air = ballistic = false; airTime = 0; charging = false; charge = 0; flip = yawFx = yawFxV = airSteer_ = 0;
  tricks.cancel();
  absorb = absorbV = 0; steer = edge = lean = 0; footAir_ = false; footJumpY = 0; footWind_ = 0;
  fall = FallState{};
  setSeat(seat, fwd);
  camFocusInit_ = false;
}
void Player::setSeat(const dvec3& seat, const dvec3& fwd) {
  // riding (a lift, x16 while Space is held): the camera was placed this frame round last frame's seat (main.js places
  // the seat before player.update; here the ride updates after the camera): it is carried along with the seat, so the
  // view stays as close to the cabin fast-forwarded as at the normal speed instead of trailing it by metres
  const dvec3 d = seat - pos;
  if (mode == PlayerMode::Sit && glm::length(d) < 60) {
    if (camFocusInit_) { camPos_ += d; camFocus_ += d; camFocusY_ += d.y; }
    else if (view == View::First && !fpCrash_) camPos_ += d;   // (your own eyes too, or they hang behind the cabin)
  }
  pos = prevPos = renderPos = seat;
  if (std::hypot(fwd.x, fwd.z) > 1e-6) heading = std::atan2(fwd.x, fwd.z);
  normal = dvec3(0, 1, 0);
}
void Player::standUp(double x, double z, double h) {
  mode = skisOn ? PlayerMode::Ski : PlayerMode::Walk;
  // (beside where you sat: getting off under a railway bridge set you down on top of the bridge)
  teleport(x, z, h, std::hypot(x - pos.x, z - pos.z) < 40 ? pos.y + 1.6 : 1e30);
}

void Player::scriptTo(const dvec3& p, double h, double speed, bool ski) {
  changeT_ = -1;
  prevPos = pos; pos = p; heading = h;
  mode = ski && skisOn ? PlayerMode::Ski : PlayerMode::Walk;
  vel = dvec3(std::sin(h), 0, std::cos(h)) * speed;
  prevVelYaw_ = h; parked = speed < 0.05;
  air = ballistic = false; airTime = 0; charging = false; charge = 0; steer = edge = lean = 0; sideslip = 0; tuck = false;
  footAir_ = false; footJumpY = footJumpV_ = 0; footWind_ = 0;   // (where it puts you is where you stand)
  normal = dvec3(world_.groundNormal(p.x, p.z, p.y + 0.5));
}

void Player::setSkisOn(bool on) {
  if (on && !hasSkis) return;
  changeT_ = -1;
  if (on && missingSki()) skisBack();
  if (on && !skisOn) { parked = true; vel = dvec3(0); }
  skisOn = on;
  if (mode == PlayerMode::Walk || mode == PlayerMode::Ski) mode = on ? PlayerMode::Ski : PlayerMode::Walk;
  events.push_back({on ? PlayerEvent::Type::SkisOn : PlayerEvent::Type::SkisOff, 0});
}

double Player::turnRateAt(double sp, bool tk, bool brake) const {
  double rate = std::min(TURN_MAX, (A_TURN * skiGrip) / std::max(sp, 1.0));   // (Phase 7: the skis' grip, player.js this.ski)
  if (tk) rate *= TUCK_TURN;
  if (brake && sp > 3) rate *= SKID_TURN;
  return rate;
}

void Player::changeSkis(bool off) {
  if (off == !skisOn || !hasSkis || missingSki()) return;
  if (!off) setSkisOn(true);
  changeOff_ = off; changeT_ = 0;
}
void Player::changeTick(double h) {
  if (changeT_ < 0) return;
  if (mode != PlayerMode::Ski || air) { changeT_ = -1; return; }   // (knocked over, taken along: the binding stays as it is)
  const double T = changeOff_ ? SKIS_OFF_T : SKIS_ON_T, was = changeT_ / T;
  changeT_ += h;
  const double now = changeT_ / T;
  for (double k : {changeOff_ ? 0.13 : 0.64, changeOff_ ? 0.395 : 0.90}) if (was < k && now >= k) events.push_back({PlayerEvent::Type::SkiClick, 0});
  prevPos = pos;
  vel = dvec3(0); parked = true; ctl_ = Ctl{}; tuck = false; charging = false; charge = 0; steer = edge = lean = 0; sideslip = 0;
  // (both bindings shut: you may go)
  if (now >= 1 || (!changeOff_ && now >= 0.91 && goNow_)) { changeT_ = -1; if (changeOff_) setSkisOn(false); }
}

// ---------------------------------------------------------------- tick
void Player::fixedUpdate(double h, const PlayerControls& c) {
  time_ += h;
  prevPos = pos;
  looseSkis(h);
  goNow_ = !c.frozen && c.front;
  if (changeT_ >= 0) { changeTick(h); if (changeT_ >= 0 || !skisOn) return; }
  if (mode == PlayerMode::Sit) return;   // (the seat is moved by the lift)
  if (mode == PlayerMode::Ski) skiTick(h, c);
  else if (mode == PlayerMode::Walk) walkTick(h, c);
  else fallTick(h);
  double sp = speed();
  if (mode == PlayerMode::Ski && !air) distance += sp * h;
  topSpeed = std::max(topSpeed, mode == PlayerMode::Ski ? sp : 0.0);
}

void Player::skiTick(double h, const PlayerControls& c) {
  bool live = !c.frozen;
  double steerIn = live ? clamp(c.steer, -1, 1) : 0;
  bool left = steerIn > 0.5, right = steerIn < -0.5;
  heldL_ = left ? heldL_ + h : 0;
  heldR_ = right ? heldR_ + h : 0;
  keys_.left = left; keys_.right = right;
  keys_.front = live && c.front; keys_.back = live && c.back; keys_.grab = live && c.grab;
  updatePop(h, c);
  if (air) {
    // A / D spin and W / S flip after a deliberate jump (a pop), Shift grabs. Keys that aren't a trick (a turn held
    // into the jump, any air off a natural bump) keep steering the skis a little, so the turn carries on after the
    // landing.
    tricks.update(h, keys_, airEnd_ - airTime);
    bool spinning = tricks.live.left || tricks.live.right;
    steerToward(spinning ? 0 : steerIn, h);
    double vh = std::hypot(vel.x, vel.z);
    airSteer_ = clamp(airSteer_ + steer * turnRateAt(vh, false, false) * h, -AIR_STEER_MAX, AIR_STEER_MAX);
    heading = airHeading_ + tricks.spin + airSteer_;
    flip = tricks.flip;
    // a whoosh for every half turn of rotation under way
    int turns = int(std::floor((std::fabs(tricks.spin) + std::fabs(tricks.flip)) / PI + 0.5));
    double rot = std::fabs(tricks.spinVel) + std::fabs(tricks.flipVel);
    if (turns > rotSnd_ && rot > 2.5) events.push_back({PlayerEvent::Type::Spin, float(clamp(rot / 8, 0.3, 1))});
    rotSnd_ = std::max(rotSnd_, turns);
  } else {
    // (the turns are the player's own: no key, no turn)
    steerToward(steerIn, h);
  }
  ctl_.steer = steer;
  ctl_.steerIn = steerIn;
  ctl_.brake = live && c.back;
  ctl_.go = live && c.front && !c.back;
  ctl_.tuck = ctl_.go;
  ctl_.move = steerIn != 0 || (live && c.front);
  skiStep(h);
}

void Player::steerToward(double target, double dt) {
  if (air || mode != PlayerMode::Ski) {
    double tau = std::fabs(target) < std::fabs(steer) || target * steer < 0 ? STEER_TAU_OFF : STEER_TAU;
    steer += (target - steer) * (1 - std::exp(-dt / tau));
    if (target == 0 && std::fabs(steer) < 1e-3) steer = 0;
    return;
  }
  // The keys are on / off; the edge is not. Setting an edge takes a moment, longer the faster the run (a quick flick at
  // 100 km/h is a twitch, not a turn); letting it go is quicker. Changing edges, the old one is let go, the skis run flat
  // and light for an instant (the float), then the new edge bites.
  const double fast = sstep(10, 30, speed());
  const bool release = std::fabs(target) < std::fabs(steer) || target * steer < 0;
  double tau = release ? 0.085 + 0.045 * fast : 0.15 + 0.13 * fast;
  if (floatT_ > 0) { floatT_ -= dt; tau *= 3.5; }
  const double was = steer;
  steer += (target - steer) * (1 - std::exp(-dt / tau));
  if (was * steer < 0 && std::fabs(was) > 1e-4) {   // (through flat: the float, after a turn that was a turn)
    steer = 0.02 * sign(target);
    if (carveLoad_ > 0.2 || std::fabs(edge) > 0.25) floatT_ = 0.07 + 0.05 * fast;
  }
  if (target == 0 && std::fabs(steer) < 1e-3) steer = 0;
}

void Player::updatePop(double h, const PlayerControls& c) {
  if (c.frozen) { charging = false; charge = 0; return; }
  bool canPop = !air || (airTime < COYOTE && !popped_);
  if (c.jumpPressed && canPop) {
    charging = true; charge = 0;
    // keys already down when the charge starts are riding inputs (tuck, brake, a turn held for a while): after the
    // pop they only count as trick keys once pressed again. A / D pressed just before Space or during the charge
    // pre-wind a spin.
    preHeld_.front = keys_.front; preHeld_.back = keys_.back; preHeld_.grab = keys_.grab;
    preHeld_.left = keys_.left && heldL_ > STEER_HELD;
    preHeld_.right = keys_.right && heldR_ > STEER_HELD;
  }
  if (!charging) return;
  charge = std::min(1.0, charge + h / CHARGE_TIME);
  if (c.jumpReleased || !c.jumpDown) {
    if (canPop && c.jumpReleased) pop(charge);
    charging = false; charge = 0;
  } else if (air && airTime >= COYOTE) { charging = false; charge = 0; }
}

void Player::pop(double ch) {
  dvec3 n = air ? lastGroundNormal_ : normal;
  double imp = POP_MIN + (POP_MAX - POP_MIN) * std::pow(ch, 0.85);
  vel += n * imp;
  parked = false;
  if (!air) { pos += n * 0.03; takeoff(true); }
  else {
    // a late pop just off a lip: a deliberate jump after all (keys held through the lip stay latched)
    tricks.arm();
    airEnd_ = airTime + predictAirLeft();
  }
  popped_ = true;
  popT_ = 0;
  fovKick_ = std::max(fovKick_, 0.4 + ch * 0.6);
  events.push_back({PlayerEvent::Type::Pop, float(ch)});
}

dvec3 Player::surfNormal(double x, double z, double h0) {
  // (Dec 30 2026) the snow you stand on, not the deck of a railway bridge 20 m overhead: with that taken for the ground,
  // its edge was an invisible cliff right across the run below (every race course under the Express stopped there)
  const double e = 0.35, up = h0 + 0.05;
  double hxp = world_.groundHeight(x + e, z, up), hxm = world_.groundHeight(x - e, z, up);
  double hzp = world_.groundHeight(x, z + e, up), hzm = world_.groundHeight(x, z - e, up);
  double ax = hxp - h0, bx = h0 - hxm, az = hzp - h0, bz = h0 - hzm;
  double ny = std::max(0.05, normal.y);
  double px = (-normal.x / ny) * e, pz = (-normal.z / ny) * e;
  double dx = std::fabs(ax - bx) > 0.045 ? (std::fabs(ax - px) < std::fabs(bx - px) ? ax : bx) / e : (ax + bx) / (2 * e);
  double dz = std::fabs(az - bz) > 0.045 ? (std::fabs(az - pz) < std::fabs(bz - pz) ? az : bz) / e : (az + bz) / (2 * e);
  return glm::normalize(dvec3(-dx, 1, -dz));
}

void Player::skiStep(double h) {
  if (ballistic) { airStep(h); return; }
  dvec3& p = pos; dvec3& v = vel; const dvec3 n = normal;
  if (hold) { v = dvec3(0); return; }
  double sp = glm::length(v);
  if (parked) {
    if (ctl_.move || sp > V_HOLD) parked = false;
    else { v = dvec3(0); return; }
  }
  const double ice = 1.0;
  bool brake = ctl_.brake;
  bool tk = ctl_.tuck && sp > W_PUSH_V - 1;
  // the edge: a held turn digs in (the turn starts gentle and tightens over about half a second); switching to the
  // other edge after a loaded carve releases it: the ski springs back, a small push along the new line
  {
    const double st = ctl_.steer;
    const bool on = std::fabs(st) > 0.3 && !brake && sp > 4;
    const double side = st > 0 ? 1 : -1;
    if (on && side != carveSide_) {
      // (the reward is for a clean, loaded carve let go in time: a skidded one gives nothing back)
      const double clean = 1 - clamp(carveSkid_ * 1.6, 0, 1);
      if (carveLoad_ > 0.45 && sp > 6 && sp < 34) { carvePop_ = 0.6 * carveLoad_ * clean; fovKick_ = std::max(fovKick_, 0.25 * carveLoad_ * clean); }
      carveSide_ = side; carveLoad_ *= 0.15;
    }
    carveLoad_ = clamp(carveLoad_ + (on ? h / 0.55 : -h / 0.3), 0.0, 1.0);
  }
  // (the turn starts gentle and tightens as the edge digs in: 0.72 of the full pull at first, 1.18 held half a second)
  heading += ctl_.steer * turnRateAt(sp, tk, brake) * (0.72 + 0.46 * carveLoad_) * h;
  double sx = std::sin(heading), sz = std::cos(heading);
  dvec3 f = glm::normalize(dvec3(sx, -(n.x * sx + n.z * sz) / std::max(0.05, n.y), sz));
  dvec3 lat = glm::cross(n, f);
  dvec3 a = dvec3(0, -G, 0) + n * (G * n.y);
  double push = 0;
  if (!brake && ctl_.go && sp < W_PUSH_V)
    push = PUSH_A * std::max(0.0, 1 - sp / W_PUSH_V) * (1 - smoothstep(PUSH_UP0, PUSH_UP1, f.y));
  // (Dec 31 2026, the user: "sometimes your skis get stuck in the snow when you crash and then stand up or do a trick or put them
  // on, it's annoying to jump to move": with the snow rising in front of the tips, a lump of it even, forward did nothing at
  // all. As a real skier does: up a little rise in small steps, the skis in a V; before a steeper one you step round until
  // they point a little downhill, and off they go)
  if (ctl_.go && !brake && launch_ <= 0 && std::fabs(ctl_.steer) < 0.15) {
    if (sp < 1.0 && f.y > CLIMB_UP0) stepRound_ = true;
    if (f.y < -0.05 || sp > 3) stepRound_ = false;
    if (stepRound_) {
      const double to = wrapPi(std::atan2(n.x, n.z) - heading);
      heading += (to < 0 ? -1.0 : 1.0) * std::min(std::fabs(to), STEP_ROUND * h);
      sx = std::sin(heading); sz = std::cos(heading);
      f = glm::normalize(dvec3(sx, -(n.x * sx + n.z * sz) / std::max(0.05, n.y), sz)); lat = glm::cross(n, f);
    }
    if (const double vf = glm::dot(v, f); vf < CLIMB_V)
      push = std::max(push, (std::max(0.0, -glm::dot(a, f)) + MU * G + std::min(2.5, (CLIMB_V - vf) * 4)) * (1 - smoothstep(CLIMB_UP0, CLIMB_UP1, f.y)));
  } else stepRound_ = false;
  if (launch_ > 0) {
    launch_ = brake ? 0 : launch_ - h;
    push = std::max(push, LAUNCH_A * std::max(0.0, 1 - sp / LAUNCH_V));
  }
  if (sp < V_HOLD) {
    double pull = glm::dot(a, f), gl = glm::length(a);
    bool downhill = pull > G_GO && pull > COS_GO * gl;
    if (!downhill && !(push > 0.3 && pull + push > 0.1)) { v = dvec3(0); brakeStop(h, brake); return; }
  }
  if (sp > 1e-4) {
    // (Phase 7) the skis' speed (player.js this.ski.speed): less glide friction and drag
    double mult = skiSpeed;
    double cda = (tk ? CDA_TUCK : CDA_STAND + std::fabs(ctl_.steer) * 0.06) / (mult * mult);
    double carve = CARVE_DRAG * sp * std::fabs(ctl_.steer) * turnRateAt(sp, tk, false) * (1 - 0.35 * carveLoad_);
    a += v * (-((MU / mult) * ice * G * n.y + DRAG * cda * sp * sp + carve) / sp);
  }
  if (push) a += f * push;
  v += a * h;
  if (carvePop_ > 0) { v += f * carvePop_; carvePop_ = 0; }
  // (what the edges hold: less on a steep face, less when the skis are light over a crest, more pressed into a dip)
  const double steep = std::sqrt(std::max(0.0, 1 - n.y * n.y));
  double grip = A_GRIP * skiGrip * (0.3 + 0.7 * std::min(1.0, ice)) * (1 - 0.22 * sstep(0.3, 0.7, steep)) * (0.5 + 0.5 * clamp(gLoad_, 0.3, 1.5));
  double vL = glm::dot(v, lat);
  v += lat * (-sign(vL) * std::min(std::fabs(vL), grip * h));
  // (what they do not hold slides: the skis point one way and travel another, and the snow they push takes the speed)
  {
    const double left = std::fabs(glm::dot(v, lat)), s1 = glm::length(v);
    const double slip = s1 > 2 ? clamp(left / s1 * 4, 0, 1) : 0;
    carveSkid_ += (slip - carveSkid_) * (1 - std::exp(-h * 10));
    if (!brake && s1 > 2 && slip > 0) v *= std::max(0.0, s1 - SKID_MU * G * n.y * slip * h) / s1;
  }
  if (brake) {
    double s1 = glm::length(v);
    if (s1 < BRAKE_HOLD_V) v = dvec3(0);
    else {
      double dec = lerp(BRAKE_LOW, BRAKE_HIGH, smoothstep(5, 11, s1)) * (0.35 + 0.65 * std::min(1.0, ice));
      v *= std::max(0.0, s1 - dec * h) / s1;
    }
  }
  v -= n * glm::dot(v, n);
  const dvec3 v0 = v;
  // (debug shots: SKI_LEGACY_VMAX=<m/s>: never faster than that, to look at slow turns on a steep piste)
  { static const double vmax = std::getenv("SKI_LEGACY_VMAX") ? std::atof(std::getenv("SKI_LEGACY_VMAX")) : 0; const double s1 = glm::length(v); if (vmax > 0 && s1 > vmax) v *= vmax / s1; }
  brakeStop(h, brake);
  p += v * h;
  followGround(h);
  // (the snow's push on the skis, in g: over 1 in a dip, under 1 over a crest)
  // (how fast the travel bends up or down, across the slope: speeding up along it is not weight)
  if (!ballistic && h > 1e-6) gLoad_ += (clamp(1 + glm::dot(vel - v0, n) / h / (G * std::max(0.3, n.y)), 0.0, 2.5) - gLoad_) * (1 - std::exp(-h * 9)); else gLoad_ += (1 - gLoad_) * (1 - std::exp(-h * 9));
  if (mode == PlayerMode::Ski && !ballistic) collide(sp, p.y, 0, h);
}

void Player::brakeStop(double h, bool brake) {
  if (brake && glm::dot(vel, vel) < 0.01) {
    brakeStopT_ += h;
    if (brakeStopT_ > 0.25) parked = true;
  } else brakeStopT_ = 0;
}

bool Player::onGroomedRun(double x, double z) const {
  CorridorHit c = world_.corridorAt(x, z);
  return c.any && c.groomed && c.d < 3;
}

void Player::followGround(double h) {
  dvec3& p = pos; dvec3& v = vel;
  double gy = world_.groundHeight(p.x, p.z, p.y + 0.05);
  double gap = p.y - gy;
  if (gap > 0 && 2 * gap > (G * normal.y + STICK) * h * h && !(gap < 0.6 && onGroomedRun(p.x, p.z))) { liftOff(h); return; }
  p.y = gy;
  normal = surfNormal(p.x, p.z, gy);
  double vn = glm::dot(v, normal), s = glm::length(v);
  v -= normal * vn;
  double t = glm::length(v);
  if (vn < -3) {
    if (t > 1e-6) v *= std::max(0.0, t - IMPACT_FRICTION * std::max(0.0, -vn - IMPACT_FREE)) / t;
    absorbImpact(-vn);
    if (-vn > CRASH_IMPACT && !onGroomedRun(p.x, p.z)) crash(rnd01() < 0.5 ? -1 : 1, FallState::Kind::Tumble, true);
  } else if (t > 1e-6) v *= s / t;
}

void Player::liftOff(double h) {
  ballistic = true;
  liftT_ = 0;
  lastGroundNormal_ = normal;
  if (pos.y - world_.groundHeight(pos.x, pos.z, pos.y) > 0.18) takeoff(false);
}

void Player::takeoff(bool isPop) {
  air = true;
  ballistic = true;
  parked = false;
  airTime = isPop ? 0 : liftT_;
  popped_ = isPop;
  if (isPop) lastGroundNormal_ = normal;
  // a revert still in progress becomes the real heading in the air
  bool sw = std::fabs(wrapPi(yawFx)) > PI / 2;
  heading += yawFx; yawFx = 0; yawFxV = 0;
  flip = 0;
  airHeading_ = heading; airSteer_ = 0;
  double vh = std::hypot(vel.x, vel.z);
  airTravel_ = vh > 0.7 ? std::atan2(vel.x, vel.z) : heading;
  rotSnd_ = 0;
  // spins and flips need a deliberate jump (the pop); keys held into the jump are riding inputs
  TrickKeys L;
  if (isPop) { L.left = preHeld_.left && keys_.left; L.right = preHeld_.right && keys_.right; L.front = preHeld_.front && keys_.front; L.back = preHeld_.back && keys_.back; L.grab = preHeld_.grab && keys_.grab; }
  else L = keys_;
  tricks.takeoff(true, isPop, isPop, L, sw);
  airEnd_ = airTime + predictAirLeft();   // (flips only start with room to land them)
}

double Player::predictAirLeft() {
  for (double t = 0.05; t <= 4; t += 0.05) {
    double y = pos.y + vel.y * t - 0.5 * G * t * t;
    if (y <= world_.groundHeight(pos.x + vel.x * t, pos.z + vel.z * t, y + 0.5)) return t;
  }
  return 4;
}

void Player::airStep(double h) {
  dvec3& p = pos; dvec3& v = vel;
  if (air) airTime += h; else liftT_ += h;
  v.y -= G * h;
  if (!air) v.y -= STICK * h;
  double sp = glm::length(v);
  v *= std::max(0.0, 1 - DRAG * (CDA_AIR / (skiSpeed * skiSpeed)) * sp * h);
  p += v * h;
  double gy = world_.groundHeight(p.x, p.z, p.y);
  if (p.y <= gy) { if (air) land(gy); else reattach(gy); return; }
  if (!air && (p.y - gy > 0.18 || liftT_ > 0.35)) takeoff(false);
  collide(sp, p.y, p.y - gy, h);
}

void Player::reattach(double gy) {
  ballistic = false;
  pos.y = gy;
  normal = surfNormal(pos.x, pos.z, gy);
  double vn = glm::dot(vel, normal), s = glm::length(vel);
  vel -= normal * vn;
  double t = glm::length(vel);
  if (vn < -3) {
    if (t > 1e-6) vel *= std::max(0.0, t - IMPACT_FRICTION * std::max(0.0, -vn - IMPACT_FREE)) / t;
    absorbImpact(-vn);
  } else if (t > 1e-6 && vn > 0) vel *= s / t;
}

void Player::land(double gy) {
  pos.y = gy;
  normal = surfNormal(pos.x, pos.z, gy);
  double impact = std::max(0.0, -glm::dot(vel, normal));
  vel -= normal * glm::dot(vel, normal);
  double vh = std::hypot(vel.x, vel.z);
  double travel = vh > 0.7 ? std::atan2(vel.x, vel.z) : heading;
  // the trick is judged on the spin (the skis' own steering in the air is not a trick error)
  double yawErr = wrapPi(airHeading_ + tricks.spin - travel);
  double spinDir = tricks.spin < 0 ? -1 : 1, flipVel = tricks.flipVel;
  TrickResult res = tricks.land(yawErr, impact, vh);
  air = false;
  ballistic = false;
  prevVelYaw_ = travel;
  if (res.landed == TrickResult::Landed::Crash) {
    reportTrick(res);
    bool byFlip = res.cause == TrickResult::Cause::Flip;
    FallState::Kind kind = byFlip ? FallState::Kind::Tumble : res.cause == TrickResult::Cause::Sideways ? FallState::Kind::Roll : impact > 16 ? FallState::Kind::Tumble : FallState::Kind::Roll;
    crash(int(sign(yawErr)) ? int(sign(yawErr)) : (rnd01() < 0.5 ? -1 : 1), kind, true, byFlip ? flip : 0, byFlip ? flipVel : 0);
    return;
  }
  // the legs and the snow absorb the impact: hard flat landings lose speed, landings that match the slope keep it;
  // sloppy landings scrub a little more
  double s = glm::length(vel);
  double ns = std::max(0.0, s - IMPACT_FRICTION * std::max(0.0, impact - IMPACT_FREE));
  double off = res.isSwitch ? PI - std::fabs(yawErr) : std::fabs(yawErr);
  ns *= 1 - 0.5 * std::pow(std::sin(off), 2);
  if (res.landed == TrickResult::Landed::Sketchy) ns *= 0.92;
  if (res.isSwitch) ns *= 0.94;   // the revert pivot
  if (s > 1e-6) vel *= ns / s;
  // the skis line up with the travel direction (plus what the player steered in the air); the body shows the landed
  // angle and pivots out of it (a switch landing reverts all the way round, continuing the spin's direction)
  heading = travel + airSteer_;
  airSteer_ = 0;
  double fx = yawErr;
  if (res.isSwitch) fx = spinDir > 0 ? (yawErr > 0 ? yawErr - TAU : yawErr) : (yawErr < 0 ? yawErr + TAU : yawErr);
  yawFx = fx; yawFxV = 0;
  flip = wrapPi(flip);   // (the residual tilt eases out)
  absorbImpact(impact);
  reportTrick(res);
}

void Player::reportTrick(const TrickResult& res) {
  if (res.name.empty()) return;
  lastTrick = res;
  events.push_back({PlayerEvent::Type::Trick, res.points > 0 ? (res.landed == TrickResult::Landed::Clean ? 1.f : 0.6f) : 0.f});
}

void Player::absorbImpact(double impact) {
  absorbV += std::min(14.0, impact * 1.3);
  camDipV_ -= std::min(5.0, impact * 0.32);
  shake_ = std::max(shake_, clamp((impact - 5) / 10, 0, 0.7));
  if (impact > 1.5) events.push_back({PlayerEvent::Type::Land, float(clamp((impact - 1.5) / 11, 0, 1))});
}

// ---------------------------------------------------------------- crashes
void Player::crash(int side, FallState::Kind kind, bool ski, double flipAngle, double pitchVel) {
  if (mode == PlayerMode::Fall) return;
  double sp = glm::length(vel), vh = std::hypot(vel.x, vel.z);
  // (Dec 31 2026, the user: "if 1 ski comes off and its your second crash you dont get taken by the helicopter": judged by what
  // was left after the tree had stopped you, hardly any crash counted. By the speed you came with)
  const double came = std::max(hasBefore_ ? std::max(sp, glm::length(before_)) : sp, metAt_);
  bool bump = ski && came < 60 / 3.6; // (player.js: a ski wipeout under 60 km/h is only the fall)
  const bool bad = mode == PlayerMode::Ski && came > 120 / 3.6;   // (a wipeout on skis above 120 km/h: badly injured)
  mode = PlayerMode::Fall;
  fallSide = side ? side : (rnd01() < 0.5 ? -1 : 1);
  fallAir_ = air || ballistic;
  air = ballistic = parked = false;
  charging = false; charge = 0;
  FallState& F = fall;
  F = FallState{};
  F.state = FallState::State::Tumble;
  F.kind = kind;
  F.pitch = wrapPi(flipAngle);
  F.axisHeading = vh > 1 ? std::atan2(vel.x, vel.z) : heading;
  if (kind == FallState::Kind::Tumble) {
    double dir = sign(pitchVel) != 0 ? sign(pitchVel) : 1;
    F.pitchVel = dir * std::max(std::fabs(pitchVel), clamp(sp * 0.42, 4, 11));
  } else if (kind == FallState::Kind::Roll) F.rollVel = fallSide * clamp(sp * 0.4, 3, 9);
  F.ball = kind == FallState::Kind::Slam ? 0.25 : 1;
  heading += yawFx;
  tricks.cancel();
  flip = yawFx = yawFxV = airSteer_ = 0;
  absorb = absorbV = 0;
  shake_ = 1;
  lastBlow_ = -1;
  if (startDoll(hasFallV_ ? fallV_ : hasBefore_ ? before_ : vel, kind, fallSide, kind == FallState::Kind::Tumble ? pitchVel : 0)) { vel = dvec3(doll.velocity()); fallAir_ = false; }
  hasBefore_ = hasFallV_ = false;
  events.push_back({bad ? PlayerEvent::Type::Reckless : bump ? PlayerEvent::Type::Bump : PlayerEvent::Type::Crash, float(clamp(came / 25, 0.2, 1))});
}

void Player::dropFrom(double y) {
  if (mode != PlayerMode::Ski || y <= pos.y) return;
  pos.y = y; prevPos = renderPos = pos;
  vel = dvec3(0, -0.5, 0);
  takeoff(false);
}

// somebody skied into you, or you into them: always a knock, and the harder the likelier you both go down
void Player::bumped(const dvec3& push, double speed) {
  vel += dvec3(push.x, 0, push.z);
  if (mode != PlayerMode::Ski || air || hitCool_ > 0) return;
  hitCool_ = 0.9;
  if (speed > 7 || (speed > 2.5 && !steadyStraight && rnd01() < 0.75 * smoothstep(2.5, 7, speed))) {
    crash(push.x * std::cos(heading) - push.z * std::sin(heading) > 0 ? 1 : -1, FallState::Kind::Slam, true);
    return;
  }
  if (speed < 0.8) return;
  absorbV += std::min(2.4, speed * 0.4);
  shake_ = std::max(shake_, std::min(0.6, 0.1 + speed / 14));
  rattle_ = std::max(rattle_, std::min(0.7, speed / 9));
  events.push_back({PlayerEvent::Type::Bump, float(clamp(0.2 + speed / 10, 0.25, 0.9))});
}

// (online) another player and you: how hard the two of you met is what counts, for the one who stood there too
void Player::met(const dvec3& push, double speed) {
  const int side = push.x * std::cos(heading) - push.z * std::sin(heading) > 0 ? 1 : -1;
  if (mode == PlayerMode::Ski) { metAt_ = std::min(speed, 119 / 3.6); bumped(push, speed); metAt_ = 0; }
  else if (mode == PlayerMode::Walk) { if (speed > 5) knockDown(side, dvec3(push.x, 1.2, push.z), speed > 14 ? 1 : 0, speed > 60 / 3.6); else vel += dvec3(push.x, 0, push.z); }
}

void Player::knockDown(int side, const dvec3& v, int kind, bool strike) {
  if (mode == PlayerMode::Fall || mode == PlayerMode::Sit) return;
  if (mode == PlayerMode::Walk && skisOn) skisOn = false;
  vel = v;
  air = true;
  crash(side, FallState::Kind(std::clamp(kind, 0, 2)), false, 0, kind == 1 ? 8 : 0);
  fallAir_ = true;
  if (!events.empty()) events.back().type = strike ? PlayerEvent::Type::Crash : PlayerEvent::Type::Bump;
}

void Player::fallTick(double dt) {
  FallState& F = fall;
  if (doll.body()) { dollTick(dt); return; }
  dvec3& v = vel; dvec3& p = pos;
  F.t += dt;
  if (fallAir_) {
    v.y -= G * dt;
    p += v * dt;
    double gy = world_.groundHeight(p.x, p.z, p.y);
    if (p.y <= gy) {
      p.y = gy;
      normal = surfNormal(p.x, p.z, gy);
      double imp = std::max(0.0, -glm::dot(v, normal));
      v -= normal * glm::dot(v, normal);
      v *= std::max(0.2, 1 - imp * 0.05);
      fallAir_ = false;
      shake_ = std::max(shake_, 0.8);
      events.push_back({PlayerEvent::Type::Land, float(clamp(imp / 10, 0.3, 1))});
    }
  } else {
    dvec3 a = dvec3(0, -G, 0) + normal * (G * normal.y);
    v += a * dt;
    double s = glm::length(v);
    double stop = F.state == FallState::State::Tumble ? BODY_SLIDE : BODY_SLIDE * 1.3;
    if (s > 1e-4) v *= std::max(0.0, s - stop * dt) / s;
    if (F.state == FallState::State::GetUp || (F.state == FallState::State::Lie && s < 1)) v *= std::exp(-dt * 6);
    v -= normal * glm::dot(v, normal);
    p += v * dt;
    double gy = world_.groundHeight(p.x, p.z, p.y + 0.3);
    p.y = gy;
    normal = surfNormal(p.x, p.z, gy);
    v -= normal * glm::dot(v, normal);
  }
  collide(0, p.y, 0, dt);
  double sp = glm::length(v);
  int side = fallSide;
  if (F.state == FallState::State::Tumble) {
    bool settled = true;
    if (F.kind == FallState::Kind::Tumble) {
      if (!F.hasPitchTarget && (std::fabs(F.pitchVel) < 3.2 || (sp < 3 && F.t > 0.5))) {
        double rest = F.pitch + (F.pitchVel * std::fabs(F.pitchVel)) / (2 * 7);
        F.pitchTarget = std::round(rest / TAU) * TAU; F.hasPitchTarget = true;
        if (sp > 5.5) { F.belly = true; F.pitchTarget = std::round((rest - PI / 2) / TAU) * TAU + PI / 2; }   // (still fast: it ends in a slide on the belly, head first)
      }
      if (!F.hasPitchTarget) {
        F.pitchVel *= std::exp(-dt * (fallAir_ ? 0.2 : 0.9));
        F.pitch += F.pitchVel * dt;
        settled = false;
      } else {
        springStep(F.pitch, F.pitchVel, F.pitchTarget, F.belly ? 7 : 5, dt);
        if (F.belly) {   // (the body rocks over the bumps; slow enough, it rolls over onto its side)
          F.axisHeading += clamp(wrapPi(std::atan2(v.x, v.z) - F.axisHeading), -1.2 * dt, 1.2 * dt);
          F.rollTarget = 0.10 * std::sin(F.t * 7.3) + 0.06 * std::sin(F.t * 12.1);
          springStep(F.roll, F.rollVel, F.rollTarget, 6, dt);
          if (sp < 2.6) { F.belly = false; F.pitchTarget -= PI / 2; }
          settled = false;
        } else if (!F.hasRollTarget) { F.rollTarget = side * PI / 2; F.hasRollTarget = true; }
        settled = std::fabs(F.pitch - F.pitchTarget) < 0.05 && std::fabs(F.pitchVel) < 0.4;
      }
    } else if (F.kind == FallState::Kind::Roll) {
      if (!F.hasRollTarget && (std::fabs(F.rollVel) < 3 || (sp < 3 && F.t > 0.5))) {
        double rest = F.roll + (F.rollVel * std::fabs(F.rollVel)) / (2 * 7);
        F.rollTarget = std::round((rest - side * PI / 2) / TAU) * TAU + side * PI / 2; F.hasRollTarget = true;
      }
      if (!F.hasRollTarget) {
        F.rollVel *= std::exp(-dt * (fallAir_ ? 0.2 : 0.9));
        F.roll += F.rollVel * dt;
        settled = false;
      }
    } else if (!F.hasRollTarget) { F.rollTarget = side * PI / 2; F.hasRollTarget = true; }
    if (F.hasRollTarget && !F.belly) {
      springStep(F.roll, F.rollVel, F.rollTarget, F.kind == FallState::Kind::Slam ? 5.5 : 5, dt);
      settled = settled && std::fabs(F.roll - F.rollTarget) < 0.06 && std::fabs(F.rollVel) < 0.5;
    }
    bool spinning = std::fabs(F.pitchVel) + std::fabs(F.rollVel) > 3 && F.kind != FallState::Kind::Slam;
    F.ball = lerp(F.ball, spinning ? 1 : 0, 1 - std::exp(-dt * (spinning ? 8 : 3)));
    if ((settled && sp < 1.5 && F.t > 0.6 && !fallAir_) || F.t > 6) {
      F.state = FallState::State::Lie; F.lieT = 0;
      F.pitch -= std::round(F.pitch / TAU) * TAU; F.pitchVel = 0;
      F.roll = F.roll - std::round((F.roll - side * PI / 2) / TAU) * TAU; F.rollVel = 0;
      if (std::fabs(F.roll - side * PI / 2) > 0.2) F.roll = side * PI / 2;
      F.rollRest = F.roll;
    }
  } else if (F.state == FallState::State::Lie) {
    F.lieT += dt;
    F.ball = lerp(F.ball, 0, 1 - std::exp(-dt * 4));
    F.pitch *= std::exp(-dt * 5);
    if ((F.lieT > 0.55 && sp < 0.6) || F.lieT > 2.5) { F.state = FallState::State::GetUp; F.getUp = 0; }
  } else if (F.state == FallState::State::GetUp) {
    F.getUp = std::min(1.0, F.getUp + dt / (F.upTime > 0 ? F.upTime : GETUP_TIME));
    F.ball = lerp(F.ball, 0, 1 - std::exp(-dt * 6));
    F.pitch *= std::exp(-dt * 6);
    F.roll = F.rollRest * (1 - smoothstep(0, 0.62, F.getUp));
    if (F.getUp >= 1) {
      if (missingSki()) { skisOn = false; events.push_back({PlayerEvent::Type::SkiMissing, 0}); }
      mode = skisOn ? PlayerMode::Ski : PlayerMode::Walk;
      vel = dvec3(0);
      air = ballistic = false; steer = edge = lean = 0;
      fall = FallState{};
      crouch = 0.45;
      parked = true;
    }
  }
}

// ---------------------------------------------------------------- walking
void Player::walkTick(double dt, const PlayerControls& c) {
  bool live = !c.frozen;
  double fw = live ? c.moveY : 0, sd = live ? c.moveX : 0;
  double yaw = view == View::First ? heading + lookYaw_ : camYaw_;
  dvec3 cf = view == View::First ? dvec3(std::sin(yaw), 0, std::cos(yaw)) : dvec3(-std::sin(yaw), 0, -std::cos(yaw));
  dvec3 cr = glm::cross(cf, dvec3(0, 1, 0));
  dvec3 dir = cf * fw + cr * sd;
  walkWish_ = dvec2(dir.x, dir.z);
  dvec3& p = pos;
  double feetY = p.y - footJumpY;
  const dvec3 was = p;
  double gx = noWalls ? 0 : (world_.pisteHeight(p.x + 1, p.z) - world_.pisteHeight(p.x - 1, p.z)) / 2;   // (a room's floor is level)
  double gz = noWalls ? 0 : (world_.pisteHeight(p.x, p.z + 1) - world_.pisteHeight(p.x, p.z - 1)) / 2;
  double slope = std::hypot(gx, gz);
  double ux = slope > 1e-6 ? gx / slope : 0, uz = slope > 1e-6 ? gz / slope : 0;
  bool blocked = false;
  double dl = glm::length(dir);
  bool sprinting = live && dl > 0 && c.sprint;
  if (dl > 1e-3) {
    double mag = std::min(1.0, dl);
    dir /= dl;
    double want = std::atan2(dir.x, dir.z);
    double target = FOOT_SPEED * (sprinting ? SPRINT_K : 1) * mag;
    double up = dir.x * ux + dir.z * uz;
    if (up > 0 && slope > WALK_FULL) {
      double k = smoothstep(WALK_FULL, WALK_MAX, slope);
      dir.x -= ux * up * k; dir.z -= uz * up * k;
      target *= 1 - 0.4 * k * up;
      blocked = k > 0.97 && up > 0.6;
    }
    if (view != View::First) heading = approachAngleDamp(heading, want, dt * 10);
    vel = glm::mix(vel, dir * target, 1 - std::exp(-dt * 8));
  } else vel *= std::exp(-dt * 10);
  if (blocked) {
    if (steepT_ == 0) walkSlip_ = 0.55;
    steepT_ += dt; steepOkT_ = 0;
    if (steepT_ > 0.3 && !steepWarned_) { steepWarned_ = true; events.push_back({PlayerEvent::Type::TooSteep, 0}); }
  } else {
    steepT_ = 0;
    steepOkT_ += dt;
    if (steepOkT_ > 4) steepWarned_ = false;
  }
  if (view == View::First) { heading += lookYaw_; lookYaw_ = 0; }
  vel.y = 0;
  p += vel * dt;
  if (walkSlip_ > 0.01) { p.x -= ux * walkSlip_ * dt; p.z -= uz * walkSlip_ * dt; walkSlip_ *= std::exp(-dt * 4); }
  else walkSlip_ = 0;
  // (player.js: Space jumps at once at 4.4 m/s. Here the knees load first, as a real jump does: a short countermovement
  // from a stand, a quicker one off a running stride, then the same take-off)
  if (live && c.jumpPressed && !footAir_ && footWind_ <= 0) {
    footWind0_ = footWind_ = lerp(0.15, 0.075, smoothstep(0.8, 3.0, std::hypot(vel.x, vel.z)));
  }
  if (footWind_ > 0 && !footAir_ && (footWind_ -= dt) <= 0) { footWind_ = 0; footJumpV_ = 4.4; footAir_ = true; }
  const double ground = world_.standHeight(p.x, p.z, feetY);
  if (footAir_) {
    footJumpY += footJumpV_ * dt;
    footJumpV_ -= 9.81 * dt;
    if (footJumpY <= 0) { footJumpY = 0; footAir_ = false; shake_ = 0.15; events.push_back({PlayerEvent::Type::Step, 1}); }
  }
  // (up a step the body rises over a few frames, not in one)
  if (solids) {
    if (!stepInit_ || std::fabs(ground - stepY_) > 0.6 || footAir_) stepY_ = ground;
    else if (ground > stepY_ + 0.03) stepY_ = std::min(ground, stepY_ + std::max(2.6, 1.6 * std::hypot(vel.x, vel.z)) * dt);
    else stepY_ = std::max(ground, stepY_ - 4.0 * dt);
    stepInit_ = true;
    p.y = stepY_ + footJumpY;
  } else p.y = ground + footJumpY;
  collide(0, p.y + 0.02, 0, dt);
  // (between two boxes, a bin beside a house, the last one tested pushed you into the other: again, and back if there is no room)
  if (double in = inBoxes(p.x, p.z, p.y + 0.02); in > 0.03) {
    collide(0, p.y + 0.02, 0, 0);
    in = inBoxes(p.x, p.z, p.y + 0.02);
    if (in > 0.03 && inBoxes(was.x, was.z, p.y + 0.02) < in) { p.x = was.x; p.z = was.z; }
  }
  wallsOnFoot(was);
  footT_ += std::hypot(vel.x, vel.z) * dt;
  if (footT_ > 1.3) { footT_ = 0; events.push_back({PlayerEvent::Type::Step, 0.5f}); }
}

// ---------------------------------------------------------------- collisions
// On foot: out of everything drawn that stands at body height (the collider boxes leave many walls out), sliding along it
void Player::wallsOnFoot(const dvec3& was) {
  if (!solids) return;
  constexpr double R = 0.36;
  dvec3& p = pos;
  double x = p.x, z = p.z;
  dvec2 n{0};
  if (!solids->push(x, z, p.y, R, false, n)) return;
  const double before = solids->dist(was.x, was.z, p.y);
  if (solids->dist(x, z, p.y) < R - 0.06) {   // (no room there: in a corner you stop; set down inside something you may walk out)
    // (nearer than that already: a step out of it is free, one deeper into it is not, or you crept in step by step)
    if (before >= R - 0.08 || (before > 0.05 && solids->dist(p.x, p.z, p.y) < before)) { x = was.x; z = was.z; } else return;
  } else if (before < 0.12 && std::hypot(x - p.x, z - p.z) > 0.25) return;
  p.x = x; p.z = z;
  const double vn = vel.x * n.x + vel.z * n.y;
  if (vn < 0) { vel.x -= n.x * vn; vel.z -= n.y * vn; }
}

// how deep the body (35 cm round) is in the deepest collider box or post
double Player::inBoxes(double x, double z, double feetY) const {
  // (Jan 2 2027, the user: "you still cant walk inside there is like an invisble barrier": the shop's own house was still a
  // solid block to this one, and every step deeper into it was taken back)
  if (!scenery_ || noWalls) return 0;
  constexpr double R = 0.35;
  const std::vector<int>* near = scenery_->hasResort() ? scenery_->collidersNear(x, z) : nullptr;
  const size_t n = scenery_->hasResort() ? (near ? near->size() : 0) : scenery_->colliders().size();
  double deep = 0;
  for (size_t ci = 0; ci < n; ci++) {
    const Collider& c = scenery_->colliders()[near ? size_t((*near)[ci]) : ci];
    if (c.top < 1e29 && feetY > c.top) continue;
    const double dx = x - c.x, dz = z - c.z;
    if (c.r >= 0) { deep = std::max(deep, c.r + R - std::hypot(dx, dz)); continue; }
    const double cs = std::cos(c.rot), sn = std::sin(c.rot);
    deep = std::max(deep, std::min(c.hw + R - std::fabs(dx * cs + dz * sn), c.hd + R - std::fabs(-dx * sn + dz * cs)));
  }
  return deep;
}

void Player::collide(double speed, double feetY, double above, double h) {
  if (!scenery_ || noWalls) return;
  dvec3& p = pos;
  const double R = 0.35;
  const std::vector<int>* near = scenery_->hasResort() ? scenery_->collidersNear(p.x, p.z) : nullptr;
  size_t n = scenery_->hasResort() ? (near ? near->size() : 0) : scenery_->colliders().size();
  auto test = [&](const Collider& c) {
    if (c.top < 1e29 ? feetY > c.top : above > 2.5) return;
    if (feetY + 1.75 < c.low) return;   // (under a ski bridge's parapet)
    double reach = (c.r >= 0 ? c.r : std::max(c.hw, c.hd)) + R;
    if (std::fabs(p.x - c.x) > reach || std::fabs(p.z - c.z) > reach) return;
    if (c.r >= 0) {
      double dx = p.x - c.x, dz = p.z - c.z, d = std::hypot(dx, dz);
      if (d < c.r + R) {
        double nx = dx / (d > 0 ? d : 1), nz = dz / (d > 0 ? d : 1);
        p.x = c.x + nx * (c.r + R); p.z = c.z + nz * (c.r + R);
        bounce(nx, nz, speed, c.soft);
      }
    } else {
      double cs = std::cos(-c.rot), sn = std::sin(-c.rot);
      double lx = (p.x - c.x) * cs - (p.z - c.z) * sn, lz = (p.x - c.x) * sn + (p.z - c.z) * cs;
      double ox = c.hw + R - std::fabs(lx), oz = c.hd + R - std::fabs(lz);
      if (ox > 0 && oz > 0) {
        double nlx = 0, nlz = 0;
        if (ox < oz) nlx = lx >= 0 ? 1 : -1; else nlz = lz >= 0 ? 1 : -1;
        double push = std::min(ox, oz);
        double c2 = std::cos(c.rot), s2 = std::sin(c.rot);
        double nx = nlx * c2 - nlz * s2, nz = nlx * s2 + nlz * c2;
        p.x += nx * push; p.z += nz * push;
        bounce(nx, nz, speed, c.soft);
      }
    }
  };
  for (size_t ci = 0; ci < n; ci++) test(scenery_->colliders()[near ? size_t((*near)[ci]) : ci]);
  for (const Collider& c : scenery_->dynamic) test(c);   // (Phase 3: vehicles)
  // rocks (player.js: vegetation.collide's rocks from BIG_ROCK up stop you, a jump clears their top; the lower ones are
  // skied over)
  if (const Rock* k = scenery_->rockAt(p.x, p.z, R, 2.6)) {
    if (!(feetY > double(k->y) + 0.75 * k->s)) {
      double dx = p.x - k->x, dz = p.z - k->z, d = std::hypot(dx, dz);
      if (d == 0) d = 1;
      p.x = k->x + dx / d * (k->r + R + 0.01); p.z = k->z + dz / d * (k->r + R + 0.01);
      bounce(dx / d, dz / d, speed, false);
    }
  }
  // (on skis) the buildings' own walls where no box stands
  if (solids && mode == PlayerMode::Ski && above < 2.5) {
    double x = p.x, z = p.z;
    dvec2 nw{0};
    if (solids->push(x, z, feetY, R, true, nw) && std::hypot(x - p.x, z - p.z) < 0.6) { p.x = x; p.z = z; bounce(nw.x, nw.y, speed, false); }
  }
  // trees: the stem stops you, always (Dec 31 2026, the user: "if you crash into the stem you actually crash not break the
  // stem"); a sapling bows under your skis and springs up again
  if (above < 2.5) {
    if (const Tree* t = scenery_->treeAt(p.x, p.z, R, false)) {
      double dx = p.x - t->x, dz = p.z - t->z, d = std::hypot(dx, dz);
      if (d == 0) d = 1;
      const double into = -(vel.x * dx + vel.z * dz) / d;
      if (mode != PlayerMode::Walk && into > 1) treeHits.push_back({*t, p, vel, true, std::hypot(vel.x, vel.z) < BOUGH_BREAK_V});
      if (t->type == 4 && t->s < 2.2f && mode != PlayerMode::Walk) vel *= std::exp(-h * 5);
      else {
        p.x = t->x + dx / d * (t->trunk + R + 0.01); p.z = t->z + dz / d * (t->trunk + R + 0.01);
        bounce(dx / d, dz / d, speed, false, true);
      }
    }
    throughBoughs(above, h);
  }
}

// The boughs of the trees you are in (every bough that is drawn, of every tree you touch). Dec 31 2026, the user: "they
// should always break only if you're going like above 50 otherwise they kinda bend and stop you". How fast you come to a
// tree decides it, once: fast, they break and cost you a little; slower they bend, hold you like a spring and let you out
// again the way you came
void Player::throughBoughs(double above, double h) {
  constexpr double R = 0.35;
  const double v = std::hypot(vel.x, vel.z);
  const bool walk = mode == PlayerMode::Walk;
  scenery_->boughsAt(pos.x, pos.z, R * 0.8, boughs_);
  brushed_.swap(brush_); brush_.clear();
  double thick = 0, hold = 0, deep = -1;
  dvec2 out(0), core(0);
  bool breaking = false;
  for (const Tree& t : boughs_) {
    if (double(t.s) < above) continue;
    const double dx = pos.x - t.x, dz = pos.z - t.z, d = std::max(1e-6, std::hypot(dx, dz)), reach = Scenery::boughReach(t);
    const double k = std::clamp((reach + R * 0.8 - d) / std::max(0.3, reach - t.crown), 0.0, 1.0);
    bool breaks = !walk && v >= BOUGH_BREAK_V;
    for (const Brush& b : brushed_) if (b.x == t.x && b.z == t.z) { breaks = b.breaks; break; }
    brush_.push_back({t.x, t.z, breaks});
    breaking |= breaks; thick = std::max(thick, k);
    treeHits.push_back({t, pos, vel, false, !breaks});
    if (breaks || scenery_->openAt(t, pos.x, pos.z)) continue;
    if (const double c = t.crown + R - d; c > deep) { deep = c; core = dvec2(dx, dz) / d; }
    if (const double q = k * std::clamp(double(t.s) / 2.5, 0.25, 1.0); q > hold) { hold = q; out = dvec2(dx, dz) / d; }
  }
  // the thick of the crown, slowly: no further. (It gives you back over a moment: you were put a metre aside in one frame)
  if (deep > 0 && (walk || v <= 2)) {
    const double in = -(vel.x * core.x + vel.z * core.y), by = std::min(deep, std::max(2.2, in * 1.25) * h);
    pos.x += core.x * by; pos.z += core.y * by;
    if (in > 0) { vel.x += core.x * in; vel.z += core.y * in; }
  }
  if (walk) { thick_ = 0; return; }
  if (hold > 0 && v > 1e-4) {
    // (going in they drag hard, along them less, and on your way out they let you go)
    const double c = -(vel.x * out.x + vel.z * out.y) / v, slow = c > 0 ? 0.25 + 0.75 * c : 0.10, fast = c > -0.6 ? 1.0 : 0.35, f = lerp(slow, fast, smoothstep(1.2, 3.5, v)) * hold;
    const double left = v * std::exp(-9.0 * f * h) - 5.0 * f * h, k = std::max(0.0, left) / v;
    vel.x *= k; vel.z *= k;
  }
  if (hold > 0) { const double vo = vel.x * out.x + vel.z * out.y; if (vo < 1.0) { const double a = std::min(1.0 - vo, 4.5 * hold * h); vel.x += out.x * a; vel.z += out.y * a; } }
  if (breaking) {   // (the tips hardly slow you, the thick of the crown a bit)
    const double k = std::exp(-0.36 * thick * thick * h);
    vel.x *= k; vel.z *= k;
  }
  if (thick > 0 && v > 2) {
    shake_ = std::max(shake_, std::min(breaking ? 0.30 : 0.14, v / 45) * thick);
    // (the first touch the hardest knock, then the boughs drum on you as long as you are among them)
    const double k = std::clamp(v / 14, 0.25, 1.0) * (0.35 + 0.65 * thick) * (breaking ? 1 : 0.6);
    rattle_ = std::max(rattle_, thick_ <= 0 ? std::min(1.0, (breaking ? 0.45 : 0.15) + k) : 0.55 * k);
  }
  thick_ = thick;
}

void Player::softBump(const dvec2& away, double depth, bool fresh, bool heard) {
  const double sp = std::hypot(vel.x, vel.z);
  if (depth > 0) {
    pos.x += away.x * depth; pos.z += away.y * depth;
    const double vn = vel.x * away.x + vel.z * away.y;
    if (vn < 0) {   // (you slide off round it, to the side you are on already)
      vel.x -= away.x * vn; vel.z -= away.y * vn;
      dvec2 side(away.y, -away.x);
      if (side.x * vel.x + side.y * vel.z < 0) side = -side;
      const double s = std::min(0.9, -vn * 0.7);
      vel.x += side.x * s; vel.z += side.y * s;
    }
  } else if (fresh) {
    const double keep = 1 - 0.14 / (1 + sp / 12);
    vel.x = vel.x * keep + away.x * std::min(1.0, sp * 0.05); vel.z = vel.z * keep + away.y * std::min(1.0, sp * 0.05);
  }
  if (!fresh || !heard || sp < 1.2) return;
  shake_ = std::max(shake_, std::min(0.22, sp / 70));
  events.push_back({PlayerEvent::Type::Bump, float(std::min(0.5, 0.12 + sp / 45))});
}

void Player::bounce(double nx, double nz, double speed, bool soft, bool stem) {
  double vn = vel.x * nx + vel.z * nz;
  const dvec3 v0 = vel;
  if (vn < 0 && soft) {
    double hard = -vn;
    vel.x -= nx * vn * 1.25; vel.z -= nz * vn * 1.25;
    vel *= std::max(0.45, 1 - hard * 0.035);
    if (mode == PlayerMode::Ski && !steadyStraight && hitCool_ <= 0 && hard > 8 && rnd01() < 0.6 * smoothstep(8, 16, hard)) {   // (fast into a net: now and then it throws you)
      hitCool_ = 0.8; before_ = v0; hasBefore_ = true;
      crash(rnd01() < 0.5 ? -1 : 1, FallState::Kind::Tumble, true);
      return;
    }
    if (hard > 3) { shake_ = std::max(shake_, std::min(0.5, hard / 16)); events.push_back({PlayerEvent::Type::Bump, float(std::min(1.0, hard / 14))}); }
    return;
  }
  if (vn < 0) {
    // (Dec 30 2026, the user: "if you crash while skiing you should collide and sometimes fall", on every slope: below 40 km/h
    // you just stood still. Now the thing throws you back, you feel the knock, and the harder it is the likelier you go down)
    double hard = -vn;
    const bool ski = mode == PlayerMode::Ski, fresh = hitCool_ <= 0;
    const bool down = ski && (stem && hard > 4 ? true : steadyStraight ? hard > CRASH_HIT : hard > SURE_FALL || (fresh && hard > 3.2 && rnd01() < 0.12 + 0.68 * smoothstep(3.2, SURE_FALL, hard)));
    if (ski && fresh && hard > 1.2) hitCool_ = 0.7;
    if (down) {
      vel.x -= nx * vn * 1.3; vel.z -= nz * vn * 1.3;
      vel *= 0.3;
      before_ = v0; hasBefore_ = true;
      // (Dec 31 2026, the user: "if you crash into the stem you actually crash": the body went on past the stem at the speed it
      // came with. The stem takes it: square on you stop dead against it, beside its middle you are thrown round it, slower)
      if (stem) {
        const double square = clamp(hard / std::max(1.0, std::hypot(v0.x, v0.z)), 0.0, 1.0);
        const double side = 1 - 0.62 * three::smoothT(square, 0.1, 0.8), into = -vn * 0.35;
        const dvec3 flat(v0.x - nx * vn, 0, v0.z - nz * vn);
        fallV_ = flat * side - dvec3(nx, 0, nz) * into + dvec3(0, std::min(1.5, hard * 0.08), 0);
        hasFallV_ = true;
      }
      crash(rnd01() < 0.5 ? -1 : 1, hard > 12 ? FallState::Kind::Roll : FallState::Kind::Slam, true);
    } else if (ski && hard > 1.2) {
      const double back = 1 + (fresh ? 0.42 : 0.1), along = fresh ? std::max(0.4, 1 - hard * 0.07) : 1;
      vel.x -= nx * vn; vel.z -= nz * vn;                        // (what is left runs along it, slowed by the knock)
      vel.x *= along; vel.z *= along;
      vel.x -= nx * vn * (back - 1); vel.z -= nz * vn * (back - 1);
      if (fresh) {
        absorbV += std::min(3.2, hard * 0.42);                   // (the knees give)
        shake_ = std::max(shake_, std::min(0.75, 0.12 + hard / 13));
        rattle_ = std::max(rattle_, std::min(0.9, hard / 9));
        events.push_back({PlayerEvent::Type::Bump, float(clamp(0.25 + hard / 10, 0.3, 1))});
      }
    } else { vel.x -= nx * vn; vel.z -= nz * vn; }
  }
}

// ---------------------------------------------------------------- per frame: animation targets + camera
void Player::animateSki(double dt) {
  dvec3 v = vel;
  double sp = glm::length(v), vh = std::hypot(v.x, v.z);
  double velYaw = vh > 0.5 ? std::atan2(v.x, v.z) : heading;
  double turn = !air && vh > 1 ? wrapPi(velYaw - prevVelYaw_) / std::max(dt, 1e-4) : 0;
  prevVelYaw_ = velYaw;
  turnRate_ = lerp(turnRate_, clamp(turn, -4, 4), 1 - std::exp(-dt * 12));
  double aLat = vh * turnRate_;
  double inclT = air ? 0 : clamp(-std::atan2(aLat, G) * 0.85 - steer * 0.1 * smoothstep(1, 6, vh), -0.95, 0.95);
  bool brake = ctl_.brake && !air;
  double plowT = brake ? 1 - smoothstep(6, 9, sp) : 0;
  double skidT = brake ? smoothstep(4.5, 9, sp) : 0;
  plow = lerp(plow, plowT, 1 - std::exp(-dt * 6));
  if (skidT > 0.05 && skidAmt_ < 0.05) skidSide_ = std::fabs(steer) > 0.2 ? sign(steer) : lastTurnSide_;
  else if (brake && std::fabs(steer) > 0.3) skidSide_ = sign(steer);
  skidAmt_ = lerp(skidAmt_, skidT, 1 - std::exp(-dt * (skidT > skidAmt_ ? 7 : 5)));
  skidYaw = lerp(skidYaw, skidSide_ * 1.05 * skidT, 1 - std::exp(-dt * 7));
  if (skidAmt_ > 0.05) inclT = lerp(inclT, -sign(skidYaw) * 0.45, skidAmt_);
  edge = lerp(edge, inclT, 1 - std::exp(-dt * 10));
  lean = clamp(edge / 0.8, -1, 1);
  double slip = !air && vh > 1.5 ? std::fabs(std::sin(wrapPi(velYaw - heading))) : 0;
  sideslip = lerp(sideslip, std::max(std::max(slip * 1.3, skidAmt_ * 0.9), plow * 0.4), 1 - std::exp(-dt * 12));
  tuck = ctl_.tuck && sp > W_PUSH_V - 1 && !air;
  // Straight down above 170 km/h (the user, Dec 30 2026: only above that) the skis start to flutter, the view shakes harder
  // and harder, and held too long it ends in a fall. Any turn, or braking, settles them again.
  {
    const double fast = smoothstep(170 / 3.6, 205 / 3.6, sp);
    const bool loose = !steadyStraight && mode == PlayerMode::Ski && !air && !brake && std::fabs(steer) < 0.2 && fast > 0;
    wobble_ = clamp(wobble_ + dt * (loose ? 0.1 + 0.3 * fast : -0.8), 0, 1);
    if (wobble_ > 0.25 && !air) {
      const double w = (wobble_ - 0.25) / 0.75;
      wobbleT_ += dt;
      heading += std::cos(wobbleT_ * 15) * 0.9 * w * w * dt;   // (the skis twitch left and right under the skier)
      shake_ = std::max(shake_, 0.55 * w);
      sideslip = std::max(sideslip, 0.7 * w);
    }
    if (wobble_ >= 1) { wobble_ = 0; crash(rnd01() < 0.5 ? -1 : 1, FallState::Kind::Tumble, true); }
  }
  popT_ += dt;
  hitCool_ = std::max(0.0, hitCool_ - dt);
  double crouchT = tuck ? 0.21 : brake ? 0.3 : 0.16 + std::fabs(steer) * 0.07 + std::fabs(edge) * 0.06;
  if (charging && !air) crouchT = 0.3 + 0.62 * charge;
  if (air) crouchT = 0.32;
  bool extend = popT_ < 0.16;
  if (extend) crouchT = -0.15;
  crouch = lerp(crouch, crouchT, 1 - std::exp(-dt * (extend ? 26 : charging ? 9 : 7)));
  absorbV += (-60 * absorb - 15.5 * absorbV) * dt;
  absorb = clamp(absorb + absorbV * dt, 0, 0.8);
  if (absorb == 0 && absorbV < 0) absorbV = 0;
  if (yawFx != 0 && !air) {
    springStep(yawFx, yawFxV, 0, 8.5, dt);
    if (std::fabs(yawFx) < 0.002 && std::fabs(yawFxV) < 0.02) { yawFx = 0; yawFxV = 0; }
  }
  // pole plants (player.js): at turn initiation, or rhythmic double-poling when pushing off; holding W at speed now
  // and then a double-pole push
  // (the plant belongs to the start of the edge change: off the key, not off the edge that follows it a moment later)
  double sg = sign(std::round(ctl_.steerIn * 1.5));
  if (static const bool dbg = std::getenv("SKI_LEGACY_SKILOG") != nullptr; dbg && !air) {
    static double acc = 0; acc += dt;
    if (acc > 0.2) { acc = 0; const double w = std::fabs(turnRate_); SL_INFO("[skiphys] %.1f km/h steer %+.2f load %.2f edge %+.2f radius %.0f m lat %.1f m/s2 skid %.2f g %.2f float %d", sp * 3.6, steer, carveLoad_, edge, w > 0.02 ? vh / w : 999.0, vh * w, carveSkid_, gLoad_, floatT_ > 0 ? 1 : 0); }
  }
  if (sg != 0 && sg != lastSteerSign_ && sp > 3 && !air && !tuck && skidAmt_ < 0.3) polePlants.push_back(int8_t(sg > 0 ? 0 : 1));
  lastSteerSign_ = sg;
  if (sg != 0) lastTurnSide_ = sg;
  bool launching = launch_ > 0 && sp < LAUNCH_V;
  bool pushing = (ctl_.go && sp < W_PUSH_V - 1) || launching;
  if (pushing && !air && !ctl_.brake && !parked) {
    skatePhase_ += dt * (launching ? 2.3 : 1.6);
    if (skatePhase_ > 1) { skatePhase_ = 0; polePlants.push_back(0); polePlants.push_back(1); }
  } else skatePhase_ = 0.7;
  if (tuck && !air && sp < 14 && !parked && !ctl_.brake) {
    tuckPoleT_ -= dt;
    if (tuckPoleT_ <= 0) { tuckPoleT_ = 1.7 + rnd01() * 1.1; polePlants.push_back(0); polePlants.push_back(1); }
  } else tuckPoleT_ = 0.5;
}

void Player::frameUpdate(double dt, double alpha, const PlayerFrameControls& f, const PlayerControls& c) {
  if (f.toggleView) view = view == View::Third ? View::First : View::Third;
  if (f.toggleSkis && !c.frozen && hasSkis && (mode == PlayerMode::Walk || mode == PlayerMode::Ski) && changeT_ < 0) {
    if (missingSki()) events.push_back({PlayerEvent::Type::SkiMissing, 1});
    else if (skisOn && (air || speed() > 0.6)) events.push_back({PlayerEvent::Type::SkisMoving, 0});   // (never while skiing)
    else if (skisOn) changeSkis(true);
    else if (footJumpY <= 0.01) changeSkis(false);
  }
  const double sens = 0.0022;
  if (view == View::First) {
    lookYaw_ -= f.lookX * sens;
    lookPitch_ = clamp(lookPitch_ - f.lookY * sens, -1.3, 1.2);
    if (mode == PlayerMode::Ski) lookYaw_ = clamp(lookYaw_, -2.0, 2.0);
    else if (mode == PlayerMode::Sit && view == View::First) lookYaw_ = clamp(lookYaw_, -2.2, 2.2);   // (as far round as a neck goes)
  } else {
    camYaw_ -= f.lookX * sens;
    camPitch_ = clamp(camPitch_ - f.lookY * sens, -1.2, 0.6);
    camDist_ = clamp(camDist_ - f.wheel * 0.5, 2.2, 12);
  }
  renderAlpha = alpha;
  renderPos = mode == PlayerMode::Sit ? pos : glm::mix(prevPos, pos, alpha);
  if (mode == PlayerMode::Ski) animateSki(dt);
  updateCamera(dt, f);
}

void Player::updateCamera(double dt, const PlayerFrameControls& f) {
  double sp = speed();
  camDipV_ += (-90 * camDip_ - 15 * camDipV_) * dt;
  camDip_ = clamp(camDip_ + camDipV_ * dt, -0.9, 0.5);
  shake_ = std::max(0.0, shake_ - dt * 2.5);
  rattle_ *= std::exp(-dt * 4.2); if (rattle_ < 0.01) rattle_ = 0;
  fovKick_ = std::max(0.0, fovKick_ - dt * 2.5);
  double longAir = air && airTime > 0.25 ? 1 : 0;
  airBlend_ = lerp(airBlend_, longAir, 1 - std::exp(-dt * (longAir ? 2.5 : 4)));
  double fast = mode == PlayerMode::Ski && !air ? smoothstep(15, 36, sp) : 0;
  double vh = std::hypot(vel.x, vel.z);
  const bool sit = mode == PlayerMode::Sit;
  if (vh > 1.5 && !sit) travelYaw_ = dampAngle(travelYaw_, std::atan2(vel.x, vel.z), dt * (air ? 3 : 6));
  else if (mode != PlayerMode::Fall) travelYaw_ = dampAngle(travelYaw_, heading, dt * 4);
  camShake_ = f.camShake;
  // first person: a wipeout pulls the camera out of your head to watch the tumble from behind (third-person camera);
  // you're back in your eyes when you're up again
  updateFpCrash();
  if (f.lookX != 0 || f.lookY != 0) followNow_ = false;
  if (view == View::First && !fpCrash_) { updateFirstPerson(dt, f, sp); return; }
  if (mode != PlayerMode::Walk && (followNow_ || f.now - f.lastLook > 1.2)) {
    double d = wrapPi(travelYaw_ + PI - camYaw_);
    double rate = sit ? 2.2 : air ? 1.3 : mode == PlayerMode::Fall ? 0.8 : 2.0 + fast * 1.5;
    camYaw_ += d * (1 - std::exp(-dt * rate));
    camPitch_ = lerp(camPitch_, -0.16 - airBlend_ * 0.1 + fast * 0.06, 1 - std::exp(-dt * 1.5));
  }
  bool skiing = mode == PlayerMode::Ski;
  double ahead = skiing ? std::min(1.3, vh * 0.045) : 0;
  dvec3 a(vel.x, 0, vel.z);
  if (vh > 0.1) a *= ahead / vh;
  camLook_ = glm::mix(camLook_, a, 1 - std::exp(-dt * 4));
  double focusH = sit ? 0.6 : mode == PlayerMode::Fall ? 0.85 : 1.45 - (skiing ? clamp(crouch, 0, 1) * 0.25 : 0);
  double fy = renderPos.y + focusH;
  if (!camFocusInit_ || std::fabs(camFocusY_ - fy) > 40) { camFocusY_ = fy; camFocusInit_ = true; }
  camFocusY_ = lerp(camFocusY_, fy, 1 - std::exp(-dt * (sit ? 60 : air ? 9 : 14)));
  camFocusY_ = clamp(camFocusY_, fy - 2.5, fy + 2.5);
  camFocus_ = dvec3(renderPos.x + camLook_.x, camFocusY_ + camDip_ * 0.5, renderPos.z + camLook_.z);
  double dist = (sit ? std::max(camDist_, 8.0) : camDist_) - (skiing ? smoothstep(8, 30, sp) * 0.7 : 0) + airBlend_ * 0.9 + (mode == PlayerMode::Fall ? 0.6 : 0);
  dvec3 desired(camFocus_.x + std::sin(camYaw_) * std::cos(camPitch_) * dist, camFocus_.y - std::sin(camPitch_) * dist + 0.3,
                camFocus_.z + std::cos(camYaw_) * std::cos(camPitch_) * dist);
  treeDodgeT_ = std::max(0.0, treeDodgeT_ - dt);
  // (about to go through a tree's boughs: its crown would stand between you and the camera, so that goes round by the
  // open side, and starts before you get there: you see yourself break through)
  if (scenery_ && skiing && !air && sp > 4)
    for (double a : {0.0, 0.16, 0.32, 0.48}) {
      const double qx = renderPos.x + vel.x * a, qz = renderPos.z + vel.z * a, vv = std::hypot(vel.x, vel.z);
      const Tree* t = vv > 3 ? scenery_->treeAt(qx, qz, 0.3, true) : nullptr;
      if (!t) continue;
      const double ux = vel.x / vv, uz = vel.z / vv, lat = (qx - t->x) * uz - (qz - t->z) * ux, sg = lat < 0 ? -1 : 1;
      treeDodge_ = dvec3(uz, 0, -ux) * (sg * clamp(double(t->crown) - std::fabs(lat) + 1.7, 0.0, 3.4)); treeDodgeT_ = 0.42;
      break;
    }
  treeCam_ = glm::mix(treeCam_, treeDodgeT_ > 0 ? treeDodge_ : dvec3(0), 1 - std::exp(-dt * (treeDodgeT_ > 0 ? 9 : 1.8)));
  desired += treeCam_;
  // (the ground on the way from your feet to the camera, step by step: a bridge overhead is not part of it, or the camera
  // jumped up onto the bridge as you went under it)
  double gAt[2] = {0, 0}, gWay = renderPos.y;
  for (int k = 1; k <= 4; k++) {
    gWay = world_.groundHeight(glm::mix(camFocus_.x, desired.x, k * 0.25), glm::mix(camFocus_.z, desired.z, k * 0.25), gWay + 2.6);
    if (k == 2) gAt[0] = gWay; else if (k == 4) gAt[1] = gWay;
  }
  double gy = gAt[1] + 0.5;
  if (desired.y < gy) desired.y = gy;
  double my = (desired.y + camFocus_.y) / 2;
  double gm = gAt[0] + 0.35;
  if (my < gm) desired.y += (gm - my) * 2;
  // (player.js cameraBlockers) keep the camera out of buildings: pulled in front of the first wall between it and you
  // (here the buildings' solid colliders, walked along the ray every 0.2 m)
  if (scenery_ && scenery_->hasResort() && !sit) {
    const dvec3 to = desired - camFocus_;
    const double len = glm::length(to);
    if (len > 0.7) {
      const dvec3 dir = to / len;
      double hitD = -1;
      for (double s = 0.4; s <= len && hitD < 0; s += 0.2) {
        const dvec3 q = camFocus_ + dir * s;
        const std::vector<int>* near = scenery_->collidersNear(q.x, q.z);
        if (!near) continue;
        for (int ci : *near) {
          const Collider& c = scenery_->colliders()[size_t(ci)];
          if (c.soft || c.rail || c.brk > 0 || (c.r >= 0 ? c.r : std::min(c.hw, c.hd)) < 0.5 || q.y > c.top) continue;
          bool in;
          if (c.r >= 0) in = std::hypot(q.x - c.x, q.z - c.z) < c.r;
          else {
            const double cs = std::cos(-c.rot), sn = std::sin(-c.rot);
            const double lx = (q.x - c.x) * cs - (q.z - c.z) * sn, lz = (q.x - c.x) * sn + (q.z - c.z) * cs;
            in = std::fabs(lx) < c.hw && std::fabs(lz) < c.hd;
          }
          if (in) { hitD = s; break; }
        }
      }
      if (hitD > 0) desired = camFocus_ + dir * std::max(0.6, hitD - 0.3);
    }
  }
  // riding a lift (possibly fast-forwarded): follow tightly so the view never trails the cabin
  camPos_ = glm::mix(camPos_, desired, 1 - std::exp(-dt * (sit ? 60 : 12)));
  double fov = f.fovSetting + clamp(sp - 8, 0, 30) * 0.6 + fovKick_ * 2 + airBlend_ * 2;
  // the camera banks into the turn with the skier (a fraction of the body's lean), so a carve tilts the horizon
  static const double rollK = std::getenv("SKI_LEGACY_CAMROLL") ? std::atof(std::getenv("SKI_LEGACY_CAMROLL")) : 0.14;
  double rollT = skiing && !air ? lean * rollK * smoothstep(5, 16, sp) : 0;
  camRoll_ = lerp(camRoll_, rollT, 1 - std::exp(-dt * 5));
  camFov_ = lerp(camFov_, fov, 1 - std::exp(-dt * 3));
}

void Player::cameraFor(Camera& cam) const {
  double t = time_;
  double fast = mode == PlayerMode::Ski && !air ? smoothstep(15, 36, speed()) : 0;
  double vib = camShake_ ? fast * 0.009 + shake_ * 0.05 + rattle_ * 0.075 : 0;
  dvec3 jit((std::sin(t * 57) * 0.6 + std::sin(t * 31.7 + 1) * 0.4) * vib, (std::sin(t * 49 + 2) * 0.6 + std::sin(t * 23.3) * 0.4) * vib,
            (std::sin(t * 43 + 4) * 0.6 + std::sin(t * 37.1 + 3) * 0.4) * vib);
  cam.fovY = float(camFov_);
  if (view == View::First && !fpCrash_) {
    // (the helmet cam: its own buzz and roll, no third-person jitter; the camera's frame straight from the quaternion)
    cam.nearZ = float(FP_NEAR);
    cam.pos = camPos_;
    cam.basis = mat3(glm::mat3_cast(glm::quat(fpQ_)));
  } else {
    cam.nearZ = 0.1f;
    dvec3 eye = camPos_ + jit + dvec3(0, camDip_, 0);
    const dvec3 fw = glm::normalize(camFocus_ - eye);
    dvec3 rt = glm::cross(fw, dvec3(0, 1, 0));
    const double rl = glm::length(rt);
    if (rl > 1e-4 && std::fabs(camRoll_) > 1e-4) {
      rt /= rl;
      cam.lookAt(eye, camFocus_, vec3(dvec3(0, 1, 0) * std::cos(camRoll_) + rt * std::sin(camRoll_)));
    } else cam.lookAt(eye, camFocus_);
  }
}

void Player::noteCamera(const Camera& cam) {
  lastCamP_ = cam.pos;
  lastCamQ_ = glm::dquat(glm::quat_cast(cam.basis));
}

// player.js updateFpCrash: first person, wiping out: the third-person camera takes over for the fall, starting just
// behind your head and pulling out to watch the tumble; when you're up again the first-person view eases back in.
// (Picked up off the snow by the rescue helicopter's winch you stay in view too.)
void Player::updateFpCrash() {
  bool on = view == View::First && (mode == PlayerMode::Fall || (fpCrash_ && mode == PlayerMode::Sit));
  if (on == fpCrash_) return;
  fpCrash_ = on;
  if (on) {
    const dvec3 c = lastCamP_;
    double vh = std::hypot(vel.x, vel.z);
    travelYaw_ = vh > 1.5 ? std::atan2(vel.x, vel.z) : heading;
    camPos_ = dvec3(c.x - std::sin(travelYaw_) * 0.8, c.y + 0.3, c.z - std::cos(travelYaw_) * 0.8);
    camYaw_ = travelYaw_ + PI; camPitch_ = -0.22;
    camFocusInit_ = false; camLook_ = dvec3(0); followNow_ = true;
  } else fpCam_.mode = 99;   // (a mode change: the view eases over)
}

// player.js updateFirstPerson: a helmet cam. Skiing: the eyes of your own (visible) body over the boots, so looking
// down shows your legs on the bindings. On foot and seated: the eyes of the walking / sitting body. The eye is the
// posed head, smoothed relative to the feet (no lag at speed, no jitter from the pose).
void Player::updateFirstPerson(double dt, const PlayerFrameControls& f, double sp) {
  FpCam& S = fpCam_;
  const double h = clamp(dt, 0, 0.05);
  const bool skiing = mode == PlayerMode::Ski, sit = mode == PlayerMode::Sit;
  S.t += h;
  // a change of mode (back up after a wipeout, clicking into the skis, sitting down) would jump the view: ease over
  if (S.mode != int(mode)) {
    if (S.mode != -1) { S.fromQ = lastCamQ_; S.fromP = lastCamP_; S.blend = 0; }
    S.mode = int(mode);
  }
  // ---- the eye: your own head as posed, relative to the feet, smoothed (springs)
  dvec3 tgt = fpRig.ok ? fpRig.eyeOff : dvec3(0, FP_EYE_H, 0);
  if (glm::dot(tgt, tgt) > 9) tgt = dvec3(0, FP_EYE_H, 0);   // (no pose yet)
  if (!S.init || glm::dot(tgt - S.off, tgt - S.off) > 2.25) { S.off = tgt; S.offV = dvec3(0); S.init = true; }
  const double wH = skiing ? 40 : sit ? 18 : 16, wV = skiing ? 32 : sit ? 18 : 13;
  spring(S.off.x, S.offV.x, tgt.x, wH, h);
  spring(S.off.y, S.offV.y, tgt.y, wV, h);
  spring(S.off.z, S.offV.z, tgt.z, wH, h);
  // never more than a couple of centimetres behind the head: the eye stays in front of the (collapsed) head
  dvec3 lag = S.off - tgt;
  const double maxLag = skiing ? 0.02 : 0.04;
  if (glm::dot(lag, lag) > maxLag * maxLag) S.off = tgt + lag * (maxLag / glm::length(lag));
  dvec3 eye = renderPos + S.off;
  eye.y += camDip_ * 0.3;
  // the head goes with the hands: a pole push dips it a little forward and down
  if (skiing) {
    double push = 0;
    for (double pt : fpRig.plantT) if (pt < 1) push = std::max(push, sstep(0, 0.25, pt) * (1 - sstep(0.35, 0.85, pt)));
    eye.y -= 0.03 * push;
    eye.x += std::sin(heading) * 0.04 * push; eye.z += std::cos(heading) * 0.04 * push;
  }
  // ---- where you look: the skis' heading, a little ahead into a turn, plus the mouse
  const double yaw0 = heading + (skiing ? yawFx : 0);
  // looking down tips the head forward over the chest: the eyes come forward and down a little
  const double nod = sstep(0.45, 1.4, -(fpBase_ + lookPitch_));
  towEye_ += std::clamp((towed || changing() || (liftSeat && sit) ? 1.0 : 0.0) - towEye_, -h / 0.5, h / 0.6);
  const double ahead = 1 - towEye_;
  // (pulled up a button lift you see your own whole body: the eye well clear of its collar and hood; on a chair only as
  // you look down)
  const double clear = towEye_ * (liftSeat ? lerp(0.09, 0.21, sstep(0.25, 0.6, -(fpBase_ + lookPitch_)) * std::max(0.0, std::cos(lookYaw_))) : 0.21);
  // (Dec 31 2026, the user: "when you're in the lift make sure that you can't look inside your own head": it stood before the
  // face whichever way you looked, so looking round over the shoulder it looked back into the hood and the collar. It goes
  // round the head with the look, always on the side you look to)
  if (towEye_ > 0) {
    const double yl = yaw0 + lookYaw_, r = FACE * towEye_ + clear;
    eye.x += std::sin(yl) * r - std::sin(yaw0) * FACE * towEye_; eye.z += std::cos(yl) * r - std::cos(yaw0) * FACE * towEye_; eye.y -= 0.03 * towEye_;
  }
  if (nod > 0) { double yl = yaw0 + lookYaw_; eye.x += std::sin(yl) * 0.085 * nod * ahead; eye.z += std::cos(yl) * 0.085 * nod * ahead; eye.y -= 0.03 * nod; }
  const double leadT = skiing && !air ? clamp(turnRate_ * FP_LEAD, -FP_LEAD_MAX, FP_LEAD_MAX) * sstep(3, 9, sp) : 0;
  spring(S.lead, S.leadV, leadT, 6.5, h);
  // the pitch of the snow along the way you're going (look down a steep run), in the air the flight path
  double slope = 0;
  if (skiing) {
    double fx = std::sin(yaw0), fz = std::cos(yaw0);
    const dvec3& n = normal;
    const dvec3& v = vel;
    slope = air ? 0.7 * clamp(std::atan2(v.y, std::max(2.0, std::hypot(v.x, v.z))), -0.75, 0.45) : std::atan2(-(n.x * fx + n.z * fz), n.y);
  }
  fpSlope_ = lerp(fpSlope_, slope, 1 - std::exp(-h * (air ? 2.5 : 3)));
  // base look-down eases in when you click into the skis, out when you walk
  fpBase_ = lerp(fpBase_, changing() ? -0.95 : skiing ? FP_PITCH + FP_SLOPE_PITCH * fpSlope_ : liftSeat && sit ? liftPitch : 0, 1 - std::exp(-h * 4));
  double pitch = fpBase_ + lookPitch_ - absorb * 0.2;
  if (skiing && popT_ < 0.25) pitch += 0.05 * std::sin((popT_ / 0.25) * PI);   // the pop lifts the head
  // the head banks a little into the carve (never more than a few degrees: a steady horizon)
  const double bankT = skiing && !air ? clamp(-edge * FP_BANK, -FP_BANK_MAX, FP_BANK_MAX) : 0;
  spring(S.roll, S.rollV, bankT, 5.5, h);
  const double roll = S.roll;
  pitch = clamp(pitch, -1.25, 1.3);
  // looking down, the eye goes forward and a little down with the head, so the camera is never inside the collar
  if (pitch < -0.55) {
    double k = sstep(-0.55, -1.25, pitch), fy = yaw0 + S.lead + lookYaw_;
    eye.x += std::sin(fy) * 0.16 * k * ahead; eye.z += std::cos(fy) * 0.16 * k * ahead; eye.y -= 0.05 * k;
  }
  // (native) looking ahead on skis the eye sits back over the heels: the ski tips are in the picture, at work under your
  // hands; looking down it is over the boots again
  const double most = skiing ? 0.85 * ahead * (1 - sstep(0.5, 1.15, -pitch + 0.6 * fpSlope_)) : 0;
  // speed: a fine buzz through the skis (more when skidding), and the shake of hard landings
  const double fast = skiing && !air ? sstep(14, 34, sp) : 0;
  const double chatter = skiing && !air ? clamp(sideslip, 0, 1) * sstep(5, 14, sp) : 0;
  const double amp = f.camShake ? fast * 0.0022 + chatter * 0.0035 + shake_ * 0.014 + rattle_ * 0.026 : 0;
  const double t = S.t;
  auto buzz = [&](double a, double b, double c) { return (std::sin(t * a + c) * 0.6 + std::sin(t * b + c * 1.7) * 0.4) * amp; };
  const double fov = FP_FOV + (f.fovSetting - 65) + clamp(sp - 10, 0, 30) * FP_FOV_SPEED + fovKick_ * 2.5;
  // (Dec 31 2026, the user: "when you turn while skiing in first person mode sometimes you see your skis without feet": from back
  // there your own body is not drawn. Low in a turn, landing, looking half down the bindings came into the picture with no
  // boot in them. The eye never sits farther back than keeps them below its lower edge; close over the boots the body is there)
  if (skiing) {
    const glm::dquat look = eulerYXZ(pitch, yaw0 + S.lead + lookYaw_ + PI, roll), un = glm::conjugate(look);
    const double ty = std::tan(0.5 * DEG * std::max(camFov_, fov)) * 1.07 + 0.03, tx = ty * std::max(0.4f, f.aspect);
    const double sy = std::sin(yaw0), cy = std::cos(yaw0);
    auto unflip = [&](const dvec3& o) {   // (a flip turns you and the camera alike)
      if (flip == 0 || !fpRig.hasFlipC) return renderPos + o;
      return three::applyQ(o - fpRig.flipCOff, three::axisAngle(dvec3(-std::cos(airTravel_), 0, std::sin(airTravel_)), flip)) + renderPos + fpRig.flipCOff;
    };
    dvec3 P[4];
    for (int i = 0; i < fpRig.bindings; i++) P[i] = unflip(fpRig.binding[i]);
    auto seen = [&](double b) {
      const dvec3 e(eye.x - sy * b, eye.y, eye.z - cy * b);
      for (int i = 0; i < fpRig.bindings; i++) {
        const dvec3 v = three::applyQ(P[i] - e, un);
        if (v.z < -0.04 && std::fabs(v.x) < tx * -v.z && std::fabs(v.y) < ty * -v.z) return true;
      }
      return false;
    };
    constexpr double BODY = 0.135;   // (from here on in your body is drawn: player_skier.cpp shadowOnly)
    double lim = most;
    if (lim > BODY && seen(lim)) {
      double hi = lim, lo = lim;
      while (lo > BODY && seen(lo)) { hi = lo; lo -= 0.05; }
      if (lo <= BODY) lim = BODY;
      else { for (int k = 0; k < 6; k++) { const double m = (lo + hi) / 2; (seen(m) ? hi : lo) = m; } lim = lo; }
    }
    // (in at once, back out slowly once it has been clear for a while: no to and fro from turn to turn)
    if (lim < S.back + 0.02) { if (lim < most - 0.02) S.held = 1.4; }
    S.held = std::max(0.0, S.held - h);
    S.back = lim < S.back ? lim : std::min(lim, S.back + (S.held > 0 ? 0 : most >= 0.849 ? 0.45 : 1.6) * h);
    eye.x -= sy * S.back; eye.z -= cy * S.back;
    fpBack = S.back;
    static const bool backLog = std::getenv("SKI_LEGACY_BACKLOG") != nullptr;   // (dev: how far back, how far it may)
    if (backLog) { static double a = 0; if ((a += h) >= 0.1) { a = 0; SL_INFO("[fpback] most %.2f, limit %.2f, now %.2f, pitch %.0f, roll %.0f, eye %.2f over the boots", most, lim, S.back, pitch / DEG, roll / DEG, eye.y - renderPos.y); } }
  } else fpBack = S.back = 0;
  glm::dquat q = eulerYXZ(pitch + buzz(71, 43.7, 0.3), yaw0 + S.lead + lookYaw_ + PI + buzz(53, 31.3, 1.9) * 0.5, roll + buzz(59, 37.1, 4.1) * 0.7);
  // flips: the helmet cam goes round with you, about the body's center (the rig turns the body the same way)
  const double fl = skiing ? flip : 0;
  if (fl != 0 && fpRig.hasFlipC) {
    const double hd = airTravel_;
    const dvec3 C = renderPos + fpRig.flipCOff;
    const glm::dquat fq = three::axisAngle(dvec3(-std::cos(hd), 0, std::sin(hd)), -fl);
    q = three::mul(fq, q);
    eye = three::applyQ(eye - C, fq) + C;
  }
  // ease over a mode change (rotations; positions only when they didn't jump: a teleport or the crash camera)
  if (S.blend < 1) {
    S.blend = std::min(1.0, S.blend + h / 0.3);
    const double k = sstep(0, 1, S.blend);
    q = three::slerp(S.fromQ, q, k);
    if (glm::dot(S.fromP - eye, S.fromP - eye) < 4) eye = S.fromP + (eye - S.fromP) * k;
  }
  camPos_ = eye;
  fpQ_ = q;
  camFov_ = lerp(camFov_, fov, 1 - std::exp(-h * 3));
  // when not dragging the mouse, the view slowly re-centers on the skis while skiing
  if (skiing && f.now - f.lastLook > 1.5) {
    lookYaw_ *= std::exp(-dt * 1.5);
    lookPitch_ *= std::exp(-dt * 1.0);
  }
}

} // namespace sl
