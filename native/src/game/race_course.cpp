#include "game/race_course.h"
#include "world/screen_spot.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "game/people.h"
#include "game/play.h"
#include "game/play_data.h"
#include "player/fans_rig.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {
namespace {
// what the finish needs, along the course from the line and across it
constexpr double HALL_BACK = -24.5, HALL_SIDE = 13.2, STAND_FRONT = 17.5, STAND_AT[2] = {28, 42}, FAR_AWAY = 1000;
constexpr double LEAD_HALF = 8.5;   // (the lane down from a start beside the platform)
constexpr float NET_H = 2.0f, HIGH_H = 4.3f;

dvec3 fwd(double yaw) { return {std::sin(yaw), 0, std::cos(yaw)}; }
dvec3 lateral(double h) { return {-std::cos(h), 0, std::sin(h)}; }   // (CourseLine::point: + to this side)
dvec3 in(const dvec3& o, double yaw, double x, double y, double z) { return {o.x + x * std::cos(yaw) + z * std::sin(yaw), o.y + y, o.z - x * std::sin(yaw) + z * std::cos(yaw)}; }
float hash(uint32_t a, uint32_t b = 0) { uint32_t h = a * 2654435761u ^ (b + 0x9e3779b9u) * 2246822519u; h ^= h >> 15; h *= 3266489917u; h ^= h >> 13; return float(h & 0xffffff) / float(0x1000000); }

gfx::Texture upload(gfx::Device& dev, Canvas2D& g, gfx::Wrap wrap = gfx::Wrap::Clamp) {
  const auto& px = g.pixels();
  const int W = g.width(), H = g.height();
  std::vector<uint8_t> f(px.size());
  for (int y = 0; y < H; y++) std::copy_n(&px[size_t(H - 1 - y) * size_t(W) * 4], size_t(W) * 4, &f[size_t(y) * size_t(W) * 4]);
  gfx::TextureDesc d;
  d.width = W; d.height = H; d.format = gfx::TexFormat::SRGBA8; d.pack = true; d.wrap = wrap; d.anisotropy = 8;
  return dev.createTexture(d, f.data());
}
Material plain(const char* name, float rough, float metal) { Material m; m.name = name; m.baseColor = vec4(1); m.vertexColor = true; m.roughness = rough; m.metallic = metal; m.shading = 7; return m; }
Material printed(const char* name, gfx::Texture t, float rough = 0.7f) { Material m; m.name = name; m.baseColor = vec4(1); m.baseTex = t; m.roughness = rough; m.metallic = 0; m.shading = 7; return m; }

std::string upper(const std::string& s) {
  std::string o = s;
  for (size_t i = 0; i < o.size(); i++) {
    const uint8_t c = uint8_t(o[i]);
    if (c >= 'a' && c <= 'z') o[i] = char(c - 32);
    else if (c == 0xc3 && i + 1 < o.size() && uint8_t(o[i + 1]) >= 0xa0 && uint8_t(o[i + 1]) != 0xb7) { o[i + 1] = char(uint8_t(o[i + 1]) - 0x20); i++; }
  }
  return o;
}
void fit(Canvas2D& g, const std::string& t, float x, float y, float px, float maxW) {
  float s = px;
  do { g.font("700 " + std::to_string(int(s)) + "px Barlow"); if (g.measureText(t) <= maxW) break; s -= 2; } while (s > 12);
  g.fillText(t, x, y);
}
// a lettered board: its middle, the way it faces, its size, its piece of the sheet (left, top, right, bottom in pixels)
void sign(Geo& g, const Canvas2D& c, vec3 at, vec3 n, float w, float h, vec4 px) {
  const vec3 r = glm::normalize(glm::cross(vec3(0, 1, 0), n)) * (w / 2), up = glm::normalize(glm::cross(n, r)) * (h / 2);
  const float W = float(c.width()), H = float(c.height()), u0 = px.x / W, u1 = px.z / W, v0 = 1 - px.w / H, v1 = 1 - px.y / H;
  const uint32_t o = uint32_t(g.pos.size());
  g.pos.insert(g.pos.end(), {at - r - up, at + r - up, at + r + up, at - r + up});
  g.nor.insert(g.nor.end(), 4, n); g.col.insert(g.col.end(), 4, vec3(1));
  g.uv.insert(g.uv.end(), {vec2(u0, v0), vec2(u1, v0), vec2(u1, v1), vec2(u0, v1)});
  g.idx.insert(g.idx.end(), {o, o + 1, o + 2, o, o + 2, o + 3});
}
void quad(Geo& g, const vec3& a, const vec3& b, const vec3& c, const vec3& d, const vec2& u0, const vec2& u1, const vec3& col = vec3(1)) {   // (a b along the bottom, c d along the top)
  const uint32_t o = uint32_t(g.pos.size());
  const vec3 n = glm::normalize(glm::cross(b - a, d - a));
  g.pos.insert(g.pos.end(), {a, b, c, d}); g.nor.insert(g.nor.end(), 4, n); g.col.insert(g.col.end(), 4, col);
  g.uv.insert(g.uv.end(), {vec2(u0.x, u0.y), vec2(u1.x, u0.y), vec2(u1.x, u1.y), vec2(u0.x, u1.y)});
  g.idx.insert(g.idx.end(), {o, o + 1, o + 2, o, o + 2, o + 3});
}
Geo tube(vec3 a, vec3 b, float r0, float r1, const vec3& c, int sides = 10) {
  Geo g = cylinderGeo(r1, r0, glm::length(b - a), sides);
  const vec3 d = glm::normalize(b - a), up(0, 1, 0);
  const mat4 R = std::fabs(d.y) > 0.9999f ? mat4(1) : glm::rotate(mat4(1), std::acos(d.y), glm::normalize(glm::cross(up, d)));
  g.transform(glm::translate(mat4(1), (a + b) * 0.5f) * R);
  g.col.assign(g.pos.size(), c);
  return g;
}
// a pillow of a box: rounded edges, its faces swelling a little (an air cushion)
Geo pillow(vec3 half, float r, float swell, const vec3& col) {
  Geo g;
  const int N = 10;
  for (int f = 0; f < 6; f++) {
    const int ax = f / 2, u = (ax + 1) % 3, v = (ax + 2) % 3;
    const float s = f % 2 ? 1.f : -1.f;
    const uint32_t o = uint32_t(g.pos.size());
    for (int j = 0; j <= N; j++) for (int i = 0; i <= N; i++) {
      const float a = float(i) / N * 2 - 1, b = float(j) / N * 2 - 1;
      vec3 p(0); p[ax] = s * half[ax]; p[u] = a * half[u]; p[v] = b * half[v];
      vec3 c = glm::clamp(p, -(half - vec3(r)), half - vec3(r)), d = p - c;
      const float L = glm::length(d);
      vec3 n(0); n[ax] = s;
      if (L > 1e-5f) { n = d / L; p = c + n * r; }
      p[ax] += s * swell * (1 - a * a) * (1 - b * b);
      g.pos.push_back(p); g.nor.push_back(n); g.col.push_back(col); g.uv.push_back(vec2(s > 0 ? (a + 1) / 2 : (1 - a) / 2, (b + 1) / 2));
    }
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
      const uint32_t k = o + uint32_t(j * (N + 1) + i), q[4] = {k, k + 1, k + uint32_t(N) + 2, k + uint32_t(N) + 1};
      if (s > 0) g.idx.insert(g.idx.end(), {q[0], q[1], q[2], q[0], q[2], q[3]});
      else g.idx.insert(g.idx.end(), {q[0], q[2], q[1], q[0], q[3], q[2]});
    }
  }
  return g;
}

// the course's friends (made up for this valley), eight to a sheet, each 512 x 128
struct Sponsor { const char *name, *back, *ink; int mark; };
constexpr Sponsor SPONSORS[8] = {{"NORDWAND", "#c8141c", "#ffffff", 0}, {"FIRNLICHT", "#ffffff", "#12305f", 1}, {"ADLERWACHS", "#f4c20d", "#15171a", 2}, {"LEGACY EXPRESS", "#0c5a3c", "#ffffff", 3},
                                 {"GLETSCHERQUELL", "#1b7fc4", "#ffffff", 4}, {"ALMKAFFEE", "#4a2617", "#f3e3c8", 5}, {"AUTOHAUS LEGACY", "#14171c", "#ffffff", 6}, {"SKI LEGACY", "#ffffff", "#c8141c", 0}};
vec4 sponsorCell(int i) { const float x = float(i % 2) * 512, y = float((i / 2) % 4) * 128; return {x + 1, y + 1, x + 511, y + 127}; }
void drawSponsor(Canvas2D& g, int i, float x, float y, float w, float h) {
  const Sponsor& s = SPONSORS[i];
  g.fillStyle(s.back); g.fillRect(x, y, w, h);
  g.fillStyle(s.ink); g.strokeStyle(s.ink); g.lineWidth(h * 0.055f);
  const float cx = x + h * 0.62f, cy = y + h * 0.5f, r = h * 0.27f;
  auto poly = [&](std::initializer_list<vec2> p) { g.beginPath(); bool first = true; for (vec2 q : p) { if (first) g.moveTo(cx + q.x * r, cy + q.y * r); else g.lineTo(cx + q.x * r, cy + q.y * r); first = false; } g.closePath(); g.fill(); };
  if (s.mark == 0) { poly({{-1.1f, 0.9f}, {-0.2f, -0.95f}, {0.12f, -0.2f}, {-0.35f, 0.9f}}); poly({{-0.1f, 0.9f}, {0.42f, -0.35f}, {1.15f, 0.9f}}); }
  else if (s.mark == 1) { g.beginPath(); g.arc(cx, cy, r * 0.46f, 0, 6.2832f); g.fill(); for (int k = 0; k < 8; k++) { const float a = float(k) * 0.7854f; g.beginPath(); g.moveTo(cx + std::cos(a) * r * 0.68f, cy + std::sin(a) * r * 0.68f); g.lineTo(cx + std::cos(a) * r * 1.1f, cy + std::sin(a) * r * 1.1f); g.stroke(); } }
  else if (s.mark == 2) { poly({{-1.25f, -0.45f}, {-0.3f, -0.2f}, {0, 0.05f}, {0.3f, -0.2f}, {1.25f, -0.45f}, {0.42f, 0.35f}, {0, 0.95f}, {-0.42f, 0.35f}}); }
  else if (s.mark == 3) { for (float o : {-0.55f, 0.05f, 0.65f}) poly({{o - 0.5f, -0.8f}, {o - 0.12f, -0.8f}, {o + 0.4f, 0}, {o - 0.12f, 0.8f}, {o - 0.5f, 0.8f}, {o, 0}}); }
  else if (s.mark == 4) { g.beginPath(); g.moveTo(cx, cy - r * 1.1f); g.bezierCurveTo(cx + r * 0.3f, cy - r * 0.4f, cx + r * 0.8f, cy, cx + r * 0.8f, cy + r * 0.35f); g.arc(cx, cy + r * 0.35f, r * 0.8f, 0, 3.1416f); g.bezierCurveTo(cx - r * 0.8f, cy, cx - r * 0.3f, cy - r * 0.4f, cx, cy - r * 1.1f); g.closePath(); g.fill(); }
  else if (s.mark == 5) { g.beginPath(); g.ellipse(cx, cy, r * 0.62f, r * 0.98f, 0.45f, 0, 6.2832f); g.fill(); g.strokeStyle(s.back); g.lineWidth(h * 0.04f); g.beginPath(); g.moveTo(cx + r * 0.42f, cy - r * 0.85f); g.quadraticCurveTo(cx - r * 0.35f, cy - r * 0.1f, cx + r * 0.1f, cy); g.quadraticCurveTo(cx + r * 0.4f, cy + r * 0.2f, cx - r * 0.42f, cy + r * 0.85f); g.stroke(); }
  else { g.beginPath(); g.arc(cx, cy, r * 0.9f, 0, 6.2832f); g.stroke(); g.beginPath(); g.arc(cx, cy, r * 0.28f, 0, 6.2832f); g.fill(); for (int k = 0; k < 3; k++) { const float a = -1.5708f + float(k) * 2.0944f; g.beginPath(); g.moveTo(cx, cy); g.lineTo(cx + std::cos(a) * r * 0.88f, cy + std::sin(a) * r * 0.88f); g.stroke(); } }
  g.textAlign("center"); g.textBaseline("alphabetic"); g.fillStyle(s.ink);
  fit(g, s.name, x + h * 1.05f + (w - h * 1.22f) / 2, y + h * 0.70f, h * 0.58f, w - h * 1.3f);
}
} // namespace

double RaceCourses::Rect::out(double px, double pz) const {
  const double dx = px - x, dz = pz - z, a = dx * c - dz * s, b = dx * s + dz * c;
  const double ox = std::max({a0 - a, a - a1, 0.0}), oz = std::max({b0 - b, b - b1, 0.0});
  return std::hypot(ox, oz);
}

// ---------------------------------------------------------------- the plan and the ground
bool RaceCourses::plan(const nlohmann::json& R) {
  if (!R.contains("places")) return false;
  for (const auto& [id, q] : R["places"].items()) {
    Site s;
    s.id = id; s.hall = id.rfind("bus_", 0) != 0;
    s.start = dvec3(q[0][0].get<double>(), q[0][1].get<double>(), q[0][2].get<double>()); s.startYaw = q[0][3].get<double>();
    s.finish = dvec3(q[1][0].get<double>(), q[1][1].get<double>(), q[1][2].get<double>()); s.finishYaw = q[1][3].get<double>();
    if (R.contains("ways") && R["ways"].contains(id)) {
      const auto& w = R["ways"][id];
      for (const auto& p : w["way"]) s.way.push_back(dvec3(p[0].get<double>(), p[2].get<double>(), p[1].get<double>()));
      Office o;
      o.at = dvec3(w["office"][0].get<double>(), w["office"][3].get<double>(), w["office"][1].get<double>()); o.yaw = w["office"][2].get<double>(); o.course = id;
      s.office = int(offices_.size()); offices_.push_back(o);
    }
    if (R.contains("leads") && R["leads"].contains(id)) for (const auto& p : R["leads"][id]) s.lead.push_back(dvec3(p[0].get<double>(), p[1].get<double>(), p[2].get<double>()));
    sites_.push_back(std::move(s));
  }
  if (R.contains("host")) for (const auto& [id, host] : R["host"].items()) for (Office& o : offices_) if (o.course == host.get<std::string>()) o.far.push_back(id);
  return !sites_.empty();
}

const RaceCourses::Office* RaceCourses::officeOf(const std::string& course) const {
  for (const Office& o : offices_) { if (o.course == course) return &o; for (const std::string& f : o.far) if (f == course) return &o; }
  return nullptr;
}
const RaceCourses::Site* RaceCourses::site(const Course& c) const { for (const Site& s : sites_) if (s.id == c.id) return &s; return nullptr; }

bool RaceCourses::keepsFree(double x, double z) const {
  for (const Rect& r : free_) if (std::fabs(x - r.x) < 90 && std::fabs(z - r.z) < 90 && r.out(x, z) < 2.5) return true;
  return world_ && world_->snowWayGap(x, z) < 3;
}

