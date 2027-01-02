#include "game/buildmenu.h"
#include "core/prompts.h"
#include "game/ui_widgets.h"
#include "game/uikit.h"
#include "core/assets_path.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "platform/platform.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>

namespace sl {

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

// the furniture catalogue: a printed page the height of the picture's right side, the goods standing free on the paper,
// each with its name and its price; the one in your hand comes forward, blue
BuildMenuLayout drawBuildMenu(Ui& ui, const BuildMenuState& s, const Input& in) {
  using namespace kit;
  BuildMenuLayout L;
  const float k = unit(ui), W = float(ui.width()), H = float(ui.height());
  Ui::Tabular tab(ui);
  // (it slides in from its edge by moving, not by a transform: the list's clip does not apply under one)
  const float in0 = settle(s.shownFor, 0.25), pw = std::round(std::min(444 * k, W * 0.5f)), px = std::round(W - pw * in0), pad = 24 * k;
  const float x = px + pad, w = pw - 2 * pad, headH = 74 * k;
  const vec2 p = s.pointer;
  auto inside = [&](float rx, float ry, float rw, float rh) { return p.x >= rx && p.x <= rx + rw && p.y >= ry && p.y <= ry + rh; };
  L.column = vec4(px - 8 * k, 0, pw + 34 * k, H);
  L.over = p.x >= 0 && inside(px - 8 * k, 0, pw + 34 * k, H);
  ui.roundRect(px - 7 * k, 0, pw, H, 0, vec4(0.035f, 0.055f, 0.110f, 0.34f));
  ui.roundRect(px, 0, pw, H, 0, paper);
  ui.roundRect(px, 0, pw, headH, 0, blue);
  ui.textLH(x, 0, headH, 50 * k, UiFont::CondHeavy, white, "Furnish");
  {
    std::string m = dollars(s.money);
    const float mf = fitSize(ui, m, 38 * k, 26 * k, UiFont::CondHeavy, w * 0.5f);
    ui.textLH(x + w, 0, headH, mf, UiFont::CondHeavy, white, m, UiAlign::Right);
  }
  // the list's geometry first (the room at the top of the scrolled list is the lit one)
  const float roomH = 52 * k, gapX = 14 * k, gapY = 12 * k, cardW = (w - gapX) / 2, thumbH = cardW * 0.66f, cardH = thumbH + 66 * k;
  struct Card { int item; float cx, cy; };
  std::vector<Card> cards;
  L.itemSpan.assign(s.items.size(), {0.f, 0.f});
  L.cardCentre.assign(s.items.size(), vec2(-1));
  float ly = 6 * k;
  for (size_t c = 0; c < s.categories.size(); c++) {
    L.catTop.push_back(ly);
    ly += roomH;
    int q = 0;
    for (size_t i = 0; i < s.items.size(); i++) {
      if (s.items[i].category != s.categories[c].first) continue;
      const float cy = ly + float(q / 2) * (cardH + gapY);
      cards.push_back({int(i), float(q % 2) * (cardW + gapX), cy});
      L.itemSpan[i] = {cy, cy + cardH};
      q++;
    }
    if (q) ly += float((q + 1) / 2) * (cardH + gapY);
    ly += 8 * k;
  }
  const float contentH = ly + 10 * k;
  int curCat = 0;
  for (size_t c = 0; c < L.catTop.size(); c++) if (L.catTop[c] <= s.scroll + 14 * k) curCat = int(c);
  // the rooms, as the catalogue's index under its title
  float y = headH;
  {
    const float th = 46 * k;
    float fs = 23 * k, tw0 = 0;
    for (const auto& c : s.categories) tw0 += ui.textWidth(c.second, fs, UiFont::CondItalic);
    const float n = float(std::max<size_t>(1, s.categories.size())), room = pw - 12 * k - 12 * k * n;
    if (tw0 > room) { fs *= room / tw0; tw0 = room; }
    const float gap = (pw - 12 * k - tw0) / n;
    float tx = px + 6 * k;
    ui.roundRect(px, y, pw, th, 0, white);
    for (size_t c = 0; c < s.categories.size(); c++) {
      const std::string& t = s.categories[c].second;
      const float tw = ui.textWidth(t, fs, UiFont::CondItalic) + gap, hh = 34 * k, hy = y + (th - hh) / 2, l = hh * uiw::LEAN * 0.5f;
      const bool on = int(c) == curCat;
      L.tabs.push_back({int(c), vec4(tx, y, tw, th)});
      if (inside(tx, y, tw, th)) L.tab = int(c);
      if (on) ui.polyAA({vec2(tx + 2 * k + l, hy), vec2(tx + tw - 2 * k + l, hy), vec2(tx + tw - 2 * k - l, hy + hh), vec2(tx + 2 * k - l, hy + hh)}, blue);
      ui.textLH(tx + tw / 2, y, th, fs, on ? UiFont::CondItalic : UiFont::CondBold, on ? white : L.tab == int(c) ? blue : ink, t, UiAlign::Center);
      tx += tw;
    }
    y += th;
  }
  // the line at the foot (what just happened; red when it was refused)
  std::vector<std::string> stL;
  if (!s.status.empty()) stL = uiw::wrap(ui, kit::commas(s.status), 24 * k, UiFont::CondBold, w);
  const float stH = stL.empty() ? 0 : 22 * k + float(stL.size()) * 29 * k;
  const float listY = y, listH = std::max(40 * k, H - 40 * k - stH - listY);   // (40: the keys' strip at the foot, which ran over this line's words)
  L.viewH = listH; L.maxScroll = std::max(0.f, contentH - listH);
  const float scroll = std::clamp(s.scroll, 0.f, L.maxScroll);
  ui.pushClip(px - 10 * k, listY, pw + 10 * k, listH);
  for (size_t c = 0; c < s.categories.size(); c++) {
    const float hy = listY + L.catTop[c] - scroll;
    if (hy > listY + listH || hy + roomH < listY) continue;
    ui.textLH(x, hy, roomH, 36 * k, UiFont::CondHeavy, blue, s.categories[c].second);
  }
  for (int pass = 0; pass < 2; pass++)
    for (const Card& c : cards) {
      const auto& it = s.items[size_t(c.item)];
      const bool sel = it.id == s.hand;
      if (sel != (pass == 1)) continue;
      float dx = 0, deny = 0;
      if (it.id == s.denyId && s.denyAge < 0.55) {   // a shake, red for a moment
        const float q = float(s.denyAge / 0.55);
        dx = 6 * k * std::sin(q * 4 * 3.14159265f) * (1 - q);
        deny = std::clamp((0.6f - q) / 0.3f, 0.f, 1.f);
      }
      const float cx = x + c.cx + dx, cy = listY + c.cy - scroll;
      if (cy > listY + listH || cy + cardH < listY) continue;
      const bool hv = L.over && p.y >= listY && p.y <= listY + listH && inside(cx, cy, cardW, cardH), shortM = s.money < it.price;
      if (hv) L.card = c.item;
      if (const float t0 = std::max(cy, listY), t1 = std::min(cy + cardH, listY + listH); t1 > t0) L.cards.push_back({c.item, vec4(cx, t0, cardW, t1 - t0)});
      if (cy >= listY && cy + cardH <= listY + listH) L.cardCentre[size_t(c.item)] = vec2(cx + cardW / 2, cy + cardH / 2);
      const float g = sel ? 5 * k : 0;
      if (sel) sheet(ui, cx - g, cy - g, cardW + 2 * g, cardH + 2 * g, k, blue, 1.1f);
      else if (deny > 0.01f) ui.roundRect(cx, cy, cardW, cardH, 0, mix(paper, red, 0.9f * deny));
      else if (hv) sheet(ui, cx, cy, cardW, cardH, k, white, 0.8f);
      if (sel) ui.roundRect(cx, cy, cardW, thumbH, 0, paper);
      if (const BuildThumbs* T = s.thumbs) {
        int q = -1;
        for (size_t i = 0; i < T->ids.size(); i++) if (T->ids[i] == it.id) { q = int(i); break; }
        if (q >= 0 && T->texW > 0) {
          const float x0 = float((q % T->cols) * T->w), y0 = float((q / T->cols) * T->h);
          const float ih = thumbH, iw = std::min(cardW, ih * float(T->w) / float(T->h));
          ui.image(T->tex, cx + (cardW - iw) / 2, cy, iw, ih, vec2((x0 + 0.5f) / float(T->texW), (y0 + 0.5f) / float(T->texH)),
                   vec2((x0 + float(T->w) - 0.5f) / float(T->texW), (y0 + float(T->h) - 0.5f) / float(T->texH)));
        }
      }
      const float ny = cy + thumbH + 3 * k;
      ui.textLH(cx + 10 * k, ny, 27 * k, 23 * k, UiFont::CondBold, sel ? white : ink, uiw::ellipsis(ui, it.name, 23 * k, UiFont::CondBold, cardW - 18 * k));
      ui.textLH(cx + 10 * k, ny + 26 * k, 32 * k, 30 * k, UiFont::CondHeavy, sel ? white : shortM ? red : ink, dollars(it.price));
    }
  ui.popClip();
  if (L.maxScroll > 0) {
    const float bh = std::max(26 * k, listH * listH / contentH);
    ui.rect(px + pw - 9 * k, listY + (listH - bh) * scroll / L.maxScroll, 6 * k, bh, ink);
  }
  if (!stL.empty()) {
    const float sy = listY + listH;
    ui.roundRect(px, sy, pw, H - sy, 0, s.statusBad ? red : ink);
    float ty = sy + 11 * k;
    for (const std::string& l : stL) { ui.textLH(x, ty, 29 * k, 24 * k, UiFont::CondBold, white, l); ty += 29 * k; }
  }
  // what your hands can do, on the strip at the foot
  {
    auto K = [&](const char* id) { return prompts::K(in, id); };
    std::vector<Key> ks;
    if (s.pad && s.vmouse) ks = {{{K("confirm")}, "Buy and place"}, {{K("view")}, "Rotate"}, {{K("pickup")}, "Move"}, {{K("alt")}, "Sell for half"}, {{K("vmouse")}, "Pointer off"}, {{K("map")}, "Done"}};
    else {
      ks.push_back({{K("prevItem"), K("nextItem")}, "Leaf"});
      ks.push_back({{s.pad ? K("jump") : std::string("Click")}, "Buy and place"});
      ks.push_back({{K("view")}, "Rotate"});
      ks.push_back({{K("pickup")}, "Move"});
      ks.push_back({{K("alt")}, "Sell for half"});
      if (s.pad) ks.push_back({{K("vmouse")}, "Pointer"});
      else ks.push_back({{std::string("Right mouse"), std::string("Tab")}, "Look around"});
      ks.push_back({{s.pad ? K("map") : K("furnish")}, "Done"});
    }
    keys(ui, k, ks);
  }
  // a red rim for a refused purchase (0.4 s)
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
