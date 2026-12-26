#include "game/uionly.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/ui.h"
#include "game/adminpanel.h"
#include "game/buildmenu.h"
#include "game/economy.h"
#include "game/menus.h"
#include "game/uikit.h"
#include "game/uitest.h"
#include "platform/platform.h"
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include "stb_image_write.h"

namespace sl {

int runUiOnly(platform::Platform& plat, gfx::Device& dev, Ui& ui, Save& save, Input& input, const std::string& png) {
  auto env = [](const char* n) { const char* v = std::getenv(n); return std::string(v ? v : ""); };
  auto split = [](const std::string& s) { std::vector<std::string> o; std::stringstream ss(s); std::string t; while (std::getline(ss, t, ',')) if (!t.empty()) o.push_back(t); return o; };
  const std::vector<std::string> want = split(env("SKI_LEGACY_UIONLY"));
  std::vector<std::pair<int, int>> sizes;
  for (const std::string& s : split(env("SKI_LEGACY_UISIZES"))) { int w = 0, h = 0; if (std::sscanf(s.c_str(), "%dx%d", &w, &h) == 2 && w > 0 && h > 0) sizes.push_back({w, h}); }
  if (sizes.empty()) { int w, h; plat.drawableSize(w, h); sizes.push_back({w, h}); }
  buildThumbs(&dev, &plat);
  save.money = 2350;
  // the still pictures behind the panels
  struct Bg { gfx::Texture tex; int w = 0, h = 0; };
  std::map<std::string, Bg> bgs;
  auto bgOf = [&](const std::string& name) -> const Bg& {
    auto it = bgs.find(name);
    if (it != bgs.end()) return it->second;
    Bg b;
    std::vector<uint8_t> file, px;
    if (plat.readFile(env("SKI_LEGACY_UIBG") + "/" + name + ".png", file) && decodeImageRGBA(file, b.w, b.h, px)) {
      gfx::TextureDesc d;
      d.width = b.w; d.height = b.h; d.format = gfx::TexFormat::RGBA8; d.wrap = gfx::Wrap::Clamp; d.mipmaps = false; d.filter = gfx::Filter::Linear;
      b.tex = dev.createTexture(d, px.data());
    }
    return bgs[name] = b;
  };
  Menus menus(ui, save, input, plat);
  menus.hooks.records = []() { return std::vector<Menus::Hooks::Record>{{"Sunny Meadow", 78.1, 2}, {"Black Forest Giant Slalom", 101.4, 1}, {"Legacy World Downhill", -1, 0}, {"Glacier Super-G", 143.2, 3}, {"Ice Canyon", -1, 0}, {"Floodlight Slalom", -1, 0}}; };
  menus.mp.account = []() { return std::string("Yuki"); };
  menus.mp.status = []() { return std::string("Not connected"); };
  menus.mp.server = []() { return std::string("wss://play.example.com"); };
  menus.mp.health = []() { return std::string("3 worlds, 17 players online"); };
  menus.mp.busy = []() { return false; };
  menus.mp.online = []() { return false; };
  menus.mp.players = []() { return std::vector<std::string>{}; };
  AdminHost ah;
  ah.online = []() { return false; };
  ah.account = []() { return std::string("Icey27"); };
  ah.worldId = []() { return 1; };
  ah.money = [&]() { return int64_t(save.money); };
  ah.hour = []() { return 13.4; };
  ah.weather = []() { return 1; };
  ah.places = []() {
    std::vector<AdminHost::Place> p;
    for (const char* n : {"Legacy Village", "Chalet village", "Autohaus", "Medical centre", "Police station", "Sonnenkopf Gondola", "Adlerspitze Gondola", "Kaiserjoch Panorama Funicular and Restaurant", "Wildkogel Gondola", "Hochalm Gondola", "Gletscher Gondola"}) p.push_back({n, p.size() < 5 ? "in the valley" : "summit, 2,840 m"});
    return p;
  };
  AdminPanel admin(menus, ui, plat, input, std::move(ah));
  const std::string keys = env("SKI_LEGACY_UIKEYS");
  float mx = -1, my = -1;
  if (std::sscanf(env("SKI_LEGACY_UIMOUSE").c_str(), "%f,%f", &mx, &my) != 2) mx = -1;
  double now = 100;
  int shots = 0;
  const double t0 = plat.timeSeconds();
  for (const auto& [w, h] : sizes) {
    std::vector<std::string> names = uiTestScreens();
    names.push_back("admin");
    for (const std::string& name : names) {
      bool on = false;
      for (const std::string& q : want) if (q == "all" || name.rfind(q, 0) == 0) on = true;
      if (!on) continue;
      if (menus.isOpen()) menus.close();
      if (name == "admin") admin.open(); else uiTestOpen(menus, name);
      const Bg& bg = bgOf(name.rfind("shop", 0) == 0 ? "shop" : name.rfind("car_", 0) == 0 ? "auto" : "default");
      const int frames = 24 + int(keys.size()) * 3 + (keys.empty() ? 0 : 16);
      for (int f = 0; f < frames; f++) {
        now += 0.05;
        UiNav nav;
        nav.mouse = vec2(-1);
        if (f >= 12 && (f - 12) % 3 == 0 && size_t((f - 12) / 3) < keys.size()) {
          const char c = keys[size_t((f - 12) / 3)];
          nav.up = c == 'u'; nav.down = c == 'd'; nav.left = c == 'l'; nav.right = c == 'r'; nav.confirm = c == 'c'; nav.cancel = c == 'x'; nav.tabPrev = c == 'q'; nav.tabNext = c == 'e';
        }
        if (mx >= 0) { nav.mouse = vec2(mx, my) * (float(h) / 720.f); nav.mouseMoved = f == 12; nav.click = nav.mouseDown = f == 18; }   // SKI_LEGACY_UIMOUSE: the pointer goes there and clicks once
        dev.bindRenderTarget({}, w, h);   // (in the window's lower left corner: it is as large as the largest size asked for)
        dev.clear(0.62f, 0.72f, 0.84f, 1, true, false);
        ui.begin(w, h);
        if (bg.tex) {   // (filling the picture, cut at the sides or the top)
          const float k = std::max(float(w) / float(bg.w), float(h) / float(bg.h)), bw = float(bg.w) * k, bh = float(bg.h) * k;
          ui.image(bg.tex, (float(w) - bw) / 2, (float(h) - bh) / 2, bw, bh);
        }
        uiTestDraw(ui, nav, input, name, f * 0.05, now);
        if (menus.isOpen()) menus.frame(nav, 0.05, now);
        ui.end();
      }
      std::vector<uint8_t> px, out;
      dev.readPixels(w, h, px);
      out.resize(px.size());
      for (int y = 0; y < h; y++) std::memcpy(&out[size_t(y) * size_t(w) * 4], &px[size_t(h - 1 - y) * size_t(w) * 4], size_t(w) * 4);
      for (size_t i = 3; i < out.size(); i += 4) out[i] = 255;
      const size_t dot = png.rfind('.');
      const std::string base = dot == std::string::npos ? png : png.substr(0, dot), file = base + "_" + name + (sizes.size() > 1 ? "_" + std::to_string(w) + "x" + std::to_string(h) : std::string()) + ".png";
      if (!png.empty() && stbi_write_png(file.c_str(), w, h, 4, out.data(), w * 4)) shots++;
    }
  }
  SL_INFO("[uionly] %d photos in %.1f s", shots, plat.timeSeconds() - t0);
  return 0;
}

} // namespace sl
