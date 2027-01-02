#include "game/speedtest.h"
#include "world/scenery.h"
#include "core/log.h"
#include "engine/renderer.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

namespace sl {
using glm::dvec4;

namespace {
struct Shake { double rms = 0, worst = 0, p99 = 0; size_t at = 0; };
Shake shakeOf(const std::vector<double>& s) {
  Shake o;
  std::vector<double> a;
  constexpr int W = 5;
  for (size_t i = W; i + W < s.size(); i++) {
    double m = 0;
    for (int k = -W; k <= W; k++) m += s[size_t(long(i) + k)];
    const double d = std::fabs(s[i] - m / (2 * W + 1));
    o.rms += d * d; a.push_back(d);
    if (d > o.worst) { o.worst = d; o.at = i; }
  }
  if (a.empty()) return o;
  o.rms = std::sqrt(o.rms / double(a.size()));
  std::nth_element(a.begin(), a.begin() + long(a.size() * 99 / 100), a.end());
  o.p99 = a[a.size() * 99 / 100];
  return o;
}
}

DriveInput roadDriver(const Drive& drive, const Road& r, double& s, double kmh) {
  constexpr double LANE = 1.6;
  const dvec3 c = drive.pos();
  for (int k = 0; k < 12; k++) { const RoadPoint q = roadAt(r, s + 0.5); if ((c.x - q.x) * q.dx + (c.z - q.z) * q.dz > 0) s += 0.5; else break; }
  const double u = drive.speed(), ld = 6 + u * 0.55;
  const RoadPoint g = roadAt(r, std::min(r.length - 0.5, s + ld));
  const double tx = g.x - g.dz * LANE - c.x, tz = g.z + g.dx * LANE - c.z, a = wrapPi(std::atan2(tx, tz) - drive.yaw());
  double tight = 0;
  for (double q = 5; q < 20 + u * 2.6; q += 6) {
    const RoadPoint A = roadAt(r, std::min(r.length - 1, s + q)), B = roadAt(r, std::min(r.length - 1, s + q + 12));
    const double k = std::fabs(wrapPi(std::atan2(B.dx, B.dz) - std::atan2(A.dx, A.dz))) / 12, stop = std::max(0.0, q - 6);
    tight = std::max(tight, k / (1 + 2 * 4.5 * stop * k / 5.0));   // (it can still brake for that one)
  }
  const double want = std::min(kmh / 3.6, std::sqrt(5.0 / std::max(1e-4, tight))), lock = std::clamp(2.7 * 7.0 / std::max(1.0, u * u) + 0.015, 0.03, 0.6);
  DriveInput di;
  di.steer = float(std::clamp(2 * 2.7 * std::sin(a) / ld / lock, -1.0, 1.0));
  di.throttle = u < want - 0.3 ? 1.f : u < want + 0.4 ? 0.45f : 0.f; di.brake = u > want + 2.5 ? 0.7f : 0.f;
  return di;
}

bool FastDrive::press(Drive& drive, World& world, const Transport& t, const std::function<bool(const dvec3&, double)>& seat, DriveInput& out) {
  if (road_ < 0) {
    const char* e = std::getenv("SKI_LEGACY_ROAD");
    for (size_t i = 0; i < t.roads.size(); i++) if (road_ < 0 || t.roads[i].length > t.roads[size_t(road_)].length) road_ = int(i);
    if (e) road_ = std::clamp(std::atoi(e), 0, int(t.roads.size()) - 1);
    if (const char* at = std::getenv("SKI_LEGACY_ROADAT")) s_ = std::atof(at);   // (metres from its start)
    const RoadPoint p = roadAt(t.roads[size_t(road_)], s_);
    const double x = p.x - p.dz * 1.6, z = p.z + p.dx * 1.6;
    if (!seat(dvec3(x, world.groundHeight(x, z, 1e30), z), std::atan2(p.dx, p.dz))) return false;
    SL_INFO("[fastdrive] road %d, %.0f m", road_, t.roads[size_t(road_)].length);
  }
  const Road& r = t.roads[size_t(road_)];
  const char* v = std::getenv("SKI_LEGACY_SPEEDS");
  out = roadDriver(drive, r, s_, v ? std::atof(v) : 200);
  f_++;
  const bool in = (f_ / 300) % 2 == 1;   // (five seconds from outside, five from the seat)
  if (in != cockpit_ || f_ == 1) { cockpit_ = in; drive.setCockpit(in); }
  if (s_ < r.length - 25 && drive.active() && f_ < 60 * 90) return true;
  report();
  return false;
}

void FastDrive::seen(const Camera& cam, const Drive& drive) {
  if (f_ < 60 || !drive.active() || f_ % 300 < 45) { for (int v = 0; v < 2; v++) for (auto& q : S_[v]) if (!q.empty() && !std::isnan(q.back())) q.push_back(std::nan("")); return; }
  const int v = cockpit_ ? 1 : 0;
  const double px = 540 / std::tan(glm::radians(double(cam.fovY)) / 2);
  const dvec3 R(cam.basis[0]), U(cam.basis[1]), F(-cam.basis[2]);
  const dvec3 c = dvec3(drive.carMatrix() * glm::dvec4(0, 0.7, v ? 1.5 : 0, 1)) - cam.pos;
  const double z = std::max(0.2, glm::dot(c, F));
  double yaw = std::atan2(F.x, F.z) * px;
  auto& Y = S_[v][3];
  if (!Y.empty() && !std::isnan(Y.back())) { while (yaw - Y.back() > PI * px) yaw -= 2 * PI * px; while (yaw - Y.back() < -PI * px) yaw += 2 * PI * px; }
  S_[v][0].push_back(glm::dot(c, R) / z * px); S_[v][1].push_back(glm::dot(c, U) / z * px); S_[v][2].push_back(std::asin(std::clamp(F.y, -1.0, 1.0)) * px); Y.push_back(yaw); S_[v][4].push_back(drive.speed() * 3.6);
}

void FastDrive::report() {
  static const char* N[4] = {"car aside", "car up", "whole view up", "whole view aside"};
  // (by how fast it goes)
  for (int v = 0; v < 2; v++) for (int band = 0; band < 4; band++) {
    const double lo = band * 50, hi = lo + 50;
    std::string l; size_t n = 0;
    for (int k = 0; k < 4; k++) {
      const auto& s = S_[v][k];
      std::vector<double> a; double sq = 0, worst = 0;
      for (size_t i = 5; i + 5 < s.size(); i++) {
        double m = 0;
        for (size_t q = i - 5; q <= i + 5; q++) m += s[q];
        if (std::isnan(m) || S_[v][4][i] < lo || S_[v][4][i] >= hi) continue;
        const double d = std::fabs(s[i] - m / 11);
        a.push_back(d); sq += d * d; worst = std::max(worst, d);
      }
      n = a.size();
      if (!n) break;
      char b[96]; std::snprintf(b, sizeof b, "%s%s %.2f px (worst %.1f)", k ? ", " : "", N[k], std::sqrt(sq / double(n)), worst); l += b;
    }
    if (n) SL_INFO("[fastdrive] %s, %.0f-%.0f km/h, %zu pictures: shaking %s", v ? "driver's view" : "outside view", lo, hi, n, l.c_str());
  }
}

void speedTest(Drive& drive, World& world, const Transport& t, const std::function<bool(const dvec3&, double)>& seat) {
  constexpr double STEP = 1.0 / 120, LANE = 1.6;
  std::vector<double> speeds;
  { const char* e = std::getenv("SKI_LEGACY_SPEEDS"); std::string s = e ? e : "100,150,200"; for (size_t i = 0; i < s.size();) { size_t j = s.find(',', i); if (j == std::string::npos) j = s.size(); speeds.push_back(std::atof(s.substr(i, j - i).c_str())); i = j + 1; } }
  std::vector<int> roads;
  for (size_t i = 0; i < t.roads.size(); i++) if (t.roads[i].length > 400) roads.push_back(int(i));
  std::sort(roads.begin(), roads.end(), [&](int a, int b) { return t.roads[size_t(a)].length > t.roads[size_t(b)].length; });
  if (roads.size() > 8) roads.resize(8);
  auto others = drive.gatherOthers;
  drive.gatherOthers = nullptr;
  uint32_t seed = 7;
  auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); };
  double now = 1000;
  for (double kmh : speeds) for (int view = 0; view < 2; view++) {
    std::vector<std::vector<double>> S(8);   // car on the picture x, y (px), its turn and lean in it (deg), the horizon up/down and its lean (px, deg), the camera's height (mm), aside (mm)
    double secs = 0, vsum = 0, airT = 0; size_t frames = 0, hops = 0, away = 0;
    std::vector<dvec4> where;
    std::vector<Shake> sum(8);
    std::vector<double> sq(8, 0), all;
    std::vector<size_t> cnt(8, 0);
    dvec4 worstAt(0);
    double worstV = 0;
    for (int ri : roads) {
      const Road& r = t.roads[size_t(ri)];
      for (auto& v : S) v.clear();
      where.clear();
      double s = 12;
      const RoadPoint p0 = roadAt(r, s);
      const dvec3 at(p0.x - p0.dz * LANE, 0, p0.z + p0.dx * LANE);
      const double yaw0 = std::atan2(p0.dx, p0.dz);
      if (!seat(dvec3(at.x, world.groundHeight(at.x, at.z, 1e30), at.z), yaw0)) continue;
      drive.setCockpit(view == 1);
      double acc = 0, v = kmh / 3.6 * 0.5;
      drive.debugRoll(std::sin(yaw0) * v, std::cos(yaw0) * v);
      bool wasAir = false;
      double camYaw0 = 0, carYaw0 = 0;
      (void)camYaw0; (void)carYaw0;
      for (int f = 0; f < 60 * 70; f++) {
        const double dt = 1.0 / 60 + (rnd() - 0.5) * 0.005 + (f % 97 == 0 ? 0.012 : 0);
        acc += dt;
        while (acc >= STEP) {
          acc -= STEP; now += STEP;
          const DriveInput di = roadDriver(drive, r, s, kmh);
          drive.fixedUpdate(STEP, di, now);
          if (drive.air()) airT += STEP;
          if (drive.air() && !wasAir) hops++;
          wasAir = drive.air();
        }
        DriveFrameInput in;
        in.now = now; in.between = acc / STEP;
        drive.frame(dt, in);
        if (s > r.length - 25 || !drive.active()) break;
        if (f < 90) continue;
        const glm::dmat4 M = drive.carMatrix();
        { const RoadPoint q = roadAt(r, s); if (std::hypot(M[3].x - q.x, M[3].z - q.z) > 7) { away++; if (away > 200) break; } }
        Camera cam;
        drive.cameraFor(cam);
        const double px = 540 / std::tan(glm::radians(double(cam.fovY)) / 2);
        const dvec3 R(cam.basis[0]), U(cam.basis[1]), F(-cam.basis[2]);
        const dvec3 c = dvec3(M * glm::dvec4(0, 0.7, view ? 1.5 : 0, 1)) - cam.pos;
        const double z = std::max(0.2, glm::dot(c, F));
        const dvec3 cx = dvec3(M[0]), cz = dvec3(M[2]);
        S[0].push_back(glm::dot(c, R) / z * px); S[1].push_back(glm::dot(c, U) / z * px);
        S[2].push_back(glm::degrees(std::atan2(glm::dot(cz, R), glm::dot(cz, F)))); S[3].push_back(glm::degrees(std::asin(std::clamp(glm::dot(cx, U), -1.0, 1.0))));
        S[4].push_back(std::asin(std::clamp(F.y, -1.0, 1.0)) * px); S[5].push_back(glm::degrees(std::asin(std::clamp(R.y, -1.0, 1.0))));
        // (its height over a line through the last pictures would hide the hill: the hill itself is slow)
        S[6].push_back(cam.pos.y * 1000);
        S[7].push_back(std::atan2(F.x, F.z) * px);
        if (S[7].size() > 1) { double& y1 = S[7].back(); const double y0 = S[7][S[7].size() - 2]; while (y1 - y0 > PI * px) y1 -= 2 * PI * px; while (y1 - y0 < -PI * px) y1 += 2 * PI * px; }
        where.push_back(dvec4(M[3].x, M[3].z, double(ri), s));
        secs += dt; vsum += drive.speed(); frames++;
      }
      for (size_t k = 0; k < S.size(); k++) {
        const Shake q = shakeOf(S[k]);
        sq[k] += q.rms * q.rms * double(S[k].size()); cnt[k] += S[k].size();
        sum[k].worst = std::max(sum[k].worst, q.worst); sum[k].p99 = std::max(sum[k].p99, q.p99);
        if (k == 4 && q.worst > worstV && !where.empty()) { worstV = q.worst; worstAt = where[q.at]; }
      }
    }
    static const char* N[8] = {"car aside px", "car up px", "car turn deg", "car lean deg", "horizon px", "horizon lean deg", "eye height mm", "view aside px"};
    std::string l;
    char b[160];
    for (int k = 0; k < 8; k++) { std::snprintf(b, sizeof b, "%s%s %.2f (1 %% over %.2f, worst %.1f)", k ? "; " : "", N[k], std::sqrt(sq[size_t(k)] / double(std::max<size_t>(1, cnt[size_t(k)]))), sum[size_t(k)].p99, sum[size_t(k)].worst); l += b; }
    SL_INFO("[speedtest] %.0f km/h, %s: %.0f s, %.0f km/h on average, %zu hops, %.1f %% of the time off the ground, off the road %zu pictures: %s; horizon's worst at (%.1f, %.1f) road %.0f, %.0f m", kmh, view ? "driver's view" : "outside view", secs,
            frames ? vsum / double(frames) * 3.6 : 0, hops, 100 * airT / std::max(1.0, secs), away, l.c_str(), worstAt.x, worstAt.y, worstAt.z, worstAt.w);
  }
  drive.gatherOthers = others;
}

