#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>

namespace sl::uiw {
using namespace ui_color;

namespace { int softStyle = 0; }
SoftStyle::SoftStyle() { softStyle++; }
SoftStyle::~SoftStyle() { softStyle--; }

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

std::string lower(std::string s) {
  for (size_t i = 0; i < s.size(); i++) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c == 0xC3 && i + 1 < s.size()) { const unsigned char n = static_cast<unsigned char>(s[++i]); if (n >= 0x80 && n <= 0x9E && n != 0x97) s[i] = char(n + 0x20); }
    else if (c < 0x80) s[i] = char(std::tolower(c));
  }
  return s;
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
  if (!softStyle) {
    const float kh = ui.kcHeight(u), fs = kh * 0.74f;
    // (a strip of its own under them: they stand on snow as well as on a board's foot, where it does not show)
    float xe = x - 20 * u;
    for (const Hint& h : hs) {
      float w = ui.textWidth(h.label, fs, UiFont::Cond) + 6 * u;
      for (const std::string& c : h.caps) w += keyWidth(ui, kh, c) + 3 * u;
      if (xe + 20 * u + w > maxX) break;
      xe += w + 18 * u;
    }
    const float sh = kh + 10 * u;
    if (xe > x) slab(ui, x - 10 * u - LEAN * sh / 2, y - 5 * u, std::min(xe + 14 * u, maxX) - x + 10 * u, sh, a(live::ink, col.w));
    for (const Hint& h : hs) {
      const std::string label = h.label.empty() ? h.label : h.label.substr(0, 1) + lower(h.label.substr(1));
      float w = ui.textWidth(label, fs, UiFont::Cond) + 6 * u;
      for (const std::string& c : h.caps) w += keyWidth(ui, kh, c) + 3 * u;
      if (x + w > maxX) break;
      for (const std::string& c : h.caps) x += key(ui, x, y, kh, c, col.w) + 3 * u;
      x += 4 * u + ui.textLH(x + 4 * u, y, kh, fs, UiFont::Cond, a(white, col.w), label) + 20 * u;
    }
    return x;
  }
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

// ---------------------------------------------------------------- the live family
void slab(Ui& ui, float x, float y, float w, float h, const vec4& c, bool leanL, bool leanR) {
  const float y0 = std::round(y), y1 = std::round(y + h), k = LEAN * (y1 - y0);
  if (w <= 0 || y1 <= y0 || c.w <= 0) return;
  const float x0 = leanL ? x : std::round(x), x1 = leanR ? x + w : std::round(x + w), fl = leanL ? 0.5f : 0.f, fr = leanR ? 0.5f : 0.f;
  const float t0 = x0 + (leanL ? k : 0), t1 = x1 + (leanR ? k : 0);
  const vec4 z(c.x, c.y, c.z, 0);
  UiVertex v[18];
  int n = 0;
  // (the leaning edges fade over a pixel; flat strips that share no pixel, so a fading bar shows no darker rim)
  auto strip = [&](float ta, float ba, float tb, float bb, const vec4& ca, const vec4& cb) {
    const UiVertex A{vec2(ta, y0), vec2(0), ca}, B{vec2(tb, y0), vec2(0), cb}, C{vec2(bb, y1), vec2(0), cb}, D{vec2(ba, y1), vec2(0), ca};
    v[n++] = A; v[n++] = B; v[n++] = C; v[n++] = A; v[n++] = C; v[n++] = D;
  };
  if (leanL) strip(t0 - fl, x0 - fl, t0 + fl, x0 + fl, z, c);
  strip(t0 + fl, x0 + fl, t1 - fr, x1 - fr, c, c);
  if (leanR) strip(t1 - fr, x1 - fr, t1 + fr, x1 + fr, c, z);
  ui.mesh(gfx::Texture{}, v, size_t(n));
}

void strap(Ui& ui, float x, float y, float h, const std::vector<Seg>& segs, bool leanL, bool leanR) {
  float xe = x;
  for (const Seg& s : segs) xe += std::max(0.f, s.w);
  // from the right end, each laid over the next one's upright start: no gap shows in a leaning joint
  for (size_t i = segs.size(); i-- > 0;) {
    const float w = std::max(0.f, segs[i].w);
    xe -= w;
    if (w <= 0) continue;
    if (i == 0) slab(ui, xe, y, w, h, segs[i].c, leanL, i + 1 < segs.size() || leanR);
    else slab(ui, xe - 1, y, w + 1, h, segs[i].c, false, i + 1 < segs.size() || leanR);
  }
}

