#include "world/chair_station.h"
#include "world/gondola_station.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "gfx/gfx.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
enum { PAINT = 0, METAL, GLASS, MATTE, PANE, KINDS };
struct Col {
  vec3 navy = hexColor("#16274f"), navyD = hexColor("#0f1b38"), white = hexColor("#e8ecef"), glass = hexColor("#1a2430"), steel = hexColor("#aab1b7"),
       galv = hexColor("#8d959b"), black = hexColor("#15171a"), rubber = hexColor("#1c1d1f"), yellow = hexColor("#f2b50f"), conc = hexColor("#9b9a94"),
       snow = hexColor("#f4f6f8"), orange = hexColor("#e2501c"), rope = hexColor("#1d2b45"), green = hexColor("#1f6b3a"), red = hexColor("#c3161c"),
       redD = hexColor("#8f0f14"), seat = hexColor("#33383f"), slat = hexColor("#4a5058"), mat = hexColor("#3b3a39"), wood = hexColor("#8a5a34"), floor = hexColor("#55595d");
};
const Col& C() { static Col c; return c; }

void mats(Material (&m)[KINDS]) {
  for (Material& q : m) { q.baseColor = vec4(1); q.vertexColor = true; q.metallic = 0; q.shading = 7; }
  m[PAINT].roughness = 0.40f;
  m[METAL].roughness = 0.36f; m[METAL].metallic = 0.7f;
  m[MATTE].roughness = 0.88f;
  m[GLASS].baseColor = vec4(hexColor("#a9c4d2"), 0.26f); m[GLASS].roughness = 0.05f; m[GLASS].metallic = 0.05f; m[GLASS].vertexColor = false;
  m[GLASS].alpha = Material::Alpha::Blend; m[GLASS].doubleSided = true;
  // (the cabin's windows: dark by day with the sky in them, lit warm at night)
  m[PANE].roughness = 0.06f; m[PANE].metallic = 0.35f; m[PANE].emissive = hexColor("#ffb45e"); m[PANE].emissiveNight = vec2(0.0f, 1.1f);
}

// where the modelled station (the terminal's frame) has its blank boards
constexpr vec3 POD_SIGN(3.665f, 6.66f, 2.0f), POD_SIGN_END(0, 6.66f, -3.765f);
constexpr float POD_SIGN_TILT = 0.02f;
struct Signs { Geo g; };
void sign(Signs& s, vec3 c, vec3 n, float w, float h, vec4 uv) {   // uv: u0, v0 (bottom), u1, v1
  const vec3 r = glm::normalize(glm::cross(vec3(0, 1, 0), n)) * (w / 2), up = glm::normalize(glm::cross(n, r)) * (h / 2);
  const uint32_t o = uint32_t(s.g.pos.size());
  const vec3 P[4] = {c - r - up, c + r - up, c + r + up, c - r + up};
  const vec2 U[4] = {{uv.x, uv.y}, {uv.z, uv.y}, {uv.z, uv.w}, {uv.x, uv.w}};
  for (int i = 0; i < 4; i++) { s.g.pos.push_back(P[i]); s.g.nor.push_back(n); s.g.uv.push_back(U[i]); }
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) s.g.idx.push_back(o + i);
}
gfx::Texture upload(gfx::Device& dev, Canvas2D& g) {
  const auto& px = g.pixels();
  const int W = g.width(), H = g.height();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d;
  d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.wrap = gfx::Wrap::Clamp; d.anisotropy = 8;
  return dev.createTexture(d, f.data());
}
std::string upper(const std::string& s) {
  std::string o = s;
  for (size_t i = 0; i < o.size(); i++) {
    const uint8_t c = uint8_t(o[i]);
    if (c >= 'a' && c <= 'z') o[i] = char(c - 32);
    else if (c == 0xc3 && i + 1 < o.size() && uint8_t(o[i + 1]) >= 0xa0 && uint8_t(o[i + 1]) != 0xb7) { o[i + 1] = char(uint8_t(o[i + 1]) - 0x20); i++; }
  }
  return o;
}
void fitText(Canvas2D& g, const std::string& t, float x, float y, float px, float maxW) {
  float s = px;
  do { g.font("700 " + std::to_string(int(s)) + "px Barlow"); if (g.measureText(t) <= maxW) break; s -= 2; } while (s > 16);
  g.fillText(t, x, y);
}

// hi and lo merged per material: two levels of detail in one model
std::shared_ptr<Model> assemble(gfx::Device& dev, const char* name, MeshKit& hi, MeshKit* lo, const Signs* s = nullptr, gfx::Texture tex = {}, float glow = 0) {
  Material m[KINDS];
  mats(m);
  std::vector<std::pair<Geo, Material>> parts;
  for (int k = 0; k < KINDS; k++) {
    Geo g = hi.merge(k, false);
    if (lo) {
      Geo l = lo->merge(k, false);
      const uint32_t a = uint32_t(g.idx.size()), b = uint32_t(l.idx.size());
      if (!a && !b) continue;
      g.append(l);
      g.lods = {a, b};
    }
    parts.push_back({std::move(g), m[k]});
  }
  if (s && tex && !s->g.pos.empty()) {
    Material q;
    q.baseColor = vec4(1); q.roughness = 0.5f; q.metallic = 0; q.baseTex = tex; q.shading = 7; q.alpha = Material::Alpha::Mask;
    if (glow > 0) { q.emissiveTex = tex; q.emissive = vec3(1); q.emissiveNight = vec2(0.0f, glow); }
    parts.push_back({s->g, q});
  }
  return buildModel(dev, parts, name);
}

