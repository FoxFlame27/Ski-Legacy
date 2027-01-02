// The village's shops you can walk into (Dec 31 2026, the user: "make it so you can enter all those shops with nice
// interior if you're anyway making the interior"): the bakery, the café, the Stube, the fashion and sports shops, the
// lift hall, the bus station. The room stands where it is: right behind the shop's own windows (world/house_windows Room),
// so you look out at the real street and are seen from it.
//   in, out    E at the door, behind the short fade
//   the room   from the street its light copy is drawn (village/<shop>_lit, what the windows show); as you come to the
//              door the whole of it is brought beside the game (village/<shop>_in0 ..), drawn instead while you are inside
//   walking    on its own floor, off its walls, counters and tables (game/shop_plans.inc: 5 cm squares)
//   people     behind the counters, at the tables: seen from the street too
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include "game/play.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {
class Beside;
class Resort;

class ShopWalk {
public:
  ShopWalk(PlayCtx& c, Resort& resort) : c_(c), resort_(resort) {}
  /// the shops as the village has placed them; their floors for World::groundHeight
  void open();
  void prepare(Beside& b) { beside_ = &b; }
  bool inside() const { return in_ >= 0; }
  /// its name over the door
  const std::string& name() const;
  /// on foot at a shop's door, or inside at the way out: the prompt; pressed: in, out. true when the press was used
  bool interact(std::string& prompt, bool pressed);
  /// after each physics step: on the floor, out of the walls
  void step();
  /// per frame: the rooms near you brought and let go; out again if something took you away
  void update();
  void addPeople(class People& people, const dvec3& cam) const;
  void lights(Renderer& r, const dvec3& cam) const;
  void submit(Renderer& r) const;
  /// no snow falls in here
  bool dry(glm::dmat4& M, vec3& lo, vec3& hi) const;
  /// (x, z) lies in one of the rooms (or within `pad` of it)
  bool within(double x, double z, double pad) const;
  // (tests)
  size_t count() const { return sites_.size(); }
  void debugEnter(size_t i, size_t door);
  bool debugDoor(size_t i, size_t door, dvec3& p, double& yaw) const;   // (where you stand in front of it, looking away from it)
  void debugLeave() { door_ = 0; leave(true); }
  bool debugReady() const;
  const std::string& debugWhat(size_t i) const { return sites_[i].what; }
  std::vector<dvec3> debugFar(size_t i, size_t door, int n) const;   // (places all over the room behind that door, each far from the others)
  std::vector<dvec3> debugWay(size_t i, const dvec3& from, const dvec3& to) const;   // (the way there on foot, round the furniture)
  double debugAhead(size_t i, const dvec3& from, double yaw, double most) const;   // (how far one gets straight on)
  double debugRoom(size_t i, const dvec3& p) const;
  bool debugWho(size_t i, const dvec3& near, dvec3& at) const;   // (the person nearest to a place)
  int debugWalk(size_t i, double seconds, double* worst);   // (random walking: the least room ever left round you, m)

private:
  struct Plan;
  struct Site { const Plan* plan = nullptr; std::string what, name; glm::dmat4 M{1}, inv{1}; double floor = 0; };
  struct Kit { std::string what; std::vector<std::shared_ptr<Model>> parts; size_t due = 0; double used = 0, came = 0; };
  static const std::vector<Plan>& plans();
  double room(const Plan& p, double x, double y, dvec2* away) const;   // how far the nearest solid thing is (plan coordinates)
  bool outAt(const Site& s, size_t door, dvec3& p, double& yaw) const;
  bool pushes(const dvec3& way, double straight = 0.55);
  void flood(const Site& s, const dvec2& a, std::vector<float>& d, std::vector<int>& from) const;
  void enterNow(size_t site, size_t door);
  void leave(bool walked);
  void bring(const std::string& what);
  void letGo(Kit& k);
  const Kit* kit(const std::string& what) const;
  PlayCtx& c_;
  Resort& resort_;
  Beside* beside_ = nullptr;
  std::vector<Site> sites_;
  std::vector<Kit> kits_;
  int in_ = -1, door_ = 0;
  int64_t hidden_ = -1;
  int prevView_ = 0;
  double pushT_ = 0, pushAt_ = -1, moved_ = -10;   // (pushing against a door: how long, last asked, when you last went through one)
};

} // namespace sl