void wayBoard(Ui& ui, float x, float y, float w, float h, const vec4& c, int point) {
  const float t = h * 0.42f;
  if (point < 0) ui.polyAA({vec2(x, y + h / 2), vec2(x + t, y), vec2(x + w, y), vec2(x + w, y + h), vec2(x + t, y + h)}, c);
  else if (point > 0) ui.polyAA({vec2(x + w, y + h / 2), vec2(x + w - t, y + h), vec2(x, y + h), vec2(x, y), vec2(x + w - t, y)}, c);
  else ui.rect(std::round(x), std::round(y), std::round(w), std::round(h), c);
}

void scale(Ui& ui, float x, float y, float w, float h, int n, int major, float frac, const vec4& on, const vec4& off) {
  const float t = std::max(1.f, std::round(h * 0.16f));
  for (int i = 0; i <= n; i++) {
    const float th = major > 0 && i % major == 0 ? h : h * 0.55f, k = float(i) / float(n);
    slab(ui, x + (w - t) * k, y + h - th, t, th, k <= frac + 1e-4f && frac > 0 ? on : off);
  }
}

vec4 runColor(int diff) {
  static const vec4 C[4] = {live::green, live::blue, live::red, live::ink};
  return C[std::clamp(diff, 0, 3)];
}

const char* runName(int diff) {
  static const char* N[4] = {"Green run", "Blue run", "Red run", "Black run"};
  return N[std::clamp(diff, 0, 3)];
}

vec4 metal(int place) {
  static const uint32_t M[3] = {0xf2b90f, 0xb9c1ca, 0xc27a3e};
  return hex(M[std::clamp(place, 1, 3) - 1]);
}

void runSignOn(Ui& ui, float cx, float cy, float r, int diff) {
  const float h = 2 * r + r * 0.62f, w = 2 * r + r * 0.9f;
  slab(ui, cx - w / 2 - LEAN * h / 2, cy - h / 2, w, h, white);
  ui.circle(cx, cy, r, runColor(diff));
}

std::string plain(const std::string& s, bool names) {
  // (only what is all capitals: "Legacy World Downhill" and "Super-G" stay)
  bool up = false;
  for (size_t i = 0; i < s.size(); i++) {
    if (s[i] >= 'a' && s[i] <= 'z') return s;
    if (static_cast<unsigned char>(s[i]) == 0xC3 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) >= 0xA0) return s;
    up = up || (s[i] >= 'A' && s[i] <= 'Z');
  }
  if (!up) return s;
  std::string o = lower(s);
  bool head = true;
  for (size_t i = 0; i < o.size(); i++) {
    if (o[i] == ' ' || o[i] == '-') { head = head || names; continue; }
    if (!head) continue;
    if (static_cast<unsigned char>(o[i]) == 0xC3 && i + 1 < o.size()) { const std::string c = upper(o.substr(i, 2)); o[i] = c[0]; o[i + 1] = c[1]; }
    else o[i] = char(std::toupper(static_cast<unsigned char>(o[i])));
    head = false;
  }
  return o;
}

