// The Wolkenspitzbahn's and the Legacy Express's platforms: precast edge slabs, the white safety line, the ribbed strip for
// the blind, paving (their maps: tools/ground/make_platform.py) swept free of snow and the snow swept up along the back edge. They follow the track; their top is
// Transport::PLATFORM_TOP over the rail (the Express's: EXPRESS_TOP), the packed platform under them is taken out as it is loaded
// (Resort::loadPack, Transport::onPlatform). One stands on what is built here: Transport::platformHeight, at the end.
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "platform/platform.h"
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
constexpr double RAMP = 2.4, RAMP_FOOT = -0.30;       // (the ramps at a platform's ends: how long, down to where over the rail)
constexpr double SNOW_IN = 1.42, SNOW_OUT = 1.45;     // (the snow along the back edge: from how far before it to how far behind it)

// A platform: both what is drawn and what one stands on come from here.
// (E, back: the edge and the back, metres from the track's middle; house: how far either way from its middle the
// platform is kept clear, a building or a roof stands there)
struct Job {
  const Line* line; double s0, s1, side, E, back, top, house; bool underground;
  // the heap along the back, metres over the paving
  double away(double s) const { return house > 0 ? std::clamp((std::fabs(s - (s0 + s1) / 2) - house) / 3.0, 0.0, 1.0) : 1.0; }
  double ends(double s) const { return std::clamp(std::min(s - s0, s1 - s) / 2.0, 0.0, 1.0); }
  double heap(double s, double l) const {
    const double w = 0.35 * (fbm(s * 0.23 + 5, 3.0 * side) - 0.5), r = std::clamp((l - back + 1.0 + w) / 1.0, 0.0, 1.0);
    const double ridge = r * r * (3 - 2 * r) * (l > back + 0.25 ? std::max(0.0, 1 - (l - back - 0.25) / 1.1) : 1.0);
    return ridge * away(s) * (0.16 + 0.26 * fbm(s * 0.4 + 11, l * 0.7)) * ends(s);
  }
  // the snow along the back over the rail (dust: what lies between the slabs)
  double snow(double s, double l, double dust = -0.012) const {
    return top + dust + heap(s, l) - (l > back ? (l - back) * 0.24 * (1 - 0.4 * away(s)) : 0) - (1 - ends(s)) * 0.05;
  }
  // what one stands on at (s along the line, l out from the track), over the rail; NaN: beside it
  double stand(double s, double l) const {
    const double e = std::max(s0 - s, s - s1);
    if (e > RAMP || l < E || l > back + (e > 0 || underground ? 0 : SNOW_OUT)) return std::nan("");
    if (e > 0) return l < E + 0.1 ? std::nan("") : top + (RAMP_FOOT - top) * e / RAMP;
    if (underground || l < back - SNOW_IN) return top;
    return l > back ? snow(s, l) : std::max(top, snow(s, l));
  }
};
Job railJob(const Transport& t, const Transport::Station& st) {
  return {&t.rail.line, st.s0 + 4, st.s1 - 4, st.side, 1.70, st.underground ? 7.3 : 5.95, st.underground ? 0.06 : Transport::PLATFORM_TOP, st.id == "tal" ? 17.0 : st.halt ? 11.0 : 0.0, st.underground};
}
Job expressJob(const Transport& t, const Transport::Station& st, double side) {   // (Dec 29 2026: the Express's, one either side of its two tracks)
  return {&t.express.line, st.s - 120, st.s + 120, side, 3.90, 8.70, Transport::EXPRESS_TOP, side != st.side || st.course.empty() ? 17.0 : 11.0, false};
}
} // namespace

