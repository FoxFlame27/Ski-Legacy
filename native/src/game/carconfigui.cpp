#include "game/carconfigui.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include "game/uikit.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>

namespace sl {
using ui_color::hex;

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
std::string money(long long v) { return (v < 0 ? "\xE2\x88\x92$" : "$") + uiw::thousands(v < 0 ? -v : v); }
std::string plus(int v) { return v ? "+" + money(v) : std::string("Included"); }
const char* STEP_LABEL[4] = {"Paint", "Wheels", "Plate", "Your car"};
/// "NOT ENOUGH MONEY" -> "Not enough money"
std::string sentence(std::string s) { for (size_t k = 1; k < s.size(); k++) if (static_cast<unsigned char>(s[k]) < 128) s[k] = char(std::tolower(static_cast<unsigned char>(s[k]))); return s; }

/// a sprayed paint sample (the very form a dealer hands you), in its finish
void paintForm(Ui& ui, float x, float y, float w, float h, const CarPaint& p) {
  vec4 c = hex(p.hex);
  if (p.finish == 2) c = kit::mix(c, hex(0xffd6ea), 0.10f);
  kit::product(ui, p.finish == 3 ? "form_matte" : p.finish == 0 ? "form_solid" : "form_metal", x, y, w, h, c);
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
  if (canton) { shape(x, x + w / 2, hex(0xd52b1e)); shape(x + w / 2, x + w, hex(0xf2f2f2)); ui.strokePath({{x, y}, {x + w, y}, {x + w, y + h * 0.6f}, {x + w / 2, y + h}, {x, y + h * 0.6f}}, std::max(1.f, w * 0.05f), hex(0xd52b1e), true); return; }
  shape(x, x + w, hex(0xd52b1e));
  ui.rect(x + w * 0.39f, y + h * 0.42f - h * 0.3f + h * 0.12f, w * 0.22f, h * 0.6f * 0.8f, kit::white);
  ui.rect(x + w * 0.18f, y + h * 0.42f - h * 0.1f + h * 0.02f, w * 0.64f, h * 0.2f, kit::white);
}
} // namespace

