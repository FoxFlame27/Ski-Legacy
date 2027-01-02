#include "game/wipers.h"
#include "core/log.h"
#include "core/noise.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include <cstdlib>

namespace sl {
namespace {
constexpr float CELL = 0.04f, U0 = -0.84f, V0 = -0.20f;
constexpr int NU = 43, NV = 36;

// the windscreen as a height over its own slope: u across (+ the driver's side), v up the slope, h out of it
struct Glass {
  vec3 O{0}, U{1, 0, 0}, V{0, 1, 0}, N{0, 0, 1};
  float len = 1;
  std::vector<float> h, over;    // the glass, and whatever else lies there
  std::array<double, 6> fit{};
  static size_t at(int i, int j) { return size_t(j * NU + i); }
  bool seen(int i, int j) const { return i >= 0 && j >= 0 && i < NU && j < NV && h[at(i, j)] > -1 && h[at(i, j)] > over[at(i, j)] - 0.004f; }
  bool seenAt(float u, float v) const { return seen(int(std::lround((u - U0) / CELL)), int(std::lround((v - V0) / CELL))); }
  static std::array<double, 6> base(double u, double v) { return {1, u * u, v, v * v, u * u * v, u * u * u * u}; }
  float smooth(float u, float v) const { const auto b = base(u, v); double s = 0; for (size_t k = 0; k < 6; k++) s += b[k] * fit[k]; return float(s); }
  // the glass as it is measured, where it is; its even curve carried on beyond its edge
  float height(float u, float v) const {
    const float x = (u - U0) / CELL, y = (v - V0) / CELL;
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const float fx = x - float(i), fy = y - float(j);
    float d = 0;
    for (int k = 0; k < 4; k++) {
      const int a = i + (k & 1), b = j + (k >> 1);
      if (a < 0 || b < 0 || a >= NU || b >= NV || h[at(a, b)] < -1) continue;
      d += ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy) * (h[at(a, b)] - smooth(U0 + CELL * float(a), V0 + CELL * float(b)));
    }
    return smooth(u, v) + std::clamp(d, -0.012f, 0.012f);
  }
  vec3 place(float u, float v, float up) const { return O + U * u + V * v + N * (height(u, v) + up); }
};

void raster(const vec3& a, const vec3& b, const vec3& c, std::vector<float>& out) {
  const float lo = std::min({a.x, b.x, c.x}), hi = std::max({a.x, b.x, c.x}), l2 = std::min({a.y, b.y, c.y}), h2 = std::max({a.y, b.y, c.y});
  const int i0 = std::max(0, int(std::ceil((lo - U0) / CELL))), i1 = std::min(NU - 1, int(std::floor((hi - U0) / CELL)));
  const int j0 = std::max(0, int(std::ceil((l2 - V0) / CELL))), j1 = std::min(NV - 1, int(std::floor((h2 - V0) / CELL)));
  const float det = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
  if (std::fabs(det) < 1e-10f) return;
  for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) {
    const float x = U0 + CELL * float(i), y = V0 + CELL * float(j);
    const float v = ((x - a.x) * (c.y - a.y) - (c.x - a.x) * (y - a.y)) / det, w = ((b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y)) / det;
    if (v < -1e-3f || w < -1e-3f || v + w > 1.001f) continue;
    float& o = out[Glass::at(i, j)];
    o = std::max(o, a.z + (b.z - a.z) * v + (c.z - a.z) * w);
  }
}

bool solve6(std::array<std::array<double, 7>, 6>& m, std::array<double, 6>& x) {
  for (size_t i = 0; i < 6; i++) {
    size_t p = i;
    for (size_t k = i + 1; k < 6; k++) if (std::fabs(m[k][i]) > std::fabs(m[p][i])) p = k;
    if (std::fabs(m[p][i]) < 1e-12) return false;
    std::swap(m[i], m[p]);
    for (size_t k = 0; k < 6; k++) if (k != i) { const double f = m[k][i] / m[i][i]; for (size_t c = i; c < 7; c++) m[k][c] -= f * m[i][c]; }
  }
  for (size_t i = 0; i < 6; i++) x[i] = m[i][6] / m[i][i];
  return true;
}

