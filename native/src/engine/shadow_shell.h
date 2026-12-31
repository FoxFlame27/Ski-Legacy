// What a model casts its shadow as. The lit picture needs every material by itself: a house of the village is seventeen
// draws, a car nineteen. A shadow has no materials. So the solid parts of a model are put together once, as they stand,
// their places alone, and simplified by the shape (within a centimetre for the copy seen from close by): one draw for the
// whole house, with a fraction of its triangles. Made on worker threads when the model is loaded; until a shell is there
// the model casts part by part as it is lit (Renderer::submitModel, submitInstances).
#pragma once
#include "engine/model.h"
#include <functional>
#include <vector>

namespace sl {

/// one primitive of a model for its shell: its places and its triangles, level by level (nothing: the level before's)
struct ShellPart {
  std::vector<vec3> pos;
  std::vector<std::vector<uint32_t>> lods;
  // (engine/lighten) `errs` not empty: its lighter copies are made here as well, for the picture and for the shadow, one
  // for each stray (metres of the part's own space, the finest first), from the whole vertices (`stride` floats each;
  // nor, uv, col: where in a vertex they begin, -1: none). They go into `light` and `ibo` (none: for the shadow only)
  std::vector<float> errs, verts;
  int stride = 8, nor = 3, uv = 6, col = -1;
  gfx::Buffer ibo;
  std::shared_ptr<std::vector<Primitive::Lod>> light;
  bool cast = true;   // (false: only for its lighter copies)
};

namespace shells {
/// Asks for the model's shell: parts in the order the renderer walks them (node by node, primitive by primitive), those
/// left empty never cast in it. What is solid is decided when the work begins, with the next model asked for, or at the
/// next frame: whoever loads a model gives it its glass first. `most` > 0: the nearest level strays no further from the
/// shape than this (the model's own units), whatever its size: a street's worth of railings is not a house.
/// `errs`: the strays of the parts' lighter copies in the model's own space (ShellPart::errs).
void want(const std::shared_ptr<Model>& m, std::vector<ShellPart> parts, float most = 0, std::vector<float> errs = {});
/// (a worker thread that builds models beside the game) from here on its own models' shells are only noted; the function
/// given back hands them over, on the main thread, once the models are done
void holdBegin();
std::function<void()> holdEnd();
/// (every frame) begins what waits, uploads what is done, up to so many bytes
void frame(gfx::Device& dev, size_t bytes = size_t(2) << 20);
/// (the end of a loading screen) waits for all of them
void finish(gfx::Device& dev);
}

} // namespace sl
