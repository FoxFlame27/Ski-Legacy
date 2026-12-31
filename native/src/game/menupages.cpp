// The printed screens of the front end (the language: game/uikit.h): MULTIPLAYER, the skier's choice, the PAUSE signpost,
// the booklet of STATS / SETTINGS / CONTROLS, the spoken line with its tickets (DIALOG), CONFIRM. menus.cpp has the main
// menu, the navigation and the frame.
#include "game/menus.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include "game/uikit.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sl {
std::string fmtRaceTime(double t);   // (play.h)
using platform::PadFamily;
using namespace kit;

namespace {
// menu.js SET_ROWS
struct SetRow {
  const char* key;      // nullptr: a section header (label)
  const char* label;
  char kind;            // 'q' quality, 'r' range, 't' toggle, 'c' choice, 'k' controls, 'h' hud mode, 'x' screen fx
  double min, max, step;
  const char* fmt;      // 'p' percent, 'x' multiplier, 'd' degrees
  std::vector<std::pair<nlohmann::json, std::string>> opts;
};
const std::vector<SetRow>& setRows() {
  static const std::vector<SetRow> rows = {
    {nullptr, "GRAPHICS", 0, 0, 0, 0, nullptr, {}},
    {"quality", "Graphics preset", 'q', 0, 0, 0, nullptr, {}},
    {"renderScale", "Render scale", 'r', 0.5, 1, 0.05, "p", {}},
    {"shadows", "Shadows", 't', 0, 0, 0, nullptr, {}},
    {"bloom", "Bloom", 't', 0, 0, 0, nullptr, {}},
    {"brightness", "Brightness", 'r', 0.7, 1.3, 0.05, "p", {}},
    {"fpsCap", "Frame rate limit", 'c', 0, 0, 0, nullptr, {{30, "30"}, {60, "60"}, {0, "Unlimited"}}},
    {"fullscreen", "Fullscreen", 't', 0, 0, 0, nullptr, {}},
    {nullptr, "AUDIO", 0, 0, 0, 0, nullptr, {}},
    {"volume", "Master volume", 'r', 0, 1, 0.05, "p", {}},
    {"musicVolume", "Music", 'r', 0, 1, 0.05, "p", {}},
    {"sfxVolume", "Sound effects", 'r', 0, 1, 0.05, "p", {}},
    {"voiceVolume", "Announcer", 'r', 0, 1, 0.05, "p", {}},
    {"muteUnfocused", "Mute in background", 't', 0, 0, 0, nullptr, {}},
    {nullptr, "CONTROLS", 0, 0, 0, 0, nullptr, {}},
    {"controls", "Keyboard & controller buttons", 'k', 0, 0, 0, nullptr, {}},
    {"sensitivity", "Mouse sensitivity", 'r', 0.3, 2.5, 0.1, "x", {}},
    {"padSens", "Controller look sensitivity", 'r', 0.3, 2.5, 0.1, "x", {}},
    {"invertY", "Invert look up / down", 't', 0, 0, 0, nullptr, {}},
    {"vibration", "Controller vibration", 't', 0, 0, 0, nullptr, {}},
    {nullptr, "CAMERA", 0, 0, 0, 0, nullptr, {}},
    {"fov", "Field of view", 'r', 50, 95, 1, "d", {}},
    {"defaultView", "Starting view", 'c', 0, 0, 0, nullptr, {{"third", "Third person"}, {"first", "First person"}}},
    {"camShake", "Camera shake", 't', 0, 0, 0, nullptr, {}},
    {"screenFx", "Screen effects (speed streaks, vignette)", 'x', 0, 0, 0, nullptr, {}},
    {nullptr, "HUD", 0, 0, 0, 0, nullptr, {}},
    {"hudMode", "HUD", 'h', 0, 0, 0, nullptr, {{"full", "Full"}, {"min", "Minimal"}, {"off", "Off"}}},
    {"hudScale", "HUD size", 'r', 0.8, 1.3, 0.05, "p", {}},
    {"speedUnit", "Speed unit", 'c', 0, 0, 0, nullptr, {{"kmh", "km/h"}, {"mph", "mph"}}},
    {"clock12", "Clock", 'c', 0, 0, 0, nullptr, {{false, "24-hour"}, {true, "12-hour"}}},
    {"nameTags", "Player names (multiplayer)", 't', 0, 0, 0, nullptr, {}},
    {"showFps", "Show FPS", 't', 0, 0, 0, nullptr, {}},
  };
  return rows;
}
// (Phase 7) "switch": the Nintendo Switch budget (engine/quality.h), first in the row
// (the console's own preset is not offered on a computer: picked by accident it drew a small, soft picture)
const char* QUALITY_ORDER[] = {"super", "performance", "balanced", "high", "ultra"};
const char* QUALITY_LABELS[] = {"Super Performance", "Performance", "Balanced", "High", "Ultra"};
constexpr int kQualityCount = 5;
const char* HUD_KEYS[] = {"showSpeedo", "showInfo", "showMoney", "showForecast"};
/// the settings' pages: a header row starts one; PLAYER is the last
std::vector<std::string> setPages() {
  std::vector<std::string> p;
  for (const SetRow& r : setRows()) if (!r.key) p.push_back(kit::word(r.label));
  p.push_back("Player");
  return p;
}
/// the controls by what you are doing; two pages that only explain
struct CtlPage { const char* title; std::vector<const char*> ids; };
const std::vector<CtlPage>& ctlPages() {
  static const std::vector<CtlPage> P = {
    {"Moving", {"forward", "back", "left", "right", "jump", "sprint", "brake"}},
    {"Around you", {"interact", "view", "skis", "lights", "restart", "map", "pause", "vmouse"}},
    {"In a car", {"horn", "lookback", "unstuck", "duty"}},
    {"In your chalet", {"furnish", "pickup", "alt", "prevItem", "nextItem"}},
    {"Start over", {}},
    {"How to ski", {}},
    {"How to drive", {}}};
  return P;
}
/// a slanted word on its enamel (the chosen one of a row)
void slant(Ui& ui, float x, float y, float w, float h, const vec4& c) {
  const float l = h * uiw::LEAN * 0.5f;
  ui.polyAA({vec2(x + l, y), vec2(x + w + l, y), vec2(x + w - l, y + h), vec2(x - l, y + h)}, c);
}
/// dots from a word to its figure, as in a printed programme
void leader(Ui& ui, float x0, float x1, float y, float k, const vec4& c) {
  const float gap = 9 * k, r = std::max(0.9f, 1.4f * k);
  for (float x = std::ceil(x0 / gap) * gap; x < x1; x += gap) ui.roundRect(x - r, y - r, 2 * r, 2 * r, 0, c);
}
/// a key as it is printed in a manual
float keyCap(Ui& ui, float x, float y, float h, float minW, const std::string& t, const vec4& ground, const vec4& c, float maxW = 1e9f) {
  float fs = h * 0.62f, w = std::max(minW, ui.textWidth(t, fs, UiFont::CondBold) + h * 0.6f);
  if (w > maxW) { fs *= (maxW - h * 0.4f) / (w - h * 0.6f); w = maxW; }
  ui.roundRect(x, y, w, h, 0, ground);
  ui.textLH(x + w / 2, y, h, fs, UiFont::CondBold, c, t, UiAlign::Center);
  return w;
}
} // namespace

// ---------------------------------------------------------------- the pieces
void Menus::footKeys(const std::vector<std::pair<std::string, std::string>>& ks) {
  const bool pad = input_.usingGamepad();
  std::vector<kit::Key> out;
  for (const auto& [what, label] : ks) {
    std::vector<std::string> caps;
    if (what == "updown") caps = pad ? std::vector<std::string>{prompts::K(input_, "updown")} : std::vector<std::string>{"\xE2\x86\x91", "\xE2\x86\x93"};
    else if (what == "leftright") caps = pad ? std::vector<std::string>{prompts::K(input_, "leftright")} : std::vector<std::string>{"\xE2\x86\x90", "\xE2\x86\x92"};
    else if (what == "enter") caps = {prompts::K(input_, "confirm")};
    else if (what == "esc") caps = {prompts::K(input_, "cancel")};
    else if (what == "tabs") caps = pad ? std::vector<std::string>{prompts::padGlyph(4, input_.padFamily()), prompts::padGlyph(5, input_.padFamily())} : std::vector<std::string>{"Q", "E"};
    else if (what == "mouse") { if (pad) continue; caps = {"Mouse"}; }
    out.push_back({caps, label});
  }
  keys(ui_, unit(ui_), out);
}

/// a button on paper: the main one red (its key on it while it has the focus), the others ink, blue under the focus
void Menus::plate(float x, float y, float w, float h, float fs, const std::string& text, const std::string& label, std::function<void()> act, bool main, bool disabled) {
  const float k = unit(ui_);
  const int idx = int(items_.size());
  const bool foc = idx == focus_ && !disabled;
  const float f = focusAmt(idx, foc, 0.16f), dy = -3 * k * f;
  if (f > 0.01f) shadow(ui_, x, y + dy, w, h, k, 0.9f * f);
  if (main) action(ui_, x, y + dy, w, h, fs, text, foc ? prompts::K(input_, "confirm") : "", false, disabled);
  else {
    ui_.roundRect(x, y + dy, w, h, 0, disabled ? rule : mix(ink, blue, f));
    std::string t = text;
    const float s = fitSize(ui_, t, fs, fs * 0.7f, UiFont::CondBold, w - h * 0.6f);
    ui_.textLH(x + w / 2, y + dy, h, s, UiFont::CondBold, disabled ? quiet : white, t, UiAlign::Center);
  }
  Item it;
  it.x = x; it.y = y; it.w = w; it.h = h; it.label = label; it.activate = std::move(act); it.disabled = disabled;
  items_.push_back(std::move(it));
}

