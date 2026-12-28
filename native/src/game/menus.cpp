#include "game/menus.h"
#include "game/uikit.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl {
using namespace ui_color;
using platform::Key;
using platform::PadFamily;

namespace {
std::string upper(const std::string& s) { return uiw::upper(s); }   // (ä ö ü too: Sonnenkopf HÜTTE)

} // namespace

// ---------------------------------------------------------------- input
UiNav NavBuilder::build(const platform::Events& ev, platform::Platform& p, const Input& in, double now) {
  UiNav n;
  auto pressed = [&](Key k) { return std::find(ev.pressed.begin(), ev.pressed.end(), k) != ev.pressed.end(); };
  auto repeated = [&](Key k) { return std::find(ev.repeated.begin(), ev.repeated.end(), k) != ev.repeated.end(); };
  auto kp = [&](Key a, Key b) { return pressed(a) || pressed(b) || repeated(a) || repeated(b); };
  n.up = kp(Key::ArrowUp, Key::KeyW); n.down = kp(Key::ArrowDown, Key::KeyS);
  n.left = kp(Key::ArrowLeft, Key::KeyA); n.right = kp(Key::ArrowRight, Key::KeyD);
  n.confirm = pressed(Key::Enter) || pressed(Key::Space);
  n.cancel = pressed(Key::Escape) || pressed(Key::Backspace);
  n.menu = pressed(Key::Escape);
  n.tabPrev = pressed(Key::KeyQ); n.tabNext = pressed(Key::KeyE);
  n.keys = ev.pressed;
  n.text = ev.text;
  n.wheel = ev.wheel;
  n.mouse = vec2(ev.mouseX, ev.mouseY);
  n.mouseMoved = ev.mouseMoved;
  n.click = (ev.mousePressed & 1) != 0;
  n.mouseDown = (ev.mouseButtons & 1) != 0;
  n.rightClick = (ev.mousePressed & 2) != 0;
  n.usingPad = in.usingGamepad();
  bool kz = p.keyDown(Key::KeyE) || p.keyDown(Key::BracketRight), ko = p.keyDown(Key::KeyQ) || p.keyDown(Key::BracketLeft);
  n.zoomIn = kz ? 1.f : 0.f; n.zoomOut = ko ? 1.f : 0.f;
  if (in.padConnected()) {
    const auto& g = in.padState();
    PadFamily f = in.padFamily();
    for (int b = 0; b < platform::kPadButtons; b++) if (in.padPressed(b)) { n.padButton = b; break; }
    if (in.padPressed(prompts::confirmButton(f))) n.confirm = true;
    if (in.padPressed(prompts::backButton(f))) n.cancel = true;
    if (in.padPressed(9)) n.menu = n.cancel = true;   // (Menu / Options / +: back out, resume from the pause menu)
    if (in.padPressed(4)) n.tabPrev = true;
    if (in.padPressed(5)) n.tabNext = true;
    n.stickL = vec2(g.leftX, g.leftY);
    n.stickR = vec2(g.rightX, g.rightY);
    n.zoomIn = std::max(n.zoomIn, g.buttons[7]);
    n.zoomOut = std::max(n.zoomOut, g.buttons[6]);
    // the D-pad and the left stick step through lists, repeating while held (0.38 s, then every 0.09 s)
    bool held[4] = {g.buttons[12] > 0.5f || g.leftY < -0.55f, g.buttons[13] > 0.5f || g.leftY > 0.55f,
                    g.buttons[14] > 0.5f || g.leftX < -0.55f, g.buttons[15] > 0.5f || g.leftX > 0.55f};
    bool* out[4] = {&n.up, &n.down, &n.left, &n.right};
    for (int d = 0; d < 4; d++) {
      if (!held[d]) { heldSince_[d] = -1; continue; }
      if (heldSince_[d] < 0) { heldSince_[d] = now; lastRep_[d] = now; *out[d] = true; }
      else if (now - heldSince_[d] > 0.38 && now - lastRep_[d] > 0.09) { lastRep_[d] = now; *out[d] = true; }
    }
  }
  return n;
}

// ---------------------------------------------------------------- navigation
void Menus::open(Screen s, int dir) {
  if (s == Screen::Showcase && hooks.showcase) hooks.showcase(true);
  else if (screen_ == Screen::Showcase && s != Screen::Showcase && hooks.showcase) hooks.showcase(false);
  if (s == Screen::Main) inGame = false;
  screen_ = s;
  dir_ = dir;
  focus_ = 0; focusPrev_ = -1;
  if (dir > 0) page_ = 0;
  pageAt_ = -10; pendingLabel_.clear(); tabs_.clear();
  selRow_ = -1;
  focA_.clear();
  scroll_ = scrollTarget_ = 0;
  focusScroll_ = true;
  thumbDrag_ = false;
  enterT_ = t_;
  // opened by the game (Esc / Menu -> PAUSE, E -> a shop) rather than from inside frame(): the key or button that
  // opened it is still in this frame's UiNav, and must not also act on the new screen (Esc would resume the pause
  // menu it just opened: the pause menu never stayed open)
  if (!inFrame_) freshOpen_ = true;
  captureAction_ = -1;
  ctlStatus_.clear();
  if (s == Screen::Showcase) chi_ = save_.character == "skier_red" ? 0 : 1;
  if (s == Screen::Multiplayer && mp.opened) mp.opened();
  if (s == Screen::Settings) {
    // start on the first row, the quality row
    focus_ = 0;
  }
}
void Menus::close() {
  if (screen_ == Screen::Showcase && hooks.showcase) hooks.showcase(false);
  screen_ = Screen::None;
  items_.clear();
}
void Menus::openDialog(Dialog d) {
  dialog_ = std::move(d);
  if (dialog_.rebuild) dialog_.rebuild(dialog_);
  open(Screen::Dialog);
}

