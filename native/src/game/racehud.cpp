#include "game/racehud.h"
#include "game/jobboardui.h"
#include "core/prompts.h"
#include "game/play.h"
#include "game/ui_widgets.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace sl {
using namespace ui_color;

namespace {
const float PIf = 3.14159265f;
std::string fmtDelta(double d) { char b[32]; std::snprintf(b, sizeof b, "%s%.2f", d < 0 ? "\xE2\x88\x92" : "+", std::fabs(d)); return b; }
std::string fmtGap(double g) {
  if (!std::isfinite(g) || g < 0.005) return "+0.00";
  if (g < 60) { char b[32]; std::snprintf(b, sizeof b, "+%.2f", g); return b; }
  return "+" + fmtRaceTime(g);
}
float easeOut(double t) { return uiw::ease(t); }
/// text on a baseline (CSS align-items: baseline rows)
float baseText(Ui& ui, float x, float base, float size, UiFont f, const vec4& c, const std::string& s, UiAlign al = UiAlign::Left, float tracking = 0) {
  float top = base - ui.ascent(f) * size - (ui.lineHeight(size, f) - (ui.ascent(f) - ui.descent(f)) * size) * 0.5f;
  return ui.text(x, top, size, f, c, s, al, tracking);
}
/// the baseline of a line box (top, line-height lh) for a font size
float baseOf(const Ui& ui, float top, float lh, float size, UiFont f) { return top + lh / 2 + (ui.ascent(f) + ui.descent(f)) / 2 * size; }
/// "4.8 km" / "184 m", as on the way signs (game/hud.cpp)
std::string fmtDist(double m) {
  char b[32];
  if (m >= 995) std::snprintf(b, sizeof b, "%.1f km", m / 1000); else std::snprintf(b, sizeof b, "%d m", int(std::max(0.0, std::round(m))));
  return b;
}
/// how strong the rivals are, in words (a colour is a course's): "Hard" -> "rivals hard"; "Free race" stays
bool isStrength(const std::string& s) { const std::string l = uiw::lower(s); return l == "easy" || l == "medium" || l == "hard" || l == "superhard"; }
std::string rivalsOf(const std::string& s) { return s.empty() ? s : isStrength(s) ? "Rivals: " + uiw::lower(s) : uiw::plain(s); }
/// "PODIUM \xC2\xB7 MEDIUM" -> "Podium \xC2\xB7 Rivals: medium"
std::string kickerOf(const std::string& s) {
  const std::string dot = " \xC2\xB7 ";
  std::string o;
  for (size_t p = 0; p <= s.size();) {
    size_t e = s.find(dot, p);
    if (e == std::string::npos) e = s.size();
    const std::string part = s.substr(p, e - p);
    o += (p ? std::string(", ") : "") + (isStrength(part) ? rivalsOf(part) : uiw::plain(part));
    p = e + dot.size();
  }
  return o;
}
} // namespace

namespace {
// the lower third, at the picture's left edge over the letterbox: what it is, its name on white, what it measures
void drawLowerThird(Ui& ui, const RaceHudState::Third& T, int grade) {
  using namespace uiw;
  const float u = liveU(ui), cu = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  const float bars = T.bars ? easeOut(T.age / 0.55) * (1 - easeOut((T.age - T.left) / 0.4)) : 0.f;
  if (bars > 0.002f) {
    ui.rect(0, 0, W, 84 * cu * bars, live::ink);
    ui.rect(0, H - 84 * cu * bars, W, 84 * cu * bars, live::ink);
  }
  if (T.title.empty()) return;
  const double out = T.age - (T.left - 0.4);
  // each bar runs in from the edge a moment after the one before, and back out again
  auto run = [&](int i) { return easeOut((T.age - 0.07 * i) / 0.28) * (1 - easeOut((out - 0.04 * i) / 0.22)); };
  const float x0 = 64 * u, kh = 28 * u, th = 60 * u, sh = 36 * u, rh = 38 * u;
  const float rowsH = rh * float(T.rows.size()), all = (T.kicker.empty() ? 0 : kh) + th + (T.stats.empty() ? 0 : sh) + rowsH;
  float y = std::round(H - 84 * cu - 30 * u - all);
  auto bar = [&](int i, float h, float w, const vec4& c, const std::function<void()>& f) {
    const float k = run(i);
    if (k > 0.004f) {
      ui.pushTranslate(-(w + LEAN * h + 20 * u) * (1 - k), 0);
      slab(ui, 0, y, w, h, c, false, true);
      f();
      ui.popTransform();
    }
    y += h;
  };
  if (!T.kicker.empty()) {   // (in the course's own colour, as on the bars and the sheet)
    const float fs = 19 * u;
    const std::string k = kickerOf(T.kicker);
    bar(1, kh, x0 + ui.textWidth(k, fs, UiFont::CondBold, 0.02f) + 16 * u, grade < 0 ? live::ink : runColor(grade), [&]() { ui.textLH(x0, y, kh, fs, UiFont::CondBold, white, k, UiAlign::Left, 0.02f); });
  }
  float fs = 46 * u, tw = ui.textWidth(T.title, fs, UiFont::CondHeavy);
  const float room = W * 0.72f - x0;
  if (tw > room) { fs *= room / tw; tw = room; }
  bar(0, th, x0 + tw + 34 * u, live::white, [&]() { ui.textLH(x0, y, th, fs, UiFont::CondHeavy, live::ink, T.title); });
  if (!T.stats.empty()) {
    // "Length 3.2 km   Drop 820 m   Hard": read as one line
    const float ls = 19 * u, vs = 23 * u, gap = 26 * u;
    struct Part { std::string l, v; int sign; float lw, vw; };
    std::vector<Part> ps;
    float w = x0;
    for (size_t i = 0; i < T.stats.size(); i++) {
      Part q{T.stats[i].first, T.stats[i].second, i < T.signs.size() && !T.signs[i].empty() ? gradeOf(T.signs[i]) : -1, 0, 0};
      q.l = q.l.substr(0, 1) + lower(q.l.substr(1));
      if (i < T.units.size() && !T.units[i].empty()) q.v += " " + lower(T.units[i]);
      else if (q.v.size() > 3 && (q.v.substr(q.v.size() - 3) == " KM" || q.v.substr(q.v.size() - 2) == " M")) q.v = lower(q.v);
      if (q.sign >= 0) { q.l.clear(); q.v = runName(q.sign); }   // (the sign says it)
      q.lw = q.l.empty() ? 0 : ui.textWidth(q.l, ls, UiFont::Cond) + 7 * u;
      q.vw = ui.textWidth(q.v, vs, UiFont::CondBold) + (q.sign >= 0 ? 26 * u : 0);
      w += q.lw + q.vw + (i ? gap : 0);
      ps.push_back(q);
    }
    bar(2, sh, w + 18 * u, live::ink, [&]() {
      const float base = baseOf(ui, y, sh, vs, UiFont::CondBold);
      float x = x0;
      for (const Part& q : ps) {
        if (!q.l.empty()) baseText(ui, x, base, ls, UiFont::Cond, live::onInk, q.l);
        x += q.lw;
        if (q.sign >= 0) runSign(ui, x + 9 * u, y + sh / 2, 10 * u, q.sign);
        baseText(ui, x + (q.sign >= 0 ? 26 * u : 0), base, vs, UiFont::CondBold, white, q.v);
        x += q.vw + gap;
      }
    });
  }
  if (!T.rows.empty()) {
    Ui::Tabular tab(ui);
    float nameW = 0, timeW = 0;
    for (const auto& r : T.rows) { nameW = std::max(nameW, ui.textWidth(ellipsis(ui, r.name, 24 * u, UiFont::CondBold, 300 * u), 24 * u, UiFont::CondBold)); timeW = std::max(timeW, ui.textWidth(r.time, 26 * u, UiFont::CondItalic)); }
    const float w = x0 + nameW + 40 * u + timeW + 22 * u, y00 = y;
    int i = 2;
    for (const auto& r : T.rows) {
      // (gold, silver and bronze stand at the edge; one leaning side down all rows)
      const float off = LEAN * (rowsH - (y - y00) - rh);
      bar(i, rh, w + off, r.me ? live::red : i % 2 ? live::snow : live::white, [&]() {
        slab(ui, 0, y, x0 - 22 * u, rh, metal(r.place), false, true);
        ui.textLH(x0 - 34 * u, y, rh, 28 * u, UiFont::CondHeavy, live::ink, std::to_string(r.place), UiAlign::Center);
        const vec4 c = r.me ? white : live::ink;
        ui.textLH(x0, y, rh, 24 * u, UiFont::CondBold, c, ellipsis(ui, r.name, 24 * u, UiFont::CondBold, 300 * u));
        ui.textLH(w - 8 * u, y, rh, 26 * u, UiFont::CondItalic, c, r.time, UiAlign::Right);
      });
      i++;
    }
  }
}

} // namespace