void exitTest(const Drive& drive, const Scenery& scenery) {
  std::vector<Collider> all = scenery.colliders();
  const size_t map = all.size();
  all.insert(all.end(), drive.around.begin(), drive.around.end());
  int tried = 0, shut = 0, inside = 0, through = 0, side[3] = {0, 0, 0}, own = 0;
  const double W = 1.95, H = 2.35;
  for (size_t i = 0; i < all.size(); i++) {
    const Collider& c = all[i];
    if (c.r >= 0 || c.rail || c.soft || c.low > -1e29 || std::max(c.hw, c.hd) < 1.2 || (i < map && i % 3)) continue;
    const double cs = std::cos(c.rot), sn = std::sin(c.rot);
    for (int f = 0; f < 4; f++) for (double gap : {0.12, 0.45, 0.8}) {   // (along each of its sides, the driver's door to it and away from it)
      const bool alongX = f < 2; const double s = f & 1 ? -1 : 1, off = (alongX ? c.hd : c.hw) + gap + W / 2;
      if ((alongX ? c.hw : c.hd) < 1.2) continue;
      const double lx = alongX ? 0 : off * s, lz = alongX ? off * s : 0, x = c.x + lx * cs - lz * sn, z = c.z + lx * sn + lz * cs;
      const dvec2 d = alongX ? dvec2(cs, sn) : dvec2(-sn, cs);
      for (int t = 0; t < 2; t++) {
        const double yaw = std::atan2(d.x, d.y) + t * PI;
        bool fits = true;   // (the car itself stands free)
        for (double a = -H; a <= H && fits; a += 0.47) for (double b : {-0.9, 0.0, 0.9}) fits = fits && drive.standsClear(x + std::sin(yaw) * a + std::cos(yaw) * b, z + std::cos(yaw) * a - std::sin(yaw) * b, 0.05);
        if (!fits) continue;
        tried++; if (i >= map) own++;
        dvec3 out(0);
        if (!drive.exitSpot(x, z, yaw, W, H, -1, out)) { shut++; if (shut < 6) SL_INFO("[exittest] shut in at (%.1f, %.1f) yaw %.2f, gap %.2f", x, z, yaw, gap); continue; }
        if (!drive.standsClear(out.x, out.y, 0.28)) inside++;
        const double a = (out.x - x) * std::sin(yaw) + (out.y - z) * std::cos(yaw), b = (out.x - x) * std::cos(yaw) - (out.y - z) * std::sin(yaw);
        side[std::fabs(a) > H ? 2 : b > 0 ? 0 : 1]++;
        const dvec2 e(x + std::sin(yaw) * std::clamp(a, -H, H) + std::cos(yaw) * std::clamp(b, -W / 2, W / 2), z + std::cos(yaw) * std::clamp(a, -H, H) - std::sin(yaw) * std::clamp(b, -W / 2, W / 2));
        for (int k = 1; k < 30; k++) { const dvec2 q = glm::mix(e, dvec2(out.x, out.y), k / 30.0); if (!drive.standsClear(q.x, q.y, 0.02)) { through++; if (through < 6) SL_INFO("[exittest] through something at (%.1f, %.1f) yaw %.2f", x, z, yaw); break; } }
      }
    }
  }
  SL_INFO("[exittest] %d places (%d of them at the chalets', the workshop's and the dealer's own fences and walls): out at the driver's door %d, the other door %d, behind or in front %d; shut in %d, inside something %d, through something %d", tried, own, side[0], side[1], side[2], shut, inside, through);
}

} // namespace sl
