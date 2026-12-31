// (debug: SKI_LEGACY_DEBUG=falltest --autotest --png o.png, SKI_LEGACY_FALLS="x,z,heading,km/h,kind;...") wipeouts on a
// run at given speeds (kind 0 slam, 1 tumble, 2 roll): a picture every quarter second, and what must hold in each: no part
// of the body under the snow, up again in good time, a ski that came off found and put back on.
#pragma once
#include "core/log.h"
#include "player/player.h"
#include "player/skier_rig.h"
#include "world/world.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace sl {
struct FallTest {
  struct Case { double x, z, h, kmh; int kind; };
  std::vector<Case> cases;
  int at = -1, shot = 0, bad = 0, lostN = 0, step = 0;
  double t = 0, next = 0, sayAt = 0, deepest = 0, limb = 0, downT = 0, sheet = 0;
  int limbI = 0;
  bool crashed = false, up = false, init = false;
  double skiFar[2] = {0, 0};   // (how far each loose ski lay from where you got up, once it had come to rest)
  dvec3 upAt{0};
  dvec3 from{0}, hold{0};
  /// one frame; true: all done. press: E pressed for the game; png: ask for a picture of this frame
  bool frame(double dt, Player& p, PlayerSkier& skier, World& world, bool& press, std::string& png) {
    if (!init) {
      init = true;
      if (const char* e = std::getenv("SKI_LEGACY_FALLS")) {
        Case c; int used = 0;
        while (std::sscanf(e, "%lf,%lf,%lf,%lf,%d%n", &c.x, &c.z, &c.h, &c.kmh, &c.kind, &used) == 5) { cases.push_back(c); e += used; if (*e != ';') break; e++; }
      }
    }
    if (at < 0 || step == 9) {
      at++; step = 0; t = 0; next = 0; sayAt = 0; crashed = up = false; deepest = limb = 0; downT = 0;
      if (at >= int(cases.size())) { SL_INFO("[falltest] %zu falls, %d with a ski off, %d bad -> %s", cases.size(), lostN, bad, bad ? "FAIL" : "PASS"); return true; }
      const Case& c = cases[size_t(at)];
      p.hasSkis = true; p.setSkisOn(true); p.teleport(c.x, c.z, c.h);
      p.view = Player::View::Third; p.parked = false;
      return false;
    }
    const Case& c = cases[size_t(at)];
    t += dt;
    if (!crashed) {
      if (t < 0.6) { const double v = c.kmh / 3.6 * std::min(1.0, t / 0.2); p.vel = dvec3(std::sin(c.h) * v, p.vel.y, std::cos(c.h) * v); p.parked = false; if (t < 0.25) p.vel.y = 0; return false; }
      crashed = true; t = 0; from = p.pos;
      p.debugCrash(c.kind);
      SL_INFO("[falltest] %d: %.0f km/h, kind %d, ragdoll %d", at, p.speed() * 3.6, c.kind, int(p.doll.body()));
      if (!p.doll.body()) bad++;
    }
    if (p.mode == PlayerMode::Fall) {
      DollPose q; skier.rig.readDoll(q);
      // (a hand or a boot digs into soft snow, head and trunk do not)
      const three::V3* part[] = {&q.head, &q.pelvis, &q.knee[0], &q.knee[1], &q.el[0], &q.el[1], &q.hand[0], &q.hand[1], &q.ankle[0], &q.ankle[1]};
      for (int i = 0; i < 10; i++) {
        const double low = world.standHeight(part[i]->x, part[i]->z, part[i]->y + 0.6) - part[i]->y;
        if (low > limb) { limb = low; limbI = i; }
        if (i < 2) deepest = std::max(deepest, low);
      }
    }
    if (!up && t >= next && png.empty() && shot < 900) {
      next = t + (t < 3 ? 0.2 : 0.5);
      char b[32]; std::snprintf(b, sizeof b, "%d_%03d", at, shot++); png = b;
      SL_INFO("[falltest] pic %s t %.2f state %d speed %.0f off %d %d", b, t, int(p.fall.state), p.speed() * 3.6, int(p.skiOut[0]), int(p.skiOut[1]));
    }
    if (!up && p.mode != PlayerMode::Fall) {
      up = true; downT = t; step = 1; upAt = p.pos; skiFar[0] = skiFar[1] = 0;
      if (p.missingSki()) lostN++;
      const bool ok = deepest < 0.16 && limb < 0.25 && downT < 17;
      if (!ok) bad++;
      double far = 0;
      for (int s = 0; s < 2; s++) if (p.skiOut[s]) { const dvec3 k = p.skiAt(s); far = std::max(far, std::hypot(k.x - p.pos.x, k.z - p.pos.z)); }
      SL_INFO("[falltest] %d: up after %.1f s, %.0f m on, deepest %.2f m (limb %d: %.2f), skis off %d%d (furthest %.0f m), on foot %d -> %s", at, downT, glm::length(p.pos - from), deepest, limbI, limb, int(p.skiOut[0]), int(p.skiOut[1]), far, int(p.mode == PlayerMode::Walk), ok ? "ok" : "BAD");
      t = 0;
      return false;
    }
    if (up) {   // fetch what came off: stood beside it, E pressed
      press = false;
      if (!p.missingSki()) {
        if (p.mode == PlayerMode::Walk && !p.skisOn) p.setSkisOn(true);
        if (t > 1.2 || p.mode == PlayerMode::Ski) step = 9;
        return false;
      }
      if (t > 14) { bad++; SL_INFO("[falltest] %d: the ski could not be picked up -> BAD", at); p.skisBack(); step = 9; return false; }
      if (t > 5) {   // (it has come to rest by now)
        if (step == 1 && skiFar[0] == 0 && skiFar[1] == 0) {
          for (int s = 0; s < 2; s++) if (p.skiOut[s]) { const dvec3 q = p.skiAt(s); skiFar[s] = std::hypot(q.x - upAt.x, q.z - upAt.z); }
          SL_INFO("[falltest] %d: the skis lie %.1f and %.1f m from where you got up%s", at, skiFar[0], skiFar[1], std::max(skiFar[0], skiFar[1]) > 15 ? " -> BAD" : "");
          if (std::max(skiFar[0], skiFar[1]) > 15) bad++;
        }
        const int k = p.skiNear(1e6);
        if (t > sayAt) {   // (how high each stands over the snow)
          sayAt = t + 0.25;
          DollPose q; skier.rig.readDoll(q);
          const dvec3 s = p.skiAt(k);
          SL_INFO("[falltest] fetch t %.2f step %d mode %d ski %d at %.2f %.2f %.2f, %.2f over the snow; player %.2f %.2f %.2f, %.2f over it, ankles %.2f %.2f; %.2f m apart", t, step, int(p.mode), k, s.x, s.y, s.z, s.y - world.standHeight(s.x, s.z, s.y + 0.5),
                  p.pos.x, p.pos.y, p.pos.z, p.pos.y - world.standHeight(p.pos.x, p.pos.z, p.pos.y + 0.5), q.ankle[0].y - world.standHeight(q.ankle[0].x, q.ankle[0].z, q.ankle[0].y + 0.5), q.ankle[1].y - world.standHeight(q.ankle[1].x, q.ankle[1].z, q.ankle[1].y + 0.5), std::hypot(s.x - p.pos.x, s.z - p.pos.z));
        }
        if (step == 1) { char b[32]; std::snprintf(b, sizeof b, "%d_%03d_ski", at, shot++); const dvec3 s = p.skiAt(k); p.pos = dvec3(s.x + 1.2, world.standHeight(s.x + 1.2, s.z, s.y + 0.5), s.z); p.prevPos = p.pos; hold = p.pos; p.vel = dvec3(0); p.heading = -1.57; png = b; step = 2; next = t + 0.5; }
        else if (step == 2) { p.pos = dvec3(hold.x, world.standHeight(hold.x, hold.z, hold.y + 0.5), hold.z); p.vel = dvec3(0); }   // (the autotest holds the forward key: it ran past the ski)
        if (step == 2 && t > next) { press = true; next = t + 0.4; step = 1; }
      }
    }
    return false;
  }
};
} // namespace sl
