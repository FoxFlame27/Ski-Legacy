#include "world/rail_signs.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "gfx/gfx.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace sl {
namespace {
constexpr int SHARED = 2048, OWN = 1024, OWN_H = 612;
struct Box { float x, y, w, h; };   // (pixels in a sheet, from its top left)
const Box POSTER[3] = {{8, 8, 700, 1000}, {716, 8, 700, 1000}, {8, 1016, 1200, 900}};
const Box TRACK[2] = {{1424, 8, 256, 256}, {1688, 8, 256, 256}}, INFO = {1424, 272, 256, 256}, DIAL = {1424, 536, 512, 512}, SCREEN = {1424, 1056, 512, 392};
const Box FRONT = {0, 0, 1024, 168}, NAME = {0, 176, 1024, 256}, END = {0, 440, 640, 170};

gfx::Texture upload(gfx::Device& dev, Canvas2D& g) {
  const auto& px = g.pixels();
  const int W = g.width(), H = g.height();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d;
  d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = gfx::Wrap::Clamp; d.anisotropy = 8;
  return dev.createTexture(d, f.data());
}
void quad(Geo& g, const vec3& c, const vec3& n, float w, float h, const Box& b, float W, float H) {
  const vec3 r = glm::normalize(glm::cross(vec3(0, 1, 0), n)) * (w / 2), up = glm::normalize(glm::cross(n, r)) * (h / 2);
  const uint32_t o = uint32_t(g.pos.size());
  const float u0 = (b.x + 1) / W, u1 = (b.x + b.w - 1) / W, v0 = 1 - (b.y + b.h - 1) / H, v1 = 1 - (b.y + 1) / H;
  const vec3 P[4] = {c - r - up, c + r - up, c + r + up, c - r + up};
  const vec2 U[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
  for (int i = 0; i < 4; i++) { g.pos.push_back(P[i]); g.nor.push_back(n); g.uv.push_back(U[i]); }
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) g.idx.push_back(o + i);
}
void fit(Canvas2D& g, const std::string& t, float x, float y, float px, float maxW, const char* style = "700") {
  float s = px;
  for (;;) { g.font(std::string(style) + " " + std::to_string(int(s)) + "px Barlow"); if (g.measureText(t) <= maxW || s < 18) break; s -= 2; }
  g.fillText(t, x, y);
}
const char *BLUE = "#123c86", *PAPER = "#f3f1ea", *INK = "#14171c", *AMBER = "#ffb63c";

// one name board: white on enamel blue, the height over the sea beside it
void nameBoard(Canvas2D& g, const Box& b, const std::string& name, const std::string& right, const std::string& under) {
  g.fillStyle(BLUE); g.fillRect(b.x, b.y, b.w, b.h);
  g.strokeStyle(PAPER); g.lineWidth(b.h * 0.028f); g.strokeRect(b.x + b.h * 0.07f, b.y + b.h * 0.07f, b.w - b.h * 0.14f, b.h - b.h * 0.14f);
  g.fillStyle(PAPER); g.textBaseline("middle");
  if (!under.empty()) {
    g.textAlign("center");
    fit(g, name, b.x + b.w / 2, b.y + b.h * 0.42f, b.h * 0.56f, b.w * 0.88f);
    fit(g, under, b.x + b.w / 2, b.y + b.h * 0.79f, b.h * 0.17f, b.w * 0.8f, "600");
  } else if (!right.empty()) {
    g.font("600 " + std::to_string(int(b.h * 0.27f)) + "px Barlow");
    const float rw = g.measureText(right);
    g.textAlign("right"); g.fillText(right, b.x + b.w - b.h * 0.30f, b.y + b.h * 0.62f);
    g.textAlign("center"); fit(g, name, b.x + (b.w - rw - b.h * 0.3f) / 2, b.y + b.h * 0.53f, b.h * 0.66f, b.w - 2 * rw - b.h * 0.9f);
  } else { g.textAlign("center"); fit(g, name, b.x + b.w / 2, b.y + b.h * 0.53f, b.h * 0.60f, b.w * 0.86f); }
}

void sharedSheet(Canvas2D& g, const std::vector<std::string>& stops) {
  auto clip = [&](const Box& b, const std::function<void()>& f) { g.save(); g.beginPath(); g.rect(b.x, b.y, b.w, b.h); g.clip(); g.translate(b.x, b.y); f(); g.restore(); };
  // ---- the yellow timetable
  clip(POSTER[0], [&] {
    g.fillStyle("#f5cf1b"); g.fillRect(0, 0, 700, 1000);
    g.fillStyle(INK); g.textBaseline("alphabetic"); g.textAlign("left");
    g.font("700 76px Barlow"); g.fillText("Abfahrt", 40, 96);
    g.font("500 34px Barlow"); g.fillText("Départ   Partenza   Departures", 42, 142);
    g.fillRect(40, 164, 620, 5);
    g.font("700 24px Barlow"); g.fillText("Zeit", 42, 200); g.fillText("Richtung", 176, 200); g.textAlign("right"); g.fillText("Gleis", 658, 200);
    int h = 7, m = 8;
    for (int i = 0; i < 24; i++) {
      const float y = 238 + float(i) * 29.5f;
      if (i % 2 == 0) { g.fillColor(vec4(1, 1, 1, 0.22f)); g.fillRect(36, y - 23, 628, 29.5f); }
      g.fillStyle(INK); g.textAlign("left");
      char t[8]; std::snprintf(t, sizeof t, "%d.%02d", h, m);
      g.font("700 25px Barlow"); g.fillText(t, 42, y);
      const std::string& to = stops[size_t(i % 2 ? 0 : stops.size() - 1)];
      g.font("600 25px Barlow"); g.fillText(to, 176, y);
      const float w = g.measureText(to);
      if (stops.size() > 3) { g.font("400 19px Barlow"); g.fillText(i % 2 ? stops[2] + "  ·  " + stops[1] : stops[1] + "  ·  " + stops[2], 190 + w, y); }
      g.textAlign("right"); g.font("700 25px Barlow"); g.fillText("1", 652, y);
      m += i % 2 ? 41 : 19; if (m >= 60) { m -= 60; h++; }
    }
    g.fillStyle(INK); g.fillRect(40, 956, 620, 3); g.textAlign("left"); g.font("500 20px Barlow"); g.fillText("Winterfahrplan  ·  täglich  ·  Ski im Wagen gratis", 42, 984);
  });
  // ---- the travel poster: the mountain, the red train
  clip(POSTER[1], [&] {
    g.fillGradient(false, 0, 0, 0, 0, 760, 0, {{0.f, vec4(0.05f, 0.25f, 0.50f, 1)}, {0.55f, vec4(0.36f, 0.62f, 0.80f, 1)}, {1.f, vec4(0.96f, 0.83f, 0.62f, 1)}});
    g.fillRect(0, 0, 700, 1000);
    auto poly = [&](const char* c, const std::vector<vec2>& p) { g.fillStyle(c); g.beginPath(); for (size_t i = 0; i < p.size(); i++) i ? g.lineTo(p[i].x, p[i].y) : g.moveTo(p[i].x, p[i].y); g.closePath(); g.fill(); };
    poly("#7fa3c4", {{0, 520}, {90, 440}, {150, 470}, {240, 380}, {330, 500}, {470, 420}, {560, 480}, {700, 400}, {700, 760}, {0, 760}});
    poly("#e9f1f8", {{80, 700}, {240, 420}, {300, 330}, {352, 214}, {404, 318}, {440, 352}, {520, 470}, {660, 700}});
    poly("#5b83ab", {{352, 214}, {404, 318}, {440, 352}, {520, 470}, {660, 700}, {470, 700}, {430, 560}, {384, 470}, {392, 380}, {362, 330}});
    poly("#f8fbfd", {{0, 690}, {180, 620}, {380, 672}, {560, 610}, {700, 650}, {700, 1000}, {0, 1000}});
    poly("#c9dcec", {{0, 760}, {260, 700}, {700, 800}, {700, 1000}, {0, 1000}});
    for (int i = 0; i < 26; i++) { const float x = std::fmod(float(i) * 97.3f, 700.f), y = 700 + std::fmod(float(i) * 53.f, 70.f), s = 26 + std::fmod(float(i) * 17.f, 26.f); if (x > 210 && x < 520) continue; poly("#1f4a3e", {{x, y - s * 1.9f}, {x + s * 0.46f, y}, {x - s * 0.46f, y}}); poly("#eef4f8", {{x, y - s * 1.9f}, {x + s * 0.2f, y - s * 1.05f}, {x - s * 0.24f, y - s * 1.1f}}); }
    poly("#3a4048", {{0, 866}, {700, 808}, {700, 818}, {0, 877}});
    poly("#b3141b", {{120, 772}, {520, 740}, {560, 768}, {562, 812}, {118, 848}});
    poly("#f6f4ee", {{122, 806}, {562, 772}, {562, 782}, {122, 817}});
    for (int i = 0; i < 6; i++) { const float x = 142 + float(i) * 64, y = 778 - float(i) * 5.1f; poly("#17232f", {{x, y}, {x + 48, y - 3.8f}, {x + 48, y + 20}, {x, y + 24}}); }
    g.fillStyle("#f8f6ef"); g.textAlign("center"); g.textBaseline("alphabetic"); fit(g, "WOLKENSPITZBAHN", 350, 118, 82, 620, "italic 700");
    g.fillStyle("#10356f"); fit(g, "Zum Gletscher in einer Viertelstunde", 350, 948, 36, 620, "600");
  });
  // ---- the notice: the line and its stops
  clip(POSTER[2], [&] {
    g.fillStyle(PAPER); g.fillRect(0, 0, 1200, 900);
    g.fillStyle(BLUE); g.fillRect(0, 0, 1200, 120);
    g.fillStyle(PAPER); g.textAlign("left"); g.textBaseline("middle"); g.font("700 66px Barlow"); g.fillText("Die Strecke  ·  The line", 48, 64);
    const float x0 = 130, x1 = 1070, y0 = 640, y1 = 280;
    g.strokeStyle("#b3141b"); g.lineWidth(16); g.beginPath(); g.moveTo(x0, y0); g.lineTo(x1, y1); g.stroke();
    for (size_t i = 0; i < stops.size(); i++) {
      const float k = float(i) / float(std::max<size_t>(1, stops.size() - 1)), x = x0 + (x1 - x0) * k, y = y0 + (y1 - y0) * k;
      g.fillStyle(INK); g.beginPath(); g.arc(x, y, 24, 0, 2 * float(PI)); g.fill();
      g.fillStyle(PAPER); g.beginPath(); g.arc(x, y, 14, 0, 2 * float(PI)); g.fill();
      g.fillStyle(INK); g.textAlign(i == 0 ? "left" : i + 1 == stops.size() ? "right" : "center"); g.font("700 40px Barlow"); g.fillText(stops[i], i == 0 ? x - 30 : i + 1 == stops.size() ? x + 30 : x, y + 66);
    }
    g.textAlign("left"); g.font("500 34px Barlow"); g.fillStyle(INK);
    g.fillText("Bitte hinter der weissen Linie warten.", 48, 772); g.fillText("Please wait behind the white line.", 48, 822);
  });
  // ---- track numbers, the information disc, the ticket machine's screen
  for (int i = 0; i < 2; i++) clip(TRACK[i], [&] { g.fillStyle(BLUE); g.fillRect(0, 0, 256, 256); g.strokeStyle(PAPER); g.lineWidth(8); g.strokeRect(14, 14, 228, 228); g.fillStyle(PAPER); g.textAlign("center"); g.textBaseline("middle"); g.font("700 190px Barlow"); g.fillText(i ? "2" : "1", 128, 138); });
  g.fillStyle(BLUE); g.beginPath(); g.arc(INFO.x + 128, INFO.y + 128, 126, 0, 2 * float(PI)); g.fill();
  g.fillStyle(PAPER); g.beginPath(); g.arc(INFO.x + 128, INFO.y + 64, 19, 0, 2 * float(PI)); g.fill(); g.fillRect(INFO.x + 111, INFO.y + 98, 34, 100); g.fillRect(INFO.x + 95, INFO.y + 98, 34, 16); g.fillRect(INFO.x + 92, INFO.y + 184, 72, 16);
  clip(SCREEN, [&] {
    g.fillStyle("#0d2f63"); g.fillRect(0, 0, 512, 392); g.fillStyle("#b3141b"); g.fillRect(0, 0, 512, 62);
    g.fillStyle("#ffffff"); g.textAlign("left"); g.textBaseline("middle"); g.font("700 36px Barlow"); g.fillText("Billette  ·  Tickets", 22, 33);
    const char* T[4] = {"Bergfahrt", "Talfahrt", "Tageskarte", "Skipass"};
    for (int i = 0; i < 4; i++) { const float x = 22 + float(i % 2) * 240, y = 86 + float(i / 2) * 146; g.fillStyle("#f3f1ea"); g.fillRect(x, y, 226, 126); g.fillStyle(INK); g.font("700 34px Barlow"); g.fillText(T[i], x + 18, y + 64); }
  });
  // ---- the dial: a railway clock
  {
    const float cx = DIAL.x + 256, cy = DIAL.y + 256;
    g.fillStyle("#fbfbf8"); g.beginPath(); g.arc(cx, cy, 254, 0, 2 * float(PI)); g.fill();
    g.fillStyle("#101215");
    for (int i = 0; i < 60; i++) {
      const float a = float(i) * float(PI) / 30, w = i % 5 ? 3.4f : 9.0f, r0 = i % 5 ? 222.f : 180.f, r1 = 243;
      const vec2 d(std::sin(a), -std::cos(a)), s(-d.y, d.x);
      const vec2 P[4] = {d * r0 - s * w, d * r1 - s * w, d * r1 + s * w, d * r0 + s * w};
      g.beginPath(); for (int k = 0; k < 4; k++) k ? g.lineTo(cx + P[k].x, cy + P[k].y) : g.moveTo(cx + P[k].x, cy + P[k].y); g.closePath(); g.fill();
    }
  }
}
Material paper(const gfx::Texture& t, float night, bool lit) {
  Material q;
  q.baseColor = vec4(1); q.roughness = 0.42f; q.metallic = 0; q.baseTex = t; q.shading = 7; q.alpha = Material::Alpha::Mask;
  q.emissiveTex = t; q.emissive = vec3(1); q.emissiveNight = lit ? vec2(0.75f, 0.95f) : vec2(0.10f, night);
  return q;
}
} // namespace

