#include "world/change_signs.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "gfx/gfx.h"
#include "world/scenery.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace sl {
namespace {
// where each stands, which way its face looks (atan2(x, z)), where you are put when you come across to it, and what it says
struct Site { double x, z, yaw; dvec3 come; bool right; const char *train, *what, *to, *walk; bool rack; };
// (the Express stops with a door anywhere along its platform: a board at either end of the platform's roof)
constexpr int N_SITE = 3;
const Site SITE[N_SITE] = {
    {-170.4, -152.3, PI, {-173.5, -154.7, PI}, false, "Wolkenspitzbahn", "Bergbahn \xC2\xB7 Mountain train", "Wolkensee  \xC2\xB7  Adlerwald  \xC2\xB7  Wolkenplatt", "12 min", true},
    {-214.6, -152.3, PI, {-211.5, -154.7, PI}, false, "Wolkenspitzbahn", "Bergbahn \xC2\xB7 Mountain train", "Wolkensee  \xC2\xB7  Adlerwald  \xC2\xB7  Wolkenplatt", "12 min", true},
    {275.9, 131.5, 0.62, {279.6, 131.9, 0.62}, false, "Legacy Express", "Fernzug \xC2\xB7 Train to the races", "Black Forest  \xC2\xB7  Ice Canyon  \xC2\xB7  Glacier", "12 min", false},
};
constexpr int W = 1536, H = 4096, PH = 1024;   // the sheet: both sides of a board each, one over the other
constexpr float WIDE = 1.74f, HIGH = WIDE * PH / W, THICK = 0.035f, FOOT = 1.02f, POST = 0.032f;
const char *BLUE = "#14418b", *PALE = "#f6f7f4", *YELLOW = "#f3c300", *INK = "#15161a";

void poly(Canvas2D& g, const std::vector<vec2>& p) { g.beginPath(); for (size_t i = 0; i < p.size(); i++) i ? g.lineTo(p[i].x, p[i].y) : g.moveTo(p[i].x, p[i].y); g.closePath(); g.fill(); }
void fit(Canvas2D& g, const std::string& s, float x, float y, int size, float wide, const char* weight) {
  do { g.font(std::string(weight) + " " + std::to_string(size) + "px Barlow"); size -= 3; } while (g.measureText(s) > wide && size > 24);
  g.fillText(s, x, y);
}
// a train from the front; the mountain train on its slope, with the toothed rack under it
void train(Canvas2D& g, float x, float y, float s, bool rack) {
  auto P = [&](float a, float b) { return vec2(x + a * s, y + b * s); };
  g.fillStyle(PALE); { const vec2 a = P(20, 0); g.beginPath(); g.roundRect(a.x, a.y, 80 * s, 92 * s, 18 * s); g.fill(); }
  g.fillStyle(BLUE); { const vec2 a = P(31, 19); g.beginPath(); g.roundRect(a.x, a.y, 58 * s, 32 * s, 6 * s); g.fill(); }
  for (float k : {39.f, 81.f}) { const vec2 a = P(k, 73); g.beginPath(); g.arc(a.x, a.y, 7 * s, 0, 2 * float(PI)); g.fill(); }
  g.fillStyle(PALE);
  poly(g, {P(34, 96), P(46, 96), P(26, 124), P(10, 124)}); poly(g, {P(74, 96), P(86, 96), P(110, 124), P(94, 124)});
  if (rack) for (int i = 0; i < 3; i++) { const vec2 a = P(54, 97 + float(i) * 9.5f); g.fillRect(a.x, a.y, 12 * s, 5.5f * s); }
  else { const vec2 a = P(26, 105); g.fillRect(a.x, a.y, 68 * s, 7 * s); }
}
void arrow(Canvas2D& g, float x, float y, float s, bool right) {
  const float k = right ? 1.f : -1.f;
  auto P = [&](float a, float b) { return vec2(x + a * s * k, y + b * s); };
  poly(g, {P(-60, -12), P(14, -12), P(14, -44), P(66, 0), P(14, 44), P(14, 12), P(-60, 12)});
}
void letter(Canvas2D& g, float y0, const Site& s) {
  g.fillStyle(BLUE); g.fillRect(0, y0, W, PH);
  g.fillStyle(YELLOW); g.fillRect(0, y0, W, 176);
  g.textBaseline("middle"); g.textAlign("left"); g.fillStyle(INK);
  g.font("700 108px Barlow"); g.fillText("Umsteigen", 64, y0 + 94);
  const float a = g.measureText("Umsteigen");
  g.font("500 72px Barlow"); g.fillText("Change here", 64 + a + 44, y0 + 100);
  train(g, 66, y0 + 262, 2.35f, s.rack);
  g.fillStyle(PALE);
  fit(g, s.train, 408, y0 + 332, 158, W - 408 - 62, "700");
  g.font("500 76px Barlow"); g.fillText(s.what, 412, y0 + 464);
  g.fillStyle("#bcd0f0"); fit(g, s.to, 412, y0 + 560, 62, W - 412 - 62, "500");
  g.fillStyle("#3c66ab"); g.fillRect(64, y0 + 664, W - 128, 5);
  g.fillStyle(PALE);
  arrow(g, s.right ? float(W) - 170 : 170.f, y0 + 838, 1.75f, s.right);
  // a walker, and how long
  const float px = s.right ? 64.f : 372.f;
  g.beginPath(); g.arc(px + 62, y0 + 738, 21, 0, 2 * float(PI)); g.fill();
  g.strokeStyle(PALE); g.lineWidth(25); g.lineCap("round");
  auto line = [&](const std::vector<vec2>& p) { g.beginPath(); for (size_t i = 0; i < p.size(); i++) i ? g.lineTo(px + p[i].x, y0 + p[i].y) : g.moveTo(px + p[i].x, y0 + p[i].y); g.stroke(); };
  line({{58, 782}, {52, 856}}); line({{52, 856}, {80, 896}, {84, 944}}); line({{52, 856}, {42, 904}, {14, 942}});
  g.lineWidth(16); line({{58, 786}, {88, 820}, {112, 826}}); line({{56, 786}, {24, 812}, {18, 844}});
  g.textAlign("left"); g.font("700 150px Barlow"); g.fillText(s.walk, px + 168, y0 + 850);
}
vec2 uv(float x, float y) { return {x / W, 1 - y / H}; }
void quad(Geo& g, const std::array<vec3, 4>& p, const std::array<vec2, 4>& t, const vec3& col) {
  const uint32_t o = uint32_t(g.pos.size());
  const vec3 n = glm::normalize(glm::cross(p[1] - p[0], p[2] - p[0]));
  for (size_t i = 0; i < 4; i++) { g.pos.push_back(p[i]); g.nor.push_back(n); g.uv.push_back(t[i]); g.col.push_back(col); }
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) g.idx.push_back(o + i);
}
void add(Geo& g, Geo q, const vec3& col) { q.col.assign(q.pos.size(), col); if (q.uv.size() != q.pos.size()) q.uv.assign(q.pos.size(), vec2(0)); g.append(q); }
// the snow along its top edge, thinning out at both ends
Geo cap(float half, float w, float h) {
  constexpr int N = 22, M = 9;
  Geo q;
  for (int i = 0; i <= N; i++) {
    const float k = float(i) / N, e = std::sqrt(std::max(0.f, 1 - std::pow(std::fabs(2 * k - 1), 8.f))), wave = 0.84f + 0.10f * std::sin(k * 11.f + 0.7f) + 0.06f * std::sin(k * 27.f);
    for (int j = 0; j < M; j++) {
      const float t = float(PI) * float(j) / (M - 1);
      q.pos.push_back({(k * 2 - 1) * half, std::pow(std::sin(t), 0.75f) * h * e * wave - 0.004f, std::cos(t) * w * 0.5f * (0.4f + 0.6f * e)});
      q.nor.push_back(vec3(0, 1, 0)); q.uv.push_back(vec2(0));
    }
  }
  for (int i = 0; i < N; i++) for (int j = 0; j + 1 < M; j++) { const uint32_t o = uint32_t(i * M + j); for (uint32_t v : {o, o + 1, o + uint32_t(M), o + 1, o + uint32_t(M) + 1, o + uint32_t(M)}) q.idx.push_back(v); }
  q.smoothNormals();
  for (vec3& n : q.nor) if (n.y < 0) n = -n;
  return q;
}
} // namespace

