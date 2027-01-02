#include "game/race_settings.h"
#include "core/prompts.h"
#include "game/menus.h"
#include "game/ui_widgets.h"
#include "game/uikit.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace sl {

namespace {
struct Choice { const char* name; const char* say; double prize; };
struct RowDef { const char* name; std::vector<Choice> c; };
const std::vector<RowDef>& rows() {
  static const std::vector<RowDef> R = {
    {"Rivals", {{"As rated", "The racers this course is known for.", 1}, {"Easy", "Weekend skiers in a race suit.", 1}, {"Medium", "Good club racers.", 1}, {"Hard", "A national team.", 1},
                {"Superhard", "They fight for every hundredth.", 1}, {"World Cup", "The best in the world. One mistake costs you the win.", 1.3}, {"Legend", "They ski the perfect run. You need one too.", 1.6}}},
    {"How many", {{"5", "A small field, lots of room.", 0.7}, {"9", "Nine of them in the start gate next to you.", 0.85}, {"14", "The full field. It gets tight in the first turns.", 1}}},
    {"How they ride", {{"Fair", "They leave you room and go round you.", 1}, {"Tough", "They pass you closely and cover their line when you attack.", 1.1}, {"Ruthless", "They cut you off and ride shoulder to shoulder. Hold your line!", 1.25}}},
    {"Their mistakes", {{"Normal", "Like everybody: now and then one slips or falls.", 1}, {"Few", "They hardly ever lose time.", 1.1}, {"None", "Nobody up there makes a mistake. Don't wait for one.", 1.2}}},
    {"The chase", {{"They wait", "Far in front of you they ease off a little.", 1}, {"No waiting", "Nobody eases off when you fall behind.", 1.15}, {"They hunt you", "Nobody eases off, and if you lead, five of them come after you.", 1.35}}},
    {"Your start", {{"Front", "You start in the first row.", 1}, {"Middle", "Half the field starts in front of you.", 1.06}, {"Last", "Everybody starts in front of you.", 1.15}}},
    {"Snow", {{"Grippy", "Normal piste snow, your edges hold.", 1}, {"Hard", "Hard piste, less grip. Start your turns earlier.", 1.15}, {"Ice", "Bare ice. Your skis slide, so brake long before the gate.", 1.35}}},
    {"Sky", {{"As it is", "The weather you have right now.", 1}, {"Snowfall", "Thick snow in your face.", 1.08}, {"Fog", "You see the next gate late.", 1.15}, {"Night", "Dark, with the lamp on your helmet.", 1.15}}},
    {"Missed gate", {{"+0.5 s", "Half a second on your time.", 1}, {"+2 s", "Two seconds on your time, each time.", 1.1}, {"You're out", "Like in the World Cup: miss one and your race is over.", 1.25}}},
    {"A fall", {{"Carry on", "You go on from the last gate.", 1}, {"You're out", "One fall and your race is over.", 1.3}}},
  };
  return R;
}
const char* PRESETS[4] = {"Normal", "Hard", "Brutal", "Legend"};
} // namespace

double RaceSetup::prize() const {
  double p = 1;
  for (int r = 1; r < ROWS; r++) p *= rows()[size_t(r)].c[size_t(v[r])].prize;
  return std::min(p, 3.0) * rows()[Level].c[size_t(v[Level])].prize;
}

RaceSetup RaceSetup::preset(int i) {
  static const int P[4][ROWS] = {{0, 2, 0, 0, 0, 0, 0, 0, 0, 0}, {4, 2, 1, 1, 1, 1, 0, 0, 0, 0}, {5, 2, 2, 2, 2, 2, 1, 0, 1, 0}, {6, 2, 2, 2, 2, 2, 2, 1, 2, 1}};
  RaceSetup s;
  std::copy(P[std::clamp(i, 0, 3)], P[std::clamp(i, 0, 3)] + ROWS, s.v);
  return s;
}
const char* RaceSetup::presetName(int i) { return PRESETS[std::clamp(i, 0, 3)]; }
int RaceSetup::presetOf() const { for (int i = 0; i < 4; i++) if (*this == preset(i)) return i; return -1; }
std::string RaceSetup::name() const { const int p = presetOf(); return p >= 0 ? PRESETS[p] : "Your own"; }

