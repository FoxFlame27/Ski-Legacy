#include "game/treefx.h"
#include "engine/asset_manager.h"
#include "engine/audio.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "world/scenery.h"
#include "world/snowtrails.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr size_t MAX_PIECES = 900;
// (Dec 30 2026, the user: "why are the leaves like gold / yellow when you break through them": the splinters were honey
// coloured and the needles torn off far lighter than those on the tree. Spruce breaks a dull greyish cream)
const vec3 BARK = hexColor("#43362c"), WOOD = hexColor("#b3a58d"), WOOD2 = hexColor("#8d7c66"), HEART = hexColor("#c4b9a5");
// a pointed splinter from a to b, w wide and d thick at its foot, a little bent
void splinter(Geo& g, vec3 a, vec3 b, float w, float d, vec3 side, const vec3& c0, const vec3& c1) {
  const vec3 ax = glm::normalize(b - a), s = glm::normalize(side - ax * glm::dot(side, ax)), t = glm::cross(ax, s);
  const vec3 m = glm::mix(a, b, 0.55f) + t * (d * 0.6f);
  const vec3 q[9] = {a + s * w - t * d, a + s * w + t * d, a - s * w + t * d, a - s * w - t * d,
                     m + s * (w * 0.62f) - t * (d * 0.7f), m + s * (w * 0.62f) + t * (d * 0.7f), m - s * (w * 0.5f) + t * (d * 0.7f), m - s * (w * 0.5f) - t * (d * 0.7f), b};
  auto tri = [&](int i, int j, int k) {
    const vec3 n = glm::normalize(glm::cross(q[j] - q[i], q[k] - q[i]) + vec3(1e-9f));
    for (int e : {i, j, k}) { g.idx.push_back(uint32_t(g.pos.size())); g.pos.push_back(q[e]); g.nor.push_back(n); g.uv.push_back(vec2(0)); g.col.push_back(e > 3 ? c1 : c0); }
  };
  for (int i = 0; i < 4; i++) { const int j = (i + 1) % 4; tri(i, j, j + 4); tri(i, j + 4, i + 4); tri(i + 4, j + 4, 8); }
  tri(3, 2, 1); tri(3, 1, 0);
}
// the end a branch breaks with: bark to where it gave way, the pale wood torn into long splinters. Along +z,
// 1 long, 1 thick (scaled when drawn)
Geo brokenEnd(int n, float body, uint32_t seed) {
  auto rnd = [&seed] { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.f; };
  Geo g;
  const int R = 9;
  std::vector<float> end(size_t(R + 1));
  for (int i = 0; i < R; i++) end[size_t(i)] = body * (0.80f + 0.34f * rnd());
  end[size_t(R)] = end[0];
  auto v = [&](float a, float r, float z, const vec3& nor, const vec3& c) { g.pos.push_back(vec3(std::cos(a) * r, std::sin(a) * r, z)); g.nor.push_back(nor); g.uv.push_back(vec2(0)); g.col.push_back(c); return uint32_t(g.pos.size() - 1); };
  for (int i = 0; i < R; i++) {
    const float a0 = float(TAU) * float(i) / R, a1 = float(TAU) * float(i + 1) / R;
    const vec3 n0(std::cos(a0), std::sin(a0), 0), n1(std::cos(a1), std::sin(a1), 0);
    const vec3 c = BARK * (0.8f + 0.4f * rnd());
    const uint32_t A = v(a0, 0.5f, -0.05f, n0, c), B = v(a1, 0.5f, -0.05f, n1, c), C = v(a1, 0.43f, end[size_t(i + 1)], n1, c), D = v(a0, 0.43f, end[size_t(i)], n0, c);
    for (uint32_t k : {A, B, C, A, C, D}) g.idx.push_back(k);
    // the torn face, sloping in to the heart
    const vec3 nf(0, 0, 1);
    const uint32_t E = v(a0, 0.43f, end[size_t(i)], nf, WOOD2), F = v(a1, 0.43f, end[size_t(i + 1)], nf, WOOD2), H = v(0, 0, body * 0.93f, nf, HEART);
    for (uint32_t k : {E, F, H}) g.idx.push_back(k);
  }
  for (int i = 0; i < n; i++) {
    const float a = float(TAU) * (float(i) + 0.7f * rnd()) / float(n), r = 0.10f + 0.28f * rnd(), l = (1 - body) * (0.45f + 0.75f * rnd());
    const vec3 o(std::cos(a) * r, std::sin(a) * r, body * 0.82f), e = o + vec3(std::cos(a) * 0.12f * rnd(), std::sin(a) * 0.12f * rnd(), body * 0.12f + l);
    splinter(g, o, e, 0.07f + 0.09f * rnd(), 0.03f + 0.03f * rnd(), vec3(-std::sin(a), std::cos(a), 0), i % 3 ? WOOD : WOOD2, i % 2 ? HEART : WOOD);
  }
  return g;
}
} // namespace

