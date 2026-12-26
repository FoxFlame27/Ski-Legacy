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
    {"wheel", 0, -0.42, 60, 0, 0}, {"steerl", 0, -0.30, 72, 0.55, 0}, {"steerr", 0, -0.30, 72, -0.55, 0}, {"mirror", -0.62, 0.12, 34, 0, 0}, {"mirl", 0.80, -0.16, 34, 0, 0}, {"dash", -0.45, -0.38, 42, 0, 0}, {"out", 0, 0, 50, 0, 1}, {"outside", 0, 0, 38, 0, 2}};
  VehicleDraw draw;
  int rc = 0;
  for (const CarSpec& s : t.cars) {
    if (!cars.empty()) { bool hit = false; for (const auto& c : cars) hit = hit || s.name.find(c) != std::string::npos; if (!hit) continue; }
    if (!models.loadCar(s)) continue;
    const VehicleModel* base = models.car(s.name);
    const VehicleModel* full = models.full(s.name);
    cockpit.use(s.name, full);
    const VehicleModel* vm = full ? full : base;
    const CarSeats* S = full ? carSeatsFor(s.name + "_full") : nullptr;
    if (!S) S = carSeatsFor(s.name);
    CarTemplate T = CarTemplate::of(S, double(vm->size.y));
    if (vm->steerKnown) T.wheel(three::V3(vm->steerC), vm->steerTilt, vm->steerRimR);
    const glm::dmat4 G = glm::translate(glm::dmat4(1), dvec3(0, 0.02, 0));
    for (const View& w : V) {
      if (!views.empty() && std::find(views.begin(), views.end(), std::string(w.name)) == views.end()) continue;
      const double turn = std::clamp(-w.steer * 3, -1.75, 1.75);
      Cockpit::State cs;
      cs.pos = dvec3(0); cs.speed = 17; cs.rpm = 2600; cs.gear = 'D'; cs.gi = 2; cs.start = 9; cs.dyn = nullptr;
      { static CarDyn dy; dy = carDyn(s.name); cs.dyn = &dy; }
      for (int k = 0; k < 60; k++) cockpit.update(1 / 30.0, cs);
      const dvec3 e0 = Drive::eyeAt(T, w.yaw, w.pitch, 0, 0);
      Camera cam;
      int dw, dh;
      plat.drawableSize(dw, dh);
      renderer.resize(dw, dh);
      if (w.out == 0) { const dvec3 eye(G * glm::dvec4(e0, 1)), d(std::sin(w.yaw) * std::cos(w.pitch), std::sin(w.pitch), std::cos(w.yaw) * std::cos(w.pitch)); cam.lookAt(eye, eye + d); }
      else if (w.out == 1) cam.lookAt(dvec3(4.6, 1.9, 5.2), dvec3(0, 0.75, 0.2));
      else cam.lookAt(dvec3(2.5, 1.45, 0.75), dvec3(0.2, 0.95, 0.05));
      cam.fovY = float(w.fov); cam.nearZ = w.out ? 0.1f : 0.05f; cam.aspect = float(dw) / float(std::max(1, dh));
      Lighting L;
      if (const char* sd = std::getenv("SKI_LEGACY_SUN")) { float a = 0, h = 0; if (std::sscanf(sd, "%f,%f", &a, &h) == 2) L.sunDir = glm::normalize(vec3(std::sin(a) * std::cos(h), std::sin(h), std::cos(a) * std::cos(h))); }
      for (int f = 0; f < 2; f++) {
        renderer.beginFrame(cam, L, dvec3(0));
        renderer.submitModel(*ground, dvec3(0), mat4(1), nullptr, false);
        const VehicleModel* dv = w.out || raw ? vm : models.cabinView(vm, s.name);
        draw.begin();
        draw.addCar(*dv, G, 0, w.out == 2 ? vec4(1, 1, 1, 0) : paintColor("silver"), 0, w.steer, turn);
        draw.submit(renderer, dev, cam.pos);
        cockpit.draw(renderer, G, turn);
        if (!raw) { driver.pose(1 / 30.0, G, T, turn, 0); driver.submit(renderer, w.out == 0); }
        renderer.endFrame();
      }
      std::vector<uint8_t> px;
      renderer.readPixels(px);
      std::vector<uint8_t> fl(px.size());
      for (int y = 0; y < dh; y++) std::memcpy(&fl[size_t(y) * size_t(dw) * 4], &px[size_t(dh - 1 - y) * size_t(dw) * 4], size_t(dw) * 4);
      const size_t dot = png.rfind('.');
      const std::string out = (dot == std::string::npos ? png : png.substr(0, dot)) + "_" + s.name.substr(4) + "_" + w.name + ".png";
      if (!stbi_write_png(out.c_str(), dw, dh, 4, fl.data(), dw * 4)) rc = 6;
      plat.swapBuffers();
      models.endFrame();
    }
    SL_INFO("carview: %s done (eye %.3f %.3f %.3f)", s.name.c_str(), Drive::eyeAt(T, 0, 0, 0, 0).x, Drive::eyeAt(T, 0, 0, 0, 0).y, Drive::eyeAt(T, 0, 0, 0, 0).z);
  }
  return rc;
}

} // namespace sl