void Menus::openCustom(CustomFrame frame, std::string name) {
  custom_ = std::move(frame);
  customFocusLabel = nullptr;
  customName_ = std::move(name);
  customFocus.clear();
  open(Screen::Custom);
}

void Menus::setFocus(int i) {
  int n = int(items_.size());
  if (!n) { focus_ = 0; return; }
  focus_ = ((i % n) + n) % n;
}

std::string Menus::focusedLabel() const {
  if (screen_ == Screen::Custom) return customFocus;
  if (!pendingLabel_.empty()) return pendingLabel_;
  return focus_ >= 0 && focus_ < int(items_.size()) ? items_[size_t(focus_)].label : "";
}
bool Menus::focusLabel(const std::string& label) {
  if (screen_ == Screen::Custom) return customFocusLabel && customFocusLabel(label);
  for (size_t i = 0; i < items_.size(); i++) if (items_[i].label == label) { focus_ = int(i); focusScroll_ = true; return true; }
  if (const int p = pageOf(label); p >= 0) { page_ = p; pageAt_ = t_; pendingLabel_ = label; return true; }   // (on another page of the booklet)
  return false;
}

void Menus::back() {
  const char* from = screen_ == Screen::Controls ? "CONTROLS" : screen_ == Screen::Stats ? "STATS" : screen_ == Screen::Settings ? "SETTINGS" : "";
  switch (screen_) {
    case Screen::PlayMode: open(Screen::Main, -1); break;
    case Screen::Showcase: open(inGame ? Screen::Settings : Screen::PlayMode, -1); break;
    case Screen::Controls: open(ctlBack_ != Screen::None ? ctlBack_ : inGame ? Screen::Pause : Screen::Main, -1); break;
    case Screen::Stats: case Screen::Settings: open(inGame ? Screen::Pause : Screen::Main, -1); break;
    case Screen::Pause: if (hooks.resume) hooks.resume(); break;
    case Screen::Dialog: close(); break;
    case Screen::Confirm: open(confirmBack_, -1); break;
    case Screen::Multiplayer: if (mp.closed) mp.closed(); open(Screen::PlayMode, -1); break;
    default: break;
  }
  if (screen_ == Screen::Pause && *from) pendingLabel_ = from;   // (back on the signpost: at the sign you came from)
}