void RaceCourses::layGround(World& world) {
  world_ = &world;
  auto area = [&](const dvec3& o, double yaw, double a0, double a1, double b0, double b1, double soft) { free_.push_back({o.x, o.z, std::cos(yaw), std::sin(yaw), a0, a1, b0, b1, soft}); };
  for (Site& s : sites_) {
    if (!s.hall) continue;
    // (tools/races/leads.py: the start beside the platform, and the lane from there into the old line)
    if (s.lead.size() > 2) world.addSnowWay(s.lead, LEAD_HALF);
    // the start: level from the hall's yard to the wands
    s.start.y = world.meshHeight(s.start.x, s.start.z);
    // the finish: the stands on the side where the ground beside the run lies lower, the big screen across from them
    s.finish.y = world.meshHeight(s.finish.x, s.finish.z);
    const dvec3 f = fwd(s.finishYaw), l = lateral(s.finishYaw);
    auto at = [&](double lat, double b) { return s.finish + l * lat + f * b; };
    double rise[2] = {0, 0};
    for (int k = 0; k < 2; k++) for (double b = 22; b <= 48; b += 4) for (double a = 18; a <= 27; a += 3) { const dvec3 p = at(k ? a : -a, b), q = at(k ? 15 : -15, b); rise[k] += std::fabs(world.meshHeight(p.x, p.z) - world.meshHeight(q.x, q.z)); }
    s.stands = rise[1] <= rise[0] ? 1 : -1;
    std::vector<std::pair<dvec3, glm::dvec4>> pads;
    auto pad = [&](double lat, double b, double ha, double hb) { dvec3 p = at(lat, b); const dvec3 e = at(lat > 0 ? 16.2 : -16.2, b); p.y = world.meshHeight(e.x, e.z); pads.push_back({p, {-ha, ha, -hb, hb}}); };
    for (double b : STAND_AT) pad(s.stands * 21.9, b, 4.7, 6.7);
    pad(-s.stands * 21.0, 32, 3.6, 5.6);     // the screen
    pad(-s.stands * 20.0, -9, 2.6, 2.6);     // the camera tower
    pad(-s.stands * 20.2, 14, 3.0, 3.2);     // the leader's corner
    pad(-s.stands * 20.6, 48, 3.4, 4.0);     // the podium
    world.addStationFloor(s.start.x, s.start.z, s.startYaw, s.start.y, {-HALL_SIDE, HALL_SIDE, HALL_BACK, 1.4});
    for (const auto& [p, r] : pads) world.addStationFloor(p.x, p.z, s.finishYaw, p.y, r);
    area(s.start, s.startYaw, -HALL_SIDE - 1, HALL_SIDE + 1, HALL_BACK - 1, 5, 8);
    area(s.finish, s.finishYaw, -29, 29, -14, 60, 9);
    if (s.office >= 0) {
      Office& o = offices_[size_t(s.office)];
      world.addStationFloor(o.at.x, o.at.z, o.yaw, o.at.y, {-5.8, 7.2, -3.6, 3.6});
      area(o.at, o.yaw, -8, 9, -6, 12, 6);
      if (s.way.size() > 2) { s.way.back().y = s.start.y; world.addSnowWay(s.way, 1.55); }
    }
  }
  // (no trees on the level places and the ways)
  for (Site& s : sites_) {
    if (!s.hall) continue;
    dvec2 mn(s.start.x, s.start.z), mx = mn;
    for (const auto* l : {&s.way, &s.lead}) for (const dvec3& p : *l) { mn = glm::min(mn, dvec2(p.x, p.z)); mx = glm::max(mx, dvec2(p.x, p.z)); }
    World::ForestCut c;
    c.bmin = mn - dvec2(46); c.bmax = mx + dvec2(46);
    c.fn = [this](double x, double z, double f) {
      for (const Rect& r : free_) if (std::fabs(x - r.x) < 90 && std::fabs(z - r.z) < 90) f *= smoothstep(1.0, r.soft, r.out(x, z));
      const double g = world_->snowWayGap(x, z);
      return g < 7 ? f * smoothstep(2.4, 6.0, g) : f;
    };
    world.forestCuts.push_back(c);
    c.bmin = dvec2(s.finish.x, s.finish.z) - dvec2(95); c.bmax = dvec2(s.finish.x, s.finish.z) + dvec2(95);
    world.forestCuts.push_back(c);
  }
}

// ---------------------------------------------------------------- what everything shares
void RaceCourses::looks(const FontSet& fonts) {
  gfx::Device& dev = *dev_;
  {
    Canvas2D g(1024, 512, &fonts);
    for (int i = 0; i < 8; i++) drawSponsor(g, i, float(i % 2) * 512, float(i / 2) * 128, 512, 128);
    sponsors_ = upload(dev, g);
  }
  {   // the gates' panels: red with a sponsor, blue with the slanting white band the rules ask for
    Canvas2D g(1024, 342, &fonts);
    for (int k = 0; k < 2; k++) {
      const float x = float(k) * 512;
      g.fillStyle(k ? "#1450b8" : "#d3161e"); g.fillRect(x, 0, 512, 342);
      if (k) { g.save(); g.beginPath(); g.rect(x, 0, 512, 342); g.clip(); g.fillStyle("#f4f6f8"); g.beginPath(); g.moveTo(x + 150, 342); g.lineTo(x + 236, 342); g.lineTo(x + 372, 0); g.lineTo(x + 286, 0); g.closePath(); g.fill(); g.restore(); }
      else { g.textAlign("center"); g.textBaseline("alphabetic"); g.fillStyle("#ffffff"); fit(g, "NORDWAND", x + 256, 200, 118, 420); g.fillRect(x + 60, 232, 392, 10); }
      // (the sleeves the poles run through, the hem)
      g.fillStyle("rgba(0,0,0,0.16)"); g.fillRect(x, 0, 26, 342); g.fillRect(x + 486, 0, 26, 342);
      g.fillStyle("rgba(0,0,0,0.10)"); g.fillRect(x, 0, 512, 9); g.fillRect(x, 333, 512, 9);
    }
    flags_ = upload(dev, g);
  }
  auto mesh = [&](const char* col, float w) {
    Canvas2D g(128, 128, &fonts);
    g.clearRect(0, 0, 128, 128);
    g.strokeStyle(col); g.lineWidth(w);
    for (int k = -128; k <= 128; k += 32) { g.beginPath(); g.moveTo(float(k), 0); g.lineTo(float(k + 128), 128); g.stroke(); g.beginPath(); g.moveTo(float(k + 128), 0); g.lineTo(float(k), 128); g.stroke(); }
    return upload(dev, g, gfx::Wrap::Repeat);
  };
  mesh_ = mesh("#d8221a", 5); highMesh_ = mesh("#22384f", 4);

  // the poles: a hinge in a black sleeve, a slim tube in the gate's colour, a cap
  const vec3 tone[2] = {hexColor("#d3161e"), hexColor("#1450b8")}, black = hexColor("#17191c");
  auto pole = [&](Geo& g, float x, const vec3& col, bool fine) {
    if (!fine) { MeshKit K(1); K.bar(0, vec3(x, -0.2f, 0), vec3(x, 1.80f, 0), 0.034f, col); g.append(K.merge(0, false)); return; }
    g.append(tube(vec3(x, -0.3f, 0), vec3(x, 0.10f, 0), 0.020f, 0.020f, black, 10));
    g.append(tube(vec3(x, 0.10f, 0), vec3(x, 0.17f, 0), 0.017f, 0.014f, black, 8));
    g.append(tube(vec3(x, 0.16f, 0), vec3(x, 1.80f, 0), 0.0145f, 0.0135f, col, 10));
    Geo cap = cylinderGeo(0.006f, 0.0138f, 0.016f, 10); cap.translate(x, 1.808f, 0); cap.col.assign(cap.pos.size(), col); g.append(cap);
  };
  for (int k = 0; k < 2; k++) for (int far = 0; far < 2; far++) {
    Geo poles, cloth, single;
    pole(poles, 0, tone[k], !far); pole(poles, 0.75f, tone[k], !far); pole(single, 0, tone[k], !far);
    // the panel between them, taut at the poles and a little loose in the middle; both sides read right
    const int nx = far ? 1 : 8, ny = far ? 1 : 4;
    auto P = [&](float u, float v) { return vec3(0.75f * u, 1.02f + 0.60f * v - (far ? 0 : 0.012f * std::sin(u * 3.1416f) * (v > 0.5f ? 1.f : -1.f)), far ? 0 : 0.028f * std::sin(u * 3.1416f) * (0.4f + 0.6f * std::sin(v * 3.1416f)) + 0.006f * std::sin(u * 14 + v * 5)); };
    for (int j = 0; j < ny; j++) for (int i = 0; i < nx; i++) {
      const float u0 = float(i) / float(nx), u1 = float(i + 1) / float(nx), v0 = float(j) / float(ny), v1 = float(j + 1) / float(ny), o = float(k) * 0.5f;
      const vec3 a = P(u0, v0), b = P(u1, v0), c = P(u1, v1), d = P(u0, v1), t(0, 0, 0.003f);
      quad(cloth, a + t, b + t, c + t, d + t, vec2(o + u0 * 0.5f, v0), vec2(o + u1 * 0.5f, v1));
      quad(cloth, b - t, a - t, d - t, c - t, vec2(o + (1 - u1) * 0.5f, v0), vec2(o + (1 - u0) * 0.5f, v1));
    }
    if (!far) cloth.smoothNormals();
    auto m = buildModel(dev, {{std::move(poles), plain("gate_pole", 0.38f, 0)}, {std::move(cloth), printed("gate_flag", flags_, 0.78f)}}, "race_gate");
    auto q = buildModel(dev, {{std::move(single), plain("gate_pole", 0.38f, 0)}}, "slalom_pole");
    (far ? pairFar_ : pair_)[k] = m; (far ? poleFar_ : pole_)[k] = q;
    batch_[k + far * 2].init(dev, *m, 640); batch_[4 + k + far * 2].init(dev, *q, 640);
  }
  {   // a start wand: a thin rod on a hub, pushed open by the shins
    Geo g = tube(vec3(0, 0.62f, 0), vec3(0.92f, 0.62f, 0), 0.008f, 0.006f, hexColor("#1a1c1f"), 8);
    g.append(tube(vec3(0.74f, 0.62f, 0), vec3(0.925f, 0.62f, 0), 0.0085f, 0.0075f, hexColor("#e02a1c"), 8));
    g.append(tube(vec3(0, 0.57f, 0), vec3(0, 0.67f, 0), 0.026f, 0.026f, hexColor("#2a2d31"), 12));
    wand_ = buildModel(dev, {{std::move(g), plain("wand", 0.4f, 0.1f)}}, "start_wand");
  }
  for (int k = 0; k < 3; k++) {   // the air cushions in front of the trees, three colours, lettered
    const vec3 col = hexColor(k == 0 ? "#c8141c" : k == 1 ? "#eceff2" : "#1450b8");
    Geo g = pillow(vec3(1.5f, 0.95f, 0.42f), 0.24f, 0.07f, col), s;
    g.translate(0, 0.86f, 0);
    // (seams)
    for (float x : {-0.5f, 0.5f}) { Geo t = tube(vec3(x, 0.05f, 0.455f), vec3(x, 1.66f, 0.455f), 0.012f, 0.012f, col * 0.8f, 6); g.append(t); }
    Canvas2D dummy(1024, 512, nullptr);
    sign(s, dummy, vec3(0, 1.04f, 0.507f), vec3(0, 0, 1), 2.0f, 0.5f, sponsorCell(k == 0 ? 0 : k == 1 ? 7 : 4));
    cushion_[k] = buildModel(dev, {{std::move(g), plain("cushion", 0.42f, 0)}, {std::move(s), printed("cushion_print", sponsors_, 0.5f)}}, "air_cushion");
  }
}

// the spectators: the townsfolk's characters caught in a few moments of clapping, cheering, waving and watching (their
// own skeletons and keyframes, their skin worked out here once), drawn by the hundred
void RaceCourses::bakeCrowd(const std::vector<std::shared_ptr<FanKit>>& kits) {
  using namespace fans;
  const int A[ACTS][2] = {{CLAPHI_O, CLAPHI_S}, {VUP_A, VUP_B}, {WAVE_A, WAVE_B}, {STAND_L, HOLD}};
  const int CALM[ACTS][2] = {{STAND_L, HOLD}, {HOLD, STAND_R}, {STAND_R, STAND_L}, {HOLD, HOLD}};   // (nobody racing: hands down)
  const char* COL[] = {"#c4252b", "#1f5fae", "#e0a11b", "#2b7a4b", "#e8e6e0", "#24282e", "#d8662a", "#7a2f6a", "#2f8f9c", "#8c1d2c", "#3f4d8f", "#b9c23a"};
  size_t tris = 0; int look = 0;
  for (const auto& kit : kits) {
    if (!kit || kit->kq.empty()) continue;
    kits_.push_back(kit);
    for (int act = 0; act < ACTS; act++, look++) {
      // (its jacket in another colour: the average of the cloth's own is what the new one replaces)
      // (Dec 31 2026: the new characters keep their colours in a picture up to the middle distance; the crowd looked for
      // painted corners there, found none and stood round the finish all grey. Their own picture now, the cloth dyed over it)
      const FanKit::Geo& G1 = kit->geos[kit->geos[1].col ? 1 : 2];
      dvec3 mean(0); double n = 0;
      if (G1.col) for (size_t i = 0; i < G1.nBody; i++) if (G1.Info[i * 3 + 1] > 0.5f) { mean += dvec3(G1.C[i * 3], G1.C[i * 3 + 1], G1.C[i * 3 + 2]); n++; }
      const vec3 want = hexColor(COL[size_t(look * 5 + act) % (sizeof COL / sizeof *COL)]);
      dyeOf_.push_back(n > 20 ? want : vec3(-1));
      vec3 ratio(1);
      if (n > 20) for (int c = 0; c < 3; c++) ratio[c] = std::clamp(float(want[c] / std::max(0.015, mean[c] / n)), 0.02f, 9.f);
      for (int ph = 0; ph < STEPS; ph++) {
        const bool calm = ph == PHASES;
        const int ks[2] = {calm ? CALM[act][0] : A[act][0], calm ? CALM[act][1] : A[act][1]};
        const double w1 = calm ? 0.15 + 0.2 * hash(uint32_t(look), 9) : double(ph) / (PHASES - 1), ws[2] = {1 - w1, w1}; const float wf[2] = {float(ws[0]), float(ws[1])};
        float L[NB * 4] = {}, W[NB * 4] = {}, Pw[NB * 3] = {}, pal[NB * 12] = {};
        for (int b = 0; b < NBA; b++) blendN(kit->kq.data(), b, ks, wf, 2, &L[b * 4]);
        double h[3] = {0, 0, 0};
        for (int c = 0; c < 3; c++) h[c] = kit->kh[size_t(ks[0]) * 3 + size_t(c)] * ws[0] + kit->kh[size_t(ks[1]) * 3 + size_t(c)] * ws[1];
        composeRow(*kit, L, h[0], h[1], h[2], (hash(uint32_t(look), 7) - 0.5) * 0.7, 0.02, nullptr, false, pal, W, Pw);
        for (int d = 0; d < 2; d++) {
          const FanKit::Geo& G = kit->geos[size_t(d + 1)];
          Geo g;
          g.pos.resize(G.nBody); g.nor.resize(G.nBody); g.col.resize(G.nBody); g.uv.assign(G.nBody, vec2(0));
          for (size_t i = 0; i < G.nBody; i++) {
            const vec4 p(G.P[i * 3], G.P[i * 3 + 1], G.P[i * 3 + 2], 1); const vec3 nn(G.N[i * 3], G.N[i * 3 + 1], G.N[i * 3 + 2]);
            vec3 q(0), m(0);
            for (int k = 0; k < 4; k++) {
              const float w = G.Wt[i * 4 + size_t(k)];
              if (w <= 0) continue;
              const float* R = &pal[size_t(std::lround(G.Bn[i * 4 + size_t(k)])) * 12];
              for (int r = 0; r < 3; r++) { q[r] += w * (R[r * 4] * p.x + R[r * 4 + 1] * p.y + R[r * 4 + 2] * p.z + R[r * 4 + 3]); m[r] += w * (R[r * 4] * nn.x + R[r * 4 + 1] * nn.y + R[r * 4 + 2] * nn.z); }
            }
            vec3 c = G.col ? vec3(G.C[i * 3], G.C[i * 3 + 1], G.C[i * 3 + 2]) : vec3(0.5f);
            if (n > 20 && G.Info[i * 3 + 1] > 0.5f) c = glm::min(c * ratio, vec3(0.95f));
            g.pos[i] = q; g.nor[i] = glm::length(m) > 1e-5f ? glm::normalize(m) : vec3(0, 1, 0); g.col[i] = c;
          }
          Material m = plain("spectator", 0.85f, 0);
          const Model* own = kit->lod[d + 1].get();
          if (!G.col && G.uv && own && !own->materials.empty() && own->materials[0].baseTex) {
            constexpr float DYE = 6;   // (a corner's colour goes up to 1: the rest of the dye's strength in the material's)
            for (size_t i = 0; i < G.nBody; i++) {
              g.uv[i] = vec2(G.U[i * 2], G.U[i * 2 + 1]);
              g.col[i] = glm::min((n > 20 && G.Info[i * 3 + 1] > 0.5f ? ratio : vec3(1)) / DYE, vec3(1));
            }
            m.baseTex = own->materials[0].baseTex; m.baseImage = own->materials[0].baseImage;
            m.baseColor = vec4(DYE, DYE, DYE, 1);
          }
          g.idx.assign(G.idx.begin(), G.idx.begin() + long(G.nBodyIdx));
          if (d == 0 && ph == 0) tris += g.idx.size() / 3;
          crowd_[d].push_back(buildModel(*dev_, {{std::move(g), m}}, "spectator"));
        }
      }
    }
  }
  for (int d = 0; d < 2; d++) {
    for (const auto& m : crowd_[d]) { crowdBatch_[d].push_back(std::make_unique<MatrixInstanceBatch>()); crowdBatch_[d].back()->init(*dev_, *m, 48); }
    crowdInst_[d].resize(crowd_[d].size());
  }
  SL_INFO("races: %d looks of spectators, %zu triangles each on average", look, look ? tris / size_t(look) : 0);
}