// a closed outline of rounded ends (a stadium): half width w, from z0 to z1, inset by k
std::vector<vec2> stadium(float w, float z0, float z1, float k, int n) {
  std::vector<vec2> o;
  const float r = std::max(0.05f, w - k), a0 = z0 + w, a1 = z1 - w;
  for (int i = 0; i <= n; i++) { const float a = PI * float(i) / float(n); o.push_back({std::cos(a) * r, a1 + std::sin(a) * r}); }
  for (int i = 0; i <= n; i++) { const float a = PI + PI * float(i) / float(n); o.push_back({std::cos(a) * r, a0 + std::sin(a) * r}); }
  return o;
}
// rings of (height, inset) over an outline, bottom to top, smooth; capped at both ends when asked
Geo loft(const std::function<std::vector<vec2>(float)>& ringAt, const std::vector<vec2>& prof, bool capTop, bool capBottom) {
  Geo g;
  std::vector<std::vector<vec2>> R;
  for (const vec2& p : prof) R.push_back(ringAt(p.y));
  const uint32_t n = uint32_t(R[0].size());
  for (size_t i = 0; i < prof.size(); i++) for (const vec2& q : R[i]) g.pos.push_back(vec3(q.x, prof[i].x, q.y));
  for (uint32_t i = 0; i + 1 < uint32_t(prof.size()); i++)
    for (uint32_t j = 0; j < n; j++) {
      const uint32_t a = i * n + j, b = i * n + (j + 1) % n, c = a + n, d = b + n;
      for (uint32_t t : {a, c, b, b, c, d}) g.idx.push_back(t);
    }
  g.nor.assign(g.pos.size(), vec3(0, 1, 0));
  g.smoothNormals();
  auto cap = [&](size_t ring, float ny) {
    vec2 m(0);
    for (const vec2& q : R[ring]) m += q / float(n);
    const uint32_t o = uint32_t(g.pos.size());
    g.pos.push_back(vec3(m.x, prof[ring].x, m.y)); g.nor.push_back(vec3(0, ny, 0));
    for (const vec2& q : R[ring]) { g.pos.push_back(vec3(q.x, prof[ring].x, q.y)); g.nor.push_back(vec3(0, ny, 0)); }
    for (uint32_t j = 0; j < n; j++) { const uint32_t a = o + 1 + j, b = o + 1 + (j + 1) % n; if (ny > 0) for (uint32_t t : {o, b, a}) g.idx.push_back(t); else for (uint32_t t : {o, a, b}) g.idx.push_back(t); }
  };
  if (capTop) cap(R.size() - 1, 1);
  if (capBottom) cap(0, -1);
  g.uv.assign(g.pos.size(), vec2(0));
  return g;
}
// a tube along points
void tube(MeshKit& K, int kind, const std::vector<vec3>& p, float r, const vec3& col, int sides = 7) {
  Geo g;
  const size_t n = p.size();
  vec3 up(0, 0, 1);
  for (size_t i = 0; i < n; i++) {
    const vec3 t = glm::normalize(p[std::min(i + 1, n - 1)] - p[i ? i - 1 : 0]);
    vec3 a = glm::cross(t, up);
    if (glm::length(a) < 0.1f) a = glm::cross(t, vec3(1, 0, 0));
    a = glm::normalize(a);
    const vec3 b = glm::normalize(glm::cross(t, a));
    up = glm::normalize(glm::cross(a, t));
    if (glm::length(up) < 0.1f) up = b;
    for (int k = 0; k < sides; k++) { const float an = 2 * PI * float(k) / float(sides); const vec3 d = a * std::cos(an) + b * std::sin(an); g.pos.push_back(p[i] + d * r); g.nor.push_back(d); }
  }
  for (uint32_t i = 0; i + 1 < uint32_t(n); i++) for (uint32_t k = 0; k < uint32_t(sides); k++) {
    const uint32_t s = uint32_t(sides), A = i * s + k, B = i * s + (k + 1) % s, D = A + s, E = B + s;
    // (outward whichever way the frame turned)
    const vec3 fn = glm::cross(g.pos[B] - g.pos[A], g.pos[D] - g.pos[A]);
    if (glm::dot(fn, g.nor[A]) > 0) for (uint32_t t : {A, B, D, B, E, D}) g.idx.push_back(t); else for (uint32_t t : {A, D, B, B, D, E}) g.idx.push_back(t);
  }
  g.uv.assign(g.pos.size(), vec2(0));
  K.add(kind, std::move(g), col);
}
std::vector<vec3> bend(std::vector<vec3> p, float r, int n = 4) {   // corners rounded
  std::vector<vec3> o{p[0]};
  for (size_t i = 1; i + 1 < p.size(); i++) {
    const vec3 a = p[i - 1] - p[i], b = p[i + 1] - p[i];
    const float k = std::min(r, std::min(glm::length(a), glm::length(b)) * 0.48f);
    const vec3 A = p[i] + glm::normalize(a) * k, B = p[i] + glm::normalize(b) * k;
    for (int j = 0; j <= n; j++) { const float t = float(j) / float(n); o.push_back(A * ((1 - t) * (1 - t)) + p[i] * (2 * t * (1 - t)) + B * (t * t)); }
  }
  o.push_back(p.back());
  return o;
}
void cyl(MeshKit& K, int kind, vec3 c, float r0, float r1, float h, int n, const vec3& col, char axis = 'y') {   // r0 at the bottom
  Geo g = cylinderGeo(r1, r0, h, n);
  if (axis == 'x') g.rotateZ(PI / 2); else if (axis == 'z') g.rotateX(PI / 2);
  g.translate(c.x, c.y, c.z);
  K.add(kind, std::move(g), col);
}
void snowLump(MeshKit& K, vec3 c, float rx, float ry, float rz, int n = 10) {
  auto ring = [&](float k) { std::vector<vec2> o; for (int i = 0; i < n; i++) { const float a = 2 * PI * float(i) / float(n), w = 1 + 0.08f * std::sin(a * 3 + rx * 7); o.push_back({c.x + std::cos(a) * rx * k * w, c.z + std::sin(a) * rz * k * w}); } return o; };
  Geo g = loft(ring, {{c.y, 1.f}, {c.y + ry * 0.55f, 0.86f}, {c.y + ry * 0.9f, 0.5f}, {c.y + ry, 0.12f}}, true, false);
  // (the outline runs the other way round than the stadiums': turned to face out)
  K.add(MATTE, std::move(g), C().snow);
}
// a flat roof's snow: a pillow over a rectangle, thicker in the middle, hanging over a little
void snowRoof(MeshKit& K, float x0, float x1, float z0, float z1, float y, float h) {
  const vec3& c = C().snow;
  K.sheet(MATTE, x0, x1, z0, z1, 10, 8, [=](float x, float z) {
    const float u = std::min(x - x0, x1 - x), v = std::min(z - z0, z1 - z), e = std::min(1.f, std::min(u, v) / 0.38f);
    return y + h * std::sqrt(std::max(0.f, 1 - (1 - e) * (1 - e))) * (0.86f + 0.14f * std::sin(x * 1.7f + z * 2.3f));
  }, c);
}
} // namespace

// ------------------------------------------------------------------ the bullwheel
std::shared_ptr<Model> buildHaulRope(gfx::Device& dev, const std::vector<std::vector<vec3>>& runs) {
  MeshKit H(KINDS), L(KINDS);
  const vec3 col = hexColor("#3a3f45");
  for (const auto& r : runs) { tube(H, METAL, r, 0.045f, col, 6); tube(L, METAL, r, 0.05f, col, 3); }
  return assemble(dev, "haul_rope", H, &L);
}

std::shared_ptr<Model> buildGondolaTerminal(gfx::Device& dev, const FontSet& fonts, const std::string& name, const std::string& place, bool top) {
  using namespace gondgeo;
  MeshKit K(KINDS);
  Signs S;
  const float s = 3.4f, Y = float(ROPE), deck = float(DECK);
  // the rope round the wheel, level out of the hall
  std::vector<vec3> r{vec3(s, Y, float(FLAT))};
  for (int i = 0; i <= 20; i++) { const float t = float(PI) * float(i) / 20; r.push_back({std::cos(t) * s, Y, -std::sin(t) * s}); }
  r.push_back({-s, Y, float(FLAT)});
  tube(K, METAL, r, 0.03f, hexColor("#3a3f45"), 6);

  Canvas2D g(2048, 1024, &fonts);
  g.clearRect(0, 0, 2048, 1024);
  g.textBaseline("alphabetic"); g.textAlign("center");
  g.fillStyle("#f4f6f7"); fitText(g, upper(name), 1024, 104, 104, 1980);                      // the machine's dark band (0 .. 128)
  // the board over the entrance: timber, the letters set on it
  g.fillStyle("#2b3036"); g.fillRect(0, 128, 2048, 256);
  g.fillStyle("#f4f1ea"); fitText(g, upper(name), 1024, 292, 150, 1960);
  g.fillStyle("#c9b38f"); fitText(g, place, 1024, 356, 52, 1900);
  auto plate = [&](float x, const char* bg, const char* de, const char* en, int arrow) {
    g.fillStyle(bg); g.fillRect(x, 400, 640, 160);
    g.fillStyle("#ffffff"); g.strokeStyle("#ffffff"); g.lineWidth(16); g.lineCap("round");
    g.beginPath(); g.moveTo(x + 76, 526); g.lineTo(x + 76, 440); g.stroke();
    const float y = arrow > 0 ? 440.f : 526.f, d = arrow > 0 ? 34.f : -34.f;
    g.beginPath(); g.moveTo(x + 42, y + d); g.lineTo(x + 76, y); g.lineTo(x + 110, y + d); g.stroke();
    fitText(g, de, x + 380, 486, 92, 470); fitText(g, en, x + 380, 542, 48, 470);
  };
  plate(0, "#0d57a6", "Einstieg", "Entrance", 1);
  plate(700, "#3c434a", "Ausgang", "Exit", -1);
  // the screen by the gates
  g.fillStyle("#0a1220"); g.fillRect(0, 600, 1024, 520);
  g.textAlign("left");
  g.fillStyle("#ffffff"); fitText(g, name, 50, 690, 78, 930);
  g.fillStyle("#62d08a"); fitText(g, top ? "Talfahrt nur auf Ski" : "In Betrieb", 50, 780, 62, 930);
  g.fillStyle("#a8c3dc"); fitText(g, top ? "Down on skis only" : "Open", 50, 846, 48, 930);
  g.fillStyle("#ffd35a"); fitText(g, "Ski in den K\xc3\xb6" "cher an der T\xc3\xbc" "r", 50, 930, 54, 930);
  g.fillStyle("#d7dee6"); fitText(g, "Skis into the rack on the door", 50, 992, 44, 930);
  auto uv = [](float x, float y, float w, float h) { return vec4(x / 2048, 1 - (y + h) / 1024, (x + w) / 2048, 1 - y / 1024); };
  const vec4 band = uv(0, 0, 2048, 128);
  for (float q : {-1.f, 1.f}) sign(S, vec3(q * 5.325f, 5.01f, 1.0f), vec3(q, 0, 0), 5.6f, 0.35f, band);
  sign(S, vec3(0, 5.01f, 6.56f), vec3(0, 0, 1), 5.6f, 0.35f, band);
  K.box(MATTE, -4.3f, 4.3f, 3.60f, 4.66f, float(RAMP_Z) - 0.20f, float(RAMP_Z) - 0.09f, hexColor("#5b3a20"));
  sign(S, vec3(0, 4.13f, float(RAMP_Z) - 0.215f), vec3(0, 0, -1), 8.0f, 1.0f, uv(0, 128, 2048, 256));
  for (int k = 0; k < 2; k++) {
    const float x = k ? 5.36f : -5.36f;   // (up beside the name board, over everybody's head)
    K.box(METAL, x - 0.94f, x + 0.94f, 3.85f, 4.35f, float(RAMP_Z) - 0.05f, float(RAMP_Z) + 0.05f, hexColor("#2b3036"));
    for (float d : {-1.f, 1.f}) sign(S, vec3(x, 4.10f, float(RAMP_Z) + d * 0.062f), vec3(0, 0, d), 1.8f, 0.45f, uv(k ? 700.f : 0.f, 400, 640, 160));
  }
  sign(S, vec3(-4.5f, 3.45f, -8.72f), vec3(0, 0, -1), 1.42f, 0.72f, uv(0, 600, 1024, 424));
  (void)deck;
  return assemble(dev, "gondola_terminal_own", K, nullptr, &S, upload(dev, g), 0.55f);
}

