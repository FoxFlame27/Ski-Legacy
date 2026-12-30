#include "game/room_kit.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "gfx/gfx.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <future>

namespace sl {

namespace {
constexpr int N = int(Surf::Count);
constexpr float PIf = 3.14159265f;

// ---------------------------------------------------------------- the surfaces' maps
struct Map { int w = 0, h = 0; std::vector<uint8_t> px; };
struct Maps { std::array<Map, size_t(N)> base, nrm; };

// how much of the room one repeat of a map covers (m, across and along the grain)
vec2 tileOf(Surf s) {
  switch (s) {
    case Surf::Plaster: return vec2(1.1f);
    case Surf::Oak: return vec2(0.62f, 1.24f);
    case Surf::Planks: return vec2(1.6f, 3.2f);
    case Surf::Lino: return vec2(1.9f);
    case Surf::Cloth: case Surf::Shade: return vec2(0.09f);
    case Surf::Hide: return vec2(0.28f);
    case Surf::Board: return vec2(0.6f);
    default: return vec2(1);
  }
}

float hashf(int x, int y, int s) {
  uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(s) * 2246822519u;
  h = (h ^ (h >> 13)) * 1274126177u;
  h ^= h >> 16;
  return float(h & 0xffffffu) / 16777216.f;
}
// value noise that repeats after pu x pv cells, 0..1
float vnoise(float x, float y, int pu, int pv, int s) {
  const float fx = std::floor(x), fy = std::floor(y);
  const int x0 = ((int(fx) % pu) + pu) % pu, y0 = ((int(fy) % pv) + pv) % pv, x1 = (x0 + 1) % pu, y1 = (y0 + 1) % pv;
  float tx = x - fx, ty = y - fy;
  tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
  const float a = hashf(x0, y0, s), b = hashf(x1, y0, s), c = hashf(x0, y1, s), d = hashf(x1, y1, s);
  return (a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty;
}
float fbm(float u, float v, int cu, int cv, int oct, int s) {
  float sum = 0, amp = 0.5f, all = 0;
  for (int i = 0; i < oct; i++) {
    sum += amp * vnoise(u * float(cu), v * float(cv), cu, cv, s + i * 17);
    all += amp; amp *= 0.5f; cu *= 2; cv *= 2;
  }
  return sum / all;
}
float sstep(float a, float b, float x) { const float t = std::clamp((x - a) / (b - a), 0.f, 1.f); return t * t * (3 - 2 * t); }
uint8_t b8(float v) { return uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); }

// k: how steep a full step of the relief between two texels is
Map normals(const std::vector<float>& H, int w, int h, float k) {
  Map m; m.w = w; m.h = h; m.px.resize(size_t(w) * size_t(h) * 4);
  auto at = [&](int x, int y) { return H[size_t((y + h) % h) * size_t(w) + size_t((x + w) % w)]; };
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    vec3 n(-(at(x + 1, y) - at(x - 1, y)) * k, -(at(x, y + 1) - at(x, y - 1)) * k, 1);
    n = glm::normalize(n);
    uint8_t* q = &m.px[(size_t(y) * size_t(w) + size_t(x)) * 4];
    q[0] = b8(n.x * 0.5f + 0.5f); q[1] = b8(n.y * 0.5f + 0.5f); q[2] = b8(n.z * 0.5f + 0.5f); q[3] = 255;
  }
  return m;
}

// a surface's two maps from one function: its colour (sRGB) and its relief (0..1) at u, v
template <class F> void paint(Maps& M, Surf s, int w, int h, float k, F f) {
  Map& m = M.base[size_t(s)];
  m.w = w; m.h = h; m.px.resize(size_t(w) * size_t(h) * 4);
  std::vector<float> H(size_t(w) * size_t(h));
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    vec3 c(1); float r = 0;
    f((float(x) + 0.5f) / float(w), (float(y) + 0.5f) / float(h), c, r);
    const size_t i = size_t(y) * size_t(w) + size_t(x);
    uint8_t* q = &m.px[i * 4];
    q[0] = b8(c.x); q[1] = b8(c.y); q[2] = b8(c.z); q[3] = 255;
    H[i] = r;
  }
  M.nrm[size_t(s)] = normals(H, w, h, k);
}

// oak across u (0.62 m) and along v (1.24 m): the year rings cut into long flames, fine streaks, the open pores
void oak(float u, float v, vec3& c, float& r) {
  const float bow = fbm(u, v, 3, 2, 3, 5), rings = 0.5f + 0.5f * std::sin(2 * PIf * (u * 9 + bow * 5.2f));
  const float streak = fbm(u, v, 90, 3, 3, 21), broad = fbm(u, v, 9, 1, 2, 33);
  const float pore = sstep(0.70f, 0.84f, vnoise(u * 256, v * 26, 256, 26, 44)) * (0.45f + 0.55f * rings);
  const float t = std::clamp(0.42f * rings + 0.42f * streak + 0.28f * broad - 0.08f, 0.f, 1.f);
  c = glm::mix(vec3(0.845f, 0.700f, 0.520f), vec3(0.690f, 0.520f, 0.345f), t);
  c *= 1 - 0.20f * pore;
  r = 0.55f + 0.18f * (1 - t) - 0.5f * pore + 0.06f * streak;
}

