#include "player/cabin_driver.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "game/cabin.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
// tools/gear/driver_body.py: the joints at rest (from the middle of the hips: +x left, +y up, +z ahead), left first
const dvec3 SH[2] = {{0.183, 0.425, -0.150}, {-0.183, 0.425, -0.150}}, WR[2] = {{0.196, 0.265, 0.270}, {-0.196, 0.265, 0.270}};
const dvec3 HP[2] = {{0.088, 0, 0}, {-0.088, 0, 0}}, KN[2] = {{0.165, 0.115, 0.400}, {-0.150, 0.115, 0.400}}, AN[2] = {{0.150, -0.245, 0.620}, {-0.095, -0.245, 0.640}};
constexpr double UA = 0.285, FA = 0.262;
// tools/gear/drive_glove.py: the wrist in the glove's frame (the rim along +y, the back of the hand +x, ahead +z) and the
// way the forearm leaves it
const dvec3 G_WRIST(0.0653, -0.0175, -0.0614), G_ARM = glm::normalize(dvec3(0.247, -0.173, -0.953));

// the bend of a two-bone limb: the middle joint, towards `pole`
dvec3 bend(const dvec3& a, const dvec3& c, double l1, double l2, const dvec3& pole) {
  dvec3 d = c - a;
  const double L = std::clamp(glm::length(d), std::fabs(l1 - l2) + 1e-3, l1 + l2 - 1e-3);
  d = glm::normalize(d);
  const double x = (l1 * l1 + L * L - l2 * l2) / (2 * l1 * L), h = std::sqrt(std::max(0.0, 1 - x * x));
  dvec3 p = pole - d * glm::dot(pole, d);
  p = glm::normalize(p);
  return a + d * (l1 * x) + p * (l1 * h);
}
glm::dmat3 frame(const dvec3& along, const dvec3& side) {
  const dvec3 y = glm::normalize(along), z = glm::normalize(side - y * glm::dot(side, y)), x = glm::cross(y, z);
  return glm::dmat3(x, y, z);
}
// a joint carried from its rest place and direction to a new one
glm::dmat4 carry(const dvec3& restAt, const glm::dmat3& rest, const dvec3& at, const glm::dmat3& now) {
  return glm::translate(glm::dmat4(1), at) * glm::dmat4(now * glm::transpose(rest)) * glm::translate(glm::dmat4(1), -restAt);
}
// The glove was modelled round a steering wheel's rim, 41 mm thick: round anything thinner (a button lift's stick, 25 mm) it
// stood open. Palm and fingers come in to `rod`, and the fingers go on round it by as much as they have left over; the
// thumb, which lies along it, only comes in
void gripOn(vec3& p, vec3& n, double rod) {
  const double r = std::hypot(p.x, p.z);
  if (r < 1e-4) return;
  double th = glm::degrees(std::atan2(double(p.z), double(p.x)));
  if (th < -75) th += 360;
  const double in = r - (0.0207 - rod) * (1 - smoothstep(0.050, 0.100, r));
  const double turn = th > 40 && th < 225 - 35 * smoothstep(0.022, 0.036, p.y) ? (th - 40) * (r / in - 1) * 1.15 * smoothstep(0, 40, th - 40) : 0;
  const double a = glm::radians(th + turn), c = std::cos(glm::radians(turn)), s = std::sin(glm::radians(turn));
  p.x = float(in * std::cos(a)); p.z = float(in * std::sin(a));
  n = vec3(float(n.x * c - n.z * s), n.y, float(n.x * s + n.z * c));
}
// The same hand as it lets go: the fingers unroll from round the rim (`how` 1: nearly straight, a little apart from it),
// the thumb comes off it
void letGo(vec3& p, vec3& n, double how) {
  const double r = std::hypot(p.x, p.z);
  if (r < 1e-4) return;
  double th = glm::degrees(std::atan2(double(p.z), double(p.x)));
  if (th < -75) th += 360;
  const double finger = smoothstep(40, 70, th) * (1 - smoothstep(0.024, 0.040, p.y)), back = (th - 40) * 0.52 * how * finger;
  const double out = r + 0.030 * how * finger * std::pow(std::clamp((th - 40) / 185, 0.0, 1.0), 1.3);
  const double a = glm::radians(th - back), c = std::cos(glm::radians(-back)), s = std::sin(glm::radians(-back));
  p.x = float(out * std::cos(a)); p.z = float(out * std::sin(a));
  n = vec3(float(n.x * c - n.z * s), n.y, float(n.x * s + n.z * c));
  const double thumb = smoothstep(0.024, 0.045, p.y);
  p.z -= float(0.016 * how * thumb); p.x += float(0.006 * how * thumb);
}
// rod: how thick what it holds is, half of it (0: the steering wheel it was made round); loose: how far it has let go
std::shared_ptr<Model> gloveModel(gfx::Device& dev, const Model& src, int side, double rod = 0, double loose = 0) {
  const float mx = side ? -1.f : 1.f;
  std::vector<std::pair<Geo, Material>> parts;
  for (const Mesh& me : src.meshes) for (const Primitive& P : me.primitives) {
    if (!P.cpuVerts || !P.cpuIdx || P.material < 0) continue;
    Geo g;
    const std::vector<float>& V = *P.cpuVerts;
    for (size_t i = 0, n = V.size() / 8; i < n; i++) {
      const float* q = &V[i * 8];
      vec3 at(q[0], q[1], q[2]), nn(q[3], q[4], q[5]);
      if (rod > 0) gripOn(at, nn, rod);
      if (loose > 0) letGo(at, nn, loose);
      nn.x *= mx;
      const float ao = glm::length(nn);
      g.pos.push_back(vec3(at.x * mx, at.y, at.z)); g.nor.push_back(ao > 1e-4f ? nn / ao : vec3(0, 1, 0)); g.col.push_back(vec3(std::clamp(ao, 0.f, 1.f))); g.uv.push_back(vec2(q[6], q[7]));
    }
    g.idx.assign(P.cpuIdx->begin(), P.cpuIdx->end());
    if (side) for (size_t i = 0; i + 2 < g.idx.size(); i += 3) std::swap(g.idx[i + 1], g.idx[i + 2]);
    Material m = src.materials[size_t(P.material)];
    m.vertexColor = true; m.metallic = 0; m.shading = 7;
    parts.push_back({std::move(g), m});
  }
  return parts.empty() ? nullptr : buildModel(dev, parts, "drive_glove");
}
} // namespace