namespace {
/// a key's name as core/prompts.cpp writes it, standing by itself in a sentence
bool longKey(const std::string& w) {
  static const char* K[] = {"SPACE", "SHIFT", "CTRL", "ALT", "CMD", "ENTER", "ESC", "TAB", "BACKSPACE", "MOUSE", "WHEEL", "LB", "RB", "LT", "RT", "LS", "RS", "L1", "R1", "L2", "R2", "L3", "R3", "ZL", "ZR",
                            "VIEW", "MENU", "SHARE", "OPTIONS", "\xE2\x9C\x95", "\xE2\x97\x8B", "\xE2\x96\xA1", "\xE2\x96\xB3", "\xE2\x86\x90", "\xE2\x86\x91", "\xE2\x86\x92", "\xE2\x86\x93"};
  for (const char* k : K) if (w == k) return true;
  return false;
}
struct KeyRun { std::string t; bool cap; };
/// the sentence cut into lettering and keys: a long name anywhere, one letter only where a key is meant ("press E",
/// "\xC2\xB7 E to race", "Q / R")
std::vector<KeyRun> keyRuns(const std::string& s) {
  std::vector<KeyRun> out;
  std::string run, prev;
  for (size_t i = 0; i < s.size();) {
    if (s[i] == ' ') { run += s[i++]; continue; }
    size_t e = s.find(' ', i);
    if (e == std::string::npos) e = s.size();
    std::string w = s.substr(i, e - i), tail;
    while (w.size() > 1 && (w.back() == ':' || w.back() == ',' || w.back() == '.')) { tail = w.back() + tail; w.pop_back(); }
    size_t n0 = e;
    while (n0 < s.size() && s[n0] == ' ') n0++;
    const size_t n1 = std::min(s.find(' ', n0), s.size());
    const std::string next = n0 < s.size() ? s.substr(n0, n1 - n0) : "";
    size_t len = 0;
    for (const char ch : w) len += (static_cast<unsigned char>(ch) & 0xC0) != 0x80;
    const bool asked = lower(prev) == "press" || lower(prev) == "hold", one = len == 1 && !(w[0] >= 'a' && w[0] <= 'z') && ((w[0] >= 'A' && w[0] <= 'Z') || asked);
    const bool named = tail.size() == 1 && tail[0] == ':' && one;   // ("F: sit down")
    if (named) tail.clear();
    const bool listed = named || (prev == "\xC2\xB7" && ((w != "A" && w != "I") || (!next.empty() && next[0] >= 'A' && next[0] <= 'Z'))) || prev == "/" || next == "/" || (prev == "\xC2\xB7" && next == "to");
    if (longKey(w) || (one && (asked || listed))) {
      if (!run.empty()) out.push_back({run, false});
      out.push_back({w, true});
      run = tail;
    } else run += w + tail;
    prev = w;
    i = e;
  }
  if (!run.empty()) out.push_back({run, false});
  // (the texts join their parts with a dot: on screen a comma, before or after a key nothing but room)
  const std::string dot = " \xC2\xB7 ";
  for (size_t r = 0; r < out.size(); r++) {
    if (out[r].cap) continue;
    std::string& t = out[r].t;
    if (r == 0 && t.rfind("\xC2\xB7 ", 0) == 0) t.erase(0, 3);
    if (r + 1 == out.size() && t.size() > 3 && t.compare(t.size() - 3, 3, " \xC2\xB7") == 0) t.replace(t.size() - 3, 3, ",");
    for (size_t q; (q = t.find(dot)) != std::string::npos;) t.replace(q, 4, q == 0 || q + 4 == t.size() ? "   " : ", ");
  }
  return out;
}
} // namespace

float keyedWidth(Ui& ui, const std::string& s, float size, UiFont f) {
  float w = 0;
  for (const KeyRun& r : keyRuns(s)) w += r.cap ? keyWidth(ui, size * 1.12f, r.t) : ui.textWidth(r.t, size, f);
  return w;
}
float keyedLH(Ui& ui, float x, float y, float lh, float size, UiFont f, const vec4& c, const std::string& s, bool dark, UiAlign al) {
  const float w = al == UiAlign::Left ? 0 : keyedWidth(ui, s, size, f), x0 = al == UiAlign::Center ? x - w / 2 : al == UiAlign::Right ? x - w : x, kh = size * 1.12f;
  float at = x0;
  for (const KeyRun& r : keyRuns(s)) at += r.cap ? key(ui, at, y + (lh - kh) / 2, kh, r.t, c.w, dark) : ui.textLH(at, y, lh, size, f, c, r.t);
  return at - x0;
}

int gradeOf(const std::string& rating) {
  const std::string l = lower(rating);
  return l == "easy" ? 0 : l == "medium" ? 1 : l == "hard" ? 2 : l == "expert" || l == "superhard" ? 3 : -1;
}

