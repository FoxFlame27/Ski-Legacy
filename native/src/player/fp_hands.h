// The first-person view model's meshes: a padded ski glove closed round its pole (on foot the same one open and at ease)
// and a jacket sleeve, sculpted by
// tools/gear/fp_glove.py (a left arm; the right one is its mirror image), in your character's glove and jacket colours,
// and the same poles the third person carries. The rig poses them (SkierRig::updateFpView); drawn here.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include "player/cabin_driver.h"
#include "player/skier_rig.h"
#include <memory>

namespace sl {
class AssetManager;
class Renderer;

class FpHands {
public:
  /// loads the glove and the sleeve; false: missing (the poles are still drawn)
  bool load(gfx::Device& dev, AssetManager& assets);
  bool loaded() const { return tried_; }
  bool armsLoaded() const { return bool(arm_[0]); }
  /// the glove's and the sleeve's colour (linear)
  void setColours(const vec3& glove, const vec3& sleeve);
  void submit(Renderer& r, const SkierRig::FpView& v, const RigGear* gear) const;
  /// at the wheel of a car: the arms, lap and legs of its own (set by PlayerSkier::updateFpView)
  CabinDriver driver;
  bool driving = false;
  /// pulled up by a button lift: the same arms on your own body (PlayerSkier::updateFpView poses them)
  CabinDriver arms;
  std::string armsKey;
  std::string driverKey;

private:
  bool tried_ = false;
  std::shared_ptr<Model> src_[3];   // the GLBs (their textures)
  std::shared_ptr<Model> arm_[4];   // left glove, left sleeve, right glove, right sleeve
  std::shared_ptr<Model> open_[2];  // the open hands (null: missing, the closed ones stay)
};

/// skier.js fpRigColour: the main colour of a character's own texture where one bone carries the skin (the commonest
/// colour, linear), false if it has none
bool fpRigColour(const RigModel& rig, int bone, vec3& out);

} // namespace sl
