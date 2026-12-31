// The ski bus's inside (Dec 29 2026, the user: "make the bus interior a lot better"): modelled by Astra to the bus's own
// shell, public/models/bus/*.glb: walls, ceiling and racks; the seats; the driver's place with the partition and the
// steps; rails, straps and stop buttons. They stand in the bus's own frame (front towards +z, metres), the body around
// them has none of its old inside left (tools/bus/strip_inside.mjs). The sign over the windscreen shows the next stop.
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "game/buses.h"
#include "game/people.h"
#include "game/ui_widgets.h"
#include "game/vehicles.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {

namespace {
// a screen: a its lower left corner as you read it, r along its lower edge, u up its left one; its part of the picture
// (v from below)
void pane(Geo& g, const vec3& a, const vec3& r, const vec3& u, vec4 uv = {0, 0, 1, 1}) {
  const uint32_t k = uint32_t(g.pos.size());
  const vec3 n = glm::normalize(glm::cross(r, u));
  for (const vec3& p : {a, a + r, a + r + u, a + u}) { g.pos.push_back(p); g.nor.push_back(n); }
  for (const vec2& q : {vec2(uv.x, uv.y), vec2(uv.z, uv.y), vec2(uv.z, uv.w), vec2(uv.x, uv.w)}) g.uv.push_back(q);
  for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) g.idx.push_back(k + i);
}
constexpr int SW = 1024, SH = 512;   // the screens' picture: the sign (upper half), the driver's and the ticket machine's
constexpr float V_SIGN = 1 - 281.f / SH, V_LOW = 225.f / SH;

// the sign over the windscreen as buses have it (amber on black), the driver's instruments, the ticket machine
// (painted beside the game: engine/live_picture.h)
std::vector<uint8_t> screens(const FontSet& fonts, const std::string& small, const std::string& big, int kmh, bool door) {
  Canvas2D g(SW, SH, &fonts);
  const std::string F = "\"Barlow Condensed\"";
  g.fillStyle("#050607"); g.fillRect(0, 0, float(SW), float(SH));
  g.textBaseline("alphabetic"); g.textAlign("left");
  g.fillStyle("#ff9d1c"); g.font("600 66px " + F);
  g.fillText(small, 40, 88);
  float px = 138;
  g.font("700 138px " + F);
  if (const float w = g.measureText(big); w > SW - 80) { px = std::floor(138.f * (SW - 80) / w); g.font("700 " + std::to_string(int(px)) + "px " + F); }
  g.fillStyle("#ffb648"); g.fillText(big, 38, 226);
  // (the lamps' grid)
  g.fillStyle("rgba(0,0,0,0.34)");
  for (int x = 0; x < SW; x += 6) g.fillRect(float(x), 0, 1.6f, 270);
  for (int y = 0; y < 270; y += 6) g.fillRect(0, float(y), float(SW), 1.6f);
  // the instruments: speed on the left, revs on the right, the door's lamp between them
  g.fillStyle("#0a1018"); g.fillRect(0, 290, 520, 222);
  auto dial = [&](float cx, float k, const std::string& t, const std::string& unit) {
    const float cy = 408, a0 = 2.45f, a1 = a0 + 4.52f;
    g.lineWidth(11); g.strokeStyle("#263445"); g.beginPath(); g.arc(cx, cy, 82, a0, a1); g.stroke();
    g.strokeStyle("#58c4ff"); g.beginPath(); g.arc(cx, cy, 82, a0, a0 + (a1 - a0) * std::clamp(k, 0.004f, 1.f)); g.stroke();
    g.fillStyle("#ffffff"); g.textAlign("center"); g.font("700 66px " + F); g.fillText(t, cx, cy + 20);
    g.fillStyle("#9fb4c8"); g.font("500 27px " + F); g.fillText(unit, cx, cy + 56);
  };
  dial(110, float(kmh) / 120.f, std::to_string(kmh), "km/h");
  const int rev = kmh < 3 ? 7 : 11 + (kmh * 7) % 60 / 10;
  dial(410, float(rev) / 28.f, std::to_string(rev), "x100");
  g.fillStyle(door ? "#ff5a3c" : "#2bd673"); g.beginPath(); g.arc(260, 372, 13, 0, 7); g.fill();
  g.fillStyle("#c9d6e2"); g.font("600 27px " + F); g.fillText(door ? "Door" : "Closed", 260, 424);
  // the ticket machine
  g.fillStyle("#f4f6f8"); g.fillRect(544, 290, 480, 222);
  g.fillStyle("#123a6b"); g.fillRect(544, 290, 480, 62);
  g.fillStyle("#ffffff"); g.font("italic 700 46px " + F); g.fillText("SKIBUS", 784, 338);
  g.fillStyle("#17202a"); g.font("700 60px " + F); g.fillText("Free ride", 784, 424);
  g.fillStyle("#53606d"); g.font("500 34px " + F); g.fillText("with every ski pass", 784, 474);
  const auto& p = g.pixels();
  std::vector<uint8_t> flip(p.size());
  for (int y = 0; y < SH; y++) std::memcpy(&flip[size_t(y) * SW * 4], &p[size_t(SH - 1 - y) * SW * 4], size_t(SW) * 4);
  return flip;
}
void show(Model& m, gfx::Texture t) {
  Material& q = m.materials[0];
  q.baseTex = q.emissiveTex = t;
  q.baseColor = vec4(1); q.emissive = vec3(0.85f); q.emissiveNight = vec2(1, 0); q.roughness = 0.35f; q.metallic = 0;
}
} // namespace

