// see ski_crossing.h
#include "world/ski_crossing.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "gfx/gfx.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace sl {
namespace {
constexpr int W = 1024, H = 768;   // the boards' sheet
vec2 uv(float x, float y) { return {x / W, 1 - y / H}; }
void add(Geo& g, Geo q, const vec3& col) { q.col.assign(q.pos.size(), col); if (q.uv.size() != q.pos.size()) q.uv.assign(q.pos.size(), vec2(0)); g.append(q); }
float dice(int i, int j) { const uint32_t h = (uint32_t(i) * 374761393u + uint32_t(j) * 668265263u) * 1274126177u; return float((h ^ (h >> 15)) & 0xffff) / 65535.f; }
void quad(Geo& g, const std::array<vec3, 4>& p, const std::array<vec2, 4>& t, const vec3& out, const vec3& col) {
  const uint32_t o = uint32_t(g.pos.size());
  const bool turn = glm::dot(glm::cross(p[1] - p[0], p[3] - p[0]), out) < 0;
  for (size_t i = 0; i < 4; i++) { g.pos.push_back(p[i]); g.nor.push_back(glm::normalize(out)); g.uv.push_back(t[i]); g.col.push_back(col); }
  for (uint32_t i : turn ? std::array<uint32_t, 6>{0, 2, 1, 0, 3, 2} : std::array<uint32_t, 6>{0, 1, 2, 0, 2, 3}) g.idx.push_back(o + i);
}
// a straight piece of timber or steel from a to b: w wide (along `side`), h high
void beam(Geo& g, const vec3& a, const vec3& b, const vec3& side, float w, float h, const vec3& c) {
  const vec3 e = glm::normalize(b - a), s = glm::normalize(side), u = glm::normalize(glm::cross(e, s)), p = s * (w / 2), q = u * (h / 2);
  const std::array<vec2, 4> z{};
  quad(g, {a - p + q, b - p + q, b + p + q, a + p + q}, z, u, c); quad(g, {a - p - q, b - p - q, b + p - q, a + p - q}, z, -u, c * 0.72f);
  quad(g, {a + p - q, b + p - q, b + p + q, a + p + q}, z, s, c * 0.88f); quad(g, {a - p - q, b - p - q, b - p + q, a - p + q}, z, -s, c * 0.88f);
  quad(g, {a - p - q, a + p - q, a + p + q, a - p + q}, z, -e, c * 0.8f); quad(g, {b - p - q, b + p - q, b + p + q, b - p + q}, z, e, c * 0.8f);
}
// a soft cap of snow, r x l across
void cap(Geo& g, const vec3& at, float x, float z, float h) {
  Geo q; constexpr int N = 8;
  for (int j = 0; j <= N; j++) for (int i = 0; i <= N; i++) {
    const float a = float(i) / N * 2 - 1, b = float(j) / N * 2 - 1, k = std::sqrt(std::max(0.f, 1 - std::pow(std::max(std::fabs(a), std::fabs(b)), 4.f)));
    q.pos.push_back(at + vec3(a * x, h * k, b * z)); q.nor.push_back(vec3(0, 1, 0)); q.uv.push_back(vec2(0));
  }
  for (uint32_t j = 0; j < N; j++) for (uint32_t i = 0; i < N; i++) { const uint32_t o = j * (N + 1) + i; for (uint32_t v : {o, o + N + 1, o + 1, o + 1, o + N + 1, o + N + 2}) q.idx.push_back(v); }
  q.smoothNormals();
  add(g, q, vec3(0.93f, 0.95f, 0.98f));
}
void sheet(Canvas2D& g) {
  const char *RED = "#c8161d", *INK = "#16171a", *WHITE = "#f5f4ef";
  g.fillStyle(WHITE); g.fillRect(0, 0, W, H);
  // the board (left 640 px): red edge, a train in the red triangle, what to do in two languages
  g.fillStyle(RED); g.beginPath(); g.roundRect(8, 8, 624, 752, 34); g.fill();
  g.fillStyle(WHITE); g.beginPath(); g.roundRect(28, 28, 584, 712, 22); g.fill();
  auto tri = [&](float cx, float top, float half, float h) { g.beginPath(); g.moveTo(cx, top); g.lineTo(cx + half, top + h); g.lineTo(cx - half, top + h); g.closePath(); g.fill(); };
  g.fillStyle(RED); tri(320, 52, 226, 380);
  g.fillStyle(WHITE); tri(320, 124, 160, 270);
  g.fillStyle(INK);   // (a train from the front, on its rails)
  g.beginPath(); g.roundRect(262, 226, 116, 122, 26); g.fill();
  g.fillStyle(WHITE); g.beginPath(); g.roundRect(277, 246, 86, 42, 8); g.fill();
  g.beginPath(); g.arc(287, 322, 9, 0, 2 * float(PI)); g.fill(); g.beginPath(); g.arc(353, 322, 9, 0, 2 * float(PI)); g.fill();
  g.fillStyle(INK);
  g.beginPath(); g.moveTo(276, 352); g.lineTo(294, 352); g.lineTo(272, 384); g.lineTo(250, 384); g.closePath(); g.fill();
  g.beginPath(); g.moveTo(346, 352); g.lineTo(364, 352); g.lineTo(390, 384); g.lineTo(368, 384); g.closePath(); g.fill();
  g.fillRect(266, 364, 108, 8);
  g.textAlign("center"); g.textBaseline("alphabetic");
  g.fillStyle(INK); g.font("700 104px Barlow"); g.fillText("ACHTUNG ZUG", 320, 548);
  g.fillStyle(RED); g.font("700 74px Barlow"); g.fillText("Bei Rot warten", 320, 632);
  g.fillStyle(INK); g.font("500 60px Barlow"); g.fillText("Stop when red", 320, 706);
}
} // namespace