std::string RaceSetup::inShort() const {
  const RaceSetup n;
  std::vector<std::string> w;
  if (v[Level]) w.push_back(std::string(rows()[Level].c[size_t(v[Level])].name) + " rivals");
  if (v[Rivals] != n.v[Rivals]) w.push_back(std::to_string(rivals()) + (v[Level] ? " of them" : " rivals"));
  if (v[Nerve]) w.push_back(v[Nerve] == 1 ? "tough" : "ruthless");
  if (v[Faults]) w.push_back(v[Faults] == 1 ? "few mistakes" : "no mistakes");
  if (v[Wait]) w.push_back(v[Wait] == 1 ? "nobody waits" : "they hunt you");
  if (v[Grid]) w.push_back(v[Grid] == 1 ? "start in the middle" : "start last");
  if (v[Snow]) w.push_back(v[Snow] == 1 ? "hard snow" : "ice");
  if (v[Sky]) w.push_back(v[Sky] == 1 ? "snowfall" : v[Sky] == 2 ? "fog" : "night");
  if (v[Gate]) w.push_back(v[Gate] == 1 ? "gates cost 2 s" : "no missed gates");
  if (v[Fall]) w.push_back("no falls");
  if (w.empty()) return "Rivals, snow, weather, rules: make it harder";
  std::string t;
  for (size_t i = 0; i < w.size() && i < 4; i++) t += (i ? ", " : "") + w[i];
  if (w.size() > 4) t += " and " + std::to_string(w.size() - 4) + " more";
  return t;
}

std::string RaceSetup::text() const { std::string t; for (int i = 0; i < ROWS; i++) t += (i ? "," : "") + std::to_string(v[i]); return t; }
RaceSetup RaceSetup::fromText(const std::string& s) {
  RaceSetup r;
  std::stringstream ss(s);
  std::string q;
  for (int i = 0; i < ROWS && std::getline(ss, q, ','); i++) if (!q.empty() && q[0] >= '0' && q[0] <= '9') r.v[i] = std::clamp(std::atoi(q.c_str()), 0, int(rows()[size_t(i)].c.size()) - 1);
  return r;
}

