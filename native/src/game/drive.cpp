#include "game/drive.h"
#include "game/cabin.h"
#include "game/carconfigui.h"
#include "game/scenefx.h"
#include "core/log.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr double G = 9.81;
constexpr double UNSTUCK_V = 5 / 3.6, UNSTUCK_CD = 10, REST_SLACK = 0.15;
// the steering wheel turns this many times as far as the front wheels: a good turn and a quarter to full lock, as in a real
// car (until Jan 1 2027 it stopped after 100 degrees; the user: "the steering wheel doesn't turn realistic")
constexpr double STEER_RATIO = 12.0, WHEEL_FAST = 7.4;   // (rad/s: as fast as two hands turn it)

} // namespace

void Drive::init() {
  for (const auto& p : t_.parked) {
    Parked e;
    e.name = p.name; e.spec = t_.car(p.name); e.vm = models_.car(p.name);
    if (!e.spec || !e.vm) continue;
    e.x = p.pos.x; e.y = p.pos.y; e.z = p.pos.z; e.yaw = p.yaw; e.length = p.length;
    e.paint = paintForIndex(uint32_t(parked.size()) * 31u + 7u);   // (Phase 7: parking.js paints its cars)
    e.uid = nextUid_++;
    parked.push_back(e);
  }
  // (carrental.js: the cars for sale stand inside the hall only, on their turntables (game/showroom); the car park
  // beside it holds the cars you own: addOwned / freeBay)
  SL_INFO("drive: %zu parked cars", parked.size());
}

// ---------------------------------------------------------------- getting in
std::string Drive::prompt(const dvec3& pos, bool canUse) {
  if (d_.on || !canUse) return "";
  double bd = 1e9;
  const Parked* best = nullptr;
  for (const Parked& e : parked) {
    if (e.driving) continue;
    double dx = pos.x - e.x, dz = pos.z - e.z;
    if (std::fabs(dx) > 8 || std::fabs(dz) > 8) continue;
    double lx = dx * std::cos(e.yaw) - dz * std::sin(e.yaw), lz = dx * std::sin(e.yaw) + dz * std::cos(e.yaw);
    double d = std::hypot(std::max(0.0, std::fabs(lx) - 0.95), std::max(0.0, std::fabs(lz) - e.length / 2));
    if (d < 2.2 && d < bd) { bd = d; best = &e; }
  }
  if (!best) return "";
  if (best->wrecked) return best->spec->label + " - wrecked";
  if (!best->owned) return "Buy a car at the Autohaus in Legacy Village";
  if (locked) { std::string why = locked(*best); if (!why.empty()) return why; }
  return "Drive " + best->spec->label;
}

bool Drive::interact(const dvec3& pos) {
  if (d_.on) return false;
  int bi = -1;
  double bd = 1e9;
  for (size_t i = 0; i < parked.size(); i++) {
    const Parked& e = parked[i];
    if (e.driving) continue;
    double dx = pos.x - e.x, dz = pos.z - e.z;
    double lx = dx * std::cos(e.yaw) - dz * std::sin(e.yaw), lz = dx * std::sin(e.yaw) + dz * std::cos(e.yaw);
    double d = std::hypot(std::max(0.0, std::fabs(lx) - 0.95), std::max(0.0, std::fabs(lz) - e.length / 2));
    if (d < 2.2 && d < bd) { bd = d; bi = int(i); }
  }
  if (bi < 0 || parked[size_t(bi)].wrecked) return false;
  Parked& e = parked[size_t(bi)];
  if (!e.owned) return false;
  if (locked && !locked(e).empty()) return false;
  return enter(bi);
}

int Drive::debugCar(const std::string& model) {
  for (size_t i = 0; i < parked.size(); i++) if (parked[i].owned && parked[i].name == model && parked[i].plate.rfind("SL TEST", 0) == 0) return int(i);
  return addOwned(model, "SL TEST" + std::to_string(parked.size() % 10), 0);
}
bool Drive::freeBay(double& x, double& z, double& yaw) const {
  const Lot* lot = nullptr;
  for (const Lot& L : t_.lots) if (L.impound) { lot = &L; break; }
  if (!lot) return false;
  std::vector<Bay> bays = lot->bays;
  if (bays.empty())
    for (double side : {-1.0, 1.0})
      for (double u = -lot->hw + 1.6; u <= lot->hw - 1.6; u += 2.6) {
        double v = side * (lot->hd - 2.85);
        bays.push_back({lot->x + lot->ux * u + lot->vx * v, lot->z + lot->uz * u + lot->vz * v, -lot->vx * side, -lot->vz * side});
      }
  // a bay nobody stands in (impound.js freeBay), the nearest the Autohaus first (impound.js byDoor: your bay is the one
  // nearest the hall's door)
  if (t_.hasAutohaus) {
    const double ax = t_.autohaus.x + t_.autohausDir.x * 8, az = t_.autohaus.z + t_.autohausDir.y * 8;   // (its yard, in front of the doors)
    std::stable_sort(bays.begin(), bays.end(), [&](const Bay& a, const Bay& b) { return std::hypot(a.x - ax, a.z - az) < std::hypot(b.x - ax, b.z - az); });
  }
  for (size_t k = 0; k < bays.size(); k++) {
      const Bay& b = bays[k];
      bool taken = false;
      for (const Parked& e : parked) taken = taken || (!e.driving && std::hypot(e.x - b.x, e.z - b.z) < 2.0);
      if (taken) continue;
      x = b.x; z = b.z; yaw = std::atan2(b.hx, b.hz);
      return true;
    }
  return false;
}
int Drive::addOwned(const std::string& model, const std::string& plate, double damage) {
  const CarSpec* spec = t_.car(model);
  const VehicleModel* vm = models_.car(model);
  if (!spec || !vm) return -1;
  Parked e;
  e.name = model; e.spec = spec; e.vm = vm; e.owned = true; e.plate = plate; e.damage = damage; e.length = spec->length;
  double x = t_.autohaus.x + 6, z = t_.autohaus.z + 6, yaw = 0;
  freeBay(x, z, yaw);
  e.x = x; e.z = z; e.yaw = yaw; e.y = world_.height(x, z) + 0.03;
  e.uid = nextUid_++;
  parked.push_back(e);
  // (its cockpit model and its instruments made now, at the load or the purchase, not in the frame you get in: ~175 ms)
  // (Dec 30 2026, the user: "main important thing is no stutters": "Buy" stood still for 0.7 s. Once the game runs a
  // worker thread makes them, from the moment you open the car's page)
  if (models_.late) { fetch(model); return int(parked.size()) - 1; }
  const VehicleModel* full = models_.full(model);
  if (!cockpit_) cockpit_ = std::make_unique<Cockpit>(models_, world_, t_);
  if (!d_.on) cockpit_->use(model, full);
  return int(parked.size()) - 1;
}
void Drive::readyInstruments() {
  if (!cockpit_) cockpit_ = std::make_unique<Cockpit>(models_, world_, t_);
  cockpit_->ready();
}
void Drive::fetch(const std::string& model) {
  readyInstruments();
  models_.fetchFull(model, [c = cockpit_.get(), model](gfx::Device& dev, const VehicleModel* vm, AssetManager& assets) { c->prepare(model, vm, dev, &assets); });
}
void Drive::dress(int idx, const std::string& paint, const std::string& rims) {
  if (idx < 0 || size_t(idx) >= parked.size()) return;
  Parked& e = parked[size_t(idx)];
  e.paint = paintColor(paint);
  if (const VehicleModel* vm = models_.dressed(e.vm, e.paint.w > 0 ? carPaintOf(paint).finish : -1, rims)) e.vm = vm;
}
int Drive::nearestOwned(const dvec3& p) const {
  int bi = -1;
  double bd = 1e18;
  for (size_t i = 0; i < parked.size(); i++) if (parked[i].owned && !parked[i].wrecked) { double d = std::hypot(parked[i].x - p.x, parked[i].z - p.z); if (d < bd) { bd = d; bi = int(i); } }
  return bi;
}

