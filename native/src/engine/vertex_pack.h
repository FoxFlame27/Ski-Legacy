// The vertices as the graphics card needs them, not as they are worked out: positions stay 32-bit floats; normals take 4
// bytes (8 on what shines: the cars), texture coordinates 4 where they lie on one sheet, joints 4, weights and colours 8.
// A plain model's vertex is 20 - 24 bytes instead of 32, a person's 32 - 36 instead of 64, the ground's 28 instead of 44:
// a third to a half less memory, and as much less to read for every vertex drawn.
#pragma once
#include "core/math.h"
#include "gfx/gfx.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sl {
/// a unit vector in 3 x 10 bits (AttribType::Int1010102)
inline uint32_t packNormal(const vec3& n) {
  uint32_t o = 0;
  for (int k = 0; k < 3; k++) o |= (uint32_t(int32_t(std::lround(std::clamp(n[k], -1.f, 1.f) * 511.f))) & 1023u) << (10 * k);
  return o;
}
inline vec3 unpackNormal(uint32_t o) {
  vec3 n;
  for (int k = 0; k < 3; k++) { int v = int((o >> (10 * k)) & 1023u); if (v > 511) v -= 1024; n[k] = float(v) / 511.f; }
  return n;
}
struct PackedVerts { std::vector<uint8_t> data; std::vector<gfx::VertexAttrib> layout; uint32_t stride = 0; };

struct VertexShape {
  int floats = 8;        // floats per vertex in the source: position 3, normal 3, texture 2, then what follows
  int joints = -1;       // where the 4 joints and then the 4 weights start (-1: none)
  int colour = -1;       // where the linear colour (3) starts
  int mask = -1;         // where the crowd's recolour mask (1) sits: goes with the colour
  bool fine = false;     // 16-bit normals
  bool codes = false;    // the texture's whole tiles say something (world/house_windows): they stay
};
/// for the mesh programs (engine/shaders.h kMeshVS)
PackedVerts packVertices(const float* v, size_t n, const VertexShape& s);
/// for the ground program (engine/shaders_terrain.h kTerrainVS): 12 floats a vertex: position, normal, forest / groomed /
/// direction, macro slope, made (a run or its bank); or 11, without the last one: laid snow, all of it (drifts, heaps)
PackedVerts packGround(const float* v, size_t n, int floats);
} // namespace sl