/// the booklet: a blue cloth cover with the title and the page names, steel clips, the paper page; returns the page's box
vec4 Menus::booklet(const std::string& title, const std::vector<std::string>& pages, const std::string& pageTitle) {
  const float k = unit(ui_), W = float(ui_.width()), H = float(ui_.height());
  const float in = settle(t_ - enterT_, 0.24), bw = std::min(W - 80 * k, 1190 * k), room = H - 40 * k - 62 * k, bh = std::min(room, 640 * k);
  const float x = std::round((W - bw) / 2), y = std::round(40 * k + (room - bh) / 2 + (1 - in) * 26 * k), cw = 296 * k;
  // the pages under the open one, the page
  shadow(ui_, x, y, bw + 7 * k, bh + 6 * k, k, 1.6f);
  ui_.roundRect(x + cw, y + 5 * k, bw - cw + 8 * k, bh, 0, mix(paper, ink, 0.24f));
  ui_.roundRect(x + cw, y + 2 * k, bw - cw + 4 * k, bh, 0, mix(paper, ink, 0.10f));
  ui_.roundRect(x + cw, y, bw - cw, bh, 0, paper);
  ui_.gradientGrid(x + cw, y, 34 * k, bh, 6, 1, [](float fx, float) { return vec4(0.063f, 0.110f, 0.196f, 0.16f * (1 - fx) * (1 - fx)); });
  // the cover, its seam
  ui_.roundRect(x, y, cw, bh, 0, blue);
  {
    const float i = 11 * k, o = std::max(1.f, 2 * k);
    const vec4 st = alpha(white, 0.5f);
    ui_.dashPath({vec2(x + i, y + i), vec2(x + cw - i, y + i), vec2(x + cw - i, y + bh - i), vec2(x + i, y + bh - i), vec2(x + i, y + i)}, o, st, 8 * k, 6 * k);
  }
  std::string t = title;
  const float tf = fitSize(ui_, t, 62 * k, 40 * k, UiFont::CondHeavy, cw - 52 * k);
  ui_.textLH(x + 28 * k, y + 28 * k, 70 * k, tf, UiFont::CondHeavy, white, t);
  tabs_.clear();
  const float rowH = std::min(50 * k, (bh - 120 * k - 84 * k) / float(std::max<size_t>(1, pages.size())));
  for (size_t i = 0; i < pages.size(); i++) {
    const float ty = y + 122 * k + float(i) * rowH, th = rowH - 6 * k;
    const bool on = int(i) == page_;
    if (on) slant(ui_, x + 24 * k, ty, cw - 24 * k - 30 * k, th, white);
    else if (hoverTab_ == int(i)) slant(ui_, x + 24 * k, ty, cw - 24 * k - 30 * k, th, blueDeep);
    ui_.textLH(x + 38 * k, ty, th, on ? 29 * k : 27 * k, on ? UiFont::CondItalic : UiFont::CondBold, on ? blue : white, uiw::ellipsis(ui_, pages[i], 29 * k, UiFont::CondItalic, cw - 84 * k));
    tabs_.push_back(vec4(x + 16 * k, ty, cw - 32 * k, th));
  }
  ui_.textLH(x + 28 * k, y + bh - 62 * k, 36 * k, 26 * k, UiFont::CondHeavy, white, "SKI LEGACY");
  // the steel clips over the fold
  for (int i = 0; i < 5; i++) {
    const float cy = y + bh * (0.10f + 0.20f * float(i)), ww = 34 * k, hh = 11 * k;
    ui_.roundRect(x + cw - ww / 2 + 2 * k, cy + 3 * k, ww, hh, 0, vec4(0.035f, 0.055f, 0.110f, 0.34f));
    ui_.roundRect(x + cw - ww / 2, cy, ww, hh, 0, steel);
    ui_.roundRect(x + cw - ww / 2, cy, ww, hh * 0.36f, 0, mix(steel, white, 0.65f));
    ui_.roundRect(x + cw - ww / 2, cy + hh * 0.78f, ww, hh * 0.22f, 0, steelDeep);
  }
  const float px = x + cw + 52 * k, pw = bw - cw - 52 * k - 46 * k;
  if (!pageTitle.empty()) {
    std::string pt = pageTitle;
    const float pf = fitSize(ui_, pt, 60 * k, 40 * k, UiFont::CondHeavy, pw);
    ui_.textLH(px, y + 26 * k, 70 * k, pf, UiFont::CondHeavy, blue, pt);
  }
  const float top = pageTitle.empty() ? 34 * k : 112 * k;
  return vec4(px, y + top, pw, bh - top - 26 * k);
}

int Menus::pageOf(const std::string& label) const {
  if (screen_ == Screen::Settings) {
    int p = -1;
    for (const SetRow& r : setRows()) { if (!r.key) p++; else if (label == r.key) return p; }
    if (label == "skier" || label == "account" || label == "reset") return p + 1;
  } else if (screen_ == Screen::Controls) {
    if (label == "family") return 0;
    if (label == "resets") return 4;
    if (label.rfind("bind:", 0) == 0) for (size_t p = 0; p < ctlPages().size(); p++) for (const char* id : ctlPages()[p].ids) if (label.compare(5, std::string::npos, id) == 0) return int(p);
  }
  return -1;
}

void Menus::revealFocus(float over) {
  if (!focusScroll_ || focus_ < 0 || focus_ >= int(items_.size())) return;
  focusScroll_ = false;
  const Item& f = items_[size_t(focus_)];
  if (!f.inList) return;
  const float top = f.y + scroll_ - listTop_;
  if (top - over < scrollTarget_) scrollTarget_ = std::max(0.f, top - over);
  else if (top + f.h + over > scrollTarget_ + listH_) scrollTarget_ = std::min(std::max(0.f, contentH_ - listH_), top + f.h - listH_ + over);
}

void Menus::drawScrollbar() {
  const float maxScroll = std::max(0.f, contentH_ - listH_), k = unit(ui_);
  if (listH_ <= 0 || maxScroll <= 1) return;
  const float th = std::max(26 * k, listH_ * listH_ / contentH_), ty = listTop_ + (listH_ - th) * std::clamp(scroll_ / maxScroll, 0.f, 1.f);
  ui_.roundRect(listRight_ - 7 * k, ty, 6 * k, th, 0, thumbDrag_ ? blue : ink);
}

// ---------------------------------------------------------------- MULTIPLAYER
// (Phase 6) the server, its worlds, your account; JOIN A WORLD logs in (the server picks the world: the fullest one with
// room, up to 50 players). Your season pass lies on the page: the name on it is typed straight onto it.
void Menus::scrMultiplayer(const UiNav& nav) {
  (void)nav;
  const float k = unit(ui_);
  const std::string acc = mp.account ? mp.account() : "";
  const bool busy = mp.busy && mp.busy(), isNew = acc.empty();
  const vec4 pg = booklet("Multiplayer", {}, isNew ? "Your name on the pass" : "Your season pass");
  {   // (the cover: what it is, in one line)
    const float cx = pg.x - 52 * k - 296 * k + 28 * k;
    para(ui_, cx, pg.y + 34 * k, 236 * k, 29 * k, 36 * k, UiFont::CondBold, white, "Up to 50 skiers on one mountain. The server keeps your money, cars and chalet.");
  }
  const float cardH = 178 * k, cardW = std::min(pg.z, 620 * k), cut = cardW - 150 * k, x = pg.x, y = pg.y + 6 * k;
  ticket(ui_, x, y, cardW, cardH, cut, k, white, 1.2f);
  ui_.roundRect(x, y + 9 * k, cut - 9 * k, 40 * k, 0, blue);
  ui_.textLH(x + 20 * k, y + 9 * k, 40 * k, 26 * k, UiFont::CondItalic, white, "Season pass");
  perforationV(ui_, x + cut, y + 14 * k, y + cardH - 14 * k, k, alpha(ink, 0.45f));
  barcode(ui_, x + cut + 34 * k, y + 26 * k, 84 * k, cardH - 52 * k, ink, 7);
  const float nx = x + 20 * k, nw = cut - 40 * k, ny = y + 58 * k, nh = 76 * k;
  if (isNew) {
    if (!nameFieldInit_) { nameField_ = mp.suggested; nameFieldInit_ = true; }
    const bool foc = focus_ == 0;
    ui_.roundRect(nx - 8 * k, ny + nh - 6 * k, nw + 16 * k, 4 * k, 0, foc ? blue : ink);
    float fs = 56 * k, w = ui_.textWidth(nameField_, fs, UiFont::CondHeavy);
    if (w > nw - 12 * k) { fs *= (nw - 12 * k) / w; w = nw - 12 * k; }
    if (nameField_.empty()) ui_.textLH(nx, ny, nh, 34 * k, UiFont::CondBold, alpha(ink, 0.45f), "3 to 16 letters");
    else ui_.textLH(nx, ny, nh, fs, UiFont::CondHeavy, ink, nameField_);
    if (foc && std::fmod(t_, 1.0) < 0.55) ui_.rect(nx + (nameField_.empty() ? 0 : w + 4 * k), ny + (nh - fs * 0.86f) / 2, std::max(ui_.dpr(), 3 * k), fs * 0.86f, blue);
    Item it;
    it.x = nx - 8 * k; it.y = ny; it.w = nw + 16 * k; it.h = nh; it.label = "name";
    it.activate = [this] { if (mp.registerName) mp.registerName(nameField_); };
    items_.push_back(it);
  } else {
    std::string n = acc;
    const float fs = fitSize(ui_, n, 60 * k, 34 * k, UiFont::CondHeavy, nw);
    ui_.textLH(nx, ny, nh, fs, UiFont::CondHeavy, ink, n);
  }
  std::string h = mp.health ? mp.health() : "";
  if (h.empty()) h = "Looking for the worlds";
  ui_.textLH(nx, y + cardH - 42 * k, 28 * k, 22 * k, UiFont::Cond, quiet, uiw::ellipsis(ui_, h, 22 * k, UiFont::Cond, nw));
  float ty = y + cardH + 22 * k;
  const std::string st = mp.status ? mp.status() : "";
  if (!st.empty()) ty += para(ui_, x, ty, pg.z, 24 * k, 30 * k, UiFont::CondBold, busy ? ink : red, st, 3) + 14 * k;
  const float bw = std::min(430 * k, pg.z), bh = 78 * k;
  if (isNew) plate(x, ty, bw, bh, 40 * k, busy ? "One moment" : "Register", "REGISTER", [this] { if (mp.registerName) mp.registerName(nameField_); }, true, busy);
  else plate(x, ty, bw, bh, 40 * k, busy ? "One moment" : "Join a world", "JOIN A WORLD", [this] { if (mp.join) mp.join(); }, true, busy);
  ty += bh + 16 * k;
  float bx = x;
  if (!isNew) { plate(bx, ty, 230 * k, 52 * k, 26 * k, "Use another name", "USE ANOTHER NAME", [this] { if (mp.forget) mp.forget(); nameFieldInit_ = false; }, false, busy); bx += 246 * k; }
  plate(bx, ty, 130 * k, 52 * k, 26 * k, "Back", "BACK", [this] { back(); }, false);
  const std::string srv = mp.server ? mp.server() : "";
  if (!srv.empty()) ui_.textLH(pg.x + pg.z, pg.y + pg.w - 26 * k, 26 * k, 20 * k, UiFont::Cond, quiet, uiw::ellipsis(ui_, srv, 20 * k, UiFont::Cond, pg.z), UiAlign::Right);
  footKeys({{"updown", "Choose"}, {"enter", isNew ? "Register" : "Join"}, {"esc", "Back"}});
}