std::shared_ptr<Maps> drawMaps() {
  auto out = std::make_shared<Maps>();
  Maps& M = *out;
  paint(M, Surf::Plaster, 512, 512, 1.5f, [](float u, float v, vec3& c, float& r) {
    // (a roller's fine orange peel over a wall that is not quite even)
    const float peel = fbm(u, v, 64, 64, 2, 1), low = fbm(u, v, 3, 3, 4, 9);
    c = vec3(0.945f, 0.945f, 0.94f) * (0.955f + 0.055f * low + 0.025f * (peel - 0.5f));
    r = peel * 0.55f + low * 0.9f;
  });
  paint(M, Surf::Oak, 512, 1024, 0.9f, [](float u, float v, vec3& c, float& r) { oak(u, v, c, r); });
  paint(M, Surf::Planks, 1024, 1024, 2.6f, [](float u, float v, vec3& c, float& r) {
    // (eight boards across, each cut from another part of the log, their ends staggered)
    const float bu = u * 8; const int b = std::min(7, int(bu));
    const float at = v + hashf(b, 3, 7), cut = at * 1.0f - std::floor(at);
    const int piece = cut < 0.56f ? 0 : 1;
    const float fu = bu - float(b), end = piece ? std::min(cut - 0.56f, 1 - cut) : std::min(cut, 0.56f - cut);
    float x = fu * 0.32f + hashf(b, piece, 11); x -= std::floor(x);
    float y = v * 2 + hashf(b, piece, 12); y -= std::floor(y);
    oak(x, y, c, r);
    c *= (0.86f + 0.22f * hashf(b, piece, 13)) * vec3(1.0f, 0.985f, 0.96f);
    const float gap = std::min(std::min(fu, 1 - fu) * 0.2f, end * 3.2f);   // (m from the board's edge)
    const float g = sstep(0.0006f, 0.0032f, gap);
    c *= 0.34f + 0.66f * g;
    r = r * 0.35f + 0.65f * sstep(0.0f, 0.006f, gap);
  });
  paint(M, Surf::Lino, 512, 512, 0.5f, [](float u, float v, vec3& c, float& r) {
    // (marbled: streaks drawn out and folded into one another)
    const float a = fbm(u, v, 3, 3, 4, 50), b = fbm(u, v, 4, 4, 4, 61);
    // (fine and quiet: broad dark streaks read as camouflage from the bed)
    const float w1 = fbm(u + 0.12f * a, v + 0.09f * b, 26, 14, 4, 70), w2 = fbm(u + 0.08f * b, v - 0.10f * a, 48, 22, 3, 83), sp = hashf(int(u * 512), int(v * 512), 90);
    c = vec3(0.86f, 0.845f, 0.80f);
    c = glm::mix(c, vec3(0.905f, 0.893f, 0.855f), sstep(0.46f, 0.72f, w1));
    c = glm::mix(c, vec3(0.80f, 0.785f, 0.74f), sstep(0.50f, 0.76f, w2) * 0.7f);
    c *= 0.975f + 0.05f * sp;
    r = 0.5f + 0.25f * fbm(u, v, 40, 40, 2, 95);
  });
  paint(M, Surf::Cloth, 256, 256, 2.2f, [](float u, float v, vec3& c, float& r) {
    // (a plain weave, 36 threads across: over, under)
    const float x = u * 36, y = v * 36; const int ix = int(x), iy = int(y);
    const float fx = x - float(ix) - 0.5f, fy = y - float(iy) - 0.5f;
    const float warp = std::cos(fx * PIf) * (0.62f + 0.38f * std::cos((y + float(ix & 1)) * PIf)), weft = std::cos(fy * PIf) * (0.62f - 0.38f * std::cos((x + float(iy & 1)) * PIf));
    const float h = std::max(warp, weft), slub = 0.5f * hashf(ix, 0, 3) + 0.5f * hashf(0, iy, 4);
    c = vec3(0.80f + 0.16f * h + 0.05f * (slub - 0.5f));
    r = h;
  });
  paint(M, Surf::Hide, 256, 256, 1.3f, [](float u, float v, vec3& c, float& r) {
    // (the grain: small cells with creases between them)
    const float x = u * 34, y = v * 34; const int ix = int(x), iy = int(y);
    float d1 = 9, d2 = 9;
    for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
      const int cx = ((ix + i) % 34 + 34) % 34, cy = ((iy + j) % 34 + 34) % 34;
      const float d = std::hypot(float(ix + i) + hashf(cx, cy, 5) - x, float(iy + j) + hashf(cx, cy, 6) - y);
      if (d < d1) { d2 = d1; d1 = d; } else if (d < d2) d2 = d;
    }
    r = sstep(0.0f, 0.32f, d2 - d1);
    c = vec3(0.90f + 0.07f * r) * (0.965f + 0.05f * fbm(u, v, 4, 4, 3, 7));
  });
  paint(M, Surf::Board, 512, 512, 1.8f, [](float u, float v, vec3& c, float& r) {
    // (a mineral fibre tile lying in its grid of white steel: worm-eaten fissures, pinholes)
    const float e = std::min(std::min(u, 1 - u), std::min(v, 1 - v)) * 0.6f;   // (m from the tile's edge)
    if (e < 0.011f) { c = vec3(0.93f); r = 1; return; }
    const float f = std::fabs(fbm(u, v, 22, 22, 3, 15) - 0.5f), mask = sstep(0.50f, 0.62f, fbm(u, v, 14, 14, 2, 27));
    const float worm = (1 - sstep(0.008f, 0.022f, f)) * mask, x = u * 90, y = v * 90;
    const float hx = float(int(x)) + 0.25f + 0.5f * hashf(int(x), int(y), 31), hy = float(int(y)) + 0.25f + 0.5f * hashf(int(x), int(y), 32);
    const float hole = hashf(int(x), int(y), 33) > 0.62f ? 1 - sstep(0.10f, 0.22f, std::hypot(x - hx, y - hy)) : 0.f;
    const float lip = sstep(0.011f, 0.019f, e);
    c = vec3(0.915f, 0.91f, 0.895f) * (1 - 0.28f * worm - 0.34f * hole) * (0.72f + 0.28f * lip);
    r = 0.35f + 0.35f * lip - 0.30f * worm - 0.30f * hole + 0.05f * fbm(u, v, 60, 60, 2, 41);
  });
  paint(M, Surf::Leaf, 128, 256, 1.6f, [](float u, float v, vec3& c, float& r) {
    // (the midrib, side veins running forward from it)
    const float x = std::fabs(u - 0.5f) * 2, vein = v * 9 - x * 1.7f, fv = std::fabs(vein - std::floor(vein) - 0.5f);
    const float rib = 1 - sstep(0.02f, 0.07f, x), side = (1 - sstep(0.03f, 0.10f, fv)) * (1 - 0.6f * x);
    const float mott = fbm(u, v, 5, 9, 3, 71);
    c = glm::mix(vec3(0.80f, 0.86f, 0.74f), vec3(0.98f, 0.99f, 0.86f), std::clamp(rib * 0.9f + side * 0.35f, 0.f, 1.f)) * (0.86f + 0.2f * mott);
    r = 0.5f + 0.3f * std::sqrt(x) - 0.35f * rib - 0.2f * side;
  });
  {   // the rug: hand-knotted wool, two borders, a field of diamonds
    const int W = 512, H = 768;
    Canvas2D g(W, H, nullptr);
    g.fillStyle("#d8cbb2"); g.fillRect(0, 0, W, H);
    g.fillStyle("#3c4046"); g.fillRect(16, 16, W - 32, H - 32);
    g.fillStyle("#d8cbb2"); g.fillRect(34, 34, W - 68, H - 68);
    g.fillStyle("#8d3b2c"); g.fillRect(42, 42, W - 84, H - 84);
    g.fillStyle("#cdbfa3"); g.fillRect(84, 84, W - 168, H - 168);
    auto dia = [&](float x, float y, float rx, float ry, const char* c) { g.fillStyle(c); g.beginPath(); g.moveTo(x, y - ry); g.lineTo(x + rx, y); g.lineTo(x, y + ry); g.lineTo(x - rx, y); g.closePath(); g.fill(); };
    for (int i = 0; i < 9; i++) for (float x : {63.f, float(W) - 63.f}) dia(x, 84 + 75.f * float(i), 13, 24, i % 2 ? "#d8cbb2" : "#c79a4a");
    for (int i = 0; i < 6; i++) for (float y : {63.f, float(H) - 63.f}) dia(100 + 62.f * float(i), y, 24, 13, i % 2 ? "#d8cbb2" : "#c79a4a");
    for (int j = 0; j < 5; j++) for (int i = 0; i < 3; i++) {
      const float x = 153 + 103.f * float(i), y = 160 + 112.f * float(j);
      dia(x, y, 48, 54, "#3c4046"); dia(x, y, 36, 41, "#cdbfa3"); dia(x, y, 24, 28, (i + j) % 2 ? "#8d3b2c" : "#5d6f78"); dia(x, y, 9, 11, "#d8cbb2");
    }
    const std::vector<uint8_t>& px = g.pixels();
    paint(M, Surf::Rug, W, H, 1.5f, [&px, W, H](float u, float v, vec3& c, float& r) {
      const int x = std::min(W - 1, int(u * float(W))), y = std::min(H - 1, int((1 - v) * float(H)));
      const uint8_t* q = &px[(size_t(y) * size_t(W) + size_t(x)) * 4];
      const float knot = hashf(x / 2, y / 2, 8), wool = fbm(u, v, 6, 9, 3, 19), row = 0.5f + 0.5f * std::sin(v * float(H) * PIf / 2);
      c = vec3(float(q[0]), float(q[1]), float(q[2])) / 255.f * (0.80f + 0.16f * knot + 0.12f * wool);
      r = 0.6f * knot + 0.3f * row;
    });
  }
  return out;
}
std::shared_future<std::shared_ptr<Maps>>& mapsReady() {
  static std::shared_future<std::shared_ptr<Maps>> f = std::async(std::launch::async, drawMaps).share();
  return f;
}

