// (debug) what the little test page is made from: the ground, the trees and the lifts of a piece of the map, and the
// character's movements as the game poses them.
//   SKI_LEGACY_EXPORT="h,file,x0,z0,step,nx,nz;f,file,x0,z0,step,nx,nz;t,file,x0,z0,x1,z1;l,file"  (peaktest: written before its first summit)
//   SKI_LEGACY_RIGDUMP=file   every frame drawn: time, place, heading, the skinning matrices, the skis and poles
#pragma once
#include "core/log.h"
#include "engine/model.h"
#include "world/lifts.h"
#include "world/scenery.h"
#include "world/world.h"
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace sl::pageexport {
inline void write(World& world, Lifts& lifts) {
  const char* e = std::getenv("SKI_LEGACY_EXPORT");
  if (!e) return;
  std::stringstream all(e);
  for (std::string one; std::getline(all, one, ';');) {
    std::stringstream in(one);
    std::vector<std::string> a;
    for (std::string s; std::getline(in, s, ',');) a.push_back(s);
    if (a.size() < 2) continue;
    FILE* f = std::fopen(a[1].c_str(), "wb");
    if (!f) { SL_WARN("[export] %s: cannot write", a[1].c_str()); continue; }
    auto num = [&](size_t i) { return i < a.size() ? std::atof(a[i].c_str()) : 0.0; };
    if (a[0] == "h" && a.size() >= 7) {
      const int nx = int(num(5)), nz = int(num(6));
      std::vector<float> row(static_cast<size_t>(nx), 0.f);
      for (int j = 0; j < nz; j++) {
        for (int i = 0; i < nx; i++) row[size_t(i)] = float(world.height(num(2) + i * num(4), num(3) + j * num(4), num(4) > 8 ? num(4) * 0.5 : 0));
        std::fwrite(row.data(), 4, row.size(), f);
      }
    } else if (a[0] == "f" && a.size() >= 7) {   // (how thick the forest stands, 0..1: f,file,x0,z0,step,nx,nz)
      const int nx = int(num(5)), nz = int(num(6));
      const double st = num(4), e2 = st * 0.5;
      std::vector<float> row(static_cast<size_t>(nx), 0.f);
      for (int j = 0; j < nz; j++) {
        for (int i = 0; i < nx; i++) {
          const double x = num(2) + i * st, z = num(3) + j * st, h = world.height(x, z, e2);
          const double sl = std::hypot(world.height(x + e2, z, e2) - world.height(x - e2, z, e2), world.height(x, z + e2, e2) - world.height(x, z - e2, e2)) / st;
          row[size_t(i)] = float(world.nearPad(x, z) ? 0.0 : world.forest(x, z, h, sl));
        }
        std::fwrite(row.data(), 4, row.size(), f);
      }
    } else if (a[0] == "t" && a.size() >= 6) {
      const double C = 64;
      size_t n = 0;
      for (int64_t cz = int64_t(std::floor(num(3) / C)); cz <= int64_t(std::floor(num(5) / C)); cz++) for (int64_t cx = int64_t(std::floor(num(2) / C)); cx <= int64_t(std::floor(num(4) / C)); cx++) {
        std::vector<Tree> out;
        Scenery::cellTrees(world, cx, cz, out);
        for (const Tree& t : out) { const float v[6] = {t.x, t.y, t.z, t.s, t.rot, float(t.type)}; std::fwrite(v, 4, 6, f); n++; }
      }
      SL_INFO("[export] %zu trees", n);
    } else if (a[0] == "l") {
      for (const LiftLine& l : lifts.lines()) {
        std::fprintf(f, "L|%s|%d|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.3f|%.5f|%zu|%.3f\n", l.name.c_str(), int(l.gondola), l.bottom.x, l.bottom.y, l.bottom.z, l.top.x, l.top.y, l.top.z, l.L, l.yaw, l.s.size(), l.cfg.speed);
        for (const auto& t : l.towers) std::fprintf(f, "T|%.3f|%.3f|%.3f|%.3f\n", t.x, t.z, t.ground, t.rope);
        for (const auto& s : l.supports) std::fprintf(f, "S|%.3f|%.3f\n", s.x, s.y);
      }
    }
    std::fclose(f);
    SL_INFO("[export] %s", a[1].c_str());
  }
}

/// one drawn frame of your character: 16 floats of the body's matrix after (n joints, time, x, y, z, skis, poles), then
/// the joints, then the two skis and the two poles, all about the root
struct RigDump {
  FILE* f = nullptr;
  bool init = false;
  void frame(double time, const dvec3& o, const mat4& B, const std::vector<mat4>& joints, bool skis, const mat4 S[2], bool poles, const mat4 P[2]) {
    if (!init) { init = true; if (const char* e = std::getenv("SKI_LEGACY_RIGDUMP")) f = std::fopen(e, "wb"); }
    if (!f) return;
    const float h[8] = {float(joints.size()), float(time), float(o.x), float(o.y), float(o.z), skis ? 1.f : 0.f, poles ? 1.f : 0.f, 0};
    std::fwrite(h, 4, 8, f);
    std::fwrite(&B, 4, 16, f);
    std::fwrite(joints.data(), 64, joints.size(), f);
    std::fwrite(S, 64, 2, f);
    std::fwrite(P, 64, 2, f);
  }
};
inline RigDump& rig() { static RigDump d; return d; }
} // namespace sl::pageexport
