#include "world/lift_lanes.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "gfx/gfx.h"
#include "world/lifts.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace sl {
namespace {
struct Raw { int lift, top, diff, number; const char* run; std::vector<dvec3> line; };
const std::vector<Raw>& raw() {
  static const std::vector<Raw> R = {
#include "world/lift_lanes.inc"
  };
  return R;
}
const char* const COLOUR[5] = {"#1f9d4a", "#1a57c8", "#cf1f22", "#15171a", "#33475e"};   // (as the poles; the last: a lift)
const char *INK = "#14171c", *WHITE = "#f3f4f1", *HEAD = "#22344a";
constexpr int SW = 2048, CW = 680, CH = 102;   // the lettering's sheet, three columns
constexpr float LEN = 1.92f, ROW = LEN * CH / CW, GAP = 0.018f, THICK = 0.010f, POST = 0.038f, LOW = 1.55f;

vec2 uvOf(float x, float y, float h) { return {x / SW, 1 - y / h}; }
void add(Geo& g, Geo q, const vec3& col) { q.col.assign(q.pos.size(), col); if (q.uv.size() != q.pos.size()) q.uv.assign(q.pos.size(), vec2(0)); g.append(q); }
void face(Geo& g, const std::vector<vec3>& p, const std::vector<vec2>& t, const vec3& n, const vec3& col) {   // (a flat, convex face)
  const uint32_t o = uint32_t(g.pos.size());
  const bool turn = glm::dot(glm::cross(p[1] - p[0], p[2] - p[0]), n) < 0;
  for (size_t i = 0; i < p.size(); i++) { g.pos.push_back(p[i]); g.nor.push_back(n); g.uv.push_back(t.empty() ? vec2(0) : t[i]); g.col.push_back(col); }
  for (uint32_t i = 1; i + 1 < p.size(); i++) { g.idx.push_back(o); g.idx.push_back(o + (turn ? i + 1 : i)); g.idx.push_back(o + (turn ? i : i + 1)); }
}
// a soft ridge of snow along the top of something, from a to b
void snow(Geo& g, const vec3& a, const vec3& b, float w, float h, int seed) {
  const vec3 d = glm::normalize(b - a), s = glm::normalize(glm::cross(vec3(0, 1, 0), d));
  constexpr int N = 16, M = 7;
  Geo q;
  for (int i = 0; i <= N; i++) {
    const float k = float(i) / N, e = std::sqrt(std::max(0.f, 1 - std::pow(std::fabs(2 * k - 1), 7.f))), wave = 0.84f + 0.16f * std::sin(float(seed) * 1.7f + k * 11.f);
    for (int j = 0; j < M; j++) {
      const float t = float(PI) * float(j) / (M - 1);
      q.pos.push_back(glm::mix(a, b, k) + s * (std::cos(t) * w * 0.5f * (0.35f + 0.65f * e)) + vec3(0, std::pow(std::sin(t), 0.8f) * h * e * wave - 0.003f, 0));
      q.nor.push_back(vec3(0, 1, 0)); q.uv.push_back(vec2(0)); q.col.push_back(vec3(1));
    }
  }
  for (int i = 0; i < N; i++) for (int j = 0; j + 1 < M; j++) { const uint32_t o = uint32_t(i * M + j), m = uint32_t(M); for (uint32_t v : {o, o + 1, o + m, o + 1, o + m + 1, o + m}) q.idx.push_back(v); }
  q.smoothNormals();
  for (vec3& n : q.nor) if (n.y < 0) n = -n;
  add(g, q, vec3(0.93f, 0.95f, 0.98f));
}
double lengthOf(const std::vector<dvec3>& P) { double l = 0; for (size_t i = 1; i < P.size(); i++) l += std::hypot(P[i].x - P[i - 1].x, P[i].y - P[i - 1].y); return l; }
dvec2 along(const std::vector<dvec3>& P, double s) {
  for (size_t i = 1; i < P.size(); i++) {
    const dvec2 a(P[i - 1].x, P[i - 1].y), b(P[i].x, P[i].y); const double l = glm::length(b - a);
    if (s <= l || i + 1 == P.size()) return a + (b - a) * (l > 0 ? std::min(1.0, s / l) : 0.0);
    s -= l;
  }
  return dvec2(P[0].x, P[0].y);
}
} // namespace