// what the bars remember between frames: when the penalty grew, when the place changed; and of the run, for the sheet
// after it, the times at the checkpoints and the top speed
namespace {
struct LiveBar {
  double last = 1e9, pen = 0, penAt = -100, posAt = -100, top = 0;
  int pos = 0, won = 0;
  bool mph = false;
  std::vector<RaceResults::Split> splits;
  void see(const RaceHudState& s) {
    if (s.shownFor < 0) return;   // (a cinematic's lettering only)
    if (s.shownFor < last) { pen = s.penalty; penAt = posAt = -100; pos = s.position; won = 0; top = 0; splits.clear(); }   // (a new race)
    last = s.shownFor;
    top = std::max(top, s.speed); mph = s.mph;
    if (!s.split.on) return;
    const RaceResults::Split q{s.split.name, s.split.split, s.split.delta, s.split.hasDelta};
    if (s.split.index > int(splits.size())) splits.push_back(q); else if (s.split.index == int(splits.size())) splits.back() = q;   // (first there: the gap comes with the next one)
    if (s.penalty > pen + 1e-6) penAt = s.shownFor;
    pen = s.penalty;
    if (s.position != pos && pos > 0 && s.position > 0) { won = s.position < pos ? 1 : -1; posAt = s.shownFor; }
    pos = s.position;
  }
} liveBar;
vec4 mixc(const vec4& p, const vec4& q, float k) { return p + (q - p) * std::clamp(k, 0.f, 1.f); }
} // namespace

