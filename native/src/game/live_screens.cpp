#include "game/live_screens.h"
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "game/buses.h"
#include "game/interiors.h"
#include "game/play_data.h"
#include "game/trains.h"
#include "game/weather.h"
#include "game/economy.h"
#include "game/werkstatt.h"
#include "player/player.h"
#include "world/lifts.h"
#include "world/transport.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>

namespace sl {
namespace {
const char* GREEN = "#1fa35a"; const char* AMBER = "#e59a12"; const char* RED = "#d62b28"; const char* BLUE = "#2a68c8";
const std::string FACE = "px \"Barlow Condensed\"";

std::vector<uint8_t> upright(const Canvas2D& g) {   // (the lowest row first)
  const auto& px = g.pixels();
  const size_t row = size_t(g.width()) * 4;
  std::vector<uint8_t> out(px.size());
  for (int y = 0; y < g.height(); y++) std::memcpy(&out[size_t(y) * row], &px[size_t(g.height() - 1 - y) * row], row);
  return out;
}
/// text as large as `size`, smaller if it is wider than `room`; how wide it came out
float put(Canvas2D& g, const std::string& s, float x, float y, float size, float room, const char* css, const char* align = "left", const char* weight = "600 ") {
  g.fillStyle(css); g.textAlign(align); g.textBaseline("alphabetic");
  g.font(weight + std::to_string(int(size)) + FACE);
  const float w = g.measureText(s);
  if (w > room && w > 0) { size = std::max(8.f, std::floor(size * room / w)); g.font(weight + std::to_string(int(size)) + FACE); }
  g.fillText(s, x, y);
  return g.measureText(s);
}
void dot(Canvas2D& g, float x, float y, float r, const char* css) { g.fillStyle(css); g.beginPath(); g.arc(x, y, r, 0, float(TAU)); g.fill(); }
std::string mins(double s) { return s < 40 ? "now" : std::to_string(std::max(1, int(std::lround(s / 60)))) + " min"; }
std::string degrees(double y, double cloud) { return std::to_string(int(std::lround(2 - y * 0.0065 - cloud * 1.5))) + " \xC2\xB0" "C"; }
std::string grouped(int v) { std::string s = std::to_string(v); for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ","); return s; }

struct Item { const char* dot; std::string name, value; };
/// a standing screen: a coloured head, a list under it (the look of the printed panels beside it)
std::vector<uint8_t> list(const FontSet& f, int W, int H, const std::string& title, const std::string& sub, const char* head, const std::vector<Item>& rows) {
  Canvas2D g(W, H, &f);
  const float w = float(W), h = float(H), top = h * 0.17f;
  g.fillStyle("#f4f6fa"); g.fillRect(0, 0, w, h);
  g.fillStyle(head); g.fillRect(0, 0, w, top);
  put(g, title, w * 0.05f, top * 0.60f, top * 0.56f, w * 0.90f, "#ffffff", "left", "italic 700 ");
  put(g, sub, w * 0.05f, top * 0.90f, top * 0.24f, w * 0.90f, "#ffffff", "left", "500 ");
  const float y0 = top + h * 0.02f, st = (h * 0.98f - y0) / float(std::max<size_t>(1, rows.size()));
  for (size_t i = 0; i < rows.size(); i++) {
    const float y = y0 + st * float(i), m = y + st * 0.5f, s = std::min(st * 0.56f, h * 0.050f);
    dot(g, w * 0.07f, m, std::min(st * 0.15f, h * 0.0115f), rows[i].dot);
    const float v = put(g, rows[i].value, w * 0.95f, m + s * 0.32f, s * 0.80f, w * 0.40f, "#4a5668", "right");
    put(g, rows[i].name, w * 0.13f, m + s * 0.35f, s, w * 0.79f - v, "#16202e");
    if (i + 1 < rows.size()) { g.fillStyle("#d3d9e3"); g.fillRect(w * 0.05f, y + st - 1, w * 0.90f, 2); }
  }
  return upright(g);
}
/// the car's pictures of the menu (public/ui/kit_cars.webp), decoded once, on the painter's thread
struct Sheet { int w = 0, h = 0; std::vector<uint8_t> px; nlohmann::json at; };
std::string PUBLIC;   // (public/)
const Sheet& cars() {
  static const Sheet S = [] {
    Sheet s;
    auto read = [](const std::string& p) { std::ifstream f(PUBLIC + "/" + p, std::ios::binary); return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {}); };
    const auto j = read("ui/kit.json"), pic = read("ui/kit_cars.webp");
    if (j.empty() || pic.empty() || !decodeImageRGBA(pic, s.w, s.h, s.px)) return Sheet{};
    s.at = nlohmann::json::parse(j, nullptr, false);
    return s;
  }();
  return S;
}
} // namespace

std::string LiveScreens::clock() const {
  char b[16];
  std::snprintf(b, sizeof b, "%d:%02d", int(c_.hour) % 24, int(c_.hour * 60) % 60);
  return b;
}

