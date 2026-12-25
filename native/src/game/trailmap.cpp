#include "game/trailmap.h"
#include "core/assets_path.h"
#include "core/jobs.h"
#include "core/log.h"
#include "core/prompts.h"
#include "game/play_data.h"
#include "game/ui_widgets.h"
#include "platform/platform.h"
#include "world/lifts.h"
#include "world/transport.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <unordered_map>

namespace sl {
using namespace ui_color;

namespace {
constexpr double MIN_S = 0.028, MAX_S = 1.6;   // trailmap.js zoom range (CSS px per m)
constexpr float PIf = 3.14159265f;
const uint32_t PISTE_COLORS[4] = {0x2fa35c, 0x2b6fe0, 0xe0342b, 0x15181d};   // (ui_widgets.h runSign)
const uint32_t PISTE_INKS[4] = {0x1a7a40, 0x1c55bd, 0xb8221b, 0x15181d};     // (their names: darker, small type on white)
const char* GRADES[4] = {"Easy", "Intermediate", "Difficult", "Expert"};
const uint32_t C_BLUE = 0x1546c8, C_NAVY = 0x15214a, C_RED = 0xe2231a, C_PARK = 0xff7a1a, C_GOLD = 0xe7a500, C_EXPRESS = 0x6a22c9, C_ROUTE = 0xffd02e;
struct Level { double tile, from, contour; };
const Level LEVELS[3] = {{2048, 0, 250}, {512, 0.1, 50}, {128, 0.42, 25}};
constexpr int TPX = 64;
constexpr size_t MAX_TILES = 1400;
struct LayerDef { const char* id; const char* name; uint32_t col; };
const LayerDef LAYERS[7] = {{"pistes", "Runs & lifts", 0x2f7bff}, {"races", "Races", 0xe23b3b}, {"roads", "Roads & car parks", 0x6f7788},
                            {"transit", "Buses & train", C_EXPRESS}, {"places", "Places", 0x1f5fd6}, {"jobs", "Jobs", 0x7a4a22}, {"mine", "Mine", C_GOLD}};
enum { L_PISTES, L_RACES, L_ROADS, L_TRANSIT, L_PLACES, L_JOBS, L_MINE };

double clampedStep(double e0, double e1, double v) { const double t = std::clamp((v - e0) / (e1 - e0), 0.0, 1.0); return t * t * (3 - 2 * t); }
double fadeIn(double s, double from) { return std::clamp((s - from * 0.75) / (from * 0.25), 0.0, 1.0); }
double segDist(double px, double pz, double ax, double az, double bx, double bz) {
  double dx = bx - ax, dz = bz - az, l = dx * dx + dz * dz, t = l > 0 ? std::clamp(((px - ax) * dx + (pz - az) * dz) / l, 0.0, 1.0) : 0;
  return std::hypot(px - ax - dx * t, pz - az - dz * t);
}
std::string fmtLen(double m) {
  char b[32];
  if (m >= 1000) std::snprintf(b, sizeof b, "%.1f km", m / 1000); else std::snprintf(b, sizeof b, "%d m", int(std::lround(m / 10)) * 10);
  return b;
}
std::string fmtInt(long v) {
  std::string s = std::to_string(v < 0 ? -v : v), o;
  for (size_t i = 0; i < s.size(); i++) { if (i && (s.size() - i) % 3 == 0) o += ','; o += s[i]; }
  return (v < 0 ? "-" : "") + o;
}
using uiw::upper;
std::string stripParen(const std::string& s) { size_t p = s.find(" ("); return p == std::string::npos ? s : s.substr(0, p); }
const char* DOT = " \xC2\xB7 ";

enum class Ico { Lot, Depot, Bus, Train, Hut, Shop, Car, Garage, Police, Med, Heli, PoliceHeli, Drop, Board, Job, Secret, Chalet, ChaletV, MyCar, Impound, MyHeli, Dot };
struct IcoDef { uint32_t fill; bool round; };
const IcoDef ICO[] = {{C_BLUE, false}, {0xc99400, false}, {C_BLUE, false}, {C_RED, false}, {0xb8452a, false}, {0x1f5fd6, false}, {0x1f5fd6, false}, {0x1f5fd6, false},
                      {0x1f3fa8, false}, {C_RED, false}, {C_RED, true}, {0x1f3fa8, true}, {C_RED, true}, {0x7a4a22, false}, {C_GOLD, true}, {0xc98a00, true},
                      {C_GOLD, false}, {0x8a3a12, false}, {C_GOLD, false}, {0x6f7788, false}, {C_GOLD, false}, {C_RED, true}};

/// the canvas px in drawable px: the screen's own, growing with the window like the HUD (a 4K desktop at 100 %)
float mapScale(const Ui& ui) { return std::max(ui.dpr(), 0.95f * uiw::hudU(ui)); }

struct Tip { std::string title; std::vector<std::string> lines; int diff = -1, number = 0; };   // (diff: a run, with its sign)
struct Box { float x0, y0, x1, y1; };
struct Cand { float dx, dy; int align; float ang; bool hasAng; };   // align: 0 left, 1 center, 2 right
Cand C(float dx, float dy, int align) { return Cand{dx, dy, align, 0, false}; }
Cand CA(float dx, float dy, float ang) { return Cand{dx, dy, 1, ang, true}; }
struct Card { std::string title, more; std::vector<std::pair<std::string, uint32_t>> sub; uint32_t color = C_BLUE; bool hot = false; };
struct LabelOpt {
  float size = 14; int weight = 700; uint32_t color = C_NAVY; float prio = 5; float alpha = 1; bool force = false; bool hasAlpha = false;
  int plate = 0; float dir = 0;   // plate: a lift's name on its line (1 dark, 2 white); dir: +1 / -1 an arrow at its right / left end
};
struct Label {
  std::string text;
  float x = 0, y = 0;
  LabelOpt o;
  std::vector<Cand> cands;
  bool isCard = false;
  Card card;
  std::function<std::vector<Cand>(float, float)> candFn;
  std::function<void(const Box&)> onPlace;
};
struct Spot {
  float x = 0, y = 0, r = 0;
  double wx = 0, wz = 0;
  std::string label;
  Tip tip;
  std::function<Tip()> tipFn;
  std::vector<std::string> more;
  std::string race, station;
  bool hasBox = false;
  Box box{};
};
struct Icon {
  float x = 0, y = 0, r = 9, prio = 5, alpha = 1;
  Ico kind = Ico::Dot;
  std::function<void()> draw;
  double wx = 0, wz = 0;
  std::string label;
  Tip tip;
  std::function<Tip()> tipFn;
  std::string lab;
  LabelOpt labo;
  bool hasBox = false;
  Box box{};
  std::string race, station;
  std::vector<std::string> more;
};
} // namespace

struct TrailMap::Impl {
  // ---------------------------------------------------------------- data
  struct Piste { std::string name; int diff = 1, number = 0; bool lane = false; std::vector<dvec2> pts; dvec2 lo{0}, hi{0}; };
  struct Lift { std::string name; bool gondola = true; dvec2 bottom{0}, top{0}; bool hasMid = false; dvec2 mid{0}; std::string midName, topName, bottomName; int price = 0; double L = 1, midU = 0, speed = 6; bool drag = false; };
  struct RoadM { std::string name, what; int kind = 0; double length = 0; std::vector<dvec2> pts; dvec2 lo{0}, hi{0}; };
  struct RoadLabel { std::string name; double length = 0; bool scenic = false, minor = false; std::vector<dvec3> pts; };
  struct TunnelM { std::string name, road; double length = 0; std::vector<dvec2> pts; glm::dvec4 ends[2]; };
  struct Ring { double x, z, R; std::string name; };
  struct LotM { double x, z, hw, hd, ux, uz, vx, vz; std::string name, size; bool depot; };
  struct Peak { std::string id, name; double x, z, h; };
  struct Hut { std::string name, label; double x, z; };
  struct RailPt { double x, z; bool tunnel; };
  struct StationM { std::string id, name, course; double x, z, bx, bz; };
  struct RaceM { std::string id, name, diff, stop; uint32_t color; bool bus; int reward, rewardMax, drop; double length; dvec2 start, finish; std::vector<dvec2> pts; };
  struct Svc { double x, z; std::string label, what; Ico kind; };
  std::vector<Piste> pistes;
  std::vector<int> pisteOrder;   // by difficulty
  std::vector<Lift> lifts;
  std::vector<RoadM> roads;
  std::vector<RoadLabel> roadLabels;
  std::vector<TunnelM> tunnels;
  std::vector<Ring> rings;
  std::vector<LotM> lots;
  std::vector<Peak> peaks;
  std::vector<Hut> huts;
  std::vector<dvec2> village, parkLine, parkFeatures, chaletRoad;
  std::vector<dvec2> villageArea;   // (the native village: its built-up area, a convex outline round the buildings)
  std::string parkName = "Legacy Park";
  double parkHalf = 17;
  bool hasPark = false, hasParkDrop = false;
  dvec2 parkDrop{0};
  std::vector<Marker> drops;
  bool hasChaletV = false;
  dvec2 chaletV{0};
  int chaletCount = 18;
  glm::dvec4 roadBox{1e18, 1e18, -1e18, -1e18};
  std::vector<RailPt> express, railway;
  std::string expressName = "Legacy Express", railName = "Wolkenspitzbahn";
  std::vector<StationM> expressStops, railStops;
  struct Stop { std::string name; double x, z; };
  std::vector<Stop> busStops;
  std::vector<RaceM> races;
  std::vector<Svc> services;
  std::vector<Marker> boards;
  dvec2 helipad{92, -128};
  bool hasHelipad = false;
  const PlayData* play = nullptr;
  const Transport* transport = nullptr;
  Travel tv;
  bool tvOpen = false;
  int tvFi = 0;
  float tvScroll = 0;
  double tvOpenT = 0;
  const World* world = nullptr;
  JobSystem* jobs = nullptr;
  gfx::Device* dev = nullptr;

  // ---------------------------------------------------------------- relief tiles
  struct Tile { gfx::Texture tex; double born = 0, used = 0; };
  struct TileJob { int li = 0, tx = 0, tz = 0; std::vector<uint8_t> px; std::atomic<bool> done{false}; };
  std::map<std::tuple<int, int, int>, Tile> tiles;
  std::vector<std::shared_ptr<TileJob>> pending;
  int missing = 1;

  // ---------------------------------------------------------------- view + state
  double vx = 0, vz = 0, vs = 0.2, minS = MIN_S;
  bool opened = false;
  bool layers[7] = {true, true, true, true, true, true, true};
  bool legendOpen = false;
  float legendScroll = 0;
  double now = 0, openT = 0, lastClickT = -10;
  vec2 lastClickAt{-100};
  bool dragging = false;
  vec2 dragStart{0}, dragLast{0}, fling{0};
  float dragMoved = 0;
  double zoomGoal = 0;           // the zoom it is on its way to (0: there), about the canvas point zoomAbout
  vec2 zoomAbout{0};
  bool gliding = false;
  dvec2 glide{0};                // the centre it is on its way to
  std::string hotRace, hotStation, hotWay;
  std::string where;
  // the frame
  Ui* ui = nullptr;
  float d = 1, u = 1;            // dpr, --u (drawable px)
  float ox = 0, oy = 0;          // the canvas's top-left (drawable px)
  float W = 10, H = 10;          // the canvas (CSS px)
  std::vector<Box> boxes, panels;   // (what labels keep clear of; panels: the glass over the map)
  std::vector<Box> cover;           // the glass your own marker may lie under
  Box rim{30, 30, 40, 40};          // the part of the canvas free of it, for the arrow to a place out of sight
  std::vector<Label> queue;
  struct Seen { size_t cand = 0; float k = 0; int frame = 0; };
  std::unordered_map<std::string, Seen> seen;   // the labels fade in where they turn up
  int frameNo = 0;
  float frameDt = 0;
  std::vector<Spot> spots, dynSpots;
  std::vector<Icon> icons;
  struct Pin { float x, cy, r; uint32_t col; };
  std::unordered_map<std::string, Pin> pins;
  Live mk;
  int drawn = 0;
  TrailMap* owner = nullptr;

  // ---- canvas helpers (CSS px on the canvas -> drawable px)
  float X(double x) const { return float((x - vx) * vs + W / 2); }
  float Z(double z) const { return float((z - vz) * vs + H / 2); }
  vec2 P(float x, float y) const { return vec2(ox + x * d, oy + y * d); }
  bool inView(float x, float y, float m = 40) const { return x > -m && y > -m && x < W + m && y < H + m; }
  void reserve(float x, float y, float r) { boxes.push_back({x - r, y - r, x + r, y + r}); }
  bool boxVisible(const dvec2& lo, const dvec2& hi, float m = 60) const { return X(hi.x) > -m && X(lo.x) < W + m && Z(hi.y) > -m && Z(lo.y) < H + m; }
  /// trailmap.js path(): the polyline on the canvas, dense stretches thinned
  std::vector<vec2> path(const std::vector<dvec2>& pts) const {
    std::vector<vec2> o;
    o.reserve(pts.size());
    vec2 last(0);
    for (size_t i = 0; i < pts.size(); i++) {
      vec2 q(X(pts[i].x), Z(pts[i].y));
      if (!o.empty() && i + 1 < pts.size() && std::fabs(q.x - last.x) + std::fabs(q.y - last.y) < 1.5f) continue;
      o.push_back(q);
      last = q;
    }
    return o;
  }
  bool segVisible(vec2 a, vec2 b, float m) const { return !(std::max(a.x, b.x) < -m || std::min(a.x, b.x) > W + m || std::max(a.y, b.y) < -m || std::min(a.y, b.y) > H + m); }
  void stroke(const std::vector<vec2>& p, float w, const vec4& c) {
    for (size_t i = 1; i < p.size(); i++) if (segVisible(p[i - 1], p[i], w)) ui->capsule(P(p[i - 1].x, p[i - 1].y), P(p[i].x, p[i].y), w * d, c);
    drawn++;
  }
  void dash(const std::vector<vec2>& p, float w, const vec4& c, float on, float off, bool round = false) {
    // (the dash pattern runs along the whole path, so the off-screen part still counts; long paths are clipped first)
    std::vector<vec2> q;
    q.reserve(p.size());
    for (const vec2& v : p) q.push_back(P(v.x, v.y));
    ui->dashPath(q, w * d, c, on * d, off * d, round);
    drawn++;
  }
  void line(float ax, float ay, float bx, float by, float w, const vec4& c, bool round = true) { ui->capsule(P(ax, ay), P(bx, by), w * d, c, round); }
  void fillRect(float x, float y, float w, float h, const vec4& c) { ui->rect(ox + x * d, oy + y * d, w * d, h * d, c); }
  void strokeRect(float x, float y, float w, float h, float lw, const vec4& c) { ui->roundRectStroke(ox + (x - lw / 2) * d, oy + (y - lw / 2) * d, (w + lw) * d, (h + lw) * d, 0, lw * d, c); }
  void disc(float x, float y, float r, const vec4& c) { vec2 p = P(x, y); ui->circle(p.x, p.y, r * d, c); }
  void ringS(float x, float y, float r, float lw, const vec4& c) { vec2 p = P(x, y); ui->ring(p.x, p.y, (r + lw / 2) * d, lw * d, c); }
  void polyF(std::initializer_list<vec2> pts, const vec4& c) { std::vector<vec2> q; for (const vec2& v : pts) q.push_back(P(v.x, v.y)); ui->polyAA(q, c); }
  void polyS(std::initializer_list<vec2> pts, float lw, const vec4& c) { std::vector<vec2> q; for (const vec2& v : pts) q.push_back(P(v.x, v.y)); ui->strokePath(q, lw * d, c, true); }
  UiFont fontOf(int weight) const { return weight >= 700 ? UiFont::CondItalic : UiFont::CondSemiItalic; }
  float measure(const std::string& s, float size, UiFont f) const { return ui->textWidth(s, size * d, f) / d; }
  /// canvas fillText with textBaseline middle (y = the em box's middle); align 0 left, 1 center, 2 right
  void text(const std::string& s, float x, float y, float size, UiFont f, const vec4& c, int align = 0, const vec4& halo = vec4(0), float haloR = 0) {
    vec2 p = P(x, y);
    float fs = size * d;
    UiAlign al = align == 1 ? UiAlign::Center : align == 2 ? UiAlign::Right : UiAlign::Left;
    float yt = p.y - ui->lineHeight(fs, f) * 0.5f;
    if (halo.w > 0) ui->textHalo(p.x, yt, fs, f, c, halo, haloR * d, s, al);
    else ui->text(p.x, yt, fs, f, c, s, al);
  }

  // ---------------------------------------------------------------- icons (trailmap.js mapIcon)
  void mapIcon(Ico kind, float x, float y, float r, float alpha = 1) {
    const IcoDef& I = ICO[size_t(kind)];
    vec2 c = P(x, y);
    float R = r * d, rad = I.round ? R : R * 0.36f;
    const vec4 fill = hex(I.fill, alpha), wh = a(white, alpha);
    ui->boxShadow(c.x - R, c.y - R, 2 * R, 2 * R, rad, 0, 1 * d, 3 * d, hex(0x08143c, 0.35f * alpha));
    ui->roundRect(c.x - R - d, c.y - R - d, 2 * R + 2 * d, 2 * R + 2 * d, rad + d, wh);
    ui->roundRect(c.x - R + d, c.y - R + d, 2 * R - 2 * d, 2 * R - 2 * d, std::max(0.f, rad - d), fill);
    const float k = r / 9 * d;
    auto G = [&](float gx, float gy) { return vec2(c.x + gx * k, c.y + gy * k); };
    auto rect = [&](float gx, float gy, float gw, float gh, const vec4& col) { ui->rect(c.x + gx * k, c.y + gy * k, gw * k, gh * k, col); };
    auto ln = [&](float ax, float ay, float bx, float by, float lw) { ui->capsule(G(ax, ay), G(bx, by), lw * k, wh); };
    auto txt = [&](const char* t, float px, UiFont f) { float fs = px * k; ui->text(c.x, c.y + 0.7f * k - ui->lineHeight(fs, f) * 0.5f, fs, f, wh, t, UiAlign::Center); };
    auto house = [&]() { ui->polyAA({G(0, -6.5f), G(6.5f, -0.5f), G(6.5f, 5.5f), G(-6.5f, 5.5f), G(-6.5f, -0.5f)}, wh); };
    auto car = [&]() {
      ui->roundRect(c.x - 6 * k, c.y - 1 * k, 12 * k, 4.2f * k, 1.5f * k, wh);
      ui->polyAA({G(-3.5f, -1), G(-2, -4.8f), G(2.5f, -4.8f), G(4, -1)}, wh);
      for (float wx : {-3.5f, 3.5f}) ui->circle(c.x + wx * k, c.y + 3.3f * k, 1.6f * k, fill);
    };
    switch (kind) {
      case Ico::Lot: txt("P", 12.5f, UiFont::BodyHeavy); break;
      case Ico::Depot: txt("B", 12.5f, UiFont::BodyHeavy); break;
      case Ico::Bus: txt("BUS", 6.8f, UiFont::BodyHeavy); break;
      case Ico::Train:
        ui->roundRectStroke(c.x - 5.4f * k, c.y - 6.9f * k, 10.8f * k, 11.8f * k, 3.1f * k, 1.8f * k, wh);
        rect(-4.5f, -1.5f, 9, 1.6f, wh);
        ln(-3, 4, -5, 7, 1.8f); ln(3, 4, 5, 7, 1.8f);
        break;
      case Ico::Hut: case Ico::Chalet: case Ico::ChaletV: house(); break;
      case Ico::Shop: ln(-5, 5.5f, 3, -5.5f, 2.2f); ln(-1.5f, 5.5f, 6, -5.5f, 2.2f); break;
      case Ico::Car: case Ico::MyCar: case Ico::Impound: car(); break;
      case Ico::Garage:
        ln(-4.5f, 4.5f, 2, -2, 2.6f);
        ui->arc(c.x + 3 * k, c.y - 3 * k, 3 * k, PIf * 0.95f, PIf * 2.55f, 2 * k, wh);
        break;
      case Ico::Police:
        for (float bx : {-5.f, -1.5f, 2.f}) rect(bx, -6, 2, 12, wh);
        rect(-6, -6, 12, 1.6f, wh); rect(-6, 4.4f, 12, 1.6f, wh);
        break;
      case Ico::Med: rect(-6, -2, 12, 4, wh); rect(-2, -6, 4, 12, wh); break;
      case Ico::Heli: case Ico::PoliceHeli: case Ico::MyHeli: txt("H", 13, UiFont::CondItalic); break;
      case Ico::Drop: ui->polyAA({G(0, -5), G(5.5f, 4), G(-5.5f, 4)}, wh); break;
      case Ico::Board:
        ui->roundRectStroke(c.x - 5.3f * k, c.y - 5.8f * k, 10.6f * k, 12.6f * k, 0.8f * k, 1.6f * k, wh);
        rect(-2.5f, -6.5f, 5, 2.5f, wh); rect(-2.5f, -1.5f, 5, 1.3f, wh); rect(-2.5f, 1.5f, 5, 1.3f, wh);
        break;
      case Ico::Job: txt("!", 13, UiFont::BodyHeavy); break;
      case Ico::Secret: ui->polyAA({G(0, -6), G(5, 0), G(0, 6), G(-5, 0)}, wh); break;
      case Ico::Dot: break;
    }
    drawn++;
  }
  /// a race badge: a pin in the race's colour with a white rim and a chequered flag, its tip on (x, y)
  float racePin(float x, float y, float r, uint32_t col) {
    float dd = r * 1.75f, cy = y - dd, f = std::acos(r / dd);
    std::vector<vec2> pts;
    const int N = 22;
    float a0 = PIf / 2 + f, a1 = PIf / 2 - f + 2 * PIf;
    for (int i = 0; i <= N; i++) { float t = a0 + (a1 - a0) * float(i) / N; pts.push_back(P(x + std::cos(t) * r, cy + std::sin(t) * r)); }
    pts.push_back(P(x, y));
    vec2 c = P(x, cy);
    ui->boxShadow(c.x - r * d, c.y - r * d, 2 * r * d, 2 * r * d, r * d, 0, 1.5f * d, 5 * d, hex(0x08143c, 0.4f));
    ui->strokePath(pts, std::max(2.f, r * 0.2f) * d + 2 * d, white, true);
    ui->poly(pts, hex(col));
    ui->circle(c.x, c.y, r * d, hex(col));
    ui->strokePath(pts, 1, hex(col), true);
    float px = x - r * 0.44f, top = cy - r * 0.5f, fw = r * 1.02f, fh = r * 0.64f, cw = fw / 3, ch = fh / 2;
    fillRect(px - 0.7f, top - 0.5f, 1.5f, r * 1.12f, white);
    for (int j = 0; j < 2; j++) for (int i = 0; i < 3; i++) if ((i + j) % 2 == 0) fillRect(px + 0.8f + float(i) * cw, top + float(j) * ch, cw, ch, white);
    strokeRect(px + 0.8f, top, fw, fh, 1, white);
    drawn++;
    return cy;
  }
  void finishMark(float x, float y, float q, uint32_t col) {
    float c = q / 3;
    fillRect(x - q / 2 - 2, y - q / 2 - 2, q + 4, q + 4, white);
    strokeRect(x - q / 2 - 2, y - q / 2 - 2, q + 4, q + 4, 1.2f, hex(col));
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) if ((i + j) % 2 == 0) fillRect(x - q / 2 + float(i) * c, y - q / 2 + float(j) * c, c, c, hex(0x161616));
    drawn++;
  }
  void expressStop(float x, float y, float r, bool big, float alpha = 1) {
    disc(x, y, r + 1.6f, a(white, alpha));
    ringS(x, y, r - 1.4f - 1.4f, 2.8f, hex(C_EXPRESS, alpha));
    if (big) disc(x, y, r * 0.38f, hex(C_EXPRESS, alpha));
    drawn++;
  }
  void clusterBadge(float x, float y, int n, float r = 7) {
    disc(x, y, r + 0.75f, white);
    disc(x, y, r - 0.75f, hex(C_NAVY));
    text("+" + std::to_string(n - 1), x, y + 0.5f, n > 9 ? 7.5f : 8.5f, UiFont::BodyHeavy, white, 1);
  }
  void pisteBadge(float x, float y, float r, uint32_t col, int num, float alpha = 1) {
    disc(x, y, r + 1, a(white, alpha));
    disc(x, y, r - 1, hex(col, alpha));
    text(std::to_string(num), x, y, r * (num > 9 ? 1.1f : 1.25f), UiFont::BodyBold, a(white, alpha), 1);
    drawn++;
  }
  /// you: a red arrow in a white halo; ang on the canvas (0 = +x)
  void arrow(float x, float y, float ang, float k = 1) {
    disc(x, y, 17 * k, a(white, 0.82f));
    ringS(x, y, 17 * k - 0.75f, 1.5f, hex(C_RED, 0.55f));
    float c = std::cos(ang), s = std::sin(ang);
    auto R = [&](float px, float py) { return vec2(x + (px * c - py * s) * k, y + (px * s + py * c) * k); };
    vec2 p0 = R(14, 0), p1 = R(-9, -10), p2 = R(-4, 0), p3 = R(-9, 10);
    vec2 sp = P(x, y);
    ui->boxShadow(sp.x - 8 * k * d, sp.y - 8 * k * d, 16 * k * d, 16 * k * d, 8 * k * d, 0, 1 * d, 4 * d, hex(0x08143c, 0.3f));
    polyS({p0, p1, p2, p3}, 2.5f * k, white);
    ui->tri(P(p0.x, p0.y), P(p1.x, p1.y), P(p2.x, p2.y), hex(C_RED));
    ui->tri(P(p0.x, p0.y), P(p2.x, p2.y), P(p3.x, p3.y), hex(C_RED));
    polyS({p0, p1, p2, p3}, 1 / d, hex(C_RED));
  }