std::shared_ptr<Model> buildBullwheel(gfx::Device& dev, float r) {
  MeshKit H(KINDS), L(KINDS);
  const Col& c = C();
  for (int lod = 0; lod < 2; lod++) {
    MeshKit& K = lod ? L : H;
    const int n = lod ? 16 : 40;
    std::vector<vec3> a, b;
    for (int i = 0; i <= n; i++) { const float t = 2 * PI * float(i) / float(n); a.push_back({std::cos(t) * (r - 0.10f), 0, std::sin(t) * (r - 0.10f)}); b.push_back({std::cos(t) * (r - 0.42f), 0, std::sin(t) * (r - 0.42f)}); }
    tube(K, PAINT, a, 0.10f, c.yellow, lod ? 4 : 6);
    if (!lod) tube(K, PAINT, b, 0.05f, c.yellow, 5);
    for (int k = 0; k < 8; k++) { const float t = 2 * PI * float(k) / 8; K.bar(PAINT, vec3(std::cos(t) * 0.3f, 0.02f, std::sin(t) * 0.3f), vec3(std::cos(t) * (r - 0.15f), 0, std::sin(t) * (r - 0.15f)), 0.13f, c.yellow); }
    cyl(K, METAL, vec3(0, 0.1f, 0), 0.42f, 0.42f, 0.42f, lod ? 8 : 16, c.galv);
  }
  return assemble(dev, "lift_wheel", H, &L);
}

