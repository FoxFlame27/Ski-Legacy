// (debug: SKI_LEGACY_DEBUG=snowtest,skipmenu --autotest --png o.png, SKI_LEGACY_SNOW="cannon,tree,drag,clothes,walk,puffs")
// everything the snow does, photographed from fixed places: the snow cannon's plume, a tree skied into (a strip of
// frames), the button lift's plate, the snow on the clothes, footprints and what a step throws up, the ski spray. Only the
// frames of a picture are really drawn (Renderer::holdFrame), so a run takes minutes without a graphics card.
#pragma once
#include "core/log.h"
#include "engine/renderer.h"
#include "game/scenefx.h"
#include "game/treefx.h"
#include "core/input.h"
#include <functional>
#include "player/player.h"
#include "player/skier_rig.h"
#include "world/drag_lifts.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace sl {
struct SnowTest {
  struct Env { double dt; Player& p; PlayerSkier& skier; World& world; Scenery& scenery; SceneFx& sfx; DragLifts& drags; TreeFx& trees; };
  std::vector<std::string> parts;
  size_t at = 0;
  double t = -1, tAll = 0;
  int step = 0, shots = 0, warm = 0;
  std::string want;             // a picture asked for: drawn once to settle, then taken
  bool camOn = false, cut = false, done = false, holdNow = false;
  dvec3 eye{0}, look{0};
  double fov = 60, hour = -1, along = 0;
  const char* wx = nullptr;
  Tree tree{};
  dvec2 dir{0};
  int leg = 0;
  float moveY = 0, moveX = 0;
  dvec3 home{0};

  static bool wanted() { static const bool on = [] { const char* e = std::getenv("SKI_LEGACY_DEBUG"); return e && std::strstr(e, "snowtest"); }(); return on; }
  void shoot(const std::string& n) { if (want.empty()) { want = n; warm = 0; } }
  void camera(const dvec3& e, const dvec3& l, double f = 60) { cut = !camOn || glm::length(e - eye) > 6; eye = e; look = l; fov = f; camOn = true; }
  void next() { at++; t = -1; step = 0; leg = 0; camOn = false; moveX = moveY = 0; }
  dvec3 ground(World& w, double x, double z, double up) const { return dvec3(x, w.groundHeight(x, z) + up, z); }

  /// before the physics: what the player does this frame
  void control(Env& e) {
    if (parts.empty()) {
      std::string s = std::getenv("SKI_LEGACY_SNOW") ? std::getenv("SKI_LEGACY_SNOW") : "cannon,tree,drag,clothes,walk";
      for (size_t a = 0; a <= s.size();) { size_t b = s.find(',', a); if (b == std::string::npos) b = s.size(); if (b > a) parts.push_back(s.substr(a, b - a)); a = b + 1; }
    }
    if (at >= parts.size()) { done = true; return; }
    if (!want.empty()) return;   // (time goes on, the script waits for its picture)
    const bool first = t < 0;
    t = first ? 0 : t + e.dt; tAll += e.dt;
    const std::string& n = parts[at];
    if (n == "cannon") cannon(e);
    else if (n == "tree") treeHit(e, first);
    else if (n == "drag") drag(e, first);
    else if (n == "clothes") clothes(e, first);
    else if (n == "walk") walk(e, first);
    else if (n == "fall") falls(e, first);
    else if (n == "tracks") tracks(e, first);
    else if (n == "puffs") puffs(e, first);
    else next();
  }

