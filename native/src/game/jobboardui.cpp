#include "game/jobboardui.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl {
using namespace ui_color;

namespace {
const char* DIFF_LABEL[4] = {"Medium", "Easy", "Medium", "Hard"};
const char* kindName(const std::string& t) { return t == "delivery" ? "Delivery" : t == "rescue" ? "Rescue" : t == "escort" ? "Guide" : t == "taxi" ? "Taxi" : "Job"; }

/// the kinds' pictograms, solid like the ones on piste signs, in a 24-unit box of side s at (x, y); what is cut out of
/// them shows the ground
void kindIcon(Ui& ui, const std::string& t, float x, float y, float s, const vec4& c, const vec4& ground) {
  const float k = s / 24;
  auto P = [&](float px, float py) { return vec2(x + px * k, y + py * k); };
  auto R = [&](float px, float py, float w, float h, const vec4& q) { ui.polyAA({P(px, py), P(px + w, py), P(px + w, py + h), P(px, py + h)}, q); };
  auto B = [&](float ax, float ay, float bx, float by, float w) { ui.capsule(P(ax, ay), P(bx, by), w * k, c); };
  if (t == "delivery") {          // a parcel, its lid and its tape
    R(1.5f, 4, 21, 6, c); R(3, 11.6f, 18, 9.4f, c);
    R(10, 4, 4, 6, ground); R(11, 4, 2, 6, c); R(10, 11.6f, 4, 4.4f, ground); R(11, 11.6f, 2, 3.4f, c);
  } else if (t == "rescue") {     // the mountain rescue's cross
    R(8.2f, 1.6f, 7.6f, 20.8f, c); R(1.6f, 8.2f, 20.8f, 7.6f, c);
  } else if (t == "escort") {     // a guide and the guest behind
    ui.circle(P(16.4f, 4.2f).x, P(16.4f, 4.2f).y, 2.5f * k, c);
    B(15, 8.6f, 12.4f, 13.2f, 4.2f); B(12.6f, 13.6f, 16.4f, 15.6f, 3.2f); B(16.4f, 15.6f, 14.4f, 19.4f, 2.8f); B(15.6f, 9.4f, 20, 11.6f, 2);
    B(8.6f, 19.2f, 22.4f, 22, 1.8f); B(20, 11, 21, 18.4f, 1.1f);
    ui.circle(P(6.2f, 7.4f).x, P(6.2f, 7.4f).y, 1.9f * k, c);
    B(5.2f, 11, 3.8f, 14, 3.1f); B(4, 14.2f, 6.6f, 15.6f, 2.4f); B(6.6f, 15.6f, 5.2f, 18, 2); B(1, 17.6f, 9.4f, 19.3f, 1.4f);
  } else if (t == "taxi") {       // a car from the front, its sign on the roof
    R(8, 1.6f, 8, 4, c);
    ui.polyAA({P(6, 6.4f), P(18, 6.4f), P(20.4f, 12.2f), P(3.6f, 12.2f)}, c);
    ui.polyAA({P(7.5f, 8), P(16.5f, 8), P(18, 11.8f), P(6, 11.8f)}, ground);
    R(2.4f, 12, 19.2f, 6.6f, c); R(3, 18, 4.4f, 4, c); R(16.6f, 18, 4.4f, 4, c);
    ui.circle(P(6, 15.2f).x, P(6, 15.2f).y, 1.5f * k, ground); ui.circle(P(18, 15.2f).x, P(18, 15.2f).y, 1.5f * k, ground); R(9.4f, 14.4f, 5.2f, 1.6f, ground);
  }
}
/// a kind's pictogram: white on a square, like the signs in the lift stations
void kindSign(Ui& ui, const std::string& t, float x, float y, float w, float h, float s, const vec4& ground) {
  ui.rect(x, y, w, h, ground);
  kindIcon(ui, t, x + (w - s) / 2, y + (h - s) / 2, s, white, ground);
}
std::string money(long long v) { return "$" + uiw::thousands(v); }
/// (a range as "$150 to 1,500")
std::string payOf(const JobNote& o) {
  std::string t = o.payText.empty() ? money(o.reward) : o.payText;
  if (const size_t k = t.find("\xE2\x80\x93"); k != std::string::npos) t.replace(k, 3, " to ");
  return t;
}
/// "TAKE THE JOB" -> "Take the job"
std::string sentence(std::string s) { for (size_t k = 1; k < s.size(); k++) s[k] = char(std::tolower(static_cast<unsigned char>(s[k]))); return s; }

/// the sheet both screens share: a dark head with the title, the list down its left, the picked thing on white at the right
struct Pane { float x, y, w, h, lx, lw, rx, rw, cy, ch, u; };
Pane paneLayout(const Ui& ui, float in0, float tall = 560) {
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  Pane P;
  P.u = u;
  P.w = std::round(std::min(1060 * u, W * 0.94f)); P.h = std::round(std::min(tall * u, H * 0.8f));
  P.x = std::round((W - P.w) / 2); P.y = std::round((H - P.h) / 2 - 12 * u + 18 * u * (1 - in0));
  P.cy = P.y + std::round(72 * u); P.ch = P.y + P.h - P.cy;
  P.lx = P.x; P.lw = std::round(P.w * 0.43f);
  P.rx = P.lx + P.lw + 28 * u; P.rw = P.x + P.w - 28 * u - P.rx;
  return P;
}
void drawPane(Ui& ui, const Pane& P, const std::string& title, const std::string& sub) {
  using namespace uiw;
  const float u = P.u, hh = P.cy - P.y, lead = 9 * u, lx = P.x + BOARD_IN * u;
  ui.rect(0, 0, float(ui.width()), float(ui.height()), a(live::ink, 0.45f));
  ui.rect(P.x, P.y, P.w, hh, live::ink);
  slab(ui, P.x, P.y, lead, hh, live::red, false, true);
  ui.rect(P.lx, P.cy, P.lw, P.ch, live::snow);
  ui.rect(P.lx + P.lw, P.cy, P.w - P.lw, P.ch, live::white);
  const float tw = ui.textLH(lx, P.y, hh, 42 * u, UiFont::CondHeavy, white, title);
  if (!sub.empty()) ui.textLH(P.x + P.w - 28 * u, P.y, hh, 22 * u, UiFont::CondBold, live::onInk, ellipsis(ui, sub, 22 * u, UiFont::CondBold, P.x + P.w - 28 * u - lx - tw - 24 * u), UiAlign::Right);
}
void paneHints(Ui& ui, const Pane& P, const std::vector<uiw::Hint>& hs) {
  uiw::hints(ui, P.x + 14 * P.u, P.y + P.h + 14 * P.u, P.u, hs, a(white, 0.95f), a(white, 0.5f), P.x + P.w);
}
} // namespace

