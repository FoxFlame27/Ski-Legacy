// (debug: SKI_LEGACY_DEBUG=hittest --autotest) skis straight into things all over the mountain, at four speeds: posts, masts
// and snow cannons, boxes, houses, nets, tree trunks, rocks, other skiers. What it must be: you never come out on the other
// side, you always feel it, and it sometimes throws you, the faster the more often.
#pragma once
#include "core/log.h"
#include "player/player.h"
#include "world/scenery.h"
#include "world/world.h"
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace sl {
struct HitTest {
  struct Goal { const char* kind; double x, z, r, h; int npc; double top; };
  std::vector<Goal> goals;
  struct Tally { std::string kind; int n[4] = {}, fell[4] = {}, felt[4] = {}, through[4] = {}, missed[4] = {}; };
  std::vector<Tally> tally;
  bool init = false, set = false, bumped = false, fell = false, touched = false, over = false;
  int at = -1, phase = 0, through = 0, jumped = 0;
  double high = 0;
  double t = 0, best = 0, side = 0;
  static constexpr double KMH[4] = {12, 25, 45, 80};
  using Npc = std::function<bool(int, dvec3&)>;

  static bool clear(const Scenery& s, const Collider* own, double x0, double z0, double x1, double z1) {
    for (int k = 0; k <= 24; k++) {
      const double u = k / 24.0, x = x0 + (x1 - x0) * u, z = z0 + (z1 - z0) * u;
      if (s.treeAt(x, z, 0.5, true) || s.rockAt(x, z, 0.5, 1.0)) return false;
      if (const std::vector<int>* q = s.collidersNear(x, z)) for (int i : *q) {
        const Collider& c = s.colliders()[size_t(i)];
        if (&c != own && std::hypot(c.x - x, c.z - z) < (c.r >= 0 ? c.r : std::hypot(c.hw, c.hd)) + 0.9) return false;
      }
    }
    return true;
  }
  void add(const Scenery& s, const World& w, const char* kind, const Collider* own, double x, double z, double r, double way, int each) {
    int have = 0;
    for (const Goal& g : goals) have += g.kind == kind;
    if (have >= each) return;
    for (int k = 0; k < 12; k++) {   // (from uphill, over open snow)
      const double h = way >= 0 ? way + (k % 2) * 3.14159265 : k * 3.14159265 / 6, d = r + 14;
      const double x0 = x - std::sin(h) * d, z0 = z - std::cos(h) * d, drop = w.height(x0, z0) - w.height(x, z);
      if (drop < -0.6 || drop > 2.6 || !clear(s, own, x0, z0, x - std::sin(h) * (r + 1.2), z - std::cos(h) * (r + 1.2))) continue;
      goals.push_back({kind, x, z, r, h, -1, own ? own->top : 1e30});
      return;
    }
  }
  void pick(const Scenery& s, const World& w, int npcs) {
    const auto& C = s.colliders();
    const size_t step = 37;   // (all over the map, not one corner of it)
    for (size_t o = 0; o < step; o++) for (size_t i = o; i < C.size(); i += step) {
      const Collider& c = C[i];
      if (std::hypot(c.x, c.z) < 300 || c.top < w.height(c.x, c.z) + 0.8) continue;
      if (c.soft) { if (c.r < 0) add(s, w, c.rail ? "road rail" : "net", &c, c.x, c.z, 0.15, (c.hw < c.hd ? 1.5707963 : 0) - c.rot, 12); }
      else if (c.r >= 0) add(s, w, c.r < 0.25 ? "post" : "mast, cannon", &c, c.x, c.z, c.r, -1, 12);
      else if (c.hw > 2.5 && c.hd > 2.5) add(s, w, "house", &c, c.x, c.z, std::hypot(c.hw, c.hd), -1, 8);
      else if (c.hw < 1.5 && c.hd < 1.5) add(s, w, "box", &c, c.x, c.z, std::hypot(c.hw, c.hd), -1, 8);
    }
    std::vector<Tree> T; std::vector<Rock> R;
    for (int64_t cx = -24; cx < 24; cx += 5) for (int64_t cz = -40; cz < 10; cz += 7) {
      T.clear(); R.clear();
      Scenery::cellTrees(w, cx, cz, T); Scenery::cellRocks(w, s.railBed, cx, cz, R);
      for (size_t k = 0; k < T.size() && k < 6; k++) if (T[k].type != 4) add(s, w, "tree trunk", nullptr, T[k].x, T[k].z, T[k].trunk, -1, 12);
      for (const Rock& k : R) if (k.r * 2 >= 2.6) add(s, w, "rock", nullptr, k.x, k.z, k.r, -1, 8);
    }
    for (int i = 0; i < npcs && i < 12; i++) goals.push_back({"other skier", 0, 0, 0.35, 0, i, 1e30});
  }
  /// one frame; true: all done
  bool frame(double dt, Player& p, const Scenery& s, World& w, int npcs, const Npc& npc) {
    if (!init) { init = true; p.steadyStraight = false; pick(s, w, npcs); SL_INFO("[hittest] %zu things to ski into", goals.size()); }
    const int total = int(goals.size()) * 4;
    if (at >= 0 && phase == 1) {
      const Goal& g = goals[size_t(at / 4)];
      const double v = KMH[at % 4] / 3.6;
      dvec3 q(g.x, 0, g.z);
      if (g.npc >= 0 && !npc(g.npc, q)) t = 9;
      t += dt;
      const double f = (p.pos.x - q.x) * std::sin(g.h) + (p.pos.z - q.z) * std::cos(g.h);   // (behind it: below 0)
      const double l = (p.pos.x - q.x) * std::cos(g.h) - (p.pos.z - q.z) * std::sin(g.h);
      const double d = std::hypot(p.pos.x - q.x, p.pos.z - q.z);
      for (const PlayerEvent& e : p.events) bumped = bumped || e.type == PlayerEvent::Type::Bump;
      if (set && std::hypot(p.vel.x, p.vel.z) < v * 0.6) bumped = true;   // (the game has read this frame's events by now)
      fell = fell || p.mode == PlayerMode::Fall;
      if (std::fabs(f) < g.r + 0.6) { high = std::max(high, p.pos.y - w.meshHeight(p.pos.x, p.pos.z)); over = over || (g.top < 1e29 ? p.pos.y > g.top : high > 2.5); }   // (flown over it)
      if (!bumped && !fell) {   // (held on course until it happens)
        double h = g.h;
        if (g.npc >= 0) h = std::atan2(q.x - p.pos.x, q.z - p.pos.z);
        set = true;
        p.vel = dvec3(std::sin(h) * v, p.vel.y, std::cos(h) * v); p.heading = h; p.parked = false;
        if (g.npc < 0 && f > g.r + 0.8 && std::fabs(l) < g.r + 0.3 && t < 9) { touched = true; t = 9; if (over) jumped++; else { through++; tally_(g.kind).through[at % 4]++; } }
      } else if (best == 0) { best = d; side = t; }
      if (t >= 9 || (side > 0 && t > side + 0.5) || t > (g.r + 16) / v + 1.5) {
        Tally& T = tally_(g.kind);
        T.n[at % 4]++; T.fell[at % 4] += fell; T.felt[at % 4] += bumped || fell; T.missed[at % 4] += !bumped && !fell && !touched;
        if (!bumped && !fell) SL_INFO("[hittest] %s at (%.1f, %.1f) r %.2f, %.0f km/h: %s, %.1f past it, %.1f beside", g.kind, q.x, q.z, g.r, KMH[at % 4], over ? "flew over it" : touched ? "THROUGH" : "nothing", f, l);
        phase = 0;
      }
      return false;
    }
    at++;
    if (at >= total) {
      for (const Tally& T : tally) for (int k = 0; k < 4; k++) if (T.n[k])
        SL_INFO("[hittest] %-13s %3.0f km/h: %2d tries, felt %2d, fell %2d, through %d, nothing %d", T.kind.c_str(), KMH[k], T.n[k], T.felt[k], T.fell[k], T.through[k], T.missed[k]);
      SL_INFO("[hittest] %d tries, %d went through, %d flew over -> %s", total, through, jumped, through ? "FAIL" : "PASS");
      p.steadyStraight = true;
      return true;
    }
    const Goal& g = goals[size_t(at / 4)];
    dvec3 q(g.x, 0, g.z);
    if (g.npc >= 0 && !npc(g.npc, q)) return false;
    const double back = std::min(g.r + 13, g.r + 2 + KMH[at % 4] / 3.6 * 0.45);
    p.hasSkis = true; p.setSkisOn(true); p.teleport(q.x - std::sin(g.h) * back, q.z - std::cos(g.h) * back, g.h);
    p.view = Player::View::Third; p.parked = false;
    t = 0; best = side = 0; bumped = fell = touched = set = over = false; high = 0; phase = 1;
    return false;
  }
private:
  Tally& tally_(const char* k) { for (Tally& T : tally) if (T.kind == k) return T; tally.push_back({}); tally.back().kind = k; return tally.back(); }
};
}  // namespace sl