void TreeFx::load(gfx::Device& dev, AssetManager& assets, Scenery& scenery) {
  dev_ = &dev; scenery_ = &scenery;
  ModelLoadOptions o;
  o.maxTextureSize = 1024;
  bough_ = assets.model("trees/bough", o);
  twig_ = assets.model("trees/twig", o);
  for (Model* m : {bough_.get(), twig_.get()}) {
    if (!m) continue;
    for (auto* mats : {&m->materials, &m->lodMaterials})
      for (Material& q : *mats) { q.shading = 1; q.lumNorm = 1.f / 0.08f; q.emissive = vec3(0); q.emissiveTex = {}; q.metallic = 0; }   // (the needles as on the trees: world/scenery)
  }
  Material w;
  w.roughness = 0.82f; w.metallic = 0; w.doubleSided = true; w.vertexColor = true;
  stub_ = buildModel(dev, {{brokenEnd(8, 0.80f, 5), w}}, "branch_end");
  Geo c;
  splinter(c, vec3(0, 0, 0.12f), vec3(0, 0, -0.5f), 0.10f, 0.035f, vec3(1, 0, 0), WOOD, HEART);
  splinter(c, vec3(0.01f, 0, 0.10f), vec3(0.04f, 0.02f, 0.5f), 0.085f, 0.03f, vec3(1, 0, 0), WOOD, WOOD2);
  chip_ = buildModel(dev, {{c, w}}, "wood_chip");
  // loose needles, stripped off as you brush through: a puff of single ones, each its own way round
  Geo nd;
  uint32_t sd = 31;
  auto nr = [&sd] { sd = sd * 1664525u + 1013904223u; return float(sd >> 8) / 16777216.f; };
  for (int i = 0; i < 58; i++) {
    const float a = float(TAU) * nr(), z = 2 * nr() - 1, rr = std::sqrt(std::max(0.f, 1 - z * z)), r = 0.5f * std::cbrt(nr());
    const vec3 p = vec3(std::cos(a) * rr, z, std::sin(a) * rr) * r;
    const float b = float(TAU) * nr(), y = 2 * nr() - 1, br = std::sqrt(std::max(0.f, 1 - y * y));
    const vec3 ax(std::cos(b) * br, y, std::sin(b) * br), s = glm::normalize(glm::cross(ax, std::fabs(ax.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0))), n = glm::normalize(glm::cross(s, ax));
    const float l = 0.011f + 0.014f * nr() * nr(), wd = 0.0019f + 0.0010f * nr();   // (a spruce's needle is short: any longer and they read as a swarm of sticks)
    const vec3 g = glm::mix(hexColor("#2c4331"), hexColor("#4a6540"), nr() * nr()), gt = g * 1.12f;
    const uint32_t o0 = uint32_t(nd.pos.size());
    const vec3 q[5] = {p - ax * l - s * wd, p - ax * l + s * wd, p + ax * l * 0.4f + s * wd, p + ax * l, p + ax * l * 0.4f - s * wd};
    for (int k = 0; k < 5; k++) { nd.pos.push_back(q[k]); nd.nor.push_back(n); nd.uv.push_back(vec2(0)); nd.col.push_back(k < 2 ? g : gt); }
    for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 4u, 4u, 2u, 3u}) nd.idx.push_back(o0 + k);
  }
  Material nm = w;
  nm.roughness = 0.7f;
  needles_ = buildModel(dev, {{nd, nm}}, "loose_needles");
}

// (how fast the break runs ahead of you through a crown, m/s: done in a blink)
static constexpr double SNAP_V = 45;