struct Uploaded { gfx::Device* dev = nullptr; std::array<gfx::Texture, size_t(N)> base{}, nrm{}; };
const Uploaded& uploaded(gfx::Device& dev) {
  static Uploaded U;
  if (U.dev == &dev) return U;
  U = Uploaded{}; U.dev = &dev;
  const std::string tag = dev.memTag("rooms");
  const std::shared_ptr<Maps> M = mapsReady().get();
  for (int i = 0; i < N; i++) {
    const Map &b = M->base[size_t(i)], &n = M->nrm[size_t(i)];
    if (!b.w) continue;
    gfx::TextureDesc d;
    d.width = b.w; d.height = b.h; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.anisotropy = 8;
    U.base[size_t(i)] = dev.createTexture(d, b.px.data());
    d.format = gfx::TexFormat::RGBA8;
    U.nrm[size_t(i)] = dev.createTexture(d, n.px.data());
  }
  U.base[size_t(Surf::Shade)] = U.base[size_t(Surf::Cloth)];
  dev.memTag(tag);
  return U;
}

// ---------------------------------------------------------------- helpers of the shapes
// each stretch of an outline's normals at its two ends: smooth where it turns gently, sharp at its edges
void outlineNormals(const std::vector<vec2>& p, bool closed, std::vector<vec2>& n0, std::vector<vec2>& n1) {
  const size_t n = p.size(), m = closed ? n : n - 1;
  std::vector<vec2> e(m);
  for (size_t k = 0; k < m; k++) { const vec2 d = p[(k + 1) % n] - p[k]; const float l = glm::length(d); e[k] = l > 1e-7f ? vec2(d.y, -d.x) / l : vec2(0); }
  n0 = n1 = e;
  for (size_t k = 0; k < m; k++) {
    if (k + 1 == m && !closed) break;
    const size_t j = (k + 1) % m;
    if (glm::dot(e[k], e[j]) < 0.70f) continue;
    const vec2 a = glm::normalize(e[k] + e[j]);
    n1[k] = a; n0[j] = a;
  }
}
uint32_t vert(Geo& g, const vec3& p, const vec3& n, const vec2& t) { g.pos.push_back(p); g.nor.push_back(n); g.uv.push_back(t); return uint32_t(g.pos.size() - 1); }
void face(Geo& g, uint32_t a, uint32_t b, uint32_t c, uint32_t d) { g.idx.insert(g.idx.end(), {a, b, c, a, c, d}); }
vec3 anyNormal(const vec3& t) { return glm::normalize(glm::cross(t, std::fabs(t.y) < 0.9f ? vec3(0, 1, 0) : vec3(1, 0, 0))); }
float rnd(unsigned& s) { s = s * 1664525u + 1013904223u; return float((s >> 8) & 0xffffffu) / 16777216.f; }
} // namespace

RoomKit::RoomKit(gfx::Device& dev, const FontSet* fonts, int artW, int artH) : dev_(dev), art_(std::make_unique<Canvas2D>(artW, artH, fonts)), geo_(size_t(N) * 2) {}
RoomKit::~RoomKit() = default;
void RoomKit::prepare() { mapsReady(); }

mat4 RoomKit::at(float x, float y, float z, float yaw, float pitch, float roll) {
  mat4 m = glm::translate(mat4(1), vec3(x, y, z));
  if (yaw != 0) m = glm::rotate(m, yaw, vec3(0, 1, 0));
  if (pitch != 0) m = glm::rotate(m, pitch, vec3(1, 0, 0));
  if (roll != 0) m = glm::rotate(m, roll, vec3(0, 0, 1));
  return m;
}

void RoomKit::put(Surf s, Geo g, const vec3& colour, const mat4& M) {
  if (g.empty()) return;
  g.transform(M);
  const vec2 t = tileOf(s);
  vec2 off(0);
  if (s == Surf::Oak) {   // (no two pieces from the same spot of the log)
    const vec3 c = (g.pos.front() + g.pos.back()) * 7.31f;
    off = vec2(hashf(int(c.x * 10), int(c.y * 10), 3), hashf(int(c.z * 10), int(c.y * 10), 4));
  }
  g.uv.resize(g.pos.size(), vec2(0));
  for (vec2& q : g.uv) q = q / t + off;
  if (g.col.size() == g.pos.size()) { for (vec3& c : g.col) c *= colour; }
  else g.col.assign(g.pos.size(), colour);
  bool small = s != Surf::Print && s != Surf::Screen;
  if (small) {
    vec3 mn(1e9f), mx(-1e9f);
    for (const vec3& p : g.pos) { mn = glm::min(mn, p); mx = glm::max(mx, p); }
    small = glm::length(mx - mn) < SMALL;
  }
  geo_[size_t(s) + (small ? size_t(N) : 0)].append(g);
}

vec4 RoomKit::space(int w, int h) {
  const int W = art_->width();
  if (artX_ + w > W) { artX_ = 0; artY_ += artRow_ + 4; artRow_ = 0; }
  if (artY_ + h > art_->height()) SL_WARN("room kit: the art canvas is full (%d x %d at %d)", w, h, artY_);
  const vec4 r{float(artX_), float(artY_), float(w), float(h)};
  artX_ += w + 4; artRow_ = std::max(artRow_, h);
  return r;
}

void RoomKit::picture(Surf s, const vec4& r, float w, float h, const mat4& M) {
  const float W = float(art_->width()), H = float(art_->height()), e = 0.5f;
  const float u0 = (r.x + e) / W, u1 = (r.x + r.z - e) / W, v0 = 1 - (r.y + r.w - e) / H, v1 = 1 - (r.y + e) / H;
  Geo g;
  const vec3 n(0, 0, 1);
  const uint32_t a = vert(g, vec3(-w / 2, -h / 2, 0), n, vec2(u0, v0)), b = vert(g, vec3(w / 2, -h / 2, 0), n, vec2(u1, v0)), c = vert(g, vec3(w / 2, h / 2, 0), n, vec2(u1, v1)), d = vert(g, vec3(-w / 2, h / 2, 0), n, vec2(u0, v1));
  face(g, a, b, c, d);
  put(s, std::move(g), vec3(1), M);
}

std::shared_ptr<Model> RoomKit::build(const std::string& name) { return merge(name, 0); }
std::shared_ptr<Model> RoomKit::buildSmall(const std::string& name) { return merge(name, size_t(N)); }

std::shared_ptr<Model> RoomKit::merge(const std::string& name, size_t from) {
  const Uploaded& U = uploaded(dev_);
  gfx::Texture art{};
  if (!geo_[from + size_t(Surf::Print)].empty() || !geo_[from + size_t(Surf::Screen)].empty()) {
    const int W = art_->width(), H = art_->height();
    const std::vector<uint8_t>& px = art_->pixels();
    std::vector<uint8_t> flip(px.size());
    for (int y = 0; y < H; y++) std::memcpy(&flip[size_t(y) * size_t(W) * 4], &px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4);
    gfx::TextureDesc d;
    d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.anisotropy = 8; d.wrap = gfx::Wrap::Clamp;
    art = dev_.createTexture(d, flip.data());
  }
  std::vector<std::pair<Geo, Material>> parts;
  size_t tris = 0;
  for (int i = 0; i < N; i++) {
    Geo& g = geo_[from + size_t(i)];
    if (g.empty()) continue;
    Material m;
    m.metallic = 0; m.roughness = 0.5f; m.vertexColor = true; m.shading = 3;
    m.doubleSided = true;   // (thin things, seen from both sides: cloth, leaves, plates)
    m.baseTex = U.base[size_t(i)]; m.normalTex = U.nrm[size_t(i)];
    switch (Surf(i)) {
      case Surf::Plaster: m.roughness = 0.93f; m.normalScale = 0.8f; break;
      case Surf::Satin: m.roughness = 0.40f; break;
      case Surf::Oak: m.roughness = 0.52f; m.normalScale = 0.7f; break;
      case Surf::Planks: m.roughness = 0.50f; break;
      case Surf::Lino: m.roughness = 0.38f; m.normalScale = 0.5f; break;
      case Surf::Steel: m.roughness = 0.34f; m.metallic = 0.6f; break;
      case Surf::Plastic: m.roughness = 0.52f; break;
      case Surf::Cloth: m.roughness = 0.95f; break;
      case Surf::Hide: m.roughness = 0.52f; m.normalScale = 0.7f; break;
      case Surf::Board: m.roughness = 0.95f; break;
      case Surf::Print: m.roughness = 0.62f; m.baseTex = art; break;
      case Surf::Screen: m.baseColor = vec4(0.02f, 0.02f, 0.02f, 1); m.roughness = 0.22f; m.emissiveTex = art; m.emissive = vec3(screenGlow); break;
      case Surf::Lamp: m.roughness = 0.6f; m.emissive = vec3(1.0f, 0.90f, 0.76f) * lampGlow; break;
      case Surf::Shade: m.roughness = 0.9f; m.emissive = vec3(1.0f, 0.70f, 0.40f) * (lampGlow * 0.17f); break;
      case Surf::Leaf: m.roughness = 0.46f; break;
      case Surf::Rug: m.roughness = 0.97f; break;
      case Surf::Glass: m.baseColor = vec4(0.80f, 0.90f, 0.92f, 0.13f); m.roughness = 0.05f; m.alpha = Material::Alpha::Blend; m.shading = 0; break;
      default: break;
    }
    tris += g.idx.size() / 3;
    parts.push_back({std::move(g), m});
    g = Geo{};
  }
  if (parts.empty()) return nullptr;
  SL_INFO("%s: %zu surfaces, %zu triangles", name.c_str(), parts.size(), tris);
  return buildModel(dev_, parts, name);
}

