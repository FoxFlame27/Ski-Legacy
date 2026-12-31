#include "game/shoproom.h"
#include "core/prompts.h"
#include "game/menus.h"
#include "game/play_data.h"
#include "game/ui_widgets.h"
#include "game/uikit.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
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
    (void)W; P.boxC = dvec3(0, 5.70, -0.25); P.boxH = vec3(10.1f, 5.65f, 7.20f);   // (the house of tools/buildings/skishop with its eaves and balcony; from just over the floor: the snow in front of the glass stays)
    return P;
  }, vec3(0.93f, 0.94f, 0.92f));
  win_.rate = 2;   // (its shop window: the web game draws it every frame)
  enterNow();
}

// (Dec 30 2026, the user: the ski shop "doesnt look teh same as inside") the windows show the room itself, where it stands
// behind the door: the same frame as the way out (enter)
void ShopRoom::drawOutside(Renderer& r, const dvec3& cam) {
  if (!available() || inside()) return;
  const RoomDef& d = c_.data->shop;
  if (std::hypot(cam.x - d.doorX, cam.z - d.doorZ) > 150) return;
  const auto made = rooms_.made(true);
  if (!made) return;
  if (litRoom_.empty()) {
    for (const auto& m : made->parts) litRoom_.push_back(ShopModels::lit(m, 0.42f));
    if (c_.roomModel) if (auto skis = c_.roomModel("shop_skis:noshadow")) litRoom_.push_back(ShopModels::lit(skis, 0.42f));
    if (c_.roomModel) if (auto skis = c_.roomModel("shop_skis")) litRoom_.push_back(ShopModels::lit(skis, 0.42f));
  }
  const dvec3 f = glm::normalize(dvec3(d.frontX, 0, d.frontZ));
  const dvec3 mid = dvec3(d.doorX, 0, d.doorZ) - f * (1.4 + d.D / 2);
  const dvec3 at(mid.x, c_.world->height(d.doorX, d.doorZ) + 0.02, mid.z);
  if (glm::dot(cam - at, f) < -(d.D / 2 + 0.6)) return;   // (from behind: its back has no windows)
  const dvec3 half(std::max(d.W, d.D) * 0.75, 5, std::max(d.W, d.D) * 0.75);
  if (!r.visible(at - half, at + half + dvec3(0, 4, 0))) return;
  const mat4 M = glm::rotate(mat4(1), float(std::atan2(f.x, f.z)), vec3(0, 1, 0));
  for (const auto& m : litRoom_) if (m) r.submitModel(*m, at, M, nullptr, false);
}

void ShopRoom::enterNow() {
  pending_ = false;
  const RoomDef& d = c_.data->shop;
  view_ = View{};
  focusOk_ = false; dist_ = 2.3; walk_ = 0;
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
  // (a step into the room, so that the camera behind you is inside it too)
  const dvec3 in = rooms_.toWorld(0, 0, 1.35);
  c_.player->teleport(in.x, in.z, PI);
  c_.player->pos.y = in.y; c_.player->prevPos = c_.player->renderPos = c_.player->pos;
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
  else if (view_.kind == 1 && view_.on) {
    view_.on = false; view_.t = 0; view_.backSet = false;
    // (the camera you walk on with stands where the view was: on the room's side of you)
    c_.player->debugCamYaw(std::atan2(1.0, 0.22));
    c_.player->vel = dvec3(0); focusOk_ = false; dist_ = 2.3;
  }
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
  // the bars (talk.js #talk-bars: 0.6 s, cubic-bezier(.65, 0, .35, 1))
  const double to = view_.kind == 2 && view_.on ? 1 : 0;
  bars_ = clamp(bars_ + (to > bars_ ? 1 : -1) * dt / 0.6, 0.0, 1.0);
}

// the outfit view: you walk to the podium, up its step, and turn to the camera; a drag turns you, your back in the mirror
void ShopRoom::step(double dt) {
  if (!leading()) return;
  const RoomDef& d = c_.data->shop;
  Player& p = *c_.player;
  const dvec3 l = rooms_.toLocal(p.pos);
  const dvec2 to(d.podium.x - l.x, d.podium.z - l.z);
  const double dist = glm::length(to);
  const double want = std::min(2.4, dist * 4.0);
  walk_ += clamp(want - walk_, -14 * dt, 9 * dt);
  const double go = std::min(dist, walk_ * dt);
  const dvec2 n = dist > 1e-4 ? to / dist : dvec2(0);
  const double stand = std::atan2(1.0, 0.22) + 0.38 + view_.spin;   // (three quarters to where the camera swings to)
  const double face = dist > 0.22 ? std::atan2(n.x, n.y) : stand;
  const double h = p.heading + wrap(face - p.heading) * (1 - std::exp(-dt * (dist > 0.22 ? 9 : 7)));
  const double x = l.x + n.x * go, z = l.z + n.y * go;
  dvec3 w = rooms_.toWorld(x, 0, z);
  w.y = rooms_.deck(w.x, w.z);
  p.scriptTo(w, h, dist > 0.03 ? walk_ : 0, false);
}

