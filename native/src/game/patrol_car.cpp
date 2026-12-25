#include "game/patrol_car.h"
#include "core/log.h"
#include "game/shapes.h"
#include "game/vehicles.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <unordered_map>

namespace sl {

namespace {
const dvec3 HINGE(0.841, 0, 1.060);        // (car frame: the front door's hinge line, just inside the wing)
struct Box3 { vec3 lo{1e9f}, hi{-1e9f}; void add(const vec3& p) { lo = glm::min(lo, p); hi = glm::max(hi, p); } };

/// a model of some of m's triangles: the same vertices, its own index list (one level of detail)
std::shared_ptr<Model> part(gfx::Device& dev, const Model& m, const std::vector<std::vector<std::vector<uint32_t>>>& idx, const char* name) {
  auto out = std::make_shared<Model>(m);
  out->name = name;
  out->images.clear();
  for (size_t mi = 0; mi < out->meshes.size(); mi++) {
    std::vector<Primitive> keep;
    for (size_t pi = 0; pi < out->meshes[mi].primitives.size(); pi++) {
      Primitive p = out->meshes[mi].primitives[pi];
      const std::vector<uint32_t>& I = idx[mi][pi];
      if (I.empty()) continue;
      p.ibo = dev.createBuffer(gfx::BufferUsage::Index, I.data(), I.size() * sizeof(uint32_t));
      const uint32_t st = 32;
      p.input = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, st}, {1, 0, 3, gfx::AttribType::Float, false, 12, st}, {2, 0, 2, gfx::AttribType::Float, false, 24, st}}, {p.vbo}, p.ibo);
      p.lods = {{0, uint32_t(I.size())}};
      p.cpuVerts.reset(); p.cpuIdx.reset();
      keep.push_back(p);
    }
    out->meshes[mi].primitives = keep;
  }
  return out;
}
} // namespace