void RailSigns::init(gfx::Device& dev, const FontSet& fonts, const nlohmann::json& signs) {
  dev_ = &dev; fonts_ = &fonts;
  if (!signs.is_array() || signs.empty()) return;
  std::map<std::string, size_t> at;
  std::vector<std::string> stops;
  for (const auto& j : signs) {
    const bool express = j.value("line", std::string()) == "express";
    const std::string id = j.value("st", std::string()), key = (express ? "x" : "r") + id;
    auto it = at.find(key);
    const dvec3 c(j["c"][0].get<double>(), j["c"][1].get<double>(), j["c"][2].get<double>());
    if (it == at.end()) {
      it = at.emplace(key, st_.size()).first;
      Station s; s.id = id; s.name = j.value("name", std::string()); s.alt = j.value("alt", 0); s.express = express; s.origin = c;
      if (j.contains("rows")) for (const auto& r : j["rows"]) s.rows.push_back(r.get<std::vector<std::string>>());
      if (!express) stops.push_back(s.name);
      st_.push_back(std::move(s));
    }
    Station& s = st_[it->second];
    const vec3 n(j["n"][0].get<float>(), j["n"][1].get<float>(), j["n"][2].get<float>());
    Sign g{j["k"], vec3(c - s.origin), n, j["w"], j["h"], j.value("i", 0), j.value("track", 1)};
    s.bmin = glm::min(s.bmin, c - dvec3(4)); s.bmax = glm::max(s.bmax, c + dvec3(4));
    if (g.k == "clock") s.clocks.push_back({c, n, g.w / 2});
    if (g.k == "departures") s.liveAspect = g.w / g.h;
    s.signs.push_back(std::move(g));
  }
  if (stops.empty()) stops = {"Legacy Village", "Wolkenplatt"};
  { Canvas2D g(SHARED, SHARED, &fonts); sharedSheet(g, stops); shared_ = upload(dev, g); }
  for (Station& s : st_) { letter(s); }
  // the hands, one metre long on a dial of one metre's radius
  auto hand = [&](float w0, float w1, float back, float len, const vec3& col, float disc) {
    Geo g;
    const vec3 N(0, 0, 1);
    auto tri = [&](std::vector<vec3> p) { const uint32_t o = uint32_t(g.pos.size()); for (const vec3& v : p) { g.pos.push_back(v); g.nor.push_back(N); g.uv.push_back(vec2(0)); g.col.push_back(col); } for (uint32_t i = 1; i + 1 < uint32_t(p.size()); i++) for (uint32_t k : {0u, i, i + 1}) g.idx.push_back(o + k); };
    tri({{-w0, -back, 0}, {w0, -back, 0}, {w1, len, 0}, {-w1, len, 0}});
    if (disc > 0) { std::vector<vec3> p; for (int i = 0; i < 24; i++) { const float a = float(i) * 2 * float(PI) / 24; p.push_back({std::cos(a) * disc, len + std::sin(a) * disc, 0}); } tri(p); }
    Material m; m.baseColor = vec4(1); m.vertexColor = true; m.roughness = 0.5f; m.metallic = 0; m.shading = 7;
    return buildModel(dev, {{g, m}}, "clock hand");
  };
  hour_ = hand(0.075f, 0.055f, 0.22f, 0.60f, hexColor("#101215"), 0);
  minute_ = hand(0.058f, 0.040f, 0.22f, 0.90f, hexColor("#101215"), 0);
  second_ = hand(0.016f, 0.012f, 0.30f, 0.58f, hexColor("#c3161c"), 0.095f);
  SL_INFO("station signs: %zu stations, %zu boards", st_.size(), signs.size());
}