namespace {
std::shared_ptr<Model> part(AssetManager& assets, const char* n, int tex = 2048) {
  ModelLoadOptions mo;
  mo.lodRatios = {0.32f, 0.09f}; mo.maxTextureSize = mo.colorTextureSize = tex;
  auto m = assets.model(std::string("race/") + n, mo);
  if (!m) { SL_WARN("race/%s missing", n); return m; }
  for (Material& q : m->materials) {
    const std::string k = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
    if (k.rfind("glass", 0) == 0) { q.baseColor = vec4(0.50f, 0.60f, 0.65f, 0.16f); q.alpha = Material::Alpha::Blend; q.doubleSided = true; q.roughness = 0.05f; q.metallic = 0.05f; }
    else if (k.rfind("lamp_warm", 0) == 0) { q.emissive = hexColor("#ffdfae") * 2.4f; q.emissiveNight = vec2(0.30f, 1.0f); }
    else if (k.rfind("lamp_green", 0) == 0) { q.baseColor = vec4(hexColor("#0f5a2c"), 1); q.emissive = hexColor("#1fd866") * 1.3f; q.emissiveNight = vec2(0.8f, 0.9f); }
    else if (k.rfind("lamp_red", 0) == 0) { q.baseColor = vec4(hexColor("#5a0c0a"), 1); q.emissive = hexColor("#ff1408") * 0.8f; q.emissiveNight = vec2(0.6f, 0.7f); }
    else if (k.rfind("screen", 0) == 0) { q.emissive = hexColor("#12305a") * 1.0f; q.emissiveNight = vec2(0.6f, 0.7f); }
  }
  return m;
}
std::string km(double m) { char b[32]; if (m >= 1000) std::snprintf(b, sizeof b, "%.1f km", m / 1000); else std::snprintf(b, sizeof b, "%.0f m", m); return b; }
const char* DISCIPLINE(const std::string& k) { return k == "DH" ? "DOWNHILL" : k == "SG" ? "SUPER-G" : k == "SL" ? "SLALOM" : k == "SX" ? "SKI CROSS" : "GIANT SLALOM"; }

// the course drawn as on a trail map: the slope from above, start at the top, the run in red, its height below
void drawCourse(Canvas2D& g, const Course& c, float x, float y, float w, float h, bool dark) {
  const CourseLine& L = c.line;
  const int n = std::min(L.n, int(c.finish.s / L.ds) + 1);
  // (turned so that the finish lies below the start)
  const double hd = std::atan2(c.finish.x - c.start.x, c.finish.z - c.start.z), cs = std::cos(hd), sn = std::sin(hd);
  std::vector<vec2> P; vec2 lo(1e9f), hi(-1e9f);
  for (int i = 0; i < n; i += 4) { const double dx = L.X[size_t(i)] - c.start.x, dz = L.Z[size_t(i)] - c.start.z; const vec2 p(float(-(dx * cs - dz * sn)), float(dx * sn + dz * cs)); P.push_back(p); lo = glm::min(lo, p); hi = glm::max(hi, p); }
  const float k = std::min(w / std::max(1.f, hi.x - lo.x), h / std::max(1.f, hi.y - lo.y)), ox = x + (w - (hi.x - lo.x) * k) / 2, oy = y + (h - (hi.y - lo.y) * k) / 2;
  auto at = [&](const vec2& p) { return vec2(ox + (p.x - lo.x) * k, oy + (p.y - lo.y) * k); };
  for (int pass = 0; pass < 2; pass++) {
    g.strokeStyle(pass ? "#d3161e" : dark ? "#0a1730" : "#ffffff"); g.lineWidth(pass ? 7.f : 15.f);
    g.beginPath(); for (size_t i = 0; i < P.size(); i++) { const vec2 q = at(P[i]); if (i) g.lineTo(q.x, q.y); else g.moveTo(q.x, q.y); } g.stroke();
  }
  auto dot = [&](const vec2& q, const char* col, const std::string& t, bool left) {
    g.fillStyle("#ffffff"); g.beginPath(); g.arc(q.x, q.y, 12, 0, 6.2832f); g.fill();
    g.fillStyle(col); g.beginPath(); g.arc(q.x, q.y, 8.5f, 0, 6.2832f); g.fill();
    if (t.empty()) return;
    g.fillStyle(dark ? "#ffffff" : "#12233f"); g.textAlign(left ? "right" : "left"); g.textBaseline("middle"); g.font("700 26px Barlow"); g.fillText(t, q.x + (left ? -20 : 20), q.y);
  };
  for (const CoursePt& cp : c.checkpoints) { const size_t i = std::min(P.size() - 1, size_t(cp.s / L.ds / 4)); const vec2 q = at(P[i]); dot(q, "#1450b8", cp.name, q.x > x + w * 0.62f); }
  dot(at(P.front()), "#1f9d4d", "START", at(P.front()).x > x + w * 0.7f); dot(at(P.back()), "#d3161e", "FINISH", at(P.back()).x > x + w * 0.7f);
}
} // namespace

void RaceCourses::put(const std::shared_ptr<Model>& m, const dvec3& at, double yaw, float far, float shadow) {
  if (!m) return;
  Piece p; p.m = m; p.at = at; p.rot = glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)); p.far = far; p.shadow = shadow;
  p.rad = glm::length(glm::max(glm::abs(m->bmin), glm::abs(m->bmax)));
  pieces_.push_back(p);
}
void RaceCourses::box(const dvec3& o, double yaw, double x0, double x1, double z0, double z1, double top, bool soft) {
  const dvec3 c = in(o, yaw, (x0 + x1) / 2, 0, (z0 + z1) / 2);
  Collider k; k.x = c.x; k.z = c.z; k.hw = (x1 - x0) / 2; k.hd = (z1 - z0) / 2; k.rot = -yaw; k.top = o.y + top; k.soft = soft;
  cols_.push_back(k);
}

// ---------------------------------------------------------------- along the course
void RaceCourses::lines(Site& s) {
  const Course& c = *s.c; const CourseLine& L = c.line;
  const size_t n = size_t(L.n);
  for (auto& d : s.dye) d.assign(n, float(FAR_AWAY));
  s.ice.assign(n, float(FAR_AWAY));
  struct K { double s, lo, hi, ice; };
  std::vector<K> k{{c.start.s + 6, -7.6, 7.6, 0}};
  const bool slalom = c.kind == "SL";
  for (const CourseGate& g : c.gates) {
    const double ox = g.x + g.nx * g.side * g.width, oz = g.z + g.nz * g.side * g.width;
    Gate q;
    q.s = g.s; q.blue = g.blue; q.single = slalom; q.fwd = fwd(L.heading(g.s));
    q.lat[0] = L.project(g.x, g.z, g.s, 30).lat; q.lat[1] = L.project(ox, oz, g.s, 30).lat;
    const dvec2 e = glm::normalize(dvec2(g.x - ox, g.z - oz));   // (each pair of poles stands outside the opening)
    q.p[0] = dvec3(g.x, 0, g.z); q.p[1] = dvec3(ox, 0, oz);
    q.yaw[0] = std::atan2(-e.y, e.x); q.yaw[1] = std::atan2(e.y, -e.x);
    for (dvec3& p : q.p) p.y = world_->meshHeight(p.x, p.z);
    s.gates.push_back(q);
    const double lo = std::min(q.lat[0], q.lat[1]), hi = std::max(q.lat[0], q.lat[1]), out = q.lat[1] > q.lat[0] ? 1 : -1;
    k.push_back({g.s, lo - 1.15, hi + 1.15, q.lat[0] + out * (slalom ? 0.55 : 1.15)});
  }
  k.push_back({c.finish.s - 4, -6.5, 6.5, 0});
  size_t j = 0;
  for (size_t i = 0; i < n; i++) {
    const double q = double(i) * L.ds;
    if (q < k.front().s || q > k.back().s) continue;
    while (j + 2 < k.size() && q > k[j + 1].s) j++;
    const K &a = k[j], &b = k[j + 1];
    const double t = smoothstep(a.s, b.s, q), w = L.width(q) - 0.7;
    s.ice[i] = float(clamp(lerp(a.ice, b.ice, t), -w, w));
    if (!slalom) { s.dye[0][i] = float(std::max(-w, lerp(a.lo, b.lo, t))); s.dye[1][i] = float(std::min(w, lerp(a.hi, b.hi, t))); }
    else {   // (a slalom has no lines: the snow at each turning pole is marked)
      const K& m = q - a.s < b.s - q ? a : b;
      if (std::fabs(q - m.s) < 3.1 && m.s > k.front().s && m.s < k.back().s) s.dye[0][i] = float(m.ice - (m.ice > (m.lo + m.hi) / 2 ? -0.42 : 0.42) * (1 - std::fabs(q - m.s) / 6));
    }
  }
  s.bmin = dvec2(1e18); s.bmax = dvec2(-1e18);
  for (size_t i = 0; i < n; i++) { s.bmin = glm::min(s.bmin, dvec2(L.X[i], L.Z[i])); s.bmax = glm::max(s.bmax, dvec2(L.X[i], L.Z[i])); }
  for (const dvec3& p : s.way) { s.bmin = glm::min(s.bmin, dvec2(p.x, p.z)); s.bmax = glm::max(s.bmax, dvec2(p.x, p.z)); }
}

// nets only where somebody could fly off: outside of the fast bends, along drops; the trees and the snow banks do the rest
void RaceCourses::nets(Site& s) {
  const Course& c = *s.c; const CourseLine& L = c.line;
  const int n = L.n;
  const double tight = c.kind == "DH" || c.kind == "SG" ? 1.0 / 190 : c.kind == "SX" ? 1.0 / 120 : 1.0 / 75;
  for (auto& v : s.net) v.assign(size_t(n), 0);
  if (!s.hall) return;   // (on a public run: its own edges, world/piste_edges)
  auto turn = [&](int i) { const double a = L.heading(std::max(0.0, (i - 5) * L.ds)), b = L.heading(std::min(L.length(), (i + 5) * L.ds)); double d = b - a; while (d > PI) d -= 2 * PI; while (d < -PI) d += 2 * PI; return d / (10 * L.ds); };
  const int F = int(c.finish.s / L.ds);
  for (int i = 8; i < std::min(n, F - 30); i++) {
    const double k = turn(i);
    if (std::fabs(k) > tight) { const int side = k > 0 ? 1 : 0; for (int j = std::max(0, i - 7); j < std::min(n, i + 12); j++) s.net[side][size_t(j)] = std::max<uint8_t>(s.net[side][size_t(j)], 1); }
  }
  for (int side = 0; side < 2; side++) {
    const double sg = side ? 1 : -1;
    for (int i = 6; i < std::min(n, F - 20); i += 4) {
      const double q = i * L.ds, w = L.width(q);
      const dvec3 a = L.point(q, sg * (w + 0.5)), b = L.point(q, sg * (w + 9)), e = L.point(q, sg * (w + 20));
      const double ya = world_->meshHeight(a.x, a.z), drop = ya - world_->meshHeight(b.x, b.z), far = ya - world_->meshHeight(e.x, e.z);
      const uint8_t need = drop > 4.6 || far > 11 ? 2 : drop > 2.6 ? 1 : 0;
      if (need) for (int j = std::max(0, i - 4); j < std::min(n, i + 6); j++) s.net[side][size_t(j)] = std::max(s.net[side][size_t(j)], need);
    }
    auto& v = s.net[side];
    // (tunnels, bridges and the lake's crossing have walls and railings of their own)
    for (int i = 0; i < n; i++) { const char g = c.guard(side, i * L.ds); if (g == 'g' || g == 'h') v[size_t(i)] = 0; }
    // no short scraps: gaps under 14 m closed, pieces under 18 m left out, one height to a piece
    auto spans = [&](auto&& f) { for (int i = 0; i < n;) { int j = i; while (j < n && (v[size_t(j)] != 0) == (v[size_t(i)] != 0)) j++; f(i, j, v[size_t(i)] != 0); i = j; } };
    spans([&](int a, int b, bool on) { if (!on && a > 0 && b < n && b - a < 7) { bool wall = false; for (int i = a; i < b; i++) { const char g = c.guard(side, i * L.ds); wall = wall || g == 'g' || g == 'h'; } if (!wall) for (int i = a; i < b; i++) v[size_t(i)] = 1; } });
    spans([&](int a, int b, bool on) { if (on && b - a < 9) for (int i = a; i < b; i++) v[size_t(i)] = 0; });
    spans([&](int a, int b, bool on) { if (!on) return; int hi = 0; for (int i = a; i < b; i++) hi += v[size_t(i)] == 2; const uint8_t k = hi * 3 > b - a ? 2 : 1; for (int i = a; i < b; i++) v[size_t(i)] = k; });
    // what they are to somebody who skis into them
    for (int i = 0; i + 4 < n; i += 4) {
      if (!v[size_t(i)] || !v[size_t(i + 4)]) continue;
      const dvec3 a = L.point(i * L.ds, sg * (L.width(i * L.ds) + 0.6)), b = L.point((i + 4) * L.ds, sg * (L.width((i + 4) * L.ds) + 0.6));
      Collider k; k.x = (a.x + b.x) / 2; k.z = (a.z + b.z) / 2; k.hw = std::hypot(b.x - a.x, b.z - a.z) / 2; k.hd = 0.14; k.rot = std::atan2(b.z - a.z, b.x - a.x);
      k.top = std::max(a.y, b.y) + (v[size_t(i)] == 2 ? HIGH_H : NET_H) + 0.5; k.soft = true;
      cols_.push_back(k);
    }
  }
}

