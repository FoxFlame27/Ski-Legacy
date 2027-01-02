// The chalet build mode's catalogue, in the glass family (game/ui_widgets.h): a dark pane down the right: "Furnish" and
// your money, the rooms as small tabs, the catalogue two abreast under each room's heading (the piece in hand ringed in
// the accent, a price you cannot pay in red, a shake and a red flash when a purchase is refused), the status strip (what
// is in hand / why it does not fit), and along the bottom the mode chip (Cursor / Look around / Aim / Mouse) with the
// key hints.
#pragma once
#include "core/input.h"
#include "engine/ui.h"
#include <string>
#include <utility>
#include <vector>

namespace sl {
namespace gfx { class Device; }
namespace platform { class Platform; }

/// The catalogue's thumbnails: the web game's own renders of every model (furniture.js renderThumbs: 160 x 120, its
/// lights, camera and tone mapping), packed by native/tools/browser/render_thumbs.mjs into public/ui/
/// furniture_thumbs.webp (+ .json: the ids in atlas order).
struct BuildThumbs { gfx::Texture tex{}; int cols = 8, w = 160, h = 120, texW = 0, texH = 0; std::vector<std::string> ids; };
/// loaded once (null when the atlas is missing: the plates stay empty, as the web game's while its renders are pending)
const BuildThumbs* buildThumbs(gfx::Device* dev = nullptr, platform::Platform* plat = nullptr);

struct BuildMenuState {
  const BuildThumbs* thumbs = nullptr;
  long long money = 0;
  std::vector<std::pair<std::string, std::string>> categories;   // id, name
  struct Item { std::string id, name, category; int price = 0; };
  std::vector<Item> items;
  std::string hand;                 // the id in hand ("" none)
  std::string status;
  bool statusBad = false;
  float scroll = 0;                 // px (the list)
  std::string denyId;               // the card that shakes (a refused purchase); "" just the red flash
  double denyAge = 10;              // s since the refusal
  bool pad = false, vmouse = false, look = true;
  vec2 pointer{-1};                 // the mouse / the virtual mouse (drawable px; -1: none)
  double shownFor = 10;
};
struct BuildMenuLayout {
  bool over = false;                // the pointer is on the column
  int card = -1, tab = -1;          // what it is on (item index / category index)
  float maxScroll = 0, viewH = 0;
  std::vector<float> catTop;        // each room's heading in the list (px from its top)
  std::vector<std::pair<float, float>> itemSpan;   // each item's top and bottom in the list
  std::vector<vec2> cardCentre;     // each item's card on the screen (drawable px; x < 0: scrolled out)
  vec4 column{0};                   // where everything lies: x, y, w, h (drawable px)
  std::vector<std::pair<int, vec4>> tabs, cards;
  /// What lies under `p` now. A click is judged by this: the picture still shows what the mouse was on a frame ago, and at few
  /// frames a second a quick click on a card went past it.
  void point(vec2 p) {
    auto in = [&](const vec4& r) { return p.x >= r.x && p.x <= r.x + r.z && p.y >= r.y && p.y <= r.y + r.w; };
    card = tab = -1;
    over = p.x >= 0 && column.z > 0 && in(column);
    if (!over) return;
    for (const auto& t : tabs) if (in(t.second)) tab = t.first;
    for (const auto& c : cards) if (in(c.second)) card = c.first;
  }
};
BuildMenuLayout drawBuildMenu(Ui& ui, const BuildMenuState& s, const Input& in);

} // namespace sl
