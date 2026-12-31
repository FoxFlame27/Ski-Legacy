#include "world/piste_edges.h"
#include "world/lift_lanes.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sl {
namespace {
constexpr double STEP = 2;                          // a run is looked at every so many metres
constexpr double POLE_OUT = 0.55, NET_OUT = 1.0;    // how far beyond the groomed edge they stand
constexpr double POST = 2;                          // a net's posts
constexpr float POLE_H = 1.95f, NET_H = 1.9f;
constexpr double POLE_NEAR = 45, POLE_MID = 170, POLE_FAR = 760, NET_FAR = 720;
const char* const COLOUR[4] = {"#1f9d4a", "#1a57c8", "#cf1f22", "#15171a"};
const char* const ORANGE = "#ff5a10";

int64_t cell(double x, double z, double g) { return (int64_t(std::floor(x / g)) << 32) ^ (int64_t(std::floor(z / g)) & 0xffffffffll); }
float noise(uint32_t a, uint32_t b = 0) { uint32_t h = a * 2654435761u ^ (b + 0x9e3779b9u) * 2246822519u; h ^= h >> 15; h *= 3266489917u; h ^= h >> 13; return float(h & 0xffffff) / float(0x1000000); }

gfx::Texture upload(gfx::Device& dev, Canvas2D& g, gfx::Wrap wrap) {
  const auto& px = g.pixels();
  const int W = g.width(), H = g.height();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d;
  d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = wrap; d.anisotropy = 8;
  return dev.createTexture(d, f.data());
}
Material plain(const char* name, float rough) { Material m; m.name = name; m.baseColor = vec4(1); m.vertexColor = true; m.roughness = rough; m.metallic = 0; m.shading = 7; return m; }

Geo tube(vec3 a, vec3 b, float r0, float r1, const vec3& c, int sides) {
  Geo g = cylinderGeo(r1, r0, glm::length(b - a), sides);
  const vec3 d = glm::normalize(b - a), up(0, 1, 0);
  const mat4 R = std::fabs(d.y) > 0.9999f ? mat4(1) : glm::rotate(mat4(1), std::acos(d.y), glm::normalize(glm::cross(up, d)));
  g.transform(glm::translate(mat4(1), (a + b) * 0.5f) * R);
  g.col.assign(g.pos.size(), c);
  return g;
}
void quad(Geo& g, const vec3& a, const vec3& b, const vec3& c, const vec3& d, const vec2& u0, const vec2& u1) {   // (a b along the bottom, c d along the top)
  const uint32_t o = uint32_t(g.pos.size());
  const vec3 n = glm::normalize(glm::cross(b - a, d - a));
  g.pos.insert(g.pos.end(), {a, b, c, d}); g.nor.insert(g.nor.end(), 4, n); g.col.insert(g.col.end(), 4, vec3(1));
  g.uv.insert(g.uv.end(), {vec2(u0.x, u0.y), vec2(u1.x, u0.y), vec2(u1.x, u1.y), vec2(u0.x, u1.y)});
  g.idx.insert(g.idx.end(), {o, o + 1, o + 2, o, o + 2, o + 3});
}

/// the runs' groomed ground alone: how far beyond its edge a point lies (inside: < 0), without the lift lines' lanes
struct Ground {
  const World& w;
  std::unordered_map<int64_t, std::vector<int>> grid;
  explicit Ground(const World& world) : w(world) {
    const auto& C = w.corridors();
    for (size_t i = 0; i < C.size(); i++) {
      const CorridorSeg& s = C[i];
      if (s.kind == CorridorKind::Lift || s.field) continue;
      const double r = s.w + 64;
      for (int64_t cx = int64_t(std::floor((std::min(s.ax, s.bx) - r) / 32)); cx <= int64_t(std::floor((std::max(s.ax, s.bx) + r) / 32)); cx++)
        for (int64_t cz = int64_t(std::floor((std::min(s.az, s.bz) - r) / 32)); cz <= int64_t(std::floor((std::max(s.az, s.bz) + r) / 32)); cz++)
          grid[(cx << 32) ^ (cz & 0xffffffffll)].push_back(int(i));
    }
  }
  /// the piece of a run whose middle leads through p in this direction
  const CorridorSeg* own(const dvec2& p, const dvec2& t) const {
    double best = 1.5; const CorridorSeg* seg = nullptr;
    if (auto it = grid.find(cell(p.x, p.y, 32)); it != grid.end()) for (int id : it->second) {
      const CorridorSeg& s = w.corridors()[size_t(id)];
      const double ex = s.bx - s.ax, ez = s.bz - s.az, l2 = ex * ex + ez * ez, u = l2 > 0 ? std::clamp(((p.x - s.ax) * ex + (p.y - s.az) * ez) / l2, 0.0, 1.0) : 0;
      const double d = std::hypot(s.ax + ex * u - p.x, s.az + ez * u - p.y);
      if (d < best && std::fabs(ex * t.x + ez * t.y) > 0.6 * std::sqrt(l2)) { best = d; seg = &s; }
    }
    return seg;
  }
  double out(double x, double z, const CorridorSeg** at = nullptr, bool* island = nullptr) const {
    double best = 1e9; const CorridorSeg* seg = nullptr;
    if (auto it = grid.find(cell(x, z, 32)); it != grid.end()) for (int id : it->second) {
      const CorridorSeg& s = w.corridors()[size_t(id)];
      const double ex = s.bx - s.ax, ez = s.bz - s.az, l2 = ex * ex + ez * ez, t = l2 > 0 ? std::clamp(((x - s.ax) * ex + (z - s.az) * ez) / l2, 0.0, 1.0) : 0;
      const double d = std::hypot(s.ax + ex * t - x, s.az + ez * t - z) - s.w;
      if (d < best) { best = d; seg = &s; }
    }
    // (a lane between a lift and a run: groomed as well, but nobody's own)
    if (const double d = w.laneAt(x, z); d < best) { if (at) *at = nullptr; if (d < best - 0.05 || !seg) return d; best = d; }
    else if (at) *at = seg;
    // (where a stand of trees splits the run it opens a little: the world knows that edge)
    if (seg && best > -30) if (const CorridorHit c = w.runAt(x, z); c.any && c.kind != CorridorKind::Lift) { if (island) *island = std::fabs(c.d - best) > 0.05; best = c.d; }
    return best;
  }
};
} // namespace