void Menus::handle(const UiNav& nav) {
  int n = int(items_.size());
  auto hit = [&](vec2 m) -> int {
    for (int i = n - 1; i >= 0; i--) {
      const Item& it = items_[size_t(i)];
      if (m.x >= it.x && m.x <= it.x + it.w && m.y >= it.y && m.y <= it.y + it.h) {
        if (it.inList && (m.y < listTop_ || m.y > listTop_ + listH_)) continue;   // (scrolled out of the list)
        return i;
      }
    }
    return -1;
  };
  // the list's scrollbar (style.css .set-scroll: a thin thumb down the right edge): drag it, or click the track to page
  float maxScroll = std::max(0.f, contentH_ - listH_);
  if (listH_ > 0 && maxScroll > 0) {
    float d = ui_.dpr(), tx = listRight_ - 8 * u_;
    float th = std::max(24 * d, listH_ * listH_ / contentH_), ty = listTop_ + (listH_ - th) * (scroll_ / maxScroll);
    bool onTrack = nav.mouse.x >= tx - 4 * d && nav.mouse.x <= listRight_ + 4 * d && nav.mouse.y >= listTop_ && nav.mouse.y <= listTop_ + listH_;
    if (nav.click && onTrack) {
      if (nav.mouse.y >= ty && nav.mouse.y <= ty + th) { thumbDrag_ = true; thumbGrabY_ = nav.mouse.y; thumbGrabScroll_ = scroll_; }
      else scrollTarget_ = std::clamp(scrollTarget_ + (nav.mouse.y < ty ? -listH_ : listH_) * 0.9f, 0.f, maxScroll);
      return;
    }
    if (thumbDrag_) {
      if (!nav.mouseDown) thumbDrag_ = false;
      else { scrollTarget_ = scroll_ = std::clamp(thumbGrabScroll_ + (nav.mouse.y - thumbGrabY_) * (maxScroll / std::max(1.f, listH_ - th)), 0.f, maxScroll); return; }
    }
  } else thumbDrag_ = false;
  // the wheel / trackpad (SDL's precise delta: a wheel notch is 1, a trackpad gives fractions) scrolls the list; the
  // focus stays where it is (a hover does not pull the list back)
  if (nav.wheel != 0 && screen_ == Screen::Controls && nav.mouse.x >= refX_) refScrollT_ = std::clamp(refScrollT_ - nav.wheel * 48 * u_, 0.f, refMax_);
  else if (nav.wheel != 0 && listH_ > 0) scrollTarget_ = std::clamp(scrollTarget_ - nav.wheel * 48 * u_, 0.f, maxScroll);
  // Page Up / Page Down a screenful, Home / End to the ends (every scrolling list: SETTINGS, CONTROLS, the dialogs' lists)
  if (listH_ > 0 && maxScroll > 0) for (Key k : nav.keys) {
    if (k == Key::PageUp) scrollTarget_ = std::clamp(scrollTarget_ - listH_ * 0.9f, 0.f, maxScroll);
    else if (k == Key::PageDown) scrollTarget_ = std::clamp(scrollTarget_ + listH_ * 0.9f, 0.f, maxScroll);
    else if (k == Key::Home) scrollTarget_ = 0;
    else if (k == Key::End) scrollTarget_ = maxScroll;
  }
  if (nav.mouse.x >= 0 && (nav.mouseMoved || nav.click)) { int h = hit(nav.mouse); if (h >= 0 && !items_[size_t(h)].disabled) focus_ = h; }
  if (nav.click && nav.mouse.x >= 0) {
    int h = hit(nav.mouse);
    if (h >= 0 && !items_[size_t(h)].disabled) {
      Item it = items_[size_t(h)];
      if (it.clickAt) it.clickAt(nav.mouse.x);
      else if (it.activate) it.activate();
      return;
    }
  }
  if (!n) { if (nav.cancel) back(); return; }
  focus_ = std::clamp(focus_, 0, n - 1);
  if (selRow_ >= 0) {   // a select is open: left / right move its cursor, A sets the option, B (or up / down) closes it
    if (selRow_ >= n || !items_[size_t(selRow_)].pick || nav.click) { selRow_ = -1; }
    else {
      const Item& it = items_[size_t(selRow_)];
      if (nav.left) selCur_ = (selCur_ + it.optCount - 1) % it.optCount;
      else if (nav.right) selCur_ = (selCur_ + 1) % it.optCount;
      else if (nav.confirm) { auto f = it.pick; int c = selCur_; selRow_ = -1; f(c); }
      else if (nav.cancel || nav.up || nav.down) selRow_ = -1;
      return;
    }
  }
  auto move = [&](int d) {
    int i = focus_;
    for (int k = 0; k < n; k++) { i = ((i + d) % n + n) % n; if (!items_[size_t(i)].disabled) break; }
    focus_ = i;
    focusScroll_ = true;
  };
  if (nav.up) move(-1);
  else if (nav.down) move(1);
  else if (nav.left || nav.right) {
    const Item& it = items_[size_t(focus_)];
    if (it.adjust) { auto f = it.adjust; f(nav.left ? -1 : 1); }
    else move(nav.left ? -1 : 1);
  } else if (nav.confirm) {
    const Item& it = items_[size_t(focus_)];
    if (!it.disabled && it.activate) { auto f = it.activate; f(); }
  } else if (nav.cancel) back();
}

// ---------------------------------------------------------------- drawing helpers
void Menus::drawShade(int mode) {
  // style.css .shade-left / .shade-full / .shade-show (and #menu.paused .shade-left): gradients of rgb(4, 14, 34)
  float W = float(ui_.width()), H = float(ui_.height());
  auto stops = [](float t, std::initializer_list<std::pair<float, float>> st) {
    float prevT = 0, prevA = st.begin()->second;
    for (auto& [pt, pa] : st) { if (t <= pt) return pt > prevT ? prevA + (pa - prevA) * (t - prevT) / (pt - prevT) : pa; prevT = pt; prevA = pa; }
    return prevA;
  };
  if (mode == 1) {   // full: radial (ellipse 80% 70% at 50% 56%) .12 -> .58, + bottom .45 -> 0 at 40%
    ui_.gradientGrid(0, 0, W, H, 24, 18, [&](float fx, float fy) {
      float rx = (fx - 0.5f) / 0.8f, ry = (fy - 0.56f) / 0.7f;
      // (the ending shape reaches the farthest corner: the gradient ray is normalised to it)
      float far = std::sqrt((0.5f / 0.8f) * (0.5f / 0.8f) + (0.56f / 0.7f) * (0.56f / 0.7f));
      float r = std::min(1.f, std::sqrt(rx * rx + ry * ry) / far);
      float a1 = 0.12f + (0.58f - 0.12f) * r, a2 = stops(1 - fy, {{0, 0.45f}, {0.4f, 0}});
      return vec4(vec3(shade), a1 + a2 * (1 - a1));
    });
  } else if (mode == 2) {   // show: left .66 / .24 at 36% / 0 at 54%, + bottom .42 -> 0 at 32%
    ui_.gradientGrid(0, 0, W, H, 24, 12, [&](float fx, float fy) {
      float a1 = stops(fx, {{0, 0.66f}, {0.36f, 0.24f}, {0.54f, 0}}), a2 = stops(1 - fy, {{0, 0.42f}, {0.32f, 0}});
      return vec4(vec3(shade), a1 + a2 * (1 - a1));
    });
  } else if (mode == 3) {   // paused: .72 / .38 at 45% / rgba(0,0,0,.08) from 72%
    ui_.gradientGrid(0, 0, W, H, 24, 1, [&](float fx, float) {
      float al = stops(fx, {{0, 0.72f}, {0.45f, 0.38f}, {0.72f, 0.08f}});
      vec3 c = fx < 0.45f ? vec3(shade) : glm::mix(vec3(shade), vec3(0), std::clamp((fx - 0.45f) / 0.27f, 0.f, 1.f));
      return vec4(c, al);
    });
  } else {           // left: .6 / .2 at 44% / 0 at 66%
    ui_.gradientGrid(0, 0, W, H, 24, 1, [&](float fx, float) { return vec4(vec3(shade), stops(fx, {{0, 0.6f}, {0.44f, 0.2f}, {0.66f, 0}})); });
  }
}

