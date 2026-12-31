#include "game/window_view.h"
#include "engine/beside.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include <algorithm>
#include <cmath>

namespace sl {

// the picture is drawn this much wider than the screen: turning your head between two pictures stays inside it
static constexpr float WIDE = 1.12f;
// how far beyond the glass the world mostly lies (the street, the houses opposite): between two pictures it shifts
// against the frame by a step of yours as something that far away does, not as something painted on the pane
static constexpr float OUT_FAR = 16.f;

static Camera wide(const Camera& c) {
  Camera o = c;
  o.fovY = glm::degrees(2.f * std::atan(std::tan(glm::radians(c.fovY) * 0.5f) * WIDE));
  return o;
}

void WindowView::clear() {
  if (c_.dev) for (auto* m : {&mesh_, &flip_, &soft_}) if (*m) for (auto& mesh : (*m)->meshes) for (Primitive& p : mesh.primitives) { c_.dev->destroy(p.input); c_.dev->destroy(p.vbo); c_.dev->destroy(p.ibo); }
  mesh_.reset(); flip_.reset(); soft_.reset();
  if (c_.dev && skyTex_ && skyTex_.id != village_.id) c_.dev->destroy(skyTex_);   // (the village's picture stays for the next room)
  skyTex_ = {};
  panes_.clear();
  where_ = nullptr;
  outdoors_ = has_ = false;
  rect_ = vec4(0); tick_ = shown_ = 0; near_ = 1;
}

// (4096 x 1824: read and unpacked it took 64 ms at every door, and 30 MB of the graphics memory)
static gfx::Texture pictureFile(gfx::Device& dev, const AssetManager& assets, const char* name) {
  const std::string p = assets.modelPath("x");
  std::vector<uint8_t> file, px;
  int w = 0, h = 0;
  const size_t q = p.rfind("models");
  if (q == std::string::npos || !assets.readBytes(p.substr(0, q) + name, file) || !decodeImageRGBA(file, w, h, px) || w < 2 || h < 2) return {};
  gfx::TextureDesc td;
  td.width = w; td.height = h; td.format = gfx::TexFormat::SRGBA8; td.wrap = gfx::Wrap::Repeat; td.pack = true;
  return dev.createTexture(td, px.data());
}
static gfx::Texture villagePicture(gfx::Device& dev, const AssetManager& assets) { return pictureFile(dev, assets, "textures/window_village.webp"); }
gfx::Texture streetMirror(gfx::Device& dev, const AssetManager& assets) { return pictureFile(dev, assets, "textures/street_mirror.webp"); }

void WindowView::prepare(Beside& b) {
  beside_ = &b;
  if (!misty || !c_.assets || village_) return;
  auto got = std::make_shared<gfx::Texture>();
  b.add("the village behind the windows", [got, assets = c_.assets](gfx::DeferDevice& d) { *got = villagePicture(d, *assets); }, [this, got] { village_ = *got; });
}

void WindowView::begin(std::vector<Pane> panes, Where where, const vec3& tint) {
  clear();
  panes_ = std::move(panes); where_ = std::move(where); tint_ = tint; rate = 3;
  if (!walked()) { clear(); return; }
  place_ = where_(dvec3(0, 1.6, 0));
  focus_ = dvec3(place_.frame * glm::dvec4(0, 1.6, 0, 1));
  out_ = Camera{};
  out_.pos = focus_;
  build();
  if (misty) SL_INFO("window view: %zu panes, misty", panes_.size());
  else SL_INFO("window view: %zu panes, live, the room stands at %.1f %.1f %.1f", panes_.size(), focus_.x, focus_.y, focus_.z);
}

// every pane as a quad of one mesh: the material (shading 9) shows the portal target by the pixel's place on the screen
// (misty: metallic 1, the frosted pane; its vertex colour carries the pane's size in metres for the frost round the edges)
void WindowView::build() {
  if (!c_.dev) return;
  Geo all, back;
  auto quad = [](Geo& g, const mat4& m, float w, float h, float v0, float v1) {
    const vec3 n = glm::normalize(vec3(m * vec4(0, 0, 1, 0)));
    const uint32_t b = uint32_t(g.pos.size());
    for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
      g.pos.push_back(vec3(m * vec4((float(i) - 0.5f) * w, (float(j) - 0.5f) * h, 0, 1)));
      g.nor.push_back(n); g.col.push_back(vec3(w, h, 0)); g.uv.push_back(vec2(float(i), j ? v1 : v0));
    }
    g.idx.insert(g.idx.end(), {b, b + 1, b + 3, b, b + 3, b + 2});
  };
  for (const Pane& p : panes_) {
    const float d = misty ? 0.f : p.deep;
    const mat4 B = p.m * glm::translate(mat4(1), vec3(0, 0, -d));
    quad(all, B, p.w, p.h, 0, 1);
    quad(back, B, p.w, p.h, 0, 1);
    if (d <= 0) continue;
    for (float s : {-1.f, 1.f}) {
      quad(all, p.m * glm::translate(mat4(1), vec3(0, s * p.h * 0.5f, -d * 0.5f)) * glm::rotate(mat4(1), s * float(PI) / 2, vec3(1, 0, 0)), p.w, d, s > 0 ? 1.f : 0.f, s > 0 ? 1.f : 0.f);
      quad(all, p.m * glm::translate(mat4(1), vec3(s * p.w * 0.5f, 0, -d * 0.5f)) * glm::rotate(mat4(1), -s * float(PI) / 2, vec3(0, 1, 0)), d, p.h, 0, 1);
    }
  }
  if (all.idx.empty()) return;
  Material m;
  m.baseColor = vec4(0, 0, 0, 1); m.roughness = 1; m.metallic = misty ? 1.f : 0.f; m.doubleSided = true;
  m.shading = 9; m.emissive = tint_;
  if (misty && c_.assets) {   // (the village outside, out of focus behind the mist)
    if (!village_ && beside_) beside_->finish("the village behind the windows");
    if (!village_) village_ = villagePicture(*c_.dev, *c_.assets);
    if (village_) { skyTex_ = village_; m.emissiveTex = skyTex_; }
  }
  m.baseColor.w = misty && skyTex_ ? 1.f : 0.f;
  mesh_ = buildModel(*c_.dev, {{all, m}}, "window_view");
  if (misty) { flip_ = buildModel(*c_.dev, {{back, m}}, "window_view_mirror"); return; }
  // (the plain sky: the bright snow at the foot of the pane, the haze over it, the blue above)
  constexpr int N = 64;
  std::vector<uint8_t> px(size_t(N) * 4 * 4);
  for (int y = 0; y < N; y++) {
    const float v = (float(y) + 0.5f) / N;
    vec3 c = glm::mix(vec3(0.80f, 0.85f, 0.93f), vec3(0.95f, 0.97f, 1.0f), glm::smoothstep(0.05f, 0.32f, v));
    c = glm::mix(c, vec3(0.66f, 0.79f, 0.96f), glm::smoothstep(0.34f, 1.0f, v));
    for (int x = 0; x < 4; x++) { uint8_t* q = &px[size_t(y * 4 + x) * 4]; for (int k = 0; k < 3; k++) q[k] = uint8_t(std::lround(c[k] * 255.f)); q[3] = 255; }
  }
  gfx::TextureDesc td;
  td.width = 4; td.height = N; td.format = gfx::TexFormat::SRGBA8; td.wrap = gfx::Wrap::Clamp;
  skyTex_ = c_.dev->createTexture(td, px.data());
  Material sky;
  sky.baseColor = vec4(0, 0, 0, 1); sky.roughness = 1; sky.metallic = 0; sky.doubleSided = true; sky.shading = 7;
  sky.emissive = tint_; sky.emissiveTex = skyTex_;
  soft_ = buildModel(*c_.dev, {{all, sky}}, "window_view_sky");
  flip_ = buildModel(*c_.dev, {{back, sky}}, "window_view_mirror");
}

