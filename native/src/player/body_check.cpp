#include "player/body_check.h"
#include "player/skier_rig.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>

namespace sl {
using namespace three;

const char* BodyCheck::partName(int p) {
  static const char* n[] = {"trunk", "head", "l upper arm", "r upper arm", "l forearm", "r forearm", "l thigh", "r thigh", "l shin", "r shin"};
  return p >= 0 && p < Parts ? n[p] : "?";
}

vec3 BodyCheck::skin(const Vert& v, const std::vector<mat4>& J) {
  vec4 o(0);
  for (int k = 0; k < 4; k++) if (v.w[k] > 0) o += (J[size_t(v.j[k])] * vec4(v.p, 1)) * v.w[k];
  return vec3(o);
}

bool BodyCheck::build(const RigModel& M, int prim) {
  const Model& md = *M.body;
  if (M.skinMesh < 0 || md.skins.empty()) return false;
  const auto& prims = md.meshes[size_t(M.skinMesh)].primitives;
  if (prim >= int(prims.size()) || !prims[size_t(prim)].cpuVerts || !prims[size_t(prim)].skinned) return false;
  const auto& cv = *prims[size_t(prim)].cpuVerts;
  Pose rest;
  md.restPose(rest);
  md.finishPose(rest);
  restJ_ = rest.joints; restT_ = rest.t;
  joints_ = md.skins[0].joints;
  parent_.clear();
  for (const Node& n : md.nodes) parent_.push_back(n.parent);
  // which joints belong to which part, and each part's axis at rest
  std::vector<int> partOf(md.nodes.size(), -1);
  auto own = [&](int node, int part) { if (node >= 0) for (int k : M.below[size_t(node)]) partOf[size_t(k)] = part; };
  using B = RigModel::B;
  own(M.b[B::hips], Trunk);
  own(M.b[B::neck], Head);
  own(M.b[B::lArm], LArm); own(M.b[B::rArm], RArm); own(M.b[B::lFore], LFore); own(M.b[B::rFore], RFore);
  own(M.b[B::lHand], -1); own(M.b[B::rHand], -1);
  own(M.b[B::lUp], LThigh); own(M.b[B::rUp], RThigh); own(M.b[B::lLeg], LShin); own(M.b[B::rLeg], RShin);
  own(M.b[B::lFoot], -1); own(M.b[B::rFoot], -1);
  auto at = [&](int k) { return vec3(rest.global[size_t(M.b[k])][3]); };
  struct Axis { vec3 a, d; float len; };
  auto ax = [&](int a, int b) { vec3 p = at(a), q = at(b); return Axis{p, (q - p) / std::max(1e-6f, glm::length(q - p)), glm::length(q - p)}; };
  Axis A[Parts] = {ax(B::hips, B::neck), ax(B::neck, B::head), ax(B::lArm, B::lFore), ax(B::rArm, B::rFore), ax(B::lFore, B::lHand), ax(B::rFore, B::rHand),
                   ax(B::lUp, B::lLeg), ax(B::rUp, B::rLeg), ax(B::lLeg, B::lFoot), ax(B::rLeg, B::rFoot)};
  const size_t n = cv.size() / 16;
  V_.clear(); rings_.clear(); edges_.clear();
  V_.reserve(n);
  std::map<std::pair<int, int>, Ring> R;
  for (size_t i = 0; i < n; i++) {
    const float* q = &cv[i * 16];
    Vert v;
    v.p = vec3(q[0], q[1], q[2]);
    float per[Parts + 1] = {};
    for (int k = 0; k < 4; k++) {
      v.j[k] = std::clamp(int(q[8 + k]), 0, int(joints_.size()) - 1); v.w[k] = q[12 + k];
      const int p = partOf[size_t(joints_[size_t(v.j[k])])];
      per[p < 0 ? Parts : p] += v.w[k];
    }
    v.rest = skin(v, restJ_);
    V_.push_back(v);
    int best = int(std::max_element(per, per + Parts + 1) - per);
    if (best >= Parts || per[best] < 0.6f) continue;   // (the seams between two parts bend; that is what they are for)
    const Axis& X = A[best];
    const float u = glm::dot(v.rest - X.a, X.d) / std::max(1e-4f, X.len);
    const bool limb = best >= LArm;
    if (limb && (u < 0.22f || u > 0.8f)) continue;
    const float step = best == Trunk ? 0.035f : 0.04f;
    const int bin = int(std::floor(u * X.len / step));
    Ring& r = R[{best, bin}];
    r.part = best; r.at = double(u);
    r.v.push_back(int(i));
  }
  for (auto& [k, r] : R) {
    if (r.v.size() < 10) continue;
    if (r.v.size() > 160) { std::vector<int> s; for (size_t i = 0; i < 160; i++) s.push_back(r.v[i * r.v.size() / 160]); r.v = s; }
    vec3 c(0);
    for (int i : r.v) c += V_[size_t(i)].rest;
    c /= float(r.v.size());
    double s = 0;
    for (int i : r.v) s += glm::length(V_[size_t(i)].rest - c);
    r.r = s / double(r.v.size());
    if (r.r > 0.012) rings_.push_back(r);
  }
  if (const auto& ci = prims[size_t(prim)].cpuIdx; ci && !ci->empty()) {
    const size_t tris = ci->size() / 3, want = 7000, skip = std::max<size_t>(1, tris / want);
    for (size_t t = 0; t < tris; t += skip) for (int e = 0; e < 3; e++) {
      const int a = int((*ci)[t * 3 + size_t(e)]), b = int((*ci)[t * 3 + size_t((e + 1) % 3)]);
      const float l = glm::length(V_[size_t(a)].rest - V_[size_t(b)].rest);
      if (l > 0.008f) edges_.push_back({a, b, l});
    }
  }
  return !rings_.empty();
}

BodyCheck::Result BodyCheck::measure(const Pose& p) const {
  Result o;
  for (int k = 0; k < Parts; k++) { o.girth[k][0] = o.girth[k][1] = 1; o.at[k][0] = o.at[k][1] = 0; }
  // the bones: a clean turn keeps its columns' lengths (against the rest pose's) and their right angles
  for (size_t j = 0; j < joints_.size(); j++) {
    const mat4 &M = p.joints[j], &R = restJ_[j];
    vec3 c[3];
    for (int k = 0; k < 3; k++) {
      c[k] = vec3(M[k]);
      const float l = glm::length(c[k]), l0 = glm::length(vec3(R[k]));
      if (!std::isfinite(l) || !std::isfinite(M[3][0] + M[3][1] + M[3][2])) { o.nan = true; continue; }
      if (l < 0.01f * l0) continue;   // (folded away on purpose)
      o.scale = std::max(o.scale, double(std::fabs(l / l0 - 1)));
      c[k] /= std::max(1e-9f, l);
    }
    o.scale = std::max({o.scale, double(std::fabs(glm::dot(c[0], c[1]))), double(std::fabs(glm::dot(c[1], c[2])))});
    const size_t n = size_t(joints_[j]);
    if (parent_[n] >= 0 && parent_[size_t(parent_[n])] >= 0 && j > 0) o.joint = std::max(o.joint, double(glm::length(p.t[n] - restT_[n])));
  }
  if (o.nan) return o;
  thread_local std::vector<vec3> P;
  P.resize(V_.size());
  thread_local std::vector<uint8_t> done;
  done.assign(V_.size(), 0);
  auto pos = [&](int i) -> const vec3& { if (!done[size_t(i)]) { P[size_t(i)] = skin(V_[size_t(i)], p.joints); done[size_t(i)] = 1; } return P[size_t(i)]; };
  for (const Ring& r : rings_) {
    vec3 c(0);
    for (int i : r.v) c += pos(i);
    c /= float(r.v.size());
    double s = 0;
    for (int i : r.v) s += glm::length(pos(i) - c);
    const double g = s / double(r.v.size()) / r.r;
    if (g < o.girth[r.part][0]) { o.girth[r.part][0] = g; o.at[r.part][0] = r.at; }
    if (g > o.girth[r.part][1]) { o.girth[r.part][1] = g; o.at[r.part][1] = r.at; }
  }
  for (const Edge& e : edges_) o.tear = std::max(o.tear, double(glm::length(pos(e.a) - pos(e.b)) / e.len));
  return o;
}

// ------------------------------------------------------------------- in the running game
bool BodyLog::on() { static const bool o = std::getenv("SKI_LEGACY_BODYLOG") != nullptr; return o; }

namespace {
struct Seen { std::vector<V3> at; Q q{1, 0, 0, 0}; std::string mode; double t = 0; int frames = 0; const RigModel* m = nullptr; V3 root{0}; };
struct Kind { BodyCheck c; bool ok = false; double thin = 1, thick = 1, quick = 0; int n = 0, odd = 0, jumps = 0; };
std::map<const void*, Seen> seen;
std::map<const RigModel*, Kind> kindsSeen;
int bodyLines = 0, jumpLines = 0;
} // namespace

void BodyLog::see(const void* who, const SkierRig& rig, const Pose& p) {
  const RigModel& M = rig.model();
  Kind& K = kindsSeen[&M];
  if (K.n++ == 0) K.ok = K.c.build(M, 0);
  Seen& S = seen[who];
  std::vector<V3> now;
  const std::string mode = rig.modeName();
  // (against the body on skis and on foot; lying about, where it is in the world: the heading is set anew under it)
  for (int q = 0; q < RigModel::NB; q++) now.push_back(mode == "fall" ? rig.bonePos(RigModel::B(q)) - rig.bonePos(RigModel::hips) : applyQ(rig.bonePos(RigModel::B(q)) - rig.rootPos, conj(rig.rootQuat())));
  // (the same person as a moment ago: the root has not gone further than anybody goes)
  if (S.m == &M && glm::length(S.root - rig.rootPos) < 4 && (mode == "fall") == (S.mode == "fall")) {
    double far = 0; int k = 0;
    for (size_t q = 0; q < now.size(); q++) if (const double d = glm::length(now[q] - S.at[q]); d > far) { far = d; k = int(q); }
    // (quicker than a body moves: a fist planting a pole does 6 m/s against the hips, a head never 5)
    const double dt = std::max(1.0 / 60, rig.clock() - S.t), v = far / dt;
    K.quick = std::max(K.quick, v);
    if (far > 0.22 && v > (k == RigModel::lHand || k == RigModel::rHand || k == RigModel::lFore || k == RigModel::rFore ? 12 : 7)) {
      K.jumps++;
      if (jumpLines++ < 200) SL_INFO("[body] %s jumps: joint %d goes %.2f m in %.3f s (%.0f m/s), %s -> %s (blend %.2f), root moved %.2f m", M.name.c_str(), k, far, dt, v, S.mode.c_str(), mode.c_str(), rig.blendT(), glm::length(S.root - rig.rootPos));
      if (jumpLines <= 200) SL_INFO("[body]   head %s, fall / doll %s, turned %.0f deg", rig.headHidden() ? "hidden" : "shown", rig.dollOn() ? "limp" : "-", glm::degrees(2 * std::acos(std::min(1.0, std::fabs(glm::dot(S.q, rig.rootQuat()))))));
    }
  }
  S.t = rig.clock(); S.q = rig.rootQuat(); S.at = now; S.mode = mode; S.m = &M; S.root = rig.rootPos; S.frames++;
  if (!K.ok || (K.n % 3 && mode == "foot")) return;
  const auto m = K.c.measure(p);
  double thin = 1, thick = 1; int a = 0, b = 0;
  for (int q = 0; q < BodyCheck::Parts; q++) { if (m.girth[q][0] < 0.05 || (rig.armsFolded() && (q == BodyCheck::LArm || q == BodyCheck::RArm || q == BodyCheck::LFore || q == BodyCheck::RFore))) continue;   // (folded away: the head and the arms of whoever looks out of this body)
    if (m.girth[q][0] < thin) { thin = m.girth[q][0]; a = q; } if (m.girth[q][1] > thick) { thick = m.girth[q][1]; b = q; } }
  K.thin = std::min(K.thin, thin); K.thick = std::max(K.thick, thick);
  if (m.nan || m.scale > 0.02 || m.joint > 0.01 || thin < 0.68 || thick > 1.4) {
    K.odd++;
    if (bodyLines++ < 400) SL_INFO("[body] %s out of shape, %s: %s %.2f, %s %.2f, bones %.3f, joints %.3f m%s", M.name.c_str(), mode.c_str(), BodyCheck::partName(a), thin, BodyCheck::partName(b), thick, m.scale, m.joint, m.nan ? ", NOT A NUMBER" : "");
  }
}

void BodyLog::report() {
  for (auto& [m, K] : kindsSeen) SL_INFO("[body] %s: %d poses, thinnest %.2f, thickest %.2f, %d out of shape; the quickest joint %.1f m/s, %d jumps", m->name.c_str(), K.n, K.thin, K.thick, K.odd, K.quick, K.jumps);
}

// ------------------------------------------------------------------- the characters through it all
namespace {
struct Rnd {
  uint32_t s;
  double operator()() {
    s += 0x6d2b79f5u;
    uint32_t t = s;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return double(t ^ (t >> 14)) / 4294967296.0;
  }
};
struct Worst { double v = 0; std::string where; };
} // namespace

int verifyBodies(AssetManager& assets) {
  struct Who { std::string id, file, anims; };
  std::vector<Who> who = {{"skier_drip", "skier_drip_rigged", "skier_drip_anims"}, {"skier_blue", "skier_blue_rigged", "skier_blue_anims"}};
  for (const char* n : {"blue", "red", "green", "orange", "black", "purple"}) who.push_back({std::string("own_") + n, std::string("skier_own_") + n, ""});
  who.push_back({"police_officer", "police_officer_rigged", "police_officer_anims"});
  for (const char* n : {"man", "woman", "elder", "girl", "kid", "lady", "teen", "skier", "nurse", "doctor"}) who.push_back({std::string("fan_") + n, std::string("fan_") + n, ""});
  const char* only = std::getenv("SKI_LEGACY_WHO");
  const bool list = std::getenv("SKI_LEGACY_BODYLIST") != nullptr;
  double gA = 0, gB = 0, gAT = 0, gBT = -0.25, gX = 0, gZ = 0, gY = 0;   // (the hill they are on: its slope turns about where they stand, never a step under them)
  auto ground = [&](double x, double z, double) { return gY + gA * (x - gX) + gB * (z - gZ); };
  auto gear = rigGear(assets, "ski_sport", true);
  int bad = 0, bodies = 0;
  for (const Who& w : who) {   // (the copies the game draws: near and beyond 18 m; the third is the stands' crowds')
    if (only && !std::strstr(only, w.id.c_str())) continue;
    if (!std::ifstream(assets.modelPath(w.file)).good()) continue;
    auto M = rigModel(assets, w.id, ground, w.file, w.anims);
    if (!M) continue;
    for (int prim = 0; prim < 2; prim++) {
      BodyCheck C;
      if (!C.build(*M, prim)) continue;
      bodies++;
      Rnd rnd{uint32_t(4711 + prim)};
      Worst thin[BodyCheck::Parts], thick[BodyCheck::Parts], scale, joint, tear, jump;
      for (auto& t : thin) t.v = 1;
      for (auto& t : thick) t.v = 1;
      tear.v = 1;
      int nans = 0, frames = 0;
      const char* kinds[] = {"run", "far run", "hard turns", "braking", "falls", "jumps", "race", "tow and stand"};
      for (int k = 0; k < 8; k++) {
        SkierRig rig;
        rig.init(M, gear, true, true, ground);
        rig.snapPose();
        Pose pose;
        double t = 0, lean = 0, leanT = 0, next = 0, heading = rnd() * 6, v = 9, skid = 0, skidT = 0, plow = 0, brake = 0, fallT = -1, airT = -1, spin = 0, tow = 0;
        int fallS = 1;
        gA = gAT = 0.3 * (rnd() - 0.5); gB = gBT = -0.25; gX = gZ = gY = 0;
        rig.rootPos = V3(0, 0, 0);
        std::vector<V3> was;
        for (int f = 0; f < 1500; f++) {
          const double dt = k == 1 ? 0.06 + 0.06 * rnd() : 1.0 / 60 * (0.7 + 0.6 * rnd());
          t += dt;
          next -= dt;
          if (next <= 0) {
            next = 0.5 + rnd() * 1.6;
            leanT = (rnd() * 2 - 1) * (k == 2 || k == 6 ? 1.0 : 0.75);
            v = k == 7 ? (rnd() < 0.5 ? 0 : 2.5) : 3 + rnd() * (k == 6 ? 27 : 17);
            if (k == 3) { skidT = rnd() < 0.5 ? (rnd() * 2 - 1) * 1.3 : 0; brake = rnd(); }
            if (k == 4 && fallT < 0 && rnd() < 0.5) { fallT = 0; fallS = rnd() < 0.5 ? -1 : 1; }
            if ((k == 5 || k == 6) && airT < 0 && rnd() < 0.5) { airT = 0; spin = rnd() < 0.4 ? (rnd() * 2 - 1) * 8 : 0; }
            if (rnd() < 0.15) { gAT = 0.5 * (rnd() - 0.5); gBT = -0.05 - 0.45 * rnd(); }
          }
          { const double y = ground(rig.rootPos.x, rig.rootPos.z, 0), k = std::min(1.0, dt * 3); gX = rig.rootPos.x; gZ = rig.rootPos.z; gY = y; gA += (gAT - gA) * k; gB += (gBT - gB) * k; }
          lean += (leanT - lean) * std::min(1.0, dt * 4);
          skid += (skidT - skid) * std::min(1.0, dt * 6);
          heading += lean * dt * 1.2 + (airT >= 0 ? spin * dt : 0);
          plow = k == 3 && v < 4.5 ? brake : 0;
          RigState st;
          st.mode = RigMode::Ski; st.heading = heading; st.lean = lean; st.speed = v;
          st.crouch = clamp(0.26 + std::fabs(lean) * 0.25 + v * 0.008, 0, 0.8);
          st.hasEdge = k != 6; st.edge = clamp(lean * 0.8, -1, 1);
          st.skid = skid; st.plow = plow;
          st.tuck = k == 6 && std::fabs(lean) < 0.2;
          st.hasNormal = true; st.normal = normalize(V3(-gA, 1, -gB));
          double hop = 0;
          if (airT >= 0) {
            airT += dt;
            const double T = 0.9;
            hop = 4.9 * airT * (T - airT) + 0.0;
            st.air = airT < T; st.spinVel = spin;
            if (airT >= T) { airT = -1; hop = 0; }
          } else if ((k == 5 || k == 6) && next < 0.25) st.charge = 1 - next / 0.25;
          if (k == 7) { tow = clamp(tow + (v > 1 ? dt : -dt) / 0.5, 0, 1); st.tow = tow * tow * (3 - 2 * tow); st.crouch = 0.12; }
          if (fallT >= 0) {
            fallT += dt;
            const double u = clamp((fallT - 2.2) / 1.6, 0, 1);
            st.mode = RigMode::Fall; st.hasFall = true; st.fallSide = fallS; st.fallT = fallT < 1.4 ? fallT : 3;
            st.flail = fallT < 1.4 ? clamp(v / 9, 0, 1) : 0;
            st.fall.roll = fallS * 1.5708 * clamp(fallT / 0.35, 0, 1) * (1 - smoothT(u, 0, 0.62)); st.fall.getUp = u;
            if (u >= 1) fallT = -1;
          }
          const V3 fw(std::sin(heading), 0, std::cos(heading));
          V3 r = rig.rootPos + fw * (v * dt);
          r.y = ground(r.x, r.z, 0) + std::max(0.0, hop);
          rig.rootPos = r;
          if (k != 4 && f % 70 == 35) rig.startPolePlant(lean < 0 ? 0 : 1, fw, glm::cross(fw, UP));
          rig.update(dt, st);
          rig.writePose(pose);
          rig.fx.clear();
          if (f < 3) continue;
          char where[200];
          std::snprintf(where, sizeof where, "%s f %d: lean %.2f skid %.2f v %.1f plow %.2f%s%s spin %.1f", kinds[k], f, lean, skid, v, plow, st.air ? " air" : "", st.mode == RigMode::Fall ? " fall" : "", st.spinVel);
          // (how far any joint moves in one frame against the body: a twitch)
          std::vector<V3> now;
          for (int q = 0; q < RigModel::NB; q++) now.push_back(applyQ(V3(rig.bonePos(RigModel::B(q))) - rig.rootPos, conj(rig.rootQuat())));
          if (!was.empty()) for (size_t q = 0; q < now.size(); q++) {
            const double s = glm::length(now[q] - was[q]) / std::max(dt, 1.0 / 60);
            if (s > jump.v) { jump.v = s; jump.where = where; }
            if (list && prim == 0 && s > 14) SL_INFO("    quick: joint %zu %.0f m/s, blend %.2f, fall %.2f s, %s", q, s, rig.blendT(), fallT, where);
          }
          was = now;
          if (prim > 0 && f % 3) continue;
          if (f % 2) continue;
          frames++;
          const auto m = C.measure(pose);
          if (m.nan) { nans++; continue; }
          for (int q = 0; q < BodyCheck::Parts; q++) {
            char s2[240];
            if (m.girth[q][0] < thin[q].v) { std::snprintf(s2, sizeof s2, "at %.2f, %s", m.at[q][0], where); thin[q].v = m.girth[q][0]; thin[q].where = s2; }
            if (m.girth[q][1] > thick[q].v) { std::snprintf(s2, sizeof s2, "at %.2f, %s", m.at[q][1], where); thick[q].v = m.girth[q][1]; thick[q].where = s2; }
          }
          if (m.scale > scale.v) { scale.v = m.scale; scale.where = where; }
          if (m.joint > joint.v) { joint.v = m.joint; joint.where = where; }
          if (m.tear > tear.v) { tear.v = m.tear; tear.where = where; }
        }
      }
      std::string bits;
      int off = nans > 0 || scale.v > 0.01 || joint.v > 0.005;
      for (int q = 0; q < BodyCheck::Parts; q++) {
        char s[64];
        std::snprintf(s, sizeof s, " %s %.2f-%.2f", BodyCheck::partName(q), thin[q].v, thick[q].v);
        bits += s;
        if (thin[q].v < 0.72 || thick[q].v > 1.25) off = 1;
      }
      bad += off;
      SL_INFO("body %-14s copy %d (%d vertices, %d poses): %s |%s | bones %.4f, joints %.1f mm, skin x%.1f, quickest joint %.0f m/s, %d nan", w.id.c_str(), prim, C.vertices(), frames, off ? "OFF" : "ok",
              bits.c_str(), scale.v, joint.v * 1000, tear.v, jump.v, nans);
      if (off || list) {
        for (int q = 0; q < BodyCheck::Parts; q++) {
          if (thin[q].v < 0.8 || list) SL_INFO("    thinnest %s %.2f %s", BodyCheck::partName(q), thin[q].v, thin[q].where.c_str());
          if (thick[q].v > 1.15 || list) SL_INFO("    thickest %s %.2f %s", BodyCheck::partName(q), thick[q].v, thick[q].where.c_str());
        }
        SL_INFO("    bones: %s | joints: %s", scale.where.c_str(), joint.where.c_str());
        SL_INFO("    skin: %s", tear.where.c_str());
      }
      SL_INFO("    quickest: %s", jump.where.c_str());
    }
  }
  SL_INFO("verify-bodies: %d bodies, %d not in shape: %s", bodies, bad, bodies == 0 ? "NOTHING CHECKED" : bad ? "FAIL" : "PASS");
  return bodies == 0 ? 2 : bad ? 1 : 0;
}

} // namespace sl
