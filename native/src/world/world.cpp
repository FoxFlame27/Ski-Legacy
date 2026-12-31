#include "world/world.h"
#include "core/assets_path.h"
#include "core/log.h"
#include "platform/platform.h"
#include "world/gondola_station.h"
#include "world/village_ends.h"

#include <nlohmann/json.hpp>
#include <stb_image.h>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace sl {

static inline int64_t cellKey(int64_t cx, int64_t cz) { return (cx << 32) ^ (cz & 0xffffffffLL); }
static inline int fl(double v) { return int(std::floor(v)); }

static const double MAIN_SUMMIT_X = 0, MAIN_SUMMIT_Z = -2350;
static const double CROWN_X = 10, CROWN_Z = -2120;   // world.js CROWN_CLEAR
static const double Q_CUT = 4.6;
static const double RANGE_NEAR = 8192, RANGE_FAR = 16384;   // the massifs' two grids: +- metres (rangeHeight)

static inline double valleyCenter(double z) {
  return (280 * std::sin(z / 2600) + 120 * std::sin(z / 900)) * smoothstep(0, 1500, z);
}
static inline double descent(double z) {
  double t = z - 200;
  return t > 0 ? -0.17 * t * smoothstep(0, 450, t) : 0;
}
// noise octaves a band-limited sample can represent (spacing > 0: a coarse LOD mesh drops finer octaves)
static inline double oct(double lambda, double full, double spacing) {
  return spacing > 0 ? std::min(full, std::max(0.0, std::log2(lambda / (4 * spacing)) + 1)) : full;
}
static inline double smax(double a, double b, double k) {
  if (k <= 0) return std::max(a, b);
  double d = std::fabs(a - b);
  return std::max(a, b) + (d < k ? (k - d) * (k - d) / (4 * k) : 0);
}
static inline double smin(double a, double b, double k) {
  double d = std::fabs(a - b);
  return std::min(a, b) - (d < k ? (k - d) * (k - d) / (4 * k) : 0);
}

// ====================================================================== Wolkenspitze (wolkenspitze.js)
namespace ws {
const double SUMMIT_X = 4120, SUMMIT_Z = -3260, SUMMIT_H = 2520;
const double FOOT = 300;
const double BX = 3450, BZ = -3450, BA = 2150, BB = 1800, BROT = -0.25, BH = 1420;
const double PX = 3500, PZ = -3800, PA = 900, PB = 560, PROT = -0.75, HLIP = 1360, HBACK = 1680;
const double T_FLOOR = 70, T_WALL = 1.25, T_REACH = 760, TCELL = 256;
const double BOX[4] = {BX - 4300, BZ - 4300, BX + 4300, BZ + 4300};
static double BC() { static const double v = std::cos(BROT); return v; }
static double BS() { static const double v = std::sin(BROT); return v; }
static double PC() { static const double v = std::cos(PROT); return v; }
static double PS() { static const double v = std::sin(PROT); return v; }
static double glacierSurface(double x, double z) {
  double u = (x - PX) * PC() + (z - PZ) * PS(), v = -(x - PX) * PS() + (z - PZ) * PC();
  double t = clamp((u + PA) / (2 * PA), -0.15, 1.15);
  return lerp(HLIP, HBACK, t) + std::fabs(v) * 0.08;
}
struct Keep { double ax, az, bx, bz, r0, r1; };
static const Keep KEEP[2] = {{10, -2240, 0, 60, 1185, 1450}, {2406, -590, 30, 34, 1000, 1250}};
static double protect(double x, double z) {
  double k = 1;
  for (const auto& s : KEEP) {
    double ex = s.bx - s.ax, ez = s.bz - s.az, l2 = ex * ex + ez * ez;
    double t = clamp(((x - s.ax) * ex + (z - s.az) * ez) / l2, 0, 1);
    double d = std::hypot(s.ax + ex * t - x, s.az + ez * t - z);
    k = std::min(k, smoothstep(s.r0, s.r1, d));
  }
  return k;
}
} // namespace ws

struct World::Trough {
  struct Seg { double ax, az, ay, bx, bz, by, l, s0; };
  std::vector<Seg> segs;
  std::unordered_map<int64_t, std::vector<int>> grid;
  bool at(double x, double z, double& d, double& s, double& y) const {
    auto it = grid.find(int64_t(std::floor(x / ws::TCELL)) * 4096 + int64_t(std::floor(z / ws::TCELL)));
    if (it == grid.end()) return false;
    double best = std::numeric_limits<double>::infinity(), bs = 0, by = 0;
    for (int i : it->second) {
      const Seg& g = segs[i];
      double ex = g.bx - g.ax, ez = g.bz - g.az;
      double t = clamp(((x - g.ax) * ex + (z - g.az) * ez) / (g.l * g.l), 0, 1);
      double dd = std::hypot(g.ax + ex * t - x, g.az + ez * t - z);
      if (dd < best) { best = dd; bs = g.s0 + t * g.l; by = g.ay + (g.by - g.ay) * t; }
    }
    d = best; s = bs; y = by;
    return true;
  }
};

double World::wolkenspitzeHeight(double x, double z, double h0, double spacing) const {
  using namespace ws;
  // wolkenspitze(x, z, spacing)
  if (x < BOX[0] || z < BOX[1] || x > BOX[2] || z > BOX[3]) return h0;
  double u = (x - BX) * BC() + (z - BZ) * BS(), v = -(x - BX) * BS() + (z - BZ) * BC();
  double q = (u * u) / (BA * BA) + (v * v) / (BB * BB);
  if (q > 4.4) return h0;
  double keep = protect(x, z);
  if (keep <= 0) return h0;
  static const Simplex WN(4417), WN2(4423);
  q *= 1 + 0.2 * WN.noise(x * 0.0006 + 1.1, z * 0.0006 - 4.4) + 0.07 * WN.noise(x * 0.0019 - 3.3, z * 0.0019 + 0.6);
  if (q > 3.2) return h0;
  double dome = std::exp(-q * 1.15);
  double wx = x + WN2.fbm(x * 0.0007, z * 0.0007, 3) * 380, wz = z + WN2.fbm(x * 0.0007 + 31.7, z * 0.0007 - 12.3, 3) * 380;
  double rid = WN.ridged(wx * 0.00055 + 5.3, wz * 0.00055 - 3.7, std::max(1.0, oct(1800, 4, spacing)), 2.0, 0.4, 4);
  double M = std::pow(rid, 1.4);
  double h = FOOT + dome * (BH - FOOT - 380 + M * 1050) + (1 - dome) * M * 160;
  {
    double hx = x - SUMMIT_X, hz = z - SUMMIT_Z, r = std::hypot(hx, hz);
    if (r < 1700) {
      double ex = hx + WN.noise(x * 0.002, z * 0.002) * 60, ez = hz + WN.noise(x * 0.002 + 9.1, z * 0.002 - 3.3) * 60;
      double fd = std::max(std::max(-ex * 0.105 + ez * 0.995, -ex * 0.995 - ez * 0.105 * 1.1),
                           std::max(ex * 0.105 - ez * 0.995, ex * 0.995 * 0.92 + ez * 0.105));
      double hd = std::max(0.0, fd);
      double rough = WN2.ridged(x * 0.006 + 2.2, z * 0.006 - 7.7, std::max(1.0, oct(170, 3, spacing)), 2.0, 0.5, 3);
      double horn = SUMMIT_H - hd * (1.45 - 0.5 * smoothstep(0, 1100, hd)) - (rough - 0.4) * 60 * smoothstep(40, 300, hd);
      horn -= smoothstep(700, 1650, r) * 900;
      h = smax(h, horn, 90);
    }
  }
  double glacier = 0;
  double pu = (x - PX) * PC() + (z - PZ) * PS(), pv = -(x - PX) * PS() + (z - PZ) * PC();
  double pr = std::hypot(pu, pv);
  if (pr == 0) pr = 1;
  double pd = std::hypot(pu / PA, pv / PB);
  pd *= 1 + 0.08 * WN.noise(pu / pr * 1.8 + 5.5, pv / pr * 1.8 - 1.1) + 0.04 * WN.noise(x * 0.003, z * 0.003);
  double surf = glacierSurface(x, z) + WN2.fbm(x * 0.0019 + 3.3, z * 0.0019 - 1.9, std::max(1.0, oct(520, 3, spacing))) * 12;
  if (pd < 1.9) {
    double lip = smoothstep(0.55, 0.92, -pu / pr);
    double crest = surf + smoothstep(0.84, 1.12, pd) * (150 + M * 420);
    double ring = (1 - smoothstep(1.35, 1.85, pd)) * (1 - lip);
    h = std::max(h, lerp(h, crest, ring));
    double inside = 1 - smoothstep(0.84, 1.0, pd);
    h = lerp(h, surf, inside);
    if (lip > 0 && pd > 0.95) {
      double beyond = std::max(0.0, (pd - 1) * std::hypot(PA * pu / pr, PB * pv / pr));
      h = lerp(h, std::min(h, surf - beyond * 1.7), lip * (1 - smoothstep(1.45, 1.9, pd)));
    }
    glacier = inside;
  }
  if (trough_) {
    double td, ts, ty;
    if (trough_->at(x, z, td, ts, ty) && td < T_REACH) {
      double floor = ty + WN2.noise(ts * 0.004 + 2.2, 1.7) * 6 * smoothstep(20, 70, td);
      double out = std::max(0.0, td - T_FLOOR);
      double wall = floor + out * T_WALL * (1 + 0.25 * WN.noise(x * 0.004, z * 0.004)) + out * out * 0.0004;
      double k = 1 - smoothstep(T_REACH - 220, T_REACH, td);
      h = lerp(h, -smax(-h, -wall, 40), k);
      if (td < T_FLOOR + 30) h = lerp(h, floor + out * T_WALL, 1 - smoothstep(T_FLOOR - 10, T_FLOOR + 30, td));
    }
  }
  double upper = smoothstep(0.15, 0.7, dome);
  h += WN2.fbm(x * 0.0035 + 2.1, z * 0.0035 - 9.4, oct(285, 3, spacing), 2, 0.5, 3) * 14 * (1 - upper) * (1 - glacier);
  if (spacing < 10) h += (WN2.noise(x * 0.025, z * 0.025) * 0.9 + WN2.noise(x * 0.09, z * 0.09) * 0.18) * (1 - 0.7 * glacier);
  double calm = smoothstep(0.06, 0.3, dome);
  // wolkenspitzeHeight blend
  double kw = 160, dw = std::fabs(h0 - h);
  double top = std::max(h0, h) + (dw < kw ? (kw - dw) * (kw - dw) / (4 * kw) : 0);
  return lerp(h0, lerp(top, h, calm), keep);
}

