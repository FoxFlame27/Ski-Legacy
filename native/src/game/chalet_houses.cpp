#include "game/chalet_houses.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "engine/ui.h"
#include "game/play_data.h"
#include "game/ui_widgets.h"
#include "gfx/gfx.h"
#include "platform/platform.h"
#include "world/house_windows.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>

namespace sl {
namespace {
// Each house in its own measures, metres from the plot's middle: u to the right of somebody looking at its front, w out of the front.
// (`z0`: how far the model is moved along w; `base`: the model's height that stands on the ground)
struct Kind {
  const char *model, *sheet;
  float scale, base, z0;
  float half, back, front;         // its walls
  float doorU, stepHalf, stepW, stepY;
  float plateU, plateY, plateW;    // the number beside the door
  float roof;                      // the ridge
};
const Kind KINDS[] = {
    {"chalet_classic", nullptr, 0.90f, 0.05f, -1.45f, 5.08f, -7.43f, 4.40f, 0, 1.38f, 6.00f, 0.26f, -1.90f, 1.62f, 4.415f, 8.90f},
    {"chalet_small", nullptr, 1.00f, 0.02f, -1.35f, 4.40f, -7.24f, 4.42f, 0, 0.90f, 5.90f, 0.28f, -1.44f, 1.56f, 4.415f, 7.58f},
    {"chalet_modern", nullptr, 6.85f, -3.65f, -0.29f, 5.15f, -5.24f, 4.50f, -3.60f, 5.20f, 5.84f, 0.30f, -2.62f, 1.80f, 4.565f, 7.10f},
    {"chalet_stone", nullptr, 0.90f, 0.05f, -1.45f, 5.08f, -7.43f, 4.40f, 0, 1.38f, 6.00f, 0.26f, -1.90f, 1.62f, 4.415f, 8.90f},
    {"chalet_small", "small_blue", 1.00f, 0.02f, -1.35f, 4.40f, -7.24f, 4.42f, 0, 0.90f, 5.90f, 0.28f, -1.44f, 1.56f, 4.415f, 7.58f},
    {"chalet_classic", "classic_red", 0.90f, 0.05f, -1.45f, 5.08f, -7.43f, 4.40f, 0, 1.38f, 6.00f, 0.26f, -1.90f, 1.62f, 4.415f, 8.90f},
    {"chalet_small", "small_ochre", 1.00f, 0.02f, -1.35f, 4.40f, -7.24f, 4.42f, 0, 0.90f, 5.90f, 0.28f, -1.44f, 1.56f, 4.415f, 7.58f},
    {"chalet_classic", "classic_grey", 0.90f, 0.05f, -1.45f, 5.08f, -7.43f, 4.40f, 0, 1.38f, 6.00f, 0.26f, -1.90f, 1.62f, 4.415f, 8.90f},
};
// which one stands on the plot with this number (the rows up the hill: 1 4 | 2 3 | 8 6 5 | 7 | 9 11 12 | 10 13 | 18 16 14 | 17 15)
constexpr int PLOT[19] = {0, 0, 6, 5, 2, 4, 7, 1, 5, 2, 3, 6, 0, 4, 1, 7, 2, 1, 5};
const Kind& kindOf(const ChaletHouse& h) { return KINDS[PLOT[h.num >= 1 && h.num <= 18 ? h.num : 0]]; }
int lookOf(const ChaletHouse& h) { return PLOT[h.num >= 1 && h.num <= 18 ? h.num : 0]; }
// (the house's own +x looks out of its front)
dvec3 place(const ChaletHouse& h, double u, double y, double w) {
  const double c = std::cos(h.yaw), s = std::sin(h.yaw);
  return {h.x + w * c - u * s, h.y + y, h.z - w * s - u * c};
}
mat4 facing(const ChaletHouse& h) { return glm::rotate(mat4(1), float(h.yaw + PI / 2), vec3(0, 1, 0)); }

void quad(Geo& g, const std::array<vec3, 4>& p, const std::array<vec2, 4>& t) {
  const uint32_t o = uint32_t(g.pos.size());
  const vec3 n = glm::normalize(glm::cross(p[1] - p[0], p[2] - p[0]));
  for (size_t i = 0; i < 4; i++) { g.pos.push_back(p[i]); g.nor.push_back(n); g.uv.push_back(t[i]); g.col.push_back(vec3(1)); }
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) g.idx.push_back(o + i);
}
void add(Geo& g, Geo q, const vec3& col) { q.col.assign(q.pos.size(), col); if (q.uv.size() != q.pos.size()) q.uv.assign(q.pos.size(), vec2(0)); g.append(q); }
gfx::Texture sheetOf(gfx::Device& dev, const Canvas2D& g) {
  const int W = g.width(), H = g.height();
  const auto& px = g.pixels();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d; d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = gfx::Wrap::Clamp; d.anisotropy = 8;
  return dev.createTexture(d, f.data());
}
Material plain(float rough, float metal) { Material m; m.baseColor = vec4(1); m.vertexColor = true; m.roughness = rough; m.metallic = metal; m.shading = 7; return m; }
void centred(Canvas2D& g, const std::string& s, float x, float y, int size, float wide, const char* weight) {
  do { g.font(std::string(weight) + " " + std::to_string(size) + "px Barlow"); size -= 4; } while (g.measureText(s) > wide && size > 24);
  g.textAlign("center"); g.textBaseline("middle"); g.fillText(s, x, y);
}
} // namespace

