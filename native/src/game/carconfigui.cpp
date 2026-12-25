#include "game/carconfigui.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace ui_color;

const std::vector<CarPaint>& carPaints() {
  static const std::vector<CarPaint> P = {
    {"white", "Alpine White", 0xf2f2f0, 0}, {"black", "Night Black", 0x15171a, 0}, {"red", "Tornado Red", 0xa8161c, 0}, {"yellow", "Racing Yellow", 0xe2b81c, 0},
    {"orange", "Arizona Orange", 0xd0611c, 0}, {"kingfisher", "Kingfisher Blue", 0x1f68ad, 0}, {"lime", "Lime Green", 0x78ad2a, 0},
    {"silver", "Glacier Silver", 0xb2b7bd, 1}, {"graphite", "Graphite Grey", 0x464a50, 1}, {"blue", "Midnight Blue", 0x1d2b50, 1}, {"green", "Forest Green", 0x2a4636, 1},
    {"burgundy", "Burgundy", 0x5e1622, 1}, {"bronze", "Bronze", 0x8a5a2e, 1}, {"ice", "Ice Blue", 0x8fb1c8, 1},
    {"pearlwhite", "Pearl White", 0xefebe2, 2}, {"violet", "Velvet Violet", 0x4a2a5e, 2},
    {"mblack", "Matte Black", 0x1c1d1f, 3}, {"mgrey", "Matte Nardo Grey", 0x6a6d70, 3}, {"army", "Matte Army Green", 0x4a5238, 3}, {"sand", "Matte Desert Sand", 0xb49a72, 3}};
  return P;
}
const std::vector<CarRim>& carRims() {
  static const std::vector<CarRim> R = {{"orig", "Factory alloys", 0xffffff, 0}, {"black", "Gloss black", 0x1b1c1e, 1000}, {"gunmetal", "Gunmetal", 0x5a5e64, 1000},
                                        {"bronze", "Bronze", 0x9a6a36, 1500}, {"gold", "Gold", 0xd0a650, 1500}, {"red", "Red", 0xa01a1e, 1500}};
  return R;
}
const CarPaint& carPaintOf(const std::string& id) { for (const CarPaint& p : carPaints()) if (id == p.id) return p; return carPaints()[0]; }
const CarRim& carRimOf(const std::string& id) { for (const CarRim& r : carRims()) if (id == r.id) return r; return carRims()[0]; }
const char* carFinishLabel(int f) { static const char* L[4] = {"Solid", "Metallic", "Pearl", "Matte"}; return L[std::clamp(f, 0, 3)]; }
int carFinishCost(int f) { static const int C[4] = {0, 1500, 2500, 3500}; return C[std::clamp(f, 0, 3)]; }
int carExtras(const CarCfg& c) { return carFinishCost(carPaintOf(c.paint).finish) + carRimOf(c.rims).cost + (c.custom ? CAR_PLATE_COST : 0); }
std::string randomCarPlate(uint32_t seed) {
  static const char* CANTONS[8] = {"VS", "GR", "BE", "UR", "OW", "TI", "ZH", "LU"};
  uint32_t h = seed * 2654435761u + 0x9e3779b9u;
  h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
  return std::string(CANTONS[h & 7]) + " " + std::to_string(1000 + (h >> 3) % 899000);
}
std::string cleanCarPlate(const std::string& s) {
  std::string o;
  for (char ch : s) {
    char c = char(std::toupper(static_cast<unsigned char>(ch)));
    bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-';
    if (!ok) continue;
    if (o.empty() && (c == ' ' || c == '-')) continue;
    if (c == ' ' && !o.empty() && o.back() == ' ') continue;
    if (o.size() < 8) o += c;
  }
  return o;
}

