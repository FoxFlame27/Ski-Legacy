#include "game/shopui.h"
#include "core/prompts.h"
#include "game/uikit.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>

namespace sl {
using ui_color::hex;

void drawGarment(Ui& ui, const std::string& slot, const std::string& who, uint32_t colour, float x, float y, float w, float h, float alpha, int64_t second) {
  const std::string n = slot == "jacket" || slot == "trousers" ? slot + "_" + who : slot;
  // (a dyed cloth is never quite black nor a pure white: the light needs something to play on)
  auto dye = [&](uint32_t v) { vec4 c = hex(v); for (int i = 0; i < 3; i++) (&c.x)[i] = 0.07f + 0.93f * (&c.x)[i]; c.w = alpha; return c; };
  kit::product(ui, n, x, y, w, h, dye(colour), slot == "helmet" || slot == "goggles", second >= 0 ? dye(uint32_t(second)) : vec4(0));
}

namespace {
enum class Dept { Jacket, Trousers, Helmet, Goggles, Kit, Skis, Other };
Dept deptOf(const ShopView& v) {
  if (v.tab < 0 || size_t(v.tab) >= v.tabs.size()) return Dept::Other;
  const std::string& o = v.tabs[size_t(v.tab)].one;
  return o == "JACKET" ? Dept::Jacket : o == "TROUSERS" ? Dept::Trousers : o == "HELMET" ? Dept::Helmet : o == "GOGGLE LENS" ? Dept::Goggles : o == "FULL KIT" ? Dept::Kit : o == "SKIS" ? Dept::Skis : Dept::Other;
}
/// what the skiers wear as they come (skier_blue, skier_drip)
uint32_t originalOf(Dept d, bool man) {
  switch (d) {
    case Dept::Jacket: return man ? 0x2b2935 : 0x0d62b4;
    case Dept::Trousers: return man ? 0x8b9199 : 0xe9eef3;
    case Dept::Helmet: return man ? 0x2c2d2f : 0x2f9fe0;
    default: return man ? 0xf0308a : 0xe62fd0;
  }
}
/// one piece in the box (x, y, w, h); hung pieces fill it from the top, a kit is its pieces worn over each other
void piece(Ui& ui, const ShopView& v, Dept d, const ShopRow& r, float x, float y, float w, float h, float alpha = 1) {
  if (!r.pic.empty()) { kit::picture(ui, r.pic, x, y, w, h, vec4(1, 1, 1, alpha), true); return; }
  const uint32_t c = r.swatch == 0 ? originalOf(d, v.who == "drip") : r.a;
  if (d == Dept::Kit && r.stripes.size() >= 5) {
    drawGarment(ui, "trousers", v.who, r.stripes[2], x + w * 0.16f, y + h * 0.33f, w * 0.68f, h * 0.67f, alpha);
    drawGarment(ui, "jacket", v.who, r.stripes[0], x + w * 0.06f, y, w * 0.88f, h * 0.70f, alpha, r.stripes[1]);
    drawGarment(ui, "helmet", v.who, r.stripes[3], x + w * 0.60f, y + h * 0.52f, w * 0.42f, h * 0.32f, alpha);
    drawGarment(ui, "goggles", v.who, r.stripes[4], x + w * 0.58f, y + h * 0.76f, w * 0.42f, h * 0.24f, alpha);
    return;
  }
  drawGarment(ui, d == Dept::Trousers ? "trousers" : d == Dept::Helmet ? "helmet" : d == Dept::Goggles ? "goggles" : "jacket", v.who, c, x, y, w, h, alpha, r.swatch == 0 ? int64_t(0x1c2230) : int64_t(r.b));
}
} // namespace

bool frameShop(Ui& ui, const UiNav& nav, const Input& in, ShopView& v, double dt, double now) {
  using namespace kit;
  const float d = ui.dpr(), k = unit(ui), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) { v.openedAt = now; if (v.rebuild) v.rebuild(v); v.reveal = true; }
  const double age = now - v.openedAt;
  int n = int(v.rows.size());
  v.focus = n ? std::clamp(v.focus, 0, n - 1) : 0;
  const Dept dept = deptOf(v);
  const bool skis = dept == Dept::Skis, live = bool(v.drag), shelf = dept == Dept::Helmet || dept == Dept::Goggles;
  const float in0 = settle(age, 0.25), m = 40 * k;