// ---------------------------------------------------------------- the skier's choice (over the live 3D figure)
void Menus::pickChar(int i) {
  i = std::clamp(i, 0, 1);
  if (i == chi_) return;
  chi_ = i;
  save_.character = i == 0 ? "skier_red" : "skier_blue";
  if (hooks.character) hooks.character(save_.character);
}

void Menus::scrShowcase(const UiNav& nav, double dt) {
  const float k = unit(ui_), in = settle(t_ - enterT_, 0.24), x = 40 * k - (1 - in) * 60 * k;
  ui_.pushAlpha(in);
  banner(ui_, x, 34 * k, 62 * k, 50 * k, "Your skier");
  // drag across the free area (or the right stick) turns the skier
  if (nav.mouseDown && nav.mouse.x > 480 * k) {
    if (dragLast_.x >= 0 && hooks.spin) hooks.spin((nav.mouse.x - dragLast_.x) * 0.012f);
    dragLast_ = nav.mouse;
  } else dragLast_ = vec2(-1);
  if (std::fabs(nav.stickR.x) > 0.2f && hooks.spin) hooks.spin(nav.stickR.x * float(dt) * 3.f);
  const char* labels[2] = {"MAN", "WOMAN"};
  const float w = 380 * k, h = 92 * k;
  float y = 132 * k;
  for (int i = 0; i < 2; i++) {
    const bool on = i == chi_;
    const float f = focusAmt(int(items_.size()), on, 0.16f), sx = x + 18 * k * f;
    sheet(ui_, sx, y, w, h, k, mix(white, blue, f), 0.9f + 0.5f * f);
    ui_.textLH(sx + 28 * k, y, h, 52 * k, UiFont::CondHeavy, mix(ink, white, f), kit::word(labels[i]));
    if (on) tick(ui_, sx + w - 48 * k, y + h / 2, 34 * k, 8 * k, white);
    Item it;
    it.x = x; it.y = y; it.w = w; it.h = h; it.label = labels[i];
    it.activate = [this, i] { pickChar(i); };
    it.adjust = [this](int dd) { pickChar(chi_ + dd); };
    items_.push_back(it);
    y += h + 14 * k;
  }
  y += 18 * k;
  plate(x, y, w, 84 * k, 46 * k, inGame ? "That's me" : "Start", "START", [this] {
    save_.characterChosen = true;
    save_.markDirty();
    if (inGame) { open(Screen::Settings, -1); return; }
    if (hooks.start) hooks.start();
  }, true);
  if (t_ - enterT_ < 0.05) focus_ = 2;   // (START is focused by default: Enter starts)
  ui_.popAlpha();
  footKeys({{"leftright", "Man or woman"}, {"enter", inGame ? "Take it" : "Start"}, {"esc", "Back"}, {"mouse", "Turn"}});
}

// ---------------------------------------------------------------- PAUSE: the signpost at the fork of the path
void Menus::scrPause() {
  const float k = unit(ui_), H = float(ui_.height());
  const bool online = mp.online && mp.online();
  struct Sign { const char* label; std::function<void()> act; float h, fs, minW; };
  std::vector<Sign> signs;
  signs.push_back({"RESUME", [this] { if (hooks.resume) hooks.resume(); }, 82, 54, 372});
  signs.push_back({"CONTROLS", [this] { ctlBack_ = Screen::None; open(Screen::Controls); }, 60, 38, 312});
  signs.push_back({"STATS", [this] { open(Screen::Stats); }, 60, 38, 268});
  signs.push_back({"SETTINGS", [this] { open(Screen::Settings); }, 60, 38, 300});
  // (native: "Admin" opens with F10 / Ctrl+Shift+A; a controller has no such key, so the admin account finds it here)
  if (hooks.adminShown && hooks.adminShown()) signs.push_back({"ADMIN", [this] { if (hooks.admin) hooks.admin(); }, 60, 38, 256});
  if (online) signs.push_back({"LEAVE MULTIPLAYER", [this] { if (mp.leave) mp.leave(); }, 60, 38, 372});
  else signs.push_back({"MAIN MENU", [this] { if (hooks.mainMenu) hooks.mainMenu(); }, 60, 38, 318});
  signs.push_back({"RETURN TO VILLAGE", [this] { if (hooks.village) hooks.village(); }, 60, 38, 372});
  signs.push_back({"QUIT GAME", [this] { if (hooks.quit) hooks.quit(); }, 50, 30, 232});
  float total = -10;
  for (const Sign& s : signs) total += s.h + 10;
  const float top = std::max(22 * k, (H - 46 * k - total * k) / 2), postX = 96 * k, in0 = settle(t_ - enterT_, 0.2);
  ui_.pushAlpha(in0);
  post(ui_, postX, 0, H, 13 * k);
  float y = top;
  for (size_t i = 0; i < signs.size(); i++) {
    const Sign& s = signs[i];
    const int idx = int(items_.size());
    const bool foc = idx == focus_;
    const float f = focusAmt(idx, foc, 0.16f), h = s.h * k, tip = h * 0.42f;
    const std::string text = kit::word(s.label);
    const float w = std::max(s.minW * k, ui_.textWidth(text, s.fs * k, UiFont::CondHeavy) + 84 * k) + 20 * k * f;
    // (each board swings to rest a moment after the one over it)
    const double age = t_ - enterT_ - 0.03 * double(i);
    const float swing = age < 0 ? -9.f : -9.f * float(std::exp(-age * 9.0) * std::cos(age * 13.0));
    const float x = 40 * k;
    ui_.pushRotate(postX, y + h / 2, swing * 3.14159265f / 180.f);
    const vec4 c = mix(white, blue, f), sh(0.035f, 0.055f, 0.110f, 0.34f);
    auto board = [&](float ox, float oy, const vec4& q) {
      ui_.roundRect(x + ox, y + oy, w - tip, h, 0, q);
      ui_.tri(vec2(x + ox + w - tip, y + oy), vec2(x + ox + w, y + oy + h / 2), vec2(x + ox + w - tip, y + oy + h), q);
    };
    board(5 * k, 6 * k, sh);
    board(0, 0, c);
    ui_.polyAA({vec2(x + w - tip - 1, y), vec2(x + w - tip, y), vec2(x + w, y + h / 2), vec2(x + w - tip, y + h), vec2(x + w - tip - 1, y + h)}, c);
    picture(ui_, "screw", postX - 8 * k, y + 5 * k, 16 * k, 16 * k); picture(ui_, "screw", postX - 8 * k, y + h - 21 * k, 16 * k, 16 * k);
    ui_.textLH(postX + 26 * k, y, h, s.fs * k, UiFont::CondHeavy, mix(ink, white, f), text);
    ui_.popTransform();
    Item it;
    it.x = x; it.y = y; it.w = w; it.h = h; it.label = s.label; it.activate = s.act;
    items_.push_back(std::move(it));
    y += h + 10 * k;
  }
  if (online && mp.players) {   // (the world's players, on the paper pinned beside it)
    const std::vector<std::string> names = mp.players();
    const size_t shown = std::min<size_t>(names.empty() ? 0 : names.size() - 1, 16);
    const float pw = 330 * k, px = float(ui_.width()) - 40 * k - pw, py = 40 * k, rh = 31 * k;
    sheet(ui_, px, py, pw, 82 * k + rh * float(shown), k, paper, 1.2f);
    ui_.roundRect(px, py, pw, 56 * k, 0, blue);
    std::string hd = names.empty() ? "Online" : kit::word(uiw::upper(names[0]));
    const float hf = fitSize(ui_, hd, 32 * k, 22 * k, UiFont::CondHeavy, pw - 40 * k);
    ui_.textLH(px + 20 * k, py, 56 * k, hf, UiFont::CondHeavy, white, hd);
    for (size_t i = 0; i < shown; i++) ui_.textLH(px + 20 * k, py + 68 * k + rh * float(i), rh, 24 * k, UiFont::CondBold, ink, uiw::ellipsis(ui_, names[i + 1], 24 * k, UiFont::CondBold, pw - 40 * k));
  }
  ui_.popAlpha();
  footKeys({{"updown", "Choose"}, {"enter", "Go"}, {"esc", "Resume"}});
}

