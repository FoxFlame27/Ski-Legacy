// The police's numbers, shared by police.cpp (what happens), police_units.cpp (the cars and what they see) and
// police_scenes.cpp (the stop, the officer after you on foot, the arrest).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace sl::police {

constexpr double TRIGGER_KMH = 25, COP_RAM_KMH = 15, JAIL_S = 45;
constexpr double LOSE_S = 2.5, KEEP_ESC = 0.5, NO_SPOT_S = 75, HEAT_PER_S = 1.0 / 48, HEAT_HIT_COP = 0.3, HEAT_HIT = 0.15;   // (police.js 1/36, 0.35, 0.2: slower to five stars, the user)
/// asked to stop: how near they have to be to ask, how long you may go on, the speed that counts as standing
constexpr double ASK_R = 60, GRACE_S = 12, STOP_KMH = 3, STOP_R = 46, STOP_FAR = 160;
// (on foot: police.js footRunV 6.9 m/s ran you down; the user: "only a bit slower ... not impossible to escape on foot,
// but hard": 5.95 m/s, ~5 % under your sprint (player.cpp 4.2 x 1.5 = 6.3), caught within 1.2 m (1.5), and he gives up
// once you are FOOT_LOSE_M further off than he ever got (police.js footLoseM 45; before: 105 m from him at all))
constexpr double FOOT_CATCH_R = 1.2, FOOT_RUN_V = 5.95, FOOT_LOSE_M = 20, FOOT_AGAIN_S = 6, FOOT_LEASH_M = 400, FOOT_ESC_K = 2.2;
constexpr double HOLD_R = 12, HOLD_S = 10, HOLD_MORE = 0.6, V_TOP = 250 / 3.6, V_OFF = 25;   // (V_OFF: m/s over the snow, police.js vOff)
constexpr double HELI_V = 64, HELI_A = 13, HELI_ALT = 72, HELI_SEE = 170, HELI_HIDE = 1.25, HELI_CALL_S = 45;

/// police.js LEVELS, by stars
struct Level { int cars; double reinS, vRoad, catchUp, ramGap, ramExtra, sightR, escS; bool heli; };
inline const Level& level(int stars) {
  static const Level L[6] = {{0, 99, 0, 0, 0, 0, 150, 14, false},
    {1, 99, 52, 0.34, 1.5, 10, 150, 14, false}, {2, 8, 54, 0.4, 1.1, 11, 175, 18, false}, {3, 8, 57, 0.45, 0.9, 12, 205, 24, false},
    {4, 7, 60, 0.5, 0.75, 13, 235, 32, true}, {5, 7, 63, 0.55, 0.6, 14, 265, 42, true}};
  return L[std::clamp(stars, 0, 5)];
}

inline std::string mmss(double s) { int t = int(std::max(0.0, std::ceil(s))); char b[16]; std::snprintf(b, sizeof b, "%d:%02d", t / 60, t % 60); return b; }

} // namespace sl::police