void PisteEdges::take(double x, double z, double r) {
  for (int64_t cx = int64_t(std::floor((x - r) / 4)); cx <= int64_t(std::floor((x + r) / 4)); cx++)
    for (int64_t cz = int64_t(std::floor((z - r) / 4)); cz <= int64_t(std::floor((z + r) / 4)); cz++) taken_[(cx << 32) ^ (cz & 0xffffffffll)].push_back({x, z, r});
}
bool PisteEdges::keepsFree(double x, double z) const {
  const auto it = taken_.find(cell(x, z, 4));
  if (it == taken_.end()) return false;
  for (const dvec3& t : it->second) if (const double dx = t.x - x, dz = t.y - z; dx * dx + dz * dz < t.z * t.z) return true;
  return false;
}

void PisteEdges::plan(const World& world, const std::vector<Run>& runs, const std::function<bool(double, double, double)>& free) {
  runs_ = runs; world_ = &world;
  poles_.clear(); numbers_.clear(); nets_.clear(); cols_.clear(); taken_.clear(); poleGrid_.clear();
  segs_.clear();
  for (size_t i = 0; i < world.corridors().size(); i++) {
    const CorridorSeg& s = world.corridors()[i];
    if (s.kind != CorridorKind::Piste || s.w > 24) continue;
    for (int64_t cx = int64_t(std::floor((std::min(s.ax, s.bx) - s.w - 1) / 64)); cx <= int64_t(std::floor((std::max(s.ax, s.bx) + s.w + 1) / 64)); cx++)
      for (int64_t cz = int64_t(std::floor((std::min(s.az, s.bz) - s.w - 1) / 64)); cz <= int64_t(std::floor((std::max(s.az, s.bz) + s.w + 1) / 64)); cz++) segs_[(cx << 32) ^ (cz & 0xffffffffll)].push_back(int(i));
  }
  const Ground ground(world);
  struct Spot { dvec2 at{0}, out{0}, along{0}; bool ok = false; uint8_t need = 0; float wood = 0; double lat = 0; };
  auto wood = [&](double x, double z) {   // (how thick the forest stands there: 0 .. 1)
    const double h = world.pisteHeight(x, z), s = std::hypot(world.pisteHeight(x + 2, z) - h, world.pisteHeight(x, z + 2) - h) / 2;
    return std::max(world.forest(x, z, h, s), world.groves(x, z, h, s, world.corridorAt(x, z)));
  };
  auto crowded = [&](const dvec2& p, double r) {
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++)
      if (auto it = poleGrid_.find(cell(p.x + dx * 16, p.y + dz * 16, 16)); it != poleGrid_.end())
        for (int i : it->second) if (std::hypot(poles_[size_t(i)].at.x - p.x, poles_[size_t(i)].at.z - p.y) < r) return true;
    return false;
  };
  double netLength = 0;
  for (size_t ri = 0; ri < runs.size(); ri++) {
    const Run& run = runs[ri];
    if (run.pts.size() < 2) continue;
    std::vector<double> S(1, 0);
    for (size_t i = 1; i < run.pts.size(); i++) S.push_back(S.back() + glm::length(run.pts[i] - run.pts[i - 1]));
    const double L = S.back();
    auto at = [&](double s) {
      s = std::clamp(s, 0.0, L);
      const size_t k = std::clamp<size_t>(size_t(std::upper_bound(S.begin(), S.end(), s) - S.begin()), 1, S.size() - 1);
      return run.pts[k - 1] + (run.pts[k] - run.pts[k - 1]) * ((s - S[k - 1]) / std::max(1e-6, S[k] - S[k - 1]));
    };
    auto dir = [&](double s, double r) { const dvec2 d = at(s + r) - at(s - r); const double l = glm::length(d); return l > 1e-6 ? d / l : dvec2(0, 1); };
    const int n = int(L / STEP) + 1;
    if (n < 12) continue;
    // ---- the edge on both sides, every STEP metres: where the groomed snow ends there, or that it is open (another
    // run joins, a road, a station)
    std::vector<Spot> E[2];
    for (int side = 0; side < 2; side++) {
      const double sg = side ? 1 : -1;
      std::vector<Spot>& e = E[side];
      e.resize(size_t(n));
      for (int i = 0; i < n; i++) {
        Spot& p = e[size_t(i)];
        const double s = i * STEP;
        const dvec2 c = at(s), t = dir(s, 7), o = dvec2(-t.y, t.x) * sg;   // (+: to the right, looking down)
        p.along = t; p.out = o;
        const CorridorSeg* seg = ground.own(c, t);
        if (!seg) continue;
        double lat = 0, before = 0, d = ground.out(c.x, c.y);
        bool good = false;
        while (d > -1 && lat < 30) { lat += 1; d = ground.out(c.x + o.x * lat, c.y + o.y * lat); }   // (a stand of trees in the middle of the run: its outer edge is meant)
        for (int k = 0; k < 90 && lat < seg->w + 60; k++) {
          before = lat; lat += std::max(0.15, POLE_OUT - d);
          const CorridorSeg* by = nullptr; bool island = false;
          d = ground.out(c.x + o.x * lat, c.y + o.y * lat, &by, &island);
          if (d >= POLE_OUT) {
            for (int m = 0; m < 14; m++) { const double h = (before + lat) / 2; (ground.out(c.x + o.x * h, c.y + o.y * h) >= POLE_OUT ? lat : before) = h; }
            good = true; break;
          }
          // on groomed snow still: this run's own (it opens round a stand of trees, a wider piece begins), or another
          // one running along with it: on to its edge. One that crosses or leaves: the way there stays open.
          if (lat > seg->w + 1 && !by) break;   // (a lift's lane leaves here)
          if (lat > seg->w + 1 && !island && by) {
            const dvec2 b = glm::normalize(dvec2(by->bx - by->ax, by->bz - by->az) + dvec2(1e-9, 0));
            if (std::fabs(glm::dot(b, t)) < 0.72 || lat > seg->w + 26) break;
          }
        }
        p.lat = lat; p.at = c + o * lat;
        p.ok = good && s > 6 && s < L - 6 && free(p.at.x, p.at.y, 0.4);
      }
      // (the inside of a tight bend: the edge does not fold back on itself; no jumps from one place to another)
      for (int i = 1; i < n; i++) {
        const dvec2 d = e[size_t(i)].at - e[size_t(i - 1)].at;
        if (e[size_t(i)].ok && e[size_t(i - 1)].ok && glm::dot(d, e[size_t(i)].along) < 0.15 * STEP) e[size_t(i)].ok = false;
      }
      // ---- what lies beyond it: woods, a drop, the outside of a fast bend
      for (int i = 0; i < n; i += 3) {
        Spot& p = e[size_t(i)];
        if (!p.ok) continue;
        auto H = [&](double k) { return world.pisteHeight(p.at.x + p.out.x * k, p.at.y + p.out.y * k); };
        p.wood = float(std::max(wood(p.at.x + p.out.x * 5, p.at.y + p.out.y * 5), wood(p.at.x + p.out.x * 9, p.at.y + p.out.y * 9)));
        const double h0 = H(0.6), a = h0 - H(4), b = h0 - H(8), c = h0 - H(14), d = h0 - H(22);
        const bool snow = ground.out(p.at.x + p.out.x * 9, p.at.y + p.out.y * 9) < 0;   // (another run right below: nothing to keep you from)
        const double s = i * STEP;
        const dvec2 t0 = dir(s - 22, 7), t1 = dir(s + 22, 7);
        const double turn = std::atan2(t0.x * t1.y - t0.y * t1.x, glm::dot(t0, t1)), up = world.pisteHeight(at(s - 70).x, at(s - 70).y) - world.pisteHeight(at(s).x, at(s).y);   // (> 0: to the right)
        const bool cliff = a > 3.4 || b > 6.6 || c > 11, drop = a > 2.5 || b > 5 || c > 8.4 || d > 13;
        const bool bend = run.diff >= 1 && std::fabs(turn) > (run.diff >= 2 ? 0.55 : 0.8) && (turn > 0) == (side == 0) && s > 70 && up > 70 * (run.diff >= 2 ? 0.2 : 0.26);
        p.need = snow ? 0 : cliff || (drop && p.wood < 0.55) || (bend && p.wood < 0.4 && b > 1.2) ? 1 : 0;
      }
      for (int i = 0; i < n; i++) if (i % 3) {
        const Spot& a = e[size_t(i - i % 3)]; const Spot& b = i - i % 3 + 3 < n ? e[size_t(i - i % 3 + 3)] : a;
        e[size_t(i)].wood = a.ok && b.ok ? (a.wood + b.wood) / 2 : a.ok ? a.wood : b.wood; e[size_t(i)].need = a.need && b.need;
      }
    }
    // ---- the nets: a few metres before the place and after it, no scraps, one line that follows the edge
    for (int side = 0; side < 2; side++) {
      std::vector<Spot>& e = E[side];
      std::vector<uint8_t> on(size_t(n), 0);
      for (int i = 0; i < n; i++) if (e[size_t(i)].need) for (int j = std::max(0, i - 5); j < std::min(n, i + 6); j++) on[size_t(j)] = 1;
      auto spans = [&](uint8_t v, auto&& f) { for (int i = 0; i < n;) { int j = i; while (j < n && on[size_t(j)] == on[size_t(i)]) j++; if (on[size_t(i)] == v) f(i, j); i = j; } };
      spans(0, [&](int a, int b) { if (a > 0 && b < n && b - a < 10) for (int i = a; i < b; i++) on[size_t(i)] = 1; });
      for (int i = 0; i < n; i++) if (!e[size_t(i)].ok || !free(e[size_t(i)].at.x, e[size_t(i)].at.y, 1.6)) on[size_t(i)] = 0;
      spans(1, [&](int a, int b) { if (b - a < 11) for (int i = a; i < b; i++) on[size_t(i)] = 0; });
      spans(1, [&](int a, int b) {
        std::vector<dvec2> P;
        for (int i = a; i < b; i++) {   // (evened out, never inwards onto the snow)
          double lat = 0; int m = 0;
          for (int j = std::max(a, i - 3); j <= std::min(b - 1, i + 3); j++) { lat += e[size_t(j)].lat; m++; }
          const Spot& q = e[size_t(i)];
          P.push_back(q.at + q.out * (std::clamp(lat / m - q.lat, 0.0, 1.0) + NET_OUT - POLE_OUT));
        }
        // its posts stand evenly, both ends turn away from the run
        std::vector<double> A(1, 0);
        for (size_t i = 1; i < P.size(); i++) A.push_back(A.back() + glm::length(P[i] - P[i - 1]));
        const int m = std::max(4, int(std::lround(A.back() / POST)));
        Net net;
        auto add = [&](const dvec2& p, const dvec2& o) { if (ground.out(p.x, p.y) < 0.3) return; net.line.push_back({p.x, world.pisteHeight(p.x, p.y), p.y}); net.out.push_back(o); };
        const dvec2 oa = e[size_t(a)].out, ta = e[size_t(a)].along, ob = e[size_t(b - 1)].out, tb = e[size_t(b - 1)].along;
        add(P.front() - ta * 2.9 + oa * 2.2, oa); add(P.front() - ta * 1.7 + oa * 0.7, oa);
        for (int k = 0; k <= m; k++) {
          const double q = A.back() * k / m;
          const size_t j = std::clamp<size_t>(size_t(std::upper_bound(A.begin(), A.end(), q) - A.begin()), 1, A.size() - 1);
          add(P[j - 1] + (P[j] - P[j - 1]) * ((q - A[j - 1]) / std::max(1e-6, A[j] - A[j - 1])), e[size_t(a) + j - 1].out);
        }
        add(P.back() + tb * 1.7 + ob * 0.7, ob); add(P.back() + tb * 2.9 + ob * 2.2, ob);
        for (const dvec3& p : net.line) take(p.x, p.z, 1.5);
        netLength += A.back();
        nets_.push_back(std::move(net));
      });
      // ---- the poles: one where the edge begins, one where it ends, in between every 12 m on open snow and every 20
      // where the wood stands beside it; not along a net
      auto put = [&](int i) {
        const Spot& p = e[size_t(i)];
        if (crowded(p.at, 6)) return;
        Pole q;
        q.at = {p.at.x, world.pisteHeight(p.at.x, p.at.y), p.at.y}; q.along = p.along;
        const uint32_t k = uint32_t(poles_.size());
        q.yaw = noise(k) * 6.28f; q.lean = (noise(k, 7) - 0.5f) * 0.05f; q.kind = uint8_t(std::clamp(run.diff, 0, 3) * 2 + side);
        poleGrid_[cell(p.at.x, p.at.y, 16)].push_back(int(poles_.size()));
        poles_.push_back(q);
        take(p.at.x, p.at.y, 3.5);   // (no boughs over it)
      };
      for (int i = 0; i < n;) {
        auto clear = [&](int k) { return e[size_t(k)].ok && !on[size_t(k)]; };
        if (!clear(i)) { i++; continue; }
        int j = i; while (j < n && clear(j)) j++;
        if (j - i >= 3) {
          put(i);
          double left = 0;
          for (int k = i + 1; k < j; k++) {
            left += STEP / (e[size_t(k)].wood > 0.45f ? 20 : 12);
            if (left >= 1 && (j - 1 - k) * STEP > 6) { put(k); left = 0; }
          }
          put(j - 1);
        }
        i = j;
      }
    }
    // ---- the run's number, on the right: near its start, then every 230 m
    {
      std::vector<Spot>& e = E[1];
      double next = 24;
      for (int i = 0; i < n; i++) {
        const double s = i * STEP;
        if (s < next || !e[size_t(i)].ok || s > L - 40) continue;
        const Spot& p = e[size_t(i)];
        const dvec2 q = p.at + p.out * 0.35;
        if (!free(q.x, q.y, 1.0) || p.need) continue;
        bool near = false;
        for (const Number& m : numbers_) near = near || (std::fabs(m.at.x - q.x) < 25 && std::fabs(m.at.z - q.y) < 25);
        if (near) continue;
        numbers_.push_back({{q.x, world.pisteHeight(q.x, q.y), q.y}, float(std::atan2(-p.along.x, -p.along.y)), int(ri)});   // (its face up the run)
        take(q.x, q.y, 3.8);
        next = s + 230;
      }
    }
  }
  // ---- the lanes between the lifts and the runs: a pole every 9 m on both sides, in the colour of the run it leads to
  size_t laned = 0;
  for (const LiftLanes::Lane& l : LiftLanes::all()) {
    const std::vector<dvec3>& P = l.line;
    std::vector<double> S(1, 0);
    for (size_t i = 1; i < P.size(); i++) S.push_back(S.back() + std::hypot(P[i].x - P[i - 1].x, P[i].y - P[i - 1].y));
    const double L = S.back(), a = l.top ? 5.5 : 3, b = l.top ? L - 1 : L - 3.5;
    for (int side = 0; side < 2; side++) for (double s = a; s <= b; s += 1.5) {
      const size_t k = std::clamp<size_t>(size_t(std::upper_bound(S.begin(), S.end(), s) - S.begin()), 1, S.size() - 1);
      const double u = (s - S[k - 1]) / std::max(1e-6, S[k] - S[k - 1]);
      const dvec3 c = P[k - 1] + (P[k] - P[k - 1]) * u;
      const dvec2 t = glm::normalize(dvec2(P[k].x - P[k - 1].x, P[k].y - P[k - 1].y)), o = dvec2(-t.y, t.x) * (side ? 1.0 : -1.0), at = dvec2(c.x, c.y) + o * (c.z + POLE_OUT);
      if (ground.out(at.x, at.y) < POLE_OUT - 0.12 || world.runAt(at.x, at.y).d < 0.1 || crowded(at, 8.6) || !free(at.x, at.y, 0.4)) continue;
      Pole q;
      q.at = {at.x, world.height(at.x, at.y), at.y}; q.along = t;
      const uint32_t n = uint32_t(poles_.size());
      q.yaw = noise(n) * 6.28f; q.lean = (noise(n, 7) - 0.5f) * 0.05f; q.kind = uint8_t((l.diff > 3 ? 1 : l.diff) * 2 + side);
      poleGrid_[cell(at.x, at.y, 16)].push_back(int(n));
      poles_.push_back(q); laned++;
      take(at.x, at.y, 3.5);
    }
  }
  for (const Net& t : nets_) for (size_t i = 0; i + 1 < t.line.size(); i += 2) {
    const dvec3 a = t.line[i], b = t.line[std::min(i + 2, t.line.size() - 1)];
    Collider k; k.x = (a.x + b.x) / 2; k.z = (a.z + b.z) / 2; k.hw = std::hypot(b.x - a.x, b.z - a.z) / 2; k.hd = 0.14; k.rot = std::atan2(b.z - a.z, b.x - a.x);
    k.top = std::max(a.y, b.y) + double(NET_H) + 0.4; k.soft = true;
    cols_.push_back(k);
  }
  for (const Number& m : numbers_) { Collider k; k.x = m.at.x; k.z = m.at.z; k.r = 0.06; k.top = m.at.y + 2.4; k.soft = true; cols_.push_back(k); }
  SL_INFO("[edges] %zu runs: %zu poles (%zu along the lifts' lanes), %zu numbers, %zu nets (%.0f m)", runs.size(), poles_.size(), laned, numbers_.size(), nets_.size(), netLength);
}

