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
  // the board: the full height of the picture's right side, 420u wide (at most the window less 32 px); it slides in from
  // its edge (by moving, not by a transform: the list's clip does not apply under one)
  const float in0 = ease(s.shownFor / 0.25);
  const float pw = std::round(std::min(std::max(420 * u, 260 * d), W - 32 * d)), px = std::round(W - pw * in0), top = 0, bottom = H;
  const float x = px + 18 * u, w = pw - 36 * u;
  const vec2 p = s.pointer;
  auto inside = [&](float rx, float ry, float rw, float rh) { return p.x >= rx && p.x <= rx + rw && p.y >= ry && p.y <= ry + rh; };
  L.over = p.x >= 0 && inside(px - 8 * u, top, pw + 34 * u, bottom - top);
  float y = std::round(board(ui, px, pw, u, "Furnish", "Your chalet", "$" + thousands(s.money)));
  // the list's geometry first (the tab of the room at the top of the scrolled list is the lit one)
  const float headFs = 16 * u, gridGap = 10 * u, cardW = (w - gridGap) / 2, thumbH = cardW * 0.7f, cardH = thumbH + 54 * u;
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
  // the rooms' tabs, one row in the strip under the head
  {
    const float th = std::round(40 * u);
    float fs = 19 * u, tw0 = 0;
    for (const auto& c : s.categories) tw0 += ui.textWidth(c.second, fs, UiFont::CondBold);
    const float n = float(std::max<size_t>(1, s.categories.size())), room = pw - 10 * u * n;
    if (tw0 > room) { fs *= room / tw0; tw0 = room; }
    const float pad = (pw - tw0) / n;
    float tx = px;
    ui.rect(px, y, pw, th, live::ink2);
    for (size_t c = 0; c < s.categories.size(); c++) {
      const std::string& t = s.categories[c].second;
      const float tw = ui.textWidth(t, fs, UiFont::CondBold) + pad;
      const bool hv = inside(tx, y, tw, th);
      if (hv) L.tab = int(c);
      boardTab(ui, tx, y, tw, th, fs, t, int(c) == curCat, hv);
      tx += tw;
    }
    y += th;
  }
  // the status strip's height (it sits under the list)
  std::vector<std::string> stL;
  if (!s.status.empty()) stL = wrap(ui, s.status, 20 * u, UiFont::CondBold, w);
  const float stH = stL.empty() ? 0 : 22 * u + float(stL.size()) * 24 * u;
  const float listY = y, listH = std::max(40 * u, bottom - stH - listY);
  L.viewH = listH; L.maxScroll = std::max(0.f, contentH - listH);
  const float scroll = std::clamp(s.scroll, 0.f, L.maxScroll);
  // the list
  ui.pushClip(px, listY, pw, listH);
  for (size_t c = 0; c < s.categories.size(); c++) {
    const float hy = listY + L.catTop[c] - scroll;
    if (hy > listY + listH || hy + 14 * u < listY) continue;
    ui.textLH(x, hy, headFs * 1.2f, 21 * u, UiFont::CondBold, live::ink, s.categories[c].second);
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
    // the thumbnail on a light ground (the renders are lit for one), the name and the price under it
    ui.rect(cx, cy, cardW, cardH, sel ? live::red : hv ? live::mist : live::snow);
    ui.rect(cx, cy, cardW, thumbH, hex(0xdfe6ef));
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
    if (sel) ui.roundRectStroke(cx, cy, cardW, cardH, 0, 3 * u, live::red);
    else if (deny > 0.01f) ui.roundRectStroke(cx, cy, cardW, cardH, 0, 3 * u, a(live::red, deny));
    const float ny = cy + thumbH + 5 * u;
    ui.textLH(cx + 11 * u, ny, 23 * u, 19 * u, UiFont::CondBold, sel ? live::white : live::ink, ellipsis(ui, it.name, 19 * u, UiFont::CondBold, cardW - 22 * u));
    ui.textLH(cx + 11 * u, ny + 22 * u, 22 * u, 20 * u, UiFont::CondItalic, sel ? live::white : shortM ? live::red : live::onWhite, "$" + thousands(it.price));
  }
  ui.popClip();
  if (L.maxScroll > 0) {
    const float sh = std::max(24 * u, listH * listH / contentH), sy = listY + (listH - sh) * scroll / L.maxScroll;
    ui.rect(px + pw - 6 * u, sy, 4 * u, sh, live::onWhite);
  }
  // the status strip
  if (!stL.empty()) {
    const float sy = listY + listH;
    ui.rect(px, sy, pw, H - sy, s.statusBad ? live::red : live::ink);
    float ty = sy + 11 * u;
    for (const std::string& l : stL) { ui.textLH(x, ty, 24 * u, 20 * u, UiFont::CondBold, white, l); ty += 24 * u; }
  }
  // the mode chip and the key hints, between the money and the pane (wrapping upward)
  {
    auto K = [&](const char* id) { return prompts::K(in, id); };
    const std::string mode = s.pad && s.vmouse ? "Mouse" : s.pad ? "Aim" : s.look ? "Look around" : "Cursor";
    std::vector<Hint> hs;
    if (s.pad && s.vmouse) hs = {{{K("vmouse")}, "Mouse off"}, {{K("move")}, "Point"}, {{K("confirm")}, "Click, buy and place"}, {{K("cancel")}, "Empty hand"}, {{K("look")}, "Look"}, {{K("view")}, "Rotate"},
                                 {{K("pickup")}, "Move"}, {{K("alt")}, "Sell 50%"}, {{K("map")}, "Done"}};
    else {
      if (s.pad) hs.push_back({{K("vmouse")}, "Mouse on"});
      hs.push_back({{K("move")}, "Walk"});
      hs.push_back({{K("prevItem"), K("nextItem")}, "Browse"});
      hs.push_back({{s.pad ? K("jump") : std::string("Click")}, "Buy and place"});
      hs.push_back({s.pad ? std::vector<std::string>{K("view")} : std::vector<std::string>{K("view"), "Wheel"}, "Rotate"});
      hs.push_back({{K("pickup")}, "Move"});
      hs.push_back({{K("alt")}, "Sell 50%"});
      hs.push_back({{K("restart")}, "Empty hand"});
      hs.push_back({{s.pad ? K("map") : K("furnish")}, "Done"});
    }
    const float left = 250 * u, right = px - 24 * u, kh = ui.kcHeight(u), chipH = 24 * u, rowH = std::max(kh, chipH), fs = kh * 0.74f;
    const float chipW = chipWidth(ui, chipH, mode);
    auto hintW = [&](const Hint& h) { float hw = ui.textWidth(h.label, fs, UiFont::Cond) + 4 * u; for (const std::string& c : h.caps) hw += keyWidth(ui, kh, c) + 3 * u; return hw; };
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
        chip(ui, hx, cy, chipH, s.look && !s.pad ? live::yellow : white, mode);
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
