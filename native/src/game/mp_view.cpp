// The other players drawn, and the multiplayer overlays (see mp_view.h).
#include "game/mp_view.h"
#include "engine/asset_manager.h"
#include "engine/renderer.h"
#include "core/log.h"
#include "game/economy.h"
#include "player/outfits.h"
#include "engine/ui.h"
#include "game/mp_session.h"
#include "game/people.h"
#include "game/vehicles.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr double TAG_FAR = 150, HIDE_FAR = 2500;
using namespace ui_color;

std::string str(const Json& j, const char* k) { auto it = j.find(k); return it != j.end() && it->is_string() ? it->get<std::string>() : ""; }
bool atOf(const Json& v, dvec3& p, double& yaw) {
  if (!v.is_object() || !v.contains("at") || !v["at"].is_array() || v["at"].size() < 4) return false;
  const Json& a = v["at"];
  for (int i = 0; i < 4; i++) if (!a[size_t(i)].is_number()) return false;
  p = dvec3(a[0].get<double>(), a[1].get<double>(), a[2].get<double>());
  yaw = a[3].get<double>();
  return true;
}
// "car:Owner:1" -> kind, owner, seat
bool parseVeh(const std::string& v, std::string& k, std::string& owner, int& seat) {
  size_t a = v.find(':'), b = v.rfind(':');
  if (a == std::string::npos || b == a) return false;
  k = v.substr(0, a); owner = v.substr(a + 1, b - a - 1); seat = std::atoi(v.c_str() + b + 1);
  return true;
}
bool visible(const RemotePlayer& r, const std::string& interior, const dvec3& cam) {
  if (!r.ok || r.interior != interior) return false;
  return std::hypot(r.sm.x - cam.x, r.sm.z - cam.z) < HIDE_FAR;
}
} // namespace

bool mpCarFrame(const Multiplayer& mp, const VehicleModels& vm, const std::string& owner, glm::dmat4& car, CarTemplate& t, double& roll) {
  for (const auto& [id, r] : mp.players) {
    if (r.name != owner || !r.vehs.contains("car") || !r.vehs["car"].is_object()) continue;
    const Json& v = r.vehs["car"];
    const std::string model = str(v.value("cfg", Json::object()), "id");
    const VehicleModel* m = vm.car(model);
    if (!m || !m->ok()) return false;
    dvec3 p;
    double yaw;
    roll = 0;
    if (r.ok && (r.flags & net::F::car) && r.interior.empty()) { p = r.sm; yaw = r.smYaw; roll = std::clamp(r.lean, -3.2, 3.2); }
    else if (!atOf(v, p, yaw)) return false;
    // (as addDraw draws it)
    car = glm::translate(glm::dmat4(1), p + dvec3(0, 0.02, 0)) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), roll, dvec3(0, 0, 1));
    t = CarTemplate::of(carSeatsFor(model), double(m->size.y));
    return true;
  }
  return false;
}

