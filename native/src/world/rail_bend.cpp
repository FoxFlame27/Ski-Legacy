#include "world/rail_bend.h"
#include "world/transport.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr double MENDED = 90, ANYWAY = 120;   // s (as the poles and the broken sections: game/breakfx)
}

double RailBend::sample(const float* d, double t, double len, double* slope) {
  const double q = std::clamp(t, 0.0, 1.0) * (N - 1);
  const int i = std::min(N - 2, int(q));
  const double f = q - i, step = len / (N - 1);
  // (a curve through the places, without a swing past them)
  const double p1 = d[i], p2 = d[i + 1], p0 = i > 0 ? d[i - 1] : 2 * p1 - p2, p3 = i + 2 < N ? d[i + 2] : 2 * p2 - p1;
  double m1 = (p2 - p0) / 2, m2 = (p3 - p1) / 2;
  const double s = p2 - p1;
  if (s * m1 <= 0) m1 = 0; else if (std::fabs(m1) > 3 * std::fabs(s)) m1 = 3 * s;
  if (s * m2 <= 0) m2 = 0; else if (std::fabs(m2) > 3 * std::fabs(s)) m2 = 3 * s;
  const double f2 = f * f, f3 = f2 * f;
  if (slope) *slope = ((6 * f2 - 6 * f) * p1 + (3 * f2 - 4 * f + 1) * m1 + (6 * f - 6 * f2) * p2 + (3 * f2 - 2 * f) * m2) / step;
  return (2 * f3 - 3 * f2 + 1) * p1 + (f3 - 2 * f2 + f) * m1 + (3 * f2 - 2 * f3) * p2 + (f3 - f2) * m2;
}

bool RailBend::push(const Transport& t, double x, double z, double nx, double nz, double depth, double now) {
  if (depth < 0.004) return false;
  const double reach = 1.7 + 2.2 * depth;   // m to either side: the posts beside the blow lean with it
  bool any = false;
  static thread_local std::vector<int> done;
  done.clear();
  for (int gx = int(std::floor((x - reach - 1) / 16)); gx <= int(std::floor((x + reach + 1) / 16)); gx++)
    for (int gz = int(std::floor((z - reach - 1) / 16)); gz <= int(std::floor((z + reach + 1) / 16)); gz++) {
      const auto* cell = t.railsNear(gx * 16 + 1, gz * 16 + 1);
      if (!cell) continue;
      for (int ri : *cell) {
        if (std::find(done.begin(), done.end(), ri) != done.end()) continue;
        done.push_back(ri);
        const Guardrail& g = t.rails[size_t(ri)];
        if (g.tunnel || g.offUntil > now) continue;
        const double ex = g.bx - g.ax, ez = g.bz - g.az, l = std::hypot(ex, ez);
        if (l < 0.3) continue;
        const double ox = -ez / l, oz = ex / l, side = ox * nx + oz * nz;
        if (std::fabs(side) < 0.5) continue;   // (another line than the one that was hit)
        const double off = (x - g.ax) * ox + (z - g.az) * oz;
        if (std::fabs(off) > 2.4) continue;
        Bent* b = nullptr;
        for (int k = 0; k < N; k++) {
          const double q = double(k) / (N - 1), px = g.ax + ex * q, pz = g.az + ez * q;
          const double w = ((px - x) * ex + (pz - z) * ez) / l / reach;
          if (std::fabs(w) >= 1) continue;
          const double bell = (1 - w * w) * (1 - w * w), want = depth * bell * (side > 0 ? 1 : -1);
          if (std::fabs(want) < 0.003) continue;
          if (!b) {
            auto it = bent_.find(ri);
            if (it != bent_.end()) b = &it->second;
          }
          const double is = b ? b->d[k] : 0;
          if ((want > 0 && is >= want) || (want < 0 && is <= want)) continue;
          if (!b) b = &bent_[ri];
          b->d[k] = float(want);
          b->worst = std::max(b->worst, float(std::fabs(want)));
          b->until = now + MENDED;
          b->rev++;
          any = true;
        }
      }
    }
  return any;
}

void RailBend::broke(int rail, double now) {
  Bent& b = bent_[rail];
  b.off = true; b.until = std::max(b.until, now + MENDED); b.rev++;
}

void RailBend::mend(const Transport& t, double now, const dvec3& eye, const dvec3& ahead) {
  for (auto it = bent_.begin(); it != bent_.end();) {
    const Bent& b = it->second;
    const Guardrail& g = t.rails[size_t(it->first)];
    if (b.off ? g.offUntil <= now : now >= b.until) {
      const dvec3 d((g.ax + g.bx) / 2 - eye.x, 0, (g.az + g.bz) / 2 - eye.z);
      const double l = glm::length(d);
      const bool seen = l < 25 || (l < 300 && glm::dot(d / l, ahead) > 0.55);
      if (b.off || !seen || now >= b.until + ANYWAY) { it = bent_.erase(it); continue; }
    }
    ++it;
  }
}

} // namespace sl
