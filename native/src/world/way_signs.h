// The village's signposts: yellow walkers' signs on steel posts, as they stand at every corner of a Swiss mountain
// village, with the minutes on foot (Dec 30 2026, the user: "is there a train station close to the village"): the way to
// the station from the square, the main street and every corner on the way up the Oberdorf. Where they stand and which way
// each arm points comes from the village's own paths (native/data/village.json: walk), clear of houses, roads and lamps.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <functional>
#include <memory>
#include <vector>

namespace sl {
namespace gfx { class Device; }
class Renderer;
struct FontSet;
struct Collider;

class WaySigns {
public:
  void init(gfx::Device& dev, const FontSet& fonts, const std::function<double(double, double)>& ground);
  void submit(Renderer& r, const dvec3& cam) const;
  void addColliders(std::vector<Collider>& out) const;

private:
  struct Post { dvec3 at; std::shared_ptr<Model> model; };
  std::vector<Post> posts_;
};

} // namespace sl
