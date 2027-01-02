// The other players drawn, and the multiplayer overlays (see mp_view.h).
#include "world/lifts.h"
#include "game/mp_view.h"
#include "engine/asset_manager.h"
#include "engine/renderer.h"
#include "core/log.h"
#include "game/economy.h"
#include "player/outfits.h"
#include "engine/ui.h"
#include "game/mp_session.h"
#include "game/people.h"
#include "game/trains.h"
#include "game/ui_widgets.h"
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
  // (your friends as they see themselves. By the passers-by's names of old they stood there in somebody else's body, and in
  // clothes of their own with all three of its copies drawn into each other: the white patches of Dec 30 2026)
  const int man = people.own("skier_red"), woman = people.own("skier_blue"), fallback = woman;
  for (const auto& [id, r] : mp.players) {
    if (!visible(r, interior, cam)) { trace += std::to_string(id) + (r.ok ? r.interior != interior ? ":other-room " : ":far " : ":no-rows "); continue; }
    std::string ch = r.look.is_object() ? str(r.look, "c") : "";
    int kind = ch == "skier_red" ? man : ch == "skier_blue" ? woman : ch.empty() ? -1 : people.kind(ch);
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
    // (still on their way to that seat, or out of the train again: walking, where their own rows put them)
    const bool toSeat = inVeh && (vk == "train" || vk == "express") && net::St(r.st) == net::St::Walk;
    if (!held && inVeh && !toSeat && vk != "car" && transitSeat && interior.empty() && transitSeat(vk, owner, seat, rseat, ryaw)) held = true;
    const bool paused = (r.flags & net::F::paused) != 0;
    if (p.car.how == CarSeatRef::Seated || !carOwner.empty() || (sledding && !world) || !ground || !people.kindOf(kind).rig) {
      // (in a car: no name over their head, the car's own tag says whose it is)
      if (carOwner.empty() && p.car.how != CarSeatRef::Seated) tags_.push_back({id, p.pos, glm::length(p.pos - cam), paused});
      people.add(p);
      trace += std::to_string(id) + ":figure ";
      continue;
    }
    trace += std::to_string(id) + ":rig ";
    poseRig(r, people, kind, cam, dt, held ? &rseat : nullptr, ryaw);
    if (auto av = avs_.find(id); av != avs_.end()) {
      Tag t{id, dvec3(av->second.R.rig.rootPos), av->second.dist, paused};
      if (held && inVeh && !toSeat && rs == 0 && (vk == "train" || vk == "express" || vk == "bus" || vk == "gondola" || vk == "chair")) { t.k = vk; t.v = owner; t.n = seat; }
      tags_.push_back(t);
    }
  }
  updateTows(mp, cam, interior.empty(), dt);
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

// net/vehicles.js updateTow: a fresh pose (a new 'veh' row) is the target; the last one runs on at its
// speed for a third of a second at most, eased into (a jump over 25 m: snapped); beyond VEH_FAR or indoors not shown
void MpView::updateTows(const Multiplayer& mp, const dvec3& cam, bool outdoors, double dt) {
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
  }
  for (auto it = tows_.begin(); it != tows_.end();) { if (!mp.players.count(it->first)) it = tows_.erase(it); else ++it; }
}

MpView::~MpView() { for (auto& [pid, a] : avs_) freeAv(a); }

void MpView::freeAv(Av& a) {
  if (dev) for (auto& t : a.tex) dev->destroy(t);
  a.tex.clear();
  a.dressed.reset();
  a.dressing.reset();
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
  if (a.dressing && dev && a.dressing->ready()) { a.dressed = finishDress(*dev, *a.dressing, a.tex); a.dressing.reset(); }   // (dyed beside the game)
  if (key == a.outfitKey) return;
  a.outfitKey = key;
  freeAv(a);
  const PeopleKind& K = people.kindOf(kind);
  if (!dev || !K.rig) return;
  const OutfitLook look = outfitLookOf(ids[0], ids[1], ids[2], ids[3]);
  if (!look.any()) return;
  a.dressing = startDress(*dev, K.rig, look);
  SL_INFO("mp: %s wears %s %s %s %s -> %s", r.name.c_str(), ids[0].c_str(), ids[1].c_str(), ids[2].c_str(), ids[3].c_str(), "dyed");
}