bool frameJobBoard(Ui& ui, const UiNav& nav, const Input& in, JobBoardView& v, double, double now) {
  using namespace uiw;
  const float u = ui.cssU();
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) v.openedAt = now;
  const double age = now - v.openedAt;
  const int nOff = int(v.offers.size()), base = v.hasCurrent ? 2 : 0, nFocus = base + nOff, nRows = nOff + (v.hasCurrent ? 1 : 0);
  const bool busy = v.hasCurrent;
  if (v.focus < 0 || v.focus >= nFocus) v.focus = nFocus ? (v.hasCurrent ? 1 : 0) : -1;
  if (v.detail >= nOff) v.detail = -1;
  if (v.detail >= 0) v.focus = base + v.detail;
  const float in0 = ease(age / 0.32);
  const Pane P = paneLayout(ui, in0, std::clamp(72.f + 100.f * float(nRows), 500.f, 560.f));
  // ---- the rows (your job first), as tall as there is room for
  auto noteOf = [&](int row) -> const JobNote& { return v.hasCurrent ? (row == 0 ? v.current : v.offers[size_t(row - 1)]) : v.offers[size_t(row)]; };
  auto rowOfFocus = [&]() { return v.focus < 0 ? -1 : v.hasCurrent ? (v.focus < 2 ? 0 : v.focus - 1) : v.focus; };
  const float rowGap = std::max(1.f, std::round(u)), rowH = nRows ? std::min(108 * u, (P.ch - rowGap * float(nRows - 1)) / float(nRows)) : 0;
  auto rowY = [&](int i) { return P.cy + float(i) * (rowH + rowGap); };
  int row = rowOfFocus();
  // ---- the picked one's buttons
  const float bh = 50 * u, by = P.cy + P.ch - bh - 24 * u, bg = 6 * u, bw = (P.rw - bg) / 2;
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
    ui.textLH(P.rx, P.cy + 24 * u, 34 * u, 30 * u, UiFont::CondBold, live::ink, "Nothing pinned up right now");
    ui.textLH(P.rx, P.cy + 60 * u, 24 * u, 20 * u, UiFont::Cond, live::onWhite, "Check back later.");
  }
  for (int i = 0; i < nRows; i++) {
    const JobNote& o = noteOf(i);
    const bool mine = v.hasCurrent && i == 0, sel = i == row, shut = o.locked && !mine;
    const float e = ease((age - 0.03 - 0.03 * i) / 0.25), y = std::round(rowY(i)), h = std::round(rowH), x = P.lx, sq = 66 * u;
    ui.pushAlpha(e);
    ui.rect(x, y, P.lw, h, sel ? live::ink : hoverRow == i ? live::snow : live::white);   // (red and its kind stay apart: dark, led by a red sign)
    kindSign(ui, o.type, x, y, sq, h, 36 * u, sel ? live::red : shut ? live::onWhite : live::ink);
    const vec4 c1 = sel ? live::white : shut ? live::onWhite : live::ink, c2 = sel ? live::white : live::onWhite;
    const float tx = x + sq + 14 * u, right = x + P.lw - 16 * u, fs = 21 * u;
    // the pay at the right, large; the title and its line beside it
    const float pw = shut || mine ? 0 : ui.textLH(right, y, h, 27 * u, UiFont::CondItalic, c1, payOf(o), UiAlign::Right) + 14 * u, tw = right - pw - tx;
    const std::vector<std::string> full = wrap(ui, o.title, fs, UiFont::CondBold, tw);
    std::vector<std::string> ls(full.begin(), full.begin() + long(std::min<size_t>(rowH > 74 * u ? 2 : 1, full.size())));
    if (ls.size() < full.size() && !ls.empty()) ls.back() = ellipsis(ui, full.size() > 1 && ls.size() == 1 ? o.title : ls.back() + " " + full[ls.size()], fs, UiFont::CondBold, tw);
    const float lh = 23 * u, sub = 22 * u, th = lh * float(ls.size()) + sub;
    float ty = y + (h - th) / 2;
    for (const auto& l : ls) { ui.textLH(tx, ty, lh, fs, UiFont::CondBold, c1, l); ty += lh; }
    if (mine) ui.textLH(tx, ty, sub, 18 * u, UiFont::Cond, c2, "The job you are on");
    else if (shut) ui.textLH(tx, ty, sub, 18 * u, UiFont::Cond, c2, ellipsis(ui, o.lockText.empty() ? "Not available yet" : o.lockText, 18 * u, UiFont::Cond, tw));
    else ui.textLH(tx, ty, sub, 18 * u, UiFont::Cond, c2, o.minutes + " \xC2\xB7 " + lower(DIFF_LABEL[std::clamp(o.diff, 0, 3)]));
    ui.popAlpha();
  }
  // ---- the picked one
  if (row >= 0) {
    const JobNote& o = noteOf(row);
    const bool mine = v.hasCurrent && row == 0, off = !mine && offAt(row);
    const float x = P.rx, w = P.rw, rowL = 34 * u;
    float y = P.cy + 20 * u;
    kindIcon(ui, o.type, x, y - u, 22 * u, live::red, live::white);
    ui.textLH(x + 28 * u, y, 20 * u, 20 * u, UiFont::CondBold, live::red, mine ? "Your job" : kindName(o.type));
    if (!o.client.empty()) ui.textLH(x + w, y, 20 * u, 19 * u, UiFont::Cond, live::onWhite, ellipsis(ui, o.client, 19 * u, UiFont::Cond, w * 0.65f), UiAlign::Right);
    y += 27 * u;
    std::vector<std::string> tl = wrap(ui, o.title, 37 * u, UiFont::CondHeavy, w);
    if (tl.size() > 3) tl.resize(3);
    for (const auto& l : tl) { ui.textLH(x, y, 39 * u, 37 * u, UiFont::CondHeavy, live::ink, l); y += 39 * u; }
    y += 10 * u;
    // the form and the warning stand over the buttons; the brief gets what is left
    std::vector<std::string> warn;
    if (!mine && busy) warn = wrap(ui, "You are already on a job: finish it or cancel it first.", 19 * u, UiFont::CondBold, w);
    else if (!mine && o.locked) warn = wrap(ui, o.lockText.empty() ? "Not available yet" : o.lockText, 19 * u, UiFont::CondBold, w);
    const float warnH = warn.empty() ? 0 : 23 * u * float(warn.size()) + 8 * u;
    float fy = by - 16 * u - warnH - (mine ? 0 : 2 * rowL);
    const float lh = 25 * u, bs = 20 * u;
    const std::vector<std::string> bl = wrap(ui, mine ? o.status : o.brief, bs, UiFont::Cond, w);
    for (size_t i = 0; i < bl.size(); i++) {
      if (y + lh > fy - 8 * u) break;
      const bool cut = i + 1 < bl.size() && y + 2 * lh > fy - 8 * u;
      ui.textLH(x, y, lh, bs, UiFont::Cond, live::ink, cut ? ellipsis(ui, bl[i] + " " + bl[i + 1], bs, UiFont::Cond, w) : bl[i]);
      y += lh;
    }
    if (!mine) {
      const float gap = 26 * u, cw = (w - gap) / 2, x2 = x + cw + gap;
      const std::string tip = !o.tipText.empty() ? o.tipText : o.bonus ? "up to " + money(o.bonus) : "None";
      boardLine(ui, x, fy, cw, rowL, u, "Pay", payOf(o));
      boardLine(ui, x2, fy, cw, rowL, u, "Tip", tip);
      boardLine(ui, x, fy + rowL, cw, rowL, u, "Time", o.minutes);
      boardLine(ui, x2, fy + rowL, cw, rowL, u, "Difficulty", DIFF_LABEL[std::clamp(o.diff, 0, 3)]);
      fy += 2 * rowL + 10 * u;
      for (const auto& l : warn) { ui.textLH(x, fy, 23 * u, 19 * u, UiFont::CondBold, live::red, l); fy += 23 * u; }
    }
    const std::string ok = prompts::K(in, "confirm"), esc = prompts::K(in, "cancel");
    if (mine) {
      const int f = hoverBtn >= 0 ? hoverBtn : v.focus;
      boardButton(ui, x, by, bw, bh, 23 * u, "Cancel job", f == 0, f == 0 ? ok : "");
      boardButton(ui, x + bw + bg, by, bw, bh, 23 * u, "Keep going", f == 1, esc);
    } else {
      const bool open = v.detail >= 0;
      const int f = hoverBtn >= 0 ? hoverBtn : open ? v.dFocus : -1;
      boardButton(ui, x, by, bw, bh, 23 * u, sentence(o.takeText.empty() ? "TAKE THE JOB" : o.takeText), !off && f == 0, !off && f == 0 ? ok : "", off);
      boardButton(ui, x + bw + bg, by, bw, bh, 23 * u, open ? "Back" : "Close", f == 1, esc);
    }
  }
  std::vector<Hint> hs;
  hs.push_back({{nav.usingPad ? prompts::K(in, "updown") : std::string("\xE2\x86\x91 \xE2\x86\x93")}, "Pick a job"});
  if (nRows && v.detail < 0 && !busy) hs.push_back({{prompts::K(in, "confirm")}, "Choose"});   // (then its buttons show their keys)
  if (!nRows) hs.back() = {{prompts::K(in, "cancel")}, "Close"};
  paneHints(ui, P, hs);
  ui.popAlpha();
  return true;
}