// ------------------------------------------------------------------ a chairlift's terminal
std::shared_ptr<Model> buildChairTerminal(gfx::Device& dev, World& world, const FontSet& fonts, ChairTerminalParams& p) {
  const Col& c = C();
  MeshKit K(KINDS);
  Signs S;
  const float s = p.side, Y = p.ropeY, W = s + 0.95f, Z0 = -W - 0.1f, Z1 = 7.6f;
  const double cy = std::cos(p.yaw), sy = std::sin(p.yaw);
  auto wx = [&](float x, float z) { return p.x + x * cy + z * sy; };
  auto wz = [&](float x, float z) { return p.z - x * sy + z * cy; };
  auto ground = [&](float x, float z) { return float(world.groundHeight(wx(x, z), wz(x, z)) - p.y); };
  auto out = [&](float k) { return stadium(W, Z0, Z1, k, 12); };
  const float b = Y + 0.62f;
  if (p.ownPod) {
  // the pod: a navy belly, the dark window band with the name, a white shoulder, the rounded roof and its snow
  K.add(PAINT, loft(out, {{b, 0.42f}, {b + 0.05f, 0.18f}, {b + 0.18f, 0.03f}, {b + 0.42f, 0.0f}, {b + 0.50f, 0.03f}}, false, true), c.navy);
  K.add(PAINT, loft(out, {{b + 0.50f, 0.07f}, {b + 1.16f, 0.24f}}, false, false), c.glass);
  K.add(PAINT, loft(out, {{b + 1.16f, 0.20f}, {b + 1.22f, 0.17f}, {b + 1.36f, 0.24f}, {b + 1.56f, 0.55f}, {b + 1.70f, 1.1f}, {b + 1.76f, 1.9f}}, true, false), c.navy);
  K.add(MATTE, loft(out, {{b + 1.33f, 0.20f}, {b + 1.46f, 0.20f}, {b + 1.66f, 0.40f}, {b + 1.86f, 0.90f}, {b + 1.98f, 1.6f}, {b + 2.03f, 2.5f}}, true, false), c.snow);
  for (float z = Z0 + W; z <= Z1 - W + 0.01f; z += 0.95f) for (float sx : {-1.f, 1.f}) K.bar(METAL, vec3(sx * (W - 0.05f), b + 0.5f, z), vec3(sx * (W - 0.215f), b + 1.17f, z), 0.05f, c.steel);
  // the tyre row over the rope on both sides, round the end; the steel rail it hangs on
  const float yT = Y + 0.30f;
  std::vector<vec3> rail;
  for (float z = Z1 - 0.7f; z > 0; z -= 0.42f) for (float sx : {-1.f, 1.f}) { cyl(K, MATTE, vec3(sx * (s + 0.02f), yT, z), 0.19f, 0.19f, 0.13f, 12, c.rubber, 'x'); cyl(K, METAL, vec3(sx * (s + 0.02f), yT, z), 0.08f, 0.08f, 0.16f, 8, c.steel, 'x'); }
  for (int k = 0; k <= 16; k++) { const float a = PI * float(k) / 16; rail.push_back({std::cos(a) * (s - 0.22f), yT + 0.16f, -std::sin(a) * (s - 0.22f)}); }
  rail.insert(rail.begin(), vec3(s - 0.22f, yT + 0.16f, Z1 - 0.6f)); rail.push_back(vec3(-(s - 0.22f), yT + 0.16f, Z1 - 0.6f));
  tube(K, METAL, rail, 0.06f, c.galv, 6);
  for (int k = 1; k < 16; k++) { const float a = PI * float(k) / 16; Geo t = cylinderGeo(0.17f, 0.17f, 0.12f, 10); t.rotateZ(PI / 2).rotateY(a).translate(std::cos(a) * s, yT, -std::sin(a) * s); K.add(MATTE, std::move(t), c.rubber); }
  // the steel frame under the pod
  for (float sx : {-1.f, 1.f}) K.box(METAL, sx * (s - 0.75f) - 0.08f, sx * (s - 0.75f) + 0.08f, b - 0.26f, b, -1.2f, Z1 - 1.0f, c.galv);
  for (float z : {-1.0f, 1.0f, 2.9f, 4.7f, 6.4f}) K.box(METAL, -s - 0.1f, s + 0.1f, b - 0.20f, b - 0.02f, z - 0.07f, z + 0.07f, c.galv);
  // the two columns: navy, a flared head, a ladder on the second, concrete feet with snow round them
  const float zc[2] = {0, 5.2f};
  for (int k = 0; k < 2; k++) {
    const float z = zc[k], g = std::min({ground(-0.8f, z - 0.8f), ground(0.8f, z + 0.8f), ground(0.8f, z - 0.8f), ground(-0.8f, z + 0.8f), 0.f}), hw = k ? 0.36f : 0.46f;
    K.box(PAINT, -hw, hw, g + 0.1f, b - 0.7f, z - hw, z + hw, c.navy);
    auto sq = [&](float q) { return std::vector<vec2>{{hw + q, z - hw - q}, {hw + q, z + hw + q}, {-hw - q, z + hw + q}, {-hw - q, z - hw - q}}; };
    Geo fl = loft(sq, {{b - 0.75f, 0.f}, {b - 0.12f, 0.62f}}, true, false);
    fl.flatNormals();
    K.add(PAINT, std::move(fl), c.navy);
    K.box(MATTE, -hw - 0.55f, hw + 0.55f, g - 0.8f, 0.42f, z - hw - 0.55f, z + hw + 0.55f, c.conc, &c.snow);
    snowLump(K, vec3(0, 0.40f, z), hw + 0.50f, 0.16f, hw + 0.50f, 12);
    snowLump(K, vec3(hw + 0.7f, std::min(0.f, g) - 0.05f, z + 0.3f), 0.9f, 0.36f, 1.1f);
    snowLump(K, vec3(-hw - 0.6f, std::min(0.f, g) - 0.05f, z - 0.4f), 0.8f, 0.30f, 0.9f);
    if (k) {
      for (float x : {-0.2f, 0.2f}) K.bar(METAL, vec3(x, 0.6f, z + hw + 0.14f), vec3(x, b - 0.1f, z + hw + 0.14f), 0.045f, c.steel);
      for (float y = 0.8f; y < b - 0.2f; y += 0.32f) K.bar(METAL, vec3(-0.2f, y, z + hw + 0.14f), vec3(0.2f, y, z + hw + 0.14f), 0.035f, c.steel);
    }
  }
  // icicles along the pod's lower edge
  for (int i = 0; i < 26; i++) {
    const float t = std::sin(float(i) * 12.9898f + float(p.x)) * 43758.5453f, r = t - std::floor(t), z = 0.2f + (Z1 - W) * float(i) / 26, sx = i % 2 ? 1.f : -1.f, h = 0.12f + 0.34f * r;
    Geo ic = cylinderGeo(0.022f, 0.002f, h, 5); ic.translate(sx * (W - 0.10f), b + 0.10f - h / 2, z);
    K.add(PAINT, std::move(ic), hexColor("#cfe0ec"));
  }

  }


  // ---- the boards' texture
  // (the name band, the cabin's board, four panels: a pictogram over the words, as the lift companies have them)
  Canvas2D g(2048, 1024, &fonts);
  g.clearRect(0, 0, 2048, 1024);
  g.fillStyle("#101a2c"); g.fillRect(0, 0, 1024, 128);
  g.textBaseline("alphabetic"); g.textAlign("center");
  g.fillStyle("#ffffff"); fitText(g, upper(p.name), 512, 96, 92, 960);
  g.fillStyle("#3f2715"); g.fillRect(1024, 0, 1024, 192);
  g.fillStyle("#f1e6cf"); fitText(g, p.name, 1536, 136, 128, 940);
  g.lineCap("round");
  auto line = [&](float w, std::initializer_list<vec2> q) { g.lineWidth(w); g.beginPath(); bool first = true; for (const vec2& v : q) { if (first) g.moveTo(v.x, v.y); else g.lineTo(v.x, v.y); first = false; } g.stroke(); };
  auto disc = [&](float x, float y, float rr) { g.beginPath(); g.arc(x, y, rr, 0, 2 * PI); g.fill(); };
  // a chair from the side with somebody on it (skis tilted up by `tip`), somebody standing on skis
  auto chair = [&](float x, float y, float tip) {
    line(12, {{x - 120, y - 190}, {x + 120, y - 215}}); line(12, {{x - 5, y - 200}, {x - 5, y - 150}, {x - 62, y - 110}, {x - 62, y + 38}, {x + 62, y + 38}});
    disc(x - 4, y - 92, 25); line(40, {{x - 18, y - 42}, {x - 22, y + 4}}); line(32, {{x - 14, y + 8}, {x + 56, y + 8}, {x + 66, y + 92}}); line(17, {{x - 12, y - 40}, {x + 36, y - 22}});
    line(13, {{x + 6, y + 112 + tip}, {x + 144, y + 112 - tip}, {x + 160, y + 98 - tip}});
  };
  auto stander = [&](float x, float y) {
    disc(x + 6, y - 130, 27); line(44, {{x, y - 76}, {x - 8, y - 14}}); line(30, {{x - 10, y - 6}, {x + 14, y + 46}, {x - 4, y + 104}}); line(17, {{x + 2, y - 74}, {x + 44, y - 40}, {x + 60, y - 58}});
    line(9, {{x + 58, y - 66}, {x + 46, y + 118}}); line(14, {{x - 88, y + 122}, {x + 92, y + 122}, {x + 112, y + 106}});
  };
  auto arrow = [&](float x0, float y0, float x1, float y1) { const vec2 d = glm::normalize(vec2(x1 - x0, y1 - y0)), n(-d.y, d.x); line(20, {{x0, y0}, {x1, y1}}); const vec2 e(x1, y1), a1 = e - d * 38.f + n * 32.f, a2 = e - d * 38.f - n * 32.f; line(20, {a1, e, a2}); };
  auto panel = [&](int k, const char* bg, const char* de, const char* en) {
    const float x = 512.f * float(k), y = 208;
    g.fillStyle("#f4f5f3"); g.beginPath(); g.roundRect(x + 6, y + 6, 500, 804, 46); g.fill();
    g.fillStyle(bg); g.beginPath(); g.roundRect(x + 26, y + 26, 460, 534, 34); g.fill();
    g.fillStyle("#15202e"); fitText(g, de, x + 256, y + 668, 104, 440);
    g.fillStyle("#56616e"); fitText(g, en, x + 256, y + 756, 68, 440);
    g.fillStyle("#ffffff"); g.strokeStyle("#ffffff");
  };
  panel(0, "#c8202a", "Hier warten", "Wait here"); stander(210, 500); line(22, {{390, 330}, {390, 640}});
  panel(1, "#0d57a6", "Einsteigen", "Load here"); chair(512 + 236, 520, 0); arrow(512 + 330, 690, 512 + 170, 690);
  panel(2, "#1d8a48", "Aussteigen", "Unload here"); chair(1024 + 206, 500, 10); arrow(1024 + 330, 600, 1024 + 440, 690);
  panel(3, "#0d57a6", "Skispitzen hoch", "Keep ski tips up"); chair(1536 + 206, 540, 30); arrow(1536 + 424, 560, 1536 + 424, 380);
  auto uv = [](float x, float y, float w, float h) { return vec4(x / 2048, 1 - (y + h) / 1024, (x + w) / 2048, 1 - y / 1024); };
  const vec4 uName = uv(0, 0, 1024, 128), uWait = uv(0, 208, 512, 816), uLoad = uv(512, 208, 512, 816), uOff = uv(1024, 208, 512, 816), uTips = uv(1536, 208, 512, 816);
  if (p.ownPod) {
  for (float sx : {-1.f, 1.f}) sign(S, vec3(sx * (W - 0.13f), b + 0.83f, (Z1 - W) * 0.45f), glm::normalize(vec3(sx, 0.25f, 0)), 3.9f, 0.49f, uName);
  sign(S, vec3(0, b + 0.83f, Z1 - 0.13f), glm::normalize(vec3(0, 0.25f, 1)), 2.6f, 0.325f, uName);
  sign(S, vec3(0, b + 0.83f, Z0 + 0.13f), glm::normalize(vec3(0, 0.25f, -1)), 2.6f, 0.325f, uName);
  } else {
    for (float sx : {-1.f, 1.f}) sign(S, vec3(sx * POD_SIGN.x, POD_SIGN.y, POD_SIGN.z), glm::normalize(vec3(sx, POD_SIGN_TILT, 0)), 3.0f, 0.375f, uName);
    sign(S, vec3(0, POD_SIGN_END.y, POD_SIGN_END.z), glm::normalize(vec3(0, POD_SIGN_TILT, -1)), 2.2f, 0.275f, uName);
  }
  auto post = [&](float x, float z, vec3 n, const vec4& u, float h) {   // a panel in a timber frame under a snowed little roof, both sides
    const float gy = ground(x, z), w = 0.72f, ph = w * 816 / 512, y0 = gy + h - 0.35f, y1 = y0 + ph;
    const vec3 r = glm::normalize(glm::cross(vec3(0, 1, 0), n)), o(x, 0, z), timber = hexColor("#5b3a20"), dark = hexColor("#3f2715");
    auto P = [&](float a, float y, float d) { return o + r * a + n * d + vec3(0, y, 0); };
    for (float k : {-1.f, 1.f}) { K.bar(MATTE, P(k * (w / 2 + 0.09f), gy - 0.4f, 0), P(k * (w / 2 + 0.09f), y1 + 0.12f, 0), 0.11f, timber); snowLump(K, P(k * (w / 2 + 0.09f), gy - 0.05f, 0), 0.30f, 0.18f, 0.30f, 10); }
    for (float y : {y0 - 0.07f, y1 + 0.06f}) K.bar(MATTE, P(-w / 2 - 0.09f, y, 0), P(w / 2 + 0.09f, y, 0), 0.08f, timber);
    for (int i = 0; i < 5; i++) { const float a = -w / 2 + w * (float(i) + 0.5f) / 5; K.bar(METAL, P(a, y0, 0), P(a, y1, 0), 0.02f, c.galv); }
    for (float d : {-1.f, 1.f}) { const float e = d * (w / 2 + 0.26f); K.quad(MATTE, P(-e, y1 + 0.10f, d * 0.24f), P(e, y1 + 0.10f, d * 0.24f), P(e, y1 + 0.27f, 0), P(-e, y1 + 0.27f, 0), dark); }
    for (float d : {-1.f, 1.f}) K.bar(MATTE, P(-w / 2 - 0.26f, y1 + 0.10f, d * 0.22f), P(w / 2 + 0.26f, y1 + 0.10f, d * 0.22f), 0.05f, dark);
    for (int i = 0; i < 4; i++) snowLump(K, P(-0.45f + 0.30f * float(i), y1 + 0.13f, 0), std::fabs(r.x) > 0.7f ? 0.28f : 0.25f, 0.24f - 0.02f * float(i % 2), std::fabs(r.x) > 0.7f ? 0.25f : 0.28f, 12);
    sign(S, P(0, (y0 + y1) / 2, 0.03f), n, w, ph, u);
    sign(S, P(0, (y0 + y1) / 2, -0.03f), -n, w, ph, u);
  };

  // ---- at the lane: the ribbed mat with its red line, the boards; at the bottom also the queue: rope posts, yellow gates
  using namespace liftgeo;
  const float lane = p.top ? s : -s;   // (where the riders get on at the bottom / off at the top)
  if (!p.top && !p.ownLanes) {
    // the name over the entrance: the lift's number on red, its name, what it is
    g.fillStyle("#f4f1ea"); g.fillRect(0, 208, 1024, 141);
    g.fillStyle("#c8202c"); g.fillRect(0, 208, 138, 141);
    g.fillStyle("#ffffff"); g.textAlign("center"); fitText(g, std::to_string(p.number), 69, 318, 112, 120);
    g.textAlign("left"); g.fillStyle("#17191b"); fitText(g, p.name, 176, 314, 104, 610);
    g.textAlign("right"); g.fillStyle("#5b6166"); fitText(g, "Sessellift", 1000, 306, 54, 190);
    sign(S, vec3(-6.725f, 2.985f, 13.478f), vec3(0, 0, 1), 4.0f, 0.55f, uv(0, 208, 1024, 141));
    return assemble(dev, "chair_terminal_own", K, nullptr, &S, upload(dev, g), 0.35f);
  }
  const float mz0 = p.top ? 1.2f : 0.6f, mz1 = p.top ? 5.4f : 4.4f;
  for (int i = 0; i < 9; i++) {
    const float x0 = lane - 1.35f + 0.3f * float(i), g0 = std::max(ground(x0 + 0.15f, mz0), 0.f), g1 = std::max(ground(x0 + 0.15f, mz1), 0.f), gm = std::max(g0, g1);
    K.box(MATTE, x0 + 0.02f, x0 + 0.28f, gm - 0.35f, gm + (i % 2 ? 0.045f : 0.03f), mz0, mz1, c.mat);
  }
  K.box(PAINT, lane - 1.35f, lane + 1.35f, -0.2f, 0.06f, (p.top ? 3.2f : LOAD_Z + 0.55f), (p.top ? 3.2f : LOAD_Z + 0.55f) + 0.14f, c.red);
  if (p.top) {
    post(lane + 2.3f, 3.4f, vec3(0, 0, 1), uOff, 1.75f);
    post(lane + 2.3f, 9.5f, vec3(0, 0, 1), uTips, 1.75f);
  } else {
    post(lane - 1.95f, LOAD_Z + 0.4f, vec3(0, 0, 1), uLoad, 1.6f);
    post(WAIT_X - 1.75f, WAIT_Z - 0.2f, vec3(0, 0, 1), uWait, 1.55f);
    // three lanes of rope posts from the mouth to the gates
    const float X[4] = {WAIT_X - 2.7f, WAIT_X - 0.9f, WAIT_X + 0.9f, WAIT_X + 2.0f};
    for (int k = 0; k < 4; k++) {
      std::vector<vec3> tops;
      for (float z = GATE_Z; z <= QUEUE_Z + 0.1f; z += 2.5f) {
        const float x = X[k] - (z - GATE_Z) * (k == 0 ? 0.10f : k == 3 ? -0.04f : -0.0f), gy = ground(x, z);
        K.bar(PAINT, vec3(x, gy - 0.3f, z), vec3(x, gy + 1.12f, z), 0.055f, c.orange, true);
        cyl(K, MATTE, vec3(x, gy + 1.15f, z), 0.045f, 0.045f, 0.08f, 8, c.black);
        tops.push_back(vec3(x, gy + 0.98f, z));
      }
      for (size_t i = 0; i + 1 < tops.size(); i++) {
        std::vector<vec3> r;
        for (int j = 0; j <= 6; j++) { const float t = float(j) / 6; vec3 q = glm::mix(tops[i], tops[i + 1], t); q.y -= 0.30f * 4 * t * (1 - t); r.push_back(q); }
        tube(K, MATTE, r, 0.016f, c.rope, 5);
      }
    }
    for (int k = 0; k < 3; k++) {   // the ticket gates
      const float x = X[k] + 0.10f, gy = ground(x, GATE_Z - 0.3f);
      K.box(PAINT, x - 0.13f, x + 0.13f, gy - 0.3f, gy + 1.12f, GATE_Z - 0.55f, GATE_Z - 0.25f, c.yellow);
      K.box(PAINT, x - 0.14f, x + 0.14f, gy + 0.78f, gy + 1.0f, GATE_Z - 0.57f, GATE_Z - 0.23f, c.black);
      snowLump(K, vec3(x, gy + 1.10f, GATE_Z - 0.4f), 0.15f, 0.07f, 0.17f, 8);
      K.bar(METAL, vec3(x + 0.13f, gy + 0.72f, GATE_Z - 0.4f), vec3(x + 0.62f, gy + 0.72f, GATE_Z - 0.62f), 0.04f, c.steel, true);
    }
  }
  return assemble(dev, "chair_terminal_own", K, nullptr, &S, upload(dev, g), 0.35f);
}

