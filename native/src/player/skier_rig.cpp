// skier.js SkierRig, ported operation for operation (see skier_rig.h). Comments in quotes are the JS's own.
#include "player/skier_rig.h"
#include "player/stick_glove.h"
#include "engine/own_limbs.h"
#include "world/drag_gear.h"
#include "core/log.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace sl {
using namespace three;

namespace {
const V3 X_AXIS(1, 0, 0), DOWN(0, -1, 0);
constexpr double SKI_LENGTH = 1.68, SKI_MAX_WIDTH = 0.11, POLE_LEN = 1.25;
const char* BONE_NAMES[RigModel::NB] = {"Hips", "Spine02", "Spine01", "Spine", "neck", "Head", "LeftShoulder", "RightShoulder", "LeftArm", "LeftForeArm",
                                        "LeftHand", "RightArm", "RightForeArm", "RightHand", "LeftUpLeg", "LeftLeg", "LeftFoot", "RightUpLeg", "RightLeg", "RightFoot"};
// "Grabs: which hand reaches which ski (0 left, 1 right), where along it (m in front of the boot), outer (+1) or inner
// (-1) edge, how far the knees pull up, extra hip flex, skis pulled back (m), ski pitch (+ tips up) and the shoulder twist"
struct GrabPose { int hand, ski; double along, out, lift, flex, feetF, pitch, twist; };
const GrabPose GRAB_POSES[4] = {
  {1, 0, 0.14, 1, 0.42, 0.42, 0, 0.06, 0.3},          // (none: mute)
  {1, 0, 0.14, 1, 0.42, 0.42, 0, 0.06, 0.3},          // mute
  {1, 1, -0.02, 1, 0.38, 0.36, 0, 0.12, -0.12},       // safety
  {0, 1, 0.12, 1, 0.45, 0.48, -0.14, -0.28, -0.32},   // japan
};
// "Crash poses in the skier's upright frame"
struct FallPose { double hipH, hipF, flex, curl, footH, footF, footW, knee, neck; double g[3], t[3]; };
const FallPose FP_LIE = {0.8, -0.04, 0.42, 0.12, 0.06, 0.24, 0.13, 0.18, -0.05, {0.12, 0.32, 0.36}, {0.3, -0.48, 0.02}};
const FallPose FP_BALL = {0.6, -0.05, 1.05, 0.45, 0.26, 0.2, 0.12, 0.42, -0.35, {0.36, -0.44, -0.02}, {0.36, -0.44, -0.02}};
const FallPose FP_CROUCH = {0.5, -0.1, 0.95, 0.18, 0, 0.05, 0.15, 0.3, 0.25, {0.32, -0.62, 0.3}, {0.32, -0.46, 0.12}};
const FallPose FP_STAND = {0, -0.03, 0.36, 0, 0, 0, 0.13, 0.15, 0.25, {0.3, -0.36, 0.07}, {0.3, -0.36, 0.07}};
FallPose mixPose(const FallPose& a, const FallPose& b, double t) {
  FallPose o;
  o.hipH = a.hipH + (b.hipH - a.hipH) * t; o.hipF = a.hipF + (b.hipF - a.hipF) * t; o.flex = a.flex + (b.flex - a.flex) * t;
  o.curl = a.curl + (b.curl - a.curl) * t; o.footH = a.footH + (b.footH - a.footH) * t; o.footF = a.footF + (b.footF - a.footF) * t;
  o.footW = a.footW + (b.footW - a.footW) * t; o.knee = a.knee + (b.knee - a.knee) * t; o.neck = a.neck + (b.neck - a.neck) * t;
  for (int i = 0; i < 3; i++) { o.g[i] = a.g[i] + (b.g[i] - a.g[i]) * t; o.t[i] = a.t[i] + (b.t[i] - a.t[i]) * t; }
  return o;
}
inline double sgn(double x) { return x > 0 ? 1 : x < 0 ? -1 : 0; }   // Math.sign
} // namespace

// =================================================================== the character's measurements (constructor)
namespace {
// a skeleton walker on the model alone (root at the origin): the rest pose's world matrices
struct RestGraph {
  const Model& m;
  std::vector<M4> W;
  std::vector<V3> t, s; std::vector<Q> r;
  explicit RestGraph(const Model& model) : m(model) {
    size_t n = m.nodes.size();
    t.resize(n); s.resize(n); r.resize(n); W.resize(n);
    for (size_t i = 0; i < n; i++) { t[i] = V3(m.nodes[i].t); s[i] = V3(m.nodes[i].s); r[i] = Q(m.nodes[i].r.w, m.nodes[i].r.x, m.nodes[i].r.y, m.nodes[i].r.z); }
    update();
  }
  void update() {
    for (size_t i = 0; i < m.nodes.size(); i++) {
      M4 L = compose(t[i], r[i], s[i]);
      W[i] = m.nodes[i].parent >= 0 ? W[size_t(m.nodes[i].parent)] * L : L;
    }
  }
  V3 pos(int i) const { return V3(W[size_t(i)][3]); }
};
} // namespace

