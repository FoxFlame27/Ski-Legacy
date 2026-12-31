// Where a screen hangs: whatever builds a lift's hall, a start hall or a shop's room says so here, and game/live_screens
// puts a picture on it that is really of now (Dec 31 2026, the user: "make all screens function too").
#pragma once
#include "core/math.h"
#include <glm/gtc/matrix_transform.hpp>
#include <string>
#include <vector>

namespace sl {

struct ScreenSpot {
  std::string what;          // which picture ("hall:3:0", "gate", "race:alpine" ..)
  glm::dmat4 at{1};          // the picture's frame in the world: x to its right, y up it, z out of it, its middle at 0
  float w = 1, h = 1;        // m
  double from = 40;          // seen (and painted) from this near
};
inline std::vector<ScreenSpot>& screenSpots() { static std::vector<ScreenSpot> all; return all; }

/// a screen of a model that stands at `at`, turned by yaw: c its middle, n which way it looks (the model's own frame)
inline void addScreen(const std::string& what, const dvec3& at, double yaw, dvec3 c, dvec3 n, float w, float h, double from, double proud = 0.004) {
  n = glm::normalize(n);
  const dvec3 r = glm::normalize(glm::cross(std::fabs(n.y) > 0.99 ? dvec3(0, 0, -1) : dvec3(0, 1, 0), n)), u = glm::cross(n, r);
  const glm::dmat4 F(glm::dvec4(r, 0), glm::dvec4(u, 0), glm::dvec4(n, 0), glm::dvec4(c + n * proud, 1));
  ScreenSpot s;
  s.what = what; s.w = w; s.h = h; s.from = from;
  s.at = glm::rotate(glm::translate(glm::dmat4(1), at), yaw, dvec3(0, 1, 0)) * F;
  screenSpots().push_back(std::move(s));
}

} // namespace sl
