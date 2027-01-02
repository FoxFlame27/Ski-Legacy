#include "core/flat_map.h"
#include "game/vehicles.h"
#include "core/disjoint.h"
#include "game/window_view.h"
#include "engine/beside.h"
#include "engine/beside_assets.h"
#include "engine/tex_stream.h"
#include "engine/vertex_pack.h"
#include "game/cabin.h"
#include "game/wipers.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "game/carconfigui.h"
#include "world/resort.h"
#include <meshoptimizer.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <functional>
#include <future>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace sl {

// how far out a steering wheel's rim reaches, all the way round (72 places clockwise from its top): p in the wheel's own frame,
// round its centre; only what lies near `along` the column counts
std::shared_ptr<const std::vector<float>> rimRound(const std::vector<std::pair<const vec3*, size_t>>& parts, float tilt, float along) {
  const vec3 A(0, -std::sin(tilt), std::cos(tilt)), U = glm::normalize(glm::cross(A, vec3(1, 0, 0)));
  std::vector<float> out(72, 0.f);
  for (const auto& [p, n] : parts) for (size_t i = 0; i < n; i++) {
    const float a = glm::dot(p[i], A);
    if (std::fabs(a - along) > 0.03f) continue;
    const float x = -p[i].x, y = glm::dot(p[i], U), r = std::hypot(x, y);
    if (r < 0.11f || r > 0.25f) continue;
    const int k = int(std::lround(std::atan2(x, y) / float(2 * PI) * 72)) + 72;
    for (int q = -1; q <= 1; q++) { float& o = out[size_t((k + q) % 72)]; o = std::max(o, r); }
  }
  for (float v : out) if (v < 0.11f) return nullptr;
  std::vector<float> even(72);
  for (size_t k = 0; k < 72; k++) even[k] = (out[(k + 71) % 72] + 2 * out[k] + out[(k + 1) % 72]) / 4;
  return std::make_shared<const std::vector<float>>(std::move(even));
}


namespace {
// cars.js carTemplate: real glass turned plain tinted glass (no transmission pass), tail-light glass red, lamps clear
Material glassMat(bool red, bool clear) {
  Material m;
  // (a lamp's cover is as good as invisible but for what it mirrors: at 45 % of a pale grey every lamp had a cataract)
  m.baseColor = red ? vec4(hexColor("#7a0c0c"), 0.7f) : clear ? vec4(0.02f, 0.022f, 0.025f, 0.08f) : vec4(hexColor("#161d24"), 0.42f);
  m.roughness = 0.06f; m.metallic = 0; m.clearcoat = 1;
  m.alpha = Material::Alpha::Blend;
  m.doubleSided = true;
  return m;
}
std::shared_ptr<Model> withHidden(const std::shared_ptr<Model>& base, const std::vector<std::string>& hide) {
  auto m = std::make_shared<Model>(*base);
  // (hidden by a zero scale: the instanced draw keeps one vertex input per primitive in node order)
  for (auto& n : m->nodes) for (auto& h : hide) if (n.name == h) n.s = vec3(0);
  return m;
}
// What the models' files say about their wheels, put right: rims as white as plaster are silver, a tyre is rubber (three of
// the cars had it as polished metal)
void wheelMaterials(Model& m) {
  for (Material& q : m.materials) {
    std::string n = q.name;
    for (char& c : n) c = char(std::tolower(uint8_t(c)));
    auto has = [&](const char* k) { return n.find(k) != std::string::npos; };
    if (has("rim") && !has("trim") && !has("blur") && q.metallic > 0.5f) {
      const float l = std::max(q.baseColor.x, std::max(q.baseColor.y, q.baseColor.z));
      if (l > 0.6f) { const vec3 c = vec3(q.baseColor) * (0.42f / l) * vec3(0.98f, 1.f, 1.03f); q.baseColor = vec4(c, q.baseColor.w); }
      q.roughness = std::clamp(q.roughness, 0.24f, 0.5f);
    } else if ((has("tire") || has("tyre") || has("rubber")) && !has("rim")) { q.metallic = 0; q.roughness = std::max(q.roughness, 0.8f); }
  }
}
} // namespace

struct CarCopies;
static void splitWheels(gfx::Device& dev, VehicleModel& vm, const CarSpec* steerSpec, std::future<CarCopies>& copies);

// Some of the models' trim, leather and dashboards are marked as see-through in their files although their pictures are
// solid: drawn as glass they were pale grey sheets one behind the other in the wrong order, and the roof stood open.
// What its picture says is solid (at the triangles' own places on it) is drawn solid.
static void solidTrim(Model& m, const CarSpec& s) {
  for (size_t mi = 0; mi < m.materials.size(); mi++) {
    Material& q = m.materials[mi];
    if (q.alpha != Material::Alpha::Blend || q.baseColor.w < 0.95f) continue;
    bool glass = false;
    for (const auto& g : s.glass) glass = glass || size_t(g.i) == mi;
    if (glass) continue;
    const auto im = m.pixels(q.baseImage);
    if (!im || im->w < 1) { if (!q.baseTex) q.alpha = Material::Alpha::Opaque; continue; }
    size_t n = 0, solid = 0, clear = 0;
    for (const Mesh& me : m.meshes) for (const Primitive& p : me.primitives) {
      if (size_t(std::max(0, p.material)) != mi || !p.cpuVerts || !p.cpuIdx) continue;
      const auto& V = *p.cpuVerts;
      const auto& I = *p.cpuIdx;
      const size_t st = p.skinned ? 16 : 8;
      for (size_t t = 0; t + 2 < I.size(); t += 3) {
        vec2 uv(0);
        for (size_t k = 0; k < 3; k++) uv += vec2(V[size_t(I[t + k]) * st + 6], V[size_t(I[t + k]) * st + 7]) / 3.f;
        uv -= glm::floor(uv);
        const int x = std::min(im->w - 1, int(uv.x * float(im->w))), y = std::min(im->h - 1, int(uv.y * float(im->h)));
        const uint8_t a = im->rgba[(size_t(y) * size_t(im->w) + size_t(x)) * 4 + 3];
        n++; solid += a > 235; clear += a < 20;
      }
    }
    if (n && solid + clear >= n * 95 / 100 && solid >= n * 6 / 10) {
      q.alpha = clear * 200 > n ? Material::Alpha::Mask : Material::Alpha::Opaque;
      q.alphaCutoff = 0.5f;
    }
    if (std::getenv("SKI_LEGACY_CABLOG")) SL_INFO("cabin: %s material %zu '%s' see-through: %zu triangles, %zu solid, %zu clear -> %s", s.name.c_str(), mi, q.name.c_str(), n, solid, clear, q.alpha == Material::Alpha::Blend ? "blend" : "solid");
  }
}

// (cars.js dropPlates) the model's own number plates left out: the triangles whose middles (in the car's frame, fit *
// the node's transform) are in `cen` (tools/export_net.mjs plateDrop) go from each primitive's LOD 0, and its far
// LODs are simplified again from what is left (the same ratio). Needs the CPU copy (keepCpu); m is changed in place
// (a copy of the cached model: withHidden), its primitives' index buffers replaced.
size_t dropTriangles(gfx::Device& dev, Model& m, const mat4& fit, const std::vector<float>& cen) {
  if (cen.size() < 3 || std::getenv("SKI_LEGACY_KEEP_PLATES")) return 0;   // (debug: the models' own plates kept, the before shots)
  auto cell = [](const vec3& p, int dx, int dy, int dz) {
    const int64_t x = int64_t(std::floor(p.x * 500.f)) + dx, y = int64_t(std::floor(p.y * 500.f)) + dy, z = int64_t(std::floor(p.z * 500.f)) + dz;
    return (uint64_t(x & 0x1fffff) << 42) | (uint64_t(y & 0x1fffff) << 21) | uint64_t(z & 0x1fffff);
  };
  std::unordered_multimap<uint64_t, vec3> at;
  FlatMap<char> about(cen.size() * 9);   // (the cells next to one of them: nearly every triangle is told no at once)
  for (size_t i = 0; i + 2 < cen.size(); i += 3) { const vec3 p(cen[i], cen[i + 1], cen[i + 2]); at.emplace(cell(p, 0, 0, 0), p); for (int d = 0; d < 27; d++) about[cell(p, d % 3 - 1, d / 3 % 3 - 1, d / 9 - 1)] = 1; }
  auto hit = [&](const vec3& c) {
    if (!about.find(cell(c, 0, 0, 0))) return false;
    for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) for (int dz = -1; dz <= 1; dz++) {
      auto r = at.equal_range(cell(c, dx, dy, dz));
      for (auto it = r.first; it != r.second; ++it) if (glm::length(it->second - c) < 0.0006f) return true;
    }
    return false;
  };
  Pose rest;
  m.restPose(rest);
  m.finishPose(rest);
  std::vector<std::vector<std::vector<uint8_t>>> drop(m.meshes.size());
  for (size_t ni = 0; ni < m.nodes.size(); ni++) {
    const Node& nd = m.nodes[ni];
    if (nd.mesh < 0 || size_t(nd.mesh) >= m.meshes.size()) continue;
    const mat4 G = fit * rest.global[ni];
    if (std::fabs(glm::determinant(mat3(G))) < 1e-12f) continue;   // (hidden)
    Mesh& mesh = m.meshes[size_t(nd.mesh)];
    auto& dm = drop[size_t(nd.mesh)];
    dm.resize(mesh.primitives.size());
    for (size_t pi = 0; pi < mesh.primitives.size(); pi++) {
      const Primitive& p = mesh.primitives[pi];
      if (!p.cpuVerts || !p.cpuIdx) continue;
      const auto& V = *p.cpuVerts;
      const auto& I = *p.cpuIdx;
      const size_t st = p.skinned ? 16 : 8;
      dm[pi].resize(I.size() / 3, 0);
      for (size_t t = 0; t + 2 < I.size(); t += 3) {
        vec3 c(0);
        for (size_t k = 0; k < 3; k++) { const float* v = &V[size_t(I[t + k]) * st]; c += vec3(G * vec4(v[0], v[1], v[2], 1)); }
        if (hit(c / 3.f)) dm[pi][t / 3] = 1;
      }
    }
  }
  size_t n = 0;
  for (size_t mi = 0; mi < m.meshes.size(); mi++)
    for (size_t pi = 0; pi < drop[mi].size(); pi++) {
      const auto& d = drop[mi][pi];
      size_t nd = 0;
      for (uint8_t x : d) nd += x;
      if (!nd) continue;
      Primitive& p = m.meshes[mi].primitives[pi];
      if (p.skinned || p.hasColor || p.packed || p.stride != 32) continue;   // (the cars' layout only)
      const auto& V = *p.cpuVerts;
      const auto& I = *p.cpuIdx;
      std::vector<uint32_t> keep;
      keep.reserve(I.size());
      for (size_t t = 0; t + 2 < I.size(); t += 3) if (!d[t / 3]) { keep.push_back(I[t]); keep.push_back(I[t + 1]); keep.push_back(I[t + 2]); }
      std::vector<uint32_t> all = keep;
      std::vector<Primitive::Lod> lods;
      lods.push_back({0, uint32_t(keep.size())});
      const size_t nv = V.size() / 8;
      for (size_t l = 1; l < p.lods.size(); l++) {
        size_t cnt = 0;
        std::vector<uint32_t> lod(keep.size());
        if (!keep.empty()) {
          const double ratio = double(p.lods[l].count) / double(std::max<uint32_t>(1, p.lods[0].count));
          const size_t target = std::max<size_t>(36, size_t(double(keep.size() / 3) * ratio) * 3);
          cnt = meshopt_simplify(lod.data(), keep.data(), keep.size(), V.data(), nv, sizeof(float) * 8, target, 0.05f, 0, nullptr);
          if (cnt > target * 3 / 2) cnt = meshopt_simplifySloppy(lod.data(), keep.data(), keep.size(), V.data(), nv, sizeof(float) * 8, target, 1e-1f, nullptr);
          if (cnt >= lods.back().count) { lod = keep; cnt = keep.size(); }
        }
        lods.push_back({uint32_t(all.size()), uint32_t(cnt)});
        all.insert(all.end(), lod.begin(), lod.begin() + long(cnt));
      }
      if (all.empty()) all.push_back(0);   // (a primitive that was all plate: nothing drawn)
      p.ibo = dev.createIndices(all.data(), all.size());
      p.input = dev.createVertexInput(vertexLayout(p), {p.vbo}, p.ibo);
      p.lods = lods;
      p.cpuIdx = std::make_shared<std::vector<uint32_t>>(keep);
      n += nd;
    }
  return n;
}