void TreeFx::hit(const Tree& t, const dvec3& at, const dvec3& v, bool trunk, bool bend, double now, SnowTrails& snow, Audio* audio, bool vehicle) {
  const double sp = std::hypot(v.x, v.z);
  // (what does not break gives way, and so do the ones between the broken)
  if (!trunk) scenery_->pressBoughs(t, at, v, vehicle);
  if (sp < 1.5) return;
  const int64_t key = int64_t(std::llround(double(t.x) * 4)) * 4000037 + std::llround(double(t.z) * 4) + (trunk ? 1LL << 60 : 0);
  double& was = last_.try_emplace(key, -1e9).first->second;
  if (now - was < (trunk ? 1.2 : 0.16)) return;
  const bool again = now - was < 1.0;   // (still on the way through the same crown)
  was = now;
  if (last_.size() > 400) last_.clear();
  snow_ = &snow;
  const double hard = clamp((sp - 1.5) / 15, 0.12, 1.0), H = double(t.s), foot = at.y - double(t.y);
  // (a little over your head: what hangs down from above it is in your way too. Dec 31 2026, the user: they break "too
  // much": it was open up to 2.9 m)
  const double reach = vehicle ? 2.6 : 2.35, top = std::min(H * 0.82, reach);
  const dvec3 dir = dvec3(v.x, 0, v.z) / sp, side(dir.z, 0, -dir.x), C(double(t.x), at.y, double(t.z));
  const double crown = std::max(0.3, trunk ? double(t.crown) : Scenery::boughReach(t)), stem = std::max(0.05, double(t.trunk));
  const double lat = (at.x - C.x) * side.x + (at.z - C.z) * side.z, sg = lat < 0 ? -1 : 1;
  const dvec3 out = trunk ? -dir : side * sg;
  // (how much of it you go through: only the tips, or the thick of the crown; and how long your way through it is)
  const double much = trunk ? 1 : clamp((crown + 0.45 - std::fabs(lat)) / std::max(0.4, crown - double(t.crown)), 0.30, 1.0), chord = trunk ? crown * 0.75 : std::sqrt(std::max(0.2, crown * crown - lat * lat));

  if (bend) { brush(t, at, dir, out, lat, sp, trunk, again, top, crown, stem, snow, audio); return; }

  // ---- the tree's own record: what broke out of it, how it shakes
  TreeHurt& h = scenery_->hurt(t);
  const bool young = t.type == 4 || H < 2.6;
  bool fresh = false;   // (boughs that were still there)
  {
    const float a = float(std::atan2(out.x, out.z)), cut = float(trunk ? stem + 0.08 : std::max(stem + 0.10, std::fabs(lat) - (vehicle ? 1.0 : 0.65))), half = float(trunk ? (vehicle ? 1.05 : 0.72) : 50.0), hi = float(foot + top);
    int use = -1;
    for (int k = 0; k < 2; k++) if (h.cut[k].w != 0 && std::fabs(wrapPi(double(h.cut[k].x) - a)) < 0.7 && (h.cut[k].z > 10) == (half > 10)) use = k;
    if (use < 0) { use = h.cut[0].w == 0 ? 0 : h.cut[1].w == 0 ? 1 : h.cut[0].w < 0 ? 0 : h.cut[1].w < 0 ? 1 : int(h.stubs.size() % 2); h.cut[use] = vec4(a, cut, half, hi); fresh = true;
      // (Dec 29 2026, the user: "the leaves should break immediately as soon as you collide": bough after bough, as you came
      // to each, still left whole ones in front of you. The first touch runs through all that is in your way at once)
      h.front[use] = trunk ? 99.f : float((at.x - C.x) * dir.x + (at.z - C.z) * dir.z + 1.4); h.frontV[use] = float(sp + SNAP_V); h.frontS[use] = float(-sg);
    }
    else {
      if (h.cut[use].w < 0) { h.cut[use].w = 0.01f; h.cut[use].y = cut; h.front[use] = 99; }   // (only its snow was gone so far)
      if (cut < h.cut[use].y - 0.15f || hi > h.cut[use].w + 0.3f) fresh = true;
      h.cut[use].y = std::min(h.cut[use].y, cut); h.cut[use].w = std::max(h.cut[use].w, hi); h.cut[use].z = std::max(h.cut[use].z, half);
    }
    // (your shoulders are 1.3 m through the boughs: close by the stem they take the other side's too)
    if (!trunk && std::fabs(lat) < (vehicle ? 1.0 : 0.65) && h.cut[1 - use].w <= 0) {
      h.cut[1 - use] = vec4(float(std::atan2(-out.x, -out.z)), float(stem + 0.10), 50.f, hi);
      h.front[1 - use] = h.front[use]; h.frontV[1 - use] = h.frontV[use]; h.frontS[1 - use] = -h.frontS[use];
    }
    if (fresh) {
      const int n = young ? 2 : trunk ? 4 : 6;
      for (int i = 0; i < n && h.stubs.size() < 34; i++) {
        const double da = (rnd() - 0.5) * (trunk ? 1.3 : 2.5), y = 0.25 + (double(hi) - 0.45) * (i + rnd()) / n;
        const double l = std::min(crown * 0.7, std::max(0.12, (double(h.cut[use].y) - stem * 0.5) / std::max(0.35, std::cos(da)) * (0.75 + 0.45 * rnd())));
        h.stubs.push_back(vec4(float(a + da), float(y), float(l + stem * 0.6), float((young ? 0.016 : 0.026) + 0.022 * rnd())));
      }
    }
    h.shaken = std::max(h.shaken, float(trunk ? H * (0.45 + 0.5 * hard) : hi + 0.9 + 1.2 * hard));
  }
  if (!again || trunk) {
    h.bendDir = float(std::atan2(dir.x, dir.z)); h.bendT = 0;
    h.bend = float(H * (trunk ? 0.028 + 0.075 * hard : 0.012 + 0.028 * hard) * (young ? 3.4 : 1));
  }
  // (Dec 31 2026, the user: the stem never breaks. A young one bows under what runs into it: under a car it stays down)
  if (trunk && young) h.lean = float(std::max(double(h.lean), H * (vehicle ? 0.80 : 0.10)));

  // ---- what flies: boughs from the gap, their twigs, chips of the light wood
  const double some = (fresh ? 1 : 0.35) * much;
  // (Dec 31 2026, the user: they break "too weird and too much": seventy twigs and a hundred puffs of needles flew along
  // with you and hid you. What a body really tears off: two or three boughs that drop where they grew, a few thin ends, a
  // little dust of needles; one hangs on by its bark)
  const int nb = int((1.2 + hard * 2.2) * some + 0.5), nt = int((4 + hard * 9) * some), nc = trunk ? int(2 + hard * 4) : int(hard * 2.5 * some), nn = int((8 + hard * 14) * std::sqrt(much) * (again ? 0.4 : 1));
  const double along0 = (at.x - C.x) * dir.x + (at.z - C.z) * dir.z;
  if (P_.size() + size_t(nb + nt + nc + nn) > MAX_PIECES) P_.erase(P_.begin(), P_.begin() + std::ptrdiff_t(std::min(P_.size(), P_.size() + size_t(nb + nt + nc + nn) - MAX_PIECES)));
  for (int i = 0; i < nb + nt + nc + nn; i++) {
    Piece e;
    e.kind = i < nb ? BOUGH : i < nb + nt ? TWIG : i < nb + nt + nc ? CHIP : NEEDLES;
    const double y = 0.30 + rnd() * (trunk ? std::min(top, 2.0) : top - 0.5), w = (rnd() - 0.5) * 2, r = trunk ? stem + rnd() * crown * 0.6 : std::max(stem + 0.15, std::fabs(lat) - 0.45 + 1.1 * rnd());
    const double al = trunk ? 0 : std::max(along0 + 0.5, w * chord);   // (how far along the crown it grew)
    e.p = C + out * r + (trunk ? side * (w * 0.55) : dir * al);
    e.p.y = C.y + y;
    const double fw = trunk ? 0.06 + 0.22 * rnd() : e.kind == BOUGH ? 0.08 + 0.16 * rnd() : e.kind == NEEDLES ? 0.15 + 0.35 * rnd() : 0.10 + 0.30 * rnd();
    e.v = dir * (sp * fw) + side * (sg * (trunk ? 0.4 + 1.8 * rnd() : e.kind == BOUGH ? 0.2 + 1.3 * rnd() : -0.6 + 3.4 * rnd()) + (trunk ? w : rnd() - 0.5) * (0.8 + sp * 0.10)) + dvec3(0, e.kind == BOUGH ? 0.2 + 0.9 * rnd() : 0.4 + rnd() * (0.9 + 1.4 * hard), 0);
    e.w = dvec3(rnd() - 0.5, rnd() - 0.5, rnd() - 0.5) * (e.kind == CHIP ? 26.0 + 12 * hard : e.kind == BOUGH ? 2.5 + 3 * hard : 6.0 + 7 * hard);
    // (the butt still toward the stem it came from)
    e.q = glm::angleAxis(std::atan2(out.x, out.z) + w * 0.7, dvec3(0, 1, 0)) * glm::angleAxis((rnd() - 0.5) * 0.9, dvec3(1, 0, 0));
    e.qT = e.q;
    e.s = float(e.kind == CHIP ? 0.05 + 0.15 * rnd() * rnd() : e.kind == TWIG ? 0.11 + 0.23 * rnd() * rnd() : e.kind == NEEDLES ? 0.30 + 0.35 * rnd() : clamp(crown * (0.18 + 0.20 * rnd()), 0.45, 1.05));
    e.t = trunk ? 0 : -std::max(0.0, al - along0 - 1.2) / (sp + SNAP_V);
    e.rest = false; e.lie = float(e.kind == BOUGH ? 0.10 * e.s : 0.012);
    P_.push_back(e);
  }
  // torn, not off: they drop from the edge of the gap and swing by their bark
  if (fresh && !young) {
    const TreeHurt& hh = scenery_->hurt(t);
    const int nh = int(rnd() * 2);
    for (int i = 0; i < nh; i++) {
      Piece e;
      const double a = std::atan2(out.x, out.z) + (rnd() - 0.5) * (trunk ? 0.9 : 1.5), y = std::min(top - 0.1, 1.0 + (double(i) + rnd()) / nh * (top - 1.0)), cutR = double(hh.cut[hh.cut[1].w > 0 && std::fabs(wrapPi(double(hh.cut[1].x) - a)) < 0.9 ? 1 : 0].y);
      e.kind = BOUGH; e.hang = true; e.rest = false; e.v = e.w = dvec3(0);
      e.p = C + dvec3(std::sin(a), 0, std::cos(a)) * clamp(cutR, stem + 0.10, crown * 0.8) + dvec3(0, y, 0);
      e.yaw = a; e.yawV = (rnd() - 0.2) * sp * 0.22 * (trunk ? 0.4 : -sg); e.th = 0.15 + 0.2 * rnd(); e.thV = 1.5 + 2 * rnd(); e.thT = 1.0 + 0.4 * rnd();
      e.s = float(clamp(crown * (0.30 + 0.22 * rnd()), 0.45, 1.05)); e.lie = 0; e.q = e.qT = glm::dquat(1, 0, 0, 0);
      e.t = trunk ? 0 : -std::max(0.0, glm::dot(e.p - C, dir) - along0 - 1.2) / (sp + SNAP_V);
      P_.push_back(e);
    }
  }
  // ---- the snow: thrown up where you went in, then what the shaken crown lets go, from low down up to its tip
  const dvec3 mid = C + out * std::max(0.3, std::fabs(lat) * 0.8) + dvec3(0, 1.1, 0);
  if (trunk) snow.sift(mid, v * 0.30 + dvec3(0, 0.8, 0), int((again ? 4 : 8) + 8 * hard), 0.7f);
  // (every bough lets go of its own snow as you strike it: many small puffs along your way, not one round cloud)
  // (few and fine: a grey cloud of them hid the boughs that were breaking)
  for (int i = 0, n = int(((again ? 1 : 4) + hard * 4) * much); i < n; i++) {
    const double al = trunk ? (rnd() - 0.5) * crown : std::max(along0 + 0.4, (rnd() * 2 - 1) * chord), r = trunk ? stem + rnd() * crown * 0.6 : std::max(stem + 0.1, std::fabs(lat) - 0.7 + 1.1 * rnd());
    falls_.push_back({C + out * r + (trunk ? side : dir) * al + dvec3(0, 0.4 + rnd() * (top - 0.4), 0), trunk ? 0.05 * rnd() : std::max(0.0, al - along0 - 0.4) / (sp + SNAP_V * 0.5), float(0.6 + 0.5 * hard), 3,
                      dir * (sp * (0.10 + 0.22 * rnd())) + side * (sg * (0.2 + 1.2 * rnd())) + dvec3(0, 0.4 * rnd() - 0.3, 0), float(0.45 + 0.35 * rnd()), 0});
  }
  if (!again && (trunk || (H > 3 && much > 0.5))) {
    const int waves = trunk ? 7 + int(hard * 7) : 4 + int(hard * 3);
    for (int i = 0; i < waves; i++) {
      const double f = double(i) / waves, a = rnd() * TAU, rr = crown * (1 - 0.75 * f) * (0.35 + 0.6 * rnd());
      // (a bough's load slides off in a veil: a streak of fine snow coming down, not a ball)
      const double y0 = C.y + H * (0.16 + (trunk ? 0.66 : 0.30) * f), t0 = 0.04 + 0.10 * i + 0.05 * rnd(), dn = 0.9 + 1.6 * rnd();
      for (int k = 0; k < 5; k++)
        falls_.push_back({dvec3(C.x + std::sin(a + (rnd() - 0.5) * 0.5) * rr, y0 - 0.22 * k * rnd(), C.z + std::cos(a + (rnd() - 0.5) * 0.5) * rr), t0 + 0.035 * k, float(crown * (0.42 - 0.25 * f)), int((trunk ? 6.0 : 4.2) * (0.6 + hard) + rnd()), dvec3(0, -dn, 0), 0.38f, 0});
    }
  }
  if (audio && !again) audio->impact("tree", float(trunk ? 0.35 + 0.65 * hard : 0.18 + 0.4 * hard));
}

