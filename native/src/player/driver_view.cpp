#include "player/driver_view.h"
#include "player/skier_rig.h"
#include <algorithm>
#include <cstdlib>

namespace sl {

float DriverView::share(double down) {
  const double t = std::clamp((down - 0.42) / 0.2, 0.0, 1.0);
  return float(t * t * (3 - 2 * t));
}

void DriverView::clear(gfx::Device& dev) {
  for (auto& m : {arms, body})
    if (m) for (auto& mesh : m->meshes) for (auto& p : mesh.primitives) if (p.skinned) dev.destroy(p.ibo);
  arms.reset(); body.reset(); of = nullptr;
}

bool DriverView::make(gfx::Device& dev, const Model& m, const RigModel& rig) {
  if (of == &m) return ok();
  clear(dev);
  of = &m;
  if (m.skins.empty()) return false;
  // the joints from the upper arms down
  const std::vector<int>& joints = m.skins[0].joints;
  std::vector<uint8_t> isArm(joints.size(), 0);
  for (int b : {rig.b[RigModel::lArm], rig.b[RigModel::rArm]}) {
    if (b < 0) return false;
    for (int n : rig.below[size_t(b)])
      for (size_t j = 0; j < joints.size(); j++) if (joints[j] == n) isArm[j] = 1;
  }
  auto A = std::make_shared<Model>(m), B = std::make_shared<Model>(m);
  bool any = false;
  for (size_t mi = 0; mi < m.meshes.size(); mi++)
    for (size_t pi = 0; pi < m.meshes[mi].primitives.size(); pi++) {
      const Primitive& p = m.meshes[mi].primitives[pi];
      if (!p.skinned || !p.cpuVerts || !p.cpuIdx || p.stride != 64) continue;
      const std::vector<float>& V = *p.cpuVerts;
      const std::vector<uint32_t>& I = *p.cpuIdx;
      std::vector<uint32_t> part[2];
      for (size_t t = 0; t + 2 < I.size(); t += 3) {
        float w = 0;
        for (int k = 0; k < 3; k++) {
          const float* v = &V[size_t(I[t + size_t(k)]) * 16];
          for (int q = 0; q < 4; q++) { const size_t j = size_t(v[8 + q] + 0.5f); if (j < isArm.size() && isArm[j]) w += v[12 + q]; }
        }
        auto& d = part[w >= 1.5f ? 0 : 1];
        d.push_back(I[t]); d.push_back(I[t + 1]); d.push_back(I[t + 2]);
      }
      if (part[0].empty() || part[1].empty()) return false;
      for (int h = 0; h < 2; h++) {
        Primitive& o = (h == 0 ? A : B)->meshes[mi].primitives[pi];
        const uint32_t st = 64;
        o.ibo = dev.createBuffer(gfx::BufferUsage::Index, part[h].data(), part[h].size() * sizeof(uint32_t));
        o.input = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, st}, {1, 0, 3, gfx::AttribType::Float, false, 12, st}, {2, 0, 2, gfx::AttribType::Float, false, 24, st},
                                         {3, 0, 4, gfx::AttribType::Float, false, 32, st}, {4, 0, 4, gfx::AttribType::Float, false, 48, st}}, {o.vbo}, o.ibo);
        o.lods.assign(1, Primitive::Lod{0, uint32_t(part[h].size())});
        o.cpuVerts.reset(); o.cpuIdx.reset();
      }
      any = true;
    }
  if (!any) return false;
  // (debug SKI_LEGACY_BODYMASK: the arms glow green, the body magenta, so a picture says how much of it they cover)
  if (std::getenv("SKI_LEGACY_BODYMASK"))
    for (int h = 0; h < 2; h++)
      for (Material& q : (h == 0 ? A : B)->materials) {
        q.baseTex = q.mrTex = q.normalTex = q.emissiveTex = gfx::Texture{};
        q.baseColor = vec4(0, 0, 0, 1); q.metallic = 0; q.roughness = 1;
        q.emissive = h == 0 ? vec3(0, 1, 0) : vec3(1, 0, 1);
      }
  arms = A; body = B;
  return true;
}
} // namespace sl