namespace {
using uiw::ease;
std::string money(long long v) { return "$" + uiw::thousands(v); }
std::string plus(int v) { return v ? "+" + money(v) : std::string("Included"); }
const char* STEP_LABEL[4] = {"Paint", "Wheels", "Plate", "Summary"};
const char* STEP_ONE[4] = {"PAINT", "WHEELS", "NUMBER PLATE", "YOUR CAR"};
/// "NOT ENOUGH MONEY" -> "Not enough money"
std::string sentence(std::string s) { for (size_t k = 1; k < s.size(); k++) if (static_cast<unsigned char>(s[k]) < 128) s[k] = char(std::tolower(static_cast<unsigned char>(s[k]))); return s; }

// a painted ball: lit from above left, the shade towards its foot; a pearl's warmer sheen, matte without a highlight
void paintSwatch(Ui& ui, float cx, float cy, float s, const CarPaint& p, float u) {
  const float r = s / 2;
  const vec4 c = hex(p.hex), lo(c.x * 0.5f, c.y * 0.5f, c.z * 0.52f, 1);
  const float up = p.finish == 0 ? 0.16f : p.finish == 3 ? 0.07f : 0.3f;
  const vec4 sheen = p.finish == 2 ? hex(0xffe6f2) : white, hi = c + (sheen - c) * up;
  ui.circle(cx, cy, r, lo);
  for (int i = 1; i <= 9; i++) {
    const float t = float(i) / 9, k = t * t * (3 - 2 * t);
    const vec4 q = t < 0.55f ? lo + (c - lo) * (k / 0.575f) : c + (hi - c) * ((k - 0.575f) / 0.425f);
    ui.circle(cx - r * 0.24f * t, cy - r * 0.3f * t, r * (1 - 0.68f * t), vec4(std::clamp(q.x, 0.f, 1.f), std::clamp(q.y, 0.f, 1.f), std::clamp(q.z, 0.f, 1.f), 1));
  }
  if (p.finish != 3) { ui.circle(cx - r * 0.34f, cy - r * 0.42f, r * 0.17f, a(white, 0.35f)); ui.circle(cx - r * 0.34f, cy - r * 0.42f, r * 0.09f, a(white, 0.7f)); }
  ui.ring(cx, cy, r, std::max(1.f, 1.2f * u), a(white, 0.24f));
}
// a wheel: the tyre, ten spokes in the rim's colour, the hub
void rimSwatch(Ui& ui, float cx, float cy, float s, uint32_t col, float u) {
  const float r = s / 2, ri = r * 0.74f;
  const vec4 c = hex(col), dk(c.x * 0.55f, c.y * 0.55f, c.z * 0.55f, 1);
  ui.circle(cx, cy, r, hex(0x17191c));
  ui.ring(cx, cy, r * 0.9f, std::max(1.f, 0.8f * u), a(white, 0.1f));
  ui.circle(cx, cy, ri, hex(0x0b0c0e));
  for (int i = 0; i < 10; i++) {
    const float t = float(i) * 0.62831853f, k = 0.5f - 0.5f * std::sin(t + 0.7f);   // (lit from above left)
    ui.capsule(vec2(cx + std::cos(t) * ri * 0.2f, cy + std::sin(t) * ri * 0.2f), vec2(cx + std::cos(t) * ri * 0.9f, cy + std::sin(t) * ri * 0.9f), 1.9f * u, dk + (c - dk) * (0.35f + 0.65f * k));
  }
  ui.ring(cx, cy, ri * 0.94f, 1.8f * u, c);
  ui.circle(cx, cy, ri * 0.24f, dk); ui.circle(cx, cy, ri * 0.15f, c);
  ui.ring(cx, cy, r, std::max(1.f, u), a(white, 0.2f));
}
// the shields at the plate's ends (the Swiss cross; the canton's: red and white halves)
void shield(Ui& ui, float x, float y, float w, float h, bool canton) {
  auto shape = [&](float x0, float x1, const vec4& c) {
    // polygon(0 0, 100% 0, 100% 60%, 50% 100%, 0 60%), cut to [x0, x1]
    std::vector<vec2> p;
    auto yAt = [&](float px) { float t = std::fabs((px - x) / w - 0.5f) * 2; return y + h * (1 - 0.4f * t); };
    p.push_back({x0, y}); p.push_back({x1, y}); p.push_back({x1, yAt(x1)});
    if (x0 < x + w / 2 && x1 > x + w / 2) p.push_back({x + w / 2, y + h});
    p.push_back({x0, yAt(x0)});
    ui.polyAA(p, c);
  };
  if (canton) { shape(x, x + w / 2, hex(0xd52b1e)); shape(x + w / 2, x + w, hex(0xf2f2f2)); return; }
  shape(x, x + w, hex(0xd52b1e));
  ui.rect(x + w * 0.39f, y + h * 0.42f - h * 0.3f + h * 0.12f, w * 0.22f, h * 0.6f * 0.8f, white);
  ui.rect(x + w * 0.18f, y + h * 0.42f - h * 0.1f + h * 0.02f, w * 0.64f, h * 0.2f, white);
}
} // namespace