bool PisteEdges::onRun(double x, double z) const {
  const auto it = segs_.find(cell(x, z, 64));
  if (it == segs_.end()) return false;
  for (int id : it->second) {
    const CorridorSeg& s = world_->corridors()[size_t(id)];
    const double ex = s.bx - s.ax, ez = s.bz - s.az, l2 = ex * ex + ez * ez, t = l2 > 0 ? std::clamp(((x - s.ax) * ex + (z - s.az) * ez) / l2, 0.0, 1.0) : 0;
    if (std::hypot(s.ax + ex * t - x, s.az + ez * t - z) < s.w + 0.3) return true;
  }
  return false;
}

int PisteEdges::check(const World& world) const {
  const Ground g(world);
  int bad = 0, on = 0, off = 0; double worst = 0;
  for (const Pole& p : poles_) { const double d = g.out(p.at.x, p.at.z); if (d < 0.1) { bad++; on++; } else if (d > 2) { bad++; off++; worst = std::max(worst, d); } }
  int nOn = 0, nOff = 0; size_t posts = 0;
  for (const Net& t : nets_) for (size_t i = 0; i < t.line.size(); i++) { posts++; const double d = g.out(t.line[i].x, t.line[i].z); if (d < 0.1) { bad++; nOn++; } else if (d > 4) { bad++; nOff++; worst = std::max(worst, d); } }
  SL_INFO("[edges] check: poles on a run %d, over 2 m off it %d; net posts on a run %d, over 4 m off it %d of %zu; worst %.1f m", on, off, nOn, nOff, posts, worst);
  return bad;
}