bool RigModel::build(std::shared_ptr<Model> m, const Model* anims, const std::function<double(double, double, double)>& ground,
                     const std::function<double()>& random) {
  body = std::move(m);
  if (!body || body->skins.empty()) return false;
  name = body->name;
  const Model& md = *body;
  size_t n = md.nodes.size();
  for (int k = 0; k < NB; k++) b[k] = md.findNode(BONE_NAMES[k]);
  for (int k = 0; k < NB; k++) if (b[k] < 0) { SL_WARN("rig %s: no bone %s", name.c_str(), BONE_NAMES[k]); return false; }
  // the bones in three's traversal order (depth first from the roots, children in file order)
  std::vector<uint8_t> isJoint(n, 0);
  for (int j : md.skins[0].joints) isJoint[size_t(j)] = 1;
  bones.clear();
  std::function<void(int)> walk = [&](int i) {
    if (isJoint[size_t(i)]) bones.push_back(i);
    for (int c : md.nodes[size_t(i)].children) walk(c);
  };
  for (int r : md.roots) walk(r);
  below.assign(n, {});
  for (size_t i = 0; i < n; i++) {
    std::function<void(int)> add = [&](int k) { below[i].push_back(k); for (int c : md.nodes[size_t(k)].children) add(c); };
    add(int(i));
  }
  // the skinned primitive (three: the last SkinnedMesh traversed; these rigs have one)
  for (size_t ni = 0; ni < n; ni++) {
    const Node& nd = md.nodes[ni];
    if (nd.mesh < 0 || nd.skin < 0) continue;
    const Mesh& mesh = md.meshes[size_t(nd.mesh)];
    for (size_t p = 0; p < mesh.primitives.size(); p++)
      if (mesh.primitives[p].skinned && mesh.primitives[p].cpuVerts) { skinMesh = nd.mesh; skinPrim = int(p); break; }
  }
  RestGraph R(md);
  auto WP = [&](int k) { return R.pos(b[k]); };
  hipRest = WP(hips);
  ankleH = WP(lFoot).y;
  V3 lUp0 = WP(lUp);
  hipDrop = hipRest.y - lUp0.y;
  legLen = glm::distance(WP(lUp), WP(lLeg)) + glm::distance(WP(lLeg), WP(lFoot));
  thighLen = glm::distance(WP(lUp), WP(lLeg));
  shinLen = legLen - thighLen;
  footRest[0] = decomposeQ(R.W[size_t(b[lFoot])]);
  footRest[1] = decomposeQ(R.W[size_t(b[rFoot])]);
  footRestInv[0] = conj(footRest[0]); footRestInv[1] = conj(footRest[1]);
  headRest = decomposeQ(R.W[size_t(b[head])]); headRestInv = conj(headRest);
  {   // (as seen from the side, degrees)
    static const std::pair<const char*, double> LOOK[] = {{"skier_red", -14}, {"skier_black", -16}, {"skier_orange", -8}, {"skier_purple", -11}, {"skier_green", -6}, {"skier_blue", -3}, {"fan_man", -12}, {"fan_girl", -8}};
    madeLook = -4 / 57.2958;
    for (auto& [n, d] : LOOK) if (name.rfind(n, 0) == 0) madeLook = d / 57.2958;
    if (md.findNode("own_rig") >= 0) { madeLook = 0; toe[0] = md.findNode("LeftToeBase"); toe[1] = md.findNode("RightToeBase"); }   // (our own people look straight ahead)
  }
  shoulderW = glm::distance(WP(lArm), WP(rArm));
  armLen = glm::distance(WP(lArm), WP(lFore)) + glm::distance(WP(lFore), WP(lHand));
  hipWidth = std::fabs(WP(lUp).x - WP(rUp).x);
  upLegDrop = hipRest.y - WP(lUp).y;
  footFwd = WP(lFoot).z - WP(lUp).z;
  {
    V3 sh = WP(lArm), el = WP(lFore);
    armRaise = std::atan2(el.y - sh.y + glm::distance(sh, el), glm::distance(sh, el));
    V3 s0 = WP(spine0), nk = WP(neck);
    postureFix = std::atan2(s0.z - nk.z, nk.y - s0.y) + 0.06;
  }
  // skinned vertices at the bind pose (bindVertex: bone.matrixWorld * boneInverse * bindMatrix, bindMatrix = I)
  const Skin& sk = md.skins[0];
  std::vector<M4> B(sk.joints.size());
  for (size_t j = 0; j < sk.joints.size(); j++) B[j] = R.W[size_t(sk.joints[j])] * glm::dmat4(sk.inverseBind[j]);
  const std::vector<float>* V = nullptr;
  if (skinPrim >= 0) V = md.meshes[size_t(skinMesh)].primitives[size_t(skinPrim)].cpuVerts.get();
  size_t nv = V ? V->size() / 16 : 0;
  auto jointOf = [&](int node) { for (size_t j = 0; j < sk.joints.size(); j++) if (sk.joints[j] == node) return int(j); return -1; };
  auto bindVertex = [&](size_t i, const std::vector<M4>& Bm) {
    const float* q = &(*V)[i * 16];
    V3 v(q[0], q[1], q[2]), o(0);
    for (int k = 0; k < 4; k++) { double w = q[12 + k]; if (w) o += mulPoint(Bm[size_t(q[8 + k])], v) * w; }
    return o;
  };
  // measureHand: the hand's shape (fingers' direction, palm normal) in hand-bone space
  for (int h = 0; h < 2; h++) {
    int hb = b[h == 0 ? lHand : rHand], bi = jointOf(hb);
    if (!V || bi < 0) continue;
    std::vector<V3> pts;
    for (size_t i = 0; i < nv; i++) {
      const float* q = &(*V)[i * 16];
      double w = 0;
      for (int k = 0; k < 4; k++) if (int(q[8 + k]) == bi) w += q[12 + k];
      if (w > 0.6) pts.push_back(bindVertex(i, B));
    }
    if (pts.size() < 20) continue;
    V3 joint = R.pos(hb), c(0);
    for (auto& p : pts) c += p;
    c /= double(pts.size());
    double cov[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    for (auto& p : pts) { double d[3] = {p.x - c.x, p.y - c.y, p.z - c.z}; for (int r = 0; r < 3; r++) for (int k = 0; k < 3; k++) cov[r][k] += d[r] * d[k]; }
    V3 ev[3];
    eigen3(cov, ev);
    V3 normal = ev[2];
    if (normal.z < 0) normal = -normal;
    V3 dir = normalize(c - joint);
    Q inv = conj(decomposeQ(R.W[size_t(hb)]));
    hand[h].ok = true; hand[h].dir = applyQ(dir, inv); hand[h].normal = applyQ(normal, inv);
    // (people with finger joints: which way the hand points and where its palm is, from those joints. The few vertices that
    // hang on the hand joint alone are the back of the glove: measured from them a palm faced up on one skier, down on another)
    const std::string side = h == 0 ? "Left" : "Right";
    auto knuckle = [&](const char* f, int k) { return md.findNode((side + "Hand" + f + std::to_string(k)).c_str()); };
    const int i1 = knuckle("Index", 1), i2 = knuckle("Index", 2), i3 = knuckle("Index", 3), t1 = knuckle("Thumb", 1), t2 = knuckle("Thumb", 2), t3 = knuckle("Thumb", 3);
    fingers[h].clear();
    if (i1 < 0 || i2 < 0 || i3 < 0) continue;
    const V3 d = normalize(R.pos(i3) - joint), th = t3 >= 0 ? R.pos(t3) - joint : V3(0, 0, 1);
    const V3 t = normalize(th - d * glm::dot(th, d)), n = glm::cross(d, t) * (h == 0 ? 1.0 : -1.0);
    hand[h].dir = applyQ(d, inv); hand[h].normal = applyQ(n, inv);
    auto turn = [&](int node, const V3& axis, double deg) {
      if (node < 0) return;
      const Q open = R.r[size_t(node)], up = decomposeQ(R.W[size_t(md.nodes[size_t(node)].parent)]);
      fingers[h].push_back({node, open, mul(mul(mul(conj(up), axisAngle(axis, deg / 57.2958)), up), open)});
    };
    const bool shortF = glm::distance(R.pos(i1), joint) > 0.09;   // (joints from the middle of the fingers on)
    turn(i1, glm::cross(d, n), shortF ? 80 : 60); turn(i2, glm::cross(d, n), shortF ? 72 : 80); turn(i3, glm::cross(d, n), shortF ? 30 : 45);
    turn(t1, glm::cross(t, n), 35); turn(t2, glm::cross(d, -t), 30); turn(t3, glm::cross(d, -t), 35);
  }
  // measureHips: hip / jacket half-width at bind pose
  hipHalfW = 0.17; backDepth = 0.2; seatDepth = 0.2;
  if (V) {
    std::vector<uint8_t> pel(sk.joints.size(), 0);
    for (int k : {hips, lUp, rUp, spine0}) { int j = jointOf(b[k]); if (j >= 0) pel[size_t(j)] = 1; }
    double wide = 0;
    for (size_t i = 0; i < nv; i++) {
      const float* q = &(*V)[i * 16];
      double wp = 0;
      for (int k = 0; k < 4; k++) if (pel[size_t(q[8 + k])]) wp += q[12 + k];
      if (wp < 0.5) continue;
      V3 v = bindVertex(i, B);
      if (v.y > hipRest.y - 0.28 && v.y < hipRest.y + 0.08) wide = std::max(wide, std::fabs(v.x - hipRest.x));
    }
    if (wide > 0.08) hipHalfW = std::min(0.3, wide);
    // (where the legs meet: the lowest cloth in the middle, under the hip joints)
    const double jy = (R.pos(b[lUp]).y + R.pos(b[rUp]).y) * 0.5;
    double low = jy;
    for (size_t i = 0; i < nv; i++) { const V3 v = bindVertex(i, B); if (std::fabs(v.x - hipRest.x) < 0.022 && v.y > jy - 0.30 && v.y < low && std::fabs(v.z - hipRest.z) < 0.16) low = v.y; }
    crotch = std::clamp(jy - low, 0.08, 0.27);
    double thick = 0; int seen = 0;
    for (int k : {0, 1}) {
      const int j = jointOf(b[k ? rUp : lUp]); if (j < 0) continue;
      const V3 h = R.pos(b[k ? rUp : lUp]), kn = R.pos(b[k ? rLeg : lLeg]);
      for (size_t i = 0; i < nv; i++) {
        const float* q = &(*V)[i * 16];
        double w = 0;
        for (int m = 0; m < 4; m++) if (int(q[8 + m]) == j) w += q[12 + m];
        if (w < 0.5) continue;
        const V3 v = bindVertex(i, B);
        const double t = (v.y - h.y) / std::min(-0.05, kn.y - h.y);
        if (t > 0.4 && t < 0.7) { thick = std::max(thick, h.z + (kn.z - h.z) * t - v.z); seen++; }
      }
    }
    if (seen > 8) thighBack = std::clamp(thick, 0.06, 0.14);
  }
  // clips (setupClips): root motion stripped, each cycle's natural speed measured
  hasClips = false;
  if (anims) {
    const char* want[3] = {"idle", "walk", "run"};
    for (int k = 0; k < 3; k++) {
      const AnimClip* src = nullptr;
      for (const AnimClip& c : anims->clips) {
        std::string lo = c.name;
        for (auto& ch : lo) ch = char(std::tolower(unsigned(ch)));
        bool ok = k == 0 ? lo.rfind("idle", 0) == 0 : lo.find(want[k]) != std::string::npos;
        if (ok) { src = &c; break; }   // (Array.find: the first)
      }
      if (!src) continue;
      Clip& C = clips[k];
      C.clip = *src;
      C.ok = true;
      // (the Mixamo clips' first key sits one frame in: the cycle runs from its first key to its last, which are the same
      // pose; left as it was, every lap held that pose for a frame's worth and the stride hitched)
      double t0 = 1e9;
      for (auto& ch : C.clip.channels) if (!ch.times.empty()) t0 = std::min(t0, double(ch.times.front()));
      if (t0 > 0 && t0 < 0.1) for (auto& ch : C.clip.channels) for (float& t : ch.times) t = float(std::max(0.0, double(t) - t0));
      double dur = 0;
      for (auto& ch : C.clip.channels) if (!ch.times.empty()) dur = std::max(dur, double(ch.times.back()));
      C.clip.duration = float(dur);
      double speed = 0;
      for (auto& ch : C.clip.channels) {
        if (ch.path != AnimChannel::Path::T || ch.node.size() < 4 || ch.node.compare(ch.node.size() - 4, 4, "Hips") != 0) continue;
        auto& v = ch.values;
        size_t nk = v.size() / 3;
        speed = std::hypot(double(v[(nk - 1) * 3]) - v[0], double(v[(nk - 1) * 3 + 2]) - v[2]) * 0.01 / dur;
        float x0 = v[0], z0 = v[2];
        for (size_t i = 0; i < v.size(); i += 3) { v[i] = x0; v[i + 2] = z0; }
      }
      if (speed < 0.3) speed = k == 2 ? 3.6 : 1.3;
      C.speed = speed;
      C.node = bindClip(md, C.clip);
    }
    hasClips = clips[0].ok && clips[1].ok;
    // (the jump on foot: the body's motion only; the height comes from the jump itself, so the hips stay at their first key)
    for (const AnimClip& c : anims->clips) {
      std::string lo = c.name;
      for (auto& ch : lo) ch = char(std::tolower(unsigned(ch)));
      if (lo.find("jump") == std::string::npos) continue;
      jump.clip = c;
      double dur = 0;
      for (auto& ch : jump.clip.channels) if (!ch.times.empty()) dur = std::max(dur, double(ch.times.back()));
      jump.clip.duration = float(dur);
      for (auto& ch : jump.clip.channels) {
        if (ch.path != AnimChannel::Path::T) continue;
        auto& v = ch.values;
        for (size_t i = 3; i + 2 < v.size(); i += 3) { v[i] = v[0]; v[i + 1] = v[1]; v[i + 2] = v[2]; }
      }
      jump.node = bindClip(md, jump.clip);
      jump.ok = hasClips && dur > 0.5;
      break;
    }
    if (!hasClips) for (auto& c : clips) c.ok = false;
    // (clips that walk on the spot carry no root motion to measure: the speed the walk covers ground at is the speed its
    // planted feet travel back under the body. Played at any other speed the feet slide over the ground.)
    if (hasClips) {
      auto self = std::shared_ptr<RigModel>(this, [](RigModel*) {});
      SkierRig rig;
      rig.random = random;
      rig.init(self, nullptr, false, false, [&](double x, double z, double y) { return ground(x, z, y); });
      for (int k = 1; k <= 2; k++) {
        if (!clips[k].ok || clips[k].clip.duration <= 0) continue;
        const int N = 96;
        const double dur = clips[k].clip.duration;
        std::vector<V3> P[2];
        V3 armDir[2] = {V3(0), V3(0)}, foreDir[2] = {V3(0), V3(0)};
        for (int i = 0; i <= N; i++) {
          rig.resetPose();
          for (auto& a : rig.actions_) { a.weight = a.clip == k ? 1 : 0; a.time = dur * i / N; a.timeScale = 0; }
          rig.mixerUpdate(0);
          P[0].push_back(rig.wpos(b[lFoot])); P[1].push_back(rig.wpos(b[rFoot]));
          if (i < N) for (int sd = 0; sd < 2; sd++) {
            const V3 sh = rig.wpos(b[sd == 0 ? lArm : rArm]), el = rig.wpos(b[sd == 0 ? lFore : rFore]), ha = rig.wpos(b[sd == 0 ? lHand : rHand]);
            armDir[sd] = armDir[sd] + normalize(el - sh); foreDir[sd] = foreDir[sd] + normalize(ha - el);
          }
        }
        // the arms: where the upper arm and the forearm each point on average over the cycle, turned to where they
        // point on the characters whose clips came out right (orange, red) - a walker's upper arm down beside the
        // body, the forearm down and a little forward; a runner's elbow back, the forearm forward. The swing about
        // those lines stays the clip's.
        for (int sd = 0; sd < 2; sd++) {
          if (lengthSq(armDir[sd]) < 1e-6 || lengthSq(foreDir[sd]) < 1e-6 || dur >= 2) continue;   // (one cycle, as Mixamo's)
          const double sx = rig.wpos(b[sd == 0 ? lArm : rArm]).x >= rig.wpos(b[hips]).x ? 1 : -1;
          auto turn = [](const V3& m, const V3& want, Q& q) {   // (the rotation m -> want; up to 6 degrees off are a walker's own, from 20 all of it)
            const V3 ax = glm::cross(m, want);
            const double sn = std::sqrt(lengthSq(ax)), ang = std::atan2(sn, glm::dot(m, want));
            q = Q(1, 0, 0, 0);
            if (sn < 1e-6 || ang < 0.1) return V3(0);
            const double a = std::min(1.5, ang * smoothstep(ang, 0.1, 0.35));
            q = axisAngle(ax * (1 / sn), a);
            return ax * (a / sn);
          };
          const V3 m = normalize(armDir[sd]);
          Q q1, q2;
          clipArms[k][sd] = turn(m, normalize(k == 1 ? V3(sx * 0.2, -0.97, -0.1) : V3(sx * 0.3, -0.72, -0.62)), q1);
          const V3 f = applyQ(normalize(foreDir[sd]), q1);
          clipFores[k][sd] = turn(f, normalize(k == 1 ? V3(-sx * 0.12, -0.9, 0.4) : V3(-sx * 0.12, -0.65, 0.75)), q2);
          SL_INFO("rig %s: %s clip's %s arm points (%.2f, %.2f, %.2f), its forearm (%.2f, %.2f, %.2f): turned %.0f and %.0f deg", name.c_str(), k == 1 ? "walk" : "run", sd == 0 ? "l" : "r", m.x, m.y, m.z, f.x, f.y, f.z,
                  std::sqrt(lengthSq(clipArms[k][sd])) * 57.2958, std::sqrt(lengthSq(clipFores[k][sd])) * 57.2958);
        }
        double sum = 0; int n = 0;
        for (auto& F : P) {
          double lo = 1e9, hi = -1e9;
          for (auto& q : F) { lo = std::min(lo, q.y); hi = std::max(hi, q.y); }
          const double thr = lo + std::max(0.012, (hi - lo) * 0.12);
          for (int i = 0; i < N; i++) if (F[size_t(i)].y < thr && F[size_t(i) + 1].y < thr) { sum += (F[size_t(i)].z - F[size_t(i) + 1].z) / (dur / N); n++; }
        }
        const double feet = n > 4 ? sum / n : 0;
        SL_INFO("rig %s: %s clip %.2f s, root motion %.2f m/s, planted feet %.2f m/s", name.c_str(), k == 1 ? "walk" : "run", dur, clips[k].speed, feet);
        if (feet > 0.6 && feet < 8 && dur < 2) clips[k].speed = feet;   // (one cycle, as Mixamo's: a longer clip keeps its speed)
      }
    }
  }
  // measureCarry: the jacket's back where carried skis rest, on the relaxed standing pose (a rig poses it)
  if (V) {
    auto self = std::shared_ptr<RigModel>(this, [](RigModel*) {});
    SkierRig rig;
    rig.random = random;
    rig.init(self, nullptr, false, false, [&](double x, double z, double y) { return ground(x, z, y); });
    rig.resetPose();
    RigState st;
    st.mode = RigMode::Idle;
    rig.poseFootClassic(0, st, V3(0, 0, 1), V3(-1, 0, 0));
    std::vector<M4> Bp(sk.joints.size());
    for (size_t j = 0; j < sk.joints.size(); j++) Bp[j] = rig.W(sk.joints[j]) * glm::dmat4(sk.inverseBind[j]);
    V3 fwd(0, 0, 1);
    V3 chest = rig.wpos(b[spine2]), hp = rig.wpos(b[hips]), neckP = rig.wpos(b[neck]), lowP = rig.wpos(b[spine0]);
    V3 up = normalize(neckP - lowP);
    V3 bk = normalize(-fwd + up * glm::dot(fwd, up));
    V3 side = normalize(glm::cross(up, bk));
    double uLow = glm::dot(lowP - chest, up) - 0.05, uTop = glm::dot(neckP - chest, up) + 0.05;
    std::vector<uint8_t> upper(sk.joints.size(), 0), pel(sk.joints.size(), 0);
    for (int k : {spine0, spine1, spine2, neck, lSh, rSh, lArm, rArm, head}) { int j = jointOf(b[k]); if (j >= 0) upper[size_t(j)] = 1; }
    for (int k : {hips, lUp, rUp, spine0}) { int j = jointOf(b[k]); if (j >= 0) pel[size_t(j)] = 1; }
    double back = 0, seat = 0;
    for (size_t i = 0; i < nv; i++) {
      const float* q = &(*V)[i * 16];
      double wu = 0, wp = 0;
      for (int k = 0; k < 4; k++) { size_t bi = size_t(q[8 + k]); double w = q[12 + k]; if (upper[bi]) wu += w; if (pel[bi]) wp += w; }
      if (wu < 0.3 && wp < 0.5) continue;
      V3 acc = bindVertex(i, Bp);
      if (wu >= 0.3) {
        V3 t = acc - chest;
        double u = glm::dot(t, up);
        if (u > uLow && u < uTop && std::fabs(glm::dot(t, side)) < 0.14) back = std::max(back, glm::dot(t, bk));
      }
      if (wp >= 0.5 && acc.y > hp.y - 0.3 && acc.y < hp.y + 0.08) {
        V3 t = acc - hp;
        if (std::fabs(glm::dot(t, side)) < 0.14) seat = std::max(seat, glm::dot(t, bk));
      }
    }
    if (back > 0.05) backDepth = std::min(0.42, back);
    if (seat > 0.05) seatDepth = std::min(0.42, seat);
  }
  return true;
}

// =================================================================== skis and poles (makeSki / makePole)
void RigGear::build(std::shared_ptr<Model> s, std::shared_ptr<Model> p) {
  ski = std::move(s); pole = std::move(p);
  if (ski) {
    // orientedSkiTemplate: the first mesh, in the file's frame (+X the length, +Y up), the tip the end that curls up more
    int mn = -1;
    for (size_t i = 0; i < ski->nodes.size() && mn < 0; i++) if (ski->nodes[i].mesh >= 0) mn = int(i);
    if (mn >= 0) {
      RestGraph R(*ski);
      M4 meshW = R.W[size_t(mn)];
      // the geometry's vertices (CPU copy) through the steps of fileFrameSki
      std::vector<V3> P;
      for (auto& pr : ski->meshes[size_t(ski->nodes[size_t(mn)].mesh)].primitives)
        if (pr.cpuVerts) { size_t st = pr.skinned ? 16 : 8; for (size_t v = 0; v + st <= pr.cpuVerts->size(); v += st) P.push_back(mulPoint(meshW, V3((*pr.cpuVerts)[v], (*pr.cpuVerts)[v + 1], (*pr.cpuVerts)[v + 2]))); break; }
      V3 up(0, 1, 0), len(1, 0, 0), wid = normalize(glm::cross(up, len));
      M4 F(1);   // makeBasis(wid, up, len).transpose(): file -> ski frame
      F[0] = glm::dvec4(wid.x, up.x, len.x, 0); F[1] = glm::dvec4(wid.y, up.y, len.y, 0); F[2] = glm::dvec4(wid.z, up.z, len.z, 0);
      auto apply = [&](const M4& m) { for (auto& v : P) v = mulPoint(m, v); };
      auto bbox = [&](V3& lo, V3& hi) { lo = V3(1e30); hi = V3(-1e30); for (auto& v : P) { lo = glm::min(lo, v); hi = glm::max(hi, v); } };
      M4 total = F * meshW;
      apply(F);
      V3 lo, hi;
      bbox(lo, hi);
      double sc = SKI_LENGTH / (hi.z - lo.z);
      M4 S = glm::scale(M4(1), V3(sc));
      apply(S); total = S * total;
      bbox(lo, hi);
      M4 T = glm::translate(M4(1), V3(-(hi.x + lo.x) / 2, 0, -(hi.z + lo.z) / 2));
      apply(T); total = T * total;
      double wide = hi.x - lo.x;   // (the bounding box before the centring: same width)
      if (wide > SKI_MAX_WIDTH) { M4 Sw = glm::scale(M4(1), V3(SKI_MAX_WIDTH / wide, 1, 1)); apply(Sw); total = Sw * total; }
      double h = SKI_LENGTH / 2, base = 1e30, tipUp = -1e30, tailUp = -1e30;
      for (auto& v : P) { double az = std::fabs(v.z) / h; if (az > 0.2 && az < 0.6) base = std::min(base, v.y); }
      if (base > 1e29) { bbox(lo, hi); base = lo.y; }
      M4 Tb = glm::translate(M4(1), V3(0, -base, 0));
      apply(Tb); total = Tb * total;
      for (auto& v : P) { double u = v.z / h; if (u > 0.93) tipUp = std::max(tipUp, v.y); else if (u < -0.93) tailUp = std::max(tailUp, v.y); }
      if (tailUp > tipUp * 1.15 + 0.004) { M4 Ry = glm::rotate(M4(1), PI, V3(0, 1, 0)); total = Ry * total; }
      skiFit = total * glm::inverse(meshW);   // (the renderer applies the node's own global)
      {
        V3 lo2(1e30), hi2(-1e30);
        double tip = -1, tail = -1;
        for (auto& v0 : P) {
          V3 v = (tailUp > tipUp * 1.15 + 0.004) ? V3(-v0.x, v0.y, -v0.z) : v0;
          lo2 = glm::min(lo2, v); hi2 = glm::max(hi2, v);
          if (v.z > 0.8) tip = std::max(tip, v.y);
          if (v.z < -0.8) tail = std::max(tail, v.y);
        }
        SL_INFO("rig skis %s: %.3f x %.3f x %.3f m (y %.4f .. %.4f), tip up %.3f, tail up %.3f", ski->name.c_str(), hi2.x - lo2.x, hi2.y - lo2.y, hi2.z - lo2.z, lo2.y, hi2.y, tip, tail);
      }
    }
  }
  if (pole) {
    // fitModel(gltf, { size: POLE_LEN, axis: 'y' }), then the grip at the origin: m.position.y = -POLE_LEN + 0.08
    RestGraph R(*pole);
    V3 lo(1e30), hi(-1e30);
    for (size_t i = 0; i < pole->nodes.size(); i++) {
      if (pole->nodes[i].mesh < 0) continue;
      for (auto& pr : pole->meshes[size_t(pole->nodes[i].mesh)].primitives)
        for (int c = 0; c < 8; c++) {
          V3 q((c & 1) ? pr.bmax.x : pr.bmin.x, (c & 2) ? pr.bmax.y : pr.bmin.y, (c & 4) ? pr.bmax.z : pr.bmin.z);
          V3 w = mulPoint(R.W[i], q);
          lo = glm::min(lo, w); hi = glm::max(hi, w);
        }
    }
    // (fitModel's group holds the clone centred on x / z, its bottom on y = 0; makePole moves the group down)
    double s = POLE_LEN / (hi.y - lo.y);
    V3 c = (lo + hi) * 0.5 * s;
    poleFit = glm::translate(M4(1), V3(-c.x, -POLE_LEN + 0.08 - lo.y * s, -c.z)) * glm::scale(M4(1), V3(s));
  }
}

// =================================================================== the rig
void SkierRig::init(std::shared_ptr<RigModel> model, std::shared_ptr<RigGear> gear, bool withSkis, bool withPoles, Ground ground) {
  M_ = std::move(model);
  G_ = std::move(gear);
  ground_ = std::move(ground);
  hasSkis_ = withSkis && G_ && G_->ski;
  hasPoles_ = withPoles && G_ && G_->pole;
  const Model& md = *M_->body;
  size_t n = md.nodes.size();
  t_.resize(n); s_.resize(n); r_.resize(n); W_.assign(n, M4(1)); dirty_.assign(n, 1);
  for (size_t i = 0; i < n; i++) { t_[i] = V3(md.nodes[i].t); s_[i] = V3(md.nodes[i].s); r_[i] = Q(md.nodes[i].r.w, md.nodes[i].r.x, md.nodes[i].r.y, md.nodes[i].r.z); }
  snapshot_.assign(n, Snap{Q(1, 0, 0, 0), V3(0)});
  rootPos = V3(0); rootHeading = 0;
  setRoot(rootPos, 0);
  // (the constructor's random phases)
  gait_.phase = rnd(); gait_.move = 0; gait_.run = 0; gait_.t = rnd() * 100;
  idle_.w = 0; idle_.side = 1; idle_.t = 4 + rnd() * 5;
  sk_ = Sk{};
  sk_.t = rnd() * 60;
  mode_ = prevMode_ = Mode::Foot;
  blend_ = 1;
  for (auto& p : plant_) p = Plant{};
  for (auto& a : armS_) a = ArmS{};
  skis[0].visible = skis[1].visible = true;
  poles[0].visible = poles[1].visible = true;
  setupMixer();
}

double SkierRig::rnd01() {
  rngState_ ^= rngState_ << 13; rngState_ ^= rngState_ >> 17; rngState_ ^= rngState_ << 5;
  return double(rngState_ >> 8) / double(1u << 24);
}

void SkierRig::setRoot(const V3& p, double heading) {
  rootPos = p; rootHeading = heading;
  rootQ_ = yaw(heading);
  rootM_ = compose(p, rootQ_, V3(1));
  std::fill(dirty_.begin(), dirty_.end(), uint8_t(1));
}
void SkierRig::setRootQuat(const Q& q) {
  rootQ_ = q;
  rootM_ = compose(rootPos, rootQ_, V3(1));
  std::fill(dirty_.begin(), dirty_.end(), uint8_t(1));
}

void SkierRig::touch(int i) const { for (int k : M_->below[size_t(i)]) dirty_[size_t(k)] = 1; }

M4 SkierRig::W(int i) const {
  if (dirty_[size_t(i)]) {
    int p = M_->body->nodes[size_t(i)].parent;
    M4 L = compose(t_[size_t(i)], r_[size_t(i)], s_[size_t(i)]);
    W_[size_t(i)] = (p >= 0 ? W(p) : rootM_) * L;
    dirty_[size_t(i)] = 0;
  }
  return W_[size_t(i)];
}

void SkierRig::setWorldQuat(int bone, const Q& q) {
  int p = M_->body->nodes[size_t(bone)].parent;
  Q pq = p >= 0 ? wquat(p) : rootQ_;
  setLocalR(bone, mul(conj(pq), q));
}
void SkierRig::rotateWorld(int bone, const V3& axis, double angle) {
  Q q2 = wquat(bone);
  setWorldQuat(bone, mul(axisAngle(axis, angle), q2));
}
void SkierRig::aimBone(int bone, const V3& from, const V3& to, const V3& pivot) {
  V3 u = normalize(from - pivot), w = normalize(to - pivot);
  if (lengthSq(u) < 1e-8 || lengthSq(w) < 1e-8) return;
  Q q = fromUnitVectors(u, w);
  setWorldQuat(bone, mul(q, wquat(bone)));
}
// "Exact two-bone IK: place the middle joint on the circle of valid positions toward `pole`, then aim the upper bone at
// it and the lower bone at the target (minimal-twist rotations)."
void SkierRig::solveTwoBone(int a, int b, int c, const V3& target, const V3& pole) {
  V3 pa = wpos(a), pb = wpos(b), pc = wpos(c);
  double lab = glm::distance(pa, pb), lcb = glm::distance(pb, pc);
  V3 dir = target - pa;
  double dist = clamp(glm::length(dir), std::fabs(lab - lcb) + 1e-3, (lab + lcb) * 0.9995);
  dir = normalize(dir);
  double cosA = clamp((lab * lab + dist * dist - lcb * lcb) / (2 * lab * dist), -1, 1);
  double sinA = std::sqrt(1 - cosA * cosA);
  V3 pp = pole + dir * (-glm::dot(pole, dir));
  if (lengthSq(pp) < 1e-8) pp = V3(0, 0, 1) + dir * (-dir.z);
  pp = normalize(pp);
  V3 knee = pa + dir * (lab * cosA) + pp * (lab * sinA);
  aimBone(a, pb, knee, pa);
  V3 pb2 = wpos(b), pc2 = wpos(c);
  V3 end = pa + dir * dist;
  aimBone(b, pc2, end, pb2);
}

void SkierRig::resetPose() {
  const Model& md = *M_->body;
  for (int i : M_->bones) {
    const Node& nd = md.nodes[size_t(i)];
    t_[size_t(i)] = V3(nd.t); s_[size_t(i)] = V3(nd.s); r_[size_t(i)] = Q(nd.r.w, nd.r.x, nd.r.y, nd.r.z);
  }
  std::fill(dirty_.begin(), dirty_.end(), uint8_t(1));
}

void SkierRig::snapPose() {
  snapNext_ = true;
  fallLift_ = 0; fallLiftV_ = 0;
  airW_ = 0;
  for (auto& p : plant_) p.t = 1;
  sk_.init = false; poleDirOk_ = false; poleShow_[0].own = poleShow_[1].own = -1;
  fj_.init = false; fj_.w = 0;
  headOk_ = false; turnR_ = turnW_ = 0;   // (put down somewhere else: no turning steps on the skis from the way you faced before)
}

void SkierRig::setSkisVisible(bool v) {
  skis[0].visible = skis[1].visible = v;
  poles[0].visible = poles[1].visible = v && !polesHidden;
}

V3 SkierRig::eyeWorld() const { return wpos(M_->b[RigModel::head]) + applyQ(M_->eyeOffset, rootQ_); }

void SkierRig::startPolePlant(int side, const V3& fwd, const V3& right) {
  if (!hasPoles_) return;   // "a skier without poles keeps the hands in the ski stance"
  Plant& p = plant_[side];
  if (p.t < 0.6) return;
  p.t = 0; p.rel = false;
  double s = side == 0 ? 1 : -1;
  double lead = fp_ ? 0.5 : std::min(2.6, 0.5 + sk_.spd * 0.14);
  p.tip = rootPos + fwd * lead + right * (-s * (fp_ ? 0.74 : 0.46));
  p.tip.y = ground(p.tip.x, p.tip.z, rootPos.y + 0.5);
}

// ------------------------------------------------------------------- the mixer (three's AnimationMixer)
void SkierRig::setupMixer() {
  bindings_.clear(); actions_.clear();
  mixerOk_ = M_->hasClips;
  if (!mixerOk_) return;
  clipW_[0] = 0; clipW_[1] = 1; clipW_[2] = 0; clipW_[3] = 0;   // (setupClips: w = k === 'walk' ? 1 : 0)
  for (int k = 0; k < 4; k++) {
    const RigModel::Clip& C = M_->clips[k];
    if (!C.ok) continue;
    Action a;
    a.clip = k;
    a.weight = k == 0 ? 1 : 0;
    for (size_t c = 0; c < C.clip.channels.size(); c++) {
      int node = C.node[c];
      int path = int(C.clip.channels[c].path);
      if (node < 0) { a.bind.push_back(-1); continue; }
      int bi = -1;
      for (size_t q = 0; q < bindings_.size(); q++) if (bindings_[q].node == node && bindings_[q].path == path) bi = int(q);
      if (bi < 0) {
        Binding B;
        B.node = node; B.path = path;
        std::memset(B.buf, 0, sizeof(B.buf));
        double o[4] = {0, 0, 0, 0};
        if (path == int(AnimChannel::Path::R)) { const Q& q = r_[size_t(node)]; o[0] = q.x; o[1] = q.y; o[2] = q.z; o[3] = q.w; }
        else { const V3& v = path == int(AnimChannel::Path::T) ? t_[size_t(node)] : s_[size_t(node)]; o[0] = v.x; o[1] = v.y; o[2] = v.z; }
        for (int r = 1; r <= 3; r++) std::memcpy(B.buf[r], o, sizeof(o));   // saveOriginalState
        bindings_.push_back(B);
        bi = int(bindings_.size()) - 1;
      }
      a.bind.push_back(bi);
    }
    actions_.push_back(std::move(a));
  }
}

void SkierRig::mixerUpdate(double dt) {
  accuIndex_ ^= 1;
  const int acc = 1 + accuIndex_;
  for (Action& a : actions_) {
    const RigModel::Clip& C = M_->clips[a.clip];
    double dur = C.clip.duration;
    double time = a.time + dt * a.timeScale;
    if (dur > 0 && (time >= dur || time < 0)) time -= dur * std::floor(time / dur);
    a.time = time;
    if (!(a.weight > 0)) continue;
    for (size_t c = 0; c < C.clip.channels.size(); c++) {
      int bi = a.bind[c];
      if (bi < 0) continue;
      Binding& B = bindings_[size_t(bi)];
      const AnimChannel& ch = C.clip.channels[c];
      const auto& T = ch.times;
      if (T.empty()) continue;
      const int stride = B.path == int(AnimChannel::Path::R) ? 4 : 3;
      double* in = B.buf[0];
      size_t k1 = size_t(std::upper_bound(T.begin(), T.end(), float(time)) - T.begin());
      // (three's Interpolant searches with the double time: same interval unless the time sits on a key)
      while (k1 > 0 && double(T[k1 - 1]) > time) k1--;
      while (k1 < T.size() && double(T[k1]) <= time) k1++;
      const float* v = ch.values.data();
      if (k1 == 0 || ch.step) { size_t k = k1 == 0 ? 0 : k1 - 1; for (int i = 0; i < stride; i++) in[i] = v[k * size_t(stride) + size_t(i)]; }
      else if (k1 >= T.size()) { size_t k = T.size() - 1; for (int i = 0; i < stride; i++) in[i] = v[k * size_t(stride) + size_t(i)]; }
      else {
        double t0 = T[k1 - 1], t1 = T[k1], alpha = (time - t0) / (t1 - t0);
        if (stride == 4) {
          double a0[4], a1[4];
          for (int i = 0; i < 4; i++) { a0[i] = v[(k1 - 1) * 4 + size_t(i)]; a1[i] = v[k1 * 4 + size_t(i)]; }
          slerpFlat(in, a0, a1, alpha);
        } else {
          double w1 = alpha, w0 = 1 - w1;
          for (int i = 0; i < 3; i++) in[i] = double(v[(k1 - 1) * 3 + size_t(i)]) * w0 + double(v[k1 * 3 + size_t(i)]) * w1;
        }
      }
      // accumulate
      if (B.cum == 0) { for (int i = 0; i < stride; i++) B.buf[acc][i] = in[i]; B.cum = a.weight; }
      else {
        B.cum += a.weight;
        double mix = a.weight / B.cum;
        if (stride == 4) slerpFlat(B.buf[acc], B.buf[acc], in, mix);
        else for (int i = 0; i < 3; i++) B.buf[acc][i] = B.buf[acc][i] * (1 - mix) + in[i] * mix;
      }
    }
  }
  for (Binding& B : bindings_) {
    const int stride = B.path == int(AnimChannel::Path::R) ? 4 : 3;
    double w = B.cum;
    B.cum = 0;
    if (w < 1) {
      double t = 1 - w;
      if (stride == 4) slerpFlat(B.buf[acc], B.buf[acc], B.buf[3], t);
      else for (int i = 0; i < 3; i++) B.buf[acc][i] = B.buf[acc][i] * (1 - t) + B.buf[3][i] * t;
    }
    // (three writes a property only when it changed since the frame before, and there it keeps its value. Here every
    // bone goes back to its rest pose each frame (resetPose): a value that stayed the same must be written all the same,
    // or the bone stands in its rest pose for that frame - the whole body, whenever two frames fell on one key)
    const double* o = B.buf[acc];
    if (stride == 4) r_[size_t(B.node)] = Q(o[3], o[0], o[1], o[2]);
    else if (B.path == int(AnimChannel::Path::T)) t_[size_t(B.node)] = V3(o[0], o[1], o[2]);
    else s_[size_t(B.node)] = V3(o[0], o[1], o[2]);
    touch(B.node);
  }
}

// ------------------------------------------------------------------- update
void SkierRig::update(double dt, const RigState& st) {
  time_ += dt;
  frame_++;
  fx.clear();
  onStick_ = st.mode == RigMode::Ski && (st.tow > 0.02 || st.reach > 0.02);
  const RigModel& R = *M_;
  bool moving = st.speed > 0.35 || (mode_ == Mode::Move && st.speed > 0.15);
  bool onFoot = st.mode == RigMode::Walk || st.mode == RigMode::Idle;
  // (the walk and run of our own, posed from measured gait: poseFootClassic. SKI_LEGACY_CLIPWALK: the models' clips)
  static const bool clipWalk = std::getenv("SKI_LEGACY_CLIPWALK") != nullptr;
  Mode mode = onFoot ? (clipWalk && mixerOk_ && moving ? Mode::Move : Mode::Foot)
                     : st.mode == RigMode::Sit ? Mode::Sit : st.mode == RigMode::Ski ? Mode::Ski : Mode::Fall;
  if (mode != mode_) {
    prevMode_ = mode_;
    mode_ = mode;
    for (int i : R.bones) { snapshot_[size_t(i)].q = r_[size_t(i)]; snapshot_[size_t(i)].p = t_[size_t(i)]; }
    if (hipsBase_.valid) { snapshot_[size_t(R.b[RigModel::hips])].q = hipsBase_.q; snapshot_[size_t(R.b[RigModel::hips])].p = hipsBase_.p; }
    if (mode == Mode::Fall) { fallLift_ = 0; fallLiftV_ = 0; fallFresh_ = true; }
    airW_ = st.air ? 1 : 0;
    blend_ = 0;
    const bool stood = prevMode_ == Mode::Ski || prevMode_ == Mode::Foot || prevMode_ == Mode::Move, stands = mode == Mode::Ski || mode == Mode::Foot || mode == Mode::Move;
    const bool down = mode == Mode::Sit && st.ease && stood, up = prevMode_ == Mode::Sit && ease_.was && stands;
    ease_.t = 1;
    if ((down || up) && glm::length(wpos(R.b[RigModel::hips]) - (down ? st.seat + UP * 0.3 : rootPos + UP * 0.7)) < 1.4) {
      ease_.q.assign(r_.size(), Q(1, 0, 0, 0));
      for (int i : R.bones) ease_.q[size_t(i)] = wquat(i);
      ease_.hips = wpos(R.b[RigModel::hips]);
      for (int i = 0; i < 2; i++) ease_.foot[i] = wpos(R.b[i ? RigModel::rFoot : RigModel::lFoot]);
      ease_.from = down ? st.seat : rootPos; ease_.t = 0; ease_.down = down; blend_ = 1;
    }
  }
  ease_.was = mode == Mode::Sit && st.ease;
  if (snapNext_) { ease_.t = 1; blend_ = 1; snapNext_ = false; upT_ = 1; hadDoll_ = false; }
  if (st.doll) blend_ = 1;   // (the ragdoll starts from the very pose the body had)
  if (hadDoll_ && !st.doll) {   // up off the snow: out of the pose it came to rest in
    wsnap_.q.assign(r_.size(), Q(1, 0, 0, 0));
    for (int i : R.bones) wsnap_.q[size_t(i)] = wquat(i);
    wsnap_.hips = wpos(R.b[RigModel::hips]);
    upT_ = 0;
  }
  hadDoll_ = st.doll;
  if (st.fp >= 0 && bool(st.fp) != fp_) { fp_ = bool(st.fp); bodyVisible = true; }
  bool hideGear = fp_ && st.mode == RigMode::Fall;
  if (hideGear != fpGearHidden_) { fpGearHidden_ = hideGear; gearVisible = !hideGear; bodyVisible = !hideGear; }
  bool benchSit = st.mode == RigMode::Sit && st.hasBench && st.hasSeat;
  if (benchSit && !st.bench.hangs) gearVisible = false;
  else if (benchGearHidden_) gearVisible = !fpGearHidden_;
  benchGearHidden_ = benchSit && !st.bench.hangs;

  V3 fwd(std::sin(st.heading), 0, std::cos(st.heading));
  V3 right = normalize(glm::cross(fwd, UP));
  setRoot(rootPos, st.heading);
  resetPose();
  if (mode == Mode::Move) poseFootClips(dt, st);
  else if (mode == Mode::Foot) poseFootClassic(dt, st, fwd, right);
  else if (mode == Mode::Sit) poseSit(dt, st, fwd, right);
  else if (mode == Mode::Ski) {
    poseSki(dt, st, fwd, right);
    if (st.tow > 0.001) towLayer(st, fwd, right);
    if (st.reach > 0.001) reachLayer(st, fwd, right);
    if (st.change >= 0) changeLayer(st, fwd, right);
  }
  else if (st.doll) poseDoll(st);
  else poseFall(dt, st, fwd, right);
  if (mode == Mode::Foot && st.step.w > 0.001) stepLayer(st, fwd, right);
  if (mode == Mode::Move || mode == Mode::Foot) footJumpLayer(dt, st, fwd, right);   // (the jump on foot)
  else { fj_.w = 0; fj_.init = false; }

  if (blend_ < 1) {
    blend_ = std::min(1.0, blend_ + dt / 0.3);
    double t = blend_ * blend_ * (3 - 2 * blend_);
    for (int i : R.bones) {
      r_[size_t(i)] = three::slerp(snapshot_[size_t(i)].q, r_[size_t(i)], t);
      t_[size_t(i)] = snapshot_[size_t(i)].p + (t_[size_t(i)] - snapshot_[size_t(i)].p) * t;
    }
    std::fill(dirty_.begin(), dirty_.end(), uint8_t(1));
  }
  if (ease_.t < 1) easeSeat(dt, st, fwd, right);
  s_[size_t(R.b[RigModel::head])] = V3(headHidden_ && !cutsHead() ? 0.001 : 1);
  if (R.b[RigModel::neck] >= 0) s_[size_t(R.b[RigModel::neck])] = V3(1);   // (placeDriver folds it away)
  // "first person with the pole view model: the body's own arms fold away (one pair of hands, and nothing to glitch);
  // on foot too (the walk / run clips pump the forearms right in front of the eye)"
  bool armsAway = fp_ && !st.fpBody && (fpView.visible || mode_ == Mode::Move || mode_ == Mode::Foot);
  s_[size_t(R.b[RigModel::lArm])] = s_[size_t(R.b[RigModel::rArm])] = V3(armsAway ? 0.001 : 1);
  hipsBase_.q = r_[size_t(R.b[RigModel::hips])];
  hipsBase_.p = t_[size_t(R.b[RigModel::hips])];
  hipsBase_.valid = true;
  setRoot(rootPos, rootHeading);
  eyeStable = eyeWorld();
  // "...and the point a flip turns the body about (flipBody): the first-person eye goes round it too"
  if (fp_) { fpFlipC = wpos(R.b[RigModel::hips]) + UP * 0.08; hasFpFlipC = true; }
  if (mode == Mode::Fall && !st.doll) placeFallen(dt, st);
  if (upT_ < 1) {
    upT_ = mode == Mode::Fall ? std::min(1.0, upT_ + dt / 0.75) : 1;
    const double t = upT_ * upT_ * (3 - 2 * upT_);
    if (t < 1) {
      static thread_local std::vector<Q> to;
      to.assign(r_.size(), Q(1, 0, 0, 0));
      for (int i : R.bones) to[size_t(i)] = wquat(i);
      const V3 hp = wpos(R.b[RigModel::hips]);
      setWorldPos(R.b[RigModel::hips], vlerp(wsnap_.hips, hp, t));
      for (int i : R.bones) setWorldQuat(i, three::slerp(wsnap_.q[size_t(i)], to[size_t(i)], t));
    }
  }
  updateGear(dt, st, fwd, right);
  if (mode == Mode::Ski && st.change >= 0 && hasSkis_ && !carry_) changeGear(st, fwd, right);
  settlePoles(dt, st, fwd, right);
  if (st.rack > 0 && hasSkis_) rackLayer(dt, st, fwd, right);
  for (int i = 0; i < 2; i++) if (st.skiLies[i]) {
    skis[i].p = st.skiLiesP[i];
    const V3 f = normalize(st.skiLiesF[i]), u = normalize(st.skiLiesU[i] - f * glm::dot(f, st.skiLiesU[i]));
    skis[i].q = glm::quat_cast(glm::dmat3(glm::cross(u, f), u, f));
  }
  bool polesOn = (!fp_ || st.fpBody) && (!hasSkis_ || skis[0].visible) && !polesHidden;
  poles[0].visible = poles[1].visible = polesOn;
  shutHands(dt, st);
  if (mode == Mode::Ski && st.flip != 0) flipBody(st);
}

// The skis off the back into the hand (st.rack 0 .. 0.4), upright at your side, lifted over the tube on the cabin's door and
// down into it (.. 1); the other way round out of it. The hand has the pair the whole way: its grip on them is what moves,
// always within the arm's reach, the skis follow it.
void SkierRig::rackLayer(double, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  constexpr double GRIP = 0.96, DEEP = 0.40;   // (up from the tails; how far the pair is lifted to clear the tube)
  const double k = std::min(1.0, st.rack), s = st.rackHand ? 1 : -1;
  const V3 tf = normalize(st.rackUp), to = normalize(st.rackOut - tf * glm::dot(tf, st.rackOut));
  const V3 hf = normalize(UP + fwd * 0.07 + right * (0.03 * s)), ho = normalize(right * s - hf * glm::dot(hf, right * s));
  auto sm = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); };
  const double off = sm(0.08, 0.40, k), over = sm(0.40, 0.72, k), drop = sm(0.72, 0.92, k);
  // the grip: on the back behind the shoulder, round the outside of the arm, at the side; over the tube; in it
  const V3 back = (skis[0].p + skis[1].p) * 0.5 + normalize(applyQ(V3(0, 0, 1), skis[0].q) + applyQ(V3(0, 0, 1), skis[1].q)) * (GRIP - SKI_LENGTH / 2);
  const V3 ground = V3(rootPos.x, rootPos.y, rootPos.z), hold = ground + right * (0.37 * s) + fwd * 0.20 + UP * 1.08, bend = ground + right * (0.60 * s) - fwd * 0.10 + UP * 1.34;
  const V3 tube = st.rackAt + tf * (GRIP + 0.01);
  V3 G = off < 1 ? back * ((1 - off) * (1 - off)) + bend * (2 * off * (1 - off)) + hold * (off * off) : hold;
  if (over > 0) G = vlerp(hold, tube + tf * DEEP, over) + UP * (0.06 * std::sin(PI * over));
  if (drop > 0) G = tube + tf * (DEEP * (1 - drop));
  // (out of reach: they come no further than the hand)
  const int arm = R.b[s > 0 ? RigModel::rArm : RigModel::lArm], fore = R.b[s > 0 ? RigModel::rFore : RigModel::lFore], hand = R.b[s > 0 ? RigModel::rHand : RigModel::lHand];
  const V3 sh = wpos(arm);
  const double inTube = sm(0.72, 0.80, k), far = glm::length(G - sh), most = R.armLen * 0.985;
  if (off >= 1 && inTube < 1 && far > most) G = vlerp(sh + (G - sh) * (most / far), G, inTube);
  auto pairQ = [](const V3& f, const V3& o, double sd) { const V3 u = o * sd; return glm::quat_cast(glm::dmat3(glm::cross(u, f), u, f)); };
  const Q swing = axisAngle(fwd, -0.36 * s * std::sin(PI * off));   // (the tails swing out round your side)
  for (int i = 0; i < 2; i++) {
    const double sd = i ? -1 : 1;
    const V3 f0 = applyQ(V3(0, 0, 1), skis[i].q), l0 = skis[i].p + f0 * (GRIP - SKI_LENGTH / 2) - back;
    const Q qh = pairQ(hf, ho, sd), qt = pairQ(tf, to, sd);
    const Q q = over > 0 ? three::slerp(qh, qt, over) : mul(swing, off < 1 ? three::slerp(skis[i].q, qh, off) : qh);
    const V3 f = applyQ(V3(0, 0, 1), q), u = applyQ(V3(0, 1, 0), q);
    skis[i].p = G - f * (GRIP - SKI_LENGTH / 2) + vlerp(l0, u * 0.012, off); skis[i].q = q;
    if (!hasPoles_) continue;
    const V3 p0 = poles[i].p - back;
    const Q pq = fromUnitVectors(V3(0, 1, 0), f);
    const V3 at = f * (POLE_LEN - 0.07 - GRIP) + u * 0.05;
    poles[i].p = G + vlerp(p0, at, off); poles[i].q = off < 1 ? three::slerp(poles[i].q, pq, off) : pq;
  }
  // the hand on them, from behind the shoulder till they stand in the tube
  const double w = sm(0.0, 0.08, k) * (1 - sm(0.93, 1.0, k)) * (mode_ == Mode::Foot || mode_ == Mode::Move ? 1.0 : 0.0);
  if (w > 0.01) {
    const double d = glm::length(G - sh);
    const V3 grip = d > R.armLen * 0.985 ? sh + (G - sh) * (R.armLen * 0.985 / d) : G;
    solveTwoBone(arm, fore, hand, vlerp(wpos(hand), grip, w), normalize(right * (0.8 * s) - UP * (1 - 0.7 * std::sin(PI * std::min(1.0, off * 1.0))) - fwd * 0.35));
    aimHand(s > 0 ? 1 : 0, normalize(G - sh + UP * 0.2), right * -s);
  }
}