// Too slow to break anything (under 50 km/h): the boughs bend round you (scenery pressBoughs), let go of the snow on them
// and of a few needles, the tree stirs
void TreeFx::brush(const Tree& t, const dvec3& at, const dvec3& dir, const dvec3& out, double lat, double sp, bool trunk, bool again, double top, double crown, double stem, SnowTrails& snow, Audio* audio) {
  const double hard = clamp(sp / 14, 0.1, 1.0), foot = at.y - double(t.y);
  const dvec3 C(double(t.x), at.y, double(t.z)), side(dir.z, 0, -dir.x);
  TreeHurt& h = scenery_->hurt(t);
  if (again && !trunk) return;
  h.bendDir = float(std::atan2(dir.x, dir.z)); h.bendT = 0;
  h.bend = float(double(t.s) * (trunk ? 0.02 + 0.03 * hard : 0.004 + 0.012 * hard) * (t.type == 4 ? 3 : 1));
  if (trunk && t.type == 4) h.bend = std::max(h.bend, float(double(t.s) * 0.35));
  // the snow on what you pushed aside
  const float a = float(std::atan2(out.x, out.z)), cut = float(std::max(stem + 0.1, std::fabs(lat) - 0.7));
  int use = -1;
  for (int k = 0; k < 2; k++) if (h.cut[k].w != 0 && std::fabs(wrapPi(double(h.cut[k].x) - a)) < 0.9 && h.cut[k].z > 10) use = k;
  bool loaded = false;
  if (use < 0) for (int k = 1; k >= 0; k--) if (h.cut[k].w == 0) use = k;
  if (use >= 0 && h.cut[use].w <= 0) {
    const float y = h.cut[use].w < 0 ? std::min(h.cut[use].y, cut) : cut;
    loaded = h.cut[use].w == 0 || y < h.cut[use].y - 0.2f;
    h.cut[use] = vec4(a, y, 50.f, -float(foot + top)); h.front[use] = 99;
  }
  h.shaken = std::max(h.shaken, float(foot + top + 0.3));
  // a breath of needles and the powder that lay on them
  snow_ = &snow;
  const int nn = int(2 + 6 * hard), nt = rnd() < 0.5 * hard ? 1 : 0;
  if (P_.size() + size_t(nn + nt) > MAX_PIECES) P_.erase(P_.begin(), P_.begin() + std::min<std::ptrdiff_t>(std::ptrdiff_t(P_.size()), nn + nt));
  for (int i = 0; i < nn + nt; i++) {
    Piece e;
    e.kind = i < nn ? NEEDLES : TWIG;
    e.p = at + dir * (0.3 + 0.5 * rnd()) + side * ((rnd() - 0.5) * 0.9) + dvec3(0, 0.5 + 1.2 * rnd(), 0);
    e.v = dir * (sp * (0.1 + 0.2 * rnd())) + side * ((rnd() - 0.5) * 1.6) + dvec3(0, 0.3 + 0.6 * rnd(), 0);
    e.w = dvec3(rnd() - 0.5, rnd() - 0.5, rnd() - 0.5) * 8.0;
    e.q = e.qT = glm::angleAxis(rnd() * TAU, dvec3(0, 1, 0));
    e.s = float(e.kind == TWIG ? 0.12 + 0.12 * rnd() : 0.22 + 0.2 * rnd()); e.t = 0; e.rest = false; e.lie = 0.012f;
    P_.push_back(e);
  }
  if (loaded || trunk)
    for (int i = 0, n = int(3 + 5 * hard); i < n; i++)
      falls_.push_back({C + out * std::max(stem + 0.2, std::fabs(lat) - 0.4 + 0.9 * rnd()) + dir * ((rnd() - 0.5) * crown * 0.8) + dvec3(0, 0.6 + rnd() * (top - 0.5), 0), 0.25 * rnd(), float(0.4 + 0.3 * hard), 3,
                        dir * (sp * 0.12 * rnd()) + dvec3(0, -0.3 - 0.5 * rnd(), 0), float(0.35 + 0.25 * rnd()), 0});
  if (audio && !again) audio->impact("tree", float(trunk ? 0.3 + 0.4 * hard : 0.08 + 0.18 * hard));
}

