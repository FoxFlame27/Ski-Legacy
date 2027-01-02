#include "engine/shadow_shell.h"
#include "game/head_lamp.h"
#include "game/game.h"
#include "game/auto_in.h"
#include "game/autointest.h"
#include "game/sinktest.h"
#include "game/falltest.h"
#include "game/railtest.h"
#include "game/build_test.h"
#include "game/shove_test.h"
#include "game/speedtest.h"
#include "game/traincam_test.h"
#include "game/gotest.h"
#include "game/to_piste.h"
#include "game/hittest.h"
#include "game/bot_rescue.h"
#include "game/mp_contact.h"
#include "game/mp_rails.h"
#include "game/people_bump.h"
#include "game/pageexport.h"
#include "game/peaktest.h"
#include "game/snowtest.h"
#include "game/standcheck.h"
#include "game/breakfx.h"
#include "game/crash_fx.h"
#include "game/treefx.h"

#include "core/assets_path.h"
#include "core/input.h"
#include "core/jobs.h"
#include "core/noise.h"
#include "core/crash_log.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/tex_stream.h"
#include "engine/audio.h"
#include "engine/dynres.h"
#include "engine/frame_pace.h"
#include "engine/quality.h"
#include "engine/renderer.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "player/body_check.h"
#include "player/player.h"
#include "player/skier_rig.h"
#include "world/screen_spot.h"
#include "world/resort.h"
#include "world/rail_sweep.h"
#include "world/rail_signs.h"
#include "world/lift_lanes.h"
#include "world/change_signs.h"
#include "world/way_signs.h"
#include "world/transport.h"
#include "game/buses.h"
#include "game/drive.h"
#include "game/cartest.h"
#include "game/road_ride.h"
#include "game/wrecktest.h"
#include "game/traffic.h"
#include "game/tow_truck.h"
#include "game/train_walk.h"
#include "game/trains.h"
#include "game/economy.h"
#include "game/hud.h"
#include "game/intro.h"
#include "game/transition.h"
#include "game/menus.h"
#include "game/carconfigui.h"
#include "game/popups.h"
#include "game/ui_widgets.h"
#include "game/shopui.h"
#include "game/trailmap.h"
#include "game/looktest.h"
#include "game/shop_test.h"
#include "game/uikit.h"
#include "game/uionly.h"
#include "game/uitest.h"
#include "game/play.h"
#include "game/play_data.h"
#include "game/people.h"
#include "game/shapes.h"
#include "game/weather.h"
#include "game/adminpanel.h"
#include "world/clouds.h"
#include "world/groundmap.h"
#include "game/interiors.h"
#include "engine/beside.h"
#include "game/outfitshop.h"
#include "game/shoproom.h"
#include "game/werkstatt.h"
#include "game/window_view.h"
#include "game/presentation.h"
#include "game/railclear.h"
#include "game/villagecheck.h"
#include "game/races.h"
#include "game/race_course.h"
#include "world/ski_bridges.h"
#include "world/village_ends.h"
#include "world/viaducts.h"
#include "game/jobs.h"
#include "game/road_hits.h"
#include "game/heli.h"
#include "game/lift_board.h"
#include "game/lift_crowd.h"
#include "game/hospital_ward.h"
#include "game/chalets.h"
#include "game/snowmobile.h"
#include "game/mp_session.h"
#include "game/mp_live.h"
#include "game/mp_view.h"
#include "game/scenefx.h"
#include "game/showroom.h"
#include "game/shop_walk.h"
#include "game/live_screens.h"
#include "net/websocket.h"
#include "core/prompts.h"
#include "core/perf.h"
#include "core/hitch.h"
#include "engine/ui.h"
#include "world/scenery.h"
#include "world/plough_banks.h"
#include "world/snow_drifts.h"
#include "world/village_paving.h"
#include "world/piste_edges.h"
#include "world/snowtrails.h"
#include "world/terrain.h"
#include "world/drag_lifts.h"
#include "world/night_run.h"
#include "world/world.h"

#include <fstream>
#include <nlohmann/json.hpp>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <sstream>
#include <thread>
#include <set>
#include <unordered_map>

namespace sl {

namespace {
constexpr double STEP = 1.0 / 120.0;   // simulation tick (player.js SUBSTEP)
constexpr double ALT0 = 1245;          // village altitude above sea level (signs)

// (JS x.toFixed(1)) one decimal from the double's exact value, a tie going away from zero ('-': not finite)
std::string jsFixed1(double x) {
  if (!std::isfinite(x)) return "-";
  const double a = std::fabs(x), q = a * 4;
  char b[64];
  // the only exact ties at one decimal are .25 / .75 (k/20 is a binary fraction only for odd k = 5m): printf rounds
  // those to even, JS up
  if (q == std::floor(q) && std::fmod(q, 2) == 1 && a < 1e15) std::snprintf(b, sizeof b, "%s%.1f", x < 0 ? "-" : "", (std::floor(a * 10) + 1) / 10);
  else std::snprintf(b, sizeof b, "%.1f", x);
  return x == 0 ? std::string("0.0") : std::string(b);   // (-0: "0.0" in JS; -0.01 is "-0.0" in both)
}
// (JS String(x)) the shortest decimal that reads back as x
std::string jsNum(double x) {
  if (!std::isfinite(x)) return std::isnan(x) ? "NaN" : x > 0 ? "Infinity" : "-Infinity";
  char b[64];
  if (x == std::floor(x) && std::fabs(x) < 1e21) { std::snprintf(b, sizeof b, "%.0f", x); return x == 0 ? "0" : b; }
  for (int p = 1; p <= 17; p++) { std::snprintf(b, sizeof b, "%.*g", p, x); if (std::strtod(b, nullptr) == x) break; }
  return b;
}
// (transit.js fingerprint) this game version's timetables, sent with the login: the same parts string as the web
// game from the same timetables (railway, Express, ski buses, lifts), then the same FNV-1a hash; a JS player sees a
// warning when a player in the world has another one. A subsystem that isn't loaded leaves its part out (as there).
std::string transitParts(const Railway& railway, const Express& express, const BusLine& buses, const Transport& transport, Lifts& lifts) {
  std::vector<std::string> parts;
  const std::string sep = ":";
  if (transport.rail.ok) {
    double u0 = 0, dur = 0;
    parts.push_back("r" + std::to_string(railway.trainCount()) + sep + std::to_string(railway.seatCount()) + sep +
                    (railway.windowAt("tal", true, u0, dur) ? jsFixed1(u0) + "/" + jsFixed1(dur) : std::string("-")));
  }
  if (express.trainCount() > 0) {
    const int per = transport.rail.seats.empty() ? 48 : int(transport.rail.seats.size());   // (Express::seatWorld: 4 cars of the railway's seats)
    parts.push_back("x" + std::to_string(express.trainCount()) + sep + std::to_string(per * 4) + sep + jsFixed1(express.loopOf(1)) + sep + jsFixed1(express.loopOf(-1)));
  }
  if (transport.fleet.ok && !transport.fleet.buses.empty()) {
    std::string b = "b" + std::to_string(buses.seatCount()) + sep;
    for (size_t i = 0; i < transport.fleet.buses.size(); i++) b += (i ? "," : "") + jsFixed1(transport.fleet.buses[i].cycle) + "+" + jsFixed1(transport.fleet.buses[i].phase);
    parts.push_back(b);
  }
  {
    std::string l = "l";
    for (size_t i = 0; i < lifts.lines().size(); i++) { const LiftLine& L = lifts.lines()[i]; l += (i ? "," : "") + jsFixed1(L.L) + sep + std::to_string(L.s.size()) + sep + jsNum(L.cfg.speed); }
    parts.push_back(l);
  }
  std::string s;
  for (size_t i = 0; i < parts.size(); i++) s += (i ? "|" : "") + parts[i];
  return s;
}
std::string transitHash(const std::string& s) {
  uint32_t h = 0x811c9dc5u;
  for (unsigned char c : s) { h ^= c; h *= 0x01000193u; }   // (the parts are ASCII: charCodeAt == the byte)
  char b[16];
  std::snprintf(b, sizeof b, "%08x", h);
  return b;
}

struct Piste { std::string name; int diff = 0, number = 0; std::string peak; std::vector<dvec2> pts; };   // (number: its sign's, as on the trail map)

std::vector<Piste> loadPistes(platform::Platform& p, const AssetPaths& paths) {
  std::vector<Piste> out;
  std::vector<uint8_t> b;
  if (!paths.readData(p, "world.json", b)) return out;
  auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
  if (j.is_discarded()) return out;
  leadVillageRuns(j);
  for (auto& q : j["layout"]["pistes"]) {
    Piste ps;
    ps.name = q["name"]; ps.diff = q["diff"]; ps.number = q.contains("number") && q["number"].is_number() ? q["number"].get<int>() : int(out.size()) + 1;
    ps.peak = q["peak"].is_string() ? q["peak"].get<std::string>() : "";
    for (auto& pt : q["pts"]) ps.pts.push_back(dvec2(pt[0].get<double>(), pt[1].get<double>()));
    out.push_back(std::move(ps));
  }
  return out;
}


int verifyHeights(platform::Platform& p, const AssetPaths& paths, World& world) {
  std::vector<uint8_t> b;
  if (!paths.readData(p, "world.json", b)) return 2;
  auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
  // (the native village's relief, world/village.h, is the C++ game's own on purpose: the JS terrain is compared
  // without it; the reference points it covers are counted)
  int nVillage = 0;
  for (auto& r : j["refs"]) if (world.village().inRelief(r[0].get<double>(), r[1].get<double>())) nVillage++;
  if (const char* q = std::getenv("SKI_LEGACY_HRECT")) {   // (dev: "file,x0,z0,step,nx,nz;...": the game's own ground, the lanes and the woods, for native/tools/races)
    std::string all = q;
    for (size_t a = 0; a < all.size();) {
      const size_t e = std::min(all.find(';', a), all.size()), c = all.find(',', a);
      double x0 = 0, z0 = 0, st = 2; int nx = 0, nz = 0;
      if (c < e && std::sscanf(all.c_str() + c + 1, "%lf,%lf,%lf,%d,%d", &x0, &z0, &st, &nx, &nz) == 5) {
        std::vector<float> o(size_t(nx) * size_t(nz) * 3);
        for (int jz = 0; jz < nz; jz++) for (int ix = 0; ix < nx; ix++) {
          const double x = x0 + ix * st, z = z0 + jz * st, h = world.height(x, z), sl = std::hypot(world.height(x + 1, z) - h, world.height(x, z + 1) - h);
          const CorridorHit k = world.corridorAt(x, z);
          const size_t w = (size_t(jz) * size_t(nx) + size_t(ix)) * 3;
          o[w] = float(h); o[w + 1] = k.any && k.kind != CorridorKind::Lift ? float(k.d) : 1e9f; o[w + 2] = float(std::max(world.forest(x, z, h, sl), world.groves(x, z, h, sl, k)));
        }
        if (FILE* f = std::fopen(all.substr(a, c - a).c_str(), "wb")) { std::fwrite(o.data(), 4, o.size(), f); std::fclose(f); }
      }
      a = e + 1;
    }
    return 0;
  }
  if (const char* q = std::getenv("SKI_LEGACY_LANES")) {   // (dev: "file,x0,z0,step,nx,nz": what lane each place belongs to, for the groomed snow's edges)
    LiftLanes::lay(world);
    char name[400] = {}; double x0 = 0, z0 = 0, st = 1; int nx = 0, nz = 0;
    if (std::sscanf(q, "%399[^,],%lf,%lf,%lf,%d,%d", name, &x0, &z0, &st, &nx, &nz) == 6) {
      std::vector<float> o;
      for (int jz = 0; jz < nz; jz++) for (int ix = 0; ix < nx; ix++) {
        const double x = x0 + ix * st, z = z0 + jz * st;
        const CorridorHit k = world.runAt(x, z), c = world.corridorAt(x, z);
        for (double v : {k.any ? k.d : 99.0, k.groomed ? 1.0 : 0.0, c.any ? c.d : 99.0, c.groomed ? 1.0 : 0.0, world.laneAt(x, z), world.padInfluence(x, z), world.fieldAt(x, z), world.height(x, z)}) o.push_back(float(v));
      }
      if (FILE* f = std::fopen(name, "wb")) { std::fwrite(o.data(), 4, o.size(), f); std::fclose(f); }
    }
    return 0;
  }
  world.raceLanes(false);
  world.ownLayers = false;   // (as the village's relief: the snow's levels, the split runs and the lanes' trees are this version's own)
  world.setVillageRelief(false);
  if (const char* q = std::getenv("SKI_LEGACY_HDUMP")) {   // (dev: "file,x0,cell,n": the ground as float grids for native/tools/massif: base, height, what the cuts and the courses change, how far a run is, pads)
    std::string s = q; double x0 = 0, cell = 16; int n = 0;
    const size_t c = s.find(',');
    if (c != std::string::npos && std::sscanf(s.c_str() + c + 1, "%lf,%lf,%d", &x0, &cell, &n) == 3 && n > 0) {
      const size_t N = size_t(n) * size_t(n);
      std::vector<float> o(N * 6);
      std::vector<std::thread> T;
      std::atomic<int> row{0};
      for (int k = 0; k < 3; k++) T.emplace_back([&world, &o, &row, n, N, x0, cell] {
        for (int j; (j = row++) < n;)
          for (int i = 0; i < n; i++) {
            const double x = x0 + i * cell, z = x0 + j * cell; const size_t q0 = size_t(j) * size_t(n) + size_t(i);
            o[q0] = float(world.baseHeight(x, z, 0)); o[N + q0] = float(world.height(x, z, 0));
            o[N * 2 + q0] = float(world.cutDelta(x, z)); o[N * 3 + q0] = float(world.regionDelta(x, z));
            const CorridorHit h = world.corridorAt(x, z); o[N * 4 + q0] = h.any ? float(h.d) : 1e9f; o[N * 5 + q0] = float(world.padInfluence(x, z));
          }
      });
      for (auto& t : T) t.join();
      if (FILE* f = std::fopen(s.substr(0, c).c_str(), "wb")) { std::fwrite(o.data(), 4, o.size(), f); std::fclose(f); }
      return 0;
    }
  }
  double e[6] = {0}, eReg[3] = {0}, sumReg = 0;
  int nReg = 0, nOff = 0, nBank = 0;
  const char* names[6] = {"baseHeight(spacing 0)", "baseHeight(spacing 8)", "baseHeight(spacing 64)", "height", "meshHeight", "forest"};
  for (auto& r : j["refs"]) {
    double x = r[0], z = r[1];
    double h = world.height(x, z);
    double slope = std::hypot(world.height(x + 1, z) - h, world.height(x, z + 1) - h);
    double v[6] = {world.baseHeight(x, z, 0), world.baseHeight(x, z, 8), world.baseHeight(x, z, 64), h, world.meshHeight(x, z), world.forest(x, z, h, slope)};
    // (Phase 3: points inside a World Racing course's region are compared on their own: the regions come as an 8 m grid)
    bool inReg = r.size() > 8 && r[8].get<int>() != 0;
    if (std::getenv("SKI_LEGACY_REFLOG") && !inReg && (std::fabs(v[3] - r[5].get<double>()) > 0.02 || std::fabs(v[5] - r[7].get<double>()) > 0.05))   // (dev: the points that differ)
      SL_INFO("    ref (%.2f, %.2f): height %.3f JS %.3f, mesh %.3f JS %.3f, forest %.3f JS %.3f, slope %.3f", x, z, v[3], r[5].get<double>(), v[4], r[6].get<double>(), v[5], r[7].get<double>(), slope);
    for (int k = 0; k < 6; k++) {
      double d = std::fabs(v[k] - r[2 + k].get<double>());
      if (inReg && k >= 3) { eReg[k - 3] = std::max(eReg[k - 3], d); if (k == 3) { sumReg += d; nReg++; } }
      else { e[k] = std::max(e[k], d); if (k == 5 && d > 0.05) nOff++; if (k == 3 && d > 0.4) nBank++; }
    }
  }
  SL_INFO("verify-heights: %zu reference points from the JavaScript world (%d in the courses' regions; %d under the native village's own relief, compared without it)", j["refs"].size(), nReg, nVillage);
  for (int k = 0; k < 6; k++) SL_INFO("  max |C++ - JS| %-24s %.4f %s", names[k], e[k], k == 5 ? "" : "m");
  if (nReg) SL_INFO("  in the regions (8 m grid): height max %.3f m, mean %.3f m; meshHeight max %.3f m; forest max %.3f", eReg[0], sumReg / nReg, eReg[1], eReg[2]);
  // (the ground on its 2 m grid, where the cuts were exported: to centimetres; between the grid's points the cuts are
  // read across, on the steepest banks up to a hand or two off, one point in all at most three; the forest: all but a
  // point or two)
  bool ok = e[0] < 0.05 && e[1] < 0.05 && e[2] < 0.05 && e[4] < 0.05 && e[3] < 0.8 && nBank <= 1 && nOff <= 3;
  // the rocks (vegetation.js genCell, ported in world/scenery.cpp): the reference cells' rocks placed again here and
  // matched one by one: the same grid point and kind. The stones are this version's own scans, of other lengths and
  // heights than the old models: the extra colliders along a long one (model -1) and the tops are not compared. The
  // decisions that read the terrain can flip for a rock right at a threshold: outside the courses' regions (inside
  // them the C++ terrain is the exported 8 m grid) 97 % must match.
  std::vector<uint8_t> rb;
  if (paths.readData(p, "rocks_ref.json", rb)) {
    auto rj = nlohmann::json::parse(rb.begin(), rb.end(), nullptr, false);
    size_t nJs = 0, nCpp = 0, matched = 0, nOut = 0, matchedOut = 0, nCppOut = 0;
    int shown = 0;
    std::vector<Rock> mine;
    if (!rj.is_discarded())
      for (auto& c : rj["cells"]) {
        Scenery::cellRocks(world, nullptr, c[0].get<int64_t>(), c[1].get<int64_t>(), mine);
        std::erase_if(mine, [](const Rock& k) { return k.v < 0; });
        nCpp += mine.size();
        for (const Rock& k : mine) if (!world.inRegion(k.x, k.z)) nCppOut++;
        std::vector<bool> used(mine.size(), false);
        for (auto& r : c[2]) {
          const int v = r[2];
          if (v < 0) continue;
          nJs++;
          double x = r[0], z = r[1], s = r[3];
          const double tol = 1e-3;
          const bool reg = world.inRegion(x, z);
          if (!reg) nOut++;
          bool found = false;
          for (size_t i = 0; i < mine.size(); i++) {
            const Rock& k = mine[i];
            if (used[i] || k.v != v || std::fabs(k.x - x) > tol || std::fabs(k.z - z) > tol) continue;
            used[i] = found = true;
            matched++;
            if (!reg) matchedOut++;
            break;
          }
          if (!found && !reg && shown++ < 8) SL_INFO("    rock (%.2f, %.2f) model %d size %.2f: not placed by the C++", x, z, v, s);
        }
        for (size_t i = 0; i < mine.size(); i++)
          if (!used[i] && !world.inRegion(mine[i].x, mine[i].z) && shown++ < 8) SL_INFO("    rock (%.2f, %.2f) model %d size %.2f: only in the C++", mine[i].x, mine[i].z, int(mine[i].v), double(mine[i].s));
      }
    double share = nOut ? double(matchedOut) / double(nOut) : 0;
    SL_INFO("  rocks: %zu reference cells, %zu JS rocks, %zu C++ rocks, %zu matched (%.1f %%)", rj.is_discarded() ? size_t(0) : rj["cells"].size(),
            nJs, nCpp, matched, nJs ? 100.0 * double(matched) / double(nJs) : 0.0);
    SL_INFO("  rocks outside the courses' regions: %zu JS, %zu C++, %zu matched (%.1f %%)", nOut, nCppOut, matchedOut, share * 100);
    bool rocksOk = nOut > 0 && share >= 0.97 && nCppOut <= nOut + nOut / 30;
    if (!rocksOk) SL_WARN("  rocks: the C++ placement does not match the JS");
    ok = ok && rocksOk;
  } else SL_INFO("  rocks: no data/rocks_ref.json (node native/tools/export_rocks.mjs): not compared");
  if (const char* q = std::getenv("SKI_LEGACY_AT")) {   // (debug: what makes up the ground at "x,z;x,z;...")
    for (const char* c = q; c && *c; c = std::strchr(c, ';'), c = c ? c + 1 : nullptr) {
      double x = 0, z = 0;
      if (std::sscanf(c, "%lf,%lf", &x, &z) != 2) break;
      SL_INFO("  at (%.1f, %.1f): height %.2f mesh %.2f base %.2f cuts %.2f region %.2f village %.2f groomed %.2f", x, z, world.height(x, z), world.meshHeight(x, z),
              world.baseHeight(x, z), world.cutDelta(x, z), world.regionDelta(x, z), world.village().delta(x, z), world.groomedRise(x, z));
    }
  }
  SL_INFO("verify-heights: %s", ok ? "PASS" : "FAIL");
  return ok ? 0 : 1;
}
// sky.js time-of-day palette: keyframes by the sun's height (night, blue hour, dusk, sunset, low sun, golden, day)
// a winter sun, as in the Alps in December: 23 degrees up at noon, so the trees' shadows lie long over the runs all day
// (sunrise, sunset and the night as sky.js has them)
double sunElev(double hour) { const double c = std::cos((hour - 12) / 12 * PI); return (c > -1.0 / 7 ? 20.2 * c + 2.886 : 28 * c + 4) * DEG; }
} // namespace
Lighting timeOfDay(double hour, const Lighting& day) {
  static const double KEYS[7] = {-0.35, -0.16, -0.05, 0.02, 0.10, 0.24, 0.45};
  static const vec3 ZEN[7] = {{0.0140f, 0.0260f, 0.0750f}, {0.0125f, 0.0226f, 0.0634f}, {0.0175f, 0.0309f, 0.1006f}, {0.0225f, 0.0430f, 0.1477f}, {0.0273f, 0.0529f, 0.1691f}, {0.0313f, 0.0587f, 0.1947f}, {0.0313f, 0.0583f, 0.2011f}};
  static const vec3 MID[7] = {{0.0200f, 0.0380f, 0.1000f}, {0.0311f, 0.0493f, 0.1741f}, {0.0533f, 0.0927f, 0.3012f}, {0.0681f, 0.1781f, 0.5578f}, {0.0386f, 0.2363f, 0.8628f}, {0.0131f, 0.2700f, 1.1346f}, {0.0417f, 0.3990f, 1.4235f}};
  static const vec3 HOR[7] = {{0.0300f, 0.0520f, 0.1250f}, {0.0592f, 0.0795f, 0.2081f}, {0.1917f, 0.1697f, 0.3356f}, {0.5128f, 0.3552f, 0.5701f}, {0.5074f, 0.7318f, 1.5213f}, {0.5204f, 1.1992f, 2.9277f}, {0.3156f, 1.5195f, 5.2906f}};
  static const vec3 GLO[7] = {{0.0300f, 0.0520f, 0.1250f}, {0.0858f, 0.0915f, 0.2319f}, {0.8592f, 0.2017f, 0.0988f}, {1.8594f, 0.3212f, 0.0924f}, {3.1807f, 0.8578f, 0.2631f}, {2.8088f, 2.1991f, 0.9815f}, {0.4458f, 2.1394f, 6.6786f}};
  static const vec3 FOG[7] = {{0.0240f, 0.0400f, 0.0980f}, {0.0402f, 0.0541f, 0.1289f}, {0.1188f, 0.1224f, 0.2646f}, {0.2309f, 0.2254f, 0.4413f}, {0.2708f, 0.3673f, 0.8300f}, {0.2162f, 0.4526f, 1.2098f}, {0.1633f, 0.4992f, 1.6117f}};
  static const vec3 SUN[7] = {{1, 0.4f, 0.2f}, {1, 0.4f, 0.2f}, {1, 0.42f, 0.2f}, {1.0f, 0.48f, 0.24f}, {1.0f, 0.68f, 0.42f}, {1.0f, 0.84f, 0.64f}, {1.0f, 0.93f, 0.82f}};
  static const float SUNI[7] = {0, 0, 0, 1.4f, 4.0f, 5.4f, 6.0f};
  static const vec3 AMB[7] = {{0.070f, 0.175f, 0.52f}, {0.15f, 0.23f, 0.56f}, {0.42f, 0.36f, 0.62f}, {0.52f, 0.48f, 0.78f}, {0.46f, 0.56f, 0.92f}, {0.40f, 0.58f, 1.0f}, {0.38f, 0.58f, 1.0f}};
  Lighting L = day;
  double t = (hour - 12) / 12 * PI, elev = sunElev(hour);
  vec3 sun = glm::normalize(vec3(float(std::sin(t) * std::cos(elev)), float(std::sin(elev)), float(std::cos(t) * std::cos(elev))));
  double h = sun.y;
  int i = 0;
  while (i < 5 && h > KEYS[i + 1]) i++;
  float f = float(smoothstep(KEYS[i], KEYS[i + 1], h));
  auto mix3 = [&](const vec3* a) { return glm::mix(a[i], a[i + 1], f); };
  L.sunDir = h > 0.02 ? sun : glm::normalize(vec3(sun.x, 0.02f, sun.z));
  // after dusk the moon lights the snow (sky.js moonDir): a faint cold key light with shadows
  double mt = t + PI, melev = (42 * std::cos(mt) + 8) * DEG;
  vec3 moon = glm::normalize(vec3(float(std::sin(mt) * std::cos(melev) * 0.8), float(std::sin(melev)), float(std::cos(mt) * std::cos(melev) * 0.8 - 0.3)));
  L.trueSun = sun; L.moonDir = moon;   // (the renderer's sky model)
  L.zenith = mix3(ZEN); L.mid = mix3(MID); L.horizon = mix3(HOR); L.glow = mix3(GLO); L.fog = mix3(FOG);
  L.sunColor = mix3(SUN);
  L.sunIntensity = SUNI[i] + (SUNI[i + 1] - SUNI[i]) * f;
  float moonK = float(1 - smoothstep(-0.12, 0.0, h));
  if (moonK > 0 && moon.y > 0.05f && L.sunIntensity < 0.3f) {
    L.sunDir = moon;
    L.sunColor = vec3(0.50f, 0.69f, 1.0f);   // (cool moonlight, less saturated than sky.js's navy (0.5, 0.64, 1))
    L.sunIntensity = 0.86f * moonK;   // (a winter night over snow is bright: 0.35 left it dark grey)
  }
  float level = float(lerp(0.115, 1, smoothstep(-0.2, 0.3, h)));
  vec3 amb = mix3(AMB) / AMB[6];
  L.sky = day.sky * amb * level;
  L.ground = day.ground * level * (0.4f + 0.6f * float(smoothstep(-0.1, 0.2, h)));
  // (a valley lies in the mountains' shade long before the sun is down: with the web game's -0.08 .. 0.12 the village stood
  // dark at half past five with every lamp out; they come up from five o'clock on)
  double dayF = smoothstep(-0.05, 0.19, h), nightF = 1 - smoothstep(-0.16, 0.03, h);
  L.night = float(std::max(nightF, (1 - dayF) * 0.75));   // village.js nightUniform
  // (the eye gets used to the dusk: with the noon's exposure the shaded village at half past five was as dark as at nine)
  L.exposure = day.exposure * float(1 + 0.45 * smoothstep(-0.11, 0.02, h) * (1 - smoothstep(0.09, 0.24, h)));
  return L;
}
namespace {

// the boarding prompt for a station (main.js interaction())
std::string stationLabel(const Lifts::Station& st) {
  const LiftLine& l = *st.line;
  if (st.mid) return l.mid.name + " - " + l.name;
  if (st.up) return "Ride " + l.name;
  return "Ride " + l.name + " down to " + (!l.bottomName.empty() ? l.bottomName : std::string("the valley"));   // (a chairlift: gondolas only go up)
}

void writePng(Renderer& renderer, const std::string& path) {
  std::vector<uint8_t> px;
  renderer.readPixels(px);
  int w = renderer.width(), h = renderer.height();
  std::vector<uint8_t> flipped(px.size());
  for (int y = 0; y < h; y++) std::memcpy(&flipped[size_t(y) * w * 4], &px[size_t(h - 1 - y) * w * 4], size_t(w) * 4);
  if (stbi_write_png(path.c_str(), w, h, 4, flipped.data(), w * 4)) SL_INFO("[autotest] wrote %s", path.c_str());
}
std::string pngVariant(const std::string& png, const char* tag) {
  size_t dot = png.rfind('.');
  return dot == std::string::npos ? png + "_" + tag : png.substr(0, dot) + "_" + tag + png.substr(dot);
}
} // namespace

namespace {
// three.js CatmullRomCurve3(points, closed = true, 'centripetal') with getPointAt(u): the curve read by arc length
// (200 divisions, as three.js's arcLengthDivisions)
struct PanoCurve {
  std::vector<dvec3> pts;
  std::vector<double> lens;   // cumulative chord lengths at t = i / 200
  explicit PanoCurve(std::vector<dvec3> p) : pts(std::move(p)) {
    lens.push_back(0);
    dvec3 last = point(0);
    for (int i = 1; i <= 200; i++) { dvec3 c = point(i / 200.0); lens.push_back(lens.back() + glm::length(c - last)); last = c; }
  }
  dvec3 point(double t) const {
    const int l = int(pts.size());
    double p = l * t;
    int ip = int(std::floor(p));
    double w = p - ip;
    auto at = [&](int i) { return pts[size_t(((i % l) + l) % l)]; };
    dvec3 p0 = at(ip - 1), p1 = at(ip), p2 = at(ip + 1), p3 = at(ip + 2);
    // non-uniform Catmull-Rom, alpha 0.5 (three.js initNonuniformCatmullRom per axis)
    double dt0 = std::pow(glm::dot(p0 - p1, p0 - p1), 0.25), dt1 = std::pow(glm::dot(p1 - p2, p1 - p2), 0.25), dt2 = std::pow(glm::dot(p2 - p3, p2 - p3), 0.25);
    if (dt1 < 1e-4) dt1 = 1.0;
    if (dt0 < 1e-4) dt0 = dt1;
    if (dt2 < 1e-4) dt2 = dt1;
    dvec3 t1 = ((p1 - p0) / dt0 - (p2 - p0) / (dt0 + dt1) + (p2 - p1) / dt1) * dt1;
    dvec3 t2 = ((p2 - p1) / dt1 - (p3 - p1) / (dt1 + dt2) + (p3 - p2) / dt2) * dt1;
    dvec3 c0 = p1, c1 = t1, c2 = -3.0 * p1 + 3.0 * p2 - 2.0 * t1 - t2, c3 = 2.0 * p1 - 2.0 * p2 + t1 + t2;
    return c0 + c1 * w + c2 * (w * w) + c3 * (w * w * w);
  }
  dvec3 pointAt(double u) const {   // (Curve.getUtoTmapping)
    double target = u * lens.back();
    size_t hi = size_t(std::upper_bound(lens.begin(), lens.end(), target) - lens.begin());
    size_t i = hi > 0 ? hi - 1 : 0;
    if (i >= lens.size() - 1) return point(1.0);
    double seg = lens[i + 1] - lens[i], f = seg > 0 ? (target - lens[i]) / seg : 0;
    return point((double(i) + f) / double(lens.size() - 1));
  }
};
} // namespace

// how far your eyes come forward as you look down in a seat (m)
static double lapOut() { static const double k = std::getenv("SKI_LEGACY_LAPEYE") ? std::atof(std::getenv("SKI_LEGACY_LAPEYE")) : 0.09; return k; }
int carShots(platform::Platform& plat, gfx::Device& dev, Renderer& renderer, AssetManager& assets, const AssetPaths& paths, const std::string& png);   // (game/car_shots.cpp)
int runGame(const GameOptions& opt) {
  auto plat = platform::createPlatform();
  AssetPaths paths;
  const bool testing = opt.autotest || !opt.mptest.empty() || opt.verifyHeights || opt.raceTimes || std::getenv("SKI_LEGACY_DEBUG");
  crash_log::install(plat->saveDir(), testing);
  crash_log::test();
  if (!paths.init(*plat)) { crash_log::cannotStart("Ski Legacy can't find its \"assets\" folder.\n\nUnzip the whole download first and keep the assets folder next to the game."); return 2; }
  SL_INFO("assets: %s | data: %s", paths.publicRoot.c_str(), paths.dataRoot.c_str());

  // (Phase 4) the save: progress, settings, bindings (the autotest plays a fresh save of its own)
  bool mptest = !opt.mptest.empty();
  Save save(opt.autotest ? std::string("autotest-save.json") : mptest ? std::string("mptest-save.json") : opt.saveName);
  if (!opt.autotest && !mptest && !opt.verifyHeights && !opt.raceTimes) save.load(*plat);

  World world;
  const bool carView = std::getenv("SKI_LEGACY_DEBUG") && std::strcmp(std::getenv("SKI_LEGACY_DEBUG"), "carview") == 0;   // (game/car_shots.cpp)
  const bool uiOnlyRun = opt.autotest && std::getenv("SKI_LEGACY_UIONLY");   // (debug: the panels over a still picture: game/uionly.h)
  world.levelRuns = !opt.verifyHeights || std::getenv("SKI_LEGACY_HRECT") || std::getenv("SKI_LEGACY_AT");
  if (opt.rigShots.empty() && !opt.verifyBodies && !carView && !uiOnlyRun) { world.load(*plat, paths); LiftLanes::lay(world); }   // (the characters on their own need no world)
  if (opt.verifyHeights) return verifyHeights(*plat, paths, world);
  if (opt.raceTimes) {
    std::vector<uint8_t> jb, bin;
    PlayData pd;
    if (!paths.readData(*plat, "play.json", jb) || !paths.readData(*plat, "play.bin", bin)) return 2;
    const auto pj = nlohmann::json::parse(jb.begin(), jb.end(), nullptr, false);
    if (!pj.is_object() || !pj.contains("play")) return 2;
    pd.load(pj["play"], bin);
    std::vector<uint8_t> rb;   // (their lanes, tools/races)
    if (paths.readData(*plat, "races.json", rb)) { const auto rd = nlohmann::json::parse(rb.begin(), rb.end(), nullptr, false); if (rd.is_object()) pd.setLanes(rd); }
    return Races::timesTable(pd.courses, world);
  }
  if (opt.autotest) save.write(*plat);   // (a fresh autotest save on disk)
  if (mptest) { save.money = 1234; save.characterChosen = true; save.write(*plat); }   // (the single-player save the test checks comes back)

  // (debug: SKI_LEGACY_DEBUG=hitchtest --autotest: the autotest's route in real time, vsync on, every frame drawn: the
  // frame times and who took the long ones, core/hitch.h)
  const bool hitchTest = opt.autotest && std::getenv("SKI_LEGACY_DEBUG") && std::strstr(std::getenv("SKI_LEGACY_DEBUG"), "hitchtest");
  // (a save from the handheld preset on a computer: back to Balanced; only --quality switch still asks for it)
  if (!opt.qualitySet && save.quality == "switch") save.quality = "balanced";
  platform::WindowDesc wd;
  wd.hidden = std::getenv("SKI_LEGACY_HIDDEN") != nullptr;   // (debug shots without a window on screen)
  wd.width = opt.width; wd.height = opt.height; wd.fullscreen = opt.fullscreen || (!opt.autotest && save.settingOn("fullscreen")); wd.vsync = opt.vsync && ((!opt.autotest && !mptest) || hitchTest);
  const char* noGL = "Ski Legacy can't start the graphics (it needs OpenGL 4.1).\n\nPlease install the newest driver for your graphics card (NVIDIA, AMD or Intel), restart the computer and try again.";
  if (!plat->createWindow(wd)) { crash_log::cannotStart(noGL); return 3; }
  static platform::Platform* sPlat = plat.get();
  auto dev = gfx::createGLDevice([](const char* n) { return sPlat->glProcAddress(n); });
  if (!dev) { crash_log::cannotStart(noGL); return 3; }
  SL_INFO("gfx: %s %s | %s", dev->info().api.c_str(), dev->info().version.c_str(), dev->info().renderer.c_str());
  crash_log::graphics(dev->info().version + " | " + dev->info().renderer);
  const GpuClass gpu = gpuClass(dev->info().renderer);
  if (!opt.autotest && !mptest) Quality::forGpu(gpu);
  Quality q = Quality::preset(opt.qualitySet || save.quality.empty() ? opt.quality : save.quality);

  double t0 = plat->timeSeconds();
  JobSystem jobs;
  TexStream pictures;   // (big pictures whole only near by: engine/tex_stream)
  AssetManager assets(*plat, *dev, paths);
  assets.textureCap = q.maxTexture;   // (Phase 7: 512 with the switch preset)
  assets.compressTextures = q.compressTextures;
  dev->packPictures(q.compressTextures);   // (signs, boards, ground pictures: block-compressed too)
  // (larger colour maps where block compression pays for them; without it — Apple's OpenGL has no S3TC — High and up
  // spend the memory, Balanced keeps the models' budgets)
  assets.textureScale = (q.compressTextures && dev->supportsBC(true)) || q.fx >= 2 ? q.textureScale : 1;
  assets.triangleBudget = q.triangleBudget;
  assets.texCacheDir = plat->saveDir() + "texcache/";   // (the compressed textures from the first start)
  if (q.compressTextures && !std::getenv("SKI_LEGACY_NOSTREAM")) {
    // (what the near ones may take: by the machine's memory, less on the light presets)
    const int ram = plat->systemMemoryMB();
    double mb = ram <= 0 ? 700 : ram < 9500 ? 380 : ram < 18000 ? 800 : 1600;
    if (q.maxTexture <= 1024) mb *= 0.6;
    if (const char* e = std::getenv("SKI_LEGACY_TEXPOOL")) mb = std::max(20.0, std::atof(e));
    pictures.start(*dev, size_t(mb * 1048576.0), opt.autotest && !hitchTest);   // (the smoothness test: as in the game)
    assets.stream = &pictures;
  }
  if (opt.verifyBodies) return verifyBodies(assets);
  if (!opt.verifyPoses.empty()) return verifyPoses(assets, opt.verifyPoses == "@data" ? paths.dataRoot + "/poses_ref.json" : opt.verifyPoses);
  Renderer renderer;
  renderer.stream = assets.stream;
  RenderSettings rs;
  q.renderSettings(rs);   // (the preset's look: cascades, MSAA, AO, detail maps, trails, tone mapping)
  assets.anisotropy = q.aniso;
  SL_INFO("quality: %s (textures <= %d%s, shadow map %d over %.0f m, LOD x%.2f, far %.0f m, NPCs x%.2f, %d lights%s%s)", q.name.c_str(), q.maxTexture, q.compressTextures ? (dev->supportsBC(true) ? " BC1/BC3" : " (no BC support: RGBA8)") : "", q.shadowSize, q.shadowRange, q.lodScale, q.farZ, q.npcScale, q.maxLights, q.lowShaders ? ", simplified shaders" : "", q.dynamicRes ? ", dynamic resolution" : "");
  for (auto [name, to] : {std::pair<const char*, Renderer::Surface*>{"snow", &renderer.snowScan}, {"cliff", &renderer.cliffScan}, {"woods", &renderer.woodsScan}, {"far_trees", &renderer.treesScan}}) {
    std::vector<uint8_t> file;
    // (Super Performance / Performance have no snow and rock maps of their own, but the rock faces read a small copy of the
    // cliff: without it they were blurred noise, like a picture taken from a moving car)
    const bool small = rs.detailTex <= 0;
    if (small && to == &renderer.snowScan) continue;
    const std::string pic = small && to == &renderer.cliffScan ? "cliff_small" : name;
    if (plat->readFile(paths.publicRoot + "/textures/ground/" + pic + ".webp", file)) decodeImageRGBA(file, to->w, to->h, to->px);
  }
  if (!renderer.init(*dev, rs)) { SL_ERROR("renderer init failed"); return 4; }
  int dw, dh;
  plat->drawableSize(dw, dh);
  renderer.resize(dw, dh);
  if (!opt.rigShots.empty()) return rigShots(*plat, *dev, renderer, assets, opt.rigShots);
  if (carView) return carShots(*plat, *dev, renderer, assets, paths, opt.png);

  // (Phase 4) the 2D layer (menus, HUD, trail map) and a loading screen while the world builds
  Ui ui;
  ui.init(*dev, *plat, paths);
  kit::load(dev.get(), plat.get());
  kit::waitForPictures(uiOnlyRun);
  if (uiOnlyRun) { Input uiIn; return runUiOnly(*plat, *dev, ui, save, uiIn, opt.png); }
  auto loadingFrame = [&](const char* what, const std::function<void()>& over = {}) {
    if (!over) dev->memTag(what);
    if (!over) SL_INFO("loading: %s (GPU so far: textures %.0f MB, buffers %.0f MB; RSS %.0f MB)", what, dev->textureBytes() / 1048576.0, dev->bufferBytes() / 1048576.0, plat->memoryBytes() / 1048576.0);
    plat->drawableSize(dw, dh);
    dev->bindRenderTarget({}, dw, dh);
    dev->clear(0, 0, 0, 1, true, true);   // (style.css #intro: black, as the web game boots)
    ui.begin(dw, dh);
    // (menu.js scrMain before the world is ready: the big SKI LEGACY logo, white, and the loading line)
    float u = ui.cssU();
    ui.textLH(72 * u, 50 * u, 42 * u * 0.85f, 42 * u, UiFont::CondBold, vec4(1), "SKI", UiAlign::Left, 0.5f);
    ui.textLH(72 * u, 50 * u + 42 * u * 0.85f, 104 * u * 0.85f, 104 * u, UiFont::CondBold, vec4(1), "LEGACY", UiAlign::Left, 0.03f);
    ui.textLH(72 * u + 44 * u, 266 * u, 30 * u, std::max(13 * ui.dpr(), 15 * u), UiFont::BodyMed, ui_color::a(vec4(1), 0.9f), what, UiAlign::Left, 0.06f);
    ui.ring(72 * u + 15 * u, 266 * u + 15 * u, 13.5f * u, 3 * ui.dpr(), ui_color::a(vec4(1), 0.25f));
    {   // (the loading circle's turning quarter: the game is working, not frozen)
      const float a0 = float(std::fmod(plat->timeSeconds() * 5.0, 6.283185307));
      ui.arc(72 * u + 15 * u, 266 * u + 15 * u, 13.5f * u, a0, a0 + 1.6f, 3 * ui.dpr(), vec4(1));
    }
    if (over) over();   // (the boot intro's black lifting off this screen)
    ui.end();
    plat->swapBuffers();
  };
  // (Phase 7) the audio: the samples decode on a thread while the intro plays and the world builds; the autotest runs
  // it too (SDL's dummy driver in CI: the mixer runs, nothing is heard)
  Audio audio;
  if (!audio.start(*plat, paths)) SL_WARN("audio: no output device: the game runs silent");
  // the boot intro (ui/intro.js): the SKI LEGACY logo clip, Icecold Studio; played before the world loads (loading
  // holds this thread for seconds at a time). SKI_LEGACY_DEBUG=introtest --autotest [--png out.png]: the intro only.
  {
    const char* dbgEnv = std::getenv("SKI_LEGACY_DEBUG");
    bool introTest = opt.autotest && dbgEnv && std::strstr(dbgEnv, "introtest");   // (no --png: played once, in real time)
    if (introTest || (opt.intro && opt.menu && !opt.autotest && !mptest)) {
      IntroOptions io;
      if (introTest) io.testPng = opt.png;
      if (!introTest) io.after = [&](const std::function<void()>& over) { loadingFrame("Loading the mountain...", over); };
      if (!playIntro(*plat, *dev, ui, audio, paths, io) || introTest) { audio.stop(*plat); return 0; }
    }
  }
  loadingFrame("Loading the mountain...");
  // while the world builds the window keeps answering (macOS shows the spinning beach ball and "not responding" after
  // a few seconds without events) and the loading screen keeps turning: after every model, at most 20 times a second
  std::string loadingWhat = "Loading the mountain...";
  double loadingDrawn = 0;
  bool quitWhileLoading = false;
  if (!opt.autotest && !mptest) assets.onLoaded = [&]() {
    const double now = plat->timeSeconds();
    if (now - loadingDrawn < 0.05) return;
    loadingDrawn = now;
    platform::Events lev;
    plat->pollEvents(lev);
    if (lev.quit) quitWhileLoading = true;
    loadingFrame(loadingWhat.c_str(), [] {});   // (a redraw: not logged again)
  };

  // (where the load's memory goes: SKI_LEGACY_DEBUG=memlog, the process footprint and the GPU's share at each step)
  const bool memLog = std::getenv("SKI_LEGACY_DEBUG") && std::strstr(std::getenv("SKI_LEGACY_DEBUG"), "memlog");
  auto memAt = [&](const char* what) {
    if (!memLog) return;
    const double fp = plat->footprintBytes() / 1048576.0, gpu = (dev->textureBytes() + dev->bufferBytes()) / 1048576.0;
    SL_INFO("[mem] %-28s footprint %6.0f MB, GPU %6.0f MB, the rest %6.0f MB", what, fp, gpu, fp - gpu);
    dev->memTag(std::string("> after ") + what);
  };
  // (memlog: what the GPU's memory is spent on, by owner)
  auto memTable = [&](size_t most) {
    if (!memLog) return;
    std::vector<gfx::Device::MemRow> rows = dev->memByTag();
    std::sort(rows.begin(), rows.end(), [](const gfx::Device::MemRow& x, const gfx::Device::MemRow& y) { return x.textures + x.buffers > y.textures + y.buffers; });
    SL_INFO("[mem] GPU memory by owner (MB): textures / buffers");
    for (size_t i = 0; i < rows.size() && i < most; i++)
      SL_INFO("[mem]   %-60s %8.1f (%3d) / %7.1f (%4d)", rows[i].tag.c_str(), rows[i].textures / 1048576.0, rows[i].nTex, rows[i].buffers / 1048576.0, rows[i].nBuf);
  };
  memAt("world, window, audio");
  Input input;
  if (save.binds.is_object() && !save.binds.empty()) input.applyBindings(save.binds);
  if (!opt.bindings.empty()) {
    std::vector<uint8_t> b;
    if (plat->readFile(opt.bindings, b)) {
      auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
      if (!j.is_discarded()) input.applyBindings(j.contains("binds") ? j["binds"] : j);
    }
  }

  Terrain terrain(*dev, world, jobs, q.terrainLodK);
  terrain.keepHeights = opt.autotest;   // (standcheck)
  memAt("terrain");
  VegetationSettings vs;   // (by name: a new field once shifted all that came after it, and the far trees lost their light copies)
  vs.nearR = q.treeNear; vs.midR = q.treeMid; vs.farR = q.treeFar; vs.lod3R = q.treeLod3; vs.castR = q.treeCast;
  vs.impostorR = q.impostorR; vs.maxImpostors = q.maxImpostors; vs.rockR = q.rockR;
  vs.shadowLods = q.fx >= 3 ? 3 : q.fx >= 1 ? 2 : 1;
  vs.treeCascades = q.fx >= 4 ? 4 : q.fx >= 3 ? 3 : 2;
  if (const char* g = std::getenv("SKI_LEGACY_GFX"); g && std::strstr(g, "lod3=")) vs.lod3R = float(std::atof(std::strstr(g, "lod3=") + 5));   // (dev: A/B)
  if (const char* g = std::getenv("SKI_LEGACY_TREES")) std::sscanf(g, "%f,%f,%f,%f,%d", &vs.nearR, &vs.midR, &vs.farR, &vs.lod3R, &vs.maxImpostors);   // (dev: near, mid, far, lod3, far trees)
  SnowTrails trails;   // (ski grooves, footprints, tracks, spray: world/snowtrails)
  trails.init(q.sprayScale);
  Scenery scenery(*dev, world, jobs, assets, vs);
  memAt("scenery");
  loadingWhat = "Building the resort...";
  loadingFrame("Building the resort...");
  Resort resort(*dev, world, assets);
  resort.lodScale = q.lodScale;
  renderer.lodPixels = 1 / std::max(0.5f, q.lodScale);
  resort.textureCap = q.maxTexture;
  resort.compressTextures = q.compressTextures;
  bool haveResort = resort.load(*plat, paths, scenery);
  if (!haveResort) scenery.loadVillage(*plat, paths);
  memAt("resort");
   // (Phase 1 placements without the resort data)
  Lifts& lifts = resort.lifts();
  DragLifts drags;   // (the button lifts on the beginners' hills)
  {
    std::vector<uint8_t> wj;
    if (paths.readData(*plat, "world.json", wj)) {
      auto j = nlohmann::json::parse(wj.begin(), wj.end(), nullptr, false);
      if (!j.is_discarded() && j.contains("layout") && j["layout"].contains("drags") && drags.load(*dev, j["layout"]["drags"], world, assets, resort.fonts())) {
        std::vector<Collider> all = scenery.colliders();
        for (const glm::dvec4& p : drags.poles()) { Collider c; c.x = p.x; c.z = p.y; c.r = p.z; c.top = p.w; all.push_back(c); }
        scenery.setColliders(std::move(all));
      }
    }
  }
  // (Phase 3) the transport: roads, car parks, railways (data), the swept track, the vehicles
  Transport transport;
  if (const nlohmann::json* net = resort.transportNet()) transport.load(*net, resort.transportBin());
  memAt("transport data");
  if (transport.loaded()) world.roadSurface = [&](double x, double z, double mesh, double yHint) { return transport.roadSurface(world, x, z, mesh, yHint); };
  if (transport.loaded()) world.roadLevel = [&transport](double x, double z, double& d, double& y) { return transport.roadLevel(x, z, d, y); };
  if (transport.loaded() && transport.rail.ok) world.railCut = [&transport](double x, double z, double h) { return transport.railCut(x, z, h); };
  if (transport.loaded()) world.overTunnel = [&transport](double x, double z) { return transport.overTunnel(x, z); };
  if (transport.loaded()) world.inTunnel = [&transport](double x, double z, double y) { return transport.tunnelFloor(x, z, y); };
  if (transport.loaded()) { world.roadGap = [&transport](double x, double z) { double d = transport.laneDistance(x, z);
    if (d > 5 && transport.onTarmac(x, z)) return 5.0;
    if (d > 11 && transport.rail.ok) d = std::min(d, transport.rail.line.nearest(x, z, 12).d);
    if (d > 11 && transport.express.ok) d = std::min(d, transport.express.line.nearest(x, z, 12).d);
    return d; }; world.setVillageRelief(world.village().reliefOn); }   // (and the heights kept so far go)
  if (transport.loaded()) { world.village().roundPeaks(world); world.setVillageRelief(world.village().reliefOn); }
  // (the two runs that go over the open line do it on a bridge: their snow is kept before the line is cut free of it)
  SkiBridges skiBridges;
  if (transport.loaded() && transport.express.ok) {
    skiBridges.findRuns(transport);
    world.laneLevel = [&skiBridges](double x, double z, double h) { return skiBridges.level(x, z, h); };
    world.setVillageRelief(world.village().reliefOn);
    skiBridges.plan(transport, world);
    transport.express.covered = skiBridges.spans();
    world.overLine = [&skiBridges](double x, double z) { return skiBridges.snow(x, z); };
    world.addDeck(world.overLine);
  }
  if (transport.loaded() && transport.express.ok) { transport.clearExpress([&world](double x, double z) { return world.height(x, z); }); world.setVillageRelief(world.village().reliefOn); }   // (the heights kept so far go)
  // (the races: level places for their start halls and finishes, the trodden ways up from the stations; no trees there)
  RaceCourses courses;
  nlohmann::json raceData;
  { std::vector<uint8_t> b; if (paths.readData(*plat, "races.json", b)) raceData = nlohmann::json::parse(b.begin(), b.end(), nullptr, false); }
  if (raceData.is_object()) { courses.plan(raceData); courses.layGround(world); world.setVillageRelief(world.village().reliefOn); }
  // (the Legacy Express's great viaducts: their pylons clear of the pistes, the races, the roads, the lifts, the houses)
  Viaducts viaducts;
  if (transport.loaded() && transport.express.ok) viaducts.plan(transport, world, [&](double x, double z, double r) {
    if (const CorridorHit c = world.corridorAt(x, z); c.any && c.d < r + 5) return false;
    if (transport.laneDistance(x, z) < Transport::ROAD_HALF + r + 3 || transport.onTarmac(x, z) || courses.keepsFree(x, z)) return false;
    if (transport.rail.ok && transport.rail.line.nearest(x, z, r + 6).d < r + 5) return false;
    for (const LiftLine& l : lifts.lines()) {
      const dvec2 a(l.bottom.x, l.bottom.z), b(l.top.x, l.top.z), d = b - a, p(x, z);
      const double u = std::clamp(glm::dot(p - a, d) / std::max(1.0, glm::dot(d, d)), 0.0, 1.0);
      if (glm::length(a + d * u - p) < r + 14) return false;
    }
    for (const Collider& c : scenery.colliders()) if (std::fabs(c.x - x) < 40 && std::fabs(c.z - z) < 40 && std::hypot(c.x - x, c.z - z) < r + 2 + (c.r >= 0 ? c.r : std::hypot(c.hw, c.hd))) return false;
    return true;
  });
  // (the runs' edges: poles, numbers and nets where the groomed snow really ends; the roads' guard rails open where a run
  // crosses the road)
  std::vector<Piste> pistes = loadPistes(*plat, paths);
  PisteEdges edges;
  LiftLanes lanes;   // (the lanes between the lifts and the runs, the boards at the lifts)
  {
    std::vector<PisteEdges::Run> runs;
    for (const Piste& p : pistes) runs.push_back({p.name, p.diff, p.number, p.pts});
    auto onTrack = [](const Line& line, const std::vector<Span>& tunnels, double x, double z, double room) {
      const Line::Near n = line.nearest(x, z, room + 1);
      return n.d < room && std::none_of(tunnels.begin(), tunnels.end(), [&](const Span& t) { return n.s > t.s0 && n.s < t.s1; });
    };
    auto free = [&](double x, double z, double r) {
      if (std::hypot(x, z) < 190 || (world.padInfluence(x, z) > 0.3 && world.fieldAt(x, z) > 0) || courses.keepsFree(x, z) || viaducts.keepsFree(x, z)) return false;
      if (transport.loaded() && (transport.laneDistance(x, z) < Transport::ROAD_HALF + r + 0.9 || transport.onTarmac(x, z))) return false;
      if (transport.rail.ok && onTrack(transport.rail.line, transport.rail.tunnels, x, z, r + 4)) return false;
      if (transport.express.ok && std::isnan(skiBridges.snow(x, z)) && onTrack(transport.express.line, transport.express.tunnels, x, z, r + 7)) return false;   // (on a ski bridge the run's edge goes on)
      // (the lifts' stations with their queues, the towers)
      for (const LiftLine& l : lifts.lines()) {
        for (const bool top : {false, true}) {
          const dvec3& e = top ? l.top : l.bottom;
          if (std::hypot(e.x - x, e.z - z) > 40 + r) continue;
          const double y = l.yaw + (top ? PI : 0), c = std::cos(y), s = std::sin(y), X = x - e.x, Z = z - e.z, a = X * c - Z * s, b = X * s + Z * c;
          const double A0 = l.gondola ? -8.8 : top ? -4.8 : -10.2, A1 = l.gondola ? 8.8 : top ? 4.8 : 5.2, B0 = l.gondola ? -20.5 : -6, B1 = l.gondola ? 7.5 : top ? 10 : 24;
          if (a > A0 - r && a < A1 + r && b > B0 - r && b < B1 + r) return false;
        }
        for (const LiftLine::Tower& t : l.towers) if (std::hypot(t.x - x, t.z - z) < 1.1 + r) return false;
      }
      if (const std::vector<int>* near = scenery.collidersNear(x, z)) for (int i : *near) {
        const Collider& c = scenery.colliders()[size_t(i)];
        if (std::hypot(c.x - x, c.z - z) < r + 0.5 + (c.r >= 0 ? c.r : std::hypot(c.hw, c.hd))) return false;
      }
      return true;
    };
    lanes.plan(world, lifts, free);
    edges.plan(world, runs, [&](double x, double z, double r) { return !lanes.keepsFree(x, z) && free(x, z, r); });
    edges.check(world);
    if (transport.loaded()) SL_INFO("[edges] %d guard rail sections of the roads opened where a run crosses", transport.openRails([&](double x, double z) { return edges.onRun(x, z); }));
  }
  if (const char* e = std::getenv("SKI_LEGACY_ROADCHECK")) {   // ("before": as exported; "stay": and then the game as usual)
    if (std::strcmp(e, "before")) resort.layRoads(transport);
    resort.roadCheck(transport); std::fflush(stdout);
    if (std::strcmp(e, "stay")) std::_Exit(0);
  } else resort.layRoads(transport);   // (the roads, junctions and car parks one surface, on the ground just cut for them)
  if (const char* e = std::getenv("SKI_LEGACY_PROFILE")) {   // (debug: "x0,z0,x1,z1,step": the ground along a line)
    double a, b, c, d, st;
    if (std::sscanf(e, "%lf,%lf,%lf,%lf,%lf", &a, &b, &c, &d, &st) == 5) for (double l = std::hypot(c - a, d - b), q = 0; q <= l; q += st) SL_INFO("[profile] %.0f m (%.1f, %.1f): %.2f", q, a + (c - a) * q / l, b + (d - b) * q / l, world.height(a + (c - a) * q / l, b + (d - b) * q / l));
    std::fflush(stdout); std::_Exit(0);
  }
  if (std::getenv("SKI_LEGACY_GROUNDCHECK")) { resort.groundCheck(); std::fflush(stdout); std::_Exit(0); }
  world.underLift = [&lifts, &world](double x, double z) { return lifts.roomUnder(x, z, world.height(x, z)); };
  world.groveFree = [&transport, &courses, &viaducts, &edges, &lanes, &skiBridges](double x, double z) { return !edges.keepsFree(x, z) && !lanes.keepsFree(x, z) && !viaducts.keepsFree(x, z) && !skiBridges.keepsFree(x, z) && transport.laneDistance(x, z) > Transport::ROAD_HALF + 7 && !transport.onTarmac(x, z) && !courses.keepsFree(x, z); };
  if (std::getenv("SKI_LEGACY_LIFTCHECK")) for (const LiftLine& l : lifts.lines()) {   // (debug: how far the seats, or the cabins' floors, are over the snow near the stations)
    double low[2] = {1e9, 1e9}, at[2] = {0, 0}, load = 0;
    for (double u = 0; u <= l.L; u += 0.5) for (int sd : {1, -1}) {
      const dvec3 c = l.cableAt(u, sd);
      const double h = c.y - l.cfg.seatDrop - world.groundHeight(c.x, c.z); const int e = u > l.L / 2;
      if (sd == 1 && std::fabs(u - 2.5) < 0.01) load = h;
      if (h < low[e]) { low[e] = h; at[e] = e ? l.L - u : u; }
    }
    SL_INFO("[liftcheck] %s: seat over the snow at the loading spot %.2f, lowest %.2f (%.1f m from the bottom), %.2f (%.1f m from the top)", l.name.c_str(), load, low[0], at[0], low[1], at[1]);
  }
  if (const char* d = std::getenv("SKI_LEGACY_DEBUG"); d && std::strstr(d, "roadcover") && transport.loaded()) {
    // (debug: where the drawn ground lies over a road, or falls away under it, along every road's middle and edges)
    for (size_t ri = 0; ri < transport.roads.size(); ri++) {
      const Road& r = transport.roads[ri];
      size_t over = 0, under = 0; double worst = -1e9, low = 1e9; dvec2 at{0}, atLow{0};
      std::string runs;
      size_t from = 0; bool in = false;
      for (size_t i = 0; i < r.X.size(); i++) {
        const size_t k = std::min(i + 1, r.X.size() - 1), q = i ? i - 1 : 0;
        const dvec2 t = glm::normalize(dvec2(r.X[k] - r.X[q], r.Z[k] - r.Z[q]) + dvec2(1e-9, 0));
        double top = -1e9, bot = 1e9;
        for (double o : {-3.0, -1.5, 0.0, 1.5, 3.0}) {   // (against the surface as it is laid there: where two roads join it leans over to the other's level)
          const double x = r.X[i] - t.y * o, z = r.Z[i] + t.x * o, g = world.meshHeight(x, z);
          double ld = 0, ly = r.Y[i];
          if (!r.village && !(transport.roadLevel(x, z, ld, ly) && std::fabs(ly - r.Y[i]) < 3)) ly = r.Y[i];
          top = std::max(top, g - ly); bot = std::min(bot, g - ly);
        }
        if (top > worst) { worst = top; at = {r.X[i], r.Z[i]}; }
        if (bot < low) { low = bot; atLow = {r.X[i], r.Z[i]}; }
        const bool cov = top > 0.06 && !transport.overTunnel(r.X[i], r.Z[i]);
        over += cov; under += bot < -0.5;
        if (cov && !in) from = i;
        if ((!cov || i + 1 == r.X.size()) && (in || cov) && runs.size() < 400) { if (!cov || i + 1 == r.X.size()) { char b[80]; std::snprintf(b, sizeof b, " [%.0f..%.0f m]", double(r.S[from]), double(r.S[i])); runs += b; } }
        in = cov;
      }
      SL_INFO("[roadcover] road %zu%s: %zu points, %zu under snow (worst %+.2f m at %.0f, %.0f), %zu with a gap (%.2f m at %.0f, %.0f)%s", ri, r.village ? " (village)" : "", r.X.size(), over, worst, at.x, at.y, under, low, atLow.x, atLow.y, runs.c_str());
    }
    std::fflush(stdout); std::exit(0);
  }
  if (transport.rail.ok) world.addDeck([&](double x, double z) { return transport.railDeckHeight(x, z); });
  if (transport.express.ok) world.addDeck([&](double x, double z) { return transport.expressDeckHeight(x, z); });
  if (transport.loaded()) world.addDeck([&](double x, double z) { return transport.platformHeight(x, z); }, Transport::PLATFORM_REACH);   // (the platforms: inside their outline one is always on top)
  // (Phase 7) the railways thin the forest (transport.js / expressground.js addCut forest): no trees on the formations
  {
    auto bounds = [](const Line& L, double pad, dvec2& mn, dvec2& mx) {
      mn = dvec2(1e30); mx = dvec2(-1e30);
      for (int i = 0; i < L.n; i++) { mn = glm::min(mn, dvec2(L.X[size_t(i)], L.Z[size_t(i)])); mx = glm::max(mx, dvec2(L.X[size_t(i)], L.Z[size_t(i)])); }
      mn -= dvec2(pad); mx += dvec2(pad);
    };
    auto inSpan = [](const std::vector<Span>& sp, double s, double margin) { for (const Span& t : sp) if (s > t.s0 + margin && s < t.s1 - (t.end ? -1e9 : margin)) return true; return false; };
    if (transport.rail.ok) {
      World::ForestCut c;
      bounds(transport.rail.line, 20, c.bmin, c.bmax);
      c.fn = [&transport, inSpan](double x, double z, double f) {
        Line::Near n = transport.rail.line.nearest(x, z, 16);
        if (n.d > 15 || inSpan(transport.rail.tunnels, n.s, 20)) return f;
        return f * smoothstep(7, 14, n.d);
      };
      world.forestCuts.push_back(c);
    }
    if (transport.express.ok) {
      World::ForestCut c;
      bounds(transport.express.line, 24, c.bmin, c.bmax);
      double off = transport.express.trackOff;
      c.fn = [&transport, inSpan, off](double x, double z, double f) {
        Line::Near n = transport.express.line.nearest(x, z, 20);
        if (n.d > 19.9 || inSpan(transport.express.tunnels, n.s, 20)) return f;
        return f * smoothstep(off + 10, off + 20, n.d);
      };
      world.forestCuts.push_back(c);
    }
  }
  if (const char* d = std::getenv("SKI_LEGACY_DEBUG"); d && std::strstr(d, "treeroad") && transport.loaded()) {
    // (debug: the forest's trees standing on a road, its shoulder, a car park, a junction or a lay-by)
    std::set<std::pair<int64_t, int64_t>> cells;
    for (const Road& r : transport.roads)
      for (size_t i = 0; i < r.X.size(); i++)
        for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++)
          cells.insert({int64_t(std::floor(r.X[i] / Scenery::CELL)) + dx, int64_t(std::floor(r.Z[i] / Scenery::CELL)) + dz});
    size_t hits = 0, n = 0;
    std::vector<Tree> ts;
    for (auto [cx, cz] : cells) {
      Scenery::cellTrees(world, cx, cz, ts);
      for (const Tree& t : ts) {
        n++;
        const double ld = transport.laneDistance(t.x, t.z);
        if (ld < Transport::ROAD_HALF + 2.5 + t.trunk || transport.onTarmac(t.x, t.z)) {
          if (hits < 40) SL_INFO("[treeroad] tree at (%.1f, %.1f) %.1f m from the lane's middle%s", double(t.x), double(t.z), ld, transport.onTarmac(t.x, t.z) ? " (on the tarmac)" : "");
          hits++;
        }
      }
    }
    SL_INFO("[treeroad] %zu of %zu forest trees by the roads stand on a road / shoulder / car park", hits, n);
    // (and by the railways: a trunk within 3.5 m of a track's middle, unless the track runs in a tunnel there)
    std::set<std::pair<int64_t, int64_t>> rc;
    size_t rh = 0, rn = 0;
    auto along = [&](const auto& line, const auto& tunnels, const char* what) {
      rc.clear(); rh = rn = 0;
      for (size_t i = 0; i < line.X.size(); i++) rc.insert({int64_t(std::floor(line.X[i] / Scenery::CELL)), int64_t(std::floor(line.Z[i] / Scenery::CELL))});
      for (auto [cx, cz] : rc) {
        Scenery::cellTrees(world, cx, cz, ts);
        for (const Tree& t : ts) {
          rn++;
          const Line::Near k = line.nearest(t.x, t.z, 12);
          if (k.d > 3.5 || std::any_of(tunnels.begin(), tunnels.end(), [&](const Span& p) { return k.s > p.s0 && k.s < p.s1; })) continue;
          if (rh++ < 10) SL_INFO("[treeroad] tree at (%.1f, %.1f) on the %s", double(t.x), double(t.z), what);
        }
      }
      SL_INFO("[treeroad] %s: %zu of %zu trees on the track", what, rh, rn);
    };
    if (transport.rail.ok) along(transport.rail.line, transport.rail.tunnels, "railway");
    if (transport.express.ok) along(transport.express.line, transport.express.tunnels, "express");
  }
  // (the rocks) vegetation.js onExpressBed / onRailBed: none on the railways' formations or the toes of their cuttings
  // (over a tunnel they may lie on its cover)
  scenery.railBed = [&transport, &courses, &viaducts, &edges, &skiBridges](double x, double z, double size) {
    if (courses.keepsFree(x, z) || viaducts.keepsFree(x, z) || edges.keepsFree(x, z) || skiBridges.keepsFree(x, z)) return true;
    const double reach = 8.5 + size * 0.6;
    if (transport.express.ok) {
      Line::Near n = transport.express.line.nearest(x, z, reach + 1);
      if (n.d < reach) {
        const double L = transport.express.line.length, w = transport.express.line.wrap(n.s), m = 3.2 + 3;   // PORTAL_IN + 3
        bool tunnel = false;
        for (const Span& t : transport.express.tunnels)
          if ((w > t.s0 + m && w < t.s1 - m) || (w - L > t.s0 + m && w - L < t.s1 - m)) tunnel = true;
        if (!tunnel) return true;
      }
    }
    if (transport.rail.ok) {
      Line::Near n = transport.rail.line.nearest(x, z, reach + 1);
      if (n.d < reach) {
        for (const Span& t : transport.rail.tunnels) if (n.s > t.s0 + 20 && n.s < t.s1 - (t.end ? -1e9 : 20)) return false;
        return true;
      }
    }
    return false;
  };
  loadingWhat = "Laying the roads and the railways...";
  loadingFrame("Laying the roads and the railways...");
  RailSweep sweep;
  sweep.initNear(*dev, transport, assets, *plat, paths);
  sweep.build(*dev, transport);
  sweep.buildGuardrails(*dev, transport, world);
  sweep.buildPlatforms(*dev, transport);
  sweep.buildTunnelLamps(*dev, transport);
  sweep.buildPortals(transport, assets);
  std::vector<TunnelMouth> mouths;   // (both railways': the mountain train's first)
  if (transport.loaded()) {
    if (transport.rail.ok) mouths = tunnelMouths(transport.rail.line, transport.rail.tunnels, false);
    if (transport.express.ok) for (const TunnelMouth& t : tunnelMouths(transport.express.line, transport.express.tunnels, true)) mouths.push_back(t);
    std::vector<Terrain::Opening> open;
    for (const TunnelMouth& t : mouths) open.push_back({t.p, t.fx, t.fz, t.rise, t.express ? 6.0 : 2.8, t.express ? 7.3 : 6.45, t.express ? 12.4 : 7.9, t.express ? 11.5 : 9.45});
    // (Jan 2 2027, seen on a test drive: the roads' tunnels never had one. The hill's first steep step stood right in the
    // mouth, a wall of rock with white teeth, and the camera behind your car looked into it as you drove in. Their front
    // face is the first point of the tube, 3 m out of the hill; the headwall's own ground is fine as it is: no wall given)
    std::vector<Terrain::Tube> tubes;
    for (const RoadTunnel& t : transport.tunnels) tubes.push_back({t.pts, t.wi + 0.05, t.hc - 0.2});
    terrain.clearIn(std::move(tubes));
    for (const RoadTunnel& t : transport.tunnels)
      for (const bool end : {false, true}) {
        const dvec3 a = end ? t.pts.back() : t.pts.front(), b = end ? t.pts[t.pts.size() - 2] : t.pts[1];
        const double l = std::hypot(a.x - b.x, a.z - b.z);
        if (l > 0.1) open.push_back({a + dvec3(0, 0.25, 0), (a.x - b.x) / l, (a.z - b.z) / l, (a.y - b.y) / l, t.wi + 0.05, t.hc - 0.2, -1, 0});
      }
    terrain.openAt(std::move(open));
    if (dvec3 p; true) if (dvec2 out; skiBridges.mouth(p, out)) for (TunnelMouth& t : mouths) if (t.express && std::fabs(t.s - VILLAGE_MOUTH) < 2) { t.p = p; t.fx = out.x; t.fz = out.y; t.low = true; }   // (the dark begins where the gallery does)
  }
  if (transport.express.ok) {
    viaducts.build(*dev, transport, world, resort.viaductMat());
    skiBridges.build(*dev, transport, world, resort.viaductMat());
    std::vector<Collider> all = scenery.colliders(); viaducts.addColliders(all); skiBridges.addColliders(all);
    scenery.setColliders(std::move(all));
  }
  RailSigns railSigns;   // (the stations' name boards, departure displays, posters and clocks)
  if (const nlohmann::json* net = resort.transportNet(); net && net->contains("railSigns")) railSigns.init(*dev, resort.fonts(), (*net)["railSigns"]);
  WaySigns waySigns;   // (the village's yellow signposts: the way to the station)
  waySigns.init(*dev, resort.fonts(), [&](double x, double z) { return world.groundHeight(x, z); });
  ChangeSigns changeSigns;   // (from the Legacy Express to the Wolkenspitzbahn and back: a blue board at each)
  changeSigns.init(*dev, resort.fonts(), [&](double x, double z) { return world.groundHeight(x, z); });
  lanes.build(*dev, resort.fonts(), world);
  memAt("rail sweep");
  VehicleModels vmodels;
  vmodels.load(*dev, assets, transport, resort);
  memAt("vehicle models");
  Drive drive(world, scenery, transport, vmodels);
  sweep.bend = &drive.bend;
  TreeFx treeFx(world);   // (branches and snow off the trees you run into)
  CrashFx crashFx(world);   // (sparks, glass and splinters where the car hits something)
  treeFx.load(*dev, assets, scenery);
  BreakFx breakFx(world, scenery, transport, resort, sweep);   // (breakables.js: what the car knocks down, flying and lying)
  Traffic traffic(world, transport, vmodels);
  BusLine buses(world, transport, vmodels);
  Railway railway(world, transport, vmodels);
  Express express(world, transport, vmodels);
  railSigns.next = [&](const std::string& id, bool fast, bool up) {   // (the minutes on the stations' displays)
    double left = 0;
    if (!fast) { for (size_t i = 0; i < transport.rail.stations.size(); i++) if (transport.rail.stations[i].id == id) return railway.nextTrain(int(i), up, left); return -1.0; }
    const int n = int(transport.express.stations.size());
    for (int i = 0; i < n; i++) if (transport.express.stations[size_t(i)].id == id && n > 2) return express.nextTrain(i, (i + (up ? 1 : n - 1)) % n, left);
    return -1.0;
  };
  traffic.density = q.npcScale;
  if (transport.loaded()) { drive.init(); traffic.init(); buses.init(); }
  railway.init();
  express.init();
  railway.scenery = express.scenery = &scenery;
  std::vector<Obb> busBoxes;
  drive.gatherOthers = [&](std::vector<OtherBody>& out) {
    traffic.others(out, drive.pos());
    for (const Obb& b : busBoxes) if (std::hypot(b.x - drive.pos().x, b.z - drive.pos().z) < 20) { OtherBody o; o.box = b; o.mass = 12000; o.kind = 1; out.push_back(o); }
  };
  drive.onKnock = [&](const OtherBody& b, double vx, double vz, double w) {
    double kmh = glm::length(drive.vel() - dvec2(b.vx, b.vz)) * 3.6;
    audio.impact("car", float(std::min(1.0, kmh / 60)));
    if (b.kind == 0) traffic.knock(b.id, vx, vz, w);
  };
  traffic.slide = [&](Sliding& b, double h) { drive.slide(b, h, drive.time()); };   // (a car you bumped into: the guard rails and the walls hold it as they hold yours)
  // (traffic.js hard: what a car swinging out round a wreck may never move into: a guardrail, a building or wall, a
  // parked car, a rock, a tree trunk)
  traffic.hardAt = [&](double x, double z, double r) {
    if (scenery.treeAt(x, z, r, false) || scenery.rockAt(x, z, r, 0.6)) return true;
    if (const auto* near = scenery.collidersNear(x, z))
      for (int ci : *near) {
        const Collider& c = scenery.colliders()[size_t(ci)];
        if (c.soft && !c.rail) continue;
        if (c.r >= 0) { if (std::hypot(x - c.x, z - c.z) < c.r + r) return true; continue; }
        const double cs = std::cos(-c.rot), sn = std::sin(-c.rot), lx = (x - c.x) * cs - (z - c.z) * sn, lz = (x - c.x) * sn + (z - c.z) * cs;
        if (std::fabs(lx) < c.hw + r && std::fabs(lz) < c.hd + r) return true;
      }
    for (int gx = int(std::floor((x - r - 1) / 16)); gx <= int(std::floor((x + r + 1) / 16)); gx++)
      for (int gz = int(std::floor((z - r - 1) / 16)); gz <= int(std::floor((z + r + 1) / 16)); gz++)
        if (const auto* cell = transport.railsNear(gx * 16 + 1, gz * 16 + 1))
          for (int ri : *cell) {
            const Guardrail& g = transport.rails[size_t(ri)];
            const double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = std::max(1e-9, ex * ex + ez * ez);
            const double t = std::clamp(((x - g.ax) * ex + (z - g.az) * ez) / l2, 0.0, 1.0);
            if (std::hypot(g.ax + ex * t - x, g.az + ez * t - z) < r + 0.12) return true;
          }
    for (const Drive::Parked& e : drive.parked) {
      if (e.driving || std::fabs(e.x - x) > 6 || std::fabs(e.z - z) > 6) continue;
      // (a wreck lying rolled: its heading as it lies, as Traffic::planPass sees it)
      const double hy = e.wrecked && e.wreckPose ? std::atan2(e.wreckM[2][0], e.wreckM[2][2]) : e.yaw;
      const double cs = std::cos(hy), sn = std::sin(hy), dx = x - e.x, dz = z - e.z;
      if (std::fabs(dx * cs - dz * sn) < 0.97 + r && std::fabs(dx * sn + dz * cs) < e.length / 2 + r) return true;
    }
    return false;
  };
  VehicleDraw vdraw;
  Player player(world, &scenery);
  player.steadyStraight = opt.autotest;
  // what is drawn stops and carries you on foot (world/solid_map)
  SolidMap solids;
  solids.gather = [&](const dvec2& lo, const dvec2& hi) { return resort.solidSources(lo, hi); };
  solids.ground = [&](double x, double z) { return world.height(x, z); };
  solids.covered = [&](double x, double z, double y) {
    const std::vector<int>* cell = scenery.collidersNear(x, z);
    if (cell) for (int i : *cell) {
      const Collider& c = scenery.colliders()[size_t(i)];
      if (c.top < 1e29 && y > c.top) continue;
      const double dx = x - c.x, dz = z - c.z, m = c.brk > 0 ? 0.6 : 0.05;   // (what a car can knock over leaves nothing standing)
      if (c.r >= 0) { if (std::hypot(dx, dz) < c.r + m) return true; continue; }
      const double cs = std::cos(c.rot), sn = std::sin(c.rot);
      if (std::fabs(dx * cs + dz * sn) < c.hw + m && std::fabs(-dx * sn + dz * cs) < c.hd + m) return true;
    }
    return false;
  };
  world.floorOver = [&solids](double x, double z, double y) { return solids.floor(x, z, y); };
  player.solids = &solids;
  PlayerSkier rig;
  auto rigColour = [&]() { return save.character == "skier_red" ? std::string("drip") : std::string("blue"); };
  if (const char* e = std::getenv("SKI_LEGACY_CHAR0")) save.character = e;   // (debug shots: who the game starts with, before SKI_LEGACY_CHAR changes it as the menu does)
  if (!rig.load(assets, rigColour())) SL_WARN("skier model missing: the player is invisible");
  rig.readyHands(*dev, assets);
  memAt("skier rig");
  // (Phase 4) your garage: the cars you own stand in the Autohaus car park's bays
  if (const char* g = std::getenv("SKI_LEGACY_GARAGE")) {   // (debug, for photos: the cars you own, "id,plate,paint,rims,price;...")
    save.garage.clear();
    std::stringstream all(g);
    for (std::string one; std::getline(all, one, ';');) {
      std::stringstream cs(one);
      Save::Car c;
      std::string price;
      std::getline(cs, c.id, ','); std::getline(cs, c.plate, ','); std::getline(cs, c.paint, ','); std::getline(cs, c.rims, ','); std::getline(cs, price, ',');
      c.price = std::atoi(price.c_str());
      save.garage.push_back(c);
    }
    if (!save.garage.empty()) save.rentalPlate = save.garage[0].plate;
  }
  for (const Save::Car& c : save.garage) {
    int i = drive.addOwned(c.id, c.plate, c.damage);
    if (i < 0) SL_WARN("garage: unknown car %s", c.id.c_str());
    else { drive.dress(i, c.paint, c.rims); drive.parked[size_t(i)].dents = unpackDents(c.dents); }   // (Phase 7: your car's paint; its rims; carrental.js restoreDamage: its dents)
  }
  loadingWhat = "The trail map, the people, the courses...";
  loadingFrame("The trail map, the people, the courses...");
  TrailMap tmap;
  tmap.load(*plat, paths, world, transport, lifts);
  tmap.buildRelief(jobs, world, *dev);
  NavGuide guide;   // (the way to the map's mark: the HUD's next turn, the line on the map)
  guide.load(tmap.navWays());
  tmap.route = &guide.route();
  memAt("trail map");

  // spawn: the village plaza (main.js), or the top of a run on the Legacy face
  Simplex airNoise(4711);
  NightRuns nightRuns;   // (lit at dusk: the nursery hill under the Bunny Chair, and the last stretch of the runs into the village)
  {
    std::vector<NightRuns::Run> nr;
    for (const Piste& p : pistes) {
      if (p.name == "Bunny Hill") nr.push_back({p.name, p.pts, 0, true});
      else if (p.name == "Panorama") nr.push_back({p.name, p.pts, 460, false});
    }
    double gs = 1, gy = 0;
    if (!resort.cannons().empty()) { const glm::dmat4& M = resort.cannons()[0]; gs = std::cbrt(std::fabs(glm::determinant(glm::dmat3(M)))); gy = std::clamp(M[3].y - world.height(M[3].x, M[3].z), -0.3, 1.5); }
    nightRuns.build(*dev, assets, world, scenery, resort.fonts(), nr, gs, gy);
    std::vector<Collider> all = scenery.colliders();
    all.insert(all.end(), nightRuns.colliders().begin(), nightRuns.colliders().end());
    waySigns.addColliders(all); changeSigns.addColliders(all);
    lanes.addColliders(all);
    scenery.setColliders(std::move(all));
  }
  struct Hut { std::string name; double x, z; };
  std::vector<Hut> huts;
  {
    std::vector<uint8_t> b;
    if (paths.readData(*plat, "world.json", b)) {
      auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
      if (!j.is_discarded() && j.contains("layout")) for (auto& h : j["layout"]["huts"]) huts.push_back({h.value("name", std::string("Mountain hut")), h.value("x", 0.0), h.value("z", 0.0)});
    }
  }
  // ---------------------------------------------------------------- (Phase 5) races, jobs, rescue, chalets, people, weather
  PlayData playData;
  if (const nlohmann::json* pj = resort.playData()) playData.load(*pj, resort.playBin());
  if (raceData.is_object()) playData.setLanes(raceData);
  for (const Course& c : playData.courses) for (const RampSurface& r : c.ramps) world.addRamp(r);   // (the courses' jumps, walkable)
  tmap.setPlay(&playData);
  HeliParts heliParts = loadHeliParts(resort);   // (the helicopter's parts and the ward, built from the play pack before its bin goes)
  transport.railModels = nullptr;   // (Phase 7: the packs' json / bins are not needed any more)
  resort.releaseLoadData();
  memAt("packs released");
  Shapes shapes;
  shapes.init(*dev);
  People people;
  people.load(assets, world);
  memAt("people");
  courses.build(*dev, assets, world, playData, resort.fonts(), people.fanKits);
  edges.build(*dev, world, resort.fonts());
  { std::vector<Collider> all = scenery.colliders(); courses.addColliders(all); edges.addColliders(all); scenery.setColliders(std::move(all)); }
  memAt("race courses");
  PeopleSim folk;
  Npcs npcs;
  folk.setKinds(people.fanKinds, people.skierKinds);
  folk.setKits(people.fanKits);   // (the townsfolk: fans.js's crowd people)
  {
    std::vector<std::vector<dvec2>> pl;
    for (auto& ps : pistes) pl.push_back(LiftLanes::whole(ps.name, ps.pts));   // (from the lift, and down to the next one)
    folk.shapes = &shapes;
    folk.init(world, pl, int((opt.autotest ? 28 : 78) * q.npcScale), std::max(2, int((opt.autotest ? 6 : 20) * q.npcScale)));
    npcs.drags = &drags;
    npcs.init(people, *dev, world, pl, q);   // (npcs.js: the resort's skiers and walkers, the far skiers)
  }
  memAt("npcs");
  Weather weather;
  weather.init(unsigned(plat->timeSeconds() * 1000) ^ 0x5eedu, opt.autotest);
  PlayCtx pc;
  pc.plat = plat.get(); pc.world = &world; pc.scenery = &scenery; pc.transport = &transport; pc.player = &player; pc.drive = &drive; pc.traffic = &traffic;
  pc.save = &save; pc.input = &input; pc.people = &people; pc.folk = &folk; pc.shapes = &shapes; pc.lifts = &lifts; pc.weather = &weather; pc.assets = &assets;
  pc.dev = dev.get(); pc.fonts = &resort.fonts(); pc.data = &playData; pc.courses = &courses; pc.autotest = opt.autotest; pc.skier = &rig;
  for (auto& ps : pistes) pc.pistes.push_back({ps.name, ps.pts});
  Interiors rooms(pc);
  Beside beside(*dev);   // (what is loaded while the game runs; after all it works for, so it goes first)
  WindowView windows(pc);                      // (the rooms' windows: the world outside, live on High and up)
  windows.misty = !q.liveWindows;              // (below High: a misty pane, no world drawn for it)
  ShopWalk shops(pc, resort);   // (the other shops: their rooms where they stand)
  shops.open();
  Showroom showroom(pc, rooms, vmodels, windows);   // (the Autohaus: its cars, the configurator's live car, the salesman, the doors)
  world.addDeck([&](double x, double z) { return rooms.deck(x, z); });
  world.addDeck([&](double x, double z) { return rooms.lowerDeck(x, z); });
  world.addDeck([&](double x, double z) { return rooms.upperDeck(x, z); });
  LiveScreens screens(pc, buses, railway, express);   // (the halls' and shops' screens)
  screens.inside = &rooms;
  screens.place();
  Races races(pc);
  Jobs oddJobs(pc);
  RoadHits roadHits(pc, rooms);
  HospitalWard ward(pc, rooms, windows);
  ShopRoom shopRoom(pc, rooms, windows, ui);   // (interior.js: the walk-in ski shop's door, podium, views)
  OutfitShop outfitShop(pc, ui, shopRoom);     // (ui/outfitshop.js: the OUTFITS corner)
  world.addDeck([&](double x, double z) { return ward.deck(x, z); });
  Heli heli(pc, ward);
  PeopleBump peopleBump;       // (walking into people: you slide round them)
  MpContact mpContact;         // (online: who ran into you)
  MpRails mpRails;             // (online: the guard rails the others bend)
  std::vector<std::string> mpRailAsk;   // (debug: mplive) "railsee|railhit <deg> <km/h>", "raillog"
  BotRescue botRescue(heli);   // (the helicopter for a skier you ran into at over 100 km/h)
  botRescue.who = {[&](int id, dvec3& at, bool& down) { return npcs.lies(id, at, down); }, [&](int id) { npcs.helpUp(id); }, [&](int id) { return npcs.stands(id); },
                   [&](int id, const dvec3& seat, double yaw) { npcs.hang(id, seat, yaw); }, [&](int id) { npcs.taken(id); }};
  npcs.onHurt = [&](int id) { botRescue.call(id); };
  Chalets chalets(pc, rooms, windows);
  memAt("rooms, windows, showroom");
  Werkstatt werk(pc);                          // (werkstatt.js: the repair garage beside the Autohaus)
  rooms.made(true); rooms.made(false);          // (the ski shop's and the Autohaus's rooms: loaded now, not at the door)
  ward.load(assets, heliParts.ward);
  heli.setModels(vmodels);
  heli.load(assets, heliParts);
  heliParts = HeliParts{};
  memAt("ward, heli");
  chalets.load(assets, paths.publicRoot);
  tmap.live = [&](TrailMap::Live& L) { L.ownChalet = chalets.owned() ? chalets.ownedHouse() : -1; };
  Snowmobiles sleds(pc);
  sleds.load(assets);
  sleds.place();
  memAt("chalets, sleds");
  // (Phase 7) lamps' light pools, car lights and plates, snowmaking, flags, snowcats
  SceneFx sfx;
  BusLamps busLamps;
  std::vector<BusLamp> busLit;
  HeadLamp headLamp;   // (Dec 31 2026) the lamp on your helmet: on by itself in the dark; the car's light key switches it
  HeadLamp::Shine lampOwn;
  double lampK = 0;
  bool lampOff = false;
  {
    std::vector<std::vector<dvec2>> pl;
    for (auto& ps : pistes) pl.push_back(ps.pts);
    sfx.init(*dev, assets, resort, world, resort.fonts(), pl, &playData, q.npcScale, q.lodScale);
    sfx.carLamps.init(*dev); sfx.carLamps.load(*plat, paths);
    for (const NightRuns::Gun& g : nightRuns.guns()) sfx.addGun(g.pos, g.dir);
  }
  std::shared_ptr<Model> jobBoard = assets.model("job_board", ModelLoadOptions{});
  memAt("scene fx");
  VehicleDraw snowDraw;
  Transition trans;   // the scenes between two places (transition.js): the dark dip with the logo, the title card
  bool rescueResumed = false;
  // (impound.js) a car of yours towed to the impound row: locked until the next game day
  drive.locked = [&](const Drive::Parked& e) -> std::string { if (e.wreckPose && e.damage < 100 && e.wrecked) return "On the tow truck"; return e.impoundDay > save.day ? "Impounded \xC2\xB7 available tomorrow at the Autohaus car park" : ""; };
  {
    nlohmann::json& imp = save.data("impound", nlohmann::json::array());
    for (auto& r : imp) for (auto& e : drive.parked) if (e.owned && e.plate == r.value("plate", std::string())) e.impoundDay = r.value("day", 0);
  }
  const Piste* run = nullptr;
  for (auto& ps : pistes) if (ps.peak == "legacy" && ps.pts.size() > 20) { run = &ps; break; }
  if (!run && !pistes.empty()) run = &pistes[0];
  // (debug: SKI_LEGACY_RUN=<part of a piste's name>: the autotest skis that one; "?" lists them)
  if (const char* e = std::getenv("SKI_LEGACY_RUN")) for (auto& ps : pistes) {
    if (e[0] == '?') SL_INFO("[debug] piste '%s' diff %d peak %s, %zu points", ps.name.c_str(), ps.diff, ps.peak.c_str(), ps.pts.size());
    else if (ps.name.find(e) != std::string::npos && ps.pts.size() > 10) { run = &ps; break; }
  }
  bool onPiste = (opt.spawn == "piste" || (opt.autotest && opt.spawn.empty())) && run;
  if (onPiste) {
    size_t r0 = 3;
    if (const char* e = std::getenv("SKI_LEGACY_RUNAT")) r0 = std::min(run->pts.size() - 6, size_t(std::max(0, std::atoi(e))));   // (debug: from that point of the piste on)
    dvec2 a = run->pts[r0], b = run->pts[r0 + 5];
    player.teleport(a.x, a.y, std::atan2(b.x - a.x, b.y - a.y));
    player.setSkisOn(true);
    SL_INFO("spawn: top of %s (%.0f, %.0f), %.0f m", run->name.c_str(), a.x, a.y, player.pos.y + ALT0);
  } else player.teleport(4, 34, PI);
  if (const char* e = std::getenv("SKI_LEGACY_AT")) { double x = 0, z = 0, hd = 0; if (std::sscanf(e, "%lf,%lf,%lf", &x, &z, &hd) >= 2) player.teleport(x, z, hd); }   // (debug: start standing there)

  Camera cam;
  Camera viewCam;   // (the world's camera: yours, or inside a room with windows the one carried to where the house stands)
  cam.farZ = q.farZ;
  Lighting dayLight;
  dayLight.toneMap = opt.toneMap;
  double hour = opt.hour >= 0 ? std::fmod(opt.hour, 24.0) : opt.autotest ? 10.0 : std::fmod(std::max(0.0, save.hour), 24.0);
  Lighting light = timeOfDay(hour, dayLight);
  player.frameUpdate(0.016, 1, {}, {});
  player.cameraFor(cam);
  terrain.finish(cam.pos);
  scenery.finish(cam.pos);
  resort.update(0, cam.pos);
  memAt("streamed in");
  resort.finishStreaming(cam.pos);
  if (opt.menu && !opt.autotest) { const dvec3 top(112, world.height(112, -2076) + 1.6, -2076); terrain.finish(top); scenery.finish(top); }   // (and the main menu's summit)
  dev->memTag("after the load (streamed, built during play)");
  memAt("loaded");
  memTable(500);
  if (memLog && std::strstr(std::getenv("SKI_LEGACY_DEBUG"), "memquit")) { std::fflush(nullptr); std::_Exit(0); }   // (the load only)
  assets.logLateLoads = hitchTest;
  drive.readyInstruments();   // (what all cars' instruments share: 50 ms, not at the first car's page)
  vmodels.late = true; vmodels.beside = &beside; races.beside = &beside; chalets.beside = &beside;
  races.crashPlace = {&world, &scenery, &solids};
  werk.prepare(beside); screens.garage = &werk;
  people.fetchTravellers(beside);
  beside.finish("rooms/werk_out"); beside.finish("rooms/werk_snow");   // (the garage's house stands there from the first picture on)
  {   // (what the houses' windows mirror: read, unpacked and packed beside the game)
    auto got = std::make_shared<gfx::Texture>();
    beside.add("the street in the windows", [got, &assets](gfx::DeferDevice& d) { *got = streetMirror(d, assets); },
               [&renderer, got] { if (*got) renderer.setStreetMirror(*got, STREET_SPOTS); });
  }
  rooms.prepare(beside); shops.prepare(beside); windows.prepare(beside); sfx.beside = &beside; showroom.prepare(beside, sfx);
  dev->gpuTiming(hitchTest || (std::getenv("SKI_LEGACY_DEBUG") && std::strstr(std::getenv("SKI_LEGACY_DEBUG"), "winlive")));   // (,winlive: the GPU's time by pass too)
  assets.onLoaded = nullptr;   // (models loaded later, in play, do not draw the loading screen)
  shells::finish(*dev);
  if (quitWhileLoading) { audio.stop(*plat); return 0; }
  SL_INFO("world ready in %.2f s: %zu terrain nodes, %zu trees in range, %zu resort props, %zu lifts, %.0f MB textures (GPU: textures %.0f MB, buffers %.0f MB; RSS %.0f MB)", plat->timeSeconds() - t0,
          terrain.nodeCount(), scenery.treesDrawn(), resort.propCount(), lifts.lines().size(), assets.textureBytes() / 1048576.0,
          dev->textureBytes() / 1048576.0, dev->bufferBytes() / 1048576.0, plat->memoryBytes() / 1048576.0);

  int settle = 6;   // (frames that may stay unseen till the near pictures are there)
  pictures.hurry(1);
  const bool streamLog = std::getenv("SKI_LEGACY_STREAMLOG") != nullptr;
  double streamLogAt = 0;
  GroundMap groundMap;
  CloudScenery clouds;   // (atmosphere.js: the cumulus impostors and the overcast deck)
  // profiling toggles: SKI_LEGACY_DEBUG=noterrain,notrees,novillage,noskier
  std::string dbg = std::getenv("SKI_LEGACY_DEBUG") ? std::getenv("SKI_LEGACY_DEBUG") : "";
  auto off = [&](const char* k) { return dbg.find(k) != std::string::npos; };
  if (off("ridelog")) { railway.smoothCheck(); express.smoothCheck(); }
  bool drawTerrain = !off("noterrain"), drawTrees = !off("notrees"), drawVillage = !off("novillage"), drawSkier = !off("noskier");
  bool running = true, paused = false, qualityRestart = false;
  if (off("railclear")) { railClearance(resort, transport); running = false; }
  if (off("villagecheck")) { villageCheck(world, lifts, transport); running = false; }   // (debug: the village's pieces against the railways, roads, lifts, pistes, paths, each other, the ground: game/villagecheck.h)   // (debug: the trains' swept volume against what the packs place: game/railclear.h)
  bool vehTest = off("vehtest");   // (debug: the autotest starts with the Phase 3 vehicles)
  double acc = 0, last = plat->timeSeconds(), fpsT = 0, fps = 0, simTime = 0;
  int fpsN = 0, frame = 0;
  double startT = plat->timeSeconds();
  std::string toast;
  double toastUntil = 0, toastShownUntil = 0;
  int nCrash = 0, nLand = 0;
  double maxSpeed = 0;
  dvec3 startPos = player.pos;
  PlayerControls ctl;

  // ---------------------------------------------------------------- (Phase 4) menus, HUD, economy
  Hud hud;
  trans.init(*dev, *plat, paths);
  Menus menus(ui, save, input, *plat);
  NavBuilder navBuilder;
  bool wasUiOpen = false;
  bool started = !opt.menu || opt.autotest;   // in the game (else the main menu over the live world)
  bool showcaseOn = false;
  double showcaseYaw = PI * 0.85, menuT = 0;
  dvec3 summitAt(0);                      // (the main menu's skier: where they stand, which way they face)
  double summitYaw = 0;
  bool summitWas = false, streamIn = false;
  auto flash = [&](const std::string& t, Hud::Flash k) { hud.flash(t, k, simTime); if (mptest) SL_INFO("[mptest] flash: %s", t.c_str()); };
  auto fmtM = [](int64_t v) {
    std::string n = std::to_string(v < 0 ? -v : v), o;
    for (size_t i = 0; i < n.size(); i++) { if (i && (n.size() - i) % 3 == 0) o += ','; o += n[i]; }
    return (v < 0 ? "-$" : "$") + o;
  };
  // money: spend (refused when short: "Not enough money ($N needed)", economy.js spend), earn
  auto spend = [&](int64_t amount, bool force = false) {
    if (!save.spend(amount, force)) { flash("Not enough money (" + fmtM(amount) + " needed)", Hud::Flash::Bad); audio.play("error"); return false; }
    save.write(*plat);
    if (amount > 0) audio.play("cash");
    return true;
  };
  // the SETTINGS values applied (main.js onSetting); "" = all
  float fovSetting = 65;
  int fpsCap = 0;
  // the 3D's resolution (engine/dynres.h): from what was right here the last time, or a guess by the graphics chip and the
  // screen, then by what the frames really take. (The tests draw at the full size, or at SKI_LEGACY_DYN=0.7.)
  DynRes dyn;
  GpuPace pace;          // (never more than one picture ahead of the chip, and how long it takes: engine/frame_pace.h)
  FrameClock steady;
  double dynTop = 1;     // (the largest it may get for now: the buffers are made for that)
  auto wall = [&] { return plat->timeSeconds(); };
  static const double dynTest = [] { const char* e = std::getenv("SKI_LEGACY_DYN"); return e ? std::clamp(std::atof(e), 0.3, 1.0) : 0.0; }();
  const bool dynOn = !opt.autotest && !mptest;
  auto dynScaleOf = [&]() {
    const double own = std::clamp(save.setting("renderScale", 1), 0.5, 1.0);   // (SETTINGS: render scale)
    return float(own * (dynOn ? dyn.scale() : dynTest > 0 ? dynTest : 1.0));
  };
  auto dynBegin = [&]() {
    const double px = double(std::max(1, renderer.width())) * double(std::max(1, renderer.height()));
    const double last = save.setting("dynRes", 0);
    const double guess = q.firstScale(gpu, px);
    const double start = last > 0 ? std::clamp(last, guess * 0.85, 1.0) : guess;
    dynTop = std::min(1.0, start * 1.2);
    dyn.begin(start, q.leastScale(), dynTop);
    SL_INFO("3D resolution: starts at %.0f %% of %d x %d (%s graphics chip, %d MB of memory)", dyn.scale() * 100, renderer.width(), renderer.height(), gpuClassName(gpu), plat->systemMemoryMB());
  };
  if (dynOn) dynBegin();
  auto applySetting = [&](const std::string& k) {
    bool all = k.empty();
    if (all || k == "renderScale") {
      renderer.setTopScale(float(std::clamp(save.setting("renderScale", 1), 0.5, 1.0) * (dynOn ? dynTop : 1.0)));
      renderer.setRenderScale(dynScaleOf());
    }
    if (all || k == "shadows") renderer.shadowsOn = save.settingOn("shadows");
    if (all || k == "bloom") renderer.bloomOn = save.settingOn("bloom");
    if (all || k == "brightness") dayLight.exposure = float(0.72 * std::clamp(save.setting("brightness", 1), 0.7, 1.3));
    if (all || k == "fpsCap") fpsCap = int(save.setting("fpsCap", 0));
    if ((all && !opt.autotest) || k == "fullscreen") { bool fs = save.settingOn("fullscreen"); if (plat->fullscreen() != fs && !opt.autotest) plat->setFullscreen(fs); }
    if (all || k == "volume" || k == "sfxVolume" || k == "musicVolume" || k == "voiceVolume")
      audio.setVolumes(float(save.setting("volume", 0.8)), float(save.setting("musicVolume", 0.7)), float(save.setting("sfxVolume", 1)), float(save.setting("voiceVolume", 0.95)));
    if (all || k == "muteUnfocused") audio.setFocused(true, save.settingOn("muteUnfocused"));
    if (all || k == "sensitivity") input.mouseSens = float(save.setting("sensitivity", 1));
    if (all || k == "padSens") input.padSens = float(save.setting("padSens", 1));
    if (all || k == "invertY") input.invertY = save.settingOn("invertY");
    if (all || k == "vibration") input.vibration = save.settingOn("vibration");
    if (all || k == "fov") fovSetting = float(save.setting("fov", 65));
    // (quality.js setQuality applies at once: here the preset is built into the shaders and the loaded textures, so the
    // game saves and restarts itself straight into the new preset, without the intro)
#if defined(_WIN32)
    if (k == "quality") flash("Graphics preset saved: it applies the next time the game starts", Hud::Flash::Good);
#else
    if (k == "quality" && !opt.autotest && !mptest) { qualityRestart = true; running = false; }
#endif
    if (!all) save.write(*plat);
  };
  applySetting("");
  if (save.settingStr("defaultView", "third") == "first") player.view = Player::View::First;
  // (Phase 5) the services the gameplay systems use
  pc.menus = &menus; pc.hud = &hud;
  pc.flash = [&](const std::string& t, int k) { flash(t, k == 1 ? Hud::Flash::Bad : k == 2 ? Hud::Flash::Gold : Hud::Flash::Good); };
  pc.spend = [&](int64_t a) { return spend(a); };
  pc.earn = [&](int64_t a) { save.earn(a); save.markDirty(); };
  pc.charge = [&](int64_t a) { save.spend(a, true); save.markDirty(); };
  pc.money = [&](int64_t v) { return fmtM(v); };
  pc.teleport = [&](double x, double z, double h, bool skis) { player.setSkisOn(skis); player.teleport(x, z, h); };
  pc.mark = [&](double x, double z, const std::string& l) { tmap.mark.on = true; tmap.mark.x = x; tmap.mark.z = z; tmap.mark.label = l; };
  pc.unmark = [&]() { tmap.mark.on = false; };
  // (transition.js: the dip to dark with the logo, the title card over a race's start; the autotest's moves stay
  // instant: its screenshots follow them at once)
  pc.fade = [&]() { if ((!opt.autotest || off("fadetest")) && !mptest) trans.fade(); };   // (fadetest: the debug runs with the real fades)
  pc.titleCard = [&](const std::string& label) { if (!opt.autotest && !mptest) trans.teleport(label); };
  pc.covered = [&]() { return trans.holdsFrame() || trans.covered(); };
  pc.trails = &trails;
  // presentation/index.js: slow motion on big moments (a big air, a photo finish). The autotest keeps real
  // time (its phases count frames) unless SKI_LEGACY_DEBUG=slowmo
  Presentation pres;
  pres.enabled = !opt.autotest || off("slowmo");
  pc.slowMo = [&](double scale, double easeIn, double hold, double easeOut, const char* reason) { return pres.slowMo(scale, easeIn, hold, easeOut, reason ? reason : ""); };
  pc.slowCancel = [&]() { pres.cancel(); };
  pc.roomModel = [&](const std::string& id) { return resort.roomModel(id); };

  // ---------------------------------------------------------------- (Phase 6) multiplayer: the session and its glue
  // (the host's hooks are filled in below, once the rides and the shops exist; net/session.js's main.js context)
  Multiplayer mp{MpHost{}};
  MpView mpv;
  net::HttpGet mpHealth;
  std::string mpHealthLine;
  {
    const char* env = std::getenv("SKI_LEGACY_SERVER");
    mp.url = !opt.mptest.empty() ? opt.mptest : !opt.server.empty() ? opt.server : env && *env ? std::string(env) : std::string(net::kDefaultServerUrl);
  }
  bool aiOn = true;            // (multiplayer: no traffic, townsfolk or decorative cars: the other players instead)
  int mpRaceRid = -1;
  bool mpWxSynced = false;     // (the world's weather shown settled once after a join / resume)
  pc.earnFrom = [&](int64_t a, const std::string& source) {
    if (mp.active()) {
      // (the server's earn: at most $6,000 a payout for 'job', $2,000 for 'sell'; a race's prize alone against the AI
      // field can be more (up to $11,750): paid in parts, the server's hourly cap still applies)
      const std::string src = source == "sell" ? "sell" : "job";
      const int64_t cap = src == "sell" ? 2000 : 6000;
      for (int64_t left = a; left > 0; left -= cap) mp.earn(std::min(left, cap), src);
    }
    else { save.earn(a); save.markDirty(); }
  };
  pc.earn = [&](int64_t a) { pc.earnFrom(a, "job"); };
  pc.raceSolo = [&](const std::string& race) {
    mpRaceRid = -1;
    mp.net.request("raceSolo", {{"race", race}}, [&](const net::NetResult& r) { if (r.ok) mpRaceRid = int(r.d.value("rid", -1)); });
  };
  // (session.js raceJoin / raceLeave, main.js mpCourseInteraction / mpQueueWatch) the race queue with the others
  dvec2 mpQueueAt(0);
  pc.raceJoin = [&](const std::string& race) {
    mp.raceJoin(race, [&](bool ok, const std::string&) { if (ok) mpQueueAt = dvec2(player.pos.x, player.pos.z); });
  };
  pc.raceLeave = [&]() { mp.raceLeave(); };
  pc.raceQueue = [&](const std::string& race) {
    PlayCtx::RaceQueue q;
    if (const Json* j = mp.raceQueue(race)) { q.n = j->value("n", 0); q.max = j->value("max", 14); q.wait = j->value("waitMs", 30000.0) / 1000; }
    q.startIn = mp.raceQueueIn(race);
    q.mine = mp.raceQueued == race;
    return q;
  };
  pc.raceRivals = [&]() {
    std::vector<PlayCtx::RaceRival> out;
    if (!mp.raceStart_.is_object() && mp.raceResult.is_object() && mp.raceResult.contains("order")) {   // (the server's result is in: its order)
      for (auto& o : mp.raceResult["order"]) {
        if (o.value("pid", 0) == mp.pid) continue;
        PlayCtx::RaceRival r; r.name = o.value("name", std::string("?")); r.dnf = o.value("dnf", false);
        if (o.contains("time") && o["time"].is_number()) r.time = o["time"].get<double>() / 1000;
        out.push_back(r);
      }
      return out;
    }
    const Json& st = mp.raceStart_.is_object() ? mp.raceStart_ : Json::object();
    if (st.contains("grid"))
      for (auto& g : st["grid"]) {
        const int p = g.value("pid", 0);
        if (p == mp.pid) continue;
        PlayCtx::RaceRival r; r.name = g.value("name", std::string("?"));
        auto it = mp.raceDone.find(p);
        if (it != mp.raceDone.end()) { r.dnf = it->second.value("dnf", false); if (it->second.contains("time") && it->second["time"].is_number()) r.time = it->second["time"].get<double>() / 1000; }
        out.push_back(r);
      }
    return out;
  };
  pc.raceOwn = [&]() {
    PlayCtx::RaceOwn o;
    if (!mp.raceStart_.is_object() && mp.raceResult.is_object() && mp.raceResult.contains("order")) {
      for (auto& e : mp.raceResult["order"]) if (e.value("pid", 0) == mp.pid) {
        if (e.contains("time") && e["time"].is_number()) o.time = e["time"].get<double>() / 1000;
        o.place = e.value("place", 0); o.final = true;
      }
    } else if (auto it = mp.raceDone.find(mp.pid); it != mp.raceDone.end() && it->second.contains("time") && it->second["time"].is_number()) o.time = it->second["time"].get<double>() / 1000;
    return o;
  };
  pc.racePrize = [&]() {
    if (!mp.raceResult.is_object() || !mp.raceResult.contains("order")) return -1;
    for (auto& o : mp.raceResult["order"]) if (o.value("pid", 0) == mp.pid) return int(o.value("prize", 0.0));
    return -1;
  };
  mp.raceName = [&](const std::string& race) {
    if (const Course* c = races.courseById(race)) return c->name;
    if (pc.data) for (const Course& c : pc.data->busRaces) if (c.id == race) return c.name;
    return race;
  };
  pc.raceFinished = [&](double raw, double penalty, bool dnf) {
    if (mpRaceRid < 0) return;
    mp.net.request("raceFinish", {{"rid", mpRaceRid}, {"time", std::llround((raw + penalty) * 1000)}, {"raw", std::llround(raw * 1000)}, {"pen", std::llround(penalty * 1000)}, {"dnf", dnf}}, [](const net::NetResult&) {});
    mpRaceRid = -1;
  };

  // riding a lift (main.js boardLift / leaveLift)
  Player::View viewBeforeRide = player.view;
  bool restoreView = false;
  int strikes = 0;
  double lastStrikeAt = -1e9;
  bool struck = false;   // (the fall you are in has been counted)
  // (Phase 6, transit.js liftGate / liftTry) multiplayer: the lifts run on the shared timelines, so you wait for the real
  // cabin: a seat in the next one is claimed at the server, you get in when it has come round to the boarding point
  struct MpLift { bool pending = false, wait = false, ready = false, queued = false; Lifts::Station st; bool up = true; int idx = -1, seat = -1; double target = 0; dvec2 near{0}; std::string full; } mpLift;
  std::string mpSeatWant;
  int mpSeatAsk = -1; double mpSeatAt = 0;   // (the seat you asked for, and when)
  int mpSeatNo = -1;   // (the seat the server gave you on the shared vehicle you ride)
  struct MpBusWait { bool on = false; int from = -1, to = -1; } mpBusWait;
  struct MpTrainWait { bool on = false, rail = true, up = true; int from = -1, to = -1; bool go = false; double checkT = 0, next = -1, left = 0; } mpTrain;   // (at the platform for the shared train)
  double mpBusWaitT = -1;   // (transit.js busWait: at the stop for a shared bus going your way)
  auto busHoldOf = [](const nlohmann::json& x) {   // (a busHold record / broadcast -> bus.js setHold)
    BusLine::Hold h;
    h.bus = x.value("bus", std::string()); h.clear = x.value("clear", false);
    auto num = [&](const char* k) { return x.contains(k) && x[k].is_number() ? x[k].get<double>() : 0.0; };
    h.d = x.contains("d") && x["d"].is_number() ? x["d"].get<double>() : NAN; h.dd = num("dd"); h.sh = num("sh"); h.sv = num("sv"); h.bt = num("bt");
    h.at = x.contains("at") && x["at"].is_number() ? x["at"].get<double>() : NAN; h.ram = x.value("ram", false) == true; h.own = int(num("own"));
    return h;
  };
  MpLive mpLive;                                                        // (debug: game/mp_live.h)
  std::function<void(const std::vector<std::string>&)> mpLiveCmd;       // (its commands of the systems below)
  std::function<void()> mpLiveLog;
  std::function<void(const Lifts::Station&, bool)> boardLiftFn;
  LiftCrowd liftCrowd;                           // (the queues and riders of the lifts)
  LiftBoarding boarding(player, world, lifts, liftCrowd);   // (through the queue, onto the chair, off it again: game/lift_board.h)
  SnowDrifts drifts;                             // (the snow banked against the houses' walls, laid before the first frame)
  PloughBanks banks;                             // (the snow ploughed aside along the roads and lanes)
  VillagePaving paving;                          // (the village's streets and paths, one surface)
  bool driftsLaid = false;
  int boardCar = -1;                              // (the car it picked for boardLift; -1: at once)
  bool queueTest = false;   // (autotest: the gondola ride with its queue and boarding scene, as you do it)
  // (multiplayer) the others' seats on a shared vehicle; the seat to ask for: beside them; who goes through a cabin's doors before you
  auto mpSeatsOf = [&](const std::string& key) {
    std::vector<int> o;
    auto it = mp.seats.find(key);
    if (it != mp.seats.end() && it->second.is_array()) for (const auto& q : it->second) if (q.is_array() && q.size() > 1 && q[0].is_number() && q[1].is_number() && q[1].get<int>() != mp.pid) o.push_back(q[0].get<int>());
    return o;
  };
  railway.takenOn = [&](int t) { return mp.active() ? mpSeatsOf("train|rail-" + std::to_string(t)) : std::vector<int>(); };
  express.takenOn = [&](int t) { return mp.active() ? mpSeatsOf("express|" + express.vehicleOf(t)) : std::vector<int>(); };
  buses.takenOn = [&](int k) { return mp.active() ? mpSeatsOf("bus|bus:" + std::to_string(k)) : std::vector<int>(); };
  static constexpr int CABIN_ORDER[6] = {1, 4, 0, 3, 2, 5};
  auto mpFreeSeat = [&](const LiftLine& line, const std::string& key) {
    const std::vector<int> o = mpSeatsOf(key);
    auto held = [&](int k) { return std::find(o.begin(), o.end(), k) != o.end(); };
    if (line.gondola) { for (int k : CABIN_ORDER) if (!held(k)) return k; return 1; }
    int best = line.preferredSeat(); double bd = 1e9;
    for (int k = 0; k < line.seatCount(); k++) {
      if (held(k)) continue;
      double d = 0.1 * std::abs(k - line.preferredSeat());
      if (!o.empty()) { int n = 99; for (int q : o) n = std::min(n, std::abs(q - k)); d += n; }
      if (d < bd) { bd = d; best = k; }
    }
    return best;
  };
  auto mpRank = [&](const std::string& key, int seat) {
    const std::vector<int> o = mpSeatsOf(key);
    int n = 0;
    for (int k : CABIN_ORDER) { if (k == seat) break; if (std::find(o.begin(), o.end(), k) != o.end()) n++; }
    return n;
  };
  std::optional<Lifts::Station> midGear;   // (a gondola's middle station: the skis still coming off)
  auto boardLift = [&](const Lifts::Station& st, bool up) {
    LiftLine& line = *st.line;
    // (Phase 4, main.js boardLift) skis first; gondolas are free, a chairlift costs its price (or a day pass); riding a chairlift down is free, a gondola only goes up
    if (line.gondola && !up) return;
    if (line.gondola && st.mid && player.skisOn) {   // (no ramp there: the skis off by hand where you stand, then in)
      if (!player.changing()) player.changeSkis(true);
      if (player.changing()) { midGear = st; return; }
      player.setSkisOn(false);
    }
    if (save.skis.empty()) { flash("Buy skis first - the ski shop in Legacy Village", Hud::Flash::Bad); return; }
    const bool mpPick = mp.active() && lifts.mp() && mpLift.ready && mpLift.st.line == &line && mpLift.up == up && mpLift.st.mid == st.mid;
    if (mp.active() && lifts.mp() && !mpPick) {
      if (mpLift.pending || (mpLift.wait && mpLift.st.line == &line && mpLift.up == up && mpLift.st.mid == st.mid)) return;
      const double target = Lifts::boardTarget(line, up, st.mid);
      LiftLine::Next nc = line.nextCar(target);
      const std::string keyBase = std::string(line.gondola ? "gondola" : "chair") + "|L" + std::to_string(&line - lifts.lines().data()) + "-";
      if (!st.mid) {
        // (Dec 29 2026, the user: "so other ppl can sit with you in the ski lift") the car others wait for already, while you
        // can still get there; else the next one there is time for, one later with a friend on their way to the lift
        const double L2 = 2 * line.L, need = boarding.needs(line, up);
        const dvec3 end = up ? line.bottom : line.top;
        bool company = false;
        for (auto& [id, r] : mp.players) company = company || (r.ok && r.veh.empty() && r.interior.empty() && std::hypot(r.sm.x - end.x, r.sm.z - end.z) < 34);
        double with = 1e18, alone = 1e18;
        LiftLine::Next a, b;
        for (size_t i = 0; i < line.s.size(); i++) {
          const double d = std::fmod(std::fmod(target - line.s[i], L2) + L2, L2);
          if (d > line.L) continue;
          const double t = line.travelTime(line.s[i], d);
          const int n = int(mpSeatsOf(keyBase + std::to_string(i)).size());
          if (n >= line.seatCount()) continue;
          if (n > 0 && t > need - 1.5 && t < with) { with = t; a = LiftLine::Next{int(i), t}; }
          if (t > need + (company ? 6 : 0) && t < alone) { alone = t; b = LiftLine::Next{int(i), t}; }
        }
        if (a.idx >= 0) nc = a; else if (b.idx >= 0) nc = b;
      }
      if (nc.idx < 0) return;
      const std::string kind = line.gondola ? "gondola" : "chair", v = "L" + std::to_string(&line - lifts.lines().data()) + "-" + std::to_string(nc.idx);
      const char* what = line.gondola ? "Cabin" : "Chair";
      if (mpLift.queued && v == mpLift.full) return;   // (the full one has not gone by yet)
      const dvec2 near = st.mid && line.hasMid ? dvec2(line.mid.x, line.mid.z) : up ? dvec2(line.bottom.x, line.bottom.z) : dvec2(line.top.x, line.top.z);
      mpLift.pending = true; mpLift.wait = false; mpLift.queued = false;
      mp.claimSeat(kind, v, line.seatCount(), [&, st, up, target, near, kind, v, what, idx = nc.idx](bool ok, const nlohmann::json& d) {
        mpLift.pending = false;
        if (!mp.active()) return;
        if (ok) { mpSeatNo = d.value("seat", -1); mpLift.wait = true; mpLift.st = st; mpLift.up = up; mpLift.idx = idx; mpLift.seat = d.value("seat", 0); mpLift.target = target; mpLift.near = near; mpLift.full.clear(); mpSeatWant = kind + "|" + v;
          if (!st.mid) {   // (there on your own feet, as alone: the skis on or off, to your place, onto the seat or through the doors)
            if (!st.line->gondola && !player.skisOn) player.setSkisOn(true);
            boarding.startShared(*st.line, up, idx, mpLift.seat, mpRank(mpSeatWant, mpLift.seat), [&](int) { mpLift.ready = true; boardLiftFn(mpLift.st, mpLift.up); mpLift.ready = false; mpLift.wait = false; if (!lifts.riding()) { mp.releaseSeat(); mpSeatWant.clear(); } });
          } }
        else if (d.value("err", std::string()) == "full") {
          // full: queued for the one after it (asked again once the full one has gone by the boarding point)
          mpLift.queued = true; mpLift.full = v; mpLift.st = st; mpLift.up = up; mpLift.near = near;
          const int cap = d.value("n", 0) > 0 ? d.value("n", 0) : st.line->seatCount();
          flash(std::string(what) + " full (" + std::to_string(cap) + "/" + std::to_string(cap) + ") \xC2\xB7 you're queued for the next one", Hud::Flash::Bad);
        } else flash(net::errText(d.value("err", std::string())), Hud::Flash::Bad);
      }, mpFreeSeat(line, kind + "|" + v));
      return;
    }
    const bool free = line.gondola || save.hasPass() || !up;
    const int price = line.price > 0 ? line.price : Prices::chair;
    // to the car as in real life: the queue, the gate, the mat (not on the server: its cabins are waited for above; not
    // at a gondola's mid-station; again while on the way: straight in)
    if (!mpPick && boardCar < 0 && !boarding.boarding() && !st.mid && (!opt.autotest || queueTest || off("boardtest") || off("autoin"))) {
      if (!free && save.money < price) { spend(price); return; }
      if (!line.gondola && !player.skisOn) player.setSkisOn(true);
      boarding.start(line, up, [&, st, up](int car) { boardCar = car; boardLiftFn(st, up); boardCar = -1; });
      return;
    }
    if (!free && !spend(price)) { boarding.stop(); return; }
    strikes = 0;   // (a lift ride between two wipeouts: no rescue)
    if (!player.skisOn && !line.gondola) player.setSkisOn(true);   // (a cabin: in the rack on its door, you put them on again at the top)
    Seat seat = mpPick ? lifts.board(line, up, st.mid, mpLift.idx, mpLift.seat) : lifts.board(line, up, st.mid, boardCar, line.gondola && up && boardCar >= 0 ? boarding.seatNo() : -1);
    if (boarding.active()) boarding.seated();
    boarding.rideStarted();
    if (mpPick) { mpLift.ready = false; mpLift.wait = false; }
    audio.play("board");
    player.sitOn(boarding.seat(seat.pos, 0), seat.fwd);
    // skis ride in the gondola's outside rack; on chairlifts they stay on your feet (seen from outside or through your own eyes, as you had it)
    rig.skisInRide = !line.gondola;
    toast = free ? line.name + (line.gondola ? " \xC2\xB7 Free" : save.hasPass() ? " \xC2\xB7 Day pass" : "") : line.name + " \xC2\xB7 -$" + std::to_string(price);
    toastUntil = simTime + 2;
  };
  boardLiftFn = boardLift;
  // (debug: mplive) "lift <line> <up 0|1>": to that station and E; "log": the shared vehicles as they are placed here
  mpLiveCmd = [&](const std::vector<std::string>& c) {
    // "rescue": knocked down here, the rescue helicopter comes (free); "helirent <zone>": FLY at the heli-ski desk
    if (c[0] == "rescue") { player.knockDown(1, dvec3(0), 0, false); SL_INFO("[mplive] rescue called: %d", int(heli.rescueMe(true))); }
    // the ski buses: "bus <from> <to>": at stop <from>, waiting for the shared bus to <to>; "buslog": the fleet here
    if (c[0] == "bus" && c.size() > 2 && !buses.riding()) {
      const int f = std::atoi(c[1].c_str()), t = std::atoi(c[2].c_str());
      if (f >= 0 && size_t(f) < transport.stops.size()) { const StopInfo& q = transport.stops[size_t(f)]; player.setSkisOn(false); player.teleport(q.x - 1.5 * std::sin(q.heading) - 3 * std::cos(q.heading), q.z - 1.5 * std::cos(q.heading) + 3 * std::sin(q.heading), q.heading); mpBusWait = {true, f, t}; mpBusWaitT = -1; }
    }
    // trains: "rail <station> <up>", "express <from> <to>": at that platform, waiting for the shared train; "trainlog"; "off": out at the next stop
    if (c[0] == "rail" && c.size() > 2 && !railway.riding() && !express.riding()) {
      const size_t f = size_t(std::atoi(c[1].c_str()));
      if (f < transport.rail.stations.size()) { const auto& q = transport.rail.stations[f]; player.setSkisOn(false); player.teleport(q.board.x + (c.size() > 3 ? std::atof(c[3].c_str()) : 0), q.board.y, 0); mpTrain = MpTrainWait{true, true, c[2] != "0", int(f), -1}; }
    }
    if (c[0] == "express" && c.size() > 2 && !railway.riding() && !express.riding()) {
      const size_t f = size_t(std::atoi(c[1].c_str()));
      if (f < transport.express.stations.size()) { const auto& q = transport.express.stations[f]; player.setSkisOn(false); player.teleport(q.board.x + (c.size() > 3 ? std::atof(c[3].c_str()) : 0), q.board.y, 0); mpTrain = MpTrainWait{true, false, true, int(f), std::atoi(c[2].c_str())}; }
    }
    if (c[0] == "trainlog") {
      std::string o; char q[96];
      for (int k : railway.taken) { std::snprintf(q, sizeof q, " %d", k); o += q; }
      const TrainRide r = railway.riding() ? railway.ride() : express.riding() ? express.ride() : TrainRide{};
      SL_INFO("[mplive] my body: mode %s, hips %.2f, head %.2f over the seat, blend %.2f, bench %d", player.modeName(), rig.rig.bonePos(RigModel::hips).y - rig.rig.rootPos.y, rig.rig.bonePos(RigModel::head).y - rig.rig.rootPos.y, rig.rig.blendT(), int(rig.trainSeat > 0));
      SL_INFO("[mplive] train: waiting %d next %.1f left %.1f; ride %d on '%s' seat %d at (%.2f, %.2f, %.2f), express seat %d; others' seats:%s", int(mpTrain.on), mpTrain.next, mpTrain.left, railway.riding() ? 1 : express.riding() ? 2 : 0, mp.mySeat.c_str(), mpSeatNo, r.seat.x, r.seat.y, r.seat.z, express.rideSeat(), o.c_str());
    }
    if (c[0] == "buslog" || c[0] == "trainlog") {   // (who sits where, as drawn here)
      const dvec3 f = dvec3(cam.forward());
      SL_INFO("[mplive] me at (%.2f, %.2f, %.2f) yaw %.2f, eye (%.2f, %.2f, %.2f) looking %.2f, first %d;%s", player.pos.x, player.pos.y, player.pos.z, player.heading, cam.pos.x, cam.pos.y, cam.pos.z, std::atan2(f.x, f.z), int(player.view == Player::View::First), mpv.seatsLog().c_str());
    }
    if (c[0] == "buslog") SL_INFO("[mplive] buses %.0f ride %d bus %d seat %d '%s':%s", mp.net.serverNow(), int(buses.riding()), buses.rideBus(), mpSeatNo, mp.rideInfo.c_str(), buses.debugFleet().c_str());
    if (c[0] == "stall" && c.size() > 1) std::this_thread::sleep_for(std::chrono::milliseconds(int(1000 * std::atof(c[1].c_str()))));   // (a game that hangs while the others drive on)
    if (c[0].rfind("rail", 0) == 0 && c[0].size() > 4) mpRailAsk = c;   // (a guard rail: to where you see it, or a car into it; how far which ones are bent here)
    if (c[0] == "helirent") { heli.debugRent(c.size() > 1 ? std::atoi(c[1].c_str()) : 0); SL_INFO("[mplive] heli rent asked"); }
    // races: "racejoin <id>" (the queue with the others), "racesolo <id>" (alone against the AI field, for money),
    // "raceskip <m>" (on to <m> before the finish), "racelog"; "wxlog": the clock, the weather and its intensities
    if (c[0] == "racejoin" && c.size() > 1) { save.skis = save.skis.empty() ? "rental" : save.skis; player.hasSkis = true; if (pc.raceJoin) pc.raceJoin(c[1]); }
    if (c[0] == "racesolo" && c.size() > 1) {
      save.skis = save.skis.empty() ? "rental" : save.skis; player.hasSkis = true;
      if (const Course* co = races.courseById(c[1])) SL_INFO("[mplive] racesolo %s: %d", c[1].c_str(), int(races.start(*co, 1, true, false, true)));
    }
    if (c[0] == "raceskip" && c.size() > 1) races.debugSkip(std::atof(c[1].c_str()));
    if (c[0] == "racelog") SL_INFO("[mplive] race: active %d mp %d finished %d results %d place %d time %.2f progress %.0f; money %lld; queued '%s'; queues %zu; in race %d",
                                   int(races.active()), int(races.mpRace()), int(races.finished()), int(races.resultsUp()), races.place(), races.raceTime(), races.progress(),
                                   (long long)save.money, mp.raceQueued.c_str(), mp.raceQueues.size(), int(mp.raceStart_.is_object()));
    if (c[0] == "raceok" && races.resultsUp()) races.confirmResults();
    if (c[0] == "raceabort") races.abort();
    if (c[0] == "wxlog") SL_INFO("[mplive] clock: hour %.3f (server %.3f) weather %s (server %s, upcoming %s in %.0f s) snow %.3f cloud %.3f mist %.3f wind %.3f frozen %d",
                                 hour, mp.hourNow().value_or(-1), weather.label().c_str(), mp.weather().c_str(), mp.upcomingWeather().c_str(), mp.upcomingIn(), weather.snow, weather.cloud, weather.mist, weather.wind, int(weather.frozen));
    if (c[0] == "lift" && c.size() > 2 && size_t(std::atoi(c[1].c_str())) < lifts.lines().size()) {
      LiftLine& l = lifts.lines()[size_t(std::atoi(c[1].c_str()))];
      const bool up = c[2] != "0";
      const dvec3 at = up ? l.bottom : l.top;
      if (!lifts.riding() && player.mode != PlayerMode::Sit) player.teleport(at.x + 3, at.z + 3, 0);
      save.skis = save.skis.empty() ? "rental" : save.skis; save.dayPass = save.day;
      Lifts::Station st; st.line = &l; st.up = up; st.mid = false; st.dist = 4;
      boardLiftFn(st, up);
    }
  };
  mpLiveLog = [&]() {
    std::string s;
    char b[160];
    for (int i = 0; i < railway.trainCount(); i++) { const dvec3 p = railway.debugCarPos(i, 0); std::snprintf(b, sizeof b, " rail%d %.2f %.2f %.2f", i, p.x, p.y, p.z); s += b; }
    for (int i = 0; i < express.trainCount(); i++) { const dvec3 p = express.debugCarPos(i, 0); std::snprintf(b, sizeof b, " exp%d %.2f %.2f %.2f", i, p.x, p.y, p.z); s += b; }
    for (size_t i = 0; i < lifts.lines().size(); i++) { const LiftLine& l = lifts.lines()[i]; if (l.pos.empty() || !l.near) continue; std::snprintf(b, sizeof b, " L%zu %.2f %.2f %.2f %.3f", i, l.pos[0].x, l.pos[0].y, l.pos[0].z, l.s[0]); s += b; }
    SL_INFO("[mplive] T %.0f%s", mp.net.serverNow(), s.c_str());
    s.clear();
    for (int i = 0; i < express.trainCount(); i++) { std::snprintf(b, sizeof b, " %.2f/%.3f", express.debugS(i), express.debugU(i)); s += b; }
    std::snprintf(b, sizeof b, " lt-now e %.1f w %.1f", mp.lineTime("express|e") - mp.net.serverNow(), mp.lineTime("express|w") - mp.net.serverNow()); s += b;
    SL_INFO("[mplive] E %.0f%s", mp.net.serverNow(), s.c_str());
    {   // (the phase of every train on its timeline: u - T, the same on every client at any moment)
      const double T = mp.net.serverNow() / 1000;
      std::string ph;
      for (int i = 0; i < express.trainCount(); i++) { const double L = express.loopOf(express.trainDir(i)); std::snprintf(b, sizeof b, " %.3f", std::fmod(std::fmod(express.debugU(i) - T, L) + L, L)); ph += b; }
      SL_INFO("[mplive] EP loop %.9f %.9f:%s", express.loopOf(1), express.loopOf(-1), ph.c_str());
    }
    s = " r" + std::to_string(railway.trainCount()) + ":" + std::to_string(railway.seatCount()) + " x" + std::to_string(express.trainCount()) + " l";
    for (const LiftLine& l : lifts.lines()) { std::snprintf(b, sizeof b, "%.1f:%zu:%g,", l.L, l.s.size(), l.cfg.speed); s += b; }
    SL_INFO("[mplive] timetables%s", s.c_str());
    SL_INFO("[mplive] express up %s", express.debugTt(1).c_str());
    if (rooms.inside()) {   // (rows inside a room are in its own frame: yours and the others' there, in it)
      const dvec3 me = rooms.toLocal(player.pos);
      std::string o;
      for (auto& [id, r] : mp.players) if (r.interior == mp.interior()) { const dvec3 l = rooms.toLocal(r.sm); std::snprintf(b, sizeof b, " %s (%.2f, %.2f, %.2f)", r.name.c_str(), l.x, l.y, l.z); o += b; }
      SL_INFO("[mplive] in room '%s': me (%.2f, %.2f, %.2f) yaw %.2f; the others in its frame:%s", mp.interior().c_str(), me.x, me.y, me.z, player.heading, o.c_str());
    }
    SL_INFO("[mplive] heli: state %d away %d pad hidden %d at (%.1f, %.1f, %.1f) rescue %d; the server's %s", int(heli.state), int(heli.away()), int(heli.padHidden), heli.flight.pos.x, heli.flight.pos.y, heli.flight.pos.z, int(heli.rescuing()), mp.heli.dump().c_str());   // (transit.js fingerprint's parts, to hold against the web game's)
    SL_INFO("[mplive] rigs drawn %d, rescues %d, ride info '%s', players: %s", mpv.rigsDrawn, mpv.rescuesDrawn, mp.rideInfo.c_str(), mpv.trace.c_str());
    std::string k; int n = 0;
    const std::string v = lifts.riding() ? lifts.rideVehicle(k, n) : std::string();
    SL_INFO("[mplive] lift: riding %d %s seat %d of %d, wait %d pending %d queued %d, my seat '%s', player mode %d", int(lifts.riding()), v.c_str(), lifts.rideSeat(), n, int(mpLift.wait), int(mpLift.pending), int(mpLift.queued), mp.mySeat.c_str(), int(player.mode));
  };
  bool liftScene = false;   // (a scene at a lift is on: your body is seen from outside)
  LiftLine* rodeLine = nullptr; size_t rodeCar = 0; bool rodeUp = true;   // (the lift you ride: its last car once you are off it)
  int rodeSeat = 1;
  auto leaveLift = [&](const LiftExit& e, const std::string& stop) {
    // (off a chair: down the ramp on your skis; out of a cabin: at the door outside)
    if (rig.onChair && stop.empty() && (!opt.autotest || off("boardtest")) && std::hypot(e.x - player.pos.x, e.z - player.pos.z) < 32) boarding.unload(e, e.heading, rodeLine, rodeUp, int(rodeCar));
    else if (rodeLine && rodeLine->gondola && stop.empty() && (!opt.autotest || off("boardtest"))) { if (player.skisOn) player.setSkisOn(false); boarding.stepOut(*rodeLine, rodeUp, int(rodeCar), rodeSeat); }
    else {
      const double lat = mp.active() ? (rodeSeat % 3 - 1) * 1.0 : 0, back = mp.active() ? (rodeSeat / 3) * 1.3 : 0;   // (online: not two of a cabin on one spot)
      player.standUp(e.x + std::cos(e.heading) * lat - std::sin(e.heading) * back, e.z - std::sin(e.heading) * lat - std::cos(e.heading) * back, e.heading);
      if (!player.skisOn && player.hasSkis && rodeLine) player.setSkisOn(true);
    }
    rodeLine = nullptr;
    rig.skisInRide = true;
    if (restoreView) { player.view = viewBeforeRide; restoreView = false; }
    lifts.timeScale = 1;
    toast = stop.empty() ? "Arrived" : "Off at " + stop;
    toastUntil = simTime + 2;
  };
  std::string prompt, rideLine, promptShown;   // (promptShown: the last picture's, for the tests)
  bool pisteKey = false;       // (the small hint: the key that takes you back to the piste)
  double offPisteFor = 0;      // s off the runs, standing
  AutoIn autoIn;   // (right at a way in you get on by yourself)
  autoIn.enabled = !opt.autotest || off("autoin");
  bool autoBusy = true;
  int autoInBad = -1;   // (the autoin test's result)
  dvec3 autoPos{0};
  // (Phase 3) what you ride: a car (you drive), a ski bus, the Wolkenspitzbahn, the Legacy Express
  enum class Ride { None, Car, Bus, Rail, Express, Sled, Passenger } rideKind = Ride::None;   // (Passenger: in another player's car)
  mp.onRaceStart = [&](const Json& d, int slot) {
    const std::string race = d.value("race", std::string());
    const double toGo = (d.value("at", 0.0) - mp.net.serverNow()) / 1000;
    if (races.active() && !races.mpRace()) { mpRaceRid = int(d.value("rid", -1)); return; }   // (your own race alone: raceSolo's broadcast)
    const Course* c = races.courseById(race);
    if (!c && pc.data) for (const Course& b : pc.data->busRaces) if (b.id == race) c = &b;
    if (!c) { SL_WARN("mp: race %s: no such course here", race.c_str()); return; }
    // (main.js mpRaceStart) wherever you are (a lift, a car, a bus, a train, the shop...): off it, to the start gate
    if (heli.active() || heli.riding()) heli.abort();
    auto offRide = [&](const dvec3& e) { player.standUp(e.x, e.y, e.z); rig.skisInRide = true; if (restoreView) { player.view = viewBeforeRide; restoreView = false; } rideKind = Ride::None; };
    if (rideKind == Ride::Car) { drive.stopNow(); dvec3 ex; if (!drive.exit(ex)) ex = dvec3(player.pos.x, player.pos.z, player.heading); offRide(ex); }
    if (rideKind == Ride::Passenger) mp.releaseSeat();
    if (rideKind == Ride::Sled) sleds.abort();
    if (rideKind != Ride::None || player.mode == PlayerMode::Sit) {
      buses.abort(); railway.abort(); express.abort(); lifts.abort();
      offRide(dvec3(player.pos.x, player.pos.z, player.heading));
    }
    if (rooms.inside()) rooms.leave();
    if (player.hasSkis && !player.skisOn) player.setSkisOn(true);
    mpRaceRid = int(d.value("rid", -1));
    mpQueueAt = dvec2(0);
    races.startMp(*c, slot, toGo, d.value("practice", false));
  };
  int busDestSel = 0, expressDestSel = 0;
  // the route picker's choice (ui/travel.js): the stop / station it was opened at and where to (taken by the boarding code)
  struct TravelPick { int kind = 0, from = -1, to = -1; bool up = true; } travelPick;
  double rideCamYaw = 0, rideCamPitch = 0.15, rideLookT = -1e9, seatYaw = 0, seatPitch = -0.05;
  double roadTunnelDark = 0;   // (tunnelview.js dark: the camera deep in a road tunnel)
  double fallT = 0;            // (the wipers' clock)
  bool seatView = true;   // riding the bus / a train: the seat view (bus.js / railway.js / express.js default), R: outside
  double trainFov = -1;   // (railway.js this.fov) the trains' seat camera, eased
  dvec3 trainFrom{0};    // (where you stood on the platform)
  TrainWalk trainStep;    // (getting on and off a train: the way from the platform to your seat, with your own eyes)
  struct { bool on = false; dvec3 exit{0}; std::string what, guide; } trainOff;   // (on your way out: where that ends)
  // (online: the others on foot beside you on the platform who get in before you, by their numbers: the same order for
  // everybody, so each has a seat of their own at once and nobody walks through anyone in the door)
  bool softRide = false;   // (getting on or off is seen with your own eyes: no dip to dark over it)
  // (Dec 30 2026, the user: "there should also be a stepping off animation when you leave a train or a bus": there was one,
  // but only from your seat; looking on from outside, or up and about in the carriage, you just stood on the platform)
  bool ownEyes = false;    // (from the view outside into your own eyes, for the way out: a dip to dark)
  struct { bool on = false; int from = -1, to = -1; } busCall;   // (single player: the bus that drives in for you)
  struct { double t = 1; dvec3 pos{0}, dir{0, 0, 1}; } camOut;   // (off the train or bus: from your own eyes back to the camera behind you)
  double trainAcc = 0, trainV = 0, trainS = 0;   // (the pull and the rolling you feel in your seat)
  std::vector<int> trainPals;
  std::vector<dvec3> trainPalsAt;
  // (Dec 29 2026, the user: "there are multiple doors to enter through") on board: by the open door nearest to you; who
  // gets on together sits together, whoever is ahead of you at your own door goes first
  auto stepIn = [&](const TrainRide& tr, int ahead, const TrainWalk::Way& way) {
    auto free = [&](const dvec3& a, const dvec3& b) {
      const double l = std::hypot(b.x - a.x, b.z - a.z);
      for (double d = 0.3; d < l; d += 0.2) { const double x = a.x + (b.x - a.x) * d / l, z = a.z + (b.z - a.z) * d / l; if (solids.dist(x, z, a.y) < 0.27 || player.inBoxes(x, z, a.y) > 0) return false; }
      return true;
    };
    trainStep.way = way;
    softRide = trainStep.in(tr, trainFrom, cam.pos, dvec3(cam.forward()), 0.95, 1.15 * double(ahead), free);   // (false: from the wrong side of the train, or from far off: a dip to dark)
    trainOff.on = false; trainV = tr.speed;
  };
  auto throughDoor = [&](auto& line) {
    line.byDoor(player.pos, trainPalsAt);
    const TrainRide tr = line.ride();
    if (player.skisOn) player.setSkisOn(false);   // (nobody walks through a train on skis: they are on your back when you get off)
    player.sitOn(tr.seat, tr.fwd);
    int ahead = 0;
    const int mine = line.doorNear(trainFrom);
    for (const dvec3& p : trainPalsAt) ahead += line.doorNear(p) == mine;
    stepIn(tr, ahead, TrainWalk::trainWay());
  };
  auto trainWith = [&] {
    trainPals.clear(); trainPalsAt.clear();
    trainFrom = player.pos;
    if (!mp.active()) return;
    for (const auto& [id, r] : mp.players)
      if (id < mp.pid && r.ok && r.veh.empty() && r.interior.empty() && r.st == int(net::St::Walk) && std::hypot(r.sm.x - player.pos.x, r.sm.z - player.pos.z) < 9 && std::fabs(r.sm.y - player.pos.y) < 2.5) { trainPals.push_back(id); trainPalsAt.push_back(r.sm); }
  };
  int trainView = 0;      // (express.js this.view) 0 the seat, 1 outside, 2 trackside
  bool walkToggle = false;
  bool railPush = false;
  float doorKey = -1;   // (debug shopdoor: the walking key, 0 or 1; below 0: not in use)
  TrainCamTest trainCam;  // (debug traincam)
  bool trainCamUnder = false;
  int trainWalk = -1;     // (debug traintest) a standing camera in the car: which
  float CABIN_LAMP = 34.f;   // the cabin lamps' strength at uCabin 1 (SKI_LEGACY_CABIN_LAMP to try another)
  if (const char* e = std::getenv("SKI_LEGACY_CABIN_LAMP")) CABIN_LAMP = float(std::atof(e));
  dvec3 rideCamPos{0};
  bool rideCamReady = false;
  auto standOff = [&](const dvec3& e, const std::string& what) {   // (x, z, heading)
    dvec2 at(e.x, e.y);
    if (mp.active() && mpSeatNo >= 0 && (rideKind == Ride::Bus || rideKind == Ride::Rail || rideKind == Ride::Express)) {   // (online: who got off together stand side by side, not inside each other)
      const double a = (mpSeatNo % 5 - 2) * 1.0, b = (mpSeatNo / 5 % 3) * 0.9;
      at += dvec2(std::cos(e.z), -std::sin(e.z)) * a - dvec2(std::sin(e.z), std::cos(e.z)) * b;
    }
    player.standUp(at.x, at.y, e.z);
    rig.skisInRide = true;
    if (restoreView) { player.view = viewBeforeRide; restoreView = false; }
    rideKind = Ride::None;
    toast = what; toastUntil = simTime + 2.5;
  };

  // ---------------------------------------------------------------- (Phase 4) the shops and counters (card dialogs)
  auto equipSkis = [&](const std::string& id) {
    save.skis = id;
    save.write(*plat);
  };
  // the ski shop (main.js shopAction / outfitshop.js, simplified to one card dialog with tabs)
  Dialog shopDlg;
  ShopView shopView;
  // a pair of skis (main.js shopAction): equip the ones you own, else rent / buy them
  std::function<void(const std::string&)> skiAction;
  skiAction = [&](const std::string& id) {
    const SkiDef* k = skiById(id);
    if (!k || save.skis == id) return;
    if (save.ownsSki(id)) { equipSkis(id); flash(std::string(k->name) + " equipped", Hud::Flash::Good); return; }
    if (mp.active()) {   // (Phase 6: the server sells it: its price, your money, your skis)
      if (save.money < k->price) { flash("Not enough money (" + fmtM(k->price) + " needed)", Hud::Flash::Bad); return; }
      mp.buy("skis", {{"id", id}}, [&, id](bool ok, const nlohmann::json& d) {
        if (!ok) return;
        save.owned.clear();
        for (auto& o : d.value("owned", nlohmann::json::array())) if (o.is_string()) save.owned.push_back(o.get<std::string>());
        if (mp.profile.is_object()) mp.profile["owned"] = d.value("owned", nlohmann::json::array());
        equipSkis(id);
        const SkiDef* k2 = skiById(id);
        flash(std::string(k2 ? k2->name : id.c_str()) + " purchased", Hud::Flash::Gold);
        menus.refreshDialog();
      });
      return;
    }
    if (!spend(k->price)) return;
    save.owned.push_back(id);
    equipSkis(id);
    flash(std::string(k->name) + " purchased", Hud::Flash::Gold);
  };
  // (Nov 26) ski boots: the pairs whose model is in the assets are on sale; worn over the skier's own boots
  auto bootOnSale = [&](const BootDef& b) { return plat->fileExists(assets.modelPath(b.model)); };
  auto bootsOnSale = [&]() { for (size_t i = 0; i < kBootCount; i++) if (bootOnSale(kBoots[i])) return true; return false; };
  auto equipBoots = [&](const std::string& id) {
    save.boots = id;
    save.write(*plat);
  };
  std::function<void(const std::string&)> bootAction;
  bootAction = [&](const std::string& id) {
    if (save.boots == id) return;
    if (id.empty()) { equipBoots(id); flash("Your own boots again", Hud::Flash::Good); return; }
    const BootDef* k = bootById(id);
    if (!k) return;
    if (save.ownsSki(id)) { equipBoots(id); flash(std::string(k->name) + " on", Hud::Flash::Good); return; }
    if (mp.active()) {   // (the server sells it, as the skis)
      if (save.money < k->price) { flash("Not enough money (" + fmtM(k->price) + " needed)", Hud::Flash::Bad); return; }
      mp.buy("boots", {{"id", id}}, [&, id](bool ok, const nlohmann::json& d) {
        if (!ok) return;
        save.owned.clear();
        for (auto& o : d.value("owned", nlohmann::json::array())) if (o.is_string()) save.owned.push_back(o.get<std::string>());
        if (mp.profile.is_object()) mp.profile["owned"] = d.value("owned", nlohmann::json::array());
        equipBoots(id);
        const BootDef* k2 = bootById(id);
        flash(std::string(k2 ? k2->name : id.c_str()) + " purchased", Hud::Flash::Gold);
        menus.refreshDialog();
      });
      return;
    }
    if (!spend(k->price)) return;
    save.owned.push_back(id);
    equipBoots(id);
    flash(std::string(k->name) + " purchased", Hud::Flash::Gold);
  };
  int skiShopTab = 0;
  outfitShop.zones = [&]() { return rig.zones(); };
  outfitShop.buyHook = [&](const std::string& id, int, std::function<void(bool)> done) {   // (Phase 6: bought at the server)
    if (!mp.active()) return false;
    mp.buy("outfit", {{"id", id}}, [&, done](bool ok, const nlohmann::json& d) {
      if (ok && d.contains("outfits") && d["outfits"].contains("owned")) { save.outfits.owned.clear(); for (auto& o : d["outfits"]["owned"]) if (o.is_string()) save.outfits.owned.push_back(o.get<std::string>()); }
      done(ok);
    });
    return true;
  };
  CarCfgView carCfg;   // the AUTOHAUS configurator (ui/carrental.js)
  Popups popups;   // the trick popup and the personal-best card (racehud.js trick() / best(), game/bests.js)
  pc.bill = [&](const std::string& what, int fee, int next) { popups.bill(what, fee, next, save.money, simTime); };
  auto openSkiShop = [&]() {
    Dialog d;
    d.tab = skiShopTab;
    d.kicker = "Ski Shop \xC2\xB7 Legacy Village";
    d.title = "Ski Shop";
    // (the BOOTS tab is there once a pair's model is in the assets)
    const bool bootsTab = bootsOnSale();
    const int oT = bootsTab ? 2 : 1;   // the first outfit tab
    d.tabs = {"SKIS", "JACKETS", "TROUSERS", "HELMETS", "GOGGLES"};
    if (bootsTab) d.tabs.insert(d.tabs.begin() + 1, "BOOTS");
    d.keepOpen = true;
    d.rebuild = [&, bootsTab, oT](Dialog& D) {
      D.options.clear();
      static const char* slots[4] = {"jacket", "trousers", "helmet", "lens"};
      if (bootsTab && D.tab == 1) {
        D.say = "Boots make the skier. Buy a pair once, wear it whenever you like.";
        DialogOption orig;
        orig.label = "Original"; orig.sub = "Your skier's own boots, free"; orig.state = save.boots.empty() ? "Wearing" : "Free";
        orig.act = [&]() { bootAction(""); };
        D.options.push_back(orig);
        for (size_t i = 0; i < kBootCount; i++) {
          const BootDef& b = kBoots[i];
          if (!bootOnSale(b)) continue;
          DialogOption o;
          const bool has = save.ownsSki(b.id);
          o.label = b.name; o.sub = b.desc;
          if (save.boots == b.id) o.state = "Wearing";
          else if (has) o.state = "Owned \xC2\xB7 wear";
          else o.price = b.price;
          o.disabled = !has && save.money < b.price;
          std::string id = b.id;
          o.act = [&, id]() { bootAction(id); };
          D.options.push_back(o);
        }
      } else if (D.tab == 0) {
        D.say = save.skis.empty() ? "Gr\xC3\xBC" "ezi! You have everything except skis: the Village Carver, or something faster."
                                  : "Back for an upgrade? Faster skis glide a little quicker and hold an edge better.";
        for (size_t i = 0; i < kSkiCount; i++) {
          const SkiDef& sk = kSkis[i];
          DialogOption o;
          bool has = save.ownsSki(sk.id), eq = save.skis == sk.id;
          int pct = int(std::round((sk.speed - 1) * 100));
          o.label = sk.name;
          o.sub = (pct ? "+" + std::to_string(pct) + "% speed" : std::string("Standard speed")) + " \xC2\xB7 " + std::to_string(int(std::round(sk.grip * 100))) + "% grip";
          if (eq) o.state = "Equipped";
          else if (has) o.state = "Owned \xC2\xB7 equip";
          else o.price = sk.price;
          o.disabled = !has && save.money < sk.price;
          std::string id = sk.id;
          o.act = [&, id]() { skiAction(id); };
          D.options.push_back(o);
        }
      } else {
        std::string slot = slots[std::clamp(D.tab - oT, 0, 3)];
        D.say = "Buy once, wear it on the man and the woman (each keeps its own look).";
        nlohmann::json& eq = save.outfits.equipped[save.character];
        if (!eq.is_object()) eq = nlohmann::json::object();
        std::string cur = eq.contains(slot) && eq[slot].is_string() ? eq[slot].get<std::string>() : "";
        DialogOption orig;
        orig.label = "Original"; orig.sub = "The original piece, free"; orig.state = cur.empty() ? "Wearing" : "Free";
        orig.act = [&, slot]() { save.outfits.equipped[save.character][slot] = nullptr; save.write(*plat); };
        D.options.push_back(orig);
        for (size_t i = 0; i < kOutfitCount; i++) {
          const OutfitDef& it = kOutfits[i];
          if (slot != it.slot) continue;
          DialogOption o;
          bool has = save.ownsOutfit(it.id);
          o.label = it.name; o.sub = it.note; o.swatch = it.base; o.swatch2 = it.accent;
          if (cur == it.id) o.state = "Wearing";
          else if (has) o.state = "Owned \xC2\xB7 wear";
          else o.price = it.price;
          o.disabled = !has && save.money < it.price;
          std::string id = it.id;
          o.act = [&, id, slot]() {
            const OutfitDef* od = outfitById(id);
            if (!od) return;
            if (!save.ownsOutfit(id) && mp.active()) {   // (Phase 6: bought at the server, then worn)
              if (save.money < od->price) { flash("Not enough money (" + fmtM(od->price) + " needed)", Hud::Flash::Bad); return; }
              mp.buy("outfit", {{"id", id}}, [&, id, slot](bool ok, const nlohmann::json& d) {
                if (!ok) return;
                save.outfits.owned.clear();
                if (d.contains("outfits") && d["outfits"].contains("owned")) for (auto& o : d["outfits"]["owned"]) if (o.is_string()) save.outfits.owned.push_back(o.get<std::string>());
                save.outfits.equipped[save.character][slot] = id;
                save.write(*plat);
                const OutfitDef* o2 = outfitById(id);
                flash(std::string(o2 ? o2->name : id.c_str()) + " bought", Hud::Flash::Gold);
                menus.refreshDialog();
              });
              return;
            }
            if (!save.ownsOutfit(id)) { if (!spend(od->price)) return; save.outfits.owned.push_back(id); flash(std::string(od->name) + " bought", Hud::Flash::Gold); }
            save.outfits.equipped[save.character][slot] = id;
            save.write(*plat);
          };
          D.options.push_back(o);
        }
      }
    };
    // the catalogue screen (ui/outfitshop.js): the dialog's options as its rows, their acts as its purchases
    shopDlg = d;
    shopView = ShopView();
    shopView.title = "Ski Shop"; shopView.sub = "Skis and outfits \xC2\xB7 make your skier yours";
    shopView.tabs = {{"SKIS", "SKIS"}, {"JACKETS", "JACKET"}, {"TROUSERS", "TROUSERS"}, {"HELMETS", "HELMET"}, {"GOGGLES", "GOGGLE LENS"}};
    if (bootsTab) shopView.tabs.insert(shopView.tabs.begin() + 1, {"BOOTS", "SKI BOOTS"});
    shopView.who = save.character == "skier_red" ? "drip" : "blue";
    shopView.rebuild = [&, bootsTab, oT](ShopView& v) {
      shopDlg.tab = v.tab;
      shopDlg.rebuild(shopDlg);
      v.money = save.money;
      v.rows.clear();
      for (const DialogOption& o : shopDlg.options) {
        ShopRow r;
        r.name = o.label; r.sub = o.sub; r.price = std::max(0, o.price);
        r.owned = !o.state.empty(); r.worn = o.state == "Equipped" || o.state == "Wearing";
        if (v.tab == 0) { r.swatch = 4; for (size_t i = 0; i < kSkiCount; i++) if (o.label == kSkis[i].name) r.pic = kSkis[i].model; r.wornLabel = "EQUIPPED"; r.useLabel = "EQUIP"; const SkiDef* k = nullptr; for (size_t i = 0; i < kSkiCount; i++) if (o.label == kSkis[i].name) k = &kSkis[i]; if (k && k->desc && *k->desc) r.notes.push_back(k->desc); if (k && k->rent) r.buyLabel = "RENT"; }
        else if (bootsTab && v.tab == 1) { r.swatch = o.label == "Original" ? 0 : 2; r.a = 0x2a2d33; if (r.swatch) r.notes.push_back("Worn over your skier's boots, on and off the skis"); }
        else if (o.swatch == 0) r.swatch = 0;
        else { r.swatch = v.tab - oT == 2 ? 2 : v.tab - oT == 3 ? 3 : 1; r.a = o.swatch; r.b = o.swatch2; }
        v.rows.push_back(std::move(r));
      }
    };
    shopView.act = [&](ShopView&, int row) { if (row >= 0 && size_t(row) < shopDlg.options.size() && shopDlg.options[size_t(row)].act) { auto f = shopDlg.options[size_t(row)].act; f(); } };
    menus.openCustom([&](const UiNav& nv, double dt, double now) {
      if (shopView.openedAt >= 0 && shopView.rebuild) shopView.rebuild(shopView);   // (a purchase answered by the server: the rows follow)
      if (!frameShop(ui, nv, input, shopView, dt, now)) { menus.close(); return; }
      if (!shopView.rows.empty()) menus.customFocus = shopView.rows[size_t(shopView.focus)].name;
    }, "shop");
    menus.customFocusLabel = [&](const std::string& label) { if (shopView.openedAt < 0 && shopView.rebuild) shopView.rebuild(shopView); for (size_t i = 0; i < shopView.rows.size(); i++) if (shopView.rows[i].name == label) { shopView.focus = int(i); return true; } return false; };
  };
  auto newPlate = [&]() {
    static const char* L = "ABCDEFGHJKLMNPRSTUVWXYZ";
    unsigned v = unsigned(plat->timeSeconds() * 1000) ^ unsigned(save.garage.size() * 7919);
    std::string p = "SL ";
    p += L[v % 23]; p += L[(v / 23) % 23]; p += " " + std::to_string(100 + (v / 529) % 900);
    return p;
  };
  // buying a car at the Autohaus (carrental.js: your garage, up to GARAGE_MAX cars; it waits in your bay)
  // a car just bought: the waypoint arrow at the top points to its bay (cleared on arrival, 25 m)
  auto guideToCar = [&](int idx, const std::string& label) {
    if (idx < 0 || idx >= int(drive.parked.size())) return;
    const auto& e = drive.parked[size_t(idx)];
    tmap.mark.on = true; tmap.mark.x = e.x; tmap.mark.z = e.z; tmap.mark.label = "Your " + label;
  };
  auto buyCar = [&](const std::string& model, const CarCfg* cfg = nullptr) -> int {
    const CarSpec* spec = transport.car(model);
    if (!spec) return -1;
    // (the configurator's choices: the paint, the rims, a plate of your own; their extras on the price)
    const std::string paint = cfg ? cfg->paint : std::string("white"), rims = cfg ? cfg->rims : std::string("orig");
    const int64_t price = int64_t(spec->price) + (cfg ? carExtras(*cfg) : 0);
    if (int(save.garage.size()) >= GARAGE_MAX) { flash("Your garage is full (" + std::to_string(GARAGE_MAX) + " cars): sell one first", Hud::Flash::Bad); return -1; }
    if (mp.active()) {   // (Phase 6, AUTOHAUS: the server prices it, issues a plate nobody has; your garage from it)
      nlohmann::json jc = {{"id", model}, {"paint", paint}, {"interior", "orig"}, {"rims", rims}};
      if (cfg && cfg->custom) { jc["plate"] = cfg->plate; jc["custom"] = true; }
      mp.buy("car", {{"cfg", jc}}, [&, model](bool ok, const nlohmann::json& d) {
        if (!ok || !d.contains("car")) return;
        Save::Car c;
        c.id = model; c.plate = d["car"].value("plate", std::string()); c.price = int(d["car"].value("price", 0)); c.paint = d["car"].value("paint", std::string("white"));
        c.rims = d["car"].value("rims", std::string("orig"));
        save.garage.insert(save.garage.begin(), c);
        save.rentalPlate = c.plate;
        if (d.contains("cars")) mp.profile["cars"] = d["cars"];
        const int oi = drive.addOwned(model, c.plate, 0);
        if (oi >= 0) drive.dress(oi, c.paint, c.rims);
        const CarSpec* sp2 = transport.car(model);
        guideToCar(oi, sp2 ? sp2->label : model);
        flash("Bought: " + (sp2 ? sp2->label : model) + " (" + c.plate + ") \xC2\xB7 it waits in your bay at the Autohaus car park", Hud::Flash::Gold);
      });
      return -1;
    }
    if (!spend(price)) return -1;
    Save::Car c;
    c.id = model; c.plate = cfg && !cfg->plate.empty() ? cfg->plate : newPlate(); c.price = int(price);
    if (cfg) { c.paint = paint; c.rims = rims; c.custom = cfg->custom; }
    save.garage.push_back(c);
    int idx = drive.addOwned(model, c.plate, 0);
    if (cfg && idx >= 0) drive.dress(idx, paint, rims);
    if (!opt.autotest) guideToCar(idx, spec->label);
    save.write(*plat);
    flash("Bought: " + spec->label + " (" + c.plate + ") \xC2\xB7 it waits in your bay at the Autohaus car park", Hud::Flash::Gold);
    return idx;
  };
  // selling a car back (half what you paid): MY CARS at the counter and in the configurator
  std::function<void()> garageChanged;
  auto sellCar = [&](const std::string& plate) {
    int value = 0;
    for (const Save::Car& c : save.garage) if (c.plate == plate) value = int(std::round(c.price * SELL_SHARE / 50.0)) * 50;
    if (mp.active()) {   // (Phase 6: the server buys it back: half what you paid)
      for (const auto& e : drive.parked) if (e.owned && e.plate == plate && e.driving) { flash("Get out of it first", Hud::Flash::Bad); return; }
      mp.carSell(plate, [&, plate](bool ok, const nlohmann::json& d) {
        if (!ok) return;
        drive.parked.erase(std::remove_if(drive.parked.begin(), drive.parked.end(), [&](const Drive::Parked& e) { return e.owned && e.plate == plate; }), drive.parked.end());
        save.garage.erase(std::remove_if(save.garage.begin(), save.garage.end(), [&](const Save::Car& g) { return g.plate == plate; }), save.garage.end());
        if (!save.garage.empty() && save.rentalPlate == plate) save.rentalPlate = save.garage[0].plate;
        flash("Sold for " + fmtM(d.value("refund", 0)), Hud::Flash::Gold);
        menus.refreshDialog();
      });
      return;
    }
    for (size_t i = 0; i < drive.parked.size(); i++)
      if (drive.parked[i].owned && drive.parked[i].plate == plate) {
        if (drive.parked[i].driving) { flash("Get out of it first", Hud::Flash::Bad); return; }
        drive.parked.erase(drive.parked.begin() + long(i));
        break;
      }
    save.garage.erase(std::remove_if(save.garage.begin(), save.garage.end(), [&](const Save::Car& g) { return g.plate == plate; }), save.garage.end());
    save.earn(value);
    save.write(*plat);
    flash("Sold for " + fmtM(value), Hud::Flash::Gold);
  };
  // E at a car for sale: the AUTOHAUS configurator (ui/carrental.js: PAINT, WHEELS, PLATE, SUMMARY, then BUY). Only
  // the UI layer here; in the showroom carCfg.preview / carCfg.drag drive the very car on its turntable (game/showroom:
  // carrentalroom.js configure / orbit). paint: the paint it stands in on show (carrental.js openCard)
  auto openCarConfig = [&](const std::string& model, int step, const std::string& paint = "white") {
    const CarSpec* spec = transport.car(model);
    if (!spec) return;
    drive.fetch(model);   // (its inside loads while you look at it)
    carCfg = CarCfgView();
    carCfg.carLabel = spec->label; carCfg.carPrice = int(spec->price); carCfg.step = step;
    carCfg.cfg.id = model; carCfg.cfg.plate = randomCarPlate(unsigned(plat->timeSeconds() * 1000) ^ unsigned(save.garage.size() * 7919));
    carCfg.garageMax = GARAGE_MAX; carCfg.wreckFee = int(wreckFee()); carCfg.repairFull = REPAIR_FEE; carCfg.towFee = int(wreckFee()) - REPAIR_FEE;
    carCfg.interactKey = prompts::K(input, Action::Interact);
    carCfg.cfg.paint = carPaintOf(paint).id;
    if (showroom.inside()) {
      carCfg.preview = [&](const CarCfg& c, int st) { showroom.configure(c, st); };
      carCfg.drag = [&](float dx, float dy) { showroom.orbit(dx, dy); };
      showroom.configure(carCfg.cfg, step);
    }
    carCfg.refresh = [&, model](CarCfgView& v) {
      v.money = save.money; v.owned = 0; v.garage.clear();
      for (const Save::Car& c : save.garage) {
        const CarSpec* cs = transport.car(c.id);
        CarCfgView::Mine m;
        m.id = c.id; m.plate = c.plate; m.label = cs ? cs->label : c.id; m.paint = c.paint; m.value = int(std::round(c.price * SELL_SHARE / 50.0)) * 50; m.out = c.plate == save.rentalPlate;
        if (c.id == model) v.owned++;
        v.garage.push_back(m);
      }
      std::stable_partition(v.garage.begin(), v.garage.end(), [&](const CarCfgView::Mine& m) { return m.id == model; });   // (yours of this model first)
    };
    carCfg.buy = [&, model](const CarCfg& c, int) { CarCfg cc = c; buyCar(model, &cc); };
    carCfg.sell = [&](const std::string& plate) { sellCar(plate); };
    carCfg.takeOut = [&](const std::string& plate) {
      if (mp.active()) mp.carSwitch(plate, [&, plate](bool ok, const nlohmann::json&) { if (ok) save.rentalPlate = plate; });
      else { save.rentalPlate = plate; save.write(*plat); }
      flash(plate + " \xC2\xB7 it waits in your bay at the Autohaus car park", Hud::Flash::Good);
    };
    carCfg.flashBad = [&](const std::string& m) { flash(m, Hud::Flash::Bad); };
    carCfg.sound = [&](const char* snd) { audio.play(snd); };
    menus.openCustom([&](const UiNav& nv, double dt, double now) {
      if (!frameCarConfig(ui, nv, input, carCfg, dt, now)) { if (menus.customOpen("carconfig")) menus.close(); return; }
      menus.customFocus = carCfg.step == 3 && carCfg.actLabel.rfind("BUY", 0) == 0 ? std::string("Buy it") : carCfg.actLabel;
    }, "carconfig");
    menus.customFocusLabel = [&](const std::string& label) { if (label != "Buy it") return false; carCfg.step = 3; return true; };
  };
  auto openCarSale = [&](const std::string& model) {
    int mine = 0;
    for (const Save::Car& c : save.garage) mine += c.id == model;
    openCarConfig(model, mine ? 3 : 0, showroom.displayPaint(model));   // (a model you own opens on the summary: MY CARS)
  };
  auto garageEntry = [&](const std::string& plate) -> Save::Car* { for (auto& c : save.garage) if (c.plate == plate) return &c; return nullptr; };
  // MY CARS (the Autohaus counter): your garage, sell one back for half what you paid
  auto openGarage = [&]() {
    Dialog d;
    d.kicker = "Autohaus \xC2\xB7 my cars";
    d.title = "My Cars";
    d.keepOpen = true;
    d.rebuild = [&](Dialog& D) {
      D.say = save.garage.empty() ? "No cars yet: the ten for sale stand in the showroom (" + prompts::K(input, Action::Interact) + " at one to buy it)."
                                  : "Your cars wait in the Autohaus car park. Sell one back for half what you paid.";
      D.options.clear();
      for (const Save::Car& c : save.garage) {
        const CarSpec* spec = transport.car(c.id);
        DialogOption o;
        int value = int(std::round(c.price * SELL_SHARE / 50.0)) * 50;
        o.label = (spec ? spec->label : c.id) + " \xC2\xB7 " + c.plate;
        o.sub = "Damage " + std::to_string(int(std::round(c.damage))) + "% \xC2\xB7 sell back for " + fmtM(value);
        for (const auto& e : drive.parked) if (e.owned && e.plate == c.plate && e.impoundDay > save.day) o.sub += " \xC2\xB7 IMPOUNDED: available tomorrow (the fee is paid)";
        o.state = "Sell " + fmtM(value);
        std::string plate = c.plate;
        o.act = [&, plate]() { sellCar(plate); };
        D.options.push_back(o);
      }
      DialogOption n; n.label = "Close"; n.secondary = true;
      D.options.push_back(n);
    };
    menus.openDialog(d);
  };
  // the Autohaus salesman (carrental.js clerkDialog): the car of the day (his tip: a marker over it shows the way), or
  // "Repair my car": a flat $500 for your car that is out, wherever it is parked
  auto clerkDialog = [&]() {
    constexpr int CLERK_REPAIR = 500;
    Dialog d;
    d.title = "Autohaus \xC2\xB7 Salesman";
    d.rebuild = [&](Dialog& D) {
      const Save::Car* out = nullptr;
      for (const Save::Car& c : save.garage) if (c.plate == save.rentalPlate) out = &c;
      if (!out && !save.garage.empty()) out = &save.garage[0];
      Drive::Parked* e = nullptr;
      if (out) for (auto& p : drive.parked) if (p.owned && p.plate == out->plate) e = &p;
      const CarSpec* spec = out ? transport.car(out->id) : nullptr;
      const std::string label = spec ? spec->label : std::string("car");
      const double dmg = e ? e->damage : 0;
      const int pct = dmg > 0 ? std::max(1, int(std::round(dmg))) : 0;
      std::string why;
      if (save.garage.empty()) why = "You don't own a car yet";
      else if (!e) why = "None of your cars is out";
      else if (e->wrecked) why = "Your " + label + " is with the tow truck \xC2\xB7 wait until it is home";
      else if (e->impoundDay > save.day) why = "Your " + label + " is in the tow yard \xC2\xB7 available tomorrow";
      else if (dmg <= 0) why = "Not a scratch on it \xC2\xB7 nothing to repair";
      else if (save.money < CLERK_REPAIR) why = "Not enough money";
      static const char* HELLO[] = {"Gr\xC3\xBC" "ezi! Welcome to the Autohaus. How can I help you today?", "Gr\xC3\xBC" "ezi mitenand! Looking for a new car, or is yours giving you trouble?", "Hello again! What can I do for you?"};
      D.say = e && dmg > 0 && why.empty() ? "Gr\xC3\xBC" "ezi! Your " + label + " has seen some knocks, I see. Our mechanic can fix it up for a flat " + fmtM(CLERK_REPAIR) + ", wherever it is parked."
                                          : std::string(HELLO[unsigned(simTime * 7) % 3]);
      D.options.clear();
      DialogOption tip;
      tip.label = "Car of the day"; tip.sub = "His tip from the showroom floor";
      tip.act = [&]() {
        Showroom::Tip t;
        if (!showroom.recommend(unsigned(plat->timeSeconds() * 1000), t)) return;
        const std::string price = fmtM(t.price);
        const unsigned k = unsigned(plat->timeSeconds() * 977) % 3;
        flash(k == 0 ? "Gr\xC3\xBC" "ezi! Take a look at the " + t.label + (t.up ? " upstairs" : "") + ", yours for " + price + "!"
            : k == 1 ? "Have you seen the " + t.label + (t.up ? " upstairs" : "") + "? Lovely in the snow, and only " + price + "."
                     : "Today I'd buy the " + t.label + (t.up ? ", up the stairs" : "") + ". " + price + ", and it's yours for good!", Hud::Flash::Good);
      };
      DialogOption rep;
      rep.label = "Repair my car";
      rep.sub = out ? label + " \xC2\xB7 " + out->plate + (e ? " \xC2\xB7 damage " + std::to_string(pct) + "%" : std::string()) + (why.empty() ? std::string() : " \xC2\xB7 " + why) : (why.empty() ? std::string("Your car that is out") : why);
      rep.price = CLERK_REPAIR; rep.disabled = !why.empty();
      const std::string plate = out ? out->plate : std::string();
      rep.act = [&, plate, label, dmg]() {
        auto done = [&, plate, label]() {
          for (size_t pi = 0; pi < drive.parked.size(); pi++) if (drive.parked[pi].owned && drive.parked[pi].plate == plate) drive.repair(int(pi));   // (drive.js repair: dents out, new lamps, damage 0)
          for (auto& c : save.garage) if (c.plate == plate) c.damage = 0;
          static const char* L[] = {"Our mechanic will fix it up right away!", "Consider it done, our mechanic is on his way.", "No problem, our mechanic will have it like new in no time."};
          flash(std::string("\"") + L[unsigned(simTime * 13) % 3] + "\" \xC2\xB7 your " + label + " (" + plate + ") is repaired where it stands \xC2\xB7 paid " + fmtM(CLERK_REPAIR), Hud::Flash::Good);
        };
        if (mp.active()) { mp.carRepair(dmg / 100, plate, [done](bool ok, const nlohmann::json&) { if (ok) done(); }); return; }
        if (!spend(CLERK_REPAIR)) return;
        done();
        save.write(*plat);
      };
      DialogOption bye; bye.label = "Bye"; bye.secondary = true;
      D.options = {tip, rep, bye};
    };
    menus.openDialog(d);
  };
  // the WERKSTATT (werkstatt.js): priced by the damage (carrental.js repairCost)
  auto openWerkstatt = [&](int idx) {
    if (idx < 0 || size_t(idx) >= drive.parked.size()) return;
    std::string plate = drive.parked[size_t(idx)].plate;
    Dialog d;
    d.kicker = "Werkstatt \xC2\xB7 repairs";
    d.title = "Werkstatt";
    d.rebuild = [&, plate](Dialog& D) {
      Drive::Parked* e = nullptr;
      for (auto& p : drive.parked) if (p.owned && p.plate == plate) e = &p;
      double dmg = e ? e->damage : 0;
      int fee = repairCost(dmg / 100);
      D.say = dmg > 0 ? "Your " + (e ? e->spec->label : std::string("car")) + " has " + std::to_string(int(std::round(dmg))) + "% damage. We fix it while you wait."
                      : "Nothing to repair: she's as good as new.";
      D.options.clear();
      DialogOption r;
      r.label = "Repair it"; r.sub = "Every dent and scratch \xC2\xB7 from $5 up to " + fmtM(REPAIR_FEE);
      r.price = fee; r.disabled = fee <= 0 || save.money < fee;
      r.act = [&, plate, fee]() {
        if (mp.active()) {   // (Phase 6: the server prices the repair, carrental.js repairCost, and takes the money)
          double dmg = 0;
          for (auto& p : drive.parked) if (p.owned && p.plate == plate) dmg = p.damage;
          mp.carRepair(dmg / 100, plate, [&, plate](bool ok, const nlohmann::json& d) {
            if (!ok) return;
            for (size_t pi = 0; pi < drive.parked.size(); pi++) if (drive.parked[pi].owned && drive.parked[pi].plate == plate) drive.repair(int(pi));   // (drive.js repair: dents out, new lamps, damage 0)
            if (Save::Car* c = garageEntry(plate)) c->damage = 0;
            flash("Repaired \xC2\xB7 -" + fmtM(d.value("fee", 0)), Hud::Flash::Good);
          });
          return;
        }
        if (!spend(fee)) return;
        for (size_t pi = 0; pi < drive.parked.size(); pi++) if (drive.parked[pi].owned && drive.parked[pi].plate == plate) drive.repair(int(pi));   // (drive.js repair: dents out, new lamps, damage 0)
        if (Save::Car* c = garageEntry(plate)) c->damage = 0;
        save.write(*plat);
        flash("Repaired \xC2\xB7 -" + fmtM(fee).substr(0), Hud::Flash::Good);
      };
      DialogOption n; n.label = "Not now"; n.secondary = true;
      D.options = {r, n};
    };
    menus.openDialog(d);
  };
  auto openHut = [&](const std::string& name) {
    Dialog d;
    // (main.js openHut: the hut's counter)
    d.kicker = "MOUNTAIN HUT";
    d.title = name;
    d.rebuild = [&](Dialog& D) {
      D.say = "Warm up by the stove before the next run.";
      DialogOption h;
      h.label = "Hot chocolate"; h.sub = "Hot and sweet, with whipped cream"; h.price = Prices::hotChocolate; h.disabled = save.money < Prices::hotChocolate;
      h.act = [&]() { if (spend(Prices::hotChocolate)) flash("Hot chocolate", Hud::Flash::Gold); };
      DialogOption n; n.label = "Not now"; n.secondary = true;
      D.options = {h, n};
    };
    menus.openDialog(d);
  };
  // (werkstatt.js start() / finish(): the payment (the server's in multiplayer), then the repair itself)
  werk.pay = [&](const std::string& plate, int fee, std::function<void(bool, int)> done) {
    if (mp.active()) {
      double dmg = 0;
      for (auto& p : drive.parked) if (p.owned && p.plate == plate) dmg = p.damage;
      mp.carRepair(dmg / 100, plate, [done](bool ok, const nlohmann::json& d) { done(ok, d.value("fee", 0)); });
      return;
    }
    done(spend(fee), fee);
  };
  werk.repaired = [&](const std::string& plate) {
    for (size_t pi = 0; pi < drive.parked.size(); pi++) if (drive.parked[pi].owned && drive.parked[pi].plate == plate) drive.repair(int(pi));   // (drive.js repair: dents out, new lamps, damage 0)
    if (Save::Car* c = garageEntry(plate)) c->damage = 0;
    save.write(*plat);
  };
  // the medical centre's door (rescue.js: the ambulance brings you there; the bill even into the red)
  const Lot* medical = nullptr;
  const Lot* werkstattLot = nullptr;
  for (const Lot& L : transport.lots) { if (L.hospital) medical = &L; if (L.name == "Werkstatt") werkstattLot = &L; }
  double dollPuff = -9;   // (when a tumbling body last threw up snow)
  double rescueAt = -1;
  auto doRescue = [&]() {
    int fee = save.rescueFee();
    if (rideKind != Ride::None || player.mode == PlayerMode::Sit) return;
    double x = medical ? (medical->ex != 0 ? medical->ex : medical->x) : 4, z = medical ? (medical->ez != 0 ? medical->ez : medical->z) : 34;
    player.setSkisOn(false);
    player.teleport(x, z, 0);
    save.spend(fee, true);
    save.rescues++;
    save.write(*plat);
    flash("Mountain rescue \xC2\xB7 treated at the medical centre \xC2\xB7 -" + fmtM(fee).substr(0), Hud::Flash::Bad);
  };
  // your wreck: the tow truck takes it back to the Autohaus repaired (carrental.js wreckFee: tow + repair)
  struct Tow { int plateIdx; std::string plate; double at; int fee; std::string why; double unseen = 0; };
  std::vector<Tow> tows;
  drive.onWreck = [&](int idx) {
    if (idx < 0 || size_t(idx) >= drive.parked.size() || !drive.parked[size_t(idx)].owned) return;
    int fee = wreckFee();
    if (mp.active()) {   // (Phase 6: the server charges the tow + repair and records the tow; the car ends in a bay)
      double bx = 0, bz = 0, byaw = 0;
      drive.freeBay(bx, bz, byaw);
      mp.tow("wreck", dvec3(bx, world.height(bx, bz), bz), byaw, 0, {});
    } else save.spend(fee, true);
    save.write(*plat);
    tows.push_back({idx, drive.parked[size_t(idx)].plate, simTime + 20, 0, "wreck"});
    flash("Wrecked \xC2\xB7 tow + repair -" + fmtM(fee).substr(0) + " \xC2\xB7 the tow truck brings it back to the Autohaus", Hud::Flash::Bad);
  };
  double leftOnRoadT = 0;
  // (Jan 1 2027, the user: "they also don't actually get towed away in the towing truck") the tow truck comes for it when
  // you are near enough to see it: towJob, the plate of the car it is after, and what happens once it has left with it
  TowTruck towTruck;
  towTruck.world = &world; towTruck.transport = &transport; towTruck.shapes = pc.shapes;
  towTruck.model = [&]() { return pc.roomModel ? pc.roomModel("towtruck") : nullptr; };
  std::string towJob;
  // the truck after this car of yours: 0 not on its way (too far from you, no road there), 1 busy, 2 gone with it
  auto towBy = [&](Drive::Parked& e) {
    if (towJob == e.plate) return towTruck.finished() ? 2 : 1;
    if (towTruck.on()) return 1;   // (another one of yours first)
    if (std::hypot(e.x - cam.pos.x, e.z - cam.pos.z) > 320) return 0;
    const vec3 f = cam.forward();
    if (!towTruck.start(e.wrecked && e.wreckPose ? e.wreckM : drive.parkedMatrix(e), e.length, e.vm ? double(e.vm->size.x) : 2.0, cam.pos, f)) return 0;
    towJob = e.plate;
    return 1;
  };
  auto towEnd = [&](Drive::Parked& e) { if (towJob == e.plate) { towTruck.stop(); towJob.clear(); } e.wrecked = e.wreckPose = false; };

  // autotest phases after the run: walk into a hotel (collision), then ride a gondola
  enum class AT { Menu, Ski, Collide, Lift, Drive, CarFlow, Bus, Rail, Express, Map, Race, Job, Chalet, Weather, Heli, Done } at = AT::Menu;
  if (vehTest && opt.autotest) at = AT::Drive;
  if (off("cartest") && opt.autotest) at = AT::CarFlow;   // (debug: straight to the cars on the player's path)
  CarFlowTest carFlow;
  WreckTest wreckTest;   // (debug wrecktest)
  double npcH = 0;       // (debug npcshot)
  if (off("maptest") && opt.autotest) at = AT::Map;   // (debug: straight to the trail map)
  // (debug: SKI_LEGACY_DEBUG=uitest: each UI screen in turn, a screenshot of it, then quit; <png>_ui_<name>.png)
  const bool uiTest = off("uitest") && opt.autotest;
  struct UiT { int step = 0, f = 0; } uiT;
  if (uiTest) at = AT::Map;
  // (SKI_LEGACY_UISTEP=<name>: from that sample screen on; SKI_LEGACY_UIONLY=1: just that one)
  if (const char* from = std::getenv("SKI_LEGACY_UISTEP")) for (size_t i = 0; i < uiTestScreens().size(); i++) if (uiTestScreens()[i] == from) uiT.step = 10 + int(i);
  const bool uiOnly = std::getenv("SKI_LEGACY_UIONLY") != nullptr;
  if ((off("p5test") || off("racetest")) && opt.autotest) at = AT::Race;   // (debug: straight to the Phase 5 checks)
  if ((off("rescuetest") || off("ambtest") || off("wardtest") || off("helitest") || off("helicheck") || off("helifp")) && opt.autotest) at = AT::Heli;   // (debug: the helicopter, the rescue, the ward)
  bool heliOk = true;
  // (debug: SKI_LEGACY_DEBUG=bridgetest --autotest) under every railway viaduct: sweep a walker across beneath each
  // span (both sides, 14 m out, at the ground) and list every collider that would stop it and is not a pier drawn there;
  // then a train over a viaduct must not be solid to someone well below its floor (trainstop.js CarColliders.add)
  if (off("sinktest") && opt.autotest) { std::fflush(nullptr); const int r = runSinkTest(world, std::getenv("SKI_LEGACY_SINKREF") ? std::getenv("SKI_LEGACY_SINKREF") : "course_ref.json"); std::fflush(nullptr); std::_Exit(r); }
  if (off("bridgetest") && opt.autotest) {
    int bad = 0, piers = 0, probes = 0, nets = 0;
    std::set<int> seenBad;
    auto blocks = [](const Collider& c, double x, double z, double feetY) {
      const double R = 0.35;
      if (c.top < 1e29 && feetY > c.top) return false;
      if (c.r >= 0) return std::hypot(x - c.x, z - c.z) < c.r + R;
      double cs = std::cos(-c.rot), sn = std::sin(-c.rot);
      double lx = (x - c.x) * cs - (z - c.z) * sn, lz = (x - c.x) * sn + (z - c.z) * cs;
      return c.hw + R - std::fabs(lx) > 0 && c.hd + R - std::fabs(lz) > 0;
    };
    auto bsweep = [&](const char* name, const Line& L, const std::vector<Span>& spans, double off0) {
      for (const Span& sp : spans)
        for (double sq = sp.s0 + 2; sq < sp.s1 - 2; sq += 3) {
          Line::P P = L.at(sq);
          const double hl = std::hypot(P.dx, P.dz); if (hl < 1e-6) continue;
          const double rx = -P.dz / hl, rz = P.dx / hl;
          const double cx = P.x + rx * off0, cz = P.z + rz * off0;
          const double g = world.height(cx, cz);
          if (P.y - g < 4.5) continue;   // (not high enough to walk under)
          for (double lat = -14; lat <= 14; lat += 0.5) {
            const double x = cx + rx * lat, z = cz + rz * lat, gy = world.height(x, z);
            if (P.y - gy < 4.5) continue;
            probes++;
            const std::vector<int>* nb = scenery.collidersNear(x, z);
            if (!nb) continue;
            for (int ci : *nb) {
              const Collider& c = scenery.colliders()[size_t(ci)];
              if (!blocks(c, x, z, gy + 0.02)) continue;
              // a pier (this viaduct's, or the one crossing over it: a box from the ground up to its deck) or a race
              // course's B-net along a course that runs under the viaduct (soft, drawn with the course: props.js
              // course.solids, solid in the JS too while the course stands)
              const bool pier = c.r < 0 && !c.soft && std::max(c.hw, c.hd) > 1.2 && c.top < 1e29 && (c.top > P.y - 9 || c.top > gy + 15);   // (gy + 15: the other viaduct's pier where the Express crosses itself)
              if (pier) { piers++; continue; }
              if (c.soft && c.r < 0 && std::min(c.hw, c.hd) < 0.3) { nets++; continue; }
              ++bad;
              if (seenBad.insert(ci).second) SL_WARN("[bridgetest] %s s=%.0f: a collider under the deck (deck %.1f, ground %.1f) at (%.1f, %.1f): %s %.2f x %.2f top %s", name, sq, P.y, gy, c.x, c.z,
                                       c.r >= 0 ? "circle" : "box", c.r >= 0 ? c.r : c.hw, c.r >= 0 ? c.r : c.hd, c.top < 1e29 ? std::to_string(c.top).c_str() : "tall");
              if (seenBad.size() <= 60 && seenBad.count(ci)) SL_INFO("[bridgetest]   collider #%d rot %.2f soft %d rail %d lamp %d brk %.0f", ci, c.rot, int(c.soft), int(c.rail), int(c.lamp), c.brk);
            }
          }
        }
    };
    if (transport.rail.ok) bsweep("Wolkenspitzbahn", transport.rail.line, transport.rail.bridges, 0);
    if (transport.express.ok) bsweep("Legacy Express", transport.express.line, transport.express.bridges, 0);
    // the trains: every car near a point on a viaduct is solid at the deck and not 6 m below it
    int above = 0, below = 0;
    express.update(0, false, dvec3(0)); railway.update(0, false, dvec3(0));
    for (int pass = 0; pass < 2; pass++) {
      const Line& L = pass ? transport.rail.line : transport.express.line;
      const auto& spans = pass ? transport.rail.bridges : transport.express.bridges;
      (void)spans;
      for (double sq = 0; sq < L.length; sq += 10) {   // (the whole line: wherever the trains are now)
          Line::P P = L.at(sq);
          std::vector<Collider> at, under;
          if (pass) { railway.fillColliders(at, dvec3(P.x, P.y + 0.5, P.z)); railway.fillColliders(under, dvec3(P.x, P.y - 6, P.z)); }
          else { express.fillColliders(at, dvec3(P.x, P.y + 0.5, P.z)); express.fillColliders(under, dvec3(P.x, P.y - 6, P.z)); }
          above += int(at.size());
          for (const Collider& c : under) if (std::hypot(c.x - P.x, c.z - P.z) < 30 && c.top - 3.64 > P.y - 3) below++;
        }
    }
    SL_INFO("[bridgetest] %d probes under the viaducts: %d pier contacts (drawn piers), %d course B-net contacts, %d unexpected colliders; trains: %d car colliders at deck level, %d solid to a walker 6 m below the deck",
            probes, piers, nets, bad, above, below);
    SL_INFO("[bridgetest] %s", bad == 0 && below == 0 ? "PASS" : "FAIL");
    std::fflush(nullptr);
    std::_Exit(bad == 0 && below == 0 ? 0 : 1);
  }
  const bool heliRun = at == AT::Heli;
  // (Phase 5 autotest) a race, a job, a chalet and a piece of furniture, a weather change
  bool raceOk = true, jobOk = true, chaletOk = true, weatherOk = true, sledOk = true;
  struct P5T { const Course* course = nullptr; int resF = -1; int64_t money0 = 0; int done0 = 0, furn0 = 0; Jobs::Offer offer; bool haveOffer = false; } t5;
  // (Phase 4 autotest) the menus, a purchase, save / reload, the trail map
  bool menuOk = true, settingOk = true, buyOk = true, saveOk = true, mapOk = true, chargeOk = true;
  int skiFrame0 = 0, menuStep = 0;
  bool atRealKeys = false, textWanted = false;   // (autotest: the menus read the real events: keys pushed through SDL)
  std::string pendingPng;
  // (debug: SKI_LEGACY_DEBUG=admintest) the admin panel driven as a player would (single player: --autotest; multiplayer:
  // --mptest, before the dropped connection; the name with SKI_LEGACY_MPTEST_NAME=Icey27)
  AdminPanel::TestHooks adminHooks;
  adminHooks.playerPos = [&]() { return player.pos; };
  adminHooks.banner = [&]() { return mp.banner; };
  adminHooks.serverWeather = [&]() { return mp.weather(); };
  adminHooks.serverHour = [&]() { return mp.hourNow().value_or(-1.0); };
  adminHooks.shot = [&](const std::string& n) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, n.c_str()); };
  adminHooks.key = [&](platform::Key k) { plat->pushKey(k, true); plat->pushKey(k, false); };
  bool adminTestOk = true, adminTestDone = false;
  // (debug: a room's test with ",winlive": every picture taken in a room is followed by a second one 4 s of game time
  // later, "<name>_b" (the view out of the windows has moved on), the test standing still meanwhile; the mean frame time
  // of those frames is logged: the first half without the windows' view, the second with it. ",noportal": never)
  int winHold = 0, winStep = 1, winFrames = 0;
  std::string winPng;
  double winT0 = 0, winTm = 0;
  int64_t money0 = 0, liftMoney0 = 0;
  dvec3 spawnPos = player.pos;
  double spawnHeading = player.heading;
  int phaseFrame = 0;
  bool skiOk = true, collideOk = true, liftOk = true, driveOk = true, trafficOk = true, busOk = true, railOk = true, expressOk = true;
  // (Phase 3 autotest) drive 20 s on a road; a traffic car follows its lane; ride the bus, the Wolkenspitzbahn, the Express
  int testCar = -1;
  double driveT = 0, driveTop = 0, driveDist = 0, driveMaxSink = 0;
  dvec3 driveStart{0}, drivePrev{0};
  int testRoad = -1;
  std::vector<dvec3> traffic0;
  double rideTest = 0;
  dvec3 ridePos0{0};
  bool rideBoarded = false;
  double skiDist = 0, skiDrop = 0, skiDistStart = 0;
  const Collider* hotel = nullptr;
  dvec3 walkStart{0};
  LiftLine* testLine = nullptr;
  double rideT = 0, rideP0 = 0, rideP1 = 0;
  bool boarded = false, gotOff = false, ridePng = false;
  LiftExit expectExit;
  std::string offAt;

  // ---------------------------------------------------------------- (Phase 4) the menus' hooks
  menus.hooks.start = [&]() {
    menus.close();
    if (!opt.autotest) trans.fade();   // (from the summit down to where you are: the logo while the place comes in)
    const bool bed = ward.inBed();   // (out to the main menu and PLAY again: that was a way out of the hospital)
    if (showcaseOn) { showcaseOn = false; if (!bed) player.teleport(4, 34, PI); }
    started = true;
    if (!opt.autotest) plat->setRelativeMouse(true);
    if (!bed) flash(save.skis.empty() ? "Welcome to Legacy Village \xC2\xB7 buy skis at the ski shop" : "Welcome back to Legacy Village", Hud::Flash::Good);
  };
  // the trail map's live markers (trailmap.js markers()): the other players, the job's target, your cars (the one you
  // drive / parked; grey while impounded)
  tmap.live = [&](TrailMap::Live& L) {
    L.ownChalet = chalets.owned() ? chalets.ownedHouse() : -1;
    if (mp.active()) for (const auto& [pid, r] : mp.players) if (r.ok && r.interior.empty()) { TrailMap::Marker k; k.x = r.pos.x; k.z = r.pos.z; k.yaw = r.yaw; k.label = r.name; k.kind = "player"; L.players.push_back(k); }
    if (oddJobs.active() && tmap.mark.on) { TrailMap::Marker k; k.x = tmap.mark.x; k.z = tmap.mark.z; k.kind = "target"; k.label = tmap.mark.label; k.what = "Your job \xC2\xB7 follow the arrow"; L.jobs.push_back(k); }
    for (const auto& e : drive.parked) if (e.owned && !e.plate.empty()) {
      TrailMap::Marker k; k.x = e.x; k.z = e.z; k.kind = e.impoundDay > save.day ? "impound" : "car";
      k.label = (e.spec ? e.spec->label : std::string("Your car")) + (e.impoundDay > save.day ? " \xC2\xB7 impounded" : "");
      L.mine.push_back(k);
    }
  };
  // (the layer switches are remembered: trailmap.js LAYER_KEY)
  { std::string lay = save.settingStr("mapLayers", ""); for (int i = 0; i < 7 && i < int(lay.size()); i++) tmap.setLayer(i, lay[size_t(i)] != '0'); }
  menus.hooks.records = [&]() { std::vector<Menus::Hooks::Record> out; for (const auto& r : races.records()) out.push_back({r.name, r.best, r.medal}); return out; };
  menus.hooks.resume = [&]() { menus.close(); if (!opt.autotest) plat->setRelativeMouse(true); };
  menus.hooks.quit = [&]() { running = false; };
  menus.hooks.mainMenu = [&]() { heli.rescue.keep = heli.rescuing(); heli.abort(); save.write(*plat); started = false; if (!opt.autotest) { trans.fade(); streamIn = true; } menus.open(Menus::Screen::Main, -1); };
  menus.hooks.village = [&]() {
    menus.close();
    if (heli.rescuing()) { flash("The rescue is under way", Hud::Flash::Bad); return; }
    if (ward.inBed()) { flash("You are in hospital \xC2\xB7 you can go when you are well again", Hud::Flash::Bad); return; }
    if (rooms.inside()) rooms.leave();
    races.abort();
    if (rideKind == Ride::None && player.mode != PlayerMode::Sit) { player.setSkisOn(false); player.teleport(4, 34, PI); flash("Back in Legacy Village", Hud::Flash::Good); }
    else flash("Get off first", Hud::Flash::Bad);
  };
  menus.hooks.setting = [&](const std::string& k) { applySetting(k); };
  menus.hooks.character = [&](const std::string&) { rig.load(assets, rigColour()); save.markDirty(); };
  menus.hooks.showcase = [&](bool on) {
    showcaseOn = on;
    if (on && rideKind == Ride::None && player.mode != PlayerMode::Sit && !ward.inBed()) {
      player.setSkisOn(false);
      player.teleport(4, 34, PI);
      showcaseYaw = std::atan2(-3.4, -1.2) + 0.35;   // (facing the camera, a little turned)
    }
  };
  menus.hooks.spin = [&](float d) { showcaseYaw += d; };
  menus.hooks.bindingsChanged = [&]() { save.write(*plat); };
  menus.hooks.resetProgress = [&]() {
    save.reset();
    drive.parked.erase(std::remove_if(drive.parked.begin(), drive.parked.end(), [](const Drive::Parked& e) { return e.owned && !e.driving; }), drive.parked.end());
    input.resetBindings();
    applySetting("");
    save.write(*plat);
    flash("Progress reset: a new save", Hud::Flash::Good);
  };
  menus.hooks.flash = [&](const std::string& t, int k) { flash(t, k == 1 ? Hud::Flash::Bad : k == 2 ? Hud::Flash::Gold : Hud::Flash::Good); };

  // ---------------------------------------------------------------- (Phase 6) the multiplayer session's hooks
  // the garage, the skier and the trains follow the swapped save (main.js applyMpSave)
  auto syncGarage = [&]() {
    drive.parked.erase(std::remove_if(drive.parked.begin(), drive.parked.end(), [](const Drive::Parked& e) { return e.owned && !e.driving; }), drive.parked.end());
    for (const Save::Car& c : save.garage) {
      bool have = false;
      for (const auto& e : drive.parked) have = have || (e.owned && e.plate == c.plate);
      if (!have) { int i = drive.addOwned(c.id, c.plate, c.damage); if (i >= 0) { drive.dress(i, c.paint, c.rims); drive.parked[size_t(i)].dents = unpackDents(c.dents); } }
    }
    nlohmann::json& imp = save.data("impound", nlohmann::json::array());
    for (auto& r : imp) for (auto& e : drive.parked) if (e.owned && e.plate == r.value("plate", std::string())) e.impoundDay = r.value("day", 0);
  };
  mp.host.save = &save;
  mp.host.plat = plat.get();
  mp.host.flash = [&](const std::string& t, int k) { flash(t, k == 1 ? Hud::Flash::Bad : k == 2 ? Hud::Flash::Gold : Hud::Flash::Good); };
  mp.host.setAI = [&](bool on) { aiOn = on; };
  mp.host.applySave = [&]() {
    syncGarage();
    rig.load(assets, rigColour());
    player.hasSkis = !save.skis.empty();
    if (rideKind == Ride::None && player.mode != PlayerMode::Sit) player.setSkisOn(false);
    pc.online = mp.active(); pc.mpPid = mp.pid;
    // the trains on the world's shared timelines (transit.js): every client places them from the server's clock
    if (mp.active()) {
      railway.mpTime = [&]() { return mp.lineTime("train|rail") / 1000.0; };
      express.mpTime = [&](int dir) { return mp.lineTime(dir > 0 ? "express|e" : "express|w") / 1000.0; };
      // (transit.js hooks.lifts) each gondola / chairlift on its own timeline '<kind>|L<line>'; they crawl through their end stations
      lifts.setMp([&](size_t i) { return mp.lineTime((lifts.lines()[i].gondola ? "gondola|L" : "chair|L") + std::to_string(i)) / 1000.0; });
      // (transit.js hooks.bus) the ski buses: each round on its timeline 'bus|R<round>', the shared hold-ups
      BusLine::Mp bh;
      bh.time = [&](const std::string& l) { return mp.lineTime("bus|" + l) / 1000.0; };
      bh.rate = [&](const std::string& l) { auto it = mp.warps.find("bus|" + l); return it == mp.warps.end() || !it->second.contains("rate") ? 1.0 : it->second["rate"].get<double>(); };
      bh.now = [&]() { return mp.net.serverNow(); };
      bh.pid = [&]() { return int(mp.pid); };
      bh.report = [&](const BusLine::Hold& h) {
        nlohmann::json d{{"bus", h.bus}, {"d", h.clear ? 0.0 : h.d}, {"sh", h.clear ? 0.0 : h.sh}};
        if (!h.clear) { d["dd"] = h.dd; d["sv"] = h.sv; d["ram"] = h.ram; d["bt"] = h.bt; }
        mp.net.request("busHold", d, [](const net::NetResult&) {});
      };
      buses.setMp(&bh);
      mp.net.request("busHolds", nlohmann::json::object(), [&, busHoldOf](const net::NetResult& r) {
        if (!r.ok || !mp.active() || !r.d.contains("holds") || !r.d["holds"].is_array()) return;
        std::vector<BusLine::Hold> L;
        for (auto& x : r.d["holds"]) L.push_back(busHoldOf(x));
        buses.setHolds(L);
      });
    } else { railway.mpTime = nullptr; express.mpTime = nullptr; lifts.setMp(nullptr); mpLift = MpLift{}; buses.setMp(nullptr); mpBusWait = MpBusWait{}; }
    // (net/heli.js hooks) the helicopter pad: one copy at a time, rented at the server
    if (mp.active()) { heli.mpReady = [&]() { return mp.heliReady(); }; heli.mpRent = [&](std::function<void(bool)> done) { mp.heliRent(std::move(done)); }; heli.mpWait = [&]() { return mp.heliWait(); }; }
    else { heli.mpReady = nullptr; heli.mpRent = nullptr; heli.mpWait = nullptr; heli.padHidden = false; }
    // a chalet bought at the server (one each, the plot free; session.js buyChalet)
    if (mp.active()) pc.buyChalet = [&](int plot, const std::string& nm, std::function<void(bool)> done) {
      mp.buy("chalet", {{"id", plot}, {"name", nm}, {"meta", {{"plan", 2}, {"layout", 3}}}}, [&, plot, done](bool ok, const nlohmann::json& d) {
        if (ok && d.contains("chalet")) { save.data("chalet") = d["chalet"]; mp.profile["chalet"] = d["chalet"]; mp.chaletOwners[plot] = mp.name; mp.chaletPlot = plot; }
        done(ok);
      });
    };
    else pc.buyChalet = nullptr;
    if (mp.active()) {
      const nlohmann::json& pos = save.data("pos");
      if (pos.contains("x") && pos.contains("z") && pos["x"].is_number() && rideKind == Ride::None) player.teleport(pos["x"].get<double>(), pos["z"].get<double>(), pos.value("h", PI), pos.value("y", 1e30) + 1.5);
    }
  };
  mp.host.onLost = [&](const std::string& why) {
    if (rideKind == Ride::Passenger) { rideKind = Ride::None; player.standUp(player.pos.x + 2, player.pos.z, player.heading); }
    started = false;
    menus.inGame = false;
    menus.open(Menus::Screen::Main);
    plat->setRelativeMouse(false);
    flash(why, Hud::Flash::Bad);
  };
  mp.host.onKickInterior = [&](const std::string& id) {
    if (id.rfind("chalet:", 0) == 0 && chalets.visiting()) { rooms.leave(); flash("The owner closed the door", Hud::Flash::Bad); }
  };
  mp.host.adminTp = [&](double x, double z, double yaw, const std::string& to) {
    if (rideKind != Ride::None || rooms.inside() || races.active()) { flash("The server tried to move you to " + to + " \xC2\xB7 get out first", Hud::Flash::Bad); return; }
    player.teleport(x - std::sin(yaw) * 1.8, z - std::cos(yaw) * 1.8, yaw);
    flash("Moved next to " + to, Hud::Flash::Good);
  };
  // ("Admin · new", ui/adminnew.js + the old panel's free camera, admin.js: the account Icey27 only) game/adminpanel
  auto adminRelease = [&]() -> bool {   // (adminnew.js releaseLocal: your cars out of the tow yard)
    bool any = false;
    for (auto& e : drive.parked) if (e.owned && e.impoundDay > save.day) { e.impoundDay = -1; any = true; }
    nlohmann::json& imp = save.data("impound", nlohmann::json::array());
    if (!imp.empty()) { any = true; imp = nlohmann::json::array(); }
    save.markDirty();
    return any;
  };
  mp.host.adminRelease = [&]() { adminRelease(); };
  AdminHost ah;
  ah.online = [&]() { return mp.active(); };
  ah.account = [&]() { if (mp.active()) return mp.name; auto a = mp.account(); return a ? a->name : std::string(); };
  ah.worldId = [&]() { return mp.worldId; };
  ah.money = [&]() { return save.money; };
  ah.addMoney = [&](int64_t d) { if (d >= 0) save.earn(d); else save.spend(-d, true); save.markDirty(); save.write(*plat); };
  ah.hour = [&]() { return hour; };
  ah.setHour = [&](double h) { hour = h; save.hour = h; save.markDirty(); };
  ah.weather = [&]() { return weather.current(); };
  ah.setWeather = [&](int w) { weather.set(w); weather.timer = 300; };   // (held a while before the weather moves on)
  ah.releaseLocal = adminRelease;
  ah.teleportRefusal = [&]() -> std::string {
    if (rideKind != Ride::None || player.mode == PlayerMode::Sit || rooms.inside() || races.active() || heli.active() || heli.rescuing()) return "Get out first (vehicle, ride, race or inside)";
    return "";
  };
  ah.teleport = [&](double x, double z, double heading, const std::string& label) {
    pc.fade();
    player.setSkisOn(false);
    player.teleport(x, z, heading);
    flash(label, Hud::Flash::Good);
  };
  ah.places = [&]() {
    std::vector<AdminHost::Place> out;
    auto add = [&](const std::string& l, const std::string& s, double x, double z, double hd) { if (std::isfinite(x) && std::isfinite(z)) out.push_back({l, s, x, z, hd}); };
    add("Legacy Village", "The plaza", 4, 34, PI);
    add("Chalet village", "The Chaletweg", 500, 1075, 0);   // (chaletroad.js CHALET_PLACE: the chalet village's centre)
    { dvec3 dp; dvec2 dout; if (showroom.doorSpot(dp, dout)) add("Autohaus", "The showroom door", dp.x, dp.z, 0); }   // (carrental.js door)
    if (playData.hospital.ok) add("Medical centre", "The front door", playData.hospital.ex, playData.hospital.ez, std::atan2(playData.hospital.dirx, playData.hospital.dirz));
    for (const LiftLine& l : lifts.lines()) {   // every gondola's top station, facing downhill
      if (!l.gondola) continue;
      const double k = l.cfg.stationSize * 0.5 + 9, x = l.top.x + l.dir.x * k + l.sideV.x * 4, z = l.top.z + l.dir.y * k + l.sideV.y * 4;
      const double gx = (world.height(x + 2, z) - world.height(x - 2, z)) / 4, gz = (world.height(x, z + 2) - world.height(x, z - 2)) / 4;
      add(l.name, l.topName.empty() ? "Summit" : "Summit \xC2\xB7 " + l.topName, x, z, std::hypot(gx, gz) > 0.03 ? std::atan2(-gx, -gz) : std::atan2(l.dir.x, l.dir.y));
    }
    return out;
  };
  ah.camRefusal = [&]() -> std::string {
    if (!started || paused || trans.active()) return "Free camera \xC2\xB7 not now";
    if (races.active()) return "Free camera \xC2\xB7 free ride only";
    if (rooms.inside()) return "Free camera \xC2\xB7 not inside";
    if (heli.active()) return "Free camera \xC2\xB7 not while flying the helicopter";
    return "";
  };
  ah.drop = [&](double x, double z, double heading) {   // admin.js dropHere
    if (player.mode == PlayerMode::Sit || rideKind != Ride::None) return;
    player.teleport(x, z, heading);
    if (player.hasSkis) player.setSkisOn(true);
    if (mp.active()) mp.adminOp("tp", {{"x", x}, {"z", z}, {"label", "Free camera drop"}}, {});
    flash("Dropped here", Hud::Flash::Good);
  };
  ah.ground = [&](double x, double z) { return world.height(x, z); };
  ah.flash = [&](const std::string& t, int k) { flash(t, k == 1 ? Hud::Flash::Bad : k == 2 ? Hud::Flash::Gold : Hud::Flash::Good); };
  ah.sound = [&](const char* s) { audio.play(s); };
  ah.op = [&](const std::string& op, nlohmann::json d, std::function<void(bool, const nlohmann::json&, const std::string&)> done) { mp.adminOp(op, std::move(d), std::move(done)); };
  ah.clock = [&](double h, const std::string& w) { mp.adminClock(h, w); };
  ah.relativeMouse = [&](bool on) { if (!opt.autotest && !mptest) plat->setRelativeMouse(on); };
  ah.sensitivity = [&]() { return float(save.setting("sensitivity", 1)); };
  AdminPanel admin(menus, ui, *plat, input, std::move(ah));
  menus.hooks.adminShown = [&]() { return admin.allowed(); };
  menus.hooks.admin = [&]() { menus.close(); admin.open(); };
  mp.host.onBusHold = [&, busHoldOf](const nlohmann::json& d) { if (mp.active()) buses.setHold(busHoldOf(d)); };
  mp.host.onSeatLost = [&](const nlohmann::json& d) {
    if (d.value("k", std::string()) == "car" && rideKind == Ride::Passenger) {
      rideKind = Ride::None;
      player.standUp(player.pos.x + 2.2, player.pos.z, player.heading);
      flash("Out of " + d.value("v", std::string("the")) + "'s car", Hud::Flash::Bad);
    }
  };
  mp.host.onBrk = [&](const nlohmann::json& d, double age) {   // (session.js: another player's knock, breakables.remote)
    const auto& v = d.value("v", nlohmann::json());
    if (d.value("k", std::string()).empty() || !d.contains("id") || !d["id"].is_string() || !v.is_array() || v.size() != 3 || !v[0].is_number() || !v[1].is_number() || !v[2].is_number()) return;
    const bool ok = breakFx.remote(d["k"].get<std::string>(), d["id"].get<std::string>(), dvec3(v[0].get<double>(), v[1].get<double>(), v[2].get<double>()), age, simTime);
    SL_INFO("[mp] brk %s %s (%.1f s ago): %s", d["k"].get<std::string>().c_str(), d["id"].get<std::string>().c_str(), age, ok ? "knocked here too" : "not found / down already");
  };
  mp.host.plots = [&]() { std::vector<int> v; for (const ChaletHouse& h : playData.chalets) v.push_back(h.id); return v; };
  mp.host.transitFingerprint = [&]() {
    static std::string fp;   // (kept once every system is there, as transit.js)
    if (!fp.empty()) return fp;
    const std::string h = transitHash(transitParts(railway, express, buses, transport, lifts));
    if (transport.rail.ok && express.trainCount() > 0 && transport.fleet.ok) fp = h;
    return h;
  };
  if (const char* dbg = std::getenv("SKI_LEGACY_DEBUG"); dbg && std::strstr(dbg, "ttlog")) {   // (the parts, to hold against the web game's)
    const std::string parts = transitParts(railway, express, buses, transport, lifts);
    SL_INFO("[ttlog] parts %s", parts.c_str());
    SL_INFO("[ttlog] fingerprint %s", transitHash(parts).c_str());
  }
  // your presence (main.js mpPose): the car's pose while you drive, the sled's on a snowmobile, else you
  mp.host.pose = [&](MpPose& o) {
    o.x = player.pos.x; o.y = player.pos.y; o.z = player.pos.z; o.yaw = player.heading;
    o.vx = player.vel.x; o.vy = player.vel.y; o.vz = player.vel.z;
    if (rooms.inside()) {
      Interiors::Room r = rooms.room();
      o.interior = r == Interiors::Room::Hospital ? "hospital" : r == Interiors::Room::Shop ? "skishop" : r == Interiors::Room::Autohaus ? "carrental" : chalets.insidePlot() >= 0 ? "chalet:" + std::to_string(chalets.insidePlot()) : "";
      o.st = int(net::St::Walk);
      // (hospitalroom.js mpPose) lying in your hospital bed: state fall at the bed's spot, flat on the back; on a
      // visitor's chair: seated there
      dvec3 wp;
      double wyaw = 0;
      bool patient = false;
      if (r == Interiors::Room::Hospital && ward.mpPose(wp, wyaw, patient)) {
        o.x = wp.x; o.y = wp.y; o.z = wp.z; o.yaw = wyaw; o.vx = o.vy = o.vz = 0; o.lean = 0;
        o.st = int(patient ? net::St::Fall : net::St::Sit); o.crouch = patient ? -PI / 2 : 0; o.flags = patient ? net::fallFlags(1, false, 0, 0, 0) : 0u;
      }
      return;
    }
    if (rideKind == Ride::Car) {
      dvec3 p = drive.pos();
      dvec2 v = drive.vel();
      o.x = p.x; o.y = p.y; o.z = p.z; o.yaw = drive.yaw(); o.vx = v.x; o.vy = 0; o.vz = v.y;
      o.st = int(net::St::Drive);
      o.flags = net::F::car | (drive.lights() ? net::F::lights : 0u);
      return;
    }
    if (rideKind == Ride::Sled) {
      dvec3 p;
      double yaw;
      if (sleds.current(p, yaw)) { o.x = p.x; o.y = p.y; o.z = p.z; o.yaw = yaw; }
      o.st = int(net::St::Drive);
      o.flags = net::F::sled;
      return;
    }
    if (heli.active()) {   // (net/heli.js MpHeli.pose: flying, your row is the helicopter's pose, its pitch and roll, the rotor at flight power)
      const HeliFlight& hf = heli.flight;
      o.x = hf.pos.x; o.y = hf.pos.y; o.z = hf.pos.z; o.yaw = hf.yaw; o.vx = hf.vel.x; o.vy = hf.vel.y; o.vz = hf.vel.z;
      o.st = int(net::St::Fly); o.crouch = hf.pitch; o.lean = hf.roll; o.flags = heli.rpm > 0.6 ? net::F::lights : 0u;
      return;
    }
    // (on your way to your seat or out of the train while it stands: they see you walk, up the steps and along the aisle)
    if ((rideKind == Ride::Rail || rideKind == Ride::Express || rideKind == Ride::Bus) && trainStep.on) {
      const TrainRide tr = rideKind == Ride::Rail ? railway.ride() : rideKind == Ride::Bus ? buses.walkRide() : express.ride();
      dvec3 foot, vel;
      double yaw = 0;
      if (tr.speed < 0.05 && trainStep.body(tr, foot, yaw, vel)) {
        o.x = foot.x; o.y = foot.y; o.z = foot.z; o.yaw = yaw; o.vx = vel.x; o.vy = 0; o.vz = vel.z;
        o.st = int(net::St::Walk); o.flags = player.hasSkis ? net::F::hasSkis : 0u; return;
      }
    }
    if (rideKind == Ride::Passenger || rideKind == Ride::Bus || rideKind == Ride::Rail || rideKind == Ride::Express) { o.st = int(net::St::Ride); o.vx = o.vy = o.vz = 0; o.flags = 0; return; }
    o.st = player.mode == PlayerMode::Sit ? int(net::St::Sit) : player.mode == PlayerMode::Ski ? int(net::St::Ski) : player.mode == PlayerMode::Fall ? int(net::St::Fall) : int(net::St::Walk);
    o.crouch = player.crouch; o.lean = player.lean;
    o.flags = (player.air ? net::F::air : 0u) | (player.tuck ? net::F::tuck : 0u) | (player.skisOn ? net::F::skisOn : 0u) |
              (player.hasSkis && !player.skisOn ? net::F::carry : 0u) | (player.hasSkis ? net::F::hasSkis : 0u);
    if (player.mode == PlayerMode::Fall) {
      const FallState& F = player.fall;
      o.crouch = F.pitch; o.lean = F.roll;
      o.flags = (player.skisOn ? net::F::skisOn : 0u) | (player.hasSkis ? net::F::hasSkis : 0u) |
                net::fallFlags(player.fallSide, player.air, F.ball, F.getUp, F.axisHeading - player.heading);
    }
  };
  mpv.myCarSeat = [&](int seat, dvec3& p, double& yaw) {
    if (rideKind != Ride::Car) return false;
    yaw = drive.yaw();
    dvec3 f(std::sin(yaw), 0, std::cos(yaw)), rt(f.z, 0, -f.x);
    p = drive.pos() + f * (seat <= 1 ? 0.15 : -0.75) + rt * (seat == 1 || seat == 3 ? -0.42 : 0.42) + dvec3(0, 0.45, 0);
    return true;
  };
  // your car's frame and seats while you drive: the players riding with you, the taxi's fare (vehicles.js localCar)
  auto myCarFrame = [&](glm::dmat4& M, CarTemplate& t) {
    if (rideKind != Ride::Car || !drive.active()) return false;
    M = drive.carMatrix(); t = drive.carTemplate();
    return t.S != nullptr;
  };
  mpv.myCar = myCarFrame;
  mpv.models = &vmodels;
  mpv.assets = &assets; mpv.dev = dev.get();
  mpv.patientSpot = [&](double x) { return ward.patientSpot(x); };
  mpv.world = &world; mpv.scenery = &scenery; mpv.solids = &solids;
  mpv.sledKnown = [&](int pid, const dvec3& p) { return sleds.isTheirs(pid, p); };
  // (net/vehicles.js updateTow) another player's tow truck on a job
  std::shared_ptr<Model> mpTowTruck;
  bool mpTowTried = false;
  mpv.drawTow = [&](Renderer& r, const dvec3& p, double yaw) {
    if (!mpTowTried) { mpTowTried = true; mpTowTruck = pc.roomModel ? pc.roomModel("towtruck") : nullptr; }
    if (mpTowTruck) r.submitModel(*mpTowTruck, p + dvec3(0, 0.02, 0), glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)), nullptr, true);
  };
  // (transit.js seat) the others riding a cabin / chair: their seat in it as it is drawn here (no lag)
  mpv.transitSeat = [&](const std::string& k, const std::string& v, int n, dvec3& p, double& yaw) {
    // (the trains / the Express: on the shared timelines, so their seat in the car as drawn here; a bus: the fleet bus
    // of that number here, while it is where they are: the buses still run on this machine's clock)
    if (k == "train") return v.rfind("rail-", 0) == 0 && railway.seatWorld(std::atoi(v.c_str() + 5), n, p, yaw);
    if (k == "express") return express.seatWorld(v, n, p, yaw);
    if (k == "bus") {
      return v.rfind("bus:", 0) == 0 && buses.seatWorld(std::atoi(v.c_str() + 4), n, p, yaw);   // (the buses are on the shared timelines too)
    }
    if (k != "gondola" && k != "chair") return false;
    int li = -1, ci = -1;
    if (std::sscanf(v.c_str(), "L%d-%d", &li, &ci) != 2 || li < 0 || size_t(li) >= lifts.lines().size()) return false;
    const LiftLine& l = lifts.lines()[size_t(li)];
    if (ci < 0 || size_t(ci) >= l.s.size() || !l.near) return false;
    const Seat s = l.seatInto(size_t(ci), n);
    p = s.pos; yaw = std::atan2(s.fwd.x, s.fwd.z);
    return true;
  };
  mpv.busWall = [&](int n) { return buses.wallOf(n); };
  mpv.trainWall = [&](int n) { const auto& S = transport.rail.seats; if (n < 0 || S.empty()) return 0; const vec4& q = S[size_t(n) % S.size()]; return seatWall(q.x, q.w); };
  mpv.cabinRack = [&](const std::string& v, int n, dvec3& at, dvec3& up, dvec3& out) {
    int li = -1, ci = -1;
    if (std::sscanf(v.c_str(), "L%d-%d", &li, &ci) != 2 || li < 0 || size_t(li) >= lifts.lines().size()) return false;
    const LiftLine& l = lifts.lines()[size_t(li)];
    if (!l.gondola || ci < 0 || size_t(ci) >= l.s.size()) return false;
    l.rackOf(size_t(ci), n, at, up, out);
    return true;
  };
  // (remote.js poseOne: the other players as the game's own skier rig; vehicles.js updateRescue: their rescues)
  mpv.ground = [&](double x, double z, double y) { return world.groundHeight(x, z, y); };
  mpv.drawRescue = [&](Renderer& r, const MpView::RescueDraw& o) {
    if (o.heli) heli.drawOther(r, o.hp, o.yaw, o.pitch, o.roll, o.rpm, o.rope, o.time);
    if (o.amb) heli.rescue.amb.drawAt(r, o.ax, o.az, o.ayaw, o.lights, o.time, double(pc.night));
  };
  mpv.rescuePoint = [&](const MpView::RescueDraw& o, bool seat) { return heli.otherPoint(o.hp, o.yaw, o.pitch, o.roll, seat); };
  oddJobs.carFrame = myCarFrame;
  // the chalets of the others (MP.chalets), buying through the server, visiting with the owner's yes
  pc.chaletOwner = [&](int plot) -> std::string {
    if (static const char* who = opt.autotest ? std::getenv("SKI_LEGACY_CHALETOTHERS") : nullptr; who && plot % 3 == 0) return who;   // (debug: photos of the others' boards)
    if (!mp.active()) return "";
    auto it = mp.chaletOwners.find(plot);
    return it != mp.chaletOwners.end() && it->second != mp.name ? it->second : "";
  };
  pc.visitChalet = [&](int plot, const std::string& owner, std::function<void(bool, const nlohmann::json&)> done) {
    mp.ask("chaletVisit", "", plot, [&, plot, owner, done](bool allow, const std::string& why) {
      if (!allow) { flash(why.empty() ? owner + " did not let you in" : why, Hud::Flash::Bad); done(false, nlohmann::json::array()); return; }
      mp.chaletFurniture(plot, [&, plot, done](bool, const nlohmann::json& furniture) {
        mp.setInterior("chalet:" + std::to_string(plot), [&, furniture, done](bool ok) {
          if (!ok) flash("Not allowed in", Hud::Flash::Bad);
          done(ok, furniture);
        });
      });
    });
  };
  // the MULTIPLAYER screen
  auto healthUrl = [&]() {
    net::Url u;
    if (!u.parse(mp.url)) return std::string();
    std::string base = (u.tls ? "https://" : "http://") + (u.host.find(':') != std::string::npos ? "[" + u.host + "]" : u.host) + ":" + std::to_string(u.port);
    return base + (u.path.rfind("/ws", 0) == 0 ? "/ws/health" : "/health");
  };
  menus.mp.account = [&]() { auto a = mp.account(); return a ? a->name : std::string(); };
  menus.mp.status = [&]() { return mp.statusLine(); };
  menus.mp.server = [&]() { return mp.url; };
  menus.mp.health = [&]() {
    if (mpHealth.done() && mpHealthLine.empty()) {
      auto j = nlohmann::json::parse(mpHealth.body, nullptr, false);
      if (mpHealth.status == 200 && j.is_object())
        mpHealthLine = "Online \xC2\xB7 " + std::to_string(j.value("worlds", 0)) + (j.value("worlds", 0) == 1 ? " world \xC2\xB7 " : " worlds \xC2\xB7 ") +
                       std::to_string(j.value("players", 0)) + " players \xC2\xB7 you join the fullest world with room (up to " + std::to_string(net::MAX_PLAYERS) + ")";
      else mpHealthLine = "The server does not answer" + (mpHealth.error.empty() ? std::string() : " (" + mpHealth.error + ")");
    }
    return mpHealthLine;
  };
  menus.mp.busy = [&]() { return mp.connecting(); };
  menus.mp.online = [&]() { return mp.active(); };
  menus.mp.players = [&]() {
    std::vector<std::string> v{"World " + std::to_string(mp.worldId) + " \xC2\xB7 " + std::to_string(mp.players.size() + 1) + "/" + std::to_string(mp.worldMax)};
    v.push_back(mp.name + " (you)");
    for (auto& [id, r] : mp.players) v.push_back(r.name);
    return v;
  };
  menus.mp.opened = [&]() { if (!mpHealth.busy()) { mpHealthLine.clear(); mpHealth.start(healthUrl()); } };
  menus.mp.registerName = [&](const std::string& nm) {
    mp.registerName(nm, [&](bool ok, const std::string& msg) { if (ok) flash("Registered as " + msg + " \xC2\xB7 JOIN A WORLD", Hud::Flash::Good); });
  };
  menus.mp.forget = [&]() { mp.forgetAccount(); };
  menus.mp.closed = [&]() { if (!mp.active() && !mp.connecting()) mp.net.close("menu"); };   // (a socket left open after REGISTER)
  menus.mp.join = [&]() {
    mp.start([&](bool ok, const std::string& msg) {
      if (!ok) { flash(msg, Hud::Flash::Bad); return; }
      menus.close();
      if (showcaseOn) showcaseOn = false;
      started = true;
      if (rideKind == Ride::None && player.mode != PlayerMode::Sit && save.data("pos").empty()) { player.setSkisOn(false); player.teleport(4, 34, PI); }
      if (!opt.autotest && !mptest) plat->setRelativeMouse(true);
      flash("Multiplayer \xC2\xB7 world " + std::to_string(mp.worldId) + " \xC2\xB7 " + std::to_string(mp.players.size() + 1) + " player(s) here", Hud::Flash::Good);
    });
  };
  menus.mp.leave = [&]() {
    if (rideKind == Ride::Passenger) { rideKind = Ride::None; player.standUp(player.pos.x + 2, player.pos.z, player.heading); }
    if (rooms.inside()) rooms.leave();
    races.abort();
    mp.leave();
    started = false;
    menus.open(Menus::Screen::Main, -1);
    flash("Back to single player", Hud::Flash::Good);
  };
  {
    std::string un;
    for (char c : plat->userName()) if (std::isalnum(static_cast<unsigned char>(c))) un += c;
    if (un.size() > 10) un.resize(10);
    if (un.size() < 3) un = "Skier";
    menus.mp.suggested = un + std::to_string(10 + unsigned(plat->timeSeconds() * 1000) % 90);
  }
  // E near another player's car: ask the owner (they get Y / N), then the server seats you in it (carride.js)
  auto askRide = [&](const std::string& owner) {
    flash("Asking " + owner + " for a ride...", Hud::Flash::Good);
    mp.ask("carRide", owner, -1, [&, owner](bool allow, const std::string& why) {
      if (!allow) { flash(why.empty() ? owner + " said no" : why, Hud::Flash::Bad); return; }
      mp.claimSeat("car", owner, 5, [&, owner](bool ok, const nlohmann::json& d) {
        if (!ok) { flash(net::errText(d.value("err", std::string())), Hud::Flash::Bad); return; }
        if (rideKind != Ride::None || player.mode == PlayerMode::Sit) { mp.releaseSeat(); return; }
        int pid = -1;
        for (auto& [id, r] : mp.players) if (r.name == owner) pid = id;
        mp.ride = Multiplayer::CarRide{owner, pid, int(d.value("seat", 1)), true};
        dvec3 sp = player.pos, sf(std::sin(player.heading), 0, std::cos(player.heading));
        mp.rideSeat(sp, sf);
        player.setSkisOn(false);
        player.sitOn(sp, sf);
        rideKind = Ride::Passenger;
        flash("Riding with " + owner + " \xC2\xB7 " + prompts::K(input, Action::Interact) + " gets out", Hud::Flash::Good);
      });
    });
  };
  double mpKeptT = 0;
  std::vector<Traffic::Car> trafficBackup;
  mp.host.setAI = [&](bool on) {
    aiOn = on;
    if (!on) { trafficBackup = traffic.list; traffic.list.clear(); }
    else if (traffic.list.empty()) traffic.list = trafficBackup;
  };
  // (Phase 6) the multiplayer check (--mptest): the menus, a fresh name, a world, presence, purchases at the server,
  // chat, a dropped connection resumed, leaving (the single-player save back)
  bool mpShowCam = false;
  int mpShowN = -1;
  dvec3 mpShowEye{0}, mpShowAt{0};
  struct MpT { int step = 0, f = 0, rq = 0; bool asked = false; double t0 = 0; bool ok = true; std::string name; int64_t m0 = 0; int sent0 = 0; bool waiting = false; nlohmann::json prof; bool got = false; } mt;
  if (mptest) {
    mp.forgetAccount();   // (only this test server's entry)
    mt.name = "Native" + std::to_string(1000 + unsigned(plat->timeSeconds() * 977) % 9000);
    if (const char* e = std::getenv("SKI_LEGACY_MPTEST_NAME"); e && *e) mt.name = e;   // (admintest: Icey27)
    menus.mp.suggested = mt.name;
  }
  if (!started) menus.open(Menus::Screen::Main);
  // (Phase 7) the audio's transitions, the CPU time per system
  Ride prevRideKind = Ride::None;
  bool railAtStop = false;
  PerfStats perf;
  HitchRecorder hitch;
  const int atSlow = hitchTest ? 8 : 1;   // (the script's frame limits in real time)
  double hitchT0 = 0, hitchSwap = 0;
  bool audioOk = true, nightOk = true;
  int nightShot = -1, nightLamps = 0, nightSprays = 0, nightCars = 0, nightPlates = 0;
  auto perfMs = []() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  uint32_t frameDraws = 0, maxDraws = 0;
  uint64_t frameTris = 0, maxTris = 0;
  double sumDraws = 0, sumTris = 0;
  int statFrames = 0;
  // (Phase 7) the performance report (the autotest: after the skiing and at the end)
  auto perfReport = [&](const char* what) {
    SL_INFO("[perf] %s: CPU ms per frame by system over %d frames (mean / max)", what, perf.frames());
    double total = 0;
    for (const auto& sy : perf.systems()) total += sy.n ? sy.sum / sy.n : 0;
    for (const auto& sy : perf.systems())
      SL_INFO("[perf]   %-42s %7.2f / %7.2f ms  %4.1f%%", sy.name.c_str(), sy.n ? sy.sum / sy.n : 0.0, sy.max, total > 0 ? 100.0 * (sy.n ? sy.sum / sy.n : 0.0) / total : 0.0);
    SL_INFO("[perf]   %-42s %7.2f ms", "sum", total);
    SL_INFO("[perf] draw calls %.0f mean / %u max, triangles %.0fk mean / %.0fk max (shadow pass included), %d lights", statFrames ? sumDraws / statFrames : 0.0, maxDraws,
            statFrames ? sumTris / statFrames / 1000 : 0.0, double(maxTris) / 1000, renderer.lightsUsed());
    SL_INFO("[perf] GPU memory: textures %.0f MB, buffers %.0f MB (models' textures as loaded: %.0f MB); RSS %.0f MB, peak %.0f MB; footprint %.0f MB, peak %.0f MB",
            dev->textureBytes() / 1048576.0, dev->bufferBytes() / 1048576.0, assets.textureBytes() / 1048576.0, plat->memoryBytes() / 1048576.0, plat->peakMemoryBytes() / 1048576.0,
            plat->footprintBytes() / 1048576.0, plat->footprintBytes(true) / 1048576.0);
    Resort::StreamStats st = resort.streamStats();
    SL_INFO("[perf] streamed mesh chunks: %zu of %zu resident (%.0f MB on the GPU; all of them packed %.0f MB, %.0f MB raw), %d uploads, %d releases",
            st.loaded, st.chunks, st.gpuBytes / 1048576.0, st.packedBytes / 1048576.0, st.rawBytes / 1048576.0, st.uploads, st.releases);
    perf.reset(); sumDraws = sumTris = 0; statFrames = 0; maxDraws = 0; maxTris = 0;
  };
  std::string outfitKey;
  double shakeAmt = 0, fxFlash = 0, fxHit = 0, fxStreaks = 0, own0 = -1;
  bool dynDue = false;   // (a new resolution waits until no old picture is held: a scene change showed the new place too early)

  // (leaving: the worker jobs still queued or running (terrain nodes, tree cells) read the world, the transport's
  // railway lines, the forest cuts ... which are declared after the terrain and so destroyed before its destructor
  // waits for them: exit code 139 now and then. This guard is destroyed first and drains the pool)
  struct JobDrain { JobSystem& j; ~JobDrain() { while (j.pending() > 0) std::this_thread::yield(); } } jobDrain{jobs};
  // (debug: SKI_LEGACY_DEBUG=qrestart: 4 s after the menu is up the preset changes to High once, as from SETTINGS: the
  // game must come back on its own in the new preset)
  const bool qRestartTest = !opt.autotest && std::getenv("SKI_LEGACY_DEBUG") && std::strstr(std::getenv("SKI_LEGACY_DEBUG"), "qrestart") && !std::getenv("SKI_LEGACY_QRESTARTED");
  const double qRestartAt = plat->timeSeconds() + 4;
  SL_INFO("quality in use: %s", q.name.c_str());
  while (running) {
    if (qRestartTest && plat->timeSeconds() > qRestartAt && !qualityRestart) {
#if defined(_WIN32)
      _putenv_s("SKI_LEGACY_QRESTARTED", "1");
#else
      setenv("SKI_LEGACY_QRESTARTED", "1", 1);
#endif
      save.quality = "high"; applySetting("quality"); }
    pace.keepUp(*dev, wall);
    platform::Events ev;
    plat->pollEvents(ev);
    if (ev.quit) running = false;
    // the drawable's real size every frame (not only on a resize event: one that arrived while the world was loading,
    // e.g. the window going full screen, was taken by the loading screen's event pump and the 3D stayed at the old
    // size: a black border around a smaller picture)
    { int nw = 0, nh = 0; plat->drawableSize(nw, nh); if (ev.resized || nw != renderer.width() || nh != renderer.height()) { dw = nw; dh = nh; renderer.resize(dw, dh); } }
    if (ev.focusLost) { input.clear(); plat->setRelativeMouse(false); audio.setFocused(false, save.settingOn("muteUnfocused")); }
    if (ev.focusGained) audio.setFocused(true, save.settingOn("muteUnfocused"));
    if (ev.toggleFullscreen && !opt.autotest) { save.set("fullscreen", !plat->fullscreen()); applySetting("fullscreen"); }   // F11 / Cmd+F
    input.update(*plat, ev);
    double now = plat->timeSeconds();
    const double ptFrame = perfMs();
    static const double testStep = [] { const char* e = std::getenv("SKI_LEGACY_FINE"); return e ? std::clamp(std::atof(e), 0.001, 0.1) : 1.0 / 60.0; }();   // (the tests' frame, s)
    static int fxOwed = 0, fxFrames = 1;   // (frames gone by since the last drawn one)
    static const bool uneven = off("uneven");   // (debug: frames as uneven as on a busy computer)
    static const double UNEVEN[10] = {1, 1, 2, 1, 3, 1, 1.5, 2, 1, 2.5};
    double frameDt = opt.autotest && !(hitchTest && at != AT::Menu) ? (at == AT::Ski ? testStep * (uneven ? UNEVEN[frame % 10] : 1) : at == AT::Race ? 0.05 : at == AT::Heli ? 1.0 / 30.0 : 0.1) : steady.step(std::min(0.25, now - last));
    const double wallFrame = now - last;   // (what it really took)
    last = now;
    UiNav nav = navBuilder.build(ev, *plat, input, now);
    if ((opt.autotest && !atRealKeys) || mptest) { float wheel = nav.wheel; nav = UiNav{}; nav.mouse = vec2(-1); nav.wheel = wheel; }   // (the wheel stays real: pushWheel)
    // (Phase 6) the network: events, presence out, the other players, the shared clock, the money guard
    mp.interiorOffset = rooms.inside() ? rooms.toWorld(0, 0, 0) : dvec3(0);
    mp.update(std::min(0.25, frameDt), paused);
    // (here, not with the drawing: a window that is minimised draws nothing, but the rails the others bend must be bent when it is back)
    if (mp.active()) {
      if (const auto h = mpRails.step(mp, drive, [&](const std::string& n) { return transport.car(n); }, simTime); h.on && !paused)
        audio.impact("rail", float(std::clamp(0.25 + h.deep, 0.0, 1.0)), &h.at);
    } else mpRails.clear();
    if (mp.active()) {
      // (main.js mpQueueWatch) queued and walked off (150 m from where you joined) or into a vehicle / a building: out
      // of the queue, so you never stay stuck in it
      if (mp.raceQueued.empty()) mpQueueAt = dvec2(0);
      else if (mpQueueAt != dvec2(0) && (std::hypot(player.pos.x - mpQueueAt.x, player.pos.z - mpQueueAt.y) > 150 || rideKind != Ride::None || rooms.inside())) {
        mp.raceLeave(); mpQueueAt = dvec2(0);
        flash("Left the race queue (you went away from the start)", Hud::Flash::Bad);
      }
      // (session.js raceProgress) how far you are, a couple of times a second, for everyone's live board
      static double progT = 0;
      progT -= frameDt;
      if (races.mpRace() && mpRaceRid >= 0 && progT <= 0 && !races.finished()) {
        progT = 0.5;
        mp.net.send("raceProgress", {{"rid", mpRaceRid}, {"gate", races.gatesPassed()}, {"s", std::round(races.progressS() * 10) / 10}});
      }
    }
    // (main.js: presentation.update(rawDt), dt = rawDt * presentation.timeScale: the world slows, the UI, the transitions
    // and a race's cinematics keep real time)
    const double realDt = frameDt;
    {
      Presentation::Air air;
      air.has = started; air.air = player.air; air.ski = player.mode == PlayerMode::Ski; air.frozen = races.frozen();
      air.airTime = player.airTime; air.airEnd = player.airEnd();
      pres.cinematic = !races.cineStage().empty();
      const bool was = pres.slowing();
      frameDt *= pres.update(std::min(0.05, realDt), air, paused, mp.active());
      if (pres.slowing() && !was) SL_INFO("[slowmo] %s: the world slows (air %.2f s of %.2f s predicted)", pres.reason.c_str(), player.airTime, player.airEnd());
      else if (was && !pres.slowing()) SL_INFO("[slowmo] back to full speed");
      races.timeScale = pres.timeScale;
    }
    if (opt.autotest && at == AT::Ski && off("slowtest")) {
      // (debug: SKI_LEGACY_DEBUG=slowtest,slowmo --autotest: a 14 m drop on skis = a big air: the slow motion's trigger,
      // depth, length and cooldown against presentation/index.js, then a photo finish's { 0.3, 0.12, 1.0, 0.45 })
      static int stage = 0;
      static double realT = 0, minScale = 1, expect = 0, wait = 0;
      static bool ok = true;
      auto check = [&](bool c, const char* what) { SL_INFO("[slowtest] %s -> %s", what, c ? "ok" : "FAILED"); ok = ok && c; };
      if (stage == 0 && phaseFrame == 150) { player.pos.y += 14; stage = 1; SL_INFO("[slowtest] lifted 14 m at %.1f km/h", player.speed() * 3.6); }
      else if (stage == 1 && pres.slowing()) {
        stage = 2; realT = 0; minScale = 1;
        const double left = std::max(0.0, player.airEnd() - player.airTime);
        expect = 0.18 + std::min(1.3, std::max(0.6, left * 1.6)) + 0.4;
        SL_INFO("[slowtest] big air: %.2f s into a flight predicted %.2f s -> slow for %.2f s", player.airTime, player.airEnd(), expect);
        check(pres.reason == "air" && player.airTime > 0.3 && player.airEnd() >= 1.2, "a flight predicted >= 1.2 s slows the world 0.3 s in");
      } else if (stage == 1 && phaseFrame > 400) { check(false, "no big air seen"); stage = 9; }
      if (stage == 2 || stage == 5) {
        if (pres.slowing()) { realT += std::min(0.05, realDt); minScale = std::min(minScale, pres.timeScale); }
        else {
          SL_INFO("[slowtest] %s: %.2f s of real time, the world down to x%.3f", stage == 2 ? "big air" : "photo finish", realT, minScale);
          if (stage == 2) check(std::fabs(realT - expect) < 0.04 && std::fabs(minScale - 0.35) < 0.005, "eased to x0.35 and back over easeIn 0.18 + hold + easeOut 0.4");
          else check(std::fabs(realT - 1.57) < 0.04 && std::fabs(minScale - 0.3) < 0.005, "a photo finish: x0.3 over 0.12 + 1.0 + 0.45 s");
          stage++; wait = 0;
        }
      } else if (stage == 3) {
        wait += std::min(0.05, realDt);
        if (wait >= 1.0) { check(!pres.slowMo(0.3, 0.12, 1.0, 0.45, "photo"), "none during the 1.6 s cooldown"); stage = 4; }
      } else if (stage == 4) {
        wait += std::min(0.05, realDt);
        if (wait >= 1.7) { check(pres.slowMo(0.3, 0.12, 1.0, 0.45, "photo"), "a photo finish's slow motion after the cooldown"); stage = 5; realT = 0; minScale = 1; }
      } else if (stage == 6 || stage == 9) { SL_INFO("[slowtest] %s", ok ? "PASS" : "FAIL"); stage = 10; running = false; }
    }
    pc.online = mp.active(); pc.mpPid = mp.pid;
    sleds.others(mp.active() ? mpv.sleds(mp) : std::vector<SledSeen>{});
    if (mp.active()) {   // (net/heli.js frame: yours returned on the pad, shown to everyone; the pad empty while it is out)
      const bool onPad = heli.state == Heli::State::Parked && !heli.away();
      heli.padHidden = !mp.heliFrame(onPad, heli.state == Heli::State::Flying || heli.state == Heli::State::Boarding, heli.state == Heli::State::Parked && heli.away(),
                                      heli.flight.pos, heli.flight.yaw, std::hypot(player.pos.x - heli.home.x, player.pos.z - heli.home.z));
      {   // (net/sled.js) your snowmobile for the others: driving it, then where you left it
        dvec3 sp; double sy = 0;
        static dvec3 sledLast(0); static double sledLastYaw = 0; static bool sledHad = false;
        const bool on = sleds.current(sp, sy);
        if (on) { sledLast = sp; sledLastYaw = sleds.yawOut(sy); sledHad = true; sleds.mineTaken = false; }
        else if (sleds.mineTaken) { sleds.mineTaken = false; if (sledHad) mp.sledGone(); sledHad = false; }
        mp.sledFrame(std::min(0.25, frameDt), on, sledHad, sledLast, sledLastYaw);
      }
    }
    if (mp.active() && started && !menus.isOpen() && !tmap.isOpen()) {
      auto pressedKey = [&](platform::Key k) { return std::find(ev.pressed.begin(), ev.pressed.end(), k) != ev.pressed.end(); };
      if (mpv.chatOpen) {   // the chat line: typed letters, Enter sends, Esc closes (the player stands still meanwhile)
        bool shift = plat->keyDown(platform::Key::ShiftLeft) || plat->keyDown(platform::Key::ShiftRight);
        bool text = plat->textInputActive();   // (the OS's text in the keyboard's layout; else letters from the keys)
        std::vector<platform::Key> keys = ev.pressed;
        keys.insert(keys.end(), ev.repeated.begin(), ev.repeated.end());
        for (platform::Key k : keys) {
          int ki = int(k);
          if (text) { if (k == platform::Key::Backspace) textBackspace(mpv.chatText); continue; }
          if (ki >= int(platform::Key::KeyA) && ki <= int(platform::Key::KeyZ)) mpv.chatText += char((shift ? 'A' : 'a') + ki - int(platform::Key::KeyA));
          else if (ki >= int(platform::Key::Digit0) && ki <= int(platform::Key::Digit9)) mpv.chatText += char('0' + ki - int(platform::Key::Digit0));
          else if (k == platform::Key::Space) mpv.chatText += ' ';
          else if (k == platform::Key::Backspace) textBackspace(mpv.chatText);
        }
        if (text) textAppend(mpv.chatText, ev.text, 120, false);
        if (mpv.chatText.size() > 120) mpv.chatText.resize(120);
        if (pressedKey(platform::Key::Enter)) { mp.sendChat(mpv.chatText); mpv.chatOpen = false; mpv.chatText.clear(); }
        else if (pressedKey(platform::Key::Escape)) { mpv.chatOpen = false; mpv.chatText.clear(); }
        input.clear(); input.holdOff();   // (the Esc that closed the chat: not also the pause menu next frame)
      } else if (pressedKey(platform::Key::Enter)) { mpv.chatOpen = true; input.clear(); }
      if (!mp.asks.empty() && !mpv.chatOpen) {   // the owner's answer: Y / N (controller: d-pad up / down)
        if (pressedKey(platform::Key::KeyY) || input.padPressed(12)) mp.answerPerm(mp.asks.front().rid, true);
        else if (pressedKey(platform::Key::KeyN) || input.padPressed(13)) mp.answerPerm(mp.asks.front().rid, false);
      }
    }

    // (Phase 4) the pause menu (Esc / Menu / +), the trail map (M / View / Minus); menus and dialogs take the input
    bool uiOpen = menus.isOpen() || tmap.isOpen() || tmap.travelOpen();
    if (started && !uiOpen && !paused) { admin.gameKeys(ev, !trans.active() && !races.active()); uiOpen = menus.isOpen(); }   // (Icey27: F10 / Ctrl+Shift+A, V)
    // any menu, dialog, shop / board / picker or the map: the pointer is free (whoever opened it, from wherever)
    if (uiOpen && !opt.autotest && plat->relativeMouse() && !admin.flying()) plat->setRelativeMouse(false);
    if (started && !uiOpen && wasUiOpen) { input.clear(); input.holdOff(); }   // (the key that closed it: not also in the game)
    if (started && !uiOpen) {
      // (in every state: on foot, skiing, driving, riding; build mode is left first, as a dialog or the map closes)
      if (input.takePressed(Action::Pause)) {
        if (chalets.building()) chalets.toggleBuild();
        else { menus.inGame = true; menus.open(Menus::Screen::Pause); plat->setRelativeMouse(false); uiOpen = true; }
      }
      else if (input.takePressed(Action::Map)) { tmap.open(player.pos); plat->setRelativeMouse(false); uiOpen = true; }
      else if (!opt.autotest && (ev.mousePressed & 1) && !plat->relativeMouse() && !chalets.wantsFreeMouse()) plat->setRelativeMouse(true);
    } else if (tmap.isOpen() && !opt.autotest) {
      bool mapKey = std::find(ev.pressed.begin(), ev.pressed.end(), input.kb[size_t(Action::Map)]) != ev.pressed.end() || input.padPressed(input.pad[size_t(Action::Map)]);
      if (mapKey) tmap.close();
    }
    if (uiOpen || !started) input.clear();
    wasUiOpen = uiOpen || !started;
    // text input on only while a text field has the focus (the multiplayer name, the chat)
    if (bool wantText = menus.textFieldFocused() || (mpv.chatOpen && mp.active()) || (carCfg.typing && menus.customOpen("carconfig")) || admin.typing(); wantText != textWanted) { textWanted = wantText; plat->setTextInput(wantText); }
    paused = started && menus.isOpen() && !menus.dialogOpen();

    // (Phase 4 autotest) the main menu -> PLAY -> SINGLEPLAYER -> CHOOSE YOUR SKIER -> START; pause -> SETTINGS -> a
    // value changed -> back; the ski shop: rent skis (money goes down); save, reload, compare
    if (opt.autotest && at == AT::Menu) {
      if (menuStep == 0 && off("skipmenu")) { menuStep = 7; if (save.skis.empty()) save.skis = "rental"; player.hasSkis = true; }   // (debug: straight into the world, for the fixed cameras; with the skis the shop step rents)
      int f = phaseFrame;
      auto expect = [&](bool ok, const char* what) { if (!ok) { menuOk = false; SL_WARN("[autotest] menu: %s (screen %d, focus '%s')", what, int(menus.screen()), menus.focusedLabel().c_str()); } };
      auto next = [&]() { menuStep++; phaseFrame = -1; input.releaseInjected(); };
      // (debug: SKI_LEGACY_DEBUG=trtest: the screen transitions at fixed moments -> <png>_tr_*.png, then quit)
      if (off("trtest")) {
        struct Shot { int kind; const char* label; double t; const char* name; };
        static const Shot shots[] = {{1, "WORLD RACING \xC2\xB7 Ice Canyon", 0.2, "tr_cover200"}, {1, "WORLD RACING \xC2\xB7 Ice Canyon", 0.45, "tr_cover450"},
                                     {1, "WORLD RACING \xC2\xB7 Ice Canyon", 0.9, "tr_card"}, {1, "Legacy World Downhill", 1.0, "tr_card_long"},
                                     {1, "RACE \xC2\xB7 Sunny Meadow", 1.37 + 0.35, "tr_reveal"}, {0, "", 0.2, "tr_fade200"}, {0, "", 0.5, "tr_fade500"}};
        const int n = int(sizeof shots / sizeof shots[0]), k = f / 3;
        if (f == 0) { started = false; menus.open(Menus::Screen::Main); }
        if (k >= n) running = false;
        else if (f % 3 == 0) {
          const Shot& sh = shots[k];
          trans.seek(1e9); trans.update(0);   // (ends the one before)
          if (sh.kind) trans.teleport(sh.label); else trans.fade();
          trans.seek(sh.t);
          if (!opt.png.empty()) pendingPng = pngVariant(opt.png, sh.name);
        }
      } else
      switch (menuStep) {
        case 0:
          if (f == 0) { started = false; menus.open(Menus::Screen::Main); }
          if (f == 8) expect(menus.screen() == Menus::Screen::Main && menus.focusedLabel() == "PLAY", "main menu with PLAY focused");
          if (f == 56 && !opt.png.empty()) pendingPng = pngVariant(opt.png, "menu");   // (the signs hang still)
          if (f == 58) nav.confirm = true;
          if (f == 60) { expect(menus.screen() == Menus::Screen::PlayMode, "PLAY -> the play mode screen"); next(); }
          break;
        case 1:
          if (f == 50 && !opt.png.empty()) pendingPng = pngVariant(opt.png, "playmode");
          if (f == 52) nav.confirm = true;   // SINGLEPLAYER
          if (f == 54) { expect(menus.screen() == Menus::Screen::Showcase, "SINGLEPLAYER -> CHOOSE YOUR SKIER (first time)"); next(); }
          break;
        case 2:
          if (f == 3) nav.left = true;      // MAN
          if (f == 5) { expect(save.character == "skier_red", "left picks MAN"); nav.right = true; }   // WOMAN
          if (f == 9 && !opt.png.empty()) pendingPng = pngVariant(opt.png, "showcase");
          if (f == 10) { expect(save.character == "skier_blue" && menus.focusedLabel() == "START", "right picks WOMAN, START focused"); nav.confirm = true; }
          if (f == 12) {
            expect(started && !menus.isOpen() && save.characterChosen, "START -> in the game");
            SL_INFO("[autotest] menu: main menu -> PLAY -> SINGLEPLAYER -> CHOOSE YOUR SKIER (MAN, WOMAN) -> START: %s", menuOk ? "ok" : "FAILED");
            next();
          }
          break;
        case 3:
          input.inject(Action::Pause, f == 2);
          if (f == 4) { expect(menus.screen() == Menus::Screen::Pause && paused, "Esc / Menu -> the pause menu"); if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "pause"); }
          if (f == 5 || f == 6 || f == 7) nav.down = true;   // RESUME -> CONTROLS -> STATS -> SETTINGS
          if (f == 9) { expect(menus.focusedLabel() == "SETTINGS", "SETTINGS focused"); nav.confirm = true; }
          if (f == 11) { expect(menus.screen() == Menus::Screen::Settings, "SETTINGS opens"); next(); }
          break;
        case 4: {
          static double before = 0;
          if (f == 3) { menus.focusLabel("hudScale"); before = save.setting("hudScale", 1); }
          if (f == 4) nav.right = true;
          if (f == 6) {
            double after = save.setting("hudScale", 1);
            settingOk = std::fabs(after - (before + 0.05)) < 1e-6;
            SL_INFO("[autotest] settings: HUD size %.0f%% -> %.0f%% (right on the focused row) -> %s", before * 100, after * 100, settingOk ? "ok" : "FAILED");
            if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "settings");
          }
          // the list scrolls with the wheel / trackpad (a real SDL wheel event) and stays there (the focus does not pull it back)
          static float scrolled = 0;
          // (the booklet's pages start at their top: down first, then up again; a page that fits has nothing to scroll)
          static float top = 0;
          if (f == 7) { top = menus.scrollTarget(); if (!plat->pushWheel(-3)) SL_INFO("[autotest] settings: no wheel events here"); }
          if (f == 10) { scrolled = menus.scrollTarget(); plat->pushWheel(3); }
          if (f == 13) {
            const float room = menus.scrollRoom(), up = menus.scrollTarget();
            bool wheelOk = room < 2 ? scrolled == top : scrolled > top + 1 && up < scrolled - 1;
            SL_INFO("[autotest] settings: the wheel scrolls the page %.0f -> %.0f -> %.0f of %.0f px -> %s", top, scrolled, up, room, wheelOk ? "ok" : "FAILED");
            expect(wheelOk, "the wheel scrolls the settings list");
          }
          if (f == 15) nav.cancel = true;     // back to the pause menu
          if (f == 17) { expect(menus.screen() == Menus::Screen::Pause, "back -> the pause menu"); nav.cancel = true; }   // resume
          if (f == 19) { expect(!menus.isOpen() && !paused, "back again -> resumed"); next(); }
          break;
        }
        case 5: {
          // the real path: Esc as SDL key events (SDL_PushEvent -> pollEvents -> Input / UiNav, the menus reading the
          // real events), held and tapped inside one frame, with text input off and on; then the controller's Menu /
          // + on a virtual SDL controller. (Before the fix the pause menu opened and the same Esc resumed it.)
          static bool padOk = false;
          atRealKeys = true;
          auto key = [&](bool down) { if (!plat->pushKey(platform::Key::Escape, down)) expect(false, "Esc pushed through SDL"); };
          auto isPause = [&]() { return menus.screen() == Menus::Screen::Pause && paused; };
          if (f == 1) { plat->setTextInput(false); key(true); }
          if (f == 2) key(false);
          if (f == 4) expect(isPause() && !plat->textInputActive(), "Esc (SDL key event, text input off) -> the pause menu, still open");
          if (f == 5) { key(true); key(false); }   // a tap between two frames
          if (f == 7) expect(!menus.isOpen() && !paused, "Esc tap (text input off) -> resumed");
          if (f == 8) { plat->setTextInput(true); key(true); key(false); }
          if (f == 10) expect(isPause() && plat->textInputActive(), "Esc tap (text input on) -> the pause menu, still open");
          if (f == 11) key(true);
          if (f == 12) key(false);
          if (f == 14) { expect(!menus.isOpen() && !paused, "Esc (text input on) -> resumed"); plat->setTextInput(false); }
          if (f == 15) { padOk = plat->testPad(true); if (!padOk) SL_INFO("[autotest] menu: no virtual controller here (the Menu button not checked)"); }
          if (padOk) {
            if (f == 18) plat->testPadButton(9, true);
            if (f == 19) plat->testPadButton(9, false);
            // (the controller counts as the active device once seen: a real mouse moving over the test window meanwhile
            // would hand the device back to the keyboard)
            static bool padSeen = false;
            if (f >= 18 && f <= 21) padSeen = padSeen || input.usingGamepad();
            if (f == 21) expect(isPause() && padSeen, "Menu / + (virtual controller) -> the pause menu, still open");
            if (f == 22) plat->testPadButton(9, true);
            if (f == 23) plat->testPadButton(9, false);
            if (f == 25) expect(!menus.isOpen() && !paused, "Menu / + again -> resumed");
            if (f == 26) plat->testPad(false);
          }
          if (f == 28) { key(true); key(false); }   // (and the keyboard is the active device again)
          if (f == 30) expect(isPause() && !input.usingGamepad(), "Esc after the controller -> the pause menu");
          if (f == 31) { key(true); key(false); }
          if (f == 33) {
            expect(!menus.isOpen() && !paused && !plat->textInputActive(), "Esc -> resumed, text input off");
            SL_INFO("[autotest] menu: Esc as SDL key events (held, tapped; text input off / on)%s -> the pause menu opens and closes: %s",
                    padOk ? ", Menu / + on a virtual controller" : "", menuOk ? "ok" : "FAILED");
            atRealKeys = false;
            next();
          }
          break;
        }
        case 6:
          if (f == 1) { player.setSkisOn(false); player.teleport(-32.6, -16.4, std::atan2(-8.5, -2.0)); }
          input.inject(Action::Interact, f == 3 || f == 12 || f == 22 || f == 76);   // (the door: once the view is back from the clerk, 0.65 s)
          if (!playData.shop.ok) {   // (no exported room: the card, as before)
            if (f == 6) { expect(menus.dialogOpen(), "E at the ski shop opens it"); money0 = save.money; if (!menus.focusLabel("Village Carver")) expect(false, "the rental skis in the shop"); }
            if (f == 7) nav.confirm = true;
            if (f == 9) { buyOk = save.money == money0 - kSkis[0].price && save.skis == "rental" && save.ownsSki("rental"); if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "shop"); }
            if (f == 10) nav.cancel = true;
            if (f == 12) { expect(!menus.isOpen(), "the shop closes"); next(); }
            break;
          }
          // the walk-in shop: E at the door -> inside; in front of the Village Carver on the ski wall, looking at it: E rents
          // it; the clerk: E opens the shop's card; the door: E -> back outside
          if (f == 6) {
            expect(rooms.room() == Interiors::Room::Shop, "E at the ski shop's door -> inside the shop");
            money0 = save.money;
            if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "shop_in");
          }
          if (f == 8 || f == 18 || f == 30) {
            dvec3 st; double yw = 0;
            const char* kind = f == 8 ? "ski" : f == 18 ? "clerk" : "door";
            if (rooms.aimSpot(kind, f == 8 ? "rental" : "", st, yw)) { player.teleport(st.x, st.z, yw); player.pos.y = rooms.toWorld(0, 0, 0).y; }
            else expect(false, "the shop's ski wall / clerk / door");
          }
          if (f == 11) { expect(prompt.find("Village Carver") != std::string::npos, "looking at the Village Carver: its prompt"); SL_INFO("[autotest] shop: inside, looking at the ski wall: '%s'", prompt.c_str()); if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "shop"); }
          if (f == 15) {
            buyOk = save.money == money0 - kSkis[0].price && save.skis == "rental" && save.ownsSki("rental");
            SL_INFO("[autotest] shop: rented the %s: $%lld -> $%lld, skis '%s' -> %s", kSkis[0].name, (long long)money0, (long long)save.money, save.skis.c_str(), buyOk ? "ok" : "FAILED");
          }
          if (f == 21) { expect(prompt == "Talk to the shop clerk", "looking at the clerk: the prompt"); if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "shop_clerk"); }
          if (f == 25) expect(menus.customOpen("talk") && shopRoom.viewing(), "E at the clerk: the conversation (the portrait view, the card)");
          if (f == 26) nav.cancel = true;
          if (f == 75) expect(prompt == "Leave the shop", "looking at the door: the prompt");
          if (f == 80) { expect(!rooms.inside() && std::hypot(player.pos.x + 31.5, player.pos.z + 16.0) < 6, "E at the door -> back outside the shop"); next(); }
          break;
        case 7: {
          // save, read it back into a second save and into the game's own, compare
          bool w = save.write(*plat);
          Save s2(save.fileName());
          bool l = s2.load(*plat);
          int64_t m = save.money;
          double hs = save.setting("hudScale", 1);
          bool l2 = save.load(*plat);
          saveOk = w && l && l2 && s2.money == m && save.money == m && s2.skis == "rental" && std::fabs(s2.setting("hudScale", 1) - hs) < 1e-9 && s2.characterChosen;
          SL_INFO("[autotest] save: wrote %s, reloaded: money $%lld (expected $%lld), skis '%s', HUD size %.2f, character %s -> %s", save.fileName().c_str(),
                  (long long)s2.money, (long long)m, s2.skis.c_str(), s2.setting("hudScale", 1), s2.character.c_str(), saveOk ? "ok" : "FAILED");
          applySetting("");
          // on to the run
          player.teleport(spawnPos.x, spawnPos.z, spawnHeading);
          player.setSkisOn(true);
          startPos = player.pos;
          skiDistStart = player.distance;
          maxSpeed = 0;
          input.releaseInjected();
          at = AT::Ski; phaseFrame = -1; skiFrame0 = frame + 1;
          if (off("fpview")) player.view = Player::View::First;   // (debug: the run skied in first person: the hands on the poles)
          break;
        }
        default: break;
      }
    }
    // (Phase 6) --mptest: the main menu -> PLAY -> MULTIPLAYER -> REGISTER (a fresh name) -> JOIN A WORLD; presence for
    // a few seconds (the other players seen with --mp-peers); rental skis bought at the ski shop and a day pass at the
    // ticket seller (the money checked against the server's profile); chat; a dropped connection resumed; LEAVE
    // MULTIPLAYER (the single-player save back)
    if (mptest) {
      double el = now - mt.t0;
      mt.f++;
      auto next = [&]() { mt.step++; mt.t0 = now; mt.f = 0; mt.waiting = false; mt.asked = false; mt.got = false; mt.rq++; input.releaseInjected(); };
      auto fail = [&](const std::string& what) { mt.ok = false; SL_WARN("[mptest] FAILED: %s (screen %d, focus '%s', status '%s')", what.c_str(), int(menus.screen()), menus.focusedLabel().c_str(), mp.statusLine().c_str()); };
      // the server's own copy of the profile (one request at a time: a late answer of an earlier one is ignored)
      auto profile = [&]() {
        if (mt.asked) return;
        mt.asked = true; mt.got = false;
        int id = ++mt.rq;
        mp.net.request("profile", nlohmann::json::object(), [&, id](const net::NetResult& r) {
          if (id != mt.rq) return;
          mt.prof = r.ok ? r.d.value("profile", nlohmann::json::object()) : nlohmann::json();
          mt.got = true; mt.asked = false;
        });
      };
      switch (mt.step) {
        case 0: if (mt.t0 == 0) mt.t0 = now; if (el > 1.0) { started = false; menus.open(Menus::Screen::Main); next(); } break;
        case 1: if (el > 0.5 && menus.focusLabel("PLAY")) { nav.confirm = true; next(); } break;
        case 2: if (el > 0.5) { if (menus.screen() != Menus::Screen::PlayMode) fail("PLAY -> the play mode screen"); else if (menus.focusLabel("MULTIPLAYER")) { nav.confirm = true; next(); } } break;
        case 3:
          if (el > 0.5 && !mt.waiting) {
            if (menus.screen() != Menus::Screen::Multiplayer) { fail("MULTIPLAYER -> its screen"); next(); break; }
            SL_INFO("[mptest] MULTIPLAYER screen: server %s, %s", mp.url.c_str(), menus.mp.health().c_str());
            if (menus.focusLabel("REGISTER")) { nav.confirm = true; mt.waiting = true; }
          }
          if (mt.waiting && mp.account()) { SL_INFO("[mptest] registered '%s' (token stored for %s)", mp.account()->name.c_str(), mp.url.c_str()); next(); }
          if (el > 15) { fail("register"); next(); }
          break;
        case 4:
          if (!mt.waiting && el > 0.5) { if (menus.focusLabel("JOIN A WORLD")) { nav.confirm = true; mt.waiting = true; } }
          if (mp.active() && started) {
            SL_INFO("[mptest] joined world %d as %s (pid %d): %zu other player(s), money $%lld (server), clock %.2f h, weather %s", mp.worldId, mp.name.c_str(), mp.pid, mp.players.size(),
                    (long long)save.money, mp.hourNow().value_or(-1), mp.weather().c_str());
            if (save.money != 500) fail("a new profile's money is $500");
            mt.sent0 = mp.presenceSent;
            player.setSkisOn(false); player.teleport(6, 30, PI);
            next();
          }
          if (el > 20) { fail("join"); next(); }
          break;
        case 5:   // presence: walking about for a few seconds
          if (off("mplive")) {   // (debug: the remote control of game/mp_live.h; "quit" goes on to LEAVE MULTIPLAYER)
            mt.t0 = now;
            if (mpLive.path.empty()) { mpLive.path = std::getenv("SKI_LEGACY_MPCTL") ? std::getenv("SKI_LEGACY_MPCTL") : "mpctl.txt"; SL_INFO("[mplive] in world %d as %s: commands from %s", mp.worldId, mp.name.c_str(), mpLive.path.c_str()); }
            {   // (the fleet as placed here every 5 s of the server's clock: compared across the clients)
              static long busQ = -1;
              const double T = mp.net.serverNow();
              if (long(T / 5000) != busQ) { busQ = long(T / 5000); SL_INFO("[buslog] %ld %.0f%s", busQ * 5000, T, buses.debugFleet().c_str()); }
            }
            if (const Course* rc = mpLive.raceDrive && races.active() ? races.courseById(races.courseId()) : nullptr) {
              const bool go = !races.finished() && !races.frozen();
              const CourseLine::Proj pr = rc->line.project(player.pos.x, player.pos.z, races.progress() + rc->start.s, 120);
              const dvec3 to = rc->line.point(std::min(rc->line.length(), pr.s + 26), 0);
              const double err = wrapPi(std::atan2(to.x - player.pos.x, to.z - player.pos.z) - player.heading), sp = player.speed();
              input.inject(Action::Forward, go && sp < 19);
              input.inject(Action::Back, go && (sp > 25 || (std::fabs(err) > 0.7 && sp > 12)));
              input.injectMove(go ? -float(clamp(err * 2.4, -1, 1)) : 0.f, go && sp < 19 ? 1.f : 0.f);
            }
            for (const auto& c : mpLive.poll(frameDt)) {
              auto num = [&](size_t i, double d = 0) { return c.size() > i ? std::atof(c[i].c_str()) : d; };
              auto word = [&](size_t i) { return c.size() > i && c[i] != "-" ? c[i] : std::string(); };
              const std::string& op = c[0];
              if (op == "tp") { player.setSkisOn(num(4) != 0); player.teleport(num(1), num(2), num(3)); }
              else if (op == "buychalet") chalets.buy(int(num(1)));   // (the chalet of that index, at the server as at its door)
              else if (op == "skis") { save.skis = word(1); if (!save.skis.empty() && !save.ownsSki(save.skis)) save.owned.push_back(save.skis); }
              else if (op == "skison") { player.hasSkis = !save.skis.empty(); player.setSkisOn(num(1) != 0 && player.hasSkis); }
              else if (op == "outfit") {
                static const char* SL4[4] = {"jacket", "trousers", "helmet", "lens"};
                nlohmann::json eq = nlohmann::json::object();
                for (size_t i = 0; i < 4; i++) {
                  const std::string id = word(i + 1);
                  if (id.empty()) continue;
                  eq[SL4[i]] = id;
                  const OutfitKit* kit = outfitKitOfPiece(id);
                  if (!save.ownsOutfit(id)) save.outfits.owned.push_back(kit ? std::string(kit->id) : id);
                }
                save.outfits.equipped[save.character] = eq;
              }
              else if (op == "cam") { mpShowCam = c.size() > 6; if (mpShowCam) { mpShowEye = dvec3(num(1), world.groundHeight(num(1), num(3)) + num(2), num(3)); mpShowAt = dvec3(num(4), world.groundHeight(num(4), num(6)) + num(5), num(6)); } }
              else if (op == "camabs") { mpShowCam = true; mpShowEye = dvec3(num(1), num(2), num(3)); mpShowAt = dvec3(num(4), num(5), num(6)); }
              else if (op == "key") { static const std::pair<const char*, Action> KEYS[] = {{"forward", Action::Forward}, {"back", Action::Back}, {"left", Action::Left}, {"right", Action::Right}, {"jump", Action::Jump}, {"interact", Action::Interact}, {"sprint", Action::Sprint}, {"view", Action::View}, {"skis", Action::Skis}, {"horn", Action::Horn}, {"duty", Action::Duty}};
                for (auto& [n, a] : KEYS) if (word(1) == n) input.inject(a, num(2) != 0); }
              else if (op == "png" && !opt.png.empty()) pendingPng = pngVariant(opt.png, word(1).c_str());
              else if (op == "racedrive") { mpLive.raceDrive = num(1) != 0; if (!mpLive.raceDrive) input.releaseInjected(); }
              else if (op == "render") mpLive.renderFrames = int(num(1, 60));
              else if (op == "seatyaw") { seatYaw = num(1); seatPitch = num(2, -0.05); }
              else if (op == "speed") { const double v = num(1) / 3.6; player.vel = dvec3(std::sin(player.heading) * v, player.vel.y, std::cos(player.heading) * v); }   // ("speed <km/h>": straight ahead)
              else if (op == "log") {
                SL_INFO("[mplive] me at (%.2f, %.2f, %.2f) yaw %.2f interior '%s' ride %d; clock %.3f h, server now %.0f", player.pos.x, player.pos.y, player.pos.z, player.heading, mp.interior().c_str(), int(rideKind), mp.hourNow().value_or(-1), mp.net.serverNow());
                for (auto& [id, r] : mp.players) SL_INFO("[mplive] %s (pid %d) at (%.2f, %.2f, %.2f) yaw %.2f st %d flags 0x%x veh '%s' interior '%s' look %s -> %s", r.name.c_str(), id, r.sm.x, r.sm.y, r.sm.z, r.smYaw, r.st, r.flags, r.veh.c_str(), r.interior.c_str(), r.look.dump().c_str(), mpv.describe(id).c_str());
                if (mpLiveLog) mpLiveLog();
                SL_INFO("[mplive] strikes %d, mode %d, rescue helicopter %s", strikes, int(player.mode), heli.rescuing() ? "yes" : "no");
              }
              else if (op == "ride") askRide(word(1));   // ("ride <owner>": ask for a ride in their car)
              else if (op == "allow") { SL_INFO("[mplive] %zu ask for a ride", mp.asks.size()); if (!mp.asks.empty()) mp.answerPerm(mp.asks.front().rid, true); }   // (yes to the first who asks)
              else if (op == "car" && c.size() > 4 && rideKind == Ride::None) {   // ("car <model> <x> <z> <yaw>": at the wheel of a car standing there)
                const int k = drive.debugCar(word(1));
                if (k >= 0) {
                  Drive::Parked& e = drive.parked[size_t(k)];
                  e.x = num(2); e.z = num(3); e.y = world.meshHeight(e.x, e.z) + 0.05; e.yaw = num(4);
                  if (drive.enter(k)) { rideKind = Ride::Car; player.setSkisOn(false); dvec3 sp, sf; drive.seat(sp, sf); player.sitOn(sp, sf); }
                }
                SL_INFO("[mplive] car %s: %d, driving %d", word(1).c_str(), k, int(drive.active()));
              }
              else if (op == "getout" && rideKind == Ride::Passenger) { mp.releaseSeat(); rideKind = Ride::None; player.standUp(player.pos.x + 2, player.pos.z, player.heading); }
              else if (op == "quit") { mpShowCam = false; mt.step = 10; next(); }
              else if (mpLiveCmd) mpLiveCmd(c);
            }
            break;
          }
          input.inject(Action::Forward, true);
          input.injectMove(std::sin(el * 0.8) * 0.6f, 1.f);
          if (el > opt.mpSeconds) {
            int sent = mp.presenceSent - mt.sent0;
            SL_INFO("[mptest] presence: %d rows sent in %.1f s (%.1f / s, %d frames), at (%.1f, %.1f, %.1f), rtt %.0f ms", sent, el, sent / el, mt.f, player.pos.x, player.pos.y, player.pos.z, mp.net.rtt());
            if (sent < 3) fail("presence rows");
            next();
          }
          break;
        case 6:   // the other players
          if (opt.mpPeers <= 0) { next(); break; }
          {
            int seen = 0;
            for (auto& [id, r] : mp.players) if (r.ok) seen++;
            if (seen >= opt.mpPeers && !mt.waiting) {
              for (auto& [id, r] : mp.players)
                SL_INFO("[mptest] remote player %s (pid %d): at (%.1f, %.1f, %.1f), state %d, flags 0x%x, look %s, %.0f m away, delay %.0f ms -> drawn", r.name.c_str(), id, r.sm.x, r.sm.y,
                        r.sm.z, r.st, r.flags, r.look.dump().c_str(), glm::length(r.sm - player.pos), r.dly);
              // stand a few metres from the first one, facing it (the screenshot shows the avatar and its name card)
              const RemotePlayer& r0 = mp.players.begin()->second;
              input.releaseInjected();
              player.teleport(r0.sm.x + 6, r0.sm.z + 6, std::atan2(-6.0, -6.0));
              mt.waiting = true; mt.t0 = now;
            } else if (mt.waiting && off("mpshow")) {
              // (debug: SKI_LEGACY_DEBUG=mpshow --mptest URL --mp-peers 1 --png out.png with native/tools/browser/mp_show_peer.mjs:
              // the peer walks without skis, with skis on its back, skis (carving, the tuck, a jump), wipes out and is
              // rescued (helicopter, winch, cabin, ambulance); the rig it is posed with is logged every second and
              // photographed every other one: out_mpshow_<s>.png)
              const RemotePlayer* rp = &mp.players.begin()->second;
              for (auto& [id, rr] : mp.players) if (rr.name.rfind("ShowPeer", 0) == 0) rp = &rr;   // (the one putting on the show)
              const RemotePlayer& r0 = *rp;
              if (!mpShowCam) { mpShowCam = true; player.teleport(4, 50, PI); mt.t0 = now; mpShowN = -1; mpShowEye = dvec3(4, world.groundHeight(4, 47) + 2.6, 47); }
              mpShowAt = dvec3(r0.sm.x * 0.5 + 2, mpShowEye.y - 1.2 + std::max(0.0, (r0.sm.y - (mpShowEye.y - 2.6)) * 0.5), r0.sm.z);
              const int sec = int(now - mt.t0);
              if (sec != mpShowN) {
                mpShowN = sec;
                SL_INFO("[mpshow] %2d s: %s at (%.1f, %.1f, %.1f) state %d flags 0x%x -> rig: %s; %d rig(s), %d rescue(s) drawn", sec, r0.name.c_str(), r0.sm.x, r0.sm.y, r0.sm.z, r0.st, r0.flags,
                        mpv.describe(r0.pid).c_str(), mpv.rigsDrawn, mpv.rescuesDrawn);
                if (sec % 2 == 1 && !opt.png.empty()) pendingPng = pngVariant(opt.png, ("mpshow_" + std::to_string(sec)).c_str());
              }
              // (your own show for the other clients: standing without skis, then from 62 s skis on and off down the plaza)
              if (sec >= 62 && sec < 78) { player.hasSkis = true; if (!player.skisOn) player.setSkisOn(true); input.inject(Action::Forward, true); }
              if (sec >= 78) { input.releaseInjected(); player.setSkisOn(false); player.hasSkis = !save.skis.empty(); mpShowCam = false; mt.step = 49; next(); }
            } else if (mt.waiting && el > 2.5) {
              if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "mp");
              mt.step = 49;   // (on to the car ride, when a peer has a car out)
              next();
            } else if (el > 40) { fail("the other player(s) never showed up (" + std::to_string(seen) + "/" + std::to_string(opt.mpPeers) + ")"); next(); }
          }
          break;
        case 50: {   // a ride in another player's car (carride.js): E "Ask <owner> for a ride", their yes, the seat, E out
          const RemotePlayer* owner = nullptr;
          for (auto& [id, r] : mp.players) if (r.vehs.contains("car") && r.vehs["car"].is_object() && r.vehs["car"].contains("at")) owner = &r;
          if (!owner) { if (el > 12) { SL_INFO("[mptest] car ride: no other player has a car out (skipped)"); mt.step = 6; next(); } break; }
          const nlohmann::json& at = owner->vehs["car"]["at"];
          double cx = at[0].get<double>(), cz = at[2].get<double>(), cyaw = at[3].get<double>();
          if (!mt.waiting) {
            mt.waiting = true; mt.t0 = now; mt.f = 1;
            player.teleport(cx + std::cos(cyaw) * 3.2, cz - std::sin(cyaw) * 3.2, cyaw - PI / 2);
            SL_INFO("[mptest] car ride: %s's %s parked at (%.1f, %.1f): walking up to it", owner->name.c_str(), owner->vehs["car"]["cfg"].value("id", std::string("?")).c_str(), cx, cz);
          }
          input.inject(Action::Interact, mt.f == 6 && rideKind == Ride::None);
          if (mt.f == 5) SL_INFO("[mptest] car ride: prompt '%s'", prompt.c_str());
          if (rideKind == Ride::Passenger && mt.prof.is_null()) {
            mt.prof = nlohmann::json::object(); mt.m0 = int64_t(now * 1000);
            SL_INFO("[mptest] car ride: seated in %s's car, seat %d (the server's registry: %s)", mp.ride.owner.c_str(), mp.ride.seat, mp.mySeat.c_str());
            if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "car");
          }
          if (!mt.prof.is_null() && now * 1000 - double(mt.m0) > 3000 && rideKind == Ride::Passenger) input.inject(Action::Interact, true);
          if (!mt.prof.is_null() && rideKind == Ride::None && player.mode != PlayerMode::Sit) {
            SL_INFO("[mptest] car ride: got out at (%.1f, %.1f), seat released -> ok", player.pos.x, player.pos.z);
            mt.prof = nlohmann::json(); input.releaseInjected();
            mt.step = 6; next();
          } else if (el > 30) { fail("the car ride"); mt.prof = nlohmann::json(); mt.step = 6; next(); }
          break;
        }
        case 7:   // rental skis at the ski shop: bought at the server
          if (mt.f == 1) { input.releaseInjected(); player.setSkisOn(false); player.teleport(-32.6, -16.4, std::atan2(-8.5, -2.0)); mt.m0 = save.money; }
          input.inject(Action::Interact, mt.f == 4);
          if (el > 1.0 && mt.f > 8 && !mt.waiting) {
            // (the walk-in shop: inside, the Village Carver on the ski wall, as E in front of it; without the room: the card)
            if (rooms.room() == Interiors::Room::Shop) { skiAction(kSkis[0].id); mt.waiting = true; }
            else if (shopRoom.busy()) { if (el > 6) { fail("E at the ski shop's door goes in"); next(); break; } }
            else if (!menus.dialogOpen()) { fail("E at the ski shop opens it"); next(); break; }
            else if (menus.focusLabel("Village Carver")) { nav.confirm = true; mt.waiting = true; }
          }
          if (mt.waiting && save.skis == "rental" && !mt.got && el < 20) profile();
          if (mt.got) {
            int64_t sm = mt.prof.value("money", int64_t(-1));
            bool own = false;
            for (auto& o : mt.prof.value("owned", nlohmann::json::array())) own = own || o == "rental";
            bool ok = sm == mt.m0 - kSkis[0].price && own && save.money == sm && mt.prof.value("skis", std::string()) == "rental";
            SL_INFO("[mptest] buy: %s at the ski shop: money $%lld -> $%lld here, the server's profile: money $%lld, owned %s, skis %s -> %s", kSkis[0].name, (long long)mt.m0,
                    (long long)save.money, (long long)sm, mt.prof.value("owned", nlohmann::json::array()).dump().c_str(), mt.prof.value("skis", std::string("-")).c_str(), ok ? "ok" : "FAILED");
            if (!ok) fail("the purchase at the server");
            menus.close();
            if (rooms.inside()) rooms.leave();
            mt.prof = nlohmann::json(); mt.got = false;
            next();
          }
          if (el > 20) { fail("the ski purchase never came back"); menus.close(); if (rooms.inside()) rooms.leave(); next(); }
          break;
        case 8: next(); break;   // (was a day pass at the ticket seller: the stall is gone, Dec 31)
        case 9:   // chat: relayed to the world (us too)
          if (mt.f == 1) { mp.sendChat("hello from the native client"); mt.waiting = true; }
          {
            bool back = false;
            for (auto& l : mp.chat) back = back || (l.from == mp.name && l.text == "hello from the native client");
            if (back) { SL_INFO("[mptest] chat: sent and relayed back (%zu line(s))", mp.chat.size()); next(); }
            else if (el > 10) { fail("chat"); next(); }
          }
          break;
        case 10:   // the connection drops: the server holds us, the reconnect resumes the same player
          if (off("admintest") && !adminTestDone) {   // (first the admin panel, in the world)
            if (admin.test(now, adminHooks, adminTestOk)) { adminTestDone = true; SL_INFO("[admintest] %s", adminTestOk ? "PASS" : "FAIL"); if (!adminTestOk) fail("the admin panel"); }
            mt.f = 0; mt.t0 = now;
            break;
          }
          if (mt.f == 1) { mt.sent0 = mp.pid; mp.net.simulateDrop(); mt.waiting = true; SL_INFO("[mptest] connection dropped (no close frame): reconnecting..."); }
          if (mt.waiting && el > 1 && mp.net.isOpen() && mp.resumed && mp.pid == mt.sent0) {
            SL_INFO("[mptest] reconnected after %.1f s: resumed, world %d, pid %d, %zu other player(s), status '%s'", el, mp.worldId, mp.pid, mp.players.size(), mp.statusLine().c_str());
            next();
          }
          if (el > 25) { fail("reconnect (resumed)"); next(); }
          break;
        case 11:   // LEAVE MULTIPLAYER from the pause menu
          input.inject(Action::Pause, mt.f == 4);
          if (el > 1.0 && mt.f > 8 && !mt.waiting) {
            if (menus.screen() != Menus::Screen::Pause) { fail("the pause menu"); next(); break; }
            if (menus.focusLabel("LEAVE MULTIPLAYER")) { nav.confirm = true; mt.waiting = true; }
          }
          if (mt.waiting && el > 2.5) {
            bool ok = !mp.active() && !started && menus.screen() == Menus::Screen::Main && save.money == 1234 && !mp.net.isOpen();
            SL_INFO("[mptest] left multiplayer: back at the main menu, the single-player save back (money $%lld, expected $1234) -> %s", (long long)save.money, ok ? "ok" : "FAILED");
            if (!ok) fail("leave");
            next();
          }
          break;
        default:
          SL_INFO("[mptest] %s", mt.ok ? "PASS" : "FAIL");
          running = false;
          break;
      }
      if (mt.step < 12 && now - mt.t0 > (mpShowCam ? 110 : 60)) { fail("step " + std::to_string(mt.step) + " stuck"); next(); }
    }
    if (uiTest && at == AT::Map) {
      nav = UiNav{};
      if (uiT.step == 4) { nav.mouse = vec2(float(renderer.width()) * 0.5f, float(renderer.height()) * 0.5f + 30 * ui.dpr()); nav.mouseMoved = true; }
      else nav.mouse = vec2(-1);
      if (uiT.step == 6 && (uiT.f == 3 || uiT.f == 5)) nav.down = true;
    } else
    if (opt.autotest && at == AT::Map) {
      if (phaseFrame == 1 && rideKind == Ride::None) { player.setSkisOn(false); player.teleport(4, 34, PI); }   // (back in the village: the map opens on you)
      input.inject(Action::Map, phaseFrame == 2);
      if (phaseFrame >= 6 && phaseFrame < 12) nav.zoomIn = 1;
      if (phaseFrame == 30) nav.cancel = true;
    }

    // (Phase 5 autotest) a race (start -> finish -> records), a job (taken at the village board, delivered: paid), a chalet
    // bought and a piece of furniture placed, a weather change
    if (opt.autotest && (at == AT::Race || at == AT::Job || at == AT::Chalet || at == AT::Weather)) {
      int f = phaseFrame;
      auto nextPhase = [&](AT a) { at = a; phaseFrame = -1; input.releaseInjected(); };
      if (at == AT::Race) {
        if (f == 0) {
          input.releaseInjected();
          t5.course = nullptr;
          for (const Course& c : playData.courses) if (!t5.course || c.length < t5.course->length) t5.course = &c;
          if (const char* rid = std::getenv("SKI_LEGACY_RACE")) if (const Course* rc = races.courseById(rid)) t5.course = rc;   // (debug: that course)
          if (save.skis.empty()) { save.skis = "rental"; player.hasSkis = true; }   // (debug: straight here, the ski shop skipped)
          if (t5.course) {
            save.earn(2000);
            t5.money0 = save.money;
            raceOk = races.start(*t5.course, 1, true, false, true);
            SL_INFO("[autotest] race: %s (%s, %.0f m, %d m drop, par %.1f s, entry $%d, %zu gates, %zu checkpoints) -> %s", t5.course->name.c_str(), t5.course->diff.c_str(),
                    t5.course->length, t5.course->drop, t5.course->par, t5.course->entry, t5.course->gates.size(), t5.course->checkpoints.size(), raceOk ? "started" : "FAILED");
          } else { raceOk = false; SL_WARN("[autotest] race: no course (play.json)"); }
        }
        if (t5.course && races.active() && !races.finished() && !races.frozen()) {
          const CourseLine& L = t5.course->line;
          CourseLine::Proj pr = L.project(player.pos.x, player.pos.z, races.progress() + t5.course->start.s, 120);
          dvec3 tgt = L.point(std::min(L.length(), pr.s + 26), 0);
          double err = wrapPi(std::atan2(tgt.x - player.pos.x, tgt.z - player.pos.z) - player.heading);
          float steer = float(clamp(err * 2.4, -1, 1));
          double sp = player.speed();
          input.inject(Action::Forward, sp < 19);
          input.inject(Action::Back, sp > 25 || (std::fabs(err) > 0.7 && sp > 12));
          input.injectMove(-steer, sp < 19 ? 1.f : 0.f);
          {   // (debug: SKI_LEGACY_RACEAT=<s>: from there; SKI_LEGACY_RACETRACE=<s0>,<s1>: every step between the two)
            static const char* from = std::getenv("SKI_LEGACY_RACEAT"); static const char* tr = std::getenv("SKI_LEGACY_RACETRACE");
            if (from && races.raceTime() > 0.4) { const double s0 = std::atof(from); from = nullptr; const dvec3 p0 = L.point(s0, 0); player.teleport(p0.x, p0.z, L.heading(s0), p0.y + 4); player.vel = dvec3(std::sin(L.heading(s0)), 0, std::cos(L.heading(s0))) * 9.0; }
            static double t0 = -1, t1 = -1;
            if (tr && t0 < 0) { t0 = std::atof(tr); const char* k = std::strchr(tr, ','); t1 = k ? std::atof(k + 1) : t0 + 50; }
            if (tr && pr.s > t0 && pr.s < t1)
              SL_INFO("[trace] t %.2f s %.1f lat %+.2f pos %.2f %.2f %.2f ground %.2f v %.2f %.2f %.2f heading %.2f err %+.2f steer %+.2f mode %d%s%s", races.raceTime(), pr.s, pr.lat, player.pos.x, player.pos.y, player.pos.z, world.height(player.pos.x, player.pos.z),
                      player.vel.x, player.vel.y, player.vel.z, player.heading, err, steer, int(player.mode), player.air ? " air" : "", player.parked ? " parked" : "");
          }
          static dvec3 stood{0};
          static double stoodAt = 0;
          if (glm::distance(stood, player.pos) > 2.0) { stood = player.pos; stoodAt = races.raceTime(); }
          if (races.raceTime() > 3 && races.raceTime() - stoodAt > 1.5) {   // (debug: what holds you up)
            stoodAt = races.raceTime();
            const dvec3& q = player.pos;
            dvec2 nw{0};
            double qx = q.x, qz = q.z;
            if (solids.push(qx, qz, q.y, 0.35, true, nw)) SL_INFO("[autotest]   a building's wall pushes you by (%.2f, %.2f)", qx - q.x, qz - q.z);
            SL_INFO("[autotest]   nearest wall point %.2f m; ground round you: %.2f %.2f %.2f %.2f, walk surface %.2f, falling %d", solids.dist(q.x, q.z, q.y), world.height(q.x + 1, q.z), world.height(q.x - 1, q.z), world.height(q.x, q.z + 1), world.height(q.x, q.z - 1),
                    world.floorOver ? world.floorOver(q.x, q.z, q.y + 0.5) : -1.0, int(player.mode));
            SL_INFO("[autotest] race: standing at (%.2f, %.2f, %.2f), s %.1f, ground %.2f, %s", q.x, q.y, q.z, pr.s, world.height(q.x, q.z), player.air ? "in the air" : "on the snow");
            if (const std::vector<int>* nr = scenery.collidersNear(q.x, q.z))
              for (int ci : *nr) {
                const Collider& c = scenery.colliders()[size_t(ci)];
                if (std::hypot(c.x - q.x, c.z - q.z) < (c.r >= 0 ? c.r : std::hypot(c.hw, c.hd)) + 1.5) SL_INFO("[autotest]   solid at (%.2f, %.2f): r %.2f, half %.2f x %.2f, turned %.2f, top %.1f", c.x, c.z, c.r, c.hw, c.hd, c.rot, c.top);
              }
            for (const Collider& c : scenery.dynamic) if (std::hypot(c.x - q.x, c.z - q.z) < 6) SL_INFO("[autotest]   moving solid at (%.2f, %.2f): half %.2f x %.2f, top %.1f", c.x, c.z, c.hw, c.hd, c.top);
            if (const Tree* tr = scenery.treeAt(q.x, q.z, 1.2, false)) SL_INFO("[autotest]   tree at (%.2f, %.2f), trunk %.2f", tr->x, tr->z, tr->trunk);
            if (const Rock* rk = scenery.rockAt(q.x, q.z, 1.2, 0.5)) SL_INFO("[autotest]   rock at (%.2f, %.2f), r %.2f", rk->x, rk->z, rk->r);
          }
          if (f % 100 == 0) SL_INFO("[autotest] race t=%6.2fs  %5.0f m down the course  %5.1f km/h  lat %5.1f", races.raceTime(), races.progress(), sp * 3.6, pr.lat);
        } else if (races.finished()) input.releaseInjected();
        if (off("raceshots") && races.active() && !opt.png.empty() && pendingPng.empty() && f % 40 == 20 && f < 1300) pendingPng = pngVariant(opt.png, ("race" + std::to_string(f / 40)).c_str());   // (debug: the race every 2 s)
        const bool raceTest = off("racetest");
        if (raceTest) {
          // (debug: SKI_LEGACY_DEBUG=racetest --autotest --png out.png: the finish played out as session.js does: the
          // podium, the results over it, WATCH REPLAY behind the stinger, every camera of the replay, the stinger, the
          // results again; out_rt_<stage>.png)
          static int stage = 0, shotN = 0;
          static double st = 0, shotT = 0;
          static std::string lastShot;
          static bool ok = true;
          const std::string cs = races.cineStage();
          const double t0 = st;
          static double wall = 0;
          const double wallNow = plat->timeSeconds(), wallDt = wall > 0 ? wallNow - wall : 0;
          wall = wallNow;
          st += stage == 2 || stage == 5 ? wallDt : frameDt;   // (the results screen animates on the wall clock)
          auto at2 = [&](double t) { return t0 < t && st >= t; };
          auto shot = [&](const std::string& n) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, ("rt_" + n).c_str()); SL_INFO("[racetest] %-16s stage '%s' %.2f s  camera (%.1f, %.1f, %.1f) fov %.1f", n.c_str(), cs.c_str(), races.cineAge(), cam.pos.x, cam.pos.y, cam.pos.z, cam.fovY); };
          auto expect = [&](bool c, const char* what) { SL_INFO("[racetest] %s -> %s", what, c ? "ok" : "FAILED"); ok = ok && c; };
          // (the intro first: presentation/intro.js, the flight down the course and the start-gate crane)
          static double introAge = -1, introSeen = 0;
          if (cs == "intro") {
            const double a0 = introAge, a1 = races.cineAge();
            if (a0 < 0) expect(races.frozen(), "the intro plays before the countdown, the field waiting in the gate");
            for (double q : {0.3, 1.2, 2.6, 4.2, 5.0, 6.0, 7.0, 8.1}) if (a0 < q && a1 >= q) { char nm[32]; std::snprintf(nm, sizeof nm, "intro_%dp%d", int(q), int(std::round(q * 10)) % 10); shot(nm); }
            introAge = a1; introSeen = a1;
          } else if (introAge >= 0) {
            introAge = -1;
            expect(std::fabs(introSeen - 8.4) < 0.11 && races.frozen() && races.raceTime() <= 0, "the intro runs 8.4 s (4.9 s flight + 3.5 s crane), then the countdown");
          }
          static int farMax = 0, fxMax = 0;
          farMax = std::max(farMax, races.botsFar); fxMax = std::max(fxMax, races.botsFx);
          static bool farShot = false;
          if (!farShot && races.botsFar >= 2 && races.raceTime() > 4 && pendingPng.empty()) { farShot = true; shot("far"); }
          // (SKI_LEGACY_RACEFALL=<seconds>: a fall with the setting "a fall: you're out"; then TRY AGAIN from the results, and
          // giving up puts the weather and the snow back)
          static const double fallAt = std::getenv("SKI_LEGACY_RACEFALL") ? std::atof(std::getenv("SKI_LEGACY_RACEFALL")) : 0;
          static int wx0 = -2, ag = 0;
          if (wx0 == -2) { wx0 = weather.current(); SL_INFO("[racetest] weather %d while the race is set up, grip %.2f", wx0, player.snowHold); }
          if (fallAt > 0) {
            if (ag == 0 && races.raceTime() > fallAt) { ag = 1; st = 0; SL_INFO("[racetest] a fall at %.2f s, place %d", races.raceTime(), races.place()); player.knockDown(1, dvec3(2, 2, 2), 1, false); }
            else if (ag == 1 && races.finished()) { ag = 2; expect(st < 3.5, "the fall ends the race"); st = 0; }
            else if (ag == 1 && st > 8) { expect(false, "the fall ends the race"); ag = 9; running = false; }
            else if (ag == 2 && races.resultsUp()) { ag = 3; expect(st < 4, "the results come by themselves"); st = 0; }
            else if (ag == 3 && at2(2.5)) shot("out");
            else if (ag == 3 && st > 3) { atRealKeys = true; plat->pushKey(platform::Key::KeyR, true); ag = 7; st = 0; }   // (the real key)
            else if (ag == 7 && st > 0.3) { plat->pushKey(platform::Key::KeyR, false); atRealKeys = false; ag = 4; st = 0; expect(races.active() && races.raceTime() <= 0 && races.progress() < 30, "TRY AGAIN: the same race from its start"); SL_INFO("[racetest] weather %d, grip %.2f", weather.current(), player.snowHold); }
            else if (ag == 4 && races.raceTime() > 2) { ag = 5; st = 0; expect(races.active() && !races.finished() && player.mode == PlayerMode::Ski, "it runs: you ski again"); shot("again"); }
            else if (ag == 5 && st > 1) { races.abort(); ag = 6; st = 0; }
            else if (ag == 6 && st > 0.5) { expect(!races.active() && player.snowHold == 1, "given up: normal snow again"); SL_INFO("[racetest] weather %d afterwards", weather.current()); SL_INFO("[racetest] %s", ok ? "PASS" : "FAIL"); if (!ok) raceOk = false; ag = 9; running = false; }
          }
          if (stage == 0 && cs == "podium") {
            stage = 1; st = 0; expect(!races.resultsUp() && introSeen > 0, "the podium comes before the results");
            SL_INFO("[racetest] the field: up to %d far stand-ins (beyond 150 m), up to %d racers leaving tracks and spray", farMax, fxMax);
            expect(fxMax >= 1 && fxMax <= 6, "the nearest racers (at most 6) leave ski tracks and spray");
          }
          else if (stage == 1) {
            if (at2(0.5)) shot("podium_0p5"); if (at2(2.5)) shot("podium_2p5"); if (at2(5.5)) shot("podium_5p5");
            if (races.resultsUp()) { expect(std::fabs(st - 6.2) < 0.15 && cs == "podium-hold", "the results come up over the podium after 6.2 s"); stage = 2; st = 0; }
          } else if (stage == 2) {
            if (at2(2.5)) shot("results");
            if (at2(3.0)) { expect(races.watchReplay(), "WATCH REPLAY on the results screen"); stage = 3; st = 0; }
          } else if (stage == 3) {
            if (at2(0.2)) shot("sting_in"); if (at2(0.4)) shot("sting_cover");
            if (cs == "replay") { expect(std::fabs(st - 0.45) < 0.11, "the replay starts behind the stinger (0.45 s)"); stage = 4; st = 0; }
          } else if (stage == 4) {
            if (at2(0.25)) shot("sting_out");
            const std::string k = races.replayShot();
            if (k != lastShot) { lastShot = k; shotT = st; SL_INFO("[racetest] replay camera: %s at %.2f s", k.c_str(), st); }
            else if (st > 1 && shotT >= 0 && st - shotT >= 1.4) { shotT = -1; shot("replay" + std::to_string(shotN++) + "_" + k); }
            if (cs != "replay") { expect(st > 8 && shotN >= 4, "the replay ran through its cameras to the finish"); stage = 5; st = 0; }
          } else if (stage == 5) {
            if (at2(2.5)) { expect(races.resultsUp() && menus.customOpen("results"), "the results again after the replay"); shot("results_again"); }
            if (at2(3.0)) races.confirmResults();
            if (at2(3.4)) { expect(!races.active(), "OK ends the race"); SL_INFO("[racetest] %s", ok ? "PASS" : "FAIL"); if (!ok) raceOk = false; running = false; }
          }
        } else if (races.cineStage() == "podium" && races.cineAge() > 2) races.skipCine();   // (SKIP: the results at once)
        else if (races.cineStage() == "intro" && races.cineAge() > 2) { races.skipCine(); SL_INFO("[autotest] race: the intro skipped after %.2f s", races.cineAge()); }
        if (!raceTest && races.resultsUp() && t5.resF < 0) {
          t5.resF = f;
          SL_INFO("[autotest] race: finished in %s, place %d, money $%lld -> $%lld", fmtRaceTime(races.raceTime()).c_str(), races.place(), (long long)t5.money0, (long long)save.money);
          for (auto& row : races.lastRows) SL_INFO("[autotest]   %s", row.c_str());
          if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "race");
        }
        if (t5.resF >= 0 && f == t5.resF + 8) {
          const nlohmann::json& rec = save.data("records")[t5.course->id];
          bool recOk = rec.is_object() && rec.contains("best") && rec["best"].is_number() && rec.value("runs", 0) >= 1 && rec.contains("bestRace") && rec["bestRace"].is_number();
          save.write(*plat);
          Save s2(save.fileName());
          bool reload = s2.load(*plat) && s2.data("records").contains(t5.course->id);
          raceOk = raceOk && recOk && reload;
          SL_INFO("[autotest] race: records[%s] = %s, in the save file %s -> %s", t5.course->id.c_str(), rec.dump().c_str(), reload ? "yes" : "NO", raceOk ? "ok" : "FAILED");
          races.confirmResults();
        }
        if (t5.resF >= 0 && f == t5.resF + 12) {
          const RaceCourses::Office* office = courses.officeOf(t5.course->id);   // (its race office at the station; without one the village)
          bool home = (office ? std::hypot(player.pos.x - office->at.x, player.pos.z - office->at.z) < 8 : std::hypot(player.pos.x - 4, player.pos.z - 34) < 30) && !races.active();
          raceOk = raceOk && home;
          SL_INFO("[autotest] race: OK -> back %s (%.0f, %.0f) %s", office ? "at the race office" : "in Legacy Village", player.pos.x, player.pos.z, home ? "ok" : "FAILED");
          nextPhase(AT::Job);
        }
        if (f > (raceTest ? 14000 : 3600 * atSlow) && t5.resF < 0) { raceOk = false; SL_WARN("[autotest] race: not finished after %.0f s (%.0f m down)", races.raceTime(), races.progress()); races.abort(); nextPhase(AT::Job); }
      } else if (at == AT::Job) {
        const JobHub* hub = nullptr;
        for (auto& h : playData.hubs) if (h.id == "village") hub = &h;
        if (!hub && !playData.hubs.empty()) hub = &playData.hubs[0];
        if (!hub) { jobOk = false; SL_WARN("[autotest] job: no job board"); nextPhase(AT::Chalet); }
        else {
          if (f == 1) { player.setSkisOn(false); player.teleport(hub->fx + std::sin(hub->yaw) * 0.8, hub->fz + std::cos(hub->yaw) * 0.8, hub->yaw + PI); t5.money0 = save.money; t5.done0 = oddJobs.done(); }
          input.inject(Action::Interact, f == 3);
          if (f == 6) {
            auto offers = oddJobs.offers(*hub);
            t5.haveOffer = false;
            for (auto& o : offers) if (o.type == "delivery") { t5.offer = o; t5.haveOffer = true; break; }
            if (!menus.dialogOpen() || !t5.haveOffer) { jobOk = false; SL_WARN("[autotest] job: the board did not open / no delivery (prompt '%s', %zu offers)", prompt.c_str(), offers.size()); }
            else {
              for (auto& o : offers) SL_INFO("[autotest] job board %s: %s \xC2\xB7 %s \xC2\xB7 $%d (+%d tip) \xC2\xB7 limit %d s", hub->name.c_str(), o.title.c_str(), o.type.c_str(), o.reward, o.bonus, o.limit);
              if (!menus.focusLabel(t5.offer.title)) { jobOk = false; SL_WARN("[autotest] job: offer not on the board"); }
            }
          }
          // (the board swings up first and takes no press in its first moment)
          if (f == 40 && !opt.png.empty()) pendingPng = pngVariant(opt.png, "job");
          if (f == 42 && jobOk) nav.confirm = true;
          if (f == 60) {
            if (!oddJobs.active()) { jobOk = false; SL_WARN("[autotest] job: not taken"); nextPhase(AT::Chalet); }
            else { const auto& d = oddJobs.current()->dest; player.teleport(d.x + 1.2, d.z + 0.6, 0); SL_INFO("[autotest] job: taken '%s', at the destination (%.1f, %.1f)", oddJobs.current()->title.c_str(), d.x, d.z); }
          }
          input.inject(Action::Interact, f == 63);
          if (f == 66) {
            int64_t gain = save.money - t5.money0;
            jobOk = jobOk && !oddJobs.active() && oddJobs.done() == t5.done0 + 1 && gain >= t5.offer.reward;
            SL_INFO("[autotest] job: delivered (prompt was '%s'): money $%lld -> $%lld (+%lld; reward $%d + tip), jobs done %d -> %d -> %s", prompt.c_str(), (long long)t5.money0, (long long)save.money,
                    (long long)gain, t5.offer.reward, t5.done0, oddJobs.done(), jobOk ? "ok" : "FAILED");
            nextPhase(AT::Chalet);
          }
        }
      } else if (at == AT::Chalet) {
        if (playData.chalets.empty()) { chaletOk = false; SL_WARN("[autotest] chalet: no chalets"); nextPhase(AT::Weather); }
        else {
          const ChaletHouse& h = playData.chalets[0];
          // (bought at the door; E again: in. The windows' photographs take a frame each: the steps after wait for them)
          const int cf = f <= 9 ? f : std::max(10, f - 14);
          if (cf == 1) { save.earn(60000); t5.money0 = save.money; player.setSkisOn(false); player.teleport(h.doorX, h.doorZ, h.yaw - PI / 2); }
          input.inject(Action::Interact, cf == 3 || cf == 9);
          if (cf == 6) { if (!menus.dialogOpen() || !menus.focusLabel("Buy this chalet")) { chaletOk = false; SL_WARN("[autotest] chalet: no sale dialog (prompt '%s')", prompt.c_str()); } }
          if (cf == 7 && chaletOk) nav.confirm = true;
          if (cf == 11) {
            bool b = chalets.owned() && rooms.room() == Interiors::Room::Chalet && save.money == t5.money0 - playData.chaletPrice;
            chaletOk = chaletOk && b;
            SL_INFO("[autotest] chalet: bought %s: $%lld -> $%lld, inside %s -> %s", h.name.c_str(), (long long)t5.money0, (long long)save.money, rooms.room() == Interiors::Room::Chalet ? "yes" : "no", b ? "ok" : "FAILED");
            t5.furn0 = chalets.furnitureCount();
          }
          input.inject(Action::Furnish, cf == 13);
          if (cf == 16) {
            if (!chalets.building()) { chaletOk = false; SL_WARN("[autotest] chalet: build mode did not open"); }
            int64_t m0 = save.money;
            bool placed = false;
            double px = 0, pz = 0;
            for (const Rect2& r : playData.chaletPlan.rects) {
              for (double x = r.x0 + 0.75; x < r.x1 - 0.5 && !placed; x += 0.5)
                for (double z = r.z0 + 0.75; z < r.z1 - 0.5 && !placed; z += 0.5)
                  if (chalets.place("armchair", x, z, 0)) { placed = true; px = x; pz = z; }
              if (placed) break;
            }
            const FurnitureDef* fd = playData.furnitureById("armchair");
            bool ok = placed && chalets.furnitureCount() == t5.furn0 + 1 && fd && save.money == m0 - fd->price;
            chaletOk = chaletOk && ok;
            SL_INFO("[autotest] chalet: build mode, placed the %s at (%.2f, %.2f): $%lld -> $%lld, %d pieces -> %s", fd ? fd->name.c_str() : "?", px, pz, (long long)m0, (long long)save.money, chalets.furnitureCount(), ok ? "ok" : "FAILED");
            // (buildmode.js currentStorey: upstairs, a piece goes on the upper floor, saved at its y as the web save has it)
            if (!playData.chaletPlanUp.rects.empty()) {
              const double y0 = player.pos.y;
              player.pos.y = rooms.toWorld(0, playData.chaletPlanUp.floorY - playData.chaletPlan.floorY, 0).y;
              bool up = false;
              for (const Rect2& r : playData.chaletPlanUp.rects) {
                for (double x = r.x0 + 0.75; x < r.x1 - 0.5 && !up; x += 0.5)
                  for (double z = r.z0 + 0.75; z < r.z1 - 0.5 && !up; z += 0.5)
                    if (chalets.place("armchair", x, z, 0)) { up = true; px = x; pz = z; }
                if (up) break;
              }
              const nlohmann::json& fu = save.data("chalet")["furniture"];
              const double fy = up && fu.is_array() && !fu.empty() ? fu.back().value("y", 0.0) : -1;
              const bool okUp = up && std::fabs(fy - playData.chaletPlanUp.floorY) < 0.01 && chalets.furnitureCount() == t5.furn0 + 2;
              chaletOk = chaletOk && okUp;
              SL_INFO("[autotest] chalet: upstairs, placed the armchair at (%.2f, %.2f) on the upper floor (y %.2f, floor %.2f), %d pieces -> %s", px, pz, fy, playData.chaletPlanUp.floorY, chalets.furnitureCount(), okUp ? "ok" : "FAILED");
              player.pos.y = y0;
            }
            input.inject(Action::NextItem, true);
          }
          if (cf == 17) input.inject(Action::NextItem, false);
          if (cf == 20 && !opt.png.empty()) pendingPng = pngVariant(opt.png, "build");
          // Esc (an SDL key event) in build mode: leaves build mode, no pause menu
          // the catalogue's cards under the mouse (buildmenu.js: a click takes the card in hand, again puts it down)
          // (the autotest plays on its virtual controller: the virtual mouse points; the free mouse takes the same path)
          input.inject(Action::VMouse, cf == 21);
          if (cf >= 22 && cf <= 40 && playData.furniture.size() > 2) {
            vec2 cc = chalets.cardCentre(2);
            if (cc.x >= 0) { nav.mouse = cc; chalets.setCursor(cc); }
            if (cf == 29 || cf == 37) { nav.click = true; nav.confirm = true; }
            if (cf == 33) { bool ok = chalets.hand() == playData.furniture[2].id; chaletOk = chaletOk && ok; SL_INFO("[autotest] chalet: a click on the %s card (%.0f, %.0f) -> in hand '%s' -> %s", playData.furniture[2].name.c_str(), cc.x, cc.y, chalets.hand().c_str(), ok ? "ok" : "FAILED"); }
            if (cf == 40) { bool ok = chalets.hand().empty(); chaletOk = chaletOk && ok; SL_INFO("[autotest] chalet: a click on it again -> hand '%s' -> %s", chalets.hand().c_str(), ok ? "ok" : "FAILED"); }
          }
          if (cf == 42 && !plat->pushKey(platform::Key::Escape, true)) { chaletOk = false; SL_WARN("[autotest] chalet: Esc not pushed"); }
          if (cf == 43) plat->pushKey(platform::Key::Escape, false);
          if (cf == 45) {
            bool ok = !chalets.building() && !menus.isOpen();
            if (!ok) { chaletOk = false; if (chalets.building()) chalets.toggleBuild(); if (menus.isOpen()) menus.close(); }
            SL_INFO("[autotest] chalet: Esc in build mode -> build mode left, no pause menu: %s", ok ? "ok" : "FAILED");
          }
          if (cf == 47) { dvec3 e = rooms.toWorld(playData.chaletModel.IX - 0.6, 0, playData.chaletModel.doorZ); player.teleport(e.x, e.z, PI / 2); player.pos.y = rooms.toWorld(0, 0, 0).y; }
          input.inject(Action::Interact, cf == 49);
          if (cf == 53) {
            save.write(*plat);
            Save s2(save.fileName());
            bool saved = s2.load(*plat) && s2.data("chalet").value("owned", false) && s2.data("chalet")["furniture"].size() == size_t(chalets.furnitureCount());
            bool out = !rooms.inside();
            chaletOk = chaletOk && out && saved;
            SL_INFO("[autotest] chalet: left it (%s), in the save: %s -> %s", out ? "outside" : "STILL INSIDE", s2.data("chalet").dump().substr(0, 160).c_str(), chaletOk ? "ok" : "FAILED");
            nextPhase(AT::Weather);
          }
        }
      } else if (at == AT::Weather) {
        if (f == 1) { t5.money0 = 0; SL_INFO("[autotest] weather: %s -> Heavy snow", weather.label().c_str()); weather.set(Weather::byId("heavy")); player.setSkisOn(false); player.teleport(4, 34, PI); }
        if (f == 60) {
          weatherOk = weather.label() == "Heavy snow" && weather.snow > 0.2 && weather.cloud > 0.2;
          SL_INFO("[autotest] weather: %s, snow %.2f, cloud %.2f, fog density %.6f, %d change(s) -> %s", weather.label().c_str(), weather.snow, weather.cloud, double(light.fogDensity), weather.changes, weatherOk ? "ok" : "FAILED");
          if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "weather");
        }
        // the snowmobile: on, throttle 4 s, off
        if (f == 64) {
          if (sleds.count() == 0) { sledOk = false; SL_WARN("[autotest] snowmobile: none parked"); nextPhase(AT::Done); }
          else { dvec3 sp = sleds.pos(0); player.teleport(sp.x + 1.6, sp.z, 0); }
        }
        input.inject(Action::Interact, f == 66 || f == 120);
        if (f == 68) { if (rideKind != Ride::Sled) { sledOk = false; SL_WARN("[autotest] snowmobile: could not get on (prompt '%s')", prompt.c_str()); } ridePos0 = player.pos; }
        input.inject(Action::Forward, f >= 70 && f < 90);
        if (f == 90) { double moved = glm::length(dvec2(player.pos.x - ridePos0.x, player.pos.z - ridePos0.z)); sledOk = sledOk && rideKind == Ride::Sled && moved > 8 && sleds.speed() > 20 / 3.6; SL_INFO("[autotest] snowmobile: rode %.0f m in 2 s, top %.0f km/h -> %s", moved, sleds.speed() * 3.6, sledOk ? "ok" : "FAILED"); if (!opt.png.empty()) pendingPng = pngVariant(opt.png, "sled"); }
        input.inject(Action::Back, f >= 90 && f < 118 && rideKind == Ride::Sled && sleds.speed() > 0.6);   // (brake to a stop, not on into reverse)
        if (f == 124) { if (rideKind == Ride::Sled) { sledOk = false; SL_WARN("[autotest] snowmobile: could not get off"); } nextPhase(AT::Done); }
      }
    }

    // (debug: SKI_LEGACY_DEBUG=rescuetest | ambtest | wardtest | helitest with --autotest [--png out.png]: a wipeout up
    // on the mountain, the rescue helicopter comes, lands, flies you home, the ambulance, waking up in the ward,
    // getting up and out (ambtest: from the pad on; wardtest: the ward only); helitest: the heli-ski base, the flight
    // planner, a flight. A screenshot at every stage (<png>_<stage>.png), the checks logged, then it quits.)
    if (opt.autotest && at == AT::Heli) {
      static struct { int mode = -1, lastPhase = -1, n = 0, wardF = -1, look = 0, hs = 0, hsF = 0; double minGap = 1e9, yawErr = 0, slid = 0, ambYaw = 0, ambGap = 0, ambV = 0; dvec3 lay{0}; bool laid = false, stoodUp = false, landed = false; int64_t money0 = 0; } T;
      const int f = phaseFrame;
      auto shot = [&](const std::string& tag) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, tag.c_str()); };
      auto check = [&](bool ok, const std::string& what) { SL_INFO("[helitest] %s -> %s", what.c_str(), ok ? "ok" : "FAILED"); if (!ok) heliOk = false; };
      static const char* PH[] = {"none", "inbound", "settle", "pickup", "hover", "home", "arrive", "ambulance"};
      if (f == 0) { T.mode = off("helifp") ? 5 : off("helicheck") ? 4 : off("helitest") ? 3 : off("wardtest") ? 2 : off("ambtest") ? 1 : 0; input.releaseInjected(); player.hasSkis = true; if (save.skis.empty()) save.skis = "rental"; }
      if (T.mode <= 1 && T.wardF < 0) {
        if (f == 2) {   // (flat open snow by default: it lands; SKI_LEGACY_SPOT=x,z: somewhere else, e.g. a steep slope or the trees: the winch)
          double sx = -342.68, sz = -244.42;
          if (const char* e = std::getenv("SKI_LEGACY_SPOT")) std::sscanf(e, "%lf,%lf", &sx, &sz);
          player.setSkisOn(true); player.teleport(sx, sz, 0.6);
        }
        if (f == 40) {
          T.money0 = save.money;
          player.knockDown(1, dvec3(0), 0, false);
          bool ok = heli.rescueMe(false);
          check(ok && heli.rescuing(), "rescue called where you fell");
          if (T.mode == 1) heli.rescue.debugArrive();
        }
        if (f > 40) {
          const HeliFlight& fl = heli.flight;
          int ph = int(heli.rescue.phase);
          if (heli.waiting()) {
            if (!T.laid && player.fall.state == FallState::State::Lie && glm::length(player.vel) < 0.3) { T.laid = true; T.lay = player.pos; }
            if (T.laid) { T.slid = std::max(T.slid, glm::length(player.pos - T.lay)); if (player.mode != PlayerMode::Fall || player.fall.state != FallState::State::Lie) T.stoodUp = true; }
          }
          if (!heli.rescue.gone && ph != 0) {
            double gap = fl.pos.y - fl.fr.cgH - heli.ground(fl.pos.x, fl.pos.z);
            T.minGap = std::min(T.minGap, gap);
            if (fl.speed() > 15) T.yawErr = std::max(T.yawErr, std::fabs(wrapPi(std::atan2(fl.vel.x, fl.vel.z) - fl.yaw)));
          }
          if (ph == 7) {
            const Ambulance& a = heli.rescue.amb;
            if (a.v > 3) { double e = std::fabs(wrapPi(std::atan2(a.vx, a.vz) - a.yaw)); T.ambYaw = std::max(T.ambYaw, e); }
            T.ambGap = std::max(T.ambGap, std::fabs(a.y - world.groundHeight(a.x, a.z)));
            T.ambV = std::max(T.ambV, a.v);
          }
          if (ph != T.lastPhase) {
            T.lastPhase = ph; T.n++;
            SL_INFO("[helitest] f %d: %s; helicopter at (%.1f, %.1f, %.1f) yaw %.2f agl %.1f %s rpm %.2f; you %s at (%.1f, %.1f, %.1f)", f, PH[ph], fl.pos.x, fl.pos.y, fl.pos.z, fl.yaw, fl.agl, fl.landed ? "landed" : "flying", heli.rpm,
                    player.modeName(), player.pos.x, player.pos.y, player.pos.z);
            if (ph == 3) { T.landed = true; double gap = fl.pos.y - fl.fr.cgH - heli.ground(fl.pos.x, fl.pos.z); check(fl.landed && std::fabs(gap) < 0.25, "landed beside you: skids on the snow (gap " + std::to_string(gap) + " m)"); }
            if (ph == 5) check(!T.stoodUp && T.slid < 1.0, "you stayed lying where you fell until picked up (moved " + std::to_string(T.slid) + " m)");
            if (ph == 6) { double gap = fl.pos.y - fl.fr.cgH - heli.home.y; check(fl.landed && std::fabs(gap) < 0.25 && std::hypot(fl.pos.x - heli.home.x, fl.pos.z - heli.home.z) < 2, "landed on the pad (gap " + std::to_string(gap) + " m)"); }
            if (ph != 0) shot(std::string("resc_") + char('0' + T.n) + "_" + PH[ph]);
          } else if (f % 60 == 0 && ph != 0) shot(std::string("resc_") + char('0' + T.n) + "_" + PH[ph] + "_" + std::to_string(f));
          // (the long parts sped up: SPACE x4)
          input.inject(Action::Jump, (ph == 1 && heli.rescue.pt > 4) || (ph == 5 && heli.rescue.pt > 14) || (ph == 7 && heli.rescue.pt > 14));
          if (ward.inBed()) {
            input.releaseInjected();
            T.wardF = f;
            check(T.minGap > -0.15, "the helicopter never below the snow (lowest skid gap " + std::to_string(T.minGap) + " m)");
            check(T.yawErr < 0.6, "the nose along the flight path (worst " + std::to_string(T.yawErr) + " rad at speed)");
            check(T.ambYaw < 1.2 && T.ambGap < 0.8 && T.ambV > 8, "the ambulance drove nose first on the road (worst heading off its path " + std::to_string(T.ambYaw) + " rad, off the ground " + std::to_string(T.ambGap) + " m, top speed " + std::to_string(T.ambV) + " m/s)");
            check(save.money < T.money0, "the bill charged");
          } else if (ph == 0 || f > 12000) { check(false, "the rescue ended in a hospital bed"); running = false; }
        }
      }
      if (T.mode == 2 && f == 2) { player.setSkisOn(false); player.teleport(156.05, 118.08, 0); }
      if (T.mode == 2 && f == 40) { check(ward.admit(), "admitted"); T.wardF = f; }
      if (T.wardF >= 0 && T.mode != 3) {
        const int w = f - T.wardF;   // (30 frames a second)
        static const int WK[] = {4, 12, 20, 28, 36, 44, 54, 66, 80, 100, 126, 168};
        for (int k = 0; k < 12; k++) if (w == WK[k]) shot("wake_" + std::string(k < 10 ? "0" : "") + std::to_string(k));
        if (w == 200) { check(ward.inBed() && ward.recovering() && prompt.rfind("Resting", 0) == 0, "in bed, recovering (prompt '" + prompt + "', line '" + ward.objective() + "')"); shot("ward_bed"); }
        if (w == 204) { input.inject(Action::View, true); }
        if (w == 206) { input.inject(Action::View, false); }
        if (w == 230) shot("ward_third");
        if (w == 234) { input.inject(Action::View, true); }
        if (w == 236) { input.inject(Action::View, false); ward.debugFit(); }
        if (w == 270) { check(ward.inBed() && !ward.recovering() && prompt == "Get up", "fit again (prompt '" + prompt + "', line '" + ward.objective() + "')"); shot("ward_fit"); }
        input.inject(Action::Interact, w == 274 || w == 574);
        if (w == 290) { check(!ward.inBed() && ward.inside() && player.mode == PlayerMode::Walk, "got up"); shot("ward_up"); }
        struct Look { double x, z, yaw; const char* name; };
        static const Look LK[] = {{0, -1.5, PI, "ward_back"}, {0, -3, PI / 2, "ward_left"}, {0, -3, -PI / 2, "ward_right"}, {-4.6, -3.2, PI, "window_back"}, {0, 0.5, 0, "lobby"}, {0, 4.2, 0, "doors"}, {0, 4.2, PI, "from_doors"}, {5.2, 4.3, 0, "window_front"}};
        if (w >= 300 && w < 300 + 8 * 30) {
          const Look& L = LK[(w - 300) / 30];
          if ((w - 300) % 30 == 0) { dvec3 q = rooms.toWorld(L.x, 0, L.z); player.teleport(q.x, q.z, L.yaw); player.pos.y = q.y; player.prevPos = player.renderPos = player.pos; }
          if ((w - 300) % 30 == 20) shot(L.name);
        }
        if (w == 560) { dvec3 q = rooms.toWorld(0, 0, 4.6); player.teleport(q.x, q.z, 0); player.pos.y = q.y; player.prevPos = player.renderPos = player.pos; }
        if (w == 572) check(prompt == "Leave the medical centre", "at the glass doors (prompt '" + prompt + "')");
        if (w == 620) {
          check(!ward.inside() && !rooms.inside() && player.mode == PlayerMode::Walk, "out of the front doors (at " + std::to_string(player.pos.x) + ", " + std::to_string(player.pos.z) + ")");
          shot("ward_out");
        }
        if (w == 626) { SL_INFO("[helitest] %s", heliOk ? "PASS" : "FAIL"); running = false; }
      }
      // (helicheck: what a flight and a rescue do off the beaten path: no skis / no money at the desk, the chart, the
      // drop zone's smoke, your skis in the basket, jumping out of the hover with the drop, the pilot flying it home,
      // leaving it 650 m behind, calling it back from the pad, both watchdogs, a visitor's chair)
      // (debug: SKI_LEGACY_DEBUG=helifp) aboard, R, and a flight seen through the pilot's eyes: on the pad, over the
      // village, climbing, in a turn, fast and nose down, over a peak, back outside, landed, out
      if (T.mode == 5) {
        const HeliFlight& fl = heli.flight;
        if (f == 2) { if (save.skis.empty()) save.skis = "rental"; save.earn(6000); const double a = heli.home.yaw + PI / 2; player.setSkisOn(false); player.teleport(heli.home.x + std::sin(a) * 5, heli.home.z + std::cos(a) * 5, a + PI); }
        if (f == 20) heli.debugFly(-1);
        input.inject(Action::View, f == 30 || f == 640 || f == 676);
        if (f == 40) check(heli.inside(), "R: the pilot's own eyes");
        struct V { int at; const char* name; double yaw, pitch; };
        static const V VS[] = {{44, "start", 0, -0.17}, {150, "pad", 0, -0.17}, {162, "panel", 0.05, -0.55}, {174, "stick", 0, -1.05}, {186, "lever", -0.9, -0.75}, {198, "left", 1.45, -0.10}, {210, "right", -1.45, -0.15}, {222, "back", 2.2, -0.25}, {234, "roof", 0, 0.75},
                               {330, "climb", 0, -0.17}, {400, "turn", 0, -0.17}, {412, "turnhands", 0, -0.75}, {500, "fast", 0, -0.17}, {560, "peak", 0, -0.17}, {572, "peakside", 1.2, -0.35}, {610, "gauges", 0.02, -0.42}, {660, "outside", 0, 0}, {720, "inagain", 0, -0.17}};
        for (const V& v : VS) if (f > v.at - 11 && f <= v.at) { heli.debugLook(v.yaw, v.pitch); if (f == v.at) shot(std::string("hf_") + v.name); break; }
        input.inject(Action::Jump, f > 236 && f < 420);
        input.inject(Action::Forward, f > 330 && f < 600);
        input.inject(Action::Left, f > 360 && f < 425);
        if (f == 520) { heli.debugPlace(-700, -1500, 120, 2.6); }
        if (f == 740) { const glm::dvec2 q = heli.openSpot(150, 1500); heli.debugPlace(q.x, q.y, 5, 2.2); }
        input.inject(Action::Sprint, f > 742 && !fl.landed);
        if (f == 850) { check(fl.landed, "set down"); heli.debugLook(0, -0.17); shot("hf_landed"); }
        input.inject(Action::Interact, f == 870);
        for (int k = 0; k < 4; k++) if (f == 874 + 8 * k) shot("hf_out" + std::to_string(k));
        if (f == 930) { check(!heli.active() && player.view == Player::View::Third, "out again, seen as before"); shot("hf_off"); }
        if (f > 940) running = false;
      }
      if (T.mode == 4) {
        static struct { int s = 0, f0 = 0, n = 0; int64_t m0 = 0; } C;
        if (f == 0) if (const char* e = std::getenv("SKI_LEGACY_HELISTEP")) C.s = std::atoi(e);   // (from that step on)
        const HeliFlight& fl = heli.flight;
        const int g = f - C.f0;
        auto next = [&]() { C.s++; C.f0 = f; input.releaseInjected(); };
        auto padSpot = [&]() { double a = heli.home.yaw - PI / 2; player.setSkisOn(false); player.teleport(heli.home.x + std::sin(a) * 9, heli.home.z + std::cos(a) * 9, a + PI); };
        auto landOut = [&]() {   // (aboard on a free flight, set down on the nearest flat open snow, out)
          if (g == 1) { save.earn(1500); heli.debugFly(-1); const glm::dvec2 q = heli.openSpot(150, 1500); heli.debugPlace(q.x, q.y, 5, 2.2); }
          input.inject(Action::Sprint, g > 2 && !fl.landed);
          input.inject(Action::Interact, fl.landed && heli.active() && g % 8 == 0);
          return g > 4 && !heli.active() && heli.away();
        };
        auto homeAgain = [&](const char* what) {
          if (heli.state == Heli::State::Parked && !heli.away() && fl.landed && std::hypot(fl.pos.x - heli.home.x, fl.pos.z - heli.home.z) < 2) { check(true, std::string(what) + ": back on its pad after " + std::to_string(g / 30) + " s"); return true; }
          if (g > 4500) { check(false, std::string(what) + ": back on its pad"); return true; }
          return false;
        };
        if (f % 150 == 0) SL_INFO("[helitest] f %d step %d: helicopter at (%.0f, %.0f, %.0f) agl %.1f %s state %d; you %s at (%.0f, %.0f, %.0f); prompt '%s' / '%s'", f, C.s, fl.pos.x, fl.pos.y, fl.pos.z, fl.agl, fl.landed ? "landed" : "flying",
                                  int(heli.state), player.modeName(), player.pos.x, player.pos.y, player.pos.z, prompt.c_str(), heli.hudPrompt().c_str());
        switch (C.s) {
          case 0:   // no skis: the notice
            if (g == 2) { save.skis.clear(); padSpot(); }
            input.inject(Action::Interact, g == 20);
            if (g == 28) { check(!heli.active(), "without skis: no flight"); shot("hc_noskis"); }
            if (g == 30) { save.skis = "rental"; next(); }
            break;
          case 1:   // no money
            if (g == 2) { save.spend(save.money - 100, true); C.m0 = save.money; }
            input.inject(Action::Interact, g == 10);
            if (g == 32) { check(!heli.active() && save.money == C.m0, "short of money: no flight, nothing charged"); next(); }
            break;
          case 2:   // straight in, no flight plan; up the mountain
            if (g == 2) { save.earn(6000); C.m0 = save.money; }
            input.inject(Action::Interact, g == 10);
            if (g == 18) { std::string wl; double wx = 0, wz = 0; check(heli.active() && !tmap.travelOpen() && !menus.dialogOpen() && save.money == C.m0 - heli.price() && !heli.waypoint(wl, wx, wz), "aboard at once, $" + std::to_string(heli.price()) + " charged, no chart, no waypoint"); }
            input.inject(Action::Jump, g > 20 && g < 900);
            if (g > 20 && g % 60 == 0) SL_INFO("[helitest] climbing: %d s after boarding %.0f m up, %.0f m/s", (g - 18) / 30, fl.agl, fl.vel.y);
            if (g == 600) shot("hc_up");
            if (g == 900) { check(fl.agl > 1000, "high over the resort after 30 s (" + std::to_string(int(fl.agl)) + " m)"); next(); }
            break;
          case 3:   // the flare's smoke, your skis in the basket
            if (g == 300) shot("hc_flare");
            if (g == 304) { heli.debugPlace(493, -393, 4.5, 2.2); }   // (a slope too steep to land on: hover and jump)
            if (g == 340) shot("hc_basket");
            if (g == 360) { SL_INFO("[helitest] hovering %.1f m over the steep slope: '%s'", fl.agl, heli.hudPrompt().c_str()); check(heli.hudPrompt() == "Jump out and ski", "the prompt over a slope too steep to land on ('" + heli.hudPrompt() + "')"); }
            input.inject(Action::Interact, g == 362);
            if (g == 366) { check(!heli.active() && heli.state == Heli::State::Auto && player.mode == PlayerMode::Ski && player.air, "jumped out: dropping from the skid (" + std::to_string(player.pos.y - world.groundHeight(player.pos.x, player.pos.z)) + " m up), the pilot takes it home"); shot("hc_jump"); }
            if (g == 420) { check(!player.air && player.parked && player.mode == PlayerMode::Ski, "landed on the snow, standing still until you push off"); shot("hc_jumped"); next(); }
            break;
          case 4: if (g == 240) shot("hc_pilot_home"); if (homeAgain("the pilot flew it home")) { shot("hc_pilot_landed"); next(); } break;
          case 5:   // land out, walk 650 m away: it flies home by itself
            if (landOut()) { check(true, "landed out, got out: it waits (prompt '" + prompt + "')"); player.teleport(fl.pos.x + 700, fl.pos.z, 0); next(); }
            else if (g > 900) { check(false, "landed out"); next(); }
            break;
          case 6: if (g == 4) check(heli.state == Heli::State::Auto, "650 m away from it: its pilot takes off for home"); if (homeAgain("left behind")) next(); break;
          case 7:   // land out again, call it back from the pad
            if (landOut()) { padSpot(); next(); }
            else if (g > 900) { check(false, "landed out"); next(); }
            break;
          case 8:
            if (g == 12) { check(prompt.find("call the helicopter back") != std::string::npos, "at the pad while it is out ('" + prompt + "')"); shot("hc_call"); }
            input.inject(Action::Interact, g == 14);
            if (g == 20) { check(heli.state == Heli::State::Auto, "called back: on its way"); player.teleport(heli.home.x + 30, heli.home.z + 30, 0); }   // (off the pad: it waits above while somebody stands on it)
            if (g == 18) check(prompt.find("flying back") != std::string::npos, "the pad's prompt meanwhile ('" + prompt + "')");
            if (g > 20 && homeAgain("called back")) next();
            break;
          case 9:   // a rescue nobody reaches in time: the watchdog
            if (g == 2) { player.setSkisOn(true); player.teleport(-342.68, -244.42, 0.6); }
            if (g == 30) { C.m0 = save.money; player.knockDown(1, dvec3(0), 0, false); check(heli.rescueMe(false), "a rescue called"); }
            if (g == 60) heli.rescue.debugStall();
            if (g == 110) { check(ward.inBed() && !heli.rescuing() && save.money < C.m0, "not picked up in 150 s: straight to the medical centre, the bill charged"); next(); }
            break;
          case 10:  // up, a visitor's chair
            if (g == 30) ward.debugFit();
            input.inject(Action::Interact, g == 60 || g == 120 || g == 170);
            if (g == 90) { dvec3 at; double yaw = 0; bool ok = ward.debugChair(at, yaw); check(ok && !ward.inBed(), "got up"); player.teleport(at.x, at.z, yaw); player.pos.y = at.y; player.prevPos = player.renderPos = player.pos; }
            if (g > 90 && g < 113) player.debugLookPitch(-0.75);   // (on your feet, looking down: nothing of your own jacket in the way)
            if (g == 110) shot("hc_down");
            if (g == 113) player.debugLookPitch(0);
            if (g == 116) check(prompt == "Sit down", "at a visitor's chair ('" + prompt + "')");
            if (g == 150) { check(ward.seated() && player.mode == PlayerMode::Sit && prompt == "Stand up", "sitting by the bed ('" + ward.objective() + "')"); shot("hc_chair"); }
            if (g == 190) { check(!ward.seated() && player.mode == PlayerMode::Walk && ward.inside(), "stood up again"); rooms.leave(); next(); }
            break;
          case 11:  // the ambulance stuck: the other watchdog
            if (g == 4) { player.setSkisOn(true); player.teleport(-342.68, -244.42, 0.6); }
            if (g == 30) { C.m0 = save.money; player.knockDown(1, dvec3(0), 0, false); check(heli.rescueMe(false), "a rescue called"); heli.rescue.debugArrive(); }
            if (g == 90) { check(heli.rescue.phase == HeliRescue::Phase::Ambulance, "in the ambulance"); heli.rescue.debugStall(); }
            if (g == 150) { check(ward.inBed() && !heli.rescuing() && save.money < C.m0, "the ambulance stuck for 45 s: straight to the medical centre, the bill charged"); next(); }
            break;
          case 12:  // leaving in the middle of a rescue and coming back: it carries on
            if (g == 4) { ward.reset(); if (rooms.inside()) rooms.leave(); }
            if (g == 8) { player.setSkisOn(true); player.teleport(-342.68, -244.42, 0.6); }
            if (g == 30) { player.knockDown(1, dvec3(0), 0, false); check(heli.rescueMe(true), "a rescue called (a vehicle's fault: free)"); }
            if (g == 50) { check(save.data("rescue").value("st", std::string()) == "wait", "kept in the save while it runs: " + save.data("rescue").dump()); heli.rescue.keep = true; heli.abort(); player.teleport(4, 34, PI); }
            if (g == 54) { check(!heli.rescuing() && save.data("rescue").value("st", std::string()) == "wait", "left (back to the menu): still in the save"); check(heli.rescue.resume() && heli.rescuing(), "back: the rescue carries on"); }
            if (g == 60) check(std::hypot(player.pos.x + 342.68, player.pos.z + 244.42) < 3 && player.mode == PlayerMode::Fall && std::hypot(fl.pos.x - player.pos.x, fl.pos.z - player.pos.z) < 300, "lying where you lay, the helicopter " + std::to_string(int(std::hypot(fl.pos.x - player.pos.x, fl.pos.z - player.pos.z))) + " m out");
            input.inject(Action::Jump, g > 60);
            if (heli.rescue.phase == HeliRescue::Phase::Home && heli.rescue.pt > 0.4) { check(true, "picked up"); heli.rescue.keep = true; heli.abort(); next(); }
            else if (g > 3000) { check(false, "picked up after coming back"); next(); }
            break;
          case 13:  // ...and from the cabin
            if (g == 2) { nlohmann::json& r = save.data("rescue"); check(r.value("st", std::string()) == "cabin" && r.contains("hp"), "aboard when you left: " + r.dump()); check(heli.rescue.resume() && heli.rescue.inCabin && !fl.landed, "back: on in the cabin, in the air"); }
            if (g == 20) { heli.rescue.debugStall(); }
            if (g == 80) { check(ward.inBed() && save.data("rescue").empty(), "over: nothing left in the save (free: no bill)"); next(); }
            break;
          case 14: {  // flying into a lift's haul rope: pushed back, never through it
            static double minGap = 1e9, cl = 0; static const LiftLine* L = nullptr;
            if (g == 4) { ward.reset(); if (rooms.inside()) rooms.leave(); }
            if (g == 8 && !lifts.lines().empty()) {
              L = &lifts.lines()[0];
              double u = L->L * 0.5, side = L->cfg.side;
              dvec3 c = L->cableAt(u, 1);
              cl = side;
              double x = L->B.x + L->dir.x * u + L->sideV.x * (side + 11), z = L->B.z + L->dir.y * u + L->sideV.y * (side + 11);
              save.earn(1500); heli.debugFly(-1);
              heli.debugPlace(x, z, 10, std::atan2(-L->sideV.x, -L->sideV.y));
              heli.flight.pos.y = c.y - 2.2;   // (the rotor disc at the rope's height)
            }
            if (L && g > 8) {
              double lat = (fl.pos.x - L->B.x) * L->sideV.x + (fl.pos.z - L->B.z) * L->sideV.y;
              minGap = std::min(minGap, lat - cl);
              input.inject(Action::Forward, g < 200);
              if (g == 120) shot("hc_rope");
              { double cy = L->cableAt(L->L * 0.5, 1).y; if (std::fabs(lat - cl) < 1.5 && cy > fl.pos.y - fl.fr.cgH - 0.3 && cy < fl.pos.y + 2.0) minGap = -1; }
              if (g == 200) { check(minGap > -0.5, "against the haul rope of " + L->name + ": pushed back or over it, never through (nearest " + std::to_string(minGap) + " m beside it; now " + std::to_string(lat - cl) + " m, " + std::to_string(fl.pos.y - L->cableAt(L->L * 0.5, 1).y) + " m above)"); heli.abort(); next(); }
            } else if (g > 10) next();
            break;
          }
          default:
            if (g == 4) { SL_INFO("[helitest] %s", heliOk ? "PASS" : "FAIL"); running = false; }
        }
      }
      if (T.mode == 3) {
        const HeliFlight& fl = heli.flight;
        if (f == 2) { save.earn(5000); player.setSkisOn(false); double a = heli.home.yaw + PI / 2; player.teleport(heli.home.x + std::sin(a) * 22, heli.home.z + std::cos(a) * 22, a + PI); }
        if (f == 30) shot("hs_pad");
        if (f == 34) { double a = heli.home.yaw + PI; player.teleport(heli.home.x + std::sin(a) * 14, heli.home.z + std::cos(a) * 14, a + PI); }
        if (f == 60) shot("hs_pad_front");
        if (f == 64) { double a = heli.home.yaw - PI / 2; player.teleport(heli.home.x + std::sin(a) * 9, heli.home.z + std::cos(a) * 9, a + PI); }
        if (f == 90) { check(prompt.rfind("Fly the helicopter", 0) == 0, "the pad's prompt ('" + prompt + "')"); shot("hs_prompt"); }
        input.inject(Action::Interact, f == 92 || T.hs == 6);
        if (f == 104) { check(heli.active() && player.mode == PlayerMode::Sit, "aboard, at the controls"); T.hs = 1; T.hsF = f; }
        if (T.hs >= 1) {
          int g = f - T.hsF;
          if (f % 60 == 0) SL_INFO("[helitest] f %d step %d: at (%.0f, %.0f, %.0f) %.0f km/h agl %.1f rpm %.2f %s; '%s'", f, T.hs, fl.pos.x, fl.pos.y, fl.pos.z, fl.speed() * 3.6, fl.agl, heli.rpm, fl.landed ? "landed" : "flying", heli.objective().c_str());
          if (T.hs == 1) {   // the turbine spools up, lift off
            if (g == 60 || g == 150) shot("hs_spool_" + std::to_string(g / 30));
            input.inject(Action::Jump, g > 30);
            if (fl.agl > 30) { check(heli.rpm > 0.95 && !fl.landed, "lifted off"); shot("hs_climb"); input.inject(Action::Jump, false); T.hs = 2; T.hsF = f; }
            else if (g > 900) { check(false, "lifted off"); T.hs = 9; }
          } else if (T.hs == 2) {   // away: to flat open snow up the mountain (the keys steer it there)
            static const glm::dvec2 open = heli.openSpot(300, 1500);
            const double tx = open.x, tz = open.y;
            double d = std::hypot(tx - fl.pos.x, tz - fl.pos.z), err = wrapPi(std::atan2(tx - fl.pos.x, tz - fl.pos.z) - fl.yaw);
            double want = std::min(60.0, std::max(0.0, (d - 3) * 0.2));
            input.inject(Action::Left, err > 0.04); input.inject(Action::Right, err < -0.04);
            input.inject(Action::Forward, std::fabs(err) < 0.6 && fl.speed() < want);
            input.inject(Action::Back, fl.speed() > want + 3);
            if (g == 200) shot("hs_fly");
            if (g == 260) {
              check(fl.speed() > 15, "flying: " + std::to_string(fl.speed() * 3.6) + " km/h");
              check(std::fabs(wrapPi(std::atan2(fl.vel.x, fl.vel.z) - fl.yaw)) < 0.5, "the nose along the flight path");
              shot("hs_fly2");
            }
            if (d < 9 && fl.speed() < 3) { input.releaseInjected(); T.hs = 3; T.hsF = f; }
            else if (g > 3000) { input.releaseInjected(); check(false, "flew to the landing spot"); T.hs = 9; T.hsF = f; }
          } else if (T.hs == 3) {   // slow down, come down
            input.inject(Action::Back, fl.speed() > 2);
            input.inject(Action::Sprint, fl.speed() < 8);
            if (fl.landed) { input.releaseInjected(); double gap = fl.pos.y - fl.fr.cgH - heli.ground(fl.pos.x, fl.pos.z); check(std::fabs(gap) < 0.3, "set down on the snow (skid gap " + std::to_string(gap) + " m)"); T.hs = 4; T.hsF = f; }
            else if (g > 1800) { input.releaseInjected(); SL_INFO("[helitest] no landing here (%s)", heli.objective().c_str()); shot("hs_hover"); T.hs = 9; T.hsF = f; }
            if (g % 240 == 120) shot("hs_descent_" + std::to_string(g / 240));
          } else if (T.hs == 4) {
            if (g == 45) { shot("hs_landed"); T.hs = 6; T.hsF = f; }
          } else if (T.hs == 6) { T.hs = 7; T.hsF = f; }
          else if (T.hs == 7) {
            if (g == 50) { check(!heli.active() && player.mode != PlayerMode::Sit, "got out beside the helicopter"); shot("hs_out"); T.hs = 9; T.hsF = f; }
          } else if (T.hs == 9 && g > 4) { SL_INFO("[helitest] %s", heliOk ? "PASS" : "FAIL"); running = false; }
        }
      }
    }

    // autotest pilot: tuck down the run, steering toward a point 35 m ahead on its line
    if (opt.autotest && run && onPiste && at == AT::Ski && !off("autoin") && !off("buswalk") && !off("dragtest") && !off("fastdrive") && !off("buildtest")) {   // (the way-in, the bus and the button lift test hold the keys themselves)
      size_t best = 0;
      double bd = 1e18;
      for (size_t i = 0; i < run->pts.size(); i++) {
        double d = glm::length(run->pts[i] - dvec2(player.pos.x, player.pos.z));
        if (d < bd) { bd = d; best = i; }
      }
      size_t k = best;
      double along = 0;
      while (k + 1 < run->pts.size() && along < 35) { along += glm::length(run->pts[k + 1] - run->pts[k]); k++; }
      dvec2 tgt = run->pts[k];
      double want = std::atan2(tgt.x - player.pos.x, tgt.y - player.pos.z);
      double err = wrapPi(want - player.heading);
      float steer = float(clamp(err * 2.5, -1, 1));
      double sp = player.speed();
      input.inject(Action::Forward, sp < 20);
      input.inject(Action::Back, sp > 27);
      input.injectMove(player.air ? 0.f : -steer, sp < 20 ? 1.f : 0.f);   // (hands off in the air: A / D after a pop spin)
      if (doorKey >= 0) { input.inject(Action::Forward, doorKey > 0); input.inject(Action::Back, false); input.injectMove(0, doorKey); }
      // (debug: SKI_LEGACY_WEAVE=<seconds>: linked turns left and right; SKI_LEGACY_SEQ=first,step,count: a strip of shots)
      if (const char* e = std::getenv("SKI_LEGACY_WEAVE")) { const double per = std::max(0.5, std::atof(e)); static bool go = false; if (sp > (std::getenv("SKI_LEGACY_WEAVEV") ? std::atof(std::getenv("SKI_LEGACY_WEAVEV")) : 7)) go = true; if (go) { input.injectMove(std::fmod(simTime, per) < per / 2 ? -0.8f : 0.8f, 0.f); input.inject(Action::Forward, false); } }
      // (debug: SKI_LEGACY_STOP=<ski frame>: a hockey stop from there on, no jump)
      static const int stopAt = std::getenv("SKI_LEGACY_STOP") ? std::atoi(std::getenv("SKI_LEGACY_STOP")) : 0;
      if (stopAt > 0 && frame - skiFrame0 >= stopAt) { input.inject(Action::Forward, false); input.inject(Action::Back, true); input.injectMove(0.f, -1.f); }
      // a charged jump half way: crouch for 0.4 s, release to pop (exercises take-off, air and landing)
      int jf = opt.frames / 2, sf = frame - skiFrame0;
      input.inject(Action::Jump, sf >= jf && sf < jf + 24 && !stopAt && !std::getenv("SKI_LEGACY_ALONG"));
      // (debug: SKI_LEGACY_DEBUG=tricktest: A pressed after the pop spins, Shift grabs -> "[autotest] trick: ..." on landing)
      if (off("tricktest") && sf >= jf + 24 && sf < jf + 24 + 90 && player.air) {
        input.inject(Action::Forward, false); input.inject(Action::Back, false);
        input.injectMove(-1.f, 0.f);
        input.inject(Action::Sprint, sf >= jf + 24 + 8);
        if (sf == jf + 24 + 22 && !opt.png.empty()) pendingPng = pngVariant(opt.png, "trick");
        if (sf % 6 == 0) SL_INFO("[autotest] air t=%.2f spin %.0f deg flip %.0f deg grab %.2f '%s'", player.airTime, player.tricks.spin * 57.2958, player.tricks.flip * 57.2958, player.tricks.grab, player.trickName().c_str());
      } else if (off("tricktest")) input.inject(Action::Sprint, false);
    }

    if (opt.autotest && at == AT::Ski) {
      // (debug: SKI_LEGACY_FOOT=<0..1>: on foot instead, walking straight ahead at that much of the stick)
      if (const char* e = std::getenv("SKI_LEGACY_FOOT")) {
        if (frame == skiFrame0 + 2) player.setSkisOn(false);
        input.inject(Action::Forward, false); input.inject(Action::Back, false); input.inject(Action::Jump, false);
        input.injectMove(0.f, float(std::atof(e)));
        // (debug: SKI_LEGACY_FOOTJUMP=<frame>: Space held for a few frames from there)
        if (const char* j = std::getenv("SKI_LEGACY_FOOTJUMP")) { const int d = frame - skiFrame0 - std::atoi(j); if (d >= 0 && d < 6) input.inject(Action::Jump, true); }
      }
      // (debug: _CAMYAW=<rad> the camera round the skier; _TUCK=1 W held, no steering; _CRASHAT=<frame> knocked down there)
      if (const char* e = std::getenv("SKI_LEGACY_CAMYAW")) player.debugCamYaw(std::atof(e));
      if (std::getenv("SKI_LEGACY_TUCK")) { input.inject(Action::Forward, true); input.inject(Action::Back, false); input.inject(Action::Jump, false); input.injectMove(0.f, 1.f); }
      if (const char* e = std::getenv("SKI_LEGACY_CRASHAT")) if (frame - skiFrame0 == std::atoi(e)) { player.knockDown(1, player.vel, 1, false); }
      // (debug: _NPCCAM=gear|plain|ski|idx<n>: the camera beside the nearest walking / skiing person of that sort (the n-th
      // village walker); folk[:fan_kid]: a walking townsperson (of that character). _NPCVIEW=<degrees round the person, 0
      // in front, 90 beside>,<distance>,<height>[,<ski frame the camera stays put from: feet against the ground>])
      if (const char* e = std::getenv("SKI_LEGACY_NPCCAM")) {
        static dvec3 tgt(1e9); static bool have = false; static int fi = -1; static dvec3 fixAt(0), fixEye(0); static bool fixed = false;
        const std::string want = e;
        dvec3 np; double ny = 0, nv = 0; std::string nm;
        bool ok = false;
        if (want.rfind("folk", 0) == 0) ok = folk.debugFind(want.size() > 5 ? want.substr(5) : std::string(), have ? tgt : player.pos, 400, np, ny, nv, fi, nm);
        else ok = npcs.debugFind(want, have ? tgt : player.pos, have ? 4 : 400, np, ny);
        if (ok) {
          if (!have) SL_INFO("[debug] npc camera: found %s at ski frame %d", nm.c_str(), frame - skiFrame0);
          tgt = np; have = true;
          double va = 58.4, vd = 3.05, vh = 1.3; int fx = -1;
          if (const char* v = std::getenv("SKI_LEGACY_NPCVIEW")) std::sscanf(v, "%lf,%lf,%lf,%d", &va, &vd, &vh, &fx);
          const double a = ny + va * PI / 180;
          if (!fixed) { fixAt = tgt + dvec3(0, 0.95, 0); fixEye = tgt + dvec3(std::sin(a) * vd, vh, std::cos(a) * vd); }
          if (fx >= 0 && frame - skiFrame0 >= fx) fixed = true;
          mpShowCam = true; mpShowAt = fixAt; mpShowEye = fixEye;
          if (std::getenv("SKI_LEGACY_NPCLOG")) SL_INFO("[npc] f %d pos %.3f %.3f %.3f yaw %.3f v %.3f", frame - skiFrame0, np.x, np.y, np.z, ny, nv);
        }
      }
      // (debug: _VIEW=<degrees round the skier, 0 behind, 90 from the right>[,distance[,height]]: a camera that holds its
      // side of the skier (about the smoothed direction of travel, so linked turns show against it); _GOTO=x,z,heading
      // at ski frame 5: onto a steeper piste)
      if (const char* e = std::getenv("SKI_LEGACY_CHAR"); e && frame == skiFrame0 + 1) { save.character = e; rig.load(assets, rigColour()); }   // (debug shots: skier_red / skier_blue)
      if (const char* e = std::getenv("SKI_LEGACY_GOTO")) { double x = 0, z = 0, hd = 0; if (frame == skiFrame0 + 5 && std::sscanf(e, "%lf,%lf,%lf", &x, &z, &hd) >= 2) { player.teleport(x, z, hd); SL_INFO("[debug] goto %.0f, %.0f", x, z); } }
      if (const char* e = std::getenv("SKI_LEGACY_ALONG")) {   // (debug, "km/h;x,z;x,z;...": skied along these points)
        static std::vector<dvec2> way; static double kmh = 0; static size_t at = 1;
        if (way.empty()) { kmh = std::atof(e); for (const char* p = std::strchr(e, ';'); p; p = std::strchr(p + 1, ';')) { dvec2 q; if (std::sscanf(p + 1, "%lf,%lf", &q.x, &q.y) == 2) way.push_back(q); } }
        const int f = frame - skiFrame0;
        if (f == 5 && way.size() > 1) player.teleport(way[0].x, way[0].y, std::atan2(way[1].x - way[0].x, way[1].y - way[0].y));
        else if (f > 8 && at < way.size()) {
          const dvec2 d = way[at] - dvec2(player.pos.x, player.pos.z);
          if (glm::length(d) < 5) at++;
          else { const dvec2 v = glm::normalize(d) * (kmh / 3.6); player.vel.x = v.x; player.vel.z = v.y; player.heading = std::atan2(d.x, d.y); }
          if (f % 10 == 0) SL_INFO("[along] f %d at %.1f, %.2f, %.1f: snow %.2f, ground %.2f, %s", f, player.pos.x, player.pos.y, player.pos.z, world.pisteHeight(player.pos.x, player.pos.z), world.height(player.pos.x, player.pos.z), player.air ? "in the air" : player.mode == PlayerMode::Ski ? "on it" : "down");
        }
      }
      if (const char* e = std::getenv("SKI_LEGACY_VIEW")) {
        static double hd = 1e9;
        double yaw = 0, dist = 4.2, hgt = 1.1;
        std::sscanf(e, "%lf,%lf,%lf", &yaw, &dist, &hgt);
        const double v = std::hypot(player.vel.x, player.vel.z);
        const double th = v > 2 ? std::atan2(player.vel.x, player.vel.z) : player.heading;
        if (hd > 1e8) hd = th; else hd += wrapPi(th - hd) * 0.02;
        const double a = hd + PI + yaw * PI / 180;
        mpShowCam = true; mpShowAt = player.pos + dvec3(0, 0.85, 0); mpShowEye = player.pos + dvec3(std::sin(a) * dist, hgt, std::cos(a) * dist);
        if ((frame - skiFrame0) % 60 == 0) SL_INFO("[debug] ski frame %d: %.1f km/h at %.0f, %.0f, %.0f mode %d", frame - skiFrame0, player.speed() * 3.6, player.pos.x, player.pos.y, player.pos.z, int(player.mode));
      }
      if (const char* e = std::getenv("SKI_LEGACY_SEQ")) {
        int a = 0, st = 1, n = 0;
        if (std::sscanf(e, "%d,%d,%d", &a, &st, &n) == 3 && st > 0 && !opt.png.empty() && pendingPng.empty()) {
          const int sq = frame - skiFrame0 - a;
          if (sq >= 0 && sq % st == 0 && sq / st < n) pendingPng = pngVariant(opt.png, ("seq" + std::to_string(sq / st)).c_str());
        }
      }
    }
    static SnowTest snowTest;   // (debug: snowtest, game/snowtest.h)
    if (SnowTest::wanted() && opt.autotest && at == AT::Ski) {
      SnowTest::Env te{frameDt, player, rig, world, scenery, sfx, drags, treeFx};
      if (!snowTest.snowOn) snowTest.snowOn = [&](int k) {   // (the clothes as they come out of a run, a powder run in snowfall, a fall)
        SnowCoat& c = rig.rig.coat;
        c.clear(); rig.coatHeld = true;
        if (k == 1) for (int i = 0; i < 240; i++) c.ski(0.5, 13, 0.12f, 0.15f);
        if (k == 2) { for (int i = 0; i < 240; i++) c.ski(0.5, 13, 0.95f, 0.3f); for (int i = 0; i < 300; i++) c.sky(0.5, 0.8f); }
        if (k == 3) { for (int i = 0; i < 240; i++) c.ski(0.5, 13, 0.2f, 0.15f); c.crash(7); for (int i = 0; i < 40; i++) { for (int b = 0; b < SnowCoat::NB; b++) c.lie(b, 0.05, vec3(float(i) * 0.25f, 0, 0), b == SnowCoat::head ? 0.25 : 0.05, 0.8f); c.lay(); } c.sx = 1; c.sz = -0.2f; }
      };
      snowTest.control(te);
      input.inject(Action::Forward, snowTest.moveY > 0.5f); input.inject(Action::Back, snowTest.moveY < -0.5f); input.inject(Action::Jump, false); input.inject(Action::Sprint, false);
      input.injectMove(-snowTest.moveX, snowTest.moveY);
      if (snowTest.hour >= 0) hour = snowTest.hour;
      if (snowTest.wx) weather.snap(Weather::byId(snowTest.wx));
      if (snowTest.done) at = AT::Done;
    }
    if (opt.autotest && at == AT::Collide) {
      if (phaseFrame == 0) {
        input.releaseInjected();
        // the hotel nearest (62, 34) (village.js; the native village's own: its Grand Hotel, world/village.h): walk at it
        // from the plaza side
        double bd = 1e18;
        const dvec2 hq = world.village().loaded() ? world.village().autotestHotel() : dvec2(62, 34);
        for (const Collider& c : scenery.colliders())
          if (c.r < 0 && c.hw > 3) { double d = std::hypot(c.x - hq.x, c.z - hq.y); if (d < bd) { bd = d; hotel = &c; } }
        if (hotel) {
          dvec2 out = glm::normalize(dvec2(-hotel->x, -hotel->z));
          double R = std::max(hotel->hw, hotel->hd) + 6;
          walkStart = dvec3(hotel->x + out.x * R, 0, hotel->z + out.y * R);
          player.setSkisOn(false);
          player.teleport(walkStart.x, walkStart.z, std::atan2(-out.x, -out.y));
          walkStart = player.pos;
          SL_INFO("[autotest] collision: walking at the hotel at (%.1f, %.1f) (box %.1f x %.1f m) from %.1f m out", hotel->x, hotel->z, 2 * hotel->hw, 2 * hotel->hd, R);
        } else { collideOk = false; SL_WARN("[autotest] collision: no hotel collider"); }
      }
      input.inject(Action::Forward, true);
      input.inject(Action::Sprint, true);
      input.injectMove(0, 1);
    }
    if (opt.autotest && at == AT::Lift) {
      if (phaseFrame == 0) {
        input.releaseInjected();
        liftMoney0 = save.money;
        for (auto& l : lifts.lines()) if (l.gondola && l.hasMid && (!testLine || l.main)) testLine = &l;
        if (off("chairtest")) for (auto& l : lifts.lines()) if (!l.gondola) { testLine = &l; break; }   // (debug: ride a chairlift)
        if (!testLine) for (auto& l : lifts.lines()) if (l.gondola) { testLine = &l; break; }
        if (testLine) {
          // first right to the wheel, past the queue: nobody gets in from there; then to the queue's end (once people stand
          // in it), E, and through the boarding scene like everybody
          queueTest = true;
          player.setSkisOn(true);
          player.teleport(testLine->bottom.x + testLine->dir.x * 4, testLine->bottom.z + testLine->dir.y * 4, std::atan2(testLine->dir.x, testLine->dir.y));
          SL_INFO("[autotest] lift: teleported to the %s valley station (%.1f, %.1f, %.1f)", testLine->name.c_str(), player.pos.x, player.pos.y, player.pos.z);
        } else { liftOk = false; SL_WARN("[autotest] lift: no gondola"); }
      }
      if (testLine && !boarded && phaseFrame == 120) {
        if (boarding.active() || player.mode == PlayerMode::Sit) { chargeOk = false; SL_WARN("[autotest] lift: boarded past the queue"); }
        const int li = int(testLine - lifts.lines().data());
        const double ya = testLine->yaw, cx = testLine->gondola ? -5.2 : -5.9, q = liftCrowd.tail(li, testLine->gondola).y, cz = testLine->gondola ? std::min(q - 2.0, -22.0) : std::max(q + 1.5, 16.0);
        player.teleport(testLine->bottom.x + cx * std::cos(ya) + cz * std::sin(ya), testLine->bottom.z - cx * std::sin(ya) + cz * std::cos(ya), testLine->gondola ? ya : ya + PI);
        SL_INFO("[autotest] lift: at the queue's end (%.1f, %.1f), %.1f m behind the wheel", player.pos.x, player.pos.z, -cz);
      }
      input.inject(Action::Interact, testLine && !boarded && (phaseFrame == 2 || phaseFrame == 126));
      // ride 30 s at line speed, then fast-forward (hold Space, x16) to the mid-station and get off there
      if (boarded && !gotOff) {
        input.inject(Action::Jump, rideT >= 30);
        if (rideT >= 30 && !rideLine.empty() && prompt.rfind("Get off", 0) == 0) input.inject(Action::Interact, true);
      }
    }

    // (Phase 3 autotest) the car: bought at the Autohaus, put on a long road, driven 20 s along its right-hand lane
    DriveInput din;
    static double cockpitHold = -9;   // (debug cockpittest: the steering held, -9: off)
    if (opt.autotest && at == AT::Drive) {
      if (phaseFrame == 0) {
        input.releaseInjected();
        // (Phase 4) a grant, then the Autohaus sale (money goes down by the car's price)
        save.earn(25000);
        int64_t before = save.money;
        testCar = buyCar("car_bmw_x3");
        const CarSpec* bmw = transport.car("car_bmw_x3");
        bool paid = testCar >= 0 && bmw && save.money == before - int64_t(bmw->price);
        chargeOk = chargeOk && heliOk && paid;
        SL_INFO("[autotest] autohaus: bought the BMW X3: $%lld -> $%lld (price $%.0f), garage %zu -> %s", (long long)before, (long long)save.money, bmw ? bmw->price : 0.0,
                save.garage.size(), paid ? "ok" : "FAILED");
        if (testCar < 0) testCar = drive.nearestOwned(player.pos);
        double bestL = 0;
        for (size_t ri = 0; ri < transport.roads.size(); ri++) {
          const Road& r = transport.roads[ri];
          if (r.access || r.depot || r.scenic || r.length < 900) continue;
          if (r.length > bestL) { bestL = r.length; testRoad = int(ri); }
        }
        if (testCar >= 0 && testRoad >= 0) {
          const Road& r = transport.roads[size_t(testRoad)];
          RoadPoint p = roadAt(r, 150);
          auto& e = drive.parked[size_t(testCar)];
          e.x = p.x - p.dz * 1.6; e.z = p.z + p.dx * 1.6; e.yaw = std::atan2(p.dx, p.dz); e.y = world.groundHeight(e.x, e.z, p.y + 1) + 0.03;
          player.setSkisOn(false);
          player.teleport(e.x + std::cos(e.yaw) * 2.6, e.z - std::sin(e.yaw) * 2.6, e.yaw);
          driveStart = dvec3(e.x, e.y, e.z); drivePrev = driveStart;
          SL_INFO("[autotest] drive: %s bought at the Autohaus, on road %d (%.0f m long) at (%.1f, %.1f, %.1f)", e.spec->label.c_str(), testRoad, r.length, e.x, e.y, e.z);
          traffic0.clear();
          for (auto& c : traffic.list) traffic0.push_back(dvec3(c.odo, c.road, c.mode == Traffic::Car::Mode::Road ? 1 : 0));
        } else { driveOk = false; SL_WARN("[autotest] drive: no car / road"); }
      }
      input.inject(Action::Interact, phaseFrame == 2);
      if (drive.active() && testRoad >= 0) {
        // steer toward a point 25 m ahead on the right-hand lane; hold ~80 km/h
        const Road& r = transport.roads[size_t(testRoad)];
        Transport::RoadHit rh = transport.nearestRoad(drive.pos().x, drive.pos().z, 30);
        double s = rh.road == testRoad ? rh.s : 150;
        RoadPoint q = roadAt(r, std::min(r.length, s + 25));
        double tx = q.x - q.dz * 1.6, tz = q.z + q.dx * 1.6;
        double err = wrapPi(std::atan2(tx - drive.pos().x, tz - drive.pos().z) - drive.yaw());
        din.steer = float(clamp(err * 2.2, -1, 1));
        // (as a driver does: no closer than a time gap behind a traffic car in the lane ahead, never into it)
        double want = 22, fx = std::sin(drive.yaw()), fz = std::cos(drive.yaw());
        for (const auto& c : traffic.list) {
          if (c.mode == Traffic::Car::Mode::Gone) continue;
          double dx = c.x - drive.pos().x, dz = c.z - drive.pos().z, ahead = dx * fx + dz * fz, side = std::fabs(dx * fz - dz * fx);
          if (ahead > 0 && ahead < 60 && side < 2.6) want = std::min(want, std::max(0.0, (ahead - 9) * 0.6));
        }
        din.throttle = drive.speed() < want ? 1.f : 0.f;
        din.brake = drive.speed() > want + 4 ? (drive.speed() > want + 10 ? 1.f : 0.5f) : 0.f;
        // (nose against something: back off it, as anyone does, the wheels turned the other way)
        static double held = 0, back = 0;
        if (back > 0) {
          back -= frameDt;
          din.throttle = 0; din.brake = 1; din.steer = -din.steer;
        } else if (want > 5 && drive.speed() < 0.7 && driveT > 4) {
          if ((held += frameDt) > 0.8) {
            const dvec3 p = drive.pos(), n = p + dvec3(fx, 0, fz) * 2.2;
            SL_INFO("[autotest] drive: held up at (%.1f, %.1f) by %s; backing off", p.x, p.z, scenery.treeAt(n.x, n.z, 1.2, true) ? "a tree" : scenery.rockAt(n.x, n.z, 1.2, 0.3) ? "a rock" : "something else");
            held = 0; back = 2.2;
          }
        } else held = 0;
      }
    }

    // fixed-step simulation (edge-triggered inputs are seen by the first tick of the frame)
    double pt0 = perfMs();
    perf.add("frame start (network, menus, the autotest's script)", pt0 - ptFrame);
    if (!paused) acc += frameDt;
    bool first = true;
    while (acc >= STEP) {
      ctl.steer = -input.moveX();
      ctl.front = input.down(Action::Forward) || input.moveY() > 0.5f;
      ctl.back = input.down(Action::Back) || input.down(Action::Brake) || input.moveY() < -0.5f;
      ctl.grab = input.down(Action::Sprint);
      // (no sprinting indoors: the rooms, the Autohaus, the ward; the user's wish, the JS lets you)
      ctl.sprint = input.down(Action::Sprint) && !rooms.inside() && !showroom.inside() && !ward.inside() && !shops.inside();
      ctl.moveX = input.moveX(); ctl.moveY = input.moveY();
      // (furnishing your chalet: these keys are build mode's, game/chalets; they were taken here before it ever saw them)
      const bool furnishing = chalets.building();
      ctl.jumpDown = !furnishing && input.down(Action::Jump);
      ctl.jumpPressed = first && !furnishing && input.takePressed(Action::Jump);
      ctl.jumpReleased = first && input.takeReleased(Action::Jump);
      // (Phase 5) held on the grid during a race's countdown, waiting for the rescue; the virtual mouse takes the left
      // stick in build mode
      ctl.frozen = races.frozen() || heli.waiting() || ward.inBed() || shopRoom.busy() || chalets.busy();
      if (chalets.vmouse()) { ctl.moveX = ctl.moveY = 0; ctl.steer = 0; ctl.front = ctl.back = false; }
      // (weather: a blizzard's gusts push the skis a little, sky.js weatherFx)
      if (player.mode == PlayerMode::Ski && !player.air && weather.wind > 0.01) { player.vel.x += weather.gustX * STEP; player.vel.z += weather.gustZ * STEP; }
      if (boarding.active()) {
        if (boarding.boarding() && ((boarding.shared() && !mpLift.wait) || player.mode == PlayerMode::Fall || rideKind != Ride::None || rooms.inside() || heli.riding())) boarding.stop();
        else if (boarding.onFoot() && std::hypot(ctl.moveX, ctl.moveY) > 0.4) boarding.takeOver();
        else if (boarding.boarding() && player.airborne()) { PlayerControls down = ctl; down.frozen = true; player.fixedUpdate(STEP, down); }   // (still in a jump: down first)
        else boarding.step(STEP);
      } else if (drags.active()) {
        if (player.mode == PlayerMode::Fall || rideKind != Ride::None || rooms.inside() || heli.riding() || !player.skisOn) drags.stop();
        else drags.step(STEP, player);
      } else if (shopRoom.leading()) {   // (onto the podium in front of the mirror)
        shopRoom.step(STEP);
      } else {
        solids.on = !rooms.inside() && !showroom.inside() && !ward.inside() && !shops.inside();
        solids.floorsOn = player.mode == PlayerMode::Walk;
        if (solids.on) solids.update(player.pos);
        player.fixedUpdate(STEP, ctl);
        shops.step();
      }
      if (rideKind == Ride::Car) {
        DriveInput di = din;
        if (!opt.autotest || at != AT::Drive) {
          di.throttle = (input.down(Action::Forward) || input.down(Action::Sprint) || input.moveY() > 0.5f) ? 1.f : 0.f;
          di.brake = (input.down(Action::Back) || input.down(Action::Brake) || input.moveY() < -0.5f) ? 1.f : 0.f;
          di.steer = -input.moveX();
        }
        if (cockpitHold > -5) { di.throttle = 0; di.brake = 0; di.steer = float(cockpitHold); }   // (debug cockpittest: parked, the wheel as asked)
        if (railPush) di.throttle = 1;   // (debug railtest)
        di.handbrake = input.down(Action::Jump);
        if (werk.servicing()) { di.throttle = 0; di.brake = 1; di.handbrake = true; }   // (the car is held while it is repaired)
        di.lookBack = input.down(Action::LookBack);
        di.horn = input.down(Action::Horn);
        drive.fixedUpdate(STEP, di, simTime);
      } else drive.fixedUpdate(STEP, DriveInput{}, simTime);
      acc -= STEP;
      simTime += STEP;
      first = false;
    }
    perf.add("sim (120 Hz physics)", perfMs() - pt0);
    PlayerFrameControls fc;
    // (a passenger in another player's car: carride.js, the view key toggles first person / chase as on any seat)
    fc.toggleView = (rideKind != Ride::None && rideKind != Ride::Passenger) || heli.active() || chalets.building() ? false : input.takePressed(Action::View);   // (the helicopter takes the key itself)
    static bool inRoom = false;   // (out of a room again: seen the way you had it before)
    static Player::View viewOutside = Player::View::Third;
    if (rooms.inside() != inRoom) { inRoom = rooms.inside(); if (inRoom) viewOutside = player.view; else player.view = viewOutside; }
    if (shops.inside()) { fc.toggleView = false; player.view = Player::View::First; }
    if (rooms.inside()) {   // (no third person in a room; the ski shop is walked as your own skier, seen from behind)
      fc.toggleView = false;
      const bool shop = rooms.room() == Interiors::Room::Shop;
      player.view = shop ? Player::View::Third : Player::View::First;
      if (shop) fc.wheel = 0;
    }
    if ((rideKind == Ride::Bus || rideKind == Ride::Rail || rideKind == Ride::Express) && input.takePressed(Action::View)) {
      // (express.js VIEWS: R goes round the window seat, the chase camera, the camera beside the line; walking about: your
      // eyes / the orbit round you. The Wolkenspitzbahn and the bus: seat / outside)
      if (rideKind == Ride::Express && express.walking()) walkToggle = true;
      else if (rideKind == Ride::Express) { trainView = (trainView + 1) % 3; seatView = trainView == 0; rideCamReady = false; }
      else { seatView = !seatView; rideCamReady = false; }
    }
    fc.toggleSkis = input.takePressed(Action::Skis);
    if (fc.toggleSkis && rideKind == Ride::Car && drive.nextScreen()) fc.toggleSkis = false;   // (at the wheel the key turns the pages of the car's screen)
    if (rideKind != Ride::None || trainStep.on || trainOff.on) fc.toggleSkis = false;   // (Dec 30 2026, the user: never in the train, nor on the way into it or out; the bus and the cars alike)
    fc.lookX = paused ? 0 : input.lookX(); fc.lookY = paused ? 0 : input.lookY(); fc.wheel = input.wheel();
    if (const char* e = std::getenv("SKI_LEGACY_LOOKLOG"); e && ev.mouseDX != 0) SL_INFO("[look] mouse %.0f -> look %.1f, paused %d, view %d, mode %d", ev.mouseDX, input.lookX(), int(paused), int(player.view), int(player.mode));
    fc.now = opt.autotest ? simTime : now; fc.lastLook = opt.autotest ? -1e9 : input.lastLookTime();
    fc.fovSetting = fovSetting; fc.camShake = save.settingOn("camShake"); fc.aspect = float(renderer.width()) / float(std::max(1, renderer.height()));
    player.frameUpdate(frameDt, acc / STEP, fc, ctl);
    if (started && !paused && !races.active()) roadHits.vehicles(frameDt, busBoxes);

    // main.js: you get up after the first wipeout; the second within 3 min (no lift ride between) calls the rescue. A fall
    // that takes a ski off counts whatever the speed, and the 3 min stand still while you lie there and fetch it
    if (player.mode != PlayerMode::Fall) struck = false;
    if (strikes > 0 && (player.mode == PlayerMode::Fall || player.missingSki() || player.changing())) lastStrikeAt += frameDt;
    auto wipeout = [&]() {
      if (struck || races.active() || heli.rescuing() || rooms.inside()) return;   // (a race session owns its wipeouts: session.js)
      struck = true;
      if (simTime - lastStrikeAt > 180) strikes = 0;
      lastStrikeAt = simTime;
      if (opt.autotest && !off("striketest")) { flash("Wipeout", Hud::Flash::Bad); return; }
      if (++strikes < 2) { flash("Wipeout \xC2\xB7 one more and the rescue helicopter comes", Hud::Flash::Bad); return; }
      // (main.js: heli.rescueMe at once, you stay down where you fell; else the old fade to the medical centre)
      strikes = 0; flash("Wipeout \xC2\xB7 the rescue helicopter is on its way", Hud::Flash::Bad);
      if (rideKind != Ride::None || !heli.rescueMe(false)) rescueAt = simTime + 4;
    };
    for (const PlayerEvent& e : player.events) {
      switch (e.type) {
        case PlayerEvent::Type::Crash: {
          nCrash++; audio.play("crash", 1); shakeAmt = std::max(shakeAmt, 0.9); fxHit = 1; input.rumble(*plat, 0.9f * e.amount, 0.6f * e.amount, 400);
          oddJobs.onCrash();
          wipeout();
          break;
        }
        case PlayerEvent::Type::Bump: audio.play("thud", e.amount * 0.6f); input.rumble(*plat, 0.4f * e.amount, 0.3f, 150); break;
        case PlayerEvent::Type::Land: nLand++; if (opt.autotest) SL_INFO("[autotest] landing (impact %.2f)", e.amount); audio.play("land", e.amount); shakeAmt = std::max(shakeAmt, 0.3 + 0.6 * e.amount); if (e.amount > 0.6f) fxFlash = 0.35 * e.amount; input.rumble(*plat, 0.3f + 0.6f * e.amount, 0.2f, 120); break;
        case PlayerEvent::Type::Spin: audio.play("spin", e.amount); break;
        case PlayerEvent::Type::Trick: {
          // (player.js reportTrick -> raceHud.trick: the trick's name, its points and how it was landed)
          const TrickResult& tr = player.lastTrick;
          if (e.amount > 0) audio.play("trick", e.amount);
          bool bailed = tr.landed == TrickResult::Landed::Crash;
          std::string line = tr.name + (bailed ? " \xC2\xB7 Bailed" : " \xC2\xB7 +" + std::to_string(tr.points) + (tr.landed == TrickResult::Landed::Sketchy ? " \xC2\xB7 Sketchy" : " \xC2\xB7 Clean"));
          if (!bailed) hud.trick(tr.name, simTime);
          popups.trick(tr.name, tr.points, tr.total, 2, simTime);   // (the HUD shows the name; the popups only count it)
          if (opt.autotest) SL_INFO("[autotest] trick: %s", line.c_str());
          break;
        }
        case PlayerEvent::Type::Pop: if (opt.autotest) SL_INFO("[autotest] pop (charge %.2f) at %.1f km/h", e.amount, player.speed() * 3.6); audio.play("pop", e.amount); input.rumble(*plat, 0.1f, 0.2f + 0.4f * e.amount, 60); break;
        case PlayerEvent::Type::Step: audio.play("step", e.amount); break;
        case PlayerEvent::Type::TooSteep: toast = "Too steep to walk up - take a lift"; toastUntil = simTime + 2.5; break;
        case PlayerEvent::Type::SkisOn: toast = "Skis on"; toastUntil = simTime + 1.2; break;
        case PlayerEvent::Type::SkisOff: toast = "Skis off"; toastUntil = simTime + 1.2; break;
        case PlayerEvent::Type::SkisMoving: toast = "Stop first to take your skis off"; toastUntil = simTime + 1.8; break;
        case PlayerEvent::Type::SkiClick: audio.play("pop", 0.35f); input.rumble(*plat, 0.12f, 0.2f, 50); break;   // (a binding, opened with the pole or stepped into)
        case PlayerEvent::Type::SkiGone: audio.play("pop", 0.9f); input.rumble(*plat, 0.5f, 0.3f, 90); if (player.mode == PlayerMode::Fall) wipeout(); break;   // (a binding opened)
        case PlayerEvent::Type::SkiMissing:
          toast = player.skiOut[0] && player.skiOut[1] ? "Your skis came off - fetch them" : "One ski came off - fetch it"; toastUntil = simTime + 3; break;
        default: break;
      }
    }
    player.events.clear();
    maxSpeed = std::max(maxSpeed, player.speed());
    // (Phase 5) getting hit by a vehicle at 45+ km/h: the rescue at once (vehiclehits.js); the rescue helicopter instead of the fade
    if (started && !races.active()) {
      RoadHits::Hit h = roadHits.takeHit();
      if (h.pending && h.rescue && !heli.rescuing() && rescueAt < 0) { strikes = 0; if (rideKind != Ride::None || !heli.rescueMe(true)) rescueAt = simTime + 3;   /* (hit by a vehicle: not your fault, no fee) */ flash("Hit by a " + h.what + " at " + std::to_string(h.kmh) + " km/h \xC2\xB7 the mountain rescue is on its way", Hud::Flash::Bad); }
    }
    if (opt.autotest && at == AT::Ski && off("striketest")) {
      // (debug: two strikes, whatever the crash: a terribly hard first one, and nobody comes; a light second one, and the
      // helicopter does)
      static struct { int n = 0, t = 0, bad = 0; } K;
      auto check = [&](bool ok, const char* what) { SL_INFO("[striketest] %s -> %s", what, ok ? "ok" : "BAD"); K.bad += !ok; };
      const bool up = player.mode != PlayerMode::Fall && player.mode != PlayerMode::Sit && !player.changing();   // (a ski may still lie in the snow: that counts too)
      K.t++;
      if (K.n == 0 && K.t > 40 && up) { const dvec3 f(std::sin(player.heading), 0, std::cos(player.heading)); player.knockDown(1, f * 46.0 + dvec3(0, 3, 0), 1, true); K.n = 1; K.t = 0; }
      else if (K.n == 1 && K.t == 400) { check(strikes == 1 && !heli.rescuing() && rescueAt < 0, "a first crash at 166 km/h: you get up, no helicopter"); K.n = 2; K.t = 0; }
      else if (K.n == 2 && up) { player.knockDown(-1, player.vel + dvec3(1, 1, 0), 2, true); K.n = 3; K.t = 0; }
      else if (K.n == 2 && K.t > 2400) { check(false, "never got up after the first crash"); K.n = 4; }
      else if (K.n == 3 && K.t == 30) { check(heli.rescuing() || rescueAt > 0, "the second crash, a light one: the helicopter comes"); K.n = 4; }
      if (K.n == 4) { SL_INFO("[striketest] done, %d bad", K.bad); running = false; }
    }
    const bool dbgDown = opt.autotest && std::getenv("SKI_LEGACY_CRASHAT") && frame - skiFrame0 > std::atoi(std::getenv("SKI_LEGACY_CRASHAT"));
    if (dbgDown && player.mode == PlayerMode::Fall) {   // (debug: staying down where you fell)
      if (player.fall.state == FallState::State::Lie) player.fall.lieT = std::min(player.fall.lieT, 0.1);
      if (player.fall.state == FallState::State::GetUp) { player.fall.state = FallState::State::Lie; player.fall.getUp = 0; player.fall.lieT = 0; player.fall.roll = player.fall.rollRest; }
    }
    if (rescueAt > 0 && simTime >= rescueAt) {
      rescueAt = -1;
      if (!races.active() && !heli.rescuing()) doRescue();
    }
    // (Phase 5) the gameplay systems' frame
    pc.now = simTime;
    pc.driving = rideKind == Ride::Car;
    pc.riding = rideKind == Ride::Bus || rideKind == Ride::Rail || rideKind == Ride::Express || (player.mode == PlayerMode::Sit && !heli.riding() && !ward.seated());
    if (started && !rescueResumed) { rescueResumed = true; if (!opt.autotest && !mp.active()) heli.rescue.resume(); }   // (a rescue under way when you left: rescue.js resume)
    pt0 = perfMs();
    if (started && !paused) {
      weather.update(frameDt);
      renderer.gameTime += frameDt;
      {   // (user, Dec 25 2026: "in the forest sometimes misty, sometimes sunny, sometimes snowing") banks of mist and
          // showers drift over the mountain; among the trees and in the lanes you ski into them and out again
        static double airT = 0;
        airT += frameDt;
        const CorridorHit ch = world.corridorAt(player.pos.x, player.pos.z);
        const bool out = player.pos.y > -80 && !rooms.inside() && !races.active() && rideKind != Ride::Car;
        const double lane = ch.any && ch.d < 60 ? 1 - smoothstep(17.0, 26.0, ch.w) : 0.35, high = smoothstep(20.0, 90.0, player.pos.y), calm = 1 - std::max(weather.snow, weather.mist > 0.4 ? weather.mist : 0.0);
        const double px = player.pos.x + airT * 1.6, pz = player.pos.z + airT * 0.7;
        const double a = airNoise.noise(px * 0.0021, pz * 0.0021), b = airNoise.noise(px * 0.0017 + 40.3, pz * 0.0017 - 17.9);
        const double wm = out ? 0.92 * lane * high * calm * smoothstep(0.18, 0.5, a) : 0, ws = out ? 0.42 * lane * high * calm * smoothstep(0.25, 0.55, b) : 0;
        const double k = 1 - std::exp(-frameDt * 0.22);
        weather.localMist += (wm - weather.localMist) * k; weather.localSnow += (ws - weather.localSnow) * k;
      }
      { HitchScope hs(hitch, "races"); races.update(frameDt); }
      { HitchScope hs(hitch, "jobs"); oddJobs.update(frameDt); }
      if (mp.active()) {   // (main.js rememberSpot) your last outdoor spot on foot / on skis: back there at your next login
        static double mpSpotT = 0;
        if ((mpSpotT -= frameDt) <= 0) {
          mpSpotT = 1;
          if (rideKind == Ride::None && !rooms.inside() && !races.active() && !heli.riding() && !player.air &&
              (player.mode == PlayerMode::Walk || player.mode == PlayerMode::Ski) && std::fabs(player.pos.x) < 12000 && std::fabs(player.pos.z) < 12000) {
            auto r2 = [](double v) { return std::round(v * 100) / 100; };
            save.data("pos") = {{"x", r2(player.pos.x)}, {"z", r2(player.pos.z)}, {"y", r2(player.pos.y)}, {"h", r2(wrapPi(player.heading))}, {"skis", player.mode == PlayerMode::Ski && player.skisOn}};
          }
        }
      }
      roadHits.people();
      { HitchScope hs(hitch, "heli"); heli.update(frameDt, !menus.isOpen() && !tmap.isOpen()); }
      ward.update(frameDt, !menus.isOpen() && !tmap.isOpen());
      shopRoom.update(frameDt);
      werk.update(frameDt);
      if (opt.autotest && at == AT::Ski && off("fpview")) if (const char* e = std::getenv("SKI_LEGACY_FPPITCH")) {   // (debug: looking down at yourself on skis; the head turned too)
        player.debugLookPitch(std::atof(e));
        if (const char* y = std::getenv("SKI_LEGACY_FPYAW")) player.debugLookYaw(std::atof(y));
      }
      rooms.chaletStep(frameDt);
      if (outfitShop.isOpen() && !menus.customOpen("shop")) outfitShop.close();
      if (races.active() && oddJobs.active()) oddJobs.drop();
      if (input.takePressed(Action::Duty) && oddJobs.onDuty()) oddJobs.endTaxi("Shift ended");
    }
    // (inside a room with windows the world goes on round the house: window_view)
    const dvec3 worldPos = windows.live() && rooms.inside() ? windows.focus() : player.pos;
    folk.setPlayer(worldPos);
    if (aiOn) { HitchScope hs(hitch, "townsfolk"); folk.update(paused ? 0 : frameDt, viewCam.pos, light.night, &scenery); }
    npcs.off = !aiOn;
    if (!aiOn) liftCrowd.clear();
    else {
      const LiftLine* pl = lifts.riding() ? lifts.rideLine() : boarding.boarding() ? boarding.line() : nullptr;
      liftCrowd.update(paused ? 0 : frameDt, lifts, world, viewCam.pos, light.night, pl ? int(pl - lifts.lines().data()) : -1, lifts.riding() ? int(lifts.rideIdx()) : boarding.car(),
                       lifts.riding() && lifts.rideSeat() >= 0 ? lifts.rideSeat() : pl ? pl->preferredSeat() : -1);
    }
    npcs.scenery = &scenery; npcs.solids = &solids; npcs.playerVel = player.vel; npcs.bump = {};
    npcs.playerSkis = player.mode == PlayerMode::Ski && !player.air && rideKind == Ride::None && !opt.autotest;
    if (opt.autotest && (off("bumptest") || off("hittest"))) npcs.playerSkis = player.mode == PlayerMode::Ski;
    if (opt.autotest && at == AT::Ski && off("roadride")) { roadRide(world, transport); std::fflush(stdout); std::exit(0); }   // (debug: how smooth the roads are to drive on)
    if (opt.autotest && at == AT::Ski && frame > 40 && off("rescuesim")) { rescueTest(npcs, botRescue); std::fflush(stdout); std::exit(0); }
    if (opt.autotest && at == AT::Ski && off("softtest")) { softTest(player, world, edges); std::fflush(stdout); std::exit(0); }
    if (opt.autotest && at == AT::Ski && off("towtest") && !drive.parked.empty()) {   // (debug: a badly damaged car of yours, left on the road: towed, repaired, paid)
      static int step = 0; static double t0 = 0; static size_t k = 0;
      Drive::Parked& e = drive.parked[k];
      const auto say = [&](const char* what) { SL_INFO("[towtest] %s: %s at (%.1f, %.1f), damage %.0f, bay %.1f m away, money %lld, message '%s'", what, e.spec->label.c_str(), e.x, e.z, e.damage, std::hypot(e.x - 77.47, e.z - 104.36), (long long)save.money, toast.c_str()); };
      if (step == 0) {
        for (size_t i = 0; i < drive.parked.size(); i++) if (!drive.parked[i].owned && drive.parked[i].spec) { k = i; break; }
        Drive::Parked& c = drive.parked[k];
        const RoadPoint p = roadAt(transport.roads[0], 260);
        c.owned = true; c.plate = "TOW 1"; c.damage = 55; const double sd = std::getenv("SKI_LEGACY_TOWSIDE") ? std::atof(std::getenv("SKI_LEGACY_TOWSIDE")) : 1;   // (1: on the wrong side of the road, -1: on its own)
        c.x = p.x + p.dz * 1.6 * sd; c.z = p.z - p.dx * 1.6 * sd; c.y = world.groundHeight(c.x, c.z, 1e9); c.yaw = std::atan2(p.dx, p.dz);
        player.setSkisOn(false); t0 = simTime; step = 1;
        if (std::getenv("SKI_LEGACY_TOWLONG")) { player.teleport(c.x - p.dz * 13 * sd, c.z + p.dx * 13 * sd, std::atan2(p.dz * sd, -p.dx * sd)); step = 5; }   // (from the other side of the road, the whole job)
        else player.teleport(c.x + 4, c.z + 4, 0);
        SL_INFO("[towtest] left on the road at (%.1f, %.1f)", c.x, c.z);
      } else if (step == 1 && simTime > t0 + 8) { say("beside it for 8 s"); player.teleport(e.x + 90, e.z + 500, 0); t0 = simTime; step = 2; }
      else if (step == 2 && simTime > t0 + 9) { say("away for 9 s"); std::fflush(stdout); std::exit(0); }
      else if (step == 5) {
        static double told = 0;
        if (simTime > told + 5) { told = simTime; say(towTruck.on() ? "the truck is there" : "no truck"); if (towTruck.on()) SL_INFO("[towtest]   truck at (%.1f, %.1f)", towTruck.x, towTruck.z);
          static int shot = 0; static const dvec3 from(e.x, e.y, e.z), to(player.pos), eye = dvec3(from.x + (to.x - from.x) * 0.72 - (to.z - from.z) * 0.3, std::max(from.y, world.groundHeight(to.x, to.z, 1e9)) + 2.6, from.z + (to.z - from.z) * 0.72 + (to.x - from.x) * 0.3);
          const dvec3 see = towTruck.on() && std::hypot(towTruck.x - from.x, towTruck.z - from.z) < 30 ? glm::mix(from, dvec3(towTruck.x, from.y, towTruck.z), 0.5) : from;
          mpShowCam = true; mpShowAt = see + dvec3(0, 1, 0); mpShowEye = eye;
          if (!opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, ("t" + std::to_string(shot++)).c_str());
        }
        if (e.damage < 1 || simTime > t0 + 170) { say("end"); std::fflush(stdout); std::exit(0); }
      }
    }
    if (opt.autotest && at == AT::Ski && off("gotest")) { goTest(player, world); std::fflush(stdout); std::exit(0); }   // (debug: does forward always get you going on skis)
    if (opt.autotest && at == AT::Ski && off("exittest")) {
      drive.around.clear(); chalets.fillColliders(drive.around); werk.fillColliders(drive.around); showroom.fillColliders(drive.around, dvec3(-90, 0, 33));
      exitTest(drive, scenery); std::fflush(stdout); std::exit(0);
    }
    if (opt.autotest && at == AT::Ski && off("speedtest")) {   // (debug: does the picture shake when you drive fast)
      speedTest(drive, world, transport, [&](const dvec3& p, double yaw) {
        if (drive.active()) { drive.stopNow(); dvec3 ex; if (!drive.exit(ex)) drive.wreckOut(ex); }
        const char* car = std::getenv("SKI_LEGACY_RAILCAR");
        const int idx = drive.debugCar(car ? car : "car_audi_rs6");
        if (idx < 0) return false;
        Drive::Parked& e = drive.parked[size_t(idx)];
        drive.repair(idx);
        e.wrecked = e.wreckPose = false; e.svx = e.svz = e.sw = 0; e.x = p.x; e.y = p.y; e.z = p.z; e.yaw = yaw;
        return drive.enter(idx);
      });
      std::fflush(stdout); std::exit(0);
    }
    static FastDrive fastDrive;
    static const bool fastDriving = off("fastdrive");   // (debug: the same in the real game, the picture as it is shown)
    if (fastDriving && opt.autotest && at == AT::Ski && running) {
      DriveInput want;
      running = fastDrive.press(drive, world, transport, [&](const dvec3& p, double yaw) {
        const char* car = std::getenv("SKI_LEGACY_RAILCAR");
        const int idx = drive.debugCar(car ? car : "car_audi_rs6");
        if (idx < 0) return false;
        Drive::Parked& e = drive.parked[size_t(idx)];
        e.x = p.x; e.y = p.y; e.z = p.z; e.yaw = yaw;
        if (!drive.enter(idx)) return false;
        rideKind = Ride::Car; player.setSkisOn(false);
        dvec3 sp, sf; drive.seat(sp, sf); player.sitOn(sp, sf);
        return true;
      }, want);
      input.injectMove(-want.steer, 0); input.inject(Action::Forward, want.throttle > 0.5f); input.inject(Action::Back, want.brake > 0.5f);
      traffic.clearNear(drive.pos(), 160, 60);
    }
    if (opt.autotest && at == AT::Ski && off("trafsim")) {   // (debug: the NPC cars alone, five minutes each round eight junctions: does one ever jump, spin on the spot, or appear in view)
      int jumps = 0, spins = 0, pops = 0, turns = 0; double worstLat = 0, tight = 1e9;
      std::vector<Obb> none;
      const size_t nj = transport.junctions.size();
      for (size_t ri = 0; ri < transport.roads.size(); ri++) {   // (kinks no car can drive round: the centre line's radius over 6 m, under 9 m)
        const Road& r = transport.roads[ri];
        double lastS = -100;
        for (double s = 4; s < r.length - 4; s += 1) {
          const RoadPoint A = roadAt(r, s - 3), B = roadAt(r, s), C = roadAt(r, s + 3);
          const double t1 = std::atan2(B.x - A.x, B.z - A.z), t2 = std::atan2(C.x - B.x, C.z - B.z), dt2 = std::fabs(wrapPi(t2 - t1));
          if (dt2 > 3 / 9.0 && s > lastS + 15) { SL_INFO("[trafsim] KINK: road %zu%s%s at %.0f of %.0f m (%.0f, %.0f): radius %.1f m", ri, r.access ? " access" : "", r.scenic ? " scenic" : "", s, r.length, B.x, B.z, 3 / dt2); lastS = s; }
        }
      }
      for (size_t k = 0; k < 8 && nj; k++) {
        const dvec2 j = transport.junctions[k * std::max<size_t>(1, nj / 8) % nj];
        Camera c2 = cam; c2.pos = dvec3(j.x + 25, world.height(j.x, j.y) + 8, j.y + 25);
        const dvec3 me = c2.pos;
        struct Was { double x = 0, z = 0, yaw = 0; int mode = -1, road = -1; };
        std::vector<Was> was(traffic.list.size());
        for (int i = 0; i < 9000; i++) {
          const double h = 1 / 30.0;
          traffic.update(h, me, nullptr, none, c2);
          for (size_t q = 0; q < traffic.list.size(); q++) {
            const auto& c = traffic.list[q];
            Was& w = was[q];
            const bool road = c.mode == Traffic::Car::Mode::Road, near = std::hypot(c.x - me.x, c.z - me.z) < 140;
            if (i > 60 && road && near && w.mode == int(c.mode)) {
              const double ds = std::hypot(c.x - w.x, c.z - w.z), dy = std::fabs(wrapPi(c.yaw - w.yaw));
              if (ds > std::max(c.v, 1.0) * h * 1.6 + 0.12) { if (jumps++ < 12) SL_INFO("[trafsim] JUMP: car %zu %.2f m in a frame at %.1f m/s (%.0f, %.0f), road %d -> %d", q, ds, c.v, c.x, c.z, w.road, c.road); }
              if (dy > 0.02 && ds < 0.01) { if (spins++ < 12) SL_INFO("[trafsim] SPIN: car %zu turns %.1f deg standing at (%.0f, %.0f)", q, dy * 57.3, c.x, c.z); }
              if (dy > 0.002 && ds > 0.02) { if (ds / dy < 4.6) { static int nT = 0; if (nT++ < 25) SL_INFO("[trafsim] tight: car %zu %.1f m radius at %.1f m/s (%.0f, %.0f) road %d, legs %zu at %zu%s%s, off %.2f", q, ds / dy, c.v, c.x, c.z, c.road, c.legs.size(), c.legI, c.legPark ? " parking" : "", c.legI < c.legs.size() && c.legs[c.legI].rev ? " reversing" : "", c.off); } tight = std::min(tight, ds / dy); }
              worstLat = std::max(worstLat, c.v * dy / h);
              if (w.road != c.road) turns++;
            }
            if (i > 60 && road && w.mode == int(Traffic::Car::Mode::Gone) && near) { const dvec2 d(c.x - me.x, c.z - me.z); const dvec3 f = dvec3(c2.forward()); if (glm::length(d) < 40 || (d.x * f.x + d.y * f.z) / glm::length(d) > 0) pops++; }
            w = {c.x, c.z, c.yaw, int(c.mode), c.road};
          }
        }
      }
      SL_INFO("[trafsim] 8 junctions, 40 minutes: %d turned into another road, %d jumps, %d spins on the spot, %d appeared in view; tightest curve %.1f m, hardest %.1f m/s2 -> %s", turns, jumps, spins, pops, tight, worstLat,
              turns > 0 && !jumps && !spins && !pops && tight > 3 && worstLat < 6 ? "PASS" : "FAIL");
      std::fflush(stdout); std::exit(0);
    }
    if (opt.autotest && at == AT::Ski && off("npcsim")) {   // (debug: the bots alone, ten minutes of skiing round spots on six runs, as fast as it goes: how often do they fall, and why)
      const auto& cs = npcs.paths();
      double fell = 0, secs = 0;
      for (int k = 0; k < 6 && !cs.empty(); k++) {
        const auto& pts = cs[size_t(k) * 7 % cs.size()];
        const dvec2 q = pts[pts.size() / 2];
        const dvec3 me(q.x, world.height(q.x, q.y), q.y);
        const int f0 = npcs.fallen, t0 = npcs.hitTree, s0 = npcs.hitSkier;
        for (int i = 0; i < 3000; i++) npcs.update(1 / 30.0, me + dvec3(0, BodyLog::on() ? 12 : 60, 0), me, 1);
        SL_INFO("[npcsim] at (%.0f, %.0f): %zu skiers, 100 s: %d fell (%d into a tree, %d into each other), hardest turn %.1f m/s2", q.x, q.y, npcs.skiers(), npcs.fallen - f0, npcs.hitTree - t0, npcs.hitSkier - s0, npcs.worstLat);
        fell += npcs.fallen - f0; secs += 100;
      }
      SL_INFO("[npcsim] %.0f falls in %.0f s -> %s", fell, secs, fell <= secs / 40 ? "PASS" : "FAIL");
      // (and you, straight into one of them at 40 km/h: both of you go down, it gets up again)
      dvec3 np; double nh = 0;
      for (size_t i = 0; i < npcs.skiers(); i++) {
        if (!npcs.debugSkier(i, np, nh)) break;
        npcs.playerSkis = true; npcs.playerVel = dvec3(-std::sin(nh), 0, -std::cos(nh)) * 11.0; npcs.bump = {};
        const int f0 = npcs.fallen;
        npcs.update(1 / 60.0, np, np, 1);
        const bool hit = npcs.bump.on, down = npcs.fallen > f0;
        const double sp = npcs.bump.speed;
        npcs.playerSkis = false; npcs.playerVel = dvec3(0);
        if (!hit) continue;
        for (int k = 0; k < 360; k++) npcs.update(1 / 60.0, np + dvec3(0, 60, 0), np, 1);
        dvec3 n2; double h2 = 0;
        const bool on = npcs.debugSkier(i, n2, h2);
        SL_INFO("[npcsim] you into skier %zu at %.1f m/s: it fell %s, 6 s later it is %.1f m further -> %s", i, sp, down ? "yes" : "no", on ? glm::length(n2 - np) : 0.0, down ? "PASS" : "FAIL");
        break;
      }
      if (BodyLog::on()) BodyLog::report();
      std::fflush(stdout); std::exit(0);
    }
    { HitchScope hs(hitch, "npcs"); npcs.update(paused ? 0 : frameDt, worldPos, viewCam.pos, 1 - light.night); }
    if (npcs.bump.on) player.bumped(npcs.bump.push, npcs.bump.speed);   // (you ran into another skier)
    if (mp.active()) {   // (online: another player and you)
      const bool free = started && !rooms.inside() && !shops.inside() && !races.active() && rideKind == Ride::None && !boarding.active() && !drags.active() && !heli.active() && !heli.riding() && !heli.rescuing() && (player.mode == PlayerMode::Ski || player.mode == PlayerMode::Walk);
      if (const auto h = mpContact.step(mp, player.pos, player.vel, free, frameDt); h.on) { SL_INFO("mp: player %d and you ran into each other at %.0f km/h", h.pid, h.speed * 3.6); player.met(h.push, h.speed); }
    } else mpContact.clear();
    if (npcs.off) botRescue.clear(); else botRescue.update(paused ? 0 : frameDt, worldPos);   // (the helicopter for whom you hit at over 100 km/h)
    perf.add("gameplay (races, jobs, people)", perfMs() - pt0);
    // the career (economy.js stats): top speed, distance skied
    if (started && player.mode == PlayerMode::Ski) {
      static double lastDist = player.distance;
      double dd = player.distance - lastDist;
      if (dd > 0 && dd < 50) save.stats.distance += dd;
      lastDist = player.distance;
      // (bests.js: a new top speed, the longest jump, the biggest air, distance milestones: one card each, a soft chime)
      if (popups.updateBests(frameDt, player.mode == PlayerMode::Ski && rideKind == Ride::None, player.speed(), player.air, player.airTime, player.pos,
                             player.lastTrick.landed == TrickResult::Landed::Crash, save, races.active(), simTime)) audio.play("gate");
      if (player.speed() > save.stats.topSpeed && player.speed() < 70) save.stats.topSpeed = player.speed();
    }

    // lifts: move the cars first, then seat the rider on the updated car (no lag); the boarding prompt
    lifts.timeScale = player.mode == PlayerMode::Sit && !paused && input.down(Action::Jump) && !heli.riding() && !ward.seated() ? 16 : 1;   // hold Space: x16 (Space climbs in the helicopter)
    lifts.update(paused ? 0 : frameDt, worldPos);
    drags.update(paused ? 0 : frameDt, worldPos);
    if (opt.autotest) promptShown = prompt;
    prompt.clear(); rideLine.clear(); pisteKey = false;
    bool interact = !chalets.building() && input.takePressed(Action::Interact);
    if (static const double skipAt = std::getenv("SKI_LEGACY_SKIPAT") ? std::atof(std::getenv("SKI_LEGACY_SKIPAT")) : -1; skipAt >= 0 && opt.autotest && heli.rescuing()) {   // (debug: E during the rescue, so many seconds into it)
      static double rt = 0; static bool pressed = false;
      rt += frameDt;
      if (!pressed && rt >= skipAt) { pressed = interact = true; SL_INFO("[skiptest] E at %.1f s of the rescue", rt); }
    }
    {   // (pressed in the middle of a jump: as soon as you are down; nothing takes you along out of the air)
      static double held = -1;
      if (player.airborne()) { if (interact) held = simTime + 1.5; interact = false; }
      else { if (simTime < held) interact = true; held = -1; }
    }
    player.canLoseSkis = !races.active() && !rooms.inside();
    if (interact && started && heli.rescue.canSkip()) { interact = false; heli.rescue.skip(); }   // (Dec 31 2026, the user: "press e to skip the helicopter ride when you get rescued")
    if (player.missingSki() && player.mode == PlayerMode::Walk && rideKind == Ride::None && !rooms.inside()) {   // (a ski lying in the snow)
      const int near = player.skiNear(1.9);
      if (near >= 0) {
        prompt = "Pick up the ski";
        if (interact) { interact = false; player.pickUpSki(near); audio.play("step", 0.8f); if (!player.missingSki()) { toast = "Both skis back"; toastUntil = simTime + 2; } }
      } else if (const int far = player.skiNear(400); far >= 0 && simTime > toastUntil - 0.2) {
        const dvec3 q = player.skiAt(far);
        const double d = std::hypot(q.x - player.pos.x, q.z - player.pos.z), rel = wrapPi(std::atan2(q.x - player.pos.x, q.z - player.pos.z) - std::atan2(viewCam.basis[2][0] * -1.0, viewCam.basis[2][2] * -1.0));
        // (the words and the number only change when it is clearly another one: no to and fro between two)
        static int side = 0;
        static double shown = -1;
        const double a = std::fabs(rel);
        const bool still = side == 0 ? a < 0.68 : side == 2 ? a > 2.4 : side == 1 ? rel > 0.36 && rel < 2.8 : rel < -0.36 && rel > -2.8;
        if (!still) side = a < 0.5 ? 0 : a > 2.6 ? 2 : rel > 0 ? 1 : 3;
        if (shown < 0 || std::fabs(d - shown) > 0.75) shown = std::max(2.0, std::round(d));
        static const char* const SIDE[4] = {"ahead", "to the left", "behind you", "to the right"};
        toast = "Your ski: " + std::to_string(int(shown)) + " m " + SIDE[side]; toastUntil = simTime + 0.3;
      }
    }
    if (!chalets.building()) { input.takePressed(Action::NextItem); input.takePressed(Action::PrevItem); }   // (the stops' route picker takes [ ] itself now; build mode leafs with them)
    bool fastHeld = !paused && !(trainStep.on && rideKind != Ride::None) && input.down(Action::Jump);   // (on the steps or in the aisle nothing is sped up: the doors shut before you were through)
    if (opt.autotest && rideKind == Ride::Bus && off("buswalk")) fastHeld = !paused && !trainStep.on && !trainOff.on;   // (the skiing test lets go of the key every frame)
    drags.fast = drags.active() && fastHeld;
    // (Phase 3) the vehicles move first, then the rider is seated on them
    double vdt = paused ? 0 : frameDt;
    pt0 = perfMs();
    busBoxes.clear();
    buses.boxes(busBoxes);
    if (towTruck.on()) busBoxes.push_back(towTruck.box());   // (the traffic brakes for it and goes round it, as for a bus)
    if (drive.active() && drive.cockpit()) {   // (the car's own screen: its pages, Dec 31 2026)
      Drive::ScreenInfo& si = drive.screen;
      si.weather = weather.label(); si.later = weather.forecast(); si.wind = weather.wind; si.snow = weather.snow; si.wet = weather.wet; si.icy = weather.icy;
      si.key = prompts::K(input, Action::Skis);
      for (char& ch : si.key) if (static_cast<unsigned char>(ch) > 126) { si.key = ">"; break; }   // (a pad's sign: the screen's letters don't have it)
    }
    const double onCars = roadTunnelDark > 0.25 ? 0 : std::min(1.0, std::max(weather.snow, weather.localSnow));   // (what falls on the cars' windscreens: none in a tunnel, under a roof)
    drive.setSnowfall(onCars);
    fallT += vdt; vdraw.falling = {onCars, fallT, cam.pos};
    drive.setIcy(weather.icy); drive.setHour(hour); traffic.setIcy(weather.icy);   // (icy roads: the same grip for you and the traffic)
    // (the villagers and the cars know of each other: a car brakes for somebody in its way, they step aside for it)
    traffic.onFoot.clear();
    for (size_t i = 0; i < folk.count(); i++) if (const dvec3& q = folk.pos(int(i)); q.x < 1e8) traffic.onFoot.push_back({q.x, q.z});
    if (Obb g; towTruck.gate(g)) { std::vector<Obb> held = busBoxes; held.push_back(g); traffic.update(vdt, worldPos, &drive, held, viewCam); }   // (the other lane waits while the tow truck goes round a queue)
    else traffic.update(vdt, worldPos, &drive, busBoxes, viewCam);
    folk.vehicles.clear();
    if (std::hypot(viewCam.pos.x, viewCam.pos.z) < 520) {
      for (const Traffic::Car& c : traffic.list) if (c.mode == Traffic::Car::Mode::Road && std::fabs(c.x) < 320 && std::fabs(c.z) < 320) folk.vehicles.push_back({c.x, c.z, c.yaw, c.w / 2, c.l / 2, c.v});
      for (const Obb& b : busBoxes) if (std::fabs(b.x) < 320 && std::fabs(b.z) < 320) folk.vehicles.push_back({b.x, b.z, b.yaw, b.hw, b.hd, 0});
      for (int k = 0; k < buses.fleetSize(); k++) if (buses.fleetDriving(k)) {
        const dvec3 b = buses.fleetPos(k);
        for (PeopleSim::Vehicle& q : folk.vehicles) if (q.v == 0 && std::hypot(q.x - b.x, q.z - b.z) < 7) { q.v = buses.fleetSpeed(k); q.yaw = buses.fleetYaw(k); }
      }
      if (drive.active()) { const dvec3 q = drive.pos(); folk.vehicles.push_back({q.x, q.z, drive.yaw(), drive.halfWidth(), drive.halfLen(), drive.speed(), 0.55}); }
    }
    if (vdt > 0) breakFx.sweepTraffic(traffic, simTime, &audio, viewCam.pos);   // (breakables.js update: the traffic knocks poles too)
    if (opt.autotest && at == AT::Ski && off("werktest") && werk.available()) {
      // (debug: a damaged car of yours standing in the Werkstatt's box, you at the workbench: the prompt, E, the repair;
      // then a mountain hut's door and the ticket counter: o_werk_<n>.png, the checks logged)
      static int wf = 0, wi = -1;
      static int64_t m0 = 0;
      wf++;
      const WerkstattDef& WS = playData.werkstatt;
      auto shot = [&](const char* n) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, n); };
      const bool inCar = off("werkdrive");   // (werkdrive: your damaged car in the box, you in it: E repairs, not out)
      if (wf == 5) {
        wi = drive.addOwned("car_vw_golf_gti", "ZZ 4711", 37);
        if (wi >= 0) { const dvec3 b = werk.world(WS.bayX, WS.bayZ); Drive::Parked& e = drive.parked[size_t(wi)]; e.x = b.x; e.z = b.z; e.y = world.groundHeight(b.x, b.z, b.y + 2) + 0.03; e.yaw = WS.yaw + PI; }
        const dvec3 w = inCar ? werk.world(WS.bayX + 2.4, WS.bayZ) : werk.world(WS.benchX - 0.8, WS.benchZ + 1.2);
        player.setSkisOn(false); player.teleport(w.x, w.z, WS.yaw + PI * 0.75);
        save.earn(1000); m0 = save.money;
      }
      if (inCar && (wf == 20 || wf == 175)) SL_INFO("[werktest] in the car: %s, in the box %s, prompt '%s'", rideKind == Ride::Car ? "yes" : "NO", werk.inBox(drive.pos().x, drive.pos().z) ? "yes" : "no", prompt.c_str());
      const int o = inCar ? -5 : 0;
      if (wf == 40 + o) { SL_INFO("[werktest] at the workbench: prompt '%s' (car %d, damage %.0f%%)", prompt.c_str(), wi, wi >= 0 ? drive.parked[size_t(wi)].damage : -1); shot("werk_prompt"); }
      input.inject(Action::Interact, wf == 44 + o || (inCar && wf == 12));
      if (wf == 150 + o) shot("werk_repairing");
      if (wf == 420 + o) { const bool ok = wi >= 0 && drive.parked[size_t(wi)].damage == 0 && save.money == m0 - repairCost(0.37); SL_INFO("[werktest] repaired: damage %.0f%%, money $%lld -> $%lld -> %s", wi >= 0 ? drive.parked[size_t(wi)].damage : -1, (long long)m0, (long long)save.money, ok ? "ok" : "FAILED"); shot("werk_done"); }
      if (wf == 430 && !inCar && !playData.hutDoors.empty()) player.teleport(playData.hutDoors[0][0], playData.hutDoors[0][1], PI);
      if (wf == 470) { SL_INFO("[werktest] at a hut's door: prompt '%s'", prompt.c_str()); shot("hut_prompt"); }
      input.inject(Action::Interact, wf == 474);
      if (wf == 500) { SL_INFO("[werktest] the hut's card: %s", menus.dialogOpen() ? "open" : "NOT OPEN"); shot("hut_card"); }
      if (wf == 502) nav.cancel = true;
      player.vel = dvec3(0);
    }
    // (debug) SKI_LEGACY_GUIDEAT="x,z,stop": you stand there and the race guide of that stop is on
    if (static bool guideTo = opt.autotest && std::getenv("SKI_LEGACY_GUIDEAT"); guideTo) {
      guideTo = false;
      double gx = 0, gz = 0; char stop[64] = "";
      if (std::sscanf(std::getenv("SKI_LEGACY_GUIDEAT"), "%lf,%lf,%63[^\n]", &gx, &gz, stop) >= 2) { player.teleport(gx, gz, 0); races.guideFrom(player.pos, stop); SL_INFO("[guide] %s", races.objective().c_str()); }
    }
    if (static bool own = opt.autotest && std::getenv("SKI_LEGACY_CHALETMINE"); own) {   // (debug: that one is yours)
      own = false;
      const ChaletHouse& h = playData.chalets[size_t(std::clamp(std::atoi(std::getenv("SKI_LEGACY_CHALETMINE")), 0, int(playData.chalets.size()) - 1))];
      save.data("chalet") = {{"id", h.id}, {"name", h.name}, {"owned", true}, {"since", 1}, {"furniture", nlohmann::json::array()}, {"layout", 3}, {"plan", 2}};
      SL_INFO("[chalet] yours: %s at (%.1f, %.1f, %.1f)", h.name.c_str(), h.x, h.y, h.z);
    }
    if (opt.autotest && at == AT::Ski && off("buildtest")) {   // (debug: up to every chalet's door and furnishing your own with real keys and a real mouse: game/build_test.h)
      static BuildTest bt;
      if (!atRealKeys) input.releaseInjected();   // (nothing of the other tests' own steering: only the keys)
      atRealKeys = true;
      bt.frame({chalets, rooms, player, save, menus, *plat, playData, promptShown, cam, float(renderer.width()), float(renderer.height())});
      if (!bt.photo.empty() && !opt.png.empty()) pendingPng = pngVariant(opt.png, ("bt_" + bt.photo).c_str());
      if (bt.done && pendingPng.empty()) running = false;
    }
    if (opt.autotest && at == AT::Ski && off("shovetest")) { shoveTest(drive, transport, world); running = false; }   // (debug: cars sliding into the rails of the whole map: game/shove_test.h)
    if (opt.autotest && at == AT::Ski && off("roomchalet") && playData.chaletRoom.ok) {
      // (debug: inside a chalet from the web game's reference views: o_ch_<name>.png)
      static int rf = 0;
      rf += winStep;
      struct Look { const char* name; int level; double x, z, yaw, pitch; };
      static const Look L[] = {{"in_enter", 0, 3.07, -0.17, -PI / 2, -0.05}, {"in_living", 0, 1.5, -3.0, std::atan2(-1.0, -0.6), -0.05}, {"in_living2", 0, -2.5, -5.0, 0.5, -0.05}, {"in_hall", 0, 2.6, 0.2, -PI / 2, -0.05},
        {"in_door", 0, 1.5, -0.17, PI / 2, -0.05}, {"in_snug", 0, -1.5, 4.6, PI, -0.05}, {"in_bath", 0, 2.5, 2.4, 0.2, -0.05}, {"in_window", 0, -1.8, -3.5, -PI / 2, -0.05}, {"in_stair", 1, -1.3, -1.2, 0, 0.35},
        {"up_landing", 2, 0.0, 0.0, PI, -0.05}, {"up_bedA", 2, 0.5, -4.2, PI + 0.5, -0.05}, {"up_bedC", 2, 0.5, 4.2, -0.5, -0.05}, {"up_bath", 2, -2.6, 0.6, -2.4, -0.05}, {"up_window", 2, 2.0, 0.5, PI / 2, -0.05}};
      const int NL = int(sizeof(L) / sizeof(L[0])), per = 30, t0 = 30;
      auto shot = [&](const std::string& n) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, n.c_str()); SL_INFO("[roomtest] %s: prompt '%s', place '%s'", n.c_str(), prompt.c_str(), chalets.location().c_str()); };
      if (rf == 4) { player.setSkisOn(false); const ChaletHouse& h = playData.chalets[0]; player.teleport(h.doorX, h.doorZ, 0); chalets.goInside(0); }
      const int k = (rf - t0) / per, ph = (rf - t0) % per;
      if (rf >= t0 && k < NL) { if (ph == 0) rooms.debugLook(L[k].x, L[k].z, L[k].yaw, L[k].pitch, L[k].level); if (ph == per - 2) shot(std::string("ch_") + L[k].name); }
      player.vel = dvec3(0);
    }
    if (opt.autotest && at == AT::Ski && off("roomshop") && shopRoom.available()) {
      // (debug: the ski shop from the web game's reference views (the same spots and angles), the clerk's conversation,
      // the outfit shop's tabs: o_in_<name>.png, o_talk.png, o_outfit_<tab>.png)
      static int rf = 0, from = std::getenv("SKI_LEGACY_SHOPFROM") ? std::atoi(std::getenv("SKI_LEGACY_SHOPFROM")) : 0;   // (from that view on: 1110 walks the room as your own skier)
      rf += winStep;
      if (rf == 30 && from > 30) { rf = from; if (menus.isOpen()) menus.close(); }
      struct Look { const char* name; double x, z, yaw, pitch; };
      static const Look looks[] = {{"enter", 0, 2.6, PI, -0.05}, {"wall", 0, 0.5, PI, -0.05}, {"wall_left", -3, 0.5, PI, -0.05}, {"wall_right", 3, 0.5, PI, -0.05}, {"clerk", 2.6, 1.4, PI / 2, -0.05},
                                   {"outfits", -3.6, -0.45, -PI / 2, -0.05}, {"door", 0, 0, 0, -0.05}, {"right", 0, 0, PI / 2 + 0.5, -0.05}, {"window", -4.7, 2.2, 0, -0.05}, {"ski_close", -5.2, -1.6, PI, 0.05}, {"rack", -4.3, 0.7, -0.75, -0.3}};
      const int NL = int(sizeof(looks) / sizeof(looks[0])), per = 30, t0 = 20;
      auto shot = [&](const std::string& n) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, n.c_str()); SL_INFO("[roomtest] %s: prompt '%s'", n.c_str(), prompt.c_str()); };
      if (rf == 4) { const RoomDef& d = playData.shop; player.setSkisOn(false); player.teleport(d.doorX + d.frontX, d.doorZ + d.frontZ, 0); shopRoom.enter(); }
      const int k = (rf - t0) / per, ph = (rf - t0) % per;
      if (rf >= t0 && k < NL) {
        const Look& L = looks[k];
        shopRoom.debugLook(L.x, L.z, L.yaw, L.pitch);
        const dvec3 w = rooms.toWorld(L.x, 0, L.z);
        if (ph == 0) { player.teleport(w.x, w.z, L.yaw); player.pos.y = w.y; }
        if (ph == per - 2) shot(std::string("in_") + L.name);
      }
      const int v = rf - t0 - NL * per;   // the views
      if (v == 0) { shopRoom.debugLook(2.6, 1.4, PI / 2, -0.05); shopRoom.talk("Shop clerk", "Ski Shop", "Gr\xC3\xBC" "ezi! You have everything except skis. The rental pair is on the left; the race skis are further along the wall."); }
      if (v == 20) shot("talk_0");
      if (v == 110) shot("talk");
      if (v == 112) nav.cancel = true;
      if (v == 200) shot("talk_after");
      if (v == 202) { shopRoom.debugLook(-3.6, -0.45, -PI / 2, -0.05); outfitShop.open(); }
      if (v == 222) shot("outfit_0");
      if (v == 320) shot("outfit_jackets");
      static const char* tabRow[5] = {"Forest Green", "Charcoal", "Gloss White", "Smoke", "Freeride Forest"};
      static const char* tabName[5] = {"jacket3", "trousers", "helmets", "goggles", "kits"};
      for (int i = 0; i < 5; i++) { if (v == 330 + i * 60) outfitShop.focus(i, tabRow[i]); if (v == 330 + i * 60 + 50) shot(std::string("outfit_") + tabName[i]); }
      if (v == 640) nav.cancel = true;
      if (v == 740) shot("outfit_closed");
      // (walked as your own skier: from the door, at the ski wall, at the counter, to the mirror; then the outfit view from there)
      struct Walk { const char* name; double x, z, yaw, back; };
      static const Walk walks[] = {{"me_enter", 0, 1.35, PI, 0}, {"me_wall", -1.8, -2.2, PI, 0.5}, {"me_clerk", 3.5, 1.4, PI / 2, -0.3}, {"me_mirror", -5.2, -0.45, -PI / 2, 0.35}, {"me_podium", -6.75, -0.45, -PI / 2, 0.45}, {"me_corner", -6.2, 3.0, 0.8, 0}, {"me_door", 0, 2.0, 0, 0}};
      const int NW = int(sizeof(walks) / sizeof(walks[0])), w0 = v - 760, wk = w0 / 50, wp = w0 % 50;
      if (w0 >= 0 && wk < NW) {
        const Walk& W = walks[wk];
        shopRoom.debugFree();
        if (wp == 0) { const dvec3 w = rooms.toWorld(W.x, 0, W.z); player.teleport(w.x, w.z, W.yaw); player.pos.y = rooms.deck(w.x, w.z); player.prevPos = player.renderPos = player.pos; player.debugCamYaw(W.yaw + PI + W.back); }
        if (wp == 46) shot(W.name);
      }
      const int m0 = w0 - NW * 50;
      if (m0 == 0) { const dvec3 w = rooms.toWorld(-3.8, 0, 0.3); player.teleport(w.x, w.z, -PI / 2); player.pos.y = w.y; outfitShop.open(); }
      if (m0 == 22) shot("me_walkon");
      if (m0 == 100) { shot("me_try"); shopRoom.spin(2.2); }
      if (m0 == 150) shot("me_turned");
      if (m0 == 155) nav.cancel = true;
      if (m0 == 220) shot("me_after");
      player.vel = dvec3(0);
    }
    if (opt.autotest && at == AT::Ski && ((off("roomshop") && !shopRoom.available()) || off("roomauto"))) {   // (debug: a walk-in room from a few spots, shots o_room<n>.png)
      static int rf = 0;
      rf += winStep;
      const bool shop = off("roomshop");
      auto stand = [&](const char* kind, const char* id) { dvec3 st; double yw = 0; if (rooms.aimSpot(kind, id, st, yw)) { player.teleport(st.x, st.z, yw); player.pos.y = rooms.toWorld(0, 0, 0).y; } };
      if (rf == 4) rooms.enter(shop ? Interiors::Room::Shop : Interiors::Room::Autohaus);
      if (rf == 70) stand(shop ? "ski" : "car", shop ? "carver" : "car_bmw_x3");
      if (rf == 110) stand("clerk", "");
      if (rf == 150) stand(shop ? "outfits" : "car", shop ? "" : "car_audi_rs6");
      if (rf == 190) stand("door", "");
      if (rf > 4 && rf < 230 && rf % 40 == 28 && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, ("room" + std::to_string(rf / 40)).c_str()); SL_INFO("[roomtest] shot %d: prompt '%s'", rf / 40, prompt.c_str()); }
      player.vel = dvec3(0);
    }
    if (opt.autotest && at == AT::Ski && off("sledtest")) {   // (debug: a snowmobile driven into a parked car's side: it bounces off / stops; shots o_sled<n>.png)
      static int sf = 0;
      static dvec3 carAt(0);
      sf++;
      if (sf == 5) {
        int idx = -1;
        for (size_t i = 0; i < drive.parked.size(); i++) if (!drive.parked[i].driving) { idx = int(i); break; }
        if (idx >= 0) {
          const Drive::Parked& e = drive.parked[size_t(idx)];
          carAt = dvec3(e.x, e.y, e.z);
          // (from its nose: straight at the front of the car, 26 m out)
          const dvec3 from = carAt + dvec3(std::sin(e.yaw), 0, std::cos(e.yaw)) * 26.0;
          sleds.debugRide(dvec3(from.x, world.groundHeight(from.x, from.z, e.y + 3), from.z), e.yaw + PI);
          rideKind = Ride::Sled; rig.skisInRide = false;
          SL_INFO("[sledtest] on a snowmobile 26 m in front of the %s at (%.0f, %.0f), driving at it", e.name.c_str(), e.x, e.z);
        }
      }
      if (sf > 5 && rideKind == Ride::Sled) {
        input.inject(Action::Forward, sf < 400);
        dvec3 sp; double sy = 0;
        if (sleds.current(sp, sy) && sf % 12 == 0) SL_INFO("[sledtest] f %3d  %5.1f km/h  %5.2f m from the car's middle", sf, sleds.speed() * 3.6, std::hypot(sp.x - carAt.x, sp.z - carAt.z));
        if (sf % 45 == 30 && sf < 420 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, ("sled" + std::to_string(sf / 45)).c_str());
      } else if (sf > 5 && sf % 60 == 0) SL_INFO("[sledtest] f %d: off the sled (thrown off: %s)", sf, player.mode == PlayerMode::Fall ? "yes" : "no");
    }
    if (opt.autotest && at == AT::Ski && off("cockpittest")) {
      // (debug: every car's cockpit (SKI_LEGACY_CAR: only that one), from the web reference shots' viewpoints: ahead,
      // down at your hands, left, right, back, the wheel turned, then the chase view: o_<car>_<view>.png)
      static const char* ALL[] = {"car_vw_golf_gti", "car_tesla_m3", "car_bmw_x3", "car_toyota_gr_yaris", "car_audi_rs6", "car_mercedes_gls", "car_audi_etron_gt",
                                  "car_porsche_taycan", "car_mercedes_sls", "car_lamborghini_huracan"};
      static int cf = 0;
      const char* want = std::getenv("SKI_LEGACY_CAR");
      const int per = 260, k = cf / per, f = cf % per, n = want ? 1 : int(sizeof ALL / sizeof ALL[0]);
      cf++;
      // (SKI_LEGACY_QUICK: only the frames round each picture)
      if (std::getenv("SKI_LEGACY_QUICK")) for (int q = cf % per; !(q <= 17 || (q >= 57 && q <= 180 && (q % 30 == 0 || q % 30 >= 27)) || (q >= 204 && q <= 215) || q >= 246); q = cf % per) cf++;
      if (k >= n && std::getenv("SKI_LEGACY_QUICK")) running = false;
      if (k < n) {
        const std::string model = want ? want : ALL[k], tag = model.rfind("car_", 0) == 0 ? model.substr(4) : model;
        if (f == 5) {
          if (drive.active()) { drive.stopNow(); dvec3 ex; if (drive.exit(ex)) standOff(ex, "Parked"); }
          int idx = drive.debugCar(model);
          if (idx >= 0) {
            drive.dress(idx, "white", "orig");
            if (drive.enter(idx)) {
              rideKind = Ride::Car;
              player.setSkisOn(false);
              dvec3 sp, sf;
              drive.seat(sp, sf);
              player.sitOn(sp, sf);
              drive.setCockpit(true);
              SL_INFO("[cockpittest] in the %s, the cockpit view", model.c_str());
            }
          }
        }
        struct V { int at; const char* name; double yaw, pitch; };
        static const V VIEWS[] = {{8, "in1", 0, -0.05}, {11, "in2", 0, -0.05}, {16, "in3", 0, -0.05}, {30, "low", 0, -0.98}, {60, "fwd", 0, -0.05}, {90, "down", 0, -0.7}, {120, "left", 1.3, -0.15}, {150, "right", -1.3, -0.15}, {180, "back", 2.09, -0.1}, {212, "steer", 0, -0.45}};
        if (drive.active() && drive.cockpit()) for (const V& v : VIEWS) if (f > v.at - 30 && f <= v.at) { drive.setLook(v.yaw, v.pitch); break; }
        // (parked, as the reference shots: no throttle, the wheel turned to the left for the "steer" view)
        cockpitHold = f > 182 && f <= 212 ? 1 : 0;
        if (f == 60 && drive.active()) { const dvec3 e = drive.debugEye(); SL_INFO("[cockpittest] %s: eyeRig (%.3f, %.3f, %.3f), steer %.2f", model.c_str(), e.x, e.y, e.z, drive.debugSteer()); }
        if (f == 212 && drive.active()) SL_INFO("[cockpittest] %s: steer %.2f", model.c_str(), drive.debugSteer());
        if (f == 214) drive.setCockpit(false);
        for (const V& v : VIEWS) if (f == v.at && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, (tag + "_" + v.name).c_str());
        if (f == 252 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, (tag + "_chase").c_str());
      }
    }
    if (opt.autotest && at == AT::Ski && off("traincam")) {   // (debug: the outside camera over both whole lines, both ways)
      static int leg = -1, f = 0;
      const bool on = leg % 2 == 0 && leg < 4 ? railway.riding() || leg < 0 : express.riding();
      const TrainRide tr = leg < 0 ? TrainRide{} : leg < 2 ? railway.ride() : express.ride();
      static dvec3 last{0};
      (void)on;
      if (leg < 0 || f > 14000 || tr.arrived) {
        static const char* LEG[4] = {"mountain train up", "mountain train down", "Legacy Express one way", "Legacy Express the other way"};
        if (leg >= 0) { trainCam.report(LEG[leg]); if (leg < 2) railway.abort(); else express.abort(); rideKind = Ride::None; }
        { static const char* first = std::getenv("SKI_LEGACY_TRAINLEG"); if (++leg == 0 && first) leg = std::atoi(first); }
        if (leg > 3) { std::fflush(stdout); std::exit(0); }
        f = 0;
        const int top = int(transport.rail.stations.size()) - 1, far = int(transport.express.stations.size()) - 1;
        const bool ok = leg == 0 ? railway.board(0, true) : leg == 1 ? railway.board(top, false) : express.board(leg == 2 ? 0 : 4, leg == 2 ? far : 1);
        if (!ok) SL_WARN("[traincam] no train for leg %d", leg);
        rideKind = leg < 2 ? Ride::Rail : Ride::Express;
        const TrainRide t2 = leg < 2 ? railway.ride() : express.ride();
        player.setSkisOn(false); player.sitOn(t2.seat, t2.fwd);
        railway.resetChase(); express.resetViews();
      } else {
        f++;
        seatView = false; trainView = 1;
        const double a = (f / 240) % 4 == 1 ? 1.3 : (f / 240) % 4 == 3 ? -1.3 : 0;
        if (f % 240 == 0 || a != 0) { if (leg < 2) railway.debugOrbit(a, 0.18); else express.debugOrbit(a, 0.16); }
        input.inject(Action::Jump, f > 60 && (f / 960) % 3 == 2);   // (a third of it fast forward)
        if (tr.on && glm::length(tr.trainPos - last) > 0.01 && f > 30) trainCam.see(cam, world, scenery, trainCamUnder, tr.trainPos);
        last = tr.trainPos;
      }
    }
    if (opt.autotest && at == AT::Ski && off("traintest")) {
      // (debug: the trains from your seat, as the web reference shots: the Wolkenspitzbahn boarded at the valley station
      // going up, then the Legacy Express from its first station: ahead, left, right, hard left, down, up, across the
      // aisle while it stands, and out of the window 23 s later, under way: o_rail_<view>.png, o_express_<view>.png)
      static int tf = 0;
      struct V { const char* name; double yaw, pitch; };
      static const V VIEWS[] = {{"fwd", 0, -0.04}, {"left", 1.2, -0.1}, {"right", -1.2, -0.1}, {"sideL", 1.75, -0.05}, {"down", 0, -0.8}, {"floor", 0, -1.15}, {"aisle", 0.5, -1.0}};
      const int half = 2600, ph = tf / half, f = tf % half;
      tf++;
      if (ph < 2) {
        if (f == 5) {
          if (rideKind == Ride::Rail) { railway.abort(); rideKind = Ride::None; }
          const bool ok = ph == 0 ? railway.board(0, true) : express.board(0, 1);
          if (ok) {
            rideKind = ph == 0 ? Ride::Rail : Ride::Express;
            TrainRide tr = ph == 0 ? railway.ride() : express.ride();
            player.setSkisOn(false);
            player.sitOn(tr.seat, tr.fwd);
            seatView = true; seatYaw = 0; seatPitch = -0.04; trainFov = -1;
            SL_INFO("[traintest] aboard the %s: seat (%.3f, %.3f, %.3f) yaw %.2f in its car", ph == 0 ? "Wolkenspitzbahn" : "Legacy Express", tr.seatLocal.x, tr.seatLocal.y, tr.seatLocal.z, tr.seatYaw);
          } else SL_WARN("[traintest] no train to board");
        }
        const char* tag = ph == 0 ? "rail_" : "express_";
        for (int i = 0; i < 7; i++) {
          const int at0 = 60 + i * 40;
          if (f > at0 - 38 && f <= at0) { seatYaw = VIEWS[i].yaw; seatPitch = VIEWS[i].pitch; }
          if (f == at0 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, (std::string(tag) + VIEWS[i].name).c_str());
        }
        // (then six cameras standing in the car: along the aisle both ways, a bay, from the rear vestibule, the ceiling, the floor)
        static const char* WN[6] = {"w_fwd", "w_back", "w_bay", "w_rear", "w_ceil", "w_floor"};
        trainWalk = f > 322 && f <= 322 + 6 * 30 ? (f - 323) / 30 : -1;
        if (trainWalk >= 0 && (f - 323) % 30 == 28 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, (std::string(tag) + WN[trainWalk]).c_str());
        // (and four from outside: the front, the side, the doors, in through a window)
        static const char* ON[4] = {"o_front", "o_side", "o_doors", "o_window"};
        if (f > 722 && f <= 722 + 4 * 30) {
          trainWalk = 6 + (f - 723) / 30;
          if ((f - 723) % 30 == 28 && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, (std::string(tag) + ON[trainWalk - 6]).c_str()); SL_INFO("[traintest] %s%s: %s", tag, ON[trainWalk - 6], (ph == 0 ? railway.doorsLog() : express.doorsLog()).c_str()); }
        }
        if (f > 320) { seatYaw = 1.2; seatPitch = -0.1; }
        if (ph == 1) {   // (the Express: stood up, then walking down the aisle: from behind, through your eyes, from in front)
          if (f == 506) express.standUp(false);
          if (f > 506 && f <= 540) express.debugWalk(0, 3.0, PI, 0, -0.18);
          if (f == 541) walkToggle = true;
          if (f > 541 && f <= 575) express.debugWalk(0, 1.0, PI, 0, -0.18);
          if (f == 576) walkToggle = true;
          if (f > 576 && f <= 610) express.debugWalk(0, -3.0, PI, PI, -0.3);
          if (f > 610 && f <= 700 && express.walking()) input.injectMove(0, 1);   // (W for 1.5 s: down the aisle)
          if (f == 701) input.injectMove(0, 0);
          for (const auto& [at0, nm] : {std::pair<int, const char*>{538, "walk_third"}, {573, "walk_first"}, {608, "walk_front"}, {700, "walk_keys"}})
            if (f == at0 && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, (std::string(tag) + nm).c_str()); dvec3 wf; double a = 0, b = 0; bool sh = false; express.walker(wf, a, b, sh); SL_INFO("[traintest] %s: walking %d, speed %.2f, prompt '%s'", nm, int(express.walking()), b, prompt.c_str()); }
          if (f == 706) { const bool sat = express.sitDown(); SL_INFO("[traintest] sat down again: %s", sat ? "yes" : "no free seat within reach"); if (!sat) { express.debugWalk(0, 6.3, 0, PI, -0.18); express.sitDown(); } }
        }
        if (f == 1385 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, (std::string(tag) + "moving").c_str());
        if (f == 1150) { seatView = false; trainView = ph == 1 ? 2 : 1; }   // (outside under way: the chase camera; the Express: the camera beside the line)
        if ((f == 1200 || f == 1290) && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, (std::string(tag) + (ph == 1 ? "trackside" : "chase") + (f == 1200 ? "1" : "2")).c_str());
        if (f == 1300) { seatView = true; trainView = 0; }
        // (then on with the fast-forward key until the first tunnel: the cabin by its own light)
        static bool tunnelShot[2] = {false, false};
        if (f > 1385 && !tunnelShot[ph]) {
          seatYaw = 0.6; seatPitch = -0.1;
          const TrainRide tr = ph == 0 ? railway.ride() : express.ride();
          static int under = 0;
          input.inject(Action::Jump, under < 12);   // (fast until it is well inside, then at its own speed)
          under = tr.on && world.height(tr.seat.x, tr.seat.z) > tr.seat.y + 8 ? under + 1 : 0;
          if (under == 20) { seatView = false; trainView = 1; }   // (then outside: the chase camera in the tube)
          if (under == 219) { const dvec3 l = dvec3(glm::inverse(tr.car) * glm::dvec4(cam.pos, 1)); SL_INFO("[traintest] the chase camera in the tunnel: (%.1f, %.1f, %.1f) in your car's frame, %.1f m over the ground there", l.x, l.y, l.z, cam.pos.y - world.height(cam.pos.x, cam.pos.z)); }
          if (under == 220 && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, (std::string(tag) + "tunnel_chase").c_str()); }
          if (under == 223) { seatView = true; trainView = 0; tunnelShot[ph] = true; under = 0; input.inject(Action::Jump, false); }   // (the picture is taken from the frame after it is asked for: only then back to the seat)
          if (under == 19 && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, (std::string(tag) + "tunnel").c_str()); SL_INFO("[traintest] in a tunnel: the cabin light %.2f", double(vmodels.cabinLight())); }
        }
      }
    }
    if (opt.autotest && at == AT::Ski && off("buswalk")) {   // (debug: a bus drives in, you get on, ride to the next stop and get off; SKI_LEGACY_BUSWALK=from,to)
      static int w = 0, g = 0, o = 0, from = 0, to = 5, seated = 0;
      static const char* trips = std::getenv("SKI_LEGACY_BUSWALK");   // (or several, a;b;c)
      static bool init = false;
      if (!init) { init = true; if (trips) std::sscanf(trips, "%d,%d", &from, &to); }
      auto shot = [&](const std::string& n) { if (!opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, n.c_str()); };
      if (rideKind != Ride::Bus && !g) {
        if (w == 0 && !buses.canRide(from, to)) {   // (no bus between the two: another stop from here instead)
          static int other = 0;
          const std::vector<int> d = buses.destinations(from);
          SL_INFO("[buswalk] no bus from %d to %d; from here %zu stops can be reached", from, to, d.size());
          if (!d.empty()) to = d[size_t(other++) % d.size()];
        }
        const StopInfo& q = transport.stops[size_t(from)];
        if (w == 0) { player.setSkisOn(false); player.teleport(q.x - std::cos(q.heading) * 2.6, q.z + std::sin(q.heading) * 2.6, q.heading); }
        input.injectMove(0.f, 0.f); input.inject(Action::Sprint, false);   // (nothing left over from the skiing test: you stand still)
        if (++w == 40) shot("b_stop");
        if (tmap.travelOpen()) tmap.closeTravel();   // (you stand right at its door: the choice comes up by itself)
        if (w % 40 == 0 && w < 400 && !busCall.on) { if (save.money < 100) save.earn(500); travelPick = {1, from, to, true}; }
        // (you wait where its door comes to stand)
        if (w > 40) {
          const std::string l = buses.debugRide(); const size_t k = l.find('(');
          double bx = 0, by = 0, bz = 0, yw = 0;
          if (k != std::string::npos && std::sscanf(l.c_str() + k, "(%lf, %lf, %lf) yaw %lf", &bx, &by, &bz, &yw) == 4) { const dvec2 F(std::sin(yw), std::cos(yw)), R(-std::cos(yw), std::sin(yw)), p = dvec2(bx, bz) + F * 1.2 + R * 3.3; if (std::hypot(p.x - q.x, p.y - q.z) < 9) player.teleport(p.x, p.y, yw); }
        }
        for (int i = 0; i < 9; i++) if (w == 60 + i * 26) shot("b_arr" + std::to_string(i));
        if (w % 60 == 0) SL_INFO("[buswalk] %d: %s; you at (%.1f, %.1f) mode %d ride %d, stop %d, car '%s', way there %d", w, buses.debugRide().c_str(), player.pos.x, player.pos.z, int(player.mode), int(rideKind), buses.stopNear(player.pos), drive.prompt(player.pos, true).c_str(), int(buses.canRide(from, to)));
      } else if (rideKind == Ride::Bus && !o) {
        g++;
        for (int i = 0; i < 9; i++) if (g == 4 + i * 24) shot("b_in" + std::to_string(i));
        if (!trainStep.on) seated++;
        if (seated == 10) shot("b_seat");
        // (SKI_LEGACY_BUSSEAT=<seat>,<seat>…: from each of them ahead, down at yourself, out of the window; then from outside)
        static const char* seatsAt = std::getenv("SKI_LEGACY_BUSSEAT");
        if (seatsAt && seated >= 12) {
          static std::vector<int> list; static int step = 0;
          if (list.empty()) for (const char* q = seatsAt; q && *q; q = std::strchr(q, ',') ? std::strchr(q, ',') + 1 : nullptr) list.push_back(std::atoi(q));
          static const std::vector<Look> LOOK = std::getenv("SKI_LEGACY_LOOKS") ? looksRound() : std::vector<Look>{{"0", -0.05, 0}, {"1", -0.75, 0}, {"2", -1.0, 0}, {"3", -0.95, -0.6}, {"4", -0.15, -1.35}};
          const int NL = int(LOOK.size()) * 12, n = step / NL, k = step % NL / 12;
          if (n < int(list.size())) {
            buses.setRideSeat(list[size_t(n)]);
            seatView = true; seatYaw = LOOK[size_t(k)].yaw; seatPitch = LOOK[size_t(k)].pitch; rideLookT = simTime;
            if (step % 12 == 10) shot("seat" + std::to_string(list[size_t(n)]) + "_" + LOOK[size_t(k)].name);
          } else { seatView = false; if (step % NL == 40) shot("bus_out" + std::to_string(n - int(list.size()))); if (n > int(list.size()) + 2) { SL_INFO("[buswalk] seats photographed"); at = AT::Done; } }
          step++; seated = 12;
        }
        if (g % 60 == 0) SL_INFO("[buswalk] aboard %d: walking %d (%.2f, stride %.2f), hands %s %.2f, %s", g, int(trainStep.on), trainStep.stepping(), trainStep.stride(), rig.rig.fpView.visible ? "shown" : "hidden", rig.rig.fpView.foot, buses.debugRide().c_str());
        if (seated > 14) { input.inject(Action::Jump, true); seatYaw = -0.6; rideLookT = simTime; }
        if (seated == 90) shot("b_ride");
        if (trainOff.on) o = 1;
      } else if (o) {
        if (o == 1) { input.inject(Action::Jump, false); SL_INFO("[buswalk] getting off: %s", buses.debugRide().c_str()); }
        for (int i = 0; i < 8; i++) if (o == 6 + i * 22) shot("b_out" + std::to_string(i));
        if (o == 230) { SL_INFO("[buswalk] off: ride %d at (%.1f, %.1f, %.1f), ground %.2f", int(rideKind), player.pos.x, player.pos.y, player.pos.z, world.groundHeight(player.pos.x, player.pos.z, player.pos.y + 1)); shot("b_off"); }
        o++;
        if (o > 232 && trips && std::strchr(trips, ';')) { trips = std::strchr(trips, ';') + 1; std::sscanf(trips, "%d,%d", &from, &to); w = g = o = seated = 0; }
        else if (o > 260 && off("buscheck")) { SL_INFO("[buscheck] done: overtakes %d, pushed through %d", buses.overtakes, buses.rams); at = AT::Done; }
      }
    }
    if (opt.autotest && at == AT::Ski && off("railwalk")) {
      // (debug: a whole ride the way you play it: on the platform, on board through the door, at the next stop out again)
      static int g = 0, w = 0, o = 0;
      auto shot = [&](const std::string& n) { if (!opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, n.c_str()); };
      if (rideKind == Ride::None && !g) {
        const auto& st = transport.rail.stations[0];
        if (w == 0) {
          // (SKI_LEGACY_RAILWALK=<along>,<away>: where on the platform you wait)
          dvec2 off0(0);
          if (const char* e = std::getenv("SKI_LEGACY_RAILWALK")) std::sscanf(e, "%lf,%lf", &off0.x, &off0.y);
          const Line::P pl = transport.rail.line.at((st.s0 + st.s1) / 2);
          player.setSkisOn(false); player.teleport(st.board.x + pl.dx * off0.x - pl.dz * st.side * off0.y, st.board.y + pl.dz * off0.x + pl.dx * st.side * off0.y, 0); player.vel = dvec3(0);
          // (where the ground lies over the railways' beds in the open)
          auto over = [&](const char* nm, const Line& L, double to, auto&& tunnel) {
            int bad = 0, all = 0; double worst = 0, ws = 0, from = -1;
            for (double s2 = 0; s2 <= L.length; s2 += 2) {
              const Line::P p = L.at(s2);
              double m = -9;
              if (!tunnel(s2)) for (double u = -to - 1.5; u <= to + 1.51; u += 0.5) m = std::max(m, world.meshHeight(p.x - p.dz * u, p.z + p.dx * u) - (p.y + RailSweep::BED_TOP));
              all++;
              if (m > -0.03) { bad++; if (from < 0) from = s2; if (m > worst) { worst = m; ws = s2; } }
              else if (from >= 0) { if (s2 - from > 5) SL_INFO("[track] %s: the ground covers the bed %.0f..%.0f m", nm, from, s2); from = -1; }
            }
            SL_INFO("[track] %s: the ground covers the bed at %d of %d places, worst %.2f m at %.0f", nm, bad, all, worst, ws);
          };
          over("Wolkenspitzbahn", transport.rail.line, 0, [&](double s2) { return transport.inRailTunnel(s2); });
          over("Express", transport.express.line, transport.express.trackOff, [&](double s2) { return transport.inExpressTunnel(s2); });
          // (where a line lies under the ground outside its tunnels, or its tunnels out in the open)
          auto survey = [&](const char* nm, const Line& L, auto&& tunnel) {
            int kind = 0; double from = 0, worst = 0;
            for (double s = 0; s <= L.length; s += 2) {
              const Line::P p = L.at(s);
              const double over = world.height(p.x, p.z) - p.y;
              const int k = !tunnel(s) && over > 1.0 ? 1 : tunnel(s) && over < 5.5 ? 2 : 0;
              if (k != kind) { if (kind && s - from > 5) SL_INFO("[railwalk] %s %.0f..%.0f m: %s, worst %.1f m, at (%.0f, %.0f)", nm, from, s, kind == 1 ? "buried" : "tunnel in the open", worst, p.x, p.z); kind = k; from = s; worst = kind == 1 ? -1e9 : 1e9; }
              if (kind == 1) worst = std::max(worst, over); else if (kind == 2) worst = std::min(worst, over);
            }
          };
          survey("Wolkenspitzbahn", transport.rail.line, [&](double s) { return transport.inRailTunnel(s); });
          survey("Express", transport.express.line, [&](double s) { return transport.inExpressTunnel(s); });
          for (const Span& t : transport.rail.tunnels) SL_INFO("[railwalk] rail tunnel %.0f..%.0f", t.s0, t.s1);
        }
        if (++w == 40) shot("w_platform");
        if (w == 50) travelPick = {2, 0, 0, true};
        for (int i = 0; i < 12; i++) if (w == 70 + i * 30) shot("w_arr" + std::to_string(i));
      } else if (rideKind == Ride::Rail && !o) {
        g++;
        for (int i = 0; i < 9; i++) if (g == 6 + i * 26) shot("w_in" + std::to_string(i));
        if (g == 300) { SL_INFO("[railwalk] aboard: walk over %d, %s", int(!trainStep.on), railway.doorsLog().c_str()); shot("w_seat"); }
        const TrainRide tr = railway.ride();
        static bool went = false; went = went || tr.speed > 2;
        if (g == 300) { const dvec3 hd = dvec3(rig.rig.eyeStable - rig.rig.rootPos); SL_INFO("[railwalk] your eyes: %.2f m ahead of the seat's point, %.2f over it", hd.x * tr.fwd.x + hd.z * tr.fwd.z, hd.y); }
        if (g > 310) input.inject(Action::Jump, !went || (!tr.atStop && !tr.arrived));
        { static int under = 0; under = world.height(tr.seat.x, tr.seat.z) > tr.seat.y + 8 ? under + 1 : 0; seatYaw = under > 3 ? 0.9 : 0; seatPitch = -0.08; if (under == 14 || under == 60) { SL_INFO("[railwalk] under the mountain at %.0f km/h", tr.speed * 3.6); shot(under == 14 ? "w_tunnel1" : "w_tunnel2"); } }
        if (went && tr.atStop) { input.inject(Action::Interact, true); if (trainStep.on) o = 1; }
      } else if (o || (g && rideKind != Ride::Rail)) {
        if (o < 2) { input.inject(Action::Interact, false); input.inject(Action::Jump, false); o = 1; }   // (you are off the ride as soon as you walk)
        if (o == 1) SL_INFO("[railwalk] getting off: %s", railway.doorsLog().c_str());
        for (int i = 0; i < 8; i++) if (o == 6 + i * 26) shot("w_out" + std::to_string(i));
        if (o == 260) { SL_INFO("[railwalk] off: ride %d at (%.1f, %.1f, %.1f), ground %.2f", int(rideKind), player.pos.x, player.pos.y, player.pos.z, world.groundHeight(player.pos.x, player.pos.z, player.pos.y + 1)); shot("w_off"); }
        o++;
      }
    }
    if (off("bustest")) {   // (debug: you stand in a bus's lane: it stops, waits, pulls out round you)
      dvec3 bp; double bh;
      if (buses.debugStand(bp, bh)) { player.setSkisOn(false); player.teleport(bp.x, bp.z, bh); player.vel = dvec3(0); }
      if (!opt.png.empty() && pendingPng.empty() && frame % 45 == 0 && buses.debugCam(bp, bp)) pendingPng = pngVariant(opt.png, ("bus" + std::to_string(frame / 45)).c_str());
    }
    buses.extraObs.clear();   // (bus.js obstacles: online, the other players on foot / on skis and in their cars)
    if (mp.active())
      for (const auto& [id, r] : mp.players) {
        if (!r.ok || !r.interior.empty() || !r.veh.empty()) continue;
        const double v = std::hypot(r.vel.x, r.vel.z);
        if (r.st == 2 && (r.flags & net::F::car)) buses.extraObs.push_back({r.sm.x, r.sm.y, r.sm.z, r.smYaw, 0.95, 2.3, v, false});
        else if (r.st == 0 || r.st == 1 || r.st == 6) buses.extraObs.push_back({r.sm.x, r.sm.y, r.sm.z, v > 0.2 ? std::atan2(r.vel.x, r.vel.z) : 0.0, 0.35, 0.35, v, true});
      }
    if (towTruck.on()) {   // (a bus keeps clear of the tow truck too)
      buses.extraObs.push_back({towTruck.x, towTruck.y, towTruck.z, towTruck.yaw, TowTruck::HALF_W, TowTruck::HALF_L, towTruck.v, false});
      if (Obb g; towTruck.gate(g)) buses.extraObs.push_back({g.x, towTruck.y, g.z, g.yaw, g.hw, g.hd, 0, false, true});
    }
    buses.update(vdt, worldPos, &drive, &traffic, rideKind == Ride::Bus && fastHeld);
    if (off("buscheck") && rideKind == Ride::Bus) {   // (debug: does the bus you ride ever touch a car, or another bus)
      static std::vector<Collider> cars; static int touching = 0, hits = 0, frames = 0; static double nearest = 99;
      cars.clear(); traffic.fillColliders(cars); buses.fillColliders(cars);
      auto apart = [](const Collider& a, const Collider& b) {   // (the gap along the best parting line; below 0: into each other)
        double best = -1e9;
        for (const Collider* q : {&a, &b}) for (int k = 0; k < 2; k++) {
          const double t = -q->rot + k * PI / 2; const dvec2 n(std::sin(t), std::cos(t));
          auto ext = [&](const Collider& c) { const dvec2 F(std::sin(-c.rot), std::cos(-c.rot)), R(-F.y, F.x); return std::fabs(glm::dot(F, n)) * c.hd + std::fabs(glm::dot(R, n)) * c.hw; };
          best = std::max(best, std::fabs((b.x - a.x) * n.x + (b.z - a.z) * n.y) - ext(a) - ext(b));
        }
        return best;
      };
      Collider me;
      for (const Collider& c : buses.rideBox()) me = c;
      double gap = 99; const Collider* w = nullptr;
      for (const Collider& c : cars) { if (std::hypot(c.x - me.x, c.z - me.z) > 25) continue; const double q = apart(me, c); if (q < gap) { gap = q; w = &c; } }
      frames++; nearest = std::min(nearest, gap);
      static std::vector<std::string> trail;   // (the last 40 frames before a touch: where the bus was, and what it ran into)
      if (w) {
        char s[200];
        const double sy = std::sin(-me.rot), cy = std::cos(-me.rot), dx = w->x - me.x, dz = w->z - me.z;
        std::snprintf(s, sizeof s, "gap %.2f, ahead %.1f, side %.1f, heading %+.2f to its own; ", gap, dx * sy + dz * cy, dx * cy - dz * sy, std::remainder(me.rot - w->rot, 2 * PI));
        trail.push_back(s + buses.debugRide());
        if (trail.size() > 40) trail.erase(trail.begin());
      }
      if (gap < -0.02 && !touching) for (size_t i = 0; i < trail.size(); i += 3) SL_INFO("[buscheck]   %s", trail[i].c_str());
      if (gap < -0.02) { if (!touching++) { hits++; SL_INFO("[buscheck] TOUCHES %s at (%.1f, %.1f): %.2f m into it, %s", w->hd > 3.2 ? "a bus" : "a car", w->x, w->z, -gap, buses.debugRide().c_str()); } }
      else { if (touching) SL_INFO("[buscheck] ... for %d frames", touching); touching = 0; }
      if (frames % 600 == 0) SL_INFO("[buscheck] %d frames at %dx: touched %d times, closest %.2f m, overtakes %d, pushed through %d, %s", frames, fastHeld ? 8 : 1, hits, nearest, buses.overtakes, buses.rams, buses.debugRide().c_str());
    }
    railway.update(vdt, rideKind == Ride::Rail && fastHeld, worldPos);
    express.update(vdt, rideKind == Ride::Express && fastHeld, worldPos);
    if (rideKind == Ride::Rail) railway.drawInfo(*dev, resort.fonts());
    buses.drawInfo(*dev, resort.fonts());   // (the sign over the aisle: the next stop)
    if (rideKind == Ride::Express) express.drawInfo(*dev, resort.fonts());   // (express.js drawInfo: the cabin's live trip display)
    perf.add("vehicles (traffic, buses, trains)", perfMs() - pt0);
    const double ptRides = perfMs();
    if (light.night < 0.2f) lampOff = false;
    {   // (it gets light, or a while after they were switched on by day: the car's headlights go off by themselves)
      static double dayT = 0;
      dayT = drive.lights() && light.night < 0.35f && light.snow < 0.55f && roadTunnelDark < 0.05 ? dayT + (paused ? 0 : frameDt) : 0;
      if (dayT > 20) { drive.lightsOff(); dayT = 0; }
    }
    if (rideKind == Ride::None && !paused && lampK > 0.02 + (lampOff ? -1 : 0) && input.takePressed(Action::Lights)) lampOff = !lampOff;
    if (rideKind == Ride::Car) {
      DriveFrameInput dfi;
      dfi.toggleView = input.takePressed(Action::View);
      dfi.toggleLights = input.takePressed(Action::Lights);
      dfi.unstuck = input.takePressed(Action::Unstuck);
      dfi.flip = input.takePressed(Action::Furnish);
      dfi.lookX = paused ? 0 : input.lookX(); dfi.lookY = paused ? 0 : input.lookY();
      dfi.now = simTime; dfi.fovSetting = fovSetting; dfi.between = acc / STEP;
      drive.frame(vdt, dfi);
      dvec3 sp, sf;
      drive.seat(sp, sf);
      player.setSeat(sp, sf);
      rideLine = drive.label() + "   " + std::to_string(int(std::round(drive.speed() * 3.6))) + " km/h";
      if (drive.speed() < 2.0) prompt = "Get out";
      dvec3 ex;
      std::string werkQ;   // (stopped in the Werkstatt's box, damaged: E repairs (werk.interact below), it does not get you out)
      if (interact && !(werk.available() && werk.interact(werkQ, false)) && drive.exit(ex)) { interact = false; standOff(ex, "Parked"); }   // (E used: not also back in at once below)
      else if (drive.wreckOut(ex)) { standOff(ex, "Wrecked \xC2\xB7 it will be towed away"); }   // (drive.js wreckOut: out beside it)
      for (const VehicleEvent& e : drive.events) {
        const float a = e.amount;
        using On = VehicleEvent::On;
        // (what was hit gives the sound its colour; the car's own bodywork is in every harder one)
        const char* what = e.on == On::Tree ? "tree" : e.on == On::Rock ? "rock" : e.on == On::Car ? "car" : e.on == On::Lamp ? "metal" : e.on == On::Snow ? "snow" : e.on == On::Net ? "net" : "building";
        switch (e.type) {
          case VehicleEvent::Type::Crash:
            input.rumble(*plat, 0.9f * a, 0.7f * a, 500); audio.carCrash(a);
            if (e.on != On::Car && e.on != On::None) audio.impact(what, a * 0.8f);
            shakeAmt = std::max(shakeAmt, double(a)); fxHit = a;
            break;
          case VehicleEvent::Type::Knock: input.rumble(*plat, 0.6f * a, 0.5f * a, 300); audio.impact(what, a); break;
          case VehicleEvent::Type::Break: input.rumble(*plat, 0.6f * a, 0.5f * a, 300); audio.impact("railtorn", a); break;
          case VehicleEvent::Type::RailHit: input.rumble(*plat, 0.35f * a, 0.35f * a, 160); audio.impact("rail", a); break;
          case VehicleEvent::Type::Land: input.rumble(*plat, 0.3f + 0.5f * a, 0.2f, 140); if (a > 0.1f) audio.impact("snow", a * 0.7f); break;
          default: if (a > 0) { input.rumble(*plat, 0.3f * a, 0.3f * a, 120); if (e.on != On::Pole) audio.impact(e.on == On::None ? "snow" : what, a * 0.6f); } break;   // (a pole knocked over is heard where it stands: breakFx)
        }
        if (!e.text.empty()) { toast = e.text; toastUntil = simTime + 2; }
        if (e.type == VehicleEvent::Type::Knock || e.type == VehicleEvent::Type::Crash) oddJobs.onCarKnock(e.type == VehicleEvent::Type::Crash);
      }
      drive.events.clear();
      for (const Drive::Knocked& k : drive.knocked) { if (k.rail) breakFx.breakRail(k.idx, k.vx, k.vz, simTime, nullptr, cam.pos); else breakFx.knockCollider(k.idx, k.vx, k.vz, simTime, &audio, cam.pos); }
      drive.knocked.clear();
    } else if (rideKind == Ride::Bus) {
      BusLine::RideState rs = buses.rideState();
      player.setSeat(rs.seat, rs.fwd);
      rideLine = rs.arrived || trainOff.on ? rs.hint : rs.hint + "   hold " + prompts::K(input, Action::Jump);
      // (Dec 29 2026) up the steps to your seat and out again at your stop, the bus waiting for it with its door open
      const TrainRide tr = buses.walkRide();
      const bool going = trainStep.on;
      buses.settled = !going;
      if (going) { interact = false; if (!trainStep.out) trainStep.again(tr, 0.95); if (!paused) trainStep.step(frameDt); if (tr.speed > 0.3) trainStep.rolling(); }
      auto offBus = [&] {
        const bool walked = trainOff.on;
        buses.abort(); buses.settled = true;
        if (walked) { softRide = true; camOut = {0, cam.pos, dvec3(cam.forward())}; }
        trainStep.on = false; trainOff.on = false;
        standOff(rs.arrived ? rs.exit : trainOff.exit, ""); toast = rs.hint; races.guideFrom(player.pos, "");
      };
      if (trainOff.on) { if (!trainStep.on || tr.speed > 0.3) offBus(); }
      else if (rs.arrived && !going) {
        if (buses.doorOpen() > 0.5) {
          if (!seatView) { seatView = ownEyes = true; rideCamReady = false; }
          double wait = 0;
          if (mp.active() && mpSeatNo >= 0) {   // (two side by side: the one on the aisle first)
            const auto& L = transport.bus.seats;
            for (int o : mpSeatsOf(mp.mySeat)) if (o >= 0 && o != mpSeatNo && size_t(o) < L.size() && size_t(mpSeatNo) < L.size()) {
              const auto& a = L[size_t(o)].p; const auto& b = L[size_t(mpSeatNo)].p;
              if (std::fabs(a.z - b.z) < 0.3f && a.x * b.x > 0 && std::fabs(a.x) < std::fabs(b.x)) wait = 1.3;
            }
          }
          trainOff.on = true; trainOff.exit = rs.exit;
          trainStep.way = TrainWalk::busWay();
          trainStep.leave(tr, tr.doorSide, 0.95, wait);
        }
      }
    } else if (rideKind == Ride::Rail || rideKind == Ride::Express) {
      TrainRide tr = rideKind == Ride::Rail ? railway.ride() : express.ride();
      player.setSeat(tr.seat, tr.fwd);
      rideLine = tr.arrived || trainOff.on || (tr.atStop && !tr.stop.empty()) ? tr.hint : tr.hint + "   hold " + prompts::K(input, Action::Jump);
      // (on your way to your seat or out of the train: nothing else meanwhile; out at the platform the ride is over)
      const bool going = trainStep.on;
      railway.settled = express.settled = !going;
      if (going) { interact = false; trainStep.again(tr, 0.95); if (!paused) trainStep.step(frameDt); if (tr.speed > 0.3) trainStep.rolling(); }
      auto offAt = [&](const dvec3& e, const std::string& what, const std::string& guide) {
        if (rideKind == Ride::Rail) railway.abort(); else express.abort();
        if (trainOff.on) { softRide = true; camOut = {0, cam.pos, dvec3(cam.forward())}; }
        trainStep.on = false; trainOff.on = false;
        standOff(e, what);
        if (!guide.empty()) races.guideFrom(player.pos, guide);
      };
      auto goOut = [&](const dvec3& to, const std::string& what, const std::string& guide) {   // (seen with your own eyes: up, along the aisle and out of the door)
        // (Dec 29 2026) off the Express you stand on the platform outside your own door, looking along it: the stations'
        // own points lie right behind their houses, and the camera stood inside
        dvec3 e = to;
        if (rideKind == Ride::Express || tr.outdoors) {   // (the mountain train's too: under the eaves of its station the roof hid you)
          const dvec3 p = dvec3(tr.car * glm::dvec4((tr.doorSide < 0 ? -1 : 1) * (tr.outdoors ? 3.7 : 5.4), 0, TrainWalk::door(tr.seatLocal.z), 1)), ax = dvec3(tr.car[2]);
          e = dvec3(p.x, p.z, std::atan2(ax.x, ax.z) + (ax.x * (to.x - p.x) + ax.z * (to.y - p.z) < 0 ? PI : 0));
        }
        const bool about = rideKind == Ride::Express && express.walking();
        if (about) { express.sitDown(); tr = express.ride(); if (express.walking()) { offAt(e, what, guide); return; } }
        else if (!seatView) { seatView = ownEyes = true; trainView = 0; rideCamReady = false; }
        trainOff.on = true; trainOff.exit = e; trainOff.what = what; trainOff.guide = guide;
        // (online, two side by side: the one on the aisle first, or they stand up into each other)
        double wait = 0;
        if (mp.active() && mpSeatNo >= 0) {
          const auto& L = transport.rail.seats;
          const int per = int(L.size());
          for (int o : mpSeatsOf(mp.mySeat)) if (per > 0 && o >= 0 && o != mpSeatNo && o / per == mpSeatNo / per) {
            const auto& a = L[size_t(o % per)]; const auto& b = L[size_t(mpSeatNo % per)];
            if (std::fabs(a.z - b.z) < 0.3 && a.x * b.x > 0 && std::fabs(a.x) < std::fabs(b.x)) wait = 1.3;
          }
        }
        trainStep.way = TrainWalk::trainWay();
        trainStep.leave(tr, tr.doorSide, 0.95, wait);
        if (about) trainStep.from(tr, cam.pos, dvec3(cam.forward()));
      };
      const bool shut = trainStep.shut(tr);   // (its doors close before you are there: a dip to dark and you are off, not through them)
      if (shut) trainOff.on = false;
      if (trainOff.on || shut) { if (shut || !trainStep.on || tr.speed > 0.3) offAt(trainOff.exit, trainOff.what, trainOff.guide); }
      else if (going && !tr.arrived) {}
      else if (rideKind == Ride::Express && !tr.arrived && !menus.isOpen()) {
        // (express.js updateWalk: E stands you up from your seat and sits you down on the nearest free one; at a stop on
        // the way, where E is for getting off, it is F; W A S D walk, relative to the camera, Shift faster)
        const bool stop = express.atStop();
        if (stop ? input.takePressed(Action::Furnish) : interact) {
          if (!stop) interact = false;
          if (express.walking()) express.sitDown(); else express.standUp(viewBeforeRide == Player::View::First);
          seatYaw = 0; seatPitch = -0.04;
        }
        if (express.walking()) { express.walkStep(frameDt, paused ? 0 : input.moveY(), paused ? 0 : input.moveX(), false); seatView = true; trainView = 0; }   // (no sprinting in the train)
        if (!stop) prompt = !express.walking() ? "Stand up" : express.nearestFreeSeat() >= 0 ? "Sit down" : "";
        else if (tr.stop.empty()) rideLine += "   " + prompts::K(input, Action::Furnish) + (express.walking() ? ": sit down" : ": stand up");
      }
      if (rideKind == Ride::None || trainOff.on) {}
      else if (tr.arrived) goOut(tr.exit, tr.hint, tr.stop);
      else if (tr.atStop && !going) {
        prompt = tr.stop.empty() ? "Get off" : "Get off at " + tr.stop;
        dvec3 ex;
        if (interact && (rideKind == Ride::Rail ? railway.leaveAtStop(ex) : express.leaveAtStop(ex))) { interact = false; goOut(ex, tr.stop.empty() ? "" : "Off at " + tr.stop, ""); }
      }
    } else if (rideKind == Ride::Sled) {
      // (Phase 5) the snowmobile (snowmobile.js)
      Snowmobiles::In si;
      if (!paused) {
        si.throttle = (input.down(Action::Forward) || input.moveY() > 0.5f) ? 1.f : 0.f;
        si.brake = (input.down(Action::Back) || input.down(Action::Brake) || input.moveY() < -0.5f) ? 1.f : 0.f;
        si.steer = -input.moveX();
        si.boost = input.down(Action::Sprint);
        si.handbrake = input.down(Action::Jump);
      }
      rig.sledShape.steer = si.steer;   // (the rider's fists turn the bars: skier.js poseSled)
      if (sleds.update(vdt, si)) { rideKind = Ride::None; rig.skisInRide = true; }
      else {
        dvec3 sp, sf;
        sleds.seat(sp, sf);
        player.setSeat(sp, sf);
        rig.sledShape.up = three::V3(sleds.up());
        rideLine = "Snowmobile   " + std::to_string(int(std::round(sleds.speed() * 3.6))) + " km/h";
        if (sleds.speed() < 1.2) prompt = "Get off";
        if (interact && sleds.getOff()) { interact = false; rideKind = Ride::None; rig.skisInRide = true; }
      }
    } else if (rideKind == Ride::Passenger) {
      // (Phase 6, carride.js) in another player's car: seated in it as it is drawn here; E gets out by your door
      dvec3 sp, sf;
      if (!mp.active() || !mp.ride.on) { rideKind = Ride::None; player.standUp(player.pos.x + 2, player.pos.z, player.heading); }
      else {
        // (vehicles.js seatWorld: the seat point of that car as it is drawn here)
        glm::dmat4 cm(1);
        CarTemplate ct;
        double roll = 0;
        three::V3 pts[4];
        int n = mpCarFrame(mp, vmodels, mp.ride.owner, cm, ct, roll) ? carSeatPoints(ct, pts) : 0;
        if (n > 0) {
          sp = dvec3(cm * glm::dvec4(pts[std::max(0, std::min(mp.ride.seat, n - 1))], 1));
          sf = glm::normalize(dvec3(cm[2][0], 0, cm[2][2]));
          player.setSeat(sp, sf);
        } else if (mp.rideSeat(sp, sf)) player.setSeat(sp, sf);
        rideLine = "Riding with " + mp.ride.owner;
        prompt = "Get out";
        if (interact) {
          interact = false;
          double h = player.heading;
          std::string owner = mp.ride.owner;
          mp.releaseSeat();
          rideKind = Ride::None;
          player.standUp(player.pos.x + std::cos(h) * 1.8, player.pos.z - std::sin(h) * 1.8, h);
          toast = "Out of " + owner + "'s car"; toastUntil = simTime + 2;
        }
      }
    } else if (heli.riding() || ward.seated()) {   // (in the helicopter: yours, the rescue's; the ambulance; a chair by a hospital bed)
      dvec3 sp, sf;
      if (heli.seat(sp, sf) || ward.seat(sp, sf)) player.setSeat(sp, sf);
      rig.skisInRide = false;
      if (heli.active()) { std::string hp; heli.interact(hp, interact); interact = false; }
    } else if (player.mode == PlayerMode::Sit) {
      if (lifts.rideLine()) { rodeLine = lifts.rideLine(); rodeCar = lifts.rideIdx(); rodeUp = lifts.rideUp(); rodeSeat = lifts.rideSeat() >= 0 ? lifts.rideSeat() : 1; if (mp.active() && rodeLine->gondola) lifts.setLate(LiftCrowd::TURN * mpRank(mp.mySeat, rodeSeat)); }
      Lifts::RideState rs = lifts.updateRide();
      if (rs.arrived) leaveLift(rs.exit, "");
      else if (rs.riding) {
        player.setSeat(boarding.seat(rs.seat.pos, paused ? 0 : frameDt), rs.seat.fwd);
        if (!rs.atStop && !lifts.mp() && !opt.autotest && lifts.rideProgress() < 0.93) {
          prompt = "Skip the ride";
          if (interact) { interact = false; pc.fade(); lifts.skipRide(); }
        }
        if (rs.atStop) {
          prompt = "Get off at " + rs.stopName;
          LiftExit ex;
          if (interact && lifts.leaveAtStop(ex)) leaveLift(ex, rs.stopName);
        }
        if (lifts.rideLine()) {
          char b[160];
          if (lifts.mp()) std::snprintf(b, sizeof b, "%s  %3.0f%%", lifts.rideLine()->name.c_str(), lifts.rideProgress() * 100);   // (multiplayer: the speed-up is everyone's, under the status pill)
          else std::snprintf(b, sizeof b, "%s  %3.0f%%   hold %s", lifts.rideLine()->name.c_str(), lifts.rideProgress() * 100,
                        prompts::K(input, Action::Jump).c_str());
          rideLine = b;
        }
      }
    }
    auto sitInBus = [&](int to) {
      rideKind = Ride::Bus;
      player.setSkisOn(false); rig.skisInRide = false;   // (main.js boardBus: skis off, stowed; you are the passenger)
      BusLine::RideState rs = buses.rideState();
      trainWith();
      player.sitOn(rs.seat, rs.fwd);
      stepIn(buses.walkRide(), int(trainPalsAt.size()), TrainWalk::busWay());
      buses.settled = false;
      viewBeforeRide = player.view; restoreView = true; player.view = Player::View::Third;
      rideCamReady = false; seatView = true; seatYaw = -0.35; seatPitch = -0.05;
      toast = "Ski bus to " + buses.stopName(to); toastUntil = simTime + 2;
    };
    // (single player) the bus you called is there and its door open: in
    if (busCall.on) {
      const StopInfo& bs = transport.stops[size_t(busCall.from)];
      if (mp.active() || rideKind != Ride::None || player.mode == PlayerMode::Sit || std::hypot(player.pos.x - bs.x, player.pos.z - bs.z) > 28) { busCall.on = false; buses.dropCall(); }
      else if (buses.ready(busCall.from) && player.mode != PlayerMode::Fall) {
        const int to = busCall.to;
        busCall.on = false;
        if (buses.board(busCall.from, to)) sitInBus(to);
      }
    }
    // (transit.js busGate / busTry) online: waiting at the stop for a shared bus that goes your way; once one stands
    // there (for 4 s more at least) you get on it
    if (mpBusWait.on) {
      const StopInfo& bs = transport.stops[size_t(mpBusWait.from)];
      const std::string to = buses.stopName(mpBusWait.to);
      if (!mp.active() || rideKind != Ride::None || player.mode == PlayerMode::Sit || std::hypot(player.pos.x - bs.x, player.pos.z - bs.z) > 25) {
        if (mp.active() && rideKind == Ride::None) flash("Ski bus \xC2\xB7 you left the stop", Hud::Flash::Good);
        mpBusWait = MpBusWait{};
      } else {
        const std::vector<BusLine::Next> list = buses.mpBuses(mpBusWait.from, mpBusWait.to);
        int pick = -1;
        for (const BusLine::Next& n : list) if (n.wait <= 0 && n.left >= 4) { pick = n.bus; break; }
        if (pick >= 0 && buses.mpBoard(pick, mpBusWait.from, mpBusWait.to)) { const int dest = mpBusWait.to; mpBusWait = MpBusWait{}; sitInBus(dest); SL_INFO("[bus] boarded bus:%d at %s for %s (server %.0f)", pick, bs.name.c_str(), to.c_str(), mp.net.serverNow()); }
        else if (list.empty()) { flash("No bus goes from " + bs.name + " to " + to, Hud::Flash::Bad); mpBusWait = MpBusWait{}; }
        else {
          const int sec = int(std::ceil(std::max(0.0, list[0].wait)));
          char w[32];
          std::snprintf(w, sizeof w, "%d:%02d", sec / 60, sec % 60);
          if (mpBusWaitT < 0) { flash("Ski bus to " + to + " \xC2\xB7 next bus " + (sec > 0 ? std::string("in ") + w : std::string("boarding")) + " \xC2\xB7 wait at the stop", Hud::Flash::Good); mpBusWaitT = 0; }
          toast = "Ski bus to " + to + " \xC2\xB7 " + (sec > 0 ? std::string("next bus in ") + w : std::string("boarding")); toastUntil = simTime + 0.4;
        }
      }
    }
    // (Dec 29 2026, the user: "not everyone on the same train even if they take the train at the same time") online you
    // pick where to and wait at the platform; the shared train takes everybody who stands there
    mpTrain.go = false;
    if (mpTrain.on) {
      const int here = mpTrain.rail ? railway.stationNear(player.pos) : express.stationNear(player.pos);
      const auto bd = mpTrain.rail ? transport.rail.stations[size_t(mpTrain.from)].board : transport.express.stations[size_t(mpTrain.from)].board;
      const bool far = here != mpTrain.from && std::hypot(player.pos.x - bd.x, player.pos.z - bd.y) > (mpTrain.rail ? 32 : 130);   // (you may stroll about the platform while you wait)
      if (rideKind != Ride::None || player.mode == PlayerMode::Sit || rooms.inside() || far) mpTrain = MpTrainWait{};
      else {
        mpTrain.next = mpTrain.rail ? railway.nextTrain(mpTrain.from, mpTrain.up, mpTrain.left) : express.nextTrain(mpTrain.from, mpTrain.to, mpTrain.left);
        const bool there = mpTrain.rail ? railway.doorsOpen(mpTrain.from, mpTrain.up) : express.doorsOpen(mpTrain.from, mpTrain.to);   // (its doors are opening)
        if (there && here == mpTrain.from) { mpTrain.on = false; mpTrain.go = true; }
        else if (mpTrain.next < 0) mpTrain = MpTrainWait{};
        else {
          const int sec = int(std::ceil(mpTrain.next));
          char w[48];
          std::snprintf(w, sizeof w, sec > 0 ? "Next train in %d:%02d" : mpTrain.left < 6 ? "The doors are closing" : "Boarding", sec / 60, sec % 60);
          toast = w; toastUntil = simTime + 0.4;
        }
      }
    }
    const bool autoOk = started && !paused && !races.active() && !rooms.inside() && !shops.inside() && rideKind == Ride::None && (player.mode == PlayerMode::Ski || player.mode == PlayerMode::Walk) && !player.airborne();
    auto autoHere = [&](const std::string& key, const dvec2& way, double still = 0.8) { return autoOk && glm::length(way) > 1e-6 && autoIn.here(key, player.pos, way, player.heading, player.speed(), frameDt, still); };
    if (rideKind == Ride::None && player.mode != PlayerMode::Sit && player.mode != PlayerMode::Fall && transport.loaded()) {
      // a car (yours: drive; at the Autohaus: buy), a ski bus stop, a railway station, a Legacy Express station
      std::string cp = drive.prompt(player.pos, true);
      int stop = cp.empty() ? buses.stopNear(player.pos) : -1;
      // (right in front of the board that takes you to the other train, E means the board, also while a train stands at the platform)
      const bool atBoard = !mpTrain.on && !mpTrain.go && travelPick.kind == 0 && changeSigns.at(player.pos) >= 0;
      int rst = cp.empty() && stop < 0 && !atBoard ? railway.stationNear(player.pos) : -1;
      int xst = cp.empty() && stop < 0 && rst < 0 && !atBoard ? express.stationNear(player.pos) : -1;
      if (!cp.empty()) {
        prompt = cp;
        if (interact && drive.interact(player.pos)) {
          interact = false;
          if (drive.active()) {
            rideKind = Ride::Car;
            if (mp.active()) for (const auto& e : drive.parked)
              if (e.driving && e.owned && !e.plate.empty() && e.plate != save.rentalPlate) {
                std::string plate = e.plate;
                mp.carSwitch(plate, [&, plate](bool ok, const nlohmann::json&) { if (ok) save.rentalPlate = plate; });
              }
            player.setSkisOn(false);
            dvec3 sp, sf;
            drive.seat(sp, sf);
            player.sitOn(sp, sf);
            toast = drive.label(); toastUntil = simTime + 2;
          }
        }
      } else if (stop >= 0) {
        std::vector<int> dests = buses.destinations(stop);
        if (!dests.empty()) {
          // E: the route picker (main.js openBusMap): every stop the bus drives to, on the map
          int k = ((busDestSel % int(dests.size())) + int(dests.size())) % int(dests.size());
          prompt = busCall.on ? "" : "Take the ski bus";
          if (!busCall.on && !(travelPick.kind == 1 && travelPick.from == stop) && (interact || (!mpBusWait.on && autoHere("bus" + std::to_string(stop), buses.wayIn(stop, player.pos))))) {
            interact = false;
            TrailMap::Travel T = tmap.busTravel(stop, dests);
            for (auto& d : T.dests) { int to = d.id; d.act = [&travelPick, stop, to] { travelPick = {1, stop, to, true}; }; if (to == dests[size_t(k)]) T.focus = int(&d - T.dests.data()); }
            tmap.openTravel(std::move(T));
            plat->setRelativeMouse(false);
          }
          bool picked = travelPick.kind == 1 && travelPick.from == stop;
          if (picked) { for (size_t i = 0; i < dests.size(); i++) if (dests[i] == travelPick.to) { k = int(i); busDestSel = k; } travelPick = {}; }
          if (picked && mp.active()) { picked = false; interact = false; mpBusWait = {true, stop, dests[size_t(k)]}; mpBusWaitT = -1; }   // (online: wait for the shared bus)
          if (picked && buses.callIn(stop, dests[size_t(k)])) { interact = false; busCall = {true, stop, dests[size_t(k)]}; toast = "Ski bus to " + buses.stopName(dests[size_t(k)]); toastUntil = simTime + 2; }
        }
      } else if (rst >= 0) {
        // E: the route picker (main.js openRailMap): every other station, uphill the fare or the day pass, downhill free
        prompt = "Ride the " + transport.rail.name;
        dvec2 rway = railway.openDoor(rst, player.pos);
        const bool rdoor = glm::length(rway) > 0.1;
        if (!rdoor) rway = railway.edge(rst, player.pos);
        if (!(travelPick.kind == 2 && travelPick.from == rst) && (interact || (!mpTrain.on && !mpTrain.go && autoHere("rail" + std::to_string(rst), rway, rdoor ? 0.4 : 1.2)))) {
          interact = false;
          TrailMap::Travel T = tmap.railTravel(rst, save.hasPass(), save.money);
          for (auto& d : T.dests) { bool up = d.id == 1; d.act = [&travelPick, rst, up] { travelPick = {2, rst, 0, up}; }; }
          tmap.openTravel(std::move(T));
          plat->setRelativeMouse(false);
        }
        bool railPicked = travelPick.kind == 2 && travelPick.from == rst;
        bool down = railPicked && !travelPick.up;
        if (railPicked) { travelPick = {}; interact = true; }
        if (railPicked) { interact = false; railway.bringIn(rst, !down, 8); mpTrain = MpTrainWait{true, true, !down, rst, -1}; }   // (online: the shared train; everybody at the platform gets on the same one)
        if (mpTrain.go && mpTrain.rail && mpTrain.from == rst) { mpTrain.go = false; interact = true; down = !mpTrain.up; }
        if (interact && !railway.trainReady(rst, !down)) { interact = false; flash("No train at the platform \xC2\xB7 wait for the next one (multiplayer: on the shared timetable)", Hud::Flash::Bad); }
        if (interact) trainWith();
        bool railPaid = interact && (down || save.hasPass() || spend(transport.rail.price));
        if (railPaid && !railway.board(rst, !down) && !down && !save.hasPass()) save.money += transport.rail.price;   // (no train: refunded)
        else if (railPaid) {
          interact = false;
          rideKind = Ride::Rail;
          rig.skisInRide = false;   // (main.js boardRail: the gear hidden, you are the passenger in the window seat)
          viewBeforeRide = player.view; restoreView = true; player.view = Player::View::Third;
          rideCamReady = false; seatView = true; seatYaw = 0; seatPitch = -0.04; trainFov = -1;   // (railway.js board: the seat view; R: outside)
          throughDoor(railway);
          toast = transport.rail.name + (down ? std::string() : save.hasPass() ? std::string(" \xC2\xB7 Day pass") : " \xC2\xB7 -$" + std::to_string(transport.rail.price)); toastUntil = simTime + 2;
        }
      } else if (xst >= 0 && express.stationCount() > 1) {
        // E: the route picker (main.js openExpress): every other station with its race, the fare or the day pass
        int n = int(express.stationCount()) - 1;
        int k = ((expressDestSel % n) + n) % n;
        int dest = k >= xst ? k + 1 : k;
        prompt = "Ride the " + transport.express.name;
        dvec2 xway = express.openDoor(xst, player.pos);
        const bool xdoor = glm::length(xway) > 0.1;
        if (!xdoor) xway = express.edge(xst, player.pos);
        if (!(travelPick.kind == 3 && travelPick.from == xst) && (interact || (!mpTrain.on && !mpTrain.go && autoHere("express" + std::to_string(xst), xway, xdoor ? 0.4 : 1.2)))) {
          interact = false;
          TrailMap::Travel T = tmap.expressTravel(xst, save.hasPass(), save.money);
          for (auto& d : T.dests) {
            int to = d.id;
            d.act = [&travelPick, xst, to] { travelPick = {3, xst, to, true}; };
            if (to == dest) T.focus = int(&d - T.dests.data());
          }
          tmap.openTravel(std::move(T));
          plat->setRelativeMouse(false);
        }
        bool xPicked = travelPick.kind == 3 && travelPick.from == xst && travelPick.to >= 0;
        if (xPicked) { dest = travelPick.to; expressDestSel = dest > xst ? dest - 1 : dest; travelPick = {}; interact = true; }
        if (xPicked) { interact = false; express.bringIn(xst, dest, 8); mpTrain = MpTrainWait{true, false, true, xst, dest}; }
        if (mpTrain.go && !mpTrain.rail && mpTrain.from == xst) { mpTrain.go = false; interact = true; dest = mpTrain.to; }
        if (interact && !express.trainReady(xst, dest)) { interact = false; flash("No train at the platform \xC2\xB7 wait for the next one (multiplayer: on the shared timetable)", Hud::Flash::Bad); }
        if (interact) trainWith();
        bool xPaid = interact && (save.hasPass() || spend(transport.express.price));
        if (xPaid && !express.board(xst, dest)) { if (!save.hasPass()) save.money += transport.express.price; }
        else if (xPaid) {
          interact = false;
          rideKind = Ride::Express;
          rig.skisInRide = false;
          viewBeforeRide = player.view; restoreView = true; player.view = Player::View::Third;
          rideCamReady = false; seatView = true; trainView = 0; seatYaw = 0; seatPitch = -0.04; trainFov = -1;   // (express.js board: the seat view; R: outside, then trackside)
          throughDoor(express);
          toast = transport.express.name + " to " + express.station(dest).name + (save.hasPass() ? std::string(" \xC2\xB7 Day pass") : " \xC2\xB7 -$" + std::to_string(transport.express.price)); toastUntil = simTime + 2;
        }
      }
    }
    // (Phase 6) beside another player's car: ask for a ride
    if (mp.active() && started && rideKind == Ride::None && prompt.empty() && player.mode != PlayerMode::Sit && player.mode != PlayerMode::Fall && !rooms.inside()) {
      std::string owner;
      if (mp.carNear(player.pos, 2.2, owner) >= 0) {
        prompt = "Ask " + owner + " for a ride";
        if (interact) { interact = false; askRide(owner); }
      }
    }
    if (midGear && !player.changing()) { const Lifts::Station s = *midGear; midGear.reset(); if (!player.skisOn && player.mode == PlayerMode::Walk && rideKind == Ride::None) boardLift(s, true); }
    // (Phase 6, transit.js) a seat in the server's registry on the shared bus / train / cabin you ride (the others see
    // you seated in it; a full vehicle says so), SPACE held on a shared timeline (the line speeds up only while everyone
    // aboard holds it)
    // (transit.js update: liftQueue / liftWait / liftTry) the cabin you wait for: still at the station? is it there?
    if (mp.active() && (mpLift.wait || mpLift.queued) && mpLift.st.line) {
      LiftLine& l = *mpLift.st.line;
      const bool gone = std::hypot(player.pos.x - mpLift.near.x, player.pos.z - mpLift.near.y) > 36 || player.mode == PlayerMode::Sit || rideKind != Ride::None;
      if (mpLift.queued) {
        if (gone) mpLift.queued = false;
        else if (!mpLift.pending) { const LiftLine::Next nc = l.nextCar(Lifts::boardTarget(l, mpLift.up, mpLift.st.mid)); if (nc.idx >= 0 && "L" + std::to_string(&l - lifts.lines().data()) + "-" + std::to_string(nc.idx) != mpLift.full) { mpLift.queued = false; boardLiftFn(mpLift.st, mpLift.up); } }
      } else if (gone) { mpLift.wait = false; mp.releaseSeat(); mpSeatWant.clear(); }
      else {
        // the cabin as drawn here: you get in once it has come round to the boarding point, or while it still crawls
        // out of the station when the seat came late; before that the countdown runs
        const double L2 = 2 * l.L, s = l.s[size_t(mpLift.idx)], v = l.speedAt(s);
        auto pm = [&](double a) { return std::fmod(std::fmod(a, L2) + L2, L2); };
        const double ahead = pm(s - mpLift.target), behind = pm(mpLift.target - s);
        const bool onFoot = boarding.boarding() && boarding.shared();   // (you walk to it: seated when you are there)
        if (!onFoot && ahead < std::max(1.2 * v, l.hasDwell ? l.dwell.half : 0.0)) { mpLift.ready = true; boardLiftFn(mpLift.st, mpLift.up); mpLift.ready = false; mpLift.wait = false; if (!lifts.riding()) { mp.releaseSeat(); mpSeatWant.clear(); } }
        else if (onFoot ? ahead < l.L && ahead > 7 : ahead < behind) { mpLift.wait = false; boarding.stop(); boardLiftFn(mpLift.st, mpLift.up); }   // (it went by: the next one)
        else if (onFoot && ahead < l.L) {}
        else { const int sec = int(std::ceil(std::max(0.0, l.travelTime(s, behind)))); toast = sec > 1 ? std::string("Your ") + (l.gondola ? "cabin" : "chair") + " comes in " + std::to_string(sec) + " s" : std::string("Boarding"); toastUntil = simTime + 0.4; }
      }
    }
    if (mp.active() && !(mpLift.wait || mpLift.pending)) {
      std::string k, v, line;
      int n = 0;
      double rate = 1;
      if (rideKind == Ride::Bus && buses.rideBus() >= 0) { k = "bus"; v = "bus:" + std::to_string(buses.rideBus()); n = buses.seatCount(); rate = 8; line = buses.rideLine(); }
      else if (rideKind == Ride::Rail && railway.rideTrain() >= 0) { k = "train"; v = "rail-" + std::to_string(railway.rideTrain()); n = railway.seatCount(); rate = 6; line = "rail"; }
      else if (rideKind == Ride::Express && express.riding()) { k = "express"; v = express.rideVehicle(); n = 192; rate = transport.express.fast; line = express.rideDir() > 0 ? "e" : "w"; }
      else if (rideKind == Ride::None && player.mode == PlayerMode::Sit && lifts.riding()) { v = lifts.rideVehicle(k, n); rate = 16; line = "L" + std::to_string(lifts.rideLine() - lifts.lines().data()); }
      std::string want = k.empty() || v.empty() ? std::string() : k + "|" + v;
      if (want != mpSeatWant && rideKind != Ride::Passenger) {
        mpSeatWant = want;
        mpSeatNo = -1;
        railway.taken = express.taken = mpSeatsOf(want);
        int before = 0;   // (those who get in with you and have no seat yet)
        if (k == "train" || k == "express") {
          auto so = mp.seats.find(want);
          for (int id : trainPals) { bool has = false; if (so != mp.seats.end() && so->second.is_array()) for (const auto& e : so->second) has = has || (e.is_array() && e.size() > 1 && e[1].is_number() && e[1].get<int>() == id); before += !has; }
        }
        const int ask = k == "train" ? railway.pickSeat(before) : k == "express" ? express.pickSeat(before) : -1;   // (beside the others aboard)
        mpSeatAsk = ask; mpSeatAt = simTime;
        if (want.empty()) mp.releaseSeat();
        else mp.claimSeat(k, v, n, [&, k](bool ok, const nlohmann::json& d) {
          mpSeatNo = ok ? d.value("seat", -1) : -1;
          if (ok && k == "train") railway.setRideSeat(mpSeatNo);   // (your own view from the seat the others see you in)
          if (ok && k == "express") express.setRideSeat(mpSeatNo);
          if (!ok && d.value("err", std::string()) == "full") flash("Full (" + std::to_string(d.value("taken", 0)) + "/" + std::to_string(d.value("n", 0)) + ") \xC2\xB7 you ride standing", Hud::Flash::Bad);
        }, ask);
      }
      if (!want.empty() && !line.empty()) mp.holdSkip(k, v, fastHeld, rate, line);
      if (k == "train" || k == "express") railway.taken = express.taken = mpSeatsOf(want);
      // (two of you got in at the same moment and asked for the same seat: one has it, the other was given the first free
      // one of the whole train: that one moves over, beside the friend)
      if ((k == "train" || k == "express") && mpSeatAsk >= 0 && mp.mySeat == want && mpSeatNo >= 0 && simTime > mpSeatAt + 0.7) {
        const int had = mpSeatAsk, seat = k == "train" ? railway.pickSeat() : express.pickSeat();
        mpSeatAsk = -1;
        if (mpSeatNo != had && seat >= 0 && seat != mpSeatNo) {
          mpSeatNo = -1;
          mp.releaseSeat();
          mp.claimSeat(k, v, n, [&](bool ok, const nlohmann::json& d) {
            if (!ok) return;
            mpSeatNo = d.value("seat", -1);
            railway.setRideSeat(mpSeatNo); express.setRideSeat(mpSeatNo);
          }, seat);
        }
      }
      // (walked through the carriage and sat down elsewhere: that seat is yours for the others too)
      if (k == "express" && mp.mySeat == want && mpSeatNo >= 0 && !express.walking() && express.rideSeat() >= 0 && express.rideSeat() != mpSeatNo) {
        const int seat = express.rideSeat();
        mpSeatNo = -1;
        mp.releaseSeat();
        mp.claimSeat(k, v, n, [&](bool ok, const nlohmann::json& d) { if (ok) { mpSeatNo = d.value("seat", -1); express.setRideSeat(mpSeatNo); } }, seat);
      }
      if (k == "bus" && mp.mySeat == want && mpSeatNo >= 0) buses.setRideSeat(mpSeatNo);   // (you sit in the seat the server gave you)
      // (transit.js rideLineFor / seatText / session.js skipLine) your seat, who is aboard, the shared speed-up
      mp.rideInfo.clear();
      if (!want.empty() && mp.mySeat == want && mpSeatNo >= 0 && n > 0) {
        const int cars = k == "train" || k == "express" ? 4 : 1, per = std::max(1, n / cars);
        std::string t = (cars > 1 ? "Carriage " + std::to_string(mpSeatNo / per + 1) + " \xC2\xB7 seat " : std::string("Seat ")) + std::to_string(mpSeatNo % per + 1);
        auto so = mp.seats.find(want);
        const size_t aboard = so != mp.seats.end() && so->second.is_array() ? so->second.size() : 0;
        if (aboard > 1) t += " \xC2\xB7 " + std::to_string(aboard) + " aboard";
        if (auto sk = mp.skips.find(want); sk != mp.skips.end() && sk->second.value("aboard", 0) > 1)
          t += sk->second.value("active", false) ? std::string("\nSpeeding up") : "\n" + std::to_string(sk->second.value("holding", 0)) + " of " + std::to_string(sk->second.value("aboard", 0)) + " hold " + prompts::K(input, Action::Jump) + " to go faster";   // (a line of its own)
        mp.rideInfo = t;
      }
    } else if (!mp.active()) { mpSeatWant.clear(); mp.rideInfo.clear(); }
    // (Phase 5) the medical centre, the chalets, the races (start houses, bus race boards, the RACING stand), the job boards
    // and a job's own spots
    // the walk-in ski shop: what you stand in front of: a pair of skis on the wall (buy / equip), the clerk, the mirror's
    // podium (outfits), the door
    if (started && rooms.room() == Interiors::Room::Shop && !menus.isOpen() && !shopRoom.viewing()) {
      if (const RoomDef::Hit* h = shopRoom.inReach()) {
        if (h->kind == "door") { prompt = "Leave the shop"; if (interact) { interact = false; shopRoom.leave(); } }
        else if (h->kind == "clerk") {   // (main.js shopAction: the conversation look, the clerk's line)
          prompt = "Talk to the shop clerk";
          if (interact) { interact = false; shopRoom.talk("Shop clerk", "Ski Shop", player.hasSkis ? "Back for an upgrade? Faster skis glide a little quicker and hold an edge better."
                                                                                              : "Gr\xC3\xBC" "ezi! You have everything except skis. The rental pair is on the left; the race skis are further along the wall."); }
        }
        else if (h->kind == "outfits") { prompt = "Outfits \xC2\xB7 jackets, helmets, goggles"; if (interact) { interact = false; outfitShop.open(); } }
        else if (const SkiDef* sk = skiById(h->id)) {
          const bool owned = save.ownsSki(sk->id), eq = save.skis == sk->id, afford = save.money >= sk->price;
          prompt = eq ? std::string(sk->name) + " \xC2\xB7 equipped" : owned ? std::string("Equip ") + sk->name
                 : std::string("Buy ") + sk->name + " \xC2\xB7 " + fmtM(sk->price) + (afford ? "" : " (not enough money)");
          if (interact) { interact = false; if (!eq) skiAction(sk->id); }
        }
      }
    }
    // the Autohaus showroom (carrental.js frame / carrentalroom.js update): what the crosshair is on within 7 m: a car on
    // show (the configurator on that very car), the salesman (his talk), the door
    if (started) shops.update();
    if (started) screens.update(paused ? 0 : frameDt, cam.pos);
    if (started) showroom.update(frameDt, menus.isOpen(), menus.customOpen("carconfig"));
    if (started && rooms.room() == Interiors::Room::Autohaus && !menus.isOpen()) {
      if (const RoomDef::Hit* h = rooms.aim(cam.pos, cam.forward(), 7)) {
        if (h->kind == "door") { prompt = "Leave the Autohaus"; if (interact) { interact = false; audio.play("click"); rooms.leave(); } }
        else if (h->kind == "clerk") { prompt = "Talk to the salesman"; if (interact) { interact = false; audio.play("click"); clerkDialog(); } }
        else if (h->kind == "car") {
          int mine = 0;
          for (const Save::Car& c : save.garage) mine += c.id == h->id;
          prompt = mine ? h->name + " \xC2\xB7 yours: " + std::to_string(mine) + " \xC2\xB7 buy another \xC2\xB7 take it out \xC2\xB7 sell" : "Buy " + h->name;
          if (interact) { interact = false; audio.play("click"); openCarSale(h->id); }
        }
      }
    }
    if (started && rideKind == Ride::None && prompt.empty() && player.mode != PlayerMode::Sit && player.mode != PlayerMode::Fall && !races.active()) {
      std::string p5;
      bool used = heli.interact(p5, interact) || ward.interact(p5, interact) || chalets.interact(p5, interact) || races.interact(p5, interact) || oddJobs.interact(p5, interact) ||
                  sleds.interact(p5, interact);
      if (sleds.active()) { rideKind = Ride::Sled; rig.skisInRide = false; }
      if (!p5.empty()) prompt = p5;
      if (used) interact = false;
    }
    if (started && (ward.inBed() || ward.seated())) { std::string wp; if (ward.interact(wp, interact)) interact = false; prompt = wp; }   // (in your hospital bed, on a chair by one)
    chalets.lookHeld = (ev.mouseButtons & 2) != 0;
    if (started && !menus.isOpen() && !tmap.isOpen()) chalets.update(frameDt, cam, nav);
    // (build mode's CURSOR: the mouse free over the catalogue and the room; taken back with TAB / on leaving it)
    if ((!opt.autotest || atRealKeys) && started && !menus.isOpen() && !tmap.isOpen()) {
      static bool buildFree = false;
      const bool wantFree = chalets.wantsFreeMouse();
      if (wantFree != buildFree) { buildFree = wantFree; plat->setRelativeMouse(!wantFree); }
    }
    // (Phase 4) the shops and counters on foot: the ski shop, the ticket seller, the Autohaus counter (your cars), the
    // huts; in your car at the Werkstatt: the repair
    if (werk.available()) {
      // (werkstatt.js interaction: your car in the yellow box, stopped: E repairs it (not getting out); on foot: at the workbench)
      std::string wp;
      if (started && (rideKind == Ride::Car || rideKind == Ride::None) && !menus.isOpen() && werk.interact(wp, interact)) { prompt = wp; interact = false; }
    } else if (rideKind == Ride::Car && werkstattLot && drive.speed() < 2.0 && prompt.rfind("Get out", 0) == 0) {
      dvec3 cp = drive.pos();
      double wx = werkstattLot->ex != 0 ? werkstattLot->ex : werkstattLot->x, wz = werkstattLot->ez != 0 ? werkstattLot->ez : werkstattLot->z;
      if (std::hypot(cp.x - wx, cp.z - wz) < 26 || std::hypot(cp.x - werkstattLot->x, cp.z - werkstattLot->z) < 26) {
        int fee = repairCost(drive.damage() / 100);
        prompt = fee > 0 ? "Werkstatt \xC2\xB7 repair " + fmtM(fee) : "Werkstatt \xC2\xB7 nothing to repair";
        if (interact && !menus.isOpen()) {
          interact = false;
          int idx = -1;
          for (size_t i = 0; i < drive.parked.size(); i++) if (drive.parked[i].driving) idx = int(i);
          openWerkstatt(idx);
        }
      }
    }
    if (rideKind == Ride::None && prompt.empty() && player.mode != PlayerMode::Sit && player.mode != PlayerMode::Fall && started) {
      auto near = [&](double x, double z, double r) { return std::hypot(player.pos.x - x, player.pos.z - z) < r; };
      dvec2 autoOut(0, 1);
      // (main.js enterShop: E in front of the door (village.js: 3.2 m round the point in front of it), in behind a fade;
      // without the exported room: the card)
      bool atShop = false;
      if (shops.interact(prompt, interact)) interact = false;
      if (!prompt.empty() || shops.inside()) atShop = true;
      else if (shopRoom.available()) { if (shopRoom.interact(prompt, interact)) interact = false; atShop = !prompt.empty(); }
      else if (near(-40, -18, 12)) { atShop = true; prompt = "Ski shop \xC2\xB7 skis and outfits"; if (interact) { interact = false; openSkiShop(); } }
      if (atShop) {}
      else if (const int cb = changeSigns.at(player.pos); cb >= 0) {   // (to the other train: behind the fade, in front of its board)
        prompt = std::string("Change to the ") + changeSigns.train(cb);
        if (interact) {
          interact = false;
          const dvec3 to = changeSigns.across(cb);
          if (!opt.autotest && !mptest) trans.teleport(changeSigns.train(cb));
          player.teleport(to.x, to.y, to.z); streamIn = true;
        }
      }
      else if (dvec3 dp; transport.loaded() && (showroom.doorSpot(dp, autoOut) ? near(dp.x, dp.z, 2.6) : near(transport.autohaus.x, transport.autohaus.z, 12))) {
        // (carrental.js interaction / enter / leave: within 2.6 m of the sliding doors, through a fade into the showroom;
        // out again 0.8 m in front of them, facing the road. Without the exported room: the card)
        prompt = playData.autohaus.ok ? "Autohaus" : "Autohaus \xC2\xB7 my cars";
        if (interact) {
          interact = false;
          if (!playData.autohaus.ok) openGarage();
          else {
            const dvec3 back = dp + dvec3(autoOut.x, 0, autoOut.y) * 0.8;
            const double backYaw = std::atan2(autoOut.x, autoOut.y);
            audio.play("click");
            pc.fade();
            showroom.requestEnter([&, back, backYaw]() { rooms.enter(Interiors::Room::Autohaus, [&, back, backYaw]() { pc.fade(); player.teleport(back.x, back.z, backYaw); }); });
          }
        }
      }
      else if (!playData.hutDoors.empty()) {
        // (village.js / main.js: within 3.5 m of the spot in front of a hut's door; the card names the nearest hut)
        for (const auto& hd : playData.hutDoors) if (near(hd[0], hd[1], hd[2])) {
          prompt = "Mountain hut \xC2\xB7 hot chocolate $" + std::to_string(Prices::hotChocolate);
          if (interact) { interact = false; std::string nm = "Gipfel H\xC3\xBCtte"; double bd = 1e30; for (const Hut& h : huts) { const double dd = std::hypot(h.x - hd[0], h.z - hd[1]); if (dd < bd) { bd = dd; nm = h.name; } } openHut(nm); }
          break;
        }
      }
      else for (const Hut& h : huts) if (near(h.x, h.z, 13)) { prompt = h.name + " \xC2\xB7 hot chocolate $" + std::to_string(Prices::hotChocolate); if (interact) { interact = false; openHut(h.name); } break; }
    }
    if (boarding.boarding() && mp.active()) {
      if (boarding.waiting() && boarding.eta() > 3) { prompt = "Leave the queue"; if (interact || input.takePressed(Action::Back)) { interact = false; boarding.stop(); mpLift.wait = false; mp.releaseSeat(); mpSeatWant.clear(); } }
    } else if (boarding.boarding()) {
      // (on the way to the car: once more takes you straight in; walking away with the stick or keys leaves the queue)
      LiftLine& bl = *boarding.line();
      if (boarding.queueing()) prompt = "Leave the queue";
      if (boarding.queueing() && boarding.ahead() >= (bl.gondola ? bl.seatCount() : 2)) { toast = std::to_string(boarding.ahead()) + (boarding.ahead() == 1 ? " place" : " places") + " to the front"; toastUntil = simTime + 0.3; }
      if (boarding.waiting() && boarding.eta() > 1) { toast = std::string("Next ") + (bl.gondola ? "cabin" : "chair") + " in " + std::to_string(int(std::ceil(boarding.eta()))) + " s"; toastUntil = simTime + 0.3; }
      if (boarding.queueing() && (interact || input.takePressed(Action::Back))) { interact = false; boarding.stop(); }
    } else if (drags.active()) {
      // (Dec 31 2026, the user: "make sure you can go 2x speed on the button lift or skip it": Space held runs it twice as fast, E
      // takes you straight to the top; turning away leaves the queue, and on the way up it lets go)
      const bool up = drags.pulled();
      if (up) for (const DragLifts::Line& l : drags.lines()) if (std::hypot(player.pos.x - (l.b.x + l.t.x) * 0.5, player.pos.z - (l.b.y + l.t.y) * 0.5) < l.L * 0.5 + 6) { rideLine = l.name + "   hold " + prompts::K(input, Action::Jump); break; }
      prompt = up ? "Skip the ride" : "Leave the queue";
      if (!up && drags.myWait() > 1.5) { toast = "Next plate in " + std::to_string(int(std::ceil(drags.myWait()))) + " s"; toastUntil = simTime + 0.3; }
      if (interact) { interact = false; if (up) { pc.fade(); drags.skip(player); } else drags.stop(); }
      else if (input.takePressed(Action::Back)) { if (up) drags.letGo(player); else drags.stop(); }
    } else if (int dl = -1; rideKind == Ride::None && prompt.empty() && !boarding.active() && (player.mode == PlayerMode::Ski || player.mode == PlayerMode::Walk) && !player.air && (dl = drags.nearest(player.pos, 25)) >= 0 && [&] { dvec2 w; return drags.nearest(player.pos, 11) == dl || drags.closeBy(size_t(dl), player.pos, player.heading, !player.skisOn, w); }()) {
      const std::string& nm = drags.lines()[size_t(dl)].name;
      // (Dec 31 2026, the user: "make it so you automatically go on the button lift when close by": from any side, round the nets into
      // the lane and onto the next plate; on foot your skis go on first)
      dvec2 way(0);
      const bool close = drags.closeBy(size_t(dl), player.pos, player.heading, !player.skisOn, way);
      if (player.skisOn) { prompt = nm + " \xC2\xB7 Free"; if (interact || (close && autoHere("drag" + std::to_string(dl), way))) { interact = false; drags.start(size_t(dl), player); } }
      else if (close || drags.atQueue(size_t(dl), player.pos)) {
        const bool can = player.hasSkis && !player.missingSki() && !player.changing();
        prompt = can ? nm + " \xC2\xB7 put your skis on" : nm + " \xC2\xB7 put your skis on first";
        if (can && (interact || autoHere("skis" + std::to_string(dl), way))) { interact = false; player.changeSkis(false); }
      }
    } else if (rideKind == Ride::None && prompt.empty() && !boarding.active() && player.mode != PlayerMode::Sit && player.mode != PlayerMode::Fall && !lifts.lines().empty()) {
      Lifts::Station st = lifts.nearestStation(player.pos);
      // (only at the end of its queue you can join it; near it, a word where that is)
      if (st.line && st.dist < 34 && !st.mid && !boarding.atQueue(*st.line, st.up, player.pos)) {
        if (st.dist < (st.line->gondola ? 13 : 11) && simTime > toastUntil && !opt.autotest) {
          toast = st.line->name + (st.line->gondola ? " \xC2\xB7 the queue is on the ramp, under IN" : " \xC2\xB7 line up at the end of the queue"); toastUntil = simTime + 0.4;
        }
      } else if (st.line && (st.mid ? st.dist < 6 && player.pos.y > st.line->mid.y + 3 : st.dist < 34)) {
        prompt = stationLabel(st);
        if (st.up) prompt += st.line->gondola ? " \xC2\xB7 Free" : save.hasPass() ? " \xC2\xB7 Day pass" : " \xC2\xB7 $" + std::to_string(st.line->price > 0 ? st.line->price : Prices::chair);
        if (interact || (st.up && !st.mid && autoHere("lift" + std::to_string(st.line - lifts.lines().data()), boarding.inward(*st.line, true, player.pos)))) boardLift(st, st.up);   // (a gondola's mid-station: on up to the summit)
      }
    }
    {   // (getting off, leaving a queue, getting up again, set down somewhere else: not straight back on)
      const bool busy = !started || rooms.inside() || races.active() || rideKind != Ride::None || player.mode == PlayerMode::Sit || player.mode == PlayerMode::Fall || boarding.active() || drags.active() || heli.active() || heli.riding();
      if ((autoBusy && !busy) || std::hypot(player.pos.x - autoPos.x, player.pos.z - autoPos.z) > 12) autoIn.done("*", player.pos);
      autoBusy = busy; autoPos = player.pos;
      autoIn.frame(player.pos);
    }
    if (!opt.autotest && !paused) {
      double h0 = hour;
      hour = std::fmod(hour + frameDt * 24.0 / (16 * 60), 24.0);   // sky.js DAY_SECONDS
      if (hour < h0) { save.day++; save.markDirty(); }               // (main.js: midnight, a new day: the day pass runs out)
      save.hour = hour;
    }
    if (mp.active()) {   // (Phase 6) the world's clock and weather (the server moves them on; everyone in the world shares them)
      if (auto h = mp.hourNow()) { hour = *h; save.hour = hour; }
      // (session.js update: every frame, also during a race; nothing local moves it on. A fresh join / resume shows
      // the world's weather settled at once, so a late joiner sees the same snow as everyone, not a 20 s fade from
      // its own save's weather)
      int w = Weather::byId(mp.weather());
      if (w >= 0) {
        if (!mpWxSynced) { weather.snap(w); weather.frozen = false; mpWxSynced = true; SL_INFO("[mp] weather: the world's %s (settled)", weather.label().c_str()); }
        weather.serverSet(w, Weather::byId(mp.upcomingWeather()), mp.upcomingIn());
      }
    } else mpWxSynced = false;
    if (nightShot >= 0) hour = 21.5;   // (the autotest's night shots)
    {   // (floodlights.js: a floodlit night course: night falls for the race, the hour is given back afterwards)
      static double hourBeforeRace = -1;
      if (races.nightCourse()) { if (hourBeforeRace < 0) hourBeforeRace = hour; hour = 21.5; }
      else if (hourBeforeRace >= 0) { hour = hourBeforeRace; hourBeforeRace = -1; }
    }
    // the main menu: your own skier at the top of a run beside its sign, a clear winter morning whatever your game's day
    // is like (tuning: SKI_LEGACY_SUMMIT=hour,metres,aside,eye height,turned,fov)
    const bool summit = !started && !showcaseOn && !rooms.inside();
    static const std::array<double, 6> SM = [] { std::array<double, 6> v{9.0, 3.5, 0.98, 1.22, 2.55, 45}; if (const char* e = std::getenv("SKI_LEGACY_SUMMIT")) std::sscanf(e, "%lf,%lf,%lf,%lf,%lf,%lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]); return v; }();
    static Weather summitSky;
    if (summit && !summitSky.frozen) summitSky.snap(Weather::byId("clear"));
    const Weather& sky = summit ? summitSky : weather;
    const double skyHour = summit ? SM[0] : hour;
    light = timeOfDay(skyHour, dayLight);
    weather.under = clouds.hasInversion ? weather.sea * (1 - smoothstep(clouds.inversionY - 10, clouds.inversionY + 60, cam.pos.y)) : 0;   // (sky.js: under the sea of clouds)
    sky.apply(light, std::sin(sunElev(skyHour)));
    pc.night = light.night;   // (the night outdoors: the helicopter's lamps, the ward's windows)
    pc.hour = hour;
    pc.snowing = float(weather.snow);
    const Lighting outLight = light;   // (the world's light: the rooms' windows show it)
    if (rooms.inside()) light = rooms.lighting(light);

    // streaming + animation
    player.cameraFor(cam);
    if (player.mode == PlayerMode::Sit && rideKind == Ride::None && lifts.rideLine() && player.view == Player::View::Third && (!opt.autotest || queueTest || off("boardtest")))
      boarding.camera(cam, paused ? 0 : frameDt, !paused && (std::fabs(input.lookX()) > 0.5f || std::fabs(input.lookY()) > 0.5f));
    // the short scenes of getting on and off a lift, whichever view you play in: beside the machine
    {
      const bool scene = !rooms.inside() && rideKind == Ride::None && !paused ? boarding.scene(cam, frameDt) || [&] { dvec3 e, at; if (!drags.scene(e, at, frameDt)) return false; cam.lookAt(e, at); cam.fovY = 50; cam.nearZ = 0.1f; return true; }() : false;
      if (scene != liftScene) { liftScene = scene; rig.forceThird = scene; }
    }
    bool camUnderground = false;   // (a train's camera in a tunnel: the tunnel's darkness, no terrain drawn over it)
    if (rideKind == Ride::Car) drive.cameraFor(cam);
    else if (rideKind == Ride::Express && express.walking()) {
      // (express.js walkCamera) walking about in the car: your eyes, or the orbit round you pulled in to stay inside it
      express.walkCamera(cam, frameDt, paused ? 0 : input.lookX(), paused ? 0 : input.lookY(), input.wheel(), walkToggle);
      walkToggle = false;
      camUnderground = world.height(cam.pos.x, cam.pos.z) > cam.pos.y + 6;
    }
    else if ((rideKind == Ride::Rail || rideKind == Ride::Express) && seatView) {
      // the trains' seat view (railway.js / express.js updateRide): a seated passenger's eye in the car's own frame (it
      // leans with the car on the grade and in the curves), 0.76 m over the seat; you look round to the side windows
      // (+-100 degrees, not back through your own backrest); turning to the side the head leans a little forward and
      // away from the pane; 72 degrees
      const TrainRide tr = rideKind == Ride::Rail ? railway.ride() : express.ride();
      float lx = paused ? 0 : input.lookX(), ly = paused ? 0 : input.lookY();
      seatYaw = clamp(seatYaw - lx * 0.0022, -1.75, 1.75); seatPitch = clamp(seatPitch - ly * 0.0022, -1.15, 1.0);
      rig.trainWall = seatWall(tr.seatLocal.x, tr.seatYaw);
      const double turn = std::fabs(std::sin(seatYaw)), fz = std::cos(tr.seatYaw), sx = tr.seatLocal.x > 0 ? 1 : tr.seatLocal.x < 0 ? -1 : 0;
      // (your own head's height as you sit there, clear of your collar, further out as you look down: at 0.76 m the eye was
      // inside your own jacket)
      const double down = smoothstep(0.25, 0.8, -seatPitch), up = clamp(rig.rig.eyeStable.y - rig.rig.rootPos.y, 0.86, 1.10);
      // (and where your head really is, in front of the seat's point: your collar stays behind the eye when you look round)
      const dvec3 hd = dvec3(rig.rig.eyeStable - rig.rig.rootPos);
      const double ahead0 = clamp(hd.x * tr.fwd.x + hd.z * tr.fwd.z, 0.05, 0.36), ahead = ahead0 + down * lapOut();   // (looking down: before your chest, over your own lap)
      // (what you feel of the ride: pressed back as it pulls away, forward as it brakes, the rolling of the wheels)
      if (!paused && frameDt > 1e-4) {
        const double a = clamp((tr.speed - trainV) / frameDt, -2.5, 2.5);
        trainV = tr.speed; trainAcc += (a - trainAcc) * (1 - std::exp(-frameDt * 2.2)); trainS += std::min(tr.speed, 40.0) * frameDt;
      }
      const double roll = std::min(1.0, tr.speed / 14);
      const double bob = roll * (0.0030 * std::sin(trainS * 0.52) + 0.0016 * std::sin(trainS * 1.31 + 1)), sway = roll * 0.0042 * std::sin(trainS * 0.21 + 0.6);
      dvec3 eye = dvec3(tr.car * glm::dvec4(tr.seatLocal + dvec3(-sx * turn * 0.06 + sway, up - 0.01 + turn * 0.02 + bob, (ahead + 0.05 + turn * 0.13 - trainAcc * 0.016) * fz), 1));
      const double yaw = tr.seatYaw + seatYaw, pit = seatPitch + trainAcc * 0.0045;
      dvec3 dir = glm::normalize(dvec3(tr.car * glm::dvec4(std::sin(yaw) * std::cos(pit), std::sin(pit), std::cos(yaw) * std::cos(pit), 0)));
      if (trainStep.on) {   // (on the way to your seat, or out)
        dvec3 we, wd;
        trainStep.view(tr, we, wd);
        const double k = trainStep.settled();
        eye = we + (eye - we) * k; dir = glm::normalize(wd + (dir - wd) * k);
        if (k < 1) { seatYaw = 0; seatPitch = -0.04; }
      }
      camUnderground = world.height(eye.x, eye.z) > eye.y + 6;
      cam.lookAt(eye, eye + dir, vec3(glm::normalize(dvec3(tr.car * glm::dvec4(0, 1, 0, 0)))));
      trainFov = trainFov < 0 ? 72 : trainFov + (72 - trainFov) * (1 - std::exp(-frameDt * 6));
      cam.fovY = float(trainFov); cam.nearZ = 0.05f;
      if (trainWalk >= 0) {   // (debug traintest: a camera standing in the car, in its frame)
        static const double W[10][6] = {{0, 2.65, -5, 0, 2.3, 6}, {0, 2.65, 5, 0, 2.2, -6}, {0.9, 2.4, 0, -1.2, 1.9, 1.5}, {0, 2.65, -7.6, 0, 2.4, 0}, {0, 2.2, 1, 0.6, 3.6, 4}, {0, 2.7, -1, 0.5, 1.0, 2},
                                        {6.5, 2.4, 13, 0, 2.0, 2}, {9.5, 2.6, 0, 0, 2.1, 0}, {4.6, 2.3, 6.4, 1.2, 2.0, 3.6}, {3.4, 2.5, 1.2, 0, 2.2, -1.4}};   // (the last four: from outside)
        const double* w = W[trainWalk % 10];
        cam.lookAt(dvec3(tr.car * glm::dvec4(w[0], w[1], w[2], 1)), dvec3(tr.car * glm::dvec4(w[3], w[4], w[5], 1)));
        cam.fovY = 72;
      }
    }
    else if (rideKind == Ride::Bus && seatView) {
      // the seat view: your eyes over the seat, the mouse looks round (+-120 degrees), easing back ahead
      float lx = paused ? 0 : input.lookX(), ly = paused ? 0 : input.lookY();
      if (lx != 0 || ly != 0) { rideLookT = simTime; seatYaw = clamp(seatYaw - lx * 0.0022, -2.09, 2.09); seatPitch = clamp(seatPitch - ly * 0.0022, -1.15, 0.6); }
      if (simTime - rideLookT > 3) { seatYaw *= std::exp(-frameDt * 1.5); seatPitch += (-0.05 - seatPitch) * (1 - std::exp(-frameDt * 1.5)); }
      if (off("seatback")) { seatYaw = 3.05; seatPitch = -0.2; rideLookT = simTime; }   // (debug: the seat view turned to look back down the cabin)
      double fy = player.heading + seatYaw;
      camUnderground = rideKind != Ride::Bus && world.height(player.pos.x, player.pos.z) > player.pos.y + 6;
// (your own eyes, clear of your collar, where your head really is in front of the seat's point: 20 cm behind them
      // you looked at your own neck and goggles from the inside as soon as you looked down)
      const dvec3 bh = dvec3(rig.rig.eyeStable - rig.rig.rootPos);
      const double busAhead = clamp(bh.x * std::sin(player.heading) + bh.z * std::cos(player.heading), 0.05, 0.36);
      // (Dec 31 2026, the user: "when you look down make sure you see your body": just before your chest as you look down, the
      // jacket's front, your lap and your boots below you)
      const double busUp = clamp(bh.y, 0.86, 1.10) - 0.02, busOut = busAhead + smoothstep(0.25, 0.8, -seatPitch) * lapOut() + 0.05;
      dvec3 eye = player.renderPos + (off("seatback") ? dvec3(0, 1.25, 0) : dvec3(std::sin(player.heading) * busOut, busUp, std::cos(player.heading) * busOut));   // (debug seatback: standing up at the seat)
      dvec3 dir(std::sin(fy) * std::cos(seatPitch), std::sin(seatPitch), std::cos(fy) * std::cos(seatPitch));
      if (trainStep.on) {   // (on the way to your seat, or out)
        dvec3 we, wd;
        trainStep.view(buses.walkRide(), we, wd);
        const double k = trainStep.settled();
        eye = we + (eye - we) * k; dir = glm::normalize(wd + (dir - wd) * k);
        if (k < 1) { seatYaw = trainStep.out ? 0 : -0.35; seatPitch = -0.05; rideLookT = simTime; }
      }
      cam.lookAt(eye, eye + dir);
      cam.fovY = 68; cam.nearZ = 0.05f;
    } else if (rideKind == Ride::Rail || rideKind == Ride::Express) {
      // (railway.js / express.js applyCamera) outside: the chase camera behind the train; in a tunnel, a cutting or
      // behind a shoulder it follows the track just behind the last car instead of sitting in the rock; the Express's
      // third view: the camera beside the line (in a tunnel: the chase camera)
      const float lx = paused ? 0 : input.lookX(), ly = paused ? 0 : input.lookY(), wh = input.wheel();
      if (rideKind == Ride::Express && trainView == 2 && express.tracksideCamera(cam, frameDt)) camUnderground = false;
      else if (rideKind == Ride::Rail) { railway.chaseCamera(cam, frameDt, lx, ly, wh); camUnderground = railway.chaseUnderground(); }
      else { express.chaseCamera(cam, frameDt, lx, ly, wh); camUnderground = express.chaseUnderground(); }
      trainCamUnder = camUnderground;
    } else if (rideKind == Ride::Bus) {
      // the chase camera behind the bus / train (bus.js chase: 18 m; railway.js 34 m; express.js 46 m), the mouse
      // looks round, easing back behind after 1.5 s
      dvec3 vp;
      double vyaw, dist, h;
      if (rideKind == Ride::Bus) { vp = buses.busPos(); vyaw = buses.busYaw(); dist = 16; h = 3; }
      else { TrainRide tr = rideKind == Ride::Rail ? railway.ride() : express.ride(); vp = tr.trainPos; vyaw = tr.trainYaw; dist = rideKind == Ride::Rail ? 30 : 40; h = 4; }
      float lx = paused ? 0 : input.lookX(), ly = paused ? 0 : input.lookY();
      if (lx != 0 || ly != 0) { rideLookT = simTime; rideCamYaw -= lx * 0.0022; rideCamPitch = clamp(rideCamPitch + ly * 0.0022, -0.05, 1.0); }
      double target = vyaw + PI, pitch0 = rideKind == Ride::Bus ? 0.15 : 0.3;   // (the trains run in cuttings: from higher up)
      if (!rideCamReady) { rideCamYaw = target; rideCamPitch = pitch0; }
      if (simTime - rideLookT > 1.5) { rideCamYaw += wrapPi(target - rideCamYaw) * (1 - std::exp(-frameDt * 2.5)); rideCamPitch += (pitch0 - rideCamPitch) * (1 - std::exp(-frameDt * 2)); }
      // (in a tunnel, the mountain over the train: close behind it in the tube, never up on the mountain)
      bool tube = rideKind != Ride::Bus && world.height(vp.x, vp.z) > vp.y + 6;
      camUnderground = tube;
      if (tube) dist = 13;
      double pitch = tube ? 0.1 : rideCamPitch;
      dvec3 focus = vp + dvec3(0, tube ? 2.5 : h, 0);
      dvec3 want = focus + dvec3(std::sin(rideCamYaw) * std::cos(pitch), std::sin(pitch), std::cos(rideCamYaw) * std::cos(pitch)) * dist;
      if (!tube) want.y = std::max(want.y, world.groundHeight(want.x, want.z, vp.y + 3) + 2.5);
      if (!rideCamReady || glm::length(want - rideCamPos) > 200) { rideCamPos = want; rideCamReady = true; }
      rideCamPos += (want - rideCamPos) * (1 - std::exp(-frameDt * 8));
      // (a road tunnel: the tube's walls and the rock over it between the bus and an orbiting camera; here it follows
      // close behind along the tube's centre line, under the crown, as the trains' chase cameras do in theirs)
      if (dvec3 tb; rideKind == Ride::Bus && transport.roadTunnelBehind(vp, dvec3(std::sin(vyaw), 0, std::cos(vyaw)), 14, tb)) {
        const dvec3 tw = tb + dvec3(0, 3.6, 0);
        rideCamPos += (tw - rideCamPos) * (1 - std::exp(-frameDt * 8));
        if (glm::length(rideCamPos - tw) > 6) rideCamPos = tw;
        focus = vp + dvec3(0, 2.2, 0);
      }
      cam.lookAt(rideCamPos, focus);
      cam.fovY = 62; cam.nearZ = 0.2f;
    }
    if (off("ridelog") && (rideKind == Ride::Rail || rideKind == Ride::Express) && !trainStep.on && frameDt > 0) {
      // (debug: whether you, your eyes or the train jump while it rides: your place and the camera in the car's own frame, and
      // how far the train went against its own speed)
      const TrainRide tr = rideKind == Ride::Rail ? railway.ride() : express.ride();
      const glm::dmat4 I = glm::inverse(tr.car);
      const dvec3 e = dvec3(I * glm::dvec4(cam.pos, 1)), b = dvec3(I * glm::dvec4(player.renderPos, 1)), c = dvec3(tr.car[3]);
      static dvec3 e0(0), b0(0), c0(0); static double v0 = -1, eye = 0, body = 0, train = 0, back = 0, top = 0; static int n = 0, view = -1;
      if (v0 >= 0 && view == int(seatView) && glm::length(c - c0) < 60) {
        eye = std::max(eye, glm::length(e - e0)); body = std::max(body, glm::length(b - b0)); top = std::max(top, tr.speed);
        const double went = glm::length(c - c0), should = (v0 + tr.speed) / 2 * frameDt * (fastHeld ? 0 : 1);
        if (!fastHeld) { train = std::max(train, std::fabs(went - should)); if (glm::dot(c - c0, tr.fwd) < -0.01) back++; }
        static int told = 0;
        if (told < 24 && (glm::length(e - e0) > 0.03 || (!fastHeld && std::fabs(went - should) > 0.15))) { told++; SL_INFO("[ridelog] frame %d (%.3f s): eye %.1f %.1f %.1f cm, train went %.2f m, its speed says %.2f m (%.1f -> %.1f m/s)", n, frameDt, (e.x - e0.x) * 100, (e.y - e0.y) * 100, (e.z - e0.z) * 100, went, should, v0, tr.speed); }
        if (++n % 300 == 0) { SL_INFO("[ridelog] %d frames, %s: eye moves up to %.2f cm a frame in the car, body %.2f cm, train off its speed by up to %.2f cm, top %.0f km/h", n, seatView ? "seat" : "outside", eye * 100, body * 100, train * 100, top * 3.6); eye = body = train = top = 0; }
      }
      e0 = e; b0 = b; c0 = c; v0 = tr.speed; view = int(seatView);
    }
    if (camOut.t < 1) {   // (out of the train or bus: your eyes back to the camera behind you, no cut)
      if (rideKind != Ride::None) camOut.t = 1;
      else {
        camOut.t = std::min(1.0, camOut.t + (paused ? 0 : frameDt) / 0.8);
        const double k = smoothstep(0.0, 1.0, camOut.t);
        const dvec3 to = cam.pos, d1 = dvec3(cam.forward());
        const double ya = std::atan2(camOut.dir.x, camOut.dir.z), yy = ya + wrapPi(std::atan2(d1.x, d1.z) - ya) * k;
        const double pa = std::asin(clamp(camOut.dir.y, -1, 1)), pp = pa + (std::asin(clamp(d1.y, -1, 1)) - pa) * k;
        const dvec3 at = camOut.pos + (to - camOut.pos) * k;
        cam.lookAt(at, at + dvec3(std::sin(yy) * std::cos(pp), std::sin(pp), std::cos(yy) * std::cos(pp)));
      }
    }
    heli.camera(cam);
    ward.camera(cam);
    showroom.camera(cam, frameDt);   // (the Autohaus: 70 degrees on foot; the configurator's camera round your car)
    if (opt.autotest && at == AT::Ski && off("autohaus") && transport.loaded()) {
      // (debug: the Autohaus from fixed viewpoints, outside (the lot's frame: +z to the road) and in the showroom (the
      // room's frame), with the configurator's steps, the salesman's talk and his marker: o_<name>.png, the same
      // viewpoints as the web game's reference shots)
      struct V { const char* name; int where; double x, y, z, a, b, c; int act; };   // where 0: outside (eye, target), 1: inside (x, z, yaw, pitch; y: 1 upstairs), 2: the game's own camera
      static const V VIEWS[] = {
        {"out_front", 0, 0, 3.2, 30, 0, 3.5, -8, 0}, {"out_left", 0, -22, 2.2, 16, -4, 3, -4, 0}, {"out_right", 0, 24, 2.2, 15, 6, 2, 2, 0},
        {"out_door", 0, 0.2, 1.7, 9, 0, 2.2, 0, 0}, {"out_tow", 0, 16, 2.4, 13, 7.6, 1.2, 6.9, 0},
        {"out_back", 0, -6, 3, -42, 0, 4, -16, 0}, {"out_backleft", 0, 27, 2.4, -34, 3, 3.6, -15, 0}, {"out_backright", 0, -28, 2.4, -32, -3, 3.6, -14, 0},
        {"in_enter0", 2, 0, 0, 0, 0, 0, 0, 1}, {"in_enter", 2, 0, 0, 0, 0, 0, 0, 0},
        {"in_doorview", 1, 0, 0, 2, 0, 0.05, 0, 0}, {"in_floor", 1, -1.5, 0, 4.5, PI, -0.45, 0, 0}, {"in_clerk", 1, 12, 0, -3.5, PI, -0.05, 0, 0},
        {"in_golf", 1, -10.8, 0, -1.6, PI, -0.2, 0, 0}, {"in_stairfoot", 1, -1.91, 0, 7.9, PI, 0.12, 0, 0}, {"in_stairside", 1, 2.6, 0, 6.2, PI + 0.75, 0.10, 0, 0}, {"in_hall", 1, 14.2, 0, 7.6, PI + 0.95, 0.10, 0, 0}, {"in_up", 1, -6, 1, -2.2, PI + 0.5, -0.1, 0, 0},
        {"in_up2", 1, 2, 1, -2.2, PI - 0.6, -0.1, 0, 0}, {"in_updown", 1, 0, 1, -1.8, 0, -0.35, 0, 0}, {"in_guide", 1, 2.4, 0, 5.5, PI + 0.9, -0.1, 0, 2},
        {"in_clerkdialog", 1, 12, 0, -3.5, PI, -0.05, 0, 3}, {"cfg_paint", 2, 0, 0, 0, 0, 0, 0, 4}, {"cfg_paint2", 2, 0, 0, 0, 0, 0, 0, 5}, {"cfg_rims", 2, 0, 0, 0, 0, 0, 0, 6},
        {"cfg_rims2", 2, 0, 0, 0, 0, 0, 0, 7}, {"cfg_plate", 2, 0, 0, 0, 0, 0, 0, 8}, {"cfg_sum", 2, 0, 0, 0, 0, 0, 0, 9}, {"cfg_up", 2, 0, 0, 0, 0, 0, 0, 10}};
      static int af = 0;
      // (SKI_LEGACY_VIEWS=out_back,in_floor: only these; the ones that go in or on are still walked through, quickly)
      static const char* only = std::getenv("SKI_LEGACY_VIEWS");
      auto wanted = [&](int i) { return !only || std::strstr(only, VIEWS[i].name); };
      static int vk = 0;
      constexpr int NV = int(sizeof VIEWS / sizeof VIEWS[0]);
      while (vk < NV && af == 0 && !wanted(vk) && (!VIEWS[vk].act || VIEWS[vk].act > 3)) vk++;
      const int per = vk < NV && !wanted(vk) ? 6 : 44, k = vk, f = af;
      af += winStep;
      if (af >= per) { af = 0; vk++; }
      if (k < NV) {
        const V& v = VIEWS[k];
        const double fx = transport.autohausDir.x, fz = transport.autohausDir.y;
        auto lot = [&](double lx, double ly, double lz) { return dvec3(transport.autohaus.x + fz * lx + fx * lz, transport.autohaus.y + ly, transport.autohaus.z - fx * lx + fz * lz); };
        if (f == 0) {
          if (v.where == 0) { const dvec3 q = lot(v.x, 0, v.z + 6); player.setSkisOn(false); player.teleport(q.x, q.z, 0); }
          if (v.act == 1) { save.earn(300000); showroom.requestEnter([&]() { rooms.enter(Interiors::Room::Autohaus); }); }
          if (v.act == 2) showroom.guide("car_tesla_m3");
          if (v.act == 3) { showroom.guide(""); clerkDialog(); }
          if (v.act == 4) { if (menus.isOpen()) menus.close(); const char* want = std::getenv("SKI_LEGACY_CAR"); openCarSale(want ? want : "car_vw_golf_gti"); if (std::getenv("SKI_LEGACY_PAINT")) { carCfg.cfg.paint = std::getenv("SKI_LEGACY_PAINT"); showroom.configure(carCfg.cfg, 0); } }
          if (v.act == 5) { carCfg.cfg.paint = "kingfisher"; showroom.configure(carCfg.cfg, carCfg.step); }
          if (v.act == 6) { carCfg.step = 1; showroom.configure(carCfg.cfg, 1); }
          if (v.act == 7) { carCfg.cfg.rims = "gold"; showroom.configure(carCfg.cfg, 1); }
          if (v.act == 8) { carCfg.step = 2; showroom.configure(carCfg.cfg, 2); }
          if (v.act == 9) { carCfg.step = 3; showroom.configure(carCfg.cfg, 3); }
          if (v.act == 10) { if (menus.isOpen()) menus.close(); showroom.endConfigure(); openCarSale("car_porsche_taycan"); }
        }
        if (v.where == 0) {
          cam.lookAt(lot(v.x, v.y, v.z), lot(v.a, v.b, v.c)); cam.fovY = 60;
          if (f == 1) { terrain.update(cam.pos); scenery.finish(cam.pos); resort.update(0, cam.pos); resort.finishStreaming(cam.pos); }
        } else if (v.where == 1 && rooms.def()) {
          const dvec3 st = rooms.toWorld(v.x, 0, v.z), eye = rooms.toWorld(v.x, 1.62 + (v.y > 0 ? rooms.def()->FL : 0), v.z);
          player.teleport(st.x, st.z, v.a); player.pos.y = st.y; player.vel = dvec3(0);
          cam.lookAt(eye, eye + dvec3(std::sin(v.a) * std::cos(v.b), std::sin(v.b), std::cos(v.a) * std::cos(v.b))); cam.fovY = 70;
        }
        if (f == (v.act == 1 ? 6 : per - 2) && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, v.name); SL_INFO("[autohaus] shot %s: prompt '%s', %d cars on show, doors %.2f open", v.name, prompt.c_str(), showroom.carsShown(), showroom.doorOpen()); }
      }
    }
    shopRoom.camera(cam);
    rooms.camera(cam);
    if (rideKind == Ride::Sled) sleds.camera(cam, frameDt);
    // (Phase 4) the main menu's slow orbit over the village; the skier showcase (the skier on the plaza, turned by a
    // drag / the right stick, the camera off to the side so the menu column stays clear)
    menuT += frameDt;
    if (showcaseOn) {
      player.heading = showcaseYaw;
      dvec3 p = player.renderPos;
      dvec3 eye = p + dvec3(-3.4, 1.35, -1.2);
      dvec3 fw = glm::normalize(dvec3(p.x - eye.x, 0, p.z - eye.z)), right(-fw.z, 0, fw.x);
      cam.lookAt(eye, p + dvec3(0, 0.95, 0) - right * 0.9);   // (the skier right of the menu column)
      cam.fovY = 40; cam.nearZ = 0.05f;
    } else if (summit) {
      // (the flat top of a run by two spruces, the range behind it: looking east, a hand's breadth of drift)
      const dvec3 f = glm::normalize(dvec3(1788, 0, -224)), r(-f.z, 0, f.x);
      dvec3 e = dvec3(112, 0, -2076);
      summitAt = e + f * SM[1] + r * SM[2];
      summitAt.y = world.standHeight(summitAt.x, summitAt.z);
      const double t = menuT;
      e += r * (0.16 * std::sin(t * 0.13)) + f * (0.10 * std::sin(t * 0.09 + 1));
      e.y = std::max(summitAt.y + SM[3] + 0.035 * std::sin(t * 0.17), world.standHeight(e.x, e.z) + 0.5);
      cam.lookAt(e, e + f + dvec3(0, -0.012, 0));
      cam.fovY = float(SM[5]); cam.nearZ = 0.1f;
      summitYaw = std::atan2(f.x, f.z) + SM[4];
    } else if (!started && !rooms.inside()) {
      // main.js: the menu panorama, a slow cinematic flight round the valley and the main mountain (the village,
      // Silberhorn in the west, the Legacy main mountain, Adlerhorn in the east, back to the village): PANO_POS /
      // PANO_LOOK, closed centripetal Catmull-Rom curves read by arc length, one lap in 150 s, from titleT = 0.02
      static const PanoCurve POS({{260, 140, 320}, {-700, 260, 260}, {-1800, 520, -100}, {-1200, 950, -1400}, {300, 1050, -1300}, {1500, 700, -500}, {1200, 320, 600}});
      static const PanoCurve LOOK({{0, 700, -2350}, {-1600, 700, -900}, {-3170, 1100, -330}, {0, 1100, -2350}, {1800, 900, -900}, {3190, 1100, -800}, {0, 500, -1800}});
      double titleT = std::fmod(0.02 + menuT / 150.0, 1.0);
      dvec3 eye = POS.pointAt(titleT), look = LOOK.pointAt(titleT);
      eye.y = std::max(eye.y, world.height(eye.x, eye.z) + 110);
      cam.lookAt(eye, look);
      cam.fovY = 50; cam.nearZ = 0.2f;
    }
    if (started) races.camera(cam);   // (a race's podium / replay owns the camera: presentation/cinecam.js applyCamera)
    // (debug: SKI_LEGACY_BOTCAM=<racer>,<deg round it>,<m away>,<m up>[,<from s>,<every n frames>,<how many pictures>]: a race seen from beside one of its racers)
    if (const char* e = std::getenv("SKI_LEGACY_BOTCAM"); e && opt.autotest && races.active()) {
      int who = 0, every = 6, count = 0; double deg = 150, away = 5, up = 1.2, from = 1e9, h = 0; dvec3 p;
      std::sscanf(e, "%d,%lf,%lf,%lf,%lf,%d,%d", &who, &deg, &away, &up, &from, &every, &count);
      static double hd = 1e9; static int taken = 0, wait = 0;
      if (races.botAt(who, p, h) && races.cineStage().empty()) {
        if (hd > 1e8) hd = h; else hd += wrapPi(h - hd) * 0.04;
        const double a = hd + deg * PI / 180;
        dvec3 eye = p + dvec3(std::sin(a) * away, up, std::cos(a) * away);
        eye.y = std::max(eye.y, world.groundHeight(eye.x, eye.z, eye.y + 2) + 0.5);
        cam.lookAt(eye, p + dvec3(0, 0.8, 0)); cam.fovY = 50;
        if (races.raceTime() > from && taken < count && pendingPng.empty() && !opt.png.empty() && ++wait >= every) { wait = 0; pendingPng = pngVariant(opt.png, ("bot" + std::to_string(taken++)).c_str()); }
      }
    }
    if (mpShowCam) { cam.lookAt(mpShowEye, mpShowAt); cam.fovY = 62; }   // (debug: mpshow, the other player's show from a fixed camera)
    if (off("carside") && started) {
      // (debug: a low side view of your car, else of the nearest traffic car with people in it: the boots under the sill)
      glm::dmat4 M(0);
      if (rideKind == Ride::Car && drive.active()) M = drive.carMatrix();
      else {
        double bd = 80;
        for (const auto& c : traffic.list)
          if ((c.mode == Traffic::Car::Mode::Road || c.mode == Traffic::Car::Mode::Knocked) && std::hypot(c.x - player.pos.x, c.z - player.pos.z) < bd) {
            bd = std::hypot(c.x - player.pos.x, c.z - player.pos.z);
            M = glm::translate(glm::dmat4(1), dvec3(c.x, c.y, c.z)) * glm::rotate(glm::dmat4(1), c.yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), c.pitch, dvec3(1, 0, 0));
          }
      }
      if (M[3][3] != 0) {
        dvec3 eye = dvec3(M * glm::dvec4(2.3, 0.3, -0.2, 1)), at = dvec3(M * glm::dvec4(0, 0.4, -0.2, 1));
        cam.lookAt(eye, at);
        cam.fovY = 50; cam.nearZ = 0.05f;
      }
    }
    if (toastUntil != toastShownUntil) {   // (the old toasts go to the HUD's flash line)
      toastShownUntil = toastUntil;
      bool bad = toast.find("Crash") != std::string::npos || toast.find("Too steep") != std::string::npos || toast.find("wrecked") != std::string::npos;
      const Hud::Flash kind = bad ? Hud::Flash::Bad : Hud::Flash::Good;
      // (one asked for anew every moment, for less than half a second: a line that counts)
      if (toastUntil - simTime <= 0.45) hud.status(toast, kind, simTime); else if (!toast.empty()) flash(toast, kind);
    }
    // (drive.js effects / updateWrecks: the steam and smoke from the bonnets, with the wind; cardamage: the dented
    // copies nobody draws any more freed)
    drive.effects(paused ? 0 : frameDt, cam.pos, weather.airX, weather.airZ);
    vmodels.endFrame();
    beside.bring();
    // your cars: damage into the save (each change), the tow truck's returns, a car left on a road (towed after 60 s with
    // you far away: PARK_TOW_FEE)
    for (const auto& e : drive.parked)
      if (e.owned && !e.plate.empty())
        if (Save::Car* c = garageEntry(e.plate)) {
          // (carrental.js carDamage: its damage and its dents kept until it is repaired, in the save and on the server)
          const size_t nd = c->dents.is_array() ? c->dents.size() : 0;
          const bool dentsChanged = nd != e.dents.size() || (nd && std::fabs(c->dents.back()[5].get<double>() - std::round(double(e.dents.back().seed) * 10) / 10) > 0.01);
          if (std::fabs(c->damage - e.damage) > 0.01 || dentsChanged) {
            c->damage = e.damage; c->dents = packDents(e.dents); save.markDirty();
            if (mp.active()) mp.carDamage(e.plate, e.damage / 100, c->dents);
          }
        }
    if (off("rescuetest") && frame % 150 == 0) { nlohmann::json rm; if (heli.mpRescue(rm)) SL_INFO("[rescuetest] the row for the other players (net/rescue.js): %s", rm.dump().c_str()); }
    if (mp.active() && started) {   // (Phase 6, carride.js frame / keptFrame) your car out and your other cars parked
      Multiplayer::CarReport cr;
      std::vector<Multiplayer::Kept> kept;
      for (const auto& e : drive.parked) {
        if (!e.owned || e.plate.empty()) continue;
        bool out = e.driving || e.plate == save.rentalPlate;
        if (out && !cr.has) { cr.has = true; cr.driving = e.driving; cr.wreck = e.wrecked; cr.plate = e.plate; cr.pos = e.driving ? drive.pos() : dvec3(e.x, e.y, e.z); cr.yaw = e.driving ? drive.yaw() : e.yaw; }
        else if (!e.driving && e.impoundDay <= save.day) kept.push_back({e.plate, dvec3(e.x, e.y, e.z), e.yaw, e.wrecked});
      }
      mp.reportCar(cr);
      { nlohmann::json rm; const bool on = heli.mpRescue(rm); mp.reportRescue(on ? &rm : nullptr, frameDt); }   // (net/rescue.js: your rescue for the others)
      if ((mpKeptT += frameDt) > 0.5) { mpKeptT = 0; mp.reportKept(kept); }
    }
    // the tow truck at work: the car on its hook goes where it takes it; you drove off with it yourself: it leaves again
    if (towTruck.on()) {
      Drive::Parked* e = nullptr;
      for (auto& q : drive.parked) if (q.owned && q.plate == towJob) e = &q;
      if (!e) { towTruck.stop(); towJob.clear(); }
      else {
        if (e->driving && !towJob.empty()) { towTruck.sendOff(); towJob.clear(); }
        std::vector<Obb> road; buses.boxes(road);
        std::vector<Traffic::CarView> cv; traffic.cars(cv);
        for (const auto& q : cv) if (std::hypot(q.pos.x - towTruck.x, q.pos.z - towTruck.z) < 130) road.push_back({q.pos.x, q.pos.z, q.yaw, q.w / 2, q.l / 2});
        if (drive.active()) road.push_back({drive.pos().x, drive.pos().z, drive.yaw(), 1.0, 2.4});
        if (!towTruck.holds()) towTruck.carStands(e->wrecked && e->wreckPose ? e->wreckM : drive.parkedMatrix(*e));
        towTruck.step(paused ? 0 : frameDt, cam.pos, road);
        if (towTruck.holds()) { e->wreckM = towTruck.carM(); e->wreckPose = e->wrecked = true; e->svx = e->svz = e->sw = 0; e->x = e->wreckM[3][0]; e->y = e->wreckM[3][1]; e->z = e->wreckM[3][2]; e->yaw = std::atan2(e->wreckM[2][0], e->wreckM[2][2]); }
      }
    }
    if (towTruck.on() && towJob.empty() && towTruck.finished()) towTruck.stop();
    for (size_t k = 0; k < tows.size();) {
      Tow& t = tows[k];
      int idx = -1;
      for (size_t i = 0; i < drive.parked.size(); i++) if (drive.parked[i].owned && drive.parked[i].plate == t.plate) idx = int(i);
      if (idx < 0) { tows.erase(tows.begin() + long(k)); continue; }
      Drive::Parked& e = drive.parked[size_t(idx)];
      if (t.why == "wreck" && !e.driving && e.wreckPose) {
        // (drive.js updateWrecks: the wreck lies where it came to rest, hazards flashing, the traffic queueing behind it,
        // until it has been out of sight 3 s (never towed in view, never with you beside it))
        const double dx = e.x - cam.pos.x, dz = e.z - cam.pos.z, dist = std::hypot(dx, dz);
        const vec3 f = cam.forward();
        const bool seen = dist < 30 || (dist < 450 && (dx * f.x + dz * f.z) / std::max(1e-6, dist) > 0.2);
        t.unseen = seen ? 0 : t.unseen + frameDt;
        const int by = simTime < t.at - 14 ? 1 : towBy(e);   // (6 s after the crash it sets out)
        if (by == 1 || (by == 0 && (t.unseen <= 3 || std::hypot(e.x - player.pos.x, e.z - player.pos.z) < 6))) { k++; continue; }
      } else if (e.driving || simTime < t.at) { k++; continue; }
      towEnd(e);
      double bx, bz, byaw;   // (back to a free bay at the Autohaus car park)
      if (drive.freeBay(bx, bz, byaw)) { e.x = bx; e.z = bz; e.yaw = byaw; e.y = world.height(bx, bz) + 0.03; }
      e.wrecked = false; e.wreckPose = false; drive.repair(idx); if (Save::Car* c = garageEntry(e.plate)) { c->damage = 0; c->dents = nlohmann::json::array(); }   // (every tow: repaired, dents out (impound.js), as the server clears the damage)
      if (mp.active()) mp.towDone();
      save.markDirty();
      flash("Your " + e.spec->label + " is back at the Autohaus car park, repaired", Hud::Flash::Good);
      tows.erase(tows.begin() + long(k));
    }
    // (Phase 5, impound.js) your car left empty on a road or out on the snow (not in a car park, a lay-by or the chalet
    // village), you 40 m or more away for 2 minutes: the tow truck fetches it (the wreck fee) to the impound row of the
    // Autohaus car park, where it stays locked until the next game day
    if (transport.loaded() && rideKind != Ride::Car && started) {
      leftOnRoadT += frameDt;
      if (leftOnRoadT > 1) {
        leftOnRoadT = 0;
        static std::unordered_map<std::string, double> away;
        for (auto& e : drive.parked) {
          if (!e.owned || e.driving || (e.wrecked && towJob != e.plate) || e.plate.empty() || e.impoundDay > save.day) continue;
          if (std::any_of(tows.begin(), tows.end(), [&](const Tow& w) { return w.plate == e.plate; })) continue;
          bool onRoad = transport.laneDistance(e.x, e.z) < 4.2;
          bool inLot = false;
          for (const Lot& L : transport.lots) inLot = inLot || std::hypot(e.x - L.x, e.z - L.z) < std::max(L.hw, L.hd) + 3;
          for (const dvec3& lb : transport.laybys) inLot = inLot || std::hypot(e.x - lb.x, e.z - lb.y) < 12;
          for (const ChaletHouse& ch : playData.chalets) inLot = inLot || std::hypot(e.x - ch.x, e.z - ch.z) < 16;
          bool offRoads = !onRoad && !inLot && transport.laneDistance(e.x, e.z) > 6;
          // (Dec 31 2026, the user: "make sure your car when damaged gets towed and you have to pay": until then only a wreck was
          // fetched at once, a car with its bonnet steaming stood where you left it. Badly damaged (40 % and up), out of its
          // garage: as soon as you have walked away, the tow and the repair by its damage)
          static std::unordered_map<std::string, int> broken;   // (-: not told yet; seconds out of sight)
          bool home = werk.inBox(e.x, e.z);
          for (const Lot& L : transport.lots) home = home || (L.impound && std::hypot(e.x - L.x, e.z - L.z) < std::max(L.hw, L.hd) + 3);
          for (const ChaletHouse& ch : playData.chalets) home = home || std::hypot(e.x - ch.x, e.z - ch.z) < 16;
          if (e.damage >= 40 && !home) {
            const bool told = broken.count(e.plate) > 0;
            const int fix = mp.active() ? repairCost(1) : repairCost(e.damage / 100), fee = WRECK_FEE + fix;
            const std::string bill = "tow " + fmtM(WRECK_FEE) + " + repair " + fmtM(fix);
            int& gone = broken[e.plate];
            if (!told) flash("Your " + e.spec->label + " is badly damaged \xC2\xB7 walk away and it is towed: " + bill, Hud::Flash::Bad);
            const double dx = e.x - cam.pos.x, dz = e.z - cam.pos.z, dist = std::hypot(dx, dz);
            const vec3 f = cam.forward();
            const bool seen = dist < 25 || (dist < 450 && (dx * f.x + dz * f.z) / std::max(1e-6, dist) > 0.2);
            gone = seen ? 0 : gone + 1;
            static std::unordered_map<std::string, int> left;   // (seconds you have been a few steps away from it)
            int& lt = left[e.plate];
            lt = std::hypot(e.x - player.pos.x, e.z - player.pos.z) > 9 || towJob == e.plate ? lt + 1 : 0;
            const int by = lt >= 3 ? towBy(e) : 1;
            if (by == 2 || (by == 0 && gone >= 4)) {
              broken.erase(e.plate); away[e.plate] = 0; left.erase(e.plate);
              towEnd(e);
              double bx, bz, byaw;
              if (drive.freeBay(bx, bz, byaw)) { e.x = bx; e.z = bz; e.yaw = byaw; e.y = world.height(bx, bz) + 0.03; }
              if (mp.active()) mp.tow("wreck", dvec3(e.x, e.y, e.z), e.yaw, 0, [&](bool, const nlohmann::json&) { mp.towDone(); });
              else save.spend(fee, true);
              drive.repair(int(&e - drive.parked.data())); if (Save::Car* c = garageEntry(e.plate)) { c->damage = 0; c->dents = nlohmann::json::array(); }
              save.markDirty();
              if (opt.autotest) SL_INFO("[tow] %s: -%d", e.spec->label.c_str(), fee);
              flash("Your " + e.spec->label + " was towed and repaired \xC2\xB7 " + bill + " \xC2\xB7 -" + fmtM(fee) + " \xC2\xB7 it stands at the Autohaus", Hud::Flash::Bad);
            }
            continue;
          }
          broken.erase(e.plate);
          double& t = away[e.plate];
          if (((onRoad || offRoads) && !inLot && std::hypot(e.x - player.pos.x, e.z - player.pos.z) >= 40) || towJob == e.plate) t += 1; else t = 0;
          if (t >= 120 && towBy(e) != 1) {
            t = 0;
            towEnd(e);
            double bx, bz, byaw;
            if (drive.freeBay(bx, bz, byaw)) { e.x = bx; e.z = bz; e.yaw = byaw; e.y = world.height(bx, bz) + 0.03; }
            if (mp.active()) mp.tow("tow", dvec3(e.x, e.y, e.z), e.yaw, 0, [&](bool, const nlohmann::json&) { mp.towDone(); });   // (the server's fee and its tow yard)
            else save.spend(WRECK_FEE, true);
            e.impoundDay = save.day + 1;
            drive.repair(int(&e - drive.parked.data())); if (Save::Car* c = garageEntry(e.plate)) { c->damage = 0; c->dents = nlohmann::json::array(); }   // (towed: repaired at the tow yard, server.js clears the damage on every tow)
            nlohmann::json& imp = save.data("impound", nlohmann::json::array());
            imp.push_back({{"plate", e.plate}, {"day", e.impoundDay}});
            save.markDirty();
            flash("Your " + e.spec->label + " was towed to the impound (Autohaus car park) \xC2\xB7 -" + fmtM(WRECK_FEE) + " \xC2\xB7 repaired, available tomorrow", Hud::Flash::Bad);
          }
        }
        // (the next day: free again)
        nlohmann::json& imp = save.data("impound", nlohmann::json::array());
        for (size_t k = 0; k < imp.size();) { if (imp[k].value("day", 0) <= save.day) { imp.erase(k); save.markDirty(); } else k++; }
      }
    }
    save.clock = simTime;
    save.tick(*plat, simTime, opt.autotest ? 1e9 : 60);
    pt0 = perfMs();
    perf.add("rides, rooms, interactions, camera, autosave", pt0 - ptRides);
    if (off("autoin") && opt.autotest && at == AT::Ski) {
      static AutoInTest T;
      if (T.cases.empty()) {
        save.money = 1000; if (save.skis.empty()) save.skis = "rental";
        auto lane = [&](const LiftLine& l, double x, double z) { const double c = std::cos(l.yaw), s = std::sin(l.yaw); return l.bottom + dvec3(x * c + z * s, 0, -x * s + z * c); };
        auto add = [&](const std::string& n, const dvec3& p, double yaw, bool skis, bool want, std::function<bool()> on, std::function<void()> leave, double secs = 9, bool stand = false) { AutoInTest::Case q; q.name = n; q.from = p; q.yaw = yaw; q.skis = skis; q.want = want; q.on = std::move(on); q.leave = std::move(leave); q.secs = secs; q.stand = stand; T.cases.push_back(q); };
        auto onLift = [&] { return boarding.boarding(); };
        auto offLift = [&] { boarding.stop(); player.standUp(player.pos.x, player.pos.z, player.heading); };
        bool chair = false, gon = false;
        for (const LiftLine& l : lifts.lines()) {
          if (l.gondola ? gon : chair) continue;
          (l.gondola ? gon : chair) = true;
          if (l.gondola) {
            add(l.name + ", up the ramp", lane(l, -5.2, -31), l.yaw, false, true, onLift, offLift, 14);
            add(l.name + ", up the ramp on skis", lane(l, -5.2, -31), l.yaw, true, true, onLift, offLift, 14);
            add(l.name + ", from the side", lane(l, -20, -4), l.yaw + PI / 2, false, false, onLift, offLift, 8);
            add(l.name + ", away from it", lane(l, -5.2, -21), l.yaw + PI, false, false, onLift, offLift, 5);
          } else {
            add(l.name + ", down the lane on skis", lane(l, -5.9, 24), l.yaw + PI, true, true, onLift, offLift, 14);
            add(l.name + ", down the lane on foot", lane(l, -5.9, 24), l.yaw + PI, false, true, onLift, offLift, 14);
            add(l.name + ", from the side", lane(l, -19, 10), l.yaw + PI / 2, false, false, onLift, offLift, 7);
          }
        }
        if (!drags.lines().empty()) {
          const auto& d = drags.lines()[0];
          const dvec2 q = d.load() - d.dir * 26.0;
          add("button lift, up the lane", dvec3(q.x, 0, q.y), std::atan2(d.dir.x, d.dir.y), true, true, [&] { return drags.active(); }, [&] { drags.stop(); }, 16);
          add("button lift, on foot: skis on first", dvec3(q.x, 0, q.y), std::atan2(d.dir.x, d.dir.y), false, true, [&] { return drags.active(); }, [&] { drags.stop(); }, 22);
        }
        auto picker = [&] { return tmap.travelOpen(); };
        auto shut = [&] { tmap.closeTravel(); };
        for (size_t i = 0, k = 0; i < transport.stops.size() && k < 1; i++) { const StopInfo& s = transport.stops[i]; if (s.noRoad) continue; k++; add("bus stop " + s.name, dvec3(s.x + 7 * std::sin(s.heading), 0, s.z + 7 * std::cos(s.heading)), s.heading + PI, false, true, picker, shut, 9); }
        for (size_t i = 0; i < transport.rail.stations.size() && i < 2; i++) {
          const auto& s = transport.rail.stations[i];
          if (s.underground) continue;
          const Line::P l = transport.rail.line.at(s.s);
          const dvec2 out = dvec2(l.dz, -l.dx) * (glm::dot(dvec2(s.board.x - l.x, s.board.y - l.z), dvec2(l.dz, -l.dx)) > 0 ? 1.0 : -1.0);
          add("mountain train, " + s.name, dvec3(l.x + out.x * 5.6, 0, l.z + out.y * 5.6), std::atan2(-out.x, -out.y), false, true, picker, shut, 9);
          add("mountain train, along the platform", dvec3(l.x + out.x * 3.2 - l.dx * 8, 0, l.z + out.y * 3.2 - l.dz * 8), std::atan2(l.dx, l.dz), false, false, picker, shut, 5);
        }
        if (express.stationCount() > 0) {
          const auto& s = transport.express.stations[0];
          const Line::P l = transport.express.line.at(s.s);
          const dvec2 out = dvec2(l.dz, -l.dx) * (glm::dot(dvec2(s.board.x - l.x, s.board.y - l.z), dvec2(l.dz, -l.dx)) > 0 ? 1.0 : -1.0);
          add("Legacy Express, " + s.name, dvec3(l.x + out.x * 8.6, 0, l.z + out.y * 8.6), std::atan2(-out.x, -out.y), false, true, picker, shut, 9);
        }
      }
      if (T.settled()) autoIn.fresh();   // (put there by the test, not got off here)
      if (T.frame(frameDt, player, input, pendingPng, opt.png, [](const std::string& a, const std::string& b) { return pngVariant(a, b.c_str()); })) { autoInBad = T.bad; running = false; }
    }
    // (debug: boardtest,shotonly --autotest --png o.png, SKI_LEGACY_BOARD=<line>[,0 = from the top]) on the lift, the ride and
    // off it, a picture every second and a half
    if (off("boardtest") && opt.autotest && at == AT::Ski) {
      static double t0 = -1, next = 0, rideAt = -1, offAt = -1;
      static int n = 0, li = 1, up = 1;
      if (t0 < 0) {
        t0 = simTime; next = 1;
        if (const char* e = std::getenv("SKI_LEGACY_BOARD")) std::sscanf(e, "%d,%d", &li, &up);
        LiftLine& l = lifts.lines()[size_t(li) % lifts.lines().size()];
        const dvec3 o = up ? l.bottom : l.top;
        const dvec2 d = l.dir * (up ? 1.0 : -1.0);
        save.money = 1000; if (save.skis.empty()) save.skis = "rental"; player.hasSkis = true;
        player.view = Player::View::Third; player.setSkisOn(true);
        const double ya = l.yaw + (up ? 0 : PI), cx = l.gondola ? -4.6 : -5.9, cz = l.gondola ? -29 : 24;   // (behind the queue, local to the station)
        player.teleport(o.x + cx * std::cos(ya) + cz * std::sin(ya), o.z - cx * std::sin(ya) + cz * std::cos(ya), l.gondola ? ya : ya + PI);
        (void)d;
      }
      const double t = simTime - t0;
      static bool asked = false;
      if (!asked && t > 3) {   // (once people stand there: from the queue's end)
        asked = true;
        LiftLine& l = lifts.lines()[size_t(li) % lifts.lines().size()];
        const dvec3 o = up ? l.bottom : l.top;
        const dvec2 q = liftCrowd.tail(int(size_t(li) % lifts.lines().size()), l.gondola);
        const double ya = l.yaw + (up ? 0 : PI), cx = l.gondola ? -5.2 : -5.9, cz = l.gondola ? std::min(q.y - 2.0, -22.0) : std::max(q.y + 1.5, 16.0);
        player.teleport(o.x + cx * std::cos(ya) + cz * std::sin(ya), o.z - cx * std::sin(ya) + cz * std::cos(ya), l.gondola ? ya : ya + PI);
        SL_INFO("[boardtest] at the queue's end: %s, joins there: %d, from 30 m off: %d", l.name.c_str(), int(boarding.atQueue(l, up != 0, player.pos)), int(boarding.atQueue(l, up != 0, player.pos + dvec3(30, 0, 0))));
        if (!std::getenv("SKI_LEGACY_BOARDJUMP")) { Lifts::Station st; st.line = &l; st.up = up != 0; st.dist = 1; boardLift(st, up != 0); }
      }
      // (SKI_LEGACY_BOARDJUMP=1: a jump first, on foot at a gondola, and into the lift out of the middle of it)
      if (static const bool jumps = std::getenv("SKI_LEGACY_BOARDJUMP") != nullptr; jumps && asked && rideAt < 0) {
        LiftLine& l = lifts.lines()[size_t(li) % lifts.lines().size()];
        static int leg = 0; static double airT = 0, worst = 0, logAt = 0;
        const double floor = world.groundHeight(player.pos.x, player.pos.z), over = player.pos.y - floor;
        if (leg == 0) { if (l.gondola) player.setSkisOn(false); leg = 1; }
        else if (leg == 1 && t > 3.6) { input.inject(Action::Jump, true); leg = 2; }
        else if (leg == 2 && t > 3.7) { input.inject(Action::Jump, false); if (player.airborne()) airT += frameDt; if (airT > 0.2) { Lifts::Station st; st.line = &l; st.up = up != 0; st.dist = 1; boardLift(st, up != 0); leg = 3; SL_INFO("[boardtest] into the lift in the air, %.2f m up (foot %.2f)", over, player.footJumpY); } }
        else if (leg == 3) { if (!player.airborne()) worst = std::max({worst, over, player.footJumpY}); }
        if (t > logAt) { logAt = t + 0.25; SL_INFO("[boardtest] jump leg %d t %.2f: %.3f m over the ground, foot jump %.3f, air %d, most since landing %.3f", leg, t, over, player.footJumpY, int(player.airborne()), worst); }
      }
      if (rideAt < 0 && lifts.riding()) { rideAt = t; SL_INFO("[boardtest] seated after %.1f s", t); }
      // (SKI_LEGACY_BOARDFP: the ride through your own eyes: ahead, a little down, at your lap, to both sides, up)
      if (std::getenv("SKI_LEGACY_BOARDFP") && rideAt >= 0 && lifts.riding() && t > rideAt + 6) {
        const std::vector<Look>& LK = looksRound();
        static size_t lk = 0; static double at0 = -1;
        if (lk > LK.size()) { SL_INFO("[boardtest] done"); at = AT::Done; }
        else {
          if (at0 < 0) at0 = t;
          const Look L = lk < LK.size() ? LK[lk] : Look{"out"};
          player.view = lk < LK.size() ? Player::View::First : Player::View::Third;
          player.debugLookPitch(L.pitch); player.debugLookYaw(L.yaw);
          if (t > at0 + 1.0 && pendingPng.empty()) { pendingPng = pngVariant(opt.png, ("ride_" + L.name).c_str()); SL_INFO("[boardtest] fp %s bar %.2f", L.name.c_str(), lifts.rideBar()); lk++; at0 = t; }
        }
        next = t + 1;
      } else if (rideAt >= 0 && lifts.riding() && t > rideAt + 13 && offAt < 0) { lifts.skipRide(); offAt = -2; boarding.rideStarted(); }
      if (rideAt >= 0 && !lifts.riding() && offAt < 0) { offAt = t; next = t; SL_INFO("[boardtest] off after %.1f s", t); }
      if (t >= next && pendingPng.empty() && !opt.png.empty()) {
        next = t + (offAt >= 0 ? 0.8 : 1.5);
        // (SKI_LEGACY_FINE: the moments that count, getting in, sitting down and getting off, a picture every so many seconds)
        static const double fine = std::getenv("SKI_LEGACY_FINE") ? std::atof(std::getenv("SKI_LEGACY_FINE")) : 0;
        if (fine > 0) next = t + ((rideAt < 0 && boarding.inScene()) || (rideAt >= 0 && t < rideAt + 2.2) || (offAt >= 0 && t < offAt + 4) ? fine : 0.5);
        SL_INFO("[boardtest] %02d t %.1f mode %d pos %.2f %.2f %.2f speed %.1f ride %.3f eta %.1f", n, t, int(player.mode), player.pos.x, player.pos.y, player.pos.z, player.speed(), lifts.rideProgress(), boarding.eta());
        pendingPng = pngVariant(opt.png, std::to_string(100 + n++).c_str());
      }
      if (t > 200 || (offAt >= 0 && t > offAt + 17)) { SL_INFO("[boardtest] done"); at = AT::Done; }
    }
    if (off("hittest") && opt.autotest && at == AT::Ski) {   // (debug: into posts, masts, houses, nets, trees, rocks, people: game/hittest.h)
      static HitTest ht;
      if (ht.frame(frameDt, player, scenery, world, int(npcs.skiers()), [&](int i, dvec3& q) { double h = 0; return npcs.debugSkier(size_t(i), q, h); })) at = AT::Done;
    }
    if (off("pistetest") && opt.autotest && at == AT::Ski) {   // (debug: the way back to the piste, from places all over the map: SKI_LEGACY_PISTEFROM="x,z;x,z", else 40 of them)
      static std::vector<dvec2> from;
      static int pk = -1, pf = 0, bad = 0;
      static dvec3 was(0);
      if (from.empty()) {
        std::string e = std::getenv("SKI_LEGACY_PISTEFROM") ? std::getenv("SKI_LEGACY_PISTEFROM") : "";
        for (const char* p = e.c_str(); *p;) { double x, z; int used = 0; if (std::sscanf(p, "%lf,%lf%n", &x, &z, &used) < 2) break; from.push_back({x, z}); p += used; if (*p == ';') p++; }
        if (from.empty()) {
          std::vector<to_piste::Line> lines;
          for (const Piste& ps : pistes) lines.push_back({&ps.pts});
          // (first all over the map, by the numbers alone: found, how far, how long it takes)
          int none = 0, off2 = 0; double far = 0, slow = 0, sum = 0;
          uint32_t h = 12345;
          const auto rnd = [&h] { h ^= h << 13; h ^= h >> 17; h ^= h << 5; return double(h & 0xffffff) / 0x1000000; };
          for (int i = 0; i < 1500; i++) {
            const Piste& ps = pistes[size_t(rnd() * double(pistes.size()))];
            const dvec2 c = ps.pts[size_t(rnd() * double(ps.pts.size()))];
            const double a = rnd() * 2 * PI, r = 15 + rnd() * rnd() * 500, x = c.x + std::cos(a) * r, z = c.y + std::sin(a) * r;
            const double t0 = perfMs();
            const to_piste::Spot q = to_piste::find(world, scenery, lines, dvec3(x, world.height(x, z), z));
            const double ms = perfMs() - t0;
            slow = std::max(slow, ms); sum += ms;
            if (!q.ok) { none++; continue; }
            far = std::max(far, q.away);
            if (!player.groomedAt(q.x, q.z)) off2++;
            if (from.size() < 40 && !player.groomedAt(x, z) && std::hypot(x, z) > 320 && transport.laneDistance(x, z) > 10) from.push_back({x, z});
          }
          SL_INFO("[pistetest] 1500 places: %d with nowhere to go, %d put off the groomed snow, furthest %.0f m, %.2f ms on average, %.2f ms at most", none, off2, far, sum / 1500, slow);
          bad += none + off2;
        }
      }
      if (pk < 0 || pf > 150) {
        pk++; pf = 0;
        if (pk >= int(from.size())) { SL_INFO("[pistetest] %d places, %d bad -> %s", int(from.size()), bad, bad ? "FAIL" : "PASS"); running = false; }
        else {
          player.hasSkis = true; player.setSkisOn(true);
          player.teleport(from[size_t(pk)].x, from[size_t(pk)].y, pk * 0.7);
          terrain.update(player.pos); scenery.finish(player.pos);
          was = player.pos;
        }
      }
      pf++;
      input.inject(Action::Unstuck, pf == 60);
      if (pf == 58 && !opt.png.empty() && pk < 6 && pendingPng.empty()) pendingPng = pngVariant(opt.png, ("piste_" + std::to_string(pk) + "_a").c_str());
      if (pf == 61) { terrain.update(player.pos); scenery.finish(player.pos); }
      if (pf == 110) {
        const double y = world.pisteHeight(player.pos.x, player.pos.z), dy = world.pisteHeight(player.pos.x + std::sin(player.heading) * 6, player.pos.z + std::cos(player.heading) * 6) - y;
        const bool in = player.groomedAt(player.pos.x, player.pos.z), ok = in && player.mode == PlayerMode::Ski && player.skisOn && std::fabs(player.pos.y - y) < 0.4 && dy < 0.6 && !scenery.treeAt(player.pos.x, player.pos.z, 1.0, true);
        if (!ok) bad++;
        SL_INFO("[pistetest] %d from (%.0f, %.0f, %.0f) to (%.0f, %.0f, %.0f): %s, %.1f m above the snow, %.1f m down in the next 6 m, %.0f km/h -> %s", pk, was.x, was.y, was.z, player.pos.x, player.pos.y, player.pos.z,
                in ? "on the run" : "NOT ON A RUN", player.pos.y - y, -dy, player.speed() * 3.6, ok ? "ok" : "BAD");
        if (!opt.png.empty() && pk < 6 && pendingPng.empty()) pendingPng = pngVariant(opt.png, ("piste_" + std::to_string(pk) + "_b").c_str());
      }
    }
    if (off("falltest") && opt.autotest && at == AT::Ski) {   // (debug: wipeouts at given speeds: game/falltest.h)
      static FallTest ft;
      bool press = false; std::string name;
      if (!pendingPng.empty()) name = "-";
      if (ft.frame(frameDt, player, rig, world, press, name)) at = AT::Done;
      if (press) input.inject(Action::Interact, true); else input.inject(Action::Interact, false);
      if (!name.empty() && name != "-" && !opt.png.empty()) pendingPng = pngVariant(opt.png, name.c_str());
    }
    if (off("peaktest") && opt.autotest && at == AT::Ski) {   // (debug: down from every big summit: game/peaktest.h)
      static PeakTest pt;
      float st = 0; std::string name;
      if (!pendingPng.empty()) name = "-";
      if (!pt.init) pageexport::write(world, lifts);
      if (pt.frame(frameDt, player, world, terrain, st, name)) at = AT::Done;
      input.injectMove(st, 0);
      if (!name.empty() && name != "-" && !opt.png.empty()) pendingPng = pngVariant(opt.png, name.c_str());
    }
    if (off("shoptest") && opt.autotest && at == AT::Ski) {   // (debug: through every shop's door: game/shop_test.h)
      static ShopTest st;
      if (pendingPng.empty()) st.frame(shops, player, frameDt);
      if (!st.photo.empty() && !opt.png.empty()) pendingPng = pngVariant(opt.png, st.photo.c_str());
      if (st.done) at = AT::Done;
    }
    if (off("shopdoor") && opt.autotest && at == AT::Ski) {   // (debug: in and out of every shop on foot, by the walking key alone)
      static ShopDoorTest st;
      st.frame(shops, player, frameDt); doorKey = st.forward;
      if (!st.photo.empty() && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, st.photo.c_str());
      if (st.done) at = AT::Done;
    }
    if (off("shopstroll") && opt.autotest && at == AT::Ski) {   // (debug: all over every shop's rooms, by the walking key alone)
      static ShopStrollTest st;
      st.frame(shops, player, frameDt); doorKey = st.forward;
      if (!st.photo.empty() && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, st.photo.c_str());
      if (st.done) at = AT::Done;
    }
    if (off("changetest") && opt.autotest && at == AT::Ski) {   // (debug: one press in front of each change board, there and back)
      static int f = 0, leg = 0;
      const auto tell = [&](const char* what) {
        const int cb = changeSigns.at(player.pos);
        SL_INFO("[changetest] %s: at (%.1f, %.2f, %.1f), ground %.2f, %s%s", what, player.pos.x, player.pos.y, player.pos.z, world.groundHeight(player.pos.x, player.pos.z, player.pos.y + 1), cb < 0 ? "no board here" : "a board to the ", cb < 0 ? "" : changeSigns.train(cb));
      };
      const int q = f++ % 150;
      static dvec3 stand(0);
      if (f == 1) stand = changeSigns.across(2);
      input.inject(Action::Forward, false); input.inject(Action::Jump, false); input.injectMove(0, 0);
      if (q == 80) { const double y = stand.z; stand.x -= std::cos(y) * 2.9; stand.y += std::sin(y) * 2.9; }   // (a few steps over to the board)
      if (q == 80) { player.setSkisOn(false); player.teleport(stand.x, stand.y, stand.z); player.vel = dvec3(0); }
      if (f == 1) { player.setSkisOn(false); const dvec3 to = changeSigns.across(2); player.teleport(to.x, to.y, to.z); streamIn = true; }
      if (q == 90) { tell("before"); if (!opt.png.empty()) pendingPng = pngVariant(opt.png, ("leg" + std::to_string(leg)).c_str()); }
      input.inject(Action::Interact, q >= 95 && q < 98);
      if (q == 100) { tell("after"); stand = {player.pos.x, player.pos.z, player.heading}; if (++leg == 3) at = AT::Done; }
    }
    if (off("bodylook") && opt.autotest && at == AT::Ski) {   // (debug: on foot through your own eyes: game/looktest.h)
      static const double PT[] = {0, -0.25, -0.45, -0.7, -1.0, -1.3};
      static const char* const GN[] = {"stand", "walk", "run"};
      static int k = 0, shots = 0; static double t0 = -1; static dvec3 from(0); static double fromYaw = 0;
      const int g = k / 6, p = k % 6;
      if (t0 < 0) {
        double x = 4, z = 34, h = PI;
        if (const char* e = std::getenv("SKI_LEGACY_AT")) std::sscanf(e, "%lf,%lf,%lf", &x, &z, &h);
        from = dvec3(x, 0, z); fromYaw = h; player.setSkisOn(false); player.view = Player::View::First;
      }
      if (t0 < 0 || (p == 0 && shots == 0 && t0 >= 0 && simTime - t0 < 1e-6)) player.teleport(from.x, from.z, fromYaw);
      if (t0 < 0) t0 = simTime;
      player.view = Player::View::First; player.debugLookPitch(PT[p]);
      input.injectMove(0, g > 0 ? 1 : 0); input.inject(Action::Sprint, g == 2);
      // (at every pitch two pictures, half a stride apart)
      if (pendingPng.empty() && simTime - t0 > (p == 0 ? 1.5 : 0.6) + shots * (g == 2 ? 0.30 : 0.45)) {
        pendingPng = pngVariant(opt.png, (std::string("look_") + GN[g] + std::to_string(p) + (shots ? "b" : "a")).c_str());
        SL_INFO("[bodylook] %s pitch %.2f: %.1f m/s, hands %s", GN[g], PT[p], player.speed(), rig.rig.fpView.visible ? "in view" : "hidden");
        if (++shots == 2) { shots = 0; k++; t0 = simTime; if (k % 6 == 0) player.teleport(from.x, from.z, fromYaw); if (k >= 18) { SL_INFO("[bodylook] done"); at = AT::Done; } }
      }
    }
    // (debug: dragtest,shotonly --autotest --png o.png, SKI_LEGACY_DRAG=<line>) up a button lift and off at the top
    if (off("dragtest") && opt.autotest && at == AT::Ski && !drags.lines().empty()) {
      static double t0 = -1, next = 0, upAt = -1, offAt = -1;
      static int n = 0, li = 0;
      if (t0 < 0) {
        t0 = simTime; next = 1;
        if (const char* e = std::getenv("SKI_LEGACY_DRAG")) li = std::atoi(e) % int(drags.lines().size());
        const auto& l = drags.lines()[size_t(li)];
        if (const char* e = std::getenv("SKI_LEGACY_CHAR")) { save.character = e; rig.load(assets, rigColour()); }
        if (save.skis.empty()) save.skis = "rental";
        player.hasSkis = true; player.view = Player::View::Third; player.setSkisOn(true);
        player.teleport(l.b.x - l.dir.x * 11 + l.side.x * 2.5, l.b.y - l.dir.y * 11 + l.side.y * 2.5, std::atan2(l.dir.x, l.dir.y));
      }
      const double t = simTime - t0;
      if (t > 4 && upAt < 0 && !drags.active() && offAt < 0) { drags.start(size_t(li), player); SL_INFO("[dragtest] in the queue"); upAt = -2; }
      if (upAt == -2 && drags.pulled()) { upAt = t; SL_INFO("[dragtest] on the plate after %.1f s", t); }
      // (SKI_LEGACY_DRAGKEYS=<a>,<b>,<c>: Space held from a to b seconds into the pull, E at c: twice as fast, and skipped)
      if (const char* e = std::getenv("SKI_LEGACY_DRAGKEYS"); e && upAt >= 0 && offAt < 0) {
        double a = 1e9, b = 1e9, c = 1e9; std::sscanf(e, "%lf,%lf,%lf", &a, &b, &c);
        const double u = t - upAt;
        static bool was = false, pressed = false; static dvec3 from; static double since = 0, said = 0;
        const bool on = u >= a && u < b;
        if (on != was) { input.inject(Action::Jump, on); was = on; from = player.pos; since = t; }
        if (t > said + 1) { if (since > 0 && t > since + 0.5) SL_INFO("[dragtest] %s: %.2f m/s, hint '%s', prompt '%s'", on ? "Space held" : "normal", glm::length(player.pos - from) / (t - since), rideLine.c_str(), prompt.c_str()); if (since == 0) { from = player.pos; since = t; } said = t; }
        if (u >= c && !pressed) { pressed = true; input.inject(Action::Interact, true); SL_INFO("[dragtest] E pressed at %.1f %.1f %.1f", player.pos.x, player.pos.y, player.pos.z); }
        else if (pressed) input.inject(Action::Interact, false);
      }
      if (upAt >= 0 && !drags.active() && offAt < 0) { offAt = t; next = t; SL_INFO("[dragtest] off after %.1f s", t); }
      if (upAt >= 0 && offAt < 0) { static const double from[4] = {0.0, 0.9, 1.6, -0.6}; player.debugCamYaw(player.heading + PI + from[n % 4]); }   // (from behind, from the side)
      if (std::getenv("SKI_LEGACY_DRAGFP") && upAt >= 0 && offAt < 0 && t > upAt + 4) {   // (through your own eyes: ahead, then down at the disc and the skis)
        const std::vector<Look>& LK = looksRound();
        static size_t lk = 0; static double at0 = -1;
        if (at0 < 0) at0 = t;
        if (lk >= LK.size()) { SL_INFO("[dragtest] done"); at = AT::Done; }
        else {
          player.view = Player::View::First; player.debugLookPitch(LK[lk].pitch); player.debugLookYaw(LK[lk].yaw);
          if (t > at0 + 1.0 && pendingPng.empty() && !opt.png.empty()) { pendingPng = pngVariant(opt.png, ("tow_" + LK[lk].name).c_str()); lk++; at0 = t; }
        }
        next = t + 1;
      }
      if (t >= next && pendingPng.empty() && !opt.png.empty()) {
        next = t + (upAt >= 0 && offAt < 0 && t > upAt + 8 ? 8 : 1.5);
        static const double fine = std::getenv("SKI_LEGACY_FINE") ? std::atof(std::getenv("SKI_LEGACY_FINE")) : 0;
        if (fine > 0) next = t + (upAt == -2 || (upAt >= 0 && t < upAt + 2.5) || (offAt >= 0 && t < offAt + 3) ? fine : 6);
        SL_INFO("[dragtest] %02d t %.1f mode %d pos %.2f %.2f %.2f ground %.2f speed %.1f", n, t, int(player.mode), player.pos.x, player.pos.y, player.pos.z, world.groundHeight(player.pos.x, player.pos.z), player.speed());
        pendingPng = pngVariant(opt.png, std::to_string(100 + n++).c_str());
      }
      if (t > 120 || (offAt >= 0 && t > offAt + 6)) { SL_INFO("[dragtest] done"); at = AT::Done; }
    }
    if (SnowTest::wanted() && opt.autotest && at == AT::Ski) {
      if (snowTest.camOn) {
        cam.lookAt(snowTest.eye, snowTest.look); cam.fovY = float(snowTest.fov);
        if (snowTest.cut) { snowTest.cut = false; terrain.update(cam.pos); scenery.finish(cam.pos); resort.update(0, cam.pos); resort.finishStreaming(cam.pos); }
      }
      std::string name;
      if (pendingPng.empty() && snowTest.frame(name) && !opt.png.empty()) pendingPng = pngVariant(opt.png, name.c_str());
    }
    // (debug) SKI_LEGACY_SHOTS="name:x,y,z,tx,ty,tz[,hour[,weather]];...": several fixed cameras in one run (heights
    // above the ground with SKI_LEGACY_SHOT_GROUND), each held SKI_LEGACY_SHOT_FRAMES frames (default 45) and written
    // to <png>_<name>.png; SKI_LEGACY_DEBUG=shotonly ends the run after the skiing phase, nohud hides the HUD
    if (const char* shots = std::getenv("SKI_LEGACY_SHOTS"); shots && at == AT::Ski && opt.autotest) {
      struct Shot { std::string name, weather; double v[6]; double hour; };
      static std::vector<Shot> list;
      static int per = 0, lastK = -1;
      if (per == 0) {
        per = 45;
        if (const char* e = std::getenv("SKI_LEGACY_SHOT_FRAMES")) per = std::max(2, std::atoi(e));
        std::string all = shots;
        for (size_t p0 = 0; p0 < all.size();) {
          size_t p1 = all.find(';', p0);
          if (p1 == std::string::npos) p1 = all.size();
          std::string one = all.substr(p0, p1 - p0);
          p0 = p1 + 1;
          size_t c = one.find(':');
          if (c == std::string::npos) continue;
          Shot sh{one.substr(0, c), "", {0, 0, 0, 0, 0, 0}, -1};
          char wx[32] = {0};
          int n = std::sscanf(one.c_str() + c + 1, "%lf,%lf,%lf,%lf,%lf,%lf,%lf,%31s", &sh.v[0], &sh.v[1], &sh.v[2], &sh.v[3], &sh.v[4], &sh.v[5], &sh.hour, wx);
          if (n < 6) continue;
          if (n < 7) sh.hour = -1;
          if (n >= 8) sh.weather = wx;
          if (sh.name.rfind("auto_", 0) == 0) {   // ("auto_...": x and z in the Autohaus's lot, z toward the road)
            const double fx = transport.autohausDir.x, fz = transport.autohausDir.y;
            for (int k : {0, 3}) { const double lx = sh.v[k], lz = sh.v[k + 2]; sh.v[k] = transport.autohaus.x + fz * lx + fx * lz; sh.v[k + 2] = transport.autohaus.z - fx * lx + fz * lz; }
          }
          if (sh.name.rfind("scr_", 0) == 0) {   // ("scr_tower:<distance>,<which>,0,0,0,0": in front of the live screen of that kind, absolute heights)
            int left = int(sh.v[1]); bool got = false;
            for (const ScreenSpot& q : screenSpots()) if (q.what.rfind(sh.name.substr(4), 0) == 0 && left-- == 0) {
              const dvec3 at(q.at[3]), e = at + glm::normalize(dvec3(q.at[2])) * sh.v[0];
              const double hg = std::getenv("SKI_LEGACY_SHOT_GROUND") ? 1 : 0;
              sh.v[0] = e.x; sh.v[1] = e.y - hg * world.height(e.x, e.z); sh.v[2] = e.z; sh.v[3] = at.x; sh.v[4] = at.y - hg * world.height(at.x, at.z); sh.v[5] = at.z; got = true;
              SL_INFO("[shot] %s: screen %s at %.1f %.1f %.1f", sh.name.c_str(), q.what.c_str(), at.x, at.y, at.z);
              break;
            }
            if (!got) { SL_WARN("[shot] no screen %s", sh.name.c_str()); continue; }
          }
          list.push_back(sh);
        }
      }
      int k = std::max(0, frame - skiFrame0) / per;
      if (k < int(list.size())) {
        const Shot& sh = list[size_t(k)];
        double v[6];
        for (int i = 0; i < 6; i++) v[i] = sh.v[i];
        if (std::getenv("SKI_LEGACY_SHOT_GROUND")) { v[1] += world.height(v[0], v[2]); v[4] += world.height(v[3], v[5]); }
        if (sh.hour >= 0) hour = sh.hour;
        if (!sh.weather.empty()) weather.snap(Weather::byId(sh.weather));
        cam.lookAt(dvec3(v[0], v[1], v[2]), dvec3(v[3], v[4], v[5]));
        cam.fovY = 60;
        // (the frame's streaming below follows this camera; everything round a new one in before its first frame)
        if (k != lastK) { lastK = k; terrain.update(cam.pos); scenery.finish(cam.pos); resort.update(0, cam.pos); resort.finishStreaming(cam.pos); }
        if ((frame - skiFrame0) % per == per - 1 && !opt.png.empty()) pendingPng = pngVariant(opt.png, sh.name.c_str());
      }
    }
    if (opt.autotest && at == AT::Ski && off("admintest") && !adminTestDone && admin.test(now, adminHooks, adminTestOk)) {   // (the admin panel, single player)
      adminTestDone = true;
      SL_INFO("[admintest] %s", adminTestOk ? "PASS" : "FAIL");
      running = false;
    }
    if (opt.autotest && at == AT::Ski && off("trainfar")) {
      // (debug: SKI_LEGACY_DEBUG=trainfar,shotonly,nohud --autotest --frames 1400 --png o.png: both trains from outside at
      // 100 / 300 / 800 / 2000 m, one standing and one under way where there is one, by day and at night:
      // o_far_<rail|express>_<stand|move>_<m>_<day|night>.png)
      static const double DIST[4] = {100, 300, 800, 2000};
      const int per = 40, k = std::max(0, frame - skiFrame0) / per, f = std::max(0, frame - skiFrame0) % per;
      if (k < 32) {
        const bool ex = (k / 16) % 2 == 1, moving = (k / 8) % 2 == 1, night = (k / 4) % 2 == 1;
        const double D = DIST[k % 4];
        static int pick = 0;
        static double az = 0;
        const int n = int(ex ? express.trainCount() : railway.trainCount());
        auto speedOf = [&](int t) { return ex ? express.trainSpeed(t) : railway.trainSpeed(t); };
        auto poseOf = [&](int t, int c) { glm::dmat4 M; if (ex) express.carPose(t, c, M); else railway.carPose(t, c, M); return M; };
        auto clearView = [&](const dvec3& eye, const dvec3& to) {
          for (int i = 1; i < 24; i++) { dvec3 p = glm::mix(eye, to, i / 24.0); if (world.height(p.x, p.z) > p.y - 1.5) return false; }
          return true;
        };
        if (f == 0 && n > 0) {
          pick = 0; az = 0;
          bool found = false;
          for (int t = 0; t < n && !found; t++) {
            if ((speedOf(t) > 3) != moving) continue;
            const glm::dmat4 M = poseOf(t, 1);
            const dvec3 c(M[3]), side = glm::normalize(dvec3(M[0]));
            const double yaw0 = std::atan2(side.x, side.z);
            for (double a : {0.0, PI, 0.5, PI - 0.5, -0.5, PI + 0.5, 1.0, PI - 1.0}) {
              dvec3 eye = c + dvec3(std::sin(yaw0 + a), 0, std::cos(yaw0 + a)) * D;
              eye.y = std::max(world.height(eye.x, eye.z) + 2.0, c.y + 2.0 + D * 0.1);
              if (clearView(eye, c + dvec3(0, 2, 0))) { pick = t; az = yaw0 + a; found = true; break; }
            }
          }
          if (!found) SL_WARN("[trainfar] no %s %s train with a clear view at %.0f m: train 0", ex ? "express" : "rail", moving ? "moving" : "standing", D);
          SL_INFO("[trainfar] %s train %d (%.0f km/h) from %.0f m, %s", ex ? "express" : "rail", pick, speedOf(pick) * 3.6, D, night ? "night" : "day");
        }
        if (n > 0) {
          const glm::dmat4 M = poseOf(pick, 1);
          const dvec3 c(M[3]);
          dvec3 eye = c + dvec3(std::sin(az), 0, std::cos(az)) * D;
          eye.y = std::max(world.height(eye.x, eye.z) + 2.0, c.y + 2.0 + D * 0.1);
          hour = night ? 22.5 : 11.0;
          cam.lookAt(eye, c + dvec3(0, 2, 0));
          cam.fovY = D > 1000 ? 20 : D > 500 ? 30 : 45;   // (a long lens further out: the train still fills a part of the frame)
          if (f == 0) { terrain.update(cam.pos); scenery.finish(cam.pos); resort.update(0, cam.pos); resort.finishStreaming(cam.pos); }
          if (f == per - 1 && !opt.png.empty()) {
            char nm[96];
            std::snprintf(nm, sizeof nm, "far_%s_%s_%d_%s", ex ? "express" : "rail", moving ? "move" : "stand", int(D), night ? "night" : "day");
            pendingPng = pngVariant(opt.png, nm);
          }
        }
      }
    }
    admin.camera(cam, ev, realDt);   // (Icey27's free camera takes the view; the world streams round it)
    // (a room's windows: liveportal.js) the world is streamed round the camera carried to where the house stands
    viewCam = cam;
    if (windows.walked() && !rooms.inside()) windows.clear();   // (out of the room however you left it)
    if (windows.live() && rooms.inside()) { windows.carry(cam, rooms.toWorld(0, 0, 0)); viewCam = windows.camera(); }
    if (streamIn && (!trans.active() || trans.covered())) {   // (down from the summit: your place all there before it is shown)
      streamIn = false;
      const double s0 = perfMs();
      terrain.finish(viewCam.pos);
      const double s1 = perfMs();
      scenery.finish(viewCam.pos, 1.2);
      const double s2 = perfMs();
      resort.update(0, viewCam.pos); resort.finishStreaming(viewCam.pos);
      SL_INFO("menu: the place loaded behind the fade in %.0f ms (ground %.0f, trees %.0f, houses %.0f)", perfMs() - s0, s1 - s0, s2 - s1, perfMs() - s2);
    }
    // (Dec 30 2026, "no stutters": in a room far off the map the ground and the houses outside its door stay: they were
    // thrown away and built anew at every way out, 60 to 75 ms)
    static dvec3 outdoors(0);
    static bool hadOutdoors = false;
    const bool farRoom = rooms.inside() && !windows.live() && hadOutdoors;
    if (!farRoom) { outdoors = viewCam.pos; hadOutdoors = !rooms.inside(); }
    const dvec3 land = farRoom ? outdoors : viewCam.pos;
    static const bool streamLog = std::getenv("SKI_LEGACY_STREAMLOG") != nullptr;   // (dev: what the streaming step's time goes into)
    const double st0 = streamLog ? perfMs() : 0;
    { HitchScope hs(hitch, "terrain"); terrain.update(land); }
    const double st1 = streamLog ? perfMs() : 0;
    { HitchScope hs(hitch, "trees"); scenery.update(land); }
    const double st2 = streamLog ? perfMs() : 0;
    { HitchScope hs(hitch, "resort"); resort.update(frameDt, land); }
    if (streamLog) SL_INFO("[stream] terrain %.2f, trees %.2f, resort %.2f ms at (%.0f, %.0f)", st1 - st0, st2 - st1, perfMs() - st2, viewCam.pos.x, viewCam.pos.z);
    { HitchScope hs(hitch, "groundmap"); groundMap.update(world, renderer, land, opt.autotest && frame < 3); }   // (the valley mist's height map)
    {   // (atmosphere.js) the clouds round the camera
      HitchScope hs(hitch, "clouds");
      clouds.update(frameDt, world, viewCam.pos, {sky.snow, sky.cloud, sky.mist, sky.wind, sky.sea}, light.fogDensity, light.fogFalloff, q.clouds, frame < 3);
      renderer.setClouds(clouds.frame);
    }
    perf.add("streaming (terrain, trees, resort cells)", perfMs() - pt0);
    const double ptRig = perfMs();
    rig.showcase = showcaseOn;
    rig.sled = rideKind == Ride::Sled;
    // (drive.js placeRig) you at the wheel: posed in the seat in the car's frame; your eyes are the cockpit camera's
    rig.pilot.on = heli.inside();   // (your hands on the stick and the lever, your feet on the pedals)
    rig.pilot.shown = heli.active() && !rig.pilot.on && heli.glazed();   // (seen from outside, through its panes)
    if (rig.pilot.on || rig.pilot.shown) heli.cockpit()->pilot(heli.flight, rig.pilot);
    rig.car.on = rideKind == Ride::Car && drive.active();
    rig.car.passenger = false;
    if (rig.car.on) { rig.car.g = drive.carMatrix(); rig.car.t = drive.carTemplate(); rig.car.steer = drive.steerAngle(); rig.car.wheel = drive.wheelAngle(); rig.car.inside = drive.cockpit(); }
    else if (rideKind == Ride::Passenger && mp.active() && mp.ride.on) {   // (carride.js: your legs in the car's footwell)
      double roll = 0;
      rig.car.on = rig.car.passenger = mpCarFrame(mp, vmodels, mp.ride.owner, rig.car.g, rig.car.t, roll) && rig.car.t.S;
      rig.car.seat = mp.ride.seat;
    }
    // back to the piste (U, the car's own key): off the runs on your skis, or on foot out in the backcountry
    {
      const dvec2 me(player.pos.x, player.pos.z);
      bool off = started && !paused && !summit && rideKind == Ride::None && player.mode != PlayerMode::Sit && !rooms.inside() && !shops.inside() && !races.active() && !ward.inBed() && !heli.rescuing() && !heli.active()
        && !boarding.active() && !drags.pulled() && drags.drawn() <= 0 && !player.groomedAt(me.x, me.y);
      if (off && !player.skisOn) off = std::hypot(me.x, me.y + 20) > 260 && transport.laneDistance(me.x, me.y) > 8 && guide.roadAt(me).empty();   // (on foot in a village or on a road: you are where you want to be)
      offPisteFor = off && player.skisOn && player.mode == PlayerMode::Ski && player.speed() < 2 ? offPisteFor + frameDt : 0;
      pisteKey = off && offPisteFor > 1.5 && std::hypot(me.x, me.y + 20) > 200;
      if (off && input.takePressed(Action::Unstuck)) {
        std::vector<to_piste::Line> lines;
        for (const Piste& ps : pistes) lines.push_back({&ps.pts});
        const to_piste::Spot q = to_piste::find(world, scenery, lines, player.pos);
        if (q.ok) {
          if (!opt.autotest && !mptest) trans.fade();
          if (player.hasSkis) player.setSkisOn(true);
          player.teleport(q.x, q.z, q.heading, world.pisteHeight(q.x, q.z) + 0.5);
          streamIn = streamIn || q.away > 120;
          offPisteFor = 0; pisteKey = false;
          SL_INFO("back to the piste: %.0f m to %s at (%.1f, %.1f)", q.away, pistes[size_t(q.run)].name.c_str(), q.x, q.z);
        }
      }
    }
    rig.bed.on = ward.lying(); rig.bed.floor = ward.bedFloor(); rig.bed.hideHead = rig.bed.hideBody = !ward.third();   // (lying in your hospital bed: hospitalroom.js poseBody)
    {
      rig.onChair = player.mode == PlayerMode::Sit && rideKind == Ride::None && lifts.rideLine() && !lifts.rideLine()->gondola;
      rig.chairBar = rig.onChair ? lifts.rideBar() : 0;
      if (rig.onChair) for (int i = 0; i < 2; i++) rig.chairGrip[i] = lifts.rideGrip(i);
      {   // (your skis in the tube on the cabin's door)
        const LiftLine* rl = lifts.rideLine(); int rc = int(lifts.rideIdx());
        const bool in = player.mode == PlayerMode::Sit && rideKind == Ride::None && rl && rl->gondola;
        int rs = std::max(0, lifts.rideSeat());
        rig.rack = in ? 1 : boarding.racking(rl, rc, rs, rig.rackHand);
        if (rig.rack > 0) rl->rackOf(size_t(rc), rs, rig.rackAt, rig.rackUp, rig.rackOut);
      }
      player.liftSeat = player.mode == PlayerMode::Sit && rideKind == Ride::None && lifts.rideLine();   // (chair or cabin: your own body in view)
      if (player.liftSeat) player.liftPitch = rig.onChair ? -0.20 * lifts.rideBar() : -0.03;
      player.towed = drags.pulled() || drags.drawn() > 0.66;
      rig.step = boarding.stepping();
      rig.trainSeat = rideKind == Ride::Rail || (rideKind == Ride::Express && !express.walking()) ? TRAIN_SEAT : rideKind == Ride::Bus ? 0.46 : 0;
      if (rideKind == Ride::Bus) rig.trainWall = buses.rideWall();
      rig.glance = boarding.glance(); rig.squat = boarding.squat();
      rig.reach = drags.holding(); rig.reachP = drags.stickHand(rig.reachDn); rig.drawn = drags.drawn(); rig.polesOne = drags.waiting();
      SnowCoat::falling = light.snow; rig.sheltered = rooms.inside() || shops.inside();
      if (summit) {   // (on your skis, the poles in your hands, looking about)
        PlayerSkier::Cine& c = rig.cine;
        if (!summitWas) {
          static bool seen = false;   // (back up here from the village: faded over, the summit loaded behind it)
          if (seen) { streamIn = true; if (!opt.autotest && !trans.active()) trans.fade(); }
          seen = true;
          c = PlayerSkier::Cine(); c.on = c.snap = true; SL_INFO("menu: the summit at (%.1f, %.1f), %.0f m", summitAt.x, summitAt.z, summitAt.y + ALT0); }
        c.pos = three::V3(summitAt);
        c.st = RigState{};
        c.st.mode = RigMode::Ski; c.st.heading = summitYaw; c.st.hasNormal = true; c.st.normal = three::V3(world.groundNormal(summitAt.x, summitAt.z));
        c.st.hasEdge = true;
      } else if (summitWas) { rig.cine = PlayerSkier::Cine(); rig.rig.snapPose(); streamIn = true; if (!opt.autotest && !trans.active()) trans.fade(); }
      summitWas = summit;
      rig.update(paused && !summit ? 0 : frameDt, player, world);
      if (drags.drawn() > 0 && rig.rig.ready()) drags.seatMine(dvec3(rig.rig.plateSpot(three::V3(std::sin(player.heading), 0, std::cos(player.heading)))));
    }
    if (rig.bed.on) ward.setBody(dvec3(rig.rig.bedEye), dvec3(rig.rig.bedBody));
    drive.setEyeRig(rig.eyeRigOk, dvec3(rig.eyeRig));
    scenery.dynamic.clear();
    if (transport.loaded()) {
      drive.fillColliders(scenery.dynamic);
      towTruck.fillColliders(scenery.dynamic);
      traffic.fillColliders(scenery.dynamic);
      buses.fillColliders(scenery.dynamic);
      railway.fillColliders(scenery.dynamic, player.pos);
      express.fillColliders(scenery.dynamic, player.pos);
      chalets.fillColliders(scenery.dynamic);
      werk.fillColliders(scenery.dynamic);
      sleds.fillColliders(scenery.dynamic);
      sfx.fillColliders(scenery.dynamic);
    }
    rooms.fillColliders(scenery.dynamic);
    if (!rooms.inside()) showroom.fillColliders(scenery.dynamic, player.pos);   // (the tow trucks in the yard)
    heli.fillColliders(scenery.dynamic);
    drive.around.clear();
    if (drive.active()) { chalets.fillColliders(drive.around); werk.fillColliders(drive.around); showroom.fillColliders(drive.around, drive.pos()); }

    // ---------------------------------------------------------------- (Phase 7) camera shake, screen effects, skis, outfit
    {
      // the equipped skis' speed / grip into the physics (player.js this.ski)
      if (const SkiDef* sk = skiById(save.skis)) { player.skiSpeed = sk->speed; player.skiGrip = sk->grip; } else player.skiSpeed = player.skiGrip = 1;
      // (main.js: player.hasSkis = !!save.skis: a new save has no skis, so none on your back and none to put on; the
      // player started with hasSkis = true in single player)
      player.hasSkis = !save.skis.empty();
      if (!player.hasSkis && player.skisOn) player.setSkisOn(false);
      rig.changeClothes();
      // the outfit on the skier (re-applied when it or the character changes)
      if ((frame % 15 == 0 || outfitShop.isOpen()) && rig.loaded()) {
        nlohmann::json eq = save.outfits.equipped.is_object() && save.outfits.equipped.contains(save.character) ? save.outfits.equipped[save.character] : nlohmann::json();
        // (the outfit shop: the selected row tried on, on you)
        if (std::array<std::string, 4> pv; outfitShop.preview(pv)) { eq = nlohmann::json::object(); static const char* sl[4] = {"jacket", "trousers", "helmet", "lens"}; for (size_t i = 0; i < 4; i++) if (!pv[i].empty()) eq[sl[i]] = pv[i]; }
        std::string key = std::to_string(rig.generation()) + save.character + (eq.is_object() ? eq.dump() : std::string());
        if (key != outfitKey) {
          outfitKey = key;
          auto col = [&](const char* slot) {
            if (!eq.is_object() || !eq.contains(slot) || !eq[slot].is_string()) return vec4(0);
            const OutfitDef* od = outfitById(eq[slot].get<std::string>());
            if (!od) return vec4(0);
            return vec4(float((od->base >> 16) & 255) / 255.f, float((od->base >> 8) & 255) / 255.f, float(od->base & 255) / 255.f, 1.f);
          };
          auto id = [&](const char* slot) { return eq.is_object() && eq.contains(slot) && eq[slot].is_string() ? eq[slot].get<std::string>() : std::string(); };
          (void)col;
          // (the first time behind the loading screen, and when you change to the other character)
          static int dressedGen = -1;
          rig.applyOutfitIds(*dev, id("jacket"), id("trousers"), id("helmet"), id("lens"), (opt.autotest && !hitchTest) || dressedGen != int(rig.generation()));
          dressedGen = int(rig.generation());
          if (opt.autotest) SL_INFO("[autotest] outfit applied: %s -> %s", eq.dump().c_str(), rig.dressed() ? "recoloured" : "original");
        }
      }
      // camera shake (SETTINGS): at speed on skis a fine buzz, landings / crashes / car knocks a jolt
      // (in a car or on a snowmobile the picture stays still: the user, Dec 31 2026, "the car still vibrates when you go fast")
      double sp = rideKind == Ride::Car ? drive.speed() : player.speed();
      double buzz = (player.mode == PlayerMode::Ski && !player.air && rideKind == Ride::None) ? smoothstep(14, 32, sp) * 0.25 : 0;
      shakeAmt = std::max(0.0, shakeAmt - frameDt * 1.8);
      double sa = save.settingOn("camShake") && !paused && started ? std::min(1.0, shakeAmt + buzz) : 0;
      if (sa > 0.001) {
        double tt = simTime * 37;
        float yawJ = float(sa * 0.006 * (std::sin(tt * 1.3) + 0.6 * std::sin(tt * 2.9 + 1.7)));
        float pitJ = float(sa * 0.006 * (std::sin(tt * 1.7 + 0.4) + 0.6 * std::sin(tt * 3.3)));
        mat3 rot = mat3(glm::rotate(mat4(1), yawJ, cam.basis[1]) * glm::rotate(mat4(1), pitJ, cam.basis[0]));
        cam.basis = rot * cam.basis;
      }
      if (fastDriving) fastDrive.seen(cam, drive);
      // the screen effects (SETTINGS speedFx / vignette): streaks at speed, a vignette, the flash of a hard landing,
      // the red edge of a crash
      fxFlash = std::max(0.0, fxFlash - frameDt * 2.5);
      fxHit = std::max(0.0, fxHit - frameDt * 1.2);
      renderer.fx.vignette = save.settingOn("vignette") ? 0.12f : 0.f;   // (the snow stays white into the corners)
      // (post.js render: the skier's speed only (0 off skis: none in a car), fading in from ~75 km/h, full by ~140,
      // eased so bumps in speed don't flicker them; never above the old 0.9 at the very top)
      const double streakTo = save.settingOn("speedFx") && started && player.mode == PlayerMode::Ski && rideKind == Ride::None ? smoothstep(21, 39, player.speed()) * 0.9 : 0;
      if (!paused) fxStreaks += (streakTo - fxStreaks) * (1 - std::exp(-frameDt * 3));
      renderer.fx.streaks = paused ? 0.f : float(fxStreaks);
      renderer.fx.flash = save.settingOn("speedFx") ? float(fxFlash) : 0.f;
      renderer.fx.hit = save.settingOn("vignette") ? float(fxHit) : 0.f;
      // the 3D's resolution follows what this computer manages (engine/dynres.h); the display and the menus stay at the
      // screen's own
      if (dynOn && started) {
        const double own = plat->threadSeconds();
        double chipLo = 0, chipHi = 0;
        const int chipN = pace.take(chipLo, chipHi);
        dyn.chip(chipN, chipLo, chipHi);
        // (a frame rate limit below 60 set by the player: such a frame is not late)
        if (own0 >= 0 && dyn.frame(fpsCap > 0 && fpsCap < 60 ? wallFrame * fpsCap / 60 : wallFrame, own - own0)) {
          dynDue = true;
          save.set("dynRes", std::round(dyn.scale() * 1000) / 1000);
          static double told = 0;
          if (std::fabs(dyn.scale() - told) > 0.05) { told = dyn.scale(); SL_INFO("3D resolution: %.0f %% (the graphics chip: %.1f - %.1f ms)", told * 100, chipLo, chipHi); }
        }
        // (room for more than the buffers hold: larger ones, while a menu is open)
        if (paused && dynTop < 1 && dyn.atTop() > 8) {
          dynTop = std::min(1.0, dynTop * 1.2);
          dyn.begin(dyn.scale(), q.leastScale(), dynTop);
          renderer.setTopScale(float(std::clamp(save.setting("renderScale", 1), 0.5, 1.0) * dynTop));
        }
        own0 = own;
      } else own0 = -1;
      sfx.update(paused ? 0 : frameDt, hour, light.night, weather.wind, viewCam.pos);
    }

    // ---------------------------------------------------------------- (Phase 7) audio: the listener, the mixes, the events
    {
      sl::ScopedTimer stAudio(perf, "audio");
      audio.setListener(cam.pos, cam.forward());
      audio.setPaused(paused);
      Audio::State as;
      as.speed = float(player.speed()); as.sideslip = float(player.sideslip); as.edge = float(std::fabs(player.edge));
      as.grounded = !player.air; as.air = player.air; as.tuck = player.tuck;
      as.skiing = player.mode == PlayerMode::Ski && rideKind == Ride::None;
      as.riding = player.mode == PlayerMode::Sit && rideKind == Ride::None && lifts.rideLine() != nullptr;
      as.altitude = float(std::max(0.0, player.pos.y)); as.snow = float(weather.snow); as.weatherWind = float(weather.wind);
      as.ice = float(std::min(1.0, weather.icy)); as.powder = player.mode == PlayerMode::Ski && !player.groomedAt(player.pos.x, player.pos.z) ? 0.8f : 0.1f;
      as.indoor = rooms.inside() || shops.inside() || rideKind == Ride::Bus || rideKind == Ride::Rail || rideKind == Ride::Express || rideKind == Ride::Car;
      audio.setState(as);
      Audio::Car ac;
      ac.on = rideKind == Ride::Car;
      if (ac.on) {
        ac.profile = drive.carName();
        ac.electric = drive.electric(); ac.rpm = float(drive.rpm()); ac.load = float(drive.load()); ac.squeal = float(drive.squeal());
        ac.horn = drive.hornOn(); ac.speed = float(drive.speed()); ac.shift = drive.shifting(); ac.inside = drive.cockpit();
        ac.crank = drive.crank(); ac.firing = drive.firing(); ac.slip = float(drive.slip()); ac.brake = drive.brakePedal();
        { const Grip g = drive.surface(); ac.tar = float(g.tar); ac.snow = float(g.snow); ac.deep = float(g.deep); }
        ac.scrape = float(drive.scrape());
      }
      if (rideKind == Ride::Car && prevRideKind != Ride::Car) audio.carStart(drive.electric());
      prevRideKind = rideKind;
      audio.setCar(ac);
      {
        float sp = float(sleds.speed());
        audio.setSled(rideKind == Ride::Sled, std::min(1.f, 0.15f + sp / 30), input.down(Action::Forward) ? 1.f : 0.f, sp);
      }
      dvec3 sirenP(0), heliP(0);
      const bool siren = heli.sirenAt(sirenP);
      audio.setSiren(siren, sirenP);
      double chopRpm = 1; bool chopIn = false;
      bool chop = heli.rotorAt(heliP, chopRpm, chopIn);
      if (chop && chopIn) heliP = cam.pos;   // (in the cabin)
      if (!chop && !rooms.inside()) chop = botRescue.rotorAt(heliP);
      audio.setChopper(chop, heliP);
      // the air horns: a bus pulling out of a stop, a train leaving a station (heard within a few hundred metres)
      for (const dvec3& p : buses.departures) if (glm::length(p - cam.pos) < 400) audio.horn((int(p.x * 7) & 1) ? "bus" : "bus2", &p, 0.8f);
      buses.departures.clear();
      for (const dvec3& p : railway.departures) {
        if (glm::length(p - cam.pos) < 1500) audio.horn("train", &p);
        if (rideKind == Ride::Rail && glm::length(p - player.pos) < 60) { audio.paGong(); audio.announce(railway.rideUp() ? "rail_dep_up" : "rail_dep_down", 1.1f); }
      }
      railway.departures.clear();
      for (const dvec3& p : express.departures) {
        if (glm::length(p - cam.pos) < 1500) audio.horn("train_short", &p, 0.8f);
        if (rideKind == Ride::Express && glm::length(p - player.pos) < 120) audio.paGong();
      }
      express.departures.clear();
      if (rideKind == Ride::Rail) {   // the Wolkenspitzbahn's recorded PA: arriving at a halt / the terminus
        TrainRide tr = railway.ride();
        bool at = tr.atStop || tr.arrived;
        if (at && !railAtStop) {
          std::string k = tr.stop;
          std::transform(k.begin(), k.end(), k.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
          const char* key = k.find("wolkensee") != std::string::npos ? "rail_arr_wolkensee" : k.find("wolkenplatt") != std::string::npos ? "rail_arr_wolkenplatt" : "rail_arr_village";
          audio.paGong(); audio.announce(key, 1.1f);
        }
        railAtStop = at;
      } else railAtStop = false;
      // the race: the countdown, the gates and checkpoints, the finish (the announcer)
      for (const std::string& snd : races.sounds) {
        if (snd.rfind("count:", 0) == 0) { audio.play("beep"); audio.announce(snd.substr(6)); }
        else if (snd == "go") { audio.play("go"); audio.announce("go"); }
        else if (snd == "checkpoint") { audio.play("gate"); audio.announce("checkpoint"); }
        else if (snd == "gate") audio.play("gate");
        else if (snd == "miss") audio.play("miss");
        else if (snd == "chime") audio.play("chime");   // (podium.js fire: the confetti cannons)
        else if (snd == "whoosh") audio.play("whoosh");   // (intro.js: the cut to the start gate)
        else if (snd.rfind("announce:", 0) == 0) audio.announce(snd.substr(9));   // (session.js: the announcer names the course)
        else if (snd.rfind("finish:", 0) == 0) {
          std::string r = snd.substr(7);
          audio.play("finish");
          audio.announce(r == "record" ? "pb" : r == "1" ? "first" : r == "2" ? "second" : r == "3" ? "third" : "finish", 0.5f);
        } else if (snd.rfind("medal:", 0) == 0) audio.announce(snd.substr(6), 1.6f);
      }
      if (opt.autotest && !races.sounds.empty()) for (const auto& snd : races.sounds) SL_INFO("[autotest] race sound: %s", snd.c_str());
      races.sounds.clear();
      // the soundtrack: the menu, a race (its results), freeride
      std::string mctx = !started ? "menu" : races.active() ? (races.resultsUp() || races.finished() ? "results" : "race") : "freeride";
      audio.music(mctx);
      audio.update(frameDt);
    }

    // render (the autotest's walking / riding phases draw every 4th frame: llvmpipe is slow)
    bool pngVillage = opt.autotest && at == AT::Collide && phaseFrame == 59;
    bool pngRide = opt.autotest && at == AT::Lift && boarded && !ridePng && rideT >= 12;
    bool rendered = hitchTest || !(opt.autotest && at != AT::Ski && at != AT::Menu && at != AT::Map) || phaseFrame % (at == AT::Race ? 8 : 4) == 0 || pngVillage || pngRide || nightShot >= 0;
    if (nightShot >= 0) {   // (the night shots' cameras: the plaza, then the snow gun nearest it)
      dvec3 eye, at2;
      if (nightShot < 16) { eye = dvec3(30, 0, 22); at2 = dvec3(-8, 0, -18); }
      else if (nightShot >= 34) {   // behind a traffic car on its road: its lights, the pool ahead, its plate
        const Traffic::Car* tc = nullptr;
        for (const auto& c : traffic.list) if (c.mode == Traffic::Car::Mode::Road) { tc = &c; break; }
        if (tc) {
          dvec3 f(std::sin(tc->yaw), 0, std::cos(tc->yaw));
          eye = dvec3(tc->x, 0, tc->z) - f * 9.0; at2 = dvec3(tc->x, 0, tc->z) + f * 12.0;
        } else { eye = dvec3(30, 0, 22); at2 = dvec3(-8, 0, -18); }
      } else {
        dvec3 gp(0), gd(0, 0, 1);
        sfx.gunNear(dvec3(0, 0, -300), gp, gd);
        dvec3 side = glm::normalize(glm::cross(gd, dvec3(0, 1, 0)));
        eye = gp + side * 22.0 - gd * 6.0; at2 = gp + gd * 14.0;
      }
      eye.y = world.height(eye.x, eye.z) + 5; at2.y = world.height(at2.x, at2.z) + 2;
      cam.lookAt(eye, at2);
      cam.fovY = 60;
      terrain.update(cam.pos);
      scenery.update(cam.pos);
      resort.update(0, cam.pos);
      resort.finishStreaming(cam.pos);
      sfx.update(0.05, hour, light.night, weather.wind, cam.pos);
    }
    if (mptest && pendingPng.empty() && mpLive.renderFrames <= 0) rendered = false;
    // (debug: SKI_LEGACY_SPARSE=n, the self-tests without a graphics card: every n-th frame drawn, and each picture's)
    static const int sparse = std::getenv("SKI_LEGACY_SPARSE") ? std::max(1, std::atoi(std::getenv("SKI_LEGACY_SPARSE"))) : 1;
    // (debug: SKI_LEGACY_ONLY=a+b: of a test's pictures only those whose name has one of these in it)
    if (static const char* const only = std::getenv("SKI_LEGACY_ONLY"); opt.autotest && only && !pendingPng.empty()) {
      const std::string name = pendingPng.substr(pendingPng.find_last_of('/') + 1);
      bool want = false; std::string t; std::istringstream is{std::string(only)};
      while (std::getline(is, t, '+')) want = want || (!t.empty() && name.find(t) != std::string::npos);
      if (!want) pendingPng.clear();
    }
    if (opt.autotest && sparse > 1 && pendingPng.empty() && frame % sparse) rendered = false;
    fxOwed++;
    if (mpLive.renderFrames > 0) mpLive.renderFrames--;   // (debug mplive "render N": N frames drawn, so a shot is settled)   // (llvmpipe: the network test draws only its screenshots, so it runs at a real frame rate)
    if (const char* shot = std::getenv("SKI_LEGACY_SHOT"); shot && at == AT::Ski) {   // (debug: a fixed camera "x,y,z,tx,ty,tz")
      double v[6] = {0};
      if (std::sscanf(shot, "%lf,%lf,%lf,%lf,%lf,%lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
        if (std::getenv("SKI_LEGACY_SHOT_GROUND")) { v[1] += world.height(v[0], v[2]); v[4] += world.height(v[3], v[5]); }   // (heights above the ground)
        cam.lookAt(dvec3(v[0], v[1], v[2]), dvec3(v[3], v[4], v[5]));
        cam.fovY = 60;
        terrain.update(cam.pos);
        static bool shotReady = false;   // (the trees and rocks round the fixed camera, all in before its first frame)
        if (!shotReady) { shotReady = true; scenery.finish(cam.pos); }
        scenery.update(cam.pos);
        resort.update(0, cam.pos);
      }
    }
    if (opt.autotest && at == AT::Ski && off("wrecktest") && !wreckTest.done) {   // (debug: wrecks on a busy road, the queue behind: game/wrecktest.cpp)
      WreckTestEnv we;
      we.drive = &drive; we.traffic = &traffic; we.transport = &transport; we.world = &world; we.player = player.pos; we.simTime = simTime; we.prompt = prompt; we.toast = toast;
      we.teleport = [&](double x, double z, double h) { player.setSkisOn(false); player.teleport(x, z, h); player.vel = dvec3(0); };
      we.enterCar = [&](int i) { if (drive.enter(i)) { rideKind = Ride::Car; player.setSkisOn(false); dvec3 sp, sf; drive.seat(sp, sf); player.sitOn(sp, sf); } };
      we.png = [&](const std::string& v) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, v.c_str()); };
      we.repair = [&](const std::string& plate) { if (werk.repaired) werk.repaired(plate); };
      if (dvec3 wc, wl; wreckTest.frame(we, wc, wl)) { cam.lookAt(wc, wl); cam.fovY = 60; terrain.update(cam.pos); scenery.update(cam.pos); resort.update(0, cam.pos); }
    }
    if (dvec3 np; opt.autotest && at == AT::Ski && off("npcshot") && npcs.debugSkier(size_t(frame / 120) % 6, np, npcH)) {
      const double nh = npcH;
      // (debug: the piste skiers close up, from the side, a skier every 120 frames: o_npc<k>.png)
      const dvec3 side(std::cos(nh), 0, -std::sin(nh));
      cam.lookAt(np + side * 4.5 + dvec3(std::sin(nh), 0, std::cos(nh)) * 1.5 + dvec3(0, 1.4, 0), np + dvec3(0, 0.7, 0)); cam.fovY = 50;
      terrain.update(cam.pos); scenery.update(cam.pos);
      if (frame % 120 == 100 && frame / 120 < 12 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, ("npc" + std::to_string(frame / 120)).c_str());
    }
    if (opt.autotest && at == AT::Ski && off("hurttest")) {   // (debug: a skier hit at 120 km/h and flown out, from the first tumble till the helicopter has gone: o_hurt_<n>.png)
      static double ht = 0, next = 0; static int n = 0, done = 0; static dvec3 lie(0), eye(0); static bool hit = false;
      static const double every = std::getenv("SKI_LEGACY_HURTEVERY") ? std::atof(std::getenv("SKI_LEGACY_HURTEVERY")) : 1.5;
      dvec3 p; double h = 0;
      if (!hit && frame > 40) {
        const size_t i = npcs.debugMoving(0);
        if (npcs.debugSkier(i, p, h)) { hit = true; npcs.debugHurt(i, dvec3(std::sin(h), 0.1, std::cos(h)) * (120 / 3.6)); lie = p; player.setSkisOn(false); player.teleport(p.x + std::cos(h) * 9, p.z - std::sin(h) * 9, h); }
      }
      if (hit) {
        ht += frameDt;
        bool down = false;
        if (npcs.lies(1, p, down) && (!down || glm::length(p - lie) < 60)) { if (p.y < world.height(p.x, p.z) + 1.5) lie = p; }
        else if (!npcs.lies(1, p, down)) p = lie;
        // (from where no tree stands in between)
        static dvec3 seen(1e9), from(0);
        if (glm::length(lie - seen) > 3) {
          seen = lie;
          double best = 1e9;
          for (int a = 0; a < 24; a++) for (double d : {20.0, 13.0}) {
            const dvec3 w = lie + dvec3(std::sin(a * PI / 12), 0, std::cos(a * PI / 12)) * d;
            double bad = d < 14 ? 0.5 : 0;
            for (double k = 0.1; k <= 1.15; k += 0.07) { const dvec3 q = lie + (w - lie) * k; bad += scenery.treeAt(q.x, q.z, 0.8, true) != nullptr; }
            if (world.height(w.x, w.z) > lie.y + 4) bad += 1;
            if (bad < best) { best = bad; from = w; }
          }
        }
        eye = dvec3(from.x, std::max(world.height(from.x, from.z), lie.y - 1.5) + 2.0, from.z);
        const double up = std::max(1.0, std::min(12.0, (p.y - lie.y) * 0.6 + (botRescue.active() ? 6.5 : 0.6)));
        cam.lookAt(eye, lie + dvec3(0, up, 0)); cam.fovY = 62;
        terrain.update(cam.pos); scenery.update(cam.pos);
        if (ht >= next && !opt.png.empty() && pendingPng.empty()) { next = ht + every; char nm[24]; std::snprintf(nm, sizeof nm, "hurt_%02d", n++); pendingPng = pngVariant(opt.png, nm); SL_INFO("[hurttest] %s at %.1f s: the helicopter: %s; the skier %s at (%.1f, %.1f, %.1f), %.1f m over the snow", nm, ht, botRescue.stage(), npcs.lies(1, p, down) ? npcs.stands(1) ? "on their feet or in the harness" : down ? "down" : "tumbling" : "gone", p.x, p.y, p.z, p.y - world.height(p.x, p.z)); }
        if (ht > 8 && !npcs.lies(1, p, down) && !botRescue.active() && ++done == 1) SL_INFO("[hurttest] done after %.0f s", ht);
        if (done > 10) { std::fflush(stdout); std::exit(0); }
      }
    }
    static size_t seqWho = 0;
    const int seqN = frame < 360 ? 120 : 324, seqK = frame < 360 ? frame / 120 : 3 + (frame - 360) / 324, seqF = frame < 360 ? frame % 120 : (frame - 360) % 324;   // (three skiing 2 s each, then two falls of 5.4 s)
    if (opt.autotest && at == AT::Ski && off("npcseq") && seqF == 0) seqWho = npcs.debugMoving(size_t(seqK * 3));
    if (dvec3 np; opt.autotest && at == AT::Ski && off("npcseq") && npcs.debugSkier(seqWho, np, npcH)) {
      // (debug: one skier after the other filmed from close by, a picture every fifth of a second: o_seq<k>_<n>.png)
      static dvec3 eye(0); static int who = -1;
      const int k = seqK;
      static const double back = std::getenv("SKI_LEGACY_SEQDIST") ? std::atof(std::getenv("SKI_LEGACY_SEQDIST")) / 4.4 : 1;   // (from further off, through a long lens)
      const dvec3 fw(std::sin(npcH), 0, std::cos(npcH)), want = np - fw * (3.6 * back) + dvec3(fw.z, 0, -fw.x) * ((k % 2 ? 2.6 : -2.6) * back) + dvec3(0, 1.7 * std::sqrt(back), 0);
      eye = who == k ? eye + (want - eye) * std::min(1.0, frameDt * 3) + dvec3(0) : want; who = k;
      if (k >= 3 && seqF == 18) npcs.debugKnock(seqWho, fw * 4.0 + dvec3(fw.z, 2.2, -fw.x) * (k % 2 ? 1.5 : -1.5));   // (the last two fall)
      eye.y = std::max(eye.y, world.height(eye.x, eye.z) + 0.8);
      cam.lookAt(eye, np + dvec3(0, 0.75, 0)); cam.fovY = float(std::max(3.0, 46 / back));
      terrain.update(cam.pos); scenery.update(cam.pos);
      if (seqF % (seqN == 120 ? 12 : 18) == 0 && k < 5 && !opt.png.empty() && pendingPng.empty()) { char nm[32]; std::snprintf(nm, sizeof nm, "seq%d_%02d", k, seqF / (seqN == 120 ? 12 : 18)); pendingPng = pngVariant(opt.png, nm); }
    }
    if (dvec3 bc, bl; off("bustest") && buses.debugCam(bc, bl)) {   // (debug: the camera on the bus test)
      cam.lookAt(bc, bl); cam.fovY = 55;
      terrain.update(cam.pos); scenery.update(cam.pos); resort.update(0, cam.pos);
    }
    if (opt.autotest && at == AT::Ski && off("breaktest")) {   // (debug: a pole / sign / lamp knocked and a guardrail broken, flying, lying, back: o_brk_*.png)
      static int bf = 0, ci = -1, ri = -1;
      static dvec3 tgt[2];
      bf++;
      if (bf == 1) {
        double bd = 1e30;
        for (size_t i = 0; i < scenery.colliders().size(); i++) {
          const Collider& c = scenery.colliders()[i];
          const double d = std::hypot(c.x - 4, c.z - 34);
          Resort::KnockedProp kp;
          if (c.brk > 0 && d < bd && d > 20) { const Resort::BreakParts* b = resort.breakParts(int(i)); const bool own = b && !b->parts.empty(); const int64_t h = own ? -1 : resort.knockProp(c.x, c.z, 1.2, 3.5, kp); if (h >= 0) resort.standProp(h); if (own || h >= 0) { bd = d; ci = int(i); } }
        }
        bd = 1e30;
        for (size_t i = 0; i < transport.rails.size(); i++) { const Guardrail& g = transport.rails[i]; const double d = std::hypot(g.ax - 4, g.az - 34); if (g.seg >= 0 && !g.tunnel && d < bd) { bd = d; ri = int(i); } }
        if (ci >= 0) { const Collider& c = scenery.colliders()[size_t(ci)]; tgt[0] = dvec3(c.x, world.meshHeight(c.x, c.z), c.z); }
        if (ri >= 0) { const Guardrail& g = transport.rails[size_t(ri)]; tgt[1] = dvec3((g.ax + g.bx) / 2, world.meshHeight((g.ax + g.bx) / 2, (g.az + g.bz) / 2), (g.az + g.bz) / 2); }
        SL_INFO("[breaktest] pole collider %d at (%.1f, %.1f) lamp %d brk %.1f; guardrail %d at (%.1f, %.1f)", ci, tgt[0].x, tgt[0].z, ci >= 0 ? int(scenery.colliders()[size_t(ci)].lamp) : 0, ci >= 0 ? scenery.colliders()[size_t(ci)].brk : 0.0, ri, tgt[1].x, tgt[1].z);
      }
      const int k = bf < 300 ? 0 : 1, f = bf % 300;
      const dvec3 T = tgt[k];
      cam.lookAt(T + dvec3(9, 4.5, 9), T + dvec3(-3, 0.5, -3)); cam.fovY = 60;
      terrain.update(cam.pos); scenery.update(cam.pos); resort.update(0, cam.pos);
      if (f == 60) {
        if (k == 0 && ci >= 0) { scenery.colliders()[size_t(ci)].downUntil = simTime + 90; breakFx.knockCollider(ci, -14, -14, simTime, &audio, cam.pos); }
        if (k == 1 && ri >= 0) { transport.rails[size_t(ri)].offUntil = simTime + 90; breakFx.breakRail(ri, -20, -20, simTime, nullptr, cam.pos); }
        SL_INFO("[breaktest] %s knocked: %d down, %d flying", k ? "guardrail" : "pole", breakFx.down(), breakFx.flying());
      }
      if (f == 240) { Camera far = cam; far.pos += dvec3(500, 0, 0); breakFx.update(0, simTime + 400, far); SL_INFO("[breaktest] respawned: %d down", breakFx.down()); }
      const char* nm = f == 50 ? "before" : f == 66 ? "fly" : f == 200 ? "down" : f == 260 ? "back" : nullptr;
      if (nm && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, ("brk_" + std::string(k ? "rail_" : "pole_") + nm).c_str()); SL_INFO("[breaktest] %s %s: %d down, %d flying", k ? "guardrail" : "pole", nm, breakFx.down(), breakFx.flying()); }
      if (bf >= 600) running = false;
    }
    if (opt.autotest && at == AT::Ski && off("treetest")) {
      // (debug: on skis past spruces at the Gratweg's edge, at different speeds: under 50 km/h the boughs bend and hold, above
      // it they break, a stem is a crash. The speed before and after, o_tree_<leg>_<0..7>.png: what the player sees, or from
      // the side (SKI_LEGACY_TREESIDE). SKI_LEGACY_TREELEGS: "kmh:where,…", where = boughs or trunk)
      struct Leg { double v; bool trunk; };
      static std::vector<Leg> legs; static std::vector<Tree> trees;
      static int tf = 0, leg = 0, warm = 0, shot = 0; static double after = 0; static bool said = false;
      if (legs.empty()) {
        const char* e = std::getenv("SKI_LEGACY_TREELEGS"); std::stringstream ss(e ? e : "30:boughs,45:boughs,60:boughs,95:boughs,70:trunk"); std::string q;
        while (std::getline(ss, q, ',')) legs.push_back({std::atof(q.c_str()) / 3.6, q.find("trunk") != std::string::npos});
        if (save.skis.empty()) save.skis = "rental";
        player.hasSkis = true; player.view = Player::View::Third; player.setSkisOn(true); player.teleport(-1059, -297, 0);
      }
      auto downhill = [&](const Tree& t) { const double e = 6, gx = world.height(t.x + e, t.z) - world.height(t.x - e, t.z), gz = world.height(t.x, t.z + e) - world.height(t.x, t.z - e); return -dvec2(gx, gz) / std::max(1e-6, std::hypot(gx, gz)); };
      auto line = [&](const Tree& t, bool trunk) { const dvec2 d = downhill(t); return dvec2(-d.y, d.x) * (trunk ? 0.0 : t.trunk + 0.35 + 0.45 * std::max(0.2, double(t.crown))); };   // (how far beside the stem)
      if (warm < 90) { warm++; player.release(0); }
      else if (trees.empty()) {
        std::vector<std::pair<double, Tree>> c;
        for (double x = -1150; x < -940; x += 1.5) for (double z = -390; z < -210; z += 1.5)
          if (const Tree* t = scenery.treeAt(x, z, 0.2, true); t && t->type != 4 && t->crown > 0.9 && std::none_of(c.begin(), c.end(), [&](const auto& q) { return std::fabs(q.second.x - t->x) < 0.1f; })) {
            const dvec2 d = downhill(*t); double open = 0;   // (nothing else on the way to it)
            for (double s = 6; s < 15; s += 0.8) for (double k : {0.0, 1.0}) { std::vector<Tree> n; const dvec2 p = dvec2(t->x, t->z) - d * s + line(*t, false) * k; scenery.boughsAt(p.x, p.y, 0.4, n); for (const Tree& q : n) if (std::fabs(q.x - t->x) > 0.1f) open += 1; }
            c.push_back({open * 40 + std::hypot(t->x + 1059, t->z + 297), *t});
          }
        std::sort(c.begin(), c.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
        for (const auto& q : c) trees.push_back(q.second);
        if (trees.size() < legs.size()) { SL_INFO("[treetest] %zu trees only FAILED", trees.size()); running = false; trees.clear(); warm = 1 << 30; }
      }
      if (!trees.empty() && running) {
        const Tree& T = trees[size_t(leg)]; const Leg& g = legs[size_t(leg)];
        const dvec2 dir = downhill(T), side = line(T, g.trunk);
        if (tf == 0) {
          const dvec2 s = dvec2(T.x, T.z) - dir * 14.0 + side;
          player.setSkisOn(true); player.teleport(s.x, s.y, std::atan2(dir.x, dir.y)); player.release(g.v); shot = 0; said = false; after = 0;
          SL_INFO("[treetest] leg %d: %.0f km/h into the %s of a %.1f m tree (type %d) at (%.1f, %.1f), stem %.2f, boughs reach %.1f m", leg, g.v * 3.6, g.trunk ? "stem" : "boughs", double(T.s), int(T.type), double(T.x), double(T.z), double(T.trunk), Scenery::boughReach(T));
        }
        const double along = glm::dot(dvec2(player.pos.x, player.pos.z) - dvec2(T.x, T.z), dir), v = std::hypot(player.vel.x, player.vel.z), reach = Scenery::boughReach(T);
        if (along < -reach - 0.5 && !said) { player.heading = std::atan2(dir.x, dir.y); player.release(g.v); }   // (held on its line until it touches the tree)
        if (!said && (along > reach + 0.5 || (tf > 20 && v < 0.6))) { said = true; SL_INFO("[treetest] leg %d: %.0f km/h before, %.0f km/h at %.1f m %s the stem, %s", leg, g.v * 3.6, v * 3.6, std::fabs(along), along < 0 ? "before" : "behind", player.mode == PlayerMode::Ski ? "on skis" : "down"); }
        after = said ? after + 1 : 0;
        const double at0[8] = {-reach - 0.6, -reach * 0.6, -reach * 0.25, reach * 0.15, reach * 0.6, reach + 0.6, reach + 3, reach + 6};
        if (shot < 8 && (along > at0[shot] || (after > 4 && int(after) % 6 == 5)) && !opt.png.empty() && pendingPng.empty()) {
          pendingPng = pngVariant(opt.png, ("tree_" + std::to_string(leg) + "_" + char('0' + shot++)).c_str());
          for (const TreeHurt& h : scenery.hurts()) if (std::fabs(h.tree.x - T.x) < 0.02f && std::fabs(h.tree.z - T.z) < 0.02f) SL_INFO("[treetest]   photo %d: along %.1f m, %.0f km/h, press %.2f, cut %.2f %.2f %.0f %.1f | %.2f %.2f %.0f %.1f, %d pieces, %d flying", shot - 1, along, v * 3.6, double(h.press), h.cut[0].x, h.cut[0].y, h.cut[0].z, h.cut[0].w, h.cut[1].x, h.cut[1].y, h.cut[1].z, h.cut[1].w, treeFx.pieces(), treeFx.flying());
        }
        if (std::getenv("SKI_LEGACY_TREESIDE")) { const dvec2 o = glm::normalize(dvec2(-dir.y, dir.x)); const dvec3 c(T.x, world.height(T.x, T.z), T.z); cam.lookAt(c + dvec3(o.x, 0, o.y) * (reach + 4.2) - dvec3(dir.x, 0, dir.y) * 2.2 + dvec3(0, 1.9, 0), glm::mix(c + dvec3(0, 1.1, 0), dvec3(player.pos) + dvec3(0, 1.0, 0), 0.6)); cam.fovY = 50; }
        if (tf % 5 == 0) SL_INFO("[treetest] %3d along %.1f m, aside %.2f m, %.1f km/h, %s", tf, along, (player.pos.x - T.x) * -dir.y + (player.pos.z - T.z) * dir.x, v * 3.6, player.mode == PlayerMode::Ski ? "ski" : "down");
        if (++tf > 130 || (shot == 8 && after > 40)) { tf = 0; if (++leg >= int(legs.size())) running = false; }
      }
    }
    auto railSeat = [&](RailTest& rt) {
        rt.seat = [&](const dvec3& p, double yaw) {
          if (drive.active()) { drive.stopNow(); dvec3 ex; if (drive.exit(ex)) standOff(ex, "Parked"); else if (drive.wreckOut(ex)) standOff(ex, "Wrecked"); }
          const char* car = std::getenv("SKI_LEGACY_RAILCAR");
          const int idx = drive.debugCar(car ? car : "car_vw_golf_gti");
          if (idx < 0) return false;
          Drive::Parked& e = drive.parked[size_t(idx)];
          drive.repair(idx);
          e.wrecked = e.wreckPose = false; e.svx = e.svz = e.sw = 0;
          e.x = p.x; e.y = p.y; e.z = p.z; e.yaw = yaw;
          if (!drive.enter(idx)) return false;
          rideKind = Ride::Car; player.setSkisOn(false);
          dvec3 sp, sf; drive.seat(sp, sf); player.sitOn(sp, sf); drive.setCockpit(false);
          return true;
        };
        rt.photo = [&](const std::string& nm) { if (!opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, nm.c_str()); };
        rt.clear = [&](const dvec3& p) { traffic.clearNear(p, 90, 30); };
    };
    if (!mpRailAsk.empty()) {   // (debug: mplive, two games in one world: the rail one of them runs into, seen by both)
      static RailTest rt;
      static bool runs = false;
      const auto c = mpRailAsk;
      if (!runs && c[0] != "raillog" && c.size() > 2) {
        rt.hits = {{std::atof(c[1].c_str()), std::atof(c[2].c_str()), false}}; rt.at = 0; rt.f = 0; rt.own = true;
        railSeat(rt);
        if (c[0] == "railsee") {
          const bool ok = rt.spot(transport, world, scenery, rt.hits[0]);
          const dvec3 p = rt.T - rt.out * 6.5 + rt.along * 3.0;
          if (ok) { player.setSkisOn(false); player.teleport(p.x, p.z, std::atan2(rt.T.x - p.x, rt.T.z - p.z)); }
          SL_INFO("[mplive] the rail at (%.1f, %.1f) found %d, seen from (%.1f, %.1f)", rt.T.x, rt.T.z, int(ok), p.x, p.z);
        } else runs = true;
      }
      if (c[0] == "raillog") for (size_t r = 0; r < transport.rails.size(); r++) {
        double b = 0; for (int j = 0; j <= 8; j++) b = std::max(b, std::fabs(drive.bend.at(int(r), j / 8.0)));
        if (b > 0.01 || transport.rails[r].offUntil > simTime) SL_INFO("[mplive] rail %zu at (%.1f, %.1f) bent %.3f m, torn %d", r, (transport.rails[r].ax + transport.rails[r].bx) / 2, (transport.rails[r].az + transport.rails[r].bz) / 2, b, int(transport.rails[r].offUntil > simTime));
      }
      if (!runs) mpRailAsk.clear();
      else if (!rt.frame(drive, transport, world, scenery, simTime)) { runs = false; mpRailAsk.clear(); SL_INFO("[mplive] the car has hit the rail"); }
    }
    if (opt.autotest && at == AT::Ski && off("railtest")) {   // (debug: a car into guard rails and walls at many angles and speeds: game/railtest.h)
      static RailTest rt;
      if (rt.hits.empty()) {
        rt.init();
        railSeat(rt);
        rt.cam = &cam;
      }
      const bool first = rt.f == 0;
      if (!rt.frame(drive, transport, world, scenery, simTime)) running = false;
      railPush = rt.pushing();
      if (first) { terrain.update(cam.pos); scenery.finish(cam.pos); resort.update(0, cam.pos); resort.finishStreaming(cam.pos); }
      terrain.update(cam.pos); scenery.update(cam.pos); resort.update(0, cam.pos);
    }
    if (opt.autotest && at == AT::Ski && off("brkdrive")) {
      // (debug: a car driven into a road sign by the village, a snow pole up a mountain road and a guardrail there at
      // 125 km/h: the car's own collisions knock them (drive.cpp, breakfx.cpp), o_brkdrive_<sign|pole|rail>_
      // <before|fly|down|back>.png; the approach picked flat and clear of everything else)
      static int bf = 0, kf = -1, tgtCol[3] = {-1, -1, -1};
      static dvec3 T[3], dir[3];
      static bool shot0 = false;
      const int k = bf / 520, f = bf % 520;
      bf++;
      const dvec3 P(4, world.meshHeight(4, 34), 34);
      auto railNear = [&](double x, double z, double r, int skip) {
        for (size_t i = 0; i < transport.rails.size(); i++) {
          const Guardrail& g = transport.rails[i];
          if (int(i) == skip || g.offUntil > simTime) continue;
          const double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = std::max(1e-9, ex * ex + ez * ez), t = std::clamp(((x - g.ax) * ex + (z - g.az) * ez) / l2, 0.0, 1.0);
          if (std::hypot(g.ax + ex * t - x, g.az + ez * t - z) < r) return true;
        }
        return false;
      };
      // the best way in to (x, z): flat, nothing solid or railed along it (`len` m, `skipRail`: the rail it ends on)
      auto approach = [&](double x, double z, double len, int skipRail, const dvec3* along, double& score) {
        dvec3 best(0);
        score = 1e30;
        for (int a = 0; a < 24; a++) {
          dvec3 d(std::sin(a * PI / 12), 0, std::cos(a * PI / 12));
          if (along) { const double c = std::fabs(glm::dot(d, *along)); if (c > 0.9 || c < 0.75) continue; }   // (into a rail at 25 - 40 deg)
          double worst = 0, h0 = world.meshHeight(x, z);
          bool ok = true;
          for (double s = 2.5; s <= len && ok; s += 2) {
            const double px = x - d.x * s, pz = z - d.z * s, h = world.meshHeight(px, pz);
            worst = std::max(worst, std::fabs(h - h0) / s);
            if ((skipRail < 0 || (s > 6 && s < 18)) && railNear(px, pz, 2.0, skipRail)) ok = false;   // (a rail: the far side of the road may have its own)
            if (const auto* near = scenery.collidersNear(px, pz))
              for (int ci : *near) {
                const Collider& c = scenery.colliders()[size_t(ci)];
                if (c.rail || (c.brk > 0 && std::hypot(c.x - x, c.z - z) < 0.5)) continue;
                const double sz = c.r >= 0 ? c.r : std::hypot(c.hw, c.hd);
                if (std::hypot(c.x - px, c.z - pz) < sz + 1.6) ok = false;
              }
          }
          if (ok && worst < score) { score = worst; best = d; }
        }
        return best;
      };
      if (bf == 1) {
        // the targets: a road sign (a post and two panels of its own) nearest the plaza; a snow pole (pole + tip) and a
        // guardrail section 1.2 km+ out and 150 m+ up
        std::vector<std::pair<double, int>> cand[3];
        for (size_t i = 0; i < scenery.colliders().size(); i++) {
          const Collider& c = scenery.colliders()[i];
          const Resort::BreakParts* b = resort.breakParts(int(i));
          if (c.brk <= 0 || !b || c.lamp) continue;
          const double d = std::hypot(c.x - P.x, c.z - P.z), g = world.meshHeight(c.x, c.z);
          if (b->parts.size() == 3 && c.top < 1e29 && c.top - g > 2.2 && d > 30) cand[0].push_back({d, int(i)});
          if (b->parts.size() == 2 && d > 1200 && g > P.y + 150 && railNear(c.x, c.z, 25, -1)) cand[1].push_back({d, int(i)});   // (a snow pole by a mountain road: a guardrail near)
        }
        for (size_t i = 0; i < transport.rails.size(); i++) {
          const Guardrail& g = transport.rails[i];
          const double mx = (g.ax + g.bx) / 2, mz = (g.az + g.bz) / 2, d = std::hypot(mx - P.x, mz - P.z);
          if (g.seg >= 0 && !g.tunnel && d > 1200 && world.meshHeight(mx, mz) > P.y + 150) cand[2].push_back({d, int(i)});
        }
        for (int q = 0; q < 3; q++) {
          std::sort(cand[q].begin(), cand[q].end());
          int tries = 0;
          for (const auto& [dist, i] : cand[q]) {
            if (++tries > 400) break;
            double sc;
            dvec3 a;
            if (q < 2) {
              const Collider& c = scenery.colliders()[size_t(i)];
              if (railNear(c.x, c.z, q == 0 ? 4 : 2.5, -1)) continue;
              a = approach(c.x, c.z, 24, -1, nullptr, sc);
              if (sc > 0.12) continue;
            } else {
              const Guardrail& g = transport.rails[size_t(i)];
              const dvec3 e = glm::normalize(dvec3(g.bx - g.ax, 0, g.bz - g.az));
              a = approach((g.ax + g.bx) / 2, (g.az + g.bz) / 2, 34, i, &e, sc);
              if (sc > 0.12) continue;
            }
            if (glm::length(a) < 0.5) continue;
            tgtCol[q] = i; dir[q] = a;
            break;
          }
        }
        for (int q = 0; q < 3; q++) {
          if (tgtCol[q] < 0) continue;
          double x, z;
          if (q < 2) { x = scenery.colliders()[size_t(tgtCol[q])].x; z = scenery.colliders()[size_t(tgtCol[q])].z; }
          else { const Guardrail& g = transport.rails[size_t(tgtCol[q])]; x = (g.ax + g.bx) / 2; z = (g.az + g.bz) / 2; }
          T[q] = dvec3(x, world.meshHeight(x, z), z);
        }
        SL_INFO("[brkdrive] sign collider %d at (%.1f, %.1f), pole %d at (%.1f, %.1f, y %.0f), guardrail %d at (%.1f, %.1f, y %.0f)", tgtCol[0], T[0].x, T[0].z,
                tgtCol[1], T[1].x, T[1].z, T[1].y, tgtCol[2], T[2].x, T[2].z, T[2].y);
      }
      static const char* NM[3] = {"sign", "pole", "rail"};
      const double V0 = k == 2 ? 125 / 3.6 : 45 / 3.6, RUN = k == 2 ? 34 : 20;
      if (k < 3 && tgtCol[k] >= 0) {
        const dvec3 d = dir[k], side = glm::normalize(glm::cross(d, dvec3(0, 1, 0)));
        if (f == 2) {
          if (drive.active()) { drive.stopNow(); dvec3 ex; if (drive.exit(ex)) standOff(ex, "Parked"); }
          int idx = drive.debugCar("car_vw_golf_gti");
          if (idx >= 0) {
            Drive::Parked& e = drive.parked[size_t(idx)];
            e.x = T[k].x - d.x * RUN; e.z = T[k].z - d.z * RUN; e.y = world.meshHeight(e.x, e.z) + 0.05; e.yaw = std::atan2(d.x, d.z);
            if (drive.enter(idx)) { rideKind = Ride::Car; player.setSkisOn(false); dvec3 sp, sf; drive.seat(sp, sf); player.sitOn(sp, sf); drive.setCockpit(false); }
          }
          kf = -1; shot0 = false;
          traffic.clearNear(T[k], 80, 30);   // (no traffic car crossing the run: one rammed spoils it; held off until the hit)
          SL_INFO("[brkdrive] %s: the car %.0f m out at %.0f km/h, heading (%.2f, %.2f)", NM[k], RUN, V0 * 3.6, d.x, d.z);
        }
        cam.lookAt(T[k] + side * 12.0 + dvec3(0, 5, 0) - d * 4.0, T[k] + d * 3.0 + dvec3(0, 0.8, 0)); cam.fovY = 60;
        if (f == 2) { terrain.update(cam.pos); scenery.finish(cam.pos); resort.update(0, cam.pos); resort.finishStreaming(cam.pos); }
        terrain.update(cam.pos); scenery.update(cam.pos); resort.update(0, cam.pos);
        const bool down = k < 2 ? scenery.colliders()[size_t(tgtCol[k])].downUntil > simTime : transport.rails[size_t(tgtCol[k])].offUntil > simTime;
        if (kf < 0 && down) { kf = f; SL_INFO("[brkdrive] %s knocked by the car at %.0f km/h: %d down, %d flying", NM[k], drive.speed() * 3.6, breakFx.down(), breakFx.flying()); }
        if (kf < 0 && f > 2 && f < 300 && drive.active()) {   // (the car held at its speed, aimed at the target, until it hits)
          dvec3 to(T[k].x - drive.pos().x, 0, T[k].z - drive.pos().z);
          to = glm::length(to) > 1.5 && glm::dot(to, d) > 0 ? glm::normalize(to) : d;
          drive.push(0, 0, to.x * V0, to.z * V0);
          traffic.clearNear(T[k], 80, 30);
        }
        if (kf >= 0 && f == kf + 40 && drive.active()) drive.stopNow();
        const char* nm = nullptr;
        if (!shot0 && kf < 0 && drive.active() && glm::length(dvec2(drive.pos().x - T[k].x, drive.pos().z - T[k].z)) < V0 * 0.2 + 3) { nm = "before"; shot0 = true; }
        if (kf >= 0 && f == kf + 10) nm = "fly";
        if (kf >= 0 && f == kf + 220) nm = "down";
        if (kf >= 0 && f == kf + 260) { Camera far = cam; far.pos += dvec3(500, 0, 0); breakFx.update(0, simTime + 400, far); SL_INFO("[brkdrive] %s respawned: %d down", NM[k], breakFx.down()); }
        if (kf >= 0 && f == kf + 280) nm = "back";
        if (f == 519 && kf < 0) SL_INFO("[brkdrive] %s: NOT knocked (car at (%.1f, %.1f), %.0f km/h)", NM[k], drive.pos().x, drive.pos().z, drive.speed() * 3.6);
        if (nm && !opt.png.empty() && pendingPng.empty()) { pendingPng = pngVariant(opt.png, ("brkdrive_" + std::string(NM[k]) + "_" + nm).c_str()); SL_INFO("[brkdrive] %s %s: %d down, %d flying", NM[k], nm, breakFx.down(), breakFx.flying()); }
      }
      if (bf >= 3 * 520) running = false;
    }
    if (opt.autotest && at == AT::Ski && off("platetest")) {   // (debug: a parked car's plates close up, front and rear, by day and at night: o_plate<n>.png)
      static int pf = 0;
      pf++;
      const char* want = std::getenv("SKI_LEGACY_CAR");
      if (want && std::string(want) == "all") {
        // (SKI_LEGACY_CAR=all: every car model in turn, its front and rear plate by day: o_plate_<model>_<f|r>.png)
        const size_t ci = size_t(pf / 140);
        if (ci < transport.cars.size()) {
          const std::string nm = transport.cars[ci].name;
          const int ia = drive.debugCar(nm);
          if (ia >= 0) {
            const Drive::Parked& e = drive.parked[size_t(ia)];
            const int k = (pf / 70) % 2;
            const double side = k ? -1 : 1, L2 = e.length / 2;
            const dvec3 f(std::sin(e.yaw), 0, std::cos(e.yaw)), rt(f.z, 0, -f.x);
            cam.lookAt(dvec3(e.x, e.y + 0.85, e.z) + f * (side * (L2 + 2.4)) + rt * 0.8, dvec3(e.x, e.y + 0.55, e.z) + f * (side * L2)); cam.fovY = 38;
            terrain.update(cam.pos); scenery.update(cam.pos); resort.update(0, cam.pos);
            if (pf % 70 == 60 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, ("plate_" + nm + (k ? "_r" : "_f")).c_str());
          }
        }
      }
      int idx = want && std::string(want) == "all" ? -1 : drive.debugCar(want ? want : "car_bmw_x3");
      if (idx >= 0) {
        const Drive::Parked& e = drive.parked[size_t(idx)];
        const int k = (pf / 70) % 4;   // front by day, rear by day, front at night, rear at night
        const double side = k % 2 ? -1 : 1, L2 = e.length / 2;
        const dvec3 f(std::sin(e.yaw), 0, std::cos(e.yaw)), rt(f.z, 0, -f.x);
        const dvec3 eye = dvec3(e.x, e.y + 0.85, e.z) + f * (side * (L2 + 2.4)) + rt * 0.8, look = dvec3(e.x, e.y + 0.55, e.z) + f * (side * L2);
        cam.lookAt(eye, look); cam.fovY = 38;
        if (k >= 2) hour = 21.5;
        terrain.update(cam.pos); scenery.update(cam.pos); resort.update(0, cam.pos);
        if (pf % 70 == 60 && pf < 290 && !opt.png.empty() && pendingPng.empty()) pendingPng = pngVariant(opt.png, ("plate" + std::to_string(k)).c_str());
      }
    }
    if (off("sidecam") && player.mode == PlayerMode::Sit && lifts.rideLine()) {   // (debug: look at the rider from the side)
      LiftLine* rl = lifts.rideLine();
      dvec3 sv(rl->sideV.x, 0, rl->sideV.y);
      cam.lookAt(player.renderPos + sv * 7.0 + dvec3(0, 0.5, 0), player.renderPos);
    }
    // (Phase 4) the 2D layer: HUD, menus / dialogs, the trail map (drawn after the 3D frame)
    ui.begin(renderer.width(), renderer.height());
    {
      const bool car = rideKind == Ride::Car;
      const dvec3 gp = car ? drive.pos() : player.pos;
      const double gy = car ? drive.yaw() : player.heading;
      const NavGuide::Mode gm = !started || rooms.inside() || shops.inside() ? NavGuide::Mode::Off : car ? NavGuide::Mode::Drive : rideKind == Ride::None && player.hasSkis ? NavGuide::Mode::Ski : NavGuide::Mode::Off;
      guide.update(plat->timeSeconds(), gm, dvec2(gp.x, gp.z), dvec2(std::sin(gy), std::cos(gy)), tmap.mark.on, dvec2(tmap.mark.x, tmap.mark.z));
    }
    if (started && !off("nohud") && !tmap.isOpen() && !tmap.travelOpen() && !(uiTest && uiT.step >= 10) && (!menus.isOpen() || menus.dialogOpen()) && !admin.hidesHud()) {   // (a card dialog: over the HUD, as the web's modal; the route picker: the HUD steps aside)
      HudFrame hf;
      // (main.js hud.frame: a vehicle shows its own speed; on foot and indoors there is none; it is hidden on
      // chairs and gondolas (seated, no vehicle); its label is the vehicle, else the skis ("(off)" when carried))
      hf.speed = rideKind == Ride::Car ? drive.speed() : rideKind == Ride::Bus ? buses.rideSpeed() : rideKind == Ride::Rail ? railway.ride().speed
               : rideKind == Ride::Express ? express.ride().speed : rideKind == Ride::Sled ? sleds.speed()
               : player.mode == PlayerMode::Walk || rooms.inside() ? 0.0 : player.speed();
      hf.speedo = (player.mode != PlayerMode::Sit && player.mode != PlayerMode::Walk && !rooms.inside()) || rideKind == Ride::Car || rideKind == Ride::Sled || rideKind == Ride::Bus || rideKind == Ride::Rail || rideKind == Ride::Express;
      hf.hour = hour;
      hf.fps = float(fps);
      hf.prompt = menus.isOpen() ? std::string() : prompt;
      hf.promptKey = prompts::K(input, Action::Interact);
      if (pisteKey && !menus.isOpen()) { hf.corner = "Back to the piste"; hf.cornerKey = prompts::K(input, Action::Unstuck); }
      hf.rideHint = rideKind == Ride::Car || rideKind == Ride::Sled ? std::string() : rideLine;
      if (rideKind == Ride::Car) {   // (the label's parts: the car, "D3" -> "3", the limit as its sign)
        const std::string l = drive.label();
        hf.skiName = l.substr(0, l.find(" - "));
        hf.gear = drive.gear() == 'D' && !drive.electric() ? std::to_string(drive.gearIndex() + 1) : std::string(1, drive.gear());
        hf.limit = transport.speedLimitAt(drive.pos().x, drive.pos().z);
        hf.damage = drive.damage(); hf.hurt = drive.hurt(); hf.sinceHit = drive.sinceHit();
      }
      else if (rideKind == Ride::Sled) hf.skiName = "Snowmobile";
      else if (rideKind == Ride::Rail) hf.skiName = "Wolkenspitzbahn";
      else if (rideKind == Ride::Express) hf.skiName = "Legacy Express";
      else if (rideKind == Ride::Bus) hf.skiName = "Ski bus";
      else if (const SkiDef* sk = player.hasSkis ? skiById(save.skis) : nullptr) hf.skiName = player.skisOn ? sk->name : sk->name + std::string(" (off)");
      // where you are (trailmap.js locationName, condensed): riding, the village, the nearest run, the backcountry
      if (rideKind == Ride::None && player.mode == PlayerMode::Sit && lifts.rideLine()) hf.location = lifts.rideLine()->name;
      else if (shops.inside()) hf.location = shops.name();
      else if (std::hypot(player.pos.x, player.pos.z + 20) < 260) hf.location = "Legacy Village";
      else {
        double bd = 45;
        for (const Piste& ps : pistes) for (size_t i = 0; i < ps.pts.size(); i += 2) { double d = glm::length(ps.pts[i] - dvec2(player.pos.x, player.pos.z)); if (d < bd) { bd = d; hf.location = ps.name; hf.runDiff = ps.diff; hf.runNumber = ps.number; } }
        if (hf.location.empty()) hf.location = guide.roadAt(dvec2(player.pos.x, player.pos.z));
        if (hf.location.empty()) hf.location = rideKind == Ride::Car || transport.laneDistance(player.pos.x, player.pos.z) < 6 ? "On the road" : "Backcountry";
      }
      if (save.skis.empty()) hf.objective = "Buy skis at the ski shop in Legacy Village";
      else if (save.day == 1 && save.stats.distance < 200) hf.objective = "Ride the gondola up, it's free";
      if (tmap.mark.on) {
        hf.waypoint = true;
        hf.wpLabel = tmap.mark.label;
        hf.wpDist = std::hypot(tmap.mark.x - player.pos.x, tmap.mark.z - player.pos.z);
        double camYaw = std::atan2(double(cam.forward().x), double(cam.forward().z));
        hf.wpAngle = wrapPi(std::atan2(tmap.mark.x - player.pos.x, tmap.mark.z - player.pos.z) - camYaw);
        hf.wpAngle = -hf.wpAngle;   // (screen: + = right)
        if (hf.wpDist < 25) tmap.mark.on = false;
        if (!heli.active() && (rideKind == Ride::Car || (rideKind == Ride::None && player.mode == PlayerMode::Ski))) hf.nav = guide.state();
        hf.driving = rideKind == Ride::Car;
        if (!hf.driving) for (const Piste& ps : pistes) if (ps.name == hf.nav.onto) { hf.ontoDiff = ps.diff; hf.ontoNumber = ps.number; }
      }
      hf.skiing = rideKind == Ride::None && player.mode == PlayerMode::Ski && !rooms.inside();
      hf.weather = weather.label();
      hf.forecast = weather.forecast();
      {
        std::string o5 = heli.objective();
        if (o5.empty()) o5 = ward.objective();
        { std::string wl; double wx = 0, wz = 0;   // (flying: the compass points at the drop zone)
          if (heli.waypoint(wl, wx, wz)) { hf.waypoint = true; hf.wpLabel = wl; hf.wpDist = std::hypot(wx - player.pos.x, wz - player.pos.z); hf.wpAngle = -wrapPi(std::atan2(wx - player.pos.x, wz - player.pos.z) - std::atan2(double(cam.forward().x), double(cam.forward().z))); } }
        if (heli.active()) hf.speedo = false;   // (its own panel: heli/hud.js)
        if (o5.empty()) o5 = races.objective();
        if (o5.empty()) o5 = oddJobs.objective();
        if (o5.empty()) o5 = chalets.objective();
        if (!o5.empty()) hf.objective = o5;
        if (ward.inBed()) { hf.speedo = false; hf.objective.clear(); if (ward.recovering()) hf.prompt.clear(); }   // (the recovery card says it all)
        if (rooms.room() == Interiors::Room::Hospital) hf.location = "Medical centre";
        else if (rooms.room() == Interiors::Room::Chalet) hf.location = chalets.location();
        else if (rooms.room() == Interiors::Room::Autohaus) { hf.location = "Autohaus"; hf.objective = "Look at a car or the salesman and press " + pc.K(Action::Interact); }
        else if (rooms.room() == Interiors::Room::Shop) { hf.location = "Ski Shop"; hf.objective = player.hasSkis ? "" : "Walk up to a pair of skis and press " + pc.K(Action::Interact); }
        if (rooms.inside()) hf.runDiff = -1;
        if (races.active()) { hf.waypoint = false; hf.inRace = true; const std::string cs = races.cineStage(); hf.cinema = !cs.empty() && cs != "podium-hold"; }
        hf.hideHint = menus.dialogOpen() || rooms.inside() || ward.inBed() || rideKind != Ride::None || player.mode == PlayerMode::Sit || shops.inside() || werk.within(player.pos.x, player.pos.z);   // (under a card dialog the controls card would show through its paper)
        hf.hidePrompt = menus.dialogOpen();
        hf.onlyFlash = menus.customOpen("shop") || menus.customOpen("carconfig") || menus.customOpen("talk");
      }
      hf.heading = std::atan2(double(cam.forward().x), -double(cam.forward().z));   // (north: -z, as the trail map)
      if (!menus.isOpen() && !tmap.isOpen() && !races.active()) chalets.label(ui, viewCam);   // (out in the world: under the panels)
      hud.draw(ui, hf, save, input, simTime);
      float u5 = std::clamp(std::min(float(renderer.height()) / 800.f, float(renderer.width()) / 1280.f), 0.55f, 2.2f) * float(save.setting("hudScale", 1));
      races.hud(ui, u5);
      popups.draw(ui, races.active(), simTime);
      oddJobs.hud(ui, u5);
      heli.hud(ui, u5);
      ward.hud(ui, u5);
      shopRoom.hud(ui);
      if (rooms.chaletExported() && !chalets.building() && !menus.isOpen() && !tmap.isOpen()) Interiors::crosshair(ui);
      chalets.hud(ui, u5);
      werk.hud(ui, u5);
      if (mp.active()) {
        mpv.inRace = races.active();
        mpv.raceLine.clear();
        if (!mp.raceQueued.empty()) {
          const Json* q = mp.raceQueue(mp.raceQueued);
          const double in = mp.raceQueueIn(mp.raceQueued);
          mpv.raceLine = "RACE QUEUE \xC2\xB7 " + (mp.raceName ? mp.raceName(mp.raceQueued) : mp.raceQueued) + " \xC2\xB7 " + std::to_string(q ? q->value("n", 1) : 1) + "/" + std::to_string(Multiplayer::RACE_HUMANS_MAX)
                       + (in >= 0 ? " \xC2\xB7 starts in " + std::to_string(int(std::ceil(in))) + " s" : std::string(" \xC2\xB7 waiting for a 2nd racer"));
        }
      }
      if (mp.active()) mpv.hud(ui, mp, cam, renderer.width(), renderer.height(), u5, save.setting("nameTags", 1) != 0, mp.interior(), "Y", "N");
    }
    menus.loading.clear();
    if (menus.isOpen() || tmap.isOpen() || tmap.travelOpen()) {   // (menu.js: a tick moving, a click choosing)
      if (nav.up || nav.down || nav.left || nav.right || nav.tabPrev || nav.tabNext) audio.play("tick");
      if (nav.confirm || nav.click || nav.cancel) audio.play("click");
    }
    // (the menus' animations run on the wall clock: simTime stops while paused, so the pause menu's buttons, which
    // fade / slide in over 0.25 s from the moment it opens, stayed invisible)
    menus.frame(nav, realDt, plat->timeSeconds());
    if (tmap.isOpen()) {
      int carIdx = -1;
      for (size_t i = 0; i < drive.parked.size(); i++) if (drive.parked[i].owned && !drive.parked[i].plate.empty() && (carIdx < 0 || drive.parked[i].driving)) carIdx = int(i);
      dvec3 carPos = carIdx >= 0 ? dvec3(drive.parked[size_t(carIdx)].x, 0, drive.parked[size_t(carIdx)].z) : dvec3(0);
      uiw::SoftStyle soft;   // (the map keeps its softer panels)
      tmap.frame(ui, nav, input, frameDt, rideKind == Ride::Car ? drive.pos() : player.pos, rideKind == Ride::Car ? drive.yaw() : player.heading, carIdx >= 0 ? &carPos : nullptr);
      if (!tmap.isOpen() && started && !opt.autotest) plat->setRelativeMouse(true);
      { std::string lay; for (int i = 0; i < 7; i++) lay += tmap.layer(i) ? '1' : '0'; if (lay != save.settingStr("mapLayers", "1111111")) save.set("mapLayers", lay); }
    }
    if (uiTest && uiT.step >= 10 && uiT.step - 10 < int(uiTestScreens().size())) uiTestDraw(ui, nav, input, uiTestScreens()[size_t(uiT.step - 10)], uiT.f * frameDt, plat->timeSeconds());
    if (tmap.travelOpen()) {   // (the route picker: ui/travel.js)
      // (autotest: the picker is driven like the menus: the highlighted stop is ridden to)
      if (opt.autotest && !atRealKeys && !off("uitest") && !heliRun) tmap.travelChoose();   // (the helicopter's debug runs pick on the chart themselves)
      else { uiw::SoftStyle soft; tmap.frameTravel(ui, nav, input, frameDt, player.pos, player.heading); }
      if (!tmap.travelOpen() && started && !opt.autotest) plat->setRelativeMouse(true);
    }
    // (main.js: getting into / out of your car, a bus, the Wolkenspitzbahn, the Legacy Express and another player's
    // car, walking into / out of a room, PLAY and back to the main menu all dip to dark: transition.fade)
    {
      static Ride prevRide = Ride::None;
      static bool prevInside = false, prevStarted = false;
      auto fades = [](Ride r) { return r == Ride::Car || r == Ride::Bus || r == Ride::Rail || r == Ride::Express || r == Ride::Passenger; };
      bool inside = rooms.inside() || shops.inside();
      const bool soft = softRide && inside == prevInside && started == prevStarted;
      softRide = false;
      if (ownEyes && !opt.autotest && !mptest) trans.fade();
      ownEyes = false;
      if (!soft && !opt.autotest && !mptest && ((rideKind != prevRide && (fades(rideKind) || fades(prevRide))) || inside != prevInside || started != prevStarted)) trans.fade();
      prevRide = rideKind; prevInside = inside; prevStarted = started;
    }
    // (transition.js: the scenes between two places, over everything; the old place stays on screen until covered)
    trans.draw(ui);
    renderer.holdFrame = trans.holdsFrame();
    if (dynDue && !renderer.holdFrame) { dynDue = false; renderer.setRenderScale(dynScaleOf()); }
    if (SnowTest::wanted() && at == AT::Ski && snowTest.holdNow && pendingPng.empty()) renderer.holdFrame = true;
    trans.update(realDt);
    auto ownHands = [&] {
      rig.aisle.on = 0;
      if (trainStep.on && seatView && (rideKind == Ride::Rail || rideKind == Ride::Express || rideKind == Ride::Bus)) { rig.aisle.on = trainStep.stepping(); rig.aisle.step = trainStep.stride(); }
      else if (rideKind == Ride::Express && express.walking() && seatView) {   // (up and about in the Express)
        dvec3 wf; double wh = 0, ws = 0; bool shown = false;
        if (express.walker(wf, wh, ws, shown) && !shown) { rig.aisle.on = smoothstep(0.1, 0.9, ws); rig.aisle.step = std::fmod(rig.aisle.step + (paused ? 0 : frameDt) * ws / 1.4, 1.0); }
      }
      rig.updateFpView(paused ? 0 : frameDt, cam, player, *dev, assets);
    };
    if (!rendered && opt.autotest) ownHands();   // (a photo test that draws every n-th frame: they swing on in between)
    if (rendered) {
    Lighting frameLight = light;
    {   // (railway.js lateUpdate: the cabins' own light, 0.3 by day, up to 1.2 at night and in a tunnel, eased)
      static float cabinDark = 0;
      cabinDark += ((camUnderground ? 1.f : 0.f) - cabinDark) * float(1 - std::exp(-frameDt * 3));
      vmodels.setCabinLight(0.3f + 0.9f * std::max(light.night, cabinDark));
    }
    {   // (tunnelview.js lateUpdate) in a road tunnel the daylight fades out, from 6 to 45 m in, eased; no snowfall past 0.3
      const double d = transport.loaded() ? transport.roadTunnelDepth(cam.pos.x, cam.pos.y, cam.pos.z) : 0;
      roadTunnelDark += ((d > 0 ? smoothstep(6.0, 45.0, d) : 0.0) - roadTunnelDark) * (1 - std::exp(-frameDt * 3));
      if (roadTunnelDark > 0.003 && !camUnderground) {
        const float k = float(1 - roadTunnelDark * 0.92), e = float(1 - roadTunnelDark * 0.85);
        frameLight.sunIntensity *= k; frameLight.sky *= k; frameLight.ground *= k; frameLight.ambientScale *= e;
      }
    }
    // (the tunnels' mouths: outside, the dark begins behind them; riding towards one, you see the day at the end of the tunnel:
    // the light, the ground and the woods outside stay as they are, and only what stands in the tunnel is dark)
    bool nearDay = false;
    {
      static std::vector<Renderer::Cave> caves;
      caves.clear();
      double d[2] = {camUnderground ? 170.0 : 700.0, camUnderground ? 170.0 : 700.0};
      for (const TunnelMouth& t : mouths) {
        if (camUnderground && t.express != (rideKind == Ride::Express)) continue;
        const double q = glm::length(t.p - cam.pos);
        const Renderer::Cave c{t.p, vec3(float(t.fx), float(t.rise), float(t.fz)), t.express ? 6.0f : 2.8f, t.low};
        if (camUnderground && (cam.pos.x - t.p.x) * t.fx + (cam.pos.z - t.p.z) * t.fz > 0) continue;   // (one that looks the other way)
        if (q < d[0]) { d[1] = d[0]; d[0] = q; caves.insert(caves.begin(), c); }
        else if (q < d[1]) { d[1] = q; caves.insert(caves.begin() + 1, c); }
        if (caves.size() > 2) caves.pop_back();
      }
      nearDay = camUnderground && !caves.empty();
      const bool seat = seatView && (rideKind == Ride::Rail || rideKind == Ride::Express);
      renderer.setCaves(caves, camUnderground, seat ? vec3(0.11f, 0.092f, 0.073f) : vec3(0.0012f, 0.0015f, 0.002f));
    }
    if (camUnderground && !nearDay) {   // railway.js lateUpdate: deep in a tunnel the sun and the sky fade out; the lamps and the cabin carry the light
      frameLight.zenith = frameLight.mid = frameLight.horizon = frameLight.glow = frameLight.fog = vec3(0.004f, 0.005f, 0.007f);
      frameLight.sunIntensity *= 0.03f; frameLight.sky *= 0.25f; frameLight.ground *= 0.25f;
      frameLight.ambientScale = 0.25f;
      if (seatView && (rideKind == Ride::Rail || rideKind == Ride::Express)) {   // (in the carriage: what its lamps throw back from ceiling, walls and seats)
        const vec3 warm = vec3(1.0f, 0.84f, 0.66f) * 0.11f;
        frameLight.zenith = warm * 1.3f; frameLight.mid = warm; frameLight.horizon = warm; frameLight.glow = warm * 0.5f; frameLight.ambientScale = 1;
      } else if (rideKind == Ride::Rail || rideKind == Ride::Express) {   // (from behind: what the row of lamps throws back from the concrete)
        const vec3 grey = vec3(1.0f, 0.93f, 0.84f) * 0.035f;
        frameLight.zenith = frameLight.mid = frameLight.horizon = grey; frameLight.ambientScale = 1;
      }
    }
    pt0 = perfMs();
    perf.add("skier rig, audio, HUD + menus built", pt0 - ptRig);
    frameLight.fogDensity += clouds.cloudInside * 0.012f;   // (main.js: riding through the overcast deck, a whiteout)
    // (the rooms' windows, liveportal.js: with a window in view the world is drawn first, from where your eyes would be
    // in the real house, into the picture the glass shows; then the room)
    const Camera roomCam = cam;
    vec4 viewRect(-1, -1, 1, 1);
    cam.aspect = float(renderer.width()) / float(std::max(1, renderer.height()));
    const bool viewOut = windows.live() && rooms.inside() && !renderer.holdFrame && !off("noportal") && !(winHold > winFrames / 2) && windows.wanted(renderer, cam, rooms.toWorld(0, 0, 0), viewRect);
    // (the ski shop's mirror: the room once more, from behind the glass, before the room itself)
    Camera mirrorCam;
    vec4 mirrorRect(-1, -1, 1, 1);
    const bool mirrorOn = rooms.inside() && !renderer.holdFrame && !off("nomirror") && shopRoom.mirrorView(renderer, cam, mirrorCam, mirrorRect);
    bool mirrorNow = false, mirrorDone = false;
    dev->resetFrameStats();
    {   // (Dec 31 2026) what shines this frame besides the lamps of the place: the buses, your helmet
      busLit.clear();
      if (transport.loaded()) buses.lamps(paused ? 0 : frameDt, cam.pos, light.night > 0.15f || light.snow > 0.55f, busLit);
      const bool cabin = player.mode == PlayerMode::Sit && lifts.rideLine() && lifts.rideLine()->gondola;
      const bool out = started && !summit && !rooms.inside() && !shops.inside() && !camUnderground && !ward.lying() && rideKind == Ride::None && !heli.active() && !heli.riding() && !cabin;
      const double dark = out ? smoothstep(0.46, 0.70, std::max(double(light.night), roadTunnelDark)) : 0;
      lampK += ((lampOff ? 0 : dark) - lampK) * (opt.autotest ? 1 : 1 - std::exp(-realDt * 7));
      lampOwn = HeadLamp::Shine();
      lampOwn.own = true; lampOwn.k = float(lampK); lampOwn.worn = dark > 0.01; lampOwn.v = player.speed();
      { const double far = glm::length(cam.pos - dvec3(rig.rig.eyeStable)); lampOwn.eyes = far < 0.55 || (player.firstPerson() && far < 1.8); }   // (on skis your view sits a step behind the head)
      three::V3 at, f, up;
      if (lampOwn.eyes) { lampOwn.dir = cam.forward(); lampOwn.at = cam.pos + dvec3(lampOwn.dir) * 0.06 + dvec3(0, 0.10, 0); }
      else if (rig.rig.headLamp(at, f, up)) { lampOwn.at = dvec3(at); lampOwn.dir = vec3(f); lampOwn.up = vec3(up); }
      else lampOwn.k = 0;
    }
    if (windows.misty) windows.gain = 1.f / std::max(1e-3f, frameLight.exposure);   // (the misty glass: as bright in every room)
    for (int pass = viewOut ? 0 : 1; pass < 2; pass++) {
    if (pass == 0) windows.drawnFor(cam);
    if (pass == 1 && mirrorOn && !mirrorDone) { mirrorNow = true; renderer.beginMirror(mirrorRect, q.name == "switch" ? 0.8f : 1.f); cam = mirrorCam; }
    if (pass == 1 && windows.live() && rooms.inside()) windows.bindView(renderer, cam);
    if (pass == 0) { renderer.setPortalRect(viewRect); cam = viewCam; windows.gain = outLight.exposure / std::max(1e-3f, frameLight.exposure); windows.beginOutdoors(renderer); }
    pace.look(*dev, wall());
    renderer.beginFrame(cam, pass == 0 ? outLight : frameLight, pass == 0 ? cam.pos : summit ? summitAt : player.renderPos);
    if ((rideKind == Ride::Rail || rideKind == Ride::Express) && seatView) {
      // (train.js: the cabin lit by its own strips, every surface in its own colour x (1, 0.86, 0.68) x 0.55 x uCabin:
      // here four warm lamps along the ceiling of the car you sit in, faint by day, carrying the light in a tunnel)
      const TrainRide tr = rideKind == Ride::Rail ? railway.ride() : express.ride();
      for (double z : {-6.2, -2.1, 2.1, 6.2}) {
        PointLight l;
        l.pos = dvec3(tr.car * glm::dvec4(0, 3.05, z, 1)); l.color = vec3(1.0f, 0.86f, 0.68f) * (CABIN_LAMP * std::max(0.04f, vmodels.cabinLight() - 0.27f)); l.range = 6.5f; l.first = 1e5f;
        renderer.addLight(l);
      }
    }
    if (rideKind == Ride::Bus && seatView) {   // (the ski bus's two strips along the ceiling)
      const TrainRide tr = buses.walkRide();
      for (double z : {-3.0, 0.2, 2.9}) {
        PointLight l;
        l.pos = dvec3(tr.car * glm::dvec4(0, 2.62, z, 1)); l.color = vec3(1.0f, 0.90f, 0.76f) * (CABIN_LAMP * 0.8f * std::max(0.05f, vmodels.cabinLight() - 0.27f)); l.range = 5.0f; l.first = 1e5f;
        renderer.addLight(l);
      }
    }
    if (!rooms.inside()) { shops.lights(renderer, cam.pos); werk.lights(renderer, cam.pos, light.night); }
    renderer.setDry();   // (no snow falls inside what you sit in)
    if (pass == 1 && !rooms.inside()) {
      if (glm::dmat4 dm; true) { vec3 lo, hi; bool in; if (shops.dry(dm, lo, hi) || werk.dry(cam.pos, dm, lo, hi, in)) renderer.setDry(dm, lo, hi); }
      if (rideKind == Ride::Bus && seatView && !trainStep.outside()) renderer.setDry(buses.walkRide().car, vec3(-1.21f, 0.2f, -4.62f), vec3(1.21f, 3.1f, 4.50f));
      else if ((rideKind == Ride::Rail || rideKind == Ride::Express) && seatView && !trainStep.outside()) renderer.setDry((rideKind == Ride::Rail ? railway.ride() : express.ride()).car, vec3(-1.36f, 0.6f, -8.6f), vec3(1.36f, 3.8f, 8.6f));
      else if (rideKind == Ride::Car && drive.cockpit()) { const CarTemplate T = drive.carTemplate(); renderer.setDry(drive.carMatrix(), vec3(-0.80f, 0.3f, -1.7f), vec3(0.80f, float(T.sizeY), float(T.steering ? T.steerC.z + 0.75 : 1.1))); }
      else if (heli.inside()) renderer.setDry(HeliCockpit::frameAt(heli.flight), vec3(-0.83f, 0.f, -1.95f), vec3(0.83f, 1.42f, 1.26f));
      else if (const LiftLine* gl = player.mode == PlayerMode::Sit && rideKind == Ride::None ? lifts.rideLine() : nullptr; gl && gl->gondola && lifts.rideIdx() < gl->pos.size()) {
        const size_t gi = lifts.rideIdx();
        const glm::dmat4 G = glm::rotate(glm::rotate(glm::translate(glm::dmat4(1), gl->pos[gi]), std::atan2(double(gl->fwd[gi].x), double(gl->fwd[gi].y)), dvec3(0, 1, 0)), double(gl->swayOf(gi)), dvec3(0, 0, 1));
        renderer.setDry(G, vec3(-1.06f, -2.95f, -1.37f), vec3(1.06f, -1.12f, 1.37f));
      }
      if (glm::dmat4 dm; true) { vec3 lo, hi; bool in = false; if (werk.dry(cam.pos, dm, lo, hi, in) && in) renderer.setDry(dm, lo, hi); }   // (in the garage, in your car too)
    }
    // (a road tunnel's ceiling lamps light the tube: warm pools every 20 m. Jan 2 2027: after dark from its mouth on, and as
    // bright as such a tunnel is: the walls were black under burning lamps. Seen from outside they shine down only, not
    // through the vault onto the snow over it)
    const double tubeNight = smoothstep(0.25, 0.7, double(light.night));
    if (const double on = std::max(roadTunnelDark, tubeNight); on > 0.05 && !camUnderground && transport.loaded()) {
      static std::vector<dvec3> lamps;
      static const float tubeK = std::getenv("SKI_LEGACY_TUBE") ? float(std::atof(std::getenv("SKI_LEGACY_TUBE"))) : 2.5f;
      const bool in = transport.roadTunnelDepth(cam.pos.x, cam.pos.y, cam.pos.z) > 0;
      transport.roadTunnelLamps(cam.pos, 20, 6, lamps);
      static const bool tubeLog = std::getenv("SKI_LEGACY_TUBELOG") != nullptr;
      if (tubeLog) SL_INFO("[tube] %zu lamps, on %.2f, night %.2f, in %d, first %.1f %.1f %.1f, camera %.1f %.1f %.1f", lamps.size(), on, double(light.night), int(in), lamps.empty() ? 0 : lamps[0].x, lamps.empty() ? 0 : lamps[0].y, lamps.empty() ? 0 : lamps[0].z, cam.pos.x, cam.pos.y, cam.pos.z);
      for (const dvec3& q : lamps) {
        PointLight l; l.pos = q; l.color = vec3(1.0f, 0.86f, 0.62f) * 30.f * float(on) * (1 + (tubeK - 1) * float(tubeNight)); l.range = 26.f;
        if (!in) { l.cosOuter = -0.10f; l.cosInner = 0.25f; }
        renderer.addLight(l);
      }
    }
    if (camUnderground && rideKind == Ride::Rail) railway.tunnelLights(renderer, seatView);
    else if (camUnderground && rideKind == Ride::Express) express.tunnelLights(renderer, seatView);
    bool indoor = rooms.inside() && pass == 1;
    if (const float dk = clamp((vmodels.cabinLight() - 0.3f) / 0.9f, 0.f, 1.f); dk > 0.05f && !indoor) {   // (the trains' headlights, tail lamps and lit windows)
      railway.lamps(renderer, cam.pos, dk, seatView && rideKind == Ride::Rail);
      express.lamps(renderer, cam.pos, dk, seatView && rideKind == Ride::Express);
    }
    if (drawTerrain && (!camUnderground || nearDay) && !indoor) terrain.submit(renderer, 512, pass == 0);   // (a window's view: the coarse grid)
    if (!indoor) scenery.submit(renderer, drawTrees && (!camUnderground || nearDay), drawVillage && !haveResort, pass == 0);
    if (drawVillage && !indoor) resort.submit(renderer, true, true, pass == 0);
    if (!driftsLaid) {
      driftsLaid = true;
      std::vector<dvec3> doors;   // (x, z, how far round it stays clear)
      auto door = [&](double x, double z, double r) { if (std::isfinite(x) && std::isfinite(z)) doors.push_back({x, z, r}); };
      for (const VillageBuilding& b : world.village().buildings()) {
        const bool wide = b.id.find("garages") != std::string::npos || b.id.find("bus_") != std::string::npos || b.id.find("lift_hall") != std::string::npos || b.kind == "shop";
        const double half = wide ? b.w * 0.45 : 1.6;
        for (double t = -half; t <= half + 1e-9; t += 1.6) door(b.x + std::sin(b.yaw) * b.d * 0.44 + std::cos(b.yaw) * t, b.z + std::cos(b.yaw) * b.d * 0.44 - std::sin(b.yaw) * t, 1.9);
        // (and the path from the door to the street shovelled free)
        for (double o = b.d * 0.5 + 1; o <= b.d * 0.5 + 9; o += 1.6) door(b.x + std::sin(b.yaw) * o, b.z + std::cos(b.yaw) * o, 1.3);
      }
      if (playData.hospital.ok) for (double t = -6; t <= 6; t += 2) door(playData.hospital.ex + playData.hospital.dirz * t, playData.hospital.ez - playData.hospital.dirx * t, 3);
      for (double t = -8; t <= 8; t += 2) door(playData.shop.doorX + playData.shop.frontZ * t, playData.shop.doorZ - playData.shop.frontX * t, 2.4);   // (the ski shop's whole front)
      for (const ChaletHouse& h : playData.chalets) door(h.doorX, h.doorZ, 2.4);
      dvec3 dp; dvec2 dout;
      if (showroom.doorSpot(dp, dout)) for (double t = -10; t <= 10; t += 2) door(dp.x + dout.y * t, dp.z - dout.x * t, 3);
      // (a road's free end near the village: it stops square there, not round; the paving goes up to it)
      std::vector<VillagePaving::Stop> stops;
      if (transport.loaded())
        for (const Road& r : transport.roads) for (int e = 0; e < 2 && r.X.size() > 1; e++) {
          const size_t i = e ? r.X.size() - 1 : 0, j = e ? i - 1 : 1;
          const dvec2 p(r.X[i], r.Z[i]), u = glm::normalize(p - dvec2(r.X[j], r.Z[j])), q = p + u * 2.0;
          if (glm::length(p) < 300 && transport.laneDistance(q.x, q.y) > 1.9) stops.push_back({p, u});
        }
      std::vector<VillagePaving::Spot> spots;   // (the ski shop is no house of the village's own list)
      if (playData.shop.hasDoor) spots.push_back({{playData.shop.doorX, playData.shop.doorZ}, {playData.shop.frontX, playData.shop.frontZ}, 3.4});
      paving.plan(world.village(), [&transport](double x, double z) {
        return !transport.loaded() || transport.overTunnel(x, z) ? 1e9 : transport.asphaltGap(x, z);
      }, std::move(stops), spots);
      // (the village's own road lies higher over the ground than the exported ones, which roadSurface goes by: 20 cm, twice that
      // over a hollow. Held to 12 once, and a stretch of it stuck out of the garage's forecourt and the cobbles)
      auto roadTop = [&](double x, double z) {
        const double m = world.meshHeight(x, z), t = transport.loaded() ? transport.roadSurface(world, x, z, m, m) : std::nan(""), v = world.village().roadTop(x, z);
        return std::isnan(v) || std::isnan(t) ? t : std::max(t, std::min(v, t + 0.45));
      };
      if (transport.loaded()) paving.rounding = [&transport](double x, double z) { return std::max(0.0, transport.laneDistance(x, z) - Transport::ROAD_HALF - transport.asphaltGap(x, z)); };
      paving.build(*dev, *plat, paths, world, roadTop);
      // (not at the great viaducts' feet: under the Express every height asks the line's own deck first, which took minutes)
      std::vector<Collider> walls;
      for (const Collider& c : scenery.colliders()) if (!viaducts.keepsFree(c.x, c.z)) walls.push_back(c);
      drifts.build(*dev, walls, [&](double x, double z) { return world.groundHeight(x, z); }, [&](double x, double z) {
        for (const dvec3& q : doors) if (std::hypot(x - q.x, z - q.y) < q.z) return true;
        if (paving.depth(x, z) > -0.35) return true;   // (the streets are kept clear)
        return transport.loaded() && (transport.laneDistance(x, z) < Transport::ROAD_HALF + 1.2 || transport.onTarmac(x, z));
      }, [&](double x, double z) { return shops.within(x, z, 0.03); });
      SL_INFO("snow drifts along %zu walls", drifts.walls());
      std::vector<PloughBanks::Line> lines;
      // (the village's follow the edge of its paving, round every corner of it)
      // (and end where a road's own bank begins: one ran on over the asphalt in the bend by the bus station)
      auto atRoad = [&](double x, double z) { return transport.loaded() && transport.asphaltGap(x, z) < 2.0; };
      for (std::vector<dvec2>& l : paving.outline(0.42)) lines.push_back({std::move(l), 0.02, 0.16, 0.60, -1, atRoad});
      if (transport.loaded())
        for (const Road& r : transport.roads) {
          PloughBanks::Line l; l.half = Transport::ROAD_HALF + 0.75; l.low = 0.42; l.high = 1.15;
          l.gap = [&](double x, double z) { return transport.asphaltGap(x, z); }; l.road = Transport::ROAD_HALF;
          for (size_t i = 0; i < r.X.size(); i++) l.pts.push_back(dvec2(r.X[i], r.Z[i]));
          lines.push_back(std::move(l));
        }
      const std::vector<Collider>& cols = scenery.colliders();
      std::unordered_map<int64_t, std::vector<size_t>> near;   // (the things standing there, by 16 m cells)
      auto k16 = [](double x, double z) { return (int64_t(std::floor(x / 16)) << 32) ^ (int64_t(std::floor(z / 16)) & 0xffffffff); };
      for (size_t i = 0; i < cols.size(); i++) {
        const Collider& c = cols[i];
        const double e = c.r >= 0 ? c.r : std::hypot(c.hw, c.hd);
        if (e > 60) continue;
        for (double x = std::floor((c.x - e) / 16) * 16; x <= c.x + e; x += 16) for (double z = std::floor((c.z - e) / 16) * 16; z <= c.z + e; z += 16) near[k16(x, z)].push_back(i);
      }
      size_t whyNot[9] = {};
      double lk[3] = {0, 0, -1};   // (debug SKI_LEGACY_BANKS=x,z,r: why there are none round a place)
      size_t lw[9] = {};
      dvec2 lq(0);
      if (const char* e = std::getenv("SKI_LEGACY_BANKS")) std::sscanf(e, "%lf,%lf,%lf", lk, lk + 1, lk + 2);
      auto count = [&](int k) { whyNot[k]++; if (std::hypot(lq.x - lk[0], lq.y - lk[1]) < lk[2]) lw[k]++; };
      auto no = [&](int k) { count(k); return true; };
      // the rims of snow over the asphalt's edges: the roads', the forecourts' sides, the Autohaus car park's
      PloughBanks::Rims rims;
      for (const PloughBanks::Line& l : lines) if (l.half > 3) { rims.lines.push_back(l); rims.lines.back().half = Transport::ROAD_HALF; }
      auto plate = [&](const dvec2& a, const dvec2& b, const dvec2& in) {   // (one side of a paved place, `in` pointing into it)
        const dvec2 t = b - a;
        const bool left = t.x * in.y - t.y * in.x > 0;                        // (the walk along it has the place on the left of the drawn side)
        rims.lines.push_back({{a, (a + b) * 0.5, b}, 0.0, 0, 0, left ? -1 : 1});
      };
      const Village& vil = world.village();
      for (const auto& y : vil.yards()) if (!y.m->plot) for (double s : {-1.0, 1.0})
        plate(y.m->to + y.side * (s * (y.hw - 0.3)) + y.dir * (y.hall - 0.5), y.m->to + y.side * (s * (y.hw - 0.3)) + y.dir * (y.z1 - 0.3), y.side * -s);
      const Lot* park = nullptr;
      if (transport.loaded() && vil.loaded() && vil.data()->contains("rentalPark")) {
        const nlohmann::json& P = (*vil.data())["rentalPark"];
        for (const Lot& L : transport.lots) if (std::hypot(L.x - P["x"].get<double>(), L.z - P["z"].get<double>()) < 1) park = &L;
      }
      if (park) {
        const dvec2 o(park->x, park->z), u(park->ux, park->uz), v(park->vx, park->vz);
        const double hu = park->hw - 0.15, hv = park->hd - 0.15;
        for (double s : {-1.0, 1.0}) { plate(o + v * (s * hv) - u * hu, o + v * (s * hv) + u * hu, v * -s); plate(o + u * (s * hu) - v * hv, o + u * (s * hu) + v * hv, u * -s); }
      }
      auto onYard = [&](double x, double z, double pad) {
        for (const auto& y : vil.yards()) {
          const dvec2 d = dvec2(x, z) - y.m->to;
          if (!y.m->plot && std::fabs(glm::dot(d, y.side)) < y.hw - 0.6 + pad && glm::dot(d, y.dir) > y.z0 && glm::dot(d, y.dir) < y.z1 + 1.5) return true;
        }
        return false;
      };
      rims.top = [&](double x, double z) {
        const double m = world.meshHeight(x, z);
        if (onYard(x, z, 0.6)) { const double y = vil.yardFloor(x, z, m); if (y > m + 0.01) return y; }
        if (park) { const dvec2 d(x - park->x, z - park->z); if (std::fabs(d.x * park->ux + d.y * park->uz) < park->hw && std::fabs(d.x * park->vx + d.y * park->vz) < park->hd) return m + 0.055; }
        return roadTop(x, z);
      };
      rims.bare = [&](double x, double z) {
        if (park) {   // (the car park's own mouth)
          const double du = (x - park->x) * park->ux + (z - park->z) * park->uz, dv = (x - park->x) * park->vx + (z - park->z) * park->vz;
          if (du > park->hw - 1 && du < park->hw + 5 && std::fabs(dv) < 5.6) return true;
        }
        if (paving.depth(x, z) > -0.45 || onYard(x, z, 0)) return true;
        if (!transport.loaded()) return true;
        if (transport.asphaltGap(x, z) < 0.35) return true;   // (another road's: a junction)
        bool atJ = false;
        for (const dvec2& j : transport.junctions) atJ |= std::fabs(j.x - x) < 10 && std::fabs(j.y - z) < 10;
        if (atJ && transport.inMouth(x, z, Transport::ROAD_HALF + 3.0)) return true;
        const bool byYard = onYard(x, z, 1.4);   // (these halls' lots take in their forecourts' sides)
        for (const Lot& L : transport.lots) {
          if ((byYard && L.building) || &L == park) continue;
          const double du = (x - L.x) * L.ux + (z - L.z) * L.uz, dv = (x - L.x) * L.vx + (z - L.z) * L.vz;
          if ((std::fabs(du) < L.hw + 0.3 && std::fabs(dv) < L.hd + 0.3) || std::hypot(x - L.ex, z - L.ez) < 6.5) return true;
        }
        for (const dvec3& lb : transport.laybys) {
          const double fx = std::sin(lb.z), fz = std::cos(lb.z), dx = x - lb.x, dz = z - lb.y;
          if (std::fabs(dx * fx + dz * fz) < 10 && std::fabs(dx * fz - dz * fx) < 3) return true;
        }
        double d = 0, y = 0;   // (a bridge, a tunnel, a cutting: the road is not on the ground there)
        if (std::hypot(x - lk[0], z - lk[1]) < lk[2]) SL_INFO("rim at (%.2f, %.2f): lane %.2f, paving %.2f, asphalt %.3f over the ground", x, z, transport.laneDistance(x, z), paving.depth(x, z), roadTop(x, z) - world.meshHeight(x, z));
        return transport.overTunnel(x, z) || (world.roadLevel && world.roadLevel(x, z, d, y) && std::fabs(y - world.meshHeight(x, z)) > 0.6);
      };
      banks.build(*dev, lines, [&](double x, double z) { return world.meshHeight(x, z); }, [&](double x, double z) {
        lq = dvec2(x, z);
        for (const dvec3& q : doors) if (std::hypot(x - q.x, z - q.y) < q.z + 0.6) return no(0);
        if (transport.loaded()) {
          if (transport.asphaltGap(x, z) < 0.6) return no(1);
          // (car parks and lay-bys; at a junction only the mouth of the side road: across from it the bank runs on)
          bool atJ = false;
          for (const dvec2& j : transport.junctions) atJ |= std::fabs(j.x - x) < 10 && std::fabs(j.y - z) < 10;
          if (atJ ? transport.inMouth(x, z, Transport::ROAD_HALF + 4.5) : transport.onTarmac(x, z)) return no(2);
          // (a bridge or a tunnel: the road is not on the ground there)
          double d = 0, y = 0;
          if (world.roadLevel && world.roadLevel(x, z, d, y) && (y - world.meshHeight(x, z) > 1.1 || transport.overTunnel(x, z))) return no(3);
        }
        if (paving.depth(x, z) > -0.25 || paving.trodden(x, z)) return no(4);
        const CorridorHit h = world.corridorAt(x, z);
        if (h.any && h.kind == CorridorKind::Piste && h.d < 2) return no(5);   // (a run crosses here)
        auto it = near.find(k16(x, z));
        if (it != near.end()) for (size_t i : it->second) {
          const Collider& c = cols[i];
          const double dx = x - c.x, dz = z - c.z;
          if (c.r >= 0) { if (std::hypot(dx, dz) < c.r + 0.25) return no(6); continue; }
          const double cs = std::cos(c.rot), sn = std::sin(c.rot);
          if (std::fabs(dx * cs + dz * sn) < c.hw + 0.25 && std::fabs(-dx * sn + dz * cs) < c.hd + 0.25) return no(7);
        }
        count(8);
        if (std::hypot(x - lk[0], z - lk[1]) < lk[2]) SL_INFO("bank at (%.2f, %.2f): lane %.2f, paving %.2f, asphalt %.3f over the ground", x, z, transport.loaded() ? transport.laneDistance(x, z) : -1.0, paving.depth(x, z), roadTop(x, z) - world.meshHeight(x, z));
        return false;
      }, [&](double x, double z) { return smoothstep(0.1, 1.5, -paving.depth(x, z)); }, rims);
      world.bankOver = [&banks, &drifts, &paving](double x, double z) { return std::max(paving.over(x, z), std::max(banks.over(x, z), drifts.over(x, z))); };   // (you stand on the banks and drifts, not in them)
      if (lk[2] > 0) SL_INFO("banks round (%.0f, %.0f): door %zu, lane %zu, tarmac %zu, bridge %zu, street %zu, run %zu, thing %zu, wall %zu; kept %zu", lk[0], lk[1], lw[0], lw[1], lw[2], lw[3], lw[4], lw[5], lw[6], lw[7], lw[8]);
      SL_INFO("ploughed banks along %.1f km (points left out: door %zu, lane %zu, tarmac %zu, bridge / tunnel %zu, street %zu, run %zu, thing %zu, wall %zu; kept %zu)", banks.metres() / 1000,
              whyNot[0], whyNot[1], whyNot[2], whyNot[3], whyNot[4], whyNot[5], whyNot[6], whyNot[7], whyNot[8]);
    }
    if (static bool stood = false; opt.autotest && !stood && off("standcheck")) {
      stood = true;
      std::vector<ReachSpot> spots;
      for (const VillageDoor& d : world.village().hotels()) spots.push_back({"hotel " + d.name, d.out.x, d.out.y, 1.6});
      for (const LiftLine& l : lifts.lines()) {
        spots.push_back({l.name + " bottom", l.bottom.x, l.bottom.z, l.gondola ? 18.0 : 5.0});   // (a gondola is boarded from up to 20 m, outside its house)
        spots.push_back({l.name + " top", l.exitUp.x, l.exitUp.z, 1.5});
        if (l.hasMid) spots.push_back({l.name + " middle", l.mid.x, l.mid.z, 8});
      }
      for (const StopInfo& s : transport.stops) spots.push_back({"stop " + s.name, s.x, s.z, 3});
      for (const ChaletHouse& h : playData.chalets) spots.push_back({"chalet " + h.name, h.doorX, h.doorZ, 2.2});
      for (const auto& h : playData.hutDoors) spots.push_back({"hut", h[0], h[1], h[2]});
      spots.push_back({"ski shop", playData.shop.doorX, playData.shop.doorZ, 2.2});
      if (playData.hospital.ok) spots.push_back({"hospital", playData.hospital.ex, playData.hospital.ez, 2.6});
      dvec3 dp; dvec2 dOut;
      if (showroom.doorSpot(dp, dOut)) spots.push_back({"autohaus", dp.x, dp.z, 2.6});
      runStandCheck(world, terrain, resort, scenery, transport, solids, player, spots); std::fflush(nullptr); std::_Exit(0);
    }
    if (drawVillage && !indoor) { paving.submit(renderer, viewCam.pos); drifts.submit(renderer, viewCam.pos); banks.submit(renderer, viewCam.pos); }
    vmodels.setBusGlassInside(rideKind == Ride::Bus && seatView && !trainStep.outside());   // (bus.js busGlass: you see out from inside)
    breakFx.update(paused ? 0 : frameDt, simTime, cam);
    for (const Player::TreeHit& h : player.treeHits) treeFx.hit(h.tree, h.at, h.v, h.trunk, h.bend, simTime, trails, &audio);
    if (!player.treeHits.empty() && player.rattle() > 0.2) {   // (you feel it: the view jolts, the controller buzzes)
      static double buzzed = -9;
      shakeAmt = std::max(shakeAmt, 0.25 + 0.65 * player.rattle());
      if (simTime - buzzed > 0.12 || simTime < buzzed) { buzzed = simTime; input.rumble(*plat, float(0.75 * player.rattle()), float(0.9 * player.rattle()), 160); }
    }
    player.treeHits.clear();
    for (const TreeBump& h : drive.treeHits) treeFx.hit(h.tree, h.at, h.v, h.trunk, h.bend, simTime, trails, &audio, true);
    for (const TreeBump& h : sleds.treeHits) treeFx.hit(h.tree, h.at, h.v, h.trunk, h.bend, simTime, trails, &audio, true);
    drive.treeHits.clear(); sleds.treeHits.clear();
    for (const Player::DollHit& h : player.dollHits) {   // (a body striking the snow: it goes up in a puff)
      const float k = float(std::clamp((h.v - 1.5) / 9, 0.05, 1.0));   // (it hides the body only for the blink of a hard blow)
      if (k < 0.12 && simTime - dollPuff < 0.25) continue;   // (slid along, not struck: a wisp now and then)
      dollPuff = simTime;
      trails.burst(h.at, player.vel * 0.3, int(3 + 9 * k), 0.035f + 0.045f * k, 1.2f + 2.2f * k, 0.5f + 1.2f * k, 0.9f - 0.35f * k);
    }
    player.dollHits.clear();
    // (the self-tests draw every n-th frame only: what broke meanwhile is caught up with, or the break lagged behind you)
    fxFrames = std::max(1, fxOwed); fxOwed = 0;
    for (int k = 0; k < fxFrames; k++) treeFx.update(paused ? 0 : frameDt);
    breakFx.net = mp.active();   // (multiplayer: your knocks to the world, breakables.js send)
    for (const BreakFx::NetKnock& k : breakFx.outbox) mp.sendBrk(k.k, k.id, k.v);
    breakFx.outbox.clear();
    drive.bend.mend(transport, simTime, cam.pos, dvec3(cam.forward()));
    sweep.guardrails(transport, simTime);   // (the sections pushed out of line, and the ones torn away: back after 90 s)
    for (const Drive::Bits& b : drive.bits) crashFx.hit(b, drive.paint(), trails);
    drive.bits.clear();
    for (int k = 0; k < fxFrames; k++) {
      if (rideKind == Ride::Car && !paused) crashFx.scrape(drive.scrapeAt(), drive.scrapeAway(), dvec3(drive.vel().x, 0, drive.vel().y), drive.scrape(), frameDt);
      crashFx.update(paused ? 0 : frameDt);
    }
    if (!indoor) crashFx.draw(renderer, cam);
    if (drawVillage && !indoor) breakFx.submit(renderer);
    if (!indoor) treeFx.submit(renderer);
    if (drawVillage && !indoor) { HitchScope hs(hitch, "tracks drawn"); sweep.submit(renderer, cam.pos); }
    if (drawVillage && !indoor) { HitchScope hs(hitch, "signs drawn"); railSigns.update(hour, cam.pos); railSigns.submit(renderer, cam.pos); waySigns.submit(renderer, cam.pos); changeSigns.submit(renderer, cam.pos); }
    if (drawVillage && !indoor) {
      HitchScope hs(hitch, "vehicles drawn");
      vdraw.begin();
      drive.addDraw(vdraw, cam.pos);
      static const bool empty = off("emptyroads");   // (the village's own portrait for the rooms' windows: tools/village_panorama.py)
      if (!empty) { traffic.addDraw(vdraw, cam.pos); buses.addDraw(vdraw, cam.pos); }
      railway.addDraw(vdraw, cam.pos);
      express.addDraw(vdraw, cam.pos);
      sleds.addDraw(vdraw, cam.pos);
      if (mp.active()) mpv.addDraw(mp, vdraw, vmodels, sleds.model(), sleds.fit(), cam.pos, mp.interior(), light.night > 0.15f);
      {   // (Phase 7) the lights, car lamps and plates, spray, flags, snowcats
        bool dark = light.night > 0.15f;
        std::vector<CarPose> poses;
        drive.carPoses(poses, cam.pos, 160, dark);
        if (aiOn && !empty) traffic.carPoses(poses, cam.pos, 160, dark);
        if (mp.active()) mpv.carPoses(poses);
        sfx.submit(renderer, vdraw, shapes, cam, poses);
        if (!empty) busLamps.submit(renderer, vdraw, cam, busLit);
      }
      vdraw.submit(renderer, *dev, cam.pos);
      drive.addFx(renderer);   // (carlights.js Smoke: the steam / smoke puffs)
    }
    // (Phase 5) the interiors; outside the job boards, the race pieces, the rescue, the chalets; the people;
    // the falling snow
    if (indoor) { rooms.draw(renderer); windows.draw(renderer, rooms.toWorld(0, 0, 0)); }
    if (indoor && showroom.inside()) showroom.draw(renderer, sfx, *dev, cam);   // (the cars on show, the doors, the marker, the floor's mirror)
    else if (drawVillage) {
      showroom.drawOutside(renderer, *dev, cam.pos);
      shopRoom.drawOutside(renderer, cam.pos);
      oddJobs.draw(renderer, cam.pos, jobBoard.get());
      courses.show(races.courseId());
      courses.passing(player.pos, player.speed());
      courses.update(paused ? 0 : frameDt, cam.pos);
      courses.submit(renderer, cam.pos, light.night);
      viaducts.submit(renderer, cam.pos);
      skiBridges.submit(renderer, cam.pos);
      if (!paused) {
        const bool feet = rideKind == Ride::None && (player.mode == PlayerMode::Ski || player.mode == PlayerMode::Walk) && !player.air;
        const PisteEdges::Touch t = edges.brush(player.pos, dvec2(player.vel.x, player.vel.z), frameDt);
        if (t.on && feet) {
          const bool round = player.mode == PlayerMode::Walk || std::hypot(player.vel.x, player.vel.z) < 1.4;   // (on skis it bends out of your way)
          if (!round || t.depth > 0) player.softBump(t.away, round ? t.depth : 0, t.fresh, true);
        }
        edges.update(frameDt);
      }
      edges.submit(renderer, cam.pos);
      lanes.submit(renderer, cam.pos);
      races.draw(renderer, cam.pos);
      heli.draw(renderer, cam);
      towTruck.draw(renderer, cam.pos, simTime, light.night);
      botRescue.draw(renderer, cam.pos);
    }
    if (drawVillage) chalets.draw(renderer, cam.pos);
    if (drawVillage && !indoor) werk.draw(renderer, cam.pos);
    {   // (you bump into people)
      const bool free = started && !paused && rideKind == Ride::None && !boarding.active() && !drags.active() && !heli.active() && !heli.riding() && !heli.rescuing() && !races.active() && !ward.inBed()
                        && (player.mode == PlayerMode::Walk || (player.mode == PlayerMode::Ski && !player.air && std::hypot(player.vel.x, player.vel.z) < 5));
      if (free) {
        const bool indoors = rooms.inside() || ward.inside() || showroom.inside() || shops.inside();
        peopleBump.begin(player.pos);
        for (const dvec3& p : people.solid()) peopleBump.add(p);
        if (!indoors) {
          static std::vector<int> ids; static std::vector<dvec3> at;
          folk.near(player.pos, 1, ids);
          for (int i : ids) peopleBump.add(folk.pos(i));
          at.clear(); npcs.near(player.pos, 1, at);
          for (const dvec3& p : at) peopleBump.add(p);
        }
        if (mp.active()) for (const auto& [pid, r] : mp.players)
          if (r.ok && r.veh.empty() && r.interior == mp.interior() && (r.st == int(net::St::Walk) || r.st == int(net::St::Ski)) && !(r.flags & (net::F::flying | net::F::paused)) && std::hypot(r.vel.x, r.vel.z) < 6) peopleBump.add(r.sm);
        const PeopleBump::Out o = peopleBump.step(std::hypot(player.vel.x, player.vel.z), std::hypot(ctl.moveX, ctl.moveY) > 0.2, frameDt);
        if (o.on) player.softBump(o.away, o.depth, o.fresh, false);
      }
      people.me(free, player.pos);
    }
    people.begin(paused ? 0 : frameDt);
    if (!rooms.inside()) liftCrowd.add(people, lifts, world, viewCam.pos);
    if (!indoor) { drags.submit(renderer, cam.pos); nightRuns.submit(renderer, cam.pos, light.night); shops.addPeople(people, cam.pos); shops.submit(renderer); }
    screens.submit(renderer, cam.pos);
    if (!indoor) {
      HitchScope hs(hitch, "people gathered");
      if (aiOn) { folk.submit(renderer, cam.pos); traffic.addPeople(people, cam.pos, people.skierKinds.empty() ? people.fanKinds : people.skierKinds); }
      buses.addPeople(people, cam.pos);
      heli.addPeople(people, cam.pos);   // (its pilot, when it is not you)
      botRescue.addPeople(people, cam.pos);
      railway.addPeople(people, cam.pos); express.addPeople(people, cam.pos);   // (the skiers riding along, in every carriage near you)
      {   // (express.js poseWalker: you walking in the car, on its floor, in third person)
        dvec3 wf; double wh = 0, ws = 0; bool shown = false;
        if (rideKind == Ride::Express && express.walker(wf, wh, ws, shown) && shown) {
          Person q;
          q.kind = people.own(save.character); q.worn = rig.wornBody();
          if (q.kind < 0 && !people.skierKinds.empty()) q.kind = people.skierKinds[0];
          if (q.kind >= 0) { q.pos = wf; q.yaw = wh; q.anim = ws > 0.1 ? PAnim::Walk : PAnim::Idle; q.speed = ws; people.add(q); }
        }
      }
      races.addPeople(people, cam.pos);
      if (drawVillage) courses.addPeople(people, cam.pos);
      oddJobs.addPeople(people, cam.pos);
    }
    rooms.addPeople(people);
    ward.addPeople(people);
    if (mp.active() && pass == 1) { mpv.addPeople(mp, people, cam.pos, mp.interior(), mirrorNow ? 0 : frameDt); mpv.drawWorld(renderer, people); }
    if (pass == 1 && !indoor) {   // (the lamps on the helmets: yours and the other players')
      headLamp.light(renderer, world, lampOwn);
      if (lampOwn.worn) headLamp.draw(renderer, cam, lampOwn);
      const float dark = float(smoothstep(0.42, 0.68, double(light.night)));
      if (mp.active() && dark > 0.01f) for (HeadLamp::Shine& s : mpv.headLamps) {
        s.k = dark;
        if (glm::length(s.at - cam.pos) < 80) headLamp.light(renderer, world, s);
        headLamp.draw(renderer, cam, s);
      }
    }
    { HitchScope hs(hitch, "people drawn"); people.submit(renderer, cam.pos, opt.autotest ? std::min(28, q.maxPeople) : q.maxPeople); }
    if (mirrorNow) {   // (the mirror's picture is drawn, you in it: now the room)
      if (drawSkier) rig.submit(renderer, false);
      renderer.endPortal();
      renderer.setMirrorView(mirrorCam.proj() * mirrorCam.view(), vec3(roomCam.pos - mirrorCam.pos));
      cam = roomCam;
      mirrorNow = false; mirrorDone = true; pass = 0;
      continue;
    }
    if (mirrorDone && pass == 1) shopRoom.drawGlass(renderer);
    if (pass == 0 || !viewOut) { HitchScope hs(hitch, "skiers drawn"); npcs.submit(renderer, cam.pos); }
    (summit ? summitSky : weather).drawSnow(renderer, snowDraw, *dev, shapes, cam, pass == 0 || !viewOut ? frameDt : 0, indoor || camUnderground || roadTunnelDark > 0.1);
    if (pass == 0) {   // (the view out is drawn: now the room)
      const double t1 = perfMs();
      windows.endOutdoors(renderer);
      windows.took(perfMs() - pt0);
      perf.add("render: a room's windows, the world (submit)", t1 - pt0);
      perf.add("render: a room's windows, the world (draw calls)", perfMs() - t1);
      cam = roomCam; pt0 = perfMs();
      continue;
    }
    // (first person: your own body stays visible below the eye, the head folded away; at the wheel too: player.js /
    // drive.js placeRig)
    // (a bus / train seat view: your seated body below the eye, legs, lap and hands, the head folded away)
    rig.seatBodyHidden = ward.seated();
    rig.seatHeadHidden = (rideKind == Ride::Bus || rideKind == Ride::Rail || rideKind == Ride::Express) && seatView;
    bool hideRig = heli.hideRig() || showroom.inside() || camOut.t < 0.3 || (trainStep.on && trainStep.settled() < 0.6 && (rideKind == Ride::Rail || rideKind == Ride::Express || rideKind == Ride::Bus));   // (the showroom is its own scene in the web game: you are not in it)
    if (rooms.chaletExported()) hideRig = true;   // (the web game's room is walked as a camera: no body of your own)
    if (shopRoom.hideSelf()) hideRig = true;
    if (summit) hideRig = false;
    railway.insideView = rideKind == Ride::Rail && seatView && trainWalk < 6 && !trainStep.outside();
    express.insideView = rideKind == Ride::Express && (seatView || express.walking()) && trainWalk < 6 && !trainStep.outside();
    if (express.walking()) hideRig = true;   // (your seat is empty: you walk)
    // first person on skis: the gloves-and-poles view model rides on the camera (player.js, after the camera)
    ownHands();
    player.noteCamera(cam);
    if (drawSkier) rig.submit(renderer, hideRig);
    if (!indoor) {   // the snow trails: you, the vehicles on the snow, the resort's people
      if (rideKind == Ride::None) {
        trails.player(player);
        three::V3 a, b, fa, fb;
        if (player.mode == PlayerMode::Ski && player.skisOn && rig.rig.skiAt(0, a, fa) && rig.rig.skiAt(1, b, fb)) trails.skis(dvec3(a), dvec3(fa), dvec3(b), dvec3(fb));
      }
      if (rideKind == Ride::Car) trails.vehicle(0, drive.pos(), drive.yaw(), 0);
      { dvec3 sp; double sy; if (sleds.current(sp, sy)) trails.vehicle(1, sp, sy, 1); }
      for (size_t i = 0; i < folk.count(); i++) {
        const dvec3& fp = folk.pos(int(i));
        double dx = fp.x - cam.pos.x, dz = fp.z - cam.pos.z;
        if (dx * dx + dz * dz < 90.0 * 90.0 && !folk.down(int(i))) trails.npc(int(i), fp, false);
      }
      if (player.mode == PlayerMode::Walk && rig.rig.ready() && !paused && !shops.inside()) {   // (each boot prints where the rig sets it down)
        const RigModel& rm = rig.rig.model();
        const int fl = rm.b[RigModel::lFoot], fr = rm.b[RigModel::rFoot];
        if (fl >= 0 && fr >= 0) trails.feet(dvec3(rig.rig.worldMatrix(fl)[3]), dvec3(rig.rig.worldMatrix(fr)[3]), rig.state.heading, rm.ankleH, rig.state.carry);
      }
      trails.update(paused ? 0 : frameDt * fxFrames, renderer, player.renderPos, &world);
    }

    }
    perf.add("render: scene submit (culling, batches)", perfMs() - pt0);
    pt0 = perfMs();
    renderer.endFrame();
    ui.end();
    perf.add("render: draw calls + post + UI", perfMs() - pt0);
    frameDraws = dev->drawCallsThisFrame(); frameTris = dev->trianglesThisFrame();
    statFrames++; sumDraws += frameDraws; sumTris += double(frameTris); maxDraws = std::max(maxDraws, frameDraws); maxTris = std::max<uint64_t>(maxTris, frameTris);
    }

    frame++;
    if (opt.autotest && frame % 20 == 0) {   // (where the memory goes: a line each time the process grew by 150 MB)
      static double rssSeen = 0;
      const double rss = plat->footprintBytes() / 1048576.0;
      if (rss > rssSeen + 150) { SL_INFO("[mem] footprint %.0f MB (was %.0f) in autotest phase %d, frame %d; GPU textures %.0f MB, buffers %.0f MB", rss, rssSeen, int(at), frame, dev->textureBytes() / 1048576.0, dev->bufferBytes() / 1048576.0); rssSeen = rss; }
      else if (rss < rssSeen - 300) rssSeen = rss;
    }
    hitch.capture(perf);
    perf.endFrame();
    fpsN++;
    fpsT += plat->timeSeconds() - now;
    if (fpsT > 0.5 || (opt.autotest && fpsN >= 20)) { fps = fpsN / std::max(1e-6, fpsT); fpsN = 0; fpsT = 0; }
    if (mptest && !pendingPng.empty() && rendered) { writePng(renderer, pendingPng); SL_INFO("[mptest] wrote %s", pendingPng.c_str()); pendingPng.clear(); }
    if (opt.autotest) {
      if (winHold > 0) pendingPng.clear();
      if (!pendingPng.empty() && rendered) {
        writePng(renderer, pendingPng);
        // (SKI_LEGACY_WINSHOT=a+b: only the pictures whose name has one of these in it, outdoors too)
        const char* only = std::getenv("SKI_LEGACY_WINSHOT");
        bool picked = !only;
        if (only) { std::string o = only, t; std::istringstream is(o); while (std::getline(is, t, '+')) if (!t.empty() && pendingPng.find(t) != std::string::npos) picked = true; }
        if (off("winlive") && (rooms.inside() || only) && pendingPng != winPng && picked) {
          winPng = pendingPng.substr(0, pendingPng.size() - 4) + "_b.png"; winHold = winFrames = int(std::lround(4 / frameDt)); winT0 = plat->timeSeconds();
          perf.reset();
        }
        pendingPng.clear();
      }
      if (winHold > 0 && --winHold == winFrames / 2) winTm = plat->timeSeconds();
      if (winHold == 0 && winFrames > 0) {
        const int h = winFrames / 2;
        SL_INFO("[winlive] %s: %.2f ms a frame without the windows' view, %.2f ms with it (%u draws)", winPng.c_str(), (winTm - winT0) * 1000 / (winFrames - h), (plat->timeSeconds() - winTm) * 1000 / h, frameDraws);
        perfReport("winlive"); pendingPng = winPng; winFrames = 0;
        dev->gpuPass(nullptr);
        for (const auto& g : dev->gpuTimes()) SL_INFO("[gpu]   %-40s %6.2f ms mean / %6.2f max (%d frames)", g.name.c_str(), g.mean, g.max, g.n);
      }
      winStep = winHold > 0 ? 0 : 1;
      phaseFrame += winStep;
      if (at == AT::Ski) {
        if (frame == skiFrame0 + 1) {
          perf.reset(); sumDraws = sumTris = 0; statFrames = 0; maxDraws = 0; maxTris = 0;   // (the skiing measured alone)
          // (Phase 7) the skier in a bought outfit: a Sunset Orange jacket, Navy trousers (outfits.js on the rig)
          save.outfits.owned.push_back("j_sunset"); save.outfits.owned.push_back("t_navy");
          save.outfits.equipped[save.character]["jacket"] = "j_sunset";
          save.outfits.equipped[save.character]["trousers"] = "t_navy";
        }
        if ((frame - skiFrame0) % 100 == 0 || frame == skiFrame0 + 1)
          SL_INFO("[autotest] frame %4d  t=%5.2fs  pos=(%8.1f, %7.1f, %8.1f)  speed=%5.1f km/h  %-5s  fps=%5.1f  terrain=%zu trees=%zu draws=%u",
                  frame, simTime, player.pos.x, player.pos.y, player.pos.z, player.speed() * 3.6, player.modeName(), fps,
                  terrain.nodeCount(), scenery.treesDrawn(), renderer.drawCalls());
        if (frame - skiFrame0 >= opt.frames) {
          if (!opt.png.empty()) writePng(renderer, opt.png);
          skiDist = player.distance - skiDistStart;
          skiDrop = startPos.y - player.pos.y;
          bool finite = std::isfinite(player.pos.x) && std::isfinite(player.pos.y) && std::isfinite(player.pos.z);
          skiOk = finite && (onPiste ? skiDist > 50 && skiDrop > 5 : true);
          SL_INFO("[autotest] skied %.0f m along the run (%.0f m from the start), dropped %.0f m, top speed %.1f km/h, final %.1f km/h, %d landings, %d crashes, mode %s",
                  skiDist, glm::length(dvec2(player.pos.x - startPos.x, player.pos.z - startPos.z)), skiDrop, maxSpeed * 3.6, player.speed() * 3.6, nLand, nCrash, player.modeName());
          perfReport("skiing down the run (every frame rendered)");
          if (off("fpview")) player.view = Player::View::Third;
          at = haveResort ? AT::Collide : AT::Done;
          if (off("shotonly")) { at = AT::Done; if (hitchTest) hitch.report(); }   // (hitchtest,shotonly: the skiing's frame times alone)
          phaseFrame = 0;
        }
      } else if (at == AT::Collide) {
        if (phaseFrame >= 60 * (hitchTest ? 6 : 1) || !hotel) {
          bool inside = false;
          if (hotel) {
            double cs = std::cos(-hotel->rot), sn = std::sin(-hotel->rot);
            double lx = (player.pos.x - hotel->x) * cs - (player.pos.z - hotel->z) * sn, lz = (player.pos.x - hotel->x) * sn + (player.pos.z - hotel->z) * cs;
            inside = std::fabs(lx) < hotel->hw + 0.3 && std::fabs(lz) < hotel->hd + 0.3;
            double walked = glm::length(dvec2(player.pos.x - walkStart.x, player.pos.z - walkStart.z));
            collideOk = !inside && walked > 2;
            SL_INFO("[autotest] collision: walked %.1f m toward the hotel for 6 s, stopped at (%.1f, %.1f), %s the building -> %s", walked,
                    player.pos.x, player.pos.z, inside ? "INSIDE" : "outside", collideOk ? "blocked by its wall" : "NOT blocked");
            if (!opt.png.empty()) writePng(renderer, pngVariant(opt.png, "village"));
          }
          input.releaseInjected();
          at = AT::Lift;
          phaseFrame = 0;
        }
      } else if (at == AT::Lift) {
        if (!boarded && player.mode == PlayerMode::Sit) {
          boarded = true; rideP0 = lifts.rideProgress();
          SL_INFO("[autotest] lift: boarded %s (%s, %.0f m, %.0f m/s, %zu cabins)", testLine->name.c_str(), testLine->type.c_str(), testLine->L, testLine->cfg.speed, testLine->s.size());
          int price = testLine->gondola ? 0 : testLine->price > 0 ? testLine->price : Prices::chair;
          bool paid = save.money == liftMoney0 - price;
          chargeOk = chargeOk && paid;
          SL_INFO("[autotest] lift ticket: $%lld -> $%lld (the %s's price $%d, no day pass) -> %s", (long long)liftMoney0, (long long)save.money, testLine->name.c_str(), price, paid ? "ok" : "FAILED");
        }
        if (boarded && !gotOff) {
          if (player.mode == PlayerMode::Sit) {
            rideT += frameDt;
            rideP1 = lifts.rideProgress();
            if (phaseFrame % 25 == 0)
              SL_INFO("[autotest] ride t=%5.1fs  progress %5.1f%%  seat=(%8.1f, %7.1f, %8.1f)  x%.0f  camera %.1f m from you%s", rideT, rideP1 * 100,
                      player.pos.x, player.pos.y, player.pos.z, lifts.timeScale, glm::length(cam.pos - player.renderPos), prompt.empty() ? "" : ("  [" + prompt + "]").c_str());
            if (pngRide && rendered) { ridePng = true; if (!opt.png.empty()) writePng(renderer, pngVariant(opt.png, "ride")); }
            static int ffShot = 0;   // (fast-forwarded, Space held: the camera as close as at the normal speed)
            if (lifts.timeScale > 1 && rendered && ffShot < 2 && ++ffShot == 2 && !opt.png.empty()) writePng(renderer, pngVariant(opt.png, "ride_ff"));
          } else {
            gotOff = true;
            bool upOnlyOk = true;
            {   // (gondolas only go up: no summit station boards anyone, every mid-station takes you up)
              int bad = 0, n = 0;
              for (auto& l : lifts.lines()) {
                if (!l.gondola) continue;
                n++;
                const Lifts::Station t = lifts.nearestStation(l.top);
                if (t.line == &l && t.dist < 20) { bad++; SL_WARN("[autotest] %s boards at its summit", l.name.c_str()); }
                if (l.hasMid && !lifts.nearestStation(dvec3(l.mid.x, l.mid.y, l.mid.z)).up) bad++;
              }
              const PlayerMode m0 = player.mode;
              Lifts::Station down; down.line = testLine; down.up = false; down.dist = 1;
              boardLift(down, false);
              if (testLine->gondola && (lifts.riding() || player.mode != m0)) bad++;
              upOnlyOk = bad == 0;
              SL_INFO("[autotest] gondolas take nobody down: %d checked -> %s", n, bad ? "FAILED" : "ok");
            }
            expectExit = testLine->midExit;
            double dExit = std::hypot(player.pos.x - expectExit.x, player.pos.z - expectExit.z);
            double dTop = std::hypot(player.pos.x - testLine->exitUp.x, player.pos.z - testLine->exitUp.z);
            SL_INFO("[autotest] lift: off after %.1f s riding (%.1f%% -> %.1f%%) at (%.1f, %.1f, %.1f), %.1f m from the mid-station exit, %.1f m from the top exit, mode %s",
                    rideT, rideP0 * 100, rideP1 * 100, player.pos.x, player.pos.y, player.pos.z, dExit, dTop, player.modeName());
            liftOk = upOnlyOk && rideT >= 30 && rideP1 > rideP0 && std::min(dExit, dTop) < 1.0 && player.mode != PlayerMode::Sit;
          }
        }
        static int onAt = 0;
        static double atWaited = 0;   // (seconds in the queue: at 300 frames a second 9000 frames are half a minute)
        if (!boarded) { onAt = phaseFrame; atWaited += frameDt; }
        if (gotOff || !testLine || phaseFrame - onAt > 900 * atSlow * (testLine->gondola ? 4 : 1) || (!boarded && (phaseFrame > (atWaited > 90 ? 9000 : 60000) || (phaseFrame > 140 && !boarding.active())))) {
          queueTest = false;
          if (!boarded) { liftOk = false; SL_WARN("[autotest] lift: could not board (prompt '%s')", prompt.c_str()); }
          else if (!gotOff) { liftOk = false; SL_WARN("[autotest] lift: still riding after %.0f s", rideT); }
          at = transport.loaded() ? AT::Drive : AT::Done;
          phaseFrame = 0;
          input.releaseInjected();
        }
      }
      // ---- (Phase 3) driving 20 s on a road, the traffic, the bus, the Wolkenspitzbahn, the Legacy Express
      else if (at == AT::Drive) {
        if (drive.active()) {
          dvec3 p = drive.pos();
          driveT += frameDt;
          driveDist += glm::length(dvec2(p.x - drivePrev.x, p.z - drivePrev.z));
          drivePrev = p;
          driveTop = std::max(driveTop, drive.speed());
          double g = world.groundHeight(p.x, p.z, p.y + 1);
          if (!drive.air()) driveMaxSink = std::max(driveMaxSink, g - p.y);
          if (phaseFrame % 20 == 0)
            SL_INFO("[autotest] drive t=%5.1fs  pos=(%8.1f, %7.1f, %8.1f)  ground %7.1f  speed=%5.1f km/h  %s  limit %d  lane %.1f m", driveT, p.x, p.y, p.z, g,
                    drive.speed() * 3.6, drive.label().c_str(), transport.speedLimitAt(p.x, p.z), transport.laneDistance(p.x, p.z));
          if (rendered && driveT >= 12 && driveT < 12.4 && !opt.png.empty()) writePng(renderer, pngVariant(opt.png, "drive"));
        }
        static double driveWait = 0;   // (the car is loaded beside the game: it stands there a moment later)
        if (driveT >= 20 || phaseFrame > 400 * atSlow || (!drive.active() && phaseFrame > 10 && (driveWait += frameDt) > 6)) {
          bool finite = std::isfinite(drive.pos().x) && std::isfinite(drive.pos().y);
          driveOk = drive.active() && finite && driveDist > 100 && driveTop > 30 / 3.6 && driveMaxSink < 0.5;
          SL_INFO("[autotest] drive: %.0f m in %.1f s, top %.1f km/h, deepest below the ground %.2f m, damage %.0f%% -> %s", driveDist, driveT, driveTop * 3.6,
                  driveMaxSink, drive.damage(), driveOk ? "ok" : "FAILED");
          // the traffic: a car that drove along its lane meanwhile
          double moved = 0, lane = 0;
          for (size_t k = 0; k < traffic.list.size() && k < traffic0.size(); k++) {
            const auto& c = traffic.list[k];
            if (c.mode != Traffic::Car::Mode::Road) continue;
            double m = c.odo - traffic0[k].x;   // (metres driven along its lane; a car recycled meanwhile keeps its odometer)
            if (m > moved) { moved = m; lane = transport.laneDistance(c.x, c.z); }
          }
          trafficOk = moved > 50 && lane < 4.5;
          SL_INFO("[autotest] traffic: %zu cars, %d driving; the furthest moved %.0f m along its road, %.1f m off the centre line (its lane: 1.6 m) -> %s",
                  traffic.list.size(), traffic.movingCount(), moved, lane, trafficOk ? "ok" : "FAILED");
          if (drive.active()) { drive.stopNow(); dvec3 ex; if (drive.exit(ex)) standOff(ex, "Parked"); }
          at = AT::CarFlow; phaseFrame = 0; input.releaseInjected();
        }
      } else if (at == AT::CarFlow) {
        // the cars on the player's path, by real input events (game/cartest.h): buy, get in, drive, get out; the traffic
        if (phaseFrame == 1) { input.releaseInjected(); atRealKeys = true; }
        CarFlowEnv ce;
        ce.player = &player; ce.drive = &drive; ce.traffic = &traffic; ce.transport = &transport; ce.buses = &buses; ce.menus = &menus;
        ce.money = save.money; ce.garage = save.garage.size();
        ce.grant = [&](int64_t m) { save.earn(m); };
        ce.teleport = [&](double x, double z, double h) { player.setSkisOn(false); player.teleport(x, z, h); };
        ce.png = [&](const char* tag) { if (!opt.png.empty()) pendingPng = pngVariant(opt.png, tag); };
        ce.ground = [&](double x, double z) { return world.height(x, z); };
        ce.camPos = cam.pos; ce.camFwd = dvec3(cam.forward());
        ce.hasDoor = showroom.doorSpot(ce.door, ce.doorOut); ce.inShowroom = showroom.inside(); ce.configuring = showroom.configuring();
        ce.roomWorld = [&](double lx, double lz) { return rooms.toWorld(lx, 0, lz); };
        ce.spot = [&](const std::string& kind, const std::string& id, dvec3& stand, dvec3& target) {
          double yw = 0;
          if (!rooms.aimSpot(kind, id, stand, yw)) return false;
          target = stand + dvec3(std::sin(yw) * 2.4, 0.9, std::cos(yw) * 2.4);
          return true;
        };
        ce.lookAt = [&](const dvec3& t) { const dvec3 eye = player.pos + dvec3(0, 1.62, 0), d = t - eye; player.setLook(std::atan2(d.x, d.z), std::atan2(d.y, std::hypot(d.x, d.z))); };
        for (const RoomDef::Car& c : playData.autohaus.cars) if (ce.cheapest.empty() || c.price < ce.cheapestPrice) { ce.cheapest = c.id; ce.cheapestLabel = c.label; ce.cheapestPrice = c.price; }
        ce.prompt = prompt; ce.driving = rideKind == Ride::Car; ce.simTime = simTime; ce.frameDt = frameDt;
        if (phaseFrame >= 1 && (carFlow.frame(ce) || phaseFrame > 3000 * atSlow)) {
          if (phaseFrame > 3000 * atSlow) { carFlow.releaseAll(); carFlow.exitOk = false; SL_WARN("[autotest] cars: timed out"); }
          if (rideKind == Ride::Car) { drive.stopNow(); dvec3 ex; if (drive.exit(ex)) standOff(ex, "Parked"); }
          SL_INFO("[autotest] cars (the player's path): buy %s, get in %s, drive %s, controller %s, get out %s, traffic round the village %s", carFlow.buyOk ? "ok" : "FAILED",
                  carFlow.enterOk ? "ok" : "FAILED", carFlow.driveOk ? "ok" : "FAILED", carFlow.padOk ? "ok" : "FAILED", carFlow.exitOk ? "ok" : "FAILED", carFlow.trafficOk ? "ok" : "FAILED");
          atRealKeys = false;
          at = AT::Bus; phaseFrame = 0; input.releaseInjected(); rideTest = 0; rideBoarded = false;
        }
      } else if (at == AT::Bus || at == AT::Rail || at == AT::Express) {
        const char* what = at == AT::Bus ? "bus" : at == AT::Rail ? "train" : "express";
        Ride want = at == AT::Bus ? Ride::Bus : at == AT::Rail ? Ride::Rail : Ride::Express;
        if (phaseFrame == 1) {
          dvec3 to(0);
          bool okp = false;
          if (at == AT::Bus && !transport.stops.empty()) { to = dvec3(transport.stops[0].x + 2, 0, transport.stops[0].z + 2); okp = true; }
          if (at == AT::Rail && transport.rail.ok && transport.rail.stations[0].hasBoard) { to = dvec3(transport.rail.stations[0].board.x, 0, transport.rail.stations[0].board.y); okp = true; }
          if (at == AT::Express && transport.express.ok && transport.express.stations[0].hasBoard) { to = dvec3(transport.express.stations[0].board.x, 0, transport.express.stations[0].board.y); okp = true; }
          if (okp) { player.setSkisOn(false); player.teleport(to.x, to.z, 0); SL_INFO("[autotest] %s: at (%.1f, %.1f), prompt next frame", what, to.x, to.z); }
        }
        input.inject(Action::Interact, phaseFrame == 3);
        // (the bus, the trains drive in first and open their doors)
        static double waitedFor = 0;
        if (phaseFrame == 1) waitedFor = 0;
        if (!rideBoarded) waitedFor += frameDt;
        const bool tooLong = !rideBoarded && waitedFor > 60;
        if (tooLong) SL_WARN("[autotest] %s: could not board (prompt '%s', waited %.0f s; %s)", what, prompt.c_str(), waitedFor, at == AT::Bus ? buses.debugRide().c_str() : "");
        if (rideKind == want) {
          TrainRide tr;
          dvec3 vp;
          double sp;
          if (at == AT::Bus) { vp = buses.busPos(); sp = buses.rideSpeed(); }
          else { tr = at == AT::Rail ? railway.ride() : express.ride(); vp = tr.trainPos; sp = tr.speed; }
          if (!rideBoarded) { rideBoarded = true; ridePos0 = vp; SL_INFO("[autotest] %s: boarded after %.0f s (%s)", what, waitedFor, rideLine.c_str()); }
          rideTest += frameDt;
          // (the Wolkenspitzbahn waits 20 s at the valley station: then x6 after 10 s, as Space does)
          input.inject(Action::Jump, (at == AT::Rail && rideTest > 10) || (at == AT::Express && rideTest > 17));
          if (phaseFrame % 25 == 0) SL_INFO("[autotest] %s t=%5.1fs  at (%8.1f, %7.1f, %8.1f)  %5.1f km/h  seat y %.1f  [%s]", what, rideTest, vp.x, vp.y, vp.z, sp * 3.6, player.pos.y, rideLine.c_str());
          // (the seat view first, then R: the outside view)
          if (rendered && rideTest >= 11 && rideTest < 11.4 && !opt.png.empty()) writePng(renderer, pngVariant(opt.png, (std::string(what) + (seatView ? "_seat" : "")).c_str()));
          input.inject(Action::View, rideTest >= 13 && rideTest < 13.1);
          if (rendered && rideTest >= 15 && rideTest < 15.4 && !opt.png.empty()) writePng(renderer, pngVariant(opt.png, (std::string(what) + (seatView ? "_seat" : "")).c_str()));
        }
        double limit = at == AT::Rail ? 32 : 24;
        if (rideTest >= limit || phaseFrame > 1800 * atSlow || tooLong || (rideBoarded && rideKind != want)) {
          dvec3 vp = at == AT::Bus ? buses.busPos() : at == AT::Rail ? railway.ride().trainPos : express.ride().trainPos;
          double moved = rideBoarded ? glm::length(vp - ridePos0) : 0;
          bool ok = rideBoarded && moved > (at == AT::Bus ? 25 : 60) && std::isfinite(player.pos.y);
          SL_INFO("[autotest] %s: rode %.1f s, moved %.0f m -> %s", what, rideTest, moved, ok ? "ok" : "FAILED");
          if (at == AT::Bus) busOk = ok; else if (at == AT::Rail) railOk = ok; else expressOk = ok;
          if (rideKind == want) {
            if (at == AT::Bus) buses.abort(); else if (at == AT::Rail) railway.abort(); else express.abort();
            dvec3 p = player.pos;
            standOff(dvec3(p.x + 6, p.z + 6, 0), "");
          }
          input.releaseInjected();
          at = at == AT::Bus ? AT::Rail : at == AT::Rail ? AT::Express : AT::Map;
          phaseFrame = 0; rideTest = 0; rideBoarded = false;
          if (hitchTest && at == AT::Map) running = false;   // (the hitch route ends here)
        }
      }
      else if (at == AT::Map && uiTest) {
        static const char* names[] = {"map", "map_out1", "map_out2", "map_legend", "map_hover", "travel_bus", "travel_bus3", "travel_rail", "travel_express", "travel_heli"};
        const int nSteps = int(sizeof names / sizeof *names);
        if (uiT.f == 0) {
          if (uiT.step == 0) { player.setSkisOn(false); player.teleport(4, 34, PI); tmap.open(dvec3(4, 0, 34)); }
          if (uiT.step == 1) tmap.setView(4, 34, 0.2);
          if (uiT.step == 2) tmap.setView(4, 34, 0.05);
          if (uiT.step == 3) { tmap.setView(4, 34, 0.75); tmap.showLegend(true); }
          if (uiT.step == 4) tmap.showLegend(false);
          if (uiT.step == 5) { tmap.close(); TrailMap::Travel T = tmap.busTravel(0, buses.destinations(0)); tmap.openTravel(std::move(T)); }
          if (uiT.step == 7) { tmap.openTravel(tmap.railTravel(0, false, save.money)); }
          if (uiT.step == 8) { tmap.openTravel(tmap.expressTravel(0, false, save.money)); }
          if (uiT.step == 9) { tmap.openTravel(tmap.heliTravel(save.money + 5000)); }
        }
        if (uiT.f == 0 && uiT.step >= nSteps && uiT.step - nSteps < int(uiTestScreens().size())) {
          // the menus' own screens and a card dialog, opened for their shot
          const std::string& nm = uiTestScreens()[size_t(uiT.step - nSteps)];
          if (menus.isOpen()) menus.close();
          uiTestOpen(menus, nm);
        }
        uiT.f++;
        if (uiT.step >= nSteps && uiT.f < 12) uiT.f = 12;
        if (uiT.step < nSteps && uiT.f > 12 && !tmap.reliefReady() && uiT.f < 900) uiT.f = 12;
        else if (uiT.f >= 30 && rendered) {
          if (!opt.png.empty()) writePng(renderer, pngVariant(opt.png, (std::string("ui_") + (uiT.step < nSteps ? std::string(names[uiT.step]) : uiTestScreens()[size_t(uiT.step - nSteps)])).c_str()));
          uiT.step++; uiT.f = 0;
          if (uiT.step == nSteps) tmap.closeTravel();
          if (uiT.step >= nSteps + int(uiTestScreens().size()) || (uiOnly && uiT.step > nSteps)) running = false;
        }
      }
      else if (at == AT::Map) {
        // (Phase 4) the trail map: opened with the map key, relief ready, zoomed in, closed
        if (phaseFrame == 4 && !tmap.isOpen()) { mapOk = false; SL_WARN("[autotest] map: the map key did not open the trail map"); }
        if (phaseFrame == 6 && !tmap.reliefReady()) SL_INFO("[autotest] map: waiting for the relief");
        if (phaseFrame >= 6 && phaseFrame < 200 && !tmap.reliefReady()) phaseFrame = 6;   // (the relief's worker jobs)
        if (phaseFrame == 24) {
          mapOk = mapOk && tmap.isOpen() && tmap.reliefReady() && tmap.drawnItems > 40;
          SL_INFO("[autotest] map: open, relief ready %s, %d items drawn, hover '%s' -> %s", tmap.reliefReady() ? "yes" : "no", tmap.drawnItems, tmap.hover.c_str(), mapOk ? "ok" : "FAILED");
          if (!opt.png.empty() && rendered) writePng(renderer, pngVariant(opt.png, "map"));
        }
        if (phaseFrame == 33) {
          if (tmap.isOpen()) { mapOk = false; SL_WARN("[autotest] map: cancel did not close it"); }
          at = AT::Race; phaseFrame = 0;
        }
      }
      // (Phase 7) the night shots: the plaza's lamps and flags, a snow gun spraying, then the end
      if (at == AT::Done && nightShot < 0) { nightShot = 0; SL_INFO("[autotest] night: 21:30, the plaza's lamps, flags and a snow gun"); }
      else if (at == AT::Done && nightShot >= 0) {
        nightShot++;
        nightLamps = std::max(nightLamps, sfx.lampsLit()); nightSprays = std::max(nightSprays, sfx.sprays());
        nightCars = std::max(nightCars, sfx.carLights()); nightPlates = std::max(nightPlates, sfx.plates());
        if (nightShot == 14 && !opt.png.empty()) writePng(renderer, pngVariant(opt.png, "night"));
        if (nightShot == 32 && !opt.png.empty()) writePng(renderer, pngVariant(opt.png, "spray"));
        if (nightShot == 50 && !opt.png.empty()) writePng(renderer, pngVariant(opt.png, "carlights"));
        if (nightShot == 51) {
          nightOk = nightLamps > 0 && nightSprays > 0;
          SL_INFO("[autotest] night: %d lamps lit (the plaza), %d snow guns spraying, %d car headlights, %d plates (behind a traffic car) -> %s",
                  nightLamps, nightSprays, nightCars, nightPlates, nightOk ? "ok" : "FAILED");
        }
        if (nightShot > 51) running = false;
      }
    }
    hitchSwap = plat->timeSeconds();
    dev->gpuPass(nullptr);
    // (the first pictures after loading: shown once everything near is there whole, not blurred first)
    // (and what the graphics driver has to make ready for every way of drawing: gfx::Device::warm)
    if (rendered && renderer.warming()) renderer.warmUp(settle > 0 ? 0.25 : 10.0);
    if (static const char* wf = std::getenv("SKI_LEGACY_WAYS"); wf && rendered) {   // (dev: the ways drawn with so far, for engine/warm_list.inc)
      if (frame < 4) dev->noteWays(true);
      if (frame % 300 == 299) std::ofstream(wf) << dev->ways();
    }
    const bool settling = rendered && settle > 0 && ((pictures.on() && pictures.blurred()) || renderer.warming());
    if (rendered && settle > 0) { settle = renderer.warming() ? settle : settling ? settle - 1 : 0; if (settle > 0) pictures.hurry(1); }
    static double hz = 0, hzAt = -10;
    if (rendered && !settling) {
      const double t = wall();
      pace.look(*dev, t);
      pace.given(*dev, t);
      if (t - hzAt > 3) { hzAt = t; hz = plat->refreshRate(); steady.screen(fpsCap > 0 && fpsCap < hz - 1 ? 0 : hz); }
      // (the rest of the time to the screen's next picture is waited for anyway: with an eye on the chip. Where a driver
      // waits by turning in circles, that only makes a computer without a fan hot: then it is left)
      static double shownAt = 0, eyed = 0, burnt = 0;
      static bool eye = true;
      if (dynOn && hz >= 30 && eye) {
        const double w0 = wall(), c0 = plat->threadSeconds();
        pace.watch(*dev, shownAt + 1 / hz - 0.003 - w0, wall);
        eyed += wall() - w0; burnt += plat->threadSeconds() - c0;
        if (eyed > 1) { if (burnt > eyed * 0.5) { eye = false; SL_INFO("the graphics chip isn't watched while waiting: this driver spins (%.0f %%)", burnt / eyed * 100); } eyed = burnt = 0; }
      }
      plat->swapBuffers();
      shownAt = wall();
    }
    if (streamLog && rendered && plat->timeSeconds() - streamLogAt > 2) {
      streamLogAt = plat->timeSeconds();
      const TexStream::Stats s = pictures.stats();
      SL_INFO("[pictures] %d near of %d, %.0f MB (most %.0f), %d on the way, %d lost, %llu loads, bias %.2f; GPU textures %.0f MB", s.near, s.pictures, double(s.bytes) / 1048576.0, double(s.most) / 1048576.0, s.waiting, s.lost, (unsigned long long)s.loads, s.bias, double(dev->textureBytes()) / 1048576.0);
    }
    if (hitchTest) {
      static const char* atNames[] = {"menu", "ski", "walk", "gondola", "drive", "carflow", "bus", "train", "express", "map", "race", "job", "chalet", "weather", "heli", "done"};
      const double t1 = plat->timeSeconds();
      hitch.on = at != AT::Menu && at != AT::Done;
      if (assets.lateLoadMs > 0) hitch.note("model loads", assets.lateLoadMs);
      static const char* PART[7] = {"lamps", "trail map", "sky light", "shadows", "scene", "sky + clouds + snow", "pictures"};
      for (int i = 0; i < 7; i++) hitch.note(PART[i], renderer.partMs[i]);
      hitch.note("GPU 3 frames ago", dev->gpuLastFrameMs());
      assets.lateLoadMs = 0;
      hitch.endFrame((t1 - hitchT0) * 1000, (t1 - hitchSwap) * 1000, atNames[int(at)], player.pos.x, player.pos.z, frameDraws, frameTris);
      hitchT0 = t1;
    }
    if (fpsCap > 0 && (!opt.vsync || hz < 30 || fpsCap < hz - 1) && !opt.autotest) {   // (SETTINGS: frame rate limit; a limit at the screen's own rate is kept by the screen)
      double spent = plat->timeSeconds() - now, want = 1.0 / fpsCap;
      if (spent < want) std::this_thread::sleep_for(std::chrono::microseconds(int64_t((want - spent) * 1e6)));
    }
  }
  if (!opt.autotest) save.write(*plat);

  if (hitchTest) {
    hitch.report();
    perfReport("the hitch route (real time)");
    for (const auto& g : dev->gpuTimes()) SL_INFO("[gpu]   %-32s %6.2f ms mean / %6.2f max (%d frames)", g.name.c_str(), g.mean, g.max, g.n);
    std::vector<gfx::Device::MemRow> rows = dev->memByTag();
    std::sort(rows.begin(), rows.end(), [](const gfx::Device::MemRow& a, const gfx::Device::MemRow& b) { return a.textures + a.buffers > b.textures + b.buffers; });
    SL_INFO("[mem] GPU memory by owner (MB): textures / buffers");
    for (size_t i = 0; i < rows.size() && i < 60; i++)
      SL_INFO("[mem]   %-52s %8.1f (%3d) / %7.1f (%4d)", rows[i].tag.c_str(), rows[i].textures / 1048576.0, rows[i].nTex, rows[i].buffers / 1048576.0, rows[i].nBuf);
    SL_INFO("[perf] quality '%s': peak RSS %.0f MB", q.name.c_str(), plat->peakMemoryBytes() / 1048576.0);
    audio.stop(*plat);
    return 0;
  }
  if (opt.autotest) {
    double wall = plat->timeSeconds() - startT;
    bool ok = skiOk && collideOk && liftOk && driveOk && trafficOk && busOk && railOk && expressOk && menuOk && settingOk && buyOk && saveOk && mapOk && chargeOk &&
              raceOk && jobOk && chaletOk && weatherOk && sledOk && carFlow.ok();
    SL_INFO("[autotest] %d frames (%.1f s simulated) in %.1f s wall: avg %.1f fps", frame, simTime, wall, frame / wall);
    SL_INFO("[autotest] ski %s, building collision %s, gondola ride %s", skiOk ? "ok" : "FAILED", collideOk ? "ok" : "FAILED", liftOk ? "ok" : "FAILED");
    SL_INFO("[autotest] drive %s, traffic %s, bus %s, Wolkenspitzbahn %s, Legacy Express %s", driveOk ? "ok" : "FAILED", trafficOk ? "ok" : "FAILED",
            busOk ? "ok" : "FAILED", railOk ? "ok" : "FAILED", expressOk ? "ok" : "FAILED");
    SL_INFO("[autotest] menus %s, settings %s, shop %s, save / reload %s, lift / car charges %s, trail map %s", menuOk ? "ok" : "FAILED", settingOk ? "ok" : "FAILED",
            buyOk ? "ok" : "FAILED", saveOk ? "ok" : "FAILED", chargeOk ? "ok" : "FAILED", mapOk ? "ok" : "FAILED");
    SL_INFO("[autotest] race + records %s, job %s, chalet + furniture %s, weather %s, snowmobile %s (people drawn %zu)", raceOk ? "ok" : "FAILED", jobOk ? "ok" : "FAILED",
            chaletOk ? "ok" : "FAILED", weatherOk ? "ok" : "FAILED", sledOk ? "ok" : "FAILED", people.drawn());
    // (Phase 7) the audio (with SDL's dummy driver the mixer still runs), the scene extras, the performance
    {
      Audio::Stats a = audio.stats();
      audioOk = !a.device || (a.framesMixed > 0 && a.shots > 20 && a.tracksStarted > 0 && (a.samples > 0 || a.failed > 0));
      SL_INFO("[autotest] audio: device %s, %d sound effects + %d announcer lines decoded in %.2f s (%d missing, %.1f MB PCM), %lld frames mixed, %d one-shots + %d synthesized, peak %d voices, %d music tracks started (last '%s'), peak level %.2f -> %s",
              a.device ? "open" : "none (silent)", a.samples, a.voiceLines, a.loadSeconds, a.failed, a.sampleBytes / 1048576.0, (long long)a.framesMixed, a.shots, a.synth, a.peakVoices,
              a.tracksStarted, a.track.c_str(), double(a.peak), audioOk ? "ok" : "FAILED");
      SL_INFO("[autotest] scene fx: %d lamps lit, %d car lights, %d plates, %d snow guns spraying, %d flags, %d snowcats; car wheels split: %s; outfit %s",
              sfx.lampsLit(), sfx.carLights(), sfx.plates(), sfx.sprays(), sfx.flags(), sfx.snowcats(), vmodels.car("car_bmw_x3") && vmodels.car("car_bmw_x3")->split() ? "yes" : "no",
              rig.dressed() ? "worn" : "original");
      perfReport("the rest of the run (vehicles, rides, gameplay; rendered every 4th / 8th frame)");
      SL_INFO("[perf] quality '%s': peak RSS %.0f MB (budget on Switch: well under 3 GB)", q.name.c_str(), plat->peakMemoryBytes() / 1048576.0);
      ok = ok && audioOk && nightOk;
    }
    if (heliRun) ok = heliOk;   // (the helicopter / rescue / ward debug run: its own verdict)
    if (autoInBad >= 0) ok = autoInBad == 0;
    if (BodyLog::on()) BodyLog::report();
    if (dev->badPrograms > 0) { SL_ERROR("[autotest] %d shader programs did not compile: FAILED", dev->badPrograms); ok = false; }
    SL_INFO("[autotest] %s", ok ? "PASS" : "FAIL");
    audio.stop(*plat);
    return ok ? 0 : 1;
  }
  if (mp.active()) mp.leave();   // (quitting online: the profile pushed, close code 1000)
  audio.stop(*plat);
  if (mptest) return mt.ok && mt.step >= 12 ? 0 : 1;
  if (qualityRestart) { save.write(*plat); return kRestartGame; }
  return 0;
}

} // namespace sl