// "Lower both collarbones a little so the shoulder joint doesn't have to rotate the full way down"
void SkierRig::relaxShoulders(double amount) {
  const RigModel& R = *M_;
  int sets[2][3] = {{R.b[RigModel::lSh], R.b[RigModel::lArm], R.b[RigModel::lFore]}, {R.b[RigModel::rSh], R.b[RigModel::rArm], R.b[RigModel::rFore]}};
  for (auto& s : sets) {
    V3 a = wpos(s[1]), e = wpos(s[2]);
    V3 dir = normalize(e - a);
    V3 axis = glm::cross(dir, DOWN);
    if (lengthSq(axis) < 1e-6) continue;
    rotateWorld(s[0], normalize(axis), 0.3 * R.armRaise * amount);
  }
}
void SkierRig::carriage(const V3& fwd, double& look, double& lean) const {
  const int* b = M_->b;
  const V3 f = applyQ(V3(0, 0, 1), mul(wquat(b[RigModel::head]), M_->headRestInv));
  look = std::atan2(f.y, glm::dot(f, fwd));
  const V3 t = wpos(b[RigModel::neck]) - wpos(b[RigModel::hips]);
  lean = std::atan2(glm::dot(t, fwd), t.y);
}
void SkierRig::walkTall(double dt, const V3& fwd, const V3& right, double run) {
  double look, lean;
  carriage(fwd, look, lean);
  // (against the mean over a stride or so: the walk's own nodding stays)
  const double k = tallOn_ ? 1 - std::exp(-dt * 2.5) : 1;
  tallLook_ += (look - tallLook_) * k; tallLean_ += (lean - tallLean_) * k; tallOn_ = true;
  const int* b = M_->b;
  const double up = clamp(tallLean_ - lerp(-0.02, 0.10, run), 0.0, 0.16);   // (what the trunk leans more than a walker's, a runner's does)
  rotateWorld(b[RigModel::spine1], right, up * 0.5);   // (+: back)
  rotateWorld(b[RigModel::spine2], right, up * 0.5);
  const double c = clamp(tallLook_ + up + M_->madeLook - lerp(-0.05, -0.03, run), -0.6, 0.3);
  rotateWorld(b[RigModel::neck], right, -c * 0.5);
  rotateWorld(b[RigModel::head], right, -c * 0.5);
}
void SkierRig::fixPosture(const V3& right) {
  rotateWorld(M_->b[RigModel::spine0], right, -M_->postureFix * 0.7);
  rotateWorld(M_->b[RigModel::spine2], right, -M_->postureFix * 0.3);
}
// "Rotate the hand so its fingers point along `dir` and its palm faces `palm` (world vectors)."
void SkierRig::aimHand(int i, const V3& dir, const V3& palm, double w) {
  if (w <= 0) return;
  const RigModel::Hand& hg = M_->hand[i];
  int hand = M_->b[i == 0 ? RigModel::lHand : RigModel::rHand];
  if (!hg.ok) return;
  Q q = wquat(hand);
  V3 d = normalize(dir);
  V3 curDir = applyQ(hg.dir, q);
  q = mul(fromUnitVectors(curDir, d), q);
  V3 n = applyQ(hg.normal, q);
  V3 pn = normalize(n + d * (-glm::dot(n, d)));
  V3 pt = normalize(palm + d * (-glm::dot(palm, d)));
  if (lengthSq(pn) > 1e-6 && lengthSq(pt) > 1e-6) {
    double ang = std::atan2(glm::dot(glm::cross(pn, pt), d), glm::dot(pn, pt));
    q = mul(axisAngle(d, ang), q);
  }
  setWorldQuat(hand, w < 1 ? three::slerp(wquat(hand), q, w) : q);
}
void SkierRig::relaxHand(int i, const V3& palm, double curl) {
  int fore = M_->b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = M_->b[i == 0 ? RigModel::lHand : RigModel::rHand];
  V3 dir = normalize(wpos(hand) - wpos(fore));
  dir = normalize(dir + palm * curl);
  aimHand(i, dir, palm);
}

// ------------------------------------------------------------------- on foot
void SkierRig::poseFootClips(double dt, const RigState& st) {
  double v = std::max(0.0, st.speed);
  double r = M_->clips[2].ok ? smoothstep(v, 1.45, 1.65) : 0;
  // (a skier carrying the gear walks as the animator walked: the poles in the hands. Anybody else: the model's own walk)
  // (the player: the model's own walk, the poles ride on the back. The village's walkers: the animator's walk)
  static const bool npcMw = std::getenv("SKI_LEGACY_NPCMIKEWALK") != nullptr;   // (the village's walkers: the model's own walk too. The animator's is a ski-boot walk with poles in the hands: empty-handed it leans back with the arms held out)
  const bool mw = npcMw && st.fp < 0 && M_->clips[3].ok;
  double target[4] = {0, mw ? 0 : 1 - r, r, mw ? 1 - r : 0};
  double sum = 0, k = 1 - std::exp(-dt * 8);
  if (mw && clipW_[1] > 0.5 && clipW_[3] < 0.01) { clipW_[3] = clipW_[1]; clipW_[1] = 0; }   // (the walk it starts on)
  for (int c = 0; c < 4; c++) if (M_->clips[c].ok) { clipW_[c] += (target[c] - clipW_[c]) * k; sum += clipW_[c]; }
  for (Action& a : actions_) {
    int c = a.clip;
    a.weight = clipW_[c] / (sum != 0 ? sum : 1);
    if (c >= 1) a.timeScale = clamp(v / M_->clips[c].speed, c == 2 ? 0.3 : 0.5, c == 2 ? 2.6 : 1.8);
  }
  mixerUpdate(dt);
  // (the clips' arms set right: RigModel::clipArms)
  {
    const double w1 = clipW_[1] / (sum != 0 ? sum : 1), w2 = clipW_[2] / (sum != 0 ? sum : 1);
    const Q yaw = axisAngle(UP, st.heading);
    for (int sd = 0; sd < 2; sd++) {
      const V3 rv = M_->clipArms[1][sd] * w1 + M_->clipArms[2][sd] * w2, rf = M_->clipFores[1][sd] * w1 + M_->clipFores[2][sd] * w2;
      const double ang = std::sqrt(lengthSq(rv)), af = std::sqrt(lengthSq(rf));
      if (ang > 1e-4) rotateWorld(M_->b[sd == 0 ? RigModel::lArm : RigModel::rArm], applyQ(rv * (1 / ang), yaw), ang);
      if (af > 1e-4) rotateWorld(M_->b[sd == 0 ? RigModel::lFore : RigModel::rFore], applyQ(rf * (1 / af), yaw), af);
    }
  }
  if (live() && st.airY < 0.004) straightLegs(dt, clipW_[1] / (sum != 0 ? sum : 1), V3(std::sin(st.heading), 0, std::cos(st.heading)));
  V3 rp = rootPos;
  rp.y = ground(rp.x, rp.z, rp.y - st.airY + 0.4) + st.airY;
  rootPos = rp;   // (the root's matrix follows after the blend: nothing reads it before)
  if (live()) runLive(dt, clipW_[2] / (sum != 0 ? sum : 1), st);
  if (live()) { const V3 f(std::sin(st.heading), 0, std::cos(st.heading)); walkTall(dt, f, V3(-f.z, 0, f.x), clipW_[2] / (sum != 0 ? sum : 1)); }
  skiPosOk_ = false;
  // (debug: SKI_LEGACY_NPCFEET=1: the first walking NPC's ankles along its heading, each pose: a planted foot stays put)
  static const bool dbgFeet = std::getenv("SKI_LEGACY_NPCFEET") != nullptr;
  if (dbgFeet && st.fp < 0) {
    static const SkierRig* who = nullptr;
    if (!who) who = this;
    if (who == this) {
      const V3 f(std::sin(st.heading), 0, std::cos(st.heading)), l = wpos(M_->b[RigModel::lFoot]), r2 = wpos(M_->b[RigModel::rFoot]);
      SL_INFO("[feet] v %.3f s %.3f L %.3f %.3f R %.3f %.3f", v, glm::dot(rp, f), glm::dot(l, f), l.y - rp.y, glm::dot(r2, f), r2.y - rp.y);
    }
  }
}

void SkierRig::poseFootClassic(double dt, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  double v = std::max(0.0, st.speed);
  auto& g = gait_;
  g.t += dt;
  g.move += (smoothstep(v, 0.05, 0.7) - g.move) * std::min(1.0, dt * 8);
  g.run += (smoothstep(v, 2.3, 3.6) - g.run) * std::min(1.0, dt * 5);
  const double move = g.move, run = g.run;
  // (a person's stride for the speed: 1.4 m a cycle at a stroll of 1.35 m/s, longer legs longer, running 0.7 s a cycle)
  const double tall = clamp(R.legLen / 0.86, 0.6, 1.2);
  const double stride = std::max(0.5, lerp(1.2 * std::sqrt(std::max(0.12, v)), std::min(3.5, 0.7 * v), run)) * tall;
  // (through your own eyes you walk sideways and backwards too, and turn on the spot: the feet go where you go, the hips half
  // turned after them; standing they stay put until you have turned too far, then they step round)
  if (st.faces) {
    auto wrap = [](double a) { a = std::fmod(a + PI, 2 * PI); return a < 0 ? a + PI : a - PI; };
    if (!g.own) { g.own = true; g.legs = st.heading; g.back = g.round = false; }
    const double off = wrap(st.heading - g.legs);
    if (move > 0.15 && v > 0.3) {
      g.back = std::fabs(st.drift) > (g.back ? 1.65 : 1.95);
      const double a = clamp(g.back ? wrap(st.drift + PI) : st.drift, -1.45, 1.45);
      g.legs += clamp(wrap(st.heading - a - g.legs) * (1 - std::exp(-dt * 11)), -dt * 14, dt * 14);
      g.round = false;
    } else {
      g.back = false;
      if (std::fabs(off) > 0.8) g.round = true;
      if (g.round) {
        const double d = clamp(off, -dt * 4.2, dt * 4.2);
        g.legs += d; g.turn += std::fabs(d);
        if (std::fabs(off) < 0.04) g.round = false;
      }
      if (std::fabs(off) > 1.25) g.legs = st.heading - (off > 0 ? 1.25 : -1.25);   // (spun round: they have to come along)
    }
    g.legs = wrap(g.legs);
  } else { g.own = false; g.back = false; g.legs = st.heading; }
  g.stepUp += ((g.round ? 1.0 : 0.0) - g.stepUp) * (1 - std::exp(-dt * 10));
  double twist = std::fmod(st.heading - g.legs + PI, 2 * PI);                 // (+: the legs turned to the right of where you look)
  twist = twist < 0 ? twist + PI : twist - PI;
  const V3 lf = fwd * std::cos(twist) + right * std::sin(twist), lr = right * std::cos(twist) - fwd * std::sin(twist);
  if (move > 0.01) g.phase = std::fmod(g.phase + (g.back ? -1 : 1) * (v * dt) / stride + 1, 1.0);
  const double phase = g.phase;
  const double stanceFrac = lerp(0.62, 0.36, run);
  const V3 root = rootPos;
  const double stand = 1 - move;
  auto& I = idle_;
  I.t -= dt;
  if (I.t <= 0) { I.side = -I.side; I.t = 5 + rnd() * 6; }
  I.w += (I.side - I.w) * (1 - std::exp(-dt * 1.3));
  const bool alive = life_.on;
  const bool handsFree = alive && !st.wave && !st.carry && !carry_ && !(hasPoles_ && poles[0].visible && gearVisible);
  if (alive) { life_.step(dt, handsFree, stand); I.w = life_.side; }
  const double w = I.w * stand;
  const bool lv = live();
  if (alive ? st.wave || ges_.type == Wave : lv) gestureClock(dt, stand, st.wave);
  // The step as people take it: the heel comes down with the toes up, the foot rolls flat, the leg passes under the body,
  // the heel lifts and the toes push off; the swinging foot is picked up behind, passes low and reaches out in front
  // (running: it kicks up under the seat). pitch: + toes up
  struct FP { V3 fp; double pitch, ground, along, up, load; } footPos[2];
  const double amp = std::min(1.0, stride / (1.35 * tall)), half = (stanceFrac * stride) / 2, ball = 0.135 * tall;
  for (int i = 0; i < 2; i++) {
    const double side = i == 0 ? -1 : 1, p = std::fmod(phase + (i == 0 ? 0 : 0.5), 1.0);
    double along, up = 0, pitch = 0, load = 0;
    const double strike = lerp(0.36, 0.10, run) * amp, off = lerp(0.95, 1.05, run) * amp;
    if (p < stanceFrac) {
      const double q = p / stanceFrac;
      along = half - q * 2 * half;
      const double roll = 1 - smoothstep(q, 0.0, 0.17), push = std::pow(smoothstep(q, lerp(0.52, 0.42, run), 1.12), 1.35) / std::pow(smoothstep(1.0, 0.52, 1.12), 1.35);
      pitch = strike * roll - off * push;
      up = std::sin(strike * roll) * 0.055 + std::sin(off * push) * ball;       // (over the heel, over the ball of the foot)
      along += (1 - std::cos(off * push)) * ball;
      load = smoothstep(q, 0.0, 0.18) * (1 - smoothstep(q, 0.80, 1.0));
    } else {
      const double q = (p - stanceFrac) / (1 - stanceFrac), e = lerp(q - std::sin(2 * PI * q) * 0.085, q * q * (3 - 2 * q), 0.55);
      along = -half + (1 - std::cos(off)) * ball * (1 - q) * (1 - q) + e * 2 * half;
      const double a = std::sin(off) * ball, z = std::sin(strike) * 0.055;
      const double kick = std::pow(std::sin(PI * std::pow(q, 0.72)), 1.2);
      up = lerp(a, z, q * q * (3 - 2 * q)) + kick * lerp(0.055, 0.30, run) * amp;
      pitch = q < 0.6 ? lerp(-off, 0.02, smoothstep(q, 0.0, 0.6)) : lerp(0.02, strike, smoothstep(q, 0.6, 0.98));
    }
    along *= move; up *= move; pitch *= move;
    const double fr = std::max(0.0, -side * w);
    along += 0.07 * fr; pitch -= 0.06 * fr;
    // (Jan 1 2027, the user: "at some places people also walk on the spot, like in the hospital": people standing about stamped
    // the cold out of their feet, left, right, left: that looked like walking without getting anywhere. They stand now)
    const double lateral = side * lerp(0.085, 0.045, run) * lerp(1.18, 1.0, move) + side * (0.015 + 0.02 * fr) * (1 - move);
    if (alive) up += 0.028 * stand * std::min(1.0, std::fabs(life_.sideV) * 0.9) * smoothstep(fr, 0.0, 0.25);   // (the foot without the weight is lifted over, not pushed along the ground)
    if (g.stepUp > 0.001) up += 0.045 * g.stepUp * std::max(0.0, std::sin(g.turn * 5.2 + i * PI));   // (stepping round on the spot)
    V3 fp = root + lf * along + lr * lateral;
    const double gr = ground(fp.x, fp.z, root.y - st.airY + 0.4) + st.airY;
    fp.y = gr + up;
    footPos[i] = {fp, pitch, gr, along, up, load};
  }
  // the weight over the foot that carries it: the hips glide from side to side, turn with the forward leg and dip a
  // little on the swinging leg's side; highest with the leg upright, lowest with both feet down (running: the reverse)
  const double cyc = phase * PI * 2, over = std::sin(cyc + 0.10);          // (+: the left foot carries)
  const double breathe = std::sin(g.t * 1.6) * 0.004 * (1 - move);
  const double sway = -over * lerp(0.024, 0.010, run) * amp * move + std::sin(g.t * 0.35) * 0.012 * (1 - move);
  double groundY = std::min(footPos[0].ground, footPos[1].ground);
  double hipUp;   // (the hip joint over the sole)
  {
    const double Lw = R.legLen;
    double low = 1e9;
    for (int i = 0; i < 2; i++) {
      // (the knee gives as the weight comes onto it, straight at mid-stance: the longest the leg may be)
      const double len = Lw * lerp(0.992, 0.93, run * footPos[i].load), z = footPos[i].along - 0.02 * move;
      const double reach = footPos[i].up + std::sqrt(std::max(0.2 * Lw * Lw, len * len - z * z)) + (1 - footPos[i].load) * lerp(0.05, 0.4, run) * move;
      low = low > 1e8 ? reach : -std::log(std::exp(-60 * low) + std::exp(-60 * reach)) / 60 + 0.0115 * (1 - std::fabs(low - reach) * 8 > 0 ? 1 - std::fabs(low - reach) * 8 : 0);
    }
    const double runH = Lw * 0.915 + 0.034 * tall * -std::cos(2 * (cyc - PI * stanceFrac));
    hipUp = lerp(std::min(low, Lw * 0.994), runH, run);
    hipUp = lerp(Lw * (0.996 - 0.006 * std::fabs(w)), hipUp, move);
  }
  V3 hip = root;
  hip.y = groundY + R.ankleH + hipUp + R.upLegDrop + breathe;
  hip = hip + right * (sway + 0.03 * w) + fwd * (move * lerp(0.0, 0.05, run) + (lv ? 0.045 * stand : 0));   // (the weight over the middle of the feet, not behind the heels)
  setWorldPos(b[RigModel::hips], hip);
  const double lead = std::cos(cyc);                                         // (+: the left leg in front)
  const double pelvisYaw = -lead * lerp(0.085, 0.13, run) * amp * move;
  const double list = over * lerp(0.045, 0.055, run) * amp * move;           // (down on the side in the air)
  rotateWorld(b[RigModel::hips], UP, pelvisYaw - 0.62 * twist);
  rotateWorld(b[RigModel::hips], fwd, list - 0.05 * w);
  rotateWorld(b[RigModel::hips], UP, 0.04 * w);
  rotateWorld(b[RigModel::hips], right, -lerp(0.035, 0.13, run) * move);
  fixPosture(right);
  rotateWorld(b[RigModel::spine1], UP, -pelvisYaw * 1.0 - 0.03 * w + 0.34 * twist);
  rotateWorld(b[RigModel::spine2], UP, -pelvisYaw * lerp(0.9, 1.1, run) + 0.28 * twist);
  rotateWorld(b[RigModel::spine2], right, std::sin(g.t * 1.6) * 0.012 * stand);
  rotateWorld(b[RigModel::spine1], fwd, -list * 1.25 + 0.035 * w);
  for (int i = 0; i < 2; i++) {
    int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    double side = i == 0 ? -1 : 1;
    V3 ankle = footPos[i].fp + UP * R.ankleH + lf * R.footFwd;
    solveTwoBone(up, leg, foot, ankle, normalize(lf + lr * (side * 0.08)));
    Q fq = mul(axisAngle(UP, g.legs - side * lerp(0.10, 0.05, move)), axisAngle(X_AXIS, -footPos[i].pitch));
    setWorldQuat(foot, mul(fq, R.footRest[i]));
    if (R.toe[i] >= 0 && footPos[i].pitch < -0.02) rotateWorld(R.toe[i], -lr, footPos[i].pitch * 0.85);   // (the toes stay flat on the ground)
  }
  relaxShoulders(1 + 0.25 * stand);
  V3 hc = wpos(b[RigModel::hips]);
  for (int i = 0; i < 2; i++) {
    int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    double side = i == 0 ? -1 : 1;
    const double swing = (i == 0 ? -1 : 1) * std::cos(cyc - 0.15) * move * amp;   // (against the leg of its own side)
    V3 sh = wpos(arm);
    double L = R.armLen;
    double out = R.hipHalfW + 0.045 - side * 0.012 * w;
    double hx = hc.x + right.x * side * out + fwd.x * 0.03, hz = hc.z + right.z * side * out + fwd.z * 0.03;
    double dxz = std::hypot(hx - sh.x, hz - sh.z), reach = L * 0.965;
    V3 standT(hx, sh.y - std::sqrt(std::max(0.01, reach * reach - dxz * dxz)), hz);
    standT = standT + fwd * (std::sin(g.t * 0.8 + i * 1.3) * 0.006);
    // (walking: a pendulum from the shoulder, near straight behind, the elbow giving in front; running: the elbow at a
    // right angle, the hand from the hip to the chest)
    const double wa = 0.06 + swing * (swing > 0 ? 0.42 : 0.34) * (st.carry ? 0.35 : 1), wr = L * (0.965 - 0.10 * std::max(0.0, swing));
    const V3 walkT = sh + UP * (-wr * std::cos(wa)) + fwd * (wr * std::sin(wa)) + right * (side * (0.05 - 0.05 * std::max(0.0, swing)));
    const double ua = -0.18 + swing * 0.62, fa = ua + 1.45 + 0.25 * swing, hL = L * 0.5;
    const V3 runT = sh + UP * (-hL * (std::cos(ua) + std::cos(fa))) + fwd * (hL * (std::sin(ua) + std::sin(fa))) + right * (side * (0.075 - 0.09 * std::max(0.0, swing)));
    V3 tgt = vlerp(vlerp(walkT, runT, run), standT, stand);
    tgt = tgt + UP * (std::sin(g.t * 1.6) * 0.004);
    V3 elbow = normalize(-fwd + right * (side * lerp(0.12, 0.3, stand)) + UP * (-0.2 * (1 - stand)));
    solveTwoBone(arm, fore, hand, tgt, elbow);
    relaxHand(i, normalize(right * (-side) + fwd * (-0.3 * stand)), 0.1 + 0.06 * stand);
  }
  if (alive) lifeLayer(fwd, right, stand, handsFree);
  if (alive ? ges_.type == Wave : lv) gestureLayer(fwd, right);
  double look = alive ? 0 : (1 - move) * (std::sin(g.t * 0.23) * 0.35 + std::sin(g.t * 0.61) * 0.12);
  rotateWorld(b[RigModel::head], UP, look + pelvisYaw * 0.8 + st.lookYaw * 0.7);
  rotateWorld(b[RigModel::neck], fwd, -0.025 * w);
  if (run > 0) rotateWorld(b[RigModel::neck], right, run * 0.12 * move);
  if (lv) walkTall(dt, fwd, right, run);
  skiPosOk_ = false;
}