void VehicleModels::loadBusInside() {
  auto& b = busIn;
  auto part = [&](const char* n, std::vector<float> lods) {
    ModelLoadOptions mo;
    mo.lodRatios = std::move(lods); mo.maxTextureSize = mo.colorTextureSize = 2048;
    auto m = assets_->model(std::string("bus/") + n, mo);
    if (!m) { SL_WARN("bus/%s missing", n); return m; }
    m = std::make_shared<Model>(*m);
    for (size_t i = 0; i < m->materials.size(); i++) {
      Material& q = m->materials[i];
      const std::string k = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
      q.shading = 7;
      if (k.rfind("glass", 0) == 0) {
        q.baseColor = vec4(0.62f, 0.68f, 0.70f, std::strcmp(n, "shell") ? 0.20f : 0.62f); q.roughness = 0.12f;   // (the racks: frosted)
         q.metallic = 0.05f; q.alpha = Material::Alpha::Blend; q.doubleSided = true;
      } else if (k == "lamp_opal") cabinMats_.push_back({m.get(), i, hexColor("#ffeed8") * 0.62f});
      else if (k == "lamp_reading") cabinMats_.push_back({m.get(), i, hexColor("#fff2dd") * 0.40f});
      else if (k == "lamp_stop") { q.emissive = hexColor("#ff2a16") * 0.35f; q.emissiveNight = vec2(0.6f, 0.6f); }
      else if (k.rfind("screen", 0) == 0) { q.baseColor = vec4(0.02f, 0.025f, 0.03f, 1); q.roughness = 0.35f; q.metallic = 0; q.baseTex = {}; }
      else { if (q.baseTex && !q.emissiveTex) q.emissiveTex = q.baseTex; busInMats_.push_back({m.get(), i, vec3(1)}); }   // (a soft share of its own colour: the light the snow throws in)
    }
    return m;
  };
  b.shell = part("shell", {0.35f, 0.10f});
  b.seats = part("seats", {0.30f, 0.08f});
  b.front = part("front", {0.35f, 0.10f});
  b.fittings = part("fittings", {0.30f, 0.07f});
  if (!b.ok()) return;
  Geo g;
  pane(g, {0.300f, 2.490f, 3.3365f}, {-0.600f, 0, 0}, {0, 0.150f, 0}, {0, V_SIGN, 1, 1});
  pane(g, {-0.300f, 2.490f, 3.4615f}, {0.600f, 0, 0}, {0, 0.150f, 0}, {0, V_SIGN, 1, 1});
  pane(g, {0.845f, 1.583f, 3.7385f}, {-0.290f, 0, 0}, {0, 0.110f, 0.012f}, {0, 0, 520.f / SW, V_LOW - 0.006f});
  pane(g, {-0.166f, 1.729f, 3.486f}, {-0.133f, 0, 0}, {0, 0.102f, 0.081f}, {544.f / SW, 0, 1, V_LOW - 0.006f});
  Material q;
  q.name = "screens"; q.shading = 7;
  b.live = buildModel(*dev_, {{g, q}}, "bus_screens");
  b.idle = buildModel(*dev_, {{g, q}}, "bus_screens_idle");
  SL_INFO("vehicles: the ski bus's inside: %zu parts lit, %zu lamps", busInMats_.size(), cabinMats_.size());
}