// ---------------------------------------------------------------- shapes
Geo RoomKit::block(vec3 s, float r, int seg) {
  Geo g;
  const vec3 h = s * 0.5f;
  r = std::clamp(r, 0.0002f, std::min(h.x, std::min(h.y, h.z)) * 0.98f);
  const int lng = h.x >= h.y && h.x >= h.z ? 0 : h.y >= h.z ? 1 : 2;   // (the grain runs along the longest side)
  auto line = [&](float H) {
    std::vector<float> t;
    for (int k = 0; k <= seg; k++) t.push_back(-(H - r) - r * std::tan((1 - float(k) / float(seg)) * PIf / 4));
    for (int k = 0; k <= seg; k++) t.push_back(H - r + r * std::tan(float(k) / float(seg) * PIf / 4));
    return t;
  };
  for (int a = 0; a < 3; a++) for (int sg = -1; sg <= 1; sg += 2) {
    const int b = (a + 1) % 3, c = (a + 2) % 3;
    const std::vector<float> tb = line(h[b]), tc = line(h[c]);
    const uint32_t base = uint32_t(g.pos.size()), n = uint32_t(tb.size());
    for (float vc : tc) for (float vb : tb) {
      vec3 p(0); p[a] = float(sg) * h[a]; p[b] = vb; p[c] = vc;
      const vec3 q = glm::clamp(p, -(h - r), h - r), d = glm::normalize(p - q);
      vert(g, q + d * r, d, lng == b ? vec2(vc, vb) : vec2(vb, vc));
    }
    for (uint32_t j = 0; j + 1 < n; j++) for (uint32_t i = 0; i + 1 < n; i++) {
      const uint32_t p0 = base + j * n + i;
      if (sg > 0) face(g, p0, p0 + 1, p0 + n + 1, p0 + n); else face(g, p0, p0 + n, p0 + n + 1, p0 + 1);
    }
  }
  return g;
}

std::vector<vec2> RoomKit::roundRect(float w, float h, float r, int n) {
  std::vector<vec2> p;
  r = std::min(r, std::min(w, h) * 0.499f);
  const vec2 c[4] = {{w / 2 - r, -h / 2 + r}, {w / 2 - r, h / 2 - r}, {-w / 2 + r, h / 2 - r}, {-w / 2 + r, -h / 2 + r}};
  for (int k = 0; k < 4; k++) for (int i = 0; i <= n; i++) {
    const float a = -PIf / 2 + PIf / 2 * (float(k) + float(i) / float(n));
    p.push_back(c[k] + r * vec2(std::cos(a), std::sin(a)));
  }
  return p;
}

Geo RoomKit::plate(const std::vector<vec2>& o, float t, float bevel) {
  Geo g;
  const size_t n = o.size();
  std::vector<vec2> n0, n1, in(n);
  outlineNormals(o, true, n0, n1);
  vec2 mn(1e9f), mx(-1e9f);
  for (const vec2& p : o) { mn = glm::min(mn, p); mx = glm::max(mx, p); }
  const bool tall = mx.y - mn.y >= mx.x - mn.x;
  auto uv = [&](const vec2& p) { return tall ? p : vec2(p.y, p.x); };
  bevel = std::min(bevel, t * 0.49f);
  for (size_t i = 0; i < n; i++) in[i] = o[i] - bevel * glm::normalize(n1[(i + n - 1) % n] + n0[i] + vec2(1e-6f));
  const std::vector<uint32_t> tri = triangulate(in);
  for (int s = -1; s <= 1; s += 2) {
    const float z = float(s) * t / 2, ze = float(s) * (t / 2 - bevel);
    const uint32_t b = uint32_t(g.pos.size());
    for (const vec2& p : in) vert(g, vec3(p, z), vec3(0, 0, float(s)), uv(p));
    for (uint32_t i : tri) g.idx.push_back(b + i);
    for (size_t i = 0; i < n; i++) {
      const size_t j = (i + 1) % n;
      face(g, vert(g, vec3(in[i], z), vec3(0, 0, float(s)), uv(in[i])), vert(g, vec3(in[j], z), vec3(0, 0, float(s)), uv(in[j])), vert(g, vec3(o[j], ze), vec3(n1[i], 0), uv(o[j])), vert(g, vec3(o[i], ze), vec3(n0[i], 0), uv(o[i])));
    }
  }
  float l = 0;
  for (size_t i = 0; i < n; i++) {
    const size_t j = (i + 1) % n;
    const float d = glm::length(o[j] - o[i]), z = t / 2 - bevel;
    face(g, vert(g, vec3(o[i], -z), vec3(n0[i], 0), vec2(-z, l)), vert(g, vec3(o[j], -z), vec3(n1[i], 0), vec2(-z, l + d)), vert(g, vec3(o[j], z), vec3(n1[i], 0), vec2(z, l + d)), vert(g, vec3(o[i], z), vec3(n0[i], 0), vec2(z, l)));
    l += d;
  }
  return g;
}

Geo RoomKit::lathe(const std::vector<vec2>& p, int seg) {
  Geo g;
  if (p.size() < 2) return g;
  std::vector<vec2> n0, n1;
  outlineNormals(p, false, n0, n1);
  float rm = 0, l = 0;
  for (const vec2& q : p) rm = std::max(rm, q.x);
  for (size_t k = 0; k + 1 < p.size(); k++) {
    const float d = glm::length(p[k + 1] - p[k]);
    const uint32_t b = uint32_t(g.pos.size());
    for (int i = 0; i <= seg; i++) {
      const float a = 2 * PIf * float(i) / float(seg), c = std::cos(a), s = std::sin(a), u = a * rm;
      vert(g, vec3(c * p[k].x, p[k].y, s * p[k].x), vec3(c * n0[k].x, n0[k].y, s * n0[k].x), vec2(u, l));
      vert(g, vec3(c * p[k + 1].x, p[k + 1].y, s * p[k + 1].x), vec3(c * n1[k].x, n1[k].y, s * n1[k].x), vec2(u, l + d));
    }
    for (int i = 0; i < seg; i++) { const uint32_t q = b + uint32_t(i) * 2; face(g, q, q + 1, q + 3, q + 2); }
    l += d;
  }
  return g;
}