// a bar along a line of places: the outline (across, up) at each of them, closed at both ends
struct Station { vec3 p, side, up; float w = 1, t = 1; };
void sweepBar(Geo& g, const std::vector<Station>& line, const std::vector<vec2>& outline, const vec3& col) {
  auto at = [&](const Station& s, const vec2& q) { return s.p + s.side * (q.x * s.w) + s.up * (q.y * s.t); };
  for (size_t k = 0; k < outline.size(); k++) {
    const vec2 a = outline[k], b = outline[(k + 1) % outline.size()];
    const vec2 e = b - a;
    const uint32_t first = uint32_t(g.pos.size());
    for (const Station& s : line) {
      const vec3 n = glm::normalize(s.side * e.y - s.up * e.x);
      for (const vec2& q : {a, b}) { g.pos.push_back(at(s, q)); g.nor.push_back(n); g.uv.push_back(vec2(0)); g.col.push_back(col); }
    }
    for (uint32_t i = 0; i + 1 < uint32_t(line.size()); i++) { const uint32_t o = first + i * 2; for (uint32_t q : {o, o + 1, o + 3, o, o + 3, o + 2}) g.idx.push_back(q); }
  }
  for (int end = 0; end < 2; end++) {
    const Station& s = end ? line.back() : line.front();
    const vec3 n = glm::normalize(end ? line.back().p - line[line.size() - 2].p : line[0].p - line[1].p);
    const uint32_t first = uint32_t(g.pos.size());
    for (const vec2& q : outline) { g.pos.push_back(at(s, q)); g.nor.push_back(n); g.uv.push_back(vec2(0)); g.col.push_back(col); }
    for (uint32_t i = 1; i + 1 < uint32_t(outline.size()); i++) for (uint32_t q : {first, first + i, first + i + 1}) g.idx.push_back(q);
  }
}

// one wiper at an angle: the flat blade bent to the glass, the arm over it from its pivot at the foot of the screen
void wiper(Geo& g, const Glass& s, const vec4& arm, float a) {
  const vec2 dir(-std::cos(a), std::sin(a)), ac(-dir.y, dir.x);
  auto uv = [&](float r, float off) { return vec2(arm.x, arm.y) + dir * r + ac * off; };
  auto station = [&](float r, float off, float up, float w, float t) {
    const vec2 q = uv(r, off), q1 = uv(r + 0.02f, off), q0 = uv(r - 0.02f, off), s1 = uv(r, off + 0.02f), s0 = uv(r, off - 0.02f);
    const vec3 al = glm::normalize(s.place(q1.x, q1.y, 0) - s.place(q0.x, q0.y, 0)), si = glm::normalize(s.place(s1.x, s1.y, 0) - s.place(s0.x, s0.y, 0));
    vec3 n = glm::normalize(glm::cross(al, si));
    if (glm::dot(n, s.N) < 0) n = -n;
    return Station{s.place(q.x, q.y, 0) + n * up, glm::normalize(glm::cross(n, al)), n, w, t};
  };
  const vec3 black(0.016f, 0.0165f, 0.018f), rubber(0.009f, 0.009f, 0.010f), dark(0.022f, 0.0225f, 0.024f);
  {
    constexpr int K = 12;
    std::vector<Station> line;
    for (int k = 0; k <= K; k++) { const float f = float(k) / K, e = std::min(f, 1 - f) * K; line.push_back(station(arm.z + (arm.w - arm.z) * f, 0, 0, e < 0.5f ? 0.72f : 1, e < 0.5f ? 0.85f : 1)); }
    sweepBar(g, line, {{-0.0011f, 0.0006f}, {0.0011f, 0.0006f}, {0.0016f, 0.0074f}, {-0.0016f, 0.0074f}}, rubber);
    sweepBar(g, line, {{-0.0070f, 0.0070f}, {0.0070f, 0.0070f}, {0.0062f, 0.0112f}, {0.0012f, 0.0150f}, {-0.0016f, 0.0162f}, {-0.0066f, 0.0108f}}, black);
  }
  const float mid = (arm.z + arm.w) * 0.5f;
  {
    // (the arm: from its cap over the cowl to the blade's middle, a little to the side of the blade it carries)
    std::vector<Station> line;
    constexpr int K = 8;
    for (int k = 0; k <= K; k++) {
      const float f = float(k) / K, r = mid * f;
      line.push_back(station(r, 0.016f * float(smoothstep(0.1, 0.75, f)), glm::mix(0.018f, 0.021f, f) + 0.010f * std::sin(f * 3.1416f), glm::mix(1.0f, 0.55f, float(smoothstep(0.1, 0.9, f))), 1));
    }
    sweepBar(g, line, {{-0.0095f, 0}, {0.0095f, 0}, {0.0080f, 0.0058f}, {-0.0080f, 0.0058f}}, dark);
    std::vector<Station> clip;
    for (int k = 0; k <= 2; k++) clip.push_back(station(mid - 0.030f + 0.030f * float(k), 0.004f, 0.0115f, k == 1 ? 1 : 0.8f, k == 1 ? 1 : 0.8f));
    sweepBar(g, clip, {{-0.0105f, 0}, {0.0155f, 0}, {0.0140f, 0.0125f}, {-0.0080f, 0.0125f}}, black);
  }
  {   // (the nut's cap)
    const Station c = station(0, 0, 0.012f, 1, 1);
    const vec3 f = glm::normalize(glm::cross(c.up, c.side));
    std::vector<vec2> o;
    for (int k = 0; k < 10; k++) { const float t = float(k) / 10 * 6.2832f; o.push_back(vec2(std::cos(t), std::sin(t)) * 0.0135f); }
    std::vector<Station> line;
    for (int k = 0; k < 2; k++) line.push_back(Station{c.p + c.up * (0.017f * float(k)), c.side, f, k ? 0.82f : 1, k ? 0.82f : 1});
    sweepBar(g, line, o, dark);
  }
}
} // namespace

