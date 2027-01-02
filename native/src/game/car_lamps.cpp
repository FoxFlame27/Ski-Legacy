#include "game/car_lamps.h"
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "game/cardamage.h"
#include "game/vehicles.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {
namespace {
// the signature's roles, as tools/cars/light_signs.py writes them
enum Role { DRL, LOW, TAIL, BRAKE, THIRD, REV, IND_F, IND_R, ROLES };
const char* const ROLE[ROLES] = {"drl", "low", "tail", "brake", "third", "rev", "indf", "indr"};
constexpr int STYLES = 4;   // (a smooth light guide, a row of LEDs, a round lens, a flat panel)
} // namespace

float lampDusk(float night) { return std::round((0.3f + 0.7f * night) * 10) / 10; }

void CarLamps::init(gfx::Device& dev) {
  dev_ = &dev;
  // the faces of light one under the other: 64 x 32 each, bright in the middle, soft at the edge
  constexpr int W = 64, H = 32;
  std::vector<uint8_t> px(size_t(W * H * STYLES * 4));
  auto soft = [](float q, float a, float b) { const float t = std::clamp((b - q) / (b - a), 0.f, 1.f); return t * t * (3 - 2 * t); };
  for (int s = 0; s < STYLES; s++) for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    const float u = (float(x) + 0.5f) / W, v = std::fabs((float(y) + 0.5f) / H * 2 - 1);
    float k = soft(v, 0.35f, 0.94f);
    if (s == 1) { const float q = (std::fmod(u * 4, 1.f) - 0.5f) * 2; k *= 0.22f + 0.78f * std::exp(-q * q / 0.22f); }
    else if (s == 2) { const float q = std::hypot(u * 2 - 1, v); k = soft(q, 0.1f, 0.97f) * (0.30f + 0.70f * std::exp(-q * q / 0.16f)); }
    else if (s == 3) k = soft(v, 0.80f, 0.98f);
    const uint8_t c = uint8_t(std::pow(std::clamp(k, 0.f, 1.f), 1.f / 2.2f) * 255);
    uint8_t* p = &px[size_t(((s * H + y) * W + x) * 4)];
    p[0] = p[1] = p[2] = c; p[3] = 255;
  }
  gfx::TextureDesc d;
  d.width = W; d.height = H * STYLES; d.format = gfx::TexFormat::SRGBA8; d.wrap = gfx::Wrap::Clamp;
  face_ = dev.createTexture(d, px.data());
}

void CarLamps::load(platform::Platform& p, const AssetPaths& paths) {
  std::vector<uint8_t> b;
  if (!paths.readData(p, "car_lights.json", b)) { SL_ERROR("car lamps: no signatures (car_lights.json)"); return; }
  const auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
  if (!j.is_object()) { SL_ERROR("car lamps: car_lights.json can't be read"); return; }
  for (const auto& [name, car] : j.items()) {
    std::vector<Stroke>& out = sign_[name];
    const auto& list = car["strokes"];
    if (car.contains("old")) for (int i = 0; i < 10; i++) old_[name][size_t(i)] = car["old"][size_t(i)].get<float>();
    for (const auto& s : list) {
      Stroke k;
      const std::string role = s.value("role", "");
      k.role = -1;
      for (int i = 0; i < ROLES; i++) if (role == ROLE[i]) k.role = i;
      k.style = std::clamp(s.value("style", 0), 0, STYLES - 1);
      const auto& e = s["e"];   // (mm: the two edges' points by turns)
      for (size_t i = 0; i + 5 < e.size(); i += 6) {
        k.a.push_back(vec3(e[i].get<float>(), e[i + 1].get<float>(), e[i + 2].get<float>()) * 0.001f);
        k.b.push_back(vec3(e[i + 3].get<float>(), e[i + 4].get<float>(), e[i + 5].get<float>()) * 0.001f);
      }
      if (k.role >= 0 && k.a.size() > 1) out.push_back(std::move(k));
    }
  }
}

