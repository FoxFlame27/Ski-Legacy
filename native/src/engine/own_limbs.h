// Your own body through your own eyes (engine/model.h Pose::cut): which joints of its skin are arms and which are legs, one
// bit each, sixteen to a number. With your head turned the trunk is cut away whole, arms and legs stay (engine/shaders.h).
// There is only ever one such body: written by the rig (player/skier_rig.cpp), read when it is drawn (engine/renderer.cpp).
#pragma once
#include "core/math.h"

namespace sl {
struct OwnLimbs {
  vec4 arms{0}, legs{0};
  float legsOnly = 0;   // 1: on skis: the trunk folded away at the waist and no arms (the near hands are drawn for those)
  vec4 coat{0};         // x: where the jacket ends on this body, its height in the pose it was made in (0: not known); y, z: a spot of its picture that is trousers
  vec4 shoulder[2] = {vec4(0), vec4(0)}, along[2] = {vec4(0, -1, 0, 0), vec4(0, -1, 0, 0)};   // (each arm's shoulder in the pose's own space, and the way down to its elbow)
};
inline OwnLimbs ownLimbs;
} // namespace sl
