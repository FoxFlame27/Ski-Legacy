#include "game/werkstatt.h"
#include "game/ui_widgets.h"
#include "engine/beside_assets.h"
#include "engine/renderer.h"
#include "game/drive.h"
#include "game/economy.h"
#include "game/kit_look.h"
#include "game/play_data.h"
#include "player/player.h"
#include "world/scenery.h"
#include "world/screen_spot.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace ui_color;

bool Werkstatt::available() const { return c_.data && c_.data->werkstatt.ok; }

dvec3 Werkstatt::world(double lx, double lz) const {
  const WerkstattDef& S = c_.data->werkstatt;
  return dvec3(S.x + S.ax * lx + S.fx * lz, S.at.y, S.z + S.az * lx + S.fz * lz);
}

// werkstatt.js carInBay / inside: the garage frame of a world point
bool Werkstatt::inBox(double x, double z) const {
  const WerkstattDef& S = c_.data->werkstatt;
  const double dx = x - S.x, dz = z - S.z, lx = dx * S.ax + dz * S.az, lz = dx * S.fx + dz * S.fz;
  return std::fabs(lx - S.bayX) < S.bayHw + 0.35 && std::fabs(lz - S.bayZ) < S.bayHl + 0.3;
}
bool Werkstatt::inside(double x, double z, double pad) const {
  const WerkstattDef& S = c_.data->werkstatt;
  const double dx = x - S.x, dz = z - S.z, lx = dx * S.ax + dz * S.az, lz = dx * S.fx + dz * S.fz;
  return std::fabs(lx) < S.IW + pad && std::fabs(lz) < S.ID + pad;
}

int Werkstatt::fee(double damage) const { return repairCost(std::clamp(damage / 100, 0.0, 1.0)); }

// your car in the box: the one you drive, else one of yours standing there
Werkstatt::Car Werkstatt::carInBay() const {
  Car out;
  const Drive& D = *c_.drive;
  for (size_t i = 0; i < D.parked.size(); i++) {
    const Drive::Parked& e = D.parked[i];
    if (!e.owned || e.wrecked) continue;
    if (e.driving && c_.driving) { const dvec3 p = D.pos(); if (inBox(p.x, p.z)) { out.idx = int(i); out.driving = true; out.damage = D.damage(); out.speed = D.speed(); } return out; }
  }
  if (c_.driving) return out;
  for (size_t i = 0; i < D.parked.size(); i++) {
    const Drive::Parked& e = D.parked[i];
    if (e.owned && !e.wrecked && !e.driving && inBox(e.x, e.z)) { out.idx = int(i); out.damage = e.damage; return out; }
  }
  return out;
}

bool Werkstatt::interact(std::string& prompt, bool pressed) {
  if (!available() || !c_.drive || job_.on || paying_) return false;
  const WerkstattDef& S = c_.data->werkstatt;
  const Car car = carInBay();
  if (car.idx < 0) return false;
  if (car.driving) { if (car.speed > 0.6) return false; }
  else {
    // on foot: at the workbench (the mechanic's place), your car standing in the box
    const dvec3& p = c_.player->pos;
    const double dx = p.x - S.x, dz = p.z - S.z, lx = dx * S.ax + dz * S.az, lz = dx * S.fx + dz * S.fz;
    if (std::hypot(lx - S.benchX, lz - (S.benchZ + 0.6)) > 2.2) return false;
  }
  const double frac = std::clamp(car.damage / 100, 0.0, 1.0);
  if (frac <= 0) return false;
  const int f = fee(car.damage), pct = std::max(1, int(std::lround(frac * 100)));
  prompt = "Repair \xC2\xB7 " + (f ? c_.money(f) : std::string("free")) + " \xC2\xB7 damage " + std::to_string(pct) + "%";
  if (!pressed) return true;
  const Drive::Parked& e = c_.drive->parked[size_t(car.idx)];
  const std::string plate = e.plate, label = e.spec ? e.spec->label : std::string("car");
  auto start = [this, plate, label](bool ok, int paid) {
    paying_ = false;
    if (!ok) return;
    job_ = Job{};
    job_.on = true; job_.fee = paid; job_.plate = plate; job_.label = label;
  };
  if (f > 0 && pay) { paying_ = true; pay(plate, f, start); }
  else start(true, 0);
  return true;
}

void Werkstatt::update(double dt) {
  if (!job_.on) return;
  job_.t += dt;
  const double S = c_.data->werkstatt.repairS;
  // werkstatt.js finish(): behind a fade the dents come out, the lamps are new, damage 0
  if (job_.t >= S && !job_.fading) { job_.fading = true; if (c_.fade) c_.fade(); }
  if (job_.t >= S + 0.3) {
    if (repaired) repaired(job_.plate);
    c_.flash("Your " + job_.label + " is repaired \xC2\xB7 as good as new" + (job_.fee ? " \xC2\xB7 paid " + c_.money(job_.fee) : std::string()), 0);
    job_ = Job{};
  }
}

