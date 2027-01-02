// The world heightfield: an exact port of src/world/world.js (baseHeight, pads, forest, corridors, crag mask),
// src/world/wolkenspitze.js and src/world/legacypeak.js, plus the terrain cuts exported by
// native/tools/export_world.mjs (piste grading, bowls, the railway's roadbed...) as a sparse 2 m delta grid.
//
// height() is const and thread safe (terrain and vegetation are built on worker threads). meshHeight() /
// groundHeight() are the physics surface (the 2 m triangle grid the near terrain mesh draws) with a small vertex
// cache: main thread only.
#pragma once
#include "core/math.h"
#include "core/noise.h"
#include "world/village.h"
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace sl {
class AssetPaths;
namespace platform { class Platform; }

struct Massif {
  std::string id, name;
  double baseX, baseZ, topX, topZ, h, rFace, rBack, rLeft, rRight;
  double hornBack, hornH, hornR, crown, bowl, apron, foot;
  // derived (world.js constructor loop)
  double fx = 0, fz = 0, faceLen = 0, x = 0, z = 0, hx = 0, hz = 0;
  double kFace = 0, kBack = 0, kLeft = 0, kRight = 0, kHorn = 0, seed = 0, stationSlope = 0;
};

struct Pad { double x, z, r, blend, h; };
enum class CorridorKind : uint8_t { Piste = 0, Race = 1, Lift = 2 };
struct CorridorSeg { double ax, az, bx, bz, w; CorridorKind kind; bool lead = false, field = false; };   // (lead: a race lane down from a platform, laid by addSnowWay: no banks of its own; field: the round place at a lift station)
/// a piece of a groomed lane between a lift and a run (world/lift_lanes.h); half its width at both ends
struct LaneSeg { double ax, az, bx, bz, wa, wb; };
/// A walkable surface above the terrain (a station's deck and stair): world.addSurface's height(x, z) sampled on a
/// grid by export_resort.mjs (int16 cm over `base`; -32768 = not over it).
struct SampledSurface {
  double x0 = 0, z0 = 0, step = 0.25, base = 0;
  int nx = 0, nz = 0;
  std::vector<int16_t> h;
  /// height at (x, z), or NaN where (x, z) is not over it
  double at(double x, double z) const;
};

/// (courses.js) a course's kicker / tabletop / roller as ramps.js makeRamp shapes its walkable surface, analytic: the
/// terrain under it (World::height) plus the feature's profile along it and its side walls across (0.25 m samples left
/// a 2-3 m step at a kicker's lip that you sank into or rode over on air for a cell)
struct RampSurface {
  int type = 0;   // 0 kicker, 1 roller, 2 tabletop
  double x = 0, z = 0, heading = 0, height = 1.6, lip = 0.49, width = 5, length = 0, R = 0, upLen = 0, deckLen = 6;
  bool shaped = false;
  double minx = 0, maxx = 0, minz = 0, maxz = 0;
  /// the profile's height over the terrain at (x, z), or NaN off it
  double over(double x, double z) const;
};

struct CorridorHit { double d = 1e9; CorridorKind kind = CorridorKind::Piste; bool any = false; double dx = 0, dz = 1, lat = 0; bool groomed = false, island = false; double w = 0; };   // (w: half its width here)
/// A stand of trees in the middle of a run, which splits in two round it: a lens half a length L long, half a width B wide.
struct RunIsland { double x, z, dx, dz, L, B, H; };

class World {
public:
  World();
  ~World();
  /// Loads native/data (pads, corridors, crag mask, cuts, the Wolkenspitze trough). Without it the world is the
  /// bare analytic terrain.
  bool load(platform::Platform& p, const AssetPaths& paths);

  double baseHeight(double x, double z, double spacing = 0) const;
  double height(double x, double z, double spacing = 0) const;
  double groomedRise(double x, double z) const;
  /// the snow beside the runs trodden flat round a thing that stands there (signs, benches, huts: they would be buried
  /// in the raised snow); before any height is asked for on the workers
  void treadSnow(double x, double z, double r);
  void planIslands();
  /// The physics surface: world.js meshHeight (2 m grid, same triangulation as the near terrain mesh).
  double meshHeight(double x, double z);
  /// world.js groundHeight: the terrain, or the highest walkable surface not far above yHint
  double groundHeight(double x, double z, double yHint = 1e30);
  /// on foot: with the drawn floors too (a porch, a step, a platform up to 42 cm over yHint)
  double standHeight(double x, double z, double yHint = 1e30);
  void addSurface(SampledSurface s);
  /// a trodden way through the snow, dug and filled to an even slope (from a station to a race's start): its middle
  /// (x, height, z), its half width. Before anything asks for heights there.
  void addSnowWay(const std::vector<dvec3>& p, double half);
  /// how far (x, z) is from the middle of such a way, less its half width (1e9: none within 8 m)
  double snowWayGap(double x, double z) const;
  void addStationFloor(double x, double z, double yaw, double y, const glm::dvec4& pad = glm::dvec4(0));   // (pad: level snow under a chairlift's or button lift's boarding place)
  /// the floors of the gondola cabins people are stepping into or out of (game/lift_crowd.cpp keeps them, every frame):
  /// one walks up onto them through the open doors
  struct CabinFloor { double x, z, c, s, y; };
  std::vector<CabinFloor> cabinFloors;
  void addRamp(RampSurface r);
  vec3 groundNormal(double x, double z, double yHint = 1e30);

  CorridorHit corridorAt(double x, double z) const;
  /// what the groomer leaves there: a run or a lane between a run and a lift. The round places at the lift stations are
  /// not combed, only trodden (fieldAt)
  CorridorHit runAt(double x, double z) const;
  /// metres outside the nearest lane between a lift and a run (inside: < 0; none near: 1e9)
  double laneAt(double x, double z) const;
  /// metres outside a lift station's round place (inside: < 0; none near: 1e9)
  double fieldAt(double x, double z) const;
  void addLane(const std::vector<dvec3>& line);   // (x, z, half its width)
  const std::vector<CorridorSeg>& corridors() const { return corridors_; }
  double padInfluence(double x, double z) const;
  bool nearPad(double x, double z) const;  // vegetation.js nearPad
  double forest(double x, double z, double h, double slope) const;
  /// (Phase 7) world.js addCut({ forest }): the railways' formations thin the forest (no trees on the beds or right
  /// beside them; the forest over the tunnels stays). Each takes (x, z, f) and returns the new density; called from
  /// the scenery's worker threads (must be thread-safe: read-only).
  struct ForestCut { dvec2 bmin, bmax; std::function<double(double, double, double)> fn; };
  std::vector<ForestCut> forestCuts;
  /// scenery.cpp's trees along the pistes: is (x, z) free of roads, car parks and buildings (null: yes)
  std::function<bool(double, double)> groveFree;
  /// how tall a tree may grow at (x, z) under a lift: metres up to the lowest thing that comes by there, less a good
  /// margin; 0 at a tower or a station (null: the lift lanes stay bare)
  std::function<double(double, double)> underLift;
  /// how far (x, z) is from a road's middle or a car park (world/transport.h): the runs' raised snow stops before it
  std::function<double(double, double)> roadGap;
  /// the ploughed snow beside the roads (world/plough_banks.h): its height over the ground, for whoever walks there
  std::function<double(double, double)> bankOver;
  /// the highest drawn floor (a porch, a step, a platform) at (x, z) up to yMax, NaN: none (world/solid_map)
  std::function<double(double x, double z, double yMax)> floorOver;
  /// the exported roads (world/transport.h roadLevel): the level of the road at (x, z) and the distance d to its middle.
  /// height() holds the ground 12 cm under it across the ribbon and its shoulders, so no snow shows through the asphalt
  std::function<bool(double, double, double& d, double& y)> roadLevel;
  std::function<double(double, double, double)> laneLevel;   // (world/ski_bridges.h level: how the snow lies along the runs' last metres at the village)
  std::function<double(double, double, double)> railCut;   // (world/transport.h railCut: the ground over the railway's line cut back)
  std::function<bool(double, double)> overTunnel;   // (over a road tunnel: the mountain stays)
  std::function<bool(double, double, double)> inTunnel;   // (x, z, ground there: nothing grows in a road tunnel or right in its mouth, it would stand on the road with its crown out of the hill)
  double groves(double x, double z, double h, double slope, const CorridorHit& c) const;
  double cragAllow(double x, double z) const;
  double thinned(double x, double z, double f) const;
  double cutDelta(double x, double z) const;
  /// (Phase 3) the World Racing courses' regions as exported (8 m bilinear delta over base + pads), and whether (x, z)
  /// is inside one (their forest density replaces the analytic one there)
  double regionDelta(double x, double z) const;
  bool inRegion(double x, double z) const;
  /// world.roadSurface (roads.js): (x, z, drawn terrain height, yHint) -> the road's surface or NaN. Replaces the
  /// terrain where it applies, like the JS (a road in a tunnel lies under the mountain).
  std::function<double(double, double, double, double)> roadSurface;
  /// Walkable decks given as functions (the railways' track beds, the Legacy Express's viaducts): NaN off them; taken
  /// like a sampled surface (above the ground, not far above yHint: `reach`, a high step).
  void addDeck(std::function<double(double, double)> f, double reach = 0.6) { decks_.push_back({std::move(f), reach}); }
  /// the snow of a ski bridge at (x, z), NaN elsewhere (world/ski_bridges)
  std::function<double(double, double)> overLine;
  /// what one skis on along a run: height(), on a ski bridge its snow instead of the cutting below
  double pisteHeight(double x, double z) const { if (overLine) { const double d = overLine(x, z); if (!std::isnan(d)) return d; } return height(x, z); }

  /// (Nov 2026) the native game's own village (world/village.h): its relief is part of height()
  Village& village() { return village_; }
  const Village& village() const { return village_; }
  /// the relief on / off (--verify-heights compares the JS terrain without it); drops the mesh height cache
  void setVillageRelief(bool on);
  /// The C++ version's own additions to the ground and the woods (the snow's levels along the runs, the runs split round
  /// trees, the ground met by the roads, the belts of trees along the lanes): off only while --verify-heights compares
  /// the exported mountains with their source.
  bool ownLayers = true;
  bool levelRuns = true;   // (set before load: the runs levelled across, tools/pistes/level.py; --verify-heights goes without)
  /// the race courses' lanes (native/data/races.json): off gives the exported bands back (--verify-heights)
  void raceLanes(bool on);

  const std::vector<Massif>& massifs() const { return massifs_; }
  const std::vector<Pad>& pads() const { return pads_; }
  bool hasData() const { return loaded_; }

  static constexpr double VILLAGE_R = 230;
  static constexpr int SEED = 7331;

private:
  double wolkenspitzeHeight(double x, double z, double h, double spacing) const;
  double legacyPeakHeight(double x, double z, double h, double spacing) const;
  void addCorridor(const CorridorSeg& s);

  Simplex N_, N2_;
  std::vector<Massif> massifs_;
  double shoulderH_ = 0;
  bool shoulderLock_ = false;
  bool steppedRock_ = false;   // (only while the shoulder's height is taken: world.js's old rock, in steps from cell to cell)

  std::vector<Pad> pads_;
  std::unordered_map<int64_t, std::vector<int>> padGrid_;       // 256 m cells
  std::vector<CorridorSeg> corridors_;
  std::vector<double> raceW_;   // (the race pieces' other half widths, in their order: raceLanes swaps them in and out)
  bool lanes_ = false;
  std::vector<RunIsland> islands_;
  std::unordered_map<int64_t, std::vector<int>> islandGrid_;   // 64 m cells
  std::unordered_map<int64_t, std::vector<int>> corridorGrid_;  // 64 m cells
  std::unordered_map<int64_t, std::vector<int>> fieldGrid_, laneGrid_;   // (64 m cells: the lift stations' round places, the lanes from them to the runs)
  std::vector<LaneSeg> laneSegs_;
  CorridorHit nearestRun(double x, double z, bool combed) const;

  struct Dem { double x0 = 0, z0 = 0, cell = 32; int nx = 0, nz = 0; std::vector<uint16_t> v; } dem_;   // (decimetres)
  struct Relief { double x0 = 0, cell = 16; int n = 0; std::vector<int16_t> v; std::vector<uint8_t> w; } relief_;   // (decimetres; how much they count, 0.25 m steps from the ground that stays)
  double demHeight(double x, double z, double spacing) const;
  double reliefWeight(double x, double z) const;
  double reliefHeight(double x, double z, double spacing) const;
  /// (the user, of a photo of the Alps: "that's how mountains should look") the mountains wherever nothing stands and nobody
  /// skis: broad snowy massifs with long ridges, ribs and gullies (tools/massif: a 16 m grid of the middle, a 32 m grid of
  /// the whole world), over whatever the exported world has there. `w`: how much of them counts (0 on the ground that stays)
  struct Range { double x0 = 0, cell = 16; int n = 0; std::vector<uint16_t> v; };   // (height + 3000 m in 1/8 m, metres from the ground that stays)
  Range rangeNear_, rangeFar_;
  bool loadRange(platform::Platform& p, const AssetPaths& paths, const char* file, double x0, double cell, Range& out);
  double rangeWeight(double x, double z) const;
  double rangeHeight(double x, double z, double spacing) const;
  struct Crag { double x0 = 0, z0 = 0, cell = 10; int nx = 0, nz = 0; std::vector<float> d; } crag_;
  struct CutTile { float scale = 1; std::vector<int16_t> v; };
  struct RegTile { float scale; std::vector<int16_t> v; std::vector<uint8_t> f; };
  int regCell_ = 8, regTile_ = 32;
  std::unordered_map<int64_t, RegTile> regs_;
  struct Deck { std::function<double(double, double)> f; double reach; };
  std::vector<Deck> decks_;
  int cutCell_ = 2, cutTile_ = 32;
  std::unordered_map<int64_t, CutTile> cuts_;

  struct Trough;
  std::unique_ptr<Trough> trough_;
  struct Peak;
  std::unique_ptr<Peak> peak_;

  std::vector<SampledSurface> surfaces_;
  std::vector<RampSurface> ramps_;
  std::unordered_map<int64_t, std::vector<int>> rampGrid_;      // 64 m cells
  std::unordered_map<int64_t, std::vector<int>> surfGrid_;      // 64 m cells

  /// a gondola's end station (world/gondola_station.h): the ground levelled under its hall and brought up to the platform
  /// as a ramp at its back, so that one walks from the snow onto the deck
  struct StationFloor { double x, z, c, s, y; glm::dvec4 pad{0}; };   // (pad: a level piece x0, x1, z0, z1 in its own frame; all 0: a gondola's hall)
  std::vector<StationFloor> stationFloors_;
  struct WaySeg { dvec3 a, b; double half; };
  std::vector<WaySeg> waySegs_;
  std::unordered_map<int64_t, std::vector<int>> wayGrid_;   // (16 m cells, each with the segments within 8 m of it)
  bool wayAt(double x, double z, double& gap, double& y) const;
  std::unordered_map<int64_t, std::vector<int>> stationGrid_;   // (64 m cells)
  double stationGround(double x, double z, double h) const;

  struct VCache { int64_t key; double h; };
  std::unordered_map<int64_t, std::vector<dvec3>> trodden_;   // (x, z, r by 16 m cell)
  std::vector<VCache> vcache_;
  bool loaded_ = false;
  Village village_;
};

} // namespace sl