void Menus::drawLogo(bool big) {
  // .menu-logo (main / pause): white Barlow 700, SKI 42u (letter-spacing 0.5em) over LEGACY 104u, line-height 0.85,
  // text-shadow 0 6u 30u rgba(0,0,0,.45); elsewhere the .menu-mark top right (SKI 17u, LEGACY 38u, opacity 0.92)
  const vec4 sh = a(hex(0x000000), 0.45f);
  if (big) {
    float x = 72 * u_, y = 50 * u_, s1 = 42 * u_, s2 = 104 * u_;
    float y2 = y + s1 * 0.85f;
    ui_.textShadow(x, y + (s1 * 0.85f - ui_.lineHeight(s1, UiFont::CondBold)) / 2, s1, UiFont::CondBold, "SKI", UiAlign::Left, 0.5f, 0, 6 * u_, 30 * u_, sh);
    ui_.textShadow(x, y2 + (s2 * 0.85f - ui_.lineHeight(s2, UiFont::CondBold)) / 2, s2, UiFont::CondBold, "LEGACY", UiAlign::Left, 0.03f, 0, 6 * u_, 30 * u_, sh);
    ui_.textLH(x, y, s1 * 0.85f, s1, UiFont::CondBold, white, "SKI", UiAlign::Left, 0.5f);
    ui_.textLH(x, y2, s2 * 0.85f, s2, UiFont::CondBold, white, "LEGACY", UiAlign::Left, 0.03f);
  } else {
    float s1 = 17 * u_, s2 = 38 * u_, d = ui_.dpr();
    float w1 = ui_.textWidth("SKI", s1, UiFont::CondBold, 0.45f), w2 = ui_.textWidth("LEGACY", s2, UiFont::CondBold, 0.03f);
    float right = float(ui_.width()) - 72 * u_, x2 = right - w2, x1 = x2 - 10 * u_ - w1;
    float top = 54 * u_, lh2 = ui_.lineHeight(s2, UiFont::CondBold);
    float base = top + (lh2 - (ui_.ascent(UiFont::CondBold) - ui_.descent(UiFont::CondBold)) * s2) * 0.5f + ui_.ascent(UiFont::CondBold) * s2;
    float y1 = base - ui_.ascent(UiFont::CondBold) * s1 - (ui_.lineHeight(s1, UiFont::CondBold) - (ui_.ascent(UiFont::CondBold) - ui_.descent(UiFont::CondBold)) * s1) * 0.5f;
    ui_.textShadow(x1, y1, s1, UiFont::CondBold, "SKI", UiAlign::Left, 0.45f, 0, 2 * d, 14 * d, sh);
    ui_.textShadow(x2, top, s2, UiFont::CondBold, "LEGACY", UiAlign::Left, 0.03f, 0, 2 * d, 14 * d, sh);
    ui_.text(x1, y1, s1, UiFont::CondBold, a(white, 0.92f), "SKI", UiAlign::Left, 0.45f);
    ui_.text(x2, top, s2, UiFont::CondBold, a(white, 0.92f), "LEGACY", UiAlign::Left, 0.03f);
  }
}

