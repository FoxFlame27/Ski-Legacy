// The roads' guard rails, drawn: the galvanised W-beam on posts along busRoads.rails (bus.js Guardrails), ~200 m at a
// time; the sections a car has run into bent as they stand now (world/rail_bend), the broken ones gone.
#include "world/rail_sweep.h"
#include "core/log.h"
#include "engine/mesh_kit.h"
#include "engine/vertex_pack.h"
#include "gfx/gfx.h"
#include "world/rail_bend.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace sl {

namespace {
// bus.js railGeometry: one 4 m section in its own frame (x along 0..SEG, y up from the snow, z outward, away from the
// road): the beam a single sheet with the W profile (two waves toward the road, its valley on the spacers), C-posts at 1
// and 3 m (0.45 m in the ground) with their flanges, the spacer blocks; the amber reflector in the valley at the first
// post. Colours: the galvanised steel (galvTexture's ground #c3c8cd x the material's #e4e8ec), the road grime low down
// on the beam (its gradient over the lowest 38 %)
constexpr double SEG = 4, BEAM_LO = 0.38, BEAM_TOP = 0.68, WAVE = 0.083, RAIL_FAR = 400;
constexpr int NP = 16;            // places over the beam's height
struct RailTpl { Geo galv, refl; int nx = 4; size_t beam = 0; };   // (beam: how many of galv's corners are the sheet's, the posts after them)

RailTpl makeTpl(int nx) {
  RailTpl t;
  t.nx = nx;
  const vec3 steel = hexColor("#c3c8cd") * hexColor("#e4e8ec"), grime = hexColor("#5c5852") * hexColor("#e4e8ec");
  Geo& b = t.galv;
  for (int ix = 0; ix <= nx; ix++)
    for (int k = 0; k <= NP; k++) {
      const double q = double(k) / NP, x = double(ix) / nx * SEG;
      const double dy = BEAM_TOP - BEAM_LO, dz = -WAVE * 0.5 * 4 * PI * std::sin(4 * PI * q);
      const double l = std::hypot(dy, dz);
      b.pos.push_back(vec3(float(x), float(BEAM_LO + dy * q), float(-WAVE * (0.5 - 0.5 * std::cos(4 * PI * q)))));
      b.nor.push_back(vec3(0, float(dz / l), float(-dy / l)));
      b.uv.push_back(vec2(float(x / SEG), float(q)));
      const double g = q < 0.38 ? 0.38 * (1 - q / 0.38) : 0;
      b.col.push_back(glm::mix(steel, grime, float(g)));
    }
  for (int ix = 0; ix < nx; ix++)
    for (int k = 0; k < NP; k++) { uint32_t a = uint32_t(ix * (NP + 1) + k), c = a + NP + 1; b.idx.insert(b.idx.end(), {a, a + 1, c, a + 1, c + 1, c}); }
  t.beam = b.pos.size();
  auto box = [&](float w, float h, float d, float x, float y, float z) { Geo g = boxGeo(w, h, d); g.translate(x, y, z); g.col.assign(g.pos.size(), steel); return g; };
  const float mid = float((BEAM_LO + BEAM_TOP) / 2);
  for (float px : {1.f, 3.f}) {
    b.append(box(0.1f, 1.09f, 0.008f, px, 0.095f, 0.205f));            // post web (toward the road)
    b.append(box(0.008f, 1.09f, 0.055f, px - 0.046f, 0.095f, 0.235f));  // flanges
    b.append(box(0.008f, 1.09f, 0.055f, px + 0.046f, 0.095f, 0.235f));
    b.append(box(0.075f, 0.19f, 0.2f, px, mid, 0.1f));                  // spacer block
  }
  t.refl = box(0.065f, 0.07f, 0.014f, 1, mid, -0.006f);
  t.refl.col.assign(t.refl.pos.size(), vec3(1));
  return t;
}
const RailTpl& railTpl() { static const RailTpl T = makeTpl(4); return T; }
const RailTpl& bentTpl() { static const RailTpl T = makeTpl(20); return T; }   // (0.2 m from fold to fold)

// bus.js BEND_GLSL railBend: the section bent along its stretch (a cubic Hermite from A to B in xz with the tangents
// TA / TB, the height linear less the terminal's sink), local z turned outward; relative to `o`
void bendInto(Geo& out, const Geo& g, const float* S, const dvec3& o) {
  const dvec2 A(S[0], S[2]), B(S[4], S[6]), TA(S[8], S[9]), TB(S[10], S[11]);
  const uint32_t b0 = uint32_t(out.pos.size());
  for (size_t i = 0; i < g.pos.size(); i++) {
    const vec3 p = g.pos[i], n = g.nor[i];
    const double t = std::clamp(double(p.x) / SEG, 0.0, 1.0), t2 = t * t, t3 = t2 * t;
    const dvec2 P = (2 * t3 - 3 * t2 + 1) * A + (t3 - 2 * t2 + t) * TA + (3 * t2 - 2 * t3) * B + (t3 - t2) * TB;
    dvec2 d = (6 * t2 - 6 * t) * A + (3 * t2 - 4 * t + 1) * TA + (6 * t - 6 * t2) * B + (3 * t2 - 2 * t) * TB;
    d /= std::max(glm::length(d), 1e-4);
    const double y = (S[1] - S[3]) + ((S[5] - S[7]) - (S[1] - S[3])) * t;
    out.pos.push_back(vec3(float(P.x - d.y * p.z - o.x), float(y + p.y - o.y), float(P.y + d.x * p.z - o.z)));
    out.nor.push_back(vec3(float(d.x * n.x - d.y * n.z), n.y, float(d.y * n.x + d.x * n.z)));
    out.uv.push_back(g.uv.empty() ? vec2(0) : g.uv[i]);
    out.col.push_back(g.col[i]);
  }
  for (uint32_t k : g.idx) out.idx.push_back(b0 + k);
}

double wobble(double x) { return std::sin(x) * 0.6 + std::sin(x * 2.37 + 1.7) * 0.4; }

/// the section's shape after the blows it took (d: metres out of line at RailBend::N places): the sheet bowed out, its two
/// waves pressed flat and folded where it was hit, scraped bare; the posts leaning, their feet where they were
void crumple(Geo& g, Geo& refl, const float* d, double seed) {
  const RailTpl& T = bentTpl();
  g = T.galv; refl = T.refl;
  auto lean = [&](vec3& p, vec3& n, double x) {   // a rigid piece round a post at x
    const double D = RailBend::sample(d, x / SEG), f = std::clamp((p.y + 0.12) / 0.62, 0.0, 1.15), a = std::atan2(D, 0.8);
    p.z += float(D * f); p.y -= float(0.53 * (1 - std::cos(a)) * f);
    const float c = float(std::cos(a * 0.8)), s = float(std::sin(a * 0.8));
    n = vec3(n.x, n.y * c - n.z * s, n.y * s + n.z * c);
  };
  for (size_t i = 0; i < T.beam; i++) {
    vec3& p = g.pos[i];
    const double q = double(int(i) % (NP + 1)) / NP, D = RailBend::sample(d, p.x / SEG), hit = smoothstep(0.02, 0.34, std::fabs(D));
    const double wave = -WAVE * (0.5 - 0.5 * std::cos(4 * PI * q)), a = std::atan2(D, 0.8);
    // (folds: sharp ones across the sheet a hand's breadth apart, shallower toward its edges)
    const double fold = (wobble(p.x * 8.3 + seed + q * 1.3) * 0.030 + wobble(p.x * 21 + seed * 3.1 - q * 2.2) * 0.012) * hit;
    p.z = float(wave * (1 - 0.72 * hit) + D + fold);
    p.y += float(-0.53 * (1 - std::cos(a)) + (wobble(p.x * 5.1 + seed * 1.7) * 0.028 + (q - 0.5) * 0.05) * hit);
    // (bare steel and rubber where the car slid along: the two crests and what lies between them once it is flat)
    const double crest = 0.5 - 0.5 * std::cos(4 * PI * q), rub = smoothstep(0.35, 0.9, crest + 0.4 * hit) * smoothstep(0.015, 0.10, std::fabs(D));
    const double streak = 0.5 + 0.5 * wobble(q * 37 + seed * 5.3 + std::floor(p.x * 1.4 + seed) * 2.1);
    vec3& c = g.col[i];
    c = glm::mix(c, streak > 0.62 ? vec3(0.055f, 0.055f, 0.06f) : vec3(0.80f, 0.82f, 0.84f), float(rub * (streak > 0.62 ? 0.62 : 0.55)));
  }
  const int nx = T.nx, w = NP + 1;
  for (int ix = 0; ix <= nx; ix++) for (int k = 0; k <= NP; k++) {
    const vec3 ax = g.pos[size_t(std::min(nx, ix + 1) * w + k)] - g.pos[size_t(std::max(0, ix - 1) * w + k)];
    const vec3 up = g.pos[size_t(ix * w + std::min(NP, k + 1))] - g.pos[size_t(ix * w + std::max(0, k - 1))];
    vec3 n = glm::cross(ax, up);   // (x along, y up: toward -z, the road)
    if (n.z > 0) n = -n;
    g.nor[size_t(ix * w + k)] = glm::length(n) > 1e-9f ? glm::normalize(n) : vec3(0, 0, -1);
  }
  for (size_t i = T.beam; i < g.pos.size(); i++) lean(g.pos[i], g.nor[i], g.pos[i].x < 2 ? 1 : 3);
  for (size_t i = 0; i < refl.pos.size(); i++) lean(refl.pos[i], refl.nor[i], 1);
}

Material steelMat() {   // (bus.js: metalness 0.7, roughness 0.42, double sided)
  Material g;
  g.baseColor = vec4(1); g.roughness = 0.42f; g.metallic = 0.7f; g.vertexColor = true; g.doubleSided = true;
  return g;
}
Material reflMat() {   // (the amber reflector: #ffa21a, emissive #ff8a00 x 0.45, roughness 0.3)
  Material r;
  r.baseColor = vec4(hexColor("#ffa21a"), 1); r.emissive = hexColor("#ff8a00") * 0.45f; r.roughness = 0.3f;
  return r;
}
std::shared_ptr<Model> railModel(gfx::Device& dev, Geo galv, Geo refl, const char* name, bool cast) {
  std::vector<std::pair<Geo, Material>> parts;
  if (!galv.empty()) parts.push_back({std::move(galv), steelMat()});
  if (!refl.empty()) parts.push_back({std::move(refl), reflMat()});
  return parts.empty() ? nullptr : buildModel(dev, parts, name, cast);
}
/// new places for a model's corners, their number and order as they were (Model by buildModel: one mesh, a part each)
void moveCorners(gfx::Device& dev, Model& m, const Geo* geos[2]) {
  static thread_local std::vector<uint8_t> vb;
  for (size_t k = 0; k < m.meshes[0].primitives.size() && k < 2; k++) {
    Primitive& p = m.meshes[0].primitives[k];
    const Geo& g = *geos[k];
    vb.assign(g.pos.size() * 28, 0);
    p.bmin = vec3(1e30f); p.bmax = vec3(-1e30f);
    auto u8 = [](float v) { return uint8_t(std::lround(std::sqrt(std::clamp(v, 0.f, 1.f)) * 255.f)); };
    for (size_t i = 0; i < g.pos.size(); i++) {
      uint8_t* o = &vb[i * 28];
      std::memcpy(o, &g.pos[i], 12);
      const uint32_t nn = packNormal(g.nor[i]);
      std::memcpy(o + 12, &nn, 4);
      std::memcpy(o + 16, &g.uv[i], 8);
      o[24] = u8(g.col[i].x); o[25] = u8(g.col[i].y); o[26] = u8(g.col[i].z);
      p.bmin = glm::min(p.bmin, g.pos[i]); p.bmax = glm::max(p.bmax, g.pos[i]);
    }
    dev.updateBuffer(p.vbo, vb.data(), vb.size());
    m.bmin = glm::min(m.bmin, p.bmin); m.bmax = glm::max(m.bmax, p.bmax);
  }
}
} // namespace

