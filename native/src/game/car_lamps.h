// The cars' own lamps (Jan 2 2027, the user: "make sure all car lamps look like real life", "only some of the parts light
// up"). What a model brings with it (carlights.js: the triangles of its lamps, lit as they are) and, laid over them, each
// car's light signature as the real one shows it (data/car_lights.json): daytime light, low beam, tail, brake, indicators.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace sl {
class Renderer;
class VehicleDraw;
class AssetPaths;
struct VehicleModel;
struct Dent;
namespace platform { class Platform; }

/// how strong a lamp's halo is as it gets dark (0 day .. 1 night)
float lampDusk(float night);

class CarLamps {
public:
  /// what is on, 0..1 each
  struct On { float head = 0, tail = 0, brake = 0, drl = 0, reverse = 0; bool blink = false; };
  struct LampModel { int kind; int tier; float boost; std::shared_ptr<Model> model; };
  struct LampHalo { int kind; vec3 p; float sx, sy; float dir; };
  /// a role of its signature on one side: near by, and broader for afar (a thin line would flicker)
  struct Line { int role; std::shared_ptr<Model> near, far; vec3 c{0}; float r = 0; };
  struct Set { float old[10] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1};   // (how bright what the model brings with it still is, by its kind: a signature of its own takes its place)
               std::vector<LampModel> parts; std::vector<LampHalo> halos; std::vector<Line> lines; bool hasDrl = false, hasHead = false; float headZ = 0, headY = 0.68f;
               bool indF = false, indR = false, hasLine = false, swap = false; };   // (carlights.js hasEnd: amber lamps of its own at the front / the back; else the lenses flash)
  void init(gfx::Device& dev);
  void load(platform::Platform& p, const AssetPaths& paths);   // the signatures
  const Set& of(const VehicleModel& vm);
  /// M: the car's pose, eye: where you look from, d: how far that is
  void draw(Renderer& r, VehicleDraw& vd, const VehicleModel& vm, const glm::dmat4& M, const On& on, const dvec3& eye, double d, float night, const std::vector<Dent>* dents);
  int signatures() const { return int(sign_.size()); }

private:
  gfx::Device* dev_ = nullptr;
  gfx::Texture face_;
  struct Stroke { int role = 0, style = 0; std::vector<vec3> a, b; };   // (its two edges, on the lamp's surface)
  std::unordered_map<std::string, std::vector<Stroke>> sign_;
  std::unordered_map<std::string, std::array<float, 10>> old_;
  std::unordered_map<const VehicleModel*, Set> sets_;
  void signature(Set& L, const std::string& name) const;
};

} // namespace sl
