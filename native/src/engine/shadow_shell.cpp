#include "engine/shadow_shell.h"
#include <utility>
#include "core/jobs.h"
#include "core/log.h"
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
size_t nMade = 0, trisFrom = 0, trisTo = 0, bytesMade = 0;

JobSystem& pool() {
  static JobSystem p(std::clamp(int(std::thread::hardware_concurrency()) - 1, 1, 4));
  return p;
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
  for (size_t l = 0; l < levels; l++) {
    std::vector<uint32_t> tri;
    for (size_t k = 0; k < w.parts.size(); k++) {
      if (!w.has[k] || w.parts[k].lods.empty()) continue;
      const auto& L = w.parts[k].lods[std::min(l, w.parts[k].lods.size() - 1)];
      for (size_t t = 0; t + 2 < L.size(); t += 3) {
        const uint32_t a = remap[base[k] + L[t]], b = remap[base[k] + L[t + 1]], c = remap[base[k] + L[t + 2]];
        if (a == b || b == c || a == c) continue;
        tri.push_back(a); tri.push_back(b); tri.push_back(c);
      }
    }
    if (l == 0) w.from = tri.size() / 3;
    if (!tri.empty()) {
      std::vector<uint32_t> s(tri.size());
      const float err = ERR[std::min<size_t>(l, 3)] * bound;
      const size_t n = meshopt_simplify(s.data(), tri.data(), tri.size(), &all[0].x, all.size(), sizeof(vec3), 0, err, meshopt_SimplifyPrune, nullptr);
      if (n >= 3 && n < tri.size()) { s.resize(n); tri.swap(s); }
      meshopt_optimizeVertexCache(tri.data(), tri.data(), tri.size(), all.size());
    }
    if (l > 0 && tri.size() >= w.lods.back().count) { w.lods.push_back(w.lods.back()); continue; }   // (no lighter than the one before)
    w.lods.push_back({uint32_t(w.idx.size()), uint32_t(tri.size())});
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
  size_t k = 0, solid = 0, tris = 0;
  w->at.assign(w->parts.size(), mat4(1));
  w->has.assign(w->parts.size(), 0);
  for (size_t i = 0; i < m->nodes.size(); i++) {
    if (m->nodes[i].mesh < 0) continue;
    for (const Primitive& p : m->meshes[size_t(m->nodes[i].mesh)].primitives) {
      if (k >= w->parts.size()) break;
      const Material& q = m->materialFor(p.material, 0);
      const bool in = !w->parts[k].pos.empty() && !w->parts[k].lods.empty() && !p.skinned && q.alpha == Material::Alpha::Opaque && q.shading != 1;
      w->at[k] = rest.global[i];
      w->has[k] = in;
      if (in) { solid++; tris += w->parts[k].lods[0].size() / 3; }
      k++;
    }
  }
  if (!solid || (solid < 2 && tris < 3000)) return;   // (one small part: it casts as it is)
  open++;
  pool().push([w] {
    make(*w);
    std::vector<ShellPart>().swap(w->parts);
    { std::lock_guard<std::mutex> l(doneM); done.push_back(w); }
  });
}

void upload(gfx::Device& dev, Work& w) {
  open--;
  if (w.idx.empty() || w.model.expired()) return;
  ShadowShell& s = *w.shell;
  s.vbo = dev.createBuffer(gfx::BufferUsage::Vertex, w.pos.data(), w.pos.size() * sizeof(vec3));
  s.ibo = dev.createIndices(w.idx.data(), w.idx.size());
  s.input = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, uint32_t(sizeof(vec3))}}, {s.vbo}, s.ibo);
  s.lods = std::move(w.lods);
  s.has = std::move(w.has);
  nMade++; trisFrom += w.from; trisTo += s.lods[0].count / 3; bytesMade += w.pos.size() * sizeof(vec3) + w.idx.size() * (w.pos.size() < 0xffff ? 2 : 4);
}

} // namespace

void want(const std::shared_ptr<Model>& m, std::vector<ShellPart> parts, float most) {
  static const bool off = std::getenv("SKI_LEGACY_NOSHELLS") != nullptr;   // (dev: every part casts by itself, as before)
  if (!held) { for (const auto& w : waiting) begin(w); waiting.clear(); }
  if (off || !m || m->shell) return;
  auto w = std::make_shared<Work>();
  w->model = m;
  w->shell = m->shell = std::make_shared<ShadowShell>();
  m->shellOf = m.get();
  w->parts = std::move(parts);
  w->most = most;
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
    upload(dev, *w);
  }
}

void finish(gfx::Device& dev) {
  frame(dev, ~size_t(0));
  while (open.load() > 0) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); frame(dev, ~size_t(0)); }
  if (nMade) SL_INFO("shadow shells: %zu models, %zuk triangles -> %zuk, %.1f MB", nMade, trisFrom / 1000, trisTo / 1000, double(bytesMade) / 1048576);
}

} // namespace shells
} // namespace sl
