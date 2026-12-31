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
constexpr double CRASH_V = 70 / 3.6, EXTREME_V = 150 / 3.6, KNOCK_V = 30 / 3.6;
constexpr double UNSTUCK_V = 5 / 3.6, UNSTUCK_CD = 10, REST_SLACK = 0.15;
const double RAIL_BREAK_V = 100 / 3.6, RAIL_BREAK_SIN = std::sin(15 * PI / 180);
constexpr double BREAK_V = 8 / 3.6;    // world/breakables.js BREAK_V: a little pole knocked flying (slower: just a bump)
constexpr double WHEEL_TURN = 1.75;    // rad the steering wheel turns at full lock (carpeople.js: as far as the hands follow it)

// drive.js obb(): two boxes overlapping -> normal (from B to A), depth, a contact point
struct Hit { double nx, nz, depth, px, pz; };
bool obb(const Obb& A, const Obb& B, Hit& h) {
  double axes[4][2] = {{std::sin(A.yaw), std::cos(A.yaw)}, {std::cos(A.yaw), -std::sin(A.yaw)}, {std::sin(B.yaw), std::cos(B.yaw)}, {std::cos(B.yaw), -std::sin(B.yaw)}};
  double dx = A.x - B.x, dz = A.z - B.z;
  auto rad = [](const Obb& o, double ax, double az) { return o.hd * std::fabs(std::sin(o.yaw) * ax + std::cos(o.yaw) * az) + o.hw * std::fabs(std::cos(o.yaw) * ax - std::sin(o.yaw) * az); };
  double best = 1e30;
  h.nx = h.nz = 0;
  for (auto& a : axes) {
    double dist = dx * a[0] + dz * a[1], ov = rad(A, a[0], a[1]) + rad(B, a[0], a[1]) - std::fabs(dist);
    if (ov <= 0) return false;
    if (ov < best) { best = ov; double sg = dist >= 0 ? 1 : -1; h.nx = a[0] * sg; h.nz = a[1] * sg; }
  }
  auto inside = [](const Obb& o, double x, double z) { double lx = x - o.x, lz = z - o.z; return std::fabs(lx * std::sin(o.yaw) + lz * std::cos(o.yaw)) <= o.hd && std::fabs(lx * std::cos(o.yaw) - lz * std::sin(o.yaw)) <= o.hw; };
  auto corners = [](const Obb& o, double out[4][2]) { double f[2] = {std::sin(o.yaw), std::cos(o.yaw)}, r[2] = {std::cos(o.yaw), -std::sin(o.yaw)}; int k = 0; for (int a : {-1, 1}) for (int b : {-1, 1}) { out[k][0] = o.x + f[0] * o.hd * a + r[0] * o.hw * b; out[k][1] = o.z + f[1] * o.hd * a + r[1] * o.hw * b; k++; } };
  double cA[4][2], cB[4][2];
  corners(A, cA); corners(B, cB);
  double px = 0, pz = 0; int n = 0;
  for (auto& c : cA) if (inside(B, c[0], c[1])) { px += c[0]; pz += c[1]; n++; }
  if (!n) for (auto& c : cB) if (inside(A, c[0], c[1])) { px += c[0]; pz += c[1]; n++; }
  if (!n) { px = (A.x + B.x) / 2; pz = (A.z + B.z) / 2; n = 1; }
  h.depth = best; h.px = px / n; h.pz = pz / n;
  return true;
}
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
  models_.fetchFull(model, [c = cockpit_.get(), model](gfx::Device& dev, const VehicleModel* vm) { c->prepare(model, vm, dev); });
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
  settle();
  return true;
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
  // drive.js exitSpot: beside the driver's door (the car's left), else the other side, behind, in front
  double fx = std::sin(d_.yaw), fz = std::cos(d_.yaw), lx = fz, lz = -fx;
  const double spots[4][2] = {{0.4, d_.w / 2 + 0.9}, {0.4, -(d_.w / 2 + 0.9)}, {-(d_.half + 1.0), 0}, {d_.half + 1.0, 0}};
  double ox = d_.x + lx * spots[0][1] + fx * spots[0][0], oz = d_.z + lz * spots[0][1] + fz * spots[0][0];
  for (auto& s : spots) {
    double x = d_.x + lx * s[1] + fx * s[0], z = d_.z + lz * s[1] + fz * s[0];
    if (clearAt(x, z, 0.4, d_.e)) { ox = x; oz = z; break; }
  }
  out = dvec3(ox, oz, d_.yaw);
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
  const double sg = d_.crashRollTo > 0.1 ? -1 : 1;   // (on its left side: out to the right)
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

