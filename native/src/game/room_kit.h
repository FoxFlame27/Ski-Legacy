// What the walk-in rooms are furnished from (game/room_decor): bevelled blocks and plates, turned and swept shapes,
// mouldings mitred round corners, cushions, pleated curtains, leaves, walls with real window openings, all with smooth
// normals and texture coordinates in metres, and the surfaces they are made of: plaster, oak, boards, linoleum, cloth,
// leather, ceiling tiles, each a drawn colour map with a normal map from the same relief. Everything of a room is
// merged by surface: one draw a surface, however many things stand in it.
#pragma once
#include "core/math.h"
#include "engine/mesh_kit.h"
#include <memory>
#include <string>
#include <vector>

namespace sl {
class Canvas2D;
struct FontSet;

enum class Surf : int {
  Plaster,   // a rolled wall
  Satin,     // painted wood, powder-coated steel, laminate
  Oak,       // veneer and solid oak, the grain along the longest side
  Planks,    // floor boards
  Lino,      // marbled linoleum
  Steel,     // brushed steel, aluminium
  Plastic,
  Cloth,     // woven: curtains, sheets, upholstery
  Hide,      // leather, leatherette
  Board,     // the mineral fibre tiles of a suspended ceiling, one a repeat
  Print,     // the room's own drawn pictures and signs (art())
  Screen,    // the same, lit from behind
  Lamp,      // what shines (as bright whatever its colour)
  Shade,     // a cloth lampshade, or a frosted strip, with the light behind it
  Leaf,
  Rug,
  Glass,
  Count
};

class RoomKit {
public:
  RoomKit(gfx::Device& dev, const FontSet* fonts, int artW = 1024, int artH = 1024);   // (the room's art canvas, px)
  ~RoomKit();
  /// draws the surfaces' maps on a thread of its own, once (the first room you walk into then finds them ready)
  static void prepare();

  /// a thing of one surface and colour (linear; the map is multiplied by it), placed by M
  void put(Surf s, Geo g, const vec3& colour, const mat4& M = mat4(1));
  /// a print or a lit picture: a w x h rectangle facing +z showing `r` of the art canvas (px: x, y, w, h)
  void picture(Surf s, const vec4& r, float w, float h, const mat4& M);
  Canvas2D& art() { return *art_; }
  /// a w x h part of the art canvas (px), top left to bottom right
  vec4 space(int w, int h);
  /// the light the room's lamps (Surf::Lamp) and screens show themselves with
  float lampGlow = 2.4f, screenGlow = 1.1f;
  std::shared_ptr<Model> build(const std::string& name);
  /// the small things apart (keys, knobs, stalks: under SMALL m), drawn without casting shadows; none: null
  std::shared_ptr<Model> buildSmall(const std::string& name);
  static mat4 at(float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0);

  // ---- shapes, their middle at 0 unless it says otherwise
  static Geo block(vec3 size, float r = 0.004f, int seg = 1);                      // a box with rounded edges
  static std::vector<vec2> roundRect(float w, float h, float r, int n = 6);        // an outline
  static Geo plate(const std::vector<vec2>& outline, float t, float bevel = 0.004f);   // an outline in x, y, t thick along z
  static Geo lathe(const std::vector<vec2>& rAndY, int seg = 24);                  // turned round y (radius, height)
  static Geo tube(const std::vector<vec3>& path, float r, int sides = 10, bool closed = false);
  static std::vector<vec3> bend(const std::vector<vec3>& corners, float radius, int n = 5);   // a path with its corners rounded
  static std::vector<vec3> sag(vec3 a, vec3 b, float drop, int n = 14);            // a cable between two points
  /// a profile (x: out from the wall, y: up along `up`; from (·, 0) to the wall at the top) along a path, mitred at its
  /// corners, on the side of the path where `room` is
  static Geo moulding(const std::vector<vec2>& profile, const std::vector<vec3>& path, const vec3& up, const vec3& room, bool closed = false);
  static Geo cushion(float w, float h, float d, float seed = 0);                   // h: how thick in its middle
  static Geo drape(float w, float h, float depth, int folds, float seed);          // hangs from y = h to 0, along x
  static Geo leaf(float len, float wid, float bend, float fold = 0.35f);           // from 0 along +z, y up
  struct Hole { float u0, u1, y0, y1; };
  /// a wall seen from the side n points to: from `o` along `u` (unit), len x h, `t` thick behind its face, with its
  /// openings and their reveals; split: above / below that height in two colours (< 0: one)
  void wall(const vec3& o, const vec3& u, const vec3& n, float len, float h, float t, const std::vector<Hole>& holes, const vec3& upper, const vec3& lower, float split);

  // ---- things
  void skirting(const std::vector<vec3>& path, const vec3& room, float h, Surf s, const vec3& colour, bool closed = false, float t = 0.016f);
  /// architrave round an opening w x h standing on the floor (foot false: all round a window)
  void casing(const mat4& M, float w, float h, float width, Surf s, const vec3& colour, bool window = false);
  void frame(const vec4& print, float w, float h, const mat4& M, const vec3& wood, float mat = 0.05f);
  void radiator(float w, float h, const mat4& M, const vec3& colour = vec3(0.86f));   // its back on z = 0, its foot at y = 0
  void curtains(float w, float h, float below, const mat4& M, const vec3& cloth, float each = 0.3f, float drop = 0.12f);   // round a window w x h (its middle at 0), a rod over it
  void pot(float r, float h, const mat4& M, const vec3& colour);
  void shrub(float height, float spread, int leaves, float leafLen, float leafWid, const mat4& M, const vec3& green, unsigned seed);
  void castor(const mat4& M, float r = 0.045f);
  void books(float len, float h, float d, const mat4& M, unsigned seed, bool binders = false);   // a row standing on y = 0, along x, their backs to +z
  void socket(const mat4& M, bool lightSwitch = false);

private:
  static constexpr float SMALL = 0.11f;
  std::shared_ptr<Model> merge(const std::string& name, size_t from);
  gfx::Device& dev_;
  std::unique_ptr<Canvas2D> art_;
  int artX_ = 0, artY_ = 0, artRow_ = 0;
  std::vector<Geo> geo_;   // by surface: the room's, then its small things
};

} // namespace sl
