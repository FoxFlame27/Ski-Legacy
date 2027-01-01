// The roads, junctions and car parks as one surface (Transport::inside): the exported strips get how far inside its edge
// each point lies (the shader draws the edge line and the snow at the sides by that: they run round a junction's corners
// and on into the side road), a side road's strip takes on the level of the road it joins and ends at its edge, and every
// junction, car park entry and car park's rim is laid over it as a fine sheet that runs out under the snow beside it.
#include "world/resort.h"
#include "core/log.h"
#include "gfx/gfx.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <unordered_map>
#include <zstd.h>

namespace sl {
namespace {
struct Vert { float p[3]; int8_t n[4]; float uv[2]; uint8_t c[4]; };
static_assert(sizeof(Vert) == 28);
constexpr double HALF = Transport::ROAD_HALF, CELL = 0.5, TILE = 48, LIP = 1.4;
uint8_t unit(double v) { return uint8_t(std::lround(clamp(v, 0, 1) * 255)); }
// (metres inside the edge, -1.5 .. 3.6, in a byte: 2 cm; shaders.h kind 8)
uint8_t edge(double e) { return unit((e + 1.5) / 5.1); }
double lump(double x, double z) { return std::sin(x * 1.9 + 1.7 * std::sin(z * 0.83)) * std::sin(z * 2.3 + 1.3 * std::sin(x * 0.71 + 2.0)); }
}

void Resort::layRoads(const Transport& T) {
  if (!T.loaded()) return;
  const auto began = std::chrono::steady_clock::now();
  // how much of a road's lanes and of its edge line there is at a place: they end where it runs into another one or a car park
  auto marks = [&](int ri, double x, double z) {
    double lane = T.ownLane(ri, x, z), line = 1;
    for (const Transport::LotGate& g : T.gates) if (std::hypot(g.at.x - x, g.at.y - z) < 30) {
      const double in = T.lotInside(T.lots[size_t(g.lot)], x, z);
      lane = std::min(lane, smoothstep(2.5, 9.0, -in)); line = std::min(line, smoothstep(0.5, 4.5, -in));
    }
    return unit(0.5 * std::max(line, lane) + 0.5 * lane);
  };
  size_t moved = 0, strips = 0;
  double most = 0;
  Material sheet; bool have = false;
  std::vector<uint8_t> raw;
  std::vector<Chunk> keep;
  std::vector<size_t> paints;
  unpacking_.clear();
  keep.reserve(chunks_.size() + 256);
  // (the height of what lies there already, on the grid of the sheets laid over it below)
  std::unordered_map<int64_t, float> under;
  auto key = [](int64_t i, int64_t j) { return (i << 32) ^ (j & 0xffffffff); };
  auto near = [&](double x0, double z0, double x1, double z1) {   // (a junction, a car park's entry or a car park there)
    for (const auto& j : T.joints) if (j.at.x > x0 - 26 && j.at.x < x1 + 26 && j.at.y > z0 - 26 && j.at.y < z1 + 26) return true;
    for (const Lot& L : T.lots) { const double r = std::hypot(L.hw, L.hd) + 8; if (!L.building && !L.paved && L.x > x0 - r && L.x < x1 + r && L.z > z0 - r && L.z < z1 + r) return true; }
    for (const auto& g : T.gates) if (g.at.x > x0 - 26 && g.at.x < x1 + 26 && g.at.y > z0 - 26 && g.at.y < z1 + 26) return true;
    return false;
  };
  for (Chunk& c : chunks_) {
    const bool strip = c.mat.roadSnow == 1, mouth = c.mat.name == "roadsnow-mouth";
    const bool paint = c.mat.roadSnow == 0 && c.mat.alpha == Material::Alpha::Blend && !c.mat.baseTex && std::fabs(c.mat.baseColor.x - 0.8148f) < 0.002f && std::fabs(c.mat.baseColor.y - 0.8308f) < 0.002f && c.what.rfind("transport", 0) == 0;
    const bool lot = c.mat.roadSnow == 2 && !mouth;
    if (mouth) { sheet = c.mat; have = true; continue; }   // (laid anew below)
    if (!strip && !paint && !lot) { keep.push_back(std::move(c)); continue; }
    if (lot && !have) sheet = c.mat;
    if (c.model) {
      for (auto& mesh : c.model->meshes) for (auto& p : mesh.primitives) { dev_.destroy(p.input); dev_.destroy(p.vbo); dev_.destroy(p.ibo); }
      c.model.reset();
      stream_.loaded--; stream_.gpuBytes -= c.verts * 28 + c.tris * 12;
    }
    raw.resize(c.raw);
    if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), c.packed.data(), c.packed.size()))) { keep.push_back(std::move(c)); continue; }
    Vert* v = reinterpret_cast<Vert*>(raw.data());
    if (lot) {
      for (size_t i = 0; i < c.verts; i++) { const double x = c.origin.x + v[i].p[0], z = c.origin.z + v[i].p[2]; v[i].c[0] = 0; v[i].c[1] = 255;
        bool paved = false;
        for (const Lot& L : T.lots) paved |= L.paved && T.lotInside(L, x, z) > -14;
        v[i].c[2] = edge(paved ? 3.0 : T.inside(x, z));
        for (const auto& g : T.gates) if (const double by = std::hypot(g.at.x - x, g.at.y - z); by < 20) {   // (its entry: the road comes in on its level)
          const Lot& L = T.lots[size_t(g.lot)];
          // (as far as the ground is cut to the road: World::height)
          if (T.lotInside(L, x, z) > -3) v[i].p[1] += float((L.y + 0.035 - c.origin.y - v[i].p[1]) * (1 - smoothstep(12, 20, by)) * (1 - smoothstep(5.2, 9.0, T.onRoad(g.road, x, z).d)));
        }
      }
      c.mat.vertexColor = false;
    } else {
      std::vector<int> cand;   // (the roads this piece can belong to)
      for (size_t i = 0; i < c.verts; i++) {
        const auto h = T.nearestRoad(c.origin.x + v[i].p[0], c.origin.z + v[i].p[2], 6);
        if (h.road >= 0 && std::find(cand.begin(), cand.end(), h.road) == cand.end()) cand.push_back(h.road);
      }
      std::vector<int> of(c.verts, -1);
      for (size_t i = 0; i < c.verts; i++) {
        const double x = c.origin.x + v[i].p[0], z = c.origin.z + v[i].p[2], y = c.origin.y + v[i].p[1];
        double best = 1e9; Transport::OnRoad on;
        for (int ri : cand) {
          const auto o = T.onRoad(ri, x, z);
          if (o.d > 6) continue;
          // (whose strip it is: as far from the middle as its picture says, as far along, on its level)
          const double off = strip ? std::fabs(std::fabs((v[i].uv[0] - 0.5) * 2 * HALF) - o.d) + 0.2 * std::min(5.0, std::fabs(v[i].uv[1] * 13.5 - o.s)) + 0.3 * std::fabs(y - 0.035 - o.y) : 0;
          bool side = false;
          if (!strip) for (const auto& j : T.joints) side |= j.side == ri && std::hypot(j.at.x - x, j.at.y - z) < 24;
          if (strip ? off < best : side) { best = off; of[i] = ri; on = o; }
        }
        if (of[i] < 0) { if (strip) { v[i].c[0] = 255; v[i].c[1] = 255; v[i].c[2] = edge(HALF - T.laneDistance(x, z)); } continue; }
        // (round a junction and a car park's entry the exported strips have a levelling of their own: the roads' level instead)
        double by = 1e9;
        for (const auto& j : T.joints) by = std::min(by, std::hypot(j.at.x - x, j.at.y - z));
        for (const auto& g : T.gates) by = std::min(by, std::hypot(g.at.x - x, g.at.y - z));
        const double up = by > 34 ? 0 : (T.levelOn(of[i], on, x, z) + 0.035 - y) * (1 - smoothstep(24, 34, by));
        if (std::fabs(up) > 0.002) { v[i].p[1] += float(up); moved++; most = std::max(most, std::fabs(up)); }
        if (!strip) continue;
        const double kept = v[i].c[0] < 5 ? 1 : clamp(double(v[i].c[1]) / v[i].c[0], 0, 1);
        v[i].c[0] = marks(of[i], x, z); v[i].c[1] = unit(kept); v[i].c[2] = edge(T.inside(x, z));
      }
      if (paint) {   // (laid on the finished surface below; none where two roads flow together at a sharp angle)
        c.mat.alpha = Material::Alpha::Opaque;
        uint8_t* ib = raw.data() + c.verts * 28;
        const size_t one = 3 * (c.i16 ? 2 : 4);
        size_t kept = 0;
        for (size_t t = 0; t < c.tris; t++) {
          uint32_t q = 0;
          if (c.i16) { uint16_t w; std::memcpy(&w, ib + t * one, 2); q = w; } else std::memcpy(&q, ib + t * one, 4);
          const double x = c.origin.x + v[q].p[0], z = c.origin.z + v[q].p[2];
          if (std::any_of(T.joints.begin(), T.joints.end(), [&](const auto& j) { return !j.butt && j.lean < 0.6 && std::hypot(j.at.x - x, j.at.y - z) < 26; })) continue;
          if (kept != t) std::memmove(ib + kept * one, ib + t * one, one);
          kept++;
        }
        c.tris = kept;
      } else {
        c.mat.vertexColor = false;
        strips++;
      }
    }
    if (!c.tris) continue;
    if (!paint) {
      const uint8_t* ib = raw.data() + c.verts * 28;
      auto at = [&](size_t k) { if (c.i16) { uint16_t q; std::memcpy(&q, ib + k * 2, 2); return uint32_t(q); } uint32_t q; std::memcpy(&q, ib + k * 4, 4); return q; };
      for (size_t t = 0; t < c.tris; t++) {
        dvec3 q[3];
        for (int k = 0; k < 3; k++) { const Vert& w = v[at(t * 3 + size_t(k))]; q[k] = c.origin + dvec3(w.p[0], w.p[1], w.p[2]); }
        const dvec3 lo = glm::min(q[0], glm::min(q[1], q[2])), hi = glm::max(q[0], glm::max(q[1], q[2]));
        const double det = (q[1].x - q[0].x) * (q[2].z - q[0].z) - (q[2].x - q[0].x) * (q[1].z - q[0].z);
        if (std::fabs(det) < 1e-9 || !near(lo.x, lo.z, hi.x, hi.z)) continue;
        for (int64_t i = int64_t(std::ceil(lo.x / CELL)); i <= int64_t(std::floor(hi.x / CELL)); i++) for (int64_t j = int64_t(std::ceil(lo.z / CELL)); j <= int64_t(std::floor(hi.z / CELL)); j++) {
          const double x = double(i) * CELL - q[0].x, z = double(j) * CELL - q[0].z, a = (x * (q[2].z - q[0].z) - z * (q[2].x - q[0].x)) / det, b = (z * (q[1].x - q[0].x) - x * (q[1].z - q[0].z)) / det;
          if (a > -1e-6 && b > -1e-6 && a + b < 1 + 1e-6) { const float y = float(q[0].y + (q[1].y - q[0].y) * a + (q[2].y - q[0].y) * b); auto [it, fresh] = under.try_emplace(key(i, j), y); it->second = std::max(it->second, y); }
        }
      }
    }
    if (const char* e = std::getenv("SKI_LEGACY_ROADDUMP")) {   // (debug: x,z,r: how high the road's pieces lie there over the line the paving joins)
      double q[3] = {};
      std::sscanf(e, "%lf,%lf,%lf", q, q + 1, q + 2);
      for (size_t i = 0; i < c.verts; i++) {
        const double x = c.origin.x + v[i].p[0], z = c.origin.z + v[i].p[2];
        if (std::hypot(x - q[0], z - q[1]) < q[2]) SL_INFO("[road] piece %zu (%s) alpha %d %s %d (%.2f, %.2f) cover %d inside %.2f: %.3f over its line, %.3f over the ground, %.3f over where you stand", keep.size(), c.what.c_str(), int(c.mat.alpha), c.mat.name.c_str(), int(c.mat.roadSnow), x, z, int(v[i].c[1]), T.inside(x, z), c.origin.y + v[i].p[1] - world_.village().roadTop(x, z), c.origin.y + v[i].p[1] - world_.meshHeight(x, z),
          c.origin.y + v[i].p[1] - (world_.roadSurface ? world_.roadSurface(x, z, world_.meshHeight(x, z), c.origin.y + v[i].p[1] + 1) : world_.height(x, z)));
      }
    }
    dvec3 lo(1e30), hi(-1e30);
    for (size_t i = 0; i < c.verts; i++) { const dvec3 q = c.origin + dvec3(v[i].p[0], v[i].p[1], v[i].p[2]); lo = glm::min(lo, q); hi = glm::max(hi, q); }
    c.bmin = lo; c.bmax = hi;
    c.packed.resize(ZSTD_compressBound(c.raw));
    c.packed.resize(ZSTD_compress(c.packed.data(), c.packed.size(), raw.data(), c.raw, 1));
    c.packed.shrink_to_fit();
    if (paint) paints.push_back(keep.size());
    keep.push_back(std::move(c));
  }
  chunks_ = std::move(keep);

  // ---- the junctions' corners, the car parks' entries and rims, on one grid of half a metre
  struct Node { double e = -9, y = 0, u = 0, v = 0; float a = 0; uint8_t r = 0; bool need = false; };
  std::unordered_map<int64_t, Node> nodes;
  std::map<std::pair<int64_t, int64_t>, std::vector<std::pair<int64_t, int64_t>>> tiles;
  std::unordered_map<int64_t, char> taken;
  auto node = [&](int64_t i, int64_t j, int ref) -> const Node& {
    auto [it, fresh] = nodes.try_emplace(key(i, j));
    Node& q = it->second;
    if (!fresh) return q;
    const double x = double(i) * CELL, z = double(j) * CELL;
    double single = 0;
    q.e = T.inside(x, z, &single);
    if (q.e < -LIP - 0.4) return q;
    const Lot* on = nullptr; double rim = -1e9;
    for (const Lot& L : T.lots) if (!L.building && !L.paved) { const double in = T.lotInside(L, x, z); if (in > rim) { rim = in; on = &L; } }
    // its level: the road's, the car park's on it, and between the two
    double dHost = 1e9; int over = 0;
    Transport::OnRoad R;
    if (ref >= 0) { R = T.onRoad(ref, x, z); dHost = R.d; }
    auto level = [&](double x, double z) {
      double rd = 0, ry = 0, sum = 0, w = 0;
      if (T.roadLevel(x, z, rd, ry)) { const double k = std::max(0.0, rd - HALF), v = 1.0 / (0.01 + k * k * k * k); sum += ry * v; w += v; }
      if (on && rim > -12) { const double k = std::max(0.0, -T.lotInside(*on, x, z)), v = 1.0 / (0.01 + k * k * k * k); sum += on->y * v; w += v; }
      return w > 0 ? sum / w : std::nan("");
    };
    for (size_t r = 0; r < T.roads.size(); r++) if (int(r) == ref || std::any_of(T.joints.begin(), T.joints.end(), [&](const auto& J) { return (J.side == int(r) || J.host == int(r)) && std::fabs(J.at.x - x) < 34 && std::fabs(J.at.y - z) < 34; }))
      over += T.onRoad(int(r), x, z).d < HALF + 1.2;
    const double g = world_.meshHeight(x, z);
    double top = level(x, z);
    if (std::isnan(top)) top = g;
    // (exactly on what lies there, and between two of them on by as much as they are off that level beside it)
    if (auto it = under.find(key(i, j)); it != under.end()) top = it->second - 0.035;
    else {
      double off = 0, w = 0.02;
      for (int64_t a = -6; a <= 6; a++) for (int64_t b = -6; b <= 6; b++) if (auto it = under.find(key(i + a, j + b)); it != under.end()) {
        const double y = level(x + double(a) * CELL, z + double(b) * CELL), d2 = double(a * a + b * b) * CELL * CELL, v = 1 / (d2 * d2 + 0.004);
        if (!std::isnan(y)) { off += (it->second - 0.035 - y) * v; w += v; }
      }
      top += off / w;
    }
    const double bend = q.e - single;
    const bool lip = on && std::fabs(rim - q.e) < 0.02 && rim > -LIP - 0.4 && rim < 1.6;
    q.need = bend > 0.01 || over > 1 || lip || (on && rim > -1.2 && dHost < HALF + 1.2);
    const double t = smoothstep(0.15, -LIP, q.e), soft = clamp(1 - std::fabs(q.e + 0.45) / 0.7, 0, 1);
    q.y = std::max(top + 0.043 + (g + 0.03 - top - 0.043) * t, g + 0.02) + 0.045 * soft * soft * (3 - 2 * soft) * (0.7 + 0.5 * lump(x, z));
    const double shown = lip ? 1 : smoothstep(0.0, 0.10, bend);
    q.a = float(shown + (1 - shown) * smoothstep(-0.05, 0.35, q.e));
    const bool gate = std::any_of(T.gates.begin(), T.gates.end(), [&](const auto& G) { return std::hypot(G.at.x - x, G.at.y - z) < 24; });
    if (ref >= 0 && dHost < 40) {
      q.u = 0.5 - R.lat / (2 * HALF); q.v = R.s / 13.5;
      const double lane = smoothstep(-0.1, 0.6, HALF - dHost);
      q.r = gate ? uint8_t(std::min<int>(marks(ref, x, z), unit(0.5 + 0.5 * lane))) : unit(0.5 + 0.5 * lane * T.ownLane(ref, x, z));
    }
    if (rim > 0) q.r = 0;
    return q;
  };
  auto cover = [&](double x0, double z0, double x1, double z1, int ref) {
    for (int64_t i = int64_t(std::floor(x0 / CELL)); i <= int64_t(std::floor(x1 / CELL)); i++)
      for (int64_t j = int64_t(std::floor(z0 / CELL)); j <= int64_t(std::floor(z1 / CELL)); j++) {
        char& had = taken[key(i, j)];
        if (had) continue;
        const Node a = node(i, j, ref), b = node(i + 1, j, ref), c = node(i, j + 1, ref), d = node(i + 1, j + 1, ref);
        if (!(a.need || b.need || c.need || d.need) || std::min({a.e, b.e, c.e, d.e}) < -LIP) continue;
        had = 1;
        tiles[{int64_t(std::floor(double(i) * CELL / TILE)), int64_t(std::floor(double(j) * CELL / TILE))}].push_back({i, j});
      }
  };
  for (const auto& j : T.joints) cover(j.at.x - 22, j.at.y - 22, j.at.x + 22, j.at.y + 22, j.host);
  for (const auto& g : T.gates) cover(g.at.x - 20, g.at.y - 20, g.at.x + 20, g.at.y + 20, g.road);
  for (const Lot& L : T.lots) if (!L.building && !L.paved) { const double r = std::hypot(L.hw, L.hd) + 2; cover(L.x - r, L.z - r, L.x + r, L.z + r, -1); }
  size_t tris = 0, sheets = 0;
  sheet.vertexColor = false; sheet.shading = 8; sheet.roadSnow = 3; sheet.alpha = Material::Alpha::Blend; sheet.name = "roadsnow-joint";
  for (auto& [tile, cells] : tiles) {
    Chunk c;
    c.origin = dvec3((double(tile.first) + 0.5) * TILE, 0, (double(tile.second) + 0.5) * TILE);
    c.origin.y = nodes[key(cells[0].first, cells[0].second)].y;
    std::vector<Vert> vs; std::vector<uint32_t> ix;
    std::unordered_map<int64_t, uint32_t> id;
    dvec3 lo(1e30), hi(-1e30);
    auto put = [&](int64_t i, int64_t j) {
      auto [it, fresh] = id.try_emplace(key(i, j), uint32_t(vs.size()));
      if (!fresh) return it->second;
      const Node& q = nodes[key(i, j)];
      const dvec3 p(double(i) * CELL, q.y, double(j) * CELL), l = p - c.origin;
      auto h = [&](int64_t a, int64_t b) { auto f = nodes.find(key(a, b)); return f != nodes.end() && f->second.e >= -LIP - 0.4 ? f->second.y : q.y; };
      const dvec3 n = glm::normalize(dvec3(h(i - 1, j) - h(i + 1, j), 2 * CELL, h(i, j - 1) - h(i, j + 1)));
      Vert o{{float(l.x), float(l.y), float(l.z)}, {int8_t(std::lround(n.x * 127)), int8_t(std::lround(n.y * 127)), int8_t(std::lround(n.z * 127)), 0}, {float(q.u), float(q.v)}, {q.r, unit(q.a), edge(q.e), 255}};
      vs.push_back(o);
      lo = glm::min(lo, p); hi = glm::max(hi, p);
      return it->second;
    };
    for (auto& [i, j] : cells) {
      const uint32_t a = put(i, j), b = put(i + 1, j), d = put(i, j + 1), e = put(i + 1, j + 1);
      for (uint32_t q : {a, d, b, b, d, e}) ix.push_back(q);
    }
    c.bmin = lo; c.bmax = hi; c.shadow = false; c.mat = sheet; c.verts = vs.size(); c.tris = ix.size() / 3; c.i16 = false; c.raw = vs.size() * 28 + ix.size() * 4;
    c.what = "transport mesh, junction";
    raw.resize(c.raw);
    std::memcpy(raw.data(), vs.data(), vs.size() * 28); std::memcpy(raw.data() + vs.size() * 28, ix.data(), ix.size() * 4);
    c.packed.resize(ZSTD_compressBound(c.raw));
    c.packed.resize(ZSTD_compress(c.packed.data(), c.packed.size(), raw.data(), c.raw, 1));
    c.packed.shrink_to_fit();
    tris += c.tris; sheets++;
    chunks_.push_back(std::move(c));
  }
  for (size_t k : paints) {
    Chunk& c = chunks_[k];
    raw.resize(c.raw);
    ZSTD_decompress(raw.data(), raw.size(), c.packed.data(), c.packed.size());
    Vert* v = reinterpret_cast<Vert*>(raw.data());
    for (size_t i = 0; i < c.verts; i++) {
      const double fx = (c.origin.x + v[i].p[0]) / CELL, fz = (c.origin.z + v[i].p[2]) / CELL, u = fx - std::floor(fx), w = fz - std::floor(fz);
      const int64_t a = int64_t(std::floor(fx)), b = int64_t(std::floor(fz));
      double sum = 0, all = 0;
      for (int di = 0; di < 2; di++) for (int dj = 0; dj < 2; dj++) {
        const double q = (di ? u : 1 - u) * (dj ? w : 1 - w);
        if (auto n = nodes.find(key(a + di, b + dj)); n != nodes.end() && n->second.e > -0.5) { sum += n->second.y * q; all += q; }
        else if (auto m = under.find(key(a + di, b + dj)); m != under.end()) { sum += m->second * q; all += q; }
      }
      if (all > 0.2) v[i].p[1] = float(sum / all + 0.014 - c.origin.y);
    }
    c.packed.resize(ZSTD_compressBound(c.raw));
    c.packed.resize(ZSTD_compress(c.packed.data(), c.packed.size(), raw.data(), c.raw, 1));
    c.packed.shrink_to_fit();
  }
  stream_.chunks = chunks_.size();
  SL_INFO("roads: %zu strips; %zu points of theirs levelled at junctions (up to %.2f m); junctions and car park rims: %zu triangles in %zu sheets, %.2f s", strips, moved, most, tris, sheets,
          std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
}