void ChangeSigns::init(gfx::Device& dev, const FontSet& fonts, const std::function<double(double, double)>& ground) {
  Canvas2D g(W, H, &fonts);
  for (int i = 0; i < 2; i++) {
    Site s = SITE[i * 2];
    letter(g, float(2 * i * PH), s);
    s.right = !s.right;   // (its other side: the same way is the other hand there)
    letter(g, float((2 * i + 1) * PH), s);
  }
  const auto& px = g.pixels();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d; d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = gfx::Wrap::Clamp; d.anisotropy = 8;
  const gfx::Texture tex = dev.createTexture(d, f.data());
  Material face; face.baseColor = vec4(1); face.vertexColor = true; face.roughness = 0.62f; face.metallic = 0; face.baseTex = tex; face.shading = 7;
  face.emissiveTex = tex; face.emissive = vec3(1); face.emissiveNight = vec2(0.04f, 0.85f);   // (lit from inside at night, as the stations' own boards)
  Material steel; steel.baseColor = vec4(1); steel.vertexColor = true; steel.roughness = 0.42f; steel.metallic = 0.75f; steel.shading = 7;
  Material white; white.baseColor = vec4(1); white.vertexColor = true; white.roughness = 0.92f; white.metallic = 0; white.shading = 7;
  const vec3 zinc = hexColor("#8f969c"), dark = hexColor("#565d64"), snowy(0.93f, 0.95f, 0.98f);
  for (int i = 0; i < N_SITE; i++) {
    const Site& s = SITE[i];
    const int sheet = s.rack ? 0 : 2;
    Geo a, m, w;
    const float hw = WIDE / 2, y0 = FOOT, y1 = FOOT + HIGH, px0 = hw + 0.022f + POST, t = THICK;
    // the board, lettered on both sides: you come to it from the train and from the village; an aluminium frame round it
    const float v0 = float(sheet * PH) + 1, v1 = float((sheet + 1) * PH) - 1;
    quad(a, {vec3(-hw, y0, t), vec3(hw, y0, t), vec3(hw, y1, t), vec3(-hw, y1, t)}, {uv(1, v1), uv(W - 1, v1), uv(W - 1, v0), uv(1, v0)}, vec3(1));
    const float b0 = v0 + PH, b1 = v1 + PH;
    quad(a, {vec3(hw, y0, -t), vec3(-hw, y0, -t), vec3(-hw, y1, -t), vec3(hw, y1, -t)}, {uv(1, b1), uv(W - 1, b1), uv(W - 1, b0), uv(1, b0)}, vec3(1));
    const float fr = 0.022f, z = t + 0.010f;
    for (float y : {y0 - fr / 2, y1 + fr / 2}) add(m, boxGeo(WIDE + 2 * fr, fr, 2 * z).translate(0, y, 0), zinc);
    for (float x : {-hw - fr / 2, hw + fr / 2}) add(m, boxGeo(fr, HIGH, 2 * z).translate(x, (y0 + y1) / 2, 0), zinc);
    for (float x : {-px0, px0}) {   // the two posts at its ends, a foot plate each, the clamps
      add(m, cylinderGeo(POST, POST, y1 + 0.5f, 20).translate(x, (y1 - 0.5f) / 2 + 0.03f, 0), zinc);
      add(w, cylinderGeo(POST * 0.45f, POST * 1.05f, 0.032f, 20).translate(x, y1 + 0.044f, 0), snowy);
      add(m, cylinderGeo(0.05f, 0.09f, 0.10f, 20).translate(x, 0.03f, 0), dark);
      for (float y : {y0 + 0.16f, y1 - 0.16f}) add(m, boxGeo(2 * POST + 0.014f, 0.045f, 2 * POST + 0.014f).translate(x, y, 0), dark);
      Geo q = cylinderGeo(0.07f, 0.34f, 0.08f, 20); add(w, q.translate(x, 0.015f, 0), snowy);
    }
    add(w, cap(hw + 0.012f, 2 * z + 0.05f, 0.060f).translate(0, y1 + fr, 0), snowy);
    Board b; b.at = dvec3(s.x, ground(s.x, s.z), s.z); b.yaw = s.yaw;
    b.model = buildModel(dev, {{a, face}, {m, steel}, {w, white}}, "change board");
    boards_.push_back(std::move(b));
  }
  SL_INFO("change boards: %s at %.1f m, %s at %.1f m", SITE[0].train, boards_[0].at.y, SITE[2].train, boards_[2].at.y);
}

