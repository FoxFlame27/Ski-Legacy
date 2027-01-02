#include "game/jobboardui.h"
#include "core/prompts.h"
#include "game/uikit.h"
#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl {

namespace {
const char* DIFF_LABEL[4] = {"Medium", "Easy", "Medium", "Hard"};
const char* kindName(const std::string& t) { return t == "delivery" ? "Delivery" : t == "rescue" ? "Rescue" : t == "escort" ? "Guide" : t == "taxi" ? "Taxi" : "Job"; }

std::string money(long long v) { return "$" + uiw::thousands(v); }
/// (a range as "$150 to 1,500")
std::string payOf(const JobNote& o) {
  std::string t = o.payText.empty() ? money(o.reward) : o.payText;
  if (const size_t k = t.find("\xE2\x80\x93"); k != std::string::npos) t.replace(k, 3, " to ");
  return t;
}
/// "TAKE THE JOB" -> "Take the job"
std::string sentence(std::string s) { for (size_t k = 1; k < s.size(); k++) s[k] = char(std::tolower(static_cast<unsigned char>(s[k]))); return s; }

/// a kind's picture (public/ui, uikit.h): what you will carry, tow, guide or drive
const char* kindPicture(const JobNote& o) {
  const std::string t = uiw::lower(o.title);
  if (o.type == "rescue") return "sled";
  if (o.type == "escort") return "guide";
  if (o.type == "taxi") return "taxi";
  if (t.find("cheese") != std::string::npos || t.find("fondue") != std::string::npos) return "cheese";
  if (t.find("mail") != std::string::npos || t.find("letter") != std::string::npos || t.find("post") != std::string::npos || t.find("paper") != std::string::npos) return "bag";
  return "pack";
}
/// how hard, on an enamel tag in that run's colour; returns its width
float hardTag(Ui& ui, float x, float y, float h, int diff, const std::string& label) {
  static const vec4 C[4] = {kit::blue, kit::blue, uiw::live::red, vec4(0.09f, 0.11f, 0.15f, 1)};
  const float fs = h * 0.72f, w = ui.textWidth(label, fs, UiFont::CondItalic) + h * 0.9f, l = h * uiw::LEAN;
  ui.polyAA({vec2(x + l, y), vec2(x + w + l, y), vec2(x + w, y + h), vec2(x, y + h)}, C[std::clamp(diff, 0, 3)]);
  ui.textLH(x + (w + l) / 2, y, h, fs, UiFont::CondItalic, kit::white, label, UiAlign::Center);
  return w + l;
}
} // namespace