// ====================================================================== Legacy Peak (legacypeak.js)
struct World::Peak {
  static constexpr double SX = 200, SZ = -4600, SH = 2755, H_J = 1160, W = 250, FLOOR = 500;
  static constexpr double R0 = 110, R_FACE = 1000, P_FACE = 2.6, S_TAU = 40;
  static constexpr double MINX = -1300, MAXX = 2000, MINZ = -6000, MAXZ = -2270;
  struct Seg { double ax, az, ex, ez, l, s0; };
  std::vector<Seg> segs;
  double len = 0, G = 0;
  Simplex N{5113}, N2{5119};
  Peak() {
    std::vector<std::array<double, 2>> p = {{200, -4600}, {600, -4420}, {800, -4000}, {790, -3500}, {620, -3060}, {380, -2730}, {130, -2450}};
    for (int k = 0; k < 2; k++) { // chaikin(SPINE_CTRL, 2)
      std::vector<std::array<double, 2>> o{p[0]};
      for (size_t i = 0; i + 1 < p.size(); i++) {
        auto [ax, az] = p[i]; auto [bx, bz] = p[i + 1];
        o.push_back({ax * 0.75 + bx * 0.25, az * 0.75 + bz * 0.25});
        o.push_back({ax * 0.25 + bx * 0.75, az * 0.25 + bz * 0.75});
      }
      o.push_back(p.back());
      p = o;
    }
    for (size_t i = 1; i < p.size(); i++) {
      double ax = p[i - 1][0], az = p[i - 1][1], bx = p[i][0], bz = p[i][1], l = std::hypot(bx - ax, bz - az);
      segs.push_back({ax, az, bx - ax, bz - az, l, len});
      len += l;
    }
    G = (SH - H_J) / prof(len);
  }
  static double prof(double s) { return std::sqrt(s * s + R0 * R0) - R0; }
  static double softplus(double x, double k) { return x > 8 * k ? x : k * std::log1p(std::exp(x / k)); }
  static double keep(double x, double z) {
    double w = smoothstep(-2270, -2470, z) * smoothstep(-1300, -950, x) * smoothstep(-6000, -5650, z) * (1 - smoothstep(1300, 2000, x));
    if (w <= 0) return 0;
    w *= smoothstep(150, 320, std::hypot(x + 460, z + 2290));
    w *= smoothstep(230, 600, std::hypot(x - 1550, z + 3930));
    return w;
  }
  void spineAt(double x, double z, double& dOut, double& sOut) const {
    double d2[64], ss[64];
    double bd = std::numeric_limits<double>::infinity();
    for (size_t i = 0; i < segs.size(); i++) {
      const Seg& g = segs[i];
      double t = clamp(((x - g.ax) * g.ex + (z - g.az) * g.ez) / (g.l * g.l), 0, 1);
      double dx = g.ax + g.ex * t - x, dz = g.az + g.ez * t - z, d = dx * dx + dz * dz;
      d2[i] = d; ss[i] = g.s0 + t * g.l;
      if (d < bd) bd = d;
    }
    double dmin = std::sqrt(bd), cut = (dmin + 12 * S_TAU) * (dmin + 12 * S_TAU);
    double sw = 0, s = 0;
    for (size_t i = 0; i < segs.size(); i++) {
      if (d2[i] > cut) continue;
      double wgt = std::exp(-(std::sqrt(d2[i]) - dmin) / S_TAU);
      sw += wgt; s += wgt * ss[i];
    }
    dOut = dmin; sOut = s / sw;
  }
};

static double ridgedOf(const Simplex& n, double x, double z, double o, double lac, double gain, double full) { return n.ridged(x, z, o, lac, gain, full); }

double World::legacyPeakHeight(double x, double z, double h0, double spacing) const {
  const Peak& P = *peak_;
  if (x < Peak::MINX || x > Peak::MAXX || z < Peak::MINZ || z > Peak::MAXZ) return h0;
  double w = Peak::keep(x, z);
  if (w <= 0) return h0;
  double r = std::hypot(x - Peak::SX, z - Peak::SZ);
  double cone = smin(Peak::SH - P.G * Peak::prof(r), Peak::FLOOR + (Peak::SH - Peak::FLOOR) * std::exp(-std::pow(r / Peak::R_FACE, Peak::P_FACE)), 60);
  double d, s;
  P.spineAt(x, z, d, s);
  double onSpur = 1 - smoothstep(Peak::W, Peak::W + 220, d);
  double rock = smoothstep(300, 650, r) * (1 - onSpur);
  if (rock > 0) cone += (ridgedOf(P.N, x * 0.0016 + 3.1, z * 0.0016 - 7.3, std::max(1.0, oct(620, 4, spacing)), 2.0, 0.45, 4) - 0.45) * 160 * rock;
  double yS = Peak::SH - P.G * Peak::prof(s);
  double e = Peak::softplus(d - Peak::W, 80);
  double spur = yS - 0.1 * std::min(d, Peak::W) - (yS - Peak::FLOOR) * (1 - std::exp(-std::pow(e / 600, 1.6)));
  double h = smax(cone, spur, 50 * smoothstep(150, 400, r));
  double quiet = smoothstep(60, 220, r);
  h += P.N2.fbm(x * 0.004 + 1.3, z * 0.004 - 2.2, oct(250, 3, spacing), 2, 0.5, 3) * 7 * quiet;
  if (spacing < 10) h += (P.N2.noise(x * 0.025, z * 0.025) * 0.8 + P.N2.noise(x * 0.09, z * 0.09) * 0.15) * quiet;
  double calm = std::max(onSpur, 1 - smoothstep(300, 560, r));
  double top = smax(h0, h, 80);
  return lerp(h0, lerp(top, h, calm), w);
}

// ====================================================================== World
World::World() : N_(SEED), N2_(SEED + 101), peak_(std::make_unique<Peak>()), vcache_(1 << 16, VCache{INT64_MIN, 0}) {
  // MASSIFS (world.js), with the derived fields of its set-up loop
  struct Def { const char* id; const char* name; double bx, bz, tx, tz, h, rf, rb, rl, rr, hb, hh, hr, crown, bowl, apron, foot; };
  static const Def defs[] = {
    {"adlerhorn", "Adlerhorn", 223.6, -17.0, 2290, -560, 760, 1700, 760, 820, 760, 380, 500, 440, 300, 430, 900, 0.42},
    {"silberhorn", "Silberhorn", -221.0, 64.6, -2300, -215, 820, 1600, 740, 760, 820, 360, 440, 420, 300, 420, 900, 0.42},
    {"sonnenkopf", "Sonnenkopf", 505, 1545, 2330, 2290, 760, 1700, 740, 820, 1000, 340, 420, 400, 270, 400, 0, 0.44},
  };
  for (const Def& d : defs) {
    Massif m{d.id, d.name, d.bx, d.bz, d.tx, d.tz, d.h, d.rf, d.rb, d.rl, d.rr, d.hb, d.hh, d.hr, d.crown, d.bowl, d.apron, d.foot};
    double dx = m.baseX - m.topX, dz = m.baseZ - m.topZ, l = std::hypot(dx, dz);
    m.fx = dx / l; m.fz = dz / l; m.faceLen = l;
    double crest = 0.3246 * m.rFace;
    m.x = m.topX - m.fx * crest; m.z = m.topZ - m.fz * crest;
    m.hx = m.x - m.fx * m.hornBack; m.hz = m.z - m.fz * m.hornBack;
    m.kFace = 1 / (m.rFace * m.rFace); m.kBack = 1 / (m.rBack * m.rBack); m.kLeft = 1 / (m.rLeft * m.rLeft); m.kRight = 1 / (m.rRight * m.rRight);
    m.kHorn = 1 / (m.hornR * m.hornR);
    m.seed = std::fmod(m.topX * 0.013 + m.topZ * 0.007, 97.0);
    m.stationSlope = 2 * m.h * crest * m.kFace * 0.9;
    massifs_.push_back(m);
  }
}
World::~World() = default;

// tools/datafile.mjs filterGrid undone: two byte planes (low, high) of zig-zagged residuals of the planar predictor
// (left + up - up-left), modulo 2^16
static void unfilterGrid(const uint8_t* src, int S1, int16_t* v) {
  size_t N = size_t(S1) * S1;
  for (int j = 0; j < S1; j++)
    for (int i = 0; i < S1; i++) {
      size_t k = size_t(j) * S1 + i;
      uint16_t z = uint16_t(src[k] | (src[N + k] << 8));
      int r = int(z >> 1) ^ -int(z & 1);
      int p = i && j ? v[k - 1] + v[k - S1] - v[k - S1 - 1] : i ? v[k - 1] : j ? v[k - S1] : 0;
      v[k] = int16_t(uint16_t(p + r));
    }
}

