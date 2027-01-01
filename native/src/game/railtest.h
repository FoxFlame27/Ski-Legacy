// The self-test of what a car does to a guard rail and a wall (debug mode "railtest"): the same car driven into the same
// kind of rail beside a mountain road at one angle and speed after the other. For each: how far the rail was pushed out of
// line, whether it tore, how fast the car was before and after, what it cost, how far it turned; photos of the hit and of
// the rail afterwards. SKI_LEGACY_RAILHITS="10:100,20:100,c20:100,45:100,w30:80" (degrees:km/h; c: on the outside of a
// bend, w: into a building). SKI_LEGACY_RAILLOG: every step of it.
#pragma once
#include "core/log.h"
#include "game/drive.h"
#include "world/scenery.h"
#include "world/world.h"
#include <functional>
#include <string>
#include <vector>

namespace sl {

struct RailTest {
  struct Hit { double deg, kmh; bool wall, curve = false, place = false; dvec3 at{0}, dir{0}; };
  std::vector<Hit> hits;
  size_t at = 0;
  int f = 0, hitAt = -1;
  dvec3 T{0}, d{0}, out{0}, along{0};
  int rail = -1;
  double worst = 0, v0 = 0, v1 = -1, yaw0 = 0, turned = 0, off = 0, hurt = 0, leaves = 0;
  std::string heard;
  std::function<bool(const dvec3& at, double yaw)> seat;          // the car put there, you in it
  std::function<void(const std::string&)> photo;
  std::function<void(const dvec3&)> clear;                         // no traffic round here
  Camera* cam = nullptr;
  const bool push = std::getenv("SKI_LEGACY_RAILPUSH") != nullptr;   // (the accelerator held down against it for ten seconds more)
  bool pushing() const { return push && hitAt >= 0 && f - hitAt > 50; }
  bool own = std::getenv("SKI_LEGACY_RAILOWN") != nullptr;         // (as the player sees it)