// ------------------------------------------------------------------ the towers
std::shared_ptr<Model> buildLiftTower(gfx::Device& dev, float s, bool gondola) {
  MeshKit H(KINDS), L(KINDS);
  const Col& c = C();
  const float R0 = gondola ? 0.46f : 0.31f;
  for (int lod = 0; lod < 2; lod++) {
    MeshKit& K = lod ? L : H;
    // the cross-arm: a box truss, deeper in the middle
    const float a = s + 0.35f;
    if (lod) { K.box(METAL, -a, a, -0.95f, -0.62f, -0.18f, 0.18f, c.galv); }
    else {
      for (float z : {-0.24f, 0.24f}) {
        K.bar(METAL, vec3(-a, -0.62f, z), vec3(a, -0.62f, z), 0.11f, c.galv);
        K.bar(METAL, vec3(-a, -0.72f, z), vec3(0, -1.35f, z), 0.10f, c.galv); K.bar(METAL, vec3(a, -0.72f, z), vec3(0, -1.35f, z), 0.10f, c.galv);
        for (int k = 1; k < 4; k++) for (float sx : {-1.f, 1.f}) { const float x = a * float(k) / 4; K.bar(METAL, vec3(sx * x, -0.62f, z), vec3(sx * x, -1.35f + 0.63f * float(k) / 4, z), 0.06f, c.galv); }
      }
      for (float x = -a; x <= a + 0.01f; x += a / 4) K.bar(METAL, vec3(x, -0.62f, -0.24f), vec3(x, -0.62f, 0.24f), 0.06f, c.galv);
      // the catwalk's rail and the lifting frames over it
      for (float z : {-0.62f, 0.62f}) { K.bar(METAL, vec3(-a, 0.42f, z), vec3(a, 0.42f, z), 0.045f, c.steel, true); for (float x = -a; x <= a + 0.01f; x += a / 3) K.bar(METAL, vec3(x, -0.62f, z), vec3(x, 0.42f, z), 0.04f, c.steel, true); }
      for (float sx : {-1.f, 1.f}) {
        const float x = sx * (s - 0.55f);
        tube(K, METAL, bend({vec3(x, -0.6f, -0.3f), vec3(x, 1.75f, -0.3f), vec3(x, 1.75f, 0.3f), vec3(x, -0.6f, 0.3f)}, 0.18f), 0.05f, c.galv, 6);
        K.bar(METAL, vec3(x, 1.75f, 0), vec3(sx * (s + 0.25f), 1.75f, 0), 0.08f, c.galv);
      }
      cyl(K, METAL, vec3(0, -0.55f, 0), R0 + 0.08f, R0 + 0.08f, 0.12f, 16, c.galv);
    }
    // the sheave trains: a rocking beam on the inside, the black wheels under the rope
    const int n = gondola ? 10 : 8;
    const float pitch = gondola ? 0.46f : 0.40f, hl = pitch * float(n) / 2;
    for (float sx : {-1.f, 1.f}) {
      const float xb = sx * (s - 0.16f);
      K.box(METAL, xb - 0.05f, xb + 0.05f, -0.40f, -0.20f, -hl, hl, c.steel);
      if (lod) { K.box(MATTE, sx * s - 0.06f, sx * s + 0.06f, -0.36f, -0.05f, -hl, hl, c.rubber); continue; }
      K.bar(METAL, vec3(xb, -0.32f, 0), vec3(sx * (s - 0.16f), -0.70f, 0), 0.14f, c.galv);
      for (int k = 0; k < n; k++) {
        const float z = -hl + pitch * (float(k) + 0.5f);
        cyl(K, MATTE, vec3(sx * s, -0.215f, z), 0.18f, 0.18f, 0.10f, 14, c.rubber, 'x');
        cyl(K, METAL, vec3(sx * s, -0.215f, z), 0.075f, 0.075f, 0.13f, 8, c.steel, 'x');
      }
      // (snow on the arm)
      snowLump(K, vec3(sx * s * 0.55f, -0.58f, 0), s * 0.36f, 0.10f, 0.22f, 10);
    }
  }
  return assemble(dev, gondola ? "gondola_tower" : "chair_tower", H, &L);
}
std::shared_ptr<Model> buildTowerPole(gfx::Device& dev, bool gondola) {
  MeshKit H(KINDS), L(KINDS);
  const Col& c = C();
  const float R = gondola ? 0.46f : 0.31f, D = float(TOWER_SEG);
  cyl(L, METAL, vec3(0, -D / 2, 0), R, R, D, 7, c.galv);
  cyl(H, METAL, vec3(0, -D / 2, 0), R, R, D, 18, c.galv);
  cyl(H, METAL, vec3(0, 0, 0), R + 0.07f, R + 0.07f, 0.09f, 18, c.galv);
  for (float x : {-0.17f, 0.17f}) H.bar(METAL, vec3(x, -D, R + 0.17f), vec3(x, 0, R + 0.17f), 0.035f, c.steel);
  for (int k = 0; k < 15; k++) { const float y = -0.2f - 0.4f * float(k); H.bar(METAL, vec3(-0.17f, y, R + 0.17f), vec3(0.17f, y, R + 0.17f), 0.026f, c.steel); }
  for (float y : {-1.f, -4.f}) for (float x : {-0.17f, 0.17f}) H.bar(METAL, vec3(x, y, R - 0.05f), vec3(x, y, R + 0.17f), 0.03f, c.steel);
  return assemble(dev, gondola ? "gondola_pole" : "chair_pole", H, &L);
}
std::shared_ptr<Model> buildTowerFoot(gfx::Device& dev, bool gondola) {
  MeshKit K(KINDS);
  const Col& c = C();
  const float r = gondola ? 1.5f : 0.95f;
  cyl(K, MATTE, vec3(0, -0.75f, 0), r * 1.08f, r, 2.3f, 18, c.conc);
  snowLump(K, vec3(0, 0.36f, 0), r * 0.98f, 0.24f, r * 0.98f, 14);
  snowLump(K, vec3(r * 0.5f, -0.35f, r * 0.4f), r * 1.35f, 0.62f, r * 1.25f, 12);
  return assemble(dev, "tower_foot", K, nullptr);
}