void PisteEdges::build(gfx::Device& dev, const World& world, const FontSet& fonts) {
  dev_ = &dev; world_ = &world;
  // ---- the poles: a tapered plastic tube in the run's colour, on the right-hand edge its top orange, a cap; further
  // off thicker, so that the row still shows
  const vec3 orange = hexColor(ORANGE), white = hexColor("#eef0f0");
  for (int k = 0; k < 8; k++) for (int lod = 0; lod < 3; lod++) {
    const vec3 c = hexColor(COLOUR[k / 2]), top = k % 2 ? orange : c;
    const float r = lod == 0 ? 0.030f : lod == 1 ? 0.048f : 0.094f, band = POLE_H - 0.46f;
    const int sides = lod == 0 ? 12 : lod == 1 ? 6 : 4;
    Geo g;
    g.append(tube(vec3(0, -0.35f, 0), vec3(0, band, 0), r * 1.12f, r * 1.02f, c, sides));
    g.append(tube(vec3(0, band, 0), vec3(0, POLE_H, 0), r * (lod ? 1.f : 1.10f), r, top, sides));
    if (lod == 0) {
      // (the reflecting band under the top, the rounded end)
      g.append(tube(vec3(0, band - 0.11f, 0), vec3(0, band - 0.03f, 0), r * 1.10f, r * 1.10f, white, sides));
      for (int i = 0; i < 3; i++) { const float a = float(i) * 0.5236f, b = float(i + 1) * 0.5236f; g.append(tube(vec3(0, POLE_H + r * std::sin(a), 0), vec3(0, POLE_H + r * std::sin(b), 0), r * std::cos(a), r * std::cos(b) + 0.0004f, top, sides)); }
    }
    pole_[size_t(k)][size_t(lod)] = buildModel(dev, {{std::move(g), plain("edge_pole", 0.42f)}}, "edge_pole");
    batch_[size_t(k * 3 + lod)].init(dev, *pole_[size_t(k)][size_t(lod)], lod == 0 ? 96 : 640);
  }
  // ---- the runs' numbers: a disc in the run's colour, its name on a plate below
  {
    constexpr int COLS = 6, CW = 170, CH = 256;
    const int rows = int(runs_.size() + COLS - 1) / COLS;
    Canvas2D g(COLS * CW, std::max(1, rows) * CH, &fonts);
    for (size_t i = 0; i < runs_.size(); i++) {
      const float x = float(int(i) % COLS * CW), y = float(int(i) / COLS * CH);
      const char* col = COLOUR[std::clamp(runs_[i].diff, 0, 3)];
      g.fillStyle(col); g.fillRect(x, y, CW, CH);
      g.strokeStyle("#ffffff"); g.lineWidth(7); g.beginPath(); g.arc(x + CW / 2, y + CW / 2, CW / 2 - 9, 0, 6.2832f); g.stroke();
      g.fillStyle("#ffffff"); g.textAlign("center"); g.textBaseline("alphabetic");
      g.font("700 104px Barlow"); g.fillText(std::to_string(runs_[i].number), x + CW / 2, y + CW / 2 + 37);
      // (the name: on two lines where one would be too small to read)
      std::string a = runs_[i].name, b;
      if (a.size() > 11) if (const size_t p = a.find_last_of(" -"); p != std::string::npos && p > 2) { b = a.substr(p + 1); a = a.substr(0, a[p] == '-' ? p + 1 : p); }
      auto line = [&](const std::string& t, float cy, float px) { do { g.font("700 " + std::to_string(int(px)) + "px Barlow"); if (g.measureText(t) <= CW - 14) break; px -= 1; } while (px > 10); g.fillText(t, x + CW / 2, cy); };
      if (b.empty()) line(a, y + CW + 56, 40); else { line(a, y + CW + 39, 35); line(b, y + CW + 74, 35); }
    }
    sheet_ = upload(dev, g, gfx::Wrap::Clamp);
    Material print = plain("edge_number", 0.5f); print.baseTex = sheet_;
    Material back = plain("edge_number_post", 0.45f);
    const float W = float(g.width()), H = float(g.height());
    for (size_t i = 0; i < runs_.size(); i++) {
      const float x = float(int(i) % COLS * CW), y = float(int(i) / COLS * CH);
      Geo face, hard;
      auto uv = [&](float px, float py) { return vec2((x + px) / W, 1 - (y + py) / H); };
      const float R = 0.29f, cy = 1.95f, ph = 0.13f, pw = 0.33f, py = 1.46f;
      for (int s = 0; s < 2; s++) {
        const float sg = s ? -1.f : 1.f, z = sg * 0.036f;
        const uint32_t o = uint32_t(face.pos.size());
        auto v = [&](float a, float b, const vec2& t) { face.pos.push_back({a * sg, b, z}); face.nor.push_back({0, 0, sg}); face.col.push_back(vec3(1)); face.uv.push_back(t); };
        v(0, cy, uv(CW / 2.f, CW / 2.f));
        for (int k = 0; k <= 28; k++) { const float a = float(k) / 28 * 6.2832f; v(R * std::cos(a), cy + R * std::sin(a), uv(CW / 2.f + (CW / 2.f - 2) * std::cos(a), CW / 2.f - (CW / 2.f - 2) * std::sin(a))); }
        for (uint32_t k = 1; k <= 28; k++) face.idx.insert(face.idx.end(), {o, o + k, o + k + 1});
        const uint32_t q = uint32_t(face.pos.size());
        v(-pw, py - ph, uv(3, CH - 4)); v(pw, py - ph, uv(CW - 3, CH - 4)); v(pw, py + ph, uv(CW - 3, CW + 4)); v(-pw, py + ph, uv(3, CW + 4));
        face.idx.insert(face.idx.end(), {q, q + 1, q + 2, q, q + 2, q + 3});
      }
      const vec3 steel = hexColor("#aab0b4"), rim = hexColor("#d9dde0");
      hard.append(tube(vec3(0, -0.5f, 0), vec3(0, 2.18f, 0), 0.028f, 0.028f, steel, 12));
      { Geo t = cylinderGeo(R + 0.008f, R + 0.008f, 0.066f, 28); t.rotateX(1.5708f); t.translate(0, cy, 0); t.col.assign(t.pos.size(), rim); hard.append(t); }
      { Geo t = boxGeo(pw * 2 + 0.016f, ph * 2 + 0.016f, 0.066f); t.translate(0, py, 0); t.col.assign(t.pos.size(), rim); hard.append(t); }
      disc_.push_back(buildModel(dev, {{std::move(face), print}, {std::move(hard), back}}, "edge_number"));
    }
  }
  // ---- the nets' mesh: knotted cord, diagonal, red-orange
  {
    Canvas2D g(128, 128, nullptr);
    g.clearRect(0, 0, 128, 128);
    g.strokeStyle("#e0390f"); g.lineWidth(5);
    for (int k = -128; k <= 128; k += 32) { g.beginPath(); g.moveTo(float(k), 0); g.lineTo(float(k + 128), 128); g.stroke(); g.beginPath(); g.moveTo(float(k + 128), 0); g.lineTo(float(k), 128); g.stroke(); }
    mesh_ = upload(dev, g, gfx::Wrap::Repeat);
  }
  for (size_t t = 0; t < nets_.size(); t++) {
    const size_t n = nets_[t].line.size();
    for (size_t a = 0; a + 1 < n; a += 30) {
      Piece p; p.net = t; p.a = a; p.b = std::min(a + 30, n - 1);
      dvec3 lo(1e30), hi(-1e30);
      for (size_t i = p.a; i <= p.b; i++) { lo = glm::min(lo, nets_[t].line[i]); hi = glm::max(hi, nets_[t].line[i] + dvec3(0, NET_H, 0)); }
      p.at = glm::floor((lo + hi) * 0.5); p.rad = glm::length(hi - lo) / 2 + 1;
      pieces_.push_back(std::move(p));
    }
  }
}

