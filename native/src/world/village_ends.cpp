// see village_ends.h
#include "world/village_ends.h"
#include "core/log.h"
#include "core/math.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace sl {
namespace {
struct End { const char* run; size_t keep; dvec2 from; std::vector<dvec2> pts; };   // (keep: how many of its points stay; from: the last of them)
const std::vector<End>& ends() {
  static const std::vector<End> E = {   // (native/tools/pistes/ends.py)
    {"Panorama", 361, {-73.59, -214.35}, {{-67.80, -209.09}, {-61.42, -204.55}, {-54.50, -200.89}, {-47.20, -198.07}, {-39.68, -195.87}, {-32.10, -193.92}, {-24.55, -191.83}, {-17.15, -189.27}, {-10.02, -186.04}, {-3.27, -182.08}, {3.06, -177.46}, {8.88, -172.24}, {13.69, -166.07}, {16.47, -158.80}, {16.47, -151.01}, {14.36, -143.47}, {11.97, -136.01}, {9.58, -128.55}, {7.19, -121.10}, {4.80, -113.64}, {2.41, -106.18}}},
    {"Legacy Peak Run", 843, {-66.17, -231.75}, {{-59.37, -227.81}, {-52.48, -224.06}, {-45.51, -220.44}, {-38.50, -216.89}, {-31.50, -213.35}, {-24.52, -209.75}, {-17.62, -206.00}, {-10.85, -202.03}, {-4.29, -197.72}, {1.92, -192.92}, {7.59, -187.49}, {12.37, -181.28}, {15.87, -174.27}, {17.72, -166.66}, {17.88, -158.82}, {16.63, -151.08}, {14.39, -143.56}, {11.99, -136.09}, {9.60, -128.61}, {7.20, -121.13}, {4.80, -113.66}, {2.41, -106.18}}},
    {"Kandahar", 291, {44.34, -229.39}, {{39.41, -222.84}, {35.03, -215.91}, {31.32, -208.61}, {28.34, -200.97}, {26.05, -193.10}, {24.27, -185.10}, {22.71, -177.05}, {21.14, -169.00}, {19.37, -160.99}, {17.31, -153.06}, {14.92, -145.22}, {12.42, -137.41}, {9.91, -129.60}, {7.41, -121.79}, {4.91, -113.99}, {2.41, -106.18}}},
    {"Edelweiss", 505, {36.91, -181.85}, {{32.63, -175.52}, {28.03, -169.43}, {23.47, -163.31}, {19.51, -156.78}, {16.45, -149.79}, {14.06, -142.54}, {11.73, -135.27}, {9.40, -128.00}, {7.07, -120.72}, {4.74, -113.45}, {2.41, -106.18}}},
  };
  return E;
}
constexpr double LANE = 10;   // half the width in the lane over the line (ski_bridges LANE_HALF)
} // namespace

void leadVillageRuns(nlohmann::json& w) {
  if (!w.is_object() || !w.contains("layout") || !w["layout"].contains("pistes")) return;
  auto at = [](const nlohmann::json& p) { return dvec2(p[0].get<double>(), p[1].get<double>()); };
  std::vector<std::pair<dvec2, dvec2>> old;
  std::vector<nlohmann::json> lanes;
  nlohmann::json none = nlohmann::json::array(), &cor = w.contains("corridors") ? w["corridors"] : none;
  for (auto& run : w["layout"]["pistes"]) {
    const std::string name = run.value("name", std::string());
    const auto e = std::find_if(ends().begin(), ends().end(), [&](const End& q) { return name == q.run; });
    if (e == ends().end()) continue;
    auto& P = run["pts"];
    if (P.size() <= e->keep || glm::length(at(P[e->keep - 1]) - e->from) > 0.1) { SL_WARN("the %s is another line than its end was made for: left as it is", e->run); continue; }
    double half = LANE;
    for (size_t i = e->keep; i < P.size(); i++) old.push_back({at(P[i - 1]), at(P[i])});
    for (const auto& c : cor) if (c[5].get<int>() == 0 && glm::length(dvec2(c[2].get<double>(), c[3].get<double>()) - e->from) < 0.05) half = std::min(17.0, c[4].get<double>());
    nlohmann::json line = nlohmann::json::array();
    for (size_t i = 0; i < e->keep; i++) line.push_back(P[i]);
    dvec2 a = e->from;
    for (size_t i = 0; i < e->pts.size(); i++) {
      const dvec2 b = e->pts[i];
      const double k = std::min(1.0, double(i + 1) / double(std::max<size_t>(1, e->pts.size() - 6)));
      lanes.push_back({a.x, a.y, b.x, b.y, half + (LANE - half) * k * k * (3 - 2 * k), 0});
      line.push_back({b.x, b.y});
      a = b;
    }
    P = std::move(line);
  }
  if (old.empty() || cor.empty()) return;
  // (a groomed way from the west ran over the line beside the lane: it now joins the Panorama before it)
  for (auto& c : cor) if (c[5].get<int>() == 0 && std::fabs(c[0].get<double>()) < 0.1 && std::fabs(c[1].get<double>() + 120) < 0.1 && std::fabs(c[2].get<double>() + 196.7) < 0.2) { c[0] = -41.0; c[1] = -191.2; }
  nlohmann::json kept = nlohmann::json::array();
  for (auto& c : cor) {
    const dvec2 a(c[0].get<double>(), c[1].get<double>()), b(c[2].get<double>(), c[3].get<double>());
    if (c[5].get<int>() != 0 || std::none_of(old.begin(), old.end(), [&](const auto& s) { return glm::length(s.first - a) < 0.05 && glm::length(s.second - b) < 0.05; })) kept.push_back(std::move(c));
  }
  for (auto& l : lanes) kept.push_back(std::move(l));
  cor = std::move(kept);
}

} // namespace sl