bool RaceCourses::fenced(const Course& c, int side, double q) const {
  const char g = c.guard(side, q);
  if (g == 'g' || g == 'h') return true;
  const Site* s = site(c);
  if (!s || s->net[side].empty()) return false;
  if (s->hall && q > c.finish.s - 60) return true;   // (the boards of the finish)
  const size_t i = size_t(std::clamp(q / c.line.ds + 0.5, 0.0, double(s->net[side].size() - 1)));
  return s->net[side][i] != 0;
}

std::vector<dvec2> RaceCourses::grid(size_t n) {
  std::vector<dvec2> o;
  for (int row = 0; o.size() < n; row++) {
    // (one lane behind the other, each between two wands' posts: nobody starts into a post)
    for (double l : {1.0, -1.0, 3.0, -3.0, 5.0, -5.0, 7.0, -7.0}) o.push_back({row * 2.7, l});
  }
  o.resize(n);
  return o;
}

void RaceCourses::brush(const Course& c, size_t g, double lat, double v) {
  Site* s = site(c);
  if (!s || g >= s->gates.size()) return;
  Gate& q = s->gates[g];
  for (int k = 0; k < 2; k++) {
    const double out = std::fabs(q.lat[k]) > 1e-6 ? (lat - q.lat[k]) * (q.lat[k] > q.lat[1 - k] ? 1 : -1) : 1e9;   // (beyond the pole, away from the opening)
    if (out > -0.55 && out < (q.single ? 0.55 : 1.2)) q.rate[k] = std::max(q.rate[k], float(std::min(16.0, 3 + v * 0.45)));
  }
}
void RaceCourses::wands(const Course& c, bool open) { if (Site* s = site(c)) s->openTo = open ? 1 : 0; }

void RaceCourses::buildChunk(Site& s, Chunk& ch) {
  ch.built = true;
  gfx::Device& dev = *dev_;
  const Course& c = *s.c; const CourseLine& L = c.line;
  const vec3 o = vec3(0); (void)o;
  auto local = [&](const dvec3& p) { return vec3(p - ch.at); };
  auto ground = [&](double q, double lat) { dvec3 p = L.point(q, lat); p.y = world_->meshHeight(p.x, p.z); return p; };
  Geo mesh, high, hard, print;
  Canvas2D sheet(1024, 512, nullptr);
  uint32_t rnd = uint32_t(ch.s0 * 7) + uint32_t(L.n);
  for (int side = 0; side < 2; side++) {
    const double sg = side ? 1 : -1;
    const auto& v = s.net[side];
    auto code = [&](double q) { return v[size_t(std::clamp(q / L.ds + 0.5, 0.0, double(v.size() - 1)))]; };
    // ---- the low nets: slim poles every 2 m, each leaning its own way, the mesh hanging between them, its cords
    for (double q = ch.s0; q < ch.s1 - 0.1; q += 2) {
      const uint8_t k = code(q);
      if (k != 1) continue;
      const bool next = code(q + 2) == 1;
      const vec3 p = local(ground(q, sg * (L.width(q) + 0.6)));
      const float lx = 0.05f * std::sin(float(q) * 1.35f + float(side)), lz = 0.05f * std::cos(float(q) * 0.95f);
      hard.append(tube(p + vec3(0, -0.35f, 0), p + vec3(lx, NET_H + 0.14f, lz), 0.017f, 0.014f, hexColor("#dfe3e6"), 7));
      if (!next) continue;
      const vec3 e = local(ground(q + 2, sg * (L.width(q + 2) + 0.6)));
      const float len = glm::length(vec2(e.x - p.x, e.z - p.z)), u = float(q);
      const int C = 4;
      const vec3 perp = glm::normalize(vec3(-(e.z - p.z), 0, e.x - p.x));
      auto top = [&](float t) { return p + (e - p) * t + vec3(0, NET_H - 0.62f * t * (1 - t), 0); };
      auto low = [&](float t) { return p + (e - p) * t + vec3(0, 0.03f + 0.10f * t * (1 - t), 0) + perp * (0.16f * t * (1 - t)); };
      for (int a = 0; a < C; a++) {
        const float t0 = float(a) / C, t1 = float(a + 1) / C;
        quad(mesh, low(t0), low(t1), top(t1), top(t0), vec2((u + len * t0) * 2.2f, 0), vec2((u + len * t1) * 2.2f, NET_H * 2.2f));
        MeshKit E(1);
        E.bar(0, top(t0), top(t1), 0.022f, hexColor("#c9201a")); E.bar(0, low(t0), low(t1), 0.016f, hexColor("#c9201a"));
        hard.append(E.merge(0, false));
      }
    }
    // ---- the high nets: steel masts every 8 m with a stay behind them, two cables, a lettered skirt at the bottom
    for (double q = ch.s0; q < ch.s1 - 0.1; q += 8) {
      if (code(q) != 2) continue;
      const vec3 out(lateral(L.heading(q)) * sg), p = local(ground(q, sg * (L.width(q) + 1.0)));
      const vec3 steel = hexColor("#9aa2a8");
      const float g1 = local(ground(q, sg * (L.width(q) + 3.0))).y;
      hard.append(tube(p + vec3(0, -0.6f, 0), p + vec3(0, HIGH_H + 0.15f, 0) + out * 0.35f, 0.055f, 0.042f, steel, 10));
      hard.append(tube(p + vec3(0, HIGH_H - 0.4f, 0) + out * 0.32f, vec3(p.x + out.x * 2.0f, g1 - 0.2f, p.z + out.z * 2.0f), 0.022f, 0.022f, steel, 6));
      if (code(q + 8) != 2) continue;
      const int C = 5;
      vec3 b0 = p, prevTop, prevLow;
      const vec3 e = local(ground(q + 8, sg * (L.width(q + 8) + 1.0))), out1(lateral(L.heading(q + 8)) * sg);
      for (int a = 0; a <= C; a++) {
        const float t = float(a) / C;
        const vec3 g = a == 0 ? p : a == C ? e : local(ground(q + 8 * double(t), sg * (L.width(q + 8 * double(t)) + 1.0)));
        const vec3 off = glm::mix(out, out1, t), low = g + vec3(0, 0.05f, 0) + off * (0.25f * t * (1 - t)), top = glm::mix(p + out * 0.35f, e + out1 * 0.35f, t) + vec3(0, HIGH_H - 0.9f * t * (1 - t), 0);
        if (a) {
          const float u0 = float(q) + 8 * float(a - 1) / C, u1 = float(q) + 8 * t;
          quad(high, prevLow, low, top, prevTop, vec2(u0 * 1.6f, 0), vec2(u1 * 1.6f, HIGH_H * 1.6f));
          MeshKit E(1); E.bar(0, prevTop, top, 0.026f, hexColor("#3c4650")); E.bar(0, prevLow, low, 0.02f, hexColor("#3c4650")); E.bar(0, glm::mix(prevLow, prevTop, 0.5f), glm::mix(low, top, 0.5f), 0.014f, hexColor("#3c4650"));
          hard.append(E.merge(0, false));
        }
        prevTop = top; prevLow = low;
      }
      // (the skirt, towards the run)
      const vec3 a = p - out * 0.03f, b = e - out1 * 0.03f;
      const vec4 cell = sponsorCell(int(hash(rnd, uint32_t(q)) * 7.99f)); const vec2 u0(cell.x / 1024, 1 - cell.w / 512), u1(cell.z / 1024, 1 - cell.y / 512);
      for (int h = 0; h < 2; h++) {
        const vec3 m0 = glm::mix(a, b, 0.04f + 0.48f * float(h)), m1 = glm::mix(a, b, 0.48f + 0.48f * float(h)), l0 = m0 + vec3(0, 0.08f, 0), l1 = m1 + vec3(0, 0.08f, 0), up(0, 0.86f, 0);
        const bool flip = glm::dot(glm::cross(l1 - l0, up), vec3(-out)) < 0;
        if (flip) quad(print, l1, l0, l0 + up, l1 + up, u0, u1); else quad(print, l0, l1, l1 + up, l0 + up, u0, u1);
        if (flip) quad(hard, l0 + out * 0.01f, l1 + out * 0.01f, l1 + up + out * 0.01f, l0 + up + out * 0.01f, vec2(0), vec2(1), hexColor("#d9dde0"));
        else quad(hard, l1 + out * 0.01f, l0 + out * 0.01f, l0 + up + out * 0.01f, l1 + up + out * 0.01f, vec2(0), vec2(1), hexColor("#d9dde0"));
      }
    }
    // ---- the finish: a fence of boards, drawn in to the gantry and out again to the edge
    if (s.hall && ch.s1 > c.finish.s - 60) {
      const double end = L.length() - 12, step = 3.2;
      auto lat = [&](double q) { return c.line.width(q) + (q > c.finish.s ? 0.0 : 0.0) + 0.45; };
      for (double q = std::max(ch.s0, c.finish.s - 60); q < std::min(ch.s1, end); q += step) {
        if (side == (s.stands > 0 ? 1 : 0) && q + step > c.finish.s + STAND_AT[0] - 6.4 && q < c.finish.s + STAND_AT[1] + 6.4) continue;   // (the stands' own front)
        const vec3 a = local(ground(q, sg * lat(q))), b = local(ground(q + step, sg * lat(q + step)));
        const vec3 up(0, 0.82f, 0), lo(0, 0.10f, 0), out(lateral(L.heading(q)) * sg);
        const vec4 cell = sponsorCell(int(hash(uint32_t(q), uint32_t(side) + 3) * 7.99f)); const vec2 u0(cell.x / 1024, 1 - cell.w / 512), u1(cell.z / 1024, 1 - cell.y / 512);
        const vec3 l0 = a + lo + (b - a) * 0.012f, l1 = b + lo - (b - a) * 0.012f;
        const bool flip = glm::dot(glm::cross(l1 - l0, up), -out) < 0;
        if (flip) { quad(print, l1, l0, l0 + up, l1 + up, u0, u1); quad(hard, l0 + out * 0.03f, l1 + out * 0.03f, l1 + up + out * 0.03f, l0 + up + out * 0.03f, vec2(0), vec2(1), hexColor("#cfd4d8")); }
        else { quad(print, l0, l1, l1 + up, l0 + up, u0, u1); quad(hard, l1 + out * 0.03f, l0 + out * 0.03f, l0 + up + out * 0.03f, l1 + up + out * 0.03f, vec2(0), vec2(1), hexColor("#cfd4d8")); }
        hard.append(tube(a + vec3(0, -0.4f, 0) + out * 0.05f, a + vec3(0, 1.02f, 0) + out * 0.05f, 0.026f, 0.026f, hexColor("#8f979d"), 8));
        MeshKit E(1); E.bar(0, l0 + up + out * 0.015f, l1 + up + out * 0.015f, 0.035f, hexColor("#eef1f3")); hard.append(E.merge(0, false));
      }
    }
  }
  // ---- across the end of the run-out, a way out left open on the side without stands
  if (s.hall && ch.s0 <= L.length() - 12 && ch.s1 > L.length() - 12) {
    const double q = L.length() - 12, w = L.width(q) + 0.45, from = s.stands > 0 ? -w + 5.5 : -w, to = s.stands > 0 ? w : w - 5.5;
    for (double a = from; a < to - 1; a += 3.2) {
      const vec3 p = local(ground(q, a)), e = local(ground(q, std::min(to, a + 3.2))), back(fwd(L.heading(q)));
      const vec3 up(0, 0.82f, 0), lo(0, 0.10f, 0), l0 = p + lo, l1 = e + lo;
      const vec4 cell = sponsorCell(int(hash(uint32_t(a * 10 + 900), 9) * 7.99f)); const vec2 u0(cell.x / 1024, 1 - cell.w / 512), u1(cell.z / 1024, 1 - cell.y / 512);
      const bool flip = glm::dot(glm::cross(l1 - l0, up), -back) < 0;
      if (flip) quad(print, l1, l0, l0 + up, l1 + up, u0, u1); else quad(print, l0, l1, l1 + up, l0 + up, u0, u1);
      if (flip) quad(hard, l0 + back * 0.03f, l1 + back * 0.03f, l1 + up + back * 0.03f, l0 + up + back * 0.03f, vec2(0), vec2(1), hexColor("#cfd4d8")); else quad(hard, l1 + back * 0.03f, l0 + back * 0.03f, l0 + up + back * 0.03f, l1 + up + back * 0.03f, vec2(0), vec2(1), hexColor("#cfd4d8"));
      hard.append(tube(p + vec3(0, -0.4f, 0) + back * 0.05f, p + vec3(0, 1.02f, 0) + back * 0.05f, 0.026f, 0.026f, hexColor("#8f979d"), 8));
    }
  }
  // ---- the finish line itself, in red dye
  if (ch.s0 <= c.finish.s && ch.s1 > c.finish.s) {
    const double w = std::min(11.8, L.width(c.finish.s) - 0.6);
    for (double a = -w; a < w - 0.1; a += 1) {
      const dvec3 f = fwd(L.heading(c.finish.s)) * 0.22;
      auto at = [&](double l, double sgn) { dvec3 p = L.point(c.finish.s, l) + f * sgn; p.y = world_->meshHeight(p.x, p.z) + 0.022; return local(p); };
      quad(hard, at(a + 1, -1), at(a, -1), at(a, 1), at(a + 1, 1), vec2(0), vec2(1), hexColor("#c5161d"));
    }
  }
  Piece pc; pc.at = ch.at; pc.rad = float(ch.rad); pc.far = 1000; pc.shadow = 90;
  std::vector<std::pair<Geo, Material>> parts;
  if (!hard.empty()) parts.push_back({std::move(hard), plain("net_poles", 0.55f, 0)});
  if (!print.empty()) parts.push_back({std::move(print), printed("boards", sponsors_, 0.55f)});
  for (int k = 0; k < 2; k++) {
    Geo& g = k ? high : mesh;
    if (g.empty()) continue;
    Material m = printed("net", k ? highMesh_ : mesh_, 0.8f); m.doubleSided = true; m.alpha = Material::Alpha::Blend;
    parts.push_back({std::move(g), m});
  }
  if (!parts.empty()) { pc.m = buildModel(dev, parts, "race_nets"); ch.parts.push_back(pc); }

  // ---- the air cushions in front of the trees, where the course bends hardest
  for (int i = int(ch.s0 / L.ds); i < int(ch.s1 / L.ds); i++) {
    if (i < 20 || i + 20 >= L.n || i * L.ds > c.finish.s - 90 || c.kind == "SL") continue;
    for (int side = 0; side < 2; side++) {
      const auto& v = s.net[side];
      if (v[size_t(i)] != 1 || (i > 0 && v[size_t(i - 1)] == 1)) continue;   // (at the head of a net: its first posts are what one hits)
      int run = 0; while (i + run < L.n && v[size_t(i + run)] == 1) run++;
      const double sg = side ? 1 : -1;
      for (int k = 0; k < std::min(4, run / 6); k++) {
        const double q = (i + run / 2) * L.ds + (k - 1.5) * 3.15, lat = sg * (L.width(q) + 1.75);
        const dvec3 p = ground(q, lat), in2 = lateral(L.heading(q)) * -sg;
        Piece b; b.m = cushion_[(k + i) % 3]; b.at = p; b.rot = glm::rotate(mat4(1), float(std::atan2(in2.x, in2.z)), vec3(0, 1, 0)); b.rad = 2.2f; b.far = 700; b.shadow = 80;
        ch.parts.push_back(b);
      }
    }
  }
}