void VehicleModels::drawBusInside(VehicleDraw& d, const glm::dmat4& M, const dvec3& cam, bool yours) const {
  const auto& b = busIn;
  if (!b.ok()) return;
  const double dist = glm::length(dvec3(M[3]) - cam);
  if (dist > 85) return;
  const int k = yours || dist < 10 ? 0 : dist < 28 ? 1 : 2;
  d.add(b.shell.get(), M, k);
  d.add(b.seats.get(), M, k);
  if (dist > 60) return;
  d.add(b.front.get(), M, k);
  if (dist > 40) return;
  d.add(b.fittings.get(), M, k);
  if (yours ? b.live && b.live->materials[0].baseTex : b.idle && b.idle->materials[0].baseTex) d.add((yours ? b.live : b.idle).get(), M, 0);
}

// its driver, and who rides along: about every third seat (yours, the one beside you and the players' stay free)
void BusLine::addPeople(People& people, const dvec3& cam) const {
  if (!models_.busIn.ok() || people.fanKinds.empty() || people.skierKinds.empty()) return;
  static const int DRIVER = people.kind("fan_man"), DRIVER2 = people.kind("fan_lady");
  int mine = ride_.seat;
  if (mine < 0) for (size_t i = 0; i < t_.bus.seats.size(); i++) if (t_.bus.seats[i].window && t_.bus.seats[i].side < 0 && t_.bus.seats[i].row == 2) { mine = int(i); break; }
  for (size_t k = 0; k < fleet_.size(); k++) {
    const Bus& b = fleet_[k];
    const bool own = ride_.on && ride_.bus == int(k);
    if (!b.visible) continue;
    const double d = glm::length(b.pose.pos - cam);
    if (!own && d > 38) { b.atWheel.x = 1e9; continue; }
    // (its wheel: from how the bus has turned over the last bit of road)
    if (b.atWheel.x > 1e8) { b.atWheel = dvec3(b.pose.pos.x, b.pose.pos.z, b.pose.yaw); b.wheel = 0; }
    if (const double ds = std::hypot(b.pose.pos.x - b.atWheel.x, b.pose.pos.z - b.atWheel.y); ds > 0.05) {
      const double dy = std::remainder(b.pose.yaw - b.atWheel.z, 2 * PI);
      if (ds < 8) b.wheel += (std::clamp(std::atan(5.0 * dy / ds) * 4, -0.6, 0.6) - b.wheel) * std::min(1.0, ds / 2.5);
      b.atWheel = dvec3(b.pose.pos.x, b.pose.pos.z, b.pose.yaw);
    }
    const glm::dmat4 M = glm::translate(glm::dmat4(1), b.pose.pos) * glm::rotate(glm::dmat4(1), b.pose.yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), b.pose.pitch, dvec3(1, 0, 0));
    auto sit = [&](int kind, const dvec3& at, int pose, double look, double vary, int wall) {
      Person p;
      p.kind = kind; p.pos = dvec3(M * glm::dvec4(at, 1)); p.yaw = b.pose.yaw; p.anim = PAnim::Sit; p.speed = 0;
      p.car.how = CarSeatRef::Bench; p.car.look = pose; p.car.x = look; p.car.vary = vary; p.car.wall = wall;
      p.car.car = M * glm::translate(glm::dmat4(1), at);
      return p;
    };
    if (const int kind = k % 3 == 2 && DRIVER2 >= 0 ? DRIVER2 : DRIVER; kind >= 0) {
      const dvec3 at(0.70, 1.485, 3.13);
      Person p = sit(kind, at, 0, b.v > 0.3 ? b.wheel * 0.3 : b.door > 0.2 ? -0.55 : 0, 0.3, 0);   // (at a stop: over to the door)
      p.car.driver = true; p.car.steer = b.wheel;
      p.car.t.wheel(three::V3(0, 1.72 - at.y, 3.62 - at.z), 1.08, 0.211);
      people.add(p);
    }
    if (!own && d > 30) continue;
    const std::vector<int> held = takenOn ? takenOn(int(k)) : std::vector<int>();
    const std::vector<int> cast = people.riders(uint32_t(k) * 2654435761u + 401u);   // (as in the trains: nobody twice before all have had their turn)
    size_t nth = 0;
    for (size_t i = 0; i < t_.bus.seats.size(); i++) {
      uint32_t h = uint32_t(k * 7919 + i * 104729 + 17); h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
      if (h % 100 >= 36) continue;
      const size_t who = nth++;
      if (std::find(held.begin(), held.end(), int(i)) != held.end()) continue;
      if (own && mine >= 0 && int(i) / 2 == mine / 2) continue;
      const auto& s = t_.bus.seats[i];
      const double turn = s.window ? -s.side * -1.0 * (0.25 + 0.5 * ((h >> 12) % 10) / 10.0) : (int((h >> 12) % 9) - 4) * 0.12;
      people.add(sit(cast[who % cast.size()], dvec3(s.p), int((h >> 20) % 4), turn, ((h >> 5) % 10) / 10.0, s.window ? (s.side < 0 ? 1 : -1) : 0));
    }
  }
}