void ChangeSigns::submit(Renderer& r, const dvec3& cam) const {
  for (const Board& b : boards_)
    if (glm::length(b.at - cam) < 260 && r.visible(b.at - dvec3(1.2, 0.2, 1.2), b.at + dvec3(1.2, 2.6, 1.2))) r.submitModel(*b.model, b.at, glm::rotate(mat4(1), float(b.yaw), vec3(0, 1, 0)), nullptr, true, 0, true);
}

void ChangeSigns::addColliders(std::vector<Collider>& out) const {
  for (const Board& b : boards_)
    for (double k : {-0.6, 0.0, 0.6}) { Collider c; c.x = b.at.x + std::cos(b.yaw) * k; c.z = b.at.z - std::sin(b.yaw) * k; c.r = 0.30; c.top = b.at.y + FOOT + HIGH; out.push_back(c); }
}

int ChangeSigns::at(const dvec3& p) const {
  for (size_t i = 0; i < boards_.size(); i++) {
    const Board& b = boards_[i];
    const double dx = p.x - b.at.x, dz = p.z - b.at.z, out = dx * std::sin(b.yaw) + dz * std::cos(b.yaw), side = dx * std::cos(b.yaw) - dz * std::sin(b.yaw);
    if (std::fabs(out) > 0.2 && std::fabs(out) < 3.6 && std::fabs(side) < 1.7 && std::fabs(p.y - b.at.y) < 2) return int(i);
  }
  return -1;
}

const char* ChangeSigns::train(int i) const { return SITE[size_t(i) % N_SITE].train; }
dvec3 ChangeSigns::across(int i) const { return SITE[i == 2 ? 0 : 2].come; }

} // namespace sl