void drawRaceHud(Ui& ui, const RaceHudState& s, float) {
  using namespace uiw;
  Ui::Tabular tab(ui);
  const float u = liveU(ui), W = float(ui.width()), H = float(ui.height());
  const UiFont NUM = UiFont::CondItalic, BIG = UiFont::CondHeavy;
  liveBar.see(s);
  // (under the intro's letterbox they wait outside the picture)
  const float boxed = s.third.on && s.third.bars ? easeOut(s.third.age / 0.25) * (1 - easeOut((s.third.age - s.third.left) / 0.3)) : 0.f;
  auto slide = [&](double delay) { return easeOut((s.shownFor - delay) / 0.25) * (1 - boxed); };
  int me = -1;
  const int n = int(s.standings.size());
  // (each gap is measured at its racer's own speed: a slow one ahead must not read further back than you)
  std::vector<double> gaps(size_t(n), 0.0);
  for (int i = 0; i < n; i++) { if (s.standings[size_t(i)].me) me = i; gaps[size_t(i)] = std::max(s.standings[size_t(i)].gap, i ? gaps[size_t(i - 1)] : 0.0); }
  // (while the interval of a checkpoint is up the list says the same: it is the gap that was measured there)
  if (me >= 0 && n >= 2 && s.split.on && s.split.hasDelta && s.split.age < 2.9) {
    const double q = std::fabs(s.split.delta);
    const int at = me > 0 && s.split.delta >= 0 ? me : me == 0 && s.split.delta < 0 ? 1 : -1;
    if (at > 0) for (int i = 1; i < n; i++) gaps[size_t(i)] = i < at ? std::min(gaps[size_t(i)], q) : i == at ? q : std::max(gaps[size_t(i)], q);
  }
  const int grade = gradeOf(s.rating);
  const float barH = 50 * u, foot = H - 46 * u;     // (the time and the speed stand on one line)
  // ---------------------------------------------------------------- bottom left: the place, the time, what was added to it
  if (const float e = slide(0); e > 0.004f) {
    ui.pushTranslate(-W * 0.4f * (1 - e), 0);
    const float y = foot - barH, lean = LEAN * barH;
    const std::string t = fmtRaceTime(std::max(0.0, s.time));
    const float ts = 45 * u, ps = 50 * u, of = 19 * u;
    std::vector<Seg> segs;
    const bool placed = !s.trial && s.position > 0 && s.time > 0;   // (nobody leads in the gate: place and list come with the clock)
    const std::string place = std::to_string(s.position), total = s.total > 0 ? "/" + std::to_string(s.total) : "";
    // (white; green for a moment when a place is won, red when one is lost)
    const float turn = liveBar.won ? 1 - float(std::clamp((s.shownFor - liveBar.posAt - 1.1) / 0.25, 0.0, 1.0)) : 0.f;
    const vec4 pc = mixc(live::white, liveBar.won > 0 ? live::green : live::red, turn), pi = mixc(live::ink, live::white, turn);
    const float placeW = ui.textWidth(place, ps, BIG), pw = placed ? 24 * u + placeW + 3 * u + ui.textWidth(total, of, UiFont::CondBold) + 9 * u : 0, pin0 = easeOut(s.time / 0.2);
    segs.push_back(placed ? Seg{13 * u + (pw - 13 * u) * pin0, pc} : Seg{13 * u, grade < 0 ? live::red : runColor(grade)});
    const float tw = ui.textWidth(t, ts, NUM), clockW = lean + tw + 26 * u;
    segs.push_back({clockW, live::ink});
    const float lead = segs[0].w;
    // the interval of the checkpoint just passed, then the penalty: blocks that slide out from behind the time
    const double sa = s.split.age;
    const float si = s.split.on && s.split.hasDelta ? easeOut(sa / 0.2) * (1 - easeOut((sa - 2.7) / 0.2)) : 0.f;
    const bool behind = s.split.delta > 0;
    const std::string ds = fmtDelta(s.split.delta);
    const float ds1 = 34 * u, dw = (lean + ui.textWidth(ds, ds1, NUM) + 20 * u) * si;
    if (dw > 1) segs.push_back({dw, behind ? live::red : live::green});
    char pb[32];
    std::snprintf(pb, sizeof pb, "+%.2f", s.penalty);
    // (yellow and named: red and green are for behind and ahead)
    const float pin = s.penalty > 0 ? easeOut((s.shownFor - liveBar.penAt) / 0.2) : 0.f;
    const float ws = 19 * u, wordW = ui.textWidth("Penalty", ws, UiFont::CondBold) + 9 * u, penW = (lean + wordW + ui.textWidth(pb, 28 * u, NUM) + 18 * u) * pin;
    if (penW > 1) segs.push_back({penW, live::yellow});
    strap(ui, 0, y, barH, segs);
    if (placed) {
      const float base = baseOf(ui, y, barH, ps, BIG);
      ui.pushClip(0, y, lead + lean * 0.5f, barH);
      baseText(ui, 24 * u, base, ps, BIG, pi, place);
      baseText(ui, 24 * u + placeW + 3 * u, base, of, UiFont::CondBold, mixc(live::onWhite, live::white, turn), total);
      ui.popClip();
    }
    ui.textLH(lead + lean * 0.5f + 13 * u, y, barH, ts, NUM, white, t);
    float x = lead + clockW;
    auto clipped = [&](float w, const std::function<void(float)>& f) { ui.pushClip(x + lean * 0.5f, y, std::max(0.f, w), barH); f(x + lean * 0.5f + 10 * u); ui.popClip(); };
    if (dw > 1) { clipped(dw, [&](float tx) { ui.textLH(tx, y, barH, ds1, NUM, white, ds); }); x += dw; }
    if (penW > 1) clipped(penW, [&](float tx) {
      const float base = baseOf(ui, y, barH, 28 * u, NUM);
      baseText(ui, tx, base, ws, UiFont::CondBold, live::ink, "Penalty");
      baseText(ui, tx + wordW, base, 28 * u, NUM, live::ink, pb);
    });
    // over the time: where that interval was taken; between checkpoints the racer ahead and how far away
    const float h2 = 27 * u, y2 = y - h2, fs = 19 * u;
    const float k2 = s.split.on ? easeOut(sa / 0.2) * (1 - easeOut((sa - 2.7) / 0.2)) : 0.f;
    const float x0 = 24 * u;
    if (k2 > 0.01f) {
      const std::string at = (s.split.index > 0 ? std::to_string(s.split.index) + (s.split.total ? "/" + std::to_string(s.split.total) : "") : std::string());
      std::string name = plain(s.split.name, true);
      if (name.empty() || name == "Checkpoint " + std::to_string(s.split.index)) name = "Checkpoint";   // (its number stands before it)
      name = ellipsis(ui, name, fs, UiFont::CondBold, 220 * u);
      const std::string st = s.split.hasDelta ? "" : fmtRaceTime(s.split.split);
      const float aw = ui.textWidth(at, fs, UiFont::CondBold), nw = ui.textWidth(name, fs, UiFont::CondBold), w2 = (x0 + aw + 10 * u + nw + (st.empty() ? 0 : 14 * u + ui.textWidth(st, fs, UiFont::CondBold)) + 14 * u) * k2;
      slab(ui, 0, y2, w2, h2, live::white, false, true);
      ui.pushClip(0, y2, w2, h2);
      ui.textLH(x0, y2, h2, fs, UiFont::CondBold, live::red, at);
      ui.textLH(x0 + aw + 10 * u, y2, h2, fs, UiFont::CondBold, live::ink, name);
      if (!st.empty()) ui.textLH(x0 + aw + 10 * u + nw + 14 * u, y2, h2, fs, UiFont::CondBold, live::onWhite, st);
      ui.popClip();
    } else if (placed && me >= 0 && n >= 2) {
      const auto& r = s.standings[size_t(me > 0 ? me - 1 : 1)];
      const double gap = std::fabs(gaps[size_t(me)] - gaps[size_t(me > 0 ? me - 1 : 1)]);
      const std::string name = ellipsis(ui, r.name, fs, UiFont::Cond, 200 * u), g = gap < 60 ? fmtDelta(me > 0 ? gap : -gap) : (me > 0 ? "+" : "\xE2\x88\x92") + fmtRaceTime(gap);
      const float nw = ui.textWidth(name, fs, UiFont::Cond), gw = std::max(48 * u, ui.textWidth(g, 21 * u, NUM));
      slab(ui, 0, y2, x0 + nw + 12 * u + gw + 12 * u, h2, live::ink2, false, true);
      ui.textLH(x0, y2, h2, fs, UiFont::Cond, white, name);
      ui.textLH(x0 + nw + 12 * u, y2, h2, 21 * u, NUM, white, g);
    }
    ui.popTransform();
  }
  // ---------------------------------------------------------------- top left: the course at the start, then who leads
  if (const float e = slide(0.06); e > 0.004f) {
    ui.pushTranslate(-W * 0.4f * (1 - e), 0);
    float y = 24 * u;
    // (its name says goodbye once the race is on)
    if (const float k = s.course.empty() ? 0.f : 1 - easeOut((s.shownFor - 9) / 0.25); k > 0.004f) {
      const float h = 32 * u, fs = 23 * u, lead = 13 * u, tw = ui.textWidth(s.course, fs, NUM);
      ui.pushTranslate(-W * 0.4f * (1 - k), 0);
      strap(ui, 0, y, h, {{lead, grade < 0 ? live::red : runColor(grade)}, {LEAN * h + tw + 22 * u, live::ink}});
      if (grade == 3) slab(ui, lead, y, 2 * u, h, live::white);   // (black on the dark bar: a white edge, as on the sign)
      ui.textLH(lead + LEAN * h * 0.5f + 11 * u, y, h, fs, NUM, white, s.course);
      ui.popTransform();
      y += (h + 8 * u) * k;
    }
    // the first three and you between your neighbours, one leaning tower
    std::vector<int> idx;
    if (!s.trial && n >= 2 && s.time > 0) {
      if (me <= 3) for (int i = 0; i < std::min(4, n); i++) idx.push_back(i);
      else { const int a0 = std::min(me - 1, n - 3); idx = {0}; for (int i = a0; i < a0 + 3 && i < n; i++) if (i > 0) idx.push_back(i); }
    }
    const float rh = 25 * u, fs = 18 * u, rank = 26 * u;
    float nameW = 0;
    std::vector<std::string> names;
    for (int i : idx) { names.push_back(ellipsis(ui, s.standings[size_t(i)].name, fs, UiFont::Cond, 150 * u)); nameW = std::max(nameW, ui.textWidth(names.back(), fs, UiFont::CondBold)); }
    const float total = rank + 14 * u + nameW + 16 * u + 56 * u, tall = rh * float(idx.size());
    ui.pushTranslate(-W * 0.4f * (1 - easeOut(s.time / 0.25)), 0);
    for (size_t k = 0; k < idx.size(); k++) {
      const auto& r = s.standings[size_t(idx[k])];
      const float off = LEAN * (tall - rh * float(k + 1)), ry = std::round(y + rh * float(k)), h = std::round(y + rh * float(k + 1)) - ry;
      strap(ui, 0, ry, h, {{rank + off, r.me ? live::red : live::ink}, {total - rank, r.me ? live::red : k % 2 ? live::snow : live::white}});
      if (k > 0 && idx[k] - idx[k - 1] > 1) ui.rect(0, ry, rank + off, std::max(1.f, std::round(2 * u)), live::snow);   // (some places left out)
      const vec4 c = r.me ? live::white : live::ink;
      ui.textLH(off + rank * 0.62f, ry, h, fs, UiFont::CondBold, white, std::to_string(idx[k] + 1), UiAlign::Center);
      ui.textLH(off + rank + 12 * u, ry, h, fs, r.me ? UiFont::CondBold : UiFont::Cond, c, names[k]);
      ui.textLH(off + total - 6 * u, ry, h, fs, r.me ? UiFont::CondBold : UiFont::Cond, r.me ? c : live::onWhite, idx[k] == 0 ? "Leader" : fmtGap(gaps[size_t(idx[k])]), UiAlign::Right);
    }
    ui.popTransform();
    ui.popTransform();
  }
  // ---------------------------------------------------------------- top centre: the sign to the next gate
  if (const float e = s.hasNext && s.countdown.empty() ? slide(0.1) : 0.f; e > 0.004f) {
    const std::string nd = fmtDist(s.nextDist);
    const bool gate = s.nextLabel == "GATE";
    const float ang = float(std::clamp(s.nextAngle, -179.0, 179.0)), h = 46 * u, fs = 31 * u, sq = 48 * u;
    const float body = std::max(ui.textWidth("888 m", fs, BIG), ui.textWidth(nd, fs, BIG)) + 28 * u, w = sq + body, y = -h * (1 - e);
    const int side = ang < -14 ? -1 : ang > 14 ? 1 : 0;
    const float x = std::round(W / 2 - w / 2);
    // (the board points to the side the gate is on, the arrow stands at that end)
    const float ax = side > 0 ? x + w - sq : x, tx = side > 0 ? x : x + sq;
    ui.rect(tx, y, body, h, live::white);
    if (side == 0) ui.rect(ax, y, sq, h, gate ? live::red : live::blue);
    else wayBoard(ui, side < 0 ? ax - h * 0.3f : ax, y, sq + h * 0.3f, h, gate ? live::red : live::blue, side);
    wayArrow(ui, ax + sq / 2, y + h / 2, 30 * u, ang * PIf / 180, white);
    ui.textLH(tx + body / 2, y, h, fs, BIG, live::ink, nd, UiAlign::Center);
  }
  // ---------------------------------------------------------------- right: the speed, and the course down to the finish
  if (const float e = slide(0.06); e > 0.004f) {
    ui.pushTranslate(W * 0.3f * (1 - e), 0);
    drawSpeedBar(ui, s.speed, s.mph);
    if (s.toFinish >= 0) {
      const float x = std::round(W - 26 * u), y0 = std::round(H * 0.2f), y1 = std::round(H * 0.68f), t = std::max(1.f, std::round(3 * u)), rim = std::max(1.f, std::round(1.4f * u));
      const float k = float(std::clamp(s.progress, 0.0, 1.0)), py = y0 + (y1 - y0) * k;
      auto tick = [&](float y, float w, const vec4& c) { ui.rect(x - w - rim, y - t / 2 - rim, w + 2 * rim, t + 2 * rim, live::ink); ui.rect(x - w, y - t / 2, w, t, c); };
      ui.rect(x - rim, y0 - rim, t + 2 * rim, y1 - y0 + 2 * rim, live::ink);
      tick(y0, 9 * u, live::white);
      for (const float q : s.cpAt) tick(y0 + (y1 - y0) * std::clamp(q, 0.f, 1.f), 9 * u, q <= k ? live::red : live::white);   // (each where it stands; red once you are past it)
      ui.rect(x, y0, t, y1 - y0, live::white);
      ui.rect(x, y0, t, py - y0, live::red);
      // the finish: two rows of a chequered flag
      const float q = std::max(2.f, std::round(4 * u));
      ui.rect(x + t - 5 * q - rim, y1 - rim, 5 * q + 2 * rim, 2 * q + 2 * rim, live::ink);
      for (int i = 0; i < 5; i++) ui.rect(x + t - float(i + 1) * q, y1 + (i % 2 ? q : 0), q, q, live::white);
      // you, and what is left
      const std::string fd = fmtDist(s.toFinish);
      const float h = 24 * u, fs = 20 * u, w = ui.textWidth(fd, fs, UiFont::CondBold) + 18 * u, rx = x - 4 * u;
      ui.polyAA({vec2(rx, py), vec2(rx - h * 0.4f, py + h / 2), vec2(rx - h * 0.4f - w, py + h / 2), vec2(rx - h * 0.4f - w, py - h / 2), vec2(rx - h * 0.4f, py - h / 2)}, live::ink);
      ui.textLH(rx - h * 0.3f - 6 * u, py - h / 2, h, fs, UiFont::CondBold, white, fd, UiAlign::Right);
    }
    ui.popTransform();
  }
  // ---------------------------------------------------------------- 3-2-1-GO: the start lights, the numeral under them
  if (!s.countdown.empty()) {
    const bool go = s.countdown == "GO";
    const double dur = go ? 1.2 : 1.0, t = s.countdownAge;
    if (t < dur) {
      const int lit = go ? 3 : std::clamp(4 - std::atoi(s.countdown.c_str()), 0, 3);
      const float out = 1 - easeOut((t - dur + 0.15) / 0.15), lw = 62 * u, lh = 24 * u, gap = 6 * u, lx = W / 2 - (3 * lw + 2 * gap) / 2 - LEAN * lh / 2;
      const float up = go ? -(lh + 4 * u) * (1 - out) : 0;
      slab(ui, lx - 8 * u, up, 3 * lw + 2 * gap + 16 * u, lh + 8 * u, live::ink);
      for (int i = 0; i < 3; i++) slab(ui, lx + float(i) * (lw + gap) + LEAN * 8 * u, up, lw, lh, i < lit ? (go ? live::green : live::red) : live::ink2);
      const float fs = 158 * u, cy = H * 0.235f, sc = 1.14f - 0.14f * easeOut(t / 0.16);
      ui.pushAlpha(easeOut(t / 0.08) * out);
      ui.pushScale(W / 2, cy, sc, sc);
      edgeText(ui, W / 2 - LEAN * fs * 0.1f, cy, fs, BIG, white, s.countdown, UiAlign::Center);
      ui.popTransform();
      ui.popAlpha();
    }
  }
  // ---------------------------------------------------------------- the race control's word (WRONG WAY, RESPAWN...)
  if (!s.notice.empty()) {
    const float k = easeOut(s.noticeAge / 0.18) * (s.noticeFor > 0 ? 1 - easeOut((s.noticeAge - s.noticeFor) / 0.18) : 1.f);
    if (k > 0.01f) {
      float fs = 34 * u;
      const std::string what = kickerOf(s.notice);
      const float tw0 = ui.textWidth(what, fs, BIG), maxT = W * 0.7f;
      if (tw0 > maxT) fs *= maxT / tw0;
      const float h = 54 * u, w = (std::min(tw0, maxT) + 56 * u) * k, cy = s.countdown.empty() ? 131 * u : H * 0.4f, x = W / 2 - w / 2 - LEAN * h / 2;
      slab(ui, x, cy - h / 2, w, h, s.noticeKind == 1 ? live::red : s.noticeKind == 2 ? live::green : live::ink);
      ui.pushClip(x + LEAN * h, cy - h / 2, std::max(0.f, w - LEAN * h), h);
      ui.textLH(W / 2, cy - h / 2, h, fs, BIG, white, what, UiAlign::Center);
      ui.popClip();
    }
  }
  // ---------------------------------------------------------------- the intro's letterbox and lower third
  if (s.third.on) drawLowerThird(ui, s.third, grade);
}

