#include "game/racehud.h"
#include "game/jobboardui.h"
#include "core/prompts.h"
#include "game/play.h"
#include "game/ui_widgets.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl {
using namespace ui_color;

namespace {
const float PIf = 3.14159265f;
const char* ordSuffix(int n) {
  int t = n % 100;
  if (t >= 11 && t <= 13) return "th";
  switch (n % 10) { case 1: return "st"; case 2: return "nd"; case 3: return "rd"; default: return "th"; }
}
std::string fmtDelta(double d) { char b[32]; std::snprintf(b, sizeof b, "%s%.2f", d < 0 ? "\xE2\x88\x92" : "+", std::fabs(d)); return b; }
std::string fmtGap(double g) {
  if (!std::isfinite(g) || g < 0.005) return "\xE2\x80\x94";
  if (g < 60) { char b[32]; std::snprintf(b, sizeof b, "+%.2f", g); return b; }
  return "+" + fmtRaceTime(g);
}
float easeOut(double t) { return uiw::ease(t); }
float lerpT(float a0, float b0, double k) { return a0 + (b0 - a0) * float(std::clamp(k, 0.0, 1.0)); }
/// text on a baseline (CSS align-items: baseline rows)
float baseText(Ui& ui, float x, float base, float size, UiFont f, const vec4& c, const std::string& s, UiAlign al = UiAlign::Left, float tracking = 0) {
  float top = base - ui.ascent(f) * size - (ui.lineHeight(size, f) - (ui.ascent(f) - ui.descent(f)) * size) * 0.5f;
  return ui.text(x, top, size, f, c, s, al, tracking);
}
/// the baseline of a line box (top, line-height lh) for a font size
float baseOf(const Ui& ui, float top, float lh, float size, UiFont f) { return top + lh / 2 + (ui.ascent(f) + ui.descent(f)) / 2 * size; }
/// "4.82" + "km" / "184" + "m" (racehud.js fmtDist)
void distParts(double m, std::string& num, std::string& unit) {
  char b[32];
  if (m >= 1000) { std::snprintf(b, sizeof b, "%.2f", m / 1000); unit = "km"; } else { std::snprintf(b, sizeof b, "%d", int(std::max(0.0, std::round(m)))); unit = "m"; }
  num = b;
}
} // namespace

