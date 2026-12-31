// Debug: what you see through your own eyes, all the way round and down at yourself (Dec 31 2026, the user: "when you're in
// the lift make sure that you can't look inside your head", "look down, make sure you see your body").
//   SKI_LEGACY_LOOKS="name:pitch,yaw;name:pitch,yaw"   (rad; the list each test has otherwise is its own)
//   bodylook (--autotest --png o.png, SKI_LEGACY_AT=x,z,heading): on foot, standing, walking and running
#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace sl {
struct Look { std::string name; double pitch = 0, yaw = 0; };
inline const std::vector<Look>& looksRound() {
  static const std::vector<Look> list = [] {
    std::vector<Look> v;
    const char* e = std::getenv("SKI_LEGACY_LOOKS");
    std::string s = e ? e : "ahead:0,0;low:-0.45,0;lap:-1.1,0;left:-0.15,1.2;right:-0.15,-1.2;back_l:-0.1,2.2;back:-0.1,3.1;back_r:-0.1,-2.2;down_l:-1.0,1.0;down_r:-1.0,-1.0;down_back:-0.8,2.4;up:0.6,0.4;up_back:0.5,2.6";
    for (size_t a = 0; a < s.size();) {
      size_t b = s.find(';', a); if (b == std::string::npos) b = s.size();
      const std::string t = s.substr(a, b - a); a = b + 1;
      const size_t c = t.find(':'); if (c == std::string::npos) continue;
      Look l; l.name = t.substr(0, c);
      if (std::sscanf(t.c_str() + c + 1, "%lf,%lf", &l.pitch, &l.yaw) >= 1) v.push_back(l);
    }
    return v;
  }();
  return list;
}
} // namespace sl
