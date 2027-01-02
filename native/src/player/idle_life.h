#pragma once
// How somebody stands about (Jan 2 2027, the user: "some people still have super werid idle animatioon"). Before, everybody
// swayed on one slow wave with the arms hanging, or flipped between a few caught moments. People standing do little, and
// do it in turns: they stay in one posture for a while (everyone has two or three of their own), put their weight on the
// other leg, look at something for a few seconds and then quickly at something else; in the cold they rub their hands.
// This is only the clock of it; the poses are in idle_life.cpp (SkierRig) and fans_rig.cpp (the townsfolk's keyframes).
#include <cstdint>

namespace sl {

struct IdleLife {
  enum Stance : uint8_t { Hang, Pockets, Folded, Hips, Back, OnePocket, Hold, STANCES };
  enum Act : int8_t { None = -1, Rub, Blow, Hat, Watch, Phone, Round, ACTS };
  bool on = false;
  uint32_t seed = 1;
  uint8_t habit[3] = {Hang, Pockets, Hang};   // (this person's own postures, the first the favourite)
  uint8_t from = Hang, to = Hang;
  double mix = 1, mixT = 1.3, hold = 5;       // the change of posture (0 .. 1, over mixT seconds); how long the next one lasts
  double side = 0, sideV = 0, sideTo = 0.6, sideIn = 4;   // the weight: -1 on the left leg, 1 on the right one
  double yaw = 0, yawV = 0, yawTo = 0, pitch = 0, pitchV = 0, pitchTo = 0, lookIn = 2;   // where the eyes go
  double turn = 0;                            // the chest comes along, later and less
  double breath = 0, t = 0;
  int8_t act = None, last = None;
  double actT = 0, actDur = 1, actIn = 8, actW = 0;

  double rnd() { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); }
  enum Who { Grown, Old, Child, OnSkis };
  void begin(uint32_t sd, Who who);
  /// free: the hands have nothing else to do; still: 0 .. 1 how much of this is seen (walking: 0)
  void step(double dt, bool free, double still = 1);
  double blend() const { return mix * mix * (3 - 2 * mix); }   // (share of `to`)
};

} // namespace sl
