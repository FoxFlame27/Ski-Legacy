#include "engine/vertex_pack.h"
#include "world/village_paving.h"
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "platform/platform.h"
#include "world/village.h"
#include "world/world.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <nlohmann/json.hpp>
#include <unordered_set>
#include <utility>

namespace sl {
namespace {
double h1(double x) { const double s = std::sin(x * 127.1 + 311.7) * 43758.5453; return s - std::floor(s); }
double wave(double x, double z) {
  const double i = std::floor(x), j = std::floor(z), f = x - i, g = z - j, u = f * f * f * (f * (f * 6 - 15) + 10), v = g * g * g * (g * (g * 6 - 15) + 10);
  auto H = [&](double a, double b) { return h1(a + b * 57.31); };
  return (H(i, j) * (1 - u) + H(i + 1, j) * u) * (1 - v) + (H(i, j + 1) * (1 - u) + H(i + 1, j + 1) * u) * v;
}
/// two shapes joined, the corners between them filled by an arc of radius r
double join(double a, double b, double r) {
  const double u = std::max(r - a, 0.0), v = std::max(r - b, 0.0);
  return std::max(r, std::min(a, b)) - std::sqrt(u * u + v * v);
}
double along(const dvec2& a, const dvec2& b, const dvec2& q, double& t) {
  const dvec2 e = b - a;
  t = glm::clamp(glm::dot(q - a, e) / std::max(1e-9, glm::dot(e, e)), 0.0, 1.0);
  return glm::length(a + e * t - q);
}
constexpr double BIN = 8, REACH = 7;          // (the field is true this far out)
constexpr double FINE = 0.25, OUT = 1.05;     // (the lip's grid; how far it runs out)
constexpr double MOUTH = 2.6;                 // (the radius of the corners where a street meets a road)
constexpr double ROAD = 3.4, ONTO = 2.9;      // (Transport::ROAD_HALF; how far a street's mouth lies over the road)
constexpr double OPEN = 1000;                 // (Hit::along at a road's free end: no row of setts across it)
int64_t key(int64_t a, int64_t b) { return (a << 32) ^ (b & 0xffffffff); }
int64_t bin(double v) { return int64_t(std::floor(v / BIN)); }
}

double VillagePaving::edge(double x, double z, double* open) const {
  double d = road_ ? road_(x, z) : 1e9;
  if (open) *open = 0;
  // (a road's free end stops square there, not round; from it the paving runs on along the road and thins out)
  for (const Stop& s : stops_) {
    const dvec2 v = dvec2(x, z) - s.at;
    const double l = glm::length(v), o = glm::dot(v, s.out), side = std::fabs(v.x * s.out.y - v.y * s.out.x) - ROAD;
    if (l > 15) continue;
    if (o > 0 && std::fabs(l - ROAD - d) < 0.05) d = std::hypot(o, std::max(0.0, side));
    else if (o <= 0 && side < 0) d = std::max(d, o * 0.24);
    if (open) *open = 1 - smoothstep(9.0, 15.0, l);
  }
  return d;
}

void VillagePaving::plan(const Village& village, At road, std::vector<Stop> stops, const std::vector<Spot>& spots) {
  road_ = std::move(road); stops_ = std::move(stops);
  ways_.clear(); near_.clear(); doors_.clear(); mouths_.clear();
  if (!village.loaded() || !village.data() || !village.data()->contains("paths")) return;
  struct Raw { std::vector<dvec2> p; double w = 3; bool door = false; double kept = 0, porch = 0; bool whole = false; };   // (whole: its ends stay as they are)
  std::vector<Raw> raw;
  auto inHouse = [&](const dvec2& q, double pad) {
    for (const VillageBuilding& b : village.buildings()) {
      const double dx = q.x - b.x, dz = q.y - b.z, c = std::cos(b.yaw), s = std::sin(b.yaw);
      if (std::fabs(dx * c - dz * s) < b.w / 2 + pad && std::fabs(dx * s + dz * c) < b.d / 2 + pad) return true;
    }
    return false;
  };
  for (const auto& path : (*village.data())["paths"]) {
    Raw r;
    r.door = path.value("name", std::string()).rfind("door ", 0) == 0;
    r.w = std::max(r.door ? 2.4 : 3.0, path["w"].get<double>());   // (as wide as the snow blower goes: narrower, the snow at its sides all but closed it)
    for (const auto& q : path["pts"]) r.p.push_back(dvec2(q[0].get<double>(), q[1].get<double>()));
    if (r.p.size() < 2) continue;
    if (r.p.size() > 8 && glm::length(r.p.front() - r.p.back()) < 0.5) {   // (the ring round the square: the whole square is paved)
      square_ = dvec2(0);
      for (size_t i = 1; i < r.p.size(); i++) square_ += r.p[i] / double(r.p.size() - 1);
      squareR_ = 0;
      for (const dvec2& q : r.p) squareR_ = std::max(squareR_, glm::length(q - square_) + r.w / 2);
      continue;
    }
    // (a corner of it under a house: the way goes past the house)
    for (size_t i = 1; i + 1 < r.p.size();) if (inHouse(r.p[i], -0.5)) r.p.erase(r.p.begin() + long(i)); else i++;
    raw.push_back(std::move(r));
  }
  // what the layout leaves open: the lane along the shop row from the road to the square, and three ways that broke off in
  // the snow led on, to the Silberhorn gondola, round behind the town hall and up to the way to the heliport. The gondola
  // halls are gone into at the side (gondola_station.cpp): the ways used to stop before their blank fronts
  raw.push_back({{{-9.2, 41.6}, {-8.2, 29}, {-7.8, 21}, {-6.6, 14.5}, {-5.0, 9}}, 3.4});
  raw.push_back({{{-56, 82}, {-59.6, 80.2}, {-62.3, 76.6}, {-64.3, 76.9}, {-64.5, 79.4}}, 3.2, false, 0, 0, true});
  raw.push_back({{{2, -55}, {6.2, -55.0}, {10.6, -56.4}, {10.8, -59.6}, {8.6, -60.3}, {5.9, -60.2}}, 3.2, false, 0, 0, true});
  raw.push_back({{{87.4, 12.2}, {90.4, 12.8}, {92.8, 11.6}, {92.0, 8.2}}, 3.2, false, 0, 0, true});
  for (const dvec2& d : {dvec2(-64.4, 78.9), dvec2(6.45, -60.2), dvec2(92.1, 8.7)}) doors_.push_back(d);
  raw.push_back({{{34, 118}, {31, 122.5}, {20, 124}, {-2, 124}, {-15.2, 124}}, 3.0});
  raw.push_back({{{104, 52}, {113, 47.5}, {123, 38}, {129.5, 30.5}}, 3.2});
  // (where a road stops: room to turn round)
  for (const Stop& s : stops_) raw.push_back({{s.at + s.out * 1.6, s.at - s.out * 5.0}, 11.6, false, 0.9, 0, true});
  auto distTo = [&](const Raw& r, const dvec2& q, dvec2* at) {
    double best = 1e9;
    for (size_t i = 0; i + 1 < r.p.size(); i++) {
      double t; const double d = along(r.p[i], r.p[i + 1], q, t) - r.w / 2;
      if (d < best) { best = d; if (at) *at = r.p[i] + (r.p[i + 1] - r.p[i]) * t; }
    }
    return best;
  };
  auto others = [&](size_t self, const dvec2& q, dvec2* at) {   // (the nearest other way; the square counts)
    double best = squareR_ > 0 ? glm::length(q - square_) - squareR_ : 1e9;
    if (at && best < 1e8) *at = square_;
    for (size_t k = 0; k < raw.size(); k++) if (k != self) {
      dvec2 a; const double d = distTo(raw[k], q, &a);
      if (d < best) { best = d; if (at) *at = a; }
    }
    return best;
  };
  // (a hotel's or a shop's way in is as wide as its porch and swept; a house without a path to its door gets one)
  for (const VillageBuilding& b : village.buildings()) {
    const dvec2 f(std::sin(b.yaw), std::cos(b.yaw)), door = dvec2(b.x, b.z) + f * (b.d / 2 + 0.6);
    const bool open = b.kind != "house";
    const bool atRoad = road_(door.x, door.y) < 3;   // (a house right beside the road: its whole front is cleared to it)
    const double w = atRoad ? 4.6 : !open ? 2.4 : b.w > 23 ? 4.2 : 3.2, kept = !open ? 0.86 : 0.95, porch = open && b.w > 23 ? 8.6 : 0;
    if (b.id.rfind("shop_pastel", 0) == 0) {         // (three shops in a row: a walk along their fronts, past every door)
      const dvec2 u(f.y, -f.x), q = dvec2(b.x, b.z) + f * (b.d / 2 + 1.5);
      raw.push_back({{q - u * (b.w / 2 - 1.2), q, q + u * (b.w / 2 - 1.2)}, 2.6, false, 0.92, 0, true});
    }
    bool has = false;
    for (Raw& r : raw) if (r.door && glm::length(r.p.front() - door) < 2.5) { r.w = w; r.kept = kept; r.porch = porch; has = true; }
    if (has) continue;
    dvec2 at;
    const double d = others(raw.size(), door, &at);
    if (d < 0.5 || d > 18 || atRoad) continue;
    raw.push_back({{door - f * 1.0, door + f * 1.2, at}, w, true, kept, porch});
  }
  for (const Spot& s : spots) {
    dvec2 at;
    const double d = others(raw.size(), s.at, &at);
    doors_.push_back(s.at);
    if (d < 0.5 || d > 22 || road_(s.at.x, s.at.y) < 1) continue;
    for (double t = 1.6; t < 16; t += 0.5) if (others(raw.size(), s.at + s.out * t, nullptr) < -0.6) { at = s.at + s.out * (t + 0.6); break; }   // (straight out, if a street passes there)
    raw.push_back({{s.at - s.out * 1.2, s.at + s.out * 1.6, at}, s.w, true, 0.95, 0, true});
  }
  size_t toRoad = 0, dead = 0;
  for (size_t k = 0; k < raw.size(); k++) {
    Raw& r = raw[k];
    double tail[2] = {0, 0};
    for (int e = 0; e < 2 && !r.whole; e++) {
      const dvec2 q = e ? r.p.back() : r.p.front();
      if (road_(q.x, q.y) >= 0.5) {
        dvec2 at;
        const double d = others(k, q, &at);
        if (d < 0) continue;
        if (r.door && inHouse(q, 1.6)) { doors_.push_back(q); continue; }
        if (d < 3.5 && d < road_(q.x, q.y)) { r.p.insert(e ? r.p.end() : r.p.begin(), at); continue; }
      }
      if (road_(q.x, q.y) < 10) {   // (on to the road beside it, a little way onto its edge)
        dvec2 dir = glm::normalize(q - (e ? r.p[r.p.size() - 2] : r.p[1])), at = q;
        std::vector<dvec2> more;
        for (int i = 0; i < 30 && road_(at.x, at.y) > -2.6; i++) {
          const double h = 0.3, gx = road_(at.x + h, at.y) - road_(at.x - h, at.y), gz = road_(at.x, at.y + h) - road_(at.x, at.y - h), gl = std::hypot(gx, gz);
          if (gl > 1e-6) dir = glm::normalize(dir * 0.55 - dvec2(gx, gz) / gl * 0.45);
          at += dir * 0.6;
          more.push_back(at);
        }
        for (const dvec2& m : more) r.p.insert(e ? r.p.end() : r.p.begin(), m);
        toRoad++;
        continue;
      }
      if (inHouse(q, 1.6)) { doors_.push_back(q); continue; }
      // (it goes on past its last junction to nothing: it ends at that junction)
      double cut = -1, run = 0;
      const int n = int(r.p.size());
      for (int i = 0; i + 1 < n && cut < 0 && run < 26; i++) {
        const dvec2 a = r.p[size_t(e ? n - 1 - i : i)], b = r.p[size_t(e ? n - 2 - i : i + 1)];
        const double l = glm::length(b - a);
        for (double t = 0; t < l && cut < 0; t += 0.5) {
          const dvec2 p = a + (b - a) * (t / l);
          if (run + t < 1 || others(k, p, nullptr) > -0.3) continue;
          cut = run + t;
          for (int j = 0; j <= i; j++) { if (e) r.p.pop_back(); else r.p.erase(r.p.begin()); }
          r.p.insert(e ? r.p.end() : r.p.begin(), p);
        }
        run += l;
      }
      if (cut >= 0 && r.p.size() > 1) continue;
      tail[e] = 9;                 // (it leads nowhere: the last metres are only trodden)
      dead++;
      SL_WARN("village paving: a way ends in the snow at (%.1f, %.1f)", q.x, q.y);
    }
    // a round forecourt, not a bar with two half circles on it
    double len = 0;
    for (size_t i = 1; i < r.p.size(); i++) len += glm::length(r.p[i] - r.p[i - 1]);
    if (r.w > 8 && len < r.w * 1.5 && !r.whole) { const dvec2 a = r.p.front(), b = r.p.back(), d = glm::normalize(b - a) * std::min(len * 0.4, r.w * 0.25); r.p.front() = a + d; r.p.back() = b - d; }
    // its corners rounded, points every metre
    std::vector<dvec2> bent{r.p.front()};
    for (size_t i = 1; i + 1 < r.p.size(); i++) {
      const dvec2 a = r.p[i - 1] - r.p[i], b = r.p[i + 1] - r.p[i];
      const double la = glm::length(a), lb = glm::length(b), t = std::min(r.w * 1.1 + 0.5, 0.45 * std::min(la, lb));
      if (t < 0.4) { bent.push_back(r.p[i]); continue; }
      const dvec2 p0 = r.p[i] + a / la * t, p2 = r.p[i] + b / lb * t;
      for (int s = 0; s <= 6; s++) { const double u = s / 6.0; bent.push_back(p0 * ((1 - u) * (1 - u)) + r.p[i] * (2 * u * (1 - u)) + p2 * (u * u)); }
    }
    bent.push_back(r.p.back());
    Way w;
    const double kept = r.kept > 0 ? r.kept : r.door ? 0.86 : r.w >= 4 ? 1.0 : 0.95;
    for (size_t i = 0; i + 1 < bent.size(); i++) {
      const int n = std::max(1, int(std::ceil(glm::length(bent[i + 1] - bent[i]) / 1.0)));
      for (int s = 0; s < n; s++) w.p.push_back(bent[i] + (bent[i + 1] - bent[i]) * (double(s) / n));
    }
    w.p.push_back(bent.back());
    std::vector<double> S(w.p.size(), 0.0);
    for (size_t i = 1; i < w.p.size(); i++) S[i] = S[i - 1] + glm::length(w.p[i] - w.p[i - 1]);
    for (size_t i = 0; i < w.p.size(); i++) {
      double k0 = 1, k1 = 1;
      if (tail[0] > 0) { k0 = std::min(k0, smoothstep(0, tail[0], S[i])); k1 = std::min(k1, smoothstep(0, 6, S[i])); }
      if (tail[1] > 0) { k0 = std::min(k0, smoothstep(0, tail[1], S.back() - S[i])); k1 = std::min(k1, smoothstep(0, 6, S.back() - S[i])); }
      w.half.push_back(std::max(r.w / 2 * (0.5 + 0.5 * k1), r.porch / 2 + (r.w - r.porch) / 2 * smoothstep(1.5, 7, S[i])));   // (before a hotel's steps as wide as they are)
      w.stone.push_back(kept * k0);
    }
    w.fillet = r.door ? 0.9 + r.w * 0.5 : std::min(3.4, 1.6 + r.w * 0.45);
    // where it runs into a road
    for (size_t i = 0; i + 1 < w.p.size(); i++) {
      dvec2 a = w.p[i], b = w.p[i + 1];
      double open = 0;
      if ((edge(a.x, a.y, &open) > 0) == (edge(b.x, b.y) > 0) || open > 0) continue;
      const bool in = edge(a.x, a.y) > 0;
      for (int s = 0; s < 14; s++) { const dvec2 m = (a + b) * 0.5; ((edge(m.x, m.y) > 0) == in ? a : b) = m; }
      const double h = 0.6;
      const dvec2 n(road_(a.x + h, a.y) - road_(a.x - h, a.y), road_(a.x, a.y + h) - road_(a.x, a.y - h));
      if (glm::length(n) > 1e-6) mouths_.push_back({a, glm::normalize(n), w.half[i]});
    }
    ways_.push_back(std::move(w));
  }
  std::stable_sort(ways_.begin(), ways_.end(), [](const Way& a, const Way& b) { return a.half[a.half.size() / 2] > b.half[b.half.size() / 2]; });
  size_t metres = 0;
  for (size_t k = 0; k < ways_.size(); k++)
    for (size_t i = 0; i + 1 < ways_[k].p.size(); i++) {
      const dvec2 a = ways_[k].p[i], b = ways_[k].p[i + 1];
      const double e = std::max(ways_[k].half[i], ways_[k].half[i + 1]) + REACH;
      metres++;
      for (int64_t x = bin(std::min(a.x, b.x) - e); x <= bin(std::max(a.x, b.x) + e); x++)
        for (int64_t z = bin(std::min(a.y, b.y) - e); z <= bin(std::max(a.y, b.y) + e); z++) near_[key(x, z)].push_back({int(k), int(i)});
    }
  SL_INFO("village paving: %zu ways, about %zu m; %zu ends carried on to the road (%zu mouths), %zu ends in the snow, %zu doors", ways_.size(), metres, toRoad, mouths_.size(), dead, doors_.size());
}

// how far the snow has crept in over the side of a paved place, metres
double VillagePaving::drifted(double x, double z) const {
  double k = 2.3 * smoothstep(0.38, 0.86, wave(x * 0.155 + 21, z * 0.155 - 13)) + 1.5 * (wave(x * 0.37 - 5, z * 0.37 + 31) - 0.42) + 0.5 * (wave(x * 0.9, z * 0.9 + 3) - 0.5);
  for (const dvec2& d : doors_) if (std::fabs(d.x - x) < 6 && std::fabs(d.y - z) < 6) k *= smoothstep(2.0, 6.0, std::hypot(d.x - x, d.y - z));
  return k;
}

VillagePaving::Hit VillagePaving::field(double x, double z) const {
  Hit h;
  if (ways_.empty()) return h;
  const dvec2 q(x, z);
  double sw = 0, sh = 0, ss = 0, best = 1e9;
  auto add = [&](double d, double half, double stone, double r) {
    h.d = h.d > 1e8 ? d : join(h.d, d, r);
    best = std::min(best, d);
    const double w = 1 / (0.04 + std::max(0.0, d + 0.4) * std::max(0.0, d + 0.4)) * half;
    sw += w; sh += w * half; ss += w * stone;
  };
  if (squareR_ > 0) {
    // (round the Christmas tree the snow stays lying)
    const double r = glm::length(q - square_);
    if (r < squareR_ + REACH + BIN) add(std::max(r - squareR_, 2.7 - r), std::min(5.0, 1.2 + r * 0.4), 0.86, 3);
  }
  const auto it = near_.find(key(bin(x), bin(z)));
  if (it != near_.end())
    for (size_t i = 0; i < it->second.size();) {
      const int k = it->second[i].first;
      const Way& w = ways_[size_t(k)];
      double d = 1e9, half = 1, stone = 1;
      for (; i < it->second.size() && it->second[i].first == k; i++) {
        const size_t s = size_t(it->second[i].second);
        double t; const double l = along(w.p[s], w.p[s + 1], q, t), hw = w.half[s] + (w.half[s + 1] - w.half[s]) * t;
        if (l - hw < d) { d = l - hw; half = hw; stone = w.stone[s] + (w.stone[s + 1] - w.stone[s]) * t; }
      }
      add(d, half, stone, w.fillet);
    }
  if (h.d > 1e8) return h;
  h.half = sh / sw; h.stone = ss / sw;
  // (the shovel's edge is never a ruler's)
  h.d += ((wave(x * 0.21 + 3, z * 0.21) - 0.5) * 0.62 + (wave(x * 0.63 - 7, z * 0.63 + 4) - 0.5) * 0.26) * std::min(1.0, h.half / 2.0);
  double open = 0;
  h.road = edge(x, z, &open);
  // (and a broad forecourt has no outline at all: the snow has drifted in over its sides in tongues, metres here, nothing
  // there; before a door and where it opens on to a road it is kept clear)
  if (const double broad = smoothstep(1.7, 4.2, h.half); broad > 0 && h.d > -5) h.d += drifted(x, z) * broad * smoothstep(0.6, 4.5, h.road);
  if (open > 0) h.along = OPEN;
  if (h.road < 8.5) {
    // the mouth: wider towards the road in a quarter circle on both sides, over the road's edge and out on it. Anywhere
    // else along a road the paving keeps off its edge
    double m = open, out = open > 0 ? -1e9 : 1e9, near = 14;
    for (const Mouth& M : mouths_) {
      const dvec2 v = q - M.at;
      const double l = glm::length(v);
      if (l > 14) continue;
      const double s = v.y * M.n.x - v.x * M.n.y;
      m = std::max(m, 1 - smoothstep(M.half + 3.6, M.half + 6.4, l));
      out = std::min(out, std::max(-ONTO - 0.2 - glm::dot(v, M.n), std::fabs(s) - M.half - 5));
      if (l < near && open <= 0) { near = l; h.along = s; }
    }
    const double u = std::max(0.0, MOUTH - std::max(0.0, h.road));
    if (open <= 0) h.d -= (MOUTH - std::sqrt(MOUTH * MOUTH - u * u)) * m;
    h.d = std::max(h.d, 0.5 - h.road - 9 * m);
    if (h.road < 0.1) h.d = std::max(h.d, out);
  }
  return h;
}

std::vector<std::pair<int64_t, int64_t>> VillagePaving::blocks() const {
  std::vector<std::pair<int64_t, int64_t>> l;
  for (const auto& kv : near_) l.push_back({kv.first >> 32, int64_t(int32_t(kv.first & 0xffffffff))});
  if (squareR_ > 0)
    for (int64_t x = bin(square_.x - squareR_ - 2); x <= bin(square_.x + squareR_ + 2); x++) for (int64_t z = bin(square_.y - squareR_ - 2); z <= bin(square_.y + squareR_ + 2); z++) l.push_back({x, z});
  std::sort(l.begin(), l.end());
  l.erase(std::unique(l.begin(), l.end()), l.end());
  return l;
}

double VillagePaving::over(double x, double z) const {
  if (lips_.empty()) return 0;
  const double fx = x / FINE, fz = z / FINE, i = std::floor(fx), j = std::floor(fz), u = fx - i, v = fz - j;
  auto at = [&](double a, double b) { const auto it = lips_.find(key(int64_t(a), int64_t(b))); return it == lips_.end() ? 0.0 : double(it->second); };
  return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
}

double VillagePaving::lip(double x, double z, const Hit& h) const {
  if (h.d < -0.3 || h.d > OUT) return 0;
  double k = (0.045 + 0.13 * wave(x * 0.37 + 11, z * 0.37) + 0.05 * wave(x * 1.3, z * 1.3 + 8)) * smoothstep(0.0, 1.4, h.road) * smoothstep(0.04, 0.40, h.stone);
  for (const dvec2& d : doors_) if (std::fabs(d.x - x) < 3 && std::fabs(d.y - z) < 3) k *= smoothstep(1.3, 2.8, std::hypot(d.x - x, d.y - z));
  return k * smoothstep(-0.22, 0.26, h.d) * (1 - smoothstep(0.24, OUT - 0.05, h.d));
}

void VillagePaving::build(gfx::Device& dev, const platform::Platform& plat, const AssetPaths& paths, World& world, const At& roadTop) {
  if (ways_.empty()) return;
  Material m;
  m.name = "village_paving";
  m.metallic = 0; m.shading = 13; m.alpha = Material::Alpha::Blend; m.doubleSided = false;
  for (int k = 0; k < 2; k++) {
    std::vector<uint8_t> file, px;
    gfx::TextureDesc td;
    if (!plat.readFile(paths.publicRoot + (k ? "/textures/ground/setts_n.webp" : "/textures/ground/setts.webp"), file) || !decodeImageRGBA(file, td.width, td.height, px)) {
      SL_WARN("village paving: public/textures/ground/setts%s.webp missing (tools/ground/make_setts.py)", k ? "_n" : "");
      continue;
    }
    td.format = k ? gfx::TexFormat::RGBA8 : gfx::TexFormat::SRGBA8; td.pack = !k;
    td.anisotropy = float(dev.info().maxAnisotropy);
    (k ? m.mrTex : m.baseTex) = dev.createTexture(td, px.data());
  }
  // the ground's own corners every 2 m, its normal and data there as Terrain::build has them: the lip is lit and coloured as
  // the snow it runs out into
  struct Corner { vec3 n; float groomed; vec2 dir; };
  std::unordered_map<int64_t, Corner> corners;
  auto corner = [&](int64_t i, int64_t j) -> const Corner& {
    auto [it, fresh] = corners.try_emplace(key(i, j));
    if (fresh) {
      const double x = double(i) * 2, z = double(j) * 2;
      Corner& k = it->second;
      k.n = glm::normalize(vec3(float(world.meshHeight(x - 2, z) - world.meshHeight(x + 2, z)), 4.f, float(world.meshHeight(x, z - 2) - world.meshHeight(x, z + 2))));
      k.groomed = 0; k.dir = vec2(0);
      const CorridorHit c = world.corridorAt(x, z);
      if (c.any && c.groomed) {
        k.groomed = float(1 - std::min(1.0, std::max(0.0, (c.d + 3) / 6)));
        k.dir = vec2(float(c.dx), float(c.dz)) * float(4 + std::max(-100.0, std::min(100.0, c.lat)) / 50);
      }
      const double pad = world.padInfluence(x, z);
      if (pad > 0.02 && pad > k.groomed) { k.groomed = float(std::min(1.0, pad * 1.5)); if (k.dir == vec2(0)) k.dir = vec2(1, 0); }
    }
    return it->second;
  };
  struct Under { vec3 n; float groomed; vec2 dir; };
  auto under = [&](double x, double z) {
    const double fx = x / 2, fz = z / 2, tx = fx - std::floor(fx), tz = fz - std::floor(fz);
    const int64_t i = int64_t(std::floor(fx)), j = int64_t(std::floor(fz));
    const bool first = tx + tz <= 1;
    const Corner B = corner(i + 1, j), C = corner(i, j + 1), A = first ? corner(i, j) : corner(i + 1, j + 1);
    const float wb = float(first ? tx : 1 - tz), wc = float(first ? tz : 1 - tx), wa = 1 - wb - wc;
    return Under{glm::normalize(A.n * wa + B.n * wb + C.n * wc), A.groomed * wa + B.groomed * wb + C.groomed * wc, A.dir * wa + B.dir * wb + C.dir * wc};
  };
  std::unordered_map<int64_t, Hit> hits;
  auto hit = [&](int64_t i, int64_t j) -> const Hit& {
    auto [it, fresh] = hits.try_emplace(key(i, j));
    if (fresh) it->second = field(double(i) * FINE, double(j) * FINE);
    return it->second;
  };
  // a point of the surface: height over the sea without the lip, the lip, the normal with it
  struct Point { double y, up; vec3 n; Under u; };
  std::unordered_map<int64_t, Point> points;
  auto point = [&](int64_t i, int64_t j) -> const Point& {
    auto [it, fresh] = points.try_emplace(key(i, j));
    if (!fresh) return it->second;
    const double x = double(i) * FINE, z = double(j) * FINE;
    const Hit h = hit(i, j);
    Point& p = it->second;
    const double top = h.road < 2.2 || h.along > 500 ? roadTop(x, z) : std::nan(""), g = world.meshHeight(x, z);
    p.y = std::isnan(top) ? g : std::max(g, top - 0.008);
    p.up = lip(x, z, h);
    if (p.up > 0.01) lips_[key(i, j)] = float(p.up);
    p.u = under(x, z);
    p.n = p.u.n;
    if (h.d > -0.6 && h.d < OUT + 0.3) {
      const double e = 0.12;
      auto L = [&](double a, double b) { return lip(a, b, field(a, b)); };
      const double sx = (L(x + e, z) - L(x - e, z)) / (2 * e), sz = (L(x, z + e) - L(x, z - e)) / (2 * e);
      p.n = glm::normalize(vec3(p.n.x / p.n.y - float(sx), 1.f, p.n.z / p.n.y - float(sz)));
    }
    return p;
  };
  if (const char* e = std::getenv("SKI_LEGACY_MOUTH")) {   // (debug: x0,z0,x1,z1: the paving along that line)
    double q[4] = {};
    std::sscanf(e, "%lf,%lf,%lf,%lf", q, q + 1, q + 2, q + 3);
    for (const Mouth& M : mouths_) if (glm::length(M.at - dvec2(q[0], q[1])) < 12) SL_INFO("paving: a mouth at (%.2f, %.2f), out (%.2f, %.2f), half %.2f", M.at.x, M.at.y, M.n.x, M.n.y, M.half);
    for (int k = 0; k <= 24; k++) {
      const int64_t i = int64_t(std::lround((q[0] + (q[2] - q[0]) * k / 24) / FINE)), j = int64_t(std::lround((q[1] + (q[3] - q[1]) * k / 24) / FINE));
      const Hit h = hit(i, j); const Point p = point(i, j); const double x = double(i) * FINE, z = double(j) * FINE, top = roadTop(x, z), g = world.meshHeight(x, z);
      SL_INFO("paving (%.2f, %.2f): d %.2f road %.2f stone %.2f along %.1f | over the ground %.3f, asphalt %.3f, lip %.3f, corner %.2f", x, z, h.d, h.road, h.stone, h.along, p.y - g, top - g, p.up, rounding ? rounding(x, z) : -1.0);
    }
  }
  struct Ground { vec3 p, n; vec4 data; float macro; };                      // (terrain.cpp's vertices)
  static_assert(sizeof(Vert) == 44 && sizeof(Ground) == 44);
  struct Part {
    dvec3 at{0};
    std::vector<Vert> v; std::vector<Ground> g;
    std::vector<uint32_t> idx, gidx;
    std::unordered_map<int64_t, uint32_t> has, ghas;
  };
  std::map<std::pair<int64_t, int64_t>, Part> parts;
  auto vert = [&](Part& P, int64_t i, int64_t j) {
    auto [it, fresh] = P.has.try_emplace(key(i, j), uint32_t(P.v.size()));
    if (!fresh) return it->second;
    const Hit h = hit(i, j);
    const Point p = point(i, j);
    // (over a rounded corner's sheet too, which runs out with snow on it a good metre beside the asphalt: road_surface.cpp)
    const double over = rounding && h.road < 1.9 ? 0.065 * smoothstep(0.0, 0.08, rounding(double(i) * FINE, double(j) * FINE)) * (1 - smoothstep(1.2, 1.9, h.road)) : 0;
    // (on the road a little higher: the road is drawn in long straight pieces)
    P.v.push_back({vec3(dvec3(double(i) * FINE, p.y + over + 0.024 + p.up + 0.022 * (1 - smoothstep(-0.5, 0.2, h.road)), double(j) * FINE) - P.at), p.n, vec2(float(-h.d), float(h.half)),
                   vec3(float(h.stone), float(clamp(h.road, -4.0, 9.0)), float(h.along))});
    return it->second;
  };
  auto gvert = [&](Part& P, int64_t i, int64_t j) {
    auto [it, fresh] = P.ghas.try_emplace(key(i, j), uint32_t(P.g.size()));
    if (!fresh) return it->second;
    const Hit h = hit(i, j);
    const Point p = point(i, j);
    // (at both its edges it dives under the ground)
    const double y = p.y + p.up + 0.012 - 0.05 * (1 - smoothstep(0.004, 0.018, p.up)) - (h.road < 0.6 ? 0.05 : 0.0);
    P.g.push_back({vec3(dvec3(double(i) * FINE, y, double(j) * FINE) - P.at), p.n, vec4(0.f, p.u.groomed, p.u.dir.x, p.u.dir.y), 0.f});
    return it->second;
  };
  // the squares of half a metre: in quarters along the edge, where the lip needs them
  enum : int { None, Whole, Quarters };
  constexpr double SKIRT = 0.45;                 // (the paving's own rim, hidden in the lip)
  std::unordered_map<int64_t, int> kinds;
  auto kindOf = [&](int64_t i, int64_t j) {      // (in half metres)
    auto [it, fresh] = kinds.try_emplace(key(i, j), int(None));
    if (!fresh) return it->second;
    double lo = 1e9, hi = -1e9, rd = -1e9;
    for (int a = 0; a <= 2; a += 2) for (int b = 0; b <= 2; b += 2) { const Hit& h = hit(i * 2 + a, j * 2 + b); lo = std::min(lo, h.d); hi = std::max(hi, h.d); rd = std::max(rd, h.road); }
    return it->second = lo > OUT || rd < -ONTO ? int(None) : hi < -0.45 ? int(Whole) : int(Quarters);
  };
  {   // (what the road's edge or a house cut off from the rest, a few stones by themselves: not laid)
    std::unordered_map<int64_t, char> seen;
    const int64_t M = int64_t(BIN / (FINE * 2));
    size_t dropped = 0;
    for (const auto& bl : blocks()) for (int64_t i = bl.first * M; i < (bl.first + 1) * M; i++) for (int64_t j = bl.second * M; j < (bl.second + 1) * M; j++) {
      auto in = [&](int64_t a, int64_t b) { return kindOf(a, b) != None && hit(a * 2 + 1, b * 2 + 1).d < 0; };
      if (seen.count(key(i, j)) || !in(i, j)) continue;
      std::vector<std::pair<int64_t, int64_t>> all{{i, j}};
      seen[key(i, j)] = 1;
      for (size_t at = 0; at < all.size(); at++)
        for (const auto& s : {std::pair<int, int>{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
          const int64_t a = all[at].first + s.first, b = all[at].second + s.second;
          if (seen.count(key(a, b)) || !in(a, b)) continue;
          seen[key(a, b)] = 1; all.push_back({a, b});
        }
      if (all.size() > 60) continue;             // (15 m2)
      dropped++;
      for (const auto& c : all) kinds[key(c.first, c.second)] = None;
      for (const auto& c : all) for (int a = -3; a <= 3; a++) for (int b = -3; b <= 3; b++) if (!in(c.first + a, c.second + b)) kinds[key(c.first + a, c.second + b)] = None;
    }
    if (dropped) SL_INFO("village paving: %zu scraps left out", dropped);
  }
  const int64_t N = int64_t(BIN / (FINE * 2)), PART = 5;   // (cells of 40 m)
  auto down = [](int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
  for (const auto& bl : blocks()) {
    Part& P = parts[{down(bl.first, PART), down(bl.second, PART)}];
    if (P.idx.empty() && P.gidx.empty()) { const double cx = double(bl.first) * BIN, cz = double(bl.second) * BIN; P.at = dvec3(cx, world.meshHeight(cx, cz), cz); P.v.clear(); P.g.clear(); P.has.clear(); P.ghas.clear(); }
    for (int64_t i = bl.first * N; i < (bl.first + 1) * N; i++) for (int64_t j = bl.second * N; j < (bl.second + 1) * N; j++) {
      const int kd = kindOf(i, j);
      if (kd == None) continue;
      const int64_t a = i * 2, b = j * 2;
      auto tri = [&](int64_t x0, int64_t z0, int64_t x1, int64_t z1, int64_t x2, int64_t z2) { for (uint32_t q : {vert(P, x0, z0), vert(P, x1, z1), vert(P, x2, z2)}) P.idx.push_back(q); };
      if (kd == Quarters) {
        for (int u = 0; u < 2; u++) for (int v = 0; v < 2; v++) {
          const int64_t x = a + u, z = b + v;
          if (std::min({hit(x, z).d, hit(x + 1, z).d, hit(x, z + 1).d, hit(x + 1, z + 1).d}) < SKIRT) { tri(x, z, x, z + 1, x + 1, z); tri(x + 1, z, x, z + 1, x + 1, z + 1); }
          if (std::max({point(x, z).up, point(x + 1, z).up, point(x, z + 1).up, point(x + 1, z + 1).up}) < 0.004) continue;
          for (uint32_t q : {gvert(P, x, z), gvert(P, x, z + 1), gvert(P, x + 1, z), gvert(P, x + 1, z), gvert(P, x, z + 1), gvert(P, x + 1, z + 1)}) P.gidx.push_back(q);
        }
        continue;
      }
      const bool w = kindOf(i - 1, j) == Quarters, e = kindOf(i + 1, j) == Quarters, n = kindOf(i, j - 1) == Quarters, s = kindOf(i, j + 1) == Quarters;
      if (!w && !e && !n && !s) { tri(a, b, a, b + 2, a + 2, b); tri(a + 2, b, a, b + 2, a + 2, b + 2); continue; }
      // (beside quarters it takes their corners: no gap between the two)
      std::vector<std::pair<int64_t, int64_t>> rim{{a, b}};
      if (w) rim.push_back({a, b + 1});
      rim.push_back({a, b + 2});
      if (s) rim.push_back({a + 1, b + 2});
      rim.push_back({a + 2, b + 2});
      if (e) rim.push_back({a + 2, b + 1});
      rim.push_back({a + 2, b});
      if (n) rim.push_back({a + 1, b});
      for (size_t q = 0; q < rim.size(); q++) { const auto &p0 = rim[q], &p1 = rim[(q + 1) % rim.size()]; tri(a + 1, b + 1, p0.first, p0.second, p1.first, p1.second); }
    }
  }
  size_t tris = 0, lipTris = 0;
  for (auto& kv : parts) {
    Part& P = kv.second;
    if (P.idx.empty()) continue;
    tris += P.idx.size() / 3; lipTris += P.gidx.size() / 3;
    Cell c;
    c.at = P.at;
    if (!P.gidx.empty()) {
      static_assert(sizeof(Ground) == 44);
      const PackedVerts pv = packGround(&P.g[0].p.x, P.g.size(), int(sizeof(Ground) / sizeof(float)));
      const gfx::Buffer vb = dev.createBuffer(gfx::BufferUsage::Vertex, pv.data.data(), pv.data.size()), ib = dev.createIndices(P.gidx.data(), P.gidx.size());
      c.lip = dev.createVertexInput(pv.layout, {vb}, ib);
      c.lipCount = uint32_t(P.gidx.size());
    }
    addCell(dev, m, std::move(c), P.v, P.idx);
  }
  addYards(dev, m, world, roadTop);
  SL_INFO("village paving: %zu cells, %zu triangles, %zu of the lip", cells_.size(), tris, lipTris);
}

void VillagePaving::addCell(gfx::Device& dev, const Material& m, Cell c, const std::vector<Vert>& v, const std::vector<uint32_t>& idx) {
  auto model = std::make_shared<Model>();
  model->name = "village_paving";
  Primitive p;
  for (const Vert& q : v) { p.bmin = glm::min(p.bmin, q.p); p.bmax = glm::max(p.bmax, q.p); }
  c.lo = c.at + dvec3(p.bmin) - 0.8; c.hi = c.at + dvec3(p.bmax) + 0.8;
  model->bmin = p.bmin; model->bmax = p.bmax;
  p.stride = sizeof(Vert); p.hasColor = true; p.material = 0;
  p.vbo = dev.createBuffer(gfx::BufferUsage::Vertex, v.data(), v.size() * sizeof(Vert));
  p.ibo = dev.createIndices(idx.data(), idx.size());
  p.lods.push_back({0, uint32_t(idx.size())});
  p.input = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, p.stride}, {1, 0, 3, gfx::AttribType::Float, false, 12, p.stride},
                                   {2, 0, 2, gfx::AttribType::Float, false, 24, p.stride}, {7, 0, 3, gfx::AttribType::Float, false, 32, p.stride}}, {p.vbo}, p.ibo);
  model->materials.push_back(m);
  Mesh mesh;
  mesh.primitives.push_back(std::move(p));
  model->meshes.push_back(std::move(mesh));
  Node nd;
  nd.name = model->name; nd.mesh = 0;
  model->nodes.push_back(nd);
  model->roots.push_back(0);
  c.model = std::move(model);
  cells_.push_back(std::move(c));
}

// The forecourts of the halls along the Dorfstrasse: a sheet over each that draws only what the plough left on it, and the
// asphalt that carries it on into the road over the road's snowy edge and line (shaders.h: vUV.y YARD; vColor the metres to
// the road, across the yard, towards the road; FORE: all of it asphalt). The Autohaus car park the same way, but all of it is drawn anew: the drive
// between its bays, the bays a car has left lately, its lines and the snow over the rest (vUV.y LOT plus where the bays begin)
void VillagePaving::addYards(gfx::Device& dev, const Material& m, World& world, const At& roadTop) {
  constexpr double E = 0.5;
  constexpr float YARD = 100, FORE = 120, LOT = 200;
  auto sheet = [&](const dvec2& o, const dvec2& side, const dvec2& dir, double w, double z0, double z1, const std::function<Vert(double, double, const dvec2&, double)>& at) {
    Cell c;
    c.at = dvec3(o.x, world.meshHeight(o.x, o.y), o.y);
    const int nx = int(std::ceil(2 * w / E)), nz = int(std::ceil((z1 - z0) / E));
    std::vector<Vert> v;
    std::vector<uint32_t> idx;
    for (int j = 0; j <= nz; j++) for (int i = 0; i <= nx; i++) {
      const double lx = -w + 2 * w * i / nx, lz = z0 + (z1 - z0) * j / nz;
      const dvec2 q = o + side * lx + dir * lz;
      Vert p = at(lx, lz, q, edge(q.x, q.y));
      p.p.x = float(q.x - c.at.x); p.p.y -= float(c.at.y); p.p.z = float(q.y - c.at.z);
      v.push_back(p);
    }
    const bool up = side.x * dir.y - side.y * dir.x > 0;   // (its front up)
    for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) {
      const uint32_t a = uint32_t(j * (nx + 1) + i), b = a + 1, d = a + uint32_t(nx) + 1, e = d + 1;
      if (std::max({v[a].uv.x, v[b].uv.x, v[d].uv.x, v[e].uv.x}) < -0.6f) continue;
      for (uint32_t k : up ? std::array<uint32_t, 6>{a, d, b, b, d, e} : std::array<uint32_t, 6>{a, b, d, b, e, d}) idx.push_back(k);
    }
    for (int j = 0; j <= nz; j++) for (int i = 0; i <= nx; i++) {
      auto p = [&](int a, int b) { return v[size_t(std::clamp(b, 0, nz) * (nx + 1) + std::clamp(a, 0, nx))].p; };
      const vec3 n = glm::cross(p(i, j + 1) - p(i, j - 1), p(i + 1, j) - p(i - 1, j));
      v[size_t(j * (nx + 1) + i)].n = glm::normalize(n.y < 0 ? -n : n);
    }
    addCell(dev, m, std::move(c), v, idx);
  };
  auto height = [&](const dvec2& q, double g, double rd) {
    const double top = rd < 1.0 ? roadTop(q.x, q.y) : std::nan("");
    return float((std::isnan(top) ? g : std::max(g, top - 0.008)) + 0.026 + 0.02 * (1 - smoothstep(-0.5, 0.2, rd)));
  };
  // (Jan 1 2027, the user: "hard-edged snow patches, for example in front of the garage at night") the Werkstatt's forecourt
  // was the exported slab: one grey plane with straight sides, the snow under it coming up through it in a white tongue.
  // Asphalt like the road's now, on the ground as it lies there and up its ramp to the door, opening towards the road in a
  // quarter circle each side; the snow lies in over its sides
  for (const auto& y : world.village().yards()) if (!y.m->plot && y.shop) {
    const double z0 = 5.46, w = y.hw - 1.0;
    sheet(y.m->to, y.side, y.dir, w + MOUTH, z0, y.z1 + ONTO + 0.3, [&](double lx, double lz, const dvec2& q, double rd) {
      const double g = world.village().yardFloor(q.x, q.y, world.meshHeight(q.x, q.y));
      const double u = std::max(0.0, MOUTH - std::max(0.0, rd)), wide = w + MOUTH - std::sqrt(MOUTH * MOUTH - u * u);
      const double in = std::min(wide - std::fabs(lx) - (0.45 + 0.6 * drifted(q.x, q.y)) * smoothstep(0.0, 3.5, rd) * smoothstep(0.0, 3.0, lz - z0), lz - z0 + 1.5);   // (faded out by the foot of the ploughed ridge, or that had a line drawn along it)
      return Vert{vec3(0, height(q, g, rd), 0), vec3(0, 1, 0), vec2(float(in), FORE), vec3(float(clamp(rd, -4.0, 30.0)), float(lx), float(lz - z0))};
    });
  }
  for (const auto& y : world.village().yards()) if (!y.m->plot && !y.shop) {
    const double z0 = y.hall + 0.2, w = y.hw;
    sheet(y.m->to, y.side, y.dir, w, z0, y.z1 + ONTO + 0.3, [&](double lx, double lz, const dvec2& q, double rd) {
      const double g = world.village().yardFloor(q.x, q.y, world.meshHeight(q.x, q.y));
      return Vert{vec3(0, height(q, g, rd), 0), vec3(0, 1, 0), vec2(float(std::min(w - std::fabs(lx) - drifted(q.x, q.y) * smoothstep(-1.0, 3.5, rd) * smoothstep(1.0, 5.0, lz - z0), lz - z0 + 1.5)), YARD), vec3(float(clamp(rd, -4.0, 30.0)), float(lx), float(lz))};
    });
  }
  const nlohmann::json* data = world.village().data();
  if (data && data->contains("rentalPark")) {
    const nlohmann::json& P = (*data)["rentalPark"];
    const double hw = P["hw"], hd = P["hd"], mouth = P.value("mouthW", 8.0) / 2;
    const dvec2 dir(P["ux"].get<double>(), P["uz"].get<double>()), side(P["vx"].get<double>(), P["vz"].get<double>());
    sheet(dvec2(P["x"].get<double>(), P["z"].get<double>()), side, dir, hd, -hw, hw + 9, [&](double lx, double lz, const dvec2& q, double rd) {
      // (its mouth opens towards the road in a quarter circle each side)
      const double u = std::max(0.0, MOUTH - std::max(0.0, rd)), in = std::min(hd - std::fabs(lx), std::min(lz + hw, hw - lz));
      const double out = std::min(mouth + MOUTH - std::sqrt(MOUTH * MOUTH - u * u) - std::fabs(lx), lz + hw);
      const double g = std::max(world.height(q.x, q.y), world.meshHeight(q.x, q.y)) + 0.058;   // (over its asphalt and its painted lines: Village::addRentalPark)
      return Vert{vec3(0, height(q, g, rd), 0), vec3(0, 1, 0), vec2(float(std::max(in - 0.7 * drifted(q.x, q.y) * smoothstep(1.0, 4.0, rd), out)), LOT + float(hd - 5.75)), vec3(float(clamp(rd, -4.0, 30.0)), float(lx), float(lz + hw - 0.3))};
    });
  }
}