// remote.js poseOne: the avatar is the game's own skier rig, posed from their presence (ski / walk / sit / a wipeout)
std::string MpView::seatsLog() const {
  std::string o;
  char q[200];
  for (const Tag& t : tags_) {
    dvec3 p(0); double y = 0;
    const bool ok = t.n >= 0 && transitSeat && transitSeat(t.k, t.v, t.n, p, y);
    const auto av = avs_.find(t.pid);
    const dvec3 b = av == avs_.end() ? t.at : dvec3(av->second.R.rig.rootPos), h = av == avs_.end() ? t.at : dvec3(av->second.R.rig.bonePos(RigModel::head));
    std::snprintf(q, sizeof q, " %d '%s|%s|%d' body (%.2f, %.2f, %.2f) head (%.2f, %.2f, %.2f) seat %d (%.2f, %.2f, %.2f) yaw %.2f", t.pid, t.k.c_str(), t.v.c_str(), t.n, b.x, b.y, b.z, h.x, h.y, h.z, int(ok), p.x, p.y, p.z, y);
    o += q;
  }
  return o;
}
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
  double step = a.mHas ? std::hypot(pos.x - a.mx, pos.z - a.mz) : 0;
  if (step > 30 && step > 120 * dt) { a.snap = true; a.mspd = 0; step = 0; }   // (put somewhere else: onto the start grid, back at a gate)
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
    if (S == net::St::Drive && !seatAt && (r.flags & net::F::sled) && world) {   // (astride it, the hands on the bars, as you on yours)
      const SledPose lie = SledPose::on(*world, pos, r.smYaw);
      st.seat = three::V3(lie.frame(pos, r.smYaw) * glm::dvec4(SledPose::seat(), 1));
      st.hasSled = true;
      st.sled.grip = three::V3(0.4, 0.67, 0.49); st.sled.foot = three::V3(0.33, -0.21, 0.27); st.sled.pivot = 0.46; st.sled.turn = 0.2; st.sled.up = three::V3(lie.up);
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
  // (Dec 29 2026, the user: "so other ppl can sit with you in the ski lift") beside you on a chair with the skis on their
  // feet, in a cabin with them in the tubes on its door, and down onto the seat as anyone sits down
  std::string rideK, rideV;
  int rideN = 0;
  const bool aboard = seatAt && parseVeh(r.veh, rideK, rideV, rideN), lift = aboard && (rideK == "chair" || rideK == "gondola");
  if (aboard && (rideK == "train" || rideK == "express")) st.ease = true;
  if (aboard && (rideK == "train" || rideK == "express" || rideK == "bus")) {   // (a proper seat: the back against its backrest, the feet on the floor)
    st.hasBench = true; st.bench.back = -0.20; st.bench.front = 0.25; st.bench.floorY = pos.y - (rideK == "bus" ? 0.46 : TRAIN_SEAT); st.bench.recline = 0;
    if (rideK == "bus") st.bench.wall = busWall ? busWall(rideN) : 0;
    else if (trainWall) st.bench.wall = trainWall(rideN);
  }
  const bool onChair = lift && rideK == "chair" && (r.flags & net::F::hasSkis);
  a.lamp = !inside && !patient && d < 240 && (!seated || (lift && rideK == "chair"));   // (out in the dark: the lamp on their helmet)
  bool racked = false;
  if (lift) { st.ease = true; st.dangle = onChair; }
  if (lift && rideK == "gondola") st.cabinBench(pos.y - (LiftLine::CABIN_FLOOR - LiftLine::CABIN_SEAT));
  if (lift && rideK == "gondola" && (r.flags & net::F::hasSkis) && cabinRack) {
    dvec3 at, up, out;
    if (cabinRack(rideV, rideN, at, up, out)) { racked = true; st.rack = 1; st.rackAt = three::V3(at); st.rackUp = three::V3(up); st.rackOut = three::V3(out); }
  }
  st.speed = seated ? 0 : speed;
  if (st.mode == RigMode::Walk || st.mode == RigMode::Idle) {   // (they may look one way and go another, in first person)
    st.faces = true;
    const double s = std::sin(st.heading), c = std::cos(st.heading);
    if (speed > 0.3) st.drift = std::atan2(r.vel.z * s - r.vel.x * c, r.vel.x * s + r.vel.z * c);
  }
  st.crouch = seated || fall ? 0 : r.crouch; st.lean = seated || fall ? 0 : r.lean;
  st.hasEdge = true; st.edge = st.lean * 0.6;
  st.air = !seated && !fall && (r.flags & net::F::air); st.tuck = !seated && !fall && (r.flags & net::F::tuck);
  st.carry = !seatAt && !fall && (r.flags & net::F::carry);
  if (!seated && !fall && S != net::St::Ski) {
    // (native) a jump on foot as your own (foot_jump.cpp): their feet's height over the ground they walk on (remote.js
    // airY 0: the body stays on the snow and walks). Inside a room the floor is their own height: no jump shown
    st.footJump = true;
    // (nor in a train: its floor is what they stand on, a metre over the platform; taken for a jump they rose through the roof)
    if (!inside && r.veh.empty() && ground) { const double ay = pos.y - ground(pos.x, pos.z, pos.y - 0.55); st.airY = ay > 0.06 && ay < 2.5 ? ay : 0; }
    // (a jump rises and falls; who stays at one height stands on something, a wooden deck or steps the ground here does not
    // have: that is their floor. They hung over the platform in the jump's pose, the legs drawn up)
    if (std::fabs(pos.y - a.restY) > 0.015) { a.restY = pos.y; a.restT = 0; } else a.restT += dt;
    a.stands = st.airY > 0 && a.restT > 0.18;
    if (a.stands) st.airY = 0;
    a.airY = st.airY;
  }
  if (patient) {
    // (hospitalroom.js _pst: flat on the back, the pose set here, not decoded from the row's lossy pitch / flags)
    st = RigState();
    st.fp = 0; st.mode = RigMode::Fall; st.hasFall = true; st.fall.pitch = -PI / 2; st.fall.roll = 0; st.fall.ball = 0; st.fall.getUp = 0;
    st.fallSide = 1; st.fallAir = false; st.hasFallHeading = true; st.fallHeading = 0; st.fallT = 1; st.heading = 0; st.hasEdge = true; st.edge = 0;
  }
  // (Dec 26 2026) their fall as a ragdoll here too: thrown out of the pose they skied in with the speed they had, led along
  // the way their own game sends (the middle of the body), until they get up
  const bool wasSki = a.st.mode == RigMode::Ski;
  if (fall && !patient && !inside && world && st.fall.getUp < 0.02) {
    if (!a.doll && wasSki && a.R.posed && d < 90) {
      DollPose p;
      rig.readDoll(p);
      if (glm::length(p.pelvis - three::V3(pos)) < 3) {
        a.doll = std::make_shared<Doll>();
        a.doll->b.world = world; a.doll->b.scenery = scenery; a.doll->b.solids = solids;
        a.doll->b.bind(a.doll->d);
        a.doll->d.bindings = false;   // (whose ski came off is not sent)
        const three::V3 v(r.vel), up(0, 1, 0);
        const double sp = glm::length(v), side = st.fallSide;
        const three::V3 f = sp > 0.3 ? v / sp : three::V3(std::sin(r.smYaw), 0, std::cos(r.smYaw)), right = glm::cross(f, up);
        a.doll->d.start(p, v, glm::cross(up, right * side) * clamp(1.2 + sp * 0.2, 1.2, 4.5) + glm::cross(up, f) * clamp(sp * 0.15, 0, 3), 0.7, unsigned(std::fabs(pos.x * 31 + pos.z * 17)) + 1);
      }
    }
    if (a.doll) {
      Doll& D = *a.doll;
      D.acc = std::min(D.acc + dt, 0.1); D.t += dt;
      while (D.acc >= 1 / 120.0) {
        D.acc -= 1 / 120.0;
        D.b.look(D.d.centre());
        const three::V3 q = D.d.pose(1).pelvis, vq = D.d.velocity();
        three::V3 pull((pos.x - q.x) * 14 + (r.vel.x - vq.x) * 5, 0, (pos.z - q.z) * 14 + (r.vel.z - vq.z) * 5);
        if (const double l = glm::length(pull); l > 40) pull *= 40 / l;
        D.d.carry(pull / 120.0);
        D.d.step(1 / 120.0);
      }
      const DollPose p = D.d.pose(clamp(D.acc * 120, 0, 1));
      if (std::hypot(p.pelvis.x - pos.x, p.pelvis.z - pos.z) > 6 || std::fabs(p.pelvis.y - pos.y) > 6) a.doll.reset();
      else { st.doll = true; st.dollPose = p; }
    }
  } else a.doll.reset();
  a.st = st;
  st.hasNormal = true; st.normal = three::V3(0, 1, 0);
  rig.polesHidden = patient;   // (in bed: no skis, no poles, no snow)
  const bool skisVisible = (!st.hasBench || st.bench.hangs) && !patient && (S == net::St::Ski || st.carry || onChair || racked || (fall && (r.flags & net::F::skisOn)));
  if (a.skis != int(skisVisible)) { a.skis = int(skisVisible); rig.setSkisVisible(skisVisible); }
  // walking with skis: on the back (the rig's carry pose), never on the feet
  const bool carry = (st.carry || racked) && S != net::St::Ski;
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
    // inside (a chalet's stairs, the Autohaus mezzanine, the ski shop): the floor is the row's own height
    // (their feet), not the world's terrain under the interior's coordinates (remote.js onFloor)
    if (inside) { const double fy = seated ? pos.y - 0.45 : pos.y; rig.setGround([fy](double, double, double) { return fy; }); }
    else if (!seated && (!r.veh.empty() || (a.stands && !fall && S != net::St::Ski))) { const double fy = pos.y; rig.setGround([fy](double, double, double) { return fy; }); }   // (in the train's aisle: its floor)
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
  headLamps.clear();
  for (auto& [pid, a] : avs_) {
    if (a.frame != frame_ || !a.R.posed) { if (a.frame != frame_) { a.mHas = false; a.snap = true; } continue; }   // (out of sight this frame: a fresh pose when back)
    const PeopleKind& K = people.kindOf(a.kind);
    if (a.dressed) { PeopleKind D; D.rig = K.rig; D.draw = a.dressed; drawRig(r, a.R, D, a.gear.get(), 1, a.dist < 40); }
    else drawRig(r, a.R, K, a.gear.get(), 1, a.dist < 40);
    rigsDrawn++;
    if (a.lamp) {
      three::V3 at, f, up;
      if (a.R.rig.headLamp(at, f, up)) { HeadLamp::Shine s; s.at = dvec3(at); s.dir = vec3(f); s.up = vec3(up); s.v = a.st.speed; headLamps.push_back(s); }
    }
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
  char b[400];
  std::snprintf(b, sizeof b, "%s%s over the ground %.2f%s, hips %.2f head %.2f blend %.2f speed %.1f crouch %.2f lean %.2f%s%s%s%s%s; skis '%s' (%s), outfit %s", m >= 0 && m < 5 ? MODE[m] : "?", a.st.hasBench ? " (bench)" : "", a.airY, a.stands ? " (stands on something)" : "",
                a.R.rig.bonePos(RigModel::hips).y - a.R.rig.rootPos.y, a.R.rig.bonePos(RigModel::head).y - a.R.rig.rootPos.y, a.R.rig.blendT(), a.st.speed, a.st.crouch, a.st.lean,
                a.st.tuck ? " tuck" : "", a.st.air ? " air" : "", a.skis == 1 ? " skis" : " no-skis", a.carry == 1 ? " carried" : "", a.st.hasFall ? " tumbling" : "",
                a.skiId.c_str(), a.gear && a.gear->ski ? a.gear->ski->name.c_str() : "-", a.dressed ? a.outfitKey.c_str() : "original");
  return b;
}

std::vector<SledSeen> MpView::sleds(const Multiplayer& mp) const {
  std::vector<SledSeen> out;
  for (const auto& [id, r] : mp.players) {
    SledSeen o;
    o.pid = r.pid ? r.pid : int(id);
    o.on = r.ok && (r.flags & net::F::sled) && r.interior.empty();
    if (o.on) { o.p = r.sm; o.yaw = r.smYaw; }
    else if ((o.parked = r.vehs.contains("sled") && atOf(r.vehs["sled"], o.p, o.yaw))) { o.which = int(std::lround(o.yaw / (2 * PI))) - 1; o.yaw = std::remainder(o.yaw, 2 * PI); }
    out.push_back(o);
  }
  return out;
}

void MpView::addDraw(const Multiplayer& mp, VehicleDraw& vd, const VehicleModels& vm, const Model* sled, const glm::mat4& sledFit,
                     const dvec3& cam, const std::string& interior, bool dark) const {
  lit_.clear(); litDents_.clear();
  if (!interior.empty()) return;   // (cars and sleds are outdoors)
  auto car = [&](const Json& cfg, const dvec3& p, double yaw, double roll, bool wreck, uint64_t key, Roll* at = nullptr, bool lamps = false, double v = 0) {
    const VehicleModel* m = vm.car(str(cfg, "id"));
    if (!m || !m->ok()) return;
    double d = std::hypot(p.x - cam.x, p.z - cam.z);
    if (d > 500) return;
    glm::dmat4 M = glm::translate(glm::dmat4(1), p + dvec3(0, 0.02, 0)) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)) *
                   glm::rotate(glm::dmat4(1), roll, dvec3(0, 0, 1));
    const VehicleModel* const whole = m;
    std::vector<Dent> dents;
    // (net/vehicles.js wreckLook / carDents) a wreck: dented at the nose and the front corner; else the dents the
    // owner's car keeps (cfg.dents, until it is repaired)
    if (d < 70) {
      if (wreck) { addDent(dents, 0, 1, 1, m->size, double(key % 97)); addDent(dents, 0.8, 0.5, 0.7, m->size, double(key % 89)); }
      else if (cfg.contains("dents")) dents = unpackDents(cfg["dents"]);
      if (!dents.empty()) m = vm.dented(m, key ^ (wreck ? 0x5752ull : 0), dents);
    }
    if (at) {   // (Jan 2 2027: driven: its wheels roll and steer the way it really goes, and its wipers run when it snows)
      const dvec3 go = p - at->p;
      const double ds = go.x * std::sin(yaw) + go.z * std::cos(yaw);
      if (glm::dot(go, go) > 8 * 8) at->steer = 0;   // (just got in, or a jump)
      else if (std::fabs(ds) > 0.004) {
        const double want = std::clamp(std::atan(2.7 * std::remainder(yaw - at->yaw, 2 * PI) / ds), -0.6, 0.6);
        at->run += ds;
        at->steer += (want - at->steer) * (1 - std::exp(-std::fabs(ds) / 0.9));
      }
      if (std::fabs(ds) > 0.004 || glm::dot(go, go) > 0.01) { at->p = p; at->yaw = yaw; }
      if (const double dt = flyT_ - at->t; dt > 0) {   // (it slows down harder than rolling out does: on the brakes)
        if (dt < 0.5) at->slow += ((std::fabs(at->v) - std::fabs(v)) / dt - at->slow) * (1 - std::exp(-dt * 8)); else at->slow = 0;
        at->v = v; at->t = flyT_;
      }
    }
    if (d < 160) {
      CarPose c;
      c.vm = whole; c.M = M; c.plate = str(cfg, "plate");
      c.hazard = wreck;
      c.lights = dark ? at || wreck : at && lamps;
      c.live = at && !wreck;
      c.brake = c.live && at->slow > 2.2;
      c.reverse = c.live && v < -0.3;
      if (!dents.empty()) { litDents_.push_back(dents); c.dents = &litDents_.back(); }
      lit_.push_back(std::move(c));
    }
    vd.driven = at && !wreck;
    vd.addCar(*m, M, d < 70 ? 0 : 1, paintColor(str(cfg, "paint")), at ? at->run / 0.34 : 0, at ? at->steer : 0, 0, rimColor(str(cfg, "rims")));   // (Phase 7: their paint)
    vd.driven = false;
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
      if (r.ok && (r.flags & net::F::car) && r.interior.empty()) car(cfg, r.sm, r.smYaw, std::clamp(r.lean, -3.2, 3.2), wreck, key, &rolls_[int(id)], (r.flags & net::F::lights) != 0,
                                                                          r.vel.x * std::sin(r.smYaw) + r.vel.z * std::cos(r.smYaw));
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
      if (on || (r.vehs.contains("sled") && atOf(r.vehs["sled"], p, yaw) && !(sledKnown && sledKnown(r.pid ? r.pid : int(id), p)))) {
        double d = glm::length(p - cam);
        if (d < 380) vd.add(sled, (world && d < 90 ? SledPose::on(*world, p, yaw) : SledPose()).frame(p, yaw) * glm::dmat4(sledFit), d > 60 ? 1 : 0);
      }
    }
  }
}