bool World::load(platform::Platform& p, const AssetPaths& paths) {
  std::vector<uint8_t> bytes;
  if (!paths.readData(p, "world.json", bytes)) { SL_WARN("world data missing: %s", paths.data("world.json").c_str()); return false; }
  nlohmann::json j = nlohmann::json::parse(bytes.begin(), bytes.end(), nullptr, false);
  if (j.is_discarded()) { SL_ERROR("world.json: parse error"); return false; }
  if (levelRuns) leadVillageRuns(j);

  // Wolkenspitze trough (the railway's valley floor), bucketed like wolkenspitze.js
  trough_ = std::make_unique<Trough>();
  {
    auto& T = j["trough"];
    double acc = 0;
    for (size_t i = 1; i < T.size(); i++) {
      double ax = T[i - 1][0], az = T[i - 1][1], ay = T[i - 1][2], bx = T[i][0], bz = T[i][1], by = T[i][2];
      double l = std::hypot(bx - ax, bz - az);
      trough_->segs.push_back({ax, az, ay, bx, bz, by, l, acc});
      acc += l;
    }
    for (size_t gi = 0; gi < trough_->segs.size(); gi++) {
      const auto& g = trough_->segs[gi];
      double r = ws::T_REACH + g.l;
      for (int64_t cx = fl((std::min(g.ax, g.bx) - r) / ws::TCELL); cx <= fl((std::max(g.ax, g.bx) + r) / ws::TCELL); cx++)
        for (int64_t cz = fl((std::min(g.az, g.bz) - r) / ws::TCELL); cz <= fl((std::max(g.az, g.bz) + r) / ws::TCELL); cz++)
          trough_->grid[cx * 4096 + cz].push_back(int(gi));
    }
  }
  // pads (in the order they were added: a later pad blends over an earlier one)
  for (auto& a : j["pads"]) {
    Pad pd{a[0], a[1], a[2], a[3], a[4]};
    int id = int(pads_.size());
    pads_.push_back(pd);
    double R = pd.r + pd.blend;
    for (int cx = fl((pd.x - R) / 256); cx <= fl((pd.x + R) / 256); cx++)
      for (int cz = fl((pd.z - R) / 256); cz <= fl((pd.z + R) / 256); cz++) padGrid_[cellKey(cx, cz)].push_back(id);
  }
  for (auto& a : j["corridors"]) addCorridor({a[0], a[1], a[2], a[3], a[4], CorridorKind(a[5].get<int>())});
  {   // (tools/races/lanes.py) the race courses' lanes as they are cut through the forest today: the exported band is 24 to 34 m wide all the way
    std::vector<uint8_t> b;
    size_t n = 0;
    for (const CorridorSeg& c : corridors_) n += c.kind == CorridorKind::Race;
    if (paths.readData(p, "races.json", b)) {
      const auto r = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
      if (!r.is_discarded() && r.contains("corridors") && r["corridors"].size() == n) {
        for (auto& w : r["corridors"]) raceW_.push_back(w.get<double>() / 10);
        // (tools/races/ways.py: the lanes from the starts beside the platforms are part of the piste, groomed like the rest)
        if (r.contains("leads") && r.contains("leadw"))
          for (const auto& [id, p] : r["leads"].items()) {
            const auto& w = r["leadw"][id];
            for (size_t i = 1; i < p.size() && i < w.size(); i++) {
              const double hw = (w[i - 1].get<double>() + w[i].get<double>()) / 20;
              CorridorSeg s{p[i - 1][0].get<double>(), p[i - 1][2].get<double>(), p[i][0].get<double>(), p[i][2].get<double>(), hw, CorridorKind::Race, true};
              addCorridor(s);
              corridors_.back().w = -60; raceW_.push_back(hw);   // (raceLanes() swaps them in)
            }
          }
      }
      else SL_WARN("races.json does not fit this world: %zu race pieces", n);
    }
    raceLanes(true);
  }
  // crag mask
  {
    auto& c = j["crag"];
    crag_.x0 = c["x0"]; crag_.z0 = c["z0"]; crag_.cell = c["cell"]; crag_.nx = c["nx"]; crag_.nz = c["nz"];
    std::vector<uint8_t> b;
    if (paths.readData(p, c["file"].get<std::string>(), b) && b.size() >= size_t(crag_.nx) * crag_.nz * 2) {
      crag_.d.resize(size_t(crag_.nx) * crag_.nz);
      for (size_t i = 0; i < crag_.d.size(); i++) crag_.d[i] = float(uint16_t(b[i * 2] | (b[i * 2 + 1] << 8))) / 10.f;
    } else { crag_.nx = crag_.nz = 0; SL_WARN("crag mask missing"); }
  }
  if (j.contains("alps")) {   // the mountains' height map
    auto& c = j["alps"];
    dem_.x0 = c["x0"]; dem_.z0 = c["z0"]; dem_.cell = c["cell"]; dem_.nx = c["nx"]; dem_.nz = c["nz"];
    std::vector<uint8_t> b;
    if (paths.readData(p, c["file"].get<std::string>(), b) && b.size() >= size_t(dem_.nx) * dem_.nz * 2) {
      dem_.v.resize(size_t(dem_.nx) * dem_.nz);
      for (size_t i = 0; i < dem_.v.size(); i++) dem_.v[i] = uint16_t(b[i * 2] | (b[i * 2 + 1] << 8));
    } else SL_WARN("the mountains' height map is missing");
  }
  if (j.contains("relief")) {   // the mountains worn by water and frost
    auto& c = j["relief"];
    relief_.x0 = c["x0"]; relief_.cell = c["cell"]; relief_.n = c["n"];
    std::vector<uint8_t> b;
    const size_t n = size_t(relief_.n) * relief_.n;
    if (paths.readData(p, c["file"].get<std::string>(), b) && b.size() >= n * 3) {
      relief_.v.resize(n);
      for (size_t i = 0; i < n; i++) relief_.v[i] = int16_t(uint16_t(b[i * 2] | (b[i * 2 + 1] << 8)));
      relief_.w.assign(b.begin() + long(n * 2), b.begin() + long(n * 3));
    } else { relief_.n = 0; SL_WARN("the worn mountains' map is missing"); }
  }
  // cuts
  {
    std::vector<uint8_t> b;
    if (paths.readData(p, j["cuts"]["file"].get<std::string>(), b) && b.size() >= 16 && std::memcmp(b.data(), "SLC2", 4) == 0) {
      auto i32 = [&](size_t o) { int32_t v; std::memcpy(&v, b.data() + o, 4); return v; };
      cutCell_ = i32(4); cutTile_ = i32(8);
      int n = i32(12), S1 = cutTile_ + 1;
      size_t N = size_t(S1) * S1, o = 16, tileBytes = 12 + N * 2;
      for (int t = 0; t < n && o + tileBytes <= b.size(); t++, o += tileBytes) {
        CutTile ct;
        int32_t tx = i32(o), tz = i32(o + 4);
        std::memcpy(&ct.scale, b.data() + o + 8, 4);
        ct.v.resize(N);
        unfilterGrid(b.data() + o + 12, S1, ct.v.data());
        cuts_.emplace(cellKey(tx, tz), std::move(ct));
      }
    } else SL_WARN("terrain cuts missing");
  }
  // the runs level across again where two of them, or the two legs of a bend, pulled at each other's snow
  // (tools/pistes/level.py): added to the cuts, so that it costs nothing more
  if (levelRuns) {
    std::vector<uint8_t> b;
    if (paths.readData(p, "levels.bin", b) && b.size() >= 16 && std::memcmp(b.data(), "SLL1", 4) == 0) {
      auto i32 = [&](size_t o) { int32_t v; std::memcpy(&v, b.data() + o, 4); return v; };
      const int n = i32(12), S1 = cutTile_ + 1;
      const size_t N = size_t(S1) * size_t(S1), tileBytes = 12 + N * 2;
      if (i32(4) == cutCell_ && i32(8) == cutTile_) {
        std::vector<int16_t> v(N);
        std::vector<float> h(N);
        size_t o = 16;
        for (int t = 0; t < n && o + tileBytes <= b.size(); t++, o += tileBytes) {
          float scale = 0, most = 0;
          std::memcpy(&scale, b.data() + o + 8, 4);
          unfilterGrid(b.data() + o + 12, S1, v.data());
          CutTile& ct = cuts_[cellKey(i32(o), i32(o + 4))];
          if (ct.v.empty()) ct.v.assign(N, 0);
          for (size_t k = 0; k < N; k++) { h[k] = float(ct.v[k]) * ct.scale + float(v[k]) * scale; most = std::max(most, std::fabs(h[k])); }
          ct.scale = std::max(most / 32000.f, 1e-6f);
          for (size_t k = 0; k < N; k++) ct.v[k] = int16_t(std::lround(h[k] / ct.scale));
        }
      } else SL_WARN("levels.bin is made for another grid");
    } else SL_WARN("the levelled runs are missing (levels.bin)");
  }
  // (Phase 3) the courses' regions: 8 m tiles of height deltas + forest density (export_world.mjs)
  if (j.contains("regions")) {
    std::vector<uint8_t> b;
    if (paths.readData(p, j["regions"]["file"].get<std::string>(), b) && b.size() >= 16 && std::memcmp(b.data(), "SLR2", 4) == 0) {
      auto i32 = [&](size_t o) { int32_t v; std::memcpy(&v, b.data() + o, 4); return v; };
      regCell_ = i32(4); regTile_ = i32(8);
      int n = i32(12), S1 = regTile_ + 1;
      size_t N = size_t(S1) * S1, tileBytes = 12 + N * 3, o = 16;
      for (int t = 0; t < n && o + tileBytes <= b.size(); t++, o += tileBytes) {
        RegTile rt;
        int32_t tx = i32(o), tz = i32(o + 4);
        std::memcpy(&rt.scale, b.data() + o + 8, 4);
        rt.v.resize(N);
        unfilterGrid(b.data() + o + 12, S1, rt.v.data());
        rt.f.resize(N);
        uint8_t acc = 0;
        for (size_t k = 0; k < N; k++) { acc = uint8_t(acc + b[o + 12 + N * 2 + k]); rt.f[k] = acc; }   // (stored as differences)
        regs_.emplace(cellKey(tx, tz), std::move(rt));
      }
    } else SL_WARN("course regions missing (regions.bin)");
  }
  // the gondola top station's shoulder height (lazy in world.js; computed once here, with the crag mask in place)
  // (on the ground world.js lays everything out on: its station stands there)
  shoulderLock_ = steppedRock_ = true;
  shoulderH_ = baseHeight(CROWN_X, CROWN_Z);
  shoulderLock_ = steppedRock_ = false;
  if (!loadRange(p, paths, "massif_near.png", -RANGE_NEAR, 16, rangeNear_) || !loadRange(p, paths, "massif_far.png", -RANGE_FAR, 32, rangeFar_)) rangeNear_.n = rangeFar_.n = 0;
  village_.load(p, paths);   // (the village's own relief: world/village.h)
  planIslands();
  village_.liftSites([this](double x, double z) { return cutDelta(x, z); }, [this](double x, double z) { return height(x, z); });   // (the roadside sites up to the road)
  village_.prepareRoads([this](double x, double z) { return height(x, z); });   // (its roads' levels: the ground cut to them)
  loaded_ = true;
  for (auto& v : vcache_) v.key = INT64_MIN;
  SL_INFO("world: %zu pads, %zu corridor segments, %zu cut tiles, %zu region tiles, crag %dx%d", pads_.size(), corridors_.size(), cuts_.size(), regs_.size(), crag_.nx, crag_.nz);
  return true;
}

void World::addCorridor(const CorridorSeg& s) {
  int id = int(corridors_.size());
  corridors_.push_back(s);
  // (the round place at a lift station: a run of two metres' length, 45 to 98 m to each side. Not in the village: streets)
  if (s.kind == CorridorKind::Piste && s.w > 24 && std::hypot(s.bx - s.ax, s.bz - s.az) < 3 && std::hypot(s.ax, s.az) > 190) {
    corridors_.back().field = true;
    for (int cx = fl((s.ax - s.w - 40) / 64); cx <= fl((s.ax + s.w + 40) / 64); cx++)
      for (int cz = fl((s.az - s.w - 40) / 64); cz <= fl((s.az + s.w + 40) / 64); cz++) fieldGrid_[cellKey(cx, cz)].push_back(id);
  }
  double minx = std::min(s.ax, s.bx) - s.w - 40, maxx = std::max(s.ax, s.bx) + s.w + 40;
  double minz = std::min(s.az, s.bz) - s.w - 40, maxz = std::max(s.az, s.bz) + s.w + 40;
  for (int cx = fl(minx / 64); cx <= fl(maxx / 64); cx++)
    for (int cz = fl(minz / 64); cz <= fl(maxz / 64); cz++) corridorGrid_[cellKey(cx, cz)].push_back(id);
}

void World::raceLanes(bool on) {
  if (raceW_.empty() || on == lanes_) return;
  size_t k = 0;
  for (CorridorSeg& c : corridors_) if (c.kind == CorridorKind::Race && k < raceW_.size()) std::swap(c.w, raceW_[k++]);
  lanes_ = on;
}

double World::cragAllow(double x, double z) const {
  const Crag& m = crag_;
  if (m.nx == 0) return 1;
  double fx = (x - m.x0) / m.cell, fz = (z - m.z0) / m.cell;
  if (fx < 0 || fz < 0 || fx >= m.nx - 1 || fz >= m.nz - 1) return 1;
  int i = fl(fx), j = fl(fz);
  double tx = fx - i, tz = fz - j;
  size_t k = size_t(j) * m.nx + i;
  const float* D = m.d.data();
  double dd = (D[k] + (D[k + 1] - D[k]) * tx) * (1 - tz) + (D[k + m.nx] + (D[k + m.nx + 1] - D[k + m.nx]) * tx) * tz;
  return smoothstep(40, 55, dd);
}

// ---------------------------------------------------------------------- the alpine summits (world.js ALPS, exactly)
namespace {
const double ALPS_KEEP[][5] = {{2430, -455, 2905, 150, 560}, {2905, 150, 3070, 930, 700}, {3740, 1010, 3880, 150, 620}, {3462, 2396, 3300, 950, 420}, {1386, -1053, 2430, -455, 420}, {1500, 1900, 2330, 2290, 500}, {3000, -3500, 4000, -4200, 1500}};
double alpsFree(double x, double z) {
  double f = 1e9;   // (metres outside the nearest of them)
  for (const auto& k : ALPS_KEEP) {
    const double ex = k[2] - k[0], ez = k[3] - k[1], t = clamp(((x - k[0]) * ex + (z - k[1]) * ez) / (ex * ex + ez * ez), 0, 1);
    f = std::min(f, std::hypot(k[0] + ex * t - x, k[1] + ez * t - z) - k[4]);
  }
  return f;
}
double pyramid(const Simplex& N, const Simplex& N2, double dx, double dz, double h, double face, double ridge, int n, double turn, double seed, double spacing) {
  const double r = std::sqrt(dx * dx + dz * dz);
  if (r >= ridge) return 0;
  const double th = std::atan2(dz, dx) + (r > 1 ? N2.noise(r * 0.0016 + seed, seed * 1.7) * 0.15 * smoothstep(60, 500, r) : 0);
  const double c = std::fabs(std::cos((th + turn) * n * 0.5)), crest = 1 - std::sqrt(1 - c * c);
  const double R = face + (ridge - face) * crest, t = std::min(1.0, r / R);
  double g = h * std::pow(1 - t, 1.42);
  if (t < 0.98) {
    auto cut = [&](double u) {
      const double w = N2.noise(r * 0.0022 - seed, u * 0.8) * 0.3 + N.noise(r * 0.0075 + seed, u * 2.1) * 0.07;
      const double rib = 1 - std::fabs(N.noise((u + w) * 1.5, r * 0.0011 + seed)), fine = 1 - std::fabs(N2.noise((u + w) * 3.6, r * 0.0042 - seed));
      return 0.085 * (1 - rib * rib) * (1 - 0.7 * crest) + (spacing < 40 ? 0.022 * (1 - fine * fine) * smoothstep(0.12, 0.4, t) : 0);
    };
    // (all the way round: the two ends of the circle blended into each other)
    const double pi = 3.14159265358979323846, u = th * 3.1 + seed, b = 0.5 * smoothstep(2.5, pi, std::fabs(th)), c0 = cut(u);
    g -= h * (b > 0 ? lerp(c0, cut(u - (th < 0 ? -1.0 : 1.0) * 2 * pi * 3.1), b) : c0) * smoothstep(0.04, 0.3, t) * (1 - t);
  }
  if (crest > 0.4) g += h * 0.055 * N.noise(r * 0.0045 + seed * 5, seed) * smoothstep(0.4, 0.85, crest) * smoothstep(0.05, 0.25, t) * (1 - t);
  return std::max(0.0, g);
}
}