bool Drive::enter(int idx) {
  if (d_.on || idx < 0 || size_t(idx) >= parked.size()) return false;
  Parked& e = parked[size_t(idx)];
  e.driving = true;
  d_ = D{};
  d_.on = true; d_.e = idx; d_.spec = e.spec;
  // (drive.js: the full-detail model, its interior, for the car you drive, when there is one)
  fullVm_ = models_.full(e.name);
  if (!cockpit_) cockpit_ = std::make_unique<Cockpit>(models_, world_, t_);
  cockpit_->use(e.name, fullVm_);
  d_.x = e.x; d_.z = e.z; d_.y = e.y; d_.yaw = e.yaw;
  d_.wheelBase = std::max(2.4, e.length * 0.6); d_.half = e.length / 2; d_.w = e.spec->size.x;
  d_.offT = 0.6;
  // the drag that lets it reach its top speed and no more, from the most its gears give there
  d_.dyn = &carDyn(e.name);
  d_.rpm = d_.dyn->idle;
  double topF = 0;
  for (int g = 0; g < d_.dyn->gears; g++) { const double n = d_.dyn->rpmAt(g, e.spec->top); if (n <= d_.dyn->red * 1.03) topF = std::max(topF, d_.dyn->thrust(g, n)); }
  if (topF <= 0) topF = d_.dyn->power * 0.88 / e.spec->top;
  topF = std::min(topF, e.spec->mass * e.spec->accel) - 0.015 * e.spec->mass * G;
  d_.dragC = std::max(200.0, topF) / (e.spec->top * e.spec->top);
  camReady_ = false; camPlaced_ = false; lookYaw_ = 0; lookPitch_ = -0.05;
  wheelA_ = wheelV_ = 0;
  settle();
  return true;
}

// drive.js exitSpot: beside the driver's door (the car's left), else the other side, behind, in front, at the corners:
// the first where you can stand and that nothing stands before (a fence right beside the door)
bool Drive::exitSpot(double cx, double cz, double yaw, double w, double half, int own, dvec3& out) const {
  const double fx = std::sin(yaw), fz = std::cos(yaw), lx = fz, lz = -fx, sd = w / 2, en = half;
  const double spots[10][4] = {   // (along the car and to its left: where you step from, where you stand)
    {0.4, sd, 0.4, sd + 0.9}, {0.4, -sd, 0.4, -(sd + 0.9)}, {0.4, sd, 0.4, sd + 0.5}, {0.4, -sd, 0.4, -(sd + 0.5)}, {-en, 0, -(en + 1.0), 0}, {en, 0, en + 1.0, 0},
    {-en, sd - 0.3, -(en + 0.8), sd + 0.3}, {-en, -(sd - 0.3), -(en + 0.8), -(sd + 0.3)}, {en, sd - 0.3, en + 0.8, sd + 0.3}, {en, -(sd - 0.3), en + 0.8, -(sd + 0.3)}};
  const auto at = [&](double a, double l) { return dvec2(cx + lx * l + fx * a, cz + lz * l + fz * a); };
  for (const auto& s : spots) {
    const dvec2 from = at(s[0], s[1]), to = at(s[2], s[3]);
    if (!clearAt(to.x, to.y, std::fabs(s[3]) > sd + 0.7 || s[3] == 0 ? 0.4 : 0.32, own)) continue;
    bool way = true;
    for (int k = 1; k <= 6 && way; k++) { const dvec2 q = glm::mix(from, to, k / 7.0); way = clearAt(q.x, q.y, 0.06, own); }
    if (way) { out = dvec3(to.x, to.y, yaw); return true; }
  }
  const dvec2 q = at(0.4, sd + 0.9);
  out = dvec3(q.x, q.y, yaw);
  return false;
}

bool Drive::exit(dvec3& out) {
  if (!d_.on || d_.offT > 0 || d_.crash || speed() > 2.0) return false;
  Parked& e = parked[size_t(d_.e)];
  {   // (it stays as it stands: level on the flat, along the slope on a slope)
    dvec2 at[4]; double g[4]; CarSprings s;
    wheelsAt(at, g); s.rest(at, g);
    e.x = d_.x; e.z = d_.z; e.y = s.y + 0.03; e.yaw = d_.yaw; e.pitch = s.pitch; e.roll = s.roll; e.driving = false;
  }
  if (e.smoke) e.smoke->clear();   // (drive.js park: parked, no more steam)
  exitSpot(d_.x, d_.z, d_.yaw, d_.w, d_.half, d_.e, out);
  d_.on = false;
  return true;
}

// drive.js wreckOut: out beside the wreck (the side that's up); the car stays as it lies (its pose kept) until it is
// towed, a wreck the traffic queues behind / steers round
bool Drive::wreckOut(dvec3& out) {
  if (!d_.on || !wreckDone_) return false;
  wreckDone_ = false;
  Parked& e = parked[size_t(d_.e)];
  e.wreckM = carMatrix(); e.wreckPose = true; e.wrecked = true; e.wreckT = 0;
  e.x = d_.x; e.z = d_.z; e.y = world_.groundHeight(d_.x, d_.z, d_.y + 1) + 0.03; e.yaw = d_.yaw; e.driving = false;
  double sg = d_.crashRollTo > 0.1 ? -1 : 1;   // (on its left side: out to the right)
  if (std::fabs(d_.crashRollTo) < 0.1) {   // (on its wheels: the side that is free)
    auto open = [&](double g) { for (double r : {0.4, 0.9, 1.4}) if (!clearAt(d_.x + std::cos(d_.yaw) * g * (d_.w / 2 + r), d_.z - std::sin(d_.yaw) * g * (d_.w / 2 + r), 0.3, d_.e)) return false; return true; };
    if (!open(sg) && open(-sg)) sg = -sg;
  }
  const double sx = std::cos(d_.yaw) * sg, sz = -std::sin(d_.yaw) * sg;
  out = dvec3(d_.x + sx * (d_.w / 2 + 1.4), d_.z + sz * (d_.w / 2 + 1.4), d_.yaw + PI / 2 * sg);
  d_.on = false; d_.crash = false; d_.crashRoll = d_.crashRollTo = 0; d_.vx = d_.vz = 0;
  return true;
}

void Drive::seat(dvec3& pos, dvec3& fwd) const {
  double fx = std::sin(at_.yaw), fz = std::cos(at_.yaw), lx = fz, lz = -fx;
  fwd = dvec3(fx, 0, fz);
  // (drive.js updateSeat) you sit on the seat's cushion against its backrest (carpeople.js seatHip, the model's own
  // seat; the rig's hip is 0.1 m above its seat point), the seat slid forward where the wheel would be out of reach
  three::V3 hip;
  if (d_.on && carSeatHip(carTemplate(), 0.1, 0.42, hip)) {
    pos = dvec3(carMatrix() * glm::dvec4(hip.x, hip.y - 0.1, hip.z, 1));
    return;
  }
  // (a car without seat hints) the driver's seat (cars.js driverEye: left front, behind the wheel)
  double sideOff = d_.w * 0.19, along = d_.half * 0.05;
  pos = dvec3(at_.x + lx * sideOff + fx * along, at_.y + 0.32, at_.z + lz * sideOff + fz * along);
}

glm::dmat4 Drive::carMatrix() const {
  // (as addDraw draws it: on its springs (pitch, roll), rolled over in a crash)
  glm::dmat4 R = glm::rotate(glm::dmat4(1), at_.yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), at_.pitch, dvec3(1, 0, 0)) *
                 glm::rotate(glm::dmat4(1), at_.roll + at_.over, dvec3(0, 0, 1));
  if (at_.over != 0) {
    // (drive.js updateBody) rolling over: round its own middle, resting on whichever side is down (on its roof the
    // body stands on its roof, not sunk to the roof line in the snow)
    const double cr = at_.over, h2 = (d_.e >= 0 && parked[size_t(d_.e)].vm ? parked[size_t(d_.e)].vm->size.y : 1.5) / 2;
    const double rest = std::fabs(std::cos(cr)) * h2 + std::fabs(std::sin(cr)) * (d_.w / 2);
    const dvec3 off = dvec3(R * glm::dvec4(0, h2, 0, 0));
    return glm::translate(glm::dmat4(1), dvec3(at_.x - off.x, at_.y + rest - off.y, at_.z - off.z)) * R;
  }
  return glm::translate(glm::dmat4(1), dvec3(at_.x, at_.y + 0.02, at_.z)) * R;
}

