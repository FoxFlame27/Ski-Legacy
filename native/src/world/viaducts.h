// The Legacy Express's great viaducts: where its line runs more than TALL metres over a valley, a slender deck hung on
// cables from a few tall pylons (200 to 460 m apart), in place of the packed ones (expresstrack.js buildBridge: a pier
// every 48 m, up to 659 m tall: from the pistes a striped wall). The low viaducts keep those. The deck's top, its
// parapets and the track on it are where they were (Transport::expressDeckHeight walks on it). No foot stands on a
// piste, a road, a lift's line, another railway or a house.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include "world/scenery.h"
#include "world/transport.h"
#include <functional>
#include <memory>
#include <vector>

namespace sl {
class World;
class Renderer;
namespace gfx { class Device; }

class Viaducts {
public:
  static constexpr double TALL = 100;
  /// of a line's viaducts those that are more than TALL over the ground somewhere
  static std::vector<Span> tall(const Line& line, const std::vector<Span>& bridges, const World& world);
  /// where the pylons and piers stand; free(x, z, r): nothing else within r metres of there
  void plan(const Transport& t, const World& world, const std::function<bool(double, double, double)>& free);
  /// no tree here: a pylon's or a pier's foot
  bool keepsFree(double x, double z) const;
  void build(gfx::Device& dev, const Transport& t, const World& world, const Material& concrete);
  void addColliders(std::vector<Collider>& out) const;
  void submit(Renderer& r, const dvec3& cam) const;

private:
  /// a pylon of a cable-stayed stretch, or (up = 0) a plain pier; h: the rails over the ground, l / r: how far its stays reach back and on
  struct Post { double s = 0, h = 0, up = 0, back = 0, on = 0; };
  struct Way { Span span{0, 0}; std::vector<Post> posts; std::vector<Span> hung; };
  struct Foot { double x, z, r; };
  struct Part { std::shared_ptr<Model> body; dvec3 origin{0}, bmin{0}, bmax{0}; mat4 local{1}; double far = 1e9; };
  std::vector<Way> ways_;
  std::vector<Foot> feet_;
  std::vector<Part> parts_;
  std::vector<Collider> cols_;
};

} // namespace sl
