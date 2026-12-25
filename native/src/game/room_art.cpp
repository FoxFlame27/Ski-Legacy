#include "game/room_art.h"
#include "engine/canvas2d.h"
#include "game/room_kit.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl::room_art {

namespace {
constexpr float PIf = 3.14159265f;
float rnd(unsigned& s) { s = s * 1664525u + 1013904223u; return float((s >> 8) & 0xffffffu) / 16777216.f; }
vec4 rgb(const char* css, float a = 1) { vec4 c = Canvas2D::parseColor(css); c.w = a; return c; }
std::string px(const char* weight, float size) { char b[64]; std::snprintf(b, sizeof b, "%s %.1fpx Arial", weight, double(size)); return b; }

// a part of the canvas to draw on, its corner at 0
struct Sheet {
  Canvas2D& g;
  vec4 r;
  Sheet(RoomKit& k, int w, int h) : g(k.art()), r(k.space(w, h)) {
    g.save(); g.systemFonts(true);
    g.beginPath(); g.rect(r.x, r.y, r.z, r.w); g.clip();
    g.translate(r.x, r.y);
  }
  ~Sheet() { g.restore(); }
};
void poly(Canvas2D& g, const std::vector<vec2>& p, const vec4& c) {
  if (p.size() < 3) return;
  g.fillColor(c);
  g.beginPath(); g.moveTo(p[0].x, p[0].y);
  for (size_t i = 1; i < p.size(); i++) g.lineTo(p[i].x, p[i].y);
  g.closePath(); g.fill();
}
void text(Canvas2D& g, const std::string& s, float x, float y, float size, const char* weight, const vec4& c, const char* align = "left", float maxW = 0) {
  g.font(px(weight, size));
  if (maxW > 0) { const float w = g.measureText(s); if (w > maxW) g.font(px(weight, size * maxW / w)); }
  g.textAlign(align); g.textBaseline("alphabetic"); g.fillColor(c);
  g.fillText(s, x, y);
}
void line(Canvas2D& g, float x0, float y0, float x1, float y1, float w, const char* css) { g.strokeStyle(css); g.lineWidth(w); g.beginPath(); g.moveTo(x0, y0); g.lineTo(x1, y1); g.stroke(); }

// a ridge from x = 0 to w: halved and shifted again and again
std::vector<vec2> ridge(float w, float y, float amp, float rough, unsigned& s) {
  std::vector<float> h{0.4f * rnd(s) - 0.2f, 0.6f + 0.4f * rnd(s), 0.2f * rnd(s) - 0.3f, 0.45f + 0.5f * rnd(s), 0.3f * rnd(s) - 0.2f};
  float a = 0.36f;
  for (int k = 0; k < 6; k++, a *= rough) {
    std::vector<float> n;
    for (size_t i = 0; i + 1 < h.size(); i++) { n.push_back(h[i]); n.push_back((h[i] + h[i + 1]) / 2 + a * (rnd(s) - 0.5f)); }
    n.push_back(h.back());
    h = std::move(n);
  }
  std::vector<vec2> p;
  for (size_t i = 0; i < h.size(); i++) p.push_back(vec2(w * float(i) / float(h.size() - 1), y - amp * h[i]));
  return p;
}
} // namespace

