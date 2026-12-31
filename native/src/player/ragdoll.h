// A body that falls by itself: the joints as weighted points joined by bones of fixed length, thrown with the speed they
// had, stopped by the snow, trunks and walls they meet (position based dynamics, 240 steps a second). The knees and
// elbows bend one way, the trunk neither folds flat nor turns inside out, the boots are rigid with the shins and the skis
// with the boots, until a binding lets go. No animation: every crash comes out differently.
// (Dec 26 2026, the user: "make it so characters ragdoll when you crash ... sometimes your skis can even let go".)
#pragma once
#include "player/three_math.h"
#include <functional>

namespace sl {

/// the joints of a body in the world, as the rig stands (SkierRig::readDoll) or as the ragdoll lies (SkierRig::poseDoll)
struct DollPose {
  using V3 = three::V3;
  V3 pelvis{0}, chest{0}, head{0};                     // the middle of the hip joints; of the shoulder joints; the skull's middle
  V3 hip[2]{}, knee[2]{}, ankle[2]{}, toe[2]{};        // 0 left, 1 right
  V3 sh[2]{}, el[2]{}, hand[2]{};
  V3 tip[2]{}, tail[2]{};                              // the skis' ends
  V3 skiUp[2]{V3(0, 1, 0), V3(0, 1, 0)};
  bool ski[2]{false, false};                           // on the foot
};

class Ragdoll {
public:
  using V3 = three::V3;
  /// the snow at (x, z) for something near height y: its height, the surface's normal in n
  std::function<double(double x, double z, double y, V3& n)> ground;
  /// a solid thing: pushes a ball of radius r out of it, the way it pushed in n; false: free
  std::function<bool(V3& p, double r, V3& n)> solid;

  /// thrown: the pose now, its speed, turning at `spin` (rad/s, world axis) about the middle; the feet keep `feet` of the
  /// speed (an edge that catches: under 1, the body goes over them; 1: thrown as it is). seed: this crash's own chances
  void start(const DollPose& p, const V3& vel, const V3& spin, double feet, unsigned seed);
  void step(double dt);
  void stop() { on_ = false; rest_ = false; lost[0] = lost[1] = false; }
  /// the body gets up: only the loose skis go on (nothing left to do: stopped)
  void letGo() { rest_ = true; lay_ = com_; if (!lost[0] && !lost[1]) on_ = false; }
  bool body() const { return on_ && !rest_; }
  /// carried along by dv (m/s) as a whole, the loose skis not: a body whose way is known from elsewhere (another player's)
  void carry(const V3& dv);
  void follow(const V3& c) { com_ = c; }   // (where the body is now)
  V3 skiAt(int s) const { return (x_[TipL + s] + x_[TaiL + s]) * 0.5; }
  bool on() const { return on_; }
  DollPose pose(double alpha) const;      // between the last two steps
  V3 centre() const { return com_; }
  V3 velocity() const { return vcom_; }
  double spinRate() const { return w_; }
  double time() const { return t_; }
  double quiet() const { return quiet_; } // seconds it has lain still
  double hit = 0;                         // the hardest blow (m/s) since last read, where in hitAt
  V3 hitAt{0};
  /// a binding that let go: the ski slides on alone (stepped here as long as the ragdoll is)
  bool lost[2]{false, false};
  bool bindings = true;                   // (off: they never open)
  void open(int s) { if (ski_[s]) { ski_[s] = false; lost[s] = true; lostAt[s] = t_; } }
  double lostAt[2]{0, 0};

  enum P { Pel, Che, Hea, HipL, HipR, KneL, KneR, AnkL, AnkR, ToeL, ToeR, ShoL, ShoR, ElbL, ElbR, HanL, HanR, TipL, TipR, TaiL, TaiR, N };
  double radius(int i) const { return r_[i]; }

private:
  void sub(double h);
  void loose(double h);
  double looseMu(int s) const;
  void tether(int s, double h);
  void link(int a, int b, double len, double k = 1);
  void range(int a, int b, double lo, double hi);
  /// two parts turned against each other about an axis by `angle` in all, each about its own middle, the lighter one more:
  /// a joint's limit that neither pushes nor turns the body as a whole
  void turn(const int* A, int na, const int* B, int nb, const V3& axis, double angle);
  V3 x_[N], v_[N], prev_[N], last_[N];
  double w8_[N]{}, r_[N]{};
  bool in_[N]{};
  V3 gn_[N]; double gy_[N]{}, gx_[N]{}, gz_[N]{};   // (the snow's plane under each point, this step)
  struct Len { double pc, ch, hh, ss, ph, cs, thigh[2], shin[2], foot[2], kt[2], upper[2], fore[2], hs[2], hx[2], hh2, tipA[2], taiA[2], tipK[2], taiK[2], len[2], tipT[2]; } L_{};
  V3 skiUp_[2], lastUp_[2];
  V3 com_{0}, vcom_{0}, lay_{0};     // (lay: where the body came to lie; its loose skis come to rest round there)
  double w_ = 0, t_ = 0, quiet_ = 0, load_[2]{0, 0}, grip_[2]{1, 1};
  bool on_ = false, rest_ = false, ski_[2]{false, false};
  unsigned rnd_ = 1;
  double rnd() { rnd_ = rnd_ * 1664525u + 1013904223u; return double(rnd_ >> 8) / double(1u << 24); }
};
} // namespace sl