bool CabinDriver::load(gfx::Device& dev, AssetManager& assets) {
  tried_ = true;
  ModelLoadOptions o;
  o.keepCpu = true; o.whole = true; o.maxTextureSize = 1024;
  auto g = assets.loadFile(assets.modelPath("drive_glove"), "drive_glove#cab", o);
  o.maxTextureSize = 512;
  auto b = assets.loadFile(assets.modelPath("drive_body"), "drive_body#cab", o);
  if (!g || !b || b->skins.empty()) { SL_WARN("the driver's own body: drive_glove / drive_body missing"); return false; }
  for (int s = 0; s < 2; s++) { glove_[s] = gloveModel(dev, *g, s); thin_[s] = gloveModel(dev, *g, s, 0.0133); for (int k = 0; k < 2; k++) open_[s][k] = gloveModel(dev, *g, s, 0, k ? 1.0 : 0.5); }
  body_ = std::make_shared<Model>(*b);
  for (Material& m : body_->materials) { m.metallic = 0; m.shading = 7; }
  // (the jacket's arms by themselves: the same vertices, only the triangles that hang on an arm; then the vertices here go)
  auto S = std::make_shared<Model>(*body_);
  for (Mesh& me : S->meshes) {
    std::vector<Primitive> kept;
    for (Primitive& P : me.primitives) {
      if (P.material < 0 || S->materials[size_t(P.material)].name != "jacket" || !P.cpuVerts || !P.cpuIdx) continue;
      const std::vector<float>& V = *P.cpuVerts;
      auto arm = [&](uint32_t v) { double w = 0; for (int k = 0; k < 4; k++) { const int j = int(V[size_t(v) * 16 + 8 + size_t(k)]); if (j >= 1 && j <= 4) w += V[size_t(v) * 16 + 12 + size_t(k)]; } return w; };
      std::vector<uint32_t> idx;
      const std::vector<uint32_t>& I = *P.cpuIdx;
      for (size_t t = 0; t + 2 < I.size(); t += 3) if (arm(I[t]) + arm(I[t + 1]) + arm(I[t + 2]) > 1.5) idx.insert(idx.end(), {I[t], I[t + 1], I[t + 2]});
      if (idx.empty()) continue;
      Primitive q = P;
      q.ibo = dev.createIndices(idx.data(), idx.size());
      q.input = dev.createVertexInput(q.layout, {q.vbo}, q.ibo);
      q.lods.assign(1, {0, uint32_t(idx.size())}); q.light = nullptr;
      kept.push_back(std::move(q));
    }
    me.primitives = std::move(kept);
  }
  for (Model* m : {b.get(), body_.get(), S.get()}) for (Mesh& me : m->meshes) for (Primitive& P : me.primitives) { P.cpuVerts.reset(); P.cpuIdx.reset(); }
  for (const Mesh& me : S->meshes) if (!me.primitives.empty()) sleeves_ = S;
  return ok();
}

