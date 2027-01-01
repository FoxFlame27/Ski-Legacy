// see ski_bridges.h
#include "world/ski_bridges.h"
#include "core/log.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "engine/vertex_pack.h"
#include "world/village_ends.h"
#include "world/world.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace sl {

namespace {
struct Site { const char* run; double s0, s1; };
constexpr Site SITES[] = {{"Hasenweg", 2190, 2242}, {"Lärchenweg", 2398, 2484}};   // (tools/pistes/bridge.py SPAN: the same stretches of the line)
// the gallery, in metres from the middle of the two tracks and over the rails (a car: 3.93 out, 4.47 tall)
constexpr double WALL = 5.6, UNDER = 5.05, HAUNCH = 0.85, FOOT = -0.95, WALK = 4.8;
constexpr double PORTAL = 0.6, PARAPET = 0.5, FENCE = 1.05, SIDE = 15.4;   // the portal: its thickness, its parapet over the snow, the fence on it, half its width
constexpr double WIDE = 20;                                                // how far out the snow is kept
// at the village (tools/pistes/ends.py): the gallery from 20 m in front of the tunnel to its mouth, the snow on it and on over the hill
constexpr double REACH = 20, BEHIND = 18, CUTTING = 21, FREE = 30;   // (CUTTING: this far out lies the ground nobody dug in; FREE: the snow is kept as far as this)
constexpr int RUN_X = -94, RUN_Z = -254, RUN_NX = 92, RUN_NZ = 104;   // (the four runs' new ends, on every second metre)
constexpr int RING = 4;                                                    // (points past the cut's edge the deck reaches over the ground)
double ease(double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
float dice(int i, int j) { const uint32_t h = (uint32_t(i) * 374761393u + uint32_t(j) * 668265263u) * 1274126177u; return float((h ^ (h >> 15)) & 0xffff) / 65535.f; }
} // namespace

double SkiBridges::Bridge::at(double x, double z) const {
  const dvec2 d = dvec2(x, z) - mid;
  if (std::fabs(glm::dot(d, a)) > half || std::fabs(glm::dot(d, r)) > wide) return std::numeric_limits<double>::quiet_NaN();
  // (World::meshHeight's triangles)
  const double fx = x * 0.5, fz = z * 0.5, fi = std::floor(fx), fj = std::floor(fz), tx = fx - fi, tz = fz - fj;
  const int i = int(fi), j = int(fj);
  const double hb = node(i + 1, j), hc = node(i, j + 1);
  if (tx + tz <= 1) { const double ha = node(i, j); return ha + (hb - ha) * tx + (hc - ha) * tz; }
  const double hd = node(i + 1, j + 1);
  return hd + (hc - hd) * (1 - tx) + (hb - hd) * (1 - tz);
}

double SkiBridges::snow(double x, double z) const {
  for (const Bridge& b : all_) if (const double h = b.at(x, z); !std::isnan(h)) return h;
  return std::numeric_limits<double>::quiet_NaN();
}

bool SkiBridges::keepsFree(double x, double z) const {
  for (const Bridge& b : all_) {
    const dvec2 d = dvec2(x, z) - b.mid;
    if (std::fabs(glm::dot(d, b.a)) < b.half + 7 && std::fabs(glm::dot(d, b.r)) < (b.mouth ? 20 : b.wide - 1)) return true;
  }
  return false;
}

std::vector<Span> SkiBridges::spans() const {
  std::vector<Span> out;
  for (const Bridge& b : all_) out.push_back({b.s0 - PORTAL, b.end + (b.mouth ? 0 : PORTAL)});
  return out;
}

bool SkiBridges::mouth(dvec3& p, dvec2& out) const {
  for (const Bridge& b : all_) if (b.mouth && line_) { const Line::P q = line_->at(b.s0 - PORTAL); p = {q.x, q.y, q.z}; out = -b.a; return true; }
  return false;
}

void SkiBridges::findRuns(const Transport& t) {
  line_ = nullptr; runs_.clear();
  if (!t.express.ok) return;
  line_ = &t.express.line;
  const std::vector<std::vector<glm::dvec4>> runs = villageEnds();
  runs_.assign(size_t(RUN_NX) * size_t(RUN_NZ), vec2(0));
  for (int j = 0; j < RUN_NZ; j++) for (int i = 0; i < RUN_NX; i++) {
    const dvec2 p(RUN_X + i * 2, RUN_Z + j * 2);
    double most = 0, sum = 0, y = 0;
    for (const auto& q : runs) {
      double d = 1e9, h = 0, half = 0, along = 0, gone = 0;
      for (size_t k = 0; k + 1 < q.size(); k++) {
        const dvec2 a(q[k].x, q[k].y), e = dvec2(q[k + 1].x, q[k + 1].y) - a;
        const double L = glm::length(e), u = std::clamp(glm::dot(p - a, e) / (L * L), 0.0, 1.0), D = glm::length(a + e * u - p);
        if (D < d) { d = D; h = q[k].z + (q[k + 1].z - q[k].z) * u; half = q[k].w + (q[k + 1].w - q[k].w) * u; along = gone + L * u; }
        gone += L;
      }
      const double w = (1 - ease(half - 1, half + 13, d)) * ease(0, 24, along) * (1 - ease(gone - 14, gone, along));   // (out of the run as it was, into the field at the gondola)
      most = std::max(most, w); sum += w * w; y += w * w * h;
    }
    if (most > 0.001) runs_[size_t(j) * RUN_NX + size_t(i)] = vec2(float(most), float(most * y / sum));
  }
}

bool SkiBridges::runAt(double x, double z, double& w, double& y) const {
  const double gx = (x - RUN_X) / 2, gz = (z - RUN_Z) / 2;
  if (runs_.empty() || !(gx >= 0 && gz >= 0 && gx < RUN_NX - 1 && gz < RUN_NZ - 1)) return false;
  const int i = int(gx), j = int(gz);
  const float fx = float(gx - i), fz = float(gz - j);
  auto at = [&](int a, int b) { return runs_[size_t(b) * size_t(RUN_NX) + size_t(a)]; };
  const vec2 v = glm::mix(glm::mix(at(i, j), at(i + 1, j), fx), glm::mix(at(i, j + 1), at(i + 1, j + 1), fx), fz);
  w = v.x; y = v.y;
  return w > 0.002;
}

double SkiBridges::level(double x, double z, double h) const {
  double w = 0, y = 0;
  if (!line_ || !runAt(x, z, w, y)) return h;
  const Line::Near n = line_->nearest(x, z, CUTTING);
  double own = 1;   // (not in the cutting: over it the snow lies on the gallery)
  if (n.d < 18 && n.s < VILLAGE_MOUTH + 8) own = ease(14, 18, n.d);
  return h + (y - h * w) * own;
}

void SkiBridges::plan(const Transport& t, const World& world) {
  all_.clear();
  if (!t.express.ok) return;
  const Line& L = t.express.line;
  auto keep = [&](Bridge& b) {
    const double R = std::hypot(b.half + 4, b.wide + 4);
    b.i0 = int(std::floor((b.mid.x - R) / 2)); b.j0 = int(std::floor((b.mid.y - R) / 2));
    b.nx = int(std::ceil(R)) + 2; b.nz = b.nx;
    b.h.resize(size_t(b.nx) * size_t(b.nz));
    for (int j = 0; j < b.nz; j++) for (int i = 0; i < b.nx; i++) b.h[size_t(j) * size_t(b.nx) + size_t(i)] = float(world.height((b.i0 + i) * 2.0, (b.j0 + j) * 2.0));
  };
  for (const Span& tn : t.express.tunnels) {
    if (std::fabs(tn.s0 - VILLAGE_MOUTH) > 2 || runs_.empty()) continue;
    Bridge b;
    b.mouth = true; b.s0 = tn.s0 - REACH; b.end = tn.s0 + 0.5; b.s1 = tn.s0 + BEHIND; b.half = (b.s1 - b.s0) / 2; b.wide = FREE;
    // (square to the line where the portal stands: the line bends a little, square to its middle the portal's one end stood outside)
    const Line::P m = L.at(b.s0);
    b.a = {m.dx, m.dz}; b.r = {-m.dz, m.dx}; b.mid = dvec2(m.x, m.z) + b.a * b.half; b.rail = L.at((b.s0 + b.s1) / 2).y;
    keep(b);
    // (the cutting was dug into the snow before: filled up again from one side to the other, the lane laid over it)
    double low = 1e9, most = 0;
    std::vector<float> full = b.h;
    for (int j = 0; j < b.nz; j++) for (int i = 0; i < b.nx; i++) {
      const double x = (b.i0 + i) * 2.0, z = (b.j0 + j) * 2.0;
      const Line::Near n = L.nearest(x, z, CUTTING);
      if (n.d >= CUTTING || n.s < b.s0 - 9 || n.s > tn.s0 + 14) continue;
      const Line::P p = L.at(n.s);
      const double lat = (x - p.x) * -p.dz + (z - p.z) * p.dx;
      const double left = world.height(p.x + p.dz * CUTTING, p.z - p.dx * CUTTING), right = world.height(p.x - p.dz * CUTTING, p.z + p.dx * CUTTING);
      float& h = full[size_t(j) * size_t(b.nx) + size_t(i)];
      double y = std::max(double(h), left + (right - left) * (lat + CUTTING) / (2 * CUTTING)), w = 0, lane = 0;
      if (runAt(x, z, w, lane)) y += lane - y * w;
      if (n.d < WALL + 2) { y = std::max(y, p.y + UNDER + 0.5 + 2.4 * ease(tn.s0, tn.s0 + 2, n.s)); if (n.s > b.s0 && n.s < b.end) low = std::min(low, y - p.y); }
      const double at = 1 - ease(tn.s0 + 8, tn.s0 + 14, n.s);   // (from there on the hill is as it was)
      most = std::max(most, std::fabs(y - h) * at);
      h = float(h + (y - h) * at);
    }
    b.h = std::move(full);
    SL_INFO("ski bridge at the village's tunnel: %.0f m of the line, the snow %.1f m over the rails, %.1f m filled up", b.end - b.s0, low, most);
    all_.push_back(std::move(b));
  }
  for (const Site& site : SITES) {
    Bridge b;
    b.s0 = site.s0; b.s1 = b.end = site.s1; b.half = (site.s1 - site.s0) / 2; b.wide = WIDE;
    const Line::P m = L.at((site.s0 + site.s1) / 2);
    b.mid = {m.x, m.z}; b.a = {m.dx, m.dz}; b.r = {-m.dz, m.dx}; b.rail = m.y;
    double low = 1e9;
    for (double s = site.s0; s <= site.s1; s += 2) for (double o = -WALL; o <= WALL; o += WALL / 2) {
      const Line::P p = L.at(s);
      low = std::min(low, world.height(p.x - p.dz * o, p.z + p.dx * o) - p.y);
    }
    if (low < UNDER + 0.5) { SL_INFO("ski bridge on the %s: the snow lies only %.1f m over the rails, none built", site.run, low); continue; }
    keep(b);
    SL_INFO("ski bridge on the %s: %.0f m of the line, the snow %.1f m over the rails", site.run, site.s1 - site.s0, low);
    all_.push_back(std::move(b));
  }
}

void SkiBridges::build(gfx::Device& dev, const Transport& t, const World& world, const Material& concrete) {
  parts_.clear(); decks_.clear(); cols_.clear();
  const Line& L = t.express.line;
  Material con = concrete, wood, white;
  con.vertexColor = true;
  wood.baseColor = vec4(1); wood.vertexColor = true; wood.metallic = 0; wood.roughness = 0.86f;
  white.baseColor = vec4(hexColor("#f1f5fa"), 1); white.metallic = 0; white.roughness = 0.9f;
  const vec3 cCon = hexColor("#cdcac3"), cLow = hexColor("#a29e96"), cUnder = hexColor("#98948c"), cTop = hexColor("#d9d6cf"), cBed = hexColor("#7a746c");
  const dvec3 up(0, 1, 0);
  for (const Bridge& B : all_) {
    const dvec3 o(B.mid.x, B.rail, B.mid.y), a3(B.a.x, 0, B.a.y), r3(B.r.x, 0, B.r.y);
    Geo body, front, boards, caps;
    // a face looking the way `out` points; its picture laid on by the way it looks
    auto face = [&](Geo& g, const dvec3& p0, const dvec3& p1, const dvec3& p2, const dvec3& p3, const dvec3& out, const vec3& c01, const vec3& c23) {
      dvec3 n = glm::cross(p1 - p0, p3 - p0);
      if (glm::length(n) < 1e-9) n = glm::cross(p2 - p1, p3 - p1);
      if (glm::length(n) < 1e-9) return;
      n = glm::normalize(n);
      const bool turn = glm::dot(n, out) < 0;
      if (turn) n = -n;
      const uint32_t k = uint32_t(g.pos.size());
      for (const dvec3& q : {p0, p1, p2, p3}) {
        const double u = glm::dot(q, a3) / 5, v = glm::dot(q, r3) / 5, w = q.y / 5;
        g.pos.push_back(vec3(q)); g.nor.push_back(vec3(n));
        g.uv.push_back(std::fabs(n.y) > 0.7 ? vec2(u, v) : std::fabs(glm::dot(n, r3)) > 0.7 ? vec2(u, w) : vec2(v, w));
      }
      g.col.push_back(c01); g.col.push_back(c01); g.col.push_back(c23); g.col.push_back(c23);
      static constexpr uint32_t A[6] = {0, 1, 2, 0, 2, 3}, Z[6] = {0, 2, 1, 0, 3, 2};
      for (int i = 0; i < 6; i++) g.idx.push_back(k + (turn ? Z[i] : A[i]));
    };
    // a bar between two points (the middle of its lower edge at either end), th thick along the line
    auto bar = [&](Geo& g, const dvec3& p, const dvec3& q, double h, double th, const vec3& c) {
      const dvec3 d = a3 * (th / 2), u(0, h, 0), e = q - p;
      for (int s : {-1, 1}) face(g, p + d * double(s), q + d * double(s), q + d * double(s) + u, p + d * double(s) + u, a3 * double(s), c * 0.88f, c);
      face(g, p - d + u, q - d + u, q + d + u, p + d + u, up, c, c);
      face(g, p - d, q - d, q + d, p + d, -up, c * 0.7f, c * 0.7f);
      face(g, p - d, p + d, p + d + u, p - d + u, -e, c * 0.9f, c); face(g, q - d, q + d, q + d + u, q - d + u, e, c * 0.9f, c);
    };
    auto P = [&](double s, double lat, double y) { const Line::P p = L.at(s); return dvec3(p.x - p.dz * lat, p.y + y, p.z + p.dx * lat) - o; };
    auto A = [&](double s, double lat, double y) { const Line::P p = L.at(s); return dvec3(p.x - p.dz * lat, y, p.z + p.dx * lat) - o; };   // (y: a height of the world)
    const double sa = B.s0 - PORTAL, sb = B.end + (B.mouth ? 0 : PORTAL);

    // ---- the gallery: walls, haunches and slab, a frame every few metres; darker the further in (no sky there)
    const std::array<dvec2, 6> pro = {dvec2(-WALL, FOOT), dvec2(-WALL, UNDER - HAUNCH), dvec2(-WALL + HAUNCH, UNDER), dvec2(WALL - HAUNCH, UNDER), dvec2(WALL, UNDER - HAUNCH), dvec2(WALL, FOOT)};
    const std::array<dvec2, 6> rib = {dvec2(-WALL + 0.18, FOOT), dvec2(-WALL + 0.18, UNDER - HAUNCH - 0.08), dvec2(-WALL + HAUNCH + 0.08, UNDER - 0.2), dvec2(WALL - HAUNCH - 0.08, UNDER - 0.2), dvec2(WALL - 0.18, UNDER - HAUNCH - 0.08), dvec2(WALL - 0.18, FOOT)};
    const std::array<vec3, 6> tone = {cLow * 0.72f, cCon * 0.95f, cUnder, cUnder, cCon * 0.95f, cLow * 0.72f};
    auto dim = [&](double s) { return float(1 - 0.62 * ease(0, 15, B.mouth ? s - sa : std::min(s - sa, sb - s))); };
    const int N = std::max(4, int(std::lround((sb - sa) / 2.65)));
    for (int i = 0; i < N; i++) {
      const double u = sa + (sb - sa) * i / N, v = sa + (sb - sa) * (i + 1) / N, k = (u + v) / 2;
      const float d = dim(k);
      for (size_t e = 0; e + 1 < pro.size(); e++) {
        const dvec2 p = pro[e], q = pro[e + 1], c = (p + q) / 2.0;
        face(body, P(u, p.x, p.y), P(v, p.x, p.y), P(v, q.x, q.y), P(u, q.x, q.y), r3 * -c.x + up * (2.2 - c.y), tone[e] * d, tone[e + 1] * d);
      }
      for (int sd : {-1, 1}) {   // (a kerb along the wall to walk on, the cables under it)
        face(body, P(u, sd * WALK, FOOT), P(v, sd * WALK, FOOT), P(v, sd * WALK, -0.14), P(u, sd * WALK, -0.14), r3 * double(-sd), cLow * (0.7f * d), cCon * (0.85f * d));
        face(body, P(u, sd * WALK, -0.14), P(v, sd * WALK, -0.14), P(v, sd * WALL, -0.14), P(u, sd * WALL, -0.14), up, cCon * (0.8f * d), cLow * (0.75f * d));
      }
      face(body, P(u, -WALK, -0.6), P(v, -WALK, -0.6), P(v, WALK, -0.6), P(u, WALK, -0.6), up, cBed * d, cBed * d);
      if (i == 0) continue;
      const float w = dim(u) * 1.04f;
      for (size_t e = 0; e + 1 < rib.size(); e++) {
        const dvec2 p = rib[e], q = rib[e + 1], p0 = pro[e], q0 = pro[e + 1], c = (p + q) / 2.0;
        face(body, P(u - 0.2, p.x, p.y), P(u + 0.2, p.x, p.y), P(u + 0.2, q.x, q.y), P(u - 0.2, q.x, q.y), r3 * -c.x + up * (2.2 - c.y), tone[e] * w, tone[e + 1] * w);
        for (int sd : {-1, 1}) face(body, P(u + 0.2 * sd, p0.x, p0.y), P(u + 0.2 * sd, p.x, p.y), P(u + 0.2 * sd, q.x, q.y), P(u + 0.2 * sd, q0.x, q0.y), a3 * double(sd), tone[e] * (w * 0.8f), tone[e + 1] * (w * 0.8f));
      }
    }

    if (B.mouth) {
      // (a floor level with the tunnel's slabs over the join: the snowy ground showed through between them, bright white in the dark)
      for (int i = 0; i < 6; i++) { const double u = B.end - 5.5 + i * 2.5, v = u + 2.5; face(body, P(u, -5.68, -0.27), P(v, -5.68, -0.27), P(v, 5.68, -0.27), P(u, 5.68, -0.27), up, cBed * (dim(u) * 0.8f), cBed * (dim(u) * 0.8f)); }
      // (the tunnel is wider and higher than the gallery: what you see of its end from in there)
      const std::array<dvec2, 6> tube = {dvec2(-WALL - 0.8, FOOT), dvec2(-WALL - 0.8, 7.8), dvec2(-WALL + HAUNCH, 7.8), dvec2(WALL - HAUNCH, 7.8), dvec2(WALL + 0.8, 7.8), dvec2(WALL + 0.8, FOOT)};
      for (size_t e = 0; e + 1 < pro.size(); e++) face(body, P(sb, pro[e].x, pro[e].y), P(sb, pro[e + 1].x, pro[e + 1].y), P(sb, tube[e + 1].x, tube[e + 1].y), P(sb, tube[e].x, tube[e].y), a3, cCon * 0.5f, cLow * 0.45f);
    }

    // ---- a portal at either open end: a wall across the cutting with the opening in it, the parapet over the snow, a board fence
    std::vector<double> lat;
    for (double x : {-SIDE, -WALL, -WALL + HAUNCH, WALL - HAUNCH, WALL, SIDE}) {
      if (!lat.empty()) { const double p = lat.back(); const int n = std::max(1, int(std::ceil((x - p) / 1.02))); for (int i = 1; i < n; i++) lat.push_back(p + (x - p) * i / n); }
      lat.push_back(x);
    }
    double fenceTop[2] = {0, 0};
    for (int e = 0; e < (B.mouth ? 1 : 2); e++) {
      const double sd = e ? 1 : -1, si = e ? B.s1 : B.s0, so = si + sd * PORTAL, sm = si + sd * PORTAL / 2;   // (its inner and its outer face, its middle)
      const dvec3 out = a3 * sd;
      // the parapet's line: straight, over all of the snow behind it
      auto lies = [&](double l) { const dvec3 q = A(si - sd * 0.05, l, 0) + o; return B.at(q.x, q.z); };
      double c0 = 0, c1 = 0, n = 0, xx = 0;
      for (double l = -SIDE + 1; l <= SIDE - 1; l += 0.8) { const double y = lies(l); c0 += y; c1 += y * l; xx += l * l; n++; }
      c0 /= n; c1 /= xx;
      double more = 0;
      for (double l = -SIDE + 0.2; l <= SIDE; l += 0.8) more = std::max(more, lies(std::min(l, SIDE - 0.1)) - (c0 + c1 * l) - 0.22);
      auto top = [&](double l) { return c0 + c1 * l + more + PARAPET; };
      auto foot = [&](double l) { double g = 1e9; for (double k : {-0.3, 0.6, 1.5}) { const dvec3 q = A(so + sd * k, l, 0) + o; g = std::min(g, world.height(q.x, q.z)); } return std::min(g - 0.8, top(l) - 0.6); };
      const double rail = L.at(so).y;
      for (size_t i = 0; i + 1 < lat.size(); i++) {
        const double u = lat[i], v = lat[i + 1], k = (u + v) / 2;
        auto low = [&](double l) { return std::fabs(k) > WALL ? foot(l) : rail + UNDER - std::max(0.0, std::fabs(l) - (WALL - HAUNCH)); };
        const double tu = top(u), tv = top(v), bu = low(u), bv = low(v);
        // (the face in two: the lower part damp, a ledge along the slab's height throws a line of shade)
        const double mu = std::max(bu, tu - PARAPET - 0.34), mv = std::max(bv, tv - PARAPET - 0.34);
        face(front, A(so, u, bu), A(so, v, bv), A(so, v, mv), A(so, u, mu), out, std::fabs(k) > WALL ? cLow * 0.86f : cCon * 0.92f, cCon);
        face(front, A(so, u, mu), A(so, v, mv), A(so, v, tv), A(so, u, tu), out, cCon, cCon * 1.03f);
        const double lo = so + sd * 0.09;
        face(front, A(lo, u, mu), A(lo, v, mv), A(lo, v, mv + 0.24), A(lo, u, mu + 0.24), out, cCon, cTop);
        face(front, A(so, u, mu + 0.24), A(so, v, mv + 0.24), A(lo, v, mv + 0.24), A(lo, u, mu + 0.24), up, cTop, cTop);
        face(front, A(so, u, mu), A(so, v, mv), A(lo, v, mv), A(lo, u, mu), -up, cUnder * 0.7f, cUnder * 0.7f);
        face(front, A(si, u, tu - PARAPET - 0.9), A(si, v, tv - PARAPET - 0.9), A(si, v, tv), A(si, u, tu), -out, cCon, cCon);
        // the coping, snow on it
        const double c = so + sd * 0.1, d = si - sd * 0.1, h = 0.13;
        face(front, A(c, u, tu), A(c, v, tv), A(c, v, tv + h), A(c, u, tu + h), out, cTop * 0.95f, cTop);
        face(front, A(d, u, tu), A(d, v, tv), A(d, v, tv + h), A(d, u, tu + h), -out, cTop * 0.95f, cTop);
        face(front, A(c, u, tu + h), A(c, v, tv + h), A(d, v, tv + h), A(d, u, tu + h), up, cTop, cTop);
        face(front, A(so, u, tu), A(so, v, tv), A(c, v, tv), A(c, u, tu), -up, cUnder * 0.7f, cUnder * 0.7f);
        auto pile = [&](size_t q) { return q == 0 || q + 1 == lat.size() ? 0.02 : 0.08 + 0.09 * double(dice(int(q), e + 7)); };
        for (int q = 0; q < 6; q++) {
          auto at = [&](double l, double ly, double ph, int j) { const double w = PI * j / 6; return A(sm + std::cos(w) * 0.36, l, ly + h - 0.01 + std::sin(w) * ph); };
          const dvec3 mid = a3 * std::cos(PI * (q + 0.5) / 6) + up * std::sin(PI * (q + 0.5) / 6);
          face(caps, at(u, tu, pile(i), q), at(v, tv, pile(i + 1), q), at(v, tv, pile(i + 1), q + 1), at(u, tu, pile(i), q + 1), mid, vec3(1), vec3(1));
        }
      }
      for (double l : {-SIDE, SIDE}) face(front, A(so, l, foot(l)), A(si, l, foot(l)), A(si, l, top(l) + 0.13), A(so, l, top(l) + 0.13), r3 * l, cLow, cCon);
      // the fence: larch posts, four boards on the skiers' side, a rail with snow on it
      const int posts = int(std::ceil((SIDE * 2 - 0.5) / 2.1));
      auto on = [&](int k) { return -SIDE + 0.25 + (SIDE * 2 - 0.5) * k / posts; };
      const vec3 larch = hexColor("#80634a"), grey = hexColor("#86796a");
      for (int k = 0; k <= posts; k++) {
        const double l = on(k), y = top(l) + 0.1;
        bar(boards, A(sm, l - 0.065, y), A(sm, l + 0.065, y), FENCE + 0.03, 0.13, glm::mix(larch, grey, dice(k, e)) * 0.86f);
        if (k == posts) break;
        const double m = on(k + 1);
        for (int b = 0; b < 4; b++) {
          const double lift = 0.17 + 0.235 * b;
          bar(boards, A(sm - sd * 0.085, l, top(l) + lift), A(sm - sd * 0.085, m, top(m) + lift), 0.175, 0.038, glm::mix(larch, grey, dice(k * 5 + b, e + 3)) * (0.9f + 0.2f * dice(b, k + 11 * e)));
        }
        bar(boards, A(sm, l, top(l) + 0.13 + FENCE), A(sm, m, top(m) + 0.13 + FENCE), 0.05, 0.2, larch);
        bar(caps, A(sm, l + 0.05, top(l) + 0.18 + FENCE), A(sm, m - 0.05, top(m) + 0.18 + FENCE), 0.035 + 0.03 * double(dice(k, e + 21)), 0.15, vec3(1));
      }
      fenceTop[e] = c0 + more + PARAPET + 0.13 + FENCE;
      // solid: the wings down to the ground, over the opening only the parapet and the fence
      const double rot = -std::atan2(B.a.x, B.a.y);
      auto block = [&](double l0, double l1, double bottom) {
        const dvec3 c = A(sm, (l0 + l1) / 2, 0) + o;
        Collider q;
        q.x = c.x; q.z = c.z; q.hw = (l1 - l0) / 2; q.hd = PORTAL / 2; q.rot = rot; q.top = fenceTop[e] + c1 * (l0 + l1) / 2; q.low = bottom; q.soft = true;
        cols_.push_back(q);
      };
      block(-SIDE, -WALL, -1e30); block(WALL, SIDE, -1e30); block(-WALL, WALL, rail + UNDER);
    }
    for (int sd : {-1, 1}) {   // (its walls, for somebody down on the line)
      const int parts = B.mouth ? 5 : 1;   // (in front of the tunnel the line goes down: in steps)
      for (int k = 0; k < parts; k++) {
        const double u = sa + (sb - sa) * k / parts, v = sa + (sb - sa) * (k + 1) / parts;
        const dvec3 c = P((u + v) / 2, sd * (WALL + 0.4), 0) + o;
        Collider q;
        q.x = c.x; q.z = c.z; q.hw = 0.4; q.hd = (v - u) / 2; q.rot = -std::atan2(B.a.x, B.a.y); q.top = std::min(L.at(u).y, L.at(v).y) + UNDER;
        cols_.push_back(q);
      }
    }
    Part p;
    std::vector<std::pair<Geo, Material>> kinds;
    for (auto& [g, m] : std::initializer_list<std::pair<Geo*, const Material*>>{{&body, &con}, {&front, &con}, {&boards, &wood}, {&caps, &white}}) if (!g->empty()) kinds.push_back({std::move(*g), *m});
    p.body = buildModel(dev, kinds, "ski bridge");
    p.origin = o;
    const double R = std::hypot(B.half + 2, SIDE + 1);
    p.bmin = o - dvec3(R, 4, R); p.bmax = o + dvec3(R, B.mouth ? 16 : 12, R);
    parts_.push_back(std::move(p));

    // ---- the deck's snow: the ground's own triangles where the cut has taken them away and a few points past its edge (the
    // same light and grooming as beside them, so no line shows), as far as the portals
    constexpr int F = 12;
    std::vector<int> ring(size_t(B.nx) * size_t(B.nz), 99);
    auto id = [&](int i, int j) { return size_t(j) * size_t(B.nx) + size_t(i); };
    for (int j = 0; j < B.nz; j++) for (int i = 0; i < B.nx; i++) if (B.h[id(i, j)] - world.height((B.i0 + i) * 2.0, (B.j0 + j) * 2.0) > 0.03) ring[id(i, j)] = 0;
    for (int k = 1; k <= RING; k++)
      for (int j = 0; j < B.nz; j++) for (int i = 0; i < B.nx; i++) if (ring[id(i, j)] == 99)
        for (int q = 0; q < 9; q++) { const int x = i + q % 3 - 1, z = j + q / 3 - 1; if (x >= 0 && z >= 0 && x < B.nx && z < B.nz && ring[id(x, z)] == k - 1) { ring[id(i, j)] = k; break; } }
    using V = std::array<float, F>;
    auto vertex = [&](int i, int j) {
      auto H = [&](int x, int z) { return double(B.node(B.i0 + x, B.j0 + z)); };
      const double wx = (B.i0 + i) * 2.0, wz = (B.j0 + j) * 2.0, h = H(i, j);
      const dvec3 n = glm::normalize(dvec3(H(i - 1, j) - H(i + 1, j), 4, H(i, j - 1) - H(i, j + 1)));
      const double slope = std::sqrt(std::max(0.0, 1 - n.y * n.y)) / std::max(n.y, 0.05);
      double forest = std::max(world.forest(wx, wz, h, slope), world.groves(wx, wz, h, slope, CorridorHit{})), g = 0, dx = 0, dz = 0, made = 0, trod = 0;
      if (const CorridorHit c = world.runAt(wx, wz); c.any && c.groomed) {   // (Terrain::build)
        g = 1 - std::clamp((c.d + 3) / 6, 0.0, 1.0); forest *= 1 - g;
        const double m = 4 + std::clamp(c.lat, -100.0, 100.0) / 50;
        dx = c.dx * m; dz = c.dz * m; made = 1 - ease(16, 28, c.d);
      }
      if (const double field = world.fieldAt(wx, wz); field < 40) {   // (the trodden place at the gondola runs on over it: a light strip stood out in the lane)
        trod = 1 - ease(-26, 10, field + 8 * std::sin(wx * 0.071 + wz * 0.043) + 6 * std::sin(wz * 0.113 - wx * 0.031));
        if (world.padInfluence(wx, wz) > 0.02) { trod = std::max(trod, 1 - ease(0, 30, field)); forest = 0; }
        forest *= 1 - trod;
        made = std::max(made, 1 - ease(16, 28, field));
        if (dx == 0 && dz == 0) dx = 1;
      } else if (const double pad = world.padInfluence(wx, wz); pad > 0.02 && pad > g) { g = std::min(1.0, pad * 1.5); forest = 0; if (dx == 0 && dz == 0) dx = 1; }
      const double mx = H(i - 4, j) - H(i + 4, j), mz = H(i, j - 4) - H(i, j + 4);
      const int k = ring[id(i, j)];
      return V{float(wx - o.x), float(h + (k <= 1 ? 0.025 : k == 2 ? 0.02 : k == 3 ? 0.01 : -0.03)), float(wz - o.z), float(n.x), float(n.y), float(n.z), float(forest), float(g), float(dx), float(dz),
               float(1 - 16 / std::sqrt(mx * mx + 256 + mz * mz)), float(0.5 * std::max(made, std::min(1.0, trod * 4)) + 0.5 * trod)};
    };
    std::vector<float> verts;
    std::vector<uint32_t> idx;
    auto side = [&](const V& v, int e) { const double s = v[0] * B.a.x + v[2] * B.a.y; return (e ? B.half - s : B.half + s) - 0.02; };   // (> 0: between the portals)
    auto put = [&](const V& A0, const V& B0, const V& C0) {
      std::vector<V> poly = {A0, B0, C0};
      for (int e = 0; e < 2 && !poly.empty(); e++) {
        std::vector<V> in;
        for (size_t k = 0; k < poly.size(); k++) {
          const V &p = poly[k], &q = poly[(k + 1) % poly.size()];
          const double u = side(p, e), v = side(q, e);
          if (u >= 0) in.push_back(p);
          if ((u >= 0) != (v >= 0)) { V m; const float f = float(u / (u - v)); for (int c = 0; c < F; c++) m[size_t(c)] = p[size_t(c)] + (q[size_t(c)] - p[size_t(c)]) * f; in.push_back(m); }
        }
        poly.swap(in);
      }
      if (poly.size() < 3) return;
      const uint32_t k = uint32_t(verts.size() / F);
      for (const V& v : poly) verts.insert(verts.end(), v.begin(), v.end());
      for (uint32_t i = 1; i + 1 < poly.size(); i++) { idx.push_back(k); idx.push_back(k + i); idx.push_back(k + i + 1); }
    };
    for (int j = 0; j + 1 < B.nz; j++) for (int i = 0; i + 1 < B.nx; i++) {
      if (std::min({ring[id(i, j)], ring[id(i + 1, j)], ring[id(i, j + 1)], ring[id(i + 1, j + 1)]}) >= RING) continue;
      if (std::fabs(((B.i0 + i) * 2.0 + 1 - B.mid.x) * B.a.x + ((B.j0 + j) * 2.0 + 1 - B.mid.y) * B.a.y) > B.half + 2) continue;
      const V p = vertex(i, j), q = vertex(i + 1, j), s = vertex(i, j + 1), u = vertex(i + 1, j + 1);
      put(p, s, q); put(q, s, u);
    }
    if (idx.empty()) continue;
    Deck d;
    d.origin = dvec3(o.x, 0, o.z);
    d.lo = dvec3(1e30); d.hi = dvec3(-1e30);
    for (size_t k = 0; k < verts.size(); k += F) { const dvec3 w = d.origin + dvec3(verts[k], verts[k + 1], verts[k + 2]); d.lo = glm::min(d.lo, w); d.hi = glm::max(d.hi, w); }
    const PackedVerts pv = packGround(verts.data(), verts.size() / F, F);
    d.vbo = dev.createBuffer(gfx::BufferUsage::Vertex, pv.data.data(), pv.data.size());
    d.ibo = dev.createIndices(idx.data(), idx.size());
    d.vi = dev.createVertexInput(pv.layout, {d.vbo}, d.ibo);
    d.count = uint32_t(idx.size());
    decks_.push_back(d);
  }
}

void SkiBridges::submit(Renderer& r, const dvec3& cam) const {
  for (const Part& p : parts_) {
    const double d = glm::length(glm::clamp(cam, p.bmin, p.bmax) - cam);
    if (d < 3500 && r.visible(p.bmin, p.bmax)) r.submitModel(*p.body, p.origin, mat4(1), nullptr, d < 700);
  }
  for (const Deck& d : decks_) {
    const double far = glm::length(glm::clamp(cam, d.lo, d.hi) - cam);
    if (far < 9000 && r.visible(d.lo, d.hi)) r.submitTerrain(d.vi, d.count, d.origin, far < 700, true, d.lo, d.hi);
  }
}

} // namespace sl
