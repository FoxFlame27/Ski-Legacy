// Ski bridges over the Legacy Express (user, Dec 30 2026: "look at every piste and check if there are things off"): on the
// Hasenweg and the Lärchenweg you skied straight across the open double track. There the run's snow now goes on over the
// line (levels.bin, tools/pistes/bridge.py) and the trains pass below in a short concrete gallery. The line is cut free of
// the snow as everywhere (Transport::clearExpress); this puts the lid on: the snow as it lay before the cut, on a slab
// between two walls, a portal with a parapet and a board fence at either end.
// At the village the track goes down into a cutting and the tunnel: there the gallery stands right in front of the tunnel's
// mouth, and the four runs that come down go over it in one lane (Jan 1 2027; they had crossed the open track level with the
// rails: the user: "the train rails where you ski over look off ... there should be a diff way to cross it").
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
  /// how the snow lies along the four runs' new ends at the village (before plan: World::laneLevel needs it)
  void findRuns(const Transport& t);
  /// the ground at (x, z), h as it is without them: even along those runs up to the gallery and down from it; the cutting stays
  double level(double x, double z, double h) const;
  /// before the line is cut free: where the snow lies high enough over it, that snow is kept
  void plan(const Transport& t, const World& world);
  /// along the line, portals included
  std::vector<Span> spans() const;
  /// the gallery at the village's tunnel: its open end, the way out of it; false: none
  bool mouth(dvec3& p, dvec2& out) const;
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
    dvec2 mid{0}, a{0, 1}, r{1, 0};    // its middle, along the line, to the right of it
    double wide = 0;                   // how far out along r the snow is kept
    double end = 0;                    // where the gallery ends (at a tunnel's mouth the snow goes on over the hill behind it)
    bool mouth = false;                // it leads into a tunnel: no portal at that end
    double rail = 0;                   // the rails' height there
    int i0 = 0, j0 = 0, nx = 0, nz = 0;
    std::vector<float> h;              // the snow, on the ground's own 2 m points
    double at(double x, double z) const;
    float node(int i, int j) const { return h[size_t(std::clamp(j - j0, 0, nz - 1)) * size_t(nx) + size_t(std::clamp(i - i0, 0, nx - 1))]; }
  };
  struct Part { std::shared_ptr<Model> body; dvec3 origin{0}, bmin{0}, bmax{0}; };
  struct Deck { gfx::VertexInput vi; gfx::Buffer vbo, ibo; uint32_t count = 0; dvec3 origin{0}, lo{0}, hi{0}; };
  std::vector<Bridge> all_;
  std::vector<Part> parts_;
  std::vector<Deck> decks_;
  std::vector<Collider> cols_;
  bool runAt(double x, double z, double& w, double& y) const;
  const Line* line_ = nullptr;
  std::vector<vec2> runs_;   // (the runs' new ends on every second metre: how much they make the ground there, times how high)
};

} // namespace sl
