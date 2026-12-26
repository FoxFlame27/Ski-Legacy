// (debug: SKI_LEGACY_DEBUG=standcheck, with --autotest) What is drawn against what stops and carries you, over the whole
// resort: every upright face at body height must stand behind its solid shape (else half of you is inside the wall), every
// level face you can stand on must be the walked ground (else your feet are inside it). By model, the worst first.
#include "core/log.h"
#include "world/resort.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <zstd.h>

namespace sl {
namespace {
struct Solids {
  const std::vector<Collider>& cols;
  std::unordered_map<int64_t, std::vector<int>> grid;
  static int64_t key(double x, double z) { return (int64_t(std::floor(x / 8)) << 32) ^ (int64_t(std::floor(z / 8)) & 0xffffffff); }
  explicit Solids(const std::vector<Collider>& c) : cols(c) {
    for (size_t i = 0; i < c.size(); i++) {
      const double r = (c[i].r >= 0 ? c[i].r : std::hypot(c[i].hw, c[i].hd)) + 1.5;
      for (double x = std::floor((c[i].x - r) / 8) * 8; x <= c[i].x + r; x += 8)
        for (double z = std::floor((c[i].z - r) / 8) * 8; z <= c[i].z + r; z += 8) grid[key(x + 1, z + 1)].push_back(int(i));
    }
  }
  /// metres outside the nearest solid shape that stops someone whose feet are at y (negative: inside one)
  double dist(double x, double z, double y) const {
    auto it = grid.find(key(x, z));
    double best = 1e9;
    if (it != grid.end()) for (int i : it->second) {
      const Collider& c = cols[size_t(i)];
      if (c.top < 1e29 && y > c.top) continue;
      const double dx = x - c.x, dz = z - c.z;
      double d;
      if (c.r >= 0) d = std::hypot(dx, dz) - c.r;
      else {
        const double cs = std::cos(c.rot), sn = std::sin(c.rot), ax = std::fabs(dx * cs + dz * sn) - c.hw, az = std::fabs(-dx * sn + dz * cs) - c.hd;
        d = ax > 0 && az > 0 ? std::hypot(ax, az) : std::max(ax, az);
      }
      best = std::min(best, d);
    }
    return best;
  }
};
}

void Resort::standCheck(const std::vector<Collider>& cols, const std::function<double(double, double, double)>& walk) const {
  const Solids S(cols);
  struct Row { size_t walls = 0, floors = 0, objects = 0; double worst = 0, deep = 0; dvec3 at{0}, atF{0}; dvec3 lo{1e9}, hi{-1e9}; std::map<std::pair<int, int>, char> wc, fc; };
  std::map<std::string, Row> rows;
  auto tri = [&](const std::string& what, const dvec3& a, const dvec3& b, const dvec3& c, const glm::dmat4* inv, bool wallsToo) {
    const dvec3 n = glm::cross(b - a, c - a);
    const double area = glm::length(n) / 2;
    if (area < 0.004) return;
    const double up = n.y / (2 * area);
    const bool wall = std::fabs(up) < 0.6, floor = std::fabs(up) > 0.85 && area > 0.03;
    if ((!wall || !wallsToo) && !floor) return;
    const double g0 = walk((a.x + b.x + c.x) / 3, (a.z + b.z + c.z) / 3, 1e9), lo = std::min(a.y, std::min(b.y, c.y)), hi = std::max(a.y, std::max(b.y, c.y));
    if (hi < g0 - 3 || lo > g0 + 5) return;
    const double E = std::max(glm::length(b - a), std::max(glm::length(c - a), glm::length(c - b)));
    const int N = std::clamp(int(std::ceil(E / 0.3)), 1, 80);
    for (int i = 0; i <= N; i++) for (int j = 0; i + j <= N; j++) {
      const dvec3 p = a + (b - a) * (double(i) / N) + (c - a) * (double(j) / N);
      if (wall) {
        const double g = walk(p.x, p.z, p.y + 0.3), h = p.y - g;
        if (h < 0.45 || h > 1.65) continue;
        const double d = S.dist(p.x, p.z, g + 0.02);
        if (d < 0.10) continue;
        bool reach = false;   // (can somebody stand so close that the body is in it?)
        for (int k = 0; k < 8 && !reach; k++) reach = S.dist(p.x + 0.25 * std::cos(k * 0.7854), p.z + 0.25 * std::sin(k * 0.7854), g + 0.02) >= 0.35;
        if (!reach) continue;
        Row& r = rows[what];
        if (!r.wc.emplace(std::pair<int, int>{int(std::floor(p.x * 2)), int(std::floor(p.z * 2))}, 1).second) continue;
        r.walls++;
        if (inv) { const dvec3 q = dvec3(*inv * glm::dvec4(p, 1)); r.lo = glm::min(r.lo, q); r.hi = glm::max(r.hi, q); }
        if (std::min(d, 9.0) > r.worst) { r.worst = std::min(d, 9.0); r.at = p; }
      } else {
        const double g = walk(p.x, p.z, p.y + 0.3), h = p.y - g;
        if (h < 0.08 || h > 0.9 || S.dist(p.x, p.z, g + 0.02) < 0.25) continue;
        Row& r = rows[what];
        if (!r.fc.emplace(std::pair<int, int>{int(std::floor(p.x * 2)), int(std::floor(p.z * 2))}, 1).second) continue;
        r.floors++;
        if (h > r.deep) { r.deep = h; r.atF = p; }
      }
    }
  };
  size_t nObj = 0;
  auto model = [&](const std::string& what, const Model& m, const glm::dmat4& M) {
    const glm::dmat4 inv = glm::inverse(M);
    nObj++;
    std::vector<glm::dmat4> G(m.nodes.size());
    std::function<void(int, const glm::dmat4&)> walkNode = [&](int i, const glm::dmat4& P) {
      const Node& nd = m.nodes[size_t(i)];
      const glm::dmat4 L = P * glm::translate(glm::dmat4(1), dvec3(nd.t)) * glm::dmat4(glm::mat4_cast(nd.r)) * glm::scale(glm::dmat4(1), dvec3(nd.s));
      if (nd.mesh >= 0) for (const Primitive& pr : m.meshes[size_t(nd.mesh)].primitives) {
        if (!pr.cpuVerts || !pr.cpuIdx || pr.skinned) continue;
        const std::vector<float>& v = *pr.cpuVerts;
        auto at = [&](uint32_t k) { return dvec3(L * glm::dvec4(v[size_t(k) * 8], v[size_t(k) * 8 + 1], v[size_t(k) * 8 + 2], 1)); };
        for (size_t t = 0; t + 2 < pr.cpuIdx->size(); t += 3) tri(what, at((*pr.cpuIdx)[t]), at((*pr.cpuIdx)[t + 1]), at((*pr.cpuIdx)[t + 2]), &inv, true);
      }
      for (int c : nd.children) walkNode(c, L);
    };
    for (int r : m.roots) walkNode(r, M);
  };
  for (const PropSet& ps : props_) {
    if (!ps.model || ps.model->bmax.y - ps.model->bmin.y < 0.3f) continue;
    const std::string& nm = ps.model->name;
    if (nm.rfind("trees/", 0) == 0 || nm.find("spruce") != std::string::npos || nm == "fir") continue;   // (trunks and boughs: Player::collide)
    for (const Cell& c : ps.cells) for (const glm::dmat4& M0 : c.inst) model(nm.empty() ? ps.what : nm, *ps.model, glm::translate(glm::dmat4(1), c.origin) * M0);
  }
  for (const Placed& p : stations_) if (p.model) model("station " + p.model->name, *p.model, glm::translate(glm::dmat4(1), p.pos) * glm::dmat4(p.local));
  std::vector<uint8_t> raw;
  for (const Chunk& c : chunks_) {
    raw.resize(c.raw);
    if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), c.packed.data(), c.packed.size()))) continue;
    auto vert = [&](uint32_t i) { vec3 q; std::memcpy(&q, raw.data() + size_t(i) * 28, 12); return c.origin + dvec3(q); };
    const uint8_t* ib = raw.data() + c.verts * 28;
    for (size_t t = 0; t < c.tris; t++) {
      uint32_t i0, i1, i2;
      if (c.i16) { const uint16_t* s = reinterpret_cast<const uint16_t*>(ib) + t * 3; i0 = s[0]; i1 = s[1]; i2 = s[2]; }
      else { const uint32_t* s = reinterpret_cast<const uint32_t*>(ib) + t * 3; i0 = s[0]; i1 = s[1]; i2 = s[2]; }
      tri(c.what, vert(i0), vert(i1), vert(i2), nullptr, true);
    }
  }
  std::vector<std::pair<std::string, const Row*>> v;
  size_t W = 0, F = 0;
  for (auto& [k, r] : rows) { v.push_back({k, &r}); W += r.walls; F += r.floors; }
  std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second->walls + a.second->floors > b.second->walls + b.second->floors; });
  SL_INFO("[standcheck] walls: %zu things looked at; you could stand in %zu half-metre cells of wall, your feet in %zu cells of floor", nObj, W, F);
  for (size_t i = 0; i < std::min<size_t>(v.size(), 90); i++) {
    const Row& r = *v[i].second;
    SL_INFO("[standcheck]   %-40.70s wall cells %4zu (%.2f m at %.1f, %.1f; own box x %.1f..%.1f z %.1f..%.1f), floor cells %4zu (%.2f m at %.1f, %.1f)", v[i].first.c_str(), r.walls, r.worst, r.at.x, r.at.z,
            r.lo.x > 1e8 ? 0 : r.lo.x, r.hi.x < -1e8 ? 0 : r.hi.x, r.lo.z > 1e8 ? 0 : r.lo.z, r.hi.z < -1e8 ? 0 : r.hi.z, r.floors, r.deep, r.atF.x, r.atF.z);
  }
}