void MpView::addPeople(const Multiplayer& mp, People& people, const dvec3& cam, const std::string& interior, double dt) {
  helis_.clear();
  tags_.clear();
  trace.clear();
  flyT_ += dt;
  // (vehicles.js updateHeli) a helicopter left parked out on the mountain (their veh record: heli { at })
  if (interior.empty()) for (const auto& [hid, hr] : mp.players) {
    dvec3 hp; double hyaw;
    if (hr.ok && net::St(hr.st) != net::St::Fly && hr.vehs.contains("heli") && atOf(hr.vehs["heli"], hp, hyaw) && glm::length(hp - cam) < 3000) { RescueDraw o; o.heli = true; o.hp = hp; o.yaw = hyaw; helis_.push_back(o); }
  }
  int fallback = people.kind("skier_blue");
  for (const auto& [id, r] : mp.players) {
    if (!visible(r, interior, cam)) { trace += std::to_string(id) + (r.ok ? r.interior != interior ? ":other-room " : ":far " : ":no-rows "); continue; }
    std::string ch = r.look.is_object() ? str(r.look, "c") : "";
    int kind = ch.empty() ? -1 : people.kind(ch);
    if (kind < 0) kind = fallback;
    if (kind < 0) { trace += std::to_string(id) + ":nokind "; continue; }
    // their walk / ski cycle: advanced by their own speed here
    auto it = std::find_if(phases_.begin(), phases_.end(), [&, id = id](auto& e) { return e.first == id; });
    if (it == phases_.end()) { phases_.push_back({id, 0.0}); it = phases_.end() - 1; }
    double spd = std::hypot(r.vel.x, r.vel.z);
    Person p;
    p.kind = kind;
    p.pos = r.sm;
    p.yaw = r.smYaw;
    p.skis = (r.flags & net::F::skisOn) != 0;
    p.lean = float(std::clamp(r.lean, -0.8, 0.8));
    std::string vk, owner;
    int seat = 0;
    bool inVeh = !r.veh.empty() && parseVeh(r.veh, vk, owner, seat);
    switch (net::St(r.st)) {
      case net::St::Ski: p.anim = (r.flags & net::F::tuck) ? PAnim::Tuck : PAnim::Ski; it->second += dt; break;
      case net::St::Sit: case net::St::Ride: p.anim = PAnim::Sit; p.skis = p.skis && vk != "car" && vk != "bus" && vk != "train" && vk != "express"; break;
      case net::St::Drive:
        p.anim = PAnim::Sit; p.skis = false; break;     // (at the wheel of their car (below), or astride a snowmobile)
      case net::St::Fall: p.anim = PAnim::Lie; break;
      case net::St::Fly: p.anim = PAnim::Idle; break;
      default:
        p.anim = spd > 4.5 ? PAnim::Run : spd > 0.35 ? PAnim::Walk : PAnim::Idle;
        it->second += p.anim == PAnim::Idle ? dt : spd * dt / (p.anim == PAnim::Run ? 2.2 : 1.16);
        break;
    }
    p.phase = it->second;
    // (vehicles.js seatFor) in a car: at the wheel of their own, riding with someone, riding in YOUR car (in its seat as
    // it is drawn here: no lag): the seat point of that car, the legs into its footwell (remote.js carLegs: seatLegs)
    std::string carOwner;
    int carSeat = 0;
    if (inVeh && vk == "car") { carOwner = owner; carSeat = seat; }
    else if (net::St(r.st) == net::St::Drive && (r.flags & net::F::car)) carOwner = r.name;
    if (!carOwner.empty()) {
      glm::dmat4 M(1);
      CarTemplate ct;
      double roll = 0;
      bool ok = carOwner == mp.name ? myCar && myCar(M, ct) : models && mpCarFrame(mp, *models, carOwner, M, ct, roll);
      if (!ok && carOwner == mp.name && myCarSeat) {   // (a car without seat hints)
        dvec3 sp;
        double yaw;
        if (myCarSeat(seat, sp, yaw)) { p.pos = sp; p.yaw = yaw; p.anim = PAnim::Sit; p.skis = false; }
      }
      if (!ok && net::St(r.st) == net::St::Drive) continue;   // (their car not drawn here: nothing to sit in)
      if (ok && std::fabs(roll) > 0.6) continue;              // (rolled over: inside the car, as on their screen)
      three::V3 pts[4];
      int n = ok ? carSeatPoints(ct, pts) : 0;
      if (n > 0) {
        int s = std::max(0, std::min(carSeat, n - 1));
        p.pos = dvec3(M * glm::dvec4(pts[s], 1));
        p.yaw = std::atan2(M[2][0], M[2][2]);
        p.anim = PAnim::Sit; p.skis = false;
        p.car.how = CarSeatRef::Seated; p.car.car = M; p.car.t = ct; p.car.seat = carSeat; p.car.driver = carSeat == 0;
      }
    }
    // in a car seat / astride a snowmobile: the seated crowd figure (the legs into the footwell); everyone else is the
    // game's own skier rig posed from their presence, as remote.js poseOne does (below)
    const bool sledding = net::St(r.st) == net::St::Drive && (r.flags & net::F::sled);
    // the rescue coming for them (vehicles.js rescueSeat): on the winch hook, in the cabin's seat; hidden in the ambulance
    int rs = 0;
    dvec3 rseat(0);
    double ryaw = 0;
    bool held = updateRescue(r, dt, cam, interior.empty(), rs, rseat, ryaw);
    // (vehicles.js updateHeli) flying their helicopter: the row is its pose (crouch / lean = pitch / roll, F.lights = the
    // rotor at flight power); they sit in its cabin
    if (!held && net::St(r.st) == net::St::Fly && interior.empty() && rescuePoint) {
      RescueDraw o;
      o.heli = true; o.hp = r.sm; o.yaw = r.smYaw; o.pitch = r.crouch; o.roll = r.lean; o.rpm = (r.flags & net::F::lights) ? 1.0 : 0.4; o.time = flyT_;
      helis_.push_back(o);
      rseat = rescuePoint(o, true); ryaw = r.smYaw; held = true;
    }
    if (rs == 3) { trace += std::to_string(id) + ":ambulance "; continue; }
    // (vehicles.js seatFor: TRANSIT) riding a shared cabin / chair / train / bus: the seat of that vehicle as drawn here
    if (!held && inVeh && vk != "car" && transitSeat && interior.empty() && transitSeat(vk, owner, seat, rseat, ryaw)) held = true;
    const bool paused = (r.flags & net::F::paused) != 0;
    if (p.car.how == CarSeatRef::Seated || !carOwner.empty() || sledding || !ground || !people.kindOf(kind).rig) {
      // (in a car: no name over their head, the car's own tag says whose it is)
      if (carOwner.empty() && p.car.how != CarSeatRef::Seated) tags_.push_back({id, p.pos, glm::length(p.pos - cam), paused});
      people.add(p);
      trace += std::to_string(id) + ":figure ";
      continue;
    }
    trace += std::to_string(id) + ":rig ";
    poseRig(r, people, kind, cam, dt, held ? &rseat : nullptr, ryaw);
    if (auto av = avs_.find(id); av != avs_.end()) tags_.push_back({id, dvec3(av->second.R.rig.rootPos), av->second.dist, paused});
  }
  updateChasers(mp, cam, interior.empty(), dt);
  // (a rescue whose player is out of sight / inside still runs its clock; gone with the player)
  for (const auto& [id, r] : mp.players) if (!visible(r, interior, cam) && rescues_.count(id)) { int s; dvec3 q; double y; updateRescue(r, dt, cam, interior.empty(), s, q, y); }
  for (auto it = avs_.begin(); it != avs_.end();) { if (!mp.players.count(it->first)) { freeAv(it->second); it = avs_.erase(it); } else ++it; }
  for (auto it = rescues_.begin(); it != rescues_.end();) { if (!mp.players.count(it->first)) it = rescues_.erase(it); else ++it; }
}

