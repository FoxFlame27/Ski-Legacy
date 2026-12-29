// The helicopter as you see it from outside: an H125 with real panes, through which its cockpit shows
// (public/models/heli/body.glb, hub, blade, tail_hub, tail_blades, inside.glb), its rotors turning by their speed.
#pragma once
#include "engine/renderer.h"
#include <memory>

namespace sl {
class AssetManager;

class HeliBody {
public:
  bool load(AssetManager& assets, std::shared_ptr<Model> disc, std::shared_ptr<Model> tailDisc, double discScale);
  bool ok() const { return ok_; }
  /// `rotor`, `tail`: how far they have turned (rad); `rpm` 0 .. 1; `inside`: seen from its own cabin (only its shadow)
  void draw(Renderer& r, const dvec3& pos, const glm::dquat& q, double rotor, double tail, double rpm, double dist, bool inside);
  /// the lamps' places, from the centre of mass: 0 left (red), 1 right (green), 2 the white one in the tail, 3 the
  /// beacon on the fin, 4 the one under the belly, 5, 6 the flashes at the tail plane's tips
  static constexpr int LAMPS = 7;
  static dvec3 lamp(int i);

private:
  std::shared_ptr<Model> body_, inside_, hub_, blade_, tailHub_, tailBlades_, disc_, tailDisc_;
  double discScale_ = 1;
  bool ok_ = false;
};

} // namespace sl