void drawSpeedBar(Ui& ui, double speed, bool mph, const std::string& gear, int limit) {
  using namespace uiw;
  Ui::Tabular tab(ui);
  const float u = liveU(ui), W = float(ui.width()), foot = float(ui.height()) - 46 * u, barH = 50 * u, sh = 17 * u, y = foot - barH - sh, h = barH + sh;
  const double v = std::fabs(speed) * (mph ? 2.23694 : 3.6);
  const std::string num = std::to_string(int(std::lround(v))), unit = mph ? "mph" : "km/h";
  const float fs = 51 * u, us = 20 * u, uw = ui.textWidth(unit, us, UiFont::CondBold), gw = gear.empty() ? 0 : 40 * u;
  const float w = 22 * u + ui.textWidth("188", fs, UiFont::CondHeavy) + 6 * u + uw + 24 * u, x = W - w;
  if (gw > 0) {
    slab(ui, x - gw, y, gw + LEAN * h + 1, h, live::white, true, false);
    ui.textLH(x - gw / 2 + LEAN * h / 2, y, h, 36 * u, UiFont::CondHeavy, live::ink, gear, UiAlign::Center);
  }
  slab(ui, x, y, w, h, live::ink, true, false);
  const float base = foot - 24 * u;   // (clear of the scale: the unit has letters that hang)
  baseText(ui, W - 24 * u, base, us, UiFont::CondBold, live::onInk, unit, UiAlign::Right);
  baseText(ui, W - 24 * u - uw - 6 * u, base, fs, UiFont::CondHeavy, white, num, UiAlign::Right);
  // the scale: a fine tick for every 5 (a car: 10), a longer one for every 20 (50); its fast end reads red
  const int step = gear.empty() ? 5 : 10, major = gear.empty() ? 4 : 5, nt = mph ? 20 : gear.empty() ? 32 : 24;
  const double hot = limit > 0 ? limit * (mph ? 0.621371 : 1.0) + 0.5 : mph ? 60 : 100;
  const float sx = x + 13 * u, sw = W - 24 * u - sx - LEAN * 12 * u, sy = foot - 5 * u, tw = std::max(1.f, std::round(1.6f * u));
  for (int i = 0; i <= nt; i++) {
    const float th = i % major ? 5 * u : 9 * u;
    slab(ui, sx + (sw - tw) * float(i) / float(nt), sy - th, tw, th, double(i * step) <= v + 0.01 ? (i * step >= hot ? hex(0xff4a3d) : white) : hex(0x4b535f));
  }
  if (limit > 0) {   // (the road sign itself)
    const float r = 24 * u, cx = x - gw - r - 6 * u, cy = y + h / 2;
    ui.circle(cx, cy, r, white);
    ui.ring(cx, cy, r, r * 0.24f, live::red);
    ui.textLH(cx, cy - r, 2 * r, r * (limit > 99 ? 0.92f : 1.12f), UiFont::CondBold, live::ink, std::to_string(limit), UiAlign::Center);
  }
}