void LiveScreens::rooms(const Interiors& in) {
  const int now = int(in.room());
  if (now == room_) return;
  room_ = now;
  room_spots_.clear();
  std::vector<ScreenSpot> keep;
  keep.swap(screenSpots());
  const dvec3 o = in.toWorld(0, 0, 0);
  if (in.room() == Interiors::Room::Autohaus) for (double s : {-1.0, 1.0}) {
    addScreen("wall", o, 0, dvec3(13.4, 5.503, -8.597 + s * 0.008), dvec3(0, 0, s), 2.70f, 1.45f, 45, 0.006);
    addScreen("wall", o, 0, dvec3(11.66, 1.34, -6.451 + s * 0.005), dvec3(0, 0, s), 0.435f, 0.226f, 14);
  } else if (in.room() == Interiors::Room::Shop) addScreen("till", o, 0, dvec3(4.283, 1.151, 1.827), dvec3(-0.247, 0.969, 0.02), 0.090f, 0.086f, 8, 0.002);
  room_spots_.swap(screenSpots());
  keep.swap(screenSpots());
}

void LiveScreens::place() {
  AssetPaths paths;
  if (c_.plat && paths.init(*c_.plat)) PUBLIC = paths.publicRoot;
  own_.clear();
  std::vector<ScreenSpot> keep;
  keep.swap(screenSpots());
  const auto& L = c_.lifts->lines();
  for (size_t i = 0; i < L.size(); i++) for (int top = 0; top < 2; top++) {
    const LiftLine& l = L[i];
    const dvec3 o = top ? l.top : l.bottom;
    const double yaw = l.yaw + (top ? PI : 0);
    const std::string id = std::to_string(i) + ":" + std::to_string(top);
    if (l.gondola) {   // (lift/gs_fittings, modelled looking the other way: world/lifts)
      const double y = yaw + PI;
      addScreen("hall:" + id, o, y, dvec3(4.5, 3.45, 8.710), dvec3(0, 0, 1), 1.440f, 0.745f, 45, 0.006);
      addScreen("hall:" + id, o, y, dvec3(4.5, 3.45, 8.526), dvec3(0, 0, -1), 1.400f, 0.725f, 45, 0.005);   // (the way out: on its back)
      for (double x : {-0.122, 0.615}) for (double s : {-1.0, 1.0}) addScreen((x < 0 ? "staff:" : "rope:") + id, o, y, dvec3(x, 1.79, 9.4515 + s * 0.0065), dvec3(0, 0, s), 0.600f, 0.338f, 14);
    } else if (!top) {   // (lift/cb_entrance: the turnstiles' own)
      for (double x : {-4.48, -6.55, -8.62}) for (double s : {-1.0, 1.0}) addScreen("gate:" + std::to_string(i), o, yaw, dvec3(x, 0.85, 7.17 + s * 0.011), dvec3(0, 0, s), 0.126f, 0.132f, 12, 0.003);
    }
  }
  own_.swap(screenSpots());
  keep.swap(screenSpots());
  SL_INFO("live screens: %zu in the lift stations, %zu elsewhere", own_.size(), screenSpots().size());
}

