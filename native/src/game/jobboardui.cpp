#include "game/jobboardui.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl {
using namespace ui_color;

namespace {
const UiFont NUM = UiFont::CondSemiItalic;
const char* DIFF_LABEL[4] = {"Medium", "Easy", "Medium", "Hard"};
vec4 diffCol(int k) { return k == 1 ? uiw::tone::green : k == 3 ? uiw::tone::accent : uiw::tone::sky; }
const char* kindName(const std::string& t) { return t == "delivery" ? "DELIVERY" : t == "rescue" ? "RESCUE" : t == "escort" ? "GUIDE" : t == "taxi" ? "TAXI" : "JOB"; }

/// the kinds' line icons in a 24-unit box of side s at (x, y)
void kindIcon(Ui& ui, const std::string& t, float x, float y, float s, const vec4& c) {
  const float k = s / 24, lw = 2 * k;
  auto P = [&](float px, float py) { return vec2(x + px * k, y + py * k); };
  auto L = [&](std::initializer_list<vec2> pts, bool closed = false) { ui.strokePath(std::vector<vec2>(pts), lw, c, closed); };
  if (t == "delivery") {
    L({P(3.5f, 7.5f), P(12, 3), P(20.5f, 7.5f), P(20.5f, 16.5f), P(12, 21), P(3.5f, 16.5f)}, true);
    L({P(3.5f, 7.5f), P(12, 12), P(20.5f, 7.5f)}); L({P(12, 12), P(12, 21)}); L({P(7.8f, 5.2f), P(16.2f, 9.7f)});
  } else if (t == "rescue") {
    ui.ring(x + 12 * k, y + 12 * k, 10.2f * k, lw, c);
    ui.rect(x + 10 * k, y + 6.8f * k, 4 * k, 10.4f * k, c); ui.rect(x + 6.8f * k, y + 10 * k, 10.4f * k, 4 * k, c);
  } else if (t == "escort") {
    L({P(5, 21), P(5, 3.5f)});
    ui.polyAA({P(5, 4), P(17, 4), P(14, 8), P(5, 8)}, vec4(c.x, c.y, c.z, c.w * 0.18f));
    ui.polyAA({P(5, 8), P(14, 8), P(17, 12), P(5, 12)}, vec4(c.x, c.y, c.z, c.w * 0.18f));
    L({P(5, 4), P(17, 4), P(14, 8), P(17, 12), P(5, 12)});
  } else if (t == "taxi") {
    L({P(4, 16.5f), P(4, 12), P(6, 7), P(18, 7), P(20, 12), P(20, 16.5f)}, true);
    L({P(4, 12), P(20, 12)}); L({P(9.5f, 4.5f), P(14.5f, 4.5f), P(14.5f, 7), P(9.5f, 7)}, true);
    ui.circle(x + 7.5f * k, y + 17.5f * k, 2.4f * k, c); ui.circle(x + 16.5f * k, y + 17.5f * k, 2.4f * k, c);
  }
}
void clockIcon(Ui& ui, float x, float y, float s, const vec4& c) {
  const float k = s / 24, lw = 2.4f * k;
  ui.ring(x + 12 * k, y + 12 * k, 10.2f * k, lw, c);
  ui.strokePath({vec2(x + 12 * k, y + 7 * k), vec2(x + 12 * k, y + 12 * k), vec2(x + 15 * k, y + 14 * k)}, lw, c);
}
/// three dots and the label; returns the width
float diffRow(Ui& ui, float x, float y, float lh, int dlev, float u, bool draw, bool label = true) {
  dlev = std::clamp(dlev, 1, 3);
  const float fs = 13 * u, dot = 8 * u, w = 3 * dot + 2 * 4 * u + (label ? 9 * u + ui.textWidth(DIFF_LABEL[dlev], fs, UiFont::BodySemi) : 0);
  if (!draw) return w;
  const vec4 c = diffCol(dlev);
  for (int k = 1; k <= 3; k++) ui.circle(x + float(k - 1) * (dot + 4 * u) + dot / 2, y + lh / 2, dot / 2, k <= dlev ? c : uiw::tone::track);
  if (label) ui.textLH(x + 3 * dot + 17 * u, y, lh, fs, UiFont::BodySemi, uiw::tone::dim, DIFF_LABEL[dlev]);
  return w;
}
std::string money(long long v) { return "$" + uiw::thousands(v); }
std::string payOf(const JobNote& o) { return o.payText.empty() ? money(o.reward) : o.payText; }
/// "TAKE THE JOB" -> "Take the job"
std::string sentence(std::string s) { for (size_t k = 1; k < s.size(); k++) s[k] = char(std::tolower(static_cast<unsigned char>(s[k]))); return s; }

/// the pane both screens share: the title over a hairline, a list left, the picked thing right
struct Pane { float x, y, w, h, lx, lw, rx, rw, cy, ch; };
Pane paneLayout(const Ui& ui, float in0) {
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  Pane P;
  P.w = std::min(1060 * u, W * 0.94f); P.h = std::min(620 * u, H * 0.8f);
  P.x = (W - P.w) / 2; P.y = (H - P.h) / 2 - 12 * u + 18 * u * (1 - in0);
  P.cy = P.y + 78 * u; P.ch = P.y + P.h - 22 * u - P.cy;
  P.lx = P.x + 16 * u; P.lw = (P.w - 32 * u) * 0.43f;
  P.rx = P.lx + P.lw + 34 * u; P.rw = P.x + P.w - 32 * u - P.rx;
  return P;
}
void drawPane(Ui& ui, const Pane& P, const std::string& title, const std::string& sub) {
  using namespace uiw;
  const float d = ui.dpr(), u = ui.cssU();
  scrim(ui, 2, 0, 0.5f);
  pane(ui, P.x, P.y, P.w, P.h, 16 * u, u);
  const float tw = ui.textLH(P.x + 32 * u, P.y + 14 * u, 48 * u, 32 * u, UiFont::CondItalic, white, title);
  if (!sub.empty()) ui.textLH(P.x + 32 * u + tw + 14 * u, P.y + 18 * u, 44 * u, 15 * u, UiFont::BodySemi, tone::faint, ellipsis(ui, sub, 15 * u, UiFont::BodySemi, P.w - tw - 80 * u));
  const float l = std::max(1.f, d * 0.8f);
  ui.rect(P.x + 32 * u, P.y + 66 * u, P.w - 64 * u, l, tone::line);
  ui.rect(P.lx + P.lw + 16 * u, P.cy, l, P.ch, tone::line);
}
void paneHints(Ui& ui, const Pane& P, const std::vector<uiw::Hint>& hs) {
  const float u = ui.cssU();
  uiw::hints(ui, P.x + 4 * u, P.y + P.h + 16 * u, u, hs, a(white, 0.82f), a(white, 0.5f), P.x + P.w);
}
struct Fact { std::string k, v; vec4 c; int diff = 0; std::string sign; int medal = 0; };
} // namespace