void WindowView::carry(const Camera& cam, const dvec3& origin) {
  if (!live()) return;
  const dvec3 eye = cam.pos - origin;
  place_ = where_(eye);
  const glm::dmat4& F = place_.frame;
  out_ = wide(cam);
  out_.pos = dvec3(F * glm::dvec4(eye, 1));
  out_.basis = mat3(glm::dmat3(F) * glm::dmat3(cam.basis));
  near_ = 1e6f;
  for (const Pane& p : panes_) {
    const vec3 q = vec3(eye) - vec3(p.m[3]), u = vec3(p.m[0]), v = vec3(p.m[1]);
    const vec3 on = u * std::clamp(glm::dot(q, u), -p.w * 0.5f, p.w * 0.5f) + v * std::clamp(glm::dot(q, v), -p.h * 0.5f, p.h * 0.5f);
    near_ = std::min(near_, glm::length(q - on));
  }
  // (nothing of the world is nearer than the glass: the view starts just before it, with it the depth buffer's
  // precision goes to the houses and ridges, which flickered through one another from 0.1 m)
  out_.nearZ = std::clamp(near_ * 0.4f, place_.nearZ, 2.5f); out_.farZ = 30000;
  focus_ = dvec3(F * glm::dvec4(0, 1.6, 0, 1));
}

