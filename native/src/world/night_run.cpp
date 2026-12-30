#include "world/night_run.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
constexpr double MAST_GAP = 46, MAST_H = 10.5, POST_GAP = 2.6, NET_H = 1.95;

gfx::Texture texture(gfx::Device& dev, Canvas2D& g, gfx::Wrap wrap) {
  const auto& px = g.pixels();
  const int W = g.width(), H = g.height();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d;
  d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = wrap; d.anisotropy = 8;
  return dev.createTexture(d, f.data());
}
void quad(Geo& g, const vec3& a, const vec3& b, const vec3& c, const vec3& d, const vec2& u0, const vec2& u1) {   // (a b along the bottom, c d along the top)
  const uint32_t o = uint32_t(g.pos.size());
  const vec3 n = glm::normalize(glm::cross(b - a, d - a));
  g.pos.insert(g.pos.end(), {a, b, c, d}); g.nor.insert(g.nor.end(), 4, n); g.col.insert(g.col.end(), 4, vec3(1));
  g.uv.insert(g.uv.end(), {vec2(u0.x, u0.y), vec2(u1.x, u0.y), vec2(u1.x, u1.y), vec2(u0.x, u1.y)});
  g.idx.insert(g.idx.end(), {o, o + 1, o + 2, o, o + 2, o + 3});
}
Material plain(const char* name, float rough, float metal) { Material m; m.name = name; m.baseColor = vec4(1); m.vertexColor = true; m.roughness = rough; m.metallic = metal; m.shading = 7; return m; }

// a floodlight mast: a tapered galvanised tube on a concrete foot, a crossarm on two struts, four lamp housings with
// cooling ribs tilted down over the run (+z), a ladder, a switch box
std::shared_ptr<Model> mastModel(gfx::Device& dev) {
  MeshKit K(3);
  const vec3 galv = hexColor("#a4abb0"), dark = hexColor("#23262a"), conc = hexColor("#a9a69f"), glass(1), snow = hexColor("#f1f5fa");
  auto tube = [&](vec3 a, vec3 b, float r0, float r1, const vec3& c) {
    Geo g = cylinderGeo(r1, r0, glm::length(b - a), 14);
    const vec3 d = glm::normalize(b - a), up(0, 1, 0);
    const mat4 R = std::fabs(d.y) > 0.999f ? mat4(1) : glm::rotate(mat4(1), std::acos(d.y), glm::normalize(glm::cross(up, d)));
    g.transform(glm::translate(mat4(1), (a + b) * 0.5f) * R);
    g.col.assign(g.pos.size(), c);
    return g;
  };
  Geo metal;
  metal.append(tube(vec3(0, -1, 0), vec3(0, float(MAST_H), 0), 0.15f, 0.085f, galv));
  metal.append(tube(vec3(0, 0.02f, 0), vec3(0, 0.10f, 0), 0.26f, 0.26f, galv));
  Geo foot = tube(vec3(0, -1.2f, 0), vec3(0, 0.03f, 0), 0.46f, 0.42f, conc);
  K.bar(0, vec3(-1.35f, float(MAST_H) - 0.12f, 0.1f), vec3(1.35f, float(MAST_H) - 0.12f, 0.1f), 0.09f, galv);
  for (float s : {-1.f, 1.f}) K.bar(0, vec3(0, float(MAST_H) - 0.75f, 0.06f), vec3(s * 0.85f, float(MAST_H) - 0.16f, 0.1f), 0.05f, galv);
  for (int k = 0; k < 18; k++) { const float y = 2.6f + 0.42f * float(k); K.bar(0, vec3(-0.17f, y, -0.1f), vec3(0.17f, y, -0.1f), 0.022f, galv); }
  K.box(0, -0.16f, 0.16f, 1.1f, 1.62f, 0.12f, 0.30f, hexColor("#6f7a80"), &snow);
  Geo lit;
  for (float x : {-1.1f, -0.38f, 0.38f, 1.1f}) {
    MeshKit H(2);
    H.box(0, -0.25f, 0.25f, -0.17f, 0.17f, -0.10f, 0.09f, dark);
    for (int k = 0; k < 6; k++) H.box(0, -0.23f, 0.23f, -0.15f + 0.055f * float(k), -0.13f + 0.055f * float(k), -0.17f, -0.10f, dark);
    H.box(0, -0.27f, 0.27f, 0.17f, 0.195f, -0.12f, 0.17f, dark, &snow);
    for (float s : {-1.f, 1.f}) H.bar(0, vec3(s * 0.27f, 0, 0), vec3(s * 0.27f, 0.30f, -0.02f), 0.028f, galv);
    H.box(1, -0.22f, 0.22f, -0.14f, 0.14f, 0.088f, 0.096f, glass);
    const mat4 M = glm::translate(mat4(1), vec3(x, float(MAST_H) - 0.42f, 0.12f)) * glm::rotate(glm::rotate(mat4(1), x * 0.22f, vec3(0, 1, 0)), 0.72f, vec3(1, 0, 0));
    Geo a = H.merge(0, false), b = H.merge(1, false);
    a.transform(M); b.transform(M);
    metal.append(a); lit.append(b);
  }
  metal.append(K.merge(0, false));
  Material L = plain("lamp", 0.2f, 0);
  L.emissive = vec3(1.0f, 0.90f, 0.72f) * 26.f; L.emissiveNight = vec2(0, 1);
  return buildModel(dev, {{std::move(metal), plain("galv", 0.45f, 0.5f)}, {std::move(foot), plain("foot", 0.9f, 0)}, {std::move(lit), L}}, "flood_mast");
}
} // namespace