bool frameJobBoard(Ui& ui, const UiNav& nav, const Input& in, JobBoardView& v, double, double now) {
  using namespace uiw;
  const float d = ui.dpr(), u = ui.cssU();
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) v.openedAt = now;
  const double age = now - v.openedAt;
  const int nOff = int(v.offers.size()), base = v.hasCurrent ? 2 : 0, nFocus = base + nOff, nRows = nOff + (v.hasCurrent ? 1 : 0);
  const bool busy = v.hasCurrent;
  if (v.focus < 0 || v.focus >= nFocus) v.focus = nFocus ? (v.hasCurrent ? 1 : 0) : -1;
  if (v.detail >= nOff) v.detail = -1;
  if (v.detail >= 0) v.focus = base + v.detail;
  const float in0 = ease(age / 0.32);
  const Pane P = paneLayout(ui, in0);
  // ---- the rows (your job first), as tall as there is room for
  auto noteOf = [&](int row) -> const JobNote& { return v.hasCurrent ? (row == 0 ? v.current : v.offers[size_t(row - 1)]) : v.offers[size_t(row)]; };
  auto rowOfFocus = [&]() { return v.focus < 0 ? -1 : v.hasCurrent ? (v.focus < 2 ? 0 : v.focus - 1) : v.focus; };
  const float rowGap = 6 * u, rowH = nRows ? std::min(88 * u, (P.ch - rowGap * float(nRows - 1)) / float(nRows)) : 0;
  auto rowY = [&](int i) { return P.cy + float(i) * (rowH + rowGap); };
  int row = rowOfFocus();
  // ---- the picked one's buttons
  const float bh = 48 * u, by = P.cy + P.ch - bh, bg = 12 * u, bw = (P.rw - bg) / 2;
  auto offAt = [&](int r) { const JobNote& o = noteOf(r); return busy || o.locked; };

  // ---- input
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  auto inRect = [&](float x, float y, float w, float h) { return mouseOk && nav.mouse.x >= x && nav.mouse.x <= x + w && nav.mouse.y >= y && nav.mouse.y <= y + h; };
  bool close = false;
  int hoverRow = -1, hoverBtn = -1;
  for (int i = 0; i < nRows; i++) if (inRect(P.lx, rowY(i), P.lw, rowH)) hoverRow = i;
  if (row >= 0) for (int i = 0; i < 2; i++) if (inRect(P.rx + float(i) * (bw + bg), by, bw, bh)) hoverBtn = i;
  auto pick = [&](int r) { v.detail = -1; v.focus = v.hasCurrent ? (r == 0 ? 1 : r + 1) : r; row = r; };
  int press = -1;   // 0 the left button, 1 the right one
  if (nav.click && mouseOk) {
    if (hoverBtn >= 0) press = hoverBtn;
    else if (hoverRow >= 0) pick(hoverRow);
    else if (!inRect(P.x, P.y, P.w, P.h)) close = true;
  }
  const bool cur = v.hasCurrent && row == 0;
  if (press < 0 && !close && row >= 0) {
    const int step = (nav.down ? 1 : 0) - (nav.up ? 1 : 0);
    if (step) pick((row + step + nRows) % nRows);
    else if (cur) {
      if (nav.left) v.focus = 0; else if (nav.right) v.focus = 1;
      if (nav.confirm) press = v.focus;
    } else if (v.detail < 0) {
      if ((nav.confirm || nav.right) && !busy) { v.detail = v.focus - base; v.dFocus = offAt(row) ? 1 : 0; v.detailAt = now; }
    } else {
      if (nav.left || nav.right) v.dFocus = offAt(row) ? 1 : 1 - v.dFocus;
      if (nav.confirm) press = v.dFocus;
    }
  }
  if (nav.cancel || nav.menu) { if (v.detail >= 0) v.detail = -1; else close = true; }
  if (press >= 0 && row >= 0 && !close) {
    if (v.hasCurrent && row == 0) {
      if (press == 0) { auto f = v.cancel; auto c2 = v.closed; if (f) f(); if (c2) c2(); return false; }
      close = true;
    } else if (press == 0) {
      if (!offAt(row)) { const int i = row - (v.hasCurrent ? 1 : 0); auto f = v.take; auto c2 = v.closed; if (f) f(i); if (c2) c2(); return false; }
    } else if (v.detail >= 0) v.detail = -1;
    else close = true;
  }
  if (close) { if (v.closed) v.closed(); return false; }

  // ---- draw
  ui.pushAlpha(float(std::clamp(age / 0.22, 0.0, 1.0)));
  drawPane(ui, P, "Jobs", v.place);
  if (!nRows) {
    ui.textLH(P.x + P.w / 2, P.cy + P.ch / 2 - 26 * u, 26 * u, 18 * u, UiFont::BodyBold, white, "Nothing pinned up right now", UiAlign::Center);
    ui.textLH(P.x + P.w / 2, P.cy + P.ch / 2 + 2 * u, 22 * u, 14 * u, UiFont::BodySemi, tone::faint, "Check back later.", UiAlign::Center);
  }
  for (int i = 0; i < nRows; i++) {
    const JobNote& o = noteOf(i);
    const bool mine = v.hasCurrent && i == 0, sel = i == row;
    const float e = ease((age - 0.05 - 0.05 * i) / 0.35), y = rowY(i) + 10 * u * (1 - e), x = P.lx;
    ui.pushAlpha(e * (o.locked && !mine && !sel ? 0.6f : 1.f));
    rowBack(ui, x, y, P.lw, rowH, u, sel ? 1.f : 0.f, hoverRow == i);
    const vec4 kc = mine ? tone::amber : white;
    ui.circle(x + 40 * u, y + rowH / 2, 21 * u, a(kc, 0.12f));
    kindIcon(ui, o.type, x + 28 * u, y + rowH / 2 - 12 * u, 24 * u, kc);
    const float tx = x + 76 * u, tw = x + P.lw - 16 * u - tx, fs = 15.5f * u;
    const std::vector<std::string> full = wrap(ui, o.title, fs, UiFont::BodyBold, tw);
    std::vector<std::string> ls(full.begin(), full.begin() + long(std::min<size_t>(rowH > 78 * u ? 2 : 1, full.size())));
    if (ls.size() < full.size() && !ls.empty()) ls.back() = ellipsis(ui, full.size() > 1 && ls.size() == 1 ? o.title : ls.back() + " " + full[ls.size()], fs, UiFont::BodyBold, tw);
    const float lh = 20 * u, sub = 20 * u, th = lh * float(ls.size()) + 3 * u + sub;
    float ty = y + (rowH - th) / 2;
    for (const auto& l : ls) { ui.textLH(tx, ty, lh, fs, UiFont::BodyBold, white, l); ty += lh; }
    ty += 3 * u;
    if (mine) ui.textLH(tx, ty, sub, 13 * u, UiFont::BodySemi, tone::amber, ellipsis(ui, "Your job", 13 * u, UiFont::BodySemi, tw));
    else if (o.locked) ui.textLH(tx, ty, sub, 13 * u, UiFont::BodySemi, tone::dim, ellipsis(ui, o.lockText.empty() ? "Not available yet" : o.lockText, 13 * u, UiFont::BodySemi, tw));
    else {
      float px = tx;
      px += ui.textLH(px, ty, sub, 14 * u, UiFont::BodyBold, tone::amber, payOf(o)) + 14 * u;
      px += ui.textLH(px, ty, sub, 13 * u, UiFont::BodySemi, tone::dim, o.minutes) + 14 * u;
      if (px + diffRow(ui, 0, 0, 0, o.diff, u, false, false) < x + P.lw - 12 * u) diffRow(ui, px, ty, sub, o.diff, u, true, false);
    }
    ui.popAlpha();
  }
  // ---- the picked one
  if (row >= 0) {
    const JobNote& o = noteOf(row);
    const bool mine = v.hasCurrent && row == 0, off = !mine && offAt(row);
    const float x = P.rx, w = P.rw;
    float y = P.cy + 4 * u;
    const vec4 kc = mine ? tone::amber : tone::accent;
    kindIcon(ui, o.type, x, y - 2 * u, 18 * u, kc);
    heading(ui, x + 26 * u, y, u, kc, mine ? "YOUR JOB" : kindName(o.type));
    y += 24 * u;
    std::vector<std::string> tl = wrap(ui, o.title, 28 * u, UiFont::CondItalic, w);
    if (tl.size() > 3) tl.resize(3);
    for (const auto& l : tl) { ui.textLH(x, y, 32 * u, 28 * u, UiFont::CondItalic, white, l); y += 32 * u; }
    if (!o.client.empty()) { y += 4 * u; ui.textLH(x, y, 20 * u, 14 * u, UiFont::BodySemi, tone::faint, ellipsis(ui, o.client, 14 * u, UiFont::BodySemi, w)); y += 20 * u; }
    y += 12 * u;
    // the facts and the warning stand over the buttons; the brief gets what is left
    std::vector<std::string> warn;
    if (!mine && busy) warn = wrap(ui, "You are already on a job: finish it or cancel it first.", 14 * u, UiFont::BodySemi, w);
    else if (!mine && o.locked) warn = wrap(ui, o.lockText.empty() ? "Not available yet" : o.lockText, 14 * u, UiFont::BodySemi, w);
    float fy = by - 20 * u - (warn.empty() ? 0 : 20 * u * float(warn.size()) + 6 * u) - (mine ? 0 : 52 * u);
    const std::vector<std::string> bl = wrap(ui, mine ? o.status : o.brief, 15 * u, UiFont::BodyMed, w);
    for (size_t i = 0; i < bl.size(); i++) {
      if (y + 23 * u > fy - 10 * u) break;
      const bool last = i + 1 < bl.size() && y + 46 * u > fy - 10 * u;
      ui.textLH(x, y, 23 * u, 15 * u, UiFont::BodyMed, a(white, 0.86f), last ? ellipsis(ui, bl[i] + " " + bl[i + 1], 15 * u, UiFont::BodyMed, w) : bl[i]);
      y += 23 * u;
    }
    if (!mine) {
      ui.rect(x, fy, w, std::max(1.f, d * 0.8f), tone::line);
      const std::string tip = !o.tipText.empty() ? o.tipText : o.bonus ? "up to " + money(o.bonus) : "\xE2\x80\x94";
      const std::vector<Fact> fs = {{"PAY", payOf(o), tone::amber}, {"TIP", tip, white}, {"TIME", o.minutes, white}, {"DIFFICULTY", "", white, o.diff}};
      float used = 0;
      std::vector<float> fw;
      for (const Fact& f : fs) { fw.push_back(std::max(ui.textWidth(f.k, 10.5f * u, UiFont::BodyHeavy, 0.14f), f.diff ? diffRow(ui, 0, 0, 0, f.diff, u, false) : ui.textWidth(f.v, 17 * u, UiFont::BodyBold))); used += fw.back(); }
      const float sp = std::max(10 * u, (w - used) / float(fs.size() - 1)), k = std::min(1.f, (w - 30 * u) / used);
      float fx = x;
      for (size_t i = 0; i < fs.size(); i++) {
        heading(ui, fx, fy + 13 * u, u, tone::faint, fs[i].k);
        if (fs[i].diff) diffRow(ui, fx, fy + 29 * u, 22 * u, fs[i].diff, u, true);
        else ui.textLH(fx, fy + 29 * u, 22 * u, 17 * u * k, UiFont::BodyBold, fs[i].c, fs[i].v);
        fx += fw[i] * k + sp;
      }
      fy += 52 * u + 6 * u;
      for (const auto& l : warn) { ui.textLH(x, fy, 20 * u, 14 * u, UiFont::BodySemi, tone::accent, l); fy += 20 * u; }
    }
    if (mine) {
      button(ui, x, by, bw, bh, 15 * u, "Cancel job", v.focus == 0 || hoverBtn == 0, Btn::Warn);
      button(ui, x + bw + bg, by, bw, bh, 15 * u, "Keep going", hoverBtn >= 0 ? hoverBtn == 1 : v.focus == 1);
    } else {
      const bool open = v.detail >= 0;
      button(ui, x, by, bw, bh, 15 * u, sentence(o.takeText.empty() ? "TAKE THE JOB" : o.takeText), !off && (hoverBtn >= 0 ? hoverBtn == 0 : open && v.dFocus == 0), Btn::Main, "", off ? 0.45f : 1.f);
      button(ui, x + bw + bg, by, bw, bh, 15 * u, open ? "Back" : "Close", hoverBtn >= 0 ? hoverBtn == 1 : open && v.dFocus == 1);
    }
  }
  std::vector<Hint> hs;
  hs.push_back({{nav.usingPad ? prompts::K(in, "updown") : std::string("\xE2\x86\x91 \xE2\x86\x93")}, "Pick a job"});
  hs.push_back({{prompts::K(in, "confirm")}, v.detail >= 0 || cur ? "Choose" : "Open"});
  hs.push_back({{prompts::K(in, "cancel")}, v.detail >= 0 ? "Back" : "Close"});
  paneHints(ui, P, hs);
  ui.popAlpha();
  return true;
}

