#include "game/cabin.h"
#include "gfx/gfx.h"
#include "player/car_seat.h"
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {
namespace {
CabinShape shape(float halfW, float belt, float roof, float wsLow, float wsTop, float rwTop, float rwLow, float bPillar, vec3 head = vec3(0.34f, 0.335f, 0.325f), float glassRoof = 0) {
  CabinShape s;
  static const float adapt = std::getenv("SKI_LEGACY_CABADAPT") ? float(std::atof(std::getenv("SKI_LEGACY_CABADAPT"))) : 3.4f;   // (2.1: in the shade of a house the whole dashboard was black)
  s.a = vec4(halfW, belt, roof, adapt);   // (.w: the eye gets used to the shade in a car: at 1 every cabin was a black hole beside the snow outside)
  s.b = vec4(wsLow, wsTop, rwTop, rwLow); s.c = vec4(head, bPillar); s.d = vec4(0, 0, 0, glassRoof);
  return s;
}
// the two outer mirrors (the left one's box, its twin mirrored) and the one under the roof
std::vector<CabinMirror> glasses(int matO, const vec3& lo, const vec3& hi, int matI, const vec3& li, const vec3& hI) {
  return {{lo, hi, matO}, {vec3(-hi.x, lo.y, lo.z), vec3(-lo.x, hi.y, hi.z), matO}, {li, hI, matI}};
}
constexpr CabClass P = CabClass::Plastic, L = CabClass::Leather, F = CabClass::Fabric, M = CabClass::Metal, G = CabClass::Gloss, A = CabClass::Auto, N = CabClass::Paint;
const vec3 DARK(0.085f, 0.085f, 0.089f);
const std::vector<CabinSpec>& specs() {
  static const std::vector<CabinSpec> S = {
    {"car_vw_golf_gti", shape(0.77f, 0.97f, 1.42f, 1.02f, 0.05f, -1.30f, -1.80f, -0.42f, DARK), {}, glasses(1, vec3(0.860f, 0.944f, 0.485f), vec3(1.030f, 1.070f, 0.542f), 1, vec3(-0.122f, 1.203f, 0.350f), vec3(0.122f, 1.272f, 0.358f))},
    {"car_vw_golf_gti_full", shape(0.77f, 0.97f, 1.42f, 1.02f, 0.05f, -1.30f, -1.80f, -0.42f, DARK), {{24, F}, {23, F}, {26, F}, {34, F}, {16, P}, {15, P}, {7, G}, {6, G}, {21, L}}, glasses(1, vec3(0.860f, 0.944f, 0.485f), vec3(1.030f, 1.070f, 0.542f), 1, vec3(-0.122f, 1.203f, 0.350f), vec3(0.122f, 1.272f, 0.358f))},
    {"car_tesla_m3", shape(0.81f, 0.92f, 1.40f, 1.45f, 0.28f, -1.20f, -1.90f, -0.40f, vec3(0.30f, 0.30f, 0.295f), 1.0f), {{14, L}, {15, F}, {1, P}, {17, F}, {16, P}, {6, M}, {5, G}}, glasses(5, vec3(0.873f, 0.930f, 0.622f), vec3(1.025f, 1.046f, 0.681f), 5, vec3(-0.106f, 1.207f, 0.325f), vec3(0.106f, 1.262f, 0.331f))},
    {"car_tesla_m3_full", shape(0.81f, 0.92f, 1.40f, 1.45f, 0.28f, -1.20f, -1.90f, -0.40f, vec3(0.30f, 0.30f, 0.295f), 1.0f), {{14, L}, {15, F}, {1, P}, {17, F}, {16, P}, {6, M}, {5, G}}, glasses(5, vec3(0.873f, 0.930f, 0.622f), vec3(1.025f, 1.046f, 0.681f), 5, vec3(-0.106f, 1.207f, 0.325f), vec3(0.106f, 1.262f, 0.331f))},
    {"car_bmw_x3", shape(0.82f, 1.10f, 1.61f, 1.00f, 0.08f, -1.55f, -1.97f, -0.45f), {{8, P}, {3, P}, {24, F}, {20, L}, {23, L}, {21, P}, {1, P}, {7, P}, {22, P}, {25, P}}, glasses(6, vec3(0.881f, 1.109f, 0.476f), vec3(1.068f, 1.265f, 0.538f), 6, vec3(-0.112f, 1.385f, 0.373f), vec3(0.122f, 1.444f, 0.382f)),
     {}, true, -1, "bmw", 8, vec3(-0.15f, 1.36f, 0.35f), vec3(0.16f, 1.4515f, 0.45f), 0.4271f, 0.1680f, -1, {"_Baked_FrontDoor", "_Baked_BackDoor", "_Baked_FrontSeat", "_Baked_BackSeat", "_Baked_Torpeda", "_Baked_Tonel", "_Baked_Potolok", "_Baked_SideStoyka"}},
    {"car_toyota_gr_yaris", shape(0.75f, 0.90f, 1.37f, 1.05f, 0.05f, -1.25f, -1.65f, -0.50f, DARK), {{14, P}, {9, F}, {4, N}, {5, P}, {21, P}, {10, F}, {23, N}}, glasses(5, vec3(0.803f, 0.983f, 0.439f), vec3(0.966f, 1.115f, 0.531f), 5, vec3(-0.118f, 1.195f, 0.308f), vec3(0.130f, 1.255f, 0.376f))},
    {"car_audi_rs6", shape(0.79f, 0.95f, 1.42f, 1.04f, 0.34f, -1.70f, -2.08f, -0.40f, DARK), {{15, A}, {20, P}, {13, P}, {19, F}, {18, F}, {3, P}}, glasses(15, vec3(0.846f, 0.963f, 0.525f), vec3(1.058f, 1.102f, 0.607f), 15, vec3(-0.121f, 1.199f, 0.468f), vec3(0.124f, 1.264f, 0.505f))},
    {"car_audi_rs6_full", shape(0.79f, 0.95f, 1.42f, 1.04f, 0.34f, -1.70f, -2.08f, -0.40f, DARK), {{15, A}, {20, P}, {13, P}, {19, F}, {18, F}, {3, P}}, glasses(15, vec3(0.846f, 0.963f, 0.525f), vec3(1.058f, 1.102f, 0.607f), 15, vec3(-0.121f, 1.199f, 0.468f), vec3(0.124f, 1.264f, 0.505f))},
    {"car_mercedes_gls", shape(0.80f, 1.17f, 1.76f, 1.22f, 0.32f, -2.05f, -2.30f, -0.45f, DARK), {{7, L}, {0, A}, {3, A}, {4, A}, {5, A}, {13, N}, {11, N}}, glasses(0, vec3(0.868f, 1.194f, 0.720f), vec3(1.048f, 1.342f, 0.794f), 3, vec3(-0.113f, 1.488f, 0.652f), vec3(0.110f, 1.551f, 0.695f))},
    {"car_audi_etron_gt", shape(0.80f, 0.95f, 1.36f, 0.96f, 0.20f, -1.05f, -1.78f, -0.48f, vec3(0.24f, 0.242f, 0.25f)), {{7, L}, {4, P}, {9, L}, {1, P}, {6, F}, {5, G}, {23, P}, {14, P}, {0, P}, {3, G}, {19, P}}, glasses(14, vec3(0.875f, 0.936f, 0.461f), vec3(1.059f, 1.029f, 0.525f), 4, vec3(-0.117f, 1.157f, 0.414f), vec3(0.095f, 1.220f, 0.478f))},
    {"car_porsche_taycan", shape(0.80f, 0.88f, 1.27f, 1.05f, 0.40f, -1.35f, -1.96f, -0.48f, DARK), {{6, P}, {5, N}, {0, P}, {8, P}}, glasses(0, vec3(0.889f, 0.883f, 0.452f), vec3(1.066f, 1.001f, 0.525f), 6, vec3(-0.097f, 1.144f, 0.362f), vec3(0.113f, 1.210f, 0.438f)), {}, true, -1, "taycan", 6, vec3(-0.16f, 1.10f, 0.30f), vec3(0.17f, 1.2125f, 0.60f), 0.384f, 0.1655f, 0},
    {"car_mercedes_sls", shape(0.80f, 0.76f, 1.20f, 0.45f, -0.11f, -1.12f, -1.45f, -0.80f, DARK), {{23, P}, {39, P}, {28, P}, {26, N}, {7, N}, {38, M}, {18, M}, {21, M}, {10, P}, {20, L}, {6, P}}, glasses(42, vec3(0.863f, 0.911f, -0.144f), vec3(1.023f, 1.027f, -0.074f), 42, vec3(-0.110f, 1.048f, -0.038f), vec3(0.109f, 1.108f, -0.032f)), {{38, vec4(0.52f, 0.525f, 0.54f, 0.36f)}, {39, vec4(0.03f, 0.03f, 0.032f, 0.7f)}}, false, 34},
    {"car_lamborghini_huracan", shape(0.76f, 0.72f, 1.12f, 1.25f, 0.20f, -0.62f, -0.80f, -0.58f, DARK), {{9, L}, {10, L}, {14, P}, {23, P}, {26, N}, {15, P}, {12, G}, {25, P}, {30, P}, {8, L}}, glasses(15, vec3(0.922f, 0.785f, 0.462f), vec3(1.102f, 0.894f, 0.558f), 15, vec3(-0.101f, 1.000f, 0.443f), vec3(0.109f, 1.054f, 0.486f))},
  };
  return S;
}
std::string lower(std::string s) { for (char& c : s) c = char(std::tolower(uint8_t(c))); return s; }

// ------------------------------------------------------------------------------------------- the grain, drawn by procedure
// 512 x 512 for 6 cm of surface (8.5 texels a mm), every map tiling: RG the slopes of this material's own grain, BA
// those of the headlining's knit.
constexpr int GN = 512;
float h2(int x, int y, int k) { uint32_t n = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(k) * 2246822519u; n = (n ^ (n >> 13)) * 1274126177u; return float((n ^ (n >> 16)) & 0xffffff) / 16777215.f; }
float vnoise(float x, float y, int per, int k) {
  const int ix = int(std::floor(x)), iy = int(std::floor(y));
  float fx = x - float(ix), fy = y - float(iy);
  fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
  auto w = [&](int a) { return ((a % per) + per) % per; };
  const float a = h2(w(ix), w(iy), k), b = h2(w(ix + 1), w(iy), k), c = h2(w(ix), w(iy + 1), k), d = h2(w(ix + 1), w(iy + 1), k);
  return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}
// pebbles: cells of n across, their rounded tops, narrow valleys between
std::vector<float> pebbles(int n, float valley, int seed) {
  std::vector<vec2> pt(size_t(n * n));
  for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) pt[size_t(j * n + i)] = vec2(h2(i, j, seed), h2(i, j, seed + 7)) * 0.8f + 0.1f;
  std::vector<float> h(size_t(GN * GN));
  for (int y = 0; y < GN; y++) for (int x = 0; x < GN; x++) {
    const vec2 p(float(x) * float(n) / GN, float(y) * float(n) / GN);
    const int ci = int(p.x), cj = int(p.y);
    float f1 = 9, f2 = 9;
    for (int dj = -1; dj <= 1; dj++) for (int di = -1; di <= 1; di++) {
      const vec2 q = vec2(float(ci + di), float(cj + dj)) + pt[size_t(((cj + dj + n) % n) * n + (ci + di + n) % n)] - p;
      const float d = std::sqrt(q.x * q.x + q.y * q.y);
      if (d < f1) { f2 = f1; f1 = d; } else if (d < f2) f2 = d;
    }
    const float e = std::clamp((f2 - f1) / valley, 0.f, 1.f);
    h[size_t(y * GN + x)] = 1 - (1 - e) * (1 - e);
  }
  return h;
}
void slopes(const std::vector<float>& h, float gain, std::vector<uint8_t>& px, int ch) {
  auto at = [&](int x, int y) { return h[size_t(((y + GN) % GN) * GN + (x + GN) % GN)]; };
  for (int y = 0; y < GN; y++) for (int x = 0; x < GN; x++) {
    const float sx = (at(x - 1, y) - at(x + 1, y)) * gain, sy = (at(x, y - 1) - at(x, y + 1)) * gain;
    uint8_t* p = &px[size_t(y * GN + x) * 4 + size_t(ch)];
    p[0] = uint8_t(std::clamp(sx * 127.f + 127.5f, 0.f, 255.f)); p[1] = uint8_t(std::clamp(sy * 127.f + 127.5f, 0.f, 255.f));
  }
}
std::vector<float> knit() {
  std::vector<float> h(size_t(GN * GN));
  constexpr int C = 44, R = 60;   // (stitches across 6 cm)
  for (int y = 0; y < GN; y++) for (int x = 0; x < GN; x++) {
    const float u = float(x) * C / GN, v = float(y) * R / GN, fu = u - std::floor(u), s = std::fabs(fu * 2 - 1);
    const float w = v + 0.45f * s, a = 0.5f + 0.5f * std::cos(w * 6.2831853f), leg = 1 - (s * 2 - 1) * (s * 2 - 1);
    h[size_t(y * GN + x)] = a * leg * 0.8f + 0.2f * vnoise(float(x) * 64 / GN, float(y) * 64 / GN, 64, 5);
  }
  return h;
}
gfx::Texture grain(gfx::Device& dev, CabClass c) {
  static gfx::Texture tex[8];
  static std::vector<float> kn;
  if (c == CabClass::Auto || c == CabClass::Paint) c = CabClass::Plastic;
  gfx::Texture& t = tex[size_t(c)];
  if (t) return t;
  if (kn.empty()) kn = knit();
  std::vector<float> h(size_t(GN * GN));
  float gain = 1;
  switch (c) {
    case CabClass::Leather: {   // pebbled hide, pores and a few soft creases
      h = pebbles(36, 0.42f, 11);
      for (int y = 0; y < GN; y++) for (int x = 0; x < GN; x++) {
        const float q = vnoise(float(x) * 9 / GN, float(y) * 9 / GN, 9, 3);
        float& a = h[size_t(y * GN + x)];
        a = a * (0.55f + 0.45f * q) + 0.10f * vnoise(float(x) * 128 / GN, float(y) * 128 / GN, 128, 9) + 0.8f * q;
      }
      gain = 1.5f; break;
    }
    case CabClass::Fabric: {   // a tight woven cloth: yarns over and under
      constexpr int Y = 60;
      for (int y = 0; y < GN; y++) for (int x = 0; x < GN; x++) {
        const float u = float(x) * Y / GN, v = float(y) * Y / GN;
        const int iu = int(u), iv = int(v);
        const float a = u - float(iu), b = v - float(iv);
        const bool over = ((iu + iv) & 1) == 0;
        const float warp = std::sin(a * 3.14159f) * (0.75f + 0.25f * std::sin(b * 3.14159f)), weft = std::sin(b * 3.14159f) * (0.75f + 0.25f * std::sin(a * 3.14159f));
        h[size_t(y * GN + x)] = (over ? warp : weft) + 0.25f * vnoise(float(x) * 170 / GN, float(y) * 170 / GN, 170, 21);
      }
      gain = 1.0f; break;
    }
    case CabClass::Carpet:
      for (int y = 0; y < GN; y++) for (int x = 0; x < GN; x++)
        h[size_t(y * GN + x)] = 0.6f * vnoise(float(x) * 128 / GN, float(y) * 128 / GN, 128, 31) + 0.5f * vnoise(float(x) * 64 / GN, float(y) * 64 / GN, 64, 32) + 0.4f * vnoise(float(x) * 200 / GN, float(y) * 200 / GN, 200, 33);
      gain = 2.6f; break;
    default: {   // moulded plastic: a fine even grain
      h = pebbles(64, 0.55f, 41);
      for (int y = 0; y < GN; y++) for (int x = 0; x < GN; x++) h[size_t(y * GN + x)] = h[size_t(y * GN + x)] * 0.8f + 0.25f * vnoise(float(x) * 100 / GN, float(y) * 100 / GN, 100, 43);
      gain = 0.85f; break;
    }
  }
  std::vector<uint8_t> px(size_t(GN * GN * 4));
  slopes(h, gain, px, 0);
  slopes(kn, 1.1f, px, 2);
  gfx::TextureDesc d;
  d.width = d.height = GN; d.format = gfx::TexFormat::RGBA8; d.filter = gfx::Filter::Trilinear; d.wrap = gfx::Wrap::Repeat; d.mipmaps = true; d.anisotropy = 8;
  t = dev.createTexture(d, px.data());
  return t;
}
} // namespace

