#include "game/road_ride.h"
#include "core/log.h"
#include "game/car_springs.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace sl {

void roadRide(World& world, const Transport& t) {
  constexpr double H = 1.0 / 120, V = 100 / 3.6, LANE = 1.6;
  const dvec2 at[4] = {dvec2(0.8, 1.4), dvec2(-0.8, 1.4), dvec2(0.8, -1.4), dvec2(-0.8, -1.4)};
  struct Edge { double jump, x, z, s; int road; };
  std::vector<Edge> edges, holes;
  double sumOld = 0, sumNew = 0, maxOld = 0, maxNew = 0, km = 0, sumWheel = 0;
  size_t n = 0, hardOld = 0, hardNew = 0;
  for (size_t ri = 0; ri < t.roads.size(); ri++) {
    const Road& r = t.roads[ri];
    if (r.length < 40) continue;
    for (int dir = -1; dir <= 1; dir += 2) {
      CarSprings body;
      double y = 0, y1 = 0, y2 = 0, b1 = 0, b2 = 0, g1 = 0, g2 = 0;
      int k = 0, edgeSkip = 0;
      for (double d = 6; d < r.length - 6; d += V * H, k++) {
        const double s = dir > 0 ? d : r.length - d;
        // (the way a car takes: its middle line rounded over 4 m, or the lane beside it leaps at every corner of the line)
        RoadPoint p = roadAt(r, s);
        double mx = 0, mz = 0;
        for (int q = -4; q <= 4; q++) { const RoadPoint o = roadAt(r, std::clamp(s + q * 0.5, 0.0, double(r.length))); mx += o.x / 9; mz += o.z / 9; }
        const RoadPoint pa = roadAt(r, std::max(0.0, s - 3)), pb = roadAt(r, std::min(double(r.length), s + 3));
        const double pl = std::max(1e-6, std::hypot(pb.x - pa.x, pb.z - pa.z));
        const double dx = (pb.x - pa.x) / pl * dir, dz = (pb.z - pa.z) / pl * dir, x = mx - dz * LANE, z = mz + dx * LANE;
        if (k == 0) y = p.y;
        double g = world.groundHeight(x, z, y + 1);
        double w[4];
        for (int i = 0; i < 4; i++) w[i] = world.groundHeight(x + dx * at[i].y + dz * at[i].x, z + dz * at[i].y - dx * at[i].x, y + 1);
        // (nothing to drive on here, though the road goes on: a gap in a bridge's deck, a tunnel's floor missing)
        if (std::fabs(g - p.y) > 0.9) {
          if (holes.empty() || holes.back().road != int(ri) || std::hypot(holes.back().x - x, holes.back().z - z) > 6) holes.push_back({g - p.y, x, z, s, int(ri)});
          g = p.y; edgeSkip = 3;
        }
        for (double& q : w) if (std::fabs(q - p.y) > 0.9) q = g;
        y = g;
        const double old = std::max(g, (w[0] + w[1] + w[2] + w[3]) / 4);
        if (k == 0) body.rest(at, w); else body.step(H, at, w, w, g, 0, 0, false, g, 0);
        if (k >= 2) {
          const double jump = g - 2 * g1 + g2;
          if (edgeSkip > 0) edgeSkip--;
          else if (std::fabs(jump) > 0.02) {
            if (edges.empty() || std::hypot(edges.back().x - x, edges.back().z - z) > 4) edges.push_back({jump, x, z, s, int(ri)});
            else if (std::fabs(jump) > std::fabs(edges.back().jump)) edges.back() = {jump, x, z, s, int(ri)};
          }
          if (k > 60) {
            const double aOld = (old - 2 * y1 + y2) / (H * H), aNew = (body.y - 2 * b1 + b2) / (H * H);
            sumOld += aOld * aOld; sumNew += aNew * aNew; n++;
            for (double q : body.wheel) sumWheel += q * q;
            maxOld = std::max(maxOld, std::fabs(aOld)); maxNew = std::max(maxNew, std::fabs(aNew));
            hardOld += std::fabs(aOld) > 10; hardNew += std::fabs(aNew) > 10;
          }
        }
        y2 = y1; y1 = old; b2 = b1; b1 = body.y; g2 = g1; g1 = g;
      }
      km += r.length / 1000;
    }
  }
  std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return std::fabs(a.jump) > std::fabs(b.jump); });
  SL_INFO("[roadride] %zu roads, %.1f km of lanes at 100 km/h: the body's shaking (rms m/s2) %.2f before, %.2f on its springs; hardest %.0f and %.1f; over 1 g %.2f %% and %.3f %% of the time; the wheels move %.1f mm",
          t.roads.size(), km, std::sqrt(sumOld / std::max<size_t>(1, n)), std::sqrt(sumNew / std::max<size_t>(1, n)), maxOld, maxNew, 100.0 * double(hardOld) / double(std::max<size_t>(1, n)),
          100.0 * double(hardNew) / double(std::max<size_t>(1, n)), 1000 * std::sqrt(sumWheel / double(std::max<size_t>(1, 4 * n))));
  SL_INFO("[roadride] %zu places where the ground is not the road", holes.size());
  for (size_t i = 0; i < holes.size() && i < 60; i++) SL_INFO("[roadride]   %+.2f m at (%.1f, %.1f), road %d at %.0f of %.0f m", holes[i].jump, holes[i].x, holes[i].z, holes[i].road, holes[i].s, t.roads[size_t(holes[i].road)].length);
  int by[6] = {0, 0, 0, 0, 0, 0};
  for (const Edge& e : edges) { const double q = std::fabs(e.jump); by[q > 0.3 ? 5 : q > 0.2 ? 4 : q > 0.1 ? 3 : q > 0.06 ? 2 : q > 0.03 ? 1 : 0]++; }
  SL_INFO("[roadride] %zu edges of more than 2 cm: %d to 3 cm, %d to 6, %d to 10, %d to 20, %d to 30, %d more", edges.size(), by[0], by[1], by[2], by[3], by[4], by[5]);
  // SKI_LEGACY_EDGES=<from>,<count>: which of them are listed (the worst first)
  size_t from = 0, count = 60;
  if (const char* v = std::getenv("SKI_LEGACY_EDGES")) { unsigned a = 0, b = 60; std::sscanf(v, "%u,%u", &a, &b); from = a; count = b; }
  for (size_t i = from; i < edges.size() && i < from + count; i++) {
    const Edge& e = edges[i];
    const Road& r = t.roads[size_t(e.road)];
    SL_INFO("[roadride]   %+.1f cm at (%.1f, %.1f), road %d%s%s at %.0f of %.0f m", e.jump * 100, e.x, e.z, e.road, r.village ? " village" : "", r.access ? " access" : "", e.s, r.length);
    if (i < from + 14 || i % 25 == 0) {   // (what the ground is made of there, along the lane)
      std::string l;
      const RoadPoint p = roadAt(r, e.s);
      for (int q = -4; q <= 4; q++) {
        const double x = e.x + p.dx * q * 0.23, z = e.z + p.dz * q * 0.23, y = p.y + 0.3;
        char b[128];
        double ld = 0, ly = 0;
        const bool on = t.roadLevel(x, z, ld, ly);
        std::snprintf(b, sizeof b, " | %.3f mesh %.3f exact %.3f level %.3f", world.groundHeight(x, z, y + 1) - p.y, world.meshHeight(x, z) - p.y, world.height(x, z) - p.y, on ? ly - p.y : 9.0);
        l += b;
      }
      SL_INFO("[roadride]     (road line = 0)%s", l.c_str());
    }
  }
}

} // namespace sl
