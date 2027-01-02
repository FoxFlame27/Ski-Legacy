#include "game/cockpit.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "engine/asset_manager.h"
#include "game/cabin.h"
#include "game/car_dyn.h"
#include "world/world.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sl {

namespace {
enum Car { Golf, Rs6, Tesla, X3, Yaris, Sls, Huracan, Etron, Gls, Taycan, H125, NCAR };
// the helicopter's gauges, in the order of its screens
enum Gauge { Asi, Horizon, Alti, Vario, Hsi, Rotor, Aux0, Aux1, Aux2, Aux3, Aux4, Clock, Compass, Gps, VemdT, VemdB, Warn, ExitL, ExitR };
const char* const NAMES[NCAR] = {"car_vw_golf_gti", "car_audi_rs6", "car_tesla_m3", "car_bmw_x3", "car_toyota_gr_yaris", "car_mercedes_sls", "car_lamborghini_huracan", "car_audi_etron_gt", "car_mercedes_gls", "car_porsche_taycan", "heli_h125"};
constexpr float DEGF = 0.01745329f;
constexpr int MAXQ = 12000;

vec2 pol(vec2 m, float r, float t) { return m + vec2(std::sin(t), std::cos(t)) * r; }   // (a clock's angle: 0 up, clockwise)
float sat(float x) { return std::clamp(x, 0.f, 1.f); }

/// one screen's painted face: a canvas in the screen's own metres
struct Face {
  Canvas2D c;
  float s, a0, b1;
  Face(float a0_, float b0, float a1, float b1_, float ppm, const FontSet* f) : c(std::max(8, int((a1 - a0_) * ppm)), std::max(8, int((b1_ - b0) * ppm)), f), s(ppm), a0(a0_), b1(b1_) {}
  float X(float a) const { return (a - a0) * s; }
  float Y(float b) const { return (b1 - b) * s; }
  void bg(const char* top, const char* bottom) {
    c.fillGradient(false, 0, 0, 0, 0, float(c.height()), 0, {{0.f, Canvas2D::parseColor(top)}, {1.f, Canvas2D::parseColor(bottom)}});
    c.fillRect(0, 0, float(c.width()), float(c.height()));
  }
  void glow(float a, float b, float r, const char* css, float k) {
    vec4 q = Canvas2D::parseColor(css), z = q;
    q.w = k; z.w = 0;
    c.fillGradient(true, X(a), Y(b), 0, X(a), Y(b), r * s, {{0.f, q}, {0.55f, vec4(q.x, q.y, q.z, k * 0.35f)}, {1.f, z}});
    c.fillRect(X(a) - r * s, Y(b) - r * s, 2 * r * s, 2 * r * s);
  }
  void rect(float x0, float y0, float x1, float y1, float r, const char* css) { c.fillStyle(css); c.beginPath(); c.roundRect(X(x0), Y(y1), (x1 - x0) * s, (y1 - y0) * s, r * s); c.fill(); }
  void frame(float x0, float y0, float x1, float y1, float r, float w, const char* css) { c.strokeStyle(css); c.lineWidth(w * s); c.beginPath(); c.roundRect(X(x0), Y(y1), (x1 - x0) * s, (y1 - y0) * s, r * s); c.stroke(); }
  void line(float x0, float y0, float x1, float y1, float w, const char* css) { c.strokeStyle(css); c.lineWidth(w * s); c.beginPath(); c.moveTo(X(x0), Y(y0)); c.lineTo(X(x1), Y(y1)); c.stroke(); }
  void poly(const std::vector<vec2>& p, float w, const char* css, bool shut = false) {
    c.strokeStyle(css); c.lineWidth(w * s); c.beginPath();
    for (size_t i = 0; i < p.size(); i++) { if (i) c.lineTo(X(p[i].x), Y(p[i].y)); else c.moveTo(X(p[i].x), Y(p[i].y)); }
    if (shut) c.closePath();
    c.stroke();
  }
  void arc(vec2 m, float r, float t0, float t1, float w, const char* css) {
    c.strokeStyle(css); c.lineWidth(w * s); c.beginPath();
    c.arc(X(m.x), Y(m.y), r * s, t0 - float(PI) / 2, t1 - float(PI) / 2); c.stroke();
  }
  void disc(vec2 m, float r, const char* css) { c.fillStyle(css); c.beginPath(); c.arc(X(m.x), Y(m.y), r * s, 0, float(TAU)); c.fill(); }
  /// b: the capitals' middle
  void text(const std::string& t, float a, float b, float h, const char* css, const char* align = "center", bool bold = false, float slant = 0) {
    c.font((bold ? "700 " : "500 ") + std::to_string(std::max(4, int(std::lround(h * s)))) + "px Barlow Condensed");
    c.fillStyle(css); c.textAlign(align); c.textBaseline("alphabetic");
    c.save();
    if (slant != 0) { const float y = Y(b) + 0.35f * h * s; c.setTransform(1, 0, -slant, 1, slant * y, 0); }
    c.fillText(t, X(a), Y(b) + 0.35f * h * s);
    c.restore();
  }
  /// a round scale: n0..n1 from angle t0 to t1, a number every `big`, a stroke every `small`
  void scale(vec2 m, float r, float t0, float t1, float n0, float n1, float big, float small, float redFrom, float numR, float numH, const char* ink, const char* fine, const char* red, bool upright = true, float slant = 0) {
    for (float v = n0; v <= n1 + small * 0.1f; v += small) {
      const float t = t0 + (t1 - t0) * (v - n0) / (n1 - n0), q = v / big;
      const bool major = std::fabs(q - std::round(q)) < 0.02f;
      const vec2 p = pol(m, r, t), i = pol(m, r - (major ? 0.13f : 0.065f) * r, t);
      line(p.x, p.y, i.x, i.y, (major ? 0.022f : 0.011f) * r, v >= redFrom ? red : major ? ink : fine);
      if (major && numH > 0) { const vec2 n = pol(m, numR, t); text(std::to_string(int(std::lround(v))), n.x, n.y, numH, v >= redFrom ? red : ink, "center", true, slant); }
    }
    (void)upright;
  }
};

std::vector<vec2> box(float a0, float b0, float a1, float b1, float r, int n = 6) {
  std::vector<vec2> p;
  const vec2 c[4] = {{a1 - r, b1 - r}, {a0 + r, b1 - r}, {a0 + r, b0 + r}, {a1 - r, b0 + r}};
  for (int k = 0; k < 4; k++) for (int i = 0; i <= n; i++) { const float t = (float(k) + float(i) / float(n)) * float(PI) / 2; p.push_back(c[k] + vec2(std::cos(t), std::sin(t)) * r); }
  return p;
}
std::vector<vec2> ringOf(vec2 m, float r, int n = 72) { std::vector<vec2> p; for (int i = 0; i < n; i++) { const float t = float(TAU) * float(i) / float(n); p.push_back(m + vec2(std::cos(t), std::sin(t)) * r); } return p; }
/// its corners rounded (a screen cut to its bezel)
std::vector<vec2> soften(const std::vector<vec2>& p, float r) {
  std::vector<vec2> o;
  for (size_t i = 0; i < p.size(); i++) {
    const vec2 a = p[(i + p.size() - 1) % p.size()], b = p[i], c = p[(i + 1) % p.size()];
    const float la = glm::length(a - b), lc = glm::length(c - b), k = std::min({r, la * 0.45f, lc * 0.45f});
    const vec2 s = b + (a - b) / la * k, e = b + (c - b) / lc * k;
    for (int j = 0; j <= 4; j++) { const float t = float(j) / 4; o.push_back((1 - t) * (1 - t) * s + 2 * t * (1 - t) * b + t * t * e); }
  }
  return o;
}

// the BMW's scales run round two open hexagons, mirrored
const std::vector<vec2> HEX = {{-0.052f, -0.0375f}, {-0.104f, -0.0325f}, {-0.1255f, 0.006f}, {-0.101f, 0.047f}, {-0.046f, 0.0535f}};
std::vector<vec2> mirrored(std::vector<vec2> p) { for (vec2& q : p) q.x = -q.x; return p; }
vec2 along(const std::vector<vec2>& p, float t, vec2* dir = nullptr) {
  float L = 0;
  for (size_t i = 1; i < p.size(); i++) L += glm::length(p[i] - p[i - 1]);
  float d = sat(t) * L;
  for (size_t i = 1; i < p.size(); i++) {
    const float l = glm::length(p[i] - p[i - 1]);
    if (d <= l || i + 1 == p.size()) { if (dir) *dir = (p[i] - p[i - 1]) / l; return p[i - 1] + (p[i] - p[i - 1]) * std::min(1.f, d / l); }
    d -= l;
  }
  return p.back();
}
// the Model 3's dash: the seam under its suede (z over |x|, every 10 cm), the wood's upper edge
const float SEAM[8] = {1.0600f, 1.0570f, 1.0500f, 1.0400f, 1.0250f, 1.0100f, 0.9940f, 0.9810f}, WOOD[8] = {0.9430f, 0.9440f, 0.9460f, 0.9490f, 0.9520f, 0.9560f, 0.9600f, 0.9660f};
float lerpT(const float (&T)[8], float x) { const float u = std::min(6.999f, std::fabs(x) * 10); const int i = int(u); return T[i] + (T[i + 1] - T[i]) * (u - float(i)); }
} // namespace

Cockpit::Cockpit(VehicleModels& m, const World& w, const Transport& t) : models_(m), world_(w), t_(t) {}
Cockpit::~Cockpit() = default;   // (the textures and buffers go with the device)

// ---------------------------------------------------------------- the glyphs, lamps and brushes, white with their shape in the alpha
void Cockpit::atlas() {
  constexpr int S = 1024;
  Canvas2D c(S, S, models_.fonts());
  float x = 4, y = 4, row = 0;
  auto place = [&](float w, float h) { if (x + w + 6 > float(S)) { x = 4; y += row + 6; row = 0; } const vec2 p(x, y); x += w + 6; row = std::max(row, h); return p; };
  auto uv = [&](vec2 p, float w, float h) { Glyph g; g.u0 = p / float(S); g.u1 = (p + vec2(w, h)) / float(S); return g; };
  c.fillStyle("#ffffff"); c.strokeStyle("#ffffff");
  c.textAlign("left"); c.textBaseline("alphabetic");
  const float PX[3] = {44, 44, 116};
  for (int f = 0; f < 3; f++) {
    c.font(std::string(f == 0 ? "500 " : "700 ") + std::to_string(int(PX[f])) + "px Barlow Condensed");
    for (int ch = 32; ch < 128; ch++) {
      if (f == 2 && !(std::isdigit(ch) || std::strchr("PRNDS-+ .:", ch) || ch == 127)) { continue; }
      const std::string s = ch == 127 ? std::string("\xC2\xB0") : std::string(1, char(ch));
      const float adv = c.measureText(s), w = adv + 6, h = PX[f] * 1.16f;
      const vec2 p = place(w, h);
      c.fillText(s, p.x + 3, p.y + PX[f] * 0.88f);
      Glyph g = uv(p, w, h);
      g.w = w / PX[f]; g.adv = adv / PX[f];
      font_[f][size_t(ch)] = g;
    }
  }
  { const vec2 p = place(16, 16); c.fillRect(p.x, p.y, 16, 16); solid_ = uv(p + vec2(6), 4, 4); }
  { const vec2 p = place(64, 24);   // a stroke with soft edges
    for (int i = 0; i < 24; i++) { c.fillColor(vec4(1, 1, 1, sat((11.5f - std::fabs(float(i) - 11.5f)) / 4))); c.fillRect(p.x, p.y + float(i), 64, 1); }
    soft_ = uv(p + vec2(20, 0), 24, 24); }
  c.fillStyle("#ffffff");
  { const vec2 p = place(100, 100); c.beginPath(); c.arc(p.x + 50, p.y + 50, 47, 0, 6.2832f); c.fill(); disc_ = uv(p, 100, 100); }
  for (int i = 0; i < NICON; i++) {
    const vec2 p = place(80, 80);
    c.save(); c.translate(p.x + 40, p.y + 40); c.lineWidth(5); c.lineCap("round");
    auto L = [&](float x0, float y0, float x1, float y1) { c.beginPath(); c.moveTo(x0, y0); c.lineTo(x1, y1); c.stroke(); };
    switch (i) {
      case Lamp: c.beginPath(); c.moveTo(2, -20); c.bezierCurveTo(34, -20, 34, 20, 2, 20); c.closePath(); c.stroke(); for (int k = 0; k < 4; k++) L(-8, -15 + float(k) * 10, -30, -9 + float(k) * 10); break;
      case Hand: c.beginPath(); c.arc(0, 0, 20, 0, 6.2832f); c.stroke(); c.beginPath(); c.arc(0, 0, 31, 2.4f, 3.9f); c.stroke(); c.beginPath(); c.arc(0, 0, 31, -0.75f, 0.75f); c.stroke();
        c.font("700 34px Barlow Condensed"); c.textAlign("center"); c.fillText("P", 0, 12); c.textAlign("left"); break;
      case Motor: c.beginPath(); c.moveTo(-22, -12); c.lineTo(-10, -12); c.lineTo(-4, -20); c.lineTo(14, -20); c.lineTo(20, -10); c.lineTo(28, -10); c.lineTo(28, 14); c.lineTo(18, 14); c.lineTo(10, 22); c.lineTo(-14, 22); c.lineTo(-22, 12); c.closePath(); c.stroke(); L(-32, -8, -32, 10); L(-32, 1, -22, 1); break;
      case Frost: for (int k = 0; k < 3; k++) { const float t = float(k) * 1.0472f; const vec2 d(std::sin(t), std::cos(t)), n(d.y, -d.x); L(-d.x * 30, -d.y * 30, d.x * 30, d.y * 30); for (float e : {-1.f, 1.f}) for (float q : {-1.f, 1.f}) L(d.x * 16 * e, d.y * 16 * e, d.x * 25 * e + n.x * 9 * q, d.y * 25 * e + n.y * 9 * q); } break;
      case Arrow: c.beginPath(); c.moveTo(0, -34); c.lineTo(24, 28); c.lineTo(0, 14); c.lineTo(-24, 28); c.closePath(); c.fill(); break;
      case Pump: c.beginPath(); c.roundRect(-22, -26, 26, 52, 4); c.stroke(); L(-16, -8, -2, -8); c.beginPath(); c.moveTo(4, -2); c.lineTo(14, 2); c.lineTo(14, 18); c.lineTo(24, 18); c.lineTo(24, -12); c.lineTo(12, -24); c.stroke(); break;
      case Cell: c.beginPath(); c.roundRect(-28, -14, 50, 28, 5); c.stroke(); c.fillRect(24, -6, 6, 12); c.beginPath(); c.moveTo(0, -10); c.lineTo(-10, 3); c.lineTo(-2, 3); c.lineTo(-6, 11); c.lineTo(6, -3); c.lineTo(-2, -3); c.closePath(); c.fill(); break;
      default: c.beginPath(); c.moveTo(-18, -6); c.lineTo(-12, -24); c.lineTo(12, -24); c.lineTo(18, -6); c.closePath(); c.stroke(); L(-18, -4, 18, -4); for (float q : {-12.f, 12.f}) { c.beginPath(); c.moveTo(q, 6); c.bezierCurveTo(q + 10, 14, q - 10, 20, q, 30); c.stroke(); } break;
    }
    c.restore();
    icons_[size_t(i)] = uv(p, 80, 80);
  }
  if (y + row > float(S)) SL_WARN("cockpit: the glyph sheet is full");
  std::vector<uint8_t> px = c.pixels();
  for (size_t i = 0; i + 3 < px.size(); i += 4) px[i] = px[i + 1] = px[i + 2] = 255;   // (no dark fringe where the shapes end)
  gfx::TextureDesc d;
  d.width = d.height = S; d.format = gfx::TexFormat::SRGBA8; d.anisotropy = 8; d.wrap = gfx::Wrap::Clamp;
  atlas_ = models_.device()->createTexture(d, px.data());
}

void Cockpit::buffers() {
  gfx::Device& dev = *models_.device();
  std::vector<uint32_t> idx;
  idx.reserve(size_t(MAXQ) * 6);
  for (uint32_t q = 0; q < uint32_t(MAXQ); q++) for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) idx.push_back(q * 4 + k);
  constexpr uint32_t st = 28;
  vbo_ = dev.createBuffer(gfx::BufferUsage::Vertex, nullptr, size_t(MAXQ) * 4 * st, true);
  ibo_ = dev.createIndices(idx.data(), idx.size());
  vi_ = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, st}, {1, 0, 3, gfx::AttribType::Byte, true, 12, st},
                               {2, 0, 2, gfx::AttribType::Float, false, 16, st}, {7, 0, 3, gfx::AttribType::UByte, true, 24, st}}, {vbo_}, ibo_);
  batch_ = std::make_shared<Model>();
  batch_->name = "cockpit";
  for (int l = 0; l < LAYERS; l++) {
    batch_->meshes.push_back(Mesh{});
    Node n; n.name = "layer"; n.mesh = l;
    batch_->nodes.push_back(n); batch_->roots.push_back(l);
    for (int c = 0; c < NCOL; c++) {
      Material m;
      m.baseColor = vec4(0, 0, 0, 1); m.metallic = 0; m.roughness = 0.9f; m.baseTex = atlas_; m.alpha = Material::Alpha::Blend; m.shading = 7; m.doubleSided = true;
      batch_->materials.push_back(m);
    }
  }
}

// ---------------------------------------------------------------- brushes
void Cockpit::quad(int layer, Col c, const vec2 (&p)[4], const vec2 (&uv)[4]) {
  auto& v = ink_[layer][c];
  for (int k = 0; k < 4; k++) v.push_back({at(p[k].x, p[k].y, layer), uv[k]});
}
void Cockpit::rect(int layer, Col c, float a0, float b0, float a1, float b1) {
  const vec2 u = (solid_.u0 + solid_.u1) * 0.5f;
  quad(layer, c, {{a0, b0}, {a1, b0}, {a1, b1}, {a0, b1}}, {u, u, u, u});
}
void Cockpit::line(int layer, Col c, vec2 p, vec2 q, float w) {
  vec2 d = q - p;
  const float l = glm::length(d);
  if (l < 1e-6f) return;
  d /= l;
  const vec2 n = vec2(-d.y, d.x) * w * 0.62f;   // (the brush's soft edge lies half outside)
  quad(layer, c, {p - n, q - n, q + n, p + n}, {{soft_.u0.x, soft_.u1.y}, {soft_.u1.x, soft_.u1.y}, {soft_.u1.x, soft_.u0.y}, {soft_.u0.x, soft_.u0.y}});
}
void Cockpit::arc(int layer, Col c, vec2 m, float r0, float r1, float t0, float t1) {
  if (std::fabs(t1 - t0) < 1e-4f) return;
  const int n = std::max(1, int(std::ceil(std::fabs(t1 - t0) / (4 * DEGF))));
  const vec2 lo(soft_.u0.x, soft_.u1.y), hi(soft_.u0.x, soft_.u0.y);
  const float e = (r1 - r0) * 0.12f;
  for (int i = 0; i < n; i++) {
    const float a = t0 + (t1 - t0) * float(i) / float(n), b = t0 + (t1 - t0) * float(i + 1) / float(n);
    quad(layer, c, {pol(m, r0 - e, a), pol(m, r0 - e, b), pol(m, r1 + e, b), pol(m, r1 + e, a)}, {lo, lo, hi, hi});
  }
}
void Cockpit::needle(int layer, Col c, vec2 m, float t, float r0, float r1, float w0, float w1) {
  const vec2 d(std::sin(t), std::cos(t)), n(d.y, -d.x), p = m + d * r0, q = m + d * r1;
  quad(layer, c, {p - n * w0, q - n * w1, q + n * w1, p + n * w0}, {{soft_.u0.x, soft_.u1.y}, {soft_.u1.x, soft_.u1.y}, {soft_.u1.x, soft_.u0.y}, {soft_.u0.x, soft_.u0.y}});
}
void Cockpit::disc(int layer, Col c, vec2 m, float r) {
  r *= 50.f / 47;
  quad(layer, c, {m + vec2(-r, -r), m + vec2(r, -r), m + vec2(r, r), m + vec2(-r, r)}, {{disc_.u0.x, disc_.u1.y}, {disc_.u1.x, disc_.u1.y}, {disc_.u1.x, disc_.u0.y}, {disc_.u0.x, disc_.u0.y}});
}
void Cockpit::icon(int layer, Col c, Icon i, vec2 m, float size, float turn) {
  const Glyph& g = icons_[size_t(i)];
  const float h = size * 0.62f, cs = std::cos(turn), sn = std::sin(turn);
  auto P = [&](float x, float y) { return m + vec2(x * cs + y * sn, -x * sn + y * cs) * h; };
  quad(layer, c, {P(-1, -1), P(1, -1), P(1, 1), P(-1, 1)}, {{g.u0.x, g.u1.y}, {g.u1.x, g.u1.y}, {g.u1.x, g.u0.y}, {g.u0.x, g.u0.y}});
}
// align -1 left, 0 right, 1 middle; p.y the capitals' middle; the width written
float Cockpit::text(int layer, Col c, const std::string& s, vec2 p, float h, int align, int font, float slant) {
  const auto& F = font_[font];
  auto idx = [](unsigned char ch) { return ch == 0xB0 ? size_t(127) : ch < 127 ? size_t(ch) : size_t(' '); };
  float w = 0;
  for (unsigned char ch : s) if (ch != 0xC2) w += F[idx(ch)].adv * h;
  float x = align < 0 ? p.x : align == 0 ? p.x - w : p.x - w / 2;
  const float base = p.y - 0.35f * h, pad = 3.f / (font == 2 ? 116 : 44) * h, up = 0.88f * h, down = (1.16f - 0.88f) * h;
  for (unsigned char ch : s) {
    if (ch == 0xC2) continue;
    const Glyph& g = F[idx(ch)];
    if (ch != ' ' && g.w > 0) {
      const float x0 = x - pad, x1 = x0 + g.w * h, y0 = base - down, y1 = base + up;
      quad(layer, c, {{x0 - down * slant, y0}, {x1 - down * slant, y0}, {x1 + up * slant, y1}, {x0 + up * slant, y1}}, {{g.u0.x, g.u1.y}, {g.u1.x, g.u1.y}, {g.u1.x, g.u0.y}, {g.u0.x, g.u0.y}});
    }
    x += g.adv * h;
  }
  return w;
}
void Cockpit::path(int layer, Col c, const std::vector<vec2>& pts, float t0, float t1, float w) {
  const int n = std::max(1, int(std::ceil((t1 - t0) * 44)));
  vec2 a = along(pts, t0);
  for (int i = 1; i <= n; i++) { const vec2 b = along(pts, t0 + (t1 - t0) * float(i) / float(n)); const vec2 d = b - a; const float l = glm::length(d); if (l > 1e-6f) line(layer, c, a - d / l * w * 0.2f, b, w); a = b; }
}
// the limit where you are, as its sign (over a map too); it blinks when you are well over it
void Cockpit::limitSign(vec2 p, float r) {
  if (limit_ <= 0) return;
  if (kmh_ > limit_ + 8 && blink_ > 0.32) return;
  disc(3, Red, p, r); disc(4, Main, p, r * 0.76f);
  text(5, kind_ == Tesla ? White : Dark, std::to_string(limit_), p, r * (limit_ > 99 ? 0.95f : 1.15f), 1, 1);
}
// the warning lamps that are on, side by side round p
void Cockpit::lamps(vec2 p, float size, float gap) {
  struct L { Icon i; Col c; };
  L on[6];
  int n = 0;
  const bool start = s_.start < 1.6 && s_.start > 0.35;   // (the lamp check)
  if (s_.lights || start) on[n++] = {Lamp, Green};
  if (s_.hand || s_.gear == 'P' || start) on[n++] = {Hand, Red};
  if (start || (s_.slip > 0.35 && blink_ < 0.35)) on[n++] = {Skid, Amber};
  if (s_.damage > 35 || start) on[n++] = {Motor, Amber};
  if (temp_ <= 3) on[n++] = {Frost, kind_ == Tesla ? Accent : Amber};
  for (int k = 0; k < n; k++) icon(2, on[k].c, on[k].i, p + vec2((float(k) - float(n - 1) / 2) * gap, 0), size);
}
std::string Cockpit::gearText() const {
  if (s_.gear != 'D') return std::string(1, s_.gear);
  if (!s_.dyn || s_.dyn->electric) return "D";
  return (kind_ == Yaris || kind_ == Huracan ? "" : "D") + std::to_string(s_.gi + 1);
}

