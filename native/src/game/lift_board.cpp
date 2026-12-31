#include "game/lift_board.h"
#include "core/log.h"
#include "game/lift_crowd.h"
#include "player/player.h"
#include "world/chair_station.h"
#include "world/gondola_station.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace { double pm(double a, double m) { return std::fmod(std::fmod(a, m) + m, m); } }

void LiftBoarding::frame(const LiftLine& line, bool up) {
  const dvec3 o = up ? line.bottom : line.top;
  ox_ = o.x; oy_ = o.y; oz_ = o.z; yaw_ = line.yaw + (up ? 0 : PI);
}
dvec3 LiftBoarding::local(double x, double z) const {
  const double c = std::cos(yaw_), s = std::sin(yaw_);
  const double X = ox_ + x * c + z * s, Z = oz_ - x * s + z * c;
  return dvec3(X, floor_ > -1e29 ? floor_ : world_.groundHeight(X, Z), Z);
}
dvec2 LiftBoarding::into(const dvec3& p) const {
  const double dx = p.x - ox_, dz = p.z - oz_, c = std::cos(yaw_), s = std::sin(yaw_);
  return {dx * c - dz * s, dx * s + dz * c};
}

dvec2 LiftBoarding::mine() const { return into(player_.pos); }

// (which way you wait at the red line of a chair, in its terminal's frame: half round already, toward the mat)
static constexpr double CHAIR_WAIT = 2.55;

int LiftBoarding::laneAt(const dvec2& q) { return q.y > liftgeo::NET_MID_END ? -1 : q.x < liftgeo::NET_MID ? 0 : 1; }
bool LiftBoarding::atQueue(const LiftLine& line, bool up, const dvec3& p) const {
  LiftBoarding t(player_, world_, lifts_, crowd_);
  t.frame(line, up);
  const dvec2 q = t.into(p);
  using namespace liftgeo;
  if (!up) return !line.gondola && std::hypot(q.x - WAIT_X, q.y - WAIT_Z) < 4.5;   // (down again from a chairlift's top: nobody queues there)
  const dvec2 end = crowd_.tail(int(&line - lifts_.lines().data()), line.gondola);
  // (Dec 29 2026, the user: "very close to entering from the front, from the side you shouldnt be able to enter": beside the
  // ramp, behind the nets and round the back there is no way on)
  if (line.gondola) {
    if (q.y < gondgeo::GATE_Z) return q.x > -8.0 && q.x < -1.6 && q.y > std::min(gondgeo::FOOT_Z - (player_.skisOn ? 5.0 : 2.6), end.y - 2.0);   // (before the ramp, or on it; on skis they come off there, in front of it)
    return q.x > -8.0 && q.x < -4.7 && q.y < 5.4;   // (through the gates already, among those who wait)
  }
  // (between the nets: the lane you are in; in front of their mouth: either)
  if (q.y > MOUTH_Z) return q.x > NET_L + 0.2 && q.x < NET_R - 0.2 && q.y < std::max(MOUTH_Z + 3.0, end.y + 2.0);
  if (q.y > NET_MID_END) return q.x > NET_L + 0.6 && q.x < NET_R - 0.4;
  return q.x > NET_L + 0.6 && q.x < NET_R - 0.4 && q.y > crowd_.tail(int(&line - lifts_.lines().data()), false, laneAt(q)).y - 1.6;
}
dvec2 LiftBoarding::inward(const LiftLine& line, bool up, const dvec3& p) const {
  LiftBoarding t(player_, world_, lifts_, crowd_);
  t.frame(line, up);
  // (the lane's own direction, wherever across it you stand)
  const dvec2 q = t.into(p), to = line.gondola ? dvec2(q.x, q.y + 6) : dvec2(q.x, q.y - 6);
  const double c = std::cos(t.yaw_), s = std::sin(t.yaw_), dx = to.x - q.x, dz = to.y - q.y;
  return {dx * c + dz * s, -dx * s + dz * c};
}
int LiftBoarding::ahead() const { return phase_ == Phase::Queue || phase_ == Phase::Gear ? crowd_.ahead() : 0; }

void LiftBoarding::path(LiftLine& line, bool up) {
  line_ = &line; up_ = up;
  frame(line, up);
  way_.clear(); at_ = 0; t_ = 0; speed_ = std::min(4.0, player_.mode == PlayerMode::Sit ? 0.0 : player_.speed());
  arcOn_ = false; turnV_ = 0;
  stepper_.stop(); onPlat_ = false; skisAfter_ = true; glance_ = squat_ = 0; sceneT_ = after_ = 99; sceneLine_ = &line; sceneTop_ = !up; floor_ = -1e30;
  using namespace liftgeo;
  if (line.gondola) {
    const dvec2 w = LiftCrowd::slot(true, shared_ ? rank_ : 0);
    wait_ = local(w.x, w.y); load_ = local(-line.cfg.side, gondgeo::BOARD_Z);
  } else {
    // (where you sit: the seat's own place across the chair)
    const int seat = shared_ && seat_ >= 0 ? seat_ : line.preferredSeat();
    const double lat = (seat - (line.seatCount() - 1) / 2.0) * 0.62;
    load_ = local(-line.cfg.side - lat, LOAD_Z + 0.32); wait_ = local(WAIT_X - (seat - line.preferredSeat()) * 0.62, WAIT_Z);
  }
  if (up && !shared_) crowd_.join(int(&line - lifts_.lines().data()), line.gondola, line.gondola ? -1 : laneAt(mine()), mine()); else crowd_.leave();
  gearDue_ = line.gondola && player_.skisOn;
  if (gearDue_) phase_ = Phase::Gear;
  else phase_ = up && !shared_ ? Phase::Queue : Phase::Wait;
}

