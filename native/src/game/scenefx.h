// (Phase 7) the scene's extras, after the web game's world/ and game/ modules:
//   lamps        pistelights.js / village.js: the lamp posts' light pools on the snow at night (renderer point lights)
//   car lights   carlights.js: headlights (spot lights onto the road and the snow, the nearest cars), the lamps' glow
//                and tail lights (emissive quads), number plates (carconfig.js plates: "VS 123456", yours as bought)
//   snowmaking   snowmaking.js: at dusk and at night the snow guns nearest you blow a plume of fine snow over the run
//   flags        flags.js: the house-style masts (a row of three in the village plaza, one each side of every World
//                Cup finish), the cloths streaming downwind and rippling (harder in a storm)
//   snowcats     snowcats.js: groomers working the runs at night, headlights on (parked by day)
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include "game/vehicles.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace sl {
class Resort;
class World;
class AssetManager;
class Shapes;
struct FontSet;
struct PlayData;

/// a car to light / plate this frame (Drive::carPoses, Traffic::carPoses)
struct CarPose {
  const VehicleModel* vm = nullptr;
  glm::dmat4 M{1};          // the pose without the model's fit
  std::string plate;
  bool lights = false, brake = false, mine = false;
  bool live = false, reverse = false;   // running (daytime running lights), in reverse gear
  bool hazard = false;                  // crashed / knocked aside / a wreck: the indicators flash (carlights.js hazardPhase), the tails stay on dim
  const std::vector<Dent>* dents = nullptr;   // (cardamage.js) its dents: the lamps at a hard hit's end smashed (never lit again)
};

class SceneFx {
public:
  void init(gfx::Device& dev, AssetManager& assets, const Resort& resort, World& world, const FontSet& fonts,
            const std::vector<std::vector<dvec2>>& pistes, const PlayData* play, float npcScale, float lodScale);
  /// per frame: the clock (hours), how dark it is (Lighting::night), the wind (weather), the camera
  void update(double dt, double hour, float night, double wind, const dvec3& cam);
  /// the snowcats: you crash into them, you do not go over them
  void fillColliders(std::vector<Collider>& out) const;
  /// lights (call after Renderer::beginFrame) and the 3D pieces into the vehicle batches
  void submit(Renderer& r, VehicleDraw& vd, Shapes& shapes, const Camera& cam, const std::vector<CarPose>& cars);

  /// a car's number plates only (the showroom's cars: no lamps, no distance cut)
  /// now: a plate not lettered yet is made on the spot (else beside the game, engine/beside)
  void plates(VehicleDraw& vd, const CarPose& c, bool now = false);
  const Model* plateModel(const std::string& text, bool now = false);
  class Beside* beside = nullptr;
  void addGun(const dvec3& pos, const dvec3& dir) { Gun g; g.pos = pos; g.dir = dir; guns_.push_back(std::move(g)); }   // (the floodlit runs')
  int sprays() const { return nSprays_; }
  int snowcats() const { return int(cats_.size()); }
  int flags() const { return int(masts_.size()); }
  int lampsLit() const { return nLamps_; }
  int carLights() const { return nCarLights_; }
  int plates() const { return nPlates_; }
  /// (autotest) the snow gun nearest p
  bool gunNear(const dvec3& p, dvec3& pos, dvec3& dir) const {
    double best = 1e18;
    for (const Gun& g : guns_) { double d = glm::length(g.pos - p); if (d < best) { best = d; pos = g.pos; dir = g.dir; } }
    return best < 1e17;
  }

private:
  const Model* keepPlate(const std::string& text, std::shared_ptr<Model> made);
  std::unordered_set<std::string> plateAsked_;
  gfx::Device* dev_ = nullptr;
  World* world_ = nullptr;
  const FontSet* fonts_ = nullptr;
  float night_ = 0, lodScale_ = 1;
  double hour_ = 10, t_ = 0, wind_ = 0;
  dvec3 cam_{0};
  std::vector<dvec3> lamps_, glows_;
  struct Gun { dvec3 pos{0}, dir{0, 0, 1}; std::vector<float> ground; };   // (ground: the snow's height from the gun, every 2 m along its throw, in its line and 5 m to the left)
  void plume(Gun& g, int id, SnowPlume& p);
  double blow_ = 0, hourWas_ = -1;   // (how far the guns are up to pressure)
  std::vector<Gun> guns_;
  std::vector<int> running_;
  struct Seed { float a, b, c, d; };
  std::vector<Seed> seeds_;
  struct Mast { dvec3 pos; int design; };
  std::vector<Mast> masts_;
  std::shared_ptr<Model> segs_[4][8];   // the cloths: per design, 8 slices of one canvas texture
  struct Cat { std::vector<dvec2> path; double s = 0, dir = 1, len = 0, turn = 0, aside = 0;   // (turn: where it goes back up, before the railway at the village; aside: how far beside the run it is parked)
    dvec3 pos{0}; double yaw = 0, pitch = 0; };
  std::vector<Cat> cats_;
  std::shared_ptr<Model> catModel_;
  mat4 catFit_{1};
  std::unordered_map<std::string, std::shared_ptr<Model>> plates_;
  // the cars' own lamps (cars.js / carlights.js, from the exported CarSpec): each part an emission-only overlay
  // model, and the halos' places
  struct LampModel { int kind; int tier; float boost; std::shared_ptr<Model> model; };
  struct LampHalo { int kind; vec3 p; float sx, sy; float dir; };
  struct CarLamps { std::vector<LampModel> parts; std::vector<LampHalo> halos; bool hasDrl = false, hasHead = false; float headZ = 0, headY = 0.68f;
                    bool indF = false, indR = false; };   // (carlights.js hasEnd: amber lamps of its own at the front / the back; else the lenses flash)
  std::unordered_map<const VehicleModel*, CarLamps> carLamps_;
  const CarLamps& lampsFor(const VehicleModel& vm);
  std::vector<std::string> plateOrder_;
  std::unordered_map<std::string, uint64_t> plateUsed_;   // (the frame each plate was last asked for: never evicted in it)
  uint64_t plateFrame_ = 0;
  int nSprays_ = 0, nLamps_ = 0, nCarLights_ = 0, nPlates_ = 0;
};

} // namespace sl
