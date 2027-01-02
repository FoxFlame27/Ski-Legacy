// The houses of the chalet village (Jan 2 2027, the user: "the chalets all are the same there should be a big sign above with your
// chaelt in multiplyer and single player that you see once youre in chalet village"): eight different ones on the eighteen plots, no
// two alike side by side, each with its stone footing, its own solid boxes and its number; and on the screen, while you are about the
// village, a sign with a house on it over your own chalet, a smaller one with the name over every chalet another player owns ("there
// shouldn't literally be an actual sign above the chalet, just like a digital sign with a house icon").
#pragma once
#include "core/math.h"
#include "engine/renderer.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {
namespace gfx { class Device; }
namespace platform { class Platform; }
class AssetManager;
class Ui;
struct ChaletHouse;
struct FontSet;
struct PlayData;

class ChaletHouses {
public:
  /// each plot's door and solid boxes, as its house has them (once, before anything reads them)
  static void fit(PlayData& d);
  /// where you come out of it: in front of its steps (x, z, heading)
  static dvec3 out(const ChaletHouse& h);

  void load(AssetManager& assets, platform::Platform& plat, gfx::Device& dev, const PlayData& d, const FontSet* fonts, const std::string& root, const std::function<double(double, double)>& ground);
  /// `skip`: the house whose windows the world is drawn for (-1: none)
  void draw(Renderer& r, const dvec3& cam, int skip);
  /// whose each chalet is: `mine` (-1: none); other players' names by house ("": nobody's)
  void owners(int mine, const std::vector<std::string>& others) { mine_ = mine; names_ = others; }
  /// the signs over them, while you are out of doors in the village
  void label(Ui& ui, const Camera& cam, const dvec3& you) const;

private:
  struct Look { std::shared_ptr<Model> model; mat4 fit{1}; };
  const PlayData* d_ = nullptr;
  std::vector<Look> looks_;
  std::vector<MatrixInstanceBatch> house_;   // (each in its place, as the village's houses are drawn: their windows need it)
  std::shared_ptr<Model> plates_, footing_;
  dvec3 at_{0};
  std::vector<std::string> names_;
  int mine_ = -1;
};

} // namespace sl
