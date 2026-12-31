// The mountain railway's carriage (public/models/train/car_*.glb, modelled by Astra): its shell with real glass, the inside
// behind it, 24 pairs of seats, four double doors that slide open on the platform's side, bogies, lamps and the screens.
// The files are in the exporter's frame (nose at -z); the trains' own frame has the front at +z.
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "game/vehicles.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr double DOOR_Z[2] = {7.05, -4.10};   // the two doorways of a side, along the exporter's z
constexpr double DOOR_SLIDE = 0.61, DOOR_OUT = 0.055;

glm::dmat4 turned() { return glm::rotate(glm::dmat4(1), double(PI), dvec3(0, 1, 0)); }

void coachMaterials(Model& m, bool livery) {
  for (Material& q : m.materials) {
    const std::string n = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
    q.shading = 7;   // (its surfaces are its own textures: no detail layer over them)
    if (n.rfind("glass", 0) == 0) {
      q.baseColor = vec4(0.46f, 0.56f, 0.61f, n == "glass_lamp_cover" ? 0.10f : 0.15f);
      q.roughness = 0.05f; q.metallic = 0.05f; q.alpha = Material::Alpha::Blend; q.doubleSided = true;
    } else if (n == "lamp_white") { q.emissive = hexColor("#fff1d6") * 0.9f; }   // (the lamps: setCabinLight)
    else if (n == "lamp_red") { q.baseColor = vec4(hexColor("#5a0c0a"), 1); q.emissive = hexColor("#ff1408") * 0.35f; }
    else if (n == "lamp_door") { q.emissive = hexColor("#ffb437") * 0.8f; q.emissiveNight = vec2(0.5f, 0.6f); }
    else if (n == "lamp_request") { q.emissive = hexColor("#2fd86a") * 0.7f; q.emissiveNight = vec2(0.7f, 0.4f); }
    else if (livery && n == "baked") q.paint = 2;
  }
}

// a screen: a, b its lower corners from left to right as you read it, h its height
Geo screen(const vec3& a, const vec3& b, float h) {
  Geo g;
  const vec3 up(0, h, 0), n = glm::normalize(glm::cross(b - a, up));
  g.pos = {a, b, b + up, a + up};
  g.nor = {n, n, n, n};
  g.uv = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
  g.idx = {0, 1, 2, 0, 2, 3};
  return g;
}
} // namespace

