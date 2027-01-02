#include "player/stick_glove.h"
#include "engine/renderer.h"
#include "player/cabin_driver.h"
#include "player/fp_hands.h"
#include "player/skier_rig.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace sl {
namespace {
// tools/gear/drive_glove.py: the wrist in the glove's frame and the way the forearm leaves it (player/cabin_driver.cpp)
const dvec3 G_ARM = glm::normalize(dvec3(0.247, -0.173, -0.953)), G_WRIST = dvec3(0.0653, -0.0175, -0.0614) + G_ARM * 0.012;
struct Own { std::shared_ptr<Model> glove[3]; };   // (RigModel::gloves: the three in one character's colour)
} // namespace

StickGrip stickGrip(const dvec3& sh, const dvec3& at, const dvec3& up, const dvec3& ahead, double ua, double fa, const dvec3& pole) {
  const dvec3 y = glm::normalize(up), z = glm::normalize(ahead - y * glm::dot(ahead, y));
  const glm::dmat3 B(glm::cross(y, z), y, z);
  // (turned about the stick until the forearm runs on from the hand to where the elbow hangs)
  auto hand = [&](double a) { return glm::dmat3(glm::rotate(glm::dmat4(1), a, y)) * B; };
  auto off = [&](double a) {
    const glm::dmat3 Q = hand(a);
    const dvec3 w = at + Q * G_WRIST;
    dvec3 d = w - sh;
    const double L = std::clamp(glm::length(d), std::fabs(ua - fa) + 1e-3, ua + fa - 1e-3);
    d = glm::normalize(d);
    const double x = (ua * ua + L * L - fa * fa) / (2 * ua * L);
    const dvec3 p = glm::normalize(pole - d * glm::dot(pole, d)), e = sh + d * (ua * x) + p * (ua * std::sqrt(std::max(0.0, 1 - x * x)));
    return 1 - glm::dot(glm::normalize(e - w), Q * G_ARM) + 0.10 * a * a;
  };
  constexpr int N = 12;
  constexpr double STEP = 0.9 / N;
  double v[2 * N + 1];
  int best = 0;
  for (int k = 0; k <= 2 * N; k++) { v[k] = off((k - N) * STEP); if (v[k] < v[best]) best = k; }
  double a = (best - N) * STEP;
  if (best > 0 && best < 2 * N) {   // (between two steps: it never jumps)
    const double l = v[best - 1], c = v[best], r = v[best + 1], den = l - 2 * c + r;
    if (den > 1e-9) a += std::clamp(0.5 * (l - r) / den, -0.5, 0.5) * STEP;
  }
  StickGrip g;
  g.q = hand(a);
  g.wrist = at + g.q * G_WRIST;
  return g;
}

dvec3 stickFromWrist(const dvec3& wrist, const glm::dmat3& q) { return wrist - q * G_WRIST; }

StickGlove& StickGlove::shared() { static StickGlove g; return g; }

void StickGlove::take(const CabinDriver& from) { for (int k = 0; k < 3; k++) glove_[k] = from.stickGlove(k); }

void StickGlove::prepare(const RigModel& m) const {
  if (!ok() || m.gloves) return;
  auto own = std::make_shared<Own>();
  vec3 c = vec3(0.024f, 0.028f, 0.035f);
  fpRigColour(m, m.b[RigModel::lHand], c);
  for (int k = 0; k < 3; k++) {
    if (!glove_[k]) continue;
    own->glove[k] = std::make_shared<Model>(*glove_[k]);
    for (Material& q : own->glove[k]->materials) {
      q.shading = 7; q.cabin = nullptr;
      if (q.name == "glove") q.baseColor = vec4(glm::clamp(c / 0.62f, vec3(0.02f), vec3(0.9f)), 1);   // (its picture holds the leather at 0.62)
    }
  }
  m.gloves = own;
}

bool StickGlove::submit(Renderer& r, const SkierRig& rig, const RigModel& m, const Model& body, const dvec3& o, const mat4& B, const Pose& pose, bool shadow, bool visible) const {
  three::V3 at; glm::dmat3 q;
  if (!m.gloves || !rig.stickHand(at, q) || body.skins.empty()) return false;
  const Skin& sk = body.skins[0];
  const int hand = m.b[RigModel::lHand];
  size_t k = sk.joints.size();
  for (size_t j = 0; j < sk.joints.size(); j++) if (sk.joints[j] == hand) k = j;
  if (k >= pose.joints.size()) return false;
  static Pose bare;   // (drawn at once: the renderer copies the joints)
  bare = pose;
  const vec3 c(pose.joints[k] * glm::inverse(sk.inverseBind[k])[3]);
  const mat4 F = glm::translate(mat4(1), c) * glm::scale(mat4(1), vec3(0.002f)) * glm::translate(mat4(1), -c);
  const auto& low = m.below[size_t(hand)];
  for (size_t j = 0; j < sk.joints.size() && j < pose.joints.size(); j++)
    if (j == k || std::find(low.begin(), low.end(), sk.joints[j]) != low.end()) bare.joints[j] = F * pose.joints[j];
  r.submitModel(body, o, B, &bare, shadow, 0, visible);
  const double shut = rig.shutHand(0);
  const auto& own = static_cast<const Own*>(m.gloves.get())->glove;
  const Model* g = (shut < 0.30 && own[2] ? own[2] : shut < 0.75 && own[1] ? own[1] : own[0]).get();
  if (g) r.submitModel(*g, o, mat4(glm::translate(glm::dmat4(1), dvec3(at) - o) * glm::dmat4(q)), nullptr, shadow, 0, visible);
  return true;
}

} // namespace sl
