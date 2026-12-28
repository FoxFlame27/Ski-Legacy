// Where the feet are while someone steps into a cabin or out of it (game/cabin_step.h plans it, SkierRig::stepLayer poses it).
#pragma once
#include "core/math.h"

namespace sl {
struct StepPose {
  double w = 0;                       // (0 .. 1: how much of the body is posed by it)
  dvec3 foot[2]{dvec3(0), dvec3(0)};  // under the ankles, on the ground or in the air (0 left, 1 right)
  double yaw[2]{0, 0}, heel[2]{0, 0}; // where the toes point; the heel lifted (rad, +), the toes (-)
  double lean = 0, look = 0;          // the trunk over the front foot, the eyes down to the step
  double hand = 0; int side = 1;      // a hand on the door post (side 1: the right one)
  dvec3 handAt{0};
};
}  // namespace sl
