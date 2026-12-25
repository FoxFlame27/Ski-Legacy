#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>

namespace sl::uiw {
using namespace ui_color;

std::string upper(const std::string& s) {
  std::string o;
  o.reserve(s.size());
  for (size_t i = 0; i < s.size(); i++) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c == 0xC3 && i + 1 < s.size()) {
      unsigned char n = static_cast<unsigned char>(s[i + 1]);
      o += char(c);
      o += char(n >= 0xA0 && n != 0xB7 && n != 0xBF ? n - 0x20 : n);
      i++;
    } else o += char(std::toupper(c));
  }
  return o;
}

std::string thousands(long long v) {
  std::string s = std::to_string(v < 0 ? -v : v), o;
  for (size_t i = 0; i < s.size(); i++) { if (i && (s.size() - i) % 3 == 0) o += ','; o += s[i]; }
  return (v < 0 ? "-" : "") + o;
}

std::vector<std::string> wrap(const Ui& ui, const std::string& s, float size, UiFont f, float maxW, float tracking) {
  std::vector<std::string> out;
  std::string line, word;
  auto flushWord = [&]() {
    if (word.empty()) return;
    if (word.size() > 12 && ui.textWidth(word, size, f, tracking) > maxW) {   // (a word longer than a line, a chat's "aaaa...": broken where the line ends)
      if (!line.empty()) { out.push_back(line); line.clear(); }
      std::string part;
      for (size_t i = 0; i < word.size();) {
        size_t e = i + 1;
        while (e < word.size() && (static_cast<unsigned char>(word[e]) & 0xC0) == 0x80) e++;
        const std::string ch = word.substr(i, e - i);
        if (!part.empty() && ui.textWidth(part + ch, size, f, tracking) > maxW) { out.push_back(part); part.clear(); }
        part += ch;
        i = e;
      }
      line = part;
      word.clear();
      return;
    }
    std::string cand = line.empty() ? word : line + " " + word;
    if (!line.empty() && ui.textWidth(cand, size, f, tracking) > maxW) { out.push_back(line); line = word; } else line = cand;
    word.clear();
  };
  for (size_t i = 0; i <= s.size(); i++) {
    char ch = i < s.size() ? s[i] : ' ';
    if (ch == '\n') { flushWord(); out.push_back(line); line.clear(); continue; }
    if (ch != ' ') { word += ch; continue; }
    flushWord();
  }
  if (!line.empty()) out.push_back(line);
  return out;
}