// a car's signature as ribbons of light, one model per role and side
void CarLamps::signature(Set& L, const std::string& name) const {
  const auto it = sign_.find(name);
  if (it == sign_.end() || !face_) return;
  if (const auto o = old_.find(name); o != old_.end()) std::copy(o->second.begin(), o->second.end(), L.old);
  Material m;
  m.baseColor = vec4(0, 0, 0, 1); m.metallic = 0; m.roughness = 1; m.emissive = vec3(1); m.emissiveTex = face_;
  m.shading = 5; m.additive = true; m.alpha = Material::Alpha::Blend; m.doubleSided = true;
  for (int role = 0; role < ROLES; role++) for (int side = 0; side < 3; side++) {   // (left, right, across the middle)
    Geo g[2];
    for (const Stroke& s : it->second) {
      if (s.role != role) continue;
      float lo = 1e9f, hi = -1e9f;
      for (const vec3& p : s.a) { lo = std::min(lo, p.x); hi = std::max(hi, p.x); }
      if ((lo > -0.05f ? 0 : hi < 0.05f ? 1 : 2) != side) continue;
      // (along its length in units of its own breadth, so that LEDs are round; a lens once across)
      std::vector<float> at(s.a.size(), 0);
      float wide = 0;
      for (size_t i = 0; i < s.a.size(); i++) { wide += glm::length(s.a[i] - s.b[i]) / float(s.a.size()); if (i) at[i] = at[i - 1] + glm::length((s.a[i] + s.b[i] - s.a[i - 1] - s.b[i - 1]) * 0.5f); }
      const float all = std::max(at.back(), 1e-4f);
      const float reps = s.style == 2 ? 0.25f : std::max(1.f, std::round(all / std::max(wide, 1e-3f) * 0.8f)) * 0.25f;
      for (int f = 0; f < 2; f++) {
        const float w = f ? 1.9f : 1.f;
        const vec3 out(0, 0, (s.a[0].z > 0 ? 1.f : -1.f) * (f ? 0.006f : 0.f));
        auto put = [&](size_t i, float u) {
          const vec3 c = (s.a[i] + s.b[i]) * 0.5f, h = (s.a[i] - s.b[i]) * 0.5f * w;
          for (int e = 0; e < 2; e++) {
            g[f].pos.push_back(c + (e ? -h : h) + out); g[f].nor.push_back(vec3(0, 0, s.a[i].z > 0 ? 1 : -1)); g[f].col.push_back(vec3(1));
            g[f].uv.push_back(vec2(u, (float(s.style) + (e ? 0.985f : 0.015f)) / STYLES));
          }
        };
        // (the picture of a row of LEDs is four long: a new piece wherever it starts over)
        for (size_t i = 0; i + 1 < s.a.size(); i++) {
          float u0 = at[i] / all * reps, u1 = at[i + 1] / all * reps;
          const float base = std::floor(u0 + 1e-4f);
          u0 -= base; u1 -= base;
          if (s.style == 2) { u0 = at[i] / all; u1 = at[i + 1] / all; }
          else if (s.style != 1) u0 = u1 = 0.5f;
          const uint32_t v = uint32_t(g[f].pos.size());
          put(i, std::clamp(u0, 0.f, 1.f)); put(i + 1, std::clamp(u1, 0.f, 1.f));
          g[f].idx.insert(g[f].idx.end(), {v, v + 1, v + 3, v, v + 3, v + 2});
        }
      }
    }
    if (g[0].idx.empty()) continue;
    Line l;
    l.role = role;
    vec3 mn(1e9f), mx(-1e9f);
    for (const vec3& p : g[0].pos) { mn = glm::min(mn, p); mx = glm::max(mx, p); }
    l.c = (mn + mx) * 0.5f; l.r = glm::length(mx - mn) * 0.5f;
    l.near = buildModel(*dev_, {{g[0], m}}, "light_sign"); l.far = buildModel(*dev_, {{g[1], m}}, "light_sign_far");
    L.lines.push_back(std::move(l));
  }
}