bool WindowView::inView(const Camera& cam, const dvec3& origin, vec4* rect) const {
  if (!live()) return false;
  const mat4 vp = cam.proj() * cam.view();
  const vec3 o = vec3(origin - cam.pos);
  bool any = false;
  vec4 r(1, 1, -1, -1);
  for (const Pane& p : panes_) {
    int out[6] = {0, 0, 0, 0, 0, 0};
    vec4 q[4];
    for (int k = 0; k < 4; k++) {
      q[k] = vp * vec4(o + vec3(p.m * vec4((float(k & 1) - 0.5f) * p.w, (float(k >> 1) - 0.5f) * p.h, 0, 1)), 1);
      out[0] += q[k].x < -q[k].w; out[1] += q[k].x > q[k].w; out[2] += q[k].y < -q[k].w; out[3] += q[k].y > q[k].w; out[4] += q[k].z < -q[k].w; out[5] += q[k].z > q[k].w;
    }
    if (std::any_of(out, out + 6, [](int n) { return n == 4; })) continue;
    any = true;
    // (its part of the screen: a corner behind the eye, the whole screen)
    for (const vec4& c : q) {
      if (c.w < 0.05f) { r = vec4(-1, -1, 1, 1); break; }
      const vec2 s = vec2(c) / c.w;
      r = vec4(std::min(r.x, s.x), std::min(r.y, s.y), std::max(r.z, s.x), std::max(r.w, s.y));
    }
  }
  if (rect) *rect = vec4(std::max(r.x, -1.f), std::max(r.y, -1.f), std::min(r.z, 1.f), std::min(r.w, 1.f));
  return any;
}

// does the last picture hold every direction in this part of the screen?
bool WindowView::covers(const Camera& cam, const vec4& s) const {
  const float ty = std::tan(glm::radians(cam.fovY) * 0.5f), tx = ty * cam.aspect;
  constexpr float IN = 0.012f;
  for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
    const vec2 n(glm::mix(s.x, s.z, float(i) * 0.5f), glm::mix(s.y, s.w, float(j) * 0.5f));
    const vec4 q = vp_ * vec4(cam.basis * vec3(n.x * tx, n.y * ty, -1) * 1000.f, 1);
    if (q.w <= 0) return false;
    const vec2 at = vec2(q) / q.w;
    if (at.x < rect_.x + IN || at.y < rect_.y + IN || at.x > rect_.z - IN || at.y > rect_.w - IN) return false;
  }
  return true;
}

bool WindowView::wanted(const Renderer& r, const Camera& cam, const dvec3& origin, vec4& rect) {
  if (!live()) return false;
  if (!r.portalTexture()) has_ = false;   // (let go of while no glass was drawn, or a new size of the window)
  vec4 s;
  if (!inView(cam, origin, &s)) { shown_ = 0; return false; }
  tick_++;
  // (some of the glass on the screen a few frames ago? the answer is four frames old: not believed before the glass has
  // been in view that long, or the first frames after turning round show the picture of the way you looked before)
  const bool hidden = ++shown_ > 8 && r.windowsSeen() == 0;
  const bool held = has_ && covers(cam, s);
  // (every other frame; every third / fourth while the world's pass costs more: liveportal.js draws its view every
  // third frame and switches it off when slow; here it only slows down, less while you walk)
  int every = std::clamp(rate + int(cost_ / 5.0), rate, rate + 3);
  if (glm::length(cam.pos - eye_) > 0.15) every = std::min(every, rate);
  if (held ? hidden || tick_ < every : hidden && tick_ < 8) return false;
  tick_ = 0;
  constexpr float M = 0.06f;
  rect = vec4(std::max(-1.f, s.x / WIDE - M), std::max(-1.f, s.y / WIDE - M), std::min(1.f, s.z / WIDE + M), std::min(1.f, s.w / WIDE + M));
  rect_ = rect;
  return true;
}