  // ---- layout
  // the departments' board
  const float listX = std::round(m - 320 * k * (1 - in0)), listY = std::round(116 * k), listW = 216 * k, listRow = 50 * k, listH = float(v.tabs.size()) * listRow + 16 * k;
  // the goods: a row along the foot of the picture (skis: the whole wall)
  const float keysH = 40 * k, cardH = (skis ? 38 : 64) * k, cardY = H - keysH - 16 * k - cardH;
  const float slotW = skis ? std::clamp((W - m - listX - listW - 34 * k) / float(std::max(1, n)), 78 * k, 124 * k) : (dept == Dept::Kit ? 150 : 134) * k, goodsH = skis ? std::max(300 * k, cardY - 8 * k - 292 * k) : (dept == Dept::Kit ? 200 : 172) * k;
  const float goodsX0 = skis ? listX + listW + 34 * k : 0, goodsW = W - goodsX0;
  const float goodsY = cardY - 10 * k - goodsH;   // (the rail's height for what hangs, the top of what stands)
  const float total = float(n) * slotW, pad = skis ? 0 : m, avail = goodsW - 2 * pad - (skis ? m : 0), maxScroll = std::max(0.f, total - avail);
  const float first = goodsX0 + pad + (maxScroll > 0 ? 0.f : (skis ? 0.f : (avail - total) / 2));
  // the placard (skis: a ticket above them)
  const float pw = skis ? W - m - goodsX0 : 372 * k, px = skis ? goodsX0 : W - m - pw, py = 116 * k;
  const ShopRow* cur = n ? &v.rows[size_t(v.focus)] : nullptr;
  const bool broke = cur && !cur->owned && v.money < cur->price, ready = cur && !cur->worn && !broke;

  // ---- input
  auto act = [&]() {
    // (looked up afresh: a department changed in the same frame has new rows)
    if (v.focus < 0 || size_t(v.focus) >= v.rows.size()) return;
    const ShopRow& r = v.rows[size_t(v.focus)];
    if (r.worn) return;
    if (!r.owned && v.money < r.price) { v.nopeAt = now; if (v.act) v.act(v, v.focus); return; }   // (the purchase is refused where money is spent: its flash)
    int f = v.focus;
    if (v.act) v.act(v, f);
    if (v.rebuild) v.rebuild(v);
    v.popAt = now;
  };
  bool swapped = false;
  auto setTab = [&](int t) {
    int nt = int(v.tabs.size());
    if (!nt) return;
    v.tab = ((t % nt) + nt) % nt;
    if (v.rebuild) v.rebuild(v);
    v.focus = 0;
    for (size_t i = 0; i < v.rows.size(); i++) if (v.rows[i].worn) v.focus = int(i);
    v.scroll = v.scrollTarget = 0; v.reveal = true; v.swapAt = now;
    v.lift.clear();
    swapped = true;
  };
  bool closeNow = false;
  v.frames++;
  if (v.frames > 1) {
    if (nav.cancel || nav.menu) closeNow = true;
    else if (nav.left && n) { v.focus = (v.focus + n - 1) % n; v.reveal = true; v.swapAt = now; }
    else if (nav.right && n) { v.focus = (v.focus + 1) % n; v.reveal = true; v.swapAt = now; }
    else if (nav.up || nav.tabPrev) setTab(v.tab - 1);
    else if (nav.down || nav.tabNext) setTab(v.tab + 1);
    else if (nav.confirm) act();
  }
  auto inside = [&](float rx, float ry, float rw, float rh) { return nav.mouse.x >= rx && nav.mouse.x <= rx + rw && nav.mouse.y >= ry && nav.mouse.y <= ry + rh; };
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  int hoverRow = -1, hoverTab = -1;
  for (int i = 0; i < int(v.tabs.size()); i++) if (mouseOk && inside(listX, listY + 8 * k + float(i) * listRow, listW, listRow)) hoverTab = i;
  if (mouseOk && hoverTab < 0 && nav.mouse.y >= goodsY - 12 * k && nav.mouse.y <= cardY + cardH && nav.mouse.x >= goodsX0)
    for (int i = 0; i < n; i++) { const float sx = first + float(i) * slotW - v.scroll; if (nav.mouse.x >= sx && nav.mouse.x < sx + slotW) hoverRow = i; }