void drawStinger(Ui& ui, const std::string& label, double age) {
  const double t = age / 0.9;
  if (t < 0 || t >= 1.1) return;
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height()), sk = H * uiw::LEAN;
  // -115 % -> 0 (36 %..60 %) -> 115 %: a dark curtain that leans like the bars, a white and a red one before it
  auto ease3 = [](float k) { k = std::clamp(k, 0.f, 1.f); return k < 0.5f ? 4 * k * k * k : 1 - std::pow(-2 * k + 2, 3.f) / 2; };
  auto at = [&](float q) { return q < 0.36f ? -1.15f * (1 - ease3(q / 0.36f)) : q < 0.6f ? 0.f : 1.15f * ease3((q - 0.6f) / 0.4f); };
  auto sheet = [&](float off, float x0, float x1, const vec4& c) { const float o = off * (W + 2 * sk); ui.polyAA({vec2(x0 + o + sk, 0), vec2(x1 + o + sk, 0), vec2(x1 + o, H), vec2(x0 + o, H)}, c); };
  const float q0 = std::clamp(float(t), 0.f, 1.f), q1 = std::clamp(float((age - 0.05) / 0.9), 0.f, 1.f);
  if (q0 < 1) { sheet(at(q0), -sk - 90 * u, W + 90 * u, uiw::live::red); sheet(at(q0), -sk - 34 * u, W + 34 * u, uiw::live::white); }
  if (q1 < 1) {
    const float o = at(q1) * (W + 2 * sk), fs = 128 * u, tw = ui.textWidth(label, fs, UiFont::CondHeavy);
    sheet(at(q1), -sk, W, uiw::live::ink);
    ui.textLH(W / 2 + o, H / 2 - fs / 2, fs, fs, UiFont::CondHeavy, white, label, UiAlign::Center);
    for (int i = 0; i < 2; i++) uiw::slab(ui, W / 2 + o - tw / 2 - (60 + 40 * float(i)) * u - uiw::LEAN * 40 * u, H / 2 - 40 * u, 22 * u, 84 * u, i ? uiw::live::white : uiw::live::red);
  }
}

