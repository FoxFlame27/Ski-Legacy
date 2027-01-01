// Online: the guard rail another player's car runs into bends in your game too (Jan 1 2027, the user: "Online, only you see
// a guard rail bend"). Nothing is sent for it: the rows that place their car here are where it really stood, and a car
// that presses a rail bends it here by the same rule as in the driver's own game (game/car_crash.cpp: Drive::pressRails).
// What tears comes over the net as before (breakables.js).
#pragma once
#include "core/log.h"
#include "game/drive.h"
#include "game/mp_session.h"
#include "net/protocol.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <unordered_map>

namespace sl {

class MpRails {
public:
  struct Hit { bool on = false; dvec3 at{0}; double deep = 0, speed = 0; };   // (a rail pushed hard this moment: heard near by)
  /// once a frame. spec(id): a car's measures
  template <class Spec> Hit step(Multiplayer& mp, Drive& drive, Spec&& spec, double now) {
    Hit out;
    for (auto it = seen_.begin(); it != seen_.end();) { if (!mp.players.count(it->first)) it = seen_.erase(it); else ++it; }
    const double clock = mp.net.serverNow();
    for (auto& [id, r] : mp.players) {
      Seen& s = seen_[id];
      Hit h;
      const double shown = clock - r.dly;   // (up to the moment their car is drawn at)
      if (static const bool tell = std::getenv("SKI_LEGACY_RAILLOG") != nullptr; tell && std::fabs(now - told_) > 1) {
        told_ = now;
        SL_INFO("[mprail] %d waiting %zu, seen %d, first %+.0f ms, newest %+.0f ms against what is shown; delay %.0f, line %.0f ms, flags %.0f", id, r.way.size(), r.count, r.way.empty() ? 0 : r.way.front().v[0] - shown,
                r.count ? r.slot(0).v[0] - shown : 0, r.dly, r.lag, r.count ? r.slot(0).v[11] : 0);
      }
      // (row by row from the long list, not from the 1.3 s ring: after a pause the whole way is still driven; 80 a frame at most)
      for (int k = 0; k < 80 && !r.way.empty() && r.way.front().v[0] <= shown; k++) {
        const RemotePlayer::Snap q = std::move(r.way.front());
        r.way.pop_front();
        if (q.v[0] <= s.ts) continue;
        const bool drives = (uint32_t(int64_t(q.v[11])) & net::F::car) && q.interior.empty() && q.veh.empty();
        const Row row{q.v[1], q.v[2], q.v[3], q.v[4]};
        if (drives) {
          double w = 1.9, len = 4.6;
          if (r.vehs.contains("car") && r.vehs["car"].is_object()) {
            const Json cfg = r.vehs["car"].value("cfg", Json::object());
            if (cfg.contains("id") && cfg["id"].is_string()) if (const CarSpec* c = spec(cfg["id"].template get<std::string>())) { w = c->size.x; len = c->length; }
          }
          // (between two rows a metre or two: the way from one to the other, or the beam would stand in waves)
          const double far = std::hypot(row.x - s.last.x, row.z - s.last.z), speed = std::hypot(q.v[5], q.v[7]);
          const double gap = q.v[0] - s.ts;   // (ms; rows lost on the way: still one way driven, if it fits the speed)
          const int n = s.on && gap < 1200 && far < std::min(30.0, 1 + speed * gap / 1000 * 1.5) ? std::clamp(int(far / 0.3), 1, 100) : 1;
          for (int i = 1; i <= n; i++) {
            const double f = double(i) / n, yaw = n > 1 ? s.last.yaw + std::remainder(row.yaw - s.last.yaw, 2 * PI) * f : row.yaw;
            const double x = n > 1 ? s.last.x + (row.x - s.last.x) * f : row.x, z = n > 1 ? s.last.z + (row.z - s.last.z) * f : row.z;
            dvec2 at{0};
            const double more = drive.pressRails(x, z, yaw, w, len / 2, now, at);
            if (more > 0) { h.at = dvec3(at.x, row.y + 0.6, at.y); h.deep += more; h.speed = speed; }
          }
        }
        static const bool say = std::getenv("SKI_LEGACY_RAILLOG") != nullptr;
        if (say && drives) SL_INFO("[mprail] %d row %+.0f ms (%.2f, %.2f, %.2f) yaw %.2f at %.1f m/s, flags %.0f: pressed %.3f m", id, q.v[0] - s.ts, row.x, row.y, row.z, row.yaw, std::hypot(q.v[5], q.v[7]), q.v[11], h.deep);
        s.on = drives; s.last = row; s.ts = q.v[0];
      }
      if (h.deep > 0.05 && now > s.quiet) { out = h; out.on = true; s.quiet = now + 0.8; }
    }
    return out;
  }
  void clear() { seen_.clear(); }

private:
  struct Row { double x = 0, y = 0, z = 0, yaw = 0; };
  struct Seen { double ts = 0, quiet = 0; bool on = false; Row last; };
  std::unordered_map<int, Seen> seen_;
  double told_ = -10;
};

} // namespace sl
