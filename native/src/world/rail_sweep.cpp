#include "world/rail_sweep.h"
#include "core/log.h"
#include "engine/mesh_kit.h"
#include "world/transport.h"
#include "world/world.h"
#include <map>
#include <cmath>

namespace sl {

namespace {
constexpr double CHUNK = 250, STEP = 4;
int64_t ckey(int64_t a, int64_t b) { return (a << 32) ^ (b & 0xffffffff); }

// a cross-section [(lateral u, height v)...] swept between s0 and s1 along `frame` (position + right vector), as a
// strip of quads (the section's consecutive points); flip: faces the other way (a tube's lining seen from inside)
template <class F>
void sweep(Geo& g, const std::vector<dvec2>& sec, double s0, double s1, F frame, const dvec3& o, const vec3& col, bool flip = false) {
  if (s1 - s0 < 0.2 || sec.size() < 2) return;
  int n = std::max(1, int(std::ceil((s1 - s0) / STEP)));
  uint32_t base = uint32_t(g.pos.size());
  size_t m = sec.size();
  double crown = -1e9;
  for (const dvec2& v : sec) crown = std::max(crown, v.y);
  std::vector<double> arc(m, 0);   // (metres round the section: the tunnels' concrete, engine/shaders.h kind 19)
  for (size_t k = 1; k < m; k++) arc[k] = arc[k - 1] + glm::length(sec[k] - sec[k - 1]);
  for (int i = 0; i <= n; i++) {
    double s = s0 + (s1 - s0) * i / n;
    dvec3 p, r;
    frame(s, p, r);
    for (size_t k = 0; k < m; k++) {
      dvec3 q = p + r * sec[k].x + dvec3(0, sec[k].y, 0);
      g.pos.push_back(vec3(q - o));
      // (a tube: how far from its floor and its crown, engine/shaders.h kind 19)
      const double low = 1 - smoothstep(0.1, 1.7, sec[k].y), top = smoothstep(crown - 1.5, crown, sec[k].y);
      g.col.push_back(flip ? vec3(float(std::pow(1 - 0.45 * low - 0.13 * top, 2.2))) : col);
      g.uv.push_back(vec2(float(arc[k]), float(std::fmod(s, 4096.0))));
      // normal: perpendicular to the section's edge, in the cross plane
      dvec2 e = sec[std::min(k + 1, m - 1)] - sec[k > 0 ? k - 1 : 0];
      dvec2 nn = glm::normalize(dvec2(-e.y, e.x)) * (flip ? -1.0 : 1.0);
      g.nor.push_back(vec3(glm::normalize(r * nn.x + dvec3(0, nn.y, 0))));
    }
  }
  for (int i = 0; i < n; i++)
    for (size_t k = 0; k + 1 < m; k++) {
      uint32_t a = base + uint32_t(i * m + k), b = a + 1, c = a + uint32_t(m), d = c + 1;
      // (seen from the side its normal points to: the other way round, the tunnels' floors and the rails far off were not drawn at all)
      if (flip) { g.idx.insert(g.idx.end(), {a, c, b, b, c, d}); }
      else { g.idx.insert(g.idx.end(), {a, b, c, b, d, c}); }
    }
}
// a rail from afar, a little inside the near one's outline (world/track_near.cpp): its rusty sides, its bright top
std::vector<dvec2> railSide(double u, double e) { return {{u + e * 0.028, e > 0 ? -0.004 : -0.15}, {u + e * 0.028, e > 0 ? -0.15 : -0.004}}; }
std::vector<dvec2> railTop(double u) { return {{u - 0.028, -0.004}, {u + 0.028, -0.004}}; }
struct Spans { const std::vector<Span>* v; double len; bool ring; };
bool inSpans(const std::vector<Span>& v, double s, double len, bool ring) {
  for (const Span& t : v) {
    if (s > t.s0 && s < t.s1) return true;
    if (ring && ((s - len > t.s0 && s - len < t.s1) || (s + len > t.s0 && s + len < t.s1))) return true;
  }
  return false;
}
} // namespace

void RailSweep::build(gfx::Device& dev, const Transport& t) {
  dev_ = &dev;
  Material slab, lining;
  slab.baseColor = vec4(1); slab.roughness = 0.85f; slab.metallic = 0; slab.vertexColor = true;
  slab.shading = 19;
  lining = slab; lining.roughness = 0.9f; lining.doubleSided = true;
  const vec3 cSlab = hexColor("#9a9893"), cRust = hexColor("#5f4335"), cLining = hexColor("#8f8c86");

  auto doLine = [&](const Line& L, const std::vector<Span>& tunnels, const std::vector<Span>& bridges, bool express) {
    if (L.n < 2) return;
    const double TO = express ? t.express.trackOff : 0;
    const Way *way = nullptr, *way2 = nullptr;
    for (const Way& w : ways_) if (w.line == &L) (w.loop ? way2 : way) = &w;
    if (!way) return;
    auto centre = [&](double s, dvec3& p, dvec3& r) { Line::P q = L.at(s); p = dvec3(q.x, q.y, q.z); r = dvec3(-q.dz, 0, q.dx); };
    for (double c0 = 0; c0 < L.length - 0.5; c0 += CHUNK) {
      double c1 = std::min(L.length, c0 + CHUNK);
      Line::P m = L.at((c0 + c1) / 2);
      dvec3 o(m.x, m.y, m.z);
      Geo bed, flat, det, side, lin;
      // split the chunk at the tunnels' and viaducts' ends
      std::vector<double> cuts{c0, c1};
      for (const auto* list : {&tunnels, &bridges})
        for (const Span& sp : *list) for (double s : {sp.s0, sp.s1}) { if (s > c0 && s < c1) cuts.push_back(s); if (L.ring && s - L.length > c0 && s - L.length < c1) cuts.push_back(s - L.length); }
      std::sort(cuts.begin(), cuts.end());
      for (size_t k = 0; k + 1 < cuts.size(); k++) {
        double a = cuts[k], b = cuts[k + 1], mid = (a + b) / 2;
        bool tn = inSpans(tunnels, mid, L.length, L.ring);
        if (express) {
          if (!tn) farBed(bed, *way, a, b, o);
          if (tn) {
            if (tn) for (double side : {-1.0, 1.0}) sweep(flat, {{side * TO - 1.4, -0.55}, {side * TO - 1.4, -0.25}, {side * TO + 1.4, -0.25}, {side * TO + 1.4, -0.55}}, a, b, centre, o, cSlab);
            if (tn) {
              // the double-track tube (expresstrack.js TUBE: walls at TW 5.7 to TS 2.6, the vault to TC 7.0, the floor at -0.62)
              std::vector<dvec2> tube{{-5.7, -0.62}, {-5.7, 2.6}};
              for (int i = 1; i < 12; i++) { double th = PI * i / 12; tube.push_back({-5.7 * std::cos(th), 2.6 + (7.0 - 2.6) * std::sin(th)}); }
              tube.push_back({5.7, 2.6}); tube.push_back({5.7, -0.62});
              sweep(lin, tube, a, b, centre, o, cLining, true);
              sweep(lin, {{5.7, -0.62}, {-5.7, -0.62}}, a, b, centre, o, cSlab, true);
            }
          }
          for (double tr : {-1.0, 1.0}) for (double g : {-0.5, 0.5}) {
            sweep(det, railTop(tr * TO + g), a, b, centre, o, vec3(1));
            for (double e : {-1.0, 1.0}) sweep(side, railSide(tr * TO + g, e), a, b, centre, o, cRust);
          }
        } else {
          // the Wolkenspitzbahn (railroute.js trackTop): ballast crest -0.36 to 1.55 m, shoulders to -0.74 at 2.25 m;
          // the tunnels' slab -0.42 to 1.9 m; the passing loop's second track beside it
          auto track = [&](double off) {
            auto fr = [&](double s, dvec3& p, dvec3& r) { centre(s, p, r); p += r * off; };
            (void)fr;
            return fr;
          };
          for (double which : {0.0, 1.0}) {
            if (which > 0 && (b <= t.rail.loop.s0 || a >= t.rail.loop.s1)) continue;
            double la = which > 0 ? std::max(a, t.rail.loop.s0) : a, lb = which > 0 ? std::min(b, t.rail.loop.s1) : b;
            auto fr = [&](double s, dvec3& p, dvec3& r) { centre(s, p, r); p += r * (which > 0 ? t.loopOffset(s) : 0.0); };
            if (tn) sweep(flat, {{-1.9, -0.42}, {-1.9, -0.25}, {1.9, -0.25}, {1.9, -0.42}}, la, lb, fr, o, cSlab);
            if (tn && which == 0 && a < RAIL_MOUTH_OLD + 1.6 && b > RAIL_MOUTH) {   // (the stretch from the tunnel's new mouth to its old one: railtrack.js tubeProfile)
              auto tube = [&](double k) {
                const double fx = 1 + k * 0.3 / 2.55, fy = 1 + k * 0.3 / 6.2;
                std::vector<dvec2> q{{-2.25, -0.8}, {-2.25, -0.22}, {-2.55 * fx, -0.22}, {-2.55 * fx, 0.8 * fy}, {-2.55 * fx, 3.4 * fy}};
                for (int i = 1; i < 14; i++) { const double th = PI * i / 14; q.push_back({-2.55 * fx * std::cos(th), (3.4 + 2.8 * std::sin(th)) * fy}); }
                for (dvec2 e : {dvec2(2.55 * fx, 3.4 * fy), dvec2(2.55 * fx, 0.8 * fy), dvec2(2.55 * fx, -0.22), dvec2(2.25, -0.22), dvec2(2.25, -0.8)}) q.push_back(e);
                return q;
              };
              // (wider through the portal's depth, as the old one is where it joins it)
              const double F = RAIL_MOUTH + 4.6, G = RAIL_MOUTH_OLD + 0.4, e = std::min(b, RAIL_MOUTH_OLD + 1.6);
              const std::vector<dvec2> wide = tube(1), slim = tube(0);
              auto part = [&](const std::vector<dvec2>& q, double x0, double x1) { if (std::max(a, x0) < std::min(e, x1)) sweep(lin, q, std::max(a, x0), std::min(e, x1), fr, o, cLining, true); };
              part(wide, RAIL_MOUTH + 0.2, F); part(slim, F, G); part(wide, G, RAIL_MOUTH_OLD + 1.6);
              part({{2.25, -0.8}, {-2.25, -0.8}}, RAIL_MOUTH + 0.2, RAIL_MOUTH_OLD + 1.6);   // (the gutters' ground beside the slab)
              for (double s : {F, G}) if (s >= a && s < e) {
                dvec3 p, r; fr(s, p, r);
                const uint32_t k0 = uint32_t(lin.pos.size());
                const vec3 nn = vec3(glm::normalize(glm::cross(r, dvec3(0, 1, 0)))) * (s < 330 ? -1.f : 1.f);
                for (size_t k = 0; k < wide.size(); k++) for (const dvec2& v : {wide[k], slim[k]}) { lin.pos.push_back(vec3(p + r * v.x + dvec3(0, v.y, 0) - o)); lin.nor.push_back(nn); lin.col.push_back(cLining * 0.8f); lin.uv.push_back(vec2(float(k) * 0.4f, 1)); }
                for (uint32_t k = 0; k + 1 < uint32_t(wide.size()); k++) for (uint32_t i : {0u, 1u, 2u, 1u, 3u, 2u}) lin.idx.push_back(k0 + k * 2 + i);
              }
            }
            if (!tn && (which == 0 || way2)) farBed(bed, which > 0 ? *way2 : *way, la, lb, o);
            for (double g : {-0.5, 0.5}) {
              sweep(det, railTop(g), la, lb, fr, o, vec3(1));
              for (double e : {-1.0, 1.0}) sweep(side, railSide(g, e), la, lb, fr, o, cRust);
            }
          }
          (void)track;
        }
      }
      // the step from the stone entrance's arch to the narrower concrete tube behind it: closed all round, or you look past
      // the tube at the woods over the mountain
      for (const Span& sp : tunnels) for (int e = 0; e < 2; e++) {
        const double mouth = e ? sp.s1 : sp.s0;
        if (!express && (std::fabs(mouth - RAIL_MOUTH) < 1 || mouth > L.length - 30)) continue;   // (the widened mouth; the top station's hall)
        double s = mouth + (e ? -0.3 : 0.3);
        if (L.ring) s = std::fmod(std::fmod(s, L.length) + L.length, L.length);
        if (s < c0 || s >= c1) continue;
        const double hw = express ? 5.7 : 2.55, spring = express ? 2.6 : 3.4, crown = express ? 7.0 : 6.2, foot = -0.8, W = 0.75;
        dvec3 p, r; centre(s, p, r);
        const vec3 nn = vec3(glm::normalize(glm::cross(dvec3(0, 1, 0), r))) * (e ? 1.f : -1.f);
        const uint32_t k0 = uint32_t(lin.pos.size());
        std::vector<dvec2> q{{-hw, foot}, {-hw, spring}};
        for (int i = 1; i < 16; i++) { const double th = PI * i / 16; q.push_back({-hw * std::cos(th), spring + (crown - spring) * std::sin(th)}); }
        q.push_back({hw, spring}); q.push_back({hw, foot});
        double arc = 0;
        for (size_t k = 0; k < q.size(); k++) {
          if (k) arc += glm::length(q[k] - q[k - 1]);
          const dvec2 w(q[k].x * (hw + W) / hw, q[k].y > spring ? spring + (q[k].y - spring) * (crown - spring + W) / (crown - spring) : q[k].y);
          for (int j = 0; j < 2; j++) {
            const dvec2 v = j ? w : q[k];
            lin.pos.push_back(vec3(p + r * v.x + dvec3(0, v.y, 0) - o)); lin.nor.push_back(nn); lin.col.push_back(vec3(0.85f)); lin.uv.push_back(vec2(float(arc), float(3 + j * W)));
          }
        }
        for (uint32_t k = 0; k + 1 < uint32_t(q.size()); k++) for (uint32_t i : {0u, 1u, 2u, 1u, 3u, 2u}) lin.idx.push_back(k0 + k * 2 + i);
      }
      Chunk c;
      c.origin = o;
      auto up = [&](Geo& g, const Material& mt) -> std::shared_ptr<Model> {
        if (g.empty()) return nullptr;
        std::vector<std::pair<Geo, Material>> parts;
        parts.push_back({std::move(g), mt});
        return buildModel(dev, parts, "track");
      };
      c.bed = up(bed, bedMat_); c.slab = up(flat, slab); c.lining = up(lin, lining);
      if (!det.empty()) {
        std::vector<std::pair<Geo, Material>> parts;
        parts.push_back({std::move(det), steel_}); parts.push_back({std::move(side), rust_});
        c.detail = buildModel(dev, parts, "track");
      }
      dvec3 mn(1e30), mx(-1e30);
      for (auto* mdl : {c.bed.get(), c.slab.get(), c.detail.get(), c.lining.get()}) if (mdl) { mn = glm::min(mn, o + dvec3(mdl->bmin)); mx = glm::max(mx, o + dvec3(mdl->bmax)); }
      if (mn.x > mx.x) continue;
      c.bmin = mn; c.bmax = mx;
      chunks_.push_back(std::move(c));
    }
    // the sleepers' places (railtrack.js / expresstrack.js: ~0.65 m apart; the express ones on both tracks)
    for (double s = 0; s < L.length; s += SLEEPER_GAP) {
      Line::P q = L.at(s);
      double yaw = std::atan2(q.dx, q.dz), pitch = std::atan(q.grade);
      bool tn = inSpans(tunnels, s, L.length, L.ring);
      for (double side : express ? std::vector<double>{-1, 1} : std::vector<double>{0}) {
        double off = side * TO;
        const float snow = float(tn ? 0 : snowCover(*way, s));
        sleeperSpots_.push_back({dvec3(q.x - q.dz * off, q.y - RAIL_H, q.z + q.dx * off), yaw, pitch, express, snow});
      }
      if (!express && s > t.rail.loop.s0 && s < t.rail.loop.s1) {
        double off = t.loopOffset(s);
        if (off > 1.2) sleeperSpots_.push_back({dvec3(q.x - q.dz * off, q.y - RAIL_H, q.z + q.dx * off), yaw, pitch, false, float(snowCover(*way, s))});
      }
    }
  };
  if (t.rail.ok) doLine(t.rail.line, t.rail.tunnels, t.rail.bridges, false);
  if (t.express.ok) doLine(t.express.line, t.express.tunnels, t.express.bridges, true);
  for (size_t i = 0; i < sleeperSpots_.size(); i++) {
    int64_t k = ckey(int64_t(std::floor(sleeperSpots_[i].p.x / 128)), int64_t(std::floor(sleeperSpots_[i].p.z / 128)));
    auto it = cellIndex_.find(k);
    if (it == cellIndex_.end()) { it = cellIndex_.emplace(k, int(sleeperCells_.size())).first; sleeperCells_.emplace_back(); }
    sleeperCells_[size_t(it->second)].push_back(int(i));
  }
  SL_INFO("rail sweep: %zu track chunks, %zu sleepers", chunks_.size(), sleeperSpots_.size());
}

void RailSweep::submit(Renderer& r, const dvec3& cam) {
  submitPlatforms(r, cam);
  submitTunnelLamps(r, cam);
  submitPortals(r, cam);
  for (const Chunk& c : chunks_) {
    dvec3 q = glm::clamp(cam, c.bmin, c.bmax);
    double d = glm::length(q - cam);
    if (d > 2600) continue;
    bool vis = r.visible(c.bmin, c.bmax), cast = d < 250 && r.castsShadow(c.bmin, c.bmax);
    if (!vis && !cast) continue;
    if (c.bed) r.submitModel(*c.bed, c.origin, mat4(1), nullptr, false, 0, vis);
    if (c.slab) r.submitModel(*c.slab, c.origin, mat4(1), nullptr, false, 0, vis);
    if (c.detail && d < 800) r.submitModel(*c.detail, c.origin, mat4(1), nullptr, cast, 0, vis);
    if (c.lining && d < 900) r.submitModel(*c.lining, c.origin, mat4(1), nullptr, false, 0, vis);
  }
  submitGuardrails(r, cam);
  submitNear(r, cam);
}

} // namespace sl