void WindowView::drawnFor(const Camera& roomCam) { const Camera c = wide(roomCam); vp_ = c.proj() * c.view(); eye_ = roomCam.pos; }

void WindowView::bindView(Renderer& r, const Camera& roomCam) const { r.setPortalView(vp_, vec3(roomCam.pos - eye_) * (near_ / (near_ + OUT_FAR))); }

void WindowView::beginOutdoors(Renderer& r) {
  outdoors_ = true;
  if (place_.boxH.x > 0) {
    const glm::dmat4& F = place_.frame;
    r.setClipBox(dvec3(F * glm::dvec4(place_.boxC, 1)), place_.boxH, std::atan2(F[2][0], F[2][2]));
  }
}

void WindowView::endOutdoors(Renderer& r) {
  r.endPortal();
  outdoors_ = false;
  has_ = bool(r.portalTexture());
}

// the misty pane's light (display-referred, before the room's exposure): bright cool grey by day, warmer and dimmer
// at dusk and dawn, a dark blue-grey at night
static vec3 mistyLight(double hour, float night) {
  const double h = std::fmod(std::fmod(hour, 24.0) + 24.0, 24.0);
  const float dusk = float(std::max(std::exp(-std::pow((h - 17.6) / 1.1, 2.0)), std::exp(-std::pow((h - 7.2) / 0.9, 2.0))));
  const float n = std::clamp(night, 0.f, 1.f);
  vec3 c = glm::mix(vec3(0.46f, 0.50f, 0.56f), vec3(0.62f, 0.46f, 0.36f) * 0.55f, dusk * (1 - n));
  return glm::mix(c, vec3(0.035f, 0.045f, 0.075f), n);
}

void WindowView::drawSky(Renderer& r, const std::shared_ptr<Model>& m, const dvec3& origin, const mat4& M) const {
  if (!m) return;
  const float day = 1 - float(std::round(std::clamp(double(c_.night), 0.0, 1.0) * 16) / 16);
  const vec3 c = glm::mix(vec3(0.03f, 0.04f, 0.08f) * 0.15f, vec3(1), day) * tint_ * 0.85f;
  for (Material& q : m->materials) q.emissive = c;
  r.submitModel(*m, origin, M, nullptr, false);
}

void WindowView::draw(Renderer& r, const dvec3& origin, bool mirror) {
  if (!walked()) return;
  const mat4 M = mirror ? glm::scale(mat4(1), vec3(1, -1, 1)) : mat4(1);
  if (misty) {
    const std::shared_ptr<Model>& model = mirror ? flip_ : mesh_;
    if (!model) return;
    const vec3 c = mistyLight(c_.hour, c_.night) * gain * (mirror ? 0.6f : 1.f);
    const float n16 = float(std::round(std::clamp(double(c_.night), 0.0, 1.0) * 16) / 16);
    for (Material& m : model->materials) { m.emissive = c; m.baseColor = vec4(n16, gain * (mirror ? 0.6f : 1.f), mirror ? 1 : 0, m.baseColor.w); }
    r.submitModel(*model, origin, M, nullptr, false);
    return;
  }
  if (mirror) { drawSky(r, flip_, origin, M); return; }
  if (has_ && mesh_ && r.portalTexture()) {
    for (Material& m : mesh_->materials) { m.emissiveTex = r.portalTexture(); m.emissive = tint_ * gain; }
    r.occlusionTag = true;   // (is any of the glass on the screen: else the next pictures are not drawn)
    r.submitModel(*mesh_, origin, M, nullptr, false);
    r.occlusionTag = false;
    return;
  }
  drawSky(r, soft_, origin, M);   // (no view yet: the soft day / night sky of liveportal.js)
}

} // namespace sl