bool SkiCrossing::keepsFree(double x, double z) const {
  if (!lane_.ok) return false;
  const dvec2 d = dvec2(x, z) - lane_.mid;
  return std::fabs(glm::dot(d, lane_.side)) < POST + 5 && std::fabs(glm::dot(d, lane_.dir)) < STOP + 16;
}

void SkiCrossing::build(gfx::Device& dev, const FontSet& fonts, const SkiBridges::Lane& lane, const std::function<double(double, double)>& ground) {
  lane_ = lane; arms_.clear(); lampA_.clear(); lampB_.clear(); cols_.clear();
  if (!lane.ok) return;
  Canvas2D g(W, H, &fonts);
  sheet(g);
  const auto& px = g.pixels();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc td;
  td.width = W; td.height = H; td.format = gfx::TexFormat::SRGBA8; td.pack = true; td.wrap = gfx::Wrap::Clamp; td.anisotropy = 8;
  Material face; face.baseColor = vec4(1); face.vertexColor = true; face.roughness = 0.8f; face.metallic = 0; face.shading = 7;
  face.baseTex = dev.createTexture(td, f.data()); face.emissiveTex = face.baseTex; face.emissive = vec3(1); face.emissiveNight = vec2(0.03f, 0.30f);
  Material paint; paint.baseColor = vec4(1); paint.vertexColor = true; paint.roughness = 0.5f; paint.metallic = 0; paint.shading = 7;
  Material steel; steel.baseColor = vec4(1); steel.vertexColor = true; steel.roughness = 0.45f; steel.metallic = 0.7f; steel.shading = 7;
  Material wood; wood.baseColor = vec4(1); wood.vertexColor = true; wood.roughness = 0.88f; wood.metallic = 0;
  Material white; white.baseColor = vec4(1); white.vertexColor = true; white.roughness = 0.92f; white.metallic = 0; white.shading = 7;
  Material glow; glow.baseColor = vec4(hexColor("#5a0c0a"), 1); glow.roughness = 0.3f; glow.metallic = 0; glow.emissive = hexColor("#ff1408") * 0.9f; glow.emissiveNight = vec2(0.7f, 0.6f); glow.shading = 7;
  const vec3 one(1), red = hexColor("#c4161c"), wht = hexColor("#eeeeea"), zinc = hexColor("#8f969c"), grey = hexColor("#5f666b"), black = hexColor("#17181a"), stone = hexColor("#a9a59d");
  const vec3 larch = hexColor("#80634a"), old = hexColor("#86796a");
  const vec3 up(0, 1, 0), D(float(lane.dir.x), 0, float(lane.dir.y)), S(float(lane.side.x), 0, float(lane.side.y));
  origin_ = dvec3(lane.mid.x, ground(lane.mid.x, lane.mid.y), lane.mid.y);
  auto at = [&](double u, double v) { const dvec2 q = lane.mid + lane.side * u + lane.dir * v; return vec3(dvec3(q.x, ground(q.x, q.y), q.y) - origin_); };   // (u across the lane, v along it)
  auto solid = [&](double u, double v, double hw, double hd, double yaw, double top, bool soft) {
    Collider c; const dvec2 q = lane.mid + lane.side * u + lane.dir * v;
    c.x = q.x; c.z = q.y; c.hw = hw; c.hd = hd; c.rot = -yaw; c.top = ground(q.x, q.y) + top; c.soft = soft; cols_.push_back(c);
  };
  Geo gf, gp, gs, gw, gn;
  Geo litA, litB;
  for (int way : {-1, 1}) {                       // (-1: the mountain's side, where the skiers come from)
    const vec3 out = D * float(way);              // (toward whoever comes from there)
    for (int sd : {-1, 1}) {
      const double u = sd * POST, v = way * STOP;
      const vec3 p = at(u, v), in = S * float(-sd);   // (in: toward the lane's middle)
      // ---- the barrier's machine: a footing, the housing with its lid, the fork the boom turns in
      add(gs, boxGeo(0.62f, 0.5f, 0.62f), stone); { mat4 m = glm::translate(mat4(1), p + up * -0.17f) * mat4(vec4(S, 0), vec4(up, 0), vec4(D, 0), vec4(0, 0, 0, 1)); Geo q = boxGeo(0.62f, 0.5f, 0.62f); q.transform(m); gs.pos.resize(gs.pos.size() - q.pos.size()); gs.nor.resize(gs.pos.size()); gs.uv.resize(gs.pos.size()); gs.col.resize(gs.pos.size()); gs.idx.resize(gs.idx.size() - q.idx.size()); add(gs, q, stone); }
      auto turned = [&](Geo q, const vec3& c) { q.transform(glm::translate(mat4(1), p + c) * mat4(vec4(S, 0), vec4(up, 0), vec4(D, 0), vec4(0, 0, 0, 1))); return q; };
      add(gp, turned(boxGeo(0.40f, 0.86f, 0.34f), up * 0.50f), wht * 0.82f);
      add(gp, turned(boxGeo(0.44f, 0.05f, 0.38f), up * 0.955f), grey);
      add(gp, turned(boxGeo(0.41f, 0.13f, 0.35f), up * 0.60f), red);
      for (int k : {-1, 1}) add(gs, turned(boxGeo(0.12f, 0.24f, 0.025f), up * float(PIVOT - 0.02) + D * (0.085f * k)), grey);
      { Geo q = cylinderGeo(0.035f, 0.035f, 0.24f, 14); q.rotateX(float(PI / 2)); add(gs, turned(q, up * float(PIVOT)), zinc); }
      cap(gn, p + up * 0.978f, 0.19f, 0.16f, 0.07f);   // (snow on its lid)
      solid(u, v, 0.3, 0.3, std::atan2(lane.dir.x, lane.dir.y), 1.2, false);
      arms_.push_back({origin_ + dvec3(p + up * float(PIVOT)), float(std::atan2(-in.z, in.x))});
      // ---- the signal: a mast a little outside it, the cross on top, two lamps on a black shield, the board below
      const vec3 m = at(u + sd * 0.95, v + way * 0.35), side = glm::cross(up, out);   // (side: to the right of somebody who looks at it)
      const float tall = 3.55f, off = 0.075f;
      { Geo q = cylinderGeo(0.045f, 0.05f, tall + 0.5f, 16); q.translate(m.x, m.y + tall / 2 - 0.25f, m.z); add(gs, q, zinc); }
      { Geo q = cylinderGeo(0.10f, 0.13f, 0.12f, 16); q.translate(m.x, m.y + 0.03f, m.z); add(gs, q, grey); }
      const vec3 c = m + up * (tall - 0.42f) + out * off;
      for (int k : {-1, 1}) {   // the cross: white, its ends red
        const vec3 d = glm::normalize(side * float(k) + up * 0.62f), n = glm::normalize(glm::cross(d, out));
        const vec3 z = c + out * (0.012f * k);
        beam(gp, z - d * 0.62f, z - d * 0.34f, n, 0.145f, 0.02f, red); beam(gp, z - d * 0.34f, z + d * 0.34f, n, 0.145f, 0.02f, wht); beam(gp, z + d * 0.34f, z + d * 0.62f, n, 0.145f, 0.02f, red);
      }
      const vec3 l = m + up * 2.42f + out * (off + 0.02f);
      beam(gp, l - side * 0.36f, l + side * 0.36f, up, 0.40f, 0.05f, black);
      for (int k : {-1, 1}) {
        const vec3 q = l + side * (0.185f * k);
        Geo lens = cylinderGeo(0.108f, 0.108f, 0.03f, 24); lens.rotateX(float(PI / 2));
        const mat4 turn = mat4(vec4(side, 0), vec4(up, 0), vec4(glm::cross(side, up), 0), vec4(0, 0, 0, 1));
        lens.transform(glm::translate(mat4(1), q + out * 0.035f) * turn);
        add(gp, lens, hexColor("#4a0d0e"));
        Geo lit = cylinderGeo(0.104f, 0.104f, 0.012f, 24); lit.rotateX(float(PI / 2)); lit.transform(glm::translate(mat4(1), q + out * 0.056f) * turn);
        add(k < 0 ? litA : litB, lit, one);
        (k < 0 ? lampA_ : lampB_).push_back(origin_ + dvec3(q + out * 0.3f));
        for (int a = 0; a < 9; a++) {   // (its hood: the upper half of a tube)
          const float w0 = float(PI) * float(a) / 9, w1 = float(PI) * float(a + 1) / 9, r = 0.122f;
          auto R = [&](float w, float z) { return q + side * (std::cos(w) * r) + up * (std::sin(w) * r) + out * z; };
          const float z0 = 0.05f + 0.13f * std::sin(w0), z1 = 0.05f + 0.13f * std::sin(w1);
          const vec3 n = side * std::cos((w0 + w1) / 2) + up * std::sin((w0 + w1) / 2);
          quad(gp, {R(w0, 0.02f), R(w1, 0.02f), R(w1, z1), R(w0, z0)}, {}, n, black); quad(gp, {R(w0, 0.02f), R(w1, 0.02f), R(w1, z1), R(w0, z0)}, {}, -n, black * 0.6f);
        }
      }
      {   // the board, lettered on its front
        const float hw = 0.42f, hh = hw * 752 / 624;
        const vec3 b = m + up * 1.58f + out * (off + 0.005f);
        quad(gf, {b - side * hw - up * hh, b + side * hw - up * hh, b + side * hw + up * hh, b - side * hw + up * hh}, {uv(8, 760), uv(632, 760), uv(632, 8), uv(8, 8)}, out, one);
        beam(gp, b - side * hw - out * 0.012f, b + side * hw - out * 0.012f, up, 2 * hh, 0.02f, grey);
      }
      if (way < 0 && sd > 0) {   // the bell
        Geo q = cylinderGeo(0.03f, 0.11f, 0.13f, 18); q.translate(m.x, m.y + tall + 0.08f, m.z); add(gs, q, hexColor("#9a8a5a"));
      }
      if (way < 0 && sd > 0) bell_ = origin_ + dvec3(m + up * tall);
      solid(u + sd * 0.95, v + way * 0.35, 0.09, 0.09, 0, tall, false);
      // ---- the fence: from the barrier on to the track, and out from it to lead them in
      std::vector<vec3> foot;
      const double a1 = lane.half + 0.5;
      auto run = [&](double u0, double v0, double u1, double v1) {
        const double len = std::hypot(u1 - u0, v1 - v0); const int n = std::max(1, int(std::ceil(len / 2.15)));
        std::vector<vec3> q; for (int i = 0; i <= n; i++) q.push_back(at(u0 + (u1 - u0) * i / n, v0 + (v1 - v0) * i / n));
        for (int i = 0; i <= n; i++) {
          const vec3 e = glm::normalize(q[size_t(std::min(i + 1, n))] - q[size_t(std::max(i - 1, 0))]), s = glm::normalize(glm::cross(e, up));
          const float t = 0.86f + 0.2f * dice(i + int(u0 * 7), int(v0 * 3));
          beam(gw, q[size_t(i)] - up * 0.45f, q[size_t(i)] + up * 1.16f, s, 0.11f, 0.11f, glm::mix(larch, old, dice(i, int(u0 * 5))) * t);
          cap(gn, q[size_t(i)] + up * 1.155f, 0.062f, 0.062f, 0.05f);
          if (i == n) break;
          const vec3 r = q[size_t(i)], w = q[size_t(i + 1)];
          for (int b = 0; b < 3; b++) {
            const float y = 0.34f + 0.30f * float(b);
            beam(gw, r + up * y, w + up * y, up, 0.155f, 0.036f, glm::mix(larch, old, dice(i * 5 + b, int(v1 * 3))) * (0.88f + 0.22f * dice(b, i + int(u1 * 9))));
          }
        }
        const dvec2 e = lane.side * (u1 - u0) + lane.dir * (v1 - v0);
        solid((u0 + u1) / 2, (v0 + v1) / 2, 0.08, len / 2, std::atan2(e.x, e.y), 1.35, true);
      };
      // (how near the track: 4.9 m from the middle between the two, a train's side is at 3.7)
      run(sd * a1, v + way * 0.9, sd * (lane.half + 1.6), v + way * 6.4); run(sd * (lane.half + 1.6), v + way * 6.4, sd * (lane.half + 4.6), v + way * 14.5);
    }
  }
  // ---- a boom, along +x from its pivot: red and white by turns, thinner to its end, a weight behind, a lamp in the middle and at the tip
  Geo bp, bs, bl;
  const int N = 10;
  for (int i = 0; i < N; i++) {
    const float x0 = 0.22f + float(BOOM - 0.22) * i / N, x1 = 0.22f + float(BOOM - 0.22) * (i + 1) / N, h0 = 0.15f - 0.075f * i / N, h1 = 0.15f - 0.075f * (i + 1) / N, d = 0.026f;
    const vec3 c = i % 2 ? wht : red;
    const std::array<vec2, 4> z{};
    quad(bp, {vec3(x0, -h0 / 2, d), vec3(x1, -h1 / 2, d), vec3(x1, h1 / 2, d), vec3(x0, h0 / 2, d)}, z, vec3(0, 0, 1), c); quad(bp, {vec3(x0, -h0 / 2, -d), vec3(x1, -h1 / 2, -d), vec3(x1, h1 / 2, -d), vec3(x0, h0 / 2, -d)}, z, vec3(0, 0, -1), c);
    quad(bp, {vec3(x0, h0 / 2, -d), vec3(x1, h1 / 2, -d), vec3(x1, h1 / 2, d), vec3(x0, h0 / 2, d)}, z, vec3(0, 1, 0), c); quad(bp, {vec3(x0, -h0 / 2, -d), vec3(x1, -h1 / 2, -d), vec3(x1, -h1 / 2, d), vec3(x0, -h0 / 2, d)}, z, vec3(0, -1, 0), c * 0.7f);
  }
  quad(bp, {vec3(float(BOOM), -0.0375f, -0.026f), vec3(float(BOOM), -0.0375f, 0.026f), vec3(float(BOOM), 0.0375f, 0.026f), vec3(float(BOOM), 0.0375f, -0.026f)}, {}, vec3(1, 0, 0), wht);
  add(bs, boxGeo(0.62f, 0.13f, 0.09f), grey); { Geo q = boxGeo(0.30f, 0.30f, 0.17f); q.translate(-0.72f, 0, 0); add(bs, q, hexColor("#3f4448")); Geo a = boxGeo(0.7f, 0.075f, 0.045f); a.translate(-0.45f, 0, 0); add(bs, a, grey); }
  for (float x : {float(BOOM) * 0.52f, float(BOOM) - 0.12f}) {
    Geo q = boxGeo(0.13f, 0.09f, 0.075f); q.translate(x, 0.095f, 0); add(bs, q, black);
    for (float k : {-1.f, 1.f}) { Geo l = cylinderGeo(0.034f, 0.034f, 0.012f, 16); l.rotateX(float(PI / 2)); l.translate(x, 0.097f, 0.043f * k); add(bl, l, one); }
  }
  boom_ = buildModel(dev, {{std::move(bp), paint}, {std::move(bs), steel}}, "crossing boom");
  boomLit_ = buildModel(dev, {{std::move(bl), glow}}, "crossing boom lamps");
  litA_ = buildModel(dev, {{std::move(litA), glow}}, "crossing lamps"); litB_ = buildModel(dev, {{std::move(litB), glow}}, "crossing lamps");
  fixed_ = buildModel(dev, {{std::move(gf), face}, {std::move(gp), paint}, {std::move(gs), steel}, {std::move(gw), wood}, {std::move(gn), white}}, "ski crossing");
  SL_INFO("ski crossing: %zu barriers, %zu signals, %zu solid parts", arms_.size(), lampA_.size(), cols_.size());
}