void LiftBoarding::start(LiftLine& line, bool up, std::function<void(int)> onSeat) {
  rack_ = 0; rackCar_ = -1;
  shared_ = false; car_ = -1; seat_ = -1; left_ = 99; onSeat_ = std::move(onSeat);
  path(line, up);
}
void LiftBoarding::startShared(LiftLine& line, bool up, int car, int seat, int rank, std::function<void(int)> onSeat) {
  rack_ = 0; rackCar_ = -1;
  shared_ = true; car_ = car; seat_ = seat; rank_ = line.gondola ? std::max(0, rank) : 0; onSeat_ = std::move(onSeat);
  path(line, up);
}
double LiftBoarding::needs(const LiftLine& line, bool up) const {
  LiftBoarding t(player_, world_, lifts_, crowd_);
  t.frame(line, up);
  const dvec2 q = t.into(player_.pos), w = line.gondola ? LiftCrowd::slot(true, 0) : dvec2(liftgeo::WAIT_X, liftgeo::WAIT_Z);
  const double d = glm::length(w - q);
  return line.gondola ? d / 1.35 + (player_.skisOn ? 4.2 : 0) + 2.9 : d / 2.3 + 4.5;
}

void LiftBoarding::stop() {
  if (phase_ == Phase::Gear || phase_ == Phase::GearOn) player_.release(0);
  phase_ = Phase::None; stepper_.stop(); crowd_.leave(); crowd_.hold(-1, -1); glance_ = squat_ = 0; sceneT_ = after_ = 99; floor_ = -1e30;
}
void LiftBoarding::seated() {
  phase_ = Phase::None; stepper_.stop(); crowd_.leave(); after_ = 0; glance_ = squat_ = 0; floor_ = -1e30;
}
void LiftBoarding::takeOver() { if (onFoot()) { phase_ = Phase::None; stepper_.stop(); sceneT_ = after_ = 99; player_.release(std::min(speed_, 1.2)); } }

void LiftBoarding::unload(const LiftExit& e, double lineYaw, LiftLine* line, bool up, int car) {
  way_.clear(); at_ = 0; t_ = 0; floor_ = -1e30; onPlat_ = false; skisAfter_ = false;
  const dvec3 f(std::sin(player_.heading), 0, std::cos(player_.heading));
  // (as fast as the seat that pushes you; the boots stand where they hung, in front of its edge, and you come up over them)
  const double v = line && car >= 0 && car < int(line->s.size()) ? line->speedAt(line->s[size_t(car)]) : 1.8;
  player_.pos += f * 0.42;
  const dvec3 a = player_.pos + f * 5.0;
  speed_ = std::max(1.8, v); offYaw_ = lineYaw; car_ = -1; after_ = 99;
  if (line && up) { line_ = line; up_ = up; sceneLine_ = line; sceneTop_ = true; sceneCar_ = car; sceneT_ = 0; } else sceneT_ = 99;
  way_.push_back(dvec3(a.x, std::max(3.6, speed_ + 0.8), a.z));
  // (who sat beside each other comes to stand beside each other, a good metre apart; everyone of a chair glided to one point)
  dvec3 end(e.x, 0, e.z);
  if (line && car >= 0 && size_t(car) < line->pos.size()) {
    const dvec3 r(f.z, 0, -f.x), d(e.x - a.x, 0, e.z - a.z);
    const double lat = std::clamp(glm::dot(player_.pos - dvec3(line->pos[size_t(car)]), r), -1.2, 1.2), L = glm::length(d);
    if (L > 0.5) end += dvec3(d.z, 0, -d.x) / L * (lat * 2.1);
  }
  way_.push_back(dvec3(end.x, 5.2, end.z));
  player_.standInPlace();
  player_.pos.y = world_.groundHeight(player_.pos.x, player_.pos.z); player_.prevPos = player_.renderPos = player_.pos;   // (on the snow at once: the figure itself comes up off the seat)
  phase_ = Phase::Off;
}

