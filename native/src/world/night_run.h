// The floodlit runs (user, Dec 25 2026, with a picture of the reference game at night: a lit piste, a sagging orange net
// on thin poles along its edge, a FINISH banner with chequers, snow guns blowing white clouds into the light): masts with
// lamps along both edges that come on at dusk, nets where the ground falls away beside the run, snow guns, the finish.
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {
class World;
class AssetManager;
class Scenery;
struct FontSet;
struct Collider;

class NightRuns {
public:
  struct Run { std::string name; std::vector<dvec2> pts; double from = 0; bool finish = false; };   // (from: m before the end where the light begins; 0: all of it)
  struct Gun { dvec3 pos, dir; };
  void build(gfx::Device& dev, AssetManager& assets, World& world, const Scenery& scenery, const FontSet& fonts, const std::vector<Run>& runs, double gunScale, double gunLift);
  void submit(Renderer& r, const dvec3& cam, float night);
  const std::vector<Collider>& colliders() const { return cols_; }
  const std::vector<Gun>& guns() const { return guns_; }
  /// is p by a floodlit run (its skiers stay out in the evening)
  bool by(const dvec3& p, double r) const;
private:
  struct Piece { std::shared_ptr<Model> m; dvec3 at; mat4 rot{1}; float rad = 6, far = 500, shadow = 90; };
  struct Lamp { dvec3 pos; vec3 dir; float power = 1; };
  std::vector<Piece> pieces_;
  std::vector<Lamp> lamps_;
  std::vector<Gun> guns_;
  std::vector<Collider> cols_;
};

} // namespace sl