bool frameJobBoard(Ui& ui, const UiNav& nav, const Input& in, JobBoardView& v, double dt, double now) {
  using namespace kit;
  const float k = unit(ui), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) v.openedAt = now;
  const double age = now - v.openedAt;
  const int nOff = int(v.offers.size()), base = v.hasCurrent ? 2 : 0, nRows = nOff + (v.hasCurrent ? 1 : 0);
  // (focus counts the job you are on twice, as its two buttons did: 1 is it, then the notes)
  if (v.detail >= 0 && v.detail < nOff) { v.focus = base + v.detail; v.detail = -1; }
  if (v.focus < 0 || v.focus >= base + nOff) v.focus = nRows ? (v.hasCurrent ? 1 : 0) : -1;
  auto noteOf = [&](int row) -> const JobNote& { return v.hasCurrent ? (row == 0 ? v.current : v.offers[size_t(row - 1)]) : v.offers[size_t(row)]; };
  int row = v.focus < 0 ? -1 : v.hasCurrent ? (v.focus < 2 ? 0 : v.focus - 1) : v.focus;

  // ---- layout: the notice board fills the picture; the picked job's sheet at its left, every job's card at its right
  const float cw = std::min(W - 96 * k, 1190 * k), x0 = std::round((W - cw) / 2), top = 118 * k, bottom = H - 40 * k - 22 * k;
  const float sx = x0, sw = std::round(cw * 0.585f), sh = std::min(bottom - top, 520 * k), sy = top;
  const float lx = x0 + sw + 44 * k, lw = x0 + cw - lx, gap = 15 * k, ch = nRows ? std::min(118 * k, (bottom - top - gap * float(nRows - 1)) / float(nRows)) : 0;
  auto rowY = [&](int i) { return top + float(i) * (ch + gap); };
  const float actH = 88 * k, tearY = sy + sh - 148 * k, actW = sw * 0.50f, actX = sx + sw - actW - 28 * k, actY = tearY + 30 * k;

  // ---- input
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  auto inRect = [&](float x, float y, float w, float h) { return mouseOk && nav.mouse.x >= x && nav.mouse.x <= x + w && nav.mouse.y >= y && nav.mouse.y <= y + h; };
  int hoverRow = -1;
  for (int i = 0; i < nRows; i++) if (inRect(lx - 14 * k, rowY(i), lw + 14 * k, ch)) hoverRow = i;
  const bool hoverAct = row >= 0 && inRect(actX, actY, actW, actH);
  auto pick = [&](int r) { if (r != row) v.detailAt = now; v.focus = v.hasCurrent ? (r == 0 ? 1 : r + 1) : r; row = r; v.sure = false; };
  bool press = false, close = nav.cancel || nav.menu;
  if (nav.click && mouseOk) {
    if (hoverAct) press = true;
    else if (hoverRow >= 0) { if (hoverRow == row && now - v.clickAt < 0.4) press = true; else pick(hoverRow); v.clickAt = now; }
  }
  if (!press && !close && row >= 0) {
    const int step = (nav.down || nav.right ? 1 : 0) - (nav.up || nav.left ? 1 : 0);
    if (step) pick((row + step + nRows) % nRows);
    else if (nav.confirm && age > 0.05) press = true;
  }
  if (press && row >= 0) {
    const JobNote& o = noteOf(row);
    if (v.hasCurrent && row == 0) {
      if (v.sure) { auto f = v.cancel; auto c2 = v.closed; if (f) f(); if (c2) c2(); return false; }
      v.sure = true;
    } else if (!v.hasCurrent && !o.locked) { auto f = v.take; auto c2 = v.closed; const int i = row; if (f) f(i); if (c2) c2(); return false; }
    else v.nopeAt = now;
  }
  if (close) { if (v.closed) v.closed(); return false; }
  if (int(v.lift.size()) != nRows) { v.lift.assign(size_t(nRows), 0.f); if (row >= 0) v.lift[size_t(row)] = 1; }
  for (int i = 0; i < nRows; i++) follow(v.lift[size_t(i)], i == row ? 1.f : hoverRow == i ? 0.35f : 0.f, dt, 14);

  // ---- draw: the board itself, its timber frame
  const float in0 = settle(age, 0.22);
  ui.pushAlpha(float(std::clamp(age / 0.12, 0.0, 1.0)));
  wall(ui, 0, 0, W, H, k, 1);
  ui.gradientGrid(0, 26 * k, W, 60 * k, 1, 2, [](float, float fy) { return vec4(0.05f, 0.03f, 0.01f, 0.34f * (1 - fy) * (1 - fy)); });
  beam(ui, 0, 0, W, 26 * k);
  beam(ui, 0, 0, 26 * k, H); beam(ui, W - 26 * k, 0, 26 * k, H);
  const float bw = banner(ui, x0, 40 * k, 62 * k, 50 * k, "Jobs", blue);
  if (!v.place.empty()) {
    std::string pl = v.place;
    const float pf = fitSize(ui, pl, 28 * k, 20 * k, UiFont::CondBold, cw - bw - 80 * k);
    ui.textLH(x0 + bw + 22 * k, 40 * k, 62 * k, pf, UiFont::CondBold, ink, pl);
  }
  // the cards of all the jobs
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < nRows; i++) {
      if ((i == row) != (pass == 1)) continue;
      const JobNote& o = noteOf(i);
      const bool mine = v.hasCurrent && i == 0, shut = o.locked && !mine;
      const float f = v.lift[size_t(i)], e = settle(age - 0.05 - 0.04 * i, 0.2), y = rowY(i) - (1 - e) * 20 * k, x = lx - 16 * k * f;
      static const float TILT[5] = {0.9f, -0.7f, 0.5f, -1.0f, 0.7f};
      ui.pushAlpha(e);
      {
        Tilt t(ui, x + lw / 2, y, TILT[i % 5] * (1 - f));
        sheet(ui, x, y, lw, ch, k, mix(shut ? kraft : paper, blue, f), 0.8f + 0.5f * f);
        const vec4 c1 = mix(shut ? quiet : ink, white, f), c2 = mix(quiet, white, f), cp = mix(blue, white, f);
        const float pad = 20 * k, tx = x + pad, right = x + lw - pad, top1 = y + ch * 0.5f - 37 * k;
        const std::string pay = mine ? "Your job" : shut ? "Closed" : payOf(o);
        std::string pt = pay;
        const float pf = fitSize(ui, pt, (mine || shut ? 26 : 38) * k, 22 * k, UiFont::CondHeavy, lw * 0.5f), pw = ui.textWidth(pt, pf, UiFont::CondHeavy);
        std::string tl = commas(o.title);
        const float tf = fitSize(ui, tl, 27 * k, 23 * k, UiFont::CondBold, lw - 2 * pad - 14 * k);
        ui.textLH(tx, top1, 34 * k, tf, UiFont::CondBold, c1, tl);
        ui.textLH(right, top1 + 34 * k, 40 * k, pf, UiFont::CondHeavy, cp, pt, UiAlign::Right);
        const std::string line = mine ? commas(o.status) : shut ? (o.lockText.empty() ? "Not available yet" : o.lockText) : std::string(kindName(o.type)) + ", " + o.minutes;
        ui.textLH(tx, top1 + 36 * k, 38 * k, 21 * k, UiFont::Cond, c2, uiw::ellipsis(ui, line, 21 * k, UiFont::Cond, right - pw - 16 * k - tx));
        if (f < 0.5f) picture(ui, "pin", x + lw * (0.47f + 0.05f * float(i % 3)), y - 9 * k, 26 * k, 26 * k);
      }
      ui.popAlpha();
    }
  // the picked job's sheet
  if (row >= 0) {
    const JobNote& o = noteOf(row);
    const bool mine = v.hasCurrent && row == 0, busy = v.hasCurrent && !mine, off = !mine && (busy || o.locked);
    const float s = settle(now - v.detailAt, 0.18), y = sy - (1 - s) * 10 * k + (1 - in0) * 14 * k;
    Tilt t(ui, sx + sw / 2, sy, -0.8f - (1 - s) * 1.2f);
    sheet(ui, sx, y, sw, sh, k, white, 1.6f);
    picture(ui, "pin", sx + sw / 2 - 18 * k, y - 14 * k, 36 * k, 36 * k);
    const float pad = 34 * k, tx = sx + pad, pic = 236 * k, picX = sx + sw - pic - 22 * k, textW = picX - 14 * k - tx;
    picture(ui, kindPicture(o), picX, y + 26 * k, pic, 206 * k);
    float ty = y + 28 * k;
    ui.textLH(tx, ty, 32 * k, 28 * k, UiFont::CondItalic, blue, mine ? "Your job" : kindName(o.type));
    ty += 36 * k;
    float tf = 52 * k;
    std::vector<std::string> tl = uiw::wrap(ui, commas(o.title), tf, UiFont::CondHeavy, textW);
    if (tl.size() > 3) { tf = 42 * k; tl = uiw::wrap(ui, commas(o.title), tf, UiFont::CondHeavy, textW); }
    if (tl.size() > 3) { tl.resize(3); tl[2] = uiw::ellipsis(ui, tl[2] + " ...", tf, UiFont::CondHeavy, textW); }
    for (const auto& l : tl) { ui.textLH(tx, ty, tf * 0.98f, tf, UiFont::CondHeavy, ink, uiw::ellipsis(ui, l, tf, UiFont::CondHeavy, textW)); ty += tf * 0.98f; }
    ty += 12 * k;
    if (!mine) {
      const float mw = ui.textLH(tx, ty, 34 * k, 30 * k, UiFont::CondBold, ink, o.minutes);
      if (o.type != "taxi") hardTag(ui, tx + mw + 18 * k, ty + 2 * k, 30 * k, o.diff, DIFF_LABEL[std::clamp(o.diff, 0, 3)]);
      ty += 46 * k;
    }
    // (beside the picture; what does not fit there runs under it over the sheet's whole width)
    const std::string say = mine ? commas(o.status) : o.brief;
    const float lh = 28 * k, fs = 23 * k, under = y + 236 * k;
    const int room = std::max(1, int((tearY - 8 * k - ty) / lh));
    if (ty > under || int(uiw::wrap(ui, say, fs, UiFont::Cond, textW).size()) <= room) para(ui, tx, ty, ty > under ? sw - 2 * pad : textW, fs, lh, UiFont::Cond, ink, say, room);
    else para(ui, tx, under + 2 * k, sw - 2 * pad, fs, lh, UiFont::Cond, ink, say, std::max(1, int((tearY - 8 * k - under - 2 * k) / lh)));
    // the part that is torn off: the pay and the one button
    perforation(ui, sx + 12 * k, sx + sw - 12 * k, tearY, k, alpha(ink, 0.45f));
    if (!mine) {
      std::string pay = payOf(o);
      const float pf = fitSize(ui, pay, 84 * k, 40 * k, UiFont::CondHeavy, actX - tx - 20 * k);
      ui.textLH(tx, tearY + 18 * k, 80 * k, pf, UiFont::CondHeavy, blue, pay);
      const std::string tip = !o.tipText.empty() ? "Tip " + o.tipText : o.bonus ? "Tip up to " + money(o.bonus) : "No tip";
      ui.textLH(tx + 2 * k, tearY + 98 * k, 28 * k, 23 * k, UiFont::Cond, quiet, tip);
    } else ui.textLH(tx, tearY, 148 * k, 26 * k, UiFont::Cond, quiet, v.sure ? "The pay is gone, too." : "You are on it.");
    const float shake = now - v.nopeAt < 0.38 ? 7 * k * std::sin(float((now - v.nopeAt) / 0.38) * 4 * 3.14159265f) : 0.f;
    const std::string label = mine ? (v.sure ? "Yes, give it back" : "Give the job back") : busy ? "Finish your job first" : o.locked ? sentence(o.takeText.empty() ? "Not available yet" : o.takeText) : sentence(o.takeText.empty() ? "TAKE THE JOB" : o.takeText);
    action(ui, actX + shake, actY, actW, actH, 40 * k, label, off ? "" : prompts::K(in, "confirm"), hoverAct, off, 0, mine && !v.sure ? ink : red);
  } else {
    Tilt t(ui, sx + sw / 2, sy, -0.8f);
    sheet(ui, sx, sy, sw, 190 * k, k, white, 1.6f);
    picture(ui, "pin", sx + sw / 2 - 18 * k, sy - 14 * k, 36 * k, 36 * k);
    ui.textLH(sx + 34 * k, sy + 44 * k, 54 * k, 50 * k, UiFont::CondHeavy, ink, "Nothing pinned up");
    ui.textLH(sx + 34 * k, sy + 104 * k, 32 * k, 25 * k, UiFont::Cond, quiet, "New jobs come up every day. Look in tomorrow.");
  }
  std::vector<Key> ks;
  if (nRows > 1) ks.push_back({{"\xE2\x86\x91", "\xE2\x86\x93"}, "Next job"});
  ks.push_back({{prompts::K(in, "cancel")}, "Close"});
  keys(ui, k, ks);
  ui.popAlpha();
  return true;
}