double LiftBoarding::racking(const LiftLine*& line, int& car, int& seat, int& hand) const {
  if (!line_ || !line_->gondola || rackCar_ < 0 || rackCar_ >= int(line_->pos.size()) || !active()) return 0;
  line = line_; car = rackCar_; seat = rackSeat_; hand = rackHand_;
  return rack_;
}
void LiftBoarding::carrySkis(double dt) {
  if (!line_ || !line_->gondola || !player_.hasSkis || player_.skisOn) { rack_ = 0; return; }
  double want = 0;
  if (phase_ == Phase::Load) want = stepper_.on ? stepper_.rack() : 0.4;
  else if (phase_ == Phase::Wait && car_ >= 0) {
    const int before = shared_ ? rank_ : crowd_.before();
    const double L2 = 2 * line_->L, past = pm(line_->s[size_t(car_)] - Lifts::boardTarget(*line_, up_, false), L2);
    const double eta = past < 8 ? -past / std::max(0.1, line_->speedAt(line_->s[size_t(car_)])) : line_->travelTime(line_->s[size_t(car_)], L2 - past);
    want = (shared_ || !up_ ? eta - (LiftCrowd::LEAD - LiftCrowd::TURN * before) : left_) < LiftCrowd::TAKE ? 0.4 : 0;
  } else if (phase_ == Phase::Off && car_ >= 0) want = stepper_.rack();
  if (phase_ == Phase::Load || phase_ == Phase::Wait) { if (car_ >= 0) { rackCar_ = car_; rackSeat_ = seatNo(); rackHand_ = CabinStep::hand(rackSeat_, false); } }
  const double most = dt * (want > 0.4 || rack_ > 0.4 ? 1.6 : 0.4 / LiftCrowd::TAKES);
  rack_ += std::clamp(want - rack_, -most, most);
}

void LiftBoarding::stepOut(LiftLine& line, bool up, int car, int seat) {
  using namespace gondgeo;
  line_ = &line; up_ = up; frame(line, !up);   // (the station you arrive at)
  way_.clear(); at_ = 0; t_ = 0; floor_ = -1e30; speed_ = 0.8; onPlat_ = false; skisAfter_ = player_.hasSkis; glance_ = squat_ = 0; after_ = 99;
  car_ = car; sceneLine_ = &line; sceneTop_ = up; sceneCar_ = car; sceneT_ = 0;
  stepper_.out(line, size_t(car), seat);   // (up off your seat)
  rack_ = 1; rackCar_ = car; rackSeat_ = seat; rackHand_ = CabinStep::hand(seat, true);
  crowd_.hold(int(&line - lifts_.lines().data()), car);
  world_.cabinFloors.push_back(LiftCrowd::floorOf(line, size_t(car)));
  auto add = [&](double x, double z, double v) { const dvec3 p = local(x, z); way_.push_back(dvec3(p.x, v, p.z)); };
  // (online the others of your cabin walk out with you: everyone in a lane of their own, and side by side at the end; two
  // players put their skis on inside each other)
  const int n = std::max(0, seat);
  static const double SPOT[6][2] = {{-1.9, 0}, {-0.65, 0}, {-0.65, 2.2}, {1.9, 0}, {0.65, 0}, {0.65, 2.2}};   // (1 and 4, the first two aboard, next to each other)
  const double lane = (n % 3 - 1) * 0.42 + (n >= 3 ? 0.2 : 0);
  add(6.3 + lane, -4.4, 1.5); add(OUT_X + lane, GATE_Z, 1.5); add(4.9 + lane, RAMP_Z, 1.6); add(4.6 + SPOT[n % 6][0], FOOT_Z - 1.4 - SPOT[n % 6][1], 1.6);
  player_.standInPlace();
  phase_ = Phase::Off;
}

double LiftBoarding::turned(double want, double most, double dt) {
  const double off = wrapPi(want - player_.heading), rate = std::clamp(off * 4.2, -most, most);
  turnV_ += std::clamp(rate - turnV_, -8.0 * dt, 8.0 * dt);
  double d = turnV_ * dt;
  if (std::fabs(d) > std::fabs(off) && d * off > 0) d = off;
  return player_.heading + d;
}

bool LiftBoarding::go(const dvec3& to, double speed, double dt) {
  const double dx = to.x - player_.pos.x, dz = to.z - player_.pos.z, d = std::hypot(dx, dz);
  speed_ += std::clamp(speed - speed_, -4.0 * dt, 2.6 * dt);
  if (d < std::max(0.06, speed_ * dt * 1.5)) return true;
  // (skis run where they point: the way bends in, slower while they are far off the line)
  const double want = std::atan2(dx, dz), off = wrapPi(want - player_.heading);
  const double h = turned(want, 2.4, dt);
  const double k = std::max(0.12, std::cos(std::clamp(off, -1.5, 1.5)));
  const double move = std::min(d, speed_ * k * dt);
  const double mix = std::fabs(off) < 0.5 ? 1.0 : 0.35;   // (nearly on it: straight to the spot)
  const double mh = h + wrapPi(want - h) * mix;
  const double X = player_.pos.x + std::sin(mh) * move, Z = player_.pos.z + std::cos(mh) * move;
  player_.scriptTo(dvec3(X, floor_ > -1e29 ? floor_ : world_.groundHeight(X, Z), Z), h, speed_ * k, player_.skisOn);
  return false;
}