glm::dmat4 Werkstatt::frame() const {
  const WerkstattDef& S = c_.data->werkstatt;
  return glm::dmat4(glm::dvec4(S.ax, 0, S.az, 0), glm::dvec4(0, 1, 0, 0), glm::dvec4(S.fx, 0, S.fz, 0), glm::dvec4(S.x, S.at.y, S.z, 1));
}

void Werkstatt::prepare(Beside& beside) {
  if (!available() || !c_.assets) return;
  const WerkstattDef& S = c_.data->werkstatt;
  const double yaw = std::atan2(-S.az, S.ax);
  addScreen("garage:0", dvec3(S.x, S.at.y, S.z), yaw, dvec3(-1.9, 2.35, -5.013), dvec3(0, 0, 1), 1.20f, 0.68f, 40, 0.006);
  addScreen("garage:1", dvec3(S.x, S.at.y, S.z), yaw, dvec3(3.401, 1.156, -4.779), dvec3(0, 0.238, 0.971), 0.32f, 0.20f, 12, 0.004);
  for (const char* f : {"rooms/werk_out", "rooms/werk_snow", "rooms/werk_in0", "rooms/werk_in1"}) {
    const std::string name = f;
    const bool in = name.find("_in") != std::string::npos;
    ModelLoadOptions o;
    o.keepShape = true; o.lodSloppy = false; o.colorTextureSize = 4096; o.capFloor = 2048;
    if (in) o.maxTextureSize = 4096;
    auto got = std::make_shared<std::shared_ptr<Model>>();
    beside.add(name, [game = c_.assets, name, o, got](gfx::DeferDevice& dev) { *got = assetsBeside(*game, dev)->model(name, o); }, [this, in, got] {
      if (!*got) return;
      if (in) kitLook(**got);
      else for (Material& m : (*got)->materials) {
        if (m.name.rfind("own_lamp", 0) == 0) { m.emissive = hexColor("#ffd29a") * 1.5f; m.emissiveNight = vec2(0.10f, 1.30f); }
        if (m.name.rfind("own_glass", 0) == 0) m.doubleSided = true;
      }
      (in ? hall_ : house_).push_back(*got);
    });
  }
}

void Werkstatt::lights(Renderer& r, const dvec3& cam, float night) const {
  if (!available() || hall_.empty()) return;
  const glm::dmat4 F = frame();
  const double d = glm::length(dvec3(F[3]) - cam);
  auto put = [&](dvec3 at, vec3 c, float range, float first) { PointLight l; l.pos = dvec3(F * glm::dvec4(at, 1)); l.color = c; l.range = range; l.first = first; r.addLight(l); };
  // (the hall's battens light who and what stands in it, the hall has its light in its pictures)
  if (d < 45) for (double x : {-3.5, 3.3}) for (double z : {-2.6, 1.6}) put(dvec3(x, 3.9, z), vec3(1.0f, 0.91f, 0.80f) * 1.15f, 7.5f, d < 14 ? 1e3f : 1.f);
  if (night > 0.12f && d < 160) {
    for (double x : {-6.43, -0.62}) put(dvec3(x, 2.75, 6.05), vec3(1.0f, 0.74f, 0.45f) * (1.6f * night), 7.0f, 1.f);
    put(dvec3(0, 5.25, 7.3), vec3(1.0f, 0.86f, 0.66f) * (4.0f * night), 5.5f, 1.f);   // (the board in the gable)
    put(dvec3(-3.5, 3.4, 6.4), vec3(1.0f, 0.90f, 0.76f) * (1.8f * night), 9.0f, 1.f);
  }
}

bool Werkstatt::dry(const dvec3& cam, glm::dmat4& M, vec3& lo, vec3& hi, bool& in) const {
  in = false;
  if (!available() || hall_.empty()) return false;
  const WerkstattDef& S = c_.data->werkstatt;
  if (std::hypot(cam.x - S.x, cam.z - S.z) > 40) return false;
  M = frame(); lo = vec3(-6.95f, -0.3f, -5.45f); hi = vec3(6.95f, 6.6f, 5.45f);
  const dvec3 q(glm::inverse(M) * glm::dvec4(cam, 1));
  in = std::fabs(q.x) < 6.9 && std::fabs(q.z) < 5.4 && q.y > -0.3 && q.y < 6.6;
  return true;
}