void Menus::drawHints(const std::vector<std::pair<std::string, std::string>>& hints) {
  // .menu-foot: left / right 72u, bottom 30u; 600 t-xs Inter, white .85, text-shadow 0 1px 6px rgba(0,0,0,.5); each
  // hint a .kc (outlined in the text colour) and its label (letter-spacing 0.1em, uppercase), 22u apart; the credit right
  const float d = ui_.dpr(), fs = std::max(11 * d, 11 * u_), kh = ui_.kcHeight(u_);
  const vec4 col = a(white, 0.85f), shc = a(hex(0x000000), 0.5f);
  float cy = float(ui_.height()) - 30 * u_ - kh / 2, x = 72 * u_, ty = cy - ui_.lineHeight(fs, UiFont::BodySemi) / 2;
  float gap = std::max(4 * d, 6 * u_);
  for (const auto& [k, label] : hints) {
    if (input_.usingGamepad() && (label.rfind("Drag", 0) == 0 || label.rfind("Click", 0) == 0)) continue;
    std::vector<std::string> caps;
    bool pad = input_.usingGamepad();
    if (k == "updown") { if (pad) caps = {prompts::K(input_, "updown")}; else caps = {"\xE2\x86\x91", "\xE2\x86\x93"}; }
    else if (k == "leftright") { if (pad) caps = {prompts::K(input_, "leftright")}; else caps = {"\xE2\x86\x90", "\xE2\x86\x92"}; }
    else if (k == "enter") caps = {prompts::K(input_, "confirm")};
    else if (k == "esc") caps = {prompts::K(input_, "cancel")};
    else if (k == "tabs") caps = {pad ? std::string(prompts::padGlyph(4, input_.padFamily())) + " " + prompts::padGlyph(5, input_.padFamily()) : "Q E"};
    for (size_t i = 0; i < caps.size(); i++) x += ui_.kc(x, cy - kh / 2, u_, caps[i], col) + (i + 1 < caps.size() ? 4 * u_ : gap);
    std::string t = upper(label);
    ui_.textShadow(x, ty, fs, UiFont::BodySemi, t, UiAlign::Left, 0.1f, 0, d, 6 * d, shc);
    x += ui_.text(x, ty, fs, UiFont::BodySemi, col, t, UiAlign::Left, 0.1f) + 22 * u_;
  }
  float rx = float(ui_.width()) - 72 * u_;
  ui_.textShadow(rx, ty, fs, UiFont::BodySemi, "Icecold Studio", UiAlign::Right, 0.1f, 0, d, 6 * d, shc);
  ui_.text(rx, ty, fs, UiFont::BodySemi, col, "Icecold Studio", UiAlign::Right, 0.1f);
}

bool Menus::button(float x, float y, float minW, float h, float fs, const std::string& label, int seed, std::function<void()> act, bool disabled) {
  // .brush-btn: a 420 x 96 paint stroke stretched to the label (padding-left 46u, padding-right 66u at 82u; scaled with
  // the height for the big / small / compact sizes), italic 700 Barlow, letter-spacing 0.06em, filter: drop-shadow(0 6u
  // 14u rgba(0,0,0,.25)); focused: translateX(14u) rotate(-1deg), the stroke scaleX(1.05), a red bar at -16u
  int idx = int(items_.size());
  bool foc = idx == focus_;
  float k = h / (82 * u_);
  float padL = (h > 95 * u_ ? 46 : h < 64 * u_ ? 38 : h < 76 * u_ && h > 72 * u_ ? 40 : 46) * u_;
  float padR = (h > 95 * u_ ? 80 : h < 64 * u_ ? 50 : 66 * std::min(1.f, k)) * u_;
  (void)k;
  float tw = ui_.textWidth(label, fs, UiFont::CondItalic, 0.06f);
  float w = std::max(minW, padL + tw + padR);
  // brushIn: 0.55 s after a 70 + 60 i ms stagger (from -60u, revealed left to right)
  double t = (t_ - enterT_ - 0.07 - 0.06 * idx) / 0.55;
  float e = float(std::clamp(t, 0.0, 1.0));
  e = 1 - std::pow(1 - e, 4.f);
  float alpha = e * (disabled ? 0.55f : 1.f);
  if (alpha <= 0.002f) { Item it; it.x = x; it.y = y; it.w = w; it.h = h; it.label = label; it.activate = std::move(act); it.disabled = disabled; items_.push_back(std::move(it)); return foc; }
  float ox = (1 - e) * -60 * u_;
  float fa = disabled ? 0.f : focusAmt(idx, foc, 0.2f);
  ui_.pushTranslate(ox + fa * 14 * u_, 0);
  bool rot = fa > 0.001f;
  if (rot) ui_.pushRotate(x + w / 2, y + h / 2, -fa * 3.14159265f / 180.f);
  if (rot) ui_.rect(x - 16 * u_, y + h * (0.5f - 0.2f * fa), 6 * u_, h * 0.4f * fa, a(red, alpha));
  Ui::Shadow sh{0, 6 * u_, 14 * u_, a(hex(0x000000), 0.25f)};
  float sw = w * (1.f + 0.05f * fa);
  ui_.pushClip(x - 40 * u_, y - 40 * u_, (sw + 80 * u_) * e, h + 80 * u_);
  ui_.brushStroke(x, y, sw, h, a(white, alpha), seed, 420, 96, &sh);
  ui_.popClip();
  ui_.textLH(x + padL, y, h, fs, UiFont::CondItalic, a(blue, alpha), label, UiAlign::Left, 0.06f);
  if (rot) ui_.popTransform();
  ui_.popTransform();
  Item it;
  it.x = x; it.y = y; it.w = w; it.h = h; it.label = label; it.activate = std::move(act); it.disabled = disabled;
  items_.push_back(std::move(it));
  return foc;
}