// the place to go to next on the way to `to`, both in the station's own frame: round the ends of the ropes, through the gate
static dvec2 through(bool gondola, const dvec2& p, const dvec2& to) {
  if (gondola) {
    using namespace gondgeo;
    // (the ropes between the lanes run from 14.2 to 9.3 before the machine, a turnstile at the end of each: onto the ramp from
    // its foot, up the queue's lane, and whoever stands in another one goes through that one's gate, or out again and round)
    constexpr double ROPES = -14.7, LANE_W = 1.4;
    const double k = std::clamp(std::round((p.x - LANE_X) / LANE_W), -1.0, 2.0), own = LANE_X + k * LANE_W;
    if (to.y > GATE_Z + 0.4) {
      if (p.y < ROPES) return std::fabs(p.x - LANE_X) > 0.3 && p.y > ROPES - 1.2 ? dvec2(LANE_X, ROPES - 0.1) : dvec2(LANE_X + std::clamp(p.x - LANE_X, -0.25, 0.25), ROPES + 0.1);
      if (p.y < GATE_Z + 0.7) return std::fabs(p.x - own) > 0.2 && p.y < GATE_Z - 0.9 ? dvec2(own, std::min(p.y + 0.8, GATE_Z - 0.7)) : dvec2(own, GATE_Z + 0.9);
      return to;
    }
    if (std::fabs(p.x - LANE_X) > 0.62 && p.y > ROPES && p.y < GATE_Z + 0.4) return {own, ROPES - 0.2};
    if (p.y < ROPES && to.y > ROPES && std::fabs(p.x - LANE_X) > 0.3) return {LANE_X, ROPES - 0.1};
    return to;
  }
  using namespace liftgeo;
  if (p.y > MOUTH_Z + 0.5 && to.y < MOUTH_Z && std::fabs(p.x - to.x) > 0.6) return {to.x, MOUTH_Z + 0.4};
  if (p.y > NET_MID_END && to.y < NET_MID_END && std::fabs(p.x - to.x) > 0.4) return {to.x, NET_MID_END + 0.1};
  if (p.y > GATE_Z - 1.0 && to.y < GATE_Z - 1.2) { const double x = p.x < NET_MID ? LANES[0] : LANES[1]; return {x, GATE_Z - 1.2}; }   // (through your lane's gate)
  return to;
}

