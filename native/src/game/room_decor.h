// What stands in the walk-in rooms beside their exported models (built with game/room_kit): the medical centre whole
// (its walls with real window openings, beds, desk, benches, plants), and for the ski shop, the Autohaus and the
// chalets what the web rooms lacked: skirting boards, curtains, radiators, goods on shelves, a coffee corner,
// plants. Each room is one model (its small parts a second), merged by surface, with its lamps and what you bump into.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <array>
#include <memory>
#include <vector>

namespace sl {
namespace gfx { class Device; }
struct FontSet;
struct RoomDef;
struct ChaletRoomDef;

struct RoomDecor {
  std::shared_ptr<Model> model;
  std::shared_ptr<Model> small;                    // its smallest parts: no shadows, not in the Autohaus's floor
  std::shared_ptr<Model> bedding;                  // (the ward) a made bed's quilt: x its middle, y the mattress, z from the back wall
  /// a lamp in the room's frame; cos -2: it shines all round
  struct Lamp { vec3 pos{0}, color{1}; float range = 9; vec3 dir{0, -1, 0}; float cosOuter = -2, cosInner = -2; };
  std::vector<Lamp> lamps;
  std::vector<std::array<double, 4>> solids;       // x0, x1, z0, z1 on the ground floor
  std::vector<mat4> clocks;                        // the wall clocks' hands (their frame, turned about its z)
  bool sun = false;                                // its walls are closed but for its windows: the sun may shine in
  double yaw = 0;                                  // (sun) how the room stands outdoors
};

/// the beds' middles, their mattresses' tops, the visitors' chairs (x, z, yaw)
struct WardPlan { std::vector<double> beds, tops; std::vector<dvec3> chairs; };
std::shared_ptr<RoomDecor> decorWard(gfx::Device& dev, const FontSet* fonts, const WardPlan& plan);
std::shared_ptr<RoomDecor> decorShop(gfx::Device& dev, const FontSet* fonts, const RoomDef& d);
std::shared_ptr<RoomDecor> decorShowroom(gfx::Device& dev, const FontSet* fonts, const RoomDef& d);
std::shared_ptr<RoomDecor> decorChalet(gfx::Device& dev, const FontSet* fonts, const ChaletRoomDef& d);

} // namespace sl