void LiveScreens::show(const std::string& what, Pic& p, float aspect) {
  const FontSet* fonts = c_.fonts;
  if (!fonts || !c_.dev) return;
  const FontSet& F = *fonts;
  const Weather& W = *c_.weather;
  const std::string kind = what.substr(0, what.find(':'));
  auto arg = [&](int k) { size_t a = 0; for (int i = 0; i <= k; i++) { a = what.find(':', a); if (a == std::string::npos) return std::string(); a++; } return what.substr(a, what.find(':', a) - a); };
  const std::string now = clock(), sky = W.label(), later = W.forecast();
  const int wind = int(std::lround(W.wind * 72 / 2)) * 2;
  const bool blow = W.wind > 0.62;
  int w = 512, h = 512;
  std::string key = now + "|";
  LivePicture::Paint paint;
  const auto& L = c_.lifts->lines();

  if (kind == "hall" || kind == "staff" || kind == "rope" || kind == "gate") {
    const size_t i = size_t(std::max(0, std::atoi(arg(0).c_str())));
    if (i >= L.size()) return;
    const LiftLine& l = L[i];
    const bool top = arg(1) == "1";
    const double v = l.cfg.speed, ride = l.L / std::max(1.0, v);
    const std::string name = l.name, end = top ? l.bottomName : l.topName, from = top ? l.topName : l.bottomName;
    if (kind == "hall") {
      w = 1200; h = int(1200 / aspect);
      std::vector<std::string> runs;   // (what starts up there)
      for (const auto& q : c_.pistes) if (!q.second.empty() && std::hypot(q.second.front().x - l.top.x, q.second.front().y - l.top.z) < 170 && runs.size() < 4 && std::find(runs.begin(), runs.end(), q.first) == runs.end()) runs.push_back(q.first);
      const std::string t0 = degrees(l.bottom.y, W.cloud), t1 = degrees(l.top.y, W.cloud);
      const int up = int(std::lround(l.top.y - l.bottom.y)), len = int(std::lround(l.L));
      key += sky + later + std::to_string(wind) + t0 + t1;
      paint = [=, &F] {
        Canvas2D g(w, h, &F);
        const float X = float(w), Y = float(h);
        g.fillStyle("#0e1a30"); g.fillRect(0, 0, X, Y);
        g.fillStyle(RED); g.fillRect(0, 0, X, Y * 0.185f);
        put(g, name, X * 0.025f, Y * 0.142f, Y * 0.150f, X * 0.74f, "#ffffff", "left", "italic 700 ");
        put(g, now, X * 0.975f, Y * 0.142f, Y * 0.150f, X * 0.2f, "#ffffff", "right", "700 ");
        // open, and where it goes
        g.fillStyle(blow ? AMBER : GREEN); g.fillRect(X * 0.025f, Y * 0.235f, X * 0.165f, Y * 0.125f);
        put(g, blow ? "WINDY" : "OPEN", X * 0.1075f, Y * 0.335f, Y * 0.110f, X * 0.15f, "#ffffff", "center", "700 ");
        put(g, (top ? "From " : "To ") + end, X * 0.210f, Y * 0.335f, Y * 0.098f, X * 0.40f, "#ffffff");
        auto fact = [&](float x, float y, const std::string& n, const std::string& val) { put(g, n, x, y, Y * 0.052f, X * 0.2f, "#8ea3c8", "left", "500 "); put(g, val, x, y + Y * 0.105f, Y * 0.104f, X * 0.19f, "#ffffff", "left", "700 "); };
        fact(X * 0.025f, Y * 0.435f, "Ride", ride < 90 ? std::to_string(int(std::lround(ride / 5)) * 5) + " s" : std::to_string(int(ride) / 60) + ":" + (int(ride) % 60 < 10 ? "0" : "") + std::to_string(int(ride) % 60) + " min");
        fact(X * 0.225f, Y * 0.435f, "Length", grouped(len) + " m");
        fact(X * 0.425f, Y * 0.435f, "Climb", grouped(up) + " m");
        // the runs from the top
        put(g, runs.empty() ? "Mind the doors, sit down, enjoy the view" : "Runs from the top", X * 0.025f, Y * 0.665f, Y * 0.052f, X * 0.58f, "#8ea3c8", "left", "500 ");
        for (size_t k = 0; k < runs.size(); k++) {
          const float x = X * (k % 2 ? 0.325f : 0.025f), y = Y * (0.765f + 0.115f * float(k / 2));
          dot(g, x + Y * 0.018f, y - Y * 0.026f, Y * 0.018f, GREEN);
          put(g, runs[k], x + Y * 0.055f, y, Y * 0.078f, X * 0.25f, "#ffffff");
        }
        // the weather, here and up there
        const float x0 = X * 0.655f;
        g.fillStyle("#17284a"); g.fillRect(x0, Y * 0.235f, X - x0 - X * 0.025f, Y * 0.71f);
        put(g, sky, x0 + X * 0.02f, Y * 0.340f, Y * 0.088f, X * 0.28f, "#ffffff", "left", "700 ");
        put(g, later, x0 + X * 0.02f, Y * 0.405f, Y * 0.050f, X * 0.28f, "#8ea3c8", "left", "500 ");
        auto wx = [&](float y, const std::string& n, const std::string& val) { put(g, n, x0 + X * 0.02f, y, Y * 0.064f, X * 0.17f, "#c3d0ea", "left", "500 "); put(g, val, X * 0.955f, y, Y * 0.088f, X * 0.13f, "#ffffff", "right", "700 "); };
        wx(Y * 0.535f, "Top", t1); wx(Y * 0.665f, "Valley", t0); wx(Y * 0.795f, "Wind", std::to_string(wind) + " km/h");
        g.fillStyle("#31456e"); for (float y : {0.440f, 0.570f, 0.700f, 0.830f}) g.fillRect(x0 + X * 0.02f, Y * y, X * 0.28f, 2);
        put(g, blow ? "Hold on tight at the top" : "Good conditions", x0 + X * 0.02f, Y * 0.900f, Y * 0.052f, X * 0.28f, blow ? "#ffc34d" : "#67d79a", "left", "600 ");
        return upright(g);
      };
    } else if (kind == "gate") {
      w = 256; h = int(256 / aspect);
      const dvec3 d = c_.player->pos - l.bottom;
      const bool near = std::hypot(d.x, d.z) < 14;
      key = near ? "go" : "ready";
      paint = [=, &F] {
        Canvas2D g(w, h, &F);
        const float X = float(w), Y = float(h);
        g.fillStyle(near ? GREEN : "#12305a"); g.fillRect(0, 0, X, Y);
        g.strokeStyle("#ffffff"); g.lineWidth(X * 0.085f); g.lineCap("round");
        g.beginPath(); g.moveTo(X * 0.5f, Y * 0.62f); g.lineTo(X * 0.5f, Y * 0.17f); g.moveTo(X * 0.29f, Y * 0.37f); g.lineTo(X * 0.5f, Y * 0.17f); g.lineTo(X * 0.71f, Y * 0.37f); g.stroke();
        put(g, near ? "GO" : "FREE", X * 0.5f, Y * 0.93f, Y * 0.25f, X * 0.9f, "#ffffff", "center", "700 ");
        return upright(g);
      };
    } else {   // ---- the attendants': how it runs, the line's profile
      w = 640; h = int(float(w) / aspect);
      const int cars = int(l.s.size()), beat = int(std::floor(t_ / 2));
      const bool prof = kind == "staff";
      const double sp = v * (blow ? 0.8 : 1.0) + std::sin(t_ * 0.7 + double(i)) * 0.05;
      std::vector<float> hist, line;
      for (int k = 0; k < 40; k++) hist.push_back(float(0.55 + 0.25 * std::sin((beat - 39 + k) * 0.37 + double(i)) + 0.12 * std::sin((beat - 39 + k) * 1.7)));
      if (prof) for (int k = 0; k <= 48; k++) line.push_back(float(l.cableAt(l.L * k / 48.0, 1).y));
      std::vector<float> at;
      if (prof) for (size_t k = 0; k < l.s.size(); k++) if (l.s[k] < l.L) at.push_back(float(l.s[k] / l.L));
      key += std::to_string(beat);
      const std::string t1 = degrees(l.top.y, W.cloud);
      paint = [=, &F] {
        Canvas2D g(w, h, &F);
        const float X = float(w), Y = float(h);
        g.fillStyle("#0b1626"); g.fillRect(0, 0, X, Y);
        const float u = std::min(X / 640, Y / 360);
        char b[32];
        put(g, name, 20 * u, 44 * u, 34 * u, X * 0.66f, "#ffffff", "left", "700 "); put(g, now, X - 20 * u, 44 * u, 34 * u, X * 0.3f, "#9fb3d6", "right", "600 ");
        g.fillStyle("#22385c"); g.fillRect(20 * u, 58 * u, X - 40 * u, 2);
        if (prof && line.size() > 1) {   // the line from the side, its cabins on the way up
          const float lo = *std::min_element(line.begin(), line.end()), hi = *std::max_element(line.begin(), line.end()), x0 = 24 * u, x1 = X - 24 * u, y0 = Y - 70 * u, y1 = 90 * u;
          auto P = [&](float f) { const float k = f * float(line.size() - 1); const size_t a = std::min(line.size() - 2, size_t(k)); const float y = line[a] + (line[a + 1] - line[a]) * (k - float(a)); return vec2(x0 + (x1 - x0) * f, y0 + (y1 - y0) * (y - lo) / std::max(1.f, hi - lo)); };
          g.strokeStyle("#4f79c4"); g.lineWidth(4 * u); g.beginPath();
          for (size_t k = 0; k < line.size(); k++) { const vec2 p = P(float(k) / float(line.size() - 1)); if (k) g.lineTo(p.x, p.y); else g.moveTo(p.x, p.y); }
          g.stroke();
          for (float f : at) { const vec2 p = P(f); g.fillStyle("#ffd24a"); g.fillRect(p.x - 4 * u, p.y + 2 * u, 8 * u, 10 * u); }
          std::snprintf(b, sizeof b, "%d cabins", cars); put(g, b, 22 * u, Y - 22 * u, 30 * u, X * 0.4f, "#c3d0ea");
          put(g, "Top " + t1, X - 22 * u, Y - 22 * u, 30 * u, X * 0.45f, "#c3d0ea", "right");
        } else {   // the speed, the motor's load as a line, all well
          std::snprintf(b, sizeof b, "%.1f", sp);
          const float e = put(g, b, 22 * u, 150 * u, 92 * u, X * 0.6f, "#ffffff", "left", "700 "); put(g, "m/s", 34 * u + e, 150 * u, 32 * u, X * 0.2f, "#9fb3d6");
          dot(g, X - 46 * u, 122 * u, 20 * u, blow ? AMBER : GREEN); put(g, blow ? "Wind" : "Running", X - 78 * u, 133 * u, 32 * u, X * 0.3f, "#ffffff", "right");
          const float x0 = 22 * u, x1 = X - 22 * u, y0 = Y - 64 * u, y1 = 180 * u;
          g.fillStyle("#101f36"); g.fillRect(x0, y1, x1 - x0, y0 - y1);
          g.strokeStyle("#41c27e"); g.lineWidth(4 * u); g.beginPath();
          for (size_t k = 0; k < hist.size(); k++) { const float x = x0 + (x1 - x0) * float(k) / float(hist.size() - 1), y = y0 + (y1 - y0) * hist[k]; if (k) g.lineTo(x, y); else g.moveTo(x, y); }
          g.stroke();
          std::snprintf(b, sizeof b, "Motor %d %%", int(hist.back() * 100)); put(g, b, x0, Y - 20 * u, 30 * u, X * 0.45f, "#c3d0ea");
          std::snprintf(b, sizeof b, "%d km/h", wind); put(g, b, x1, Y - 20 * u, 30 * u, X * 0.4f, "#c3d0ea", "right");
        }
        return upright(g);
      };
    }
  } else if (kind == "race" || kind == "tower") {
    std::string name = "Ski Legacy";
    if (c_.data) for (const Course& q : c_.data->courses) if (q.id == arg(0)) name = q.name;
    const std::string deg = degrees(c_.player->pos.y, W.cloud);
    if (kind == "race") {
      w = 512; h = int(512 / aspect);
      const bool flip = int(t_ / 4) % 2 != 0;
      key += flip ? "a" : "b";
      paint = [=, &F] { Canvas2D g(w, h, &F); const float X = float(w), Y = float(h); g.fillStyle("#081018"); g.fillRect(0, 0, X, Y); put(g, flip ? "RACE OPEN" : name, X * 0.04f, Y * 0.76f, Y * 0.74f, X * 0.66f, flip ? "#4be08a" : "#ffb02a", "left", "700 "); put(g, now, X * 0.96f, Y * 0.76f, Y * 0.74f, X * 0.28f, "#ffffff", "right", "700 "); return upright(g); };
    } else {
      w = 640; h = int(640 / aspect);
      key += sky + std::to_string(wind) + deg;
      paint = [=, &F] {
        Canvas2D g(w, h, &F); const float X = float(w), Y = float(h);
        g.fillStyle("#0b1626"); g.fillRect(0, 0, X, Y); g.fillStyle(RED); g.fillRect(0, 0, X, Y * 0.2f);
        put(g, name, X * 0.03f, Y * 0.155f, Y * 0.16f, X * 0.72f, "#ffffff", "left", "italic 700 "); put(g, now, X * 0.97f, Y * 0.155f, Y * 0.16f, X * 0.2f, "#ffffff", "right", "700 ");
        const std::pair<std::string, std::string> R[3] = {{"Snow surface", sky}, {"Air", deg}, {"Wind", std::to_string(wind) + " km/h"}};
        for (int k = 0; k < 3; k++) { const float y = Y * (0.40f + 0.20f * float(k)); put(g, R[k].first, X * 0.03f, y, Y * 0.12f, X * 0.45f, "#9fb3d6"); put(g, R[k].second, X * 0.97f, y, Y * 0.14f, X * 0.5f, "#ffffff", "right", "700 "); }
        return upright(g);
      };
    }
  } else if (kind == "lifts") {
    w = 520; h = int(520 / aspect);
    std::vector<Item> R;
    for (const LiftLine& l : L) { if (R.size() >= 10) break; const bool high = l.top.y > 1500; R.push_back({blow && high ? AMBER : GREEN, l.name, blow && high ? "slow, wind" : "open"}); }
    key += blow ? "w" : "";
    paint = [=, &F] { return list(F, w, h, "Lifts today", now + " \xC2\xB7 all until 17:00", RED, R); };
  } else if (kind == "snow" || kind == "mount") {
    w = 520; h = int(520 / aspect);
    std::vector<Item> R;
    const double c = W.cloud;
    auto T = [&](const char* n, double y) { R.push_back({BLUE, n, degrees(y, c)}); };
    if (kind == "snow") { T("Legacy Village", 10); T("Hochalm", 1300); T("Legacy Peak", 2600); } else { T("500 m", 500); T("1500 m", 1500); T("2500 m", 2500); T("3500 m", 3500); }
    R.push_back({blow ? AMBER : GREEN, "Wind", std::to_string(wind) + " km/h"});
    R.push_back({W.snow > 0.05 ? BLUE : GREEN, "New snow", std::to_string(int(std::lround(12 + W.fresh * 20))) + " cm"});
    R.push_back({W.mist > 0.4 ? AMBER : GREEN, "Visibility", W.mist > 0.4 ? "poor" : W.snow > 0.4 ? "fair" : "good"});
    const int risk = W.fresh > 0.6 || blow ? 3 : 2;
    R.push_back({risk > 2 ? AMBER : GREEN, "Avalanche level", std::to_string(risk)});
    key += sky + later + std::to_string(wind) + std::to_string(int(W.fresh * 10)) + std::to_string(risk);
    paint = [=, &F] { return list(F, w, h, sky, now + (later.empty() ? "" : " \xC2\xB7 " + later), "#1d4f96", R); };
  } else if (kind == "board" || kind == "trans") {
    // the next buses from the village and the trains, by their real timetables
    struct Dep { std::string line, to, via; double in; };
    std::vector<Dep> D;
    const Transport& t = *c_.transport;
    const int here = 0;
    std::map<int, std::pair<double, int>> first;   // bus -> when, to its furthest stop
    int n = 0;
    for (int to : bus_.destinations(here)) for (const BusLine::Next& q : bus_.mpBuses(here, to)) {
      auto f = first.find(q.bus);
      const double far = std::hypot(t.stops[size_t(to)].x - t.stops[size_t(here)].x, t.stops[size_t(to)].z - t.stops[size_t(here)].z);
      if (f == first.end()) first[q.bus] = {q.wait, to};
      else if (std::hypot(t.stops[size_t(f->second.second)].x - t.stops[size_t(here)].x, t.stops[size_t(f->second.second)].z - t.stops[size_t(here)].z) < far) f->second = {std::min(f->second.first, q.wait), to};
      (void)n;
    }
    for (const auto& [b, q] : first) D.push_back({std::to_string(b), t.stops[size_t(q.second)].name, "", q.first});
    std::sort(D.begin(), D.end(), [](const Dep& a, const Dep& b) { return a.in < b.in; });
    if (D.size() > 4) D.resize(4);
    // (the Legacy Express from the village: the nearest of its stations, both ways round)
    const auto& S = t.express.stations;
    int st = -1; double best = 1e18;
    for (size_t i = 0; i < S.size(); i++) if (const double d = std::hypot(S[i].pos.x, S[i].pos.z); d < best) { best = d; st = int(i); }
    if (st >= 0 && S.size() > 2) for (int way : {1, -1}) {
      const int to = int((size_t(st) + S.size() + size_t(way * int(S.size() / 3))) % S.size());
      double left = 0;
      const double in = express_.nextTrain(st, to, left);
      if (in >= 0) D.push_back({"LX", S[size_t(to)].name, "Legacy Express", in});
    }
    std::sort(D.begin(), D.end(), [](const Dep& a, const Dep& b) { return a.in < b.in; });
    if (kind == "board") {
      w = 1360; h = int(1360 / aspect);
      if (D.size() > 6) D.resize(6);
      for (const Dep& d : D) key += d.line + d.to + mins(d.in);
      paint = [=, &F] {
        Canvas2D g(w, h, &F);
        const float X = float(w), Y = float(h);
        g.fillStyle("#0e1628"); g.fillRect(0, 0, X, Y);
        g.fillStyle("#f7c720"); g.fillRect(0, 0, X, Y * 0.2f);
        put(g, "Departures", X * 0.018f, Y * 0.158f, Y * 0.17f, X * 0.5f, "#12161e", "left", "700 "); put(g, "Legacy Village  " + now, X * 0.982f, Y * 0.158f, Y * 0.17f, X * 0.45f, "#12161e", "right", "700 ");
        const float hy = Y * 0.275f;
        put(g, "Line", X * 0.022f, hy, Y * 0.062f, X, "#8898b2", "left", "500 "); put(g, "To", X * 0.12f, hy, Y * 0.062f, X, "#8898b2", "left", "500 "); put(g, "Leaves", X * 0.978f, hy, Y * 0.062f, X, "#8898b2", "right", "500 ");
        const float y0 = Y * 0.295f, s = (Y - y0) / 6;
        for (size_t k = 0; k < D.size(); k++) {
          const float y = y0 + s * float(k), b = y + s * 0.76f;
          if (k % 2 == 0) { g.fillStyle("#152033"); g.fillRect(0, y, X, s); }
          const bool train = D[k].line == "LX";
          put(g, D[k].line, X * 0.022f, b, s * 0.80f, X * 0.09f, train ? "#ff7a6e" : "#ffd648", "left", "700 ");
          const float e = put(g, D[k].to, X * 0.12f, b, s * 0.80f, X * 0.50f, "#ffffff");
          if (train) put(g, D[k].via, X * 0.14f + e, b, s * 0.52f, X * 0.2f, "#8898b2", "left", "500 ");
          const std::string in = mins(D[k].in);
          put(g, in, X * 0.978f, b, s * 0.80f, X * 0.16f, in == "now" ? "#4be08a" : "#ffffff", "right", "700 ");
        }
        return upright(g);
      };
    } else {
      w = 520; h = int(520 / aspect);
      std::vector<Item> R;
      for (const Dep& d : D) { if (R.size() < 7) R.push_back({d.line == "LX" ? RED : AMBER, d.to, mins(d.in)}); key += d.to + mins(d.in); }
      paint = [=, &F] { return list(F, w, h, "Bus and train", now + " \xC2\xB7 Legacy Village", "#c08a00", R); };
    }
  } else if (kind == "wall") {   // ---- the Autohaus's wall: the cars for sale, one after the other
    if (!c_.data) return;
    const auto& C = c_.data->autohaus.cars;
    if (C.empty()) return;
    const size_t k = size_t(t_ / 7) % C.size();
    w = 1024; h = int(1024 / aspect);
    const std::string id = C[k].id, label = C[k].label, price = "$" + grouped(C[k].price);
    key = "wall" + std::to_string(k);
    paint = [=, &F] {
      Canvas2D g(w, h, &F);
      const float X = float(w), Y = float(h);
      g.fillGradient(false, 0, 0, 0, 0, Y, 0, {{0.f, Canvas2D::parseColor("#2c3542")}, {0.62f, Canvas2D::parseColor("#141a22")}, {0.63f, Canvas2D::parseColor("#0b0f15")}, {1.f, Canvas2D::parseColor("#171e28")}});
      g.fillRect(0, 0, X, Y);
      std::vector<uint8_t> out;
      const Sheet& s = cars();
      const std::string sp = id + "_d";
      put(g, label, X * 0.045f, Y * 0.155f, Y * 0.13f, X * 0.90f, "#ffffff", "left", "700 ");
      put(g, price, X * 0.955f, Y * 0.93f, Y * 0.115f, X * 0.45f, "#ffffff", "right", "700 ");
      put(g, "In this showroom", X * 0.045f, Y * 0.93f, Y * 0.075f, X * 0.45f, "#aeb9c8", "left", "500 ");
      g.fillStyle(RED); g.fillRect(X * 0.045f, Y * 0.19f, X * 0.07f, Y * 0.014f);
      out = g.pixels();
      if (s.w && s.at.is_object() && s.at.contains("sprites") && s.at["sprites"].contains(sp)) {   // (its picture, over the ground)
        const auto& r = s.at["sprites"][sp];
        const int sx = r[1], sy = r[2], sw = r[3], sh = r[4];
        const float f = std::min(X * 0.80f / float(sw), Y * 0.60f / float(sh)), dw = float(sw) * f, dh = float(sh) * f, dx = (X - dw) / 2, dy = Y * 0.80f - dh;
        for (int y = std::max(0, int(dy)); y < std::min(h, int(dy + dh)); y++) for (int x = std::max(0, int(dx)); x < std::min(w, int(dx + dw)); x++) {
          const float u = (float(x) + 0.5f - dx) / f - 0.5f, q = (float(y) + 0.5f - dy) / f - 0.5f;
          const int x0 = std::clamp(int(std::floor(u)), 0, sw - 1), y0 = std::clamp(int(std::floor(q)), 0, sh - 1), x1 = std::min(sw - 1, x0 + 1), y1 = std::min(sh - 1, y0 + 1);
          const float a = std::clamp(u - float(x0), 0.f, 1.f), b = std::clamp(q - float(y0), 0.f, 1.f);
          float c[4] = {0, 0, 0, 0};
          const std::pair<std::pair<int, int>, float> P[4] = {{{x0, y0}, (1 - a) * (1 - b)}, {{x1, y0}, a * (1 - b)}, {{x0, y1}, (1 - a) * b}, {{x1, y1}, a * b}};
          for (const auto& [at, m] : P) { const uint8_t* p2 = &s.px[(size_t(sy + at.second) * size_t(s.w) + size_t(sx + at.first)) * 4]; const float al = float(p2[3]) * m / 255; for (int z = 0; z < 3; z++) c[z] += float(p2[z]) * al; c[3] += al; }
          uint8_t* d = &out[(size_t(y) * size_t(w) + size_t(x)) * 4];
          for (int z = 0; z < 3; z++) d[z] = uint8_t(std::clamp(c[z] + float(d[z]) * (1 - c[3]), 0.f, 255.f));
        }
      }
      std::vector<uint8_t> flip(out.size());
      const size_t row = size_t(w) * 4;
      for (int y = 0; y < h; y++) std::memcpy(&flip[size_t(y) * row], &out[size_t(h - 1 - y) * row], row);
      return flip;
    };
  } else if (kind == "garage") {   // (the Werkstatt: the car in its box, what it costs; nobody there: the price list)
    const Werkstatt::Board b = garage ? garage->board() : Werkstatt::Board{};
    const bool small = arg(0) == "1";
    w = small ? 384 : 1024; h = int(float(w) / aspect);
    const int done = int(b.done * 20) * 5;
    key += b.car + "|" + std::to_string(b.damage) + "|" + std::to_string(done);
    const std::string fee = b.fee ? c_.money(b.fee) : std::string("free");
    std::vector<std::pair<std::string, std::string>> prices;
    for (int d : {10, 25, 50, 100}) prices.push_back({std::to_string(d) + " % damage", c_.money(repairCost(d / 100.0))});
    paint = [=, &F] {
      Canvas2D g(w, h, &F);
      const float X = float(w), Y = float(h);
      g.fillStyle("#0e141b"); g.fillRect(0, 0, X, Y);
      const char* col = b.done > 0 ? AMBER : b.damage > 60 ? RED : b.damage > 0 ? AMBER : GREEN;
      if (small) {
        put(g, b.car.empty() ? now : std::to_string(b.damage) + " %", X * 0.5f, Y * 0.62f, Y * 0.50f, X * 0.9f, b.car.empty() ? "#8fa0b5" : "#ffffff", "center", "700 ");
        put(g, b.car.empty() ? "No car in the box" : b.done > 0 ? "Repair running" : "Damage", X * 0.5f, Y * 0.88f, Y * 0.17f, X * 0.9f, "#8fa0b5", "center", "500 ");
        g.fillStyle(b.car.empty() ? "#2b3644" : col); g.fillRect(0, 0, X, Y * 0.05f);
        return upright(g);
      }
      g.fillStyle("#18583b"); g.fillRect(0, 0, X, Y * 0.17f);
      put(g, "Werkstatt", X * 0.04f, Y * 0.125f, Y * 0.12f, X * 0.6f, "#ffffff", "left", "italic 700 ");
      put(g, now, X * 0.96f, Y * 0.122f, Y * 0.10f, X * 0.3f, "#ffffff", "right", "600 ");
      if (b.car.empty()) {
        const float st = Y * 0.15f;
        for (size_t i = 0; i < prices.size(); i++) {
          const float y = Y * 0.30f + st * float(i);
          put(g, prices[i].first, X * 0.04f, y, Y * 0.11f, X * 0.55f, "#dfe6ee", "left", "500 ");
          put(g, prices[i].second, X * 0.96f, y, Y * 0.115f, X * 0.35f, "#ffffff", "right", "700 ");
          g.fillStyle("#27323f"); g.fillRect(X * 0.04f, y + st * 0.27f, X * 0.92f, 2);
        }
        put(g, "Park in the yellow box", X * 0.04f, Y * 0.93f, Y * 0.085f, X * 0.92f, "#f0c22b", "left", "600 ");
      } else {
        put(g, b.car, X * 0.04f, Y * 0.36f, Y * 0.145f, X * 0.92f, "#ffffff", "left", "700 ");
        const float part = b.done > 0 ? float(b.done) : float(b.damage) / 100.f;
        put(g, b.done > 0 ? "Repair running" : b.damage > 0 ? "Damage" : "Nothing to repair", X * 0.04f, Y * 0.55f, Y * 0.095f, X * 0.6f, "#aebaca", "left", "500 ");
        if (b.done > 0 || b.damage > 0) put(g, std::to_string(b.done > 0 ? done : b.damage) + " %", X * 0.96f, Y * 0.55f, Y * 0.12f, X * 0.3f, "#ffffff", "right", "700 ");
        g.fillStyle("#27323f"); g.fillRect(X * 0.04f, Y * 0.61f, X * 0.92f, Y * 0.055f);
        g.fillStyle(col); g.fillRect(X * 0.04f, Y * 0.61f, X * 0.92f * (b.damage > 0 || b.done > 0 ? part : 1.f), Y * 0.055f);
        if (b.done <= 0 && b.damage > 0) { put(g, "Repair", X * 0.04f, Y * 0.89f, Y * 0.13f, X * 0.5f, "#ffffff", "left", "600 "); put(g, fee, X * 0.96f, Y * 0.89f, Y * 0.17f, X * 0.5f, "#ffffff", "right", "700 "); }
      }
      return upright(g);
    };
  } else if (kind == "till") {
    w = 256; h = int(256 / aspect);
    paint = [=, &F] { Canvas2D g(w, h, &F); const float X = float(w), Y = float(h); g.fillStyle("#0b1626"); g.fillRect(0, 0, X, Y); put(g, "LEGACY 1450", X * 0.5f, Y * 0.25f, Y * 0.2f, X * 0.9f, "#9fb3d6", "center"); put(g, now, X * 0.5f, Y * 0.68f, Y * 0.42f, X * 0.9f, "#ffffff", "center", "700 "); put(g, "Till open", X * 0.5f, Y * 0.92f, Y * 0.18f, X * 0.9f, "#4be08a", "center"); return upright(g); };
  } else return;

  if (p.live.show(*c_.dev, key, w, h, paint)) {
    if (!p.quad) {
      Geo q;
      for (const vec2& c : {vec2(-0.5f, -0.5f), vec2(0.5f, -0.5f), vec2(0.5f, 0.5f), vec2(-0.5f, 0.5f)}) { q.pos.push_back(vec3(c, 0)); q.nor.push_back(vec3(0, 0, 1)); q.uv.push_back(c + 0.5f); }
      q.idx = {0, 1, 2, 0, 2, 3};
      Material m;
      m.name = "live_screen"; m.shading = 7; m.roughness = 0.35f; m.metallic = 0; m.baseColor = vec4(1); m.emissive = vec3(0.85f); m.emissiveNight = vec2(1, 0);
      m.baseTex = p.live.texture();
      p.quad = buildModel(*c_.dev, {{std::move(q), m}}, "live_screen", false);
    }
    for (Material& m : p.quad->materials) m.baseTex = m.emissiveTex = p.live.texture();
  }
}