// net/vehicles.js updateRescue + rescueSeat: their rescue's helicopter and ambulance eased toward the rows (~6 a second),
// the helicopter led along its velocity; true with the seat it holds them in (s 1: the winch hook, 2: the cabin)
bool MpView::updateRescue(const RemotePlayer& r, double dt, const dvec3& cam, bool outdoors, int& s, dvec3& seat, double& seatYaw) {
  s = 0;
  auto it = r.vehs.find("rescue");
  if (it == r.vehs.end() || !it->is_object()) { rescues_.erase(r.pid); return false; }
  const Json& vr = *it;
  Resc& w = rescues_[r.pid];
  const bool fresh = w.seq != r.rescueSeq;
  if (fresh) { w.seq = r.rescueSeq; w.age = 0; }
  w.age += dt; w.t += dt; w.clock += dt;
  w.show = false;
  w.out = RescueDraw();
  // (nothing new from them for 10 s: it all goes; their helicopter 8 s after they got into the ambulance, whatever the rows say)
  if (w.age > 10) { w.h.posed = false; w.a.posed = false; return false; }
  s = vr.value("s", 0);
  w.ambT = s == 3 ? w.ambT + dt : 0;
  auto arr = [&](const char* k, size_t n) { auto q = vr.find(k); return q != vr.end() && q->is_array() && q->size() >= n; };
  const bool heliOn = arr("h", 7) && w.ambT < 8;
  const double e = 1 - std::exp(-dt * 7), ahead = std::min(w.age, 0.35);
  auto wrapPi = [](double a) { return std::atan2(std::sin(a), std::cos(a)); };
  auto& H = w.h;
  if (heliOn) {
    const Json& a = vr["h"];
    auto n = [&](size_t i) { return a[i].is_number() ? a[i].get<double>() : 0.0; };
    if (fresh) {
      // its velocity from the last two poses
      const double gap = w.clock - H.at;
      if (H.posed && gap > 0.05 && gap < 1) { H.vx = (n(0) - H.tx) / gap; H.vy = (n(1) - H.ty) / gap; H.vz = (n(2) - H.tz) / gap; } else H.vx = H.vy = H.vz = 0;
      H.at = w.clock;
      H.tx = n(0); H.ty = n(1); H.tz = n(2); H.tyaw = n(3); H.tp = n(4); H.tr = n(5);
      if (!H.posed || std::hypot(H.tx - H.x, H.tz - H.z) > 60) { H.x = H.tx; H.y = H.ty; H.z = H.tz; H.yaw = H.tyaw; H.pitch = H.tp; H.roll = H.tr; H.posed = true; }
    }
    H.x += (H.tx + H.vx * ahead - H.x) * e; H.y += (H.ty + H.vy * ahead - H.y) * e; H.z += (H.tz + H.vz * ahead - H.z) * e;
    H.yaw = wrapPi(H.yaw + wrapPi(H.tyaw - H.yaw) * e); H.pitch += (H.tp - H.pitch) * e; H.roll += (H.tr - H.roll) * e;
    w.rpm += (std::clamp(n(6), 0.0, 1.0) - w.rpm) * (1 - std::exp(-dt * 1.5));
    if (outdoors && glm::length(dvec3(H.x, H.y, H.z) - cam) < 3000) {
      w.out.heli = true; w.out.hp = dvec3(H.x, H.y, H.z); w.out.yaw = H.yaw; w.out.pitch = H.pitch; w.out.roll = H.roll; w.out.rpm = w.rpm; w.out.time = w.t;
      w.out.rope = vr.value("rope", 0.0);
      w.show = true;
    }
  } else H.posed = false;
  auto& A = w.a;
  if (arr("a", 5)) {
    const Json& a = vr["a"];
    auto n = [&](size_t i) { return a[i].is_number() ? a[i].get<double>() : 0.0; };
    if (fresh) {
      A.tx = n(0); A.tz = n(2); A.tyaw = n(3); A.tv = n(4);
      if (!A.posed || std::hypot(A.tx - A.x, A.tz - A.z) > 25) { A.x = A.tx; A.z = A.tz; A.yaw = A.tyaw; A.posed = true; }
    }
    const double gx = A.tx + std::sin(A.tyaw) * ahead * A.tv, gz = A.tz + std::cos(A.tyaw) * ahead * A.tv;
    A.x += (gx - A.x) * e; A.z += (gz - A.z) * e; A.yaw = wrapPi(A.yaw + wrapPi(A.tyaw - A.yaw) * e);
    if (outdoors && glm::length(dvec3(A.x, n(1), A.z) - cam) < 3000) {
      w.out.amb = true; w.out.ax = A.x; w.out.az = A.z; w.out.ayaw = A.yaw; w.out.lights = vr.value("l", false); w.out.time = w.t;
      w.show = true;
    }
  } else A.posed = false;
  // where the rescue holds them: the winch hook, the cabin's front seat
  if ((s == 1 || s == 2) && H.posed && rescuePoint) {
    RescueDraw o = w.out;
    o.hp = dvec3(H.x, H.y, H.z); o.yaw = H.yaw; o.pitch = H.pitch; o.roll = H.roll;
    seat = rescuePoint(o, s == 2);
    if (s == 1) seat.y += 1.0 - vr.value("rope", 0.0) - 0.9;
    seatYaw = H.yaw;
    return true;
  }
  return false;
}

// net/vehicles.js updateTow / updatePolice: a fresh pose (a new 'veh' row) is the target; the last one runs on at its
// speed for a third of a second at most, eased into (a jump over 25 m: snapped); beyond VEH_FAR or indoors not shown
void MpView::updateChasers(const Multiplayer& mp, const dvec3& cam, bool outdoors, double dt) {
  constexpr double VEH_FAR = 1800;
  auto wrapPi = [](double a) { return std::atan2(std::sin(a), std::cos(a)); };
  auto run = [&](Eased& w, bool fresh, double tx, double ty, double tz, double tyaw, double tv) {
    if (fresh) {
      w.tx = tx; w.ty = ty; w.tz = tz; w.tyaw = tyaw; w.tv = tv; w.age = 0;
      if (!w.posed || std::hypot(w.tx - w.x, w.tz - w.z) > 25) { w.x = w.tx; w.y = w.ty; w.z = w.tz; w.yaw = w.tyaw; w.posed = true; }
    }
    w.age += dt;
    const double ahead = std::min(w.age, 0.35) * w.tv, gx = w.tx + std::sin(w.tyaw) * ahead, gz = w.tz + std::cos(w.tyaw) * ahead;
    const double e = 1 - std::exp(-dt * 7);
    w.x += (gx - w.x) * e; w.z += (gz - w.z) * e; w.yaw = wrapPi(w.yaw + wrapPi(w.tyaw - w.yaw) * e);
    w.y = ground ? ground(w.x, w.z, w.ty + 2) : w.ty;
    w.show = outdoors && glm::length(dvec3(w.x, w.y, w.z) - cam) < VEH_FAR;
  };
  for (const auto& [id, r] : mp.players) {
    // their tow truck
    auto vt = r.vehs.find("tow");
    if (vt != r.vehs.end() && vt->is_object() && vt->contains("at") && (*vt)["at"].is_array() && (*vt)["at"].size() >= 4) {
      Tow& T = tows_[id];
      const std::string ref = vt->dump();
      const bool fresh = ref != T.ref;
      T.ref = ref;
      const Json& a = (*vt)["at"];
      run(T.w, fresh, a[0].get<double>(), a[1].get<double>(), a[2].get<double>(), a[3].get<double>(), vt->value("v", 0.0));
    } else if (auto it = tows_.find(id); it != tows_.end()) { it->second.w.show = false; it->second.w.posed = false; }
    // the patrol cars chasing them
    auto vp = r.vehs.find("police");
    if (vp != r.vehs.end() && vp->is_object() && vp->contains("cars") && (*vp)["cars"].is_array() && !(*vp)["cars"].empty()) {
      Cops& C = police_[id];
      const std::string ref = vp->dump();
      const bool fresh = ref != C.ref;
      C.ref = ref;
      const Json& cars = (*vp)["cars"];
      if (C.cars.size() < cars.size()) C.cars.resize(cars.size());
      for (size_t k = 0; k < C.cars.size(); k++) {
        if (k >= cars.size() || !cars[k].is_array() || cars[k].size() < 5) { C.cars[k].show = false; continue; }
        const Json& a = cars[k];
        run(C.cars[k], fresh, a[0].get<double>(), a[1].get<double>(), a[2].get<double>(), a[3].get<double>(), a[4].get<double>());
      }
    } else if (auto it = police_.find(id); it != police_.end()) for (Eased& w : it->second.cars) w.show = false;
  }
  for (auto it = tows_.begin(); it != tows_.end();) { if (!mp.players.count(it->first)) it = tows_.erase(it); else ++it; }
  for (auto it = police_.begin(); it != police_.end();) { if (!mp.players.count(it->first)) it = police_.erase(it); else ++it; }
}

