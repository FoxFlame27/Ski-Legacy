// ground.cpp: the game's own ground as a small program, for the piste and race tools (mk.sh builds it).
//   ground "<out.f32>,x0,z0,step,nx,nz"   a grid: height, corridor distance, forest
//   ground "@<points.f64>,<out.f32>"      points: height, corridor distance, forest, kind, dx, dz, half width, slope
//   ground "=<points.f64>,<out.f32>"      points: the parts of the height one by one
// SKI_LEGACY_NOLEVELS=1: without the levelled runs (native/tools/pistes/levels.bin.zst).
#include "core/assets_path.h"
#include "core/log.h"
#include "platform/platform.h"
#include "world/world.h"
#include <cstdio>
#include <string>
#include <thread>
#include <atomic>
#include <nlohmann/json.hpp>
#define private public
#include "world/piste_edges.h"
#undef private
using namespace sl;
int main(int argc, char** argv) {   // ht "<file>,x0,z0,step,nx,nz" ...
  auto plat = platform::createPlatform();
  AssetPaths paths; if (!paths.init(*plat)) return 3;
  World world;
  world.levelRuns = !std::getenv("SKI_LEGACY_NOLEVELS");   // (level.py itself measures the ground without them)
  if (!world.load(*plat, paths)) return 2;
  for (int a = 1; a < argc; a++) {
    std::string s = argv[a]; const size_t c = s.find(',');
    if (s[0] == '!') {   // "!edges,<out txt>": the runs' poles, numbers and nets
      std::vector<uint8_t> b; paths.readData(*plat, "world.json", b); auto j = nlohmann::json::parse(b.begin(), b.end()); auto& L = j["layout"];
      std::vector<PisteEdges::Run> runs;
      for (auto& q : L["pistes"]) { PisteEdges::Run r; r.name = q["name"]; r.diff = q["diff"]; r.number = q.contains("number") && q["number"].is_number() ? q["number"].get<int>() : int(runs.size()) + 1; for (auto& p : q["pts"]) r.pts.push_back({p[0].get<double>(), p[1].get<double>()}); runs.push_back(r); }
      std::vector<dvec3> st;
      for (auto& l : L["lifts"]) for (const char* e : {"bottom", "top", "mid"}) if (l.contains(e) && l[e].is_object()) st.push_back({l[e]["x"].get<double>(), l[e]["z"].get<double>(), 26});
      for (auto& l : L["huts"]) st.push_back({l["x"].get<double>(), l["z"].get<double>(), 22});
      PisteEdges E;
      E.plan(world, runs, [&](double x, double z, double r) { if (std::hypot(x, z) < 200) return false; for (auto& p : st) if (std::hypot(p.x - x, p.y - z) < p.z + r) return false; return !(world.padInfluence(x, z) > 0.3); });
      E.check(world);
      FILE* f = std::fopen(s.substr(c + 1).c_str(), "w");
      for (auto& p : E.poles_) std::fprintf(f, "p %.2f %.2f %d\n", p.at.x, p.at.z, p.kind);
      for (auto& p : E.numbers_) std::fprintf(f, "n %.2f %.2f %d\n", p.at.x, p.at.z, p.run);
      for (auto& t : E.nets_) { std::fprintf(f, "t"); for (auto& q : t.line) std::fprintf(f, " %.2f %.2f", q.x, q.z); std::fprintf(f, "\n"); }
      std::fclose(f); continue;
    }
    if (s[0] == '=') {   // "=<points: x, z as f64>,<out f32: the ground without the snow's levels beside the runs, those levels, how much of a pad, the cuts>"
      std::vector<double> P; if (FILE* f = std::fopen(s.substr(1, c - 1).c_str(), "rb")) { double v[2]; while (std::fread(v, 8, 2, f) == 2) { P.push_back(v[0]); P.push_back(v[1]); } std::fclose(f); }
      const int n = int(P.size() / 2); std::vector<float> o(size_t(n) * 4); std::atomic<int> i{0}; std::vector<std::thread> T;
      for (int k = 0; k < 4; k++) T.emplace_back([&] { for (int j; (j = i++) < n;) { const double x = P[size_t(j) * 2], z = P[size_t(j) * 2 + 1], g = world.groomedRise(x, z); float* q = &o[size_t(j) * 4]; q[0] = float(world.height(x, z) - g); q[1] = float(g); q[2] = float(world.padInfluence(x, z)); q[3] = float(world.cutDelta(x, z)); } });
      for (auto& t : T) t.join();
      if (FILE* f = std::fopen(s.substr(c + 1).c_str(), "wb")) { std::fwrite(o.data(), 4, o.size(), f); std::fclose(f); std::printf("%d points\n", n); }
      continue;
    }
    if (s[0] == '@') {   // "@<points: x, z as f64>,<out f32: height, distance beyond a run's edge, forest, kind, along x, along z, half width, slope>"
      std::vector<double> P; if (FILE* f = std::fopen(s.substr(1, c - 1).c_str(), "rb")) { double v[2]; while (std::fread(v, 8, 2, f) == 2) { P.push_back(v[0]); P.push_back(v[1]); } std::fclose(f); }
      const int n = int(P.size() / 2); std::vector<float> o(size_t(n) * 8); std::atomic<int> i{0}; std::vector<std::thread> T;
      for (int k = 0; k < 4; k++) T.emplace_back([&] {
        for (int j; (j = i++) < n;) {
          const double x = P[size_t(j) * 2], z = P[size_t(j) * 2 + 1], h = world.height(x, z), gx = world.height(x + 1, z) - h, gz = world.height(x, z + 1) - h, sl = std::hypot(gx, gz);
          const CorridorHit k = world.corridorAt(x, z);
          float* q = &o[size_t(j) * 8];
          q[0] = float(h); q[1] = k.any ? float(k.d) : 1e9f; q[2] = float(std::max(world.forest(x, z, h, sl), world.groves(x, z, h, sl, k))); q[3] = k.any ? float(int(k.kind)) : -1; q[4] = float(k.dx); q[5] = float(k.dz); q[6] = float(k.w); q[7] = float(sl);
        }
      });
      for (auto& t : T) t.join();
      if (FILE* f = std::fopen(s.substr(c + 1).c_str(), "wb")) { std::fwrite(o.data(), 4, o.size(), f); std::fclose(f); std::printf("%d points\n", n); }
      continue;
    }
    double x0, z0, st; int nx, nz;
    if (std::sscanf(s.c_str() + c + 1, "%lf,%lf,%lf,%d,%d", &x0, &z0, &st, &nx, &nz) != 5) continue;
    std::vector<float> o(size_t(nx) * size_t(nz) * 3);
    std::atomic<int> row{0};
    std::vector<std::thread> T;
    for (int k = 0; k < 4; k++) T.emplace_back([&] {
      for (int jz; (jz = row++) < nz;) for (int ix = 0; ix < nx; ix++) {
        const double x = x0 + ix * st, z = z0 + jz * st, h = world.height(x, z), sl = std::hypot(world.height(x + 1, z) - h, world.height(x, z + 1) - h);
        const CorridorHit k = world.corridorAt(x, z);
        const size_t w = (size_t(jz) * size_t(nx) + size_t(ix)) * 3;
        o[w] = float(h); o[w + 1] = k.any && k.kind != CorridorKind::Lift ? float(k.d) : 1e9f; o[w + 2] = float(std::max(world.forest(x, z, h, sl), world.groves(x, z, h, sl, k)));
      }
    });
    for (auto& t : T) t.join();
    if (FILE* f = std::fopen(s.substr(0, c).c_str(), "wb")) { std::fwrite(o.data(), 4, o.size(), f); std::fclose(f); std::printf("%s %dx%d\n", s.substr(0, c).c_str(), nx, nz); }
  }
}