// (along a guard rail and just after it: never higher than the road, two metres in from the beam. On the bank of snow behind it
// a car at 140 km/h stood a metre up in the air)
double Drive::footing(double x, double z, double y) const {
  const double g = world_.groundHeight(x, z, y);
  if (d_.footT <= 0) return g;
  const double in = 2.0 - ((x - scrapeAt_.x) * scrapeN_.x + (z - scrapeAt_.z) * scrapeN_.z);
  return in > 0 ? std::min(g, world_.groundHeight(x + scrapeN_.x * in, z + scrapeN_.z * in, y) + 0.04) : g;
}

// where its wheels stand (the car's frame) and the ground under each
void Drive::wheelsAt(dvec2 at[4], double ground[4], double* line) const {
  const D& d = d_;
  const double wb = d.wheelBase / 2, tr = d.w / 2 - 0.15, fx = std::sin(d.yaw), fz = std::cos(d.yaw), lx = fz, lz = -fx;
  at[0] = dvec2(tr, wb); at[1] = dvec2(-tr, wb); at[2] = dvec2(tr, -wb); at[3] = dvec2(-tr, -wb);
  const VehicleModel* vm = fullVm_ ? fullVm_ : d.e >= 0 ? parked[size_t(d.e)].vm : nullptr;
  if (vm && vm->split()) for (const auto& w : vm->wheels) at[w.at()] = dvec2(w.c.x, w.c.z);
  for (int i = 0; i < 4; i++) ground[i] = footing(d.x + fx * at[i].y + lx * at[i].x, d.z + fz * at[i].y + lz * at[i].x, d.y + 1);
  if (!line) return;
  // the road's line along the left and the right wheels, laid over more of it the faster you go (a sixth of a second each way)
  const double v = std::hypot(d.vx, d.vz), k = smoothstep(1.5, 7.0, v), reach = clamp(v * 0.17, 1.3, 9.0);
  for (int i = 0; i < 4; i++) line[i] = ground[i];
  if (k <= 0 || d.footT > 0) return;
  constexpr int N = 13;
  for (int s = 0; s < 2; s++) {
    const double zf = at[s].y, zr = at[s + 2].y, xs = (at[s].x + at[s + 2].x) / 2, z0 = zr - reach, gap = (zf - zr + 2 * reach) / (N - 1);
    const double mid = (ground[s] + ground[s + 2]) / 2, up = clamp((ground[s] - ground[s + 2]) / std::max(0.5, zf - zr), -0.5, 0.5);
    double h[N];
    for (int j = 0; j < N; j++) {
      const double z = z0 + gap * j, a = std::fabs(z - (zf + zr) / 2), plain = mid + up * (z - (zf + zr) / 2);
      h[j] = clamp(footing(d.x + fx * z + lx * xs, d.z + fz * z + lz * xs, plain + 1), plain - 0.08 - 0.14 * a, plain + 0.08 + 0.14 * a);   // (a wall, a drop beside the road: not the road's line)
    }
    for (int i : {s, s + 2}) line[i] += (CarSprings::line(h, N, z0, gap, at[i].y, reach) - line[i]) * k;
  }
}

Drive::Pose Drive::now() const {
  Pose p;
  p.x = d_.x; p.y = body_.y; p.z = d_.z; p.yaw = d_.yaw; p.pitch = body_.pitch; p.roll = body_.roll; p.over = d_.crashRoll; p.steer = d_.steer;
  for (int i = 0; i < 4; i++) p.wheel[i] = body_.wheel[i];
  return p;
}

// put down where it is: at rest on its springs, nothing left of where it was before
void Drive::settle() {
  dvec2 at[4]; double g[4];
  wheelsAt(at, g);
  body_.rest(at, g);
  d_.flySet = false;
  snap();
}

glm::dmat4 Drive::parkedMatrix(const Parked& e) const {
  glm::dmat4 M = glm::translate(glm::dmat4(1), dvec3(e.x, e.y, e.z)) * glm::rotate(glm::dmat4(1), e.yaw, dvec3(0, 1, 0));
  if (e.pitch != 0 || e.roll != 0) M = M * glm::rotate(glm::dmat4(1), e.pitch, dvec3(1, 0, 0)) * glm::rotate(glm::dmat4(1), e.roll, dvec3(0, 0, 1));
  return M;
}

CarTemplate Drive::carTemplate() const {
  if (!d_.on) return CarTemplate{};
  const Parked& e = parked[size_t(d_.e)];
  // (carpeople.js SEATS: the full-detail models have their own seat data where it differs)
  const CarSeats* S = fullVm_ ? carSeatsFor(e.name + "_full") : nullptr;
  if (!S) S = carSeatsFor(e.name);
  const VehicleModel* vm = fullVm_ ? fullVm_ : e.vm;
  CarTemplate T = CarTemplate::of(S, vm && vm->ok() ? double(vm->size.y) : d_.spec ? double(d_.spec->size.y) : 1.5);
  const CabinSpec* own = view_ == View::Cockpit ? cabinOf(e.name) : nullptr;   // (from its seat: the wheel of its new inside)
  if (own && !own->inside) own = nullptr;
  if (vm && vm->steerKnown) T.wheel(three::V3(vm->steerC.x, vm->steerC.y, vm->steerC.z), own ? own->tilt : vm->steerTilt, own ? own->rimR : vm->steerRimR);
  if (vm && !own && vm->steerGrip.x > 0) { T.gripR = vm->steerGrip.x; T.gripA = vm->steerGrip.y; T.gripT = vm->steerGrip.z; T.rim = vm->steerRim; }
  return T;
}

bool Drive::clearAt(double x, double z, double r, int own) const {
  if (scenery_.treeAt(x, z, r, false)) return false;
  if (scenery_.rockAt(x, z, r, 0.6)) return false;   // (drive.js: vegetation.collide's rocks from 0.6 up)
  if (const auto* near = scenery_.collidersNear(x, z)) {
    for (int ci : *near) {
      const Collider& c = scenery_.colliders()[size_t(ci)];
      if (c.r >= 0) { if (std::hypot(x - c.x, z - c.z) < c.r + r) return false; }
      else {
        double cs = std::cos(-c.rot), sn = std::sin(-c.rot), lx = (x - c.x) * cs - (z - c.z) * sn, lz = (x - c.x) * sn + (z - c.z) * cs;
        if (std::fabs(lx) < c.hw + r && std::fabs(lz) < c.hd + r) return false;
      }
    }
  }
  for (const Collider& c : around) {   // (a fence, a shed, a house of the chalets)
    if (c.r >= 0) { if (std::hypot(x - c.x, z - c.z) < c.r + r) return false; continue; }
    const double cs = std::cos(-c.rot), sn = std::sin(-c.rot);
    if (std::fabs((x - c.x) * cs - (z - c.z) * sn) < c.hw + r && std::fabs((x - c.x) * sn + (z - c.z) * cs) < c.hd + r) return false;
  }
  for (size_t i = 0; i < parked.size(); i++) {
    if (int(i) == own) continue;
    const Parked& e = parked[i];
    if (std::hypot(x - e.x, z - e.z) < e.length / 2 + r) return false;
  }
  // a bus at its stop, a car in the traffic: not a place to step out into (it would shove you away from your door)
  if (gatherOthers) {
    std::vector<OtherBody> others;
    gatherOthers(others);
    for (const OtherBody& o : others) {
      const double cs = std::cos(o.box.yaw), sn = std::sin(o.box.yaw), dx = x - o.box.x, dz = z - o.box.z;
      if (std::fabs(dx * cs - dz * sn) < o.box.hw + r + 0.2 && std::fabs(dx * sn + dz * cs) < o.box.hd + r + 0.2) return false;
    }
  }
  return true;
}