// The lamps of a car model, once: an emission-only overlay model per exported lamp part (the car's own triangles,
// glowing through the GLB material's base colour map), and carlights.js halos(): a sprite per lamp, a little out
// from its lens (tail, the third brake light as one bar, head, reversing: its own lamps or the inner part of the tails).
const CarLamps::Set& CarLamps::of(const VehicleModel& vm) {
  auto it = sets_.find(&vm);
  if (it != sets_.end()) return it->second;
  Set L;
  static const char* KINDS[10] = {"head", "high", "drl", "tail", "third", "brake", "rev", "ind", "lensF", "lensR"};
  auto kindOf = [](const std::string& k) { for (int i = 0; i < 10; i++) if (k == KINDS[i]) return i; return -1; };
  const VehicleModel& src = vm.lampsFrom ? *vm.lampsFrom : vm;
  const CarSpec& s = *src.spec;
  bool hasInd = false;
  for (const CarSpec::LampPart& p : s.lampParts) {
    int kind = kindOf(p.kind);
    if (kind < 0) continue;
    if (kind == 2) L.hasDrl = true;
    if (kind == 7) hasInd = true;   // (the indicators: lit only as hazards, on a crashed / knocked car or a wreck)
    Geo g;
    size_t n = p.pos.size() / 3;
    g.pos.resize(n); g.nor.assign(n, vec3(0, 1, 0)); g.uv.resize(n); g.col.assign(n, vec3(1));
    for (size_t i = 0; i < n; i++) { g.pos[i] = vec3(p.pos[i * 3], p.pos[i * 3 + 1], p.pos[i * 3 + 2]); g.uv[i] = vec2(p.uv[i * 2], p.uv[i * 2 + 1]); }
    g.idx = p.idx;
    Material m;
    m.baseColor = vec4(0, 0, 0, 1); m.metallic = 0; m.roughness = 1;
    m.emissive = vec3(1);
    if (p.map && p.mat >= 0 && size_t(p.mat) < src.matTex.size()) m.emissiveTex = src.matTex[size_t(p.mat)];
    m.shading = 5; m.additive = true; m.alpha = Material::Alpha::Blend; m.doubleSided = true;
    // (the JS lights the lamp's own material: see-through lamp glass shows its opacity's share of the emission,
    // which the boost makes up for; added on top here, so the share is applied to the boost)
    L.parts.push_back({kind, p.tier, p.boost * p.alpha, buildModel(*dev_, {{g, m}}, "lamp")});
  }
  auto cl = [](float v, float a, float b) { return std::min(b, std::max(a, v)); };
  auto out = [](const CarSpec::LampAnchor& a) { return a.c.z > 0 ? a.size.z / 2 + 0.05f : -a.size.z / 2 - 0.05f; };
  const std::vector<CarSpec::LampAnchor>* tails = nullptr;
  bool ownRev = false;
  for (const auto& [k, list] : s.lampHalo) { if (k == "tail") tails = &list; if (k == "rev" && !list.empty()) ownRev = true; }
  for (const auto& [k, list] : s.lampHalo) {
    if (list.empty()) continue;
    if (k == "tail") for (const auto& a : list) L.halos.push_back({3, vec3(a.c.x, a.c.y, a.c.z + out(a)), cl(a.size.x * 1.5f, 0.42f, 0.85f), cl(a.size.y * 2.4f, 0.3f, 0.6f), a.c.z >= 0 ? 1.f : -1.f});
    else if (k == "third") {
      vec3 mn(1e9f), mx(-1e9f);
      for (const auto& a : list) { mn = glm::min(mn, a.c - a.size * 0.5f); mx = glm::max(mx, a.c + a.size * 0.5f); }
      L.halos.push_back({4, vec3((mn.x + mx.x) / 2, (mn.y + mx.y) / 2, mn.z - 0.05f), cl((mx.x - mn.x) * 1.6f, 0.4f, 0.9f), 0.24f, -1.f});
    } else if (k == "head") {
      float z = -1e9f, y = 0;
      for (const auto& a : list) {
        L.halos.push_back({0, vec3(a.c.x, a.c.y, a.c.z + out(a)), cl(a.size.x * 1.2f, 0.3f, 0.6f), cl(a.size.y * 2, 0.22f, 0.4f), a.c.z >= 0 ? 1.f : -1.f});
        z = std::max(z, a.c.z + a.size.z / 2); y += a.c.y;
      }
      L.hasHead = true; L.headZ = z; L.headY = y / float(list.size());
    } else if (k == "rev") for (const auto& a : list) L.halos.push_back({6, vec3(a.c.x, a.c.y, a.c.z + out(a)), 0.4f, 0.3f, a.c.z >= 0 ? 1.f : -1.f});
  }
  if (!ownRev && tails) for (const auto& a : *tails) L.halos.push_back({6, vec3(a.c.x * 0.72f, a.c.y - a.size.y * 0.12f, a.c.z + out(a) - 0.01f), 0.36f, 0.26f, -1.f});
  // the indicators' halos (carlights.js halos: 'ind'): at the model's own amber lamps (a side repeater shows from
  // anywhere: dir 0), else at the outer edge of the head / tail lamps
  {
    const float hl = vm.size.z * 0.5f;
    const std::vector<CarSpec::LampAnchor>* ind = nullptr;
    const std::vector<CarSpec::LampAnchor>* heads = nullptr;
    for (const auto& [k, list] : s.lampHalo) { if (k == "ind") ind = &list; if (k == "head") heads = &list; }
    auto has = [&](float sign) { if (ind) for (const auto& a : *ind) if (a.c.z * sign > hl * 0.45f) return true; return false; };
    auto sgn = [](float v) { return v > 0 ? 1.f : v < 0 ? -1.f : 0.f; };
    if (ind) for (const auto& a : *ind) { const bool end = std::fabs(a.c.z) > hl * 0.45f; const float z = a.c.z + (end ? out(a) : 0.f); L.halos.push_back({7, vec3(a.c.x, a.c.y, z), 0.32f, 0.24f, std::fabs(z) <= hl * 0.45f ? 0.f : z >= 0 ? 1.f : -1.f}); }
    if (!has(1) && heads) for (const auto& a : *heads) L.halos.push_back({7, vec3(a.c.x + sgn(a.c.x) * a.size.x * 0.4f, a.c.y, a.c.z + out(a) + 0.01f), 0.34f, 0.26f, a.c.z + out(a) + 0.01f >= 0 ? 1.f : -1.f});
    if (!has(-1) && tails) for (const auto& a : *tails) L.halos.push_back({7, vec3(a.c.x + sgn(a.c.x) * a.size.x * 0.4f, a.c.y, a.c.z + out(a) - 0.01f), 0.34f, 0.26f, a.c.z + out(a) - 0.01f >= 0 ? 1.f : -1.f});
    L.indF = hasInd && has(1); L.indR = hasInd && has(-1);
  }
  signature(L, vm.spec ? vm.spec->name : s.name);
  // (an indicator is a strip in the lamp, not the whole glass; a car without one of its own turns its daytime light amber)
  for (const Line& l : L.lines) { L.indF = L.indF || l.role == IND_F; L.indR = L.indR || l.role == IND_R; L.hasLine = L.hasLine || l.role == DRL; }
  L.swap = !L.indF && (L.hasLine || L.hasDrl);
  return sets_.emplace(&vm, std::move(L)).first->second;
}