const std::vector<LiftLanes::Lane>& LiftLanes::all() {
  static const std::vector<Lane> L = [] { std::vector<Lane> v; for (const Raw& r : raw()) v.push_back({r.lift, r.top != 0, r.diff, r.number, r.run, r.line}); return v; }();
  return L;
}
void LiftLanes::lay(World& world) { for (const Lane& l : all()) world.addLane(l.line); }

std::vector<dvec2> LiftLanes::whole(const std::string& run, const std::vector<dvec2>& pts) {
  const Lane *a = nullptr, *b = nullptr;
  for (const Lane& l : all()) if (l.run == run && l.diff < 4) { const Lane*& k = l.top ? a : b; if (!k || lengthOf(l.line) < lengthOf(k->line)) k = &l; }
  if (pts.size() < 3 || (!a && !b)) return pts;
  auto near = [&](const dvec3& q) { size_t k = 0; double d = 1e18; for (size_t i = 0; i < pts.size(); i++) if (const double e = std::hypot(pts[i].x - q.x, pts[i].y - q.y); e < d) { d = e; k = i; } return k; };
  size_t i0 = 0, i1 = pts.size() - 1;
  std::vector<dvec2> out;
  if (a) { for (const dvec3& q : a->line) out.push_back({q.x, q.y}); i0 = near(a->line.back()) + 1; }
  if (b) i1 = std::max<size_t>(1, near(b->line.front())) - 1;
  if (i0 > i1) return pts;
  for (size_t i = i0; i <= i1; i++) out.push_back(pts[i]);
  if (b) for (const dvec3& q : b->line) out.push_back({q.x, q.y});
  return out;
}

void LiftLanes::plan(World& world, Lifts& lifts, const std::function<bool(double, double, double)>& free) {
  boards_.clear();
  const auto& L = lifts.lines();
  auto turnOf = [](const dvec2& look, const dvec2& to) { return float(std::atan2(look.x * to.y - look.y * to.x, glm::dot(look, to))); };   // (x east, z south: + is to the right)
  auto set = [&](Board b, const dvec2& eye, const dvec2& look, double r0, double r1) {
    // the best place near the way: seen at once by who comes along it, off every lane and run, on level ground
    b.half = LEN / 2 + 0.1; b.high = LOW + double(ROW + GAP) * double(b.rows.size() + (b.head.empty() ? 0 : 1)) + 0.1;
    double best = 1e9, side = 0; const dvec2 right(-look.y, look.x);
    for (double r = r0; r <= r1; r += 1) for (double a = -80; a <= 80; a += 5) {
      const double t = a * PI / 180; const dvec2 d = look * std::cos(t) + right * std::sin(t), p = eye + d * r, w(-d.y, d.x);
      if (world.runAt(p.x, p.y).d < b.half + 0.45 || !free(p.x, p.y, 1.4)) continue;
      const double y = world.meshHeight(p.x, p.y), tilt = std::fabs(world.meshHeight(p.x + w.x, p.y + w.y) - world.meshHeight(p.x - w.x, p.y - w.y)), up = y - world.meshHeight(eye.x, eye.y);
      const double e = std::fabs(a) * 0.05 + std::fabs(r - (r0 + r1) * 0.42) * 0.22 + tilt * 2.5 + std::max(0.0, -up - 0.6) * 1.6 + std::max(0.0, up - 0.8) * 1.2;
      if (e < best) { best = e; side = t; b.at = {p.x, y, p.y}; b.face = -d; }
    }
    if (best > 1e8) return false;
    for (Row& q : b.rows) q.turn = float(std::remainder(double(q.turn) - side, 2 * PI));   // (as seen by who stands in front of it)
    boards_.push_back(std::move(b));
    return true;
  };
  int missed = 0;
  for (int li = 0; li < int(L.size()); li++) for (bool top : {true, false}) {
    std::vector<const Lane*> mine;
    for (const Lane& l : all()) if (l.lift == li && l.top == top) mine.push_back(&l);
    if (mine.empty()) continue;
    if (top) {
      const LiftExit& x = L[size_t(li)].exitUp; const dvec2 eye(x.x, x.z), look(std::sin(x.heading), std::cos(x.heading));
      Board b; b.from = eye; b.head = L[size_t(li)].name;
      for (const Lane* l : mine) b.rows.push_back({l->diff, l->number, l->run, turnOf(look, glm::normalize(along(l->line, std::min(34.0, lengthOf(l->line) * 0.7)) - eye))});
      std::sort(b.rows.begin(), b.rows.end(), [](const Row& p, const Row& q) { return p.turn < q.turn; });   // (from left to right)
      if (!set(std::move(b), eye, look, 7, 19)) { missed++; SL_INFO("[lanes] no room for a board at the top of the %s", L[size_t(li)].name.c_str()); }
    } else {
      // where a run ends: to the lift
      std::vector<dvec2> done;
      for (const Lane* l : mine) {
        const dvec2 p0 = along(l->line, 0), p1 = along(l->line, 9), look = glm::normalize(p1 - p0), eye = p0 - look * 6.0;
        if (std::any_of(done.begin(), done.end(), [&](const dvec2& q) { return glm::length(q - p0) < 34; })) continue;
        Board b; b.from = eye;
        b.rows.push_back({4, 0, L[size_t(li)].name, turnOf(look, glm::normalize(along(l->line, std::min(40.0, lengthOf(l->line) * 0.8)) - eye))});
        if (set(std::move(b), eye, look, 9, 26)) done.push_back(p0); else missed++;
      }
    }
  }
  SL_INFO("[lanes] %zu lanes between lifts and runs, %zu boards, %d places without room", all().size(), boards_.size(), missed);
}

