// SKI_LEGACY_DEBUG=shovetest: cars without a driver, sliding into the guard rails of the whole map (Jan 2 2027, the user: "whne you
// bump into a car it goes through the guardrails"): every `SKI_LEGACY_SHOVE`th section, four speeds and three angles at it, half of
// them spinning. How many get through (their middle past the rail's line), how far the others push it.
#pragma once
#include "core/log.h"
#include "game/drive.h"
#include "world/transport.h"
#include "world/world.h"
#include <cmath>
#include <cstdlib>
#include <string>

namespace sl {
inline void shoveTest(Drive& drive, Transport& t, World& w) {
  const size_t every = std::getenv("SKI_LEGACY_SHOVE") ? size_t(std::max(1, std::atoi(std::getenv("SKI_LEGACY_SHOVE")))) : 7;
  int n = 0, thru = 0, lost = 0, told = 0, behind = 0, jumped = 0;
  // (a start with another section of rail between it and this one stands behind the rail already: no car comes from there)
  auto crosses = [&](size_t me, double x0, double z0, double x1, double z1) {
    for (size_t j = 0; j < t.rails.size(); j++) {
      const Guardrail& q = t.rails[j];
      if (j == me || std::fabs(q.ax - x0) > 30 || std::fabs(q.az - z0) > 30) continue;
      const double rx = x1 - x0, rz = z1 - z0, sx = q.bx - q.ax, sz = q.bz - q.az, D = rx * sz - rz * sx;
      if (std::fabs(D) < 1e-9) continue;
      const double k = ((q.ax - x0) * sz - (q.az - z0) * sx) / D, m = ((q.ax - x0) * rz - (q.az - z0) * rx) / D;
      if (k > 0 && k < 1 && m >= 0 && m <= 1) return true;
    }
    return false;
  };
  double most = 0, left = 0;
  // SKI_LEGACY_SHOVEONE=<rail>: only this one, with the rails round it and each car's way
  const std::string one = std::getenv("SKI_LEGACY_SHOVEONE") ? std::getenv("SKI_LEGACY_SHOVEONE") : "";
  for (size_t i = one.empty() ? 3 : size_t(std::atoi(one.c_str())); i + 3 < t.rails.size(); i += one.empty() ? every : t.rails.size()) {
    const Guardrail g = t.rails[i];
    if (!one.empty()) for (size_t j = 0; j < t.rails.size(); j++) {
      const Guardrail& q = t.rails[j];
      if (std::hypot(q.ax - g.ax, q.az - g.az) < 16) SL_INFO("[shovetest] rail %zu (%.2f, %.2f) to (%.2f, %.2f), section %d", j, q.ax, q.az, q.bx, q.bz, q.seg);
    }
    const double ex = g.bx - g.ax, ez = g.bz - g.az, l = std::hypot(ex, ez);
    if (l < 1 || g.offUntil > 0) continue;
    for (int k = 0; k < 12; k++) {
      const double v = (k % 4 == 0 ? 50 : k % 4 == 1 ? 90 : k % 4 == 2 ? 130 : 170) / 3.6, a = (k / 4 == 0 ? 12 : k / 4 == 1 ? 35 : 80) * PI / 180;
      // (from the road's side: the side its neighbour across the road is not on)
      const double ux = ex / l, uz = ez / l, mx = (g.ax + g.bx) / 2, mz = (g.az + g.bz) / 2;
      for (double side : {1.0, -1.0}) {
        const double ox = -uz * side, oz = ux * side;   // (o: at the rail)
        const double y = w.groundHeight(mx, mz, 1e30), y0 = w.groundHeight(mx - ox * 3, mz - oz * 3, 1e30);
        if (std::fabs(y - y0) > 0.45) continue;   // (the slope behind it)
        const double dx = ux * std::cos(a) + ox * std::sin(a), dz = uz * std::cos(a) + oz * std::sin(a), run = 2.1 / std::sin(a) + 0.2;
        if (run > 12) continue;
        Sliding b;
        const double sx0 = mx - dx * run, sz0 = mz - dz * run;
        b.x = mx - dx * run; b.z = mz - dz * run; b.y = y0; b.yaw = k % 2 ? std::atan2(dx, dz) : std::atan2(dx, dz) + 1.2; b.vx = dx * v; b.vz = dz * v; b.w = k % 2 ? 0 : 2.5;
        double past = -1e9;
        const double t0 = 1000.0 * (n + 1);   // (every time a rail that has sprung back long ago)
        bool free = true;
        dvec2 cut(0); double cutV = 0;   // (where its middle went over the line)
        for (int s = 0; s < 90; s++) {
          const double ox0 = b.x, oz0 = b.z;
          if (!one.empty() && s % 3 == 0) SL_INFO("[shovetest]   %2d: %.2f along, %.2f past, %.0f km/h", s, (b.x - g.ax) * ux + (b.z - g.az) * uz, (b.x - mx) * ox + (b.z - mz) * oz, std::hypot(b.vx, b.vz) * 3.6);
          drive.slide(b, 1 / 60.0, t0 + s / 60.0);
          b.vx *= 0.985; b.vz *= 0.985; b.w *= 0.98;
          const double along = (b.x - g.ax) * ux + (b.z - g.az) * uz;
          const double off = (b.x - mx) * ox + (b.z - mz) * oz;
          if (along > -0.5 && along < l + 0.5) { if (off > 0 && past <= 0) { cut = dvec2(along, off); cutV = std::hypot(b.vx, b.vz); } past = std::max(past, off); }
          if (std::hypot(b.x - ox0, b.z - oz0) > v / 30 + 0.8) free = false;   // (thrown about)
        }
        n++;
        drive.bend.clear();
        if ((past > 0.35 || !free || past < -5) && (crosses(i, sx0, sz0, mx - dx * 0.3, mz - dz * 0.3) || crosses(i, sx0 - ox * 1.1, sz0 - oz * 1.1, sx0 + ox * 1.1, sz0 + oz * 1.1))) { behind++; continue; }
        if (past < -5) { lost++; continue; }
        jumped += !free;
        most = std::max(most, past); left = std::max(left, std::hypot(b.vx, b.vz));
        if (past > 0.35 || !free) {
          thru += past > 0.35;
          // (how far from each of its ends the next rail begins: 0: joined on; far: the rail ends here, and a car may come round its end)
          double gap[2] = {99, 99};
          for (size_t j = 0; j < t.rails.size(); j++) if (j != i) {
            const Guardrail& q = t.rails[j];
            for (int e = 0; e < 2; e++) {
              const double px = e ? g.bx : g.ax, pz = e ? g.bz : g.az, qx = q.bx - q.ax, qz = q.bz - q.az;
              const double f = clamp(((px - q.ax) * qx + (pz - q.az) * qz) / std::max(1e-9, qx * qx + qz * qz), 0.0, 1.0);
              gap[e] = std::min(gap[e], std::hypot(q.ax + qx * f - px, q.az + qz * f - pz));
            }
          }
          if (told < 30) SL_INFO("[shovetest] (the next rail: %.2f m before it, %.2f m behind it)", gap[0], gap[1]);
          if (told++ < 30) SL_INFO("[shovetest] rail %zu at (%.1f, %.1f) side %+.0f, %.0f km/h at %.0f degrees: middle %.2f m past it%s%s, over the line %.2f m along its %.2f m at %.0f km/h", i, mx, mz, side, v * 3.6, a * 180 / PI, past, g.tunnel ? " (tunnel)" : "", free ? "" : ", thrown about", cut.x, l, cutV * 3.6);
        }
      }
    }
  }
  SL_INFO("[shovetest] %d cars into %zu rails: %d got through, %d jumped, %d never came near (%d more started behind another rail), the worst middle %.2f m past the line", n, t.rails.size(), thru, jumped, lost, behind, most);
}
} // namespace sl