std::shared_ptr<WiperSet> measureWipers(gfx::Device& dev, const std::vector<ScreenTri>& tris, const CabinShape& shape, const std::string& car) {
  Glass s;
  const vec3 foot(0, shape.a.y, shape.b.x), head(0, shape.a.z, shape.b.y);
  s.len = glm::length(head - foot);
  s.O = foot; s.V = (head - foot) / s.len; s.N = glm::normalize(vec3(0, -s.V.z, s.V.y));
  s.h.assign(size_t(NU * NV), -9.f); s.over = s.h;
  auto local = [&](const vec3& p) { const vec3 q = p - s.O; return vec3(q.x, glm::dot(q, s.V), glm::dot(q, s.N)); };
  for (const ScreenTri& t : tris) {
    const vec3 a = local(t.p[0]), b = local(t.p[1]), c = local(t.p[2]);
    const vec3 n = glm::cross(b - a, c - a);
    const float l = glm::length(n);
    if (l < 1e-12f || (t.glass && std::fabs(n.z) / l < 0.45f)) continue;   // (the side windows stand across)
    if (std::min({a.z, b.z, c.z}) < -0.30f || (t.glass && std::max({a.z, b.z, c.z}) > 0.22f)) continue;
    raster(a, b, c, t.glass ? s.h : s.over);
  }
  // its even curve: what is measured of it, without the odd ones out
  size_t n = 0;
  for (int round = 0; round < 3; round++) {
    std::array<std::array<double, 7>, 6> m{};
    n = 0;
    for (int j = 0; j < NV; j++) for (int i = 0; i < NU; i++) {
      const float u = U0 + CELL * float(i), v = V0 + CELL * float(j);
      if (!s.seen(i, j) || v > s.len * 0.94f || v < -0.1f) continue;
      const float h = s.h[Glass::at(i, j)];
      if (round && std::fabs(h - s.smooth(u, v)) > (round == 1 ? 0.05f : 0.02f)) continue;
      const auto b = Glass::base(u, v);
      for (size_t a = 0; a < 6; a++) { for (size_t c = 0; c < 6; c++) m[a][c] += b[a] * b[c]; m[a][6] += b[a] * double(h); }
      n++;
    }
    if (n < 60) break;
    for (size_t a = 0; a < 6; a++) m[a][a] += 1e-6 * double(n);
    if (!solve6(m, s.fit)) { n = 0; break; }
  }
  if (n < 60) { SL_WARN("wipers: %s has no windscreen to measure (%zu places)", car.c_str(), n); return nullptr; }
  double worst = 0;
  for (int j = 0; j < NV; j++) for (int i = 0; i < NU; i++) {
    float& h = s.h[Glass::at(i, j)];
    if (h < -1) continue;
    const double e = std::fabs(h - s.smooth(U0 + CELL * float(i), V0 + CELL * float(j)));
    if (e > 0.03) h = -9; else if (s.seen(i, j)) worst = std::max(worst, e);
  }
  // where you see it: its foot, its head, its driver's side
  auto footAt = [&](float u) {
    const int i = std::clamp(int(std::lround((u - U0) / CELL)), 0, NU - 1);
    for (int j = 0; j + 3 < NV; j++) if (s.seen(i, j) && s.seen(i, j + 1) && s.seen(i, j + 2)) return V0 + CELL * (float(j) - 0.5f);
    return 9.f;
  };
  auto headAt = [&](float u) {
    const int i = std::clamp(int(std::lround((u - U0) / CELL)), 0, NU - 1);
    for (int j = NV - 1; j > 2; j--) if (V0 + CELL * float(j) < s.len * 0.97f && s.seen(i, j) && s.seen(i, j - 1)) return V0 + CELL * (float(j) + 0.5f);
    return -9.f;
  };
  const float v0 = footAt(0.0f) + 0.08f;
  float left = 0, right = 0;
  for (int i = 0; i < NU; i++) { const float u = U0 + CELL * float(i); bool any = false; for (int k = 0; k < 7 && !any; k++) any = s.seenAt(u, v0 + CELL * float(k)) && s.seenAt(u, v0 + CELL * float(k + 1)) && s.seenAt(u, v0 + CELL * float(k + 2)); if (any) { left = std::max(left, u); right = std::min(right, u); } }
  if (left < 0.35f || right > -0.35f) { SL_WARN("wipers: %s's windscreen is too narrow (%.2f .. %.2f)", car.c_str(), double(right), double(left)); return nullptr; }
  auto w = std::make_shared<WiperSet>();
  // (how steeply the glass turns away to the side there: a blade there stood off it, bent like a banana: the Huracan)
  auto bend = [&](float u, float v) { return std::fabs(float(s.smooth(u + 0.02f, v) - s.smooth(u - 0.02f, v))) / 0.04f; };
  auto foot2 = [&](float u) { float f = footAt(u); for (float d = CELL; f > 1 && d < 0.3f; d += CELL) f = footAt(u - d); return f; };
  {
    float pu = left - 0.10f;
    while (pu > 0.34f && bend(pu, foot2(pu) + 0.05f) > 0.42f) pu -= 0.02f;
    const float pv = foot2(pu) - 0.030f;
    const float R = std::clamp(std::min(headAt(pu - 0.14f), headAt(pu - 0.24f)) - pv - 0.06f, 0.42f, 0.70f);
    w->arm[0] = vec4(pu, pv, R - std::min(0.60f, R - 0.075f), R);
    const float qu = std::min(pu - 0.52f, 0.06f), qv = foot2(qu) - 0.045f;
    const float Q = std::clamp(std::min(qu - right - 0.05f, headAt(qu) - qv - 0.07f), 0.34f, 0.58f);
    w->arm[1] = vec4(qu, qv, Q - std::min(0.50f, Q - 0.07f), Q);
  }
  auto clear = [&](float a, float low, float side) {
    for (const vec4& q : w->arm) for (int k = 0; k <= 16; k++) {
      const float r = glm::mix(q.z + 0.03f, q.w, float(k) / 16), u = q.x - std::cos(a) * r, v = q.y + std::sin(a) * r;
      if (v < foot2(u) + low) return false;
      if (side > 0 && bend(u, v) > 0.50f) return false;
      if (side > 0) { const int j = int(std::lround((v - V0) / CELL)); float e = -1; for (int i = 0; i < NU; i++) if (s.seen(i, j)) e = std::max(e, U0 + CELL * float(i)); if (e < 0 || u > e - side || v > headAt(u - side)) return false; }
    }
    return true;
  };
  constexpr float D = 3.14159265f / 180;
  float a0 = 2 * D, a1 = 96 * D;
  // (at rest they lie in the gap under the bonnet's edge, half hidden, as in the real cars: kept wholly on the glass they
  // stood up at 30 degrees, in the middle of what you see)
  while (a0 < 30 * D && !clear(a0, -0.028f, 0)) a0 += 0.5f * D;
  while (a1 > 55 * D && !clear(a1, 0.004f, 0.025f)) a1 -= 0.5f * D;
  w->from = a0; w->sweep = a1 - a0; w->axis = s.N;
  for (size_t i = 0; i < 2; i++) w->hub[i] = s.place(w->arm[i].x, w->arm[i].y, 0);
  // the blades, each at its places along the way
  Material m;
  m.name = "wiper"; m.baseColor = vec4(1); m.metallic = 0; m.roughness = 0.52f; m.shading = 7; m.vertexColor = true; m.doubleSided = true;
  for (size_t i = 0; i < 2; i++) {
    Geo g;
    for (int k = 0; k < WiperSet::POSES; k++) {
      const size_t was = g.idx.size();
      wiper(g, s, w->arm[i], w->from + w->sweep * float(k) / float(WiperSet::POSES - 1));
      g.lods.push_back(uint32_t(g.idx.size() - was));
    }
    const auto all = buildModel(dev, {{g, m}}, car + "_wiper", false);
    for (int k = 0; k < WiperSet::POSES; k++) {
      auto one = std::make_shared<Model>(*all);
      auto& l = one->meshes[0].primitives[0].lods;
      const auto mine = l[size_t(k)];
      l = {mine};
      w->pose[i].push_back(one);
    }
  }
  // the pane the snow lands on: the glass's own outer triangles
  Geo g;
  for (const ScreenTri& t : tris) {
    if (!t.glass) continue;
    vec3 q[3];
    bool ok = true;
    for (int k = 0; k < 3; k++) { q[k] = local(t.p[k]); ok = ok && std::fabs(q[k].x) < 0.9f && q[k].y > -0.16f && q[k].y < s.len * 1.06f && q[k].z > s.smooth(q[k].x, q[k].y) - 0.0035f - 0.03f * float(smoothstep(0.55, 0.8, std::fabs(q[k].x))) && std::fabs(q[k].z - s.smooth(q[k].x, q[k].y)) < 0.04f; }
    const vec3 nn = glm::cross(q[1] - q[0], q[2] - q[0]);
    if (!ok || std::fabs(nn.z) < 0.45f * glm::length(nn)) continue;
    const uint32_t o = uint32_t(g.pos.size());
    for (int k = 0; k < 3; k++) { g.pos.push_back(t.p[k] + s.N * 0.0025f); g.nor.push_back(s.N); g.uv.push_back(vec2(q[k])); g.col.push_back(vec3(1)); }
    for (uint32_t k : {0u, 1u, 2u}) g.idx.push_back(o + k);
  }
  Material pm;
  pm.name = "snow on the windscreen"; pm.baseColor = vec4(1); pm.metallic = 0; pm.roughness = 0.6f; pm.shading = 20; pm.alpha = Material::Alpha::Blend; pm.doubleSided = true;
  pm.cabin = std::make_shared<CabinShape>();
  if (!g.empty()) w->pane = buildModel(dev, {{g, pm}}, car + "_pane", false);
  SL_INFO("wipers: %s: screen %.2f m up, %.2f .. %.2f m across, its curve within %.0f mm; blades %.2f and %.2f m, %.0f to %.0f degrees; pane %zu triangles", car.c_str(), double(headAt(0) - footAt(0)), double(right), double(left), worst * 1000,
          double(w->arm[0].w - w->arm[0].z), double(w->arm[1].w - w->arm[1].z), double(a0 / D), double(a1 / D), g.idx.size() / 3);
  return w;
}