vec4 landscape(RoomKit& k, int w, int h, unsigned seed, int mood) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  unsigned s = seed * 977u + 31u;
  const float W = float(w), H = float(h);
  struct Tone { const char *top, *mid, *low, *snow, *shade, *rock, *fir, *near, *nearShade; };
  static const Tone T[4] = {
    {"#3f7fc4", "#8fc0e6", "#dcecf5", "#f4f8fc", "#8fa9cc", "#5f6b80", "#24403f", "#f6f9fc", "#b4c9e3"},
    {"#3b4a7a", "#d98a72", "#f7d3a0", "#f6c9a8", "#7f6f99", "#574d6b", "#262f45", "#c9b6cd", "#8b83ad"},
    {"#152244", "#35538a", "#8fa8cc", "#a9bedf", "#4d6596", "#2f3f63", "#101d33", "#7f97c4", "#54699c"},
    {"#5a9bd4", "#b8d9ee", "#f5efdc", "#fffaf0", "#a7b8d1", "#77787c", "#2e4a37", "#fffdf6", "#c2d0e4"}};
  const Tone& t = T[mood & 3];
  g.fillGradient(false, 0, 0, 0, 0, H * 0.62f, 0, {{0.f, rgb(t.top)}, {0.6f, rgb(t.mid)}, {1.f, rgb(t.low)}});
  g.fillRect(0, 0, W, H);
  for (int i = 0; i < 9; i++) {   // (thin high cloud)
    const float x = W * rnd(s), y = H * (0.05f + 0.25f * rnd(s)), l = W * (0.10f + 0.22f * rnd(s));
    g.fillColor(rgb("#ffffff", 0.05f + 0.05f * rnd(s))); g.beginPath(); g.ellipse(x, y, l, H * 0.012f, -0.06f, 0, 2 * PIf); g.fill();
  }
  // three ranges, each nearer one clearer: snow in the light on the left of every spur, in the shade on its right
  for (int L = 0; L < 3; L++) {
    const float y = H * (0.50f + 0.07f * float(L)), amp = H * (0.26f + 0.10f * float(L == 1) - 0.05f * float(L == 2)), haze = 0.62f - 0.26f * float(L);
    const std::vector<vec2> r = ridge(W, y, amp, 0.56f, s);
    std::vector<vec2> body = r;
    body.push_back(vec2(W, H)); body.push_back(vec2(0, H));
    const vec4 snow = glm::mix(rgb(t.snow), rgb(t.low), haze), shade = glm::mix(rgb(t.shade), rgb(t.low), haze), rock = glm::mix(rgb(t.rock), rgb(t.low), haze);
    poly(g, body, snow);
    for (size_t i = 0; i + 1 < r.size(); i++) {
      const float up = r[i + 1].y - r[i].y;
      if (up > 0) {   // (falling to the right: the side away from the sun, its shadow running down the flank)
        const float d = amp * (0.25f + 0.75f * rnd(s)) * std::min(1.f, 0.35f + up / (H * 0.012f)), sk = d * 0.35f;
        poly(g, {r[i], r[i + 1], r[i + 1] + vec2(sk * 1.1f, d * 0.8f), r[i] + vec2(sk, d)}, vec4(vec3(shade), 0.55f));
      }
      if (rnd(s) < 0.42f) {   // (rock breaking through, in ribs)
        const float d = amp * (0.10f + 0.34f * rnd(s)), y0 = amp * 0.05f * rnd(s), wx = W * 0.004f * (1 + 2 * rnd(s));
        const vec2 q = r[i] + vec2(0, y0);
        poly(g, {q, q + vec2(wx, d * 0.25f), q + vec2(wx * 2.4f, d), q + vec2(wx * 0.6f, d * 0.7f), q + vec2(-wx * 0.7f, d * 0.4f)}, vec4(vec3(rock), 0.62f));
      }
    }
    g.fillGradient(false, 0, y - amp * 0.1f, 0, 0, y + H * 0.10f, 0, {{0.f, rgb(t.low, 0.f)}, {1.f, rgb(t.low, 0.55f - 0.12f * float(L))}});   // (haze in the valley)
    g.fillRect(0, y - amp * 0.1f, W, H);
  }
  // the firs, their snow on top, and the slope in front
  auto fir = [&](float x, float y, float f, const vec4& c, float snowy) {
    for (int k2 = 0; k2 < 5; k2++) {
      const float a = f * (0.20f * float(k2)), wd = f * (0.075f + 0.045f * float(k2)), b = a + f * 0.30f;
      const float j = f * 0.02f * (rnd(s) - 0.5f);
      poly(g, {{x + j, y - f + a}, {x + wd, y - f + b}, {x + wd * 0.35f, y - f + b - f * 0.03f}, {x - wd * 0.35f, y - f + b - f * 0.02f}, {x - wd, y - f + b}}, c);
      if (snowy > 0) poly(g, {{x + j, y - f + a}, {x - wd * 0.12f, y - f + a + f * 0.14f}, {x - wd * 0.92f, y - f + b - f * 0.01f}}, vec4(vec3(rgb(t.snow)), snowy));
    }
  };
  for (int row = 0; row < 3; row++) {
    const float y = H * (0.70f + 0.035f * float(row));
    const int n = 34 - 6 * row;
    for (int i = 0; i < n; i++) {
      const float x = W * (float(i) + rnd(s)) / float(n), f = H * (0.07f + 0.035f * float(row)) * (0.7f + 0.6f * rnd(s));
      fir(x, y + H * 0.02f * std::sin(x / W * 6 + float(row)), f, glm::mix(rgb(t.fir), rgb(t.low), 0.34f - 0.15f * float(row)), 0.25f + 0.1f * float(row));
    }
  }
  std::vector<vec2> slope{{0, H}};
  for (int i = 0; i <= 40; i++) { const float x = float(i) / 40; slope.push_back(vec2(x * W, H * (0.80f + 0.05f * std::sin(x * 3.1f + float(seed)) - 0.03f * x))); }
  slope.push_back(vec2(W, H));
  poly(g, slope, rgb(t.near));
  for (int i = 0; i < 16; i++) {   // (its hollows)
    const float x = W * rnd(s), y = H * (0.85f + 0.14f * rnd(s));
    g.fillColor(rgb(t.nearShade, 0.10f + 0.16f * rnd(s))); g.beginPath(); g.ellipse(x, y, W * (0.08f + 0.16f * rnd(s)), H * 0.012f, 0.05f, 0, 2 * PIf); g.fill();
  }
  for (int i = 0; i < 2; i++) {   // (two pairs of tracks linking their turns)
    const float x0 = W * (0.30f + 0.32f * float(i));
    for (float o : {-1.f, 1.f}) {
      g.strokeStyle(t.nearShade); g.lineWidth(std::max(1.f, H * 0.004f)); g.beginPath();
      for (int q = 0; q <= 30; q++) { const float u = float(q) / 30, x = x0 + W * (0.05f * u + 0.028f * u * std::sin(u * 15 + float(i) * 2)) + o * H * 0.004f * (0.5f + u), y = H * (0.83f + 0.18f * u); if (q) g.lineTo(x, y); else g.moveTo(x, y); }
      g.stroke();
    }
  }
  fir(W * (0.06f + 0.05f * rnd(s)), H * 0.96f, H * 0.42f, rgb(t.fir), 0.72f);
  fir(W * (0.15f + 0.03f * rnd(s)), H * 0.94f, H * 0.29f, rgb(t.fir), 0.66f);
  fir(W * (0.90f + 0.05f * rnd(s)), H * 0.97f, H * 0.36f, rgb(t.fir), 0.70f);
  return S.r;
}

