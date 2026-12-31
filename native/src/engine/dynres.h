// The 3D's resolution, chosen while you play (what other games call dynamic resolution): when the graphics chip can't
// draw the picture in time, it is drawn a step smaller and brought back up to the screen's size (shaders_post.h
// kUpscaleFS / kCrispFS); when there is room again, a step finer. The menus and the display stay at the screen's own.
//
// How long the chip needed is told by the marks behind each frame's orders (engine/frame_pace.h): over 14.4 ms it gets
// a smaller picture at once, by as much as it takes, under 11.6 ms a slightly finer one. A change costs nothing: the
// buffers are made for the largest size (Renderer::setTopScale), a smaller picture fills a part of them.
//
// Where a driver has no such marks (or they say nothing), as before: what a frame costs is told from the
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
    cn_ = 0; clo_ = chi_ = calm_ = blind_ = top_ = 0;
  }
  /// the chip's time for the last n finished frames, ms: at least, at most
  void chip(int n, double atLeast, double atMost) { cn_ += n; clo_ += n * atLeast; chi_ += n * atMost; }
  /// for how long there has been room for more than `most` (s)
  double atTop() const { return top_; }
  void limits(double least, double most) { least_ = least; most_ = std::max(least, most); scale_ = std::clamp(scale_, least_, most_); }
  /// a frame: how long it took and how long this thread worked in it (s). true: the scale changed
  bool frame(double dt, double own) {
    if (!(dt > 0) || dt > 0.35) { n_ = late_ = cn_ = 0; sum_ = own_ = clo_ = chi_ = 0; return false; }   // (a load, a dialog, the window dragged: says nothing)
    if (settle_ > 0) { settle_ -= dt; cn_ = 0; clo_ = chi_ = 0; return false; }                         // (the frames right after a change)
    n_++; sum_ += dt; own_ += std::min(own, dt);
    if (dt > goal_ * 1.25) late_++;
    if (blind_ < 4 && cn_ >= 8 && sum_ >= 0.3) return byChip();
    if (sum_ < 0.7 || n_ < 16) return false;
    cn_ = 0; clo_ = chi_ = 0;
    const double t = sum_, share = double(late_) / n_, mine = own_ / n_;
    if (blind_ >= 4 && (blind_ += t) > 64) blind_ = 0;                                 // (after a minute the marks get another chance)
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
  bool byChip() {
    const double t = sum_, lo = clo_ / cn_, hi = chi_ / cn_, ms = (lo + hi) / 2, late = double(late_) / n_, mine = own_ / n_;
    n_ = late_ = cn_ = 0; sum_ = own_ = clo_ = chi_ = 0;
    ownLate_ = mine > TARGET ? ownLate_ + t : std::max(0.0, ownLate_ - t);
    if (ms > 14.4 || (late > 0.2 && ms > 12.8)) {
      calm_ = top_ = blind_ = 0;
      return go(scale_ * std::clamp(std::sqrt(13.0 / ms), 0.80, 0.98), 0.12);
    }
    // (late all the time although neither the program nor the chip is: the marks lie on this driver)
    blind_ = late > 0.4 && mine < 0.011 ? blind_ + t : std::max(0.0, blind_ - t);
    if (hi > 11.6 || late > 0.08) { calm_ = 0; return false; }
    if ((calm_ += t) < 1.5) return false;
    calm_ = 1.0;
    if (scale_ >= most_ - 1e-6) { top_ += t; return false; }
    return go(scale_ * std::min(1.03, std::sqrt(12.4 / std::max(hi, 4.0))), 0.12);
  }
  bool go(double s, double settle = 0.5) {
    s = std::clamp(s, least_, most_);
    if (s > scale_ && most_ - s < 0.02) s = most_;                                     // (only on the way up: a small step down stays one)
    if (std::fabs(s - scale_) < 1e-6) return false;
    scale_ = s; settle_ = settle;
    return true;
  }
  double scale_ = 1, least_ = 0.6, most_ = 1, sum_ = 0, own_ = 0, good_ = 0, hold_ = HOLD, tried_ = 0, settle_ = 0, ownLate_ = 0, goal_ = TARGET;
  double clo_ = 0, chi_ = 0, calm_ = 0, blind_ = 0, top_ = 0;
  int n_ = 0, late_ = 0, cn_ = 0;
  bool probing_ = false, down_ = false;
};
} // namespace sl
