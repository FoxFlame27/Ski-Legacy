#include "world/way_signs.h"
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
enum Icon { Train, Rack, Gondola, Square };
struct Arm { Icon to; double yaw; int minutes; };   // (yaw: where it points, atan2(x, z) in degrees)
struct Place { const char* name; double x, z; std::vector<Arm> arms; };
const std::vector<Place>& places() {
  static const std::vector<Place> P = {
      {"Dorfplatz", -13.0, -4.0, {{Train, -112, 3}, {Gondola, 153, 1}, {Rack, 13, 9}}},
      {"Westzeile", -24.8, -10.0, {{Train, -92, 3}, {Rack, 66, 10}, {Gondola, 180, 1}}},
      {"Bahnhofstiege", -12.2, -45.9, {{Train, -163, 3}, {Gondola, 117, 1}, {Square, 123, 1}}},
      {"Dorfstrasse", 7.5, 38.0, {{Train, -157, 4}, {Square, -157, 1}, {Gondola, -157, 2}, {Rack, 18, 8}}},
      {"Sonnenhang", -105.1, -28.9, {{Train, -146, 2}, {Square, 62, 1}, {Rack, 62, 10}}},
      {"Hangweg", -125.2, -55.4, {{Train, -159, 1}, {Square, 45, 2}, {Rack, 45, 11}}},
      {"Bahnhofweg", -152.2, -105.3, {{Train, -149, 1}, {Square, 45, 3}, {Rack, 45, 12}}},
      {"Bahnhof", -185.1, -136.9, {{Rack, 65, 12}, {Square, 65, 3}, {Gondola, 65, 4}}},
      {"Marktgasse", 25.6, -0.1, {{Train, -110, 4}, {Square, -103, 1}, {Rack, -74, 9}}},
      {"Adlerhornweg", 88.7, 16.9, {{Square, -83, 2}, {Train, -83, 5}, {Rack, -83, 10}}},
  };
  return P;
}
constexpr int W = 2048, H = 2048, BW = 1000, BH = 188, TH = 120;   // the sheet; an arm's and a place plate's lettering in it
constexpr float LEN = 1.16f, HIGH = LEN * BH / BW, THICK = 0.011f, TIP = 0.13f, POST = 0.030f, TALL = 2.86f;
const char *YELLOW = "#f3c300", *INK = "#15161a", *WHITE = "#f4f3ee";

