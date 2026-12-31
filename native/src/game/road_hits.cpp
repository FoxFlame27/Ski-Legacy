#include "game/road_hits.h"
#include "core/log.h"
#include "game/drive.h"
#include "game/interiors.h"
#include "game/people.h"
#include "game/traffic.h"
#include "player/player.h"
#include <algorithm>

namespace sl {

namespace {
constexpr double V_MIN = 10 / 3.6, SOFT = 35 / 3.6, HARD = 45 / 3.6, SAFE_S = 2, PERSON_R = 0.3;
// a circle (somebody on foot) against an oriented box: penetration and the push-out normal
bool circleObb(double px, double pz, double r, double bx, double bz, double yaw, double hw, double hd, double& nx, double& nz, double& pen) {
  double c = std::cos(yaw), s = std::sin(yaw);
  double dx = px - bx, dz = pz - bz;
  double lx = dx * c - dz * s, lz = dx * s + dz * c;   // (local: x across, z along the nose)
  double qx = std::clamp(lx, -hw, hw), qz = std::clamp(lz, -hd, hd);
  double ex = lx - qx, ez = lz - qz, d = std::hypot(ex, ez);
  if (d > r) return false;
  if (d < 1e-6) { if (hw - std::fabs(lx) < hd - std::fabs(lz)) { ex = lx >= 0 ? 1 : -1; ez = 0; } else { ex = 0; ez = lz >= 0 ? 1 : -1; } d = 0; }
  else { ex /= d; ez /= d; }
  nx = ex * c + ez * s; nz = -ex * s + ez * c;
  pen = r - d;
  return true;
}
} // namespace

void RoadHits::vehicles(double dt, const std::vector<Obb>& buses) {
  Player& pl = *c_.player;
  if (c_.driving || c_.riding || rooms_.inside() || pl.mode == PlayerMode::Sit || pl.mode == PlayerMode::Fall || c_.now < safeUntil_) {
    busPrev_.clear();
    for (auto& b : buses) busPrev_.push_back(dvec2(b.x, b.z));
    return;
  }
  struct V { Obb box; double vx, vz; const char* what; };
  std::vector<V> vs;
  for (const auto& c : c_.traffic->list) {
    if (c.mode == Traffic::Car::Mode::Gone || c.mode == Traffic::Car::Mode::Parked) continue;
    if (std::hypot(c.x - pl.pos.x, c.z - pl.pos.z) > 15) continue;
    vs.push_back({{c.x, c.z, c.yaw, c.w / 2, c.l / 2}, std::sin(c.yaw) * c.v + c.kvx, std::cos(c.yaw) * c.v + c.kvz, "car"});
  }
  for (size_t i = 0; i < buses.size(); i++) {
    const Obb& b = buses[i];
    if (std::hypot(b.x - pl.pos.x, b.z - pl.pos.z) > 15) continue;
    dvec2 v = i < busPrev_.size() && dt > 0 ? (dvec2(b.x, b.z) - busPrev_[i]) / dt : dvec2(0);
    if (glm::length(v) > 70) v = dvec2(0);
    vs.push_back({b, v.x, v.y, "bus"});
  }
  busPrev_.clear();
  for (auto& b : buses) busPrev_.push_back(dvec2(b.x, b.z));
  for (const V& v : vs) {
    double nx, nz, pen;
    if (!circleObb(pl.pos.x, pl.pos.z, 0.35 + 0.15, v.box.x, v.box.z, v.box.yaw, v.box.hw, v.box.hd, nx, nz, pen)) continue;
    double closing = std::max(0.0, -(v.vx * nx + v.vz * nz));   // (the vehicle's speed into you)
    if (closing < V_MIN) continue;
    // knock: out of the box, thrown along its line and up (peoplehits.js launchFor), a strike from 35, the rescue at 45
    pl.pos.x += nx * (pen + 0.05); pl.pos.z += nz * (pen + 0.05);
    double vs2 = std::hypot(v.vx, v.vz) + 1e-6;
    double tx = v.vx / vs2 * 0.8 + nx * 0.2, tz = v.vz / vs2 * 0.8 + nz * 0.2, tl = std::hypot(tx, tz);
    tx /= tl; tz /= tl;
    double kmh = closing * 3.6;
    double vy = std::sqrt(2 * 9.81 * clamp((kmh - 8) * 0.045, 0, 3.4)), vh = std::min(10.0, 1.2 + closing * 0.36);
    int side = (v.vx / vs2) * nz - (v.vz / vs2) * nx >= 0 ? 1 : -1;
    bool strike = closing >= SOFT;
    pl.knockDown(side, dvec3(tx * std::max(3.0, vh), std::max(1.6, vy), tz * std::max(3.0, vh)), kmh >= 25 ? 1 : kmh >= 15 ? 2 : 0, strike);
    pl.shake(clamp(0.8 + closing / 18, 1, 2.3));
    safeUntil_ = c_.now + SAFE_S;
    hit_.pending = true; hit_.rescue = closing >= HARD; hit_.kmh = int(std::round(kmh)); hit_.what = v.what;
    SL_INFO("hit by a %s at %.0f km/h (%s)", v.what, kmh, hit_.rescue ? "rescue" : strike ? "strike" : "bump");
    return;
  }
}

void RoadHits::people() {
  if (!c_.driving || !c_.folk) return;
  Drive& d = *c_.drive;
  if (d.speed() < 8 / 3.6) return;
  c_.folk->near(d.pos(), 6, near_);
  for (int i : near_) {
    const dvec3& p = c_.folk->pos(i);
    double nx, nz, pen;
    if (!circleObb(p.x, p.z, PERSON_R, d.pos().x, d.pos().z, d.yaw(), d.halfWidth(), d.halfLen(), nx, nz, pen)) continue;
    const dvec2 v = d.vel();
    c_.folk->knock(i, v.x * 0.8 + nx * 2, v.y * 0.8 + nz * 2);
    if (c_.now - toldT_ > 5) { toldT_ = c_.now; c_.flash("You knocked somebody over", 1); }
  }
}

} // namespace sl