bool frameCarConfig(Ui& ui, const UiNav& nav, const Input& in, CarCfgView& v, double dt, double now) {
  using namespace kit;
  const float d = ui.dpr(), k = unit(ui), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) {
    v.openedAt = now;
    if (v.cfg.plate.empty()) v.cfg.plate = randomCarPlate(uint32_t(now * 1000) + 17u);
    if (v.preview) v.preview(v.cfg, v.step);
  }
  if (v.refresh) v.refresh(v);
  v.step = std::clamp(v.step, 0, 3);
  if (v.shownStep != v.step) {   // (a new step: its page from the top, the plate takes the keys)
    v.shownStep = v.step; v.scroll = v.scrollTarget = 0; v.reveal = true; v.stepAt = now;
    v.typing = v.step == 2 && !nav.usingPad; v.selAll = v.typing;
    v.sellArm.clear(); v.carAt = -1; v.onSell = false; v.lift.clear();
  }
  const double age = now - v.openedAt;
  const auto& PAINTS = carPaints();
  const auto& RIMS = carRims();
  const bool last = v.step == 3;
  auto plateKey = [](const std::string& p) { std::string q; for (char c : p) if (c != ' ' && c != '-') q += char(std::toupper(static_cast<unsigned char>(c))); return q; };
  bool plateTaken = false;
  for (const auto& g : v.garage) if (plateKey(g.plate) == plateKey(v.cfg.plate)) plateTaken = true;
  const int extras = carExtras(v.cfg), total = v.carPrice + extras, nCars = int(v.garage.size());
  const bool full = nCars >= v.garageMax, broke = v.money < total;
  const bool ready = !(last && (full || broke || plateTaken));

  // ---- layout: one sheet at the left (never over the car, which stands in the right two thirds): the step's page, the
  // price and the one button torn off at its foot
  const float in0 = settle(age, 0.24), sw = std::min(440 * k, W * 0.42f), sx = std::round(40 * k - (1 - in0) * (sw + 60 * k)), top = 112 * k, bottom = H - 60 * k, pad = 22 * k;
  const float headH = 58 * k, actH = 76 * k, sumH = 78 * k, cx = sx + pad, cw = sw - 2 * pad;
  const float listY = top + headH, actY = bottom - actH, detY = actY - sumH, listH = std::max(60 * k, detY - listY);
  const float backW = v.step ? 66 * k : 0, mainX = sx + backW, mainW = sw - backW;
  v.actLabel = last ? (full ? "GARAGE FULL" : plateTaken ? "PLATE TAKEN" : broke ? "NOT ENOUGH MONEY" : std::string("BUY") + (v.owned ? " ANOTHER" : "") + " FOR " + money(total)) : "NEXT";

  // the step's samples: paints in rows of seven by finish, wheels three across; each with its place in the page
  struct Cell { std::string id; float x = 0, y = 0, w = 0, h = 0; };
  std::vector<Cell> cells;
  struct Head { std::string name, price; float x = 0, y = 0, w = 0; };
  std::vector<Head> heads;
  float contentH = 0;
  int on = 0;
  if (v.step == 0) {
    const float gap = 5 * k, tw = (cw - 6 * gap) / 7, th = 52 * k, hh = 30 * k;
    float y = 56 * k;
    int col = 0, lastF = -1;
    for (const CarPaint& p : PAINTS) {
      if (p.finish != lastF) {
        // (the two pearls and the four mattes share a row)
        if (p.finish == 3) col = 3; else { if (lastF >= 0) y += th + 6 * k; col = 0; y += hh; }
        lastF = p.finish;
        const float hx = cx + float(col) * (tw + gap);
        heads.push_back({carFinishLabel(p.finish), carFinishCost(p.finish) ? "+" + money(carFinishCost(p.finish)) : "Included", hx, y - hh - 2 * k, p.finish == 2 ? 2 * tw + gap + 24 * k : p.finish == 3 ? cx + cw - hx : cw});
      }
      if (v.cfg.paint == p.id) on = int(cells.size());
      cells.push_back({p.id, cx + float(col) * (tw + gap), y, tw, th});
      col++;
    }
    contentH = y + th + 8 * k;
  } else if (v.step == 1) {
    const float gap = 10 * k, tw = (cw - 2 * gap) / 3, th = std::min(tw + 6 * k, (listH - 62 * k - gap - 12 * k) / 2 > 90 * k ? (listH - 62 * k - gap - 12 * k) / 2 : tw);
    for (size_t i = 0; i < RIMS.size(); i++) {
      if (v.cfg.rims == RIMS[i].id) on = int(i);
      cells.push_back({RIMS[i].id, cx + float(i % 3) * (tw + gap), 62 * k + float(i / 3) * (th + gap), tw, th});
    }
    contentH = cells.back().y + th + 12 * k;
  }
  const int n = int(cells.size());
  // the plate step's pieces
  const float plH = 92 * k, plY = listY + 26 * k, rndY = plY + plH + 18 * k, rndH = 48 * k, rndW = std::min(cw, 190 * k);
  // the last page: what you chose, your other cars
  const float lineH = 42 * k, garY = 16 * k + 4 * lineH + 14 * k, garHead = 40 * k, carRowH = 74 * k;
  const std::vector<std::string> terms = last ? uiw::wrap(ui, "Yours for good. It waits in your bay here, and we take it back for half of what you paid.", 20 * k, UiFont::Cond, cw) : std::vector<std::string>();
  if (last) contentH = garY + (nCars ? garHead + float(nCars) * carRowH + 10 * k : 0) + float(terms.size()) * 25 * k + 12 * k;
  const float maxScroll = std::max(0.f, contentH - listH);

  // ---- input (the key that opened it is not its first choice)
  auto snd = [&](const char* q) { if (v.sound) v.sound(q); };
  auto changed = [&]() { if (v.preview) v.preview(v.cfg, v.step); v.swapAt = now; };
  auto go = [&](int i) { i = std::clamp(i, 0, 3); if (i == v.step) return; v.step = i; snd("tick"); if (v.preview) v.preview(v.cfg, v.step); };
  auto pick = [&](int i) {
    if (i < 0 || i >= n) return;
    std::string& key = v.step == 0 ? v.cfg.paint : v.cfg.rims;
    if (key == cells[size_t(i)].id) return;
    key = cells[size_t(i)].id; on = i; v.reveal = true; snd("tick"); changed();
  };
  // (the sample over / under the chosen one: the nearest by its middle, one row on)
  auto rowStep = [&](int dir) {
    const Cell& c = cells[size_t(on)];
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < n; i++) {
      const Cell& q = cells[size_t(i)];
      const float dy = (q.y - c.y) * float(dir);
      if (dy < c.h * 0.5f) continue;
      const float m = dy * 10 + std::fabs(q.x - c.x);
      if (m < bd) { bd = m; best = i; }
    }
    if (best >= 0) pick(best);
  };
  bool closeNow = false, bought = false;
  std::string doTakeOut, doSell;
  auto rent = [&]() {
    if (full) { v.nopeAt = now; snd("error"); if (v.flashBad) v.flashBad("Your garage is full (" + std::to_string(v.garageMax) + " cars): sell one first"); return; }
    if (plateTaken) { v.nopeAt = now; snd("error"); go(2); return; }
    if (broke) { v.nopeAt = now; snd("error"); return; }
    bought = true;
  };
  auto next = [&]() { if (v.step < 3) go(v.step + 1); else rent(); };
  auto randomPlate = [&]() { v.cfg.plate = randomCarPlate(uint32_t(now * 1000) ^ uint32_t(v.frames * 7919)); v.cfg.custom = false; v.selAll = v.typing; snd("tick"); changed(); };
  auto sellCar = [&](int i) { const auto& g = v.garage[size_t(i)]; if (v.sellArm != g.plate) { v.sellArm = g.plate; snd("tick"); } else doSell = g.plate; };
  auto outCar = [&](int i) { const auto& g = v.garage[size_t(i)]; if (g.out) { v.nopeAt = now; snd("error"); } else doTakeOut = g.plate; };
  v.frames++;
  v.carAt = std::min(v.carAt, nCars - 1);
  const int stepWas = v.step;
  if (v.frames > 1) {
    bool esc = false, enter = false, blur = false, back = false;
    for (platform::Key q : nav.keys) {
      if (q == platform::Key::Escape) esc = true;
      if (q == platform::Key::Enter) enter = true;
      if (q == platform::Key::ArrowUp || q == platform::Key::ArrowDown || q == platform::Key::Tab) blur = true;
      if (q == platform::Key::Backspace) back = true;
    }
    if (v.typing && !nav.usingPad) {
      // the plate takes what you type (W A S D and Backspace are text here, not steps)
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
    else if (nav.tabPrev) go(v.step - 1);
    else if (nav.tabNext) go(v.step + 1);
    else if (n && nav.left) pick((on + n - 1) % n);
    else if (n && nav.right) pick((on + 1) % n);
    else if (n && nav.up) rowStep(-1);
    else if (n && nav.down) rowStep(1);
    else if (v.step == 2 && (nav.up || nav.down)) randomPlate();
    else if (last && nav.up) { if (v.carAt >= 0) v.carAt--; v.onSell = false; v.sellArm.clear(); v.reveal = true; }
    else if (last && nav.down) { if (v.carAt < nCars - 1) v.carAt++; v.onSell = false; v.sellArm.clear(); v.reveal = true; }
    else if (last && v.carAt >= 0 && (nav.right || (nav.left && v.onSell))) { v.onSell = nav.right; v.sellArm.clear(); }
    else if (nav.left) go(v.step - 1);
    else if (nav.right) go(v.step + 1);
    else if (nav.confirm) { if (last && v.carAt >= 0) { if (v.onSell) sellCar(v.carAt); else outCar(v.carAt); } else next(); }
  }
  auto inside = [&](float rx, float ry, float rw, float rh) { return nav.mouse.x >= rx && nav.mouse.x <= rx + rw && nav.mouse.y >= ry && nav.mouse.y <= ry + rh; };
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad, inList = mouseOk && inside(sx, listY, sw, listH);
  const float chip = 34 * k, chipX = sx + sw - pad - 4 * chip - 3 * 5 * k;
  int hoverCell = -1, hoverTab = -1, hoverSum = -1, hoverOut = -1, hoverSell = -1;
  for (int i = 0; i < 4; i++) if (mouseOk && inside(chipX + float(i) * (chip + 5 * k), top + 6 * k, chip, headH - 12 * k)) hoverTab = i;
  if (inList) for (int i = 0; i < n; i++) if (inside(cells[size_t(i)].x, listY + cells[size_t(i)].y - v.scroll, cells[size_t(i)].w, cells[size_t(i)].h)) hoverCell = i;
  auto carY = [&](int i) { return listY + garY + garHead + float(i) * carRowH - v.scroll; };
  const float btnH = 34 * k, btnOut = 88 * k, btnSell = 58 * k;
  if (last && inList) {
    for (int q = 1; q < 4; q++) if (inside(sx, listY + 16 * k + float(q) * lineH - v.scroll, sw, lineH)) hoverSum = q - 1;
    for (int i = 0; i < nCars; i++) if (inside(sx, carY(i), sw, carRowH)) {
      const bool armed = v.sellArm == v.garage[size_t(i)].plate;
      if (nav.mouse.x >= sx + sw - pad - btnSell - (armed ? btnOut + 6 * k : 0)) hoverSell = i;
      else if (nav.mouse.x >= sx + sw - pad - btnSell - btnOut - 6 * k) hoverOut = i;
    }
  }
  const bool hoverMain = mouseOk && inside(mainX, actY, mainW, actH), hoverBack = v.step > 0 && mouseOk && inside(sx, actY, backW, actH);
  const bool hoverPlate = v.step == 2 && mouseOk && inside(cx, plY, cw, plH), hoverRnd = v.step == 2 && mouseOk && inside(cx, rndY, rndW, rndH);
  if (nav.wheel != 0 && inList) v.scrollTarget = std::clamp(v.scrollTarget - nav.wheel * 56 * k, 0.f, maxScroll);
  if (std::fabs(nav.stickR.y) > 0.2f) v.scrollTarget = std::clamp(v.scrollTarget + nav.stickR.y * float(dt) * 900 * k, 0.f, maxScroll);
  if (nav.click && mouseOk && v.frames > 1 && stepWas == v.step) {
    if (hoverTab >= 0) go(hoverTab);
    else if (hoverMain) next();
    else if (hoverBack) go(v.step - 1);
    else if (hoverCell >= 0) {
      if (hoverCell == v.lastClickRow && now - v.lastClickAt < 0.4 && hoverCell == on) next();   // (dblclick: the next step)
      else pick(hoverCell);
      v.lastClickRow = hoverCell; v.lastClickAt = now;
    }
    else if (hoverRnd) randomPlate();
    else if (hoverPlate) { v.typing = true; v.selAll = true; }
    else if (hoverSum >= 0) go(hoverSum);
    else if (hoverSell >= 0) { v.carAt = hoverSell; v.onSell = true; sellCar(hoverSell); }
    else if (hoverOut >= 0) { v.carAt = hoverOut; v.onSell = false; outCar(hoverOut); }
    else if (v.step == 2) v.typing = false;
  }
  // dragging right of the sheet turns the car
  if (mouseOk && nav.mouseDown && nav.mouse.x > sx + sw + 20 * k) {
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
  if (v.reveal) {
    v.reveal = false;
    float y0 = 0, y1 = 0;
    if (n) { y0 = on < 7 ? 0 : cells[size_t(on)].y - 36 * k; y1 = cells[size_t(on)].y + cells[size_t(on)].h + 12 * k; }
    else if (v.carAt >= 0) { y0 = garY + float(v.carAt) * carRowH; y1 = garY + garHead + float(v.carAt + 1) * carRowH + 8 * k; }
    if (y1 > 0) { if (y0 < v.scrollTarget) v.scrollTarget = y0; else if (y1 > v.scrollTarget + listH) v.scrollTarget = y1 - listH; }
    else if (last) v.scrollTarget = 0;
  }
  v.scrollTarget = std::clamp(v.scrollTarget, 0.f, maxScroll);
  v.scroll = std::clamp(v.scroll, 0.f, maxScroll);
  v.scroll += (v.scrollTarget - v.scroll) * float(1 - std::exp(-dt * 14));
  if (int(v.lift.size()) != n) { v.lift.assign(size_t(n), 0.f); if (n) v.lift[size_t(on)] = 1; }
  for (int i = 0; i < n; i++) follow(v.lift[size_t(i)], i == on ? 1.f : hoverCell == i ? 0.4f : 0.f, dt, 16);

  // ---- draw
  {
    const float bw = banner(ui, 40 * k, 34 * k, 62 * k, 50 * k, "Autohaus", blue), mw = 40 * k + ui.textWidth(money(v.money), 40 * k, UiFont::CondHeavy) + 80 * k;
    std::string car = v.carLabel;
    const float cf = fitSize(ui, car, 34 * k, 24 * k, UiFont::CondItalic, W - 40 * k - bw - mw - 60 * k);
    banner(ui, 40 * k + bw - 62 * k * uiw::LEAN + 8 * k, 34 * k, 62 * k, cf, car, white, 26 * k, ink);
    kit::money(ui, W - 40 * k, 34 * k, k, v.money);
  }
  sheet(ui, sx, top, sw, bottom - top, k, white, 1.4f);
  ui.roundRect(sx, top, sw, headH, 0, blue);
  ui.textLH(cx, top, headH, 42 * k, UiFont::CondHeavy, white, STEP_LABEL[v.step]);
  for (int i = 0; i < 4; i++) {
    const float x = chipX + float(i) * (chip + 5 * k), h = 32 * k, y = top + (headH - h) / 2, l = h * uiw::LEAN * 0.5f;
    if (i == v.step || hoverTab == i) ui.polyAA({vec2(x + l, y), vec2(x + chip + l, y), vec2(x + chip - l, y + h), vec2(x - l, y + h)}, i == v.step ? white : blueDeep);
    ui.textLH(x + chip / 2, y, h, 25 * k, UiFont::CondItalic, i == v.step ? blue : white, std::to_string(i + 1), UiAlign::Center);
  }
  ui.pushClip(sx - 8 * k, listY, sw + 16 * k, listH);
  const float page = settle(now - v.stepAt, 0.18), oy = (1 - page) * 10 * k - v.scroll;
  ui.pushAlpha(0.2f + 0.8f * page);
  if (n) {
    const std::string name = v.step == 0 ? carPaintOf(v.cfg.paint).label : carRimOf(v.cfg.rims).label, price = v.step == 0 ? plus(carFinishCost(carPaintOf(v.cfg.paint).finish)) : plus(carRimOf(v.cfg.rims).cost);
    const float pw = ui.textLH(cx + cw, listY + oy + 10 * k, 48 * k, 26 * k, UiFont::CondBold, ink, price, UiAlign::Right);
    std::string nm = name;
    const float nf = fitSize(ui, nm, 38 * k, 26 * k, UiFont::CondHeavy, cw - pw - 14 * k);
    ui.textLH(cx, listY + oy + 10 * k, 48 * k, nf, UiFont::CondHeavy, ink, nm);
    for (const Head& h : heads) {
      const float w = ui.textLH(h.x, listY + h.y + oy, 32 * k, 22 * k, UiFont::CondItalic, blue, h.name);
      ui.textLH(h.x + w + 8 * k, listY + h.y + oy, 32 * k, 20 * k, UiFont::Cond, quiet, h.price);
    }
    for (int pass = 0; pass < 2; pass++)
      for (int i = 0; i < n; i++) {
        if ((i == on) != (pass == 1)) continue;
        const Cell& c = cells[size_t(i)];
        const float f = v.lift[size_t(i)], g = 6 * k * f, x = c.x - g, y = listY + c.y + oy - g, w = c.w + 2 * g, h = c.h + 2 * g;
        if (y > listY + listH || y + h < listY) continue;
        if (f > 0.02f) sheet(ui, x, y, w, h, k, mix(paper, blue, f), 0.8f * f); else if (v.step == 1) ui.roundRect(x, y, w, h, 0, paper);
        if (v.step == 0) paintForm(ui, x + w * 0.05f, y + h * 0.05f, w * 0.90f, h * 0.90f, PAINTS[size_t(i)]);
        else product(ui, "wheel", x + w * 0.06f, y + h * 0.06f, w * 0.88f, h * 0.88f, i == 0 ? hex(0xc9ced4) : hex(RIMS[size_t(i)].hex));
      }
  } else if (v.step == 2) {
    // the plate: pressed tin, black condensed letters, the shields at its ends; you type straight on it
    ui.roundRect(cx + 4 * k, plY + 5 * k + oy, cw, plH, 7 * k, vec4(0.035f, 0.055f, 0.110f, 0.34f));
    ui.roundRect(cx, plY + oy, cw, plH, 7 * k, hex(0x15171a));
    ui.roundRect(cx + 3 * k, plY + oy + 3 * k, cw - 6 * k, plH - 6 * k, 4.5f * k, hex(0xf4f4f0));
    shield(ui, cx + 16 * k, plY + oy + (plH - 38 * k) / 2, 30 * k, 38 * k, false);
    shield(ui, cx + cw - 46 * k, plY + oy + (plH - 38 * k) / 2, 30 * k, 38 * k, true);
    {
      const float fieldX = cx + 54 * k, fieldW = cw - 108 * k, mx = fieldX + fieldW / 2;
      float fs = 64 * k, tw = ui.textWidth(v.cfg.plate, fs, UiFont::CondBold, 0.04f);
      if (tw > fieldW) { fs *= fieldW / tw; tw = fieldW; }
      if (v.typing && v.selAll && !v.cfg.plate.empty()) ui.rect(mx - tw / 2 - 2 * k, plY + oy + (plH - 66 * k) / 2, tw + 4 * k, 66 * k, hex(0xb4d5fe));
      ui.textLH(mx + fs * 0.02f, plY + oy, plH, fs, UiFont::CondBold, hex(0x121212), v.cfg.plate, UiAlign::Center, 0.04f);
      if (v.typing && !v.selAll && std::fmod(now, 1.0) < 0.55) ui.rect(mx + tw / 2 + 2 * k, plY + oy + (plH - fs * 0.86f) / 2, std::max(d, 2 * k), fs * 0.86f, hex(0x121212));
    }
    ui.roundRect(cx, rndY + oy, rndW, rndH, 0, hoverRnd ? blue : ink);
    ui.textLH(cx + rndW / 2, rndY + oy, rndH, 25 * k, UiFont::CondBold, white, "Another number", UiAlign::Center);
    ui.textLH(cx + cw, rndY + oy, rndH, 26 * k, UiFont::CondBold, ink, v.cfg.custom ? plus(CAR_PLATE_COST) : "Included", UiAlign::Right);
    const std::string note = plateTaken ? "One of your cars wears " + v.cfg.plate + " already. Type another." : nav.usingPad ? "Your own words on it: type them on a keyboard, $1,000." : "Or type your own: up to 8 letters and digits, " + money(CAR_PLATE_COST) + ".";
    para(ui, cx, rndY + oy + rndH + 18 * k, cw, 23 * k, 29 * k, UiFont::Cond, plateTaken ? red : ink, note, 4);
  } else {
    // what you chose and what it costs, like a bill; your other cars, each as itself
    const CarPaint& p = carPaintOf(v.cfg.paint);
    auto line = [&](int q, const std::string& name, const std::string& price, bool own) {
      const float y = listY + 16 * k + float(q) * lineH + oy;
      if (y + lineH < listY || y > listY + listH) return;
      const float w = ui.textLH(cx + cw, y, lineH, 25 * k, own ? UiFont::CondBold : UiFont::Cond, own ? ink : quiet, price, UiAlign::Right);
      float tx = cx;
      if (q == 1) { paintForm(ui, tx, y + 4 * k, 34 * k, lineH - 8 * k, p); tx += 42 * k; }
      if (q == 2) { product(ui, "wheel", tx, y + 3 * k, 36 * k, lineH - 6 * k, v.cfg.rims == "orig" ? hex(0xc9ced4) : hex(carRimOf(v.cfg.rims).hex)); tx += 42 * k; }
      ui.textLH(tx, y, lineH, 25 * k, UiFont::CondBold, hoverSum == q - 1 && q ? blue : ink, uiw::ellipsis(ui, name, 25 * k, UiFont::CondBold, cx + cw - w - 12 * k - tx));
    };
    line(0, v.carLabel, money(v.carPrice), true);
    line(1, p.label, plus(carFinishCost(p.finish)), carFinishCost(p.finish) > 0);
    line(2, carRimOf(v.cfg.rims).label, plus(carRimOf(v.cfg.rims).cost), carRimOf(v.cfg.rims).cost > 0);
    line(3, "Plate " + v.cfg.plate, v.cfg.custom ? plus(CAR_PLATE_COST) : "Included", v.cfg.custom);
    float y = listY + garY + oy;
    perforation(ui, cx, cx + cw, y - 4 * k, k, alpha(ink, 0.45f));
    if (nCars) {
      ui.textLH(cx, y, garHead, 28 * k, UiFont::CondItalic, blue, "Your garage");
      ui.textLH(cx + cw, y, garHead, 22 * k, UiFont::Cond, quiet, std::to_string(nCars) + " of " + std::to_string(v.garageMax), UiAlign::Right);
      for (int i = 0; i < nCars; i++) {
        const auto& g = v.garage[size_t(i)];
        const float ry = carY(i) + (1 - page) * 10 * k;
        if (ry + carRowH < listY || ry > listY + listH) continue;
        const bool sel = v.carAt == i, armed = v.sellArm == g.plate, so = (sel && !v.onSell) || hoverOut == i, ss = (sel && v.onSell) || hoverSell == i;
        const float bx1 = cx + cw, by = ry + (carRowH - btnH) / 2;
        float right = bx1 - btnSell - btnOut - 6 * k;
        if (armed) {
          ui.roundRect(right, by, bx1 - right, btnH, 0, red);
          ui.textLH((right + bx1) / 2, by, btnH, 21 * k, UiFont::CondBold, white, "Sell for " + money(g.value) + "?", UiAlign::Center);
        } else {
          ui.roundRect(bx1 - btnSell, by, btnSell, btnH, 0, ss ? blue : ink);
          ui.textLH(bx1 - btnSell / 2, by, btnH, 21 * k, UiFont::CondBold, white, "Sell", UiAlign::Center);
          if (g.out) ui.textLH(bx1 - btnSell - 12 * k, by, btnH, 20 * k, UiFont::CondBold, green, "In your bay", UiAlign::Right);
          else { ui.roundRect(right, by, btnOut, btnH, 0, so ? blue : ink); ui.textLH(right + btnOut / 2, by, btnH, 21 * k, UiFont::CondBold, white, "Take out", UiAlign::Center); }
        }
        const vec4 body = hex(carPaintOf(g.paint).hex);
        float tx = cx;
        if (has(g.id)) { product(ui, g.id, cx - 4 * k, ry + 4 * k, 98 * k, carRowH - 8 * k, body); tx += 100 * k; }
        else { paintForm(ui, cx, ry + 14 * k, 52 * k, carRowH - 28 * k, carPaintOf(g.paint)); tx += 60 * k; }
        const float avail = right - 10 * k - tx;
        // (a long name whole: a little smaller, then on two lines, the plate under them)
        const float wide = ui.textWidth(g.label, 24 * k, UiFont::CondBold), fs = wide > avail ? std::max(20 * k, 24 * k * avail / wide) : 24 * k;
        const size_t cut = wide * fs / (24 * k) > avail + 0.5f ? g.label.find_first_of(" -", 3) : std::string::npos;
        if (cut != std::string::npos) {
          const bool dash = g.label[cut] == '-';
          std::string a = g.label.substr(0, cut + (dash ? 1 : 0)), b = g.label.substr(cut + 1);
          for (size_t q = b.find(' '); q != std::string::npos; q = b.find(' ')) {   // (as much as goes on the first line)
            const std::string more = a + (dash ? "" : " ") + b.substr(0, q);
            if (ui.textWidth(more, 21 * k, UiFont::CondBold) > avail) break;
            a = more; b = b.substr(q + 1); break;
          }
          ui.textLH(tx, ry + 3 * k, 22 * k, 21 * k, UiFont::CondBold, sel ? blue : ink, uiw::ellipsis(ui, a, 21 * k, UiFont::CondBold, avail));
          ui.textLH(tx, ry + 23 * k, 22 * k, 21 * k, UiFont::CondBold, sel ? blue : ink, uiw::ellipsis(ui, b, 21 * k, UiFont::CondBold, avail));
        } else ui.textLH(tx, ry + 10 * k, 28 * k, fs, UiFont::CondBold, sel ? blue : ink, uiw::ellipsis(ui, g.label, fs, UiFont::CondBold, avail));
        ui.textLH(tx, ry + (cut != std::string::npos ? 43 : 37) * k, 24 * k, 20 * k, UiFont::Cond, quiet, uiw::ellipsis(ui, g.plate, 20 * k, UiFont::Cond, avail));
      }
      y += garHead + float(nCars) * carRowH + 10 * k;
    }
    for (const std::string& t : terms) { ui.textLH(cx, y + 4 * k, 25 * k, 20 * k, UiFont::Cond, quiet, t); y += 25 * k; }
  }
  ui.popAlpha();
  ui.popClip();
  if (maxScroll > 1) { const float bh = std::max(24 * k, listH * listH / contentH); ui.rect(sx + sw - 7 * k, listY + (listH - bh) * v.scroll / maxScroll, 5 * k, bh, ink); }
  // torn off at the foot: the price, the one button
  {
    ui.roundRect(sx, detY, sw, sumH, 0, white);
    perforation(ui, sx + 10 * k, sx + sw - 10 * k, detY, k, alpha(ink, 0.45f));
    std::string pr = money(total);
    const float pf = fitSize(ui, pr, 66 * k, 44 * k, UiFont::CondHeavy, cw * 0.62f), pw = ui.textLH(cx, detY + 2 * k, sumH, pf, UiFont::CondHeavy, broke ? red : ink, pr);
    const std::string say = broke ? "You have " + money(v.money) : extras ? "with " + money(extras) + " of extras" : "";
    if (!say.empty()) ui.textLH(cx + cw, detY + 8 * k, sumH, 22 * k, UiFont::Cond, quiet, uiw::ellipsis(ui, say, 22 * k, UiFont::Cond, cw - pw - 14 * k), UiAlign::Right);
    if (v.step) { ui.roundRect(sx, actY, backW - 2 * k, actH, 0, hoverBack ? blue : ink); chevron(ui, sx + backW / 2 - 2 * k, actY + actH / 2, 26 * k, 6 * k, white, -1); }
    // (a shake when a press does nothing)
    const float shake = now - v.nopeAt < 0.38 ? 6 * k * std::sin(float((now - v.nopeAt) / 0.38) * 4 * 3.14159265f) : 0.f;
    static const char* NEXT[4] = {"Next: wheels", "Next: the plate", "Next: your car", ""};
    action(ui, mainX + shake, actY, mainW, actH, 38 * k, last ? sentence(v.actLabel) : NEXT[v.step], ready ? prompts::K(in, "confirm") : "", hoverMain, !ready);
  }
  {
    std::vector<Key> ks;
    if (n) ks.push_back({{"\xE2\x86\x90", "\xE2\x86\x91", "\xE2\x86\x93", "\xE2\x86\x92"}, "Choose"});
    if (v.step == 2 && !v.typing) ks.push_back({{"\xE2\x86\x91", "\xE2\x86\x93"}, "Another number"});
    if (last && nCars) ks.push_back({{"\xE2\x86\x91", "\xE2\x86\x93"}, "Your garage"});
    if (!v.typing) ks.push_back({nav.usingPad ? std::vector<std::string>{prompts::padGlyph(4, in.padFamily()), prompts::padGlyph(5, in.padFamily())} : std::vector<std::string>{"Q", "E"}, "Step"});
    ks.push_back({{prompts::K(in, "cancel")}, "Close"});
    if (!nav.usingPad && v.drag) ks.push_back({{"Mouse"}, "Turn the car"});
    keys(ui, k, ks);
  }
  return true;
}

} // namespace sl