void RailSigns::letter(Station& st) {
  Canvas2D g(OWN, OWN_H, fonts_);
  char h[32];
  if (st.alt >= 1000) std::snprintf(h, sizeof h, "%d %03d m ü. M.", st.alt / 1000, st.alt % 1000); else std::snprintf(h, sizeof h, "%d m ü. M.", st.alt);
  const std::string high = st.alt > 0 ? h : std::string("Legacy Express");
  nameBoard(g, FRONT, st.name, high, "");
  nameBoard(g, NAME, st.name, "", st.express ? "LEGACY EXPRESS" : "WOLKENSPITZBAHN  ·  " + high);
  nameBoard(g, END, st.name, "", "");
  const gfx::Texture own = upload(*dev_, g);
  Geo a, b;
  for (const Sign& s : st.signs) {
    if (s.k == "front") quad(a, s.c, s.n, s.w, s.h, s.w / s.h > 5 ? FRONT : NAME, OWN, OWN_H);
    else if (s.k == "name") quad(a, s.c, s.n, s.w, s.h, NAME, OWN, OWN_H);
    else if (s.k == "end") quad(a, s.c, s.n, s.w, s.h, END, OWN, OWN_H);
    else if (s.k == "case") quad(b, s.c, s.n, s.w, s.h, POSTER[std::clamp(s.i, 0, 2)], SHARED, SHARED);
    else if (s.k == "track") quad(b, s.c, s.n, s.w, s.h, TRACK[s.track == 2], SHARED, SHARED);
    else if (s.k == "info") quad(b, s.c, s.n, s.w, s.h, INFO, SHARED, SHARED);
    else if (s.k == "clock") quad(b, s.c, s.n, s.w, s.h, DIAL, SHARED, SHARED);
    else if (s.k == "screen") quad(b, s.c, s.n, s.w, s.h, SCREEN, SHARED, SHARED);
  }
  std::vector<std::pair<Geo, Material>> parts;
  if (!a.idx.empty()) parts.push_back({a, paper(own, 0.75f, false)});
  if (!b.idx.empty()) parts.push_back({b, paper(shared_, 0.85f, false)});
  st.fixed = parts.empty() ? nullptr : buildModel(*dev_, parts, "station signs");
}