// How steep a height map's smooth surface is at this very point (per cell). By its cell's corners alone the broken rock on
// the faces jumped from cell to cell, in square steps two to three metres high (world.js slopeAt, exactly).
template <class Row> static double slopeAt(Row&& row, const double q[4], double f, double g) {
  auto dr = [](double a, double b, double c, double d, double t) { return 0.5 * (c - a) + t * (2 * a - 5 * b + 4 * c - d) + 1.5 * t * t * (3 * (b - c) + d - a); };
  double p[4];
  for (int k = -1; k < 3; k++) { const auto* o = row(k); p[k + 1] = dr(o[-1], o[0], o[1], o[2], f); }
  const double x = p[1] + 0.5 * g * (p[2] - p[0] + g * (2 * p[0] - 5 * p[1] + 4 * p[2] - p[3] + g * (3 * (p[1] - p[2]) + p[3] - p[0])));
  return std::hypot(x, dr(q[0], q[1], q[2], q[3], g));
}

/// The real mountains' height map (world.js demHeight, exactly): smooth between its points, with broken rock on the high faces.
double World::demHeight(double x, double z, double spacing) const {
  const Dem& D = dem_;
  if (D.v.empty()) return 0;
  const double u = (x - D.x0) / D.cell, w = (z - D.z0) / D.cell, fi = std::floor(u), fj = std::floor(w);
  if (fi < 1 || fj < 1 || fi > D.nx - 3 || fj > D.nz - 3) return 0;
  const int i = int(fi), j = int(fj);
  const double f = u - fi, g = w - fj;
  auto cr = [](double a, double b, double c, double d, double t) { return b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))); };
  double q[4];
  for (int k = -1; k < 3; k++) { const uint16_t* o = &D.v[size_t(j + k) * D.nx + i]; q[k + 1] = cr(o[-1], o[0], o[1], o[2], f); }
  const double h = cr(q[0], q[1], q[2], q[3], g) * 0.1;
  if (h <= 0) return 0;
  const uint16_t* o = &D.v[size_t(j) * D.nx + i];
  const double steep = (steppedRock_ ? std::hypot(q[2] - q[1], double(o[1]) - double(o[0])) : slopeAt([&](int k) { return &D.v[size_t(j + k) * D.nx + i]; }, q, f, g)) * 0.1 / D.cell;
  return h + (N_.ridged(x * 0.0052 + 1.7, z * 0.0052 - 8.3, std::max(1.0, oct(190, 4, spacing)), 2.1, 0.5, 4) - 0.55) * 26 * smoothstep(0.35, 0.95, steep) * smoothstep(80, 420, h);
}

/// The mountains worn by water and frost (world.js reliefWeight / reliefHeight, exactly): how much of them counts here, and their height.
double World::reliefWeight(double x, double z) const {
  const Relief& R = relief_;
  if (R.n < 4) return 0;
  const double u = (x - R.x0) / R.cell, w = (z - R.x0) / R.cell, fi = std::floor(u), fj = std::floor(w);
  if (fi < 1 || fj < 1 || fi > R.n - 3 || fj > R.n - 3) return 0;
  const double f = u - fi, g = w - fj;
  const uint8_t* W = &R.w[size_t(fj) * size_t(R.n) + size_t(fi)];
  return smoothstep(4, 44, ((W[0] * (1 - f) + W[1] * f) * (1 - g) + (W[R.n] * (1 - f) + W[R.n + 1] * f) * g) * 0.25);
}
double World::reliefHeight(double x, double z, double spacing) const {
  const Relief& R = relief_;
  const double u = (x - R.x0) / R.cell, w = (z - R.x0) / R.cell, fi = std::floor(u), fj = std::floor(w), f = u - fi, g = w - fj;
  const int i = int(fi), j = int(fj);
  auto cr = [](double a, double b, double c, double d, double t) { return b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))); };
  double q[4];
  for (int k = -1; k < 3; k++) { const int16_t* o = &R.v[size_t(j + k) * size_t(R.n) + size_t(i)]; q[k + 1] = cr(o[-1], o[0], o[1], o[2], f); }
  const double h = cr(q[0], q[1], q[2], q[3], g) * 0.1;
  const int16_t* o = &R.v[size_t(j) * size_t(R.n) + size_t(i)];
  const double steep = (steppedRock_ ? std::hypot(q[2] - q[1], double(o[1]) - double(o[0])) : slopeAt([&](int k) { return &R.v[size_t(j + k) * size_t(R.n) + size_t(i)]; }, q, f, g)) * 0.1 / R.cell;
  return h + (N_.ridged(x * 0.0052 + 1.7, z * 0.0052 - 8.3, std::max(1.0, oct(190, 4, spacing)), 2.1, 0.5, 4) - 0.55) * 20 * smoothstep(0.55, 1.05, steep);
}

// ---------------------------------------------------------------- the massifs (tools/massif)
namespace {
// (beyond the grid its mirror image: the ranges go on to the horizon)
inline double folded(double v) { return v > RANGE_FAR ? 2 * RANGE_FAR - v : v < -RANGE_FAR ? -2 * RANGE_FAR - v : v; }
}
bool World::loadRange(platform::Platform& p, const AssetPaths& paths, const char* file, double x0, double cell, Range& out) {
  std::vector<uint8_t> b;
  int w = 0, h = 0, c = 0;
  stbi_us* px = paths.readData(p, file, b) ? stbi_load_16_from_memory(b.data(), int(b.size()), &w, &h, &c, 2) : nullptr;
  if (!px || w != h || w < 8) { if (px) stbi_image_free(px); SL_WARN("the massifs are missing: %s", file); return false; }
  out.x0 = x0; out.cell = cell; out.n = w;
  out.v.assign(px, px + size_t(w) * size_t(w) * 2);
  stbi_image_free(px);
  return true;
}
double World::rangeWeight(double x, double z) const {
  if (rangeFar_.n < 8 || rangeNear_.n < 8) return 0;
  x = folded(x); z = folded(z);
  const Range& R = std::max(std::fabs(x), std::fabs(z)) < RANGE_NEAR - 24 ? rangeNear_ : rangeFar_;
  const double u = (x - R.x0) / R.cell, w = (z - R.x0) / R.cell;
  const int i = clamp(fl(u), 0, R.n - 2), j = clamp(fl(w), 0, R.n - 2);
  const double f = clamp(u - i, 0, 1), g = clamp(w - j, 0, 1);
  const uint16_t* W = &R.v[(size_t(j) * size_t(R.n) + size_t(i)) * 2 + 1];
  const size_t row = size_t(R.n) * 2;
  return smoothstep(3, 46, (W[0] * (1 - f) + W[2] * f) * (1 - g) + (W[row] * (1 - f) + W[row + 2] * f) * g);
}
double World::rangeHeight(double x, double z, double spacing) const {
  x = folded(x); z = folded(z);
  auto sample = [&](const Range& R, double& sx, double& sz) {
    const double u = (x - R.x0) / R.cell, w = (z - R.x0) / R.cell;
    const int i = clamp(fl(u), 0, R.n - 2), j = clamp(fl(w), 0, R.n - 2);
    const double f = u - i, g = w - j;
    auto cr = [](double a, double b, double c, double d, double t) { return b + 0.5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))); };
    // (its slope at this very point: taken from the cell's corners it jumped from cell to cell, and the ribs with it)
    auto dr = [](double a, double b, double c, double d, double t) { return 0.5 * (c - a) + t * (2 * a - 5 * b + 4 * c - d) + 1.5 * t * t * (3 * (b - c) + d - a); };
    const int i0 = std::max(i - 1, 0), i3 = std::min(i + 2, R.n - 1);
    double q[4], p[4];
    for (int k = -1; k < 3; k++) {
      const uint16_t* o = &R.v[size_t(clamp(j + k, 0, R.n - 1)) * size_t(R.n) * 2];
      q[k + 1] = cr(o[i0 * 2], o[i * 2], o[(i + 1) * 2], o[i3 * 2], f);
      p[k + 1] = dr(o[i0 * 2], o[i * 2], o[(i + 1) * 2], o[i3 * 2], f);
    }
    sx = cr(p[0], p[1], p[2], p[3], g) * 0.125 / R.cell; sz = dr(q[0], q[1], q[2], q[3], g) * 0.125 / R.cell;
    return cr(q[0], q[1], q[2], q[3], g) * 0.125 - 3000;
  };
  double sx = 0, sz = 0;
  const double out = smoothstep(RANGE_NEAR - 1300, RANGE_NEAR - 24, std::max(std::fabs(x), std::fabs(z)));
  double h = out < 1 ? sample(rangeNear_, sx, sz) : 0;
  if (out > 0) { double ax = 0, az = 0; const double far = sample(rangeFar_, ax, az); h = lerp(h, far, out); sx = lerp(sx, ax, out); sz = lerp(sz, az, out); }
  if (spacing > 14) return h;
  // close by: the ribs, steps and wind lips between the grid's points; the steeper, the rougher
  const double steep = std::hypot(sx, sz), k = smoothstep(0.55, 1.15, steep);
  double fine = 0.9 * N_.noise(x * 0.021 + 3, z * 0.021) * smoothstep(0.05, 0.3, steep);
  if (k > 0) {
    // (stretched down the fall line: the ribs of eight fixed directions, blended from one to the next as the slope turns, so
    // that they run on unbroken. Turned with the slope itself they jumped at every cell of the grid, like courses of bricks)
    static const auto DIR = [] { std::array<dvec2, 8> d; for (int a = 0; a < 8; a++) d[size_t(a)] = {std::cos(a * PI / 8), std::sin(a * PI / 8)}; return d; }();
    const double turn = (std::atan2(sz, sx) / PI + 1) * 8, t0 = std::floor(turn), mix = smoothstep(0.18, 0.82, turn - t0);
    auto rib = [&](int a) { const dvec2& d = DIR[size_t(a & 7)]; return std::fabs(N2_.noise((z * d.x - x * d.y) * 0.045, (x * d.x + z * d.y) * 0.013)); };
    const double r = mix <= 0 ? rib(int(t0)) : mix >= 1 ? rib(int(t0) + 1) : lerp(rib(int(t0)), rib(int(t0) + 1), mix);
    fine += k * 3.4 * (r - 0.32);
    if (spacing < 5) fine += k * 1.1 * N2_.noise(x * 0.11, z * 0.11);
  }
  return h + fine * (1 - smoothstep(7, 14, spacing));
}