// ============================================================================ the RACING stand
/// the piste-style sign of a course's level: a green disc, a blue one, a black diamond, ringed red for Expert
void drawDiffSign(Ui& ui, float cx, float cy, const std::string& level, float u) {
  const float s = 13 * u, ring = std::max(1.2f * ui.dpr(), 1.7f * u);
  std::string l;
  for (char c : level) l += char(std::tolower(static_cast<unsigned char>(c)));
  if (l == "hard" || l == "expert") {
    const float k = s * 0.62f;
    auto dia = [&](float r, const vec4& c) { ui.polyAA({vec2(cx, cy - r), vec2(cx + r, cy), vec2(cx, cy + r), vec2(cx - r, cy)}, c); };
    if (l == "expert") dia(k + ring * 3.2f, hex(0xd9221c));
    dia(k + ring * 1.4f, white); dia(k, hex(0x111418));
    return;
  }
  ui.circle(cx, cy, s / 2 + ring, white);
  ui.circle(cx, cy, s / 2, l == "easy" ? hex(0x1f9d4a) : hex(0x1f5fd6));
}
namespace {
std::string ordLow(int n) { int t = n % 100; return std::to_string(n) + (t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th"); }
} // namespace

bool frameRaceStand(Ui& ui, const UiNav& nav, const Input& in, RaceStandView& v, double dt, double now) {
  using namespace uiw;
  const float d = ui.dpr(), u = ui.cssU();
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) v.openedAt = now;
  const double age = now - v.openedAt;
  const int n = int(v.courses.size());
  if (!n) { if (v.closed) v.closed(); return false; }
  v.i = std::clamp(v.i, 0, n - 1);
  const float in0 = ease(age / 0.32);
  const Pane P = paneLayout(ui, in0);
  // ---- the rows
  const float rowH = 60 * u, rowGap = 4 * u, rowsY = P.cy, rowsH = P.ch;
  const float contentH = float(n) * (rowH + rowGap) - rowGap, maxScroll = std::max(0.f, contentH - rowsH);
  // ---- the picked course: its facts, the AI's strength, the buttons (from the bottom up)
  static const char* DIFFS[4] = {"Easy", "Medium", "Hard", "Superhard"};
  const float x = P.rx, w = P.rw, bh = 48 * u, by = P.cy + P.ch - bh, bg = 12 * u, bw = (w - bg) / 2;
  const float segH = 38 * u, segY = by - 26 * u - segH, segW = w / 4;
  const RaceStandView::C& c = v.courses[size_t(v.i)];

  // ---- input (racestand.js key())
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  auto inRect = [&](float rx, float ry, float rw, float rh) { return mouseOk && nav.mouse.x >= rx && nav.mouse.x <= rx + rw && nav.mouse.y >= ry && nav.mouse.y <= ry + rh; };
  int hoverRow = -1, hoverDiff = -1;
  if (inRect(P.lx, rowsY, P.lw, rowsH)) for (int k = 0; k < n; k++) { const float ry = rowsY + float(k) * (rowH + rowGap) - v.scroll; if (nav.mouse.y >= ry && nav.mouse.y <= ry + rowH) hoverRow = k; }
  for (int k = 0; k < 4; k++) if (inRect(x + float(k) * segW, segY, segW, segH)) hoverDiff = k;
  const bool hoverStart = inRect(x, by, bw, bh), hoverClose = inRect(x + bw + bg, by, bw, bh);
  bool close = false, start = false;
  v.frames++;
  if (v.frames > 1) {
    if (nav.cancel || nav.menu) close = true;
    else if (nav.up) { v.i = (v.i + n - 1) % n; v.reveal = true; }
    else if (nav.down) { v.i = (v.i + 1) % n; v.reveal = true; }
    else if (nav.left) v.diff = std::max(0, v.diff - 1);
    else if (nav.right) v.diff = std::min(3, v.diff + 1);
    else if (nav.confirm) start = true;
    if (nav.click && mouseOk) {
      if (hoverRow >= 0) v.i = hoverRow;
      else if (hoverDiff >= 0) v.diff = hoverDiff;
      else if (hoverStart) start = true;
      else if (hoverClose || !inRect(P.x, P.y, P.w, P.h)) close = true;
    }
  }
  if (nav.wheel != 0 && inRect(P.lx, rowsY, P.lw, rowsH)) v.scrollTarget = std::clamp(v.scrollTarget - nav.wheel * 64 * u, 0.f, maxScroll);
  if (std::fabs(nav.stickR.y) > 0.2f) v.scrollTarget = std::clamp(v.scrollTarget + nav.stickR.y * float(dt) * 900 * u, 0.f, maxScroll);
  if (start) { int ci = v.i, df = v.diff; auto f = v.start; auto c2 = v.closed; if (c2) c2(); if (f) f(ci, df); return false; }
  if (close) { if (v.closed) v.closed(); return false; }
  if (v.reveal) {
    v.reveal = false;
    const float ry = float(v.i) * (rowH + rowGap);
    if (ry < v.scrollTarget) v.scrollTarget = ry; else if (ry + rowH > v.scrollTarget + rowsH) v.scrollTarget = ry + rowH - rowsH;
  }
  v.scrollTarget = std::clamp(v.scrollTarget, 0.f, maxScroll);
  v.scroll += (v.scrollTarget - v.scroll) * float(1 - std::exp(-dt * 14));

  // ---- draw
  ui.pushAlpha(float(std::clamp(age / 0.22, 0.0, 1.0)));
  drawPane(ui, P, "Racing", "Just for fun, no prize money");
  ui.pushClip(P.lx, rowsY - 1, P.lw, rowsH + 2);
  for (int k = 0; k < n; k++) {
    const RaceStandView::C& q = v.courses[size_t(k)];
    const float ry = rowsY + float(k) * (rowH + rowGap) - v.scroll, rx = P.lx, rw = P.lw - (maxScroll > 0 ? 10 * u : 0);
    if (ry + rowH < rowsY || ry > rowsY + rowsH) continue;
    rowBack(ui, rx, ry, rw, rowH, u, k == v.i ? 1.f : 0.f, hoverRow == k);
    ui.textLH(rx + 40 * u, ry, rowH, 17 * u, NUM, k == v.i ? white : tone::faint, std::to_string(k + 1), UiAlign::Right);
    const std::string place = q.bestPlace > 0 ? ordLow(q.bestPlace) : "";
    const float right = rx + rw - 16 * u, pw = place.empty() ? 0 : 34 * u, nx = rx + 54 * u, avail = right - 22 * u - pw - 10 * u - nx;
    if (!place.empty()) ui.textLH(right, ry, rowH, 14 * u, UiFont::BodyBold, q.bestPlace <= 3 ? tone::amber : tone::dim, place, UiAlign::Right);
    drawDiffSign(ui, right - pw - 8 * u, ry + rowH / 2, q.level, u);
    ui.textLH(nx, ry + 10 * u, 21 * u, 15.5f * u, UiFont::BodyBold, white, ellipsis(ui, q.name, 15.5f * u, UiFont::BodyBold, avail));
    ui.textLH(nx, ry + 31 * u, 18 * u, 12.5f * u, UiFont::BodySemi, tone::faint, ellipsis(ui, q.tagline, 12.5f * u, UiFont::BodySemi, avail));
  }
  ui.popClip();
  if (maxScroll > 0) {
    const float sh = rowsH * rowsH / contentH, sy = rowsY + (rowsH - sh) * v.scroll / maxScroll;
    ui.roundRect(P.lx + P.lw - 4 * u, sy, 3 * u, sh, 1.5f * u, a(white, 0.28f));
  }
  // ---- the picked course
  {
    float y = P.cy + 4 * u;
    heading(ui, x, y, u, tone::accent, "COURSE " + std::to_string(v.i + 1) + " \xC2\xB7 14 RIVALS");
    y += 22 * u;
    std::vector<std::string> tl = wrap(ui, c.name, 30 * u, UiFont::CondItalic, w);
    if (tl.size() > 2) tl.resize(2);
    for (const auto& l : tl) { ui.textLH(x, y, 34 * u, 30 * u, UiFont::CondItalic, white, l); y += 34 * u; }
    y += 6 * u;
    const float factsY = segY - 20 * u - 14 * u - 22 * u - 52 * u;
    const std::vector<std::string> bl = wrap(ui, c.tagline, 15 * u, UiFont::BodyMed, w);
    for (size_t i = 0; i < bl.size() && y + 23 * u < factsY - 8 * u; i++) { ui.textLH(x, y, 23 * u, 15 * u, UiFont::BodyMed, a(white, 0.86f), bl[i]); y += 23 * u; }
    char len[32];
    if (c.length >= 1000) std::snprintf(len, sizeof len, "%.1f km", c.length / 1000); else std::snprintf(len, sizeof len, "%d m", int(std::lround(c.length)));
    const std::string best = c.bestPlace > 0 ? ordLow(c.bestPlace) : c.best > 0 ? std::to_string(int(c.best) / 60) + ":" + (int(c.best) % 60 < 10 ? "0" : "") + std::to_string(int(c.best) % 60) : "\xE2\x80\x94";
    ui.rect(x, factsY, w, std::max(1.f, d * 0.8f), tone::line);
    Fact fs[4] = {{"LENGTH", len, white}, {"DROP", std::to_string(c.drop) + " m", white}, {"LEVEL", c.level.empty() ? "\xE2\x80\x94" : c.level, white}, {"BEST", best, c.medal ? tone::amber : white}};
    fs[2].sign = c.level;
    if (c.bestPlace > 0) fs[3].medal = c.medal;
    float used = 0, fw[4];
    for (int i = 0; i < 4; i++) { fw[i] = std::max(ui.textWidth(fs[i].k, 10.5f * u, UiFont::BodyHeavy, 0.14f), (fs[i].sign.empty() ? 0 : 22 * u) + (fs[i].medal ? 26 * u : 0) + ui.textWidth(fs[i].v, 17 * u, UiFont::BodyBold)); used += fw[i]; }
    const float sp = std::max(10 * u, (w - used) / 3), k = std::min(1.f, (w - 30 * u) / used);
    float fx = x;
    for (int i = 0; i < 4; i++) {
      heading(ui, fx, factsY + 13 * u, u, tone::faint, fs[i].k);
      float vx = fx;
      if (!fs[i].sign.empty()) { drawDiffSign(ui, vx + 8 * u, factsY + 40 * u, fs[i].sign, u); vx += 22 * u; }
      vx += ui.textLH(vx, factsY + 29 * u, 22 * u, 17 * u * k, UiFont::BodyBold, fs[i].c, fs[i].v);
      if (fs[i].medal) medal(ui, vx + 8 * u, factsY + 40 * u - 11 * u, 18 * u, fs[i].medal, false);
      fx += fw[i] * k + sp;
    }
    // the rivals' strength: one switch of four
    heading(ui, x, segY - 22 * u, u, tone::faint, "RIVALS");
    ui.roundRect(x, segY, w, segH, 10 * u, a(white, 0.08f));
    for (int q = 0; q < 4; q++) {
      const float sx = x + float(q) * segW;
      const bool on = q == v.diff;
      if (on) ui.roundRect(sx + 3 * u, segY + 3 * u, segW - 6 * u, segH - 6 * u, 8 * u, white);
      else if (hoverDiff == q) ui.roundRect(sx + 3 * u, segY + 3 * u, segW - 6 * u, segH - 6 * u, 8 * u, a(white, 0.08f));
      float fs2 = 14 * u;
      const float tw = ui.textWidth(DIFFS[q], fs2, UiFont::BodyBold);
      if (tw > segW - 12 * u) fs2 *= (segW - 12 * u) / tw;
      ui.textLH(sx + segW / 2, segY, segH, fs2, UiFont::BodyBold, on ? tone::dark : tone::dim, DIFFS[q], UiAlign::Center);
    }
    button(ui, x, by, bw, bh, 15 * u, "Start race", !hoverClose, Btn::Main);
    button(ui, x + bw + bg, by, bw, bh, 15 * u, "Close", hoverClose);
  }
  std::vector<Hint> hs;
  hs.push_back({{nav.usingPad ? prompts::K(in, "updown") : std::string("\xE2\x86\x91 \xE2\x86\x93")}, "Course"});
  hs.push_back({{nav.usingPad ? prompts::K(in, "leftright") : std::string("\xE2\x86\x90 \xE2\x86\x92")}, "Rivals"});
  hs.push_back({{prompts::K(in, "confirm")}, "Start"});
  hs.push_back({{prompts::K(in, "cancel")}, "Close"});
  paneHints(ui, P, hs);
  ui.popAlpha();
  return true;
}

} // namespace sl