  /// your place is off the map or under a panel: the arrow at the rim stands in
  bool youHidden(float x, float y) const {
    if (x < 12 || y < 12 || x > W - 12 || y > H - 12) return true;
    for (const Box& b : cover) if (x > b.x0 - 8 && x < b.x1 + 8 && y > b.y0 - 8 && y < b.y1 + 8) return rimX(x) != x || rimY(y) != y;
    return false;
  }
  float rimX(float x) const { return std::clamp(x, rim.x0, std::max(rim.x0, rim.x1)); }
  float rimY(float y) const { return std::clamp(y, rim.y0, std::max(rim.y0, rim.y1)); }
  float youUp(float y) const { return y > rim.y0 + 28 ? -1.f : 1.f; }   // (its plate above, below near the top bar)
  /// your place kept free of icons' names: the arrow and its plate
  void reserveYou(const dvec3& you) {
    const float x = X(you.x), y = Z(you.z);
    if (youHidden(x, y)) { reserve(rimX(x), rimY(y), 20); return; }
    reserve(x, y, 18);
    const float w = youPlateW(), up = youUp(y);
    boxes.push_back({x - w / 2 - 3, std::min(y + up * 22, y + up * 50), x + w / 2 + 3, std::max(y + up * 22, y + up * 50)});
  }
  float youPlateW() const { return measure("You are here", 12.5f, UiFont::BodyBold) + 20; }
  /// you: the arrow in its halo under a soft pulse, named; off the map an arrow at the edge and how far it is
  void drawYou(const dvec3& you, double heading) {
    const float x = X(you.x), y = Z(you.z);
    if (youHidden(x, y)) {
      const float ex = rimX(x), ey = rimY(y);
      const float ang = std::atan2(y - ey, x - ex), c = std::cos(ang), s = std::sin(ang);
      auto R = [&](float px, float py) { return vec2(ex + px * c - py * s, ey + px * s + py * c); };
      disc(ex, ey, 19, a(white, 0.9f));
      const vec2 p0 = R(13, 0), p1 = R(-8, -9), p2 = R(-3.5f, 0), p3 = R(-8, 9);
      ui->tri(P(p0.x, p0.y), P(p1.x, p1.y), P(p2.x, p2.y), hex(C_RED));
      ui->tri(P(p0.x, p0.y), P(p2.x, p2.y), P(p3.x, p3.y), hex(C_RED));
      return;
    }
    const float ph = float(std::fmod(now / 1.8, 1.0));
    ringS(x, y, 17 + ph * 22, 2, hex(C_RED, 0.5f * (1 - ph) * (1 - ph)));
    arrow(x, y, std::atan2(float(std::cos(heading)), float(std::sin(heading))));
    const float w = youPlateW(), h = 23, up = youUp(y), py = y + up * 37;
    const vec2 p = P(x, py);
    ui->boxShadow(p.x - w / 2 * d, p.y - h / 2 * d, w * d, h * d, h / 2 * d, 0, 2 * d, 7 * d, hex(0x08143c, 0.35f));
    ui->tri(P(x - 5, py - up * (h / 2 - 1)), P(x + 5, py - up * (h / 2 - 1)), P(x, py - up * (h / 2 + 5)), hex(C_RED));
    ui->roundRect(p.x - w / 2 * d, p.y - h / 2 * d, w * d, h * d, h / 2 * d, hex(C_RED));
    text("You are here", x, py, 12.5f, UiFont::BodyBold, white, 1);
  }
  /// the way to the mark (game/navguide.h), under the icons: a dark-edged line with dots running along it
  void drawWay() {
    if (!owner->mark.on || !owner->route || owner->route->size() < 2) return;
    const std::vector<vec2> p = path(*owner->route);
    stroke(p, 9.5f, white); stroke(p, 7.5f, hex(C_NAVY)); stroke(p, 4.6f, hex(C_ROUTE));
    float next = float(std::fmod(now * 26, 20.0)), done = 0;
    for (size_t i = 1; i < p.size(); i++) {
      const float l = glm::length(p[i] - p[i - 1]);
      if (l < 1e-3f) continue;
      const bool vis = segVisible(p[i - 1], p[i], 4);
      for (; next <= done + l; next += 20) if (vis) { const vec2 c = p[i - 1] + (p[i] - p[i - 1]) * ((next - done) / l); disc(c.x, c.y, 1.3f, hex(C_NAVY)); }
      done += l;
    }
  }

  // ---------------------------------------------------------------- spots, icons, labels
  void spot(float x, float y, float r, double wx, double wz, const std::string& label, Tip tip = {}, std::function<Tip()> tipFn = nullptr) {
    if (label.empty()) return;
    Spot s;
    s.x = x; s.y = y; s.r = r; s.wx = wx; s.wz = wz; s.label = label; s.tip = std::move(tip); s.tipFn = std::move(tipFn);
    spots.push_back(std::move(s));
  }
  void icon(Icon o) { if (o.alpha > 0.04f && inView(o.x, o.y, 20)) icons.push_back(std::move(o)); }
  std::vector<Cand> around(float r, float gap = 5) const { return {C(r + gap, 0, 0), C(-r - gap, 0, 2), C(0, -r - gap - 7, 1), C(0, r + gap + 7, 1)}; }
  void label(const std::string& t, float x, float y, const LabelOpt& o, std::vector<Cand> cands) {
    Label L;
    L.text = t; L.x = x; L.y = y; L.o = o; L.cands = std::move(cands);
    queue.push_back(std::move(L));
  }

  void placeIcons() {
    std::stable_sort(icons.begin(), icons.end(), [](const Icon& p, const Icon& q) { return p.prio < q.prio; });
    std::vector<size_t> placed;
    for (size_t i = 0; i < icons.size(); i++) {
      Icon& o = icons[i];
      Icon* host = nullptr;
      for (size_t pi : placed) { Icon& p = icons[pi]; if (std::hypot(p.x - o.x, p.y - o.y) < p.r + o.r + 1) { host = &p; break; } }
      if (host) { if (!o.label.empty()) host->more.push_back(o.label); continue; }
      placed.push_back(i);
      if (o.draw) { ui->pushAlpha(o.alpha); o.draw(); ui->popAlpha(); } else mapIcon(o.kind, o.x, o.y, o.r, o.alpha);
      if (o.hasBox) boxes.push_back(o.box); else reserve(o.x, o.y, o.r + 1);
      if (!o.lab.empty()) {
        LabelOpt lo = o.labo;
        if (!lo.hasAlpha) lo.alpha = o.alpha;
        label(o.lab, o.x, o.y, lo, around(o.r + 1, 4));
      }
    }
    for (size_t pi : placed) {
      Icon& p = icons[pi];
      if (!p.more.empty()) clusterBadge(p.x + p.r * 0.85f, p.y - p.r * 0.85f, int(p.more.size()) + 1);
      if (!p.label.empty()) {
        Spot s;
        s.x = p.x; s.y = p.y; s.r = p.r + 2; s.wx = p.wx; s.wz = p.wz; s.label = p.label; s.tip = p.tip; s.tipFn = p.tipFn; s.more = p.more; s.race = p.race; s.station = p.station;
        spots.push_back(std::move(s));
      }
    }
  }

  vec2 cardSize(const Card& c) const {
    float w = measure(c.title, 15, UiFont::CondItalic), sw = 0;
    for (const auto& [t, col] : c.sub) sw += measure(t, 12, UiFont::BodySemi);
    w = std::max(w, sw);
    if (!c.more.empty()) w = std::max(w, measure(c.more, 12, UiFont::BodyMed));
    return vec2(std::ceil(w) + 25, 22 + (c.sub.empty() ? 0.f : 16.f) + (c.more.empty() ? 0.f : 16.f));
  }
  void drawCard(const Card& c, float x, float y, float w, float h, float alpha) {
    vec2 p = P(x, y);
    ui->pushAlpha(alpha);
    ui->boxShadow(p.x, p.y, w * d, h * d, 6 * d, 0, 2 * d, 9 * d, hex(0x08143c, 0.28f));
    ui->roundRect(p.x, p.y, w * d, h * d, 6 * d, a(white, 0.97f));
    ui->roundRect(p.x + 5 * d, p.y + 5 * d, 3.5f * d, (h - 10) * d, 1.75f * d, hex(c.color));
    if (c.hot) ui->roundRectStroke(p.x - 1.5f * d, p.y - 1.5f * d, (w + 3) * d, (h + 3) * d, 7.5f * d, 2 * d, hex(c.color));
    text(c.title, x + 15, y + 11.5f, 15, UiFont::CondItalic, hex(C_NAVY));
    float sx = x + 15, ly = y + 28;
    for (const auto& [t, col] : c.sub) { text(t, sx, ly, 12, UiFont::BodySemi, hex(col)); sx += measure(t, 12, UiFont::BodySemi); }
    if (!c.sub.empty()) ly += 16;
    if (!c.more.empty()) text(c.more, x + 15, ly, 12, UiFont::BodyMed, hex(0x4a5a85));
    ui->popAlpha();
    drawn++;
  }
  /// a lift's name on its line: the plate, the name, the way up
  void drawPlate(const Label& L, float w, float h, float x, float y, float ang, float alpha) {
    const vec2 p = P(x, y);
    const bool dark = L.o.plate == 1;
    const vec4 ink = dark ? a(white, alpha) : hex(C_NAVY, alpha);
    ui->pushRotate(p.x, p.y, ang);
    ui->roundRect(p.x - w / 2 * d - 1.5f * d, p.y - h / 2 * d - 1.5f * d, (w + 3) * d, (h + 3) * d, (h / 2 + 1.5f) * d, dark ? a(white, 0.95f * alpha) : hex(C_NAVY, alpha));
    ui->roundRect(p.x - w / 2 * d, p.y - h / 2 * d, w * d, h * d, h / 2 * d, dark ? hex(C_NAVY, alpha) : a(white, alpha));
    const float shift = L.o.dir * 5.5f;
    text(L.text, x - shift, y, L.o.size, UiFont::BodyBold, ink, 1);
    if (L.o.dir != 0) {
      const float ax = p.x + L.o.dir * (w / 2 - 6.5f) * d, k = 3.6f * d * L.o.dir;
      ui->polyAA({vec2(ax + k, p.y), vec2(ax - k * 0.8f, p.y - 3.6f * d), vec2(ax - k * 0.8f, p.y + 3.6f * d)}, ink);
    }
    ui->popTransform();
  }

  void placeLabels() {
    auto hit = [&](const Box& b) { for (const Box& q : boxes) if (q.x0 < b.x1 && q.x1 > b.x0 && q.y0 < b.y1 && q.y1 > b.y0) return true; return false; };
    std::stable_sort(queue.begin(), queue.end(), [](const Label& p, const Label& q) { return p.o.prio < q.o.prio; });
    struct Pick { float x, y; int align; float ang; Box box; float o; size_t cand; bool ok = false; };
    frameNo++;
    std::unordered_map<std::string, int> again;
    for (Label& L : queue) {
      if (L.o.alpha < 0.05f) continue;
      float size = L.o.size, w, h;
      UiFont f = fontOf(L.o.weight);
      if (L.isCard) { vec2 cs = cardSize(L.card); w = cs.x; h = cs.y; }
      else if (L.o.plate) { w = measure(L.text, size, UiFont::BodyBold) + size * 1.1f + (L.o.dir != 0 ? 11.f : 0.f); h = size * 1.45f; }
      else { w = measure(L.text, size, f); h = size * 0.9f; }
      std::vector<Cand> cands = L.candFn ? L.candFn(w, h) : L.cands;
      if (cands.empty()) cands.push_back(C(0, 0, 0));
      float pad = L.isCard ? 1.f : 2.f;
      Pick pick, fb;
      for (size_t ci = 0; ci < cands.size(); ci++) {
        const Cand& cd = cands[ci];
        float x = L.x + cd.dx, y = L.y + cd.dy, ang = cd.hasAng ? cd.ang : 0;
        Box box;
        if (ang != 0) {
          float c = std::fabs(std::cos(ang)), s = std::fabs(std::sin(ang)), bw = w * c + h * s, bh = w * s + h * c;
          box = {x - bw / 2, y - bh / 2, x + bw / 2, y + bh / 2};
        } else {
          float x0 = cd.align == 1 ? x - w / 2 : cd.align == 2 ? x - w : x;
          box = {x0 - pad, y - h / 2 - pad, x0 + w + pad, y + h / 2 + pad};
        }
        if (!(box.x0 > 4 && box.y0 > 4 && box.x1 < W - 4 && box.y1 < H - 4)) continue;
        if (!hit(box)) { pick = {x, y, cd.align, ang, box, 0, ci, true}; break; }
        if (L.o.force) {
          float o = 0;
          for (const Box& q : boxes) o += std::max(0.f, std::min(q.x1, box.x1) - std::max(q.x0, box.x0)) * std::max(0.f, std::min(q.y1, box.y1) - std::max(q.y0, box.y0));
          if (!fb.ok || o < fb.o) fb = {x, y, cd.align, ang, box, o, ci, true};
        }
      }
      if (!pick.ok) pick = fb;
      if (!pick.ok) continue;
      boxes.push_back(pick.box);
      const int nth = again[L.text]++;
      Seen& sn = seen[nth ? L.text + "#" + std::to_string(nth) : L.text];
      if (sn.frame != frameNo - 1 || sn.cand != pick.cand) sn.k = sn.frame == frameNo - 1 ? 0.35f : 0.f;
      sn.frame = frameNo; sn.cand = pick.cand; sn.k = std::min(1.f, sn.k + frameDt / 0.16f);
      L.o.alpha *= sn.k;
      if (L.isCard) { drawCard(L.card, pick.box.x0 + pad, pick.box.y0 + pad, w, h, L.o.alpha); if (L.onPlace) L.onPlace(pick.box); continue; }
      if (L.o.plate) { drawPlate(L, w, h, pick.x, pick.y, pick.ang, L.o.alpha); drawn++; continue; }
      const vec4 halo = a(white, 0.94f * L.o.alpha), col = hex(L.o.color, L.o.alpha);
      float hr = std::max(3.f, size * 0.3f) / 2;
      if (pick.ang != 0) {
        vec2 p = P(pick.x, pick.y);
        ui->pushRotate(p.x, p.y, pick.ang);
        text(L.text, pick.x, pick.y, size, f, col, 1, halo, hr);
        ui->popTransform();
      } else text(L.text, pick.x, pick.y, size, f, col, pick.align, halo, hr);
      drawn++;
    }
  }

  // ---------------------------------------------------------------- tips
  Tip pisteTip(const Piste& p) const {
    double len = 0;
    for (size_t i = 1; i < p.pts.size(); i++) len += glm::length(p.pts[i] - p.pts[i - 1]);
    int drop = 0;
    if (world && p.pts.size() > 1) drop = int(std::lround(std::fabs(world->height(p.pts.front().x, p.pts.front().y) - world->height(p.pts.back().x, p.pts.back().y))));
    return {p.name, {std::string(GRADES[p.diff]) + " run" + (p.lane ? std::string(DOT) + "ski lane" : ""), fmtLen(len) + DOT + std::to_string(drop) + " m drop"}, p.diff, p.number};
  }
  Tip liftTip(const Lift& l) const {
    double len = glm::length(l.top - l.bottom);
    int rise = world ? int(std::lround(world->height(l.top.x, l.top.y) - world->height(l.bottom.x, l.bottom.y))) : 0;
    return {l.name, {l.drag ? "Button lift" : l.gondola ? "Gondola" : "Chairlift", fmtLen(len) + DOT + std::to_string(rise) + " m up"}};
  }
  Tip raceTip(const RaceM& e) const {
    char b[64];
    std::snprintf(b, sizeof b, "%.1f km", e.length / 1000);
    return {e.name, {e.bus ? "Free race" + std::string(DOT) + "ski bus: " + e.stop : e.diff + DOT + "up to $" + fmtInt(e.rewardMax ? e.rewardMax : e.reward), std::string(b) + DOT + std::to_string(e.drop) + " m drop"}};
  }

  // ---------------------------------------------------------------- relief
  struct Range { int tx0, tx1, tz0, tz1; };
  Range range(int li) const {
    double T = LEVELS[li].tile, hw = W / 2 / vs, hh = H / 2 / vs;
    return {int(std::floor((vx - hw) / T)), int(std::floor((vx + hw) / T)), int(std::floor((vz - hh) / T)), int(std::floor((vz + hh) / T))};
  }
  // Shaded like a painted piste map: the sun from the north-west with a little light from two more sides, hollows darker
  // and crests lighter, snow from blue shade to warm white, rock grey, the woods green with the runs and lift lines cut
  // through them (single trees close in), thin contour lines.
  static void buildTile(const World* w, TileJob& J) {
    const Level& L = LEVELS[J.li];
    const double STEP = L.tile / TPX;
    const int N = TPX + 2, M = N + 2;
    const double x0 = J.tx * L.tile - STEP, z0 = J.tz * L.tile - STEP;
    std::vector<float> Hh(size_t(M) * M);
    for (int j = 0; j < M; j++) for (int i = 0; i < M; i++) Hh[size_t(j) * M + size_t(i)] = float(w->height(x0 + (i - 0.5) * STEP, z0 + (j - 0.5) * STEP));
    // the land around each place: a 64 m grid of the mean height within about 200 m
    constexpr double G = 64;
    constexpr int B = 3;
    const int g0 = int(std::floor(x0 / G)), h0 = int(std::floor(z0 / G)), gn = int(std::ceil((L.tile + 2 * STEP) / G)) + 2, rn = gn + 2 * B;
    std::vector<float> raw(size_t(rn) * size_t(rn)), mean(size_t(gn) * size_t(gn));
    for (int j = 0; j < rn; j++) for (int i = 0; i < rn; i++) raw[size_t(j) * size_t(rn) + size_t(i)] = float(w->height((g0 + i - B) * G, (h0 + j - B) * G));
    for (int j = 0; j < gn; j++) for (int i = 0; i < gn; i++) {
      double sum = 0, ws = 0;
      for (int q = -B; q <= B; q++) for (int p = -B; p <= B; p++) { const double k = std::exp(-(p * p + q * q) / 6.0); sum += k * raw[size_t(j + B + q) * size_t(rn) + size_t(i + B + p)]; ws += k; }
      mean[size_t(j) * size_t(gn) + size_t(i)] = float(sum / ws);
    }
    auto meanAt = [&](double x, double z) {
      const double fx = std::clamp(x / G - g0, 0.0, gn - 1.001), fz = std::clamp(z / G - h0, 0.0, gn - 1.001);
      const int i = int(fx), j = int(fz);
      const double ax = fx - i, az = fz - j;
      const float* q = &mean[size_t(j) * size_t(gn) + size_t(i)];
      return (q[0] * (1 - ax) + q[1] * ax) * (1 - az) + (q[gn] * (1 - ax) + q[gn + 1] * ax) * az;
    };
    // (world-aligned, so that tiles meet without a seam)
    auto rnd = [](int i, int j, int k) {
      uint32_t h = uint32_t(i) * 73856093u ^ uint32_t(j) * 19349663u ^ uint32_t(k) * 83492791u;
      h ^= h >> 13; h *= 2654435761u; h ^= h >> 15; h *= 1274126177u; h ^= h >> 16;
      return double(h & 0xffffffu) / 16777216.0;
    };
    J.px.assign(size_t(N) * N * 4, 255);
    auto ci = [&](double h) { return std::floor(h / L.contour); };
    auto cj = [&](double h) { return std::floor(h / (L.contour * 5)); };
    struct V3 { double r, g, b; };
    auto mix = [](const V3& p, const V3& q, double k) { return V3{p.r + (q.r - p.r) * k, p.g + (q.g - p.g) * k, p.b + (q.b - p.b) * k}; };
    const V3 SNOW[4] = {{148, 168, 212}, {196, 212, 234}, {241, 245, 250}, {255, 253, 248}};
    const double AT[4] = {0, 0.45, 0.8, 1};
    const V3 ROCK0{122, 130, 150}, ROCK1{186, 187, 195}, WOOD0{78, 104, 110}, WOOD1{126, 156, 146}, TREE0{62, 88, 92}, TREE1{108, 140, 126};
    const double soft = std::max(4.0, STEP / 2), CELL = 8;
    for (int j = 0; j < N; j++)
      for (int i = 0; i < N; i++) {
        const size_t k = size_t(j + 1) * M + size_t(i + 1);
        const double h = Hh[k], x = x0 + (i + 0.5) * STEP, z = z0 + (j + 0.5) * STEP;
        const double gx = (Hh[k + 1] - Hh[k - 1]) / (2 * STEP), gz = (Hh[k + size_t(M)] - Hh[k - size_t(M)]) / (2 * STEP), slope = std::hypot(gx, gz);
        const double nx = -gx * 1.35, nz = -gz * 1.35, nl = std::sqrt(nx * nx + 1 + nz * nz);
        auto lit = [&](double lx, double ly, double lz) { return std::max(0.0, (nx * lx + ly + nz * lz) / nl); };
        // (0.655: level ground under the three lights)
        double t = 0.8 + (lit(-0.55, 0.62, -0.56) * 0.68 + lit(0.30, 0.80, -0.52) * 0.16 + lit(-0.72, 0.66, 0.20) * 0.16 - 0.655) * 1.05;
        t = std::clamp(t + std::clamp((h - meanAt(x, z)) / 140, -1.0, 1.0) * 0.1, 0.0, 1.0);
        int seg = t < AT[1] ? 0 : t < AT[2] ? 1 : 2;
        V3 c = mix(SNOW[seg], SNOW[seg + 1], (t - AT[seg]) / (AT[seg + 1] - AT[seg]));
        const int wi = int(std::floor(x / STEP)), wj = int(std::floor(z / STEP));
        const double grain = rnd(wi, wj, 7) - 0.5;
        const double rock = std::clamp((slope - 0.92) / 0.45, 0.0, 1.0);
        if (rock > 0) { V3 r = mix(ROCK0, ROCK1, t); const double g = 1 + grain * 0.1; c = mix(c, {r.r * g, r.g * g, r.b * g}, rock * 0.8); }
        double f = std::max(w->forest(x, z, h, slope), w->groves(x, z, h, slope, CorridorHit{}));   // (world/terrain.cpp: the woods along the runs too)
        CorridorHit cor;
        if (J.li > 0 || f > 0.08) cor = w->corridorAt(x, z);
        if (cor.any) f *= clampedStep(-soft, soft, cor.d);
        if (cor.any && cor.kind == CorridorKind::Piste) c = mix(c, {251, 253, 255}, 0.45 * (1 - clampedStep(-soft, soft, cor.d)) * (1 - rock));   // (the groomed snow)
        if (f > 0.06) {
          V3 wood = mix(WOOD0, WOOD1, t);
          double cover;
          if (J.li == 2) {
            double tree = 0, sun = 0;
            const int cx = int(std::floor(x / CELL)), cz = int(std::floor(z / CELL));
            for (int q = -1; q <= 1; q++) for (int p = -1; p <= 1; p++) {
              const double big = rnd(cx + p, cz + q, 3);
              if (big > f * 1.1) continue;
              const double ex = x - (cx + p + rnd(cx + p, cz + q, 1)) * CELL, ez = z - (cz + q + rnd(cx + p, cz + q, 2)) * CELL, R = 2.8 + 2 * big;
              const double on = std::clamp((1.15 - std::hypot(ex, ez) / R) / 0.5, 0.0, 1.0);
              if (on > tree) { tree = on; sun = std::clamp(-(ex + ez) / R * 0.7, 0.0, 1.0); }
            }
            V3 tr = mix(TREE0, TREE1, t);
            const double g = 1 + sun * 0.35;
            wood = mix(wood, {tr.r * g, tr.g * g, tr.b * g}, tree);
            cover = std::min(1.0, std::min(1.0, f * 1.3) * 0.55 + tree * 0.5);
          } else {
            const double g = 1 + grain * 0.16;
            wood = {wood.r * g, wood.g * g, wood.b * g};
            cover = std::clamp((f - 0.1) / 0.5, 0.0, 1.0);
          }
          c = mix(c, wood, cover * 0.68 * std::min(1.0, f * 8));
        }
        if (ci(Hh[k + 1]) != ci(h) || ci(Hh[k + size_t(M)]) != ci(h)) {
          const double m = cj(Hh[k + 1]) != cj(h) || cj(Hh[k + size_t(M)]) != cj(h) ? 0.88 : 0.95;
          c = {c.r * m, c.g * m, c.b * (0.35 + 0.65 * m)};
        }
        uint8_t* o = &J.px[(size_t(j) * N + size_t(i)) * 4];
        o[0] = uint8_t(std::clamp(c.r, 0.0, 255.0)); o[1] = uint8_t(std::clamp(c.g, 0.0, 255.0)); o[2] = uint8_t(std::clamp(c.b, 0.0, 255.0));
      }
    J.done = true;
  }
  // the coarse level everywhere in view first, then the level the zoom wants, nearest the centre first
  void buildTiles() {
    if (!dev || !jobs || !world) { missing = 0; return; }
    // the finished ones become textures
    int up = 0;
    for (size_t i = 0; i < pending.size() && up < 24;) {
      if (!pending[i]->done.load()) { i++; continue; }
      TileJob& J = *pending[i];
      gfx::TextureDesc td;
      td.width = td.height = TPX + 2; td.format = gfx::TexFormat::RGBA8; td.filter = gfx::Filter::Linear; td.wrap = gfx::Wrap::Clamp; td.mipmaps = false; td.anisotropy = 1;
      Tile t;
      t.tex = dev->createTexture(td, J.px.data());
      t.born = now; t.used = now;
      tiles[{J.li, J.tx, J.tz}] = t;
      pending.erase(pending.begin() + long(i));
      up++;
    }
    if (tiles.size() > MAX_TILES) {
      std::vector<std::pair<double, std::tuple<int, int, int>>> old;
      for (auto& [k, t] : tiles) old.push_back({t.used, k});
      std::sort(old.begin(), old.end());
      for (size_t i = 0; i < 300 && i < old.size(); i++) { dev->destroy(tiles[old[i].second].tex); tiles.erase(old[i].second); }
    }
    int want = 0;
    for (int i = 0; i < 3; i++) if (vs >= LEVELS[i].from) want = i;
    struct Todo { int li, tx, tz; double dist; };
    std::vector<Todo> todo;
    int lv[2] = {0, want};
    for (int q = 0; q < (want ? 2 : 1); q++) {
      int li = lv[q];
      Range R = range(li);
      double T = LEVELS[li].tile;
      std::vector<Todo> part;
      for (int tz = R.tz0; tz <= R.tz1; tz++) for (int tx = R.tx0; tx <= R.tx1; tx++) {
        if (tiles.count({li, tx, tz})) continue;
        part.push_back({li, tx, tz, std::hypot((tx + 0.5) * T - vx, (tz + 0.5) * T - vz)});
      }
      std::sort(part.begin(), part.end(), [](const Todo& p, const Todo& q2) { return p.dist < q2.dist; });
      todo.insert(todo.end(), part.begin(), part.end());
    }
    missing = int(todo.size());
    size_t maxFlight = size_t(std::max(2, jobs->threads())) * 3;
    for (const Todo& t : todo) {
      if (pending.size() >= maxFlight) break;
      bool queued = false;
      for (auto& p : pending) queued = queued || (p->li == t.li && p->tx == t.tx && p->tz == t.tz);
      if (queued) continue;
      auto J = std::make_shared<TileJob>();
      J->li = t.li; J->tx = t.tx; J->tz = t.tz;
      pending.push_back(J);
      const World* w = world;
      jobs->push([J, w] { buildTile(w, *J); });
    }
  }
  void drawRelief() {
    for (int li = 0; li < 3; li++) {
      const Level& L = LEVELS[li];
      if (li && vs < L.from) continue;
      Range R = range(li);
      const float e = 1.f / float(TPX + 2);
      for (int tz = R.tz0; tz <= R.tz1; tz++) for (int tx = R.tx0; tx <= R.tx1; tx++) {
        auto it = tiles.find({li, tx, tz});
        if (it == tiles.end()) continue;
        it->second.used = now;
        float al = float(std::min(1.0, (now - it->second.born) / 0.28));
        vec2 p0 = P(X(tx * L.tile), Z(tz * L.tile)), p1 = P(X((tx + 1) * L.tile), Z((tz + 1) * L.tile));
        ui->image(it->second.tex, p0.x, p0.y, p1.x - p0.x, p1.y - p0.y, vec2(e, e), vec2(1 - e, 1 - e), vec4(1, 1, 1, al));
        drawn++;
      }
    }
  }