// ---------------------------------------------------------------- per tick (drive.js update / step)
void Drive::fixedUpdate(double h, const DriveInput& in, double now) {
  now_ = now;
  slideParked(h);
  if (!d_.on) return;
  D& d = d_;
  d.offT = std::max(0.0, d.offT - h);
  d.start += h;
  bool cranking = !d.spec->electric && d.start < 0.85, live = !d.crash;
  double thr = live && !cranking ? in.throttle : 0, brk = live ? in.brake : 0;
  double steerIn = live ? clamp(in.steer, -1, 1) : 0;
  bool hb = live && in.handbrake;
  d.horn = in.horn; d.hand = hb;
  lookBackPrev_ = in.lookBack;
  // the pedals: pressed progressively (the throttle opens over ~0.3 s, the brake bites over ~0.2 s)
  auto pd = [&](double v, double want, double up, double down) { return want > v ? std::min(want, v + up * h) : std::max(want, v - down * h); };
  d.thrP = pd(d.thrP, thr, 3.4, 7); d.brkP = pd(d.brkP, brk, 5, 10);
  double thrE = thr > 0 ? std::max(0.05, d.thrP) * thr : d.thrP > 0.02 ? d.thrP : 0, brkE = brk > 0 ? std::max(0.08, d.brkP) * brk : d.brkP > 0.02 ? d.brkP : 0;
  if (d.crash) crashStep(h);
  else step(h, thrE, brkE, steerIn, hb, thr > 0, brk > 0);
  if (!d.spec->electric && d.start < 2.4) {
    if (cranking) d.rpm = 210 + 70 * std::fabs(std::sin(d.start * 26));
    else { double k = d.start - 0.85; d.rpm = std::max(d.rpm, d.dyn->idle + 900 * std::exp(-k * 2.4) * std::min(1.0, k * 10)); }
  }
  d.load += (thr - d.load) * (1 - std::exp(-h * 9));
  d.railT = std::max(0.0, d.railT - h); d.footT = std::max(0.0, d.footT - h);
  if (d.railT <= 0) d.railSlide = 0;
  if (d.crash) { d.crashT += h; d.crashRoll += clamp(d.crashRollTo - d.crashRoll, -d.crashRate * h, d.crashRate * h); }
  springs(h);
  was_ = is_; is_ = Drive::now();
}

double Drive::damage() const { return d_.on ? parked[size_t(d_.e)].damage : 0; }
std::string Drive::label() const {
  if (!d_.on) return "";
  char b[200];
  int lim = t_.speedLimitAt(d_.x, d_.z);
  std::string gear = d_.gear == 'D' ? (d_.spec->electric ? "D" : "D" + std::to_string(d_.gi + 1)) : std::string(1, d_.gear);
  std::snprintf(b, sizeof b, "%s - %s%s%s", d_.spec->label.c_str(), gear.c_str(), lim ? (" - limit " + std::to_string(lim) + " km/h").c_str() : "",
                damage() > 0 ? (" - car damage " + std::to_string(int(std::round(damage()))) + "%").c_str() : "");
  return b;
}

