// Button lifts (Tellerlifte): a low rope over slim poles, on it spring drums with a stick and a round seat plate. You
// take the next free plate at the bottom, put it between your legs and are pulled up standing on your skis; at the top
// you let go, the stick springs back up to the rope and you ski down the short run beside it (user, Dec 25 2026). Laid
// out by src/world/draglifts.js.
#pragma once
#include "world/drag_gear.h"
#include "core/math.h"
#include "engine/renderer.h"
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json_fwd.hpp>

namespace sl {
class World;
class AssetManager;
class Player;

class DragLifts {
public:
  static constexpr double OUTLET = draggear::OUTLET, STICK = draggear::STICK, HOOK = draggear::HOOK;
  static constexpr double SPEED = 2.6, R = 1.2, ROPE = draggear::ROPE, GAP = 11.5, BACK = draggear::BACK;   // (BACK: how far you trail your drum)
  enum Who : uint8_t { Free, Kept, Skier, You };
  struct Hanger { double s = 0, ext = 0, swing = 0; Who who = Free; dvec3 seat{0}; bool sat = false; int at = 0; };   // (seat: its plate from the rider's feet, as the body stands)
  struct Tower { double u, ground; };
  struct Line {
    std::string name;
    int run = -1;            // its run (index in the layout's pistes)
    dvec2 b{0}, t{0}, dir{0, 1}, side{1, 0};
    double L = 1, yaw = 0, by = 0, ty = 0;
    std::vector<Hanger> h;
    std::vector<Tower> towers;
    std::vector<dvec2> rope; // (u, y) along the up side
    std::shared_ptr<Model> cables;
    bool near = false;
    double loop() const { return 2 * L + 2 * PI * R; }
    double ropeY(double u) const;
    /// where on the snow the skier stands who hangs on a drum at loop place s, and where one waits for the next plate
    dvec2 track(double u, double off = 0) const { return b + dir * u + side * (R + off); }
    dvec2 load() const { return track(LOAD); }
    static constexpr double LOAD = 1.0, OFF = 4.0;   // (loaded at u = LOAD, let go OFF m before the top wheel)
  };
  struct Tow { dvec3 pos{0}; double heading = 0, k = 0; bool top = false; };

  bool load(gfx::Device& dev, const nlohmann::json& drags, World& world, AssetManager& assets);
  void update(double dt, const dvec3& viewer);
  void submit(Renderer& r, const dvec3& viewer);
  std::vector<Line>& lines() { return lines_; }

  /// the free plate now coming past line l's loading spot, or -1
  int nextFree(size_t l) const;
  /// s until the next free plate is there
  double wait(size_t l) const;
  void take(size_t l, int i, Who who) { lines_[l].h[size_t(i)].who = who; }
  void release(size_t l, int i) { lines_[l].h[size_t(i)].who = Free; lines_[l].h[size_t(i)].sat = false; }
  /// where the rider of plate i has it (player/skier_rig plateSpot), from their feet; and yours
  void seat(size_t l, int i, const dvec3& off) { Hanger& h = lines_[l].h[size_t(i)]; h.seat = h.sat ? h.seat + (off - h.seat) * 0.5 : off; h.sat = true; h.at = 0; }
  void seatMine(const dvec3& plate) { if (pulled()) { Hanger& h = lines_[size_t(mine_)].h[size_t(hang_)]; h.seat = plate - tow(size_t(mine_), hang_).pos; h.sat = true; h.at = 1; } }
  Tow tow(size_t l, int i) const;
  /// a free drum somewhere on its way up that nobody near `eye` would see being taken (skiers already on their way), -1: none
  int freeOnTheWay(size_t l, const dvec3& eye, double r) const;

  // ---- the player
  int nearest(const dvec3& p, double r) const;                 // the line whose loading spot is within r m
  void start(size_t l, Player& p);                             // slide to the loading spot, take the next free plate
  void step(double dt, Player& p);                             // one simulation tick in place of the player's own
  bool active() const { return mine_ >= 0; }
  bool pulled() const { return mine_ >= 0 && hang_ >= 0; }
  double myWait() const { return mine_ >= 0 && hang_ < 0 ? wait(size_t(mine_)) : 0; }
  void letGo(Player& p);
  void stop();                                                 // (knocked over, arrested, teleported)
  const std::vector<glm::dvec4>& poles() const { return poles_; }   // (x, z, r, top): the towers and huts as obstacles

private:
  dvec3 drum(const Line& l, double s, dvec2& way) const;
  World* world_ = nullptr;
  std::vector<Line> lines_;
  std::shared_ptr<Model> tower_, drive_, return_, box_, plate_, string_;
  std::vector<glm::dvec4> poles_;
  int mine_ = -1, hang_ = -1;
  double speed_ = 0, joined_ = 0;
  dvec3 from_{0};
};

} // namespace sl
