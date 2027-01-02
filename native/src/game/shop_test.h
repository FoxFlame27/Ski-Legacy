// SKI_LEGACY_DEBUG=shoptest: through every door of every shop you can walk into (game/shop_walk): in, a photo from the
// door and from the middle, a random walk (never through a wall), out again (free ground, not inside anything).
#pragma once
#include "core/log.h"
#include "game/shop_walk.h"
#include "player/player.h"
#include <cstdlib>
#include <string>

/// (SKI_LEGACY_SHOP: "shop_pastel" = every one of them, "shop_pastel_8" = that one)
inline bool shopWanted(const std::string& list, const std::string& what, int i) {
  const std::string l = "," + list + ",";
  return l.find("," + what + ",") != std::string::npos || l.find("," + what + "_" + std::to_string(i) + ",") != std::string::npos;
}

namespace sl {
class ShopTest {
public:
  bool on = false, done = false;
  /// a photo is due under this name
  std::string photo;
  void frame(ShopWalk& s, Player& pl, double dt) {
    photo.clear();
    if (done) return;
    if (i_ < 0) { i_ = 0; if (const char* e = std::getenv("SKI_LEGACY_SHOP")) only_ = e; next(s); }
    if (i_ >= int(s.count())) { SL_INFO("[shoptest] done, %d shops, %d bad", n_, bad_); done = true; return; }
    t_ += dt;
    const std::string id = s.debugWhat(size_t(i_)) + "_" + std::to_string(i_);
    switch (step_) {
      case 0: s.debugEnter(size_t(i_), 0); t_ = 0; step_ = 1; break;
      case 1:   // (until its whole room is there)
        if (s.debugReady() && t_ > 2.5) { SL_INFO("[shoptest] %s: '%s' in after %.1f s at %.1f, %.2f, %.1f", id.c_str(), s.name().c_str(), t_, pl.pos.x, pl.pos.y, pl.pos.z); photo = id + "_a"; step_ = 2; t_ = 0; yaw_ = pl.heading; }
        else if (t_ > 60) { SL_INFO("[shoptest] %s: BAD its room never came", id.c_str()); bad_++; step_ = 4; }
        break;
      case 2: turn(pl, yaw_ + PI * 0.5 * (k_ + 1)); if (t_ > 0.6) { photo = id + "_" + std::string(1, char('b' + k_)); t_ = 0; if (++k_ >= 3) { k_ = 0; step_ = 3; } } break;
      case 3: {
        double worst = 0;
        const int squares = s.debugWalk(size_t(i_), 240, &worst);
        SL_INFO("[shoptest] %s: walked over %d squares (%.0f m2), least room %.2f m%s", id.c_str(), squares, squares * 0.0025, worst, worst < 0.12 || squares < 900 || !s.inside() ? " BAD" : "");   // (at least 2 m2: "0 m2" went by as good once)
        if (worst < 0.12 || squares < 900 || !s.inside()) bad_++;
        photo = ""; step_ = 5; t_ = 0; break;
      }
      case 5: if (t_ > 0.8) { photo = id + "_m"; step_ = 6; t_ = 0; } break;   // (from wherever the walk ended)
      case 6: if (t_ > 0.3) { step_ = 4; } break;
      case 4: {
        s.debugLeave();
        SL_INFO("[shoptest] %s: out at %.1f, %.2f, %.1f", id.c_str(), pl.pos.x, pl.pos.y, pl.pos.z);
        at_ = pl.pos; t_ = 0; step_ = 7; break;
      }
      case 7:
        if (t_ < 0.08) break;   // (the self-test's own keys walk you on)
        if (glm::length(pl.pos - at_) > 0.6) { SL_INFO("[shoptest] %s: BAD pushed %.2f m away outside", id.c_str(), glm::length(pl.pos - at_)); bad_++; }
        { std::string p; s.interact(p, false); if (p.empty()) { SL_INFO("[shoptest] %s: BAD no prompt at the door", id.c_str()); bad_++; } }
        photo = id + "_out"; n_++; i_++; next(s); step_ = 0; t_ = 0; break;
    }
  }
private:
  void next(ShopWalk& s) { while (!only_.empty() && i_ < int(s.count()) && !shopWanted(only_, s.debugWhat(size_t(i_)), i_)) i_++; }
  static void turn(Player& pl, double yaw) { pl.heading = yaw; }
  std::string only_;
  int i_ = -1, step_ = 0, k_ = 0, n_ = 0, bad_ = 0;
  double t_ = 0, yaw_ = 0;
  dvec3 at_{0};
};

// SKI_LEGACY_DEBUG=shopdoor: the same doors on your own feet, with nothing but the key for walking: from 4 m in front of each
// one straight in, turned round, and out again.
class ShopDoorTest {
public:
  bool done = false;
  std::string photo;
  float forward = 0;   // (the walking key)
  void frame(ShopWalk& s, Player& pl, double dt) {
    photo.clear(); forward = 0;
    if (done) return;
    t_ += dt;
    const std::string id = i_ < int(s.count()) ? s.debugWhat(size_t(i_)) + "_" + std::to_string(i_) + "d" + std::to_string(door_) : "";
    auto next = [&]() { step_ = 0; t_ = 0; door_++; dvec3 p; double y; if (!s.debugDoor(size_t(i_), size_t(door_), p, y)) { door_ = 0; i_++; } };
    if (i_ >= int(s.count())) { SL_INFO("[shopdoor] done, %d doors, %d bad", n_, bad_); done = true; return; }
    switch (step_) {
      case 0: {
        if (!s.debugDoor(size_t(i_), size_t(door_), at_, yaw_)) { SL_INFO("[shopdoor] %s: BAD no place in front of it", id.c_str()); bad_++; next(); return; }
        const dvec3 o(std::sin(yaw_), 0, std::cos(yaw_));
        pl.setSkisOn(false); pl.teleport(at_.x + o.x * 3, at_.z + o.z * 3, yaw_ + PI); step_ = 1; t_ = 0; break;
      }
      case 1: if (t_ > 1.2) { std::string p; s.interact(p, false); photo = id + "_1"; say_ = p; step_ = 2; t_ = 0; } break;
      case 2:
        forward = 1;
        if (s.inside()) { n_++; SL_INFO("[shopdoor] %s: '%s' walked in after %.1f s (prompt before: '%s')", id.c_str(), s.name().c_str(), t_, say_.c_str()); step_ = 3; t_ = 0; }
        else if (t_ > 7) { n_++; bad_++; SL_INFO("[shopdoor] %s: BAD not in after 7 s, standing at %.2f, %.2f, %.2f, %.2f m from the door", id.c_str(), pl.pos.x, pl.pos.y, pl.pos.z, std::hypot(pl.pos.x - at_.x, pl.pos.z - at_.z)); photo = id + "_stuck"; next(); }
        break;
      case 3: if (t_ > 1.4) { photo = id + "_2"; pl.teleport(pl.pos.x, pl.pos.z, yaw_); step_ = 4; t_ = 0; } break;
      case 4:
        forward = t_ > 0.3 ? 1.f : 0.f;
        if (!s.inside()) { SL_INFO("[shopdoor] %s: out again after %.1f s at %.1f, %.2f, %.1f", id.c_str(), t_, pl.pos.x, pl.pos.y, pl.pos.z); next(); }
        else if (t_ > 7) { bad_++; SL_INFO("[shopdoor] %s: BAD not out after 7 s, standing at %.2f, %.2f, %.2f", id.c_str(), pl.pos.x, pl.pos.y, pl.pos.z); photo = id + "_stuckin"; s.debugLeave(); next(); }
        break;
    }
  }
private:
  int i_ = 0, door_ = 0, step_ = 0, n_ = 0, bad_ = 0;
  double t_ = 0, yaw_ = 0;
  dvec3 at_{0};
  std::string say_;
};

// SKI_LEGACY_DEBUG=shopstroll: through every door, then all over the room with nothing but the walking key, turning as with the
// mouse, in the running game (its people and all): straight on from the door, then to places far from one another. (Jan 2 2027,
// the user: "you still cant walk inside there is like an invisble barrier"; the tests above only went in and out.)
class ShopStrollTest {
public:
  bool done = false;
  std::string photo;
  float forward = 0;
  void frame(ShopWalk& s, Player& pl, double dt) {
    photo.clear(); forward = 0;
    if (done) return;
    if (!set_) { set_ = true; if (const char* e = std::getenv("SKI_LEGACY_SHOP")) only_ = e; skip(s); }
    if (i_ >= int(s.count())) { SL_INFO("[shopstroll] done, %d rooms, %d places reached, %d bad", n_, got_, bad_); done = true; return; }
    t_ += dt;
    const size_t i = size_t(i_);
    const std::string id = s.debugWhat(i) + "_" + std::to_string(i_) + "d" + std::to_string(door_);
    const double sp = std::hypot(pl.vel.x, pl.vel.z);
    if (step_ >= 2 && !s.inside()) { SL_INFO("[shopstroll] %s: BAD not in the room any more at %.2f, %.2f", id.c_str(), pl.pos.x, pl.pos.z); bad_++; next(s); return; }
    if (step_ >= 2) low_ = std::min(low_, s.debugRoom(i, pl.pos));
    switch (step_) {
      case 0: {
        dvec3 p; double y;
        if (!s.debugDoor(i, size_t(door_), p, y)) { door_ = 0; i_++; skip(s); t_ = 0; return; }
        s.debugEnter(i, size_t(door_)); n_++; low_ = 9; slow_ = 0; walked_ = 0; step_ = 1; t_ = 0; break;
      }
      case 1:
        if (t_ < 1.0 || (!s.debugReady() && t_ < 25)) break;
        yaw_ = pl.heading; from_ = last_ = pl.pos; ahead_ = s.debugAhead(i, pl.pos, yaw_, 3.0); step_ = 2; t_ = 0; break;
      case 2:   // (just the key, straight on from the door)
        forward = 1;
        if (t_ > 2.6) {
          const double l = std::hypot(pl.pos.x - from_.x, pl.pos.z - from_.z);
          const bool bad = l < ahead_ - 0.35;
          SL_INFO("[shopstroll] %s: '%s' straight on %.2f m (free: %.2f m)%s", id.c_str(), s.name().c_str(), l, ahead_, bad ? " BAD" : "");
          if (bad) bad_++;
          to_ = s.debugFar(i, size_t(door_), 6); k_ = 0; step_ = 3; t_ = 0;
        }
        break;
      case 3:
        if (k_ >= int(to_.size())) { step_ = 5; t_ = 0; break; }
        way_ = s.debugWay(i, pl.pos, to_[size_t(k_)]); w_ = 0; long_ = double(way_.size()) * 0.055; step_ = 4; t_ = 0; stuck_ = 0;
        if (way_.empty()) { SL_INFO("[shopstroll] %s: BAD no way to place %d", id.c_str(), k_); bad_++; k_++; step_ = 3; }
        break;
      case 4: {
        const dvec3 e = to_[size_t(k_)];
        walked_ += std::hypot(pl.pos.x - last_.x, pl.pos.z - last_.z); last_ = pl.pos;
        if (std::hypot(pl.pos.x - e.x, pl.pos.z - e.z) < 0.16) {
          got_++; if (k_ == 0 || k_ == 2) photo = id + "_" + std::to_string(k_);
          k_++; step_ = 3; t_ = 0; break;
        }
        while (w_ + 1 < way_.size() && std::hypot(way_[w_].x - pl.pos.x, way_[w_].z - pl.pos.z) < 0.22) w_++;
        const double want = std::atan2(way_[w_].x - pl.pos.x, way_[w_].z - pl.pos.z);
        pl.setLook(want, -0.05); forward = 1;
        stuck_ = sp < 0.25 && t_ > 0.5 ? stuck_ + dt : 0; slow_ = std::max(slow_, stuck_);
        if (t_ > long_ / 1.2 + 6) {
          SL_INFO("[shopstroll] %s: BAD place %d not reached: stuck at %.2f, %.2f, %.2f m short, room round you %.2f m", id.c_str(), k_, pl.pos.x, pl.pos.z, std::hypot(pl.pos.x - e.x, pl.pos.z - e.z), s.debugRoom(i, pl.pos));
          bad_++; photo = id + "_stuck" + std::to_string(k_); k_++; step_ = 3; t_ = 0;
        }
        break;
      }
      case 5:
        SL_INFO("[shopstroll] %s: %zu places, %.0f m walked, longest standstill %.1f s, never nearer to anything than %.2f m%s", id.c_str(), to_.size(), walked_, slow_, low_, low_ < 0.2 || slow_ > 2.5 ? " BAD" : "");
        if (low_ < 0.2 || slow_ > 2.5) bad_++;
        {   // (then to the place nearest to whoever stands there, for a picture of them)
          double best = 1e9; dvec3 to(0);
          for (const dvec3& p : to_) { dvec3 w; if (s.debugWho(i, p, w)) if (const double d = std::hypot(p.x - w.x, p.z - w.z); d > 1.0 && d < best) { best = d; to = p; who_ = w; } }
          way_.clear();
          if (best < 1e8) way_ = s.debugWay(i, pl.pos, to);
          if (way_.empty()) { next(s); break; }
          w_ = 0; step_ = 6; t_ = 0;
        }
        break;
      case 6: {
        while (w_ + 1 < way_.size() && std::hypot(way_[w_].x - pl.pos.x, way_[w_].z - pl.pos.z) < 0.22) w_++;
        pl.setLook(std::atan2(way_[w_].x - pl.pos.x, way_[w_].z - pl.pos.z), -0.05); forward = 1;
        if (std::hypot(pl.pos.x - way_.back().x, pl.pos.z - way_.back().z) < 0.25 || t_ > 25) { step_ = 7; t_ = 0; }
        break;
      }
      case 7:
        pl.setLook(std::atan2(who_.x - pl.pos.x, who_.z - pl.pos.z), -0.08);
        if (t_ > 0.7 && t_ - dt <= 0.7) photo = id + "_who";
        if (t_ > 1.1) next(s);
        break;
    }
  }
private:
  void skip(ShopWalk& s) { while (!only_.empty() && i_ < int(s.count()) && !shopWanted(only_, s.debugWhat(size_t(i_)), i_)) i_++; }
  void next(ShopWalk& s) { if (s.inside()) s.debugLeave(); door_++; step_ = 0; t_ = 0; }
  std::string only_;
  bool set_ = false;
  int i_ = 0, door_ = 0, step_ = 0, k_ = 0, n_ = 0, got_ = 0, bad_ = 0;
  size_t w_ = 0;
  double t_ = 0, yaw_ = 0, ahead_ = 0, low_ = 9, slow_ = 0, stuck_ = 0, walked_ = 0, long_ = 0;
  dvec3 from_{0}, last_{0}, who_{0};
  std::vector<dvec3> to_, way_;
};
} // namespace sl
