// The ski shop's screens (the language: game/uikit.h). Outfits: your own skier turns on the podium in the middle of the
// picture, in front of it a clothes rail along a boarded wall with the garments themselves on hangers (helmets and
// goggles on a shelf), each with its price card; the chosen one comes forward. The departments on a white board at the
// left, the chosen piece's price placard at the right with the one button (Buy for $N / Wear). Skis: the shop's ski wall,
// every pair standing in its rack, the chosen one drawn out; its ticket above them.
// Left / right choose, up / down (Q / E, LB / RB) change the department, Enter / Space buy or wear, Esc closes; the mouse
// clicks a department, a piece (twice: buy / wear) or the button, the wheel / right stick move along the rail.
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
  int swatch = 0;                   // 0 the original, 1 cloth in two colours, 2 helmet, 3 lens, 4 skis, 5 a kit
  uint32_t a = 0, b = 0;
  std::vector<std::string> notes;   // lines on the placard
  std::string wornLabel = "WEARING", useLabel = "WEAR", ownedLabel = "OWNED", buyLabel = "BUY";
  std::vector<uint32_t> stripes;    // (a kit: jacket, its accent, trousers, helmet, lens)
  std::string pic;                  // its picture (skis: "ski_elite"); empty: the department's garment in its colour
};
struct ShopView {
  std::string title = "OUTFITS", sub = "Make your skier yours";
  int titleSeed = 4321;             // (kept for the callers)
  struct Tab { std::string label, one; };   // JACKETS / JACKET
  std::vector<Tab> tabs;
  int tab = 0, focus = 0;
  std::vector<ShopRow> rows;
  long long money = 0;
  std::string who = "blue";                 // whose cut the garments have: "blue" the woman's, "drip" the man's
  std::function<void(ShopView&)> rebuild;   // fills rows (and money) for `tab`; called on open, a tab change, after act
  std::function<void(ShopView&, int row)> act;
  std::function<void()> closed;
  std::function<void(float dx)> drag;       // your skier stands in the picture: a drag across it (CSS px) turns it
  std::string dragHint;                     // its key hint (keyboard / mouse only): "DRAG TO TURN"
  float dragX = -1;
  bool fitTabs = true;                      // (kept for the callers)
  // state
  float scroll = 0, scrollTarget = 0;
  double openedAt = -1, popAt = -10, nopeAt = -10, swapAt = -10, lastClickAt = -10;
  int lastClickRow = -1;
  bool reveal = true;
  int frames = 0;                   // (the press that opened the shop is not its first choice: the menus quiet that frame)
  std::vector<float> lift;          // how far each piece has come forward, 0..1
};
/// one frame: input, then drawing; false once it closed
bool frameShop(Ui& ui, const UiNav& nav, const Input& in, ShopView& v, double dt, double now);
/// a garment's picture in a colour: slot "jacket" / "trousers" / "helmet" / "goggles", who "blue" / "drip"
void drawGarment(Ui& ui, const std::string& slot, const std::string& who, uint32_t colour, float x, float y, float w, float h, float alpha = 1, int64_t second = -1);

} // namespace sl