void wayArrow(Ui& ui, float cx, float cy, float s, float ang, const vec4& c) {
  const float cs = std::cos(ang), sn = std::sin(ang);
  auto P = [&](float x, float y) { return vec2(cx + (x * cs - y * sn) * s, cy + (x * sn + y * cs) * s); };
  ui.polyAA({P(0, -0.5f), P(0.4f, -0.06f), P(-0.4f, -0.06f)}, c);
  ui.polyAA({P(-0.135f, -0.08f), P(0.135f, -0.08f), P(0.135f, 0.5f), P(-0.135f, 0.5f)}, c);
}

float edgeText(Ui& ui, float x, float cy, float size, UiFont f, const vec4& c, const std::string& s, UiAlign al, float tracking) {
  return ui.textHalo(x, cy - ui.lineHeight(size, f) / 2, size, f, c, a(live::ink, 0.8f * c.w), std::clamp(size * 0.045f, 1.1f * ui.dpr(), 2.6f * hudU(ui)), s, al, tracking);
}

void wipeName(Ui& ui, float cx, float cy, float size, const std::string& s, double age, double life, float maxW) {
  const double T = 0.2;
  if (s.empty() || age < 0 || age > life + T) return;
  const UiFont F = UiFont::CondHeavy;
  float w = ui.textWidth(s, size, F);
  if (w > maxW) { size *= maxW / w; w = maxW; }
  const float h = size * 1.04f, bw = LEAN * h + size * 0.1f, pad = size * 0.12f, x0 = cx - w / 2 - pad, run = w + 2 * pad, y = cy - h / 2;
  const bool out = age > life;
  const float k = ease((out ? age - life : age) / T), at = x0 + run * k;
  ui.pushClip(out ? at : x0 - pad, y - size, out ? x0 + run + pad - at : std::max(0.f, at - x0 + pad), h + 2 * size);
  edgeText(ui, cx, cy, size, F, white, s, UiAlign::Center);
  ui.popClip();
  // (the bar covers the cut, and is gone once it has run through)
  if (k < 0.999f) slab(ui, at - bw / 2 - LEAN * h / 2, y, bw * std::min(1.f, (1 - k) * 5), h, live::red);
}

void statusBar(Ui& ui, float u, const vec4& lead, const std::string& title, const std::string& value, const std::string& sub, float frac) {
  Ui::Tabular tab(ui);
  const float h = (frac >= 0 ? 60 : 46) * u, sh = sub.empty() ? 0 : 30 * u, fs = 27 * u, vs = 34 * u, ss = 19 * u, lw = 13 * u, tx = lw + LEAN * (h + sh) + 10 * u;
  const float vw = value.empty() ? 0 : ui.textWidth(value, vs, UiFont::CondHeavy) + 24 * u;
  const float w = std::max({tx + ui.textWidth(title, fs, UiFont::CondBold) + vw + 24 * u, tx + keyedWidth(ui, sub, ss, UiFont::Cond) + 24 * u, 300 * u}), y = float(ui.height()) - 108 * u - h - sh, lh = frac >= 0 ? h - 16 * u : h;
  if (sh > 0) slab(ui, 0, y + h, w, sh, live::white, false, true);
  slab(ui, 0, y, w + LEAN * sh, h, live::ink, false, true);
  slab(ui, 0, y, lw + LEAN * sh, h, lead, false, true);
  if (sh > 0) slab(ui, 0, y + h, lw, sh, lead, false, true);
  ui.textLH(tx, y, lh, fs, UiFont::CondBold, white, title);
  if (!value.empty()) ui.textLH(w - 16 * u, y, lh, vs, UiFont::CondHeavy, white, value, UiAlign::Right);
  if (frac >= 0) scale(ui, tx - 4 * u, y + h - 18 * u, w - 16 * u - tx, 11 * u, 40, 10, std::clamp(frac, 0.f, 1.f), lead, a(white, 0.28f));
  if (sh > 0) keyedLH(ui, tx, y + h, sh, ss, UiFont::Cond, live::ink, sub, true);
}

