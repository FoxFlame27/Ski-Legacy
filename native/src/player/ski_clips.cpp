// See ski_clips.h.
#include <cstdlib>
#include "player/ski_clips.h"
#include "player/skier_rig.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {
using namespace three;

bool SkiClips::load(const std::vector<uint8_t>& b) {
  size_t at = 0;
  auto rd = [&](void* dst, size_t n) { if (at + n > b.size()) return false; std::memcpy(dst, b.data() + at, n); at += n; return true; };
  char magic[4]; uint32_t nb = 0, nc = 0;
  if (!rd(magic, 4) || std::memcmp(magic, "SKA1", 4) != 0 || !rd(&nb, 4) || !rd(&nc, 4) || nb != NB || nc != NC) return false;
  for (int i = 0; i < NB; i++) {
    float v[6];
    if (!rd(v, sizeof v)) return false;
    refDir[i] = V3(v[0], v[1], v[2]); refNrm[i] = V3(v[3], v[4], v[5]);
  }
  float m[2];
  if (!rd(m, sizeof m)) return false;
  leg = m[0]; hipY = m[1];
  for (int k = 0; k < NC; k++) {
    char name[24]; float fps = 30, speed = 0; uint32_t n = 0;
    if (!rd(name, 24) || !rd(&fps, 4) || !rd(&n, 4) || !rd(&speed, 4) || n > 100000) return false;
    Clip& C = c[k];
    C.fps = fps; C.speed = speed;
    C.f.resize(n);
    std::vector<float> row(NB * 4 + 12);
    for (uint32_t i = 0; i < n; i++) {
      if (!rd(row.data(), row.size() * 4)) return false;
      Frame& F = C.f[i];
      for (int q = 0; q < NB; q++) F.d[q] = Q(row[size_t(q * 4 + 3)], row[size_t(q * 4)], row[size_t(q * 4 + 1)], row[size_t(q * 4 + 2)]);
      const float* v = row.data() + NB * 4;
      // (a straight back: the animator's spine curls bone by bone, which balloons a padded jacket into a hump. The
      // chest keeps most of its lean, the bones under it line up with it.)
      static const int spineMode = std::getenv("SKI_LEGACY_SPINE") ? std::atoi(std::getenv("SKI_LEGACY_SPINE")) : 0;
      if (k < Walk && spineMode == 2) {   // (an even curve from the hips to the chest)
        const Q chest = F.d[3];
        F.d[0] = three::slerp(F.d[0], chest, 0.25); F.d[1] = three::slerp(F.d[0], chest, 0.4); F.d[2] = three::slerp(F.d[0], chest, 0.75);
      } else if (k < Walk && spineMode == 0) {
        const Q chest = three::slerp(F.d[0], F.d[3], 0.7);
        F.d[0] = chest; F.d[1] = chest;   // (one block from the hips up: the bend is at the hip joints, under the jacket's hem)
        const Q fix = three::mul(chest, three::conj(F.d[3]));   // (the shoulders and the neck come along with the chest)
        F.d[2] = chest; F.d[3] = chest;
        F.d[6] = three::qnormalize(three::mul(fix, F.d[6])); F.d[7] = three::qnormalize(three::mul(fix, F.d[7]));
      }
      F.hip = V3(v[0], v[1], v[2]); F.hipsPos = V3(v[3], v[4], v[5]); F.knee[0] = V3(v[6], v[7], v[8]); F.knee[1] = V3(v[9], v[10], v[11]);
    }
  }
  // the carves by their lean: going in (upright -> the deepest), coming out (the deepest -> upright again)
  for (int s = 0; s < 2; s++) {
    const Clip& C = c[TurnL + s];
    Turn& T = turn[s];
    const int n = int(C.f.size());
    if (n < 8) continue;
    std::vector<double> lean(static_cast<size_t>(n), 0.0);
    double mx = 0;
    for (int i = 0; i < n; i++) { lean[size_t(i)] = std::fabs(std::atan2(C.f[size_t(i)].hip.x, C.f[size_t(i)].hip.y)); mx = std::max(mx, lean[size_t(i)]); }
    if (mx < 0.05) continue;
    int a = 0, z = n - 1;
    while (a < n - 1 && lean[size_t(a)] < 0.98 * mx) a++;        // the deepest reached
    z = a;
    for (int i = a; i < n; i++) if (lean[size_t(i)] >= 0.98 * mx) z = i;   // ... and left
    int e = z;
    while (e < n - 1 && lean[size_t(e)] > 0.06 * mx) e++;        // upright again
    const int N = 33;
    T.in.resize(N); T.out.resize(N);
    for (int j = 0; j < N; j++) {
      const double want = mx * 0.98 * j / (N - 1);
      int i = 0;
      while (i < a && lean[size_t(i + 1)] < want) i++;
      double f = lean[size_t(i + 1)] > lean[size_t(i)] ? std::clamp((want - lean[size_t(i)]) / (lean[size_t(i + 1)] - lean[size_t(i)]), 0.0, 1.0) : 0;
      T.in[size_t(j)] = j == 0 ? 0 : (i + f) / C.fps;
      const double wo = std::max(want, 0.06 * mx);
      i = e;
      while (i > z && lean[size_t(i - 1)] < wo) i--;
      f = i > z && lean[size_t(i - 1)] > lean[size_t(i)] ? std::clamp((wo - lean[size_t(i)]) / (lean[size_t(i - 1)] - lean[size_t(i)]), 0.0, 1.0) : 0;
      T.out[size_t(j)] = (i - f) / C.fps;
    }
    T.tall = e / C.fps;
  }
  return true;
}