void SkiCrossing::update(double dt, const std::function<bool(double, double, double)>& comes) {
  if (!lane_.ok || dt <= 0) return;
  t_ += dt; since_ += dt;
  if ((ask_ -= dt) <= 0) {
    ask_ = 0.2;
    if (comes(lane_.s - 20, lane_.s + 20, 11)) { if (!red_) { red_ = true; since_ = 0; bellT_ = 0; } hold_ = 1.2; }
  }
  if (red_ && (hold_ -= dt) <= 0) { red_ = false; since_ = 0; }
  // (the lamps for three seconds, then the barriers; up again as soon as it is past)
  down_ = red_ && since_ > 3 ? std::min(1.0, down_ + dt / 3.6) : red_ ? down_ : std::max(0.0, down_ - dt / 3.0);
  if (red_ && down_ < 1 && (bellT_ -= dt) <= 0) { bellT_ = 0.55; ring_ = true; }
}

double SkiCrossing::halt(const dvec2& p, const dvec2& way) const {
  if (!lane_.ok || (!red_ && down_ < 0.4)) return 1e9;
  const dvec2 d = p - lane_.mid;
  const double u = glm::dot(d, lane_.side), v = glm::dot(d, lane_.dir), go = glm::dot(way, lane_.dir);
  if (std::fabs(u) > POST + 6 || v * go >= 0 || std::fabs(v) < STOP + 0.4 || std::fabs(v) > STOP + 60) return 1e9;
  return std::fabs(v) - STOP - 1.8;
}