vec4 sign(RoomKit& k, int w, int h, const std::string& ground, const std::string& ink, const std::string& title, const std::vector<std::string>& lines, bool cross) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  const float W = float(w), H = float(h), m = H * 0.12f;
  g.fillStyle(ground); g.fillRect(0, 0, W, H);
  float x = m * 1.4f;
  const float th = lines.empty() ? H * 0.42f : H * 0.24f, y0 = lines.empty() ? H * 0.64f : m + th * 0.95f;
  const vec4 c = Canvas2D::parseColor(ink);
  if (cross) {
    const float s = lines.empty() ? H * 0.56f : th * 1.15f, cy = lines.empty() ? H / 2 : m + th * 0.60f;
    g.fillStyle("#c8202c"); g.beginPath(); g.roundRect(x, cy - s / 2, s, s, s * 0.14f); g.fill();
    g.fillStyle("#ffffff"); g.fillRect(x + s * 0.40f, cy - s * 0.32f, s * 0.20f, s * 0.64f); g.fillRect(x + s * 0.18f, cy - s * 0.10f, s * 0.64f, s * 0.20f);
    x += s + m;
  }
  text(g, title, x, y0, th, "700", c, "left", W - x - m);
  const float lh = lines.empty() ? 0 : std::min(H * 0.20f, (H - y0 - m) / float(lines.size()));
  for (size_t i = 0; i < lines.size(); i++) text(g, lines[i], m * 1.4f, y0 + lh * (float(i) + 0.95f), lh * 0.72f, "500", vec4(vec3(c), 0.9f), "left", W - 2.8f * m);
  return S.r;
}