std::string ellipsis(const Ui& ui, const std::string& s, float size, UiFont f, float maxW, float tracking) {
  if (ui.textWidth(s, size, f, tracking) <= maxW) return s;
  std::vector<uint32_t> cps = utf8Decode(s);
  auto enc = [](const std::vector<uint32_t>& v, size_t n) {
    std::string o;
    for (size_t i = 0; i < n && i < v.size(); i++) {
      uint32_t c = v[i];
      if (c < 0x80) o += char(c);
      else if (c < 0x800) { o += char(0xC0 | (c >> 6)); o += char(0x80 | (c & 63)); }
      else if (c < 0x10000) { o += char(0xE0 | (c >> 12)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
      else { o += char(0xF0 | (c >> 18)); o += char(0x80 | ((c >> 12) & 63)); o += char(0x80 | ((c >> 6) & 63)); o += char(0x80 | (c & 63)); }
    }
    return o;
  };
  for (size_t n = cps.size(); n > 0; n--) {
    std::string t = enc(cps, n);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    t += "\xE2\x80\xA6";
    if (ui.textWidth(t, size, f, tracking) <= maxW) return t;
  }
  return "\xE2\x80\xA6";
}

void paper(Ui& ui, float x, float y, float w, float h, int seed, float amp, float side, float u, const vec4& c, bool shadow) {
  Ui::Shadow sh{0, 6 * u, 14 * u, hex(0x00143c, 0.28f)};
  ui.brushClip(x, y, w, h, c, seed, amp, side, u, shadow ? &sh : nullptr);
}

namespace {
struct BtnPad { float l, r; };
BtnPad btnPad(float h, float u) {
  // .brush-btn (82u: 46 / 66), .big (100u: 46 / 80), .mid (74u: 40 / 60), .small (62u: 38 / 50)
  if (h > 95 * u) return {46 * u, 80 * u};
  if (h < 64 * u) return {38 * u, 50 * u};
  if (h < 78 * u) return {40 * u, 60 * u};
  return {46 * u, 66 * u};
}
} // namespace

float brushButtonWidth(Ui& ui, float minW, float h, float fs, const std::string& label, float u, const std::string& cap) {
  BtnPad p = btnPad(h, u);
  float w = p.l + ui.textWidth(label, fs, UiFont::CondItalic, 0.06f) + p.r;
  if (!cap.empty()) w += 14 * u + ui.kcWidth(u, cap);
  return std::max(minW, w);
}

float brushButton(Ui& ui, float x, float y, float minW, float h, float fs, const std::string& label, int seed, bool foc, float u, const std::string& cap, float alpha,
                  const vec4& fill, const vec4& inkIn) {
  BtnPad p = btnPad(h, u);
  float w = brushButtonWidth(ui, minW, h, fs, label, u, cap);
  const vec4 ink = inkIn.x < 0 ? blue : inkIn;
  ui.pushAlpha(alpha);
  if (foc) { ui.pushTranslate(14 * u, 0); ui.pushRotate(x + w / 2, y + h / 2, -3.14159265f / 180.f); ui.rect(x - 16 * u, y + h * 0.3f, 6 * u, h * 0.4f, red); }
  Ui::Shadow sh{0, 6 * u, 14 * u, a(hex(0x000000), 0.25f)};
  ui.brushStroke(x, y, w * (foc ? 1.05f : 1.f), h, fill, seed, 420, 96, &sh);
  float tx = x + p.l;
  tx += ui.textLH(tx, y, h, fs, UiFont::CondItalic, ink, label, UiAlign::Left, 0.06f);
  if (!cap.empty()) ui.kc(tx + 14 * u - fs * 0.06f, y + (h - ui.kcHeight(u)) / 2, u, cap, ink, vec4(0), vec4(ink.x, ink.y, ink.z, 0.45f));
  if (foc) { ui.popTransform(); ui.popTransform(); }
  ui.popAlpha();
  return w;
}

void medal(Ui& ui, float x, float y, float m, int kind, bool number) {
  const float R = m / 2, cx = x + R, cy = y + m * 1.22f - R;
  if (kind < 1 || kind > 3) {
    // .medal.none: a dashed ring
    float lw = std::max(1.5f * ui.dpr(), m * 0.06f);
    const int N = 14;
    for (int i = 0; i < N; i++) {
      float a0 = float(i) / N * 6.2831853f, a1 = a0 + 6.2831853f / N * 0.55f;
      ui.arc(cx, cy, R - lw / 2, a0, a1, lw, hex(0x1546c8, 0.32f));
    }
    return;
  }
  // the ribbon: left 17% .. 83%, the top 46% of the box; blue | red halves, a V cut into the top
  {
    float rx = x + m * 0.17f, rw = m * 0.66f, rh = m * 1.22f * 0.46f;
    auto P = [&](float fx, float fy) { return vec2(rx + rw * fx, y + rh * fy); };
    ui.polyAA({P(0, 0), P(0.34f, 0), P(0.5f, 0.44f), P(0.5f, 1), P(0.3f, 1)}, blue);
    ui.polyAA({P(0.5f, 0.44f), P(0.66f, 0), P(1, 0), P(0.7f, 1), P(0.5f, 1)}, red);
  }
  static const uint32_t G[3][4] = {{0xfff7d1, 0xffd75e, 0xe8a915, 0xb97c06}, {0xffffff, 0xe6ebf2, 0xaab4c2, 0x77818f}, {0xffe6cc, 0xe9a56b, 0xbb6c33, 0x84431a}};
  static const float ST[3][4] = {{0, 0.26f, 0.6f, 1}, {0, 0.28f, 0.64f, 1}, {0, 0.28f, 0.64f, 1}};
  const uint32_t* g = G[kind - 1];
  const float* st = ST[kind - 1];
  ui.boxShadow(cx - R, cy - R, m, m, R, 0, m * 0.06f, m * 0.14f, hex(0x00143c, 0.35f));
  // radial-gradient(circle at 34% 28%): rings shrinking toward the highlight (the gradient's radius: to the far corner)
  const vec2 focus(x + m * 0.34f, cy - R + m * 0.28f);
  const float far = std::hypot(m * 0.66f, m * 0.72f);
  const int N = 18;
  for (int i = 0; i < N; i++) {
    float t = 1 - float(i) / N;                       // 1 (the rim) .. towards 0 (the highlight)
    vec2 c = focus + (vec2(cx, cy) - focus) * t;
    float r = R * t;
    float gr = std::min(1.f, (glm::length(c - focus) + r) / far);   // the gradient position of this ring's far edge
    int k = gr <= st[1] ? 0 : gr <= st[2] ? 1 : 2;
    float f = (gr - st[k]) / std::max(1e-4f, st[k + 1] - st[k]);
    vec4 c0 = hex(g[k]), c1 = hex(g[k + 1]);
    ui.circle(c.x, c.y, std::max(r, 0.5f), c0 + (c1 - c0) * std::clamp(f, 0.f, 1.f));
  }
  ui.ring(cx, cy, R, m * 0.07f, kind == 1 ? hex(0xfff4c8, 0.55f) : hex(0xffffff, 0.55f));
  if (number) {
    static const uint32_t ink[3] = {0x784800, 0x3c4658, 0x602a0a};
    static const float ia[3] = {0.78f, 0.72f, 0.75f};
    float fs = m * 0.5f;
    std::string n = std::to_string(kind);
    ui.text(cx, cy - ui.lineHeight(fs, UiFont::CondItalic) / 2 + ui.dpr(), fs, UiFont::CondItalic, a(white, 0.6f), n, UiAlign::Center);
    ui.text(cx, cy - ui.lineHeight(fs, UiFont::CondItalic) / 2, fs, UiFont::CondItalic, hex(ink[kind - 1], ia[kind - 1]), n, UiAlign::Center);
  }
}

float hints(Ui& ui, float x, float y, float u, const std::vector<Hint>& hs, const vec4& col, const vec4& border, float maxX) {
  const float d = ui.dpr(), fs = std::max(11 * d, 11 * u), kh = ui.kcHeight(u), gap = std::max(4 * d, 6 * u);
  const vec4 shc = a(hex(0x000000), 0.5f);
  for (const Hint& h : hs) {
    float w = ui.textWidth(h.label, fs, UiFont::BodySemi, 0.1f);
    for (const std::string& c : h.caps) w += ui.kcWidth(u, c) + gap;
    if (x + w > maxX) break;
    for (size_t i = 0; i < h.caps.size(); i++) x += ui.kc(x, y, u, h.caps[i], col, vec4(0), border) + (i + 1 < h.caps.size() ? 4 * u : gap);
    float ty = y + (kh - ui.lineHeight(fs, UiFont::BodySemi)) / 2;
    ui.textShadow(x, ty, fs, UiFont::BodySemi, h.label, UiAlign::Left, 0.1f, 0, d, 6 * d, shc);
    x += ui.text(x, ty, fs, UiFont::BodySemi, col, h.label, UiAlign::Left, 0.1f) + 22 * u;
  }
  return x;
}

void glass(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha) {
  ui.boxShadow(x, y, w, h, r, 0, 4 * d, 18 * d, hex(0x020814, 0.30f * alpha));
  ui.roundRect(x, y, w, h, r, hex(0x0d1828, 0.62f * alpha));
  ui.roundRectStroke(x, y, w, h, r, std::max(1.f, d * 0.8f), hex(0xffffff, 0.13f * alpha));
}

float inkLH(Ui& ui, float x, float y, float lh, float size, UiFont f, const vec4& c, const std::string& s, UiAlign al, float tracking) {
  const float ty = y + (lh - ui.lineHeight(size, f)) / 2, d = ui.dpr();
  ui.textShadow(x, ty, size, f, s, al, tracking, 0, d, 7 * d, hex(0x04101f, 0.62f * c.w));
  return ui.textLH(x, y, lh, size, f, c, s, al, tracking);
}

float hudU(const Ui& ui) { return 0.3f * ui.dpr() + 0.7f * ui.cssU(); }

void pane(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha) {
  ui.boxShadow(x, y, w, h, r, 0, 8 * d, 30 * d, hex(0x020814, 0.36f * alpha));
  ui.roundRect(x, y, w, h, r, hex(0x0c1626, 0.84f * alpha));
  ui.roundRectStroke(x, y, w, h, r, std::max(1.f, d * 0.8f), hex(0xffffff, 0.12f * alpha));
}

float heading(Ui& ui, float x, float y, float u, const vec4& c, const std::string& s, UiAlign al) {
  return ui.textLH(x, y, 14 * u, std::max(10 * ui.dpr(), 10.5f * u), UiFont::BodyHeavy, c, s, al, 0.14f);
}

float keyWidth(Ui& ui, float h, const std::string& label) { return std::max(h, ui.textWidth(label, h * 0.52f, UiFont::BodyBold) + h * 0.56f); }
float key(Ui& ui, float x, float y, float h, const std::string& label, float alpha) {
  const float w = keyWidth(ui, h, label), r = h * 0.24f;
  ui.roundRect(x, y + h * 0.1f, w, h, r, hex(0x9fb0c6, alpha));   // (the cap's lower edge)
  ui.roundRect(x, y, w, h, r, a(white, alpha));
  ui.textLH(x + w / 2, y, h, h * 0.52f, UiFont::BodyBold, a(tone::dark, alpha), label, UiAlign::Center);
  return w;
}

void rowBack(Ui& ui, float x, float y, float w, float h, float u, float k, bool hov) {
  const float al = std::max(0.12f * k, hov ? 0.06f : 0.f);
  if (al > 0.003f) ui.roundRect(x, y, w, h, 8 * u, a(white, al));
  if (k > 0.01f) { const float bh = (h - 18 * u) * k; ui.roundRect(x + 5 * u, y + (h - bh) / 2, 3 * u, bh, 1.5f * u, a(tone::accent, k)); }
}

float buttonWidth(Ui& ui, float minW, float h, float fs, const std::string& label, const std::string& cap) {
  float w = ui.textWidth(label, fs, UiFont::BodyBold, 0.02f) + h * 0.9f;
  if (!cap.empty()) w += keyWidth(ui, h * 0.52f, cap) + h * 0.24f;
  return std::max(minW, w);
}
void button(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool foc, Btn kind, const std::string& cap, float alpha) {
  const float d = ui.dpr(), r = h * 0.24f;
  const vec4 c = kind == Btn::Warn ? tone::accent : kind == Btn::Main ? tone::amber : white;
  ui.pushAlpha(alpha);
  if (foc) {
    ui.boxShadow(x, y, w, h, r, 0, 3 * d, 16 * d, hex(0x020814, 0.4f));
    ui.roundRect(x, y, w, h, r, kind == Btn::Warn ? tone::accent : white);
  } else {
    ui.roundRect(x, y, w, h, r, a(c, kind == Btn::Plain ? 0.09f : 0.15f));
    ui.roundRectStroke(x, y, w, h, r, std::max(1.f, d), a(c, kind == Btn::Plain ? 0.2f : 0.55f));
  }
  const float kh = h * 0.52f, tw = ui.textWidth(label, fs, UiFont::BodyBold, 0.02f), kw = cap.empty() ? 0 : keyWidth(ui, kh, cap) + h * 0.24f;
  float tx = x + (w - tw - kw) / 2, ts = fs;
  if (tw + kw > w - h * 0.4f) { ts = fs * std::max(0.6f, (w - h * 0.4f - kw) / std::max(1.f, tw)); tx = x + (w - tw * ts / fs - kw) / 2; }
  const vec4 ink = foc ? (kind == Btn::Warn ? white : tone::dark) : kind == Btn::Plain ? white : c;
  tx += ui.textLH(tx, y, h, ts, UiFont::BodyBold, ink, label, UiAlign::Left, 0.02f);
  if (!cap.empty()) {
    const float kx = tx + h * 0.24f, ky = y + (h - kh) / 2, cw = keyWidth(ui, kh, cap);
    ui.roundRectStroke(kx, ky, cw, kh, kh * 0.24f, std::max(1.f, d * 1.2f), a(ink, 0.45f));
    ui.textLH(kx + cw / 2, ky, kh, kh * 0.52f, UiFont::BodyBold, a(ink, 0.85f), cap, UiAlign::Center);
  }
  ui.popAlpha();
}

float chipWidth(const Ui& ui, float h, const std::string& label) { return ui.textWidth(label, h * 0.54f, UiFont::BodyHeavy, 0.08f) + h * 0.9f; }
float chip(Ui& ui, float x, float y, float h, const vec4& c, const std::string& label, bool solid) {
  const float w = chipWidth(ui, h, label);
  ui.roundRect(x, y, w, h, h / 2, solid ? c : a(c, 0.2f));
  ui.textLH(x + h * 0.45f, y, h, h * 0.54f, UiFont::BodyHeavy, solid ? tone::dark : c, label, UiAlign::Left, 0.08f);
  return w;
}

void bar(Ui& ui, float x, float y, float w, float h, float frac, const vec4& c) {
  ui.roundRect(x, y, w, h, h / 2, tone::track);
  const float fw = w * std::clamp(frac, 0.f, 1.f);
  if (fw > 0.5f) ui.roundRect(x, y, std::max(fw, h), h, h / 2, c);
}

void scrim(Ui& ui, int side, float reach, float alpha) {
  const float W = float(ui.width()), H = float(ui.height());
  const vec4 c0 = hex(0x050b16, alpha);
  if (side == 2) { ui.rect(0, 0, W, H, c0); return; }
  // (smoothstep in a few steps: a straight ramp shows its end on snow)
  ui.gradientGrid(side == 0 ? 0 : W - reach, 0, reach, H, 12, 1, [&](float fx, float) { const float k = side == 0 ? 1 - fx : fx; return a(c0, k * k * (3 - 2 * k)); });
}

void runSign(Ui& ui, float cx, float cy, float r, int diff, const std::string& number) {
  static const uint32_t C[4] = {0x2fa35c, 0x2b6fe0, 0xe0342b, 0x15181d};
  ui.circle(cx, cy, r, white);
  ui.circle(cx, cy, r * 0.86f, hex(C[std::clamp(diff, 0, 3)]));
  if (!number.empty()) { const float fs = r * (number.size() > 2 ? 0.86f : 1.12f); ui.textLH(cx, cy - r, 2 * r, fs, UiFont::BodyBold, white, number, UiAlign::Center); }
}

void dart(Ui& ui, float cx, float cy, float r, float ang, const vec4& c) {
  const float cs = std::cos(ang), sn = std::sin(ang);
  auto P = [&](float x, float y) { return vec2(cx + (x * cs - y * sn) * r, cy + (x * sn + y * cs) * r); };
  // (two halves that meet in the notch: a fan from the tip stays convex)
  ui.polyAA({P(0, -1), P(0.78f, 0.86f), P(0, 0.46f)}, c);
  ui.polyAA({P(0, -1), P(0, 0.46f), P(-0.78f, 0.86f)}, c);
}

void turnArrow(Ui& ui, float cx, float cy, float s, float ang, const vec4& c) {
  const float PI_ = 3.14159265f, w = s * 0.15f, sg = ang < 0 ? -1.f : 1.f, m = std::min(std::fabs(ang), PI_);
  std::vector<vec2> p;
  vec2 tip, dir;
  if (m > 2.75f) {   // turn round: up, over and back down
    const float r = s * 0.17f;
    p.push_back(vec2(cx - sg * r, cy + s * 0.42f));
    for (int i = 0; i <= 12; i++) { const float t = PI_ * float(i) / 12; p.push_back(vec2(cx - sg * r * std::cos(t), cy - s * 0.12f - r * std::sin(t))); }
    tip = vec2(cx + sg * r, cy + s * 0.12f); dir = vec2(0, 1);
  } else {
    // up from the bottom, then round a bend of radius r into the new way
    const float r = s * 0.2f, off = -sg * s * 0.2f * std::min(1.f, m / 1.2f), y0 = cy + s * 0.44f, yb = cy + s * (m < 0.3f ? 0.1f : 0.02f);
    p.push_back(vec2(cx + off, y0));
    vec2 q(cx + off, yb);
    p.push_back(q);
    const int N = 10;
    float h = 0;
    for (int i = 0; i < N; i++) { const float dh = m / N; h += dh / 2; q += vec2(sg * std::sin(h), -std::cos(h)) * (r * dh); h += dh / 2; p.push_back(q); }
    dir = vec2(sg * std::sin(m), -std::cos(m));
    tip = q + dir * (s * (m < 0.3f ? 0.24f : 0.14f));
    p.push_back(tip);
  }
  ui.strokePath(p, w, c);
  const vec2 nrm(-dir.y, dir.x);
  const float hw = s * 0.2f, hl = s * 0.27f;
  ui.polyAA({tip + dir * hl, tip + nrm * hw, tip - nrm * hw}, c);
}

} // namespace sl::uiw