void PatrolModel::build(gfx::Device& dev, const std::shared_ptr<Model>& car, const glm::dmat4& fit) {
  car_ = car; fit_ = fit;
  if (!car) return;
  const Model& m = *car;
  Pose rest;
  m.restPose(rest);
  m.finishPose(rest);
  // which triangle goes where: 0 the body, 1 the door, 2.. the wheels (left / right x front / back)
  std::vector<std::vector<std::vector<uint32_t>>> idx[6];
  for (auto& q : idx) { q.resize(m.meshes.size()); for (size_t i = 0; i < m.meshes.size(); i++) q[i].resize(m.meshes[i].primitives.size()); }
  size_t nDoor = 0, nWheel[4] = {0, 0, 0, 0};
  Box3 wheelB[4];
  for (size_t ni = 0; ni < m.nodes.size(); ni++) {
    const Node& nd = m.nodes[ni];
    if (nd.mesh < 0) continue;
    const mat4& G = rest.global[ni];
    for (size_t pi = 0; pi < m.meshes[size_t(nd.mesh)].primitives.size(); pi++) {
      const Primitive& p = m.meshes[size_t(nd.mesh)].primitives[pi];
      if (!p.cpuVerts || !p.cpuIdx || p.skinned || p.packed || p.hasColor || p.stride != 32) return;   // (another layout: the car stays whole)
      const std::vector<float>& V = *p.cpuVerts;
      const std::vector<uint32_t>& I = *p.cpuIdx;
      const std::string mat = p.material >= 0 && size_t(p.material) < m.materials.size() ? m.materials[size_t(p.material)].name : "";
      const size_t nt = I.size() / 3;
      std::vector<uint8_t> to(nt, 0);
      auto at = [&](size_t i) { const float* v = &V[size_t(I[i]) * 8]; return vec3(G * vec4(v[0], v[1], v[2], 1)); };
      if (mat == "Tyre") {
        for (size_t t = 0; t < nt; t++) {
          const vec3 a = at(t * 3), b = at(t * 3 + 1), c = at(t * 3 + 2), mid = (a + b + c) / 3.f;
          const int k = (mid.x > 0 ? 0 : 1) + (mid.z > 0 ? 0 : 2);
          to[t] = uint8_t(2 + k);
          nWheel[k]++;
          for (const vec3& q : {a, b, c}) wheelB[k].add(vec3(fit * glm::dvec4(q, 1)));
        }
      } else if (mat == "material" || mat == "Glass" || mat == "material_50") {
        // the door is whole pieces of the mesh that lie within the front left door's outline
        std::vector<uint32_t> tri;
        std::vector<std::array<int, 3>> vid;
        std::unordered_map<uint64_t, int> seen;
        std::vector<int> up;
        auto root = [&](int a) { while (up[size_t(a)] != a) { up[size_t(a)] = up[size_t(up[size_t(a)])]; a = up[size_t(a)]; } return a; };
        for (size_t t = 0; t < nt; t++) {
          const vec3 q[3] = {at(t * 3), at(t * 3 + 1), at(t * 3 + 2)};
          bool in = true;
          for (const vec3& c : q) in = in && c.x > 0.5f && c.z > -0.4f && c.z < 1.2f && c.y > 0.2f && c.y < 1.5f;
          if (!in) continue;
          std::array<int, 3> id;
          for (int k = 0; k < 3; k++) {
            const auto g = [](float x) { return uint64_t(int64_t(std::lround(double(x) / 2e-4)) & 0x1fffff); };
            const uint64_t key = (g(q[k].x) << 42) | (g(q[k].y) << 21) | g(q[k].z);
            const auto it = seen.find(key);
            if (it != seen.end()) id[size_t(k)] = it->second;
            else { id[size_t(k)] = int(up.size()); seen.emplace(key, int(up.size())); up.push_back(int(up.size())); }
          }
          const int a = root(id[0]), b = root(id[1]);
          up[size_t(b)] = a;
          up[size_t(root(id[2]))] = root(a);
          tri.push_back(uint32_t(t)); vid.push_back(id);
        }
        std::unordered_map<int, Box3> bounds;
        for (size_t i = 0; i < tri.size(); i++) { Box3& B = bounds[root(vid[i][0])]; for (size_t k = 0; k < 3; k++) B.add(at(size_t(tri[i]) * 3 + k)); }
        for (size_t i = 0; i < tri.size(); i++) {
          const Box3& B = bounds[root(vid[i][0])];
          if (B.hi.x > 0.80f && B.lo.x > 0.58f && B.lo.z > -0.28f && B.hi.z < 1.10f && B.lo.y > 0.24f && B.hi.y < 1.46f) { to[tri[i]] = 1; nDoor++; }
        }
      }
      for (size_t t = 0; t < nt; t++) {
        std::vector<uint32_t>& o = idx[to[t]][size_t(nd.mesh)][pi];
        o.push_back(I[t * 3]); o.push_back(I[t * 3 + 1]); o.push_back(I[t * 3 + 2]);
      }
    }
  }
  bool wheels = true;
  for (int k = 0; k < 4; k++) {
    const vec3 s = wheelB[k].hi - wheelB[k].lo;
    wheels = wheels && nWheel[k] > 200 && std::fabs(s.y - s.z) < 0.08f && s.y > 0.5f && s.y < 0.9f;
    wheelC_[k] = dvec3(wheelB[k].lo + wheelB[k].hi) * 0.5;
  }
  const bool door = nDoor > 5000;
  SL_INFO("police: the patrol car in pieces: door %zu triangles%s, wheels %zu / %zu / %zu / %zu%s", nDoor, door ? "" : " (stays shut)", nWheel[0], nWheel[1], nWheel[2], nWheel[3], wheels ? "" : " (they stay on)");
  if (!door && !wheels) return;
  auto back = [&](int k) { for (size_t i = 0; i < idx[0].size(); i++) for (size_t j = 0; j < idx[0][i].size(); j++) idx[0][i][j].insert(idx[0][i][j].end(), idx[k][i][j].begin(), idx[k][i][j].end()); };
  if (!door) back(1);
  if (!wheels) for (int k = 2; k < 6; k++) back(k);
  body_ = part(dev, m, idx[0], "police_body");
  if (door) door_ = part(dev, m, idx[1], "police_door");
  if (wheels) for (int k = 0; k < 4; k++) wheel_[k] = part(dev, m, idx[2 + k], "police_wheel");
}

void PatrolModel::add(VehicleDraw& vd, const glm::dmat4& M, double dist, double door, double spin, double steer) const {
  if (!car_) return;
  if (!body_ || dist > NEAR) { vd.add(car_.get(), M * fit_, dist > NEAR ? 1 : 0); return; }
  vd.add(body_.get(), M * fit_, 0);
  auto turned = [&](const dvec3& c, const glm::dmat4& R) { return M * glm::translate(glm::dmat4(1), c) * R * glm::translate(glm::dmat4(1), -c) * fit_; };
  if (door_) vd.add(door_.get(), door > 1e-4 ? turned(HINGE, glm::rotate(glm::dmat4(1), -door, dvec3(0, 1, 0))) : M * fit_, 0);
  for (int k = 0; k < 4; k++) if (wheel_[k]) {
    glm::dmat4 R(1);
    if (k < 2) R = glm::rotate(R, steer, dvec3(0, 1, 0));
    vd.add(wheel_[k].get(), turned(wheelC_[k], glm::rotate(R, std::fmod(spin, TAU), dvec3(1, 0, 0))), 0);
  }
}

