// The railways' tunnels. The Wolkenspitzbahn's: a long closed luminaire on two arms every 18 m (where Railway::tunnelLights puts the
// light), the cable tray along the same wall with its consoles. In place of the packed floodlight heads (Resort::loadPack
// leaves them out): their brackets were never in the pack, they hung half in the lining and glowed white all over.
#include "core/log.h"
#include "engine/mesh_kit.h"
#include "world/rail_sweep.h"
#include "world/transport.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
// the tube: railtrack.js tubeProfile (half width, springline, crown)
constexpr double TW = 2.55, TS = 3.4, TC = 6.2;
double wallAt(double y) { return y <= TS ? TW : TW * std::sqrt(std::max(0.0, 1 - (y - TS) * (y - TS) / ((TC - TS) * (TC - TS)))); }
// a place on the line: `x` right of the track's middle, `y` over the rail, `z` further on
struct Frame { dvec3 p, r, f; };
void corner(Geo& G, vec3 a, vec3 b, vec3 c, const vec3& na, const vec3& nb, const vec3& nc, const vec3& col) {
  if (glm::dot(glm::cross(b - a, c - a), na + nb + nc) < 0) { std::swap(b, c); }
  const uint32_t k = uint32_t(G.pos.size());
  for (const vec3& p : {a, b, c}) { G.pos.push_back(p); G.col.push_back(col); G.uv.push_back(vec2(0)); }
  G.nor.push_back(na); G.nor.push_back(nb); G.nor.push_back(nc);
  for (uint32_t i : {0u, 1u, 2u}) G.idx.push_back(k + i);
}
// a section (x, y) drawn out along the track round a place, from z0 to z1; smooth: its normals run round; caps: closed ends
void drawn(Geo& G, const dvec3& o, const Frame& F, const std::vector<dvec2>& q, double z0, double z1, const vec3& col, bool smooth, bool caps) {
  const size_t n = q.size();
  dvec2 mid(0);
  for (const dvec2& v : q) mid += v / double(n);
  auto P = [&](const dvec2& v, double z) { return vec3(F.p + F.r * v.x + dvec3(0, v.y, 0) + F.f * z - o); };
  auto N = [&](dvec2 v) { v = glm::normalize(v); return vec3(glm::normalize(F.r * v.x + dvec3(0, v.y, 0))); };
  for (size_t i = 0; i < n; i++) {
    const dvec2 a = q[i], b = q[(i + 1) % n], ed = b - a;
    if (glm::length(ed) < 1e-6) continue;
    dvec2 nn(ed.y, -ed.x);
    if (glm::dot(nn, (a + b) * 0.5 - mid) < 0) nn = -nn;
    const vec3 na = N(smooth ? a - mid : nn), nb = N(smooth ? b - mid : nn);
    corner(G, P(a, z0), P(b, z0), P(b, z1), na, nb, nb, col);
    corner(G, P(a, z0), P(b, z1), P(a, z1), na, nb, na, col);
    if (caps) for (double z : {z0, z1}) { const vec3 k = vec3(F.f) * (z < z1 ? -1.f : 1.f); corner(G, P(a, z), P(b, z), P(mid, z), k, k, k, col * 0.9f); }
  }
}
} // namespace