void drawRaceHud(Ui& ui, const RaceHudState& s, float) {
  using namespace uiw;
  Ui::Tabular tab(ui);
  const float d = ui.dpr(), u = hudU(ui), W = float(ui.width()), H = float(ui.height());
  const UiFont NUM = UiFont::CondSemiItalic;
  const vec4 dim = tone::dim, faint = tone::faint;
  // the panels slide in: the left from the left, the clock from above, the right ones from the right
  auto slide = [&](double delay) { return easeOut((s.shownFor - delay) / 0.5); };
  // ---------------------------------------------------------------- top left: the place, the standings
  if (const float e = slide(0); e > 0.004f && !s.trial && (s.position > 0 || s.standings.size() >= 2)) {
    ui.pushAlpha(e);
    ui.pushTranslate(-40 * u * (1 - e), 0);
    // six rows: the top six, or the podium and the racer ahead of you, you, the one behind
    const int n = int(s.standings.size());
    int me = -1;
    for (int i = 0; i < n; i++) if (s.standings[size_t(i)].me) me = i;
    std::vector<int> idx;
    if (n >= 2) for (int i = 0; i < std::min(6, n); i++) idx.push_back(i);
    if (n >= 2 && me >= 6) { const int a0 = std::min(me - 1, n - 3); idx = {0, 1, 2, a0, a0 + 1, a0 + 2}; }
    const float rowH = 25 * u, fs = 13 * u, gs = 12 * u;
    float nameW = 0, gapW = 0;
    std::vector<std::string> names, gaps;
    for (int i : idx) {
      const auto& r = s.standings[size_t(i)];
      names.push_back(ellipsis(ui, r.name, fs, UiFont::BodySemi, 150 * u));
      gaps.push_back(i == 0 ? "Leader" : fmtGap(r.gap));
      nameW = std::max(nameW, ui.textWidth(names.back(), fs, UiFont::BodySemi));
      gapW = std::max(gapW, ui.textWidth(gaps.back(), gs, UiFont::BodySemi));
    }
    const std::string place = std::to_string(s.position), of = s.total > 0 ? "of " + std::to_string(s.total) : "";
    const float ps = 50 * u, wn = ui.textWidth(place, ps, NUM), wo = ui.textWidth(ordSuffix(s.position), 20 * u, NUM), wf = ui.textWidth(of, 14 * u, UiFont::BodySemi);
    // (the panel keeps its width as the gaps change)
    const float inner = std::max({188 * u, wn + 3 * u + wo + 12 * u + wf, 26 * u + nameW + 18 * u + std::max(gapW, 58 * u)}), w = inner + 32 * u;
    float listH = 0;
    for (size_t k = 0; k < idx.size(); k++) listH += rowH + (k > 0 && idx[k] - idx[k - 1] > 1 ? 9 * u : 0);
    const float headH = s.position > 0 ? 56 * u : 0, h = 8 * u + headH + (idx.empty() ? 0 : listH + (headH > 0 ? 6 * u : 0)) + 9 * u, x = 22 * u, y = 22 * u;
    glass(ui, x, y, w, h, 12 * u, u);
    const float lx = x + 16 * u;
    float ry = y + 8 * u;
    if (s.position > 0) {
      const float base = baseOf(ui, ry, headH, ps, NUM);
      float tx = lx + baseText(ui, lx, base, ps, NUM, white, place) + 3 * u;
      baseText(ui, tx, base, 20 * u, NUM, dim, ordSuffix(s.position));
      if (!of.empty()) baseText(ui, x + w - 16 * u, base, 14 * u, UiFont::BodySemi, faint, of, UiAlign::Right);
      ry += headH;
      if (!idx.empty()) { ui.rect(lx, ry + 1 * u, inner, std::max(1.f, d * 0.8f), tone::line); ry += 6 * u; }
    }
    for (size_t k = 0; k < idx.size(); k++) {
      const auto& r = s.standings[size_t(idx[k])];
      if (k > 0 && idx[k] - idx[k - 1] > 1) { for (int q = 0; q < 3; q++) ui.circle(lx + (4.5f + 5 * float(q)) * u, ry + 4.5f * u, 1.1f * u, faint); ry += 9 * u; }
      if (r.me) ui.roundRect(lx - 8 * u, ry, inner + 16 * u, rowH, 7 * u, a(white, 0.15f));
      const vec4 ink = r.me ? white : a(white, 0.86f);
      ui.textLH(lx, ry, rowH, fs, UiFont::BodyBold, r.me ? tone::accent : faint, std::to_string(idx[k] + 1));
      ui.textLH(lx + 26 * u, ry, rowH, fs, r.me ? UiFont::BodyBold : UiFont::BodySemi, ink, names[k]);
      ui.textLH(lx + inner, ry, rowH, gs, UiFont::BodySemi, r.me ? white : faint, gaps[k], UiAlign::Right);
      ry += rowH;
    }
    ui.popTransform();
    ui.popAlpha();
  }
  // ---------------------------------------------------------------- top centre: the clock, the penalty, the split
  if (const float e = slide(0.05); e > 0.004f) {
    ui.pushAlpha(e);
    ui.pushTranslate(0, -30 * u * (1 - e));
    const std::string t = fmtRaceTime(std::max(0.0, s.time));
    // (tabular numerals: the panel as wide as the digits at their widest, so it does not breathe)
    const float fs = 38 * u, tw = ui.textWidth(t, fs, NUM, 0.01f), w = tw + 44 * u, h = 50 * u, x = W / 2 - w / 2;
    float y = 18 * u;
    glass(ui, x, y, w, h, 12 * u, u);
    ui.textLH(x + 22 * u, y, h, fs, NUM, white, t, UiAlign::Left, 0.01f);
    y += h + 7 * u;
    if (s.penalty > 0) {
      char b[48];
      std::snprintf(b, sizeof b, "+%.2f PENALTY", s.penalty);
      const float pw = chipWidth(ui, 21 * u, b);
      ui.roundRect(W / 2 - pw / 2, y, pw, 21 * u, 10.5f * u, hex(0x0d1828, 0.62f));
      chip(ui, W / 2 - pw / 2, y, 21 * u, tone::accent, b);
      y += 27 * u;
    }
    if (s.split.on && s.split.age < 2.9) {
      // in 0.38 s (from 14u above), out after 2.6 s (0.3 s, 10u up)
      const float in = easeOut(s.split.age / 0.38), out = float(std::clamp((s.split.age - 2.6) / 0.3, 0.0, 1.0)), hs = 10.5f * u;
      const std::string label = "CHECKPOINT " + std::to_string(s.split.index) + (s.split.total ? "/" + std::to_string(s.split.total) : "");
      const std::string name = ellipsis(ui, s.split.name, 13 * u, UiFont::BodySemi, 170 * u), ts = fmtRaceTime(s.split.split), ds = s.split.hasDelta ? fmtDelta(s.split.delta) : "";
      const float lw = ui.textWidth(label, hs, UiFont::BodyHeavy, 0.14f), nw = name.empty() ? 0 : 10 * u + ui.textWidth(name, 13 * u, UiFont::BodySemi);
      const float tw2 = ui.textWidth(ts, 23 * u, NUM), dw = ds.empty() ? 0 : 12 * u + ui.textWidth(ds, 23 * u, NUM);
      const float cw = 36 * u + lw + nw + 16 * u + tw2 + dw, ch = 38 * u, cx = W / 2 - cw / 2, cy = y - 14 * u * (1 - in) - 10 * u * out;
      ui.pushAlpha(in * (1 - out));
      glass(ui, cx, cy, cw, ch, 11 * u, u);
      const float base = baseOf(ui, cy, ch, 23 * u, NUM);
      float tx = cx + 18 * u;
      tx += baseText(ui, tx, base, hs, UiFont::BodyHeavy, faint, label, UiAlign::Left, 0.14f);
      if (!name.empty()) tx += 10 * u + baseText(ui, tx + 10 * u, base, 13 * u, UiFont::BodySemi, dim, name);
      tx += 16 * u;
      tx += baseText(ui, tx, base, 23 * u, NUM, white, ts);
      if (!ds.empty()) baseText(ui, tx + 12 * u, base, 23 * u, NUM, s.split.delta > 0 ? tone::accent : tone::green, ds);
      ui.popAlpha();
    }
    ui.popTransform();
    ui.popAlpha();
  }
  // ---------------------------------------------------------------- top right: the course, what comes next, what is left
  if (const float e = slide(0.1); e > 0.004f) {
    ui.pushAlpha(e);
    ui.pushTranslate(40 * u * (1 - e), 0);
    const std::string course = ellipsis(ui, s.course, 17 * u, NUM, 230 * u);
    std::string nd, nu, fd, fu;
    if (s.hasNext) distParts(s.nextDist, nd, nu);
    if (s.toFinish >= 0) distParts(s.toFinish, fd, fu); else fd = "\xE2\x80\x94";
    const bool gate = s.nextLabel == "GATE";
    const std::string next = nd + " " + nu, what = gate ? "to the gate" : "to the checkpoint";
    const float inner = std::max({212 * u, ui.textWidth(course, 17 * u, NUM), s.hasNext ? 52 * u + std::max(ui.textWidth(next, 24 * u, NUM), ui.textWidth(what, 12 * u, UiFont::BodySemi)) : 0.f}), w = inner + 32 * u;
    const float rowH = 22 * u, h = 12 * u + (course.empty() ? 0 : 21 * u) + (s.difficulty.empty() ? 0 : 15 * u) + 8 * u + (s.hasNext ? 54 * u : 0) + 2 * rowH + 10 * u, x = W - 22 * u - w, y = 22 * u;
    glass(ui, x, y, w, h, 12 * u, u);
    const float lx = x + 16 * u, rx = lx + inner;
    float ty = y + 12 * u;
    if (!course.empty()) { ui.textLH(lx, ty, 21 * u, 17 * u, NUM, white, course); ty += 21 * u; }
    if (!s.difficulty.empty()) { heading(ui, lx, ty, u, faint, upper(s.difficulty)); ty += 15 * u; }
    ty += 8 * u;
    if (s.hasNext) {
      const vec4 c = gate ? tone::accent : white;
      ui.circle(lx + 20 * u, ty + 23 * u, 20 * u, a(c, 0.16f));
      dart(ui, lx + 20 * u, ty + 23 * u, 11 * u, float(std::clamp(s.nextAngle, -170.0, 170.0)) * PIf / 180, c);
      ui.textLH(lx + 52 * u, ty + 1 * u, 27 * u, 24 * u, NUM, white, next);
      ui.textLH(lx + 52 * u, ty + 28 * u, 15 * u, 12 * u, UiFont::BodySemi, dim, what);
      ty += 54 * u;
    }
    auto row = [&](const std::string& l, const std::string& v) {
      ui.textLH(lx, ty, rowH, 12.5f * u, UiFont::BodySemi, dim, l);
      ui.textLH(rx, ty, rowH, 13.5f * u, UiFont::BodyBold, white, v, UiAlign::Right);
      ty += rowH;
    };
    row("Checkpoints", std::to_string(s.checkpoint) + " / " + std::to_string(s.checkpoints));
    row("To the finish", fu.empty() ? fd : fd + " " + fu);
    // ---- bottom right: the speed where the HUD has it, the course's progress under it
    const char* unit = s.mph ? "mph" : "km/h";
    const std::string kmh = std::to_string(int(std::lround(std::fabs(s.speed) * (s.mph ? 2.23694 : 3.6))));
    const float right = W - 30 * u, base = H - 44 * u, uw = ui.textWidth(unit, 15 * u, UiFont::BodySemi), pw = 150 * u;
    inkLH(ui, right, base - 23 * u, 18 * u, 15 * u, UiFont::BodySemi, dim, unit, UiAlign::Right);
    inkLH(ui, right - uw - 8 * u, base - 60 * u, 62 * u, 66 * u, UiFont::Cond, white, kmh, UiAlign::Right);
    ui.roundRect(right - pw, base + 9 * u, pw, 5 * u, 2.5f * u, hex(0x0d1828, 0.45f));
    bar(ui, right - pw, base + 9 * u, pw, 5 * u, float(std::clamp(s.progress, 0.0, 1.0)), white);
    ui.popTransform();
    ui.popAlpha();
  }
  // ---------------------------------------------------------------- 3-2-1-GO: the numeral alone, settling, then gone
  if (!s.countdown.empty()) {
    const bool go = s.countdown == "GO";
    const double dur = go ? 1.2 : 1.0, t = s.countdownAge / dur;
    if (t < 1) {
      float al, sc;
      if (!go) {
        if (t < 0.16) { al = lerpT(0, 1, easeOut(t / 0.16)); sc = lerpT(1.5f, 1, easeOut(t / 0.16)); }
        else if (t < 0.7) { al = 1; sc = lerpT(1, 0.97f, (t - 0.16) / 0.54); }
        else { al = lerpT(1, 0, (t - 0.7) / 0.3); sc = lerpT(0.97f, 0.9f, (t - 0.7) / 0.3); }
      } else {
        if (t < 0.14) { al = lerpT(0, 1, easeOut(t / 0.14)); sc = lerpT(1.6f, 1, easeOut(t / 0.14)); }
        else if (t < 0.72) { al = 1; sc = lerpT(1, 1.03f, (t - 0.14) / 0.58); }
        else { al = lerpT(1, 0, (t - 0.72) / 0.28); sc = lerpT(1.03f, 1.2f, (t - 0.72) / 0.28); }
      }
      const float fs = 168 * u, cx = W / 2, cy = H * 0.40f, lh = fs * 1.1f;
      ui.pushAlpha(al);
      ui.pushScale(cx, cy, sc, sc);
      ui.textShadow(cx, cy - ui.lineHeight(fs, UiFont::CondItalic) / 2, fs, UiFont::CondItalic, s.countdown, UiAlign::Center, go ? 0.03f : 0.f, 0, 4 * u, 34 * u, hex(0x04101f, 0.55f));
      inkLH(ui, cx, cy - lh / 2, lh, fs, UiFont::CondItalic, white, s.countdown, UiAlign::Center, go ? 0.03f : 0.f);
      ui.popTransform();
      ui.popAlpha();
    }
  }
  // ---------------------------------------------------------------- the centre banner
  if (!s.notice.empty()) {
    const float in = float(std::clamp(s.noticeAge / 0.2, 0.0, 1.0)), out = s.noticeFor > 0 ? float(std::clamp((s.noticeAge - s.noticeFor) / 0.25, 0.0, 1.0)) : 0.f, al = in * (1 - out);
    if (al > 0.01f) {
      const vec4 c = s.noticeKind == 1 ? tone::accent : s.noticeKind == 2 ? tone::green : white;
      float fs = 32 * u;
      const float tw0 = ui.textWidth(s.notice, fs, UiFont::CondItalic, 0.02f), maxT = W * 0.8f - 64 * u;
      if (tw0 > maxT) fs *= maxT / tw0;
      const float tw = std::min(tw0, maxT), w = tw + 64 * u, h = 56 * u, cx = W / 2, cy = H * (s.countdown.empty() ? 0.41f : 0.25f), sc = 0.94f + 0.06f * easeOut(s.noticeAge / 0.3);
      ui.pushAlpha(al);
      ui.pushScale(cx, cy, sc, sc);
      glass(ui, cx - w / 2, cy - h / 2, w, h, 14 * u, u);
      ui.roundRect(cx - w / 2 + 12 * u, cy - 13 * u, 3.5f * u, 26 * u, 1.75f * u, c);
      ui.textLH(cx, cy - h / 2, h, fs, UiFont::CondItalic, white, s.notice, UiAlign::Center, 0.02f);
      ui.popTransform();
      ui.popAlpha();
    }
  }
  // ---------------------------------------------------------------- the intro's letterbox and lower third
  if (s.third.on) {
    const auto& T = s.third;
    const float cu = ui.cssU(), bars = T.bars ? easeOut(T.age / 0.55) * (1 - easeOut((T.age - T.left) / 0.4)) : 0.f;
    if (bars > 0.002f) {
      ui.rect(0, 0, W, 84 * cu * bars, hex(0x040a16));
      ui.rect(0, H - 84 * cu * bars, W, 84 * cu * bars, hex(0x040a16));
    }
    const float in = easeOut(T.age / 0.6), out = float(std::clamp((T.age - (T.left - 0.4)) / 0.35, 0.0, 1.0));
    if (in > 0.01f && out < 0.99f) {
      const float vs = 23 * u, us = 13 * u, signW = 20 * u, gap = 30 * u, nameS = 15 * u;
      auto valueW = [&](size_t i) {
        float vw = ui.textWidth(T.stats[i].second, vs, NUM);
        if (i < T.units.size() && !T.units[i].empty()) vw += 5 * u + ui.textWidth(T.units[i], us, UiFont::BodySemi);
        if (i < T.signs.size() && !T.signs[i].empty()) vw += signW;
        return std::max(vw, ui.textWidth(T.stats[i].first, 10.5f * u, UiFont::BodyHeavy, 0.14f));
      };
      float tfs = 40 * u, tw = ui.textWidth(T.title, tfs, UiFont::CondItalic), statsW = 0;
      for (size_t i = 0; i < T.stats.size(); i++) statsW += (i ? gap : 0) + valueW(i);
      const float maxInner = W - 128 * u - 52 * u;
      if (tw > maxInner) { tfs *= maxInner / tw; tw = maxInner; }
      float inner = std::max({330 * u, tw, statsW});
      for (const auto& r : T.rows) inner = std::max(inner, 38 * u + ui.textWidth(ellipsis(ui, r.name, nameS, UiFont::BodySemi, 280 * u), nameS, UiFont::BodySemi) + 28 * u + ui.textWidth(r.time, 20 * u, NUM));
      const float w = inner + 52 * u, kickH = T.kicker.empty() ? 0 : 18 * u;
      const float h = 18 * u + kickH + 46 * u + (T.stats.empty() ? 0 : 14 * u + 14 * u + 3 * u + 28 * u) + (T.rows.empty() ? 0 : 12 * u + float(T.rows.size()) * 36 * u) + 18 * u;
      const float x = 64 * u - 60 * u * (1 - in) - 40 * u * out, y = H - 84 * cu - 26 * u - h, lx = x + 28 * u;
      ui.pushAlpha(in * (1 - out));
      pane(ui, x, y, w, h, 14 * u, u);
      ui.roundRect(x + 13 * u, y + 20 * u, 3.5f * u, h - 40 * u, 1.75f * u, tone::accent);
      float ty = y + 18 * u;
      if (!T.kicker.empty()) { heading(ui, lx, ty, u, tone::accent, T.kicker); ty += kickH; }
      ui.textLH(lx, ty, 46 * u, tfs, UiFont::CondItalic, white, T.title);
      ty += 46 * u + 14 * u;
      float sx = lx;
      for (size_t i = 0; i < T.stats.size(); i++) {
        ui.pushAlpha(easeOut((T.age - 0.34 - 0.08 * double(i)) / 0.4));
        heading(ui, sx, ty, u, faint, T.stats[i].first);
        float vx = sx;
        const float vy = ty + 17 * u;
        if (i < T.signs.size() && !T.signs[i].empty()) { drawDiffSign(ui, vx + 7 * u, vy + 14 * u, T.signs[i], u); vx += signW; }
        const float base = baseOf(ui, vy, 28 * u, vs, NUM);
        vx += baseText(ui, vx, base, vs, NUM, white, T.stats[i].second);
        if (i < T.units.size() && !T.units[i].empty()) baseText(ui, vx + 5 * u, base, us, UiFont::BodySemi, dim, T.units[i] == "KM" ? "km" : T.units[i] == "M" ? "m" : T.units[i]);
        ui.popAlpha();
        sx += valueW(i) + gap;
      }
      // the podium's rows (place, name, time)
      if (!T.stats.empty()) ty += 45 * u; else ty -= 14 * u;
      if (!T.rows.empty()) ty += 12 * u;
      for (size_t i = 0; i < T.rows.size(); i++) {
        const auto& r = T.rows[i];
        ui.pushAlpha(easeOut((T.age - 0.34 - 0.08 * double(i)) / 0.4));
        if (r.me) ui.roundRect(lx - 8 * u, ty + 2 * u, inner + 16 * u, 32 * u, 8 * u, a(white, 0.15f));
        ui.textLH(lx + 2 * u, ty, 36 * u, 24 * u, NUM, r.place == 1 ? tone::amber : dim, std::to_string(r.place));
        ui.textLH(lx + 38 * u, ty, 36 * u, nameS, r.me ? UiFont::BodyBold : UiFont::BodySemi, white, ellipsis(ui, r.name, nameS, UiFont::BodySemi, 280 * u));
        ui.textLH(lx + inner, ty, 36 * u, 20 * u, NUM, white, r.time, UiAlign::Right);
        ui.popAlpha();
        ty += 36 * u;
      }
      ui.popAlpha();
    }
  }
}

