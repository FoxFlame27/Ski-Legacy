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
  // A house's picture is cut into thousands of pieces, and a copy may not stretch the picture from one piece over to
  // another: such a triangle shows whatever lies between the two, a speckle of other colours on the wall. Where that
  // happens the pieces' edges are kept, and the copy is made again. (Keeping all of them doubles the triangles.)
  std::vector<unsigned char> keep;
  std::vector<uint32_t> same, seam;
  if (mpu > 0) {
    keep.assign(m.verts, 0);
    same.resize(m.verts);
    meshopt_generatePositionRemap(same.data(), m.v, m.verts, st * sizeof(float));
    std::vector<unsigned char> edge(m.verts, 0);
    for (size_t v = 0; v < m.verts; v++) {
      const float *a = m.v + v * st + m.uv, *b = m.v + same[v] * st + m.uv;
      if (std::hypot(double(a[0]) - b[0], double(a[1]) - b[1]) * mpu > 0.25 * errs[0]) edge[same[v]] = 1;
    }
    for (uint32_t v = 0; v < m.verts; v++) if (edge[v]) seam.push_back(v);
    std::sort(seam.begin(), seam.end(), [&](uint32_t a, uint32_t b) { return m.v[a * st] < m.v[b * st]; });
  }
  auto torn = [&](const std::vector<uint32_t>& tri, size_t n, float err) {
    size_t found = 0;
    for (size_t t = 0; t + 2 < n; t += 3) {
      bool bad = false;
      for (int k = 0; k < 3 && !bad; k++) {
        const float *a = m.v + tri[t + size_t(k)] * st, *b = m.v + tri[t + size_t((k + 1) % 3)] * st;
        const double way = std::hypot(double(a[0]) - b[0], double(a[1]) - b[1], double(a[2]) - b[2]);
        bad = std::hypot(double(a[m.uv]) - b[m.uv], double(a[m.uv + 1]) - b[m.uv + 1]) * mpu > 3 * way + err;
      }
      if (!bad) continue;
      // (every edge of the picture's pieces that lay where this triangle lies now)
      const float *a = m.v + tri[t] * st, *b = m.v + tri[t + 1] * st, *c = m.v + tri[t + 2] * st;
      float lo[3], hi[3];
      for (int i = 0; i < 3; i++) { lo[i] = std::min({a[i], b[i], c[i]}) - err; hi[i] = std::max({a[i], b[i], c[i]}) + err; }
      const double ab[3] = {double(b[0]) - a[0], double(b[1]) - a[1], double(b[2]) - a[2]}, ac[3] = {double(c[0]) - a[0], double(c[1]) - a[1], double(c[2]) - a[2]};
      const double n[3] = {ab[1] * ac[2] - ab[2] * ac[1], ab[2] * ac[0] - ab[0] * ac[2], ab[0] * ac[1] - ab[1] * ac[0]}, nn = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      for (auto it = std::lower_bound(seam.begin(), seam.end(), lo[0], [&](uint32_t s, float x) { return m.v[s * st] < x; }); it != seam.end() && m.v[*it * st] <= hi[0]; ++it) {
        const float* p = m.v + *it * st;
        if (keep[*it] || p[1] < lo[1] || p[1] > hi[1] || p[2] < lo[2] || p[2] > hi[2]) continue;
        if (nn > 1e-12 && std::fabs((p[0] - a[0]) * n[0] + (p[1] - a[1]) * n[1] + (p[2] - a[2]) * n[2]) > 2 * err * nn) continue;
        keep[*it] = 1; found++;
      }
    }
    if (found) for (size_t v = 0; v < m.verts; v++) keep[v] = keep[same[v]] ? (unsigned char)(meshopt_SimplifyVertex_Protect) : (unsigned char)(0);
    return found;
  };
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
    size_t c = 0;
    for (int go = 0; go < 2; go++) {
      to.resize(from.size());
      c = na ? meshopt_simplifyWithAttributes(to.data(), from.data(), from.size(), m.v, m.verts, st * sizeof(float), at.data(), na * sizeof(float), w, na, keep.empty() ? nullptr : keep.data(), 0, e,
                                              meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune | meshopt_SimplifyPermissive, nullptr)
             : meshopt_simplify(to.data(), from.data(), from.size(), m.v, m.verts, st * sizeof(float), 0, e, meshopt_SimplifyErrorAbsolute | meshopt_SimplifyPrune, nullptr);
      if (keep.empty() || !torn(to, c, errs[l])) break;
    }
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