void ChaletHouses::fit(PlayData& d) {
  auto& C = d.chaletVillage.colliders;
  const size_t n = d.chalets.size();
  if (!d.chaletVillage.ok || C.size() < 2 * n) return;
  // (the village's list begins with each house's walls and its steps)
  for (size_t i = 0; i < n; i++) {
    const ChaletHouse& h = d.chalets[i];
    SiteCollider &a = C[2 * i], &b = C[2 * i + 1];
    if (std::hypot(a.x - h.x, a.z - h.z) > 0.5 || b.r >= 0) { SL_WARN("chalets: %s's boxes are not where they were; left as they are", h.name.c_str()); return; }
  }
  for (size_t i = 0; i < n; i++) {
    ChaletHouse& h = d.chalets[i];
    const Kind& k = kindOf(h);
    SiteCollider &a = C[2 * i], &b = C[2 * i + 1];
    const dvec3 m = place(h, 0, 0, (k.back + k.front) / 2), s = place(h, k.model == std::string("chalet_modern") ? 0 : k.doorU, 0, (k.front + k.stepW) / 2);
    a.x = m.x; a.z = m.z; a.hw = (k.front - k.back) / 2; a.hd = k.half;
    b.x = s.x; b.z = s.z; b.hw = (k.stepW - k.front) / 2; b.hd = k.stepHalf; b.top = h.y + k.stepY;
    const dvec3 o = place(h, k.doorU, 0, k.stepW + 0.35);
    h.doorX = o.x; h.doorZ = o.z;
    // the garden gate: 1.3 m between its two posts, a letter box beside it. Straight up the path one fitted through, a hand's
    // breadth to the side one stuck on a post; now a shoulder goes past them
    const double nx = std::cos(h.yaw), nz = -std::sin(h.yaw);
    for (size_t q = 2 * n; q < C.size(); q++) {
      SiteCollider& c = C[q];
      const double dx = c.x - h.x, dz = c.z - h.z, w = dx * nx + dz * nz, u = dz * nx - dx * nz;
      if (std::fabs(w - 7.9) > 0.6 || std::fabs(u) > 14) continue;
      if (c.r >= 0) { if (std::fabs(u) < 2) c.r = std::min(c.r, 0.08); continue; }
      if (c.hd > 0.1 || c.hw < 2 || std::fabs(std::sin(c.rot)) > 0.1) continue;
      const double by = 0.24, side = u > 0 ? 1 : -1;   // (shorter at the gate's end)
      c.hw -= by / 2; c.x += -nz * side * by / 2; c.z += nx * side * by / 2;
    }
  }
}

dvec3 ChaletHouses::out(const ChaletHouse& h) {
  const Kind& k = kindOf(h);
  const dvec3 o = place(h, k.doorU, 0, k.stepW + 0.75);
  return {o.x, o.z, std::atan2(std::cos(h.yaw), -std::sin(h.yaw))};
}