// A bicycle model (drive.js step): front and rear axles each with a tyre gripping by its slip angle, the load moving
// with braking and acceleration, the drive and brakes per axle within each tyre's grip (friction circle), ABS-like
// brakes biased to the front, the handbrake locking the rear; the steering rack with less lock at speed; the engine
// through the automatic gears (one gear for the electric cars), engine braking, air drag setting the top speed.
void Drive::step(double dt, double thr, double brk, double steerIn, bool hb, bool thrKey, bool brkKey) {
  D& d = d_;
  const CarSpec& spec = *d.spec;
  double fx = std::sin(d.yaw), fz = std::cos(d.yaw), lx = fz, lz = -fx;
  double u = d.vx * fx + d.vz * fz, v = d.vx * lx + d.vz * lz, r = d.yawRate;
  const CarDyn& dyn = *d.dyn;
  const double m = spec.mass, L = d.wheelBase, a = L * (1 - dyn.front), b = L - a, hcg = dyn.hcg, Iz = m * a * b * 1.15;
  double au = std::fabs(u), sgn = u >= 0 ? 1 : -1;
  // grip(): the ploughed tarmac, the shoulder (a cleared corridor), groomed pistes, loose snow: under each axle, the front
  // one there first, and eased over the metres the tyres roll
  auto ground = [&](double x, double z) {
    if (t_.onTarmac(x, z)) return Ground::Road;
    const CorridorHit c = world_.corridorAt(x, z);
    return c.any && c.d < 0 ? (c.kind == CorridorKind::Lift ? Ground::Shoulder : Ground::Piste) : Ground::Snow;
  };
  const Grip wantF = gripOf(ground(d.x + fx * a, d.z + fz * a), icy_), wantR = gripOf(ground(d.x - fx * b, d.z - fz * b), icy_);
  const double ease = d.gripSet ? 1 - std::exp(-dt * (3 + au * 1.1)) : 1;
  gripToward(d.gf, wantF, ease); gripToward(d.gr, wantR, ease);
  d.gripSet = true;
  const Grip& gf = d.gf;
  const Grip& gr = d.gr;
  const double tar = (gf.tar + gr.tar) / 2, muA = (gf.mu + gr.mu) / 2, deep = (gf.deep + gr.deep) / 2;
  d.rough = (gf.rough + gr.rough) / 2;
  const double e = 1.4, h0 = footing(d.x, d.z, d.y + 1);
  double gx = (footing(d.x + e, d.z, d.y + 1) - footing(d.x - e, d.z, d.y + 1)) / (2 * e);
  double gz = (footing(d.x, d.z + e, d.y + 1) - footing(d.x, d.z - e, d.y + 1)) / (2 * e);
  // (the slope that pushes it: the road's, not that of the flat piece it is on just now)
  if (!d.flySet) { d.gxS = gx; d.gzS = gz; }
  { const double q = 1 - std::exp(-dt * 11); d.gxS += (gx - d.gxS) * q; d.gzS += (gz - d.gzS) * q; gx = d.gxS; gz = d.gzS; }
  double cosT = 1 / std::sqrt(1 + gx * gx + gz * gz);
  // gearbox: S at a standstill engages reverse, W drive
  if (std::fabs(u) < 0.4) {
    if (brkKey && !thrKey && d.gear != 'R') { d.holdR += dt; if (d.holdR > 0.25) d.gear = 'R'; }
    else d.holdR = 0;
    if (thrKey && d.gear != 'D') d.gear = 'D';
  }
  double latOk = std::sqrt(std::max(std::pow(0.3 * gf.mu * G, 2), std::pow(gf.mu * G, 2) - d.la * d.la));
  double lock = clamp((L * latOk) / std::max(1.0, au * au) + 0.015, 0.03, 0.6);
  double rate = std::min((steerIn != 0 ? 4.2 : 3.6) / (1 + au / 18), std::max(lock * (steerIn != 0 ? 5.1 : 5), steerIn != 0 ? 0.32 : 0.35));
  // (hands turn it: they begin and end softly, however hard the key is pressed)
  d.steerV += (clamp((steerIn * lock - d.steer) * 11, -rate, rate) - d.steerV) * (1 - std::exp(-dt * 22));
  d.steer += d.steerV * dt;
  double delta = d.steer;
  bool held0 = false;
  if (!d.air) {
    // the load on each axle: it takes the springs a moment to carry it forward, back and across
    d.ltX += (d.la - d.ltX) * std::min(1.0, dt * 9);
    d.ltY += (d.lat - d.ltY) * std::min(1.0, dt * 8);
    const double Wt = m * G * cosT, F0f = Wt * b / L, F0r = Wt * a / L, dX = m * d.ltX * hcg / L;
    const double Fzf = std::max(Wt * 0.12, F0f - dX), Fzr = std::max(Wt * 0.12, F0r + dX);
    // a tyre pressed harder holds a little less for its load; the outer pair carries the car in a bend
    const double tw = std::max(1.4, d.w - 0.3), across = std::min(1.0, std::fabs(d.ltY) * hcg / (tw * 0.5 * G));
    auto hold = [&](double mu, double Fz, double F0, double k) { return mu * clamp(1 - 0.07 * (Fz / F0 - 1), 0.88, 1.05) * (1 - k * across * across); };
    const double capF = hold(gf.mu, Fzf, F0f, 0.11 + 0.04 * (dyn.front - 0.5)) * Fzf, capR = hold(gr.mu, Fzr, F0r, 0.11 - 0.04 * (dyn.front - 0.5)) * Fzr;
    double Fdrive = 0, Fbrake = 0;
    thr *= 1 - 0.4 * (1 - tar);
    const double Fmax = m * spec.accel;
    // the turbo comes up behind the throttle
    if (dyn.lag > 0) d.boost += ((d.rpm > dyn.peakLo * 0.55 ? thr : thr * 0.35) - d.boost) * (1 - std::exp(-dt / (thr > d.boost ? dyn.lag : 0.18)));
    else d.boost = thr;
    if (d.gear == 'D') {
      if (thr > 0) {
        const double breath = dyn.lag > 0 ? 0.62 + 0.38 * std::min(1.0, d.boost / std::max(0.05, thr)) : 1;
        const double cut = d.shiftT > 0 && dyn.shift > 0 ? 1 - 0.8 * std::sin(PI * clamp(1 - d.shiftT / (dyn.shift + 0.05), 0.0, 1.0)) : 1;
        const double limiter = clamp((dyn.red * 1.02 - dyn.rpmAt(d.gi, au)) / (dyn.red * 0.03), 0.0, 1.0);
        Fdrive = std::min(Fmax * 1.05, dyn.thrust(d.gi, d.rpm) * breath) * thr * cut * limiter;
      }
      if (brk > 0) Fbrake = m * 10 * brk;
      else if (thr < 0.3 && u > 1) Fbrake = (1 - thr / 0.3) * m * (spec.electric ? 1.1 : std::min(1.6, (0.25 + 0.85 * (d.rpm / dyn.red)) * clamp(std::sqrt(dyn.ratio[d.gi] / dyn.ratio[dyn.gears / 2]), 0.75, 1.5)));
    } else if (d.gear == 'R') {
      if (brk > 0) Fdrive = u > -5.5 ? -m * 3.4 * (0.7 + 0.3 * tar) : 0;
      if (thr > 0) Fbrake = m * 10;
    }
    // the brakes shared out by the load each axle carries right now (the front does most of a hard stop)
    const double biasF = clamp(capF / std::max(1.0, capF + capR), 0.45, 0.85);
    double Fxf = Fdrive * dyn.split - Fbrake * biasF * sgn, Fxr = Fdrive * (1 - dyn.split) - Fbrake * (1 - biasF) * sgn;
    double kx = 0.9 - 0.3 * std::min(1.0, std::fabs(steerIn) + std::fabs(d.steer) * 4);
    // more drive than the tyres hold: they spin up a little before the traction control has them again
    const double push = std::max(dyn.split > 0 ? std::fabs(Fdrive * dyn.split) / std::max(1.0, kx * capF) : 0, dyn.split < 1 ? std::fabs(Fdrive * (1 - dyn.split)) / std::max(1.0, kx * capR) : 0);
    d.spin += ((Fbrake > 0 ? 0 : clamp(push - 1, 0.0, 1.0)) - d.spin) * std::min(1.0, dt * 5);
    d.lock += ((Fbrake > (capF + capR) * kx && au > 2 ? 1 : 0) - d.lock) * std::min(1.0, dt * 8);
    Fxf = clamp(Fxf, -kx * capF, kx * capF);
    Fxr = clamp(Fxr, -kx * capR, kx * capR);
    double latR = 1;
    if (hb && au > 0.5) { Fxr = -sgn * 0.75 * capR; latR = 0.32; }
    double uu = std::max(au, 1.5);
    double af = std::atan2(v + a * r, uu) - delta * sgn, ar = std::atan2(v - b * r, uu);
    auto tyre = [](double al, double B) { return std::sin(1.2 * std::atan(B * al)); };
    double kf = std::min(1.0, std::fabs(Fxf) / std::max(1.0, capF)), kr = std::min(1.0, std::fabs(Fxr) / std::max(1.0, capR));
    double kLow = clamp((au - 1) / 3, 0, 1);
    // (the side force builds as the tyre rolls, over about its own contact length: no snap when a slide starts or ends)
    const double relax = std::min(1.0, dt * (6 + au / 0.35));
    d.fyF += (-capF * std::sqrt(std::max(0.0, 1 - kf * kf)) * tyre(af, gf.stiff) * kLow - d.fyF) * relax;
    d.fyR += (-capR * std::sqrt(std::max(0.0, 1 - kr * kr)) * latR * tyre(ar, gr.stiff) * kLow - d.fyR) * relax;
    const double Fyf = d.fyF, Fyr = d.fyR;
    // the air, and loose snow pushed aside ahead of the wheels
    double drag = d.dragC * u * au + deep * 0.012 * m * u;
    double roll = (gf.roll * Fzf + gr.roll * Fzr) * sgn * std::min(1.0, au / 0.5);
    double gF = -G * (gx * fx + gz * fz) * cosT * m, gL = -G * (gx * lx + gz * lz) * cosT * m;
    d.downhill = gF / (m * G) * (u >= 0 ? 1 : -1);
    double cs = std::cos(delta), sn = std::sin(delta);
    double FF = Fxf * cs - Fyf * sn + Fxr - drag - roll + gF;
    double FL = Fxf * sn + Fyf * cs + Fyr + gL;
    double u0 = u;
    u += (FF / m + r * v) * dt;
    v += (FL / m - r * u0) * dt;
    r += ((a * (Fxf * sn + Fyf * cs) - b * Fyr) / Iz) * dt;
    {   // stability assist (ESC), the handbrake mostly overriding it
      double rMax = (latOk * (1.2 + 0.1 * tar)) / std::max(std::fabs(u), 2.0);
      double rT = clamp((u / L) * std::tan(delta), -rMax, rMax);
      bool over = r * rT < 0 || std::fabs(r) > std::fabs(rT);
      double hbK = hb && au > 0.5 ? 0.15 : 1;
      r += (rT - r) * (1 - std::exp(-dt * (3.5 + 3.5 * tar) * (over ? 1 : 0.25 + 0.55 * tar) * hbK));
      v = b * r + (v - b * r) * std::exp(-dt * (2 + 4 * tar) * hbK);
    }
    if (Fbrake > 0 && (u > 0) != (u0 > 0) && u0 != 0) u = 0;
    if (d.gear == 'P' || (d.gear == 'D' && thr <= 0 && brk > 0 && std::fabs(u) < 0.3)) { u = 0; v *= 0.5; held0 = true; }
    if (thr <= 0 && !(d.gear == 'R' && brk > 0) && std::fabs(u) < 0.5 && std::fabs(gF) < 0.6 * muA * Wt) { u = 0; v = 0; r = 0; held0 = true; }
    double kd = clamp((std::fabs(u) - 1) / 3, 0, 1);
    if (kd < 1) { double rk = (u / L) * std::tan(delta); r = rk + (r - rk) * kd; v = v * kd + rk * b * (1 - kd); }
    d.la += ((u - u0) / dt - d.la) * std::min(1.0, dt * 12);
    d.lat = FL / m;
    double slide = std::max(std::fabs(af), std::fabs(ar));
    const double sq = clamp((slide - 0.12) * 5 + (hb && au > 4 ? 0.4 : 0) + d.spin * 0.6 + d.lock * 0.25, 0, 1) * kLow;
    d.squeal += (sq * tar * (1 - 0.6 * icy_) - d.squeal) * std::min(1.0, dt * 14);
    d.slip += (std::max(clamp((slide - 0.06) * 4 + (hb && au > 2 ? 0.5 : 0), 0, 1) * kLow, std::max(d.spin, d.lock)) - d.slip) * std::min(1.0, dt * 14);
  } else {
    r *= std::exp(-dt * 1.2);
    d.fyF = d.fyR = 0; d.squeal = d.slip = 0; d.spin *= 0.98;
  }
  d.vx = fx * u + lx * v; d.vz = fz * u + lz * v; d.yawRate = r;
  d.yaw = wrapPi(d.yaw + r * dt);
  d.x += d.vx * dt; d.z += d.vz * dt;
  // vertical: follows the snow; over a crest at speed it leaves it (a small jump), never launched by a step
  double g1 = footing(d.x, d.z, d.y + 1);
  if (!d.air) {
    double stp = g1 - h0;
    double vyG = clamp(std::fabs(stp) > 0.3 ? d.vy * 0.5 : stp / dt, -9, 5);
    // (pressed against a guard rail it stays down: the bank of snow behind the beam is no ramp)
    const bool wedged = d.railT > 0;
    d.vy += (vyG - d.vy) * (1 - std::exp(-dt * 14)); if (wedged) d.vy = std::min(d.vy, 1.5);
    // it has left the road when, thrown the way it was going, it would by now be further over it than its springs reach.
    // (Until Dec 31 2026 the edge between two flat pieces of the road was enough: at speed it was in the air and down again
    // several times a second, its tyres letting go each time: the car trembled)
    if (!d.flySet) { d.fly = g1; d.flyV = d.vy; d.flySet = true; }
    d.flyV -= G * dt; d.fly += d.flyV * dt;
    if (d.fly <= g1 || wedged || std::fabs(u) < 10 || std::fabs(stp) > 1.5) { d.fly = g1; d.flyV = clamp(d.vy, -9, 4); }
    if (d.fly - g1 > 0.18) { d.air = true; d.y = d.fly; d.vy = d.flyV; }
    else d.y = g1;
  } else {
    d.vy = std::min(d.vy, 6.0) - G * dt; d.y += d.vy * dt;
    if (d.y <= g1) {
      // (how hard: how fast it meets the ground, which may fall away under it)
      const double to = clamp((g1 - h0) / dt, -9, 5), hard = clamp((to - d.vy - 1) / 11, 0, 1);
      if (hard > 0.03) events.push_back({VehicleEvent::Type::Land, float(hard)});
      d.y = g1; d.vy = to; d.air = false; d.flySet = false;
    }
  }
  // engine revs and gears
  const double speedAbs = std::fabs(u) + (d.gear == 'D' ? d.spin * 2.2 : 0);
  d.shiftT = std::max(0.0, d.shiftT - dt);
  d.sinceShift += dt;
  // how it is driven: up at once with the pedal, forgotten slowly (it holds the gear when you lift for a bend)
  d.sport += (thr - d.sport) * (1 - std::exp(-dt * (thr > d.sport ? 6.0 : 0.35)));
  if (d.gear == 'D') {
    const bool hill = thr < 0.1 && d.downhill > 0.05;
    const double up = dyn.red * (spec.electric ? 0.78 : hill ? 0.9 : 0.38 + 0.585 * d.sport), down = dyn.red * (spec.electric ? 0.3 : hill ? 0.42 : 0.17 + 0.3 * d.sport);
    const double cur = dyn.rpmAt(d.gi, speedAbs);
    if (d.sinceShift > dyn.shift + 0.3) {
      if (cur > up && d.gi + 1 < dyn.gears && (spec.electric || dyn.rpmAt(d.gi + 1, speedAbs) > dyn.idle * 1.3)) { d.gi++; d.shiftT = dyn.shift + 0.05; d.sinceShift = 0; }
      else if (d.gi > 0 && cur < std::max(down, dyn.idle * 1.35) && dyn.rpmAt(d.gi - 1, speedAbs) < up * 0.86) { d.gi--; d.shiftT = dyn.shift * 0.6; d.sinceShift = 0; }
    }
  } else d.gi = 0;
  // (the revs follow through the clutch and the engine's own mass: never a jump)
  const double free = spec.electric ? 0 : dyn.idle + thr * (d.gear == 'D' ? dyn.stall - dyn.idle : 600);
  d.rpm += (clamp(std::max(free, dyn.rpmAt(d.gi, speedAbs)), dyn.idle, dyn.red) - d.rpm) * (1 - std::exp(-dt * (d.shiftT > 0 ? 11 : 18)));
  // at rest off the pedals the collisions may move it at most REST_SLACK from where it settled (no creeping out)
  bool pedal = (d.gear == 'D' && thrKey) || (d.gear == 'R' && brkKey);
  bool rest = held0 && !pedal && !d.air && !d.crash;
  if (!rest) d.restSet = false;
  else if (!d.restSet) { d.restSet = true; d.restX = d.x; d.restZ = d.z; }
  terrainHit(g1);
  collide(now_, dt);
  bash();
  if (d.on && rest && !d.crash && d.restSet) {
    double ox = d.x - d.restX, oz = d.z - d.restZ, o = std::hypot(ox, oz);
    if (o > REST_SLACK) { d.x = d.restX + ox / o * REST_SLACK; d.z = d.restZ + oz / o * REST_SLACK; d.vx = d.vz = 0; d.yawRate = 0; }
  }
}

