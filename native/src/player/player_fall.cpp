// The player's falls as a ragdoll (player/ragdoll): thrown with the speed it had, it tumbles, slides and comes to rest by
// itself, then gets up from how it lies. In a hard one a binding opens: the ski slides off alone and has to be fetched.
#include "player/player.h"
#include "core/math.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sl {
namespace {
constexpr double UP_TIME = 1.35;
double rnd01() { return double(std::rand()) / (double(RAND_MAX) + 1); }
}

void Player::skisBack() {
  skiOut[0] = skiOut[1] = false;
  if (doll.body()) doll.lost[0] = doll.lost[1] = false; else doll.stop();
}

dvec3 Player::skiAt(int s) const { return dvec3(doll.skiAt(s)); }

int Player::skiNear(double reach) const {
  int best = -1; double bd = reach;
  if (mode != PlayerMode::Walk) return -1;
  for (int s = 0; s < 2; s++) if (skiOut[s]) { const dvec3 p = skiAt(s); const double d = std::hypot(p.x - pos.x, p.z - pos.z); if (d < bd) { bd = d; best = s; } }
  return best;
}

bool Player::pickUpSki(int s) {
  if (s < 0 || s > 1 || !skiOut[s]) return false;
  skiOut[s] = false; doll.lost[s] = false;
  if (!missingSki()) doll.stop();
  return true;
}

// thrown: kind and side as the old crash had them, v the speed before whatever was hit
bool Player::startDoll(const dvec3& v, FallState::Kind kind, int side, double pitchVel) {
  static const bool off = std::getenv("SKI_LEGACY_NORAGDOLL") != nullptr;
  if (off || !dollPose) return false;
  DollPose p;
  if (!dollPose(p)) return false;
  bodies_.world = &world_; bodies_.scenery = scenery_; bodies_.solids = solids;
  bodies_.bind(doll);
  const double sp = glm::length(v), vh = std::hypot(v.x, v.z);
  const dvec3 d = vh > 0.5 ? dvec3(v.x / vh, 0, v.z / vh) : dvec3(std::sin(heading), 0, std::cos(heading));
  const dvec3 up(0, 1, 0), right = glm::cross(d, up);
  dvec3 spin(0);
  double feet = 1;
  if (kind == FallState::Kind::Tumble) {
    const double rate = std::fabs(pitchVel) > 1 ? clamp(pitchVel, -8.0, 8.0) : clamp(sp * 0.26, 1.5, 5.5);
    spin = glm::cross(up, d) * rate + d * (double(side) * (0.6 + rnd01()));
    feet = rate > 0 ? 0.5 : 1;
  } else if (kind == FallState::Kind::Roll) { spin = glm::cross(up, right * double(side)) * clamp(sp * 0.24, 1.6, 5.0) + glm::cross(up, d) * 1.0; feet = 0.75; }
  else spin = glm::cross(up, right * double(side)) * clamp(1.4 + sp * 0.08, 1.4, 3.5);
  doll.start(p, V3d(v), V3d(spin), feet, unsigned(rnd01() * 1e6) + 1);
  doll.bindings = mode == PlayerMode::Fall && (p.ski[0] || p.ski[1]) && canLoseSkis;
  bodies_.look(doll.centre());
  return true;
}

void Player::dollTick(double dt) {
  FallState& F = fall;
  F.t += dt;
  bodies_.look(doll.centre());
  doll.step(dt);
  const DollPose p = doll.pose(1);
  const double gy = world_.groundHeight(p.pelvis.x, p.pelvis.z, p.pelvis.y + 0.4);
  pos = dvec3(p.pelvis.x, std::max(gy, p.pelvis.y - 0.95), p.pelvis.z);
  vel = dvec3(doll.velocity());
  normal = surfNormal(pos.x, pos.z, gy);
  fallAir_ = p.pelvis.y - gy > 1.3;
  if (doll.hit > 2.4) {
    const double k = doll.hit;
    if (F.t - lastBlow_ > 0.16) {
      lastBlow_ = F.t;
      shake_ = std::max(shake_, clamp((k - 2) / 9, 0.1, 0.8));
      events.push_back({k > 4.5 ? PlayerEvent::Type::Land : PlayerEvent::Type::Bump, float(clamp(k / 12, 0.15, 1))});
      dollHits.push_back({dvec3(doll.hitAt), k});
    }
    doll.hit = 0;
  }
  for (int s = 0; s < 2; s++) if (doll.lost[s] && !skiOut[s]) { skiOut[s] = true; events.push_back({PlayerEvent::Type::SkiGone, float(s)}); }
  // (what the others see of it over the network, and whoever asks how you lie)
  F.roll = lerp(F.roll, fallSide * PI / 2, 1 - std::exp(-dt * 6)); F.rollRest = fallSide * PI / 2; F.pitch = 0;
  if (F.state == FallState::State::Tumble) {
    if (doll.quiet() > 0.15 || F.t > 14) { F.state = FallState::State::Lie; F.lieT = 0; }
  } else if (F.state == FallState::State::Lie) {
    F.lieT += dt;
    if (glm::length(vel) > 2.5 && F.t < 14) F.state = FallState::State::Tumble;
    else if (F.lieT > 0.6) dollUp(p);
  }
}

// up from how it lies: the pose of getting up lies on one side, the head to `fallSide`; faced so that the front stays
// the front, then the rig blends from one to the other (SkierRig::update, upT_)
void Player::dollUp(const DollPose& p) {
  FallState& F = fall;
  dvec3 h = dvec3(p.chest - p.pelvis); h.y = 0;
  const dvec3 U = dvec3(three::normalize(p.chest - p.pelvis)), R = dvec3(p.hip[1] - p.hip[0]) + dvec3(p.sh[1] - p.sh[0]);
  dvec3 front = glm::cross(U, R); front.y = 0;
  if (glm::length(h) > 0.12) {
    h = glm::normalize(h);
    const dvec3 f = glm::cross(dvec3(0, 1, 0), h);           // (facing f, the head lies to the right)
    const int side = glm::dot(f, front) >= 0 ? 1 : -1;
    fallSide = side;
    heading = std::atan2(f.x * side, f.z * side);
  } else if (glm::length(front) > 0.05) heading = std::atan2(front.x, front.z);
  F.axisHeading = heading;
  F.roll = F.rollRest = fallSide * PI / 2; F.pitch = 0; F.ball = 0.35;
  F.state = FallState::State::GetUp; F.getUp = 0;
  F.upTime = UP_TIME;
  vel = dvec3(0); fallAir_ = false;
  doll.letGo();
}

// a loose ski goes on sliding while you get up
void Player::looseSkis(double dt) {
  if (!doll.on() || doll.body()) return;
  if (!missingSki()) { doll.stop(); return; }
  doll.follow(V3d(pos + dvec3(0, 0.6, 0)));
  doll.step(dt);
}
} // namespace sl
