#include "engine/shadow_shell.h"
#include <utility>
#include "core/jobs.h"
#include "core/log.h"
#include "engine/lighten.h"
#include <meshoptimizer.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

namespace sl {
namespace shells {
namespace {

struct Work {
  std::weak_ptr<Model> model;
  std::shared_ptr<ShadowShell> shell;
  std::vector<ShellPart> parts;
  std::vector<mat4> at;            // per part: where its node stands
  std::vector<uint8_t> has;        // per part: in the shell
  float most = 0;
  std::vector<float> errs;         // the levels' strays (ShellPart::errs), the model's own space; empty: not known
  bool solid = false;              // something of it casts as one piece
  // the result
  std::vector<vec3> pos;
  std::vector<uint32_t> idx;
  std::vector<Primitive::Lod> lods;
  size_t from = 0;
};

std::vector<std::shared_ptr<Work>> waiting;     // (main thread) not begun: their models may still get their glass
thread_local std::vector<std::shared_ptr<Work>>* held = nullptr;
std::mutex doneM;
std::vector<std::shared_ptr<Work>> done;
std::atomic<int> open{0};
size_t nMade = 0, trisFrom = 0, trisTo = 0, bytesMade = 0, nLight = 0, bytesLight = 0;
std::atomic<uint64_t> lightUs{0};

JobSystem& pool() {
  static JobSystem p(std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 4));
  return p;
}

// the lighter copies a part asked for (left empty where one is hardly lighter: the level before it stays)
void lighter(Work& w) {
  const auto t0 = std::chrono::steady_clock::now();
  for (size_t k = 0; k < w.parts.size(); k++) {
    ShellPart& p = w.parts[k];
    if (p.errs.empty() || p.verts.empty() || p.lods.empty()) continue;
    const size_t st = size_t(p.stride);
    LightMesh m;
    m.idx = p.lods[0].data(); m.n = p.lods[0].size();
    m.v = p.verts.data(); m.verts = p.verts.size() / st; m.stride = st;
    m.nor = p.nor; m.uv = p.uv; m.col = p.col; m.textured = p.uv >= 0;
    p.lods.resize(1);
    for (LightCopy& c : lighten(m, p.errs)) p.lods.push_back(std::move(c.idx));
    if (w.has[k] && p.pos.empty()) {
      p.pos.resize(m.verts);
      for (size_t v = 0; v < m.verts; v++) p.pos[v] = vec3(p.verts[v * st], p.verts[v * st + 1], p.verts[v * st + 2]);
    }
    std::vector<float>().swap(p.verts);
  }
  lightUs += uint64_t(std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count());
}
const std::vector<uint32_t>& levelOf(const ShellPart& p, size_t l) {
  size_t q = std::min(l, p.lods.size() - 1);
  while (q > 0 && p.lods[q].empty()) q--;
  return p.lods[q];
}

// every level: the parts' triangles together, the places that are the same made one, then simplified by the shape alone
void make(Work& w) {
  std::vector<vec3> all;
  std::vector<size_t> base(w.parts.size(), 0);
  size_t levels = 0;
  for (size_t k = 0; k < w.parts.size(); k++) {
    if (!w.has[k]) continue;
    base[k] = all.size();
    levels = std::max(levels, w.parts[k].lods.size());
    for (const vec3& p : w.parts[k].pos) all.push_back(vec3(w.at[k] * vec4(p, 1)));
  }
  if (all.empty() || !levels) return;
  std::vector<unsigned> remap(all.size());
  vec3 lo(1e30f), hi(-1e30f);
  for (const vec3& p : all) { lo = glm::min(lo, p); hi = glm::max(hi, p); }
  const float size = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z, 1e-6f});
  // (a twenty-thousandth of the model, at most a tenth of a millimetre in a house: the two sides of a seam are the same place)
  {
    std::vector<glm::ivec3> q(all.size());
    const float s = 200000.f / size;
    for (size_t i = 0; i < all.size(); i++) q[i] = glm::ivec3(glm::round(all[i] * s));
    const size_t n = meshopt_generateVertexRemap(remap.data(), nullptr, all.size(), q.data(), all.size(), sizeof(glm::ivec3));
    std::vector<vec3> one(n);
    for (size_t i = 0; i < all.size(); i++) one[remap[i]] = all[i];
    all.swap(one);
  }
  // (shares of the model's size: a 20 m house within 1 cm, 2, 5 and 12 cm, beside the lit level it goes with)
  static const float ERR[4] = {0.0005f, 0.001f, 0.0025f, 0.006f};
  const float bound = w.most > 0 ? std::min(1.f, w.most / (ERR[0] * size)) : 1.f;
  float was = 0;
  for (size_t l = 0; l < levels; l++) {
    std::vector<uint32_t> tri;
    for (size_t k = 0; k < w.parts.size(); k++) {
      if (!w.has[k] || w.parts[k].lods.empty()) continue;
      const auto& L = levelOf(w.parts[k], l);
      for (size_t t = 0; t + 2 < L.size(); t += 3) {
        const uint32_t a = remap[base[k] + L[t]], b = remap[base[k] + L[t + 1]], c = remap[base[k] + L[t + 2]];
        if (a == b || b == c || a == c) continue;
        tri.push_back(a); tri.push_back(b); tri.push_back(c);
      }
    }
    if (l == 0) w.from = tri.size() / 3;
    if (!tri.empty()) {
      std::vector<uint32_t> s(tri.size());
      // (levels whose stray is known: the shape strays as far again, no more)
      const float lit = l > 0 && !w.errs.empty() ? w.errs[std::min(l, w.errs.size()) - 1] : 0;
      const float err = lit > 0 ? std::max(ERR[0] * bound, lit / size) : ERR[std::min<size_t>(l, 3)] * bound;
      if (lit > 0) was = lit + err * size;
      const size_t n = meshopt_simplify(s.data(), tri.data(), tri.size(), &all[0].x, all.size(), sizeof(vec3), 0, err, meshopt_SimplifyPrune, nullptr);
      if (n >= 3 && n < tri.size()) { s.resize(n); tri.swap(s); }
      meshopt_optimizeVertexCache(tri.data(), tri.data(), tri.size(), all.size());
    }
    if (l > 0 && tri.size() >= w.lods.back().count) { w.lods.push_back(w.lods.back()); w.lods.back().err = was; continue; }   // (no lighter than the one before)
    w.lods.push_back({uint32_t(w.idx.size()), uint32_t(tri.size()), was});
    w.idx.insert(w.idx.end(), tri.begin(), tri.end());
  }
  if (w.idx.empty()) return;
  // only the places still used
  std::vector<unsigned> keep(all.size());
  const size_t n = meshopt_optimizeVertexFetchRemap(keep.data(), w.idx.data(), w.idx.size(), all.size());
  w.pos.resize(n);
  meshopt_remapVertexBuffer(w.pos.data(), all.data(), all.size(), sizeof(vec3), keep.data());
  meshopt_remapIndexBuffer(w.idx.data(), w.idx.data(), w.idx.size(), keep.data());
}