void poly(Canvas2D& g, const std::vector<vec2>& p) { g.beginPath(); for (size_t i = 0; i < p.size(); i++) i ? g.lineTo(p[i].x, p[i].y) : g.moveTo(p[i].x, p[i].y); g.closePath(); g.fill(); }
// the little picture at the start of an arm, 120 px square
void icon(Canvas2D& g, Icon k, float x, float y) {
  g.fillStyle(INK);
  if (k == Train || k == Rack) {   // a train from the front, on its rails
    g.beginPath(); g.roundRect(x + 24, y + 4, 72, 88, 18); g.fill();
    g.fillStyle(YELLOW); g.beginPath(); g.roundRect(x + 34, y + 22, 52, 28, 6); g.fill();
    g.beginPath(); g.arc(x + 41, y + 74, 6.5f, 0, 2 * float(PI)); g.fill(); g.beginPath(); g.arc(x + 79, y + 74, 6.5f, 0, 2 * float(PI)); g.fill();
    g.fillStyle(INK); poly(g, {{x + 34, y + 94}, {x + 46, y + 94}, {x + 26, y + 118}, {x + 12, y + 118}}); poly(g, {{x + 74, y + 94}, {x + 86, y + 94}, {x + 108, y + 118}, {x + 94, y + 118}});
    g.fillRect(x + 30, y + 102, 60, 7);
  } else if (k == Gondola) {   // a cabin on its rope
    poly(g, {{x + 2, y + 24}, {x + 118, y + 4}, {x + 118, y + 11}, {x + 2, y + 31}});
    g.fillRect(x + 56, y + 14, 8, 30);
    g.beginPath(); g.roundRect(x + 22, y + 42, 76, 72, 15); g.fill();
    g.fillStyle(YELLOW); g.fillRect(x + 32, y + 54, 25, 28); g.fillRect(x + 63, y + 54, 25, 28);
  } else {   // the church and a roof
    poly(g, {{x + 34, y + 2}, {x + 52, y + 46}, {x + 52, y + 114}, {x + 16, y + 114}, {x + 16, y + 46}});
    poly(g, {{x + 58, y + 84}, {x + 86, y + 58}, {x + 116, y + 84}, {x + 116, y + 114}, {x + 58, y + 114}});
    g.fillStyle(YELLOW); g.fillRect(x + 28, y + 58, 12, 18); g.fillRect(x + 80, y + 90, 14, 24);
  }
}
void letter(Canvas2D& g, float x, float y, const Arm& a) {
  static const char* NAME[4][2] = {{"Bahnhof", "Train station"}, {"Wolkenspitzbahn", "Mountain train"}, {"Gondelbahn", "Gondola"}, {"Dorfplatz", "Village square"}};
  g.fillStyle(YELLOW); g.fillRect(x, y, BW, BH);
  icon(g, a.to, x + 34, y + 34);
  g.fillStyle(INK); g.textBaseline("alphabetic"); g.textAlign("left");
  float s = 92; do { g.font("700 " + std::to_string(int(s)) + "px Barlow"); s -= 3; } while (g.measureText(NAME[a.to][0]) > 570 && s > 40);
  g.fillText(NAME[a.to][0], x + 184, y + 100);
  g.font("500 50px Barlow"); g.fillText(NAME[a.to][1], x + 186, y + 160);
  g.textAlign("right"); g.font("700 84px Barlow"); g.fillText(std::to_string(a.minutes), x + BW - 122, y + 116);
  g.font("600 50px Barlow"); g.fillText("min", x + BW - 30, y + 116);
}
gfx::Texture upload(gfx::Device& dev, Canvas2D& g) {
  const auto& px = g.pixels();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d;
  d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = gfx::Wrap::Clamp; d.anisotropy = 8;
  return dev.createTexture(d, f.data());
}
void tri(Geo& g, const std::array<vec3, 3>& p, const std::array<vec2, 3>& t, const vec3& col) {
  const uint32_t o = uint32_t(g.pos.size());
  const vec3 n = glm::normalize(glm::cross(p[1] - p[0], p[2] - p[0]));
  for (size_t i = 0; i < 3; i++) { g.pos.push_back(p[i]); g.nor.push_back(n); g.uv.push_back(t[i]); g.col.push_back(col); g.idx.push_back(o + uint32_t(i)); }
}
void quad(Geo& g, const std::array<vec3, 4>& p, const std::array<vec2, 4>& t, const vec3& col) { tri(g, {p[0], p[1], p[2]}, {t[0], t[1], t[2]}, col); tri(g, {p[0], p[2], p[3]}, {t[0], t[2], t[3]}, col); }
vec2 uv(float x, float y) { return {x / W, 1 - y / H}; }
void add(Geo& g, Geo q, const vec3& col) { q.col.assign(q.pos.size(), col); if (q.uv.size() != q.pos.size()) q.uv.assign(q.pos.size(), vec2(0)); g.append(q); }
// a soft ridge of snow along the top of something: from a to b, w wide, h high, thinning out at both ends
void snow(Geo& g, const vec3& a, const vec3& b, float w, float h, int seed) {
  const vec3 d = glm::normalize(b - a), s = glm::normalize(glm::cross(vec3(0, 1, 0), d));
  constexpr int N = 12, M = 7;
  Geo q;
  for (int i = 0; i <= N; i++) {
    const float k = float(i) / N, e = std::sqrt(std::max(0.f, 1 - std::pow(std::fabs(2 * k - 1), 6.f))), wave = 0.86f + 0.14f * std::sin(float(seed) * 1.7f + k * 9.f);
    for (int j = 0; j < M; j++) {
      const float t = float(PI) * float(j) / (M - 1);
      q.pos.push_back(glm::mix(a, b, k) + s * (std::cos(t) * w * 0.5f * (0.35f + 0.65f * e)) + vec3(0, std::pow(std::sin(t), 0.8f) * h * e * wave - 0.003f, 0));
      q.nor.push_back(vec3(0, 1, 0)); q.uv.push_back(vec2(0)); q.col.push_back(vec3(1));
    }
  }
  for (int i = 0; i < N; i++) for (int j = 0; j + 1 < M; j++) { const uint32_t o = uint32_t(i * M + j); for (uint32_t v : {o, o + 1, o + uint32_t(M), o + 1, o + uint32_t(M) + 1, o + uint32_t(M)}) q.idx.push_back(v); }
  q.smoothNormals();
  for (vec3& n : q.nor) if (n.y < 0) n = -n;
  add(g, q, vec3(0.93f, 0.95f, 0.98f));
}
} // namespace

