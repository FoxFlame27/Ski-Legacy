// The lifts' own models, built here: the chairlift terminals (a long rounded pod on navy columns over the bullwheel, the
// tyre row, the operator's hut, the queue with its rope posts and gates, the WAIT / LOAD boards and the loading mat),
// the tubular towers with their cross-arm and sheave trains, the four-seat chairs with their safety bar, and the
// gondola cabins with sliding doors.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <memory>
#include <string>

namespace sl {
namespace gfx { class Device; }
class World;
struct FontSet;

namespace liftgeo {
// a terminal's own frame: origin on the ground under the bullwheel, +z down the line (away from the terminal), the
// chairs that leave it at x = -side. The loading spot, the waiting line and the queue's mouth:
constexpr float LOAD_Z = 2.4f, WAIT_X = -5.9f, WAIT_Z = 4.2f, GATE_Z = 7.0f, QUEUE_Z = 14.5f;
constexpr float SEAT_DROP = 4.66f;   // the chairs' seats below the rope: knee height over the loading mat
}

struct ChairTerminalParams {
  double x = 0, y = 0, z = 0, yaw = 0;
  bool top = false;
  float side = 2.6f, ropeY = 5.2f;
  double hutX = 0, hutZ = 0, hutYaw = 0;   // (world; its front +z faces the line)
  std::string name, place;
  bool ownPod = true, ownHut = true;   // (false: a modelled station / hut, public/models/lift/, stands there instead)
  float hutFloor = 0;                  // (out) the hut's floor over p.y
};
std::shared_ptr<Model> buildChairTerminal(gfx::Device& dev, World& world, const FontSet& fonts, ChairTerminalParams& p);
std::shared_ptr<Model> buildBullwheel(gfx::Device& dev, float r);        // turning, its rim at the origin's height
constexpr double TOWER_SEG = 6;
std::shared_ptr<Model> buildLiftTower(gfx::Device& dev, float side, bool gondola);   // the head: origin at the rope's height
std::shared_ptr<Model> buildTowerPole(gfx::Device& dev, bool gondola);               // one length of pole with its ladder, TOWER_SEG down from the origin
std::shared_ptr<Model> buildTowerFoot(gfx::Device& dev, bool gondola);
std::shared_ptr<Model> buildChair(gfx::Device& dev);                      // origin at the grip, facing +z
std::shared_ptr<Model> buildChairBar(gfx::Device& dev);                   // origin at its hinge: down (closed)
extern const vec3 CHAIR_BAR_HINGE;
std::shared_ptr<Model> buildCabin(gfx::Device& dev, const FontSet& fonts);
std::shared_ptr<Model> buildCabinDoor(gfx::Device& dev, int which);       // -1 / +1: the half towards -z / +z, in the cabin's frame

} // namespace sl