// ---------------------------------------------------------------- the frame
bool Menus::textFieldFocused() const {
  return screen_ == Screen::Multiplayer && focus_ == 0 && mp.account && mp.account().empty();
}

float Menus::focusAmt(int idx, bool foc, float dur) {
  // a linear clock per item toward its state, shaped like cubic-bezier(.2,.9,.2,1): quick out, soft landing
  if (idx < 0) return foc ? 1.f : 0.f;
  if (size_t(idx) >= focA_.size()) focA_.resize(size_t(idx) + 1, 0.f);
  float& v = focA_[size_t(idx)];
  float step = dt_ / std::max(0.01f, dur);
  v = foc ? std::min(1.f, v + step) : std::max(0.f, v - step);
  float r = 1 - v;
  return 1 - r * r * r;
}

// the booklet's pages (SETTINGS, CONTROLS): Q / E or the shoulder buttons, a click on the cover, or on past the last row
bool Menus::turnPages(const UiNav& nav) {
  const int n = int(tabs_.size());
  if (n < 2) return false;
  int to = -1;
  bool atEnd = false;
  if (nav.tabPrev) to = (page_ + n - 1) % n;
  else if (nav.tabNext) to = (page_ + 1) % n;
  else if (nav.down && focus_ >= int(items_.size()) - 1) to = (page_ + 1) % n;
  else if (nav.up && focus_ <= 0) { to = (page_ + n - 1) % n; atEnd = true; }
  hoverTab_ = -1;
  for (int i = 0; i < n; i++) if (nav.mouse.x >= tabs_[size_t(i)].x && nav.mouse.x <= tabs_[size_t(i)].x + tabs_[size_t(i)].z && nav.mouse.y >= tabs_[size_t(i)].y && nav.mouse.y <= tabs_[size_t(i)].y + tabs_[size_t(i)].w) { hoverTab_ = i; if (nav.click) to = i; }
  if (to < 0 || to == page_) return to >= 0;
  page_ = to; pageAt_ = t_;
  focA_.clear();
  scroll_ = scrollTarget_ = 0;
  focus_ = atEnd ? 1000 : 0; focusScroll_ = true;   // (clamped to the page's last row once it is laid out)
  return true;
}