  // ---------------------------------------------------------------- roads
  void drawRoads() {
    if (roads.empty()) return;
    const double s = vs;
    if (X(roadBox.z) < -40 || Z(roadBox.w) < -40 || X(roadBox.x) > W + 40 || Z(roadBox.y) > H + 40) return;
    const float wMain = float(std::max(2.2, std::min(6.0, 6.8 * s))), wMinor = float(std::max(1.4, std::min(4.5, 5.5 * s)));
    auto pass = [&](int kind, float w, const vec4& casing, const vec4& col) {
      std::vector<std::vector<vec2>> ps;
      for (const RoadM& r : roads) if (r.kind == kind && boxVisible(r.lo, r.hi)) ps.push_back(path(r.pts));
      for (auto& p : ps) stroke(p, w + 2.6f, casing);
      for (auto& p : ps) stroke(p, w, col);
    };
    if (s >= 0.05) { pass(2, wMinor, a(white, 0.92f), hex(0x8a8f98)); pass(3, wMinor, a(white, 0.92f), hex(0xd39a3c)); }
    pass(0, wMain, a(white, 0.95f), hex(0x6f7788));
    pass(1, wMain, a(white, 0.95f), hex(0xc9811a));
    pass(4, wMain, a(white, 0.95f), hex(0xc9811a));
    // the tunnels: the road under them washed out to the paper, then a dark slate dash down it
    for (const TunnelM& T : tunnels) {
      std::vector<vec2> p = path(T.pts);
      bool vis = false;
      for (const vec2& q : p) vis = vis || inView(q.x, q.y, 20);
      if (!vis) continue;
      for (size_t i = 1; i < p.size(); i++) ui->capsule(P(p[i - 1].x, p[i - 1].y), P(p[i].x, p[i].y), (wMain + 0.8f) * d, hex(0xf6f7f9, 0.97f), false);
      for (size_t i = 1; i + 1 < p.size(); i++) disc(p[i].x, p[i].y, (wMain + 0.8f) / 2, hex(0xf6f7f9, 0.97f));
      dash(p, std::max(1.6f, wMain * 0.62f), hex(0x3b4150), 5, 3.5f, false);
    }
    // the portals: a small dark bracket across the road at each end, its wings pointing out of the mountain
    if (!tunnels.empty() && s >= 0.04) {
      const float hw = wMain / 2 + 2.6f, wing = float(std::max(2.0, std::min(4.5, 3 * s + 1.5))), lw = std::max(1.4f, std::min(2.4f, wMain * 0.4f));
      for (const TunnelM& T : tunnels) for (int j = 0; j < 2; j++) {
        const glm::dvec4& e = T.ends[j];
        float x = X(e.x), y = Z(e.y);
        if (!inView(x, y, 20)) continue;
        float o = j ? 1.f : -1.f, ax = float(e.z) * o, ay = float(e.w) * o, nx = -float(e.w), ny = float(e.z);
        std::vector<vec2> q = {P(x + nx * hw + ax * wing, y + ny * hw + ay * wing), P(x + nx * hw, y + ny * hw), P(x - nx * hw, y - ny * hw), P(x - nx * hw + ax * wing, y - ny * hw + ay * wing)};
        ui->strokePath(q, lw * d, hex(0x2a2f3a));
      }
    }
    // the roundabouts: a white island (and the name, zoomed right in; else in the tooltip)
    for (const Ring& q : rings) {
      float x = X(q.x), y = Z(q.z);
      if (!inView(x, y) || s < 0.05) continue;
      float r = float(std::max(2.5, (q.R - 4) * s));
      disc(x, y, r + 0.6f, hex(0xc9811a));
      disc(x, y, r - 0.6f, white);
      reserve(x, y, float(std::max(5.0, q.R * s)));
      if (!q.name.empty()) {
        spot(x, y, float(std::max(7.0, q.R * s)), q.x, q.z, q.name, {q.name, {"Roundabout"}});
        if (s >= 0.4) { LabelOpt o; o.size = 12.5f; o.weight = 600; o.color = 0x8a5a0c; o.prio = 7; o.alpha = float(fadeIn(s, 0.4)); label(q.name, x, y, o, around(float(std::max(6.0, q.R * s)), 5)); }
      }
    }
    // the car parks: the lot's outline zoomed in, a P badge (the big ones from further out; the bus depot a yellow B)
    const float IR = s >= 0.25 ? 10.f : 8.5f;
    for (const LotM& L : lots) {
      float x = X(L.x), y = Z(L.z);
      if (!inView(x, y)) continue;
      if (s >= 0.35) {
        std::vector<vec2> q;
        const int cs[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        for (auto& c : cs) q.push_back(P(X(L.x + L.ux * c[0] * L.hw + L.vx * c[1] * L.hd), Z(L.z + L.uz * c[0] * L.hw + L.vz * c[1] * L.hd)));
        ui->polyAA(q, hex(0x8a8f98, 0.55f));
        ui->strokePath(q, 1 * d, white, true);
      }
      bool big = L.size == "big" || L.depot;
      std::string name = !L.name.empty() ? L.name : L.depot ? "Bus depot" : "Car park";
      Icon o;
      o.kind = L.depot ? Ico::Depot : Ico::Lot; o.x = x; o.y = y; o.r = big ? IR : IR - 1.5f; o.prio = big ? 5.f : 6.5f; o.alpha = float(fadeIn(s, big ? 0.06 : 0.16));
      o.wx = L.x; o.wz = L.z; o.label = name;
      o.tip = {name, {L.depot ? "Bus depot" : "Car park" + (L.size.empty() ? std::string() : DOT + L.size)}};
      if (s >= 0.5 && !L.name.empty()) o.lab = L.name;
      o.labo.size = 12.5f; o.labo.weight = 600; o.labo.color = L.depot ? 0x8a6200 : C_BLUE; o.labo.prio = 8;
      icon(std::move(o));
    }
    // the road names along them (upright, either side, as near the middle of the view as it fits)
    const float cx = W / 2, cy = H / 2;
    for (const RoadLabel& n : roadLabels) {
      if (n.minor ? s < 0.35 : s < 0.1) continue;
      float tw = measure(n.name, 13, UiFont::CondItalic);
      if (n.length * s < tw * 1.6) continue;
      std::vector<std::pair<float, std::pair<Cand, Cand>>> cands;
      for (const dvec3& q : n.pts) {
        float x = X(q.x), y = Z(q.y);
        if (!inView(x, y, -30)) continue;
        float ang = float(q.z);
        if (ang > PIf / 2) ang -= PIf; else if (ang < -PIf / 2) ang += PIf;
        float off = wMain / 2 + 8, nx = -std::sin(ang) * off, ny = std::cos(ang) * off;
        cands.push_back({std::hypot(x - cx, y - cy), {CA(x + nx, y + ny, ang), CA(x - nx, y - ny, ang)}});
      }
      if (cands.empty()) continue;
      std::stable_sort(cands.begin(), cands.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
      std::vector<Cand> flat;
      for (size_t i = 0; i < cands.size() && i < 14; i++) { flat.push_back(cands[i].second.first); flat.push_back(cands[i].second.second); }
      LabelOpt o;
      o.size = 13; o.color = n.scenic ? 0x8a5a0c : 0x4a5263; o.prio = n.minor ? 7.5f : 4.5f; o.alpha = float(fadeIn(s, n.minor ? 0.35 : 0.1));
      label(n.name, 0, 0, o, std::move(flat));
    }
  }

  void drawVillage() {
    float vx0 = X(0), vy0 = Z(0);
    if (!inView(vx0, vy0, 300)) return;
    if (!villageArea.empty()) {
      // (the native village's 27 buildings: one clean built-up area under the roads and the places' icons, not a
      // square per building cluttering the plaza; the services, stations and stops carry the detail)
      std::vector<vec2> q;
      q.reserve(villageArea.size());
      for (const dvec2& w : villageArea) q.push_back(P(X(w.x), Z(w.y)));
      ui->polyAA(q, a(hex(0x8796bb), 0.26f));
      q.push_back(q.front());
      ui->strokePath(q, 1.5f * d, a(hex(0x8796bb), 0.55f), true);
    } else {
      float b = float(std::max(2.5, 16 * vs));
      for (const dvec2& q : village) {
        float px = X(q.x), py = Z(q.y);
        fillRect(px - b / 2, py - b / 2, b, b, hex(0x8796bb));
        strokeRect(px - b / 2, py - b / 2, b, b, 1, a(white, 0.9f));
      }
    }
    float off = float(std::max(24.0, 150 * vs));
    LabelOpt o;
    o.size = 21; o.color = C_BLUE; o.prio = 0; o.force = true;
    label("LEGACY VILLAGE", vx0, vy0, o, {C(0, off, 1), C(0, -off, 1), C(-off * 0.8f, off * 0.7f, 2), C(off * 0.8f, off * 0.7f, 0), C(0, off * 1.7f, 1), C(-off, -off * 0.6f, 2)});
  }

  void drawChalets() {
    if (!hasChaletV) return;
    const double s = vs;
    float cx = X(chaletV.x), cy = Z(chaletV.y);
    const ChaletHouse* own = nullptr;
    if (play && mk.ownChalet >= 0) for (const ChaletHouse& h : play->chalets) if (h.id == mk.ownChalet) own = &h;
    if (own && layers[L_MINE]) {
      Icon o;
      o.kind = Ico::Chalet; o.x = X(own->x); o.y = Z(own->z); o.r = s >= 0.25 ? 10.f : 8.5f; o.prio = 0.7f; o.wx = own->x; o.wz = own->z;
      o.label = own->name.empty() ? "Your chalet" : own->name; o.tip = {"Your chalet", {own->name}};
      o.lab = "YOUR CHALET" + (own->name.empty() ? std::string() : DOT + upper(own->name));
      o.labo.size = 12; o.labo.color = 0x8a6a00; o.labo.prio = 1;
      icon(std::move(o));
    }
    if (!layers[L_PLACES] || !inView(cx, cy, float(400 * s + 60))) return;
    int n = play && !play->chalets.empty() ? int(play->chalets.size()) : chaletCount;
    float R = s >= 0.25 ? 11.f : 10.f;
    Tip tip{"Chalet village", {"Up the Chaletweg north of Legacy Village", std::to_string(n) + " chalets to buy" + DOT + "ski bus stop Chalet Village"}};
    if (s < 0.6) { Icon o; o.kind = Ico::ChaletV; o.x = cx; o.y = cy; o.r = R; o.prio = 1.4f; o.wx = chaletV.x; o.wz = chaletV.y; o.label = "Chalet village"; o.tip = tip; icon(std::move(o)); }
    else spot(cx, cy, float(std::max(14.0, 120 * s)), chaletV.x, chaletV.y, "Chalet village", tip);
    LabelOpt lo;
    lo.size = 15; lo.color = 0x8a3a12; lo.prio = 1.5f; lo.alpha = float(fadeIn(s, 0.03));
    label("CHALET VILLAGE", cx, cy, lo, s < 0.6 ? around(R + 1, 5) : around(float(std::max(14.0, 130 * s)), 6));
    if (!play || play->chalets.empty()) return;
    if (chaletRoad.size() > 1) {
      std::vector<vec2> p = path(chaletRoad);
      stroke(p, float(std::max(2.5, 9 * s)), white);
      stroke(p, float(std::max(1.5, 6.5 * s)), hex(0x8a8f98));
    }
    const auto& M = play->chaletModel;
    for (const ChaletHouse& h : play->chalets) {
      float x = X(h.x), y = Z(h.z), w = float(std::max(3.0, 2 * M.HX * s)), dd = float(std::max(4.5, 2 * M.HZ * s));
      if (!inView(x, y)) continue;
      vec2 p = P(x, y);
      ui->pushRotate(p.x, p.y, float(-h.yaw));
      ui->rect(p.x - w * d / 2, p.y - dd * d / 2, w * d, dd * d, hex(h.id == mk.ownChalet ? C_GOLD : 0xa0522d));
      ui->roundRectStroke(p.x - w * d / 2 - d / 2, p.y - dd * d / 2 - d / 2, w * d + d, dd * d + d, 0, d, white);
      ui->popTransform();
      if (h.num && s > 0.9) { float fs = std::round(float(std::min(14.0, 5 * s))); text(std::to_string(h.num), x, y, fs, UiFont::BodyBold, white, 1); }
      drawn++;
    }
  }

  void drawPark() {
    if (!hasPark || parkLine.size() < 2) return;
    const double s = vs;
    std::vector<vec2> p = path(parkLine), q;
    for (const vec2& v : p) q.push_back(P(v.x, v.y));
    ui->band(q, float(std::max(6.0, 2 * parkHalf * s)) * d, hex(C_PARK, 0.2f));
    float dd = float(std::max(2.5, std::min(5.0, 18 * s)));
    if (s >= 0.08) for (const dvec2& f : parkFeatures) {
      float x = X(f.x), y = Z(f.y);
      if (!inView(x, y)) continue;
      polyS({vec2(x, y - dd), vec2(x + dd, y), vec2(x, y + dd), vec2(x - dd, y)}, 1.2f, white);
      polyF({vec2(x, y - dd), vec2(x + dd, y), vec2(x, y + dd), vec2(x - dd, y)}, hex(C_PARK));
    }
    drawn++;
    const dvec2& m = parkLine[size_t(std::floor(double(parkLine.size()) * 0.45))];
    float x = X(m.x), y = Z(m.y), r = float(std::max(8.0, parkHalf * s));
    LabelOpt o;
    o.size = 15; o.color = 0xc75400; o.prio = 4; o.alpha = float(fadeIn(s, 0.1));
    label(upper(parkName), x, y, o, around(r, 6));
    dvec2 d0 = hasParkDrop ? parkDrop : parkLine[0];
    spot(X(d0.x), Z(d0.y), 10, d0.x, d0.y, parkName, {parkName, {"Terrain park", std::to_string(parkFeatures.size()) + " features"}});
  }

  /// where a name (tw wide) fits along a way on the canvas: upright, beside its straighter stretches, from the middle out
  std::vector<Cand> along(const std::vector<vec2>& p, float tw, float off) const {
    std::vector<Cand> o;
    if (p.size() < 2) return o;
    std::vector<float> at(p.size(), 0.f);
    for (size_t i = 1; i < p.size(); i++) at[i] = at[i - 1] + glm::length(p[i] - p[i - 1]);
    const float len = at.back();
    if (len < tw * 1.2f) return o;
    auto pt = [&](float q) {
      const size_t i = std::clamp<size_t>(size_t(std::lower_bound(at.begin(), at.end(), q) - at.begin()), 1, p.size() - 1);
      const float g = at[i] - at[i - 1];
      return g > 0 ? p[i - 1] + (p[i] - p[i - 1]) * std::clamp((q - at[i - 1]) / g, 0.f, 1.f) : p[i];
    };
    // (a long run zoomed right in: a try every 90 px or so)
    const int half = std::clamp(int(len / 180), 4, 40);
    for (int k = 0; k <= 2 * half; k++) {
      const float m = len * (0.5f + (k % 2 ? 0.5f : -0.5f) * float((k + 1) / 2) / float(half + 1));
      if (m < tw * 0.5f + 10 || m > len - tw * 0.5f - 10) continue;
      const vec2 c = pt(m);
      if (!inView(c.x, c.y, -16)) continue;
      const vec2 e0 = pt(m - tw * 0.5f), e1 = pt(m + tw * 0.5f), ch = e1 - e0;
      const float cl = glm::length(ch);
      if (cl < tw * 0.84f) continue;
      const vec2 n(-ch.y / cl, ch.x / cl), mid = (e0 + e1) * 0.5f;
      const float bow = glm::dot(c - mid, n);
      if (std::fabs(bow) > 10) continue;
      float ang = std::atan2(ch.y, ch.x);
      if (ang > PIf / 2) ang -= PIf; else if (ang < -PIf / 2) ang += PIf;
      for (float sd : {-1.f, 1.f}) { const vec2 q = mid + n * (sd * (off + std::max(0.f, bow * sd))); o.push_back(CA(q.x, q.y, ang)); }
    }
    return o;
  }

  void drawPistes() {
    const double s = vs;
    const float w = float(std::clamp(s * 13, 2.8, 8.0));
    struct Run { const Piste* p; std::vector<vec2> pt; bool on; };
    std::vector<Run> ps;
    for (int i : pisteOrder) { const Piste& p = pistes[size_t(i)]; if (boxVisible(p.lo, p.hi)) ps.push_back({&p, path(p.pts), !hotWay.empty() && hotWay == p.name}); }
    // a soft edge, a white rim, the colour of the grade; the run you point at last and wider
    for (const Run& r : ps) { std::vector<vec2> q; q.reserve(r.pt.size()); for (const vec2& v : r.pt) q.push_back(P(v.x, v.y)); ui->band(q, (w + 6.5f) * d, hex(0x1c2f58, 0.13f)); }
    for (const Run& r : ps) stroke(r.pt, w + 3.4f, a(white, 0.97f));
    auto ink = [&](const Run& r, float ww) {
      const vec4 c = hex(PISTE_COLORS[r.p->diff]);
      if (r.p->lane) dash(r.pt, ww, c, ww * 2.2f, ww * 1.2f, true); else stroke(r.pt, ww, c);
    };
    for (const Run& r : ps) if (!r.on) ink(r, w);
    for (const Run& r : ps) if (r.on) { stroke(r.pt, w + 7, white); ink(r, w + 2.5f); }
    // which way is down: small chevrons in the line
    if (s >= 0.32) for (const Run& r : ps) {
      const float k = w * 0.27f, al = float(fadeIn(s, 0.42));
      float next = 46, done = 0;
      for (size_t i = 1; i < r.pt.size(); i++) {
        const vec2 e = r.pt[i] - r.pt[i - 1];
        const float l = glm::length(e);
        if (l < 1e-3f) continue;
        const vec2 t = e / l, n(-t.y, t.x);
        for (; next <= done + l; next += 92) {
          const vec2 c = r.pt[i - 1] + t * (next - done);
          if (!inView(c.x, c.y, 8)) continue;
          const vec2 tip = c + t * k, p0 = c - t * k + n * k * 1.15f, p1 = c - t * k - n * k * 1.15f;
          line(p0.x, p0.y, tip.x, tip.y, 1.5f, a(white, 0.95f * al)); line(p1.x, p1.y, tip.x, tip.y, 1.5f, a(white, 0.95f * al));
        }
        done += l;
      }
    }
    // the number on the run (on a long one again further down), the name along it
    const float al = float(fadeIn(s, 0.07));
    if (al <= 0) return;
    for (const Run& r : ps) {
      const Piste* p = r.p;
      const uint32_t col = PISTE_COLORS[p->diff];
      const int num = p->number;
      float len = 0;
      for (size_t i = 1; i < r.pt.size(); i++) len += glm::length(r.pt[i] - r.pt[i - 1]);
      const double at[3] = {0.38, 0.8, 0.1};
      for (int k = 0; k < (len > 1100 ? 3 : len > 520 ? 2 : 1); k++) {
        const dvec2& q = p->pts[size_t(std::floor(double(p->pts.size() - 1) * at[k]))];
        Icon o;
        o.x = X(q.x); o.y = Z(q.y); o.r = 9.5f; o.prio = k ? 6.f : 3.f; o.alpha = al;
        const float bx = o.x, by = o.y;
        o.draw = [this, bx, by, col, num] { pisteBadge(bx, by, 9.5f, col, num); };
        o.wx = q.x; o.wz = q.y;
        if (!k) o.label = p->name;
        o.tipFn = [this, p] { return pisteTip(*p); };
        icon(std::move(o));
      }
      const float nameAt = p->diff == 3 || len > 420 ? 0.12f : 0.18f;
      if (s < nameAt) continue;
      LabelOpt o;
      o.size = s >= 0.4 ? 14.5f : 13.f; o.color = PISTE_INKS[p->diff]; o.prio = 3.6f; o.alpha = float(fadeIn(s, nameAt));
      std::vector<Cand> c = along(r.pt, measure(p->name, o.size, UiFont::CondItalic), w / 2 + 10);
      if (!c.empty()) label(p->name, 0, 0, o, std::move(c));
    }
  }

  void drawRaceLines() {
    const double s = vs;
    const float w0 = float(std::min(6.0, std::max(3.2, s * 8)));
    for (const RaceM& e : races) {
      bool on = hotRace == e.id;
      float w = w0 + (on ? 1.5f : 0.f);
      std::vector<vec2> p = path(e.pts), q;
      bool vis = false;
      for (const vec2& v : p) { q.push_back(P(v.x, v.y)); vis = vis || inView(v.x, v.y, 60); }
      if (!vis) continue;
      ui->band(q, (w + float(std::max(12.0, 30 * s))) * d, hex(e.color, on ? 0.34f : 0.17f));
      stroke(p, w + 4, white);
      stroke(p, w, hex(e.color));
      dash(p, std::max(1.2f, w * 0.32f), a(white, 0.92f), w * 1.2f, w * 2.4f, true);
    }
  }

  void drawRaceMarks() {
    const double s = vs;
    for (const RaceM& e0 : races) {
      const RaceM* e = &e0;
      bool on = hotRace == e->id;
      uint32_t col = e->color;
      float fx = X(e->finish.x), fy = Z(e->finish.y), q = s < 0.07 ? 7.5f : 9.f;
      {
        Icon o;
        o.x = fx; o.y = fy; o.r = q / 2 + 3; o.prio = 2.6f; o.alpha = float(fadeIn(s, 0.04));
        o.draw = [this, fx, fy, q, col] { finishMark(fx, fy, q, col); };
        o.wx = e->finish.x; o.wz = e->finish.y; o.label = e->name + DOT + "finish";
        o.tipFn = [this, e] { Tip t = raceTip(*e); t.title = e->name + DOT + "finish"; return t; };
        o.race = e->id;
        icon(std::move(o));
      }
      float x = X(e->start.x), y = Z(e->start.y);
      if (!inView(x, y, 60)) continue;
      float r = on ? 12.5f : 11.f, cy = y - r * 1.75f, tip = y - cy, gap = 5;
      pins[e->id] = {x, cy, r, col};
      {
        Icon o;
        o.x = x; o.y = cy; o.r = r + 1; o.prio = 1;
        o.draw = [this, x, y, r, col] { racePin(x, y, r, col); };
        o.hasBox = true; o.box = {x - r - 2, cy - r - 2, x + r + 2, y + 1};
        o.wx = e->start.x; o.wz = e->start.y; o.label = e->name; o.tipFn = [this, e] { return raceTip(*e); };
        o.race = e->id;
        icon(std::move(o));
      }
      if (s < 0.09) continue;
      Label L;
      L.text = e->name; L.x = x; L.y = cy; L.o.prio = 0.5f; L.o.force = on; L.o.alpha = float(fadeIn(s, 0.09));
      L.isCard = true;
      L.card.title = e->name; L.card.color = col; L.card.hot = on;
      if (on || s >= 0.3) {
        if (e->bus) L.card.sub = {{"Free race", col}, {std::string("  \xC2\xB7  ski bus: ") + e->stop, 0x33426b}};
        else L.card.sub = {{e->diff, col}, {std::string("  \xC2\xB7  up to $") + fmtInt(e->rewardMax ? e->rewardMax : e->reward), 0x33426b}};
      }
      if (on) {
        char b[160];
        std::snprintf(b, sizeof b, "%.1f km  \xC2\xB7  %d m drop", e->length / 1000, e->drop);
        L.card.more = b;
        if (e->bus) L.card.more += std::string("  \xC2\xB7  free entry  \xC2\xB7  1st $") + fmtInt(e->reward);
      }
      L.candFn = [r, gap, tip](float, float h) {
        std::vector<Cand> c = {C(r + gap, 0, 0), C(-r - gap, 0, 2), C(0, -r - gap - h / 2, 1), C(0, tip + gap + h / 2, 1), C(r, -r - h / 2, 0), C(-r, -r - h / 2, 2), C(r, tip + h / 2, 0), C(-r, tip + h / 2, 2)};
        for (float k : {26.f, 52.f}) { c.push_back(C(r + gap + k, 0, 0)); c.push_back(C(-r - gap - k, 0, 2)); c.push_back(C(0, -r - gap - h / 2 - k, 1)); c.push_back(C(0, tip + gap + h / 2 + k, 1)); }
        return c;
      };
      L.onPlace = [this, e](const Box& b) {
        Spot sp;
        sp.hasBox = true; sp.box = b; sp.x = (b.x0 + b.x1) / 2; sp.y = (b.y0 + b.y1) / 2; sp.wx = e->start.x; sp.wz = e->start.y; sp.label = e->name; sp.race = e->id;
        sp.tipFn = [this, e] { return raceTip(*e); };
        spots.push_back(std::move(sp));
      };
      queue.push_back(std::move(L));
    }
  }

  /// runs of a railway line: the open stretches (tunnel = false) or the tunnel ones, each with its neighbours' ends
  template <typename F> void runs(const std::vector<RailPt>& Pp, bool tunnel, F&& draw) {
    std::vector<vec2> cur;
    for (size_t i = 0; i < Pp.size(); i++) {
      bool on = Pp[i].tunnel == tunnel || (i > 0 && Pp[i - 1].tunnel == tunnel);
      vec2 q(X(Pp[i].x), Z(Pp[i].z));
      if (on) { if (cur.empty() || std::fabs(q.x - cur.back().x) + std::fabs(q.y - cur.back().y) >= 1.5f || i + 1 == Pp.size()) cur.push_back(q); }
      else if (!cur.empty()) { if (cur.size() > 1) draw(cur); cur.clear(); }
    }
    if (cur.size() > 1) draw(cur);
  }
  void strokeExpress(const std::vector<RailPt>& Pp, float w) {
    runs(Pp, true, [&](const std::vector<vec2>& p) {
      dash(p, w * 0.62f + 2.5f, a(white, 0.85f), w * 1.4f, w * 1.1f, true);
      dash(p, w * 0.62f, hex(C_EXPRESS, 0.6f), w * 1.4f, w * 1.1f, true);
    });
    runs(Pp, false, [&](const std::vector<vec2>& p) {
      stroke(p, w + 4, white);
      stroke(p, w, hex(C_EXPRESS));
      stroke(p, std::max(1.f, w * 0.22f), a(white, 0.88f));
    });
  }
  void drawExpress() {
    if (express.empty()) return;
    const double s = vs;
    const float w = float(std::min(5.5, std::max(3.4, 2.8 + s * 5)));
    strokeExpress(express, w);
    // the name: upright along an open stretch, as near the middle of the view as it fits
    std::vector<std::pair<float, std::pair<Cand, Cand>>> cands;
    const auto& Pp = express;
    size_t step = size_t(std::max(6.0, std::round(1.6 / s)));
    for (size_t i = 12; i + 12 < Pp.size(); i += step) {
      if (Pp[i].tunnel || Pp[i - 10].tunnel || Pp[i + 10].tunnel) continue;
      float x = X(Pp[i].x), y = Z(Pp[i].z);
      if (!inView(x, y, -40)) continue;
      float ang = std::atan2(Z(Pp[i + 10].z) - Z(Pp[i - 10].z), X(Pp[i + 10].x) - X(Pp[i - 10].x));
      if (ang > PIf / 2) ang -= PIf; else if (ang < -PIf / 2) ang += PIf;
      float off = w / 2 + 10, nx = -std::sin(ang) * off, ny = std::cos(ang) * off;
      cands.push_back({std::hypot(x - W / 2, y - H / 2), {CA(x + nx, y + ny, ang), CA(x - nx, y - ny, ang)}});
    }
    std::stable_sort(cands.begin(), cands.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
    std::vector<Cand> flat;
    for (auto& c : cands) { flat.push_back(c.second.first); flat.push_back(c.second.second); }
    if (flat.empty()) return;
    LabelOpt o;
    o.size = 14; o.color = C_EXPRESS; o.prio = 2.5f; o.alpha = float(fadeIn(s, 0.05));
    label(upper(expressName), 0, 0, o, std::move(flat));
  }
  void drawExpressStops() {
    const double s = vs;
    for (const StationM& st0 : expressStops) {
      const StationM* st = &st0;
      float x = X(st->x), y = Z(st->z);
      const RaceM* e = nullptr;
      if (!st->course.empty()) for (const RaceM& r : races) if (r.id == st->course) e = &r;
      if (e && layers[L_RACES]) {
        bool on = (!hotRace.empty() && hotRace == e->id) || (!hotStation.empty() && hotStation == st->id);
        auto link = [&](double tx, double tz) {
          float bx = X(tx), by = Z(tz);
          if (!segVisible(vec2(x, y), vec2(bx, by), 10)) return;
          std::vector<vec2> p = {vec2(x, y), vec2(bx, by)};
          dash(p, 5.5f, white, 0.1f, 5.5f, true);
          dash(p, 3, hex(e->color), 0.1f, 5.5f, true);
        };
        link(e->finish.x, e->finish.y);
        if (on) link(e->start.x, e->start.y);
      }
      if (!inView(x, y)) continue;
      bool village = st->id == "village";
      float r = village ? 9.f : 7.f;
      std::string name = village ? "Village station" : st->name;
      Icon o;
      o.x = x; o.y = y; o.r = r + 1; o.prio = village ? 1.2f : 2.2f; o.alpha = village ? 1.f : float(fadeIn(s, 0.045));
      o.draw = [this, x, y, r, village] { expressStop(x, y, r, village); };
      o.wx = st->bx; o.wz = st->bz; o.label = expressName + DOT + name; o.station = st->id; o.race = st->course;
      o.tip = {name, {expressName + " station"}};
      if (e) o.tip.lines.push_back("Race: " + e->name);
      if (village) { o.lab = upper(expressName); o.labo.size = 15; o.labo.color = C_EXPRESS; o.labo.prio = s < 0.08 ? 3.f : 1.5f; }
      else { if (s >= 0.25) o.lab = st->name; o.labo.size = 13; o.labo.color = C_EXPRESS; o.labo.prio = 6; o.labo.alpha = float(fadeIn(s, 0.25)); o.labo.hasAlpha = true; }
      icon(std::move(o));
    }
  }

  void drawLifts() {
    const double s = vs;
    for (const Lift& l0 : lifts) {
      const Lift* l = &l0;
      float ax = X(l->bottom.x), ay = Z(l->bottom.y), bx = X(l->top.x), by = Z(l->top.y);
      if (std::max(ax, bx) < -60 || std::min(ax, bx) > W + 60 || std::max(ay, by) < -60 || std::min(ay, by) > H + 60) continue;
      const bool gondola = l->gondola, on = !hotWay.empty() && hotWay == l->name;
      float len = std::hypot(bx - ax, by - ay), ux = (bx - ax) / (len > 0 ? len : 1), uy = (by - ay) / (len > 0 ? len : 1);
      const float al = !gondola && s < 0.06 ? 0.6f : 1.f, lw = (gondola ? 2.8f : 2.f) + (on ? 1.4f : 0.f);
      const vec4 navy_ = hex(C_NAVY, al);
      line(ax, ay, bx, by, lw + 3.4f, a(white, 0.96f * al));
      line(ax, ay, bx, by, lw, navy_);
      // the cabins, the chairs hanging to both sides of the rope
      if (s >= 0.09) {
        const float gap = gondola ? 30.f : 17.f;
        for (float dd = gap * 0.6f; dd < len - 8; dd += gap) {
          const float cx = ax + ux * dd, cy = ay + uy * dd;
          if (!inView(cx, cy, 8)) continue;
          if (gondola) { disc(cx, cy, 4.1f, white); disc(cx, cy, 3, navy_); disc(cx, cy, 1.2f, white); }
          else line(cx - uy * 3.6f, cy + ux * 3.6f, cx + uy * 3.6f, cy - ux * 3.6f, 1.6f, navy_);
        }
      }
      auto st = [&](float x, float y, float q) {
        const vec2 p = P(x, y);
        ui->roundRect(p.x - (q + 1.6f) * d, p.y - (q + 1.6f) * d, 2 * (q + 1.6f) * d, 2 * (q + 1.6f) * d, 2.6f * d, a(white, al));
        ui->roundRect(p.x - q * d, p.y - q * d, 2 * q * d, 2 * q * d, 1.6f * d, navy_);
        reserve(x, y, q + 1);
      };
      st(ax, ay, gondola ? 4.6f : 3.6f); st(bx, by, gondola ? 4.6f : 3.6f);
      auto end = [&](float x, float y, const dvec2& w, const std::string& nm, const char* what) {
        const std::string title = nm.empty() || nm == l->name ? l->name : nm, line1 = l->name + DOT + what;
        spot(x, y, 6, w.x, w.y, l->name + DOT + what, {}, [this, l, title, line1] { Tip t = liftTip(*l); t.title = title; t.lines.insert(t.lines.begin(), line1); return t; });
        if (s >= 0.5 && !nm.empty() && nm != l->name) { LabelOpt o; o.size = 13; o.weight = 600; o.color = C_NAVY; o.prio = 5.5f; o.alpha = float(fadeIn(s, 0.5)); label(nm, x, y, o, around(6, 4)); }
      };
      end(ax, ay, l->bottom, l->bottomName, "valley station");
      end(bx, by, l->top, l->topName, "top station");
      if (l->hasMid) st(X(l->mid.x), Z(l->mid.y), 3.6f);
      drawn++;
      // the name on the rope, with the way up
      const double from = gondola ? 0.05 : 0.1;
      LabelOpt o;
      o.size = gondola ? 12.5f : 11.5f; o.plate = gondola ? 1 : 2; o.prio = gondola ? 2.f : 3.f; o.alpha = float(fadeIn(s, from));
      if (s < from || len < measure(l->name, o.size, UiFont::BodyBold) * 1.15f + 34) continue;
      float ang = std::atan2(by - ay, bx - ax);
      o.dir = 1;
      if (ang > PIf / 2) { ang -= PIf; o.dir = -1; } else if (ang < -PIf / 2) { ang += PIf; o.dir = -1; }
      std::vector<Cand> cands;
      for (float t : {0.5f, 0.4f, 0.6f, 0.3f, 0.7f, 0.22f, 0.78f, 0.14f, 0.86f, 0.08f, 0.92f}) cands.push_back(CA((bx - ax) * t, (by - ay) * t, ang));
      label(l->name, ax, ay, o, std::move(cands));
    }
  }

  void drawRailway() {
    if (railway.empty()) return;
    const double s = vs;
    runs(railway, false, [&](const std::vector<vec2>& p) { stroke(p, 6.5f, white); stroke(p, 4, hex(0x1b1f27)); dash(p, 1.6f, white, 5, 7, true); });
    runs(railway, true, [&](const std::vector<vec2>& p) { dash(p, 2.2f, hex(0x1b1f27), 4, 4, true); });
    for (const StationM& st : railStops) {
      float x = X(st.x), y = Z(st.z);
      if (!inView(x, y)) continue;
      Icon o;
      o.kind = Ico::Train; o.x = x; o.y = y; o.r = s >= 0.25 ? 10.f : 8.5f; o.prio = 2; o.wx = st.x; o.wz = st.z; o.label = st.name; o.tip = {st.name, {railName + " station"}};
      if (s >= 0.07) o.lab = st.name;
      o.labo.size = 14; o.labo.color = 0x8f1414; o.labo.prio = 2; o.labo.alpha = float(fadeIn(s, 0.07)); o.labo.hasAlpha = true;
      icon(std::move(o));
    }
    const RailPt& m = railway[size_t(std::floor(double(railway.size()) * 0.36))];
    if (s >= 0.08) { LabelOpt o; o.size = 14; o.color = 0x1b1f27; o.prio = 3; o.alpha = float(fadeIn(s, 0.08)); label(railName, X(m.x), Z(m.z), o, around(12)); }
  }

  void drawPlaces() {
    const double s = vs;
    const float IR = s >= 0.25 ? 10.f : 8.5f;
    // summits
    for (const Peak& p0 : peaks) {
      const Peak* p = &p0;
      float x = X(p->x), y = Z(p->z);
      if (!inView(x, y)) continue;
      Icon o;
      o.x = x; o.y = y; o.r = 8; o.prio = 0; o.wx = p->x; o.wz = p->z; o.label = p->name + " summit";
      o.tipFn = [this, p] { return Tip{p->name, {"Summit" + std::string(DOT) + std::to_string(world ? int(std::lround(world->height(p->x, p->z))) : int(p->h)) + " m"}}; };
      o.draw = [this, x, y] { polyS({vec2(x, y - 7.5f), vec2(x + 8, y + 5.5f), vec2(x - 8, y + 5.5f)}, 3, white); polyF({vec2(x, y - 7.5f), vec2(x + 8, y + 5.5f), vec2(x - 8, y + 5.5f)}, hex(C_NAVY)); drawn++; };
      icon(std::move(o));
      LabelOpt lo;
      lo.size = 17; lo.color = C_NAVY; lo.prio = 1;
      label(upper(p->name), x, y, lo, {C(0, 18, 1), C(0, -18, 1), C(12, 0, 0), C(-12, 0, 2)});
    }
    // ski-bus stops (Buses & train; the village's from far out, the rest fade in)
    if (layers[L_TRANSIT]) for (const Stop& b : busStops) {
      bool village = b.name == "Legacy Village";
      Icon o;
      o.kind = Ico::Bus; o.x = X(b.x); o.y = Z(b.z); o.r = IR; o.prio = village ? 2.3f : 4.f; o.alpha = village ? 1.f : float(fadeIn(s, 0.06)); o.wx = b.x; o.wz = b.z;
      o.label = "Ski bus" + std::string(DOT) + b.name; o.tip = {b.name, {"Ski bus stop"}};
      if (s >= 0.35 && !village) o.lab = b.name;
      o.labo.size = 13; o.labo.weight = 600; o.labo.color = C_BLUE; o.labo.prio = 5;
      icon(std::move(o));
    }
    // heli-ski (Pistes & lifts): the pad, the drop zones zoomed in
    if (layers[L_PISTES]) {
      if (hasHelipad) {
        Icon o;
        o.kind = Ico::Heli; o.x = X(helipad.x); o.y = Z(helipad.y); o.r = IR; o.prio = 2.5f; o.alpha = float(fadeIn(s, 0.04)); o.wx = helipad.x; o.wz = helipad.y; o.label = "Heli-ski";
        o.tip = {"Heli-ski", {"Helicopter pad" + std::string(DOT) + "flights to the drop zones"}};
        if (s >= 0.2) o.lab = "Heli-ski";
        o.labo.size = 14; o.labo.color = C_RED; o.labo.prio = 5;
        icon(std::move(o));
      }
      for (const Marker& m : drops) {
        Icon o;
        o.kind = Ico::Drop; o.x = X(m.x); o.y = Z(m.z); o.r = IR - 1.5f; o.prio = 7; o.alpha = float(fadeIn(s, 0.1)); o.wx = m.x; o.wz = m.z; o.label = m.label;
        o.tip = {m.label.empty() ? "Drop zone" : m.label, {"Heli-ski drop zone"}};
        if (s >= 0.3) o.lab = m.label;
        o.labo.size = 13; o.labo.weight = 600; o.labo.color = C_RED; o.labo.prio = 8;
        icon(std::move(o));
      }
    }
    if (layers[L_PLACES]) {
      for (const Hut& h : huts) {
        Icon o;
        o.kind = Ico::Hut; o.x = X(h.x); o.y = Z(h.z); o.r = IR; o.prio = 3; o.alpha = float(fadeIn(s, 0.05)); o.wx = h.x; o.wz = h.z; o.label = h.name; o.tip = {h.name, {"Mountain hut"}};
        if (s >= 0.3) o.lab = h.name;
        o.labo.size = 14; o.labo.color = 0x8f2f17; o.labo.prio = 5;
        icon(std::move(o));
      }
      for (const Svc& m : services) {
        Icon o;
        o.kind = m.kind; o.x = X(m.x); o.y = Z(m.z); o.r = IR; o.prio = 2; o.alpha = float(fadeIn(s, 0.045)); o.wx = m.x; o.wz = m.z; o.label = m.label; o.tip = {m.label, {m.what}};
        if (s >= 0.18) o.lab = m.label;
        o.labo.size = 14; o.labo.color = m.kind == Ico::Med ? 0xb01810 : m.kind == Ico::Police ? 0x1f3fa8 : 0x1f5fd6; o.labo.prio = 3; o.labo.alpha = float(fadeIn(s, 0.18)); o.labo.hasAlpha = true;
        icon(std::move(o));
      }
      for (const Marker& m : mk.secrets) {
        Icon o;
        o.kind = Ico::Secret; o.x = X(m.x); o.y = Z(m.z); o.r = IR - 1; o.prio = 4; o.alpha = float(fadeIn(s, 0.07)); o.wx = m.x; o.wz = m.z; o.label = m.label; o.tip = {m.label, {"Landmark" + std::string(DOT) + "found"}};
        if (s >= 0.3) o.lab = m.label;
        o.labo.size = 14; o.labo.color = 0x8a6200; o.labo.prio = 4;
        icon(std::move(o));
      }
    }
    if (layers[L_JOBS]) {
      auto job = [&](const Marker& m) {
        float x = X(m.x), y = Z(m.z);
        if (m.kind == "search") {
          if (!inView(x, y, 200)) return;
          float r = float(std::max(8.0, (m.r > 0 ? m.r : 30) * s));
          std::vector<vec2> c;
          for (int i = 0; i <= 48; i++) { float t = float(i) / 48 * 2 * PIf; c.push_back(vec2(x + std::cos(t) * r, y + std::sin(t) * r)); }
          dash(c, 2, hex(C_GOLD), 5, 4, false);
          spot(x, y, r, m.x, m.z, m.label.empty() ? "Search area" : m.label, {m.label.empty() ? "Search area" : m.label, {"Job" + std::string(DOT) + "search here"}});
        } else if (m.kind == "board") {
          Icon o;
          o.kind = Ico::Board; o.x = x; o.y = y; o.r = IR - 1.5f; o.prio = 7; o.alpha = float(fadeIn(s, 0.12)); o.wx = m.x; o.wz = m.z; o.label = m.label.empty() ? "Job board" : m.label;
          o.tip = {o.label, {m.what.empty() ? "Job board" : m.what}};
          if (s >= 0.5) o.lab = m.label;
          o.labo.size = 13; o.labo.weight = 600; o.labo.color = 0x6a3d17; o.labo.prio = 10;
          icon(std::move(o));
        } else {
          Icon o;
          o.kind = Ico::Job; o.x = x; o.y = y; o.r = IR; o.prio = 0.6f; o.wx = m.x; o.wz = m.z; o.label = m.label.empty() ? "Job" : m.label; o.tip = {o.label, {m.what.empty() ? "Job target" : m.what}};
          o.lab = m.label;
          o.labo.size = 14; o.labo.color = 0x9a6a00; o.labo.prio = 1;
          icon(std::move(o));
        }
      };
      for (const Marker& m : boards) job(m);
      for (const Marker& m : mk.jobs) job(m);
    }
    if (layers[L_MINE]) for (const Marker& m : mk.mine) {
      Ico kind = m.kind == "impound" ? Ico::Impound : m.kind == "heli" ? Ico::MyHeli : Ico::MyCar;
      Icon o;
      o.kind = kind; o.x = X(m.x); o.y = Z(m.z); o.r = IR; o.prio = 0.7f; o.wx = m.x; o.wz = m.z; o.label = m.label;
      o.tip = {m.label, {kind == Ico::Impound ? "Impounded" + std::string(DOT) + "at the police station" : kind == Ico::MyHeli ? "Your helicopter" : "Your car"}};
      o.lab = m.label;
      o.labo.size = 13.5f; o.labo.color = kind == Ico::Impound ? 0x4a5263 : 0x8a6a00; o.labo.prio = 1;
      icon(std::move(o));
    }
  }

  void drawTarget() {
    const Mark& t = owner->mark;
    if (!t.on) return;
    float x = X(t.x), y = Z(t.z);
    if (!inView(x, y, 0)) return;
    reserve(x, y, 16);
    LabelOpt o;
    o.size = 14; o.color = C_RED; o.prio = -1; o.force = true;
    o.size = 15;
    label(t.label, x, y, o, {C(0, -27, 1), C(0, 27, 1), C(21, 0, 0), C(-21, 0, 2)});
  }

  // ---------------------------------------------------------------- picking
  const Spot* spotAt(float px, float py) const {
    const Spot* best = nullptr;
    float bd = 1e9f;
    for (const auto* list : {&spots, &dynSpots}) for (const Spot& s : *list) {
      float dd = s.hasBox ? (px > s.box.x0 && px < s.box.x1 && py > s.box.y0 && py < s.box.y1 ? -9.f : 1e9f) : std::hypot(s.x - px, s.y - py) - s.r;
      if (dd < 10 && dd < bd) { bd = dd; best = &s; }
    }
    return best;
  }
  /// the line under the pointer (within 7 px): a piste, lift, road, the express, the railway or a race
  bool lineAt(float px, float py, Spot& out) const {
    const double s = vs, wx = vx + (px - W / 2) / s, wz = vz + (py - H / 2) / s;
    double bd = 7 / s;
    bool found = false;
    auto poly = [&](const std::vector<dvec2>& pts, const dvec2& lo, const dvec2& hi, size_t step = 1) {
      if (wx < lo.x - bd || wx > hi.x + bd || wz < lo.y - bd || wz > hi.y + bd) return false;
      bool hitIt = false;
      for (size_t i = step; i < pts.size(); i += step) {
        double dd = segDist(wx, wz, pts[i - step].x, pts[i - step].y, pts[i].x, pts[i].y);
        if (dd < bd) { bd = dd; hitIt = true; }
      }
      return hitIt;
    };
    const dvec2 none0(-1e18), none1(1e18);
    if (layers[L_PISTES]) {
      for (const Piste& p : pistes) if (poly(p.pts, p.lo, p.hi)) { const Piste* pp = &p; out = Spot(); out.label = p.name; out.tipFn = [this, pp] { return pisteTip(*pp); }; found = true; }
      for (const Lift& l : lifts) {
        double dd = segDist(wx, wz, l.bottom.x, l.bottom.y, l.top.x, l.top.y);
        if (dd < bd) { bd = dd; const Lift* lp = &l; out = Spot(); out.label = l.name; out.tipFn = [this, lp] { return liftTip(*lp); }; found = true; }
      }
    }
    if (layers[L_RACES]) for (const RaceM& r : races) if (poly(r.pts, none0, none1)) { const RaceM* rp = &r; out = Spot(); out.label = r.name; out.race = r.id; out.tipFn = [this, rp] { return raceTip(*rp); }; found = true; }
    if (layers[L_TRANSIT]) {
      auto rail = [&](const std::vector<RailPt>& Pp) {
        bool hitIt = false;
        for (size_t i = 1; i < Pp.size(); i++) { double dd = segDist(wx, wz, Pp[i - 1].x, Pp[i - 1].z, Pp[i].x, Pp[i].z); if (dd < bd) { bd = dd; hitIt = true; } }
        return hitIt;
      };
      if (rail(express)) { out = Spot(); out.label = expressName; out.tip = {expressName, {"Train", std::to_string(expressStops.size()) + " stations"}}; found = true; }
      if (rail(railway)) {
        std::string names;
        for (const StationM& q : railStops) names += (names.empty() ? "" : DOT) + q.name;
        out = Spot(); out.label = railName; out.tip = {railName, {"Railway", names}}; found = true;
      }
    }
    if (layers[L_ROADS] && wx > roadBox.x - bd && wx < roadBox.z + bd && wz > roadBox.y - bd && wz < roadBox.w + bd) {
      const TunnelM* tun = nullptr;
      double td = 1e18;
      for (const TunnelM& T : tunnels) for (size_t i = 1; i < T.pts.size(); i++) { double dd = segDist(wx, wz, T.pts[i - 1].x, T.pts[i - 1].y, T.pts[i].x, T.pts[i].y); if (dd < td) { td = dd; tun = &T; } }
      const RoadM* road = nullptr;
      for (const RoadM& r : roads) { if (r.kind == 4) continue; if (poly(r.pts, r.lo, r.hi)) road = &r; }
      if (tun && td < bd + 1.5 / s) {
        out = Spot(); out.label = tun->name; out.tip = {tun->name + DOT + std::to_string(int(std::lround(tun->length))) + " m", {"Road tunnel", tun->road}}; found = true;
      } else if (road) {
        std::string name = stripParen(road->name.empty() ? "Road" : road->name);
        out = Spot(); out.label = name; out.tip = {name, {road->what}};
        if (road->length > 0) out.tip.lines.push_back(fmtLen(road->length));
        found = true;
      }
    }
    if (found) { out.wx = wx; out.wz = wz; }
    return found;
  }

  void fitBounds() {
    double x0 = 1e18, x1 = -1e18, z0 = 1e18, z1 = -1e18;
    auto add = [&](double x, double z) { if (std::isfinite(x) && std::isfinite(z)) { x0 = std::min(x0, x); x1 = std::max(x1, x); z0 = std::min(z0, z); z1 = std::max(z1, z); } };
    if (roadBox.x < roadBox.z) { add(roadBox.x, roadBox.y); add(roadBox.z, roadBox.w); }
    for (const RaceM& e : races) { add(e.start.x, e.start.y); add(e.finish.x, e.finish.y); }
    for (const RailPt& p : express) add(p.x, p.z);
    for (const Stop& b : busStops) add(b.x, b.z);
    for (const Lift& l : lifts) { add(l.bottom.x, l.bottom.y); add(l.top.x, l.top.y); }
    if (x0 > x1) { minS = MIN_S; return; }
    double fit = std::min(W / std::max(500.0, x1 - x0), H / std::max(500.0, z1 - z0)) * 0.9;
    minS = std::max(0.004, std::min(MIN_S, fit));
  }
  void zoomAt(float px, float py, double k) {
    double wx = vx + (px - W / 2) / vs, wz = vz + (py - H / 2) / vs;
    vs = std::clamp(vs * k, minS, MAX_S);
    vx = wx - (px - W / 2) / vs;
    vz = wz - (py - H / 2) / vs;
  }

  /// the wheel, the buttons, a double click: on its way to k times the zoom, about (px, py)
  void zoomTo(float px, float py, double k) { zoomGoal = std::clamp((zoomGoal > 0 ? zoomGoal : vs) * k, minS, MAX_S); zoomAbout = vec2(px, py); gliding = false; }
  void glideTo(double x, double z) { glide = dvec2(x, z); gliding = true; zoomAbout = vec2(W / 2, H / 2); fling = vec2(0); }
  void still() { zoomGoal = 0; gliding = false; fling = vec2(0); }
  void moveView(double dt) {
    if (zoomGoal > 0) {
      const double r = std::log(zoomGoal / vs);
      if (std::fabs(r) < 0.0015) { zoomAt(zoomAbout.x, zoomAbout.y, zoomGoal / vs); zoomGoal = 0; }
      else zoomAt(zoomAbout.x, zoomAbout.y, std::exp(r * (1 - std::exp(-dt * 12))));
    }
    if (gliding) {
      const double k = 1 - std::exp(-dt * 9), dx = glide.x - vx, dz = glide.y - vz;
      if (std::hypot(dx, dz) * vs < 0.4) { vx = glide.x; vz = glide.y; gliding = false; }
      else { vx += dx * k; vz += dz * k; }
    }
    if (!dragging && glm::length(fling) > 6) { vx -= fling.x * dt / vs; vz -= fling.y * dt / vs; fling *= float(std::exp(-dt * 5.5)); }
  }

  /// trailmap.js locationName (main.js)
  std::string locationName(const dvec3& p) const {
    if (std::hypot(p.x, p.z) < 260) return "Legacy Village";
    for (const Hut& h : huts) if (std::hypot(p.x - h.x, p.z - h.z) < 140) return h.label.empty() ? "Summit \xC2\xB7 Gipfel H\xC3\xBCtte" : h.label;
    for (const Lift& l : lifts) if (l.hasMid && std::hypot(p.x - l.mid.x, p.z - l.mid.y) < 70 && !l.midName.empty()) return l.midName;
    double bd = 22;
    std::string best;
    for (const Piste& ps : pistes) {
      if (p.x < ps.lo.x - bd || p.x > ps.hi.x + bd || p.z < ps.lo.y - bd || p.z > ps.hi.y + bd) continue;
      for (size_t i = 1; i < ps.pts.size(); i++) { double dd = segDist(p.x, p.z, ps.pts[i - 1].x, ps.pts[i - 1].y, ps.pts[i].x, ps.pts[i].y); if (dd < bd) { bd = dd; best = ps.lane ? ps.name : ps.name + " piste"; } }
    }
    if (!best.empty()) return best;
    if (hasPark) for (size_t i = 1; i < parkLine.size(); i++) if (segDist(p.x, p.z, parkLine[i - 1].x, parkLine[i - 1].y, parkLine[i].x, parkLine[i].y) < parkHalf) return parkName;
    for (const RaceM& r : races) for (size_t i = 1; i < r.pts.size(); i++) if (segDist(p.x, p.z, r.pts[i - 1].x, r.pts[i - 1].y, r.pts[i].x, r.pts[i].y) < 12) return r.name + " course";
    return p.y > 900 ? "High Alpine \xC2\xB7 Off-piste" : "Backcountry";
  }

  /// the scale bar, its left end on (x, y) (drawable px), y its foot; in canvas px it takes 26 up
  void drawScale(float x, float y) {
    static const int steps[] = {50, 100, 200, 250, 500, 1000, 2000, 2500, 5000};
    int m = steps[0];
    for (int v : steps) if (v * vs <= 170) m = v;
    const float bw = std::round(float(m * vs) * d), bh = 6 * d, t = 2 * d;
    for (int k = 0; k < 2; k++) {
      const vec4 c = k ? hex(C_NAVY) : a(white, 0.9f);
      const float g = k ? 0.f : 1.5f * d;
      ui->rect(x - g, y - bh - g, t + 2 * g, bh + 2 * g, c); ui->rect(x + bw - t - g, y - bh - g, t + 2 * g, bh + 2 * g, c); ui->rect(x - g, y - t - g, bw + 2 * g, t + 2 * g, c);
    }
    char b[32];
    if (m >= 1000) std::snprintf(b, sizeof b, "%g km", m / 1000.0); else std::snprintf(b, sizeof b, "%d m", m);
    ui->textHalo(x + bw / 2, y - bh - 17 * d, 12.5f * d, UiFont::BodyBold, hex(C_NAVY), a(white, 0.92f), 2 * d, b, UiAlign::Center);
  }

  // ---------------------------------------------------------------- the route picker's map (travel.js)
  struct TvSpot { float x, y, r; int i; };
  std::vector<TvSpot> tvSpots;
  Box fitTo{0, 0, 10, 10};   // (the part of the window the panels leave free, canvas px)
  void tvFit() {
    double x0 = 1e18, x1 = -1e18, z0 = 1e18, z1 = -1e18;
    auto add = [&](double x, double z) { if (std::isfinite(x) && std::isfinite(z)) { x0 = std::min(x0, x); x1 = std::max(x1, x); z0 = std::min(z0, z); z1 = std::max(z1, z); } };
    for (const auto& s : tv.stops) add(s.x, s.z);
    for (const auto& dd : tv.dests) add(dd.x, dd.z);
    add(tv.from.x, tv.from.z);
    for (const auto& L : tv.lines) for (const dvec3& p : L) add(p.x, p.y);
    if (x0 > x1) { x0 = x1 = tv.from.x; z0 = z1 = tv.from.z; }
    const double pad = tv.chart ? 0.16 : 0.13, w = std::max(400.0, x1 - x0), h = std::max(300.0, z1 - z0);
    const double fw = std::max(80.f, fitTo.x1 - fitTo.x0), fh = std::max(80.f, fitTo.y1 - fitTo.y0);
    vs = std::clamp(std::min(fw * (1 - 1.5 * pad) / w, fh * (1 - 1.5 * pad) / h), 0.012, 1.2);
    vx = (x0 + x1) / 2 - (fitTo.x0 + fw / 2 - W / 2) / vs; vz = (z0 + z1) / 2 - (fitTo.y0 + fh / 2 - H / 2) / vs;
  }
  const RaceM* tvRaceOf(const std::string& race, const std::string& name) const {
    for (const RaceM& e : races) if ((!race.empty() && e.id == race) || e.name == name) return &e;
    return nullptr;
  }
  void tvDrawRoute() {
    const int style = tv.lineStyle;
    const TravelDest* dsel = tvFi >= 0 && tvFi < int(tv.dests.size()) ? &tv.dests[size_t(tvFi)] : nullptr;
    for (const auto& L : tv.lines) {
      if (style == 3) {
        std::vector<RailPt> rp;
        for (const dvec3& q : L) rp.push_back({q.x, q.y, q.z > 0.5});
        strokeExpress(rp, 5.5f);
        continue;
      }
      std::vector<dvec2> w2;
      for (const dvec3& q : L) w2.push_back(dvec2(q.x, q.y));
      std::vector<vec2> p = path(w2);
      stroke(p, style == 2 ? 7.f : 9.f, a(white, 0.96f));
      if (style == 1) { stroke(p, 5, hex(0x1b1f27)); dash(p, 1.8f, white, 5, 7, true); }
      else stroke(p, style == 2 ? 3.f : 4.5f, hex(style == 2 ? C_NAVY : C_BLUE));
    }
    if (dsel && dsel->path.size() > 1) {
      std::vector<vec2> p = path(dsel->path);
      if (dsel->transfer) { dash(p, 7, white, 2, 12, true); dash(p, 3.5f, hex(C_RED), 2, 12, true); }
      else {
        // the trip: red, with a slow march along it toward the stop
        stroke(p, 12, white);
        stroke(p, 6.5f, hex(C_RED));
        float off = float(std::fmod(now * 1000 / 45, 16.0));
        std::vector<vec2> q;
        // (lineDashOffset: the pattern shifted along the path by trimming its start)
        float skip = 16 - off, acc = 0;
        bool started = false;
        for (size_t i = 1; i < p.size(); i++) {
          float l = glm::length(p[i] - p[i - 1]);
          if (!started) {
            if (acc + l >= skip) { float t = (skip - acc) / std::max(l, 1e-4f); q.push_back(p[i - 1] + (p[i] - p[i - 1]) * t); q.push_back(p[i]); started = true; }
            acc += l;
          } else q.push_back(p[i]);
        }
        if (q.size() > 1) dash(q, 3, a(white, 0.95f), 3, 13, true);
      }
    }
    if (style == 3) tvDrawExpressRaces();
    const uint32_t ink = style == 1 ? 0x1b1f27 : style == 2 ? C_NAVY : style == 3 ? C_EXPRESS : C_BLUE;
    for (const auto& s : tv.stops) {
      float x = X(s.x), y = Z(s.z);
      if (!inView(x, y)) continue;
      int di = -1;
      for (size_t k = 0; k < tv.dests.size(); k++) if (tv.dests[k].name == s.name) { di = int(k); break; }
      bool here = s.name == tv.from.name, sel = di == tvFi && di >= 0;
      if (sel) { float ph = float(std::fmod(now / 1.3, 1.0)); ringS(x, y, 11 + ph * 20 - 1.25f, 2.5f, hex(C_RED, 0.55f * (1 - ph))); }
      float r = sel ? 10.f : here ? 8.5f : 7.5f;
      if (style == 3 && !sel && !here) expressStop(x, y, r, false);
      else {
        float lw = sel || here ? 3.f : 3.2f;
        disc(x, y, r + lw / 2, sel || here ? white : hex(ink));
        disc(x, y, r - lw / 2, sel ? hex(C_RED) : here ? hex(C_NAVY) : white);
      }
      if (here) disc(x, y, 3, white);
      reserve(x, y, r + 2);
      if (di >= 0) tvSpots.push_back({x, y, std::max(16.f, r + 6), di});
      LabelOpt o;
      if (sel) { o.size = 22; o.color = C_RED; o.prio = -2; o.force = true; label(upper(s.name), x, y, o, around(r + 2, 6)); }
      else if (here) { o.size = 16; o.color = C_NAVY; o.prio = -1; o.force = true; label("YOU ARE HERE", x, y, o, around(r + 2, 6)); }
      else { o.size = 16; o.color = di >= 0 && tv.dests[size_t(di)].color ? (tv.dests[size_t(di)].color == 0x141414 ? 0x161616 : tv.dests[size_t(di)].color) : ink; o.prio = 0; label(s.name, x, y, o, around(r + 2, 6)); }
    }
  }
  void tvDrawExpressRaces() {
    const TravelDest* dsel = tvFi >= 0 && tvFi < int(tv.dests.size()) ? &tv.dests[size_t(tvFi)] : nullptr;
    const RaceM* focus = dsel ? tvRaceOf(dsel->race, dsel->name) : nullptr;
    for (const auto& s : tv.stops) {
      const RaceM* e = nullptr;
      for (const auto& q : tv.dests) if (q.name == s.name) e = tvRaceOf(q.race, q.name);
      if (!e) e = tvRaceOf(s.course, s.name);
      if (!e) continue;
      float x = X(s.x), y = Z(s.z);
      auto link = [&](const dvec2& t) {
        std::vector<vec2> p = {vec2(x, y), vec2(X(t.x), Z(t.y))};
        dash(p, 5.5f, white, 0.1f, 5.5f, true);
        dash(p, 3, hex(e->color), 0.1f, 5.5f, true);
      };
      link(e->finish);
      if (e == focus) link(e->start);
    }
    for (const RaceM& e : races) {
      float fx = X(e.finish.x), fy = Z(e.finish.y), x = X(e.start.x), y = Z(e.start.y);
      if (inView(fx, fy)) { finishMark(fx, fy, 7, e.color); reserve(fx, fy, 6); }
      if (!inView(x, y)) continue;
      float r = &e == focus ? 11.f : 8.5f, cy = racePin(x, y, r, e.color);
      boxes.push_back({x - r - 2, cy - r - 2, x + r + 2, y + 1});
      if (&e == focus) { LabelOpt o; o.size = 14; o.color = e.color; o.prio = -1; label(upper(e.diff) + DOT + "START", x, cy, o, around(r + 1, 5)); }
    }
  }
  /// travel.js drawChart(): the pilot's chart: range rings and a compass rose round the helipad, flight lines to each zone
  void tvDrawChart() {
    const float hx = X(tv.from.x), hy = Z(tv.from.z), R = 46;
    const TravelDest* dsel = tvFi >= 0 && tvFi < int(tv.dests.size()) ? &tv.dests[size_t(tvFi)] : nullptr;
    // range rings every km, labelled where they leave the top of the rose
    for (int km = 1; km <= 6; km++) {
      const float r = float(km * 1000 * vs);
      if (r > std::hypot(W, H)) break;
      std::vector<vec2> c;
      const int N = std::clamp(int(r * 0.5f), 48, 240);
      for (int i = 0; i <= N; i++) { float t = float(i) / N * 6.2831853f; c.push_back(vec2(hx + std::cos(t) * r, hy + std::sin(t) * r)); }
      dash(c, 1.4f, hex(C_BLUE, 0.45f), 2, 6);
      const float lx = hx + r * std::cos(-PIf * 0.32f), ly = hy + r * std::sin(-PIf * 0.32f);
      if (inView(lx, ly)) { LabelOpt o; o.size = 13; o.color = C_BLUE; o.alpha = 0.75f; o.hasAlpha = true; o.prio = 8; label(std::to_string(km) + " KM", lx, ly, o, {C(0, 0, 1)}); }
    }
    // compass rose: ticks every 10 degrees, longer every 30, N up (map north is -z)
    ringS(hx, hy, R - 0.6f, 1.2f, hex(C_NAVY, 0.7f));
    for (int ang = 0; ang < 360; ang += 10) {
      const float t = float(ang) * PIf / 180, l = ang % 90 == 0 ? 12.f : ang % 30 == 0 ? 8.f : 4.f;
      line(hx + std::sin(t) * R, hy - std::cos(t) * R, hx + std::sin(t) * (R - l), hy - std::cos(t) * (R - l), 1.2f, hex(C_NAVY, 0.7f), false);
    }
    polyF({vec2(hx, hy - R - 11), vec2(hx + 5, hy - R - 1), vec2(hx - 5, hy - R - 1)}, hex(C_RED));
    text("N", hx, hy - R - 21 - 7, 14, UiFont::CondItalic, hex(C_NAVY), 1, a(white, 0.95f), 1.5f);
    boxes.push_back({hx - R - 4, hy - R - 30, hx + R + 4, hy + R + 4});
    // flight lines: thin dashed to every zone, the planned one solid red with an arrowhead
    for (size_t i = 0; i < tv.dests.size(); i++) {
      const TravelDest& q = tv.dests[i];
      if (!std::isfinite(q.x) || &q == dsel) continue;
      dash({vec2(hx, hy), vec2(X(q.x), Z(q.z))}, 1.6f, hex(C_NAVY, 0.42f), 6, 7);
    }
    if (dsel && std::isfinite(dsel->x)) {
      const float x = X(dsel->x), y = Z(dsel->z), len = std::hypot(x - hx, y - hy), ux = (x - hx) / std::max(1e-3f, len), uy = (y - hy) / std::max(1e-3f, len);
      const float ex = x - ux * 14, ey = y - uy * 14, sx = hx + ux * R, sy = hy + uy * R;
      if (len > R + 14) {
        line(sx, sy, ex, ey, 8, white);
        line(sx, sy, ex, ey, 3.5f, hex(C_RED));
        // (the white dots running along it)
        const float span = std::hypot(ex - sx, ey - sy), off = float(std::fmod(now * 25.0, 16.0));
        for (float t = off; t < span; t += 16) disc(sx + ux * t, sy + uy * t, 1, white);
      }
      polyS({vec2(ex + ux * 6, ey + uy * 6), vec2(ex - ux * 9 - uy * 7, ey - uy * 9 + ux * 7), vec2(ex - ux * 9 + uy * 7, ey - uy * 9 - ux * 7)}, 2, white);
      polyF({vec2(ex + ux * 6, ey + uy * 6), vec2(ex - ux * 9 - uy * 7, ey - uy * 9 + ux * 7), vec2(ex - ux * 9 + uy * 7, ey - uy * 9 - ux * 7)}, hex(C_RED));
      // heading + distance by the line's middle
      const double km = std::hypot(dsel->x - tv.from.x, dsel->z - tv.from.z) / 1000;
      const int brg = int(std::lround(std::fmod(std::atan2(dsel->x - tv.from.x, -(dsel->z - tv.from.z)) * 180 / PI + 360, 360.0))) % 360;
      char b[48];
      std::snprintf(b, sizeof b, "%03d\xC2\xB0  \xC2\xB7  %.1f km", brg, km);
      float ang = std::atan2(uy, ux);
      if (ang > PIf / 2) ang -= PIf; else if (ang < -PIf / 2) ang += PIf;
      const float nx = -std::sin(ang), ny = std::cos(ang);
      LabelOpt o; o.size = 16; o.color = C_RED; o.prio = -1; o.force = true;
      label(b, (hx + x) / 2, (hy + y) / 2, o, {C(nx * 14, ny * 14 - 8, 1), C(-nx * 14, -ny * 14 - 8, 1)});
    }
    // the helipad
    disc(hx, hy, 11 + 1.25f, hex(C_RED)); disc(hx, hy, 11 - 1.25f, white);
    text("H", hx, hy - 7.5f, 15, UiFont::CondItalic, hex(C_RED), 1);
    { LabelOpt o; o.size = 15; o.color = C_RED; o.prio = -1; o.force = true; label("HELI-SKI BASE", hx, hy, o, {C(0, R + 16, 1), C(R + 10, 0, 0), C(-R - 10, 0, 2)}); }
    // drop zones: peaks; the planned one red and breathing
    for (size_t i = 0; i < tv.dests.size(); i++) {
      const TravelDest& q = tv.dests[i];
      if (!std::isfinite(q.x)) continue;
      const float x = X(q.x), y = Z(q.z);
      const bool sel = &q == dsel;
      if (!inView(x, y)) continue;
      if (sel) { float ph = float(std::fmod(now / 1.3, 1.0)); ringS(x, y, 12 + ph * 22 - 1.25f, 2.5f, hex(C_RED, 0.55f * (1 - ph))); }
      const float k = sel ? 11.f : 8.f;
      polyF({vec2(x, y - k), vec2(x + k * 0.95f, y + k * 0.7f), vec2(x - k * 0.95f, y + k * 0.7f)}, sel ? hex(C_RED) : white);
      polyS({vec2(x, y - k), vec2(x + k * 0.95f, y + k * 0.7f), vec2(x - k * 0.95f, y + k * 0.7f)}, 2.5f, sel ? white : hex(C_RED));
      reserve(x, y, k + 2);
      tvSpots.push_back({x, y, 18, int(i)});
      LabelOpt o;
      if (sel) { o.size = 22; o.color = C_RED; o.prio = -2; o.force = true; label(upper(q.name), x, y, o, around(k + 2, 6)); }
      else { o.size = 16; o.color = 0x8f1414; o.prio = 0; label(q.name, x, y, o, around(k + 2, 6)); }
    }
  }
  /// travel.js draw(): the quiet map under the line
  void tvDrawMap(const dvec3& you, double heading) {
    drawRelief();
    boxes = panels; queue.clear(); spots.clear(); icons.clear(); pins.clear(); tvSpots.clear();
    fillRect(0, 0, W, H, tv.chart ? hex(0xfafcff, 0.42f) : a(white, 0.22f));   // a soft wash calms the relief so the line reads first (more on the pilot's chart)
    if (tv.chart) {   // a 1 km grid
      const double STEP = 1000, wx0 = vx - W / 2 / vs, wx1 = vx + W / 2 / vs, wz0 = vz - H / 2 / vs, wz1 = vz + H / 2 / vs;
      for (double gx = std::ceil(wx0 / STEP) * STEP; gx <= wx1; gx += STEP) fillRect(std::round(X(gx)), 0, 1, H, hex(C_BLUE, 0.13f));
      for (double gz = std::ceil(wz0 / STEP) * STEP; gz <= wz1; gz += STEP) fillRect(0, std::round(Z(gz)), W, 1, hex(C_BLUE, 0.13f));
    }
    drawVillage();
    ui->pushAlpha(tv.chart ? 0.35f : 0.55f);
    for (const Piste& p : pistes) if (boxVisible(p.lo, p.hi)) stroke(path(p.pts), 2.6f, hex(PISTE_COLORS[p.diff]));
    ui->popAlpha();
    ui->pushAlpha(0.6f);
    for (const Lift& l : lifts) { float ax = X(l.bottom.x), ay = Z(l.bottom.y), bx = X(l.top.x), by = Z(l.top.y); if (segVisible(vec2(ax, ay), vec2(bx, by), 4)) line(ax, ay, bx, by, 1.4f, hex(C_NAVY)); }
    ui->popAlpha();
    if (tv.lineStyle == 3) { std::string keep = hotRace; hotRace.clear(); drawRaceLines(); hotRace = keep; }
    for (const Peak& p : peaks) {
      float x = X(p.x), y = Z(p.z);
      if (!inView(x, y)) continue;
      polyS({vec2(x, y - 6), vec2(x + 6, y + 4), vec2(x - 6, y + 4)}, 3, white);
      polyF({vec2(x, y - 6), vec2(x + 6, y + 4), vec2(x - 6, y + 4)}, hex(C_NAVY));
      reserve(x, y, 7);
      LabelOpt o;
      o.size = 15; o.color = C_NAVY; o.alpha = 0.8f; o.prio = 6;
      label(upper(p.name), x, y, o, {C(0, 16, 1), C(0, -16, 1), C(11, 0, 0), C(-11, 0, 2)});
    }
    if (tv.chart) tvDrawChart(); else tvDrawRoute();
    drawYou(you, heading);
    reserveYou(you);
  }

  // ---------------------------------------------------------------- the legend's symbols
  enum class Sym { Sw, Gondola, Chair, Park, Pin, Finish, Tape, Road, Scenic, Ring, Express, XTunnel, Icon, You, Peak, MarkS, Cluster, XStop, PNum, Way };
  struct LegRow { Sym sym; uint32_t col; Ico ico; const char* label; };
  /// draws a legend symbol in its box (x, y = top-left in drawable px; cw x ch drawable px)
  void legendSym(const LegRow& r, float x, float y, float cw, float ch) {
    const float cx = x + cw / 2, cy = y + ch / 2;
    // (the canvas icons are drawn with the map's own code in a 24 x 20 CSS px box: a temporary canvas origin)
    float sox = ox, soy = oy;
    ox = cx - 12 * d; oy = cy - 10 * d;
    switch (r.sym) {
      case Sym::Sw:
        ui->roundRect(x - 3 * d, cy - 3.5f * u - 3 * d, cw + 6 * d, 7 * u + 6 * d, 99 * u, hex(C_BLUE, 0.12f));
        ui->roundRect(x - 2 * d, cy - 3.5f * u - 2 * d, cw + 4 * d, 7 * u + 4 * d, 99 * u, white);
        ui->roundRect(x, cy - 3.5f * u, cw, 7 * u, 99 * u, hex(r.col));
        break;
      case Sym::Gondola:
        line(1, 10, 23, 10, 6, white); line(1, 10, 23, 10, 2.8f, hex(C_NAVY));
        for (float tx : {7.f, 17.f}) { disc(tx, 10, 4.1f, white); disc(tx, 10, 3, hex(C_NAVY)); disc(tx, 10, 1.2f, white); }
        break;
      case Sym::Chair:
        line(1, 10, 23, 10, 5.2f, white); line(1, 10, 23, 10, 2, hex(C_NAVY));
        for (float tx : {5.f, 12.f, 19.f}) line(tx, 6.4f, tx, 13.6f, 1.6f, hex(C_NAVY));
        break;
      case Sym::Way: line(2, 10, 22, 10, 7.5f, hex(C_NAVY)); line(2, 10, 22, 10, 4.6f, hex(C_ROUTE)); for (float tx : {5.f, 12.f, 19.f}) disc(tx, 10, 1.3f, hex(C_NAVY)); break;
      case Sym::Park: ui->polyAA({vec2(cx, cy - 7 * u), vec2(cx + 7 * u, cy), vec2(cx, cy + 7 * u), vec2(cx - 7 * u, cy)}, hex(C_PARK)); break;
      case Sym::Pin: { float rr = 7.5f * u / d; racePin(12, 10 + rr * 1.75f * 0.5f + rr * 0.35f, rr * 0.82f, r.col); break; }
      case Sym::Finish: finishMark(12, 10, 12 * u / d * 0.8f, C_NAVY); break;
      case Sym::Tape:
        ui->roundRect(x - 6 * u, cy - 9 * u, cw + 12 * u, 18 * u, 99 * u, hex(r.col, 0.18f));
        ui->roundRect(x - 2 * d, cy - 3 * u - 2 * d, cw + 4 * d, 6 * u + 4 * d, 99 * u, white);
        ui->roundRect(x, cy - 3 * u, cw, 6 * u, 99 * u, hex(r.col));
        for (float tx = x + u; tx + 3 * u <= x + cw; tx += 8 * u) ui->rect(tx, cy - d, 3 * u, 2 * d, a(white, 0.92f));
        break;
      case Sym::Road: case Sym::Scenic:
        ui->roundRect(x - 2.5f * d, cy - 2.5f * u - 2.5f * d, cw + 5 * d, 5 * u + 5 * d, 99 * u, hex(C_BLUE, 0.12f));
        ui->roundRect(x - 1.5f * d, cy - 2.5f * u - 1.5f * d, cw + 3 * d, 5 * u + 3 * d, 99 * u, white);
        ui->roundRect(x, cy - 2.5f * u, cw, 5 * u, 99 * u, hex(r.sym == Sym::Road ? 0x6f7788 : 0xc9811a));
        break;
      case Sym::Ring: ui->circle(cx, cy, 7 * u, hex(0xc9811a)); ui->circle(cx, cy, 3.5f * u, white); break;
      case Sym::Express:
        ui->rect(x - 2 * d, cy - 3 * u - 2 * d, cw + 4 * d, 6 * u + 4 * d, white);
        ui->rect(x, cy - 3 * u, cw, 6 * u, hex(C_EXPRESS));
        ui->rect(x, cy - 0.75f * d, cw, 1.5f * d, white);
        break;
      case Sym::XTunnel:
        for (float tx = x; tx < x + cw; tx += 10 * u) ui->rect(tx, cy - 2 * u, std::min(6 * u, x + cw - tx), 4 * u, hex(C_EXPRESS, 0.6f));
        break;
      case Sym::Icon: mapIcon(r.ico, 12, 10, 8); break;
      case Sym::You: arrow(12, 10, -PIf / 2 + PIf / 2, 0.62f); break;
      case Sym::Peak: polyS({vec2(12, 3), vec2(19.5f, 16), vec2(4.5f, 16)}, 3, white); polyF({vec2(12, 3), vec2(19.5f, 16), vec2(4.5f, 16)}, hex(C_NAVY)); break;
      case Sym::MarkS: ringS(12, 10, 6.5f - 1.25f, 2.5f, hex(C_RED)); break;
      case Sym::Cluster: clusterBadge(12, 10, 3, 8); break;
      case Sym::XStop: expressStop(12, 10, 6.5f, false); break;
      case Sym::PNum: pisteBadge(12, 10, 7, PISTE_COLORS[1], 4); break;
    }
    ox = sox; oy = soy;
  }
};

// ============================================================================ TrailMap
TrailMap::TrailMap() : m_(std::make_unique<Impl>()) { m_->owner = this; }
TrailMap::~TrailMap() {
  if (m_->dev) for (auto& [k, t] : m_->tiles) if (t.tex) m_->dev->destroy(t.tex);
}

bool TrailMap::layer(int i) const { return i >= 0 && i < 7 && m_->layers[i]; }
void TrailMap::setLayer(int i, bool on) { if (i >= 0 && i < 7) m_->layers[i] = on; }
void TrailMap::setView(double x, double z, double s) { m_->vx = x; m_->vz = z; m_->vs = std::clamp(s, 0.004, MAX_S); m_->still(); }
void TrailMap::showLegend(bool on) { m_->legendOpen = on; }
bool TrailMap::reliefReady() const { return m_->missing == 0 && m_->pending.empty(); }
void TrailMap::buildRelief(JobSystem& jobs, const World& world, gfx::Device& dev) { m_->jobs = &jobs; m_->world = &world; m_->dev = &dev; }

void TrailMap::load(platform::Platform& p, const AssetPaths& paths, const World& world, const Transport& t, Lifts& lifts) {
  Impl& M = *m_;
  M.world = &world;
  M.transport = &t;
  auto bounds = [](const std::vector<dvec2>& pts, dvec2& lo, dvec2& hi) { lo = dvec2(1e18); hi = dvec2(-1e18); for (const dvec2& q : pts) { lo = glm::min(lo, q); hi = glm::max(hi, q); } };
  std::vector<uint8_t> b;
  if (paths.readData(p, "world.json", b)) {
    auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
    if (!j.is_discarded() && j.contains("layout")) {
      int idx = 0;
      for (auto& q : j["layout"]["pistes"]) {
        Impl::Piste pl;
        idx++;
        pl.name = q.value("name", std::string());
        pl.diff = std::clamp(q.value("diff", 1), 0, 3);
        pl.number = q.contains("number") && q["number"].is_number() ? q["number"].get<int>() : idx;
        pl.lane = q.value("lane", false);
        for (auto& pt : q["pts"]) pl.pts.push_back(dvec2(pt[0].get<double>(), pt[1].get<double>()));
        bounds(pl.pts, pl.lo, pl.hi);
        if (pl.pts.size() < 2) continue;
        // (from the top down)
        if (world.height(pl.pts.front().x, pl.pts.front().y) < world.height(pl.pts.back().x, pl.pts.back().y)) std::reverse(pl.pts.begin(), pl.pts.end());
        M.pistes.push_back(std::move(pl));
      }
      if (j["layout"].contains("drags")) for (auto& q : j["layout"]["drags"]) {   // (the button lifts of the beginners' hills)
        Impl::Lift L;
        L.name = q.value("name", std::string("Button lift")); L.gondola = false; L.drag = true;
        L.bottom = dvec2(q["b"][0].get<double>(), q["b"][1].get<double>()); L.top = dvec2(q["t"][0].get<double>(), q["t"][1].get<double>());
        L.L = glm::length(L.top - L.bottom); L.speed = 2.6;
        M.lifts.push_back(std::move(L));
      }
      for (auto& h : j["layout"]["huts"]) M.huts.push_back({h.value("name", std::string("Hut")), "", h.value("x", 0.0), h.value("z", 0.0)});
    }
  }
  for (size_t i = 0; i < M.pistes.size(); i++) M.pisteOrder.push_back(int(i));
  std::stable_sort(M.pisteOrder.begin(), M.pisteOrder.end(), [&](int x, int y) { return M.pistes[size_t(x)].diff < M.pistes[size_t(y)].diff; });
  for (const LiftLine& l : lifts.lines()) {
    Impl::Lift L;
    L.name = l.name; L.gondola = l.gondola; L.bottom = dvec2(l.bottom.x, l.bottom.z); L.top = dvec2(l.top.x, l.top.z);
    L.hasMid = l.hasMid; L.mid = dvec2(l.mid.x, l.mid.z); L.midName = l.mid.name;
    L.topName = l.topName; L.bottomName = l.bottomName; L.price = l.price; L.L = l.L; L.midU = l.mid.u; L.speed = std::max(1.0, l.cfg.speed);
    M.lifts.push_back(std::move(L));
  }
  // the roads as the map draws them (map.json, tools/export_map.mjs); without it: the network's centre lines, unnamed
  bool haveMap = false;
  b.clear();
  if (paths.readData(p, "map.json", b)) {
    auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
    if (!j.is_discarded()) {
      haveMap = true;
      auto flat2 = [](const nlohmann::json& a, std::vector<dvec2>& out) { for (size_t i = 0; i + 1 < a.size(); i += 2) out.push_back(dvec2(a[i].get<double>(), a[i + 1].get<double>())); };
      for (auto& r : j.value("roads", nlohmann::json::array())) {
        Impl::RoadM R;
        R.name = r.value("name", std::string()); R.what = r.value("what", std::string("Valley road")); R.kind = r.value("kind", 0); R.length = r.value("length", 0.0);
        flat2(r["pts"], R.pts);
        bounds(R.pts, R.lo, R.hi);
        if (R.pts.size() > 1) M.roads.push_back(std::move(R));
      }
      for (auto& n : j.value("roadLabels", nlohmann::json::array())) {
        Impl::RoadLabel L;
        L.name = n.value("name", std::string()); L.length = n.value("length", 0.0); L.scenic = n.value("scenic", false); L.minor = n.value("minor", false);
        for (auto& q : n["pts"]) L.pts.push_back(dvec3(q[0].get<double>(), q[1].get<double>(), q[2].get<double>()));
        M.roadLabels.push_back(std::move(L));
      }
      for (auto& tn : j.value("tunnels", nlohmann::json::array())) {
        Impl::TunnelM T;
        T.name = tn.value("name", std::string("Tunnel")); T.road = tn.value("road", std::string("Road")); T.length = tn.value("length", 0.0);
        flat2(tn["pts"], T.pts);
        for (int e = 0; e < 2; e++) T.ends[e] = glm::dvec4(tn["ends"][size_t(e)][0].get<double>(), tn["ends"][size_t(e)][1].get<double>(), tn["ends"][size_t(e)][2].get<double>(), tn["ends"][size_t(e)][3].get<double>());
        M.tunnels.push_back(std::move(T));
      }
      for (auto& q : j.value("rings", nlohmann::json::array())) M.rings.push_back({q.value("x", 0.0), q.value("z", 0.0), q.value("R", 15.0), q.value("name", std::string())});
      for (auto& q : j.value("lots", nlohmann::json::array()))
        M.lots.push_back({q.value("x", 0.0), q.value("z", 0.0), q.value("hw", 10.0), q.value("hd", 8.0), q.value("ux", 1.0), q.value("uz", 0.0), q.value("vx", 0.0), q.value("vz", 1.0),
                          q.value("name", std::string()), q.value("size", std::string()), q.value("depot", false)});
      if (j.contains("roadBox")) M.roadBox = glm::dvec4(j["roadBox"][0].get<double>(), j["roadBox"][1].get<double>(), j["roadBox"][2].get<double>(), j["roadBox"][3].get<double>());
      for (auto& q : j.value("peaks", nlohmann::json::array())) M.peaks.push_back({q.value("id", std::string()), q.value("name", std::string()), q.value("x", 0.0), q.value("z", 0.0), q.value("h", 0.0)});
      for (auto& q : j.value("village", nlohmann::json::array())) M.village.push_back(dvec2(q[0].get<double>(), q[1].get<double>()));
      if (j.contains("huts")) { M.huts.clear(); for (auto& h : j["huts"]) M.huts.push_back({h.value("name", std::string("Hut")), h.value("label", std::string()), h.value("x", 0.0), h.value("z", 0.0)}); }
      if (j.contains("park")) {
        const auto& pk = j["park"];
        M.hasPark = true; M.parkName = pk.value("name", std::string("Legacy Park")); M.parkHalf = pk.value("halfWidth", 17.0);
        flat2(pk["line"], M.parkLine); flat2(pk["features"], M.parkFeatures);
        if (pk.contains("drop") && pk["drop"].is_object()) { M.hasParkDrop = true; M.parkDrop = dvec2(pk["drop"].value("x", 0.0), pk["drop"].value("z", 0.0)); }
      }
      for (auto& q : j.value("drops", nlohmann::json::array())) { Marker m; m.x = q.value("x", 0.0); m.z = q.value("z", 0.0); m.kind = "drop"; m.label = q.value("label", std::string()); M.drops.push_back(std::move(m)); }
      if (j.contains("chaletVillage")) {
        M.hasChaletV = true; M.chaletV = dvec2(j["chaletVillage"].value("x", 0.0), j["chaletVillage"].value("z", 0.0)); M.chaletCount = j["chaletVillage"].value("n", 18);
        if (j["chaletVillage"].contains("road")) flat2(j["chaletVillage"]["road"], M.chaletRoad);
      }
      if (j.contains("hospital")) M.services.push_back({j["hospital"].value("x", 0.0), j["hospital"].value("z", 0.0), "Medical centre", "Hospital", Ico::Med});
      if (!t.hasAutohaus && j.contains("rental")) M.services.push_back({j["rental"].value("x", 0.0), j["rental"].value("z", 0.0), "Autohaus", "Cars to rent and buy", Ico::Car});
    }
  }
  if (!haveMap) {
    SL_WARN("trail map: map.json missing (node native/tools/export_map.mjs): roads without names, no summits");
    for (const Road& r : t.roads) {
      Impl::RoadM R;
      R.kind = r.ring ? 4 : r.scenic && !r.chalet ? 1 : r.access || r.chalet ? 2 : 0; R.length = r.length;
      R.what = r.scenic && !r.chalet ? "Scenic road" : r.access ? "Car park access" : r.chalet ? "Chalet road" : "Valley road";
      for (int i = 0; i < r.n; i += 2) R.pts.push_back(dvec2(r.X[size_t(i)], r.Z[size_t(i)]));
      if (r.n > 0) R.pts.push_back(dvec2(r.X[size_t(r.n - 1)], r.Z[size_t(r.n - 1)]));
      bounds(R.pts, R.lo, R.hi);
      if (R.pts.size() > 1) { M.roadBox = glm::dvec4(std::min(M.roadBox.x, R.lo.x), std::min(M.roadBox.y, R.lo.y), std::max(M.roadBox.z, R.hi.x), std::max(M.roadBox.w, R.hi.y)); M.roads.push_back(std::move(R)); }
    }
    for (const Lot& L : t.lots) if (!L.building || L.depot) M.lots.push_back({L.x, L.z, L.hw, L.hd, L.ux, L.uz, L.vx, L.vz, L.name, "", L.depot});
    for (const Lot& L : t.lots) if (L.hospital) M.services.push_back({L.ex != 0 ? L.ex : L.x, L.ez != 0 ? L.ez : L.z, "Medical centre", "Hospital", Ico::Med});
    M.village = {{-40, -18}, {15, -50}, {62, 34}, {-74, 44}, {100, -34}, {-108, -60}, {22, 92}, {-36, 108}, {118, 70}, {-128, 22}};
  }
  // The roads are drawn where the game's are (the network with the village's own streets), named by the export's nearest
  // line; an end that stops just short of another road is carried on to it.
  if (haveMap && !t.roads.empty()) {
    std::vector<Impl::RoadM> named = std::move(M.roads);
    M.roads.clear();
    b.clear();
    if (paths.readData(p, "village.json", b)) {
      auto j = nlohmann::json::parse(b.begin(), b.end(), nullptr, false);
      if (!j.is_discarded()) for (auto& r : j.value("roads", nlohmann::json::array())) {
        Impl::RoadM R;
        R.name = r.value("name", std::string()); R.what = "Village street"; R.kind = 2;
        if (r.contains("pts")) for (auto& q : r["pts"]) R.pts.push_back(dvec2(q[0].get<double>(), q[1].get<double>()));
        if (R.pts.size() > 1) named.push_back(std::move(R));
      }
    }
    auto distTo = [](const dvec2& q, const std::vector<dvec2>& pts) {
      double m = 1e18;
      for (size_t i = 1; i < pts.size(); i++) m = std::min(m, segDist(q.x, q.y, pts[i - 1].x, pts[i - 1].y, pts[i].x, pts[i].y));
      return m;
    };
    for (const Road& r : t.roads) {
      if (r.n < 2) continue;
      Impl::RoadM R;
      const int step = std::max(1, int(6 * double(r.n) / std::max(6.0, r.length)));
      for (int i = 0; i < r.n - 1; i += r.ring ? 1 : step) R.pts.push_back(dvec2(r.X[size_t(i)], r.Z[size_t(i)]));
      R.pts.push_back(dvec2(r.X[size_t(r.n - 1)], r.Z[size_t(r.n - 1)]));
      R.length = r.length;
      const Impl::RoadM* like = nullptr;
      double bd = 9;
      for (const Impl::RoadM& q : named) {
        if ((q.kind == 4) != r.ring || (q.what == "Village street") != r.village) continue;
        double m = 0;
        for (int k = 1; k < 10; k++) m += distTo(R.pts[R.pts.size() * size_t(k) / 10], q.pts) / 9;
        if (m < bd) { bd = m; like = &q; }
      }
      if (like) { R.name = like->name; R.what = like->what; R.kind = like->kind; }
      else {
        R.kind = r.ring ? 4 : r.village ? 2 : r.scenic && !r.chalet ? 1 : r.access || r.chalet ? 2 : 0;
        R.what = r.village ? "Village street" : r.scenic && !r.chalet ? "Scenic road" : r.chalet ? "Chalet road" : r.access ? "Car park access" : "Valley road";
      }
      M.roads.push_back(std::move(R));
    }
    for (size_t i = 0; i < M.roads.size(); i++) {
      if (M.roads[i].kind == 4) continue;
      for (int e = 0; e < 2; e++) {
        std::vector<dvec2>& P0 = M.roads[i].pts;
        const dvec2 q = e ? P0.back() : P0.front();
        dvec2 to = q;
        double nd = 16;
        for (size_t k = 0; k < M.roads.size(); k++) if (k != i) for (const dvec2& v : M.roads[k].pts) if (const double dd = glm::length(v - q); dd < nd) { nd = dd; to = v; }
        if (nd > 0.5 && nd < 16) P0.insert(e ? P0.end() : P0.begin(), to);
      }
    }
    for (Impl::RoadM& R : M.roads) {
      bounds(R.pts, R.lo, R.hi);
      M.roadBox = glm::dvec4(std::min(M.roadBox.x, R.lo.x), std::min(M.roadBox.y, R.lo.y), std::max(M.roadBox.z, R.hi.x), std::max(M.roadBox.w, R.hi.y));
      if (R.what != "Village street" || R.name.empty()) continue;
      // (a village street's name along it, a try every 24 m)
      Impl::RoadLabel L;
      L.name = R.name; L.length = R.length; L.minor = true;
      double acc = 12;
      for (size_t i = 1; i < R.pts.size(); i++) {
        acc += glm::length(R.pts[i] - R.pts[i - 1]);
        if (acc < 24) continue;
        acc = 0;
        const dvec2 g = R.pts[std::min(i + 2, R.pts.size() - 1)] - R.pts[i >= 3 ? i - 3 : 0];
        L.pts.push_back(dvec3(R.pts[i].x, R.pts[i].y, std::atan2(g.y, g.x)));
      }
      if (!L.pts.empty()) M.roadLabels.push_back(std::move(L));
    }
  }
  // the railways: a point every ~16 m with its tunnel flag
  auto railPts = [&](const Line& L, const std::vector<Span>& tunnels, std::vector<Impl::RailPt>& out) {
    if (L.n < 2) return;
    int step = std::max(1, int(16 / std::max(0.5, L.step)));
    for (int i = 0; i < L.n; i += step) {
      double s = i * L.step;
      bool in = false;
      for (const Span& sp : tunnels) in = in || (s >= sp.s0 && s <= sp.s1);
      out.push_back({L.X[size_t(i)], L.Z[size_t(i)], in});
    }
    if (L.ring && !out.empty()) out.push_back(out.front());
  };
  if (t.express.ok) {
    railPts(t.express.line, t.express.tunnels, M.express);
    if (!t.express.name.empty()) M.expressName = t.express.name;
    for (const auto& st : t.express.stations) M.expressStops.push_back({st.id, st.name, st.course, st.pos.x, st.pos.z, st.hasBoard ? st.board.x : st.pos.x, st.hasBoard ? st.board.y : st.pos.z});
  }
  if (t.rail.ok) {
    railPts(t.rail.line, t.rail.tunnels, M.railway);
    if (!t.rail.name.empty()) M.railName = t.rail.name;
    for (const auto& st : t.rail.stations) M.railStops.push_back({st.id, st.name, "", st.pos.x, st.pos.z, st.pos.x, st.pos.z});
  }
  for (const StopInfo& st : t.stops) M.busStops.push_back({st.name, st.x, st.z});
  // the village services (trailmap.js drawPlaces): the Autohaus and the Werkstatt, the ski shop, the medical centre
  if (t.hasAutohaus) M.services.insert(M.services.begin(), {t.autohaus.x, t.autohaus.z, "Autohaus", "Cars to rent and buy", Ico::Car});
  for (const Lot& L : t.lots) if (L.name == "Werkstatt") M.services.push_back({L.ex != 0 ? L.ex : L.x, L.ez != 0 ? L.ez : L.z, "Werkstatt \xC2\xB7 Garage", "Car repairs", Ico::Garage});
  M.services.push_back({-40, -18 + 9.5, "Ski shop", "Skis, boards and gear", Ico::Shop});
  // (the native village's own buildings, world/village.h: the ski shop and the ticket booth stay where they were)
  if (world.village().loaded()) {
    M.village = {{-40, -18}, {15, -50}};
    std::vector<dvec2> pts = {{-40 - 14, -18 - 14}, {-40 + 14, -18 + 14}, {-40 - 14, -18 + 14}, {-40 + 14, -18 - 14}, {15 - 8, -50 - 8}, {15 + 8, -50 + 8}};
    for (const VillageBuilding& b : world.village().buildings()) {
      M.village.push_back(dvec2(b.x, b.z));
      const double c = std::cos(b.yaw), sn = std::sin(b.yaw), hw = b.w / 2 + 10, hd = b.d / 2 + 10;
      for (int k = 0; k < 4; k++) { const double u = (k & 1) ? hw : -hw, v = (k & 2) ? hd : -hd; pts.push_back(dvec2(b.x + u * c + v * sn, b.z - u * sn + v * c)); }
    }
    // (Andrew's monotone chain)
    std::sort(pts.begin(), pts.end(), [](const dvec2& p, const dvec2& q) { return p.x < q.x || (p.x == q.x && p.y < q.y); });
    auto cross = [](const dvec2& o, const dvec2& p, const dvec2& q) { return (p.x - o.x) * (q.y - o.y) - (p.y - o.y) * (q.x - o.x); };
    std::vector<dvec2> h(pts.size() * 2);
    size_t k = 0;
    for (size_t i = 0; i < pts.size(); i++) { while (k >= 2 && cross(h[k - 2], h[k - 1], pts[i]) <= 0) k--; h[k++] = pts[i]; }
    for (size_t i = pts.size() - 1, t = k + 1; i-- > 0;) { while (k >= t && cross(h[k - 2], h[k - 1], pts[i]) <= 0) k--; h[k++] = pts[i]; }
    h.resize(k > 0 ? k - 1 : 0);
    M.villageArea = std::move(h);
  }
  SL_INFO("trail map: %zu pistes, %zu lifts, %zu roads (%zu named), %zu tunnels, %zu car parks, %zu summits, %zu bus stops", M.pistes.size(), M.lifts.size(), M.roads.size(),
          M.roadLabels.size(), M.tunnels.size(), M.lots.size(), M.peaks.size(), M.busStops.size());
}

void TrailMap::setPlay(const PlayData* play) {
  Impl& M = *m_;
  M.play = play;
  M.races.clear(); M.boards.clear();
  if (!play) return;
  auto add = [&](const Course& c, bool bus) {
    Impl::RaceM r;
    r.id = c.id; r.name = c.name; r.diff = c.diff; r.stop = c.stop; r.bus = bus; r.color = c.color == 0x141414 ? 0x161616 : c.color;
    r.reward = c.reward; r.rewardMax = c.rewardMax; r.drop = c.drop; r.length = c.length;
    r.start = dvec2(c.start.x, c.start.z); r.finish = dvec2(c.finish.x, c.finish.z);
    for (int i = 0; i < c.line.n; i += 4) r.pts.push_back(dvec2(c.line.X[size_t(i)], c.line.Z[size_t(i)]));
    if (c.line.n > 0 && (c.line.n - 1) % 4) r.pts.push_back(dvec2(c.line.X[size_t(c.line.n - 1)], c.line.Z[size_t(c.line.n - 1)]));
    M.races.push_back(std::move(r));
    if (bus && c.hasBoard) { Marker m; m.x = c.boardX; m.z = c.boardZ; m.kind = "board"; m.label = "Race board \xC2\xB7 " + c.name; m.what = "Free race \xC2\xB7 at the board"; M.boards.push_back(std::move(m)); }
  };
  for (const Course& c : play->courses) add(c, false);
  for (const Course& c : play->busRaces) add(c, true);
  std::vector<Marker> hubs;
  for (const JobHub& h : play->hubs) { Marker m; m.x = h.x; m.z = h.z; m.kind = "board"; m.label = "Jobs"; hubs.push_back(std::move(m)); }
  M.boards.insert(M.boards.begin(), hubs.begin(), hubs.end());
  if (play->hasStand) { Marker m; m.x = play->standX; m.z = play->standZ; m.kind = "board"; m.label = "Racing stand"; m.what = "Race just for fun"; M.boards.push_back(std::move(m)); }
  M.helipad = play->helipad; M.hasHelipad = true;
  if (play->prison.ok) {
    bool have = false;
    for (const auto& s : M.services) have = have || s.kind == Ico::Police;
    if (!have) M.services.push_back({play->prison.ex != 0 ? play->prison.ex : play->prison.x, play->prison.ez != 0 ? play->prison.ez : play->prison.z, "Police / Prison", "Police station", Ico::Police});
  }
}

std::vector<NavGuide::Way> TrailMap::navWays() const {
  const Impl& M = *m_;
  std::vector<NavGuide::Way> o;
  for (const Impl::RoadM& r : M.roads) o.push_back({stripParen(r.name.empty() ? r.what : r.name), r.kind == 4 ? NavGuide::Kind::Ring : NavGuide::Kind::Road, r.pts});
  for (const Impl::Piste& p : M.pistes) o.push_back({p.name, NavGuide::Kind::Run, p.pts});
  for (const Impl::Lift& l : M.lifts) o.push_back({l.name, NavGuide::Kind::Lift, {l.bottom, l.top}});
  return o;
}

void TrailMap::open(const dvec3& at) {
  Impl& M = *m_;
  open_ = true;
  // back to you, unless you were just looking at somewhere close by; opened on you, close in
  if (!M.opened || std::hypot(M.vx - at.x, M.vz - at.z) > 400) { M.vx = at.x; M.vz = at.z; M.vs = 0.75; }
  M.opened = true;
  M.openT = M.now;
  M.dragging = false;
  M.still();
  M.hotRace.clear(); M.hotStation.clear(); M.hotWay.clear();
  M.where = M.locationName(at);
  hover.clear();
}
void TrailMap::close() { open_ = false; m_->dragging = false; }

bool TrailMap::frame(Ui& ui, const UiNav& nav, const Input& in, double dt, const dvec3& you, double heading, const dvec3* car) {
  if (!open_) return false;
  namespace tone = uiw::tone;
  Impl& M = *m_;
  M.ui = &ui;
  M.now += dt;
  M.frameDt = float(dt);
  const float d = mapScale(ui), u = ui.cssU();
  M.d = d; M.u = u;
  const float SW = float(ui.width()), SH = float(ui.height()), mg = 18 * u;
  // ---- layout: the map fills the window, the glass lies on it
  M.ox = 0; M.oy = 0; M.W = std::max(10.f, SW / d); M.H = std::max(10.f, SH / d);
  M.fitBounds();
  struct R4 { float x, y, w, h; };
  auto inR = [](vec2 p, const R4& r) { return p.x >= r.x && p.x <= r.x + r.w && p.y >= r.y && p.y <= r.y + r.h; };
  // the head: the map, where you are, what is marked
  double way = 0;
  if (mark.on) {
    if (route && route->size() > 1) for (size_t i = 1; i < route->size(); i++) way += glm::length((*route)[i] - (*route)[i - 1]);
    else way = std::hypot(mark.x - you.x, mark.z - you.z);
  }
  const float headTx = 14 * u, headMax = std::max(150 * u, std::min(300 * u, SW * 0.3f));
  const std::string whereS = uiw::ellipsis(ui, M.where.empty() ? "Legacy Valley" : M.where, 14 * u, UiFont::BodySemi, headMax - 20 * u);
  const std::string wayS = mark.on ? fmtLen(way) : std::string();
  const float wayW = mark.on ? ui.textWidth(wayS, 14 * u, UiFont::BodyBold) + 10 * u : 0;
  const std::string markS = mark.on ? uiw::ellipsis(ui, mark.label, 14 * u, UiFont::BodySemi, headMax - 20 * u - wayW) : std::string();
  const float headW = 2 * headTx + std::max({ui.textWidth("Trail map", 27 * u, UiFont::CondItalic), 20 * u + ui.textWidth(whereS, 14 * u, UiFont::BodySemi), mark.on ? 20 * u + ui.textWidth(markS, 14 * u, UiFont::BodySemi) + wayW : 0.f});
  const R4 head{mg, mg, headW, 12 * u + 30 * u + 22 * u + (mark.on ? 22 * u : 0) + 12 * u};
  // the layer switches in a row beside it (a second row where the window is narrow), the Legend button at the right
  const float chH = 32 * u, chFs = 13 * u, dotR = 5.5f * u;
  const float legBtnW = ui.textWidth("Legend", chFs, UiFont::BodyBold) + 28 * u;
  const R4 legBtn{SW - mg - legBtnW, mg, legBtnW, chH};
  R4 chips[7];
  {
    const float x0 = head.x + head.w + 12 * u, x1 = legBtn.x - 12 * u;
    float x = x0, y = mg;
    for (int i = 0; i < 7; i++) {
      const float w = 13 * u + 2 * dotR + 8 * u + ui.textWidth(LAYERS[i].name, chFs, UiFont::BodySemi) + 14 * u;
      if (x + w > x1 && x > x0) { x = x0; y += chH + 7 * u; }
      chips[i] = {x, y, w, chH};
      x += w + 7 * u;
    }
  }
  // the foot: the hints on the left, what the lines mean on the right
  const float fh = 40 * u;
  std::vector<uiw::Hint> hs;
  if (nav.usingPad) {
    platform::PadFamily f = in.padFamily();
    hs = {{{prompts::padGlyph(prompts::backButton(f), f)}, "Close"}, {{"L STICK"}, "Move"}, {{prompts::padGlyph(6, f), prompts::padGlyph(7, f)}, "Zoom"}, {{prompts::padGlyph(prompts::confirmButton(f), f)}, "Mark"},
          {{prompts::padGlyph(3, f)}, "Back to you"}, {{prompts::padGlyph(2, f)}, "Legend"}};
  } else hs = {{{prompts::K(in, Action::Map)}, "Close"}, {{"DRAG"}, "Move"}, {{"SCROLL"}, "Zoom"}, {{"CLICK"}, "Mark"}, {{"R"}, "Back to you"}, {{"L"}, "Legend"}};
  struct KeyIt { int diff; Impl::Sym sym; const char* label; };
  static const KeyIt KEY[6] = {{0, Impl::Sym::Sw, "Easy"}, {1, Impl::Sym::Sw, "Intermediate"}, {2, Impl::Sym::Sw, "Difficult"}, {3, Impl::Sym::Sw, "Expert"}, {-1, Impl::Sym::Gondola, "Gondola"}, {-1, Impl::Sym::Chair, "Chairlift"}};
  const float keyFs = 13 * u, keyGap = 17 * u, signR = 7.5f * u, symW = std::max(30 * d, 34 * u), symH = 22 * d;
  auto keyW = [&](const KeyIt& k) { return (k.diff >= 0 ? 2 * signR : symW) + 7 * u + ui.textWidth(k.label, keyFs, UiFont::BodySemi); };
  float keyTotal = 28 * u - keyGap;
  for (const KeyIt& k : KEY) keyTotal += keyW(k) + keyGap;
  const bool showKey = M.layers[L_PISTES] && !M.legendOpen && keyTotal < SW * 0.56f;
  const R4 keyBox{SW - mg - keyTotal, SH - mg - fh, keyTotal, fh};
  ui.pushAlpha(0);
  const float hintRight = (showKey ? keyBox.x : M.legendOpen ? SW - 380 * u : SW) - mg - 16 * u, hintW = uiw::hints(ui, 0, 0, u, hs, white, white, hintRight - mg - 14 * u) - 22 * u;
  ui.popAlpha();
  const R4 hintBox{mg, SH - mg - fh, hintW + 28 * u, fh};
  // the zoom's buttons over the scale at the left
  const float bs = 36 * u;
  const R4 zoomBox{mg, hintBox.y - 12 * u - 26 * d - 14 * u - 3 * bs, bs, 3 * bs};
  const float barBottom = std::max(chips[6].y, legBtn.y) + chH;
  // the legend: its rows
  using Sym = Impl::Sym;
  using LegRow = Impl::LegRow;
  struct LegSec { int layer; const char* head; std::vector<LegRow> rows; };
  static const std::vector<LegSec> LEGEND = {
    {L_PISTES, "RUNS & LIFTS", {{Sym::Sw, PISTE_COLORS[0], Ico::Dot, GRADES[0]}, {Sym::Sw, PISTE_COLORS[1], Ico::Dot, GRADES[1]}, {Sym::Sw, PISTE_COLORS[2], Ico::Dot, GRADES[2]}, {Sym::Sw, PISTE_COLORS[3], Ico::Dot, GRADES[3]},
                                {Sym::Gondola, 0, Ico::Dot, "Gondola"}, {Sym::Chair, 0, Ico::Dot, "Chairlift"}, {Sym::PNum, 0, Ico::Dot, "Run number"}, {Sym::Park, 0, Ico::Dot, "Terrain park"},
                                {Sym::Icon, 0, Ico::Heli, "Heli-ski"}, {Sym::Icon, 0, Ico::Drop, "Drop zone"}}},
    {-1, "MAP", {{Sym::You, 0, Ico::Dot, "You"}, {Sym::Peak, 0, Ico::Dot, "Summit"}, {Sym::MarkS, 0, Ico::Dot, "Your mark"}, {Sym::Way, 0, Ico::Dot, "The way there"}, {Sym::Cluster, 0, Ico::Dot, "More here"}}},
    {L_ROADS, "ROADS & CAR PARKS", {{Sym::Road, 0, Ico::Dot, "Road"}, {Sym::Scenic, 0, Ico::Dot, "Scenic road"}, {Sym::Icon, 0, Ico::Lot, "Car park"}, {Sym::Ring, 0, Ico::Dot, "Roundabout"}, {Sym::Icon, 0, Ico::Depot, "Bus depot"}}},
    {L_TRANSIT, "BUSES & TRAIN", {{Sym::Express, 0, Ico::Dot, "Legacy Express"}, {Sym::XTunnel, 0, Ico::Dot, "Tunnel"}, {Sym::XStop, 0, Ico::Dot, "Station"}, {Sym::Icon, 0, Ico::Bus, "Ski bus"}, {Sym::Icon, 0, Ico::Train, "Railway"}}},
    {L_RACES, "RACES", {{Sym::Pin, 0x2fbf5b, Ico::Dot, "Easy"}, {Sym::Pin, 0x2f7bff, Ico::Dot, "Medium"}, {Sym::Pin, 0xe23b3b, Ico::Dot, "Hard"}, {Sym::Pin, 0x161616, Ico::Dot, "Expert"},
                        {Sym::Finish, 0, Ico::Dot, "Finish"}, {Sym::Tape, 0x2f7bff, Ico::Dot, "Race line"}}},
    {L_PLACES, "PLACES", {{Sym::Icon, 0, Ico::ChaletV, "Chalet village"}, {Sym::Icon, 0, Ico::Hut, "Mountain hut"}, {Sym::Icon, 0, Ico::Shop, "Ski shop"}, {Sym::Icon, 0, Ico::Car, "Autohaus"},
                          {Sym::Icon, 0, Ico::Garage, "Werkstatt"}, {Sym::Icon, 0, Ico::Med, "Medical centre"}, {Sym::Icon, 0, Ico::Police, "Police"}, {Sym::Icon, 0, Ico::Secret, "Landmark"}}},
    {L_JOBS, "JOBS", {{Sym::Icon, 0, Ico::Board, "Job board"}, {Sym::Icon, 0, Ico::Job, "Job target"}}},
    {L_MINE, "MINE", {{Sym::Icon, 0, Ico::Chalet, "Your chalet"}, {Sym::Icon, 0, Ico::MyCar, "Your car"}, {Sym::Icon, 0, Ico::Impound, "Impounded"}, {Sym::Icon, 0, Ico::MyHeli, "Your heli"}}},
  };
  const float rowH = std::max(30 * u, symH + 6 * u), secHead = 14 * u + 9 * u, secGap = 16 * u, lx0 = 16 * u;
  float col = 0;
  for (const LegSec& sec : LEGEND) for (const LegRow& r : sec.rows) col = std::max(col, symW + 9 * u + ui.textWidth(r.label, keyFs, UiFont::BodySemi));
  float legContent = 14 * u;
  for (const LegSec& sec : LEGEND) if (sec.layer < 0 || M.layers[sec.layer]) legContent += secHead + rowH * float((sec.rows.size() + 1) / 2) + secGap;
  const float legW = std::min(2 * lx0 + 2 * col + 16 * u, SW - 2 * mg), legY = barBottom + 10 * u, legH = std::min(legContent, std::max(80 * u, SH - mg - legY));
  const R4 legBox{SW - mg - legW, legY, legW, legH};

  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  const bool overLegend = M.legendOpen && mouseOk && inR(nav.mouse, legBox), overLegBtn = mouseOk && inR(nav.mouse, legBtn);
  int overChip = -1, overZoom = -1;
  if (mouseOk && !overLegend) for (int i = 0; i < 7; i++) if (inR(nav.mouse, chips[i])) overChip = i;
  if (mouseOk && inR(nav.mouse, zoomBox)) overZoom = std::clamp(int((nav.mouse.y - zoomBox.y) / bs), 0, 2);
  const bool overCanvas = mouseOk && !overLegend && overChip < 0 && overZoom < 0 && !overLegBtn && !inR(nav.mouse, head) && !inR(nav.mouse, hintBox) && !(showKey && inR(nav.mouse, keyBox)) &&
                          nav.mouse.x <= SW && nav.mouse.y <= SH;
  // the pointer on the canvas (canvas px): the mouse, or the centre on a controller
  const vec2 ptr = nav.usingPad ? vec2(M.W / 2, M.H / 2) : nav.mouse / d;
  const bool ptrOn = nav.usingPad || overCanvas;

  // ---- input
  if (nav.cancel || nav.menu) { close(); return false; }
  bool pickNow = false;
  vec2 pickAt(0);
  if (nav.wheel != 0) {
    if (overLegend) M.legendScroll -= nav.wheel * 40 * u;
    else if (overCanvas || nav.usingPad) M.zoomTo(ptr.x, ptr.y, std::pow(1.197, double(nav.wheel)));
  }
  const double zk = double(nav.zoomIn - nav.zoomOut);
  if (zk != 0) M.zoomTo(M.W / 2, M.H / 2, std::exp(zk * dt * 1.8));
  if (glm::length(nav.stickL) > 0.18f) { M.gliding = false; M.vx += double(nav.stickL.x) * dt * 520 / M.vs; M.vz += double(nav.stickL.y) * dt * 520 / M.vs; }
  auto legendTo = [&](bool on) { M.legendOpen = on; M.legendScroll = 0; };
  if (!nav.usingPad) {
    // the arrows: a step of 140 px (trailmap.js keydown); R: back to you
    const double step = 140 / M.vs;
    auto stepBy = [&](double sx, double sz) { const dvec2 from = M.gliding ? M.glide : dvec2(M.vx, M.vz); M.glideTo(from.x + sx * step, from.y + sz * step); };
    for (platform::Key k : nav.keys) {
      if (k == platform::Key::KeyR) M.glideTo(you.x, you.z);
      else if (k == platform::Key::KeyL) legendTo(!M.legendOpen);
      else if (k == platform::Key::Equal) M.zoomTo(M.W / 2, M.H / 2, 1.35);
      else if (k == platform::Key::Minus) M.zoomTo(M.W / 2, M.H / 2, 1 / 1.35);
      else if (k == platform::Key::ArrowLeft) stepBy(-1, 0);
      else if (k == platform::Key::ArrowRight) stepBy(1, 0);
      else if (k == platform::Key::ArrowUp) stepBy(0, -1);
      else if (k == platform::Key::ArrowDown) stepBy(0, 1);
    }
  } else {
    if (in.padPressed(3)) M.glideTo(you.x, you.z);
    if (in.padPressed(2)) legendTo(!M.legendOpen);
    if (nav.confirm) { pickNow = true; pickAt = ptr; }
  }
  if (nav.click && mouseOk) {
    if (overLegend) { /* (clicks inside the panel stay there) */ }
    else if (overLegBtn) legendTo(!M.legendOpen);
    else if (overChip >= 0) { M.layers[overChip] = !M.layers[overChip]; M.hotRace.clear(); M.hotStation.clear(); }
    else if (overZoom == 0) M.zoomTo(M.W / 2, M.H / 2, 1.6);
    else if (overZoom == 1) M.zoomTo(M.W / 2, M.H / 2, 1 / 1.6);
    else if (overZoom == 2) M.glideTo(you.x, you.z);
    else if (overCanvas) { M.dragging = true; M.dragStart = M.dragLast = nav.mouse; M.dragMoved = 0; M.gliding = false; M.fling = vec2(0); }
  }
  if (M.dragging) {
    if (nav.mouseDown) {
      const vec2 dm = (nav.mouse - M.dragLast) / d;
      M.dragLast = nav.mouse;
      M.dragMoved = std::max(M.dragMoved, glm::length(nav.mouse - M.dragStart) / d);
      M.vx -= double(dm.x) / M.vs; M.vz -= double(dm.y) / M.vs;
      M.fling += (dm / float(std::max(dt, 1e-3)) - M.fling) * float(1 - std::exp(-dt * 18));
    } else {
      M.dragging = false;
      if (M.dragMoved < 5) {
        const vec2 at = M.dragStart / d;
        M.fling = vec2(0);
        // a double click zooms in (trailmap.js dblclick); a single one marks
        if (M.now - M.lastClickT < 0.35 && glm::length(at - M.lastClickAt) < 6) { M.zoomTo(at.x, at.y, 1.8); M.lastClickT = -10; }
        else { M.lastClickT = M.now; M.lastClickAt = at; }
        pickNow = true; pickAt = at;
      }
    }
  }
  M.moveView(dt);
  if (std::fabs(nav.stickR.y) > 0.2f) M.legendScroll += nav.stickR.y * float(dt) * 700 * u;
  M.legendScroll = std::clamp(M.legendScroll, 0.f, std::max(0.f, legContent - legH));
  M.mk = Live();
  if (live) live(M.mk);
  if (car) { bool have = false; for (const Marker& m : M.mk.mine) have = have || m.kind != "heli"; if (!have) { Marker m; m.x = car->x; m.z = car->z; m.kind = "car"; m.label = "Your car"; M.mk.mine.push_back(std::move(m)); } }
  M.buildTiles();

  // ---- the map (trailmap.js drawBase)
  const float fade = uiw::ease((M.now - M.openT) / 0.28);
  M.drawn = 0;
  ui.pushAlpha(fade);
  ui.rect(0, 0, SW, SH, hex(0xe9eff8));
  M.drawRelief();
  M.boxes.clear(); M.queue.clear(); M.spots.clear(); M.icons.clear(); M.pins.clear(); M.dynSpots.clear();
  auto keep = [&](const R4& r) { M.boxes.push_back({r.x / d - 4, r.y / d - 4, (r.x + r.w) / d + 4, (r.y + r.h) / d + 4}); };
  keep(head); keep(legBtn); keep(hintBox); keep(zoomBox);
  for (const R4& c : chips) keep(c);
  if (showKey) keep(keyBox);
  if (M.legendOpen) keep(legBox);
  M.cover = M.boxes;
  M.rim = {(zoomBox.x + zoomBox.w) / d + 28, barBottom / d + 28, (M.legendOpen ? legBox.x : SW) / d - 28, hintBox.y / d - 28};
  keep({mg, zoomBox.y + zoomBox.h, 200 * d, hintBox.y - zoomBox.y - zoomBox.h});   // (the scale)
  if (M.layers[L_ROADS]) M.drawRoads();
  M.drawVillage();
  M.drawChalets();
  if (M.layers[L_PISTES]) { M.drawPark(); M.drawPistes(); }
  if (M.layers[L_TRANSIT]) M.drawExpress();
  if (M.layers[L_RACES]) M.drawRaceLines();
  if (M.layers[L_PISTES]) M.drawLifts();
  if (M.layers[L_TRANSIT]) M.drawRailway();
  M.drawWay();
  M.drawPlaces();
  if (M.layers[L_TRANSIT]) M.drawExpressStops();
  if (M.layers[L_RACES]) M.drawRaceMarks();
  M.drawTarget();
  M.reserveYou(you);
  M.placeIcons();
  M.placeLabels();
  // ---- what moves (trailmap.js drawLive)
  if (mark.on) {
    float x = M.X(mark.x), y = M.Z(mark.z), r = 13 + float(std::sin(M.now * 1000 / 260)) * 1.5f;
    if (M.inView(x, y, 0)) { M.ringS(x, y, r - 3, 6, a(white, 0.95f)); M.ringS(x, y, r - 1.5f, 3, hex(C_RED)); }
  }
  if (!M.hotRace.empty()) {
    auto it = M.pins.find(M.hotRace);
    if (it != M.pins.end()) {
      float ph = float(std::fmod(M.now / 1.3, 1.0));
      M.ringS(it->second.x, it->second.cy, it->second.r + 3 + ph * 18 - 1.25f, 2.5f, hex(it->second.col, 0.6f * (1 - ph)));
    }
  }
  for (const Marker& m : M.mk.players) {
    float x = M.X(m.x), y = M.Z(m.z);
    if (!M.inView(x, y)) continue;
    float ux = float(std::sin(m.yaw)), uy = float(std::cos(m.yaw));
    M.disc(x, y, 8.5f, white);
    M.polyS({vec2(x + ux * 13, y + uy * 13), vec2(x - uy * 6, y + ux * 6), vec2(x + uy * 6, y - ux * 6)}, 2.5f, white);
    M.polyF({vec2(x + ux * 13, y + uy * 13), vec2(x - uy * 6, y + ux * 6), vec2(x + uy * 6, y - ux * 6)}, hex(0x12a150));
    M.disc(x, y, 6.3f, hex(0x12a150));
    if (!m.label.empty()) {
      M.text(m.label, x + 14, y, 13.5f, UiFont::BodyBold, hex(0x0b6a34), 0, a(white, 0.94f), 2);
      Spot s; s.x = x; s.y = y; s.r = 9; s.wx = m.x; s.wz = m.z; s.label = m.label; s.tip = {m.label, {"Player"}};
      M.dynSpots.push_back(std::move(s));
    }
  }
  for (const Marker& m : M.mk.police) {
    float x = M.X(m.x), y = M.Z(m.z);
    if (!M.inView(x, y)) continue;
    Spot s; s.x = x; s.y = y; s.wx = m.x; s.wz = m.z;
    if (m.kind == "heli") {
      if (m.flag) M.ringS(x, y, 13 - 1.25f, 2.5f, hex(0xd0342c, 0.5f + 0.4f * float(std::sin(M.now * 1000 / 180))));
      M.mapIcon(Ico::PoliceHeli, x, y, 9);
      s.r = 10; s.label = "Police helicopter"; s.tip = {"Police helicopter", {m.flag ? "It is tracking you" : "Searching for you"}};
    } else {
      float r = M.vs >= 0.2 ? 7.f : 6.f;
      M.disc(x, y, r + 1, white); M.disc(x, y, r - 1, hex(0x1f4fff));
      s.r = 8; s.label = "Police"; s.tip = {"Police patrol", {"You are wanted"}};
    }
    M.dynSpots.push_back(std::move(s));
  }
  M.drawYou(you, heading);
  if (nav.usingPad) {
    const float cx = M.W / 2, cy = M.H / 2;
    M.ringS(cx, cy, 9, 4, a(white, 0.9f)); M.ringS(cx, cy, 9, 2, hex(C_NAVY)); M.disc(cx, cy, 2, hex(C_NAVY));
  }

  // ---- the pointer: the pick, the hover and its tooltip
  if (pickNow) {
    const Spot* s = M.spotAt(pickAt.x, pickAt.y);
    Spot ln;
    const double wx = M.vx + (pickAt.x - M.W / 2) / M.vs, wz = M.vz + (pickAt.y - M.H / 2) / M.vs;
    if (!s && M.lineAt(pickAt.x, pickAt.y, ln)) { s = &ln; ln.wx = wx; ln.wz = wz; }
    const bool on = mark.on && (s && s != &ln ? std::hypot(mark.x - s->wx, mark.z - s->wz) < 1 : std::hypot(mark.x - wx, mark.z - wz) * M.vs < 14);
    if (on) mark.on = false;
    else if (s) { mark.on = true; mark.x = s->wx; mark.z = s->wz; mark.label = s->label; }
    else { mark.on = true; mark.x = wx; mark.z = wz; mark.label = "Marked spot"; }
  }
  hover.clear();
  Tip tip;
  std::vector<std::string> tipMore;
  bool haveTip = false;
  M.hotRace.clear(); M.hotStation.clear(); M.hotWay.clear();
  if (ptrOn && !(M.dragging && M.dragMoved > 4)) {
    const Spot* s = M.spotAt(ptr.x, ptr.y);
    Spot ln;
    bool isLine = false;
    if (!s && M.lineAt(ptr.x, ptr.y, ln)) { s = &ln; isLine = true; }
    if (s) {
      if (!isLine || !s->race.empty()) { M.hotRace = s->race; M.hotStation = s->station; }
      if (s->race.empty()) M.hotWay = s->label;
      tip = s->tipFn ? s->tipFn() : s->tip;
      if (tip.title.empty()) tip.title = s->label;
      tipMore = s->more;
      haveTip = true;
      hover = tip.title;
    }
  }

  // ---- the head
  uiw::pane(ui, head.x, head.y, head.w, head.h, 13 * u, u);
  {
    const float x = head.x + headTx;
    float y = head.y + 12 * u;
    ui.textLH(x, y, 28 * u, 27 * u, UiFont::CondItalic, white, "Trail map");
    y += 30 * u;
    ui.circle(x + 5 * u, y + 11 * u, 5 * u, white); ui.circle(x + 5 * u, y + 11 * u, 3.6f * u, hex(C_RED));
    ui.textLH(x + 20 * u, y, 22 * u, 14 * u, UiFont::BodySemi, tone::dim, whereS);
    y += 22 * u;
    if (mark.on) {
      ui.ring(x + 5 * u, y + 11 * u, 5 * u, 2 * u, hex(C_ROUTE));
      ui.textLH(x + 20 * u, y, 22 * u, 14 * u, UiFont::BodySemi, white, markS);
      ui.textLH(head.x + head.w - headTx, y, 22 * u, 14 * u, UiFont::BodyBold, hex(C_ROUTE), wayS, UiAlign::Right);
    }
  }
  // ---- the layer switches, the Legend button
  for (int i = 0; i < 7; i++) {
    const R4& c = chips[i];
    const bool on = M.layers[i], hv = overChip == i;
    uiw::pane(ui, c.x, c.y, c.w, c.h, c.h / 2, u, on ? 1.f : 0.72f);
    if (hv) ui.roundRect(c.x, c.y, c.w, c.h, c.h / 2, a(white, 0.1f));
    const float dx = c.x + 13 * u + dotR, dy = c.y + c.h / 2;
    if (on) { ui.circle(dx, dy, dotR, white); ui.circle(dx, dy, dotR - 1.4f * u, hex(LAYERS[i].col)); }
    else ui.ring(dx, dy, dotR, 1.5f * u, a(white, 0.45f));
    ui.textLH(dx + dotR + 8 * u, c.y, c.h, chFs, UiFont::BodySemi, on ? white : tone::faint, LAYERS[i].name);
  }
  if (M.legendOpen) { ui.boxShadow(legBtn.x, legBtn.y, legBtn.w, legBtn.h, legBtn.h / 2, 0, 3 * u, 14 * u, hex(0x020814, 0.3f)); ui.roundRect(legBtn.x, legBtn.y, legBtn.w, legBtn.h, legBtn.h / 2, white); }
  else { uiw::pane(ui, legBtn.x, legBtn.y, legBtn.w, legBtn.h, legBtn.h / 2, u); if (overLegBtn) ui.roundRect(legBtn.x, legBtn.y, legBtn.w, legBtn.h, legBtn.h / 2, a(white, 0.1f)); }
  ui.textLH(legBtn.x + legBtn.w / 2, legBtn.y, legBtn.h, chFs, UiFont::BodyBold, M.legendOpen ? tone::dark : white, "Legend", UiAlign::Center);
  // ---- the zoom's buttons, the scale, the hints
  uiw::pane(ui, zoomBox.x, zoomBox.y, zoomBox.w, zoomBox.h, 10 * u, u);
  for (int i = 0; i < 3; i++) {
    const float cx = zoomBox.x + bs / 2, cy = zoomBox.y + (float(i) + 0.5f) * bs, k = 7 * u;
    if (overZoom == i) ui.roundRect(zoomBox.x + 3 * u, cy - bs / 2 + 3 * u, bs - 6 * u, bs - 6 * u, 7 * u, a(white, 0.14f));
    if (i) ui.rect(zoomBox.x + 8 * u, cy - bs / 2, bs - 16 * u, std::max(1.f, u), tone::line);
    if (i < 2) ui.capsule(vec2(cx - k, cy), vec2(cx + k, cy), 2 * u, white);
    if (i == 0) ui.capsule(vec2(cx, cy - k), vec2(cx, cy + k), 2 * u, white);
    if (i == 2) uiw::dart(ui, cx, cy, 8 * u, 0.6f, white);
  }
  M.drawScale(mg + 2 * u, hintBox.y - 12 * u);
  uiw::pane(ui, hintBox.x, hintBox.y, hintBox.w, hintBox.h, 11 * u, u);
  uiw::hints(ui, hintBox.x + 14 * u, hintBox.y + (fh - ui.kcHeight(u)) / 2, u, hs, a(white, 0.88f), a(white, 0.5f), hintRight);
  // ---- what the lines mean
  if (showKey) {
    uiw::pane(ui, keyBox.x, keyBox.y, keyBox.w, keyBox.h, 11 * u, u);
    float x = keyBox.x + 14 * u;
    const float cy = keyBox.y + fh / 2;
    for (const KeyIt& k : KEY) {
      float w = 2 * signR;
      if (k.diff >= 0) uiw::runSign(ui, x + signR, cy, signR, k.diff);
      else { w = symW; ui.roundRect(x, cy - symH / 2, symW, symH, 5 * u, hex(0xe9eff8)); M.legendSym({k.sym, 0, Ico::Dot, ""}, x + 4 * u, cy - symH / 2, symW - 8 * u, symH); }
      ui.textLH(x + w + 7 * u, keyBox.y, fh, keyFs, UiFont::BodySemi, a(white, 0.9f), k.label);
      x += keyW(k) + keyGap;
    }
  }
  // ---- the legend
  if (M.legendOpen) {
    uiw::pane(ui, legBox.x, legBox.y, legBox.w, legBox.h, 13 * u, u);
    ui.pushClip(legBox.x, legBox.y + 3 * u, legBox.w, legBox.h - 6 * u);
    float y = legBox.y + 14 * u - M.legendScroll;
    const float x0 = legBox.x + lx0;
    for (const LegSec& sec : LEGEND) {
      if (sec.layer >= 0 && !M.layers[sec.layer]) continue;
      uiw::heading(ui, x0, y, u, tone::faint, sec.head);
      y += secHead;
      for (size_t i = 0; i < sec.rows.size(); i++) {
        const LegRow& r = sec.rows[i];
        const float rx = x0 + (i % 2 ? col + 16 * u : 0), ry = y + rowH * float(i / 2);
        if (ry + rowH < legBox.y || ry > legBox.y + legBox.h) continue;
        ui.roundRect(rx, ry + (rowH - symH) / 2, symW, symH, 5 * u, hex(0xe9eff8));
        M.legendSym(r, rx + 4 * u, ry + (rowH - symH) / 2, symW - 8 * u, symH);
        ui.textLH(rx + symW + 9 * u, ry, rowH, keyFs, UiFont::BodySemi, a(white, 0.92f), r.label);
      }
      y += rowH * float((sec.rows.size() + 1) / 2) + secGap;
    }
    ui.popClip();
    if (legContent > legH + 1) {
      const float th = std::max(24 * u, legH * legH / legContent), ty = legBox.y + 4 * u + (legH - 8 * u - th) * (M.legendScroll / (legContent - legH));
      ui.roundRect(legBox.x + legBox.w - 7 * u, ty, 3 * u, th, 1.5f * u, a(white, 0.35f));
    }
  }
  // ---- the tooltip
  if (haveTip) {
    const float tfs = 18 * u, lfs = 13 * u, maxW = 260 * u, signW = tip.diff >= 0 ? 30 * u : 0.f;
    struct TL { std::string s; float fs, lh, top; UiFont f; vec4 c; };
    std::vector<TL> L;
    for (const std::string& s : uiw::wrap(ui, tip.title, tfs, UiFont::CondItalic, maxW - signW)) L.push_back({s, tfs, 21 * u, 0, UiFont::CondItalic, white});
    const size_t titles = L.size();
    for (const std::string& ln : tip.lines) if (!ln.empty()) for (const std::string& s : uiw::wrap(ui, ln, lfs, UiFont::BodyMed, maxW)) L.push_back({s, lfs, 18 * u, 0, UiFont::BodyMed, tone::dim});
    if (!tipMore.empty()) {
      std::string all = "Also here: ";
      for (size_t i = 0; i < tipMore.size(); i++) all += (i ? DOT : "") + tipMore[i];
      bool f1 = true;
      for (const std::string& s : uiw::wrap(ui, all, lfs, UiFont::BodyMed, maxW)) { L.push_back({s, lfs, 18 * u, f1 ? 4 * u : 0, UiFont::BodyMed, a(white, 0.9f)}); f1 = false; }
    }
    L.push_back({nav.usingPad ? std::string(prompts::padGlyph(prompts::confirmButton(in.padFamily()), in.padFamily())) + "  to mark it" : "Click to mark it", 12 * u, 16 * u, 5 * u, UiFont::BodySemi, tone::faint});
    float w = 0, h = 20 * u;
    for (size_t i = 0; i < L.size(); i++) { w = std::max(w, ui.textWidth(L[i].s, L[i].fs, L[i].f) + (i < titles ? signW : 0)); h += L[i].lh + L[i].top; }
    w += 26 * u;
    const float px = ptr.x * d, py = ptr.y * d;
    float x = px + 18 * d + w > SW - mg ? px - 14 * d - w : px + 18 * d, y = py + 20 * d + h > SH - mg ? py - 14 * d - h : py + 20 * d;
    x = std::round(std::max(mg, x)); y = std::round(std::max(mg, y));
    uiw::pane(ui, x, y, w, h, 10 * u, u);
    float ty = y + 10 * u;
    if (tip.diff >= 0) uiw::runSign(ui, x + 13 * u + 10.5f * u, ty + 10.5f * u, 10.5f * u, tip.diff, std::to_string(tip.number));
    for (size_t i = 0; i < L.size(); i++) { ty += L[i].top; ui.textLH(x + 13 * u + (i < titles ? signW : 0), ty, L[i].lh, L[i].fs, L[i].f, L[i].c, L[i].s); ty += L[i].lh; }
  }
  ui.popAlpha();
  drawnItems = M.drawn;
  return true;
}

// ============================================================================ the route picker (travel.js)
namespace {
std::string fmtMin(double min) { return min < 1.5 ? "1 min" : std::to_string(int(std::lround(min))) + " min"; }
std::string fmt1(double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
std::string stripSuffix(std::string s, std::initializer_list<const char*> ends) {
  for (const char* e : ends) { std::string k = e; if (s.size() > k.size() && s.compare(s.size() - k.size(), k.size(), k) == 0) return s.substr(0, s.size() - k.size()); }
  return s;
}
} // namespace

TrailMap::Travel TrailMap::busTravel(int from, const std::vector<int>& dests) const {
  const Impl& M = *m_;
  Travel T;
  T.title = "Ski bus"; T.lineStyle = 0;
  if (!M.transport || from < 0 || size_t(from) >= M.transport->stops.size()) return T;
  const Transport& t = *M.transport;
  int nRaces = 0;
  if (M.play) nRaces = int(M.play->busRaces.size());
  T.kicker = nRaces ? "FREE SHUTTLE \xC2\xB7 " + std::to_string(nRaces) + " FREE RACES" : "FREE SHUTTLE";
  const StopInfo& S = t.stops[size_t(from)];
  T.subPre = "From "; T.subBold = S.name; T.subPost = " \xC2\xB7 pick your stop";
  T.from = {S.name, S.x, S.z, ""};
  for (const Road& r : t.roads) {
    std::vector<dvec3> L;
    for (int i = 0; i < r.n; i += 3) L.push_back(dvec3(r.X[size_t(i)], r.Z[size_t(i)], 0));
    if (r.n > 0) L.push_back(dvec3(r.X[size_t(r.n - 1)], r.Z[size_t(r.n - 1)], 0));
    if (L.size() > 1) T.lines.push_back(std::move(L));
  }
  for (const StopInfo& st : t.stops) T.stops.push_back({st.name, st.x, st.z, ""});
  // the way there: up the tree to the common road, then down (bus.js legs)
  auto parent = [&](int stop) -> const Road* {
    for (const Road& r : t.legs) if (r.to == stop && r.n > 3) return &r;
    for (const Road& r : t.roads) if (r.to == stop && r.n > 3 && !r.access && !r.depot) return &r;
    return nullptr;
  };
  auto toRoot = [&](int stop) { std::vector<const Road*> out; for (int s = stop, g = 0; g < 20; g++) { const Road* r = parent(s); if (!r) break; out.push_back(r); s = r->from; } return out; };
  for (int di : dests) {
    if (di < 0 || size_t(di) >= t.stops.size()) continue;
    const StopInfo& D = t.stops[size_t(di)];
    TravelDest d;
    d.name = D.name; d.x = D.x; d.z = D.z; d.tag = "FREE"; d.id = di;
    auto up = toRoot(from), down = toRoot(di);
    while (!up.empty() && !down.empty() && up.back() == down.back()) { up.pop_back(); down.pop_back(); }
    double len = 0, sec = 0;
    d.path.push_back(dvec2(S.x, S.z));
    auto addRoad = [&](const Road& r, bool rev) {
      for (int k = 0; k < r.n; k += 3) { int i = rev ? r.n - 1 - k : k; d.path.push_back(dvec2(r.X[size_t(i)], r.Z[size_t(i)])); }
      int e = rev ? 0 : r.n - 1;
      d.path.push_back(dvec2(r.X[size_t(e)], r.Z[size_t(e)]));
      len += r.length; sec += 4 + r.length / (t.bus.cruise * 0.6);
    };
    for (const Road* r : up) addRoad(*r, true);
    for (int k = int(down.size()) - 1; k >= 0; k--) addRoad(*down[size_t(k)], false);
    d.path.push_back(dvec2(D.x, D.z));
    if (len <= 0) { len = std::hypot(D.x - S.x, D.z - S.z); sec = std::max(60.0, len / 1000 * 1.05 * 60); }
    const Course* br = nullptr;
    if (M.play) for (const Course& c : M.play->busRaces) if (c.stop == D.name) br = &c;
    if (br) d.color = br->color;
    d.meta = (br ? "Race: " + br->name + " \xC2\xB7 free entry \xC2\xB7 " : std::string()) + fmtMin(sec / 60) + " ride \xC2\xB7 " + fmt1(len / 1000) + " km";
    T.dests.push_back(std::move(d));
  }
  std::stable_sort(T.dests.begin(), T.dests.end(), [&](const TravelDest& p, const TravelDest& q) { return std::hypot(p.x - S.x, p.z - S.z) < std::hypot(q.x - S.x, q.z - S.z); });   // (skibus.js destinations: nearest first)
  T.goLabel = [](const TravelDest& d) { return "Ride to " + stripSuffix(d.name, {" Gondola"}); };
  return T;
}

TrailMap::Travel TrailMap::railTravel(int st, bool pass, long long money) const {
  const Impl& M = *m_;
  Travel T;
  T.title = M.railName; T.lineStyle = 1;
  if (!M.transport || !M.transport->rail.ok || st < 0 || size_t(st) >= M.transport->rail.stations.size()) return T;
  const auto& R = M.transport->rail;
  const int price = R.price;
  T.kicker = pass ? "DAY PASS ACTIVE" : "UPHILL $" + std::to_string(price) + " \xC2\xB7 DOWNHILL FREE";
  const auto& S = R.stations[size_t(st)];
  T.subPre = "From "; T.subBold = S.name; T.subPost = " \xC2\xB7 pick your stop";
  T.from = {S.name, S.pos.x, S.pos.z, ""};
  std::vector<dvec3> L;
  for (const Impl::RailPt& p : M.railway) L.push_back(dvec3(p.x, p.z, p.tunnel ? 1 : 0));
  T.lines.push_back(std::move(L));
  for (const auto& q : R.stations) T.stops.push_back({q.name, q.pos.x, q.pos.z, ""});
  // the line climbs with s when its last station is the higher one
  const bool sUp = R.stations.back().pos.y >= R.stations.front().pos.y;
  for (size_t i = 0; i < R.stations.size(); i++) {
    if (int(i) == st) continue;
    const auto& D = R.stations[i];
    TravelDest d;
    d.name = D.name; d.x = D.pos.x; d.z = D.pos.z;
    bool up = (D.s > S.s) == sUp;
    double km = std::fabs(D.s - S.s) / 1000, s0 = std::min(S.s, D.s), s1 = std::max(S.s, D.s);
    int halts = 0;
    for (const auto& q : R.stations) if (q.s > s0 + 1 && q.s < s1 - 1) halts++;
    double min = (std::fabs(D.s - S.s) / 16.0 + halts * R.dwellMid) / 60;
    for (int k = 0; k < R.line.n; k += 4) { double sk = k * R.line.step; if (sk >= s0 && sk <= s1) d.path.push_back(dvec2(R.line.X[size_t(k)], R.line.Z[size_t(k)])); }
    if (S.s > D.s) std::reverse(d.path.begin(), d.path.end());
    d.meta = fmtMin(min) + " \xC2\xB7 " + fmt1(km) + " km \xC2\xB7 " + (up ? "uphill" : "downhill");
    if (!up) d.tag = "FREE"; else if (pass) d.tag = "DAY PASS"; else { d.price = price; d.shortMoney = money < price; }
    d.id = up ? 1 : 0;   // (the direction: 1 up, 0 down)
    T.dests.push_back(std::move(d));
  }
  T.goLabel = [](const TravelDest& d) { return "Ride to " + stripSuffix(d.name, {" Gondola"}); };
  return T;
}

TrailMap::Travel TrailMap::heliTravel(long long money, int price) const {
  const Impl& M = *m_;
  Travel T;
  T.chart = true; T.lineStyle = 2;
  T.title = "Heli-Ski"; T.kicker = "FLIGHT PLANNER"; T.listHead = "DROP ZONES"; T.go = "FLY";
  T.subPre = "Pick a drop zone: the compass and a red smoke flare lead the way \xC2\xB7 "; T.subBold = "you are the pilot";
  T.from = {"Heli-ski base", M.helipad.x, M.helipad.y, ""};
  const bool broke = money < price;
  auto eta = [](double km) { return (40 + km * 1000 / 42) / 60; };   // spool-up and climb, then about 150 km/h
  std::vector<std::pair<double, int>> order;
  for (size_t i = 0; i < M.drops.size(); i++) order.push_back({std::hypot(M.drops[i].x - M.helipad.x, M.drops[i].z - M.helipad.y) / 1000, int(i)});
  std::sort(order.begin(), order.end());
  for (const auto& [km, i] : order) {
    const Marker& z = M.drops[size_t(i)];
    // (map.json: "Name · 640 m": the zone and its vertical)
    std::string name = z.label, vert;
    if (size_t k = name.find(" \xC2\xB7 "); k != std::string::npos) { vert = name.substr(k + 4); name = name.substr(0, k); }
    if (size_t k = vert.find(' '); k != std::string::npos) vert = vert.substr(0, k);
    TravelDest d;
    d.name = name; d.x = z.x; d.z = z.z; d.id = i; d.shortMoney = broke; d.disabled = broke;
    char b[96];
    std::snprintf(b, sizeof b, "%.1f km \xC2\xB7 %s%s", km, fmtMin(eta(km)).c_str(), vert.empty() ? "" : (" \xC2\xB7 " + vert + " m vertical").c_str());
    d.meta = b;
    std::snprintf(b, sizeof b, "%.1f", km);
    d.plan = {{"DISTANCE", b, "KM"}, {"FLIGHT", std::to_string(std::max(1, int(std::lround(eta(km))))), "MIN"}};
    if (!vert.empty()) d.plan.push_back({"VERTICAL", vert, "M"});
    T.dests.push_back(std::move(d));
  }
  TravelDest f;
  f.name = "Free flight"; f.meta = "No flight plan \xC2\xB7 fly anywhere"; f.x = f.z = std::nan(""); f.id = -1; f.shortMoney = broke; f.disabled = broke;
  T.dests.push_back(std::move(f));
  T.goLabel = [broke, price, money](const TravelDest&) { return broke ? "$" + fmtInt(price) + " \xC2\xB7 you have $" + fmtInt(money) : "Fly \xC2\xB7 $" + fmtInt(price); };
  return T;
}

TrailMap::Travel TrailMap::expressTravel(int st, bool pass, long long money) const {
  const Impl& M = *m_;
  Travel T;
  T.title = M.expressName; T.lineStyle = 3; T.listHead = "STATIONS";
  if (!M.transport || !M.transport->express.ok || st < 0 || size_t(st) >= M.transport->express.stations.size()) return T;
  const auto& X = M.transport->express;
  const int price = X.price;
  T.kicker = pass ? "DAY PASS ACTIVE \xC2\xB7 300 KM/H" : "$" + std::to_string(price) + " TO ANY RACE \xC2\xB7 300 KM/H";
  const auto& S = X.stations[size_t(st)];
  T.subPre = "From "; T.subBold = S.name; T.subPost = " \xC2\xB7 pick your station";
  T.from = {S.name, S.pos.x, S.pos.z, S.course};
  std::vector<dvec3> L;
  for (const Impl::RailPt& p : M.express) L.push_back(dvec3(p.x, p.z, p.tunnel ? 1 : 0));
  T.lines.push_back(std::move(L));
  for (const auto& q : X.stations) T.stops.push_back({q.name, q.pos.x, q.pos.z, q.course});
  const double ring = X.line.ring ? X.line.length : 0;
  struct Row { TravelDest d; bool race; double min; };
  std::vector<Row> rows;
  for (size_t i = 0; i < X.stations.size(); i++) {
    if (int(i) == st) continue;
    const auto& D = X.stations[i];
    TravelDest d;
    d.name = D.name; d.x = D.pos.x; d.z = D.pos.z; d.race = D.course; d.id = int(i);
    // the shorter way round the ring
    double fwd = D.s - S.s;
    if (ring > 0) { fwd = std::fmod(fwd + ring, ring); }
    bool forward = ring <= 0 ? fwd >= 0 : fwd <= ring - fwd;
    double dist = ring > 0 ? std::min(fwd, ring - fwd) : std::fabs(fwd);
    int stops = 0;
    for (const auto& q : X.stations) {
      if (&q == &S || &q == &D) continue;
      double a0 = ring > 0 ? std::fmod(q.s - S.s + ring, ring) : q.s - S.s;
      if (ring > 0 ? (forward ? a0 < fwd : a0 > fwd) : (a0 > std::min(0.0, fwd) && a0 < std::max(0.0, fwd))) stops++;
    }
    double min = (dist / 75.0 + 20 + stops * X.dwell) / 60;
    int n = int(dist / 24) + 2;
    for (int k = 0; k <= n; k++) {
      double sk = S.s + (forward ? 1 : -1) * dist * double(k) / n;
      Line::P q = X.line.at(X.line.wrap(sk));
      d.path.push_back(dvec2(q.x, q.z));
    }
    const Impl::RaceM* e = nullptr;
    for (const Impl::RaceM& r : M.races) if (!D.course.empty() && r.id == D.course) e = &r;
    if (e) {
      d.color = e->color;
      d.meta = e->diff + " \xC2\xB7 up to $" + fmtInt(e->rewardMax ? e->rewardMax : e->reward) + " prize \xC2\xB7 " + fmtMin(min);
      d.planName = e->diff; d.planColor = e->color;
      d.plan = {{"RIDE", std::to_string(std::max(1, int(std::lround(min)))), "min"}, {"STOPS", std::to_string(stops), ""}, {"PRIZE", "\xE2\x89\xA4$" + fmtInt(e->rewardMax ? e->rewardMax : e->reward), ""}};
    } else {
      d.meta = fmtMin(min) + " \xC2\xB7 " + std::to_string(int(std::lround(dist / 1000))) + " km \xC2\xB7 the ski shop";
      d.planName = "Legacy Village";
      d.plan = {{"RIDE", std::to_string(std::max(1, int(std::lround(min)))), "min"}, {"STOPS", std::to_string(stops), ""}, {"KM", std::to_string(int(std::lround(dist / 1000))), ""}};
    }
    if (pass) d.tag = "DAY PASS"; else { d.price = price; d.shortMoney = money < price; }
    rows.push_back({std::move(d), e != nullptr, min});
  }
  std::stable_sort(rows.begin(), rows.end(), [](const Row& p, const Row& q) { return p.race != q.race ? p.race : p.min < q.min; });
  for (Row& r : rows) T.dests.push_back(std::move(r.d));
  T.goLabel = [](const TravelDest& d) { return "Ride to " + stripSuffix(d.name, {" Giant Slalom", " Slalom", " Super-G", " Downhill"}); };
  return T;
}

void TrailMap::openTravel(Travel t) {
  Impl& M = *m_;
  M.tv = std::move(t);
  M.tvOpen = !M.tv.dests.empty();
  M.tvFi = std::clamp(M.tv.focus, 0, std::max(0, int(M.tv.dests.size()) - 1));
  M.tvScroll = 0;
  M.tvOpenT = M.now;
  M.opened = false;   // (the trail map opens on you again afterwards)
  open_ = false;
}
bool TrailMap::travelOpen() const { return m_->tvOpen; }
void TrailMap::closeTravel() { m_->tvOpen = false; }
std::string TrailMap::travelFocused() const { const Impl& M = *m_; return M.tvOpen && M.tvFi < int(M.tv.dests.size()) ? M.tv.dests[size_t(M.tvFi)].name : std::string(); }
bool TrailMap::travelFocus(const std::string& name) {
  Impl& M = *m_;
  for (size_t i = 0; i < M.tv.dests.size(); i++) if (M.tv.dests[i].name == name) { M.tvFi = int(i); return true; }
  return false;
}
void TrailMap::travelChoose() {
  Impl& M = *m_;
  if (!M.tvOpen || M.tvFi < 0 || M.tvFi >= int(M.tv.dests.size())) return;
  TravelDest d = M.tv.dests[size_t(M.tvFi)];
  if (d.disabled) return;
  M.tvOpen = false;
  if (d.act) d.act();
}

bool TrailMap::frameTravel(Ui& ui, const UiNav& nav, const Input& in, double dt, const dvec3& you, double heading) {
  Impl& M = *m_;
  if (!M.tvOpen) return false;
  namespace tone = uiw::tone;
  M.ui = &ui;
  M.now += dt;
  M.frameDt = float(dt);
  const float d = mapScale(ui), u = ui.cssU();
  M.d = d; M.u = u;
  const float SW = float(ui.width()), SH = float(ui.height()), mg = 18 * u;
  Travel& T = M.tv;
  const int n = int(T.dests.size());
  M.ox = 0; M.oy = 0; M.W = std::max(10.f, SW / d); M.H = std::max(10.f, SH / d);
  // ---- layout: the map fills the window; the head at its top left, the list on the right, the keys at the foot
  const float subFs = 14.5f * u, boldFs = 19 * u;
  const float subW = ui.textWidth(T.subPre, subFs, UiFont::BodySemi) + ui.textWidth(T.subBold, boldFs, UiFont::CondItalic) + ui.textWidth(T.subPost, subFs, UiFont::BodySemi);
  const float headW = 32 * u + std::max({ui.textWidth(T.title, 30 * u, UiFont::CondItalic), subW, ui.textWidth(T.kicker, std::max(10 * ui.dpr(), 10.5f * u), UiFont::BodyHeavy, 0.14f)});
  const float headH = 13 * u + (T.kicker.empty() ? 0 : 19 * u) + 33 * u + 26 * u + 12 * u, fh = 40 * u;
  const float sideW = std::min(380 * u, SW * 0.42f), sx = SW - mg - sideW, sy = mg, bh = SH - 2 * mg, inX = sx + 18 * u, inW = sideW - 36 * u;
  std::vector<uiw::Hint> hs;
  hs.push_back(nav.usingPad ? uiw::Hint{{prompts::K(in, "updown")}, "Choose"} : uiw::Hint{{"\xE2\x86\x91", "\xE2\x86\x93"}, "Choose"});
  hs.push_back({{prompts::K(in, "confirm")}, T.go == "FLY" ? "Fly" : "Ride"});
  if (!nav.usingPad) hs.push_back({{"CLICK"}, "A stop on the map"});
  hs.push_back({{prompts::K(in, "cancel")}, "Cancel"});
  ui.pushAlpha(0);
  const float hintRight = sx - mg, hintW = uiw::hints(ui, 0, 0, u, hs, white, white, hintRight - mg - 14 * u) - 22 * u;
  ui.popAlpha();
  const float hx = mg, hy = SH - mg - fh, hw = hintW + 28 * u;
  M.fitTo = {(mg + 8 * u) / d, (mg + headH + 6 * u) / d, (sx - 14 * u) / d, (hy - 40 * d) / d};
  M.tvFit();
  // the list's rows, each as tall as its text
  struct Row { float y, h, prW; std::vector<std::string> meta; std::string pr; bool tag; };
  std::vector<Row> rows(static_cast<size_t>(n));
  const float dotW = 18 * u, nameFs = 20 * u, metaFs = 13 * u, chipH = 21 * u;
  float listH = 0;
  for (int i = 0; i < n; i++) {
    const TravelDest& q = T.dests[size_t(i)];
    Row& r = rows[size_t(i)];
    r.tag = !q.tag.empty();
    r.pr = r.tag ? q.tag : q.price >= 0 ? "$" + fmtInt(q.price) : std::string();
    r.prW = r.pr.empty() ? 0 : r.tag ? uiw::chipWidth(ui, chipH, r.pr) : ui.textWidth(r.pr, 18 * u, UiFont::CondSemiItalic);
    const float textW = inW - 14 * u - dotW - 11 * u - (r.prW > 0 ? r.prW + 12 * u : 0) - 10 * u;
    if (!q.meta.empty()) r.meta = uiw::wrap(ui, q.meta, metaFs, UiFont::BodySemi, textW);
    r.h = 9 * u + 23 * u + float(r.meta.size()) * 18 * u + 9 * u;
    r.y = listH;
    listH += r.h + (i + 1 < n ? 4 * u : 0);
  }
  const TravelDest* cur = M.tvFi >= 0 && M.tvFi < n ? &T.dests[size_t(M.tvFi)] : nullptr;
  const float planH = cur && !cur->plan.empty() ? 14 * u + 1 * u + 14 * u + 26 * u + 10 * u + 14 * u + 4 * u + 26 * u : 0.f;
  const float goH = 46 * u, cancelH = 34 * u, listTop = 16 * u + 14 * u + 11 * u;
  const float fixedH = listTop + planH + 16 * u + goH + 9 * u + cancelH + 16 * u;
  const float listVis = std::min(listH, std::max(60 * u, bh - fixedH)), sideH = fixedH + listVis, listY = sy + listTop, maxScroll = std::max(0.f, listH - listVis);
  const float goY = listY + listVis + planH + 16 * u, cancelY = goY + goH + 9 * u;
  auto inRect = [&](vec2 p, float x, float y, float w, float h) { return p.x >= x && p.x <= x + w && p.y >= y && p.y <= y + h; };
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;

  // ---- input (travel.js key(): the arrows / W A S D / Tab move, Enter / Space ride, 1-9 pick, Esc cancels)
  auto cancel = [&]() { M.tvOpen = false; auto f = T.onCancel; if (f) f(); };
  if (nav.cancel || nav.menu) { cancel(); return false; }
  bool moved = false;
  int step = (nav.down || nav.right || nav.tabNext ? 1 : 0) - (nav.up || nav.left || nav.tabPrev ? 1 : 0);
  for (platform::Key k : nav.keys) {
    if (k == platform::Key::BracketRight || k == platform::Key::Tab) step = 1;
    else if (k == platform::Key::BracketLeft) step = -1;
    else if (int(k) >= int(platform::Key::Digit1) && int(k) <= int(platform::Key::Digit9)) {
      int i = int(k) - int(platform::Key::Digit1);
      if (i < n) { M.tvFi = i; travelChoose(); return M.tvOpen; }
    }
  }
  if (step && n) { M.tvFi = ((M.tvFi + step) % n + n) % n; moved = true; }
  if (nav.wheel != 0 && mouseOk && inRect(nav.mouse, sx, listY, sideW, listVis)) M.tvScroll = std::clamp(M.tvScroll - nav.wheel * 40 * u, 0.f, maxScroll);
  if (std::fabs(nav.stickR.y) > 0.2f) M.tvScroll = std::clamp(M.tvScroll + nav.stickR.y * float(dt) * 700 * u, 0.f, maxScroll);
  const bool overSide = mouseOk && inRect(nav.mouse, sx, sy, sideW, sideH);
  int overRow = -1;
  const bool overGo = mouseOk && inRect(nav.mouse, inX, goY, inW, goH), overCancel = mouseOk && inRect(nav.mouse, inX, cancelY, inW, cancelH);
  if (mouseOk && inRect(nav.mouse, sx, listY, sideW, listVis))
    for (int i = 0; i < n; i++) { float ry = listY + rows[size_t(i)].y - M.tvScroll; if (nav.mouse.y >= ry && nav.mouse.y <= ry + rows[size_t(i)].h) overRow = i; }
  int overSpot = -1;
  if (mouseOk && !overSide) {
    float px = nav.mouse.x / d, py = nav.mouse.y / d, bd = 1e9f;
    for (const auto& s : M.tvSpots) { float dd = std::hypot(s.x - px, s.y - py) - s.r; if (dd < 6 && dd < bd) { bd = dd; overSpot = s.i; } }
  }
  if (nav.mouseMoved || nav.click) { if (overRow >= 0) M.tvFi = overRow; else if (overSpot >= 0) M.tvFi = overSpot; }
  if (nav.click && mouseOk) {
    if (overCancel) { cancel(); return false; }
    if (overRow >= 0 || overSpot >= 0 || overGo) { travelChoose(); if (!M.tvOpen) return false; }
  }
  if (nav.confirm) { travelChoose(); if (!M.tvOpen) return false; }
  if (moved && M.tvFi < n) {   // (scrollIntoView: nearest)
    const Row& r = rows[size_t(M.tvFi)];
    if (r.y < M.tvScroll) M.tvScroll = r.y;
    else if (r.y + r.h > M.tvScroll + listVis) M.tvScroll = r.y + r.h - listVis;
  }
  M.tvScroll = std::clamp(M.tvScroll, 0.f, maxScroll);
  cur = M.tvFi >= 0 && M.tvFi < n ? &T.dests[size_t(M.tvFi)] : nullptr;
  M.mk = Live();
  M.buildTiles();

  // ---- draw: the map
  const float fade = uiw::ease((M.now - M.tvOpenT) / 0.28);
  M.drawn = 0;
  ui.pushAlpha(fade);
  ui.rect(0, 0, SW, SH, hex(0xe9eff8));
  M.panels.clear();
  auto keep = [&](float x, float y, float w, float h) { M.panels.push_back({x / d - 4, y / d - 4, (x + w) / d + 4, (y + h) / d + 4}); };
  keep(mg, mg, headW, headH); keep(sx, sy, sideW, sideH); keep(hx, hy, hw, fh);
  M.cover = M.panels;
  M.rim = {M.fitTo.x0 + 20, M.fitTo.y0 + 24, M.fitTo.x1 - 20, M.fitTo.y1};
  keep(mg, hy - 40 * d, 200 * d, 40 * d);
  M.tvDrawMap(you, heading);
  M.placeLabels();
  M.panels.clear();
  // ---- the head
  uiw::pane(ui, mg, mg, headW, headH, 13 * u, u);
  {
    float x = mg + 16 * u, y = mg + 13 * u;
    if (!T.kicker.empty()) { uiw::heading(ui, x, y, u, tone::amber, T.kicker); y += 19 * u; }
    ui.textLH(x, y, 31 * u, 30 * u, UiFont::CondItalic, white, T.title);
    y += 33 * u;
    x += ui.textLH(x, y, 26 * u, subFs, UiFont::BodySemi, tone::dim, T.subPre);
    x += ui.textLH(x, y, 26 * u, boldFs, UiFont::CondItalic, white, T.subBold);
    ui.textLH(x, y, 26 * u, subFs, UiFont::BodySemi, tone::dim, T.subPost);
  }
  // ---- the list
  uiw::pane(ui, sx, sy, sideW, sideH, 13 * u, u);
  {
    uiw::heading(ui, inX, sy + 16 * u, u, tone::faint, !T.listHead.empty() ? upper(T.listHead) : "WHERE TO?");
    ui.pushClip(sx, listY, sideW, listVis);
    for (int i = 0; i < n; i++) {
      const TravelDest& q = T.dests[size_t(i)];
      const Row& r = rows[size_t(i)];
      const bool sel = i == M.tvFi;
      const float rx = inX - 4 * u, rw = inW + 8 * u, ry = listY + r.y - M.tvScroll, cy = ry + r.h / 2;
      if (ry + r.h < listY || ry > listY + listVis) continue;
      uiw::rowBack(ui, rx, ry, rw, r.h, u, sel ? 1.f : 0.f, overRow == i && !sel);
      ui.pushAlpha(q.disabled ? 0.5f : 1.f);
      // the stop on its line, a race's pin in its colour
      const float dx = inX + 14 * u, rr = dotW / 2;
      if (q.color) {
        const vec2 ctr(dx + rr, cy - rr * 0.25f);
        auto pin = [&](float k, const vec4& c) {
          std::vector<vec2> pts;
          for (int a2 = 0; a2 <= 16; a2++) { const float t = PIf * (0.75f + 1.5f * float(a2) / 16); pts.push_back(ctr + vec2(std::cos(t), std::sin(t)) * (rr * 0.8f * k)); }
          pts.push_back(ctr + vec2(0, rr * 1.2f * k));
          ui.polyAA(pts, c);
        };
        pin(1.24f, white);
        pin(1, hex(q.color == 0x141414 ? 0x161616 : q.color));
        ui.circle(ctr.x, ctr.y, rr * 0.28f, white);
      } else { ui.ring(dx + rr, cy, rr * 0.72f, 2.4f * u, sel ? tone::accent : a(white, 0.6f)); if (sel) ui.circle(dx + rr, cy, rr * 0.3f, white); }
      const float tx = dx + dotW + 11 * u, textW = inW - 14 * u - dotW - 11 * u - (r.prW > 0 ? r.prW + 12 * u : 0) - 10 * u;
      float ty = ry + 9 * u;
      ui.textLH(tx, ty, 23 * u, nameFs, UiFont::CondItalic, white, uiw::ellipsis(ui, q.name, nameFs, UiFont::CondItalic, textW));
      ty += 23 * u;
      for (const std::string& ml : r.meta) { ui.textLH(tx, ty, 18 * u, metaFs, UiFont::BodySemi, sel ? tone::dim : tone::faint, ml); ty += 18 * u; }
      if (!r.pr.empty()) {
        const float px = inX + inW - 6 * u - r.prW;
        if (r.tag) uiw::chip(ui, px, cy - chipH / 2, chipH, upper(r.pr).find("FREE") != std::string::npos ? tone::green : tone::sky, r.pr);
        else ui.textLH(px, ry, r.h, 18 * u, UiFont::CondSemiItalic, q.shortMoney ? tone::accent : tone::amber, r.pr);
      }
      ui.popAlpha();
    }
    ui.popClip();
    if (maxScroll > 1) {
      const float th = std::max(24 * u, listVis * listVis / listH), ty = listY + (listVis - th) * (M.tvScroll / maxScroll);
      ui.roundRect(sx + sideW - 7 * u, ty, 3 * u, th, 1.5f * u, a(white, 0.35f));
    }
    // the plan
    if (cur && planH > 0) {
      float py = listY + listVis + 14 * u;
      ui.rect(inX, py, inW, std::max(1.f, u), tone::line);
      py += 15 * u;
      float px = inX;
      if (cur->planColor) { ui.circle(px + 7 * u, py + 13 * u, 7 * u, white); ui.circle(px + 7 * u, py + 13 * u, 5.6f * u, hex(cur->planColor == 0x141414 ? 0x161616 : cur->planColor)); px += 22 * u; }
      ui.textLH(px, py, 26 * u, 22 * u, UiFont::CondItalic, white, uiw::ellipsis(ui, cur->planName, 22 * u, UiFont::CondItalic, inX + inW - px));
      py += 36 * u;
      const float cw = (inW - 20 * u) / 3;
      for (size_t k = 0; k < cur->plan.size() && k < 3; k++) {
        const float cx = inX + float(k) * (cw + 10 * u);
        const auto& cell = cur->plan[k];
        uiw::heading(ui, cx, py, u, tone::faint, cell.k);
        const float uw = cell.unit.empty() ? 0 : ui.textWidth(cell.unit, 13 * u, UiFont::BodySemi) + 5 * u, fs = 23 * u;
        const float vw = ui.textFit(cx, py + 18 * u + (26 * u - ui.lineHeight(fs, UiFont::CondSemiItalic)) / 2, cw - uw, fs, UiFont::CondSemiItalic, white, cell.v);
        if (uw > 0) ui.textLH(cx + vw + 5 * u, py + 20 * u, 26 * u, 13 * u, UiFont::BodySemi, tone::dim, cell.unit);
      }
    }
    if (cur) {
      auto cap1 = [](std::string s) { for (size_t i = 0; i < s.size(); i++) s[i] = char(i ? std::tolower(static_cast<unsigned char>(s[i])) : std::toupper(static_cast<unsigned char>(s[i]))); return s; };
      const std::string gl = T.goLabel ? T.goLabel(*cur) : cap1(T.go) + DOT + cur->name;
      uiw::button(ui, inX, goY, inW, goH, 17 * u, gl, !cur->disabled, uiw::Btn::Main, prompts::K(in, "confirm"), cur->disabled ? 0.5f : overGo ? 1.f : 0.96f);
    }
    uiw::button(ui, inX, cancelY, inW, cancelH, 14 * u, "Cancel", overCancel, uiw::Btn::Plain, prompts::K(in, "cancel"));
  }
  // ---- the scale, the hints
  M.drawScale(mg + 2 * u, hy - 12 * u);
  uiw::pane(ui, hx, hy, hw, fh, 11 * u, u);
  uiw::hints(ui, hx + 14 * u, hy + (fh - ui.kcHeight(u)) / 2, u, hs, a(white, 0.88f), a(white, 0.5f), hintRight);
  ui.popAlpha();
  return true;
}

} // namespace sl
