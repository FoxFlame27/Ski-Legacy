// (debug: SKI_LEGACY_DEBUG=autoin --autotest --png o.png) walk or ski up to every way in with the stick held forward and
// no key pressed: from the front you must get on (or be asked where to), from the side or with your back to it you must
// not, and after leaving the queue you must stay out of it.
#pragma once
#include "core/input.h"
#include "core/log.h"
#include "player/player.h"
#include <functional>
#include <string>
#include <vector>

namespace sl {
struct AutoInTest {
  struct Case { std::string name; dvec3 from; double yaw = 0; bool skis = false, want = true, stand = false; double secs = 9; std::function<bool()> on; std::function<void()> leave; };
  std::vector<Case> cases;
  size_t at = 0;
  double t = -1, settle = 0;
  int bad = 0;
  bool settled() const { return t >= 0 && t < 0.4; }
  bool frame(double dt, Player& p, Input& in, std::string& png, const std::string& base, const std::function<std::string(const std::string&, const std::string&)>& variant) {
    if (at >= cases.size()) { in.releaseInjected(); SL_INFO("[autoin] %zu ways in, %d bad -> %s", cases.size(), bad, bad ? "FAIL" : "PASS"); return true; }
    Case& c = cases[at];
    if (t < 0) {   // (somewhere else first: nobody is put back on right where they got off)
      settle += dt;
      in.injectMove(0, 0);
      if (settle < 0.2) { p.hasSkis = true; p.setSkisOn(c.skis); p.teleport(c.from.x + 40 * std::cos(c.yaw), c.from.z - 40 * std::sin(c.yaw), c.yaw); return false; }
      if (settle < 0.5) return false;
      p.teleport(c.from.x, c.from.z, c.yaw);
      t = 0; settle = 0;
      return false;
    }
    if (t < 0.4) { p.teleport(c.from.x, c.from.z, c.yaw); t += dt; return false; }
    t += dt;
    in.injectMove(0, c.stand ? 0.f : 1.f);
    const bool on = c.on();
    if (!on && t < c.secs) return false;
    const bool ok = on == c.want;
    bad += !ok;
    SL_INFO("[autoin] %-34s %s after %.1f s, %.1f m on -> %s", c.name.c_str(), on ? "on" : "not on", t - 0.4, std::hypot(p.pos.x - c.from.x, p.pos.z - c.from.z), ok ? "ok" : "BAD");
    if (png.empty()) png = variant(base, "autoin_" + std::to_string(at));
    if (c.leave) c.leave();
    t = -1; at++;
    return false;
  }
};
} // namespace sl
