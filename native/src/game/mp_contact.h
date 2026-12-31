// Online: you and another player run into each other on the snow. (Dec 31 2026, the user: "for multiplayer have the same 2
// strikes".) Every game works out its own half, with the others where it draws them: you go down when they ski into you
// just as when you ski into them, and a hard one is a wipeout like any other: the second within three minutes brings the
// rescue helicopter. Nobody is flown out for a single hit, however hard.
#pragma once
#include "game/mp_session.h"
#include "net/protocol.h"
#include <cmath>
#include <unordered_map>

namespace sl {

class MpContact {
public:
  struct Hit { bool on = false; dvec3 push{0}; double speed = 0; int pid = 0; };
  /// once a frame. me, vel: you on your feet or skis; free: you can be run into at all (not in a room, a lift, a race …)
  Hit step(const Multiplayer& mp, const dvec3& me, const dvec3& vel, bool free, double dt) {
    Hit out;
    for (auto it = seen_.begin(); it != seen_.end();) { if (!mp.players.count(it->first)) it = seen_.erase(it); else ++it; }
    for (const auto& [pid, r] : mp.players) {
      Seen& s = seen_[pid];
      s.cool = std::max(0.0, s.cool - dt);
      const bool there = free && r.ok && r.interior.empty() && r.veh.empty() && (r.st == int(net::St::Walk) || r.st == int(net::St::Ski)) && !(r.flags & (net::F::flying | net::F::paused));
      if (!there) { s.on = false; continue; }
      const dvec3 d = r.sm - me, was = s.on && glm::length(d - s.d) < 6 ? s.d : d;   // (from where they were drawn last frame to now: nobody jumps past at 100 km/h)
      s.d = d; s.on = true;
      if (s.cool > 0 || out.on || std::fabs(d.y) > 1.7) continue;
      const dvec2 a(was.x, was.z), b(d.x, d.z), ab = b - a;
      const double l2 = glm::dot(ab, ab), k = l2 > 1e-9 ? std::clamp(-glm::dot(a, ab) / l2, 0.0, 1.0) : 1.0;
      if (glm::length(a + ab * k) > 0.85) continue;
      const dvec2 v(r.vel.x - vel.x, r.vel.z - vel.z);
      const double c = glm::length(v);
      if (c < 1.5) continue;   // (side by side, or standing together)
      s.cool = 1.5;
      out = {true, dvec3(v.x, 0, v.y) * 0.4, c, pid};
    }
    return out;
  }
  void clear() { seen_.clear(); }

private:
  struct Seen { dvec3 d{0}; bool on = false; double cool = 0; };
  std::unordered_map<int, Seen> seen_;
};

} // namespace sl