// ============================================================================ the RACING stand
namespace {
/// a podium place on its metal, flat and leaning; returns its width (right: its right end)
float placeBlock(Ui& ui, float right, float y, float h, int place, const std::string& t) {
  const float fs = h * 0.82f, w = ui.textWidth(t, fs, UiFont::CondHeavy) + h * 0.7f;
  uiw::slab(ui, right - w - uiw::LEAN * h, y, w, h, uiw::metal(place));
  ui.textLH(right - w / 2 - uiw::LEAN * h / 2, y, h, fs, UiFont::CondHeavy, uiw::live::ink, t, UiAlign::Center);
  return w + uiw::LEAN * h;
}
std::string ordLow(int n) { int t = n % 100; return std::to_string(n) + (t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th"); }
} // namespace

namespace {
std::string lengthOf(double m) {
  char b[32];
  if (m >= 1000) std::snprintf(b, sizeof b, "%.1f km", m / 1000); else std::snprintf(b, sizeof b, "%d m", int(std::lround(m)));
  return b;
}
} // namespace

bool frameRaceStand(Ui& ui, const UiNav& nav, const Input& in, RaceStandView& v, double dt, double now) {
  using namespace uiw;
  const float u = ui.cssU();
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) v.openedAt = now;
  const double age = now - v.openedAt;
  const int n = int(v.courses.size());
  if (!n) { if (v.closed) v.closed(); return false; }
  v.i = std::clamp(v.i, 0, n - 1);
  const float in0 = ease(age / 0.32);
  const Pane P = paneLayout(ui, in0);
  // ---- the rows
  const float rowH = std::round(60 * u), rowGap = std::max(1.f, std::round(u)), rowsY = P.cy, rowsH = P.ch;
  const float contentH = float(n) * (rowH + rowGap) - rowGap, maxScroll = std::max(0.f, contentH - rowsH);
  // ---- the picked course: its facts, the AI's strength, the buttons (from the bottom up)
  static const char* DIFFS[4] = {"Easy", "Medium", "Hard", "Superhard"};
  const float x = P.rx, w = P.rw, bh = 50 * u, by = P.cy + P.ch - bh - 24 * u, bg = 6 * u, bw = (w - bg) / 2;
  const float segH = 40 * u, segY = by - 20 * u - segH, segW = w / 4;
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
  ui.pushClip(P.lx, rowsY, P.lw, rowsH);
  for (int k = 0; k < n; k++) {
    const RaceStandView::C& q = v.courses[size_t(k)];
    const float ry = std::round(rowsY + float(k) * (rowH + rowGap) - v.scroll), rx = P.lx, rw = P.lw - (maxScroll > 0 ? 8 * u : 0), sq = 50 * u;
    if (ry + rowH < rowsY || ry > rowsY + rowsH) continue;
    const bool sel = k == v.i;
    ui.rect(rx, ry, rw, rowH, sel ? live::ink : hoverRow == k ? live::snow : live::white);
    ui.rect(rx, ry, sq, rowH, sel ? live::red : live::ink);
    ui.textLH(rx + sq / 2, ry, rowH, 28 * u, UiFont::CondHeavy, white, std::to_string(k + 1), UiAlign::Center);
    const vec4 c1 = sel ? live::white : live::ink, c2 = sel ? live::white : live::onWhite;
    const std::string place = q.bestPlace > 0 ? ordLow(q.bestPlace) : "";
    const float right = rx + rw - 14 * u, pw = 56 * u, nx = rx + sq + 14 * u, avail = right - 34 * u - pw - 8 * u - nx;
    if (q.bestPlace >= 1 && q.bestPlace <= 3) placeBlock(ui, right, ry + (rowH - 26 * u) / 2, 26 * u, q.bestPlace, place);
    else if (!place.empty()) ui.textLH(right, ry, rowH, 21 * u, UiFont::CondItalic, c1, place, UiAlign::Right);
    if (const int g = gradeOf(q.level); g >= 0) { if (sel) runSignOn(ui, right - pw - 16 * u, ry + rowH / 2, 8.5f * u, g); else runSign(ui, right - pw - 16 * u, ry + rowH / 2, 9 * u, g); }
    ui.textLH(nx, ry + 8 * u, 24 * u, 22 * u, UiFont::CondBold, c1, ellipsis(ui, q.name, 22 * u, UiFont::CondBold, avail));
    ui.textLH(nx, ry + 32 * u, 20 * u, 17 * u, UiFont::Cond, c2, ellipsis(ui, lengthOf(q.length) + " \xC2\xB7 " + thousands(q.drop) + " m drop", 17 * u, UiFont::Cond, avail));
  }
  ui.popClip();
  if (maxScroll > 0) {
    const float sh = rowsH * rowsH / contentH, sy = rowsY + (rowsH - sh) * v.scroll / maxScroll;
    ui.rect(P.lx + P.lw - 6 * u, sy, 4 * u, sh, live::onWhite);
  }
  // ---- the picked course
  {
    float y = P.cy + 20 * u;
    ui.textLH(x, y, 20 * u, 20 * u, UiFont::CondBold, live::red, "Course " + std::to_string(v.i + 1));
    ui.textLH(x + w, y, 20 * u, 19 * u, UiFont::Cond, live::onWhite, "14 rivals", UiAlign::Right);
    y += 27 * u;
    std::vector<std::string> tl = wrap(ui, c.name, 40 * u, UiFont::CondHeavy, w);
    if (tl.size() > 2) tl.resize(2);
    for (const auto& l : tl) { ui.textLH(x, y, 42 * u, 40 * u, UiFont::CondHeavy, live::ink, l); y += 42 * u; }
    y += 8 * u;
    const float rowL = 34 * u, factsY = segY - 40 * u - 2 * rowL;
    for (const auto& l : wrap(ui, c.tagline, 20 * u, UiFont::Cond, w)) { if (y + 25 * u > factsY - 8 * u) break; ui.textLH(x, y, 25 * u, 20 * u, UiFont::Cond, live::ink, l); y += 25 * u; }
    const std::string best = c.bestPlace > 0 ? ordLow(c.bestPlace) : c.best > 0 ? std::to_string(int(c.best) / 60) + ":" + (int(c.best) % 60 < 10 ? "0" : "") + std::to_string(int(c.best) % 60) : "Not raced yet";
    const float gap = 26 * u, cw = (w - gap) / 2, x2 = x + cw + gap;
    boardLine(ui, x, factsY, cw, rowL, u, "Length", lengthOf(c.length));
    boardLine(ui, x2, factsY, cw, rowL, u, "Drop", thousands(c.drop) + " m");
    // (a course's level is a run's, its colour and all; the rivals' strength below is words only)
    const int g = gradeOf(c.level);
    const float vx = boardLine(ui, x, factsY + rowL, cw, rowL, u, "Level", g >= 0 ? runName(g) : c.level.empty() ? "Open" : c.level);
    if (g >= 0) runSign(ui, vx - 15 * u, factsY + 1.5f * rowL, 9 * u, g);
    const bool podium = c.bestPlace >= 1 && c.bestPlace <= 3;
    boardLine(ui, x2, factsY + rowL, cw, rowL, u, "Your best", podium ? "" : best);
    if (podium) placeBlock(ui, x2 + cw, factsY + rowL + 5 * u, rowL - 10 * u, c.bestPlace, best);
    ui.textLH(x, segY - 27 * u, 24 * u, 18 * u, UiFont::Cond, live::onWhite, "How strong the rivals are");
    for (int q = 0; q < 4; q++) {
      const float sx = std::round(x + float(q) * segW), ex = std::round(x + float(q + 1) * segW);
      const bool on = q == v.diff;
      ui.rect(sx, segY, ex - sx - (q < 3 ? 2 * u : 0), segH, on ? live::ink : hoverDiff == q ? live::mist : live::snow);
      ui.textLH((sx + ex) / 2, segY, segH, 21 * u, UiFont::CondBold, on ? live::white : live::ink, DIFFS[q], UiAlign::Center);
    }
    boardButton(ui, x, by, bw, bh, 23 * u, "Start race", !hoverClose, prompts::K(in, "confirm"));
    boardButton(ui, x + bw + bg, by, bw, bh, 23 * u, "Close", hoverClose, prompts::K(in, "cancel"));
  }
  std::vector<Hint> hs;
  hs.push_back({{nav.usingPad ? prompts::K(in, "updown") : std::string("\xE2\x86\x91 \xE2\x86\x93")}, "Course"});
  hs.push_back({{nav.usingPad ? prompts::K(in, "leftright") : std::string("\xE2\x86\x90 \xE2\x86\x92")}, "Rivals"});
  paneHints(ui, P, hs);
  ui.popAlpha();
  return true;
}

} // namespace sl