void drawStinger(Ui& ui, const std::string& label, double age) {
  const double t = age / 0.9;
  if (t < 0 || t >= 1.1) return;
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height()), sk = H * 0.22f;
  // -115 % -> 0 (36 %..60 %) -> 115 %: a dark curtain with slanted ends, a thin line of the accent running before it
  auto ease3 = [](float k) { k = std::clamp(k, 0.f, 1.f); return k < 0.5f ? 4 * k * k * k : 1 - std::pow(-2 * k + 2, 3.f) / 2; };
  auto at = [&](float q) { return q < 0.36f ? -1.15f * (1 - ease3(q / 0.36f)) : q < 0.6f ? 0.f : 1.15f * ease3((q - 0.6f) / 0.4f); };
  auto sheet = [&](float off, float x0, float x1, const vec4& c) { const float o = off * (W + 2 * sk); ui.polyAA({vec2(x0 + o + sk, 0), vec2(x1 + o + sk, 0), vec2(x1 + o, H), vec2(x0 + o, H)}, c); };
  const float q0 = std::clamp(float(t), 0.f, 1.f), q1 = std::clamp(float((age - 0.05) / 0.9), 0.f, 1.f);
  if (q0 < 1) sheet(at(q0), -sk - 14 * u, W + 14 * u, uiw::tone::accent);
  if (q1 < 1) {
    sheet(at(q1), -sk, W, hex(0x0a1322));
    ui.textLH(W / 2 + at(q1) * (W + 2 * sk), H / 2 - 50 * u, 100 * u, 84 * u, UiFont::CondItalic, white, label, UiAlign::Center, 0.06f);
  }
}