  // the placard's own layout (its height follows the notes), before the clicks
  std::vector<std::string> notes;
  float nameFs = 46 * k;
  std::vector<std::string> nameL;
  const float in2 = 26 * k;
  auto placard = [&](const ShopRow* r) {
    notes.clear(); nameL.clear();
    if (!r) return 0.f;
    if (skis) return 146 * k;
    nameL = uiw::wrap(ui, r->name, nameFs, UiFont::CondHeavy, pw - 2 * in2);
    if (nameL.size() > 2) { nameFs = 36 * k; nameL = uiw::wrap(ui, r->name, nameFs, UiFont::CondHeavy, pw - 2 * in2); }
    if (nameL.size() > 2) { nameL.resize(2); nameL[1] = uiw::ellipsis(ui, nameL[1] + "...", nameFs, UiFont::CondHeavy, pw - 2 * in2); }
    for (const std::string& nt : r->notes) for (const std::string& l : uiw::wrap(ui, nt, 20 * k, UiFont::Cond, pw - 2 * in2)) if (notes.size() < 3) notes.push_back(l);
    return 24 * k + float(nameL.size()) * nameFs * 0.98f + 32 * k + float(notes.size()) * 25 * k + (r->worn ? 74 : 96) * k + 74 * k;
  };
  const float ph = placard(cur), actH = 74 * k;
  const float actW = skis ? 300 * k : pw, actX = skis ? px + pw - actW : px, actY = skis ? py : py + ph - actH, actHH = skis ? ph : actH;
  const bool hoverBtn = mouseOk && cur && inside(actX, actY, actW, actHH);
  if (nav.wheel != 0 && mouseOk) v.scrollTarget -= nav.wheel * 90 * k;
  if (std::fabs(nav.stickR.y) > 0.2f) v.scrollTarget += nav.stickR.y * float(dt) * 900 * k;
  if (nav.click && mouseOk && v.frames > 1 && !swapped) {
    if (hoverTab >= 0) { if (hoverTab != v.tab) setTab(hoverTab); }
    else if (hoverBtn) act();
    else if (hoverRow >= 0) {
      if (hoverRow == v.lastClickRow && now - v.lastClickAt < 0.4 && hoverRow == v.focus) act();   // (a double click: buy / wear)
      else if (hoverRow != v.focus) { v.focus = hoverRow; v.swapAt = now; }
      v.lastClickRow = hoverRow; v.lastClickAt = now;
    }
  }
  // a drag over the skier turns it
  const bool onSkier = mouseOk && hoverTab < 0 && hoverRow < 0 && !hoverBtn && nav.mouse.y < goodsY;
  if (v.drag && mouseOk && nav.mouseDown && (onSkier || v.dragX >= 0)) { if (v.dragX >= 0) v.drag((nav.mouse.x - v.dragX) / d); v.dragX = nav.mouse.x; }
  else v.dragX = -1;
  if (v.drag && std::fabs(nav.stickR.x) > 0.2f) v.drag(nav.stickR.x * float(dt) * 260);
  if (closeNow) { if (v.closed) v.closed(); return false; }
  if (swapped) { n = int(v.rows.size()); v.focus = n ? std::clamp(v.focus, 0, n - 1) : 0; }
  const float maxS = swapped ? 1e9f : maxScroll;
  if (v.reveal && n && !swapped) {   // (the chosen piece in the middle of the rail, as far as the rail goes)
    v.reveal = false;
    v.scrollTarget = float(v.focus) * slotW - avail / 2 + slotW / 2;
    if (v.lift.empty()) v.scroll = std::clamp(v.scrollTarget, 0.f, maxS);
  }
  v.scrollTarget = std::clamp(v.scrollTarget, 0.f, maxS);
  v.scroll += (v.scrollTarget - v.scroll) * float(1 - std::exp(-dt * 12));
  if (swapped) return true;   // (the new department is laid out next frame)
  if (int(v.lift.size()) != n) { v.lift.assign(size_t(n), 0.f); if (n) v.lift[size_t(v.focus)] = 1; }
  for (int i = 0; i < n; i++) follow(v.lift[size_t(i)], i == v.focus ? 1.f : hoverRow == i ? 0.25f : 0.f, dt, 13);
  cur = n ? &v.rows[size_t(v.focus)] : nullptr;
  placard(cur);