void VehicleModels::init(gfx::Device& dev, AssetManager& assets, Transport& t, const FontSet& fonts) {
  dev_ = &dev; assets_ = &assets; t_ = &t; fonts_ = &fonts;
}

namespace {
// a car in few parts: what shares a picture is one, the plain colours are one too, each in its corners. The models come in
// as many pieces as whoever made them left (the RS6: 746, every one a draw, for each kind of car in the street)
struct FewParts {
  struct Part { Geo g; Material mat; bool plain = false; double area = 0, metal = 0, rough = 0; };
  std::vector<Part> parts;
  std::map<std::pair<int, int>, size_t> of;
  size_t was = 0, now = 0;

  // (id: the material's number; V: 8 floats a corner; G: where the piece stands)
  // (C: how open each corner stands, null: not known)
  void add(const Material& q, int id, const float* V, size_t n, const std::vector<uint32_t>& I, const mat4& G, const vec3* C = nullptr) {
    const float det = glm::determinant(mat3(G));
    if (std::fabs(det) < 1e-12f || I.empty()) return;   // (hidden)
    const mat3 N = glm::transpose(glm::inverse(mat3(G)));
    const bool plain = q.alpha == Material::Alpha::Opaque && !q.baseTex && !q.mrTex && !q.normalTex && !q.emissiveTex && !q.paint && q.emissive == vec3(0) && q.glow == 0;
    const std::pair<int, int> key = plain ? std::pair<int, int>(-1 - int(q.shading), (q.metallic > 0.5f ? 2 : 0) + (q.roughness < 0.35f ? 1 : 0)) : std::pair<int, int>(id, 0);
    auto it = of.find(key);
    if (it == of.end()) { it = of.emplace(key, parts.size()).first; parts.push_back({}); parts.back().mat = q; parts.back().plain = plain; }
    Part& P = parts[it->second];
    P.mat.doubleSided = P.mat.doubleSided || q.doubleSided;
    P.mat.ownShade = C && !plain && q.alpha == Material::Alpha::Opaque;
    const uint32_t base = uint32_t(P.g.pos.size());
    const vec3 col = plain ? vec3(q.baseColor) : vec3(1);
    for (size_t v = 0; v < n; v++, V += 8) {
      const vec3 nn = N * vec3(V[3], V[4], V[5]);
      const float l = glm::length(nn);
      P.g.pos.push_back(vec3(G * vec4(V[0], V[1], V[2], 1)));
      P.g.nor.push_back(l > 1e-12f ? nn / l : vec3(0, 1, 0));
      P.g.uv.push_back(vec2(V[6], V[7]));
      P.g.col.push_back(!C ? col : plain ? col * (0.12f + 0.88f * C[v].x) : P.mat.ownShade ? vec3(C[v].x) : vec3(1));
    }
    for (size_t t = 0; t + 2 < I.size(); t += 3) {
      const uint32_t a = base + I[t], b = base + I[t + (det < 0 ? 2 : 1)], c = base + I[t + (det < 0 ? 1 : 2)];
      const double A = 0.5 * double(glm::length(glm::cross(P.g.pos[b] - P.g.pos[a], P.g.pos[c] - P.g.pos[a])));
      P.area += A; P.metal += A * q.metallic; P.rough += A * q.roughness;
      P.g.idx.insert(P.g.idx.end(), {a, b, c});
    }
  }
  void add(const Material& q, int id, const Geo& g, const vec3& at) {
    std::vector<float> V;
    V.reserve(g.pos.size() * 8);
    for (size_t i = 0; i < g.pos.size(); i++) V.insert(V.end(), {g.pos[i].x, g.pos[i].y, g.pos[i].z, g.nor[i].x, g.nor[i].y, g.nor[i].z, g.uv[i].x, g.uv[i].y});
    add(q, id, V.data(), g.pos.size(), g.idx, glm::translate(mat4(1), at), g.col.size() == g.pos.size() ? g.col.data() : nullptr);
  }
  // nothing strays more than `err` metres from the shape
  void thin(float err) {
    was = now = 0;
    for (Part& P : parts) {
      Geo& g = P.g;
      if (g.idx.empty()) continue;
      struct Corner { float f[11]; };
      std::vector<Corner> C(g.pos.size());
      for (size_t i = 0; i < C.size(); i++) {
        const float f[11] = {g.pos[i].x, g.pos[i].y, g.pos[i].z, g.nor[i].x, g.nor[i].y, g.nor[i].z, g.uv[i].x, g.uv[i].y, g.col[i].x, g.col[i].y, g.col[i].z};
        std::copy(f, f + 11, C[i].f);
      }
      std::vector<uint32_t> remap(C.size());
      const size_t nu = meshopt_generateVertexRemap(remap.data(), g.idx.data(), g.idx.size(), C.data(), C.size(), sizeof(Corner));
      std::vector<Corner> U(nu);
      std::vector<uint32_t> I(g.idx.size()), S(g.idx.size());
      meshopt_remapVertexBuffer(U.data(), C.data(), C.size(), sizeof(Corner), remap.data());
      meshopt_remapIndexBuffer(I.data(), g.idx.data(), g.idx.size(), remap.data());
      const float tw = P.mat.baseTex ? 0.5f : 0.f, cw = P.plain ? 0.02f : P.mat.ownShade ? 0.004f : 0.f, w[8] = {0.01f, 0.01f, 0.01f, tw, tw, cw, cw, cw};
      const size_t n = meshopt_simplifyWithAttributes(S.data(), I.data(), I.size(), U[0].f, nu, sizeof(Corner), U[0].f + 3, sizeof(Corner), w, 8, nullptr, 0, err,
                                                      meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune, nullptr);
      was += I.size() / 3; now += n / 3;
      Geo r;
      if (n) {
        S.resize(n);
        meshopt_optimizeVertexCache(S.data(), S.data(), S.size(), nu);
        std::vector<uint32_t> fetch(nu);
        const size_t nv = meshopt_optimizeVertexFetchRemap(fetch.data(), S.data(), S.size(), nu);
        std::vector<Corner> K(nv);
        meshopt_remapVertexBuffer(K.data(), U.data(), nu, sizeof(Corner), fetch.data());
        meshopt_remapIndexBuffer(S.data(), S.data(), S.size(), fetch.data());
        r.idx = std::move(S);
        for (const Corner& c : K) {
          r.pos.push_back({c.f[0], c.f[1], c.f[2]}); r.nor.push_back({c.f[3], c.f[4], c.f[5]}); r.uv.push_back({c.f[6], c.f[7]}); r.col.push_back({c.f[8], c.f[9], c.f[10]});
        }
      }
      g = std::move(r);
    }
  }
  std::vector<std::pair<Geo, Material>> out() const {
    std::vector<std::pair<Geo, Material>> o;
    for (const Part& P : parts) {
      if (P.g.idx.empty()) continue;
      Material q = P.mat;
      q.vertexColor = P.plain;
      if (P.plain) {
        q.baseColor = vec4(1);
        if (P.area > 0) { q.metallic = float(P.metal / P.area); q.roughness = float(P.rough / P.area); }
      }
      o.push_back({P.g, q});
    }
    return o;
  }
};
const std::vector<float> FAR_ERRS = {0.05f, 0.12f, 0.30f}, MID_ERRS = {0.02f, 0.05f}, WHEEL_ERRS = {0.004f, 0.012f, 0.035f};
} // namespace

/// The two lighter copies of a car (made on a worker): its body from 14 m on (nothing strays more than 8 mm; the wheels go on
/// turning beside it), and all of it from 70 m, where a pixel is 5 cm and more (2 cm)
struct CarCopies { FewParts mid, far; };
struct CopyJobs { std::vector<std::pair<std::string, std::future<CarCopies>>> of; };
static std::shared_ptr<Model> buildFar(gfx::Device& dev, const FewParts& f, const std::string& name) {
  auto o = f.out();
  if (o.empty()) return nullptr;
  SL_INFO("vehicles: %s from afar: %zu parts, %zu -> %zu triangles", name.c_str(), o.size(), f.was, f.now);
  return buildModel(dev, o, name + "_far", false, FAR_ERRS);
}
static std::shared_ptr<Model> buildMid(gfx::Device& dev, const FewParts& f, const std::string& name) {
  auto o = f.out();
  if (o.empty()) return nullptr;
  SL_INFO("vehicles: %s from a few steps: %zu parts, %zu -> %zu triangles", name.c_str(), o.size(), f.was, f.now);
  return buildModel(dev, o, name + "_bodymid", true, MID_ERRS);
}
// (a car whose wheels were not found: all of it from afar, in one go)
static std::shared_ptr<Model> farCar(gfx::Device& dev, const Model& m, const mat4& fit, const std::string& name) {
  FewParts f;
  Pose rest;
  m.restPose(rest);
  m.finishPose(rest);
  for (size_t ni = 0; ni < m.nodes.size(); ni++) {
    const Node& nd = m.nodes[ni];
    if (nd.mesh < 0 || size_t(nd.mesh) >= m.meshes.size()) continue;
    for (const Primitive& p : m.meshes[size_t(nd.mesh)].primitives) {
      if (!p.cpuVerts || !p.cpuIdx || p.skinned || p.material < 0 || size_t(p.material) >= m.materials.size()) return nullptr;
      f.add(m.materials[size_t(p.material)], p.material, p.cpuVerts->data(), p.cpuVerts->size() / 8, *p.cpuIdx, fit * rest.global[ni]);
    }
  }
  f.thin(0.02f);
  return buildFar(dev, f, name);
}

// one car: its model whole, whatever the preset's triangle budget (a cabin thinned out is shards of chrome)
bool VehicleModels::loadCar(const CarSpec& s) {
  gfx::Device& dev = *dev_;
  ModelLoadOptions mc;
  mc.maxTextureSize = 1024;   // (seen from the seat; block-compressed: only two of the cars carry larger maps than 512)
  mc.shell = false;         // (what is drawn, and casts, is the body and the wheels it is split into)
  mc.keepCpu = true;        // (Phase 7: the wheels are split off, then the CPU copy is dropped)
  mc.whole = true;
  auto base = assets_->model(s.name, mc);
  if (!base) return false;
  auto m = withHidden(base, s.hide);
  nPlate_ += dropTriangles(dev, *m, s.fit, s.plateTris);
  for (const auto& g : s.glass) if (g.i >= 0 && size_t(g.i) < m->materials.size()) { Material gm = glassMat(g.red, g.clear); gm.name = m->materials[size_t(g.i)].name; m->materials[size_t(g.i)] = gm; }
  wheelMaterials(*m);
  VehicleModel vm;
  vm.model = m; vm.fit = s.fit; vm.size = s.size;
  vm.hasPlates = s.hasPlates; vm.plates = s.plates;
  vm.spec = &s;
  for (const Material& bm : base->materials) vm.matTex.push_back(bm.baseTex);
  vm.lampF = vec3(s.size.x * 0.36f, 0.68f, s.size.z * 0.5f - 0.15f);
  vm.lampR = vec3(s.size.x * 0.36f, 0.85f, -s.size.z * 0.5f + 0.1f);
  if (s.hasSteer) { vm.steerKnown = true; vm.steerC = s.steerC; vm.steerTilt = s.steerTilt; vm.steerRimR = s.steerRimR; }
  solidTrim(*m, s);
  std::future<CarCopies> copies;
  splitWheels(dev, vm, &s, copies);
  if (!copies.valid()) vm.far = farCar(dev, *m, s.fit, s.name);
  for (auto& mesh : base->meshes) for (auto& p : mesh.primitives) { p.cpuVerts.reset(); p.cpuIdx.reset(); }
  base->images.clear(); m->images.clear();
  for (auto& mesh : m->meshes) for (auto& p : mesh.primitives) { p.cpuVerts.reset(); p.cpuIdx.reset(); }
  cars_[s.name] = vm;
  if (copies.valid()) { if (!copies_) copies_ = std::make_shared<CopyJobs>(); copies_->of.push_back({s.name, std::move(copies)}); }
  return true;
}