double World::baseHeight(double x, double z, double spacing) const {
  const double worn = reliefWeight(x, z);
  if (worn >= 1) return reliefHeight(x, z, spacing);
  const Simplex& N = N_;
  const Simplex& N2 = N2_;
  double d = std::sqrt(x * x + z * z);
  double zx = x / 900, zz = (z + 1250) / 1650;
  double inZone = 1 - smoothstep(0.65, 1.25, std::sqrt(zx * zx + zz * zz));
  double range = smoothstep(240, 1150, d);

  double wx = x + N2.fbm(x * 0.0004, z * 0.0004, 3) * 600;
  double wz = z + N2.fbm(x * 0.0004 + 31.7, z * 0.0004 - 12.3, 3) * 600;
  double rid = N.ridged(wx * 0.00019 + 11.3, wz * 0.00019 - 7.1, std::max(1.0, oct(5200, 6, spacing)), 2.0, 0.34, 6);
  double big = N.fbm(wx * 0.00021 - 3.3, wz * 0.00021 + 5.2, 3) * 0.5 + 0.5;
  double vcDist = std::fabs(x - valleyCenter(z)), vMouth = smoothstep(-150, 240, z);
  double valley = (1 - smoothstep(450, 1100, vcDist)) * smoothstep(40, 240, z) * (1 - smoothstep(8000, 9000, z));

  double mx = (x - MAIN_SUMMIT_X) * 1.15, mz = z - MAIN_SUMMIT_Z;
  double md2 = mx * mx + mz * mz;
  double mainG = std::exp(-md2 / (1500.0 * 1500.0));
  double protect = 1 - smoothstep(0.12, 0.3, mainG);

  const Massif* pk = nullptr;
  double pkH = 0, pkFade = 0, pkCalm = 0, pkBowl = 0, pkCrown = 0, pkBand = 0;
  for (const Massif& m : massifs_) {
    double dx = x - m.x, dz = z - m.z;
    double a = dx * m.fx + dz * m.fz, b = dz * m.fx - dx * m.fz;
    double q = a * a * (a > 0 ? m.kFace : m.kBack) + b * b * (b > 0 ? m.kRight : m.kLeft);
    if (q * (a > 0 ? 0.85 : 0.7) >= Q_CUT) continue;
    q *= 1 + 0.3 * N.noise(x * 0.0011 + m.seed, z * 0.0011 - m.seed) * (a > 0 ? 0.5 : 1);
    if (q >= Q_CUT) continue;
    double fade = (1 - smoothstep(Q_CUT * 0.4, Q_CUT, q)) * protect;
    if (m.apron != 0) fade *= smoothstep(VILLAGE_R * 0.6, VILLAGE_R * 0.6 + m.apron, d);
    double hx = x - m.hx, hz = z - m.hz;
    double g = (m.h * std::exp(-q) + pyramid(N, N2, hx, hz, m.hornH * 1.75, m.hornR * 1.55, m.hornR * 2.6, 3, m.seed * 9, m.seed, spacing)) * fade;
    double ramp = std::max(0.0, vcDist - 450) * m.foot + (1 - vMouth) * 4000;
    if (g > ramp - 50) { double k = std::max(0.0, 50 - std::fabs(g - ramp)); g = std::max(0.0, std::min(g, ramp) - k * k / 200); }
    if (g > pkH) { pk = &m; pkH = g; pkFade = fade; }
  }
  if (pk) {
    double rel = pkH / pk->h;
    pkFade *= smoothstep(0, 80, pkH);
    double tx = x - pk->topX, tz = z - pk->topZ;
    double u = tx * pk->fx + tz * pk->fz, v = std::fabs(tz * pk->fx - tx * pk->fz);
    double spread = v - u * 0.2;
    if (u > -350 && u < pk->faceLen + 250 && spread < pk->bowl + 500) {
      double end = 1 - smoothstep(pk->faceLen - 250, pk->faceLen + 250, u);
      pkBowl = smoothstep(-160, 40, u) * (1 - smoothstep(pk->bowl, pk->bowl + 260, spread)) * end * pkFade;
      pkCalm = smoothstep(-350, 0, u) * (1 - smoothstep(pk->bowl + 100, pk->bowl + 500, spread)) * end * pkFade * (1 - (1 - smoothstep(450, 1300, vcDist)) * vMouth);
    }
    if (rel > 0.28 && pkBowl < 1) {
      double clear = smoothstep(140, 320, std::sqrt(tx * tx + tz * tz));
      pkCrown = smoothstep(0.42, 0.8, rel) * (1 - pkBowl) * clear;
      pkBand = smoothstep(0.28, 0.6, rel) * (1 - pkBowl) * clear;
    }
    if (u > -120 && u < 1000 && v < 260)
      pkH += pk->stationSlope * 130 * smoothstep(-120, 70, u) * (1 - smoothstep(70, 1000, u)) * (1 - smoothstep(110, 260, v)) * pkFade;
  }
  double mountains = (std::pow(rid, 1.7) * 1150 + big * 650) * range * (1 - 0.82 * inZone) * (1 - 0.985 * valley);
  {
    const double off = alpsFree(x, z), keep = smoothstep(0, 520, off), free = range * (1 - inZone) * (1 - valley) * (1 - smoothstep(0.10, 0.34, mainG)) * (1 - pkBowl);
    const double low = lerp(mountains, (std::pow(rid, 1.9) * 480 + big * 420) * range * (1 - 0.82 * inZone) * (1 - 0.985 * valley), keep);
    const double dem = free > 0 && off > 0 ? demHeight(x, z, spacing) : 0;
    // (a high mountain comes down to the runs over a longer way than a low one: no walls round them)
    const double al = dem > 0 ? dem * free * smoothstep(0, std::max(520.0, dem * 1.25), off) : 0, ka = 120, ma = std::max(0.0, ka - std::fabs(al - low));
    mountains = al > 0 ? std::max(al, low) + ma * ma * 0.25 / ka * std::min(1.0, al / 60) : low;
  }
  if (pkCalm > 0) mountains *= 1 - 0.88 * pkCalm;

  double mainM = 1000 * mainG + 160 * std::exp(-md2 / (420.0 * 420.0));
  mainM *= 1 - smoothstep(0, 450, z);
  double cx = x - CROWN_X, cz = z - CROWN_Z;
  double crownMask = smoothstep(0.42, 0.85, mainM / 1160) * smoothstep(170, 420, std::sqrt(cx * cx + cz * cz));
  if (crownMask > 0 || pkCrown > 0.002) {
    double cr = std::pow(N2.ridged(x * 0.0011 + 5.3, z * 0.0011 - 3.7, std::max(1.0, oct(900, 5, spacing)), 2.0, 0.45, 5), 1.5);
    mainM += cr * 430 * crownMask;
    pkH += cr * (pk ? pk->crown : 0) * pkCrown;
  }

  const double k = 220;
  double hmax = std::max(mountains, mainM);
  double bump = std::max(0.0, k - std::fabs(mountains - mainM));
  double hblend = hmax + bump * bump * 0.25 / k * (1 - smoothstep(0, 400, z));
  if (pkH > 0) {
    double kp = 160 * pkFade, dd = std::fabs(hblend - pkH);
    hblend = std::max(hblend, pkH) + (kp > dd ? (kp - dd) * (kp - dd) * 0.25 / kp : 0);
  }

  double h = hblend;
  if (spacing < 40) {
    double crag = std::max(std::max(crownMask * crownMask, pkCrown * pkCrown * 0.85), pkBand * 0.2);
    if (hblend > 800 && rid > 0.5) crag = std::max(crag, smoothstep(800, 1250, hblend) * smoothstep(0.5, 0.85, rid) * (1 - valley) * (1 - pkBowl));
    if (crag > 0.01) {
      crag *= smoothstep(0.18, 0.55, N2.noise(x * 0.0019 + 7.7, z * 0.0019 - 3.1)) * 0.6 * (1 - smoothstep(12, 40, spacing));
      if (crag > 0.01 && crag_.nx) crag *= cragAllow(x, z);
      if (crag > 0.01) {
        crag *= 0.55 + 0.45 * smoothstep(-0.35, 0.35, N.noise(x * 0.0061 - 2.9, z * 0.0061 + 8.3));
        double wob = N2.noise(x * 0.004, z * 0.004) * 16 + N2.noise(x * 0.017, z * 0.017) * 5;
        double band = 21 + N.noise(x * 0.0007, z * 0.0007) * 9;
        double tt = (hblend + wob) / band, fi = std::floor(tt), f = tt - fi;
        double terr = (fi + smoothstep(0.38, 0.96, f)) * band - wob;
        h = lerp(hblend, terr, crag);
      }
    }
  }
  h += N.fbm(x * 0.0035 + 2.1, z * 0.0035 - 9.4, oct(285, 4, spacing), 2, 0.5, 4) * (6 + 12 * range) * (1 - 0.88 * valley) * (1 - 0.5 * pkBowl);
  h += descent(z);
  if (spacing < 10) h += (N2.noise(x * 0.025, z * 0.025) * 0.9 + N2.noise(x * 0.09, z * 0.09) * 0.18) * (1 - 0.6 * valley);

  h = wolkenspitzeHeight(x, z, h, spacing);

  double sd = std::sqrt(cx * cx + cz * cz);
  if (sd < 260 && !shoulderLock_) {
    double k2 = 1 - smoothstep(120, 260, sd);
    h = lerp(h, shoulderH_ + (h - shoulderH_) * 0.3, k2);
  }
  double vf = smoothstep(VILLAGE_R * 0.7, VILLAGE_R * 3.4, d);
  h = lerp(N2.noise(x * 0.01, z * 0.01) * 0.6, h, vf);
  h = legacyPeakHeight(x, z, h, spacing);
  if (worn > 0) h = lerp(h, reliefHeight(x, z, spacing), worn);
  return h;
}

double World::cutDelta(double x, double z) const {
  if (cuts_.empty()) return 0;
  double tw = double(cutCell_ * cutTile_);
  int tx = fl(x / tw), tz = fl(z / tw);
  auto it = cuts_.find(cellKey(tx, tz));
  if (it == cuts_.end()) return 0;
  const CutTile& t = it->second;
  double fx = (x - tx * tw) / cutCell_, fz = (z - tz * tw) / cutCell_;
  int i = std::min(cutTile_ - 1, fl(fx)), j = std::min(cutTile_ - 1, fl(fz));
  double ax = fx - i, az = fz - j;
  int S1 = cutTile_ + 1;
  const int16_t* v = t.v.data();
  double a = v[j * S1 + i], b = v[j * S1 + i + 1], c = v[(j + 1) * S1 + i], d = v[(j + 1) * S1 + i + 1];
  return ((a + (b - a) * ax) * (1 - az) + (c + (d - c) * ax) * az) * t.scale;
}

double World::regionDelta(double x, double z) const {
  if (regs_.empty()) return 0;
  double tw = double(regCell_ * regTile_);
  int tx = fl(x / tw), tz = fl(z / tw);
  auto it = regs_.find(cellKey(tx, tz));
  if (it == regs_.end()) return 0;
  const RegTile& t = it->second;
  double fx = (x - tx * tw) / regCell_, fz = (z - tz * tw) / regCell_;
  int i = std::min(regTile_ - 1, fl(fx)), j = std::min(regTile_ - 1, fl(fz));
  double ax = fx - i, az = fz - j;
  int S1 = regTile_ + 1;
  const int16_t* v = t.v.data();
  double a = v[j * S1 + i], b = v[j * S1 + i + 1], c = v[(j + 1) * S1 + i], d = v[(j + 1) * S1 + i + 1];
  return ((a + (b - a) * ax) * (1 - az) + (c + (d - c) * ax) * az) * t.scale;
}
bool World::inRegion(double x, double z) const {
  if (regs_.empty()) return false;
  double tw = double(regCell_ * regTile_);
  int tx = fl(x / tw), tz = fl(z / tw);
  auto it = regs_.find(cellKey(tx, tz));
  if (it == regs_.end()) return false;
  int S1 = regTile_ + 1, i = std::min(regTile_, int(std::lround((x - tx * tw) / regCell_))), j = std::min(regTile_, int(std::lround((z - tz * tw) / regCell_)));
  return it->second.f[size_t(j * S1 + i)] != 255;
}

// The snow's levels (the user, of the video: "how the snow is higher around the edges"): the run is worn and groomed down
// into the snow, and at its sides the ungroomed snow rises in a soft bank, higher along a lane through the forest, uneven,
// with the snowcat's windrow at its foot; beyond, the deep snow lies in drifts. (0 on roads, pads, courses)
static double islandDist(const RunIsland& i, double x, double z, double d, bool* in);
double World::groomedRise(double x, double z) const {
  if (!ownLayers) return 0;
  auto it = corridorGrid_.find(cellKey(fl(x / 64), fl(z / 64)));
  if (it == corridorGrid_.end()) return 0;
  double d = 1e9, W = 20;
  for (int id : it->second) {
    const CorridorSeg& s = corridors_[id];
    if (s.kind == CorridorKind::Lift || s.lead) continue;
    const double ex = s.bx - s.ax, ez = s.bz - s.az, l2 = std::max(1e-9, ex * ex + ez * ez);
    const double t = clamp(((x - s.ax) * ex + (z - s.az) * ez) / l2, 0, 1);
    const double q = std::hypot(s.ax + ex * t - x, s.az + ez * t - z) - s.w;
    if (q < d) { d = q; W = s.w; }
  }
  if (auto is = islandGrid_.find(cellKey(fl(x / 64), fl(z / 64))); is != islandGrid_.end())
    for (int id : is->second) d = islandDist(islands_[size_t(id)], x, z, d, nullptr);
  if (d > 36) return 0;
  const double lane = 1 - smoothstep(10.5, 16, W), n1 = N_.noise(x * 0.012 + 4.1, z * 0.012 - 8.7), n2 = N2_.noise(x * 0.045 + 3.3, z * 0.045);
  const double top = (1.15 + 0.80 * lane) * (1 + 0.45 * n1), foot = -1.2 + 0.9 * n2;   // (how high the bank stands, where it begins)
  double r = top * smoothstep(foot, foot + 5.5 + 2.5 * n1, d) * (1 - 0.55 * smoothstep(12, 30, d));
  if (d > -5 && d < 3) { const double w = (d + 1.9) / 1.1; r += 0.13 * std::exp(-w * w) * (0.6 + 0.4 * N2_.noise(x * 0.05, z * 0.05)); }
  // (here and there a big heap beside the run, where the snowcat has pushed the snow together or the wind has dropped it:
  // two to three metres high, ten to fifteen long; it starts outside the edge, so the run itself stays clear)
  if (d > 0.8 && d < 17) {
    const double m = smoothstep(0.30, 0.72, N2_.noise(x * 0.034 + 17.3, z * 0.034 - 4.9)), at = 6.0 + 1.5 * n1;
    r += m * (1.9 + 0.8 * n1) * smoothstep(0.8, at, d) * (1 - smoothstep(at + 0.5, at + 8.5, d));
  }
  if (d > 1) r += (n2 * 0.30 + N_.noise(x * 0.13, z * 0.13 + 6.1) * 0.10) * smoothstep(1, 7, d);
  r *= 1 - smoothstep(26, 36, d);
  const double pad = padInfluence(x, z);
  if (pad > 0) r *= 1 - pad;
  if (roadGap) r *= smoothstep(5.0, 11.0, roadGap(x, z));   // (no snow bed over a road that crosses the run)
  if (auto t = trodden_.find(cellKey(fl(x / 16), fl(z / 16))); t != trodden_.end())
    for (const dvec3& q : t->second) r *= smoothstep(q.z + 0.8, q.z + 5.5, std::hypot(x - q.x, z - q.y));
  const double v = std::sqrt(x * x + z * z);
  return r * smoothstep(VILLAGE_R * 1.2, VILLAGE_R * 2.0, v);
}
void World::treadSnow(double x, double z, double r) {
  const double R = r + 5.5;
  for (int i = fl((x - R) / 16); i <= fl((x + R) / 16); i++)
    for (int j = fl((z - R) / 16); j <= fl((z + R) / 16); j++) {
      auto& v = trodden_[cellKey(i, j)];
      bool have = false;
      for (const dvec3& q : v) have = have || (std::hypot(q.x - x, q.y - z) < 1.2 && q.z >= r - 0.3);
      if (!have) v.push_back({x, z, r});
    }
}

