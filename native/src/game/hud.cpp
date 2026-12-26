#include "game/hud.h"
#include "core/prompts.h"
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
  flashText_ = text; flashKind_ = kind; flashAt_ = now;
  // (the user: "make all notifications stay longer": at least 5.5 s, the longer ones 2.25x)
  flashUntil_ = now + std::max(5.5, ms * 2.25 / 1000.0);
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
void liftSign(Ui& ui, float cx, float cy, float s, const vec4& c) {
  ui.capsule(vec2(cx - s * 0.44f, cy - s * 0.26f), vec2(cx + s * 0.44f, cy - s * 0.42f), s * 0.07f, c);
  ui.capsule(vec2(cx, cy - s * 0.34f), vec2(cx, cy - s * 0.1f), s * 0.07f, c);
  ui.roundRectStroke(cx - s * 0.3f, cy - s * 0.1f, s * 0.6f, s * 0.5f, s * 0.12f, s * 0.085f, c);
  ui.rect(cx - s * 0.3f, cy + s * 0.1f, s * 0.6f, s * 0.07f, c);
  ui.rect(cx - s * 0.035f, cy - s * 0.1f, s * 0.07f, s * 0.24f, c);
}
} // namespace

// Every length is in x s: the HUD's unit (it grows with the window, uiw::hudU) times SETTINGS - HUD size.
void Hud::draw(Ui& ui, const HudFrame& f, Save& save, const Input& in, double now) {
  using namespace uiw;
  float W = float(ui.width()), H = float(ui.height());
  const float d = ui.dpr();
  const float s = float(std::clamp(save.setting("hudScale", 1), 0.5, 2.0)) * hudU(ui);
  bool showInfo = save.settingOn("showInfo"), showMoney = save.settingOn("showMoney"), showSpeedo = save.settingOn("showSpeedo");
  const bool aside = f.inRace || f.onlyFlash;
  if (aside) showInfo = showMoney = showSpeedo = false;
  const vec4 dim = tone::dim, faint = tone::faint, accent = tone::accent, sun = tone::amber;
  const float dt = float(last_ < 0 ? 0.0 : std::clamp(now - last_, 0.0, 0.1));
  last_ = now;
  // on the piste: what does not matter now fades out once you are under way, and is back as you stop
  moving_ = f.skiing && f.speed > 3 ? moving_ + dt : 0;
  const float calm = moving_ > 1.5 ? 1.f : 0.f;
  quiet_ += (calm - quiet_) * (1 - std::exp(-dt * (calm > quiet_ ? 3.f : 7.f)));
  if (f.location != place_) { place_ = f.location; placeAt_ = now; }
  if (f.objective != obj_) { obj_ = f.objective; objAt_ = now; }
  auto within = [&](double at, double secs) { return float(std::clamp(std::min((now - at) / 0.35, (secs - (now - at)) / 0.6), 0.0, 1.0)); };
  const float rest = 1 - quiet_;

  // ---- top left: where you are, clock and weather (no box), the objective on its glass card
  if (showInfo) {
    char clk[32];
    int hh = int(f.hour) % 24, mm = int((f.hour - std::floor(f.hour)) * 60);
    if (save.settingOn("clock12")) std::snprintf(clk, sizeof clk, "%d:%02d %s", hh % 12 ? hh % 12 : 12, mm, hh < 12 ? "AM" : "PM");
    else std::snprintf(clk, sizeof clk, "%02d:%02d", hh, mm);
    const float x = 28 * s, name = std::max(rest, within(placeAt_, 4.5));
    float y = 22 * s;
    if (name > 0.01f) inkLH(ui, x, y, 27 * s, 25 * s, UiFont::CondSemiItalic, a(white, name), ellipsis(ui, f.location, 25 * s, UiFont::CondSemiItalic, W * 0.24f, 0.015f), UiAlign::Left, 0.015f);
    y += 28 * s;
    if (rest > 0.01f) {
      const float cx = x + inkLH(ui, x, y, 17 * s, 13 * s, UiFont::BodyBold, a(white, rest), clk);
      inkLH(ui, cx + 9 * s, y, 17 * s, 13 * s, UiFont::BodySemi, a(dim, rest), f.weather);
    }
    y += 18 * s;
    if (save.settingOn("showForecast") && !f.forecast.empty()) { if (rest > 0.01f) inkLH(ui, x, y, 15 * s, 11 * s, UiFont::BodyMed, a(dim, rest), f.forecast); y += 15 * s; }
    const float show = std::max(rest, within(objAt_, 9));
    if (!f.objective.empty() && show > 0.01f) {
      const float e = ease((now - objAt_) / 0.5), fs = 13.5f * s, lh = fs * 1.38f;
      std::vector<std::string> ls = wrap(ui, f.objective, fs, UiFont::BodySemi, std::min(270 * s, W * 0.24f));
      float tw = ui.textWidth("OBJECTIVE", 10 * s, UiFont::BodyHeavy, 0.16f);
      for (auto& l : ls) tw = std::max(tw, ui.textWidth(l, fs, UiFont::BodySemi));
      const float w = 16 * s + tw + 18 * s, h = 10 * s + 13 * s + 3 * s + lh * float(ls.size()) + 11 * s, ox = 22 * s - 26 * s * (1 - e);
      y += 10 * s;
      ui.pushAlpha(e * show);
      glass(ui, ox, y, w, h, 9 * s, s);
      ui.roundRect(ox + 6 * s, y + 11 * s, 3 * s, h - 22 * s, 1.5f * s, accent);
      ui.textLH(ox + 16 * s, y + 10 * s, 13 * s, 10 * s, UiFont::BodyHeavy, accent, "OBJECTIVE", UiAlign::Left, 0.16f);
      float ty = y + 26 * s;
      for (auto& l : ls) { ui.textLH(ox + 16 * s, ty, lh, fs, UiFont::BodySemi, white, l); ty += lh; }
      ui.popAlpha();
    }
  }

  // ---- top centre: the next turn on its glass card
  const bool guided = f.waypoint && !aside && f.nav.step != NavGuide::Step::None;
  navK_ += ((guided ? 1.f : 0.f) - navK_) * (1 - std::exp(-dt * 8));
  if (guided) {
    using Step = NavGuide::Step;
    const NavGuide::State& n = f.nav;
    const bool arrive = n.step == Step::Arrive, near = n.step == Step::Turn && n.dist < 14;
    const std::string big = n.step == Step::Round ? "Turn round" : near ? "Now" : wayDist(n.dist);
    const std::string onto = ellipsis(ui, arrive ? f.wpLabel : n.step == Step::Round ? n.here : n.onto, 13 * s, UiFont::BodySemi, std::min(250 * s, W * 0.2f));
    const std::string left = arrive ? "" : wayDist(n.left), goal = arrive ? "" : ellipsis(ui, f.wpLabel, 11.5f * s, UiFont::BodySemi, std::min(150 * s, W * 0.1f));
    Ui::Tabular tab(ui);
    const float bw = ui.textWidth(big, 20 * s, UiFont::BodyBold), ow = ui.textWidth(onto, 13 * s, UiFont::BodySemi);
    const float lw = ui.textWidth(left, 13 * s, UiFont::BodyBold), gw = ui.textWidth(goal, 11.5f * s, UiFont::BodySemi), rw = std::max(lw, gw);
    const float want = 12 * s + 38 * s + 12 * s + std::max({bw, ow, 92 * s}) + 18 * s + (arrive ? 0 : 1 * s + 16 * s + rw + 18 * s), h = 58 * s;
    if (navW_ < 1 || navK_ < 0.3f) navW_ = want;
    navW_ += (want - navW_) * (1 - std::exp(-dt * 12));
    const float w = navW_, x = W / 2 - w / 2, y = 18 * s - 14 * s * (1 - navK_);
    ui.pushAlpha(navK_);
    glass(ui, x, y, w, h, 12 * s, s);
    const float ax = x + 31 * s, ay = y + h / 2;
    if (n.step == Step::Lift) liftSign(ui, ax, ay, 38 * s, white);
    else if (arrive) { const float r = 9 * s; ui.polyAA({vec2(ax, ay - r), vec2(ax + r, ay), vec2(ax, ay + r), vec2(ax - r, ay)}, accent); }
    else turnArrow(ui, ax, ay, 40 * s, n.step == Step::Turn ? float(n.turn) : n.step == Step::Round ? 3.14159f : 0.f, white);
    ui.pushClip(x, y, w - 6 * s, h);
    const float tx = x + 62 * s;
    ui.textLH(tx, y + 8 * s, 24 * s, 20 * s, UiFont::BodyBold, near ? accent : white, big);
    ui.textLH(tx, y + 32 * s, 17 * s, 13 * s, UiFont::BodySemi, dim, onto);
    if (!arrive) {
      const float rx = x + w - 18 * s;
      ui.rect(rx - rw - 16 * s, y + 14 * s, std::max(1.f, s), h - 28 * s, tone::line);
      ui.textLH(rx, y + 13 * s, 16 * s, 13 * s, UiFont::BodyBold, white, left, UiAlign::Right);
      ui.textLH(rx, y + 30 * s, 15 * s, 11.5f * s, UiFont::BodySemi, faint, goal, UiAlign::Right);
    }
    ui.popClip();
    ui.popAlpha();
  }
  // ---- or the compass strip, the mark's diamond on it (at the edge when it is behind you), name and distance
  if (f.waypoint && !aside && !guided) {
    ui.pushAlpha(1 - navK_);   // (in as the card's space clears)
    const float cw = std::min(400 * s, W * 0.42f), x0 = W / 2 - cw / 2, y0 = 18 * s, span = 2.2f;   // (span: rad across the strip)
    ui.gradientGrid(x0 - 30 * s, y0 - 4 * s, cw + 60 * s, 36 * s, 16, 1, [&](float fx, float) { float k = std::min(1.f, std::min(fx, 1 - fx) * 4.5f); return hex(0x0d1828, 0.42f * k); });
    auto at = [&](double rel) { return W / 2 + float(rel) / span * cw; };
    static const char* N8[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    for (int i = 0; i < 24; i++) {
      const double rel = std::remainder(i * 3.14159265 / 12 - f.heading, 2 * 3.14159265);
      const float k = std::clamp((0.5f - std::fabs(float(rel)) / span) * 5.f, 0.f, 1.f);
      if (k <= 0) continue;
      const float px = at(rel);
      if (i % 3 == 0) {
        const bool card = i % 6 == 0;
        ui.textLH(px, y0 + 3 * s, 18 * s, (card ? 15 : 11) * s, UiFont::BodyBold, a(card ? white : dim, k), N8[i / 3], UiAlign::Center);
      } else ui.rect(std::floor(px), y0 + 8 * s, std::max(1.f, 1.2f * s), 8 * s, a(faint, k));
    }
    const float lim = span * 0.5f - 0.08f, rel = std::clamp(float(f.wpAngle), -lim, lim), mx = at(rel), my = y0 + 27 * s, r = 6.5f * s;
    const bool off = std::fabs(float(f.wpAngle)) > lim;
    if (off) { const float g = rel < 0 ? -1.f : 1.f; ui.polyAA({vec2(mx + g * 9 * s, my), vec2(mx - g * 3 * s, my - 7 * s), vec2(mx - g * 3 * s, my + 7 * s)}, accent); }
    else ui.polyAA({vec2(mx, my - r), vec2(mx + r, my), vec2(mx, my + r), vec2(mx - r, my)}, accent);
    const std::string dd = wayDist(f.wpDist), lab = ellipsis(ui, f.wpLabel, 13 * s, UiFont::BodySemi, W * 0.3f);
    const float dw = ui.textWidth(dd, 15 * s, UiFont::BodyBold), lw = ui.textWidth(lab, 13 * s, UiFont::BodySemi), gap = lab.empty() ? 0 : 8 * s;
    float tx = W / 2 - (dw + gap + lw) / 2;
    tx += inkLH(ui, tx, y0 + 37 * s, 19 * s, 15 * s, UiFont::BodyBold, white, dd) + gap;
    inkLH(ui, tx, y0 + 37 * s, 19 * s, 13 * s, UiFont::BodySemi, dim, lab);
    ui.popAlpha();
  }

  // ---- the flash messages (under the compass): a glass pill, a dot in the message's colour; long ones wrap
  if (now < flashUntil_ + 0.25 && !flashText_.empty()) {
    float k = float(std::clamp(std::min((now - flashAt_) / 0.25, (flashUntil_ + 0.25 - now) / 0.25), 0.0, 1.0));
    std::string fsz = save.settingStr("flashSize", "m");
    const float fs = 15.5f * uiw::hudU(ui) * (fsz == "s" ? 0.85f : fsz == "l" ? 1.2f : 1.f), lh = fs * 1.36f;
    std::vector<std::string> ls = uiw::wrap(ui, flashText_, fs, UiFont::BodySemi, std::min(W * 0.86f, 640 * hudU(ui)));
    float tw = 0;
    for (auto& l : ls) tw = std::max(tw, ui.textWidth(l, fs, UiFont::BodySemi));
    const float q = hudU(ui), w = 32 * q + tw + 20 * q, h = 18 * q + lh * float(ls.size()), x = W / 2 - w / 2;
    // (clear of what is above it: the guide or the compass, a race's clock and split; it glides when that comes or goes)
    const float top = f.inRace ? 152 * q : guided ? 90 * s : f.waypoint && !aside ? 86 * s : 32 * q;
    if (flashY_ < 0 || now - flashAt_ < 0.05) flashY_ = top;
    flashY_ += (top - flashY_) * (1 - std::exp(-dt * 9));
    const float y = flashY_ - 10 * q * (1 - k);
    const vec4 col = flashKind_ == Flash::Bad ? accent : flashKind_ == Flash::Gold ? sun : tone::green;
    glass(ui, x, y, w, h, std::min(h / 2, 20 * q), q, k);
    ui.circle(x + 18 * q, y + 9 * q + lh / 2, 4 * q, a(col, k));
    float yy = y + 9 * q;
    for (auto& l : ls) { ui.textLH(x + 32 * q, yy, lh, fs, UiFont::BodySemi, a(white, k), l); yy += lh; }
  }

  // ---- bottom left: money, the last change beside it (1.9 s)
  const double since = save.clock - save.lastDeltaAt;
  const float money = std::max(rest, save.lastDelta != 0 ? float(std::clamp(std::min(since / 0.2, (4.0 - since) / 0.6), 0.0, 1.0)) : 0.f);
  if (showMoney && money > 0.01f) {
    ui.pushAlpha(money);
    const std::string v = "$" + fmtMoney(save.money);
    const float x = 28 * s, y = H - 54 * s, mw = inkLH(ui, x, y, 32 * s, 29 * s, UiFont::CondSemiItalic, white, v, UiAlign::Left, 0.02f);
    const double age = save.clock - save.lastDeltaAt;
    if (save.lastDelta != 0 && age >= 0 && age < 1.9) {
      const float k = float(std::clamp(std::min(age / 0.3, (1.9 - age) / 0.3), 0.0, 1.0));
      const std::string dl = (save.lastDelta > 0 ? "+" : "\xE2\x88\x92") + fmtMoney(save.lastDelta > 0 ? save.lastDelta : -save.lastDelta);
      inkLH(ui, x + mw + 12 * s, y, 32 * s, 19 * s, UiFont::CondSemiItalic, a(save.lastDelta > 0 ? hex(0x7be8ad) : hex(0xff8a7a), k), dl, UiAlign::Left, 0.02f);
    }
    ui.popAlpha();
  }

  // ---- the controls hint card (hud.js controlsHint, style.css .ch-card): bottom left, once per save
  if (save.tutorial && hintAt_ < 0 && !hintSeen_) controlsHint(now);
  if (hintAt_ >= 0 && now - hintAt_ > 3 && f.speed > 2) hintUntil_ = std::min(hintUntil_, now + 0.6);
  if (hintAt_ >= 0 && now - hintAt_ > 6 && save.tutorial) { save.tutorial = false; save.markDirty(); }
  if (hintAt_ >= 0 && now < hintUntil_ && !f.hideHint && !aside) {
    hintSeen_ = true;
    float u = ui.cssU();
    // in 0.6 s after 0.8 s (hintIn: from -30u), out over 0.6 s (-24u)
    double tin = (now - hintAt_ - 0.8) / 0.6;
    float kin = float(std::clamp(tin, 0.0, 1.0)), kout = float(std::clamp((hintUntil_ - now) / 0.6, 0.0, 1.0));
    kin = 1 - (1 - kin) * (1 - kin) * (1 - kin);
    float k = std::min(kin, kout), slide = -30 * u * (1 - kin) - 24 * u * (1 - kout);
    bool pad = in.usingGamepad();
    platform::PadFamily fam = in.padFamily();
    auto L = [&](Action ac) { return prompts::bindLabel(in, ac, pad, fam); };
    std::vector<std::string> steer = pad ? std::vector<std::string>{"L STICK"} : std::vector<std::string>{L(Action::Left), L(Action::Right)};
    std::vector<std::string> fwd = pad ? std::vector<std::string>{"L STICK \xE2\x86\x91\xE2\x86\x93"} : std::vector<std::string>{L(Action::Forward), L(Action::Back)};
    struct Row { std::vector<std::string> keys; std::string label, what; bool air = false; };
    std::vector<Row> rows = {{steer, "", "Steer"}, {fwd, "", "Go / tuck \xC2\xB7 brake"}, {{L(Action::Jump)}, "", "Hold, release to jump"},
                             {{}, "IN THE AIR", "", true}, {{L(Action::Map)}, "", "Trail map"}, {{L(Action::Pause)}, "", "Pause \xC2\xB7 all controls"}};
    float xs = std::max(11 * d, 11 * u), sm = std::max(12 * d, 13 * u);
    const vec4 kfg = a(white, k), kbg = hex(0xffffff, 0.10f * k), kbd = hex(0xffffff, 0.5f * k);
    auto keysW = [&](const std::vector<std::string>& ks) { float w = 0; for (auto& kk : ks) w += ui.kcWidth(u, kk) + 4 * u; return ks.empty() ? 0 : w - 4 * u; };
    float spinW = ui.textWidth(" spin ", sm, UiFont::BodySemi), flipW = ui.textWidth(" flip ", sm, UiFont::BodySemi), grabW = ui.textWidth(" grab", sm, UiFont::BodySemi);
    float dotW = 4 * d + 6 * u;
    std::vector<std::string> grab = {L(Action::Sprint)};
    float airW = keysW(steer) + spinW + dotW + keysW(fwd) + flipW + dotW + keysW(grab) + grabW + 5 * u * 6;
    float col1 = ui.textWidth("IN THE AIR", xs, UiFont::BodyHeavy, 0.12f), col2 = airW;
    for (auto& r : rows) if (!r.air) { col1 = std::max(col1, keysW(r.keys)); col2 = std::max(col2, ui.textWidth(r.what, sm, UiFont::BodySemi)); }
    float kh = ui.kcHeight(u), rowH = std::max(kh, sm * 1.25f);
    float headH = xs, w = 24 * u + col1 + 14 * u + col2 + 30 * u;
    float h = 16 * u + headH + 2 * u + 7 * u + float(rows.size()) * rowH + float(rows.size() - 1) * 7 * u + 18 * u;
    float x = 22 * s + slide, y = H - 92 * s - h;
    glass(ui, x, y, w, h, 12 * u, d, k);
    float yy = y + 16 * u;
    ui.textLH(x + 24 * u, yy, headH, xs, UiFont::BodyHeavy, a(accent, k), "CONTROLS", UiAlign::Left, 0.18f);
    yy += headH + 2 * u + 7 * u;
    for (auto& r : rows) {
      float kx = x + 24 * u, ky = yy + (rowH - kh) / 2;
      auto caps = [&](const std::vector<std::string>& ks, float px) {
        for (auto& kk : ks) px += ui.kc(px, ky, u, kk, kfg, kbg, kbd) + 4 * u;
        return ks.empty() ? px : px - 4 * u;
      };
      float tx = x + 24 * u + col1 + 14 * u;
      if (r.air) {
        ui.textLH(kx, yy, rowH, xs, UiFont::BodyHeavy, a(faint, k), r.label, UiAlign::Left, 0.12f);
        float px = tx;
        auto word = [&](const char* t) { px += 5 * u; px += ui.textLH(px, yy, rowH, sm, UiFont::BodySemi, a(white, k), t); };
        auto dot = [&]() { px += 5 * u + 3 * u; ui.circle(px + 2 * d, yy + rowH / 2, 2 * d, a(faint, k)); px += 4 * d + 3 * u; };
        px = caps(steer, px + 1 * u); word("spin"); dot();
        px = caps(fwd, px + 5 * u + 1 * u); word("flip"); dot();
        px = caps(grab, px + 5 * u + 1 * u); word("grab");
      } else {
        caps(r.keys, kx);
        ui.textLH(tx, yy, rowH, sm, UiFont::BodySemi, a(white, k), r.what);
      }
      yy += rowH + 7 * u;
    }
  }

  // ---- bottom right: the speed in big thin figures, its unit, the skis / vehicle below
  if (showSpeedo && f.speedo) {
    bool mph = save.settingStr("speedUnit", "kmh") == "mph";
    char v[16];
    std::snprintf(v, sizeof v, "%d", int(std::round(f.speed * (mph ? 2.23694 : 3.6))));
    Ui::Tabular tab(ui);
    const float right = W - 30 * s, base = H - (f.skiName.empty() ? 26 : 44) * s, vs = 66 * s;
    const char* unit = mph ? "mph" : "km/h";
    const float uw = ui.textWidth(unit, 15 * s, UiFont::BodySemi);
    inkLH(ui, right, base - 23 * s, 18 * s, 15 * s, UiFont::BodySemi, dim, unit, UiAlign::Right);
    inkLH(ui, right - uw - 8 * s, base - 60 * s, 62 * s, vs, UiFont::Cond, white, v, UiAlign::Right);
    if (!f.skiName.empty() && rest > 0.01f) inkLH(ui, right, base + 1 * s, 16 * s, 12 * s, UiFont::BodySemi, a(dim, rest), f.skiName, UiAlign::Right);
  }

  // ---- bottom centre: the prompt, its key in a white cap; it comes and goes softly
  const bool prompting = !f.prompt.empty() && !aside && !f.hidePrompt;
  promptK_ += ((prompting ? 1.f : 0.f) - promptK_) * (1 - std::exp(-dt * (prompting ? 16.f : 22.f)));
  if (prompting) { prompt_ = f.prompt; promptKey_ = f.promptKey; }
  if (aside || f.hidePrompt) promptK_ = 0;
  if (promptK_ > 0.02f && !prompt_.empty()) {
    const float kh = 25 * s, fs = 14.5f * s, kw = promptKey_.empty() ? 0 : keyWidth(ui, kh, promptKey_) + 11 * s;
    const std::string t = ellipsis(ui, prompt_, fs, UiFont::BodySemi, W * 0.62f);
    const float tw = ui.textWidth(t, fs, UiFont::BodySemi), pl = kw > 0 ? 9 * s : 18 * s;
    const float w = pl + kw + tw + 18 * s, h = kh + 16 * s, x = W / 2 - w / 2, y = H - 88 * s - h + 6 * s * (1 - promptK_);
    ui.pushAlpha(promptK_);
    glass(ui, x, y, w, h, 11 * s, s);
    if (kw > 0) key(ui, x + pl, y + 7 * s, kh, promptKey_);
    ui.textLH(x + pl + kw, y, h, fs, UiFont::BodySemi, white, t);
    ui.popAlpha();
  }

  // ---- the ride hint (bottom centre: on the same glass as the prompt; bare white text was lost on the snow)
  if (!f.rideHint.empty() && !aside) {
    const float fs = 13.5f * s, w = ui.textWidth(f.rideHint, fs, UiFont::BodySemi) + 32 * s, h = 32 * s, x = W / 2 - w / 2, y = H - 52 * s;
    glass(ui, x, y, w, h, 10 * s, s);
    ui.textLH(x + 16 * s, y, h, fs, UiFont::BodySemi, white, f.rideHint);
  }

  // ---- #fps-counter (top 6px, centred): white 700 11px on a dark rounded chip
  if (save.settingOn("showFps")) {
    char b[32];
    std::snprintf(b, sizeof b, "%.0f FPS", f.fps);
    float fs = 11 * d, tw = ui.textWidth(b, fs, UiFont::BodyBold, 0.04f), w = tw + 16 * d, h = fs * 1.3f + 4 * d, x = W / 2 - w / 2, y = 6 * d;
    ui.roundRect(x, y, w, h, 6 * d, hex(0x000e2c, 0.55f));
    ui.textLH(x + 8 * d, y + 2 * d, fs * 1.3f, fs, UiFont::BodyBold, white, b, UiAlign::Left, 0.04f);
  }
}

} // namespace sl