void SkiCrossing::fillColliders(std::vector<Collider>& out, const dvec3& who) const {
  if (!lane_.ok || down_ < 0.72) return;
  const double v = glm::dot(dvec2(who.x, who.z) - lane_.mid, lane_.dir);
  if (std::fabs(v) < STOP - 0.2 || std::fabs(v) > STOP + 60) return;   // (whoever is between them gets out)
  Collider c;
  const dvec2 q = lane_.mid + lane_.dir * (v > 0 ? STOP : -STOP);
  c.x = q.x; c.z = q.y; c.hw = POST; c.hd = 0.1; c.rot = -std::atan2(lane_.dir.x, lane_.dir.y); c.top = origin_.y + PIVOT + 0.6; c.soft = true;
  out.push_back(c);
}

void SkiCrossing::submit(Renderer& r, const dvec3& cam) const {
  if (!fixed_) return;
  const double far = glm::length(origin_ - cam);
  if (far > 1100 || !r.visible(origin_ - dvec3(34, 6, 34), origin_ + dvec3(34, 14, 34))) return;
  r.submitModel(*fixed_, origin_, mat4(1), nullptr, far < 300);
  const float k = float(down_ * down_ * (3 - 2 * down_)), up = (1 - k) * 1.46f;
  const bool first = std::fmod(t_, 1.0) < 0.5;
  for (const Arm& a : arms_) {
    const mat4 m = glm::rotate(glm::rotate(mat4(1), a.yaw, vec3(0, 1, 0)), up, vec3(0, 0, 1));
    r.submitModel(*boom_, a.at, m, nullptr, far < 200);
    if (red_ && first && far < 500) r.submitModel(*boomLit_, a.at, m, nullptr, false);
  }
  if (red_) r.submitModel(first ? *litA_ : *litB_, origin_, mat4(1), nullptr, false);
}

} // namespace sl
