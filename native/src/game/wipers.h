#pragma once
// The windscreen wipers (Jan 2 2027, the user: "there should be wipers, if it snows right then you use wipers or no?").
// Every car's windscreen is measured on its own model when it loads; two blades follow its curve. They start by
// themselves when snow falls on the glass, quicker the thicker it comes, and lie down again when the glass is clear.
// The flakes that land and melt on the pane are drawn by the pane's own shading (20, engine/shaders.h), which knows when
// each spot of it was last wiped.
#include "core/math.h"
#include "engine/model.h"
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace sl {
class Renderer;
namespace gfx { class Device; }

struct WiperSet {
  static constexpr int POSES = 24;
  std::shared_ptr<Model> pane;                          // the windscreen's outer face; uv: metres across (x) and up its slope
  std::array<std::vector<std::shared_ptr<Model>>, 2> pose;   // each wiper at POSES places of its sweep
  vec4 arm[2]{};                                        // where it turns (across, up the slope), the blade from .. to (m from there)
  vec3 hub[2]{}, axis{0, 1, 0};
  float from = 0, sweep = 0;                            // how it lies, and how far it goes (rad)
};
struct ScreenTri { vec3 p[3]; bool glass; };
/// null: no windscreen found
std::shared_ptr<WiperSet> measureWipers(gfx::Device& dev, const std::vector<ScreenTri>& tris, const CabinShape& shape, const std::string& car);

/// one car's wipers at work
class Wipers {
public:
  /// snow: how thick it falls on the glass (0: none, or under a roof), running: the car is on
  void update(double dt, double snow, double kmh, bool running);
  void draw(Renderer& r, const WiperSet& w, const glm::dmat4& M) const;
  /// as if it had been snowing for a while (a car you have only just got into, photos)
  void settle(double snow);
  double at() const;            // 0 lying .. 1 up
  double onGlass() const { return amount_; }
  int strokes() const { return n_; }
private:
  double t_ = 0;                    // the flakes' clock
  double s_ = 1e3, d_ = 1.2;        // since this stroke began, how long it takes (there and back)
  double sp_ = 1e3, dp_ = 1.2;      // the one before it
  double amount_ = 0, edge_ = 0;    // the flakes on the pane, the snow pushed together beside the wiped part
  double landed_ = 0;
  int more_ = 0, n_ = 0;
};

} // namespace sl