  void cannon(Env& e) {
    dvec3 g(0), d(0, 0, 1);
    e.sfx.gunNear(dvec3(0, 0, -300), g, d);
    const dvec3 n = glm::normalize(dvec3(d.x, 0, d.z)), s(n.z, 0, -n.x);
    const double gy = e.world.height(g.x, g.z);
    struct V { const char* name; double f, r, u, tf, tr, tu, hour, fov; };
    static const V v[] = {{"ref", -17, -9, 8.5, 16, 2, 1.5, 20, 60}, {"side", 9, -15, 2.0, 10, 0, 4.0, 20, 60}, {"front", 27, 3.5, 1.7, 0, 0, 3.0, 20, 50}, {"near", 1.5, -4.6, 2.2, 3.4, 0, 3.0, 20, 60},
                          {"in", 8, 0.8, 2.6, 30, -2, 4, 20, 65}, {"far", 6, -60, 9, 14, 0, 3, 20, 40}, {"dawn", 9, 15, 2.0, 10, 0, 4.0, 7.6, 60}, {"dusk", -9, -9, 3.0, 14, 0, 4.5, 16.6, 60}};
    const size_t k = size_t(step);
    if (k >= sizeof v / sizeof v[0]) { next(); return; }
    const V& q = v[k];
    if (t < 0.02 || !camOn) e.p.teleport(g.x - n.x * 30, g.z - n.z * 30, 0);
    hour = q.hour; wx = "clear";
    auto P = [&](double f, double r, double u) { const dvec3 p = g + n * f + s * r; return dvec3(p.x, std::max(gy, e.world.height(p.x, p.z)) + u, p.z); };
    camera(P(q.f, q.r, q.u), P(q.tf, q.tr, q.tu), q.fov);
    if (t > 0.35) { shoot(std::string("cannon_") + q.name); step++; t = 0.021; }
  }