vec4 monitor(RoomKit& k, int w, int h, unsigned seed) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  unsigned s = seed * 53u + 5u;
  const float W = float(w), H = float(h), tw = W * 0.68f;
  g.fillStyle("#04070a"); g.fillRect(0, 0, W, H);
  g.fillStyle("#0e1a22"); g.fillRect(0, 0, W, H * 0.09f);
  text(g, "BED " + std::to_string(seed), W * 0.03f, H * 0.072f, H * 0.06f, "700", rgb("#a9c4d2"));
  struct Row { const char *c, *name; int kind; } R[3] = {{"#46e06c", "HR", 0}, {"#4fd3f0", "SpO2", 1}, {"#f2d54a", "RESP", 2}};
  const int val[3] = {62 + int(rnd(s) * 16), 95 + int(rnd(s) * 4), 13 + int(rnd(s) * 4)};
  for (int i = 0; i < 3; i++) {
    const float y = H * (0.30f + 0.27f * float(i)), a = H * 0.17f, beats = i == 2 ? 2.2f : 5.0f, ph = rnd(s);
    g.strokeStyle(R[i].c); g.lineWidth(std::max(1.4f, H * 0.011f)); g.beginPath();
    for (int q = 0; q <= 260; q++) {
      const float u = float(q) / 260, t = u * beats + ph, f = t - std::floor(t);
      auto bump = [&](float c, float wd) { const float d = (f - c) / wd; return std::exp(-d * d); };
      const float v = R[i].kind == 0 ? 0.12f * bump(0.22f, 0.035f) - 0.12f * bump(0.33f, 0.010f) + 1.0f * bump(0.355f, 0.012f) - 0.24f * bump(0.38f, 0.012f) + 0.22f * bump(0.58f, 0.05f)
                    : R[i].kind == 1 ? 0.85f * bump(0.30f, 0.10f) + 0.35f * bump(0.52f, 0.09f) : 0.5f + 0.42f * std::sin(t * 2 * PIf);
      const float X = W * 0.02f + u * tw, Y = y - a * v + (R[i].kind == 2 ? a * 0.5f : 0.f);
      if (q) g.lineTo(X, Y); else g.moveTo(X, Y);
    }
    g.stroke();
    text(g, R[i].name, W * 0.74f, y - H * 0.13f, H * 0.055f, "500", rgb(R[i].c, 0.85f));
    text(g, std::to_string(val[i]), W * 0.98f, y + H * 0.03f, H * 0.19f, "700", rgb(R[i].c), "right");
  }
  text(g, "NIBP  " + std::to_string(112 + int(rnd(s) * 14)) + "/" + std::to_string(70 + int(rnd(s) * 10)), W * 0.03f, H * 0.965f, H * 0.075f, "700", rgb("#e8eef2"));
  text(g, "36.8 \xC2\xB0" "C", W * 0.98f, H * 0.965f, H * 0.075f, "700", rgb("#e8a0b4"), "right");
  return S.r;
}

vec4 desktop(RoomKit& k, int w, int h, const std::string& title) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  const float W = float(w), H = float(h);
  g.fillStyle("#e9eef2"); g.fillRect(0, 0, W, H);
  g.fillStyle("#1f5f7c"); g.fillRect(0, 0, W, H * 0.13f);
  text(g, title, W * 0.03f, H * 0.095f, H * 0.075f, "700", rgb("#ffffff"));
  g.fillStyle("#d3dde4"); g.fillRect(0, H * 0.13f, W * 0.20f, H);
  unsigned s = 91;
  for (int i = 0; i < 7; i++) { g.fillStyle(i == 1 ? "#1f5f7c" : "#9db0bd"); g.fillRect(W * 0.025f, H * (0.19f + 0.09f * float(i)), W * (0.08f + 0.06f * rnd(s)), H * 0.025f); }
  for (int i = 0; i < 9; i++) {
    const float y = H * (0.18f + 0.088f * float(i));
    g.fillStyle(i % 2 ? "#ffffff" : "#f3f7f9"); g.fillRect(W * 0.22f, y, W * 0.76f, H * 0.080f);
    g.fillStyle(i == 2 ? "#d8653c" : i % 3 ? "#5fae74" : "#e2b33c"); g.beginPath(); g.arc(W * 0.245f, y + H * 0.04f, H * 0.014f, 0, 2 * PIf); g.fill();
    g.fillStyle("#5a6b77"); g.fillRect(W * 0.28f, y + H * 0.028f, W * 0.07f, H * 0.024f); g.fillRect(W * 0.39f, y + H * 0.028f, W * (0.12f + 0.12f * rnd(s)), H * 0.024f);
    g.fillStyle("#a3b2bc"); g.fillRect(W * 0.70f, y + H * 0.028f, W * (0.08f + 0.14f * rnd(s)), H * 0.024f);
  }
  return S.r;
}

