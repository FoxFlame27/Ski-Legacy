// The frames' rhythm: the program never runs more than one picture ahead of the graphics chip, it knows how long the chip
// takes for one, and the game's clock moves by whole refreshes of the screen.
//
// (Dec 31 2026, the user: "the lag during racing is unplayable", "make sure there's no stutters".) Left alone, a driver
// takes several frames' orders in at once and then holds the program up for all of them together: the time from frame to
// frame, by which everything on the screen moves, jumped between 4 and 40 ms although the screen showed a picture at
// every other refresh. With a mark behind each frame's orders the program waits for the last but one.
#pragma once
#include "gfx/gfx.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace sl {

class GpuPace {
public:
  /// the frame's orders are given (just before it is shown)
  void given(gfx::Device& d, double now) {
    if (n_ == 2) { if (!d.passed(q_[0].mark, 0.05)) d.passed(q_[0].mark, 1.0); drop(); }   // (never more than two)
    const uint64_t m = d.mark();
    if (!m) { works_ = false; return; }
    works_ = true;
    q_[n_++] = {m, now, now};
  }
  /// a look at how far the chip is: the more often, the better its time is known
  void look(gfx::Device& d, double now) {
    while (n_ > 0 && d.passed(q_[0].mark, 0)) done(q_[0].seen, now);
    for (int i = 0; i < n_; i++) q_[i].seen = now;
  }
  /// before the next frame starts: waits until the chip is on the last one. clock: the time, after waiting
  template <class Clock> void keepUp(gfx::Device& d, Clock clock) {
    look(d, clock());
    while (n_ > 1) {
      const double t0 = clock();
      const bool ok = d.passed(q_[0].mark, 0.1);
      const double t1 = clock();
      if (!ok) return;                                         // (a tenth of a second: something else is going on)
      done(t1 - t0 > 0.0002 ? t1 : q_[0].seen, t1);
      if (n_ > 0) q_[0].seen = t1;
    }
  }
  /// time to spare before the screen's next refresh: spent watching the chip instead (then its time is known exactly)
  template <class Clock> void watch(gfx::Device& d, double seconds, Clock clock) {
    const double end = clock() + seconds;
    while (n_ > 0) {
      const double t0 = clock();
      if (end - t0 < 0.0003) return;
      const bool ok = d.passed(q_[0].mark, end - t0);
      const double t1 = clock();
      if (!ok) { for (int i = 0; i < n_; i++) q_[i].seen = t1; return; }
      done(t1 - t0 > 0.0002 ? t1 : q_[0].seen, t1);
      for (int i = 0; i < n_; i++) q_[i].seen = t1;
    }
  }
  bool works() const { return works_; }
  /// what the chip needed for the frames finished since the last call, ms: at least, at most (n: how many)
  int take(double& atLeast, double& atMost) {
    const int n = count_;
    atLeast = n ? lo_ / n : 0; atMost = n ? hi_ / n : 0;
    count_ = 0; lo_ = hi_ = 0;
    return n;
  }

private:
  struct Q { uint64_t mark = 0; double at = 0, seen = 0; };    // (when it was given, when it was last seen unfinished)
  void drop() { q_[0] = q_[1]; n_--; }
  void done(double after, double by) {                         // (the first one: finished somewhere between the two)
    const double from = std::max(q_[0].at, last_);
    // (not known to within 10 ms: the program was busy with something long in between; that says nothing about the chip)
    if (by - std::max(after, from) < 0.010) { lo_ += std::max(0.0, after - from) * 1000; hi_ += std::max(0.0, by - from) * 1000; count_++; }
    last_ = std::max(last_, (std::max(after, from) + by) / 2);
    drop();
  }
  Q q_[2];
  int n_ = 0, count_ = 0;
  double lo_ = 0, hi_ = 0, last_ = 0;
  bool works_ = false;
};

/// The time the game moves on by, from the time measured: a frame shown one refresh after the last gets exactly one
/// refresh, however early or late the program was woken. What is left over is carried on: the clock stays right.
class FrameClock {
public:
  void screen(double hz) { t_ = hz >= 30 && hz <= 400 ? 1 / hz : 0; }
  double step(double raw) {
    if (t_ <= 0 || raw > 0.15 || raw <= 0) { owed_ = 0; return raw; }
    // (a little of what is left over goes into every frame: a screen of 59.94 Hz calls itself 60, and it would add up to a jump)
    const double want = std::max(0.0, raw + owed_), n = std::round(want / t_), off = want - n * t_;
    const double dt = n >= 1 && n <= 4 && std::fabs(off) < 0.36 * t_ ? n * t_ + 0.04 * off : want;
    owed_ = std::clamp(raw + owed_ - dt, -t_, t_);
    return dt;
  }

private:
  double t_ = 0, owed_ = 0;
};

} // namespace sl