  // a tree for the test: kind 4 a young one, else a big spruce; free in front, on a slope
  bool pick(Env& e, bool young) {
    double best = 1e30;
    std::vector<Tree> all, c;
    for (int cx = -19; cx <= -15; cx++) for (int cz = -8; cz <= -2; cz++) { Scenery::cellTrees(e.world, cx, cz, c); all.insert(all.end(), c.begin(), c.end()); }
    for (const Tree& q : all) {
      if ((q.type == 4) != young || (!young && (q.crown < 1.7 || q.crown > 2.8))) continue;
      const double E = 6, gx = e.world.height(q.x + E, q.z) - e.world.height(q.x - E, q.z), gz = e.world.height(q.x, q.z + E) - e.world.height(q.x, q.z - E), sl = std::hypot(gx, gz) / (2 * E);
      if (sl < 0.08 || sl > 0.45) continue;
      const dvec2 d = -dvec2(gx, gz) / std::hypot(gx, gz);
      double bad = std::fabs(sl - 0.2) * 4 + std::hypot(q.x + 1059.0, q.z + 297.0) * 0.004;
      for (const Tree& o : all) {
        const dvec2 r(double(o.x) - q.x, double(o.z) - q.z);
        const double l = glm::dot(r, d), w = std::fabs(r.x * -d.y + r.y * d.x);
        if (&o != &q && l > -16 && l < 12 && w < 1.2 + o.crown + 1.0) bad += 6;
      }
      if (bad < best) { best = bad; tree = q; dir = d; }
    }
    if (best < 1e29) SL_INFO("[snowtest] a tree of kind %d at (%.1f, %.1f), %.1f m tall, trunk %.2f, crown %.2f (%.1f)", int(tree.type), double(tree.x), double(tree.z), double(tree.s), double(tree.trunk), double(tree.crown), best);
    return best < 1e29;
  }
  void treeHit(Env& e, bool first) {
    // legs: boughs seen from behind, boughs through your own eyes, a young tree from behind, the trunk
    static const char* L[] = {"boughs", "boughs1p", "young", "trunk"};
    if (first) { hour = 11; wx = "clear"; }
    if (leg >= 4) { next(); return; }
    static const char* only = std::getenv("SKI_LEGACY_SNOWLEG");
    if (only && !std::strstr(only, L[leg])) { leg++; return; }
    const bool fp = leg == 1;
    if (step == 0) {
      if (!pick(e, leg == 2)) { SL_INFO("[snowtest] no tree FAILED"); leg++; return; }
      const double off = leg == 2 || leg == 3 ? 0.0 : tree.trunk + 0.35 + 0.30 * std::max(0.2, tree.crown - tree.trunk - 0.35);
      const dvec2 s = dvec2(tree.x, tree.z) - dir * 13.0 + dvec2(-dir.y, dir.x) * off;
      e.p.hasSkis = true; e.p.setSkisOn(true); e.p.teleport(s.x, s.y, std::atan2(dir.x, dir.y)); e.p.release(14); e.p.view = fp ? Player::View::First : Player::View::Third;
      camOn = false; step = 1; shots = 0;
      return;
    }
    along = glm::dot(dvec2(e.p.pos.x, e.p.pos.z) - dvec2(tree.x, tree.z), dir);
    const double sp = std::hypot(e.p.vel.x, e.p.vel.z);
    if (along < -tree.crown - 0.4) { e.p.heading = std::atan2(dir.x, dir.y); e.p.release(14); }   // (held on its line until it touches the tree)
    static double t0 = 0;
    if (step == 1 && along > -2.6) { step = 2; t0 = t; SL_INFO("[snowtest] %s: into it at %.1f km/h", L[leg], sp * 3.6); }
    static const double T[8] = {0.0, 0.10, 0.18, 0.28, 0.42, 0.62, 0.95, 1.6};
    if (step == 2 && shots < 8 && t - t0 >= T[shots]) {
      if (shots == 4) SL_INFO("[snowtest] %s: out of it at %.1f km/h, %d pieces, %s", L[leg], sp * 3.6, e.trees.pieces(), e.p.mode == PlayerMode::Ski ? "on skis" : "down");
      shoot(std::string("tree_") + L[leg] + "_" + char('0' + shots++)); return;
    }
    if (step == 2 && t - t0 > 3.2) {   // the tree afterwards, from where you came and from the side
      const dvec3 b = ground(e.world, tree.x, tree.z, 0);
      const dvec2 s(-dir.y, dir.x);
      e.p.vel = dvec3(0); e.p.parked = true;
      if (shots == 8) { camera(ground(e.world, tree.x - dir.x * 5.0 + s.x * 2.2, tree.z - dir.y * 5.0 + s.y * 2.2, 1.7), b + dvec3(0, 1.3, 0), 55); shots++; return; }
      if (shots == 9) { shoot(std::string("tree_") + L[leg] + "_after"); shots++; return; }
      if (shots == 10) { camera(ground(e.world, tree.x + s.x * 4.6 + dir.x * 1.5, tree.z + s.y * 4.6 + dir.y * 1.5, 1.5), b + dvec3(0, 0.9, 0), 50); shots++; return; }
      if (shots == 11) { shoot(std::string("tree_") + L[leg] + "_afterside"); shots++; return; }
      leg++; step = 0; t = 0;
    }
  }

