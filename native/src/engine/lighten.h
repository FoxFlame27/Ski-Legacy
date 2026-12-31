// Lighter copies of a mesh whose distance from it is known. A mesh thinned to "a third of its triangles" may be off by a
// hair or by a hand's breadth, and nobody can tell from how far away it may be shown. Here each copy is asked for by how
// far it may stray from the full mesh, in metres: its shape, the way its surface faces the light and where its picture
// lies on it, all three together. The renderer then takes the lightest copy that strays less than a pixel where the thing
// stands (Renderer::submitModel, Resort::rebuild).
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sl {

/// a mesh to be thinned: `stride` floats a vertex; nor, uv, col: where in a vertex these begin (-1: it has none)
struct LightMesh {
  const uint32_t* idx = nullptr; size_t n = 0;
  const float* v = nullptr; size_t verts = 0, stride = 8;
  int nor = 3, uv = 6, col = -1;
  bool textured = true;    // (false: its uv shows no picture)
};
struct LightCopy { std::vector<uint32_t> idx; float err = 0; };

/// One copy for every error in `errs` (metres of the mesh's own space, the finest first), each made from the one before; a
/// copy that would hardly be lighter is left empty: the one before it stays (the levels of a model's parts keep in step).
std::vector<LightCopy> lighten(const LightMesh& m, const std::vector<float>& errs);

} // namespace sl