bool NightRuns::by(const dvec3& p, double r) const {
  for (const Lamp& l : lamps_) if (std::hypot(l.pos.x - p.x, l.pos.z - p.z) < r) return true;
  return false;
}

void NightRuns::build(gfx::Device& dev, AssetManager& assets, World& world, const Scenery& scenery, const FontSet& fonts, const std::vector<Run>& runs, double gunScale, double gunLift) {
  const auto mast = mastModel(dev);
  // the net: a fine diamond mesh, seen through (far away its mip levels leave an orange veil), its hem and edge cords
  Material net; net.name = "net";
  {
    Canvas2D g(128, 128, &fonts);
    g.clearRect(0, 0, 128, 128);
    g.strokeStyle("#ff5a26"); g.lineWidth(5);
    for (int k = -128; k <= 128; k += 32) {
      g.beginPath(); g.moveTo(float(k), 0); g.lineTo(float(k + 128), 128); g.stroke();
      g.beginPath(); g.moveTo(float(k + 128), 0); g.lineTo(float(k), 128); g.stroke();
    }
    net.baseTex = texture(dev, g, gfx::Wrap::Repeat);
    net.baseColor = vec4(1); net.metallic = 0; net.roughness = 0.8f; net.doubleSided = true; net.alpha = Material::Alpha::Blend; net.shading = 7;
  }
  const auto gun = assets.model("snow_cannon");
  size_t nNet = 0;
  for (const Run& run : runs) {
    // the run's middle every metre
    std::vector<dvec2> P;
    for (size_t i = 1; i < run.pts.size(); i++) {
      const dvec2 a = run.pts[i - 1], b = run.pts[i];
      const int n = std::max(1, int(std::ceil(glm::length(b - a))));
      for (int k = 0; k < n; k++) P.push_back(a + (b - a) * (double(k) / n));
    }
    if (P.size() < 120) continue;
    if (run.from > 0 && double(P.size()) > run.from) P.erase(P.begin(), P.begin() + long(double(P.size()) - run.from));
    const int N = int(P.size());
    std::vector<double> hw(static_cast<size_t>(N));
    std::vector<dvec2> dir(static_cast<size_t>(N));
    for (int i = 0; i < N; i++) {
      const CorridorHit h = world.corridorAt(P[size_t(i)].x, P[size_t(i)].y);
      hw[size_t(i)] = h.any && h.w > 4 ? std::min(h.w, 60.0) : 14;
      const dvec2 t = P[size_t(std::min(N - 1, i + 5))] - P[size_t(std::max(0, i - 5))];
      dir[size_t(i)] = t / std::max(1e-6, glm::length(t));
    }
    // (free ground: no other run, no tree trunk, nothing standing there)
    int why[3] = {0, 0, 0};
    auto clear = [&](const dvec2& q, double r) {
      const CorridorHit h = world.corridorAt(q.x, q.y);
      if (h.any && h.d < h.w - 0.6) { why[0]++; return false; }
      if (scenery.treeAt(q.x, q.y, r, false)) { why[1]++; return false; }
      if (const auto* near = scenery.collidersNear(q.x, q.y))
        for (int c : *near) { const Collider& k = scenery.colliders()[size_t(c)]; if (std::hypot(k.x - q.x, k.z - q.y) < (k.r >= 0 ? k.r : std::max(k.hw, k.hd)) + r) { why[2]++; return false; } }
      return true;
    };
    auto at = [&](int i, int side, double off) { const dvec2 d = dir[size_t(i)]; return P[size_t(i)] + dvec2(d.y, -d.x) * (double(side) * (hw[size_t(i)] + off)); };
    auto raise = [&](const dvec2& q, const dvec2& to, float power = 1) {   // (a mast at q, its lamps on the point `to` away from it)
      const double y = world.height(q.x, q.y), yaw = std::atan2(to.x, to.y);
      Piece p; p.m = mast; p.at = dvec3(q.x, y, q.y); p.rot = glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)); p.rad = 11.5f; p.far = 1500; p.shadow = 120;
      pieces_.push_back(p);
      const dvec2 n = to / glm::length(to), aim = q + to * 1.05;
      Lamp l; l.pos = dvec3(q.x + n.x * 0.7, y + MAST_H - 0.5, q.y + n.y * 0.7);
      l.dir = glm::normalize(vec3(dvec3(aim.x, world.height(aim.x, aim.y), aim.y) - l.pos));
      l.power = power; lamps_.push_back(l);
      Collider c; c.x = q.x; c.z = q.y; c.r = 0.3; c.top = y + MAST_H; cols_.push_back(c);
    };
    // ---- the masts, left and right in turn
    int side = 1;
    for (int i = 14; i < N - 12; i += int(MAST_GAP), side = -side) {
      dvec2 q(0); bool ok = false;
      for (double off = 1.6; off < 48 && !ok; off += off < 6 ? 1.4 : 3)   // (its place at the edge, or a few metres along; where runs meet, beyond them all)
        for (int k = 0; k < 14 && !ok; k++) {
          const int j = std::clamp(i + (k % 7) * 3 - 9, 0, N - 1), sd = k < 7 ? side : -side;
          q = at(j, sd, off); ok = clear(q, 0.5);
          if (ok) side = sd;
        }
      if (!ok) continue;
      raise(q, P[size_t(std::min(N - 1, i + 6))] - q);
    }
    SL_INFO("floodlit run %s: %d m, half width %.0f..%.0f m, places refused: %d on a run, %d a tree, %d something standing there", run.name.c_str(), N,
            *std::min_element(hw.begin(), hw.end()), *std::max_element(hw.begin(), hw.end()), why[0], why[1], why[2]);
    // ---- the nets: along the edges the ground falls away from, and down both sides of the finish
    const int FIN = run.finish ? N - 46 : -1;
    for (int sd : {-1, 1}) {
      std::vector<char> want(static_cast<size_t>(N), 0);
      for (int i = 0; i < N; i++) {
        const dvec2 a = at(i, sd, 0), b = at(i, sd, 11);
        want[size_t(i)] = world.baseHeight(a.x, a.y) - world.baseHeight(b.x, b.y) > 1.7 || (FIN > 0 && i > FIN - 46 && i < FIN + 12);
      }
      std::vector<dvec3> row;
      auto flush = [&]() {
        for (size_t s0 = 0; row.size() >= 6 && s0 + 1 < row.size(); s0 += 12) {
          const size_t s1 = std::min(row.size() - 1, s0 + 12);
          const dvec3 o = row[s0];
          Geo mesh, hard;
          float u = 0;
          for (size_t k = s0; k <= s1; k++) {
            const vec3 p(row[k] - o);
            // (a slim pole, leaning a little, each its own way)
            const float lx = 0.05f * std::sin(float(k) * 2.7f), lz = 0.05f * std::cos(float(k) * 1.9f);
            MeshKit K(1);
            K.bar(0, p + vec3(0, -0.5f, 0), p + vec3(lx, float(NET_H) + 0.16f, lz), 0.034f, hexColor("#c9cdd0"), true);
            hard.append(K.merge(0, false));
            if (k == s1) break;
            const vec3 q(row[k + 1] - o);
            const float L = glm::length(vec2(q.x - p.x, q.z - p.z));
            const int C = 5;
            auto top = [&](float t) { return p + (q - p) * t + vec3(0, float(NET_H) - 0.34f * t * (1 - t) * 2, 0); };
            auto low = [&](float t) { return p + (q - p) * t + vec3(0, 0.04f + 0.10f * t * (1 - t), 0) + vec3(-(q.z - p.z), 0, q.x - p.x) * (0.05f * t * (1 - t)); };
            for (int c = 0; c < C; c++) {
              const float t0 = float(c) / C, t1 = float(c + 1) / C;
              quad(mesh, low(t0), low(t1), top(t1), top(t0), vec2((u + L * t0) * 2.2f, 0), vec2((u + L * t1) * 2.2f, float(NET_H) * 2.2f));
              MeshKit E(1);
              E.bar(0, top(t0), top(t1), 0.045f, hexColor("#f0431a"));
              E.bar(0, low(t0), low(t1), 0.022f, hexColor("#f0431a"));
              hard.append(E.merge(0, false));
            }
            u += L;
            Collider col;
            col.x = (row[k].x + row[k + 1].x) / 2; col.z = (row[k].z + row[k + 1].z) / 2; col.hw = L / 2; col.hd = 0.12;
            col.rot = std::atan2(row[k + 1].z - row[k].z, row[k + 1].x - row[k].x); col.top = std::max(row[k].y, row[k + 1].y) + NET_H; col.soft = true;
            cols_.push_back(col);
          }
          Piece pc; pc.at = o; pc.rad = 34; pc.far = 420; pc.shadow = 70;
          pc.m = buildModel(dev, {{std::move(hard), plain("poles", 0.6f, 0)}, {std::move(mesh), net}}, "piste_net");
          pieces_.push_back(std::move(pc)); nNet += s1 - s0;
        }
        row.clear();
      };
      double last = -1e9;
      for (int i = 0; i < N; i++) {
        if (i - last < POST_GAP) continue;
        int near = 0;
        for (int k = -6; k <= 6; k++) near += want[size_t(std::clamp(i + k, 0, N - 1))];
        const dvec2 q = at(i, sd, 0.9);
        if (near < 7 || !clear(q, 0.35)) { flush(); continue; }
        const dvec3 v(q.x, world.height(q.x, q.y), q.y);
        if (!row.empty() && glm::length(v - row.back()) < POST_GAP * 0.7) continue;   // (the inside of a bend)
        if (!row.empty() && glm::length(v - row.back()) > 6) flush();
        row.push_back(v); last = i;
      }
      flush();
    }
    // ---- the snow guns, pointing up the run into the light
    if (gun)
      for (int i = 60, k = 0; i < N - 40; i += 118, k++) {
        const int sd = k % 2 ? 1 : -1;
        dvec2 q(0); bool ok = false;
        for (int t = 0; t < 10 && !ok; t++) { q = at(std::min(N - 1, i + t * 4), t % 2 ? -sd : sd, 3.4); ok = clear(q, 1.3); }
        if (!ok) continue;
        const dvec2 to = P[size_t(std::min(N - 1, i + 26))] - q, n = to / glm::length(to);
        const double y = world.height(q.x, q.y);
        Piece p; p.m = gun; p.at = dvec3(q.x, y + gunLift, q.y); p.rad = 3; p.far = 400; p.shadow = 60;
        p.rot = glm::scale(glm::rotate(mat4(1), float(std::atan2(n.x, n.y)), vec3(0, 1, 0)), vec3(float(gunScale)));
        pieces_.push_back(p);
        guns_.push_back({dvec3(q.x + n.x * 0.6 * gunScale, y + gunLift + 1.9 * gunScale, q.y + n.y * 0.6 * gunScale), glm::normalize(dvec3(n.x, 0.38, n.y))});
        Collider c; c.x = q.x; c.z = q.y; c.r = 0.9; c.top = y + 2.4; cols_.push_back(c);
      }
    // ---- the finish: a banner between two trusses, red pads at their feet
    if (FIN > 20) {
      const dvec2 c = P[size_t(FIN)], d = dir[size_t(FIN)], x(d.y, -d.x);
      const double half = std::min(hw[size_t(FIN)] - 2.5, 9.0), y = world.height(c.x, c.y);
      MeshKit K(3);
      const vec3 galv = hexColor("#b3b9bd"), red = hexColor("#c5161d");
      const float H = 5.0f, B = float(half);
      for (float s : {-1.f, 1.f}) {
        const dvec2 w = c + x * (half * s);
        const float g = float(world.height(w.x, w.y) - y), r = 0.17f;
        for (float a : {-r, r}) for (float b : {-r, r}) K.bar(0, vec3(s * B + a, g - 0.6f, b), vec3(s * B + a, H + 0.1f, b), 0.045f, galv, true);
        for (int k = 0; k < 10; k++) { const float y0 = g + 0.1f + (H - g) / 10 * float(k), y1 = g + 0.1f + (H - g) / 10 * float(k + 1), f = k % 2 ? 1.f : -1.f;
          for (float b : {-r, r}) { K.bar(0, vec3(s * B - f * r, y0, b), vec3(s * B + f * r, y1, b), 0.024f, galv); K.bar(0, vec3(s * B + b, y0, -f * r), vec3(s * B + b, y1, f * r), 0.024f, galv); } }
        Geo pad = cylinderGeo(0.46f, 0.50f, 1.5f, 20);
        pad.translate(s * B, g + 0.68f, 0); pad.col.assign(pad.pos.size(), red);
        Material pm = plain("pad", 0.55f, 0);
        Piece q; q.m = buildModel(dev, {{std::move(pad), pm}}, "finish_pad"); q.at = dvec3(c.x, y, c.y); q.rot = glm::rotate(mat4(1), float(std::atan2(-d.x, -d.y)), vec3(0, 1, 0)); q.rad = 14; q.far = 500;
        pieces_.push_back(q);
        Collider k; k.x = w.x; k.z = w.y; k.r = 0.5; k.top = y + g + 1.6; cols_.push_back(k);
      }
      // (two masts light the last slope and the gate, two more the run-out behind it, whatever runs meet there)
      for (double s : {-1.0, 1.0}) {
        const dvec2 q0 = c + x * ((half + 5.5) * s) - d * 9.0, q1 = c + x * ((half + 7.5) * s) + d * 24.0;
        raise(q0, c - d * 17.0 - q0, 0.34f);   // (four close together: each at a third)
        raise(q1, c + d * 13.0 - q1, 0.34f);
      }
      for (float yy : {H - 1.12f, H}) K.bar(0, vec3(-B, yy, 0), vec3(B, yy, 0), 0.07f, galv, true);
      // (black ends with the resort's name, chequers, FINISH in red on white in the middle)
      Canvas2D g(2048, 160, &fonts);
      g.fillStyle("#0e1116"); g.fillRect(0, 0, 2048, 160);
      for (int s = 0; s < 2; s++) for (int a = 0; a < 16; a++) for (int b = 0; b < 5; b++) { g.fillStyle((a + b) % 2 ? "#101318" : "#f4f5f6"); g.fillRect(float((s ? 1254 : 474) + a * 20), float(30 + b * 20), 20, 20); }
      g.fillStyle("#f4f5f6"); g.fillRect(800, 16, 448, 128);
      g.textAlign("center"); g.textBaseline("alphabetic");
      g.fillStyle("#c5161d"); g.font("700 118px Barlow"); g.fillText("FINISH", 1024, 122);
      g.fillStyle("#f4f5f6"); g.font("700 62px Barlow"); g.fillText("SKI LEGACY", 236, 102); g.fillText("SKI LEGACY", 1812, 102);
      Material bm; bm.name = "banner"; bm.baseTex = texture(dev, g, gfx::Wrap::Clamp); bm.metallic = 0; bm.roughness = 0.7f; bm.shading = 7;
      Geo ban;
      const float b0 = H - 1.10f, b1 = H - 0.02f, W = B - 0.25f;
      quad(ban, vec3(-W, b0, 0.05f), vec3(W, b0, 0.05f), vec3(W, b1, 0.05f), vec3(-W, b1, 0.05f), vec2(0, 0), vec2(1, 1));
      quad(ban, vec3(W, b0, -0.05f), vec3(-W, b0, -0.05f), vec3(-W, b1, -0.05f), vec3(W, b1, -0.05f), vec2(0, 0), vec2(1, 1));
      Piece q; q.m = buildModel(dev, {{K.merge(0, false), plain("truss", 0.4f, 0.5f)}, {std::move(ban), bm}}, "finish_gate");
      q.at = dvec3(c.x, y, c.y); q.rot = glm::rotate(mat4(1), float(std::atan2(-d.x, -d.y)), vec3(0, 1, 0)); q.rad = 14; q.far = 900; q.shadow = 90;   // (+z: up the run, toward the skiers)
      pieces_.push_back(q);
    }
  }
  SL_INFO("floodlit runs: %zu masts, %zu net fields, %zu snow guns", lamps_.size(), nNet, guns_.size());
}