// ---------------------------------------------------------------- the map
void Cockpit::gatherMap(double) {
  constexpr int N = 27;
  constexpr double SPAN = 1200, CELL = SPAN / (N - 1);
  if (!world_.hasData()) return;   // (the car viewer: no world)
  const dvec2 me(s_.pos.x, s_.pos.z);
  if (gridAt_ < 0) {
    if (glm::length(me - mapC_) < 170) return;
    nextC_ = me + dvec2(std::sin(s_.yaw), std::cos(s_.yaw)) * 120.0;
    grid_.assign(size_t(N * N), 0.f); next_.clear(); gridAt_ = 0;
  }
  // (a few rows a frame: no hitch)
  for (int k = 0; k < 54 && gridAt_ < N * N; k++, gridAt_++)
    grid_[size_t(gridAt_)] = float(world_.height(nextC_.x - SPAN / 2 + CELL * (gridAt_ % N), nextC_.y - SPAN / 2 + CELL * (gridAt_ / N)));
  if (gridAt_ < N * N) return;
  gridAt_ = -1;
  for (int j = 0; j + 1 < N; j++)
    for (int i = 0; i + 1 < N; i++) {
      const float h[4] = {grid_[size_t(j * N + i)], grid_[size_t(j * N + i + 1)], grid_[size_t((j + 1) * N + i + 1)], grid_[size_t((j + 1) * N + i)]};
      const vec2 q[4] = {{float(i), float(j)}, {float(i + 1), float(j)}, {float(i + 1), float(j + 1)}, {float(i), float(j + 1)}};
      const float lo = std::min({h[0], h[1], h[2], h[3]}), hi = std::max({h[0], h[1], h[2], h[3]});
      const float gap = hi - lo > 110 ? 100.f : 25.f;
      for (float v = std::ceil(lo / gap) * gap; v < hi && next_.size() < 1500; v += gap) {
        vec2 x[4];
        int n = 0;
        for (int e = 0; e < 4; e++) { const float a = h[e], b = h[(e + 1) % 4]; if ((a < v) != (b < v)) x[n++] = q[e] + (q[(e + 1) % 4] - q[e]) * ((v - a) / (b - a)); }
        const uint8_t kind = std::fabs(std::fmod(v, 100.f)) < 1 ? 1 : 0;
        for (int k = 0; k + 1 < n; k += 2) {
          auto wx = [&](float u) { return float(nextC_.x - SPAN / 2 + CELL * double(u)); };
          auto wz = [&](float u) { return float(nextC_.y - SPAN / 2 + CELL * double(u)); };
          next_.push_back({wx(x[k].x), wz(x[k].y), wx(x[k + 1].x), wz(x[k + 1].y), kind});
        }
      }
    }
  for (const sl::Road& r : t_.roads) {
    if (r.depot || r.n < 2) continue;
    const uint8_t kind = r.access ? 2 : 3;
    int last = -1;
    for (int i = 0; i < r.n; i++) {
      const bool in = std::fabs(r.X[size_t(i)] - nextC_.x) < SPAN * 0.6 && std::fabs(r.Z[size_t(i)] - nextC_.y) < SPAN * 0.6;
      if (!in) { last = -1; continue; }
      if (last >= 0 && i + 1 < r.n && r.S[size_t(i)] - r.S[size_t(last)] < 11) continue;
      if (last >= 0) next_.push_back({r.X[size_t(last)], r.Z[size_t(last)], r.X[size_t(i)], r.Z[size_t(i)], kind});
      last = i;
    }
  }
  segs_.swap(next_); mapC_ = nextC_;
}
// heading up, you in the lower third; `across`: metres over its width; w: the roads' width on the glass
void Cockpit::map(float a0, float b0, float a1, float b1, float across, float w, Col edge, Col me) {
  const bool centre = kind_ != H125 && a1 - a0 > 0.1f;   // (the BMW has a second, small map between its scales: that one stays a map)
  if (centre) {
    const float foot = 0.0098f;
    tabs(a0, b0, a1, Dark);
    if (page_) { rect(0, Dark, a0, b0 + foot, a1, b1); pages(a0, b0 + foot, a1, b1); return; }
    across *= 1; b0 += foot;
  }
  const float k = (a1 - a0) / across, ca = (a0 + a1) / 2, cb = b0 + (b1 - b0) * 0.33f;
  const float sy = float(std::sin(s_.yaw)), cy = float(std::cos(s_.yaw));
  auto to = [&](float x, float z) { const float dx = float(double(x) - s_.pos.x), dz = float(double(z) - s_.pos.z); return vec2(ca + (-dx * cy + dz * sy) * k, cb + (dx * sy + dz * cy) * k); };
  auto clip = [&](vec2& p, vec2& q) {
    float t0 = 0, t1 = 1;
    const vec2 d = q - p;
    const float P[4] = {-d.x, d.x, -d.y, d.y}, Q[4] = {p.x - a0, a1 - p.x, p.y - b0, b1 - p.y};
    for (int i = 0; i < 4; i++) {
      if (std::fabs(P[i]) < 1e-9f) { if (Q[i] < 0) return false; continue; }
      const float r = Q[i] / P[i];
      if (P[i] < 0) t0 = std::max(t0, r); else t1 = std::min(t1, r);
    }
    if (t0 >= t1) return false;
    q = p + d * t1; p = p + d * t0;
    return true;
  };
  for (const Seg& s : segs_) {
    vec2 p = to(s.x0, s.z0), q = to(s.x1, s.z1);
    if (!clip(p, q)) continue;
    if (s.kind < 2) { line(0, Line, p, q, s.kind ? 0.00055f : 0.0003f); continue; }
    const float ww = s.kind == 3 ? w : w * 0.55f;
    vec2 d = q - p;
    const float l = glm::length(d);
    if (l > 1e-6f) d *= ww * 0.35f / l;   // (the bends' outsides closed)
    line(0, edge, p - d, q + d, ww * (edge == Dark ? 1.7f : 1.35f));
    line(1, s.kind == 3 ? Main : Road, p - d, q + d, ww);
  }
  disc(2, Main, {ca, cb}, w * 2.3f); icon(3, kind_ == Tesla ? Red : me, Arrow, {ca, cb}, w * 3.0f);
  const vec2 n = vec2(a1, b1) - vec2(w * 3.4f);
  icon(2, Grey, Arrow, n, w * 2.6f, float(s_.yaw) + float(PI));
}

// ---------------------------------------------------------------- the other pages of the centre screen
void Cockpit::tabs(float a0, float b0, float a1, Col back) {
  static const char* NAME[PAGES] = {"MAP", "TRIP", "CAR", "WEATHER"};
  const float h = 0.0098f, W = a1 - a0, key = 0.0150f, w = (W - key) / PAGES, m = b0 + h * 0.5f, t = std::min(0.0058f, w * 0.185f);
  rect(1, back, a0, b0, a1, b0 + h);
  for (int i = 0; i < PAGES; i++) {
    const float x = a0 + w * (float(i) + 0.5f);
    text(3, i == page_ ? White : Grey, NAME[i], {x, m - 0.0004f}, t);
    if (i == page_) rect(3, Accent, x - w * 0.36f, b0 + h - 0.0011f, x + w * 0.36f, b0 + h);
  }
  if (!s_.key.empty()) {   // (the key that turns the page, as a key)
    const float r = 0.0036f, x = a1 - key * 0.5f;
    rect(3, turned_ < 0.25 ? Accent : White, x - r * 1.25f, m - r, x + r * 1.25f, m + r);
    text(4, Dark, s_.key.substr(0, 3), {x, m}, 0.0056f / std::max(1.f, float(std::min<size_t>(3, s_.key.size())) * 0.62f));
  }
}
void Cockpit::pages(float a0, float b0, float a1, float b1) {
  const float W = a1 - a0, H = b1 - b0, u = std::min(H / 0.075f, W / 0.135f);   // (u: the letters' measure on this screen)
  char buf[48];
  auto X = [&](float f) { return a0 + W * f; };
  auto Y = [&](float f) { return b0 + H * f; };
  auto fact = [&](float fx, float fy, const char* name, const std::string& value, const char* unit, Col c = White) {
    const float x = X(fx);
    text(2, Grey, name, {x, Y(fy) + 0.0098f * u}, 0.0052f * u, -1, 0);
    const float e = text(2, c, value, {x, Y(fy)}, 0.0112f * u, -1, 2);
    if (*unit) text(2, Grey, unit, {x + e + 0.0014f * u, Y(fy) - 0.0012f * u}, 0.0054f * u, -1, 0);
  };
  auto bar = [&](float fx0, float fx1, float fy, float v, Col c) {
    rect(1, Dim, X(fx0), Y(fy), X(fx1), Y(fy) + 0.0022f * u);
    rect(2, c, X(fx0), Y(fy), X(fx0) + (X(fx1) - X(fx0)) * sat(v), Y(fy) + 0.0022f * u);
  };
  if (page_ == 1) {   // ---- your trip: how far, how long, how fast, the last three minutes as a line
    std::snprintf(buf, sizeof buf, trip_ < 100 ? "%.1f" : "%.0f", trip_); fact(0.05f, 0.72f, "Distance", buf, "km");
    const int t = int(tripT_);
    if (t >= 3600) std::snprintf(buf, sizeof buf, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60); else std::snprintf(buf, sizeof buf, "%d:%02d", t / 60, t % 60);
    fact(0.40f, 0.72f, "Driving time", buf, "");
    std::snprintf(buf, sizeof buf, "%d", tripT_ > 3 ? int(std::lround(trip_ / tripT_ * 3600)) : 0); fact(0.05f, 0.42f, "Average", buf, "km/h");
    std::snprintf(buf, sizeof buf, "%d", int(std::lround(top_))); fact(0.40f, 0.42f, "Fastest", buf, "km/h", Accent);
    std::snprintf(buf, sizeof buf, "%d", int(std::lround(s_.pos.y))); fact(0.72f, 0.72f, "Altitude", buf, "m");
    std::snprintf(buf, sizeof buf, "%.1f", s_.dyn && s_.dyn->electric ? use_ * 2.1 : use_); fact(0.72f, 0.42f, "Now", buf, s_.dyn && s_.dyn->electric ? "kWh/100" : "l/100");
    const float g0 = X(0.05f), g1 = X(0.95f), y0 = Y(0.06f), y1 = Y(0.29f);
    line(1, Dim, {g0, y0}, {g1, y0}, 0.0004f * u);
    float most = 60;
    for (float s : log_) most = std::max(most, s);
    for (size_t i = 1; i < log_.size(); i++) {
      auto p = [&](size_t k) { return vec2(g1 - (g1 - g0) * float(log_.size() - 1 - k) / 119.f, y0 + (y1 - y0) * log_[k] / most); };
      line(2, Accent, p(i - 1), p(i), 0.0009f * u);
    }
  } else if (page_ == 2) {   // ---- the car: what is hurt, what the engine gives, the tyres' grip
    const float hurt = float(s_.damage), pw = float(power_);
    std::snprintf(buf, sizeof buf, "%d", 100 - int(std::lround(hurt * 100))); fact(0.05f, 0.72f, "Condition", buf, "%", hurt > 0.4f ? Red : hurt > 0.12f ? Amber : Green);
    bar(0.05f, 0.44f, 0.60f, 1 - hurt, hurt > 0.4f ? Red : hurt > 0.12f ? Amber : Green);
    std::snprintf(buf, sizeof buf, "%d", int(std::lround(std::fabs(pw) * 100))); fact(0.05f, 0.36f, pw < -0.02f ? "Braking" : "Power", buf, "%");
    bar(0.05f, 0.44f, 0.24f, std::fabs(pw), pw < 0 ? Green : Accent);
    const char* say = hurt > 0.4f ? "Drive to the garage" : hurt > 0.12f ? "Bodywork damaged" : s_.hand ? "Handbrake on" : s_.icy > 0.4 ? "Icy road ahead" : "All systems fine";
    text(2, hurt > 0.4f ? Red : hurt > 0.12f || s_.hand || s_.icy > 0.4 ? Amber : White, say, {X(0.05f), Y(0.09f)}, 0.0066f * u, -1, 0);
    const vec2 m(X(0.75f), Y(0.50f));   // (the g meter)
    const float r = 0.0245f * u;
    arc(1, Dim, m, r - 0.0006f * u, r, 0, float(TAU)); arc(1, Dim, m, r * 0.5f - 0.0005f * u, r * 0.5f, 0, float(TAU));
    line(1, Dim, m - vec2(r, 0), m + vec2(r, 0), 0.0004f * u); line(1, Dim, m - vec2(0, r), m + vec2(0, r), 0.0004f * u);
    disc(3, s_.slip > 0.35 ? Red : Accent, m + vec2(gx_, -gz_) * r * 0.8f, 0.0026f * u);
    std::snprintf(buf, sizeof buf, "%.1f g", double(std::sqrt(gx_ * gx_ + gz_ * gz_))); text(2, White, buf, {m.x, m.y - r - 0.0066f * u}, 0.0066f * u);
  } else {   // ---- the weather up here and what is coming
    std::snprintf(buf, sizeof buf, "%d\xC2\xB0", temp_);
    const float e = text(2, White, buf, {X(0.05f), Y(0.74f)}, 0.0215f * u, -1, 2);
    text(2, White, s_.weather, {X(0.05f) + e + 0.0060f * u, Y(0.80f)}, 0.0098f * u, -1);
    if (!s_.later.empty()) text(2, Grey, s_.later, {X(0.05f) + e + 0.0060f * u, Y(0.66f)}, 0.0062f * u, -1, 0);
    std::snprintf(buf, sizeof buf, "%d", int(std::lround(s_.wind * 72))); fact(0.05f, 0.32f, "Wind", buf, "km/h");
    std::snprintf(buf, sizeof buf, "%d", int(std::lround(s_.pos.y))); fact(0.38f, 0.32f, "Altitude", buf, "m");
    text(2, Grey, "Road", {X(0.70f), Y(0.32f) + 0.0098f * u}, 0.0052f * u, -1, 0);
    const char* road = s_.icy > 0.4 ? "Icy" : s_.snow > 0.35 ? "Snowy" : s_.wet > 0.3 ? "Wet" : "Clear";
    text(2, s_.icy > 0.4 ? Red : s_.snow > 0.35 || s_.wet > 0.3 ? Amber : Green, road, {X(0.70f), Y(0.32f)}, 0.0100f * u, -1);
    // (the days's height profile of the weather: how cold it is from the valley to the top)
    for (int i = 0; i < 4; i++) {
      const int at = 500 + i * 1000; const float x = X(0.05f + 0.24f * float(i));
      std::snprintf(buf, sizeof buf, "%d m", at); text(2, Grey, buf, {x, Y(0.13f)}, 0.0052f * u, -1, 0);
      std::snprintf(buf, sizeof buf, "%d\xC2\xB0", int(std::lround(2 - at * 0.0065))); text(2, White, buf, {x, Y(0.13f) - 0.0070f * u}, 0.0066f * u, -1);
    }
  }
}

// ---------------------------------------------------------------- the helicopter's
void Cockpit::turned(int layer, Col c, const std::string& s, vec2 m, float r, float t, float h) {
  auto& v = ink_[layer][c];
  const size_t n0 = v.size();
  text(layer, c, s, m + vec2(0, r), h, 1, 1);
  const vec3 o = at(m.x, m.y, layer);
  const float cs = std::cos(t), sn = std::sin(t);
  for (size_t i = n0; i < v.size(); i++) {
    const vec3 d = v[i].p - o;
    const float a = glm::dot(d, cur_.R), b = glm::dot(d, cur_.U);
    v[i].p = o + cur_.R * (a * cs + b * sn) + cur_.U * (-a * sn + b * cs);
  }
}

