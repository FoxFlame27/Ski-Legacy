// The Wolkenspitzbahn's platforms: precast edge slabs with their joints, the white safety line, the ribbed strip for
// the blind, paving swept free of snow and the snow swept up along the back edge. They follow the track; their top is
// Transport::PLATFORM_TOP over the rail (Transport::railDeckHeight walks on it), the packed platform under them is
// taken out as it is loaded (Resort::loadPack, Transport::onPlatform).
#include "core/log.h"
#include "engine/mesh_kit.h"
#include "world/rail_sweep.h"
#include "world/transport.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
double hash1(int i, int j) { double v = std::sin(double(i) * 127.1 + double(j) * 311.7) * 43758.5453; return v - std::floor(v); }
double noise2(double x, double y) {
  const int i = int(std::floor(x)), j = int(std::floor(y));
  double u = x - i, v = y - j; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
  return (hash1(i, j) * (1 - u) + hash1(i + 1, j) * u) * (1 - v) + (hash1(i, j + 1) * (1 - u) + hash1(i + 1, j + 1) * u) * v;
}
double fbm(double x, double y) { return noise2(x, y) * 0.55 + noise2(x * 2.3 + 7, y * 2.3 + 3) * 0.3 + noise2(x * 5.1 + 1, y * 5.1 + 9) * 0.15; }
} // namespace