std::vector<std::vector<dvec2>> VillagePaving::outline(double out) const {
  // marching squares over half metres
  const double E = 0.5;
  std::unordered_map<int64_t, double> val;
  auto f = [&](int64_t i, int64_t j) { auto [it, fresh] = val.try_emplace(key(i, j)); if (fresh) it->second = field(double(i) * E, double(j) * E).d - out; return it->second; };
  std::unordered_map<int64_t, std::pair<int64_t, dvec2>> next;   // (from an edge of the grid: the edge after it, where this one is cut)
  std::unordered_set<int64_t> into;
  std::vector<int64_t> starts;
  // (an edge's name: its corner in half steps)
  auto edge = [&](int64_t i, int64_t j, int side) { return side == 0 ? key(i * 2 + 1, j * 2) : side == 1 ? key(i * 2 + 2, j * 2 + 1) : side == 2 ? key(i * 2 + 1, j * 2 + 2) : key(i * 2, j * 2 + 1); };
  for (const auto& bl : blocks()) {
    const int64_t bx = bl.first * int64_t(BIN / E), bz = bl.second * int64_t(BIN / E);
    for (int64_t i = bx; i < bx + int64_t(BIN / E); i++) for (int64_t j = bz; j < bz + int64_t(BIN / E); j++) {
      const double c[4] = {f(i, j), f(i + 1, j), f(i + 1, j + 1), f(i, j + 1)};
      const dvec2 q[4] = {{double(i), double(j)}, {double(i + 1), double(j)}, {double(i + 1), double(j + 1)}, {double(i), double(j + 1)}};
      int from[2], to[2], nf = 0, nt = 0;
      for (int s = 0; s < 4; s++) {
        const bool a = c[s] < 0, b = c[(s + 1) % 4] < 0;
        if (a && !b && nf < 2) from[nf++] = s;
        if (!a && b && nt < 2) to[nt++] = s;
      }
      for (int k = 0; k < std::min(nf, nt); k++) {
        // (two pieces in one square: each round its own corner)
        const int s = from[k], t = nf == 2 ? (from[k] + 3) % 4 : to[k];
        const double u = c[s] / (c[s] - c[(s + 1) % 4]);
        next[edge(i, j, s)] = {edge(i, j, t), (q[s] + (q[(s + 1) % 4] - q[s]) * u) * E};
        starts.push_back(edge(i, j, s));
        into.insert(edge(i, j, t));
      }
    }
  }
  std::vector<std::vector<dvec2>> lines;
  std::unordered_set<int64_t> done;
  std::sort(starts.begin(), starts.end());
  std::stable_partition(starts.begin(), starts.end(), [&](int64_t s) { return !into.count(s); });   // (open lines from their beginning)
  for (int64_t s : starts) {
    if (done.count(s)) continue;
    std::vector<dvec2> l;
    for (int64_t at = s; next.count(at) && done.insert(at).second; at = next[at].first) l.push_back(next[at].second);
    if (l.size() < 8) continue;
    for (int pass = 0; pass < 3; pass++) { std::vector<dvec2> n = l; for (size_t i = 1; i + 1 < l.size(); i++) n[i] = (l[i - 1] + l[i] * 2.0 + l[i + 1]) * 0.25; l.swap(n); }
    lines.push_back(std::move(l));
  }
  return lines;
}

void VillagePaving::submit(Renderer& r, const dvec3& cam) const {
  const int was = r.blendLayer;
  r.blendLayer = -1;   // (under everything else that is see-through: the people's shades, the car parks)
  for (const Cell& c : cells_) {
    const double far = glm::length(glm::clamp(cam, c.lo, c.hi) - cam);
    if (far > 700 || !r.visible(c.lo, c.hi)) continue;
    r.submitModel(*c.model, c.at, mat4(1), nullptr, false);
    if (c.lipCount && far < 180) r.submitTerrain(c.lip, c.lipCount, c.at, false, true, c.lo, c.hi);
  }
  r.blendLayer = was;
}
} // namespace sl
