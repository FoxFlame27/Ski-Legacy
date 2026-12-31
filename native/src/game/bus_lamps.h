#pragma once
// (Dec 31 2026, the user: "make it so the bus has headlights too during the night", "and back lights", "and indicates when
// overtakes") The ski buses' lamps, on the round lenses their model has: headlights that light the road and position lamps,
// red tail lamps that go bright as it brakes, and amber indicators at the front, the side and the rear.
#include "core/math.h"
#include "engine/model.h"
#include <memory>
#include <vector>

namespace sl {

class Renderer;
class VehicleDraw;
struct Camera;

/// one bus: its frame, and what is lit on it just now (left / right: the indicator in its lit half)
struct BusLamp { glm::dmat4 M{1}; bool lights = false, brake = false, on = true, left = false, right = false, mine = false; };

class BusLamps {
public:
  void init(gfx::Device& dev);
  void submit(Renderer& r, VehicleDraw& vd, const Camera& cam, const std::vector<BusLamp>& buses);

private:
  std::shared_ptr<Model> head_, side_, tail_, turn_[2];   // (turn_: 0 left, 1 right)
};

} // namespace sl