// what you stand in front of and face. Near counts most, then the middle of the view and the way your skier is turned
const RoomDef::Hit* ShopRoom::inReach() const {
  if (!inside() || !rooms_.def()) return nullptr;
  const RoomDef& d = *rooms_.def();
  const Player& pl = *c_.player;
  const dvec3 p = rooms_.toLocal(pl.pos);
  const dvec2 look(-std::sin(pl.camYaw()), -std::cos(pl.camYaw())), face(std::sin(pl.heading), std::cos(pl.heading));
  auto off = [](const dvec2& a, const dvec2& b) { const double la = glm::length(a); return la < 1e-6 ? 0.0 : std::acos(clamp(glm::dot(a / la, b), -1, 1)); };
  const RoomDef::Hit* best = nullptr;
  double bs = 1e9;
  for (const RoomDef::Hit& h : d.hits) {
    double dist, turn;
    if (h.kind == "outfits") {
      if (h.bmin.z > 3) continue;   // (the old wardrobe by the window: gone)
      const dvec2 to(d.podium.x - 0.4 - p.x, d.podium.z - p.z);   // (the podium and the mirror behind it)
      dist = std::max(0.0, glm::length(to) - 0.9);
      if (dist > 1.1) continue;
      turn = dist <= 0 ? 0 : 0.6 * off(to, look) + 0.4 * off(to, face);
    } else {
      const dvec2 c((h.bmin.x + h.bmax.x) / 2, (h.bmin.z + h.bmax.z) / 2);
      dist = std::hypot(p.x - clamp(p.x, h.bmin.x, h.bmax.x), p.z - clamp(p.z, h.bmin.z, h.bmax.z));
      if (dist > 1.9) continue;
      const dvec2 to = c - dvec2(p.x, p.z);
      turn = 0.6 * off(to, look) + 0.4 * off(to, face);
    }
    if (turn > 1.1) continue;
    const double s = dist + 0.9 * turn;
    if (s < bs) { bs = s; best = &h; }
  }
  return best;
}

namespace {
// the mirror's glass on the wall behind the podium (rooms/shop_props), in the room: just in front of the modelled pane
constexpr double GX = -7.898, GY0 = 0.134, GY1 = 2.674, GZ0 = -1.2725, GZ1 = 0.3725;
}

// a mirror shows the room as seen from behind it: from your camera's image on the other side of the glass, looking
// straight out, cut to the glass (so nothing of the wall it hangs on is in the way: the near plane lies in the glass)
bool ShopRoom::mirrorView(const Renderer& r, const Camera& cam, Camera& mc, vec4& ndc) const {
  if (!inside() || !rooms_.made()) return false;
  const dvec3 o = rooms_.toWorld(0, 0, 0), e = cam.pos - o;
  const double d = e.x - GX;
  if (d < 0.08 || !r.visible(o + dvec3(GX - 0.01, GY0, GZ0), o + dvec3(GX + 0.01, GY1, GZ1))) return false;
  const double tx = std::max(std::fabs(GZ0 - e.z), std::fabs(GZ1 - e.z)) / d * 1.01, ty = std::max(std::fabs(GY0 - e.y), std::fabs(GY1 - e.y)) / d * 1.01;
  mc = cam;
  const dvec3 eye = o + dvec3(GX - d, e.y, e.z);
  mc.lookAt(eye, eye + dvec3(1, 0, 0));
  mc.fovY = float(2 * std::atan(ty) / DEG); mc.aspect = float(tx / ty); mc.nearZ = float(std::max(0.03, d + 0.006));   // (just in front of the glass: from further off the modelled pane itself stood in the picture)
  ndc = vec4(float((GZ0 - e.z) / (d * tx)), float((GY0 - e.y) / (d * ty)), float((GZ1 - e.z) / (d * tx)), float((GY1 - e.y) / (d * ty)));
  const float m = 0.01f;
  ndc = vec4(std::max(-1.f, ndc.x - m), std::max(-1.f, ndc.y - m), std::min(1.f, ndc.z + m), std::min(1.f, ndc.w + m));
  return true;
}