Geo RoomKit::tube(const std::vector<vec3>& in, float r, int sides, bool closed) {
  Geo g;
  std::vector<vec3> p;
  for (const vec3& q : in) if (p.empty() || glm::length(q - p.back()) > 1e-5f) p.push_back(q);
  if (closed && p.size() > 2 && glm::length(p.front() - p.back()) < 1e-5f) p.pop_back();
  const size_t n = p.size();
  if (n < 2) return g;
  auto tangent = [&](size_t i) {
    const vec3 a = i > 0 ? p[i] - p[i - 1] : closed ? p[0] - p[n - 1] : p[1] - p[0], b = i + 1 < n ? p[i + 1] - p[i] : closed ? p[0] - p[n - 1] : a;
    const vec3 s = glm::normalize(a) + glm::normalize(b);
    return glm::length(s) > 1e-4f ? glm::normalize(s) : glm::normalize(b);
  };
  vec3 nn = anyNormal(tangent(0));
  float l = 0;
  uint32_t last = 0; bool have = false;
  auto ring = [&](const vec3& c, const vec3& t, float rr, float lean) {   // (lean: how far its normals turn along the path, for the round ends)
    const vec3 bb = glm::cross(t, nn);
    const uint32_t b = uint32_t(g.pos.size());
    for (int i = 0; i <= sides; i++) {
      const float a = 2 * PIf * float(i) / float(sides);
      const vec3 d = nn * std::cos(a) + bb * std::sin(a);
      vert(g, c + d * rr, glm::normalize(d * std::sqrt(std::max(0.f, 1 - lean * lean)) + t * lean), vec2(a * r, l));
    }
    if (have) for (int i = 0; i < sides; i++) { const uint32_t q = uint32_t(i); face(g, last + q, last + q + 1, b + q + 1, b + q); }
    last = b; have = true;
  };
  const int cap = r < 0.004f ? 1 : 3;   // (a thread's ends: a point)
  if (!closed) for (int k = 0; k < cap; k++) { const float a = PIf / 2 * (1 - float(k) / float(cap)); ring(p[0] - tangent(0) * (r * 0.6f * std::sin(a)), tangent(0), r * std::cos(a) + 1e-5f, -std::sin(a)); }
  for (size_t i = 0; i < n + (closed ? 1 : 0); i++) {
    const size_t k = i % n;
    const vec3 t = tangent(k);
    if (i > 0) { l += glm::length(p[k] - p[(i - 1) % n]); const vec3 q = nn - t * glm::dot(nn, t); nn = glm::length(q) > 1e-4f ? glm::normalize(q) : anyNormal(t); }
    ring(p[k], t, r, 0);
  }
  if (!closed) for (int k = 1; k <= cap; k++) { const float a = PIf / 2 * float(k) / float(cap); ring(p[n - 1] + tangent(n - 1) * (r * 0.6f * std::sin(a)), tangent(n - 1), r * std::cos(a) + 1e-5f, std::sin(a)); }
  return g;
}

std::vector<vec3> RoomKit::bend(const std::vector<vec3>& c, float R, int n) {
  std::vector<vec3> out;
  for (size_t i = 0; i < c.size(); i++) {
    if (i == 0 || i + 1 == c.size()) { out.push_back(c[i]); continue; }
    const vec3 a = c[i - 1] - c[i], b = c[i + 1] - c[i];
    const float la = glm::length(a), lb = glm::length(b), cs = std::clamp(glm::dot(a, b) / std::max(1e-6f, la * lb), -1.f, 1.f), half = std::acos(cs) / 2;
    if (half > 1.5f || half < 0.02f) { out.push_back(c[i]); continue; }
    const float T = std::min(R / std::tan(half), 0.49f * std::min(la, lb));
    const vec3 p0 = c[i] + a / la * T, p1 = c[i] + b / lb * T;
    for (int k = 0; k <= n; k++) { const float t = float(k) / float(n); out.push_back(p0 * ((1 - t) * (1 - t)) + c[i] * (2 * t * (1 - t)) + p1 * (t * t)); }
  }
  return out;
}

std::vector<vec3> RoomKit::sag(vec3 a, vec3 b, float drop, int n) {
  std::vector<vec3> p;
  for (int i = 0; i <= n; i++) { const float t = float(i) / float(n); vec3 q = glm::mix(a, b, t); q.y -= drop * 4 * t * (1 - t); p.push_back(q); }
  return p;
}

Geo RoomKit::moulding(const std::vector<vec2>& f, const std::vector<vec3>& P, const vec3& up, const vec3& room, bool closed) {
  Geo g;
  const size_t n = P.size(), m = closed ? n : n - 1;
  if (n < 2) return g;
  std::vector<vec3> dir(m), side(m);
  for (size_t i = 0; i < m; i++) { dir[i] = glm::normalize(P[(i + 1) % n] - P[i]); side[i] = glm::normalize(glm::cross(up, dir[i])); }
  if (glm::dot(side[0], room - (P[0] + P[1]) * 0.5f) < 0) for (vec3& s : side) s = -s;
  auto mitre = [&](size_t i) {   // (where the section stands at corner i)
    if (!closed && i == 0) return side[0];
    if (!closed && i == n - 1) return side[m - 1];
    const vec3 a = side[(i + m - 1) % m], b = side[i % m];
    return (a + b) / std::max(0.2f, 1 + glm::dot(a, b));
  };
  std::vector<vec2> n0, n1;
  outlineNormals(f, false, n0, n1);
  float l = 0;
  for (size_t i = 0; i < m; i++) {
    const size_t j = (i + 1) % n;
    const vec3 a = mitre(i), b = mitre(j);
    // (a curve in the path: smooth along it too)
    auto sm = [&](size_t k, bool on) { if (!on) return side[i]; const vec3 s = side[(k + m - 1) % m] + side[k % m]; return glm::dot(side[(k + m - 1) % m], side[k % m]) > 0.85f ? glm::normalize(s) : side[i]; };
    const vec3 sa = sm(i, closed || i > 0), sb = sm(j, closed || j + 1 < n);
    const float len = glm::length(P[j] - P[i]);
    float w = 0;
    for (size_t k = 0; k + 1 < f.size(); k++) {
      const float d = glm::length(f[k + 1] - f[k]);
      const uint32_t v0 = vert(g, P[i] + a * f[k].x + up * f[k].y, glm::normalize(sa * n0[k].x + up * n0[k].y + vec3(1e-9f)), vec2(w, l));
      vert(g, P[j] + b * f[k].x + up * f[k].y, glm::normalize(sb * n0[k].x + up * n0[k].y + vec3(1e-9f)), vec2(w, l + len));
      vert(g, P[j] + b * f[k + 1].x + up * f[k + 1].y, glm::normalize(sb * n1[k].x + up * n1[k].y + vec3(1e-9f)), vec2(w + d, l + len));
      vert(g, P[i] + a * f[k + 1].x + up * f[k + 1].y, glm::normalize(sa * n1[k].x + up * n1[k].y + vec3(1e-9f)), vec2(w + d, l));
      face(g, v0, v0 + 1, v0 + 2, v0 + 3);
      w += d;
    }
    l += len;
  }
  if (!closed) for (int e = 0; e < 2; e++) {   // (the two cut ends)
    const vec3 o = e ? P[n - 1] : P[0], s = e ? side[m - 1] : side[0], d = e ? dir[m - 1] : -dir[0];
    std::vector<vec2> c = f;
    if (glm::length(f.front()) > 1e-5f && glm::length(f.back()) > 1e-5f) c.push_back(vec2(0));
    const uint32_t b = uint32_t(g.pos.size());
    for (const vec2& q : c) vert(g, o + s * q.x + up * q.y, d, q);
    for (uint32_t k = 1; k + 1 < uint32_t(c.size()); k++) g.idx.insert(g.idx.end(), {b, b + k, b + k + 1});
  }
  return g;
}

