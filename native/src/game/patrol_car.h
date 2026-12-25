// The patrol car in pieces: its driver's door opens on its hinges and its wheels turn and steer. The pieces are cut out
// of the estate's own mesh (the door's panel, glass, trim, handle and mirror; each wheel), so shut and standing still
// it is the very same car. Its lamps: the blue lights in the roof bar's domes with their double flash, throwing their
// light on the snow, the headlamps, the brake lights.
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <memory>

namespace sl {
class Shapes;
class VehicleDraw;

class PatrolModel {
public:
  /// `car`: the whole car with its CPU copy still there; `fit`: model -> car frame (nose +z, wheels on y 0)
  void build(gfx::Device& dev, const std::shared_ptr<Model>& car, const glm::dmat4& fit);
  bool ok() const { return bool(car_); }
  bool hasDoor() const { return bool(door_); }
  /// M: the car's frame in the world; door: rad; spin: the wheels' roll; steer: the front wheels' angle
  void add(VehicleDraw& vd, const glm::dmat4& M, double dist, double door, double spin, double steer) const;
  struct Lamps { bool blue = false, head = false, brake = false; double t = 0; };
  void lamps(Renderer& r, Shapes& sh, const glm::dmat4& M, const dvec3& cam, float night, const Lamps& l) const;
  static constexpr double NEAR = 55;      // (beyond: the far version, whole)
private:
  std::shared_ptr<Model> car_, body_, door_, wheel_[4];
  dvec3 wheelC_[4];
  glm::dmat4 fit_{1};
};

} // namespace sl