void PisteEdges::buildPiece(Piece& p) {
  const Net& t = nets_[p.net];
  Geo mesh, hard;
  const vec3 cord = hexColor("#c9300c");
  auto local = [&](size_t i) { return vec3(t.line[i] - p.at); };
  float u = 0;
  for (size_t i = p.a; i <= p.b; i++) {
    const vec3 a = local(i);
    const uint32_t k = uint32_t(i) * 7 + uint32_t(p.net) * 131;
    const float lx = 0.12f * (noise(k) - 0.5f), lz = 0.12f * (noise(k, 3) - 0.5f);
    if (i < p.b || p.b + 1 == t.line.size()) hard.append(tube(a + vec3(0, -0.4f, 0), a + vec3(lx, NET_H + 0.10f, lz), 0.017f, 0.014f, hexColor("#e8ebec"), 7));
    if (i == p.b) break;
    const vec3 b = local(i + 1), o(vec3(float(t.out[i].x), 0, float(t.out[i].y)));
    const float len = glm::length(b - a);
    auto top = [&](float q) { return a + (b - a) * q + vec3(0, NET_H - 0.42f * q * (1 - q), 0); };
    auto low = [&](float q) { return a + (b - a) * q + vec3(0, 0.05f + 0.14f * q * (1 - q), 0) + o * (0.14f * q * (1 - q)); };
    const int C = 4;
    for (int c = 0; c < C; c++) {
      const float t0 = float(c) / C, t1 = float(c + 1) / C;
      quad(mesh, low(t0), low(t1), top(t1), top(t0), vec2((u + len * t0) * 2.2f, 0), vec2((u + len * t1) * 2.2f, NET_H * 2.2f));
      MeshKit E(1);
      E.bar(0, top(t0), top(t1), 0.022f, cord); E.bar(0, low(t0), low(t1), 0.016f, cord);
      hard.append(E.merge(0, false));
    }
    u += len;
  }
  Material net = plain("edge_net", 0.8f); net.baseTex = mesh_; net.alphaCutoff = 0.3f; net.doubleSided = true;
  p.m = buildModel(*dev_, {{std::move(mesh), net}, {std::move(hard), plain("edge_net_cords", 0.6f)}}, "edge_net");
}

