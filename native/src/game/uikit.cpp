#include "game/uikit.h"
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "platform/platform.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <future>
#include <map>

namespace sl::kit {

vec4 alpha(const vec4& c, float a) { return vec4(c.x, c.y, c.z, c.w * a); }
vec4 mix(const vec4& a, const vec4& b, float k) { return a + (b - a) * std::clamp(k, 0.f, 1.f); }
float unit(const Ui& ui) { return ui.cssU() / 0.9f; }
float settle(double age, double s) { return uiw::ease(age / std::max(1e-3, s)); }
void follow(float& v, float goal, double dt, float speed) {
  v += (goal - v) * float(1 - std::exp(-dt * double(speed)));
  if (std::fabs(goal - v) < 1e-3f) v = goal;
}
std::string dollars(long long v) { return std::string(v < 0 ? "-$" : "$") + uiw::thousands(v < 0 ? -v : v); }
std::string word(const std::string& s) {
  if (s == "HUD") return s;
  std::string o = s;
  for (size_t i = 1; i < o.size(); i++) if (static_cast<unsigned char>(o[i]) < 128) o[i] = char(std::tolower(static_cast<unsigned char>(o[i])));
  return o;
}

std::string commas(std::string t) {
  for (size_t q; (q = t.find(" \xC2\xB7 ")) != std::string::npos;) t.replace(q, 4, ", ");
  return t;
}

// ---------------------------------------------------------------- the pictures
namespace {
struct Sprite { int atlas = -1; float x = 0, y = 0, w = 0, h = 0; };
struct Pixels { int w = 0, h = 0; std::vector<uint8_t> rgba; };
struct Atlas { std::string file; gfx::Texture tex; int w = 0, h = 0; bool tried = false; std::future<Pixels> coming; };
struct Store {
  gfx::Device* dev = nullptr;
  platform::Platform* plat = nullptr;
  std::string root;
  std::vector<Atlas> atlases;
  std::map<std::string, Sprite> sprites;
  bool read = false, wait = false;
} S;

const Atlas* open(int i) {   // (an atlas is read when something of it is first drawn: opening a shop, not starting the game)
  if (i < 0 || size_t(i) >= S.atlases.size()) return nullptr;
  Atlas& a = S.atlases[size_t(i)];
  if (!a.tried && S.dev && S.plat) {
    a.tried = true;
    // (Dec 31 2026, "no stutters": unpacked beside the game, the page stands two or three frames without them; it held the
    // game for 40 ms. The menu's own sheet at once: it is read behind the start picture)
    a.coming = std::async(S.wait || a.file == "kit_menu.webp" ? std::launch::deferred : std::launch::async, [plat = S.plat, path = S.root + a.file] {
      Pixels p;
      std::vector<uint8_t> file;
      if (!plat->readFile(path, file) || !decodeImageRGBA(file, p.w, p.h, p.rgba)) p = Pixels();
      return p;
    });
  }
  if (a.coming.valid() && a.coming.wait_for(std::chrono::seconds(0)) != std::future_status::timeout) {
    const Pixels p = a.coming.get();
    if (p.w > 1 && p.h > 1) {
      a.w = p.w; a.h = p.h;
      gfx::TextureDesc d;
      d.width = a.w; d.height = a.h; d.format = gfx::TexFormat::RGBA8; d.filter = gfx::Filter::Trilinear; d.wrap = gfx::Wrap::Clamp; d.mipmaps = true;
      a.tex = S.dev->createTexture(d, p.rgba.data());
    } else SL_WARN("menus: picture %s missing", a.file.c_str());
  }
  return a.tex ? &a : nullptr;
}
bool find(const std::string& name, const Atlas*& a, Sprite& s) {
  auto it = S.sprites.find(name);
  if (it == S.sprites.end()) return false;
  s = it->second;
  a = open(s.atlas);
  return a != nullptr;
}
void fit(const Sprite& s, float& x, float& y, float& w, float& h, bool foot) {
  const float k = std::min(w / s.w, h / s.h), pw = s.w * k, ph = s.h * k;
  x += (w - pw) / 2; y += foot ? h - ph : (h - ph) / 2;
  w = pw; h = ph;
}
} // namespace

void load(gfx::Device* dev, platform::Platform* plat) {
  if (S.read || !dev || !plat) return;
  S.read = true; S.dev = dev; S.plat = plat;
  AssetPaths paths;
  std::vector<uint8_t> meta;
  if (!paths.init(*plat)) return;
  S.root = paths.publicRoot + "/ui/";
  if (!plat->readFile(S.root + "kit.json", meta)) { SL_WARN("menus: public/ui/kit.json missing: no product pictures"); return; }
  nlohmann::json j = nlohmann::json::parse(meta.begin(), meta.end(), nullptr, false);
  if (!j.is_object() || !j.contains("files") || !j.contains("sprites")) return;
  for (const auto& f : j["files"]) { Atlas a; a.file = f.get<std::string>(); S.atlases.push_back(std::move(a)); }
  for (auto it = j["sprites"].begin(); it != j["sprites"].end(); ++it) {
    const auto& v = it.value();
    if (!v.is_array() || v.size() != 5) continue;
    S.sprites[it.key()] = {v[0].get<int>(), v[1].get<float>(), v[2].get<float>(), v[3].get<float>(), v[4].get<float>()};
  }
}
void waitForPictures(bool on) { S.wait = on; }
bool has(const std::string& name) { return S.sprites.count(name) || S.sprites.count(name + "_d"); }
float aspect(const std::string& name) {
  auto it = S.sprites.find(name);
  if (it == S.sprites.end()) it = S.sprites.find(name + "_d");
  return it == S.sprites.end() || it->second.h <= 0 ? 1.f : it->second.w / it->second.h;
}
void picture(Ui& ui, const std::string& name, float x, float y, float w, float h, const vec4& tint, bool foot) {
  const Atlas* a = nullptr;
  Sprite s;
  if (!find(name, a, s)) return;
  fit(s, x, y, w, h, foot);
  ui.image(a->tex, x, y, w, h, vec2(s.x / float(a->w), s.y / float(a->h)), vec2((s.x + s.w) / float(a->w), (s.y + s.h) / float(a->h)), tint);
}
void stretched(Ui& ui, const std::string& name, float x, float y, float w, float h, bool flip) {
  const Atlas* a = nullptr;
  Sprite s;
  if (!find(name, a, s)) return;
  float u0 = s.x / float(a->w), u1 = (s.x + s.w) / float(a->w);
  if (flip) std::swap(u0, u1);
  ui.image(a->tex, x, y, w, h, vec2(u0, s.y / float(a->h)), vec2(u1, (s.y + s.h) / float(a->h)));
}
void product(Ui& ui, const std::string& name, float x, float y, float w, float h, const vec4& colour, bool foot, const vec4& second) {
  const Atlas* a = nullptr;
  Sprite s;
  float px = x, py = y, pw = w, ph = h;
  for (int i = 0; i < 2; i++) {
    if ((i && second.w <= 0) || !find(name + (i ? "_a" : "_d"), a, s)) continue;
    px = x; py = y; pw = w; ph = h;
    fit(s, px, py, pw, ph, foot);
    ui.image(a->tex, px, py, pw, ph, vec2(s.x / float(a->w), s.y / float(a->h)), vec2((s.x + s.w) / float(a->w), (s.y + s.h) / float(a->h)), i ? second : colour);
  }
  px = x; py = y; pw = w; ph = h;
  if (find(name + "_f", a, s)) {
    fit(s, px, py, pw, ph, foot);
    ui.imagePremul(a->tex, px, py, pw, ph, vec2(s.x / float(a->w), s.y / float(a->h)), vec2((s.x + s.w) / float(a->w), (s.y + s.h) / float(a->h)), vec4(1, 1, 1, colour.w));
  }
}
void wall(Ui& ui, float x, float y, float w, float h, float k, float shade) {
  const Atlas* a = nullptr;
  Sprite s;
  if (!find("wood", a, s)) { ui.rect(x, y, w, h, vec4(0.72f * shade, 0.56f * shade, 0.38f * shade, 1)); return; }
  // (the picture stands 800u high, its eight boards 1200u wide; repeated across, cut from its top)
  const float th = std::max(800 * k, h), tw = th * s.w / s.h;
  const vec4 t(shade, shade, shade, 1);
  for (float cx = x; cx < x + w - 0.5f; cx += tw) {
    const float cw = std::min(tw, x + w - cx);
    ui.image(a->tex, cx, y, cw, h, vec2(s.x / float(a->w), s.y / float(a->h)), vec2((s.x + s.w * cw / tw) / float(a->w), (s.y + s.h * h / th) / float(a->h)), t);
  }
}
void beam(Ui& ui, float x, float y, float w, float h) {
  const Atlas* a = nullptr;
  Sprite s;
  if (!find("beam", a, s)) { ui.rect(x, y, w, h, vec4(0.42f, 0.27f, 0.16f, 1)); return; }
  const bool up = h > w;
  const float len = up ? h : w, th = up ? w : h, tl = th * s.w / s.h;
  if (up) {   // (a post: the same timber stood on its end)
    ui.pushRotate(x + w / 2, y + h / 2, 1.5707963f);
    x = x + w / 2 - h / 2; y = y + h / 2 - th / 2;
  }
  for (float c = 0; c < len - 0.5f; c += tl) {
    const float cw = std::min(tl, len - c);
    ui.image(a->tex, x + c, y, cw, th, vec2(s.x / float(a->w), s.y / float(a->h)), vec2((s.x + s.w * cw / tl) / float(a->w), (s.y + s.h) / float(a->h)));
  }
  if (up) ui.popTransform();
}

// ---------------------------------------------------------------- the pieces
Tilt::Tilt(Ui& ui, float cx, float cy, float deg) : u(ui) { ui.pushRotate(cx, cy, deg * 0.0174532925f); }
Tilt::~Tilt() { u.popTransform(); }

void shadow(Ui& ui, float x, float y, float w, float h, float k, float lift) {
  if (lift <= 0) return;
  ui.roundRect(x + 6 * k * lift, y + 7 * k * lift, w, h, 0, vec4(0.035f, 0.055f, 0.110f, 0.34f));
}
void sheet(Ui& ui, float x, float y, float w, float h, float k, const vec4& c, float lift) {
  shadow(ui, x, y, w, h, k, lift);
  ui.roundRect(x, y, w, h, 0, c);
}
float bannerWidth(Ui& ui, float fs, const std::string& label, float pad) { return ui.textWidth(label, fs, UiFont::CondHeavy, -0.005f) + pad * 2; }
float banner(Ui& ui, float x, float y, float h, float fs, const std::string& label, const vec4& c, float pad, const vec4& text) {
  if (pad < 0) pad = h * 0.34f;
  const float w = bannerWidth(ui, fs, label, pad), lean = h * uiw::LEAN;
  ui.polyAA({vec2(x, y), vec2(x + w + lean, y), vec2(x + w, y + h), vec2(x, y + h)}, c);
  ui.textLH(x + pad, y - fs * 0.02f, h, fs, UiFont::CondHeavy, text, label, UiAlign::Left, -0.005f);
  return w + lean;
}
void money(Ui& ui, float xr, float y, float k, long long v) {
  Ui::Tabular tab(ui);
  const std::string s = dollars(v);
  const float fs = 42 * k, h = 62 * k, w = ui.textWidth(s, fs, UiFont::CondHeavy) + 48 * k, lean = h * uiw::LEAN;
  ui.polyAA({vec2(xr - w, y), vec2(xr, y), vec2(xr, y + h), vec2(xr - w - lean, y + h)}, ink);
  ui.textLH(xr - 22 * k, y - fs * 0.02f, h, fs, UiFont::CondHeavy, white, s, UiAlign::Right);
}
namespace {
float capW(Ui& ui, float h, const std::string& label) { return std::max(h, ui.textWidth(label, h * 0.62f, UiFont::CondBold) + h * 0.56f); }
float cap(Ui& ui, float x, float y, float h, const std::string& label, const vec4& ground, const vec4& c) {
  const float w = capW(ui, h, label);
  ui.roundRect(x, y, w, h, 0, ground);
  ui.textLH(x + w / 2, y - h * 0.01f, h, h * 0.62f, UiFont::CondBold, c, label, UiAlign::Center);
  return w;
}
}
void action(Ui& ui, float x, float y, float w, float h, float fs, const std::string& labelIn, const std::string& key, bool hot, bool off, float press, const vec4& c) {
  const float p = std::clamp(press, 0.f, 1.f);
  const vec4 ground = off ? rule : hot ? mix(c, redDeep, c.x > c.z ? 1.f : 0.f) : c;
  ui.roundRect(x, y + p * h * 0.04f, w, h, 0, ground);
  const float pad = h * 0.34f, ch = h * 0.50f;
  float right = x + w - pad;
  if (!key.empty()) { const float cw = capW(ui, ch, key); right -= cw; cap(ui, right, y + p * h * 0.04f + (h - ch) / 2, ch, key, off ? white : white, off ? quiet : c.x > c.z ? redDeep : blue); right -= h * 0.2f; }
  else if (!off) { chevron(ui, right - h * 0.10f + (hot ? h * 0.05f : 0), y + h / 2, h * 0.34f, h * 0.075f, off ? quiet : white); right -= h * 0.32f; }
  std::string label = labelIn;
  const float f = fitSize(ui, label, fs, fs * 0.6f, UiFont::CondHeavy, right - x - pad);
  ui.textLH(x + pad, y + p * h * 0.04f - f * 0.02f, h, f, UiFont::CondHeavy, off ? quiet : white, label, UiAlign::Left);
}
void perforation(Ui& ui, float x0, float x1, float y, float k, const vec4& c) {
  const float dash = 7 * k, gap = 6 * k, t = std::max(1.f, 2 * k);
  const int n = std::max(1, int((x1 - x0 + gap) / (dash + gap)));
  const float used = float(n) * (dash + gap) - gap, x = x0 + (x1 - x0 - used) / 2;
  for (int i = 0; i < n; i++) ui.rect(x + float(i) * (dash + gap), y - t / 2, dash, t, c);
}
void perforationV(Ui& ui, float x, float y0, float y1, float k, const vec4& c) {
  const float dash = 7 * k, gap = 6 * k, t = std::max(1.f, 2 * k);
  const int n = std::max(1, int((y1 - y0 + gap) / (dash + gap)));
  const float used = float(n) * (dash + gap) - gap, y = y0 + (y1 - y0 - used) / 2;
  for (int i = 0; i < n; i++) ui.rect(x - t / 2, y + float(i) * (dash + gap), t, dash, c);
}
void ticket(Ui& ui, float x, float y, float w, float h, float cut, float k, const vec4& c, float lift) {
  // a sheet with two triangles bitten out of its long edges where it is torn off
  const float n = 9 * k;
  auto shape = [&](float ox, float oy, const vec4& col) {
    const float X = x + ox, Y = y + oy;
    ui.roundRect(X, Y + n, w, h - 2 * n, 0, col);
    for (int s = 0; s < 2; s++) {
      const float ya = s ? Y + h - n : Y, yb = s ? Y + h : Y + n;   // the strip that carries the notch
      const float cutTop = s ? n : 0.f, cutBot = s ? 0.f : n;       // half width of the notch at the strip's outer / inner edge
      const float wa = s ? cutBot : n - cutTop, wb = s ? n : cutTop * 0;
      ui.polyAA({vec2(X, ya), vec2(X + cut - wa, ya), vec2(X + cut - wb, yb), vec2(X, yb)}, col);
      ui.polyAA({vec2(X + cut + wa, ya), vec2(X + w, ya), vec2(X + w, yb), vec2(X + cut + wb, yb)}, col);
    }
  };
  if (lift > 0) ui.roundRect(x + 6 * k * lift, y + 7 * k * lift, w, h, 0, vec4(0.035f, 0.055f, 0.110f, 0.34f));
  if (cut <= 0 || cut >= w) ui.roundRect(x, y, w, h, 0, c);
  else shape(0, 0, c);
}
void barcode(Ui& ui, float x, float y, float w, float h, const vec4& c, unsigned seed) {
  unsigned s = seed * 2654435761u + 12345u;
  const float m = std::max(1.f, w / 130.f);
  float cx = x;
  bool on = true;
  while (cx < x + w) {
    s = s * 1664525u + 1013904223u;
    const float bw = m * float(1 + (s >> 24) % 3);
    if (on) ui.rect(std::round(cx), y, std::round(std::min(bw, x + w - cx)), h, c);
    cx += bw;
    on = !on;
  }
}
void swingTag(Ui& ui, float x, float y, float w, float h, float k, vec2 string, const vec4& c) {
  const float cut = 34 * k, hx = x + w / 2, hy = y + 24 * k;
  const std::vector<vec2> p = {vec2(x + cut, y), vec2(x + w - cut, y), vec2(x + w, y + cut), vec2(x + w, y + h), vec2(x, y + h), vec2(x, y + cut)};
  std::vector<vec2> q = p;
  for (vec2& v : q) v = v + vec2(6 * k, 7 * k);
  for (size_t i = 1; i + 1 < q.size(); i++) { UiVertex t[3]; const vec2 a[3] = {q[0], q[i], q[i + 1]}; for (int j = 0; j < 3; j++) { t[j].pos = a[j]; t[j].col = vec4(0.035f, 0.055f, 0.110f, 0.34f); } ui.mesh({}, t, 3); }
  ui.polyAA(p, c);
  ui.circle(hx, hy, 9 * k, vec4(0.72f, 0.60f, 0.36f, 1));
  ui.circle(hx, hy, 5 * k, ink);
  // its string: a loop from the hole
  std::vector<vec2> s1, s2;
  for (int i = 0; i <= 14; i++) {
    const float t = float(i) / 14, b = std::sin(t * 3.14159f);
    const vec2 m = vec2(hx, hy) + (string - vec2(hx, hy)) * t;
    s1.push_back(m + vec2(-13 * k * b, 0)); s2.push_back(m + vec2(10 * k * b, 0));
  }
  const vec4 cord(0.89f, 0.85f, 0.75f, 1);
  ui.strokePath(s1, std::max(1.f, 2.4f * k), cord);
  ui.strokePath(s2, std::max(1.f, 2.4f * k), cord);
}
void stamp(Ui& ui, float cx, float cy, float fs, const std::string& s, const vec4& c, float deg) {
  const float w = ui.textWidth(s, fs, UiFont::CondBold, 0.03f) + fs * 0.7f, h = fs * 1.22f, t = std::max(1.5f, fs * 0.075f);
  Tilt r(ui, cx, cy, deg);
  ui.roundRectStroke(cx - w / 2, cy - h / 2, w, h, 0, t, c);
  ui.roundRectStroke(cx - w / 2 + t * 1.9f, cy - h / 2 + t * 1.9f, w - t * 3.8f, h - t * 3.8f, 0, std::max(1.f, t * 0.4f), c);
  ui.textLH(cx + fs * 0.015f, cy - h / 2, h, fs, UiFont::CondBold, c, s, UiAlign::Center, 0.03f);
}
void tick(Ui& ui, float cx, float cy, float s, float w, const vec4& c) { ui.strokePath({vec2(cx - s * 0.5f, cy + s * 0.02f), vec2(cx - s * 0.13f, cy + s * 0.38f), vec2(cx + s * 0.5f, cy - s * 0.36f)}, w, c); }
void chevron(Ui& ui, float cx, float cy, float s, float w, const vec4& c, int dir) {
  const float d = float(dir) * s * 0.28f;
  ui.strokePath({vec2(cx - d, cy - s / 2), vec2(cx + d, cy), vec2(cx - d, cy + s / 2)}, w, c);
}
void rail(Ui& ui, float x0, float x1, float y, float r) {
  ui.rect(x0, y - r + r * 1.1f, x1 - x0, r * 2, vec4(0.035f, 0.055f, 0.110f, 0.30f));
  ui.gradientGrid(x0, y - r, x1 - x0, r * 2, 1, 4, [](float, float fy) { static const float V[5] = {0.60f, 0.93f, 0.62f, 0.36f, 0.24f}; const float v = V[std::clamp(int(fy * 4 + 0.5f), 0, 4)]; return vec4(v * 0.94f, v * 0.97f, v, 1); });
}
void post(Ui& ui, float x, float y0, float y1, float r) {
  ui.rect(x - r + r * 1.1f, y0, r * 2, y1 - y0, vec4(0.035f, 0.055f, 0.110f, 0.30f));
  ui.gradientGrid(x - r, y0, r * 2, y1 - y0, 4, 1, [](float fx, float) { static const float V[5] = {0.55f, 0.93f, 0.62f, 0.36f, 0.26f}; const float v = V[std::clamp(int(fx * 4 + 0.5f), 0, 4)]; return vec4(v * 0.94f, v * 0.97f, v, 1); });
}
void keys(Ui& ui, float k, const std::vector<Key>& ks, bool right) {
  if (ks.empty()) return;
  const float h = 40 * k, ch = 25 * k, fs = 20 * k, pad = 22 * k, gap = 24 * k;
  const float y = float(ui.height()) - h;
  float w = pad * 2 - gap;
  for (const Key& q : ks) { for (const std::string& c : q.caps) w += capW(ui, ch, c) + 5 * k; w += 5 * k + ui.textWidth(q.what, fs, UiFont::Cond) + gap; }
  const float lean = h * uiw::LEAN, x0 = right ? float(ui.width()) - w - lean : 0;
  if (right) ui.polyAA({vec2(x0 + lean, y), vec2(x0 + lean + w, y), vec2(x0 + lean + w, y + h), vec2(x0, y + h)}, ink);
  else ui.polyAA({vec2(0, y), vec2(w + lean, y), vec2(w, y + h), vec2(0, y + h)}, ink);
  float x = x0 + pad + (right ? lean : 0);
  for (const Key& q : ks) {
    for (const std::string& c : q.caps) x += cap(ui, x, y + (h - ch) / 2, ch, c, white, ink) + 5 * k;
    x += 5 * k;
    x += ui.textLH(x, y, h, fs, UiFont::Cond, white, q.what) + gap;
  }
}
float fitSize(const Ui& ui, std::string& s, float fs, float lo, UiFont f, float w) {
  const float tw = ui.textWidth(s, fs, f);
  if (tw <= w || tw <= 0) return fs;
  const float k = std::max(lo, fs * w / tw);
  if (ui.textWidth(s, k, f) > w + 0.5f) s = uiw::ellipsis(ui, s, k, f, w);
  return k;
}
float para(Ui& ui, float x, float y, float w, float fs, float lh, UiFont f, const vec4& c, const std::string& s, int maxLines) {
  std::vector<std::string> l = uiw::wrap(ui, s, fs, f, w);
  if (int(l.size()) > maxLines) {
    std::string rest = l[size_t(maxLines) - 1];
    for (size_t i = size_t(maxLines); i < l.size(); i++) rest += " " + l[i];
    l.resize(size_t(maxLines));
    l.back() = uiw::ellipsis(ui, rest, fs, f, w);
  }
  for (const std::string& q : l) { ui.textLH(x, y, lh, fs, f, c, uiw::ellipsis(ui, q, fs, f, w)); y += lh; }
  return float(l.size()) * lh;
}

} // namespace sl::kit