vec4 clockFace(RoomKit& k, int sz) {
  Sheet S(k, sz, sz);
  Canvas2D& g = S.g;
  const float R = float(sz) / 2;
  g.fillStyle("#f7f6f1"); g.fillRect(0, 0, 2 * R, 2 * R);
  g.fillStyle("#17191b");
  for (int i = 0; i < 60; i++) {
    const float a = 2 * PIf * float(i) / 60, l = i % 5 ? 0.05f : 0.17f, w = i % 5 ? 0.012f : 0.036f;
    const vec2 d(std::sin(a), -std::cos(a)), n(d.y, -d.x);
    const vec2 p0 = vec2(R) + d * (R * 0.90f), p1 = vec2(R) + d * (R * (0.90f - l)), o = n * (R * w);
    poly(g, {p0 - o, p0 + o, p1 + o, p1 - o}, rgb("#17191b"));
  }
  return S.r;
}

vec4 exitSign(RoomKit& k, int w, int h) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  const float W = float(w), H = float(h), u = H / 100;
  g.fillStyle("#0c8f4d"); g.fillRect(0, 0, W, H);
  // the man running for the door
  g.fillStyle("#f2fff6"); g.fillRect(W * 0.10f, H * 0.14f, 34 * u, 72 * u);
  g.strokeStyle("#0c8f4d"); g.lineCap("round"); g.lineWidth(9 * u);
  const float x = W * 0.10f + 17 * u;
  g.fillStyle("#0c8f4d"); g.beginPath(); g.arc(x + 6 * u, 28 * u, 5.5f * u, 0, 2 * PIf); g.fill();
  auto limb = [&](std::vector<vec2> p, float lw) { g.lineWidth(lw * u); g.beginPath(); for (size_t i = 0; i < p.size(); i++) { if (i) g.lineTo(x + p[i].x * u, p[i].y * u); else g.moveTo(x + p[i].x * u, p[i].y * u); } g.stroke(); };
  limb({{3, 39}, {-1, 55}}, 9); limb({{4, 39}, {13, 46}}, 4.5f); limb({{1, 39}, {-9, 46}}, 4.5f); limb({{0, 56}, {9, 63}, {6, 76}}, 5.5f); limb({{-2, 56}, {-6, 68}, {-13, 73}}, 5.5f);
  text(g, "EXIT", W * 0.96f, H * 0.52f, H * 0.36f, "700", rgb("#f2fff6"), "right");
  text(g, "AUSGANG", W * 0.96f, H * 0.83f, H * 0.23f, "700", rgb("#f2fff6"), "right");
  return S.r;
}

vec4 chart(RoomKit& k, int w, int h) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  const float W = float(w), H = float(h);
  g.fillStyle("#fbfaf5"); g.fillRect(0, 0, W, H);
  text(g, "KURVE \xC2\xB7 CHART", W * 0.07f, H * 0.09f, H * 0.055f, "700", rgb("#2a3a44"));
  for (int i = 0; i < 3; i++) line(g, W * 0.07f, H * (0.14f + 0.04f * float(i)), W * (0.62f - 0.1f * float(i)), H * (0.14f + 0.04f * float(i)), 1.4f, "#8a97a0");
  for (int i = 0; i <= 10; i++) { const float t = float(i) / 10; line(g, W * 0.07f, H * (0.30f + 0.36f * t), W * 0.93f, H * (0.30f + 0.36f * t), 0.8f, "#b9d3dd"); line(g, W * (0.07f + 0.86f * t), H * 0.30f, W * (0.07f + 0.86f * t), H * 0.66f, 0.8f, "#b9d3dd"); }
  unsigned s = 19;
  for (int c = 0; c < 2; c++) {
    g.strokeStyle(c ? "#2f62b5" : "#c63a34"); g.lineWidth(1.8f); g.beginPath();
    for (int i = 0; i <= 10; i++) { const float x = W * (0.07f + 0.086f * float(i)), y = H * ((c ? 0.56f : 0.40f) + 0.05f * (rnd(s) - 0.5f) + 0.006f * float(i)); if (i) g.lineTo(x, y); else g.moveTo(x, y); }
    g.stroke();
  }
  for (int i = 0; i < 6; i++) line(g, W * 0.07f, H * (0.72f + 0.042f * float(i)), W * (0.55f + 0.36f * rnd(s)), H * (0.72f + 0.042f * float(i)), 1.4f, "#8a97a0");
  return S.r;
}