// (their lighter copies are worked out beside the loading)
void VehicleModels::takeCopies() {
  if (!copies_) return;
  for (auto& [name, job] : copies_->of) {
    const CarCopies c = job.get();
    VehicleModel& vm = cars_[name];
    vm.bodyMid = buildMid(*dev_, c.mid, name);
    vm.far = buildFar(*dev_, c.far, name);
  }
  copies_.reset();
}

void VehicleModels::load(gfx::Device& dev, AssetManager& assets, Transport& t, Resort& resort) {
  ModelLoadOptions mo;
  mo.maxTextureSize = 512;
  mo.lodRatios = {0.12f};
  init(dev, assets, t, resort.fonts());
  for (const CarSpec& s : t.cars) loadCar(s);
  takeCopies();
  int nSplit = 0;
  for (const auto& [n, vm] : cars_) nSplit += vm.split();
  if (t.bus.ok) {
    // (Dec 29 2026) the bus without its front door, and the door by itself
    std::string name = t.bus.model;
    std::shared_ptr<Model> door;
    if (const size_t at = name.find("ski_bus_micruss"); at != std::string::npos) {
      ModelLoadOptions dm = mo;
      dm.lodRatios = {0.7f};
      std::string dn = name;
      dn.replace(at, 15, "ski_bus_door");
      if (auto d = assets.model(dn, dm)) { door = std::make_shared<Model>(*d); name.replace(at, 15, "ski_bus_body"); }
    }
    if (auto base = assets.model(name, mo)) {
      auto m = std::make_shared<Model>(*base);
      // bus.js buildMicruss: its glass dark tinted from outside, its white paint post-bus yellow (micrussPaint)
      for (int i : t.busGlass) if (i >= 0 && size_t(i) < m->materials.size()) {
        Material g = glassMat(false, false);
        g.baseColor = vec4(hexColor("#0e151b"), 0.82f); g.metallic = 0.3f;
        m->materials[size_t(i)] = g;
        busGlassMats_.push_back(i);
      }
      for (int i : t.busPaint) if (i >= 0 && size_t(i) < m->materials.size()) {
        Material& p = m->materials[size_t(i)];
        p.baseColor = vec4(hexColor("#f2c200"), 1) * vec4(1.15f, 1.15f, 1.15f, 1);
        p.metallic = std::min(p.metallic, 0.3f);
      }
      // (bus.js MIC_INNER: its cabin. Plain standard shading as the trains' cabins (no Meshy detail layer: its grain
      // and the automatic glass darkened the seats and panels to near black from the seat), and the cabin's own light
      // as the railcars' (setCabinLight: its albedo given back as a soft emission, more at night and in a tunnel), so
      // the seat view reads as the web game's, whose cabin is lit by the open sky through the light glass)
      for (size_t i = 0; i < m->materials.size(); i++) {
        Material& q = m->materials[i];
        static const char* INNER[] = {"Interior", "InteriorRacks", "InteriorWindow", "Seats", "SeatMetal", "SeatPlastic"};
        bool inner = false;
        for (const char* n : INNER) inner = inner || q.name == n;
        if (!inner || q.alpha == Material::Alpha::Blend) continue;
        q.shading = 7;
        if (q.baseTex && !q.emissiveTex) q.emissiveTex = q.baseTex;
        busCabinMats_.push_back(int(i));
      }
      SL_INFO("vehicles: bus cabin materials %zu (plain, lit)", busCabinMats_.size());
      if (door && door->materials.size() == m->materials.size()) { door->materials = m->materials; busDoor = door; }   // (the same paint, glass and light)
      bus.model = m; bus.fit = t.bus.fit; bus.size = vec3(float(t.bus.width), 3.0f, float(t.bus.len));
      loadBusInside();
    }
  }
  if (t.rail.ok) {
    // (the railcar's body as train.js draws it: the whole mesh with its 2048 px paint out to where the far version takes
    // over (railway.js 220 m, express.js NEAR 420 m). No simplified copy: the Meshy atlas is thousands of UV islands,
    // an edge-collapsed shell smears the red / white livery across them and dents the body)
    ModelLoadOptions mr;
    mr.maxTextureSize = 2048; mr.colorTextureSize = 2048;
    if (t.rail.hasBody) if (auto b = assets.model("rail_car2", mr)) {
      rail.body.model = b; rail.body.fit = t.rail.bodyFit;
      // (Phase 7) the Legacy Express's blue livery: the same body, its red repainted per instance (livery mode)
      auto e = std::make_shared<Model>(*b);
      e->sameShape();
      for (auto& mt : e->materials) mt.paint = 2;
      rail.express.model = e; rail.express.fit = t.rail.bodyFit;
    }
    if (t.railModels) {
      auto& rm = *t.railModels;
      if (rm.contains("cabin")) rail.cabin = resort.transportModel(rm["cabin"]);
      if (rm.contains("cabinExpress")) rail.cabinExpress = resort.transportModel(rm["cabinExpress"]);
      // (train.js materials(): the cabin is plain MeshStandardMaterial, its surfaces' texture its own (the baked
      // cabinPatch maps), no Meshy detail layer: that layer's triplanar grain bumped the walls like plaster and crinkled
      // the grab rails. The panes seen from inside, glassIn, are a standard lit surface too: 13 % of a pale blue with
      // the sun's glint and the sky's reflection at that 13 %, not the renderer's glass (whose Fresnel turns the pane
      // opaque at a glance). Two of them between you and the line ahead, the cab partition and the windscreen)
      for (Model* cm : {rail.cabin.get(), rail.cabinExpress.get()})
        if (cm) for (Material& q : cm->materials) if (q.shading == 0 && q.name.empty()) q.shading = 7;
      // (the cabins' light strips: their own emission, brighter at night and in a tunnel; setCabinLight)
      for (Model* cm : {rail.cabin.get(), rail.cabinExpress.get()})
        if (cm) for (size_t i = 0; i < cm->materials.size(); i++) {
          const Material& q = cm->materials[i];
          if (q.alpha != Material::Alpha::Blend && !q.emissiveTex && q.emissive.x + q.emissive.y + q.emissive.z > 0.01f) cabinMats_.push_back({cm, i, q.emissive});
        }
      loadCoach();
      setCabinLight(0.3f);
      if (rm.contains("frame")) rail.frame = resort.transportModel(rm["frame"]);
      if (rm.contains("bogie")) rail.bogie = resort.transportModel(rm["bogie"]);
      if (rm.contains("lo")) rail.lo = resort.transportModel(rm["lo"]);
      if (rail.lo) {   // (express.js: the far version in the Express's livery too, paintMat)
        rail.loExpress = std::make_shared<Model>(*rail.lo);
        rail.loExpress->sameShape();
        for (auto& mt : rail.loExpress->materials) mt.paint = 2;
      }
    }
  }
  (void)dev;
  SL_INFO("vehicles: %d of %zu car models with their wheels split off (rolling / steering)", nSplit, cars_.size());
  SL_INFO("vehicles: %zu triangles of the models' own number plates left out (cars.js dropPlates)", nPlate_);
  SL_INFO("vehicles: %zu car models, bus %s, railcar body %s / cabin %s / frame %s / bogie %s", cars_.size(), bus.ok() ? "ok" : "missing",
          rail.body.ok() ? "ok" : "-", rail.cabin ? "ok" : "-", rail.frame ? "ok" : "-", rail.bogie ? "ok" : "-");
}

VehicleModel VehicleModels::loadFull(gfx::Device& dev, AssetManager& assets, const std::string& baseName) const {
  VehicleModel vm;
  if (t_)
    for (const CarSpec& s : t_->carsFull) {
      if (s.kind != baseName) continue;
      ModelLoadOptions mc;
      mc.maxTextureSize = 1024;   // (seen from the driver's seat)
      mc.keepCpu = true;
      mc.whole = true;
      mc.shell = false;
      auto base = assets.model(s.name, mc);
      if (!base) break;
      auto m = withHidden(base, s.hide);
      const size_t nPlate = dropTriangles(dev, *m, s.fit, s.plateTris);
      SL_INFO("vehicles: %s: %zu triangles of its own number plates left out", s.name.c_str(), nPlate);
      for (const auto& g : s.glass) if (g.i >= 0 && size_t(g.i) < m->materials.size()) { Material gm = glassMat(g.red, g.clear); gm.name = m->materials[size_t(g.i)].name; m->materials[size_t(g.i)] = gm; }
      wheelMaterials(*m);
      vm.model = m; vm.fit = s.fit; vm.size = s.size;
      if (const VehicleModel* b = car(baseName)) { vm.hasPlates = b->hasPlates; vm.plates = b->plates; vm.lampF = b->lampF; vm.lampR = b->lampR; vm.far = b->far; vm.lampsFrom = b; }
      if (s.hasSteer) { vm.steerKnown = true; vm.steerC = s.steerC; vm.steerTilt = s.steerTilt; vm.steerRimR = s.steerRimR; }
      vm.spec = &s;
      solidTrim(*m, s);
      std::future<CarCopies> copies;
      splitWheels(dev, vm, &s, copies);
      if (copies.valid()) vm.bodyMid = buildMid(dev, copies.get().mid, s.name);
      for (auto& mesh : base->meshes) for (auto& p : mesh.primitives) { p.cpuVerts.reset(); p.cpuIdx.reset(); }
      base->images.clear(); m->images.clear();
      for (auto& mesh : m->meshes) for (auto& p : mesh.primitives) { p.cpuVerts.reset(); p.cpuIdx.reset(); }
      break;
    }
  return vm;
}

void VehicleModels::fetchFull(const std::string& baseName, std::function<void(gfx::Device&, const VehicleModel*, AssetManager&)> also) {
  if (!dev_ || !assets_ || !beside || full_.count(baseName)) return;
  auto vm = std::make_shared<VehicleModel>();
  beside->add("car " + baseName, [this, vm, baseName, also = std::move(also)](gfx::DeferDevice& d) {
    const std::unique_ptr<AssetManager> assets = assetsBeside(*assets_, d);
    *vm = loadFull(d, *assets, baseName);
    if (also) also(d, vm->ok() ? vm.get() : nullptr, *assets);
  }, [this, vm, baseName] { full_[baseName] = std::move(*vm); });
}

const VehicleModel* VehicleModels::full(const std::string& baseName) {
  if (!full_.count(baseName) && beside) beside->finish("car " + baseName);
  if (!full_.count(baseName) && dev_ && assets_) full_[baseName] = loadFull(*dev_, *assets_, baseName);
  auto it = full_.find(baseName);
  return it != full_.end() && it->second.ok() ? &it->second : nullptr;
}

// (game/cabin) the car you sit in, as it looks from its seats: its own body and wheel, dressed as a cabin. The copy shares
// the buffers; kept for the last few cars (a dent in the body makes a new one)
const VehicleModel* VehicleModels::cabinView(const VehicleModel* vm, const std::string& car) const {
  if (!vm || !vm->split() || !dev_) return vm;
  for (CabinCopy& c : cabins_) if (c.body == vm->body && c.steer == vm->steer) { c.used = frameNo_; return c.vm.get(); }
  const std::string nm = vm->spec ? vm->spec->name : car;
  auto body = cabinModel(*dev_, *vm->body, nm, false, vm->steerC);
  if (!body) return vm;
  CabinCopy c;
  c.body = vm->body; c.steer = vm->steer; c.used = frameNo_;
  c.vm = std::make_unique<VehicleModel>(*vm);
  c.vm->body = body;
  c.vm->bodyMid.reset();
  if (const CabinSpec* sp = cabinOf(nm); sp && sp->inside) c.vm->steer = nullptr;   // (its own is drawn with the rest of its inside: game/cockpit)
  else if (vm->steer) c.vm->steer = cabinModel(*dev_, *vm->steer, nm, true, vm->steerC);
  cabins_.push_back(std::move(c));
  return cabins_.back().vm.get();
}