double World::height(double x, double z, double spacing) const {
  const double massif = ownLayers ? rangeWeight(x, z) : 0;
  if (massif >= 1) return rangeHeight(x, z, spacing);
  double h = baseHeight(x, z, spacing);
  auto it = padGrid_.find(cellKey(fl(x / 256), fl(z / 256)));
  if (it != padGrid_.end()) {
    for (int id : it->second) {
      const Pad& p = pads_[id];
      double d = std::hypot(x - p.x, z - p.z);
      if (d < p.r + p.blend) h = lerp(p.h, h, smoothstep(p.r, p.r + p.blend, d));
    }
  }
  if (spacing < 10) h += groomedRise(x, z);
  h = h + regionDelta(x, z) + village_.siteGround(x, z, cutDelta(x, z)) + village_.delta(x, z);
  if (massif > 0) h = lerp(h, rangeHeight(x, z, spacing), massif);
  double d = 0, y = 0;
  if (ownLayers && roadLevel && roadLevel(x, z, d, y) && d < 16.0) {
    // (the valley under a bridge and a tunnel's mountain stay as they are; a hillside higher than the road is cut back
    // to it, the more the higher it stands)
    const double off = h - y, out = 9.0 + clamp((off - 0.6) * 1.6, 0, 7);
    const double w = d >= out ? 0 : (1 - smoothstep(5.2, out, d)) * (off > 0 ? (off > 0.9 && overTunnel && overTunnel(x, z) ? 1 - smoothstep(0.9, 1.5, off) : 1) : 1 - smoothstep(0.9, 1.5, -off));
    if (w > 0) h += (y - 0.12 - h) * w;
  }
  if (ownLayers && laneLevel) h = laneLevel(x, z, h);
  if (ownLayers && railCut) h = railCut(x, z, h);
  if (!waySegs_.empty() && spacing < 10) {
    // (a trodden way: level across, the hillside cut back or filled up to it, a low bank of shovelled snow at its sides)
    double gap = 0, wy = 0;
    if (wayAt(x, z, gap, wy)) {
      const double w = 1 - smoothstep(0.0, clamp(1.6 + std::fabs(h - wy) * 1.5, 1.8, 7), std::max(gap, 0.0)), q = (gap - 1.3) / 0.9;
      h = lerp(h, wy, w) + 0.24 * std::exp(-q * q);
    }
  }
  if (!stationFloors_.empty()) h = stationGround(x, z, h);
  return village_.roadCut(x, z, h);
}

void World::addSnowWay(const std::vector<dvec3>& p, double half) {
  for (size_t i = 1; i < p.size(); i++) {
    const int id = int(waySegs_.size());
    waySegs_.push_back({p[i - 1], p[i], half});
    const double R = half + 8, x0 = std::min(p[i - 1].x, p[i].x) - R, x1 = std::max(p[i - 1].x, p[i].x) + R, z0 = std::min(p[i - 1].z, p[i].z) - R, z1 = std::max(p[i - 1].z, p[i].z) + R;
    for (int64_t a = fl(x0 / 16); a <= fl(x1 / 16); a++) for (int64_t b = fl(z0 / 16); b <= fl(z1 / 16); b++) wayGrid_[cellKey(a, b)].push_back(id);
  }
  for (auto& v : vcache_) v.key = INT64_MIN;
}

bool World::wayAt(double x, double z, double& gap, double& y) const {
  const auto it = wayGrid_.find(cellKey(fl(x / 16), fl(z / 16)));
  if (it == wayGrid_.end()) return false;
  gap = 1e9;
  for (int id : it->second) {
    const WaySeg& s = waySegs_[size_t(id)];
    const double ex = s.b.x - s.a.x, ez = s.b.z - s.a.z, t = clamp(((x - s.a.x) * ex + (z - s.a.z) * ez) / std::max(1e-9, ex * ex + ez * ez), 0, 1);
    const double d = std::hypot(s.a.x + ex * t - x, s.a.z + ez * t - z) - s.half;
    if (d < gap) { gap = d; y = s.a.y + (s.b.y - s.a.y) * t; }
  }
  return gap < 8;
}

double World::snowWayGap(double x, double z) const {
  double gap = 0, y = 0;
  return !waySegs_.empty() && wayAt(x, z, gap, y) ? gap : 1e9;
}

void World::addStationFloor(double x, double z, double yaw, double y, const glm::dvec4& pad) {
  const int id = int(stationFloors_.size());
  stationFloors_.push_back({x, z, std::cos(yaw), std::sin(yaw), y, pad});
  for (int64_t i = fl((x - 44) / 64); i <= fl((x + 44) / 64); i++)
    for (int64_t j = fl((z - 44) / 64); j <= fl((z + 44) / 64); j++) stationGrid_[cellKey(i, j)].push_back(id);
  for (auto& v : vcache_) v.key = INT64_MIN;
}

double World::stationGround(double x, double z, double h) const {
  const auto it = stationGrid_.find(cellKey(fl(x / 64), fl(z / 64)));
  if (it == stationGrid_.end()) return h;
  using namespace gondgeo;
  for (int id : it->second) {
    const StationFloor& f = stationFloors_[size_t(id)];
    const double dx = x - f.x, dz = z - f.z, a = dx * f.c - dz * f.s, b = dx * f.s + dz * f.c;
    if (f.pad.x < f.pad.y) {
      const double d = std::hypot(std::max({f.pad.x - a, a - f.pad.y, 0.0}), std::max({f.pad.z - b, b - f.pad.w, 0.0}));
      if (d < 7) h = lerp(h, f.y, 1 - smoothstep(0.0, clamp(2.5 + std::fabs(h - f.y) * 1.8, 2.5, 7), d));
      continue;
    }
    if (std::fabs(a) > 24 || b < -36 || b > 24) continue;
    // (up to just under the deck in the hall's back half, so that the ramp meets it; low where the cabins' trench is)
    const double top = f.y + DECK - 0.04, in = f.y + lerp(lerp(DECK - 0.05, DECK - 0.36, smoothstep(RAMP_Z, RAMP_Z + 2.4, b)), -0.03, smoothstep(-8.6, -6.6, b));
    const double side = std::max(std::fabs(a) - HALF_W - 0.5, 0.0), front = std::max(b - FRONT_Z - 0.9, 0.0), back = std::max(RAMP_Z - b, 0.0);
    double t = back > 0 ? top : in, w;
    if (back > 0) {   // the ramp: 4.5 m, longer where the hillside falls away or rises
      const double len = clamp(std::fabs(h - top) * 4.5, RAMP_Z - FOOT_Z, 15), k = clamp(back / len, 0, 1);
      w = (1 - (0.55 * k + 0.45 * k * k * (3 - 2 * k))) * (1 - smoothstep(0, clamp(1.6 + std::fabs(h - top) * 1.7, 1.6, 9), side));
    } else {
      const double d = std::hypot(side, front);
      w = 1 - smoothstep(0, clamp(2.0 + std::fabs(h - t) * 1.8, 2.0, 11), d);
    }
    h = lerp(h, t, w);
  }
  return h;
}

void World::setVillageRelief(bool on) {
  village_.reliefOn = on;
  for (auto& v : vcache_) v.key = INT64_MIN;
}

double World::meshHeight(double x, double z) {
  double fx = x * 0.5, fz = z * 0.5;
  double fi = std::floor(fx), fj = std::floor(fz), tx = fx - fi, tz = fz - fj;
  int64_t i = int64_t(fi), j = int64_t(fj);
  auto V = [&](int64_t a, int64_t b) {
    int64_t key = (a + 1048576) * 2097152 + (b + 1048576);
    VCache& c = vcache_[size_t((uint64_t(key) * 0x9E3779B97F4A7C15ull) >> 48)];
    if (c.key != key) { c.key = key; c.h = height(double(a) * 2, double(b) * 2); }
    return c.h;
  };
  double hb = V(i + 1, j), hc = V(i, j + 1);
  if (tx + tz <= 1) { double ha = V(i, j); return ha + (hb - ha) * tx + (hc - ha) * tz; }
  double hd = V(i + 1, j + 1);
  return hd + (hc - hd) * (1 - tx) + (hb - hd) * (1 - tz);
}

double SampledSurface::at(double x, double z) const {
  double fx = (x - x0) / step, fz = (z - z0) / step;
  if (fx < 0 || fz < 0 || fx > nx - 1 || fz > nz - 1) return std::nan("");
  int i = std::min(int(fx), nx - 2), j = std::min(int(fz), nz - 2);
  double tx = fx - i, tz = fz - j;
  auto v = [&](int a, int b) { return h[size_t(b) * size_t(nx) + size_t(a)]; };
  int16_t a = v(i, j), b = v(i + 1, j), c = v(i, j + 1), d = v(i + 1, j + 1);
  if (a == -32768 || b == -32768 || c == -32768 || d == -32768) {
    // at an edge: the nearest sample decides
    int16_t n = v(tx < 0.5 ? i : i + 1, tz < 0.5 ? j : j + 1);
    return n == -32768 ? std::nan("") : base + n * 0.01;
  }
  return base + ((a * (1 - tx) + b * tx) * (1 - tz) + (c * (1 - tx) + d * tx) * tz) * 0.01;
}

// ramps.js profile / sideCurve / makeRamp's surface.height (less the terrain)
double RampSurface::over(double px, double pz) const {
  if (px < minx || px > maxx || pz < minz || pz > maxz) return std::nan("");
  const double fx = std::sin(heading), fz = std::cos(heading), rx = fz, rz = -fx;
  const double dx = px - x, dz = pz - z, u = dx * fx + dz * fz, v = dx * rx + dz * rz;
  if (u < 0 || u > length) return std::nan("");
  double h;
  if (type == 0) h = R * (1 - std::cos(u / length * lip));
  else if (type == 1) { const double s = std::sin(3.141592653589793 * u / length); h = height * s * s; }
  else {
    const double down = length - upLen - deckLen;
    if (u < upLen) h = R * (1 - std::cos(u / upLen * lip));
    else if (u < upLen + deckLen) h = height;
    else { const double t = (u - upLen - deckLen) / down; h = height * (1 - t * t * (3 - 2 * t)); }
  }
  const double hw = width / 2, av = std::fabs(v);
  if (av > hw) {
    const double sw = shaped ? 0.5 + 1.0 * h : 0.6;
    if (av > hw + sw) return std::nan("");
    double t = std::min(1.0, std::max(0.0, (av - hw) / sw));
    h *= (1 - t) * (1 - t) * (1 - t) * (1 + 3 * t);
  }
  return h;
}