void Cockpit::air(const char* clock) {
  const Look& L = *look_;
  const State::Air& A = s_.air;
  char buf[48];
  const float rpm = float(std::max(A.rotor, sweep_)), kt = float(kmh_ / 1.852), ft = float(A.alt * 3.28084), fpm = float(A.climb * 196.85);
  const float hd = float(A.heading), hdeg = float(std::fmod(hd / DEGF + 360, 360.0));
  auto hand = [&](vec2 m, float t, float r1, float w) { needle(3, White, m, t, -0.0085f, r1, w, w * 0.45f); disc(4, Dark, m, 0.0042f); };
  // ---- airspeed, knots
  on(L.s[Asi]); hand({0, 0}, (-150 + 300 * sat(std::max(kt, float(sweep_) * 200) / 200)) * DEGF, 0.0310f, 0.0014f);
  // ---- the artificial horizon: the ball in strips across the leaning horizon, its ladder, the little aircraft
  {
    on(L.s[Horizon]);
    const float R = 0.0318f, k = 0.00078f / DEGF, up = clamp(float(A.pitch) * k, -R * 0.86f, R * 0.86f), lean = float(A.roll);   // (nose down: the horizon climbs; right side down: it leans left)
    const vec2 X(std::cos(lean), std::sin(lean)), Y(-X.y, X.x), u = (solid_.u0 + solid_.u1) * 0.5f;
    constexpr int N = 30;
    auto P = [&](float a, float b) { return X * a + Y * b; };
    for (int i = 0; i < N; i++) {
      const float a = -R + 2 * R * float(i) / N, b = a + 2 * R / N, ha = std::sqrt(std::max(0.f, R * R - a * a)), hb = std::sqrt(std::max(0.f, R * R - b * b));
      const float qa = clamp(up, -ha, ha), qb = clamp(up, -hb, hb);
      if (ha > qa || hb > qb) quad(0, Accent, {P(a, qa), P(b, qb), P(b, hb), P(a, ha)}, {u, u, u, u});
      if (qa > -ha || qb > -hb) quad(0, Accent2, {P(a, -ha), P(b, -hb), P(b, qb), P(a, qa)}, {u, u, u, u});
    }
    const float hw = std::sqrt(std::max(0.f, R * R - up * up)) * 0.98f;
    line(1, White, P(-hw, up), P(hw, up), 0.0006f);
    for (int d = -30; d <= 30; d += 5) {
      const float b = up + float(d) * DEGF * k, w = d % 10 ? 0.0042f : 0.0086f;
      if (d == 0 || std::fabs(b) > R - 0.0075f) continue;
      line(1, White, P(-w, b), P(w, b), 0.00045f);
    }
    needle(2, White, {0, 0}, -lean, R - 0.0046f, R - 0.0002f, 0.0014f, 0.0001f);
    line(3, Amber, {-0.0190f, 0}, {-0.0075f, 0}, 0.0013f); line(3, Amber, {0.0075f, 0}, {0.0190f, 0}, 0.0013f); line(3, Amber, {-0.0075f, 0}, {-0.0075f, -0.0030f}, 0.0011f); line(3, Amber, {0.0075f, 0}, {0.0075f, -0.0030f}, 0.0011f); disc(3, Amber, {0, 0}, 0.0010f);
  }
  // ---- height in feet: the long hand a thousand a turn, the short one ten thousand
  on(L.s[Alti]);
  std::snprintf(buf, sizeof buf, "%05d", std::max(0, int(ft / 10) * 10)); text(2, White, buf, {0.0002f, -0.0128f}, 0.0066f, 1, 1);
  needle(3, White, {0, 0}, std::fmod(ft, 10000.f) / 10000 * float(TAU), -0.0060f, 0.0190f, 0.0021f, 0.0011f); hand({0, 0}, std::fmod(ft, 1000.f) / 1000 * float(TAU), 0.0315f, 0.0013f);
  // ---- climb, 100 ft a minute; heading; the rotor
  on(L.s[Vario]); hand({0, 0}, (-90 + 168 * clamp(fpm / 6000, -1.f, 1.f)) * DEGF, 0.0305f, 0.0013f);
  on(L.s[Hsi]);
  for (int d = 0; d < 360; d += 10) {
    const float t = float(d) * DEGF - hd;
    const bool big = d % 30 == 0;
    line(1, White, pol({0, 0}, 0.0330f, t), pol({0, 0}, big ? 0.0288f : 0.0306f, t), big ? 0.00062f : 0.00038f);
    if (big) turned(1, d % 90 ? White : Amber, d % 90 ? std::to_string(d / 10) : std::string(1, "NESW"[d / 90]), {0, 0}, 0.0243f, t, d % 90 ? 0.0058f : 0.0074f);
  }
  line(3, Amber, {0, -0.0150f}, {0, 0.0135f}, 0.0012f); line(3, Amber, {-0.0115f, 0.0030f}, {0.0115f, 0.0030f}, 0.0012f); line(3, Amber, {-0.0050f, -0.0118f}, {0.0050f, -0.0118f}, 0.0011f);
  on(L.s[Rotor]);
  { const float t = (-140 + 280 * sat(rpm * 390 / 450)) * DEGF, q = (-140 + 280 * sat(std::min(1.f, rpm * 1.08f) * 392 / 450)) * DEGF; needle(2, Amber, {0, 0}, q, -0.0050f, 0.0235f, 0.0017f, 0.0008f); hand({0, 0}, t, 0.0305f, 0.0013f); }
  // ---- the five small ones: fuel, oil's heat and pressure, volts, the hydraulics
  const float warm = float(1 - std::exp(-s_.start / 60)), run = sat(rpm * 1.3f), val[5] = {float(A.fuel), 0.28f + 0.30f * warm, 0.62f * run, 0.30f + 0.34f * run, 0.66f * sat(rpm * 1.6f)};
  for (int i = 0; i < 5; i++) { on(L.s[Aux0 + i]); needle(3, White, {0, -0.0022f}, (-100 + 200 * sat(val[i])) * DEGF, -0.0022f, 0.0100f, 0.0008f, 0.0003f); disc(4, Dark, {0, -0.0022f}, 0.0019f); }
  on(L.s[Clock]);
  { const float h = float(std::fmod(s_.hour, 12.0)), mi = float(std::fmod(s_.hour * 60, 60.0)); needle(2, White, {0, 0}, h / 12 * float(TAU), -0.0030f, 0.0120f, 0.0013f, 0.0007f); needle(3, White, {0, 0}, mi / 60 * float(TAU), -0.0040f, 0.0188f, 0.0009f, 0.0004f); disc(4, Dark, {0, 0}, 0.0021f); }
  // ---- the whisky compass on the windscreen's post
  on(L.s[Compass]);
  for (int d = 0; d < 360; d += 10) {
    const float t = wrapPi(float(d) * DEGF - hd);
    if (std::fabs(t) > 0.62f) continue;
    const float a = std::sin(t) * 0.0225f;
    line(1, White, {a, -0.0068f}, {a, d % 30 ? -0.0040f : -0.0020f}, 0.0005f);
    if (d % 30 == 0 && std::fabs(a) < 0.0112f) text(1, White, d % 90 ? std::to_string(d / 10) : std::string(1, "NESW"[d / 90]), {a, 0.0040f}, 0.0072f);
  }
  line(3, Amber, {0, -0.0100f}, {0, 0.0100f}, 0.0006f);
  // ---- the moving map
  on(L.s[Gps]);
  map(-0.0715f, -0.0420f, 0.0715f, 0.0300f, 1150, 0.0017f, Dark, Amber);
  std::snprintf(buf, sizeof buf, "%d km/h", shown_); text(2, White, buf, {-0.0700f, 0.0372f}, 0.0070f, -1);
  std::snprintf(buf, sizeof buf, "%03d\xC2\xB0", int(hdeg)); text(2, Amber, buf, {0, 0.0372f}, 0.0076f);
  std::snprintf(buf, sizeof buf, "%d m", int(A.alt)); text(2, White, buf, {0.0700f, 0.0372f}, 0.0070f, 0);
  // ---- the engine's two screens
  const float tq = sat(0.10f * rpm + float(A.power) * 0.9f), ng = 0.62f * sat(rpm * 1.5f) + 0.36f * tq, t4 = rpm < 0.02f ? 20.f : 430 + 330 * tq;
  on(L.s[VemdT]);
  { const vec2 M(-0.0180f, -0.0060f); const float t = (-120 + 240 * sat(ng * 1.02f)) * DEGF; needle(3, ng > 0.95f ? Amber : White, M, t, 0.0050f, 0.0255f, 0.0011f, 0.0005f); std::snprintf(buf, sizeof buf, "%.1f", double(ng * 10)); text(2, White, buf, {M.x, M.y - 0.0155f}, 0.0078f); }
  std::snprintf(buf, sizeof buf, "%d", int(tq * 100)); text(2, Green, buf, {0.0470f, 0.0190f}, 0.0082f, 0); std::snprintf(buf, sizeof buf, "%d", int(t4)); text(2, Green, buf, {0.0470f, 0.0010f}, 0.0082f, 0); std::snprintf(buf, sizeof buf, "%.1f", double(ng * 100)); text(2, Green, buf, {0.0470f, -0.0170f}, 0.0082f, 0);
  on(L.s[VemdB]);
  rect(1, A.fuel < 0.12 ? Red : Accent, -0.0440f, -0.0250f, -0.0330f, -0.0250f + 0.0440f * float(A.fuel));
  std::snprintf(buf, sizeof buf, "%d %%", int(A.fuel * 100)); text(2, White, buf, {-0.0385f, 0.0245f}, 0.0066f);
  std::snprintf(buf, sizeof buf, "%d", int(rpm * 390)); text(2, White, buf, {0.0460f, 0.0190f}, 0.0074f, 0); std::snprintf(buf, sizeof buf, "%d\xC2\xB0", temp_); text(2, White, buf, {0.0460f, 0.0060f}, 0.0074f, 0);
  std::snprintf(buf, sizeof buf, "%d m", int(A.agl)); text(2, A.agl < 12 && !A.landed ? Amber : White, buf, {0.0460f, -0.0070f}, 0.0074f, 0); text(2, White, clock, {0.0460f, -0.0200f}, 0.0074f, 0);
  // ---- the captions that are lit: all of them for a moment as it wakes up, the oil and the generator until it turns
  on(L.s[Warn]);
  {
    static const char* W[12] = {"GOV", "ENG P", "HYDR", "GENE", "MGB P", "MGB T", "BATT", "FUEL P", "FUEL", "PITOT", "DOORS", "HORN"};
    const bool test = s_.start > 0.35 && s_.start < 1.8, slow = rpm < 0.55f;
    const bool lit[12] = {false, slow, slow, slow, slow, false, false, slow && rpm < 0.2f, A.fuel < 0.12, A.landed, false, slow};
    for (int i = 0; i < 12; i++) if (test || lit[i]) { const float a = -0.0345f + 0.0345f * float(i % 3), b = 0.0195f - 0.0130f * float(i / 3); text(2, i == 1 || i == 4 || i == 5 || i == 2 ? Red : Amber, W[i], {a, b}, 0.0068f); }
  }
}

// ---------------------------------------------------------------- a frame's values and what they look like in this car
void Cockpit::update(double dt, const State& s) {
  s_ = s;
  if (!look_ || kind_ < 0) return;
  auto ease = [&](double& v, double to, double tau) { v += (to - v) * (1 - std::exp(-dt / tau)); };
  const double red = s.dyn ? s.dyn->red : 6500;
  ease(rpm_, s.start < 0.62 && !(s.dyn && s.dyn->electric) ? 0 : s.rpm, 0.05);
  ease(kmh_, s.speed * 3.6, 0.07);
  ease(power_, s.crashed ? 0 : s.brake > 0.05 && s.speed > 1 ? -std::min(1.0, s.brake * 1.2) : s.load * (0.25 + 0.75 * std::min(1.0, s.speed / 14)), 0.12);
  ease(boost_, s.boost, 0.08);
  ease(fade_, s.start > 0.3 ? 1 : 0, 0.25);
  double gxT = s.lat / 9.81, gzT = s.along / 9.81, gx = gx_, gz = gz_;
  ease(gx, clamp(gxT, -1.2, 1.2), 0.1); ease(gz, clamp(gzT, -1.2, 1.2), 0.1);
  gx_ = float(gx); gz_ = float(gz);
  // (the needles swing round once as it wakes up)
  sweep_ = s.start > 0.5 && s.start < 1.9 ? std::pow(std::sin((s.start - 0.5) / 1.4 * PI), 2.0) : 0;
  blink_ = std::fmod(blink_ + dt, 0.6);
  trip_ += s.speed * dt / 1000;
  if (s.start < 0.05) { trip_ = 0; tripT_ = 0; top_ = 0; log_.clear(); }   // (a new trip)
  turned_ += dt;
  if (s.speed > 0.3) tripT_ += dt;
  top_ = std::max(top_, s.speed * 3.6);
  if ((logT_ -= dt) <= 0) { logT_ = 1.5; log_.push_back(float(s.speed * 3.6)); if (log_.size() > 120) log_.erase(log_.begin()); }
  ease(use_, s.speed > 1 ? clamp(4 + 18 * s.load * (8 / std::max(4.0, s.speed)) * 2 - 6 * s.brake, 0.0, 40.0) : 0, 2.0);
  if ((tick_ -= dt) <= 0) {   // (digits that can be read)
    tick_ = 0.1;
    shown_ = int(std::lround(s.speed * 3.6)); limit_ = t_.speedLimitAt(s.pos.x, s.pos.z); temp_ = int(std::lround(2 - s.pos.y * 0.0065));
  }
  gatherMap(dt);
  for (auto& l : ink_) for (auto& v : l) v.clear();
  if (kind_ == H125) { char t[16]; std::snprintf(t, sizeof t, "%d:%02d", int(s.hour) % 24, int(s.hour * 60) % 60); air(t); return; }

  const Look& L = *look_;
  const float rk = float(std::max(rpm_, sweep_ * red)), v = float(std::max(kmh_, sweep_ * 250)), rf = sat(rk / float(red));
  const std::string gear = gearText();
  char clock[16], buf[48];
  std::snprintf(clock, sizeof clock, "%d:%02d", int(s.hour) % 24, int(s.hour * 60) % 60);
  const std::string deg = std::to_string(temp_) + "\xC2\xB0";
  const bool hot = rf > 0.94f && s.gear == 'D' && blink_ < 0.3;
  switch (kind_) {
    case Golf: {   // (after photographs of the real one: two ringed dials, the pale map beside its tiles)
      on(L.s[0]);
      const vec2 A(-0.0785f, 0.0055f), B(0.0785f, 0.0055f);
      const float t0 = -138 * DEGF, t1 = 138 * DEGF, ta = t0 + (t1 - t0) * sat(rk / 8000), tb = t0 + (t1 - t0) * sat(v / 280);
      arc(1, Accent, A, 0.0270f, 0.0358f, t0, ta); needle(3, White, A, ta, 0.0262f, 0.0366f, 0.0008f, 0.0005f); needle(3, White, B, tb, 0.0262f, 0.0366f, 0.0008f, 0.0005f);
      icon(2, White, Pump, {A.x, A.y + 0.0110f}, 0.0085f);
      std::snprintf(buf, sizeof buf, "%.1f", use_); text(2, White, buf, {A.x, A.y - 0.0055f}, 0.0088f);
      text(2, White, gear, {B.x, B.y + 0.0095f}, 0.0135f); std::snprintf(buf, sizeof buf, "%.1f bar", boost_ * 1.4); text(2, White, buf, {B.x, B.y - 0.0155f}, 0.0056f, 1, 0);
      rect(2, Accent, B.x - 0.0140f, B.y - 0.0095f, B.x - 0.0140f + 0.0280f * float(sat(float(boost_))), B.y - 0.0078f);
      number(2, White, shown_, {0, 0.0315f}, 0.0150f); limitSign({0.0225f, 0.0312f}, 0.0062f);
      text(2, White, clock, {-0.0375f, 0.0385f}, 0.0056f, 0, 0); text(2, White, deg + "C", {0.0375f, 0.0385f}, 0.0056f, -1, 0);
      std::snprintf(buf, sizeof buf, "%.1f km", trip_); text(2, White, buf, {-0.0165f, 0.0060f}, 0.0058f, 1, 0);
      std::snprintf(buf, sizeof buf, "%d m", int(s.pos.y)); text(2, White, buf, {0.0165f, 0.0060f}, 0.0058f, 1, 0);
      text(2, White, clock, {-0.0165f, -0.0100f}, 0.0058f, 1, 0); std::snprintf(buf, sizeof buf, "%.1f x1000", rk / 1000); text(2, hot ? Red : White, buf, {0.0165f, -0.0100f}, 0.0058f, 1, 0);
      lamps({A.x + 0.0060f, -0.0375f}, 0.0060f, 0.0090f);
      on(L.s[1]);
      map(-0.1290f, -0.0477f, 0.0155f, 0.0302f, 800, 0.0024f, Dim, Accent2);
      limitSign({-0.1190f, -0.0060f}, 0.0058f);
      text(2, White, clock, {-0.1270f, 0.0382f}, 0.0066f, -1, 0); text(2, White, deg + "C", {-0.0075f, 0.0382f}, 0.0066f, 1, 0);
      break;
    }
    case Rs6: {
      on(L.s[0]);
      const float a0 = -0.112f, a1 = 0.112f, x = a0 + (a1 - a0) * sat(rk / 8000);
      for (int i = 0; i < 56; i++) {   // the rev band, lit block by block
        const float p = a0 + (a1 - a0) * (float(i) + 0.12f) / 56, q = a0 + (a1 - a0) * (float(i) + 0.88f) / 56;
        if (p > x) break;
        const float lift = 0.010f * (1 - std::pow(std::fabs(p) / 0.112f, 2.f));
        rect(1, hot ? Red : i >= 47 ? Red : i >= 42 ? Amber : White, p, 0.0225f + lift * 0.25f, q, 0.0285f + lift);
      }
      number(2, White, shown_, {0, 0.0010f}, 0.0340f); text(2, Grey, "km/h", {0, -0.0180f}, 0.0066f, 1, 0);
      text(3, White, gear, {0, -0.0315f}, 0.0125f);
      arc(1, Red, {-0.1000f, -0.0100f}, 0.0172f, 0.0200f, -125 * DEGF, (-125 + 250 * sat(float(std::max(0.0, power_)))) * DEGF);
      std::snprintf(buf, sizeof buf, "%d", int(std::lround(std::max(0.0, power_) * 100))); text(2, White, buf, {-0.1000f, -0.0085f}, 0.0125f);
      arc(1, White, {-0.0590f, -0.0100f}, 0.0172f, 0.0200f, -125 * DEGF, (-125 + 250 * sat(float(boost_))) * DEGF);
      std::snprintf(buf, sizeof buf, "%.1f", boost_ * 1.4); text(2, White, buf, {-0.0590f, -0.0085f}, 0.0125f);
      disc(3, Red, vec2(0.0800f, -0.0100f) + vec2(gx_, -gz_) * 0.0165f, 0.0022f);
      limitSign({0.1200f, -0.0040f}, 0.0095f);
      text(2, White, deg + "C", {0.1200f, -0.0235f}, 0.0075f, 1, 0); text(2, White, clock, {0.1200f, -0.0330f}, 0.0075f, 1, 0);
      lamps({-0.0790f, -0.0385f}, 0.0066f, 0.0095f);
      on(L.s[1]);
      map(-0.1480f, -0.0600f, 0.1110f, 0.0450f, 1000, 0.0027f);
      text(2, White, clock, {0.1060f, 0.0510f}, 0.0078f, 0); std::snprintf(buf, sizeof buf, "%d m", int(s.pos.y)); text(2, White, buf, {-0.1460f, 0.0510f}, 0.0078f, -1);
      on(L.s[2]);
      text(2, White, deg + "C", {-0.0020f, 0.0215f}, 0.0095f);
      break;
    }
    case Tesla: {
      on(L.s[0]);
      number(2, White, shown_, {-0.1660f, 0.0640f}, 0.0330f);
      text(2, Grey, "KM/H", {-0.1660f, 0.0440f}, 0.0058f);
      const char* G = "PRND";
      for (int i = 0; i < 4; i++) text(2, G[i] == s.gear ? White : Dim, std::string(1, G[i]), {-0.1920f + 0.0085f * float(i), 0.0905f}, 0.0082f);
      limitSign({-0.1010f, 0.0660f}, 0.0105f);
      const float pw = float(power_);   // the thin power line: green gives back
      if (pw >= 0) rect(1, White, -0.1370f, 0.0355f, -0.1370f + 0.0560f * pw, 0.0366f); else rect(1, Green, -0.1370f + 0.0560f * pw, 0.0355f, -0.1370f, 0.0366f);
      // the lane ahead, bending as you steer
      const float bend = -float(s.steer) * 0.16f;
      for (int side = -1; side <= 1; side += 2) {
        vec2 q(0);
        for (int i = 0; i <= 10; i++) {
          const float f = float(i) / 10, w = 0.0300f * (1 - 0.80f * f);
          const vec2 p(-0.1370f + float(side) * w + bend * f * f * f * 0.5f, -0.0560f + 0.0800f * f);
          if (i) line(1, Grey, q, p, 0.0011f * (1 - 0.6f * f));
          q = p;
        }
      }
      lamps({-0.1370f, -0.0610f}, 0.0072f, 0.0105f);
      map(-0.0700f, -0.0655f, 0.1870f, 0.1000f, 950, 0.0032f);
      text(2, White, clock, {0.1000f, 0.0945f}, 0.0078f, 0); text(2, White, deg + "C", {0.1270f, 0.0945f}, 0.0078f, 0);
      std::snprintf(buf, sizeof buf, "%.1f km", trip_); text(2, White, buf, {0.1770f, -0.0750f}, 0.0075f, 0, 0);
      break;
    }
    case X3: {
      on(L.s[0]);
      const std::vector<vec2> R = mirrored(HEX);
      const float vt = sat(v / 260), rt = sat(rk / 7000);
      path(1, Accent, HEX, 0, vt, 0.0036f); path(1, rk > 6200 ? Red : Accent2, R, 0, rt, 0.0036f);
      for (int k = 0; k < 2; k++) { vec2 d(0); const vec2 p = along(k ? R : HEX, k ? rt : vt, &d); const vec2 n(-d.y, d.x); line(3, White, p - n * 0.0050f, p + n * 0.0050f, 0.0013f); }
      number(2, White, shown_, {-0.0700f, 0.0085f}, 0.0215f); text(2, Grey, "km/h", {-0.0700f, -0.0060f}, 0.0058f, 1, 0);
      text(2, hot ? Red : White, gear, {0.0700f, 0.0085f}, 0.0190f); std::snprintf(buf, sizeof buf, "%.1f", rk / 1000); text(2, Grey, buf, {0.0700f, -0.0060f}, 0.0070f, 1, 0);
      map(-0.0385f, -0.0300f, 0.0385f, 0.0440f, 420, 0.0019f);
      limitSign({0.0620f, -0.0190f}, 0.0066f);
      text(2, White, deg + "C", {-0.0230f, -0.0385f}, 0.0066f, 1, 0); text(2, White, clock, {0.0230f, -0.0385f}, 0.0066f, 1, 0);
      lamps({0, 0.0525f}, 0.0066f, 0.0095f);
      on(L.s[1]);
      map(-0.0800f, -0.0480f, 0.0450f, 0.0370f, 800, 0.0023f);
      std::snprintf(buf, sizeof buf, "%d", int(s.pos.y)); text(2, White, buf, {0.1480f, 0.0060f}, 0.0190f, 1, 2);
      text(2, White, clock, {0.1770f, 0.0425f}, 0.0066f, 0); text(2, White, deg + "C", {0.1480f, -0.0310f}, 0.0100f);
      break;
    }
    case Yaris: {
      on(L.s[0]);
      const float t0 = -130 * DEGF, t1 = 130 * DEGF;
      const vec2 A(-0.0830f, -0.0060f), B(0.0830f, -0.0060f);
      needle(3, Red, A, t0 + (t1 - t0) * sat(rk / 8000), -0.0090f, 0.0385f, 0.0015f, 0.0006f);
      needle(3, Red, B, t0 + (t1 - t0) * sat(v / 260), -0.0090f, 0.0385f, 0.0015f, 0.0006f);
      text(2, hot ? Red : White, gear, {-0.0150f, 0.0185f}, 0.0240f, 1, 2); number(2, White, shown_, {0.0150f, 0.0215f}, 0.0150f); text(2, Grey, "km/h", {0.0150f, 0.0110f}, 0.0052f, 1, 0);
      text(2, Grey, "TURBO", {-0.0290f, -0.0010f}, 0.0052f, -1, 0); rect(2, Accent, -0.0290f, -0.0085f, -0.0290f + 0.0580f * sat(float(boost_)), -0.0055f);
      limitSign({0, -0.0165f}, 0.0060f);
      text(2, White, deg + "C", {0.0290f, -0.0170f}, 0.0060f, 0, 0); text(2, White, clock, {-0.0290f, -0.0170f}, 0.0060f, -1, 0);
      lamps({0, 0.0420f}, 0.0066f, 0.0095f);
      on(L.s[1]);
      map(-0.0860f, -0.0490f, 0.0865f, 0.0540f, 800, 0.0027f);
      text(2, White, clock, {0, 0.0610f}, 0.0080f); text(2, White, deg + "C", {0.0845f, 0.0610f}, 0.0075f, 0);
      break;
    }
    case Sls: {
      const float down = -180 * DEGF;
      on(L.s[1], 0.0086f);
      needle(2, Red, {0, 0}, down + sat(v / 360) * 270 * DEGF, -0.0070f, 0.0370f, 0.0013f, 0.0005f); disc(3, Dark, {0, 0}, 0.0066f);
      on(L.s[2], 0.0086f);
      needle(2, Red, {0, 0}, down + rk / 1000 * 30 * DEGF, -0.0070f, 0.0370f, 0.0013f, 0.0005f); disc(3, Dark, {0, 0}, 0.0066f);
      on(L.s[0]);
      text(2, hot ? Red : White, gear, {-0.0180f, 0.0035f}, 0.0185f, 1, 2); number(2, White, shown_, {0.0145f, 0.0045f}, 0.0165f); text(2, Grey, "km/h", {0.0145f, -0.0070f}, 0.0050f, 1, 0);
      { const int oil = int(20 + 75 * (1 - std::exp(-s.start / 90))); text(2, White, std::to_string(oil) + "\xC2\xB0", {0.0300f, -0.0165f}, 0.0060f, 0, 0); text(2, White, std::to_string(oil - 6) + "\xC2\xB0", {0.0300f, -0.0245f}, 0.0060f, 0, 0); }
      text(2, White, clock, {-0.0315f, -0.0365f}, 0.0060f, -1, 0); text(2, White, deg + "C", {0.0315f, -0.0365f}, 0.0060f, 0, 0);
      lamps({0, 0.0172f}, 0.0060f, 0.0085f);
      on(L.s[3]);
      map(-0.0710f, -0.0405f, 0.0695f, 0.0330f, 700, 0.0023f);
      limitSign({0.0600f, -0.0310f}, 0.0066f);
      text(2, White, clock, {0.0690f, 0.0388f}, 0.0066f, 0); std::snprintf(buf, sizeof buf, "%d m", int(s.pos.y)); text(2, White, buf, {-0.0705f, 0.0388f}, 0.0066f, -1);
      break;
    }
    case Huracan: {
      on(L.s[0]);
      const vec2 m(0, -0.0560f);
      const float t0 = -62 * DEGF, t1 = 62 * DEGF, x = sat(rk / 10000);
      for (int i = 0; i < 40; i++) {
        const float f = float(i) / 40;
        if (f > x) break;
        arc(1, hot ? Red : f >= 0.82f ? Red : f >= 0.68f ? Amber : White, m, 0.0880f, 0.0965f, t0 + (t1 - t0) * (f + 0.0030f), t0 + (t1 - t0) * (f + 0.0220f));
      }
      text(2, Red, gear, {0, -0.0040f}, 0.0480f, 1, 2, 0.18f);
      number(2, White, shown_, {0.0730f, -0.0385f}, 0.0210f, 1, 0.18f); text(2, Grey, "km/h", {0.0945f, -0.0425f}, 0.0052f, 1, 0, 0.18f);
      text(2, White, clock, {-0.0730f, -0.0350f}, 0.0100f, 1, 1, 0.18f); std::snprintf(buf, sizeof buf, "%.1f km  %s", trip_, (deg + "C").c_str()); text(2, White, buf, {-0.0740f, -0.0445f}, 0.0060f, 1, 0, 0.18f);
      disc(3, Red, vec2(-0.1170f, -0.0080f) + vec2(gx_, -gz_) * 0.0130f, 0.0018f);
      limitSign({0.1160f, 0.0010f}, 0.0080f);
      lamps({0, -0.0405f}, 0.0066f, 0.0095f);
      break;
    }
    case Etron: {
      on(L.s[0]);
      const vec2 m(0.0177f, 0.0080f);
      const float zero = -95 * DEGF, p = float(sweep_ > 0 ? sweep_ : power_), t = p >= 0 ? zero + 205 * DEGF * p : zero + 45 * DEGF * p;
      arc(1, p >= 0 ? White : Green, m, 0.0400f, 0.0440f, zero, t);
      needle(3, p >= 0 ? Accent : Green, m, t, 0.0370f, 0.0475f, 0.0011f, 0.0008f);
      number(2, White, shown_, {0.0177f, 0.0120f}, 0.0320f); text(2, Grey, "km/h", {0.0177f, -0.0075f}, 0.0066f, 1, 0);
      text(2, White, gear, {0.0177f, -0.0210f}, 0.0120f);
      std::snprintf(buf, sizeof buf, "%d km", std::max(0, 388 - int(trip_ * 1.3))); text(2, White, buf, {-0.0800f, 0.0100f}, 0.0120f);
      std::snprintf(buf, sizeof buf, "%.1f kWh/100km", use_ * 2.1); text(2, White, buf, {0.1150f, 0.0290f}, 0.0082f);
      rect(1, p < 0 ? Green : Accent, 0.0880f, 0.0170f, 0.0880f + 0.0540f * sat(float(use_) / 30), 0.0190f);
      limitSign({0.1150f, -0.0060f}, 0.0100f);
      text(2, White, clock, {-0.0800f, 0.0535f}, 0.0070f, 1, 0); text(2, White, deg + "C", {0.1150f, 0.0535f}, 0.0070f, 1, 0);
      lamps({0.0177f, -0.0405f}, 0.0070f, 0.0100f);
      on(L.s[1]);
      map(-0.0720f, -0.0590f, 0.1390f, 0.0290f, 900, 0.0026f);
      text(2, White, clock, {0.1370f, 0.0345f}, 0.0070f, 0); std::snprintf(buf, sizeof buf, "%d m", int(s.pos.y)); text(2, White, buf, {-0.0700f, 0.0345f}, 0.0070f, -1);
      break;
    }
    case Taycan: {
      on(L.s[0]);   // speed | power, the speed in digits | battery
      const vec2 A(-0.1310f, -0.0020f), C(0, -0.0040f), Q(0.1310f, -0.0020f);
      const float ts = (-130 + 260 * sat(v / 280)) * DEGF;
      arc(1, White, A, 0.0445f, 0.0462f, -130 * DEGF, ts); needle(3, Accent, A, ts, 0.0290f, 0.0462f, 0.0012f, 0.0007f);
      std::snprintf(buf, sizeof buf, "%.1f km", trip_); text(2, White, buf, {A.x, 0.0065f}, 0.0095f); text(2, Grey, "TRIP", {A.x, 0.0165f}, 0.0050f, 1, 0);
      const float zero = -80 * DEGF, p = float(sweep_ > 0 ? sweep_ : power_), t = p >= 0 ? zero + 210 * DEGF * p : zero + 50 * DEGF * p;
      arc(1, p >= 0 ? White : Green, C, 0.0490f, 0.0530f, zero, t); needle(3, p >= 0 ? Accent : Green, C, t, 0.0455f, 0.0530f, 0.0013f, 0.0010f);
      number(2, White, shown_, {0, 0.0170f}, 0.0330f); text(2, Grey, "km/h", {0, -0.0040f}, 0.0062f, 1, 0); text(2, White, gear, {0, -0.0160f}, 0.0110f);
      const float left = sat(float(0.86 - trip_ / 430));
      arc(1, left < 0.15f ? Red : Green, Q, 0.0425f, 0.0462f, -130 * DEGF, (-130 + 260 * left) * DEGF);
      std::snprintf(buf, sizeof buf, "%d", int(std::lround(left * 430))); number(2, White, int(std::lround(left * 430)), {Q.x, 0.0110f}, 0.0190f); text(2, Grey, "km", {Q.x, -0.0010f}, 0.0058f, 1, 0);
      std::snprintf(buf, sizeof buf, "%d %%", int(std::lround(left * 100))); text(2, Green, buf, {Q.x, 0.0265f}, 0.0066f);
      std::snprintf(buf, sizeof buf, "%.1f kWh/100", use_ * 2.1); text(2, White, buf, {Q.x, -0.0120f}, 0.0062f, 1, 0);
      limitSign({0.0690f, 0.0040f}, 0.0092f);
      text(2, White, clock, {-0.0690f, 0.0575f}, 0.0074f, 1, 0); text(2, White, deg + "C", {0.0690f, 0.0575f}, 0.0074f, 1, 0);
      lamps({0, 0.0580f}, 0.0072f, 0.0115f);
      on(L.s[1]);   // the map
      map(-0.0830f, -0.0455f, 0.1255f, 0.0330f, 1000, 0.0028f);
      text(2, White, clock, {0.1225f, 0.0398f}, 0.0072f, 0); std::snprintf(buf, sizeof buf, "%d m", int(s.pos.y)); text(2, Grey, buf, {-0.0800f, 0.0398f}, 0.0066f, -1, 0);
      on(L.s[4], 0.0014f);   // the clock on the dash: its hands
      const float hh = float(std::fmod(s.hour, 12.0) / 12) * float(TAU), mm = float(std::fmod(s.hour, 1.0)) * float(TAU);
      needle(1, White, {0, 0}, hh, -0.0030f, 0.0125f, 0.0011f, 0.0007f); needle(2, White, {0, 0}, mm, -0.0036f, 0.0185f, 0.0009f, 0.0005f); disc(3, Accent, {0, 0}, 0.0013f);
      break;
    }
    default: {   // the GLS
      on(L.s[0]);
      const vec2 A(-0.2650f, -0.0010f), B(-0.0950f, -0.0010f);
      const float t0 = -128 * DEGF, t1 = 128 * DEGF, ta = t0 + (t1 - t0) * sat(v / 260), tb = t0 + (t1 - t0) * sat(rk / 7000);
      needle(3, Accent2, A, ta, 0.0120f, 0.0555f, 0.0013f, 0.0004f); needle(3, rk > 6000 ? Red : Accent2, B, tb, 0.0120f, 0.0555f, 0.0013f, 0.0004f);
      number(2, White, shown_, {-0.1800f, 0.0400f}, 0.0210f); text(2, Grey, "km/h", {-0.1800f, 0.0250f}, 0.0062f, 1, 0);
      limitSign({-0.2060f, 0.0400f}, 0.0080f);
      std::snprintf(buf, sizeof buf, "%.1f km", trip_); text(2, White, buf, {-0.1800f, -0.0025f}, 0.0080f, 1, 0); text(2, White, clock, {-0.1800f, -0.0135f}, 0.0080f, 1, 0); text(2, White, deg + "C", {-0.1800f, -0.0245f}, 0.0080f, 1, 0);
      text(2, hot ? Red : White, gear, {-0.1800f, -0.0480f}, 0.0150f); std::snprintf(buf, sizeof buf, "%.1f", rk / 1000); text(2, White, buf, B, 0.0125f, 1, 0); text(2, White, deg + "C", {-0.2650f, -0.0010f}, 0.0085f, 1, 0);
      lamps({-0.1800f, 0.0620f}, 0.0065f, 0.0100f);
      map(0.0020f, -0.0480f, 0.3440f, 0.0470f, 1250, 0.0030f);
      text(2, White, clock, {0.0050f, 0.0585f}, 0.0088f, -1); std::snprintf(buf, sizeof buf, "%d m", int(s.pos.y)); text(2, White, buf, {0.0330f, 0.0585f}, 0.0075f, -1);
      break;
    }
  }
}