void Menus::frame(const UiNav& navIn, double dt, double now) {
  t_ = now;
  dt_ = float(std::clamp(dt, 0.0, 0.1));
  u_ = ui_.cssU();   // (style.css --u: 1 CSS px on a 1280 x 800 window, x the display's pixel ratio)
  struct InFrame { bool& f; explicit InFrame(bool& b) : f(b) { f = true; } ~InFrame() { f = false; } } guard(inFrame_);
  // the frame a screen was opened from outside: its presses are not this screen's (the pointer still hovers)
  bool fresh = freshOpen_;
  freshOpen_ = false;
  UiNav quiet;
  if (fresh) {
    quiet.mouse = navIn.mouse; quiet.mouseDown = navIn.mouseDown; quiet.usingPad = navIn.usingPad;
    quiet.stickL = navIn.stickL; quiet.stickR = navIn.stickR;
  }
  const UiNav& nav = fresh ? quiet : navIn;
  if (screen_ == Screen::None) return;
  if (screen_ == Screen::Custom) { items_.clear(); listH_ = 0; CustomFrame f = custom_; if (f) f(nav, dt, now); return; }
  if (!pendingLabel_.empty()) {   // (the page of a label asked for by name: laid out once before the input)
    items_.clear();
    if (screen_ == Screen::Settings) scrSettings(); else if (screen_ == Screen::Controls) scrControls(); else if (screen_ == Screen::Pause) scrPause();
    for (size_t i = 0; i < items_.size(); i++) if (items_[i].label == pendingLabel_) { focus_ = int(i); focusScroll_ = true; }
    pendingLabel_.clear();
  }
  if ((screen_ == Screen::Settings || screen_ == Screen::Controls) && captureAction_ < 0 && selRow_ < 0 && turnPages(nav)) {}
  else
  // the previous frame's items take this frame's input (immediate mode: drawn, then hit-tested next frame)
  if (screen_ == Screen::Controls && captureAction_ >= 0) controlsCapture(nav);
  else if (screen_ == Screen::Showcase && (nav.left || nav.right)) pickChar(chi_ + (nav.left ? -1 : 1));
  else if (screen_ == Screen::Controls && (nav.left || nav.right) && focus_ < int(items_.size()) && items_[size_t(focus_)].label.rfind("bind:", 0) == 0) ctlCol_ = nav.left ? 0 : 1;
  else if (screen_ == Screen::Dialog && (nav.tabPrev || nav.tabNext) && !dialog_.tabs.empty()) {
    int n = int(dialog_.tabs.size());
    dialog_.tab = ((dialog_.tab + (nav.tabNext ? 1 : -1)) % n + n) % n;
    if (dialog_.rebuild) dialog_.rebuild(dialog_);
    focus_ = 0; scroll_ = scrollTarget_ = 0;
  } else if (screen_ == Screen::Pause && nav.menu) { if (hooks.resume) hooks.resume(); }
  else if (screen_ == Screen::Multiplayer) {
    // the name field takes the typed letters (W A S D, Space and Backspace are text there, not navigation)
    UiNav n2 = nav;
    bool field = focus_ == 0 && mp.account && mp.account().empty();
    if (field) {
      bool shift = plat_.keyDown(platform::Key::ShiftLeft) || plat_.keyDown(platform::Key::ShiftRight);
      // with text input on (game.cpp turns it on while this field has the focus) the letters come from the OS in the
      // keyboard's layout (QWERTZ, AZERTY, dead keys); without it (a platform with no text input), from the keys
      bool text = plat_.textInputActive();
      for (platform::Key k : nav.keys) {
        int ki = int(k);
        char c = 0;
        if (ki >= int(platform::Key::KeyA) && ki <= int(platform::Key::KeyZ)) c = char((shift ? 'A' : 'a') + (ki - int(platform::Key::KeyA)));
        else if (ki >= int(platform::Key::Digit0) && ki <= int(platform::Key::Digit9)) c = char('0' + (ki - int(platform::Key::Digit0)));
        else if (k == platform::Key::Space) c = ' ';
        if (c) { if (!text) textAppend(nameField_, std::string(1, c), 16, true); n2.up = n2.down = n2.left = n2.right = n2.confirm = false; n2.tabPrev = n2.tabNext = false; }
        if (k == platform::Key::Backspace) { textBackspace(nameField_); n2.cancel = false; }
      }
      if (text) textAppend(nameField_, nav.text, 16, true);
    }
    handle(n2);
  } else handle(nav);
  if (screen_ == Screen::None) return;
  // the controller's right stick scrolls the open list smoothly (analog: the further, the faster)
  if (listH_ > 0 && std::fabs(nav.stickR.y) > 0.18f) {
    float maxScroll = std::max(0.f, contentH_ - listH_), v = nav.stickR.y * std::fabs(nav.stickR.y);
    scrollTarget_ = std::clamp(scrollTarget_ + v * float(dt) * 1500 * u_, 0.f, maxScroll);
  }
  scroll_ += (scrollTarget_ - scroll_) * float(1 - std::exp(-dt * 14));
  items_.clear();
  listH_ = 0;
  switch (screen_) {
    case Screen::Main: scrMain(); break;
    case Screen::PlayMode: scrPlayMode(); break;
    case Screen::Showcase: scrShowcase(nav, dt); break;
    case Screen::Pause: scrPause(); break;
    case Screen::Stats: scrStats(); break;
    case Screen::Settings: scrSettings(); break;
    case Screen::Controls: scrControls(); break;
    case Screen::Dialog: scrDialog(); break;
    case Screen::Confirm: scrConfirm(); break;
    case Screen::Multiplayer: scrMultiplayer(nav); break;
    default: break;
  }
  if (!items_.empty()) focus_ = std::clamp(focus_, 0, int(items_.size()) - 1);
}

