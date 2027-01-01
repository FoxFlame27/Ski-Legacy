// Changing trains in Legacy Village (Jan 1 2027, the user: "i also dont see the stop for the other train in the legacy
// exrpess to wolkenexpres if you want to get there its hard to find the station there"): the Legacy Express stops west of
// the village, the Wolkenspitzbahn starts east of it. A blue board stands beside each platform and names the other train,
// where it goes and how far it is on foot; at the board one key takes you across.
#pragma once
#include "core/math.h"
#include "engine/model.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {
namespace gfx { class Device; }
class Renderer;
struct FontSet;
struct Collider;

class ChangeSigns {
public:
  void init(gfx::Device& dev, const FontSet& fonts, const std::function<double(double, double)>& ground);
  void submit(Renderer& r, const dvec3& cam) const;
  void addColliders(std::vector<Collider>& out) const;
  /// the board you stand at, on either side (-1: none), and the train it takes you to
  int at(const dvec3& p) const;
  const char* train(int i) const;
  /// where you come out: beside the other train's board (not in front of it: it would stand between you and the camera), looking at
  /// its station (x, z, heading)
  dvec3 across(int i) const;

private:
  struct Board { dvec3 at; double yaw; std::shared_ptr<Model> model; };
  std::vector<Board> boards_;
};

} // namespace sl