// ------------------------------------------------------------------ the four-seat chair
const vec3 CHAIR_BAR_HINGE(0, -liftgeo::SEAT_DROP + 0.98f, -0.30f);
std::shared_ptr<Model> buildChair(gfx::Device& dev) {
  MeshKit H(KINDS), L(KINDS);
  const Col& c = C();
  const float Y = -liftgeo::SEAT_DROP, W = 1.30f, top = Y + 2.02f, ox = -0.42f;
  for (int lod = 0; lod < 2; lod++) {
    MeshKit& K = lod ? L : H;
    const int q = lod ? 4 : 8;
    // the grip and the hanger: out past the sheaves, down, back over the middle of the chair
    if (!lod) { K.box(METAL, -0.10f, 0.10f, -0.12f, 0.12f, -0.26f, 0.26f, c.galv); for (float z : {-0.2f, 0.2f}) cyl(K, MATTE, vec3(-0.02f, 0.16f, z), 0.07f, 0.07f, 0.1f, 10, c.rubber, 'x'); }
    std::vector<vec3> arm = {vec3(0, 0, 0), vec3(ox, -0.05f, 0), vec3(ox, -0.95f, 0), vec3(0, -1.55f, 0), vec3(0, top + 0.05f, 0)};
    tube(K, METAL, lod ? arm : bend(arm, 0.34f, 6), 0.055f, c.steel, q);
    if (!lod) { K.box(METAL, -0.14f, 0.14f, top - 0.05f, top + 0.16f, -0.12f, 0.12f, c.black); }
    // the bail: one tube, up one side, over, down the other, and under the seat
    std::vector<vec3> bail = {vec3(-W, Y - 0.08f, 0.30f), vec3(-W, Y - 0.05f, -0.34f), vec3(-W, top - 0.45f, -0.30f), vec3(-W + 0.05f, top, 0), vec3(W - 0.05f, top, 0), vec3(W, top - 0.45f, -0.30f), vec3(W, Y - 0.05f, -0.34f), vec3(W, Y - 0.08f, 0.30f)};
    tube(K, METAL, lod ? bail : bend(bail, 0.26f, 6), 0.042f, c.steel, q);
    for (float z : {-0.26f, 0.22f}) K.bar(METAL, vec3(-W, Y - 0.10f, z), vec3(W, Y - 0.10f, z), 0.05f, c.steel);
    for (float y : {0.18f, 0.66f}) K.bar(METAL, vec3(-W, Y + y, -0.40f - 0.14f * y), vec3(W, Y + y, -0.40f - 0.14f * y), 0.045f, c.steel);
    if (lod) {
      K.box(MATTE, -W + 0.05f, W - 0.05f, Y - 0.06f, Y + 0.02f, -0.30f, 0.28f, c.seat);
      Geo b = boxGeo(2 * W - 0.1f, 0.62f, 0.06f); b.rotateX(-0.14f).translate(0, Y + 0.42f, -0.40f); K.add(MATTE, std::move(b), c.slat);
      continue;
    }
    // four padded seats, each with its own back; snow lying on the empty ones' edges
    const float w = (2 * W - 0.12f) / 4;
    for (int k = 0; k < 4; k++) {
      const float x0 = -W + 0.06f + w * float(k) + 0.025f, x1 = x0 + w - 0.05f, xm = (x0 + x1) / 2;
      Geo seat = loft([&](float i) { return std::vector<vec2>{{x1 - i, -0.30f + i}, {x1 - i, 0.27f - i}, {x0 + i, 0.27f - i}, {x0 + i, -0.30f + i}}; }, {{Y - 0.07f, 0.01f}, {Y - 0.02f, 0.f}, {Y + 0.015f, 0.02f}, {Y + 0.03f, 0.07f}}, true, true);
      K.add(MATTE, std::move(seat), c.seat);
      for (int j = 0; j < 3; j++) { Geo b = boxGeo(x1 - x0, 0.165f, 0.055f); b.rotateX(-0.14f).translate(xm, Y + 0.20f + 0.195f * float(j), -0.365f - 0.027f * float(j)); K.add(MATTE, std::move(b), j == 1 ? c.seat : c.slat); }
    }
    snowLump(K, vec3(0, Y + 0.70f, -0.43f), W * 0.92f, 0.055f, 0.055f, 12);
    // arm rests
    for (float sx : {-1.f, 1.f}) tube(K, METAL, bend({vec3(sx * W, Y + 0.34f, -0.33f), vec3(sx * W, Y + 0.34f, 0.12f), vec3(sx * W, Y - 0.05f, 0.24f)}, 0.1f), 0.024f, c.steel, 6);
  }
  return assemble(dev, "chair_quad", H, &L);
}
std::shared_ptr<Model> buildChairBar(gfx::Device& dev) {
  // (closed: its frame comes from the hinge over the shoulders forward and down in front of the riders, the foot rests)
  MeshKit K(KINDS);
  const Col& c = C();
  const float W = 1.22f, up = -0.98f;
  for (float sx : {-1.f, 1.f}) tube(K, METAL, bend({vec3(sx * W, 0, 0), vec3(sx * W, -0.05f, 0.42f), vec3(sx * W, -0.52f, 0.74f)}, 0.16f), 0.024f, c.steel, 6);
  K.bar(METAL, vec3(-W, -0.52f, 0.74f), vec3(W, -0.52f, 0.74f), 0.052f, c.steel, true);
  for (float x : {-0.93f, -0.31f, 0.31f, 0.93f}) cyl(K, MATTE, vec3(x, -0.52f, 0.74f), 0.042f, 0.042f, 0.34f, 10, c.black, 'x');
  for (float x : {-0.62f, 0.62f}) {
    tube(K, METAL, bend({vec3(x, -0.52f, 0.74f), vec3(x, up - 0.10f, 0.78f), vec3(x, up - 0.46f, 0.62f)}, 0.1f), 0.02f, c.steel, 6);
    K.bar(METAL, vec3(x - 0.42f, up - 0.46f, 0.62f), vec3(x + 0.42f, up - 0.46f, 0.62f), 0.045f, c.steel, true);
  }
  return assemble(dev, "chair_bar", K, nullptr);
}