void World::addRamp(RampSurface r) {
  const int idx = int(ramps_.size());
  for (int64_t cx = int64_t(std::floor(r.minx / 64)); cx <= int64_t(std::floor(r.maxx / 64)); cx++)
    for (int64_t cz = int64_t(std::floor(r.minz / 64)); cz <= int64_t(std::floor(r.maxz / 64)); cz++)
      rampGrid_[(cx << 32) ^ (cz & 0xffffffff)].push_back(idx);
  ramps_.push_back(r);
}

void World::addSurface(SampledSurface s) {
  int idx = int(surfaces_.size());
  double x1 = s.x0 + (s.nx - 1) * s.step, z1 = s.z0 + (s.nz - 1) * s.step;
  for (int64_t cx = int64_t(std::floor(s.x0 / 64)); cx <= int64_t(std::floor(x1 / 64)); cx++)
    for (int64_t cz = int64_t(std::floor(s.z0 / 64)); cz <= int64_t(std::floor(z1 / 64)); cz++)
      surfGrid_[(cx << 32) ^ (cz & 0xffffffff)].push_back(idx);
  surfaces_.push_back(std::move(s));
}

double World::standHeight(double x, double z, double yHint) {
  double h = groundHeight(x, z, yHint);
  if (floorOver) { const double f = floorOver(x, z, yHint > 1e8 ? h + 0.42 : std::max(yHint, h) + 0.42); if (!std::isnan(f) && f > h) h = f; }
  return h;
}

double World::groundHeight(double x, double z, double yHint) {
  if (!cabinFloors.empty())
    for (const CabinFloor& f : cabinFloors) {
      const double dx = x - f.x, dz = z - f.z, a = dx * f.c - dz * f.s, b = dx * f.s + dz * f.c;
      if (a < -1.42 || a > 1.02 || std::fabs(b) > 1.25 || f.y > yHint + 0.6) continue;
      if (a > -1.12) return f.y;
      if (std::fabs(b) < 0.68) return f.y - 0.34 * (1 - smoothstep(-1.42, -1.12, a));   // (over the sill)
    }
  double h = village_.yardFloor(x, z, meshHeight(x, z));
  if (roadSurface) { double r = roadSurface(x, z, h, yHint); if (!std::isnan(r)) h = r; }
  if (bankOver) h += bankOver(x, z);
  for (auto& q : decks_) { double d = q.f(x, z); if (!std::isnan(d) && d > h && d <= yHint + q.reach) h = d; }
  if (!ramps_.empty()) {
    auto rt = rampGrid_.find((int64_t(std::floor(x / 64)) << 32) ^ (int64_t(std::floor(z / 64)) & 0xffffffff));
    if (rt != rampGrid_.end())
      for (int i : rt->second) {
        const double o = ramps_[size_t(i)].over(x, z);
        if (std::isnan(o)) continue;
        const double d = meshHeight(x, z) + o;   // (the 2 m physics surface: the JS world.height to cm, the cuts and the course tiles exact at its vertices)
        if (d > h && d <= yHint + 0.6) h = d;
      }
  }
  if (surfaces_.empty()) return h;
  int64_t cx = int64_t(std::floor(x / 64)), cz = int64_t(std::floor(z / 64));
  auto it = surfGrid_.find((cx << 32) ^ (cz & 0xffffffff));
  if (it == surfGrid_.end()) return h;
  for (int i : it->second) {
    double hs = surfaces_[size_t(i)].at(x, z);
    if (!std::isnan(hs) && hs > h && hs <= yHint + 0.6) h = hs;
  }
  return h;
}

vec3 World::groundNormal(double x, double z, double yHint) {
  const double e = 0.35;
  double hx = groundHeight(x + e, z, yHint) - groundHeight(x - e, z, yHint);
  double hz = groundHeight(x, z + e, yHint) - groundHeight(x, z - e, yHint);
  return glm::normalize(vec3(float(-hx), float(2 * e), float(-hz)));
}

CorridorHit World::corridorAt(double x, double z) const { return nearestRun(x, z, false); }

void World::addLane(const std::vector<dvec3>& P) {
  for (size_t i = 0; i + 1 < P.size(); i++) {
    const LaneSeg s{P[i].x, P[i].y, P[i + 1].x, P[i + 1].y, P[i].z, P[i + 1].z};
    const int id = int(laneSegs_.size());
    laneSegs_.push_back(s);
    const double r = std::max(s.wa, s.wb) + 40;
    for (int cx = fl((std::min(s.ax, s.bx) - r) / 64); cx <= fl((std::max(s.ax, s.bx) + r) / 64); cx++)
      for (int cz = fl((std::min(s.az, s.bz) - r) / 64); cz <= fl((std::max(s.az, s.bz) + r) / 64); cz++) laneGrid_[cellKey(cx, cz)].push_back(id);
  }
}
static double laneDist(const LaneSeg& s, double x, double z, double* w = nullptr) {
  const double ex = s.bx - s.ax, ez = s.bz - s.az, l2 = std::max(1e-9, ex * ex + ez * ez), t = clamp(((x - s.ax) * ex + (z - s.az) * ez) / l2, 0, 1), half = s.wa + (s.wb - s.wa) * t;
  if (w) *w = half;
  return std::hypot(s.ax + ex * t - x, s.az + ez * t - z) - half;
}
double World::laneAt(double x, double z) const {
  double d = 1e9;
  if (auto it = laneGrid_.find(cellKey(fl(x / 64), fl(z / 64))); it != laneGrid_.end()) for (int id : it->second) d = std::min(d, laneDist(laneSegs_[size_t(id)], x, z));
  return d;
}
double World::fieldAt(double x, double z) const {
  double d = 1e9;
  if (auto it = fieldGrid_.find(cellKey(fl(x / 64), fl(z / 64))); it != fieldGrid_.end()) for (int id : it->second) { const CorridorSeg& s = corridors_[size_t(id)]; d = std::min(d, std::hypot(s.ax - x, s.az - z) - s.w); }
  return d;
}
CorridorHit World::runAt(double x, double z) const {
  CorridorHit out = nearestRun(x, z, true);
  const auto it = laneGrid_.find(cellKey(fl(x / 64), fl(z / 64)));
  if (it == laneGrid_.end()) return out;
  // (what lies round this place, to see whether it is only a thin strip between two of them)
  struct Side { double d, x, z; bool lane; };
  Side near[32]; int n = 0;
  constexpr double GAP = 16.0;   // (strips narrower than this are combed over by and by, under 5 m altogether: gently, or the 2 m grid makes steps of it)
  auto beside = [&](double d, double px, double pz, bool lane) {
    if (d < -3.6 || d > GAP + 4 || n >= 32) return;   // (just inside one of them too: the strip's width counts, not where in it you are)
    const double l = std::max(1e-6, std::hypot(px, pz));
    near[n++] = {d, px / l, pz / l, lane};
  };
  for (int id : it->second) {
    const LaneSeg& s = laneSegs_[size_t(id)];
    double w = 0; const double d = laneDist(s, x, z, &w);
    if (d < GAP + 4) {
      const double ex = s.bx - s.ax, ez = s.bz - s.az, t = clamp(((x - s.ax) * ex + (z - s.az) * ez) / std::max(1e-9, ex * ex + ez * ez), 0, 1);
      beside(d, s.ax + ex * t - x, s.az + ez * t - z, true);
    }
    if (d >= out.d && !(out.kind == CorridorKind::Lift && d < 3)) continue;
    const double ex = s.bx - s.ax, ez = s.bz - s.az, il = 1 / std::max(1e-6, std::hypot(ex, ez));
    out = CorridorHit{};
    out.d = d; out.kind = CorridorKind::Piste; out.any = true; out.groomed = true; out.w = w; out.dx = ex * il; out.dz = ez * il;
    out.lat = (ex * (s.az - z) - ez * (s.ax - x)) * il;
  }
  if (n > 0 && out.d > -3 && out.d < GAP) {
    if (auto c = corridorGrid_.find(cellKey(fl(x / 64), fl(z / 64))); c != corridorGrid_.end()) for (int id : c->second) {
      const CorridorSeg& s = corridors_[size_t(id)];
      if (s.field || s.kind == CorridorKind::Lift) continue;
      const double ex = s.bx - s.ax, ez = s.bz - s.az, t = clamp(((x - s.ax) * ex + (z - s.az) * ez) / std::max(1e-9, ex * ex + ez * ez), 0, 1);
      const double px = s.ax + ex * t - x, pz = s.az + ez * t - z;
      beside(std::hypot(px, pz) - s.w, px, pz, false);
    }
    double most = 0;
    for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) {
      if (!near[i].lane && !near[j].lane) continue;
      const double gap = near[i].d + near[j].d;
      if (gap >= GAP) continue;
      const double facing = -(near[i].x * near[j].x + near[i].z * near[j].z);   // (1: one on each side)
      most = std::max(most, (1 - smoothstep(5, GAP, gap)) * smoothstep(-0.2, 0.8, facing) * (gap / 2 + 3.2));
    }
    out.d -= most;
  }
  return out;
}

CorridorHit World::nearestRun(double x, double z, bool combed) const {
  CorridorHit runs;
  auto it = corridorGrid_.find(cellKey(fl(x / 64), fl(z / 64)));
  if (it == corridorGrid_.end()) return runs;
  CorridorHit line;   // (the strip under a lift's rope: a run or a lane that leads through it is combed all the same)
  for (int id : it->second) {
    const CorridorSeg& s = corridors_[id];
    if (combed && s.field) continue;
    CorridorHit& out = combed && s.kind == CorridorKind::Lift ? line : runs;
    double ex = s.bx - s.ax, ez = s.bz - s.az;
    double l2 = ex * ex + ez * ez;
    if (l2 == 0) l2 = 1;
    double t = clamp(((x - s.ax) * ex + (z - s.az) * ez) / l2, 0, 1);
    double px = s.ax + ex * t - x, pz = s.az + ez * t - z;
    double d = std::sqrt(px * px + pz * pz) - s.w;
    if (d < out.d) {
      out.d = d; out.kind = s.kind; out.any = true; out.w = s.w;
      double il = 1 / std::sqrt(l2);
      out.dx = ex * il; out.dz = ez * il;
      out.lat = (ex * (s.az - z) - ez * (s.ax - x)) * il;
      out.groomed = s.kind != CorridorKind::Lift;
    }
  }
  CorridorHit& out = line.any && runs.d > 3 && line.d < runs.d ? line : runs;
  if (auto is = islandGrid_.find(cellKey(fl(x / 64), fl(z / 64))); ownLayers && is != islandGrid_.end() && out.any && out.kind == CorridorKind::Piste)
    for (int id : is->second) out.d = islandDist(islands_[size_t(id)], x, z, out.d, &out.island);
  return out;
}

// the run's edge with an island in it: the run opens a little to pass it on both sides, the lens itself is wood
static double islandDist(const RunIsland& i, double x, double z, double d, bool* in) {
  const double ox = x - i.x, oz = z - i.z, a = std::fabs(ox * i.dx + oz * i.dz), b = std::fabs(ox * i.dz - oz * i.dx);
  if (a > i.L + 34 || b > i.H + 40) return d;
  const double open = 1 - smoothstep(i.L * 0.7, i.L + 34, a);
  if (open > 0) d = std::min(d, std::max(b - i.H * open, a - i.L - 34));
  const double sd = a < i.L ? b - i.B * (1 - (a / i.L) * (a / i.L)) : std::hypot(a - i.L, b);
  if (sd < 0 && in) *in = true;
  return std::max(d, sd < 0 ? -sd * 1.6 : -sd);
}

