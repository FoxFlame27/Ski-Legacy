// The railways' track swept along their centre lines (Phase 3): the Wolkenspitzbahn (railtrack.js buildTrack: a
// metre-gauge single track with its passing loop, ballast in the open, a concrete slab in the tunnels) and the Legacy
// Express (expresstrack.js: double track, a ballast prism of both tracks, slabs on the viaducts and in the tubes, the
// tubes' lining). Their cross-sections and heights are railtrack.js / expresstrack.js's (and match the walkable decks
// railroute.js / expressroute.js give the player); the viaducts, portals, stations, the Wolkenspitzbahn's tube linings
// and tunnel lamps are captured from the game's own builders (transport.json). Built in 250 m chunks at load, drawn by
// distance; the sleepers are instanced round the camera.
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <memory>
#include <unordered_map>
#include <vector>

namespace sl {
class Transport;

class RailSweep {
public:
  void build(gfx::Device& dev, const Transport& t);
  /// the roads' guardrails (bus.js Guardrails: a galvanised W-beam on posts along busRoads.rails), swept per 256 m cell
  void buildGuardrails(gfx::Device& dev, const Transport& t, const class World& world);
  /// the Wolkenspitzbahn's platforms (world/platforms.cpp)
  void buildPlatforms(gfx::Device& dev, const Transport& t);
  /// its tunnels' lamps and cable tray (world/tunnel_lamps.cpp)
  void buildTunnelLamps(gfx::Device& dev, const Transport& t);
  void submit(Renderer& r, const dvec3& cam);
  /// (world/breakables.js) the sections of the rail lines broken through (Guardrail::offUntil past now: back) hidden
  void railsOff(const Transport& t, double now);
  /// (breakables.js breakRail) one drawn 4 m section (railSegs[seg]) as a model of its own round `origin` (its middle):
  /// the bent beam that flies off when it is broken through
  std::shared_ptr<Model> sectionModel(const Transport& t, int seg, dvec3& origin) const;
  size_t chunkCount() const { return chunks_.size(); }

private:
  struct Plat { std::shared_ptr<Model> body, fine; dvec3 origin{0}, bmin{0}, bmax{0}; };
  std::vector<Plat> plats_, tubes_;
  void submitTunnelLamps(Renderer& r, const dvec3& cam);
  void submitPlatforms(Renderer& r, const dvec3& cam);
  struct Chunk { std::shared_ptr<Model> bed, detail, lining; dvec3 origin; dvec3 bmin, bmax; };
  struct Sleeper { dvec3 p; double yaw, pitch; };
  struct RailCell { std::vector<int> segs; std::shared_ptr<Model> model; dvec3 origin{0}, bmin{0}, bmax{0}; };
  void buildRailCell(const Transport& t, RailCell& c);
  std::vector<RailCell> rails_;
  std::vector<uint8_t> railOff_;
  void rebuildSleepers(const dvec3& cam);
  std::vector<Chunk> chunks_;
  std::vector<Sleeper> sleeperSpots_;            // every sleeper of both lines (positions only)
  std::vector<std::vector<int>> sleeperCells_;   // 128 m grid -> indices
  std::unordered_map<int64_t, int> cellIndex_;
  std::shared_ptr<Model> sleeper_;
  MatrixInstanceBatch sleepers_;
  dvec3 sleeperOrigin_{0}, lastCam_{1e18};
  gfx::Device* dev_ = nullptr;
};

} // namespace sl