void RailSweep::buildGuardrails(gfx::Device& dev, const Transport& t, const World& world) {
  (void)world;
  dev_ = &dev;
  rails_.clear();
  const size_t n = t.railSegs.size() / 12;
  // (bus.js Guardrails.build: the sections in ~200 m stretches, drawn within RAIL_FAR)
  std::map<std::pair<int, int>, size_t> at;
  for (size_t k = 0; k < n; k++) {
    const float* S = &t.railSegs[k * 12];
    auto key = std::make_pair(int(std::floor((S[0] + S[4]) / 400)), int(std::floor((S[2] + S[6]) / 400)));
    auto it = at.find(key);
    if (it == at.end()) { it = at.emplace(key, rails_.size()).first; rails_.emplace_back(); }
    rails_[it->second].segs.push_back(int(k));
  }
  railOff_.assign(n, 0);
  railWas_.assign(n, 0);
  railCell_.assign(n, 0);
  for (size_t i = 0; i < rails_.size(); i++) {
    RailCell& c = rails_[i];
    dvec3 sum(0);
    for (int k : c.segs) { const float* S = &t.railSegs[size_t(k) * 12]; sum += dvec3(S[0] + S[4], S[1] + S[5], S[2] + S[6]) * 0.5; railCell_[size_t(k)] = int(i); }
    c.origin = sum / double(c.segs.size());
    buildRailCell(t, c);
  }
  SL_INFO("guardrails: %zu sections (bus.js railGeometry, bent as its shader bends them) in %zu stretches", n, rails_.size());
}