// ---------------------------------------------------------------- STATS: the season in your pass book
void Menus::scrStats() {
  const float k = unit(ui_);
  const auto& st = save_.stats;
  const SkiDef* ski = skiById(save_.skis);
  const vec4 pg = booklet("Stats", {}, "Your season");
  char b[64];
  {   // the cover: the day, the skis you stand on
    const float cx = pg.x - 52 * k - 296 * k + 28 * k;
    ui_.textLH(cx, pg.y + 26 * k, 34 * k, 29 * k, UiFont::CondBold, white, "Day " + std::to_string(save_.day));
    if (ski) {
      ui_.textLH(cx, pg.y + 60 * k, 34 * k, 29 * k, UiFont::CondBold, white, uiw::ellipsis(ui_, ski->name, 29 * k, UiFont::CondBold, 240 * k));
      picture(ui_, ski->model, cx - 14 * k, pg.y + 110 * k, 250 * k, 320 * k);
    }
  }
  std::vector<std::pair<std::string, std::string>> rows;
  rows.push_back({"Money", dollars(save_.money)});
  rows.push_back({"Races won", std::to_string(st.wins) + " of " + std::to_string(st.races)});
  std::snprintf(b, sizeof b, "%.0f km/h", st.topSpeed * 3.6); rows.push_back({"Top speed", b});
  std::snprintf(b, sizeof b, "%.0f m", st.longestJump); rows.push_back({"Longest jump", st.longestJump >= 1 ? b : "none yet"});
  std::snprintf(b, sizeof b, "%.1f s", st.bestAir); rows.push_back({"Biggest air", st.bestAir >= 0.1 ? b : "none yet"});
  std::snprintf(b, sizeof b, "%.1f km", st.distance / 1000); rows.push_back({"Skied", b});
  rows.push_back({"Prize money", dollars((long long)(st.earned))});
  const std::vector<Hooks::Record> recs = hooks.records ? hooks.records() : std::vector<Hooks::Record>();
  const float gap = 56 * k, colW = (pg.z - gap) * 0.46f, rx = pg.x + colW + gap, rw = pg.z - colW - gap, headH = 46 * k;
  const float step = std::min(58 * k, (pg.w - headH) / float(std::max(rows.size(), recs.size())));
  auto col = [&](float x, const char* t) { ui_.textLH(x, pg.y, headH, 30 * k, UiFont::CondItalic, ink, t); };
  auto line = [&](float x, float w, int i, const std::string& what, const std::string& val, float fs, bool dim, float right) {
    const float y = pg.y + headH + float(i) * step, a0 = settle(t_ - enterT_ - 0.06 - 0.025 * i, 0.2);
    ui_.pushAlpha(a0);
    const float vw = ui_.textLH(x + w - right, y, step, dim ? 23 * k : fs, dim ? UiFont::Cond : UiFont::CondHeavy, dim ? quiet : ink, val, UiAlign::Right);
    const std::string n = uiw::ellipsis(ui_, what, 25 * k, UiFont::CondBold, w - right - vw - 24 * k);
    const float nw = ui_.textLH(x, y, step, 25 * k, UiFont::CondBold, ink, n);
    leader(ui_, x + nw + 10 * k, x + w - right - vw - 8 * k, y + step / 2 + 7 * k, k, alpha(ink, 0.35f));
    ui_.popAlpha();
  };
  col(pg.x, "On the mountain");
  for (size_t i = 0; i < rows.size(); i++) line(pg.x, colW, int(i), rows[i].first, rows[i].second, 34 * k, rows[i].second == "none yet", 0);
  col(rx, "Races");
  for (size_t i = 0; i < recs.size(); i++) {
    line(rx, rw, int(i), recs[i].name, recs[i].best >= 0 ? fmtRaceTime(recs[i].best) : "not raced yet", 30 * k, recs[i].best < 0, 44 * k);
    if (recs[i].medal > 0) { const float s = std::min(30 * k, step * 0.62f); uiw::medal(ui_, rx + rw - s, pg.y + headH + float(i) * step + (step - s * 1.22f) / 2, s, recs[i].medal, false); }
  }
  if (recs.empty()) para(ui_, rx, pg.y + headH + 8 * k, rw, 25 * k, 32 * k, UiFont::Cond, quiet, "No race yet. The start is at the Racing stand in the village.");
  footKeys({{"esc", "Back"}});
}

