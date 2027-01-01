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
struct End { const char* run; size_t keep; dvec2 from; std::vector<dvec3> pts; };   // (keep: how many of its points stay; from: the last of them; pts: x, z, the snow's height)
const std::vector<End>& ends() {
  static const std::vector<End> E = {   // (native/tools/pistes/ends.py)
    {"Panorama", 363, {-62.39, -202.92}, {{-57.64, -199.25, 5.52}, {-52.52, -196.10, 5.20}, {-47.00, -193.74, 4.92}, {-41.22, -192.12, 4.69}, {-35.32, -191.02, 4.48}, {-29.38, -190.13, 4.31}, {-23.45, -189.16, 4.17}, {-17.58, -187.89, 4.04}, {-11.83, -186.15, 3.94}, {-6.23, -184.00, 3.86}, {-0.69, -181.68, 3.79}, {4.89, -179.44, 3.73}, {10.52, -177.34, 3.67}, {16.16, -175.30, 3.61}, {21.78, -173.17, 3.56}, {27.29, -170.78, 3.49}, {32.58, -167.93, 3.42}, {37.47, -164.45, 3.34}, {41.75, -160.25, 3.23}, {45.25, -155.38, 3.11}, {47.99, -150.04, 2.97}, {50.30, -144.49, 2.80}, {52.57, -138.93, 2.63}, {54.95, -133.41, 2.46}, {57.32, -127.89, 2.29}, {59.47, -122.29, 2.12}, {61.08, -116.50, 1.95}, {61.72, -110.54, 1.78}, {60.92, -104.61, 1.61}, {58.58, -99.09, 1.44}, {55.12, -94.19, 1.27}, {51.18, -89.66, 1.10}, {47.10, -85.25, 0.93}, {42.99, -80.87, 0.81}, {38.73, -76.63, 0.74}, {33.82, -73.23, 0.67}, {27.94, -72.42, 0.59}, {22.15, -73.97, 0.52}, {16.50, -76.00, 0.45}}},
    {"Legacy Peak Run", 842, {-73.07, -235.79}, {{-67.81, -232.85, 8.06}, {-62.52, -229.97, 7.54}, {-57.20, -227.14, 7.06}, {-51.85, -224.37, 6.63}, {-46.50, -221.60, 6.24}, {-41.16, -218.81, 5.90}, {-35.86, -215.95, 5.59}, {-30.62, -212.98, 5.31}, {-25.45, -209.89, 5.07}, {-20.36, -206.66, 4.85}, {-15.35, -203.31, 4.66}, {-10.37, -199.93, 4.49}, {-5.34, -196.61, 4.35}, {-0.22, -193.44, 4.21}, {4.98, -190.39, 4.10}, {10.22, -187.42, 3.99}, {15.45, -184.43, 3.89}, {20.62, -181.35, 3.79}, {25.67, -178.06, 3.69}, {30.49, -174.45, 3.59}, {34.99, -170.45, 3.49}, {39.05, -166.00, 3.38}, {42.58, -161.12, 3.26}, {45.54, -155.88, 3.13}, {48.00, -150.38, 2.97}, {50.21, -144.78, 2.81}, {52.47, -139.19, 2.64}, {54.84, -133.66, 2.47}, {57.22, -128.12, 2.29}, {59.39, -122.50, 2.12}, {61.03, -116.71, 1.95}, {61.71, -110.74, 1.78}, {60.97, -104.78, 1.61}, {58.66, -99.23, 1.44}, {55.21, -94.30, 1.27}, {51.26, -89.75, 1.10}, {47.17, -85.33, 0.93}, {43.05, -80.93, 0.81}, {38.79, -76.68, 0.74}, {33.86, -73.25, 0.67}, {27.98, -72.42, 0.59}, {22.17, -73.96, 0.52}, {16.50, -76.00, 0.45}}},
    {"Kandahar", 292, {39.44, -223.06}, {{36.54, -217.84, 11.51}, {34.21, -212.34, 10.46}, {32.76, -206.55, 9.45}, {32.29, -200.60, 8.49}, {32.71, -194.64, 7.58}, {33.86, -188.78, 6.73}, {35.52, -183.04, 5.95}, {37.51, -177.41, 5.24}, {39.71, -171.85, 4.60}, {41.97, -166.32, 4.05}, {44.22, -160.79, 3.59}, {46.39, -155.22, 3.22}, {48.45, -149.61, 2.96}, {50.54, -144.01, 2.79}, {52.77, -138.47, 2.62}, {55.13, -132.98, 2.45}, {57.49, -127.49, 2.28}, {59.60, -121.90, 2.11}, {61.15, -116.13, 1.94}, {61.72, -110.19, 1.77}, {60.84, -104.30, 1.60}, {58.43, -98.85, 1.43}, {54.96, -93.99, 1.26}, {51.03, -89.50, 1.09}, {46.97, -85.11, 0.93}, {42.88, -80.75, 0.81}, {38.64, -76.55, 0.74}, {33.73, -73.19, 0.67}, {27.88, -72.43, 0.59}, {22.12, -73.98, 0.52}, {16.50, -76.00, 0.45}}},
    {"Edelweiss", 502, {51.14, -201.16}, {{47.93, -196.11, 7.99}, {45.31, -190.73, 6.99}, {43.60, -185.01, 6.10}, {42.88, -179.07, 5.32}, {43.03, -173.09, 4.63}, {43.85, -167.16, 4.06}, {45.13, -161.32, 3.58}, {46.72, -155.55, 3.22}, {48.51, -149.83, 2.96}, {50.50, -144.19, 2.79}, {52.71, -138.63, 2.62}, {55.07, -133.13, 2.45}, {57.43, -127.63, 2.28}, {59.55, -122.03, 2.11}, {61.13, -116.26, 1.94}, {61.72, -110.31, 1.77}, {60.86, -104.41, 1.60}, {58.48, -98.94, 1.43}, {55.02, -94.06, 1.26}, {51.08, -89.56, 1.09}, {47.01, -85.16, 0.92}, {42.92, -80.80, 0.81}, {38.67, -76.58, 0.74}, {33.76, -73.21, 0.67}, {27.90, -72.43, 0.59}, {22.13, -73.98, 0.52}, {16.50, -76.00, 0.45}}},
  };
  return E;
}
constexpr double LANE = 8;   // half the width in the lane over the line
// (how far it has narrowed from the run's own width, point by point)
double narrows(const End& e, size_t i) { const double k = std::min(1.0, double(i + 1) / double(std::max<size_t>(1, e.pts.size() - 9))); return k * k * (3 - 2 * k); }
} // namespace

std::vector<std::vector<glm::dvec4>> villageEnds() {
  std::vector<std::vector<glm::dvec4>> out;
  for (const End& e : ends()) {
    std::vector<glm::dvec4> q;
    q.push_back({e.from.x, e.from.y, e.pts[0].z, 15});
    for (size_t i = 0; i < e.pts.size(); i++) q.push_back({e.pts[i].x, e.pts[i].y, e.pts[i].z, 15 + (LANE - 15) * narrows(e, i)});
    out.push_back(std::move(q));
  }
  return out;
}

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
      const dvec2 b(e->pts[i].x, e->pts[i].y);
      lanes.push_back({a.x, a.y, b.x, b.y, half + (LANE - half) * narrows(*e, i), 0});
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
