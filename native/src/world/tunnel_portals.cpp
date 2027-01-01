// The tunnels' entrances: a stone portal at every mouth of the two railways (models rail/portal_one, rail/portal_two), in
// place of the packed slabs (Resort::loadPack leaves those out, see tunnelMouths), and behind each one the dark: the light
// of the day goes down step by step over the first metres instead of ending at a flat black disc.
#include "core/log.h"
#include "engine/asset_manager.h"
#include "world/rail_sweep.h"
#include "world/transport.h"
#include "world/village_ends.h"
#include <algorithm>
#include <cmath>

namespace sl {

std::vector<TunnelMouth> tunnelMouths(const Line& L, const std::vector<Span>& tunnels, bool express) {
  std::vector<TunnelMouth> out;
  for (const Span& t : tunnels) for (int e = 0; e < 2; e++) {
    if (e == 1 && t.end) continue;   // (it ends in the top station's hall)
    const Line::P p = L.at(e ? t.s1 : t.s0);
    const double k = e ? 1 : -1, n = std::hypot(p.dx, p.dz);
    const double s = e ? t.s1 : t.s0, q = L.at(s + k * 6).y;
    out.push_back({dvec3(p.x, p.y, p.z), p.dx / n * k, p.dz / n * k, express, std::clamp((q - p.y) / 6, -0.4, 0.4), s});
  }
  return out;
}

void RailSweep::buildPortals(const Transport& t, AssetManager& assets) {
  ModelLoadOptions o;
  o.lodErrs = STRAYS; o.keepShape = true;
  for (int k = 0; k < 2; k++) {
    if (k ? !t.express.ok : !t.rail.ok) continue;
    auto m = assets.model(k ? "rail/portal_two" : "rail/portal_one", o);
    if (!m) continue;
    for (const TunnelMouth& w : k ? tunnelMouths(t.express.line, t.express.tunnels, true) : tunnelMouths(t.rail.line, t.rail.tunnels, false)) {
      if (w.express && std::fabs(w.s - VILLAGE_MOUTH) < 2) continue;   // (a gallery stands in front of it: world/ski_bridges)
      // (its frame: z out of the tunnel, y up, x = y x z)
      mat4 R(1);
      R[0] = vec4(float(w.fz), 0, float(-w.fx), 0); R[2] = vec4(float(w.fx), 0, float(w.fz), 0);
      Portal p{m, w.p, R, dvec3(1e30), dvec3(-1e30)};
      for (int c = 0; c < 8; c++) {
        const vec3 q(c & 1 ? m->bmax.x : m->bmin.x, c & 2 ? m->bmax.y : m->bmin.y, c & 4 ? m->bmax.z : m->bmin.z);
        const dvec3 g = w.p + dvec3(vec3(R * vec4(q, 0)));
        p.bmin = glm::min(p.bmin, g); p.bmax = glm::max(p.bmax, g);
      }
      portals_.push_back(std::move(p));
    }
  }
  SL_INFO("tunnels: %zu stone entrances", portals_.size());
}

void RailSweep::submitPortals(Renderer& r, const dvec3& cam) {
  for (const Portal& p : portals_) {
    const double d = glm::length(glm::clamp(cam, p.bmin, p.bmax) - cam);
    if (d > 2600 || !r.visible(p.bmin, p.bmax)) continue;
    r.submitModel(*p.model, p.at, p.turn, nullptr, true, 0, true);
  }
}

} // namespace sl