void RailSweep::buildRailCell(const Transport& t, RailCell& c) {
  const RailTpl& T = railTpl();
  Geo galv, refl;
  c.bmin = dvec3(1e30); c.bmax = dvec3(-1e30);
  for (int k : c.segs) {
    const float* S = &t.railSegs[size_t(k) * 12];
    c.bmin = glm::min(c.bmin, glm::min(dvec3(S[0], S[1] - 1, S[2]), dvec3(S[4], S[5] - 1, S[6])) - dvec3(1));
    c.bmax = glm::max(c.bmax, glm::max(dvec3(S[0], S[1] + 1, S[2]), dvec3(S[4], S[5] + 1, S[6])) + dvec3(1));
    bendInto(galv, T.galv, S, c.origin);
    bendInto(refl, T.refl, S, c.origin);
  }
  c.full = c.model = dev_ ? railModel(*dev_, std::move(galv), std::move(refl), "guardrail", true) : nullptr;
}

// The same buffers with the sections left out that are gone or stand bent: each part split where they were
void RailSweep::holesInCell(RailCell& c) const {
  if (!c.full) return;
  bool any = false;
  for (int k : c.segs) any = any || railOff_[size_t(k)];
  if (!any) { c.model = c.full; return; }
  auto m = std::make_shared<Model>(*c.full);
  m->shell.reset(); m->shellOf = nullptr;   // (its shadow has the same holes)
  const uint32_t per[2] = {uint32_t(railTpl().galv.idx.size()), uint32_t(railTpl().refl.idx.size())};
  std::vector<Primitive> cut;
  for (size_t q = 0; q < c.full->meshes[0].primitives.size() && q < 2; q++) {
    const Primitive& p = c.full->meshes[0].primitives[q];
    for (size_t i = 0; i < c.segs.size();) {
      if (railOff_[size_t(c.segs[i])]) { i++; continue; }
      size_t e = i;
      while (e < c.segs.size() && !railOff_[size_t(c.segs[e])]) e++;
      Primitive r = p;
      r.light.reset(); r.solid.reset();
      r.lods = {{uint32_t(i) * per[q], uint32_t(e - i) * per[q]}};
      cut.push_back(std::move(r));
      i = e;
    }
  }
  m->meshes[0].primitives = std::move(cut);
  c.model = std::move(m);
}

