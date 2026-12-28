// (debug: SKI_LEGACY_DEBUG=peaktest --autotest --png o.png) every big summit of the map, however far out: the skier stood
// just under it, skiing down in turns. What must hold on each: the skis run on the snow as it is drawn, the way goes on
// down, nothing stops or swallows you. SKI_LEGACY_PEAKS="x,z;..." instead of the summits found; SKI_LEGACY_PEAKN=how many.
#pragma once
#include "core/log.h"
#include "player/player.h"
#include "world/terrain.h"
#include "world/world.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace sl {
struct PeakTest {
  struct Peak { double x, z, y, h; };
  std::vector<Peak> peaks;
  int at = -1, bad = 0, falls = 0, pic = 0, pushes = 0;
  double t = 0, sink = 0, hover = 0, slow = 0, way = 0, air = 0, top = 0, still = 0;
  bool init = false, down = false;
  dvec3 last{0};
  void find(World& world) {
    if (const char* e = std::getenv("SKI_LEGACY_PEAKS")) {
      Peak p{}; int used = 0;
      while (std::sscanf(e, "%lf,%lf%n", &p.x, &p.z, &used) == 2) { p.y = world.height(p.x, p.z); peaks.push_back(p); e += used; if (*e != ';') break; e++; }
    } else {
      const int n = 235; const double c = 128, x0 = -c * (n / 2);
      std::vector<Peak> all;
      for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) all.push_back({x0 + i * c, x0 + j * c, world.height(x0 + i * c, x0 + j * c, 32), 0});
      std::sort(all.begin(), all.end(), [](const Peak& a, const Peak& b) { return a.y > b.y; });
      const size_t want = std::getenv("SKI_LEGACY_PEAKN") ? size_t(std::atoi(std::getenv("SKI_LEGACY_PEAKN"))) : 24;
      for (const Peak& p : all) {
        if (peaks.size() >= want || p.y < 700) break;
        bool near = false;
        for (const Peak& q : peaks) near = near || std::hypot(p.x - q.x, p.z - q.z) < 3000;
        if (!near) peaks.push_back(p);
      }
    }
    for (Peak& p : peaks) {   // (up to its very top)
      for (double step = 64; step > 3; step *= 0.5)
        for (bool on = true; on;) {
          on = false;
          for (int k = 0; k < 8; k++) {
            const double x = p.x + std::sin(k * PI / 4) * step, z = p.z + std::cos(k * PI / 4) * step, y = world.height(x, z);
            if (y > p.y + 0.2) { p.x = x; p.z = z; p.y = y; on = true; }
          }
        }
    }
    for (Peak& p : peaks) {   // (the gentlest way down that keeps going down)
      double best = 1e9;
      for (int k = 0; k < 32; k++) {
        const double a = k * PI / 16; double worst = 0, y = world.height(p.x, p.z), y0 = y;
        for (int s = 1; s <= 30; s++) { const double q = world.height(p.x + std::sin(a) * s * 20, p.z + std::cos(a) * s * 20), g = (y - q) / 20; worst = std::max(worst, std::max(g - 0.45, (0.12 - g) * 3)); y = q; }
        if (y0 - y < 120) worst += 5;
        if (worst < best) { best = worst; p.h = a; }
      }
    }
  }
  bool frame(double dt, Player& p, World& world, const Terrain& terrain, float& steer, std::string& png) {
    if (!init) { init = true; find(world); SL_INFO("[peaktest] %zu summits", peaks.size()); }
    if (at < 0 || t > 16) {
      if (at >= 0) {
        const double drop = top - p.pos.y;
        const bool ok = drop > 25 && way > 80 && sink < 0.30 && hover < 0.45 && slow < 6;
        if (!ok) bad++;
        SL_INFO("[peaktest] %d (%.0f, %.0f) %.0f m: skied %.0f m, %.0f m down, %d falls, %.1f s in the air, deepest %.2f, highest %.2f over the drawn snow, still for %.1f s, pushed off %d times -> %s", at, peaks[size_t(at)].x, peaks[size_t(at)].z,
                peaks[size_t(at)].y, way, drop, falls, air, sink, hover, slow, pushes, ok ? "ok" : "BAD");
      }
      if (++at >= int(peaks.size())) { SL_INFO("[peaktest] %zu summits, %d bad -> %s", peaks.size(), bad, bad ? "FAIL" : "PASS"); return true; }
      const Peak& q = peaks[size_t(at)];
      p.hasSkis = true; p.setSkisOn(true); p.teleport(q.x + std::sin(q.h) * 40, q.z + std::cos(q.h) * 40, q.h);
      p.view = Player::View::Third; p.parked = false; p.vel = dvec3(std::sin(q.h), 0, std::cos(q.h)) * 5.0;
      t = sink = hover = slow = way = air = 0; falls = 0; pic = 0; pushes = 0; still = 0; down = false; last = p.pos; top = p.pos.y; steer = 0;
      return false;
    }
    t += dt;
    steer = float(std::sin(t * 1.5) * 0.75);
    way += std::hypot(p.pos.x - last.x, p.pos.z - last.z); last = p.pos;
    if (p.mode == PlayerMode::Fall) { if (!down) falls++; down = true; }
    else {
      down = false;
      if (p.air) air += dt;
      else if (t > 1) { const double g = p.pos.y - terrain.drawnHeight(p.pos.x, p.pos.z); sink = std::max(sink, -g); hover = std::max(hover, g); }
      if (p.speed() < 0.6) { slow += dt; still += dt; } else still = 0;
      if (still > 1.2 && !p.air) {   // (standing: turned down the slope and pushed off, as anybody would)
        const double d = 4, gx = world.groundHeight(p.pos.x - d, p.pos.z) - world.groundHeight(p.pos.x + d, p.pos.z), gz = world.groundHeight(p.pos.x, p.pos.z - d) - world.groundHeight(p.pos.x, p.pos.z + d);
        p.heading = std::atan2(gx, gz); p.vel = dvec3(std::sin(p.heading), 0, std::cos(p.heading)) * 4.0; still = 0; pushes++;
      }
    }
    if (png.empty() && pic < 2 && t > (pic ? 9.0 : 3.5)) { char b[40]; std::snprintf(b, sizeof b, "%02d_%d", at, pic++); png = b; }
    return false;
  }
};
} // namespace sl
