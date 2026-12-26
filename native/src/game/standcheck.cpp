#include "game/standcheck.h"
#include "core/log.h"
#include "player/player.h"
#include "world/resort.h"
#include "world/scenery.h"
#include "world/solid_map.h"
#include "world/terrain.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace sl {
namespace {
/// the drawn triangles round a place, upright ones only, for measuring how near a body's middle comes to them
struct Drawn {
  struct T { dvec3 a, b, c; };
  std::vector<T> t;
  explicit Drawn(const T& one) : t{one} {}
  Drawn(const Resort& resort, const dvec2& lo, const dvec2& hi) {
    resort.solidSources(lo, hi).feed([&](const dvec3& a, const dvec3& b, const dvec3& c, bool) {
      if (std::max({a.x, b.x, c.x}) < lo.x || std::min({a.x, b.x, c.x}) > hi.x || std::max({a.z, b.z, c.z}) < lo.y || std::min({a.z, b.z, c.z}) > hi.y) return;
      const dvec3 n = glm::cross(b - a, c - a);
      const double A = glm::length(n);
      if (A < 1e-7 || std::fabs(n.y) / A > 0.75) return;
      t.push_back({a, b, c});
    });
  }
  /// metres from (x, z) to the nearest upright face at some height 0.55 .. 1.55 m over the feet
  double dist(double x, double z, double feet) const {
    double best = 9;
    for (const T& k : t) {
      if (std::min({k.a.x, k.b.x, k.c.x}) > x + 0.6 || std::max({k.a.x, k.b.x, k.c.x}) < x - 0.6 || std::min({k.a.z, k.b.z, k.c.z}) > z + 0.6 || std::max({k.a.z, k.b.z, k.c.z}) < z - 0.6) continue;
      const double lo = std::min({k.a.y, k.b.y, k.c.y}), hi = std::max({k.a.y, k.b.y, k.c.y});
      if (hi < feet + 0.55 || lo > feet + 1.55) continue;
      for (double h = 0.55; h <= 1.551; h += 0.1) {
        const double y = feet + h;
        dvec2 q[3]; int m = 0;
        const dvec3* v[3] = {&k.a, &k.b, &k.c};
        for (int e = 0; e < 3 && m < 2; e++) {
          const dvec3 &p = *v[e], &r = *v[(e + 1) % 3];
          if ((p.y <= y) == (r.y <= y)) continue;
          const double s = (y - p.y) / (r.y - p.y);
          q[m++] = {p.x + (r.x - p.x) * s, p.z + (r.z - p.z) * s};
        }
        if (m < 2) continue;
        const dvec2 d = q[1] - q[0], w = dvec2(x, z) - q[0];
        const double u = std::clamp(glm::dot(w, d) / std::max(1e-12, glm::dot(d, d)), 0.0, 1.0);
        best = std::min(best, glm::length(w - d * u));
      }
    }
    return best;
  }
};
}

