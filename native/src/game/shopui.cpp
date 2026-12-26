#include "game/shopui.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include "platform/platform.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace ui_color;

namespace {
using uiw::ease;
/// what the piece looks like, on a square of cloth, s wide: the two colours, a helmet, a lens, a kit's five, a pair of
/// skis; the original an empty square; on: the row is the chosen, dark one (a white rim holds the colours apart from it)
void swatch(Ui& ui, const ShopRow& r, float x, float cy, float s, float u, bool on) {
  using namespace uiw;
  const float y = cy - s / 2, rad = 0, lw = std::max(1.f, 1.2f * u);
  if (on) ui.rect(x - 2.5f * u, y - 2.5f * u, s + 5 * u, s + 5 * u, white);
  auto rim = [&]() { ui.roundRectStroke(x, y, s, s, rad, lw, a(live::ink, 0.18f)); };
  auto ground = [&]() { ui.rect(x, y, s, s, live::mist); };
  if (r.swatch == 0) {
    ground();
    ui.capsule(vec2(x + s * 0.32f, y + s * 0.68f), vec2(x + s * 0.68f, y + s * 0.32f), 2 * u, live::onWhite);
    return;
  }
  if (r.swatch == 1) {
    // the main colour, the second one across the lower corner
    ui.roundRect(x, y, s, s, rad, hex(r.a));
    if (r.b && r.b != r.a) {
      ui.pushClip(x + s * 0.5f, y + s * 0.5f, s * 0.5f + 1, s * 0.5f + 1);
      ui.roundRect(x, y, s, s, rad, hex(r.b));
      ui.popClip();
    }
    rim();
    return;
  }
  if (r.swatch == 2) {
    // a helmet from the side: the shell, the ear pad, a highlight
    ground();
    const float cx = x + s * 0.5f, hy = y + s * 0.52f, hr = s * 0.32f;
    std::vector<vec2> dome;
    for (int i = 0; i <= 20; i++) { const float t = 3.14159265f * float(i) / 20; dome.push_back(vec2(cx - std::cos(t) * hr, hy - std::sin(t) * hr)); }
    dome.push_back(vec2(cx + hr * 0.94f, hy + hr * 0.3f)); dome.push_back(vec2(cx - hr * 0.94f, hy + hr * 0.3f));
    ui.roundRect(cx - hr * 0.86f, hy, hr * 0.98f, hr * 0.8f, hr * 0.3f, hex(0x14181f));
    ui.polyAA(dome, hex(r.a));
    ui.strokePath(dome, lw, a(white, 0.3f), true);
    ui.capsule(vec2(cx - hr * 0.55f, hy - hr * 0.5f), vec2(cx - hr * 0.1f, hy - hr * 0.76f), 2.4f * u, a(white, 0.5f));
    return;
  }
  if (r.swatch == 3) {
    // a goggle: the dark frame, the lens, its reflection
    ground();
    const float w = s * 0.78f, h = s * 0.44f, gx = x + (s - w) / 2, gy = cy - h / 2;
    ui.roundRect(gx, gy, w, h, h * 0.42f, hex(0x14181f));
    ui.roundRect(gx + 2.4f * u, gy + 2.4f * u, w - 4.8f * u, h - 4.8f * u, h * 0.32f, hex(r.a));
    ui.capsule(vec2(gx + w * 0.3f, gy + h * 0.68f), vec2(gx + w * 0.42f, gy + h * 0.32f), 2.2f * u, a(white, 0.55f));
    ui.roundRectStroke(gx, gy, w, h, h * 0.42f, lw, a(white, 0.25f));
    return;
  }
  if (r.swatch == 5 && !r.stripes.empty()) {
    // a kit: its colours side by side
    const float bw = s / float(r.stripes.size());
    for (size_t i = 0; i < r.stripes.size(); i++) {
      ui.pushClip(x + float(i) * bw, y, bw + (i + 1 == r.stripes.size() ? 1.f : 0.5f), s);
      ui.roundRect(x, y, s, s, rad, hex(r.stripes[i]));
      ui.popClip();
    }
    rim();
    return;
  }
  // a pair of skis, standing
  ground();
  for (int i = 0; i < 2; i++) {
    const float ox = x + s * (i ? 0.62f : 0.38f);
    ui.capsule(vec2(ox - 1.5f * u, cy + s * 0.34f), vec2(ox + 1.5f * u, cy - s * 0.34f), 6 * u, live::onWhite);
    ui.capsule(vec2(ox - 1.5f * u, cy + s * 0.34f), vec2(ox + 1.5f * u, cy - s * 0.34f), 4.6f * u, hex(i ? (r.b ? r.b : r.a) : r.a));
  }
}
/// "BUY" -> "Buy"
std::string sentence(std::string s) { for (size_t k = 1; k < s.size(); k++) if (static_cast<unsigned char>(s[k]) < 128) s[k] = char(std::tolower(static_cast<unsigned char>(s[k]))); return s; }
} // namespace