void RailSigns::lines(const Station& st, std::string& key, std::vector<std::array<std::string, 3>>& rows) const {
  auto in = [&](bool up) {
    const double s = next ? next(st.id, st.express, up) : -1;
    return s < 0 ? std::string() : s < 45 ? std::string("jetzt") : std::to_string(int(std::round(s / 60 + 0.25))) + " min";
  };
  if (!st.express) {
    std::string top = "Wolkenplatt", low = "Legacy Village";
    for (const Station& o : st_) if (!o.express) { if (o.id == "tal") low = o.name; if (o.id == "platt") top = o.name; }
    if (st.id != "platt") rows.push_back({top, "1", in(true)});
    if (st.id != "tal") rows.push_back({low, "1", in(false)});
  } else {
    const std::string a = in(true), b = in(false);
    for (size_t i = 0; i < st.rows.size() && rows.size() < 3; i++) if (!st.rows[i].empty() && st.rows[i][0] != "Next train") rows.push_back({st.rows[i][0], i % 2 ? "2" : "1", i % 2 ? b : a});
  }
  for (const auto& r : rows) key += r[0] + "|" + r[2] + "|";
}

void RailSigns::display(Station& st, const std::vector<std::array<std::string, 3>>& rows) {
  const int W = 768, H = int(std::lround(W / st.liveAspect));
  Canvas2D g(W, H, fonts_);
  const float k = float(H) / 280;
  g.fillStyle("#0a1526"); g.fillRect(0, 0, float(W), float(H));
  g.fillStyle("#12356e"); g.fillRect(0, 0, float(W), 62 * k);
  g.textBaseline("middle"); g.fillStyle(PAPER); g.textAlign("left"); g.font("700 " + std::to_string(int(40 * k)) + "px Barlow"); g.fillText("Abfahrt", 22, 33 * k);
  const float ab = g.measureText("Abfahrt");
  g.font("500 " + std::to_string(int(28 * k)) + "px Barlow"); g.fillText("Departures", 38 + ab, 35 * k); g.textAlign("right"); g.fillText("Gleis", 560, 35 * k);
  for (size_t i = 0; i < rows.size(); i++) {
    const float y = (104 + float(i) * 66) * k;
    g.fillStyle(AMBER); g.textAlign("left"); fit(g, rows[i][0], 22, y, 48 * k, 470, "600");
    g.textAlign("right"); g.font("600 " + std::to_string(int(46 * k)) + "px Barlow"); g.fillText(rows[i][1], 548, y); g.fillText(rows[i][2], float(W) - 22, y);
  }
  Geo q;
  for (const Sign& s : st.signs) if (s.k == "departures") quad(q, s.c, s.n, s.w, s.h, {0, 0, float(W), float(H)}, float(W), float(H));
  if (!q.idx.empty()) st.live = buildModel(*dev_, {{q, paper(upload(*dev_, g), 1, true)}}, "departures");
}