// what the screens of the bus you ride show: the stop it goes to next, or the one it stands at
void BusLine::drawInfo(gfx::Device& dev, const FontSet& fonts) {
  auto& in = models_.busIn;
  if (!in.ok()) return;
  if (in.idle && !idle_.texture() && idle_.show(dev, "idle", SW, SH, [&fonts] { return screens(fonts, "Willkommen \xC2\xB7 Welcome", "Skibus Ski Legacy", 0, true); })) show(*in.idle, idle_.texture());
  if (!ride_.on || !in.live) return;
  const Bus& b = fleet_[size_t(ride_.bus)];
  std::string small = "N\xC3\xA4" "chster Halt \xC2\xB7 Next stop", big = stopName(ride_.to);
  if (b.at >= 0) { small = b.at == ride_.to ? "Bitte aussteigen \xC2\xB7 Please get off" : "Skibus nach \xC2\xB7 Ski bus to"; }
  else if (ride_.mp && b.st) {
    const Path& P = way(b, b.dir);
    for (size_t i = 0; i < P.marks.size(); i++) if (P.marks[i].s > b.s + 0.05) { if (!P.marks[i].depot) big = stopName(P.marks[i].stop); break; }
  }
  const int kmh = int(std::floor(b.v * 3.6 * (ride_.mp && mp_.rate ? mp_.rate(rideLine()) : 1) / 5 + 0.5)) * 5;
  const std::string key = small + "|" + big + "|" + std::to_string(kmh) + (b.door > 0.1 ? "o" : "c");
  const bool door = b.door > 0.1;
  if (info_.show(dev, key, SW, SH, [&fonts, small, big, kmh, door] { return screens(fonts, small, big, kmh, door); })) show(*in.live, info_.texture());
}

} // namespace sl