// a shoved parked car slides (and turns) to a stop on the snow (drive.js slideParked)
void Drive::slideParked(double h) {
  for (Parked& e : parked) {
    if (e.driving || (e.svx == 0 && e.svz == 0 && e.sw == 0)) continue;
    double sp = std::hypot(e.svx, e.svz), dec = 0.6 * G * h;
    if (sp > dec) { e.svx -= e.svx / sp * dec; e.svz -= e.svz / sp * dec; } else { e.svx = e.svz = 0; }
    e.sw *= std::exp(-h * 2.6);
    if (std::fabs(e.sw) < 0.04 && e.svx == 0 && e.svz == 0) e.sw = 0;
    const double ox = e.x, oy = e.y, oz = e.z;
    const double turned = e.yaw;
    Sliding b{e.x, e.y, e.z, e.yaw, e.svx, e.svz, e.sw, 1.94, e.length / 2, e.spec ? e.spec->mass : 1700.0};
    slide(b, h, now_);
    e.x = b.x; e.z = b.z; e.yaw = b.yaw; e.svx = b.vx; e.svz = b.vz; e.sw = b.w;
    e.y = world_.meshHeight(e.x, e.z) + 0.03;
    if (e.wreckPose) {   // (a wreck shoved: it slides and turns as it lies)
      const dvec3 c(ox, oy, oz);
      e.wreckM = glm::translate(glm::dmat4(1), dvec3(e.x, e.y, e.z)) * glm::rotate(glm::dmat4(1), wrapPi(e.yaw - turned), dvec3(0, 1, 0)) * glm::translate(glm::dmat4(1), -c) * e.wreckM;
    }
  }
}

void Drive::repair(int idx) {
  if (idx < 0 || size_t(idx) >= parked.size()) return;
  Parked& e = parked[size_t(idx)];
  e.damage = 0;
  e.dents.clear();
  if (e.smoke) e.smoke->clear();
}

// drive.js effects / updateWrecks: steam from the bonnet of the car you drive once it is badly knocked about (40 %+),
// the plume of a wreck (crashing, then lying there for its first minute); what is in the air drifts away
void Drive::effects(double dt, const dvec3& cam, double windX, double windZ) {
  for (size_t i = 0; i < parked.size(); i++) {
    Parked& e = parked[i];
    const bool mine = d_.on && int(i) == d_.e;
    // (no radiator, no engine under the bonnet: an electric car has nothing that could steam or smoke)
    if (e.spec && e.spec->electric) { if (e.smoke) e.smoke->clear(); continue; }
    const vec3 sz = e.vm ? e.vm->size : vec3(1.9f, 1.5f, 4.7f);
    const glm::dvec4 bonnet(0, sz.y * 0.78, sz.z / 2 - 0.8, 1);
    if (mine) {
      if (!(d_.crash || e.damage >= 40)) continue;
      if (!e.smoke) e.smoke = std::make_shared<CarSmoke>();
      e.smoke->rate = d_.crash ? 6 : 0.8 + ((e.damage - 40) / 60) * 3;
      const dvec3 b(carMatrix() * bonnet);
      e.smoke->update(dt, !d_.crash || d_.crashT > 0.25, b, cam, dvec3(std::sin(d_.yaw), 0, std::cos(d_.yaw)), windX, windZ);
    } else if (e.smoke) {
      if (e.wrecked && e.wreckPose) {
        e.wreckT += dt;
        const dvec3 b(e.wreckM * bonnet), f = glm::normalize(dvec3(e.wreckM * glm::dvec4(0, 0, 1, 0)));
        e.smoke->update(dt, e.wreckT < 60, b, cam, f, windX, windZ);
      } else if (e.smoke->any() || e.driving) e.smoke->clear();
    }
  }
}

void Drive::addFx(Renderer& r) const {
  for (const Parked& e : parked) if (e.smoke && e.smoke->any()) e.smoke->draw(r);
  if (d_.on && cockpit_) cockpit_->draw(r, carMatrix(), wheelA_, view_ == View::Cockpit);
  if (d_.on) if (const VehicleModel* vm = fullVm_ ? fullVm_ : parked[size_t(d_.e)].vm; vm && vm->wipers) wipers_.draw(r, *vm->wipers, carMatrix());
}

