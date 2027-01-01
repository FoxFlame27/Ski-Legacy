// The railways' track swept along their centre lines (Phase 3): the Wolkenspitzbahn (railtrack.js buildTrack: a
// metre-gauge single track with its passing loop, ballast in the open, a concrete slab in the tunnels) and the Legacy
// Express (expresstrack.js: double track, a ballast prism of both tracks, slabs on the viaducts and in the tubes, the
// tubes' lining). Their cross-sections and heights are railtrack.js / expresstrack.js's (and match the walkable decks
// railroute.js / expressroute.js give the player); the viaducts, portals, stations, the Wolkenspitzbahn's tube linings
// and tunnel lamps are captured from the game's own builders (transport.json). Built in 250 m chunks at load, drawn by
// distance; the sleepers are instanced round the camera.
#pragma once
#include "core/math.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include <future>
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
class Transport;
class AssetManager;
class AssetPaths;
struct Line;
struct Span;
class RailBend;
namespace platform { class Platform; }

/// a tunnel's mouth: on the line's middle at the portal's plane, top of the rail; (fx, fz) points out of the tunnel
struct TunnelMouth { dvec3 p; double fx, fz; bool express; double rise = 0, s = 0; bool low = false; };   // (rise: metres up per metre out of it; s: along the line; low: under a flat roof, world/ski_bridges)
std::vector<TunnelMouth> tunnelMouths(const Line& L, const std::vector<Span>& tunnels, bool express);

class RailSweep {
public:
  /// the sleepers' spacing, the crest of the stone between them (metres over / under the rails' top)
  static constexpr double SLEEPER_GAP = 0.65, SLEEPER_R = 320, BED_TOP = -0.205, RAIL_H = 0.15;
  /// what the close-up track needs (world/track_near.cpp); before build
  void initNear(gfx::Device& dev, const Transport& t, AssetManager& assets, const platform::Platform& plat, const AssetPaths& paths);
  void build(gfx::Device& dev, const Transport& t);
  /// the roads' guardrails (bus.js Guardrails: a galvanised W-beam on posts along busRoads.rails), swept per 256 m cell
  void buildGuardrails(gfx::Device& dev, const Transport& t, const class World& world);
  /// the Wolkenspitzbahn's platforms (world/platforms.cpp)
  void buildPlatforms(gfx::Device& dev, const Transport& t);
  /// its tunnels' lamps and cable tray (world/tunnel_lamps.cpp)
  void buildTunnelLamps(gfx::Device& dev, const Transport& t);
  /// the stone entrances of both railways' tunnels (world/tunnel_portals.cpp)
  void buildPortals(const Transport& t, AssetManager& assets);
  void submit(Renderer& r, const dvec3& cam);
  /// (world/guardrails.cpp) once a frame: the sections broken through (Guardrail::offUntil past now) hidden, those the cars
  /// have run into drawn as they stand now, bent
  void guardrails(const Transport& t, double now);
  const RailBend* bend = nullptr;   // how far they are out of line (game/drive)
  /// (breakables.js breakRail) one drawn 4 m section (railSegs[seg]) as a model of its own round `origin` (its middle):
  /// the bent beam that flies off when it is broken through
  std::shared_ptr<Model> sectionModel(const Transport& t, int seg, dvec3& origin) const;
  size_t chunkCount() const { return chunks_.size(); }

private:
  const platform::Platform* plat_ = nullptr;   // (initNear: where the maps are read from)
  const AssetPaths* paths_ = nullptr;
  struct Plat { std::shared_ptr<Model> body; dvec3 origin{0}, bmin{0}, bmax{0}; };
  std::vector<Plat> plats_, tubes_;
  void submitTunnelLamps(Renderer& r, const dvec3& cam);
  struct Portal { std::shared_ptr<Model> model; dvec3 at{0}; mat4 turn{1}; dvec3 bmin{0}, bmax{0}; };
  std::vector<Portal> portals_;
  void submitPortals(Renderer& r, const dvec3& cam);
  void submitPlatforms(Renderer& r, const dvec3& cam);
  struct Chunk { std::shared_ptr<Model> bed, slab, detail, lining; dvec3 origin; dvec3 bmin, bmax; };
  struct Sleeper { dvec3 p; double yaw, pitch; bool concrete; float snow; };
  // ---- the track from close by (world/track_near.cpp): one way = one bed (the Express's two tracks lie on one)
  struct Way { const Line* line = nullptr; const std::vector<Span>*tunnels = nullptr, *bridges = nullptr, *roofs = nullptr; std::vector<Span> stops;
    const Transport* t = nullptr; double to = 0, seed = 0; bool loop = false; };
  /// a piece's shape as it is worked out beside the game (0.4 s of work when a train sets off: it held up the picture)
  struct NearShape { Geo bed, top, body; dvec3 origin{0}; };
  struct NearPiece { std::shared_ptr<Model> model; dvec3 origin{0}, bmin{0}, bmax{0}; bool made = false; int64_t used = 0; std::future<NearShape> work; };
  struct Tie { std::shared_ptr<Model> model; MatrixInstanceBatch ring[4]; };
  double snowCover(const Way& w, double s) const;
  double roofed(const Way& w, double s) const;
  double bedHeight(const Way& w, double s, double u, bool mid, double c, double& snow) const;
  NearShape nearShape(const Way& w, int k) const;
  void farBed(Geo& g, const Way& w, double a, double b, const dvec3& o) const;
  void submitNear(Renderer& r, const dvec3& cam);
  std::vector<Way> ways_;
  std::unordered_map<int64_t, NearPiece> near_;
  Tie ties_[4];
  Material bedMat_, steel_, rust_;
  dvec3 tieCam_{1e18}, tieFar_{1e18}, tieOrigin_[2]{dvec3(0), dvec3(0)};
  int64_t frame_ = 0;
  // (world/guardrails.cpp) ~200 m of guard rail as one model; full: with every section, model: without the ones that are gone
  // or bent, the same buffers with holes in them (nothing is built anew when a car hits a rail)
  struct RailCell { std::vector<int> segs; std::shared_ptr<Model> full, model; dvec3 origin{0}, bmin{0}, bmax{0}; };
  struct BentRail { std::shared_ptr<Model> model; dvec3 origin{0}, bmin{0}, bmax{0}; uint32_t rev = 0; bool seen = false; };
  void buildRailCell(const Transport& t, RailCell& c);
  void holesInCell(RailCell& c) const;
  void submitGuardrails(Renderer& r, const dvec3& cam);
  std::vector<RailCell> rails_;
  std::vector<int> railCell_;                    // per drawn section: its cell
  std::vector<uint8_t> railOff_, railWas_;
  std::unordered_map<int, BentRail> bentRails_;  // by the Guardrail's index
  std::vector<std::shared_ptr<Model>> spareBent_;   // (of mended ones, for the next)
  std::vector<Chunk> chunks_;
  std::vector<Sleeper> sleeperSpots_;            // every sleeper of both lines (positions only)
  std::vector<std::vector<int>> sleeperCells_;   // 128 m grid -> indices
  std::unordered_map<int64_t, int> cellIndex_;
  gfx::Device* dev_ = nullptr;
};

} // namespace sl