void drawCineBars(Ui& ui, float bars, float skip, const std::string& label, const std::string& key) {
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  if (bars > 0.002f) {   // 84u each, growing from its own edge
    ui.rect(0, 0, W, 84 * u * bars, uiw::live::ink);
    ui.rect(0, H - 84 * u * bars, W, 84 * u * bars, uiw::live::ink);
  }
  if (skip > 0.01f && !label.empty()) {   // the label and its key in the bottom bar
    const float q = uiw::liveU(ui), kh = 28 * q, kw = uiw::keyWidth(ui, kh, key), y = H - 42 * u - kh / 2, x1 = W - 64 * u;
    ui.pushAlpha(skip);
    ui.textLH(x1 - kw - 10 * q, y, kh, 21 * q, UiFont::CondBold, white, label == "SKIP" ? "Skip" : label, UiAlign::Right);
    uiw::key(ui, x1 - kw, y, kh, key);
    ui.popAlpha();
  }
}

void drawReplayBadge(Ui& ui, const std::string& time, bool slow, double age, double now) {
  using namespace uiw;
  (void)now;
  const float u = liveU(ui), y = 84 * ui.cssU() + 24 * u, h = 44 * u, lean = LEAN * h, fs = 29 * u;
  Ui::Tabular tab(ui);
  const float w1 = 24 * u + ui.textWidth("Replay", fs, UiFont::CondHeavy) + 14 * u, w2 = lean + std::max(84 * u, ui.textWidth(time, fs, UiFont::CondItalic)) + 24 * u;
  const float w3 = slow ? lean + ui.textWidth("Slow motion", 22 * u, UiFont::CondBold) + 24 * u : 0;
  ui.pushTranslate(-(w1 + w2 + w3 + lean) * (1 - easeOut(age / 0.25)), 0);
  strap(ui, 0, y, h, {{w1, live::red}, {w2, live::ink}, {w3, live::white}});
  ui.textLH(24 * u, y, h, fs, UiFont::CondHeavy, white, "Replay");
  ui.textLH(w1 + lean / 2 + 12 * u, y, h, fs, UiFont::CondItalic, white, time);
  if (slow) ui.textLH(w1 + w2 + lean / 2 + 12 * u, y, h, 22 * u, UiFont::CondBold, live::ink, "Slow motion");
  ui.popTransform();
}