bool frameRaceSetup(Ui& ui, const UiNav& nav, const Input& in, RaceSetupView& v, double dt, double now) {
  using namespace kit;
  const float k = unit(ui), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) v.openedAt = now;
  const double age = now - v.openedAt;
  const int n = RaceSetup::ROWS + 1;   // (the ready-made ones on top)
  v.row = std::clamp(v.row, 0, n - 1);
  // ---- layout: the race board; a strip per setting at the left, what it does and the prize on a poster at the right
  const float cw = std::min(W - 96 * k, 1230 * k), x0 = std::round((W - cw) / 2), top = 112 * k, bottom = H - 40 * k - 22 * k;
  const float gap = 6 * k, first = 14 * k, rowH = std::clamp((bottom - top - first - gap * float(n - 1)) / float(n), 34 * k, 54 * k);
  const float lw = std::round(cw * 0.69f), nameW = 168 * k, px = x0 + lw + 40 * k, pw = x0 + cw - px, ph = std::min(bottom - top, 470 * k);
  const float fs = std::min(24 * k, rowH * 0.52f);
  const float actH = 74 * k, actX = px + 20 * k, actW = pw - 40 * k, actY = top + ph - actH - 24 * k;
  auto rowY = [&](int r) { return top + float(r) * (rowH + gap) + (r ? first : 0); };
  const int preset = v.set.presetOf();
  auto words = [&](int r) { std::vector<std::string> w; if (!r) for (const char* p : PRESETS) w.push_back(p); else for (const Choice& c : rows()[size_t(r - 1)].c) w.push_back(c.name); return w; };
  auto chosen = [&](int r) { return r ? v.set.v[r - 1] : preset; };
  // (the words of a strip, each with the same air round it)
  auto places = [&](int r, std::vector<float>& x) {
    const std::vector<std::string> w = words(r);
    float sum = 0;
    for (const auto& q : w) sum += ui.textWidth(q, fs, UiFont::CondBold);
    const float room = lw - nameW - 24 * k, air = std::min(17 * k, (room - sum) / (2 * float(w.size())));
    float at = x0 + nameW;
    x.clear();
    for (const auto& q : w) { x.push_back(at); at += ui.textWidth(q, fs, UiFont::CondBold) + 2 * air; }
    x.push_back(at);
  };

  // ---- input
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  auto inRect = [&](float rx, float ry, float rw, float rh) { return mouseOk && nav.mouse.x >= rx && nav.mouse.x <= rx + rw && nav.mouse.y >= ry && nav.mouse.y <= ry + rh; };
  int hoverRow = -1, hoverWord = -1;
  for (int r = 0; r < n; r++) if (inRect(x0 - 14 * k, rowY(r), lw + 14 * k, rowH)) {
    hoverRow = r;
    std::vector<float> x;
    places(r, x);
    for (size_t q = 0; q + 1 < x.size(); q++) if (nav.mouse.x >= x[q] && nav.mouse.x <= x[q + 1]) hoverWord = int(q);
  }
  const bool hoverDone = inRect(actX, actY, actW, actH);
  bool close = false;
  auto pick = [&](int r, int q) {
    const RaceSetup was = v.set;
    if (!r) v.set = RaceSetup::preset(q); else v.set.v[r - 1] = std::clamp(q, 0, int(rows()[size_t(r - 1)].c.size()) - 1);
    if (!(was == v.set)) { v.changedAt = now; if (v.changed) v.changed(v.set); }
  };
  v.frames++;
  if (v.frames > 1) {
    const int count = int(words(v.row).size()), at = chosen(v.row);
    if (nav.cancel || nav.menu || nav.confirm) close = true;
    else if (nav.up) v.row = (v.row + n - 1) % n;
    else if (nav.down) v.row = (v.row + 1) % n;
    else if (nav.left) pick(v.row, at < 0 ? 0 : std::max(0, at - 1));
    else if (nav.right) pick(v.row, at < 0 ? count - 1 : std::min(count - 1, at + 1));
    if (nav.mouseMoved && hoverRow >= 0) v.row = hoverRow;
    if (nav.click && mouseOk) { if (hoverWord >= 0) pick(hoverRow, hoverWord); else if (hoverDone) close = true; }
  }
  if (close) { if (v.closed) v.closed(); return false; }
  if (int(v.lift.size()) != n) { v.lift.assign(size_t(n), 0.f); v.lift[size_t(v.row)] = 1; }
  for (int r = 0; r < n; r++) follow(v.lift[size_t(r)], r == v.row ? 1.f : 0.f, dt, 14);

  // ---- draw
  const float in0 = settle(age, 0.22);
  ui.pushAlpha(float(std::clamp(age / 0.12, 0.0, 1.0)));
  wall(ui, 0, 0, W, H, k, 1);
  ui.gradientGrid(0, 26 * k, W, 60 * k, 1, 2, [](float, float fy) { return vec4(0.05f, 0.03f, 0.01f, 0.34f * (1 - fy) * (1 - fy)); });
  beam(ui, 0, 0, W, 26 * k);
  beam(ui, 0, 0, 26 * k, H); beam(ui, W - 26 * k, 0, 26 * k, H);
  const float bw = banner(ui, x0, 38 * k, 58 * k, 46 * k, "Race settings", blue);
  ui.textLH(x0 + bw + 22 * k, 38 * k, 58 * k, 26 * k, UiFont::CondBold, ink, "For races you ride alone. Harder pays more.");
  for (int r = 0; r < n; r++) {
    const float f = v.lift[size_t(r)], y = rowY(r), x = x0 - 14 * k * f - (1 - in0) * 30 * k, w = lw + 14 * k * f;
    sheet(ui, x, y, w, rowH, k, r ? mix(paper, white, f) : mix(paper, white, 0.5f + 0.5f * f), 0.6f + 0.5f * f);
    ui.textLH(x0 + 18 * k, y, rowH, fs, r ? UiFont::CondBold : UiFont::CondItalic, mix(ink, blue, f), r ? rows()[size_t(r - 1)].name : "How hard");
    std::vector<float> px2;
    places(r, px2);
    const std::vector<std::string> wd = words(r);
    const float bh = rowH - 10 * k, by = y + 5 * k, l = bh * uiw::LEAN * 0.5f;
    for (size_t q = 0; q < wd.size(); q++) {
      const float a = px2[q], b = px2[q + 1];
      const bool on = int(q) == chosen(r);
      if (on) ui.polyAA({vec2(a + l, by), vec2(b + l, by), vec2(b - l, by + bh), vec2(a - l, by + bh)}, blue);
      ui.textLH((a + b) / 2, y, rowH, fs, on ? UiFont::CondItalic : UiFont::CondBold, on ? white : hoverRow == r && hoverWord == int(q) ? blue : mix(quiet, ink, 0.35f + 0.65f * f), wd[q], UiAlign::Center);
    }
    if (!r && preset < 0) ui.textLH(x0 + lw - 22 * k, y, rowH, fs, UiFont::CondItalic, blue, "Your own", UiAlign::Right);
  }
  {
    const float s = settle(now - std::max(v.changedAt, v.openedAt), 0.2);
    Tilt t(ui, px + pw / 2, top, 0.8f + (1 - s) * 0.5f);
    sheet(ui, px, top, pw, ph, k, white, 1.6f);
    picture(ui, "pin", px + pw / 2 - 18 * k, top - 14 * k, 36 * k, 36 * k);
    const float tx = px + 26 * k, tw = pw - 52 * k;
    float y = top + 34 * k;
    const bool all = v.row == 0;
    const std::string what = all ? "How hard" : rows()[size_t(v.row - 1)].name;
    const std::string is = all ? v.set.name() : rows()[size_t(v.row - 1)].c[size_t(chosen(v.row))].name;
    ui.textLH(tx, y, 26 * k, 23 * k, UiFont::CondBold, quiet, what); y += 28 * k;
    const float big = is.size() > 11 ? 42 * k : 54 * k;
    ui.textLH(tx, y, 56 * k, big, UiFont::CondHeavy, blue, uiw::ellipsis(ui, is, big, UiFont::CondHeavy, tw)); y += 62 * k;
    static const char* PSAY[4] = {"Race the way it always was.", "Superhard rivals who don't wait for you.", "World Cup racers, no mistakes, ruthless, and you start last on hard snow.", "Perfect rivals, bare ice, snowfall. One missed gate or one fall and you're out."};
    const std::string say = all ? (preset >= 0 ? PSAY[preset] : v.set.inShort() + ".") : rows()[size_t(v.row - 1)].c[size_t(chosen(v.row))].say;
    para(ui, tx, y, tw, 24 * k, 29 * k, UiFont::Cond, ink, say, 5);
    const float fy = actY - 92 * k;
    perforation(ui, px + 12 * k, px + pw - 12 * k, fy, k, alpha(ink, 0.45f));
    if (v.prize) {
      const std::string p = v.prize(v.set);
      const size_t nl = p.find('\n');
      ui.textLH(tx, fy + 10 * k, 24 * k, 21 * k, UiFont::Cond, quiet, p.substr(0, nl));
      if (nl != std::string::npos) ui.textLH(tx, fy + 32 * k, 48 * k, 46 * k, UiFont::CondHeavy, ink, uiw::ellipsis(ui, p.substr(nl + 1), 46 * k, UiFont::CondHeavy, tw));
    }
    action(ui, actX, actY, actW, actH, 36 * k, "Done", prompts::K(in, "confirm"), hoverDone);
  }
  keys(ui, k, {{{"\xE2\x86\x91", "\xE2\x86\x93"}, "Setting"}, {{"\xE2\x86\x90", "\xE2\x86\x92"}, "Change"}, {{prompts::K(in, "cancel")}, "Back"}});
  ui.popAlpha();
  return true;
}

} // namespace sl