void SkiClips::mix(Frame& a, const Frame& b, double t) {
  if (t <= 0) return;
  if (t >= 1) { a = b; return; }
  for (int i = 0; i < NB; i++) a.d[i] = three::slerp(a.d[i], b.d[i], t);
  a.hip += (b.hip - a.hip) * t;
  a.hipsPos += (b.hipsPos - a.hipsPos) * t;
  for (int i = 0; i < 2; i++) a.knee[i] += (b.knee[i] - a.knee[i]) * t;
}

void SkiClips::mirror(Frame& f) {
  using B = RigModel;
  static const int other[NB] = {B::hips, B::spine0, B::spine1, B::spine2, B::neck, B::head, B::rSh, B::lSh, B::rArm, B::rFore, B::rHand,
                                B::lArm, B::lFore, B::lHand, B::rUp, B::rLeg, B::rFoot, B::lUp, B::lLeg, B::lFoot};
  Frame o = f;
  for (int i = 0; i < NB; i++) { const Q& q = f.d[other[i]]; o.d[i] = Q(q.w, q.x, -q.y, -q.z); }
  o.hip.x = -f.hip.x; o.hipsPos.x = -f.hipsPos.x;
  o.knee[0] = V3(-f.knee[1].x, f.knee[1].y, f.knee[1].z);
  o.knee[1] = V3(-f.knee[0].x, f.knee[0].y, f.knee[0].z);
  f = o;
}

void SkiClips::sample(int k, double t, bool loop, Frame& out) const {
  const Clip& C = c[k];
  const double d = C.dur();
  if (loop && d > 0) { t = std::fmod(t, d); if (t < 0) t += d; }
  t = std::clamp(t, 0.0, d);
  const double x = t * C.fps;
  const size_t i = std::min(C.f.size() - 1, size_t(x));
  out = C.f[i];
  if (i + 1 < C.f.size()) mix(out, C.f[i + 1], x - double(i));
}

void SkiClips::sampleTurn(int side, double u, double outW, Frame& o) const {
  const Turn& T = turn[side];
  if (T.in.empty()) { sample(TurnL + side, 0, false, o); return; }
  const double x = std::clamp(u, 0.0, 1.0) * double(T.in.size() - 1);
  const size_t i = std::min(T.in.size() - 2, size_t(x));
  const double f = x - double(i);
  sample(TurnL + side, T.in[i] + (T.in[i + 1] - T.in[i]) * f, false, o);
  if (outW > 0.001) {
    Frame b;
    sample(TurnL + side, T.out[i] + (T.out[i + 1] - T.out[i]) * f, false, b);
    mix(o, b, outW);
  }
}

std::shared_ptr<const SkiClips> SkiClips::get(AssetManager& assets) {
  static std::shared_ptr<const SkiClips> set;
  static bool tried = false;
  if (disabled() || std::getenv("SKI_LEGACY_NOCLIPS")) return nullptr;
  if (tried) return set;
  tried = true;
  std::string path = assets.modelPath("ski_anims");
  const size_t dot = path.rfind(".glb");
  if (dot != std::string::npos) path.replace(dot, 4, ".bin");
  std::vector<uint8_t> bytes;
  auto s = std::make_shared<SkiClips>();
  if (!assets.readBytes(path, bytes) || !s->load(bytes)) { SL_WARN("ski clips: %s missing or unreadable: the procedural poses alone", path.c_str()); return nullptr; }
  SL_INFO("ski clips: idle %.1f s, carves %.1f s (in by %.2f s, out from %.2f s), jump %.1f s, 360 %.1f s, walk %.1f s (%.2f m/s), run %.1f s (%.2f m/s)",
          s->c[Idle].dur(), s->c[TurnL].dur(), s->turn[0].in.empty() ? 0 : s->turn[0].in.back(), s->turn[0].out.empty() ? 0 : s->turn[0].out.back(),
          s->c[Jump].dur(), s->c[Spin].dur(), s->c[Walk].dur(), s->c[Walk].speed, s->c[Run].dur(), s->c[Run].speed);
  set = s;
  return set;
}

} // namespace sl