// ------------------------------------------------------------------ the cabin
namespace {
constexpr float CAB_W = 1.12f, CAB_L = 1.36f, CAB_Y0 = -3.06f, CAB_Y1 = -0.94f, DOOR = 0.62f;
std::vector<vec2> cabRing(float in) {   // a rounded rectangle
  std::vector<vec2> o;
  const float w = CAB_W - in, l = CAB_L - in, r = std::max(0.06f, 0.34f - in * 0.6f);
  const vec2 q[4] = {{w - r, l - r}, {-w + r, l - r}, {-w + r, -l + r}, {w - r, -l + r}};
  for (int k = 0; k < 4; k++) for (int i = 0; i <= 5; i++) { const float a = PI / 2 * (float(k) + float(i) / 5); o.push_back(q[k] + vec2(std::cos(a), std::sin(a)) * r); }
  return o;
}
// a band of the shell between two heights, with the door's opening (x < 0, |z| < DOOR) left out
Geo band(const std::vector<vec2>& prof, bool door, bool inside) {
  Geo g;
  const size_t R = prof.size();
  std::vector<std::vector<vec2>> P;
  for (const vec2& p : prof) {
    std::vector<vec2> r = cabRing(p.y), o;
    for (size_t j = 0; j < r.size(); j++) {   // (points put in at the opening's edges)
      const vec2 a = r[j], b = r[(j + 1) % r.size()];
      o.push_back(a);
      if (a.x < 0 && b.x < 0 && a.y > DOOR && b.y < -DOOR) { o.push_back({a.x, DOOR}); o.push_back({a.x, -DOOR}); }
    }
    P.push_back(o);
  }
  const uint32_t n = uint32_t(P[0].size());
  for (size_t i = 0; i < R; i++) for (const vec2& q : P[i]) g.pos.push_back(vec3(q.x, prof[i].x, q.y));
  for (uint32_t i = 0; i + 1 < uint32_t(R); i++) for (uint32_t j = 0; j < n; j++) {
    const uint32_t a = i * n + j, b = i * n + (j + 1) % n, c = a + n, d = b + n;
    if (door && g.pos[a].x < 0 && g.pos[a].z < DOOR + 0.01f && g.pos[a].z > -DOOR + 0.01f && std::fabs(g.pos[b].z) < DOOR + 0.01f && g.pos[b].x < -0.5f) continue;
    if (inside) for (uint32_t t : {a, b, c, b, d, c}) g.idx.push_back(t); else for (uint32_t t : {a, c, b, b, c, d}) g.idx.push_back(t);
  }
  g.nor.assign(g.pos.size(), vec3(0, 1, 0));
  g.smoothNormals();
  g.uv.assign(g.pos.size(), vec2(0));
  return g;
}
} // namespace
std::shared_ptr<Model> buildCabin(gfx::Device& dev, const FontSet& fonts) {
  MeshKit H(KINDS), L(KINDS);
  const Col& c = C();
  Signs S;
  const float yb = CAB_Y0, ys = yb + 0.86f, yw = CAB_Y1 - 0.24f;   // floor, sill, the windows' top
  for (int lod = 0; lod < 2; lod++) {
    MeshKit& K = lod ? L : H;
    const bool door = !lod;
    K.add(PAINT, band({{yb, 0.16f}, {yb + 0.10f, 0.05f}, {yb + 0.30f, 0.f}, {ys, 0.f}}, door, false), c.red);
    K.add(PAINT, band({{yw, 0.10f}, {yw + 0.10f, 0.09f}}, false, false), c.black);
    K.add(PAINT, loft([](float i) { return cabRing(i); }, {{yw + 0.10f, 0.05f}, {yw + 0.16f, 0.02f}, {yw + 0.24f, 0.05f}, {yw + 0.33f, 0.20f}, {yw + 0.38f, 0.45f}}, true, false), c.red);
    K.add(MATTE, loft([](float i) { return cabRing(i); }, {{yw + 0.27f, 0.12f}, {yw + 0.38f, 0.16f}, {yw + 0.46f, 0.34f}, {yw + 0.50f, 0.62f}}, true, false), c.snow);
    if (lod) { K.add(PAINT, band({{ys, 0.f}, {yw, 0.10f}}, false, false), c.glass); K.bar(METAL, vec3(-0.42f, -0.9f, 0), vec3(0, 0, 0), 0.10f, c.steel); continue; }
    K.add(MATTE, band({{yb + 0.1f, 0.10f}, {ys, 0.05f}}, true, true), c.slat);                             // the lining
    K.add(GLASS, band({{ys, 0.015f}, {yw, 0.105f}}, true, false), c.white);
    // the black pillars at the corners and beside the door, the sill and the belt
    for (float sx : {-1.f, 1.f}) for (float sz : {-1.f, 1.f}) for (int k = 0; k < 3; k++) {
      const float a = PI / 4 + (float(k) - 1) * 0.42f, r = 0.30f, x = CAB_W - 0.34f + std::cos(a) * (r + 0.035f), z = CAB_L - 0.34f + std::sin(a) * (r + 0.035f);
      K.bar(PAINT, vec3(sx * x, ys, sz * z), vec3(sx * (x - 0.075f), yw, sz * (z - 0.075f)), 0.11f, c.black);
    }
    for (float sz : {-1.f, 1.f}) { K.bar(PAINT, vec3(-CAB_W, yb + 0.1f, sz * (DOOR + 0.05f)), vec3(-CAB_W, ys, sz * (DOOR + 0.05f)), 0.10f, c.redD); K.bar(PAINT, vec3(-CAB_W + 0.01f, ys, sz * (DOOR + 0.05f)), vec3(-CAB_W + 0.10f, yw, sz * (DOOR + 0.05f)), 0.10f, c.black); }
    K.box(METAL, -CAB_W - 0.05f, -CAB_W + 0.06f, yw - 0.02f, yw + 0.07f, -CAB_L + 0.30f, CAB_L - 0.30f, c.steel);   // the doors' rail
    { std::vector<vec3> r; for (const vec2& q : cabRing(-0.025f)) r.push_back({q.x, yb + 0.12f, q.y}); r.push_back(r[0]); tube(K, MATTE, r, 0.035f, c.black, 6); }
    K.box(MATTE, -CAB_W + 0.10f, CAB_W - 0.10f, yb + 0.02f, yb + 0.09f, -CAB_L + 0.14f, CAB_L - 0.14f, c.floor);
    for (float sz : {-1.f, 1.f}) {   // two benches facing each other
      const float z0 = sz * (CAB_L - 0.16f), z1 = sz * (CAB_L - 0.62f);
      K.box(PAINT, -CAB_W + 0.16f, CAB_W - 0.16f, yb + 0.09f, yb + 0.42f, std::min(z0, z1 + sz * 0.1f), std::max(z0, z1 + sz * 0.1f), c.steel);
      K.box(MATTE, -CAB_W + 0.14f, CAB_W - 0.14f, yb + 0.42f, yb + 0.52f, std::min(z0, z1), std::max(z0, z1), c.seat);
      K.box(MATTE, -CAB_W + 0.18f, CAB_W - 0.18f, yb + 0.55f, yb + 1.02f, sz * (CAB_L - 0.16f) - 0.04f, sz * (CAB_L - 0.16f) + 0.04f, c.seat);
    }
    K.box(METAL, -CAB_W - 0.20f, -CAB_W - 0.02f, yb - 0.02f, yb + 0.03f, -0.55f, 0.55f, c.steel);            // the step
    for (float sz : {-1.f, 1.f}) for (float x : {-0.35f, 0.f, 0.35f}) K.bar(METAL, vec3(x, yb + 0.30f, sz * (CAB_L + 0.09f)), vec3(x, yb + 0.72f, sz * (CAB_L + 0.09f)), 0.03f, c.steel);
    // the hanger: from the roof up, out past the sheaves, to the grip
    K.box(METAL, -0.26f, 0.26f, yw + 0.40f, yw + 0.56f, -0.34f, 0.34f, c.galv);
    tube(K, METAL, bend({vec3(0, yw + 0.45f, 0), vec3(0, yw + 0.72f, 0), vec3(-0.46f, -0.42f, 0), vec3(-0.46f, -0.05f, 0), vec3(0, 0, 0)}, 0.18f, 5), 0.075f, c.steel, 8);
    K.box(METAL, -0.12f, 0.12f, -0.14f, 0.14f, -0.34f, 0.34f, c.galv);
    // the lettering
    sign(S, vec3(CAB_W + 0.004f, ys - 0.24f, 0), vec3(1, 0, 0), 1.35f, 0.27f, vec4(0, 0, 1, 1));
    for (float sz : {-1.f, 1.f}) sign(S, vec3(0, ys - 0.20f, sz * (CAB_L + 0.004f)), vec3(0, 0, sz), 1.0f, 0.20f, vec4(0, 0, 1, 1));
  }
  Canvas2D g(640, 128, &fonts);
  g.fillStyle("#c3161c"); g.fillRect(0, 0, 640, 128);
  g.fillStyle("#ffffff"); g.textAlign("center"); g.textBaseline("alphabetic");
  fitText(g, "SKI LEGACY", 320, 94, 92, 600);
  return assemble(dev, "cabin_own", H, &L, &S, upload(dev, g));
}
std::shared_ptr<Model> buildCabinDoor(gfx::Device& dev, int which) {
  MeshKit K(KINDS);
  const Col& c = C();
  const float yb = CAB_Y0, ys = yb + 0.86f, yw = CAB_Y1 - 0.24f, z0 = which < 0 ? -DOOR : 0.f, z1 = which < 0 ? 0.f : DOOR, x = -CAB_W - 0.03f;
  K.box(PAINT, x - 0.02f, x + 0.02f, yb + 0.08f, ys, z0 + 0.01f, z1 - 0.01f, c.red);
  for (float z : {z0 + 0.03f, z1 - 0.03f}) K.bar(PAINT, vec3(x, ys, z), vec3(x + 0.09f, yw, z), 0.055f, c.black);
  K.bar(PAINT, vec3(x, ys, z0 + 0.01f), vec3(x, ys, z1 - 0.01f), 0.05f, c.black);
  K.bar(PAINT, vec3(x + 0.09f, yw, z0 + 0.01f), vec3(x + 0.09f, yw, z1 - 0.01f), 0.05f, c.black);
  K.quad(GLASS, vec3(x, ys, z0), vec3(x, ys, z1), vec3(x + 0.09f, yw, z1), vec3(x + 0.09f, yw, z0), c.white);
  K.bar(METAL, vec3(x - 0.05f, ys + 0.06f, which < 0 ? z1 - 0.07f : z0 + 0.07f), vec3(x - 0.02f, ys + 0.40f, which < 0 ? z1 - 0.07f : z0 + 0.07f), 0.028f, c.steel, true);
  return assemble(dev, "cabin_door", K, nullptr);
}