// (world/solid_map) what is drawn over a square: the placed models and the baked meshes, their triangles fed in world space
SolidMap::Source Resort::solidSources(const dvec2& lo, const dvec2& hi) const {
  struct Item { std::shared_ptr<Model> m; glm::dmat4 M; bool big; };
  auto items = std::make_shared<std::vector<Item>>();
  auto touches = [&](const Model& m, const glm::dmat4& M) {
    double x0 = 1e30, x1 = -1e30, z0 = 1e30, z1 = -1e30;
    for (int k = 0; k < 8; k++) {
      const dvec3 q = dvec3(M * glm::dvec4(k & 1 ? m.bmax.x : m.bmin.x, k & 2 ? m.bmax.y : m.bmin.y, k & 4 ? m.bmax.z : m.bmin.z, 1));
      x0 = std::min(x0, q.x); x1 = std::max(x1, q.x); z0 = std::min(z0, q.z); z1 = std::max(z1, q.z);
    }
    return x1 >= lo.x && x0 <= hi.x && z1 >= lo.y && z0 <= hi.y;
  };
  for (const PropSet& ps : props_) {
    if (!ps.model) continue;
    const std::string& nm = ps.model->name;
    if (nm.rfind("trees/", 0) == 0 || nm.find("spruce") != std::string::npos || nm == "fir") continue;   // (trunks and boughs: Player::collide)
    for (const Cell& c : ps.cells) {
      if (c.bmax.x < lo.x - 40 || c.bmin.x > hi.x + 40 || c.bmax.z < lo.y - 40 || c.bmin.z > hi.y + 40) continue;
      for (const glm::dmat4& M0 : c.inst) {
        const glm::dmat4 M = glm::translate(glm::dmat4(1), c.origin) * M0;
        if (touches(*ps.model, M)) items->push_back({ps.model, M, nm.rfind("village/", 0) == 0});
      }
    }
  }
  for (const Placed& p : stations_) if (p.model) {
    const glm::dmat4 M = glm::translate(glm::dmat4(1), p.pos) * glm::dmat4(p.local);
    if (touches(*p.model, M)) items->push_back({p.model, M, false});
  }
  auto meshes = std::make_shared<std::vector<const Chunk*>>();
  for (const Chunk& c : chunks_) if (c.shadow && c.bmax.x >= lo.x && c.bmin.x <= hi.x && c.bmax.z >= lo.y && c.bmin.z <= hi.y) meshes->push_back(&c);
  SolidMap::Source out;
  out.feed = [items, meshes](const SolidMap::Sink& sink) {
    for (const Item& it : *items) {
      const Model& m = *it.m;
      std::function<void(int, const glm::dmat4&)> node = [&](int i, const glm::dmat4& P) {
        const Node& nd = m.nodes[size_t(i)];
        const glm::dmat4 L = P * glm::translate(glm::dmat4(1), dvec3(nd.t)) * glm::dmat4(glm::mat4_cast(nd.r)) * glm::scale(glm::dmat4(1), dvec3(nd.s));
        if (nd.mesh >= 0) for (const Primitive& pr : m.meshes[size_t(nd.mesh)].primitives) {
          if (!pr.solid || (pr.material >= 0 && size_t(pr.material) < m.materials.size() && m.materials[size_t(pr.material)].alpha == Material::Alpha::Blend)) continue;
          std::vector<dvec3> w(pr.solid->p.size());
          for (size_t k = 0; k < w.size(); k++) w[k] = dvec3(L * glm::dvec4(dvec3(pr.solid->p[k]), 1));
          const auto& id = pr.solid->i;
          for (size_t t = 0; t + 2 < id.size(); t += 3) sink(w[id[t]], w[id[t + 1]], w[id[t + 2]], it.big);
        }
        for (int c : nd.children) node(c, L);
      };
      for (int r : m.roots) node(r, it.M);
    }
    std::vector<uint8_t> raw;
    for (const Chunk* c : *meshes) {
      raw.resize(c->raw);
      if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), c->packed.data(), c->packed.size()))) continue;
      auto vert = [&](uint32_t i) { vec3 q; std::memcpy(&q, raw.data() + size_t(i) * 28, 12); return c->origin + dvec3(q); };
      const uint8_t* ib = raw.data() + c->verts * 28;
      for (size_t t = 0; t < c->tris; t++) {
        uint32_t i0, i1, i2;
        if (c->i16) { const uint16_t* s = reinterpret_cast<const uint16_t*>(ib) + t * 3; i0 = s[0]; i1 = s[1]; i2 = s[2]; }
        else { const uint32_t* s = reinterpret_cast<const uint32_t*>(ib) + t * 3; i0 = s[0]; i1 = s[1]; i2 = s[2]; }
        sink(vert(i0), vert(i1), vert(i2), false);
      }
    }
  };
  return out;
}

std::vector<Resort::Thing> Resort::oneOfEach() const {
  std::vector<Thing> out;
  std::map<std::string, int> n;
  for (const PropSet& ps : props_) {
    if (!ps.model || ps.model->bmax.y - ps.model->bmin.y < 0.6f) continue;
    const std::string& nm = ps.model->name.empty() ? ps.what : ps.model->name;
    if (nm.rfind("trees/", 0) == 0 || nm.find("spruce") != std::string::npos || nm == "fir") continue;
    for (const Cell& c : ps.cells) for (const glm::dmat4& M0 : c.inst) {
      if (n[nm] >= 3) break;
      const glm::dmat4 M = glm::translate(glm::dmat4(1), c.origin) * M0;
      const dvec3 mid = dvec3(M * glm::dvec4(dvec3(ps.model->bmin + ps.model->bmax) * 0.5, 1)), e = dvec3(ps.model->bmax - ps.model->bmin) * 0.5;
      const double r = std::hypot(e.x, e.z) * glm::length(dvec3(M[0]));
      if (r > 40) continue;
      n[nm]++;
      out.push_back({nm, mid.x, mid.z, r});
    }
  }
  return out;
}
} // namespace sl