Geo RoomKit::cushion(float w, float h, float d, float seed) {
  Geo g;
  constexpr int K = 18;
  auto surf = [&](float u, float v, float s) {
    const float pu = 1 - 0.07f * (1 - v * v) * u * u, pv = 1 - 0.07f * (1 - u * u) * v * v;   // (the seams drawn in between the corners)
    const float t = std::pow(std::max(0.f, 1 - std::pow(std::fabs(u), 3.2f)), 0.42f) * std::pow(std::max(0.f, 1 - std::pow(std::fabs(v), 3.2f)), 0.42f);
    const float e = std::max(std::fabs(u), std::fabs(v));
    const float fold = (0.05f * std::sin(u * 7 + v * 3 + seed) + 0.04f * std::sin(v * 9 - u * 5 + seed * 2.3f) + 0.05f * std::sin((std::fabs(u) + std::fabs(v)) * 13 + seed)) * e * t;
    return vec3(u * pu * w / 2, s * h / 2 * (t + fold), v * pv * d / 2);
  };
  for (int s = 1; s >= -1; s -= 2) {
    Geo q;
    for (int j = 0; j <= K; j++) for (int i = 0; i <= K; i++) {
      // (closer together toward the seams, where it curves most)
      const float u = std::sin((float(i) / K - 0.5f) * PIf), v = std::sin((float(j) / K - 0.5f) * PIf);
      vert(q, surf(u, v, float(s)), vec3(0, float(s), 0), vec2(u * w / 2, v * d / 2));
    }
    for (int j = 0; j < K; j++) for (int i = 0; i < K; i++) {
      const uint32_t a = uint32_t(j * (K + 1) + i), b = a + uint32_t(K + 1);
      if (s > 0) face(q, a, b, b + 1, a + 1); else face(q, a, a + 1, b + 1, b);
    }
    q.smoothNormals();
    g.append(q);
  }
  g.col.clear();
  return g;
}

Geo RoomKit::drape(float w, float h, float depth, int folds, float seed) {
  Geo g;
  const int nx = std::max(8, folds * 10), ny = 16;
  for (int j = 0; j <= ny; j++) for (int i = 0; i <= nx; i++) {
    const float s = float(i) / float(nx), y = float(j) / float(ny), free = 1 - y;   // (free: 0 at the rail, 1 at the hem)
    const float a = 2 * PIf * (float(folds) * s + 0.22f * std::sin(2 * PIf * s * 1.6f + seed) + 0.10f * free * std::sin(5.1f * s + seed * 2));
    const float amp = depth * (0.55f + 0.45f * std::sqrt(free)) * (0.82f + 0.30f * std::sin(9.7f * s + seed * 1.7f));
    float z = amp * (std::sin(a) + 0.20f * std::sin(2 * a + 1.1f + 1.4f * free));
    z += depth * 0.35f * free * std::sin(2 * PIf * s * 1.1f + seed + 1.6f * free);
    const float x = (s - 0.5f) * w * (1 + 0.05f * free) - 0.42f * amp * std::sin(2 * a);
    vert(g, vec3(x, y * h + 0.006f * free * std::sin(a), z), vec3(0, 0, 1), vec2(s * w * 1.9f, y * h));
  }
  for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) { const uint32_t a = uint32_t(j * (nx + 1) + i), b = a + uint32_t(nx + 1); face(g, a, a + 1, b + 1, b); }
  g.smoothNormals();
  return g;
}

Geo RoomKit::leaf(float len, float wid, float bendBy, float fold) {
  Geo g;
  constexpr int R = 7, C = 4;
  vec3 p(0);
  float a = 0;
  for (int j = 0; j <= R; j++) {
    const float t = float(j) / R, half = wid / 2 * std::pow(std::max(0.f, std::sin(PIf * std::pow(t, 0.72f))), 0.85f) + (j == 0 ? 0.004f : 0.f);
    if (j) { p += vec3(0, std::sin(a), std::cos(a)) * (len / R); a -= bendBy / R; }
    const vec3 up(0, std::cos(a), -std::sin(a));
    for (int i = 0; i <= C; i++) { const float u = float(i) / C * 2 - 1; vert(g, p + vec3(u * half, 0, 0) + up * (fold * std::fabs(u) * half), up, vec2(u * 0.5f + 0.5f, t)); }
  }
  for (int j = 0; j < R; j++) for (int i = 0; i < C; i++) { const uint32_t q = uint32_t(j * (C + 1) + i), b = q + uint32_t(C + 1); face(g, q, b, b + 1, q + 1); }
  g.smoothNormals();
  return g;
}

void RoomKit::wall(const vec3& o, const vec3& u, const vec3& n, float len, float h, float t, const std::vector<Hole>& holes, const vec3& upper, const vec3& lower, float split) {
  std::vector<float> U{0, len}, Y{0, h};
  if (split > 0 && split < h) Y.push_back(split);
  for (const Hole& q : holes) { U.push_back(q.u0); U.push_back(q.u1); Y.push_back(q.y0); Y.push_back(q.y1); }
  auto tidy = [](std::vector<float>& v, float top) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end(), [](float a, float b) { return b - a < 1e-4f; }), v.end());
    v.erase(std::remove_if(v.begin(), v.end(), [top](float a) { return a < -1e-4f || a > top + 1e-4f; }), v.end());
  };
  tidy(U, len); tidy(Y, h);
  Geo lo, hi, rev;
  const vec3 up(0, 1, 0);
  for (size_t j = 0; j + 1 < Y.size(); j++) for (size_t i = 0; i + 1 < U.size(); i++) {
    const float cu = (U[i] + U[i + 1]) / 2, cy = (Y[j] + Y[j + 1]) / 2;
    if (std::any_of(holes.begin(), holes.end(), [&](const Hole& q) { return cu > q.u0 && cu < q.u1 && cy > q.y0 && cy < q.y1; })) continue;
    Geo& g = split > 0 && cy < split ? lo : hi;
    auto c = [&](float a, float b) { return vert(g, o + u * a + up * b, n, vec2(a, b)); };
    const uint32_t a0 = c(U[i], Y[j]), a1 = c(U[i + 1], Y[j]), a2 = c(U[i + 1], Y[j + 1]), a3 = c(U[i], Y[j + 1]);
    face(g, a0, a1, a2, a3);
  }
  if (t > 0) for (const Hole& q : holes) {
    auto side = [&](const vec3& a, const vec3& b, const vec3& nn) {
      const float l = glm::length(b - a);
      const uint32_t v0 = vert(rev, a, nn, vec2(0)); vert(rev, b, nn, vec2(l, 0)); vert(rev, b - n * t, nn, vec2(l, t)); vert(rev, a - n * t, nn, vec2(0, t));
      face(rev, v0, v0 + 1, v0 + 2, v0 + 3);
    };
    const vec3 A = o + u * q.u0 + up * q.y0, B = o + u * q.u1 + up * q.y0, C = o + u * q.u1 + up * q.y1, D = o + u * q.u0 + up * q.y1;
    side(A, D, u); side(B, C, -u); side(D, C, -up);
    if (q.y0 > 0.02f) side(A, B, up);
  }
  put(Surf::Plaster, std::move(hi), upper);
  put(Surf::Plaster, std::move(lo), lower);
  put(Surf::Plaster, std::move(rev), upper);
}

// ---------------------------------------------------------------- things
void RoomKit::skirting(const std::vector<vec3>& path, const vec3& room, float h, Surf s, const vec3& colour, bool closed, float t) {
  put(s, moulding({{t, 0}, {t, h - 0.022f}, {t * 0.86f, h - 0.012f}, {t * 0.55f, h - 0.004f}, {t * 0.3f, h}, {0, h}}, path, vec3(0, 1, 0), room, closed), colour);
}

