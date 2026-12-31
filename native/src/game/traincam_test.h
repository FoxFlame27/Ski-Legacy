// (debug: SKI_LEGACY_DEBUG=traincam) both trains ridden with the outside camera, swung to the side now and then: is it ever
// inside the mountain, a tree or a house, is the mountain ever left out while the camera is outside?
#pragma once
#include "core/math.h"
#include <string>
namespace sl {
class Scenery;
class World;
struct Camera;
class TrainCamTest {
public:
  /// each frame once the camera stands
  void see(const Camera& cam, const World& world, const Scenery& scenery, bool underground, const dvec3& train);
  void report(const char* what);
private:
  struct Kind { int n = 0, runs = 0; bool in = false; std::string where; } k_[4];
  int frames_ = 0;
};
}