void said(Ui& ui, const std::string& who, const std::string& text, double age, double dur) {
  if (age < 0 || age >= dur || text.empty()) return;
  const float u = liveU(ui), W = float(ui.width()), H = float(ui.height());
  const float k = std::min(ease(age / 0.18), float(std::clamp((dur - age) / 0.18, 0.0, 1.0)));
  const float fs = 23 * u, lh = 28 * u, nh = 26 * u, ns = 18 * u;
  const std::vector<std::string> ls = wrap(ui, text, fs, UiFont::Cond, std::min(W * 0.55f, 600 * u));
  float tw = 0;
  for (const std::string& l : ls) tw = std::max(tw, ui.textWidth(l, fs, UiFont::Cond));
  const float h = 14 * u + lh * float(ls.size()), nw = ui.textWidth(who, ns, UiFont::CondBold) + 26 * u, w = std::max(tw + 40 * u + LEAN * h, nw + 40 * u), x = (W - w - LEAN * h) / 2, y = H - 46 * u - footTaken() - h;   // (on the foot line, or just over the prompt)
  ui.pushAlpha(k);
  slab(ui, x, y, w, h, live::ink);
  slab(ui, x + LEAN * h, y - nh, nw, nh, live::blue);
  ui.textLH(x + LEAN * h + (nw + LEAN * nh) / 2, y - nh, nh, ns, UiFont::CondBold, white, who, UiAlign::Center);
  float ty = y + 7 * u;
  for (const std::string& l : ls) { ui.textLH(x + LEAN * h + 18 * u, ty, lh, fs, UiFont::Cond, white, l); ty += lh; }
  ui.popAlpha();
}

float board(Ui& ui, float x, float w, float u, const std::string& title, const std::string& sub, const std::string& right, float alpha) {
  const float H = float(ui.height()), hh = 78 * u, lead = 9 * u;
  ui.rect(x, 0, w, H, a(live::white, alpha));
  ui.rect(x, 0, w, hh, a(live::ink, alpha));
  slab(ui, x, 0, lead, hh, a(live::red, alpha), false, true);
  const float tx = x + BOARD_IN * u, rx = x + w - 18 * u;
  Ui::Tabular tab(ui);
  const float rw = right.empty() ? 0 : ui.textWidth(right, 25 * u, UiFont::CondItalic) + 16 * u, room = rx - tx - rw;
  float fs = 34 * u;
  const float tw = ui.textWidth(title, fs, UiFont::CondHeavy);
  if (tw > room) fs *= std::max(0.6f, room / tw);
  const float ty = sub.empty() ? 0 : -9 * u;
  ui.textLH(tx, ty + 6 * u, hh - 8 * u, fs, UiFont::CondHeavy, a(white, alpha), ellipsis(ui, title, fs, UiFont::CondHeavy, room));
  if (!sub.empty()) ui.textLH(tx, hh - 29 * u, 20 * u, 16 * u, UiFont::Cond, a(live::onInk, alpha), ellipsis(ui, sub, 16 * u, UiFont::Cond, rx - tx));
  if (!right.empty()) ui.textLH(rx, ty + 6 * u, hh - 8 * u, 25 * u, UiFont::CondItalic, a(white, alpha), right, UiAlign::Right);
  return hh;
}

void boardRow(Ui& ui, float x, float y, float w, float h, float k, bool hov) {
  if (hov && k < 0.99f) ui.rect(x, y, w, h, live::snow);
  if (k > 0.01f) { ui.rect(x, y, w, h, a(live::ink, k)); ui.rect(x, y, 9 * ui.cssU(), h, a(live::red, k)); }
}

void boardTab(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool open, bool hov) {
  if (open) ui.rect(x, y, w, h, live::white);
  const float tw = ui.textWidth(label, fs, UiFont::CondBold);
  if (tw > w - 8 * hudU(ui)) fs *= (w - 8 * hudU(ui)) / tw;
  ui.textLH(x + w / 2, y, h, fs, UiFont::CondBold, open ? live::ink : hov ? live::white : live::onInk, label, UiAlign::Center);
}

float boardLine(Ui& ui, float x, float y, float w, float h, float u, const std::string& label, const std::string& value, const vec4& c) {
  const float lw = ui.textLH(x, y, h, 18 * u, UiFont::Cond, live::onWhite, label), l = std::max(1.f, std::round(u));
  float fs = 21 * u;
  const float room = w - lw - 10 * u, tw = ui.textWidth(value, fs, UiFont::CondBold);
  if (tw > room) fs *= std::max(0.7f, room / tw);
  const std::string t = ellipsis(ui, value, fs, UiFont::CondBold, room);
  ui.textLH(x + w, y, h, fs, UiFont::CondBold, c, t, UiAlign::Right);
  ui.rect(x, y + h - l, w, l, live::mist);
  return x + w - ui.textWidth(t, fs, UiFont::CondBold);
}