  void drag(Env& e, bool first) {
    if (e.drags.lines().empty()) { next(); return; }
    const auto& l = e.drags.lines()[0];
    if (first) { hour = 11; wx = "clear"; e.p.view = Player::View::Third; e.p.hasSkis = true; e.p.setSkisOn(true); const dvec2 q = l.load(); e.p.teleport(q.x - l.dir.x * 1.5, q.y - l.dir.y * 1.5, l.yaw); step = 0; shots = 0; }
    if (step == 0 && t > 0.2) { e.drags.start(0, e.p); step = 1; }
    static double t0 = 0;
    if (step == 1 && e.drags.pulled()) { step = 2; t0 = t; }
    if (t > 40) { SL_INFO("[snowtest] the plate never came FAILED"); next(); return; }
    if (step != 2) return;
    const double u = t - t0;
    const dvec3 P = e.p.renderPos, f(l.dir.x, 0, l.dir.y), s(-l.dir.y, 0, l.dir.x);
    struct V { const char* n; double f, s, u, tu, fov; };
    static const V v[] = {{"behind", -2.6, 0.5, 1.15, 0.85, 45}, {"side", 0.0, 2.5, 0.95, 0.85, 48}, {"side2", -0.3, -2.5, 0.95, 0.85, 48}, {"plate", -1.1, 0.75, 0.75, 0.80, 45}, {"front", 2.6, 0.9, 1.2, 0.95, 48}, {"wide", -5.5, 3.2, 1.6, 2.2, 58}};
    if (u > 6 && shots < 6) { const V& q = v[shots]; camera(P + f * q.f + s * q.s + dvec3(0, q.u, 0), P + dvec3(0, q.tu, 0), q.fov); shoot(std::string("drag_") + q.n); shots++; return; }
    if (shots == 6) { camOn = false; e.p.view = Player::View::Third; shots++; along = t; return; }
    if (shots == 7 && t > along + 1.0) { shoot("drag_chase"); shots++; return; }
    if (shots == 8) { e.p.view = Player::View::First; e.p.debugLookPitch(-1.05); shots++; along = t; return; }
    // (looking down, straight down, ahead, over the left and the right shoulder)
    static const double L[7][2] = {{-1.05, 0}, {-1.3, 0}, {-0.35, 0}, {-0.6, 1.1}, {-0.6, -1.1}, {0, 0}, {0.3, 0}};
    static const char* LN[7] = {"fpdown", "fpmost", "fp", "fpleft", "fpright", "fpahead", "fpup"};
    if (const int q = shots - 9; q >= 0 && q < 7) {
      e.p.debugLookPitch(L[q][0]); e.p.debugLookYaw(L[q][1]);
      if (t > along + 1.0 + 0.7 * q) { shoot(std::string("drag_") + LN[q]); shots++; }
      return;
    }
    if (shots >= 16) { e.drags.stop(); e.p.standInPlace(); e.p.view = Player::View::Third; next(); }
  }

  void around(Env& e, const std::string& name, int& k, int base) {   // the skier close by: front, back, both sides
    const dvec3 P = e.p.renderPos; const double h = e.p.heading;
    static const double A[4] = {0.45, PI - 0.45, PI / 2 + 0.25, -PI / 2 - 0.2};
    static const char* N[4] = {"front", "back", "right", "left"};
    const int i = k - base;
    camera(P + dvec3(std::sin(h + A[i]) * 2.3, 1.25, std::cos(h + A[i]) * 2.3), P + dvec3(0, 0.92, 0), 50);
    shoot("clothes_" + name + "_" + N[i]); k++;
  }
  std::function<void(int)> snowOn;   // (set by the game: 0 clean, 1 after a run, 2 after a run in powder and snowfall, 3 after a fall on the left)
  void clothes(Env& e, bool first) {
    dvec3 g(0), d(0, 0, 1);
    e.sfx.gunNear(dvec3(0, 0, -300), g, d);
    if (first) { hour = 11; wx = "clear"; shots = 0; e.p.view = Player::View::Third; e.p.hasSkis = true; e.p.setSkisOn(true); e.p.teleport(g.x + d.x * 14, g.z + d.z * 14, std::atan2(-d.z, d.x)); }
    e.p.vel = dvec3(0); e.p.parked = true;
    static const char* N[4] = {"clean", "run", "powder", "fall"};
    if (t < 0.6) return;
    const int c = shots / 4;
    if (c >= (snowOn ? 4 : 1)) { next(); return; }
    if (snowOn && shots % 4 == 0) snowOn(c);
    around(e, N[c], shots, c * 4);
  }