void VehicleModels::setBusGlassInside(bool in) {
  if (!bus.model || int(in) == busGlassIn_) return;
  busGlassIn_ = int(in);
  for (Model* q : {bus.model.get(), busDoor.get()}) if (q)
    for (int i : busGlassMats_) q->materials[size_t(i)].baseColor = in ? vec4(hexColor("#1c262c"), 0.16f) : vec4(hexColor("#0e151b"), 0.82f);
}

void VehicleModels::setCabinLight(float k) {
  if (std::fabs(k - cabinK_) < 0.004f) return;
  cabinK_ = k;
  for (const CabinMat& c : cabinMats_) c.model->materials[c.i].emissive = c.lamp * (0.8f + 3.2f * k);
  const float dark = clamp((k - 0.3f) / 0.9f, 0.f, 1.f);
  for (const CoachLamp& c : coachLamps_) c.model->materials[c.i].emissive = c.lamp * (c.day + c.dark * dark);
  for (const CabinMat& c : busInMats_) c.model->materials[c.i].emissive = vec3(0.05f + 0.20f * k);
  for (Model* bm : {bus.model.get(), busDoor.get()}) if (bm) for (int i : busCabinMats_) {
    Material& q = bm->materials[size_t(i)];
    const vec3 alb = q.emissiveTex ? vec3(1) : vec3(q.baseColor);
    q.emissive = alb * vec3(q.baseColor) * (0.06f + 0.22f * k);
  }
}