// Where a run splits: every 350 to 650 m along it, where it is straight enough, wide enough, and clear of other runs,
// lifts, courses, stations, roads and the village.
void World::planIslands() {
  islands_.clear(); islandGrid_.clear();
  // (the pieces come in no order: each run is put together again from its pieces' ends)
  auto key = [](double x, double z) { return std::tuple<long, long, int>(std::lround(x * 20), std::lround(z * 20), 0); };
  std::map<std::tuple<long, long, int>, size_t> from;
  std::set<std::tuple<long, long, int>> ends;
  for (size_t i = 0; i < corridors_.size(); i++) {
    const CorridorSeg& c = corridors_[i];
    if (c.kind == CorridorKind::Piste && c.w > 8.5) { from[key(c.ax, c.az)] = i; ends.insert(key(c.bx, c.bz)); }
  }
  for (const auto& [k0, first] : from) {
    if (ends.count(k0)) continue;
    std::vector<size_t> run{first};
    std::set<size_t> own{first};
    for (;;) {
      const CorridorSeg& c = corridors_[run.back()];
      auto nx = from.find(key(c.bx, c.bz));
      if (nx == from.end() || !own.insert(nx->second).second) break;
      run.push_back(nx->second);
    }
    const CorridorSeg& f = corridors_[first];
    if (run.size() > 10) {
      std::vector<double> S(1, 0);
      for (size_t i : run) S.push_back(S.back() + std::hypot(corridors_[i].bx - corridors_[i].ax, corridors_[i].bz - corridors_[i].az));
      auto at = [&](double s) {
        size_t k = size_t(std::upper_bound(S.begin(), S.end(), s) - S.begin()); k = std::clamp<size_t>(k, 1, S.size() - 1);
        const CorridorSeg& c = corridors_[run[k - 1]]; const double t = (s - S[k - 1]) / std::max(1e-6, S[k] - S[k - 1]);
        return std::pair<double, double>(c.ax + (c.bx - c.ax) * t, c.az + (c.bz - c.az) * t);
      };
      for (double s = 160 + 200 * hash2(int(f.ax), int(f.az), 31); s < S.back() - 160;) {
        const auto [cx, cz] = at(s);
        auto wide = [&](double q) { const size_t k = std::clamp<size_t>(size_t(std::upper_bound(S.begin(), S.end(), q) - S.begin()), 1, S.size() - 1); return corridors_[run[k - 1]].w; };
        const double L = 32 + 24 * hash2(int(cx), int(cz), 32), fw = std::min({wide(s - L), wide(s), wide(s + L)});
        if (fw < 14.5) { s += 45; continue; }   // (never in a lane)
        const double B = std::min(3.2 + 2.6 * hash2(int(cx), int(cz), 33), fw - 8.2), H = std::min(fw - 0.4, B + 9.5);
        const auto [ax, az] = at(s - L); const auto [bx, bz] = at(s + L);
        const double l = std::hypot(bx - ax, bz - az), dx = (bx - ax) / l, dz = (bz - az) / l;
        bool ok = l > 1.94 * L && std::fabs((cx - ax) * dz - (cz - az) * dx) < 2.6 && std::hypot(cx, cz) > 420;
        for (int e = -2; ok && e <= 2; e++) {
          const double qx = cx + dx * L * e * 0.6, qz = cz + dz * L * e * 0.6;
          if (padInfluence(qx, qz) > 0 || nearPad(qx, qz) || inRegion(qx, qz)) ok = false;
          auto it = corridorGrid_.find(cellKey(fl(qx / 64), fl(qz / 64)));
          if (ok && it != corridorGrid_.end())
            for (int id : it->second) {
              if (own.count(size_t(id))) continue;
              const CorridorSeg& c = corridors_[size_t(id)];
              if (c.kind == CorridorKind::Lift && c.w <= 1.7) continue;   // (the nets' own strips)
              const double ex = c.bx - c.ax, ez = c.bz - c.az, t = clamp(((qx - c.ax) * ex + (qz - c.az) * ez) / std::max(1e-9, ex * ex + ez * ez), 0, 1);
              if (std::hypot(c.ax + ex * t - qx, c.az + ez * t - qz) < c.w + fw + 4) { ok = false; break; }
            }
        }
        if (!ok) { s += 45; continue; }
        const int id = int(islands_.size());
        islands_.push_back({cx, cz, dx, dz, L, B, H});
        for (int gx = fl((cx - L - 75) / 64); gx <= fl((cx + L + 75) / 64); gx++)
          for (int gz = fl((cz - L - 75) / 64); gz <= fl((cz + L + 75) / 64); gz++) islandGrid_[cellKey(gx, gz)].push_back(id);
        s += 350 + 300 * hash2(int(cx), int(cz), 34);
      }
    }
  }
  SL_INFO("world: %zu runs split round trees", islands_.size());
  if (std::getenv("SKI_LEGACY_ISLANDS")) for (const RunIsland& i : islands_) SL_INFO("  island %.0f %.0f dir %.2f %.2f L %.0f B %.1f", i.x, i.z, i.dx, i.dz, i.L, i.B);
}

double World::padInfluence(double x, double z) const {
  auto it = padGrid_.find(cellKey(fl(x / 256), fl(z / 256)));
  if (it == padGrid_.end()) return 0;
  double m = 0;
  for (int id : it->second) {
    const Pad& p = pads_[id];
    double d = std::hypot(x - p.x, z - p.z);
    if (d < p.r + p.blend) m = std::max(m, 1 - smoothstep(p.r, p.r + p.blend, d));
  }
  return m;
}

bool World::nearPad(double x, double z) const {
  auto it = padGrid_.find(cellKey(fl(x / 256), fl(z / 256)));
  if (it == padGrid_.end()) return false;
  for (int id : it->second) {
    const Pad& p = pads_[id];
    if (std::hypot(x - p.x, z - p.z) < p.r + p.blend * 0.6) return true;
  }
  return false;
}

double World::forest(double x, double z, double h, double slope) const {
  // a course's region: its own forest (exported on the region tiles' 8 m grid)
  // (the native game's race courses lie in the same closed woods as every other run, groves() below: the regions' own
  // forest was an even sprinkle of single trees with grey holes, on every hillside round a race)
  if (ownLayers && inRegion(x, z)) return 0;
  if (!regs_.empty()) {
    double tw = double(regCell_ * regTile_);
    int tx = fl(x / tw), tz = fl(z / tw);
    auto it = regs_.find(cellKey(tx, tz));
    if (it != regs_.end()) {
      const RegTile& t = it->second;
      double fx = (x - tx * tw) / regCell_, fz = (z - tz * tw) / regCell_;
      int i = std::min(regTile_ - 1, fl(fx)), j = std::min(regTile_ - 1, fl(fz)), S1 = regTile_ + 1;
      uint8_t a = t.f[size_t(j * S1 + i)], b = t.f[size_t(j * S1 + i + 1)], c = t.f[size_t((j + 1) * S1 + i)], d = t.f[size_t((j + 1) * S1 + i + 1)];
      if (a != 255 && b != 255 && c != 255 && d != 255) {
        double ax = fx - i, az = fz - j;
        return thinned(x, z, ((a + (b - a) * ax) * (1 - az) + (c + (d - c) * ax) * az) / 254.0);
      }
    }
  }
  double n = N2_.fbm(x * 0.0022 + 40, z * 0.0022 - 17, 3) * 0.5 + 0.5;
  double tl = 520 + N_.noise(x * 0.001, z * 0.001) * 90;
  if (ownLayers) tl += N_.noise(x * 0.0041 + 7, z * 0.0041) * 80 + N2_.noise(x * 0.013, z * 0.013 + 4) * 45;   // (the tree line runs up the ribs and back down the gullies)
  double alt = 1 - smoothstep(tl - 120, tl, h);
  // (as in the Alps: the valley floors are meadows, their steep sides are wooded, up to where only rock holds)
  // (--verify-heights, ownLayers off: world.js's sparser rule)
  double steep = ownLayers ? 1 - smoothstep(1.0, 1.45, slope) : 1 - smoothstep(0.7, 1.1, slope);
  double nearVillage = smoothstep(VILLAGE_R * 0.9, VILLAGE_R * 1.6, std::hypot(x, z));
  return thinned(x, z, clamp((n - 0.38 + (ownLayers ? 0.30 * smoothstep(0.26, 0.6, slope) : 0)) * 2.6, 0, 1) * alt * steep * nearVillage);
}

// the woods the pistes are cut through: a belt of spruces along both sides of a run, thick in places and open in others,
// up to well above the free forest's tree line, so a run is a lane between trees and not a bare white field
double World::groves(double x, double z, double h, double slope, const CorridorHit& c) const {
  if (!ownLayers) return 0;
  if (c.island) return 0.98;
  // (away from the runs the wood is the dark foot of white mountains, as in the owner's photo: there it ends 450 m lower)
  double wild = 0;
  if (rangeNear_.n > 8) {
    const Range& R = std::max(std::fabs(x), std::fabs(z)) < RANGE_NEAR - 24 ? rangeNear_ : rangeFar_;
    const int i = clamp(fl((folded(x) - R.x0) / R.cell + 0.5), 0, R.n - 1), j = clamp(fl((folded(z) - R.x0) / R.cell + 0.5), 0, R.n - 1);
    wild = smoothstep(70, 250, R.v[(size_t(j) * size_t(R.n) + size_t(i)) * 2 + 1]);
  }
  const double tl = 1230 - 450 * wild + N_.noise(x * 0.002, z * 0.002) * 150 + N_.noise(x * 0.0061 + 7, z * 0.0061) * 95 + N2_.noise(x * 0.017, z * 0.017 + 4) * 50 - 950 * (1 - wild) * smoothstep(6500, 9000, z), alt = 1 - 0.30 * smoothstep(tl - 480, tl - 220, h) - 0.70 * smoothstep(tl - 220, tl, h);
  const double steep = 1 - smoothstep(0.85, 1.35, slope), village = smoothstep(VILLAGE_R * 0.9, VILLAGE_R * 1.35, std::hypot(x, z));
  if (alt * steep * village <= 0) return 0;
  // the hillsides' own woods: whole flanks dark with spruce, broken by clearings and avalanche lanes, thinning towards
  // the tree line
  double g = 0;
  {
    const double m = N2_.fbm(x * 0.0019 + 71, z * 0.0019 - 23, 3) * 0.5 + 0.5, lane = N_.noise(x * 0.011 + 9, z * 0.011) * 0.5 + 0.5;
    // (the user's own picture of the Alps: the hills in front of the white range are wooded all over, one dark mass)
    g = smoothstep(0.27 - 0.09 * wild, 0.40 - 0.06 * wild, m) * (0.6 + 0.4 * smoothstep(0.20, 0.38, lane)) * (0.55 + 0.45 * smoothstep(0.04, 0.16, slope)) * 0.96;   // (as on the Bavarian and Tyrolean mountains: closed spruce forest, the runs are lanes cut into it)
  }
  if (c.any && c.kind == CorridorKind::Lift) {
    // (the lift line's own lane: cut just wide enough for the cabins, its edge in and out as the wood has grown back;
    // the user, of the broad straight strip up the mountain: "looks unrealistic")
    const double in = 1.5 + 9 * smoothstep(0.35, 0.75, N_.noise(x * 0.021 + 5, z * 0.021 - 3) * 0.5 + 0.5);
    g = std::max(g, 0.9 * (1 - smoothstep(20, 40, c.d)) * smoothstep(0.24, 0.36, N2_.fbm(x * 0.006 + 31, z * 0.006, 2) * 0.5 + 0.5)) * (underLift ? 1.0 : smoothstep(in - 1.5, in + 2.5, c.d));
    // (as today's gondolas are built: high over the tree tops, the wood goes on underneath)
  }
  if (c.any && c.kind != CorridorKind::Lift && c.d <= 95) {
    const double n = N2_.fbm(x * 0.009 + 11, z * 0.009 + 5, 2) * 0.5 + 0.5, w = 45 + 60 * n;
    g = std::max(g, (1 - smoothstep(w * 0.55, w, c.d)) * smoothstep(0.20, 0.38, n) * 0.96);
    // (the user: "the trees act like barriers") along a lane they stand close on both sides, whatever grows further off
    if ((c.kind == CorridorKind::Piste && c.w > 8 && c.w < 16) || (c.kind == CorridorKind::Race && c.w < 16)) g = std::max(g, (1 - smoothstep(12, 16, c.w)) * (1 - smoothstep(24, 46, c.d)));
  }
  return thinned(x, z, g * alt * steep * village);
}

double World::thinned(double x, double z, double f) const {
  for (const ForestCut& c : forestCuts)
    if (x >= c.bmin.x && x <= c.bmax.x && z >= c.bmin.y && z <= c.bmax.y) f = c.fn(x, z, f);
  return f;
}

} // namespace sl
