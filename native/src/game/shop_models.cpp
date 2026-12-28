#include "game/shop_models.h"
#include "core/log.h"

namespace sl {
namespace {
std::shared_ptr<Model> load(AssetManager& assets, const char* name) {
  ModelLoadOptions o;
  o.maxTextureSize = 2048; o.colorTextureSize = 4096; o.ignoreEmissive = false; o.lodSloppy = false;
  o.capFloor = assets.textureCap < 2048 ? 2048 : 4096;   // (looked at from half a metre: the preset's cap halved it)
  auto m = assets.model(name, o);
  if (!m) return nullptr;
  auto c = std::make_shared<Model>(*m);
  for (auto* mats : {&c->materials, &c->lodMaterials})
    for (Material& q : *mats) {
      q.shading = 7;
      if (q.name.find("goggle") != std::string::npos) {   // (a mirrored lens in its own colour)
        const auto is = [&](const char* w) { return q.name.find(w) != std::string::npos; };
        q.alpha = Material::Alpha::Blend; q.metallic = 0.35f; q.roughness = 0.07f; q.clearcoat = 1;
        q.baseColor = is("amber") ? vec4(0.62f, 0.20f, 0.03f, 0.9f) : is("glacier") ? vec4(0.06f, 0.34f, 0.40f, 0.9f) : is("violet") ? vec4(0.20f, 0.10f, 0.42f, 0.9f) : vec4(0.07f, 0.09f, 0.11f, 0.9f);
      }
      else if (q.name.find("glass_green") != std::string::npos) { q.baseColor = vec4(0.03f, 0.20f, 0.09f, 1); q.metallic = 0; q.roughness = 0.08f; q.clearcoat = 1; q.emissive = vec3(0.02f, 0.16f, 0.06f); }   // (the banker's lamp)
      else if (q.name.find("digits") != std::string::npos) q.emissive = vec3(0.10f, 1.5f, 0.42f);   // (the till's display)
      else if (q.name.find("glass") != std::string::npos) { q.alpha = Material::Alpha::Blend; q.baseColor = vec4(0.62f, 0.70f, 0.72f, q.name.find("smoked") != std::string::npos ? 0.34f : 0.13f); q.metallic = 0; q.roughness = 0.06f; q.doubleSided = true; }
      else if (q.name.find("lamp") != std::string::npos) q.emissive = vec3(1.0f, 0.93f, 0.82f) * (q.name.find("cove") != std::string::npos ? 1.7f : 2.4f);
      else if (q.name.find("screen") != std::string::npos) { q.baseColor = vec4(0.012f, 0.014f, 0.017f, 1); q.emissive = vec3(0.05f, 0.085f, 0.11f); q.metallic = 0; q.roughness = 0.16f; }
    }
  return c;
}
} // namespace

std::shared_ptr<Model> ShopModels::lit(const std::shared_ptr<Model>& m, float strength) {
  if (!m) return nullptr;
  auto c = std::make_shared<Model>(*m);
  for (auto* mats : {&c->materials, &c->lodMaterials})
    for (Material& q : *mats)
      if (q.alpha == Material::Alpha::Opaque && q.emissive == vec3(0)) { q.emissive = vec3(1.0f, 0.95f, 0.88f) * strength; q.emissiveTex = q.baseTex; }
  return c;
}

std::vector<std::shared_ptr<Model>> policeOffice(AssetManager& assets) {
  std::vector<std::shared_ptr<Model>> out;
  for (const char* n : {"rooms/police_counter", "rooms/police_back", "rooms/police_labels"}) if (auto m = load(assets, n)) out.push_back(m);
  return out;
}

std::shared_ptr<ShopModels> shopModels(AssetManager& assets, const RoomDef& def, bool skiShop) {
  auto out = std::make_shared<ShopModels>();
  ShopModels& s = *out;
  if (skiShop) {
    for (const char* n : {"rooms/shop_shell", "rooms/shop_goods", "rooms/shop_stove", "rooms/shop_props", "rooms/shop_labels"}) if (auto m = load(assets, n)) s.parts.push_back(m);
    // (the tiled stove, the goods behind the counter and the till: models of their own; their labels and cartons keep a printed sheet of 4096 px)
    if (s.parts.size() < 2) return nullptr;
    s.house = 1;
    s.round = {{-3.2, 3.55, 0.42}};   // (the podium in front of the mirror is a step: Interiors::deck)
    s.solids = {{-8, -7.15, -3.4, -2.1}, {-8, -7.15, 1.2, 2.5},                       // the clothes rails
                {-4.55, -2.45, 1.0, 1.9}, {-4.85, -2.1, 1.0, 1.65},                   // the bench, the boots and the dryer beside it
                {-4.2, -2.2, 3.2, 4}, {-5.5, -0.95, 3.55, 4}, {0.95, 5.5, 3.55, 4},   // the helmets' table, the window's plinths
                {5.6, 7.9, -3.4, -2.5}, {7.5, 8, -3.45, -1.2}, {7.5, 8, -0.2, 3.0},   // the workshop's bench, the boots, the shelves
                {6.4, 8, 2.55, 4}};                                                   // the tiled stove
    return out;
  }
  // the Autohaus (Dec 28 2026, the user: "maybe completely redesign the inside of the autohaus", "the stairs up look horrible"):
  // a timber hall with a stair 3.4 m wide straight ahead of the door, round stages, the workshop behind glass
  for (const char* n : {"rooms/auto_shell", "rooms/auto_frame", "rooms/auto_goods", "rooms/auto_workshop", "rooms/auto_posters"}) if (auto m = load(assets, n)) s.parts.push_back(m);
  s.floor = load(assets, "rooms/auto_floor");
  if (s.parts.size() < 5 || !s.floor) return nullptr;
  s.house = 2; s.front = 3;
  // (the cars, their screens, the desk and the mezzanine's columns stand where the room's own data have them)
  auto old = [](const RoomDef::Circle& o) { return (o.x > 13.2 && o.z > 1.0) || (o.z < -8.0 && std::fabs(o.x - 12) > 1.5); };
  for (const RoomDef::Circle& o : def.obstacles) if (!old(o)) s.round.push_back(o);
  for (const RoomDef::Circle& o : def.obstaclesUp) if (o.r > 0.06 && o.x < 12) s.roundUp.push_back(o);
  s.roundUp.push_back({13.3, -6.95, 0.6});                                             // the chair at the drawing table
  for (const RoomDef::Circle& o : {RoomDef::Circle{14.50, 4.70, 0.50}, {14.00, 3.45, 0.48}, {14.00, 5.95, 0.48}, {15.38, 6.63, 0.50},
                                   {-5.45, 8.0, 0.36}, {1.5, 8.0, 0.36}, {0.38, 8.07, 0.16}}) s.round.push_back(o);   // the lounge, the fireplace, the two trees, the umbrellas
  s.solids = {{15.05, 16, 3.65, 5.80}, {14.85, 16, -0.30, 2.1}, {-16, -15.45, 5.55, 8.4},   // the sofa, the coffee bar, the wheels
              {8.8, 10.4, -8.75, -8.2}, {13.6, 15.2, -8.75, -8.2}, {4.95, 13.0, 8.15, 8.55}};   // the shelves behind the desk, the troughs at the glass
  s.solidsUp = {{11.7, 15.1, -8.75, -8.45}, {-15.2, 10.8, -8.75, -8.35}};
  return out;
}

} // namespace sl
