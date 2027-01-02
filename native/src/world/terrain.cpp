#include "engine/vertex_pack.h"
#include "world/terrain.h"
#include "core/jobs.h"
#include "engine/renderer.h"
#include "world/world.h"
#include <future>
#include <algorithm>
#include <array>
#include <cmath>
#include <thread>
#include <chrono>
#include <functional>

namespace sl {

static constexpr int V = Terrain::SEG + 1;
static constexpr int FLOATS = 12; // pos3 normal3 data4 macro1 made1
static_assert((Terrain::SEG & (Terrain::SEG - 1)) == 0, "the grid's cells are laid out quarter by quarter");

/// Where the cell (i, j) lies in the index buffer: quarter by quarter, so that every half, quarter, eighth ... of a node
/// is one run of indices and can be drawn on its own (Terrain::pieces)
static uint32_t cellAt(uint32_t i, uint32_t j) {
  uint32_t m = 0;
  for (int b = 0; b < 12; b++) m |= ((i >> b) & 1u) << (2 * b) | ((j >> b) & 1u) << (2 * b + 1);
  return m;
}

Terrain::Terrain(gfx::Device& dev, World& world, JobSystem& jobs, float lodK)
  : dev_(dev), world_(world), jobs_(jobs), lodK_(lodK), alive_(std::make_shared<int>(1)) {
  // boundary ring (counter-clockwise), for the skirts
  for (int i = 0; i < V; i++) ring_.push_back(i);                       // j = 0
  for (int j = 1; j < V; j++) ring_.push_back(j * V + V - 1);           // i = V-1
  for (int i = V - 2; i >= 0; i--) ring_.push_back((V - 1) * V + i);    // j = V-1
  for (int j = V - 2; j >= 1; j--) ring_.push_back(j * V);              // i = 0
  std::vector<uint32_t> idx(size_t(Terrain::SEG) * Terrain::SEG * 6);
  // the same triangulation as world.meshHeight: the diagonal runs from (i+1, j) to (i, j+1); up-facing winding
  for (int j = 0; j < Terrain::SEG; j++)
    for (int i = 0; i < Terrain::SEG; i++) {
      uint32_t a = uint32_t(j * V + i), b = a + 1, c = a + V, d = c + 1;
      const uint32_t q[6] = {a, c, b, b, c, d};
      std::copy(q, q + 6, idx.begin() + size_t(cellAt(uint32_t(i), uint32_t(j))) * 6);
    }
  uint32_t base = uint32_t(V * V), R = uint32_t(ring_.size());
  for (uint32_t k = 0; k < R; k++) {
    uint32_t t0 = uint32_t(ring_[k]), t1 = uint32_t(ring_[(k + 1) % R]), s0 = base + k, s1 = base + (k + 1) % R;
    idx.insert(idx.end(), {t0, s0, t1, t1, s0, s1, t0, t1, s0, t1, s1, s0}); // both sides
  }
  indexCount_ = uint32_t(idx.size());
  // (the coarse grid after it: every other line, the skirts along every other ring vertex)
  coarseFirst_ = indexCount_;
  idx.resize(size_t(coarseFirst_) + size_t(Terrain::SEG / 2) * (Terrain::SEG / 2) * 6);
  for (int j = 0; j < Terrain::SEG; j += 2)
    for (int i = 0; i < Terrain::SEG; i += 2) {
      uint32_t a = uint32_t(j * V + i), b = a + 2, c = a + 2 * V, d = c + 2;
      const uint32_t q[6] = {a, c, b, b, c, d};
      std::copy(q, q + 6, idx.begin() + coarseFirst_ + size_t(cellAt(uint32_t(i / 2), uint32_t(j / 2))) * 6);
    }
  for (uint32_t k = 0; k < R; k += 2) {
    uint32_t t0 = uint32_t(ring_[k]), t1 = uint32_t(ring_[(k + 2) % R]), s0 = base + k, s1 = base + (k + 2) % R;
    idx.insert(idx.end(), {t0, s0, t1, t1, s0, s1, t0, t1, s0, t1, s1, s0});
  }
  coarseCount_ = uint32_t(idx.size()) - coarseFirst_;
  patchFirst_ = uint32_t(idx.size());   // (a slot of plain corners, three a triangle: cut)
  for (uint32_t k = 0; k < (base + R) / 3 * 3; k++) idx.push_back(k);
  ibo_ = dev_.createIndices(idx.data(), idx.size());
}

Terrain::~Terrain() {
  *alive_ = 0;
  while (jobs_.pending() > 0) std::this_thread::yield();
  for (Page& p : pages_) { dev_.destroy(p.vi); dev_.destroy(p.vbo); }
  dev_.destroy(ibo_);
}

void Terrain::computeDesired(const dvec3& cam) {
  desired_.clear();
  desiredSet_.clear();
  double px = cam.x, pz = cam.z;
  int64_t rx = int64_t(std::floor(px / ROOT_SIZE)), rz = int64_t(std::floor(pz / ROOT_SIZE));
  struct Item { Key k; double d; };
  std::vector<Item> out;
  std::function<void(int64_t, int64_t, int64_t)> visit = [&](int64_t x, int64_t z, int64_t size) {
    double cx = x + size / 2.0, cz = z + size / 2.0;
    double dx = std::max(std::fabs(px - cx) - size / 2.0, 0.0), dz = std::max(std::fabs(pz - cz) - size / 2.0, 0.0);
    double d = std::hypot(dx, dz);
    if (size > MIN_SIZE && d < size * lodK_) {
      int64_t h = size / 2;
      visit(x, z, h); visit(x + h, z, h); visit(x, z + h, h); visit(x + h, z + h, h);
    } else out.push_back({{x, z, size}, d});
  };
  for (int i = -1; i <= 1; i++)
    for (int j = -1; j <= 1; j++) visit((rx + i) * int64_t(ROOT_SIZE), (rz + j) * int64_t(ROOT_SIZE), int64_t(ROOT_SIZE));
  std::sort(out.begin(), out.end(), [](const Item& a, const Item& b) { return a.d < b.d; });
  for (auto& it : out) { desired_.push_back(it.k); desiredSet_.insert(it.k); }
}

void Terrain::build(const Key& k, CpuNode& out) const {
  const double x0 = double(k.x), z0 = double(k.z), size = double(k.size), st = size / SEG;
  const int W = V + 2;
  std::vector<double> H(size_t(W) * W);
  const double spacing = st > 3 ? st : 0;
  for (int j = -1; j <= V; j++)
    for (int i = -1; i <= V; i++) H[size_t(j + 1) * W + (i + 1)] = world_.height(x0 + i * st, z0 + j * st, spacing);
  // (terrain.js marks the groomed runs on the 128-512 m nodes only; here also on the coarser ones out to 2 km nodes,
  // so the pistes read as smooth bright bands down the far slopes)
  const bool near = size <= 2048;
  std::vector<CorridorHit> runs(near ? size_t(W) * W : 0);
  if (near) for (int j = -1; j <= V; j++) for (int i = -1; i <= V; i++) runs[size_t(j + 1) * W + (i + 1)] = world_.runAt(x0 + i * st, z0 + j * st);
  const auto lane = [&](const CorridorHit& c) { return st <= 12 ? 1.0 : std::clamp(c.w / st, 0.0, 1.0); };
  // terrain.js macro slope: the slope without the crags' cliff bands and small bumps (heights band-limited to
  // 40 m on a coarse grid every MS vertices); the shader tells cliff zones from open slopes by it
  const int MS = 4, MV = SEG / MS + 1, mw = MV + 2;
  const double mst = st * MS;
  std::vector<double> M(size_t(mw) * mw), macro(size_t(MV) * MV);
  for (int j = -1; j <= MV; j++)
    for (int i = -1; i <= MV; i++) M[size_t(j + 1) * mw + (i + 1)] = world_.height(x0 + i * mst, z0 + j * mst, std::max(40.0, mst));
  for (int j = 0; j < MV; j++)
    for (int i = 0; i < MV; i++) {
      double mx = M[size_t(j + 1) * mw + i] - M[size_t(j + 1) * mw + i + 2], mz = M[size_t(j) * mw + i + 1] - M[size_t(j + 2) * mw + i + 1];
      macro[size_t(j) * MV + i] = 1 - (2 * mst) / std::sqrt(mx * mx + 4 * mst * mst + mz * mz);
    }
  const size_t count = size_t(V) * V + ring_.size();
  out.verts.assign(count * FLOATS, 0.f);
  out.minY = 1e30f; out.maxY = -1e30f;
  for (int j = 0; j < V; j++)
    for (int i = 0; i < V; i++) {
      float* o = &out.verts[(size_t(j) * V + i) * FLOATS];
      double h = H[size_t(j + 1) * W + (i + 1)];
      double hl = H[size_t(j + 1) * W + i], hr = H[size_t(j + 1) * W + i + 2];
      double hd = H[size_t(j) * W + i + 1], hu = H[size_t(j + 2) * W + i + 1];
      double nx = hl - hr, ny = 2 * st, nz = hd - hu, nl = std::sqrt(nx * nx + ny * ny + nz * nz);
      nx /= nl; ny /= nl; nz /= nl;
      o[0] = float(x0 + i * st); o[1] = float(h); o[2] = float(z0 + j * st);   // (its place in the world: whole metres, exact)
      o[3] = float(nx); o[4] = float(ny); o[5] = float(nz);
      double wx = x0 + i * st, wz = z0 + j * st;
      double forest = world_.forest(wx, wz, h, std::sqrt(std::max(0.0, 1 - ny * ny)) / std::max(ny, 0.05));
      // (the closed woods along the runs too, less the runs and lift lanes themselves: the far slopes' dark canopy)
      const double grove = world_.groves(wx, wz, h, std::sqrt(std::max(0.0, 1 - ny * ny)) / std::max(ny, 0.05), CorridorHit{});
      if (grove > forest) forest = grove;
      if (!near && forest > 0.05) { const CorridorHit c = world_.corridorAt(wx, wz); if (c.any && c.kind == CorridorKind::Lift && c.w > 6) { if (c.d < 2) forest *= 0.45; } else if (c.any && c.d < 3) forest *= 1 - lane(c); }   // (on the coarse far tiles a lane takes only the share of the wood it really cuts: no broad white stripes on the mountains across the valley)
      double g = 0, dx = 0, dz = 0, made = 0, trod = 0;   // (trod: packed by everybody's skis at a lift; made: the runs and the banks beside them, laid by the groomer and the diggers: snow, however steep)
      if (near) {
        const CorridorHit* at = &runs[size_t(j + 1) * W + i + 1];
        CorridorHit c = *at;
        if (c.any && c.groomed && std::fabs(c.d) < 7 && st <= 4) {   // (where two edges meet in a sharp corner this grid made teeth of it: the corners are rounded as wide as it can show)
          double sum = 0;
          for (int b = -1; b <= 1; b++) for (int a = -1; a <= 1; a++) {
            const CorridorHit& n = at[b * W + a];
            sum += (a ? 1 : 2) * (b ? 1 : 2) * std::clamp(n.groomed ? n.d : 1e9, c.d - 1.5 * st, c.d + 1.5 * st);
          }
          c.d = sum / 16;
        }
        if (c.any && c.groomed) {
          g = lane(c) * (1 - std::min(1.0, std::max(0.0, (c.d + 3) / 6)));
          forest *= 1 - g;
          double m = 4 + std::max(-100.0, std::min(100.0, c.lat)) / 50;
          dx = c.dx * m; dz = c.dz * m;
          made = lane(c) * (1 - smoothstep(16, 28, c.d));
        } else if (c.any && c.d < 4) forest *= c.kind == CorridorKind::Lift && c.w > 6 ? 0.45 : 1 - lane(c);
        double pad = world_.padInfluence(wx, wz);
        // (Dec 31 2026, the user: "the pistes are kinda far away of the ski lift") the round place at a lift is trodden
        // snow, no groomed run: on it the lanes from the lift into every run show, combed and with an edge
        const double field = world_.fieldAt(wx, wz);
        if (field < 40) {
          // (it thins out over some thirty metres, further here, less far there: a hard edge drew a grey disc from above)
          trod = 1 - smoothstep(-26, 10, field + 8 * std::sin(wx * 0.071 + wz * 0.043) + 6 * std::sin(wz * 0.113 - wx * 0.031));
          if (pad > 0.02) { trod = std::max(trod, 1 - smoothstep(0, 30, field)); forest = 0; }
          forest *= 1 - trod;
          made = std::max(made, 1 - smoothstep(16, 28, field));   // (the banks round it)
          if (dx == 0 && dz == 0) dx = 1;
        } else if (pad > 0.02) {   // (levelled ground is groomed too, out to where it fades. Both together, not the one or the other: switching over put a tooth into the groomed snow's edge)
          if (pad > g) forest = 0;
          g = 1 - (1 - g) * (1 - std::min(1.0, pad * 1.5));
          if (dx == 0 && dz == 0) dx = 1;
        }
      }
      o[6] = float(forest); o[7] = float(g); o[8] = float(dx); o[9] = float(dz);
      {
        double fi = double(i) / MS, fj = double(j) / MS;
        int i0 = std::min(MV - 2, int(std::floor(fi))), j0 = std::min(MV - 2, int(std::floor(fj)));
        double ti = fi - i0, tj = fj - j0;
        double a = macro[size_t(j0) * MV + i0], b = macro[size_t(j0) * MV + i0 + 1], cc = macro[size_t(j0 + 1) * MV + i0], dd = macro[size_t(j0 + 1) * MV + i0 + 1];
        o[10] = float((a + (b - a) * ti) * (1 - tj) + (cc + (dd - cc) * ti) * tj);
        o[11] = float(0.5 * std::max(made, std::min(1.0, trod * 4)) + 0.5 * trod);   // (the lower half: made, the upper: trodden, on made ground only)
      }
      out.minY = std::min(out.minY, o[1]); out.maxY = std::max(out.maxY, o[1]);
    }
  if (k.size == int64_t(MIN_SIZE) && !openings_.empty()) bank(out);
  const float skirt = float(std::max(2.0, size * 0.02));
  for (size_t r = 0; r < ring_.size(); r++) {
    const float* s = &out.verts[size_t(ring_[r]) * FLOATS];
    float* d = &out.verts[(size_t(V) * V + r) * FLOATS];
    std::copy(s, s + FLOATS, d);
    d[1] -= skirt;
  }
  out.minY -= skirt;
  if (k.size == int64_t(MIN_SIZE) && !openings_.empty()) cut(out);
  // how far every other line of the grid passes over the ground between (Terrain::submit: the shadows)
  const auto y = [&](int i, int j) { return out.verts[(size_t(j) * V + i) * FLOATS + 1]; };
  float over = 0;
  for (int j = 0; j < V; j++)
    for (int i = 0; i < V; i++) {
      if (!((i | j) & 1)) continue;
      const float c = !(j & 1) ? (y(i - 1, j) + y(i + 1, j)) / 2 : !(i & 1) ? (y(i, j - 1) + y(i, j + 1)) / 2 : (y(i + 1, j - 1) + y(i - 1, j + 1)) / 2;
      over = std::max(over, c - y(i, j));
    }
  out.off = over;
}

// Behind a portal's wall the hill was cut away for the track, and the grid's two metre steps made that cut a row of teeth,
// rock and sky by turns over the wall and spikes of snow in front of it. Its corners are brought into line with the wall:
// those in front of it stand at its foot, those behind it under its coping, and from there the ground goes up to the hill.
// (Only the picture: it is filled up, never dug out, and nobody gets behind the walls.)
void Terrain::bank(CpuNode& n) const {
  const double st = MIN_SIZE / SEG, x0 = double(n.key.x), z0 = double(n.key.z);
  constexpr double LINE = -0.5, BAND = 2.9, LID = -4.1, HILL = -9.5;
  for (const Opening& o : openings_) {
    const double R = 11 + o.wall;
    if (o.p.x < x0 - R || o.p.x > x0 + MIN_SIZE + R || o.p.z < z0 - R || o.p.z > z0 + MIN_SIZE + R) continue;
    auto place = [&](double a, double b) { return dvec2(o.p.x + a * o.fx - b * o.fz, o.p.z + a * o.fz + b * o.fx); };
    const double top = o.p.y + o.crest;
    // the ground behind the wall, a metres out of it (negative), b across
    auto fill = [&](double a, double b, double own) {
      const dvec2 h = place(HILL, b);
      const double hill = world_.height(h.x, h.y), lid = std::min(top, hill);
      const double side = 1 - smoothstep(o.wall - 1.5, o.wall + 0.5, std::fabs(b));
      const double t = lid + (hill - lid) * std::clamp((LID - a) / (LID - HILL), 0.0, 1.0);
      return std::max(own, own + (t - own) * side);
    };
    for (int j = 0; j < V; j++) for (int i = 0; i < V; i++) {
      float* v = &n.verts[(size_t(j) * V + size_t(i)) * FLOATS];
      const double dx = x0 + i * st - o.p.x, dz = z0 + j * st - o.p.z, a = dx * o.fx + dz * o.fz, b = dx * -o.fz + dz * o.fx;
      if (a < HILL || a > LINE + BAND || std::fabs(b) > o.wall + 0.5) continue;
      if (a > LINE) {
        if (v[1] > top - 2 || std::fabs(b) > o.wall - 0.3) continue;
        const dvec2 q = place(LINE + 0.15, b);
        v[0] = float(q.x); v[2] = float(q.y); v[3] = 0; v[4] = 1; v[5] = 0; v[10] = 0; v[11] = 0.5f;
        continue;
      }
      double at = a;
      if (a > LINE - BAND && std::fabs(b) < o.wall - 0.3) { at = LINE - 0.1; const dvec2 q = place(at, b); v[0] = float(q.x); v[2] = float(q.y); }
      const double h = fill(at, b, v[1]);
      if (at == a && h < v[1] + 0.02) {   // (ground of its own that stands higher: snow like the rest over the wall, or every other corner of the steep edge shows as a tooth of rock)
        const float k = float((1 - smoothstep(o.wall - 1.5, o.wall + 0.5, std::fabs(b))) * smoothstep(HILL, LID, a));
        const vec3 m = glm::normalize(glm::mix(vec3(v[3], v[4], v[5]), vec3(0, 1, 0), 0.75f * k));
        v[3] = m.x; v[4] = m.y; v[5] = m.z; v[6] *= 1 - k; v[10] = std::min(v[10], 1 - 0.75f * k); v[11] += (0.5f - v[11]) * k;
        continue;
      }
      v[1] = float(h);
      auto near = [&](double da, double db) { const dvec2 q = place(std::min(a, LINE - BAND) + da, b + db); return fill(std::min(a, LINE - BAND) + da, b + db, world_.height(q.x, q.y)); };
      const double sa = (near(1, 0) - near(-1, 0)) / 2, sb = (near(0, 1) - near(0, -1)) / 2;
      const dvec3 nn = glm::normalize(dvec3(-(sa * o.fx - sb * o.fz), 1, -(sa * o.fz + sb * o.fx)));
      v[3] = float(nn.x); v[4] = float(nn.y); v[5] = float(nn.z); v[6] = 0; v[10] = float(std::min(double(v[10]), 0.25)); v[11] = 0.5f;
    }
  }
  for (size_t i = 0; i < size_t(V) * V; i++) { const float y = n.verts[i * FLOATS + 1]; n.minY = std::min(n.minY, y); n.maxY = std::max(n.maxY, y); }
}

// The cells a tunnel's mouth goes through are left out and drawn again without what stood in the opening: every triangle is
// cut along the opening's sides, crown and floor; what lies inside is laid flat on its floor in front of the portal, and is
// gone behind it.
void Terrain::cut(CpuNode& n) const {
  const double st = MIN_SIZE / SEG, x0 = double(n.key.x), z0 = double(n.key.z);
  constexpr double FRONT = 2.9, BACK = 16, FLOOR = -0.32;
  using P = std::array<float, FLOATS>;
  std::vector<P> tris;
  // (tube: the cell lies in a tunnel's middle; nothing is level in front there, all of it goes)
  auto cell = [&](const Opening& o, int i, int j, bool tube) {
    // (a corner in the opening's own frame: out of the tunnel, across, over the rail)
    auto own = [&](const P& p) {
      const double dx = p[0] - o.p.x, dz = p[2] - o.p.z, a = dx * o.fx + dz * o.fz;
      return dvec3(a, dx * -o.fz + dz * o.fx, p[1] - o.p.y - a * o.rise);
    };
    // (its six sides: positive outside)
    auto side = [&](int k, const dvec3& q) {
      switch (k) { case 0: return tube ? -1.0 : q.x - FRONT; case 1: return tube ? -1.0 : -BACK - q.x; case 2: return q.y - o.half; case 3: return -o.half - q.y; case 4: return q.z - o.crown; default: return FLOOR - q.z; }
    };
    auto mix = [](const P& a, const P& b, double t) { P r; for (int i = 0; i < FLOATS; i++) r[size_t(i)] = float(a[size_t(i)] + (double(b[size_t(i)]) - a[size_t(i)]) * t); return r; };
    {
      P c[4];
      for (int k = 0; k < 4; k++) std::copy_n(&n.verts[(size_t(j + (k >> 1)) * V + size_t(i + (k & 1))) * FLOATS], FLOATS, c[k].begin());
      std::vector<P> kept;
      bool hit = false;
      for (int t = 0; t < 2; t++) {
        std::vector<P> in = t ? std::vector<P>{c[1], c[2], c[3]} : std::vector<P>{c[0], c[2], c[1]};
        std::vector<P> mine;
        auto fan = [&](const std::vector<P>& q) { for (size_t k = 1; k + 1 < q.size(); k++) { mine.push_back(q[0]); mine.push_back(q[k]); mine.push_back(q[k + 1]); } };
        const std::vector<P> whole = in;
        for (int k = 0; k < 6 && in.size() > 2; k++) {
          std::vector<P> a, b;   // (outside this side, inside it)
          for (size_t e = 0; e < in.size(); e++) {
            const P &p = in[e], &q = in[(e + 1) % in.size()];
            const double sp = side(k, own(p)), sq = side(k, own(q));
            (sp > 0 ? a : b).push_back(p);
            if ((sp > 0) != (sq > 0)) { const P m = mix(p, q, sp / (sp - sq)); a.push_back(m); b.push_back(m); }
          }
          if (a.size() > 2) fan(a);
          in = std::move(b);
        }
        if (in.size() < 3) { for (const P& p : whole) kept.push_back(p); continue; }   // (it does not reach into the opening)
        hit = true;
        kept.insert(kept.end(), mine.begin(), mine.end());
        if (tube) continue;
        // (the snow in front of the portal goes on level to its foot)
        std::vector<P> f;
        for (size_t e = 0; e < in.size(); e++) {
          const P &p = in[e], &q = in[(e + 1) % in.size()];
          const double sp = own(p).x + 0.7, sq = own(q).x + 0.7;
          if (sp > 0) f.push_back(p);
          if ((sp > 0) != (sq > 0)) f.push_back(mix(p, q, sp / (sp - sq)));
        }
        for (P& p : f) { const dvec3 q = own(p); p[1] = float(o.p.y + q.x * o.rise + FLOOR); p[3] = 0; p[4] = 1; p[5] = 0; }
        if (f.size() > 2) for (size_t k = 1; k + 1 < f.size(); k++) { kept.push_back(f[0]); kept.push_back(f[k]); kept.push_back(f[k + 1]); }
      }
      if (!hit || tris.size() + kept.size() > (size_t(V) * V + ring_.size()) / 3 * 3) return;
      const uint32_t at = cellAt(uint32_t(i), uint32_t(j));
      if (std::find(n.open.begin(), n.open.end(), at) != n.open.end()) return;
      n.open.push_back(at);
      tris.insert(tris.end(), kept.begin(), kept.end());
    }
  };
  for (const Opening& o : openings_) {
    const double R = BACK + o.half + 2;
    if (o.p.x < x0 - R || o.p.x > x0 + MIN_SIZE + R || o.p.z < z0 - R || o.p.z > z0 + MIN_SIZE + R) continue;
    const int i0 = std::max(0, int(std::floor((o.p.x - R - x0) / st))), i1 = std::min(SEG - 1, int(std::floor((o.p.x + R - x0) / st)));
    const int j0 = std::max(0, int(std::floor((o.p.z - R - z0) / st))), j1 = std::min(SEG - 1, int(std::floor((o.p.z + R - z0) / st)));
    for (int j = j0; j <= j1; j++) for (int i = i0; i <= i1; i++) cell(o, i, j, false);
  }
  // (Jan 2 2027: a splinter of rock stood in the Schrofen tunnel, 20 m in. Between its two mouths a tube is cleared cell by
  // cell, each in the frame of the piece of the line nearest to it)
  for (const Tube& t : tubes_) {
    const double R = t.half + st * 1.5;
    std::vector<size_t> near;
    for (size_t k = 0; k + 1 < t.pts.size(); k++) {
      const dvec3 &a = t.pts[k], &b = t.pts[k + 1];
      if (std::max(a.x, b.x) > x0 - R && std::min(a.x, b.x) < x0 + MIN_SIZE + R && std::max(a.z, b.z) > z0 - R && std::min(a.z, b.z) < z0 + MIN_SIZE + R) near.push_back(k);
    }
    if (near.empty()) continue;
    for (int j = 0; j < SEG; j++) for (int i = 0; i < SEG; i++) {
      const double cx = x0 + (i + 0.5) * st, cz = z0 + (j + 0.5) * st;
      double best = R * R;
      Opening o{};
      for (const size_t k : near) {
        const dvec3 &a = t.pts[k], &b = t.pts[k + 1];
        const double ex = b.x - a.x, ez = b.z - a.z, l2 = ex * ex + ez * ez;
        if (l2 < 1e-6) continue;
        const double u = ((cx - a.x) * ex + (cz - a.z) * ez) / l2, v = std::clamp(u, 0.0, 1.0);
        if ((k == 0 && u < 0) || (k + 2 == t.pts.size() && u > 1)) continue;   // (out in front of a mouth)
        const double qx = a.x + ex * v - cx, qz = a.z + ez * v - cz, d = qx * qx + qz * qz, l = std::sqrt(l2);
        if (d < best) { best = d; o = {a + (b - a) * v + dvec3(0, 0.25, 0), ex / l, ez / l, (b.y - a.y) / l, t.half, t.crown, -1, 0}; }
      }
      if (best < R * R) cell(o, i, j, true);
    }
  }
  // (and no skirt hangs in there: on a steep hillside the tile's edge climbs right through a tube, and its skirt with it, a
  // splinter of rock from the road up into the vault)
  std::vector<const Tube*> near;
  for (const Tube& t : tubes_)
    for (const dvec3& q : t.pts) if (q.x > x0 - 30 && q.x < x0 + MIN_SIZE + 30 && q.z > z0 - 30 && q.z < z0 + MIN_SIZE + 30) { near.push_back(&t); break; }
  std::vector<const Opening*> mouths;
  for (const Opening& o : openings_) if (const double w = BACK + o.half; o.p.x > x0 - w && o.p.x < x0 + MIN_SIZE + w && o.p.z > z0 - w && o.p.z < z0 + MIN_SIZE + w) mouths.push_back(&o);
  const auto open = [&](const dvec3& q) {
    for (const Opening* m : mouths) {
      const Opening& o = *m;
      const double dx = q.x - o.p.x, dz = q.z - o.p.z, a = dx * o.fx + dz * o.fz, b = dx * -o.fz + dz * o.fx, h = q.y - o.p.y - a * o.rise;
      if (a < FRONT && a > -BACK && std::fabs(b) < o.half && h < o.crown && h > FLOOR) return true;
    }
    for (const Tube* t : near)
      for (size_t k = 0; k + 1 < t->pts.size(); k++) {
        const dvec3 &a = t->pts[k], &b = t->pts[k + 1];
        const double ex = b.x - a.x, ez = b.z - a.z, l2 = std::max(1e-9, ex * ex + ez * ez), u = std::clamp(((q.x - a.x) * ex + (q.z - a.z) * ez) / l2, 0.0, 1.0);
        if (std::hypot(a.x + ex * u - q.x, a.z + ez * u - q.z) > t->half) continue;
        if (const double h = q.y - (a.y + (b.y - a.y) * u); h > -0.1 && h < t->crown + 0.25) return true;
      }
    return false;
  };
  const size_t R = ring_.size();
  if (!near.empty() || !mouths.empty()) for (size_t r = 0; r < R; r++) {
    const float *a = &n.verts[size_t(ring_[r]) * FLOATS], *b = &n.verts[size_t(ring_[(r + 1) % R]) * FLOATS];
    const float drop = std::max(2.f, float(MIN_SIZE * 0.02));
    bool in = false;
    for (int k = 0; k <= 12 && !in; k++) for (int d = 0; d <= 2 && !in; d++) {
      const double u = k / 12.0;
      in = open(dvec3(a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u - drop * d / 2.0, a[2] + (b[2] - a[2]) * u));
    }
    if (in) for (size_t k = r + R - 1; k <= r + R + 2; k++) n.verts[(size_t(V) * V + k % R) * FLOATS + 1] = n.verts[size_t(ring_[k % R]) * FLOATS + 1];
  }
  std::sort(n.open.begin(), n.open.end());
  n.patch.reserve(tris.size() * FLOATS);
  for (const P& p : tris) n.patch.insert(n.patch.end(), p.begin(), p.end());
}

// Corners into a free place of the big buffers.
void Terrain::put(const std::vector<float>& verts, int& page, int& slot) {
  const PackedVerts pv = packGround(verts.data(), verts.size() / FLOATS, FLOATS);
  const size_t room = (size_t(V) * V + ring_.size()) * 28;
  for (size_t i = 0; i < given_.size();) {   // (three pictures are in the making at most)
    if (given_[i].frame + 4 > dev_.frame) { i++; continue; }
    pages_[size_t(given_[i].page)].free.push_back(given_[i].slot);
    given_[i] = given_.back(); given_.pop_back();
  }
  page = -1;
  for (size_t i = 0; i < pages_.size() && page < 0; i++) if (!pages_[i].free.empty()) page = int(i);
  if (page < 0) {
    page = int(pages_.size());
    Page p;
    p.vbo = dev_.createBuffer(gfx::BufferUsage::Vertex, nullptr, room * size_t(SLOTS));
    p.vi = dev_.createVertexInput(pv.layout, {p.vbo}, ibo_);
    for (int i = SLOTS - 1; i >= 0; i--) p.free.push_back(i);
    pages_.push_back(std::move(p));
  }
  Page& p = pages_[size_t(page)];
  slot = p.free.back(); p.free.pop_back();
  dev_.writeFresh(p.vbo, pv.data.data(), pv.data.size(), room * size_t(slot));
}

void Terrain::upload(CpuNode& n) {
  GpuNode g;
  put(n.verts, g.page, g.slot);
  g.patch = uint32_t(n.patch.size() / FLOATS);
  if (g.patch) put(n.patch, g.patchPage, g.patchSlot);
  g.minY = n.minY; g.maxY = n.maxY; g.off = n.off; g.open = std::move(n.open);
  if (keepHeights) { g.h.resize(size_t(V) * V); for (size_t i = 0; i < g.h.size(); i++) g.h[i] = n.verts[i * FLOATS + 1]; }
  active_[n.key] = g;
}

void Terrain::prune() {
  for (auto it = active_.begin(); it != active_.end();) {
    if (!desiredSet_.count(it->first)) { giveBack(it->second); it = active_.erase(it); }
    else ++it;
  }
}

void Terrain::update(const dvec3& cam, int maxUploads) {
  if (std::hypot(cam.x - lastCenter_.x, cam.z - lastCenter_.z) > 24) {
    lastCenter_ = cam;
    computeDesired(cam);
    // after a jump (a teleport, out of a room, off a lift) the ground under the camera is built here and now: the coarse
    // far node that would stand in for it lies up to a metre off, and whoever stands there is in it up to the hips
    // (whole blocks of one cell of the coarsest node, 256 m: what is left of its stand-in then ends on their edges)
    constexpr int64_t BLOCK = int64_t(ROOT_SIZE) / SEG;
    std::vector<Key> now;
    for (const Key& k : desired_) {
      if (active_.count(k) || k.size > BLOCK) continue;
      const double bx = std::floor(double(k.x) / double(BLOCK)) * double(BLOCK), bz = std::floor(double(k.z) / double(BLOCK)) * double(BLOCK);
      const double dx = std::max({bx - cam.x, cam.x - bx - double(BLOCK), 0.0}), dz = std::max({bz - cam.z, cam.z - bz - double(BLOCK), 0.0});
      if (std::hypot(dx, dz) <= 45) now.push_back(k);
    }
    if (!now.empty()) {
      std::vector<std::future<std::unique_ptr<CpuNode>>> work;
      for (const Key& k : now) work.push_back(std::async(std::launch::async, [this, k] { auto n = std::make_unique<CpuNode>(); n->key = k; build(k, *n); return n; }));
      for (auto& w : work) upload(*w.get());
    }
  }
  // queue builds, nearest first, a few ahead of the workers
  int inFlight = int(queued_.size());
  for (const Key& k : desired_) {
    if (inFlight >= jobs_.threads() * 3) break;
    if (active_.count(k) || queued_.count(k)) continue;
    queued_.insert(k);
    inFlight++;
    std::weak_ptr<int> alive = alive_;
    jobs_.push([this, k, alive] {
      if (alive.expired()) return;
      auto n = std::make_unique<CpuNode>();
      n->key = k;
      build(k, *n);
      std::lock_guard<std::mutex> l(doneM_);
      done_.push_back(std::move(n));
    });
  }
  std::vector<std::unique_ptr<CpuNode>> ready;
  {
    std::lock_guard<std::mutex> l(doneM_);
    int n = std::min<int>(maxUploads, int(done_.size()));
    for (int i = 0; i < n; i++) ready.push_back(std::move(done_[size_t(i)]));
    done_.erase(done_.begin(), done_.begin() + n);
  }
  for (auto& n : ready) {
    queued_.erase(n->key);
    if (desiredSet_.count(n->key) && !active_.count(n->key)) upload(*n);
  }
  if (queued_.empty()) prune();
}

void Terrain::finish(const dvec3& cam) {
  update(cam, 1000);
  while (true) {
    bool all = true;
    for (const Key& k : desired_) if (!active_.count(k)) { all = false; break; }
    if (all) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    update(cam, 1000);
  }
  prune();
}

// An old node stands in where its replacements are not built yet, and only there: drawn whole it would lie over (and up
// to metres above) the new ground beside them, and whoever stands on that would be in the snow up to the hips.
// Returns the parts of it to draw (first cell i, j, cells across m); the whole node: one part of SEG cells
std::vector<Terrain::Piece> Terrain::pieces(const Key& k) const {
  std::vector<Piece> out;
  std::vector<Key> built, missing;
  for (const Key& q : desired_)
    if (k.x < q.x + q.size && q.x < k.x + k.size && k.z < q.z + q.size && q.z < k.z + k.size) (active_.count(q) ? built : missing).push_back(q);
  if (missing.empty()) return out;
  const double cell = double(k.size) / SEG;
  auto any = [&](const std::vector<Key>& v, int i, int j, int m) {
    const double x0 = double(k.x) + i * cell, z0 = double(k.z) + j * cell, w = m * cell;
    for (const Key& q : v) if (x0 < double(q.x + q.size) && double(q.x) < x0 + w && z0 < double(q.z + q.size) && double(q.z) < z0 + w) return true;
    return false;
  };
  std::function<void(int, int, int)> split = [&](int i, int j, int m) {
    if (!any(missing, i, j, m)) return;
    if (!any(built, i, j, m)) { out.push_back({i, j, m}); return; }
    if (m == 1) return;
    const int h = m / 2;
    split(i, j, h); split(i + h, j, h); split(i, j + h, h); split(i + h, j + h, h);
  };
  split(0, 0, SEG);
  return out;
}

double Terrain::drawnHeight(double x, double z) const {
  double top = std::nan("");
  for (const auto& [k, n] : active_) {
    if (n.h.empty() || x < double(k.x) || z < double(k.z) || x >= double(k.x + k.size) || z >= double(k.z + k.size)) continue;
    const double st = double(k.size) / SEG, fx = (x - double(k.x)) / st, fz = (z - double(k.z)) / st;
    const int i = std::min(SEG - 1, int(fx)), j = std::min(SEG - 1, int(fz));
    if (!desiredSet_.count(k)) {   // (standing in for its replacements, as in submit)
      bool cover = false;
      for (const Piece& q : pieces(k)) if (i >= q.i && i < q.i + q.m && j >= q.j && j < q.j + q.m) { cover = true; break; }
      if (!cover) continue;
    }
    const double tx = fx - i, tz = fz - j;
    const auto& hs = n.h;   // (a lambda may not take a structured binding by name on the Mac's older compiler)
    auto at = [&hs](int a, int b) { return double(hs[size_t(b) * V + size_t(a)]); };
    const double hb = at(i + 1, j), hc = at(i, j + 1);
    double y;
    if (tx + tz <= 1) { const double ha = at(i, j); y = ha + (hb - ha) * tx + (hc - ha) * tz; }
    else { const double hd = at(i + 1, j + 1); y = hd + (hc - hd) * (1 - tx) + (hb - hd) * (1 - tz); }
    if (std::isnan(top) || y > top) top = y;
  }
  return top;
}

int Terrain::pending() const {
  int n = 0;
  for (const Key& k : desired_) if (!active_.count(k)) n++;
  return n;
}

void Terrain::submit(Renderer& r, double shadowMax, bool coarse) {
  bool missing = false;
  for (const Key& k : desired_) if (!active_.count(k)) { missing = true; break; }
  const dvec3 cam = r.camera().pos, hi = glm::floor(cam / 64.0) * 64.0;
  const int nC = std::min(4, r.shadowCascades());
  // (the shadow maps whose texels are coarser than this take the ground by every other line of its grid, a quarter of the
  // triangles, moved a little away from the light: it was as much ground again as the picture itself showed)
  int far = 0;
  float push[5] = {};
  for (int q = 0; q < nC; q++) if (r.cascadeTexel(q) >= 0.12f) { far |= 2 << q; push[q + 1] = 0.45f; }
  seen_.clear();
  std::vector<Piece> part;
  for (auto& [k, n] : active_) {
    const bool want = desiredSet_.count(k) > 0;
    if (!want && !missing) continue;
    const dvec3 bmin(double(k.x), n.minY, double(k.z)), bmax(double(k.x + k.size), n.maxY, double(k.z + k.size));
    int all = r.visible(bmin, bmax) ? 1 : 0;
    if (double(k.size) <= shadowMax) for (int q = 0; q < nC; q++) if (r.groundInCascade(bmin, bmax, q)) all |= 2 << q;
    if (!all) continue;
    const double d = std::hypot(std::max({bmin.x - cam.x, cam.x - bmax.x, 0.0}), std::max({bmin.z - cam.z, cam.z - bmax.z, 0.0}));
    // (the far half of where a size of tile is drawn, from some 800 m on: every other line of its grid, a quarter of the
    // triangles. The next size up, a little further off, is that coarse anyway; a cell stays under eight pixels)
    const bool thin = coarse || (double(k.size) > MIN_SIZE && d > double(k.size) * lodK_ * 1.45);
    for (int pass = 0; pass < 2; pass++) {
      const bool light = thin || pass == 1;
      const int half = n.off < 0.40f ? far : 0;   // (a steep face or a lip: its coarse grid stood out of it and threw dark lines on it)
      const int mask = thin ? (pass == 0 ? all : 0) : pass == 0 ? all & ~half : all & half;
      if (!mask) continue;
      if (!want) {   // (an old node: only where its replacements are not built yet)
        part = pieces(k);
        if (part.empty()) continue;
        if (part[0].m < SEG) {
          for (const Piece& q : part) {
            const int c = light ? 2 : 1;
            if (q.m < c) { seen_.push_back({d, n.page, n.slot, cellAt(uint32_t(q.i), uint32_t(q.j)) * 6, uint32_t(q.m) * uint32_t(q.m) * 6, mask}); continue; }
            seen_.push_back({d, n.page, n.slot, (light ? coarseFirst_ : 0) + cellAt(uint32_t(q.i / c), uint32_t(q.j / c)) * 6, uint32_t(q.m / c) * uint32_t(q.m / c) * 6, mask});
          }
          continue;
        }
      }
      if (!light && !n.open.empty()) {   // (round the cells a tunnel's mouth opens, then what is left of those)
        uint32_t at = 0;
        for (uint32_t c : n.open) { if (c * 6 > at) seen_.push_back({d, n.page, n.slot, at, c * 6 - at, mask}); at = (c + 1) * 6; }
        seen_.push_back({d, n.page, n.slot, at, indexCount_ - at, mask});
        if (n.patch) seen_.push_back({d, n.patchPage, n.patchSlot, patchFirst_, n.patch, mask});
        continue;
      }
      seen_.push_back({d, n.page, n.slot, light ? coarseFirst_ : 0, light ? coarseCount_ : indexCount_, mask});
    }
  }
  std::sort(seen_.begin(), seen_.end(), [](const Seen& a, const Seen& b) { return a.d < b.d; });   // (the near ground hides the far)
  for (Page& p : pages_) for (auto& l : p.list) l.clear();
  for (const Seen& e : seen_)
    for (int q = 0; q <= nC; q++) if (e.mask >> q & 1) pages_[size_t(e.page)].list[q].push_back({e.first, e.count, uint32_t(e.slot) * uint32_t(V * V + int(ring_.size()))});
  for (const Page& p : pages_)
    for (int q = 0; q <= nC; q++) r.submitLand(p.vi, p.list[q].data(), uint32_t(p.list[q].size()), hi, q - 1, push[q]);
  // (after a long way or a jump the tiles are in fewer buffers again: an empty last one goes)
  if (pages_.size() > 1) {
    Page& p = pages_.back();
    p.idle = p.free.size() == size_t(SLOTS) ? p.idle + 1 : 0;
    if (p.idle > 600) { dev_.destroy(p.vi); dev_.destroy(p.vbo); pages_.pop_back(); }
  }
}

} // namespace sl