void Cockpit::draw(Renderer& r, const glm::dmat4& M, double wheelTurn, bool fromSeat) {
  if (!look_ || kind_ < 0 || !batch_) return;
  Look& L = *look_;
  if (!fromSeat && !L.inside.empty()) return;   // (from outside the car has the simple inside of its own model)
  const float night = r.lighting().night, lit = float(fade_);
  const dvec3 at0 = dvec3(M[3]);
  const mat4 local = mat4(glm::translate(glm::dmat4(1), -at0) * M);
  // the faces: lit from behind, down to a glow at night
  for (Material& m : L.panels->materials) { const float lampy = m.metallic > 0.01f ? 0.16f + 0.5f * night : L.day; m.emissive = vec3(lampy * (m.metallic > 0.01f ? 1.f : lit)); m.emissiveNight = vec2(1, m.metallic > 0.01f ? 0.f : L.night / L.day - 1); }
  r.submitModel(*L.panels, at0, local, nullptr, false);
  for (const auto& m : L.inside) r.submitModel(*m, at0, local, nullptr, false);
  if (L.insideWheel) {   // (made with its rake: it turns about its own column)
    const float tilt = cabinOf(car_) ? cabinOf(car_)->tilt : 0.4f;
    for (Material& q : L.insideWheel->materials) q.fanBase = vec4(glm::normalize(vec3(M[2])), 1);   // (its light comes from the car's windows, however far it is turned)
    const mat4 W = local * glm::translate(mat4(1), L.steerC) * glm::rotate(mat4(1), float(wheelTurn), vec3(0, -std::sin(tilt), std::cos(tilt)));
    r.submitModel(*L.insideWheel, at0, W, nullptr, false);
    if (L.badge) r.submitModel(*L.badge, at0, W, nullptr, false);
  }
  if (L.trim) r.submitModel(*L.trim, at0, local, nullptr, false);
  if (L.wheelTrim) r.submitModel(*L.wheelTrim, at0, local * glm::translate(mat4(1), L.steerC) * glm::rotate(mat4(1), float(wheelTurn), L.steerAxis), nullptr, false);

  // the batch: every layer a node a little nearer the eye than the one below (drawn after it: back to front), its
  // quads grouped by colour
  constexpr size_t st = 28;
  size_t total = 0;
  for (auto& l : ink_) for (auto& v : l) total += v.size();
  if (!total) return;
  bytes_.resize(std::min(total, size_t(MAXQ) * 4) * st);
  size_t n = 0;
  for (int l = 0; l < LAYERS; l++) {
    const vec3 t = L.mid + (L.eye - L.mid) * (0.02f * float(l));
    batch_->nodes[size_t(l)].t = t;
    auto& prims = batch_->meshes[size_t(l)].primitives;
    prims.clear();
    for (int c = 0; c < NCOL; c++) {
      const auto& v = ink_[l][c];
      const size_t take = std::min(v.size(), size_t(MAXQ) * 4 - n) / 4 * 4;
      if (!take) continue;
      Primitive p;
      p.bmin = vec3(1e30f); p.bmax = vec3(-1e30f);
      for (size_t i = 0; i < take; i++) {
        uint8_t* o = &bytes_[(n + i) * st];
        const vec3 q = v[i].p - t;
        std::memcpy(o, &q, 12);
        const int8_t nn[4] = {0, 0, -127, 0};
        std::memcpy(o + 12, nn, 4);
        std::memcpy(o + 16, &v[i].uv, 8);
        o[24] = o[25] = o[26] = 255; o[27] = 0;
        p.bmin = glm::min(p.bmin, q); p.bmax = glm::max(p.bmax, q);
      }
      p.input = vi_; p.vbo = vbo_; p.ibo = ibo_; p.stride = uint32_t(st); p.hasColor = p.packed = true;
      p.material = l * NCOL + c;
      p.lods.push_back({uint32_t(n / 4 * 6), uint32_t(take / 4 * 6)});
      prims.push_back(std::move(p));
      Material& m = batch_->materials[size_t(l * NCOL + c)];
      m.emissive = L.col[size_t(c)] * (L.day * lit); m.emissiveNight = vec2(1, L.night / L.day - 1); m.baseTex = atlas_;
      n += take;
    }
  }
  models_.device()->replaceBuffer(vbo_, bytes_.data(), n * st);
  r.submitModel(*batch_, at0, local, nullptr, false);

  // by day the snow outside lights the cabin through the glass: over the dash and from the driver's side window
  if (night < 0.95f) {
    const float d = (1 - night) * lit;
    PointLight l;
    l.soft();
    l.pos = dvec3(M * glm::dvec4(L.eye.x * 0.35, L.eye.y + 0.02, L.eye.z + 0.42, 1)); l.color = vec3(0.92f, 0.96f, 1.0f) * (0.22f * d); l.range = 1.9f; r.addLight(l);
    l.pos = dvec3(M * glm::dvec4(L.eye.x + 0.30, L.eye.y - 0.04, L.eye.z + 0.10, 1)); l.color = vec3(0.90f, 0.95f, 1.0f) * (0.13f * d); l.range = 1.4f; r.addLight(l);
  }
  // the ambient light's faint wash over the footwells and the console after dark
  if (night > 0.05f && glm::length(L.ambient) > 0)
    for (const dvec3& p : {L.lampA, L.lampB}) { PointLight l; l.pos = dvec3(M * glm::dvec4(p, 1)); l.color = L.ambient * (0.08f * night * lit); l.range = 1.3f; r.addLight(l); }
  // (Jan 2 2027, the user: "a bit more light inside the car": at night all you saw were the screens. Two soft warm lamps
  // in the headlining, one over the front seats, one over the back: dash, seats and your hands show, the road stays darker
  // than the glass lets through)
  if (night > 0.05f) {
    static const float k = std::getenv("SKI_LEGACY_DOME") ? float(std::atof(std::getenv("SKI_LEGACY_DOME"))) : 1.f;
    PointLight l;
    l.soft();
    l.pos = dvec3(M * glm::dvec4(0, L.eye.y + 0.02, L.eye.z + 0.16, 1)); l.color = vec3(1.0f, 0.87f, 0.72f) * (4.1f * k * night * lit); l.range = 1.8f; r.addLight(l);
    l.pos = dvec3(M * glm::dvec4(0, L.eye.y + 0.02, L.eye.z - 0.75, 1)); l.color = vec3(1.0f, 0.87f, 0.72f) * (2.7f * k * night * lit); l.range = 1.6f; r.addLight(l);
  }
}

// ---------------------------------------------------------------- the cars
void Cockpit::use(const std::string& car, const VehicleModel* vm) {
  // (each time you get in: a new trip, the needles at rest, nothing left over from the car before)
  fade_ = trip_ = sweep_ = 0; rpm_ = kmh_ = power_ = boost_ = 0; tick_ = 0;
  for (auto& l : ink_) for (auto& v : l) v.clear();
  if (car == car_ && look_) return;
  car_ = car; look_ = nullptr; kind_ = -1;
  const bool heli = car == NAMES[H125];
  if (!vm && !heli) vm = models_.car(car);   // (most cars have their interior in their one model: no full-detail one beside it)
  for (int i = 0; i < NCAR; i++) if (car == NAMES[i]) kind_ = i;
  if (kind_ < 0 || (!vm && !heli) || !models_.device() || !models_.fonts()) { kind_ = -1; return; }
  ready();
  { std::lock_guard<std::mutex> l(comingM_); looks_.reserve(NCAR); for (auto& q : coming_) looks_.push_back(std::move(q)); coming_.clear(); }
  for (auto& q : looks_) if (q.first == car) look_ = &q.second;
  if (!look_) { looks_.reserve(NCAR); looks_.emplace_back(car, build(kind_, vm, *models_.device(), models_.assets())); look_ = &looks_.back().second; }
}

void Cockpit::ready() { if (!made_) { made_ = true; atlas(); buffers(); } }

void Cockpit::prepare(const std::string& car, const VehicleModel* vm, gfx::Device& dev, AssetManager* assets) {
  if (!vm) vm = models_.car(car);
  int kind = -1;
  for (int i = 0; i < NCAR; i++) if (car == NAMES[i]) kind = i;
  if (kind < 0 || !vm || !models_.fonts()) return;
  Look L = build(kind, vm, dev, assets);
  std::lock_guard<std::mutex> l(comingM_);
  coming_.emplace_back(car, std::move(L));
}

// a car's inside as a model of its own (game/cabin CabinSpec::inside), lit as a cabin through its windows
void Cockpit::ownInside(Look& L, const char* car, AssetManager& assets) const {
  const CabinSpec* spec = cabinOf(car);
  if (!spec || !spec->inside) return;
  ModelLoadOptions o;
  o.maxTextureSize = 4096; o.colorTextureSize = 4096; o.capFloor = 2048; o.keepShape = true;
  auto get = [&](const std::string& part, const vec4& wheelAt) -> std::shared_ptr<Model> {
    const auto src = assets.model(part, o);
    if (!src) { SL_WARN("cockpit: %s is missing", part.c_str()); return nullptr; }
    auto shape = std::make_shared<CabinShape>(spec->shape);
    shape->d = wheelAt;
    auto m = std::make_shared<Model>(*src);
    for (Material& q : m->materials) {
      q.doubleSided = true;
      if (q.name.find("lamp") != std::string::npos) { q.shading = 7; q.emissiveNight = q.name.find("ambient") != std::string::npos ? vec2(0.30f, 0.70f) : vec2(0.05f, 0.12f); continue; }
      q.shading = 14; q.cabin = shape; q.clearcoat = 0; q.roughness *= 1.35f;   // (leather and soft plastic, no polish)
      q.cab = vec4(float(CabClass::Auto), 1 / 0.06f, 0, wheelAt.x != 0 ? 1.f : 0.f);
    }
    return m;
  };
  const std::string dir = "cabin/" + std::string(spec->inside) + "_";
  for (const char* part : {"dash", "console", "doors", "seats", "shell"}) if (auto m = get(dir + part, vec4(0))) L.inside.push_back(m);
  if (const VehicleModel* vm = models_.car(car)) L.insideWheel = get(dir + "wheel", vec4(vm->steerC, 0));
  // (the maker's crest on the hub, a badge of its own: Jan 1 2027, the user: "make sure that the Porsche has its actual logo")
  if (L.insideWheel && std::string(spec->inside) == "taycan") if (const auto src = assets.model("cabin/taycan_crest", o)) {
    L.badge = std::make_shared<Model>(*src);
    for (Material& q : L.badge->materials) { q.shading = 7; q.doubleSided = true; }
  }
}