MpView::~MpView() { for (auto& [pid, a] : avs_) freeAv(a); }

void MpView::freeAv(Av& a) {
  if (dev) for (auto& t : a.tex) dev->destroy(t);
  a.tex.clear();
  a.dressed.reset();
}

// remote.js ensureRig: their skis (makeRig(look.c, look.s): skiById(s) || the rental's model) and their outfit
// (applyOutfit(rig, look.c, look.o): the four slots' item ids, null = the skier's own piece); only the outfit changed:
// re-dressed, not rebuilt
void MpView::dress(Av& a, const RemotePlayer& r, People& people, int kind) {
  const Json& L = r.look;
  std::string ids[4];
  static const char* SLOT[4] = {"jacket", "trousers", "helmet", "lens"};
  if (L.is_object() && L.contains("o") && L["o"].is_object())
    for (int i = 0; i < 4; i++) { auto it = L["o"].find(SLOT[i]); if (it != L["o"].end() && it->is_string()) ids[i] = it->get<std::string>(); }
  const std::string key = std::to_string(kind) + "|" + ids[0] + "|" + ids[1] + "|" + ids[2] + "|" + ids[3];
  if (key == a.outfitKey) return;
  a.outfitKey = key;
  freeAv(a);
  const PeopleKind& K = people.kindOf(kind);
  if (!dev || !K.rig) return;
  const OutfitLook look = outfitLookOf(ids[0], ids[1], ids[2], ids[3]);
  if (!look.any()) return;
  a.dressed = dressModel(*dev, *K.rig, look, a.tex);
  SL_INFO("mp: %s wears %s %s %s %s -> %s", r.name.c_str(), ids[0].c_str(), ids[1].c_str(), ids[2].c_str(), ids[3].c_str(), a.dressed ? "baked" : "the original");
}