void TreeFx::update(double dt) {
  if (dt <= 0) return;
  if (scenery_) scenery_->updateHurt(dt);
  for (size_t i = 0; i < falls_.size();) {
    Fall& f = falls_[i];
    if ((f.t -= dt) > 0) { i++; continue; }
    if (snow_) snow_->sift(f.p, f.v, f.n, f.size);
    falls_[i] = falls_.back(); falls_.pop_back();
  }
  for (Piece& e : P_) {
    e.t += dt;
    if (e.t < 0) continue;
    if (e.rest && e.t > 1.5) continue;   // (it lies: nothing left to do)
    if (e.hang) {
      if (e.t > 14) continue;
      e.thV += (30 * (e.thT - e.th) - 1.9 * e.thV) * dt; e.th += e.thV * dt;
      e.yawV *= std::exp(-dt * 2.2); e.yaw += e.yawV * dt;
      e.q = glm::angleAxis(e.yaw, dvec3(0, 1, 0)) * glm::angleAxis(e.th, dvec3(1, 0, 0));
      continue;
    }
    const double gy = world_.groundHeight(e.p.x, e.p.z, e.p.y + 0.4), lie = double(e.lie);
    if (!e.rest) {
      e.v.y -= 9.81 * dt;
      const double drag = std::exp(-dt * (e.kind == NEEDLES ? 5.0 : e.kind == TWIG ? 2.6 : e.kind == CHIP ? 0.7 : 1.5));   // (needles catch the air)
      e.v *= drag; e.w *= std::exp(-dt * 0.8);
      e.p += e.v * dt;
      const double wl = glm::length(e.w);
      if (wl > 1e-4) e.q = glm::normalize(glm::angleAxis(wl * dt, e.w / wl) * e.q);
      if (e.p.y < gy + lie) {
        e.p.y = gy + lie;
        if (e.v.y < -2.6 && e.kind == BOUGH) { e.v.y *= -0.20; e.v.x *= 0.62; e.v.z *= 0.62; e.w *= 0.5; }
        else {   // it lies down flat on the slope, as it was heading
          e.rest = true; e.t = 0;
          const double k = 0.5;
          const dvec3 n = glm::normalize(dvec3(world_.groundHeight(e.p.x - k, e.p.z, e.p.y + 1) - world_.groundHeight(e.p.x + k, e.p.z, e.p.y + 1), 2 * k, world_.groundHeight(e.p.x, e.p.z - k, e.p.y + 1) - world_.groundHeight(e.p.x, e.p.z + k, e.p.y + 1)));
          const dvec3 up = e.q * dvec3(0, 1, 0);
          dvec3 ax = glm::cross(up, n);
          const double sa = glm::length(ax), ang = std::atan2(sa, glm::dot(up, n));
          e.qT = (sa > 1e-6 ? glm::angleAxis(ang, ax / sa) : glm::dquat(1, 0, 0, 0)) * e.q;
          if (e.kind == NEEDLES) { const dvec3 u(0, 1, 0), cx = glm::cross(u, n); const double cs = glm::length(cx); e.qT = cs > 1e-6 ? glm::angleAxis(std::atan2(cs, n.y), cx / cs) : glm::dquat(1, 0, 0, 0); }
          if (e.kind == CHIP) e.qT = glm::angleAxis((rnd() - 0.5) * 1.1, e.qT * dvec3(1, 0, 0)) * e.qT;   // (some stick up out of the snow)
        }
      }
    } else {
      const double f = std::min(1.0, dt * 7);
      e.v.x *= 1 - f * 0.7; e.v.z *= 1 - f * 0.7;
      e.p.x += e.v.x * dt; e.p.z += e.v.z * dt;
      e.q = glm::slerp(e.q, e.qT, f);
      e.p.y = gy + lie;
    }
  }
}