std::shared_ptr<Model> RailSweep::sectionModel(const Transport& t, int seg, dvec3& origin) const {
  if (!dev_ || seg < 0 || size_t(seg) * 12 + 12 > t.railSegs.size()) return nullptr;
  const float* S = &t.railSegs[size_t(seg) * 12];
  origin = dvec3((S[0] + S[4]) * 0.5, (S[1] + S[5]) * 0.5, (S[2] + S[6]) * 0.5);
  // (torn off by the car that bent it: as bent as it was then)
  Geo g, r, galv, refl;
  const RailBend::Bent* b = nullptr;
  if (bend) for (const auto& [ri, q] : bend->all()) if (t.rails[size_t(ri)].seg == seg) { b = &q; break; }
  float d[RailBend::N];
  double mean = 0;
  for (int i = 0; i < RailBend::N; i++) mean += b ? b->d[i] / RailBend::N : 0;
  for (int i = 0; i < RailBend::N; i++) d[i] = b ? float(b->d[i] - mean) : float(0.22 * std::sin(PI * i / (RailBend::N - 1)) - 0.14);
  crumple(g, r, d, seg * 0.73);
  bendInto(galv, g, S, origin);
  bendInto(refl, r, S, origin);
  return railModel(*dev_, std::move(galv), std::move(refl), "guardrail-piece", false);
}