void begin(const std::shared_ptr<Work>& w) {
  const auto m = w->model.lock();
  if (!m || !m->clips.empty()) return;   // (what moves by itself casts as it stands)
  Pose rest;
  m->restPose(rest);
  m->finishPose(rest);
  size_t k = 0, solid = 0, tris = 0, light = 0;
  for (const ShellPart& p : w->parts) light += !p.errs.empty();
  w->at.assign(w->parts.size(), mat4(1));
  w->has.assign(w->parts.size(), 0);
  for (size_t i = 0; i < m->nodes.size(); i++) {
    if (m->nodes[i].mesh < 0) continue;
    for (const Primitive& p : m->meshes[size_t(m->nodes[i].mesh)].primitives) {
      if (k >= w->parts.size()) break;
      const Material& q = m->materialFor(p.material, 0);
      const bool in = w->parts[k].cast && !(w->parts[k].pos.empty() && w->parts[k].verts.empty()) && !w->parts[k].lods.empty() && !p.skinned && q.alpha == Material::Alpha::Opaque && q.shading != 1;
      w->at[k] = rest.global[i];
      w->has[k] = in;
      if (in) { solid++; tris += w->parts[k].lods[0].size() / 3; }
      k++;
    }
  }
  w->solid = solid && (solid >= 2 || tris >= 3000);   // (one small part: it casts as it is)
  if (!w->solid && !light) return;
  open++;
  pool().push([w] {
    lighter(*w);
    if (w->solid) make(*w);
    w->parts.erase(std::remove_if(w->parts.begin(), w->parts.end(), [](const ShellPart& p) { return !p.light || p.lods.size() < 2; }), w->parts.end());
    for (ShellPart& p : w->parts) std::vector<vec3>().swap(p.pos);
    { std::lock_guard<std::mutex> l(doneM); done.push_back(w); }
  });
}

