// Skiing, sliding or driving into a tree. From 50 km/h the thin boughs in the way snap off and drop, light splintered wood
// at the break, a few twigs; the snow the tree carried comes down in powder; it shakes and springs back. Slower they bend
// round you and whip back. The stem never breaks; a young one bows. What broke stays broken for the session (the
// tree's own record: world/scenery TreeHurt; its boughs are cut out in the shaders, SL_HURT), and the pieces stay lying in
// the snow where they fell (tools/trees' bough / twig, the splintered ends and chips built here).
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
namespace gfx { class Device; }
class World;
class AssetManager;
class SnowTrails;
class Audio;
class Scenery;
struct Model;
struct Tree;
struct TreeHurt;

class TreeFx {
public:
  explicit TreeFx(World& w) : world_(w) {}
  void load(gfx::Device& dev, AssetManager& assets, Scenery& scenery);
  /// into tree t at `at` (the ground there), moving with v; trunk: against its stem, not only through its branches; bend: too
  /// slow to break them
  void hit(const Tree& t, const dvec3& at, const dvec3& v, bool trunk, bool bend, double now, SnowTrails& snow, Audio* audio, bool vehicle = false);
  void update(double dt);
  void submit(Renderer& r);
  int pieces() const { return int(P_.size()); }
  int flying() const { int n = 0; for (const Piece& e : P_) n += e.t >= 0 && !e.rest; return n; }

private:
  void brush(const Tree& t, const dvec3& at, const dvec3& dir, const dvec3& out, double lat, double sp, bool trunk, bool again, double top, double crown, double stem, SnowTrails& snow, Audio* audio);
  enum Kind : uint8_t { BOUGH, TWIG, CHIP, NEEDLES = 4 };   // (NEEDLES: a puff of loose ones; also the batch they are drawn with)
  struct Piece { dvec3 p, v, w; glm::dquat q, qT; float s; double t; uint8_t kind; bool rest; float lie;
    bool hang = false; double yaw = 0, yawV = 0, th = 0, thV = 0, thT = 0; };   // (hang: torn, but still held by its bark: it swings from p)
  struct Fall { dvec3 p; double t; float r; int n; dvec3 v{0, -1.4, 0}; float size = 0.13f, up = 0.15f; };   // the tree's snow still on its way down
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return double(seed_ >> 8) / 16777216.0; }
  void draw(Renderer& r, int batch, const Model* m, std::vector<glm::dmat4>& list);
  World& world_;
  Scenery* scenery_ = nullptr;
  gfx::Device* dev_ = nullptr;
  std::shared_ptr<Model> bough_, twig_, chip_, stub_, needles_;   // (stub_: a branch's broken end)
  MatrixInstanceBatch batch_[5];
  uint32_t cap_[5] = {0, 0, 0, 0, 0};
  std::vector<Piece> P_;
  std::vector<Fall> falls_;
  SnowTrails* snow_ = nullptr;
  std::unordered_map<int64_t, double> last_;   // (a tree breaks again only after a moment)
  uint32_t seed_ = 77;
};

} // namespace sl
