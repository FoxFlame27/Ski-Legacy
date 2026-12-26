// What the picture says about your skiing (src/ui/racehud.js best(), src/game/bests.js), in the live family; the trick's
// name is the HUD's own (Hud::trick):
//   the personal best    flush with the picture's right edge: "Personal best" / "Milestone" on green over what it is and
//                        the value with its unit on white (free ride only), announced once: a new top speed (from 50
//                        km/h, 2 km/h over the old one, once you are 4 km/h off the peak), the longest jump (10 m, +1 m),
//                        the biggest air (1.2 s, +0.15 s), distance milestones
//   the bill             the medical centre's, when they have brought you in: the printed sheet, the total, PAID
#pragma once
#include "core/math.h"
#include "engine/ui.h"
#include <string>
#include <vector>

namespace sl {
class Save;

class Popups {
public:
  /// (counted only)
  void trick(const std::string& name, int points, int total, int landed, double now);
  void best(const std::string& kicker, const std::string& title, const std::string& value, const std::string& unit, double now);
  /// the medical centre's bill: what was done, the fee taken (0: free), what the next time costs, what is left
  void bill(const std::string& what, int fee, int next, long long left, double now);
  /// bests.js update(): every frame while playing; busy: a race runs. True when a card came up (the chime).
  bool updateBests(double dt, bool skiing, double speed, bool air, double airTime, const dvec3& pos, bool lastLandingCrash, Save& save, bool busy, double now);
  void draw(Ui& ui, bool inRace, double now);
  int trickCount() const { return trickN_; }

private:
  struct Card { std::string kicker, name, value, tag; int q = 0; int total = -1; double at = -100, life = 2.3; int seed = 0; bool best = false; };
  void drawCard(Ui& ui, const Card& c, float top, double now) const;
  void drawBill(Ui& ui, double now) const;
  Card best_;
  struct Bill { std::string what; int fee = 0, next = 0; long long left = 0; double at = -100; } bill_;
  int trickN_ = 0;
  // bests.js
  struct Q { std::string kicker, title, value, unit; double delay = 0; };
  std::vector<Q> queue_;
  double speedBest_ = -1, peak_ = 0, cooldown_ = 0, milestoneKm_ = -1;
  bool wasAir_ = false;
  dvec2 takeoff_{0};
};

} // namespace sl