void drawCineBars(Ui& ui, float bars, float skip, const std::string& label, const std::string& key) {
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  if (bars > 0.002f) {   // 84u each, growing from its own edge
    ui.rect(0, 0, W, 84 * u * bars, hex(0x040a16));
    ui.rect(0, H - 84 * u * bars, W, 84 * u * bars, hex(0x040a16));
  }
  if (skip > 0.01f && !label.empty()) {   // the label and its key in the bottom bar
    const float q = uiw::hudU(ui), kh = 24 * q, kw = uiw::keyWidth(ui, kh, key), y = H - 42 * u - kh / 2, x1 = W - 64 * u;
    ui.pushAlpha(skip);
    ui.textLH(x1 - kw - 10 * q, y, kh, 13 * q, UiFont::BodySemi, uiw::tone::dim, label == "SKIP" ? "Skip" : label, UiAlign::Right);
    uiw::key(ui, x1 - kw, y, kh, key);
    ui.popAlpha();
  }
}

void drawReplayBadge(Ui& ui, const std::string& time, bool slow, double age, double now) {
  using namespace uiw;
  const float u = hudU(ui);
  Ui::Tabular tab(ui);
  const float e = easeOut(age / 0.5), x = 64 * ui.cssU() - 40 * u * (1 - e), y = 104 * ui.cssU(), h = 42 * u;
  const float ww = ui.textWidth("REPLAY", 13 * u, UiFont::BodyHeavy, 0.14f), tw = std::max(74 * u, ui.textWidth(time, 24 * u, UiFont::CondSemiItalic));
  const float sw = slow ? chipWidth(ui, 20 * u, "SLOW MOTION") + 14 * u : 0, w = 18 * u + 10 * u + 10 * u + ww + 14 * u + tw + sw + 18 * u;
  ui.pushAlpha(e);
  glass(ui, x, y, w, h, 12 * u, u);
  ui.circle(x + 23 * u, y + h / 2, 4.5f * u, a(tone::accent, 0.65f + 0.35f * float(std::cos(now / 1.2 * 6.2831853))));
  ui.textLH(x + 38 * u, y, h, 13 * u, UiFont::BodyHeavy, white, "REPLAY", UiAlign::Left, 0.14f);
  ui.textLH(x + 38 * u + ww + 14 * u, y, h, 24 * u, UiFont::CondSemiItalic, tone::dim, time);
  if (slow) chip(ui, x + w - 18 * u - sw + 14 * u, y + (h - 20 * u) / 2, 20 * u, tone::sky, "SLOW MOTION");
  ui.popAlpha();
}