void RailSweep::buildPlatforms(gfx::Device& dev, const Transport& t) {
  Material stone, snow;
  stone.baseColor = vec4(1); stone.roughness = 0.88f; stone.metallic = 0; stone.vertexColor = true;
  snow = stone; snow.roughness = 0.92f;
  // (tools/ground/make_platform.py) the paving's and the edge's own maps: their joints blur away with the distance
  Material pave = stone, edge = stone;
  pave.name = "platform_pave"; edge.name = "platform_edge";
  const bool maps = [&] {
    if (!plat_ || !paths_) return false;
    for (Material* m : {&pave, &edge})
      for (int k = 0; k < 2; k++) {
        std::vector<uint8_t> file, px;
        gfx::TextureDesc td;
        if (!plat_->readFile(paths_->publicRoot + "/textures/ground/" + m->name + (k ? "_n.webp" : ".webp"), file) || !decodeImageRGBA(file, td.width, td.height, px)) {
          SL_WARN("platforms: %s%s.webp missing (tools/ground/make_platform.py)", m->name.c_str(), k ? "_n" : "");
          return false;
        }
        td.format = k ? gfx::TexFormat::RGBA8 : gfx::TexFormat::SRGBA8; td.pack = !k;
        td.anisotropy = float(dev.info().maxAnisotropy);
        (k ? m->normalTex : m->baseTex) = dev.createTexture(td, px.data());
      }
    return true;
  }();
  const vec3 cCope = hexColor("#aeaaa1"), cPave = hexColor("#8f8c86"), cWall = hexColor("#7d7a74"), cLine = hexColor("#efeee8"), cSnow = hexColor("#eef2f8");
  size_t n = 0;
  // how much snow is left lying on a platform at (s along it, l out from the track): little where everybody walks and
  // before the building's doors, more towards the heap swept up along the back (0 .. 1; the shader feathers it)
  if (maps) pave.shading = edge.shading = 17;
  std::vector<Job> jobs;
  if (t.rail.ok) for (const Transport::Station& st : t.rail.stations) jobs.push_back(railJob(t, st));
  if (t.express.ok) for (const Transport::Station& st : t.express.stations) for (const double sd : {1.0, -1.0}) jobs.push_back(expressJob(t, st, sd));
  for (const Job& st : jobs) {
    const Line& L = *st.line;
    const double s0 = st.s0, s1 = st.s1, side = st.side, E = st.E, back = st.back, top = st.top;
    for (double c0 = s0; c0 < s1 - 0.01; c0 += 24) {
      const double c1 = std::min(s1, c0 + 24);
      const Line::P m = L.at((c0 + c1) / 2);
      const dvec3 o(m.x, m.y, m.z);
      Geo g, ice, pv, ed;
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
      // how thickly the snow lies in front of the heap along the back
      auto away = [&](double s) { return st.away(s); };
      auto ends = [&](double s) { return st.ends(s); };
      auto heap = [&](double s, double l) { return st.heap(s, l); };
      auto lies = [&](double s, double l) {
        if (st.underground) return 0.0;
        const double free = std::clamp((l - E - 0.75) / 0.9, 0.0, 1.0), out = std::clamp((l - E - 1.3) / 2.5, 0.0, 1.0);
        const double film = std::clamp(0.40 + 2.6 * (fbm(s * 0.55, l * 0.9 + 40 * side) - 0.60 + 0.10 * out), 0.0, 0.82) * (0.45 + 0.55 * away(s)) * free;
        const double r = std::clamp((l - back + 1.55) / 0.85, 0.0, 1.0);
        return std::max(film, std::max(std::clamp(heap(s, l) / 0.022, 0.0, 1.0), r * r * (3 - 2 * r) * away(s) * ends(s)));
      };
      const Line::P mq = L.at((c0 + c1) / 2);
      const vec3 OUT = vec3(dvec3(mq.dz, 0, -mq.dx) * side), ALONG = vec3(dvec3(mq.dx, 0, mq.dz));
      auto flat = [&](Geo& G, double a, double b, double l0, double l1, double y, const vec3& col) { quad(G, P(a, l0, y), P(b, l0, y), P(b, l1, y), P(a, l1, y), col, UP); };
      auto face = [&](Geo& G, double a, double b, double l, double y0, double y1, const vec3& col, vec3 want) { quad(G, P(a, l, y0), P(b, l, y0), P(b, l, y1), P(a, l, y1), col, want); };
      // the walked surfaces: u along the way, v from the edge in, 4 m of paving to a tile (1.31 m across for the edge)
      auto laid = [&](Geo& G, double l0, double l1, double wide) {
        const double from = wide < 2 ? E : E + 1.31;
        const int ns = std::max(1, int(std::ceil((c1 - c0) / 0.5))), nl = std::max(1, int(std::ceil((l1 - l0) / 0.44)));
        const uint32_t k0 = uint32_t(G.pos.size());
        for (int i = 0; i <= ns; i++) for (int k = 0; k <= nl; k++) {
          const double s = c0 + (c1 - c0) * i / ns, l = l0 + (l1 - l0) * k / nl;
          G.pos.push_back(P(s, l, top)); G.nor.push_back(UP); G.col.push_back(vec3(float(lies(s, l)), 0, 0)); G.uv.push_back(vec2(float((s - s0) / 4), float((l - from) / wide)));
        }
        const bool turn = glm::cross(P(c1, l0, top) - P(c0, l0, top), P(c0, l1, top) - P(c0, l0, top)).y < 0;
        for (int i = 0; i < ns; i++) for (int k = 0; k < nl; k++) {
          const uint32_t a = k0 + uint32_t(i * (nl + 1) + k), b = a + uint32_t(nl) + 1, c = b + 1, d = a + 1;
          if (turn) for (uint32_t q : {a, c, b, a, d, c}) G.idx.push_back(q); else for (uint32_t q : {a, b, c, a, c, d}) G.idx.push_back(q);
        }
      };
      for (double a = c0; a < c1 - 0.01; a += 2) {   // ---- the edge slabs: two metres each, a joint between them
        const double b = std::min(c1, a + 2);
        const vec3 q = cCope * float(0.93 + 0.12 * hash1(int(a * 3), 5));
        quad(g, P(a, E, top - 0.02), P(b, E, top - 0.02), P(b, E + 0.02, top), P(a, E + 0.02, top), q * 1.05f, UP + OUT);   // (the edge broken)
        face(g, a, b, E, top - 0.14, top - 0.02, q * 0.94f, OUT);
        quad(g, P(a, E, top - 0.14), P(b, E, top - 0.14), P(b, E + 0.1, top - 0.14), P(a, E + 0.1, top - 0.14), q * 0.5f, -UP);
        face(g, a, b, E + 0.10, -0.75, top - 0.14, cWall * float(0.9 + 0.16 * hash1(int(a * 3), 9)), OUT);
      }
      if (maps) {
        laid(ed, E + 0.02, E + 1.31, 1.31);
        laid(pv, E + 1.31, back - 0.12, 4.0);
      } else {
        flat(g, c0, c1, E + 0.02, E + 0.74, top, cCope); flat(g, c0, c1, E + 0.74, E + 0.86, top, cLine);
        flat(g, c0, c1, E + 0.86, back - 0.12, top, cPave);
      }
      flat(g, c0, c1, back - 0.12, back, top + 0.004, cCope * 0.92f);
      face(g, c0, c1, back, -1.6, top + 0.004, cWall, -OUT);
      // the ends: a ramp down to the snow
      for (int e = 0; e < 2; e++) if (e ? c1 >= s1 - 0.01 : c0 <= s0 + 0.01) {
        const double a = e ? s1 : s0, b = e ? s1 + RAMP : s0 - RAMP;
        quad(g, P(a, E + 0.1, top), P(b, E + 0.1, RAMP_FOOT), P(b, back, RAMP_FOOT), P(a, back, top), cPave, UP);
        quad(g, P(a, E + 0.1, top), P(b, E + 0.1, RAMP_FOOT), P(b, E + 0.1, -0.75), P(a, E + 0.1, -0.75), cWall, OUT);
        quad(g, P(a, E, top), P(a, E + 0.72, top), P(a, E + 0.72, top - 0.14), P(a, E, top - 0.14), cCope, e ? ALONG : -ALONG);
      }
      if (!st.underground) {   // ---- the snow: dust between the slabs, swept up along the back edge (not where the building's doors are)
        const double ds = 0.25, l0 = maps ? back - SNOW_IN : E + 0.9, l1 = back + SNOW_OUT, dl = 0.22;
        const int ns = int(std::ceil((c1 - c0) / ds)), nl = int(std::ceil((l1 - l0) / dl));
        auto h = [&](double s, double l) {
          const double aw = away(s), en = ends(s);
          const double dust = maps ? -0.012 : std::max((fbm(s * 0.55, l * 0.9 + 40 * side) - 0.62 + 0.10 * std::clamp((l - E - 1.3) / 2.5, 0.0, 1.0)) * 0.10, -0.03) * en * (0.4 + 0.6 * aw);
          return st.snow(s, l, dust);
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
          ice.pos.push_back(at(i, k)); ice.nor.push_back(glm::normalize(nn)); ice.col.push_back(maps ? vec3(1, 0, 0) : cSnow * float(0.95 + 0.05 * hash1(i, k))); ice.uv.push_back(vec2(float((s - s0) / 4), float((l - E - 1.31) / 4)));
          return v;
        };
        for (int i = 0; i < ns; i++) for (int k = 0; k < nl; k++) {
          const double s = c0 + (i + 0.5) * ds, l = l0 + (k + 0.5) * dl;
          if (l < back && h(s, l) < top - 0.004 && h(s, l + dl) < top - 0.004 && h(s, l - dl) < top - 0.004) continue;   // (all under the paving)
          uint32_t a = vert(i, k), b = vert(i + 1, k), c = vert(i + 1, k + 1), d = vert(i, k + 1);
          if (glm::cross(ice.pos[b] - ice.pos[a], ice.pos[c] - ice.pos[a]).y < 0) std::swap(b, d);
          for (uint32_t q : {a, b, c, a, c, d}) ice.idx.push_back(q);
        }
      }
      Plat p;
      p.origin = o;
      std::vector<std::pair<Geo, Material>> parts{{g, stone}};
      if (!ed.idx.empty()) { parts.push_back({ed, edge}); parts.push_back({pv, pave}); }
      if (!ice.idx.empty()) parts.push_back({ice, maps ? pave : snow});
      p.body = buildModel(dev, parts, "platform");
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
  }
}

double Transport::platformHeight(double x, double z) const {
  auto on = [&](const Job& q, double at, double s) {   // (at: along the line, s: the same in the platform's own count)
    const Line::P p = q.line->at(at);
    return p.y + q.stand(s, ((x - p.x) * -p.dz + (z - p.z) * p.dx) * q.side);
  };
  double y = std::nan("");
  if (express.ok)
    for (const Station& st : express.stations) {
      if (std::fabs(x - st.pos.x) > 132 || std::fabs(z - st.pos.z) > 132) continue;   // (first: every height asked for comes by here)
      const Line::Near n = express.line.nearest(x, z, 10.5);
      const double u = std::remainder(n.s - st.s, express.line.length);   // (the village's station lies where the ring closes)
      if (n.d > 10.5 || std::fabs(u) > 120 + RAMP) continue;
      for (const double sd : {1.0, -1.0}) if (std::isnan(y)) y = on(expressJob(*this, st, sd), n.s, st.s + u);
    }
  if (rail.ok && std::isnan(y))
    if (const Line::Near n = rail.line.nearest(x, z, 7.6); n.d <= 7.6)
      for (const Station& st : rail.stations) if (!st.underground && n.s > st.s0 && n.s < st.s1) y = on(railJob(*this, st), n.s, n.s);
  return y;
}

} // namespace sl
