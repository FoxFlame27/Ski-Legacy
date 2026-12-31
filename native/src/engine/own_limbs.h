// Your own body through your own eyes (engine/model.h Pose::cut): which joints of its skin are arms and which are legs, one
// bit each, sixteen to a number. With your head turned the trunk is cut away whole, arms and legs stay (engine/shaders.h).
// There is only ever one such body: written by the rig (player/skier_rig.cpp), read when it is drawn (engine/renderer.cpp).
#pragma once
#include "core/math.h"

namespace sl {
struct OwnLimbs {
  vec4 arms{0}, legs{0};
  vec4 shoulder[2] = {vec4(0), vec4(0)}, along[2] = {vec4(0, -1, 0, 0), vec4(0, -1, 0, 0)};   // (each arm's shoulder in the pose's own space, and the way down to its elbow)
};
inline OwnLimbs ownLimbs;
} // namespace sl