// ---------------------------------------------------------------- the start, the office, the finish
void RaceCourses::startArea(Site& s, AssetManager& assets, const FontSet& fonts) {
  const Course& c = *s.c;
  const dvec3 o = s.start; const double yaw = s.startYaw + PI;   // (modelled looking up the run: -z goes down it)
  put(part(assets, "rc_hall", 4096), o, yaw, 2600, 200);
  put(part(assets, "rc_yard"), o, yaw, 1300);
  put(part(assets, "rc_gates"), o, yaw, 500, 60);
  // walls, the timekeepers' cabin, the posts between the wands, what stands in the yard
  for (const vec4& b : {vec4(-9.35f, -8.45f, -1.7f, 10.7f), vec4(8.35f, 9.2f, -1.7f, 10.7f), vec4(8.35f, 11.7f, -1.7f, 1.2f), vec4(-9.35f, -2.45f, 9.4f, 10.7f), vec4(2.35f, 9.2f, 9.4f, 10.7f)}) box(o, yaw, b.x, b.y, b.z, b.w, 5.4);
  for (int k = -4; k <= 4; k++) box(o, yaw, k * 2 - 0.07, k * 2 + 0.07, -0.26, 0.30, 1.0);
  for (const vec4& b : {vec4(-12.6f, -5.95f, 13.6f, 21.6f), vec4(4.9f, 12.4f, 17.6f, 21.3f), vec4(4.8f, 9.2f, 12.7f, 13.5f), vec4(-10.4f, -9.1f, 6.3f, 8.7f), vec4(10.8f, 12.0f, 6.7f, 7.8f), vec4(6.9f, 8.1f, 14.7f, 17.2f)}) box(o, yaw, b.x, b.y, b.z, b.w, 1.9);
  for (float z : {4.f, 9.f, 14.f}) { const dvec3 p = in(o, yaw, 11.05, 0, z); Collider k; k.x = p.x; k.z = p.z; k.r = 0.12; cols_.push_back(k); }

  Canvas2D g(2048, 800, &fonts);
  g.fillStyle("#0c2a5e"); g.fillRect(0, 0, 2048, 432);
  g.textAlign("center"); g.textBaseline("alphabetic");
  for (int row = 0; row < 2; row++) {
    const float y = float(row) * 216;
    g.fillStyle("#d3161e"); g.fillRect(0, y + 200, 2048, 16);
    if (!row) {
      g.fillStyle("#ffffff"); fit(g, "START", 1024, y + 172, 196, 700);
      fit(g, upper(c.name), 372, y + 128, 76, 640); fit(g, DISCIPLINE(c.kind), 1676, y + 128, 76, 640);
    } else { g.fillStyle("#ffffff"); fit(g, upper(c.name), 1024, y + 118, 104, 1500); g.fillStyle("#a9c4ee"); fit(g, km(c.length) + " \xC2\xB7 " + std::to_string(c.drop) + " m DROP \xC2\xB7 " + std::to_string(c.gates.size()) + " GATES", 1024, y + 180, 54, 1500); }
  }
  for (int k = 0; k < 3; k++) {   // the tall flags
    const float x = float(k) * 172;
    const Sponsor& q = SPONSORS[(k * 3 + 7) % 8];
    g.fillStyle(q.back); g.fillRect(x, 440, 168, 354);
    g.save(); g.translate(x + 84, 617); g.rotate(-1.5708f); g.fillStyle(q.ink); fit(g, q.name, 0, 30, 92, 320); g.restore();
  }
  for (int k = 0; k < 2; k++) {   // the timekeepers' screens: the starting order, the wind
    const float x = 540 + float(k) * 372;
    g.fillStyle("#07142c"); g.fillRect(x, 440, 364, 206);
    g.textAlign("left"); g.fillStyle("#7fb2ff"); g.font("700 24px Barlow"); g.fillText(k ? "COURSE" : "START LIST", x + 14, 470);
    for (int r = 0; r < 5; r++) {
      g.fillStyle(r % 2 ? "#0d2145" : "#112a56"); g.fillRect(x + 10, 482 + float(r) * 32, 344, 29);
      g.fillStyle("#ffffff"); g.font("700 21px Barlow");
      static const char* N[5] = {"M. KOFLER", "S. BRUNNER", "L. HOFER", "A. STEINER", "J. EGGER"};
      if (!k) { g.fillText(std::to_string(r + 1), x + 18, 504 + float(r) * 32); g.fillText(N[(r + int(hash(uint32_t(c.line.n)) * 5)) % 5], x + 54, 504 + float(r) * 32); }
      else { const std::string t[5] = {"LENGTH  " + km(c.length), "DROP  " + std::to_string(c.drop) + " m", "GATES  " + std::to_string(c.gates.size()), "SNOW  HARD", "WIND  6 km/h"}; g.fillText(t[r], x + 18, 504 + float(r) * 32); }
    }
  }
  {   // the clock over the way in: ten past ten, like every clock on a wall that waits for its race
    const float x = 1410, y = 620;
    g.fillStyle("#101418"); g.beginPath(); g.arc(x, y, 150, 0, 6.2832f); g.fill();
    g.fillStyle("#f6f7f8"); g.beginPath(); g.arc(x, y, 138, 0, 6.2832f); g.fill();
    g.strokeStyle("#14171b");
    for (int k = 0; k < 60; k++) { const float a = float(k) * 0.10472f, r0 = k % 5 ? 124.f : 108.f; g.lineWidth(k % 5 ? 4.f : 11.f); g.beginPath(); g.moveTo(x + std::sin(a) * r0, y - std::cos(a) * r0); g.lineTo(x + std::sin(a) * 132, y - std::cos(a) * 132); g.stroke(); }
    auto hand = [&](float a, float len, float w, const char* col) { g.strokeStyle(col); g.lineWidth(w); g.beginPath(); g.moveTo(x - std::sin(a) * 22, y + std::cos(a) * 22); g.lineTo(x + std::sin(a) * len, y - std::cos(a) * len); g.stroke(); };
    hand(5.33f, 70, 15, "#14171b"); hand(1.05f, 104, 10, "#14171b"); hand(2.6f, 112, 4, "#d3161e");
  }
  for (int k = 0; k < 2; k++) drawSponsor(g, k ? 3 : 0, 1600, 440 + float(k) * 116, 440, 110);
  Geo q;
  sign(q, g, vec3(0, 4.845f, -1.575f), vec3(0, 0, -1), 9.0f, 0.95f, vec4(0, 0, 2048, 216));
  sign(q, g, vec3(0, 4.845f, -1.219f), vec3(0, 0, 1), 9.0f, 0.95f, vec4(0, 216, 2048, 432));
  for (int k = 0; k < 2; k++) sign(q, g, vec3(k ? 6.4f : -6.4f, 4.55f, -1.575f), vec3(0, 0, -1), 3.2f, 0.8f, vec4(1600, 440 + float(k) * 116, 2040, 550 + float(k) * 116));
  sign(q, g, vec3(0, 3.886f, 9.228f), vec3(0, 0, -1), 0.9f, 0.9f, vec4(1260, 470, 1560, 770));
  for (int k = 0; k < 3; k++) for (float n : {1.f, -1.f}) sign(q, g, vec3(11.824f, 5.137f, 4.f + 5.f * float(k) + n * 0.012f), vec3(0, 0, n), 1.48f, 3.12f, vec4(float(k) * 172, 440, float(k) * 172 + 168, 794));
  Geo lit;
  for (int k = 0; k < 2; k++) sign(lit, g, vec3(k ? 10.837f : 9.963f, 1.168f, -0.574f), vec3(0, 0, 1), 0.72f, 0.405f, vec4(540 + float(k) * 372, 440, 904 + float(k) * 372, 646));
  const gfx::Texture t = upload(*dev_, g);
  Material b = printed("start_signs", t, 0.6f), l = printed("start_screens", t, 0.3f);
  b.emissiveTex = t; b.emissive = vec3(0.30f); b.emissiveNight = vec2(0.6f, 1.0f); l.emissiveTex = t; l.emissive = vec3(1.1f); l.emissiveNight = vec2(0.8f, 0.4f);
  put(buildModel(*dev_, {{std::move(q), b}, {std::move(lit), l}}, "start_signs"), o, yaw, 1400, 0);
  for (float z : {2.2f, 6.8f}) lamps_.push_back({in(o, yaw, 0, 4.1, z), vec3(1.0f, 0.84f, 0.62f) * 46.f, 17});
  lamps_.push_back({in(o, yaw, 0, 5.4, -4), vec3(1.0f, 0.93f, 0.82f) * 90.f, 26});
}