Cockpit::Look Cockpit::build(int kind, const VehicleModel* vm, gfx::Device& dev, AssetManager* assets) const {
  Look L;
  const FontSet* fonts = models_.fonts();
  std::vector<std::pair<Geo, Material>> faces;
  auto screen = [](vec3 c, vec3 n) {
    Screen s;
    s.o = c; s.N = glm::normalize(n); s.R = glm::normalize(vec3(s.N.z, 0, -s.N.x)); s.U = glm::normalize(glm::cross(s.N, s.R));
    if (s.U.y < 0) s.U = -s.U;
    return s;
  };
  // a face cut to `p`, painted f, `proud` in front of the model's own glass; physical: a printed dial, seen by daylight
  auto put = [&](const Screen& s, const std::vector<vec2>& p, const Face& f, float proud = 0.0014f, bool physical = false) {
    Geo g;
    if (s.bend != 0) {   // (a curved glass: strips across it, each as high as the outline is there)
      constexpr int N = 56;
      vec2 lo(1e9f), hi(-1e9f);
      for (const vec2& q : p) { lo = glm::min(lo, q); hi = glm::max(hi, q); }
      for (int i = 0; i <= N; i++) {
        const float u = float(i) / N * 2 - 1, a = (lo.x + hi.x) / 2 + (hi.x - lo.x) / 2 * 0.9999f * (u < 0 ? -1.f : 1.f) * (1 - std::pow(1 - std::fabs(u), 1.6f));   // (closer together where its corners round off)
        float b0 = 1e9f, b1 = -1e9f;
        for (size_t k = 0; k < p.size(); k++) { const vec2 c = p[k], e = p[(k + 1) % p.size()]; if (c.x != e.x && (c.x - a) * (e.x - a) <= 0) { const float b = c.y + (e.y - c.y) * (a - c.x) / (e.x - c.x); b0 = std::min(b0, b); b1 = std::max(b1, b); } }
        for (float b : {b0, b1}) {
          g.pos.push_back(s.o + s.R * a + s.U * b + s.N * (proud + s.bend * a * a)); g.nor.push_back(glm::normalize(s.N - s.R * (2 * s.bend * a))); g.col.push_back(vec3(1));
          g.uv.push_back(vec2(f.X(a) / float(f.c.width()), f.Y(b) / float(f.c.height())));
        }
        if (i) { const uint32_t k = uint32_t(i) * 2; for (uint32_t e : {k - 2, k, k + 1, k - 2, k + 1, k - 1}) g.idx.push_back(e); }
      }
    } else for (const vec2& q : p) {
      g.pos.push_back(s.o + s.R * q.x + s.U * q.y + s.N * proud); g.nor.push_back(s.N); g.col.push_back(vec3(1));
      g.uv.push_back(vec2(f.X(q.x) / float(f.c.width()), f.Y(q.y) / float(f.c.height())));
    }
    if (s.bend == 0) g.idx = triangulate(p);
    gfx::TextureDesc d;
    d.width = f.c.width(); d.height = f.c.height(); d.format = gfx::TexFormat::SRGBA8; d.anisotropy = 8; d.wrap = gfx::Wrap::Clamp;
    const gfx::Texture t = dev.createTexture(d, f.c.pixels().data());
    L.tex.push_back(t);
    Material m;
    m.emissiveTex = t; m.shading = 7; m.doubleSided = true;
    if (physical) { m.baseTex = t; m.baseColor = vec4(1); m.metallic = 0.25f; m.roughness = 0.42f; }
    else { m.baseColor = vec4(0.004f, 0.004f, 0.005f, 1); m.metallic = 0; m.roughness = 0.2f; }
    faces.push_back({std::move(g), m});
  };
  auto theme = [&](std::array<const char*, NCOL> c) { for (size_t i = 0; i < size_t(NCOL); i++) L.col[i] = hexColor(c[i]); };
  constexpr float D = DEGF;
  //      White      Grey       Dim        Accent     Accent2    Red        Green      Amber      Dark       Road       Main       Line
  theme({"#ffffff", "#9aa3ad", "#4a525a", "#e4002b", "#ffffff", "#ff2a22", "#39d353", "#ffab1f", "#07090c", "#79838f", "#e9edf2", "#46515e"});
  switch (kind) {
    case Golf: {
      L.s[0] = screen({0.3509f, 0.9475f, 0.5648f}, {0, 0.145f, -0.989f}); L.s[1] = screen({0.0031f, 0.9672f, 0.5036f}, {0.204f, 0.146f, -0.968f});
      L.col[Accent] = hexColor("#f0142d"); L.col[Accent2] = hexColor("#1696e6"); L.col[Dim] = hexColor("#8d949d"); L.col[Road] = hexColor("#ffffff"); L.col[Line] = hexColor("#b9bec6");
      Face f(-0.121f, -0.0455f, 0.121f, 0.0455f, 4400, fonts);
      f.bg("#07080f", "#04050a"); f.glow(0, 0.010f, 0.075f, "#1a1c3a", 0.55f);
      for (float q : {-1.f, 1.f}) {
        const vec2 m(0.0785f * q, 0.0055f);
        f.glow(m.x, m.y, 0.0560f, "#a30a1c", 0.55f);
        f.disc(m, 0.0372f, "#0a0b10");
        const char* halo[4] = {"#3a0610", "#6d0a18", "#c01026", "#ff4a58"}; const float hw[4] = {0.0030f, 0.0019f, 0.0011f, 0.0004f};
        for (int k = 0; k < 4; k++) f.arc(m, 0.0374f, -141 * D, 141 * D, hw[k], halo[k]);
        f.arc(m, 0.0316f, -138 * D, 138 * D, 0.0088f, "#24262d");
        for (int i = 0; i <= 138; i++) { const float t = (-138.f + 2.f * float(i)) * D; const vec2 p = pol(m, 0.0359f, t), u = pol(m, 0.0274f, t); f.line(p.x, p.y, u.x, u.y, 0.00016f, "#33363f"); }
        const int steps = q < 0 ? 32 : 28;
        for (int i = 0; i <= steps; i++) {
          const float t = (-138.f + 276.f * float(i) / float(steps)) * D; const bool big = i % 4 == 0, hot = q < 0 && i >= 26;
          const vec2 p = pol(m, 0.0272f, t), u = pol(m, big ? 0.0252f : 0.0262f, t); f.line(p.x, p.y, u.x, u.y, big ? 0.0005f : 0.0003f, hot ? "#ff3a3a" : "#e6e9ee");
          if (big) { const vec2 n = pol(m, 0.0316f, t); f.text(std::to_string(q < 0 ? i / 4 : i * 10), n.x, n.y, q < 0 ? 0.0064f : 0.0052f, hot ? "#ff5a5a" : "#ffffff"); }
        }
        f.disc(m, 0.0250f, "#05060a"); f.arc(m, 0.0251f, -138 * D, 138 * D, 0.0003f, "#4a4e58");
      }
      f.text("rpm x1000", -0.0785f, -0.0265f, 0.0036f, "#aab0ba"); f.text("km/h", 0.0785f, -0.0265f, 0.0040f, "#aab0ba");
      f.disc({-0.0785f, 0.0165f}, 0.0068f, "#1b1d24"); f.line(-0.0985f, 0.0070f, -0.0585f, 0.0070f, 0.0003f, "#6d727c"); f.text("l/100 km", -0.0785f, -0.0080f, 0.0042f, "#c6cad1"); f.text("Consumption", -0.0785f, -0.0140f, 0.0046f, "#ffffff");
      f.line(0.0585f, 0.0060f, 0.0985f, 0.0060f, 0.0003f, "#6d727c"); f.text("Boost", 0.0785f, 0.0015f, 0.0046f, "#ffffff"); f.rect(0.0645f, -0.0040f, 0.0925f, -0.0023f, 0.0008f, "#2a2d35");
      f.text("km/h", 0, 0.0205f, 0.0046f, "#ffffff");
      f.poly({{-0.0275f, 0.0285f}, {-0.0250f, 0.0345f}}, 0.0006f, "#c6cad1"); f.poly({{-0.0175f, 0.0285f}, {-0.0200f, 0.0345f}}, 0.0006f, "#c6cad1"); f.poly({{-0.0250f, 0.0300f}, {-0.0245f, 0.0325f}, {-0.0205f, 0.0325f}, {-0.0200f, 0.0300f}, {-0.0250f, 0.0300f}}, 0.0005f, "#c6cad1");   // (the lane keeper)
      f.arc({-0.0190f, 0.0125f}, 0.0017f, 0, 6.283f, 0.0004f, "#c6cad1"); f.arc({-0.0140f, 0.0125f}, 0.0017f, 0, 6.283f, 0.0004f, "#c6cad1"); f.line(-0.0173f, 0.0125f, -0.0157f, 0.0125f, 0.0004f, "#c6cad1");   // (the way so far)
      f.poly({{0.0125f, 0.0105f}, {0.0155f, 0.0150f}, {0.0170f, 0.0130f}, {0.0180f, 0.0142f}, {0.0205f, 0.0105f}, {0.0125f, 0.0105f}}, 0.0005f, "#c6cad1");   // (the height above the sea)
      f.arc({-0.0165f, -0.0035f}, 0.0026f, 0, 6.283f, 0.0005f, "#c6cad1"); f.poly({{-0.0165f, -0.0018f}, {-0.0165f, -0.0035f}, {-0.0153f, -0.0035f}}, 0.0004f, "#c6cad1");
      f.arc({0.0165f, -0.0040f}, 0.0028f, -120 * D, 120 * D, 0.0005f, "#c6cad1"); f.line(0.0165f, -0.0040f, 0.0180f, -0.0025f, 0.0005f, "#c6cad1");
      f.text("Since start", 0, -0.0180f, 0.0046f, "#c6cad1");
      f.glow(0, -0.0400f, 0.0200f, "#9aa0ae", 0.28f); f.text("GTI", 0, -0.0305f, 0.0062f, "#f0142d", "center", true, 0.15f);
      put(L.s[0], soften({{-0.1200f, -0.0435f}, {0.1200f, -0.0435f}, {0.1165f, 0.028f}, {0.1000f, 0.0435f}, {-0.1000f, 0.0435f}, {-0.1165f, 0.028f}}, 0.006f), f);
      Face g(-0.1360f, -0.0615f, 0.1210f, 0.0470f, 4400, fonts);
      g.bg("#05070c", "#04050a"); g.glow(0.066f, -0.0170f, 0.0650f, "#a30a1c", 0.75f);
      g.rect(-0.1290f, -0.0477f, 0.0155f, 0.0302f, 0.0016f, "#dfe1e5");
      g.rect(-0.1265f, 0.0170f, -0.0800f, 0.0278f, 0.0014f, "#ffffff"); g.disc({-0.1205f, 0.0224f}, 0.0036f, "#1696e6"); g.poly({{-0.1222f, 0.0225f}, {-0.1205f, 0.0242f}, {-0.1188f, 0.0225f}}, 0.0006f, "#ffffff"); g.text("Home", -0.1150f, 0.0246f, 0.0050f, "#14161a", "left"); g.text("Legacy Village", -0.1150f, 0.0195f, 0.0040f, "#5a6068", "left");
      g.disc({-0.1190f, 0.0085f}, 0.0052f, "#ffffff"); g.text("3D", -0.1190f, 0.0085f, 0.0044f, "#14161a");
      g.disc({0.0075f, -0.0400f}, 0.0052f, "#ffffff"); g.arc({0.0068f, -0.0393f}, 0.0017f, 0, 6.283f, 0.0005f, "#14161a"); g.line(0.0080f, -0.0405f, 0.0096f, -0.0421f, 0.0006f, "#14161a");
      g.rect(0.0190f, -0.0157f, 0.1150f, 0.0302f, 0.0018f, "#090a0f"); g.rect(0.0190f, -0.0477f, 0.0655f, -0.0190f, 0.0018f, "#090a0f"); g.rect(0.0690f, -0.0477f, 0.1150f, -0.0190f, 0.0018f, "#090a0f");
      g.poly({{0.0230f, 0.0235f}, {0.0245f, 0.0247f}, {0.0260f, 0.0235f}, {0.0275f, 0.0224f}, {0.0290f, 0.0238f}}, 0.0005f, "#ffffff"); g.text("Hi, I'm", 0.0335f, 0.0257f, 0.0044f, "#c6cad1", "left"); g.text("IDA", 0.0335f, 0.0203f, 0.0056f, "#ffffff", "left"); g.poly({{0.1065f, 0.0255f}, {0.1085f, 0.0235f}, {0.1065f, 0.0215f}}, 0.0006f, "#ffffff");
      g.rect(0.0220f, -0.0010f, 0.1120f, 0.0150f, 0.0016f, "#15171e"); g.poly({{0.0255f, 0.0050f}, {0.0265f, 0.0085f}, {0.0305f, 0.0085f}, {0.0315f, 0.0050f}, {0.0255f, 0.0050f}}, 0.0005f, "#ffffff"); g.disc({0.0262f, 0.0040f}, 0.0014f, "#35c46a"); g.text("Have a good journey!", 0.0355f, 0.0097f, 0.0052f, "#ffffff", "left", true); g.text("No vehicle reports", 0.0355f, 0.0040f, 0.0048f, "#c6cad1", "left");
      g.rect(0.0220f, -0.0135f, 0.1120f, -0.0030f, 0.0016f, "#15171e"); g.arc({0.0285f, -0.0075f}, 0.0017f, 0, 6.283f, 0.0005f, "#ffffff"); g.poly({{0.0270f, -0.0085f}, {0.0285f, -0.0110f}, {0.0300f, -0.0085f}}, 0.0005f, "#ffffff"); g.text("Where to?", 0.0355f, -0.0082f, 0.0050f, "#ffffff", "left");
      g.text("Radio", 0.0422f, -0.0228f, 0.0044f, "#c6cad1"); g.rect(0.0330f, -0.0430f, 0.0515f, -0.0262f, 0.0008f, "#ffffff"); g.text("LEGACY", 0.0422f, -0.0305f, 0.0046f, "#14161a", "center", true); g.rect(0.0355f, -0.0410f, 0.0490f, -0.0345f, 0.0005f, "#d5122a"); g.text("FM 98.4", 0.0422f, -0.0378f, 0.0042f, "#ffffff", "center", true);
      g.poly({{0.0893f, -0.0262f}, {0.0885f, -0.0300f}, {0.0905f, -0.0340f}, {0.0940f, -0.0352f}}, 0.0010f, "#ffffff"); g.text("Connect phone?", 0.0920f, -0.0420f, 0.0048f, "#ffffff");
      for (int k = 0; k < 6; k++) g.rect(0.1050f + 0.0030f * float(k % 3), 0.0388f - 0.0030f * float(k / 3), 0.1070f + 0.0030f * float(k % 3), 0.0408f - 0.0030f * float(k / 3), 0.0003f, "#1696e6");   // (the menu)
      g.poly({{0.0850f, 0.0360f}, {0.0860f, 0.0400f}, {0.0915f, 0.0400f}, {0.0925f, 0.0360f}, {0.0850f, 0.0360f}}, 0.0005f, "#ffffff"); g.arc({0.0700f, 0.0382f}, 0.0028f, 0, 6.283f, 0.0004f, "#ffffff"); g.text("A", 0.0700f, 0.0382f, 0.0036f, "#ffffff", "center", true); g.poly({{0.0480f, 0.0362f}, {0.0485f, 0.0402f}, {0.0535f, 0.0402f}, {0.0540f, 0.0362f}}, 0.0005f, "#35a7ea"); g.text("ASSIST", 0.0510f, 0.0343f, 0.0026f, "#35a7ea");
      for (float q : {-1.f, 1.f}) { const float x = 0.0070f * -1 + 0.0430f * q; g.poly({{x - 0.0020f * q, -0.0510f}, {x - 0.0010f * q, -0.0552f}, {x + 0.0025f * q, -0.0556f}}, 0.0011f, "#e6e9ee"); for (int k = 0; k < 3; k++) g.rect(x - 0.0170f * q - 0.0012f, -0.0518f - 0.0018f * float(k), x - 0.0170f * q + 0.0012f, -0.0511f - 0.0018f * float(k), 0, k == 2 ? "#ff3a30" : "#5a1a18"); }
      g.frame(-0.0098f, -0.0562f, -0.0042f, -0.0508f, 0.0008f, 0.0005f, "#ff5a68");
      g.poly({{-0.1040f, -0.0515f}, {-0.0985f, -0.0515f}, {-0.1000f, -0.0550f}}, 0.0005f, "#e6e9ee"); g.poly({{-0.0880f, -0.0550f}, {-0.0870f, -0.0525f}, {-0.0830f, -0.0520f}, {-0.0815f, -0.0550f}, {-0.0880f, -0.0550f}}, 0.0005f, "#e6e9ee");
      g.text("AUTO", 0.0640f, -0.0534f, 0.0040f, "#ffffff"); g.text("CLIMA", 0.0790f, -0.0534f, 0.0040f, "#ffffff"); g.text("21.0", 0.1020f, -0.0534f, 0.0082f, "#ffffff"); g.text("21.0", -0.1210f, -0.0534f, 0.0082f, "#ffffff");
      put(L.s[1], box(-0.1350f, -0.0605f, 0.1200f, 0.0462f, 0.004f), g, 0.0016f);
      L.ambient = {1.0f, 0.12f, 0.10f};
      break;
    }
    case Rs6: {
      L.s[0] = screen({0.3808f, 0.9240f, 0.7300f}, {0, 0.105f, -0.994f}); L.s[1] = screen({-0.0364f, 0.8492f, 0.5971f}, {0.137f, 0.467f, -0.874f}); L.s[2] = screen({-0.0120f, 0.6988f, 0.5723f}, {0.101f, 0.762f, -0.639f});
      L.col[Accent] = hexColor("#ff2030");
      Face f(-0.147f, -0.047f, 0.147f, 0.047f, 3600, fonts);
      f.bg("#07080a", "#0b0c0f"); f.glow(0, -0.020f, 0.085f, "#5a0a12", 0.5f);
      for (int i = 0; i < 56; i++) { const float p = -0.112f + 0.224f * (float(i) + 0.12f) / 56, q = -0.112f + 0.224f * (float(i) + 0.88f) / 56, lift = 0.010f * (1 - std::pow(std::fabs(p) / 0.112f, 2.f)); f.rect(p, 0.0225f + lift * 0.25f, q, 0.0285f + lift, 0.0002f, i >= 47 ? "#3a0c10" : "#20242a"); }
      for (int i = 0; i <= 8; i++) { const float p = -0.112f + 0.224f * float(i) / 8, lift = 0.010f * (1 - std::pow(std::fabs(p) / 0.112f, 2.f)); f.text(std::to_string(i), p, 0.0330f + lift * 0.9f, 0.0056f, i >= 7 ? "#ff3040" : "#c8ced5", "center", true); }
      f.rect(-0.0115f, -0.0390f, 0.0115f, -0.0240f, 0.0022f, "#b3101e");
      for (float x : {-0.1000f, -0.0590f}) { f.arc({x, -0.0100f}, 0.0186f, -125 * D, 125 * D, 0.0030f, "#1b1e23"); f.arc({x, -0.0100f}, 0.0212f, -125 * D, 125 * D, 0.0004f, "#5b626b"); }
      f.text("% POWER", -0.1000f, -0.0200f, 0.0050f, "#9aa3ad"); f.text("bar BOOST", -0.0590f, -0.0200f, 0.0050f, "#9aa3ad");
      f.arc({0.0800f, -0.0100f}, 0.0200f, 0, 6.283f, 0.0004f, "#6a727b"); f.arc({0.0800f, -0.0100f}, 0.0100f, 0, 6.283f, 0.0003f, "#3a4048"); f.line(0.0580f, -0.0100f, 0.1020f, -0.0100f, 0.0003f, "#3a4048"); f.line(0.0800f, -0.0320f, 0.0800f, 0.0120f, 0.0003f, "#3a4048"); f.text("g", 0.0980f, -0.0290f, 0.0056f, "#9aa3ad");
      f.text("RS", -0.0275f, -0.0315f, 0.0095f, "#e8ebee", "center", true, 0.22f); f.text("6", 0.0275f, -0.0315f, 0.0095f, "#e8ebee", "center", true, 0.22f);
      put(L.s[0], box(-0.1465f, -0.0465f, 0.1465f, 0.0465f, 0.004f), f, 0.0012f);
      Face g(-0.2100f, -0.0635f, 0.1145f, 0.0575f, 3200, fonts);
      g.bg("#0d0f12", "#08090b"); g.rect(-0.1480f, -0.0600f, 0.1110f, 0.0450f, 0.0015f, "#0e141a"); g.line(-0.1510f, -0.0590f, -0.1510f, 0.0520f, 0.0003f, "#2c3137");
      { const char* M[] = {"NAV", "MEDIA", "TEL", "CAR", "RS"}; const float x[] = {-0.1720f, -0.1780f, -0.1740f, -0.1690f, -0.1630f}; for (int i = 0; i < 5; i++) g.text(M[i], x[i], 0.0400f - 0.0200f * float(i), 0.0060f, i == 0 ? "#ff3040" : "#aab2ba", "center", i == 0); }
      put(L.s[1], soften({{-0.1600f, -0.0620f}, {0.1130f, -0.0620f}, {0.1130f, 0.0565f}, {-0.1590f, 0.0565f}, {-0.2060f, 0.0320f}}, 0.005f), g);
      Face h(-0.1270f, -0.0460f, 0.1230f, 0.0550f, 3200, fonts);
      h.bg("#101216", "#0a0b0d");
      h.text("OUTSIDE", -0.0020f, 0.0325f, 0.0048f, "#8b939c");
      for (float x : {-0.0860f, 0.0820f}) { h.text("21.0", x, 0.0230f, 0.0200f, "#f1f3f5", "center", false); h.text("\xC2\xB0" "C", x + 0.0205f, 0.0270f, 0.0070f, "#9aa3ad"); h.arc({x, 0.0230f}, 0.0265f, 200 * D, 340 * D, 0.0009f, "#c62232"); h.text("AUTO", x, 0.0040f, 0.0060f, "#ff3040", "center", true); }
      for (int i = 0; i < 7; i++) { const float x = -0.0180f + 0.0053f * float(i); h.rect(x, -0.0010f, x + 0.0036f, 0.0015f + 0.0014f * float(i), 0.0004f, i < 3 ? "#ff3040" : "#33383f"); }
      { const char* M[] = {"A/C", "SYNC", "REAR", "SEAT", "FAN"}; for (int i = 0; i < 5; i++) { const float x = -0.1020f + 0.0500f * float(i); h.rect(x - 0.0210f, -0.0360f, x + 0.0210f, -0.0150f, 0.002f, "#1a1d22"); h.text(M[i], x, -0.0255f, 0.0066f, i == 0 ? "#ffffff" : "#b7bec6"); } }
      put(L.s[2], box(-0.1255f, -0.0450f, 0.1215f, 0.0540f, 0.003f), h, 0.0012f);
      rings(L, *vm, dev);
      L.ambient = {1.0f, 0.16f, 0.14f};
      break;
    }
    case Tesla: {
      L.s[0] = screen({-0.0067f, 0.8599f, 0.7019f}, {0, 0.353f, -0.936f});
      //      White(ink) Grey       Dim        Accent     Accent2    Red        Green      Amber      Dark(case) Road       Main       Line
      theme({"#1a1c20", "#8c9298", "#bfc4c9", "#3067e0", "#3067e0", "#e22318", "#1faf4b", "#e08a00", "#b9bfc6", "#ffffff", "#ffffff", "#cdd6cf"});
      L.day = 0.95f; L.night = 0.16f;
      Face f(-0.2030f, -0.0850f, 0.1890f, 0.1015f, 3400, fonts);
      f.bg("#f4f5f6", "#eceef0"); f.rect(-0.0700f, -0.0655f, 0.1890f, 0.1015f, 0, "#dfe6df"); f.glow(0.10f, 0.05f, 0.12f, "#eef2ee", 0.9f);
      f.line(-0.0700f, -0.0655f, -0.0700f, 0.1015f, 0.0004f, "#c8cdd2");
      // the car from behind on its lane
      const float x = -0.1370f, y = -0.0340f;
      f.rect(x - 0.0165f, y - 0.0145f, x - 0.0105f, y - 0.0040f, 0.0012f, "#25282c"); f.rect(x + 0.0105f, y - 0.0145f, x + 0.0165f, y - 0.0040f, 0.0012f, "#25282c");
      f.c.fillStyle("#b3121c"); f.c.beginPath(); f.c.moveTo(f.X(x - 0.0175f), f.Y(y - 0.0100f)); f.c.bezierCurveTo(f.X(x - 0.0190f), f.Y(y + 0.0030f), f.X(x - 0.0165f), f.Y(y + 0.0060f), f.X(x - 0.0125f), f.Y(y + 0.0075f));
      f.c.bezierCurveTo(f.X(x - 0.0085f), f.Y(y + 0.0180f), f.X(x + 0.0085f), f.Y(y + 0.0180f), f.X(x + 0.0125f), f.Y(y + 0.0075f)); f.c.bezierCurveTo(f.X(x + 0.0165f), f.Y(y + 0.0060f), f.X(x + 0.0190f), f.Y(y + 0.0030f), f.X(x + 0.0175f), f.Y(y - 0.0100f)); f.c.closePath(); f.c.fill();
      f.c.fillStyle("#2a2f36"); f.c.beginPath(); f.c.moveTo(f.X(x - 0.0100f), f.Y(y + 0.0072f)); f.c.bezierCurveTo(f.X(x - 0.0070f), f.Y(y + 0.0158f), f.X(x + 0.0070f), f.Y(y + 0.0158f), f.X(x + 0.0100f), f.Y(y + 0.0072f)); f.c.closePath(); f.c.fill();
      for (float q : {-1.f, 1.f}) f.rect(x + q * 0.0130f - 0.0034f, y + 0.0014f, x + q * 0.0130f + 0.0034f, y + 0.0036f, 0.0008f, "#ff5a4a");
      f.rect(x - 0.0055f, y - 0.0062f, x + 0.0055f, y - 0.0030f, 0.0006f, "#f1f1ef"); f.rect(x - 0.0150f, y - 0.0112f, x + 0.0150f, y - 0.0088f, 0.0010f, "#1d1f22");
      f.rect(-0.1930f, 0.0352f, -0.0810f, 0.0369f, 0.0008f, "#d8dce0");
      f.rect(-0.1180f, 0.0875f, -0.0980f, 0.0945f, 0.0014f, "#c4c9ce"); f.rect(-0.1175f, 0.0880f, -0.1032f, 0.0940f, 0.0010f, "#25b252"); f.text("82 %", -0.0960f, 0.0908f, 0.0068f, "#2a2d31", "left");
      f.rect(-0.2030f, -0.0850f, 0.1890f, -0.0655f, 0, "#f7f8f9"); f.line(-0.2030f, -0.0655f, 0.1890f, -0.0655f, 0.0004f, "#cfd4d9");
      f.text("21.0\xC2\xB0", -0.1650f, -0.0750f, 0.0105f, "#1a1c20", "center", true); f.text("21.0\xC2\xB0", 0.0700f, -0.0750f, 0.0105f, "#1a1c20", "center", true);
      { const char* M[] = {"Car", "Media", "Phone", "Camera", "Charge"}; for (int i = 0; i < 5; i++) f.text(M[i], -0.1080f + 0.0300f * float(i), -0.0750f, 0.0066f, "#565c63"); }
      put(L.s[0], box(-0.2022f, -0.0843f, 0.1878f, 0.1008f, 0.0035f), f);
      tesla(L, dev);
      L.ambient = {0.95f, 0.85f, 0.72f};
      break;
    }
    case X3: {
      L.s[0] = screen({0.3745f, 1.0607f, 0.5795f}, {-0.002f, 0.374f, -0.928f}); L.s[1] = screen({0.0290f, 1.1384f, 0.5173f}, {0.131f, 0.217f, -0.967f});
      L.col[Accent] = hexColor("#3aa8ff"); L.col[Accent2] = hexColor("#ff8a3c"); L.col[Line] = hexColor("#33465c"); L.col[Main] = hexColor("#d6e4f4"); L.col[Road] = hexColor("#64798f");
      Face f(-0.146f, -0.0455f, 0.148f, 0.0655f, 3600, fonts);
      f.bg("#080d14", "#05070b"); f.glow(-0.095f, 0.008f, 0.060f, "#0e3a66", 0.6f); f.glow(0.095f, 0.008f, 0.060f, "#5a2a10", 0.5f);
      const std::vector<vec2> R = mirrored(HEX);
      f.poly(HEX, 0.0040f, "#152435"); f.poly(R, 0.0040f, "#2b1b12");
      for (int k = 0; k < 2; k++) {
        const auto& P = k ? R : HEX;
        std::vector<vec2> outer;
        for (int i = 0; i <= 40; i++) { vec2 d(0); const vec2 p = along(P, float(i) / 40, &d); vec2 n(-d.y, d.x); if (k) n = -n; outer.push_back(p + n * 0.0040f); }
        f.poly(outer, 0.0006f, k ? "#ffb27a" : "#8fd0ff");
        const int N = k ? 14 : 26, big = k ? 2 : 4;
        for (int i = 0; i <= N; i++) {
          vec2 d(0);
          const vec2 p = along(P, float(i) / float(N), &d);
          vec2 n(-d.y, d.x);
          if (k) n = -n;
          const bool major = i % big == 0;
          const bool red = k && i >= 13;
          f.line(p.x - n.x * 0.0024f, p.y - n.y * 0.0024f, p.x - n.x * (major ? 0.0066f : 0.0046f), p.y - n.y * (major ? 0.0066f : 0.0046f), major ? 0.0007f : 0.0004f, red ? "#ff4030" : major ? "#eef3f8" : "#6f7c8a");
          if (major && i > 0) f.text(std::to_string(k ? i / 2 : i * 10), p.x - n.x * 0.0125f, p.y - n.y * 0.0110f, 0.0060f, red ? "#ff4030" : "#dfe6ee");
        }
      }
      f.rect(-0.0385f, -0.0300f, 0.0385f, 0.0440f, 0.002f, "#0a121b"); f.line(-0.0385f, -0.0330f, 0.0385f, -0.0330f, 0.0003f, "#25313d");
      put(L.s[0], soften({{-0.1440f, -0.0440f}, {0.1460f, -0.0440f}, {0.1460f, 0.0450f}, {0.1260f, 0.0580f}, {0.0400f, 0.0640f}, {-0.0400f, 0.0640f}, {-0.1240f, 0.0580f}, {-0.1440f, 0.0450f}}, 0.005f), f);
      Face g(-0.1090f, -0.0615f, 0.1830f, 0.0490f, 3400, fonts);
      g.bg("#0c1118", "#070a0e"); g.rect(-0.0800f, -0.0480f, 0.0450f, 0.0370f, 0.0015f, "#0d1722");
      { const char* M[] = {"MENU", "MEDIA", "TEL", "NAV"}; for (int i = 0; i < 4; i++) { g.text(M[i], -0.0940f, 0.0290f - 0.0210f * float(i), 0.0052f, i == 3 ? "#5bb8ff" : "#a9b4c0", "center", i == 3); if (i) g.line(-0.1040f, 0.0395f - 0.0210f * float(i), -0.0840f, 0.0395f - 0.0210f * float(i), 0.0003f, "#1f2a36"); } }
      g.rect(0.0490f, -0.0480f, 0.1110f, 0.0370f, 0.0015f, "#121a24"); g.line(0.0525f, 0.0250f, 0.1075f, 0.0250f, 0.0007f, "#3aa8ff"); g.text("RADIO", 0.0530f, 0.0310f, 0.0058f, "#c7d0da", "left");
      g.glow(0.0800f, 0.0010f, 0.0230f, "#ff8a3c", 0.55f); g.rect(0.0640f, -0.0130f, 0.0960f, 0.0170f, 0.0015f, "#24405c"); g.c.fillStyle("#dbe7f2"); g.c.beginPath(); g.c.moveTo(g.X(0.0640f), g.Y(-0.0120f)); g.c.lineTo(g.X(0.0750f), g.Y(0.0080f)); g.c.lineTo(g.X(0.0810f), g.Y(-0.0010f)); g.c.lineTo(g.X(0.0870f), g.Y(0.0110f)); g.c.lineTo(g.X(0.0960f), g.Y(-0.0120f)); g.c.closePath(); g.c.fill();
      g.text("Alpine FM", 0.0800f, -0.0230f, 0.0070f, "#eef2f6"); g.rect(0.0560f, -0.0340f, 0.1040f, -0.0332f, 0.0003f, "#2c3a48"); g.rect(0.0560f, -0.0340f, 0.0800f, -0.0332f, 0.0003f, "#3aa8ff");
      g.rect(0.1150f, -0.0480f, 0.1800f, 0.0370f, 0.0015f, "#121a24"); g.line(0.1185f, 0.0250f, 0.1765f, 0.0250f, 0.0007f, "#ff8a3c"); g.text("ALTITUDE", 0.1190f, 0.0310f, 0.0058f, "#c7d0da", "left"); g.text("m", 0.1480f, -0.0085f, 0.0060f, "#8f9ba8"); g.text("OUTSIDE", 0.1480f, -0.0210f, 0.0050f, "#8f9ba8");
      g.text("-  21.0  +", -0.0500f, -0.0545f, 0.0066f, "#dfe6ee"); g.text("-  21.0  +", 0.1300f, -0.0545f, 0.0066f, "#dfe6ee");
      put(L.s[1], box(-0.1070f, -0.0600f, 0.1812f, 0.0472f, 0.0022f), g);
      L.ambient = {0.30f, 0.58f, 1.0f};
      if (assets) ownInside(L, "car_bmw_x3", *assets);
      break;
    }
    case Yaris: {
      L.s[0] = screen({0.3239f, 0.9182f, 0.5370f}, {0, 0.729f, -0.684f}); L.s[1] = screen({-0.0163f, 1.0071f, 0.4579f}, {0, 0.175f, -0.985f});
      Face f(-0.141f, -0.059f, 0.141f, 0.050f, 3800, fonts);
      f.bg("#0a0b0c", "#060707");
      const vec2 A(-0.0830f, -0.0060f), B(0.0830f, -0.0060f);
      for (int k = 0; k < 2; k++) {
        const vec2 m = k ? B : A;
        f.disc(m, 0.0470f, "#0d0e10"); f.arc(m, 0.0470f, 0, 6.283f, 0.0011f, "#5d646c"); f.arc(m, 0.0458f, 0, 6.283f, 0.0005f, "#1b1d20");
        if (k) f.scale(m, 0.0440f, -130 * D, 130 * D, 0, 260, 20, 5, 1e9f, 0.0325f, 0.0062f, "#f6f8fa", "#89929b", "#ff2a22");
        else f.scale(m, 0.0440f, -130 * D, 130 * D, 0, 8, 1, 0.25f, 6.95f, 0.0315f, 0.0092f, "#f6f8fa", "#89929b", "#ff2a22");
        f.arc(m, 0.0210f, 0, 6.283f, 0.0004f, "#2b2f34");
      }
      f.rect(-0.0905f, -0.0255f, -0.0835f, -0.0185f, 0.0004f, "#1a1c1f"); f.rect(-0.0830f, -0.0255f, -0.0760f, -0.0185f, 0.0004f, "#d4001c"); f.text("G", -0.0870f, -0.0220f, 0.0070f, "#ffffff", "center", true); f.text("R", -0.0795f, -0.0220f, 0.0070f, "#ffffff", "center", true);
      f.text("x1000 r/min", -0.0830f, -0.0315f, 0.0042f, "#8b949d"); f.text("km/h", 0.0830f, -0.0230f, 0.0060f, "#8b949d");
      f.rect(-0.0330f, -0.0245f, 0.0330f, 0.0355f, 0.0015f, "#10131a"); f.frame(-0.0330f, -0.0245f, 0.0330f, 0.0355f, 0.0015f, 0.0004f, "#363c45"); f.rect(-0.0290f, -0.0085f, 0.0290f, -0.0055f, 0.0005f, "#262b33"); f.line(-0.0300f, 0.0050f, 0.0300f, 0.0050f, 0.0003f, "#363c45");
      put(L.s[0], soften({{-0.1390f, -0.0400f}, {-0.1250f, -0.0575f}, {-0.0750f, -0.0575f}, {-0.0450f, -0.0410f}, {0, -0.0320f}, {0.0450f, -0.0410f}, {0.0750f, -0.0575f}, {0.1250f, -0.0575f}, {0.1390f, -0.0400f}, {0.1360f, 0.0050f}, {0.1150f, 0.0320f}, {0.0800f, 0.0450f}, {0, 0.0490f}, {-0.0800f, 0.0450f}, {-0.1150f, 0.0320f}, {-0.1360f, 0.0050f}}, 0.012f), f);
      Face g(-0.0895f, -0.0525f, 0.0900f, 0.0685f, 3800, fonts);
      g.bg("#15181d", "#0b0d10"); g.rect(-0.0860f, -0.0490f, 0.0865f, 0.0540f, 0.001f, "#111820"); g.text("Map", -0.0845f, 0.0610f, 0.0075f, "#d9dee4", "left");
      put(L.s[1], box(-0.0890f, -0.0520f, 0.0895f, 0.0680f, 0.002f), g, 0.0012f);
      L.ambient = {0.9f, 0.2f, 0.16f};
      break;
    }
    case Sls: {
      const vec3 n(0, 0.248f, -0.969f);
      L.s[0] = screen({0.4251f, 0.8095f, 0.1415f}, n);
      { const Screen m = L.s[0]; L.s[1] = L.s[2] = m; L.s[1].o = m.o - m.R * 0.0950f - m.U * 0.0040f; L.s[2].o = m.o + m.R * 0.0955f - m.U * 0.0040f; }
      L.s[3] = screen({-0.0005f, 0.7316f, 0.0427f}, {0, 0.320f, -0.947f});
      for (int k = 0; k < 2; k++) {
        // brushed silver, a dark woven middle, black italic figures
        Face f(-0.0460f, -0.0460f, 0.0460f, 0.0460f, 7000, fonts);
        f.c.fillStyle("#b9bdc2"); f.c.fillRect(0, 0, float(f.c.width()), float(f.c.height()));
        for (int i = 0; i < 260; i++) { const float r = 0.0180f + 0.0280f * float(i) / 260, w = std::sin(float(i) * 12.9898f) * 43758.5453f, u = w - std::floor(w); f.arc({0, 0}, r, 0, 6.283f, 0.00012f, u < 0.33f ? "#a9adb3" : u < 0.66f ? "#c6cacf" : "#d3d7db"); }
        f.disc({0, 0}, 0.0218f, "#17191c"); f.arc({0, 0}, 0.0218f, 0, 6.283f, 0.0007f, "#7f858c");
        for (int j = -22; j <= 22; j++) for (int i = -22; i <= 22; i++) { const vec2 q(float(i) * 0.00095f + (j & 1 ? 0.00047f : 0.f), float(j) * 0.00095f); if (glm::length(q) < 0.0208f) f.disc(q, 0.00030f, "#33373c"); }
        const float t0 = -180 * D;
        if (k == 0) { f.scale({0, 0}, 0.0440f, t0, 90 * D, 0, 360, 30, 10, 1e9f, 0.0310f, 0.0064f, "#16181b", "#43484e", "#c4121c", true, 0.15f); f.text("km/h", 0.0265f, -0.0265f, 0.0058f, "#16181b", "center", false, 0.15f); }
        else { f.scale({0, 0}, 0.0440f, t0, 60 * D, 0, 8, 1, 0.25f, 7.2f, 0.0310f, 0.0085f, "#16181b", "#43484e", "#c4121c", true, 0.15f); f.text("1/min x 1000", 0.0240f, -0.0265f, 0.0042f, "#16181b", "center", false, 0.15f); }
        put(L.s[1 + k], ringOf({0, 0}, 0.0452f), f, 0.0080f, true);
      }
      Face m(-0.0355f, -0.0415f, 0.0355f, 0.0222f, 5000, fonts);
      m.bg("#0d2140", "#081427"); m.line(-0.0320f, 0.0118f, 0.0320f, 0.0118f, 0.0003f, "#7f95b5"); m.line(-0.0320f, -0.0112f, 0.0320f, -0.0112f, 0.0003f, "#7f95b5");
      m.text("Engine oil", -0.0310f, -0.0165f, 0.0056f, "#c6d2e4", "left"); m.text("Coolant", -0.0310f, -0.0245f, 0.0056f, "#c6d2e4", "left"); m.rect(-0.0330f, -0.0328f, 0.0330f, -0.0283f, 0, "#cfd6df"); m.text("AMG", 0, -0.0306f, 0.0052f, "#10131a", "center", true, 0.25f);
      put(L.s[0], box(-0.0350f, -0.0410f, 0.0350f, 0.0217f, 0.0008f), m);
      Face g(-0.0750f, -0.0448f, 0.0738f, 0.0455f, 4200, fonts);
      g.bg("#121416", "#0a0b0c"); g.rect(-0.0710f, -0.0405f, 0.0695f, 0.0330f, 0.0012f, "#0f151b"); g.text("AMG", 0, 0.0388f, 0.0075f, "#cfd4da", "center", true, 0.25f);
      put(L.s[3], box(-0.0743f, -0.0441f, 0.0729f, 0.0447f, 0.0045f), g, 0.0012f);
      L.ambient = {1.0f, 0.9f, 0.76f};
      break;
    }
    case Huracan: {
      L.s[0] = screen({0.3602f, 0.7784f, 0.6143f}, {0, 0.407f, -0.914f});
      L.col[Accent] = hexColor("#ffd21f"); L.col[Red] = hexColor("#ff2418");
      Face f(-0.1435f, -0.0520f, 0.1445f, 0.0485f, 3700, fonts);
      f.bg("#0a0d14", "#04060a"); f.glow(0, -0.0200f, 0.0750f, "#20304c", 0.75f);
      const vec2 m(0, -0.0560f);
      for (int i = 0; i < 40; i++) { const float q = (float(i) + 0.0030f * 40) / 40; f.arc(m, 0.0922f, (-62 + 124 * q) * D, (-62 + 124 * (q + 0.0190f)) * D, 0.0085f, q >= 0.82f ? "#4a1012" : q >= 0.68f ? "#33291a" : "#1f2838"); }
      f.arc(m, 0.0985f, -63 * D, 63 * D, 0.0008f, "#b8c6da"); f.arc(m, 0.0862f, -63 * D, 63 * D, 0.0005f, "#5b6b83");
      for (int i = 0; i <= 10; i++) { const vec2 p = pol(m, 0.0795f, (-62 + 12.4f * float(i)) * D); f.text(std::to_string(i), p.x, p.y, 0.0080f, i >= 9 ? "#ff3a2c" : "#f1f5fb", "center", true, 0.18f); }
      for (float q : {-1.f, 1.f}) {   // the two pale wedges under the arch
        f.c.fillStyle("#1a2434"); f.c.beginPath(); f.c.moveTo(f.X(q * 0.0400f), f.Y(-0.0500f)); f.c.lineTo(f.X(q * 0.0560f), f.Y(-0.0275f)); f.c.lineTo(f.X(q * 0.1120f), f.Y(-0.0275f)); f.c.lineTo(f.X(q * 0.1000f), f.Y(-0.0500f)); f.c.closePath(); f.c.fill();
        f.poly({{q * 0.0400f, -0.0500f}, {q * 0.0560f, -0.0275f}, {q * 0.1120f, -0.0275f}}, 0.0006f, "#aebdd2");
      }
      f.arc({-0.1170f, -0.0080f}, 0.0150f, 0, 6.283f, 0.0004f, "#8494ab"); f.arc({-0.1170f, -0.0080f}, 0.0075f, 0, 6.283f, 0.0003f, "#45536a"); f.line(-0.1330f, -0.0080f, -0.1010f, -0.0080f, 0.0003f, "#45536a"); f.line(-0.1170f, -0.0240f, -0.1170f, 0.0080f, 0.0003f, "#45536a");
      f.text("SPORT", 0.1000f, -0.0225f, 0.0060f, "#ffd21f", "center", true, 0.18f); f.text("x1000", -0.0880f, -0.0225f, 0.0046f, "#8494ab", "center", false, 0.18f);
      put(L.s[0], soften({{-0.1130f, -0.0490f}, {0.1130f, -0.0500f}, {0.1420f, -0.0290f}, {0.1420f, 0.0080f}, {0.0860f, 0.0470f}, {-0.0870f, 0.0470f}, {-0.1410f, 0.0100f}, {-0.1410f, -0.0290f}}, 0.005f), f, 0.0012f);
      L.ambient = {1.0f, 0.36f, 0.10f};
      break;
    }
    case Etron: {
      L.s[0] = screen({0.3845f, 0.9122f, 0.6310f}, {0, 0.061f, -0.998f}); L.s[1] = screen({0, 0.8900f, 0.5500f}, {0.144f, 0.496f, -0.856f});
      L.col[Accent] = hexColor("#ff3040"); L.col[Green] = hexColor("#4be08a");
      Face f(-0.1620f, -0.0510f, 0.2020f, 0.0715f, 3200, fonts);
      f.bg("#090b0e", "#050607"); f.glow(0.0177f, 0.0080f, 0.0700f, "#1a3040", 0.7f);
      const vec2 m(0.0177f, 0.0080f);
      f.arc(m, 0.0420f, -140 * D, 110 * D, 0.0042f, "#171c22"); f.arc(m, 0.0420f, -140 * D, -95 * D, 0.0042f, "#123524"); f.arc(m, 0.0458f, -140 * D, 110 * D, 0.0005f, "#8a949e");
      for (int i = 0; i <= 10; i++) { const float t = (-95 + 20.5f * float(i)) * D; const vec2 p = pol(m, 0.0472f, t), q = pol(m, i % 5 ? 0.0488f : 0.0505f, t); f.line(p.x, p.y, q.x, q.y, i % 5 ? 0.0004f : 0.0008f, "#c6cdd4"); if (i % 5 == 0) { const vec2 w = pol(m, 0.0560f, t); f.text(std::to_string(i * 10), w.x, w.y, 0.0060f, "#c6cdd4"); } }
      { const vec2 w = pol(m, 0.0560f, -128 * D); f.text("CHARGE", w.x - 0.0040f, w.y - 0.0010f, 0.0052f, "#4be08a"); } f.text("% POWER", 0.0177f, -0.0320f, 0.0052f, "#8b949d");
      f.text("RANGE", -0.0800f, 0.0215f, 0.0056f, "#8b949d"); f.rect(-0.1080f, -0.0060f, -0.0520f, -0.0030f, 0.0008f, "#20262c"); f.rect(-0.1080f, -0.0060f, -0.0650f, -0.0030f, 0.0008f, "#4be08a"); f.text("77 %", -0.0800f, -0.0125f, 0.0062f, "#c6cdd4");
      f.text("CONSUMPTION", 0.1150f, 0.0390f, 0.0056f, "#8b949d"); f.rect(0.0880f, 0.0170f, 0.1420f, 0.0190f, 0.0006f, "#20262c"); f.line(-0.1250f, 0.0460f, -0.0400f, 0.0460f, 0.0003f, "#2f363d"); f.line(0.0760f, 0.0460f, 0.1560f, 0.0460f, 0.0003f, "#2f363d");
      put(L.s[0], soften({{-0.0980f, -0.0490f}, {0.1360f, -0.0490f}, {0.1670f, -0.0340f}, {0.1970f, 0}, {0.1680f, 0.0600f}, {0.1510f, 0.0690f}, {-0.1180f, 0.0690f}, {-0.1240f, 0.0610f}, {-0.1580f, 0}, {-0.1240f, -0.0370f}}, 0.006f), f);
      Face g(-0.0980f, -0.0640f, 0.1440f, 0.0410f, 3800, fonts);
      g.bg("#0d1013", "#07090b"); g.rect(-0.0720f, -0.0590f, 0.1390f, 0.0290f, 0.0015f, "#0d151b");
      { const char* M[] = {"NAV", "CAR", "MEDIA", "TEL"}; for (int i = 0; i < 4; i++) g.text(M[i], -0.0850f, 0.0215f - 0.0215f * float(i), 0.0058f, i ? "#a5aeb7" : "#ff4050", "center", i == 0); }
      put(L.s[1], box(-0.0970f, -0.0628f, 0.1430f, 0.0398f, 0.0022f), g);
      L.ambient = {0.72f, 0.34f, 1.0f};
      break;
    }
    case Taycan: {   // (after photographs: one curved glass with three round tubes, the band of displays across the dash, the touch panel on the console)
      theme({"#ffffff", "#9aa3ad", "#4a525a", "#ff3b30", "#ffffff", "#ff2a22", "#43e08c", "#ffb224", "#07090c", "#79838f", "#e9edf2", "#3d4753"});
      L.s[0] = screen({0.3700f, 0.8786f, 0.4660f}, {0, 0.309f, -0.951f});
      L.s[1] = screen({0, 0.7750f, 0.4750f}, {0, 0, -1}); L.s[2] = screen({-0.3600f, 0.7750f, 0.4952f}, {-0.038f, 0, -1});
      L.s[3] = screen({0, 0.6550f, 0.2900f}, {0, 0.951f, -0.309f}); L.s[4] = screen({0, 0.9400f, 0.7197f}, {0, 0, -1});
      Face f(-0.2050f, -0.0675f, 0.2050f, 0.0675f, 4000, fonts);
      f.bg("#0a0c10", "#040506");
      const vec2 A(-0.1310f, -0.0020f), C(0, -0.0040f), Q(0.1310f, -0.0020f);
      f.glow(A.x, A.y, 0.0620f, "#24303c", 0.55f); f.glow(C.x, C.y, 0.0740f, "#2a3643", 0.65f); f.glow(Q.x, Q.y, 0.0620f, "#1d3a30", 0.50f);
      for (int k = 0; k < 3; k++) { const vec2 m = k == 0 ? A : k == 1 ? C : Q; const float r = k == 1 ? 0.0545f : 0.0480f; f.disc(m, r, "#07080b"); f.arc(m, r, 0, 6.2832f, 0.0007f, "#59626d"); f.arc(m, r - 0.0012f, 0, 6.2832f, 0.0004f, "#20262d"); }
      f.arc(A, 0.0453f, -130 * D, 130 * D, 0.0017f, "#232a31");
      f.scale(A, 0.0430f, -130 * D, 130 * D, 0, 280, 40, 10, 999, 0.0325f, 0.0062f, "#e9edf2", "#7d8792", "#ff3b30");
      f.text("km/h", A.x, -0.0135f, 0.0052f, "#8b949d");
      f.arc(C, 0.0510f, -130 * D, 130 * D, 0.0040f, "#191e24"); f.arc(C, 0.0510f, -130 * D, -80 * D, 0.0040f, "#12382a");
      for (int i = 0; i <= 10; i++) { const float t = (-80 + 21.f * float(i)) * D; const vec2 p = pol(C, 0.0476f, t), q = pol(C, i % 5 ? 0.0455f : 0.0435f, t); f.line(p.x, p.y, q.x, q.y, i % 5 ? 0.0004f : 0.0008f, "#c6cdd4"); }
      f.arc(Q, 0.0444f, -130 * D, 130 * D, 0.0037f, "#141d1a");
      for (int i = 0; i <= 4; i++) { const float t = (-130 + 65.f * float(i)) * D; const vec2 p = pol(Q, 0.0415f, t), q = pol(Q, 0.0390f, t); f.line(p.x, p.y, q.x, q.y, 0.0006f, "#c6cdd4"); }
      put(L.s[0], box(-0.2035f, -0.0662f, 0.2035f, 0.0662f, 0.0130f, 10), f);
      Face g(-0.1275f, -0.0475f, 0.1275f, 0.0475f, 3800, fonts);
      g.bg("#101419", "#090b0e"); g.rect(-0.0830f, -0.0455f, 0.1255f, 0.0330f, 0.0016f, "#0d1319"); g.line(-0.0830f, 0.0340f, 0.1255f, 0.0340f, 0.0003f, "#2a323a");
      { const char* M[] = {"Map", "Media", "Charge", "Car"}; const char* U[] = {"#ff3b30", "#2f7fe0", "#36c27a", "#8d97a3"};
        for (int i = 0; i < 4; i++) { const float y = 0.0335f - 0.0225f * float(i); g.rect(-0.1235f, y - 0.0085f, -0.0875f, y + 0.0085f, 0.0022f, i ? "#171c22" : "#262e37"); g.disc({-0.1165f, y}, 0.0036f, U[i]); g.text(M[i], -0.1105f, y, 0.0060f, i ? "#aab3bd" : "#ffffff", "left", i == 0); } }
      put(L.s[1], box(-0.1262f, -0.0462f, 0.1262f, 0.0462f, 0.0040f), g);
      Face h(-0.1200f, -0.0425f, 0.1200f, 0.0425f, 3800, fonts);
      h.bg("#0f1317", "#080a0c");
      h.rect(-0.1120f, -0.0330f, -0.0460f, 0.0330f, 0.0020f, "#16365c");   // (the cover: a white peak before a blue evening)
      { h.c.fillStyle("#dfe9f3"); h.c.beginPath(); h.c.moveTo(h.X(-0.1120f), h.Y(-0.0180f)); for (const vec2& p : {vec2(-0.0960f, -0.0010f), vec2(-0.0890f, -0.0070f), vec2(-0.0760f, 0.0160f), vec2(-0.0660f, 0.0010f), vec2(-0.0600f, 0.0060f), vec2(-0.0460f, -0.0140f), vec2(-0.0460f, -0.0330f), vec2(-0.1120f, -0.0330f)}) h.c.lineTo(h.X(p.x), h.Y(p.y)); h.c.closePath(); h.c.fill(); h.disc({-0.0590f, 0.0220f}, 0.0040f, "#ffd9a0"); }
      h.text("Ski Legacy Radio", -0.0380f, 0.0230f, 0.0068f, "#9aa3ad", "left"); h.text("First Tracks", -0.0380f, 0.0090f, 0.0120f, "#ffffff", "left", true); h.text("The Fresh Lines", -0.0380f, -0.0030f, 0.0070f, "#c6cdd4", "left");
      h.rect(-0.0380f, -0.0150f, 0.1060f, -0.0138f, 0.0005f, "#2a323a"); h.rect(-0.0380f, -0.0150f, 0.0240f, -0.0138f, 0.0005f, "#ff3b30"); h.disc({0.0240f, -0.0144f}, 0.0017f, "#ffffff");
      for (float q : {-1.f, 1.f}) h.poly({{0.0340f + 0.0180f * q - 0.0030f * q, -0.0220f}, {0.0340f + 0.0180f * q + 0.0030f * q, -0.0262f}, {0.0340f + 0.0180f * q - 0.0030f * q, -0.0304f}}, 0.0009f, "#e9edf2");
      h.rect(0.0305f, -0.0304f, 0.0325f, -0.0220f, 0.0004f, "#ffffff"); h.rect(0.0355f, -0.0304f, 0.0375f, -0.0220f, 0.0004f, "#ffffff");
      put(L.s[2], box(-0.1188f, -0.0413f, 0.1188f, 0.0413f, 0.0040f), h);
      Face k(-0.0725f, -0.0925f, 0.0725f, 0.0925f, 3600, fonts);
      k.bg("#0c0f13", "#07090b");
      for (float q : {-1.f, 1.f}) { const float x = 0.0400f * q; k.rect(x - 0.0270f, 0.0360f, x + 0.0270f, 0.0840f, 0.0035f, "#14191f"); k.text("21.0\xC2\xB0", x, 0.0600f, 0.0135f, "#ffffff", "center", true); k.poly({{x - 0.0035f, 0.0740f}, {x, 0.0770f}, {x + 0.0035f, 0.0740f}}, 0.0009f, "#ff5a4a"); k.poly({{x - 0.0035f, 0.0465f}, {x, 0.0435f}, {x + 0.0035f, 0.0465f}}, 0.0009f, "#4a9cff"); }
      { const char* M[] = {"AUTO", "A/C", "SYNC"}; for (int i = 0; i < 3; i++) { const float x = -0.0450f + 0.0450f * float(i); k.rect(x - 0.0195f, 0.0140f, x + 0.0195f, 0.0290f, 0.0025f, i == 0 ? "#2a323b" : "#14191f"); k.text(M[i], x, 0.0215f, 0.0064f, i == 0 ? "#ffffff" : "#aab3bd", "center", i == 0); } }
      for (int i = 0; i < 7; i++) k.rect(-0.0520f + 0.0160f * float(i), -0.0060f, -0.0400f + 0.0160f * float(i), -0.0010f + 0.0012f * float(i), 0.0008f, i < 3 ? "#e9edf2" : "#232a31");   // (the fan)
      k.frame(-0.0665f, -0.0840f, 0.0665f, -0.0180f, 0.0040f, 0.0004f, "#2c343c"); k.text("Haptic", 0, -0.0510f, 0.0052f, "#39424b");
      put(L.s[3], box(-0.0715f, -0.0915f, 0.0715f, 0.0915f, 0.0060f), k);
      Face o(-0.0260f, -0.0260f, 0.0260f, 0.0260f, 9000, fonts);
      o.bg("#0b0c0e", "#07080a"); o.arc({0, 0}, 0.0238f, 0, 6.2832f, 0.0004f, "#6d757e");
      for (int i = 0; i < 60; i++) { const float t = 6 * D * float(i); const vec2 p = pol({0, 0}, 0.0232f, t), q = pol({0, 0}, i % 5 ? 0.0220f : 0.0198f, t); o.line(p.x, p.y, q.x, q.y, i % 5 ? 0.0002f : 0.0006f, i % 5 ? "#8d959d" : "#ffffff"); }
      o.text("12", 0, 0.0158f, 0.0052f, "#ffffff", "center", true); o.text("3", 0.0163f, 0, 0.0052f, "#ffffff", "center", true); o.text("6", 0, -0.0158f, 0.0052f, "#ffffff", "center", true); o.text("9", -0.0163f, 0, 0.0052f, "#ffffff", "center", true);
      o.text("SPORT CHRONO", 0, 0.0085f, 0.0026f, "#c6cdd4");
      put(L.s[4], ringOf({0, 0}, 0.0252f), o, 0.0008f, true);
      L.ambient = {0.40f, 0.66f, 1.0f};
      if (assets) ownInside(L, "car_porsche_taycan", *assets);
      break;
    }
    case H125: {   // (from photographs of an H125's panel: round gauges in two rows of three, the caution panel, two small engine screens, the GPS)
      theme({"#f4f6f7", "#9aa3ad", "#4a525a", "#2f86d6", "#7b4a22", "#ff3527", "#46d160", "#ffb224", "#0a0b0d", "#6f7a86", "#dfe6ec", "#41505f"});
      const vec3 n(0, 0.2079f, -0.9781f), front(0, 0, -1);
      const vec3 at6[6] = {{-0.28f, 0.8400f, 0.7259f}, {-0.37f, 0.8400f, 0.7259f}, {-0.46f, 0.8400f, 0.7259f},   // (airspeed on the left, height on the right)
                           {-0.46f, 0.7450f, 0.7057f}, {-0.37f, 0.7450f, 0.7057f}, {-0.28f, 0.7450f, 0.7057f}};
      for (int i = 0; i < 6; i++) L.s[Asi + i] = screen(at6[i], n);
      for (int i = 0; i < 5; i++) L.s[Aux0 + i] = screen({-0.253f - 0.049f * float(i), 0.9094f, 0.7406f}, n);
      L.s[Clock] = screen({-0.55f, 0.7695f, 0.7109f}, n); L.s[Compass] = screen({0, 1.2449f, 0.5413f}, front); L.s[Gps] = screen({0.06f, 0.8000f, 0.7156f}, n);
      L.s[VemdT] = screen({-0.13f, 0.8217f, 0.7202f}, n); L.s[VemdB] = screen({-0.13f, 0.7317f, 0.7011f}, n); L.s[Warn] = screen({-0.13f, 0.9150f, 0.7401f}, n);
      const char* ink = "#f3f5f6"; const char* fine = "#aab2ba"; const char* red = "#ff3527";
      auto dial = [&](Face& f, float r) { f.bg("#0c0d0f", "#08090a"); f.disc({0, 0}, r, "#0b0c0e"); f.arc({0, 0}, r * 0.985f, 0, 6.283f, r * 0.02f, "#25282c"); };
      auto done = [&](int i, Face& f, float r) { put(L.s[i], ringOf({0, 0}, r), f, 0.0009f, true); };
      {
        Face f(-0.040f, -0.040f, 0.040f, 0.040f, 5200, fonts); dial(f, 0.0392f);
        f.arc({0, 0}, 0.0372f, (-150 + 300 * 0.2f) * D, (-150 + 300 * 155.f / 200) * D, 0.0017f, "#2fa84a");
        f.scale({0, 0}, 0.0362f, -150 * D, 150 * D, 0, 200, 20, 10, 1e9f, 0.0262f, 0.0070f, ink, fine, red);
        { const float t = (-150 + 300 * 155.f / 200) * D; const vec2 p = pol({0, 0}, 0.0382f, t), q = pol({0, 0}, 0.0310f, t); f.line(p.x, p.y, q.x, q.y, 0.0011f, red); }
        f.text("KNOTS", 0, 0.0128f, 0.0050f, ink); f.text("AIRSPEED", 0, -0.0135f, 0.0044f, fine); done(Asi, f, 0.0392f);
      }
      {
        Face f(-0.040f, -0.040f, 0.040f, 0.040f, 5200, fonts); dial(f, 0.0392f);
        for (int t : {-60, -45, -30, -20, -10, 0, 10, 20, 30, 45, 60}) { const vec2 p = pol({0, 0}, 0.0380f, float(t) * D), q = pol({0, 0}, t % 30 ? 0.0348f : 0.0330f, float(t) * D); f.line(p.x, p.y, q.x, q.y, t % 30 ? 0.0006f : 0.0011f, ink); }
        done(Horizon, f, 0.0392f);
      }
      {
        Face f(-0.040f, -0.040f, 0.040f, 0.040f, 5200, fonts); dial(f, 0.0392f);
        f.scale({0, 0}, 0.0374f, 0, 360 * D, 0, 9.8f, 1, 0.2f, 1e9f, 0.0278f, 0.0088f, ink, fine, red);
        f.text("ALT", 0, 0.0142f, 0.0052f, ink); f.text("100 FEET", 0, 0.0092f, 0.0036f, fine); f.rect(-0.0112f, -0.0172f, 0.0112f, -0.0084f, 0.0008f, "#000000"); f.frame(-0.0112f, -0.0172f, 0.0112f, -0.0084f, 0.0008f, 0.0004f, "#555c64"); done(Alti, f, 0.0392f);
      }
      {
        Face f(-0.040f, -0.040f, 0.040f, 0.040f, 5200, fonts); dial(f, 0.0392f);
        for (int v = -60; v <= 60; v += 5) {
          const float t = (-90 + 168 * float(v) / 60) * D; const bool big = v % 20 == 0; const vec2 p = pol({0, 0}, 0.0374f, t), q = pol({0, 0}, big ? 0.0320f : 0.0346f, t); f.line(p.x, p.y, q.x, q.y, big ? 0.0009f : 0.0005f, big ? ink : fine);
          if (big && std::abs(v) < 60) { const vec2 m = pol({0, 0}, 0.0262f, t); f.text(std::to_string(std::abs(v) / 10), m.x, m.y, 0.0082f, ink, "center", true); }
        }
        f.text("6", 0.0270f, 0, 0.0082f, ink, "center", true); f.text("UP", -0.0125f, 0.0098f, 0.0042f, fine); f.text("DOWN", -0.0125f, -0.0098f, 0.0042f, fine); f.text("CLIMB", 0.0090f, 0.0072f, 0.0046f, ink); f.text("1000 FT/MIN", 0.0090f, -0.0075f, 0.0036f, fine); done(Vario, f, 0.0392f);
      }
      {
        Face f(-0.040f, -0.040f, 0.040f, 0.040f, 5200, fonts); dial(f, 0.0392f);
        for (int t = 0; t < 360; t += 45) { const vec2 p = pol({0, 0}, 0.0384f, float(t) * D), q = pol({0, 0}, 0.0350f, float(t) * D); f.line(p.x, p.y, q.x, q.y, t ? 0.0007f : 0.0016f, t ? fine : "#ffb224"); }
        done(Hsi, f, 0.0392f);
      }
      {
        Face f(-0.040f, -0.040f, 0.040f, 0.040f, 5200, fonts); dial(f, 0.0392f);
        auto tt = [&](float v) { return (-140 + 280 * v / 450) * D; };
        f.arc({0, 0}, 0.0372f, tt(375), tt(405), 0.0021f, "#2fa84a"); f.arc({0, 0}, 0.0372f, tt(320), tt(375), 0.0021f, "#e0a020");
        f.scale({0, 0}, 0.0362f, -140 * D, 140 * D, 0, 450, 50, 10, 1e9f, 0.0258f, 0.0062f, ink, fine, red);
        for (float v : {320.f, 430.f}) { const vec2 p = pol({0, 0}, 0.0383f, tt(v)), q = pol({0, 0}, 0.0318f, tt(v)); f.line(p.x, p.y, q.x, q.y, 0.0010f, red); }
        f.text("ROTOR", 0, 0.0115f, 0.0048f, ink); f.text("RPM", 0, -0.0130f, 0.0046f, fine); done(Rotor, f, 0.0392f);
      }
      const char* small[5] = {"FUEL", "OIL \xC2\xB0""C", "OIL BAR", "VOLT", "HYD"};
      for (int i = 0; i < 5; i++) {
        Face f(-0.0152f, -0.0152f, 0.0152f, 0.0152f, 7000, fonts); dial(f, 0.0148f);
        const vec2 m(0, -0.0022f);
        f.arc(m, 0.0118f, -100 * D, 100 * D, 0.0004f, fine); f.arc(m, 0.0125f, (i == 0 ? -72 : -45) * D, (i == 0 ? 100 : 62) * D, 0.0011f, "#2fa84a"); f.arc(m, 0.0125f, -100 * D, (i == 0 ? -84 : -72) * D, 0.0011f, red);
        for (int t = -100; t <= 100; t += 25) { const vec2 p = pol(m, 0.0118f, float(t) * D), q = pol(m, t % 50 ? 0.0104f : 0.0094f, float(t) * D); f.line(p.x, p.y, q.x, q.y, 0.0004f, ink); }
        f.text(small[i], 0, -0.0088f, 0.0040f, ink, "center", true); done(Aux0 + i, f, 0.0148f);
      }
      {
        Face f(-0.0275f, -0.0275f, 0.0275f, 0.0275f, 5600, fonts); dial(f, 0.0269f);
        for (int i = 0; i < 60; i++) { const float t = float(i) * 6 * D; const vec2 p = pol({0, 0}, 0.0250f, t), q = pol({0, 0}, i % 5 ? 0.0238f : 0.0222f, t); f.line(p.x, p.y, q.x, q.y, i % 5 ? 0.0003f : 0.0008f, i % 5 ? fine : ink); }
        for (int i = 1; i <= 12; i++) { const vec2 q = pol({0, 0}, 0.0182f, float(i) * 30 * D); f.text(std::to_string(i), q.x, q.y, 0.0056f, ink, "center", true); }
        done(Clock, f, 0.0269f);
      }
      { Face f(-0.020f, -0.020f, 0.020f, 0.020f, 5600, fonts); f.bg("#101214", "#070809"); f.rect(-0.0145f, -0.0110f, 0.0145f, 0.0110f, 0.0015f, "#17191c"); f.line(-0.0130f, -0.0072f, 0.0130f, -0.0072f, 0.0003f, fine); done(Compass, f, 0.0196f); }
      {
        Face f(-0.075f, -0.0475f, 0.075f, 0.0475f, 4200, fonts); f.bg("#0a1016", "#070b10"); f.rect(-0.0715f, -0.0420f, 0.0715f, 0.0300f, 0.0006f, "#101b22"); f.line(-0.0715f, 0.0313f, 0.0715f, 0.0313f, 0.0003f, "#33414d");
        put(L.s[Gps], box(-0.0738f, -0.0462f, 0.0738f, 0.0462f, 0.002f), f, 0.0009f);
      }
      {
        Face f(-0.0525f, -0.040f, 0.0525f, 0.040f, 5200, fonts); f.bg("#050607", "#030404");
        const vec2 M(-0.0180f, -0.0060f);
        f.arc(M, 0.0275f, -120 * D, 100 * D, 0.0011f, "#46d160"); f.arc(M, 0.0275f, 100 * D, 116 * D, 0.0011f, "#ffb224"); f.arc(M, 0.0275f, 116 * D, 122 * D, 0.0018f, red);
        for (int i = 0; i <= 10; i++) { const float t = (-120 + 24 * float(i)) * D; const vec2 p = pol(M, 0.0272f, t), q = pol(M, 0.0248f, t), w = pol(M, 0.0214f, t); f.line(p.x, p.y, q.x, q.y, 0.0005f, ink); if (i % 2 == 0) f.text(std::to_string(i), w.x, w.y, 0.0052f, ink); }
        f.text("FLI", 0.0310f, 0.0320f, 0.0056f, "#7fc4ff"); f.text("TRQ %", 0.0470f, 0.0262f, 0.0044f, fine, "right"); f.text("T4 \xC2\xB0""C", 0.0470f, 0.0082f, 0.0044f, fine, "right"); f.text("NG %", 0.0470f, -0.0098f, 0.0044f, fine, "right"); f.line(0.0175f, 0.0360f, 0.0175f, -0.0260f, 0.0003f, "#2c333a");
        put(L.s[VemdT], box(-0.0512f, -0.0386f, 0.0512f, 0.0386f, 0.0015f), f, 0.0009f);
        Face g(-0.0525f, -0.040f, 0.0525f, 0.040f, 5200, fonts); g.bg("#050607", "#030404");
        g.frame(-0.0445f, -0.0255f, -0.0325f, 0.0195f, 0.0004f, 0.0004f, ink); for (int i = 1; i < 4; i++) g.line(-0.0325f, -0.0255f + 0.01125f * float(i), -0.0300f, -0.0255f + 0.01125f * float(i), 0.0004f, ink);
        g.text("FUEL", -0.0385f, 0.0325f, 0.0050f, "#7fc4ff"); g.text("NR RPM", 0.0020f, 0.0190f, 0.0050f, fine, "left"); g.text("OAT", 0.0020f, 0.0060f, 0.0050f, fine, "left"); g.text("HEIGHT", 0.0020f, -0.0070f, 0.0050f, fine, "left"); g.text("TIME", 0.0020f, -0.0200f, 0.0050f, fine, "left"); g.text("VEHICLE", 0.0240f, 0.0325f, 0.0050f, "#7fc4ff"); g.line(-0.0080f, 0.0360f, -0.0080f, -0.0300f, 0.0003f, "#2c333a");
        put(L.s[VemdB], box(-0.0512f, -0.0386f, 0.0512f, 0.0386f, 0.0015f), g, 0.0009f);
      }
      {
        Face f(-0.055f, -0.030f, 0.055f, 0.030f, 5200, fonts); f.bg("#0d0e10", "#08090a");
        static const char* W[12] = {"GOV", "ENG P", "HYDR", "GENE", "MGB P", "MGB T", "BATT", "FUEL P", "FUEL", "PITOT", "DOORS", "HORN"};
        for (int i = 0; i < 12; i++) { const float a = -0.0345f + 0.0345f * float(i % 3), b = 0.0195f - 0.0130f * float(i / 3); f.rect(a - 0.0160f, b - 0.0055f, a + 0.0160f, b + 0.0055f, 0.0005f, "#141619"); f.text(W[i], a, b, 0.0068f, "#3b4046", "center", true); }
        put(L.s[Warn], box(-0.0540f, -0.0290f, 0.0540f, 0.0290f, 0.001f), f, 0.0009f, true);
      }
      for (int i = 0; i < 2; i++) {   // the doors' signs: written once
        const float q = i ? -1.f : 1.f; Screen e; e.o = vec3(0.7446f * q, 1.2798f, -0.062f); e.N = vec3(-0.9824f * q, -0.1867f, 0); e.R = vec3(0, 0, q); e.U = glm::normalize(vec3(-0.1867f * q, 0.9824f, 0)); L.s[ExitL + i] = e;
        Face f(-0.073f, -0.020f, 0.073f, 0.020f, 3600, fonts); f.bg("#0f7a3c", "#0c6a33"); f.frame(-0.0695f, -0.0168f, 0.0695f, 0.0168f, 0.002f, 0.0009f, "#eaf6ee"); f.text("EXIT", 0, 0, 0.0225f, "#ffffff", "center", true); put(e, box(-0.0722f, -0.0192f, 0.0722f, 0.0192f, 0.002f), f, 0.0008f, true);
      }
      L.ambient = {0.9f, 0.86f, 0.74f}; L.lampA = {-0.36, 1.05, 0.45}; L.lampB = {0.10, 1.05, 0.45};
      break;
    }
    default: {   // the GLS (from photographs of the real one): two 12.3 inch screens under one pane of black glass; behind the wheel two
      // round instruments of fine rays with the trip between them in blue, beside them the map with the search field and the climate
      L.s[0] = screen({0.2093f, 1.2108f, 0.8065f}, {0.007f, 0.108f, -0.994f});
      L.col[Accent] = hexColor("#6fb4ff"); L.col[Accent2] = hexColor("#ff3f78"); L.col[Line] = hexColor("#2c3a5c"); L.col[Main] = hexColor("#eef2ff"); L.col[Road] = hexColor("#7f90b8");
      Face f(-0.3485f, -0.0712f, 0.3520f, 0.0702f, 2850, fonts);
      f.bg("#030409", "#020206");
      f.glow(-0.1800f, -0.0050f, 0.0900f, "#1657e0", 0.85f); f.glow(-0.1800f, -0.0100f, 0.0460f, "#4a9bff", 0.55f);
      for (int k = 0; k < 2; k++) {
        const vec2 m(k ? -0.0950f : -0.2650f, -0.0010f);
        f.disc(m, 0.0580f, "#04060d"); f.glow(m.x, m.y, 0.0560f, "#16305f", 0.55f);
        for (int i = 0; i <= 172; i++) { const float t = (-129.f + 1.5f * float(i)) * D; const vec2 p = pol(m, 0.0545f, t), q = pol(m, i % 2 ? 0.0290f : 0.0225f, t); f.line(p.x, p.y, q.x, q.y, 0.00022f, i % 2 ? "#26344f" : "#3a4c70"); }
        f.disc(m, 0.0215f, "#04060d");
        f.arc(m, 0.0566f, -140 * D, 140 * D, 0.0011f, "#dfe5f2");
        if (k) { f.scale(m, 0.0552f, -128 * D, 128 * D, 0, 7, 1, 0.25f, 6.2f, 0.0418f, 0.0088f, "#ffffff", "#93a0bd", "#ff3a3a"); f.text("x1000/min", m.x, m.y + 0.0270f, 0.0050f, "#c9d2e6"); }
        else { f.scale(m, 0.0552f, -128 * D, 128 * D, 0, 260, 20, 5, 1e9f, 0.0418f, 0.0068f, "#ffffff", "#93a0bd", "#ff3a3a"); f.text("km/h", m.x, m.y + 0.0270f, 0.0050f, "#c9d2e6"); }
      }
      f.rect(-0.2080f, -0.0330f, -0.1520f, 0.0165f, 0.0050f, "#0c2f7c"); f.glow(-0.1800f, 0.0100f, 0.0300f, "#2f7cf0", 0.45f); f.frame(-0.2080f, -0.0330f, -0.1520f, 0.0165f, 0.0050f, 0.0006f, "#7fb0ff");
      f.text("From start", -0.1800f, 0.0105f, 0.0058f, "#dbe8ff"); f.line(-0.2040f, 0.0055f, -0.1560f, 0.0055f, 0.0003f, "#4a7fd6");
      f.rect(-0.0165f, -0.0712f, -0.0157f, 0.0702f, 0, "#000000");
      f.rect(0.0020f, -0.0480f, 0.3440f, 0.0470f, 0.0045f, "#0a1020");
      f.rect(0.1130f, 0.0510f, 0.2330f, 0.0660f, 0.0075f, "#141d33"); f.frame(0.1130f, 0.0510f, 0.2330f, 0.0660f, 0.0075f, 0.0004f, "#56688f");
      f.arc({0.1540f, 0.0592f}, 0.0024f, 0, 6.283f, 0.0006f, "#e8eefc"); f.line(0.1557f, 0.0575f, 0.1575f, 0.0557f, 0.0007f, "#e8eefc"); f.text("Search", 0.1760f, 0.0585f, 0.0078f, "#e8eefc");
      f.poly({{0.3270f, 0.0585f}, {0.3320f, 0.0628f}, {0.3370f, 0.0585f}}, 0.0009f, "#ffffff"); f.poly({{0.3285f, 0.0585f}, {0.3285f, 0.0540f}, {0.3355f, 0.0540f}, {0.3355f, 0.0585f}}, 0.0009f, "#ffffff");
      f.text("21.0\xC2\xB0", 0.0230f, -0.0590f, 0.0105f, "#ffffff"); f.text("21.0\xC2\xB0", 0.3230f, -0.0590f, 0.0105f, "#ffffff");
      for (int k = 0; k < 2; k++) { const float x = k ? 0.3060f : 0.0400f; f.poly({{x - 0.0022f, -0.0575f}, {x, -0.0548f}, {x + 0.0022f, -0.0575f}}, 0.0007f, "#ff6a5a"); f.poly({{x - 0.0022f, -0.0605f}, {x, -0.0632f}, {x + 0.0022f, -0.0605f}}, 0.0007f, "#6fb4ff"); }
      for (int i = 0; i < 4; i++) f.disc({0.1670f + 0.0040f * float(i), -0.0590f}, 0.0009f, i == 1 ? "#ff3f78" : "#5b6a8c");
      put(L.s[0], box(-0.3470f, -0.0702f, 0.3505f, 0.0692f, 0.0110f), f);
      L.ambient = {0.35f, 0.45f, 1.0f};
      break;
    }
  }
  L.panels = buildModel(dev, faces, "cockpit_faces");
  L.mid = L.s[0].o;
  if (vm) { L.steerC = vm->steerC; L.steerAxis = glm::normalize(vm->steerAxis); }
  L.eye = vm ? L.steerC + vec3(0, 0.27f, -0.6f) : vec3(-0.36f, 1.20f, 0);
  L.lampA = dvec3(L.s[0].o) + dvec3(0, -0.42, -0.12); L.lampB = dvec3(-double(L.s[0].o.x), double(L.s[0].o.y) - 0.42, double(L.s[0].o.z) - 0.12);
  return L;
}