// ------------------------------------------------------------------- seated
void SkierRig::poseSit(double dt, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  if (!st.hasSeat) return;
  if (st.hasBench) { poseBench(dt, st, fwd, right); return; }
  if (st.hasSled) { poseSled(dt, st, fwd, right); return; }
  if (live() && st.dangle) { poseSitLive(dt, st, fwd, right); return; }
  gait_.t += dt;
  const V3 seat = st.seat;
  V3 hip = seat + UP * 0.1;
  setWorldPos(b[RigModel::hips], hip);
  fixPosture(right);
  rotateWorld(b[RigModel::spine1], right, 0.06);
  for (int i = 0; i < 2; i++) {
    int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    double side = i == 0 ? -1 : 1;
    double dangle = std::sin(gait_.t * 0.9 + i * 1.7) * 0.03;
    V3 ankle = seat + fwd * (0.46 + dangle) + UP * (-0.36) + right * (side * 0.12);
    solveTwoBone(up, leg, foot, ankle, fwd);
    setWorldQuat(foot, mul(mul(axisAngle(UP, st.heading), axisAngle(X_AXIS, 0.3)), R.footRest[i]));
  }
  for (int i = 0; i < 2; i++) {
    int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    double side = i == 0 ? -1 : 1;
    if (i == 0) relaxShoulders();
    V3 tgt = hip + fwd * 0.32 + UP * 0.12 + right * (side * 0.17);
    solveTwoBone(arm, fore, hand, tgt, normalize(right * side + UP * (-1.0) + fwd * (-0.4)));
    aimHand(i, fwd + UP * (-0.25), -UP);
  }
  rotateWorld(b[RigModel::head], UP, std::sin(gait_.t * 0.2) * 0.4 + st.lookYaw * 0.7);
}

void SkierRig::poseSled(double, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const auto& S = st.sled;
  const V3 seat = st.seat;
  V3 hip = seat + UP * 0.1;
  setWorldPos(b[RigModel::hips], hip);
  fixPosture(right);
  double steer = clamp(S.steer, -1, 1);
  rotateWorld(b[RigModel::spine1], right, -0.12);
  rotateWorld(b[RigModel::spine2], right, -0.06);
  rotateWorld(b[RigModel::spine1], fwd, -steer * 0.05);
  rotateWorld(b[RigModel::neck], right, 0.1);
  for (int i = 0; i < 2; i++) {
    int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    double side = i == 0 ? -1 : 1;
    V3 ankle = seat + right * (side * S.foot.x) + UP * S.foot.y + fwd * S.foot.z;
    V3 pole = normalize(fwd + right * (side * 0.7) + UP * 0.4);
    solveTwoBone(up, leg, foot, ankle, pole);
    setWorldQuat(foot, mul(mul(axisAngle(UP, st.heading - side * 0.15), axisAngle(X_AXIS, -0.05)), R.footRest[i]));
  }
  relaxShoulders(0.5);
  double th = steer * S.turn, c = std::cos(th), s = std::sin(th);
  for (int i = 0; i < 2; i++) {
    int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    double side = i == 0 ? -1 : 1, gx = -side * S.grip.x, gz = S.grip.z - S.pivot;
    double lx = gx * c + gz * s, lz = S.pivot - gx * s + gz * c;
    V3 tgt = seat + right * (-lx) + UP * (S.grip.y + 0.04) + fwd * (lz - 0.07);
    V3 pole = normalize(right * (side * 0.8) + UP * (-0.6) + fwd * (-0.3));
    solveTwoBone(arm, fore, hand, tgt, pole);
    V3 dir = applyAxisAngle(fwd, UP, th) + UP * (-0.45);
    aimHand(i, dir, -UP + fwd * (-0.2));
  }
  rotateWorld(b[RigModel::head], UP, st.lookYaw * 0.7);
  if (S.up.y < 0.9999) {   // (all of you tilted with it about the seat, the head half upright again)
    const V3 ax = normalize(cross(UP, S.up));
    const double a = std::acos(clamp(S.up.y, -1, 1));
    const V3 at = wpos(b[RigModel::hips]) - seat;
    rotateWorld(b[RigModel::hips], ax, a);
    setWorldPos(b[RigModel::hips], seat + applyAxisAngle(at, ax, a));
    rotateWorld(b[RigModel::head], ax, -a * 0.5);
  }
}

void SkierRig::poseBench(double dt, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const auto& B = st.bench;
  const V3 seat = st.seat;
  gait_.t += dt;
  const double Lt = R.thighLen, Ls = R.shinLen, HY = 0.09;
  const bool out = B.legsOut;
  const bool hasBack = std::isfinite(B.back);
  const double front = std::isfinite(B.front) ? B.front : 0.24, back = hasBack ? B.back : front - 0.5;
  const double recline = clamp(B.recline, 0, 1.1);
  double gy = std::isfinite(B.floorY) ? B.floorY : seat.y - 0.45;
  V3 probe = seat + fwd * (front + 0.12);
  double gh = ground(probe.x, probe.z, gy + 0.1);
  if (!B.hangs && std::isfinite(gh) && gh > gy - 0.5 && gh < seat.y - 0.2) gy = gh;
  const double footY = gy + R.ankleH;
  auto legAngles = [&](double dy, double& th, double& ph) {
    th = std::asin(clamp((dy - Ls * std::cos(0.12)) / Lt, -0.33, 0.45));
    ph = std::acos(clamp((dy - Lt * std::sin(th)) / Ls, 0, 1));
  };
  double th0 = 0, ph0 = 0;
  if (!out) legAngles(seat.y + HY - footY, th0, ph0);
  const double rest = back + (recline > 0.5 ? 0.04 : 0.13);
  double zJ = hasBack ? rest : -1e300;
  if (!out) {
    zJ = std::max(zJ, front + 0.04 - Lt * std::cos(th0));
    if (th0 > 0.05) zJ = std::max(zJ, front - 0.06 / std::tan(th0));
  } else if (!hasBack) zJ = front - (Lt + Ls) * 0.75;
  zJ = std::min(zJ, front - 0.07);
  const double lean = hasBack && zJ <= rest + 0.04 ? std::max(0.06, recline) : 0;
  V3 hip = seat + fwd * zJ + UP * (HY + R.upLegDrop);
  setWorldPos(b[RigModel::hips], hip);
  if (lean != 0) rotateWorld(b[RigModel::hips], right, lean * 0.3);
  fixPosture(right);
  if (lean != 0) {
    rotateWorld(b[RigModel::spine0], right, lean * 0.45);
    rotateWorld(b[RigModel::spine1], right, lean * 0.25);
    rotateWorld(b[RigModel::neck], right, -lean * 0.55);
  }
  double way[8] = {0, 0, 0, 0.022, 0, 0, 0, 0}, lookY = 0, nod = 0;   // (live: the knees apart and the feet as they sit just now)
  if (live() && !out && recline < 0.3) { if (seatPh_ < 0) seatPh_ = rnd() * 50; seatWay(gait_.t + seatPh_, false, way, lookY, nod); }
  for (int i = 0; i < 2; i++) {
    int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    double side = i == 0 ? -1 : 1;
    V3 J = wpos(up), knee, ankle, pole;
    double pitch = 0;
    if (out) {
      double reach = std::min((Lt + Ls) * 0.9, std::max(Lt, glm::dot(seat - J, fwd) + front + 0.08));
      ankle = J + fwd * reach + right * (side * 0.03);
      ankle.y = std::max(seat.y + 0.14, footY);
      pole = normalize(UP + fwd * 0.3 + right * (side * 0.25));
      pitch = -0.85;
    } else {
      double th, ph;
      legAngles(J.y - footY, th, ph);
      knee = J + fwd * (Lt * std::cos(th)) + UP * (-Lt * std::sin(th)) + right * (side * (side == B.wall ? -0.015 : live() ? 0.035 + way[3] * Lt * 0.9 : 0.025));
      ankle = knee + fwd * (Ls * std::sin(ph) + std::sin(way[i == 0 ? 4 : 5]) * Ls) + UP * (-Ls * std::cos(ph)) + right * (side * 0.01);
      pole = normalize(knee - (J + ankle) * 0.5);
      pitch = clamp((ankle.y - footY) * 4, 0, 0.45);
    }
    solveTwoBone(up, leg, foot, ankle, pole);
    setWorldQuat(foot, mul(mul(axisAngle(UP, st.heading + side * 0.07), axisAngle(X_AXIS, pitch)), R.footRest[i]));
  }
  if (live()) { benchArmsLive(st, fwd, right, recline); return; }
  relaxShoulders();
  for (int i = 0; i < 2; i++) {
    int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg];
    double side = i == 0 ? -1 : 1;
    V3 J = wpos(up), K = wpos(leg);
    V3 along = normalize(K - J);
    V3 tgt = vlerp(J, K, recline > 0.5 ? 0.25 : 0.42) + UP * 0.1 + right * (-side * 0.015);
    solveTwoBone(arm, fore, hand, tgt, normalize(right * side + UP * (-1.0) + fwd * (-0.4)));
    aimHand(i, along + UP * (-0.2), -UP);
  }
  rotateWorld(b[RigModel::head], UP, std::sin(gait_.t * 0.2) * 0.35 + st.lookYaw * 0.7);
}