void RaceCourses::officeArea(Site& s, AssetManager& assets, const FontSet& fonts, const PlayData& data) {
  const Course& c = *s.c;
  const Office& f = offices_[size_t(s.office)];
  put(part(assets, "rc_office"), f.at, f.yaw, 900);
  put(part(assets, "rc_board", 1024), f.at, f.yaw, 700);
  for (const vec4& b : {vec4(-2.5f, 2.4f, -3.3f, 0.12f), vec4(-4.65f, -2.5f, -1.75f, -0.85f), vec4(-4.65f, -2.75f, -0.28f, 0.62f), vec4(2.0f, 2.8f, 0.12f, 0.8f), vec4(-4.1f, -3.0f, 1.2f, 2.45f), vec4(2.5f, 6.5f, -1.05f, -0.42f)}) box(f.at, f.yaw, b.x, b.y, b.z, b.w, 3.4);
  {
    Canvas2D g(1024, 1024, &fonts);
    g.fillStyle("#0c2a5e"); g.fillRect(0, 0, 1024, 141); g.fillStyle("#d3161e"); g.fillRect(0, 129, 1024, 12);
    g.textAlign("center"); g.textBaseline("alphabetic"); g.fillStyle("#ffffff"); fit(g, "RACE OFFICE", 512, 101, 100, 900);
    g.fillStyle("#07142c"); g.fillRect(0, 150, 640, 400);
    g.fillStyle("#7fb2ff"); g.textAlign("left"); g.font("700 40px Barlow"); g.fillText("WORLD RACING", 28, 206);
    g.fillStyle("#ffffff"); fit(g, upper(c.name), 28, 286, 66, 584); fit(g, DISCIPLINE(c.kind), 28, 350, 48, 584); fit(g, km(c.length) + "  \xC2\xB7  " + std::to_string(c.drop) + " m DROP", 28, 412, 48, 584);
    g.fillStyle("#1f9d4d"); g.fillRect(28, 448, 300, 70); g.fillStyle("#ffffff"); g.textAlign("center"); g.font("700 46px Barlow"); g.fillText("ENTRY OPEN", 178, 499);
    g.fillStyle("#0d1b36"); g.fillRect(650, 150, 374, 264); g.fillStyle("#ffffff"); g.font("700 64px Barlow"); g.fillText("BIB 7", 837, 260); g.font("700 40px Barlow"); g.fillStyle("#9dd2ff"); g.fillText("CHECKED IN", 837, 330);
    g.fillStyle("#f8f6ef"); g.fillRect(650, 424, 374, 494); g.fillStyle("#1b2430"); g.textAlign("left"); g.font("700 40px Barlow"); g.fillText("START LIST", 674, 478);
    static const char* N[8] = {"M. KOFLER", "S. BRUNNER", "L. HOFER", "A. STEINER", "J. EGGER", "T. WINKLER", "P. MOSER", "F. LECHNER"};
    for (int r = 0; r < 8; r++) { g.font("500 34px Barlow"); g.fillText(std::to_string(r + 1) + "   " + N[(r + int(hash(uint32_t(c.line.n)) * 8)) % 8], 674, 534 + float(r) * 47); }
    Geo q, lit;
    sign(q, g, vec3(0, 2.675f, 1.144f), vec3(0, 0, 1), 4.0f, 0.55f, vec4(0, 0, 1024, 141));
    sign(q, g, vec3(1.944f, 1.566f, -1.387f), vec3(-1, 0, 0), 0.504f, 0.665f, vec4(650, 424, 1024, 918));
    sign(lit, g, vec3(-0.83f, 1.2406f, -0.146f), glm::normalize(vec3(0, 0.1643f, 0.9864f)), 0.402f, 0.251f, vec4(0, 150, 640, 550));
    sign(lit, g, vec3(0.318f, 1.269f, -0.1975f), glm::normalize(vec3(0, 0.3523f, 0.9359f)), 0.203f, 0.143f, vec4(650, 150, 1024, 414));
    const gfx::Texture t = upload(*dev_, g);
    Material b = printed("office_signs", t, 0.6f), l = printed("office_screens", t, 0.25f);
    b.emissiveTex = t; b.emissive = vec3(0.25f); b.emissiveNight = vec2(0.6f, 1.0f); l.emissiveTex = t; l.emissive = vec3(1.1f); l.emissiveNight = vec2(0.8f, 0.4f);
    put(buildModel(*dev_, {{std::move(q), b}, {std::move(lit), l}}, "office_signs"), f.at, f.yaw, 400, 0);
  }
  {   // the big board: the course on its mountain, its profile, what there is to win, the races that start by shuttle
    Canvas2D g(1536, 973, &fonts);
    g.fillGradient(false, 0, 0, 0, 0, 973, 0, {{0.f, vec4(0.10f, 0.25f, 0.48f, 1)}, {0.55f, vec4(0.33f, 0.52f, 0.74f, 1)}, {1.f, vec4(0.80f, 0.88f, 0.95f, 1)}});
    g.fillRect(0, 0, 1536, 973);
    // (ridges behind it)
    for (int k = 0; k < 3; k++) {
      g.fillStyle(k == 0 ? "#6f93bd" : k == 1 ? "#a9c0da" : "#e9f0f7"); g.beginPath(); g.moveTo(0, 973);
      for (int i = 0; i <= 48; i++) { const float x = float(i) * 32, y = 250 + float(k) * 150 + 150 * (hash(uint32_t(i / 3 + k * 57), uint32_t(c.line.n)) - 0.5f) * float(3 - k) * 0.6f + 34 * (hash(uint32_t(i + k * 91), 5) - 0.5f); g.lineTo(x, y); }
      g.lineTo(1536, 973); g.closePath(); g.fill();
    }
    g.fillStyle("rgba(24,58,44,0.55)");
    for (int i = 0; i < 420; i++) { const float x = hash(uint32_t(i), 11) * 1536, y = 470 + hash(uint32_t(i), 12) * 480, h = 10 + (y - 440) * 0.045f; g.beginPath(); g.moveTo(x, y - h); g.lineTo(x + h * 0.36f, y); g.lineTo(x - h * 0.36f, y); g.closePath(); g.fill(); }
    drawCourse(g, c, 90, 190, 800, 720, false);
    g.fillStyle("#0c2a5e"); g.fillRect(0, 0, 1536, 128); g.fillStyle("#d3161e"); g.fillRect(0, 118, 1536, 12);
    g.fillStyle("#ffffff"); g.textAlign("left"); g.textBaseline("alphabetic"); fit(g, upper(c.name), 40, 88, 82, 1000);
    g.textAlign("right"); fit(g, DISCIPLINE(c.kind), 1496, 84, 60, 420);
    const float X = 960, W = 540;
    g.fillStyle("rgba(255,255,255,0.93)"); g.roundRect(X, 164, W, 330, 10); g.beginPath(); g.roundRect(X, 164, W, 330, 10); g.fill();
    const std::pair<std::string, std::string> rows[5] = {{"Length", km(c.length)}, {"Drop", std::to_string(c.drop) + " m"}, {"Gates", std::to_string(c.gates.size())}, {"Rating", c.diff}, {"1st prize", "$" + std::to_string(c.reward)}};
    for (int r = 0; r < 5; r++) { const float y = 218 + float(r) * 58; g.textAlign("left"); g.fillStyle("#4a5b74"); g.font("500 38px Barlow"); g.fillText(rows[r].first, X + 26, y); g.textAlign("right"); g.fillStyle("#0c2a5e"); fit(g, rows[r].second, X + W - 26, y, 44, 300); if (r < 4) { g.fillStyle("#d5dde8"); g.fillRect(X + 24, y + 16, W - 48, 2); } }
    // (the profile)
    g.fillStyle("rgba(255,255,255,0.93)"); g.beginPath(); g.roundRect(X, 512, W, 250, 10); g.fill();
    {
      const CourseLine& L = c.line; const int n = std::min(L.n, int(c.finish.s / L.ds) + 1); const float x0 = X + 26, w = W - 52, y0 = 560, h = 176;
      const float hi = L.Y[0], lo = L.Y[size_t(n - 1)];
      g.fillStyle("#9db8d8"); g.beginPath(); g.moveTo(x0, y0 + h); for (int i = 0; i < n; i += 8) g.lineTo(x0 + w * float(i) / float(n - 1), y0 + h * (hi - L.Y[size_t(i)]) / std::max(1.f, hi - lo) * 0.92f); g.lineTo(x0 + w, y0 + h); g.closePath(); g.fill();
      g.strokeStyle("#d3161e"); g.lineWidth(6); g.beginPath(); for (int i = 0; i < n; i += 8) { const float x = x0 + w * float(i) / float(n - 1), y = y0 + h * (hi - L.Y[size_t(i)]) / std::max(1.f, hi - lo) * 0.92f; if (i) g.lineTo(x, y); else g.moveTo(x, y); } g.stroke();
      g.fillStyle("#0c2a5e"); g.textAlign("left"); g.font("700 28px Barlow"); g.fillText("PROFILE", x0, 548);
    }
    g.fillStyle("#0c2a5e"); g.beginPath(); g.roundRect(X, 780, W, 160, 10); g.fill();
    g.fillStyle("#ffffff"); g.textAlign("left");
    std::string far;
    for (const std::string& id : f.far) for (const Course& q : data.courses) if (q.id == id) far += (far.empty() ? "" : ", ") + q.name;
    if (far.empty()) { g.font("700 40px Barlow"); g.fillText("SIGN UP HERE", X + 26, 840); g.font("500 34px Barlow"); g.fillText("START: FOLLOW THE POSTS", X + 26, 900); g.fillText("\xC2\xB7 " + std::to_string(int(s.way.size()) * 2) + " m", X + 26 + g.measureText("START: FOLLOW THE POSTS "), 900); }
    else { g.font("700 36px Barlow"); g.fillText("SIGN UP HERE ALSO FOR", X + 26, 836); fit(g, upper(far), X + 26, 884, 40, W - 52); g.font("500 30px Barlow"); g.fillStyle("#a9c4ee"); g.fillText("helicopter shuttle to the start", X + 26, 922); }
    const gfx::Texture t = upload(*dev_, g);
    Geo q; sign(q, g, vec3(4.6f, 1.85f, -0.428f), vec3(0, 0, 1), 3.0f, 1.9f, vec4(0, 0, 1536, 973));
    Material b = printed("course_board", t, 0.55f); b.emissiveTex = t; b.emissive = vec3(0.10f); b.emissiveNight = vec2(0.4f, 1.6f);
    put(buildModel(*dev_, {{std::move(q), b}}, "course_board"), f.at, f.yaw, 500, 0);
  }
  lamps_.push_back({in(f.at, f.yaw, 0, 2.9, 1.7), vec3(1.0f, 0.84f, 0.62f) * 34.f, 13});
  lamps_.push_back({in(f.at, f.yaw, 4.6, 3.4, 0.9), vec3(1.0f, 0.88f, 0.70f) * 22.f, 9});
  // ---- the way up: the flagged gate at its beginning, a post every 14 m on its right, its arrow along it, a lamp on top
  if (s.way.size() < 8) return;
  auto dirAt = [&](size_t i) { const size_t a = i > 1 ? i - 2 : 0, b = std::min(s.way.size() - 1, i + 2); return glm::normalize(dvec3(s.way[b].x - s.way[a].x, 0, s.way[b].z - s.way[a].z)); };
  auto onGround = [&](dvec3 p) { p.y = world_->meshHeight(p.x, p.z); return p; };
  Canvas2D g(512, 256, &fonts);
  g.fillStyle("#0c2a5e"); g.fillRect(0, 0, 512, 86); g.fillStyle("#d3161e"); g.fillRect(0, 78, 512, 8); g.fillStyle("#ffffff"); g.textAlign("center"); g.textBaseline("alphabetic"); fit(g, "TO THE START", 256, 62, 62, 480);
  g.fillStyle("#ffffff"); g.fillRect(0, 96, 512, 150); g.fillStyle("#d3161e"); fit(g, "START", 200, 206, 108, 300);
  g.beginPath(); g.moveTo(376, 126); g.lineTo(476, 171); g.lineTo(376, 216); g.lineTo(398, 171); g.closePath(); g.fill();
  const gfx::Texture t = upload(*dev_, g);
  Material b = printed("way_signs", t, 0.6f); b.emissiveTex = t; b.emissive = vec3(0.12f); b.emissiveNight = vec2(0.5f, 1.4f);
  {
    const size_t i = std::min<size_t>(4, s.way.size() - 1);
    const dvec3 d = dirAt(i), p = onGround(s.way[i]);
    const double yaw = std::atan2(-d.x, -d.z);   // (its front to whoever comes from the station)
    put(part(assets, "rc_gate", 1024), p, yaw, 900);
    Geo q; for (float n : {1.f, -1.f}) sign(q, g, vec3(0, 2.817f, n * 0.047f), vec3(0, 0, n), 3.6f, 0.6f, vec4(0, 0, 512, 86));
    put(buildModel(*dev_, {{std::move(q), b}}, "way_gate_sign"), p, yaw, 500, 0);
    for (double x : {-2.25, 2.25}) box(p, yaw, x - 0.3, x + 0.3, -0.35, 0.35, 3.6);
    lamps_.push_back({p + dvec3(0, 2.6, 0), vec3(1.0f, 0.84f, 0.62f) * 16.f, 9});
  }
  const auto post = part(assets, "rc_post", 1024);
  Geo q; sign(q, g, vec3(0.115f, 1.372f, 0.181f), vec3(0, 0, 1), 0.408f, 0.171f, vec4(0, 96, 512, 246));
  const auto arrow = buildModel(*dev_, {{std::move(q), b}}, "way_post_sign");
  for (size_t i = 11; i + 6 < s.way.size(); i += 7) {
    const dvec3 d = dirAt(i), right(-d.z, 0, d.x), p = onGround(s.way[i] + right * 2.15);   // (the arrow's side turned to the way and a little back to whoever comes)
    const dvec3 face = glm::normalize(-right * 0.80 - d * 0.60);
    const double yaw = std::atan2(face.x, face.z);
    put(post, p, yaw, 420, 60); put(arrow, p, yaw, 160, 0);
    Collider k; k.x = p.x; k.z = p.z; k.r = 0.09; k.top = p.y + 2.4; cols_.push_back(k);
    lamps_.push_back({p + dvec3(0, 2.25, 0), vec3(1.0f, 0.82f, 0.58f) * 9.f, 8});
  }
}

