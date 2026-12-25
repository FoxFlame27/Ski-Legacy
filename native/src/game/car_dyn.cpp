#include "game/car_dyn.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {

namespace {
// overall ratios: the makers' gearboxes (8-speed automatics, 7-speed double clutches with their two final drives, the
// Yaris's six-speed manual, the two-speed rear axle of the e-tron GT and the Taycan)
const CarDyn CARS[] = {
  // name                       ev    n  ratios                                                             idle  red    Nm   W       lo    hi    lag   shift wheel front hcg   split stall
  {"car_vw_golf_gti",         false, 7, {14.17, 8.59, 5.52, 3.85, 2.94, 2.36, 1.98},                       820,  6800,  370, 180e3,  1600, 4300, 0.38, 0.09, 0.32, 0.62, 0.53, 1.00, 2600},
  {"car_audi_rs6",            false, 8, {16.02, 10.25, 6.87, 5.51, 4.21, 3.20, 2.64, 2.05},                680,  6800,  800, 441e3,  2100, 4500, 0.45, 0.16, 0.36, 0.55, 0.57, 0.40, 2700},
  {"car_bmw_x3",              false, 8, {17.77, 11.37, 7.35, 5.82, 4.45, 3.385, 2.78, 2.17},               720,  6700,  350, 180e3,  1500, 4600, 0.42, 0.20, 0.35, 0.51, 0.66, 0.40, 2400},
  {"car_mercedes_sls",        false, 7, {12.48, 8.04, 5.98, 4.73, 3.78, 3.08, 2.64},                       780,  7200,  650, 420e3,  4000, 5200, 0.00, 0.12, 0.34, 0.47, 0.48, 0.00, 2900},
  {"car_lamborghini_huracan", false, 7, {15.33, 10.19, 7.71, 6.09, 4.79, 3.84, 3.31},                      1000, 8500,  560, 449e3,  4500, 6600, 0.00, 0.07, 0.34, 0.43, 0.46, 0.30, 3600},
  {"car_toyota_gr_yaris",     false, 6, {13.94, 8.82, 6.05, 4.58, 3.62, 3.02},                             950,  7100,  360, 192e3,  3000, 4600, 0.45, 0.28, 0.32, 0.59, 0.52, 0.50, 3200},
  {"car_mercedes_gls",        false, 9, {17.50, 10.60, 7.36, 5.36, 3.96, 3.27, 2.81, 2.35, 1.96},          640,  6400,  700, 360e3,  2100, 4000, 0.45, 0.22, 0.38, 0.52, 0.72, 0.45, 2300},
  {"car_tesla_m3",            true,  1, {9.03},                                                            0,    17900, 560, 324e3,  0,    5200, 0.00, 0.00, 0.34, 0.48, 0.45, 0.42, 0},
  {"car_audi_etron_gt",       true,  2, {15.56, 8.16},                                                     0,    16000, 640, 390e3,  0,    5800, 0.00, 0.10, 0.35, 0.49, 0.48, 0.42, 0},
  {"car_porsche_taycan",      true,  2, {15.56, 8.05},                                                     0,    16000, 850, 500e3,  0,    5600, 0.00, 0.10, 0.35, 0.49, 0.47, 0.42, 0},
  // (any other car)
  {"",                        false, 6, {14.0, 8.6, 5.9, 4.4, 3.5, 2.9},                                   800,  6500,  300, 140e3,  1800, 4400, 0.35, 0.18, 0.33, 0.57, 0.56, 0.40, 2400}};
} // namespace

const CarDyn& carDyn(const std::string& name) {
  // (the Teslas and Porsches of the exported data carry longer names: the longest one that begins the car's name)
  const CarDyn* best = nullptr;
  size_t len = 0;
  for (const CarDyn& c : CARS) {
    const size_t n = std::strlen(c.name);
    if (n > len && name.compare(0, n, c.name) == 0) { best = &c; len = n; }
  }
  if (best) return *best;
  if (name.find("taycan") != std::string::npos) return CARS[9];
  return CARS[sizeof CARS / sizeof CARS[0] - 1];
}

double CarDyn::torqueAt(double rpm) const {
  double t = torque;
  if (!electric) {
    // builds up to the plateau, breathes out above the power peak
    if (rpm < peakLo) { const double x = std::clamp((rpm - idle * 0.6) / (peakLo - idle * 0.6), 0.0, 1.0); t *= 0.45 + 0.55 * x * (2 - x); }
    const double over = std::clamp((rpm - red * 0.93) / (red * 0.09), 0.0, 1.0);
    t *= 1 - 0.35 * over * over;
  }
  const double w = std::max(1.0, rpm) * 6.283185307179586 / 60;
  return std::min(t, power / w);
}

Grip gripOf(Ground g, double icy) {
  icy = std::clamp(icy, 0.0, 1.0);
  switch (g) {
    case Ground::Road: return {1.0 - 0.12 * icy, 0.015, 0.1, 14 - 2.0 * icy, 0, 0.55 * icy, 1};
    case Ground::Shoulder: return {0.72 - 0.06 * icy, 0.03, 0.5, 11, 0.12, 0.8, 0};
    case Ground::Piste: return {0.4, 0.02, 0.4, 9, 0.04, 1, 0};
    default: return {0.58, 0.05, 1, 8.5, 1, 1, 0};
  }
}
void gripToward(Grip& g, const Grip& to, double k) {
  auto e = [k](double& v, double t) { v += (t - v) * k; };
  e(g.mu, to.mu); e(g.roll, to.roll); e(g.rough, to.rough); e(g.stiff, to.stiff); e(g.deep, to.deep); e(g.snow, to.snow); e(g.tar, to.tar);
}
// v2 / r <= mu g: the speed goes with the root of the grip
double bendFactor(double icy) { return std::sqrt(gripOf(Ground::Road, icy).mu); }
double paceFactor(double icy) { return gripOf(Ground::Road, icy).mu; }

} // namespace sl
