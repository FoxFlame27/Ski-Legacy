// see viaducts.h
#include "world/viaducts.h"
#include "core/log.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace sl {

namespace {
constexpr double DECK = 0.55;          // top of rail -> the deck's top (expresstrack.js)
constexpr double IN = 8.1;             // the pylon legs' inner face, from the middle of the two tracks
constexpr double HIGH = 58;            // a stretch higher than this hangs on cables; lower: piers
constexpr double GIRDER = 3.0;         // the hung girder's depth under the deck's top
constexpr double STAY = 11.5, STAY_LAT = 7.0;

// a leg `h` metres tall below the deck: how wide (across) and deep (half, along) it is at its foot
double legW(double h) { return 2.7 + 0.017 * h; }
double legD(double h) { return 2.4 + 0.0125 * h; }

// one level of a shaft: a rectangle [x0, x1] x [-d, d] seen from above, its corners cut, a shallow channel down the
// middle of three of its faces (it gives the great plain faces a shadow line); counter-clockwise seen from below
std::vector<dvec2> outline(double x0, double x1, double d, bool mirror) {
  const double w = x1 - x0, c = std::min(0.5, w * 0.14), r = std::min(0.42, w * 0.11), m0 = x0 + w * 0.32, m1 = x0 + w * 0.68, e = d * 0.42;
  std::vector<dvec2> p = {{x0, -d + c}, {x0, d - c}, {x0 + c, d}, {m0, d}, {m0 + r, d - r}, {m1 - r, d - r}, {m1, d}, {x1 - c, d}, {x1, d - c},
                          {x1, e}, {x1 - r, e - r}, {x1 - r, -e + r}, {x1, -e}, {x1, -d + c}, {x1 - c, -d}, {m1, -d}, {m1 - r, -d + r}, {m0 + r, -d + r}, {m0, -d}, {x0 + c, -d}};
  if (mirror) { for (dvec2& q : p) q.x = -q.x; std::reverse(p.begin(), p.end()); }
  return p;
}
void quad(Geo& g, const dvec3& a, const dvec3& b, const dvec3& c, const dvec3& d, vec2 ua, vec2 ub, vec2 uc, vec2 ud, const vec3& lo, const vec3& hi) {
  dvec3 n = glm::cross(b - a, d - a);
  const double l = glm::length(n);
  if (l < 1e-9) { n = glm::cross(c - b, d - b); if (glm::length(n) < 1e-9) return; }
  const vec3 nn = vec3(glm::normalize(n));
  const uint32_t k = uint32_t(g.pos.size());
  for (const dvec3& q : {a, b, c, d}) { g.pos.push_back(vec3(q)); g.nor.push_back(nn); }
  for (const vec2& u : {ua, ub, uc, ud}) g.uv.push_back(u);
  g.col.push_back(lo); g.col.push_back(lo); g.col.push_back(hi); g.col.push_back(hi);
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) g.idx.push_back(k + i);
}
// the skin between two levels (same number of points, their polygon turning so that x cross y looks out)
void skin(Geo& g, const std::vector<dvec2>& a, double ya, const std::vector<dvec2>& b, double yb, const vec3& lo, const vec3& hi) {
  double u = 0;
  for (size_t i = 0; i < a.size(); i++) {
    const size_t j = (i + 1) % a.size();
    const double du = glm::length(a[j] - a[i]);
    quad(g, dvec3(a[i].x, ya, a[i].y), dvec3(a[j].x, ya, a[j].y), dvec3(b[j].x, yb, b[j].y), dvec3(b[i].x, yb, b[i].y),
         vec2(u / 5, ya / 5), vec2((u + du) / 5, ya / 5), vec2((u + du) / 5, yb / 5), vec2(u / 5, yb / 5), lo, hi);
    u += du;
  }
}
void cap(Geo& g, const std::vector<dvec2>& p, double y, const vec3& c) {   // (a level's top: seen from above)
  std::vector<vec2> q;
  for (const dvec2& v : p) q.push_back(vec2(v));
  const uint32_t k = uint32_t(g.pos.size());
  for (const vec2& v : q) { g.pos.push_back(vec3(v.x, y, v.y)); g.nor.push_back(vec3(0, 1, 0)); g.uv.push_back(v / 5.f); g.col.push_back(c); }
  const std::vector<uint32_t> t = triangulate(q);
  for (size_t i = 0; i + 2 < t.size(); i += 3) {
    const vec2 a = q[t[i]], b = q[t[i + 1]], d = q[t[i + 2]];
    const bool up = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x) < 0;   // (x to the right, z towards you: clockwise looks up)
    g.idx.push_back(k + t[i]); g.idx.push_back(k + t[up ? i + 1 : i + 2]); g.idx.push_back(k + t[up ? i + 2 : i + 1]);
  }
}
// a box between x0..x1, z -d..d whose underside is arched (haunches at its ends)
void beam(Geo& g, double x0, double x1, double yTop, double deep, double haunch, double d, const vec3& side, const vec3& under, const vec3& top) {
  const int N = 10;
  auto low = [&](double x) { const double u = (x - (x0 + x1) / 2) / ((x1 - x0) / 2); return yTop - deep - haunch * u * u * u * u; };
  for (int i = 0; i < N; i++) {
    const double a = x0 + (x1 - x0) * i / N, b = x0 + (x1 - x0) * (i + 1) / N, la = low(a), lb = low(b);
    quad(g, {a, la, d}, {b, lb, d}, {b, yTop, d}, {a, yTop, d}, vec2(a / 5, la / 5), vec2(b / 5, lb / 5), vec2(b / 5, yTop / 5), vec2(a / 5, yTop / 5), side, side);
    quad(g, {b, lb, -d}, {a, la, -d}, {a, yTop, -d}, {b, yTop, -d}, vec2(b / 5, lb / 5), vec2(a / 5, la / 5), vec2(a / 5, yTop / 5), vec2(b / 5, yTop / 5), side, side);
    quad(g, {a, la, -d}, {b, lb, -d}, {b, lb, d}, {a, la, d}, vec2(a / 5, 0), vec2(b / 5, 0), vec2(b / 5, d / 2.5), vec2(a / 5, d / 2.5), under, under);
  }
  quad(g, {x0, yTop, d}, {x1, yTop, d}, {x1, yTop, -d}, {x0, yTop, -d}, vec2(x0 / 5, 0), vec2(x1 / 5, 0), vec2(x1 / 5, d / 2.5), vec2(x0 / 5, d / 2.5), top, top);
}
void boxAt(Geo& g, const dvec3& c, const dvec3& h, const vec3& side, const vec3& top) {
  Geo b = boxGeo(float(h.x * 2), float(h.y * 2), float(h.z * 2));
  b.translate(float(c.x), float(c.y), float(c.z));
  b.col.resize(b.pos.size());
  for (size_t i = 0; i < b.pos.size(); i++) b.col[i] = b.nor[i].y > 0.5f ? top : side;
  g.append(b);
}
// a stay: a thin tube with n sides
void tube(Geo& g, const dvec3& a, const dvec3& b, double r, int n, const vec3& col) {
  const dvec3 t = glm::normalize(b - a), u = glm::normalize(glm::cross(t, std::fabs(t.y) < 0.95 ? dvec3(0, 1, 0) : dvec3(1, 0, 0))), v = glm::cross(t, u);
  const uint32_t k = uint32_t(g.pos.size());
  for (const dvec3& e : {a, b}) for (int i = 0; i < n; i++) {
    const double w = 2 * PI * i / n;
    const dvec3 d = u * std::cos(w) + v * std::sin(w);
    g.pos.push_back(vec3(e + d * r)); g.nor.push_back(vec3(d)); g.uv.push_back(vec2(0)); g.col.push_back(col);
  }
  for (uint32_t i = 0; i < uint32_t(n); i++) {
    const uint32_t j = (i + 1) % uint32_t(n), m = uint32_t(n);
    for (uint32_t q : {i, m + i, j, j, m + i, m + j}) g.idx.push_back(k + q);
  }
}
} // namespace