bool CabinDriver::takeArms(const CabinDriver& from) {
  tried_ = true;
  if (!from.ok() || !from.sleeves_ || !from.thin_[0] || !from.thin_[1]) return false;
  body_ = from.sleeves_;
  for (int s = 0; s < 2; s++) { glove_[s] = std::make_shared<Model>(*from.thin_[s]); for (Material& m : glove_[s]->materials) { m.shading = 7; m.cabin = nullptr; } }
  outdoors_ = true;
  return true;
}

void CabinDriver::poseArms(double dt, const dvec3& o, const dvec3& up, const Arm (&a)[2]) {
  if (!ok()) { shown_ = false; return; }
  shown_ = true;
  g_ = glm::translate(glm::dmat4(1), o);
  // (the chest between the two shoulders: the sleeves are set into it)
  const dvec3 m0 = (SH[0] + SH[1]) * 0.5, m1 = (a[0].shoulder + a[1].shoulder) * 0.5;
  std::vector<glm::dmat4> J(9, carry(m0, frame(dvec3(0, 1, 0), SH[0] - SH[1]), m1, frame(up, a[0].shoulder - a[1].shoulder)));
  for (int i = 0; i < 2; i++) {
    const dvec3 y = glm::normalize(a[i].grip.along), z = glm::normalize(a[i].grip.ahead - y * glm::dot(a[i].grip.ahead, y));
    hand(i, a[i].shoulder, a[i].grip.at, glm::dmat3(glm::cross(y, z), y, z), glm::normalize(a[i].pole), dt, J);
  }
  finish(J, g_);
}

void CabinDriver::setColours(const vec3& jacket, const vec3& trousers, const vec3& glove, float least, float most) {
  if (!ok()) return;
  auto lum = [](const vec3& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; };
  vec3 g = glove;
  // (a dark leather glove, but lighter than the black rim it holds, so that you see your fingers; its picture holds the
  // leather at 0.62 and the thread of the seams at 1)
  if (lum(g) > most) g *= most / lum(g);
  g = glm::max(glm::mix(g, vec3(lum(g)), 0.5f), vec3(1.034f, 0.993f, 0.959f) * least);
  for (auto& h : glove_) for (Material& m : h->materials) if (m.name == "glove") m.baseColor = vec4(g, 1);
  for (auto& h : open_) for (auto& q : h) if (q) for (Material& m : q->materials) if (m.name == "glove") m.baseColor = vec4(g, 1);
  for (Material& m : body_->materials) {
    if (m.name == "jacket") m.baseColor = vec4(glm::clamp(jacket, vec3(0.02f), vec3(0.72f)), 1);
    else if (m.name == "trousers") m.baseColor = vec4(glm::clamp(trousers, vec3(0.022f), vec3(0.60f)), 1);
  }
}

// lit as the cabin round it (engine/shaders.h, kind 14)
void CabinDriver::dress(const CabinShape& c) {
  shape_ = std::make_shared<CabinShape>(c);
  auto on = [&](Model& m, float mode) { for (Material& q : m.materials) { q.shading = 14; q.cabin = shape_; q.cab = vec4(float(q.name == "glove" ? CabClass::Leather : q.name == "zip" ? CabClass::Metal : CabClass::Fabric), 1, 0, mode); } };
  on(*body_, 2);
  for (auto& h : glove_) on(*h, 3);
  for (auto& h : open_) for (auto& q : h) if (q) on(*q, 3);
}