  // real crashes on the run, slow to fast: how you look when you are back on your feet
  void falls(Env& e, bool first) {
    static double stood = 0;
    static const struct { double v; FallState::Kind k; double spin; } C[6] = {{2.5, FallState::Kind::Slam, 0}, {9, FallState::Kind::Slam, 0}, {9, FallState::Kind::Tumble, 6}, {15, FallState::Kind::Tumble, 8}, {24, FallState::Kind::Roll, 10}, {24, FallState::Kind::Tumble, 9}};
    dvec3 g(0), d(0, 0, 1);
    e.sfx.gunNear(dvec3(0, 0, -300), g, d);
    if (first) { hour = 11; wx = "clear"; leg = 0; step = 0; }
    if (leg >= 6) { next(); return; }
    if (step == 0) {
      const CorridorHit h = e.world.corridorAt(g.x + d.x * 14, g.z + d.z * 14);
      double yaw = std::atan2(h.dx, h.dz);
      if (e.world.height(g.x + std::sin(yaw) * 20, g.z + std::cos(yaw) * 20) > e.world.height(g.x, g.z)) yaw += PI;
      e.p.view = Player::View::Third; e.p.hasSkis = true; e.p.skisBack(); e.p.setSkisOn(true); e.p.teleport(g.x + d.x * 14, g.z + d.z * 14, yaw);
      e.skier.rig.coat.clear(); camOn = false; step = 1; along = t; shots = 0;
    } else if (step == 1 && t > along + 0.4) {
      const dvec3 f(std::sin(e.p.heading), 0, std::cos(e.p.heading));
      const double dy = (e.world.height(e.p.pos.x + f.x * 2, e.p.pos.z + f.z * 2) - e.world.height(e.p.pos.x, e.p.pos.z)) / 2;
      e.p.vel = glm::normalize(dvec3(f.x, dy, f.z)) * C[leg].v;
      e.p.debugCrash(leg % 2 ? 1 : -1, C[leg].k, C[leg].spin);
      step = 2; along = t;
    } else if (step == 2 && e.p.mode != PlayerMode::Fall) { step = 3; stood = t; }
    else if (step == 3) {
      e.p.vel = dvec3(0); e.p.parked = true;
      if (t < stood + 0.7) return;
      if (shots == 0) {
        const SnowCoat& c = e.skier.rig.coat;
        std::string l; for (int b = 0; b < SnowCoat::NB; b++) l += " " + std::to_string(int(std::lround(c.clod[b] * 100)));
        SL_INFO("[snowtest] fall %d at %.0f km/h: %.1f s, skis off %d, rolled %.1f, dragged %.0f m, snow%s", leg, C[leg].v * 3.6, stood - along, int(e.p.skiOut[0]) + int(e.p.skiOut[1]), c.turned, c.far, l.c_str());
      }
      const dvec3 P = e.p.renderPos; const double h = e.p.heading;
      static const double A[3] = {0.45, PI - 0.45, -PI / 2 - 0.2};
      static const char* N[3] = {"front", "back", "side"};
      camera(P + dvec3(std::sin(h + A[shots]) * 2.3, 1.25, std::cos(h + A[shots]) * 2.3), P + dvec3(0, 0.92, 0), 50);
      shoot("fall" + std::to_string(leg) + "_" + N[shots]);
      if (++shots == 3) { leg++; step = 0; e.p.parked = false; }
    }
  }