void LiveScreens::update(double dt, const dvec3& cam) {
  t_ += dt;
  int begun = 0;
  if (inside) rooms(*inside);
  for (const std::vector<ScreenSpot>* all : std::initializer_list<const std::vector<ScreenSpot>*>{&own_, &screenSpots(), &room_spots_}) for (const ScreenSpot& s : *all) {
    if (glm::length(dvec3(s.at[3]) - cam) > s.from) continue;
    Pic& p = pics_[s.what];
    if (p.next > t_ || begun > 1) continue;
    p.next = t_ + (p.quad ? 0.5 : 0.05);
    show(s.what, p, s.w / s.h);
    begun++;
  }
}

void LiveScreens::submit(Renderer& r, const dvec3& cam) const {
  for (const std::vector<ScreenSpot>* all : std::initializer_list<const std::vector<ScreenSpot>*>{&own_, &screenSpots(), &room_spots_}) for (const ScreenSpot& s : *all) {
    const dvec3 o(s.at[3]), to = cam - o;
    if (glm::length(to) > s.from * 1.5 || glm::dot(to, dvec3(s.at[2])) < 0) continue;
    const auto p = pics_.find(s.what);
    if (p == pics_.end() || !p->second.quad) continue;
    glm::dmat4 M = s.at; M[3] = glm::dvec4(0, 0, 0, 1);
    r.submitModel(*p->second.quad, o, mat4(glm::scale(M, dvec3(s.w, s.h, 1))), nullptr, false);
  }
}

} // namespace sl