// ---------------------------------------------------------------- per frame: springs, keys, the camera
void Drive::frame(double dt, const DriveFrameInput& in) {
  if (!d_.on) return;
  D& d = d_;
  if (in.toggleLights) d.lights = !d.lights;
  if (in.toggleView) { view_ = view_ == View::Chase ? View::Cockpit : View::Chase; camReady_ = false; }
  // on its side or roof (slow, > ~70 degrees for a second): F (or U) flips it back
  double upY = std::cos(body_.pitch) * std::cos(body_.roll + d.crashRoll);
  d.flipT = !d.crash && upY < 0.34 && speed() < 2 ? d.flipT + dt : 0;
  if (d.flipT > 1 && (in.flip || in.unstuck)) unflip();
  else if (in.unstuck) unstuck();
  {   // (this picture: between the last two steps)
    const double k = clamp(in.between, 0, 1), m = 1 - k;
    at_.x = was_.x * m + is_.x * k; at_.y = was_.y * m + is_.y * k; at_.z = was_.z * m + is_.z * k;
    at_.yaw = was_.yaw + wrapPi(is_.yaw - was_.yaw) * k;
    at_.pitch = was_.pitch * m + is_.pitch * k; at_.roll = was_.roll * m + is_.roll * k; at_.over = was_.over * m + is_.over * k; at_.steer = was_.steer * m + is_.steer * k;
    for (int i = 0; i < 4; i++) at_.wheel[i] = was_.wheel[i] * m + is_.wheel[i] * k;
  }
  // the steering wheel follows, hands turn it: it starts and ends softly and never spins faster than they can
  for (double left = std::min(dt, 0.1); left > 1e-6; left -= 1 / 240.0) {
    const double h = std::min(left, 1 / 240.0), want = -at_.steer * STEER_RATIO;
    const double v = clamp((want - wheelA_) * 11, -WHEEL_FAST, WHEEL_FAST);
    wheelV_ += (v - wheelV_) * (1 - std::exp(-h * 26));
    wheelA_ += wheelV_ * h;
  }
  wheelSpin_ = std::fmod(wheelSpin_ + (d.vx * std::sin(d.yaw) + d.vz * std::cos(d.yaw)) * dt / 0.34, 2 * PI);   // (Phase 7: the wheels roll, r ~0.34 m)
  placeCamera(dt, in);
  wipers_.update(dt, snowfall_, std::fabs(speed()) * 3.6, !d.crash);
  if (cockpit_) {
    Cockpit::State s;
    s.pos = pos(); s.yaw = at_.yaw; s.speed = speed(); s.rpm = d.rpm; s.load = d.load; s.brake = d.brkP; s.lat = d.lat; s.along = d.la;
    s.slip = slip(); s.damage = damage(); s.boost = d.boost; s.steer = d.steer; s.gear = d.gear; s.gi = d.gi;
    s.lights = d.lights; s.hand = d.hand; s.crashed = d.crash; s.start = d.start; s.hour = hour_; s.dyn = d.dyn;
    s.weather = screen.weather; s.later = screen.later; s.key = screen.key; s.wind = screen.wind; s.snow = screen.snow; s.wet = screen.wet; s.icy = screen.icy;
    cockpit_->update(dt, s);
  }
  // a wreck: the car comes to rest, then you are out beside it (the game takes you out: exit is allowed)
  // (drive.js: crash.t > 1.9, slow, the roll done -> wreckOut: the game takes you out beside it, wreckOut())
  if (d.crash && d.crashT > 1.9 && speed() < 1.2 && std::fabs(d.crashRollTo - d.crashRoll) < 0.05) wreckDone_ = true;
}

// (the body on its springs; Dec 31 2026. The ground it is on is the one under its wheels, not under its middle)
void Drive::springs(double dt) {
  dvec2 at[4]; double g[4], line[4];
  wheelsAt(at, g, line);
  body_.step(dt, at, g, line, d_.y, d_.la, d_.yawRate * std::hypot(d_.vx, d_.vz), d_.air, d_.y, d_.vy);
}

// The driver's eye in the car's frame: over the seat's cushion, under the headlining (game/cabin). It used to be taken
// from the body's pose: for the first third of a second in a car the body was still sitting down, its head in the roof,
// and the picture looked past the headlining from above
dvec3 Drive::eyeAt(const CarTemplate& T, double lookYaw, double lookPitch, double lat, double along) {
  dvec3 e = T.S ? dvec3(cabinEye(T.S->name, vec3(T.steerC), T.steering)) : dvec3(T.steerC.x, std::min(T.sizeY - 0.24, T.steerC.y + 0.27), T.steerC.z - 0.6);
  e += dvec3(clamp(-lat * 0.002, -0.03, 0.03), 0, clamp(-along * 0.003, -0.03, 0.03));
  // looking down, the head comes forward over the chest; looking round, it turns about the neck
  const double nod = smoothstep(0.30, 0.90, -lookPitch);
  e += dvec3(std::sin(lookYaw) * 0.05, -0.02, std::max(0.0, std::cos(lookYaw)) * 0.12) * nod;
  e += dvec3(std::sin(lookYaw) * 0.06, 0, (std::cos(lookYaw) - 1) * 0.03) * (1 - nod);
  return e;
}

void Drive::placeCamera(double dt, const DriveFrameInput& in) {
  D& d = d_;
  double sp = speed();
  const double sens = 0.0022;
  shake_ = std::max(0.0, shake_ - dt * 1.6);
  bool lookBack = lookBackPrev_;
  (void)lookBack;
  double fx = std::sin(d.yaw), fz = std::cos(d.yaw);
  if (view_ == View::Cockpit) {
    lookYaw_ = clamp(lookYaw_ - in.lookX * sens, -2.09, 2.09);
    lookPitch_ = clamp(lookPitch_ - in.lookY * sens, -0.98, 0.5);
    double ly = lookBackPrev_ ? PI : lookYaw_;
    // (drive.js) your own eyes (placeRig: d.eyeRig, in the car's frame), the head moving a little with the car; a little
    // over them (COCKPIT_RAISE: more road over the bonnet), never into the headlining; looking about in the car's frame
    const CarTemplate T = carTemplate();
    const glm::dmat4 G = carMatrix();
    dvec3 eyeL = eyeAt(T, ly, lookPitch_, d.ltY, d.ltX);
    dvec3 eye = dvec3(G * glm::dvec4(eyeL, 1));
    dvec3 dir = glm::normalize(dvec3(G * glm::dvec4(std::sin(ly) * std::cos(lookPitch_), std::sin(lookPitch_), std::cos(ly) * std::cos(lookPitch_), 0)));
    camPos_ = eye; camLook_ = eye + dir;
    camFov_ += (72 + (in.fovSetting - 65) + sp * 0.08 - camFov_) * (1 - std::exp(-dt * 4));
  } else {
    double travel = sp > 2 ? std::atan2(d.vx, d.vz) : at_.yaw;
    if (!camReady_) { camYaw_ = at_.yaw + PI; camPitch_ = 0.17; lastMouse_ = -1e9; }
    if (in.lookX != 0 || in.lookY != 0) { lastMouse_ = in.now; camYaw_ -= in.lookX * sens; camPitch_ = clamp(camPitch_ + in.lookY * sens, -0.08, 1.0); }
    if (lookBackPrev_ || in.now - lastMouse_ > 1.5) {
      double target = (lookBackPrev_ ? travel : travel + PI) - d.yawRate * 0.12;
      camYaw_ += wrapPi(target - camYaw_) * (1 - std::exp(-dt * (lookBackPrev_ ? 10 : 3)));
      camPitch_ += (0.17 - camPitch_) * (1 - std::exp(-dt * 2));
    }
    double dist = 5.6 + sp * 0.05, cp = std::cos(camPitch_);
    dvec3 focus(at_.x, at_.y + 1.25, at_.z);
    dvec3 want(focus.x + std::sin(camYaw_) * cp * dist, focus.y + 0.25 + std::sin(camPitch_) * dist, focus.z + std::cos(camYaw_) * cp * dist);
    // (out of the ground; in a road tunnel the ground is the road: the camera stays in the tube)
    double gy = world_.groundHeight(want.x, want.z, at_.y + 2) + 0.8;
    if (want.y < gy) want.y = gy;
    if (!camReady_) { camPos_ = camWant_ = want; camReady_ = true; }
    // (it follows the way the car went during this picture, not only where it is at the end: a long picture and a short one
    // leave it the same distance behind. It used to come closer in every long one: the car trembled in the view)
    if (dt > 1e-6) { const dvec3 lag = (want - camWant_) / (9 * dt); camPos_ = want - lag + (camPos_ - camWant_ + lag) * std::exp(-dt * 9); }
    camWant_ = want;
    camLook_ = focus;
    camFov_ += (62 + (in.fovSetting - 65) + sp * 0.2 - camFov_) * (1 - std::exp(-dt * 3));
  }
  (void)fx; (void)fz;
  camPlaced_ = true;
  // a crash shakes the picture, dying away; nothing else does (the road is felt through the car's springs)
  if (const double k = shake_ * shake_ * 0.07, tt = in.now; k > 1e-4)
    camPos_ += dvec3(std::sin(tt * 61 + 0.4) + 0.5 * std::sin(tt * 97), std::sin(tt * 73) + 0.5 * std::sin(tt * 109 + 1.1), std::sin(tt * 67 + 2.2)) * k;
}