void RailSweep::buildTunnelLamps(gfx::Device& dev, const Transport& t) {
  if (!t.rail.ok || t.rail.stations.empty()) return;
  const Line& L = t.rail.line;
  const double hall = t.rail.stations.back().s0 - 10;   // (railtrack.js HALL: its own lamps)
  Material body, glow;
  body.baseColor = vec4(1); body.roughness = 0.55f; body.metallic = 0; body.vertexColor = true;
  glow = body; glow.roughness = 0.35f; glow.emissive = vec3(2.9f, 2.62f, 2.15f);
  const vec3 cTub = hexColor("#b9bbb8"), cArm = hexColor("#5b6066"), cClip = hexColor("#d8d9d6"), cTray = hexColor("#8b9094"), cGlass = hexColor("#f4f1e8");
  const vec3 cCable[4] = {hexColor("#1d1f22"), hexColor("#2a2c30"), hexColor("#6e7276"), hexColor("#b2521f")};
  size_t lamps = 0, tris = 0;
  for (const Span& tn : t.rail.tunnels) {
    const double end = tn.end ? hall - 2 : tn.s1 - 1.5, from = tn.s0 + 1.5;
    for (double c0 = from; c0 < end - 0.5; c0 += 90) {
      const double c1 = std::min(end, c0 + 90);
      const Line::P m = L.at((c0 + c1) / 2);
      const dvec3 o(m.x, m.y, m.z);
      Geo g, e;
      auto frame = [&](double s) {
        const Line::P q = L.at(s), a = L.at(std::max(0.0, s - 0.7)), b = L.at(std::min(L.length, s + 0.7));
        return Frame{dvec3(q.x, q.y, q.z), dvec3(-q.dz, 0, q.dx), glm::normalize(dvec3(b.x - a.x, b.y - a.y, b.z - a.z))};
      };
      auto tri = [](Geo& G, const vec3& a, const vec3& b, const vec3& c, const vec3& na, const vec3& nb, const vec3& nc, const vec3& col) { corner(G, a, b, c, na, nb, nc, col); };
      auto prism = [&](Geo& G, const Frame& F, const std::vector<dvec2>& q, double z0, double z1, const vec3& col, bool smooth, bool caps) { drawn(G, o, F, q, z0, z1, col, smooth, caps); };
      auto rect = [](double x0, double x1, double y0, double y1) { return std::vector<dvec2>{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; };
      // ---- the luminaires
      const double LY = 3.95, wx = -wallAt(LY), tilt = 0.62;
      const dvec2 n(std::cos(tilt), -std::sin(tilt)), up(std::sin(tilt), std::cos(tilt)), C(wx + 0.17, LY - 0.02);
      auto sec = [&](std::initializer_list<dvec2> uv) { std::vector<dvec2> q; for (const dvec2& v : uv) q.push_back(C + up * v.x + n * v.y); return q; };
      for (double s = tn.s0 + 18; s < end - 4; s += 18) {
        if (s < c0 || s >= c1) continue;
        const Frame F = frame(s);
        prism(g, F, sec({{-0.050, 0}, {0.050, 0}, {0.080, 0.045}, {0.086, 0.078}, {-0.086, 0.078}, {-0.080, 0.045}}), -0.63, 0.63, cTub, false, true);
        std::vector<dvec2> lens;
        for (int i = 0; i <= 10; i++) { const double a = PI * i / 10; lens.push_back(C + up * (0.078 * std::cos(a)) + n * (0.078 + 0.050 * std::sin(a))); }
        prism(e, F, lens, -0.615, 0.615, cGlass, true, true);
        for (double z : {-0.63, 0.615}) prism(g, F, sec({{-0.088, 0.070}, {0.088, 0.070}, {0.080, 0.112}, {0.040, 0.134}, {-0.040, 0.134}, {-0.080, 0.112}}), z, z + 0.015, cTub * 0.85f, false, true);   // (the end caps)
        for (double z : {-0.40, 0.0, 0.40}) for (double k : {-1.0, 1.0}) prism(g, F, sec({{k * 0.078, 0.060}, {k * 0.095, 0.060}, {k * 0.093, 0.096}, {k * 0.076, 0.096}}), z - 0.014, z + 0.014, cClip, false, true);
        for (double z : {-0.42, 0.42}) {   // (the arms, their plates on the wall)
          prism(g, F, rect(wx - 0.02, C.x + 0.012, LY - 0.045, LY - 0.010), z - 0.018, z + 0.018, cArm, false, true);
          prism(g, F, rect(wx - 0.03, wx + 0.014, LY - 0.095, LY + 0.040), z - 0.045, z + 0.045, cArm, false, true);
        }
        prism(g, F, rect(-wallAt(2.95) + 0.012, -wallAt(2.95) + 0.034, 2.72, LY - 0.02), 0.20, 0.222, cCable[2], false, false);   // (its feed, up from the tray)
        lamps++;
      }
      // ---- the cable tray
      const double ty = 2.66, tx = -wallAt(ty);
      const int ns = std::max(1, int(std::ceil((c1 - c0) / 3)));
      for (int i = 0; i < ns; i++) {
        const double sa = c0 + (c1 - c0) * i / ns, sb = c0 + (c1 - c0) * (i + 1) / ns;
        const Frame A = frame(sa), B = frame(sb);
        auto run = [&](const std::vector<dvec2>& q, const vec3& col, bool smooth) {
          dvec2 mid(0);
          for (const dvec2& v : q) mid += v / double(q.size());
          auto P = [&](const Frame& F, const dvec2& v) { return vec3(F.p + F.r * v.x + dvec3(0, v.y, 0) - o); };
          for (size_t k = 0; k < q.size(); k++) {
            const dvec2 a = q[k], b = q[(k + 1) % q.size()], ed = b - a;
            dvec2 nn(ed.y, -ed.x);
            if (glm::dot(nn, (a + b) * 0.5 - mid) < 0) nn = -nn;
            auto N = [&](const Frame& F, dvec2 v) { v = glm::normalize(v); return vec3(F.r * v.x + dvec3(0, v.y, 0)); };
            const dvec2 na = smooth ? a - mid : nn, nb = smooth ? b - mid : nn;
            tri(g, P(A, a), P(A, b), P(B, b), N(A, na), N(A, nb), N(B, nb), col);
            tri(g, P(A, a), P(B, b), P(B, a), N(A, na), N(B, nb), N(B, na), col);
          }
        };
        run(rect(tx, tx + 0.200, ty - 0.004, ty + 0.002), cTray, false);
        run(rect(tx + 0.196, tx + 0.202, ty - 0.004, ty + 0.055), cTray, false);
        const double cx[4] = {0.030, 0.074, 0.112, 0.156}, cr[4] = {0.020, 0.017, 0.013, 0.022};
        for (int k = 0; k < 4; k++) {
          std::vector<dvec2> q;
          for (int j = 0; j < 7; j++) q.push_back(dvec2(tx + cx[k] + cr[k] * std::cos(TAU * j / 7), ty + 0.002 + cr[k] * (1 + std::sin(TAU * j / 7))));
          run(q, cCable[k], true);
        }
        prism(g, A, {{tx, ty - 0.085}, {tx + 0.03, ty - 0.085}, {tx + 0.195, ty - 0.022}, {tx + 0.195, ty - 0.004}, {tx, ty - 0.004}}, -0.012, 0.012, cArm, false, true);   // (its console)
      }
      Plat p;
      p.origin = o;
      std::vector<std::pair<Geo, Material>> parts{{g, body}};
      if (!e.idx.empty()) parts.push_back({e, glow});
      p.body = buildModel(dev, parts, "tunnel_lamps");
      p.bmin = o + dvec3(p.body->bmin); p.bmax = o + dvec3(p.body->bmax);
      tris += (g.idx.size() + e.idx.size()) / 3;
      tubes_.push_back(std::move(p));
    }
  }
  // ---- the Legacy Express's: a flat luminaire hung under the crown every 24 m (where Express::tunnelLights has the light), a
  // cable duct along each wall over the walkway, and the rail to hold on to under it
  if (t.express.ok) for (const Span& tn : t.express.tunnels) {
    const Line& E = t.express.line;
    for (double c0 = tn.s0 + 1.5; c0 < tn.s1 - 2; c0 += 96) {
      const double c1 = std::min(tn.s1 - 1.5, c0 + 96);
      const Line::P m = E.at(E.wrap((c0 + c1) / 2));
      const dvec3 o(m.x, m.y, m.z);
      Geo g, e;
      auto frame = [&](double s) {
        const Line::P q = E.at(E.wrap(s)), a = E.at(E.wrap(s - 0.7)), b = E.at(E.wrap(s + 0.7));
        return Frame{dvec3(q.x, q.y, q.z), dvec3(-q.dz, 0, q.dx), glm::normalize(dvec3(b.x - a.x, b.y - a.y, b.z - a.z))};
      };
      auto rect = [](double x0, double x1, double y0, double y1) { return std::vector<dvec2>{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; };
      for (double s = std::ceil(c0 / 24) * 24; s < c1; s += 24) {
        if (s < tn.s0 + 5 || s > tn.s1 - 5) continue;
        const Frame F = frame(s);
        drawn(g, o, F, {{-0.30, 6.44}, {0.30, 6.44}, {0.24, 6.56}, {-0.24, 6.56}}, -0.80, 0.80, cTub, false, true);
        drawn(e, o, F, rect(-0.26, 0.26, 6.405, 6.442), -0.76, 0.76, cGlass, false, true);
        for (double z : {-0.55, 0.55}) for (double x : {-0.18, 0.18}) drawn(g, o, F, rect(x - 0.012, x + 0.012, 6.54, 7.02), z - 0.012, z + 0.012, cArm, false, false);
        lamps++;
      }
      const int ns = std::max(1, int(std::ceil((c1 - c0) / 6)));
      for (int i = 0; i < ns; i++) {
        const Frame A = frame(c0 + (c1 - c0) * i / ns), B = frame(c0 + (c1 - c0) * (i + 1) / ns);
        Frame F = A; F.f = B.p - A.p;   // (one length reaches to the next: z 0 .. 1)
        for (double k : {-1.0, 1.0}) {
          drawn(g, o, F, rect(k * 5.58 - 0.09, k * 5.58 + 0.09, 2.30, 2.44), 0, 1, cTray, false, false);
          drawn(g, o, F, rect(k * 5.60 - 0.022, k * 5.60 + 0.022, 0.93, 0.975), 0, 1, cArm, false, false);
        }
        for (double k : {-1.0, 1.0}) { Frame H = A; drawn(g, o, H, rect(k * 5.65 - 0.05, k * 5.65 + 0.05, 0.92, 0.95), -0.03, 0.03, cArm, false, true); }
      }
      Plat p;
      p.origin = o;
      std::vector<std::pair<Geo, Material>> parts{{g, body}};
      if (!e.idx.empty()) parts.push_back({e, glow});
      p.body = buildModel(dev, parts, "tunnel_lamps");
      p.bmin = o + dvec3(p.body->bmin); p.bmax = o + dvec3(p.body->bmax);
      tris += (g.idx.size() + e.idx.size()) / 3;
      tubes_.push_back(std::move(p));
    }
  }
  SL_INFO("tunnels: %zu luminaires, %zu pieces of cable tray, %zu triangles", lamps, tubes_.size(), tris);
}

void RailSweep::submitTunnelLamps(Renderer& r, const dvec3& cam) {
  for (const Plat& p : tubes_) {
    const double d = glm::length(glm::clamp(cam, p.bmin, p.bmax) - cam);
    if (d > 260 || !r.visible(p.bmin, p.bmax)) continue;
    r.submitModel(*p.body, p.origin, mat4(1), nullptr, false, 0, true);
  }
}

} // namespace sl