const CabinSpec* cabinOf(const std::string& car) {
  for (const CabinSpec& s : specs()) if (car == s.car) return &s;
  return nullptr;
}

CabClass cabinClass(const CabinSpec* spec, const Material& m, int index) {
  if (m.cab.x == float(CabClass::Mirror)) return CabClass::Mirror;
  if (m.alpha == Material::Alpha::Blend) return CabClass::Glass;
  if (spec) for (const auto& q : spec->mats) if (q.first == index) return q.second;
  if (m.paint == 1) return CabClass::Paint;
  const std::string n = lower(m.name);
  auto has = [&](std::initializer_list<const char*> w) { for (const char* k : w) if (n.find(k) != std::string::npos) return true; return false; };
  if (has({"carpet"})) return CabClass::Carpet;
  if (has({"leather", "seat", "skin"})) return CabClass::Leather;
  if (has({"fabric", "_til", "seatb", "phong35", "alcantara", "suade", "suede", "belt", "cintura", "potolok"})) return CabClass::Fabric;
  if (has({"chrome", "silver", "alu", "metal"}) && m.metallic > 0.5f) return CabClass::Metal;
  if (m.metallic >= 0.99f && m.roughness < 0.35f && !m.mrTex) return CabClass::Metal;
  if (m.roughness < 0.22f) return CabClass::Gloss;
  return CabClass::Plastic;
}

