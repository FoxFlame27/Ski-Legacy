// Placed scenery for Phase 1: the forests (vegetation.js tree placement, ported exactly: same grid, hashes, forest
// density and clearances, so trees stand where they stand in the web game) drawn as instanced pine GLBs with
// meshoptimizer LODs, and the village / mountain hut buildings from the exported placements (village.js).
// Also owns the static colliders (building boxes, lamp posts) and the tree trunk queries the player collides with.
// The mountains' rocks (vegetation.js rockSpot / placeRock, ported exactly the same way: same grid points, hashes and
// clearances): the Meshy rock models (public/models/rocks, tools/meshy-rocks.mjs) drawn as matrix instances with the
// snow-on-top rock shading (shading kind 4), with their colliders (rockAt).
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <future>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace sl {
class World;
class JobSystem;
class AssetManager;
namespace platform { class Platform; }
class AssetPaths;

struct Collider {
  double x = 0, z = 0;
  double r = -1;                  // circle radius (r >= 0), else an oriented box:
  double hw = 0, hd = 0, rot = 0; // half extents and rotation (player.js convention: rot = -yaw)
  double top = 1e30;              // world y of the top (can be jumped over); 1e30 = tall
  bool soft = false;              // a net / fence: a soft bump, never a wipeout
  // (Phase 3)
  bool rail = false;              // a guardrail's own collider (cars slide along busRoads.rails instead)
  double brk = 0;                 // breakable (world/breakables.js): a car faster than this (m/s) knocks it flying
  bool lamp = false;              // ...a street lamp
  mutable double downUntil = -1;  // knocked down until this time (s): no collider
  double low = -1e30;             // world y of its underside: whoever is wholly below it passes (a bridge's parapet)
};

struct Tree { float x, y, z, s, rot, trunk, crown; uint8_t type; };
/// A tree somebody skied, slid or drove into: it stays as it was left for the session (game/treefx breaks it). Angles are
/// headings (atan2(x, z)); heights and distances from its foot.
struct TreeHurt {
  Tree tree{};
  vec4 cut[2] = {vec4(0), vec4(0)};   // boughs broken out: which way out of the stem, how far out it begins, half its width (at 1 m out; 50: all of that side), its top (0: none; under 0: nothing broken, only their snow knocked off, up to there)
  // a way through the crown opens as you come: along it (left to right of the cut's way out, or right to left) up to front
  float front[2] = {99, 99}, frontV[2] = {0, 0}, frontS[2] = {1, 1};
  float bendDir = 0, bend = 0, bendT = 99, freq = 1.5f;   // shaken: a swing in metres at the tip, dying away
  float lean = 0;                     // ... and what stays of it
  float shaken = 0, seed = 0;         // the snow gone up to here
  // (Dec 31 2026) who is in its boughs: from the stem, m; which way they push them; how far these have given way (they
  // whip back past their place when let go: under 0), since when nobody has touched them; a vehicle pushes them wider
  vec2 body{0}; float pushDir = 0, press = 0, pressV = 0, touch = 99; bool wide = false;
  std::vector<vec4> stubs;            // (the broken ends: heading, height, length, thickness)
};
/// A vehicle into a tree this frame (game/treefx breaks it): where, how fast, against its stem or through its boughs
struct TreeBump { Tree tree; dvec3 at, v; bool trunk; bool bend = false; };   // (bend: too slow to break them, they give way)
/// m/s: boughs break from here on, below it they bend, hold you and spring back (Dec 31 2026, the user: "always break only
/// if you're going like above 50 otherwise they kinda bend and stop you")
constexpr double BOUGH_BREAK_V = 50 / 3.6;
/// One rock (vegetation.js placeRock): its collider (x, z, r; s the collision size: under 2.6 it is skied over; y + 0.75 s
/// its top) and, for v >= 0, the model and its world matrix (rotation x scale `m`, column-major 3x3, at (x, base, z)) with
/// the terrain plane under it (gx, gz: gradient, gh: height at x, z) for the snow banked at its foot. v = -1: an
/// elongated rock's extra collider.
struct Rock {
  double x, z;
  float y, s, r;
  int8_t v;
  float base, w;       // the model's base height and its width (m)
  float m[9];
  float gx, gz, gh;
};

struct VegetationSettings {
  float nearR = 70, midR = 220, farR = 650;
  float impostorR = 0;      // far forest impostors (vegetation.js's billboard forests) out to this (m), 0: none
  int maxImpostors = 30000;
  int shadowLods = 1;       // (a window's view, the rocks:) LODs that cast into the shadow map
  float castR = 150;        // the trees within this (m) cast into the shadow maps
  float rockR = 230;        // rocks drawn within this (m; crags and outcrops to twice it), quality.js veg.rockR
  float lod3R = 0;          // past this (m) the far trees are drawn with a coarser clustering (0: none)
  int treeCascades = 2;     // shadow cascades the trees cast into (Ultra and up: all four, the far forests' shadows)
};

class Scenery {
public:
  Scenery(gfx::Device& dev, World& world, JobSystem& jobs, AssetManager& assets, const VegetationSettings& vs);
  ~Scenery();
  bool loadVillage(platform::Platform& p, const AssetPaths& paths);
  void update(const dvec3& cam, bool force = false);
  void finish(const dvec3& cam, double farWait = 6);   // (farWait: how many seconds the far slopes' forest may take)  // wait for the cells in range (loading / tests)
  /// view: a room window's view of the world (game/window_view): only the trees and rocks in the renderer's (window-
  /// narrowed) frustum or shading it are drawn, from lists of their own (the forest round a chalet is thousands of
  /// trees, tens of millions of triangles: without this the window's pass cost 60-90 ms of GPU time)
  void submit(Renderer& r, bool trees = true, bool buildings = true, bool view = false);

  /// vegetation.js collide(): the first tree whose trunk (or crown) overlaps a circle of radius r at (x, z).
  /// the record of a tree broken into (made with the first hit), and all of them
  TreeHurt& hurt(const Tree& t);
  const std::vector<TreeHurt>& hurts() const { return hurts_; }
  void updateHurt(double dt);
  /// somebody at `at`, moving with v, is in this tree's boughs without breaking them: they give way, for as long as this is called
  void pressBoughs(const Tree& t, const dvec3& at, const dvec3& v, bool wide);
  /// ... the boughs at (x, z) are broken out already: nothing there to hold you
  bool openAt(const Tree& t, double x, double z) const;
  const Tree* treeAt(double x, double z, double r, bool crown) const;
  /// how far out a tree's boughs are drawn at a skier's height, metres from its stem (`Tree::crown`, where they hold you
  /// off, is not half of it), and every tree whose boughs reach into the circle
  static double boughReach(const Tree& t);
  void boughsAt(double x, double z, double r, std::vector<Tree>& out) const;
  /// ...the first rock (collision size >= minSize: smaller ones are skied over) overlapping it
  const Rock* rockAt(double x, double z, double r, double minSize) const;
  /// vegetation.js onExpressBed / onRailBed: no rock on the railways' formations (set by the game once the transport
  /// is loaded, before any cell is generated; called from the worker threads: read-only)
  using RailBedFn = std::function<bool(double x, double z, double size)>;
  RailBedFn railBed;
  /// The rocks of one 64 m cell as genCell places them (--verify-heights compares them with the JavaScript's)
  static void cellRocks(const World& wd, const RailBedFn& rb, int64_t cx, int64_t cz, std::vector<Rock>& out);
  /// The trees of one 64 m cell as genCell places them (the treeroad check)
  static void cellTrees(const World& wd, int64_t cx, int64_t cz, std::vector<Tree>& out);
  size_t rocksDrawn() const { return rocksDrawn_; }
  const std::vector<Collider>& colliders() const { return colliders_; }
  /// Replaces the static colliders (the resort's, from export_resort.mjs) and indexes them on a 32 m grid.
  void setColliders(std::vector<Collider> c);
  /// Indices of the colliders that can touch a point in the 32 m cell of (x, z) (padded by their reach + 1 m).
  const std::vector<int>* collidersNear(double x, double z) const;
  /// Phase 1 placements (world.json): only when there is no resort data.
  bool hasResort() const { return !colliderGrid_.empty(); }
  size_t treesDrawn() const { return drawn_; }
  /// (Phase 3) moving bodies the player bumps into: parked / traffic cars, the buses, the trains near you (refilled
  /// by the vehicles every frame)
  std::vector<Collider> dynamic;
  /// (Phase 5) inside an interior (prison, hospital, chalet): no tree is in the way
  bool noTrees = false;

  static constexpr double CELL = 64, SPACING = 6.5;
  static constexpr int TREE_LODS = 4;   // all boughs, fewer and wider ones, closed skirts, (far, lod3R) a few skirts
  static constexpr int TREE_KINDS = 5;   // two spruces, a fir, one deep in snow, a young one

private:
  struct Cell { std::vector<Tree> trees; std::vector<Rock> rocks; };
  struct FarTree { float x, y, z, s; uint8_t type; float seed; };
  struct FarCell { std::vector<FarTree> trees; };
  void updateFar(const dvec3& cam);
  void rebuildImpostors(const dvec3& cam, bool now = false);
  std::unordered_map<int64_t, std::shared_ptr<const FarCell>> far_;   // (shared: the far forest is laid out again beside the game)
  // (the far trees in twelve slices round you, each in a near and a far piece, nearest first: only those in view are drawn)
  static constexpr int FAR_PARTS = 24;
  struct FarLaid { std::vector<ImpostorBatch::Inst> inst[FAR_PARTS]; vec3 lo[FAR_PARTS], hi[FAR_PARTS]; dvec3 at{0}; };
  std::future<std::unique_ptr<FarLaid>> farWork_;
  static std::unique_ptr<FarLaid> layImpostors(const std::vector<std::shared_ptr<const FarCell>>& cells, const dvec3& cam, double farR, double impostorR, int most);
  void takeFar(FarLaid& f);
  std::unordered_set<int64_t> farQueued_;
  std::vector<std::pair<int64_t, std::unique_ptr<FarCell>>> farDone_;
  ImpostorBatch impostors_[FAR_PARTS];
  dvec3 impLo_[FAR_PARTS], impHi_[FAR_PARTS];
  dvec3 lastImp_{1e18};
  bool farDirty_ = false;
  // (the cells round you are gone through only when you enter another one or some are still to be planted; the lists are
  // built again at most a few times a second while cells come in)
  int64_t atX_ = INT64_MIN, atZ_ = INT64_MIN, farX_ = INT64_MIN, farZ_ = INT64_MIN;
  bool more_ = true, farMore_ = true;
  std::chrono::steady_clock::time_point builtAt_{}, farBuiltAt_{};
  std::vector<TreeHurt> hurts_;       // (the session's, the latest last)
  std::vector<int> hurtNear_;         // (those drawn broken this frame: the nearest 24)
  InstanceBatch hurtBatch_[TREE_KINDS][TREE_LODS], hurtShadow_[TREE_KINDS][TREE_LODS][4];
  static int64_t key(int64_t cx, int64_t cz) { return (cx << 32) ^ (cz & 0xffffffff); }
  static void genCell(const World& wd, const RailBedFn& rb, int64_t cx, int64_t cz, Cell& out, bool rocks);
  // the trees and rocks round `cam` in their levels of detail, nearest first: laid out beside the game (8-14 ms, every
  // 8 m you moved and several times a second on a fast train, held up the picture), put in place when it is ready
  struct Near;
  void rebuildInstances(const dvec3& cam, bool now);
  void takeNear(Near& n);
  static void layTrees(Near& n, const std::vector<std::shared_ptr<const Cell>>& cells, const VegetationSettings& vs);
  static void layRocks(Near& n, const std::vector<std::shared_ptr<const Cell>>& cells, const VegetationSettings& vs);

  gfx::Device& dev_;
  World& world_;
  JobSystem& jobs_;
  AssetManager& assets_;
  VegetationSettings vs_;
  std::shared_ptr<Model> treeModel_[TREE_KINDS];
  mat4 treeFit_[TREE_KINDS];
  InstanceBatch batches_[TREE_KINDS][TREE_LODS];      // (each frame: the lists below culled to the view frustum)
  InstanceBatch fadeBatch_[TREE_KINDS][TREE_LODS];    // (...those of them inside a LOD fade band: drawn with the dither)
  InstanceBatch shadowBatch_[TREE_KINDS][TREE_LODS][4];   // (...and to the first two shadow cascades' boxes: the only ones trees cast into)
  static constexpr int ROCK_KINDS = 5;
  std::shared_ptr<Model> rockModel_[ROCK_KINDS];
  mat4 rockFit_[ROCK_KINDS];
  MatrixInstanceBatch rockBatch_[ROCK_KINDS][3];   // full mesh (close), 25 %, 8 % (crags and outcrops far off)
  dvec3 rockOrigin_{0};
  // (the lists the batches above were uploaded from, kept for a window's view: culled to its frustum each time)
  std::vector<InstanceBatch::Inst> treeList_[TREE_KINDS][TREE_LODS];
  struct RockInst { MatrixInstanceBatch::Inst i; vec3 c; float r; };   // (c: world centre minus rockOrigin_)
  std::vector<RockInst> rockList_[ROCK_KINDS][3];
  InstanceBatch viewBatch_[TREE_KINDS][TREE_LODS];
  ImpostorBatch viewImp_;   // (a window's view: the trees past viewTreeR() as impostors)
  MatrixInstanceBatch viewRock_[ROCK_KINDS][3];
  // (each frame: the rock lists culled to the view and to the cascades they cast into, as the forest)
  MatrixInstanceBatch rockVis_[ROCK_KINDS][3], rockSh_[ROCK_KINDS][3][2];
  void submitRocks(Renderer& r);
  bool viewInit_ = false;
  void submitView(Renderer& r);
  void submitForest(Renderer& r);
  size_t rocksDrawn_ = 0;
  struct Near {
    dvec3 cam{0}, origin{0};
    std::vector<InstanceBatch::Inst> tree[TREE_KINDS][TREE_LODS];
    std::vector<RockInst> rock[ROCK_KINDS][3];
    std::shared_ptr<Model> rockModel[ROCK_KINDS];
    mat4 rockFit[ROCK_KINDS];
    size_t trees = 0, rocks = 0;
  };
  std::shared_ptr<Near> spare_;                      // (its lists' memory is used again)
  std::future<std::shared_ptr<Near>> nearWork_;
  std::unordered_map<int64_t, std::shared_ptr<const Cell>> cells_;   // (shared: the lists are laid out beside the game)
  std::unordered_set<int64_t> queued_;
  mutable std::mutex m_;
  std::vector<std::pair<int64_t, std::unique_ptr<Cell>>> done_;
  std::shared_ptr<int> alive_;
  dvec3 lastBuild_{1e18};
  bool dirty_ = true;
  size_t drawn_ = 0;

  struct Placed { std::shared_ptr<Model> model; dvec3 pos; mat4 local; float radius; };
  std::vector<Placed> placed_;
  std::vector<Collider> colliders_;
  std::unordered_map<int64_t, std::vector<int>> colliderGrid_;
};

} // namespace sl