void CarLamps::draw(Renderer& r, VehicleDraw& vd, const VehicleModel& vm, const glm::dmat4& M, const On& on, const dvec3& eye, double d, float night, const std::vector<Dent>* dents) {
  const float head = on.head, tail = on.tail, bk = on.brake, drl = on.drl, rv = on.reverse;
  // carlights.js K: emissive intensity per lamp tier (core: the LED / DRL emitters, tex: the textured lamp graphics,
  // plain lenses) and its colours; lampsOn's sums per kind
  static const float K_HEAD[3] = {6, 3, 1.5f}, K_HIGH[3] = {0.9f, 0.5f, 0.3f}, K_DAYH[3] = {2, 0.6f, 0.35f}, K_DRL[3] = {3.2f, 1.4f, 1},
                     K_TAIL[3] = {0.8f, 1, 0.65f}, K_BRAKE[3] = {1.4f, 1.6f, 1.3f}, K_THIRD[3] = {2.2f, 2.4f, 2}, K_REV[3] = {3, 2, 1.4f};
  const vec3 C_HEAD(1, 0.93f, 0.82f), C_DRL(0.9f, 0.95f, 1), C_RED(1, 0.006f, 0), C_REV(0.95f, 0.97f, 1), C_AMBER(1, 0.36f, 0.015f);
  static const float K_IND[3] = {2.6f, 2.2f, 1.8f};
  const float dk = lampDusk(night);
  const Set& L = of(vm);
  const float dayH = L.hasDrl ? 0.f : drl;
  // the lamps' own graphics light up (the same triangles as the JS, the same intensities)
  if (d < 160)
    for (const LampModel& p : L.parts) {
      vec3 col = C_RED;
      float k = 0;
      int t = p.tier;
      switch (p.kind) {
        case 0: col = C_HEAD; k = head * K_HEAD[t] + dayH * K_DAYH[t]; break;
        case 1: col = C_HEAD; k = head * K_HIGH[t]; break;
        case 2: col = L.swap && on.blink ? C_AMBER : C_DRL; k = (L.swap && on.blink ? 1.f : std::max(drl, head * 0.75f)) * K_DRL[t]; break;
        case 3: k = tail * K_TAIL[t] + bk * K_BRAKE[t]; break;
        case 4: case 5: k = bk * K_THIRD[t]; break;
        case 6: col = C_REV; k = rv * K_REV[t]; break;
        case 7: col = C_AMBER; k = on.blink ? K_IND[t] : 0.f; break;
        case 8: if (on.blink && !L.indF && !L.swap) { col = C_AMBER; k = 1.2f; } else { col = C_HEAD; k = head * 0.22f + dayH * 0.05f; } break;
        case 9: if (on.blink && !L.indR) { col = C_AMBER; k = 1.2f; } else k = tail * 0.3f + bk * 0.75f; break;
        default: break;
      }
      k *= p.boost * L.old[p.kind];
      if (dents && p.model && k > 0.004f) {   // (its own lens's bounding sphere, cardamage.js dentInstance)
        const vec3 bc = (p.model->bmin + p.model->bmax) * 0.5f;
        if (lampSmashed(dents, bc, glm::length(p.model->bmax - p.model->bmin) * 0.5f)) k = 0;
      }
      if (k > 0.004f && p.model) vd.add(p.model.get(), M, 0, vec4(col * k, 1));
    }
  // the halos: the soft glow round each lit lamp, only from in front of it (carlights.js halos / haloFacing)
  for (const LampHalo& h : L.halos) {
    float o = 0;
    vec3 col(1, 0.04f, 0.01f);
    switch (h.kind) {
      case 3: o = (tail * 0.16f + bk * 0.5f) * dk; break;
      case 4: o = bk * 0.45f * dk; break;
      case 0: o = (head * 0.3f + dayH * 0.06f + (L.hasDrl ? drl * 0.04f : 0.f)) * dk; col = vec3(1, 0.88f, 0.7f); break;
      case 6: o = rv * 0.42f * dk; col = vec3(0.85f, 0.9f, 1); break;
      case 7: o = on.blink ? 0.6f * (0.45f + 0.55f * dk) : 0.f; col = vec3(1, 0.42f, 0.04f); break;
      default: break;
    }
    o = std::min(1.f, o);
    if (o <= 0.004f) continue;
    if (dents && lampSmashed(dents, h.p, std::max(h.sx, h.sy) * 0.5f + 0.1f)) continue;
    dvec3 p = dvec3(M * glm::dvec4(h.p, 1));
    dvec3 toEye = eye - p;
    double dl = glm::length(toEye);
    if (dl < 1e-3) continue;
    toEye /= dl;
    dvec3 axis = glm::normalize(dvec3(M[2])) * double(h.dir);
    float face = h.dir == 0 ? 1.f : float(smoothstep(0.17, 0.6, glm::dot(axis, toEye)));   // (LAMP_DIR 0: a side repeater, always)
    if (face < 0.003f) continue;
    Particle q;
    q.pos = p + toEye * 0.1;
    q.size = h.sx * (L.lines.empty() ? 0.5f : 0.38f);   // (a signature of its own glows by itself)
    q.seed = h.sy / std::max(h.sx, 1e-3f);
    q.color = vec4(col, o * face * face);
    q.soft = 0.1f;
    q.kind = 3;
    r.addParticle(q);
  }
  // its signature
  if (d > 200) return;
  for (const Line& l : L.lines) {
    vec3 col = C_RED;
    float k = 0;
    switch (l.role) {
      case DRL: col = L.swap && on.blink ? C_AMBER : C_DRL; k = L.swap && on.blink ? 3.4f : std::max(drl, head * 0.8f) * 4.2f; break;
      case LOW: col = C_HEAD; k = head * 9.f; break;
      case TAIL: k = tail * 1.5f + bk * 1.2f; break;
      case BRAKE: k = bk * 4.2f; break;
      case THIRD: k = bk * 3.6f; break;
      case REV: col = C_REV; k = rv * 3.2f; break;
      case IND_F: case IND_R: col = C_AMBER; k = on.blink ? 3.4f : 0.f; break;
      default: break;
    }
    if (k < 0.01f || (dents && lampSmashed(dents, l.c, l.r))) continue;
    // (a line of light a pixel wide would flicker: from afar it is broader and as much weaker)
    const float f = float(std::clamp((d - 16) / 14, 0.0, 1.0));
    if (f < 1) vd.add(l.near.get(), M, 0, vec4(col * k * (1 - f), 1));
    if (f > 0) vd.add(l.far.get(), M, 0, vec4(col * k * f * 0.75f, 1));
  }
}

} // namespace sl
