// SKI_LEGACY_DEBUG=carview --png out.png: the cars from their driver's seat, on their own (no world): the models, the
// cabin, the instruments and the driver exactly as the game draws them, in a snowy clearing. For checking them by eye in
// seconds instead of loading the mountain. SKI_LEGACY_CARS=golf,gls (parts of the names; all), SKI_LEGACY_VIEWS=fwd,down,..
// (all), SKI_LEGACY_RAW=1: without the cabin's own look. Writes out_<car>_<view>.png.
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "game/cabin.h"
#include "game/car_lamps.h"
#include "game/cockpit.h"
#include "game/drive.h"
#include "game/vehicles.h"
#include "platform/platform.h"
#include "player/cabin_driver.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <stb_image_write.h>
#include <cstdlib>
#include <cstring>

namespace sl {
Lighting timeOfDay(double hour, const Lighting& day);   // (game/game.cpp)

int carShots(platform::Platform& plat, gfx::Device& dev, Renderer& renderer, AssetManager& assets, const AssetPaths& paths, const std::string& png) {
  std::vector<uint8_t> jb, bin;
  if (!paths.readData(plat, "transport.json", jb) || !paths.readData(plat, "transport.bin", bin)) return 5;
  Transport t;
  { const auto j = nlohmann::json::parse(jb.begin(), jb.end(), nullptr, false); if (j.is_discarded() || !t.load(j.contains("net") ? j["net"] : j, bin)) { SL_ERROR("carview: no transport data"); return 5; } }
  FontSet fonts;
  { std::vector<uint8_t> f; if (plat.readFile(paths.data("fonts/barlow-condensed-500.ttf"), f)) fonts.regular.load(std::move(f)); }
  { std::vector<uint8_t> f; if (plat.readFile(paths.data("fonts/barlow-condensed-700.ttf"), f)) fonts.bold.load(std::move(f)); }
  VehicleModels models;
  models.init(dev, assets, t, fonts);
  World world;   // (not loaded: the instruments' map stays empty)
  Cockpit cockpit(models, world, t);
  CarLamps lamps;
  lamps.init(dev);
  lamps.load(plat, paths);
  // (SKI_LEGACY_LAMPS=day, night, brake, back, blink or several of them: its lamps on)
  CarLamps::On lampsOn;
  const char* lampEnv = std::getenv("SKI_LEGACY_LAMPS");
  if (lampEnv) {
    auto has = [&](const char* w) { return std::strstr(lampEnv, w) != nullptr; };
    lampsOn.head = lampsOn.tail = has("night"); lampsOn.drl = has("day"); lampsOn.brake = has("brake"); lampsOn.reverse = has("back"); lampsOn.blink = has("blink");
  }
  CabinDriver driver;
  driver.load(dev, assets);
  auto list = [](const char* env) { std::vector<std::string> v; if (const char* e = std::getenv(env)) { std::string s = e; size_t p = 0; while (p <= s.size()) { const size_t q = std::min(s.find(',', p), s.size()); if (q > p) v.push_back(s.substr(p, q - p)); p = q + 1; } } return v; };
  const std::vector<std::string> cars = list("SKI_LEGACY_CARS"), views = list("SKI_LEGACY_VIEWS");
  const bool raw = std::getenv("SKI_LEGACY_RAW") != nullptr;
  // the clearing: snow, a road, dark trees and white hills round it
  std::vector<std::pair<Geo, Material>> gs;
  auto add = [&](Geo g, const vec3& c, float rough) { g.col.assign(g.pos.size(), c); Material m; m.metallic = 0; m.roughness = rough; m.vertexColor = true; m.shading = 7; gs.push_back({std::move(g), m}); };
  { Geo g = boxGeo(600, 0.2f, 600); g.translate(0, -0.12f, 0); add(std::move(g), vec3(0.86f, 0.89f, 0.95f), 0.9f); }
  { Geo g = boxGeo(7, 0.2f, 600); g.translate(-1.7f, -0.1f, 0); add(std::move(g), vec3(0.34f, 0.35f, 0.37f), 0.8f); }
  Geo trees, hills;
  uint32_t rs = 7;
  auto rnd = [&]() { rs = rs * 1664525u + 1013904223u; return float((rs >> 8) & 0xffff) / 65535.f; };
  for (int i = 0; i < 260; i++) {
    const float a = rnd() * 6.283f, r = 26 + rnd() * 90, x = std::sin(a) * r, z = std::cos(a) * r, h = 9 + rnd() * 9;
    if (std::fabs(x + 1.7f) < 9) continue;
    Geo c = cylinderGeo(0.15f, h * 0.17f, h, 14); c.translate(x, h / 2, z); trees.append(c);
  }
  for (int i = 0; i < 26; i++) { const float a = float(i) / 26 * 6.283f + rnd() * 0.2f, r = 230 + rnd() * 40, h = 30 + rnd() * 70; Geo c = cylinderGeo(2, 60 + rnd() * 50, h, 24); c.translate(std::sin(a) * r, h / 2 - 2, std::cos(a) * r); hills.append(c); }
  add(std::move(trees), vec3(0.030f, 0.045f, 0.035f), 0.95f); add(std::move(hills), vec3(0.80f, 0.84f, 0.92f), 0.95f);
  auto ground = buildModel(dev, gs, "carview_ground");

  struct View { const char* name; double yaw, pitch, fov, steer; int out; };
  const View V[] = {{"fwd", 0, -0.05, 72, 0, 0}, {"down", 0, -0.95, 72, 0, 0}, {"left", 1.15, -0.12, 72, 0, 0}, {"right", -1.15, -0.12, 72, 0, 0}, {"back", 2.6, -0.1, 72, 0, 0}, {"up", -0.15, 0.62, 80, 0, 0},
    {"wheel", 0, -0.42, 60, 0, 0}, {"steerl", 0, -0.30, 72, 0.55, 0}, {"steerr", 0, -0.30, 72, -0.55, 0}, {"mirror", -0.62, 0.12, 34, 0, 0}, {"mirl", 0.80, -0.16, 34, 0, 0}, {"dash", -0.45, -0.38, 42, 0, 0}, {"hub", 0, 0, 26, 0, 11}, {"turn", 0, -0.34, 74, 0, 12}, {"out", 0, 0, 50, 0, 1}, {"outside", 0, 0, 38, 0, 2},
    {"front34", 0, 0, 34, 0, 3}, {"side", 0, 0, 34, 0, 4}, {"rear34", 0, 0, 34, 0, 5}, {"wheelf", 0, 0, 40, 0.45, 6}, {"wheelr", 0, 0, 40, 0, 7}, {"front", 0, 0, 34, 0, 8}, {"rear", 0, 0, 34, 0, 9}, {"top34", 0, 0, 36, 0, 10},
    {"lf", 0, 0, 1, 0, 13}, {"lr", 0, 0, 1, 0, 14}, {"lampf", 0, 0, 30, 0, 15}, {"lampr", 0, 0, 30, 0, 16}};   // (lf, lr: the left half of its face / tail from 40 m, flat as a drawing, 1.1 m wide; lampf, lampr: one lamp close by)
  VehicleDraw draw;
  int rc = 0;
  for (const CarSpec& s : t.cars) {
    if (!cars.empty()) { bool hit = false; for (const auto& c : cars) hit = hit || s.name.find(c) != std::string::npos; if (!hit) continue; }
    if (!models.loadCar(s)) continue;
    const VehicleModel* base = models.car(s.name);
    const VehicleModel* full = models.full(s.name);
    cockpit.use(s.name, full);
    const VehicleModel* vm = full && !std::getenv("SKI_LEGACY_BASE") ? full : base;   // (SKI_LEGACY_BASE: as it stands parked)
    if (const char* e = std::getenv("SKI_LEGACY_SETRIMS")) vm = models.dressed(vm, -1, e);   // (with wheels of that colour)
    const CarSeats* S = full ? carSeatsFor(s.name + "_full") : nullptr;
    if (!S) S = carSeatsFor(s.name);
    CarTemplate T = CarTemplate::of(S, double(vm->size.y));
    const CabinSpec* own = cabinOf(s.name);
    if (own && !own->inside) own = nullptr;
    if (vm->steerKnown) T.wheel(three::V3(vm->steerC), own ? own->tilt : vm->steerTilt, own ? own->rimR : vm->steerRimR);
    if (!own && vm->steerGrip.x > 0) { T.gripR = vm->steerGrip.x; T.gripA = vm->steerGrip.y; T.gripT = vm->steerGrip.z; T.rim = vm->steerRim; }
    const glm::dmat4 G = glm::translate(glm::dmat4(1), dvec3(0, 0.02, 0));
    { const mat4& f = vm->fit; SL_INFO("carview: %s fit %.6f %.6f %.6f %.6f | %.6f %.6f %.6f %.6f | %.6f %.6f %.6f %.6f size %.3f %.3f %.3f lampF %.3f %.3f %.3f lampR %.3f %.3f %.3f", s.name.c_str(), f[0][0], f[1][0], f[2][0], f[3][0], f[0][1], f[1][1], f[2][1], f[3][1], f[0][2], f[1][2], f[2][2], f[3][2], vm->size.x, vm->size.y, vm->size.z, vm->lampF.x, vm->lampF.y, vm->lampF.z, vm->lampR.x, vm->lampR.y, vm->lampR.z); }
    for (const View& w : V) {
      if (!views.empty() && std::find(views.begin(), views.end(), std::string(w.name)) == views.end()) continue;
      const int out = w.out == 11 || w.out == 12 ? 0 : w.out;   // (from inside; hub: the wheel's middle straight on; turn: a whole turn to the left and back, ten pictures a second)
      double turn = -w.steer * 12, turnV = 0;
      Cockpit::State cs;
      cs.pos = dvec3(0); cs.speed = 17; cs.rpm = 2600; cs.gear = 'D'; cs.gi = 2; cs.start = 9; cs.dyn = nullptr;
      cs.weather = "Snow flurries"; cs.later = "Later: Clear"; cs.key = "G"; cs.wind = 0.3; cs.snow = 0.4; cs.lat = 2; cs.along = 1.5;
      if (const char* e = std::getenv("SKI_LEGACY_PAGE")) while (cockpit.page() != std::atoi(e) % 4) cockpit.nextPage();
      { static CarDyn dy; dy = carDyn(s.name); cs.dyn = &dy; }
      for (int k = 0; k < 60; k++) cockpit.update(1 / 30.0, cs);
      const dvec3 e0 = Drive::eyeAt(T, w.yaw, w.pitch, 0, 0);
      Camera cam;
      int dw, dh;
      plat.drawableSize(dw, dh);
      renderer.resize(dw, dh);
      if (w.out == 0 || w.out == 12) { const dvec3 eye(G * glm::dvec4(e0, 1)), d(std::sin(w.yaw) * std::cos(w.pitch), std::sin(w.pitch), std::cos(w.yaw) * std::cos(w.pitch)); cam.lookAt(eye, eye + d); }
      else if (w.out == 1) cam.lookAt(dvec3(4.6, 1.9, 5.2), dvec3(0, 0.75, 0.2));
      else if (w.out == 2) cam.lookAt(dvec3(2.5, 1.45, 0.75), dvec3(0.2, 0.95, 0.05));
      else {
        const double k = double(vm->size.z) / 4.7;
        const VehicleModel::Wheel* fw = nullptr; const VehicleModel::Wheel* rw = nullptr;
        for (const auto& q : vm->wheels) if (q.c.x > 0) (q.front ? fw : rw) = &q;
        const dvec3 F = fw ? dvec3(fw->c) : dvec3(0.8, 0.34, 1.4), R = rw ? dvec3(rw->c) : dvec3(0.8, 0.34, -1.4);
        if (w.out == 3) cam.lookAt(dvec3(3.5, 1.35, 5.3) * k, dvec3(0, 0.62, 0.25));
        else if (w.out == 4) cam.lookAt(dvec3(8.0, 1.15, 0) * k, dvec3(0, 0.68, 0));
        else if (w.out == 5) cam.lookAt(dvec3(-3.7, 1.5, -5.4) * k, dvec3(0, 0.66, -0.25));
        else if (w.out == 6) cam.lookAt(F + dvec3(1.15, 0.30, 0.95), F + dvec3(0, 0.05, 0));
        else if (w.out == 7) cam.lookAt(R + dvec3(1.25, 0.25, -0.75), R + dvec3(0, 0.05, 0));
        else if (w.out == 8) cam.lookAt(dvec3(0.35, 1.05, 6.4) * k, dvec3(0, 0.66, 0));
        else if (w.out == 9) cam.lookAt(dvec3(-0.35, 1.15, -6.4) * k, dvec3(0, 0.68, 0));
        else if (w.out == 13) cam.lookAt(dvec3(0.5, double(vm->lampF.y), 40), dvec3(0.5, double(vm->lampF.y), 0));
        else if (w.out == 14) cam.lookAt(dvec3(0.5, double(vm->lampR.y), -40), dvec3(0.5, double(vm->lampR.y), 0));
        else if (w.out == 15) { const dvec3 c(vm->lampF); cam.lookAt(c + dvec3(0.75, 0.28, 1.35), c - dvec3(0.05, 0, 0.1)); }
        else if (w.out == 16) { const dvec3 c(vm->lampR); cam.lookAt(c + dvec3(0.75, 0.28, -1.35), c - dvec3(0.05, 0, -0.1)); }
        else if (w.out == 11) { const dvec3 c(G * glm::dvec4(dvec3(T.steerC), 1)); cam.lookAt(c + dvec3(0, std::sin(T.tilt), -std::cos(T.tilt)) * 0.42, c); }
        else cam.lookAt(dvec3(4.4, 3.4, 4.6) * k, dvec3(0, 0.6, 0));
      }
      cam.fovY = float(w.fov); cam.nearZ = out ? 0.1f : 0.05f; cam.aspect = float(dw) / float(std::max(1, dh));
      if (w.out == 13 || w.out == 14) { cam.fovY = float(glm::degrees(2 * std::atan(0.55 * double(dh) / double(dw) / (40 - double(vm->size.z) * 0.5)))); cam.nearZ = 30; }
      Lighting L;
      if (const char* e = std::getenv("SKI_LEGACY_HOUR")) L = timeOfDay(std::atof(e), L);
      // (SKI_LEGACY_WIPE=0.6,0.4: how thick it snows, how far into a stroke the wipers are)
      static const char* wipe = std::getenv("SKI_LEGACY_WIPE");
      Wipers wipers;
      if (float ws = 0, wp = 0; wipe && std::sscanf(wipe, "%f,%f", &ws, &wp) == 2) {
        wipers.settle(double(ws));
        for (int k = 0, was = wipers.strokes(); k < 2000 && wipers.strokes() == was; k++) wipers.update(1 / 100.0, double(ws), 50, true);
        for (int k = 0; k < int(wp * 120); k++) wipers.update(1 / 100.0, double(ws), 50, true);
      }
      if (const char* sd = std::getenv("SKI_LEGACY_SUN")) { float a = 0, h = 0; if (std::sscanf(sd, "%f,%f", &a, &h) == 2) L.sunDir = glm::normalize(vec3(std::sin(a) * std::cos(h), std::sin(h), std::cos(a) * std::cos(h))); }
      if (w.out == 12) { driver.hide(); driver.pose(1 / 30.0, G, T, 0, 0); }
      for (int sq = 0; sq < (w.out == 12 ? 34 : 1); sq++) {
      if (w.out == 12 && sq) for (int k = 0; k < 24; k++) {   // (as Drive::frame turns it)
        const double h = 1 / 240.0, tm = (sq - 1) * 0.1 + k * h, want = -12 * std::min({0.6, std::max(0.0, tm - 0.1) * 2.5, std::max(0.0, 2.2 - tm) * 2.5});
        turnV += (std::clamp((want - turn) * 11, -7.4, 7.4) - turnV) * (1 - std::exp(-h * 26)); turn += turnV * h;
        if (k % 4 == 3) driver.pose(1 / 60.0, G, T, turn, 0);
      }
      for (int f = 0; f < 2; f++) {
        renderer.beginFrame(cam, L, dvec3(0));
        renderer.submitModel(*ground, dvec3(0), mat4(1), nullptr, false);
        const VehicleModel* dv = out || raw ? vm : models.cabinView(vm, s.name);
        draw.begin();
        // (SKI_LEGACY_PAINT=red: in that colour; from outside the wheels have rolled a bit, so what turns with them shows)
        static const std::string colour = std::getenv("SKI_LEGACY_PAINT") ? std::getenv("SKI_LEGACY_PAINT") : "silver";
        draw.addCar(*dv, G, 0, out == 2 ? vec4(1, 1, 1, 0) : paintColor(colour), out > 2 ? 1.9 : 0, w.steer, turn);
        if (lampEnv && out) lamps.draw(renderer, draw, *vm, G, lampsOn, cam.pos, std::min(glm::length(cam.pos), w.out == 13 || w.out == 14 ? 3.0 : 1e9), L.night, nullptr);
        draw.submit(renderer, dev, cam.pos);
        cockpit.draw(renderer, G, turn, !out);
        if (vm->wipers) wipers.draw(renderer, *vm->wipers, G);
        if (!raw && out < 3 && w.out != 11) { if (w.out != 12) { driver.hide(); driver.pose(1 / 30.0, G, T, turn, 0); } driver.submit(renderer, out == 0); }
        renderer.endFrame();
      }
      std::vector<uint8_t> px;
      renderer.readPixels(px);
      std::vector<uint8_t> fl(px.size());
      for (int y = 0; y < dh; y++) std::memcpy(&fl[size_t(y) * size_t(dw) * 4], &px[size_t(dh - 1 - y) * size_t(dw) * 4], size_t(dw) * 4);
      const size_t dot = png.rfind('.');
      const std::string out = (dot == std::string::npos ? png : png.substr(0, dot)) + "_" + s.name.substr(4) + "_" + w.name + (w.out == 12 ? std::to_string(100 + sq).substr(1) : std::string()) + ".png";
      if (!stbi_write_png(out.c_str(), dw, dh, 4, fl.data(), dw * 4)) rc = 6;
      }
      plat.swapBuffers();
      models.endFrame();
    }
    SL_INFO("carview: %s done (eye %.3f %.3f %.3f)", s.name.c_str(), Drive::eyeAt(T, 0, 0, 0, 0).x, Drive::eyeAt(T, 0, 0, 0, 0).y, Drive::eyeAt(T, 0, 0, 0, 0).z);
  }
  return rc;
}

} // namespace sl