void RailSweep::guardrails(const Transport& t, double now) {
  if (railOff_.empty()) return;
  // (breakables.js: a section broken through is gone until it comes back, 90 s later; a bent one is drawn on its own)
  std::fill(railOff_.begin(), railOff_.end(), uint8_t(0));
  for (const Guardrail& g : t.rails) if (g.seg >= 0 && size_t(g.seg) < railOff_.size() && g.offUntil > now) railOff_[size_t(g.seg)] = 1;
  for (auto& [ri, q] : bentRails_) q.seen = false;
  int made = 0;
  if (bend) for (const auto& [ri, b] : bend->all()) {
    const Guardrail& g = t.rails[size_t(ri)];
    if (g.seg < 0 || size_t(g.seg) >= railOff_.size() || g.offUntil > now || b.worst < 0.004f || b.off) continue;
    railOff_[size_t(g.seg)] = 1;
    BentRail& q = bentRails_[ri];
    q.seen = true;
    if (q.model && q.rev == b.rev) continue;
    if (q.model && made >= 6) continue;   // (a car sliding along bends a handful at a time; the rest a picture later)
    made++;
    q.rev = b.rev;
    const float* S = &t.railSegs[size_t(g.seg) * 12];
    q.origin = dvec3((S[0] + S[4]) * 0.5, (S[1] + S[5]) * 0.5, (S[2] + S[6]) * 0.5);
    Geo a, r, galv, refl;
    crumple(a, r, b.d, g.seg * 0.73);
    bendInto(galv, a, S, q.origin);
    bendInto(refl, r, S, q.origin);
    if (q.model) { const Geo* ge[2] = {&galv, &refl}; moveCorners(*dev_, *q.model, ge); }
    else if (!spareBent_.empty()) { q.model = spareBent_.back(); spareBent_.pop_back(); const Geo* ge[2] = {&galv, &refl}; q.model->bmin = vec3(1e30f); q.model->bmax = vec3(-1e30f); moveCorners(*dev_, *q.model, ge); }
    else q.model = railModel(*dev_, std::move(galv), std::move(refl), "guardrail-bent", false);
    if (q.model) { q.bmin = q.origin + dvec3(q.model->bmin); q.bmax = q.origin + dvec3(q.model->bmax); }
  }
  for (auto it = bentRails_.begin(); it != bentRails_.end();) {
    if (it->second.seen) { ++it; continue; }
    if (it->second.model) spareBent_.push_back(it->second.model);   // (its buffers for the next one)
    it = bentRails_.erase(it);
  }
  if (railOff_ == railWas_) return;
  std::vector<int> cells;
  for (size_t k = 0; k < railOff_.size(); k++) if (railOff_[k] != railWas_[k] && std::find(cells.begin(), cells.end(), railCell_[k]) == cells.end()) cells.push_back(railCell_[k]);
  railWas_ = railOff_;
  for (int c : cells) holesInCell(rails_[size_t(c)]);
}

void RailSweep::submitGuardrails(Renderer& r, const dvec3& cam) {
  for (const RailCell& c : rails_) {
    if (!c.model) continue;
    const dvec3 q = glm::clamp(cam, c.bmin, c.bmax);
    const double d = glm::length(q - cam);
    if (d > RAIL_FAR) continue;
    const bool vis = r.visible(c.bmin, c.bmax), cast = d < 250 && r.castsShadow(c.bmin, c.bmax);
    if (vis || cast) r.submitModel(*c.model, c.origin, mat4(1), nullptr, cast, 0, vis);
  }
  for (const auto& [ri, b] : bentRails_) {
    if (!b.model) continue;
    const double d = glm::length(b.origin - cam);
    if (d > RAIL_FAR) continue;
    const bool vis = r.visible(b.bmin, b.bmax), cast = d < 120 && r.castsShadow(b.bmin, b.bmax);
    if (vis || cast) r.submitModel(*b.model, b.origin, mat4(1), nullptr, cast, 0, vis);
  }
}

} // namespace sl