std::shared_ptr<Model> buildNameBoard(gfx::Device& dev, const FontSet& fonts, int number, const std::string& name, const char* kind, const vec3& c, const vec3& n, float w, float h) {
  const int H = 144, W = std::clamp(int(float(H) * w / h), 256, 2048), box = H;
  Canvas2D g(W, H, &fonts);
  g.fillStyle("#f4f1ea"); g.fillRect(0, 0, float(W), float(H));
  g.fillStyle("#c8202c"); g.fillRect(0, 0, float(box), float(H));
  g.fillStyle("#ffffff"); g.textAlign("center"); fitText(g, std::to_string(number), float(box) / 2, 110, 110, float(box) - 24);
  const float kw = float(W) * 0.2f;
  g.textAlign("left"); g.fillStyle("#17191b"); fitText(g, name, float(box) + 34, 106, 98, float(W - box) - 34 - (*kind ? kw + 40 : 30));
  if (*kind) { g.textAlign("right"); g.fillStyle("#5b6166"); fitText(g, kind, float(W) - 26, 98, 52, kw); }
  Signs S;
  sign(S, c, n, w, h, vec4(0, 0, 1, 1));
  MeshKit K(KINDS);
  return assemble(dev, "name_board", K, nullptr, &S, upload(dev, g), 0.35f);
}

} // namespace sl
