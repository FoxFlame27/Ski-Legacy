// Hands at a steering wheel (Jan 1 2027, the user's own video: "look at how the hands are on the steering wheel here and how
// they grip and change position and how it's full degree turning"). Both hands hold the rim at a quarter to three and go
// round with it. In a bigger turn one hand pushes the rim over the top while the other one lets go, reaches over and takes
// hold again on the far side, then pulls it down; hand over hand, one of the two always on the rim. Back to straight the
// same way, and then both settle at a quarter to three again.
// Angles: clockwise as the driver sees them, from the top of the wheel; the rim's own ones from its own top.
#pragma once
#include <algorithm>
#include <cmath>

namespace sl {

struct WheelHands {
  static constexpr double REST = 1.47;
  struct Hand {
    double h = 0;                  // where on the rim it holds (or held last)
    double to = 0, t = -1, T = 0;  // reaching: the place on the rim it will take, since when, for how long (t < 0: it holds)
    double c = 0;                  // where it is now
    double away = 0;               // 0 on the rim .. 1 in the middle of its way through the air
    double far = 0;                // how long that way is
    bool free() const { return t >= 0; }
  } hand[2];                       // (left, right)
  double turn = 0, speed = 0, still = 0;
  bool set = false;

  static double rest(int i) { return i == 0 ? -REST : REST; }
  void reset(double w) {
    for (int i = 0; i < 2; i++) { hand[i] = Hand{}; hand[i].h = rest(i) - w; hand[i].c = rest(i); }
    turn = w; speed = 0; still = 1; set = true;
    if (std::fabs(w) < 0.9) for (int i = 0; i < 2; i++) { hand[i].h = rest(i); hand[i].c = rest(i) + w; }
  }
  /// w: how far the wheel is turned (clockwise)
  void step(double dt, double w) {
    if (!set || std::fabs(w - turn) > 2.5) reset(w);
    dt = std::clamp(dt, 1e-4, 0.1);
    speed += ((w - turn) / dt - speed) * (1 - std::exp(-dt * 30));
    turn = w;
    still = std::fabs(speed) < 0.35 ? still + dt : 0;
    for (int i = 0; i < 2; i++) {
      Hand& H = hand[i];
      if (!H.free()) { H.c = H.h + w; H.away = 0; continue; }
      H.t += dt;
      const double s = std::min(1.0, H.t / H.T), e = s * s * s * (s * (s * 6 - 15) + 10);
      H.c = H.h + (H.to - H.h) * e + w;
      H.away = std::sin(3.14159265 * s);
      if (s >= 1) { H.h = H.to; H.t = -1; H.away = 0; H.c = H.h + w; }
    }
    if (hand[0].free() || hand[1].free()) return;
    const double quick = std::clamp((std::fabs(speed) - 2.5) / 4, 0.0, 1.0);
    if (std::fabs(speed) > 0.45) {
      // d: the way it turns; u: an angle that way round (the pulling hand starts at +REST, the pushing one at -REST)
      const double d = speed > 0 ? 1 : -1;
      const int pull = d > 0 ? 1 : 0, push = 1 - pull;
      const double a = d * hand[pull].c, b = d * hand[push].c;
      const bool low = a > 2.20 - 0.40 * quick, over = b > 0.80 + 0.15 * quick;
      if (over && (!low || b - 0.80 > a - 2.20)) { reach(push, d * -1.50, w); return; }
      if (low) {
        // it takes hold again beyond the top, over the other arm, or beside that hand while that is still on its way up
        const double T = span(a + 0.5), there = b + std::fabs(speed) * T;
        double t = -0.52;
        if (std::fabs(t - there) < 0.80) t = there < 0.12 ? std::min(there + 0.80, 1.0) : there - 0.80;
        reach(pull, d * t, w);
      }
      return;
    }
    // at rest: back to a quarter to three, one after the other
    if (still < 0.22) return;
    const double most = std::fabs(w) < 0.25 ? 0.22 : 0.95;
    int worst = -1; double off = most;
    for (int i = 0; i < 2; i++) { const double q = std::fabs(hand[i].c - rest(i)); if (q > off) { off = q; worst = i; } }
    if (worst >= 0) reach(worst, rest(worst), w);
  }

private:
  double span(double way) const {
    const double v = std::fabs(speed);
    return std::clamp(0.17 + 0.075 * std::fabs(way) - 0.016 * v, 0.17, 0.42) * (still > 0.2 ? 1.25 : 1.0);
  }
  void reach(int i, double c, double w) {
    Hand& H = hand[i];
    H.T = span(c - H.c); H.t = 0; H.far = std::fabs(c - H.c);
    H.to = c - (w + speed * H.T * 0.9);   // (where the rim will be by then)
  }
};

} // namespace sl