// U: unstuck (slow, every 10 s): upright on the nearest clear lane of a road within 60 m, facing along it
void Drive::unstuck() {
  D& d = d_;
  if (d.crash || speed() >= UNSTUCK_V) { events.push_back({VehicleEvent::Type::Bump, 0, VehicleEvent::On::None, "Unstuck: only when stuck (stopped)"}); return; }
  if (now_ - unstuckT_ < UNSTUCK_CD) { events.push_back({VehicleEvent::Type::Bump, 0, VehicleEvent::On::None, "Unstuck again in " + std::to_string(int(std::ceil(UNSTUCK_CD - (now_ - unstuckT_)))) + " s"}); return; }
  Transport::RoadHit rh = t_.nearestRoad(d.x, d.z, 16);
  double bx = 0, bz = 0, byaw = d.yaw, bd = 1e18;
  bool found = false;
  auto tryRoad = [&](int ri, double s0) {
    const Road& r = t_.roads[size_t(ri)];
    for (double ds = 0; ds < 60; ds += 4)
      for (double sg : {1.0, -1.0}) {
        double s = clamp(s0 + sg * ds, 2, r.length - 2);
        RoadPoint p = roadAt(r, s);
        for (double dir : {1.0, -1.0}) {
          double x = p.x - p.dz * dir * 1.6, z = p.z + p.dx * dir * 1.6, yaw = std::atan2(p.dx * dir, p.dz * dir);
          double dd = std::hypot(x - d.x, z - d.z) + std::fabs(wrapPi(yaw - d.yaw)) * 2;
          if (dd < bd && clearAt(x, z, d.w / 2 + 0.15, d.e)) { bd = dd; bx = x; bz = z; byaw = yaw; found = true; }
        }
      }
  };
  if (rh.road >= 0) tryRoad(rh.road, rh.s);
  else for (size_t ri = 0; ri < t_.roads.size(); ri++) {
    const Road& r = t_.roads[ri];
    for (int i = 0; i < r.n; i += 4) if (std::hypot(r.X[size_t(i)] - d.x, r.Z[size_t(i)] - d.z) < 60) { tryRoad(int(ri), r.S[size_t(i)]); break; }
  }
  if (!found) { events.push_back({VehicleEvent::Type::Bump, 0, VehicleEvent::On::None, "No clear spot nearby"}); return; }
  unstuckT_ = now_;
  d.x = bx; d.z = bz; d.yaw = byaw;
  d.y = world_.groundHeight(bx, bz, d.y + 3);
  d.vx = d.vz = d.vy = 0; d.yawRate = 0; d.air = false; d.steer = d.steerV = 0;
  d.flipT = 0; d.stuckT = 0; d.restSet = false;
  d.la = d.lat = d.ltX = d.ltY = d.fyF = d.fyR = d.spin = d.lock = d.slip = d.squeal = 0; d.gripSet = false; d.thrP = d.brkP = 0; d.gear = 'D'; d.gi = 0; d.railT = 0; d.footT = 0; d.railSlide = 0;
  camReady_ = false;
  settle();
  events.push_back({VehicleEvent::Type::Bump, 0, VehicleEvent::On::None, "Unstuck"});
}
void Drive::unflip() {
  D& d = d_;
  d.y = world_.groundHeight(d.x, d.z, d.y + 3);
  d.vx = d.vz = d.vy = 0; d.yawRate = 0; d.air = false;
  d.flipT = 0; d.crashRoll = d.crashRollTo = 0;
  d.la = d.lat = d.ltX = d.ltY = d.fyF = d.fyR = 0;
  settle();
}

void Drive::addDraw(VehicleDraw& draw, const dvec3& cam) const {
  for (size_t i = 0; i < parked.size(); i++) {
    const Parked& e = parked[i];
    if (!e.vm || !e.vm->ok()) continue;
    glm::dmat4 M;
    if (d_.on && int(i) == d_.e) {
      // the car you drive: on its springs (pitch, roll), rolled over in a crash
      M = carMatrix();
    } else {
      double dist = std::hypot(e.x - cam.x, e.z - cam.z);
      if (dist > 400) continue;
      // (drive.js wreckOut: the wreck stays as it lies, on its side / roof, crooked, until it is towed)
      M = e.wrecked && e.wreckPose ? e.wreckM : parkedMatrix(e);
    }
    double dist = std::hypot(M[3][0] - cam.x, M[3][2] - cam.z);
    bool mine = d_.on && int(i) == d_.e;
    // (cardamage.js: every look of it, the parked one and the full-detail one you drive, carries its dents)
    const VehicleModel* vm = mine && fullVm_ ? fullVm_ : e.vm;
    if (mine) models_.readyToDent(vm);
    if (!e.dents.empty() && dist < 70) vm = models_.dented(vm, e.uid, e.dents);
    if (mine && view_ == View::Cockpit) vm = models_.cabinView(vm, e.name);
    draw.ownWipers = mine;
    draw.addCar(*vm, M, dist < 70 ? 0 : 1, e.paint, mine ? wheelSpin_ : 0, mine ? at_.steer : 0, mine ? wheelA_ : 0, vec4(1, 1, 1, 0), mine ? at_.wheel : nullptr);
    draw.ownWipers = false;
  }
}

void Drive::carPoses(std::vector<CarPose>& out, const dvec3& cam, double maxD, bool night) const {
  static const char* CANTONS[] = {"VS", "GR", "BE", "UR", "OW", "TI", "ZH", "LU"};
  for (size_t i = 0; i < parked.size(); i++) {
    const Parked& e = parked[i];
    if (!e.vm || !e.vm->ok()) continue;
    bool mine = d_.on && int(i) == d_.e;
    CarPose c;
    c.vm = e.vm; c.mine = mine;
    c.dents = e.dents.empty() ? nullptr : &e.dents;   // (cardamage.js: the lamps at a hard hit's corner smashed)
    if (mine) {
      c.M = carMatrix();   // (as drawn: rolled over in a crash, resting on its side / roof)
      // (drive.js effects: crashed, the lamps stay as they were (the tails dim at least) and the hazards flash)
      c.lights = d_.lights || night;
      c.brake = !d_.crash && d_.brkP > 0.1;
      c.live = !d_.crash;
      c.reverse = !d_.crash && d_.gear == 'R';
      c.hazard = d_.crash;
    } else {
      if (std::hypot(e.x - cam.x, e.z - cam.z) > maxD) continue;
      c.M = e.wrecked && e.wreckPose ? e.wreckM : parkedMatrix(e);
      if (e.wrecked) { c.hazard = true; c.lights = night; }   // (the wreck: hazards, dim tails, the headlights on at night)
    }
    uint32_t h = uint32_t(i) * 2654435761u;
    c.plate = !e.plate.empty() ? e.plate : std::string(CANTONS[(h >> 8) % 8]) + " " + std::to_string(1000 + (h >> 12) % 899000);
    out.push_back(c);
  }
}

void Drive::fillColliders(std::vector<Collider>& out) const {
  for (size_t i = 0; i < parked.size(); i++) {
    const Parked& e = parked[i];
    Collider c;
    if (d_.on && int(i) == d_.e) continue;   // (the car you sit in)
    c.x = e.x; c.z = e.z; c.hw = 0.97; c.hd = e.length / 2; c.rot = -e.yaw; c.top = e.y + 1.6;
    out.push_back(c);
  }
}

} // namespace sl