bool frameCarConfig(Ui& ui, const UiNav& nav, const Input& in, CarCfgView& v, double dt, double now) {
  using namespace uiw;
  const float d = ui.dpr(), u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) {
    v.openedAt = now;
    if (v.cfg.plate.empty()) v.cfg.plate = randomCarPlate(uint32_t(now * 1000) + 17u);
    if (v.preview) v.preview(v.cfg, v.step);
  }
  if (v.refresh) v.refresh(v);
  v.step = std::clamp(v.step, 0, 3);
  if (v.shownStep != v.step) {   // (a new step: its list from the top, the plate takes the keys)
    v.shownStep = v.step; v.scroll = v.scrollTarget = 0; v.reveal = true; v.swapAt = now;
    v.typing = v.step == 2 && !nav.usingPad; v.selAll = v.typing;
    v.sellArm.clear();
  }
  const double age = now - v.openedAt;
  const auto& PAINTS = carPaints();
  const auto& RIMS = carRims();
  const bool last = v.step == 3;
  auto plateKey = [](const std::string& p) { std::string k; for (char c : p) if (c != ' ' && c != '-') k += char(std::toupper(static_cast<unsigned char>(c))); return k; };
  bool plateTaken = false;
  for (const auto& g : v.garage) if (plateKey(g.plate) == plateKey(v.cfg.plate)) plateTaken = true;
  const int extras = carExtras(v.cfg), total = v.carPrice + extras;
  const bool full = int(v.garage.size()) >= v.garageMax, broke = v.money < total;
  const bool ready = !(last && (full || broke || plateTaken));

  // ---- layout: the shop's pane (30u from the edges, never over the right half: the car stands there)
  // (it slides in from its edge by moving, not by a transform: the lists' clips do not apply under one)
  const float in0 = ease(age / 0.45), px = 30 * u - 36 * u * (1 - in0), py = 28 * u, pw = std::min(500 * u, W * 0.48f - 30 * u), ph = H - 58 * u - py, colX = px + 24 * u, colW = pw - 48 * u;
  const float tabsY = py + 82 * u, tabH = 34 * u, tabGap = 0, tabW = colW / 4, listY = tabsY + tabH + 12 * u;
  const float btnH = 48 * u, detH = 16 * u + 18 * u + 32 * u + 20 * u + 14 * u + btnH;
  const float detY = py + ph - 22 * u - detH, listH = std::max(60 * u, detY - 8 * u - listY);
  const float rowX = px + 12 * u, rowH = 52 * u, rowGap = 3 * u, groupH = 26 * u;
  // the buttons: Back (from the second step), the main one takes the rest of the row
  const float actY = detY + detH - btnH, actX = colX;
  const float backW = v.step ? 110 * u : 0, mainX = actX + (v.step ? backW + 12 * u : 0), mainW = std::max(120 * u, colX + colW - mainX);
  v.actLabel = last ? (full ? "GARAGE FULL" : plateTaken ? "PLATE TAKEN" : broke ? "NOT ENOUGH MONEY" : std::string("BUY") + (v.owned ? " ANOTHER" : "") + " \xC2\xB7 " + money(total)) : "NEXT";

  // the step's rows (paint: grouped by finish; wheels), each with its y in the list
  struct Row { std::string id, name, sub, price, group; float y = 0; };
  std::vector<Row> rows;
  float contentH = 0;
  int on = -1;
  if (v.step == 0 || v.step == 1) {
    float y = 0;
    std::string lastG;
    if (v.step == 0) for (const CarPaint& p : PAINTS) {
      Row r; r.id = p.id; r.name = p.label; r.sub = carFinishLabel(p.finish); r.price = plus(carFinishCost(p.finish));
      if (lastG != r.sub) { lastG = r.sub; r.group = upper(r.sub); y += groupH; }
      r.y = y; y += rowH + rowGap;
      if (v.cfg.paint == r.id) on = int(rows.size());
      rows.push_back(r);
    }
    else for (const CarRim& rm : RIMS) {
      Row r; r.id = rm.id; r.name = rm.label; r.sub = r.id == "orig" ? "The car's own alloys" : "Painted alloys, tyres stay black"; r.price = plus(rm.cost);
      r.y = y; y += rowH + rowGap;
      if (v.cfg.rims == r.id) on = int(rows.size());
      rows.push_back(r);
    }
    contentH = y - rowGap;
    if (on < 0) on = 0;
  }
  const int n = int(rows.size());
  // the plate step's pieces
  const float plW = std::min(440 * u, colW), plH = 98 * u, plX = colX + (colW - plW) / 2, plY = listY + 8 * u;
  const float rndY = plY + plH + 16 * u, rndH = 42 * u, rndW = buttonWidth(ui, 130 * u, rndH, 14.5f * u, "Random");
  // the summary: every choice, the terms, your cars
  const float sumRowH = 48 * u, carRowH = 54 * u, lineH = 19 * u;
  std::vector<std::string> terms;
  std::vector<int> termStart;
  float sumH = 0, garY = 0, garH = 0;
  if (last) {
    const std::string T[3] = {
      "Yours for good \xC2\xB7 it waits in your bay at the Autohaus \xC2\xB7 " + v.interactKey + " to drive",
      "Up to " + std::to_string(v.garageMax) + " cars, the same model more than once too \xC2\xB7 each its own plate \xC2\xB7 one out at a time (My cars: pick which) \xC2\xB7 sell one back for half what you paid",
      "Dents and damage: the Werkstatt next door repairs it \xC2\xB7 priced by the damage: from $5 for a scratch up to " + money(v.repairFull) + " \xC2\xB7 Wreck it: " + money(v.wreckFee) + " (tow " + money(v.towFee) +
        " + repair " + money(v.repairFull) + ") \xC2\xB7 the tow truck brings it back repaired \xC2\xB7 rammed off by the police: not repaired, it is gone"};
    for (const std::string& t : T) { termStart.push_back(int(terms.size())); for (const std::string& l : wrap(ui, t, 12.5f * u, UiFont::BodyMed, colW - 16 * u)) terms.push_back(l); }
    garY = 4 * sumRowH + 16 * u;
    garH = v.garage.empty() ? 0 : 24 * u + float(v.garage.size()) * carRowH + 14 * u;
    sumH = garY + garH + float(terms.size()) * lineH + float(termStart.size()) * 6 * u;
    contentH = sumH + 8 * u;
  }
  const float maxScroll = std::max(0.f, contentH - listH), rowW = pw - 24 * u - (maxScroll > 0 ? 8 * u : 0);

  // ---- input (carrental.js key(); the key that opened it is not its first choice)
  auto snd = [&](const char* s) { if (v.sound) v.sound(s); };
  auto changed = [&]() { if (v.preview) v.preview(v.cfg, v.step); v.swapAt = now; };
  auto go = [&](int i) { i = std::clamp(i, 0, 3); if (i == v.step) return; v.step = i; snd("tick"); if (v.preview) v.preview(v.cfg, v.step); };
  auto pick = [&](int i) {
    if (i < 0 || i >= n) return;
    std::string& key = v.step == 0 ? v.cfg.paint : v.cfg.rims;
    if (key == rows[size_t(i)].id) return;
    key = rows[size_t(i)].id; on = i; v.reveal = true; snd("tick"); changed();
  };
  bool closeNow = false, bought = false;
  auto rent = [&]() {
    if (full) { v.nopeAt = now; snd("error"); if (v.flashBad) v.flashBad("Your garage is full (" + std::to_string(v.garageMax) + " cars) \xC2\xB7 sell one first (My cars)"); return; }
    if (plateTaken) { v.nopeAt = now; snd("error"); go(2); return; }
    if (broke) { v.nopeAt = now; snd("error"); return; }
    bought = true;
  };
  auto next = [&]() { if (v.step < 3) go(v.step + 1); else rent(); };
  auto randomPlate = [&]() { v.cfg.plate = randomCarPlate(uint32_t(now * 1000) ^ uint32_t(v.frames * 7919)); v.cfg.custom = false; v.selAll = v.typing; snd("tick"); changed(); };
  v.frames++;
  const int stepWas = v.step;
  if (v.frames > 1) {
    bool esc = false, enter = false, blur = false, back = false;
    for (platform::Key k : nav.keys) {
      if (k == platform::Key::Escape) esc = true;
      if (k == platform::Key::Enter) enter = true;
      if (k == platform::Key::ArrowUp || k == platform::Key::ArrowDown || k == platform::Key::Tab) blur = true;
      if (k == platform::Key::Backspace) back = true;
    }
    if (v.typing && !nav.usingPad) {
      // the field takes what you type (W A S D and Backspace are text here, not steps)
      if (esc) closeNow = true;
      else if (enter) { v.typing = false; next(); }
      else if (blur) v.typing = false;
      else {
        std::string t = v.cfg.plate;
        bool edit = false;
        if (back) { if (v.selAll) t.clear(); else if (!t.empty()) t.pop_back(); edit = true; }
        if (!nav.text.empty()) { t = cleanCarPlate((v.selAll ? std::string() : t) + nav.text); edit = true; }
        if (edit) {
          v.selAll = false;
          if (!plateKey(t).empty() || back) { v.cfg.plate = t; v.cfg.custom = true; changed(); }
        }
      }
    } else if (nav.cancel || nav.menu) closeNow = true;
    else if (nav.up && n) pick((on + n - 1) % n);
    else if (nav.down && n) pick((on + 1) % n);
    else if (last && (nav.up || nav.down)) v.scrollTarget += (nav.down ? 1.f : -1.f) * sumRowH * 2;   // (the summary: the keys scroll it to your cars)
    else if (nav.left || nav.tabPrev) go(v.step - 1);
    else if (nav.right || nav.tabNext) go(v.step + 1);
    else if (nav.confirm) next();
  }
  auto inside = [&](float rx, float ry, float rw, float rh) { return nav.mouse.x >= rx && nav.mouse.x <= rx + rw && nav.mouse.y >= ry && nav.mouse.y <= ry + rh; };
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  const bool inList = mouseOk && inside(px, listY, pw, listH);
  int hoverRow = -1, hoverTab = -1, hoverSum = -1, hoverCar = -1, hoverSell = -1;
  for (int i = 0; i < 4; i++) if (mouseOk && inside(colX + float(i) * (tabW + tabGap), tabsY, tabW, tabH)) hoverTab = i;
  if (inList) for (int i = 0; i < n; i++) { float ry = listY + rows[size_t(i)].y - v.scroll; if (nav.mouse.y >= ry && nav.mouse.y <= ry + rowH) hoverRow = i; }
  auto carY = [&](int i) { return listY + garY + 24 * u + float(i) * carRowH - v.scroll; };
  auto sellRect = [&](int i, float& sx, float& sy, float& sw, float& sh, std::string& label) {
    const auto& g = v.garage[size_t(i)];
    label = v.sellArm == g.plate ? "Sure? +" + money(g.value) : "Sell";
    sw = ui.textWidth(label, 13 * u, UiFont::BodyBold) + 24 * u; sh = 30 * u;
    sx = colX + colW - 8 * u - sw;
    sy = carY(i) + (carRowH - sh) / 2;
  };
  if (last && inList) {
    for (int k = 1; k < 4; k++) if (inside(rowX, listY + float(k) * sumRowH - v.scroll, rowW, sumRowH)) hoverSum = k - 1;
    for (int i = 0; i < int(v.garage.size()); i++) {
      float sx, sy, sw, sh; std::string lb;
      sellRect(i, sx, sy, sw, sh, lb);
      if (inside(sx, sy, sw, sh)) hoverSell = i;
      else if (inside(rowX, carY(i), rowW, carRowH)) hoverCar = i;
    }
  }
  const bool hoverMain = mouseOk && inside(mainX, actY, mainW, btnH), hoverBack = v.step > 0 && mouseOk && inside(actX, actY, backW, btnH);
  const bool hoverPlate = v.step == 2 && mouseOk && inside(plX, plY, plW, plH), hoverRnd = v.step == 2 && mouseOk && inside(colX, rndY, rndW, rndH);
  if (nav.wheel != 0 && inList) v.scrollTarget = std::clamp(v.scrollTarget - nav.wheel * 48 * u, 0.f, maxScroll);
  if (std::fabs(nav.stickR.y) > 0.2f) v.scrollTarget = std::clamp(v.scrollTarget + nav.stickR.y * float(dt) * 900 * u, 0.f, maxScroll);
  std::string doTakeOut, doSell;
  if (nav.click && mouseOk && v.frames > 1 && stepWas == v.step) {
    if (hoverTab >= 0) go(hoverTab);
    else if (hoverMain) next();
    else if (hoverBack) go(v.step - 1);
    else if (hoverRow >= 0) {
      if (hoverRow == v.lastClickRow && now - v.lastClickAt < 0.4 && hoverRow == on) next();   // (dblclick: the next step)
      else pick(hoverRow);
      v.lastClickRow = hoverRow; v.lastClickAt = now;
    }
    else if (hoverRnd) randomPlate();
    else if (hoverPlate) { v.typing = true; v.selAll = true; }
    else if (hoverSum >= 0) go(hoverSum);
    else if (hoverSell >= 0) {
      const auto& g = v.garage[size_t(hoverSell)];
      if (v.sellArm != g.plate) { v.sellArm = g.plate; snd("tick"); } else doSell = g.plate;
    }
    else if (hoverCar >= 0) {
      const auto& g = v.garage[size_t(hoverCar)];
      if (g.out) { v.nopeAt = now; snd("error"); } else doTakeOut = g.plate;
    }
    else if (v.step == 2) v.typing = false;
  }
  // dragging right of the column turns the car
  if (mouseOk && nav.mouseDown && nav.mouse.x > W * 0.5f) {
    if (v.dragging && v.drag) v.drag((nav.mouse.x - v.lastMouse.x) / d * 0.008f, (nav.mouse.y - v.lastMouse.y) / d * 0.006f);
    v.dragging = true; v.lastMouse = nav.mouse;
  } else v.dragging = false;
  if (closeNow || bought || !doTakeOut.empty() || !doSell.empty()) {
    v.typing = false;
    CarCfg c = v.cfg;
    auto closed = v.closed;
    auto buy = v.buy; auto takeOut = v.takeOut; auto sell = v.sell;
    if (closed) closed();
    if (bought && buy) buy(c, total);
    else if (!doTakeOut.empty() && takeOut) takeOut(doTakeOut);
    else if (!doSell.empty() && sell) sell(doSell);
    return false;
  }
  if (stepWas != v.step) return true;   // (the new step is laid out next frame)
  if (v.reveal && n) {   // (scrollIntoView: nearest)
    v.reveal = false;
    float ry = rows[size_t(on)].y;
    const float over = rows[size_t(on)].group.empty() ? 0 : groupH;   // (with its finish's heading)
    if (ry - over < v.scrollTarget) v.scrollTarget = ry - over;
    else if (ry + rowH > v.scrollTarget + listH) v.scrollTarget = ry + rowH - listH;
  }
  v.scrollTarget = std::clamp(v.scrollTarget, 0.f, maxScroll);
  v.scroll = std::clamp(v.scroll, 0.f, maxScroll);
  v.scroll += (v.scrollTarget - v.scroll) * float(1 - std::exp(-dt * 14));

  // ---- draw: the pane sliding in from its edge
  ui.pushAlpha(float(std::clamp(age / 0.3, 0.0, 1.0)));
  scrim(ui, 0, W * 0.62f, 0.42f);
  ui.pushAlpha(in0);
  pane(ui, px, py, pw, ph, 16 * u, u);
  {
    const float mw = ui.textLH(colX + colW, py + 16 * u, 34 * u, 25 * u, UiFont::CondSemiItalic, white, money(v.money), UiAlign::Right, 0.01f);
    ui.textLH(colX, py + 14 * u, 36 * u, 30 * u, UiFont::CondItalic, white, ellipsis(ui, "Autohaus", 30 * u, UiFont::CondItalic, colW - mw - 16 * u));
    ui.textLH(colX, py + 49 * u, 20 * u, 13.5f * u, UiFont::BodySemi, tone::faint, ellipsis(ui, v.carLabel + (v.owned ? " \xC2\xB7 you have " + std::to_string(v.owned) : " \xC2\xB7 yours for good"), 13.5f * u, UiFont::BodySemi, colW));
  }
  // the steps
  ui.roundRect(colX, tabsY, colW, tabH, 9 * u, a(white, 0.07f));
  for (int i = 0; i < 4; i++) {
    const float tx = colX + float(i) * tabW;
    const bool cur = i == v.step;
    float fs = 13.5f * u;
    const std::string no = std::to_string(i + 1) + "  ";
    float nw = ui.textWidth(no, fs, UiFont::BodyBold), lw = ui.textWidth(STEP_LABEL[i], fs, UiFont::BodyBold);
    if (nw + lw > tabW - 12 * u) { const float k = (tabW - 12 * u) / (nw + lw); fs *= k; nw *= k; lw *= k; }
    if (cur) ui.roundRect(tx + 2.5f * u, tabsY + 2.5f * u, tabW - 5 * u, tabH - 5 * u, 7 * u, white);
    const float x0 = tx + (tabW - nw - lw) / 2;
    ui.textLH(x0, tabsY, tabH, fs, UiFont::BodyBold, cur ? a(tone::dark, 0.5f) : i < v.step ? tone::accent : tone::faint, no);
    ui.textLH(x0 + nw, tabsY, tabH, fs, UiFont::BodyBold, cur ? tone::dark : hoverTab == i ? white : tone::dim, STEP_LABEL[i]);
  }
  // the list
  ui.pushClip(px, listY, pw, listH);
  auto whole = [&](float y, float h) { return y >= listY - 1 && y + h <= listY + listH + 1; };   // (what is drawn turned is not clipped)
  if (n) {
    for (int i = 0; i < n; i++) {
      const Row& r = rows[size_t(i)];
      const float ry = listY + r.y - v.scroll;
      if (!r.group.empty() && ry > listY && ry - groupH < listY + listH) heading(ui, colX, ry - 18 * u, u, tone::faint, r.group);
      if (ry + rowH < listY || ry > listY + listH) continue;
      const float rin = ease((now - std::max(v.openedAt, v.swapAt - 0.3) - 0.03 - 0.018 * double(std::min(i, 12))) / 0.4), rx = rowX - 24 * u * (1 - rin);
      ui.pushAlpha(rin);
      rowBack(ui, rx, ry, rowW, rowH, u, i == on ? 1.f : 0.f, hoverRow == i);
      if (whole(ry, rowH)) {
        if (v.step == 0) paintSwatch(ui, rx + 32 * u, ry + rowH / 2, 32 * u, PAINTS[size_t(i)], u);
        else rimSwatch(ui, rx + 32 * u, ry + rowH / 2, 36 * u, i == 0 ? 0xc9ced4 : RIMS[size_t(i)].hex, u);
      }
      const float tx = rx + 62 * u, right = rx + rowW - 16 * u;
      const bool incl = r.price == "Included";
      const float tw = ui.textLH(right, ry, rowH, incl ? 13 * u : 15 * u, UiFont::BodyBold, incl ? tone::faint : tone::amber, r.price, UiAlign::Right), avail = right - tw - 14 * u - tx;
      if (v.step == 0) ui.textLH(tx, ry, rowH, 15 * u, UiFont::BodyBold, white, ellipsis(ui, r.name, 15 * u, UiFont::BodyBold, avail));   // (its finish stands over the group)
      else {
        ui.textLH(tx, ry + 8 * u, 19 * u, 15 * u, UiFont::BodyBold, white, ellipsis(ui, r.name, 15 * u, UiFont::BodyBold, avail));
        ui.textLH(tx, ry + 27 * u, 17 * u, 12.5f * u, UiFont::BodySemi, tone::faint, ellipsis(ui, r.sub, 12.5f * u, UiFont::BodySemi, avail));
      }
      ui.popAlpha();
    }
  } else if (v.step == 2) {
    // the plate: white, black condensed letters, the shields at its ends; you type straight on it
    ui.boxShadow(plX, plY, plW, plH, 9 * u, 0, 6 * u, 20 * u, hex(0x000614, 0.5f));
    ui.roundRect(plX, plY, plW, plH, 9 * u, hex(0x15171a));
    ui.roundRect(plX + 3 * u, plY + 3 * u, plW - 6 * u, plH - 6 * u, 6.5f * u, hex(0xf4f4f0));
    shield(ui, plX + 18 * u, plY + (plH - 38 * u) / 2, 30 * u, 38 * u, false);
    shield(ui, plX + plW - 18 * u - 30 * u, plY + (plH - 38 * u) / 2, 30 * u, 38 * u, true);
    {
      const float fieldX = plX + 58 * u, fieldW = plW - 116 * u, cx = fieldX + fieldW / 2;
      float fs = 64 * u, tw = ui.textWidth(v.cfg.plate, fs, UiFont::CondBold, 0.04f);
      if (tw > fieldW) { fs *= fieldW / tw; tw = fieldW; }
      if (v.typing && v.selAll && !v.cfg.plate.empty()) ui.rect(cx - tw / 2 - 2 * u, plY + (plH - 68 * u) / 2, tw + 4 * u, 68 * u, hex(0xb4d5fe));
      ui.textLH(cx + fs * 0.02f, plY, plH, fs, UiFont::CondBold, hex(0x121212), v.cfg.plate, UiAlign::Center, 0.04f);
      if (v.typing && !v.selAll && std::fmod(now, 1.0) < 0.55) ui.rect(cx + tw / 2 + 2 * u, plY + (plH - fs * 0.86f) / 2, std::max(d, 2 * u), fs * 0.86f, hex(0x121212));
    }
    button(ui, colX, rndY, rndW, rndH, 14.5f * u, "Random", hoverRnd);
    const std::string note = plateTaken ? v.cfg.plate + " is already on one of your cars: type another" : v.cfg.custom ? "Your own text \xC2\xB7 " + plus(CAR_PLATE_COST) : "A random local plate \xC2\xB7 included";
    const float nx = colX + rndW + 16 * u;
    const std::vector<std::string> nl = wrap(ui, note, 13.5f * u, UiFont::BodySemi, colX + colW - nx);
    float ny = rndY + (rndH - float(nl.size()) * lineH) / 2;
    for (const std::string& l : nl) { ui.textLH(nx, ny, lineH, 13.5f * u, UiFont::BodySemi, plateTaken ? tone::accent : tone::dim, l); ny += lineH; }
    float ty = rndY + rndH + 18 * u;
    for (const std::string& l : wrap(ui, nav.usingPad ? "Random gives another local plate. Your own text: on a keyboard." : "Type your own: 1 to 8 letters and digits. It goes on the front and the back.", 13 * u, UiFont::BodyMed, colW)) {
      ui.textLH(colX, ty, lineH, 13 * u, UiFont::BodyMed, tone::faint, l);
      ty += lineH;
    }
  } else {
    // the summary: every choice and what it costs; your cars; the terms
    const CarPaint& p = carPaintOf(v.cfg.paint);
    const float x1 = colX + colW - 8 * u, l1 = std::max(1.f, d * 0.8f);
    auto line = [&](int k, const std::string& small, const std::string& name, const std::string& price) {
      const float y = listY + float(k) * sumRowH - v.scroll;
      if (y + sumRowH < listY || y > listY + listH) return;
      if (k && hoverSum == k - 1) ui.roundRect(rowX, y, rowW, sumRowH, 9 * u, a(white, 0.08f));
      if (k) ui.rect(colX, y, colW, l1, a(white, 0.08f));
      float tx = colX + 88 * u;
      ui.textLH(colX, y, sumRowH, 13 * u, UiFont::BodySemi, tone::faint, small);
      if (k == 1) { if (whole(y, sumRowH)) paintSwatch(ui, tx + 11 * u, y + sumRowH / 2, 22 * u, p, u); tx += 32 * u; }
      const bool incl = price == "Included";
      const float w = ui.textLH(x1, y, sumRowH, incl ? 13 * u : 15 * u, UiFont::BodyBold, incl ? tone::faint : tone::amber, price, UiAlign::Right);
      ui.textLH(tx, y, sumRowH, 15 * u, UiFont::BodyBold, white, ellipsis(ui, name, 15 * u, UiFont::BodyBold, x1 - w - 12 * u - tx));
    };
    line(0, "Car", v.carLabel, money(v.carPrice));
    line(1, "Paint", std::string(p.label) + " \xC2\xB7 " + carFinishLabel(p.finish), plus(carFinishCost(p.finish)));
    line(2, "Wheels", carRimOf(v.cfg.rims).label, plus(carRimOf(v.cfg.rims).cost));
    line(3, "Plate", v.cfg.plate, v.cfg.custom ? plus(CAR_PLATE_COST) : "Included");
    if (!v.garage.empty()) {
      const float gy = listY + garY - v.scroll;
      heading(ui, colX, gy, u, tone::faint, "MY CARS \xC2\xB7 " + std::to_string(v.garage.size()) + " OF " + std::to_string(v.garageMax));
      for (int i = 0; i < int(v.garage.size()); i++) {
        const auto& g = v.garage[size_t(i)];
        const float ry = carY(i);
        if (ry + carRowH < listY || ry > listY + listH) continue;
        float sx, sy, sw, sh; std::string lb;
        sellRect(i, sx, sy, sw, sh, lb);
        if (hoverCar == i || g.id == v.cfg.id) ui.roundRect(rowX, ry + 1 * u, rowW, carRowH - 2 * u, 9 * u, a(white, hoverCar == i ? 0.1f : 0.05f));
        if (whole(ry, carRowH)) paintSwatch(ui, colX + 14 * u, ry + carRowH / 2, 24 * u, carPaintOf(g.paint), u);
        const std::string what = g.out ? "In your bay" : "Take out";
        const float wr = sx - 14 * u, ww = ui.textLH(wr, ry, carRowH, 13 * u, UiFont::BodySemi, g.out ? tone::green : hoverCar == i ? white : tone::dim, what, UiAlign::Right), tx = colX + 38 * u, avail = wr - ww - 12 * u - tx;
        ui.textLH(tx, ry + 9 * u, 19 * u, 14.5f * u, UiFont::BodyBold, white, ellipsis(ui, g.label, 14.5f * u, UiFont::BodyBold, avail));
        ui.textLH(tx, ry + 28 * u, 17 * u, 12.5f * u, UiFont::BodySemi, tone::faint, ellipsis(ui, g.plate + " \xC2\xB7 " + money(g.value) + " back", 12.5f * u, UiFont::BodySemi, avail));
        const bool armed = v.sellArm == g.plate, hs = hoverSell == i;
        ui.roundRect(sx, sy, sw, sh, 8 * u, armed ? tone::accent : a(white, hs ? 0.2f : 0.09f));
        ui.textLH(sx + sw / 2, sy, sh, 13 * u, UiFont::BodyBold, armed || hs ? white : tone::dim, lb, UiAlign::Center);
      }
    }
    float y = listY + garY + garH - v.scroll;
    for (size_t i = 0; i < terms.size(); i++) {
      if (std::find(termStart.begin(), termStart.end(), int(i)) != termStart.end()) { if (i) y += 6 * u; ui.circle(colX + 3 * u, y + lineH / 2, 2 * u, tone::faint); }
      ui.textLH(colX + 16 * u, y, lineH, 12.5f * u, UiFont::BodyMed, tone::faint, terms[i]);
      y += lineH;
    }
  }
  ui.popClip();
  if (maxScroll > 0) {
    const float sh = std::max(24 * u, listH * listH / contentH), sy = listY + (listH - sh) * v.scroll / maxScroll;
    ui.roundRect(px + pw - 13 * u, sy, 3 * u, sh, 1.5f * u, a(white, 0.28f));
  }
  // the foot: the step's choice, the bill, Back and Next / Buy
  {
    ui.rect(colX, detY, colW, std::max(1.f, d * 0.8f), tone::line);
    const float sw2 = ease((now - v.swapAt) / 0.3), right = colX + colW;
    float ty = detY + 16 * u;
    heading(ui, colX, ty, u, tone::accent, "STEP " + std::to_string(v.step + 1) + " OF 4 \xC2\xB7 " + STEP_ONE[v.step]);
    ty += 18 * u;
    const float tw = ui.textLH(right, ty, 32 * u, 26 * u, UiFont::CondSemiItalic, broke ? tone::accent : tone::amber, money(total), UiAlign::Right, 0.01f);
    const std::string title = v.step == 0 ? carPaintOf(v.cfg.paint).label : v.step == 1 ? carRimOf(v.cfg.rims).label : v.step == 2 ? v.cfg.plate : v.carLabel;
    ui.pushAlpha(0.35f + 0.65f * sw2);
    ui.textLH(colX, ty, 32 * u, 26 * u, UiFont::CondItalic, white, ellipsis(ui, title, 26 * u, UiFont::CondItalic, colW - tw - 16 * u));
    ui.popAlpha();
    ty += 32 * u;
    ui.textLH(right, ty, 18 * u, 12.5f * u, UiFont::BodySemi, tone::faint, extras ? money(v.carPrice) + " + " + money(extras) + " extras" : "The car as it is", UiAlign::Right);
    if (v.step) button(ui, actX, actY, backW, btnH, 15 * u, "Back", hoverBack);
    // white when a press does something, a shake when it does not
    float bx = mainX;
    if (now - v.nopeAt < 0.38) bx += 6 * u * std::sin(float((now - v.nopeAt) / 0.38) * 4 * 3.14159265f);
    button(ui, bx, actY, mainW, btnH, 16 * u, last ? sentence(v.actLabel) : std::string("Next \xC2\xB7 ") + STEP_LABEL[std::min(3, v.step + 1)], ready && !hoverBack, Btn::Plain, ready && !v.typing ? prompts::K(in, "confirm") : "",
           ready ? (hoverMain ? 1.f : 0.94f) : 0.6f);
  }
  ui.popAlpha();
  // the hints
  {
    std::vector<Hint> hs;
    if (nav.usingPad) { hs.push_back({{prompts::K(in, "leftright")}, "Step"}); hs.push_back({{prompts::K(in, "updown")}, "Choose"}); }
    else { hs.push_back({{"\xE2\x86\x90 \xE2\x86\x92"}, "Step"}); hs.push_back({{"\xE2\x86\x91 \xE2\x86\x93"}, "Choose"}); }
    hs.push_back({{prompts::K(in, "cancel")}, "Close"});
    if (!nav.usingPad && v.drag) hs.push_back({{}, "Drag to turn"});
    hints(ui, px + 4 * u, H - 16 * u - ui.kcHeight(u), u, hs, a(white, 0.82f), a(white, 0.5f), W - 20 * u);
  }
  ui.popAlpha();
  return true;
}

} // namespace sl