std::vector<Span> Viaducts::tall(const Line& line, const std::vector<Span>& bridges, const World& world) {
  std::vector<Span> out;
  for (const Span& b : bridges) {
    double h = 0;
    for (double s = b.s0; s <= b.s1 && h <= TALL; s += 12) { const Line::P p = line.at(line.wrap(s)); h = std::max(h, p.y - world.height(p.x, p.z)); }
    if (h > TALL) out.push_back(b);
  }
  return out;
}

void Viaducts::plan(const Transport& t, const World& world, const std::function<bool(double, double, double)>& free) {
  ways_.clear(); feet_.clear();
  if (!t.express.ok) return;
  const Line& L = t.express.line;
  // (where the line passes over or beside itself: no foot on the other stretch)
  std::unordered_map<int64_t, std::vector<double>> cells;
  constexpr double CELL = 32;
  auto key = [](int i, int j) { return (int64_t(i) << 32) ^ int64_t(uint32_t(j)); };
  for (double s = 0; s < L.length; s += 6) { const Line::P p = L.at(s); cells[key(int(std::floor(p.x / CELL)), int(std::floor(p.z / CELL)))].push_back(s); }
  auto ownLine = [&](double x, double z, double r, double s) {
    const int ci = int(std::floor(x / CELL)), cj = int(std::floor(z / CELL));
    for (int i = ci - 1; i <= ci + 1; i++) for (int j = cj - 1; j <= cj + 1; j++) {
      auto it = cells.find(key(i, j));
      if (it == cells.end()) continue;
      for (double q : it->second) {
        const double d = std::fabs(q - s), along = std::min(d, L.length - d);
        if (along < 200) continue;
        const Line::P p = L.at(q);
        if (std::hypot(p.x - x, p.z - z) < r + 8) return true;
      }
    }
    return false;
  };
  int pylons = 0, piers = 0, moved = 0;
  double most = 0;
  for (const Span& b : tall(L, t.express.bridges, world)) {
    Way w;
    w.span = b;
    const int n = std::max(2, int((b.s1 - b.s0) / 10) + 1);
    const double st = (b.s1 - b.s0) / (n - 1);
    std::vector<double> H(static_cast<size_t>(n));
    std::vector<int8_t> okLegs(size_t(n), -1), okPier(size_t(n), -1);
    auto at = [&](double s, double lat, double along) { const Line::P p = L.at(L.wrap(s)); return dvec2(p.x - p.dz * lat + p.dx * along, p.z + p.dx * lat + p.dz * along); };
    for (int i = 0; i < n; i++) {
      const double s = b.s0 + i * st, y = L.at(L.wrap(s)).y;
      double g = 1e9;
      for (double lat : {-9.5, 0.0, 9.5}) { const dvec2 q = at(s, lat, 0); g = std::min(g, world.height(q.x, q.y)); }
      H[size_t(i)] = y - g;
    }
    auto clear = [&](int i, bool legs) {
      int8_t& k = (legs ? okLegs : okPier)[size_t(i)];
      if (k < 0) {
        const double s = b.s0 + i * st, h = H[size_t(i)];
        k = 1;
        if (legs) { const double lw = legW(h), r = std::hypot(lw / 2, legD(h)) + 1.5; for (double sd : {-1.0, 1.0}) { const dvec2 q = at(s, sd * (IN + lw / 2), 0); if (!free(q.x, q.y, r) || ownLine(q.x, q.y, r, s)) k = 0; } }
        else { const dvec2 q = at(s, 0, 0); if (!free(q.x, q.y, 4.5) || ownLine(q.x, q.y, 4.5, s)) k = 0; }
      }
      return k == 1;
    };
    // the high stretches (short dips and rises between them don't count)
    std::vector<uint8_t> hi(static_cast<size_t>(n));
    for (int i = 0; i < n; i++) hi[size_t(i)] = H[size_t(i)] > HIGH;
    auto settle = [&](uint8_t what, double shorter) {   // runs of `what` shorter than that become the other
      for (int i = 0; i < n;) {
        int j = i;
        while (j < n && hi[size_t(j)] == hi[size_t(i)]) j++;
        if (hi[size_t(i)] == what && i > 0 && j < n && (j - i) * st < shorter) std::fill(hi.begin() + i, hi.begin() + j, uint8_t(!what));
        i = j;
      }
    };
    settle(0, 170); settle(1, 210);
    for (int i = 0; i < n;) {
      int j = i;
      while (j < n && hi[size_t(j)] == hi[size_t(i)]) j++;
      const int a = i, e = std::min(j, n - 1);
      const double len = (e - a) * st;
      if (hi[size_t(i)] && len > 200) {
        // the pylons: the best of all rows of places, a row's cost its spans' distance from the ideal, its pylons'
        // height, and dearly a place where something is in the way
        const int m = e - a + 1;
        std::vector<double> best(size_t(m), 1e18);
        std::vector<int> from(size_t(m), -2);
        auto side = [](double l) { return l < 75 || l > 235 ? 1e9 : std::pow((l - 150) / 45, 2); };
        auto span = [](double l) { return l < 190 || l > 470 ? 1e9 : std::pow((l - 345) / 62, 2) * 0.7; };
        auto post = [&](int q) { const double h = H[size_t(a + q)]; return 0.35 + std::pow(h / 230, 2) + (clear(a + q, true) ? 0.0 : 60.0); };
        for (int q = 1; q < m - 1; q++) {
          const double c = side(q * st);
          double v = c < 1e8 ? c : 1e18; int f = -1;
          for (int p = std::max(1, q - int(470 / st) - 1); p < q; p++) { const double k = best[size_t(p)] + span((q - p) * st); if (k < v) { v = k; f = p; } }
          if (v < 1e8) { best[size_t(q)] = v + post(q); from[size_t(q)] = f; }
        }
        int last = -1; double v = 1e18;
        for (int q = 1; q < m - 1; q++) { const double k = best[size_t(q)] + side((m - 1 - q) * st); if (k < v) { v = k; last = q; } }
        if (last < 0 || v > 1e8) { last = m / 2; from[size_t(last)] = -1; }   // (too short for the rules: one in its middle)
        std::vector<int> row;
        for (int q = last; q >= 0; q = from[size_t(q)]) { row.push_back(q); if (row.size() > 200) break; }
        std::reverse(row.begin(), row.end());
        if (a > 0) w.posts.push_back({b.s0 + a * st, H[size_t(a)]});
        for (size_t k = 0; k < row.size(); k++) {
          Post p;
          p.s = b.s0 + (a + row[k]) * st; p.h = H[size_t(a + row[k])];
          p.back = k ? (row[k] - row[k - 1]) * st / 2 : row[k] * st;
          p.on = k + 1 < row.size() ? (row[k + 1] - row[k]) * st / 2 : (m - 1 - row[k]) * st;
          p.up = std::clamp(0.42 * std::max(p.back, p.on), 40.0, 100.0);
          if (!clear(a + row[k], true)) { moved++; SL_INFO("viaducts: nothing free for the pylon at %.0f m of the line", p.s); }
          most = std::max(most, p.h);
          w.posts.push_back(p); pylons++;
        }
        if (e < n - 1) w.posts.push_back({b.s0 + e * st, H[size_t(e)]});
        w.hung.push_back({b.s0 + a * st, b.s0 + e * st});
      } else {
        const int k = std::max(1, int(std::lround(len / 48)));
        for (int q = 1; q < k; q++) {
          int c = a + int(std::lround(double(e - a) * q / k));
          for (int off : {0, -1, 1, -2, 2}) if (c + off > a && c + off < e && clear(c + off, false)) { c += off; break; }
          if (!clear(c, false) || H[size_t(c)] < 6.5) continue;
          w.posts.push_back({b.s0 + c * st, H[size_t(c)]}); piers++;
        }
      }
      i = j;
    }
    for (const Post& p : w.posts) {
      if (p.up > 0) { const double lw = legW(p.h); for (double sd : {-1.0, 1.0}) { const dvec2 q = at(p.s, sd * (IN + lw / 2), 0); feet_.push_back({q.x, q.y, std::hypot(lw / 2, legD(p.h)) + 3}); } }
      else { const dvec2 q = at(p.s, 0, 0); feet_.push_back({q.x, q.y, 6.5}); }
    }
    ways_.push_back(std::move(w));
  }
  SL_INFO("viaducts: %zu great ones on %d pylons (the tallest %.0f m under the rails) and %d piers; %d on a place that is taken", ways_.size(), pylons, most, piers, moved);
}