bool frameShop(Ui& ui, const UiNav& nav, const Input& in, ShopView& v, double dt, double now) {
  using namespace uiw;
  const float d = ui.dpr(), u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  if (v.openedAt < 0) { v.openedAt = now; if (v.rebuild) v.rebuild(v); v.reveal = true; }
  const double age = now - v.openedAt;
  int n = int(v.rows.size());
  v.focus = n ? std::clamp(v.focus, 0, n - 1) : 0;
  // ---- layout: a board down the picture's left side, never over the right half (the skier stands there)
  // (it slides in from its edge by moving, not by a transform: the lists' clips do not apply under one)
  const float in0 = ease(age / 0.25), pw = std::round(std::min(500 * u, W * 0.48f)), px = std::round(-pw * (1 - in0)), colX = px + BOARD_IN * u, colW = pw - (BOARD_IN + 18) * u;
  const float tabsY = std::round(78 * u), tabH = std::round(42 * u), listY = tabsY + tabH, footH = std::round(46 * u);
  float tabFs = 20 * u, tabPad = 10 * u, tabsW = 0;
  for (int pass = 0; pass < 2; pass++) {
    tabsW = 0;
    for (const auto& t : v.tabs) tabsW += ui.textWidth(sentence(t.label), tabFs, UiFont::CondBold) + 2 * tabPad;
    if (tabsW <= pw || pass) break;
    const float k = pw / tabsW;
    tabFs *= k; tabPad *= k;
  }
  const float tabSpare = v.tabs.empty() ? 0 : std::max(0.f, pw - tabsW) / float(v.tabs.size());   // (the row fills the board)
  auto tabWidth = [&](size_t i) { return ui.textWidth(sentence(v.tabs[i].label), tabFs, UiFont::CondBold) + 2 * tabPad + tabSpare; };
  const ShopRow* cur = n ? &v.rows[size_t(v.focus)] : nullptr;
  std::vector<std::string> notes;
  if (cur) for (const std::string& nt : cur->notes) for (const std::string& l : wrap(ui, nt, 18 * u, UiFont::Cond, colW)) notes.push_back(l);
  const float btnH = std::round(54 * u), detH = 14 * u + 36 * u + (notes.empty() ? 0 : float(notes.size()) * 22 * u) + 14 * u + btnH;
  const float detY = std::round(H - footH - detH), listH = std::max(60 * u, detY - listY);
  const float rowH = std::round(56 * u), rowGap = std::max(1.f, std::round(u)), contentH = float(n) * (rowH + rowGap) - rowGap;
  const float maxScroll = std::max(0.f, contentH - listH), rowX = px, rowW = pw - (maxScroll > 0 ? 8 * u : 0);
  const bool broke = cur && !cur->owned && v.money < cur->price, ready = cur && !cur->worn && !broke;
  const std::string actLabel = !cur ? "" : sentence(cur->worn ? cur->wornLabel : cur->owned ? cur->useLabel : cur->buyLabel) + (!cur->worn && !cur->owned ? " for $" + thousands(cur->price) : "");
  const float btnX = px, btnY = detY + detH - btnH, btnW = pw;

  // ---- input (outfitshop.js onKey; the key that opened the shop is not its first choice)
  auto act = [&]() {
    // (looked up afresh: a tab changed in the same frame has new rows)
    if (v.focus < 0 || size_t(v.focus) >= v.rows.size()) return;
    const ShopRow& r = v.rows[size_t(v.focus)];
    if (r.worn) return;
    if (!r.owned && v.money < r.price) { v.nopeAt = now; if (v.act) v.act(v, v.focus); return; }   // (the purchase is refused where money is spent: its flash)
    int f = v.focus;
    if (v.act) v.act(v, f);
    if (v.rebuild) v.rebuild(v);
    v.popAt = now;
  };
  auto setTab = [&](int t) {
    int nt = int(v.tabs.size());
    if (!nt) return;
    v.tab = ((t % nt) + nt) % nt;
    if (v.rebuild) v.rebuild(v);
    v.focus = 0;
    for (size_t i = 0; i < v.rows.size(); i++) if (v.rows[i].worn) v.focus = int(i);
    v.scroll = v.scrollTarget = 0; v.reveal = true; v.swapAt = now;
  };
  bool closeNow = false;
  v.frames++;
  if (v.frames > 1) {
    if (nav.cancel || nav.menu) closeNow = true;
    else if (nav.up && n) { v.focus = (v.focus + n - 1) % n; v.reveal = true; v.swapAt = now; }
    else if (nav.down && n) { v.focus = (v.focus + 1) % n; v.reveal = true; v.swapAt = now; }
    else if (nav.left || nav.tabPrev) setTab(v.tab - 1);
    else if (nav.right || nav.tabNext) setTab(v.tab + 1);
    else if (nav.confirm) act();
    else if (!nav.usingPad) for (platform::Key k : nav.keys) if (k == platform::Key::KeyE) act();
  }
  auto inside = [&](float rx, float ry, float rw, float rh) { return nav.mouse.x >= rx && nav.mouse.x <= rx + rw && nav.mouse.y >= ry && nav.mouse.y <= ry + rh; };
  const bool mouseOk = nav.mouse.x >= 0 && !nav.usingPad;
  int hoverRow = -1, hoverTab = -1;
  if (mouseOk && inside(rowX, listY, rowW, listH))
    for (int i = 0; i < n; i++) { float ry = listY + float(i) * (rowH + rowGap) - v.scroll; if (nav.mouse.y >= ry && nav.mouse.y <= ry + rowH) hoverRow = i; }
  {
    float tx = px;
    for (size_t i = 0; i < v.tabs.size(); i++) { const float tw = tabWidth(i); if (mouseOk && inside(tx, tabsY, tw, tabH)) hoverTab = int(i); tx += tw; }
  }
  const bool hoverBtn = mouseOk && inside(btnX, btnY, btnW, btnH);
  if (nav.wheel != 0 && mouseOk && inside(px, listY, pw, listH)) v.scrollTarget = std::clamp(v.scrollTarget - nav.wheel * 48 * u, 0.f, maxScroll);
  if (std::fabs(nav.stickR.y) > 0.2f) v.scrollTarget = std::clamp(v.scrollTarget + nav.stickR.y * float(dt) * 900 * u, 0.f, maxScroll);
  if (nav.click && mouseOk && v.frames > 1) {
    if (hoverTab >= 0 && hoverTab != v.tab) setTab(hoverTab);
    else if (hoverBtn) act();
    else if (hoverRow >= 0) {
      if (hoverRow == v.lastClickRow && now - v.lastClickAt < 0.4 && hoverRow == v.focus) act();   // (dblclick: buy / wear)
      else if (hoverRow != v.focus) { v.focus = hoverRow; v.swapAt = now; }
      v.lastClickRow = hoverRow; v.lastClickAt = now;
    }
  }
  // (.os-drag: the right half of the screen; a drag there turns your skier)
  if (v.drag && mouseOk && nav.mouseDown && nav.mouse.x > W * 0.5f) { if (v.dragX >= 0) v.drag((nav.mouse.x - v.dragX) / d); v.dragX = nav.mouse.x; }
  else v.dragX = -1;
  if (v.drag && std::fabs(nav.stickR.x) > 0.2f) v.drag(nav.stickR.x * float(dt) * 260);
  if (closeNow) { if (v.closed) v.closed(); return false; }
  n = int(v.rows.size());
  v.focus = n ? std::clamp(v.focus, 0, n - 1) : 0;
  cur = n ? &v.rows[size_t(v.focus)] : nullptr;
  if (v.reveal && n) {   // (scrollIntoView: nearest)
    v.reveal = false;
    const float ry = float(v.focus) * (rowH + rowGap);
    if (ry < v.scrollTarget) v.scrollTarget = ry;
    else if (ry + rowH > v.scrollTarget + listH) v.scrollTarget = ry + rowH - listH;
  }
  v.scrollTarget = std::clamp(v.scrollTarget, 0.f, maxScroll);
  v.scroll += (v.scrollTarget - v.scroll) * float(1 - std::exp(-dt * 14));

  // ---- draw: the board sliding in from the picture's edge
  board(ui, px, pw, u, sentence(v.title), v.sub, "$" + thousands(v.money));
  {
    ui.rect(px, tabsY, pw, tabH, live::ink2);
    float tx = px;
    for (size_t i = 0; i < v.tabs.size(); i++) {
      const float tw = tabWidth(i);
      boardTab(ui, tx, tabsY, tw, tabH, tabFs, sentence(v.tabs[i].label), int(i) == v.tab, hoverTab == int(i));
      tx += tw;
    }
  }
  // the catalogue
  ui.pushClip(px, listY, pw, listH);
  for (int i = 0; i < n; i++) {
    const ShopRow& r = v.rows[size_t(i)];
    const float ry = std::round(listY + float(i) * (rowH + rowGap) - v.scroll);
    if (ry + rowH < listY || ry > listY + listH) continue;
    const bool sel = i == v.focus;
    boardRow(ui, rowX, ry, rowW, rowH, sel ? 1.f : 0.f, hoverRow == i);
    if (!sel) ui.rect(rowX, ry + rowH, rowW, rowGap, live::snow);
    const float sq = std::round(42 * u);
    swatch(ui, r, colX, ry + rowH / 2, sq, u, sel);
    const float tx = colX + sq + 14 * u, right = rowX + rowW - 18 * u;
    const bool price = !r.worn && !r.owned;
    const std::string tag = r.worn ? sentence(r.wornLabel) : r.owned ? sentence(r.ownedLabel) : "$" + thousands(r.price);
    const float tfs = price ? 24 * u : 19 * u, tagW = ui.textWidth(tag, tfs, price ? UiFont::CondItalic : UiFont::CondBold), avail = right - tagW - 14 * u - tx;
    const vec4 c1 = sel ? live::white : live::ink, c2 = sel ? live::white : live::onWhite;
    ui.textLH(right, ry, rowH, tfs, price ? UiFont::CondItalic : UiFont::CondBold, sel ? live::white : price ? (v.money < r.price ? live::onWhite : live::ink) : r.worn ? live::green : live::onWhite, tag, UiAlign::Right);
    const float block = 24 * u + (r.sub.empty() ? 0 : 20 * u), by = ry + (rowH - block) / 2;
    ui.textLH(tx, by, 24 * u, 22 * u, UiFont::CondBold, c1, ellipsis(ui, r.name, 22 * u, UiFont::CondBold, avail));
    if (!r.sub.empty()) ui.textLH(tx, by + 24 * u, 20 * u, 17 * u, UiFont::Cond, c2, ellipsis(ui, r.sub, 17 * u, UiFont::Cond, avail));
  }
  ui.popClip();
  if (maxScroll > 0) {
    const float sh = std::max(24 * u, listH * listH / contentH), sy = listY + (listH - sh) * v.scroll / maxScroll;
    ui.rect(px + pw - 6 * u, sy, 4 * u, sh, live::onWhite);
  }
  // the chosen piece: its name, its notes, what it costs
  if (cur) {
    ui.rect(px, detY, pw, std::max(1.f, std::round(2 * u)), live::ink);
    const float sw2 = ease((now - v.swapAt) / 0.2);
    float ty = detY + 14 * u;
    ui.pushAlpha(0.35f + 0.65f * sw2);
    ui.textLH(colX, ty - 2 * u, 34 * u, 33 * u, UiFont::CondHeavy, live::ink, ellipsis(ui, cur->name, 33 * u, UiFont::CondHeavy, colW));
    ty += 36 * u;
    for (const std::string& l : notes) { ui.textLH(colX, ty, 22 * u, 18 * u, UiFont::Cond, live::onWhite, l); ty += 22 * u; }
    ui.popAlpha();
    // (a shake when it cannot be paid)
    float bx = btnX;
    if (now - v.nopeAt < 0.38) bx += 6 * u * std::sin(float((now - v.nopeAt) / 0.38) * 4 * 3.14159265f);
    boardButton(ui, bx, btnY, btnW, btnH, 25 * u, broke ? "$" + thousands(cur->price) + ", not enough money" : actLabel, ready, ready ? prompts::K(in, "confirm") : "", !ready, BOARD_IN * u);
    if (ready && (hoverBtn || now - v.popAt < 0.25)) ui.rect(bx, btnY, btnW, btnH, a(white, 0.14f));
  }
  // the hints, in the board's foot
  {
    ui.rect(px, H - footH, pw, footH, live::ink);
    std::vector<Hint> hs;
    hs.push_back({{"\xE2\x86\x90 \xE2\x86\x92"}, "Category"});   // (arrows on every controller too)
    hs.push_back({{"\xE2\x86\x91 \xE2\x86\x93"}, "Choose"});
    hs.push_back({{prompts::K(in, "cancel")}, "Close"});
    if (!v.dragHint.empty() && !nav.usingPad) hs.push_back({{}, sentence(v.dragHint)});
    hints(ui, colX, H - footH / 2 - ui.kcHeight(u) / 2, u, hs, a(white, 0.95f), a(white, 0.5f), px + pw - 8 * u);
  }
  return true;
}

} // namespace sl