void PatrolModel::lamps(Renderer& r, Shapes& sh, const glm::dmat4& M, const dvec3& cam, float night, const Lamps& l) const {
  const dvec3 at(M[3]);
  const double d = glm::length(at - cam);
  if (d > 900) return;
  const dvec3 fwd = glm::normalize(dvec3(M[2]));
  const float dk = 0.3f + 0.7f * night;
  auto world = [&](double x, double y, double z) { return dvec3(M * glm::dvec4(x, y, z, 1)); };
  auto halo = [&](const dvec3& p, const vec3& col, float size, float a) {
    const dvec3 e = cam - p;
    const double q = glm::length(e);
    if (a < 0.004f || q < 1e-3) return;
    Particle g;
    g.pos = p + e / q * 0.12; g.size = size; g.seed = 1; g.color = vec4(col, std::min(1.f, a)); g.soft = 0.1f; g.kind = 3;
    r.addParticle(g);
  };
  if (l.blue) {
    // two quick flashes on one side, two on the other
    const double q = std::fmod(l.t, 0.92);
    auto flash = [&](double t0) {
      double k = 0;
      for (double s : {t0, t0 + 0.13}) if (q >= s) { const double e = q - s; k = std::max(k, e < 0.055 ? 1.0 : std::exp(-(e - 0.055) * 38)); }
      return float(k);
    };
    const float on[2] = {flash(0.0), flash(0.46)};
    const vec3 BLUE(0.03f, 0.13f, 1.0f);
    for (int s = 0; s < 2; s++) {
      const double x = s ? -0.458 : 0.426;   // (the domes of the bar, right and left)
      const dvec3 p = world(x, 1.575, -0.012);
      if (d < 120) {
        // the strip of diodes in the dome
        mat4 L = mat4(glm::dmat4(glm::dmat3(M))) * glm::translate(mat4(1), vec3(0, -0.026f, 0)) * glm::scale(mat4(1), vec3(0.165f, 0.050f, 0.160f));
        sh.oriented(r, Shapes::Kind::Box, p, L, on[s] > 0.3f ? vec4(0.12f, 0.30f, 1.0f, 1) : vec4(0.02f, 0.04f, 0.16f, 1), on[s] > 0.3f ? 11.f : 0.2f, false);
      }
      halo(p, vec3(0.16f, 0.36f, 1.0f), 0.34f + 0.10f * on[s], on[s] * (0.30f + 0.35f * dk));
      if (d < 110 && on[s] > 0.05f) {
        PointLight L;
        L.pos = p + dvec3(0, 0.35, 0) + (s ? -1.0 : 1.0) * 0.25 * glm::normalize(dvec3(M[0]));
        L.color = BLUE * on[s] * (30.f + 150.f * night); L.range = 20;
        r.addLight(L);
      }
    }
  }
  if (l.head) {
    const double face = glm::dot(fwd, glm::normalize(cam - at + dvec3(1e-6)));
    for (double x : {-0.70, 0.70}) halo(world(x, 0.67, 2.20), vec3(1, 0.90f, 0.74f), 0.24f, 0.32f * dk * float(smoothstep(0.17, 0.6, face)));
    if (d < 160 && night > 0.15f) {
      PointLight L;
      L.pos = world(0, 0.70, 2.55); L.dir = glm::normalize(vec3(glm::dmat3(M) * dvec3(0, -0.13, 1)));
      L.color = vec3(1.0f, 0.95f, 0.86f) * 230.f * night; L.range = 42; L.cosOuter = std::cos(0.5f); L.cosInner = std::cos(0.26f);
      r.addLight(L);
    }
  }
  if (l.brake || (l.head && night > 0.15f)) {
    const double face = -glm::dot(fwd, glm::normalize(cam - at + dvec3(1e-6)));
    for (double x : {-0.70, 0.70}) halo(world(x, 0.86, -2.36), vec3(1, 0.05f, 0.012f), 0.22f, (l.brake ? 0.52f : 0.16f) * dk * float(smoothstep(0.17, 0.6, face)));
  }
}

} // namespace sl
