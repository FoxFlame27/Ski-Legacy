// Skiing (or driving) into a tree: boughs and twigs break off it and fly with you, the snow it carried comes down in
// lumps and powder, the wood cracks. The pieces (tools/trees/make_trees.py bough / twig) tumble, drop into the snow, lie
// there for a while and sink away.
#pragma once
#include "core/math.h"
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
class Renderer;
class World;
class AssetManager;
class SnowTrails;
class Audio;
struct Model;
struct Tree;

class TreeFx {
public:
  explicit TreeFx(World& w) : world_(w) {}
  void load(AssetManager& assets);
  /// into tree t at `at` (the ground there), moving with v; trunk: against its stem, not only through its branches
  void hit(const Tree& t, const dvec3& at, const dvec3& v, bool trunk, double now, SnowTrails& snow, Audio* audio, bool vehicle = false);
  void update(double dt);
  void submit(Renderer& r) const;
  int pieces() const { return int(P_.size()); }

private:
  struct Piece { dvec3 p, v, w; glm::dquat q, qT; float s; double t, life; bool twig, rest; };
  struct Fall { dvec3 p; double t; float r; int n; };   // the tree's snow still on its way down
  double rnd() { seed_ = seed_ * 1664525u + 1013904223u; return double(seed_ >> 8) / 16777216.0; }
  World& world_;
  std::shared_ptr<Model> bough_, twig_;
  std::vector<Piece> P_;
  std::vector<Fall> falls_;
  SnowTrails* snow_ = nullptr;
  std::unordered_map<int64_t, double> last_;   // (a tree breaks again only after a moment)
  uint32_t seed_ = 77;
};

} // namespace sl