void LiftBoarding::step(double dt) {
  t_ += dt;
  carrySkis(dt);
  static const bool turnLog = std::getenv("SKI_LEGACY_TURNLOG") != nullptr;   // (dev: your way and heading, ten times a second)
  if (turnLog) {
    static double acc = 0;
    if ((acc += dt) >= 0.0999) { acc = 0; const dvec2 q = mine(); SL_INFO("[turn] %d %.2f %.2f %.1f %.2f", int(phase_), q.x, q.y, wrapPi(player_.heading - yaw_) * 180 / PI, speed_); }
  }
  auto stand = [&](double heading) {
    speed_ = 0;
    const double h = turned(heading, 1.35, dt);
    player_.scriptTo(stood(), h, 0, player_.skisOn);
  };
  if (phase_ == Phase::GearOn) {   // (into the bindings again)
    player_.changeTick(dt);
    if (!player_.changing()) { phase_ = Phase::None; player_.release(0); }
    return;
  }
  if (phase_ == Phase::Off) {
    if (line_ && line_->gondola && car_ >= 0) {   // out of the open doors, onto the platform while the cabin creeps on
      const bool done = stepper_.tick(*line_, dt, [&](double x, double z, double y) { return world_.groundHeight(x, z, y); });
      player_.scriptTo(stepper_.root, stepper_.heading, std::min(stepper_.speed, 1.6), false);
      speed_ = 0.9;
      if (done) { car_ = -1; onPlat_ = true; t_ = 0; crowd_.hold(-1, -1); }
      return;
    }
    stepper_.fade(dt);
    const dvec3 w = way_[at_];
    if (go(dvec3(w.x, 0, w.z), w.y, dt) || t_ > 30) {
      if (++at_ >= way_.size() || t_ > 30) {
        if (skisAfter_ && !player_.skisOn) { phase_ = Phase::GearOn; player_.scriptTo(player_.pos, player_.heading, 0, false); player_.changeSkis(false); if (!player_.changing()) { phase_ = Phase::None; player_.release(0); } }
        else { phase_ = Phase::None; player_.release(speed_); }
      }
    }
    return;
  }
  LiftLine& l = *line_;
  const int li = int(&l - lifts_.lines().data());
  const double target = Lifts::boardTarget(l, up_, false), L2 = 2 * l.L;
  if (phase_ == Phase::Gear) {   // the skis off by hand, in front of the ramp
    if (gearDue_) { gearDue_ = false; player_.scriptTo(stood(), player_.heading, 0, true); player_.changeSkis(true); }
    player_.changeTick(dt);
    crowd_.at(mine());
    if (!player_.changing()) { if (player_.skisOn) player_.setSkisOn(false); phase_ = up_ && !shared_ ? Phase::Queue : Phase::Wait; t_ = 0; }
    return;
  }
  auto timeTo = [&](int i) { return l.travelTime(l.s[size_t(i)], pm(target - l.s[size_t(i)], L2)); };
  if (l.gondola && up_ && !shared_ && phase_ != Phase::Load) { toCabin(dt); return; }
  // how long the way onto the mat takes you, and the car that is at the line just after that
  double walk = LiftCrowd::LEAD;
  if (!l.gondola) {
    const dvec2 a = mine(), w = into(load_), g = through(false, a, w);
    // (from where you wait, or out through your gate, round the curve onto the mat)
    const bool gate = crowd_.before() > 0;
    walk = (gate ? glm::length(g - a) / 1.7 : 0.0) + LiftCrowd::LoadArc::make(gate ? g : into(wait_), gate ? PI : wrapPi(CHAIR_WAIT), w).length() / 1.45 + 1.3;
  }
  if (phase_ == Phase::Queue) {
    const dvec2 me = mine(), at = crowd_.place(), to = through(l.gondola, me, at);
    crowd_.at(me);
    eta_ = 0;
    const double far = glm::length(at - me);
    if (far > 0.22) go(local(to.x, to.y), l.gondola ? std::min(1.45, 0.5 + far) : std::min(3.4, 0.7 + far * 0.8), dt);
    else {
      stand(l.gondola ? yaw_ + (at.x < -5.4 && at.y > -6 ? PI / 2 : 0) : yaw_ + PI);
      if (crowd_.ahead() < (l.gondola ? l.seatCount() : std::min(2, (l.seatCount() + 1) / 2))) { phase_ = Phase::Wait; t_ = 0; }   // (a seat for you in the next car)
    }
    return;
  }
  if (phase_ == Phase::Wait) {
    // (in your place in the queue while there are people before you: you all go together)
    const bool queue = up_ && !shared_;
    const dvec2 me = mine(), w = queue && crowd_.ahead() > 0 ? crowd_.place() : into(wait_);
    const double far = glm::length(w - me);
    if (queue) crowd_.at(me);
    const int before = shared_ ? rank_ : crowd_.before();
    if (up_ && l.gondola && car_ >= 0 && before > 0 && (shared_ ? timeTo(car_) < LiftCrowd::LEAD + LiftCrowd::EARLY || pm(l.s[size_t(car_)] - target, L2) < 8 : queue && crowd_.called())) {   // those before you step in: along beside the doors, then you
      double past = pm(l.s[size_t(car_)] - target, L2);
      const double v = std::max(0.1, l.speedAt(l.s[size_t(car_)]));
      eta_ = past < 8 ? -past / v : timeTo(car_);
      sceneCar_ = car_;
      if (sceneT_ > 90) sceneT_ = 0;
      const double left = eta_ - (LiftCrowd::LEAD - LiftCrowd::TURN * before);
      const dvec3 b = LiftCrowd::beside(l, size_t(car_), std::max(0.0, left), seatNo());
      const double d = std::hypot(b.x - player_.pos.x, b.z - player_.pos.z);
      if (left <= 0 && (d < 0.45 || left < -1.5)) { phase_ = Phase::Load; t_ = 0; stepper_.stop(); crowd_.go(); return; }
      if (d > 0.12) go(b, std::clamp(d / std::max(0.4, left) + 0.4, 0.8, 1.9), dt); else stand(yaw_ + PI / 2);
      return;
    }
    if (far > 0.25) { const dvec2 to = through(l.gondola, me, w); go(local(to.x, to.y), l.gondola ? 1.5 : 2.2, dt); if (shared_) eta_ = timeTo(car_); return; }
    if (car_ < 0) {   // the next one there is time for that nobody else is on their way to
      double best = 1e18;
      for (size_t i = 0; i < l.s.size(); i++) {
        const double d = pm(target - l.s[i], L2);
        if (d > L2 * 0.5 || (up_ && crowd_.taken(li, int(i)))) continue;
        const double t = timeTo(int(i));
        if (t > walk + (l.gondola ? 1.2 : 0) && t < best) { best = t; car_ = int(i); }
      }
      if (car_ >= 0 && up_) crowd_.take(car_);
    }
    if (crowd_.ahead() > 0 && queue) stand(l.gondola ? yaw_ + (me.x < -5.4 && me.y > -6 ? PI / 2 : 0) : yaw_ + PI);
    else stand(l.gondola ? yaw_ + PI / 2 : yaw_ + CHAIR_WAIT);
    if (car_ < 0) return;
    eta_ = timeTo(car_);
    sceneCar_ = car_;
    if ((!l.gondola || eta_ < 3.4) && sceneT_ > 90) sceneT_ = 0;   // (the scene begins as the cabin comes round the wheel; at a chair as soon as you stand there)
    if (eta_ > L2 / 8) { car_ = -1; crowd_.drop(); return; }   // (it went by)
    if (eta_ < walk && !(queue && l.gondola && crowd_.ahead() > 0)) { crowd_.go(); phase_ = Phase::Load; t_ = 0; arcOn_ = false; stepper_.stop(); if (sceneT_ > 90) sceneT_ = 0; }
    return;
  }
  eta_ = timeTo(car_);
  if (l.gondola) {   // through the open doors while the cabin creeps on
    if (!stepper_.on) stepper_.in(l, size_t(car_), player_.pos, player_.heading, seatNo(), 1 + 0.25 * std::clamp((pm(l.s[size_t(car_)] - target + l.L, L2) - l.L + 1.6) / 2.4, 0.0, 1.0));   // (a cabin further on: a little quicker, its doors will close)
    const bool done = stepper_.tick(l, dt, [&](double x, double z, double y) { return world_.groundHeight(x, z, y); });
    player_.scriptTo(stepper_.root, stepper_.heading, std::min(stepper_.speed, 1.6), false);
    if (!done) return;
  } else {
    // onto the mat, facing up the line; the car comes from behind
    const dvec2 me = mine(), at = into(load_), to = through(false, me, at);
    if (!arcOn_ && to != at && me.y > to.y + 0.3) go(local(to.x, to.y), 1.9, dt);
    else {
      if (!arcOn_) { arc_ = LiftCrowd::LoadArc::make(me, wrapPi(player_.heading - yaw_), at); arcS_ = 0; arcOn_ = true; }
      const double left = arc_.length() - arcS_;
      if (left > 0.02) {
        // (in time for the chair, slowing down gently onto your place)
        const double want = std::clamp(left / std::max(0.5, eta_ - 1.1), 0.9, 2.2) * std::min(1.0, 0.15 + left / 0.9);
        speed_ += std::clamp(want - speed_, -3.0 * dt, 2.0 * dt);
        arcS_ = std::min(arc_.length(), arcS_ + speed_ * dt);
        dvec2 q; double h = wrapPi(player_.heading - yaw_);
        arc_.at(std::min(arc_.length(), arcS_ + 0.22 * speed_), q, h);   // (the body a moment ahead of the bend: it begins and ends softly)
        const double was = player_.heading, rate = std::clamp(wrapPi(yaw_ + h - was) * 6.0, -3.0, 3.0);
        turnV_ += std::clamp(rate - turnV_, -9.0 * dt, 9.0 * dt);
        const double dh = turnV_ * dt;
        arc_.at(arcS_, q, h);
        const dvec3 P = local(q.x, q.y);
        player_.scriptTo(dvec3(P.x, world_.groundHeight(P.x, P.z), P.z), was + dh, speed_, player_.skisOn);
      } else stand(yaw_);
    }
    glance_ += std::clamp((eta_ < 2.6 && eta_ > 0.45 ? 1.0 : 0.0) - glance_, -dt / 0.45, dt / 0.5);
    squat_ += std::clamp((eta_ < 0.5 || eta_ > L2 / 8 ? 1.0 : 0.0) - squat_, -dt / 0.3, dt / 0.45);
  }
  // (a chair: as its edge comes up against the back of your knees)
  const double past = pm(l.s[size_t(car_)] - target + (l.gondola ? 0 : 0.36), L2);
  const bool here = past < L2 * 0.5 && past < 6;
  if (here) {
    auto f = std::move(onSeat_);
    const int c = car_;
    seated();
    if (f) f(c);
  } else if (past < L2 * 0.5 && past >= 6 && !shared_) { car_ = -1; crowd_.drop(); phase_ = Phase::Wait; t_ = 0; sceneT_ = 99; }
}