void NightRuns::submit(Renderer& r, const dvec3& cam, float night) {
  for (const Piece& p : pieces_) {
    const double d = glm::length(p.at - cam);
    if (d > p.far) continue;
    const dvec3 e(p.rad);
    const bool vis = r.visible(p.at - e, p.at + e), cast = d < p.shadow && r.castsShadow(p.at - e, p.at + e);
    if (vis || cast) r.submitModel(*p.m, p.at, p.rot, nullptr, cast, d < 60 + p.rad ? 0 : 1, vis);
  }
  if (night < 0.25f) return;
  std::vector<std::pair<double, const Lamp*>> near;
  for (const Lamp& l : lamps_) { const double d = glm::length(l.pos - cam); if (d < 420) near.push_back({d, &l}); }
  std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  if (near.size() > 9) near.resize(9);
  for (const auto& n : near) {
    PointLight l;
    // (a real floodlight's optics spread its light evenly down the run: an even pool, as from a lamp standing higher)
    const vec3 D = n.second->dir;
    const double flat = std::max(1e-3, std::hypot(double(D.x), double(D.z))), reach = std::clamp(MAST_H * flat / std::max(0.05, -double(D.y)), 8.0, 60.0);   // (to the run's middle)
    const vec3 to(float(D.x / flat), 0, float(D.z / flat));
    l.pos = n.second->pos + dvec3(to) * (reach * 0.45) + dvec3(0, 15, 0);
    l.dir = glm::normalize(to * 0.35f + vec3(0, -1, 0));
    l.color = vec3(1.0f, 0.92f, 0.80f) * (2600.f * n.second->power * std::min(1.f, night * 1.4f) * float(1 - smoothstep(330.0, 420.0, n.first)));
    l.range = 120; l.cosOuter = 0.30f; l.cosInner = 0.86f;
    r.addLight(l);
  }
}

} // namespace sl