void RoomKit::casing(const mat4& M, float w, float h, float width, Surf s, const vec3& colour, bool window) {
  const std::vector<vec2> f = {{0, 0}, {0, 0.012f}, {0.004f, 0.016f}, {0.010f, 0.017f}, {width * 0.6f, 0.019f}, {width * 0.72f, 0.024f}, {width - 0.006f, 0.025f}, {width, 0.020f}, {width, 0}};
  const float x = w / 2, y = h / 2;
  const std::vector<vec3> P = window ? std::vector<vec3>{{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}} : std::vector<vec3>{{-x, 0, 0}, {-x, h, 0}, {x, h, 0}, {x, 0, 0}};
  put(s, moulding(f, P, vec3(0, 0, 1), vec3(-x - 10, 0, 0), window), colour, M);
}

void RoomKit::frame(const vec4& print, float w, float h, const mat4& M, const vec3& wood, float mat) {
  const std::vector<vec2> f = {{-0.004f, 0.012f}, {-0.004f, 0.018f}, {0.004f, 0.026f}, {0.014f, 0.028f}, {0.022f, 0.026f}, {0.026f, 0.020f}, {0.026f, 0}};
  const float x = w / 2, y = h / 2;
  put(Surf::Oak, moulding(f, {{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}}, vec3(0, 0, 1), vec3(-x - 10, 0, 0), true), wood, M);
  if (mat > 0) put(Surf::Satin, block(vec3(w, h, 0.008f), 0.0005f), vec3(0.86f, 0.85f, 0.81f), M * at(0, 0, 0.007f));
  picture(Surf::Print, print, w - 2 * mat, h - 2 * mat, M * at(0, 0, 0.0125f));
}

void RoomKit::radiator(float w, float h, const mat4& M, const vec3& c) {
  // the front plate: its flutes run out toward its rolled top and bottom edges
  const int ribs = std::max(4, int(std::lround(w / 0.042f))), nx = ribs * 8;
  const float ys[8] = {0, 0.006f, 0.022f, 0.045f, h - 0.045f, h - 0.022f, h - 0.006f, h};
  Geo g;
  for (float y : ys) for (int i = 0; i <= nx; i++) {
    const float x = float(i) / float(nx), edge = std::min(y, h - y), k = sstep(0.018f, 0.045f, edge), s = std::sin(x * float(ribs) * 2 * PIf);
    const float rib = 0.5f + 0.5f * std::tanh(2.4f * s) / std::tanh(2.4f);
    vert(g, vec3((x - 0.5f) * w, y, 0.084f + 0.011f * (k * rib + (1 - k) * 0.75f) - 0.010f * (1 - sstep(0.f, 0.02f, edge))), vec3(0, 0, 1), vec2(x * w, y));
  }
  for (int j = 0; j < 7; j++) for (int i = 0; i < nx; i++) { const uint32_t a = uint32_t(j * (nx + 1) + i), b = a + uint32_t(nx + 1); face(g, a, a + 1, b + 1, b); }
  g.smoothNormals();
  put(Surf::Satin, std::move(g), c, M);
  put(Surf::Satin, block(vec3(w - 0.01f, h - 0.02f, 0.018f), 0.004f), c * 0.96f, M * at(0, h / 2, 0.036f));
  for (float s : {-1.f, 1.f}) put(Surf::Satin, block(vec3(0.010f, h, 0.066f), 0.004f), c, M * at(s * (w / 2 - 0.004f), h / 2, 0.056f));
  for (int k = 0; k < 6; k++) put(Surf::Satin, block(vec3(w - 0.02f, 0.010f, 0.0035f), 0.001f), c, M * at(0, h - 0.004f, 0.034f + 0.0095f * float(k)));   // (the grille on top)
  for (int k = 0; k < int(w / 0.14f); k++) put(Surf::Satin, block(vec3(0.003f, 0.008f, 0.06f), 0.001f), c, M * at(-w / 2 + 0.07f + 0.14f * float(k), h - 0.006f, 0.058f));
  // the valve, the pipes into the floor
  for (float s : {-1.f, 1.f}) {
    put(Surf::Satin, tube(bend({{s * (w / 2 + 0.012f), 0.05f, 0.05f}, {s * (w / 2 + 0.045f), 0.05f, 0.05f}, {s * (w / 2 + 0.045f), -0.16f, 0.05f}}, 0.03f), 0.0085f, 10), vec3(0.84f), M);
    put(Surf::Steel, lathe({{0.0f, -0.018f}, {0.015f, -0.018f}, {0.015f, 0.018f}, {0.0f, 0.018f}}, 12), vec3(0.74f), M * at(s * (w / 2 + 0.018f), 0.05f, 0.05f, 0, 0, PIf / 2));
  }
  put(Surf::Plastic, lathe({{0.012f, 0}, {0.021f, 0.004f}, {0.0235f, 0.02f}, {0.0225f, 0.052f}, {0.019f, 0.060f}, {0, 0.062f}}, 18), vec3(0.90f), M * at(w / 2 + 0.045f, 0.056f, 0.055f, 0, PIf / 2));
}

void RoomKit::curtains(float w, float h, float below, const mat4& M, const vec3& cloth, float each, float drop) {
  const float y = h / 2 + drop, L = w + 2 * each + 0.06f, H = h + drop + below - 0.03f, z = 0.075f;
  const vec3 iron(0.045f, 0.042f, 0.040f);
  put(Surf::Satin, tube({{-L / 2, y, z}, {L / 2, y, z}}, 0.010f, 12), iron, M);
  for (float s : {-1.f, 1.f}) {
    put(Surf::Satin, lathe({{0, -0.022f}, {0.012f, -0.018f}, {0.020f, -0.006f}, {0.020f, 0.006f}, {0.012f, 0.018f}, {0, 0.022f}}, 16), iron, M * at(s * (L / 2 + 0.018f), y, z, 0, 0, PIf / 2));
    put(Surf::Satin, tube(bend({{s * (L / 2 - 0.08f), y - 0.012f, 0.0f}, {s * (L / 2 - 0.08f), y - 0.012f, z}}, 0.01f), 0.006f, 8), iron, M);
    put(Surf::Satin, lathe({{0, 0}, {0.022f, 0}, {0.022f, 0.004f}, {0.010f, 0.009f}, {0, 0.009f}}, 16), iron, M * at(s * (L / 2 - 0.08f), y - 0.012f, 0, 0, PIf / 2));
    const float cx = s * (w / 2 + each * 0.5f - 0.01f);
    put(Surf::Cloth, drape(each, H, 0.030f, 5, 1.3f + s * 2.1f + w), cloth, M * at(cx, -h / 2 - below, z));
    for (int k = 0; k < 5; k++) {   // (the rings)
      std::vector<vec3> ring;
      for (int i = 0; i < 12; i++) { const float a = 2 * PIf * float(i) / 12; ring.push_back(vec3(0, std::cos(a), std::sin(a)) * 0.018f); }
      put(Surf::Satin, tube(ring, 0.0022f, 6, true), iron, M * at(cx + (float(k) / 4 - 0.5f) * each * 0.9f, y - 0.006f, z, 0.15f * float(k % 3 - 1)));
    }
  }
}

void RoomKit::pot(float r, float h, const mat4& M, const vec3& c) {
  put(Surf::Satin, lathe({{0, 0}, {r * 0.66f, 0}, {r * 0.72f, h * 0.02f}, {r * 0.86f, h * 0.45f}, {r * 0.95f, h * 0.84f}, {r * 1.02f, h * 0.86f}, {r * 1.05f, h * 0.90f}, {r * 1.05f, h * 0.97f}, {r * 1.02f, h}, {r * 0.95f, h}, {r * 0.92f, h * 0.97f}, {r * 0.90f, h * 0.86f}}, 32), c, M);
  put(Surf::Cloth, lathe({{r * 0.93f, h * 0.875f}, {r * 0.6f, h * 0.90f}, {r * 0.25f, h * 0.915f}, {0, h * 0.92f}}, 20), vec3(0.055f, 0.036f, 0.024f), M);
}

