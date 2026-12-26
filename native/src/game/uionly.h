// SKI_LEGACY_UIONLY=all | name,name...  (with --autotest --png out.png): every panel of the game drawn over a still
// picture, without loading the world: starts in seconds. Names: uiTestScreens() (a prefix is enough: "shop,menu_").
// SKI_LEGACY_UISIZES=1280x720,1920x1080,...  each size in turn (out_<name>_<height>.png; one size: out_<name>.png);
// SKI_LEGACY_UIBG=folder  the still pictures: shop.png, auto.png, default.png; SKI_LEGACY_UIKEYS=ddrc...  keys pressed
// before the photo (u d l r c = confirm, x = cancel, q e = the shoulder keys).
#pragma once
#include <string>

namespace sl {
namespace gfx { class Device; }
namespace platform { class Platform; }
class Ui; class Save; class Input;
int runUiOnly(platform::Platform& plat, gfx::Device& dev, Ui& ui, Save& save, Input& input, const std::string& png);
} // namespace sl
