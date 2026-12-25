#include "game/treefx.h"
#include "engine/asset_manager.h"
#include "engine/audio.h"
#include "engine/renderer.h"
#include "world/scenery.h"
#include "world/snowtrails.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {

void TreeFx::load(AssetManager& assets) {
  ModelLoadOptions o;
  o.maxTextureSize = 1024;
  bough_ = assets.model("trees/bough", o);
  twig_ = assets.model("trees/twig", o);
  for (Model* m : {bough_.get(), twig_.get()}) {
    if (!m) continue;
    for (auto* mats : {&m->materials, &m->lodMaterials})
      for (Material& q : *mats) { q.shading = 1; q.lumNorm = 1.f / 0.08f; q.emissive = vec3(0); q.emissiveTex = {}; q.metallic = 0; }   // (the needles as on the trees: world/scenery)
  }
}

void TreeFx::hit(const Tree& t, const dvec3& at, const dvec3& v, bool trunk, double now, SnowTrails& snow, Audio* audio, bool vehicle) {
  const double sp = glm::length(v);
  if (sp < 2.5) return;
  const int64_t key = int64_t(std::llround(double(t.x) * 4)) * 4000037 + std::llround(double(t.z) * 4) + (trunk ? 1LL << 60 : 0);
  double& was = last_.try_emplace(key, -1e9).first->second;
  if (now - was < (trunk ? 1.2 : 0.22)) return;
  was = now;
  if (last_.size() > 400) last_.clear();
  snow_ = &snow;
  const double hard = clamp((sp - 2) / 16, 0.12, 1.0), H = double(t.s), top = std::min(H * 0.8, vehicle ? 3.6 : 2.6);
  const dvec3 dir = v / sp, side(dir.z, 0, -dir.x), C(double(t.x), at.y, double(t.z));
  const double crown = std::max(0.3, double(t.crown));
  const int nb = trunk ? 3 + int(hard * 7) : 1 + int(hard * 2.4), nt = trunk ? 8 + int(hard * 18) : 4 + int(hard * 8);
  for (int i = 0; i < nb + nt; i++) {
    if (P_.size() > 160) P_.erase(P_.begin());
    Piece e;
    e.twig = i >= nb;
    const double y = 0.35 + rnd() * top, w = (rnd() - 0.5) * 2;
    // (from the side of the crown you came through; the trunk's jolt also shakes some out of the far side)
    e.p = trunk ? C + side * (w * crown * 0.7) - dir * (crown * (0.2 + 0.5 * rnd())) : dvec3(at.x, at.y, at.z) + side * (w * 0.5) + dir * (0.4 * rnd());
    e.p.y = at.y + y;
    const double fw = trunk ? 0.10 + 0.35 * rnd() : 0.35 + 0.4 * rnd();
    e.v = v * fw + side * (w * (1.2 + sp * 0.16)) + dvec3(0, 1.0 + rnd() * (1.6 + 3.2 * hard), 0);
    e.w = dvec3(rnd() - 0.5, rnd() - 0.5, rnd() - 0.5) * (6.0 + 12 * hard);
    e.q = glm::angleAxis(rnd() * 6.2832, dvec3(0, 1, 0)) * glm::angleAxis((rnd() - 0.5) * 1.6, dvec3(1, 0, 0));
    e.qT = e.q;
    e.s = float(e.twig ? 0.16 + 0.22 * rnd() : clamp(crown * (0.42 + 0.4 * rnd()), 0.35, 1.5));
    e.t = 0; e.life = 26 + rnd() * 16; e.rest = false;
    P_.push_back(e);
  }
  // the snow: a cloud where you went in, then what the shaken crown lets go, from low down up to its tip
  const dvec3 mid(at.x, at.y + 1.1, at.z);
  snow.burst(mid, v * 0.32, int(14 + 46 * hard * (trunk ? 1 : 0.55)), 0.26f, float(2.2 + 2.4 * hard), 1.3f);
  if (trunk || H > 3) {
    const int waves = trunk ? 5 + int(hard * 5) : 2;
    for (int i = 0; i < waves; i++) falls_.push_back({dvec3(C.x + (rnd() - 0.5) * crown * 1.3, C.y + H * (0.22 + 0.62 * double(i) / double(waves)), C.z + (rnd() - 0.5) * crown * 1.3), 0.05 + 0.13 * i, float(crown * (1 - 0.6 * double(i) / double(waves))), int((trunk ? 16 : 7) * (0.5 + hard))});
  }
  if (audio) audio->impact("tree", float(trunk ? 0.35 + 0.65 * hard : 0.12 + 0.3 * hard));
}

