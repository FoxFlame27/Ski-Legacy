#pragma once
// (Dec 31 2026, the user: "during night there should be a light on your helm so you can see better") The lamp on the front of the
// helmet: it comes on by itself in the dark and lights the snow before you, wherever you look; the other players' too.
#include "core/math.h"
#include <memory>

namespace sl {

class Renderer;
class World;
struct Camera;
struct Model;

class HeadLamp {
public:
  /// at: the lamp (world), dir: the way the head looks; eyes: through your own eyes; k: how far it is on (0..1); v: your speed (m/s)
  struct Shine { dvec3 at{0}; vec3 dir{0, 0, 1}, up{0, 1, 0}; bool eyes = false, own = false, worn = true; float k = 0; double v = 0; };
  /// where the beam points: the snow ahead of you
  static vec3 aim(World& world, const Shine& s);
  /// into the frame's lamps (before anything is drawn)
  void light(Renderer& r, World& world, const Shine& s) const;
  /// the lamp itself on the helmet, and its glow for whoever looks at you
  void draw(Renderer& r, const Camera& cam, const Shine& s);

private:
  std::shared_ptr<Model> body_, lit_;
};

} // namespace sl
