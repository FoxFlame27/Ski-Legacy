#include "game/gotest.h"
#include "game/bot_rescue.h"
#include "game/people.h"
#include <string>
#include "core/log.h"
#include "player/player.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace sl {

void goTest(Player& P, World& W) {
  constexpr double H = 1.0 / 120;
  uint32_t seed = 11;
  auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); };
  std::vector<dvec3> at;   // (z: 0 on a run, 1 beside one)
  int on = 0, off = 0;
  for (int k = 0; k < 400000 && (on < 220 || off < 220); k++) {
    const double x = -3500 + 8000 * rnd(), z = -3500 + 9000 * rnd();
    const CorridorHit c = W.corridorAt(x, z);
    if (!c.any || !c.groomed) continue;
    if (c.d < -2 && on < 220) { at.push_back(dvec3(x, z, 0)); on++; }
    else if (c.d > 3 && c.d < 25 && off < 220) { at.push_back(dvec3(x, z, 1)); off++; }
  }
  static const char* CASE[3] = {"skis just put on", "up after a crash", "after a jump with a turn"};
  for (int what = 0; what < 3; what++) for (int side = 0; side < 2; side++) {
    int n = 0, stuck = 0, slow = 0, notUp = 0;
    double sum = 0;
    std::string where;
    for (const dvec3& q : at) {
      if (int(q.z) != side) continue;
      const double h0 = rnd() * 2 * PI;
      P.doll.letGo();
      P.teleport(q.x, q.y, h0);
      P.setSkisOn(false); P.setSkisOn(true);
      PlayerControls c;
      auto run = [&](double t) { for (double s = 0; s < t; s += H) P.fixedUpdate(H, c); };
      if (what == 1) {
        P.knockDown(rnd() < 0.5 ? -1 : 1, dvec3(std::sin(h0) * 6, 1, std::cos(h0) * 6), int(rnd() * 3), false);
        double t = 0;
        while (P.mode == PlayerMode::Fall && t < 14) { run(0.1); t += 0.1; }
        if (P.mode == PlayerMode::Fall) { notUp++; continue; }
        if (P.mode == PlayerMode::Walk) { P.setSkisOn(true); }
      } else if (what == 2) {
        P.vel = dvec3(std::sin(h0), 0, std::cos(h0)) * 1.5; P.parked = false;
        c.jumpDown = c.jumpPressed = true; P.fixedUpdate(H, c); c.jumpPressed = false; run(0.5);
        c.jumpDown = false; c.jumpReleased = true; P.fixedUpdate(H, c); c.jumpReleased = false;
        c.steer = rnd() < 0.5 ? 1.f : -1.f;
        run(0.35); c.steer = 0;
        double t = 0;
        while ((P.airborne() || P.mode == PlayerMode::Fall) && t < 14) { run(0.1); t += 0.1; }
        if (P.mode != PlayerMode::Ski) P.setSkisOn(true);
        c.back = true; run(1.2); c.back = false;   // (stopped)
      }
      const dvec3 p0 = P.pos;
      c.front = true;
      double way = 0, t1 = -1;
      dvec3 last = P.pos;
      for (double s = 0; s < 4; s += H) {
        P.fixedUpdate(H, c);
        way += glm::length(P.pos - last); last = P.pos;
        if (t1 < 0 && way > 1) t1 = s;
      }
      n++; sum += way;
      if (way < 1) { stuck++; if (stuck <= 4) { char b[80]; std::snprintf(b, sizeof b, " (%.1f, %.1f)", p0.x, p0.z); where += b; } }
      else if (t1 > 2.5) slow++;
    }
    SL_INFO("[gotest] %s, %s: %d places, %d stuck, %d only after 2.5 s, %.1f m in 4 s on average, %d not up after 14 s%s%s", CASE[what], side ? "beside a run" : "on a run", n, stuck, slow, n ? sum / n : 0, notUp, stuck ? "; stuck at" : "", where.c_str());
  }
}


void rescueTest(Npcs& npcs, BotRescue& heli) {
  int took = 0, lost = 0; double sum = 0, worst = 0;
  unsigned seed = 7;
  auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.0; };
  for (int n = 1; n <= 30; n++) {
    size_t i = npcs.debugMoving(size_t(rnd() * double(npcs.skiers())));
    dvec3 p; double h = 0;
    if (!npcs.debugSkier(i, p, h)) continue;
    npcs.debugHurt(i, dvec3(std::sin(h), 0.1, std::cos(h)) * (120 / 3.6));
    const double runs = n % 3 == 0 ? 20 : 0;   // (every third time you ski on)
    dvec3 me = p + dvec3(3, 0, 3), at = p; bool down = false;
    std::string log, was; double t = 0, since = 0, taken = -1;
    while (t < 240) {
      const double dt = 1 / 60.0 * (0.7 + 0.8 * rnd());
      t += dt; since += dt;
      if (t * runs < 380) me += dvec3(std::sin(h), 0, std::cos(h)) * (runs * dt);
      npcs.update(dt, me, me, 1);
      heli.update(dt, me);
      if (heli.stage() != was) { char b[80]; std::snprintf(b, sizeof b, " %s %.0f s,", was.empty() ? "called" : was.c_str(), since); log += b; was = heli.stage(); since = 0; }
      if (!npcs.lies(n, at, down)) { if (taken < 0) taken = t; if (!heli.active()) break; }
    }
    if (taken > 0) { took++; sum += taken; worst = std::max(worst, taken); } else lost++;
    SL_INFO("[rescuesim] %d at (%.0f, %.0f): %s after %.0f s;%s %s", n, p.x, p.z, taken > 0 ? "gone" : "STILL THERE", taken > 0 ? taken : t, log.c_str(), was.c_str());
    if (heli.active()) heli.clear();
  }
  SL_INFO("[rescuesim] taken %d, still there %d, %.0f s on average, %.0f s at worst", took, lost, sum / std::max(1, took), worst);
}

} // namespace sl