// the hub's face under a badge `w` x `h` (half sizes) round (0, y): a smooth bowl through VehicleModel::steerHub, lifted until
// nothing of what is moulded there stands out of it
struct HubFace {
  float k[5] = {0.02f, 0, 0, 0, 0};
  HubFace(const VehicleModel& vm, float y, float w, float h) {
    if (vm.steerHub.size() != 17 * 17) return;
    double A[5][6] = {};
    auto each = [&](auto&& f) {
      for (int j = 0; j < 17; j++) for (int i = 0; i < 17; i++) {
        const double px = (i - 8) * 0.045 / 8, py = (j - 8) * 0.045 / 8, z = vm.steerHub[size_t(j * 17 + i)];
        if (z > 0 && std::fabs(px) <= w && std::fabs(py - y) <= h) f(px, py, z);
      }
    };
    int n = 0;
    each([&](double px, double py, double z) { const double b[5] = {1, px, py, px * px, py * py}; for (int r = 0; r < 5; r++) { for (int c = 0; c < 5; c++) A[r][c] += b[r] * b[c]; A[r][5] += b[r] * z; } n++; });
    if (n < 12) return;
    for (int c = 0; c < 5; c++) {   // (least squares, by elimination)
      int p = c;
      for (int r = c + 1; r < 5; r++) if (std::fabs(A[r][c]) > std::fabs(A[p][c])) p = r;
      std::swap(A[c], A[p]);
      if (std::fabs(A[c][c]) < 1e-18) return;
      for (int r = 0; r < 5; r++) if (r != c) { const double q = A[r][c] / A[c][c]; for (int e = c; e < 6; e++) A[r][e] -= q * A[c][e]; }
    }
    for (int c = 0; c < 5; c++) k[c] = float(A[c][5] / A[c][c]);
    double up = 0;
    each([&](double px, double py, double z) { up = std::max(up, z - double(at(float(px), float(py)))); });
    k[0] += float(up);
  }
  float at(float x, float y) const { return k[0] + k[1] * x + k[2] * y + k[3] * x * x + k[4] * y * y; }
};