void ChaletHouses::load(AssetManager& assets, platform::Platform& plat, gfx::Device& dev, const PlayData& d, const FontSet* fonts, const std::string& root, const std::function<double(double, double)>& ground) {
  d_ = &d;
  looks_.clear();
  const double t0 = plat.timeSeconds();
  for (const Kind& k : KINDS) {
    Look L;
    L.fit = glm::translate(mat4(1), vec3(0, -k.base, k.z0)) * glm::scale(mat4(1), vec3(k.scale));
    const std::string file = std::string("village/") + k.model;
    ModelLoadOptions o;   // (as world/resort loads the village's houses: every window its own room, the shape kept)
    o.maxTextureSize = 1024; o.colorTextureSize = 2048; o.lodErrs = STRAYS; o.keepShape = true; o.lodSloppy = false;
    if (const WindowPlan* w = windowPlan(file)) o.part = [w](const std::string& mat, std::vector<float>& vb, int stride, std::vector<uint32_t>& ix) { return windowPart(*w, mat, vb, stride, ix); };
    if (const auto own = assets.model(file, o)) {
      L.model = std::make_shared<Model>(*own);
      L.model->sameShape();
      gfx::Texture t;
      if (k.sheet) {
        std::vector<uint8_t> file, px;
        gfx::TextureDesc td;
        if (plat.readFile(root + "/textures/chalets/" + k.sheet + ".webp", file) && decodeImageRGBA(file, td.width, td.height, px)) {
          td.format = gfx::TexFormat::SRGBA8; td.pack = true; td.anisotropy = float(dev.info().maxAnisotropy);
          t = dev.createTexture(td, px.data());
        } else SL_WARN("chalets: textures/chalets/%s.webp missing", k.sheet);
      }
      for (auto* mats : {&L.model->materials, &L.model->lodMaterials}) for (Material& q : *mats) {
        q.glow = 3;
        if (t && q.name == "baked") q.baseTex = t;
        if (windowGlass(q.name) && q.shading != 18) { const std::string nm = q.name; q = Material{}; q.name = nm; q.shading = 18; q.baseColor = vec4(1); q.roughness = 0.05f; q.metallic = 0; q.doubleSided = true; }   // (as in the village: world/resort.cpp)
      }
    } else SL_WARN("chalets: village/%s missing", k.model);
    looks_.push_back(std::move(L));
  }
  house_.clear(); house_.resize(d.chalets.size());
  for (size_t i = 0; i < d.chalets.size(); i++) {
    const ChaletHouse& h = d.chalets[i];
    const Look& L = looks_[size_t(lookOf(h))];
    if (!L.model) continue;
    const dvec3 p(h.x, h.y, h.z);
    house_[i].init(dev, *L.model, 1);
    house_[i].upload(dev, {MatrixInstanceBatch::pack(glm::translate(glm::dmat4(1), p) * glm::dmat4(facing(h) * L.fit), p)});
  }
  // their numbers, white on blue enamel, and the stone they stand on where the slope falls away behind them
  at_ = d.chaletVillage.at;
  constexpr int CELL = 128, COLS = 6, ROWS = 3;
  Canvas2D g(CELL * COLS, CELL * ROWS, fonts);
  Geo face, stone;
  const vec3 grey = hexColor("#77736c"), cap = hexColor("#8d8981");
  for (const ChaletHouse& h : d.chalets) {
    if (h.num < 1 || h.num > COLS * ROWS) continue;
    const Kind& k = kindOf(h);
    const int cx = (h.num - 1) % COLS, cy = (h.num - 1) / COLS;
    const float X = float(cx * CELL), Y = float(cy * CELL);
    g.fillStyle("#f2f4f5"); g.fillRect(X, Y, CELL, CELL);
    g.fillStyle("#123f86"); g.beginPath(); g.roundRect(X + 7, Y + 7, CELL - 14, CELL - 14, 12); g.fill();
    g.fillStyle("#f7f9fa"); centred(g, std::to_string(h.num), X + CELL / 2.f, Y + CELL / 2.f + 5, 92, CELL - 34, "700");
    const mat4 M = glm::translate(mat4(1), vec3(dvec3(h.x, h.y, h.z) - at_)) * facing(h);
    const float q = 0.17f, u0 = (X + 1) / g.width(), u1 = (X + CELL - 1) / g.width(), v0 = 1 - (Y + CELL - 1) / g.height(), v1 = 1 - (Y + 1) / g.height();
    Geo p;
    const float x0 = k.plateU - q, x1 = k.plateU + q, y0 = k.plateY - q, y1 = k.plateY + q, z = k.plateW + 0.022f;
    quad(p, {vec3(x0, y0, z), vec3(x1, y0, z), vec3(x1, y1, z), vec3(x0, y1, z)}, {vec2(u0, v0), vec2(u1, v0), vec2(u1, v1), vec2(u0, v1)});
    Geo b; add(b, boxGeo(2 * q, 2 * q, 0.03f).translate(k.plateU, k.plateY, k.plateW + 0.004f), hexColor("#0c2b5c"));
    p.transform(M); b.transform(M);
    face.append(p); stone.append(b);
    double low = 1e9, high = -1e9;
    for (double u = -k.half; u <= k.half + 0.01; u += k.half / 4) for (double w = k.back; w <= k.stepW; w += 0.9) {
      const dvec3 at = place(h, u, 0, w); const double y = ground(at.x, at.z); low = std::min(low, y); high = std::max(high, y);
    }
    if (std::getenv("SKI_LEGACY_CHALETLOG")) SL_INFO("[chalets] %s: %s %s, the ground under it %+.2f .. %+.2f m", h.name.c_str(), k.model, k.sheet ? k.sheet : "", low - h.y, high - h.y);
    if (low < h.y - 0.10) {
      const float y = float(low - h.y) - 0.25f, deep = k.front - k.back - 0.12f;
      Geo f; add(f, boxGeo(2 * k.half - 0.10f, 0.10f - y, deep).translate(0, (0.10f + y) / 2, (k.front + k.back) / 2), grey);
      add(f, boxGeo(2 * k.half + 0.02f, 0.10f, deep + 0.12f).translate(0, 0.08f, (k.front + k.back) / 2), cap);
      f.transform(M); stone.append(f);
    }
  }
  Material enamel = plain(0.28f, 0); enamel.baseTex = sheetOf(dev, g);
  plates_ = buildModel(dev, {{face, enamel}}, "chalet numbers", false);
  footing_ = buildModel(dev, {{stone, plain(0.9f, 0)}}, "chalet footings");
  SL_INFO("chalets: %zu houses in %zu looks (%.2f s)", d.chalets.size(), looks_.size(), plat.timeSeconds() - t0);
}