void WaySigns::init(gfx::Device& dev, const FontSet& fonts, const std::function<double(double, double)>& ground) {
  // ---- one sheet with every arm and every place's plate
  Canvas2D g(W, H, &fonts);
  g.fillStyle(YELLOW); g.fillRect(0, 0, W, H);
  // (what is the same everywhere is lettered once)
  std::vector<std::pair<Icon, int>> done;
  auto cell = [&](const Arm& a) {
    size_t i = 0; while (i < done.size() && done[i] != std::pair<Icon, int>(a.to, a.minutes)) i++;
    const vec2 at(float(i % 2) * 1012 + 6, float(i / 2) * 194 + 3);
    if (i == done.size()) { done.push_back({a.to, a.minutes}); letter(g, at.x, at.y, a); }
    return at;
  };
  for (const Place& p : places()) for (const Arm& a : p.arms) cell(a);
  const float plates = float((done.size() + 1) / 2) * 194 + 8;
  auto plate = [&](size_t i) { return vec2(float(i % 4) * 508 + 6, plates + float(i / 4) * (TH + 6)); };
  for (size_t i = 0; i < places().size(); i++) {
    const vec2 at = plate(i);
    g.fillStyle(WHITE); g.fillRect(at.x, at.y, 496, TH);
    g.fillStyle(INK); g.textAlign("center"); g.textBaseline("middle");
    float s = 76; do { g.font("600 " + std::to_string(int(s)) + "px Barlow"); s -= 3; } while (g.measureText(places()[i].name) > 440 && s > 30);
    g.fillText(places()[i].name, at.x + 248, at.y + TH * 0.53f);
  }
  const gfx::Texture tex = upload(dev, g);
  Material face; face.baseColor = vec4(1); face.vertexColor = true; face.roughness = 0.86f; face.metallic = 0; face.baseTex = tex; face.shading = 7;
  face.emissiveTex = tex; face.emissive = vec3(1); face.emissiveNight = vec2(0.03f, 0.30f);   // (their foil throws the lamps' light back)
  Material steel; steel.baseColor = vec4(1); steel.vertexColor = true; steel.roughness = 0.44f; steel.metallic = 0.75f; steel.shading = 7;
  Material white; white.baseColor = vec4(1); white.vertexColor = true; white.roughness = 0.92f; white.metallic = 0; white.shading = 7;

  const vec3 zinc = hexColor("#8f969c"), dark = hexColor("#6d747a"), one(1);
  for (size_t i = 0; i < places().size(); i++) {
    const Place& p = places()[i];
    Geo f, m, s;
    // the post: a steel tube in a collar on the ground, its cap
    add(m, cylinderGeo(POST, POST, TALL + 0.5f, 20).translate(0, TALL / 2 - 0.25f, 0), zinc);
    add(m, cylinderGeo(0.05f, 0.085f, 0.10f, 20).translate(0, 0.03f, 0), dark);
    add(m, cylinderGeo(0.012f, POST * 1.08f, 0.03f, 20).translate(0, TALL + 0.012f, 0), dark);
    snow(s, {-0.034f, TALL + 0.012f, 0}, {0.034f, TALL + 0.012f, 0}, 0.075f, 0.045f, int(i));
    // the place's name, white, on both sides
    float y = TALL - 0.13f;
    {
      const float hw = 0.235f, hh = hw * TH / 496.f, z = POST + 0.008f, a = float(p.arms[0].yaw * PI / 180);
      const vec3 d(std::sin(a), 0, std::cos(a)), n = glm::normalize(glm::cross(vec3(0, 1, 0), d));
      const vec2 at = plate(i);
      for (float k : {1.f, -1.f}) {
        const vec3 c = n * (z * k) + vec3(0, y, 0), r = glm::cross(vec3(0, 1, 0), n * k) * hw, u(0, hh, 0);
        quad(f, {c - r - u, c + r - u, c + r + u, c - r + u}, {uv(at.x + 2, at.y + TH - 2), uv(at.x + 494, at.y + TH - 2), uv(at.x + 494, at.y + 2), uv(at.x + 2, at.y + 2)}, one);
        const vec3 e = n * (0.006f * k);
        const vec3 q = c - e;
        for (const vec3& w : {r, -r}) { const vec3 side = glm::normalize(w); std::array<vec3, 4> v = {q + w - u, c + w - u, c + w + u, q + w + u}; if (glm::dot(glm::cross(v[1] - v[0], v[2] - v[0]), side) < 0) std::swap(v[1], v[3]); quad(m, v, {}, zinc); }
      }
      const vec3 t(0, hh, 0);
      snow(s, d * -hw + vec3(0, y, 0) + t, d * hw + vec3(0, y, 0) + t, 2 * z + 0.012f, 0.026f, int(i) + 5);
    }
    y -= 0.255f;
    // the arms, the station's on top: a plate with a point, lettered on both sides, clamped to the post
    for (const Arm& arm : p.arms) {
      const float a = float(arm.yaw * PI / 180), h = HIGH / 2, x0 = -0.055f, x1 = x0 + LEN;
      const vec3 d(std::sin(a), 0, std::cos(a)), n = glm::normalize(glm::cross(vec3(0, 1, 0), d)), up(0, 1, 0), o = vec3(0, y, 0) + n * (POST + THICK + 0.004f);
      const vec2 at = cell(arm);
      const vec2 L0 = uv(at.x + 1, at.y + BH - 1), L1 = uv(at.x + BW - 1, at.y + BH - 1), U1 = uv(at.x + BW - 1, at.y + 1), U0 = uv(at.x + 1, at.y + 1), Y = uv(at.x + 6, at.y + 6);
      auto P = [&](float x, float v, float side) { return o + d * x + up * v + n * (THICK * side); };
      for (float k : {1.f, -1.f}) {
        // (seen from its side the arm points right on one face and left on the other; the words run left to right on both)
        const bool right = glm::dot(glm::cross(up, n * k), d) > 0;
        const float a0 = right ? x0 : x1, a1 = right ? x1 : x0;
        quad(f, {P(a0, -h, k), P(a1, -h, k), P(a1, h, k), P(a0, h, k)}, {L0, L1, U1, U0}, one);
        std::array<vec3, 3> t = {P(x1, -h, k), P(x1 + TIP, 0, k), P(x1, h, k)};
        if (glm::dot(glm::cross(t[1] - t[0], t[2] - t[0]), n * k) < 0) std::swap(t[0], t[2]);
        tri(f, t, {Y, Y, Y}, one);
      }
      // (its edge all round)
      const vec2 R[5] = {{x0, -h}, {x1, -h}, {x1 + TIP, 0}, {x1, h}, {x0, h}};
      for (int e = 0; e < 5; e++) {
        const vec2 b0 = R[e], b1 = R[(e + 1) % 5];
        std::array<vec3, 4> v = {P(b0.x, b0.y, -1), P(b0.x, b0.y, 1), P(b1.x, b1.y, 1), P(b1.x, b1.y, -1)};
        const vec3 mid = (v[0] + v[2]) * 0.5f - (o + d * ((x0 + x1) / 2));
        if (glm::dot(glm::cross(v[1] - v[0], v[2] - v[0]), mid) < 0) std::swap(v[1], v[3]);
        quad(f, v, {Y, Y, Y, Y}, vec3(0.82f));
      }
      for (float v : {-h * 0.55f, h * 0.55f}) add(m, cylinderGeo(POST * 1.22f, POST * 1.22f, 0.022f, 20).translate(0, y + v, 0), dark);
      snow(s, P(x0 + 0.01f, h, 0), P(x1 - 0.01f, h, 0), THICK * 2 + 0.022f, 0.030f, int(i) * 3 + int(arm.to));
      y -= HIGH + 0.035f;
    }
    // a little of the snow the plough left around its foot
    { Geo q = cylinderGeo(0.06f, 0.30f, 0.07f, 18); add(s, q.translate(0, 0.015f, 0), vec3(0.93f, 0.95f, 0.98f)); }
    Post q;
    q.at = dvec3(p.x, ground(p.x, p.z), p.z);
    q.model = buildModel(dev, {{f, face}, {m, steel}, {s, white}}, "signpost");
    posts_.push_back(std::move(q));
  }
  SL_INFO("village signposts: %zu, %zu different arms", posts_.size(), done.size());
}

void WaySigns::submit(Renderer& r, const dvec3& cam) const {
  for (const Post& p : posts_) {
    if (glm::length(p.at - cam) > 190 || !r.visible(p.at - dvec3(1.2, 0.2, 1.2), p.at + dvec3(1.2, 3.1, 1.2))) continue;
    r.submitModel(*p.model, p.at, mat4(1), nullptr, true, 0, true);
  }
}

void WaySigns::addColliders(std::vector<Collider>& out) const {
  for (const Post& p : posts_) { Collider c; c.x = p.at.x; c.z = p.at.z; c.r = 0.10; c.top = p.at.y + TALL; out.push_back(c); }
}

} // namespace sl