PisteEdges::Touch PisteEdges::brush(const dvec3& p, const dvec2& v, double dt) {
  Touch t;
  const double sp = glm::length(v);
  if (poles_.empty()) return t;
  const dvec2 back = -v * std::clamp(dt, 0.0, 0.1);   // (the way of this frame: nobody jumps over a pole at speed)
  const double b2 = glm::dot(back, back);
  for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
    const auto it = poleGrid_.find(cell(p.x + dx * 1.0, p.z + dz * 1.0, 16));
    if (it == poleGrid_.end() || (dx && cell(p.x, p.z, 16) == cell(p.x + dx, p.z, 16)) || (dz && cell(p.x, p.z, 16) == cell(p.x, p.z + dz, 16))) continue;
    for (int i : it->second) {
      Pole& q = poles_[size_t(i)];
      const dvec2 d0(q.at.x - p.x, q.at.z - p.z);
      if (std::fabs(q.at.y - p.y) > 2.2 || std::fabs(d0.x) > 5 || std::fabs(d0.y) > 5) continue;
      const dvec2 d = d0 - back * (b2 > 1e-9 ? std::clamp(glm::dot(d0, back) / b2, 0.0, 1.0) : 0.0);
      if (glm::dot(d, d) > 0.42 * 0.42) continue;
      // (Dec 31 2026, the user: "the poles that outline a ski piste go through you ... make it so you can kinda collide but
      // can't get hurt")
      const double l0 = glm::length(d0), l = glm::length(d);
      t.on = true; t.fresh |= q.rate <= 2 && std::fabs(q.bend) < 0.25f;
      t.depth = std::max(t.depth, 0.36 - l0);
      t.away = l0 > 1e-4 && sp < 7 ? -d0 / l0 : l > 1e-4 ? -d / l : dvec2(q.along.y, -q.along.x);
      if (sp < 0.6 || q.rate > 2) continue;
      if (q.bend == 0 && q.rate == 0) bent_.push_back(size_t(i));
      q.to = v / sp; q.rate = std::max(q.rate, float(std::min(15.0, 3 + sp * 0.6)));
    }
  }
  return t;
}