bool Viaducts::keepsFree(double x, double z) const {
  for (const Foot& f : feet_) if (std::fabs(x - f.x) < f.r && std::fabs(z - f.z) < f.r && std::hypot(x - f.x, z - f.z) < f.r) return true;
  return false;
}

void Viaducts::build(gfx::Device& dev, const Transport& t, const World& world, const Material& concrete) {
  parts_.clear(); cols_.clear();
  const Line& L = t.express.line;
  Material con = concrete, steel, red;
  con.vertexColor = true;
  steel.baseColor = vec4(1); steel.vertexColor = true; steel.metallic = 0.25f; steel.roughness = 0.5f;
  red.baseColor = vec4(0.5f, 0.02f, 0.02f, 1); red.roughness = 0.4f; red.metallic = 0; red.emissive = vec3(6.0f, 0.18f, 0.10f); red.emissiveNight = vec2(0.25f, 1.0f);
  const vec3 cCon = hexColor("#cdcac3"), cLow = hexColor("#a9a59d"), cUnder = hexColor("#8f8c85"), cTop = hexColor("#d9d6cf"), cSnow = hexColor("#eef2f8"), cStay = hexColor("#e4e6e8"), cBlock = hexColor("#b9bcc0");
  auto put = [&](const std::vector<std::pair<Geo, Material>>& g, const dvec3& o, const mat4& local, double far, const char* name) {
    Part p;
    p.body = buildModel(dev, g, name);
    p.origin = o; p.local = local; p.far = far;
    p.bmin = dvec3(1e30); p.bmax = dvec3(-1e30);
    for (const auto& [q, m] : g) for (const vec3& v : q.pos) { const dvec3 w = o + dvec3(mat3(local) * v); p.bmin = glm::min(p.bmin, w); p.bmax = glm::max(p.bmax, w); }
    parts_.push_back(std::move(p));
  };
  for (const Way& w : ways_) {
    // ---- the deck, in 400 m lengths: the parapets and the top as ever; hung: a flat box with a ledge for the stays, else the deeper girder
    for (double c0 = w.span.s0 - 1; c0 < w.span.s1 + 1 - 0.01; c0 += 400) {
      const double c1 = std::min(w.span.s1 + 1, c0 + 400);
      const Line::P m = L.at(L.wrap((c0 + c1) / 2));
      const dvec3 o(m.x, m.y, m.z);
      Geo g;
      std::vector<double> cuts{c0, c1};
      for (const Span& h : w.hung) for (double s : {h.s0, h.s1}) if (s > c0 && s < c1) cuts.push_back(s);
      std::sort(cuts.begin(), cuts.end());
      for (size_t k = 0; k + 1 < cuts.size(); k++) {
        const double a = cuts[k], b = cuts[k + 1], mid = (a + b) / 2;
        if (b - a < 0.05) continue;
        bool hung = false;
        for (const Span& h : w.hung) hung |= mid > h.s0 && mid < h.s1;
        struct P2 { double x, y; vec3 c; };
        std::vector<P2> sec;
        if (hung) sec = {{-6.6, 0.7, cSnow}, {-6.25, 0.7, cCon}, {-6.25, -DECK, cTop}, {6.25, -DECK, cCon}, {6.25, 0.7, cSnow}, {6.6, 0.7, cCon}, {6.6, -0.35, cSnow}, {7.35, -0.55, cCon}, {7.35, -1.05, cCon},
                         {3.4, -DECK - GIRDER, cUnder}, {-3.4, -DECK - GIRDER, cCon}, {-7.35, -1.05, cCon}, {-7.35, -0.55, cSnow}, {-6.6, -0.35, cCon}};
        else sec = {{-6.6, 0.7, cSnow}, {-6.25, 0.7, cCon}, {-6.25, -DECK, cTop}, {6.25, -DECK, cCon}, {6.25, 0.7, cSnow}, {6.6, 0.7, cCon}, {6.6, -1.0, cUnder}, {3.5, -1.65, cCon}, {2.75, -DECK - 3.6, cUnder},
                    {-2.75, -DECK - 3.6, cCon}, {-3.5, -1.65, cUnder}, {-6.6, -1.0, cCon}};
        const int N = std::max(1, int(std::ceil((b - a) / 10)));
        auto at = [&](double s, const P2& q) { const Line::P p = L.at(L.wrap(s)); return dvec3(p.x - p.dz * q.x, p.y + q.y, p.z + p.dx * q.x) - o; };
        for (int i = 0; i < N; i++) {
          const double sa = a + (b - a) * i / N, sb = a + (b - a) * (i + 1) / N;
          double u = 0;
          for (size_t e = 0; e < sec.size(); e++) {
            const P2 &p = sec[e], &q = sec[(e + 1) % sec.size()];
            const double du = std::hypot(q.x - p.x, q.y - p.y);
            // (seen along the line x is to the right: from p to q with the outside on the left)
            quad(g, at(sa, p), at(sa, q), at(sb, q), at(sb, p), vec2(u / 5, sa / 5), vec2((u + du) / 5, sa / 5), vec2((u + du) / 5, sb / 5), vec2(u / 5, sb / 5), p.c, p.c);
            u += du;
          }
        }
        if (hung) for (const Post& p : w.posts) if (p.up > 0) for (int sd : {-1, 1}) {   // (the stays' anchor blocks on the ledge)
          const double reach = sd < 0 ? p.back : p.on;
          const int ns = int((reach - 24) / STAY) + 1;
          for (int i = 0; i < ns; i++) {
            const double s = p.s + sd * (16 + (reach - 24) * (ns > 1 ? double(i) / (ns - 1) : 0));
            if (s < a || s >= b) continue;
            const Line::P q = L.at(L.wrap(s));
            for (double lat : {-STAY_LAT, STAY_LAT}) {
              Geo x = boxGeo(0.55f, 0.75f, 1.5f);
              x.col.assign(x.pos.size(), cBlock);
              x.rotateY(float(std::atan2(q.dx, q.dz)));
              const dvec3 c = dvec3(q.x - q.dz * lat, q.y - 0.2, q.z + q.dx * lat) - o;
              x.translate(float(c.x), float(c.y), float(c.z));
              g.append(x);
            }
          }
        }
      }
      put({{std::move(g), con}}, o, mat4(1), 1e9, "viaduct deck");
    }
    // ---- the two ends: a wall into the hillside
    for (int k = 0; k < 2; k++) {
      const Line::P q = L.at(L.wrap(k ? w.span.s1 : w.span.s0));
      const double yaw = std::atan2(-q.dx, -q.dz);   // (x to the right of the line, z back along it)
      double g0 = 1e9;
      for (double lat : {-6.0, 0.0, 6.0}) g0 = std::min(g0, world.height(q.x - q.dz * lat, q.z + q.dx * lat));
      const double top = -DECK + 0.05, bot = std::min(g0 - q.y, top - 3.6) - 3, in = k ? -1 : 1;
      Geo g;
      boxAt(g, {0, (top + bot) / 2, in * 3.0}, {7.0, (top - bot) / 2, 3.6}, cLow, cTop);
      for (double sd : {-1.0, 1.0}) boxAt(g, {sd * 7.3, (top + 0.8 + bot) / 2, in * 5}, {0.45, (top + 0.8 - bot) / 2, 5.5}, cCon, cSnow);
      put({{std::move(g), con}}, dvec3(q.x, q.y, q.z), glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)), 9000, "viaduct abutment");
    }
    // ---- the piers and the pylons
    for (const Post& p : w.posts) {
      const Line::P q = L.at(L.wrap(p.s));
      const double yaw = std::atan2(-q.dx, -q.dz);
      const dvec3 o(q.x, q.y, q.z);
      const mat4 local = glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0));
      auto world2 = [&](double x, double z) { return dvec2(q.x - q.dz * x - q.dx * z, q.z + q.dx * x - q.dz * z); };
      auto ground = [&](double x, double z, double a, double b, double& lo, double& hi) {
        lo = 1e9; hi = -1e9;
        for (double i : {-1.0, 0.0, 1.0}) for (double j : {-1.0, 0.0, 1.0}) { const dvec2 v = world2(x + i * a, z + j * b); const double h = world.height(v.x, v.y) - q.y; lo = std::min(lo, h); hi = std::max(hi, h); }
      };
      auto collide = [&](double x, double hw, double hd, double top) { const dvec2 v = world2(x, 0); Collider c; c.x = v.x; c.z = v.y; c.hw = hw; c.hd = hd; c.rot = -yaw; c.top = q.y + top; cols_.push_back(c); };
      Geo g, stays, lamp;
      if (p.up <= 0) {   // a pier: one tapered shaft and a head as wide as the girder
        const double a1 = 2.5 + p.h * 0.028, b1 = 1.3 + p.h * 0.016;
        double lo, hi;
        ground(0, 0, a1, b1, lo, hi);
        const double top = -DECK - (GIRDER + 0.6), head = top - 2.4;
        boxAt(g, {0, (hi + 0.5 + lo - 3) / 2, 0}, {a1 + 1.4, (hi + 0.5 - lo + 3) / 2, b1 + 1.4}, cLow, cSnow);
        skin(g, outline(-a1, a1, b1, false), lo - 1, outline(-2.6, 2.6, 1.35, false), head, cLow, cCon);
        skin(g, outline(-2.6, 2.6, 1.35, false), head, outline(-3.7, 3.7, 1.6, false), top, cCon, cCon);
        cap(g, outline(-3.7, 3.7, 1.6, false), top, cTop);
        collide(0, a1, b1, top);
        put({{std::move(g), con}}, o, local, 14000, "viaduct pier");
        continue;
      }
      const double up = p.up, wB = legW(p.h), dB = legD(p.h), joint = up * 0.64, foot = -p.h;
      const double under = -DECK - GIRDER - 0.12;
      for (int sd : {-1, 1}) {
        double lo, hi;
        ground(sd * (IN + wB / 2), 0, wB / 2 + 1, dB + 1, lo, hi);
        boxAt(g, {sd * (IN + wB / 2), (hi + 0.6 + lo - 4) / 2, 0}, {wB / 2 + 1.7, (hi + 0.6 - lo + 4) / 2, dB + 1.7}, cLow, cSnow);
        // below the deck: its inner face plumb, the outer ones coming in to the top
        const double bot = lo - 2, h = -1 - bot;
        const int N = std::max(1, int(std::ceil(h / 45)));
        for (int i = 0; i < N; i++) {
          const double u0 = double(i) / N, u1 = double(i + 1) / N, w0 = wB + (2.7 - wB) * u0, w1 = wB + (2.7 - wB) * u1, d0 = dB + (2.4 - dB) * u0, d1 = dB + (2.4 - dB) * u1;
          skin(g, outline(IN, IN + w0, d0, sd < 0), bot + h * u0, outline(IN, IN + w1, d1, sd < 0), bot + h * u1, glm::mix(cLow, cCon, float(std::min(1.0, u0 * 3))), glm::mix(cLow, cCon, float(std::min(1.0, u1 * 3))));
        }
        collide(sd * (IN + wB / 2), wB / 2, dB, foot / 2);
        collide(sd * (IN + (wB + 2.7) / 4), (wB + 2.7) / 4, (dB + 2.4) / 2, joint);
        // above it: leaning in until the two meet
        const int M = 4;
        for (int i = 0; i < M; i++) {
          auto lev = [&](double u) { const double y = -1 + (joint + 1) * u, c = (IN + 1.35) * (1 - u) + 1.3 * u; return std::make_tuple(y, c - 1.35 + 0.05 * u, c + 1.35 - 0.05 * u, 2.4 - 0.25 * u); };
          const auto [y0, a0, b0, d0] = lev(double(i) / M);
          const auto [y1, a1, b1, d1] = lev(double(i + 1) / M);
          skin(g, outline(a0, b0, d0, sd < 0), y0, outline(a1, b1, d1, sd < 0), y1, cCon, cCon);
        }
      }
      // the mast both legs become, its top
      skin(g, outline(-2.62, 2.62, 2.15, false), joint - 1.2, outline(-1.55, 1.55, 1.75, false), up, cCon, cTop);
      cap(g, outline(-1.55, 1.55, 1.75, false), up, cSnow);
      boxAt(lamp, {0, up + 0.75, 0}, {0.42, 0.42, 0.42}, vec3(1), vec3(1));
      boxAt(g, {0, up + 0.16, 0}, {0.8, 0.18, 0.8}, cBlock, cBlock);
      // the beams between the legs: one under the girder, then every so often down to the valley
      beam(g, -IN - 0.6, IN + 0.6, under, 2.6, 2.2, 2.0, cCon, cUnder, cTop);
      const int B = p.h > 95 ? int((p.h - 40) / 72) : 0;
      for (int i = 1; i <= B; i++) {
        const double y = under - (p.h - 30) * i / (B + 0.45), u = std::clamp((y + p.h) / p.h, 0.0, 1.0);
        beam(g, -IN - 0.6, IN + 0.6, y, 3.4 + (1 - u) * 1.8, 2.6 + (1 - u) * 1.2, (dB + (2.4 - dB) * u) * 0.72, cCon, cUnder, cSnow);
      }
      // the stays: a fan to both sides in two planes, none of them through where the trains run
      const double cy = std::cos(yaw), sy = std::sin(yaw);
      for (int sd : {-1, 1}) {
        const double reach = sd < 0 ? p.back : p.on;
        const int ns = int((reach - 24) / STAY) + 1;
        const double dy = std::min(2.3, (up - 4 - joint - 1) / std::max(1, ns));
        for (int i = 0; i < ns; i++) {
          const double s = p.s + sd * (16 + (reach - 24) * (ns > 1 ? double(i) / (ns - 1) : 0));
          const Line::P e = L.at(L.wrap(s));
          for (double lat : {-STAY_LAT, STAY_LAT}) {
            const dvec3 v = dvec3(e.x - e.dz * lat, e.y - 0.1, e.z + e.dx * lat) - o, b(v.x * cy - v.z * sy, v.y, v.x * sy + v.z * cy);   // (into the pylon's own space)
            const dvec3 a(lat > 0 ? 0.95 : -0.95, up - 3 - (ns - 1 - i) * dy, -sd * 1.5);
            bool in = false;
            for (double u = 0.3; u < 0.995 && !in; u += 0.02) {
              const dvec3 m = glm::mix(a, b, u), wd = o + dvec3(m.x * cy + m.z * sy, m.y, -m.x * sy + m.z * cy);
              const Line::Near k = L.nearest(wd.x, wd.z, 12);
              if (k.d > 6) continue;
              const Line::P r = L.at(k.s);
              in = std::fabs((wd.x - r.x) * -r.dz + (wd.z - r.z) * r.dx) < 4.6 && wd.y - r.y < 6.2;
            }
            if (!in) tube(stays, a, b, 0.13, 5, cStay);
          }
        }
      }
      put({{std::move(g), con}, {std::move(lamp), red}}, o, local, 1e9, "viaduct pylon");
      put({{std::move(stays), steel}}, o, local, 4200, "viaduct stays");
    }
  }
  SL_INFO("viaducts: %zu parts, %zu solid", parts_.size(), cols_.size());
}

void Viaducts::addColliders(std::vector<Collider>& out) const { out.insert(out.end(), cols_.begin(), cols_.end()); }

void Viaducts::submit(Renderer& r, const dvec3& cam) const {
  for (const Part& p : parts_) {
    const double d = glm::length(glm::clamp(cam, p.bmin, p.bmax) - cam);
    if (d > p.far || !r.visible(p.bmin, p.bmax)) continue;
    r.submitModel(*p.body, p.origin, p.local, nullptr, d < 1200);
  }
}

} // namespace sl
