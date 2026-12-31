// SKI_LEGACY_DEBUG=shoptest: through every door of every shop you can walk into (game/shop_walk): in, a photo from the
// door and from the middle, a random walk (never through a wall), out again (free ground, not inside anything).
#pragma once
#include "core/log.h"
#include "game/shop_walk.h"
#include "player/player.h"
#include <cstdlib>
#include <string>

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
        SL_INFO("[shoptest] %s: walked over %d squares (%.0f m2), least room %.2f m%s", id.c_str(), squares, squares * 0.0025, worst, worst < 0.12 || !s.inside() ? " BAD" : "");
        if (worst < 0.12 || !s.inside()) bad_++;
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
  void next(ShopWalk& s) { while (!only_.empty() && i_ < int(s.count()) && only_.find(s.debugWhat(size_t(i_))) == std::string::npos) i_++; }
  static void turn(Player& pl, double yaw) { pl.heading = yaw; }
  std::string only_;
  int i_ = -1, step_ = 0, k_ = 0, n_ = 0, bad_ = 0;
  double t_ = 0, yaw_ = 0;
  dvec3 at_{0};
};
} // namespace sl
