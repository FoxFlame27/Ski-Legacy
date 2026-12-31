#pragma once
// The houses' windows. Every pane of glass is told which window it belongs to, how big that one is and what lies behind
// it; the shader (engine/shaders.h houseWindow, material kind 12) then draws a room of its own behind each: walls, a
// lamp, curtains or a display, and the street and the mountains mirrored in the glass. The numbers travel in the panes'
// texture coordinates: u = 8 x the window's number + its kind + how far from the left (0..1), v = 64 x its width + its
// height (tenths of a metre; a hall: how high over its floor the pane begins, instead of the width) + how far up (0..1).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sl {

struct WindowPlan {
  enum Kind { House = 0, Plain = 1, Hall = 2, Display = 3, Office = 4, Room = 5 };
  Kind kind = House;
  double scale = 1;       // metres to one unit of the model
  bool displays = false;  // its big panes down at the street show what the shop sells
  // a real room behind its windows down at the street (tools/buildings/bake_lit_room.py; its glass is clear there): the model,
  // in metres, its floor the origin's height. foot: the house's lowest point (m), floor: how high over that the room's lies,
  // top: the panes up to there are the room's, low: the smallest of them
  const char* room = nullptr;
  double foot = 0, floor = 0.5, top = 3.5, low = 0;
  // the house's own insides that go, now that a room stands there (its walls and ceiling, a display box's back and its
  // shelves): boxes cut out of the model (m, the model's own axes: x, y, z from, x, y, z to)
  std::vector<std::array<double, 6>> cut;
};
/// what is behind the panes of public/models/<model>.glb; nullptr: its glass stays as it came
const WindowPlan* windowPlan(const std::string& model);
/// whether a material of such a house is a pane (glass, kit_glass, kit_glassoff, kit_show_*)
bool windowGlass(const std::string& material);
/// ModelLoadOptions::part: the panes get their numbers (vb: `stride` floats a vertex, position, normal, uv first), the
/// curtains modelled in front of them go; false: leave this part of the model out
bool windowPart(const WindowPlan& plan, const std::string& material, std::vector<float>& vb, int stride, std::vector<uint32_t>& idx);

} // namespace sl