// (Dec 30 2026, the user: "when I was getting on the gondola there were like 3 empty ones and only then I took one, make it so
// the next one with space": one strolled to a fixed spot first, and only a cabin that had not reached the platform yet counted;
// they come every five seconds) Straight to the doors of the first cabin that still stands open when you get there and has a
// seat left, whoever waits before you first.
void LiftBoarding::toCabin(double dt) {
  LiftLine& l = *line_;
  const int li = int(&l - lifts_.lines().data());
  const double target = Lifts::boardTarget(l, true, false), L2 = 2 * l.L, v = std::max(0.1, l.speedAt(target));
  constexpr double WALK = 2.2, LAST = 1.45;   // (m/s; how far past the line a cabin's doors stay open long enough to step in)
  const dvec2 me = mine();
  crowd_.at(me);
  auto way = [&](const dvec2& to) { dvec2 p = me; double w = 0; for (int k = 0; k < 8; k++) { const dvec2 q = through(true, p, to); w += glm::length(q - p); p = q; if (q == to) break; } return w; };
  auto past = [&](int i) { const double p = pm(l.s[size_t(i)] - target, L2); return p > l.L ? p - L2 : p; };
  struct Plan { double wait = 1e9; int seat = -1; dvec3 at{0}; };
  auto plan = [&](int i) {
    Plan P;
    const double p = past(i);
    if (p > LAST || p < -26) return P;
    double after = -1e9;
    const bool mineToo = car_ == i && crowd_.called();
    const int seat = mineToo ? seat_ : crowd_.freeSeat(li, i, l.seatCount(), after), before = crowd_.before();
    if (seat < 0 || (!mineToo && (before >= l.seatCount() || (before > 0 && crowd_.filled(li, i))))) return P;
    const double first = std::max(-p / v - (LiftCrowd::LEAD - LiftCrowd::TURN * before), mineToo ? -1e9 : after);
    double w = std::max(0.0, first);
    for (int k = 0; k < 5; k++) { P.at = LiftCrowd::beside(l, size_t(i), w, seat); w = std::max({0.0, first, (way(into(P.at)) - 0.3) / WALK}); }
    if (p + v * w > LAST) return P;
    P.wait = w; P.seat = seat;
    return P;
  };
  Plan P;
  if (car_ >= 0) { P = plan(car_); if (P.seat < 0) { car_ = -1; crowd_.drop(); } }
  if (car_ < 0) {
    for (size_t i = 0; i < l.s.size(); i++) if (const Plan q = plan(int(i)); q.seat >= 0 && q.wait < P.wait) { P = q; car_ = int(i); }
    if (car_ >= 0) crowd_.take(car_);
  }
  left_ = 99;
  if (car_ < 0) {   // (nothing in reach yet: up the queue)
    phase_ = Phase::Queue; eta_ = 0;
    const dvec2 at = crowd_.place(), to = through(true, me, at);
    const double far = glm::length(at - me);
    if (far > 0.22) go(local(to.x, to.y), std::min(WALK, 0.5 + far), dt); else stand0(yaw_ + (at.x < -5.4 && at.y > -6 ? PI / 2 : 0), dt);
    return;
  }
  seat_ = P.seat; left_ = P.wait;
  phase_ = Phase::Wait; eta_ = std::max(0.0, -past(car_) / v); sceneCar_ = car_;
  if (P.wait < 3.4 && sceneT_ > 90) sceneT_ = 0;   // (the scene begins as you walk up to it)
  const bool queue = crowd_.before() > 0 && !crowd_.called() && P.wait > 2.0;   // (in your place while there are people before you)
  const dvec2 b = queue ? crowd_.place() : into(P.at), to = through(true, me, b);
  const double d = way(b);
  if (P.wait <= 0.02 && d < 0.5) { crowd_.go(); phase_ = Phase::Load; t_ = 0; stepper_.stop(); return; }
  if (d > 0.12) go(local(to.x, to.y), queue ? std::min(WALK, 0.5 + d) : std::clamp(d / std::max(0.4, P.wait) + 0.35, 0.8, WALK), dt); else stand0(yaw_ + PI / 2, dt);
}
void LiftBoarding::stand0(double heading, double dt) { speed_ = 0; const double h = turned(heading, 1.35, dt); player_.scriptTo(stood(), h, 0, player_.skisOn); }
dvec3 LiftBoarding::stood() const { const dvec3& p = player_.pos; return dvec3(p.x, floor_ > -1e29 ? floor_ : world_.groundHeight(p.x, p.z), p.z); }