// ---------------------------------------------------------------- SETTINGS
void Menus::scrSettings() {
  const float k = unit(ui_);
  const std::vector<std::string> pages = setPages();
  page_ = std::clamp(page_, 0, int(pages.size()) - 1);
  const vec4 pg = booklet("Settings", pages, pages[size_t(page_)]);
  const float turn = settle(t_ - pageAt_, 0.18), rx = pg.x, rw = pg.z, R = rx + rw;
  listTop_ = pg.y; listH_ = pg.w; listRight_ = R + 36 * k;
  ui_.pushClip(rx - 40 * k, listTop_, rw + 80 * k, listH_);
  ui_.pushAlpha(0.15f + 0.85f * turn);
  float ry = listTop_ - scroll_ + (1 - turn) * 12 * k;
  const float ROW = 60 * k, segH = 40 * k, segF = 25 * k;
  struct Box { float x, w; };
  // the words of a choice, right aligned (or spread from the left): their boxes
  auto segBoxes = [&](const std::vector<std::string>& labels, float avail, bool left) {
    std::vector<Box> b(labels.size());
    float tw = 0;
    for (size_t i = 0; i < labels.size(); i++) { b[i].w = ui_.textWidth(labels[i], segF, UiFont::CondItalic); tw += b[i].w; }
    const float pad = std::min(30 * k, std::max(10 * k, (avail - tw) / float(labels.size())));
    float x = left ? rx - pad / 2 : R + pad / 2 - tw - pad * float(labels.size());
    for (Box& q : b) { q.w += pad; q.x = x; x += q.w; }
    return b;
  };
  // the chosen word on enamel; f: the row is under the focus (blue ground): white enamel there
  auto segDraw = [&](const std::vector<std::string>& labels, const std::vector<Box>& b, float y, int on, float f) {
    const bool open = selRow_ == int(items_.size());
    for (size_t i = 0; i < labels.size(); i++) {
      const bool sel = open ? int(i) == selCur_ : int(i) == on;
      if (sel) slant(ui_, b[i].x + 3 * k, y, b[i].w - 6 * k, segH, open ? red : mix(blue, white, f));
      ui_.textLH(b[i].x + b[i].w / 2, y, segH, segF, sel ? UiFont::CondItalic : UiFont::CondBold, sel ? (open ? white : mix(white, blue, f)) : mix(ink, white, f), labels[i], UiAlign::Center);
    }
  };
  auto rowBack = [&](float h) {
    const float f = focusAmt(int(items_.size()), int(items_.size()) == focus_, 0.14f);
    if (f > 0.01f) { ui_.roundRect(rx - 20 * k + 5 * k * f, ry + 5 * k * f, rw + 40 * k, h, 0, vec4(0.035f, 0.055f, 0.110f, 0.30f * f)); ui_.roundRect(rx - 20 * k, ry, rw + 40 * k, h, 0, mix(paper, blue, f)); }
    return f;
  };
  auto name = [&](const std::string& t, float w, float h, float f) {
    std::string s = t;
    const float fs = fitSize(ui_, s, 27 * k, 22 * k, UiFont::CondBold, w);
    ui_.textLH(rx, ry, h, fs, UiFont::CondBold, mix(ink, white, f), s);
  };
  auto applyKey = [this](const std::string& q) { save_.markDirty(); if (hooks.setting) hooks.setting(q); };
  auto add = [&](Item it, float h) { it.x = rx - 20 * k; it.y = ry; it.w = rw + 40 * k; it.h = h; it.inList = true; items_.push_back(std::move(it)); ry += h + 3 * k; };
  auto hitsOf = [&](const std::vector<Box>& b) { std::vector<vec2> h; for (const Box& q : b) h.push_back(vec2(q.x, q.x + q.w)); return h; };
  int page = -1;
  for (const SetRow& r : setRows()) {
    if (!r.key) { page++; continue; }
    if (page != page_) continue;
    const std::string key = r.key;
    Item it;
    it.label = key;
    if (r.kind == 'q') {
      std::string q = save_.quality.empty() ? "balanced" : save_.quality;
      if (q == "low") q = "performance"; else if (q == "medium") q = "balanced"; else if (q == "superultra") q = "ultra";
      int qi = 2;
      for (int i = 0; i < kQualityCount; i++) if (q == QUALITY_ORDER[i]) qi = i;
      const std::vector<std::string> labels(QUALITY_LABELS, QUALITY_LABELS + kQualityCount);
      const float h = 108 * k, f = rowBack(h);
      const std::vector<Box> b = segBoxes(labels, rw, true);
      name(r.label, rw * 0.4f, 56 * k, f);
      if (qi >= 4) ui_.textLH(R, ry, 56 * k, 23 * k, UiFont::CondBold, mix(vec4(vec3(ink), 0.72f), white, f), "Only recommended with a strong graphics card", UiAlign::Right);
      segDraw(labels, b, ry + 54 * k, qi, f);
      auto set = [this, qi, applyKey](int i) {
        const int n = std::clamp(i, 0, kQualityCount - 1);
        if (n == qi) return;
        save_.quality = QUALITY_ORDER[n];
        applyKey("quality");
      };
      it.adjust = [set, qi](int dd) { set(qi + dd); };
      it.pick = set; it.optCount = kQualityCount;
      { const int idx = int(items_.size()); it.activate = [this, idx, qi] { selRow_ = idx; selCur_ = qi; }; }   // (A opens the choice)
      it.clickAt = [set, hits = hitsOf(b)](float mx) { for (size_t i = 0; i < hits.size(); i++) if (mx >= hits[i].x && mx <= hits[i].y) { set(int(i)); return; } };
      add(std::move(it), h);
    } else if (r.kind == 'r') {
      const double v = save_.setting(r.key, r.min);
      char b[32];
      if (r.fmt[0] == 'p') std::snprintf(b, sizeof b, "%d %%", int(std::round(v * 100)));
      else if (r.fmt[0] == 'x') std::snprintf(b, sizeof b, "%.1f", v);
      else std::snprintf(b, sizeof b, "%d\xC2\xB0", int(std::round(v)));
      const float f = rowBack(ROW), tw = std::min(320 * k, rw * 0.42f), tx = R - 104 * k - tw, cy = ry + ROW / 2, kw = 14 * k;
      name(r.label, tx - rx - 20 * k, ROW, f);
      const float fr = float(std::clamp((v - r.min) / (r.max - r.min), 0.0, 1.0)), kx = tx + (tw - kw) * fr;
      ui_.roundRect(tx, cy - 5 * k, tw, 10 * k, 0, mix(rule, blueDeep, f));
      ui_.roundRect(tx, cy - 5 * k, kx - tx + kw / 2, 10 * k, 0, mix(blue, white, f));
      slant(ui_, kx, cy - 16 * k, kw, 32 * k, mix(ink, white, f));
      ui_.textLH(R, ry, ROW, 34 * k, UiFont::CondHeavy, mix(ink, white, f), b, UiAlign::Right);
      const double mn = r.min, mx = r.max, st = r.step;
      it.adjust = [this, key, v, mn, mx, st, applyKey](int dd) {
        const double n = std::clamp(std::round((v + dd * st) / st) * st, mn, mx);
        save_.settings[key] = n; applyKey(key);
      };
      it.clickAt = [this, key, tx, tw, kw, mn, mx, st, applyKey](float px) {
        if (px < tx - 12 * kw || px > tx + tw + 2 * kw) return;
        const double n = std::clamp(mn + std::round((mx - mn) * std::clamp((px - tx - kw / 2) / (tw - kw), 0.f, 1.f) / st) * st, mn, mx);
        save_.settings[key] = n; applyKey(key);
      };
      add(std::move(it), ROW);
    } else if (r.kind == 'k') {
      const float f = rowBack(ROW);
      name(r.label, rw * 0.6f, ROW, f);
      const std::string t = "Change them";
      const float w = ui_.textWidth(t, 25 * k, UiFont::CondBold);
      chevron(ui_, R - 8 * k, ry + ROW / 2, 16 * k, 4 * k, mix(blue, white, f));
      ui_.textLH(R - 28 * k - w, ry, ROW, 25 * k, UiFont::CondBold, mix(blue, white, f), t);
      it.activate = [this] { ctlBack_ = Screen::Settings; open(Screen::Controls); };
      add(std::move(it), ROW);
    } else {
      const std::vector<std::pair<nlohmann::json, std::string>> opts = r.kind == 't' || r.kind == 'x' ? std::vector<std::pair<nlohmann::json, std::string>>{{false, "Off"}, {true, "On"}} : r.opts;
      int on = 0;
      if (r.kind == 'h') {
        int cnt = 0;
        for (const char* q : HUD_KEYS) cnt += save_.settingOn(q) ? 1 : 0;
        on = cnt == 4 ? 0 : cnt > 0 ? 1 : 2;
      } else if (r.kind == 'x') on = save_.settingOn("speedFx") || save_.settingOn("vignette") ? 1 : 0;
      else {
        const nlohmann::json cur = save_.settings.contains(key) ? save_.settings[key] : nlohmann::json();
        for (size_t i = 0; i < opts.size(); i++) {
          const auto& ov = opts[i].first;
          const bool eq = ov.is_boolean() ? (cur.is_boolean() && cur.get<bool>() == ov.get<bool>()) || (cur.is_number() && (cur.get<double>() != 0) == ov.get<bool>())
                                          : ov.is_number() ? cur.is_number() && cur.get<double>() == ov.get<double>() : cur == ov;
          if (eq) on = int(i);
        }
      }
      std::vector<std::string> labels;
      for (const auto& o : opts) labels.push_back(o.second);
      const float f = rowBack(ROW);
      const std::vector<Box> b = segBoxes(labels, rw * 0.6f, false);
      name(r.label, b[0].x - rx - 14 * k, ROW, f);
      segDraw(labels, b, ry + (ROW - segH) / 2, on, f);
      const char kind = r.kind;
      auto pick = [this, key, opts, kind, applyKey](int i) {
        i = ((i % int(opts.size())) + int(opts.size())) % int(opts.size());
        if (kind == 'h') {
          static const bool modes[3][4] = {{true, true, true, true}, {true, true, false, false}, {false, false, false, false}};
          for (int q = 0; q < 4; q++) save_.settings[HUD_KEYS[q]] = modes[i][q];
        } else if (kind == 'x') { save_.settings["speedFx"] = i == 1; save_.settings["vignette"] = i == 1; }
        else save_.settings[key] = opts[size_t(i)].first;
        applyKey(key);
      };
      it.adjust = [pick, on](int dd) { pick(on + dd); };
      it.pick = pick; it.optCount = int(opts.size());
      if (opts.size() > 2) { const int idx = int(items_.size()); it.activate = [this, idx, on] { selRow_ = idx; selCur_ = on; }; }   // (A opens the choice)
      else it.activate = [pick, on] { pick(on + 1); };   // (on / off: A flips it)
      it.clickAt = [pick, hits = hitsOf(b)](float mx) { for (size_t i = 0; i < hits.size(); i++) if (mx >= hits[i].x && mx <= hits[i].y) { pick(int(i)); return; } };
      add(std::move(it), ROW);
    }
  }
  if (page_ == int(pages.size()) - 1) {
    auto actionRow = [&](const std::string& label, const std::string& btn, bool danger, std::function<void()> act, const std::string& id) {
      const float f = rowBack(ROW), bw = ui_.textWidth(btn, 25 * k, UiFont::CondBold);
      const vec4 c = mix(danger ? red : blue, white, f);
      name(label, rw * 0.4f, ROW, f);
      chevron(ui_, R - 8 * k, ry + ROW / 2, 16 * k, 4 * k, c);
      ui_.textLH(R - 28 * k - bw, ry, ROW, 25 * k, UiFont::CondBold, c, btn);
      Item it;
      it.label = id; it.activate = std::move(act);
      add(std::move(it), ROW);
    };
    actionRow("Skier", save_.character == "skier_red" ? "Man, change" : "Woman, change", false, [this] { open(Screen::Showcase); }, "skier");
    const std::string acc = mp.account ? mp.account() : "";
    actionRow("Account", uiw::ellipsis(ui_, acc.empty() ? plat_.userName() + ", on this device" : acc, 25 * k, UiFont::CondBold, rw * 0.5f), false, [this, acc] {
      if (hooks.flash) hooks.flash(acc.empty() ? "This save is on this device \xC2\xB7 PLAY -> MULTIPLAYER registers a name on the server" : "Your multiplayer name on this device: " + acc, 0);
    }, "account");
    actionRow("Progress", "Start all over", true, [this] {
      confirmText_ = "Your money, skis, cars and stats are gone and you start on day one.";
      confirmYes_ = [this] { if (hooks.resetProgress) hooks.resetProgress(); open(Screen::Settings, -1); };
      confirmBack_ = Screen::Settings;
      open(Screen::Confirm);
    }, "reset");
  }
  ui_.popAlpha();
  ui_.popClip();
  contentH_ = ry + scroll_ - listTop_;
  if (contentH_ <= listH_ + 8 * k) contentH_ = listH_;
  drawScrollbar();
  revealFocus(6 * k);
  footKeys({{"updown", "Choose"}, {"leftright", "Change"}, {"tabs", "Page"}, {"esc", "Back"}});
}

// ---------------------------------------------------------------- CONTROLS
void Menus::storeBinds() {
  save_.binds = input_.bindingsJson();
  save_.markDirty();
  if (hooks.bindingsChanged) hooks.bindingsChanged();
}