// ---- a hand on a rod: B its frame there (y along the rod, the thumb's end up, z ahead), turned about the rod so that the
// forearm runs to where the elbow hangs; then the arm up to the shoulder
void CabinDriver::hand(int i, const dvec3& sh, const dvec3& grip, const glm::dmat3& B, const dvec3& pole, double dt, std::vector<glm::dmat4>& J, double quick, double wrist) {
  const dvec3 tan = B[1], mir(i == 0 ? 1 : -1, 1, 1);   // (the right glove is the left one's mirror image: its own points mirrored in x)
  auto handAt = [&](double a) { return glm::dmat3(glm::rotate(glm::dmat4(1), a, tan)) * B; };
  double best = 1e9, al = 0;
  for (int k = -14; k <= 14; k++) {
    const double a = k * wrist / 14;
    const glm::dmat3 Q = handAt(a);
    const dvec3 w = grip + Q * ((G_WRIST + G_ARM * 0.012) * mir), e = bend(sh, w, UA, FA, pole);
    const double off = 1 - glm::dot(glm::normalize(e - w), Q * (G_ARM * mir)) + 0.10 * a * a;
    if (off < best) { best = off; al = a; }
  }
  alpha_[i] = set_ ? alpha_[i] + (al - alpha_[i]) * (1 - std::exp(-dt * quick)) : al;
  const glm::dmat3 Q = handAt(alpha_[i]);
  gloveM_[i] = glm::translate(glm::dmat4(1), grip) * glm::dmat4(Q);
  const dvec3 w = grip + Q * ((G_WRIST + G_ARM * 0.012) * mir);
  // the shoulder comes forward for a far wheel and gives way for a near one
  dvec3 s1 = sh;
  const double L = glm::length(w - sh), Lmax = (UA + FA) * 0.965;
  if (L > Lmax) s1 += glm::normalize(w - sh) * std::min(L - Lmax, 0.10);
  const dvec3 e = bend(s1, w, UA, FA, pole);
  // (the sleeve's own elbow, where the model has it. It was worked out with `pole`, which on a button lift is the body's, in the
  // world's directions: on every line that does not run south the sleeve was bent at a place where it has no elbow, and tore
  // into shreds: Jan 2 2027, the user, on the Oberdorf-Tellerlift: "the hand is super wrong")
  const dvec3 e0 = bend(SH[i], WR[i], UA, FA, dvec3(i ? -0.55 : 0.55, -1.0, -0.15));
  const dvec3 n0 = glm::cross(e0 - SH[i], WR[i] - e0), n1 = glm::cross(e - s1, w - e);
  J[size_t(1 + 2 * i)] = carry(SH[i], frame(e0 - SH[i], n0), s1, frame(e - s1, n1));
  J[size_t(2 + 2 * i)] = carry(e0, frame(WR[i] - e0, n0), e, frame(w - e, n1));
}

// a leg from the hip to the ankle (no further than it reaches)
void CabinDriver::leg(int i, const dvec3& H, const dvec3& ankle, const dvec3& pole, std::vector<glm::dmat4>& J) const {
  const double l1 = glm::length(KN[i] - HP[i]), l2 = glm::length(AN[i] - KN[i]);
  const dvec3 h = H + HP[i];
  dvec3 an = ankle;
  const double reach = (l1 + l2) * 0.985, dy = an.y - h.y, dx = an.x - h.x;
  an.z = std::min(an.z, h.z + std::sqrt(std::max(0.01, reach * reach - dy * dy - dx * dx)));
  const dvec3 k = bend(h, an, l1, l2, pole);
  const dvec3 n0 = glm::cross(KN[i] - HP[i], AN[i] - KN[i]), n1 = glm::cross(k - h, an - k);
  J[size_t(5 + 2 * i)] = carry(HP[i], frame(KN[i] - HP[i], n0), h, frame(k - h, n1));
  J[size_t(6 + 2 * i)] = carry(KN[i], frame(AN[i] - KN[i], n0), k, frame(an - k, n1));
}

