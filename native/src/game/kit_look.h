// How a room whose light is in its pictures is drawn (tools/buildings/bake_lit_room.py): it shines by itself, a little
// less in the evening; its lamps (own_lamp) shine more then.
#pragma once
#include "engine/mesh_kit.h"
#include "engine/model.h"

namespace sl {

inline void kitLook(Model& model) {
  for (auto* mats : {&model.materials, &model.lodMaterials}) for (Material& m : *mats) {
    m.roughness = 0.9f; m.metallic = 0; m.shading = 7; m.doubleSided = false;
    if (m.name.rfind("own_lamp", 0) == 0) { m.emissive = hexColor("#ffe3ba") * 1.9f; m.emissiveNight = vec2(0.55f, 0.75f); }
    else { m.emissiveTex = m.baseTex; m.emissive = vec3(1.0f, 0.98f, 0.95f) * 1.05f; m.emissiveNight = vec2(0.95f, 0.20f); m.baseColor = vec4(0.10f, 0.10f, 0.10f, 1); }
  }
}

} // namespace sl