void ChaletHouses::draw(Renderer& r, const dvec3& cam, int skip) {
  if (!d_ || looks_.empty()) return;
  for (size_t i = 0; i < d_->chalets.size(); i++) {
    const ChaletHouse& h = d_->chalets[i];
    const dvec3 p(h.x, h.y, h.z);
    const double d = glm::length(p - cam);
    if (d > 1800 || int(i) == skip || i >= house_.size() || !house_[i].model()) continue;
    if (r.visible(p - dvec3(10, 3, 10), p + dvec3(10, 11, 10))) r.submitInstances(house_[i], p, d < 45 ? 0 : d < 110 ? 1 : d < 260 ? 2 : 3, d < 300);
    else if (d < 120 && r.castsShadow(p - dvec3(10, 3, 10), p + dvec3(10, 11, 10))) r.submitInstances(house_[i], p, 2, true, nullptr, false);
  }
  const double da = glm::length(at_ - cam);
  if (footing_ && da < 1200) r.submitModel(*footing_, at_, mat4(1), nullptr, false);
  if (plates_ && da < 420) r.submitModel(*plates_, at_, mat4(1), nullptr, false);
}

void ChaletHouses::label(Ui& ui, const Camera& cam, const dvec3& you) const {
  using namespace uiw;
  if (!d_) return;
  const float W = float(ui.width()), H = float(ui.height());
  Camera c = cam;
  c.aspect = W / std::max(1.f, H);
  const mat4 VP = c.proj() * c.view();
  const dvec3 at = glm::length(cam.pos - you) > 60 ? cam.pos : you;   // (a camera that isn't with you: from there)
  // a white house on the sign's first block, whose it is, and for yours how far; one that would cover another moves up
  std::vector<vec4> taken;   // (x0, y0, x1, y1)
  auto sign = [&](const ChaletHouse& h, const std::string& who, bool own) {
    const double d = std::hypot(h.doorX - at.x, h.doorZ - at.z), far = own ? 420 : 170;
    if (d > far) return;
    const Kind& k = kindOf(h);
    const vec4 cl = VP * vec4(vec3(place(h, 0, k.roof + 1.1, (k.front + k.back) / 2) - cam.pos), 1);
    if (cl.w <= 0.1f) return;
    const float sx = (cl.x / cl.w * 0.5f + 0.5f) * W, sy = (1 - (cl.y / cl.w * 0.5f + 0.5f)) * H;
    const float s = liveU(ui) * float(std::clamp(1.10 - d / 900, 0.78, 1.0)) * (own ? 1.f : 0.74f), hh = 36 * s, fs = 24 * s, tip = 10 * s;
    const std::string m = own && d > 14 ? std::to_string(int(std::round(d / 5) * 5)) + " m" : std::string();
    const float wi = 46 * s, wa = ui.textWidth(who, fs, UiFont::CondBold) + 28 * s, wb = m.empty() ? 0.f : ui.textWidth(m, fs, UiFont::CondBold) + 26 * s, w = wi + wa + wb;
    if (sx < -w || sx > W + w || sy < hh || sy > H + hh) return;
    const float al = float(std::clamp((far - d) / 40, 0.0, 1.0)), x = sx - w / 2, y0 = std::round(sy - hh - tip), lean = LEAN * hh + 6 * s;
    float y = y0;
    for (size_t k = 0, moved = 0; k < taken.size() && moved < 8; k++) {
      const vec4& t = taken[k];
      if (x - lean < t.z && x + w + lean > t.x && y < t.w && y + hh + tip > t.y) { y = std::floor(t.y - hh - tip - 3 * s); k = size_t(-1); moved++; }
    }
    taken.push_back(vec4(x - lean, y, x + w + lean, y + hh + tip));
    const auto A = [&](vec4 q) { q.w *= al; return q; };
    const vec4 lead = own ? live::red : live::blue;
    if (y < y0 - 1) ui.rect(sx - 1 * s, y + hh, 2 * s, y0 - y + tip, A(live::ink));   // (up there: a thin line down to its house)
    ui.polyAA({vec2(sx - 9 * s, y + hh - 1), vec2(sx + 9 * s, y + hh - 1), vec2(sx, y + hh + tip)}, A(own ? live::white : live::ink));
    std::vector<Seg> segs = {{wi, A(lead)}, {wa, A(own ? live::white : live::ink)}};
    if (wb > 0) segs.push_back({wb, A(live::ink)});
    strap(ui, x, y, hh, segs, true, true);
    const float q = hh / 21, ix = x + (wi + LEAN * hh) / 2 - 1 * s, iy = y + hh * 0.5f + 0.6f * q;   // (the house is drawn 15 by 13 of these)
    const vec4 wh = A(live::white);
    ui.polyAA({vec2(ix, iy - 7.0f * q), vec2(ix + 7.6f * q, iy - 0.5f * q), vec2(ix - 7.6f * q, iy - 0.5f * q)}, wh);
    ui.rect(ix + 3.1f * q, iy - 6.4f * q, 1.9f * q, 4.0f * q, wh);
    ui.rect(ix - 5.1f * q, iy - 0.6f * q, 10.2f * q, 6.6f * q, wh);
    ui.rect(ix - 1.5f * q, iy + 1.7f * q, 3.0f * q, 4.3f * q, A(lead));
    ui.textLH(x + wi + 15 * s, y, hh, fs, UiFont::CondBold, A(own ? live::ink : live::white), who);
    if (wb > 0) ui.textLH(x + wi + wa + 13 * s, y, hh, fs, UiFont::CondBold, wh, m);
  };
  if (mine_ >= 0 && size_t(mine_) < d_->chalets.size()) sign(d_->chalets[size_t(mine_)], "YOUR CHALET", true);
  std::vector<std::pair<double, size_t>> theirs;   // (the nearest first: it keeps its place)
  for (size_t i = 0; i < names_.size() && i < d_->chalets.size(); i++)
    if (int(i) != mine_ && !names_[i].empty()) theirs.push_back({std::hypot(d_->chalets[i].doorX - at.x, d_->chalets[i].doorZ - at.z), i});
  std::sort(theirs.begin(), theirs.end());
  for (const auto& [far, i] : theirs) sign(d_->chalets[i], names_[i], false);
}

} // namespace sl
