// The inside of the car you drive, as you see it from its seat. The cars' models carry materials made for studio
// pictures: leather that is seven tenths metal, trim marked as glass, mirrors that are plain grey. Under the open
// alpine sky they turned into black-and-white stripes. Here the car you sit in gets a copy of its body whose materials
// say what they are (leather, moulded plastic, cloth, carpet, metal, gloss, a pane, a mirror), with fine grain drawn by
// procedure, and the shape of its cabin, by which the light falls in through the windows (engine/shaders.h, kind 14).
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <memory>
#include <string>
#include <vector>

namespace sl {
namespace gfx { class Device; }

enum class CabClass : uint8_t { Plastic, Leather, Fabric, Carpet, Metal, Gloss, Glass, Mirror, Auto, Paint };   // (Auto: metal or plastic, texel by texel as the model's own maps say; Paint: the body's paint where it shows inside)

/// a mirror's glass on the model: the triangles of `mat` (-1: any) inside the box that face the driver
struct CabinMirror { vec3 lo, hi; int mat = -1; };
struct CabinSpec {
  const char* car;
  CabinShape shape;
  std::vector<std::pair<int, CabClass>> mats;   // materials (by index) whose name does not tell
  std::vector<CabinMirror> mirrors;
  std::vector<std::pair<int, vec4>> colours = {};   // (a material whose own colour is wrong: linear rgb, a its roughness)
  bool own = false;   // the model's own look stays as it is inside: only its mirrors are dressed
  int belt = -1;   // the material of a belt the model wears on its empty driver's seat: left out there (the driver has his own)
  // (Dec 31 2026) a car whose inside is a model of its own, public/models/cabin/<inside>_*.glb: the old one, material
  // `gone` of its body but what lies in the box keep, is not drawn from its seats; the new wheel's rake and grip circle
  const char* inside = nullptr;
  int gone = -1;
  vec3 keepLo{0}, keepHi{0};
  float tilt = 0, rimR = 0;
  int lid = -1;   // (a second material whose pieces above the mirror belong to the old roof)
  std::vector<const char*> away = {};   // (materials, by a part of their names, that are nothing but the old inside)
  bool old(int mat, const vec3& c) const { return inside && mat == lid && c.y > keepHi.y && c.y < keepHi.y + 0.09f && std::fabs(c.x) < 0.27f && c.z > keepLo.z && c.z < keepHi.z + 0.06f ? true : inside && mat == gone && !(c.x > keepLo.x && c.y > keepLo.y && c.z > keepLo.z && c.x < keepHi.x && c.y < keepHi.y && c.z < keepHi.z); }
};
inline const char* OLD_CABIN = "old cabin";   // (the name of that material on the split-up body)
/// the cabin of a car model ("car_bmw_x3", "car_vw_golf_gti_full"), null when it has none described
const CabinSpec* cabinOf(const std::string& car);
/// what a material is, from the table or its name, its finish and colour
CabClass cabinClass(const CabinSpec* spec, const Material& m, int index);
/// the driver's eye in the car's frame (its seat, under its roof)
vec3 cabinEye(const std::string& car, const vec3& steerC, bool steer);
/// the copy of a car's body (or its steering wheel) to draw while you sit in it
std::shared_ptr<Model> cabinModel(gfx::Device& dev, const Model& src, const std::string& car, bool wheel, const vec3& steerC);

} // namespace sl