void CabinDriver::pose(double dt, const glm::dmat4& g, const CarTemplate& t, double turn, double lat) {
  if (!ok() || !t.S || !t.steering) { shown_ = false; return; }
  shown_ = true;
  g_ = g;
  const CarSeats& S = *t.S;
  if (car_ != S.name) {
    car_ = S.name; set_ = false;
    if (const CabinSpec* c = cabinOf(car_)) dress(c->shape);
  }
  three::V3 hip;
  carSeatHip(t, 0.1, 0.42, hip);
  const dvec3 H(hip.x + std::clamp(-lat * 0.0012, -0.02, 0.02), S.d[1] + 0.10, hip.z);
  if (shape_) shape_->d = vec4(vec3(H), 0);

  // ---- the hands: at a quarter to three, round with the wheel, hand over hand in a bigger turn (player/wheel_hands.h)
  const dvec3 A = glm::normalize(dvec3(0, -std::sin(t.tilt), std::cos(t.tilt)));   // (the column, away from you)
  const dvec3 C = dvec3(t.steerC) + A * t.gripA;
  const dvec3 Xw(1, 0, 0), Uw = glm::normalize(glm::cross(A, Xw));   // (to the left, up the wheel's face)
  // (the glove is closed round a rim 41 mm thick: on a thinner one the palm comes in to it)
  const double r = t.gripR > 0 ? t.gripR - std::clamp(0.0205 - t.gripT, 0.0, 0.006) * 0.6 : t.rimR;
  if (!set_) hands_.reset(turn);
  hands_.step(dt, turn);
  std::vector<glm::dmat4> J(9, glm::translate(glm::dmat4(1), H));
  const glm::dmat4 lean = glm::rotate(glm::dmat4(1), -0.12, Xw);   // (leant back into the backrest: the chest out of the picture)
  J[0] = J[0] * lean;
  for (int i = 0; i < 2; i++) {
    const double side = i == 0 ? 1 : -1;
    const WheelHands::Hand& W = hands_.hand[i];
    const double sc = std::sin(W.c), cc = std::cos(W.c);
    const dvec3 rad = Uw * cc - Xw * sc, tan = (Uw * sc + Xw * cc) * -side;   // (out from the hub; along the rim, the thumb's way)
    // the hand's own frame on the rim: y along it (the thumb's side up), x outward, z ahead
    const glm::dmat3 B(rad * side, tan, glm::cross(rad * side, tan));
    // (let go of: a hand's breadth toward you, and the longer way in over the wheel's face)
    double out = r;
    if (t.rim && t.rim->size() == 72) {
      const double q = (W.c - turn) / (2 * PI) * 72, f = q - std::floor(q);
      const int k = ((int(std::floor(q)) % 72) + 72) % 72;
      const double e = double((*t.rim)[size_t(k)]) * (1 - f) + double((*t.rim)[size_t((k + 1) % 72)]) * f, q0 = double((*t.rim)[i == 0 ? 55 : 17]);
      out = r + std::clamp(e - q0, -0.05, 0.02);
    }
    out *= 1 - 0.20 * W.away * std::min(1.0, W.far / 2.5);
    const dvec3 at = C + rad * out - A * (0.075 * W.away * std::min(1.0, 0.45 + W.far / 3));
    opened_[i] = W.away > 0.62 ? 2 : W.away > 0.18 ? 1 : 0;
    // the elbow hangs; it comes up and out as the hand goes over to the other side, and out of the lap's way down low
    const double own = -sc * side, over = smoothstep(0.55, -0.75, own), low = smoothstep(0.35, 0.95, -cc);
    const dvec3 pole(side * (0.55 + 0.65 * over + 0.5 * low), -1.0 + 0.50 * over + 0.25 * low, -0.15);
    hand(i, H + dvec3(lean * glm::dvec4(SH[i], 0)), at, B, glm::normalize(pole), dt, J, 26, 0.95);
  }
  // ---- the legs: down into this car's footwell, the right foot at the pedals
  // (under the wheel: the rim's lowest point stays clear of the thigh and the shin; the foot goes further ahead, the
  // knees a little apart, until it does)
  const dvec3 low = C - Uw * (t.rimR - 0.018);
  for (int i = 0; i < 2; i++) {
    const double l1 = glm::length(KN[i] - HP[i]), l2 = glm::length(AN[i] - KN[i]);
    dvec3 best(0), pole(0);
    double most = -1e9;
    for (int apart = 0; apart < 3 && most < 0; apart++) for (int k = 0; k <= 8 && most < 0; k++) {
      const dvec3 h = H + HP[i], p((i ? -0.20 : 0.24) * (1 + 0.6 * apart), 1.0, 0.12);
      dvec3 an(H.x + AN[i].x, S.floor[0] + 0.095, std::max(H.z + 0.56, C.z + 0.24 + (i ? 0.03 : 0.0)) + 0.025 * k);
      const double reach = (l1 + l2) * 0.985, dy = an.y - h.y, dx = an.x - h.x;
      an.z = std::min(an.z, h.z + std::sqrt(std::max(0.01, reach * reach - dy * dy - dx * dx)));
      const dvec3 kn = bend(h, an, l1, l2, p);
      auto gap = [&](const dvec3& a, const dvec3& b, double ra, double rb) {   // (seen from the side)
        const dvec2 A2(a.z, a.y), D2 = dvec2(b.z, b.y) - A2, P2(low.z, low.y);
        const double f = std::clamp(glm::dot(P2 - A2, D2) / std::max(1e-6, glm::dot(D2, D2)), 0.0, 1.0);
        const dvec2 o = P2 - (A2 + D2 * f);
        return (o.y >= 0 || std::fabs(o.x) > std::fabs(o.y) ? glm::length(o) : -glm::length(o)) - glm::mix(ra, rb, f);
      };
      const double room = std::min(gap(h, kn, 0.098, 0.078), gap(kn, an, 0.078, 0.055)) - 0.022;   // (a rim's half thickness and a finger)
      if (room > most) { most = room; best = an; pole = p; }
    }
    leg(i, H, best, pole, J);
  }
  finish(J, g);
}