// ============================================================================ the results screen
std::string frameRaceResults(Ui& ui, const UiNav& nav, const Input& in, RaceResults& r, double now) {
  using namespace uiw;
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  const UiFont NUM = UiFont::CondItalic;
  Ui::Tabular tab(ui);
  if (r.shownAt < 0) {
    r.shownAt = now;
    if (r.splits.empty()) r.splits = liveBar.splits;
    if (r.topSpeed <= 0) { r.topSpeed = liveBar.top; r.mph = liveBar.mph; }
  }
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
  const float bh = 52 * u, bfs = 25 * u;
  float bw = 0;
  for (int i = 0; i < nc; i++) {
    const auto& c = r.choices[size_t(i)];
    Bt& b = btns[size_t(i)];
    b.cap = pad ? (c.key == "ENTER" ? prompts::K(in, "confirm") : c.key == "ESC" ? prompts::K(in, "cancel") : "") : c.key;
    b.label = c.label;   // ("WATCH REPLAY" -> "Watch replay")
    for (size_t k = 1; k < b.label.size(); k++) b.label[k] = char(std::tolower(static_cast<unsigned char>(b.label[k])));
    if (c.label == "OK") b.label = "OK";
    b.w = std::max(180 * u, ui.textWidth(b.label, bfs, UiFont::CondBold) + bh * 0.9f + (b.cap.empty() ? 0 : keyWidth(ui, bh * 0.5f, b.cap)));
    bw += b.w + (i ? 6 * u : 0);
  }
  // ---- heights: the hero, the table
  std::vector<int> lineKinds;   // 0 time, 1 medal (trial), 2 new pb, 3 pb, 4 penalties, 5 points, 6 prize, 7 prize 0, 8 top speed
  if (!dnf && !r.trial && r.place > 0) lineKinds.push_back(0);
  if (r.trial && !dnf) lineKinds.push_back(1);
  if (r.pb && !dnf) lineKinds.push_back(2); else if (r.previousBest > 0) lineKinds.push_back(3);
  if (r.penalty > 0) lineKinds.push_back(4);
  if (r.points > 0) lineKinds.push_back(5);
  const bool mult = std::fabs(r.prizeMult - 1) > 1e-6;
  if (r.prize > 0) lineKinds.push_back(6); else if (mult && !dnf && !r.trial) lineKinds.push_back(7);
  if (r.topSpeed > 1) lineKinds.push_back(8);
  const float heroW = 400 * u, headH = 84 * u;
  float lineH = 36 * u, placeH = 150 * u;
  const bool big = r.rows.size() > 8;
  const float tableW = 620 * u, tableMax = (big ? 600 : 470) * u;
  const bool table = !r.rows.empty();
  size_t shownRows = r.rows.size();
  float trH = (big ? 33 : 44) * u, tableH = trH * float(shownRows);
  while (table && tableH > tableMax && shownRows > 1) { shownRows--; tableH -= trH; }
  // your times at the checkpoints: under your own lines, or under a short field; two columns when there are many
  const int nSp = int(r.splits.size()), spCols = nSp > 5 ? 2 : 1, spRows = (nSp + spCols - 1) / spCols;
  const float spRow = 26 * u, spH = nSp ? 34 * u + spRow * float(spRows) + 12 * u : 0;
  auto heroOf = [&]() { return placeH + 8 * u + lineH * float(lineKinds.size()) + 14 * u; };
  float wrapH = std::max(heroOf(), table ? tableH : 0.f);
  const bool spRight = nSp && table && wrapH - tableH > wrapH - heroOf();
  if (nSp) wrapH = std::max(wrapH, spRight ? tableH + spH : heroOf() + spH);
  // (what is over goes to the place, then to the lines: no column ends in a blank)
  if (float over = wrapH - heroOf() - (spRight ? 0 : spH); over > 0 && !lineKinds.empty()) {
    const float p = std::min(over, 44 * u);
    placeH += p; over -= p;
    lineH += std::min(over / float(lineKinds.size()), 14 * u);
  }
  if (table && !spRight && shownRows) { trH = std::min(wrapH / float(shownRows), 64 * u); tableH = trH * float(shownRows); }
  const float totalH = headH + wrapH + 14 * u + bh;
  const float top = std::round(std::max(20 * u, (H - totalH) / 2)), wrapW = heroW + (table ? tableW : 0), wx = std::round((W - wrapW) / 2), byB = top + headH + wrapH + 14 * u;
  float bx = wx + wrapW - bw;
  for (Bt& b : btns) { b.x = bx; bx += b.w + 6 * u; }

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
      if (k == platform::Key::KeyR) chosen = has("again") ? "again" : has("retry") ? "retry" : chosen;
      if (k == platform::Key::KeyV && has("replay")) chosen = "replay";   // (session.js offerReplay: WATCH REPLAY, V)
    }
  }

  // ---- draw: the timing sheet of the race. A dark head with the course, your place on red, the field on white
  auto run = [&](double delay, double dur = 0.25) { return easeOut((age - delay) / dur); };
  ui.rect(0, 0, W, H, a(live::ink, 0.55f * run(0)));
  const int grade = gradeOf(r.rating);
  if (const float e = run(0.05); e > 0.004f) {   // (it runs out from the left)
    const float hw = wrapW * e, lead = 16 * u;
    strap(ui, wx, top, headH, {{std::min(hw, lead), grade < 0 ? live::red : runColor(grade)}, {std::max(0.f, hw - lead), live::ink}}, false, false);
    if (grade == 3) slab(ui, wx + lead, top, 3 * u, headH, live::white);   // (black on the dark head: a white edge)
    ui.pushClip(wx, top, hw, headH);
    const float lx = wx + lead + LEAN * headH + 10 * u, rx = wx + wrapW - 24 * u;
    const std::string kind = r.trial ? "Practice" : r.difficulty.empty() ? "Results" : "Results, " + uiw::lower(rivalsOf(r.difficulty));
    const float kw = ui.textWidth(kind, 24 * u, UiFont::CondBold);
    float cfs = 46 * u;
    const float room = rx - lx - kw - 24 * u, cw = ui.textWidth(r.courseName, cfs, UiFont::CondHeavy);
    if (cw > room) cfs *= std::max(0.5f, room / cw);
    ui.textLH(lx, top, headH, cfs, UiFont::CondHeavy, white, ellipsis(ui, r.courseName, cfs, UiFont::CondHeavy, room));
    ui.textLH(rx, top, headH, 24 * u, UiFont::CondBold, live::onInk, kind, UiAlign::Right);
    ui.popClip();
  }
  const float bodyY = top + headH;
  // your times at the checkpoints and how far off the fastest, on the dark column or on white
  auto splitsAt = [&](float x, float y0, float w, bool dark) {
    const vec4 c = dark ? live::white : live::ink, good = dark ? hex(0x4fd08a) : live::green, bad = dark ? hex(0xff6a5c) : live::red;
    const float lx = x + 26 * u, rx = x + w - 24 * u, gap = 30 * u, cw = (rx - lx - gap * float(spCols - 1)) / float(spCols), fs = 20 * u;
    ui.rect(x, y0 + 6 * u, w, 26 * u, dark ? live::ink : live::snow);
    ui.textLH(lx, y0 + 6 * u, 26 * u, 19 * u, UiFont::CondBold, c, "At the checkpoints");
    ui.textLH(rx, y0 + 6 * u, 26 * u, 18 * u, UiFont::Cond, dark ? live::onInk : live::onWhite, "Gap to the fastest", UiAlign::Right);
    float dw = 0;
    for (const auto& q : r.splits) if (q.hasDelta) dw = std::max(dw, ui.textWidth(fmtDelta(q.delta), fs, NUM) + 14 * u);
    for (int i = 0; i < nSp; i++) {
      const RaceResults::Split& q = r.splits[size_t(i)];
      const float sx = lx + float(i / spRows) * (cw + gap), y = y0 + 36 * u + spRow * float(i % spRows);
      std::string name = plain(q.name, true);
      if (name.empty() || name == "Checkpoint " + std::to_string(i + 1) || spCols > 1) name.clear();
      const float nw = ui.textLH(sx, y, spRow, fs, UiFont::CondHeavy, c, std::to_string(i + 1)) + 12 * u, tw = ui.textWidth(fmtRaceTime(q.time), fs, NUM);
      if (q.hasDelta) ui.textLH(sx + cw, y, spRow, fs, NUM, q.delta > 0 ? bad : good, fmtDelta(q.delta), UiAlign::Right);
      ui.textLH(sx + cw - dw, y, spRow, fs, NUM, c, fmtRaceTime(q.time), UiAlign::Right);
      if (!name.empty()) ui.textLH(sx + std::max(nw, 22 * u), y, spRow, 18 * u, UiFont::Cond, c, ellipsis(ui, name, 18 * u, UiFont::Cond, cw - dw - tw - nw - 14 * u));
    }
  };
  if (const float e = run(0.12); e > 0.004f) {
    const float x = wx, lx = x + 26 * u, rx = x + heroW - 24 * u;
    ui.pushAlpha(e);
    ui.rect(x, bodyY, heroW, wrapH, live::ink2);
    // the place, large, on a leaning block: the first three's in their metal, as in the field's list; beside it what
    // that is worth
    ui.rect(x, bodyY, heroW, placeH, dnf ? live::ink2 : live::red);
    ui.pushClip(x, bodyY, heroW * run(0.18), placeH);
    if (dnf) ui.textLH(lx, bodyY, placeH, 116 * u, UiFont::CondHeavy, white, "DNF");
    else if (r.trial || r.place <= 0) {
      if (hasMedal) slab(ui, x, bodyY, 26 * u, placeH, metal(r.medal), false, true);
      ui.textLH(lx + (hasMedal ? 26 * u + LEAN * placeH * 0.5f : 0), bodyY, placeH, 84 * u, UiFont::CondHeavy, white, fmtRaceTime(r.time));
    } else {
      const std::string no = std::to_string(r.place), word = r.place == 1 ? "Winner" : r.place <= 3 ? "Podium" : "", of = std::to_string(std::max<size_t>(r.rows.size(), size_t(r.place))) + " racers";
      const float ns = 158 * u, nw = ui.textWidth(no, ns, UiFont::CondHeavy), bw2 = 24 * u + nw + 16 * u;
      slab(ui, x, bodyY, bw2, placeH, r.place <= 3 ? metal(r.place) : live::redDeep, false, true);
      ui.textLH(x + 20 * u, bodyY, placeH, ns, UiFont::CondHeavy, r.place <= 3 ? live::ink : white, no);
      const float wx2 = x + bw2 + LEAN * placeH * 0.5f + 22 * u, mid = bodyY + placeH / 2;
      if (word.empty()) ui.textLH(wx2, bodyY, placeH, 40 * u, UiFont::CondHeavy, white, "of " + of);
      else {
        ui.textLH(wx2 + LEAN * 22 * u, mid - 50 * u, 56 * u, 54 * u, UiFont::CondHeavy, white, word);
        ui.textLH(wx2 - LEAN * 22 * u, mid + 8 * u, 34 * u, 30 * u, UiFont::CondBold, white, of);
      }
    }
    ui.popClip();
    float y = bodyY + placeH + 8 * u;
    const float line = std::max(1.f, std::round(u));
    for (size_t i = 0; i < lineKinds.size(); i++) {
      const int k = lineKinds[i];
      std::string label, val, em;
      vec4 vc = white, ec = white;
      const vec4 good = hex(0x4fd08a), bad = hex(0xff6a5c);
      std::string multS;
      if (mult) { char b[32]; std::snprintf(b, sizeof b, "%g", r.prizeMult); multS = std::string(" \xC3\x97") + b; }
      switch (k) {
        case 0: label = "Time"; val = fmtRaceTime(r.time); break;
        case 1: label = "Medal"; val = hasMedal ? (r.medal == 1 ? "Gold" : r.medal == 2 ? "Silver" : "Bronze") : "None"; break;
        case 2: label = "New personal best"; val = fmtRaceTime(r.time); vc = good; if (r.previousBest > 0) { em = fmtDelta(r.time - r.previousBest); ec = good; } break;
        case 3: label = "Personal best"; val = fmtRaceTime(r.previousBest); if (!dnf) { em = fmtDelta(r.time - r.previousBest); ec = r.time - r.previousBest > 0 ? bad : good; } break;
        case 4: { char b[32]; std::snprintf(b, sizeof b, "+%.2f", r.penalty); label = "Penalties"; val = b; vc = live::yellow; break; }
        case 5: label = "Tricks"; val = thousands(r.points); break;
        case 8: label = "Top speed"; val = std::to_string(int(std::lround(r.topSpeed * (r.mph ? 2.23694 : 3.6)))) + (r.mph ? " mph" : " km/h"); break;
        case 6: label = "Prize money" + multS; val = "$" + thousands(r.prize); break;
        default: label = "Prize money" + multS; val = "$0"; break;
      }
      ui.pushAlpha(run(0.3 + 0.05 * double(i)));
      const float base = baseOf(ui, y, lineH, 27 * u, NUM);
      if (i) ui.rect(lx, y, rx - lx, line, a(white, 0.14f));
      baseText(ui, lx, base, 21 * u, UiFont::Cond, k == 2 ? good : white, label);
      const float vx = rx - baseText(ui, rx, base, 27 * u, NUM, vc, val, UiAlign::Right) - 12 * u;
      if (!em.empty()) baseText(ui, vx, base, 21 * u, NUM, ec, em, UiAlign::Right);
      ui.popAlpha();
      y += lineH;
    }
    if (nSp && !spRight) splitsAt(x, y, heroW, true);
    ui.popAlpha();
  }
  // the field: a row each, the place on a dark block, yours red
  if (table) {
    const float x = wx + heroW, r3 = x + tableW - 24 * u, r2 = r3 - 104 * u, rank = 52 * u;
    if (tableH < wrapH) ui.rect(x, bodyY + tableH, tableW, wrapH - tableH, a(live::white, run(0.15)));
    if (spRight) { ui.pushAlpha(run(0.3)); splitsAt(x, bodyY + tableH, tableW, false); ui.popAlpha(); }
    const float nfs = (big ? 21 : 25) * u, tfs = (big ? 23 : 28) * u;
    for (size_t i = 0; i < shownRows; i++) {
      const auto& row = r.rows[i];
      const bool out = row.dnf || !std::isfinite(row.time);
      const float e = run(0.15 + double(i) * (big ? 0.02 : 0.04), 0.2), y = bodyY + std::round(trH * float(i)), h = bodyY + std::round(trH * float(i + 1)) - y;
      if (e < 0.004f) continue;
      ui.pushAlpha(e);
      ui.rect(x, y, tableW, h, row.me ? live::red : i % 2 ? live::snow : live::white);
      const vec4 c = row.me ? live::white : out ? live::onWhite : live::ink;
      if (!r.trial) {
        const bool top3 = i < 3 && !out;
        ui.rect(x, y, rank, h, top3 ? metal(int(i) + 1) : row.me ? live::redDeep : live::ink);
        ui.textLH(x + rank / 2, y, h, tfs, UiFont::CondHeavy, top3 ? live::ink : live::white, out ? "" : std::to_string(i + 1), UiAlign::Center);
      }
      const float x1 = x + rank + 16 * u;
      ui.textLH(x1, y, h, nfs, UiFont::CondBold, c, ellipsis(ui, row.name, nfs, UiFont::CondBold, r2 - 104 * u - x1));
      ui.textLH(r2, y, h, tfs, NUM, c, out ? "DNF" : fmtRaceTime(row.time), UiAlign::Right);
      ui.textLH(r3, y, h, nfs, UiFont::Cond, row.me ? c : live::onWhite, out || (i == 0 && row.gap < 0.005) ? "" : fmtGap(row.gap), UiAlign::Right);
      ui.popAlpha();
    }
  }
  // the buttons, under the sheet's right end
  ui.pushAlpha(run(0.5));
  for (int i = 0; i < nc; i++) boardButton(ui, btns[size_t(i)].x, byB, btns[size_t(i)].w, bh, bfs, btns[size_t(i)].label, i == r.focus, btns[size_t(i)].cap);
  ui.popAlpha();
  return chosen;
}

} // namespace sl