void RailSigns::update(double hours, const dvec3& cam) {
  hours_ = hours;
  if (!dev_) return;
  // (the display of the nearest station, looked at once a second: written anew when a line on it changes)
  if (wait_ > 0) { wait_ -= 1; return; }
  wait_ = 40;
  for (Station& s : st_) {
    if (glm::length(glm::clamp(cam, s.bmin, s.bmax) - cam) > 90) continue;
    std::string key; std::vector<std::array<std::string, 3>> rows;
    lines(s, key, rows);
    if (key == s.shown) continue;
    s.shown = key;
    display(s, rows);
    break;
  }
}

void RailSigns::submit(Renderer& r, const dvec3& cam) const {
  for (const Station& s : st_) {
    const double d = glm::length(glm::clamp(cam, s.bmin, s.bmax) - cam);
    if (d > 420 || !r.visible(s.bmin, s.bmax)) continue;
    if (s.fixed) r.submitModel(*s.fixed, s.origin, mat4(1), nullptr, false, 0, true);
    if (s.live && d < 110) r.submitModel(*s.live, s.origin, mat4(1), nullptr, false, 0, true);
    if (d > 160 || !hour_) continue;
    const double h = std::fmod(hours_, 12.0), m = std::fmod(hours_ * 60, 60.0), sec = std::fmod(hours_ * 3600, 60.0);
    for (const Clock& c : s.clocks) {
      if (glm::length(c.at - cam) > 160) continue;
      const vec3 x = glm::normalize(glm::cross(vec3(0, 1, 0), c.n)), y = glm::cross(c.n, x);
      const mat4 B(vec4(x * c.r, 0), vec4(y * c.r, 0), vec4(c.n * c.r, 0), vec4(0, 0, 0, 1));
      const struct { const std::shared_ptr<Model>& q; double a; float z; } H[3] = {{hour_, h / 12, 0.012f}, {minute_, std::floor(m) / 60, 0.017f}, {second_, std::min(1.0, sec / 58.5), 0.022f}};
      for (int i = 0; i < 3; i++) if (i < 2 || glm::length(c.at - cam) < 60) r.submitModel(*H[i].q, c.at + dvec3(c.n) * double(H[i].z), B * glm::rotate(mat4(1), float(-H[i].a * 2 * PI), vec3(0, 0, 1)), nullptr, false, 0, true);
    }
  }
}

} // namespace sl