  // your own trail and the day's tracks on the run, then it snows
  void tracks(Env& e, bool first) {
    dvec3 g(0), d(0, 0, 1);
    e.sfx.gunNear(dvec3(0, 0, -300), g, d);
    static double yaw = 0; static dvec3 a(0);
    if (first) {
      hour = 11; wx = "clear"; step = 0; shots = 0;
      const CorridorHit h = e.world.corridorAt(g.x + d.x * 14, g.z + d.z * 14);
      yaw = std::atan2(h.dx, h.dz);
      if (e.world.height(g.x + std::sin(yaw) * 20, g.z + std::cos(yaw) * 20) > e.world.height(g.x, g.z)) yaw += PI;
      a = dvec3(g.x + d.x * 14, 0, g.z + d.z * 14);
      e.p.view = Player::View::Third; e.p.hasSkis = true; e.p.setSkisOn(true); e.p.teleport(a.x, a.z, yaw);
    }
    const dvec3 f(std::sin(yaw), 0, std::cos(yaw)), s(f.z, 0, -f.x);
    if (step == 0) { moveY = 1; moveX = float(0.7 * std::sin(t * 2.2)); if (t > 7) { moveX = moveY = 0; e.p.setSkisOn(false); e.p.teleport(a.x + s.x * 2.5, a.z + s.z * 2.5, yaw); step = 1; along = t; } return; }
    if (step == 1) { moveY = 1; if (t > along + 5) { moveY = 0; e.p.teleport(a.x - f.x * 12, a.z - f.z * 12, yaw); step = 2; along = t; } return; }
    static const double AT[4] = {0.8, 25, 50, 90};
    const dvec3 eye = ground(e.world, a.x - f.x * 3.5 + s.x * 1.0, a.z - f.z * 3.5 + s.z * 1.0, 2.0), to = ground(e.world, a.x + f.x * 7 + s.x * 1.0, a.z + f.z * 7 + s.z * 1.0, 0.0);
    camera(eye, to, 60);
    if (shots >= 5) { next(); return; }
    if (shots == 4) { wx = "clear"; if (t > along + 90 + 1.0) { shoot("tracks_after"); shots++; } return; }
    if (shots > 0) wx = "heavy";
    if (t > along + AT[shots]) { shoot("tracks_" + std::to_string(int(AT[shots]))); shots++; }
  }

  void walk(Env& e, bool first) {
    // off the run in soft snow, then on the groomed run
    dvec3 g(0), d(0, 0, 1);
    e.sfx.gunNear(dvec3(0, 0, -300), g, d);
    const dvec3 n = glm::normalize(dvec3(d.x, 0, d.z));
    if (first) { hour = 11; wx = "clear"; leg = 0; step = 0; }
    if (leg >= 2) { next(); return; }
    static const char* N[2] = {"soft", "piste"};
    static dvec3 a(0); static double yaw = 0;
    if (step == 0) {
      // (away from the run / towards its middle)
      dvec3 q = g;
      const CorridorHit h0 = e.world.corridorAt(g.x, g.z);
      dvec2 out(h0.dz, -h0.dx);
      const CorridorHit h1 = e.world.corridorAt(g.x + out.x * 4, g.z + out.y * 4);
      if (h1.d < h0.d) out = -out;
      q += dvec3(out.x, 0, out.y) * (leg == 0 ? 9.0 : -14.0);
      yaw = std::atan2(n.x, n.z);
      double wx0 = 0, wz0 = 0, wy = 0;   // (SKI_LEGACY_WALKAT="x,z,yaw in degrees": another place for the soft snow)
      if (const char* at = std::getenv("SKI_LEGACY_WALKAT"); at && leg == 0 && std::sscanf(at, "%lf,%lf,%lf", &wx0, &wz0, &wy) == 3) { q = dvec3(wx0, 0, wz0); yaw = glm::radians(wy); }
      e.p.setSkisOn(false); e.p.view = Player::View::Third; e.p.teleport(q.x, q.z, yaw);
      e.p.debugCamYaw(0); a = e.p.pos; step = 1; shots = 0; camOn = false; moveY = 0.55f; along = t; return;
    }
    const double u = t - along;
    const dvec3 P = e.p.pos, way(P.x - a.x, 0, P.z - a.z), f = glm::length(way) > 0.3 ? glm::normalize(way) : dvec3(std::sin(yaw), 0, std::cos(yaw)), s(f.z, 0, -f.x);
    auto gp = [&](const dvec3& q, double up) { return ground(e.world, q.x, q.z, up); };
    if (shots < 4 && u > 1.9 + 0.13 * shots) { camera(gp(P + s * 1.7 + f * 0.35, 0.42), gp(P + f * 0.25, 0.22), 50); shoot(std::string("walk_") + N[leg] + "_step" + char('0' + shots)); shots++; return; }
    if (shots == 4 && u > 4.2) { moveY = 0; shots++; return; }
    if (shots == 5 && u > 4.6) { camera(gp(P - f * 0.6 + s * 0.7, 1.55), gp(P - f * 2.4, 0), 55); shoot(std::string("walk_") + N[leg] + "_trail"); shots++; return; }
    if (shots == 6) { camera(gp(P - f * 1.6 + s * 0.55, 0.62), gp(P - f * 2.0, 0), 50); shoot(std::string("walk_") + N[leg] + "_close"); shots++; return; }
    if (shots == 7) { camera(gp(P - f * 5.6 - s * 0.6, 0.8), gp(P - f * 2.0, 0.1), 45); shoot(std::string("walk_") + N[leg] + "_low"); shots++; return; }
    if (shots == 8) { camOn = false; e.p.view = Player::View::Third; shots++; along = t - 10; return; }
    if (shots == 9 && u > 10.6) { shoot(std::string("walk_") + N[leg] + "_chase"); shots++; return; }
    if (shots == 10) { leg++; step = 0; }
  }