// ------------------------------------------------------------------- skiing
void SkierRig::poseSki(double dt, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  auto& K = sk_;
  const V3 root = rootPos;
  const double h = clamp(dt, 0, 0.1);
  K.t += h;
  bool air = st.air;
  if (air && st.flip == 0 && st.grab == 0 && std::fabs(root.y - ground(root.x, root.z, root.y + 0.3)) < 0.06) air = false;
  const double spd = st.speed;
  K.spd = spd;
  const bool tuckIn = !air && st.tuck;
  const double inclT = clamp(st.hasEdge ? st.edge : st.lean * 0.6, -1, 1);
  if (!K.init || K.frame != frame_ - 1 || std::fabs(root.y - K.y) > 1.5) {
    K.init = true; K.ab = K.abv = K.abVy = K.pushC = K.pushR = K.nInit = K.low = K.airP = K.jwS = K.pwS[0] = K.pwS[1] = K.rV = 0; K.rS = 0.9; K.y = root.y; K.vy = 0; K.o = 0; K.ov = 0; K.cr = st.crouch; K.tk = 0; K.armInit = false;
    K.plow = st.plow; K.skid = st.skid; K.inc = inclT; K.incV = 0; K.trans = 0; K.twist = 0;
    K.wasAir = air; K.popT = 9; K.airT = air ? 1 : 0; K.prep = 0; K.chg = 0;
    K.cu = std::min(1.0, std::fabs(inclT)); K.cOut = 0; K.cJt = air ? 1.15 : 0; K.cLand = 9; K.cLandW = 0; K.cSpin = 0; K.cWasAir = air; K.cAirMax = 0; K.cW = -1; K.cHold = 0;
  }
  const double vyPrev = K.vy;
  if (h > 1e-4) K.vy += (clamp((root.y - K.y) / h, -40, 40) - K.vy) * (1 - std::exp(-h * 22));
  K.y = root.y;
  K.frame = frame_;
  // ---- jump phases
  const double charge = air ? 0 : st.charge;
  if (!air && K.chg > 0.12 && charge < 0.02) { K.popT = 0; K.popS = clamp(0.45 + K.chg * 0.6, 0, 1); }
  K.chg = charge;
  if (air && !K.wasAir) { K.airT = 0; K.prep = 0; if (K.popT > 0.3) { K.popT = 0; K.popS = 0.3; } }
  K.wasAir = air;
  K.popT += h;
  if (air) K.airT += h;
  const double popEnv = K.popT < 0.24 ? K.popS * std::sin((K.popT / 0.24) * PI) : 0;
  // ---- smoothed inputs
  K.cr += (st.crouch - K.cr) * ek(h, 14);
  // (W held: no crouch. The folded tuck with the poles across the hips is gone: the animator's stance stays)
  static const bool tuckPose = std::getenv("SKI_LEGACY_TUCKPOSE") != nullptr;
  K.tk += ((tuckIn && tuckPose ? 1 : 0) - K.tk) * ek(h, 6);
  K.plow += (st.plow - K.plow) * ek(h, 8);
  K.skid += (st.skid - K.skid) * ek(h, 14);
  if (!air) K.ov -= (K.vy - vyPrev) * 0.5;
  const int nSub = std::max(1, int(std::ceil(h * 120)));
  const double hs = h / nSub;
  for (int k = 0; k < nSub; k++) {
    K.incV += ((inclT - K.inc) * 120 - 20 * K.incV) * hs;   // (a body rolls over from edge to edge in a third of a second, with a little overshoot: not at once)
    K.inc += K.incV * hs;
    K.ov += (-90 * K.o - 15 * K.ov) * hs;
    K.o += K.ov * hs;
  }
  if (K.o < -0.2) { K.o = -0.2; if (K.ov < 0) K.ov = 0; } else if (K.o > 0.05) { K.o = 0.05; if (K.ov > 0) K.ov = 0; }
  K.trans += (clamp(std::fabs(K.incV) / 2.2, 0, 1) - K.trans) * ek(h, 8);

  airW_ = air ? std::min(1.0, airW_ + dt * 7) : std::max(0.0, airW_ - dt * 14);
  const double aw = airW_ * airW_ * (3 - 2 * airW_), gw = 1 - aw;
  const double grab = smoothT(st.grab, 0, 1);
  const GrabPose* gp = grab > 0.001 ? &GRAB_POSES[int(st.grabType)] : nullptr;
  const double tk = K.tk * gw;
  const double crouch = clamp(K.cr, -0.2, 1.2);
  const double cr01 = clamp(crouch, 0, 1);
  const double incl = 0.82 * std::tanh(clamp(K.inc, -1.2, 1.2) / 0.82) * gw;
  const double edgeIn = clamp(K.inc, -1.05, 1.05) * gw;
  const double lean = clamp(incl / 0.8, -1, 1), al = std::fabs(lean);
  const double skid = K.skid * gw, askid = std::min(1.0, std::fabs(skid));
  const double plow = K.plow * gw;
  V3 n = st.hasNormal ? st.normal : UP;
  // (native) the slope under the body eased: off a lip it is gone from one frame to the next, and the whole skier swung
  // upright and back by 10 cm with it; over rough snow the skis shook
  if (live() && R.ski && n.y > 0.2) {
    const double k = K.nInit > 0 ? ek(h, air ? 7 : 26) : 1;
    K.nx += (n.x / n.y - K.nx) * k; K.nz += (n.z / n.y - K.nz) * k; K.nInit = 1;
    n = normalize(V3(K.nx, 1, K.nz));
  }
  const double spin = clamp(st.spinVel / 7, -1, 1) * aw;
  const double relax = (1 - smoothT(spd, 1.5, 8)) * (1 - 0.6 * plow) * gw;
  double tl = 9;
  if (air) {
    double hgt = std::max(0.0, root.y - ground(root.x, root.z, root.y));
    tl = (K.vy + std::sqrt(K.vy * K.vy + 19.62 * hgt)) / 9.81;
  }
  K.prep += ((air && K.airT > 0.2 ? 1 - smoothT(tl, 0.12, 0.42) : 0) - K.prep) * ek(h, air ? 12 : 20);
  const double prep = K.prep * aw;
  const double tuckA = (air ? smoothT(K.airT, 0.06, 0.3) : 0) * (1 - prep);
  const double rough = std::min(1.0, std::fabs(K.ov) * 1.5);
  const Style* Y = hasStyle ? &style : nullptr;
  const double bal = (std::sin(K.t * 1.7) * 0.6 + std::sin(K.t * 2.9 + 1.3) * 0.4) * (0.01 + 0.025 * rough) * gw * (Y ? Y->sway : 1);
  V3 sf = fwd;
  if (skid != 0) sf = applyAxisAngle(sf, UP, skid);
  const V3 sr = normalize(glm::cross(sf, UP));
  // ---- skis
  // (the skis are on edge because the legs lean, and by hardly more than they lean: knees and ankles add a few degrees.
  // They stood at 60 degrees under legs at 25, and read as skis tipped over instead of a carve)
  const bool carveLive = live() && R.ski;
  const double leanMax = 0.86 + (hasStyle ? 0.3 * style.race : 0), legLean = leanMax * std::tanh(edgeIn / leanMax);
  const double edge = carveLive ? legLean + 0.13 * std::tanh(edgeIn * 4) : clamp(edgeIn * 1.15, -1.15, 1.15);
  // (native) in the air the skis tip over with the hill below, and by the touch-down they lie along it: landing them
  // level on a slope, they snapped down to it on the snow
  if (carveLive) {
    double p = 0;
    if (air && st.flip == 0) {
      const double d = 0.7, g1 = ground(root.x + fwd.x * d, root.z + fwd.z * d, root.y + 0.3), g0 = ground(root.x - fwd.x * d, root.z - fwd.z * d, root.y + 0.3);
      p = clamp(std::atan2(g0 - g1, 2 * d), -0.35, 0.6) * lerp(0.45, 1, prep);
    }
    K.airP += (p - K.airP) * ek(h, air ? 9 : 14);
  }
  // (turning where one stands: the ski on the snow stays as it lies while the body comes round, the other is lifted and set
  // round ahead of it, in turn. Both used to spin under a stiff body)
  double stepYaw[2] = {0, 0}, stepUp[2] = {0, 0};
  {
    double r = headOk_ && dt > 1e-5 ? wrapPi(st.heading - headWas_) / dt : 0;
    headWas_ = st.heading; headOk_ = true;
    turnR_ += (clamp(r, -5, 5) - turnR_) * ek(h, 12);
    turnW_ += (smoothT(std::fabs(turnR_), 0.22, 0.6) * (1 - smoothT(spd, 1.1, 2.1)) * gw - turnW_) * ek(h, 8);
    if (turnW_ > 0.01) {
      const double A = 0.56, D = 0.62;   // (radians a pair of steps; how much of it a ski lies still)
      turnPh_ += h * std::max(0.9, std::fabs(turnR_) / A);
      for (int i = 0; i < 2; i++) {
        const double lead = turnR_ > 0 ? (i == 0 ? 0.0 : 0.5) : (i == 0 ? 0.5 : 0.0);
        double p = turnPh_ + lead; p -= std::floor(p);
        const double half = A * D * 0.5 * sgn(turnR_) * std::min(1.0, std::fabs(turnR_) / (A * 0.9));
        if (p < D) stepYaw[i] = half * (1 - 2 * p / D);
        else { const double q = (p - D) / (1 - D); stepYaw[i] = -half + 2 * half * (q * q * (3 - 2 * q)); stepUp[i] = 0.065 * std::sin(PI * q); }
        stepYaw[i] *= turnW_; stepUp[i] *= turnW_;
      }
    }
  }
  for (int i = 0; i < 2; i++) {
    double s = i == 0 ? -1 : 1;
    // (carving, the inside ski a touch less on edge than the outside one that carries the turn)
    const double inside = carveLive && s == sgn(edge) ? 0.05 * al : 0;
    V3 f = applyAxisAngle(sf, UP, s * 0.3 * plow + stepYaw[i]);
    Q q = skiQuat(f, n, edge - sgn(edge) * inside - s * 0.25 * plow);
    if (aw > 0) {
      Q qa = mul(skiQuat(fwd, UP, 0), axisAngle(X_AXIS, -((carveLive ? 0.05 + 0.13 * (1 - smoothT(K.airT, 0.12, 0.45)) : 0.1) * (1 - prep) + (gp ? gp->pitch * grab : 0)) + (carveLive ? K.airP : 0)));   // (native: the tips rise with the pop, then level out)
      q = three::slerp(q, qa, aw);
    }
    skiQ_[i] = q;
  }
  const double stance = 0.115 + plow * 0.13 + askid * 0.05 + (carveLive ? 0.065 : 0.03) * al + 0.02 * smoothT(spd, 8, 20) * (1 - plow) - 0.015 * tk + (Y ? Y->stance : 0);
  const double liftBase = 0.05 + (carveLive ? 0.34 : 0.2) * tuckA + 0.06 * cr01 * (1 - prep);   // (native: the knees really come up under the body)
  // (native) a grab leaves room for a body in a thick jacket over the skis; the grabbed ski comes up to the hand, the
  // other leg stays longer. The web game's rig pulled both skis up through the folded trunk.
  const bool lg = gp && live();
  const double lift = liftBase + (gp ? std::max(0.0, (lg ? 0.3 : gp->lift + 0.11) - liftBase) * grab : 0);
  skiPosOk_ = true;
  V3* skiPos = skiPos_;
  const double tanS = std::min(1.5, std::hypot(n.x, n.z) / std::max(0.2, n.y));
  const double drop = std::min(0.3, (stance + 0.1) * tanS + 0.05);
  for (int i = 0; i < 2; i++) {
    double s = i == 0 ? -1 : 1;
    V3 p = root + sr * (s * stance);
    p = p + sf * ((s == sgn(incl) ? 0.12 : -0.04) * al);
    double y = root.y + lift;
    if (gw > 0) {
      double g = ground(p.x, p.z, root.y + 0.3);
      y = lerp(clamp(g, root.y - drop, root.y + 0.35) + 0.035 * std::fabs(std::sin(edge)), y, aw);
    }
    p.y = y + stepUp[i];
    if (gp) p = p + fwd * (gp->feetF * grab * aw);
    skiPos[i] = p;
  }
  if (lg) { skiPos[gp->ski].y += (gp->hand == gp->ski ? 0.15 : 0.08) * grab * aw; skiPos[1 - gp->ski].y -= 0.05 * grab * aw; }
  // ---- hips
  const double nf = clamp(n.x * sf.x + n.z * sf.z, -0.6, 0.6);
  double hf = 1.01 - 0.2 * cr01 - 0.08 * std::max(0.0, crouch - 1) + 0.025 * relax + 0.06 * al + 0.03 * K.trans * (1 - al) + 0.05 * popEnv;
  hf = lerp(hf, 0.91, tk);
  const double hipH = R.hipRest.y * hf;
  V3 hip = root;
  const double airY = root.y + R.hipRest.y * (0.9 - 0.1 * tuckA + 0.04 * popEnv) - grab * 0.04;
  if (gw > 0) {
    double lowY = std::min(skiPos[0].y, skiPos[1].y), highY = std::max(skiPos[0].y, skiPos[1].y);
    hip.y = lowY + (highY - lowY) * 0.5;
    hip = hip + UP * (hipH * std::cos(incl)) + sr * (hipH * std::sin(incl) * 0.85);
    double back = -0.02 + 0.03 * cr01 + 0.02 * tk + 0.03 * plow + 0.03 * askid - 0.02 * relax;
    hip = hip + sf * (-back + hipH * nf * 0.72);
    hip.y += K.o;
    hip.y = lerp(hip.y, airY, aw);
  } else hip.y = airY;
  for (int i = 0; i < 2; i++) {
    double s = i == 0 ? -1 : 1;
    V3 up = applyQ(V3(0, 1, 0), skiQ_[i]);
    V3 ankle = skiPos[i] + up * (R.ankleH + 0.05);
    V3 joint = hip + UP * (-R.hipDrop) + sr * (s * R.hipHalfW);
    double d = glm::distance(joint, ankle);
    if (d > R.legLen * 0.97) hip.y -= d - R.legLen * 0.97;
  }
  setWorldPos(b[RigModel::hips], hip);
  // ---- torso
  const double flex = 0.3 + 0.22 * cr01 + 0.08 * tk + (gp ? (lg ? 0.3 : gp->flex) * grab : 0) + 0.06 * aw + 0.12 * tuckA + 0.08 * prep + charge * 0.22
    - 0.1 * relax - 0.1 * al - K.o * 1.4 + std::asin(nf) * 0.5 * gw - 0.12 * popEnv + 0.06 * askid;
  double twT = incl * 0.18;
  const double sl = std::hypot(n.x, n.z);
  if (sl > 0.03) {
    double rel = std::atan2(n.x, n.z) - st.heading;
    rel -= std::round(rel / (PI * 2)) * PI * 2;
    twT += clamp(rel, -1.4, 1.4) * 0.3 * smoothT(sl, 0.04, 0.22) * (1 - smoothT(std::fabs(rel), 1.6, 2.4));
  }
  twT *= gw * (1 - 0.6 * tk) * (1 - askid);
  K.twist += (twT - K.twist) * ek(h, 5);
  if (skid != 0) rotateWorld(b[RigModel::hips], UP, skid * 0.8);
  if (K.twist != 0) rotateWorld(b[RigModel::hips], UP, K.twist * 0.25);
  rotateWorld(b[RigModel::hips], sr, -flex);
  fixPosture(sr);
  rotateWorld(b[RigModel::hips], sf, incl * 0.8);
  rotateWorld(b[RigModel::spine1], sf, -incl * 0.42 + bal);
  rotateWorld(b[RigModel::spine2], sf, -incl * 0.1);
  rotateWorld(b[RigModel::spine1], UP, K.twist * 0.45 - skid * 0.65 + spin * 0.25 + (gp ? gp->twist * grab : 0));
  if (K.twist != 0) rotateWorld(b[RigModel::spine2], UP, K.twist * 0.3);
  rotateWorld(b[RigModel::spine1], right, -flex * 0.1 - 0.025 * tk + bal * 0.5);
  // ---- legs
  V3 legPole[2];
  for (int i = 0; i < 2; i++) {
    int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    double s = i == 0 ? -1 : 1;
    const Q& q = skiQ_[i];
    V3 skiUp = applyQ(V3(0, 1, 0), q), skiF = applyQ(V3(0, 0, 1), q);
    V3 ankle = skiPos[i] + skiUp * (R.ankleH + 0.05) + skiF * (R.footFwd - 0.03);
    V3 pole = normalize(sf + sr * (s * (0.12 + grab * (lg ? 0.22 : 0.45) + 0.1 * aw * (1 - prep)) + lean * 0.75 - s * plow * 0.6) + UP * (grab * 0.25 + 0.2 * tuckA * aw));
    legPole[i] = pole;
    solveTwoBone(up, leg, foot, ankle, pole);
    setWorldQuat(foot, mul(q, R.footRest[i]));
  }
  relaxShoulders(0.7);
  // ---- grab
  V3 grabOn(0);
  if (gp) {
    int k = gp->ski;
    double ss = k == 0 ? -1 : 1;
    const Q& q = skiQ_[k];
    grabOn = skiPos[k] + applyQ(V3(0, 0, 1), q) * (gp->along + R.footFwd) + applyQ(V3(1, 0, 0), q) * (-ss * gp->out * 0.055) + applyQ(V3(0, 1, 0), q) * 0.07;
    if (lg) grabOn = grabOn + applyQ(V3(0, 1, 0), q) * 0.06 + applyQ(V3(1, 0, 0), q) * (-ss * gp->out * 0.05);   // (the wrist: the glove itself reaches the edge)
    int arm = gp->hand == 0 ? b[RigModel::lArm] : b[RigModel::rArm];
    for (int it = 0; it < (lg ? 2 : 3); it++) {
      V3 sh = wpos(arm), sp = wpos(b[RigModel::spine1]);
      double shrt = glm::distance(sh, grabOn) - R.armLen * 0.95;
      if (shrt <= 0.005) break;
      V3 a = sh - sp, t = grabOn - sp;
      V3 axis = glm::cross(a, t);
      if (lengthSq(axis) < 1e-8) break;
      rotateWorld(b[RigModel::spine1], normalize(axis), std::min(lg ? 0.24 : 0.35, shrt / glm::length(a)) * grab);
    }
  }
  // chest frame
  V3 tr = wpos(b[RigModel::rArm]) - wpos(b[RigModel::lArm]);
  tr.y = 0;
  if (lengthSq(tr) < 1e-6) tr = right; else tr = normalize(tr);
  torsoR_ = tr;
  const V3 tf = glm::cross(UP, tr);
  torsoF_ = tf;
  // ---- arms
  const double armBob = clamp(-K.ov * 0.035, -0.05, 0.05) * gw;
  for (int i = 0; i < 2; i++) {
    int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    double s = i == 0 ? -1 : 1;
    Plant& pl = plant_[i];
    double t0 = pl.t;
    pl.t = std::min(1.0, pl.t + dt / (0.55 * (Y ? Y->plantDur : 1)));
    if (t0 < 0.25 && pl.t >= 0.25 && !pl.rel && !air) pushFx(FxPole, pl.tip, clamp(spd / 14, 0.25, 1));
    double plantEnv = pl.t < 1 ? std::sin(std::min(1.0, pl.t / 0.25) * PI * 0.5) * (1 - smoothT(pl.t, 0.4, 1)) : 0;
    V3 sh = wpos(arm);
    bool grabbing = gp && i == gp->hand && !fp_;
    V3 tgt = sh;
    {
      double inside = s == sgn(incl) ? al : 0, outside = s == -sgn(incl) ? al : 0;
      double L = R.armLen;
      bool poled = hasPoles_ && !fp_;
      double fpw = fp_ ? 1 : 0;
      double F = L * ((poled ? 0.5 : 0.42) + 0.06 * smoothT(spd, 4, 14) - 0.08 * relax) + plantEnv * (poled ? 0.16 * (Y ? Y->plantReach : 1) : 0) + inside * 0.08 - outside * 0.05
        - charge * 0.3 + 0.22 * popEnv + std::sin(K.t * 0.9 + i * 2.6) * 0.025 * gw;
      double U = -L * ((poled ? 0.56 : 0.6) + 0.08 * fpw + 0.06 * relax) + plantEnv * (poled ? 0.06 * (Y ? Y->plantReach : 1) : 0) + inside * 0.07 - outside * 0.02 - charge * 0.04 + 0.3 * popEnv + armBob
        + std::sin(K.t * 1.3 + i * 2.1) * 0.022 * gw;
      double O = (poled ? 0.19 : 0.16) + 0.1 * fpw + plow * 0.1 + askid * 0.12 + charge * 0.1 + 0.03 * relax + outside * 0.12 - inside * 0.03;
      if (Y) { F += Y->armF; U += Y->armU; O += Y->armO; }
      ArmS& A = armS_[i];
      if (!K.armInit) { A.F = F; A.U = U; A.O = O; A.vF = A.vU = A.vO = 0; }
      double hh = std::min(dt, 0.05);
      A.vF += ((F - A.F) * 110 - A.vF * 17) * hh; A.F += A.vF * hh;
      A.vU += ((U - A.U) * 110 - A.vU * 17) * hh; A.U += A.vU * hh;
      A.vO += ((O - A.O) * 110 - A.vO * 17) * hh; A.O += A.vO * hh;
      F = A.F; U = A.U; O = A.O;
      F += 0.03 * tk; U += 0.02 * tk; O -= 0.02 * tk;
      tgt = tgt + tf * F + UP * U + tr * (s * O);
      if (aw > 0) {
        double sw = std::fabs(spin), fr = gp && !grabbing ? grab : 0;
        double wob = std::sin(K.t * 4.2 + i * 1.7) * 0.05 * (1 - prep) * (1 - sw);
        V3 ta = sh + tf * (0.14 - sw * 0.08 - fr * 0.24 + 0.24 * prep + 0.22 * popEnv) + UP * (-0.12 + sw * 0.1 + fr * 0.14 - 0.16 * prep + wob + 0.25 * popEnv)
          + tr * (s * (0.42 + sw * 0.12 + fr * 0.16 - 0.22 * prep));
        tgt = vlerp(tgt, ta, aw);
      }
    }
    if (grabbing) tgt = vlerp(tgt, grabOn, grab);
    V3 elbow = normalize(tr * (s * (0.55 - 0.1 * tk)) + UP * (-0.75) + tf * (-0.4 + 0.15 * tk));
    solveTwoBone(arm, fore, hand, tgt, elbow);
    if (grabbing && grab > 0.5) {
      int k = gp->ski;
      double ss = k == 0 ? -1 : 1;
      const Q& q = skiQ_[k];
      V3 skiL = applyQ(V3(1, 0, 0), q), skiUp = applyQ(V3(0, 1, 0), q);
      aimHand(i, -skiUp + fwd * 0.25, skiL * (ss * gp->out));
    } else if (hasPoles_ && !fp_) {
      aimHand(i, tf + tr * (-s * 0.35) + UP * (-0.15), tr * (-s));
    } else if (fp_) {
      aimHand(i, tf * 0.25 + UP * (-1.0) + tr * (s * 0.08), tr * (-s));
    } else {
      aimHand(i, tf + UP * (-0.45) + tr * (s * 0.12), UP * (-1.0) + tr * (-s * 0.5));
    }
  }
  K.armInit = true;
  rotateWorld(b[RigModel::neck], right, flex * (lg ? 0.45 : 0.7) + grab * (lg ? 0.1 : 0.3));
  if (tk > 0.01) { rotateWorld(b[RigModel::neck], right, 0.2 * tk); rotateWorld(b[RigModel::head], right, 0.3 * tk); }
  if (spin != 0) rotateWorld(b[RigModel::head], UP, spin * 0.45);
  // ---- (native) the animator's clips over it: not in a tuck, a snowplough, a hockey stop or a grab (those poses are
  // the procedural ones above)
  if (R.ski) {
    SkiLayerIn L;
    L.sf = sf; L.sr = sr; L.h = h; L.aw = aw; L.charge = charge; L.spd = spd; L.tl = tl; L.nf = nf * gw; L.inc = K.inc * gw; L.spinVel = st.spinVel; L.air = air;
    L.plow = plow; L.legLean = legLean; L.tuckA = tuckA; L.pop = popEnv; L.prep = prep;
    L.weight = 1 - grab;   // (a skid keeps the animator's body: the old hockey-stop crouch read as a squat in every hard turn)
    L.tuck = tk * (1 - smoothT(std::fabs(K.inc), 0.04, 0.2)) * smoothT(spd, 5, 12);   // (a tuck is for speed: pushing off it is the stance)
    L.pole[0] = legPole[0]; L.pole[1] = legPole[1];
    skiClipLayer(st, L);
    V3 tr2 = wpos(b[RigModel::rArm]) - wpos(b[RigModel::lArm]);
    tr2.y = 0;
    if (lengthSq(tr2) > 1e-6) { torsoR_ = normalize(tr2); torsoF_ = glm::cross(UP, torsoR_); }
  }
  if (st.rattle > 0.01) {   // (knocked about by the boughs: the trunk jerks, the head after it, the arms fly up in front of the face)
    const double a = st.rattle, t = K.t;
    auto w = [&](double f, double g, double c) { return std::sin(t * f + c) * 0.6 + std::sin(t * g + c * 1.7) * 0.4; };
    rotateWorld(b[RigModel::spine1], right, a * (0.050 * w(83, 57, 0.4) - 0.10));
    rotateWorld(b[RigModel::spine1], UP, a * 0.075 * w(71, 47, 1.3));
    rotateWorld(b[RigModel::spine2], fwd, a * 0.060 * w(64, 91, 2.2));
    rotateWorld(b[RigModel::head], right, a * (0.070 * w(77, 52, 3.1) + 0.06));
    rotateWorld(b[RigModel::head], UP, a * 0.085 * w(59, 88, 4.0));
    if (!fp_) for (int i = 0; i < 2; i++) {
      const double s = i ? 1 : -1;
      rotateWorld(b[i ? RigModel::rArm : RigModel::lArm], right, a * (0.20 + 0.10 * w(68, 93, 5.0 + i * 2.1)));
      rotateWorld(b[i ? RigModel::rArm : RigModel::lArm], UP, a * s * 0.09 * w(79, 49, 6.0 + i));
    }
  }
  if (st.lookYaw != 0) rotateWorld(b[RigModel::head], UP, clamp(st.lookYaw, -1.2, 1.2) * 0.7);
  if (st.lookPitch != 0) rotateWorld(b[RigModel::head], right, -st.lookPitch * 0.5);
}

// ------------------------------------------------------------------- crashes
void SkierRig::poseFall(double dt, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const V3 root = rootPos;
  const int side = st.fallSide != 0 ? st.fallSide : 1;
  const double ball = st.hasFall ? clamp(st.fall.ball, 0, 1) : 0;
  const double g = st.hasFall ? clamp(st.fall.getUp, 0, 1) : 0;
  FallPose P = mixPose(FP_LIE, FP_BALL, ball);
  if (g > 0) {
    FallPose p2 = mixPose(P, FP_CROUCH, smoothT(g, 0, 0.62));
    FallPose stand = FP_STAND;
    stand.hipH = R.hipRest.y * 0.81;
    P = mixPose(p2, stand, smoothT(g, 0.55, 1));
  }
  // head first on the belly (Player::fallTick's slide): stretched out, the arms flung forward, the head up, the knees
  // bent so that the skis trail over the snow behind
  const double sl = st.hasFall ? (1 - smoothT(std::fabs(std::remainder(st.fall.pitch - PI / 2, TAU)), 0.25, 0.9)) * (1 - smoothT(std::fabs(st.fall.roll), 0.4, 1.1)) * (1 - 0.7 * ball) * (1 - smoothT(g, 0, 0.2)) : 0;
  P.flex *= 1 - sl; P.curl = P.curl * (1 - sl) - 0.22 * sl; P.neck = P.neck * (1 - sl) - 0.45 * sl;
  V3 hip = root + UP * P.hipH + fwd * P.hipF;
  setWorldPos(b[RigModel::hips], hip);
  rotateWorld(b[RigModel::hips], right, -P.flex);
  fixPosture(right);
  rotateWorld(b[RigModel::spine1], right, -P.curl * 0.6);
  rotateWorld(b[RigModel::spine2], right, -P.curl * 0.4);
  const V3 n = st.hasNormal ? st.normal : UP;
  const Q footQ = mul(skiQuat(fwd, n, 0), axisAngle(X_AXIS, ball * 0.35));
  // (native: the flailing dies away in a third of a second when the slide is over: arms and legs went from the middle of a
  // swing to lying still from one frame to the next, half a metre)
  const double flT = clamp(st.flail, 0, 1);
  if (!live() || fallFresh_) flail_ = flT; else flail_ += (flT - flail_) * (1 - std::exp(-dt * 9));
  fallFresh_ = false;
  const double fl = flail_ < 0.01 ? 0 : flail_, ft = time_;
  for (int i = 0; i < 2; i++) {
    int up = b[i == 0 ? RigModel::lUp : RigModel::rUp], leg = b[i == 0 ? RigModel::lLeg : RigModel::rLeg], foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    double s = i == 0 ? -1 : 1;
    V3 ankle = root + fwd * (P.footF + R.footFwd) + right * (s * P.footW);
    ankle.y = ground(ankle.x, ankle.z, root.y + 0.5);
    ankle = ankle + n * (P.footH + R.ankleH + 0.03);
    // (native) lying still, nobody is a plank: the upper knee falls forward onto the snow, the lower leg trails
    if (live()) {
      const double limp = (1 - ball) * (1 - smoothT(g, 0, 0.35));
      if (s == side) ankle = ankle + fwd * (-0.1 * limp);
      else ankle = ankle + (fwd * 0.2 + UP * 0.2 + right * (side * 0.1)) * limp;
    }
    if (fl > 0.01) ankle = ankle + fwd * (std::sin(ft * 9.5 + i * 2.6) * 0.2 * fl) + UP * ((0.12 + std::sin(ft * 7.3 + i * 1.9) * 0.12) * fl) + right * (s * 0.1 * fl);
    if (sl > 0.001) {
      const double a = 1.15 + 0.16 * std::sin(ft * 6.3 + i * 2.2);
      const V3 kick = wpos(up) + right * (s * 0.05) - UP * (R.thighLen * 0.98 + R.shinLen * std::cos(a)) - fwd * (R.shinLen * std::sin(a));
      ankle = vlerp(ankle, kick, sl);
    }
    V3 pole = normalize(fwd + right * (s * P.knee) + UP * (ball * 0.3));
    solveTwoBone(up, leg, foot, ankle, pole);
    setWorldQuat(foot, mul(mul(footQ, axisAngle(X_AXIS, 1.15 * sl)), R.footRest[i]));
  }
  relaxShoulders();
  for (int i = 0; i < 2; i++) {
    int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    double s = i == 0 ? -1 : 1;
    const double* a = s == side ? P.g : P.t;
    V3 sh = wpos(arm);
    V3 tgt = sh + fwd * a[0] + UP * a[1] + right * (s * a[2]);
    if (sl > 0.001) tgt = vlerp(tgt, sh + UP * (R.armLen * (0.80 + 0.07 * std::sin(ft * 5.1 + i * 2))) + fwd * (R.armLen * 0.22) + right * (s * R.armLen * (0.34 + 0.08 * std::sin(ft * 4.3 + i))), sl);
    if (fl > 0.01) {
      double ph = ft * (10.5 + i * 2.3) + i * 2.1;
      tgt = vlerp(tgt, sh, 0.35 * fl) + UP * ((0.35 + std::sin(ph) * 0.3) * fl) + fwd * (std::cos(ph * 0.8) * 0.3 * fl) + right * (s * (0.3 + 0.15 * std::sin(ph * 1.3)) * fl);
    }
    V3 elbow = normalize(right * s + UP * (-0.6 * (1 - sl)) + fwd * (-0.4));
    solveTwoBone(arm, fore, hand, tgt, elbow);
    relaxHand(i, normalize(-UP + right * (-s * 0.5)), 0.1);
  }
  rotateWorld(b[RigModel::neck], right, P.neck + (fl > 0.01 ? (std::sin(ft * 8.2) * 0.3 - 0.15) * fl : 0));
  if (fl > 0.01) rotateWorld(b[RigModel::head], fwd, std::sin(ft * 6.1 + 1) * 0.3 * fl);
  skiPosOk_ = false;
}