// The main menu stands at the top of a run, your own skier beside it and the range behind (game.cpp: the summit's
// camera). The game's name stands in the picture by itself; the boards under it come in from the screen's left edge, snow
// lying on them. The one you choose reaches out further: PLAY red (the action), the others blue.
// (Dec 28 2026, the user: "remove those metal buttons and the ski legacy text shouldn't have a [background]")
void Menus::summitSign(const std::vector<Way>& ways) {
  const float k = kit::unit(ui_), H = float(ui_.height()), tx0 = 58 * k;
  if (!loading.empty()) return;
  {   // (the two words as wide as each other's weight asks: SKI small over LEGACY, both leaning the same way)
    const float s1 = 74 * k, s2 = 132 * k, y1 = 40 * k, y2 = y1 + 52 * k;
    const vec4 sh(0.03f, 0.07f, 0.16f, 0.50f), near(0.03f, 0.07f, 0.16f, 0.35f);
    auto word = [&](const char* w, float x, float y, float s, float track) {
      ui_.textShadow(x, y, s, UiFont::CondHeavy, w, UiAlign::Left, track, 0, 3 * k, 26 * k, sh);
      ui_.textShadow(x, y, s, UiFont::CondHeavy, w, UiAlign::Left, track, 0, 2 * k, 5 * k, near);
      ui_.text(x, y, s, UiFont::CondHeavy, vec4(1), w, UiAlign::Left, track);
    };
    word("SKI", tx0 + 14 * k, y1, s1, 0.02f);
    word("LEGACY", tx0 - 2 * k, y2, s2, 0.0f);
  }
  float y = 270 * k;
  for (size_t i = 0; i < ways.size(); i++) {
    const Way& s = ways[i];
    const int idx = int(items_.size());
    const float f = focusAmt(idx, idx == focus_, 0.16f), h = s.h * k, tip = h * 0.42f;
    const std::string text = kit::word(s.label);
    const float x = -12 * k, w = tx0 - x + std::max(s.minW * k - 86 * k, ui_.textWidth(text, s.fs * k, UiFont::CondHeavy)) + tip + 22 * k + 26 * k * f;
    const float in = kit::settle(t_ - enterT_ - 0.035 * double(i), 0.22);   // (each comes in a moment after the one over it)
    ui_.pushAlpha(std::min(1.f, in * 1.6f));
    ui_.pushTranslate(-(1 - in) * 90 * k, 0);
    const vec4 c = kit::mix(kit::white, i == 0 ? kit::red : kit::blue, f), sh(0.035f, 0.055f, 0.110f, 0.30f);
    auto board = [&](float ox, float oy, const vec4& q) {
      ui_.roundRect(x + ox, y + oy, w - tip, h, 0, q);
      ui_.tri(vec2(x + ox + w - tip, y + oy), vec2(x + ox + w, y + oy + h / 2), vec2(x + ox + w - tip, y + oy + h), q);
    };
    board(4 * k, 6 * k, sh);
    board(0, 0, c);
    ui_.polyAA({vec2(x + w - tip - 1, y), vec2(x + w - tip, y), vec2(x + w, y + h / 2), vec2(x + w - tip, y + h), vec2(x + w - tip - 1, y + h)}, c);
    ui_.rect(x, y, w - tip, 5 * k, vec4(0.05f, 0.09f, 0.20f, 0.20f));   // (the snow's shade on the board)
    ui_.textLH(tx0, y + 1.5f * k, h, s.fs * k, UiFont::CondHeavy, kit::mix(kit::ink, kit::white, f), text);
    const float sk = (w - tip + 6 * k) / 390;   // (390 of the strip's 400 are snow, its foot 24.4 down)
    kit::stretched(ui_, "summit_snow", x - 3 * k - 5 * sk, y - 21.5f * k, 400 * sk, 32 * k, i % 2 == 1);
    ui_.popTransform();
    ui_.popAlpha();
    Item it;
    it.x = std::max(0.f, x); it.y = y; it.w = w + x - it.x; it.h = h; it.label = s.label; it.activate = s.act;
    items_.push_back(std::move(it));
    y += h + 15 * k;
  }
  const float fs = 20 * k, tx = float(ui_.width()) - 30 * k, ty = H - 40 * k;
  ui_.textShadow(tx, ty, fs, UiFont::CondBold, "Icecold Studio", UiAlign::Right, 0.02f, 0, k, 7 * k, vec4(0.03f, 0.07f, 0.16f, 0.65f));
  ui_.text(tx, ty, fs, UiFont::CondBold, vec4(1, 1, 1, 0.95f), "Icecold Studio", UiAlign::Right, 0.02f);
}

void Menus::scrMain() {
  if (!loading.empty()) {
    drawShade(0);
    drawLogo(true);
    float x = 72 * u_, y = 226 * u_, r = 16 * u_, cx = x + r, cy = y + r;
    for (int i = 0; i < 8; i++) {
      float ang = float(t_ * 5) + float(i) * 0.785f;
      ui_.circle(cx + std::cos(ang) * r, cy + std::sin(ang) * r, 3.5f * u_, a(white, 0.25f + 0.09f * float(i)));
    }
    ui_.text(x + 2 * r + 16 * u_, cy - 10 * u_, 17 * u_, UiFont::Body, white, loading);
    return;
  }
  summitSign({{"PLAY", [this] { open(Screen::PlayMode); }, 84, 60, 330},
              {"CONTROLS", [this] { ctlBack_ = Screen::None; open(Screen::Controls); }, 56, 37, 292},
              {"STATS", [this] { open(Screen::Stats); }, 56, 37, 246},
              {"SETTINGS", [this] { open(Screen::Settings); }, 56, 37, 280},
              {"QUIT", [this] { if (hooks.quit) hooks.quit(); }, 48, 31, 196}});
  footKeys({{"updown", "Choose"}, {"enter", "Go"}});
}

void Menus::scrPlayMode() {
  auto single = [this] {
    if (save_.characterChosen) { if (hooks.start) hooks.start(); }
    else open(Screen::Showcase);
  };
  summitSign({{"SINGLEPLAYER", single, 84, 56, 390},
              {"MULTIPLAYER", [this] {
                if (!save_.characterChosen) save_.characterChosen = true;   // (the skier you play: SETTINGS -> Skier changes it)
                open(Screen::Multiplayer);
              }, 84, 56, 372},
              {"BACK", [this] { back(); }, 48, 31, 196}});
  footKeys({{"updown", "Choose"}, {"enter", "Go"}, {"esc", "Back"}});
}

} // namespace sl