// (you are on it at once; how the body gets down there is the figure's own: SkierRig::easeSeat)
dvec3 LiftBoarding::seat(const dvec3& s, double) { return s; }

bool LiftBoarding::scene(Camera& cam, double dt) {
  sceneOn_ = false;
  if (after_ < 90) after_ += dt;
  if (sceneT_ > 90 || !sceneLine_) return false;
  sceneT_ += dt;
  const LiftLine& l = *sceneLine_;
  // (over when you sit and the car is on its way; at the top once you stand on the platform)
  // (from behind you: a cabin is watched out of its hall, so the camera never goes through the machine and the roof)
  // (a chair: from in front, until the view behind you is clear of the roof as well)
  const bool watch = !sceneTop_ && player_.view != Player::View::First && sceneCar_ >= 0 && sceneCar_ < int(l.s.size()) && l.endDist(l.s[size_t(sceneCar_)]) < l.loopAt(l.gondola ? 18 : 17) && after_ < (l.gondola ? 24 : 12);
  if (after_ < 90 ? after_ > (l.gondola ? 1.9 : 2.3) && !watch : sceneT_ > (phase_ == Phase::Off ? 2.8 : l.gondola ? 14 : 24)) { sceneT_ = after_ = 99; return false; }
  if (phase_ == Phase::None && after_ > 90) { sceneT_ = 99; return false; }
  LiftBoarding t(player_, world_, lifts_, crowd_);
  t.frame(l, !sceneTop_);
  const double g = world_.groundHeight(t.local(0, 0).x, t.local(0, 0).z);
  dvec3 eye, at = player_.renderPos + dvec3(0, l.gondola ? 1.15 : 0.95, 0);
  if (player_.mode == PlayerMode::Sit) at.y = player_.renderPos.y + 0.35;
  if (!l.gondola) {   // (past the end of the roof's slatted side: you, the mat and the chair coming round; then it rides along in front of you)
    if (phase_ == Phase::Off) {   // (off at the top: from the free side ahead of you, the chair going away round the wheel)
      eye = t.local(l.cfg.side + 4.3, -4.6); eye.y = world_.groundHeight(eye.x, eye.z) + 1.5;
    } else {
    const double z = liftgeo::LOAD_Z + 3.7, on = after_ < 90 ? std::max(0.0, t.into(player_.renderPos).y + 4.2 - z) : 0.0;
    eye = t.local(-0.85 - 0.2 * std::min(on, 3.0), z + on); eye.y = std::max(g + 1.6, world_.groundHeight(eye.x, eye.z) + 1.2);
    if (after_ < 90) eye.y = std::max(eye.y, g + 1.6 + (player_.renderPos.y + 0.5 - g - 1.6) * std::min(1.0, on / 3.0));
    // (somebody else's chair swings past half a metre away: the view goes up over it like a crane, and down again for yours)
    double near = 99;
    for (size_t c = 0; c < l.pos.size(); c++) if (int(c) != sceneCar_) near = std::min(near, std::hypot(l.pos[c].x - eye.x, l.pos[c].z - eye.z));
    const double k = std::clamp((5.4 - near) / 3.0, 0.0, 1.0);
    eye.y += 1.6 * k * k * (3 - 2 * k);
    }
    cam.fovY = 54;
  }
  else {
    const bool out = phase_ == Phase::Off;
    eye = out ? t.local(7.35, -2.6) : t.local(-7.35, 4.3);
    eye.y = t.oy_ + gondgeo::DECK + 1.72; cam.fovY = 58;
    if (sceneCar_ >= 0 && sceneCar_ < int(l.pos.size())) { const dvec3 c = l.pos[size_t(sceneCar_)] - dvec3(0, 1.9, 0); const double k = glm::length(c - at) < 9 ? 0.4 : 0.0; at = at * (1 - k) + c * k; }
  }
  // (the look follows softly)
  if (sceneT_ <= dt * 1.5) sceneAt_ = at; else sceneAt_ += (at - sceneAt_) * (1 - std::exp(-dt * 5));
  cam.lookAt(eye, sceneAt_);
  cam.nearZ = 0.1f;
  sceneOn_ = true;
  return true;
}