// "Lay the posed body onto the snow: tumble/roll rotation about the center of mass, then the lowest point (head, limbs,
// ski tips...) rests on the surface."
void SkierRig::placeFallen(double dt, const RigState& st) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const V3 root = rootPos;
  const double pitch = st.hasFall ? st.fall.pitch : 0;
  const double roll = st.hasFall ? st.fall.roll : (st.fallSide != 0 ? st.fallSide : 1) * PI / 2 * smoothT(st.fallT, 0, 1);
  const double hd = st.hasFallHeading ? st.fallHeading : st.heading;
  V3 fwdT(std::sin(hd), 0, std::cos(hd)), rightT(-std::cos(hd), 0, std::sin(hd));
  Q qa = axisAngle(rightT, -pitch), qb = axisAngle(fwdT, roll);
  Q qc = mul(qb, qa);
  V3 C = wpos(b[RigModel::hips]) + UP * 0.05;
  rotateBody(qc, C, false);
  const double yHint = root.y + 0.6;
  double minC = 1e300;
  int low = -1;
  static const std::pair<int, double> PROBE[] = {{RigModel::head, 0.13}, {RigModel::neck, 0.1}, {RigModel::spine2, 0.16}, {RigModel::spine0, 0.15}, {RigModel::hips, 0.14},
    {RigModel::lUp, 0.1}, {RigModel::rUp, 0.1}, {RigModel::lLeg, 0.07}, {RigModel::rLeg, 0.07}, {RigModel::lFoot, 0.07}, {RigModel::rFoot, 0.07}
  };   // (not the arms: an arm reaching down must not prop the whole body up in the air; the hands are laid on the snow below)
  for (auto& [k, r] : PROBE) {
    V3 p = wpos(b[k]);
    double c = p.y - r - ground(p.x, p.z, yHint);
    if (c < minC) { minC = c; low = b[k]; }
  }
  {
    V3 hp = wpos(b[RigModel::head]);
    V3 dir = normalize(hp - wpos(b[RigModel::neck]));
    V3 p = hp + dir * 0.17;
    double c = p.y - 0.08 - ground(p.x, p.z, yHint);
    if (c < minC) { minC = c; low = b[RigModel::head]; }
  }
  for (int i = 0; i < 2; i++) {
    if (!hasSkis_ || !skis[i].visible) continue;
    int foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    Q q = mul(wquat(foot), R.footRestInv[i]);
    V3 up = applyQ(V3(0, 1, 0), q), f = applyQ(V3(0, 0, 1), q);
    V3 rp = wpos(foot) + up * (-R.ankleH - 0.03);
    for (double e : {-SKI_LENGTH / 2, SKI_LENGTH / 2}) {
      V3 p = rp + f * e;
      double c = p.y - 0.02 - ground(p.x, p.z, yHint);
      if (c < minC) { minC = c; low = -1; }
    }
  }
  const double D = -minC - 0.02;
  if (st.fallAir) { fallLift_ = std::max(0.0, D); fallLiftV_ = 0; }
  else if (D >= fallLift_) {
    if (fallLiftV_ < -2 && low >= 0) { V3 p = wpos(low); pushFx(FxImpact, V3(p.x, p.y + D, p.z), clamp(-fallLiftV_ / 6, 0.2, 1)); }
    fallLift_ += (D - fallLift_) * (1 - std::exp(-dt * 30));
    fallLiftV_ = 0;
  } else {
    fallLiftV_ -= 9.81 * dt;
    fallLift_ = std::max(D, fallLift_ + fallLiftV_ * dt);
  }
  V3 hp = wpos(b[RigModel::hips]);
  hp.y += fallLift_;
  setWorldPos(b[RigModel::hips], hp);
  // the hands: on the snow, never through it
  for (int i = 0; i < 2; i++) {
    const int arm = b[i == 0 ? RigModel::lArm : RigModel::rArm], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore], hand = b[i == 0 ? RigModel::lHand : RigModel::rHand];
    V3 h = wpos(hand);
    const double gy = ground(h.x, h.z, yHint) + 0.06;
    if (h.y < gy) { h.y = gy; solveTwoBone(arm, fore, hand, h, normalize(UP + (wpos(fore) - wpos(arm)) * 0.3)); }
  }
}

void SkierRig::flipBody(const RigState& st) {
  const double h = st.hasFlipHeading ? st.flipHeading : st.heading;
  Q q = axisAngle(V3(-std::cos(h), 0, std::sin(h)), -st.flip);
  V3 C = wpos(M_->b[RigModel::hips]) + UP * 0.08;
  rotateBody(q, C, true);
}

void SkierRig::rotateBody(const Q& q, const V3& C, bool gear) {
  int hips = M_->b[RigModel::hips];
  V3 hp = applyQ(wpos(hips) - C, q) + C;
  Q hq = mul(q, wquat(hips));
  setWorldPos(hips, hp);
  setWorldQuat(hips, hq);
  if (gear) {
    for (auto* o : {&skis[0], &skis[1], &poles[0], &poles[1]}) {
      bool present = (o == &skis[0] || o == &skis[1]) ? hasSkis_ : hasPoles_;
      if (!present) continue;
      o->p = applyQ(o->p - C, q) + C;
      o->q = mul(q, o->q);
    }
  }
}

Q SkierRig::skiQuat(const V3& fwd, const V3& nn, double edge) const {
  V3 up = normalize(nn);
  V3 f = normalize(V3(fwd.x, -(up.x * fwd.x + up.z * fwd.z) / std::max(0.05, up.y), fwd.z));
  V3 r = normalize(glm::cross(up, f));
  Q q = basisQuat(r, up, f);
  if (edge != 0) q = mul(axisAngle(f, edge), q);
  return q;
}

// "Skis in an A-frame on the back (tips together above the head, tails apart), bases resting on the jacket"
void SkierRig::placeOnBack(const V3& fwd) {
  const RigModel& R = *M_;
  const int* b = R.b;
  V3 chest = wpos(b[RigModel::spine2]), lowP = wpos(b[RigModel::spine0]), hp = wpos(b[RigModel::hips]);
  V3 up = normalize(wpos(b[RigModel::neck]) - lowP);
  V3 back = normalize(-fwd + up * glm::dot(fwd, up));
  V3 side = normalize(glm::cross(up, back));
  double moveW = mode_ == Mode::Move ? 1 - (M_->clips[0].ok ? clipW_[0] : 0) : gait_.move;
  double runW = mode_ == Mode::Move ? (M_->clips[2].ok ? clipW_[2] : 0) : gait_.run;
  V3 top = chest + back * (R.backDepth * 0.82 + 0.035 + 0.012 * moveW);
  V3 bot = hp + back * (R.seatDepth * 0.82 + 0.04 + 0.012 * moveW);
  V3 axis = normalize(top - bot);
  if (glm::dot(axis, up) < 0.8) axis = up;
  V3 tipEnd = top + axis * 0.94;
  if (runW > 0.01) axis = applyAxisAngle(axis, side, -0.04 * runW);
  V3 face = normalize(glm::cross(side, axis));
  for (int i = 0; i < 2; i++) {
    double s = i == 0 ? 1 : -1;
    V3 tip = applyAxisAngle(axis, face, -s * 0.04);
    V3 x = -normalize(glm::cross(face, tip));
    skis[i].q = basisQuat(x, -face, tip);
    skis[i].p = tipEnd + axis * (-SKI_LENGTH / 2) + side * (s * 0.05);
  }
  if (hasPoles_)
    for (int i = 0; i < 2; i++) {
      double s = i == 0 ? 1 : -1;
      poles[i].p = tipEnd + face * 0.03 + side * (s * 0.025) + axis * (-0.58);
      poles[i].q = fromUnitVectors(V3(0, -1, 0), applyAxisAngle(-axis, face, s * 0.05));
    }
}

V3 SkierRig::plateSpot(const V3& fwd) const {
  const int* b = M_->b;
  const V3 hip = (wpos(b[RigModel::lUp]) + wpos(b[RigModel::rUp])) * 0.5, knee = (wpos(b[RigModel::lLeg]) + wpos(b[RigModel::rLeg])) * 0.5;
  // (the user, Dec 30 2026: "the lift thing shouldn be lagging through his leg": flat against the back of both thighs,
  // just touching the cloth, wherever the legs are and however thick the trousers)
  static const std::array<double, 2> K = [] { std::array<double, 2> k{0.45, 0.018}; if (const char* e = std::getenv("SKI_LEGACY_PLATE")) std::sscanf(e, "%lf,%lf", &k[0], &k[1]); return k; }();
  const V3 leg = normalize(knee - hip), back = normalize(-fwd + leg * glm::dot(fwd, leg));
  return vlerp(hip, knee, K[0]) + back * (M_->thighBack + K[1]);
}

V3 SkierRig::stickSpot(const V3& fwd, const V3& n, double s, V3& down) const {
  // (as DragLifts::submit solves it: the drum BACK metres ahead of the feet, the stick's line passing HOOK before the plate)
  const V3 C = plateSpot(fwd), out = rootPos + fwd * draggear::BACK + UP * (draggear::ROPE - draggear::OUTLET - draggear::BACK * glm::dot(n, fwd) / std::max(0.3, n.y)), v = C - out;
  const double D = std::max(draggear::STICK + 0.05, glm::length(v)), ph = std::asin(std::min(0.9, draggear::HOOK / D));
  const V3 vn = normalize(v), F = normalize(fwd - vn * glm::dot(fwd, vn));
  down = vn * std::cos(ph) + F * std::sin(ph);
  return out + down * (D * std::cos(ph) - s);
}

const std::vector<uint8_t>& SkierRig::regions() const {
  if (M_->coatRegion.empty()) {
    std::vector<uint8_t> reg(r_.size(), 0);
    for (int k = 0; k < RigModel::NB; k++) if (M_->b[k] >= 0 && size_t(M_->b[k]) < M_->below.size()) for (int i : M_->below[size_t(M_->b[k])]) reg[size_t(i)] = uint8_t(k);
    for (int j : M_->body->skins[0].joints) M_->coatRegion.push_back(reg[size_t(j)]);
  }
  return M_->coatRegion;
}

// where a thing the closed hand holds runs through it, seen from the wrist: along the fingers, out of the palm
static const std::array<double, 2>& fistHold() {
  static const std::array<double, 2> k = [] { std::array<double, 2> v{0.0615, 0.003}; if (const char* e = std::getenv("SKI_LEGACY_FIST")) std::sscanf(e, "%lf,%lf", &v[0], &v[1]); return v; }();
  return k;
}

bool SkierRig::fist(int i, V3& at, V3& along, V3& ahead) const {
  const RigModel::Hand& hg = M_->hand[i];
  const int h = M_->b[i == 0 ? RigModel::lHand : RigModel::rHand];
  if (!hg.ok || h < 0) return false;
  const Q q = wquat(h);
  ahead = normalize(applyQ(hg.dir, q));
  V3 palm = applyQ(hg.normal, q);
  palm = normalize(palm - ahead * glm::dot(palm, ahead));
  at = wpos(h) + ahead * fistHold()[0] + palm * fistHold()[1];
  along = normalize(glm::cross(ahead, i == 0 ? palm * -1.0 : palm));
  if (i == 0 && onStick_) at = V3(stickFromWrist(dvec3(wpos(h)), glm::dmat3(dvec3(palm) * -1.0, dvec3(along), dvec3(ahead))));
  return true;
}

bool SkierRig::stickHand(V3& at, glm::dmat3& q) const {
  V3 along, ahead;
  if (!onStick_ || !fist(0, at, along, ahead)) return false;
  q = glm::dmat3(glm::cross(dvec3(along), dvec3(ahead)), dvec3(along), dvec3(ahead));
  return true;
}

// how far down the stick from HOLD the hand goes (Jan 2 2027, the user: "the womans grip on the button luft looks very weird": at
// HOLD her fist was level with her chin, the arm stiff, the shoulders twisted after it): never higher than the breast,
// whoever it is. spot: the stick at HOLD; dn: down along it
static double holdDrop(const V3& shoulder, double arm, const V3& spot, const V3& dn) {
  return clamp((spot.y - (shoulder.y - 0.50 * arm)) / std::max(0.4, -dn.y), 0.0, draggear::HOLD - 0.46);
}

// pulled up a button lift: standing on the skis, leaning back a little against the plate, the knees soft, one hand on the
// stick, in the other both poles
void SkierRig::towLayer(const RigState& st, const V3& fwd, const V3& right) {
  const int* b = M_->b;
  const double w = st.tow;
  const int up[2] = {b[RigModel::lUp], b[RigModel::rUp]}, leg[2] = {b[RigModel::lLeg], b[RigModel::rLeg]}, ft[2] = {b[RigModel::lFoot], b[RigModel::rFoot]};
  V3 an[2]; Q fq[2];
  for (int i = 0; i < 2; i++) { an[i] = wpos(ft[i]); fq[i] = wquat(ft[i]); }
  // (upright first: whatever bend poseSki gave the trunk, then back against the pull)
  const V3 hips = wpos(b[RigModel::hips]), chest = wpos(b[RigModel::neck] >= 0 ? b[RigModel::neck] : b[RigModel::head]);
  const V3 t = normalize(chest - hips);
  const double lean = std::atan2(glm::dot(t, fwd), t.y);   // (forward +)
  {   // (standing tall: the legs nearly straight, only the knees kept soft)
    double up2 = 0;
    for (int i = 0; i < 2; i++) { const V3 h = wpos(up[i]); const double L = glm::length(wpos(leg[i]) - h) + glm::length(an[i] - wpos(leg[i])); up2 += (0.965 * L - glm::length(h - an[i])) * 0.5; }
    setWorldPos(b[RigModel::hips], wpos(b[RigModel::hips]) + UP * (clamp(up2, 0.0, 0.25) * w));
  }
  rotateBody(axisAngle(right, 0.125 * w), (an[0] + an[1]) * 0.5, false);
  rotateWorld(b[RigModel::hips], right, 0.35 * w * (lean + 0.02));
  if (b[RigModel::spine1] >= 0) rotateWorld(b[RigModel::spine1], right, 0.55 * w * (lean + 0.02));
  if (b[RigModel::neck] >= 0) rotateWorld(b[RigModel::neck], right, -0.10 * w);
  for (int i = 0; i < 2; i++) {
    solveTwoBone(up[i], leg[i], ft[i], an[i], fwd + right * (i ? 0.16 : -0.16));
    setWorldQuat(ft[i], fq[i]);
  }
  // the left hand on the stick's rubber grip in front of the chest
  V3 dn(0);
  V3 grip = stickSpot(fwd, st.hasNormal ? st.normal : UP, draggear::HOLD, dn);
  grip += dn * holdDrop(wpos(b[RigModel::lArm]), M_->armLen > 0.2 ? M_->armLen : 0.5, grip, dn);
  // (a fist round it, thumb up: the stick runs through the palm, square to the fingers)
  const V3 ahead = normalize(fwd - dn * glm::dot(fwd, dn)), in = normalize(right - dn * glm::dot(right, dn));
  const V3 fing = normalize(ahead * 0.88 + in * 0.47), pole = UP * -0.9 - right * 0.55;
  const double ua = glm::length(wpos(b[RigModel::lFore]) - wpos(b[RigModel::lArm])), fa = glm::length(wpos(b[RigModel::lHand]) - wpos(b[RigModel::lFore]));
  StickGrip G;   // (the sculpted glove's: player/stick_glove.h)
  auto hold = [&](const V3& g) { G = stickGrip(dvec3(wpos(b[RigModel::lArm])), dvec3(g), dvec3(dn) * -1.0, dvec3(fing), ua, fa, dvec3(pole)); return g - V3(G.wrist); };
  V3 inFist(0);
  // (the hand always really round it, the elbow still a little bent: where the arm is too short for that the fist goes
  // lower down the stick, and what is still missing the shoulder comes forward)
  const double arm = (M_->armLen > 0.2 ? M_->armLen : 0.5) * 0.955;
  double turned = 0, bent = 0;
  for (int k = 0; k < 6; k++) {
    inFist = hold(grip);
    const V3 d = grip - inFist - wpos(b[RigModel::lArm]);
    const double q = glm::dot(d, d) - arm * arm, p = glm::dot(d, dn);
    if (q <= 1e-4) break;
    const double low = clamp(p < 0 ? (p * p > q ? -p - std::sqrt(p * p - q) : -p) : 0.0, 0.0, 0.20);
    const double over = std::sqrt(glm::dot(d + dn * low, d + dn * low)) - arm;
    if (over < 0.004 || k == 5) { grip += dn * low; break; }
    const double y = std::min(0.34, turned + 0.7 * over / 0.17) - turned, f = std::min(0.16, bent + 0.4 * over / 0.42) - bent;
    turned += y; bent += f;
    const int sp = b[RigModel::spine1] >= 0 ? b[RigModel::spine1] : b[RigModel::hips];
    rotateWorld(sp, UP, -y * w); rotateWorld(sp, right, -f * w);   // (the left shoulder forward, the trunk a little too)
    rotateWorld(b[RigModel::head], UP, y * w); rotateWorld(b[RigModel::head], right, f * w);
  }
  inFist = hold(grip);
  solveTwoBone(b[RigModel::lArm], b[RigModel::lFore], b[RigModel::lHand], vlerp(wpos(b[RigModel::lHand]), grip - inFist, w), pole);
  aimHand(0, V3(G.q[2]), V3(G.q[0]) * -1.0, w);
  static const bool dbg = std::getenv("SKI_LEGACY_POLELOG") != nullptr;
  if (dbg && w > 0.99) { const V3 g = wpos(b[RigModel::lHand]) + inFist - grip; SL_INFO("[tow] fist off the stick %.3f, turned %.2f bent %.2f, %.2f above the plate, arm %.3f used %.3f", glm::length(g - dn * glm::dot(g, dn)), turned, bent, draggear::HOLD - glm::dot(grip - stickSpot(fwd, st.hasNormal ? st.normal : UP, draggear::HOLD, dn), dn), arm, glm::length(wpos(b[RigModel::lHand]) - wpos(b[RigModel::lArm]))); }
  // the right one low beside the hip, the poles in it
  const V3 hr = wpos(b[RigModel::rUp]) + right * 0.24 + fwd * 0.13 - UP * 0.02;
  solveTwoBone(b[RigModel::rArm], b[RigModel::rFore], b[RigModel::rHand], vlerp(wpos(b[RigModel::rHand]), hr, w), -fwd + right * 0.35);
  aimHand(1, normalize(fwd * 0.75 - UP * 0.55), -right);
}

// Into a cabin and out of it: every foot where the planner has it (game/cabin_step.cpp), the hips as high as both legs
// reach, the trunk over the front foot, the eyes on the step, a hand on the door post.
void SkierRig::stepLayer(const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const StepPose& S = st.step;
  const double w = clamp(S.w, 0, 1), BALL = 0.13;
  const int up[2] = {b[RigModel::lUp], b[RigModel::rUp]}, leg[2] = {b[RigModel::lLeg], b[RigModel::rLeg]}, ft[2] = {b[RigModel::lFoot], b[RigModel::rFoot]};
  V3 to[2], toe[2];
  for (int i = 0; i < 2; i++) {
    toe[i] = V3(std::sin(S.yaw[i]), 0, std::cos(S.yaw[i]));
    const double c = std::cos(S.heel[i]), s = std::sin(S.heel[i]), o = S.heel[i] >= 0 ? BALL : -0.05;   // (up over the ball of the foot; the toes up over the heel)
    to[i] = V3(S.foot[i]) + toe[i] * (R.footFwd + o) + toe[i] * (-o * c + R.ankleH * s) + UP * (o * s + R.ankleH * c);
    to[i] = vlerp(wpos(ft[i]), to[i], w);
  }
  const int hips = b[RigModel::hips];
  V3 h = wpos(hips);
  h.y += (rootPos.y + R.ankleH + R.legLen * 0.99 + R.upLegDrop - h.y) * w;
  setWorldPos(hips, h);
  rotateWorld(b[RigModel::spine1], right, -0.65 * S.lean * w);
  if (b[RigModel::spine2] >= 0) rotateWorld(b[RigModel::spine2], right, -0.35 * S.lean * w);
  rotateWorld(b[RigModel::head], right, -(S.look - 0.5 * S.lean) * w);
  double drop = 0;
  for (int i = 0; i < 2; i++) {
    const V3 d = wpos(up[i]) - to[i];
    const double L = R.legLen * 0.992, z = std::min(L * 0.95, std::hypot(d.x, d.z));
    drop = std::max(drop, d.y - std::sqrt(L * L - z * z));
  }
  if (drop > 0) { h.y -= std::min(drop, 0.34) * w; setWorldPos(hips, h); }
  for (int i = 0; i < 2; i++) {
    const Q was = wquat(ft[i]), rest = mul(mul(axisAngle(UP, S.yaw[i] - (i ? 0.08 : -0.08)), axisAngle(X_AXIS, S.heel[i])), R.footRest[i]);
    solveTwoBone(up[i], leg[i], ft[i], to[i], normalize(vlerp(fwd, toe[i], 0.6) + right * (i ? 0.08 : -0.08)));
    setWorldQuat(ft[i], three::slerp(was, rest, w));
    if (R.toe[i] >= 0 && S.heel[i] > 0.02) rotateWorld(R.toe[i], -right, -S.heel[i] * 0.85 * w);   // (the toes stay flat on the ground)
  }
  if (S.hand > 0.01) {
    const int i = S.side, arm = b[i ? RigModel::rArm : RigModel::lArm], fore = b[i ? RigModel::rFore : RigModel::lFore], hand = b[i ? RigModel::rHand : RigModel::lHand];
    const V3 sh = wpos(arm), at = V3(S.handAt);
    const double far = glm::length(at - sh), k = S.hand * w * (1 - smoothT(far, R.armLen * 1.05, R.armLen * 1.5));
    if (k > 0.01) {
      const V3 p = far > R.armLen * 0.97 ? sh + (at - sh) * (R.armLen * 0.97 / far) : at;
      solveTwoBone(arm, fore, hand, vlerp(wpos(hand), p, k), normalize(right * (i ? 0.6 : -0.6) - UP - fwd * 0.2));
      if (k > 0.3) aimHand(i, normalize(at - sh + UP * 0.5), right * (i ? -1.0 : 1.0));
    }
  }
}

// Down onto a lift's seat as it comes from behind, and up off it: the hips go back and down (or forward and up), the trunk
// leans over the feet meanwhile, and those stay on the snow until the seat carries them off. In the seat's own moving frame.
void SkierRig::easeSeat(double dt, const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  const bool down = ease_.down;
  const double LONG = down ? 1.05 : 0.8;
  ease_.t = std::min(1.0, ease_.t + dt / LONG);
  if (ease_.t >= 1) return;
  const double T = ease_.t * LONG;
  const double along = down ? smoothT(T, 0.0, 0.46) : smoothT(T, 0.10, 0.62), high = down ? smoothT(T, 0.05, 0.58) : smoothT(T, 0.18, 0.78);
  const double turn = down ? smoothT(T, 0.0, 0.62) : smoothT(T, 0.10, 0.78), feet = down ? smoothT(T, 0.40, 1.05) : smoothT(T, 0.0, 0.32), slid = down ? smoothT(T, 0.0, 0.50) : feet;   // (the seat's edge comes in behind the knees: the skis glide forward on the snow first, then lift off it)
  const double lean = std::sin(PI * clamp(T / (down ? 0.70 : 0.78), 0, 1));
  const int hips = b[RigModel::hips], up[2] = {b[RigModel::lUp], b[RigModel::rUp]}, leg[2] = {b[RigModel::lLeg], b[RigModel::rLeg]}, ft[2] = {b[RigModel::lFoot], b[RigModel::rFoot]};
  static thread_local std::vector<Q> to;
  to.assign(r_.size(), Q(1, 0, 0, 0));
  for (int i : R.bones) to[size_t(i)] = wquat(i);
  V3 d = (down ? st.seat : rootPos) - ease_.from;
  if (!down) d.y = 0;   // (your place goes from the seat's height to the snow's at once; the body comes up from where it sat)
  const V3 hp = wpos(hips), an[2] = {wpos(ft[0]), wpos(ft[1])}, h0 = ease_.hips + d;
  setWorldPos(hips, V3(h0.x + (hp.x - h0.x) * along, h0.y + (hp.y - h0.y) * high, h0.z + (hp.z - h0.z) * along));
  for (int i : R.bones) setWorldQuat(i, three::slerp(ease_.q[size_t(i)], to[size_t(i)], turn));
  if (b[RigModel::spine1] >= 0) rotateWorld(b[RigModel::spine1], right, -0.34 * lean);
  rotateWorld(b[RigModel::head], right, 0.22 * lean);
  for (int i = 0; i < 2; i++) {
    const V3 a0 = ease_.foot[i] + d, a(a0.x + (an[i].x - a0.x) * slid, a0.y + (an[i].y - a0.y) * feet, a0.z + (an[i].z - a0.z) * slid);
    solveTwoBone(up[i], leg[i], ft[i], a, fwd + right * (i ? 0.14 : -0.14));
    setWorldQuat(ft[i], three::slerp(ease_.q[size_t(ft[i])], to[size_t(ft[i])], feet));
  }
}