// ---------------------------------------------------------------- at work
void Wipers::update(double dt, double snow, double kmh, bool running) {
  if (dt <= 0) return;
  const double on = std::clamp(snow, 0.0, 1.0) * (0.55 + 0.45 * std::min(1.0, kmh / 70));   // (the quicker you go the more of it you meet)
  t_ = on < 0.01 && amount_ < 0.005 ? 0 : t_ + dt;
  amount_ += (on - amount_) * (1 - std::exp(-dt / (on > amount_ ? 2.5 : 7.0)));
  if (amount_ < 0.002 && on <= 0) amount_ = 0;
  edge_ += ((on > 0.02 ? 0.35 + 0.65 * on : 0.0) - edge_) * (1 - std::exp(-dt / (on > 0.02 ? 45.0 : 60.0)));
  s_ += dt; sp_ += dt;
  if (s_ < d_) return;   // (on its way)
  if (on > 0.02) { landed_ += dt * (0.25 + on); more_ = 2; }
  // thin snow: a stroke every few seconds; thick: one after the other
  const double rest = on > 0.02 ? 4.6 * (1 - smoothstep(0.04, 0.62, on)) : 1.6;
  const bool want = running && (on > 0.02 ? landed_ > (n_ ? 0.0 : 0.35) && s_ > d_ + rest : more_ > 0 && amount_ > 0.01 && s_ > d_ + rest);
  if (!want) return;
  if (on <= 0.02) more_--;
  sp_ = s_; dp_ = d_;
  s_ = 0; d_ = lerp(1.45, 1.02, smoothstep(0.25, 0.8, on)); n_++;
  static const bool say = std::getenv("SKI_LEGACY_WIPELOG") != nullptr;
  if (say) SL_INFO("[wipers] stroke %d, %.2f s long, %.2f s after the last, snow %.2f, %.0f km/h", n_, d_, sp_ - dp_, snow, kmh);
}