void VehicleModels::loadCoach() {
  auto& c = rail.coach;
  auto part = [&](const char* n, std::vector<float> lods) {
    ModelLoadOptions mo;
    mo.lodRatios = std::move(lods); mo.maxTextureSize = mo.colorTextureSize = 2048;
    auto m = assets_->model(std::string("train/") + n, mo);
    if (!m) { SL_WARN("train/%s missing", n); return m; }
    coachMaterials(*m, false);
    return m;
  };
  c.out = part("car_out", {0.30f, 0.08f});
  c.shell = part("car_shell", {0.35f, 0.10f});
  c.fittings = part("car_fittings", {0.30f, 0.06f});
  c.seat = part("car_seat", {0.25f, 0.05f});
  c.seatM = part("car_seat_m", {0.25f, 0.05f});
  c.leaf[0] = part("car_leaf_a", {});
  c.leaf[1] = part("car_leaf_b", {});
  c.bogie = part("car_bogie", {0.20f, 0.04f});
  if (!c.ok()) return;
  c.coupler = part("car_coupler", {0.12f});
  c.out->castsFar = true;
  auto blue = [](const std::shared_ptr<Model>& m) { auto b = std::make_shared<Model>(*m); for (Material& q : b->materials) if (q.name == "baked") q.paint = 2; return b; };
  c.outX = blue(c.out);
  for (int k = 0; k < 2; k++) c.leafX[k] = blue(c.leaf[k]);
  // the seats: rows facing the front and rows facing back, the handle on the aisle's side of each (x > 0: as modelled)
  const double FWD[] = {5.71, 3.81, 1.91, 0.01, -1.89, -5.38, -6.36}, BACK[] = {4.69, 2.79, 0.89, -1.01, -2.91};
  for (double x : {-0.815, 0.815}) {
    for (double z : FWD) c.seats.push_back({x < 0, glm::translate(glm::dmat4(1), dvec3(x, 1.04, z))});
    for (double z : BACK) c.seats.push_back({x > 0, glm::translate(glm::dmat4(1), dvec3(x, 1.04, z)) * turned()});
  }
  // the ceiling's strips with the cabin light (setCabinLight), and the screens over the front partition and at the rear
  for (size_t i = 0; i < c.shell->materials.size(); i++)
    if (c.shell->materials[i].name.find("lamp_warm") != std::string::npos) cabinMats_.push_back({c.shell.get(), i, hexColor("#ffe4c0") * 0.8f});
  for (const auto& m : {c.out, c.outX}) if (m) for (size_t i = 0; i < m->materials.size(); i++) {
    const std::string& n = m->materials[i].name;
    if (n.find("lamp_white") != std::string::npos) coachLamps_.push_back({m.get(), i, hexColor("#fff1d6"), 0.9f, 5.0f});
    else if (n.find("lamp_red") != std::string::npos) coachLamps_.push_back({m.get(), i, hexColor("#ff1408"), 0.35f, 2.4f});
  }
  for (auto* m : {&c.info, &c.infoX}) {
    Geo g = screen(vec3(0.6f, 3.10f, 7.235f), vec3(-0.6f, 3.10f, 7.235f), 0.30f);
    g.append(screen(vec3(-0.42f, 3.10f, -8.385f), vec3(0.42f, 3.10f, -8.385f), 0.21f));
    Material q;
    q.name = "info"; q.shading = 7; q.baseColor = vec4(0.02f, 0.03f, 0.05f, 1); q.roughness = 0.4f; q.metallic = 0;
    *m = buildModel(*dev_, {{g, q}}, "coach_info");
  }
  // the steps under a door on the +x side (the trains' own frame), out while it is open: the lower one slides out from under
  // the skirt, the upper one folds down from it; ribbed treads with a yellow edge
  {
    const vec3 cFrame = hexColor("#33373b"), cTread = hexColor("#5c6165"), cRib = hexColor("#7b8084"), cEdge = hexColor("#e9b118");
    auto tread = [&](float x0, float x1, float y) {
      MeshKit k(1);
      k.box(0, x0, x1, y - 0.035f, y - 0.004f, -0.63f, 0.63f, cFrame);
      k.box(0, x0 + 0.01f, x1 - 0.045f, y - 0.006f, y, -0.62f, 0.62f, cTread);
      for (float x = x0 + 0.03f; x < x1 - 0.055f; x += 0.026f) k.box(0, x, x + 0.009f, y - 0.001f, y + 0.004f, -0.60f, 0.60f, cRib);
      k.box(0, x1 - 0.045f, x1 + 0.004f, y - 0.037f, y + 0.003f, -0.632f, 0.632f, cEdge);
      return k;
    };
    MeshKit lo = tread(1.30f, 1.64f, 0.44f), up = tread(0.0f, 0.215f, 0.0f);
    for (float z : {-0.60f, 0.60f}) {
      lo.box(0, 0.86f, 1.60f, 0.355f, 0.405f, z - 0.02f, z + 0.02f, cFrame);   // (its slides)
      up.box(0, -0.005f, 0.16f, -0.075f, -0.035f, z - 0.015f, z + 0.015f, cFrame);
    }
    Material q;
    q.name = "steps"; q.shading = 7; q.baseColor = vec4(1); q.vertexColor = true; q.roughness = 0.62f; q.metallic = 0.25f;
    c.stepLow = buildModel(*dev_, {{lo.merge(0, false), q}}, "coach_step_low");
    c.stepUp = buildModel(*dev_, {{up.merge(0, false), q}}, "coach_step_up");
  }
  SL_INFO("vehicles: the carriage: %zu pairs of seats, %zu parts outside, %zu inside", c.seats.size(), c.out->materials.size(), c.shell->materials.size() + c.fittings->materials.size());
}

