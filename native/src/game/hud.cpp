#include "game/hud.h"
#include "core/prompts.h"
#include "game/racehud.h"
#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl {
using namespace ui_color;

static std::string fmtMoney(int64_t v) {
  std::string s = std::to_string(v < 0 ? -v : v), o;
  for (size_t i = 0; i < s.size(); i++) { if (i && (s.size() - i) % 3 == 0) o += ','; o += s[i]; }
  return (v < 0 ? "-" : "") + o;
}

void Hud::flash(const std::string& text, Flash kind, double now, double ms) {
  if (text.empty()) return;
  if (flashLive_ || text != flashText_ || now > flashUntil_) flashAt_ = now;   // (the same words again: they stay, they don't run in anew)
  flashText_ = text; flashKind_ = kind; flashLive_ = false;
  // (the user: "make all notifications stay longer": at least 5.5 s, the longer ones 2.25x)
  flashUntil_ = now + std::max(5.5, ms * 2.25 / 1000.0);
}
void Hud::status(const std::string& text, Flash kind, double now) {
  if (text.empty()) return;
  const bool there = now < flashUntil_ + 0.2;
  if (there && !flashLive_ && now < flashAt_ + 2.4) return;   // (a message just come: read that first)
  if (!there || !flashLive_) flashAt_ = now;
  flashText_ = text; flashKind_ = kind; flashLive_ = true;
  flashUntil_ = now + 0.55;
}

void Hud::controlsHint(double now, double secs) { hintAt_ = now; hintUntil_ = now + secs; }

namespace {
/// "250 m", "1.4 km": in steps that do not flicker
std::string wayDist(double m) {
  char b[32];
  if (m < 995) std::snprintf(b, sizeof b, "%d m", int(m < 100 ? std::round(m / 5) * 5 : std::round(m / 10) * 10));
  else std::snprintf(b, sizeof b, "%.1f km", m / 1000);
  return b;
}
/// a cabin on its rope (the guide: ride this lift)
void liftSign(Ui& ui, float cx, float cy, float s, const vec4& c, const vec4& ground) {
  ui.capsule(vec2(cx - s * 0.46f, cy - s * 0.3f), vec2(cx + s * 0.46f, cy - s * 0.46f), s * 0.08f, c, false);
  ui.rect(cx - s * 0.04f, cy - s * 0.38f, s * 0.08f, s * 0.24f, c);
  ui.rect(cx - s * 0.32f, cy - s * 0.16f, s * 0.64f, s * 0.6f, c);
  ui.rect(cx - s * 0.23f, cy - s * 0.07f, s * 0.2f, s * 0.24f, ground);
  ui.rect(cx + s * 0.03f, cy - s * 0.07f, s * 0.2f, s * 0.24f, ground);
}
/// a flag on its pole (you are there)
void goalSign(Ui& ui, float cx, float cy, float s, const vec4& c) {
  ui.rect(cx - s * 0.3f, cy - s * 0.46f, s * 0.09f, s * 0.92f, c);
  ui.polyAA({vec2(cx - s * 0.21f, cy - s * 0.46f), vec2(cx + s * 0.36f, cy - s * 0.2f), vec2(cx - s * 0.21f, cy + s * 0.06f)}, c);
}
} // namespace

