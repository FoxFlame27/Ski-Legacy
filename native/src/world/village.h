// The native game's own village layout (Nov 2026): native/data/village.json + village.bin, written by
// native/tools/village/village_layout.mjs from the exported world. The JS game keeps its village; the C++ applies this
// one ON TOP of the exported packs, so a later export from the JS does not wipe it:
//   relief       the village's levels (the Oberdorf terraces climbing north-west to the Legacy Express station, the
//                church's knoll, the streets climbing through them): a 2 m grid of height deltas World::height adds.
//                Zero wherever an exported thing stays (roads, lifts, stations, pistes, the square's furniture).
//   applyToPack  the resort pack edited as it loads: the old village's eight identical hotels, its lamp ring, its cobble
//                paths, snowmen and firewood (and their colliders) out; the new buildings (Meshy models under
//                public/models/village), retaining walls, the church stair, lamps, trees, benches, fountains, bus
//                shelters and snow banks in as props with colliders (the paving: world/village_paving)
//   places       the hotels' doors, the buildings (the trail map), the walking network (the village's people), the spawn
#pragma once
#include "core/math.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include <nlohmann/json_fwd.hpp>

namespace sl {
class World;
class AssetPaths;
struct Model;
namespace platform { class Platform; }

struct VillageDoor { std::string name; dvec2 at{0}, in{0}, out{0}; double w = 1; };
struct VillageBuilding { std::string id, name, kind; double x = 0, z = 0, yaw = 0, w = 0, d = 0, h = 0; };

class Village {
public:
  Village();
  ~Village();
  /// native/data/village.json(.zst) + village.bin(.zst); false (no village of its own: the exported one as it is) without it
  bool load(platform::Platform& p, const AssetPaths& paths);
  bool loaded() const { return loaded_; }
  /// the relief at (x, z) in metres (0 outside the grid, or with reliefOn false). Thread safe.
  double delta(double x, double z) const;
  /// (--verify-heights compares the JS terrain: the relief off)
  bool reliefOn = true;
  /// whether (x, z) is where the relief raises / cuts the ground
  bool inRelief(double x, double z) const { return reliefOn && std::fabs(delta(x, z)) > 0.005; }

  /// Edits an exported pack as it loads (only the resort pack has anything to edit): see the header. `model` loads a
  /// prop's model with the pack's own options (its bounds place it).
  void applyToPack(const std::string& pack, nlohmann::json& j, std::vector<uint8_t>& bin, World& world,
                   const std::function<std::shared_ptr<Model>(const std::string&)>& model) const;

  /// A walk from `from` to `to` along the village's streets (the last point is `to`); `lane` shifts the in-between
  /// points sideways (m) so people do not walk in single file.
  std::vector<dvec2> route(const dvec2& from, const dvec2& to, double lane = 0) const;
  const std::vector<VillageDoor>& hotels() const { return hotels_; }
  const std::vector<VillageBuilding>& buildings() const { return buildings_; }
  /// the streets and lanes (their width, their middle line)
  struct Street { double w = 3; std::vector<dvec2> pts; };
  const std::vector<Street>& streets() const { return streets_; }
  /// the player's start on the square (x, z, yaw) and the hotel the autotest walks into
  dvec3 spawn() const { return spawn_; }
  dvec2 autotestHotel() const { return autotestHotel_; }