// remote.js poseOne: the avatar is the game's own skier rig, posed from their presence (ski / walk / sit / a wipeout)
void MpView::poseRig(const RemotePlayer& r, People& people, int kind, const dvec3& cam, double dt, const dvec3* seatAt, double seatYaw) {
  Av& a = avs_[r.pid];
  const PeopleKind& K = people.kindOf(kind);
  const std::string skiId = r.look.is_object() ? str(r.look, "s") : "";
  if (!a.built || a.kind != kind || a.skiId != skiId) {
    freeAv(a);
    a = Av();
    a.kind = kind; a.built = true; a.skiId = skiId;
    a.R.kind = kind; a.R.gear = 3;
    const SkiDef* sk = skiById(skiId);
    a.gear = assets ? rigGear(*assets, sk ? sk->model : kSkis[0].model, true) : people.gear(3);
    if (!a.gear) a.gear = people.gear(3);
    a.R.rig.init(K.rig, a.gear, true, true, ground);   // (main.js makeRig(c, s, { poles: true, ai: true }))
    a.R.rig.setCarry(false);
    a.snap = true;
  }
  dress(a, r, people, kind);
  a.frame = frame_;
  dvec3 pos = seatAt ? *seatAt : r.sm;   // (held by their rescue: the winch hook / the cabin seat, as drawn here)
  // a patient in a hospital bed (lying there, state fall inside the hospital): on the bed as you see it here
  const bool patient = !seatAt && patientSpot && r.interior == "hospital" && net::St(r.st) == net::St::Fall;
  if (patient) pos = patientSpot(pos.x);
  const double d = glm::length(pos - cam);
  a.dist = d;
  SkierRig& rig = a.R.rig;
  // the gait's speed: the row's velocity, but never more than they really move here (smoothed): standing still
  // (paused mid-run, a stalled row) they stand idle, not running on the spot
  const double step = a.mHas ? std::hypot(pos.x - a.mx, pos.z - a.mz) : 0;
  a.mx = pos.x; a.mz = pos.z; a.mHas = true;
  if (dt > 0) a.mspd += (std::min(60.0, step / dt) - a.mspd) * (1 - std::exp(-dt * 6));
  const double speed = std::min(std::hypot(r.vel.x, r.vel.z), a.mspd * 1.25 + 0.1);
  const net::St S = net::St(r.st);
  const bool seated = seatAt || S == net::St::Sit || S == net::St::Ride || S == net::St::Drive || S == net::St::Fly;
  const bool fall = !seated && S == net::St::Fall;
  const bool inside = !r.interior.empty();
  RigState st;
  st.fp = 0;
  if (seated) {
    st.mode = RigMode::Sit; st.hasSeat = true; st.seat = three::V3(pos);
    if (S == net::St::Sit && inside) { st.hasBench = true; st.bench.back = -0.2; st.bench.front = 0.25; st.bench.floorY = pos.y - 0.45; st.bench.recline = 0; }   // (benchFor: a plain chair inside)
    // (benchFor outside: the world bench / deck chair they sit on, seating.js seatAt at their seat point. The seat
    // registry is not ported: its default seat shape (registerSeat: backrest 0.22 m behind, front edge 0.24 m ahead),
    // its floor the ground the prop stands on)
    else if (S == net::St::Sit && !seatAt && r.veh.empty() && ground) {
      const double fy = ground(pos.x, pos.z, pos.y);
      if (pos.y - fy > 0.25 && pos.y - fy < 1.2) { st.hasBench = true; st.bench.back = -0.22; st.bench.front = 0.24; st.bench.floorY = fy; st.bench.recline = 0; }
    }
  } else if (S == net::St::Ski) st.mode = RigMode::Ski;
  else if (fall) {
    // a wipeout as they send it (protocol.js fallFlags): the tumble's pitch and roll (crouch, lean), the tuck and the
    // get-up blended between the two rows round the sample, the side, the tumble axis, still in the air
    st.mode = RigMode::Fall;
    const net::FallInfo A = net::fallDecode(r.fa), B = net::fallDecode(r.fb), N = r.ff < 0.5 ? A : B;
    st.hasFall = true;
    st.fall.pitch = r.crouch; st.fall.roll = r.lean;
    st.fall.ball = A.ball + (B.ball - A.ball) * r.ff; st.fall.getUp = A.getUp + (B.getUp - A.getUp) * r.ff;
    st.fallSide = N.side; st.fallAir = N.air; st.hasFallHeading = true; st.fallHeading = r.smYaw + N.axis; st.fallT = 1;
  } else st.mode = speed > 0.1 ? RigMode::Walk : RigMode::Idle;
  st.heading = seatAt ? seatYaw : r.smYaw;
  st.speed = seated ? 0 : speed;
  st.crouch = seated || fall ? 0 : r.crouch; st.lean = seated || fall ? 0 : r.lean;
  st.hasEdge = true; st.edge = st.lean * 0.6;
  st.air = !seated && !fall && (r.flags & net::F::air); st.tuck = !seated && !fall && (r.flags & net::F::tuck);
  st.carry = !seatAt && !fall && (r.flags & net::F::carry);
  if (!seated && !fall && S != net::St::Ski) {
    // (native) a jump on foot as your own (foot_jump.cpp): their feet's height over the ground they walk on (remote.js
    // airY 0: the body stays on the snow and walks). Inside a room the floor is their own height: no jump shown
    st.footJump = true;
    if (!inside && ground) { const double ay = pos.y - ground(pos.x, pos.z, pos.y - 0.55); st.airY = ay > 0.06 && ay < 2.5 ? ay : 0; }
  }
  if (patient) {
    // (hospitalroom.js _pst: flat on the back, the pose set here, not decoded from the row's lossy pitch / flags)
    st = RigState();
    st.fp = 0; st.mode = RigMode::Fall; st.hasFall = true; st.fall.pitch = -PI / 2; st.fall.roll = 0; st.fall.ball = 0; st.fall.getUp = 0;
    st.fallSide = 1; st.fallAir = false; st.hasFallHeading = true; st.fallHeading = 0; st.fallT = 1; st.heading = 0; st.hasEdge = true; st.edge = 0;
  }
  a.st = st;
  st.hasNormal = true; st.normal = three::V3(0, 1, 0);
  rig.polesHidden = patient;   // (in bed: no skis, no poles, no snow)
  const bool skisVisible = !st.hasBench && !patient && (S == net::St::Ski || st.carry || (fall && (r.flags & net::F::skisOn)));
  if (a.skis != int(skisVisible)) { a.skis = int(skisVisible); rig.setSkisVisible(skisVisible); }
  // walking with skis: on the back (the rig's carry pose), never on the feet
  const bool carry = st.carry && S != net::St::Ski;
  if (a.carry != int(carry)) { a.carry = int(carry); rig.setCarry(carry); }
  a.animAcc += dt;
  if (patient) {
    // posed exactly as your own body in bed (posePatient): the root on the bed's spot, the mattress its floor, no blend,
    // the head showing, the arms by the side and the legs straight along the bed
    const double top = pos.y;
    rig.setGround([top](double, double, double) { return top; });
    rig.snapPose();
    rig.setHeadHidden(false);
    rig.rootPos = three::V3(pos);
    rig.update(std::max(1e-4, std::min(a.animAcc, 0.1)), st);
    rig.fx.clear();
    rig.bedPose(top);
    a.R.pose_();
    a.animAcc = 0;
    a.snap = true;
  } else if (d < 60 || a.animAcc > (d < 180 ? 0.06 : 0.15) || !a.R.posed) {
    // inside (a chalet's stairs, the Autohaus mezzanine, the ski shop, the prison): the floor is the row's own height
    // (their feet), not the world's terrain under the interior's coordinates (remote.js onFloor)
    if (inside) { const double fy = seated ? pos.y - 0.45 : pos.y; rig.setGround([fy](double, double, double) { return fy; }); }
    else rig.setGround(ground);
    if (a.snap) { a.snap = false; rig.snapPose(); }
    rig.rootPos = three::V3(pos);
    rig.update(std::max(1e-4, std::min(a.animAcc, 0.25)), st);
    rig.fx.clear();
    a.R.pose_();
    a.animAcc = 0;
  } else {
    // (between pose solves the posed skier is carried along rigidly)
    const three::V3 dl = three::V3(pos) - rig.rootPos;
    rig.rootPos = three::V3(pos);
    for (int k = 0; k < 2; k++) { rig.skis[k].p += dl; rig.poles[k].p += dl; }
  }
}

void MpView::drawWorld(Renderer& r, People& people) {
  rigsDrawn = rescuesDrawn = 0;
  for (auto& [pid, a] : avs_) {
    if (a.frame != frame_ || !a.R.posed) { if (a.frame != frame_) { a.mHas = false; a.snap = true; } continue; }   // (out of sight this frame: a fresh pose when back)
    const PeopleKind& K = people.kindOf(a.kind);
    if (a.dressed) { PeopleKind D; D.rig = K.rig; D.draw = a.dressed; drawRig(r, a.R, D, a.gear.get(), 1, a.dist < 40); }
    else drawRig(r, a.R, K, a.gear.get(), 1, a.dist < 40);
    rigsDrawn++;
  }
  frame_++;
  if (drawRescue) for (auto& [pid, w] : rescues_) if (w.show) { drawRescue(r, w.out); rescuesDrawn++; }
  if (drawRescue) for (const RescueDraw& o : helis_) drawRescue(r, o);
  towsDrawn = 0;
  if (drawTow) for (auto& [pid, T] : tows_) if (T.w.show) { drawTow(r, dvec3(T.w.x, T.w.y, T.w.z), T.w.yaw); towsDrawn++; }
}

std::string MpView::describe(int pid) const {
  auto it = avs_.find(pid);
  if (it == avs_.end()) return "(no rig)";
  if (!it->second.R.posed) return "(rig not posed)";
  const Av& a = it->second;
  static const char* MODE[] = {"idle", "walk", "ski", "fall", "sit"};
  const int m = int(a.st.mode);
  char b[320];
  std::snprintf(b, sizeof b, "%s speed %.1f crouch %.2f lean %.2f%s%s%s%s%s; skis '%s' (%s), outfit %s", m >= 0 && m < 5 ? MODE[m] : "?", a.st.speed, a.st.crouch, a.st.lean,
                a.st.tuck ? " tuck" : "", a.st.air ? " air" : "", a.skis == 1 ? " skis" : " no-skis", a.carry == 1 ? " carried" : "", a.st.hasFall ? " tumbling" : "",
                a.skiId.c_str(), a.gear && a.gear->ski ? a.gear->ski->name.c_str() : "-", a.dressed ? a.outfitKey.c_str() : "original");
  return b;
}

