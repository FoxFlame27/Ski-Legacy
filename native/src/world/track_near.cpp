// The railways' track as you see it from close by: flat-bottomed rails with their bright running surface, sleepers with
// ribbed plates, tension clips and screws (public/models/rail, tools/rail/make_sleepers.py), and a bed of crushed stone
// with the snow that lies in it: packed between the rails, thrown up beside them, deep on the shoulders, swept thin at the
// stations. Built in pieces of 37 sleepers round the camera; from farther off the chunks of rail_sweep.cpp stand in.
#include "core/log.h"
#include "core/assets_path.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "platform/platform.h"
#include "world/rail_sweep.h"
#include "world/transport.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace sl {

namespace {
constexpr double NEAR_R = 118, PIECE = RailSweep::SLEEPER_GAP * 37;
double hash1(int i, int j) { const double v = std::sin(double(i) * 127.1 + double(j) * 311.7) * 43758.5453; return v - std::floor(v); }
double noise2(double x, double y) {
  const int i = int(std::floor(x)), j = int(std::floor(y));
  double u = x - i, v = y - j; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
  return (hash1(i, j) * (1 - u) + hash1(i + 1, j) * u) * (1 - v) + (hash1(i, j + 1) * (1 - u) + hash1(i + 1, j + 1) * u) * v;
}
double sm(double a, double b, double x) { const double t = clamp((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
bool inside(const std::vector<Span>& v, double s, double len, bool ring) {
  for (const Span& t : v) if ((s > t.s0 && s < t.s1) || (ring && ((s - len > t.s0 && s - len < t.s1) || (s + len > t.s0 && s + len < t.s1)))) return true;
  return false;
}
} // namespace

/// How much of the bed's snow lies at s (0 none .. 1 deep): drifting along the line, swept at the stations, gone in tunnels
double RailSweep::snowCover(const Way& w, double s) const {
  double c = 0.30 + 0.62 * noise2(s / 41.0, w.seed) + 0.22 * (noise2(s / 9.0, w.seed + 3) - 0.5);
  for (const Span& st : w.stops) c *= 1 - 0.62 * sm(st.s0 - 26, st.s0 + 6, s) * (1 - sm(st.s1 - 6, st.s1 + 26, s));
  for (const Span& tn : *w.tunnels) c *= std::max(sm(tn.s0 - 1, tn.s0 - 24, s), sm(tn.s1 + 1, tn.s1 + 24, s));
  return clamp(c * (1 - roofed(w, s)), 0, 1);
}

/// 1: under a ski bridge's roof, where only a little snow blows in at the ends
double RailSweep::roofed(const Way& w, double s) const {
  double r = 0;
  if (w.roofs) for (const Span& b : *w.roofs) r = std::max(r, sm(b.s0 - 1, b.s0 + 11, s) * sm(b.s1 + 1, b.s1 - 11, s));
  return r;
}

/// The bed's surface at u (metres from the middle of its own track; `mid`: between a double line's two) over the rails' top.
/// snow: how deep it lies there
double RailSweep::bedHeight(const Way& w, double s, double u, bool mid, double c, double& snow) const {
  const double a = std::fabs(u), id = s / SLEEPER_GAP, off = std::fabs(id - std::floor(id + 0.5)) * 2;   // (0 on a sleeper, 1 between two)
  const bool br = inside(*w.bridges, s, w.line->length, w.line->ring);
  double y = BED_TOP + 0.022 * (noise2(s * 3.1, u * 3.1 + w.seed) - 0.5), n = noise2(s * 0.9, u * 1.7 + w.seed * 2), n2 = noise2(s * 2.7, u * 3.9 + w.seed);
  if (!mid && a > 1.45) y -= br ? (a - 1.45) * 0.9 : (a - 1.45) * (0.50 + 0.12 * sm(1.45, 2.3, a));
  if (a < 0.5) snow = c * 0.074 * sm(0.055, 0.20, 0.5 - a) * (0.55 + 0.75 * n) * (0.72 + 0.28 * off);
  else snow = c * (0.055 + 0.085 * sm(0.75, 1.35, a)) * sm(0.075, 0.33, a - 0.5) * (0.5 + 0.8 * n);
  snow += c * 0.022 * (n2 - 0.4) * sm(0.10, 0.25, std::fabs(a - 0.5));
  if (!mid && !br) snow = std::max(snow, 0.075 * sm(1.75, 2.45, a) * (0.4 + 0.6 * std::min(1.0, c * 2)) * (1 - roofed(w, s)));
  if (mid) snow += c * 0.05 * sm(1.2, 1.9, a);
  snow = std::max(0.0, snow);
  if (w.lane1 > w.lane0 && s > w.lane0 - 0.3 && s < w.lane1 + 0.3) { y = std::min(y, -0.20); snow = std::min(snow, 0.05); }   // (the runs' packed snow lies over it there)
  return y + snow;
}

void RailSweep::initNear(gfx::Device& dev, const Transport& t, AssetManager& assets, const platform::Platform& plat, const AssetPaths& paths) {
  dev_ = &dev; plat_ = &plat; paths_ = &paths;
  bedMat_.name = "ballast";
  bedMat_.metallic = 0; bedMat_.shading = 16; bedMat_.vertexColor = true;
  for (int k = 0; k < 2; k++) {
    std::vector<uint8_t> file, px;
    gfx::TextureDesc td;
    if (!plat.readFile(paths.publicRoot + (k ? "/textures/ground/ballast_n.webp" : "/textures/ground/ballast.webp"), file) || !decodeImageRGBA(file, td.width, td.height, px)) {
      SL_WARN("track: public/textures/ground/ballast%s.webp missing (tools/ground/make_ballast.py)", k ? "_n" : "");
      continue;
    }
    td.format = k ? gfx::TexFormat::RGBA8 : gfx::TexFormat::SRGBA8; td.pack = !k;
    td.anisotropy = float(dev.info().maxAnisotropy);
    (k ? bedMat_.mrTex : bedMat_.baseTex) = dev.createTexture(td, px.data());
  }
  steel_.name = "rail_top"; steel_.baseColor = vec4(vec3(0.60f, 0.61f, 0.63f), 1); steel_.metallic = 1; steel_.roughness = 0.27f; steel_.shading = 7;
  rust_.name = "rail_side"; rust_.baseColor = vec4(1); rust_.metallic = 0; rust_.roughness = 0.82f; rust_.vertexColor = true; rust_.shading = 7;
  if (t.rail.ok) {
    Way w; w.line = &t.rail.line; w.tunnels = &t.rail.tunnels; w.bridges = &t.rail.bridges; w.t = &t; w.seed = 11;
    for (const Transport::Station& s : t.rail.stations) if (!s.underground) w.stops.push_back({s.s0, s.s1});
    ways_.push_back(w);
    w.loop = true; w.seed = 17; ways_.push_back(w);
  }
  if (t.express.ok) {
    Way w; w.line = &t.express.line; w.tunnels = &t.express.tunnels; w.bridges = &t.express.bridges; w.roofs = &t.express.covered; w.lane0 = t.express.lane.s0; w.lane1 = t.express.lane.s1; w.t = &t; w.seed = 29; w.to = t.express.trackOff;
    for (const Transport::Station& s : t.express.stations) w.stops.push_back({s.s - 104, s.s + 104});   // (their platforms are 240 m long)
    ways_.push_back(w);
  }
  static const char* FILES[4] = {"rail/sleeper_wood_a", "rail/sleeper_wood_b", "rail/sleeper_concrete_a", "rail/sleeper_concrete_b"};
  ModelLoadOptions mo;
  mo.lodRatios = {0.32f, 0.07f, 0.014f}; mo.maxTextureSize = mo.colorTextureSize = 1024;
  for (int k = 0; k < 4; k++) {
    ties_[k].model = assets.model(FILES[k], mo);
    if (!ties_[k].model) { SL_WARN("%s missing", FILES[k]); continue; }
    for (int l = 0; l < 4; l++) ties_[k].ring[l].init(dev, *ties_[k].model, l == 3 ? 3200 : 700);
  }
}

namespace {
struct RailPt { double u, v; vec3 col; };
// half of a 49 kg rail's outline, from the edge of the running surface down to the foot (u out from its middle)
const std::vector<RailPt>& railHalf() {
  static const vec3 worn = hexColor("#8b8782"), side = hexColor("#6a5144"), rust = hexColor("#59382a"), dark = hexColor("#3d271d");
  static const std::vector<RailPt> P = {{0.022, -0.0004, worn}, {0.0300, -0.0030, worn}, {0.0335, -0.0110, side}, {0.0342, -0.0360, side}, {0.0100, -0.0480, dark}, {0.0072, -0.0650, rust},
                                        {0.0072, -0.1080, rust}, {0.0130, -0.1300, rust}, {0.0600, -0.1390, rust}, {0.0625, -0.1405, rust}, {0.0625, -0.1500, dark}};
  return P;
}
} // namespace

RailSweep::NearShape RailSweep::nearShape(const Way& w, int k) const {
  NearShape out;
  dvec3& origin = out.origin;
  const Line& L = *w.line;
  const double s0 = k * PIECE, s1 = std::min(L.length, s0 + PIECE);
  if (s1 - s0 < 0.4) return out;
  const Line::P m = L.at((s0 + s1) / 2);
  origin = dvec3(m.x, m.y, m.z);
  const double uv0 = std::floor(s0 / 64) * 64;
  auto shift = [&](double s) { return w.loop ? w.t->loopOffset(s) : 0.0; };
  auto at = [&](double s, double lat, double y) { const Line::P q = L.at(s); const double l = lat + shift(s); return vec3(dvec3(q.x - q.dz * l, q.y + y, q.z + q.dx * l) - origin); };
  auto open = [&](double s) { return !inside(*w.tunnels, s, L.length, L.ring) && (!w.loop || shift(s) > 0.35); };
  Geo &bed = out.bed, &top = out.top, &body = out.body;
  // ---- the bed
  std::vector<double> U = {0, 0.14, 0.27, 0.37, 0.44, 0.50, 0.56, 0.63, 0.72, 0.86, 1.02, 1.20, 1.38, 1.56, 1.76, 2.0, 2.3, 2.65, 3.1};
  std::vector<double> cols;
  if (w.to > 0) {
    for (size_t i = U.size(); i-- > 1;) cols.push_back(-w.to - U[i]);
    for (size_t i = 0; i < 15; i++) cols.push_back(-w.to + U[i]);
    cols.push_back(0);
    for (size_t i = 15; i-- > 0;) cols.push_back(w.to - U[i]);
    for (size_t i = 1; i < U.size(); i++) cols.push_back(w.to + U[i]);
  } else {
    for (size_t i = U.size(); i-- > 1;) cols.push_back(-U[i]);
    for (double u : U) cols.push_back(u);
  }
  const int rows = std::max(1, int(std::round((s1 - s0) / (SLEEPER_GAP / 2))));
  const size_t W = cols.size();
  std::vector<char> ok(size_t(rows) + 1);
  for (int i = 0; i <= rows; i++) {
    const double s = s0 + (s1 - s0) * i / rows, c = snowCover(w, s), wet = 1 - c;
    ok[size_t(i)] = open(s);
    const bool br = inside(*w.bridges, s, L.length, L.ring);
    for (double lat0 : cols) {
      double lat = lat0;
      if (br) lat = clamp(lat, -w.to - 1.72, w.to + 1.72);
      const bool mid = w.to > 0 && std::fabs(lat) < w.to;
      auto h = [&](double S_, double l, double& sn) { const double u = w.to > 0 ? std::fabs(l) - w.to : l; return bedHeight(w, S_, u, w.to > 0 && std::fabs(l) < w.to, c, sn); };
      double sn = 0, dum = 0;
      const double y = h(s, lat, sn), e = 0.05, hu = (h(s, lat + e, dum) - h(s, lat - e, dum)) / (2 * e), hs = (h(s + e, lat, dum) - h(s - e, lat, dum)) / (2 * e);
      bed.pos.push_back(at(s, lat, y));
      const Line::P q = L.at(s);
      bed.nor.push_back(vec3(glm::normalize(dvec3(q.dz * hu - q.dx * hs, 1, -q.dx * hu - q.dz * hs))));
      const double a = std::fabs(w.to > 0 ? std::fabs(lat) - w.to : lat);
      const double cov = clamp(sn / 0.045 + 0.10 * c, 0, 1);
      bed.col.push_back(vec3(float(cov), float((1 - sm(0.05, 0.42, std::fabs(a - 0.5))) * (mid && a > 1 ? 0 : 1)), float(wet)));
      bed.uv.push_back(vec2(float(lat), float(s - uv0)));
    }
  }
  for (int i = 0; i < rows; i++) {
    if (!ok[size_t(i)] || !ok[size_t(i) + 1]) continue;
    for (size_t j = 0; j + 1 < W; j++) {
      const uint32_t a = uint32_t(size_t(i) * W + j), b = a + 1, c = a + uint32_t(W), d = c + 1;
      bed.idx.insert(bed.idx.end(), {a, b, c, b, d, c});
    }
  }
  // ---- the rails
  const auto& H = railHalf();
  const int n = std::max(1, int(std::ceil((s1 - s0) / 2.0)));
  auto strip = [&](Geo& g, double s2, double s3, const RailPt& A, const RailPt& B, double mid, double sgn, const vec3& nn0) {
    if (w.loop && (shift(s2) < 0.02 || shift(s3) < 0.02)) return;
    const uint32_t b = uint32_t(g.pos.size());
    const RailPt* P[2] = {sgn > 0 ? &A : &B, sgn > 0 ? &B : &A};
    for (double s : {s2, s3}) for (const RailPt* p : P) {
      const Line::P q = L.at(s);
      g.pos.push_back(at(s, mid + sgn * p->u, p->v)); g.col.push_back(p->col); g.uv.push_back(vec2(0));
      g.nor.push_back(vec3(glm::normalize(dvec3(-q.dz * nn0.x * sgn, nn0.y, q.dx * nn0.x * sgn))));
    }
    g.idx.insert(g.idx.end(), {b, b + 1, b + 2, b + 1, b + 3, b + 2});
  };
  for (double track : w.to > 0 ? std::vector<double>{-w.to, w.to} : std::vector<double>{0}) for (double g : {-0.5, 0.5}) {
    const double mid = track + g;
    for (int i = 0; i < n; i++) {
      const double a = s0 + (s1 - s0) * i / n, b = s0 + (s1 - s0) * (i + 1) / n;
      strip(top, a, b, {-0.022, -0.0004, vec3(1)}, {0, 0, vec3(1)}, mid, 1, vec3(-0.05f, 1, 0));
      strip(top, a, b, {0, 0, vec3(1)}, {0.022, -0.0004, vec3(1)}, mid, 1, vec3(0.05f, 1, 0));
      for (double sgn : {-1.0, 1.0}) for (size_t j = 0; j + 1 < H.size(); j++) {
        const double du = H[j + 1].u - H[j].u, dv = H[j + 1].v - H[j].v, l = std::hypot(du, dv);
        // (the gauge corner is worn as bright as the top)
        const bool gauge = j < 2 && sgn * g < 0;
        strip(gauge ? top : body, a, b, H[j], H[j + 1], mid, sgn, vec3(float(-dv / l), float(du / l), 0));
      }
    }
    // the joints: fishplates with four bolts, the mountain line's rails 18.2 m long, the two sides' joints apart
    if (w.to <= 0) for (int j = int(std::ceil(s0 / 18.2)); j * 18.2 < s1; j++) {
      const double sj = j * 18.2 + (g > 0 ? 0 : 6.5) + 0.325;
      if (sj < 1 || sj > L.length - 1 || (w.loop && shift(sj) < 0.6)) continue;
      const Line::P q = L.at(sj);
      const float yaw = float(std::atan2(q.dx, q.dz));
      auto put = [&](Geo b, double u, double v, double ds, const vec3& col) {
        b.col.assign(b.pos.size(), col); b.rotateY(yaw);
        const vec3 p = at(sj + ds, mid + u, v); b.translate(p.x, p.y, p.z); body.append(b);
      };
      for (double sgn : {-1.0, 1.0}) {
        put(boxGeo(0.018f, 0.062f, 0.60f), sgn * 0.0175, -0.088, 0, hexColor("#4b3024"));
        for (double d : {-0.23, -0.09, 0.09, 0.23}) { Geo b = cylinderGeo(0.014f, 0.014f, 0.024f, 6); b.rotateZ(float(PI / 2)); put(std::move(b), sgn * 0.034, -0.088, d, hexColor("#6d5344")); }
      }
      put(boxGeo(0.069f, 0.002f, 0.009f), 0, 0.0002, 0, hexColor("#120d0b"));
    }
  }
  return out;
}

/// The far view's bed over [a, b] (all in the open), a little under the near one's: rows of 4 m, the same snow and stone
void RailSweep::farBed(Geo& g, const Way& w, double a, double b, const dvec3& o) const {
  const Line& L = *w.line;
  std::vector<double> cols;
  for (double u : {3.1, 2.3, 1.56, 1.02, 0.6, 0.0}) cols.push_back(-w.to - u);
  if (w.to > 0) for (double l : {-w.to + 0.6, -w.to + 1.1, 0.0, w.to - 1.1, w.to - 0.6}) cols.push_back(l);
  for (double u : {0.0, 0.6, 1.02, 1.56, 2.3, 3.1}) if (w.to > 0 || u > 0) cols.push_back(w.to + u);
  const int n = std::max(1, int(std::ceil((b - a) / 4)));
  const uint32_t base = uint32_t(g.pos.size());
  const size_t W = cols.size();
  const double uv0 = std::floor(a / 64) * 64;
  for (int i = 0; i <= n; i++) {
    const double s = a + (b - a) * i / n, c = snowCover(w, s), off = w.loop ? w.t->loopOffset(s) : 0;
    const Line::P q = L.at(s);
    const bool br = inside(*w.bridges, (a + b) / 2, L.length, L.ring);
    for (double lat0 : cols) {
      const double lat = br ? clamp(lat0, -w.to - 1.70, w.to + 1.70) : lat0, u = w.to > 0 ? std::fabs(lat) - w.to : std::fabs(lat), v = std::max(0.0, u - 1.45);
      const double y = BED_TOP - 0.05 - (br ? v * 0.9 : v * 0.58), l = lat + off;
      g.pos.push_back(vec3(dvec3(q.x - q.dz * l, q.y + y, q.z + q.dx * l) - o));
      g.nor.push_back(vec3(glm::normalize(dvec3(-q.dz * (lat > 0 ? 1 : -1) * (v > 0.01 ? 0.45 : 0), 1, q.dx * (lat > 0 ? 1 : -1) * (v > 0.01 ? 0.45 : 0)))));
      const double cov = u > 2.2 ? 1 : u > 1.3 ? 0.35 + 0.65 * c : std::fabs(std::fabs(u) - 0.55) < 0.12 ? 0.12 + 0.35 * c : 0.2 + 0.75 * c;
      g.col.push_back(vec3(float(cov), std::fabs(std::fabs(u) - 0.55) < 0.12 ? 0.8f : 0.1f, float(1 - c)));
      g.uv.push_back(vec2(float(lat), float(s - uv0)));
    }
  }
  for (int i = 0; i < n; i++) for (size_t j = 0; j + 1 < W; j++) {
    const uint32_t x = base + uint32_t(size_t(i) * W + j), y = x + 1, z = x + uint32_t(W), d = z + 1;
    g.idx.insert(g.idx.end(), {x, y, z, y, d, z});
  }
}

void RailSweep::submitNear(Renderer& r, const dvec3& cam) {
  if (!dev_) return;
  frame_++;
  int built = 0, working = 0;
  for (const auto& kv : near_) working += kv.second.work.valid();
  for (size_t wi = 0; wi < ways_.size(); wi++) {
    const Way& w = ways_[wi];
    const Line& L = *w.line;
    const Line::Near n = L.nearest(cam.x, cam.z, NEAR_R);
    if (n.d > NEAR_R) continue;
    const Line::P here = L.at(n.s);
    if (std::fabs(cam.y - here.y) > NEAR_R) continue;
    const double half = std::sqrt(NEAR_R * NEAR_R - n.d * n.d);
    const int cnt = std::max(1, int(std::ceil(L.length / PIECE)));
    int k0 = int(std::floor((n.s - half) / PIECE)), k1 = int(std::floor((n.s + half) / PIECE));
    for (int j = 0; j <= k1 - k0; j++) {
      // (nearest first)
      const int mid = int(std::floor(n.s / PIECE)), kk = (j & 1) ? mid - (j + 1) / 2 : mid + j / 2;
      if (kk < k0 || kk > k1) continue;
      int k = kk;
      if (L.ring) k = ((k % cnt) + cnt) % cnt; else if (k < 0 || k >= cnt) continue;
      if (w.loop && ((k + 1) * PIECE < w.t->rail.loop.s0 || k * PIECE > w.t->rail.loop.s1)) continue;
      NearPiece& p = near_[int64_t(wi) << 32 | int64_t(k)];
      if (!p.made) {
        // (worked out beside the game, at most two at a time and the nearest first; until then the far bed under it shows)
        if (!p.work.valid()) {
          if (working < 2) { working++; p.work = std::async(std::launch::async, [this, wi, k] { return nearShape(ways_[wi], k); }); }
          p.used = frame_;
          continue;
        }
        p.used = frame_;
        if (built >= 1 || p.work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) continue;
        built++; p.made = true;
        NearShape sh = p.work.get();
        p.origin = sh.origin;
        std::vector<std::pair<Geo, Material>> parts;
        if (!sh.bed.idx.empty()) parts.push_back({std::move(sh.bed), bedMat_});
        if (!sh.top.idx.empty()) parts.push_back({std::move(sh.top), steel_});
        if (!sh.body.idx.empty()) parts.push_back({std::move(sh.body), rust_});
        if (!parts.empty()) p.model = buildModel(*dev_, parts, "track near");
        if (p.model) { p.bmin = p.origin + dvec3(p.model->bmin); p.bmax = p.origin + dvec3(p.model->bmax); }
      }
      p.used = frame_;
      if (!p.model) continue;
      const double d = glm::length(glm::clamp(cam, p.bmin, p.bmax) - cam);
      const bool vis = r.visible(p.bmin, p.bmax), cast = d < 45 && r.castsShadow(p.bmin, p.bmax);
      if (vis || cast) r.submitModel(*p.model, p.origin, mat4(1), nullptr, cast, 0, vis);
    }
  }
  if (frame_ % 120 == 0) for (auto it = near_.begin(); it != near_.end();) it = frame_ - it->second.used > 600 && !(it->second.work.valid() && it->second.work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) ? near_.erase(it) : std::next(it);

  // ---- the sleepers, in four rings of detail
  static const double RING[5] = {0, 4.5, 13, 42, SLEEPER_R};   // (5,000 triangles each only where you stand at the track: sixty of them were 300,000)
  const double moved = glm::length(cam - tieCam_);
  if (moved > 2.5) {
    const bool far = glm::length(cam - tieFar_) > 24;
    tieCam_ = cam;
    if (far) tieFar_ = cam;
    tieOrigin_[0] = dvec3(std::floor(cam.x), std::floor(cam.y), std::floor(cam.z));
    if (far) tieOrigin_[1] = tieOrigin_[0];
    std::vector<MatrixInstanceBatch::Inst> inst[4][4];
    const double R = far ? SLEEPER_R : RING[3] + 4;
    for (int64_t gx = int64_t(std::floor((cam.x - R) / 128)); gx <= int64_t(std::floor((cam.x + R) / 128)); gx++)
      for (int64_t gz = int64_t(std::floor((cam.z - R) / 128)); gz <= int64_t(std::floor((cam.z + R) / 128)); gz++) {
        const auto it = cellIndex_.find((gx << 32) ^ (gz & 0xffffffff));
        if (it == cellIndex_.end()) continue;
        for (int i : sleeperCells_[size_t(it->second)]) {
          const Sleeper& sp = sleeperSpots_[size_t(i)];
          const double d = glm::length(sp.p - cam);
          if (d > R) continue;
          // (the far ring is laid out again less often than the near ones: it reaches a little under them)
          // (the far bed is one flat strip under the near one: its sleepers lie as much lower as the snow is deep, or they
          // would stand out of it bare, a dark ladder ahead of a line that is white around you)
          int l = d < RING[1] ? 0 : d < RING[2] ? 1 : d < RING[3] ? 2 : 3;
          const double h = hash1(i, 7);
          const int kind = (sp.concrete ? 2 : 0) + (sp.snow > 0 && h < 0.5 * sp.snow + 0.05 ? 1 : 0)   /* (none with snow on it in a tunnel) */;
          const glm::dmat4 M = glm::translate(glm::dmat4(1), sp.p) * glm::rotate(glm::dmat4(1), sp.yaw + (hash1(i, 3) < 0.5 ? PI : 0.0) + (hash1(i, 5) - 0.5) * 0.02, dvec3(0, 1, 0)) *
                               glm::rotate(glm::dmat4(1), hash1(i, 3) < 0.5 ? sp.pitch : -sp.pitch, dvec3(1, 0, 0));
          if (l < 3) inst[kind][l].push_back(MatrixInstanceBatch::pack(M, tieOrigin_[0]));
          if (far && d > RING[3] - 27) inst[kind][3].push_back(MatrixInstanceBatch::pack(glm::translate(glm::dmat4(1), dvec3(0, -0.045 - 0.078 * sp.snow, 0)) * M, tieOrigin_[1]));
        }
      }
    for (int k = 0; k < 4; k++) if (ties_[k].model) for (int l = 0; l < 4; l++) {
      if (l == 3 && !far) continue;
      const size_t cap = l == 3 ? 3200 : 700;
      if (inst[k][l].size() > cap) inst[k][l].resize(cap);
      ties_[k].ring[l].upload(*dev_, inst[k][l]);
    }
  }
  for (Tie& t : ties_) if (t.model) for (int l = 0; l < 4; l++) if (t.ring[l].count()) r.submitInstances(t.ring[l], tieOrigin_[l == 3], l, false);
}

} // namespace sl