// Every length is in x s: the HUD's unit (it grows with the window, uiw::hudU) times SETTINGS - HUD size.
// the car from above, nose up: where it was hit, yellow for a dent to red for a crushed corner, and how much of it is gone.
// It comes up for a few seconds after a blow and stands there while the car does. (Dec 31 2026, the user: "the knock car
// damage text looks very bad": until then every knock wrote its line across the middle of the picture)
void Hud::drawDamage(Ui& ui, const HudFrame& f, float rest, float foot, float dt) {
  using namespace uiw;
  const float s = hudU(ui), W = float(ui.width());
  if (f.damage < 1) { damageShown_ = 0; return; }
  const float hit = f.sinceHit < 4.3 ? ease(f.sinceHit / 0.18) * (1 - ease((f.sinceHit - 4) / 0.3)) : 0.f, k = std::max(hit, rest * rest * (3 - 2 * rest));
  // (it counts up to what the blow has cost)
  damageShown_ = damageShown_ > f.damage || k < 0.004f ? float(f.damage) * (k < 0.004f && f.sinceHit < 1 ? 0.f : 1.f) : damageShown_ + (float(f.damage) - damageShown_) * (1 - std::exp(-dt * 7));
  if (k < 0.004f) return;
  const std::string num = std::to_string(int(std::lround(damageShown_)));
  const float h = 74 * s, fs = 42 * s, ps = 22 * s, cl = 58 * s, cw = 27 * s;
  const float nw = ui.textWidth("100", fs, UiFont::CondHeavy) + 2 * s + ui.textWidth("%", ps, UiFont::CondBold), w = 24 * s + nw + 16 * s + cw + 14 * s;
  const float y = foot - 67 * s - 26 * s * rest * rest * (3 - 2 * rest) - h;
  ui.pushTranslate((w + LEAN * h + 12 * s) * (1 - k), 0);
  slab(ui, W - w - 9 * s, y, w + 9 * s, h, live::red, true, false);
  slab(ui, W - w, y, w, h, live::ink, true, false);
  ui.textLH(W - 24 * s, y + 8 * s, h, ps, UiFont::CondBold, live::onInk, "%", UiAlign::Right);
  ui.textLH(W - 24 * s - 2 * s - ui.textWidth("%", ps, UiFont::CondBold), y, h, fs, UiFont::CondHeavy, live::white, num, UiAlign::Right);
  // the body in eight pieces round the cabin (u across, v from the nose down)
  const vec2 C(W - 24 * s - nw - 16 * s - cw / 2, y + h / 2);
  const auto P = [&](float u, float v, float in = 0) { return C + vec2(u * (1 - 0.42f * in) * cw / 2, v * (1 - 0.2f * in) * cl / 2); };
  static const std::vector<vec2> EDGE[8] = {
    {{0.41f, -0.985f}, {0, -1}, {-0.41f, -0.985f}}, {{-0.41f, -0.985f}, {-0.66f, -0.95f}, {-0.86f, -0.84f}, {-0.95f, -0.66f}, {-0.97f, -0.4f}}, {{-0.97f, -0.4f}, {-0.97f, 0.4f}},
    {{-0.97f, 0.4f}, {-0.96f, 0.72f}, {-0.88f, 0.89f}, {-0.7f, 0.97f}, {-0.41f, 0.995f}}, {{-0.41f, 0.995f}, {0, 1}, {0.41f, 0.995f}}, {{0.41f, 0.995f}, {0.7f, 0.97f}, {0.88f, 0.89f}, {0.96f, 0.72f}, {0.97f, 0.4f}},
    {{0.97f, 0.4f}, {0.97f, -0.4f}}, {{0.97f, -0.4f}, {0.95f, -0.66f}, {0.86f, -0.84f}, {0.66f, -0.95f}, {0.41f, -0.985f}}};
  const vec4 whole(0.62f, 0.655f, 0.7f, 1);
  for (int i = 0; i < 8; i++) {
    const float q = f.hurt[size_t(i)];
    vec4 c = whole;
    if (q > 0) c = q < 0.6f ? glm::mix(live::yellow, vec4(0.96f, 0.45f, 0.06f, 1), std::clamp((q - 0.35f) / 0.25f, 0.f, 1.f)) : glm::mix(vec4(0.96f, 0.45f, 0.06f, 1), vec4(0.93f, 0.12f, 0.12f, 1), std::clamp((q - 0.6f) / 0.3f, 0.f, 1.f));
    for (size_t j = 0; j + 1 < EDGE[i].size(); j++) ui.poly({P(EDGE[i][j].x, EDGE[i][j].y), P(EDGE[i][j + 1].x, EDGE[i][j + 1].y), P(EDGE[i][j + 1].x, EDGE[i][j + 1].y, 1), P(EDGE[i][j].x, EDGE[i][j].y, 1)}, c);
  }
  for (const auto& e : EDGE) ui.line(P(e[0].x, e[0].y, 1.15f), P(e[0].x * 1.06f, e[0].y * 1.03f), 1.5f * s, live::ink);
  // the cabin: its roof between the windscreen and the rear window
  ui.polyAA({P(-0.44f, -0.2f), P(0.44f, -0.2f), P(0.42f, 0.42f), P(-0.42f, 0.42f)}, whole);
  ui.popTransform();
}