  /// A site of the exported world moved somewhere else (village.json "moves", round 2: the heliport...): everything of
  /// every pack within r of `from` (props, colliders, baked triangles, walkable decks, the play data's places: pads,
  /// doors, parking spots, paths) is carried rigidly to `to`, turned by rot (yaw adds rot), raised by dy. The relief
  /// at `to` copies the old site's ground, so all of it sits as it sat.
  /// clip (round 3): only what lies short of `clipMax` m along `clipDir` from `from` goes (a roadside site: its lot and
  /// buildings, not the road in front of it)
  /// lift (Nov 16, round 3 fixes): the exported terrain cuts (a piste's run-out ramp west of the Autohaus, up to 7 m)
  /// lay on top of the copied ground, so the Werkstatt stood 3.3 m and the plot beside it 1.4 m under the Dorfstrasse in
  /// front (its yard, sign and floor buried): a roadside site is raised by the cut where the road passes it (liftSites,
  /// added to dy) and within it the cuts give way to its own level (siteGround, World::height)
  /// plot: only the site's level ground is used, for one of the village's own houses; nothing of it is carried along
  struct Move { std::string name; dvec2 from{0}, to{0}; double r = 0, rot = 0, dy = 0; dvec2 clipDir{0}; double clipMax = 1e30; double lift = 0, floor = 1e30; bool plot = false; };   // (floor: the old site's level)
  const std::vector<Move>& moves() const { return moves_; }
  /// (World::load, before the packs load and before prepareRoads) each roadside site's lift: `cut` (the exported
  /// cuts) at the road in front of it
  /// `full`: the ground as it is in the exported world (with its cuts), for the old sites' ground
  void liftSites(const std::function<double(double, double)>& cut, const std::function<double(double, double)>& full);
  /// the ground of the raised sites: `cut` the exported cuts' delta here; returns what replaces it (the cut faded out
  /// into the sites' lift within them, over MOVE_FADE beyond their radius)
  double siteGround(double x, double z, double cut) const;
private:
  std::function<double(double, double)> cutAt_, fullAt_;   // (liftSites: the exported cuts and ground, for the old sites' ground)
public:
  /// Roads of the village's own (village.json "roads", round 3: the Dorfstrasse through the village): appended to the
  /// transport pack's road network (traffic, the car's road surface and tarmac, speed limits) with their
  /// heights from the drawn ground, and drawn as the exported roads are (the roadsnow-road ribbon).
  void addRoads(nlohmann::json& j, std::vector<uint8_t>& bin, World& world) const;
  /// (Nov 16) the Autohaus car park (village.json "rentalPark"): the transport pack's impound lot put beside the moved
  /// Autohaus (its frame, mouth and bays: your cars' bays, the tow yard, the map follow), its asphalt (the car parks'
  /// roadsnow-lot material), the mouth onto the Dorfstrasse and the bay lines laid as meshes (addRoads)
  void addRentalPark(nlohmann::json& j, std::vector<uint8_t>& bin, World& world) const;
  /// The village's own roads cut into the ground (as roads.js cuts the terrain under the exported roads, their cut
  /// tiles): prepareRoads (World::load, once the cuts and regions are in) levels each road along its middle (the
  /// ground there, smoothed over +-16 m); roadCut (World::height) holds the ground 6 cm under that level across the
  /// ribbon and a flat shoulder 2.6 m wide each side (no 2 m terrain triangle that reaches under the ribbon climbs a
  /// terrace, a piste's groove or a bank), then eases it back into the ground over 5 m. Both ways (cut and fill),
  /// except within 24 m of a road's start (where it leaves an exported road: only cut, never over that road's own
  /// surface). Off with the relief (--verify-heights). Thread safe once prepared.
  void prepareRoads(const std::function<double(double, double)>& ground);
  double roadCut(double x, double z, double h) const;
  /// the ground's points that stick out by themselves (a corner of the 2 m grid between a path, a pad and a wall: drawn, a
  /// pyramid) taken down to a round hump, over the village and the chalet village; once, when the roads are cut in
  void roundPeaks(const World& world);
  /// (Dec 25 2026, the user: "the floor is hovering", "i am sinking into the floor") what you stand on in the forecourts
  /// of the roadside sites: the paving, 4 cm over the ground `h` under it; the Werkstatt's slab and its ramp
  double yardFloor(double x, double z, double h) const;
  /// a road's level along its points (prepareRoads; empty before)
  /// the drawn surface of its own roads at (x, z), NaN beside them (world/village_paving, world/plough_banks)
  double roadTop(double x, double z) const;
  const std::vector<double>& roadLevel(size_t road) const { static const std::vector<double> none; return road < roadLines_.size() ? roadLines_[road].y : none; }
  /// the roadside sites' forecourts (world/village_paving: the snow on them, their way on to the road); a plot has none,
  /// only its ground
  const auto& yards() const { return yards_; }
  /// (debug: game/villagecheck.h) every prop as applyToPack placed it: model, centre, turn, half extents (from the
  /// model's bounds), base height, height
  struct Placed { std::string m; double x = 0, z = 0, yaw = 0, hw = 0, hd = 0, y = 0, h = 0; };
  const std::vector<Placed>& placed() const { return placed_; }
  /// the shops' real rooms behind their windows, as placed (game/shop_walk): the room's model, room -> world
  struct ShopRoom { std::string what; glm::dmat4 M{1}; };
  const std::vector<ShopRoom>& shopRooms() const { return shopRooms_; }
  const nlohmann::json* data() const { return j_.get(); }
  const std::vector<dvec2>& walkNodes() const { return nodes_; }
  const std::vector<std::vector<int>>& walkAdj() const { return adj_; }
  /// the move whose source holds (x, z), or null
  const Move* moveAt(double x, double z) const;
  /// (x, z) carried by m
  static dvec2 movePoint(const Move& m, dvec2 p);

private:
  void applyMoves(const std::string& pack, nlohmann::json& j, std::vector<uint8_t>& bin) const;
  void newSkiShop(nlohmann::json& j, std::vector<uint8_t>& bin, World& world, const std::function<std::shared_ptr<Model>(const std::string&)>& model) const;
  std::vector<Move> moves_;
  mutable std::vector<Placed> placed_;
  mutable std::vector<ShopRoom> shopRooms_;
  bool loaded_ = false;
  double x0_ = 0, z0_ = 0, step_ = 2;
  int nx_ = 0, nz_ = 0;
  std::vector<int16_t> relief_;
  struct RoadLine { std::vector<dvec2> p; std::vector<double> y, s; double half = 3.4; dvec2 lo{0}, hi{0}; };
  std::vector<RoadLine> roadLines_;
  std::unordered_map<int64_t, float> peaks_;   // (roundPeaks: what is taken off, by the ground's 2 m corners)
  double peak(double x, double z) const;
  struct BuildingPad { double x = 0, z = 0, yaw = 0, hw = 0, hd = 0, fade = 4, level = 0; dvec2 lo{0}, hi{0}; };
  std::vector<BuildingPad> pads_;
  /// a roadside site's forecourt and hall: the ground is put back exactly as it lay under them at the old site (`flat`:
  /// level, the pack's meshes laid onto it: conform), over whatever the relief, the cuts and the Dorfstrasse make of it
  struct Yard { const Move* m = nullptr; dvec2 dir{0}, side{0}; double hw = 0, z0 = 0, hall = 0, z1 = 0, floor = 0; bool flat = false, shop = false; };
  std::vector<Yard> yards_;
  double yardGround(const Yard& y, double lx, double lz) const;
  /// how far a carried point in front of a flat yard's hall goes up or down with its new ground
  double conform(const Move& m, const dvec3& from) const;
  double padLevel(double x, double z, double h) const;
  std::shared_ptr<nlohmann::json> j_;
  std::vector<VillageDoor> hotels_;
  std::vector<VillageBuilding> buildings_;
  std::vector<Street> streets_;
  std::vector<dvec2> nodes_;
  std::vector<std::vector<int>> adj_;
  dvec3 spawn_{4, 34, PI};
  dvec2 autotestHotel_{62, 34};
};

} // namespace sl
