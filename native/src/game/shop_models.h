// The ski shop's and the Autohaus's rooms as modelled interiors (Dec 26 2026, the user: "also the inside of the autohaus and
// the ski shop still both look very bad"): public/models/rooms/*.glb, made in metres in the rooms' own frames (x right, y up,
// z toward the street, the origin the middle of the floor) and baked. They take the place of the furniture the web game
// builds from boxes; what the game plays with stays where it was (the skis on the wall, the counter, the cars' places, the
// doors, the stair, the lamps), only what stands on the floor stops you where it now stands.
#pragma once
#include "engine/asset_manager.h"
#include "game/play_data.h"
#include <array>
#include <memory>
#include <vector>

namespace sl {

struct ShopModels {
  std::vector<std::shared_ptr<Model>> parts;                // drawn in the room (the first ones: the house itself)
  size_t house = 0;                                         // how many of them are the house: what the floor mirrors
  size_t front = 99;                                        // how many of them lie within the hall's own walls (the workshop behind its window does not)
  std::shared_ptr<Model> floor;                             // (the Autohaus) its floor, drawn by game/showroom
  std::vector<RoomDef::Circle> round, roundUp;              // what stands on the floor, and on the mezzanine
  std::vector<std::array<double, 4>> solids, solidsUp;      // x0, x1, z0, z1
  /// a copy that shines by itself as much (the hall seen from outside, through its glass)
  static std::shared_ptr<Model> lit(const std::shared_ptr<Model>& m, float strength);
};
/// nullptr: the models are missing (the exported rooms are drawn as before)
std::shared_ptr<ShopModels> shopModels(AssetManager& assets, const RoomDef& def, bool skiShop);
/// the furniture of the police station's front office (the counter, the desk and shelves behind it, the benches, the signs),
/// in place of the web room's boxes (world/resort cuts those out of its exported model)
std::vector<std::shared_ptr<Model>> policeOffice(AssetManager& assets);

} // namespace sl