void Hud::draw(Ui& ui, const HudFrame& f, Save& save, const Input& in, double now) {
  using namespace uiw;
  const float W = float(ui.width()), H = float(ui.height()), d = ui.dpr();
  setHudSize(float(std::clamp(save.setting("hudScale", 1), 0.5, 2.0)));
  const float s = liveU(ui), foot = H - 46 * s;
  bool showInfo = save.settingOn("showInfo"), showMoney = save.settingOn("showMoney"), showSpeedo = save.settingOn("showSpeedo");
  const bool aside = f.inRace || f.onlyFlash;
  if (aside) showInfo = showMoney = showSpeedo = false;
  const float dt = float(last_ < 0 ? 0.0 : std::clamp(now - last_, 0.0, 0.1));
  last_ = now;
  // on the piste: what does not matter now slides out once you are under way, and is back as you stop
  moving_ = f.skiing && f.speed > 3 ? moving_ + dt : 0;
  const float calm = moving_ > 1.5 ? 1.f : 0.f;
  quiet_ += (calm - quiet_) * (1 - std::exp(-dt * (calm > quiet_ ? 5.f : 9.f)));
  if (f.location != place_) { place_ = f.location; placeAt_ = now; }
  if (f.objective != obj_) { obj_ = f.objective; objAt_ = now; }
  auto within = [&](double at, double secs) { return float(std::clamp(std::min((now - at) / 0.2, (secs - (now - at)) / 0.2), 0.0, 1.0)); };
  const float rest = 1 - quiet_;
  Ui::Tabular tab(ui);
  // a bar that runs in from the left edge as k goes 0..1 (w: how far it has to go)
  auto from = [&](float w, float k) { const float e = k * k * (3 - 2 * k); ui.pushTranslate(-(w + LEAN * 60 * s) * (1 - e), 0); };

  // ---- top left: the piste marker with where you are, clock and weather, what there is to do
  float under = 24 * s;   // (where the next plate below them goes)
  if (showInfo) {
    char clk[32];
    int hh = int(f.hour) % 24, mm = int((f.hour - std::floor(f.hour)) * 60);
    if (save.settingOn("clock12")) std::snprintf(clk, sizeof clk, "%d:%02d %s", hh % 12 ? hh % 12 : 12, mm, hh < 12 ? "AM" : "PM");
    else std::snprintf(clk, sizeof clk, "%02d:%02d", hh, mm);
    float y = 24 * s;
    const bool run = f.runDiff >= 0 && f.runNumber > 0;
    const float name = std::max(rest, within(placeAt_, 4.5)), h = 38 * s, fs = 27 * s, x0 = 24 * s, no = 27 * s;
    const std::string place = ellipsis(ui, f.location, fs, UiFont::CondHeavy, W * 0.24f), num = run ? std::to_string(f.runNumber) : "";
    const float lead = run ? x0 + ui.textWidth(num, no, UiFont::CondBold) + 10 * s : 13 * s;
    if (name > 0.004f && !place.empty()) {
      const float tw = ui.textWidth(place, fs, UiFont::CondHeavy), w = LEAN * h + tw + 24 * s;
      from(lead + w, name);
      strap(ui, 0, y, h, {{lead, run ? runColor(f.runDiff) : live::red}, {w, live::white}});
      if (run) ui.textLH(x0, y, h, no, UiFont::CondBold, white, num);
      ui.textLH(lead + LEAN * h * 0.5f + 11 * s, y, h, fs, UiFont::CondHeavy, live::ink, place);
      ui.popTransform();
    }
    y += h;
    if (rest > 0.004f) {
      const float h2 = 26 * s, f2 = 18 * s, cw = ui.textWidth(clk, f2, UiFont::CondBold), ww = ui.textWidth(f.weather, f2, UiFont::Cond), w = x0 + cw + 11 * s + ww + 14 * s;
      const bool fc = save.settingOn("showForecast") && !f.forecast.empty();
      const std::string next = fc ? ellipsis(ui, f.forecast, 16 * s, UiFont::Cond, W * 0.24f) : "";
      const float w3 = fc ? x0 + ui.textWidth(next, 16 * s, UiFont::Cond) + 12 * s : 0;
      from(std::max(w, w3), rest);
      slab(ui, 0, y, w, h2, live::ink, false, true);
      ui.textLH(x0, y, h2, f2, UiFont::CondBold, white, clk);
      ui.textLH(x0 + cw + 11 * s, y, h2, f2, UiFont::Cond, live::onInk, f.weather);
      if (fc) { slab(ui, 0, y + h2, w3, 23 * s, live::ink2, false, true); ui.textLH(x0, y + h2, 23 * s, 16 * s, UiFont::Cond, live::onInk, next); }
      ui.popTransform();
      y += h2 + (fc ? 23 * s : 0);
    }
    const float show = std::max(rest, within(objAt_, 9)) * within(objAt_, 1e9);
    if (!f.objective.empty() && show > 0.004f) {
      // (a board, not a bar: it is read)
      const float f2 = 20 * s, lh = 24 * s;
      const std::vector<std::string> ls = wrap(ui, f.objective, f2, UiFont::Cond, std::min(280 * s, W * 0.25f));
      float tw = 0;
      for (const auto& l : ls) tw = std::max(tw, ui.textWidth(l, f2, UiFont::Cond));
      const float hb = lh * float(ls.size()) + 16 * s, w = x0 + tw + 18 * s;
      y += 12 * s;
      from(w, show);
      slab(ui, 0, y, w, hb, live::white, false, true);
      slab(ui, 0, y, 13 * s, hb, live::yellow, false, false);
      float ty = y + 8 * s;
      for (const auto& l : ls) { ui.textLH(x0, ty, lh, f2, UiFont::Cond, live::ink, l); ty += lh; }
      ui.popTransform();
      y += hb;
    }
    under = y + 10 * s;
  }
  // ---- and below them, small, what a key of its own does here (Dec 31 2026, the user on the way back to the piste: "put it in a
  // better location, it's kind of big, and make sure it doesn't overlap": it was the big plate in the middle of the picture)
  const bool corner = !f.corner.empty() && !aside && !f.hidePrompt;
  cornerK_ += ((corner ? 1.f : 0.f) - cornerK_) * (1 - std::exp(-dt * (corner ? 12.f : 20.f)));
  if (corner) { corner_ = f.corner; cornerKey_ = f.cornerKey; }
  if (aside || f.hidePrompt) cornerK_ = 0;
  if (cornerK_ > 0.01f && !corner_.empty()) {
    const float h = 28 * s, fs = 18 * s, ks = 20 * s, x0 = 24 * s, kw = keyWidth(ui, ks, cornerKey_), w = x0 + kw + 9 * s + ui.textWidth(corner_, fs, UiFont::CondBold) + 16 * s;
    from(w, cornerK_);
    slab(ui, 0, under, w, h, live::white, false, true);
    slab(ui, 0, under, 13 * s, h, live::red, false, false);
    key(ui, x0, std::round(under + (h - ks) / 2), ks, cornerKey_, 1, true);
    ui.textLH(x0 + kw + 9 * s, under, h, fs, UiFont::CondBold, live::ink, corner_);
    ui.popTransform();
  }

  // ---- top centre: the way sign, its point to the side the way turns to
  const bool guided = f.waypoint && !aside && f.nav.step != NavGuide::Step::None;
  navK_ += ((guided ? 1.f : 0.f) - navK_) * (1 - std::exp(-dt * 12));
  if (guided) {
    using Step = NavGuide::Step;
    const NavGuide::State& n = f.nav;
    const bool arrive = n.step == Step::Arrive, round = n.step == Step::Round, near = n.step == Step::Turn && n.dist < 14, lift = n.step == Step::Lift;
    const std::string big = arrive ? wayDist(f.wpDist) : round ? "Turn round" : near ? "Now" : wayDist(n.dist);
    const float h = 50 * s, sq = 52 * s, bs = 33 * s, os = 23 * s;
    const bool run = !arrive && !round && f.ontoDiff >= 0;
    const std::string onto = ellipsis(ui, arrive ? f.wpLabel : round ? n.here : n.onto, os, UiFont::CondBold, std::min(270 * s, W * 0.2f));
    const float bw = ui.textWidth(big, bs, UiFont::CondHeavy), ow = ui.textWidth(onto, os, UiFont::CondBold) + (run ? 30 * s : 0);
    const float want = sq + 14 * s + bw + (ow > 0 ? 14 * s + ow : 0) + 18 * s;
    if (navW_ < 1 || navK_ < 0.3f) navW_ = want;
    navW_ += (want - navW_) * (1 - std::exp(-dt * 14));
    const float w = std::round(navW_), x = std::round(W / 2 - w / 2), y = -(h + 26 * s) * (1 - navK_);
    const int side = n.step == Step::Turn && std::fabs(n.turn) > 0.35 ? (n.turn < 0 ? -1 : 1) : 0;
    const vec4 col = arrive ? live::red : lift ? live::ink : f.driving ? live::blue : run ? runColor(f.ontoDiff) : live::blue;
    const float ax = side > 0 ? x + w - sq : x, tx = side > 0 ? x : x + sq;
    ui.rect(tx, y, w - sq, h, live::white);
    if (side == 0) ui.rect(ax, y, sq, h, col); else wayBoard(ui, side < 0 ? ax - h * 0.3f : ax, y, sq + h * 0.3f, h, col, side);
    const float cx = ax + sq / 2, cy = y + h / 2;
    if (lift) liftSign(ui, cx, cy, 34 * s, white, col);
    else if (arrive) goalSign(ui, cx, cy, 32 * s, white);
    else turnArrow(ui, cx, cy, 38 * s, n.step == Step::Turn ? float(n.turn) : round ? 3.14159f : 0.f, white);
    ui.pushClip(tx, y, w - sq, h);
    float px = tx + 14 * s;
    ui.textLH(px, y, h, bs, UiFont::CondHeavy, near ? live::red : live::ink, big);
    px += bw + 14 * s;
    if (run) { runSign(ui, px + 11 * s, cy, 12 * s, f.ontoDiff, f.ontoNumber > 0 ? std::to_string(f.ontoNumber) : ""); px += 30 * s; }
    ui.textLH(px, y + 1 * s, h, os, UiFont::CondBold, live::ink, onto);
    ui.popClip();
    if (!arrive) {   // (where it leads in the end, and how far that is)
      const float h2 = 25 * s, f2 = 18 * s;
      const std::string left = wayDist(n.left), goal = ellipsis(ui, f.wpLabel, f2, UiFont::Cond, std::min(240 * s, W * 0.2f));
      const float gw = ui.textWidth(goal, f2, UiFont::Cond), lw = ui.textWidth(left, f2, UiFont::CondBold), w2 = gw + 12 * s + lw + 30 * s, x2 = std::round(W / 2 - w2 / 2);
      ui.rect(x2, y + h, w2, h2, live::ink);
      ui.textLH(x2 + 15 * s, y + h, h2, f2, UiFont::Cond, white, goal);
      ui.textLH(x2 + w2 - 15 * s, y + h, h2, f2, UiFont::CondBold, live::onInk, left, UiAlign::Right);
    }
  }
  // ---- or the compass: a tape along the top edge, the mark on it (at its end when it is behind you), name and distance
  if (f.waypoint && !aside && !guided) {
    const float e = 1 - navK_, cw = std::min(380 * s, W * 0.42f), x0 = std::round(W / 2 - cw / 2), h = 27 * s, y0 = -(h + 30 * s) * (1 - e), span = 2.2f;   // (span: rad across the tape)
    ui.rect(x0, y0, cw, h, live::ink);
    auto at = [&](double rel) { return W / 2 + float(rel) / span * cw; };
    static const char* N8[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    for (int i = 0; i < 24; i++) {
      const double rel = std::remainder(i * 3.14159265 / 12 - f.heading, 2 * 3.14159265);
      const float px = at(rel);
      if (px < x0 + 9 * s || px > x0 + cw - 9 * s) continue;
      if (i % 3 == 0) ui.textLH(px, y0, h, (i % 6 == 0 ? 20 : 15) * s, UiFont::CondBold, i % 6 == 0 ? white : live::onInk, N8[i / 3], UiAlign::Center);
      else ui.rect(std::floor(px), y0 + h - 9 * s, std::max(1.f, std::round(1.4f * s)), 9 * s, live::onWhite);
    }
    const float lim = span * 0.5f - 0.08f, rel = std::clamp(float(f.wpAngle), -lim, lim), mx = at(rel), r = 8 * s;
    const bool off = std::fabs(float(f.wpAngle)) > lim;
    const std::string dd = wayDist(f.wpDist), lab = ellipsis(ui, f.wpLabel, 20 * s, UiFont::CondBold, W * 0.26f);
    const float dw = ui.textWidth(dd, 20 * s, UiFont::CondHeavy), lw = lab.empty() ? 0 : ui.textWidth(lab, 20 * s, UiFont::CondBold) + 10 * s, tw = dw + lw + 28 * s, h2 = 30 * s;
    // (the name hangs under the mark, kept on the tape)
    const float tx = std::round(std::clamp(mx - tw / 2, x0, std::max(x0, x0 + cw - tw))), ty = y0 + h;
    ui.rect(tx, ty, tw, h2, live::white);
    if (off) { const float g = rel < 0 ? -1.f : 1.f; ui.polyAA({vec2(mx + g * 8 * s, y0 + h / 2), vec2(mx - g * 4 * s, y0 + h / 2 - 9 * s), vec2(mx - g * 4 * s, y0 + h / 2 + 9 * s)}, live::red); }
    else ui.polyAA({vec2(mx - r, y0), vec2(mx + r, y0), vec2(mx + r, y0 + h - r), vec2(mx, y0 + h), vec2(mx - r, y0 + h - r)}, live::red);
    ui.textLH(tx + 14 * s, ty, h2, 20 * s, UiFont::CondBold, live::ink, lab);
    ui.textLH(tx + tw - 14 * s, ty, h2, 20 * s, UiFont::CondHeavy, live::red, dd, UiAlign::Right);
  }

  // ---- the messages: a bar under the sign, led by the message's colour; it runs out from there; long ones wrap
  if (!f.cinema && now < flashUntil_ + 0.2 && !flashText_.empty()) {
    const float k = ease((now - flashAt_) / 0.18) * float(std::clamp((flashUntil_ + 0.2 - now) / 0.2, 0.0, 1.0));
    std::string fsz = save.settingStr("flashSize", "m");
    const float q = hudU(ui) * (fsz == "s" ? 0.85f : fsz == "l" ? 1.2f : 1.f), fs = 21 * q, lh = 26 * q;
    std::vector<std::string> ls = wrap(ui, flashText_, fs, UiFont::Cond, std::min(W * 0.6f, 620 * q));
    float tw = 0;
    for (auto& l : ls) tw = std::max(tw, keyedWidth(ui, l, fs, UiFont::Cond));
    const float h = 10 * q + lh * float(ls.size()), lead = 12 * q, wantW = lead + LEAN * h + tw + 26 * q;
    flashW_ = now - flashAt_ < 0.05 || flashW_ <= 0 ? wantW : flashW_ + (wantW - flashW_) * float(1 - std::exp(-dt * 16));
    const float w = std::max(flashW_, wantW - 14 * q), x = W / 2 - (w + LEAN * h) / 2;
    // (clear of what is above it: a sign, the compass, a race's gate; it glides when that comes or goes)
    const float top = f.inRace ? 58 * s : guided ? 88 * s : f.waypoint && !aside ? 70 * s : 24 * s;
    if (flashY_ < 0 || now - flashAt_ < 0.05) flashY_ = top;
    flashY_ += (top - flashY_) * (1 - std::exp(-dt * 12));
    const float y = std::round(flashY_), shown = std::max(lead, w * k);
    const vec4 col = flashKind_ == Flash::Bad ? live::red : flashKind_ == Flash::Gold ? live::yellow : live::green;
    ui.pushAlpha(std::min(1.f, k * 4));
    strap(ui, x, y, h, {{lead, col}, {shown - lead, live::ink}}, true, true);
    ui.pushClip(x, y, shown + LEAN * h * 0.5f, h);
    float yy = y + 5 * q;
    for (auto& l : ls) { keyedLH(ui, x + lead + LEAN * h + 10 * q, yy, lh, fs, UiFont::Cond, white, l); yy += lh; }
    ui.popClip();
    ui.popAlpha();
  }

  // ---- the trick just landed
  if (!f.onlyFlash && !f.cinema) wipeName(ui, W / 2, 205 * s, 62 * s, trick_, now - trickAt_, 1.9, W * 0.62f);

  // ---- bottom left: money, a change sliding out beside it
  const double since = save.clock - save.lastDeltaAt;
  const bool changed = save.lastDelta != 0 && since >= 0;
  const float money = std::max(rest, changed ? float(std::clamp(std::min(since / 0.2, (4.0 - since) / 0.2), 0.0, 1.0)) : 0.f);
  if (showMoney && money > 0.004f) {
    const std::string v = (save.money < 0 ? "\xE2\x88\x92$" : "$") + fmtMoney(save.money < 0 ? -save.money : save.money);
    const float h = 40 * s, y = foot - h, fs = 32 * s, x0 = 24 * s, vw = ui.textWidth(v, fs, UiFont::CondItalic), w = x0 + vw + 16 * s;
    const float k = changed ? ease(since / 0.2) * (1 - ease((since - 2.8) / 0.2)) : 0.f;
    const std::string dl = (save.lastDelta > 0 ? "+$" : "\xE2\x88\x92$") + fmtMoney(save.lastDelta > 0 ? save.lastDelta : -save.lastDelta);
    const float dw = k > 0.004f ? (LEAN * h + ui.textWidth(dl, 24 * s, UiFont::CondItalic) + 18 * s) * k : 0;
    from(w + dw, money);
    strap(ui, 0, y, h, {{w, live::ink}, {dw, save.lastDelta > 0 ? live::green : live::red}});
    ui.textLH(x0, y, h, fs, UiFont::CondItalic, white, v);
    if (dw > 1) {
      ui.pushClip(w, y, dw + LEAN * h * 0.5f, h);
      ui.textLH(w + LEAN * h * 0.5f + 9 * s, y, h, 24 * s, UiFont::CondItalic, white, dl);
      ui.popClip();
    }
    ui.popTransform();
  }

  // ---- the controls board (hud.js controlsHint): bottom left, once per save
  if (save.tutorial && hintAt_ < 0 && !hintSeen_) controlsHint(now);
  if (hintAt_ >= 0 && now - hintAt_ > 3 && f.speed > 2) hintUntil_ = std::min(hintUntil_, now + 0.25);
  if (hintAt_ >= 0 && now - hintAt_ > 6 && save.tutorial) { save.tutorial = false; save.markDirty(); }
  if (hintAt_ >= 0 && now < hintUntil_ && !f.hideHint && !aside) {
    hintSeen_ = true;
    const float k = std::min(ease((now - hintAt_ - 0.8) / 0.25), float(std::clamp((hintUntil_ - now) / 0.25, 0.0, 1.0)));
    const bool pad = in.usingGamepad();
    const platform::PadFamily fam = in.padFamily();
    auto L = [&](Action ac) { return prompts::bindLabel(in, ac, pad, fam); };
    const std::vector<std::string> steer = pad ? std::vector<std::string>{"L STICK"} : std::vector<std::string>{L(Action::Left), L(Action::Right)};
    const std::vector<std::string> fwd = pad ? std::vector<std::string>{"L STICK"} : std::vector<std::string>{L(Action::Forward), L(Action::Back)};
    struct Row { std::vector<std::string> keys; std::string what; };
    const std::vector<Row> rows = {{steer, "Steer"}, {fwd, "Go and tuck, or brake"}, {{L(Action::Jump)}, "Hold, then let go to jump"},
                                   {steer, "Spin in the air"}, {fwd, "Flip in the air"}, {{L(Action::Sprint)}, "Grab in the air"},
                                   {{L(Action::Map)}, "Trail map"}, {{L(Action::Pause)}, "Pause, all controls"}};
    const float kh = 23 * s, rh = 29 * s, fs = 19 * s, x0 = 24 * s, hh = 34 * s;
    auto keysW = [&](const std::vector<std::string>& ks) { float w = 0; for (const auto& kk : ks) w += keyWidth(ui, kh, kk) + 3 * s; return w; };
    float c1 = 0, c2 = 0;
    for (const auto& r : rows) { c1 = std::max(c1, keysW(r.keys)); c2 = std::max(c2, ui.textWidth(r.what, fs, UiFont::Cond)); }
    const float h = 8 * s + rh * float(rows.size()) + 8 * s, w = x0 + c1 + 13 * s + c2 + 20 * s, y = foot - 40 * s - 16 * s - h;
    from(w + LEAN * (h + hh), k);
    slab(ui, 0, y, w, h, live::white, false, true);
    strap(ui, 0, y - hh, hh, {{13 * s + LEAN * h, live::red}, {w - 13 * s, live::ink}});
    ui.textLH(13 * s + LEAN * (h + hh) + 10 * s, y - hh, hh, 23 * s, UiFont::CondHeavy, white, pad ? "Controller" : "Keyboard");
    float yy = y + 8 * s;
    for (const auto& r : rows) {
      float kx = x0;
      for (const auto& kk : r.keys) kx += key(ui, kx, yy + (rh - kh) / 2, kh, kk, 1, true) + 3 * s;
      ui.textLH(x0 + c1 + 13 * s, yy, rh, fs, UiFont::Cond, live::ink, r.what);
      yy += rh;
    }
    ui.popTransform();
  }

  // ---- bottom right: the speed; what you are on over it while you stand; what the car has taken
  if (showSpeedo && f.speedo) {
    drawDamage(ui, f, rest, foot, float(dt));
    drawSpeedBar(ui, f.speed, save.settingStr("speedUnit", "kmh") == "mph", f.gear, f.limit);
    const float h = 26 * s, fs = 18 * s, y = foot - 67 * s - h;
    if (!f.skiName.empty() && rest > 0.004f) {
      const std::string nm = ellipsis(ui, f.skiName, fs, UiFont::Cond, W * 0.24f);
      const float w = ui.textWidth(nm, fs, UiFont::Cond) + 38 * s, e = rest * rest * (3 - 2 * rest);
      ui.pushTranslate((w + LEAN * h) * (1 - e), 0);
      slab(ui, W - w, y, w, h, live::ink2, true, false);
      ui.textLH(W - 24 * s, y, h, fs, UiFont::Cond, white, nm, UiAlign::Right);
      ui.popTransform();
    }
  }

  // ---- bottom centre: the ride hint, and the prompt over it, its key on white
  const bool hint = !f.rideHint.empty() && !aside;
  if (hint) {
    const float fs = 20 * s, h = 32 * s;
    const std::string t = ellipsis(ui, f.rideHint, fs, UiFont::Cond, W * 0.62f);
    const float w = keyedWidth(ui, t, fs, UiFont::Cond) + 34 * s + LEAN * h, x = W / 2 - (w + LEAN * h) / 2;
    slab(ui, x, foot - h, w, h, live::ink);
    keyedLH(ui, W / 2, foot - h, h, fs, UiFont::Cond, white, t, false, UiAlign::Center);
  }
  const bool prompting = !f.prompt.empty() && !aside && !f.hidePrompt;
  promptK_ += ((prompting ? 1.f : 0.f) - promptK_) * (1 - std::exp(-dt * (prompting ? 18.f : 24.f)));
  if (prompting) { prompt_ = f.prompt; promptKey_ = f.promptKey; }
  if (aside || f.hidePrompt) promptK_ = 0;
  setFootTaken((promptK_ > 0.02f && !prompt_.empty() ? 50 * s : 0) + (hint ? 40 * s : 0));
  if (promptK_ > 0.02f && !prompt_.empty()) {
    const float h = 42 * s, fs = 24 * s, ks = 30 * s;
    const std::string t = ellipsis(ui, prompt_, fs, UiFont::CondBold, W * 0.46f);
    const float tw = keyedWidth(ui, t, fs, UiFont::CondBold), kw = promptKey_.empty() ? 0 : keyWidth(ui, ks, promptKey_) + 14 * s;
    const float w = kw + LEAN * h + tw + 28 * s, x = W / 2 - (w + LEAN * h) / 2, y = foot - h - (hint ? 40 * s : 0) + 10 * s * (1 - promptK_);
    ui.pushAlpha(promptK_);
    if (kw > 0) strap(ui, x, y, h, {{kw, live::white}, {w - kw, live::ink}}, true, true); else slab(ui, x, y, w, h, live::ink);
    if (kw > 0) key(ui, x + LEAN * h / 2 + (kw - keyWidth(ui, ks, promptKey_)) / 2, y + (h - ks) / 2, ks, promptKey_);
    keyedLH(ui, x + kw + LEAN * h * 0.5f + (kw > 0 ? 13 : 20) * s, y, h, fs, UiFont::CondBold, white, t);
    ui.popAlpha();
  }

  // ---- #fps-counter: in the corner
  if (save.settingOn("showFps")) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f fps", f.fps);
    const float fs = 15 * d, w = ui.textWidth("188 fps", fs, UiFont::CondBold) + 14 * d, h = 20 * d;
    ui.rect(W - w, 0, w, h, live::ink);
    ui.textLH(W - 7 * d, 0, h, fs, UiFont::CondBold, white, b, UiAlign::Right);
  }
}

} // namespace sl