// ============================================================================ the RACING stand
namespace {
std::string ordLow(int n) { int t = n % 100; return std::to_string(n) + (t >= 11 && t <= 13 ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th"); }
std::string lengthOf(double m) {
  char b[32];
  if (m >= 1000) std::snprintf(b, sizeof b, "%.1f km", m / 1000); else std::snprintf(b, sizeof b, "%d m", int(std::lround(m)));
  return b;
}
/// a start number: the racers' bib, its straps cut off at the sheet's edge
void bib(Ui& ui, float x, float y, float w, float h, float k, const std::string& n) {
  using namespace kit;
  ui.polyAA({vec2(x + w * 0.10f, y), vec2(x + w * 0.30f, y), vec2(x + w * 0.38f, y + h * 0.13f), vec2(x + w * 0.62f, y + h * 0.13f), vec2(x + w * 0.70f, y), vec2(x + w * 0.90f, y), vec2(x + w, y + h * 0.16f), vec2(x + w, y + h), vec2(x, y + h), vec2(x, y + h * 0.16f)}, blue);
  ui.rect(x, y + h * 0.24f, w, h * 0.60f, white);
  ui.rect(x, y + h * 0.24f, std::max(1.f, 2 * k), h * 0.60f, blue); ui.rect(x + w - std::max(1.f, 2 * k), y + h * 0.24f, std::max(1.f, 2 * k), h * 0.60f, blue);
  ui.textLH(x + w / 2, y + h * 0.23f, h * 0.60f, h * 0.60f, UiFont::CondHeavy, ink, n, UiAlign::Center);
}
} // namespace

bool frameRaceStand(Ui& ui, const UiNav& nav, const Input& in, RaceStandView& v, double dt, double now) {
  using namespace kit;
  const float k = unit(ui), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) v.openedAt = now;
  const double age = now - v.openedAt;
  const int n = int(v.courses.size());
  if (!n) { if (v.closed) v.closed(); return false; }
  v.i = std::clamp(v.i, 0, n - 1);
  static const char* DIFFS[4] = {"Easy", "Medium", "Hard", "Superhard"};
  // ---- layout: the same notice board; the course's poster at the left, the start list at the right
  const float cw = std::min(W - 96 * k, 1190 * k), x0 = std::round((W - cw) / 2), top = 118 * k, bottom = H - 40 * k - 22 * k;
  const float sx = x0, sw = std::round(cw * 0.585f), sh = std::min(bottom - top, 520 * k), sy = top, pad = 34 * k, tx = sx + pad;
  const float lx = x0 + sw + 44 * k, lw = x0 + cw - lx, rowGap = 7 * k, rowH = std::clamp((bottom - top - rowGap * float(n - 1)) / float(n), 48 * k, 62 * k);
  const float contentH = float(n) * (rowH + rowGap) - rowGap, listH = bottom - top, maxScroll = std::max(0.f, contentH - listH);
  const float actH = 88 * k, tearY = sy + sh - 148 * k, actW = sw * 0.44f, actX = sx + sw - actW - 28 * k, actY = tearY + 30 * k;
  // the rivals' strength: four words, the chosen one on blue
  const float segY = tearY + 62 * k, segH = 42 * k;
  float segX[5];
  {
    float x = tx - 8 * k;
    const float fs = 24 * k, room = actX - 14 * k - x;
    float w = 0;
    for (const char* q : DIFFS) w += ui.textWidth(q, fs, UiFont::CondBold);
    const float gap = std::max(6 * k, (room - w) / 8);
    for (int q = 0; q < 4; q++) { segX[q] = x; x += ui.textWidth(DIFFS[q], fs, UiFont::CondBold) + 2 * gap; }
    segX[4] = x;
  }

  // ---- input (racestand.js key())
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  auto inRect = [&](float rx, float ry, float rw, float rh) { return mouseOk && nav.mouse.x >= rx && nav.mouse.x <= rx + rw && nav.mouse.y >= ry && nav.mouse.y <= ry + rh; };
  int hoverRow = -1, hoverDiff = -1;
  if (inRect(lx - 14 * k, top, lw + 14 * k, listH)) for (int q = 0; q < n; q++) { const float ry = top + float(q) * (rowH + rowGap) - v.scroll; if (nav.mouse.y >= ry && nav.mouse.y <= ry + rowH) hoverRow = q; }
  for (int q = 0; q < 4; q++) if (inRect(segX[q], segY, segX[q + 1] - segX[q], segH)) hoverDiff = q;
  const bool hoverStart = inRect(actX, actY, actW, actH);
  // (the race settings: a card up in the corner)
  const std::string setText = "Race settings: " + v.setName;
  const float setH = 50 * k, setW = ui.textWidth(setText, 25 * k, UiFont::CondBold) + 40 * k, setX = x0 + cw - setW, setY = 46 * k;
  const bool hoverSet = v.settings && inRect(setX, setY, setW, setH);
  bool close = false, start = false, settings = false;
  v.frames++;
  if (v.frames > 1) {
    if (nav.cancel || nav.menu) close = true;
    else if (nav.up) { v.i = (v.i + n - 1) % n; v.reveal = true; v.pickAt = now; }
    else if (nav.down) { v.i = (v.i + 1) % n; v.reveal = true; v.pickAt = now; }
    else if (nav.left) v.diff = std::max(0, v.diff - 1);
    else if (nav.right) v.diff = std::min(3, v.diff + 1);
    else if (nav.confirm) start = true;
    else if (nav.tabNext && v.settings) settings = true;
    if (nav.click && mouseOk) {
      if (hoverSet) settings = true;
      else if (hoverRow >= 0) { if (v.i != hoverRow) v.pickAt = now; v.i = hoverRow; }
      else if (hoverDiff >= 0) v.diff = hoverDiff;
      else if (hoverStart) start = true;
    }
  }
  if (nav.wheel != 0 && inRect(lx - 14 * k, top, lw + 14 * k, listH)) v.scrollTarget -= nav.wheel * 64 * k;
  if (std::fabs(nav.stickR.y) > 0.2f) v.scrollTarget += nav.stickR.y * float(dt) * 900 * k;
  if (settings) { auto f = v.settings; f(); return true; }
  if (start) { int ci = v.i, df = v.diff; auto f = v.start; auto c2 = v.closed; if (c2) c2(); if (f) f(ci, df); return false; }
  if (close) { if (v.closed) v.closed(); return false; }
  if (v.reveal) {
    v.reveal = false;
    const float ry = float(v.i) * (rowH + rowGap);
    if (ry < v.scrollTarget) v.scrollTarget = ry; else if (ry + rowH > v.scrollTarget + listH) v.scrollTarget = ry + rowH - listH;
  }
  v.scrollTarget = std::clamp(v.scrollTarget, 0.f, maxScroll);
  v.scroll += (v.scrollTarget - v.scroll) * float(1 - std::exp(-dt * 14));
  if (int(v.lift.size()) != n) { v.lift.assign(size_t(n), 0.f); v.lift[size_t(v.i)] = 1; }
  for (int q = 0; q < n; q++) follow(v.lift[size_t(q)], q == v.i ? 1.f : hoverRow == q ? 0.35f : 0.f, dt, 14);

  // ---- draw
  const float in0 = settle(age, 0.22);
  ui.pushAlpha(float(std::clamp(age / 0.12, 0.0, 1.0)));
  wall(ui, 0, 0, W, H, k, 1);
  ui.gradientGrid(0, 26 * k, W, 60 * k, 1, 2, [](float, float fy) { return vec4(0.05f, 0.03f, 0.01f, 0.34f * (1 - fy) * (1 - fy)); });
  beam(ui, 0, 0, W, 26 * k);
  beam(ui, 0, 0, 26 * k, H); beam(ui, W - 26 * k, 0, 26 * k, H);
  const float bw = banner(ui, x0, 40 * k, 62 * k, 50 * k, "Racing", blue);
  ui.textLH(x0 + bw + 22 * k, 40 * k, 62 * k, 28 * k, UiFont::CondBold, ink, "Just for fun, no prize money");
  if (v.settings) {
    sheet(ui, setX, setY, setW, setH, k, hoverSet ? blue : white, hoverSet ? 1.4f : 0.9f);
    ui.textLH(setX + 20 * k, setY, setH, 25 * k, UiFont::CondBold, hoverSet ? white : ink, setText);
  }
  ui.pushClip(0, maxScroll > 0 ? top - 2 * k : 0, W, maxScroll > 0 ? listH + 4 * k : H);
  for (int q = 0; q < n; q++) {
    const RaceStandView::C& c = v.courses[size_t(q)];
    const float f = v.lift[size_t(q)], y = top + float(q) * (rowH + rowGap) - v.scroll, x = lx - 16 * k * f + (1 - in0) * 30 * k;
    if (y + rowH < top - rowH || y > bottom + rowH) continue;
    sheet(ui, x, y, lw, rowH, k, mix(paper, blue, f), 0.6f + 0.4f * f);
    const vec4 c1 = mix(ink, white, f), cn = mix(blue, white, f);
    ui.textLH(x + 34 * k, y, rowH, 36 * k, UiFont::CondHeavy, cn, std::to_string(q + 1), UiAlign::Center);
    float right = x + lw - 18 * k;
    if (const int g = uiw::gradeOf(c.level); g >= 0) { if (f > 0.5f) uiw::runSignOn(ui, right - 9 * k, y + rowH / 2, 10 * k, g); else uiw::runSign(ui, right - 9 * k, y + rowH / 2, 11 * k, g); }
    right -= 36 * k;
    if (c.bestPlace > 0) right -= ui.textLH(right, y, rowH, 24 * k, UiFont::CondHeavy, c1, ordLow(c.bestPlace), UiAlign::Right) + 16 * k;
    ui.textLH(x + 66 * k, y, rowH, 25 * k, UiFont::CondBold, c1, uiw::ellipsis(ui, c.name, 25 * k, UiFont::CondBold, right - x - 66 * k));
  }
  ui.popClip();
  if (maxScroll > 0) { const float bh = listH * listH / contentH; ui.rect(lx + lw + 12 * k, top + (listH - bh) * v.scroll / maxScroll, 6 * k, bh, ink); }
  // the poster
  {
    const RaceStandView::C& c = v.courses[size_t(v.i)];
    const float s = settle(now - v.pickAt, 0.18), y = sy - (1 - s) * 10 * k + (1 - in0) * 14 * k;
    Tilt t(ui, sx + sw / 2, sy, -0.7f - (1 - s) * 1.0f);
    sheet(ui, sx, y, sw, sh, k, white, 1.6f);
    picture(ui, "pin", sx + sw / 2 - 18 * k, y - 14 * k, 36 * k, 36 * k);
    const float bibW = 150 * k, bibX = sx + sw - bibW - 34 * k, textW = bibX - 22 * k - tx;
    bib(ui, bibX, y + 34 * k, bibW, 176 * k, k, std::to_string(v.i + 1));
    float ty = y + 30 * k, tf = 60 * k;
    std::vector<std::string> tl = uiw::wrap(ui, c.name, tf, UiFont::CondHeavy, textW);
    if (tl.size() > 2) { tf = 50 * k; tl = uiw::wrap(ui, c.name, tf, UiFont::CondHeavy, textW); }
    if (tl.size() > 3) tl.resize(3);
    for (const auto& l : tl) { ui.textLH(tx, ty, tf * 0.97f, tf, UiFont::CondHeavy, ink, uiw::ellipsis(ui, l, tf, UiFont::CondHeavy, textW)); ty += tf * 0.97f; }
    ty += 12 * k;
    ty += para(ui, tx, ty, textW, 23 * k, 28 * k, UiFont::Cond, quiet, c.tagline, std::max(3, int((tearY - 92 * k - ty) / (28 * k))));
    // what the course is, in large figures along the poster's foot
    const float fy = tearY - 86 * k;
    float fx = tx;
    fx += ui.textLH(fx, fy, 62 * k, 58 * k, UiFont::CondHeavy, blue, lengthOf(c.length)) + 30 * k;
    fx += ui.textLH(fx, fy, 62 * k, 58 * k, UiFont::CondHeavy, blue, uiw::thousands(c.drop) + " m");
    fx += ui.textLH(fx + 8 * k, fy + 8 * k, 62 * k, 24 * k, UiFont::Cond, quiet, "down") + 34 * k;
    if (const int g = uiw::gradeOf(c.level); g >= 0) hardTag(ui, fx, fy + 16 * k, 36 * k, g, uiw::runName(g));
    const std::string best = c.bestPlace > 0 ? "Your best: " + ordLow(c.bestPlace) : c.best > 0 ? "Your best: " + std::to_string(int(c.best) / 60) + ":" + (int(c.best) % 60 < 10 ? "0" : "") + std::to_string(int(c.best) % 60) : "Not raced yet";
    ui.textLH(sx + sw - 34 * k, y + 218 * k, 30 * k, 23 * k, UiFont::CondBold, ink, best, UiAlign::Right);
    perforation(ui, sx + 12 * k, sx + sw - 12 * k, tearY, k, alpha(ink, 0.45f));
    ui.textLH(tx, tearY + 24 * k, 30 * k, 23 * k, UiFont::Cond, quiet, v.rivals.empty() ? std::to_string(v.field) + " rivals, and they are" : std::to_string(v.field) + " rivals: " + v.rivals + " (race settings)");
    for (int q = 0; q < 4; q++) {
      const float w = segX[q + 1] - segX[q], l = segH * uiw::LEAN * 0.5f;
      if (q == v.diff && v.rivals.empty()) ui.polyAA({vec2(segX[q] + l, segY), vec2(segX[q] + w + l, segY), vec2(segX[q] + w - l, segY + segH), vec2(segX[q] - l, segY + segH)}, blue);
      ui.textLH(segX[q] + w / 2, segY, segH, 24 * k, q == v.diff && v.rivals.empty() ? UiFont::CondItalic : UiFont::CondBold, !v.rivals.empty() ? rule : q == v.diff ? white : hoverDiff == q ? blue : ink, DIFFS[q], UiAlign::Center);
    }
    action(ui, actX, actY, actW, actH, 40 * k, "Start the race", prompts::K(in, "confirm"), hoverStart);
  }
  std::vector<Key> hints = {{{"\xE2\x86\x91", "\xE2\x86\x93"}, "Course"}, {{"\xE2\x86\x90", "\xE2\x86\x92"}, "Rivals"}, {{prompts::K(in, "cancel")}, "Close"}};
  if (v.settings) hints.insert(hints.begin() + 2, Key{{nav.usingPad ? "RB" : "E"}, "Race settings"});
  keys(ui, k, hints);
  ui.popAlpha();
  return true;
}

} // namespace sl