  void puffs(Env& e, bool first) {
    // carving, a hockey stop, a landing, a fall: the spray from the side and behind
    dvec3 g(0), d(0, 0, 1);
    e.sfx.gunNear(dvec3(0, 0, -300), g, d);
    const dvec3 n = glm::normalize(dvec3(d.x, 0, d.z));
    if (first) { hour = 11; wx = "clear"; leg = 0; step = 0; }
    static const char* N[4] = {"carve", "stop", "fall", "night"};
    if (leg >= 4) { hour = 11; next(); return; }
    if (step == 0) {
      const dvec3 q = g + n * 60.0;
      e.p.hasSkis = true; e.p.setSkisOn(true); e.p.view = Player::View::Third; e.p.teleport(q.x, q.z, std::atan2(-n.x, -n.z)); e.p.release(15);
      hour = leg == 3 ? 20 : 11; step = 1; shots = 0; camOn = false; along = t; moveX = 0; return;
    }
    const double u = t - along;
    if (u < 0.5) { e.p.release(15); return; }
    if (leg == 0 || leg == 3) moveX = u < 1.5 ? 0.9f : -0.9f;
    if (leg == 1) { moveX = 0.6f; moveY = u > 0.7 ? -1.f : 0.f; }
    if (leg == 2 && step == 1) { e.p.debugCrash(1); step = 2; }
    const dvec3 P = e.p.pos, f(std::sin(e.p.heading), 0, std::cos(e.p.heading)), s(f.z, 0, -f.x);
    static const double T[5] = {0.95, 1.2, 1.45, 2.0, 2.4};
    if (shots < 5 && u > T[shots] - (leg == 2 ? 0.35 : 0.0)) {
      if (shots == 1) camera(P + s * 4.5 + f * 1.0 + dvec3(0, 1.0, 0), P + dvec3(0, 0.5, 0), 55);
      else if (shots == 2) camera(P - s * 4.0 - f * 2.5 + dvec3(0, 0.8, 0), P + dvec3(0, 0.4, 0), 55);
      else if (shots == 3) camera(P + f * 5.0 + s * 1.0 + dvec3(0, 0.9, 0), P + dvec3(0, 0.5, 0), 55);
      else camOn = false;
      shoot(std::string("puff_") + N[leg] + "_" + char('0' + shots)); shots++; return;
    }
    if (shots >= 5) { leg++; step = 0; moveX = moveY = 0; camOn = false; }
  }

  /// after the player's camera; true: this frame's picture is `png`
  bool frame(std::string& png) {
    holdNow = want.empty();
    if (want.empty()) return false;
    if (warm++ < 1) return false;
    png = want; want.clear();
    return true;
  }
};
} // namespace sl