void PisteEdges::update(double dt) {
  const float h = float(std::min(dt, 0.05)) / 4;
  for (size_t k = 0; k < bent_.size();) {
    Pole& q = poles_[bent_[k]];
    for (int i = 0; i < 4; i++) { q.rate += (-190.f * q.bend - 4.2f * q.rate) * h; q.bend = std::clamp(q.bend + q.rate * h, -1.0f, 1.35f); }
    if (std::fabs(q.bend) < 0.002f && std::fabs(q.rate) < 0.02f) { q.bend = q.rate = 0; bent_[k] = bent_.back(); bent_.pop_back(); } else k++;
  }
}

void PisteEdges::submit(Renderer& r, const dvec3& cam) {
  if (!dev_) return;
  const dvec3 origin(std::floor(cam.x), std::floor(cam.y), std::floor(cam.z));
  for (auto& v : inst_) v.clear();
  for (const Pole& p : poles_) {
    const double dx = p.at.x - cam.x, dz = p.at.z - cam.z, d2 = dx * dx + dz * dz;
    if (d2 > POLE_FAR * POLE_FAR) continue;
    const double d = std::sqrt(d2 + (p.at.y - cam.y) * (p.at.y - cam.y));
    const int lod = d < POLE_NEAR ? 0 : d < POLE_MID ? 1 : 2;
    if (d > POLE_FAR || (lod && !r.visible(p.at - dvec3(0.3, 0.4, 0.3), p.at + dvec3(0.3, 2.2, 0.3)))) continue;
    glm::dmat4 M = glm::translate(glm::dmat4(1), p.at);
    if (p.bend != 0) M = M * glm::rotate(glm::dmat4(1), double(p.bend), glm::normalize(glm::cross(dvec3(0, 1, 0), dvec3(p.to.x, 0, p.to.y))));
    M = M * glm::rotate(glm::dmat4(1), double(p.yaw), dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), double(p.lean), dvec3(1, 0, 0));
    inst_[size_t(p.kind * 3 + lod)].push_back(MatrixInstanceBatch::pack(M, origin));
  }
  for (size_t b = 0; b < 24; b++) if (!inst_[b].empty()) {
    if (const size_t cap = b % 3 ? 640 : 96; inst_[b].size() > cap) inst_[b].resize(cap);
    batch_[b].upload(*dev_, inst_[b]);
    r.submitInstances(batch_[b], origin, 0, b % 3 == 0);
  }
  for (const Number& m : numbers_) {
    const double d = glm::length(m.at - cam);
    if (d > 520) continue;
    const dvec3 lo = m.at - dvec3(0.5, 0.5, 0.5), hi = m.at + dvec3(0.5, 2.5, 0.5);
    const bool vis = r.visible(lo, hi), cast = d < 60 && r.castsShadow(lo, hi);
    if (vis || cast) r.submitModel(*disc_[size_t(m.run)], m.at, glm::rotate(mat4(1), m.yaw, vec3(0, 1, 0)), nullptr, cast, 0, vis);
  }
  int built = 0;
  for (Piece& p : pieces_) {
    const double d = glm::length(p.at - cam) - p.rad;
    if (d > NET_FAR) continue;
    const dvec3 e(p.rad);
    const bool vis = r.visible(p.at - e, p.at + e), cast = d < 60 && r.castsShadow(p.at - e, p.at + e);
    if (!p.m) { if (!vis || (built && d > 90)) continue; buildPiece(p); built++; }
    if (vis || cast) r.submitModel(*p.m, p.at, mat4(1), nullptr, cast, 0, vis);
  }
}

} // namespace sl