  void init() {
    const char* e = std::getenv("SKI_LEGACY_RAILHITS");
    std::string s = e ? e : "8:100,20:100,c15:80,c25:110,30:100,30:140,45:110,90:60,w20:90,w70:60";
    for (size_t i = 0; i < s.size();) {
      size_t j = s.find(',', i); if (j == std::string::npos) j = s.size();
      std::string q = s.substr(i, j - i); i = j + 1;
      Hit h{0, 0, false};
      if (!q.empty() && q[0] == 'w') { h.wall = true; q = q.substr(1); }
      else if (!q.empty() && q[0] == 'c') { h.curve = true; q = q.substr(1); }
      if (!q.empty() && q[0] == 'p') {   // p<x>/<z>/<dir x>/<dir z>:<km/h>: straight at a place
        h.place = h.wall = true; h.deg = 90;
        if (std::sscanf(q.c_str(), "p%lf/%lf/%lf/%lf:%lf", &h.at.x, &h.at.z, &h.dir.x, &h.dir.z, &h.kmh) == 5) { h.dir = glm::normalize(h.dir); hits.push_back(h); }
        continue;
      }
      if (std::sscanf(q.c_str(), "%lf:%lf", &h.deg, &h.kmh) == 2) hits.push_back(h);
    }
  }
  /// m the car comes from: past where its side first touches
  static double RUN(const Hit& h) { return h.wall ? 9 : std::clamp(1.05 / std::sin(std::max(4.0, h.deg) * PI / 180) + 4, 7.0, 15.0); }
  /// a rail with a flat road before it: fresh ones, one after the other
  bool spot(const Transport& t, World& w, Scenery& sc, const Hit& h) {
    static size_t next = 0;
    for (size_t n = 0; n < t.rails.size(); n++) {
      const size_t i = (next + n) % t.rails.size();
      const Guardrail& g = t.rails[i];
      const double ex = g.bx - g.ax, ez = g.bz - g.az, l = std::hypot(ex, ez);
      if (g.seg < 0 || g.tunnel || l < 3 || g.offUntil > 0) continue;
      const dvec3 m((g.ax + g.bx) / 2, 0, (g.az + g.bz) / 2), e(ex / l, 0, ez / l), o(-e.z, 0, e.x);
      const dvec3 dir = e * std::cos(h.deg * PI / 180) + o * std::sin(h.deg * PI / 180);
      const double y = w.groundHeight(m.x - o.x * 2, m.z - o.z * 2, 1e30);
      bool ok = std::hypot(m.x, m.z) > 900;
      // a straight piece, or the outside of a bend (it comes round toward the car by 4 degrees and more a section)
      double turn = 0;
      for (int k = -5; k <= 6 && ok; k++) {
        const long j = long(i) + k;
        if (j < 0 || size_t(j) >= t.rails.size()) { ok = false; break; }
        const Guardrail& q = t.rails[size_t(j)];
        const Guardrail& p = t.rails[size_t(std::max(0L, j - 1))];
        if (q.offUntil > 0 || q.seg < 0 || q.tunnel || (k > -5 && std::hypot(q.ax - p.bx, q.az - p.bz) > 0.2)) { ok = false; break; }
        const double qx = q.bx - q.ax, qz = q.bz - q.az, a = std::asin(std::clamp((e.x * qz - e.z * qx) / std::hypot(qx, qz), -1.0, 1.0)) * 180 / PI;
        if (!h.curve && std::fabs(a) > 2.5) ok = false;
        if (k == 3) turn = -a;   // (+: round toward the side the car is on)
      }
      if (ok && h.curve && (turn < 14 || turn > 40)) ok = false;
      const double run = RUN(h);
      // (the way there is free: no rail nearer than the car is wide until it gets to this one)
      double touch = -1;
      for (double s = run; s > 0 && ok; s -= 0.25) {
        const dvec3 p = m - dir * s;
        double gap = 1e9;
        for (size_t k = 0; k < t.rails.size(); k++) {
          const Guardrail& q = t.rails[k];
          if (std::fabs(q.ax - p.x) > 8 || std::fabs(q.az - p.z) > 8) continue;
          const double qx = q.bx - q.ax, qz = q.bz - q.az, l2 = std::max(1e-9, qx * qx + qz * qz), u = std::clamp(((p.x - q.ax) * qx + (p.z - q.az) * qz) / l2, 0.0, 1.0);
          gap = std::min(gap, std::hypot(q.ax + qx * u - p.x, q.az + qz * u - p.z));
        }
        if (gap < 1.05) { touch = s; break; }
      }
      if (ok && (touch < 0 || touch > run - 2.5)) ok = false;
      for (double s = 1.5; s < run + 3 && ok; s += 1.5) {
        const dvec3 p = m - dir * s - o * 1.1;
        if (std::fabs(w.groundHeight(p.x, p.z, 1e30) - y) > 0.12 * s + 0.1) ok = false;
        if (const auto* near = sc.collidersNear(p.x, p.z))
          for (int ci : *near) { const Collider& c = sc.colliders()[size_t(ci)]; if (!c.rail && std::hypot(c.x - p.x, c.z - p.z) < (c.r >= 0 ? c.r : std::hypot(c.hw, c.hd)) + 1.8) ok = false; }
        if (sc.treeAt(p.x, p.z, 1.6, true) || sc.rockAt(p.x, p.z, 1.6, 0.5)) ok = false;
      }
      if (!ok) continue;
      next = i + 60;
      rail = int(i); T = dvec3(m.x, y, m.z); d = dir; out = o; along = e;
      return true;
    }
    return false;
  }
  /// a house's plain long wall
  bool wallSpot(World& w, Scenery& sc, const Hit& h) {
    static size_t next = 0;
    const auto& cs = sc.colliders();
    for (size_t n = 0; n < cs.size(); n++) {
      const Collider& c = cs[(next + n) % cs.size()];
      if (c.rail || c.r >= 0 || c.hw < 4.5 || c.hd < 3 || c.soft || c.top < 1e29) continue;
      const double cs2 = std::cos(c.rot), sn = std::sin(c.rot);
      const dvec3 e(cs2, 0, sn), o(sn, 0, -cs2);   // (o: into the wall, from its +z side)
      const dvec3 m = dvec3(c.x, 0, c.z) - o * c.hd, dir = e * std::cos(h.deg * PI / 180) + o * std::sin(h.deg * PI / 180);
      const double y = w.groundHeight(m.x - o.x * 2, m.z - o.z * 2, 1e30);
      bool ok = true;
      for (double s = 1.5; s < 13 && ok; s += 1.5) {
        const dvec3 p = m - dir * s - o * 1.1;
        if (std::fabs(w.groundHeight(p.x, p.z, 1e30) - y) > 0.1 * s + 0.1) ok = false;
        if (const auto* near = sc.collidersNear(p.x, p.z))
          for (int ci : *near) { const Collider& q = cs[size_t(ci)]; if (&q != &c && std::hypot(q.x - p.x, q.z - p.z) < (q.r >= 0 ? q.r : std::hypot(q.hw, q.hd)) + 1.8) ok = false; }
        if (sc.treeAt(p.x, p.z, 1.6, true)) ok = false;
      }
      if (!ok) continue;
      next = (next + n) % cs.size() + 1;
      rail = -1; T = dvec3(m.x, y, m.z); d = dir; out = o; along = e;
      return true;
    }
    return false;
  }
  /// one frame; false when all are done
  bool frame(Drive& drive, const Transport& t, World& w, Scenery& sc, double now) {
    if (at >= hits.size()) return false;
    const Hit& h = hits[at];
    const double V = h.kmh / 3.6;
    char nm[64];
    std::snprintf(nm, sizeof nm, "%02d_%s%.0f_%.0f_", int(at), h.place ? "place" : h.wall ? "wall" : h.curve ? "bend" : "rail", h.deg, h.kmh);
    if (f == 0) {
      hitAt = -1; worst = 0; v1 = -1; heard.clear(); turned = 0;
      if (h.place) { rail = -1; T = dvec3(h.at.x, w.groundHeight(h.at.x - h.dir.x * 3, h.at.z - h.dir.z * 3, 1e30), h.at.z); d = out = h.dir; along = dvec3(-h.dir.z, 0, h.dir.x); }
      const bool found = h.place ? true : h.wall ? wallSpot(w, sc, h) : spot(t, w, sc, h);
      const dvec3 p = T - d * RUN(h);
      if (!found || !seat(dvec3(p.x, w.groundHeight(p.x, p.z, T.y + 2) + 0.05, p.z), std::atan2(d.x, d.z))) { SL_INFO("[railtest] %s: no spot", nm); at++; return at < hits.size(); }
      yaw0 = drive.yaw(); clear(T);
      SL_INFO("[railtest] %s at (%.1f, %.1f, y %.0f)", nm, T.x, T.z, T.y);
    }
    f++;
    const dvec3 side = -out;
    if (!own && cam) { cam->lookAt(T + side * 7.5 + along * 7.0 + dvec3(0, 2.6, 0), T + along * 1.2 + dvec3(0, 0.6, 0)); cam->fovY = 55; }
    const double depth = [&] { double b = 0; if (rail >= 0) for (int k = -3; k <= 3; k++) { const int r = rail + k; if (r < 0 || size_t(r) >= t.rails.size()) continue; for (int j = 0; j <= 8; j++) b = std::max(b, std::fabs(drive.bend.at(r, j / 8.0))); } return b; }();
    worst = std::max(worst, depth);
    const bool touched = drive.sinceHit() < 0.1 || drive.scrape() > 0 || depth > 0.02 || drive.speed() < V * 0.8;
    if (hitAt < 0 && f > 3) {
      if (touched && f > 6) { hitAt = f; v0 = V; }
      else if (drive.active()) { drive.debugRoll(d.x * V, d.z * V); if (f % 10 == 0) clear(T); }
    }
    if (hitAt >= 0) {
      const int q = f - hitAt;
      if (q <= 45) turned = std::remainder(drive.yaw() - yaw0, 2 * PI);   // (nobody steers: what comes after says nothing about the rail)
      if (q == 45) { v1 = drive.speed(); hurt = drive.damage(); leaves = std::remainder(std::atan2(drive.vel().x, drive.vel().y) - yaw0, 2 * PI); }
      if (q == 3 || q == 12 || q == 30 || q == 200) photo(std::string("railtest_") + nm + (q == 3 ? "a" : q == 12 ? "b" : q == 30 ? "c" : "d"));
      if (push && q % 100 == 0) SL_INFO("[railtest]   pushing for %.1f s: damage %.0f %%, %.1f km/h", (q - 50) / 60.0, drive.damage(), drive.speed() * 3.6);
      if (q == (push ? 655 : 205)) {
        int gone = 0;
        for (int k = -4; k <= 4 && rail >= 0; k++) { const int r = rail + k; if (r >= 0 && size_t(r) < t.rails.size() && t.rails[size_t(r)].offUntil > now) gone++; }
        SL_INFO("[railtest] %s: %.0f km/h -> %.0f km/h after 0.75 s, turned %.0f deg, going %.0f deg, rail pushed out %.0f cm, %d sections torn away, damage %.0f %% (then %.0f %%)%s", nm, v0 * 3.6, v1 * 3.6, turned * 180 / PI, leaves * 180 / PI, worst * 100, gone, hurt, drive.damage(), drive.active() ? "" : ", WRECKED");
        f = 0; at++;
      }
    } else if (f > 200) { SL_INFO("[railtest] %s: never touched (car at (%.1f, %.1f), %.0f km/h)", nm, drive.pos().x, drive.pos().z, drive.speed() * 3.6); f = 0; at++; }
    return at < hits.size();
  }
};

} // namespace sl