void MpView::addDraw(const Multiplayer& mp, VehicleDraw& vd, const VehicleModels& vm, const Model* sled, const glm::mat4& sledFit,
                     const dvec3& cam, const std::string& interior) const {
  if (!interior.empty()) return;   // (cars and sleds are outdoors)
  policeDrawn = 0;
  if (drawPolice) for (const auto& [pid, C] : police_) for (const Eased& w : C.cars) if (w.show) { drawPolice(vd, dvec3(w.x, w.y, w.z), w.yaw, glm::length(dvec3(w.x, w.y, w.z) - cam)); policeDrawn++; }
  auto car = [&](const Json& cfg, const dvec3& p, double yaw, double roll, bool wreck, uint64_t key) {
    const VehicleModel* m = vm.car(str(cfg, "id"));
    if (!m || !m->ok()) return;
    double d = std::hypot(p.x - cam.x, p.z - cam.z);
    if (d > 500) return;
    glm::dmat4 M = glm::translate(glm::dmat4(1), p + dvec3(0, 0.02, 0)) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)) *
                   glm::rotate(glm::dmat4(1), roll, dvec3(0, 0, 1));
    // (net/vehicles.js wreckLook / carDents) a wreck: dented at the nose and the front corner; else the dents the
    // owner's car keeps (cfg.dents, until it is repaired)
    if (d < 70) {
      std::vector<Dent> dents;
      if (wreck) { addDent(dents, 0, 1, 1, m->size, double(key % 97)); addDent(dents, 0.8, 0.5, 0.7, m->size, double(key % 89)); }
      else if (cfg.contains("dents")) dents = unpackDents(cfg["dents"]);
      if (!dents.empty()) m = vm.dented(m, key ^ (wreck ? 0x5752ull : 0), dents);
    }
    vd.addCar(*m, M, d < 70 ? 0 : 1, paintColor(str(cfg, "paint")), 0, 0, 0, rimColor(str(cfg, "rims")));   // (Phase 7: their paint)
  };
  for (const auto& [id, r] : mp.players) {
    // their car: driven (the presence row is its pose) or parked where they left it
    if (r.vehs.contains("car") && r.vehs["car"].is_object()) {
      const Json& v = r.vehs["car"];
      const Json cfg = v.value("cfg", Json::object());
      dvec3 p;
      double yaw;
      const uint64_t key = std::hash<std::string>()(std::to_string(id) + "|" + str(cfg, "plate"));
      const bool wreck = v.value("wreck", false) || (r.ok && (r.flags & net::F::wreck));
      if (r.ok && (r.flags & net::F::car) && r.interior.empty()) car(cfg, r.sm, r.smYaw, std::clamp(r.lean, -3.2, 3.2), wreck, key);
      else if (atOf(v, p, yaw)) car(cfg, p, yaw, 0, wreck, key);
    }
    // their other cars parked in the world
    if (r.parked.is_array())
      for (const Json& e : r.parked) {
        dvec3 p;
        double yaw;
        const Json cfg = e.value("cfg", Json::object());
        if (atOf(e, p, yaw)) car(cfg, p, yaw, 0, e.value("wreck", false), std::hash<std::string>()(std::to_string(id) + "|" + str(cfg, "plate")));
      }
    // their snowmobile
    if (sled) {
      dvec3 p;
      double yaw;
      bool on = r.ok && (r.flags & net::F::sled) && r.interior.empty();
      if (on) { p = r.sm; yaw = r.smYaw; }
      if (on || (r.vehs.contains("sled") && atOf(r.vehs["sled"], p, yaw))) {
        double d = glm::length(p - cam);
        if (d < 380) vd.add(sled, glm::translate(glm::dmat4(1), p) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)) * glm::dmat4(sledFit), d > 60 ? 1 : 0);
      }
    }
  }
}

