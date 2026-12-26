// You at the wheel, seen through your own eyes: the arms of your jacket, gloves that hold the rim, your lap and legs in
// the seat. A body of its own for this one view (public/models/drive_*.glb, sculpted by tools/gear/driver_body.py): the
// skier's body, bent into a car seat, filled the picture with its chest, tore at the hip and held its hands in the air.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include "player/car_seat.h"
#include <memory>
#include <string>

namespace sl {
class AssetManager;
class Renderer;
namespace gfx { class Device; }

class CabinDriver {
public:
  bool load(gfx::Device& dev, AssetManager& assets);
  bool loaded() const { return tried_; }
  bool ok() const { return glove_[0] && glove_[1] && body_; }
  /// linear colours: the jacket, the trousers, the gloves
  void setColours(const vec3& jacket, const vec3& trousers, const vec3& glove);
  /// g: the car's frame, turn: the steering wheel's angle about its column (as drawn)
  void pose(double dt, const glm::dmat4& g, const CarTemplate& t, double turn, double lat);
  void submit(Renderer& r, bool inside) const;

private:
  bool tried_ = false, set_ = false, shown_ = false;
  std::shared_ptr<Model> glove_[2], body_;
  std::shared_ptr<CabinShape> shape_;   // (the cabin round it, with the place of its hips)
  std::string car_;
  glm::dmat4 g_{1}, gloveM_[2] = {glm::dmat4(1), glm::dmat4(1)};
  double phi_[2] = {0, 0}, alpha_[2] = {0, 0};
  Pose pose_;
};

} // namespace sl
