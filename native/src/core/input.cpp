#include "core/input.h"
#include <nlohmann/json.hpp>
#include <cmath>
#include <algorithm>
#include <cctype>

namespace sl {
using platform::Key;

static const ActionInfo kActions[kActionCount] = {
  {"forward", "Forward · push / tuck · accelerate", "MOVE", false},
  {"back", "Back · brake / reverse", "MOVE", false},
  {"left", "Left · steer / spin", "MOVE", false},
  {"right", "Right · steer / spin", "MOVE", false},
  {"jump", "Jump (hold to crouch) · handbrake", "MOVE", false},
  {"sprint", "Sprint · grab in the air · boost", "MOVE", false},
  {"brake", "Brake (controller trigger)", "MOVE", true},
  {"interact", "Interact · get in / out", "ACTIONS", false},
  {"view", "First / third person", "ACTIONS", false},
  {"skis", "Skis on / off", "ACTIONS", false},
  {"horn", "Horn (car)", "ACTIONS", false},
  {"lights", "Headlamp · car lights", "ACTIONS", false},
  {"lookback", "Look back (car)", "ACTIONS", false},
  {"pickup", "Pick up (chalet build mode)", "ACTIONS", false},
  {"alt", "Sell (chalet build mode)", "ACTIONS", false},
  {"unstuck", "Back to the piste, unstick car", "ACTIONS", false},
  {"restart", "Restart race", "ACTIONS", false},
  {"furnish", "Furnish chalet · stand up (train) · flip car", "ACTIONS", false},
  {"prevItem", "Previous furniture (build mode)", "ACTIONS", false},
  {"nextItem", "Next furniture (build mode)", "ACTIONS", false},
  {"duty", "Taxi: off duty (in your car)", "ACTIONS", false},
  {"vmouse", "Virtual mouse (chalet / menus)", "ACTIONS", true},
  {"map", "Trail map · furnish (controller, in your chalet)", "MENUS", false},
  {"pause", "Pause menu", "MENUS", false},
};
const ActionInfo& actionInfo(Action a) { return kActions[size_t(a)]; }

// bindings.js KB_DEFAULTS (the action's game code) and PAD_DEFAULTS (standard-layout button index)
static const char* const kKbDefault[kActionCount] = {
  "KeyW", "KeyS", "KeyA", "KeyD", "Space", "ShiftLeft", "", "KeyE", "KeyR", "KeyG", "KeyH", "KeyL", "KeyC", "KeyQ",
  "KeyX", "KeyU", "Backspace", "KeyF", "BracketLeft", "BracketRight", "KeyT", "", "KeyM", "Escape"};
static const int kPadDefault[kActionCount] = {
  -1, -1, -1, -1, /*jump*/ 0, /*sprint*/ 7, /*brake*/ 6, /*interact*/ 2, /*view*/ 5, /*skis*/ 3, /*horn*/ 1,
  /*lights*/ 15, /*lookback*/ 10, /*pickup*/ 4, /*alt*/ 11, /*unstuck*/ 14, /*restart*/ 13, /*furnish*/ 3,
  /*prevItem*/ 14, /*nextItem*/ 15, /*duty*/ 4, /*vmouse*/ 10, /*map*/ 8, /*pause*/ 9};

Input::Input() { resetBindings(); }

void Input::resetBindings() {
  for (size_t i = 0; i < kActionCount; i++) {
    kb[i] = platform::keyFromCode(kKbDefault[i]);
    pad[i] = kPadDefault[i];
  }
}

platform::Key Input::defaultKey(Action a) { return platform::keyFromCode(kKbDefault[size_t(a)]); }
int Input::defaultPad(Action a) { return kPadDefault[size_t(a)]; }

nlohmann::json Input::bindingsJson() const {
  nlohmann::json kbj = nlohmann::json::object(), padj = nlohmann::json::object();
  for (size_t i = 0; i < kActionCount; i++) {
    if (!kActions[i].padOnly && kb[i] != defaultKey(Action(i))) kbj[kActions[i].id] = platform::keyCode(kb[i]);
    if (pad[i] != kPadDefault[i] && pad[i] >= 0) padj[kActions[i].id] = pad[i];
  }
  return nlohmann::json{{"kb", kbj}, {"pad", padj}};
}

void Input::applyBindings(const nlohmann::json& b) {
  auto find = [](const std::string& id) -> int {
    for (size_t i = 0; i < kActionCount; i++) if (id == kActions[i].id) return int(i);
    return -1;
  };
  if (b.contains("kb") && b["kb"].is_object())
    for (auto& [id, code] : b["kb"].items()) if (int i = find(id); i >= 0 && code.is_string()) kb[i] = platform::keyFromCode(code.get<std::string>());
  if (b.contains("pad") && b["pad"].is_object())
    for (auto& [id, btn] : b["pad"].items()) if (int i = find(id); i >= 0 && btn.is_number_integer()) pad[i] = btn.get<int>();
}

void Input::setDown(size_t i, bool d) {
  if (d && !down_[i]) pressed_[i]++;
  if (!d && down_[i]) released_[i]++;
  down_[i] = d;
}

void Input::inject(Action a, bool isDown) { forced_[size_t(a)] = isDown ? 1 : 0; setDown(size_t(a), isDown); }

void Input::clear() {
  down_.fill(false); pressed_.fill(0); released_.fill(0);
  moveX_ = moveY_ = lookX_ = lookY_ = wheel_ = 0;
}

void Input::update(platform::Platform& p, const platform::Events& ev) {
  // the first connected controller that is touched becomes the active one (glyphs, rumble)
  platform::GamepadState gp{};
  bool havePad = false;
  for (int i = 0; i < p.gamepadCount(); i++) {
    platform::GamepadState s;
    p.gamepad(i, s);
    if (!s.connected) continue;
    bool touched = std::fabs(s.leftX) > 0.3f || std::fabs(s.leftY) > 0.3f || std::fabs(s.rightX) > 0.3f || std::fabs(s.rightY) > 0.3f;
    for (float v : s.buttons) touched = touched || v > 0.5f;
    if (activePad_ < 0 || (touched && i != activePad_)) activePad_ = i;
    if (i == activePad_) { gp = s; havePad = true; }
  }
  // button-down events (a tap between two samples): they also make their controller the active one
  for (const auto& pp : ev.padPressed)
    if (pp.pad >= 0 && pp.pad < p.gamepadCount() && pp.pad != activePad_) {
      platform::GamepadState s;
      p.gamepad(pp.pad, s);
      if (s.connected) { activePad_ = pp.pad; gp = s; havePad = true; }
    }
  padTap_.fill(false);
  for (const auto& pp : ev.padPressed)
    if (havePad && pp.pad == activePad_ && pp.button >= 0 && pp.button < platform::kPadButtons) padTap_[size_t(pp.button)] = true;
  for (int k = 0; k < platform::kPadButtons; k++) prevButtons_[size_t(k)] = havePad_ ? gp_.buttons[k] : 0.f;
  havePad_ = havePad;
  gp_ = havePad ? gp : platform::GamepadState{};
  if (havePad) family_ = gp.family;
  bool anyKey = !ev.pressed.empty() || !ev.text.empty() || ev.mouseDX != 0 || ev.mouseDY != 0 || ev.mouseMoved || ev.mousePressed;
  bool anyPad = false;
  if (havePad) {
    for (float v : gp.buttons) anyPad = anyPad || v > 0.5f;
    for (bool t : padTap_) anyPad = anyPad || t;
    anyPad = anyPad || std::fabs(gp.leftX) > 0.3f || std::fabs(gp.leftY) > 0.3f || std::fabs(gp.rightX) > 0.3f || std::fabs(gp.rightY) > 0.3f;
  }
  if (anyPad) padActive_ = true;
  else if (anyKey) padActive_ = false;

  for (size_t i = 0; i < kActionCount; i++) {
    bool d = kb[i] != Key::Unknown && p.keyDown(kb[i]);
    bool padBound = havePad && pad[i] >= 0 && pad[i] < platform::kPadButtons;
    if (padBound) d = d || gp.buttons[pad[i]] > 0.5f;
    // a press this frame by its event: also when the key / button is already up again (a quick tap at a low frame
    // rate: Esc / Menu between two frames would otherwise never be seen)
    bool tap = (kb[i] != Key::Unknown && std::find(ev.pressed.begin(), ev.pressed.end(), kb[i]) != ev.pressed.end()) ||
               (padBound && padTap_[size_t(pad[i])]);
    if (forced_[i] >= 0) { d = forced_[i] > 0; tap = false; }
    else if (holdOff_[i]) { if (d && !tap) d = false; else holdOff_[i] = false; }   // (a fresh press ends the hold-off)
    int before = pressed_[i];
    setDown(i, d);
    if (tap && pressed_[i] == before) { pressed_[i]++; if (!d) released_[i]++; }
  }
  // arrow keys move too (player.js reads both)
  auto key = [&](Key k) { return p.keyDown(k); };
  float kx = float((down(Action::Right) || key(Key::ArrowRight)) - (down(Action::Left) || key(Key::ArrowLeft)));
  float ky = float((down(Action::Forward) || key(Key::ArrowUp)) - (down(Action::Back) || key(Key::ArrowDown)));
  // left stick with a radial dead zone (0.2) rescaled to full range
  float sx = 0, sy = 0;
  if (havePad) {
    // (a stick that rests off centre must not walk you: its rest point is learned while it sits still near the middle,
    // as for the right stick below)
    const double now = p.timeSeconds();
    if (std::fabs(gp.leftX - lastL_.x) > 0.02f || std::fabs(gp.leftY - lastL_.y) > 0.02f) { lastL_ = vec2(gp.leftX, gp.leftY); stillL_ = now; }
    // (Nov 19: only a drift-sized offset (under 0.25) held still for 1.5 s: up to 0.4 / 0.6 s, a steady gentle turn of
    // the stick was learned as its rest within a second and the car (or you) stopped turning)
    else if (std::hypot(gp.leftX, gp.leftY) < 0.25f && now - stillL_ > 1.5) restL_ += (vec2(gp.leftX, gp.leftY) - restL_) * 0.2f;
    float lx = gp.leftX - restL_.x, ly = -(gp.leftY - restL_.y), m = std::sqrt(lx * lx + ly * ly);
    if (m > 0.2f) { float k = std::min(1.f, (m - 0.2f) / 0.8f) / m; sx = lx * k; sy = ly * k; }
  }
  moveX_ = std::fabs(sx) > std::fabs(kx) ? sx : kx;
  moveY_ = std::fabs(sy) > std::fabs(ky) ? sy : ky;
  if (forcedMove_) { moveX_ = fmx_; moveY_ = fmy_; }
  // the stick also presses the directional actions (digital game code reads them)
  if (havePad && !forcedMove_) {
    if (sy > 0.5f) setDown(size_t(Action::Forward), true);
    if (sy < -0.5f) setDown(size_t(Action::Back), true);
    if (sx < -0.5f) setDown(size_t(Action::Left), true);
    if (sx > 0.5f) setDown(size_t(Action::Right), true);
  }
  lookX_ = ev.mouseDX * mouseSens; lookY_ = ev.mouseDY * mouseSens * (invertY ? -1.f : 1.f); wheel_ = ev.wheel;
  if (havePad) {
    // a worn or Bluetooth Pro Controller / Joy-Con rests off centre: learn the rest point while the stick sits still
    // near the middle, and use a radial dead zone (0.2) around it, so the camera never drifts on its own
    auto rest = [&](float x, float y, vec2& c, vec2& last, double& still) {
      const double now = p.timeSeconds();
      if (std::fabs(x - last.x) > 0.02f || std::fabs(y - last.y) > 0.02f) { last = vec2(x, y); still = now; }
      else if (std::hypot(x, y) < 0.25f && now - still > 1.5) c += (vec2(x, y) - c) * 0.2f;
      float dx = x - c.x, dy = y - c.y, m = std::sqrt(dx * dx + dy * dy);
      if (m < 0.2f) return vec2(0);
      float k = std::min(1.f, (m - 0.2f) / 0.8f) / m;
      return vec2(dx * k, dy * k);
    };
    const vec2 r = rest(gp.rightX, gp.rightY, restR_, lastR_, stillR_);
    float rx = r.x, ry = r.y;
    lookX_ += rx * std::fabs(rx) * 18.f * padSens; // ~ mouse pixels per frame at full deflection
    lookY_ += ry * std::fabs(ry) * 12.f * padSens * (invertY ? -1.f : 1.f);
  }
  if (lookX_ != 0 || lookY_ != 0) lastLook_ = p.timeSeconds();
}

void textAppend(std::string& s, const std::string& typed, size_t maxChars, bool nameOnly) {
  auto count = [](const std::string& t) { size_t n = 0; for (unsigned char c : t) n += (c & 0xC0) != 0x80; return n; };
  size_t n = count(s);
  for (size_t i = 0; i < typed.size() && n < maxChars;) {
    unsigned char c = static_cast<unsigned char>(typed[i]);
    size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 1;
    if (i + len > typed.size()) break;
    bool ok;
    if (len == 1) ok = nameOnly ? std::isalnum(c) || c == ' ' : c >= 0x20 && c < 0x7F;
    else ok = !nameOnly && len == 2 && (c == 0xC2 || c == 0xC3) && !(c == 0xC2 && static_cast<unsigned char>(typed[i + 1]) < 0xA0);   // U+00A0..U+00FF
    if (ok) { s.append(typed, i, len); n++; }
    i += len;
  }
}

void textBackspace(std::string& s) {
  while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80) s.pop_back();
  if (!s.empty()) s.pop_back();
}

void Input::rumble(platform::Platform& p, float low, float high, uint32_t ms) {
  if (activePad_ >= 0 && vibration) p.rumble(activePad_, low, high, ms);
}

} // namespace sl
