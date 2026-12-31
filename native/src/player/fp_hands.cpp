// The first-person view model's meshes: see fp_hands.h.
#include "player/fp_hands.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include <algorithm>

namespace sl {
using three::V3;

namespace {
double srgbLin(double c) { c /= 255; return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
// the image drawn into a 256 x 256 canvas (skier.js: getImageData of the texture drawn at 256 px)
std::vector<uint8_t> canvas256(const CpuImage& im) {
  const int S = 256;
  std::vector<uint8_t> out(size_t(S) * S * 4, 0);
  if (im.w <= 0 || im.h <= 0) return out;
  for (int y = 0; y < S; y++)
    for (int x = 0; x < S; x++) {
      int x0 = x * im.w / S, x1 = std::max(x0 + 1, (x + 1) * im.w / S), y0 = y * im.h / S, y1 = std::max(y0 + 1, (y + 1) * im.h / S);
      double acc[4] = {0, 0, 0, 0};
      int n = 0;
      for (int yy = y0; yy < y1 && yy < im.h; yy++)
        for (int xx = x0; xx < x1 && xx < im.w; xx++) {
          const uint8_t* p = &im.rgba[(size_t(yy) * size_t(im.w) + size_t(xx)) * 4];
          for (int k = 0; k < 4; k++) acc[k] += p[k];
          n++;
        }
      for (int k = 0; k < 4; k++) out[(size_t(y) * S + size_t(x)) * 4 + size_t(k)] = uint8_t(std::lround(acc[k] / std::max(1, n)));
    }
  return out;
}
const uint8_t* px256(const std::vector<uint8_t>& c, double u, double v) {
  const int S = 256;
  int x = std::clamp(int(std::floor(u * S)), 0, S - 1), y = std::clamp(int(std::floor(v * S)), 0, S - 1);   // (flipY false)
  return &c[(size_t(y) * S + size_t(x)) * 4];
}

} // namespace

bool fpRigColour(const RigModel& rig, int bone, vec3& out) {
  const Model& md = *rig.body;
  if (rig.skinPrim < 0 || bone < 0) return false;
  const Primitive& P = md.meshes[size_t(rig.skinMesh)].primitives[size_t(rig.skinPrim)];
  if (P.material < 0 || !P.cpuVerts) return false;
  const Material& mat = md.materials[size_t(P.material)];
  const auto opened = md.pixels(mat.baseImage);
  if (!opened) return false;
  const std::vector<uint8_t> px = canvas256(*opened);
  const Skin& sk = md.skins[0];
  int bi = -1;
  for (size_t j = 0; j < sk.joints.size(); j++) if (sk.joints[j] == bone) bi = int(j);
  if (bi < 0) return false;
  struct Bin { int key, n; double r, g, b; };
  std::vector<Bin> bins;
  const std::vector<float>& V = *P.cpuVerts;
  for (size_t i = 0, nv = V.size() / 16; i < nv; i++) {
    const float* q = &V[i * 16];
    double w = 0;
    for (int j = 0; j < 4; j++) if (int(q[8 + j]) == bi) w += q[12 + j];
    if (w < 0.6) continue;
    const uint8_t* p = px256(px, q[6], q[7]);
    int kb = ((p[0] >> 5) << 6) | ((p[1] >> 5) << 3) | (p[2] >> 5);
    auto it = std::find_if(bins.begin(), bins.end(), [&](const Bin& B) { return B.key == kb; });
    if (it == bins.end()) { bins.push_back({kb, 0, 0, 0, 0}); it = bins.end() - 1; }
    it->n++; it->r += srgbLin(p[0]); it->g += srgbLin(p[1]); it->b += srgbLin(p[2]);
  }
  const Bin* best = nullptr;
  for (const Bin& B : bins) if (!best || B.n > best->n) best = &B;
  if (!best || best->n <= 8) return false;
  out = vec3(float(best->r / best->n), float(best->g / best->n), float(best->b / best->n));
  return true;
}

// A sculpted GLB (tools/gear/fp_glove.py) as one mesh per material: the baked occlusion rides in the length of the
// normals and becomes the vertex colour
// (side 1: the right arm, its mirror image built as such: a mirroring matrix would turn it inside out)
static std::shared_ptr<Model> fpPart(gfx::Device& dev, AssetManager& assets, const char* name, std::shared_ptr<Model>& src, int side) {
  ModelLoadOptions o;
  o.keepCpu = true;
  if (!src) src = assets.loadFile(assets.modelPath(name), std::string(name) + "#fp", o);
  const float mx = side ? -1.f : 1.f;
  if (!src || src->meshes.empty()) { SL_WARN("first-person hands: %s missing", name); return nullptr; }
  std::vector<std::pair<Geo, Material>> parts;
  for (const Primitive& P : src->meshes[0].primitives) {
    if (!P.cpuVerts || !P.cpuIdx || P.material < 0) continue;
    const Material& m0 = src->materials[size_t(P.material)];
    Geo g;
    const std::vector<float>& V = *P.cpuVerts;
    for (size_t i = 0, n = V.size() / 8; i < n; i++) {
      const float* q = &V[i * 8];
      const vec3 nn(q[3] * mx, q[4], q[5]);
      const float ao = glm::length(nn);
      g.pos.push_back(vec3(q[0] * mx, q[1], q[2]));
      g.nor.push_back(ao > 1e-4f ? nn / ao : vec3(0, 1, 0));
      g.col.push_back(vec3(std::clamp(ao, 0.f, 1.f)));
      g.uv.push_back(vec2(q[6], q[7]));
    }
    g.idx.assign(P.cpuIdx->begin(), P.cpuIdx->end());
    if (side) for (size_t i = 0; i + 2 < g.idx.size(); i += 3) std::swap(g.idx[i + 1], g.idx[i + 2]);
    Material m;
    m.name = m0.name;
    m.baseColor = m0.baseColor; m.roughness = m0.roughness; m.metallic = 0;
    m.normalTex = m0.normalTex; m.normalScale = 1;
    m.vertexColor = true;
    m.shading = 3;
    parts.push_back({std::move(g), m});
  }
  return parts.empty() ? nullptr : buildModel(dev, parts, name);
}

bool FpHands::load(gfx::Device& dev, AssetManager& assets) {
  tried_ = true;
  for (int s = 0; s < 2; s++) { arm_[s * 2] = fpPart(dev, assets, "fp_glove", src_[0], s); arm_[s * 2 + 1] = fpPart(dev, assets, "fp_sleeve", src_[1], s); }
  for (auto& a : arm_) if (!a) { for (auto& b : arm_) b = nullptr; return false; }
  for (int s = 0; s < 2; s++) open_[s] = fpPart(dev, assets, "fp_hand", src_[2], s);
  return true;
}

void FpHands::setColours(const vec3& glove, const vec3& sleeve) {
  if (!arm_[0]) return;
  auto lum = [](const vec3& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; };
  // (a glove is dark leather whatever the character's texture says: a white one was a blob on white snow)
  vec3 g = glove;
  if (lum(g) > 0.03f) g *= 0.03f / lum(g);
  g = glm::mix(g, vec3(lum(g)), 0.35f);
  g = glm::max(g, vec3(0.012f));
  vec3 acc = sleeve;
  if (lum(acc) > 0.5f || (std::max({acc.x, acc.y, acc.z}) - std::min({acc.x, acc.y, acc.z})) < 0.08f) acc = hexColor("#e8641e");
  for (Model* a : {arm_[0].get(), arm_[1].get(), arm_[2].get(), arm_[3].get(), open_[0].get(), open_[1].get()})
    if (a) for (Material& m : a->materials) {
      if (m.name == "glove") m.baseColor = vec4(g, 1);
      else if (m.name == "guard") m.baseColor = vec4(g * 1.7f + vec3(0.01f), 1);
      else if (m.name == "strap") m.baseColor = vec4(acc, 1);
      else if (m.name == "sleeve") m.baseColor = vec4(glm::min(sleeve, vec3(0.8f)), 1);
    }
}

void FpHands::submit(Renderer& r, const SkierRig::FpView& v, const RigGear* gear) const {
  if (!v.visible) return;
  const glm::dmat4 C = three::compose(V3(0), v.quat, V3(1));
  for (int i = 0; i < 2; i++) {
    const SkierRig::FpHand& H = v.hands[i];
    const glm::dmat4 base = C * three::compose(H.rootP, H.rootQ, V3(1));
    if (v.poles && gear && gear->pole && (i || !v.both)) r.submitModel(*gear->pole, v.pos, mat4(base * gear->poleFit), nullptr, false);
    if (v.poles && gear && gear->pole && i && v.both) r.submitModel(*gear->pole, v.pos, mat4(base * three::compose(V3(-0.017, 0.02, 0.012), three::axisAngle(V3(0, 0, 1), 0.02), V3(1)) * gear->poleFit), nullptr, false);   // (both in the one hand)
    if (!v.arms || !arm_[0]) continue;
    r.submitModel(!v.poles && open_[i] ? *open_[i] : *arm_[i * 2], v.pos, mat4(base), nullptr, false);
    r.submitModel(*arm_[i * 2 + 1], v.pos, mat4(C * three::compose(H.cuffP, H.cuffQ, V3(1))), nullptr, false);
  }
}

} // namespace sl
