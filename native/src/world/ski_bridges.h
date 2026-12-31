// Ski bridges over the Legacy Express (user, Dec 30 2026: "look at every piste and check if there are things off"): on the
// Hasenweg and the Lärchenweg you skied straight across the open double track. There the run's snow now goes on over the
// line (levels.bin, tools/pistes/bridge.py) and the trains pass below in a short concrete gallery. The line is cut free of
// the snow as everywhere (Transport::clearExpress); this puts the lid on: the snow as it lay before the cut, on a slab
// between two walls, a portal with a parapet and a board fence at either end.
// At the village the four runs that come down there meet the line where it lies as high as the snow (tools/pistes/ends.py
// leads them to one place): the same lid lies on the track itself, level with the rails (its lights and barriers:
// world/ski_crossing).
#pragma once
#include "core/math.h"
#include "engine/mesh_kit.h"
#include "engine/model.h"
#include "gfx/gfx.h"
#include "world/scenery.h"
#include "world/transport.h"
#include <memory>
#include <vector>

namespace sl {
class World;
class Renderer;

class SkiBridges {
public:
  /// the place of the crossing at the village (before plan: World::laneLevel needs it)
  void findLane(const Transport& t, const World& world);
  /// the ground at (x, z), h as it is without the crossing: level with the rails across its lane, running out into the field
  double level(double x, double z, double h) const;
  /// before the line is cut free: where the snow lies high enough over it, that snow is kept
  void plan(const Transport& t, const World& world);
  /// along the line, portals included
  std::vector<Span> spans() const;
  /// the crossing at the village: the middle of the track in the middle of its lane, the way the lane runs over it, half the lane's width
  struct Lane { bool ok = false; dvec2 mid{0}, dir{0, 1}, side{1, 0}; double s = 0, half = 0; };
  const Lane& lane() const { return lane_; }
  /// the snow on a bridge at (x, z), the same 2 m triangles as the ground's; NaN: no bridge there
  double snow(double x, double z) const;
  /// a bridge or the strip round it: no tree, no rock
  bool keepsFree(double x, double z) const;
  void build(gfx::Device& dev, const Transport& t, const World& world, const Material& concrete);
  void addColliders(std::vector<Collider>& out) const { out.insert(out.end(), cols_.begin(), cols_.end()); }
  void submit(Renderer& r, const dvec3& cam) const;

private:
  struct Bridge {
    double s0 = 0, s1 = 0, half = 0;   // the line's stretch between the portals' inner faces, half its length
    dvec2 mid{0}, a{0, 1}, r{1, 0};    // its middle, along the line, to the right of it (the crossing: across its lane, along it)
    double wide = 0;                   // how far out along r the snow is kept
    bool level = false;                // the crossing: it lies on the track
    double rail = 0;                   // the rails' height there
    int i0 = 0, j0 = 0, nx = 0, nz = 0;
    std::vector<float> h;              // the snow, on the ground's own 2 m points
    double at(double x, double z) const;
    float node(int i, int j) const { return h[size_t(std::clamp(j - j0, 0, nz - 1)) * size_t(nx) + size_t(std::clamp(i - i0, 0, nx - 1))]; }
  };
  static void lidEdges(const Bridge& B, const Line& L, const dvec3& o, Geo& wood, Geo& dark);
  struct Part { std::shared_ptr<Model> body; dvec3 origin{0}, bmin{0}, bmax{0}; };
  struct Deck { gfx::VertexInput vi; gfx::Buffer vbo, ibo; uint32_t count = 0; dvec3 origin{0}, lo{0}, hi{0}; };
  std::vector<Bridge> all_;
  std::vector<Part> parts_;
  std::vector<Deck> decks_;
  std::vector<Collider> cols_;
  Lane lane_;
  const Line* line_ = nullptr;
  double trackY_ = 0;
  std::vector<float> smooth_;   // (what evens the ground out along the runs' new ends)
};

} // namespace sl