void ShopRoom::drawGlass(Renderer& r) {
  if (!inside() || !r.mirrorTexture() || !c_.dev) return;
  if (!glass_) {
    Geo g;
    const float hw = float(GZ1 - GZ0) / 2, hh = float(GY1 - GY0) / 2;
    const vec3 q[4] = {{0, -hh, hw}, {0, -hh, -hw}, {0, hh, -hw}, {0, hh, hw}};
    const vec2 t[4] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    for (int i = 0; i < 4; i++) { g.pos.push_back(q[i]); g.nor.push_back(vec3(1, 0, 0)); g.uv.push_back(t[i]); g.col.push_back(vec3(hw * 2, hh * 2, 0)); }
    g.idx = {0, 1, 2, 0, 2, 3};
    Material m;
    m.baseColor = vec4(0, 0, 0, 1); m.roughness = 1; m.metallic = -1; m.doubleSided = true; m.shading = 9; m.vertexColor = true;
    m.emissive = vec3(0.93f, 0.955f, 0.945f);   // (silvered glass: a trace of green)
    glass_ = buildModel(*c_.dev, {{g, m}}, "shop mirror");
  }
  for (Material& m : glass_->materials) m.emissiveTex = r.mirrorTexture();
  r.submitModel(*glass_, rooms_.toWorld(GX + 0.002, (GY0 + GY1) / 2, (GZ0 + GZ1) / 2), mat4(1), nullptr, false);
}

// over your shoulder, kept inside the walls: close to one it moves in and a little higher
void ShopRoom::follow(Camera& cam) {
  const Player& p = *c_.player;
  const dvec3 l = rooms_.toLocal(p.renderPos), want(l.x, l.y + 1.42, l.z);
  const double dt = 1 / 60.0;
  if (!focusOk_ || glm::distance(focus_, want) > 1.5) { focus_ = want; focusOk_ = true; }
  focus_.x = want.x; focus_.z = want.z; focus_.y += (want.y - focus_.y) * (1 - std::exp(-dt * 12));   // (up the podium's step softly)
  const double yaw = p.camYaw(), pitch = clamp(p.camPitch() + 0.02, -0.80, 0.30);
  const dvec3 back(std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)), right(std::cos(yaw), 0, -std::sin(yaw));
  const dvec3 lo(-7.62, 0.35, -3.25), hi(7.55, 2.75, 3.50);
  dvec3 f = focus_ + right * 0.30;
  f.x = clamp(f.x, lo.x + 0.05, hi.x - 0.05); f.z = clamp(f.z, lo.z + 0.05, hi.z - 0.05);
  double t = 2.6;
  for (int k = 0; k < 3; k++) if (std::fabs(back[k]) > 1e-6) t = std::min(t, std::max(0.0, ((back[k] > 0 ? hi[k] : lo[k]) - f[k]) / back[k]));
  // (the tall things that stand in the room: the clothes rails, the stove, the shelves behind the counter)
  static const double tall[][5] = {{-8, -7.0, -3.5, -2.0, 1.75}, {-8, -7.0, 1.1, 2.6, 1.75}, {6.3, 8, 2.45, 4, 2.6}, {7.4, 8, -0.3, 3.1, 2.4}, {4.75, 5.55, 1.0, 1.8, 1.9}};
  for (double s = 0.3; s < t; s += 0.08) {
    const dvec3 q = f + back * s;
    bool in = false;
    for (const auto& b : tall) in = in || (q.x > b[0] && q.x < b[1] && q.z > b[2] && q.z < b[3] && q.y < b[4]);
    if (in) { t = std::max(0.25, s - 0.12); break; }
  }
  dist_ += (t - dist_) * (t < dist_ ? 1 - std::exp(-dt * 22) : 1 - std::exp(-dt * 4));
  dist_ = std::min(dist_, t + 0.02);
  dvec3 c = f + back * dist_;
  c.y = std::min(hi.y, c.y + std::max(0.0, 1.25 - dist_) * 0.42);
  const dvec3 o = rooms_.toWorld(0, 0, 0);
  cam.lookAt(o + c, o + f - back * 1.2);
  cam.fovY = 60; cam.nearZ = 0.05f;
}

// interior.js updateView: from the camera behind you to the view's pose over 0.65 s (smoothstep) and back
void ShopRoom::camera(Camera& cam) {
  if (!inside()) return;
  const dvec3 o = rooms_.toWorld(0, 0, 0);
  {
    const RoomDef& d = c_.data->shop;
    if (!dbg_) follow(cam);
    else {
      cam.fovY = 70; cam.nearZ = 0.05f;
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

void ShopRoom::hud(Ui& ui) {
  if (!inside()) return;
  const float W = float(ui.width()), H = float(ui.height());
  if (bars_ > 0.001) {
    // (cubic-bezier(.65, 0, .35, 1): close to a smoothstep)
    const float k = float(smooth(bars_, 0, 1)), bh = 0.085f * H;
    ui.rect(0, -bh * (1 - k), W, bh, hex(0x04070d));
    ui.rect(0, H - bh * k, W, bh, hex(0x04070d));
  }
}

} // namespace sl