void RaceCourses::finishArea(Site& s, AssetManager& assets, const FontSet& fonts) {
  const Course& c = *s.c;
  const double h = s.finishYaw;
  const dvec3 f = fwd(h), l = lateral(h), o = s.finish;
  auto level = [&](double lat, double b) { dvec3 p = o + l * lat + f * b; p.y = world_->meshHeight(p.x, p.z); return p; };
  // ---- the gantry
  const double gy = h + PI;
  put(part(assets, "rc_gantry"), o, gy, 2600, 200);
  for (double x : {-12.75, 12.75}) box(o, gy, x - 0.95, x + 0.95, -0.7, 0.7, 6.9);
  Canvas2D g(2048, 1024, &fonts);
  g.fillStyle("#d3161e"); g.fillRect(0, 0, 1366, 123); g.fillStyle("#ffffff"); g.textAlign("center"); g.textBaseline("alphabetic"); fit(g, "FINISH", 683, 107, 122, 500); fit(g, upper(c.name), 214, 82, 52, 380); fit(g, "SKI LEGACY", 1152, 82, 52, 380);
  for (int e = 0; e < 2; e++) for (int a = 0; a < 6; a++) for (int b = 0; b < 6; b++) { g.fillStyle((a + b) % 2 ? "#101318" : "#f4f5f6"); g.fillRect(float((e ? 846 : 398) + a * 20.5), float(b) * 20.5f, 20.5f, 20.5f); }
  for (int k = 0; k < 2; k++) drawSponsor(g, k ? 1 : 3, 1376 + float(k) * 330, 0, 322, 95);
  // (the stands' front, the podium's wall and its steps)
  g.fillStyle("#0c2a5e"); g.fillRect(0, 136, 1160, 80); for (int k = 0; k < 4; k++) drawSponsor(g, (k * 3 + 1) % 8, float(k) * 290, 136, 286, 80);
  g.fillStyle("#0c2a5e"); g.fillRect(0, 232, 960, 448); g.fillStyle("#d3161e"); g.fillRect(0, 668, 960, 12); g.fillStyle("#ffffff"); fit(g, "SKI LEGACY", 480, 340, 104, 860); fit(g, upper(c.name), 480, 418, 60, 860);
  for (int k = 0; k < 8; k++) drawSponsor(g, k, 24 + float(k % 4) * 230, 456 + float(k / 4) * 98, 222, 84);
  for (int k = 0; k < 3; k++) { g.fillStyle(k == 0 ? "#d9a514" : k == 1 ? "#aab4bd" : "#b06a34"); g.fillRect(980 + float(k) * 200, 232, 190, 108); g.fillStyle("#ffffff"); g.font("700 96px Barlow"); g.fillText(std::to_string(k + 1), 1075 + float(k) * 200, 320); }
  // (the big screen: the course and its facts)
  g.fillStyle("#071633"); g.fillRect(1024, 352, 1024, 576);
  drawCourse(g, c, 1050, 440, 470, 460, true);
  g.fillStyle("#d3161e"); g.fillRect(1024, 352, 1024, 66); g.fillStyle("#ffffff"); g.textAlign("left"); g.textBaseline("alphabetic"); fit(g, upper(c.name), 1050, 402, 50, 620); g.textAlign("right"); fit(g, DISCIPLINE(c.kind), 2024, 400, 40, 300);
  for (int r = 0; r < 5; r++) {
    const float y = 446 + float(r) * 90; g.fillStyle(r % 2 ? "#0d2349" : "#123063"); g.fillRect(1560, y, 464, 80); g.fillStyle("#7fb2ff"); g.textAlign("left"); g.font("500 30px Barlow");
    const std::pair<std::string, std::string> t[5] = {{"LENGTH", km(c.length)}, {"DROP", std::to_string(c.drop) + " m"}, {"GATES", std::to_string(c.gates.size())}, {"GOLD", fmtRaceTime(c.gold)}, {"1st PRIZE", "$" + std::to_string(c.reward)}};
    g.fillText(t[r].first, 1580, y + 52); g.textAlign("right"); g.fillStyle("#ffffff"); fit(g, t[r].second, 2006, y + 57, 50, 270);
  }
  const gfx::Texture t = upload(*dev_, g);
  Material b = printed("finish_signs", t, 0.6f), lit = printed("finish_screen", t, 0.35f);
  b.emissiveTex = t; b.emissive = vec3(0.22f); b.emissiveNight = vec2(0.6f, 1.1f); lit.emissiveTex = t; lit.emissive = vec3(1.5f); lit.emissiveNight = vec2(0.8f, 0.2f);
  {
    Geo q;
    for (float n : {1.f, -1.f}) {
      sign(q, g, vec3(0, 6.075f, n * 0.377f), vec3(0, 0, n), 15.0f, 1.35f, vec4(0, 0, 1366, 123));
      for (int k = 0; k < 2; k++) sign(q, g, vec3(k ? 9.93f : -9.93f, 6.075f, n * 0.377f), vec3(0, 0, n), 4.6f, 1.35f, vec4(1376 + float(k) * 330, 0, 1698 + float(k) * 330, 95));
    }
    put(buildModel(*dev_, {{std::move(q), b}}, "finish_sign"), o, gy, 1800, 0);
  }
  // ---- the stands, full of people
  const dvec3 toRun = l * double(-s.stands);
  const double sy = std::atan2(toRun.x, toRun.z);
  const auto stand = part(assets, "rc_stand");
  uint32_t seed = uint32_t(c.line.n) * 131;
  const int LOOKS = int(crowd_[0].size()) / STEPS;
  auto fan = [&](const dvec3& p, double yaw, double lively) {
    if (!LOOKS) return;
    Fan q; q.at = p; q.yaw = float(yaw + (hash(seed, 1) - 0.5) * 0.5); q.phase = hash(seed, 2) * 10; q.rate = 0.75f + 0.7f * hash(seed, 3); q.size = 0.93f + 0.12f * hash(seed, 4);
    const int kit = int(hash(seed, 5) * float(LOOKS / ACTS)); const float a = hash(seed, 6);
    q.look = kit * ACTS + (a > lively ? 3 : a < lively * 0.42 ? 0 : a < lively * 0.75 ? 1 : 2);
    seed++; s.fans.push_back(q);
  };
  Geo apron; sign(apron, g, vec3(0, 0.45f, -0.028f), vec3(0, 0, 1), 11.6f, 0.8f, vec4(0, 136, 1160, 216));
  const auto front = buildModel(*dev_, {{std::move(apron), b}}, "stand_front");
  for (double at : STAND_AT) {
    dvec3 p = level(s.stands * STAND_FRONT, at); p.y = world_->meshHeight(p.x + l.x * s.stands * 1.5, p.z + l.z * s.stands * 1.5);
    put(stand, p, sy, 2200, 180); put(front, p, sy, 700, 0);
    box(p, sy, -6.1, 6.1, -7.4, 0, 3.4);
    for (int k = 0; k < 7; k++) for (int i = 0; i < 23; i++) {
      const double x = -5.72 + i * 0.52;
      if (std::fabs(x) < 0.62 || hash(seed, 8) > 0.80f) { seed += 7; continue; }
      fan(in(p, sy, x + (hash(seed, 9) - 0.5) * 0.1, 0.55 + 0.42 * k, -(0.6 + 0.85 * k) - 0.24), sy, 0.72);
    }
  }
  // ---- across from them: the big screen, the camera tower, the leader's corner, the podium
  const double S = -s.stands;
  auto facing = [&](double up) { const dvec3 d = glm::normalize(l * -S - f * up); return std::atan2(d.x, d.z); };   // (to the run, turned up it)
  {
    const dvec3 p = level(S * 21.0, 32); const double y = facing(0.35);
    put(part(assets, "rc_screen"), p, y, 2200, 160);
    Geo q; sign(q, g, vec3(0, 5.25f, 0.014f), vec3(0, 0, 1), 8.0f, 4.5f, vec4(1024, 352, 2048, 928));
    put(buildModel(*dev_, {{std::move(q), lit}}, "finish_screen"), p, y, 2200, 0);
    box(p, y, -4.1, -1.7, -1.4, 0.4, 7); box(p, y, 0.9, 3.4, -1.4, 0.4, 7);
  }
  { const dvec3 p = level(S * 20.0, -9); const double y = facing(0.9); put(part(assets, "rc_tower"), p, y, 1600, 140); for (double q : {-1.0, 1.0}) addScreen("tower:" + c.id, p, y, dvec3(1.05, 5.328, -1.620 + q * 0.032), dvec3(0, 0, q), 0.480f, 0.283f, 25, 0.004); box(p, y, -1.7, 1.7, -3.2, 0.2, 5); }
  { const dvec3 p = level(S * 20.2, 14); const double y = facing(0.4); put(part(assets, "rc_leader", 1024), p, y, 700); box(p, y, -1.65, 1.8, -1.55, -0.75, 2.6); box(p, y, 1.8, 2.9, -1.0, -0.35, 1.2); }
  {
    const dvec3 p = level(S * 20.6, 48); const double y = facing(0.0);
    put(part(assets, "rc_podium", 1024), p, y, 900);
    Geo q; sign(q, g, vec3(0, 1.58f, -1.488f), vec3(0, 0, 1), 6.0f, 2.8f, vec4(0, 232, 960, 680));
    sign(q, g, vec3(0, 0.337f, 0.065f), vec3(0, 0, 1), 0.58f, 0.33f, vec4(980, 232, 1170, 340)); sign(q, g, vec3(-1.2f, 0.212f, 0.065f), vec3(0, 0, 1), 0.58f, 0.33f, vec4(1180, 232, 1370, 340)); sign(q, g, vec3(1.2f, 0.137f, 0.065f), vec3(0, 0, 1), 0.58f, 0.217f, vec4(1380, 250, 1570, 321));
    put(buildModel(*dev_, {{std::move(q), b}}, "podium_signs"), p, y, 500, 0);
    box(p, y, -3.3, 3.3, -2.4, -1.6, 3); box(p, y, -1.9, 1.9, -1.25, 0.1, 0.8);
  }
  // ---- people along the fences: dense by the line, fewer up the run and down the run-out; a row across its end
  const CourseLine& L = c.line;
  for (int side : {-1, 1}) for (int row = 0; row < 2; row++) for (double b = -56; b < std::min(100.0, L.length() - c.finish.s - 16); b += 0.72) {
    const uint32_t k = seed; seed += 5;
    const double dense = (row ? 0.34 : 0.62) * (1 - smoothstep(16.0, 90.0, std::fabs(b - 4)) * 0.85);
    if (hash(k, 21) > dense) continue;
    if (side == s.stands && b > STAND_AT[0] - 7.4 && b < STAND_AT[1] + 7.4) continue;
    if (side != s.stands && ((b > 26 && b < 38) || (b > 43 && b < 54) || (b > -13 && b < -4.5) || (b > 10 && b < 19))) continue;
    const double q = c.finish.s + b, lat = side * (L.width(q) + 1.25 + row * 0.8 + 0.3 * hash(k, 22));
    dvec3 p = L.point(q, lat); p.y = world_->meshHeight(p.x, p.z);
    const dvec3 d = glm::normalize(lateral(L.heading(q)) * double(-side) - fwd(L.heading(q)) * 0.35);
    fan(p, std::atan2(d.x, d.z), 0.62);
  }
  {
    const double q = L.length() - 12, w = L.width(q);
    for (double a = -w; a < w; a += 0.7) {
      const uint32_t k = seed; seed += 5;
      if (hash(k, 31) > 0.5f || (s.stands > 0 ? a < -w + 6 : a > w - 6)) continue;
      dvec3 p = L.point(q + 1.1 + hash(k, 32) * 0.9, a); p.y = world_->meshHeight(p.x, p.z);
      fan(p, L.heading(q) + PI, 0.55);
    }
  }
  for (double at : {-6.0, 16.0, 34.0}) lamps_.push_back({o + f * at + l * (s.stands * 6.0) + dvec3(0, 8.5, 0), vec3(1.0f, 0.94f, 0.84f) * 420.f, 46});
}

// a ski bus's race: an inflatable arch over the start and one over the finish
void RaceCourses::arches(Site& s, const FontSet& fonts) {
  const Course& c = *s.c;
  Canvas2D g(1024, 256, &fonts);
  for (int k = 0; k < 2; k++) { g.fillStyle("#ffffff"); g.fillRect(0, float(k) * 128, 1024, 124); g.fillStyle(k ? "#d3161e" : "#1450b8"); g.textAlign("center"); g.textBaseline("alphabetic"); fit(g, k ? "FINISH" : "START", 512, float(k) * 128 + 104, 116, 520); for (int e = 0; e < 2; e++) { g.fillRect(e ? 760.f : 60.f, float(k) * 128 + 54, 204, 16); } }
  const gfx::Texture t = upload(*dev_, g);
  for (int k = 0; k < 2; k++) {
    const double q = k ? c.finish.s : c.start.s - 1.0, h = c.line.heading(q), W = std::min(c.line.width(q) + 0.7, 7.5);
    dvec3 p = c.line.point(q); p.y = world_->meshHeight(p.x, p.z);
    const float R = float(W), H = 4.6f; const vec3 col = hexColor(k ? "#d3161e" : "#1450b8");
    Geo a = torusArcGeo(1.0f, 0.001f, 18, 44, 3.14159f);
    // (the tube along a flattened half ring, fat enough for its height)
    a = Geo();
    const int N = 44, M = 18;
    for (int i = 0; i <= N; i++) {
      const float x = 3.14159f * float(i) / N, cs = std::cos(x), sn = std::sin(x), e = 0.62f;
      auto P = [&](float th) { const float cc = std::cos(th), ss = std::sin(th); return vec3(R * (cc < 0 ? -1.f : 1.f) * std::pow(std::fabs(cc), e), H * std::pow(std::max(0.f, ss), e), 0); };
      const vec3 at = P(x), d = glm::normalize(P(std::min(3.14159f, x + 0.02f)) - P(std::max(0.f, x - 0.02f))), up = glm::normalize(vec3(-d.y, d.x, 0)); (void)cs; (void)sn;
      for (int j = 0; j <= M; j++) { const float b = 6.28319f * float(j) / M; const vec3 n = up * std::cos(b) + vec3(0, 0, 1) * std::sin(b); a.pos.push_back(at + n * 0.55f + vec3(0, 0.05f, 0)); a.nor.push_back(n); a.col.push_back(i % 11 == 0 ? vec3(0.9f) : col); a.uv.push_back(vec2(0)); }
    }
    for (int i = 0; i < N; i++) for (int j = 0; j < M; j++) { const uint32_t o = uint32_t(i * (M + 1) + j), u = o + uint32_t(M) + 1; a.idx.insert(a.idx.end(), {o, u, o + 1, o + 1, u, u + 1}); }
    Geo b; for (float n : {1.f, -1.f}) sign(b, g, vec3(0, H + 0.06f, n * 0.60f), vec3(0, 0, n), 6.4f, 0.78f, vec4(0, float(k) * 128, 1024, float(k) * 128 + 124));
    MeshKit K(1); for (float n : {1.f, -1.f}) for (float x : {-3.2f, 3.2f}) K.bar(0, vec3(x, H - 0.34f, n * 0.52f), vec3(x, H + 0.46f, n * 0.59f), 0.03f, vec3(0.9f)); a.append(K.merge(0, false));
    put(buildModel(*dev_, {{std::move(a), plain("arch", 0.45f, 0)}, {std::move(b), printed("arch_print", t, 0.6f)}}, "race_arch"), p, h + PI, 1500);
    for (double x : {-W, W}) box(p, h + PI, x - 0.55, x + 0.55, -0.55, 0.55, 3);
  }
}

void RaceCourses::build(gfx::Device& dev, AssetManager& assets, World& world, const PlayData& data, const FontSet& fonts, const std::vector<std::shared_ptr<FanKit>>& kits) {
  dev_ = &dev; world_ = &world;
  looks(fonts);
  bakeCrowd(kits);
  size_t nets1 = 0, nets2 = 0, all = 0, people = 0;
  for (Site& s : sites_) {
    for (const std::vector<Course>* v : {&data.courses, &data.busRaces}) for (const Course& c : *v) if (c.id == s.id) s.c = &c;
    if (!s.c) continue;
    lines(s); nets(s);
    for (int k = 0; k < 2; k++) for (uint8_t q : s.net[k]) { nets1 += q == 1; nets2 += q == 2; all++; }
    if (s.hall) { startArea(s, assets, fonts); finishArea(s, assets, fonts); if (s.office >= 0) officeArea(s, assets, fonts, data); }
    else arches(s, fonts);
    people += s.fans.size();
    for (double q = 0; q < s.c->line.length() - 1; q += 120) { Chunk c; c.s0 = q; c.s1 = std::min(q + 120, s.c->line.length()); c.at = s.c->line.point((c.s0 + c.s1) / 2); c.rad = 92; s.chunks.push_back(std::move(c)); }
  }
  SL_INFO("races: %zu courses, %zu offices, nets along %.0f%% of their sides (%.0f%% high ones), %zu spectators, %zu solid parts", sites_.size(), offices_.size(), 100.0 * double(nets1 + nets2) / double(std::max<size_t>(1, all)), 100.0 * double(nets2) / double(std::max<size_t>(1, all)), people, cols_.size());
}

// ---------------------------------------------------------------- the blue lines and the ice (Renderer::raceMap)
void RaceCourses::paint(const dvec3& cam) {
  constexpr int N = 1024;
  constexpr double NEAR_T = 0.2, FAR_T = 0.8, DYE_RAMP = 0.6;   // (DYE_RAMP: as in shaders_terrain.h)
  const dvec2 at(std::floor(cam.x / 12.8 + 0.5) * 12.8, std::floor(cam.z / 12.8 + 0.5) * 12.8);
  if (glm::length(at - mapAt_) < 24) return;
  mapAt_ = at;
  std::vector<const Site*> near;
  for (const Site& s : sites_) if (s.c && set(s) && at.x > s.bmin.x - 430 && at.x < s.bmax.x + 430 && at.y > s.bmin.y - 430 && at.y < s.bmax.y + 430) near.push_back(&s);
  if (near.empty()) { mapOn_ = false; return; }
  px_.assign(size_t(N) * N * 4, 0);
  bool any = false;
  auto stroke = [&](const dvec2& a, const dvec2& b, double full, double edge, int ch, double val) {
    for (int m = 0; m < 2; m++) {
      const double T = m ? FAR_T : NEAR_T, o = N / 2.0;
      const bool ramp = ch == 0 && m == 0;   // (the blue line close by: how far from its middle, not how blue; the shader cuts a clean edge out of it)
      const double ax = (a.x - at.x) / T + o, ay = (a.y - at.y) / T + o, bx = (b.x - at.x) / T + o, by = (b.y - at.y) / T + o, r0 = full / T, r1 = ramp ? DYE_RAMP / T : ch == 0 ? 1.6 : std::max(edge / T, r0 + 0.75);
      const int x0 = std::max(0, int(std::floor(std::min(ax, bx) - r1))), x1 = std::min(N - 1, int(std::ceil(std::max(ax, bx) + r1))), y0 = std::max(0, int(std::floor(std::min(ay, by) - r1))), y1 = std::min(N - 1, int(std::ceil(std::max(ay, by) + r1)));
      if (x0 > x1 || y0 > y1) continue;
      any = true;
      const double ex = bx - ax, ey = by - ay, l2 = std::max(1e-9, ex * ex + ey * ey), thin = std::min(1.0, (full + edge) / T);   // (thinner than a texel: fainter)
      for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        const double px = x + 0.5 - ax, py = y + 0.5 - ay, t = clamp((px * ex + py * ey) / l2, 0, 1), d = std::hypot(px - ex * t, py - ey * t);
        if (d >= r1) continue;
        const int v = ramp ? int(255 * (1 - d / r1)) : ch == 0 ? int(97 * (1 - d / r1)) : int(255 * val * thin * (1 - smoothstep(r0, r1, d)));
        uint8_t& q = px_[(size_t(y) * N + size_t(x)) * 4 + size_t(ch + (m ? 2 : 0))];
        q = uint8_t(std::max(int(q), v));
      }
    }
  };
  for (const Site* s : near) {
    const CourseLine& L = s->c->line;
    auto P = [&](size_t i, float lat) { const dvec3 p = L.point(double(i) * L.ds, lat); return dvec2(p.x, p.z); };
    for (size_t i = 1; i < size_t(L.n); i++) {
      if (std::max(std::fabs(L.X[i] - at.x), std::fabs(L.Z[i] - at.y)) > 440) continue;
      for (const auto& d : s->dye) if (d[i] < 900 && d[i - 1] < 900) stroke(P(i - 1, d[i - 1]), P(i, d[i]), 0.11, 0.30, 0, 1.0);
      if (s->ice[i] < 900 && s->ice[i - 1] < 900) stroke(P(i - 1, s->ice[i - 1]), P(i, s->ice[i]), 0.5, 1.7, 1, 0.62 + 0.36 * hash(uint32_t(i / 3), 3));
    }
    // (two lines across before every jump)
    for (const Course::Feature& q : s->c->features) {
      if (q.type != "kicker" && q.type != "tabletop" && q.type != "roller" && q.type != "jump") continue;
      for (double d : {14.0, 11.5}) { const size_t i = size_t(std::clamp((q.s0 - d) / L.ds, 1.0, double(L.n - 1))); if (s->dye[0][i] < 900) stroke(P(i, s->dye[0][i]), P(i, s->dye[1][i]), 0.11, 0.30, 0, 1.0); }
    }
    for (size_t i = 1; i < s->way.size(); i++) stroke({s->way[i - 1].x, s->way[i - 1].z}, {s->way[i].x, s->way[i].z}, 0.9, 1.9, 1, 0.34);
  }
  mapOn_ = any;
  if (!any) return;
  gfx::TextureDesc d;
  d.width = N; d.height = N; d.format = gfx::TexFormat::RGBA8; d.wrap = gfx::Wrap::Clamp; d.mipmaps = false;
  if (map_) dev_->updateTexture(map_, N, N, px_.data()); else map_ = dev_->createTexture(d, px_.data());
}