void TreeFx::update(double dt) {
  if (dt <= 0) return;
  for (size_t i = 0; i < falls_.size();) {
    Fall& f = falls_[i];
    if ((f.t -= dt) > 0) { i++; continue; }
    if (snow_) snow_->burst(f.p, dvec3(0, -1.6, 0), f.n, 0.30f, f.r * 1.6f, 0.2f);
    falls_[i] = falls_.back(); falls_.pop_back();
  }
  for (size_t i = 0; i < P_.size();) {
    Piece& e = P_[i];
    e.t += dt;
    if (e.t > e.life + 3) { P_[i] = P_.back(); P_.pop_back(); continue; }
    const double gy = world_.groundHeight(e.p.x, e.p.z, e.p.y + 0.4);
    if (!e.rest) {
      e.v.y -= 9.81 * dt;
      const double drag = std::exp(-dt * (e.twig ? 2.4 : 1.1));   // (needles catch the air)
      e.v *= drag; e.w *= std::exp(-dt * 0.8);
      e.p += e.v * dt;
      const double wl = glm::length(e.w);
      if (wl > 1e-4) e.q = glm::normalize(glm::angleAxis(wl * dt, e.w / wl) * e.q);
      if (e.p.y < gy + 0.05) {
        e.p.y = gy + 0.05;
        if (e.v.y < -2.2 && !e.twig) { e.v.y *= -0.22; e.v.x *= 0.6; e.v.z *= 0.6; e.w *= 0.5; }
        else {   // it lies down flat on the slope, as it was heading
          e.rest = true;
          const double k = 0.5;
          const dvec3 n = glm::normalize(dvec3(world_.groundHeight(e.p.x - k, e.p.z, e.p.y + 1) - world_.groundHeight(e.p.x + k, e.p.z, e.p.y + 1), 2 * k, world_.groundHeight(e.p.x, e.p.z - k, e.p.y + 1) - world_.groundHeight(e.p.x, e.p.z + k, e.p.y + 1)));
          const dvec3 up = e.q * dvec3(0, 1, 0);
          dvec3 ax = glm::cross(up, n);
          const double sa = glm::length(ax), ang = std::atan2(sa, glm::dot(up, n));
          e.qT = (sa > 1e-6 ? glm::angleAxis(ang, ax / sa) : glm::dquat(1, 0, 0, 0)) * e.q;
        }
      }
    } else {
      const double f = std::min(1.0, dt * 7);
      e.v.x *= 1 - f * 0.7; e.v.z *= 1 - f * 0.7;
      e.p.x += e.v.x * dt; e.p.z += e.v.z * dt;
      e.q = glm::slerp(e.q, e.qT, f);
      e.p.y = gy + 0.05 - std::max(0.0, e.t - e.life) * 0.16;   // (at the end the snow takes it)
    }
    i++;
  }
}

void TreeFx::submit(Renderer& r) const {
  for (const Piece& e : P_) {
    const Model* m = e.twig ? twig_.get() : bough_.get();
    if (!m) continue;
    const dvec3 ext(double(e.s));
    r.submitModel(*m, e.p, mat4(glm::mat4_cast(e.q)) * glm::scale(mat4(1), vec3(e.s)), nullptr, !e.twig, 0, r.visible(e.p - ext, e.p + ext));
  }
}

} // namespace sl