Werkstatt::Board Werkstatt::board() const {
  Board b;
  if (!available() || !c_.drive) return b;
  const Car car = carInBay();
  if (car.idx < 0) return b;
  const Drive::Parked& e = c_.drive->parked[size_t(car.idx)];
  b.car = e.spec ? e.spec->label : std::string("Your car");
  b.damage = int(std::lround(std::clamp(car.damage, 0.0, 100.0)));
  b.fee = b.damage > 0 ? fee(car.damage) : 0;
  if (job_.on) b.done = std::clamp(job_.t / std::max(0.1, c_.data->werkstatt.repairS), 0.01, 1.0);
  return b;
}

void Werkstatt::draw(Renderer& r, const dvec3& cam) {
  if (!available()) return;
  if (!model_ && c_.roomModel) model_ = c_.roomModel("werkstatt");
  const dvec3& at = c_.data->werkstatt.at;
  const double d = glm::length(at - cam);
  if (model_ && d < 1800 && r.visible(at - dvec3(16, 3, 16), at + dvec3(16, 10, 16))) r.submitModel(*model_, at, glm::rotate(mat4(1), float(c_.data->werkstatt.atRot), vec3(0, 1, 0)), nullptr, d < 300);
  const glm::dmat4 F = frame();
  if (d > 2500 || !r.visible(at - dvec3(10, 3, 10), at + dvec3(10, 9, 10))) return;
  mat4 turn(F);
  turn[3] = vec4(0, 0, 0, 1);
  const dvec3 o(F[3]);
  for (const auto& m : house_) r.submitModel(*m, o, turn, nullptr, d < 300);
  if (d < 220) for (const auto& m : hall_) r.submitModel(*m, o, turn, nullptr, false);
}

void Werkstatt::fillColliders(std::vector<Collider>& out) const {
  if (!available()) return;
  const WerkstattDef& S = c_.data->werkstatt;
  const dvec3 p = c_.driving && c_.drive ? c_.drive->pos() : c_.player->pos;
  if (std::fabs(p.x - S.x) > 60 || std::fabs(p.z - S.z) > 60) return;
  for (const SiteCollider& q : S.colliders) {
    Collider c;
    c.x = q.x; c.z = q.z;
    if (q.r >= 0) c.r = q.r; else { c.hw = q.hw; c.hd = q.hd; c.rot = q.rot; }
    out.push_back(c);
  }
}

// what the Werkstatt does for the car: a bar at the bottom left
void Werkstatt::hud(Ui& ui, float u) {
  if (!available() || !c_.drive) return;
  std::string main, value, sub;   // (what stands on the bar, its figure, the line under it)
  float bar = -1;
  if (job_.on) {
    const double k = std::clamp(job_.t / c_.data->werkstatt.repairS, 0.0, 1.0);
    main = "Repairing"; value = std::to_string(int(std::lround(k * 100))) + "%";
    sub = "Your " + job_.label + ": panel beating, new lamps, paint";
    bar = float(k);
  } else if (paying_) main = "Paying";
  else {
    const Car car = carInBay();
    const Drive& D = *c_.drive;
    int here = car.idx;
    double damage = car.damage;
    if (here < 0 && c_.driving) { const dvec3 p = D.pos(); if (inside(p.x, p.z, 0.5)) for (size_t i = 0; i < D.parked.size(); i++) if (D.parked[i].driving && D.parked[i].owned) { here = int(i); damage = D.damage(); } }
    const bool onFoot = !c_.driving && car.idx >= 0 && inside(c_.player->pos.x, c_.player->pos.z, 0.3);
    if (here < 0 || !(c_.driving || onFoot)) return;
    const Drive::Parked& e = D.parked[size_t(here)];
    const std::string label = e.spec ? e.spec->label : std::string("car");
    const double frac = std::clamp(damage / 100, 0.0, 1.0);
    const int f = fee(damage);
    const std::string how = frac <= 0 ? std::string() : std::to_string(std::max(1, int(std::lround(frac * 100)))) + "% damaged";
    if (frac <= 0) { main = "No damage"; sub = "Your " + label + " is as good as new, nothing to repair"; }
    else if (car.idx < 0) { main = "Drive into the yellow box"; sub = "Repair " + c_.money(f) + ", " + how; }
    else if (c_.driving && D.speed() > 0.6) { main = "Stop the car"; sub = "Repair " + c_.money(f) + ", " + how; }
    else { main = "Repair your " + label; value = f ? c_.money(f) : std::string("free"); sub = how + ". Press " + c_.K(Action::Interact) + (c_.driving ? "" : " at the workbench"); }
  }
  uiw::statusBar(ui, uiw::liveU(ui), uiw::live::yellow, main, value, sub, bar);
}

} // namespace sl