void RaceCourses::update(double dt, const dvec3& cam) {
  now_ += dt;
  liveDt_ += dt;
  moversWas_.swap(movers_); movers_.clear();
  moodWas_ = mood_; mood_ = 0;
  const double h = std::min(dt, 0.05);
  for (Site& s : sites_) {
    if (s.open != s.openTo) s.open = s.openTo > s.open ? std::min(1.0, s.open + dt * 5.5) : std::max(0.0, s.open - dt * 1.2);
    for (Gate& g : s.gates) for (int k = 0; k < 2; k++) if (g.bend[k] != 0 || g.rate[k] != 0) {
      for (int i = 0; i < 4; i++) { g.rate[k] += float((-210.0 * g.bend[k] - 4.6 * g.rate[k]) * h / 4); g.bend[k] = std::clamp(g.bend[k] + g.rate[k] * float(h / 4), -1.0f, 1.35f); }
      if (std::fabs(g.bend[k]) < 0.002f && std::fabs(g.rate[k]) < 0.02f) g.bend[k] = g.rate[k] = 0;
    }
  }
  (void)cam;
}

void RaceCourses::submit(Renderer& r, const dvec3& cam, float night) {
  if (!dev_) return;
  paint(cam);
  r.raceMap = {map_, mapAt_, mapOn_ && map_};
  auto show = [&](const Piece& p) {
    const double d = glm::length(p.at - cam) - p.rad;
    if (d > p.far) return;
    const dvec3 e(p.rad);
    const bool vis = r.visible(p.at - e, p.at + e), cast = d < p.shadow && r.castsShadow(p.at - e, p.at + e);
    if (vis || cast) r.submitModel(*p.m, p.at, p.rot, nullptr, cast, d < 45 ? 0 : d < 170 ? 1 : 2, vis);
  };
  for (const Piece& p : pieces_) show(p);
  std::vector<MatrixInstanceBatch::Inst> inst[8];
  const dvec3 origin(std::floor(cam.x), std::floor(cam.y), std::floor(cam.z));
  for (auto& v : crowdInst_) for (auto& q : v) q.clear();
  int built = 0;
  bool crowd = false;
  // (the living spectators are the nearest course's: two finishes may lie within sight of each other)
  const Site* liveSite = nullptr;
  for (double best = 1e9; const Site& s : sites_) {
    if (!s.c || glm::length(s.finish - cam) > 620) continue;
    for (const Fan& f : s.fans) if (const double d = glm::length(f.at - cam); d < best) { best = d; liveSite = &s; }
  }
  for (Site& s : sites_) {
    if (!s.c || cam.x < s.bmin.x - 1400 || cam.x > s.bmax.x + 1400 || cam.z < s.bmin.y - 1400 || cam.z > s.bmax.y + 1400) continue;
    // ---- the nets and boards, built as you come near
    for (Chunk& c : s.chunks) {
      const double d = glm::length(c.at - cam) - c.rad;
      if (!c.built) { if (d > 950 || (d > 160 && built > 0)) continue; buildChunk(s, c); built++; }
      for (const Piece& p : c.parts) show(p);
    }
    // ---- the gates
    if (set(s)) for (const Gate& g : s.gates) for (int k = 0; k < 2; k++) {
      const double d = glm::length(g.p[k] - cam);
      if (d > 1300) continue;
      if (d > 45 && !r.visible(g.p[k] - dvec3(1.2, 0.4, 1.2), g.p[k] + dvec3(1.2, 2.2, 1.2))) continue;
      glm::dmat4 M = glm::translate(glm::dmat4(1), g.p[k]);
      if (g.bend[k] != 0) M = M * glm::rotate(glm::dmat4(1), double(g.bend[k]), glm::normalize(glm::cross(dvec3(0, 1, 0), g.fwd)));
      M = M * glm::rotate(glm::dmat4(1), g.yaw[k], dvec3(0, 1, 0));
      inst[size_t((g.single ? 4 : 0) + (d > 70 ? 2 : 0) + (g.blue ? 1 : 0))].push_back(MatrixInstanceBatch::pack(M, origin));
    }
    // ---- the wands of the start gates
    if (s.hall && glm::length(s.start - cam) < 90) for (int k = 0; k < 8; k++) {
      const double a = s.open * (1.45 + 0.12 * std::sin(k * 2.3)) + (s.open > 0.02 && s.open < 1 ? 0.10 * std::sin(now_ * 30 + k) : 0);
      const dvec3 p = in(s.start, s.startYaw + PI, -8.0 + 2 * k + 0.09, 0, -0.10);
      r.submitModel(*wand_, p, glm::rotate(mat4(1), float(s.startYaw + PI + a), vec3(0, 1, 0)), nullptr, true, 0, true);
    }
    // ---- the spectators
    if (glm::length(s.finish - cam) < 620) {
      crowd = true;
      if (&s == liveSite) submitLive(r, cam, s);
      for (const Fan& f : s.fans) {
        const double d = glm::length(f.at - cam);
        if (d < 64) { bool alive = false; for (const auto& L : live_) if (L->f == &f) { alive = true; break; } if (alive) continue; }
        if (d > 600 || (d > 40 && !r.visible(f.at - dvec3(0.7, 0, 0.7), f.at + dvec3(0.7, 2.3, 0.7)))) continue;
        const int act = f.look % ACTS;
        const double t = now_ * f.rate * (act == 0 ? 2.6 : act == 1 ? 1.5 : act == 2 ? 1.7 : 0.12) + f.phase, tri = std::fabs(t - 2 * std::floor(t / 2) - 1);   // (there and back)
        int ph = std::clamp(int(tri * (PHASES - 0.01)), 0, PHASES - 1);
        // (Jan 2 2027: the stands cheered with their arms up all day long; now only when somebody is coming, some sooner than others)
        double heat = moodWas_;
        for (const glm::dvec4& m : moversWas_) heat = std::max(heat, std::clamp(1.15 - glm::length(dvec3(m) - f.at) / 95, 0.0, 1.0) * std::min(1.0, 0.2 + m.w / 14));
        if (heat < 0.24 + 0.3 * (f.phase * 0.1)) ph = PHASES;
        const double hop = act == 1 && ph < PHASES ? 0.09 * std::max(0.0, std::sin(t * PI * 1.3)) : 0, sway = 0.035 * std::sin(now_ * 0.9 * f.rate + f.phase * 3);
        glm::dmat4 M = glm::translate(glm::dmat4(1), f.at + dvec3(0, hop, 0));
        M = M * glm::rotate(glm::dmat4(1), double(f.yaw) + sway, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), sway * 0.8, dvec3(0, 0, 1)) * glm::scale(glm::dmat4(1), dvec3(f.size));
        const size_t m = size_t(f.look * STEPS + ph);
        crowdInst_[d < 48 ? 0 : 1][m].push_back(MatrixInstanceBatch::pack(M, origin));
      }
    }
  }
  for (int b = 0; b < 8; b++) if (!inst[b].empty()) { batch_[b].upload(*dev_, inst[b]); r.submitInstances(batch_[b], origin, 0, !(b & 2)); }
  if (crowd) for (int d = 0; d < 2; d++) for (size_t m = 0; m < crowdInst_[d].size(); m++) if (!crowdInst_[d][m].empty()) { crowdBatch_[d][m]->upload(*dev_, crowdInst_[d][m]); r.submitInstances(*crowdBatch_[d][m], origin, 0, d == 0); }
  if (night < 0.2f) return;
  std::vector<std::pair<double, const Lamp*>> near;
  for (const Lamp& l : lamps_) { const double d = glm::length(l.at - cam); if (d < 260) near.push_back({d - l.range, &l}); }
  std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  if (near.size() > 8) near.resize(8);
  for (const auto& [d, l] : near) { PointLight p; p.pos = l->at; p.color = l->color * std::min(1.f, night * 1.3f) * float(1 - smoothstep(190.0, 250.0, d)); p.range = l->range; r.addLight(p); }
}

// The people at the side you can see well: up to 22 of the nearest (the seven in front in full detail), standing, looking
// after whoever comes past, cheering when somebody does. From one of the far moments to a living one and back at 50 m.
void RaceCourses::submitLive(Renderer& r, const dvec3& cam, const Site& s) {
  constexpr size_t MOST = 22; constexpr double IN = 46, OUT = 54;
  const double dt = std::min(liveDt_, 0.25);
  liveDt_ = 0;
  auto seen = [&](const Fan& f) { return r.visible(f.at - dvec3(0.8, 0, 0.8), f.at + dvec3(0.8, 2.4, 0.8)); };
  for (auto& L : live_) {
    if (L->f && (L->f < s.fans.data() || L->f >= s.fans.data() + s.fans.size())) L->f = nullptr;   // (another course's)
    if (L->f) { L->d = glm::length(L->f->at - cam); if (L->d > OUT) L->f = nullptr; }
  }
  size_t on = 0;
  for (auto& L : live_) on += L->f != nullptr;
  std::vector<std::pair<double, const Fan*>> want;
  for (const Fan& f : s.fans) {
    const double d = glm::length(f.at - cam);
    if (d > IN || f.look >= int(kits_.size()) * ACTS || !seen(f)) continue;
    bool has = false;
    for (const auto& L : live_) if (L->f == &f) { has = true; break; }
    if (!has) want.push_back({d, &f});
  }
  std::sort(want.begin(), want.end());
  for (const auto& [d, f] : want) {
    Live* slot = nullptr;
    for (auto& L : live_) if (!L->f) { slot = L.get(); break; }
    if (!slot && live_.size() < MOST) { live_.push_back(std::make_unique<Live>()); slot = live_.back().get(); }
    if (!slot) {   // (all taken: whoever is out of sight, or a good deal further off, gives way)
      for (auto& L : live_) if (!seen(*L->f) && (!slot || L->d > slot->d)) slot = L.get();
      if (!slot) { for (auto& L : live_) if (!slot || L->d > slot->d) slot = L.get(); if (slot->d < d + 9) break; }
    }
    const FanKit& K = *kits_[size_t(f->look / ACTS)];
    slot->f = f; slot->d = d;
    slot->w.begin(uint32_t(f - s.fans.data()) * 7919u + 17u, K.name);
    for (int l = 0; l < 3; l++) {
      slot->m[l] = K.lod[l] ? std::make_shared<Model>(*K.lod[l]) : nullptr;
      if (slot->m[l]) for (auto& m : slot->m[l]->materials) m.fanCol = vec4(dyeOf_[size_t(f->look)], 1);
    }
  }
  for (auto& L : live_) {
    if (!L->f) continue;
    const Fan& f = *L->f;
    if (!seen(f) && !(L->d < 30 && r.castsShadow(f.at - dvec3(0.8, 0, 0.8), f.at + dvec3(0.8, 2.4, 0.8)))) continue;
    const FanKit& K = *kits_[size_t(f.look / ACTS)];
    // (who is there to see: the nearest that moves, sooner the faster; standing at the finish everybody cheers a little)
    double heat = std::max(0.05, moodWas_), ty = 0, tp = 0, best = 0;
    const dvec3 eye = f.at + dvec3(0, 1.55, 0);
    for (const glm::dvec4& m : moversWas_) {
      const dvec3 to = dvec3(m) + dvec3(0, 0.9, 0) - eye;
      const double d = glm::length(to), a = std::clamp(1.15 - d / 95, 0.0, 1.0) * std::min(1.0, 0.35 + m.w / 16);
      if (a <= best) continue;
      best = a; heat = std::max(heat, a);
      double y = std::atan2(to.x, to.z) - double(f.yaw); y = std::atan2(std::sin(y), std::cos(y));
      ty = y; tp = std::atan2(-to.y, std::hypot(to.x, to.z));
    }
    float pal[fans::NB * 12] = {};
    L->w.pose(K, dt, heat, best > 0.04 && std::fabs(ty) < 1.9, ty, tp, pal);
    L->pose.joints.resize(fans::NB);
    for (int b = 0; b < fans::NB; b++) L->pose.joints[size_t(b)] = fans::skinMatrix(pal + b * 12);
    size_t nearer = 0;
    for (const auto& o : live_) nearer += o->f && o->d < L->d;
    const int lod = L->d < 15 && nearer < 7 ? 0 : L->d < 40 ? 1 : 2;
    const auto& m = L->m[lod] ? L->m[lod] : L->m[1];
    if (!m) continue;
    const mat4 M = glm::rotate(mat4(1), f.yaw, vec3(0, 1, 0)) * glm::scale(mat4(1), vec3(f.size));
    r.submitModel(*m, f.at + dvec3(0, L->w.hop, 0), M, &L->pose, L->d < 30);
  }
}

void RaceCourses::addPeople(People& people, const dvec3& cam) const {
  auto add = [&](int kind, const dvec3& p, double yaw, PAnim a, double phase) { if (kind < 0) return; Person q; q.kind = kind; q.pos = p; q.pos.y = world_->meshHeight(p.x, p.z); q.yaw = yaw; q.anim = a; q.phase = now_ * 0.8 + phase; people.add(q); };
  for (const Site& s : sites_) {
    if (!s.c || !s.hall) continue;
    if (glm::length(s.start - cam) < 130) {   // the starters by the wands, racers and trainers in the yard
      const double y = s.startYaw + PI;
      add(people.kind("skier_orange"), in(s.start, y, -8.35, 0, -2.6), y - 1.2, PAnim::Idle, 0);
      add(people.kind("skier_orange"), in(s.start, y, 9.4, 0, -2.9), y + 1.3, PAnim::Idle, 3);
      if (!people.fanKinds.empty()) for (int k = 0; k < 4; k++) add(people.fanKinds[size_t(k * 3 + 1) % people.fanKinds.size()], in(s.start, y, k < 2 ? -4.8 - k * 0.9 : 4.2 + (k - 2) * 0.9, 0, k < 2 ? 14.2 + k * 0.8 : 15.5 + (k - 2) * 1.1), y + (k % 2 ? 2.2 : -0.9), PAnim::Idle, k * 1.7);
    }
    if (s.office >= 0) {
      const Office& o = offices_[size_t(s.office)];
      if (glm::length(o.at - cam) < 110) add(people.kind("skier_red"), in(o.at, o.yaw, -0.1, 0, -1.15), o.yaw, PAnim::Idle, 1);
    }
  }
}

} // namespace sl