// the ride's cameras: each holds a while beside, behind or in front of you; looking round yourself takes over at once
bool LiftBoarding::camera(Camera& cam, double dt, bool looking) {
  LiftLine* l = lifts_.rideLine();
  if (!l) return false;
  rideT_ += dt;
  lookT_ = looking ? 0 : lookT_ + dt;
  if (lookT_ < 5) { camOn_ = false; return false; }
  const dvec3 S = player_.renderPos, f(std::sin(player_.heading), 0, std::cos(player_.heading));
  // (away from the line: the side the hanger is on)
  const dvec3 c = l->B + dvec3(l->dir.x, 0, l->dir.y) * glm::dot(dvec2(S.x - l->B.x, S.z - l->B.z), l->dir);
  dvec3 out(S.x - c.x, 0, S.z - c.z);
  out = glm::length(out) > 0.5 ? glm::normalize(out) : dvec3(f.z, 0, -f.x);
  const double g = l->gondola ? 1.55 : 1;
  int k;
  double u;
  if (rideT_ < 6.5) { k = 0; u = rideT_ / 6.5; }
  else { const double t = (rideT_ - 6.5) / 8.0; k = 1 + int(t) % 5; u = t - std::floor(t); }
  dvec3 p, q;
  const dvec3 up(0, 1, 0);
  switch (k) {
    case 0: p = S + out * (5.6 * g) + f * (3.4 * g - 2.0 * u) + up * (0.5 + 0.8 * u); q = S + up * 0.5; break;
    case 1: p = S - f * (6.2 * g) + out * (1.9 * g) + up * (1.9 + 0.7 * u); q = S + f * 8.0 + up * 0.2; break;
    case 2: p = S + f * (4.6 * g) - out * (1.2 * g - 1.6 * u) + up * 0.35; q = S + up * 0.35; break;
    case 3: p = S + out * (17 * g) - f * (5 - 10 * u) + up * 4.0; q = S + f * 2.0; break;
    case 4: p = S + out * (4.2 * g) - f * (3.0 * g) + up * 0.9; q = S + f * (3.0 + 2 * u) + up * 0.2 - out * 0.5; break;
    default: p = S + f * (9 * g) + out * (5.0 * g) + up * (4.6 - 1.2 * u); q = S + up * 0.1; break;
  }
  p.y = std::max(p.y, world_.groundHeight(p.x, p.z, p.y + 2) + 1.0);
  shot_ = k; camOn_ = true;
  cam.lookAt(p, q);
  cam.fovY = k == 3 ? 46 : 58;
  cam.nearZ = 0.1f;
  return true;
}

} // namespace sl