// (debug) SKI_LEGACY_ROADCHECK (=before: the strips and mouths as exported): every place where roads, car parks and road ends
// meet, as drawn, point by point every half metre: holes, two surfaces at different heights one over the other, steps
// between neighbouring points, and what stands of the drawn edge line
void Resort::roadCheck(const Transport& T) {
  struct Place { std::string what; dvec2 at; };
  std::vector<Place> places;
  for (const auto& j : T.joints) places.push_back({"road " + std::to_string(j.side) + " into " + std::to_string(j.host) + (j.butt ? " (end to end)" : ""), j.at});
  for (const auto& g : T.gates) places.push_back({"road " + std::to_string(g.road) + " into " + T.lots[size_t(g.lot)].name, g.at});
  constexpr double E = 0.5, OUT = 26;
  std::unordered_map<int64_t, std::vector<float>> at;
  auto key = [](int64_t i, int64_t j) { return (i << 32) ^ (j & 0xffffffff); };
  std::vector<uint8_t> raw;
  for (const Chunk& c : chunks_) {
    if (!c.mat.roadSnow) continue;
    bool near = false;
    for (const Place& p : places) near |= p.at.x > c.bmin.x - OUT && p.at.x < c.bmax.x + OUT && p.at.y > c.bmin.z - OUT && p.at.y < c.bmax.z + OUT;
    if (!near) continue;
    raw.resize(c.raw);
    if (ZSTD_isError(ZSTD_decompress(raw.data(), raw.size(), c.packed.data(), c.packed.size()))) continue;
    const Vert* v = reinterpret_cast<const Vert*>(raw.data());
    const uint8_t* ib = raw.data() + c.verts * 28;
    auto idx = [&](size_t k) { if (c.i16) { uint16_t q; std::memcpy(&q, ib + k * 2, 2); return uint32_t(q); } uint32_t q; std::memcpy(&q, ib + k * 4, 4); return q; };
    for (size_t t = 0; t < c.tris; t++) {
      dvec3 q[3]; bool seen = false;
      for (int k = 0; k < 3; k++) { const Vert& w = v[idx(t * 3 + size_t(k))]; q[k] = c.origin + dvec3(w.p[0], w.p[1], w.p[2]); seen |= c.mat.roadSnow == 1 || c.mat.alpha != Material::Alpha::Blend || w.c[1] > 128; }
      if (!seen) continue;
      const dvec3 lo = glm::min(q[0], glm::min(q[1], q[2])), hi = glm::max(q[0], glm::max(q[1], q[2]));
      bool in = false;
      for (const Place& p : places) in |= p.at.x > lo.x - OUT && p.at.x < hi.x + OUT && p.at.y > lo.z - OUT && p.at.y < hi.z + OUT;
      if (!in) continue;
      const double det = (q[1].x - q[0].x) * (q[2].z - q[0].z) - (q[2].x - q[0].x) * (q[1].z - q[0].z);
      if (std::fabs(det) < 1e-9) continue;
      for (int64_t i = int64_t(std::ceil(lo.x / E)); i <= int64_t(std::floor(hi.x / E)); i++) for (int64_t j = int64_t(std::ceil(lo.z / E)); j <= int64_t(std::floor(hi.z / E)); j++) {
        const double x = double(i) * E - q[0].x, z = double(j) * E - q[0].z, a = (x * (q[2].z - q[0].z) - z * (q[2].x - q[0].x)) / det, b = (z * (q[1].x - q[0].x) - x * (q[1].z - q[0].z)) / det;
        if (a < -1e-6 || b < -1e-6 || a + b > 1 + 1e-6) continue;
        auto& l = at[key(i, j)];
        const float y = float(q[0].y + (q[1].y - q[0].y) * a + (q[2].y - q[0].y) * b);
        if (l.size() < 12 && std::none_of(l.begin(), l.end(), [&](float o) { return std::fabs(o - y) < 0.0005f; })) l.push_back(y);
      }
    }
  }
  size_t holes = 0, over = 0, steps = 0, points = 0, cut = 0, line = 0;
  for (const Place& p : places) {
    size_t h = 0, o = 0, st = 0, n = 0, le = 0, lc = 0; double wo = 0, ws = 0;
    auto top = [&](int64_t i, int64_t j) { const auto it = at.find(key(i, j)); return it == at.end() ? std::nan("") : double(*std::max_element(it->second.begin(), it->second.end())); };
    for (int64_t i = int64_t((p.at.x - 20) / E); i <= int64_t((p.at.x + 20) / E); i++) for (int64_t j = int64_t((p.at.y - 20) / E); j <= int64_t((p.at.y + 20) / E); j++) {
      const double x = double(i) * E, z = double(j) * E;
      if (std::hypot(x - p.at.x, z - p.at.y) > 20) continue;
      const double e = T.inside(x, z);
      if (e < 0.1) continue;
      n++;
      const auto it = at.find(key(i, j));
      if (std::fabs(e - 0.381) < 0.25) { le++; lc += it == at.end(); }
      if (it == at.end()) { h++; continue; }
      const double hi = *std::max_element(it->second.begin(), it->second.end()), lo = *std::min_element(it->second.begin(), it->second.end());
      if (hi - lo > 0.02) { o++; wo = std::max(wo, hi - lo); }
      // (a step: more than the slope on both sides of it)
      for (int k = 0; k < 2; k++) {
        const int64_t di = k ? 0 : 1, dj = k ? 1 : 0;
        // (on the asphalt itself: beside it the snow rises)
        if (T.inside(x - double(di) * E, z - double(dj) * E) < 0.1 || T.inside(x + double(di) * E, z + double(dj) * E) < 0.1 || T.inside(x + double(2 * di) * E, z + double(2 * dj) * E) < 0.1) continue;
        const double a = top(i - di, j - dj), b = top(i, j), c = top(i + di, j + dj), d = top(i + 2 * di, j + 2 * dj);
        if (std::isnan(a + b + c + d)) continue;
        const double jump = std::fabs((c - b) - ((b - a) + (d - c)) * 0.5);
        if (jump > 0.02) { st++; ws = std::max(ws, jump); }
      }
    }
    SL_INFO("[roadcheck] %-52s (%7.1f, %7.1f): %5zu points, %4zu without a surface, %4zu with two surfaces more than 2 cm apart (up to %.2f m), %4zu steps over 2 cm (up to %.2f m), %3zu of %3zu points of the edge line in the air", p.what.c_str(), p.at.x, p.at.y, n, h, o, wo, st, ws, lc, le);
    holes += h; over += o; steps += st; points += n; cut += lc; line += le;
  }
  SL_INFO("[roadcheck] all %zu places: %zu points, %zu without a surface, %zu with two surfaces more than 2 cm apart, %zu steps over 2 cm, %zu of %zu points of the edge line in the air", places.size(), points, holes, over, steps, cut, line);
}
} // namespace sl