// The button lift's stick comes past from behind: a look back over the left shoulder, the left hand has it; it is drawn down
// in front, the eyes on its plate, and the knees go apart to let that in between.
void SkierRig::reachLayer(const RigState& st, const V3& fwd, const V3& right) {
  const int* b = M_->b;
  const double turn = st.reach * (1 - smoothT(st.drawn, 0.02, 0.40)), look = st.reach * smoothT(st.drawn, 0.10, 0.42) * (1 - smoothT(st.drawn, 0.78, 1.0));
  const double part = smoothT(st.drawn, 0.34, 0.62) * (1 - smoothT(st.drawn, 0.80, 1.0));
  const int up[2] = {b[RigModel::lUp], b[RigModel::rUp]}, leg[2] = {b[RigModel::lLeg], b[RigModel::rLeg]}, ft[2] = {b[RigModel::lFoot], b[RigModel::rFoot]};
  V3 an[2]; Q fq[2];
  for (int i = 0; i < 2; i++) { an[i] = wpos(ft[i]); fq[i] = wquat(ft[i]); }
  setWorldPos(b[RigModel::hips], wpos(b[RigModel::hips]) - UP * (0.05 * part) - fwd * (0.05 * part));
  rotateWorld(b[RigModel::hips], UP, 0.16 * turn);
  if (b[RigModel::spine0] >= 0) rotateWorld(b[RigModel::spine0], UP, 0.22 * turn);
  if (b[RigModel::spine1] >= 0) { rotateWorld(b[RigModel::spine1], UP, 0.30 * turn); rotateWorld(b[RigModel::spine1], right, -0.20 * part); }
  rotateWorld(b[RigModel::head], UP, 0.55 * turn);
  rotateWorld(b[RigModel::head], right, -0.55 * look);
  for (int i = 0; i < 2; i++) { solveTwoBone(up[i], leg[i], ft[i], an[i], fwd + right * ((i ? 1 : -1) * (0.16 + 0.55 * part))); setWorldQuat(ft[i], fq[i]); }
  V3 sh = wpos(b[RigModel::lArm]);
  const double arm = M_->armLen > 0.2 ? M_->armLen * 0.98 : 0.5, r = arm + 0.060;
  // (always on the stick: where it is too far off the hand slides along it, and what is still missing you lean over to it)
  const double less = holdDrop(sh, M_->armLen > 0.2 ? M_->armLen : 0.5, st.reachP, st.reachDn) * smoothT(st.drawn, 0.50, 1.0);   // (to where the riding pose holds it)
  const double above = 0.36 + (draggear::HOLD - 0.36) * smoothT(st.drawn, 0.50, 1.0) - less;   // (as DragLifts::stickHand has it)
  const V3 held = st.reachP + st.reachDn * less;
  V3 spot = held;
  double bent = 0, tilt = 0, yawed = 0;
  for (int k = 0; k < 5; k++) {
    sh = wpos(b[RigModel::lArm]); spot = held;
    const V3 d = spot - sh;
    const double p = glm::dot(d, st.reachDn), q = glm::dot(d, d) - r * r;
    if (q > 0) { const double D = p * p - q, e = D > 0 ? std::sqrt(D) : 0.0; spot += st.reachDn * clamp(p < 0 ? -p - e : -p + e, above - 1.12, std::min(0.5, above - 0.16)); }
    const V3 v = spot - sh;
    const double over = glm::length(v) - r;
    if (over < 0.004 || k == 4) break;
    const V3 mv = v * (over / glm::length(v));
    const double y = clamp(yawed + 0.6 * glm::dot(mv, fwd) / 0.17, 0, 0.50) - yawed, f = clamp(bent + (glm::dot(mv, fwd) - y * 0.17) / 0.40, 0, 0.38) - bent, t = clamp(tilt + glm::dot(mv, right) / 0.40, -0.24, 0.12) - tilt;
    bent += f; tilt += t; yawed += y;
    const int sp = b[RigModel::spine1] >= 0 ? b[RigModel::spine1] : b[RigModel::hips];
    rotateWorld(sp, UP, -y * st.reach);   // (the left shoulder forward)
    rotateWorld(b[RigModel::head], UP, 0.8 * y * st.reach);
    rotateWorld(sp, right, -f * st.reach);
    rotateWorld(sp, fwd, t * st.reach);
  }
  V3 to = spot - sh;
  // (a fist round the stick, thumb up, however it comes by: the fingers from the shoulder outwards and round it)
  const V3 dn = st.reachDn;
  V3 o = to - dn * glm::dot(to, dn);
  o = glm::length(o) > 0.05 ? normalize(o) : fwd;
  const V3 in = normalize(glm::cross(dn, o)), pole = UP * -0.85 - right * 0.6;
  const StickGrip G = stickGrip(dvec3(sh), dvec3(spot), dvec3(dn) * -1.0, dvec3(normalize(o * 0.88 + in * 0.47)), glm::length(wpos(b[RigModel::lFore]) - sh),
                                glm::length(wpos(b[RigModel::lHand]) - wpos(b[RigModel::lFore])), dvec3(pole));
  V3 at(G.wrist);
  if (glm::length(at - sh) > arm) at = sh + (at - sh) * (arm / std::max(arm, glm::length(at - sh)));   // (no longer than the arm is)
  solveTwoBone(b[RigModel::lArm], b[RigModel::lFore], b[RigModel::lHand], vlerp(wpos(b[RigModel::lHand]), at, st.reach), pole);
  if (st.reach > 0.4) aimHand(0, V3(G.q[2]), V3(G.q[0]) * -1.0);
  static const bool dbg = std::getenv("SKI_LEGACY_STEPLOG") != nullptr;
  if (dbg && st.reach > 0.9) {
    const V3 w = wpos(b[RigModel::lHand]), g = V3(stickFromWrist(dvec3(w), G.q)) - st.reachP;
    SL_INFO("[reach] drawn %.2f bent %.2f tilt %.2f turned %.2f wrist off its place %.3f, the fist off the stick %.3f, slid %.3f, shoulder to spot %.3f, arm %.3f", st.drawn, bent, tilt, yawed, glm::length(w - at), glm::length(g - dn * glm::dot(g, dn)), glm::length(spot - st.reachP), glm::length(spot - sh), arm);
  }
}

// Skis off as everybody does it: the pole's tip set on the binding's heel piece and leant on until it opens, the boot
// lifted out and put down in the snow beside the ski; the other one the same; then both skis picked up and on the back.
// Stepping in: the skis laid down in front of the feet, one boot in, its heel trodden down, then the other.
void SkierRig::changeLayer(const RigState& st, const V3& fwd, const V3& right) {
  const int* b = M_->b;
  const double t = clamp(st.change, 0, 1);
  auto seg = [&](double a, double z) { return smoothT(t, a, z); };
  auto bump = [&](double a, double z) { const double x = clamp((t - a) / (z - a), 0, 1); return std::sin(x * PI); };
  double out[2], lift[2], pole[2] = {0, 0}, press[2] = {0, 0}, bend;   // (0 the left foot, 1 the right)
  if (st.changeOff) {
    pole[1] = seg(0.00, 0.085) * (1 - seg(0.165, 0.24)); press[1] = bump(0.085, 0.175);
    out[1] = seg(0.17, 0.275); lift[1] = bump(0.16, 0.285);
    pole[0] = seg(0.265, 0.35) * (1 - seg(0.43, 0.50)); press[0] = bump(0.35, 0.44);
    out[0] = seg(0.435, 0.54); lift[0] = bump(0.425, 0.55);
    chg_.front = seg(0.45, 0.575); chg_.lay = seg(0.575, 0.68); chg_.lift = seg(0.68, 0.835); chg_.round = seg(0.835, 0.98);
    bend = seg(0.57, 0.68) * (1 - seg(0.70, 0.825));
  } else {
    chg_.round = 1 - seg(0.00, 0.17); chg_.lift = 1 - seg(0.16, 0.32); chg_.lay = 1 - seg(0.32, 0.43); chg_.front = 1 - seg(0.425, 0.54);
    bend = seg(0.18, 0.32) * (1 - seg(0.33, 0.44));
    out[1] = 1 - seg(0.44, 0.58); lift[1] = bump(0.43, 0.60); press[1] = bump(0.60, 0.69);
    out[0] = 1 - seg(0.69, 0.83); lift[0] = bump(0.68, 0.85); press[0] = bump(0.85, 0.95);
  }
  chg_.on = true;
  const int up[2] = {b[RigModel::lUp], b[RigModel::rUp]}, leg[2] = {b[RigModel::lLeg], b[RigModel::rLeg]}, ft[2] = {b[RigModel::lFoot], b[RigModel::rFoot]};
  Q fq[2]; V3 to[2];
  for (int i = 0; i < 2; i++) {
    chg_.pole[i] = pole[i]; chg_.press[i] = press[i];
    chg_.ankle[i] = wpos(ft[i]); fq[i] = wquat(ft[i]);
    const double s = i ? 1 : -1;
    // (up and out past the ski's edge, down onto the snow beside it: 4 cm lower than on the ski; the skis already on the
    // back, the feet stand together again)
    to[i] = chg_.ankle[i] + right * (s * 0.24 * out[i] * (1 - 0.75 * smoothT(chg_.round, 0.05, 0.9))) - fwd * (0.05 * out[i]) + UP * (0.17 * lift[i] - 0.04 * out[i]);
    fq[i] = mul(axisAngle(right, -0.42 * lift[i] - 0.06 * press[i]), fq[i]);
  }
  const double side = pole[1] - pole[0], stand = lift[0] - lift[1];   // (+: to the right; the weight over the foot that stays)
  const double lean = 0.30 * std::max(pole[0], pole[1]) + 0.10 * (press[0] + press[1]) + 1.30 * bend;
  const V3 hips = wpos(b[RigModel::hips]);
  setWorldPos(b[RigModel::hips], hips + right * (0.075 * stand) - UP * (0.05 * std::max(pole[0], pole[1]) + 0.34 * bend) - fwd * (0.20 * bend));
  rotateWorld(b[RigModel::hips], right, -0.45 * lean);
  if (b[RigModel::spine1] >= 0) { rotateWorld(b[RigModel::spine1], right, -0.55 * lean); rotateWorld(b[RigModel::spine1], UP, -0.28 * side); }
  // (the eyes on the binding)
  rotateWorld(b[RigModel::head], right, -0.42 * std::max(pole[0], pole[1]) - 0.30 * std::max(lift[0], lift[1]) + 0.25 * bend);
  rotateWorld(b[RigModel::head], UP, -0.45 * side);
  for (int i = 0; i < 2; i++) { solveTwoBone(up[i], leg[i], ft[i], to[i], fwd + right * (i ? 0.20 : -0.20)); setWorldQuat(ft[i], fq[i]); }
  // the hands: on the pole over the binding; down at the skis and up with them
  for (int i = 0; i < 2; i++) {
    const double s = i ? 1 : -1;
    const int A = b[i ? RigModel::rArm : RigModel::lArm], F = b[i ? RigModel::rFore : RigModel::lFore], H = b[i ? RigModel::rHand : RigModel::lHand];
    if (pole[i] > 0.001) {
      const V3 heel = chg_.ankle[i] - fwd * 0.16 - UP * 0.03, dir = normalize(right * (s * 0.24) + fwd * 0.20 + UP * 0.95);
      const V3 grip = heel + dir * (POLE_LEN - 0.08) - UP * (0.035 * press[i]);
      const V3 fing = normalize(fwd * 0.72 - right * (s * 0.60) - dir * glm::dot(fwd * 0.72 - right * (s * 0.60), dir)), palm = normalize(glm::cross(fing, dir) * -s);
      solveTwoBone(A, F, H, vlerp(wpos(H), grip - fing * 0.07 - palm * 0.035, pole[i]), -fwd * 0.6 + right * (s * 0.7) - UP * 0.4);
      aimHand(i, fing, palm, smoothT(pole[i], 0.05, 0.75));
    }
    if (chg_.front > 0.001) {   // (both poles before the body, upright, a hand's width apart: from there they go down between the feet)
      const V3 grip = rootPos + fwd * 0.44 + right * (s * 0.085) + UP * (POLE_LEN - 0.05);
      const V3 fing = normalize(fwd * 0.62 - right * (s * 0.78)), palm = normalize(glm::cross(fing, UP) * -s);
      solveTwoBone(A, F, H, vlerp(wpos(H), grip - fing * 0.07 - palm * 0.035, chg_.front), -fwd * 0.3 + right * (s * 0.8) - UP * 0.6);
      aimHand(i, fing, palm, smoothT(chg_.front, 0.05, 0.9));
    }
  }
}

// ... and the gear with it: each ski lies where its foot stood in it, the pole leans on the binding. Then the hands go down to
// them and have them the whole way: the two put together on the snow, stood up on their tails in front of you and to your
// side, and round the arm onto the back (the other way round when they come down). The poles go with the pair.
void SkierRig::changeGear(const RigState& st, const V3& fwd, const V3& right) {
  const RigModel& R = *M_;
  const int* b = R.b;
  (void)st;
  for (int i = 0; i < 2; i++) {
    const Q q = skiQ_[i];
    skis[i].q = q;
    skis[i].p = chg_.ankle[i] + applyQ(V3(0, 1, 0), q) * (-R.ankleH - 0.04) + applyQ(V3(0, 0, 1), q) * 0.03;
    if (hasPoles_ && chg_.pole[i] > 0.001) {
      const V3 heel = chg_.ankle[i] - fwd * 0.16 - UP * 0.03, dir = normalize(heel - poles[i].p);
      poles[i].q = three::slerp(poles[i].q, fromUnitVectors(V3(0, -1, 0), dir), smoothT(chg_.pole[i], 0.2, 0.95));
      poleDirOk_ = false;
    }
  }
  if (chg_.lay <= 0.0001) return;
  constexpr double GRIP = 0.96, MID = GRIP - SKI_LENGTH / 2;   // (how far up from the tails the hand has them: just ahead of the middle)
  const double lift = chg_.lift, off = 1 - chg_.round;
  const V3 base = rootPos, hold = base + right * 0.37 + fwd * 0.20 + UP * 1.08;
  const V3 hf = normalize(UP + fwd * 0.07 + right * 0.03), ho = normalize(right - hf * glm::dot(hf, right));
  auto turned = [](const V3& f, const V3& u) { return glm::quat_cast(glm::dmat3(glm::cross(u, f), u, f)); };
  const int arm[2] = {b[RigModel::lArm], b[RigModel::rArm]}, fore[2] = {b[RigModel::lFore], b[RigModel::rFore]}, hand[2] = {b[RigModel::lHand], b[RigModel::rHand]};
  const V3 sh = wpos(arm[1]);
  const double most = R.armLen * 0.985;
  V3 G, f, o = right;
  if (chg_.round > 0.0001) {   // (between the hand and the back: rackLayer's way, on the right)
    placeOnBack(fwd);
    const V3 back = (skis[0].p + skis[1].p) * 0.5 + normalize(applyQ(V3(0, 0, 1), skis[0].q) + applyQ(V3(0, 0, 1), skis[1].q)) * MID, bend = base + right * 0.60 - fwd * 0.10 + UP * 1.34;
    G = back * ((1 - off) * (1 - off)) + bend * (2 * off * (1 - off)) + hold * (off * off);
    f = hf; o = ho;
    const Q swing = axisAngle(fwd, -0.36 * std::sin(PI * off));
    for (int i = 0; i < 2; i++) {
      const double sd = i ? -1 : 1;
      const V3 f0 = applyQ(V3(0, 0, 1), skis[i].q), l0 = skis[i].p + f0 * MID - back;
      const Q q = mul(swing, three::slerp(skis[i].q, turned(hf, ho * sd), off));
      const V3 fi = applyQ(V3(0, 0, 1), q), u = applyQ(V3(0, 1, 0), q);
      skis[i].p = G - fi * MID + vlerp(l0, u * 0.012, off); skis[i].q = q;
      if (hasPoles_) { chg_.with[i].p = G + vlerp(poles[i].p - back, fi * (POLE_LEN - 0.07 - GRIP) + u * 0.05, off); chg_.with[i].q = three::slerp(poles[i].q, fromUnitVectors(V3(0, -1, 0), -fi), off); }
    }
  } else {   // (on the snow, and up from it: the tails stay down till the tips are up)
    const GearObj lie[2] = {skis[0], skis[1]};
    const V3 f0 = normalize(applyQ(V3(0, 0, 1), lie[0].q) + applyQ(V3(0, 0, 1), lie[1].q)), c0 = (lie[0].p + lie[1].p) * 0.5, u0 = normalize(glm::cross(right, f0));
    const V3 low = c0 + f0 * MID + UP * 0.06, over = base + right * 0.10 + fwd * 0.78 + UP * 0.98;
    G = low * ((1 - lift) * (1 - lift)) + over * (2 * lift * (1 - lift)) + hold * (lift * lift);
    if (const double l = glm::length(G - sh); lift > 0 && l > most) G = vlerp(G, sh + (G - sh) * (most / l), smoothT(lift, 0, 0.12));
    const V3 fh = normalize(V3(f0.x, 0, f0.z));
    double a = std::asin(clamp(f0.y, -1, 1));
    for (int it = 0; it < 3; it++) { const V3 tail = G - (fh * std::cos(a) + UP * std::sin(a)) * GRIP; a = std::asin(clamp((G.y - ground(tail.x, tail.z, G.y + 0.5) - 0.03) / GRIP, -1, 1)); }
    f = normalize(vlerp(f0, fh * std::cos(a) + UP * std::sin(a), smoothT(lift, 0, 0.15)));
    f = normalize(vlerp(f, hf, smoothT(lift, 0.7, 1)));
    o = normalize(right - f * glm::dot(f, right));
    const V3 u = normalize(glm::cross(o, f));
    const double shut = smoothT(lift, 0.02, 0.42), roll = shut * PI / 2;   // (put together sole to sole, the left one over the right one)
    for (int i = 0; i < 2; i++) {
      const double sd = i ? -1 : 1;
      const V3 l = lie[i].p + f0 * MID - low, ui = u * std::cos(roll) + o * (sd * std::sin(roll));
      skis[i].q = lift > 0.001 ? turned(f, ui) : lie[i].q;
      skis[i].p = G - f * MID + (o * glm::dot(l, right) + u * (glm::dot(l, u0) + (i ? 0.0 : 0.09) * std::sin(PI * shut)) + f * glm::dot(l, f0)) * (1 - shut) + ui * (0.012 * shut);
      if (hasPoles_) { chg_.with[i].p = G + f * (POLE_LEN - 0.07 - GRIP) + vlerp(o * (sd * 0.05) + u * 0.06, ui * 0.05, shut); chg_.with[i].q = fromUnitVectors(V3(0, -1, 0), -f); }
    }
  }
  // the right hand on them from the outside, just ahead of the binding; the left one helps till they stand
  const double has = chg_.lay * (1 - smoothT(chg_.round, 0.90, 1)), helps = chg_.lay * (1 - smoothT(lift, 0.5, 0.9));
  auto take = [&](int h, const V3& at, double w, const V3& elbow) {
    if (w <= 0.001) return;
    const V3 s0 = wpos(arm[h]), pn = o * (h ? -1.0 : 1.0);
    V3 fing = at - s0 + UP * 0.2;
    fing = normalize(fing - pn * glm::dot(fing, pn));
    V3 wrist = at - fing * 0.07 - pn * 0.045;
    if (const double l = glm::length(wrist - s0); l > most) wrist = s0 + (wrist - s0) * (most / l);
    solveTwoBone(arm[h], fore[h], hand[h], vlerp(wpos(hand[h]), wrist, w), elbow);
    aimHand(h, fing, pn, smoothT(w, 0.05, 0.9));
  };
  auto hang = [&](int h, double w) {   // (nothing left to hold: the arm hangs)
    if (w <= 0.001) return;
    const double s = h ? 1 : -1;
    const V3 at = wpos(arm[h]) + normalize(DOWN + right * (s * 0.17) + fwd * 0.13) * (R.armLen * 0.965);
    solveTwoBone(arm[h], fore[h], hand[h], vlerp(wpos(hand[h]), at, w), -fwd * 0.8 + right * (s * 0.6));
    aimHand(h, normalize(DOWN + fwd * 0.16), right * -s, smoothT(w, 0.05, 0.9));
  };
  hang(0, smoothT(lift, 0.52, 1)); hang(1, smoothT(chg_.round, 0.86, 1));
  take(1, G, has, normalize(right * 0.8 - UP * (1 - 0.7 * std::sin(PI * std::min(1.0, off))) - fwd * 0.35));
  take(0, G + f * 0.24, helps, normalize(right * -0.8 - UP * 0.5 - fwd * 0.4));
}

