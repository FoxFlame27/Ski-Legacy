#include "world/house_windows.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include "gfx/gfx.h"
#include "core/math.h"

namespace sl {

const WindowPlan* windowPlan(const std::string& model) {
  using W = WindowPlan;
  static const std::unordered_map<std::string, WindowPlan> P = {
    {"village/apartment_lodge", {W::House, 9.4}}, {"village/apartment_modern", {W::House, 11}}, {"village/bakery", {W::House, 6.85, false, "village/bakery_lit", -4.91}},
    {"village/bus_terminal", {W::Hall, 11.6, false, "village/bus_terminal_lit", -5.97, 0.48, 3.6, 0, {{-3.0, -5.45, 2.9, 3.0, -2.05, 3.6}}}}, {"village/cafe", {W::House, 7.4, false, "village/cafe_lit", -6.08}}, {"village/chalet_classic", {W::House, 1}},
    {"village/chalet_modern", {W::House, 6.85}}, {"village/chalet_small", {W::House, 1}}, {"village/chalet_stone", {W::House, 1}},
    {"village/clinic", {W::Office, 1}}, {"village/fire_station", {W::Office, 1}}, {"village/garages", {W::House, 7}},
    {"village/hotel_lodge", {W::House, 18}}, {"village/hotel_tyrol", {W::House, 1}}, {"village/hotel_valais", {W::House, 9}},
    {"village/lift_hall", {W::Hall, 12.1, false, "village/lift_hall_lit", -5.25, 0.5, 99, 0, {{-6.75, -4.74, -7.60, -6.45, -0.57, 7.75}, {6.45, -4.74, -7.60, 6.75, -0.57, 7.75}}}}, {"village/restaurant_stube", {W::House, 8.4, false, "village/restaurant_stube_lit", -6.77, 0.8}},
    {"village/shop_pastel", {W::House, 9.5, false, "village/shop_pastel_lit", -5.26, 0.47}}, {"village/shop_timber", {W::House, 1, true, "village/shop_timber_lit", -0.15, 0.45, 3.0, 0.5, {{-7.2, 0.1, -6.2, 7.2, 3.7, 5.95}, {-7.2, 0.1, 5.90, -1.3, 3.7, 6.168}, {1.3, 0.1, 5.90, 7.2, 3.7, 6.168}, {-5.92, 0.55, 6.15, -2.44, 2.83, 6.1915}, {2.44, 0.55, 6.15, 5.92, 2.83, 6.1915}}}}, {"village/shop_townhouse", {W::House, 7.8, false, "village/shop_townhouse_lit", -7.41}},
    {"village/skischool", {W::House, 1}}, {"village/town_hall", {W::House, 9.5}}};
  const auto it = P.find(model);
  return it == P.end() ? nullptr : &it->second;
}

bool windowGlass(const std::string& m) { return m.rfind("glass", 0) == 0 || m.rfind("kit_glass", 0) == 0 || m.rfind("kit_show_", 0) == 0; }

namespace {
struct Pane {
  dvec3 axis{0};                  // its face's direction (one of the two)
  std::vector<uint32_t> tris;     // of its two faces
  double a0 = 1e30, a1 = -1e30, y0 = 1e30, y1 = -1e30, at = 0;   // m: along the wall, up, and how far out the plane lies
  int win = -1;
};
}

/// what of these triangles lies in the box goes; those across its sides are cut there
static void cutBox(std::vector<float>& vb, size_t st, std::vector<uint32_t>& idx, dvec3 lo, dvec3 hi) {
  std::vector<uint32_t> out;
  out.reserve(idx.size());
  std::vector<std::vector<float>> poly, in, off;
  auto emit = [&](const std::vector<std::vector<float>>& p) {
    if (p.size() < 3) return;
    const uint32_t base = uint32_t(vb.size() / st);
    for (const auto& v : p) vb.insert(vb.end(), v.begin(), v.end());
    for (uint32_t k = 1; k + 1 < p.size(); k++) for (uint32_t v : {base, base + k, base + k + 1}) out.push_back(v);
  };
  for (size_t t = 0; t + 2 < idx.size(); t += 3) {
    dvec3 a(1e30), b(-1e30);
    for (size_t c = 0; c < 3; c++) { const float* p = &vb[idx[t + c] * st]; a = glm::min(a, dvec3(p[0], p[1], p[2])); b = glm::max(b, dvec3(p[0], p[1], p[2])); }
    if (a.x >= hi.x || b.x <= lo.x || a.y >= hi.y || b.y <= lo.y || a.z >= hi.z || b.z <= lo.z) { for (size_t c = 0; c < 3; c++) out.push_back(idx[t + c]); continue; }
    poly.clear();
    for (size_t c = 0; c < 3; c++) { const size_t v = idx[t + c] * st; poly.emplace_back(vb.begin() + std::ptrdiff_t(v), vb.begin() + std::ptrdiff_t(v + st)); }
    for (int side = 0; side < 6 && poly.size() > 2; side++) {   // (what lies beyond this side stays, the rest goes on to the next)
      const size_t ax = size_t(side % 3);
      const double at = side < 3 ? lo[int(ax)] : hi[int(ax)], sg = side < 3 ? 1 : -1;
      in.clear(); off.clear();
      for (size_t k = 0; k < poly.size(); k++) {
        const auto &p = poly[k], &q = poly[(k + 1) % poly.size()];
        const double d0 = (double(p[ax]) - at) * sg, d1 = (double(q[ax]) - at) * sg;
        (d0 >= 0 ? in : off).push_back(p);
        if ((d0 >= 0) != (d1 >= 0)) {
          std::vector<float> m(st);
          const float f = float(d0 / (d0 - d1));
          for (size_t z = 0; z < st; z++) m[z] = p[z] + (q[z] - p[z]) * f;
          in.push_back(m); off.push_back(std::move(m));
        }
      }
      emit(off);
      poly.swap(in);
    }
  }
  idx.swap(out);
}

bool windowPart(const WindowPlan& plan, const std::string& material, std::vector<float>& vb, int stride, std::vector<uint32_t>& idx) {
  if (material == "kit_curtain") return false;   // (the shader hangs its own, behind the glass)
  if (!windowGlass(material)) {
    for (const std::array<double, 6>& c : plan.cut) cutBox(vb, size_t(stride), idx, dvec3(c[0], c[1], c[2]) / plan.scale, dvec3(c[3], c[4], c[5]) / plan.scale);
    return true;
  }
  const size_t st = size_t(stride), n = vb.size() / st, T = idx.size() / 3;
  const double K = plan.scale;
  auto pos = [&](uint32_t v) { return dvec3(vb[v * st], vb[v * st + 1], vb[v * st + 2]) * K; };
  // the separate panes: what hangs together by its corners (3 mm)
  std::vector<uint32_t> par(n);
  for (uint32_t v = 0; v < n; v++) par[v] = v;
  auto find = [&](uint32_t v) { while (par[v] != v) v = par[v] = par[par[v]]; return v; };
  std::unordered_map<uint64_t, uint32_t> weld;
  for (uint32_t v = 0; v < n; v++) {
    const dvec3 p = pos(v) / 0.003;
    const uint64_t k = (uint64_t(std::llround(p.x)) & 0x1fffff) | (uint64_t(std::llround(p.y)) & 0x1fffff) << 21 | (uint64_t(std::llround(p.z)) & 0x1fffff) << 42;
    const auto it = weld.emplace(k, v);
    if (!it.second) par[find(v)] = find(it.first->second);
  }
  for (size_t t = 0; t < T; t++) for (int k = 1; k < 3; k++) par[find(idx[t * 3 + size_t(k)])] = find(idx[t * 3]);
  std::unordered_map<uint32_t, size_t> of;
  std::vector<Pane> panes;
  std::vector<double> best;
  std::vector<dvec3> face(T);
  for (size_t t = 0; t < T; t++) {
    const dvec3 a = pos(idx[t * 3]), c = glm::cross(pos(idx[t * 3 + 1]) - a, pos(idx[t * 3 + 2]) - a);
    const double area = glm::length(c);
    const uint32_t r = find(idx[t * 3]);
    const auto it = of.emplace(r, panes.size());
    if (it.second) { panes.emplace_back(); best.push_back(-1); }
    const size_t p = it.first->second;
    panes[p].tris.push_back(uint32_t(t));
    face[t] = area > 1e-12 ? c / area : dvec3(0);
    if (area > best[p]) { best[p] = area; panes[p].axis = face[t]; }
  }
  const dvec3 up(0, 1, 0);
  for (Pane& p : panes) {   // the two big faces of the sheet; its thin edges, deep in the frame, go
    p.tris.erase(std::remove_if(p.tris.begin(), p.tris.end(), [&](uint32_t t) { return std::fabs(glm::dot(face[t], p.axis)) < 0.9; }), p.tris.end());
    dvec3 along = glm::cross(up, p.axis);
    const double l = glm::length(along);
    along = l > 1e-3 ? along / l : dvec3(1, 0, 0);
    int m = 0;
    for (uint32_t t : p.tris) for (int k = 0; k < 3; k++) {
      const dvec3 q = pos(idx[t * 3 + uint32_t(k)]);
      const double a = glm::dot(q, along);
      p.a0 = std::min(p.a0, a); p.a1 = std::max(p.a1, a); p.y0 = std::min(p.y0, q.y); p.y1 = std::max(p.y1, q.y);
      p.at += glm::dot(q, p.axis); m++;
    }
    p.at /= std::max(1, m);
  }
  // the panes of one window: in one plane, a frame's width apart
  std::vector<int> root(panes.size());
  for (size_t i = 0; i < root.size(); i++) root[i] = int(i);
  auto top = [&](int i) { while (root[size_t(i)] != i) i = root[size_t(i)] = root[size_t(root[size_t(i)])]; return i; };
  for (size_t i = 0; i < panes.size(); i++) for (size_t j = i + 1; j < panes.size(); j++) {
    const Pane &a = panes[i], &b = panes[j];
    const double c = glm::dot(a.axis, b.axis);
    if (std::fabs(c) < 0.985 || std::fabs(a.at - (c > 0 ? b.at : -b.at)) > 0.10) continue;
    const double b0 = c > 0 ? b.a0 : -b.a1, b1 = c > 0 ? b.a1 : -b.a0;
    const double ox = std::min(a.a1, b1) - std::max(a.a0, b0), oy = std::min(a.y1, b.y1) - std::max(a.y0, b.y0);
    const double w = std::min(a.a1 - a.a0, b1 - b0), h = std::min(a.y1 - a.y0, b.y1 - b.y0);
    if ((ox > -0.24 && oy > 0.6 * h) || (oy > -0.20 && ox > 0.6 * w)) root[size_t(top(int(j)))] = top(int(i));
  }
  struct Win { double a0 = 1e30, a1 = -1e30, y0 = 1e30, y1 = -1e30; dvec3 axis{0}; int panes = 0; };
  std::vector<Win> wins(panes.size());
  for (int pass = 0; pass < 2; pass++) {
    std::fill(wins.begin(), wins.end(), Win());
    for (size_t i = 0; i < panes.size(); i++) {
      Pane& p = panes[i];
      if (pass == 0) p.win = top(int(i));
      Win& w = wins[size_t(p.win)];
      if (!w.panes++) w.axis = p.axis;
      const bool same = glm::dot(w.axis, p.axis) > 0;
      w.a0 = std::min(w.a0, same ? p.a0 : -p.a1); w.a1 = std::max(w.a1, same ? p.a1 : -p.a0); w.y0 = std::min(w.y0, p.y0); w.y1 = std::max(w.y1, p.y1);
    }
    if (pass == 0) for (size_t i = 0; i < panes.size(); i++) {   // (a whole front that ran together: each pane by itself)
      const Win& w = wins[size_t(top(int(i)))];
      if (w.a1 - w.a0 > 6.2 || w.y1 - w.y0 > 6.2) panes[i].win = int(i);
    }
  }
  std::vector<float> out;
  std::vector<uint32_t> ix;
  out.reserve(vb.size()); ix.reserve(idx.size());
  const bool show = material.rfind("kit_show_", 0) == 0;
  for (const Pane& p : panes) {
    if (p.tris.empty()) continue;
    const Win& w = wins[size_t(p.win)];
    const bool same = glm::dot(w.axis, p.axis) > 0;
    double W = w.a1 - w.a0, H = w.y1 - w.y0;
    WindowPlan::Kind kind = plan.kind;
    if (std::fabs(p.axis.y) > 0.5) kind = WindowPlan::Plain;
    else if (plan.room && p.y1 - plan.foot <= plan.top && p.y1 - p.y0 >= plan.low) kind = WindowPlan::Room;
    else if (show || (plan.displays && W * H > 2.6 && w.y0 < 1.6)) kind = WindowPlan::Display;
    else if (kind == WindowPlan::Hall && (p.y1 - p.y0) * (p.a1 - p.a0) < 0.9) kind = WindowPlan::Office;
    else if (kind == WindowPlan::House && W * H > 9 && H > 2.4) kind = WindowPlan::Hall;
    const bool hall = kind == WindowPlan::Hall;
    if (hall) H = p.y1 - p.y0;
    const uint32_t code = uint32_t(int64_t(std::llround((same ? w.a0 : -w.a1) * 7.3)) * 73856093 ^ int64_t(std::llround(w.y0 * 7.1)) * 19349663 ^ int64_t(std::llround(p.at * 5.9)) * 83492791);
    const double num = double((code ^ code >> 13) % 250u), A = num * 8 + int(kind);
    const double B = std::floor(std::clamp(hall ? p.y0 : W, 0.0, 12.7) * 10 + 0.5) * 64 + std::floor(std::clamp(H, 0.1, 6.3) * 10 + 0.5);
    std::unordered_map<uint64_t, uint32_t> have;
    for (uint32_t t : p.tris) {
      const double sg = glm::dot(face[t], p.axis) > 0 ? 1 : -1;
      const dvec3 nn = p.axis * sg;
      dvec3 along = glm::cross(up, nn);
      const double l = glm::length(along);
      along = l > 1e-3 ? along / l : dvec3(1, 0, 0);
      const double from = hall ? (sg > 0 ? p.a0 : -p.a1) : (sg > 0) == same ? w.a0 : -w.a1, len = hall ? p.a1 - p.a0 : W;
      for (int k = 0; k < 3; k++) {
        const uint32_t v = idx[t * 3 + uint32_t(k)];
        const auto it = have.emplace(uint64_t(v) << 1 | uint64_t(sg > 0), uint32_t(out.size() / st));
        if (it.second) {
          const size_t o = out.size();
          out.insert(out.end(), vb.begin() + long(v * st), vb.begin() + long((v + 1) * st));
          const dvec3 q = pos(v);
          for (int c = 0; c < 3; c++) out[o + 3 + size_t(c)] = float(nn[c]);
          out[o + 6] = float(A + std::clamp((glm::dot(q, along) - from) / std::max(len, 1e-3), 0.002, 0.998));
          out[o + 7] = float(B + std::clamp((q.y - (hall ? p.y0 : w.y0)) / std::max(H, 1e-3), 0.002, 0.998));
        }
        ix.push_back(it.first->second);
      }
    }
  }
  vb.swap(out);
  idx.swap(ix);
  return !idx.empty();
}

} // namespace sl
