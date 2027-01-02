// The race courses as they stand on the mountains (user, Dec 30 2026: "the pistes are outdated ... make the races closer
// to the train station, sometimes you don't even know where the race is, you can't find it"): at every station a race
// office with the course's board, a trodden way with a flagged gate and posts up to the start hall; down the course real
// gates (panels between poles that give when somebody brushes them), blue lines sprayed on the snow and an icy line
// between the gates, nets only where a bend or a drop needs them; at the end the finish arena with its stands.
// The plan (native/data/races.json: lanes.py, ways.py) is read before the world's ground is asked for.
#pragma once
#include "player/fans_rig.h"
#include "core/math.h"
#include "engine/renderer.h"
#include "world/scenery.h"
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace sl {
class World;
class AssetManager;
class People;
struct PlayData;
class FanKit;
struct Course;
struct FontSet;

class RaceCourses {
public:
  /// a station's race office: its course, and the courses without a station that start by shuttle from here
  struct Office { dvec3 at{0}; double yaw = 0; std::string course; std::vector<std::string> far; };

  bool plan(const nlohmann::json& races);
  /// the start halls', offices' and arenas' level places, the trodden ways, no trees on any of them
  void layGround(World& world);
  bool keepsFree(double x, double z) const;
  void build(gfx::Device& dev, AssetManager& assets, World& world, const PlayData& data, const FontSet& fonts, const std::vector<std::shared_ptr<FanKit>>& kits);
  void addColliders(std::vector<Collider>& all) const { all.insert(all.end(), cols_.begin(), cols_.end()); }
  void update(double dt, const dvec3& cam);
  /// (Jan 2 2027) who is on the course right now, for the people at the side to watch and cheer at: where, how fast
  void passing(const dvec3& p, double v) { if (v > 2) movers_.push_back(glm::dvec4(p, v)); }
  void mood(double h) { mood_ = std::max(mood_, h); }   // (how much there is to cheer about anyway: the podium)
  void submit(Renderer& r, const dvec3& cam, float night);
  /// marshals at the start, spectators along the fences (the nearest ones, walking about in full detail)
  void addPeople(People& people, const dvec3& cam) const;

  const std::vector<Office>& offices() const { return offices_; }
  const Office* officeOf(const std::string& course) const;
  /// the start hall's places: the front row at the wands, the second row in the gaps behind (s before the line, lateral)
  static std::vector<dvec2> grid(size_t n);
  /// a net, a tunnel's wall or a bridge's railing at the lane's side (0 left: lateral < 0, 1 right) there
  bool fenced(const Course& c, int side, double s) const;
  /// a racer passes gate g at `lat` with v m/s: a pole brushed gives way and swings back
  void brush(const Course& c, size_t g, double lat, double v);
  /// the race being run ("": none). The three ski bus races are run on public runs: gates and blue lines stand there only
  /// meanwhile (Dec 30 2026, the user: "it should be very clear where the piste is"); no nets of their own
  void show(const std::string& id) { if (id != shown_) { shown_ = id; mapAt_ = dvec2(1e18); } }
  /// the wands of the start gates: open 0 shut .. 1
  void wands(const Course& c, bool open);

private:
  struct Rect { double x, z, c, s, a0, a1, b0, b1, soft; double out(double px, double pz) const; };
  struct Gate { dvec3 p[2]; double yaw[2] = {0, 0}; dvec3 fwd{0, 0, 1}; float bend[2] = {0, 0}, rate[2] = {0, 0}; double lat[2] = {0, 0}, s = 0; bool blue = false, single = false; };
  struct Piece { std::shared_ptr<Model> m; dvec3 at{0}; mat4 rot{1}; float rad = 6, far = 700, shadow = 110; };
  struct Lamp { dvec3 at; vec3 color; float range; };
  struct Fan { dvec3 at; float yaw, phase, rate, size; int look; };
  struct Chunk { double s0 = 0, s1 = 0; dvec3 at{0}; double rad = 80; std::vector<Piece> parts; bool built = false; };
  struct Site {
    std::string id;
    const Course* c = nullptr;
    bool hall = false;                    // (a ski bus's race: an inflatable arch at both ends instead)
    dvec3 start{0}, finish{0};
    double startYaw = 0, finishYaw = 0;   // the way down there
    int stands = 1;                       // the lateral side of the finish's stands
    std::vector<dvec3> way, lead;   // (the path from the station; the lane from the start beside the platform into the old line)
    int office = -1;
    std::vector<float> dye[2], ice;       // laterals every sample of the line (|v| > 900: none)
    std::vector<uint8_t> net[2];          // 0 none, 1 a B-net, 2 a high A-net
    std::vector<Gate> gates;
    std::vector<Chunk> chunks;
    std::vector<Fan> fans;
    dvec2 bmin{0}, bmax{0};
    double open = 0, openTo = 0;
  };
  std::vector<Site> sites_;
  std::vector<Office> offices_;
  std::vector<Rect> free_;
  std::vector<Piece> pieces_;
  std::vector<Lamp> lamps_;
  std::vector<Collider> cols_;
  World* world_ = nullptr;
  gfx::Device* dev_ = nullptr;
  double now_ = 0;
  // the nearest spectators: living people, each with his own way of standing and cheering (player/fans_rig.h Watcher); the
  // others further off are the caught moments of bakeCrowd
  struct Live { const Fan* f = nullptr; Watcher w; std::shared_ptr<Model> m[3]; Pose pose; double d = 0; bool keep = false; };
  std::vector<std::unique_ptr<Live>> live_;
  std::vector<std::shared_ptr<FanKit>> kits_;   // (of every four looks)
  std::vector<vec3> dyeOf_;                     // (of every look: the jacket's colour)
  std::vector<glm::dvec4> movers_, moversWas_;
  double liveDt_ = 0, mood_ = 0, moodWas_ = 0;
  void submitLive(Renderer& r, const dvec3& cam, const Site& s);
  // shared looks
  gfx::Texture sponsors_, flags_, mesh_, highMesh_;
  std::shared_ptr<Model> pair_[2], pairFar_[2], pole_[2], poleFar_[2], wand_, cushion_[3];
  MatrixInstanceBatch batch_[8];
  std::vector<std::shared_ptr<Model>> crowd_[2];        // [level of detail][look * STEPS + phase; the last of each look stands calmly]
  std::vector<std::unique_ptr<MatrixInstanceBatch>> crowdBatch_[2];
  std::vector<std::vector<MatrixInstanceBatch::Inst>> crowdInst_[2];
  // the dye and the ice on the snow, painted round the camera (Renderer::RaceMap)
  gfx::Texture map_;
  std::vector<uint8_t> px_;
  dvec2 mapAt_{1e18};
  bool mapOn_ = false;
  std::string shown_;
  bool set(const Site& s) const { return s.hall || s.id == shown_; }

  const Site* site(const Course& c) const;
  Site* site(const Course& c) { return const_cast<Site*>(static_cast<const RaceCourses*>(this)->site(c)); }
  void put(const std::shared_ptr<Model>& m, const dvec3& at, double yaw, float far, float shadow = 110);
  void box(const dvec3& o, double yaw, double x0, double x1, double z0, double z1, double top, bool soft = false);
  void looks(const FontSet& fonts);
  void bakeCrowd(const std::vector<std::shared_ptr<FanKit>>& kits);
  void lines(Site& s);
  void nets(Site& s);
  void startArea(Site& s, AssetManager& assets, const FontSet& fonts);
  void officeArea(Site& s, AssetManager& assets, const FontSet& fonts, const PlayData& data);
  void finishArea(Site& s, AssetManager& assets, const FontSet& fonts);
  void arches(Site& s, const FontSet& fonts);
  void buildChunk(Site& s, Chunk& c);
  void paint(const dvec3& cam);
  static constexpr int PHASES = 3, ACTS = 4, STEPS = PHASES + 1;
};

} // namespace sl