void TreeFx::draw(Renderer& r, int b, const Model* m, std::vector<glm::dmat4>& list) {
  if (!m || list.empty()) return;
  if (cap_[b] < list.size()) { if (cap_[b]) batch_[b].release(*dev_); cap_[b] = uint32_t(list.size() + list.size() / 2 + 32); batch_[b].init(*dev_, *m, cap_[b]); }
  const dvec3 o = r.camera().pos;
  static std::vector<MatrixInstanceBatch::Inst> inst;
  inst.clear();
  for (const glm::dmat4& M : list) inst.push_back(MatrixInstanceBatch::pack(M, o, vec4(0.3f, 0.7f, 0, b == BOUGH || b == TWIG ? -1.f : 0.f)));   // (-1: without the snow it carried)
  batch_[b].upload(*dev_, inst);
  r.submitInstances(batch_[b], o, 0, b != CHIP && b != NEEDLES);
}

void TreeFx::submit(Renderer& r) {
  if (!scenery_ || !dev_) return;
  const dvec3 eye = r.camera().pos;
  static std::vector<glm::dmat4> L[5];
  for (auto& l : L) l.clear();
  auto at = [](const dvec3& p, const glm::dquat& q, const dvec3& s) { return glm::translate(glm::dmat4(1), p) * glm::mat4_cast(q) * glm::scale(glm::dmat4(1), s); };
  for (const Piece& e : P_) {
    if (e.t < 0) continue;
    const double d = glm::length(e.p - eye);
    if (d > (e.kind == BOUGH ? 140 : e.kind == TWIG ? 70 : e.kind == NEEDLES ? 40 : 32)) continue;
    if (e.kind == NEEDLES && e.rest && e.t > 60) continue;
    const dvec3 ext(double(e.s) + 0.1);
    if (!r.visible(e.p - ext, e.p + ext) && !(d < 40 && e.kind != CHIP)) continue;
    // (a chip or a twig right in front of the eye would fill half the picture: it shrinks away as it comes close)
    const double nearK = e.kind == BOUGH ? (e.hang || e.rest ? 1 : clamp((d - 1.0) / 1.8, 0.0, 1.0)) : clamp((d - 0.7) / (e.kind == CHIP ? 2.6 : 1.4), 0.0, 1.0);
    if (nearK <= 0.02) continue;
    if (e.hang) {
      const dvec3 c = e.p + e.q * dvec3(0, 0, 0.48 * e.s);
      L[BOUGH].push_back(at(c, e.q, dvec3(e.s)));
      continue;
    }
    if (e.kind == NEEDLES) {   // (they drift apart as they fly, and lie flat on the snow)
      const double k = e.s * nearK * (e.rest ? 1.9 : 0.7 + std::min(1.2, e.t * 2.0));
      L[NEEDLES].push_back(at(e.p, e.rest ? e.qT : e.q, dvec3(k, e.rest ? 0.03 * k : k, k)));
      continue;
    }
    L[e.kind].push_back(at(e.p, e.q, dvec3(e.s * nearK)));
    if (e.kind == BOUGH && d < 45)   // its broken butt: the light wood
      L[3].push_back(at(e.p + e.q * dvec3(0, 0.045 * e.s, -0.50 * e.s), e.q * glm::angleAxis(PI, dvec3(0, 1, 0)), dvec3(0.036, 0.036, 0.16 + 0.07 * e.s)));
  }
  // the ends left on the trees
  for (const TreeHurt& h : scenery_->hurts()) {
    const dvec3 B(double(h.tree.x), double(h.tree.y), double(h.tree.z));
    if (std::hypot(B.x - eye.x, B.z - eye.z) > 60) continue;
    for (const vec4& s : h.stubs) {
      const glm::dquat q = glm::angleAxis(double(s.x), dvec3(0, 1, 0)) * glm::angleAxis(0.16 - 0.10 * std::fmod(double(s.y) * 7, 1.0), dvec3(1, 0, 0));
      L[3].push_back(at(B + dvec3(0, s.y, 0), q, dvec3(s.w, s.w, s.z)));
    }
  }
  draw(r, 0, bough_.get(), L[0]); draw(r, 1, twig_.get(), L[1]); draw(r, 2, chip_.get(), L[2]); draw(r, 3, stub_.get(), L[3]); draw(r, 4, needles_.get(), L[4]);
}

} // namespace sl
