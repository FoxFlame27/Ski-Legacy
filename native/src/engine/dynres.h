// The 3D's resolution, chosen while you play (what other games call dynamic resolution): when the graphics chip can't
// draw the picture in time, it is drawn a step smaller and brought back up to the screen's size (shaders_post.h
// kUpscaleFS / kCrispFS); when there is room again, a step finer. The menus and the display stay at the screen's own.
//
// What a frame costs the chip can't be asked everywhere (Apple's OpenGL has no working timers), so it is told from the
// outside: a frame that comes later than this program itself needed for it was held up by the chip. (Where the program
// alone takes longer than a 60th, the goal is the next one it can keep, a 30th: a smaller picture wouldn't help it.)
// With the screen's rhythm on (vsync) a frame never comes early, so whether there is room is found out by trying: after
// some good seconds one step finer; if frames then come late, back again, and the next try waits twice as long. So it
// settles, and doesn't swing.
#pragma once
#include <algorithm>
#include <cmath>

namespace sl {
class DynRes {
public:
  static constexpr double TARGET = 1.0 / 60, STEP = 0.92;   // (a step: 15 % of the pixels)
  /// start: the first guess; least / most: its limits
  void begin(double start, double least, double most) {
    least_ = least; most_ = std::max(least, most);
    scale_ = std::clamp(start, least_, most_);
    n_ = late_ = 0; sum_ = own_ = good_ = tried_ = 0; hold_ = HOLD; settle_ = 1.5; probing_ = down_ = false; ownLate_ = 0; goal_ = TARGET;
  }
  void limits(double least, double most) { least_ = least; most_ = std::max(least, most); scale_ = std::clamp(scale_, least_, most_); }
  /// a frame: how long it took and how long this thread worked in it (s). true: the scale changed
  bool frame(double dt, double own) {
    if (!(dt > 0) || dt > 0.35) { n_ = late_ = 0; sum_ = own_ = 0; return false; }   // (a load, a dialog, the window dragged: says nothing)
    if (settle_ > 0) { settle_ -= dt; return false; }                                 // (the frames right after a change)
    n_++; sum_ += dt; own_ += std::min(own, dt);
    if (dt > goal_ * 1.25) late_++;
    if (sum_ < 0.7 || n_ < 16) return false;
    const double t = sum_, share = double(late_) / n_, mine = own_ / n_;
    n_ = late_ = 0; sum_ = own_ = 0;
    ownLate_ = mine > TARGET ? ownLate_ + t : std::max(0.0, ownLate_ - t);
    const double goal = TARGET * std::clamp(std::ceil(mine * 1.04 / TARGET), 1.0, 4.0);
    if (goal != goal_) { goal_ = goal; good_ = 0; return false; }                      // (counted anew against it)
    if (share > 0.3) {
      good_ = 0;
      if (probing_) { hold_ = std::min(hold_ * 2, 240.0); probing_ = false; }          // (that step was too much: a longer wait before the next try)
      const bool again = down_; down_ = true;
      return go(scale_ * (again ? STEP * STEP : STEP));                                // (still late right after a step down: two at once)
    }
    down_ = false;
    if (probing_ && (tried_ += t) > 6) { probing_ = false; hold_ = HOLD; }              // (it holds)
    if (share > 0.06) { good_ = 0; return false; }
    if ((good_ += t) < hold_ || scale_ >= most_) return false;
    probing_ = true; tried_ = 0; good_ = 0;
    return go(scale_ / STEP);
  }
  double scale() const { return scale_; }
  /// for how long the program itself has been the slow part (s)
  double ownLate() const { return ownLate_; }

private:
  static constexpr double HOLD = 6;
  bool go(double s) {
    s = std::clamp(s, least_, most_);
    if (std::fabs(s - most_) < 0.02) s = most_;
    if (std::fabs(s - scale_) < 1e-6) return false;
    scale_ = s; settle_ = 0.5;
    return true;
  }
  double scale_ = 1, least_ = 0.6, most_ = 1, sum_ = 0, own_ = 0, good_ = 0, hold_ = HOLD, tried_ = 0, settle_ = 0, ownLate_ = 0, goal_ = TARGET;
  int n_ = 0, late_ = 0;
  bool probing_ = false, down_ = false;
};
} // namespace sl