vec4 pinboard(RoomKit& k, int w, int h, const std::string& title, const std::vector<std::string>& notes) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  const float W = float(w), H = float(h);
  unsigned s = 7;
  g.fillStyle("#b98d5c"); g.fillRect(0, 0, W, H);
  for (int i = 0; i < 1400; i++) { const float v = rnd(s); g.fillColor(v < 0.5f ? rgb("#8f6538", 0.5f) : rgb("#d9b487", 0.5f)); const float x = W * rnd(s), y = H * rnd(s), d = 1 + 2 * rnd(s); g.fillRect(x, y, d, d); }
  static const char* PAPER[5] = {"#fdfcf7", "#f6ecc0", "#dcebf2", "#fdfcf7", "#f3d9d2"};
  const size_t n = notes.size() + 1;
  const int cols = int(std::ceil(std::sqrt(float(n) * W / H)));
  const int rows = (int(n) + cols - 1) / cols;
  for (size_t i = 0; i < n; i++) {
    const float cw = W / float(cols), ch = H / float(rows), pw = cw * 0.80f, ph = ch * 0.78f;
    g.save();
    g.translate(cw * (float(int(i) % cols) + 0.5f), ch * (float(int(i) / cols) + 0.5f));
    g.rotate(0.07f * (rnd(s) - 0.5f));
    g.fillColor(vec4(0, 0, 0, 0.22f)); g.fillRect(-pw / 2 + 2.5f, -ph / 2 + 3.5f, pw, ph);
    g.fillStyle(i ? PAPER[i % 5] : "#1f5f7c"); g.fillRect(-pw / 2, -ph / 2, pw, ph);
    const std::string& t = i ? notes[i - 1] : title;
    text(g, t, 0, -ph * 0.16f, ph * 0.20f, "700", rgb(i ? "#26333b" : "#ffffff"), "center", pw * 0.86f);
    for (int q = 0; q < 4; q++) line(g, -pw * 0.40f, ph * (0.02f + 0.11f * float(q)), pw * (0.40f - 0.35f * rnd(s) * float(q == 3)), ph * (0.02f + 0.11f * float(q)), 1.6f, i ? "#8c979d" : "#8fb9cb");
    g.fillStyle(i % 2 ? "#c8202c" : "#e2b33c"); g.beginPath(); g.arc(0, -ph * 0.43f, std::max(2.f, ph * 0.035f), 0, 2 * PIf); g.fill();
    g.restore();
  }
  return S.r;
}

vec4 price(RoomKit& k, int w, int h, const std::string& car, const std::string& p, const std::string& paint) {
  Sheet S(k, w, h);
  Canvas2D& g = S.g;
  const float W = float(w), H = float(h);
  g.fillGradient(false, 0, 0, 0, 0, H, 0, {{0.f, rgb("#1c2024")}, {1.f, rgb("#101316")}}); g.fillRect(0, 0, W, H);
  g.fillStyle("#c79a4a"); g.fillRect(W * 0.07f, H * 0.40f, W * 0.16f, H * 0.018f);
  text(g, car, W * 0.07f, H * 0.29f, H * 0.17f, "700", rgb("#f5f3ee"), "left", W * 0.86f);
  text(g, "Finish: " + paint, W * 0.07f, H * 0.56f, H * 0.095f, "500", rgb("#a9adb0"), "left", W * 0.86f);
  text(g, p, W * 0.07f, H * 0.84f, H * 0.21f, "700", rgb("#e6bf74"));
  return S.r;
}

vec4 magazine(RoomKit& k, int w, int h, unsigned seed) {
  static const char* NAME[4] = {"ALPIN", "BERGE", "PISTE", "GIPFEL"};
  static const char* INK[4] = {"#ffffff", "#ffe08a", "#ffffff", "#ffd2c2"};
  const vec4 r = landscape(k, w, h, seed + 40, int(seed));
  Canvas2D& g = k.art();
  g.save(); g.systemFonts(true); g.translate(r.x, r.y);
  text(g, NAME[seed & 3], float(w) * 0.5f, float(h) * 0.20f, float(h) * 0.19f, "700", rgb(INK[seed & 3]), "center", float(w) * 0.88f);
  g.restore();
  return r;
}

vec4 label(RoomKit& k, int w, int h, const std::string& ground, const std::string& ink, const std::string& t) {
  Sheet S(k, w, h);
  S.g.fillStyle(ground); S.g.fillRect(0, 0, float(w), float(h));
  text(S.g, t, float(w) * 0.5f, float(h) * 0.68f, float(h) * 0.52f, "700", Canvas2D::parseColor(ink), "center", float(w) * 0.84f);
  return S.r;
}

} // namespace sl::room_art