double Wipers::at() const { return s_ >= d_ ? 0 : 0.5 - 0.5 * std::cos(6.283185307179586 * s_ / d_); }

void Wipers::settle(double snow) { for (int i = 0; i < 60 * 40; i++) update(1 / 60.0, snow, 50, true); }

void Wipers::draw(Renderer& r, const WiperSet& w, const glm::dmat4& M) const {
  const dvec3 at0(M[3]);
  const glm::dmat4 L = glm::translate(glm::dmat4(1), -at0) * M;
  const double k = at() * (WiperSet::POSES - 1);
  const int i = std::clamp(int(std::lround(k)), 0, WiperSet::POSES - 1);
  const float rest = float((k - i) / (WiperSet::POSES - 1)) * w.sweep;
  for (size_t q = 0; q < 2; q++) {
    // (between two places: turned the rest of the way about its pivot; the angle grows from the passenger's side up)
    const mat4 T = mat4(L) * glm::translate(mat4(1), w.hub[q]) * glm::rotate(mat4(1), -rest, w.axis) * glm::translate(mat4(1), -w.hub[q]);
    r.submitModel(*w.pose[q][size_t(i)], at0, T, nullptr, false);
  }
  if (!w.pane || (amount_ < 0.005 && edge_ < 0.02)) return;
  for (Material& m : w.pane->materials) {
    auto c = std::make_shared<CabinShape>();
    c->a = w.arm[0]; c->b = w.arm[1];
    c->c = vec4(w.from, w.sweep, float(std::min(s_, 900.0)), float(std::min(sp_, 900.0)));
    c->d = vec4(float(d_), float(dp_), float(std::fmod(t_, 3600.0)), float(amount_));
    m.cabin = c;
    m.cab = vec4(float(edge_), 0, 0, 0);
  }
  r.submitModel(*w.pane, at0, mat4(L), nullptr, false);
}

} // namespace sl