void VehicleModels::drawCoach(VehicleDraw& d, const glm::dmat4& M, const dvec3& cam, bool express, bool inside, double doors, int side) const {
  const auto& c = rail.coach;
  const double dist = glm::length(dvec3(M[3]) - cam);
  const glm::dmat4 R = M * turned();
  const vec4 tint = express ? vec4(hexColor("#1546c8"), 1) : vec4(1, 1, 1, 0);
  const int lod = inside || dist < 26 ? 0 : dist < 90 ? 1 : 2;
  if (!inside) d.add((express ? c.outX : c.out).get(), R, lod, tint);
  else if (const auto& s = express ? c.infoX : c.info) d.add(s.get(), M, 0);
  if (dist < 260 || inside) {
    // (a leaf: a little out of the side, then along it; the leaves of the other side are the same ones turned round)
    const double k = std::clamp(doors, 0.0, 1.0), e = k * k * (3 - 2 * k), out = DOOR_OUT * std::min(1.0, k * 5), slide = DOOR_SLIDE * e;
    // (the steps come first and go last: out in the first third of the doors' way)
    if (k > 0.002 && side && c.stepLow && dist < 70) {
      const double o = std::min(1.0, k * 3), u = o * o * (3 - 2 * o);
      for (double z : DOOR_Z) {
        const glm::dmat4 A = (side > 0 ? M : R) * glm::translate(glm::dmat4(1), dvec3(0, 0, side > 0 ? -z : z));
        d.add(c.stepLow.get(), A * glm::translate(glm::dmat4(1), dvec3(-0.42 * (1 - u), 0, 0)), 0);
        d.add(c.stepUp.get(), A * glm::translate(glm::dmat4(1), dvec3(1.305, 0.74, 0)) * glm::rotate(glm::dmat4(1), (1 - u) * 1.5, dvec3(0, 0, 1)), 0);
      }
    }
    for (int s : {1, -1}) for (double z : DOOR_Z) {
      const bool moves = s == side;
      glm::dmat4 at = s > 0 ? glm::translate(glm::dmat4(1), dvec3(0, 0, z - DOOR_Z[0]))
                            : glm::translate(glm::dmat4(1), dvec3(0, 0, z)) * turned() * glm::translate(glm::dmat4(1), dvec3(0, 0, -DOOR_Z[0]));
      for (int l = 0; l < 2; l++)
        d.add((express ? c.leafX[l] : c.leaf[l]).get(), R * at * glm::translate(glm::dmat4(1), dvec3(moves ? -out : 0, 0, moves ? (l ? slide : -slide) : 0)), 0, tint);
    }
  }
  if (!inside && dist < 200) for (double z : {5.9, -5.9}) d.add(c.bogie.get(), R * glm::translate(glm::dmat4(1), dvec3(0, 0, z)), dist < 20 ? 0 : dist < 60 ? 1 : 2);
  if (!inside && dist > 110) return;
  const int in = inside || dist < 11 ? 0 : dist < 32 ? 1 : 2;
  d.add(c.shell.get(), R, in);
  d.add(c.fittings.get(), R, in);
  if (!inside && dist > 60) return;
  for (const auto& s : c.seats) {
    const glm::dmat4 A = R * s.at;
    const double sd = glm::length(dvec3(A[3]) + dvec3(0, 0.6, 0) - cam);
    d.add((s.mirror ? c.seatM : c.seat).get(), A, sd < 2.6 ? 0 : sd < 7.5 ? 1 : 2);
  }
}

} // namespace sl