void SkierRig::updateGear(double dt, const RigState& st, const V3& fwd, const V3& right) {
  if (!hasSkis_) return;   // ("if (!this.skis.length) return": a rig without skis has no poles either)
  if (carry_ && (st.mode != RigMode::Sit || st.hasSled)) {
    placeOnBack(fwd); poleDirOk_ = false;
    return;
  }
  const RigModel& R = *M_;
  const int* b = R.b;
  const V3 n = st.hasNormal ? st.normal : UP;
  for (int i = 0; i < 2; i++) {
    int foot = b[i == 0 ? RigModel::lFoot : RigModel::rFoot];
    V3 ankle = wpos(foot);
    Q q;
    if (st.mode == RigMode::Sit) {
      if (live() && st.dangle) {   // (the ski is screwed to the boot: it hangs and swings with it)
        q = mul(wquat(foot), R.footRestInv[i]);
        skis[i].p = ankle + applyQ(V3(0, 1, 0), q) * (-R.ankleH - 0.04) + applyQ(V3(0, 0, 1), q) * 0.03;
      } else {
        q = mul(skiQuat(fwd, UP, 0), axisAngle(X_AXIS, -0.35));
        skis[i].p = ankle + UP * (-R.ankleH - 0.03);
      }
    } else if (st.mode == RigMode::Fall) {
      q = mul(wquat(foot), R.footRestInv[i]);
      skis[i].p = ankle + applyQ(V3(0, 1, 0), q) * (-R.ankleH - 0.03);
    } else if (mode_ == Mode::Ski) {
      q = skiQ_[i];
      V3 up = applyQ(V3(0, 1, 0), q), f = applyQ(V3(0, 0, 1), q);
      skis[i].p = ankle + up * (-R.ankleH - 0.04) + f * 0.03;
    } else {
      double plowYaw = st.plow * 0.3 * (i == 0 ? -1 : 1);
      V3 f = applyAxisAngle(fwd, UP, plowYaw);
      q = skiQuat(f, n, st.lean * 0.45);
      skis[i].p = ankle + n * (-R.ankleH - 0.04) + f * 0.03;
    }
    skis[i].q = q;
  }
  if (!hasPoles_) return;
  const auto& K = sk_;
  const V3 tf = torsoF_, tr = torsoR_;
  const bool skiing = st.mode == RigMode::Ski && !fp_ && mode_ == Mode::Ski;
  for (int i = 0; i < 2; i++) {
    int hand = b[i == 0 ? RigModel::lHand : RigModel::rHand], fore = b[i == 0 ? RigModel::lFore : RigModel::rFore];
    V3 hp = wpos(hand);
    V3 hd = normalize(hp - wpos(fore));
    V3 grip = hp + hd * 0.075;
    const RigModel::Hand& hg = R.hand[i];
    if (hg.ok) {
      Q hq = wquat(hand);
      grip = hp + applyQ(hg.dir, hq) * 0.07 + applyQ(hg.normal, hq) * 0.035;
    }
    double s = i == 0 ? -1 : 1;
    V3 dir;
    Plant& pl = plant_[i];
    if (st.mode == RigMode::Sit) {
      // (on a chair: held on the thigh, past the outside of the knee and on down ahead, over the skis; straight down they
      // went through the leg, or out sideways into whoever sits there)
      dir = live() && st.dangle ? normalize(fwd * 0.80 + DOWN * 0.56 + right * (s * 0.05)) : normalize(DOWN + fwd * 0.2);
    } else if (st.mode == RigMode::Fall && st.doll) {
      // (a limp hand holds no pole up: its tip has its own weight, swings after the hand and comes to lie on the snow)
      const double L = POLE_LEN - 0.08, h = std::min(dt, 0.05);
      V3& tip = poleTip_[i]; V3& tv = poleTipV_[i];
      if (!poleTipOk_ || glm::length(tip - grip) > 6) { tip = grip + (poleDirOk_ ? poleDir_[i] : hd) * L; tv = V3(0); }
      const V3 was = tip;
      tv.y -= 9.81 * h;
      tip += tv * h;
      bool lies = false;
      for (int it = 0; it < 3; it++) {
        V3 d = tip - grip;
        const double l = glm::length(d);
        tip = grip + (l > 1e-6 ? d / l : hd) * L;
        const double gy = ground(tip.x, tip.z, tip.y + 0.8) + 0.02;
        if (tip.y < gy) { tip.y = gy; lies = true; }
      }
      if (h > 1e-5) tv = (tip - was) / h * std::exp(-h * (lies ? 9.0 : 1.2));
      if (const double l = glm::length(tv); l > 30) tv *= 30 / l;
      dir = normalize(tip - grip);
    } else if (st.mode == RigMode::Fall) {
      dir = normalize(hd + fwd * (-0.4) + right * (s * 0.2));
      V3 tip = grip + dir * (POLE_LEN - 0.08);
      double gy = ground(tip.x, tip.z, rootPos.y + 0.6) + 0.03;
      if (tip.y < gy) { tip.y = gy; dir = normalize(tip - grip); }
    } else if (st.mode == RigMode::Ski && fp_) {
      // (first person: the view model's hands hold their own poles; the rig's are hidden)
      dir = normalize(fwd * (-0.45) + UP * (-0.75) + right * (s * 0.5));
    } else if (skiing) {
      dir = normalize(tf * (-0.72) + UP * (-0.68) + tr * (s * (0.22 + std::min(1.0, std::fabs(K.skid)) * 0.2 + K.plow * 0.12)));
      if (K.tk > 0.001) dir = normalize(vlerp(dir, normalize(-tf + UP * (-0.45) + tr * (s * 0.16)), K.tk * 0.25));
      bool snap = false;
      double plantR = 0;
      V3 plantDir = dir;
      if (pl.t < 0.55 && !pl.rel && airW_ < 0.5) {
        V3 td = pl.tip - grip;
        if (pl.t > 0.25 && glm::dot(td, fwd) < -0.3) pl.rel = true;
        else {
          double r = smoothT(pl.t, 0, 0.25);
          dir = normalize(vlerp(dir, normalize(td), r));
          snap = r > 0.999;
          plantR = r; plantDir = normalize(td);
        }
      }
      if (airW_ > 0) {
        V3 da = normalize(tf * (-0.72) + UP * (-0.55) + tr * (s * 0.3));
        if (st.grabType != GrabType::None && GRAB_POSES[int(st.grabType)].hand == i && st.grab > 0.01) {
          const GrabPose& gp = GRAB_POSES[int(st.grabType)];
          const Q& q = skiQ_[gp.ski];
          double ss = gp.ski == 0 ? -1 : 1;
          V3 along = normalize(applyQ(V3(0, 0, 1), q) * (-0.85) + applyQ(V3(1, 0, 0), q) * (-ss * 0.3) + applyQ(V3(0, 1, 0), q) * (-0.2));
          da = normalize(vlerp(da, along, clamp(st.grab, 0, 1)));
        }
        double w = airW_ * airW_ * (3 - 2 * airW_);
        dir = normalize(vlerp(dir, da, w));
      }
      if (clipPoleW_ > 0.002 && M_->ski) dir = normalize(vlerp(dir, clipPole_[i], clipPoleW_));   // (the pole stays in the clip's fist)
      if (plantR > 0) dir = normalize(vlerp(dir, plantDir, plantR));   // (but a plant goes into the snow, whoever poses the arm)
      V3& pd = poleDir_[i];
      if (!poleDirOk_ || snap || (clipPoleW_ > 0.98 && pl.t > 0.85)) pd = dir;
      else pd = normalize(vlerp(pd, dir, 1 - std::exp(-dt * 16)));
      dir = pd;
      // (where a pole can be: outside a plant its tip trails behind the fist, and on the snow it neither digs in nor
      // waves in the air: the tip rides between the basket's depth in the snow and a hand's breadth over it)
      const bool planting = pl.t < 0.55 && !pl.rel && airW_ < 0.5;
      const V3 dirFree = dir;
      if (!planting) { const double f = glm::dot(dir, tf); if (f > -0.8) dir = normalize(dir + tf * (2.2 * (-0.8 - f))); }   // (well back: never upright in front of the skier)
      {
        const double L = POLE_LEN - 0.08, w = airW_ * airW_ * (3 - 2 * airW_);
        for (int it = 0; it < 3; it++) {
          V3 tip = grip + dir * L;
          const double g = ground(tip.x, tip.z, tip.y + 0.8);
          const double lo = g - 0.1, hi = g + (planting ? 9 - 8.97 * smoothT(pl.t, 0.12, 0.25) : 0.2 + 3 * w + 0.6 * K.tk);   // (a plant's tip is in the snow)   // (in a tuck they lie back under the arms)
          if (tip.y < lo) tip.y = lo; else if (tip.y > hi) tip.y = hi; else break;
          dir = normalize(tip - grip);
        }
      }
      // (a move has the arm - a save, a swing, a push: the pole is wherever the fist holds it, up in the air too)
      if (const double fr = mvPoleW_[i]; fr > 0.002 && !planting) {
        dir = normalize(vlerp(dir, dirFree, fr));
        V3 tip = grip + dir * (POLE_LEN - 0.08);
        const double g = ground(tip.x, tip.z, tip.y + 0.8);
        if (tip.y < g - 0.1) { tip.y = g - 0.1; dir = normalize(tip - grip); }
      }
    } else if (st.tuck) {
      dir = normalize(-fwd + UP * (-0.18) + right * (s * 0.08));
    } else {
      dir = normalize(fwd * (-0.62) + UP * (-0.72) + right * (s * 0.16));
    }
    poles[i].p = grip;
    if (st.mode == RigMode::Ski && fp_) {
      V3 y = -dir, x = right * (-s);
      x = normalize(x + y * (-glm::dot(x, y)));
      poles[i].q = basisQuat(x, y, glm::cross(x, y));
    } else poles[i].q = fromUnitVectors(V3(0, -1, 0), dir);
  }
  poleDirOk_ = skiing;
  poleTipOk_ = st.mode == RigMode::Fall && st.doll;
}

// (the user, Dec 29 2026: "the ski sticks go through the character in a lot of animations, fix that"; Dec 30: "the ski
// sticks are glitching or floating in another direction in a lot of animations") Whatever posed the arms has the last
// word only about where a pole wants to point. Here every pole sits in the fist that holds it, turns no faster than a
// wrist can, is handed over from one hand to the other instead of jumping there, passes beside the body, and the fist
// turns with it: a pole never sticks out of a hand at an angle no hand could hold.
void SkierRig::settlePoles(double dt, const RigState& st, const V3& fwd, const V3& right) {
  if (!hasPoles_) return;
  const int* b = M_->b;
  const V3 hips = wpos(b[RigModel::hips]);
  const bool eyes = st.mode == RigMode::Ski && fp_ && !st.fpBody, onBack = carry_ && (st.mode != RigMode::Sit || st.hasSled);
  if (eyes || onBack || st.rack > 0 || st.doll) {   // (on the back, in the view model's hands, or limp in a fall: as they are)
    for (int i = 0; i < 2; i++) {
      PoleShow& s = poleShow_[i];
      s.own = eyes || st.doll ? i : 2; s.t = 1; s.h = st.heading;
      s.d = applyQ(applyQ(V3(0, -1, 0), poles[i].q), axisAngle(UP, -st.heading));
    }
    poleHips_ = hips;
    return;
  }
  if (glm::length(hips - poleHips_) > 2.5) poleShow_[0].own = poleShow_[1].own = -1;   // (put somewhere else)
  poleHips_ = hips;
  // the body the poles have to pass
  struct Cap { V3 a, b; double r; } caps[9];
  int nc = 0;
  const V3 s1 = wpos(b[RigModel::spine1]), nk = wpos(b[RigModel::neck]), hd = wpos(b[RigModel::head]), up = normalize(nk - hips);
  V3 sideR = wpos(b[RigModel::rArm]) - wpos(b[RigModel::lArm]), sideH = wpos(b[RigModel::rUp]) - wpos(b[RigModel::lUp]);
  sideR = lengthSq(sideR) > 1e-6 ? normalize(sideR) : right; sideH = lengthSq(sideH) > 1e-6 ? normalize(sideH) : right;
  for (int k = -1; k <= 1; k += 2) {   // (the trunk: two side by side, it is wider than deep)
    const double s = k * 0.075;
    caps[nc++] = {hips + sideH * s - up * 0.06, s1 + sideR * s, 0.125};
    caps[nc++] = {s1 + sideR * s, nk + sideR * s - up * 0.10, 0.13};
  }
  caps[nc++] = {hd + up * 0.05, hd + up * 0.16, 0.135};
  for (int i = 0; i < 2; i++) {
    const V3 J = wpos(b[i ? RigModel::rUp : RigModel::lUp]), K = wpos(b[i ? RigModel::rLeg : RigModel::lLeg]), A = wpos(b[i ? RigModel::rFoot : RigModel::lFoot]);
    caps[nc++] = {J, K, 0.098};
    caps[nc++] = {K, A, 0.082};
  }
  constexpr double L = POLE_LEN - 0.08, FAR = POLE_LEN - 0.18;
  auto clear = [&](const V3& g, V3 d, double s0) {
    for (int it = 0; it < 14; it++) {
      double worst = 0.004; V3 push(0);
      for (int c = 0; c < nc; c++) {
        const V3 p = g + d * 0.10, u = d * (FAR - 0.10), v = caps[c].b - caps[c].a, w = p - caps[c].a;
        const double a = glm::dot(u, u), bb = glm::dot(u, v), cc = std::max(1e-9, glm::dot(v, v)), dd = glm::dot(u, w), e = glm::dot(v, w), det = a * cc - bb * bb;
        double s = det > 1e-9 ? clamp((bb * e - cc * dd) / det, 0, 1) : 0;
        const double t = clamp((bb * s + e) / cc, 0, 1);
        s = clamp((bb * t - dd) / a, 0, 1);
        const V3 P = p + u * s, D = P - (caps[c].a + v * t);
        const double l = glm::length(D), over = caps[c].r + 0.012 - l;
        if (over > worst) { worst = over; push = (l > 1e-5 ? D / l : sideH * s0) * (over / std::max(0.12, glm::length(P - g))); }
      }
      if (lengthSq(push) == 0) break;
      d = normalize(d + push * 0.8 + sideH * (s0 * (it > 7 ? 0.05 : 0.008)));   // (straight through the middle: round by the hand's own side)
    }
    return d;
  };
  auto palm = [&](int h) {   // (where a pole runs through that fist)
    const int hand = b[h ? RigModel::rHand : RigModel::lHand];
    const RigModel::Hand& hg = M_->hand[h];
    const V3 w = wpos(hand);
    if (!hg.ok) return w + normalize(w - wpos(b[h ? RigModel::rFore : RigModel::lFore])) * 0.075;
    // (an open hand has it along the fingers; the closed fist in the hollow of the palm, as it has a lift's stick)
    const Q q = wquat(hand);
    const double k = shut_[h] * shut_[h] * (3 - 2 * shut_[h]);
    return w + applyQ(hg.dir, q) * lerp(0.07, fistHold()[0], k) + applyQ(hg.normal, q) * lerp(0.035, fistHold()[1] + 0.004, k);
  };
  const bool tow = st.mode == RigMode::Ski && (st.tow > 0.5 || st.polesOne), change = st.mode == RigMode::Ski && st.change >= 0, sit = st.mode == RigMode::Sit;
  const double lap = sit && live() && st.dangle && st.hasSeat ? smoothT(st.bar, 0.1, 0.8) : 0;
  const Q H = axisAngle(UP, st.heading), Hi = axisAngle(UP, -st.heading);
  const double lay = change ? smoothT(chg_.lay, 0.15, 1) : 0;
  if (lay >= 0.999) {   // (part of the bundle in the hand)
    for (int i = 0; i < 2; i++) { PoleShow& s = poleShow_[i]; poles[i] = GearObj{chg_.with[i].p, chg_.with[i].q, poles[i].visible}; s.own = 2; s.t = 1; s.h = st.heading; s.d = applyQ(applyQ(V3(0, -1, 0), poles[i].q), Hi); }
    return;
  }
  for (int n = 0; n < 2; n++) {
    const int i = 1 - n;   // (the right one first: the left one is put to it)
    PoleShow& S = poleShow_[i];
    const int own = tow ? 1 : i;
    const Plant& pl = plant_[i];
    const bool planting = st.mode == RigMode::Ski && mode_ == Mode::Ski && !tow && pl.t < 0.55 && !pl.rel && airW_ < 0.5, bind = change && chg_.pole[i] > 0.05;
    const bool fresh = S.own < 0 || S.own == 2;
    const double side = own ? 1 : -1;
    if (!fresh && S.own != own) {   // (from one hand to the other)
      S.t = 0; S.p0 = applyQ(palm(S.own) - hips, Hi); S.q0 = fromUnitVectors(V3(0, -1, 0), S.d);
    }
    S.own = own;
    V3 g = palm(own), want = applyQ(V3(0, -1, 0), poles[i].q);
    if (change && chg_.front > 0) want = normalize(vlerp(want, normalize(DOWN - fwd * (0.02 + 0.5 * lay)), chg_.front));   // (upright before you, then the tips back between the feet)
    if (tow) {   // (both in the one hand beside the hip, trailing behind, their tips on the snow)
      const V3 a = normalize(-fwd + right * (0.20 + 0.03 * i));
      want = normalize(a * 0.6 - UP * 0.8);
      for (int it = 0; it < 4; it++) {
        const V3 tip = g + want * L;
        const double k = clamp((g.y - ground(tip.x, tip.z, tip.y + 0.8) - 0.03) / L, 0.30, 0.96);
        want = a * std::sqrt(1 - k * k) - UP * k;
      }
    }
    if (lap > 0) {   // (the hands on the safety bar: each pole hangs down from its hand, outside the leg)
      const double sw = std::sin(gait_.t * 0.95 + i * 1.9);
      want = normalize(vlerp(want, normalize(DOWN + fwd * (-0.10 + 0.05 * sw) + right * (side * 0.03)), lap));
    }
    want = clear(g, want, side);
    V3 d = applyQ(S.d, H);
    if (fresh) d = want;
    else {
      const double a = std::acos(clamp(glm::dot(d, want), -1, 1));
      if (a > 1e-5) {
        // (a plant and a binding hold the tip: the pole turns about it as fast as the body goes past)
        const double stick = planting || bind ? 1 : 0, step = std::min(a * (1 - std::exp(-dt * (13 + 40 * stick))), dt * (7.0 + 14.0 * stick));
        V3 to = want;
        if (a > 1.9 && !stick) to = normalize(DOWN + sideH * (side * 0.45));   // (right about: past the leg on its own side, never up over the shoulder)
        V3 ax = glm::cross(d, to);
        if (lengthSq(ax) < 1e-8) ax = right;
        d = normalize(applyQ(d, axisAngle(normalize(ax), step)));
        d = clear(g, d, side);
        const V3 was = applyQ(S.d, H);
        const double w = std::acos(clamp(glm::dot(was, d), -1, 1)), most = dt * (stick > 0 ? 24.0 : 11.0);
        if (w > most) d = applyQ(was, axisAngle(normalize(glm::cross(was, d)), most));
      }
    }
    // (never dug into the snow)
    if (!planting && !bind && !sit) {
      V3 tip = g + d * L;
      const double lo = ground(tip.x, tip.z, tip.y + 0.8) - 0.10;
      if (tip.y < lo) { tip.y = lo; d = normalize(tip - g); }
    }
    S.d = applyQ(d, Hi); S.h = st.heading;
    // the fist turns with its pole: as far as a wrist goes
    const RigModel::Hand& hg = M_->hand[own];
    const int hand = b[own ? RigModel::rHand : RigModel::lHand], fore = b[own ? RigModel::rFore : RigModel::lFore];
    const double hold = (1 - lap) * (S.t < 1 ? smoothT(S.t, 0.5, 1) : 1);
    if (hg.ok && hold > 0 && (i == own || !tow)) {
      const Q hq = wquat(hand);
      const V3 thumb = applyQ(own ? glm::cross(hg.dir, hg.normal) : glm::cross(hg.normal, hg.dir), hq), u = -d;
      const double off = std::acos(clamp(glm::dot(normalize(thumb), u), -1, 1));
      if (off > 0.26) {
        V3 ax = glm::cross(thumb, u);
        ax = lengthSq(ax) > 1e-8 ? normalize(ax) : applyQ(hg.normal, hq);
        double turn = std::min(off - 0.26, 1.15) * hold;
        const V3 arm = normalize(wpos(hand) - wpos(fore));
        for (int it = 0; it < 6; it++) {   // (bent no more than 65 degrees against the forearm, or no more than it was)
          const double was = glm::dot(applyQ(hg.dir, hq), arm), now = glm::dot(applyQ(applyQ(hg.dir, hq), axisAngle(ax, turn)), arm);
          if (now > std::min(was, 0.42)) break;
          turn *= 0.7;
        }
        setWorldQuat(hand, mul(axisAngle(ax, turn), hq));
        g = palm(own);
        if (planting) d = normalize(pl.tip - g);
      }
    }
    V3 p = g;
    if (tow && i == 0) {   // (side by side in the one fist)
      p = palm(1) + applyQ(hg.normal, wquat(b[RigModel::rHand])) * 0.017 - d * 0.02;
    }
    Q q = fromUnitVectors(V3(0, -1, 0), d);
    if (S.t < 1) {   // (handed over: the left hand brings it to the right one, or fetches it there)
      S.t = std::min(1.0, S.t + dt / 0.75);
      const bool bring = tow;   // (left -> right)
      const double e = bring ? smoothT(S.t, 0.05, 0.7) : smoothT(S.t, 0.32, 1), w = bring ? 1 - smoothT(S.t, 0.68, 1) : smoothT(S.t, 0, 0.32);
      const V3 from = hips + applyQ(S.p0, H);
      V3 at = vlerp(from, p, e) + fwd * (0.20 * std::sin(e * PI));
      // (past the body it hangs upright before you, high enough to keep its tip out of the snow)
      const double mid = smoothT(std::sin(e * PI), 0, 0.75);
      V3 dd = normalize(vlerp(d, normalize(DOWN + fwd * 0.12), mid));
      const V3 tip = at + dd * L;
      at.y += std::max(0.0, ground(tip.x, tip.z, tip.y + 0.8) + 0.02 - tip.y) * mid;
      q = fromUnitVectors(V3(0, -1, 0), clear(at, dd, e < 0.5 ? -side : side));
      if (st.tow < 0.5 && st.reach < 0.1 && i == 0 && w > 0.001) {
        const int A = b[RigModel::lArm], F = b[RigModel::lFore], Hd = b[RigModel::lHand];
        const V3 k = palm(0) - wpos(Hd);
        solveTwoBone(A, F, Hd, vlerp(wpos(Hd), at - k, w), UP * -0.8 - right * 0.5);
        p = bring ? vlerp(at, p, smoothT(S.t, 0.6, 0.75)) : vlerp(at, palm(0), smoothT(S.t, 0.85, 1));
      } else p = at;
    }
    if (lap > 0) p += (d * 0.062 - fwd * 0.012) * lap;   // (the fist is round the bar and the top of the grip)
    if (lay > 0) { p = vlerp(p, chg_.with[i].p, lay); q = three::slerp(q, chg_.with[i].q, lay); }   // (laid to the skis)
    poles[i].p = p; poles[i].q = q;
    static const bool dbg = std::getenv("SKI_LEGACY_POLELOG") != nullptr;
    if (dbg) {   // (per frame: how far from the fist, its angle to it, how fast it turns, how deep it is in the body)
      const V3 dn = applyQ(V3(0, -1, 0), q);
      double deep = 0;
      for (int c = 0; c < nc; c++) for (int k = 0; k <= 40; k++) { const V3 P = p + dn * (0.10 + (FAR - 0.10) * k / 40), v = caps[c].b - caps[c].a; const double t = clamp(glm::dot(P - caps[c].a, v) / std::max(1e-9, glm::dot(v, v)), 0, 1); deep = std::max(deep, caps[c].r - glm::length(P - (caps[c].a + v * t))); }
      static thread_local V3 was[2]; static thread_local const SkierRig* who[2] = {nullptr, nullptr};
      const V3 loc = applyQ(dn, Hi), th = applyQ(own ? glm::cross(hg.dir, hg.normal) : glm::cross(hg.normal, hg.dir), wquat(hand));
      if (who[i] == this && dt > 1e-4) SL_INFO("[pole] %d mode %d own %d t %.2f off %.3f fist %.0f turn %.0f deep %.3f plant %d lap %.2f chg %.2f dt %.4f", i, int(mode_), own, S.t, glm::length(p - palm(own)), std::acos(clamp(glm::dot(normalize(th), -dn), -1, 1)) * 180 / PI, std::acos(clamp(glm::dot(loc, was[i]), -1, 1)) * 180 / PI / dt, deep, int(planting || bind), lap, change ? st.change : -1.0, dt);
      was[i] = loc; who[i] = this;
    }
  }
}

// The fingers close round what the hand holds and open again when it lets go.
void SkierRig::shutHands(double dt, const RigState& st) {
  for (int i = 0; i < 2; i++) {
    const bool pole = hasPoles_ && !carry_ && poles[i].visible && !(st.mode == RigMode::Ski && (st.tow > 0.5 || st.polesOne) && i == 0);
    const bool holds = pole || (st.mode == RigMode::Ski && (st.tow > 0.3 || st.reach > 0.85) && i == 0) || (st.mode == RigMode::Sit && st.bar > 0.6);
    shut_[i] += std::clamp((holds ? 1.0 : 0.0) - shut_[i], -dt / 0.25, dt / 0.25);
    if (shut_[i] <= 0) continue;
    const double k = shut_[i] * shut_[i] * (3 - 2 * shut_[i]);
    for (const RigModel::Finger& f : M_->fingers[i]) { r_[size_t(f.node)] = three::slerp(k < 1 ? r_[size_t(f.node)] : f.open, f.shut, k); touch(f.node); }
  }
}

// ------------------------------------------------------------------- drawing
void SkierRig::writePose(Pose& out) const {
  const Model& md = *M_->body;
  size_t n = md.nodes.size();
  out.t.resize(n); out.r.resize(n); out.s.resize(n);
  for (size_t i = 0; i < n; i++) {
    out.t[i] = vec3(t_[i]); out.s[i] = vec3(s_[i]);
    out.r[i] = quat(float(r_[i].w), float(r_[i].x), float(r_[i].y), float(r_[i].z));
  }
  md.finishPose(out);
  for (int k = 0; k < 3; k++) out.cut[k] = k == 1 ? vec4(0, 1, 0, 0) : vec4(k ? -1.f : 0.f);
  if (headHidden_ && cutsHead()) {   // (through your own eyes: head, neck and collar cut off at the neck's foot)
    const int nk = M_->b[RigModel::neck], hd = M_->b[RigModel::head], sp = M_->b[RigModel::spine2];
    const vec3 a(out.global[size_t(nk)][3]), low(out.global[size_t(sp)][3]);
    const auto& J = md.skins[0].joints;
    for (size_t j = 0; j < J.size(); j++) { if (J[j] == nk) out.cut[2].x = float(j); if (J[j] == hd) out.cut[2].y = float(j); }
    ownLimbs = {};
    ownLimbs.legsOnly = legsOnly ? 1.f : 0.f;
    ownLimbs.coat = coatEdge;
    for (int s = 0; s < 2; s++) {
      const int a0 = M_->b[s ? RigModel::rArm : RigModel::lArm], a1 = M_->b[s ? RigModel::rFore : RigModel::lFore];
      if (a0 < 0 || a1 < 0) continue;
      const vec3 from(out.global[size_t(a0)][3]), to(out.global[size_t(a1)][3]);
      ownLimbs.shoulder[s] = vec4(from, 0); ownLimbs.along[s] = vec4(glm::normalize(to - from + vec3(0, -1e-4f, 0)), 0);
    }
    for (size_t j = 0; j < J.size() && j < 64; j++)   // (which limb each joint belongs to: with the head turned the trunk goes, arms and legs stay)
      for (int q = J[j], up = 0; q >= 0 && up < 32; q = md.nodes[size_t(q)].parent, up++) {
        const bool arm = q == M_->b[RigModel::lArm] || q == M_->b[RigModel::rArm], leg = q == M_->b[RigModel::lUp] || q == M_->b[RigModel::rUp];
        if (arm || leg) { (arm ? ownLimbs.arms : ownLimbs.legs)[int(j / 16)] += float(1u << (j % 16)); break; }
      }
    static const float R0 = std::getenv("SKI_LEGACY_CUTR") ? float(std::atof(std::getenv("SKI_LEGACY_CUTR"))) : 0.27f, H0 = std::getenv("SKI_LEGACY_CUTH") ? float(std::atof(std::getenv("SKI_LEGACY_CUTH"))) : -0.03f;   // (debug)
    out.cut[0] = vec4(a, R0);
    out.cut[1] = vec4(glm::normalize(a - low + vec3(0, 1e-4f, 0)), H0);
  }
  if (coat.any() && !md.skins.empty()) {
    coat.write(regions(), out.joints);
  }
}

} // namespace sl