// the RS 6's four rings in polished metal on the hub (its own badge is black on black there: it could not be read),
// each exactly on the ring moulded into the hub (Jan 1 2027, the user: "the audi logo here is not aligned": they had been
// set by eye from the driver's place, two centimetres too low and half inside it); they turn with the wheel
void Cockpit::rings(Look& L, const VehicleModel& vm, gfx::Device& dev) const {
  const vec3 n = -glm::normalize(vm.steerAxis), a = vec3(-1, 0, 0);
  vec3 u = glm::cross(n, a);
  if (u.y < 0) u = -u;
  constexpr float RING_R = 0.0092f, RING_STEP = 0.01313f, RING_Y = -0.0028f;
  const HubFace face(vm, RING_Y, 0.033f, 0.014f);
  Geo g;
  for (int k = 0; k < 4; k++) {
    Geo t = torusArcGeo(RING_R, 0.00125f, 14, 72, float(TAU));
    const float x0 = (float(k) - 1.5f) * RING_STEP - 0.0003f;
    for (vec3& p : t.pos) { const float x = p.x + x0, y = p.y + RING_Y; p = a * x + u * y + n * (face.at(x, y) + p.z * 0.8f); }
    for (vec3& q : t.nor) q = glm::normalize(a * q.x + u * q.y + n * q.z);
    t.col.assign(t.pos.size(), vec3(1));
    g.append(t);
  }
  Material m;
  m.baseColor = vec4(0.80f, 0.81f, 0.83f, 1); m.metallic = 1; m.roughness = 0.2f; m.shading = 7; m.doubleSided = true;
  L.wheelTrim = buildModel(dev, {{g, m}}, "cockpit_rings");
}

