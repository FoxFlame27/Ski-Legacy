// The walk-in shop's catalogue screen, in the live family (game/ui_widgets.h): a white board down the left of the picture,
// the skier on the right: a dark head with the shop's name and your money, the categories as a row of tabs, the catalogue
// (a swatch, the name, a note, the price or Owned / Wearing; the chosen one red), under it the chosen piece with its
// notes and the button (Buy for $N / Wear / Wearing), the key hints in the board's dark foot.
// Left / right switch the category, up / down choose, Enter / Space / E buy or wear, Esc closes; the mouse clicks a
// tab, a row (twice: buy / wear) or the button, the wheel / right stick scroll.
#pragma once
#include "engine/ui.h"
#include "game/menus.h"
#include <functional>
#include <string>
#include <vector>

namespace sl {

struct ShopRow {
  std::string id, name, sub;
  int price = 0;
  bool owned = false, worn = false;
  int swatch = 0;                   // 0 the original (a dashed tile), 1 two-tone, 2 helmet, 3 lens, 4 skis, 5 a kit's stripes
  uint32_t a = 0, b = 0;
  std::vector<std::string> notes;   // lines on the detail card
  std::string wornLabel = "WEARING", useLabel = "WEAR", ownedLabel = "OWNED", buyLabel = "BUY";
  std::vector<uint32_t> stripes;    // (swatch 5, a kit: jacket, its accent, trousers, helmet, lens)
};
struct ShopView {
  std::string title = "OUTFITS", sub = "Make your skier yours";
  int titleSeed = 4321;             // (kept for the callers: the title is plain lettering)
  struct Tab { std::string label, one; };   // JACKETS / JACKET
  std::vector<Tab> tabs;
  int tab = 0, focus = 0;
  std::vector<ShopRow> rows;
  long long money = 0;
  std::function<void(ShopView&)> rebuild;   // fills rows (and money) for `tab`; called on open, a tab change, after act
  std::function<void(ShopView&, int row)> act;
  std::function<void()> closed;
  std::function<void(float dx)> drag;       // a drag across the free right half (CSS px): turns the skier on the podium
  std::string dragHint;                     // its key hint (keyboard / mouse only): "DRAG TO TURN"
  float dragX = -1;
  bool fitTabs = true;                      // (kept for the callers: a row of tabs wider than the pane is always scaled to it)
  // state
  float scroll = 0, scrollTarget = 0;
  double openedAt = -1, popAt = -10, nopeAt = -10, swapAt = -10, lastClickAt = -10;
  int lastClickRow = -1;
  bool reveal = true;
  int frames = 0;                   // (the press that opened the shop is not its first choice: the menus quiet that frame)
};
/// one frame: input, then drawing; false once it closed
bool frameShop(Ui& ui, const UiNav& nav, const Input& in, ShopView& v, double dt, double now);

} // namespace sl