  // ---- draw: the wall the goods hang on
  const float up = (1 - in0) * (H - goodsY + 60 * k);
  if (!live || skis) {
    wall(ui, 0, 0, W, H, k, 1);
  } else {
    const float wy = goodsY - 34 * k + up;
    ui.rect(0, wy + 10 * k, W, 10 * k, vec4(0.035f, 0.055f, 0.110f, 0.35f));
    wall(ui, 0, wy, W, H - wy, k, 1);
    beam(ui, 0, wy - 8 * k, W, 18 * k);
  }
  // a big look at the piece, where no skier wears it
  if (!live && !skis && cur) {
    const float bx = listX + listW + 30 * k, bw = px - 30 * k - bx, bh = goodsY - 60 * k - 84 * k;
    const float s = settle(now - v.swapAt, 0.2);
    piece(ui, v, dept, *cur, bx, 84 * k - (1 - s) * 14 * k, bw, bh, 1);
  }
  // the rail / the shelf / the rack
  const float gy = goodsY + up, cy = cardY + up;
  if (skis) {
    beam(ui, goodsX0 - 14 * k, gy + goodsH * 0.24f, W - goodsX0 + 14 * k, 16 * k);
  } else if (shelf) {
    ui.rect(0, cy - 8 * k, W, 18 * k, vec4(0.035f, 0.055f, 0.110f, 0.32f));
    beam(ui, 0, cy - 16 * k, W, 18 * k);
  } else {
    for (float bx = m * 1.5f; bx < W; bx += std::max(300 * k, (W - m * 3) / std::max(1.f, std::floor((W - m * 3) / (420 * k))) - 0.5f)) post(ui, bx, gy - 26 * k, gy + 4 * k, 4 * k);
    rail(ui, -4, W + 4, gy + 5 * k, 6 * k);
  }
  // the goods: the chosen one last, over its neighbours
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < n; i++) {
      if ((i == v.focus) != (pass == 1)) continue;
      const ShopRow& r = v.rows[size_t(i)];
      const float cx = first + (float(i) + 0.5f) * slotW - v.scroll, f = v.lift[size_t(i)];
      if (cx + slotW < goodsX0 - slotW || cx - slotW > W + slotW) continue;
      const bool sel = i == v.focus;
      const std::string tag = r.worn ? word(r.wornLabel) : r.owned ? "Yours" : r.price ? dollars(r.price) : "Free";
      if (skis) {
        const float asp = aspect(r.pic.empty() ? "ski_rental" : r.pic), gh = std::min(goodsH, slotW * 0.93f / asp) * (1 + 0.07f * f), gw = gh * asp, y = gy + goodsH - gh - 16 * k * f;
        if (f > 0.02f) ui.rect(cx - slotW * 0.56f, gy - 34 * k, slotW * 1.12f, cy + cardH - gy + 34 * k, alpha(blue, f));
        else ui.rect(cx - gw * 0.30f + 7 * k, y + gh * 0.03f, gw * 0.6f, gh * 0.95f, vec4(0.035f, 0.055f, 0.110f, 0.20f));
        picture(ui, r.pic.empty() ? "ski_rental" : r.pic, cx - gw / 2, y, gw, gh, vec4(1), true);
        const float cw = slotW - 8 * k;
        if (!sel) sheet(ui, cx - cw / 2, cy, cw, cardH, k, r.worn || r.owned ? paper : white, 0.5f);
        std::string t = tag;
        const float fs = fitSize(ui, t, 22 * k, 17 * k, UiFont::CondBold, cw - 6 * k);
        ui.textLH(cx, cy, cardH, fs, UiFont::CondBold, sel ? white : r.owned ? blue : ink, t, UiAlign::Center);
        continue;
      }
      // the piece on its hanger (or on the shelf)
      const float s = 1 + 0.17f * f, gh = shelf ? slotW * 0.93f * s : goodsH * s, gw = gh, dip = shelf ? 0 : -9 * k * s;
      const float y = shelf ? cy - 14 * k - gh : gy + dip;
      piece(ui, v, dept, r, cx - gw / 2, y, gw, gh);
      // its card
      const float cw = slotW - 8 * k, ch = cardH + 6 * k * f, y1 = cy - 0 * f;
      sheet(ui, cx - cw / 2, y1, cw, ch, k, mix(r.owned ? paper : white, blue, f), 0.5f + 0.5f * f);
      if (f > 0.4f && !shelf) ui.polyAA({vec2(cx - 9 * k, y1 + 0.5f), vec2(cx, y1 - 9 * k), vec2(cx + 9 * k, y1 + 0.5f)}, blue);
      std::string nm = r.name;
      const float nf = fitSize(ui, nm, 20 * k, 18 * k, UiFont::CondBold, cw - 14 * k);
      ui.textLH(cx, y1 + 7 * k, 26 * k, nf, UiFont::CondBold, f > 0.5f ? white : ink, nm, UiAlign::Center);
      ui.textLH(cx, y1 + 31 * k, 26 * k, 21 * k, r.owned || r.worn ? UiFont::Cond : UiFont::CondBold, f > 0.5f ? white : r.owned ? blue : ink, tag, UiAlign::Center);
    }

  // ---- the title, the departments, the money
  ui.pushTranslate(-(1 - in0) * 380 * k, 0);
  banner(ui, m, 28 * k, 66 * k, 50 * k, word(v.title), blue);
  ui.popTransform();
  if (v.tabs.size() > 1) {
    sheet(ui, listX, listY, listW, listH, k, white);
    for (int i = 0; i < int(v.tabs.size()); i++) {
      const float y = listY + 8 * k + float(i) * listRow;
      const bool on = i == v.tab;
      if (on) ui.polyAA({vec2(listX - 8 * k, y), vec2(listX + listW + 4 * k, y), vec2(listX + listW + 4 * k - listRow * uiw::LEAN, y + listRow), vec2(listX - 8 * k, y + listRow)}, blue);
      ui.textLH(listX + 20 * k + (hoverTab == i && !on ? 5 * k : 0), y, listRow, (on ? 30 : 27) * k, on ? UiFont::CondItalic : UiFont::CondBold, on ? white : hoverTab == i ? blue : ink, word(v.tabs[size_t(i)].label));
    }
  }
  money(ui, W - m, 28 * k, k, v.money);

  // ---- the chosen piece's placard / the skis' ticket
  if (cur) {
    const float sw = settle(now - v.swapAt, 0.18), drop = (1 - in0) * 420 * k;
    const float shake = now - v.nopeAt < 0.38 ? 7 * k * std::sin(float((now - v.nopeAt) / 0.38) * 4 * 3.14159265f) : 0.f;
    const std::string key = ready ? prompts::K(in, "confirm") : "";
    const std::string label = cur->worn ? (skis ? "On your feet" : "You are wearing it") : broke ? "You need " + dollars(cur->price - v.money) + " more" : cur->owned ? word(cur->useLabel) : cur->price ? "Buy for " + dollars(cur->price) : word(cur->useLabel);
    if (skis) {
      const float y = py - (1 - in0) * 300 * k + (1 - sw) * 6 * k, cut = pw - actW;
      ticket(ui, px, y, pw, ph, cut, k, white);
      const float tw = 250 * k, textW = cut - 28 * k - tw - 20 * k;
      std::string nm = cur->name;
      const float nf = fitSize(ui, nm, 48 * k, 32 * k, UiFont::CondHeavy, textW);
      ui.textLH(px + 28 * k, y + 16 * k, 54 * k, nf, UiFont::CondHeavy, ink, nm);
      const std::string say = cur->notes.empty() ? cur->sub : cur->notes[0];
      para(ui, px + 28 * k, y + 72 * k, textW, 21 * k, 26 * k, UiFont::Cond, quiet, say, 2);
      if (cur->worn || cur->owned) ui.textLH(px + cut - 26 * k, y, ph, 44 * k, UiFont::CondHeavy, blue, cur->worn ? "Yours" : "Yours", UiAlign::Right);
      else { std::string pr = cur->price ? dollars(cur->price) : "Free"; const float pf = fitSize(ui, pr, 78 * k, 40 * k, UiFont::CondHeavy, tw); ui.textLH(px + cut - 26 * k, y, ph, pf, UiFont::CondHeavy, blue, pr, UiAlign::Right); }
      // the part that is torn off: the button
      ui.roundRect(px + cut + 2 * k, y + 9 * k, actW - 2 * k, ph - 18 * k, 0, ready ? red : rule);
      ui.polyAA({vec2(px + cut + 10 * k, y), vec2(px + pw, y), vec2(px + pw, y + 9.5f * k), vec2(px + cut + 2 * k, y + 9.5f * k)}, ready ? red : rule);
      ui.polyAA({vec2(px + cut + 2 * k, y + ph - 9.5f * k), vec2(px + pw, y + ph - 9.5f * k), vec2(px + pw, y + ph), vec2(px + cut + 10 * k, y + ph)}, ready ? red : rule);
      perforationV(ui, px + cut, y + 14 * k, y + ph - 14 * k, k, ready ? alpha(ink, 0.35f) : alpha(ink, 0.25f));
      std::string lb = cur->worn ? "You ski on them" : broke ? label : cur->owned ? "Take them" : "Buy";
      const float lf = fitSize(ui, lb, (ready ? 46 : 27) * k, 20 * k, UiFont::CondHeavy, actW - 52 * k - (ready ? 56 * k : 0));
      ui.textLH(px + cut + 26 * k + shake, y, ph, lf, UiFont::CondHeavy, ready ? white : quiet, lb);
      if (ready) { const float ch = 36 * k; uiw::key(ui, px + pw - 26 * k - uiw::keyWidth(ui, ch, key), y + (ph - ch) / 2, ch, key); }
      if (ready && hoverBtn) ui.roundRect(px + cut + 2 * k, y + 9 * k, actW - 2 * k, ph - 18 * k, 0, vec4(1, 1, 1, 0.10f));
    } else {
      const float y = py - drop + (1 - sw) * 6 * k;
      Tilt t(ui, px + pw / 2, y, 1.3f - (1 - in0) * 9);
      sheet(ui, px, y, pw, ph, k, white, 1.2f);
      for (int s = 0; s < 2; s++) picture(ui, "screw", px + (s ? pw - 26 * k : 10 * k), y + 10 * k, 16 * k, 16 * k);
      float ty = y + 24 * k;
      for (const std::string& l : nameL) { ui.textLH(px + pw / 2, ty, nameFs * 0.98f, nameFs, UiFont::CondHeavy, ink, l, UiAlign::Center); ty += nameFs * 0.98f; }
      ui.textLH(px + pw / 2, ty + 2 * k, 28 * k, 22 * k, UiFont::Cond, quiet, uiw::ellipsis(ui, cur->sub, 22 * k, UiFont::Cond, pw - 2 * in2), UiAlign::Center);
      ty += 32 * k;
      for (const std::string& l : notes) { ui.textLH(px + pw / 2, ty, 25 * k, 20 * k, UiFont::Cond, quiet, l, UiAlign::Center); ty += 25 * k; }
      const float room = y + ph - actH - ty;
      if (cur->worn) stamp(ui, px + pw / 2, ty + room / 2, 34 * k, "WEARING", green, -4);
      else if (cur->owned) ui.textLH(px + pw / 2, ty, room, 58 * k, UiFont::CondHeavy, blue, "Yours", UiAlign::Center);
      else { std::string pr = cur->price ? dollars(cur->price) : "Free"; const float pf = fitSize(ui, pr, 92 * k, 50 * k, UiFont::CondHeavy, pw - 2 * in2); ui.textLH(px + pw / 2, ty - 3 * k, room, pf, UiFont::CondHeavy, blue, pr, UiAlign::Center); }
      action(ui, px + shake, y + ph - actH, pw, actH, 36 * k, label, key, hoverBtn, !ready, now - v.popAt < 0.15 ? 1.f : 0.f);
    }
  }
  // ---- the keys
  {
    std::vector<Key> ks = {{{"\xE2\x86\x90", "\xE2\x86\x92"}, "Choose"}, {{"\xE2\x86\x91", "\xE2\x86\x93"}, "Department"}};
    if (v.tabs.size() < 2) ks.pop_back();
    if (!v.dragHint.empty() && !nav.usingPad) ks.push_back({{"Mouse"}, "Turn your skier"});
    else if (!v.dragHint.empty()) ks.push_back({{"R"}, "Turn your skier"});
    ks.push_back({{prompts::K(in, "cancel")}, "Close"});
    keys(ui, k, ks);
  }
  return true;
}

} // namespace sl
