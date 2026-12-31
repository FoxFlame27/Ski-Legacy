#include "engine/lighten.h"
#include <meshoptimizer.h>
#include <algorithm>
#include <cmath>

namespace sl {

std::vector<LightCopy> lighten(const LightMesh& m, const std::vector<float>& errs) {
  std::vector<LightCopy> out(errs.size());
  for (size_t l = 0; l < errs.size(); l++) out[l].err = errs[l];
  if (m.n < 36 || !m.verts || errs.empty()) return out;
  const size_t st = m.stride;
  const bool uv = m.uv >= 0 && m.textured;
  // the metres a whole picture covers: a slip of the picture on the surface counts like a slip of the surface
  double mpu = 0;
  if (uv) {
    double a3 = 0, a2 = 0;
    for (size_t t = 0; t + 2 < m.n; t += 3) {
      const float *a = m.v + m.idx[t] * st, *b = m.v + m.idx[t + 1] * st, *c = m.v + m.idx[t + 2] * st;
      const double e1[3] = {double(b[0]) - a[0], double(b[1]) - a[1], double(b[2]) - a[2]}, e2[3] = {double(c[0]) - a[0], double(c[1]) - a[1], double(c[2]) - a[2]};
      const double x = e1[1] * e2[2] - e1[2] * e2[1], y = e1[2] * e2[0] - e1[0] * e2[2], z = e1[0] * e2[1] - e1[1] * e2[0];
      const float *ua = a + m.uv, *ub = b + m.uv, *uc = c + m.uv;
      a3 += std::sqrt(x * x + y * y + z * z);
      a2 += std::fabs((double(ub[0]) - ua[0]) * (double(uc[1]) - ua[1]) - (double(uc[0]) - ua[0]) * (double(ub[1]) - ua[1]));
    }
    if (a2 > 1e-9) mpu = std::sqrt(a3 / a2);
  }
  // what belongs to a vertex beside its place, one after the other as the simplifier reads it
  const bool nor = m.nor >= 0, col = m.col >= 0;
  const size_t na = (nor ? 3 : 0) + (mpu > 0 ? 2 : 0) + (col ? 3 : 0);
  std::vector<float> at(m.verts * std::max<size_t>(na, 1), 0.f);
  for (size_t v = 0; v < m.verts; v++) {
    float* o = &at[v * std::max<size_t>(na, 1)];
    const float* s = m.v + v * st;
    if (nor) { o[0] = s[m.nor]; o[1] = s[m.nor + 1]; o[2] = s[m.nor + 2]; o += 3; }
    if (mpu > 0) { o[0] = s[m.uv]; o[1] = s[m.uv + 1]; o += 2; }
    if (col) { o[0] = s[m.col]; o[1] = s[m.col + 1]; o[2] = s[m.col + 2]; }
  }
  const float ext = std::max(1e-6f, meshopt_simplifyScale(m.v, m.verts, st * sizeof(float)));
  std::vector<uint32_t> from(m.idx, m.idx + m.n), to;
  float was = 0;
  for (size_t l = 0; l < errs.size(); l++) {
    const float e = errs[l] - was;   // (what the copy before it strayed already is spent)
    if (e <= 0 || from.size() < 36) continue;
    // a normal may lean by a fifth where the shape is right to the hair, a colour change by a sixth of black to white
    float w[8] = {};
    size_t k = 0;
    if (nor) for (int i = 0; i < 3; i++) w[k++] = 5.f * e / ext;
    if (mpu > 0) for (int i = 0; i < 2; i++) w[k++] = float(mpu) / ext;
    if (col) for (int i = 0; i < 3; i++) w[k++] = 6.f * e / ext;
    to.resize(from.size());
    const size_t c = na ? meshopt_simplifyWithAttributes(to.data(), from.data(), from.size(), m.v, m.verts, st * sizeof(float), at.data(), na * sizeof(float), w, na, nullptr, 0, e,
                                                         meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune | meshopt_SimplifyPermissive, nullptr)
                        : meshopt_simplify(to.data(), from.data(), from.size(), m.v, m.verts, st * sizeof(float), 0, e, meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune, nullptr);
    if (c < 3 || c * 10 > from.size() * 9) continue;   // (hardly lighter; or gone altogether: too small to be left out by itself)
    to.resize(c);
    meshopt_optimizeVertexCache(to.data(), to.data(), to.size(), m.verts);
    out[l].idx = to;
    from.swap(to);
    was = errs[l];
  }
  return out;
}

} // namespace sl