vec3 cabinEye(const std::string& car, const vec3& steerC, bool steer) {
  const CarSeats* S = carSeatsFor(car);
  if (!S) return steerC + vec3(0, 0.30f, -0.52f);
  CarTemplate t = CarTemplate::of(S, S->size[1]);
  if (steer) t.wheel(three::V3(steerC), 0.4, 0.185);
  three::V3 hip;
  carSeatHip(t, 0.1, 0.42, hip);
  return vec3(float(hip.x), float(std::min(S->d[1] + 0.80, S->roof[0] - 0.13)), float(hip.z - 0.14));
}

std::shared_ptr<Model> cabinModel(gfx::Device& dev, const Model& src, const std::string& car, bool wheel, const vec3& steerC) {
  const CabinSpec* spec = cabinOf(car);
  if (!spec) return nullptr;
  auto out = std::make_shared<Model>(src);
  auto sh = std::make_shared<CabinShape>(spec->shape);
  if (wheel) sh->d = vec4(steerC, 0);
  for (size_t i = 0; i < out->materials.size(); i++) {
    Material& m = out->materials[i];
    const int idx = int(m.cab.y) - 1;
    const CabClass c = cabinClass(spec, m, idx);
    if (spec->own && c != CabClass::Mirror && c != CabClass::Glass) continue;   // (its panes too are looked through: as the car's outside glass they mirrored the sky inwards, a grey haze over the road)
    if (c != CabClass::Mirror) m.cabin = sh;
    m.shading = 14;
    if (c == CabClass::Mirror) continue;
    if (c == CabClass::Glass && wheel) { m.alpha = Material::Alpha::Opaque; }
    m.cab = vec4(float(c == CabClass::Glass && wheel ? CabClass::Plastic : c), c == CabClass::Leather ? 1 / 0.046f : 1 / 0.06f, 0, wheel ? 1.f : 0.f);
    if (c != CabClass::Paint) m.clearcoat = 0;
    m.doubleSided = true;   // (some of the models are wound the wrong way round: seen from inside their panels were holes)
    for (const auto& q : spec->colours) if (q.first == idx) { m.baseColor = vec4(vec3(q.second), 1); m.roughness = q.second.w; m.baseTex = gfx::Texture{}; m.mrTex = gfx::Texture{}; }
    // (a screen that is off is black glass, not a grey mirror: the instruments draw their pictures over it, game/cockpit)
    if (c == CabClass::Gloss && m.metallic > 0.9f && !m.baseTex && m.baseColor.x > 0.3f) m.baseColor = vec4(0.010f, 0.010f, 0.012f, 1);
    if (c == CabClass::Auto || c == CabClass::Paint || c == CabClass::Plastic || c == CabClass::Leather || c == CabClass::Fabric || c == CabClass::Carpet) {
      m.detailTex = grain(dev, c);
      m.cab.z = c == CabClass::Leather ? 0.55f : c == CabClass::Carpet ? 0.8f : c == CabClass::Fabric ? 0.6f : 0.35f;
      if (const std::string n = lower(m.name); n.find("wood") != std::string::npos || n.find("plate") != std::string::npos) m.cab.z = 0;   // (veneer has its own picture, not moulded plastic's pebbles)
    }
  }
  if (spec->inside)
    for (Mesh& me : out->meshes) std::erase_if(me.primitives, [&](const Primitive& p) { return p.material >= 0 && size_t(p.material) < out->materials.size() && out->materials[size_t(p.material)].name == OLD_CABIN; });
  if (spec->inside && !spec->away.empty())
    for (Mesh& me : out->meshes) std::erase_if(me.primitives, [&](const Primitive& p) {
      if (p.material < 0 || size_t(p.material) >= out->materials.size()) return false;
      return std::any_of(spec->away.begin(), spec->away.end(), [&](const char* a) { return out->materials[size_t(p.material)].name.find(a) != std::string::npos; });
    });
  return out;
}

} // namespace sl