void boardButton(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool foc, const std::string& cap, bool off, float in) {
  ui.rect(x, y, w, h, off ? live::snow : foc ? live::red : live::ink);
  const vec4 c = off ? a(live::onWhite, 0.8f) : white;
  const float kh = h * 0.5f, kw = cap.empty() || off ? 0 : keyWidth(ui, kh, cap) + h * 0.26f;
  if (in <= 0) in = h * 0.34f;
  ui.textLH(x + in, y, h, fs, UiFont::CondBold, c, ellipsis(ui, label, fs, UiFont::CondBold, w - in - h * 0.26f - kw));
  if (kw > 0) key(ui, x + w - h * 0.26f - keyWidth(ui, kh, cap), y + (h - kh) / 2, kh, cap);
}

// ---------------------------------------------------------------- the pieces the map shares
void glass(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha) {
  if (!softStyle) { ui.rect(x, y, w, h, a(live::ink, 0.94f * alpha)); return; }
  ui.boxShadow(x, y, w, h, r, 0, 4 * d, 18 * d, hex(0x020814, 0.30f * alpha));
  ui.roundRect(x, y, w, h, r, hex(0x0d1828, 0.62f * alpha));
  ui.roundRectStroke(x, y, w, h, r, std::max(1.f, d * 0.8f), hex(0xffffff, 0.13f * alpha));
}

float inkLH(Ui& ui, float x, float y, float lh, float size, UiFont f, const vec4& c, const std::string& s, UiAlign al, float tracking) {
  if (!softStyle) {   // (on snow, rock and woods alike: a dark strip under it, as tall as the line, so that lines stand as one block)
    const float w = ui.textWidth(s, size, f, tracking), x0 = al == UiAlign::Right ? x - w : al == UiAlign::Center ? x - w / 2 : x, p = size * 0.42f;
    if (w <= 0) return 0;
    ui.rect(x0 - p, std::round(y), w + 2 * p, std::round(y + lh) - std::round(y), a(live::ink, c.w));
    ui.textLH(x0, y, lh, size, f, c, s, UiAlign::Left, tracking);
    return w;
  }
  const float ty = y + (lh - ui.lineHeight(size, f)) / 2, d = ui.dpr();
  ui.textShadow(x, ty, size, f, s, al, tracking, 0, d, 7 * d, hex(0x04101f, 0.62f * c.w));
  return ui.textLH(x, y, lh, size, f, c, s, al, tracking);
}

float hudU(const Ui& ui) { return 0.3f * ui.dpr() + 0.7f * ui.cssU(); }
namespace { float hudSize = 1; }
void setHudSize(float k) { hudSize = k; }
static float footPx = 0;
void setFootTaken(float h) { footPx = h; }
float footTaken() { return footPx; }
float liveU(const Ui& ui) { return hudU(ui) * hudSize; }

void pane(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha) {
  if (!softStyle) {   // (the lead block at its edge, as on every bar)
    ui.rect(x, y, w, h, a(live::ink, 0.96f * alpha));
    ui.rect(x, y, 5 * hudU(ui), h, a(live::red, alpha));
    return;
  }
  ui.boxShadow(x, y, w, h, r, 0, 8 * d, 30 * d, hex(0x020814, 0.36f * alpha));
  ui.roundRect(x, y, w, h, r, hex(0x0c1626, 0.84f * alpha));
  ui.roundRectStroke(x, y, w, h, r, std::max(1.f, d * 0.8f), hex(0xffffff, 0.12f * alpha));
}

float heading(Ui& ui, float x, float y, float u, const vec4& c, const std::string& s, UiAlign al) {
  if (!softStyle) return ui.textLH(x, y, 14 * u, 15 * u, UiFont::CondBold, c, s, al, 0.02f);
  return ui.textLH(x, y, 14 * u, std::max(10 * ui.dpr(), 10.5f * u), UiFont::BodyHeavy, c, s, al, 0.14f);
}

