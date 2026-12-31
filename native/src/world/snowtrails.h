// Snow trails (native): what moves over the snow leaves its mark in the renderer's trail map (a camera-following
// toroidal height map the terrain shader reads for its normals, parallax, compressed snow and groove shadows):
//  - your skis: two parallel grooves that follow every carve (deeper on the edge, a wide scraped fan when you skid
//    or plough, a crater where you land, a sitzmark where you fall), boots: alternating prints with tread and a lip
//  - the snowmobiles' cleated track and skis, cars' tyres, the resort's skiers and walkers
//  - spray: snow thrown up off the edges in a carve, a hockey stop's fan, the snowmobile's rooster tail, powder on
//    a landing; soft lit particles, the thrown snow settles as small mounds
// Everything fades over minutes (sooner in a snowfall): the renderer does that on the GPU.
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <unordered_map>
#include <vector>

namespace sl {
class Player;
class World;

class SnowTrails {
public:
  void init(float sprayScale) { spray_ = sprayScale; }
  /// per frame, before Renderer::endFrame: you (skis, boots, falls)
  void player(const Player& p);
  /// ... on skis: where the two skis are drawn this frame and the way each points: that is what they scrape over
  void skis(const dvec3& left, const dvec3& leftDir, const dvec3& right, const dvec3& rightDir) { skis_ = {true, {left, right}, {leftDir, rightDir}}; }
  /// ... on foot: where your two boots are this frame (their ankles, player/skier_rig): each prints where it is set down
  void feet(const dvec3& left, const dvec3& right, double yaw, double ankle, bool skiBoots) { feet_ = {true, {left, right}, yaw, ankle, skiBoots}; }
  /// how soft the snow is at (x, z): 1 deep and loose, ~0.12 a groomed run, < 0 none there (a cleared road)
  static float softness(const World& w, double x, double z);
  /// a vehicle on the snow this frame: kind 0 car / truck (four tyres), 1 snowmobile
  void vehicle(int id, const dvec3& pos, double yaw, int kind);
  /// another skier with a rig state of its own (a race's AI racers: snowfx.js skierFX for the nearest of the field):
  /// the same grooves and spray as your skis
  void skier(int id, const dvec3& pos, const dvec3& vel, double heading, double edge, double sideslip, double lean, double speed, bool grounded);
  /// another person (townsfolk, the resort's skiers): their motion decides skis or boots
  void npc(int id, const dvec3& pos, bool skis);
  /// stamps and spray into the renderer (focus: where the trail map is centred, usually you)
  void update(double dt, Renderer& r, const dvec3& focus, const World* world);
  /// a cloud of snow thrown up somewhere (a tree hit, a machine's plough)
  // (off a shaken tree: a veil of fine dust and grains with no body of its own, `wide` metres across)
  void sift(const dvec3& at, const dvec3& vel, int n, float wide);
  void burst(const dvec3& at, const dvec3& vel, int n, float size, float speed, float up, float low = 0) { emitSpray(at, vel, n, size, speed, up, low); }

private:
  struct Track {   // one ski / foot / tyre line
    dvec2 last{1e18};
    double along = 0;
    bool on = false;
    dvec2 dir{0, 1};   // (a ski: the way it pointed)
    double sweep = 0;  // (a ski: how far it has slid sideways: the scratches run on)
    double ang = 0;    // (a ski: its angle to the way it goes, evened out over a foot or two: the legs' little twitches are no skid)
    float seed = 0;
  };
  struct Mover {
    dvec3 pos{0}, prev{0};
    double yaw = 0, stepAcc = 0, seen = 0;
    int foot = 0;
    Track t[4];
    bool init = false, fresh = false, npcSkis = false;
    double turn = 0;                // (a skiing bot: how fast it turns, smoothed)
  };
  void stepNpc(Mover& m, double dt);
  struct Skis { bool on = false; dvec3 at[2], dir[2]; } skis_;
  struct SkiIn { dvec3 pos, vel; double heading, edge, plow, sideslip, lean, speed; const Skis* drawn = nullptr; };
  void skiSweep(Track& t, const dvec2& p, const dvec2& f, float strength);
  void skiMarks(Mover& m, const SkiIn& P);
  struct Spark { dvec3 p, v; float life, age, size, rot, alpha; float kind = 0, seed = 0, grow = 2.2f; };   // kind 0: powder, 1: a thrown clump
  void groove(Track& t, const dvec2& p, float halfWidth, float strength, float widen, uint8_t kind, float segLen = 0.22f);
  void footprint(const dvec2& p, double yaw, float soft, bool left, bool skiBoot, float scale = 1);
  void kickUp(const dvec3& at, const dvec2& f, const dvec3& v, float soft, float k);   // (what a step throws: clods and glitter)
  struct Feet { bool on = false; dvec3 p[2]; double yaw = 0, ankle = 0.1; bool skiBoots = false; } feet_;
  struct FootOn { bool down = false; dvec3 at{0}, was{0}; double low = 1e9; } foot_[2];
  const World* world_ = nullptr;
  /// the sheet of snow an edge throws: along the whole ski and the way covered since the last frame, out and up, with
  /// ice glittering in it. out: the side it flies to, k 0..1 how hard
  void curtain(const dvec3& from, const dvec3& to, const dvec3& vel, const dvec2& f, const dvec3& out, float k, bool far);
  void emitSpray(const dvec3& at, const dvec3& vel, int n, float size, float speed, float up, float low = 0);

  std::vector<TrailStamp> pending_;
  std::unordered_map<int, Mover> movers_;
  Mover you_;
  std::vector<Spark> sparks_;
  float spray_ = 1;
  double time_ = 0;
  bool wasAir_ = false;
  double fallT_ = -1;
  dvec3 focus_{0};
  uint32_t seed_ = 12345;
  float rnd() { seed_ = seed_ * 1664525u + 1013904223u; return float(seed_ >> 8) / float(1u << 24); }
  float grain() { const float a = rnd(); return 0.0035f + 0.006f * a * a + (rnd() < 0.05f ? 0.007f : 0.f); }   // (a thrown grain of snow, m: a few millimetres, now and then a crumb)
  // this frame's inputs (decoupled from the engine headers)
  struct PlayerIn { dvec3 pos, vel; double heading; int mode; bool air, skis; double edge, plow, sideslip, lean, speed; } pin_{};
  bool havePlayer_ = false;
};

} // namespace sl