// the Model 3's bare dash: the air slot under the suede with its two vanes, the seam above it, a satin edge on the
// wood, and the knurled scroll wheels in the steering wheel's spokes
void Cockpit::tesla(Look& L, gfx::Device& dev) const {
  enum { Black, Satin, Thread, Rubber, KINDS };
  MeshKit kit(KINDS);
  constexpr int N = 72;
  constexpr float W = 0.705f;
  // a strip swept across the dash: its cross section (y, z off the line T) closed round, smooth
  auto sweep = [&](int kind, const float (&T)[8], const std::vector<vec2>& sec, float inset, const vec3& col) {
    Geo g;
    const size_t m = sec.size();
    vec2 mid(0);
    for (const vec2& q : sec) mid += q / float(m);
    for (int i = 0; i <= N; i++) {
      const float x = -W + 2 * W * float(i) / N;
      for (size_t k = 0; k < m; k++) {
        const vec2 d = glm::normalize(sec[k] - mid);
        g.pos.push_back(vec3(x, sec[k].x, lerpT(T, x) + inset + sec[k].y)); g.nor.push_back(vec3(0, d.x, d.y)); g.uv.push_back(vec2(0)); g.col.push_back(vec3(1));
      }
    }
    for (int i = 0; i < N; i++) for (size_t k = 0; k < m; k++) {
      const uint32_t a = uint32_t(size_t(i) * m + k), b = uint32_t(size_t(i) * m + (k + 1) % m), c = a + uint32_t(m), e = b + uint32_t(m);
      for (uint32_t q : {a, b, e, a, e, c}) g.idx.push_back(q);
    }
    kit.add(kind, std::move(g), col);
  };
  auto oval = [](float y, float z, float ry, float rz, int n) { std::vector<vec2> p; for (int i = 0; i < n; i++) { const float t = float(TAU) * float(i) / float(n); p.push_back({y + std::cos(t) * ry, z + std::sin(t) * rz}); } return p; };
  sweep(Black, SEAM, oval(0.9062f, -0.0010f, 0.0052f, 0.0022f, 12), 0, vec3(0.004f));   // the slot's dark mouth
  sweep(Satin, SEAM, oval(0.9075f, -0.0095f, 0.0006f, 0.0070f, 10), 0, vec3(0.030f));   // its vanes
  sweep(Satin, SEAM, oval(0.9038f, -0.0095f, 0.0006f, 0.0070f, 10), 0, vec3(0.030f));
  sweep(Satin, WOOD, oval(0.8966f, -0.0022f, 0.0010f, 0.0012f, 10), 0, vec3(0.62f));    // the wood's satin edge
  // the seam: one short, slightly slanted stitch after another, sunk by half
  for (float x = -W + 0.01f; x < W - 0.01f; x += 0.0062f) {
    Geo s = cylinderGeo(0.00042f, 0.00042f, 0.0040f, 6);
    s.rotateZ(float(PI) / 2 - 0.16f);
    s.translate(x, 0.9235f, lerpT(SEAM, x) - 0.0006f);
    kit.add(Thread, std::move(s), vec3(0.34f, 0.33f, 0.31f));
  }
  std::vector<std::pair<Geo, Material>> parts;
  auto mat = [](float rough, float metal) { Material m; m.baseColor = vec4(1); m.vertexColor = true; m.roughness = rough; m.metallic = metal; m.shading = 7; m.doubleSided = true; return m; };
  parts.push_back({kit.merge(Black, false), mat(0.95f, 0)}); parts.push_back({kit.merge(Satin, false), mat(0.34f, 0.75f)}); parts.push_back({kit.merge(Thread, false), mat(0.85f, 0)});
  L.trim = buildModel(dev, parts, "cockpit_trim");

  // the scroll wheels: barrels with a fine knurl and rounded shoulders, in the wheel's own frame
  Geo w;
  constexpr int R = 60, H = 9;
  const vec3 n = glm::normalize(vec3(0, 0.4439f, -0.8961f)), a = vec3(-1, 0, 0), u = glm::cross(n, a) * (glm::cross(n, a).y < 0 ? -1.f : 1.f);
  for (float side : {-1.f, 1.f}) {
    const uint32_t base = uint32_t(w.pos.size());
    const vec3 c = a * (side * 0.118f) + u * 0.017f + n * 0.0262f;
    for (int j = 0; j <= H; j++) {
      const float t = float(j) / H * 2 - 1, r0 = 0.0072f * std::sqrt(std::max(0.f, 1 - std::pow(std::fabs(t), 6.f) * 0.35f));
      for (int i = 0; i <= R; i++) {
        const float q = float(TAU) * float(i) / R, k = r0 + (std::fabs(t) < 0.85f ? 0.00028f * std::cos(q * 20) : 0.f);
        const vec3 d = n * std::cos(q) + u * std::sin(q);
        w.pos.push_back(c + a * (t * 0.0056f) + d * k); w.nor.push_back(glm::normalize(d + a * (std::fabs(t) > 0.8f ? t * 0.7f : 0.f))); w.uv.push_back(vec2(0)); w.col.push_back(vec3(0.42f));
      }
    }
    for (int j = 0; j < H; j++) for (int i = 0; i < R; i++) { const uint32_t p = base + uint32_t(j * (R + 1) + i), q = p + uint32_t(R + 1); for (uint32_t e : {p, q + 1, p + 1, p, q, q + 1}) w.idx.push_back(e); }
  }
  L.wheelTrim = buildModel(dev, {{w, mat(0.32f, 0.85f)}}, "cockpit_scroll");
}

} // namespace sl
