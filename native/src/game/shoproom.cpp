#include "game/shoproom.h"
#include "core/prompts.h"
#include "game/menus.h"
#include "game/play_data.h"
#include "game/ui_widgets.h"
#include "game/uikit.h"
#include "player/player.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace ui_color;

namespace {
double smooth(double x, double a, double b) { double t = clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
double wrap(double a) { return std::atan2(std::sin(a), std::cos(a)); }
// THREE's Matrix4.lookAt(eye, target, up) as a quaternion: the camera's right, up, back
glm::dquat lookQuat(const dvec3& fwd) {
  const dvec3 z = -glm::normalize(fwd), x = glm::normalize(glm::cross(dvec3(0, 1, 0), z)), y = glm::cross(z, x);
  return glm::quat_cast(glm::dmat3(x, y, z));
}
}

ShopRoom::ShopRoom(PlayCtx& c, Interiors& rooms, WindowView& win, Ui& ui) : c_(c), rooms_(rooms), win_(win), ui_(ui) {}

bool ShopRoom::available() const { return c_.data && c_.data->shop.ok && c_.data->shop.hasDoor; }

bool ShopRoom::interact(std::string& prompt, bool pressed) {
  if (!available() || inside() || pending_) return false;
  const RoomDef& d = c_.data->shop;
  const dvec3& p = c_.player->pos;
  if (std::hypot(p.x - d.doorX, p.z - d.doorZ) > d.doorR) return false;
  prompt = "Enter the ski shop";
  if (!pressed) return false;
  enter();
  return true;
}

// main.js enterShop: through the door behind a dip to dark; on the way the plaza is photographed for the glass
void ShopRoom::enter() {
  if (!available() || inside() || pending_) return;
  const RoomDef& d = c_.data->shop;
  pending_ = true;
  if (c_.fade) c_.fade();
  c_.player->vel = dvec3(0);
  // (interior.js setOutside / renderPortal: room +z = the way the shop faces, the glass on the facade 1.4 m behind the
  // door point; your camera is carried to the matching spot in the village, its near plane 45 % of the way to the
  // glass, and the shop's own building is left out: here the box it fills, out to the porch)
  std::vector<WindowView::Pane> panes;
  for (const RoomDef::Pane& p : d.panes) {
    WindowView::Pane q{p.m, p.w, p.h};
    if (rooms_.made(true)) { q.w = 15.8f; q.h = 3.4f; q.m[3].y = 1.69f; }   // (the made shop's windows are wider than the web room's: one sheet behind the whole front)
    panes.push_back(q);
  }
  const dvec3 f = glm::normalize(dvec3(d.frontX, 0, d.frontZ));
  const dvec3 mid = dvec3(d.doorX, 0, d.doorZ) - f * (1.4 + d.D / 2);
  const glm::dmat4 frame = glm::translate(glm::dmat4(1), dvec3(mid.x, c_.world->height(d.doorX, d.doorZ), mid.z)) * glm::rotate(glm::dmat4(1), std::atan2(f.x, f.z), dvec3(0, 1, 0));
  const double W = d.W, D = d.D;
  win_.begin(std::move(panes), [frame, W, D](const dvec3& eye) {
    WindowView::Place P;
    P.frame = frame;
    P.nearZ = float(std::max(0.1, std::max(0.0, D / 2 - eye.z) * 0.45));
    P.boxC = dvec3(0, 5.025, 0.325); P.boxH = vec3(float(W / 2 + 1.0), 4.975f, float(D / 2 + 1.325));   // (from just over the floor: the snow in front of the glass stays)
    return P;
  }, vec3(0.93f, 0.94f, 0.92f));
  win_.rate = 2;   // (its shop window: the web game draws it every frame)
  enterNow();
}

void ShopRoom::enterNow() {
  pending_ = false;
  const RoomDef& d = c_.data->shop;
  view_ = View{};
  mannequinYaw_ = PI / 2 + 0.3;
  clerkYaw_ = -PI / 2;
  rooms_.enter(Interiors::Room::Shop, [this, &d]() {
    // main.js exitShop: a couple of metres out of the door, your back to the shop
    win_.clear();
    view_ = View{};
    rooms_.clerkYaw = std::nan("");
    if (c_.fade) c_.fade();
    c_.teleport(d.doorX + d.frontX * 2.2, d.doorZ + d.frontZ * 2.2, std::atan2(d.frontX, d.frontZ), false);
    if (c_.player->hasSkis && !c_.player->skisOn) c_.flash("Press " + c_.K(Action::Skis) + " to put your skis on", 0);
  });
}

void ShopRoom::leave() {
  if (!inside()) return;
  if (c_.menus && c_.menus->customOpen("talk")) c_.menus->close();
  rooms_.leave();
}

// interior.js outfitCameraPose / talkCameraPose, in the room's frame
void ShopRoom::pose(int kind, float aspect, dvec3& pos, glm::dquat& q, double& fov) const {
  const RoomDef& d = c_.data->shop;
  dvec3 focus, fwd;
  double shiftK;
  if (kind == 2) {
    // a portrait of the clerk from across the counter: the face on the right third, a little above centre
    fov = 38;
    focus = dvec3(d.clerkX, 1.6, d.clerkZ);
    pos = dvec3(d.clerkX - 2.05, 1.58, d.clerkZ - 0.55);
    shiftK = std::min(0.4, 0.24 * double(aspect));
  } else {
    // the podium: the skier free between the departments' board and the placard, over the rail (shopui.cpp)
    fov = 40;
    focus = dvec3(d.podium.x, d.podium.y + partY_, d.podium.z);
    pos = focus + glm::normalize(dvec3(1, 0, 0.22)) * partD_ + dvec3(0, 0.06, 0);
    shiftK = -0.217 / double(aspect);
  }
  fwd = glm::normalize(focus - pos);
  const double half = std::atan(std::tan(fov * DEG / 2) * double(aspect));
  const double a = std::atan(shiftK * std::tan(half)), ca = std::cos(a), sa = std::sin(a);
  fwd = dvec3(fwd.x * ca + fwd.z * sa, fwd.y, -fwd.x * sa + fwd.z * ca);   // (applyAxisAngle(UP, a))
  q = lookQuat(fwd);
}

void ShopRoom::outfitView(bool on) {
  if (!inside()) return;
  if (on) { view_ = View{}; view_.kind = 1; view_.on = true; }
  else if (view_.kind == 1 && view_.on) { view_.on = false; view_.t = 0; view_.backSet = false; }
}

void ShopRoom::talkEnd() {
  if (view_.kind == 2 && view_.on) { view_.on = false; view_.t = 0; view_.backSet = false; }
}

// main.js shopAction (the clerk): the conversation look; the card is this screen's own (hud.dialog in talk mode)
void ShopRoom::talk(const std::string& name, const std::string& role, const std::string& say) {
  if (!inside() || !c_.menus) return;
  view_ = View{}; view_.kind = 2; view_.on = true;
  talkName_ = name; talkRole_ = role; talkSay_ = say;
  talkAt_ = -1; talkFrames_ = 0;
  c_.menus->openCustom([this](const UiNav& nav, double, double now) {
    Ui& ui = ui_;
    if (talkAt_ < 0) talkAt_ = now;
    const double age = now - talkAt_;
    const float k = kit::unit(ui), W = float(ui.width()), H = float(ui.height()), in = kit::settle(age, 0.22);
    // what the clerk says, on a card at the left (the face stands at the right), the one answer under it
    const float w = std::min(600 * k, 0.46f * W), pad = 28 * k, headH = 62 * k, lh = 37 * k, bh = 74 * k;
    const std::vector<std::string> lines = uiw::wrap(ui, talkSay_, 28 * k, UiFont::Cond, w - 2 * pad);
    const float sh = headH + 24 * k + lh * float(lines.size()) + 22 * k, x = 48 * k - (1 - in) * 60 * k, y0 = std::max(0.1f * H, 0.86f * H - sh - bh), y = y0 + sh;
    ui.pushAlpha(in);
    kit::sheet(ui, x, y0, w, sh + bh, k, kit::white, 1.4f);
    const float hl = headH * uiw::LEAN, hb = ui.textWidth(talkName_, 42 * k, UiFont::CondHeavy) + 2 * pad;
    ui.polyAA({vec2(x, y0), vec2(x + hb + hl, y0), vec2(x + hb, y0 + headH), vec2(x, y0 + headH)}, kit::blue);
    ui.textLH(x + pad, y0, headH, 42 * k, UiFont::CondHeavy, kit::white, talkName_);
    if (!talkRole_.empty()) ui.textLH(x + w - pad, y0, headH, 23 * k, UiFont::Cond, kit::quiet, uiw::ellipsis(ui, talkRole_, 23 * k, UiFont::Cond, w - hb - hl - pad - 10 * k), UiAlign::Right);
    float ty = y0 + headH + 24 * k;
    for (const std::string& l : lines) { ui.textLH(x + pad, ty, lh, 28 * k, UiFont::Cond, kit::ink, l); ty += lh; }
    const bool over = nav.mouse.x >= x && nav.mouse.x <= x + w && nav.mouse.y >= y && nav.mouse.y <= y + bh;
    kit::action(ui, x, y, w, bh, 38 * k, "Thanks", prompts::K(*c_.input, "cancel"), over && !nav.usingPad);
    ui.popAlpha();
    bool key = false;
    if (!nav.usingPad) for (platform::Key k : nav.keys) key = key || k == platform::Key::KeyE;
    if (++talkFrames_ > 1 && (nav.confirm || nav.cancel || nav.menu || key || (nav.click && over))) { c_.menus->close(); talkEnd(); }
  }, "talk");
}

void ShopRoom::update(double dt) {
  if (!inside()) { bars_ = 0; return; }
  const RoomDef& d = c_.data->shop;
  if (view_.kind == 2 && view_.on && c_.menus && !c_.menus->customOpen("talk")) talkEnd();   // (the card closed some other way)
  if (view_.kind == 1 && view_.on && c_.menus && !c_.menus->customOpen("shop")) outfitView(false);
  if (view_.kind) view_.t += dt;
  {
    static const double Y[5] = {1.03, 0.36, 1.50, 1.56, 0.66}, D[5] = {2.35, 2.85, 1.50, 1.30, 3.55};
    const int p = std::clamp(part_, 0, 4);
    const double k = view_.kind == 1 && view_.on && view_.t > 0.05 ? 1 - std::exp(-dt * 6) : 1;
    partY_ += (Y[p] - partY_) * k; partD_ += (D[p] - partD_) * k;
  }
  // the clerk turns to you in a conversation, back to the room after it
  const dvec3 cl = dvec3(d.clerkX, 0, d.clerkZ);
  const double want = view_.kind == 2 && view_.on ? std::atan2(camPos_.x - cl.x, camPos_.z - cl.z) : -PI / 2;
  clerkYaw_ += wrap(want - clerkYaw_) * (1 - std::exp(-dt * 5));
  rooms_.clerkYaw = clerkYaw_;
  // the podium skier: relaxed, turned to the camera in the outfit view (a drag spins it)
  double heading = PI / 2 - 0.3;
  if (view_.kind == 1) {
    const double toCam = std::atan2(camPos_.x - d.podium.x, camPos_.z - d.podium.z) + 0.38;
    const double k = view_.on ? smooth(view_.t, 0, 0.5) : 1 - smooth(view_.t, 0, 0.5);
    heading = heading + (toCam - heading) * k + view_.spin * k;
  }
  mannequinYaw_ += wrap(heading - mannequinYaw_) * (1 - std::exp(-dt * 6));
  // the bars (talk.js #talk-bars: 0.6 s, cubic-bezier(.65, 0, .35, 1))
  const double to = view_.kind == 2 && view_.on ? 1 : 0;
  bars_ = clamp(bars_ + (to > bars_ ? 1 : -1) * dt / 0.6, 0.0, 1.0);
}

bool ShopRoom::mannequin(dvec3& pos, double& yaw) const {
  if (!inside()) return false;
  const RoomDef& d = c_.data->shop;
  pos = rooms_.toWorld(d.podium.x, d.podium.y, d.podium.z);
  yaw = mannequinYaw_;
  return true;
}

// interior.js updateView: from your eyes to the view's pose over 0.65 s (smoothstep) and back
void ShopRoom::camera(Camera& cam) {
  if (!inside()) return;
  const dvec3 o = rooms_.toWorld(0, 0, 0);
  {
    // interior.js update: your eyes 1.62 m over the floor (a hint of a bob with your steps), a 70 degree view
    const RoomDef& d = c_.data->shop;
    const dvec3 l = rooms_.toLocal(c_.player->renderPos);
    cam.pos = o + dvec3(l.x, d.eye + std::sin(l.x * 2 + l.z * 2) * 0.01, l.z);
    cam.fovY = 70; cam.nearZ = 0.05f;
    if (dbg_) {
      cam.pos = o + dvec3(dbgPos_.x, d.eye + std::sin(dbgPos_.x * 2 + dbgPos_.z * 2) * 0.01, dbgPos_.z);
      cam.lookAt(cam.pos, cam.pos + dvec3(std::sin(dbgYaw_) * std::cos(dbgPitch_), std::sin(dbgPitch_), std::cos(dbgYaw_) * std::cos(dbgPitch_)));
    }
  }
  if (view_.kind) {
    const dvec3 eye = cam.pos;
    const glm::dquat eyeQ = glm::quat_cast(glm::dmat3(cam.basis));
    const double eyeFov = cam.fovY;
    if (!view_.fromSet) { view_.fromSet = true; view_.fromPos = eye; view_.fromQ = eyeQ; view_.fromFov = eyeFov; }
    dvec3 pos; glm::dquat q; double fov = 40;
    pose(view_.kind, cam.aspect, pos, q, fov);
    pos += o;
    const double k = smooth(view_.t, 0, 0.65);
    dvec3 P; glm::dquat Q; double F;
    if (view_.on) { P = glm::mix(view_.fromPos, pos, k); Q = glm::slerp(view_.fromQ, q, k); F = view_.fromFov + (fov - view_.fromFov) * k; }
    else {
      if (!view_.backSet) { view_.backSet = true; view_.backPos = pos; view_.backQ = q; view_.backFov = fov; }
      P = glm::mix(view_.backPos, eye, k); Q = glm::slerp(view_.backQ, eyeQ, k); F = view_.backFov + (eyeFov - view_.backFov) * k;
      if (k >= 1) view_ = View{};
    }
    cam.pos = P;
    cam.basis = mat3(glm::mat3_cast(Q));
    cam.fovY = float(F);
    cam.nearZ = 0.05f;
  }
  camPos_ = cam.pos - o;
}

void ShopRoom::hud(Ui& ui, bool crosshair) {
  if (!inside()) return;
  const float W = float(ui.width()), H = float(ui.height());
  if (bars_ > 0.001) {
    // (cubic-bezier(.65, 0, .35, 1): close to a smoothstep)
    const float k = float(smooth(bars_, 0, 1)), bh = 0.085f * H;
    ui.rect(0, -bh * (1 - k), W, bh, hex(0x04070d));
    ui.rect(0, H - bh * k, W, bh, hex(0x04070d));
  }
  if (crosshair && !view_.kind) Interiors::crosshair(ui);
}

} // namespace sl