// ============================================================================ the results screen
std::string frameRaceResults(Ui& ui, const UiNav& nav, const Input& in, RaceResults& r, double now) {
  using namespace uiw;
  const float d = ui.dpr(), u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  const UiFont NUM = UiFont::CondSemiItalic;
  Ui::Tabular tab(ui);
  if (r.shownAt < 0) r.shownAt = now;
  const double age = now - r.shownAt;
  if (r.choices.empty()) r.choices = {{"retry", "RETRY", "R"}, {"next", "NEXT", "ENTER"}, {"menu", "MENU", "ESC"}};
  const int nc = int(r.choices.size());
  if (r.focus < 0) {
    r.focus = 0;
    for (int i = 0; i < nc; i++) if (r.choices[size_t(i)].key == "ENTER") r.focus = i;
  }
  const bool pad = nav.usingPad, dnf = r.dnf || !std::isfinite(r.time), hasMedal = !dnf && r.medal >= 1 && r.medal <= 3;
  // ---- the buttons' boxes (centred row, 12u apart)
  struct Bt { float x = 0, w = 0; std::string cap, label; };
  std::vector<Bt> btns(static_cast<size_t>(nc));
  const float bh = 50 * u, bfs = 16 * u;
  float bw = 0;
  for (int i = 0; i < nc; i++) {
    const auto& c = r.choices[size_t(i)];
    Bt& b = btns[size_t(i)];
    b.cap = pad ? (c.key == "ENTER" ? prompts::K(in, "confirm") : c.key == "ESC" ? prompts::K(in, "cancel") : "") : c.key;
    b.label = c.label;   // ("WATCH REPLAY" -> "Watch replay")
    for (size_t k = 1; k < b.label.size(); k++) b.label[k] = char(std::tolower(static_cast<unsigned char>(b.label[k])));
    if (c.label == "OK") b.label = "OK";
    b.w = buttonWidth(ui, 176 * u, bh, bfs, b.label, b.cap);
    bw += b.w + (i ? 12 * u : 0);
  }
  // ---- heights: the hero, the table
  std::vector<int> lineKinds;   // 0 time, 1 medal (trial), 2 new pb, 3 pb, 4 penalties, 5 points, 6 prize, 7 prize 0
  if (!dnf && !r.trial && r.place > 0) lineKinds.push_back(0);
  if (r.trial && !dnf) lineKinds.push_back(1);
  if (r.pb && !dnf) lineKinds.push_back(2); else if (r.previousBest > 0) lineKinds.push_back(3);
  if (r.penalty > 0) lineKinds.push_back(4);
  if (r.points > 0) lineKinds.push_back(5);
  const bool mult = std::fabs(r.prizeMult - 1) > 1e-6;
  if (r.prize > 0) lineKinds.push_back(6); else if (mult && !dnf && !r.trial) lineKinds.push_back(7);
  const float lineH = 34 * u, heroW = 380 * u, placeH = 132 * u;
  const float heroH = 14 * u + 6 * u + 38 * u + 10 * u + placeH + (lineKinds.empty() ? 0 : 10 * u + lineH * float(lineKinds.size()));
  const bool big = r.rows.size() > 8;
  const float trH = (big ? 31 : 42) * u, thH = 26 * u, tPad = 16 * u, tableW = 520 * u, tableMax = (big ? 620 : 470) * u;
  const bool table = !r.rows.empty();
  size_t shownRows = r.rows.size();
  float tableH = tPad + thH + trH * float(shownRows) + tPad * 0.75f;
  while (table && tableH > tableMax && shownRows > 1) { shownRows--; tableH -= trH; }
  const float wrapH = std::max(heroH, table ? tableH : 0.f), totalH = wrapH + 34 * u + bh;
  const float top = std::max(28 * u, (H - totalH) / 2), wrapW = heroW + (table ? 56 * u + tableW : 0), wx = (W - wrapW) / 2, byB = top + wrapH + 34 * u;
  float bx = (W - bw) / 2;
  for (Bt& b : btns) { b.x = bx; bx += b.w + 12 * u; }

  // ---- input (racehud.js results: keys held from the run are ignored for 0.6 s)
  std::string chosen;
  auto has = [&](const char* id) { for (const auto& c : r.choices) if (c.id == id) return true; return false; };
  if (nav.mouse.x >= 0 && (nav.mouseMoved || nav.click))
    for (int i = 0; i < nc; i++) if (nav.mouse.x >= btns[size_t(i)].x && nav.mouse.x <= btns[size_t(i)].x + btns[size_t(i)].w && nav.mouse.y >= byB && nav.mouse.y <= byB + bh) { r.focus = i; if (nav.click) chosen = r.choices[size_t(i)].id; }
  if (age > 0.6 && chosen.empty()) {
    if (nav.left) r.focus = (r.focus + nc - 1) % nc;
    else if (nav.right) r.focus = (r.focus + 1) % nc;
    else if (nav.confirm) chosen = r.choices[size_t(r.focus)].id;
    else if (nav.cancel || nav.menu) {
      const RaceResults::Choice* c = nullptr;
      for (const auto& q : r.choices) if (q.key == "ESC") c = &q;
      if (!c) for (const auto& q : r.choices) if (q.key == "ENTER") c = &q;
      chosen = c ? c->id : r.choices.back().id;
    } else if (!pad) for (platform::Key k : nav.keys) {
      if (k == platform::Key::KeyR && has("retry")) chosen = "retry";
      if (k == platform::Key::KeyV && has("replay")) chosen = "replay";   // (session.js offerReplay: WATCH REPLAY, V)
    }
  }

  // ---- draw
  ui.pushAlpha(float(std::clamp(age / 0.35, 0.0, 1.0)));
  scrim(ui, 2, 0, 0.62f);
  auto fadeSlide = [&](double delay, double dur = 0.4) { return easeOut((age - delay) / dur); };
  // the hero, vertically centred against the table
  {
    const float x = wx;
    float y = top + (wrapH - heroH) / 2;
    const std::string kick = std::string(r.trial ? "WORLD RACING" : "RACE") + (!r.difficulty.empty() && !r.trial ? " \xC2\xB7 " + upper(r.difficulty) : "") + " \xC2\xB7 RESULTS";
    float e = fadeSlide(0.05);
    ui.pushAlpha(e);
    heading(ui, x, y + 8 * u * (1 - e), u, tone::accent, kick);
    ui.popAlpha();
    y += 14 * u + 6 * u;
    e = fadeSlide(0.1, 0.45);
    ui.pushAlpha(e);
    float cfs = 32 * u;
    const float cwid = ui.textWidth(r.courseName, cfs, UiFont::CondItalic);
    if (cwid > heroW) cfs *= heroW / cwid;
    ui.textLH(x, y + 8 * u * (1 - e), 38 * u, cfs, UiFont::CondItalic, white, r.courseName);
    ui.popAlpha();
    y += 38 * u + 10 * u;
    // the place, settling in; the medal beside it
    {
      const float k = easeOut((age - 0.2) / 0.55), sc = 1.12f - 0.12f * k;
      ui.pushAlpha(float(std::clamp((age - 0.2) / 0.3, 0.0, 1.0)));
      ui.pushScale(x, y + placeH / 2, sc, sc);
      float wide = 0;
      if (dnf) wide = ui.textLH(x, y, placeH, 104 * u, UiFont::CondItalic, tone::accent, "DNF");
      else if (r.trial || r.place <= 0) wide = ui.textLH(x, y, placeH, 72 * u, UiFont::CondItalic, white, fmtRaceTime(r.time));
      else {
        const float base = baseOf(ui, y, placeH, 132 * u, UiFont::CondItalic);
        wide = baseText(ui, x, base, 132 * u, UiFont::CondItalic, white, std::to_string(r.place)) + 5 * u;
        wide += baseText(ui, x + wide, base, 44 * u, UiFont::CondItalic, tone::dim, ordSuffix(r.place));
      }
      ui.popTransform();
      if (hasMedal) {
        const float mk = easeOut((age - 0.55) / 0.7), m = 78 * u, mx = std::min(x + wide + 34 * u, x + heroW - m), my = y + placeH / 2 - m * 0.61f - 26 * u * (1 - mk);
        ui.pushAlpha(float(std::clamp((age - 0.55) / 0.3, 0.0, 1.0)));
        medal(ui, mx, my, m, r.medal);
        ui.popAlpha();
      }
      ui.popAlpha();
    }
    y += placeH + 10 * u;
    for (size_t i = 0; i < lineKinds.size(); i++) {
      const int k = lineKinds[i];
      const float e2 = fadeSlide(k == 2 ? 0.9 : 0.6 + 0.06 * double(i), 0.4);
      std::string label, val, em;
      vec4 vc = white, ec = white;
      std::string multS;
      if (mult) { char b[32]; std::snprintf(b, sizeof b, "%g", r.prizeMult); multS = std::string(" \xC2\xB7 ") + (r.difficulty.empty() ? "" : r.difficulty + " ") + "\xC3\x97" + b; }
      switch (k) {
        case 0: label = "Time"; val = fmtRaceTime(r.time); break;
        case 1: label = "Medal"; val = hasMedal ? (r.medal == 1 ? "Gold" : r.medal == 2 ? "Silver" : "Bronze") : "None"; break;
        case 2: label = "New personal best"; val = fmtRaceTime(r.time); vc = tone::green; if (r.previousBest > 0) { em = fmtDelta(r.time - r.previousBest); ec = tone::green; } break;
        case 3: label = "Personal best"; val = fmtRaceTime(r.previousBest); if (!dnf) { em = fmtDelta(r.time - r.previousBest); ec = r.time - r.previousBest > 0 ? tone::accent : tone::green; } break;
        case 4: { char b[32]; std::snprintf(b, sizeof b, "+%.2f", r.penalty); label = "Penalties"; val = b; vc = tone::accent; break; }
        case 5: label = "Tricks"; val = thousands(r.points); break;
        case 6: label = "Prize money" + multS; val = "+$" + thousands(r.prize); vc = tone::amber; break;
        default: label = "Prize money" + multS; val = "$0"; break;
      }
      ui.pushAlpha(e2);
      const float yy = y + 6 * u * (1 - e2), base = baseOf(ui, yy, lineH, 22 * u, NUM);
      if (i) ui.rect(x, yy, heroW, std::max(1.f, d * 0.8f), tone::line);
      baseText(ui, x, base, 14 * u, UiFont::BodySemi, k == 2 ? tone::green : tone::dim, label);
      float rx = x + heroW;
      rx -= baseText(ui, rx, base, 22 * u, NUM, vc, val, UiAlign::Right) + 12 * u;
      if (!em.empty()) baseText(ui, rx, base, 16 * u, NUM, ec, em, UiAlign::Right);
      ui.popAlpha();
      y += lineH;
    }
  }
  // the ranking
  if (table) {
    const float e = easeOut((age - 0.3) / 0.5), x = wx + heroW + 56 * u, y = top + (wrapH - tableH) / 2 + 20 * u * (1 - e);
    ui.pushAlpha(e);
    pane(ui, x, y, tableW, tableH, 14 * u, u);
    // columns: place | name | time | gap
    const float ix = x + 26 * u, r3 = x + tableW - 26 * u, r2 = r3 - 96 * u, x1 = ix + 44 * u, nameW = r2 - 100 * u - x1;
    float ty = y + tPad;
    if (!r.trial) heading(ui, ix, ty, u, tone::faint, "POS");
    heading(ui, x1, ty, u, tone::faint, r.trial ? "RUN" : "RACER");
    heading(ui, r2, ty, u, tone::faint, "TIME", UiAlign::Right);
    heading(ui, r3, ty, u, tone::faint, r.trial ? "YOU" : "GAP", UiAlign::Right);
    ty += thH;
    const float nfs = (big ? 14 : 15.5f) * u, tfs = (big ? 17 : 20) * u;
    for (size_t i = 0; i < shownRows; i++) {
      const auto& row = r.rows[i];
      const bool out = row.dnf || !std::isfinite(row.time);
      const float re = easeOut((age - 0.48 - double(i) * (big ? 0.03 : 0.06)) / 0.4), ry = ty + trH * float(i) + 8 * u * (1 - re);
      ui.pushAlpha(re * (out ? 0.55f : 1.f));
      if (row.me) ui.roundRect(x + 12 * u, ry + 1 * u, tableW - 24 * u, trH - 2 * u, 8 * u, a(white, 0.15f));
      else if (i > 0 && !r.rows[i - 1].me) ui.rect(ix, ry, r3 - ix, std::max(1.f, d * 0.8f), a(white, 0.07f));
      ui.textLH(ix, ry, trH, tfs, NUM, row.me ? tone::accent : i == 0 && !out && !r.trial ? tone::amber : tone::dim, out ? "\xE2\x80\x94" : std::to_string(i + 1));
      ui.textLH(x1, ry, trH, nfs, row.me ? UiFont::BodyBold : UiFont::BodySemi, white, ellipsis(ui, row.name, nfs, UiFont::BodySemi, nameW));
      ui.textLH(r2, ry, trH, tfs, NUM, white, out ? "DNF" : fmtRaceTime(row.time), UiAlign::Right);
      ui.textLH(r3, ry, trH, (big ? 13 : 14) * u, UiFont::BodySemi, tone::faint, out ? "\xE2\x80\x94" : fmtGap(row.gap), UiAlign::Right);
      ui.popAlpha();
    }
    ui.popAlpha();
  }
  // the buttons
  ui.pushAlpha(float(std::clamp((age - 0.8) / 0.4, 0.0, 1.0)));
  for (int i = 0; i < nc; i++) button(ui, btns[size_t(i)].x, byB, btns[size_t(i)].w, bh, bfs, btns[size_t(i)].label, i == r.focus, Btn::Plain, btns[size_t(i)].cap);
  ui.popAlpha();
  ui.popAlpha();
  return chosen;
}

} // namespace sl