// where its wheels stand (the car's frame) and the ground under each
void Drive::wheelsAt(dvec2 at[4], double ground[4]) const {
  const D& d = d_;
  const double wb = d.wheelBase / 2, tr = d.w / 2 - 0.15, fx = std::sin(d.yaw), fz = std::cos(d.yaw), lx = fz, lz = -fx;
  at[0] = dvec2(tr, wb); at[1] = dvec2(-tr, wb); at[2] = dvec2(tr, -wb); at[3] = dvec2(-tr, -wb);
  const VehicleModel* vm = fullVm_ ? fullVm_ : d.e >= 0 ? parked[size_t(d.e)].vm : nullptr;
  if (vm && vm->split()) for (const auto& w : vm->wheels) at[w.at()] = dvec2(w.c.x, w.c.z);
  for (int i = 0; i < 4; i++) ground[i] = world_.groundHeight(d.x + fx * at[i].y + lx * at[i].x, d.z + fz * at[i].y + lz * at[i].x, d.y + 1);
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
  if (vm && vm->steerKnown) T.wheel(three::V3(vm->steerC.x, vm->steerC.y, vm->steerC.z), vm->steerTilt, vm->steerRimR);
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
  d.railT = std::max(0.0, d.railT - h);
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
  const double e = 1.4, h0 = world_.groundHeight(d.x, d.z, d.y + 1);
  double gx = (world_.groundHeight(d.x + e, d.z, d.y + 1) - world_.groundHeight(d.x - e, d.z, d.y + 1)) / (2 * e);
  double gz = (world_.groundHeight(d.x, d.z + e, d.y + 1) - world_.groundHeight(d.x, d.z - e, d.y + 1)) / (2 * e);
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
  double g1 = world_.groundHeight(d.x, d.z, d.y + 1);
  if (!d.air) {
    double stp = g1 - h0;
    double vyG = clamp(std::fabs(stp) > 0.3 ? d.vy * 0.5 : stp / dt, -9, 5);
    if (vyG < d.vy - G * dt - 3.2 && std::fabs(u) > 10 && stp > -1.5) { d.air = true; d.vy = clamp(d.vy, -9, 4) - G * dt; d.y += d.vy * dt; }
    else { d.y = g1; d.vy += (vyG - d.vy) * 0.5; }
  } else {
    d.vy = std::min(d.vy, 6.0) - G * dt; d.y += d.vy * dt;
    if (d.y <= g1) { events.push_back({VehicleEvent::Type::Land, float(clamp((-d.vy - 1) / 11, 0, 1)), ""}); d.y = g1; d.vy = 0; d.air = false; }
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
  collide(now_);
  bash(dt);
  if (d.on && rest && !d.crash && d.restSet) {
    double ox = d.x - d.restX, oz = d.z - d.restZ, o = std::hypot(ox, oz);
    if (o > REST_SLACK) { d.x = d.restX + ox / o * REST_SLACK; d.z = d.restZ + oz / o * REST_SLACK; d.vx = d.vz = 0; d.yawRate = 0; }
  }
}

// into the mountain: the ground ahead rising steeper than ~40 degrees is a wall
void Drive::terrainHit(double g1) {
  D& d = d_;
  if (d.air || d.crash) return;
  double sp = std::hypot(d.vx, d.vz);
  if (sp < KNOCK_V) return;
  double dx = d.vx / sp, dz = d.vz / sp, ahead = d.half + 0.6;
  const double hint = world_.roadGap && world_.roadGap(d.x, d.z) < 6 ? 1.5 : 4;   // (on a road never the slope over a tunnel's mouth)
  double gA = (world_.groundHeight(d.x + dx * ahead, d.z + dz * ahead, d.y + hint) - g1) / ahead;
  if (gA < 0.85) return;
  double vin = sp * gA / std::sqrt(1 + gA * gA);
  if (vin < KNOCK_V) return;
  double nx = -dx, nz = -dz;
  d.vx += nx * vin * 1.25; d.vz += nz * vin * 1.25;
  d.vx *= 0.6; d.vz *= 0.6;
  if (vin > CRASH_V) { crash(vin, nx, nz); return; }
  knock(vin, nx, nz, now_);
}

// soft bumps: trees, colliders (buildings, nets, poles), guardrails (slid along), breakables (knocked flying)
void Drive::collide(double now) {
  D& d = d_;
  double fx = std::sin(d.yaw), fz = std::cos(d.yaw);
  double px = 0, pz = 0, rpx = 0, rpz = 0, rBest = 0;
  int n = 0, rn = 0, rK = -1, poles = 0, lamps = 0;
  bool solid = false;
  const double R = d.w / 2, sp = std::hypot(d.vx, d.vz);
  static thread_local std::vector<int> stamp;
  if (stamp.size() != t_.rails.size()) stamp.assign(t_.rails.size(), 0);
  static thread_local int stampN = 0;
  for (double k : {d.half - R, 0.0, -(d.half - R)}) {
    double cx = d.x + fx * k, cz = d.z + fz * k;
    if (sp > 0.3) {   // (every bough it brushes breaks or bends, not only the thick of the crown)
      static thread_local std::vector<Tree> near;
      scenery_.boughsAt(cx, cz, R * 0.8, near);
      for (const Tree& t : near) if (treeHits.size() < 8 && std::hypot(cx - t.x, cz - t.z) > R + t.crown) treeHits.push_back({t, dvec3(cx, d.y, cz), dvec3(d.vx, 0, d.vz), false, sp < BOUGH_BREAK_V});
    }
    if (const Tree* t = scenery_.treeAt(cx, cz, R, true)) {
      double dx = cx - t->x, dz = cz - t->z, l = std::hypot(dx, dz);
      if (l < 1e-6) l = 1;
      // (Dec 26 2026: the boughs break and only slow it; the stem stops it. A young tree goes down under it)
      const double o = R * 0.8 + t->trunk - l;
      const double vin = -(d.vx * dx + d.vz * dz) / l;
      const bool young = t->type == 4 && sp > 4.5;
      if (sp > 0.3 && treeHits.size() < 8) treeHits.push_back({*t, dvec3(cx, d.y, cz), dvec3(d.vx, 0, d.vz), o > 0 && (vin > 1 || young), sp < BOUGH_BREAK_V});
      if (o > 0 && !young) { px += dx / l * o; pz += dz / l * o; n++; solid = true; }
      else {   // (boughs that only bend hold it a little more)
        const double k2 = o > 0 ? 0.94 : sp < BOUGH_BREAK_V ? 0.992 : 0.9965;
        d.vx *= k2; d.vz *= k2;
      }
    } else if (const Rock* r = scenery_.rockAt(cx, cz, R, 0.6)) {   // (drive.js: a rock from 0.6 up, as solid as a tree)
      double dx = cx - r->x, dz = cz - r->z, l = std::hypot(dx, dz);
      if (l < 1e-6) l = 1;
      double o = R + r->r - l;
      if (o > 0) { px += dx / l * o; pz += dz / l * o; n++; solid = true; }
    }
    // guardrails: a line you slide along
    ++stampN;
    for (int gxi = int(std::floor((cx - 1.4) / 16)); gxi <= int(std::floor((cx + 1.4) / 16)); gxi++)
      for (int gzi = int(std::floor((cz - 1.4) / 16)); gzi <= int(std::floor((cz + 1.4) / 16)); gzi++) {
        const auto* cell = t_.railsNear(gxi * 16 + 1, gzi * 16 + 1);
        if (!cell) continue;
        for (int ri : *cell) {
          Guardrail& g = t_.rails[size_t(ri)];
          if (stamp[size_t(ri)] == stampN || g.offUntil > now) continue;
          stamp[size_t(ri)] = stampN;
          double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = ex * ex + ez * ez;
          if (l2 < 1e-9) l2 = 1;
          double t2 = clamp(((cx - g.ax) * ex + (cz - g.az) * ez) / l2, 0, 1), qx = g.ax + ex * t2, qz = g.az + ez * t2;
          double dx = cx - qx, dz = cz - qz, l = std::hypot(dx, dz), o = R + 0.12 - l;
          if (o > 0 && l > 1e-4) { rpx += dx / l * o; rpz += dz / l * o; rn++; if (o > rBest) { rBest = o; rK = ri; } }
        }
      }
    if (const auto* near = scenery_.collidersNear(cx, cz)) {
      for (int ci : *near) {
        const Collider& c = scenery_.colliders()[size_t(ci)];
        if (c.rail || c.downUntil > now) continue;
        double size = c.r >= 0 ? c.r : std::max(c.hw, c.hd);
        // a little pole, a sign, a street lamp (over 100 km/h): knocked flying, the car drives on (world/breakables.js)
        if (c.brk > 0 && sp > std::max(c.brk, BREAK_V)) {
          double reach = size + R, dx = c.x - cx, dz = c.z - cz;
          if (dx * dx + dz * dz < reach * reach) { c.downUntil = now + 90; poles++; if (c.lamp) lamps++; knocked.push_back({ci, false, d.vx, d.vz}); }
          continue;
        }
        if (std::fabs(c.x - cx) > size + R + 0.5 || std::fabs(c.z - cz) > size + R + 0.5) continue;
        if (c.top < 1e29 && d.y > c.top) continue;
        if (c.r >= 0) {
          double dx = cx - c.x, dz = cz - c.z, l = std::hypot(dx, dz);
          if (l < c.r + R) { px += (l > 1e-3 ? dx / l : 1) * (c.r + R - l); pz += (l > 1e-3 ? dz / l : 0) * (c.r + R - l); n++; if (!c.soft) solid = true; }
        } else {
          double cs = std::cos(-c.rot), sn = std::sin(-c.rot), lx = (cx - c.x) * cs - (cz - c.z) * sn, lz = (cx - c.x) * sn + (cz - c.z) * cs;
          double ox = c.hw + R - std::fabs(lx), oz = c.hd + R - std::fabs(lz);
          if (ox > 0 && oz > 0) {
            double nlx = 0, nlz = 0;
            if (ox < oz) nlx = lx >= 0 ? 1 : -1; else nlz = lz >= 0 ? 1 : -1;
            double c2 = std::cos(c.rot), s2 = std::sin(c.rot), o = std::min(ox, oz);
            px += (nlx * c2 - nlz * s2) * o; pz += (nlx * s2 + nlz * c2) * o; n++;
            if (!c.soft) solid = true;
          }
        }
      }
    }
  }
  if (lamps) {   // a street lamp snapped off: ~15 % of the speed gone and a small damage knock
    d.vx *= 0.85; d.vz *= 0.85; body_.vPitch -= 0.1;
    Parked& e = parked[size_t(d.e)];
    e.damage = std::min(99.0, e.damage + 2 * lamps);
    { const double l = std::max(1e-6, std::hypot(d.vx, d.vz)); dent(-d.vx / l, -d.vz / l, 0.25); }   // (drive.js: a small dent in the nose)
    shake_ = std::max(shake_, 0.3);
    events.push_back({VehicleEvent::Type::Knock, 0.55f, "Lamp post down - car damage " + std::to_string(int(e.damage)) + "%"});
  }
  if (poles) { events.push_back({VehicleEvent::Type::Bump, 0.2f, ""}); double f = std::max(0.8, 1 - 0.05 * poles); d.vx *= f; d.vz *= f; body_.vPitch -= 0.05; body_.vRoll += (rnd() - 0.5) * 0.08; }
  if (rn) railHit(rpx, rpz, rK, now);
  if (!n || !d.on) return;
  double l = std::hypot(px, pz);
  if (l < 1e-9) l = 1;
  double nx = px / l, nz = pz / l;
  d.x += px; d.z += pz;
  double vn = d.vx * nx + d.vz * nz;
  if (solid && -vn > CRASH_V) { crash(-vn, nx, nz); return; }
  if (solid && -vn > KNOCK_V) knock(-vn, nx, nz, now);
  if (vn < 0) {
    d.vx -= nx * vn * 1.2; d.vz -= nz * vn * 1.2;
    d.vx *= 0.85; d.vz *= 0.85;
    d.yawRate *= 0.6;
    if (-vn > 2 && now - bangT_ > 0.3) { bangT_ = now; body_.vPitch -= std::min(0.6, -vn * 0.04); events.push_back({VehicleEvent::Type::Bump, float(std::min(0.7, -vn / 16)), ""}); }
  }
}

// A guardrail: a glancing collision, never a dead stop; over 100 km/h and 15 degrees or more into it, it breaks
void Drive::railHit(double px, double pz, int rk, double now) {
  D& d = d_;
  double l = std::hypot(px, pz);
  if (l < 1e-6) return;
  double nx = px / l, nz = pz / l;
  const Guardrail* g = rk >= 0 ? &t_.rails[size_t(rk)] : nullptr;
  double gl = g ? std::hypot(g->bx - g->ax, g->bz - g->az) : 0;
  double gs = gl > 1e-3 && (g->az - g->bz) * nx + (g->bx - g->ax) * nz < 0 ? -1 : 1;
  double into0 = std::max(-(d.vx * nx + d.vz * nz), gl > 1e-3 ? -gs * (d.vx * (g->az - g->bz) + d.vz * (g->bx - g->ax)) / gl : -1e30), sp0 = std::hypot(d.vx, d.vz);
  auto breakNear = [&](double x, double z) {   // breakables.breakRail: the sections within ~6 m of the hit
    bool any = false;
    for (auto& q : t_.rails) {
      if (q.tunnel || q.offUntil > now) continue;
      double ex = q.bx - q.ax, ez = q.bz - q.az, l2 = ex * ex + ez * ez;
      if (l2 < 1e-9) continue;
      double t = clamp(((x - q.ax) * ex + (z - q.az) * ez) / l2, 0, 1);
      if (std::hypot(q.ax + ex * t - x, q.az + ez * t - z) < 6) { q.offUntil = now + 90; any = true; knocked.push_back({int(&q - t_.rails.data()), true, d.vx, d.vz}); }
    }
    return any;
  };
  if (g && !g->tunnel) {
    if (d.thruSet && sp0 > KNOCK_V && d.start - d.thruT < 1.5 && std::hypot(d.x - d.thruX, d.z - d.thruZ) < 12 && breakNear(d.x, d.z)) return;
    if (sp0 > RAIL_BREAK_V && into0 > sp0 * RAIL_BREAK_SIN && breakNear(d.x, d.z)) { d.thruSet = true; d.thruX = d.x; d.thruZ = d.z; d.thruT = d.start; railBreak(into0, nx, nz); return; }
  }
  d.x += px; d.z += pz;
  double vn = d.vx * nx + d.vz * nz;
  double tx = -nz, tz = nx, vt = d.vx * tx + d.vz * tz;
  if (vt < 0) { tx = -tx; tz = -tz; vt = -vt; }
  if (vn < -0.05) {
    const double er = 0.3, mu = 0.22, into = -vn;
    double vt2 = std::max(vt * 0.35, vt - mu * (1 + er) * into);
    double vn2 = er * into + 0.4;
    d.vx = tx * vt2 + nx * vn2; d.vz = tz * vt2 + nz * vn2;
    double sp = std::hypot(d.vx, d.vz);
    if (sp > 1) {
      double fx = std::sin(d.yaw), fz = std::cos(d.yaw);
      bool back = d.vx * fx + d.vz * fz < 0;
      double travel = std::atan2(back ? -d.vx : d.vx, back ? -d.vz : d.vz), err = wrapPi(travel - d.yaw);
      d.yaw = wrapPi(d.yaw + clamp(err * 0.55, -0.35, 0.35));
      d.yawRate = d.yawRate * 0.3 + clamp(err, -1.0, 1.0) * 0.6;
    } else d.yawRate *= 0.5;
    if (into > KNOCK_V * 1.4) knock(into, nx, nz, now);
    body_.vRoll += (rnd() - 0.5) * std::min(0.5, into * 0.05);
    body_.vPitch -= std::min(0.3, into * 0.02);
    if (into > 1.2 && now - bangT_ > 0.22) { bangT_ = now; events.push_back({VehicleEvent::Type::RailHit, float(std::min(1.0, into / 14)), ""}); }
  }
  d.railSlide = std::max(d.railSlide, vt);
  d.railT = 0.12;
}

void Drive::railBreak(double into, double nx, double nz) {
  D& d = d_;
  Parked& e = parked[size_t(d.e)];
  double add = 6 + into * 0.6;
  if (d.crash) { d.vx *= 0.64; d.vz *= 0.64; return; }
  if (into >= EXTREME_V || e.damage + add >= 100) { crash(std::max(into, CRASH_V), nx, nz); return; }
  e.damage = std::min(99.0, e.damage + add);
  knockT_ = now_;
  dent(nx, nz, std::min(0.8, 0.4 + into / 40));
  d.vx *= 0.64; d.vz *= 0.64;
  double side = rnd() < 0.5 ? -1 : 1;
  d.yawRate = clamp(d.yawRate + side * 0.5, -2, 2);
  body_.vPitch -= 0.7; body_.vRoll += side * 0.4;
  shake_ = std::max(shake_, 0.7);
  events.push_back({VehicleEvent::Type::Break, 0.45f, "Through the guardrail - car damage " + std::to_string(int(e.damage)) + "%"});
}

// other cars and the buses (drive.js bash): pushed apart, an impulse when closing; the other car knocked aside
void Drive::bash(double) {
  D& d = d_;
  if (!d.on) return;
  std::vector<OtherBody> others;
  if (gatherOthers) gatherOthers(others);
  for (size_t i = 0; i < parked.size(); i++) {
    const Parked& e = parked[i];
    if (e.driving || std::fabs(e.x - d.x) > 12 || std::fabs(e.z - d.z) > 12) continue;
    OtherBody o; o.box = {e.x, e.z, e.yaw, 0.97, e.length / 2}; o.vx = e.svx; o.vz = e.svz; o.w = e.sw; o.mass = e.spec ? e.spec->mass : 1700; o.kind = 2; o.id = int(i);
    others.push_back(o);
  }
  const double m1 = d.spec->mass, I1 = (m1 * (4 * d.half * d.half + d.w * d.w)) / 12;
  Obb A{d.x, d.z, d.yaw, d.w / 2, d.half};
  double fx = std::sin(d.yaw), fz = std::cos(d.yaw);
  for (const OtherBody& B : others) {
    Hit hit;
    if (!obb(A, B.box, hit)) continue;
    double m2 = B.mass, I2 = (m2 * (4 * B.box.hd * B.box.hd + 4 * B.box.hw * B.box.hw)) / 12;
    double r1x = hit.px - d.x, r1z = hit.pz - d.z, r2x = hit.px - B.box.x, r2z = hit.pz - B.box.z;
    bool bus = B.kind == 1;
    double w2 = bus ? 0 : B.w;
    double v1x = d.vx + d.yawRate * r1z, v1z = d.vz - d.yawRate * r1x, v2x = B.vx + w2 * r2z, v2z = B.vz - w2 * r2x;
    double vn = (v1x - v2x) * hit.nx + (v1z - v2z) * hit.nz;
    bool bashed = -vn > 1.3;
    double share = bashed && !bus ? m2 / (m1 + m2) : 1;
    d.x += hit.nx * hit.depth * share; d.z += hit.nz * hit.depth * share;
    A.x = d.x; A.z = d.z;
    if (vn >= 0) continue;
    const double er = 0.28;
    double rn1 = r1z * hit.nx - r1x * hit.nz, rn2 = r2z * hit.nx - r2x * hit.nz;
    double J = (-(1 + er) * vn) / (1 / m1 + (bashed && !bus ? 1 / m2 + (rn2 * rn2) / I2 : 0) + (rn1 * rn1) / I1);
    d.vx += J / m1 * hit.nx; d.vz += J / m1 * hit.nz;
    d.yawRate += clamp(((r1z * hit.nx - r1x * hit.nz) * J) / I1, -1.5, 1.5) * 0.5;
    if (!bashed) continue;
    double hard = std::min(1.0, -vn / 12);
    if (!bus) {
      double dvx = (-J / m2) * hit.nx, dvz = (-J / m2) * hit.nz, dw = clamp((-(r2z * hit.nx - r2x * hit.nz) * J) / I2, -2.5, 2.5);
      if (B.kind == 2) { Parked& e = parked[size_t(B.id)]; e.svx = B.vx + dvx; e.svz = B.vz + dvz; e.sw = w2 + dw; e.x -= hit.nx * hit.depth * (1 - share); e.z -= hit.nz * hit.depth * (1 - share); }
      else if (onKnock) onKnock(B, B.vx + dvx, B.vz + dvz, w2 + dw);
    }
    bool headOn = std::fabs(hit.nx * fx + hit.nz * fz) > 0.6;
    if (-vn > CRASH_V && (bus || headOn)) { crash(-vn, hit.nx, hit.nz); return; }
    if (-vn > KNOCK_V) knock(-vn * (headOn ? 1 : bus ? 0.8 : 0.7), hit.nx, hit.nz, now_);
    if (now_ - bangT_ > 0.25) { bangT_ = now_; body_.vPitch -= 0.25 * hard; body_.vRoll += (rnd() - 0.5) * 0.6 * hard; events.push_back({VehicleEvent::Type::Bump, float(0.25 + 0.6 * hard), ""}); }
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
    e.x += e.svx * h; e.z += e.svz * h; e.yaw = wrapPi(e.yaw + e.sw * h);
    e.y = world_.meshHeight(e.x, e.z) + 0.03;
    if (e.wreckPose) {   // (a wreck shoved: it slides and turns as it lies)
      const dvec3 c(ox, oy, oz);
      e.wreckM = glm::translate(glm::dmat4(1), dvec3(e.x, e.y, e.z)) * glm::rotate(glm::dmat4(1), e.sw * h, dvec3(0, 1, 0)) * glm::translate(glm::dmat4(1), -c) * e.wreckM;
    }
  }
}

void Drive::knock(double v, double nx, double nz, double now) {
  D& d = d_;
  if (!d.on || d.crash || now - knockT_ < 0.6) return;
  knockT_ = now;
  Parked& e = parked[size_t(d.e)];
  double add = 1 + (v - KNOCK_V) * 0.35;
  if (e.damage + add >= 100) { e.damage = 100; crash(CRASH_V, nx, nz); return; }
  e.damage = std::min(99.0, e.damage + add);
  dent(nx, nz, std::min(0.45, (v - KNOCK_V) / 22));
  shake_ = std::max(shake_, 0.35);
  events.push_back({VehicleEvent::Type::Knock, float(clamp(0.5 + (v - KNOCK_V) / 20, 0, 1)), "Knock - car damage " + std::to_string(int(e.damage)) + "%"});
}

// drive.js dent: a dent where it hit (n: from what you hit toward the car, world) in the car's frame (cardamage.js)
void Drive::dent(double nx, double nz, double hard) {
  if (!d_.on) return;
  Parked& e = parked[size_t(d_.e)];
  const double c = std::cos(d_.yaw), s = std::sin(d_.yaw), ix = -nx, iz = -nz;   // (the impact's direction from the car's middle)
  const vec3 size = e.vm ? e.vm->size : e.spec ? e.spec->size : vec3(1.9f, 1.5f, 4.7f);
  addDent(e.dents, ix * c - iz * s, ix * s + iz * c, hard, size, rnd() * 100);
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
  if (d_.on && cockpit_) cockpit_->draw(r, carMatrix(), clamp(-at_.steer * 3, -WHEEL_TURN, WHEEL_TURN));
}

void Drive::crash(double v, double nx, double nz) {
  D& d = d_;
  if (!d.on || d.crash) return;
  double hard = clamp((v - CRASH_V) / 14, 0, 1);
  Parked& e0 = parked[size_t(d.e)];
  e0.damage = std::min(100.0, e0.damage + (v >= EXTREME_V ? 100 : 7 + (v - CRASH_V) * 0.55));
  knockT_ = now_;
  dent(nx, nz, std::min(1.0, 0.45 + hard * 0.55 + (e0.damage >= 100 ? 0.2 : 0)));
  if (e0.damage < 100) {
    d.vx = d.vx * 0.22 + nx * v * 0.12; d.vz = d.vz * 0.22 + nz * v * 0.12;
    double side = rnd() < 0.5 ? -1 : 1;
    d.yawRate = clamp(d.yawRate + side * (0.3 + hard * 0.8), -2, 2);
    body_.vPitch -= 1.2 * (0.5 + hard); body_.vRoll += side * 0.6 * (0.4 + hard);
    shake_ = 0.75;
    events.push_back({VehicleEvent::Type::Crash, float(0.5 + 0.5 * hard), "Crash - car damage " + std::to_string(int(e0.damage)) + "%"});
    return;
  }
  // wrecked: it may roll over (fast or on a steep slope) or spin into the snow; then you are out beside it
  const double e = 1.5;
  double gx = (world_.groundHeight(d.x + e, d.z, d.y + 1) - world_.groundHeight(d.x - e, d.z, d.y + 1)) / (2 * e);
  double gz = (world_.groundHeight(d.x, d.z + e, d.y + 1) - world_.groundHeight(d.x, d.z - e, d.y + 1)) / (2 * e);
  bool steep = std::hypot(gx, gz) > 0.42, rolls = (v > 70 / 3.6 || steep) && rnd() < 0.75;
  double side = rnd() < 0.5 ? -1 : 1;
  d.crash = true; d.crashT = 0; d.crashRoll = 0; d.crashRollTo = rolls ? side * (rnd() < 0.55 ? PI / 2 : PI) : 0; d.crashRate = 3.2 + rnd() * 1.6;
  double keep = rolls ? 0.35 : 0.1;
  d.vx = d.vx * keep + nx * v * 0.12; d.vz = d.vz * keep + nz * v * 0.12;
  d.yawRate = clamp(d.yawRate + side * (0.6 + hard * 1.8), -3.2, 3.2);
  body_.vPitch -= 1.6 * (0.5 + hard); body_.vRoll += side * 0.8 * (0.4 + hard);
  shake_ = 1;
  e0.wrecked = true;
  events.push_back({VehicleEvent::Type::Crash, 1.0f, "Crashed - the car is wrecked"});
  if (onWreck) onWreck(d.e);
}

void Drive::crashStep(double h) {
  D& d = d_;
  double sp = std::hypot(d.vx, d.vz), dec = 0.9 * G * h;
  if (sp > dec) { d.vx -= d.vx / sp * dec; d.vz -= d.vz / sp * dec; } else { d.vx = d.vz = 0; }
  d.yawRate *= std::exp(-h * 1.6);
  d.yaw = wrapPi(d.yaw + d.yawRate * h);
  d.x += d.vx * h; d.z += d.vz * h;
  d.y = world_.groundHeight(d.x, d.z, d.y + 1); d.air = false; d.vy = 0;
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
  wheelSpin_ = std::fmod(wheelSpin_ + (d.vx * std::sin(d.yaw) + d.vz * std::cos(d.yaw)) * dt / 0.34, 2 * PI);   // (Phase 7: the wheels roll, r ~0.34 m)
  placeCamera(dt, in);
  if (cockpit_) {
    Cockpit::State s;
    s.pos = pos(); s.yaw = at_.yaw; s.speed = speed(); s.rpm = d.rpm; s.load = d.load; s.brake = d.brkP; s.lat = d.lat; s.along = d.la;
    s.slip = slip(); s.damage = damage(); s.boost = d.boost; s.steer = d.steer; s.gear = d.gear; s.gi = d.gi;
    s.lights = d.lights; s.hand = d.hand; s.crashed = d.crash; s.start = d.start; s.hour = hour_; s.dyn = d.dyn;
    cockpit_->update(dt, s);
  }
  // a wreck: the car comes to rest, then you are out beside it (the game takes you out: exit is allowed)
  // (drive.js: crash.t > 1.9, slow, the roll done -> wreckOut: the game takes you out beside it, wreckOut())
  if (d.crash && d.crashT > 1.9 && speed() < 1.2 && std::fabs(d.crashRollTo - d.crashRoll) < 0.05) wreckDone_ = true;
}

// (the body on its springs; Dec 31 2026. The ground it is on is the one under its wheels, not under its middle)
void Drive::springs(double dt) {
  dvec2 at[4]; double g[4];
  wheelsAt(at, g);
  body_.step(dt, at, g, d_.y, d_.la, d_.yawRate * std::hypot(d_.vx, d_.vz), d_.air, d_.y, d_.vy);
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
  if (d.crash || speed() >= UNSTUCK_V) { events.push_back({VehicleEvent::Type::Bump, 0, "Unstuck: only when stuck (stopped)"}); return; }
  if (now_ - unstuckT_ < UNSTUCK_CD) { events.push_back({VehicleEvent::Type::Bump, 0, "Unstuck again in " + std::to_string(int(std::ceil(UNSTUCK_CD - (now_ - unstuckT_)))) + " s"}); return; }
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
  if (!found) { events.push_back({VehicleEvent::Type::Bump, 0, "No clear spot nearby"}); return; }
  unstuckT_ = now_;
  d.x = bx; d.z = bz; d.yaw = byaw;
  d.y = world_.groundHeight(bx, bz, d.y + 3);
  d.vx = d.vz = d.vy = 0; d.yawRate = 0; d.air = false; d.steer = d.steerV = 0;
  d.flipT = 0; d.stuckT = 0; d.restSet = false;
  d.la = d.lat = d.ltX = d.ltY = d.fyF = d.fyR = d.spin = d.lock = d.slip = d.squeal = 0; d.gripSet = false; d.thrP = d.brkP = 0; d.gear = 'D'; d.gi = 0; d.railT = 0; d.railSlide = 0;
  camReady_ = false;
  settle();
  events.push_back({VehicleEvent::Type::Bump, 0, "Unstuck"});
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
    if (!e.dents.empty() && dist < 70) vm = models_.dented(vm, e.uid, e.dents);
    if (mine && view_ == View::Cockpit) vm = models_.cabinView(vm, e.name);
    // (drive.js updateBody: the steering wheel ~100 degrees either way at full lock: -steer x 3 about its column)
    draw.addCar(*vm, M, dist < 70 ? 0 : 1, e.paint, mine ? wheelSpin_ : 0, mine ? at_.steer : 0, mine ? clamp(-at_.steer * 3, -WHEEL_TURN, WHEEL_TURN) : 0, vec4(1, 1, 1, 0), mine ? at_.wheel : nullptr);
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
