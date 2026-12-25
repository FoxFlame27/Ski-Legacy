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
/// what the piece looks like, in a 38u tile: the two colours, a helmet, a lens, a kit's five, a pair of skis; the
/// original an empty outline
void swatch(Ui& ui, const ShopRow& r, float x, float cy, float u) {
  const float s = 38 * u, y = cy - s / 2, rad = 9 * u, lw = std::max(1.f, 1.2f * u);
  auto rim = [&]() { ui.roundRectStroke(x, y, s, s, rad, lw, a(white, 0.28f)); };
  if (r.swatch == 0) {
    ui.roundRect(x, y, s, s, rad, a(white, 0.06f));
    ui.roundRectStroke(x, y, s, s, rad, lw, a(white, 0.4f));
    ui.capsule(vec2(x + s * 0.32f, y + s * 0.68f), vec2(x + s * 0.68f, y + s * 0.32f), 2 * u, a(white, 0.55f));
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
    ui.roundRect(x, y, s, s, rad, a(white, 0.08f));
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
    ui.roundRect(x, y, s, s, rad, a(white, 0.08f));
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
  ui.roundRect(x, y, s, s, rad, a(white, 0.08f));
  for (int i = 0; i < 2; i++) {
    const float ox = x + s * (i ? 0.62f : 0.38f);
    ui.capsule(vec2(ox - 1.5f * u, cy + s * 0.34f), vec2(ox + 1.5f * u, cy - s * 0.34f), 6 * u, a(white, 0.35f));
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
  // ---- layout: the pane 30u from the edges, never over the right half (the skier stands there)
  // (it slides in from its edge by moving, not by a transform: the lists' clips do not apply under one)
  const float in0 = ease(age / 0.45), px = 30 * u - 36 * u * (1 - in0), py = 28 * u, pw = std::min(500 * u, W * 0.48f - 30 * u), ph = H - 58 * u - py, colX = px + 24 * u, colW = pw - 48 * u;
  const float tabsY = py + 82 * u, tabH = 34 * u, listY = tabsY + tabH + 12 * u;
  float tabFs = 13.5f * u, tabPad = 11 * u, tabsW = 0;
  for (int pass = 0; pass < 2; pass++) {
    tabsW = 0;
    for (const auto& t : v.tabs) tabsW += ui.textWidth(sentence(t.label), tabFs, UiFont::BodyBold) + 2 * tabPad;
    if (tabsW <= colW || pass) break;
    const float k = colW / tabsW;
    tabFs *= k; tabPad *= k;
  }
  const float tabSpare = v.tabs.empty() ? 0 : std::max(0.f, colW - tabsW) / float(v.tabs.size());   // (the row fills the pane)
  auto tabWidth = [&](size_t i) { return ui.textWidth(sentence(v.tabs[i].label), tabFs, UiFont::BodyBold) + 2 * tabPad + tabSpare; };
  const ShopRow* cur = n ? &v.rows[size_t(v.focus)] : nullptr;
  std::vector<std::string> notes;
  if (cur) for (const std::string& nt : cur->notes) for (const std::string& l : wrap(ui, nt, 13 * u, UiFont::BodyMed, colW)) notes.push_back(l);
  const float btnH = 48 * u, detH = 16 * u + 18 * u + 32 * u + (notes.empty() ? 0 : 4 * u + float(notes.size()) * 19 * u) + 14 * u + btnH;
  const float detY = py + ph - 22 * u - detH, listH = std::max(60 * u, detY - 8 * u - listY);
  const float rowH = 56 * u, rowGap = 3 * u, contentH = float(n) * (rowH + rowGap) - rowGap;
  const float maxScroll = std::max(0.f, contentH - listH), rowX = px + 12 * u, rowW = pw - 24 * u - (maxScroll > 0 ? 8 * u : 0);
  const bool broke = cur && !cur->owned && v.money < cur->price, ready = cur && !cur->worn && !broke;
  const std::string actLabel = !cur ? "" : sentence(cur->worn ? cur->wornLabel : cur->owned ? cur->useLabel : cur->buyLabel) + (!cur->worn && !cur->owned ? " \xC2\xB7 $" + thousands(cur->price) : "");
  const float btnX = colX, btnY = detY + detH - btnH, btnW = colW;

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
    float tx = colX;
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

  // ---- draw: the pane sliding in from its edge
  ui.pushAlpha(float(std::clamp(age / 0.3, 0.0, 1.0)));
  scrim(ui, 0, W * 0.62f, 0.42f);
  ui.pushAlpha(in0);
  pane(ui, px, py, pw, ph, 16 * u, u);
  // the shop's name and its line, your money on the right
  {
    const std::string m = "$" + thousands(v.money);
    const float mw = ui.textLH(colX + colW, py + 16 * u, 34 * u, 25 * u, UiFont::CondSemiItalic, white, m, UiAlign::Right, 0.01f);
    const std::string title = v.title.empty() ? "" : sentence(v.title);
    float tfs = 30 * u;
    const float tw = ui.textWidth(title, tfs, UiFont::CondItalic), room = colW - mw - 20 * u;
    if (tw > room) tfs *= room / tw;
    ui.textLH(colX, py + 14 * u, 36 * u, tfs, UiFont::CondItalic, white, title);
    ui.textLH(colX, py + 49 * u, 20 * u, 13.5f * u, UiFont::BodySemi, tone::faint, ellipsis(ui, v.sub, 13.5f * u, UiFont::BodySemi, colW));
  }
  {
    ui.roundRect(colX, tabsY, colW, tabH, 9 * u, a(white, 0.07f));
    float tx = colX;
    for (size_t i = 0; i < v.tabs.size(); i++) {
      const float tw = tabWidth(i);
      const bool on = int(i) == v.tab;
      if (on) ui.roundRect(tx + 2.5f * u, tabsY + 2.5f * u, tw - 5 * u, tabH - 5 * u, 7 * u, white);
      ui.textLH(tx + tw / 2, tabsY, tabH, tabFs, UiFont::BodyBold, on ? tone::dark : hoverTab == int(i) ? white : tone::dim, sentence(v.tabs[i].label), UiAlign::Center);
      tx += tw;
    }
  }
  // the catalogue
  ui.pushClip(px, listY, pw, listH);
  for (int i = 0; i < n; i++) {
    const ShopRow& r = v.rows[size_t(i)];
    const float ry = listY + float(i) * (rowH + rowGap) - v.scroll;
    if (ry + rowH < listY || ry > listY + listH) continue;
    const bool sel = i == v.focus;
    const float rin = ease((now - v.openedAt - 0.06 - 0.03 * double(std::min(i, 12))) / 0.4), rx = rowX - 24 * u * (1 - rin);
    ui.pushAlpha(rin);
    rowBack(ui, rx, ry, rowW, rowH, u, sel ? 1.f : 0.f, hoverRow == i);
    swatch(ui, r, rx + 14 * u, ry + rowH / 2, u);
    const float tx = rx + 66 * u, right = rx + rowW - 16 * u;
    const bool price = !r.worn && !r.owned;
    const std::string tag = r.worn ? sentence(r.wornLabel) : r.owned ? sentence(r.ownedLabel) : "$" + thousands(r.price);
    const float tfs = price ? 15.5f * u : 13 * u, tagW = ui.textWidth(tag, tfs, UiFont::BodyBold), avail = right - tagW - 14 * u - tx;
    ui.textLH(right, ry, rowH, tfs, UiFont::BodyBold, price ? (v.money < r.price ? tone::faint : tone::amber) : r.worn ? tone::green : tone::dim, tag, UiAlign::Right);
    const float block = 20 * u + (r.sub.empty() ? 0 : 18 * u), by = ry + (rowH - block) / 2;
    ui.textLH(tx, by, 20 * u, 15.5f * u, UiFont::BodyBold, white, ellipsis(ui, r.name, 15.5f * u, UiFont::BodyBold, avail));
    if (!r.sub.empty()) ui.textLH(tx, by + 20 * u, 18 * u, 12.5f * u, UiFont::BodySemi, tone::faint, ellipsis(ui, r.sub, 12.5f * u, UiFont::BodySemi, avail));
    ui.popAlpha();
  }
  ui.popClip();
  if (maxScroll > 0) {
    const float sh = std::max(24 * u, listH * listH / contentH), sy = listY + (listH - sh) * v.scroll / maxScroll;
    ui.roundRect(px + pw - 13 * u, sy, 3 * u, sh, 1.5f * u, a(white, 0.28f));
  }
  // the selected item
  if (cur) {
    ui.rect(colX, detY, colW, std::max(1.f, d * 0.8f), tone::line);
    const float sw2 = ease((now - v.swapAt) / 0.3);
    float ty = detY + 16 * u;
    ui.pushAlpha(0.35f + 0.65f * sw2);
    const std::string kick = (v.tab < int(v.tabs.size()) ? v.tabs[size_t(v.tab)].one : std::string()) + (cur->worn ? " \xC2\xB7 " + cur->wornLabel : cur->owned ? " \xC2\xB7 " + cur->ownedLabel : "");
    heading(ui, colX, ty, u, tone::accent, kick);
    ty += 18 * u;
    ui.textLH(colX, ty, 32 * u, 26 * u, UiFont::CondItalic, white, ellipsis(ui, cur->name, 26 * u, UiFont::CondItalic, colW));
    ty += 32 * u;
    if (!notes.empty()) { ty += 4 * u; for (const std::string& l : notes) { ui.textLH(colX, ty, 19 * u, 13 * u, UiFont::BodyMed, tone::dim, l); ty += 19 * u; } }
    ui.popAlpha();
    // the button: white when a press does something; a short swell when it did, a shake when it cannot be paid
    float bx = btnX, sc = 1;
    if (now - v.popAt < 0.4) sc = 1 + 0.03f * std::sin(float((now - v.popAt) / 0.4) * 3.14159265f);
    if (now - v.nopeAt < 0.38) bx += 6 * u * std::sin(float((now - v.nopeAt) / 0.38) * 4 * 3.14159265f);
    ui.pushScale(bx + btnW / 2, btnY + btnH / 2, sc, sc);
    button(ui, bx, btnY, btnW, btnH, 16 * u, broke ? actLabel + " \xC2\xB7 not enough money" : actLabel, ready, Btn::Plain, ready ? prompts::K(in, "confirm") : "", ready ? (hoverBtn ? 1.f : 0.94f) : 0.6f);
    ui.popTransform();
  }
  ui.popAlpha();
  // the hints
  {
    std::vector<Hint> hs;
    if (nav.usingPad) { hs.push_back({{prompts::K(in, "leftright")}, "Category"}); hs.push_back({{prompts::K(in, "updown")}, "Choose"}); }
    else { hs.push_back({{"\xE2\x86\x90 \xE2\x86\x92"}, "Category"}); hs.push_back({{"\xE2\x86\x91 \xE2\x86\x93"}, "Choose"}); }
    hs.push_back({{prompts::K(in, "cancel")}, "Close"});
    if (!v.dragHint.empty() && !nav.usingPad) hs.push_back({{}, sentence(v.dragHint)});
    hints(ui, px + 4 * u, H - 16 * u - ui.kcHeight(u), u, hs, a(white, 0.82f), a(white, 0.5f), W - 20 * u);
  }
  ui.popAlpha();
  return true;
}

} // namespace sl