namespace {
bool isArrow(const std::string& l) { return l == "\xE2\x86\x90" || l == "\xE2\x86\x91" || l == "\xE2\x86\x92" || l == "\xE2\x86\x93"; }
/// two arrows on one key (a pair): up and down, left and right
bool isArrows(const std::string& l) { return l.size() == 7 && l[3] == ' ' && isArrow(l.substr(0, 3)) && isArrow(l.substr(4)); }
bool isPsGlyph(const std::string& l) { return l == "\xE2\x9C\x95" || l == "\xE2\x97\x8B" || l == "\xE2\x96\xA1" || l == "\xE2\x96\xB3"; }
/// what stands on a key: an arrow, a PlayStation button's shape, else its name
void keyFace(Ui& ui, float cx, float cy, float h, const std::string& l, const vec4& c) {
  if (l == "\xE2\x80\x94") return;   // (nothing bound: a blank key)
  if (isArrows(l)) { keyFace(ui, cx - h * 0.3f, cy, h * 0.9f, l.substr(0, 3), c); keyFace(ui, cx + h * 0.3f, cy, h * 0.9f, l.substr(4), c); }
  else if (isArrow(l)) {
    const vec2 d = l == "\xE2\x86\x90" ? vec2(-1, 0) : l == "\xE2\x86\x91" ? vec2(0, -1) : l == "\xE2\x86\x92" ? vec2(1, 0) : vec2(0, 1), n(-d.y, d.x), m(cx, cy);
    ui.polyAA({m + d * (h * 0.22f), m - d * (h * 0.14f) + n * (h * 0.24f), m - d * (h * 0.14f) - n * (h * 0.24f)}, c);
  } else if (isPsGlyph(l)) {
    const float s = h * 0.23f, lw = std::max(1.5f * ui.dpr(), h * 0.1f);
    if (l == "\xE2\x9C\x95") { ui.capsule(vec2(cx - s, cy - s), vec2(cx + s, cy + s), lw, c, false); ui.capsule(vec2(cx - s, cy + s), vec2(cx + s, cy - s), lw, c, false); }
    else if (l == "\xE2\x97\x8B") ui.ring(cx, cy, s * 1.2f, lw, c);
    else if (l == "\xE2\x96\xA1") ui.roundRectStroke(cx - s, cy - s, 2 * s, 2 * s, 0, lw, c);
    else ui.strokePath({vec2(cx, cy - s * 1.1f), vec2(cx + s * 1.15f, cy + s * 0.85f), vec2(cx - s * 1.15f, cy + s * 0.85f)}, lw, c, true);
  } else ui.textLH(cx, cy - h / 2, h, h * 0.72f, UiFont::CondBold, c, l, UiAlign::Center);
}
} // namespace

float keyWidth(Ui& ui, float h, const std::string& label) {
  if (softStyle) return std::max(h, ui.textWidth(label, h * 0.52f, UiFont::BodyBold) + h * 0.56f);
  return isArrow(label) || isPsGlyph(label) ? h : isArrows(label) ? h * 1.5f : std::max(h, ui.textWidth(label, h * 0.72f, UiFont::CondBold) + h * 0.5f);
}
float key(Ui& ui, float x, float y, float h, const std::string& label, float alpha, bool dark) {
  const float w = keyWidth(ui, h, label), r = h * 0.24f;
  if (!softStyle) {
    ui.rect(x, y, w, h, a(dark ? live::ink : white, alpha));
    keyFace(ui, x + w / 2, y + h / 2, h, label, a(dark ? white : live::ink, alpha));
    return w;
  }
  ui.roundRect(x, y + h * 0.1f, w, h, r, hex(0x9fb0c6, alpha));   // (the cap's lower edge)
  ui.roundRect(x, y, w, h, r, a(white, alpha));
  ui.textLH(x + w / 2, y, h, h * 0.52f, UiFont::BodyBold, a(tone::dark, alpha), label, UiAlign::Center);
  return w;
}