void CabinDriver::posePilot(double dt, const glm::dmat4& g, const std::shared_ptr<CabinShape>& cabin, const dvec3& H, const Grip (&grip)[2], const dvec3 (&ball)[2]) {
  if (!ok() || !cabin) { shown_ = false; return; }
  shown_ = true;
  g_ = g;
  if (car_ != "helicopter") { car_ = "helicopter"; set_ = false; dress(*cabin); }
  opened_[0] = opened_[1] = 0;
  shape_->a = cabin->a; shape_->d = vec4(vec3(H), 0);
  std::vector<glm::dmat4> J(9, glm::translate(glm::dmat4(1), H));
  const glm::dmat4 lean = glm::rotate(glm::dmat4(1), -0.10, dvec3(1, 0, 0));
  J[0] = J[0] * lean;
  for (int i = 0; i < 2; i++) {
    const dvec3 y = glm::normalize(grip[i].along), z = glm::normalize(grip[i].ahead - y * glm::dot(grip[i].ahead, y));
    // (the left elbow close at your side, the right forearm resting on the thigh)
    hand(i, H + dvec3(lean * glm::dvec4(SH[i], 0)), grip[i].at, glm::dmat3(glm::cross(y, z), y, z), glm::normalize(i == 0 ? dvec3(0.42, -0.9, -0.45) : dvec3(-0.60, -1.0, -0.10)), dt, J);
    leg(i, H, ball[i] + dvec3(0, -0.055, -0.135), dvec3(i ? -0.34 : 0.34, 1.0, 0.10), J);   // (the knees apart: the stick stands between them)
  }
  finish(J, g);
}

void CabinDriver::finish(const std::vector<glm::dmat4>& J, const glm::dmat4& g) {
  pose_.joints.resize(9);
  for (size_t k = 0; k < 9; k++) pose_.joints[k] = mat4(J[k]);
  set_ = true;
  const vec3 fw = glm::normalize(vec3(g[2]));
  for (int i = 0; i < 2; i++) for (Model* m : {glove_[i].get(), open_[i][0].get(), open_[i][1].get()}) if (m) for (Material& q : m->materials) q.fanBase = vec4(fw, 1);
}

void CabinDriver::submit(Renderer& r, bool inside) const {
  if (!ok() || !shown_) return;
  (void)inside;
  const dvec3 o(g_[3]);
  const glm::dmat4 L = glm::translate(glm::dmat4(1), -o) * g_;
  r.submitModel(*body_, o, mat4(L), &pose_, outdoors_);
  for (int i = 0; i < 2; i++) r.submitModel(opened_[i] && open_[i][opened_[i] - 1] ? *open_[i][opened_[i] - 1] : *glove_[i], o, mat4(L * gloveM_[i]), nullptr, outdoors_);
}

} // namespace sl