void MpView::hud(Ui& ui, const Multiplayer& mp, const Camera& cam, int W, int H, float u, bool nameTags, const std::string& interior,
                 const std::string& allowKey, const std::string& denyKey) const {
  using namespace uiw;
  // (the HUD's own unit with SETTINGS - HUD size, which u holds)
  const float s = hudU(ui) * u / std::clamp(std::min(float(H) / 800.f, float(W) / 1280.f), 0.55f, 2.2f);
  // ---- the names over the heads: small dark straps, a little smaller far away, gone beyond 150 m; in the pause menu two
  // bars before the name, which is grey
  if (nameTags) {
    Camera c = cam;
    c.aspect = float(W) / float(std::max(1, H));
    const mat4 VP = c.proj() * c.view();
    auto tag = [&](const dvec3& at, double dist, const std::string& name, bool paused) {
      const vec4 cl = VP * vec4(vec3(at - cam.pos), 1);
      if (cl.w <= 0.1f) return;
      const float sx = (cl.x / cl.w * 0.5f + 0.5f) * float(W), sy = (1 - (cl.y / cl.w * 0.5f + 0.5f)) * float(H);
      if (sx < -200 * s || sx > float(W) + 200 * s || sy < -40 * s || sy > float(H) + 40 * s) return;
      const float k = float(std::clamp(1.12 - dist / 260, 0.72, 1.08)), fs = 18 * s * k, h = 23 * s * k;
      const std::string t = ellipsis(ui, name, fs, UiFont::CondBold, 210 * s * k);
      const float tw = ui.textWidth(t, fs, UiFont::CondBold), pw = paused ? 13 * s * k : 0;
      const float w = 11 * s * k + pw + tw + 11 * s * k, x = sx - w / 2, y = sy - h;
      const float al = float(std::clamp((TAG_FAR - dist) / 30.0, 0.0, 1.0));
      slab(ui, x - LEAN * h / 2, y, w, h, a(live::ink, al));
      float tx = x + 11 * s * k;
      if (paused) { const float bh = 9 * s * k; for (int i = 0; i < 2; i++) ui.rect(tx + float(i) * 4.5f * s * k, y + (h - bh) / 2, 2.4f * s * k, bh, a(live::onInk, al)); tx += pw; }
      ui.textLH(tx, y, h, fs, UiFont::CondBold, a(paused ? live::onInk : white, al), t);
    };
    // (the cards are drawn before this frame's people: on a lift or a train the name goes with the seat as it is now)
    for (Tag t : tags_) {
      if (dvec3 p; t.n >= 0 && transitSeat) { double y; if (transitSeat(t.k, t.v, t.n, p, y)) t.at = p; }
      auto it = mp.players.find(t.pid);
      if (it == mp.players.end() || t.d >= TAG_FAR) continue;
      tag(t.at + dvec3(0, 2.2, 0), t.d, it->second.name, t.paused);
    }
    for (const auto& kv : mp.players) {   // (driving: over their car; everyone else above)
      const auto& r = kv.second;
      if (!r.ok || r.interior != interior || !(r.flags & net::F::car)) continue;
      const double dist = glm::length(r.sm - cam.pos);
      if (dist < TAG_FAR) tag(r.sm + dvec3(0, 2.1, 0), dist, r.name, (r.flags & net::F::paused) != 0);
    }
  }
  // ---- the connection and what goes on with the others: quiet lines over the speed, bottom right (in a race: the status
  // alone, bottom left)
  {
    const std::string st = mp.statusLine();
    const bool bad = mp.net.status() == "reconnecting";
    const float fs = 17 * s, lh = 21 * s;
    if (inRace) inkLH(ui, 28 * s, float(H) - 44 * s, lh, fs, UiFont::CondBold, bad ? hex(0xff6a5c) : live::white, st);
    else {
      float y = float(H) - 170 * s;   // (clear of the name of what you ride or ski on, over the speed)
      const float right = float(W) - 30 * s, maxW = float(W) * 0.4f;
      auto up = [&](const std::string& t, const vec4& c, UiFont f) { inkLH(ui, right, y, lh, fs, f, c, ellipsis(ui, t, fs, f, maxW), UiAlign::Right); y -= lh; };
      up(st, bad ? hex(0xff6a5c) : live::white, UiFont::CondBold);
      if (const size_t nl = mp.rideInfo.find('\n'); nl != std::string::npos) { up(mp.rideInfo.substr(nl + 1), white, UiFont::CondBold); up(mp.rideInfo.substr(0, nl), white, UiFont::CondBold); }
      else if (!mp.rideInfo.empty()) up(mp.rideInfo, white, UiFont::CondBold);   // (ui.js setSkip: your seat, who is aboard, the speed-up)
      else if (!mp.guests.empty()) {
        std::string g = "Guests: ";
        for (size_t i = 0; i < mp.guests.size(); i++) g += (i ? ", " : "") + mp.guests[i];
        up(g, live::white, UiFont::Cond);
      }
      if (!raceLine.empty()) {
        const float ph = 28 * s, rf = 20 * s, pw = std::min(maxW, ui.textWidth(raceLine, rf, UiFont::CondBold) + 30 * s + LEAN * ph), py = y + lh - ph - 6 * s;
        slab(ui, float(W) - pw, py, pw, ph, live::yellow, true, false);
        ui.textLH(float(W) - 16 * s, py, ph, rf, UiFont::CondBold, live::ink, ellipsis(ui, raceLine, rf, UiFont::CondBold, pw - 28 * s - LEAN * ph), UiAlign::Right);
      }
    }
  }
  // ---- another player asks (a seat, your chalet): over the prompt, bottom centre; the time left runs out under it
  if (!mp.asks.empty()) {
    const auto& q = mp.asks.front();
    const float fs = 22 * s, lh = 27 * s, kh = 26 * s, as = 20 * s;
    const std::vector<std::string> ls = wrap(ui, q.text, fs, UiFont::CondBold, std::min(400 * s, float(W) * 0.5f));
    float tw = 0;
    for (const auto& l : ls) tw = std::max(tw, ui.textWidth(l, fs, UiFont::CondBold));
    const float k0 = keyWidth(ui, kh, allowKey), k1 = keyWidth(ui, kh, denyKey), t0 = ui.textWidth("Allow", as, UiFont::Cond), t1 = ui.textWidth("Deny", as, UiFont::Cond);
    const float row = k0 + 8 * s + t0 + 24 * s + k1 + 8 * s + t1, pw = std::max({tw, row, 220 * s}) + 40 * s, ph = 14 * s + lh * float(ls.size()) + 10 * s + kh + 26 * s;
    const float x = (float(W) - pw) / 2, y = float(H) - 146 * s - ph;
    slab(ui, x - LEAN * ph / 2, y, pw + LEAN * ph / 2, ph, live::white);
    slab(ui, x - LEAN * ph / 2 - 10 * s, y, 10 * s, ph, live::blue);
    float ty = y + 14 * s;
    for (const auto& l : ls) { ui.textLH(x + pw / 2, ty, lh, fs, UiFont::CondBold, live::ink, l, UiAlign::Center); ty += lh; }
    ty += 10 * s;
    float kx = x + (pw - row) / 2;
    kx += key(ui, kx, ty, kh, allowKey, 1, true) + 8 * s;
    kx += ui.textLH(kx, ty, kh, as, UiFont::Cond, live::ink, "Allow") + 24 * s;
    kx += key(ui, kx, ty, kh, denyKey, 1, true) + 8 * s;
    ui.textLH(kx, ty, kh, as, UiFont::Cond, live::ink, "Deny");
    scale(ui, x + 20 * s, y + ph - 16 * s, pw - 40 * s, 9 * s, 30, 5, float(std::clamp((q.until - mp.clockSeconds()) / 30.0, 0.0, 1.0)), live::ink, live::mist);
  }
  // ---- the admin's banner: a red strap over a white one under the guide for 8 s
  if (!mp.banner.empty() && mp.clockSeconds() < mp.bannerUntil + 0.4) {
    const float fs = 26 * s, lh = 32 * s, maxW = std::min(620 * s, float(W) * 0.6f), hf = 20 * s, hh = 28 * s;
    const std::string head = "Server message" + (mp.bannerFrom.empty() ? std::string() : " from " + mp.bannerFrom);
    const double left = mp.bannerUntil - mp.clockSeconds(), age = 8 - left;
    const float k = ease(age / 0.25) * (1 - ease(-left / 0.25));
    const std::vector<std::string> ls = wrap(ui, mp.banner, fs, UiFont::CondBold, maxW);
    float tw = ui.textWidth(head, hf, UiFont::CondBold);
    for (const auto& l : ls) tw = std::max(tw, std::min(maxW, ui.textWidth(l, fs, UiFont::CondBold)));
    const float ph = 16 * s + lh * float(ls.size()), pw = tw + 48 * s + LEAN * ph, x = (float(W) - pw - LEAN * ph) / 2, y = 134 * s;
    ui.pushAlpha(k);
    slab(ui, x + LEAN * ph, y, ui.textWidth(head, hf, UiFont::CondBold) + 28 * s, hh, live::red);
    ui.textLH(x + LEAN * (ph + hh / 2) + 14 * s, y, hh, hf, UiFont::CondBold, white, head);
    slab(ui, x, y + hh, pw, ph, live::white);
    float ty = y + hh + 8 * s;
    for (const auto& l : ls) { ui.textLH(float(W) / 2, ty, lh, fs, UiFont::CondBold, live::ink, l, UiAlign::Center); ty += lh; }
    ui.popAlpha();
  }
  // ---- chat and server notes: lines on dark strips at the left, between the objective and the cards in the corner;
  // the line being typed on a white strip under them
  {
    const float fs = 19 * s, lh = 23 * s, x = 24 * s, maxW = std::min(360 * s, float(W) * 0.3f);
    float y = float(H) * 0.58f;
    if (chatOpen) {
      const float h = 32 * s, fw = std::max(maxW, 300 * s), field = fw - 28 * s;
      slab(ui, 0, y, x + fw, h, live::white, false, true);
      slab(ui, 0, y, 8 * s, h, live::blue, false, true);
      const float sw = ui.textWidth("Say  ", fs, UiFont::CondBold), tw = ui.textWidth(chatText, fs, UiFont::Cond);
      ui.textLH(x + 8 * s, y, h, fs, UiFont::CondBold, live::blue, "Say");
      // (a long line slides left: its end stays in sight)
      const float room = field - sw - 4 * s, slide = std::max(0.f, tw - room), cx = x + 8 * s + sw + tw - slide + 1.5f * s;
      ui.pushClip(x + 8 * s + sw, y, room + 3 * s, h);
      ui.textLH(x + 8 * s + sw - slide, y, h, fs, UiFont::Cond, live::ink, chatText);
      ui.popClip();
      if (std::fmod(mp.clockSeconds(), 1.0) < 0.6) ui.rect(cx, y + 8 * s, std::max(1.f, 1.5f * s), h - 16 * s, live::ink);
    }
    y -= 8 * s;
    const double now = mp.clockSeconds();
    int n = 0;
    for (auto it = mp.chat.rbegin(); it != mp.chat.rend() && n < 6; ++it, ++n) {
      const float al = chatOpen ? 1.f : float(std::clamp((20 - (now - it->at)) / 3, 0.0, 1.0));
      if (al < 0.01f) continue;
      const std::string who = it->admin ? "Server" : it->from;
      const float nw = ui.textWidth(who + "  ", fs, UiFont::CondBold);
      // (the name in front of the first line: the rest is wrapped beside it)
      std::vector<std::string> ls = wrap(ui, it->text, fs, UiFont::Cond, std::max(120 * s, maxW - nw));
      if (ls.size() > 4) { ls.resize(4); ls.back() += "\xE2\x80\xA6"; }
      y -= lh * float(std::max<size_t>(1, ls.size()));
      inkLH(ui, x, y, lh, fs, UiFont::CondBold, a(it->admin ? live::yellow : hex(0x9cc8ff), al), who);
      for (size_t i = 0; i < ls.size(); i++) inkLH(ui, x + nw, y + lh * float(i), lh, fs, UiFont::Cond, a(white, al), ls[i]);
    }
  }
}

} // namespace sl