void runStandCheck(World& world, Terrain& terrain, Resort& resort, Scenery& scenery, const Transport& transport, SolidMap& solids, Player& player, const std::vector<ReachSpot>& spots) {
  const char* part = std::getenv("SKI_LEGACY_STANDPART");   // (walls / ground: the two halves run side by side)
  if (!part || std::strcmp(part, "ground") == 0) {
    struct Spot { std::string what; double x, z, r; };
    std::vector<Spot> spots;
    for (double x = -180; x <= 180; x += 60) for (double z = -180; z <= 180; z += 60) spots.push_back({"village", x, z, 30});
    for (size_t i = 0; i < transport.roads.size(); i++) {
      double next = 150;
      const Road& r = transport.roads[i];
      for (size_t k = 0; k < r.X.size(); k++) if (double(r.S[k]) >= next) { next += 900; spots.push_back({"road " + std::to_string(i), r.X[k], r.Z[k], 14}); }
    }
    double run = 1e9;
    for (const CorridorSeg& s : world.corridors()) { run += std::hypot(s.bx - s.ax, s.bz - s.az); if (run > 1100) { run = 0; spots.push_back({s.kind == CorridorKind::Lift ? "lift" : "run", s.ax, s.az, 22}); } }
    const char* only = std::getenv("SKI_LEGACY_STANDAT");   // (x,z,r;x,z,r: only these, every bad point said)
    if (only) {
      spots.clear();
      for (const char* q = only; q && *q;) { Spot s{"spot", 0, 0, 14}; if (std::sscanf(q, "%lf,%lf,%lf", &s.x, &s.z, &s.r) >= 2) spots.push_back(s); q = std::strchr(q, ';'); if (q) q++; }
    }
    size_t n = 0, sunk = 0, up = 0, brink = 0; double worst = 0, high = 0;
    for (const Spot& s : spots) {
      terrain.finish(dvec3(s.x, world.height(s.x, s.z) + 2, s.z));
      size_t bad = 0, over = 0; double w = 0, h = 0; dvec2 at{0}, atH{0};
      for (double x = s.x - s.r; x < s.x + s.r; x += 1.5) for (double z = s.z - s.r; z < s.z + s.r; z += 1.5) {
        const double d = terrain.drawnHeight(x, z);
        if (std::isnan(d)) continue;
        const double stand = world.groundHeight(x, z, d + 0.3), bank = world.bankOver ? world.bankOver(x, z) : 0;
        n++;
        // (the brink over a tunnel's mouth, a road less than 1.9 m under the slope: a car's ground, see roadSurface)
        if (d - stand > 0.05 && d - stand < 1.9 && world.roadSurface && !std::isnan(world.roadSurface(x, z, d, d - 0.7))) { brink++; continue; }
        if (d - stand > 0.05) { bad++; if (d - stand > w) { w = d - stand; at = {x, z}; } }
        if (only && (d - stand > 0.05 || stand - bank - d > 0.30))
          SL_INFO("[standcheck]   (%.1f, %.1f): drawn %.2f, feet %.2f (bank %.2f), 2 m ground %.2f, exact %.2f, yard %.2f, road %.2f", x, z, d, stand, bank, world.meshHeight(x, z), world.height(x, z),
                  world.village().yardFloor(x, z, world.meshHeight(x, z)), world.roadSurface ? world.roadSurface(x, z, world.meshHeight(x, z), d + 0.3) : std::nan(""));
        if (world.floorOver) if (const double fl = world.floorOver(x, z, stand + 0.3); !std::isnan(fl) && std::fabs(fl - stand) < 0.12) continue;   // (steps, a platform: drawn, and stood on)
        if (stand - bank - d > 0.30) { over++; if (stand - bank - d > h) { h = stand - bank - d; atH = {x, z}; } }
      }
      sunk += bad; up += over; worst = std::max(worst, w); high = std::max(high, h);
      if (bad > 0 || over > 0) SL_INFO("[standcheck] %s round (%.0f, %.0f): sunk at %zu points (worst %.2f m at %.1f, %.1f), above the drawn ground at %zu (%.2f m at %.1f, %.1f)", s.what.c_str(), s.x, s.z, bad, w, at.x, at.y, over, h, atH.x, atH.y);
    }
    SL_INFO("[standcheck] ground: %zu places, %zu points: sunk at %zu (worst %.2f m), hovering at %zu (%.2f m), %zu on a road's brink -> %s", spots.size(), n, sunk, worst, up, high, brink, sunk == 0 ? "PASS" : "FAIL");
  }
  if (!part || std::strcmp(part, "jump") == 0) {
    // far jumps one after the other, one ordinary frame's update each: the ground at the feet must be the walked one at once
    size_t n = 0, sunk = 0; double worst = 0, ms = 0, slow = 0;
    std::vector<dvec2> at{{4, 34}, {2066, 1725}, {-38, 45}, {1188, -314}, {4, 34}, {-2145, -287}, {60, 60}, {3054, -3589}, {10, -60}};
    for (size_t i = 0; i < transport.roads.size(); i += 5) { const Road& r = transport.roads[i]; at.push_back({r.X[r.X.size() / 2], r.Z[r.Z.size() / 2]}); at.push_back({4, 34}); }
    for (const dvec2& p : at) {
      const auto t0 = std::chrono::steady_clock::now();
      terrain.update(dvec3(p.x, world.height(p.x, p.y) + 2, p.y));
      const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      ms += took; slow = std::max(slow, took);
      for (double x = p.x - 20; x < p.x + 20; x += 2) for (double z = p.y - 20; z < p.y + 20; z += 2) {
        const double d = terrain.drawnHeight(x, z), off = std::isnan(d) ? 9 : d - world.groundHeight(x, z, d + 0.3);
        n++;
        if (off > 0.05) { sunk++; worst = std::max(worst, off); }
      }
    }
    SL_INFO("[standcheck] jumps: %zu, %zu points: sunk at %zu (worst %.2f m); %.0f ms each, the slowest %.0f -> %s", at.size(), n, sunk, worst, ms / double(at.size()), slow, sunk * 1000 < n ? "PASS" : "FAIL");
  }
  if (!part || std::strcmp(part, "walls") == 0) resort.standCheck(scenery.colliders(), [&](double x, double z, double y) { return world.groundHeight(x, z, y); });
  if (!part || std::strcmp(part, "walk") == 0) {
    // a walker sent against every building of the village and one of each kind of thing, from eight sides
    struct Aim { std::string what; double x, z, reach; };
    std::vector<Aim> aims;
    for (const VillageBuilding& b : world.village().buildings()) aims.push_back({b.id + " (" + b.name + ")", b.x, b.z, std::hypot(b.w, b.d) / 2});
    for (const Resort::Thing& t : resort.oneOfEach()) aims.push_back({t.what, t.x, t.z, t.r});
    if (const char* only = std::getenv("SKI_LEGACY_STANDONLY")) aims.erase(std::remove_if(aims.begin(), aims.end(), [&](const Aim& a) { return !std::strstr(only, a.what.substr(0, a.what.find(' ')).c_str()); }), aims.end());
    size_t runs = 0, bad = 0; double worst = 9; size_t badAims = 0;
    if (std::getenv("SKI_LEGACY_NOSOLIDS")) player.solids = nullptr;   // (how it was with the collider boxes alone)
    PlayerControls c;
    c.moveY = 1;
    const double DT = 1.0 / 60;
    for (const Aim& a : aims) {
      const Drawn drawn(resort, {a.x - a.reach - 8, a.z - a.reach - 8}, {a.x + a.reach + 8, a.z + a.reach + 8});
      if (drawn.t.empty()) continue;
      double w = 9; dvec3 at{0}; size_t hits = 0;
      for (int k = 0; k < 8; k++) {
        const double yaw = k * PI / 4 + 0.13;
        double sx = 0, sz = 0;
        bool free = false;
        for (const double far : {2.5, 1.2, 4.0, 0.4, 6.0}) {   // (a start that stands in nothing else)
          sx = a.x + std::sin(yaw) * (a.reach + far); sz = a.z + std::cos(yaw) * (a.reach + far);
          solids.finish(dvec3(sx, 0, sz));
          if ((free = solids.dist(sx, sz, world.standHeight(sx, sz)) > 0.55 && player.inBoxes(sx, sz, world.standHeight(sx, sz)) <= 0)) break;
        }
        if (!free) continue;
        player.skisOn = false; player.mode = PlayerMode::Walk;
        player.teleport(sx, sz, yaw + PI);
        if (drawn.dist(player.pos.x, player.pos.z, player.pos.y) < 0.5) continue;
        runs++;
        player.debugCamYaw(yaw);   // (straight at it; then sliding along what stops it)
        const int N = int((a.reach * 2 + 3) / 1.5 / DT);
        dvec3 was = player.pos;
        for (int i = 0; i < std::min(N, 900); i++) {
          if (i % 30 == 0) solids.update(player.pos);
          if (i % 6 == 0) was = player.pos;
          player.fixedUpdate(DT, c);
          if (i % 6) continue;
          const double d = drawn.dist(player.pos.x, player.pos.z, player.pos.y);
          if (d < w) { w = d; at = player.pos; }
          if (d < 0.20) {
            hits++;
            // (which face it is, and what the walls' map knows of it)
            const Drawn::T* near = nullptr; double nd = 9;
            for (const Drawn::T& k : drawn.t) { Drawn one(k); const double q = one.dist(player.pos.x, player.pos.z, player.pos.y); if (q < nd) { nd = q; near = &k; } }
            if (near) SL_INFO("[standcheck]   side %d, step %d: face (%.2f %.2f %.2f) (%.2f %.2f %.2f) (%.2f %.2f %.2f), feet %.2f, ground %.2f, in the walls' map %.2f m off, over any height %.2f", k, i,
                              near->a.x, near->a.y, near->a.z, near->b.x, near->b.y, near->b.z, near->c.x, near->c.y, near->c.z, player.pos.y, world.height(player.pos.x, player.pos.z),
                              solids.dist(player.pos.x, player.pos.z, player.pos.y), solids.dist(player.pos.x, player.pos.z, player.pos.y + 0.4));
            if (const std::vector<int>* cell = scenery.collidersNear(player.pos.x, player.pos.z)) for (int ci : *cell) {
              const Collider& o = scenery.colliders()[size_t(ci)];
              const double ox = player.pos.x - o.x, oz = player.pos.z - o.z, cs = std::cos(o.rot), sn = std::sin(o.rot);
              const double q = o.r >= 0 ? std::hypot(ox, oz) - o.r : std::max(std::fabs(ox * cs + oz * sn) - o.hw, std::fabs(-ox * sn + oz * cs) - o.hd);
              if (q < 1) SL_INFO("[standcheck]     box %d: %.2f m off, at (%.2f, %.2f) r %.2f half %.2f x %.2f turned %.3f top %.2f", ci, q, o.x, o.z, o.r, o.hw, o.hd, o.rot, o.top);
            }
            SL_INFO("[standcheck]     from (%.2f, %.2f), start (%.2f, %.2f)", was.x, was.z, sx, sz);
            break;
          }
        }
      }
      worst = std::min(worst, w);
      if (hits) { bad += hits; badAims++; SL_INFO("[standcheck] walker in the wall of %s: %zu of 8 sides, body's middle %.2f m from it at (%.2f, %.2f, %.2f)", a.what.c_str(), hits, w, at.x, at.y, at.z); }
    }
    SL_INFO("[standcheck] walker: %zu things, %zu walks: body inside a wall in %zu walks at %zu things (nearest %.2f m) -> %s", aims.size(), runs, bad, badAims, worst, bad == 0 ? "PASS" : "FAIL");
  }
  if (!part || std::strcmp(part, "reach") == 0) {
    // every door, lift and stop: free ground within its reach that joins up with free ground 22 m away
    size_t lost = 0;
    for (const ReachSpot& s : spots) {
      constexpr double C = 0.25, H = 30;
      constexpr int M = int(2 * H / C);
      solids.finish(dvec3(s.x, 0, s.z));
      std::vector<float> feet(size_t(M) * M, 0);
      std::vector<char> seen(size_t(M) * M, 0);
      auto pos = [&](int i, int j) { return dvec2(s.x - H + (i + 0.5) * C, s.z - H + (j + 0.5) * C); };
      auto open = [&](double x, double z, double y) {
        if (solids.dist(x, z, y) < 0.35) return false;
        const std::vector<int>* cell = scenery.collidersNear(x, z);
        if (cell) for (int i : *cell) {
          const Collider& k = scenery.colliders()[size_t(i)];
          if (k.top < 1e29 && y > k.top) continue;
          const double dx = x - k.x, dz = z - k.z;
          if (k.r >= 0) { if (std::hypot(dx, dz) < k.r + 0.33) return false; continue; }
          const double cs = std::cos(k.rot), sn = std::sin(k.rot);
          if (std::fabs(dx * cs + dz * sn) < k.hw + 0.33 && std::fabs(-dx * sn + dz * cs) < k.hd + 0.33) return false;
        }
        return true;
      };
      std::vector<std::pair<int, int>> q;
      bool out = false; double far = 0; size_t start = 0;
      const int R = int(std::ceil(s.r / C));
      auto flood = [&]() {
      q.clear(); std::fill(seen.begin(), seen.end(), char(0)); out = false; far = 0;
      for (int j = M / 2 - R; j <= M / 2 + R; j++) for (int i = M / 2 - R; i <= M / 2 + R; i++) {
        const dvec2 p = pos(i, j);
        if (std::hypot(p.x - s.x, p.y - s.z) > s.r) continue;
        const double y = world.standHeight(p.x, p.y);
        if (open(p.x, p.y, y)) { seen[size_t(j) * M + i] = 1; feet[size_t(j) * M + i] = float(y); q.push_back({i, j}); }
      }
      start = q.size();
      for (size_t n = 0; n < q.size() && !out; n++) {
        const auto [i, j] = q[n];
        const dvec2 p = pos(i, j);
        far = std::max(far, std::hypot(p.x - s.x, p.y - s.z));
        if (far > 22) out = true;
        static const int D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (auto& d : D) {
          const int a = i + d[0], b = j + d[1];
          if (a < 0 || b < 0 || a >= M || b >= M || seen[size_t(b) * M + a]) continue;
          const dvec2 t = pos(a, b);
          const double y0 = feet[size_t(j) * M + i], y = world.standHeight(t.x, t.y, y0);
          if (y - y0 > 0.6 || !open(t.x, t.y, y)) continue;
          seen[size_t(b) * M + a] = 1; feet[size_t(b) * M + a] = float(y); q.push_back({a, b});
        }
      }
      };
      flood();
      bool before = false;   // (was it like that with the collider boxes alone?)
      if (!out) { solids.on = false; flood(); before = !out; solids.on = true; flood(); }
      if (!out && std::getenv("SKI_LEGACY_REACHMAP")) {   // (a plan of it: . walked, # a collider box, w a drawn wall, blank not got to)
        for (int j = 0; j < M; j += 2) {
          std::string row;
          for (int i = 0; i < M; i += 2) {
            const dvec2 p = pos(i, j);
            const double y = world.standHeight(p.x, p.y, world.standHeight(s.x, s.z) + 0.4);
            row += seen[size_t(j) * M + i] ? '.' : solids.dist(p.x, p.y, y) < 0.35 ? 'w' : !open(p.x, p.y, y) ? '#' : ' ';
          }
          SL_INFO("[reachmap] %s", row.c_str());
        }
      }
      if (!out) { lost++; SL_INFO("[standcheck] not in reach: %s at (%.1f, %.1f) r %.1f: %zu free spots there, the way out ends after %.1f m%s", s.name.c_str(), s.x, s.z, s.r, start, far, before ? " (with the collider boxes alone as well)" : ""); }
    }
    SL_INFO("[standcheck] reach: %zu doors, lifts and stops, %zu cut off -> %s", spots.size(), lost, lost == 0 ? "PASS" : "FAIL");
  }
}
} // namespace sl