void MpView::hud(Ui& ui, const Multiplayer& mp, const Camera& cam, int W, int H, float u, bool nameTags, const std::string& interior,
                 const std::string& allowKey, const std::string& denyKey) const {
  // ---- the name cards over the heads
  if (nameTags) {
    Camera c = cam;
    c.aspect = float(W) / float(std::max(1, H));
    mat4 VP = c.proj() * c.view();
    // remote.js makeTag: a slanted white card with a soft shadow and a coloured stripe on the left, the name in the HUD's
    // bold italic shrunk to fit, on the rig's root 2.15 m up (so it rides the winch, lies on the bed with them); a sprite
    // without size attenuation (0.05 of a unit at distance 1, a little smaller far away), hidden beyond 150 m; in the
    // pause menu a dark "In pause menu" badge over it
    const float unit = float(H) / (2 * std::tan(glm::radians(c.fovY) * 0.5f));
    auto card = [&](const dvec3& at, double k, const std::string& name, bool dark) {
      vec4 cl = VP * vec4(vec3(at - cam.pos), 1);
      if (cl.w <= 0.1f) return;
      const float sx = (cl.x / cl.w * 0.5f + 0.5f) * float(W), sy = (1 - (cl.y / cl.w * 0.5f + 0.5f)) * float(H);
      const float q = float(k) * unit / 192.f;   // (one pixel of the 1024 x 192 canvas, the sprite 512:96)
      if (sx < -512 * q || sx > float(W) + 512 * q || sy < -40 * q || sy > float(H) + 192 * q) return;
      const float icon = dark ? 60 : 0, pad = 56, maxText = 1024 - 60 - 2 * pad - icon;
      float px = 104;
      float tw = ui.textWidth(name, px, UiFont::CondItalic);
      while (px > 48 && tw > maxText) { px -= 4; tw = ui.textWidth(name, px, UiFont::CondItalic); }
      const float w = std::min(1024.f - 60, tw + 2 * pad + icon), x0c = (1024 - w) / 2, y0c = 30, h = 128, sk = 14;
      auto X = [&](float cx) { return sx + (cx - 512) * q; };
      auto Y = [&](float cy) { return sy + (cy - 192) * q; };
      const vec4 stripe = dark ? vec4(0.580f, 0.639f, 0.722f, 1) : vec4(0.122f, 0.373f, 0.820f, 1);
      ui.boxShadow(X(x0c + sk / 2), Y(y0c), (w - sk) * q, h * q, 0, 0, 6 * q, 18 * q, vec4(0.031f, 0.078f, 0.188f, 0.35f));
      ui.polyAA({vec2(X(x0c + sk), Y(y0c)), vec2(X(x0c + w), Y(y0c)), vec2(X(x0c + w - sk), Y(y0c + h)), vec2(X(x0c), Y(y0c + h))}, dark ? vec4(0.086f, 0.118f, 0.180f, 0.9f) : vec4(1, 1, 1, 0.95f));
      ui.polyAA({vec2(X(x0c + sk), Y(y0c)), vec2(X(x0c + 20), Y(y0c)), vec2(X(x0c + 20), Y(y0c + h)), vec2(X(x0c), Y(y0c + h))}, stripe);
      const float cx = x0c + 20 + (w - 20) / 2, cy = y0c + h / 2 + 4, fs = px * q;
      const vec4 ink = dark ? vec4(0.945f, 0.961f, 0.976f, 1) : stripe;
      const float ty = Y(cy) - ui.lineHeight(fs, UiFont::CondItalic) / 2;
      if (dark) {
        const float ix = cx - (tw + icon) / 2, bh = 50;
        ui.rect(X(ix + 6), Y(cy - bh / 2 - 4), 13 * q, bh * q, ink);
        ui.rect(X(ix + 28), Y(cy - bh / 2 - 4), 13 * q, bh * q, ink);
        ui.text(X(ix + icon + tw / 2), ty, fs, UiFont::CondItalic, ink, name, UiAlign::Center);
      } else ui.text(X(cx), ty, fs, UiFont::CondItalic, ink, name, UiAlign::Center);
    };
    for (const Tag& t : tags_) {
      auto it = mp.players.find(t.pid);
      if (it == mp.players.end() || t.d >= TAG_FAR) continue;
      const double k = 0.05 * std::max(0.6, std::min(1.0, 1.15 - t.d / 220));
      const int ws = int((it->second.flags & net::F::wanted) >> net::F::W_SHIFT);   // (a wanted passenger, in the car or out)
      card(t.at + dvec3(0, 2.15, 0), k, ws > 0 ? it->second.name + "  " + std::string(size_t(ws), '*') : it->second.name, false);
      if (t.paused) card(t.at + dvec3(0, 2.55, 0), k * 0.85, "In pause menu", true);
    }
    for (const auto& [id, r] : mp.players) {
      if (!r.ok || r.interior != interior) continue;
      double d = glm::length(r.sm - cam.pos);
      if (d > TAG_FAR) continue;
      bool inCar = (r.flags & net::F::car) != 0;
      if (!inCar) continue;   // (driving: the card over their car, with the wanted stars; everyone else above)
      dvec3 head = r.sm + dvec3(0, inCar ? 2.1 : (r.st == int(net::St::Fall) ? 0.7 : 2.05), 0);
      vec4 cl = VP * vec4(vec3(head - cam.pos), 1);
      if (cl.w <= 0.1f) continue;
      float sx = (cl.x / cl.w * 0.5f + 0.5f) * float(W), sy = (1 - (cl.y / cl.w * 0.5f + 0.5f)) * float(H);
      if (sx < -200 || sx > float(W) + 200 || sy < -50 || sy > float(H) + 50) continue;
      std::string label = r.name;
      bool paused = (r.flags & net::F::paused) != 0;
      int stars = inCar ? int((r.flags & net::F::wanted) >> net::F::W_SHIFT) : 0;
      if (paused) label = "II  " + label;
      if (stars > 0) label += "  " + std::string(size_t(stars), '*');
      float fs = std::max(12.f, 18 * u * float(std::clamp(40.0 / std::max(d, 1.0), 0.75, 1.15)));
      float tw = ui.textWidth(label, fs, UiFont::CondItalic), pw = tw + 30 * u, ph = fs * 1.5f;
      float x0 = sx - pw / 2, y0 = sy - ph;
      float alpha = float(std::clamp((TAG_FAR - d) / 30.0, 0.0, 1.0));
      ui.shadow(x0, y0, pw, ph, 3 * u, 6 * u, 0.2f * alpha);
      ui.rect(x0, y0, pw, ph, vec4(paused ? vec3(0.086f, 0.118f, 0.18f) : vec3(1), 0.93f * alpha));
      ui.rect(x0, y0, 5 * u, ph, vec4(vec3(stars > 0 ? ko : paused ? vec4(0.58f, 0.64f, 0.72f, 1) : blue), alpha));
      ui.text(x0 + 15 * u, y0 + (ph - ui.lineHeight(fs, UiFont::CondItalic)) / 2, fs, UiFont::CondItalic, vec4(vec3(paused ? white : stars > 0 ? ko : blue), alpha), label);
    }
  }
  // ---- the status pill (top right, under the money)
  {
    std::string s = mp.statusLine();
    bool bad = mp.net.status() == "reconnecting";
    float fs = std::max(12.f, 15 * u), tw = ui.textWidth(s, fs, UiFont::CondItalic), pw = tw + 24 * u, ph = fs * 1.6f;
    float x0 = float(W) - pw - 18 * u, y0 = 128 * u;
    if (inRace) { x0 = 28 * u; y0 = float(H) - 24 * u - ph; }   // (ui.js: in a race, bottom left: the race HUD owns the top)
    ui.rect(x0, y0, pw, ph, a(white, 0.92f));
    ui.text(x0 + 12 * u, y0 + (ph - ui.lineHeight(fs, UiFont::CondItalic)) / 2, fs, UiFont::CondItalic, bad ? ko : blue, s);
    if (!raceLine.empty() && !inRace) {
      const float rw = ui.textWidth(raceLine, fs, UiFont::CondItalic) + 24 * u;
      y0 += ph + 6 * u;
      ui.rect(float(W) - rw - 18 * u, y0, rw, ph, a(white, 0.92f));
      ui.text(float(W) - rw - 6 * u, y0 + (ph - ui.lineHeight(fs, UiFont::CondItalic)) / 2, fs, UiFont::CondItalic, navy, raceLine);
    }
    if (inRace) {}
    else if (!mp.rideInfo.empty()) {   // (ui.js setSkip: your seat, who is aboard, the speed-up)
      const float rw = ui.textWidth(mp.rideInfo, fs, UiFont::CondItalic) + 24 * u;
      ui.rect(float(W) - rw - 18 * u, y0 + ph + 6 * u, rw, ph, a(white, 0.92f));
      ui.text(float(W) - rw - 6 * u, y0 + ph + 6 * u + (ph - ui.lineHeight(fs, UiFont::CondItalic)) / 2, fs, UiFont::CondItalic, blue, mp.rideInfo);
    }
    if (!inRace && !mp.guests.empty() && mp.rideInfo.empty()) {
      std::string g = "GUESTS: ";
      for (size_t i = 0; i < mp.guests.size(); i++) g += (i ? ", " : "") + mp.guests[i];
      float gw = ui.textWidth(g, fs * 0.85f, UiFont::Body) + 24 * u;
      ui.rect(float(W) - gw - 18 * u, y0 + ph + 6 * u, gw, ph, a(white, 0.85f));
      ui.text(float(W) - gw - 6 * u, y0 + ph + 6 * u + (ph - ui.lineHeight(fs * 0.85f, UiFont::Body)) / 2, fs * 0.85f, UiFont::Body, navy, g);
    }
  }
  // ---- the owner's prompt
  if (!mp.asks.empty()) {
    const auto& q = mp.asks.front();
    float pw = 440 * u, ph = 104 * u, x0 = (float(W) - pw) / 2, y0 = 90 * u;
    ui.shadow(x0, y0, pw, ph, 6 * u, 14 * u, 0.25f);
    ui.rect(x0, y0, pw, ph, white);
    ui.textFit(x0 + pw / 2, y0 + 14 * u, pw - 30 * u, 24 * u, UiFont::CondItalic, blue, q.text, UiAlign::Center);
    std::string keys = allowKey + " allow  \xC2\xB7  " + denyKey + " deny";
    ui.text(x0 + pw / 2, y0 + 52 * u, 17 * u, UiFont::Body, navy, keys, UiAlign::Center);
    double left = std::clamp((q.until - mp.clockSeconds()) / 30.0, 0.0, 1.0);
    ui.rect(x0 + 20 * u, y0 + ph - 14 * u, (pw - 40 * u) * float(left), 3 * u, blue);
  }
  // ---- the admin's banner
  if (!mp.banner.empty() && mp.clockSeconds() < mp.bannerUntil + 0.4) {
    // (adminnew.js adminBanner + adminnew.css #admin-banner: the paper (brushClip 5303, 4, 3) 90u from the top, "SERVER
    // MESSAGE · from" in red over the text in blue italic 30u, for 8 s; it fades and lifts 12u away)
    const float d = ui.dpr(), xs = std::max(11 * d, 11 * u), fs = 30 * u;
    const std::string head = "SERVER MESSAGE" + (mp.bannerFrom.empty() ? std::string() : " \xC2\xB7 " + mp.bannerFrom);
    const double left = mp.bannerUntil - mp.clockSeconds(), age = 8 - left;
    const float out = float(std::clamp(-left / 0.4, 0.0, 1.0)), in = float(std::clamp(age / 0.3, 0.0, 1.0));
    const float maxW = float(W) * 0.8f - 80 * u;
    std::vector<std::string> lines;   // (overflow-wrap: the text in lines that fit 80 vw)
    {
      std::string cur;
      size_t p = 0;
      const std::string& s = mp.banner;
      while (p <= s.size()) {
        size_t q = s.find(' ', p);
        if (q == std::string::npos) q = s.size();
        const std::string w = s.substr(p, q - p), t = cur.empty() ? w : cur + " " + w;
        if (!cur.empty() && ui.textWidth(t, fs, UiFont::CondItalic, 0.02f) > maxW) { lines.push_back(cur); cur = w; } else cur = t;
        p = q + 1;
      }
      if (!cur.empty()) lines.push_back(cur);
    }
    float tw = ui.textWidth(head, xs, UiFont::BodyHeavy, 0.2f);
    for (const auto& l : lines) tw = std::max(tw, std::min(maxW, ui.textWidth(l, fs, UiFont::CondItalic, 0.02f)));
    const float lh = fs * 1.15f, pw = tw + 80 * u, ph = 32 * u + xs + 8 * u + lh * float(lines.size());
    const float x0 = (float(W) - pw) / 2, y0 = 90 * u - 12 * u * out;
    ui.pushAlpha(in * (1 - out));
    Ui::Shadow sh{0, 8 * u, 18 * u, ui_color::hex(0x00143c, 0.3f)};
    ui.brushClip(x0, y0, pw, ph, white, 5303, 4, 3, u, &sh);
    ui.textLH(x0 + pw / 2, y0 + 16 * u, xs, xs, UiFont::BodyHeavy, ui_color::red, head, UiAlign::Center, 0.2f);
    float ly = y0 + 16 * u + xs + 8 * u;
    for (const auto& l : lines) { ui.textFit(x0 + pw / 2, ly + (lh - ui.lineHeight(fs, UiFont::CondItalic)) / 2, pw - 40 * u, fs, UiFont::CondItalic, blue, l, UiAlign::Center, 0.02f); ly += lh; }
    ui.popAlpha();
  }
  // ---- chat and server notes (bottom left, above the hints), the line being typed
  {
    float fs = std::max(12.f, 15 * u), lh = fs * 1.45f, x0 = 24 * u;
    float y = float(H) - 200 * u;
    if (chatOpen) {
      std::string t = "Say: " + chatText + "|";
      float pw = std::max(320 * u, ui.textWidth(t, fs, UiFont::Body) + 24 * u);
      ui.rect(x0, y, pw, lh, a(navy, 0.85f));
      ui.text(x0 + 10 * u, y + (lh - ui.lineHeight(fs, UiFont::Body)) / 2, fs, UiFont::Body, white, t);
    }
    y -= 6 * u;
    double now = mp.clockSeconds();
    int n = 0;
    for (auto it = mp.chat.rbegin(); it != mp.chat.rend() && n < 6; ++it, ++n) {
      std::string t = it->admin ? "[server] " + it->text : it->from + ": " + it->text;
      float alpha = float(std::clamp((20 - (now - it->at)) / 3, 0.0, 1.0));
      y -= lh;
      float pw = ui.textWidth(t, fs, UiFont::Body) + 20 * u;
      ui.rect(x0, y, pw, lh, a(navy, 0.55f * alpha));
      ui.text(x0 + 10 * u, y + (lh - ui.lineHeight(fs, UiFont::Body)) / 2, fs, UiFont::Body, a(it->admin ? vec4(1, 0.85f, 0.4f, 1) : white, alpha), t);
    }
  }
}

} // namespace sl