void RailSweep::buildPlatforms(gfx::Device& dev, const Transport& t) {
  if (!t.rail.ok) return;
  const Line& L = t.rail.line;
  Material stone, snow;
  stone.baseColor = vec4(1); stone.roughness = 0.88f; stone.metallic = 0; stone.vertexColor = true;
  snow = stone; snow.roughness = 0.92f;
  const vec3 cCope = hexColor("#aeaaa1"), cPave = hexColor("#8f8c86"), cWall = hexColor("#7d7a74"), cLine = hexColor("#efeee8"), cRib = hexColor("#d9d6cb"), cGap = hexColor("#3f3d3a"), cSnow = hexColor("#eef2f8");
  const double E = 1.70, W = 5.95;   // (the edge, the back: metres from the track's middle)
  size_t n = 0;
  for (const Transport::Station& st : t.rail.stations) {
    const double s0 = st.s0 + 4, s1 = st.s1 - 4, mid = (st.s0 + st.s1) / 2, side = st.side, back = st.underground ? 7.3 : W;
    const double top = st.underground ? 0.06 : Transport::PLATFORM_TOP, house = st.id == "tal" ? 17 : st.halt ? 9 : 0;
    for (double c0 = s0; c0 < s1 - 0.01; c0 += 24) {
      const double c1 = std::min(s1, c0 + 24);
      const Line::P m = L.at((c0 + c1) / 2);
      const dvec3 o(m.x, m.y, m.z);
      Geo g, ice, fine;
      auto P = [&](double s, double l, double y) { const Line::P q = L.at(s); return vec3(dvec3(q.x - q.dz * side * l, q.y + y, q.z + q.dx * side * l) - o); };
      auto quad = [&](Geo& G, vec3 a, vec3 b, vec3 c, vec3 d, const vec3& col, vec3 want) {
        vec3 nn = glm::cross(b - a, c - a);
        if (glm::dot(nn, want) < 0) { std::swap(b, d); nn = -nn; }
        nn = glm::normalize(nn);
        const uint32_t k = uint32_t(G.pos.size());
        for (const vec3& p : {a, b, c, d}) { G.pos.push_back(p); G.nor.push_back(nn); G.col.push_back(col); G.uv.push_back(vec2(0)); }
        for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) G.idx.push_back(k + i);
      };
      const vec3 UP(0, 1, 0);
      const Line::P mq = L.at((c0 + c1) / 2);
      const vec3 OUT = vec3(dvec3(mq.dz, 0, -mq.dx) * side), ALONG = vec3(dvec3(mq.dx, 0, mq.dz));
      auto flat = [&](Geo& G, double a, double b, double l0, double l1, double y, const vec3& col) { quad(G, P(a, l0, y), P(b, l0, y), P(b, l1, y), P(a, l1, y), col, UP); };
      auto face = [&](Geo& G, double a, double b, double l, double y0, double y1, const vec3& col, vec3 want) { quad(G, P(a, l, y0), P(b, l, y0), P(b, l, y1), P(a, l, y1), col, want); };
      const double J = 0.008;
      for (double a = c0; a < c1 - 0.01; a += 2) {   // ---- the edge slabs: two metres each, a joint between them
        const double b = std::min(c1, a + 2), x = a + J, y = b - J;
        const vec3 q = cCope * float(0.93 + 0.12 * hash1(int(a * 3), 5));
        flat(g, x, y, E + 0.02, E + 0.72, top, q);
        quad(g, P(x, E, top - 0.02), P(y, E, top - 0.02), P(y, E + 0.02, top), P(x, E + 0.02, top), q * 1.05f, UP + OUT);   // (the edge broken)
        face(g, x, y, E, top - 0.14, top - 0.02, q * 0.94f, OUT);
        quad(g, P(x, E, top - 0.14), P(y, E, top - 0.14), P(y, E + 0.1, top - 0.14), P(x, E + 0.1, top - 0.14), q * 0.5f, -UP);
        face(g, a, b, E + 0.10, -0.75, top - 0.14, cWall * float(0.9 + 0.16 * hash1(int(a * 3), 9)), OUT);
        flat(g, y, b + J, E + 0.01, E + 0.72, top - 0.025, cGap);
      }
      flat(g, c0, c1, E + 0.72, back, top - 0.012, cGap);   // (the bed the paving lies in: seen in its joints)
      flat(g, c0, c1, E + 0.74, E + 0.86, top + 0.001, cLine);
      for (double a = c0; a < c1 - 0.01; a += 0.5)   // ---- the guide strip: ribs along the way
        for (int k = 0; k < 6; k++) {
          const double l = E + 0.98 + k * 0.05, b = std::min(c1, a + 0.5);
          flat(fine, a + 0.006, b - 0.006, l, l + 0.026, top + 0.006, cRib * float(0.94 + 0.1 * hash1(int(a * 2), 21)));
          face(fine, a + 0.006, b - 0.006, l, top, top + 0.006, cRib * 0.7f, OUT);
        }
      for (double a = c0; a < c1 - 0.01; a += 0.5) flat(g, a + 0.004, std::min(c1, a + 0.5) - 0.004, E + 0.94, E + 1.30, top, cRib * float(0.86 + 0.08 * hash1(int(a * 2), 21)));
      int row = 0;
      for (double l = E + 1.31; l < back - 0.05; l += 0.5, row++) {   // ---- the paving: slabs in half bond
        const double l1 = std::min(back - 0.12, l + 0.5);
        if (l1 - l < 0.06) break;
        for (double a = c0 + (row % 2 ? -0.5 : 0); a < c1 - 0.01; a += 1) {
          const double x = std::max(c0, a) + 0.004, y = std::min(c1, a + 1) - 0.004;
          if (y > x) flat(g, x, y, l + 0.004, l1 - 0.004, top + 0.0015 * hash1(int(a * 2), row), cPave * float(0.86 + 0.24 * hash1(int(a * 2) + 900, row)));
        }
      }
      flat(g, c0, c1, back - 0.12, back, top + 0.004, cCope * 0.92f);
      face(g, c0, c1, back, -1.6, top + 0.004, cWall, -OUT);
      // the ends: a ramp down to the snow
      for (int e = 0; e < 2; e++) if (e ? c1 >= s1 - 0.01 : c0 <= s0 + 0.01) {
        const double a = e ? s1 : s0, b = e ? s1 + 2.4 : s0 - 2.4;
        quad(g, P(a, E + 0.1, top), P(b, E + 0.1, -0.30), P(b, back, -0.30), P(a, back, top), cPave, UP);
        quad(g, P(a, E + 0.1, top), P(b, E + 0.1, -0.30), P(b, E + 0.1, -0.75), P(a, E + 0.1, -0.75), cWall, OUT);
        quad(g, P(a, E, top), P(a, E + 0.72, top), P(a, E + 0.72, top - 0.14), P(a, E, top - 0.14), cCope, e ? ALONG : -ALONG);
      }
      if (!st.underground) {   // ---- the snow: dust between the slabs, swept up along the back edge (not where the building's doors are)
        const double ds = 0.25, l0 = E + 0.9, l1 = 7.4, dl = 0.22;
        const int ns = int(std::ceil((c1 - c0) / ds)), nl = int(std::ceil((l1 - l0) / dl));
        auto h = [&](double s, double l) {
          const double away = house > 0 ? std::clamp((std::fabs(s - mid) - house) / 3.0, 0.0, 1.0) : 1.0;
          const double ends = std::clamp(std::min(s - s0, s1 - s) / 2.0, 0.0, 1.0);
          const double r = std::clamp((l - 4.95) / 1.0, 0.0, 1.0), ridge = r * r * (3 - 2 * r) * (l > 6.2 ? std::max(0.0, 1 - (l - 6.2) / 1.1) : 1.0);
          const double dust = (fbm(s * 0.55, l * 0.9 + 40 * side) - 0.62 + 0.10 * std::clamp((l - 3.0) / 2.5, 0.0, 1.0)) * 0.10;
          return top + std::max(dust, -0.03) * ends * (0.4 + 0.6 * away) + ridge * away * (0.16 + 0.26 * fbm(s * 0.4 + 11, l * 0.7)) * ends - (l > back ? (l - back) * 0.24 * (1 - 0.4 * away) : 0) - (1 - ends) * 0.05;
        };
        std::vector<vec3> pt(size_t((ns + 1) * (nl + 1)));
        auto at = [&](int i, int k) -> vec3& { return pt[size_t(i * (nl + 1) + k)]; };
        for (int i = 0; i <= ns; i++) for (int k = 0; k <= nl; k++) { const double s = std::min(c1, c0 + i * ds), l = l0 + k * dl; at(i, k) = P(s, l, h(s, l)); }
        std::vector<uint32_t> id(pt.size(), ~0u);
        auto vert = [&](int i, int k) {
          uint32_t& v = id[size_t(i * (nl + 1) + k)];
          if (v != ~0u) return v;
          const double s = c0 + i * ds, l = l0 + k * dl;
          vec3 nn = glm::cross(P(s + 0.12, l, h(s + 0.12, l)) - P(s - 0.12, l, h(s - 0.12, l)), P(s, l + 0.12, h(s, l + 0.12)) - P(s, l - 0.12, h(s, l - 0.12)));
          if (nn.y < 0) nn = -nn;
          v = uint32_t(ice.pos.size());
          ice.pos.push_back(at(i, k)); ice.nor.push_back(glm::normalize(nn)); ice.col.push_back(cSnow * float(0.95 + 0.05 * hash1(i, k))); ice.uv.push_back(vec2(0));
          return v;
        };
        for (int i = 0; i < ns; i++) for (int k = 0; k < nl; k++) {
          const double s = c0 + (i + 0.5) * ds, l = l0 + (k + 0.5) * dl;
          if (l < back && h(s, l) < top - 0.022 && h(s, l + dl) < top - 0.022 && h(s, l - dl) < top - 0.022) continue;   // (all under the paving)
          uint32_t a = vert(i, k), b = vert(i + 1, k), c = vert(i + 1, k + 1), d = vert(i, k + 1);
          if (glm::cross(ice.pos[b] - ice.pos[a], ice.pos[c] - ice.pos[a]).y < 0) std::swap(b, d);
          for (uint32_t q : {a, b, c, a, c, d}) ice.idx.push_back(q);
        }
      }
      Plat p;
      p.origin = o;
      std::vector<std::pair<Geo, Material>> parts{{g, stone}};
      if (!ice.idx.empty()) parts.push_back({ice, snow});
      p.body = buildModel(dev, parts, "platform");
      p.fine = buildModel(dev, {{fine, stone}}, "platform_fine");
      p.bmin = o + dvec3(p.body->bmin); p.bmax = o + dvec3(p.body->bmax);
      n += g.idx.size() / 3 + ice.idx.size() / 3;
      plats_.push_back(std::move(p));
    }
  }
  SL_INFO("platforms: %zu pieces, %zu triangles", plats_.size(), n);
}

void RailSweep::submitPlatforms(Renderer& r, const dvec3& cam) {
  for (const Plat& p : plats_) {
    const double d = glm::length(glm::clamp(cam, p.bmin, p.bmax) - cam);
    if (d > 1500 || !r.visible(p.bmin, p.bmax)) continue;
    r.submitModel(*p.body, p.origin, mat4(1), nullptr, false, 0, true);
    if (d < 45) r.submitModel(*p.fine, p.origin, mat4(1), nullptr, false, 0, true);
  }
}

} // namespace sl