const VehicleModel* VehicleModels::dressed(const VehicleModel* vm, int finish, const std::string& rims) const {
  if (!vm) return nullptr;
  if (auto b = rimBase_.find(vm); b != rimBase_.end()) vm = b->second;   // (a dressed one: from its factory model again)
  const CarRim& rim = carRimOf(rims);
  const bool ownRims = std::string(rim.id) == "orig" || !vm->split();
  if (finish < 0 && ownRims) return vm;
  finish = std::min(finish, 3);
  const std::string key = std::to_string(reinterpret_cast<uintptr_t>(vm)) + ":" + std::to_string(finish) + ":" + (ownRims ? "orig" : rim.id);
  auto it = rimmed_.find(key);
  if (it != rimmed_.end()) return it->second.get();
  auto out = std::make_unique<VehicleModel>(*vm);
  if (finish >= 0) {
    // carconfig.js FINISH: solid, metallic, pearl, matte: roughness, metalness, clear coat
    static const float FIN[4][3] = {{0.3f, 0.25f, 1}, {0.24f, 0.72f, 1}, {0.18f, 0.5f, 1}, {0.66f, 0.12f, 0}};
    auto paint = [&](const std::shared_ptr<Model>& src) -> std::shared_ptr<Model> {
      if (!src) return src;
      auto m = std::make_shared<Model>(*src);
      m->sameShape();
      for (auto* list : {&m->materials, &m->lodMaterials})
        for (Material& q : *list) if (q.paint == 1) { q.roughness = FIN[finish][0]; q.metallic = FIN[finish][1]; q.clearcoat = FIN[finish][2] > 0 ? FIN[finish][2] : -1.f; }
      return m;
    };
    out->model = paint(vm->model);
    out->far = paint(vm->far);
    out->body = paint(vm->body);
    out->bodyMid = paint(vm->bodyMid);
  }
  if (!ownRims) {
    const vec3 tint((rim.hex >> 16 & 255) / 255.f, (rim.hex >> 8 & 255) / 255.f, (rim.hex & 255) / 255.f);
    const vec3 lin(std::pow(tint.x, 2.2f), std::pow(tint.y, 2.2f), std::pow(tint.z, 2.2f));
    const bool black = std::string(rim.id) == "black";
    auto tyre = [](std::string n) {   // (dressCar: /tire|tyre|rubber|disk|disc|rotor|brake|break|calip|callip/i)
      std::transform(n.begin(), n.end(), n.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
      if (n == "tire_rims") return false;   // (the Tesla's wheels themselves)
      for (const char* k : {"tire", "tyre", "rubber", "disk", "disc", "rotor", "brake", "break", "calip", "callip"}) if (n.find(k) != std::string::npos) return true;
      return false;
    };
    for (auto& w : out->wheels) {
      if (!w.model) continue;
      auto m = std::make_shared<Model>(*w.model);
      m->sameShape();
      for (Material& q : m->materials) {
        if (tyre(q.name)) continue;
        // (the spokes of these are black in their own pictures, and a colour on black stays black: in silver for a colour of
        // your own; tyre, disc and badge are in the same pictures and stay as they were)
        if (q.baseTex && !black && dev_ && assets_) {
          static const std::pair<const char*, const char*> DARK[] = {{"taycan_turbo_s_wheel", "textures/rims/porsche_taycan.webp"}, {"TNR_Rim127A", "textures/rims/lamborghini_huracan.webp"}, {"GRYarisRewardRecycled_2021_Wheel", "textures/rims/toyota_gr_yaris.webp"}};
          static std::map<const char*, gfx::Texture> silver;
          for (const auto& [part, file] : DARK) {
            if (q.name.find(part) == std::string::npos) continue;
            auto [at, first] = silver.try_emplace(file);
            if (first) at->second = pictureFile(*dev_, *assets_, file);
            if (at->second) q.baseTex = at->second;
          }
        }
        // (a plain rim: the colour picked, not that colour on its own silver)
        q.baseColor = vec4(!q.baseTex && q.metallic > 0.5f ? lin : vec3(q.baseColor) * lin, q.baseColor.w);
        if (black) q.roughness = std::min(q.roughness, 0.3f);
      }
      w.model = m;
    }
  }
  const VehicleModel* r = out.get();
  rimBase_[r] = vm;
  rimmed_[key] = std::move(out);
  return r;
}

// cardamage.js dentInstance: the body's vertices (car frame: the split-off body is built in the fitted space) moved
// in round each dent in turn, their normals tipped with the panel; a copy of the body per car (the parts are shared
// by every car of the model), its index buffer shared
const VehicleModel* VehicleModels::dented(const VehicleModel* vm, uint64_t owner, const std::vector<Dent>& dents) const {
  if (!vm || dents.empty() || !vm->split() || !dev_) return vm;
  const uint64_t sig = dentSig(dents);
  DentEntry& E = dented_[{owner, vm}];
  E.used = frameNo_;
  // (what is shown until the newest dent is in: the car as it was with the ones before it; not after a repair)
  const auto before = [&](size_t n, uint64_t was) { return was == sig || (n < dents.size() && dentSig(std::vector<Dent>(dents.begin(), dents.begin() + long(n))) == was); };
  const auto shown = [&] { return E.c.vm && before(E.n, E.sig) ? E.c.vm.get() : vm; };
  if (E.c.vm && E.sig == sig && !E.job) return shown();
  if (E.job) {
    if (E.job->work.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return shown();   // (as it was, until it is done: a few hundredths of a second)
    auto got = E.job->work.get();
    const uint64_t did = E.job->sig;
    const size_t count = E.job->n;
    E.job.reset();
    if (E.c.vm) { E.c.at = frameNo_; dentGrave_.push_back(std::move(E.c)); E.c = DentCopy{}; }
    E.sig = did; E.n = count;
    auto out = std::make_unique<VehicleModel>(*vm);
    auto body = std::make_shared<Model>(*vm->body);
    body->sameShape();   // (a dent is not seen in the shadow)
    size_t n = 0, at = 0;
    for (Mesh& mesh : body->meshes)
      for (Primitive& p : mesh.primitives) {
        const size_t me = n++;
        p.cpuVerts.reset(); p.cpuIdx.reset();
        if (at >= got.size() || got[at].first != me) continue;   // (untouched: drawn from the shared one)
        const std::vector<uint8_t>& vb = got[at++].second;
        p.vbo = dev_->createBuffer(gfx::BufferUsage::Vertex, vb.data(), vb.size());
        p.input = dev_->createVertexInput(vertexLayout(p), {p.vbo}, p.ibo);
        E.c.bufs.push_back(p.vbo); E.c.ins.push_back(p.input);   // (this copy's own: freeDented)
      }
    body->name = vm->body->name + "_dented";
    out->body = body;
    out->bodyMid.reset();   // (the dents are in the whole body only)
    E.c.vm = std::move(out);
    if (E.sig == sig) return shown();
  }
  // the pieces a dent reaches, worked out beside the game
  auto job = std::make_unique<DentJob>();
  job->sig = sig; job->n = dents.size();
  std::vector<std::pair<size_t, Corners>> in;
  size_t n = 0;
  for (const Mesh& mesh : vm->body->meshes)
    for (const Primitive& p : mesh.primitives) {
      const size_t me = n++;
      if (!p.packed || p.stride != 28) continue;
      bool near = false;
      for (const Dent& D : dents) { const vec3 c(D.x, D.y, D.z), q = glm::clamp(c, p.bmin, p.bmax) - c; near = near || glm::dot(q, q) < D.r * D.r * 1.7f; }
      if (!near) continue;
      if (Corners c = cornersOf(vm->body.get(), me, p)) in.push_back({me, c});
    }
  job->work = std::async(std::launch::async, [in = std::move(in), dents] {
    std::vector<std::pair<size_t, std::vector<uint8_t>>> out;
    for (const auto& piece : in) {
      std::vector<uint8_t> vb;
      const std::vector<uint8_t>& from = *piece.second;
      for (size_t i = 0; i + 28 <= from.size(); i += 28) {
        vec3 pos;
        std::memcpy(&pos, &from[i], 12);
        bool near = false;
        for (const Dent& D : dents) { const vec3 d = pos - vec3(D.x, D.y, D.z); near = near || glm::dot(d, d) < D.r * D.r * 1.7f; }   // (one dent moves a corner on into the next)
        if (!near) continue;
        uint32_t nn;
        std::memcpy(&nn, &from[i + 12], 4);
        vec3 nor = unpackNormal(nn);
        const vec3 p0 = pos;
        for (const Dent& D : dents) dentVertex(D, pos, nor);
        if (pos == p0) continue;
        if (vb.empty()) vb = from;
        std::memcpy(&vb[i], &pos, 12);
        nn = packNormal(nor);
        std::memcpy(&vb[i + 12], &nn, 4);
      }
      if (!vb.empty()) out.push_back({piece.first, std::move(vb)});
    }
    return out;
  });
  E.job = std::move(job);
  return shown();
}
VehicleModels::Corners VehicleModels::cornersOf(const Model* body, size_t n, const Primitive& p) const {
  Corners& c = corners_[{body, n}];
  if (c) return c;
  std::vector<uint8_t> vb;
  if (!dev_->readBuffer(p.vbo, vb) || vb.size() < 28) return nullptr;
  return c = std::make_shared<const std::vector<uint8_t>>(std::move(vb));
}
void VehicleModels::readyToDent(const VehicleModel* vm) const {
  if (!vm || !vm->split() || !dev_) return;
  const Model* body = vm->body.get();
  // (one car's at a time: up to 14 MB)
  if (!corners_.empty() && corners_.begin()->first.first != body)
    for (auto it = corners_.begin(); it != corners_.end();) it = it->first.first != body ? corners_.erase(it) : std::next(it);
  size_t n = 0;
  for (const Mesh& mesh : body->meshes)
    for (const Primitive& p : mesh.primitives) {
      const size_t me = n++;
      if (!p.packed || p.stride != 28 || corners_.count({body, me})) continue;
      cornersOf(body, me, p);
      return;
    }
}
void VehicleModels::freeDented(DentCopy& c) {
  if (!dev_) return;
  for (gfx::VertexInput v : c.ins) if (v) dev_->destroy(v);
  for (gfx::Buffer b : c.bufs) if (b) dev_->destroy(b);
  c.ins.clear(); c.bufs.clear(); c.vm.reset();
}
void VehicleModels::endFrame() {
  frameNo_++;
  for (size_t i = 0; i < cabins_.size();) { if (frameNo_ - cabins_[i].used > 240) cabins_.erase(cabins_.begin() + long(i)); else i++; }
  for (auto it = dented_.begin(); it != dented_.end();) {
    if (frameNo_ - it->second.used > 600 && !(it->second.job && it->second.job->work.wait_for(std::chrono::seconds(0)) != std::future_status::ready)) {
      if (it->second.c.vm) { it->second.c.at = frameNo_; dentGrave_.push_back(std::move(it->second.c)); }
      it = dented_.erase(it);
    } else ++it;
  }
  for (size_t i = 0; i < dentGrave_.size();) {
    if (frameNo_ - dentGrave_[i].at > 8) { freeDented(dentGrave_[i]); dentGrave_.erase(dentGrave_.begin() + long(i)); }
    else i++;
  }
}

const VehicleModel* VehicleModels::car(const std::string& name) const {
  auto it = cars_.find(name);
  return it == cars_.end() ? nullptr : &it->second;
}

void VehicleDraw::add(const Model* m, const glm::dmat4& M, int lod, const vec4& tint) {
  if (!m) return;
  batches_[m].inst[std::clamp(lod, 0, 2)].push_back({M, tint});
}

// carconfig.js RIMS: the tint multiplied over the wheels' metal (linear; a = 0: the factory alloys, 0.5: gloss black,
// its roughness capped at 0.3, 1: the others)
vec4 rimColor(const std::string& id) {
  static const std::pair<const char*, const char*> R[] = {{"black", "#1b1c1e"}, {"gunmetal", "#5a5e64"}, {"bronze", "#9a6a36"}, {"gold", "#d0a650"}, {"red", "#a01a1e"}};
  for (auto& [k, hex] : R) if (id == k) return vec4(hexColor(hex), id == "black" ? 0.5f : 1.f);
  return vec4(1, 1, 1, 0);
}

void VehicleDraw::addCar(const VehicleModel& vm, const glm::dmat4& M, int lod, const vec4& tint, double spin, double steer, double wheelTurn, const vec4& rim, const double* up) {
  if (!vm.ok()) return;
  if (vm.wipers && lod == 0 && !ownWipers) {
    const dvec3 d = dvec3(M[3]) - falling.eye;
    if (glm::dot(d, d) < 30 * 30) {
      // (the wipers of the cars round you, each in its own time: those that are driven, while it snows)
      double k = 0;
      if (falling.snow > 0.02 && driven) {
        const double turn = 1.15, rest = 4.0 * (1 - smoothstep(0.04, 0.6, falling.snow)), q = std::fmod(falling.t + double(tint.x * 31 + tint.y * 17 + tint.z * 7), turn + rest);
        if (q < turn) k = 0.5 - 0.5 * std::cos(2 * PI * q / turn);
      }
      const int i = int(std::lround(k * (WiperSet::POSES - 1)));
      for (const auto& p : vm.wipers->pose) add(p[size_t(i)].get(), M);
    }
  }
  if (lod > 0 && vm.far) { add(vm.far.get(), M, 1, tint); return; }
  if (lod > 0 || !vm.split()) { add(vm.model.get(), M * glm::dmat4(vm.fit), lod, tint); return; }
  add(vm.body.get(), M, 0, tint);
  if (vm.bodyMid) mid_[vm.body.get()] = vm.bodyMid.get();
  if (vm.steer) {
    glm::dmat4 S = M * glm::translate(glm::dmat4(1), dvec3(vm.steerC));
    if (wheelTurn != 0) S = S * glm::rotate(glm::dmat4(1), wheelTurn, glm::normalize(dvec3(vm.steerAxis)));
    // (seen from its seat, the wheel's material needs the car's forward axis: it turns itself; game/cabin)
    const bool inside = !vm.steer->materials.empty() && vm.steer->materials[0].shading == 14;
    add(vm.steer.get(), S, 0, inside ? vec4(glm::normalize(vec3(M[2])), 0) : tint);
  }
  for (const auto& w : vm.wheels) {
    glm::dmat4 W = M * glm::translate(glm::dmat4(1), dvec3(w.c) + dvec3(0, up ? up[w.at()] : 0.0, 0));
    if (w.front && steer != 0) W = W * glm::rotate(glm::dmat4(1), steer, dvec3(0, 1, 0));
    if (w.hub) add(w.hub.get(), W, 0, vec4(1, 1, 1, 0));
    if (spin != 0) W = W * glm::rotate(glm::dmat4(1), spin * (0.34 / std::max(0.2f, w.r)), dvec3(1, 0, 0));
    add(w.model.get(), W, 0, rim);   // (the rims' own tint: the wheels carry no body paint, splitWheels keeps that on the body)
  }
}

vec4 paintColor(const std::string& id) {
  static const std::pair<const char*, const char*> P[] = {
    {"white", "#f2f2f0"}, {"black", "#15171a"}, {"red", "#a8161c"}, {"yellow", "#e2b81c"}, {"orange", "#d0611c"}, {"kingfisher", "#1f68ad"},
    {"lime", "#78ad2a"}, {"silver", "#b2b7bd"}, {"graphite", "#464a50"}, {"blue", "#1d2b50"}, {"green", "#2a4636"}, {"burgundy", "#5e1622"},
    {"bronze", "#8a5a2e"}, {"ice", "#8fb1c8"}, {"pearlwhite", "#efebe2"}, {"violet", "#4a2a5e"}, {"mblack", "#1c1d1f"}, {"mgrey", "#6a6d70"},
    {"army", "#4a5238"}, {"sand", "#b49a72"}};
  for (auto& [k, hex] : P) if (id == k) return vec4(hexColor(hex), 1);
  return vec4(1, 1, 1, 0);
}
vec4 paintForIndex(uint32_t k) {
  // the colours real cars come in (whites, blacks and greys most), a few bright ones
  static const char* T[] = {"white", "black", "silver", "graphite", "white", "blue", "black", "red", "silver", "kingfisher", "graphite", "white",
                            "green", "ice", "burgundy", "mgrey", "yellow", "pearlwhite", "orange", "bronze"};
  uint32_t h = k * 2654435761u;
  return paintColor(T[(h >> 16) % (sizeof T / sizeof *T)]);
}

// (Phase 7) cars.js splitWheels, condensed: the wheels' centres from the meshes / materials named like wheels (per
// quadrant of the fitted car), else from where the body touches the ground; every triangle inside a wheel's cylinder
// (round its axle, x) goes to that wheel, the rest (and the paint: the arches) stays the body.
/// The cabin's round parts made really round: where the normals of an edge's two ends say it is curved, the edge is
/// split and its middle put on the curve (PN edges), so a rim, a headrest or a visor has no corners in its outline. The
/// decision hangs on the edge alone (its ends' places and the normals there), so two triangles always agree: no cracks.
/// Edges at hard corners, and those shared with what is not refined, stay where they are.
static void roundOff(std::vector<Geo>& gs, const std::vector<char>& on, const std::function<bool(const vec3&)>& in) {
  struct At { vec3 n{0}; bool fixed = false; };
  auto key = [](const vec3& p) {
    const int64_t x = int64_t(std::lround(p.x * 20000.f)), y = int64_t(std::lround(p.y * 20000.f)), z = int64_t(std::lround(p.z * 20000.f));
    return (uint64_t(x & 0x1fffff) << 42) | (uint64_t(y & 0x1fffff) << 21) | uint64_t(z & 0x1fffff);
  };
  size_t corners = 0;
  for (const Geo& g : gs) corners += g.pos.size();
  // (every corner's place as a number: the table is asked once a corner, not for every edge of every triangle)
  FlatMap<uint32_t> no(corners);
  std::vector<At> at;
  at.reserve(corners);
  auto place = [&](uint64_t k) { bool fresh; uint32_t& v = no.at(k, fresh); if (fresh) { v = uint32_t(at.size()); at.push_back(At{}); } return v; };
  struct Keys { std::vector<uint64_t> key; std::vector<uint32_t> at; };
  std::vector<Keys> of(gs.size());
  for (size_t gi = 0; gi < gs.size(); gi++) {
    const Geo& g = gs[gi];
    Keys& K = of[gi];
    K.key.resize(g.pos.size()); K.at.assign(g.pos.size(), ~0u);
    for (size_t t = 0; t + 2 < g.idx.size(); t += 3) {
      const bool ok = on[gi] && in((g.pos[g.idx[t]] + g.pos[g.idx[t + 1]] + g.pos[g.idx[t + 2]]) / 3.f);
      for (int k = 0; k < 3; k++) {
        const uint32_t i = g.idx[t + size_t(k)];
        if (K.at[i] == ~0u) { K.key[i] = key(g.pos[i]); K.at[i] = place(K.key[i]); }
        At& a = at[K.at[i]];
        if (!ok) a.fixed = true;
        else if (glm::dot(a.n, a.n) < 0.5f) a.n = g.nor[i];
        else if (glm::dot(a.n, g.nor[i]) < 0.965f) a.fixed = true;
      }
    }
  }
  for (int round = 0; round < 2; round++) {
    struct Fresh { uint32_t gi, i; vec3 n; };
    std::vector<Fresh> fresh;
    for (size_t gi = 0; gi < gs.size(); gi++) {
      if (!on[gi]) continue;
      Geo& g = gs[gi];
      Keys& K = of[gi];
      std::vector<uint32_t> out;
      out.reserve(g.idx.size() + g.idx.size() / 4);
      FlatMap<int64_t> midOf(g.idx.size() / 2 + 8);
      auto mid = [&](uint32_t i, uint32_t j) -> int64_t {
        const uint64_t ek = (uint64_t(std::min(i, j)) << 32) | std::max(i, j);
        bool first;
        int64_t& known = midOf.at(ek, first);
        if (!first) return known;
        int64_t r = -1;
        uint32_t a = i, b = j;
        if (K.key[a] > K.key[b]) std::swap(a, b);
        const At &A = at[K.at[a]], &B = at[K.at[b]];
        const vec3 e = g.pos[b] - g.pos[a];
        if (K.key[a] != K.key[b] && !A.fixed && !B.fixed && glm::dot(e, e) > 0.005f * 0.005f) {
          const float bow = (glm::dot(e, B.n) - glm::dot(e, A.n)) * 0.125f;   // (the middle's height over the chord, along the mean normal)
          const vec3 off = (glm::dot(e, B.n) * B.n - glm::dot(e, A.n) * A.n) * 0.125f;
          const float l = glm::length(off);
          if (l > 0.0005f && std::fabs(bow) > 0.0003f && l < 0.22f * glm::length(e) && glm::dot(A.n, B.n) > -0.2f) {
            const vec3 p = (g.pos[a] + g.pos[b]) * 0.5f + off, n = glm::normalize(A.n + B.n);
            r = int64_t(g.pos.size());
            g.pos.push_back(p); g.nor.push_back(n); g.uv.push_back((g.uv[a] + g.uv[b]) * 0.5f); g.col.push_back((g.col[a] + g.col[b]) * 0.5f);
            K.key.push_back(key(p)); K.at.push_back(~0u);
            fresh.push_back({uint32_t(gi), uint32_t(r), n});
          }
        }
        return known = r;
      };
      auto tri = [&](uint32_t a, uint32_t b, uint32_t c) { out.push_back(a); out.push_back(b); out.push_back(c); };
      for (size_t t = 0; t + 2 < g.idx.size(); t += 3) {
        uint32_t v[3] = {g.idx[t], g.idx[t + 1], g.idx[t + 2]};
        int64_t m[3] = {mid(v[0], v[1]), mid(v[1], v[2]), mid(v[2], v[0])};
        const int n = (m[0] >= 0) + (m[1] >= 0) + (m[2] >= 0);
        if (n == 0) { tri(v[0], v[1], v[2]); continue; }
        if (n == 3) { tri(v[0], uint32_t(m[0]), uint32_t(m[2])); tri(v[1], uint32_t(m[1]), uint32_t(m[0])); tri(v[2], uint32_t(m[2]), uint32_t(m[1])); tri(uint32_t(m[0]), uint32_t(m[1]), uint32_t(m[2])); continue; }
        auto turn = [&]() { const uint32_t v0 = v[0]; v[0] = v[1]; v[1] = v[2]; v[2] = v0; const int64_t m0 = m[0]; m[0] = m[1]; m[1] = m[2]; m[2] = m0; };
        if (n == 1) { while (m[0] < 0) turn(); tri(v[0], uint32_t(m[0]), v[2]); tri(uint32_t(m[0]), v[1], v[2]); continue; }
        while (m[2] >= 0) turn();   // (now edges 0-1 and 1-2 are split)
        const uint32_t a = uint32_t(m[0]), b = uint32_t(m[1]);
        tri(a, v[1], b);
        if (glm::length(g.pos[a] - g.pos[v[2]]) < glm::length(g.pos[v[0]] - g.pos[b])) { tri(v[0], a, v[2]); tri(a, b, v[2]); }
        else { tri(v[0], a, b); tri(v[0], b, v[2]); }
      }
      g.idx.swap(out);
    }
    for (const Fresh& f : fresh) { Keys& K = of[f.gi]; At& a = at[K.at[f.i] = place(K.key[f.i])]; if (glm::dot(a.n, a.n) < 0.5f) a.n = f.n; }
  }
}

namespace {
struct Tri { vec3 p[3], n[3]; vec2 uv[3]; float open[3]; uint64_t key[3]; int mat; bool named; };   // key: the source vertex (shared ones stay shared); open: 1 .. 0 deep in a gap (the length of the file's normals: tools/cars/shade_normals.mjs)
struct Wh { vec3 mn{1e30f}, mx{-1e30f}; int n = 0; vec3 c{0}; float r = 0, hw = 0; bool ok = false; };   // (quadrants: bit 0 x > 0, bit 1 z > 0, the front)
}
// Which triangles are a wheel, by how the model hangs together: the tyre is the round piece that stands on the ground in
// its corner, and whatever lies wholly inside its cylinder is the wheel's. Everything else (the arch, its liner, the
// chassis) stays on the body in one piece: cutting it along the cylinder tore teeth out of the arches and the rims.
// of: per triangle -1 the body, 0..3 the wheel in that quadrant, 4..7 its brake caliper. False: no clear tyres.
static bool wheelPieces(const std::vector<Tri>& tris, float W, float L, Wh (&q)[4], std::vector<int8_t>& of) {
  auto corner = [&](const vec3& p) { return std::fabs(p.x) > W * 0.2f && std::fabs(p.z) > L * 0.13f && p.y < 1.2f; };
  auto quad = [](const vec3& p) { return (p.x > 0 ? 1 : 0) | (p.z > 0 ? 2 : 0); };
  auto key = [](const vec3& p) {
    const int64_t x = int64_t(std::lround(p.x * 5000.f)), y = int64_t(std::lround(p.y * 5000.f)), z = int64_t(std::lround(p.z * 5000.f));
    return (uint64_t(x & 0x1fffff) << 42) | (uint64_t(y & 0x1fffff) << 21) | uint64_t(z & 0x1fffff);
  };
  std::vector<uint32_t> in, half;
  for (size_t i = 0; i < tris.size(); i++) { const int n = corner(tris[i].p[0]) + corner(tris[i].p[1]) + corner(tris[i].p[2]); if (n == 3) in.push_back(uint32_t(i)); else if (n) half.push_back(uint32_t(i)); }
  if (in.size() < 200) return false;
  // joined corners: one piece
  FlatMap<uint32_t> no(in.size());
  std::vector<uint32_t> up;
  auto root = [&](uint32_t a) { return pieceRoot(up, a); };
  std::vector<uint32_t> first(in.size());
  for (size_t i = 0; i < in.size(); i++) {
    uint32_t v[3];
    for (int k = 0; k < 3; k++) { bool fresh; uint32_t& id = no.at(key(tris[in[i]].p[k]), fresh); if (fresh) { id = uint32_t(up.size()); up.push_back(id); } v[k] = root(id); }
    const uint32_t a = std::min({v[0], v[1], v[2]});
    for (uint32_t b : v) up[root(b)] = root(a);
    first[i] = a;
  }
  struct Piece { vec3 lo{1e30f}, hi{-1e30f}; uint32_t n = 0, arc = 0; bool cut = false; int wheel = -1; float r0 = 1e9f, r1 = 0, side = 0; };
  std::vector<int32_t> at(up.size(), -1);
  std::vector<Piece> ps;
  std::vector<uint32_t> of1(in.size());
  for (size_t i = 0; i < in.size(); i++) {
    int32_t& p = at[root(first[i])];
    if (p < 0) { p = int32_t(ps.size()); ps.emplace_back(); }
    of1[i] = uint32_t(p);
    Piece& P = ps[size_t(p)];
    P.n++;
    for (const vec3& v : tris[in[i]].p) { P.lo = glm::min(P.lo, v); P.hi = glm::max(P.hi, v); }
  }
  for (uint32_t i : half) for (const vec3& v : tris[i].p) if (corner(v)) if (const uint32_t* id = no.find(key(v))) if (const int32_t p = at[root(*id)]; p >= 0) ps[size_t(p)].cut = true;
  int tyre[4] = {-1, -1, -1, -1};
  for (size_t i = 0; i < ps.size(); i++) {
    const Piece& P = ps[i];
    const vec3 d = P.hi - P.lo;
    if (P.cut || P.n < 40 || P.lo.y > 0.06f || d.y < 0.5f || d.y > 1.15f || std::fabs(d.y - d.z) > 0.06f || d.x > 0.45f || quad(P.lo) != quad(P.hi)) continue;
    int& t = tyre[quad(P.lo)];
    if (t < 0 || d.y > ps[size_t(t)].hi.y - ps[size_t(t)].lo.y) t = int(i);
  }
  for (int k = 0; k < 4; k++) {
    if (tyre[k] < 0) return false;
    const Piece& P = ps[size_t(tyre[k])];
    Wh& w = q[k];
    w.r = (P.hi.z - P.lo.z) * 0.5f;   // (across: a tyre may stand a little flat)
    w.c = vec3((P.lo.x + P.hi.x) * 0.5f, P.hi.y - w.r, (P.lo.z + P.hi.z) * 0.5f);
    w.hw = (P.hi.x - P.lo.x) * 0.5f; w.ok = true;
  }
  // what lies wholly inside a tyre's cylinder (a hand's breadth further in for the disc and the hub), and how far round
  // the axle it goes
  for (size_t i = 0; i < in.size(); i++) {
    Piece& P = ps[of1[i]];
    if (P.cut || quad(P.lo) != quad(P.hi)) continue;
    const Wh& w = q[quad(P.lo)];
    if (P.lo.x < w.c.x - w.hw - 0.12f || P.hi.x > w.c.x + w.hw + 0.12f || P.lo.y < w.c.y - w.r - 0.02f || P.hi.y > w.c.y + w.r + 0.02f || P.lo.z < w.c.z - w.r - 0.02f || P.hi.z > w.c.z + w.r + 0.02f) continue;
    P.wheel = quad(P.lo);
    for (const vec3& v : tris[in[i]].p) {
      const float y = v.y - w.c.y, z = v.z - w.c.z, r = std::sqrt(y * y + z * z);
      P.r0 = std::min(P.r0, r); P.r1 = std::max(P.r1, r);
      if (r > 0.03f) P.arc |= 1u << (int((std::atan2(y, z) / 6.2831853f + 1) * 32) & 31);
    }
  }
  std::vector<int8_t> part(ps.size(), -1);
  for (size_t i = 0; i < ps.size(); i++) { const Piece& P = ps[i]; if (P.wheel >= 0 && (int(i) == tyre[P.wheel] || P.r1 < q[P.wheel].r + 0.006f)) part[i] = int8_t(P.wheel); }
  // the caliper: a big piece that sits at one place on the rim's inside, and there is no second one like it round the wheel
  auto span = [](uint32_t arc) { int gap = 0, run = 0; for (int k = 0; k < 64; k++) { run = (arc >> (k & 31)) & 1u ? 0 : run + 1; gap = std::max(gap, run); } return 32 - std::min(gap, 32); };
  Piece cal[4];
  for (size_t i = 0; i < ps.size(); i++) {
    const Piece& P = ps[i];
    if (part[i] < 0 || int(i) == tyre[P.wheel]) continue;
    const vec3 d = P.hi - P.lo;
    if (P.r0 < 0.28f * q[P.wheel].r || std::max(d.y, d.z) < 0.09f || d.x < 0.025f || span(P.arc) > 13) continue;
    int like = 0;
    for (size_t j = 0; j < ps.size(); j++) { const Piece& Q = ps[j]; like += part[j] >= 0 && Q.wheel == P.wheel && std::fabs(double(Q.n) - P.n) <= P.n * 0.04 && std::fabs(Q.r0 - P.r0) < 0.008f && std::fabs(Q.r1 - P.r1) < 0.008f; }
    if (like > 2) continue;
    Piece& C = cal[P.wheel];
    C.lo = glm::min(C.lo, P.lo); C.hi = glm::max(C.hi, P.hi); C.n += P.n; C.arc |= P.arc;
  }
  for (size_t i = 0; i < ps.size(); i++) {   // (with its bolts, pads and lettering)
    const Piece& P = ps[i];
    if (part[i] < 0 || int(i) == tyre[P.wheel]) continue;
    const Piece& C = cal[P.wheel];
    const vec3 e(0.012f);
    if (C.n && glm::all(glm::greaterThan(P.lo, C.lo - e)) && glm::all(glm::lessThan(P.hi, C.hi + e)) && (P.arc & ~C.arc) == 0 && P.r0 > 0.25f * q[P.wheel].r) part[i] = int8_t(4 + P.wheel);
  }
  of.assign(tris.size(), -1);
  size_t n[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  for (size_t i = 0; i < in.size(); i++) { const int8_t p = part[of1[i]]; of[in[i]] = p; if (p >= 0) n[p]++; }
  SL_INFO("vehicles: wheels by their pieces: %zu %zu %zu %zu triangles, calipers %zu %zu %zu %zu, radius %.3f / %.3f", n[0], n[1], n[2], n[3], n[4], n[5], n[6], n[7], q[2].r, q[0].r);
  return n[0] > 60 && n[1] > 60 && n[2] > 60 && n[3] > 60;
}

static void splitWheels(gfx::Device& dev, VehicleModel& vm, const CarSpec* steerSpec, std::future<CarCopies>& copies) {
  const Model& m = *vm.model;
  std::vector<Tri> tris;
  Pose rest;
  m.restPose(rest);
  m.finishPose(rest);
  auto lower = [](std::string s) { for (auto& ch : s) ch = char(std::tolower(uint8_t(ch))); return s; };
  auto isWheel = [&](const std::string& s0) {
    std::string s = lower(s0);
    if (s.find("steer") != std::string::npos || s.find("int_") != std::string::npos || s.find("interior") != std::string::npos || s.find("seat") != std::string::npos ||
        s.find("trim") != std::string::npos) return false;
    for (const char* k : {"wheel", "tire", "tyre", "rim", "brake", "break", "disk", "disc", "hub"})
      if (s.find(k) != std::string::npos) { if (std::string(k) == "rim" && s.find("trim") != std::string::npos) continue; return true; }
    return false;
  };
  uint64_t primNo = 0;
  for (size_t ni = 0; ni < m.nodes.size(); ni++) {
    const Node& nd = m.nodes[ni];
    if (nd.mesh < 0) continue;
    mat4 G = vm.fit * rest.global[ni];
    if (std::fabs(glm::determinant(mat3(G))) < 1e-12f) continue;   // (hidden: zero scale)
    mat3 N = glm::transpose(glm::inverse(mat3(G)));
    const bool mirrored = glm::determinant(mat3(G)) < 0;   // (its triangles turn round with it: the Taycan's left rims showed only their insides)
    const Mesh& mesh = m.meshes[size_t(nd.mesh)];
    for (const Primitive& p : mesh.primitives) {
      if (!p.cpuVerts || !p.cpuIdx) return;
      const auto& V = *p.cpuVerts;
      const auto& I = *p.cpuIdx;
      int mi = std::max(0, p.material);
      bool named = isWheel(nd.name) || isWheel(mesh.name) || (size_t(mi) < m.materials.size() && isWheel(m.materials[size_t(mi)].name));
      primNo++;
      for (size_t t = 0; t + 2 < I.size(); t += 3) {
        Tri tr;
        tr.mat = mi; tr.named = named;
        for (int k = 0; k < 3; k++) {
          const size_t c = t + size_t(mirrored && k ? 3 - k : k);
          tr.key[k] = (primNo << 32) | I[c];
          const float* v = &V[size_t(I[c]) * (p.skinned ? 16 : 8)];
          tr.p[k] = vec3(G * vec4(v[0], v[1], v[2], 1));
          tr.n[k] = glm::normalize(N * vec3(v[3], v[4], v[5]) + vec3(1e-9f));
          tr.open[k] = std::min(1.f, glm::length(vec3(v[3], v[4], v[5])));
          tr.uv[k] = vec2(v[6], v[7]);
        }
        tris.push_back(tr);
      }
    }
  }
  if (tris.empty()) return;
  if (const CabinSpec* cab = steerSpec ? cabinOf(steerSpec->name) : nullptr) {   // (its windscreen, for the wipers: game/wipers)
    std::vector<ScreenTri> near;
    const CabinShape& c = cab->shape;
    for (const Tri& t : tris) {
      const float y1 = std::max({t.p[0].y, t.p[1].y, t.p[2].y}), z1 = std::max({t.p[0].z, t.p[1].z, t.p[2].z}), z0 = std::min({t.p[0].z, t.p[1].z, t.p[2].z});
      if (y1 < c.a.y - 0.25f || z1 < c.b.y - 0.10f || z0 > c.b.x + 0.45f || size_t(t.mat) >= m.materials.size()) continue;
      const Material& q = m.materials[size_t(t.mat)];
      near.push_back({{t.p[0], t.p[1], t.p[2]}, q.alpha == Material::Alpha::Blend});
    }
    vm.wipers = measureWipers(dev, near, c, steerSpec->name);
  }
  float W = vm.size.x, L = vm.size.z;
  Wh q[4];
  std::vector<int8_t> of;
  const bool byPiece = wheelPieces(tris, W, L, q, of);
  if (!byPiece) for (Wh& w : q) w = Wh{};
  if (!byPiece) for (const Tri& t : tris) if (t.named)
    for (int k = 0; k < 3; k++) {
      const vec3& p = t.p[k];
      if (p.y > 1.0f || std::fabs(p.x) < W * 0.2f || std::fabs(p.z) < L * 0.15f) continue;
      Wh& w = q[(p.x > 0 ? 1 : 0) | (p.z > 0 ? 2 : 0)];
      w.mn = glm::min(w.mn, p); w.mx = glm::max(w.mx, p); w.n++;
    }
  for (int i = 0; i < 4 && !byPiece; i++) {
    Wh& w = q[i];
    if (w.n > 8) {
      w.c = (w.mn + w.mx) * 0.5f;
      w.r = std::max(w.mx.y - w.mn.y, w.mx.z - w.mn.z) * 0.5f;
      w.hw = (w.mx.x - w.mn.x) * 0.5f;
      w.ok = w.r > 0.2f && w.r < 0.6f && std::fabs(w.c.y - w.r) < 0.25f && w.hw < 0.45f;
    }
  }
  if (!(q[0].ok && q[1].ok && q[2].ok && q[3].ok)) {
    // from the ground contact: the lowest geometry at each corner
    for (int i = 0; i < 4; i++) { q[i] = Wh{}; }
    for (const Tri& t : tris)
      for (int k = 0; k < 3; k++) {
        const vec3& p = t.p[k];
        if (p.y > 0.06f || std::fabs(p.x) < W * 0.22f || std::fabs(p.z) < L * 0.12f) continue;
        Wh& w = q[(p.x > 0 ? 1 : 0) | (p.z > 0 ? 2 : 0)];
        w.mn = glm::min(w.mn, p); w.mx = glm::max(w.mx, p); w.n++;
      }
    for (int i = 0; i < 4; i++) {
      Wh& w = q[i];
      if (w.n < 3 || w.mx.z - w.mn.z > 0.8f) return;   // (no clear contact patch: keep the car whole)
      w.r = std::clamp(0.33f * L / 4.6f, 0.29f, 0.42f);
      w.c = vec3((w.mn.x + w.mx.x) * 0.5f - (i & 1 ? 0.1f : -0.1f), w.r, (w.mn.z + w.mx.z) * 0.5f);
      w.hw = 0.16f;
      w.ok = true;
    }
  }
  // the steering wheel's triangles (the web game's own pick, exported as their middles: cars.js splitWheels): found
  // again here by where they are (2 mm cells, within 0.6 mm)
  const CarSpec* sp = steerSpec;
  std::unordered_multimap<uint64_t, vec3> steerAt;
  FlatMap<char> about;
  auto cell = [](const vec3& p, int dx, int dy, int dz) {
    const int64_t x = int64_t(std::floor(p.x * 500.f)) + dx, y = int64_t(std::floor(p.y * 500.f)) + dy, z = int64_t(std::floor(p.z * 500.f)) + dz;
    return (uint64_t(x & 0x1fffff) << 42) | (uint64_t(y & 0x1fffff) << 21) | uint64_t(z & 0x1fffff);
  };
  if (sp && sp->hasSteer)
    for (size_t i = 0; i + 2 < sp->steerTris.size(); i += 3) { const vec3 p(sp->steerTris[i], sp->steerTris[i + 1], sp->steerTris[i + 2]); steerAt.emplace(cell(p, 0, 0, 0), p); for (int d = 0; d < 27; d++) about[cell(p, d % 3 - 1, d / 3 % 3 - 1, d / 9 - 1)] = 1; }
  auto isSteer = [&](const vec3& c) {
    if (steerAt.empty() || !about.find(cell(c, 0, 0, 0))) return false;
    for (int dx = -1; dx <= 1; dx++) for (int dy = -1; dy <= 1; dy++) for (int dz = -1; dz <= 1; dz++) {
      auto r = steerAt.equal_range(cell(c, dx, dy, dz));
      for (auto it = r.first; it != r.second; ++it) if (glm::length(it->second - c) < 0.0006f) return true;
    }
    return false;
  };
  // (and everything in the flat disc the rim turns in: some models' picks leave out a part of the rim, which then stayed
  // behind when the wheel turned)
  auto inWheel = [&](const Tri& t) {
    if (!sp || !sp->hasSteer || !sp->steerFit) return false;
    const vec3 A(0, -std::sin(sp->steerTilt), std::cos(sp->steerTilt)), U(0, A.z, -A.y);
    for (const vec3& p : t.p) {
      const vec3 q = p - sp->steerC;
      if (std::fabs(q.x) > 0.24f || std::fabs(glm::dot(q, A) - sp->steerAlong) > 0.040f || std::hypot(q.x, glm::dot(q, U)) > sp->steerRimR + 0.008f) return false;
    }
    return true;
  };
  // the mirrors' glass: a material of its own each, turned the way its driver sets it (game/cabin)
  const CabinSpec* cab = sp ? cabinOf(sp->name) : nullptr;
  const size_t nMat = m.materials.size(), nMir = cab ? cab->mirrors.size() : 0;
  std::vector<vec3> mirLo(nMir, vec3(1e30f)), mirHi(nMir, vec3(-1e30f));
  auto mirrorOf = [&](const Tri& t, const vec3& c) -> int {
    for (size_t i = 0; i < nMir; i++) {
      const CabinMirror& q = cab->mirrors[i];
      if (c.x < q.lo.x || c.y < q.lo.y || c.z < q.lo.z || c.x > q.hi.x || c.y > q.hi.y || c.z > q.hi.z) continue;
      if (q.mat >= 0 && q.mat != t.mat) continue;
      const vec3 f = glm::cross(t.p[1] - t.p[0], t.p[2] - t.p[0]);
      const float l = glm::length(f);
      if (l < 1e-12f || std::fabs(f.z) / l < 0.75f) continue;
      return int(i);
    }
    return -1;
  };
  // split the triangles
  constexpr int PARTS = 10;   // (0-3 the wheels, 4 the body, 5 the steering wheel, 6-9 the calipers)
  const size_t OLD = nMat + nMir;   // (one slot more: the inside a newer model of its own takes the place of, game/cabin)
  std::vector<std::vector<Geo>> parts(PARTS, std::vector<Geo>(OLD + 1));
  std::vector<std::vector<FlatMap<uint32_t>>> seen(PARTS, std::vector<FlatMap<uint32_t>>(OLD + 1));
  size_t nSteer = 0;
  for (size_t ti = 0; ti < tris.size(); ti++) {
    const Tri& t = tris[ti];
    vec3 cen = (t.p[0] + t.p[1] + t.p[2]) / 3.f;
    int part = 4;
    bool paint = size_t(t.mat) < m.materials.size() && m.materials[size_t(t.mat)].paint == 1;
    if (isSteer(cen) || inWheel(t)) { part = 5; nSteer++; }
    else if (byPiece) part = of[ti] < 0 ? 4 : of[ti] < 4 ? of[ti] : of[ti] + 2;
    else if (!paint)
      for (int i = 0; i < 4; i++) {
        const Wh& w = q[i];
        if (std::fabs(cen.x - w.c.x) < w.hw + 0.06f && std::hypot(cen.y - w.c.y, cen.z - w.c.z) < w.r + 0.03f) { part = i; break; }
      }
    if (cab && t.mat == cab->belt && cen.x > 0.05f) continue;
    size_t slot = size_t(t.mat);
    if (part == 4 && nMir)
      if (const int mk = mirrorOf(t, cen); mk >= 0) { slot = nMat + size_t(mk); for (const vec3& p : t.p) { mirLo[size_t(mk)] = glm::min(mirLo[size_t(mk)], p); mirHi[size_t(mk)] = glm::max(mirHi[size_t(mk)], p); } }
    if (part == 4 && slot < nMat && cab && (cab->old(t.mat, cen) || (cab->inside && t.mat == cab->gone && std::max({glm::length(t.p[0] - cen), glm::length(t.p[1] - cen), glm::length(t.p[2] - cen)}) > 0.13f))) slot = OLD;   // (the long flat pieces of the old roof end in that box too)
    Geo& g = parts[size_t(part)][slot];
    auto& sn = seen[size_t(part)][slot];
    vec3 off = part < 4 ? q[part].c : part > 5 ? q[part - 6].c : part == 5 ? sp->steerC : vec3(0);
    for (int k = 0; k < 3; k++) {
      bool fresh;
      uint32_t& no = sn.at(t.key[k], fresh);
      if (fresh) { no = uint32_t(g.pos.size()); g.pos.push_back(t.p[k] - off); g.nor.push_back(t.n[k]); g.uv.push_back(t.uv[k]); g.col.push_back(vec3(t.open[k])); }
      g.idx.push_back(no);
    }
  }
  // its lighter copies, from the pieces as they are here (CarCopies)
  copies = std::async(std::launch::async, [parts, mats = m.materials, nMat, OLD, gone = cab ? cab->gone : -1, c0 = q[0].c, c1 = q[1].c, c2 = q[2].c, c3 = q[3].c, hub = sp ? sp->steerC : vec3(0)] {
    CarCopies o;
    for (size_t mi = 0; mi < nMat; mi++) if (!parts[4][mi].empty()) o.mid.add(mats[mi], int(mi), parts[4][mi], vec3(0));
    if (gone >= 0 && !parts[4][OLD].empty()) o.mid.add(mats[size_t(gone)], gone, parts[4][OLD], vec3(0));
    o.mid.thin(0.008f);
    o.far = o.mid;
    const vec3 at[PARTS] = {c0, c1, c2, c3, vec3(0), hub, c0, c1, c2, c3};
    for (int k : {0, 1, 2, 3, 5, 6, 7, 8, 9}) for (size_t mi = 0; mi < nMat; mi++) if (!parts[size_t(k)][mi].empty()) o.far.add(mats[mi], int(mi), parts[size_t(k)][mi], at[k]);
    o.far.thin(0.02f);
    return o;
  });
  auto build = [&](int part) -> std::shared_ptr<Model> {
    std::vector<std::pair<Geo, Material>> ps;
    for (size_t mi = 0; mi < parts[size_t(part)].size(); mi++) {
      Geo& g = parts[size_t(part)][mi];
      if (g.empty()) continue;
      Material mt = m.materials[mi < nMat ? mi : mi == OLD ? size_t(cab->gone) : 0];
      if (mi == OLD) mt.name = OLD_CABIN;
      else if (mi >= nMat) {
        const size_t k = mi - nMat;
        mt = Material{};
        mt.name = "mirror glass"; mt.baseColor = vec4(0.82f, 0.85f, 0.86f, 1); mt.metallic = 1; mt.roughness = 0.03f; mt.doubleSided = true;
        const vec3 c = (mirLo[k] + mirHi[k]) * 0.5f, half = (mirHi[k] - mirLo[k]) * 0.5f;
        for (vec3& p : g.pos) { p.x += (p.x - c.x) / std::max(half.x, 0.01f) * 0.0008f; p.y += (p.y - c.y) / std::max(half.y, 0.01f) * 0.0008f; }   // (it closes with its frame: no pinholes of light)
        const vec3 eye = cabinEye(sp->name, sp->steerC, sp->hasSteer);
        auto sh = std::make_shared<CabinShape>(cab->shape);
        sh->d = vec4(glm::normalize(glm::normalize(eye - c) + glm::normalize(vec3(c.x * 0.10f, std::fabs(c.x) < 0.4f ? -0.014f : -0.026f, -1))), 0);
        mt.cabin = sh; mt.cab = vec4(float(CabClass::Mirror), 0, 0, 0);
      } else mt.cab.y = float(mi + 1);
      mt.vertexColor = false;
      mt.ownShade = (mi < nMat || mi == OLD) && mt.alpha == Material::Alpha::Opaque;
      if (part < 4 && mt.paint == 0) {
        // (carconfig.js dressCar: a wheel's metal takes the rim colour; tyres, discs and calipers keep their own)
        const std::string n = lower(mt.name);
        bool keep = false;
        for (const char* k : {"tire", "tyre", "rubber", "disk", "disc", "rotor", "brake", "break", "calip", "callip"}) keep = keep || n.find(k) != std::string::npos;
        if (!keep) mt.paint = 3;
        if (part == 0 && std::getenv("SKI_LEGACY_RIMS")) SL_INFO("rims: %s wheel material '%s' -> %s", m.name.c_str(), mt.name.c_str(), keep ? "kept" : "rim");
      }
      ps.push_back({std::move(g), mt});
    }
    return ps.empty() ? nullptr : buildModel(dev, ps, m.name + (part < 4 ? "_wheel" : part == 5 ? "_steer" : part > 5 ? "_caliper" : "_body"), true, part < 4 || part > 5 ? WHEEL_ERRS : std::vector<float>{});
  };
  std::vector<VehicleModel::Wheel> wheels;
  for (int i = 0; i < 4; i++) {
    auto wm = build(i);
    if (!wm) return;
    wheels.push_back({wm, build(i + 6), q[i].c, q[i].r, (i & 2) != 0});
  }
  if (cab && !cab->own) {
    const CabinShape& c = cab->shape;
    std::vector<char> all(OLD + 1, 1), in(OLD + 1, 0);
    for (size_t mi = 0; mi < nMat; mi++) { const CabClass k = cabinClass(cab, m.materials[mi], int(mi)); in[mi] = k != CabClass::Glass && k != CabClass::Paint && k != CabClass::Mirror; }
    auto count = [&]() { size_t n = 0; for (int k = 4; k < 6; k++) for (const Geo& g : parts[size_t(k)]) n += g.idx.size() / 3; return n; };
    const size_t before = count();
    roundOff(parts[5], all, [](const vec3&) { return true; });
    roundOff(parts[4], in, [&](const vec3& p) { return std::fabs(p.x) < c.a.x + 0.02f && p.y > 0.15f && p.y < c.a.z + 0.02f && p.z < c.b.x + 0.06f && p.z > c.c.w - 0.25f; });   // (what the driver sees from near)
    SL_INFO("vehicles: %s cabin rounded off: %zu -> %zu triangles", m.name.c_str(), before, count());
  }
  vm.body = build(4);
  if (vm.body) vm.wheels = std::move(wheels);
  if (vm.body && nSteer > 0) {
    // the hub's face, felt from your side (Cockpit::toyota's badge lies on it)
    const vec3 n = -glm::normalize(sp->steerAxis), ax = vec3(-1, 0, 0);
    vec3 up = glm::cross(n, ax);
    if (up.y < 0) up = -up;
    vm.steerHub.assign(17 * 17, -1.f);
    for (const Geo& g : parts[5])
      for (size_t t = 0; t + 2 < g.idx.size(); t += 3) {
        const vec3 A = g.pos[g.idx[t]], B = g.pos[g.idx[t + 1]], C = g.pos[g.idx[t + 2]];
        const vec2 a(glm::dot(A, ax), glm::dot(A, up)), b(glm::dot(B, ax), glm::dot(B, up)), c(glm::dot(C, ax), glm::dot(C, up));
        if (std::min({a.x, b.x, c.x}) > 0.046f || std::max({a.x, b.x, c.x}) < -0.046f || std::min({a.y, b.y, c.y}) > 0.046f || std::max({a.y, b.y, c.y}) < -0.046f) continue;
        const float det = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (std::fabs(det) < 1e-12f) continue;
        for (int j = 0; j < 17; j++) for (int i = 0; i < 17; i++) {
          const vec2 q((float(i) - 8) * 0.045f / 8, (float(j) - 8) * 0.045f / 8);
          const float v = ((q.x - a.x) * (c.y - a.y) - (c.x - a.x) * (q.y - a.y)) / det, w = ((b.x - a.x) * (q.y - a.y) - (q.x - a.x) * (b.y - a.y)) / det;
          if (v < -1e-4f || w < -1e-4f || v + w > 1.0002f) continue;
          float& h = vm.steerHub[size_t(j * 17 + i)];
          h = std::max(h, glm::dot(A, n) * (1 - v - w) + glm::dot(B, n) * v + glm::dot(C, n) * w);
        }
      }
    // the rim at a quarter to three, both sides: the outermost piece of the wheel there
    {
      const vec3 A(0, -std::sin(sp->steerTilt), std::cos(sp->steerTilt)), U = glm::normalize(glm::cross(A, vec3(1, 0, 0)));
      std::vector<vec2> cut;   // (out from the hub, along the column)
      for (const Geo& g : parts[5]) for (size_t t = 0; t + 2 < g.idx.size(); t += 3) {
        const vec3 T[3] = {g.pos[g.idx[t]], g.pos[g.idx[t + 1]], g.pos[g.idx[t + 2]]};
        for (int k = 0; k < 3; k++) for (int q = 0; q <= 4; q++) {
          const vec3 p = glm::mix(T[k], T[(k + 1) % 3], float(q) / 4);
          const float x = std::fabs(p.x), y = glm::dot(p, U), h = std::atan2(y, x);
          if (std::fabs(h - 0.12f) < 0.10f) cut.push_back(vec2(std::hypot(x, y), glm::dot(p, A)));
        }
      }
      float out = 0;
      if (sp->steerFit) std::erase_if(cut, [&](const vec2& c) { return std::fabs(c.y - sp->steerAlong) > 0.024f; });   // (the rim, not the paddles behind it)
      for (const vec2& c : cut) out = std::max(out, c.x);
      float lo = 1e9f, hi = -1e9f;
      for (const vec2& c : cut) if (c.x > out - 0.022f) { lo = std::min(lo, c.y); hi = std::max(hi, c.y); }
      if (out > 0.13f && out < 0.24f && hi - lo > 0.015f && hi - lo < 0.075f) {
        const float half = std::clamp((hi - lo) / 2, 0.013f, 0.024f);
        vm.steerGrip = vec3(out - half, (lo + hi) / 2, half);
        std::vector<std::pair<const vec3*, size_t>> all;
        for (const Geo& g : parts[5]) all.push_back({g.pos.data(), g.pos.size()});
        vm.steerRim = rimRound(all, sp->steerTilt, vm.steerGrip.y);
      }
      SL_INFO("vehicles: %s: the rim's middle %.1f cm out (said to be %.1f), %.1f cm along the column, %.0f mm thick", m.name.c_str(), double(vm.steerGrip.x) * 100, double(sp->steerRimR) * 100, double(vm.steerGrip.y) * 100, double(hi - lo) * 1000);
    }
    vm.steer = build(5); vm.steerAxis = sp->steerAxis;
  }
  if (sp && sp->hasSteer) SL_INFO("vehicles: %s steering wheel: %zu of %zu triangles found", m.name.c_str(), nSteer, sp->steerTris.size() / 3);
  // the lamps: at the nose / tail, at the wheels' track, a little above the axles
  float tx = (std::fabs(q[2].c.x) + std::fabs(q[3].c.x)) * 0.5f;
  vm.lampF = vec3(tx * 0.85f, q[2].r * 2.0f, L * 0.5f - 0.15f);
  vm.lampR = vec3(tx * 0.9f, q[0].r * 2.5f, -L * 0.5f + 0.1f);
}

void VehicleDraw::submit(Renderer& r, gfx::Device& dev, const dvec3& cam) {
  // a model nothing drew for a while loses its batch. Models come and go (a car dressed in a new paint / rims, another
  // player's car, a LOD) and a new one can be allocated at a freed one's address: a batch kept under that key still held
  // the old model's buffers (the crash in submitInstances), so it knows its model by its number
  for (auto it = batches_.begin(); it != batches_.end();) {
    Batch& b = it->second;
    if (!b.inst[0].empty() || !b.inst[1].empty() || !b.inst[2].empty()) {
      if (b.id != it->first->id.n) { for (int l = 0; l < 3; l++) { b.gpu[l].release(dev); b.cap[l] = 0; } b.id = it->first->id.n; }
      b.idle = 0; ++it;
    } else if (++b.idle > 300) { for (auto& g : b.gpu) g.release(dev); it = batches_.erase(it); }
    else ++it;
  }
  // (a preset with a triangle budget: the cars further off with their lighter body)
  for (const auto& [m, light] : mid_) {
    Batch& lo = batches_[light];
    if (lo.id != light->id.n) { for (int l = 0; l < 3; l++) { lo.gpu[l].release(dev); lo.cap[l] = 0; } lo.id = light->id.n; }
    auto& near = batches_[m].inst[0];
    const auto far = std::partition(near.begin(), near.end(), [&](const std::pair<glm::dmat4, vec4>& q) { const dvec3 d = dvec3(q.first[3]) - cam; return glm::dot(d, d) < 14.0 * 14.0; });
    lo.inst[0].insert(lo.inst[0].end(), far, near.end());
    near.erase(far, near.end());
  }
  static std::vector<MatrixInstanceBatch::Inst> pk;
  const dvec3 o = glm::floor(cam / 64.0) * 64.0;   // (measured from the 64 m square: what stands still is the same bytes as the frame before, and is not sent again)
  for (auto& [m, b] : batches_) {
    for (int l = 0; l < 3; l++) {
      auto& list = b.inst[l];
      if (list.empty()) continue;
      if (list.size() > b.cap[l]) {
        b.cap[l] = uint32_t(std::max<size_t>(4, list.size() * 2));
        b.gpu[l].release(dev);
        b.gpu[l].init(dev, *m, b.cap[l]);
      }
      // (each instance on its own: in view, or casting into a shadow cascade. The fleet's bounding box spans the map,
      // so every car and railcar used to be drawn every frame, most of them behind the camera)
      pk.clear();
      const dvec3 e(14);
      bool cast = false;
      double best = 1e30;
      for (const auto& [M, tint] : list) {
        const dvec3 c(M[3]);
        const bool cs = (l == 0 || m->castsFar) && r.castsShadow(c - e, c + e);
        if (!cs && !r.visible(c - e, c + e)) continue;
        cast = cast || cs;
        best = std::min(best, glm::length(c - cam));
        pk.push_back(MatrixInstanceBatch::pack(M, o, tint));
      }
      if (pk.empty()) { b.gpu[l].upload(dev, pk); continue; }
      { static int nLog = 0; if (nLog < 6 && m->name.size() > 7 && m->name.compare(m->name.size() - 7, 7, "_dented") == 0) { nLog++; SL_INFO("cardamage: drawing %s x%zu (batch model %s)", m->name.c_str(), pk.size(), b.gpu[l].model() ? b.gpu[l].model()->name.c_str() : "-"); } }
      b.gpu[l].upload(dev, pk);
      b.gpu[l].off = float(best);
      r.submitInstances(b.gpu[l], o, l, cast);
    }
  }
}

} // namespace sl
