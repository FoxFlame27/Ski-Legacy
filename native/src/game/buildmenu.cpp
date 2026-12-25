#include "game/buildmenu.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "platform/platform.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>

namespace sl {
using namespace ui_color;

const BuildThumbs* buildThumbs(gfx::Device* dev, platform::Platform* plat) {
  static BuildThumbs T;
  static int state = 0;   // 0 not tried, 1 loaded, 2 missing
  if (state == 0 && dev && plat) {
    state = 2;
    AssetPaths paths;
    std::vector<uint8_t> file, meta, rgba;
    int w = 0, h = 0;
    if (paths.init(*plat) && plat->readFile(paths.publicRoot + "/ui/furniture_thumbs.webp", file) && plat->readFile(paths.publicRoot + "/ui/furniture_thumbs.json", meta) &&
        decodeImageRGBA(file, w, h, rgba) && w > 1 && h > 1) {
      nlohmann::json j = nlohmann::json::parse(meta.begin(), meta.end(), nullptr, false);
      if (j.is_object() && j.contains("ids") && j["ids"].is_array()) {
        T.cols = j.value("cols", 8); T.w = j.value("w", 160); T.h = j.value("h", 120); T.texW = w; T.texH = h;
        for (const auto& id : j["ids"]) T.ids.push_back(id.is_string() ? id.get<std::string>() : std::string());
        gfx::TextureDesc d;
        d.width = w; d.height = h; d.format = gfx::TexFormat::RGBA8; d.filter = gfx::Filter::Trilinear; d.wrap = gfx::Wrap::Clamp; d.mipmaps = false;
        T.tex = dev->createTexture(d, rgba.data());
        state = 1;
      }
    }
    if (state != 1) SL_WARN("build menu: public/ui/furniture_thumbs.webp / .json missing (node native/tools/browser/render_thumbs.mjs): empty plates");
  }
  return state == 1 ? &T : nullptr;
}

BuildMenuLayout drawBuildMenu(Ui& ui, const BuildMenuState& s, const Input& in) {
  using namespace uiw;
  BuildMenuLayout L;
  const float d = ui.dpr(), u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  // the pane: right 26u, top 24u, bottom 24u, 420u wide (at most the window less 32 px); it slides in from its edge (by
  // moving, not by a transform: the list's clip does not apply under one)
  const float in0 = ease(s.shownFor / 0.35);
  const float pw = std::min(std::max(420 * u, 260 * d), W - 32 * d), px = W - 26 * u - pw + 30 * u * (1 - in0), top = 24 * u, bottom = H - 24 * u;
  const float x = px + 18 * u, w = pw - 36 * u;
  const vec2 p = s.pointer;
  auto inside = [&](float rx, float ry, float rw, float rh) { return p.x >= rx && p.x <= rx + rw && p.y >= ry && p.y <= ry + rh; };
  L.over = p.x >= 0 && inside(px - 8 * u, top, pw + 34 * u, bottom - top);
  ui.pushAlpha(in0);
  pane(ui, px, top, pw, bottom - top, 16 * u, u);
  float y = top + 14 * u;
  const float mw = ui.textLH(x + w, y, 36 * u, 25 * u, UiFont::CondSemiItalic, white, "$" + thousands(s.money), UiAlign::Right, 0.01f);
  const float tw0 = ui.textLH(x, y, 36 * u, 30 * u, UiFont::CondItalic, white, "Furnish");
  if (tw0 + 12 * u + ui.textWidth("your chalet", 14 * u, UiFont::BodySemi) + 16 * u < w - mw) ui.textLH(x + tw0 + 12 * u, y + 4 * u, 34 * u, 14 * u, UiFont::BodySemi, tone::faint, "your chalet");
  y += 36 * u + 12 * u;
  // the list's geometry first (the tab of the room at the top of the scrolled list is the lit one)
  const float headFs = 10.5f * u, gridGap = 10 * u, cardW = (w - gridGap) / 2, thumbH = cardW * 0.7f, cardH = thumbH + 8 * u + 19 * u + 19 * u + 9 * u;
  struct Card { int item; float cx, cy; };
  std::vector<Card> cards;
  L.itemSpan.assign(s.items.size(), {0.f, 0.f});
  L.cardCentre.assign(s.items.size(), vec2(-1));
  float ly = 0;
  for (size_t c = 0; c < s.categories.size(); c++) {
    ly += 14 * u;
    L.catTop.push_back(ly);
    ly += headFs + 12 * u;
    int k = 0;
    for (size_t i = 0; i < s.items.size(); i++) {
      if (s.items[i].category != s.categories[c].first) continue;
      const float cy = ly + float(k / 2) * (cardH + gridGap);
      cards.push_back({int(i), float(k % 2) * (cardW + gridGap), cy});
      L.itemSpan[i] = {cy, cy + cardH};
      k++;
    }
    if (k) ly += float((k + 1) / 2) * (cardH + gridGap) - gridGap;
  }
  const float contentH = ly + 16 * u;
  int curCat = 0;
  for (size_t c = 0; c < L.catTop.size(); c++) if (L.catTop[c] - 14 * u <= s.scroll + 8 * u) curCat = int(c);
  // the rooms' tabs, wrapping
  {
    const float th = 28 * u, fs = 13 * u;
    float tx = x;
    for (size_t c = 0; c < s.categories.size(); c++) {
      const std::string& t = s.categories[c].second;
      const float tw = ui.textWidth(t, fs, UiFont::BodyBold) + 22 * u;
      if (tx > x && tx + tw > x + w) { tx = x; y += th + 6 * u; }
      const bool on = int(c) == curCat, hv = inside(tx, y, tw, th);
      if (hv) L.tab = int(c);
      ui.roundRect(tx, y, tw, th, th / 2, on ? white : a(white, hv ? 0.18f : 0.09f));
      ui.textLH(tx + tw / 2, y, th, fs, UiFont::BodyBold, on ? tone::dark : hv ? white : tone::dim, t, UiAlign::Center);
      tx += tw + 6 * u;
    }
    y += th + 8 * u;
  }
  // the status strip's height (it sits under the list)
  std::vector<std::string> stL;
  if (!s.status.empty()) stL = wrap(ui, s.status, 13.5f * u, UiFont::BodySemi, w - 28 * u);
  const float stH = stL.empty() ? 16 * u : 10 * u + 18 * u + float(stL.size()) * 19 * u + 16 * u;
  const float listY = y, listH = std::max(40 * u, bottom - stH - listY);
  L.viewH = listH; L.maxScroll = std::max(0.f, contentH - listH);
  const float scroll = std::clamp(s.scroll, 0.f, L.maxScroll);
  // the list
  ui.pushClip(px + 2 * u, listY, pw - 4 * u, listH);
  for (size_t c = 0; c < s.categories.size(); c++) {
    const float hy = listY + L.catTop[c] - scroll;
    if (hy > listY + listH || hy + 14 * u < listY) continue;
    heading(ui, x, hy, u, tone::faint, upper(s.categories[c].second));
  }
  for (const Card& c : cards) {
    const auto& it = s.items[size_t(c.item)];
    float dx = 0, deny = 0;
    if (it.id == s.denyId && s.denyAge < 0.55) {
      // a shake (-6u, 6u, -3u), red for a moment
      const float q = float(s.denyAge / 0.55);
      dx = (q < 0.2f ? -6 * q / 0.2f : q < 0.45f ? -6 + 12 * (q - 0.2f) / 0.25f : q < 0.7f ? 6 - 9 * (q - 0.45f) / 0.25f : -3 * (1 - (q - 0.7f) / 0.3f)) * u;
      deny = std::clamp((0.6f - q) / 0.3f, 0.f, 1.f);
    }
    const float cx = x + c.cx + dx, cy = listY + c.cy - scroll;
    if (cy > listY + listH || cy + cardH < listY) continue;
    const bool sel = it.id == s.hand, hv = L.over && p.y >= listY && p.y <= listY + listH && inside(cx, cy, cardW, cardH), shortM = s.money < it.price;
    if (hv) L.card = c.item;
    if (cy >= listY && cy + cardH <= listY + listH) L.cardCentre[size_t(c.item)] = vec2(cx + cardW / 2, cy + cardH / 2);
    ui.roundRect(cx, cy, cardW, cardH, 11 * u, a(white, sel ? 0.17f : hv ? 0.13f : 0.07f));
    // the thumbnail on a light ground (the renders are lit for one), its lower corners square under the name
    ui.pushClip(cx, cy, cardW, thumbH);
    ui.roundRect(cx, cy, cardW, thumbH + 12 * u, 11 * u, hex(0xdfe6ef));
    ui.popClip();
    if (const BuildThumbs* T = s.thumbs) {
      int k = -1;
      for (size_t i = 0; i < T->ids.size(); i++) if (T->ids[i] == it.id) { k = int(i); break; }
      if (k >= 0 && T->texW > 0) {
        const float x0 = float((k % T->cols) * T->w), y0 = float((k / T->cols) * T->h);
        const float ih = thumbH - 6 * u, iw = ih * float(T->w) / float(T->h);   // (object-fit: contain)
        ui.image(T->tex, cx + (cardW - iw) / 2, cy + 3 * u, iw, ih, vec2((x0 + 0.5f) / float(T->texW), (y0 + 0.5f) / float(T->texH)),
                 vec2((x0 + float(T->w) - 0.5f) / float(T->texW), (y0 + float(T->h) - 0.5f) / float(T->texH)));
      }
    }
    if (sel) ui.roundRectStroke(cx, cy, cardW, cardH, 11 * u, 2 * u, tone::accent);
    else if (deny > 0.01f) ui.roundRectStroke(cx, cy, cardW, cardH, 11 * u, 2 * u, a(tone::accent, deny));
    const float ny = cy + thumbH + 8 * u;
    ui.textLH(cx + 11 * u, ny, 19 * u, 13.5f * u, UiFont::BodyBold, white, ellipsis(ui, it.name, 13.5f * u, UiFont::BodyBold, cardW - 22 * u));
    ui.textLH(cx + 11 * u, ny + 19 * u, 19 * u, 13.5f * u, UiFont::BodySemi, shortM ? tone::accent : tone::amber, "$" + thousands(it.price));
  }
  ui.popClip();
  if (L.maxScroll > 0) {
    const float sh = std::max(24 * u, listH * listH / contentH), sy = listY + (listH - sh) * scroll / L.maxScroll;
    ui.roundRect(px + pw - 9 * u, sy, 3 * u, sh, 1.5f * u, a(white, 0.28f));
  }
  // the status strip
  if (!stL.empty()) {
    const float sy = listY + listH + 10 * u, sh = 18 * u + float(stL.size()) * 19 * u;
    ui.roundRect(x, sy, w, sh, 10 * u, s.statusBad ? a(tone::accent, 0.22f) : a(white, 0.1f));
    float ty = sy + 9 * u;
    for (const std::string& l : stL) { ui.textLH(x + 14 * u, ty, 19 * u, 13.5f * u, UiFont::BodySemi, white, l); ty += 19 * u; }
  }
  ui.popAlpha();
  // the mode chip and the key hints, between the money and the pane (wrapping upward)
  {
    auto K = [&](const char* id) { return prompts::K(in, id); };
    const std::string mode = s.pad && s.vmouse ? "MOUSE" : s.pad ? "AIM" : s.look ? "LOOK AROUND" : "CURSOR";
    std::vector<Hint> hs;
    if (s.pad && s.vmouse) hs = {{{K("vmouse")}, "Mouse off"}, {{K("move")}, "Point"}, {{K("confirm")}, "Click \xC2\xB7 buy & place"}, {{K("cancel")}, "Empty hand"}, {{K("look")}, "Look"}, {{K("view")}, "Rotate"},
                                 {{K("pickup")}, "Move"}, {{K("alt")}, "Sell 50%"}, {{K("map")}, "Done"}};
    else {
      if (s.pad) hs.push_back({{K("vmouse")}, "Mouse on"});
      hs.push_back({{K("move")}, "Walk"});
      hs.push_back({{K("prevItem"), K("nextItem")}, "Browse"});
      hs.push_back({{s.pad ? K("jump") : std::string("Click")}, "Buy & place"});
      hs.push_back({s.pad ? std::vector<std::string>{K("view")} : std::vector<std::string>{K("view"), "Wheel"}, "Rotate"});
      hs.push_back({{K("pickup")}, "Move"});
      hs.push_back({{K("alt")}, "Sell 50%"});
      hs.push_back({{K("restart")}, "Empty hand"});
      hs.push_back({{s.pad ? K("map") : K("furnish")}, "Done"});
    }
    const float left = 250 * u, right = px - 24 * u, kh = ui.kcHeight(u), chipH = 24 * u, rowH = std::max(kh, chipH), fs = std::max(11 * d, 11 * u), gap = std::max(4 * d, 6 * u);
    const float chipW = chipWidth(ui, chipH, mode);
    auto hintW = [&](const Hint& h) { float hw = ui.textWidth(h.label, fs, UiFont::BodySemi, 0.1f); for (size_t i = 0; i < h.caps.size(); i++) hw += ui.kcWidth(u, h.caps[i]) + (i + 1 < h.caps.size() ? 4 * u : gap); return hw; };
    // rows (flex-wrap), then drawn from the bottom row up
    std::vector<std::vector<int>> rows(1);
    float rx = left + chipW + 18 * u;
    for (size_t i = 0; i < hs.size(); i++) {
      const float hw = hintW(hs[i]);
      if (rx + hw > std::max(right, left + chipW + 200 * u) && !rows.back().empty()) { rows.emplace_back(); rx = left; }
      rows.back().push_back(int(i));
      rx += hw + 22 * u;
    }
    float ry = H - 24 * u - float(rows.size()) * rowH - float(rows.size() - 1) * 10 * u;
    for (size_t r = 0; r < rows.size(); r++) {
      float hx = left;
      if (r == 0) {
        const float cy = ry + (rowH - chipH) / 2;
        ui.roundRect(hx, cy, chipW, chipH, chipH / 2, hex(0x0d1828, 0.7f));
        chip(ui, hx, cy, chipH, s.look && !s.pad ? tone::amber : white, mode);
        hx += chipW + 18 * u;
      }
      std::vector<Hint> rowHs;
      for (int i : rows[r]) rowHs.push_back(hs[size_t(i)]);
      hints(ui, hx, ry + (rowH - kh) / 2, u, rowHs, a(white, 0.92f), a(white, 0.6f));
      ry += rowH + 10 * u;
    }
  }
  // a red vignette for a refused purchase (0.4 s)
  if (s.denyAge < 0.4) {
    const float al = float(1 - s.denyAge / 0.4);
    ui.gradientGrid(0, 0, W, H, 16, 10, [&](float fx, float fy) {
      const float r = std::min(1.f, std::hypot((fx - 0.5f) * 2, (fy - 0.5f) * 2) / 1.414f);
      return vec4(0.816f, 0.204f, 0.173f, 0.4f * std::clamp((r - 0.5f) / 0.5f, 0.f, 1.f) * al);
    });
  }
  return L;
}

} // namespace sl