void Menus::controlsCapture(const UiNav& nav) {
  Action a = Action(captureAction_);
  if (captureCol_ == 0) {
    for (platform::Key k : nav.keys) {
      if (k == platform::Key::Escape) { captureAction_ = -1; ctlStatus_ = "Cancelled"; ctlStatusBad_ = false; return; }
      platform::Key old = input_.kb[size_t(a)];
      for (size_t i = 0; i < kActionCount; i++) if (int(i) != captureAction_ && input_.kb[i] == k) input_.kb[i] = old;   // (a key taken: swapped)
      input_.kb[size_t(a)] = k;
      ctlStatus_ = kit::commas(actionInfo(a).label) + ": " + prompts::keyLabel(k);
      ctlStatusBad_ = false;
      captureAction_ = -1;
      storeBinds();
      return;
    }
  } else {
    if (!nav.keys.empty() && nav.keys[0] == platform::Key::Escape) { captureAction_ = -1; ctlStatus_ = "Cancelled"; return; }
    if (nav.padButton >= 0 && t_ - captureT_ > 0.2) {
      int b = nav.padButton;
      if (b == 16) { ctlStatus_ = "The Home / guide button belongs to the system"; ctlStatusBad_ = true; return; }
      input_.pad[size_t(a)] = b;
      ctlStatus_ = kit::commas(actionInfo(a).label) + ": " + prompts::padGlyph(b, ctlFamily_);
      ctlStatusBad_ = false;
      captureAction_ = -1;
      storeBinds();
      return;
    }
  }
  if (t_ - captureT_ > 8) { captureAction_ = -1; ctlStatus_ = "Timed out"; ctlStatusBad_ = true; }
}

void Menus::scrControls() {
  const float k = unit(ui_);
  if (!ctlFamilyPicked_) ctlFamily_ = input_.padConnected() ? input_.padFamily() : ctlFamily_;
  std::vector<std::string> pages;
  for (const CtlPage& p : ctlPages()) pages.push_back(p.title);
  page_ = std::clamp(page_, 0, int(pages.size()) - 1);
  const CtlPage& cp = ctlPages()[size_t(page_)];
  const bool explain = page_ >= 5, resets = page_ == 4;
  const vec4 pg = booklet("Controls", pages, cp.title);
  const float turn = settle(t_ - pageAt_, 0.18), rx = pg.x, rw = pg.z, R = rx + rw;
  refX_ = 1e9f;
  static const char* FAM[3] = {"Xbox", "PlayStation", "Switch"};
  // -- whose controller is shown: three words at the top right (the first row of every page)
  {
    const int idx = int(items_.size());
    const float f = explain ? 0.f : focusAmt(idx, idx == focus_, 0.14f), h = 40 * k, y = pg.y - 78 * k;
    float ws[3], x = R + 14 * k;
    std::vector<vec2> hits(3);
    for (int i = 2; i >= 0; i--) { ws[i] = ui_.textWidth(FAM[i], 24 * k, UiFont::CondItalic) + 28 * k; x -= ws[i]; hits[size_t(i)] = vec2(x, x + ws[i]); }
    if (f > 0.01f) ui_.roundRect(x - 12 * k, y - 8 * k, R + 26 * k - x, h + 16 * k, 0, mix(paper, blue, f));
    for (int i = 0; i < 3; i++) {
      const bool on = int(ctlFamily_) == i;
      if (on) slant(ui_, hits[size_t(i)].x + 3 * k, y, ws[i] - 6 * k, h, mix(blue, white, f));
      ui_.textLH((hits[size_t(i)].x + hits[size_t(i)].y) / 2, y, h, 24 * k, on ? UiFont::CondItalic : UiFont::CondBold, on ? mix(white, blue, f) : mix(ink, white, f), FAM[i], UiAlign::Center);
    }
    Item it;
    it.x = x; it.y = y; it.w = R + 14 * k - x; it.h = h; it.label = "family";
    auto pickF = [this](int i) { ctlFamily_ = PadFamily(std::clamp(i, 0, 2)); ctlFamilyPicked_ = true; };
    it.adjust = [this, pickF](int dd) { pickF(int(ctlFamily_) + dd); };
    it.activate = [this, pickF] { pickF((int(ctlFamily_) + 1) % 3); };
    it.clickAt = [pickF, hits](float px) { for (int i = 0; i < 3; i++) if (px >= hits[size_t(i)].x && px < hits[size_t(i)].y) pickF(i); };
    items_.push_back(it);
    if (focus_ == 0 && pageAt_ != seenPageAt_ && !resets && !explain) focus_ = 1;   // (a page opens on its first key)
    seenPageAt_ = pageAt_;
  }
  const float footH = ctlStatus_.empty() || explain ? 0.f : 34 * k;
  listTop_ = pg.y; listH_ = pg.w - footH; listRight_ = R + 36 * k;
  ui_.pushClip(rx - 40 * k, listTop_, rw + 80 * k, listH_);
  ui_.pushAlpha(0.15f + 0.85f * turn);
  float ry = listTop_ - scroll_ + (1 - turn) * 12 * k;
  const float cellW = 156 * k, cellH = 38 * k, colPad = R - cellW, colKb = colPad - 14 * k - cellW, ROW = 54 * k;
  if (!explain && !resets) {
    ui_.textLH(colKb + cellW / 2, ry, 32 * k, 23 * k, UiFont::CondItalic, blue, "Keyboard", UiAlign::Center);
    ui_.textLH(colPad + cellW / 2, ry, 32 * k, 23 * k, UiFont::CondItalic, blue, "Controller", UiAlign::Center);
    ry += 36 * k;
    for (const char* id : cp.ids) {
      size_t i = 0;
      while (i < kActionCount && std::strcmp(actionInfo(Action(i)).id, id) != 0) i++;
      if (i == kActionCount) continue;
      const ActionInfo& ai = actionInfo(Action(i));
      const int idx = int(items_.size());
      const bool foc = idx == focus_;
      const float f = focusAmt(idx, foc, 0.14f);
      if (f > 0.01f) { ui_.roundRect(rx - 20 * k + 5 * k * f, ry + 5 * k * f, rw + 40 * k, ROW, 0, vec4(0.035f, 0.055f, 0.110f, 0.30f * f)); ui_.roundRect(rx - 20 * k, ry, rw + 40 * k, ROW, 0, mix(paper, blue, f)); }
      std::string lab = kit::commas(ai.label);
      for (size_t q; (q = lab.find(" / ")) != std::string::npos;) lab.replace(q, 3, " or ");
      if (const size_t p = lab.find(" ("); p != std::string::npos) lab = lab.substr(0, p);   // (the page says where)
      const float lf = fitSize(ui_, lab, 25 * k, 20 * k, UiFont::CondBold, colKb - rx - 16 * k);
      ui_.textLH(rx, ry, ROW, lf, UiFont::CondBold, mix(ink, white, f), lab);
      const bool stick = i <= size_t(Action::Right), capKb = captureAction_ == int(i) && captureCol_ == 0, capPad = captureAction_ == int(i) && captureCol_ == 1;
      const std::string kb = capKb ? "Press a key" : prompts::keyLabel(input_.kb[i]);
      const std::string pd = stick ? "Left stick" : capPad ? "Press a button" : input_.pad[i] < 0 ? "none" : prompts::padGlyph(input_.pad[i], ctlFamily_);
      for (int c = 0; c < 2; c++) {
        const bool fixed = c == 0 ? ai.padOnly : stick, sel = foc && ctlCol_ == c && !fixed, cap = c == 0 ? capKb : capPad;
        const float cx = c == 0 ? colKb : colPad, by = ry + (ROW - cellH) / 2;
        const std::string& lbl = c == 0 ? kb : pd;
        if (fixed) { if (c == 1) ui_.textLH(cx + cellW / 2, by, cellH, 23 * k, UiFont::Cond, mix(quiet, white, f), lbl, UiAlign::Center); continue; }
        if (cap) { ui_.pushAlpha(0.7f + 0.3f * std::cos(float(t_ - captureT_) * 5.f)); keyCap(ui_, cx, by, cellH, cellW, lbl, red, white, cellW); ui_.popAlpha(); continue; }
        const vec4 ground = sel ? white : mix(ink, blueDeep, f), text = sel ? blue : white;
        const bool shape = c == 1 && ctlFamily_ == PadFamily::PlayStation && input_.pad[i] >= 0 && input_.pad[i] <= 3 && !stick;
        if (shape) { ui_.roundRect(cx, by, cellW, cellH, 0, ground); const float cu = ui_.cssU(); ui_.kc(cx + cellW / 2 - ui_.kcWidth(cu, lbl) / 2, by + (cellH - ui_.kcHeight(cu)) / 2, cu, lbl, text, vec4(0), vec4(0)); }
        else keyCap(ui_, cx, by, cellH, cellW, lbl, ground, text, cellW);
      }
      Item it;
      it.x = rx - 20 * k; it.y = ry; it.w = rw + 40 * k; it.h = ROW; it.label = std::string("bind:") + ai.id; it.inList = true;
      const bool padOnly = ai.padOnly;
      auto start = [this, i, padOnly, stick] {
        if ((ctlCol_ == 0 && padOnly) || (ctlCol_ == 1 && stick)) { ctlStatus_ = ctlCol_ == 1 ? "The left stick always moves" : "Controller only"; ctlStatusBad_ = true; return; }
        captureAction_ = int(i); captureCol_ = ctlCol_; captureT_ = t_;
        ctlStatus_ = ctlCol_ == 0 ? "Press the new key. Esc keeps the old one." : "Press the new button.";
        ctlStatusBad_ = false;
      };
      it.activate = start;
      it.clickAt = [this, start, colKb, colPad, cellW](float px) {
        if (px >= colKb && px <= colKb + cellW) ctlCol_ = 0; else if (px >= colPad && px <= colPad + cellW) ctlCol_ = 1; else return;
        start();
      };
      items_.push_back(it);
      ry += ROW + 3 * k;
    }
  } else if (resets) {
    auto reset = [this](int c) {
      for (size_t i = 0; i < kActionCount; i++) { if (c == 0) input_.kb[i] = Input::defaultKey(Action(i)); else input_.pad[i] = Input::defaultPad(Action(i)); }
      ctlStatus_ = c == 0 ? "The keyboard is as it came." : "The controller is as it came.";
      ctlStatusBad_ = false;
      storeBinds();
    };
    ry += 8 * k;
    ry += para(ui_, rx, ry, rw * 0.8f, 26 * k, 34 * k, UiFont::Cond, ink, "All keys or all buttons back to how the game came.") + 22 * k;
    const float by = ry, bw = std::min(280 * k, rw * 0.44f);
    // (one row of two, as the keys and the column always were: left / right picks, Enter does it)
    const int idx = int(items_.size());
    const bool foc = idx == focus_;
    for (int c = 0; c < 2; c++) {
      const float bx = rx + float(c) * (bw + 18 * k);
      const bool sel = foc && ctlCol_ == c;
      if (sel) shadow(ui_, bx, by - 3 * k, bw, 60 * k, k, 0.9f);
      ui_.roundRect(bx, by - (sel ? 3 * k : 0), bw, 60 * k, 0, sel ? blue : ink);
      ui_.textLH(bx + bw / 2, by - (sel ? 3 * k : 0), 60 * k, 28 * k, UiFont::CondBold, white, c ? "Reset the controller" : "Reset the keyboard", UiAlign::Center);
    }
    Item it;
    it.x = rx; it.y = by; it.w = 2 * bw + 18 * k; it.h = 60 * k; it.label = "resets"; it.inList = true;
    it.adjust = [this](int dd) { ctlCol_ = dd < 0 ? 0 : 1; };
    it.activate = [this, reset] { reset(ctlCol_); };
    it.clickAt = [this, reset, x1 = rx + bw + 9 * k](float px) { ctlCol_ = px >= x1 ? 1 : 0; reset(ctlCol_); };
    items_.push_back(it);
    ry += 60 * k;
  } else {
    // what each key does while you ski, fly or drive: the keys themselves, then the words
    using Keys = std::vector<std::string>;
    auto K = [&](Action act) { return prompts::bindLabel(input_, act, false, ctlFamily_); };
    auto P = [&](Action act) { return prompts::bindLabel(input_, act, true, ctlFamily_); };
    struct Row { Keys k, p; std::string what; };
    const Keys steerK = {K(Action::Left), K(Action::Right)}, steerP = {"L stick"};
    struct Group { const char* title; std::vector<Row> rows; };
    const std::vector<Group> groups = page_ == 5 ? std::vector<Group>{
      {"On the snow", {{{"Mouse"}, {"R stick"}, "Look around"}, {steerK, steerP, "Steer"}, {{K(Action::Forward)}, {P(Action::Forward)}, "Pole on, then tuck"}, {{K(Action::Back)}, {P(Action::Brake)}, "Brake"},
                       {{K(Action::Back), "+", K(Action::Left), K(Action::Right)}, {P(Action::Brake), "+", "L stick"}, "Skid turn"}, {{K(Action::Jump)}, {P(Action::Jump)}, "Hold, let go: jump"}, {{K(Action::Lights)}, {P(Action::Lights)}, "Helmet lamp, at night"}, {{K(Action::Unstuck)}, {P(Action::Unstuck)}, "Back to the piste"}}},
      {"In the air", {{steerK, steerP, "Spin"}, {{K(Action::Forward)}, {P(Action::Forward)}, "Front flip"}, {{K(Action::Back)}, {P(Action::Back)}, "Back flip"}, {{K(Action::Sprint)}, {P(Action::Sprint)}, "Grab"}}}}
      : std::vector<Group>{
      {"", {{{K(Action::Forward)}, {P(Action::Forward)}, "Accelerate"}, {{K(Action::Back)}, {P(Action::Back), P(Action::Brake)}, "Brake, then reverse"}, {steerK, steerP, "Steer"}, {{K(Action::Jump)}, {P(Action::Jump)}, "Handbrake"},
            {{K(Action::Horn)}, {P(Action::Horn)}, "Horn"}, {{K(Action::LookBack)}, {P(Action::LookBack)}, "Look back"}, {{K(Action::Lights)}, {P(Action::Lights)}, "Lights"},
            {{K(Action::View)}, {P(Action::View)}, "Behind the car or at the wheel"}, {{K(Action::Skis)}, {P(Action::Skis)}, "At the wheel: next screen page"}, {{K(Action::Interact)}, {P(Action::Interact)}, "Get out"}, {{K(Action::Unstuck)}, {P(Action::Unstuck)}, "Unstuck"},
            {{K(Action::Furnish)}, {P(Action::Furnish)}, "Back on its wheels"}}}};
    size_t nr = 0;
    for (const Group& g : groups) nr += g.rows.size();
    const float headH = 40 * k, rh = std::clamp((listH_ - headH * (page_ == 5 ? 2.f : 0.f)) / float(nr), 34 * k, 44 * k), ch = 30 * k, c1 = rx + rw * 0.46f, c2 = rx + rw * 0.74f;
    auto caps = [&](float x, float y, const Keys& ks) {
      for (const std::string& q : ks) {
        if (q == "+") x += ui_.textLH(x, y, ch, 24 * k, UiFont::CondBold, ink, "+") + 6 * k;
        else if (ui_.kcWidth(1, q) > 0 && ctlFamily_ == PadFamily::PlayStation && q.size() == 3 && static_cast<unsigned char>(q[0]) == 0xE2) { const float cu = ui_.cssU(), w = std::max(ch, ui_.kcWidth(cu, q)); ui_.roundRect(x, y, w, ch, 0, ink); ui_.kc(x + (w - ui_.kcWidth(cu, q)) / 2, y + (ch - ui_.kcHeight(cu)) / 2, cu, q, white, vec4(0), vec4(0)); x += w + 6 * k; }
        else x += keyCap(ui_, x, y, ch, ch, q, ink, white) + 6 * k;
      }
    };
    for (const Group& g : groups) {
      if (g.title[0]) { ui_.textLH(rx, ry, headH, 28 * k, UiFont::CondItalic, blue, g.title); ry += headH; }
      for (const Row& r : g.rows) {
        ui_.textLH(rx, ry, rh, 25 * k, UiFont::CondBold, ink, uiw::ellipsis(ui_, r.what, 25 * k, UiFont::CondBold, c1 - rx - 10 * k));
        caps(c1, ry + (rh - ch) / 2, r.k);
        caps(c2, ry + (rh - ch) / 2, r.p);
        ry += rh;
      }
    }
  }
  ui_.popAlpha();
  ui_.popClip();
  contentH_ = ry + scroll_ - listTop_;
  if (contentH_ <= listH_ + 8 * k) contentH_ = listH_;
  drawScrollbar();
  revealFocus(6 * k);
  if (footH > 0) ui_.textLH(rx, pg.y + pg.w - footH + 6 * k, footH, 23 * k, UiFont::CondBold, ctlStatusBad_ ? red : ink, uiw::ellipsis(ui_, ctlStatus_, 23 * k, UiFont::CondBold, rw));
  if (explain) footKeys({{"tabs", "Page"}, {"esc", "Back"}});
  else footKeys({{"updown", "Choose"}, {"leftright", "Keyboard or controller"}, {"enter", "Change"}, {"tabs", "Page"}, {"esc", "Back"}});
}

