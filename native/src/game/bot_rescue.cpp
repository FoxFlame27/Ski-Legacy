#include "game/bot_rescue.h"
#include "core/log.h"
#include "engine/renderer.h"
#include "game/heli.h"
#include "game/heli_cockpit.h"
#include "game/people.h"

namespace sl {

using heli::smooth;

namespace {
constexpr double START_D = 520;                       // how far out it is when it is called (m): a good quarter of a minute
constexpr double HOVER_AGL = 5.5, HOVER_TREES = 27;   // right down over them on the open piste; from over the trees where they stand close
constexpr double ROPE_DOWN = 2.4, ROPE_UP = 4.0;      // (s)
constexpr double SEEN = 700;                          // (nobody watches: the player this far off)
constexpr double SIT = 0.62, HOOK = 1.25;             // the seat of somebody on the rope under its hook; the hook over the snow with somebody standing in the harness
} // namespace

void BotRescue::call(int id) {
  if (!h_.ok() || waiting_.size() >= 3) return;
  waiting_.push_back(id);
}

void BotRescue::clear() { phase_ = Phase::None; waiting_.clear(); id_ = -1; puffs_.clear(); crewOut_ = false; }

const char* BotRescue::stage() const {
  static const char* N[] = {"none", "on its way", "hovering", "the rescuer comes down", "helping them up", "winching up", "flying off"};
  return N[int(phase_)];
}

dvec3 BotRescue::door() const { return h_.otherPoint(f_.pos, f_.yaw, f_.pitch, f_.roll, false) + dvec3(0, 1.0, 0); }

void BotRescue::start(const dvec3& at) {
  // in from the pad's side, already on its way, high enough for whatever lies between
  const dvec2 d0(h_.home.x - at.x, h_.home.z - at.z);
  const double l = glm::length(d0);
  const dvec2 u = l > 1 ? d0 / l : dvec2(0, 1);
  const double x = at.x + u.x * START_D, z = at.z + u.y * START_D, yaw = std::atan2(-u.x, -u.y);
  f_.place(x, z, yaw, h_.groundFn());
  double top = h_.ground(x, z);
  for (int k = 1; k <= 8; k++) top = std::max(top, h_.ground(x - u.x * START_D * k / 8, z - u.y * START_D * k / 8));
  f_.landed = false;
  f_.pos.y = std::max(h_.ground(x, z) + f_.fr.cgH + 60, top + f_.fr.cgH + 40);
  f_.u = 38; f_.vel = dvec3(std::sin(yaw) * 38, 0, std::cos(yaw) * 38);
  f_.updateQuat();
  tries_++;
  t_ = rope_ = away_ = 0; crewOut_ = false; crewSits_ = true; hung_ = inside_ = false;
  go(Phase::Inbound);
}

/// Where it hovers: its door over a place a step beside them (uphill, where the rescuer stands well), clear of the trees.
void BotRescue::spot(const dvec3& at) {
  at_ = at;
  const double e = 1.5;
  dvec2 up(h_.ground(at.x + e, at.z) - h_.ground(at.x - e, at.z), h_.ground(at.x, at.z + e) - h_.ground(at.x, at.z - e));
  up = glm::length(up) > 0.05 ? glm::normalize(up) : dvec2(1, 0);
  foot_ = dvec3(at.x + up.x * 1.15, 0, at.z + up.y * 1.15);
  foot_.y = h_.ground(foot_.x, foot_.z);
  side_ = glm::normalize(dvec3(at.x - foot_.x, 0, at.z - foot_.z));
  const double yaw = f_.yaw, R = f_.fr.rotorR;
  // (the door is on the right: the machine's middle to the left of the rope)
  const dvec3 arm = h_.otherPoint(dvec3(0), yaw, 0, 0, false);
  hover_ = dvec3(foot_.x - arm.x, 0, foot_.z - arm.z);
  double top = foot_.y;
  for (int k = 0; k < 8; k++) { const double a = k / 8.0 * TAU; top = std::max(top, h_.ground(hover_.x + std::cos(a) * R, hover_.z + std::sin(a) * R)); }
  hoverY_ = std::max(foot_.y + (h_.treeNear(foot_.x, foot_.z, R + 4) ? HOVER_TREES : HOVER_AGL), top + 4.5) + f_.fr.cgH;
  awayYaw_ = yaw;
}

void BotRescue::update(double dt, const dvec3& player) {
  if (dt <= 0) return;
  dt = std::min(dt, 0.1);
  clock_ += dt;
  wash(dt);
  if (phase_ == Phase::None) {
    // the next one who still lies there, once your own rescue is not in the way
    while (!waiting_.empty()) {
      dvec3 at; bool down = false;
      if (!who.lies || !who.lies(waiting_.front(), at, down)) { waiting_.erase(waiting_.begin()); continue; }
      if (!down || h_.rescuing() || glm::length(at - player) > SEEN) return;
      if (waiting_.front() != id_) tries_ = 0;
      id_ = waiting_.front(); waiting_.erase(waiting_.begin());
      start(at);
      spot(at);
      SL_INFO("bot rescue: called for skier %d at (%.0f, %.0f, %.0f), %.0f m from you", id_, at.x, at.y, at.z, glm::length(at - player));
      break;
    }
    if (phase_ == Phase::None) return;
  }
  pt_ += dt; t_ += dt;
  dvec3 at; bool down = false;
  const bool there = phase_ == Phase::Away || (who.lies && who.lies(id_, at, down));
  if (!there || (phase_ != Phase::Away && (t_ > 150 || (h_.rescuing() && phase_ < Phase::Down)))) {   // (they are gone, or yours has to come through)
    if (phase_ != Phase::Away && there) { if (tries_ < 2) waiting_.push_back(id_); else who.taken(id_); }   // (never coming back for ever)
    crewOut_ = crewOut_ && phase_ == Phase::Up;
    go(Phase::Away);
  }
  // ---- the pilot
  HeliCtl c;
  HeliGoal g;
  g.stop = 0.8; g.decel = 3.9; g.speed = 72; g.hasY = true;
  if (phase_ == Phase::Inbound) {
    if (glm::length(at - at_) > 0.6 && down) spot(at);
    const double d = std::hypot(hover_.x - f_.pos.x, hover_.z - f_.pos.z);
    g.x = hover_.x; g.z = hover_.z;
    // (Dec 31 2026, the user: "make sure the helicopter actually takes the npcs that get hit, right now it just stays above": it
    // kept 30 m over the snow to the very end and waited there to be down at its hover)
    const bool close = d < 42;
    g.y = close ? hoverY_ : std::max(f_.groundY + f_.fr.cgH + 30, hoverY_ + std::max(0.0, d - 60) / 5.5);
    const double high = f_.pos.y - g.y;
    g.speed = high > 25 ? clamp(12 * std::max(0.0, d - 120) / high, 15.0, 72.0) : 72;
    heliAutopilot(f_, g, c);
    if (close) c.lift = clamp((hoverY_ + std::min(26.0, std::max(0.0, d - 4) * 1.1) - f_.pos.y) * 0.24, -1.0, 1.0);   // (down beside the trees, not over the ones behind)
    if (d > 25 && d < 60) spot(at_);   // (the heading it arrives on is the one it hovers on)
    near_ = d < 3 && f_.speed() < 2.5 && std::fabs(f_.pos.y - hoverY_) < 3 ? near_ + dt : 0;
    if (near_ > 0.35) go(Phase::Hover);
  } else if (phase_ == Phase::Away) {
    away_ += dt;
    const dvec2 to(h_.home.x - at_.x, h_.home.z - at_.z);   // (towards the medical centre, and on past it)
    const dvec2 u = glm::length(to) > 1 ? glm::normalize(to) : dvec2(0, 1);
    g.x = at_.x + u.x * 6000; g.z = at_.z + u.y * 6000;
    g.y = std::max(f_.groundY + f_.fr.cgH + 45, hoverY_ + 40); g.speed = 60; g.stop = 2;
    heliAutopilot(f_, g, c);
    if (away_ < 2.5) { c.fwd = 0; c.turn = 0; c.lift = 1; }   // (straight up first)
  } else {
    g.x = hover_.x; g.z = hover_.z; g.y = hoverY_; g.hasYaw = true; g.yaw = awayYaw_; g.stop = 6;
    heliAutopilot(f_, g, c);
  }
  if (phase_ == Phase::Hover || (phase_ >= Phase::Down && phase_ <= Phase::Up)) c.lift = clamp((hoverY_ - f_.pos.y) * 0.3, -1.0, 1.0);
  f_.step(dt, c, h_.groundFn(), 1);

  // ---- the winch, the rescuer, the one who is hurt
  const dvec3 top = door();
  const double full = std::max(0.6, top.y - foot_.y - HOOK), sway = std::min(1.0, rope_ / 8);
  auto onRope = [&](double len) { return dvec3(top.x + std::sin(clock_ * 1.9) * 0.09 * sway, top.y - len - SIT, top.z + std::cos(clock_ * 1.6) * 0.06 * sway); };   // (a seat point under the hook)
  switch (phase_) {
    case Phase::Hover:
      if (pt_ > 1.6) { crewOut_ = true; crewSits_ = true; rope_ = 0.35; go(Phase::Down); }
      break;
    case Phase::Down: {
      const double k = smooth(0, ROPE_DOWN * std::max(1.0, full / 12), pt_);
      rope_ = 0.35 + (full - 0.35) * k;
      crew_ = onRope(rope_) - side_ * 0.24;   // (the rope before the chest)
      crewYaw_ = std::atan2(side_.x, side_.z);
      if (k >= 1) { crewSits_ = false; faces_ = 0; go(Phase::Help); crew_ = foot_ - side_ * 0.24; }
      break;
    }
    case Phase::Help:
      rope_ = full;
      crew_ = foot_ - side_ * 0.24;
      if (pt_ > 1.4 && !hung_) { hung_ = true; who.helpUp(id_); }
      if (hung_ && who.stands(id_)) { if ((faces_ += dt) > 1.6) { from_ = at; go(Phase::Up); crewSits_ = true; } }
      else if (pt_ > 12) { who.taken(id_); go(Phase::Away); crewOut_ = false; }   // (never stuck)
      break;
    case Phase::Up: {
      const double up = ROPE_UP * std::max(1.0, full / 12), k = smooth(0, up, pt_);
      rope_ = std::max(0.35, full * (1 - k));
      // (first the harness comes tight, then they leave the snow, turning till they hang side by side on the one hook)
      const double in = smooth(0, 1.1, pt_), board = smooth(up, up + 1.1, pt_);
      const double y0 = std::atan2(side_.x, side_.z);
      crewYaw_ = y0 + PI / 2 * in;
      const dvec3 mid = onRope(rope_), across(std::cos(crewYaw_), 0, -std::sin(crewYaw_));
      const dvec3 seat = h_.otherPoint(f_.pos, f_.yaw, f_.pitch, f_.roll, true);
      const double mine = glm::dot(side_, across) > 0 ? 1 : -1;   // (the side they stood on)
      crew_ = glm::mix(glm::mix(foot_ - side_ * 0.24 + dvec3(0, SIT, 0), mid - across * (0.29 * mine), in), seat, board);
      seat_ = glm::mix(glm::mix(from_ + dvec3(0, SIT, 0), mid + across * (0.29 * mine), in), seat, board);
      who.hang(id_, seat_, y0 + PI - PI / 2 * in);   // (they stood face to face: both turn till they look the same way)
      if (pt_ > up + 1.1) { who.taken(id_); crewOut_ = false; inside_ = true; rope_ = 0; go(Phase::Away); SL_INFO("bot rescue: skier %d is in the cabin after %.0f s", id_, t_); }
      break;
    }
    case Phase::Away:
      rope_ = std::max(0.0, rope_ - dt * 3);
      if (away_ > 60 || (away_ > 6 && glm::length(f_.pos - player) > 1300)) { phase_ = Phase::None; id_ = -1; }
      break;
    default: break;
  }
}

/// The powder it blows up while it is low (Heli::updateWash).
void BotRescue::wash(double dt) {
  const double k = phase_ == Phase::None ? 0 : 1 - smooth(1.5, 19, f_.agl);
  if (k > 0.02) {
    if (puffs_.empty()) puffs_.resize(260);
    acc_ += dt * 95 * k;
    while (acc_ >= 1) {
      acc_ -= 1;
      const double a = rnd() * TAU, r = f_.fr.rotorR * (0.25 + rnd() * 0.8), out = (6 + rnd() * 9) * (0.45 + 0.55 * k);
      const double x = f_.pos.x + std::cos(a) * r, z = f_.pos.z + std::sin(a) * r;
      Puff& p = puffs_[next_];
      next_ = (next_ + 1) % puffs_.size();
      p.p = dvec3(x, h_.ground(x, z) + 0.4 + rnd() * 0.8, z);
      p.v = dvec3(std::cos(a) * out + f_.vel.x * 0.3, 0.8 + rnd() * 3 * k, std::sin(a) * out + f_.vel.z * 0.3);
      p.s0 = 1.6 + rnd() * 2; p.s1 = p.s0 * (2.6 + rnd() * 1.8); p.life = 1.6 + rnd() * 1.7; p.age = 0;
    }
  }
  const double kd = std::exp(-dt * 1.1), kr = std::exp(-dt * 0.6);
  for (Puff& p : puffs_) if ((p.age += dt) <= p.life) { p.v.x *= kd; p.v.z *= kd; p.v.y *= kr; p.p += p.v * dt; }
}

bool BotRescue::rotorAt(dvec3& out) const { if (phase_ == Phase::None) return false; out = f_.pos; return true; }

void BotRescue::draw(Renderer& r, const dvec3& cam) const {
  int i = 0;
  for (const Puff& p : puffs_) {
    i++;
    if (p.age > p.life) continue;
    const double fl = p.age / p.life, sz = p.s0 + (p.s1 - p.s0) * (1 - (1 - fl) * (1 - fl));
    const double al = std::min(1.0, p.age * 5) * (1 - fl) * (1 - fl) * smooth(2, 10, glm::length(p.p - cam));
    if (al < 0.02) continue;
    const float h = float(std::fmod(i * 0.61803, 1.0));
    Particle q;
    q.pos = p.p; q.size = float(sz * 0.62); q.color = vec4(0.93f, 0.95f, 0.975f, float(al * 0.4)); q.rot = h * 6.28f + float(p.age) * (h - 0.5f) * 0.5f; q.soft = 0.6f; q.kind = 0; q.seed = h + 0.001f;
    r.addParticle(q);
  }
  if (phase_ == Phase::None || glm::length(f_.pos - cam) > 3000) return;
  h_.drawOther(r, f_.pos, f_.yaw, f_.pitch, f_.roll, 1, rope_, clock_);
}

void BotRescue::addPeople(People& people, const dvec3& cam) const {
  if (phase_ == Phase::None || glm::length(f_.pos - cam) > 260) return;
  static const int PILOT = people.kind("fan_man"), CREW = people.kind("skier_red");
  if (PILOT >= 0 && glm::length(f_.pos - cam) < 90) {
    const glm::dmat4 G = HeliCockpit::frameAt(f_);
    const dvec3 at = HeliCockpit::pilotHip() + dvec3(0, -0.04, 0);
    Person p;
    p.kind = PILOT; p.pos = dvec3(G * glm::dvec4(at, 1)); p.yaw = f_.yaw; p.anim = PAnim::Sit; p.speed = 0;
    p.car.how = CarSeatRef::Bench; p.car.look = 3; p.car.x = 0; p.car.vary = 0.3; p.car.wall = 0;
    p.car.car = G * glm::translate(glm::dmat4(1), at);
    people.add(p);
  }
  if (CREW >= 0 && crewOut_) {
    Person p;
    p.kind = CREW; p.pos = crew_; p.yaw = crewYaw_; p.anim = crewSits_ ? PAnim::Sit : PAnim::Idle; p.speed = 0;
    people.add(p);
  }
}

} // namespace sl