bool LiftLanes::keepsFree(double x, double z) const {
  for (const Board& b : boards_) {
    const double dx = x - b.at.x, dz = z - b.at.z; if (std::fabs(dx) > 26 || std::fabs(dz) > 26) continue;
    const double f = dx * b.face.x + dz * b.face.y, s = std::fabs(dx * -b.face.y + dz * b.face.x);
    if (f > -2.6 && f < 24 && s < 2.8) return true;
  }
  return false;
}

void LiftLanes::build(gfx::Device& dev, const FontSet& fonts, World& world) {
  if (boards_.empty()) return;
  // ---- one sheet with every name (once each)
  struct Cell { int diff, number; std::string name; };
  std::vector<Cell> cells;
  auto cell = [&](int diff, int number, const std::string& name) { size_t i = 0; while (i < cells.size() && (cells[i].name != name || cells[i].diff != diff)) i++; if (i == cells.size()) cells.push_back({diff, number, name}); return i; };
  for (const Board& b : boards_) { if (!b.head.empty()) cell(9, 0, b.head); for (const Row& r : b.rows) cell(r.diff, r.number, r.name); }
  const int SH = int((cells.size() + 2) / 3) * (CH + 6) + 8;
  auto at = [&](size_t i) { return vec2(float(i % 3) * (CW + 2) + 1, float(i / 3) * (CH + 6) + 4); };
  Canvas2D g(SW, SH, &fonts);
  g.fillStyle(WHITE); g.fillRect(0, 0, SW, float(SH));
  for (size_t i = 0; i < cells.size(); i++) {
    const Cell& c = cells[i]; const vec2 p = at(i); const bool head = c.diff == 9;
    g.fillStyle(head ? HEAD : WHITE); g.fillRect(p.x - 1, p.y - 3, CW + 2, CH + 6);
    float x = p.x + 26;
    if (!head) {
      g.fillStyle(COLOUR[std::clamp(c.diff, 0, 4)]);
      if (c.diff < 4) {   // (the run's number on its colour)
        g.beginPath(); g.arc(p.x + 58, p.y + CH / 2.f, 38, 0, 2 * float(PI)); g.fill();
        g.fillStyle("#ffffff"); g.textAlign("center"); g.textBaseline("middle"); g.font(c.number > 9 ? "700 44px Barlow" : "700 54px Barlow");
        if (c.number > 0) g.fillText(std::to_string(c.number), p.x + 58, p.y + CH * 0.535f);
      } else {   // (a cabin on its rope)
        g.beginPath(); g.roundRect(p.x + 20, p.y + 13, 76, 76, 12); g.fill();
        g.fillStyle("#ffffff"); g.beginPath(); g.moveTo(p.x + 27, p.y + 31); g.lineTo(p.x + 89, p.y + 20); g.lineTo(p.x + 89, p.y + 25); g.lineTo(p.x + 27, p.y + 36); g.closePath(); g.fill();
        g.fillRect(p.x + 56, p.y + 27, 4, 15);
        g.beginPath(); g.roundRect(p.x + 37, p.y + 41, 42, 39, 8); g.fill();
        g.fillStyle(COLOUR[4]); g.fillRect(p.x + 42, p.y + 48, 14, 15); g.fillRect(p.x + 60, p.y + 48, 14, 15);
      }
      x = p.x + 118;
    }
    g.fillStyle(head ? "#ffffff" : INK); g.textAlign("left"); g.textBaseline("middle");
    const float room = p.x + CW - (head ? 24.f : 112.f) - x;
    float s = head ? 58.f : 60.f; do { g.font((head ? "600 " : "700 ") + std::to_string(int(s)) + "px Barlow"); s -= 2; } while (g.measureText(c.name) > room && s > 26);
    g.fillText(c.name, x, p.y + CH * 0.54f);
  }
  const auto& px = g.pixels();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < SH; y++) std::copy_n(&px[size_t(SH - 1 - y) * size_t(SW) * 4], size_t(SW) * 4, &f[size_t(y) * size_t(SW) * 4]);
  gfx::TextureDesc d;
  d.width = SW; d.height = SH; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = gfx::Wrap::Clamp; d.anisotropy = 8;
  const gfx::Texture tex = dev.createTexture(d, f.data());

  Material front; front.baseColor = vec4(1); front.vertexColor = true; front.roughness = 0.80f; front.metallic = 0; front.baseTex = tex; front.shading = 7;
  front.emissiveTex = tex; front.emissive = vec3(1); front.emissiveNight = vec2(0.02f, 0.22f);   // (their foil throws the light back)
  Material steel; steel.baseColor = vec4(1); steel.vertexColor = true; steel.roughness = 0.46f; steel.metallic = 0.7f; steel.shading = 7;
  Material plain; plain.baseColor = vec4(1); plain.vertexColor = true; plain.roughness = 0.75f; plain.metallic = 0; plain.shading = 7;
  const vec3 zinc = hexColor("#8f969c"), dark = hexColor("#6d747a"), one(1);
  int seed = 0;
  for (Board& b : boards_) {
    seed++;
    Geo t, m, p;
    const vec3 n(float(b.face.x), 0, float(b.face.y)), r = glm::cross(vec3(0, 1, 0), n);   // (n to the reader, r to the reader's right)
    const float px0 = LEN / 2 - 0.30f, top = float(b.high) - 0.1f;
    for (float k : {-1.f, 1.f}) {   // two steel posts, each down to its own ground
      const vec3 q = r * (px0 * k) - n * (POST + THICK + 0.012f);
      const float y0 = float(world.meshHeight(b.at.x + q.x, b.at.z + q.z) - b.at.y), h = top + 0.12f - (y0 - 0.5f);
      add(m, cylinderGeo(POST, POST, h, 20).translate(q.x, y0 - 0.5f + h / 2, q.z), zinc);
      add(m, cylinderGeo(0.012f, POST * 1.08f, 0.03f, 20).translate(q.x, top + 0.13f, q.z), dark);
      add(p, cylinderGeo(0.07f, 0.34f, 0.09f, 18).translate(q.x, y0 + 0.02f, q.z), vec3(0.93f, 0.95f, 0.98f));
      snow(p, vec3(q.x, top + 0.142f, q.z) - r * 0.042f, vec3(q.x, top + 0.142f, q.z) + r * 0.042f, 0.09f, 0.055f, seed * 5 + int(k));
    }
    float y = top;
    auto plate = [&](size_t c, const Row* row) {
      const vec2 a = at(c); const float h = ROW / 2, w = LEN / 2; const vec3 o(0, y - h, 0), u(0, h, 0), s = r * w;
      const vec3 z = n * THICK;
      face(t, {o - s - u + z, o + s - u + z, o + s + u + z, o - s + u + z}, {uvOf(a.x, a.y + CH, float(SH)), uvOf(a.x + CW, a.y + CH, float(SH)), uvOf(a.x + CW, a.y, float(SH)), uvOf(a.x, a.y, float(SH))}, n, one);
      face(m, {o - s - u - z, o + s - u - z, o + s + u - z, o - s + u - z}, {}, -n, zinc);
      const vec3 rim(0.62f, 0.64f, 0.66f);
      face(m, {o - s + u - z, o + s + u - z, o + s + u + z, o - s + u + z}, {}, vec3(0, 1, 0), rim); face(m, {o - s - u - z, o + s - u - z, o + s - u + z, o - s - u + z}, {}, vec3(0, -1, 0), rim);
      face(m, {o + s - u - z, o + s + u - z, o + s + u + z, o + s - u + z}, {}, r, rim); face(m, {o - s - u - z, o - s + u - z, o - s + u + z, o - s - u + z}, {}, -r, rim);
      for (float k : {-1.f, 1.f}) for (float v : {-h * 0.5f, h * 0.5f}) add(m, cylinderGeo(POST * 1.2f, POST * 1.2f, 0.02f, 16).translate(r.x * px0 * k - n.x * (POST + THICK + 0.012f), o.y + v, r.z * px0 * k - n.z * (POST + THICK + 0.012f)), dark);
      if (row) {   // its arrow: points the way the lane goes, up means straight on
        const vec3 c0 = o + r * (w - 0.155f) + n * (THICK + 0.0025f); const float q = std::clamp(row->turn, -2.5f, 2.5f), R = ROW * 0.37f;
        const vec3 dir = vec3(0, std::cos(q), 0) + r * std::sin(q), sd = vec3(0, -std::sin(q), 0) + r * std::cos(q), col = hexColor(COLOUR[std::clamp(row->diff, 0, 4)]);
        auto P = [&](float x, float v) { return c0 + sd * (x * R) + dir * (v * R); };
        face(p, {P(-0.17f, -1), P(0.17f, -1), P(0.17f, 0.2f), P(-0.17f, 0.2f)}, {}, n, col);
        face(p, {P(-0.72f, 0.12f), P(0.72f, 0.12f), P(0, 1)}, {}, n, col);
      }
      y -= ROW + GAP;
    };
    if (!b.head.empty()) plate(cell(9, 0, b.head), nullptr);
    for (const Row& q : b.rows) plate(cell(q.diff, q.number, q.name), &q);
    snow(p, vec3(0, top, 0) - r * (LEN / 2 - 0.01f), vec3(0, top, 0) + r * (LEN / 2 - 0.01f), THICK * 2 + 0.05f, 0.055f, seed);
    b.model = buildModel(dev, {{t, front}, {m, steel}, {p, plain}}, "runboard");
  }
}

void LiftLanes::submit(Renderer& r, const dvec3& cam) const {
  for (const Board& b : boards_) {
    if (!b.model || glm::length(b.at - cam) > 230 || !r.visible(b.at - dvec3(1.3, 0.3, 1.3), b.at + dvec3(1.3, b.high + 0.3, 1.3))) continue;
    r.submitModel(*b.model, b.at, mat4(1), nullptr, true, 0, true);
  }
}

void LiftLanes::addColliders(std::vector<Collider>& out) const {
  for (const Board& b : boards_) { Collider c; c.x = b.at.x; c.z = b.at.z; c.hw = b.half; c.hd = 0.10; c.rot = std::atan2(b.face.x, b.face.y) * -1; c.top = b.at.y + b.high; out.push_back(c); }
}

} // namespace sl