// ---------------------------------------------------------------- the dialog: what they say, and your answers as tickets
void Menus::scrDialog() {
  const float k = unit(ui_), W = float(ui_.width()), H = float(ui_.height());
  const float in = settle(t_ - enterT_, 0.22);
  std::vector<size_t> main, second;
  for (size_t i = 0; i < dialog_.options.size(); i++) (dialog_.options[i].secondary ? second : main).push_back(i);
  // at the right: whoever speaks stands at the left of the picture
  const float w = std::min(600 * k, W - 80 * k), x = std::round(W - 48 * k - w + (1 - in) * 50 * k), pad = 28 * k;
  std::string title = dialog_.title;
  const float headH = 62 * k, headF = fitSize(ui_, title, 44 * k, 28 * k, UiFont::CondHeavy, w - 90 * k);
  float sayF = 28 * k, sayL = 36 * k;
  std::vector<std::string> say;
  auto wrapSay = [&] {
    say.clear();
    size_t a = 0;
    while (a <= dialog_.say.size() && !dialog_.say.empty()) {
      const size_t e = std::min(dialog_.say.find('\n', a), dialog_.say.size());
      for (std::string& l : uiw::wrap(ui_, commas(dialog_.say.substr(a, e - a)), sayF, UiFont::Cond, w - 2 * pad)) say.push_back(std::move(l));
      a = e + 1;
    }
  };
  wrapSay();
  if (say.size() > 5) { sayF = 23 * k; sayL = 29 * k; wrapSay(); }
  // the tickets' heights: with a second line under the name, or without
  const float gap = 11 * k, secH = second.empty() ? 0 : 56 * k + 18 * k, bottom = H - 40 * k - 20 * k;
  const float sheetH = headH + (say.empty() ? 14 * k : 22 * k + sayL * float(say.size()) + 20 * k);
  float full = 0;
  auto rowH = [&](const DialogOption& o) { return (o.sub.empty() && o.price < 0 && o.state.empty() ? 62 : 86) * k; };
  for (size_t i : main) full += rowH(dialog_.options[i]) + gap;
  full = std::max(0.f, full - gap);
  const float tabsH = dialog_.tabs.empty() ? 0 : 52 * k;
  const float room = std::max(90 * k, bottom - 34 * k - sheetH - 18 * k - tabsH - secH), vis = std::min(full, room);
  const float total = sheetH + 18 * k + tabsH + vis + secH;
  float y = std::round(std::max(34 * k, std::min((H - 40 * k - total) * 0.42f, bottom - total)));
  // -- the sheet with the line
  sheet(ui_, x, y, w, sheetH, k, white, 1.4f);
  const float hb = ui_.textWidth(title, headF, UiFont::CondHeavy, -0.005f) + 2 * pad, hl = headH * uiw::LEAN;
  ui_.polyAA({vec2(x, y), vec2(x + std::min(w, hb + hl), y), vec2(x + std::min(w, hb), y + headH), vec2(x, y + headH)}, blue);
  ui_.textLH(x + pad, y, headH, headF, UiFont::CondHeavy, white, title, UiAlign::Left, -0.005f);
  if (!dialog_.kicker.empty()) {
    std::string kk = dialog_.kicker;
    if (const size_t p = kk.find(" \xC2\xB7 "); p != std::string::npos) kk = kk.substr(0, p);
    const float avail = w - hb - hl - pad - 12 * k;
    if (uiw::lower(kk) != uiw::lower(dialog_.title) && avail > 70 * k) ui_.textLH(x + w - pad, y, headH, 23 * k, UiFont::Cond, quiet, uiw::ellipsis(ui_, kk, 23 * k, UiFont::Cond, avail), UiAlign::Right);
  }
  {
    float ly = y + headH + 22 * k;
    for (const std::string& l : say) { ui_.textLH(x + pad, ly, sayL, sayF, UiFont::Cond, ink, l); ly += sayL; }
  }
  y += sheetH + 18 * k;
  if (tabsH > 0) {
    float tx = x;
    for (size_t i = 0; i < dialog_.tabs.size(); i++) {
      const std::string t = kit::word(dialog_.tabs[i]);
      const float tw = ui_.textWidth(t, 25 * k, UiFont::CondItalic) + 30 * k;
      const bool on = int(i) == dialog_.tab;
      slant(ui_, tx + 4 * k, y, tw - 6 * k, 40 * k, on ? blue : white);
      ui_.textLH(tx + tw / 2, y, 40 * k, 25 * k, UiFont::CondItalic, on ? white : ink, t, UiAlign::Center);
      tx += tw;
    }
    y += tabsH;
  }
  // -- the answers
  auto choose = [this](size_t oi) {
    DialogOption o = dialog_.options[oi];
    if (o.disabled) return;
    const bool keep = dialog_.keepOpen && !o.secondary;
    if (!keep) close();
    if (o.act) o.act();
    if (keep && screen_ == Screen::Dialog && dialog_.rebuild) dialog_.rebuild(dialog_);
  };
  listTop_ = y - 4 * k; listH_ = vis + 8 * k; listRight_ = x + w + 18 * k; contentH_ = full + 8 * k;
  const bool scrolls = contentH_ > listH_ + 1;
  ui_.pushClip(0, scrolls ? listTop_ : 0, W, scrolls ? listH_ : H);
  float oy = y - scroll_;
  for (size_t n = 0; n < main.size(); n++) {
    const size_t oi = main[n];
    const DialogOption& o = dialog_.options[oi];
    const float h = rowH(o);
    const int idx = int(items_.size());
    const bool foc = idx == focus_;
    Item it;
    it.x = x; it.y = oy; it.w = w; it.h = h; it.label = o.label; it.inList = true;
    it.activate = [choose, oi] { choose(oi); };
    items_.push_back(it);
    const float f = o.disabled ? 0.f : focusAmt(idx, foc, 0.14f), ty0 = oy;
    oy += h + gap;
    if (ty0 + h < listTop_ - 20 * k || ty0 > listTop_ + listH_ + 20 * k) continue;
    const float e = settle(t_ - enterT_ - 0.05 - 0.035 * double(n), 0.18);
    const float tx = x - 16 * k * f + (1 - e) * 40 * k;
    ui_.pushAlpha(e);
    const std::string state = kit::word(uiw::upper(o.state));
    const bool freeIt = o.price == 0 && state.empty(), priced = o.price > 0 && state.empty(), right = freeIt || priced || !state.empty();
    const bool shortMoney = o.disabled && priced && save_.money < o.price;
    std::string pr = freeIt ? "Free" : priced ? dollars(o.price) : state;
    const float pf = right ? fitSize(ui_, pr, (priced || freeIt ? 46 : 28) * k, 20 * k, priced || freeIt ? UiFont::CondHeavy : UiFont::CondItalic, 170 * k) : 0;
    const float prW = right ? std::max(132 * k, ui_.textWidth(pr, pf, priced || freeIt ? UiFont::CondHeavy : UiFont::CondItalic) + 44 * k) : 0, cut = right ? w - prW : 0;
    const vec4 ground = o.disabled ? kraft : mix(white, red, f), c1 = o.disabled ? quiet : mix(ink, white, f), c2 = mix(quiet, white, f);
    ticket(ui_, tx, ty0, w, h, cut, k, ground, 0.9f + 0.4f * f);
    if (right) {
      perforationV(ui_, tx + cut, ty0 + 14 * k, ty0 + h - 14 * k, k, o.disabled ? alpha(ink, 0.4f) : mix(alpha(ink, 0.4f), alpha(white, 0.9f), f));
      const vec4 pc = o.disabled ? (shortMoney ? red : quiet) : mix(freeIt || !state.empty() ? green : ink, white, f);
      ui_.textLH(tx + cut + prW / 2, ty0, h, pf, priced || freeIt ? UiFont::CondHeavy : UiFont::CondItalic, pc, pr, UiAlign::Center);
    }
    float lx = tx + pad;
    if (o.swatch) {   // (a cloth sample: two colours, cut across)
      const float s = 44 * k, sy = ty0 + (h - s) / 2;
      ui_.roundRect(lx, sy, s, s, 0, ui_color::hex(o.swatch));
      if (o.swatch2 && o.swatch2 != o.swatch) ui_.polyAA({vec2(lx + s, sy), vec2(lx + s, sy + s), vec2(lx, sy + s)}, ui_color::hex(o.swatch2));
      lx += s + 16 * k;
    }
    const float avail = tx + (right ? cut : w) - 18 * k - lx;
    std::string lab = commas(o.label), sub = shortMoney ? "You have " + dollars(save_.money) : commas(o.sub);
    if (!sub.empty()) sub[0] = char(std::toupper(static_cast<unsigned char>(sub[0])));
    const float lf = fitSize(ui_, lab, 34 * k, 25 * k, UiFont::CondHeavy, avail);
    if (sub.empty()) ui_.textLH(lx, ty0, h, lf, UiFont::CondHeavy, c1, lab);
    else {
      ui_.textLH(lx, ty0 + h / 2 - 34 * k, 38 * k, lf, UiFont::CondHeavy, c1, lab);
      ui_.textLH(lx, ty0 + h / 2 + 4 * k, 26 * k, 22 * k, UiFont::Cond, c2, uiw::ellipsis(ui_, sub, 22 * k, UiFont::Cond, avail));
    }
    ui_.popAlpha();
  }
  ui_.popClip();
  drawScrollbar();
  revealFocus(10 * k);
  // -- no, thank you
  float fx = x;
  const float fy = y + vis + 18 * k;
  for (size_t oi : second) {
    const DialogOption& o = dialog_.options[oi];
    const float bw = std::max(150 * k, ui_.textWidth(o.label, 27 * k, UiFont::CondBold) + 48 * k);
    plate(fx, fy, bw, 56 * k, 27 * k, o.label, o.label, [choose, oi] { choose(oi); }, false, o.disabled);
    fx += bw + 14 * k;
  }
  std::vector<std::pair<std::string, std::string>> ks;
  if (items_.size() > 1) ks.push_back({"updown", "Choose"});
  if (!dialog_.tabs.empty()) ks.push_back({"tabs", "Rack"});
  if (!items_.empty()) ks.push_back({"enter", "Take it"});
  ks.push_back({"esc", "Close"});
  footKeys(ks);
}

