// The lifts' own models, built here: the chairlift terminals (a long rounded pod on navy columns over the bullwheel, the
// tyre row, the queue with its rope posts and gates, the WAIT / LOAD boards and the loading mat),
// the tubular towers with their cross-arm and sheave trains, the four-seat chairs with their safety bar, and the
// gondola cabins with sliding doors.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {
namespace gfx { class Device; }
class World;
class AssetManager;
struct FontSet;

namespace liftgeo {
// a terminal's own frame: origin on the ground under the bullwheel, +z down the line (away from the terminal), the
// chairs that leave it at x = -side. The loading spot, the waiting line and the queue's mouth:
constexpr float LOAD_Z = 2.4f, WAIT_X = -5.9f, WAIT_Z = 4.2f, GATE_Z = 7.0f, QUEUE_Z = 14.5f;
constexpr float SEAT_DROP = 4.66f;   // the chairs' seats below the rope: knee height over the loading mat
// the chair's safety bar when it is down: how far ahead of a rider's seat and above it its tube is
// (over the thighs, in the arms' reach)
// (the two lanes under the station's roof; the nets in front of it run out to MOUTH_Z)
constexpr double LANES[2] = {-7.7, -5.5};
constexpr double NET_MID = -6.8, NET_L = -9.5, NET_R = -4.1, MOUTH_Z = 23.4, NET_MID_END = 21.6;
constexpr double BAR_AHEAD = 0.46, BAR_UP = 0.46;
}

/// a piece of a lift's boarding place, public/models/lift/<name>.glb (cpu: its points kept, for drape)
std::shared_ptr<Model> boardingPart(AssetManager& assets, const char* name, bool cpu);
/// a copy of a model whose points go up and down with the ground they stand on (nets and posts on a slope)
std::shared_ptr<Model> drape(gfx::Device& dev, const std::shared_ptr<Model>& m, const std::function<float(float, float)>& rise);
/// the lettered board over a lane: number on red, the lift's name, what it is; its middle, the way it faces, its size
std::shared_ptr<Model> buildNameBoard(gfx::Device& dev, const FontSet& fonts, int number, const std::string& name, const char* kind, const vec3& c, const vec3& n, float w, float h);

struct ChairTerminalParams {
  double x = 0, y = 0, z = 0, yaw = 0;
  bool top = false;
  float side = 2.6f, ropeY = 5.2f;
  std::string name, place;
  int number = 1;
  bool ownPod = true;   // (false: a modelled station, public/models/lift/, stands there instead)
  bool ownLanes = true;   // (false: the modelled roof, gates and mat, lift/cb_*.glb, stand at the bottom: only its name board is lettered here)
};
std::shared_ptr<Model> buildChairTerminal(gfx::Device& dev, World& world, const FontSet& fonts, ChairTerminalParams& p);
/// a gondola's end station: what the model (public/models/lift/gs_*.glb) leaves open: its lettering, the rope round the wheel
std::shared_ptr<Model> buildGondolaTerminal(gfx::Device& dev, const FontSet& fonts, const std::string& name, const std::string& place, bool top);
std::shared_ptr<Model> buildHaulRope(gfx::Device& dev, const std::vector<std::vector<vec3>>& runs);   // (lengths of rope, near each other)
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