void upload(gfx::Device& dev, Work& w) {
  open--;
  if (w.model.expired()) return;
  for (ShellPart& p : w.parts) {   // (the full mesh stays where it is, the copies behind it in the same buffer: whoever draws from it goes on)
    std::vector<uint32_t> all = std::move(p.lods[0]);
    std::vector<Primitive::Lod> L{{0, uint32_t(all.size()), 0}};
    for (size_t l = 1; l < p.lods.size(); l++) {
      if (p.lods[l].empty()) L.push_back({L.back().first, L.back().count, p.errs[l - 1]});
      else { L.push_back({uint32_t(all.size()), uint32_t(p.lods[l].size()), p.errs[l - 1]}); all.insert(all.end(), p.lods[l].begin(), p.lods[l].end()); }
    }
    dev.replaceIndices(p.ibo, all.data(), all.size());
    *p.light = std::move(L);
    nLight++; bytesLight += all.size() * 4;
  }
  std::vector<ShellPart>().swap(w.parts);
  if (w.idx.empty()) return;
  ShadowShell& s = *w.shell;
  s.vbo = dev.createBuffer(gfx::BufferUsage::Vertex, w.pos.data(), w.pos.size() * sizeof(vec3));
  s.ibo = dev.createIndices(w.idx.data(), w.idx.size());
  s.input = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, uint32_t(sizeof(vec3))}}, {s.vbo}, s.ibo);
  s.lods = std::move(w.lods);
  s.has = std::move(w.has);
  nMade++; trisFrom += w.from; trisTo += s.lods[0].count / 3; bytesMade += w.pos.size() * sizeof(vec3) + w.idx.size() * (w.pos.size() < 0xffff ? 2 : 4);
}

} // namespace

void want(const std::shared_ptr<Model>& m, std::vector<ShellPart> parts, float most, std::vector<float> errs) {
  static const bool off = std::getenv("SKI_LEGACY_NOSHELLS") != nullptr;   // (dev: every part casts by itself, as before)
  if (!held) { for (const auto& w : waiting) begin(w); waiting.clear(); }
  if (off || !m || m->shell) return;
  auto w = std::make_shared<Work>();
  w->model = m;
  w->shell = m->shell = std::make_shared<ShadowShell>();
  m->shellOf = m.get();
  w->parts = std::move(parts);
  w->most = most;
  w->errs = std::move(errs);
  (held ? *held : waiting).push_back(std::move(w));
}

void holdBegin() { if (!held) held = new std::vector<std::shared_ptr<Work>>; }
std::function<void()> holdEnd() {
  std::shared_ptr<std::vector<std::shared_ptr<Work>>> mine(std::exchange(held, nullptr));
  return [mine] { if (mine) for (auto& w : *mine) waiting.push_back(std::move(w)); };
}

void frame(gfx::Device& dev, size_t bytes) {
  for (const auto& w : waiting) begin(w);
  waiting.clear();
  if (open.load() == 0) return;
  size_t sent = 0;
  while (sent < bytes) {
    std::shared_ptr<Work> w;
    { std::lock_guard<std::mutex> l(doneM); if (done.empty()) return; w = done.back(); done.pop_back(); }
    sent += w->pos.size() * sizeof(vec3) + w->idx.size() * 4;
    for (const ShellPart& p : w->parts) for (const auto& l : p.lods) sent += l.size() * 4;
    upload(dev, *w);
  }
}

void finish(gfx::Device& dev) {
  frame(dev, ~size_t(0));
  while (open.load() > 0) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); frame(dev, ~size_t(0)); }
  if (nMade) SL_INFO("shadow shells: %zu models, %zuk triangles -> %zuk, %.1f MB", nMade, trisFrom / 1000, trisTo / 1000, double(bytesMade) / 1048576);
  if (nLight) SL_INFO("lighter copies: %zu parts, %.1f MB, %.1f s on the workers", nLight, double(bytesLight) / 1048576, double(lightUs.load()) / 1e6);
}

} // namespace shells
} // namespace sl