void rowBack(Ui& ui, float x, float y, float w, float h, float u, float k, bool hov) {
  if (!softStyle) {
    const float al = std::max(0.17f * k, hov ? 0.08f : 0.f);
    if (al > 0.003f) ui.rect(x, y, w, h, a(white, al));
    if (k > 0.01f) ui.rect(x, y, 5 * u * k, h, live::red);
    return;
  }
  const float al = std::max(0.12f * k, hov ? 0.06f : 0.f);
  if (al > 0.003f) ui.roundRect(x, y, w, h, 8 * u, a(white, al));
  if (k > 0.01f) { const float bh = (h - 18 * u) * k; ui.roundRect(x + 5 * u, y + (h - bh) / 2, 3 * u, bh, 1.5f * u, a(tone::accent, k)); }
}

float buttonWidth(Ui& ui, float minW, float h, float fs, const std::string& label, const std::string& cap) {
  float w = softStyle ? ui.textWidth(label, fs, UiFont::BodyBold, 0.02f) + h * 0.9f : ui.textWidth(label, fs * 1.2f, UiFont::CondBold) + h * 0.8f;
  if (!cap.empty()) w += keyWidth(ui, h * 0.52f, cap) + h * 0.24f;
  return std::max(minW, w);
}
void button(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool foc, Btn kind, const std::string& cap, float alpha) {
  if (!softStyle) {
    ui.pushAlpha(alpha);
    ui.rect(x, y, w, h, foc ? (kind == Btn::Plain ? white : live::red) : a(white, 0.16f));
    const vec4 ink = foc && kind == Btn::Plain ? live::ink : white;
    const float kh = h * 0.52f, kw = cap.empty() ? 0 : keyWidth(ui, kh, cap) + h * 0.24f;
    float fz = fs * 1.2f, tw = ui.textWidth(label, fz, UiFont::CondBold);
    if (tw + kw > w - h * 0.4f) { const float k = std::max(0.6f, (w - h * 0.4f - kw) / std::max(1.f, tw)); fz *= k; tw *= k; }
    const float tx = x + (w - tw - kw) / 2;
    ui.textLH(tx, y, h, fz, UiFont::CondBold, ink, label);
    if (!cap.empty()) key(ui, tx + tw + h * 0.24f, y + (h - kh) / 2, kh, cap, 1, foc && kind == Btn::Plain);
    ui.popAlpha();
    return;
  }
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

float chipWidth(const Ui& ui, float h, const std::string& label) { if (!softStyle) return ui.textWidth(label, h * 0.74f, UiFont::CondBold) + h * 0.7f; return ui.textWidth(label, h * 0.54f, UiFont::BodyHeavy, 0.08f) + h * 0.9f; }
float chip(Ui& ui, float x, float y, float h, const vec4& c, const std::string& label, bool solid) {
  const float w = chipWidth(ui, h, label);
  if (!softStyle) {   // (lettering on the full tone: dark on the light ones, white on red)
    const bool light = c.x * 0.3f + c.y * 0.6f + c.z * 0.1f > 0.56f;
    ui.rect(x, y, w, h, c);
    ui.textLH(x + h * 0.35f, y, h, h * 0.74f, UiFont::CondBold, light ? live::ink : white, label);
    return w;
  }
  ui.roundRect(x, y, w, h, h / 2, solid ? c : a(c, 0.2f));
  ui.textLH(x + h * 0.45f, y, h, h * 0.54f, UiFont::BodyHeavy, solid ? tone::dark : c, label, UiAlign::Left, 0.08f);
  return w;
}

void bar(Ui& ui, float x, float y, float w, float h, float frac, const vec4& c) {
  if (!softStyle) { const float th = std::max(h, 7 * hudU(ui)); scale(ui, x, y + h / 2 - th / 2, w - LEAN * th, th, std::max(8, int(w / (4.5f * hudU(ui)))), 5, std::clamp(frac, 0.f, 1.f), c, a(white, 0.3f)); return; }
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
  ui.circle(cx, cy, r * 0.86f, softStyle ? hex(C[std::clamp(diff, 0, 3)]) : runColor(diff));
  if (!number.empty() && !softStyle) { ui.textLH(cx, cy - r, 2 * r, r * (number.size() > 2 ? 1.05f : 1.4f), UiFont::CondBold, white, number, UiAlign::Center); return; }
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
