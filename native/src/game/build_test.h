// SKI_LEGACY_DEBUG=buildtest: the chalets as you find them (Jan 2 2027, the user: "you alos cant build inside fix this"): on foot,
// W held, up to every house's door, then into one of your own, and everything you can do in there, all with the keyboard's own keys
// and a real mouse, as a player has them: nothing is called past them. SKI_LEGACY_CHALETDOORS=<n>: only so many doors first.
#pragma once
#include "core/log.h"
#include "game/chalets.h"
#include "game/interiors.h"
#include "game/menus.h"
#include "game/play_data.h"
#include "game/economy.h"
#include "platform/platform.h"
#include "player/player.h"
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace sl {
class BuildTest {
public:
  bool done = false;
  std::string photo;
  struct In { Chalets& c; Interiors& rooms; Player& pl; Save& save; Menus& menus; platform::Platform& plat; const PlayData& D; const std::string& prompt; const Camera& cam; float w, h; };

  void frame(const In& I) {
    using K = platform::Key;
    photo.clear();
    if (done) return;
    f_++;
    if (up_ != K::Unknown && f_ >= upAt_) { I.plat.pushKey(up_, false); up_ = K::Unknown; }
    if (btn_ && f_ >= btnAt_) { I.plat.pushMouseButton(btn_, false); btn_ = 0; }
    switch (step_) {
      case 0: door(I); break;
      case 1:   // buy the one you stand at
        if (f_ == 1) { I.save.earn(300000); money_ = I.save.money; house_ = pick_; stand(I, I.D.chalets[size_t(house_)], 1.2); I.pl.setSkisOn(false); }
        if (f_ == 20) say(I.prompt.find("Chalet") != std::string::npos || I.prompt.find("chalet") != std::string::npos, "at the door of " + I.D.chalets[size_t(house_)].name + ": '" + I.prompt + "'");
        if (f_ == 21) key(I, K::KeyE);
        if (f_ == 40) say(I.menus.dialogOpen() && I.menus.focusLabel("Buy this chalet"), "the sale is offered");
        if (f_ == 44) key(I, K::Enter);
        if (f_ == 90) { say(I.c.ownedHouse() == house_, "bought for $" + std::to_string(money_ - I.save.money)); if (I.menus.isOpen()) I.menus.close(); photo = "sign"; }
        if (f_ == 100 && !I.c.inside()) key(I, K::KeyE);
        if (f_ > 130 && I.c.inside() && !I.c.busy()) { say(true, "walked in"); next(); }
        else if (f_ > 900) { say(false, "never got in"); finish(); }
        break;
      case 2:   // what the room tells you; F
        if (f_ == 10) I.rooms.debugLook(1.6, -3.4, std::atan2(-1.0, -0.35), -0.42, 0);
        if (f_ == 14) I.rooms.debugFree();
        if (f_ == 40) { say(I.prompt.find("urnish") != std::string::npos, "inside it says '" + I.prompt + "'"); photo = "room"; }
        if (f_ == 44) key(I, K::KeyF);
        if (f_ == 60) { say(I.c.building(), "F: build mode"); photo = "build"; }
        if (f_ == 64) { item_ = find(I, [](const FurnitureDef& d) { return d.id == "armchair"; }, 0); next(); }
        break;
      case 3:   // a click on the armchair's card, a click on the floor
        if (!card(I, size_t(item_))) break;
        if (at_ == 1) { click(I, I.c.cardCentre(size_t(item_))); at_ = 2; f_ = 0; }
        if (at_ == 2 && f_ == 8) { say(I.c.hand() == I.D.furniture[size_t(item_)].id, "a click on the card: '" + I.c.hand() + "' in hand"); count_ = I.c.furnitureCount(); money_ = I.save.money; spots_ = ok_ = 0; }
        if (at_ == 2 && f_ > 8) {   // (the floor in front of you, from left to right)
          const int k = (f_ - 9) / 5, ph = (f_ - 9) % 5;
          if (k >= 24) { say(false, "no place for it anywhere on the floor"); next(); break; }
          const vec2 p(I.w * (0.08f + 0.09f * float(k % 6)), I.h * (0.50f + 0.11f * float(k / 6)));
          if (ph == 0) I.plat.pushMouse(p.x, p.y);
          if (ph == 3) { spots_++; if (I.c.ghostFits()) { ok_++; spot_ = p; } }
          if (k >= 23 && ph == 4) { say(ok_ > 2, "it fits at " + std::to_string(ok_) + " of " + std::to_string(spots_) + " places pointed at"); at_ = 3; f_ = 0; }
        }
        if (at_ == 3 && f_ == 2) I.plat.pushMouse(spot_.x, spot_.y);
        if (at_ == 3 && f_ == 6) photo = "hand";
        if (at_ == 3 && f_ == 8) { const double r = I.c.turned(); rot_ = r; key(I, K::KeyR); }
        if (at_ == 3 && f_ == 14) say(std::fabs(I.c.turned() - rot_ - PI / 2) < 0.01 && I.pl.firstPerson(), "R turns it");
        if (at_ == 3 && f_ == 16) click(I, spot_);
        if (at_ == 3 && f_ == 24) { say(I.c.furnitureCount() == count_ + 1 && I.save.money < money_, "a click on the floor puts it there: " + std::to_string(I.c.furnitureCount()) + " pieces, $" + std::to_string(money_ - I.save.money)); photo = "placed"; next(); }
        break;
      case 4: {   // ] and Space; Backspace
        if (f_ == 2) { was_ = I.c.hand(); key(I, K::BracketRight); }
        if (f_ == 8) say(!I.c.hand().empty() && I.c.hand() != was_, "]: '" + I.c.hand() + "' in hand");
        if (f_ == 9) { was_ = I.c.hand(); key(I, K::BracketLeft); }
        if (f_ == 15) { say(!I.c.hand().empty() && I.c.hand() != was_, "[: '" + I.c.hand() + "' in hand"); count_ = I.c.furnitureCount(); y_ = I.pl.pos.y; }
        if (f_ >= 20 && f_ < 20 + 24 * 5 && I.c.furnitureCount() == count_) {
          const int k = (f_ - 20) / 5, ph = (f_ - 20) % 5;
          if (ph == 0) I.plat.pushMouse(I.w * (0.08f + 0.09f * float(k % 6)), I.h * (0.50f + 0.11f * float(k / 6)));
          if (ph == 3 && I.c.ghostFits()) key(I, K::Space, 1);
        }
        if (f_ == 146) { say(I.c.furnitureCount() == count_ + 1 && I.pl.pos.y < y_ + 0.05, "Space puts it down (" + std::to_string(I.c.furnitureCount()) + " pieces), you don't jump"); key(I, K::Backspace); }
        if (f_ == 152) { say(I.c.hand().empty(), "Backspace: the hand is empty"); I.plat.pushMouse(spot_.x, spot_.y); }
        if (f_ == 160) { say(I.c.hovered() >= 0, "the mouse points at a piece"); count_ = I.c.furnitureCount(); before_ = where(I, I.c.hovered()); moved_ = I.c.hovered(); key(I, K::KeyQ); }
        if (f_ == 166) say(!I.c.hand().empty(), "Q takes it up: '" + I.c.hand() + "'");
        if (f_ >= 170 && f_ < 170 + 24 * 5 && !I.c.hand().empty()) {
          const int k = (f_ - 170) / 5, ph = (f_ - 170) % 5;
          if (ph == 0) { to_ = vec2(I.w * (0.53f - 0.09f * float(k % 6)), I.h * (0.50f + 0.11f * float(k / 6))); I.plat.pushMouse(to_.x, to_.y); }
          if (ph == 3 && I.c.ghostFits() && glm::length(to_ - spot_) > I.h * 0.12f) click(I, to_);
        }
        if (f_ == 300) { const dvec3 n = where(I, moved_); say(I.c.furnitureCount() == count_ && glm::length(n - before_) > 0.2, "and it stands " + std::to_string(glm::length(n - before_)).substr(0, 4) + " m further on"); key(I, K::Backspace); }
        if (f_ == 306) I.plat.pushMouse(to_.x, to_.y);
        if (f_ == 314) { money_ = I.save.money; count_ = I.c.furnitureCount(); key(I, K::KeyX); }
        if (f_ == 322) { say(I.c.furnitureCount() == count_ - 1 && I.save.money > money_, "X sells it for $" + std::to_string(I.save.money - money_)); item_ = find(I, [](const FurnitureDef& d) { return d.light > 0 && d.place == "floor"; }, 0); next(); }
        break;
      }
      case 5:   // a lamp: put down, off, on; the right button looks round
        if (!card(I, size_t(item_))) break;
        if (at_ == 1) { click(I, I.c.cardCentre(size_t(item_))); at_ = 2; f_ = 0; count_ = I.c.furnitureCount(); }
        if (at_ == 2 && f_ >= 10 && f_ < 130 && I.c.furnitureCount() == count_) {
          const int k = (f_ - 10) / 5, ph = (f_ - 10) % 5;
          if (ph == 0) { to_ = vec2(I.w * (0.53f - 0.09f * float(k % 6)), I.h * (0.58f + 0.10f * float(k / 6))); I.plat.pushMouse(to_.x, to_.y); }   // (from the right: nothing stands in front there)
          if (ph == 3 && I.c.ghostFits()) click(I, to_);
        }
        if (at_ == 2 && f_ == 140) { say(I.c.furnitureCount() == count_ + 1, "a lamp (" + I.D.furniture[size_t(item_)].name + ") put down"); key(I, K::Backspace); }
        if (at_ == 2 && f_ == 150) { on_ = lampOn(I); key(I, K::KeyE); }
        if (at_ == 2 && f_ == 158) { say(lampOn(I) != on_, std::string("E switches it ") + (on_ ? "off" : "on")); key(I, K::KeyE); }
        if (at_ == 2 && f_ == 170) { fwd_ = dvec3(I.cam.forward()); photo = "lamp"; I.plat.pushMouseButton(2, true); }
        if (at_ == 2 && f_ > 176 && f_ < 200) { I.plat.pushMouseTurn(12, 0); if (f_ == 180 || f_ == 198) SL_INFO("[buildtest] (looking: button %d, relative %d, free %d, view %.2f %.2f)", int(I.c.lookHeld), int(I.plat.relativeMouse()), int(I.c.wantsFreeMouse()), I.cam.forward().x, I.cam.forward().z); }
        if (at_ == 2 && f_ == 204) { say(glm::dot(fwd_, dvec3(I.cam.forward())) < 0.97, "the right mouse button: you look round"); I.plat.pushMouseButton(2, false); }
        if (at_ == 2 && f_ == 212) { say(I.c.wantsFreeMouse(), "let go: the mouse is free again"); photo = "round"; }
        if (at_ == 2 && f_ == 216) { count_ = I.c.furnitureCount(); pos_ = I.pl.pos; I.plat.pushKey(K::KeyS, true); }
        if (at_ == 2 && f_ == 246) { I.plat.pushKey(K::KeyS, false); say(std::hypot(I.pl.pos.x - pos_.x, I.pl.pos.z - pos_.z) > 0.4, "you can walk while you furnish"); }
        if (at_ == 2 && f_ == 250) key(I, K::KeyF);
        if (at_ == 2 && f_ == 260) { say(!I.c.building() && I.c.furnitureCount() == count_, "F: done"); photo = "after"; next(); }
        break;
      case 6: {   // out through the front door, and is it all still there
        if (f_ == 6) I.rooms.debugFree();
        if (f_ == 2) I.rooms.debugLook(I.D.chaletModel.IX - 1.1, I.D.chaletModel.doorZ, PI / 2, -0.05, 0);
        if (f_ == 30) { SL_INFO("[buildtest] at the front door it says '%s'", I.prompt.c_str()); key(I, K::KeyE); }
        if (f_ > 60 && !I.c.inside() && !I.c.busy()) {
          const ChaletHouse& h = I.D.chalets[size_t(house_)];
          say(std::hypot(I.pl.pos.x - h.doorX, I.pl.pos.z - h.doorZ) < 2.5, "out again, in front of the door");
          I.save.write(I.plat);
          Save s(I.save.fileName());
          say(s.load(I.plat) && s.data("chalet")["furniture"].size() == size_t(count_), "saved: " + std::to_string(count_) + " pieces");
          photo = "out"; finish();
        } else if (f_ > 400) { say(false, "never got out"); finish(); }
        break;
      }
      default: finish();
    }
  }

private:
  static dvec3 front(const ChaletHouse& h) { return {std::cos(h.yaw), 0, -std::sin(h.yaw)}; }
  /// in front of its door, `m` metres out, facing it
  void stand(const In& I, const ChaletHouse& h, double m) {
    const dvec3 n = front(h);
    I.pl.teleport(h.doorX + n.x * m, h.doorZ + n.z * m, std::atan2(-n.x, -n.z));
  }
  void door(const In& I) {
    static const int most = std::getenv("SKI_LEGACY_CHALETDOORS") ? std::atoi(std::getenv("SKI_LEGACY_CHALETDOORS")) : 18;
    if (const char* e = std::getenv("SKI_LEGACY_CHALET")) pick_ = std::clamp(std::atoi(e), 0, int(I.D.chalets.size()) - 1);
    if (d_ >= std::min(most, int(I.D.chalets.size()))) { next(); return; }
    const ChaletHouse& h = I.D.chalets[size_t(d_)];
    const dvec3 n = front(h);
    // (from the road, in through the garden gate: every third one in its middle, the others a foot to either side of it; then
    // round to the door, wherever that house has it)
    const dvec3 r(n.z, 0, -n.x);
    const double off = (d_ % 3 - 1) * 0.35;
    if (f_ == 1) { I.pl.setSkisOn(false); I.pl.teleport(h.x + n.x * 10.5 + r.x * (off + 0.17), h.z + n.z * 10.5 + r.z * (off + 0.17), std::atan2(-n.x, -n.z)); seen_ = -1; in_ = false; }
    if (f_ == 6) I.plat.pushKey(platform::Key::KeyW, true);
    const double w = (I.pl.pos.x - h.x) * n.x + (I.pl.pos.z - h.z) * n.z, to = std::hypot(I.pl.pos.x - h.doorX, I.pl.pos.z - h.doorZ);
    if (!in_ && w < 7.0) { in_ = true; I.pl.teleport(I.pl.pos.x, I.pl.pos.z, std::atan2(h.doorX - I.pl.pos.x, h.doorZ - I.pl.pos.z)); }
    const bool says = I.prompt.find(h.name) != std::string::npos;
    if (f_ > 6 && seen_ < 0 && says) seen_ = to;
    if (f_ == 460 || (f_ > 40 && f_ < 460 && says && to < 0.9)) {
      I.plat.pushKey(platform::Key::KeyW, false);
      const bool ok = seen_ >= 0 && to < 1.6;
      SL_INFO("[buildtest] %s: gate %s (%+.2f m off its middle), '%s' from %.1f m off, you stop %.2f m from its door spot, %.2f m over its floor, %d frames -> %s", h.name.c_str(), in_ || says ? "passed" : "STUCK", off, I.prompt.c_str(), seen_, to, I.pl.pos.y - h.y, f_, ok ? "ok" : "BAD");
      bad_ += !ok; f_ = 461;
    }
    if (f_ >= 467) { d_++; f_ = 0; }
  }
  /// that card on the screen (the wheel over the column until it is)
  bool card(const In& I, size_t i) {
    if (at_ > 0) return true;
    const vec2 p = I.c.cardCentre(i);
    if (p.x >= 0) { at_ = 1; f_ = 0; return true; }
    if (f_ == 2) I.plat.pushMouse(I.w * 0.85f, I.h * 0.5f);   // (over the column: there the wheel scrolls)
    if (f_ > 6 && f_ % 4 == 0) I.plat.pushWheel(f_ < 400 ? -2.f : 2.f);
    if (f_ > 800) { say(false, "the card of '" + I.D.furniture[i].name + "' never came"); next(); }
    return false;
  }
  template <class F> int find(const In& I, F is, int other) const { for (size_t i = 0; i < I.D.furniture.size(); i++) if (is(I.D.furniture[i])) return int(i); return other; }
  void key(const In& I, platform::Key k, int frames = 3) { I.plat.pushKey(k, true); up_ = k; upAt_ = f_ + frames; }
  void click(const In& I, vec2 p) { I.plat.pushMouse(p.x, p.y); I.plat.pushMouseButton(1, true); btn_ = 1; btnAt_ = f_ + 2; }
  static dvec3 where(const In& I, int i) { const auto& F = I.save.data("chalet")["furniture"]; return i >= 0 && size_t(i) < F.size() ? dvec3(F[size_t(i)].value("x", 0.0), 0, F[size_t(i)].value("z", 0.0)) : dvec3(0); }
  static bool lampOn(const In& I) { const auto& F = I.save.data("chalet")["furniture"]; return !F.empty() && F.back().value("on", false); }
  void say(bool ok, const std::string& s) { SL_INFO("[buildtest] %s -> %s", s.c_str(), ok ? "ok" : "BAD"); bad_ += !ok; }
  void next() { step_++; f_ = 0; at_ = 0; }
  void finish() { SL_INFO("[buildtest] done, %d bad", bad_); done = true; }

  int step_ = 0, f_ = 0, at_ = 0, d_ = 0, bad_ = 0, pick_ = 6, house_ = 0, item_ = 0, count_ = 0, spots_ = 0, ok_ = 0, moved_ = -1;
  platform::Key up_ = platform::Key::Unknown;
  int upAt_ = 0, btn_ = 0, btnAt_ = 0;
  double seen_ = -1, rot_ = 0, y_ = 0;
  long long money_ = 0;
  bool on_ = false, in_ = false;
  vec2 spot_{0}, to_{0};
  dvec3 before_{0}, fwd_{0}, pos_{0};
  std::string was_;
};
} // namespace sl