void RoomKit::shrub(float H, float spread, int leaves, float len, float wid, const mat4& M, const vec3& green, unsigned seed) {
  unsigned s = seed * 7919u + 17u;
  const int stems = std::clamp(leaves / 16, 3, 7);
  std::vector<std::vector<vec3>> st;
  for (int k = 0; k < stems; k++) {
    const float a = 2 * PIf * (float(k) + 0.6f * rnd(s)) / float(stems), out = spread * (0.35f + 0.45f * rnd(s)), top = H * (0.62f + 0.38f * rnd(s)), lean = 0.6f * (rnd(s) - 0.5f);
    std::vector<vec3> p;
    for (int i = 0; i <= 8; i++) {
      const float t = float(i) / 8, r = 0.015f + out * std::pow(t, 1.5f), b = a + lean * t;
      p.push_back(vec3(std::cos(b) * r, top * t * (1 - 0.10f * t * t), std::sin(b) * r));
    }
    put(Surf::Satin, tube(p, 0.0045f + 0.003f * H, 6), vec3(0.16f, 0.13f, 0.055f), M);
    st.push_back(std::move(p));
  }
  for (int i = 0; i < leaves; i++) {
    const std::vector<vec3>& p = st[size_t(i % stems)];
    const float t = 0.24f + 0.76f * std::pow(rnd(s), 0.75f), f = t * 8; const int k = std::min(7, int(f));
    const vec3 q = glm::mix(p[size_t(k)], p[size_t(k + 1)], f - float(k));
    const float yaw = 2.39996f * float(i) + 0.8f * rnd(s), pitch = -(0.15f + 0.95f * t * rnd(s) + 0.15f), sc = 0.62f + 0.5f * rnd(s);
    const float shade = 0.72f + 0.5f * rnd(s) * t;
    const vec3 c = glm::min(green * vec3(shade * (0.92f + 0.3f * rnd(s)), shade, shade * 0.95f), vec3(1));
    Geo L = leaf(len * sc, wid * sc, 0.7f + 0.9f * rnd(s));
    const mat4 T = M * glm::translate(mat4(1), q) * glm::rotate(mat4(1), yaw, vec3(0, 1, 0)) * glm::rotate(mat4(1), pitch, vec3(1, 0, 0)) * glm::rotate(mat4(1), 0.5f * (rnd(s) - 0.5f), vec3(0, 0, 1));
    put(Surf::Satin, tube({vec3(0), vec3(0, 0, len * 0.14f)}, 0.0022f, 5), green * 0.7f, T);
    put(Surf::Leaf, std::move(L), c, T * at(0, 0, len * 0.13f));
  }
}

void RoomKit::castor(const mat4& M, float r) {   // (its foot at y = 0, the stem up to 2.4 r)
  const vec3 grey(0.10f, 0.105f, 0.11f);
  for (float s : {-1.f, 1.f}) put(Surf::Plastic, lathe({{0, -0.2f * r}, {0.55f * r, -0.2f * r}, {0.62f * r, -0.12f * r}, {0.92f * r, -0.16f * r}, {r, -0.08f * r}, {r, 0.08f * r}, {0.92f * r, 0.16f * r}, {0.62f * r, 0.12f * r}, {0.55f * r, 0.2f * r}, {0, 0.2f * r}}, 20), grey, M * at(s * 0.27f * r, r, 0, 0, 0, PIf / 2));
  put(Surf::Plastic, block(vec3(0.86f * r, 0.7f * r, 1.5f * r), 0.24f * r, 2), vec3(0.42f, 0.44f, 0.46f), M * at(0, 1.75f * r, 0.14f * r));
  put(Surf::Steel, tube({{0, 1.6f * r, 0.25f * r}, {0, 2.5f * r, 0.25f * r}}, 0.2f * r, 10), vec3(0.72f), M);
}

void RoomKit::books(float len, float h, float d, const mat4& M, unsigned seed, bool binders) {
  static const vec3 BOOK[8] = {{0.30f, 0.045f, 0.035f}, {0.035f, 0.085f, 0.20f}, {0.045f, 0.13f, 0.075f}, {0.62f, 0.52f, 0.34f}, {0.09f, 0.085f, 0.09f}, {0.55f, 0.30f, 0.06f}, {0.20f, 0.24f, 0.28f}, {0.70f, 0.67f, 0.60f}};
  static const vec3 FILE[5] = {{0.05f, 0.12f, 0.30f}, {0.05f, 0.12f, 0.30f}, {0.34f, 0.045f, 0.04f}, {0.62f, 0.64f, 0.66f}, {0.07f, 0.075f, 0.08f}};
  unsigned s = seed * 131u + 7u;
  float x = -len / 2;
  while (true) {
    const float t = binders ? 0.055f + 0.022f * rnd(s) : 0.016f + 0.026f * rnd(s);
    if (x + t > len / 2) break;
    const float hh = binders ? h : h * (0.74f + 0.26f * rnd(s)), dd = binders ? d : d * (0.80f + 0.20f * rnd(s));
    const vec3 c = binders ? FILE[int(rnd(s) * 5) % 5] : BOOK[int(rnd(s) * 8) % 8] * (0.8f + 0.4f * rnd(s));
    const mat4 B = M * at(x + t / 2, hh / 2, -dd / 2);
    if (binders) {
      put(Surf::Hide, block(vec3(t - 0.002f, hh, dd), 0.004f), c, B);
      put(Surf::Satin, block(vec3(t * 0.62f, hh * 0.36f, 0.0012f), 0.0004f), vec3(0.80f, 0.80f, 0.77f), B * at(0, hh * 0.12f, dd / 2 + 0.0004f));
      put(Surf::Steel, lathe({{0.008f, 0}, {0.011f, 0.0015f}, {0.008f, 0.003f}}, 12), vec3(0.7f), B * at(0, -hh * 0.32f, dd / 2 - 0.0005f, 0, PIf / 2));
    } else {
      put(Surf::Cloth, block(vec3(t - 0.001f, hh, dd), std::min(0.005f, t * 0.3f), 2), c, B);
      put(Surf::Satin, block(vec3(t * 0.66f, hh * 0.05f, 0.0012f), 0.0004f), c * 0.4f + vec3(0.42f, 0.34f, 0.16f), B * at(0, hh * 0.28f, dd / 2 + 0.0003f));
    }
    x += t;
  }
}

void RoomKit::socket(const mat4& M, bool lightSwitch) {
  const vec3 w(0.84f, 0.84f, 0.81f);
  put(Surf::Plastic, block(vec3(0.082f, 0.082f, 0.010f), 0.004f, 2), w, M * at(0, 0, 0.004f));
  if (lightSwitch) put(Surf::Plastic, block(vec3(0.052f, 0.052f, 0.010f), 0.003f, 2), w, M * at(0, 0, 0.0085f, 0, 0.07f));
  else {
    put(Surf::Plastic, lathe({{0.021f, 0.006f}, {0.024f, 0.0075f}, {0.026f, 0.0095f}, {0.028f, 0.0095f}, {0.029f, 0.008f}}, 24), w, M * at(0, 0, 0, 0, PIf / 2));
    for (float x : {-0.0095f, 0.0f, 0.0095f}) put(Surf::Satin, lathe({{0, 0.0095f}, {0.0027f, 0.0095f}}, 10), vec3(0.01f), M * at(x, x == 0 ? -0.005f : 0.003f, 0, 0, PIf / 2));
  }
}

} // namespace sl