// ---------------------------------------------------------------- CONFIRM
void Menus::scrConfirm() {
  const float k = unit(ui_), W = float(ui_.width()), H = float(ui_.height()), w = std::min(640 * k, W - 60 * k), h = 318 * k, x = (W - w) / 2, y = (H - 40 * k - h) / 2;
  const float in = settle(t_ - enterT_, 0.2);
  ui_.pushAlpha(in);
  {
    Tilt t(ui_, W / 2, y, -1.0f - (1 - in) * 2);
    sheet(ui_, x, y, w, h, k, white, 1.6f);
  }
  ui_.textLH(x + 40 * k, y + 32 * k, 66 * k, 60 * k, UiFont::CondHeavy, ink, "Are you sure?");
  para(ui_, x + 40 * k, y + 106 * k, w - 80 * k, 26 * k, 34 * k, UiFont::Cond, ink, confirmText_, 3);
  plate(x + 40 * k, y + h - 98 * k, 230 * k, 64 * k, 30 * k, "No, keep it", "NO, KEEP IT", [this] { open(confirmBack_, -1); }, false);
  plate(x + 290 * k, y + h - 98 * k, w - 330 * k, 64 * k, 34 * k, "Yes, start over", "YES, RESET", [this] { auto f = confirmYes_; if (f) f(); }, true);
  ui_.popAlpha();
  footKeys({{"leftright", "Choose"}, {"enter", "Do it"}, {"esc", "Back"}});
}

} // namespace sl
