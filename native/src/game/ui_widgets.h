// The pieces the game's screens share: the front-end menus' paper panels and brush buttons (style.css), and the glass
// family of everything in the game itself (HUD, races, boards, shops, the map): dark glass, white lettering, one accent.
// Also medals, wrapped text, the key hint rows. Everything in drawable pixels; u = Ui::cssU().
#pragma once
#include "engine/ui.h"
#include <string>
#include <utility>
#include <vector>

namespace sl::uiw {

/// upper case (ASCII and the Latin-1 letters: ä ö ü é ...)
std::string upper(const std::string& s);
/// "1,234"
std::string thousands(long long v);
/// word-wraps to maxW (explicit \n kept)
std::vector<std::string> wrap(const Ui& ui, const std::string& s, float size, UiFont f, float maxW, float tracking = 0);
/// the text cut with an ellipsis so it fits maxW (text-overflow: ellipsis)
std::string ellipsis(const Ui& ui, const std::string& s, float size, UiFont f, float maxW, float tracking = 0);
/// .rh-panel / .paper: white paper with menu.js brushClip(seed, amp, side) and the panels' drop shadow
void paper(Ui& ui, float x, float y, float w, float h, int seed, float amp, float side, float u, const vec4& c = vec4(1), bool shadow = true);
/// .brush-btn (height h, font size fs, the label from padL): the paint stroke, the label, an optional keycap after it;
/// focused: shifted 14u, tilted 1 degree, the red bar. Returns its width (max(minW, the label's)).
float brushButtonWidth(Ui& ui, float minW, float h, float fs, const std::string& label, float u, const std::string& cap = "");
float brushButton(Ui& ui, float x, float y, float minW, float h, float fs, const std::string& label, int seed, bool focused, float u, const std::string& cap = "",
                  float alpha = 1, const vec4& fill = vec4(1), const vec4& ink = vec4(-1));
/// .medal: the ribbon and the disc (kind 1 gold, 2 silver, 3 bronze, 0 none: a dashed ring); m = the disc's diameter;
/// (x, y) = the top-left of its m x 1.22 m box
void medal(Ui& ui, float x, float y, float m, int kind, bool number = true);
/// a key hint row (.hint: keycaps + an upper-case label, 22u apart) from x; returns the x after it
struct Hint { std::vector<std::string> caps; std::string label; };
float hints(Ui& ui, float x, float y, float u, const std::vector<Hint>& hs, const vec4& col = vec4(1, 1, 1, 0.88f), const vec4& border = vec4(1, 1, 1, 0.7f), float maxX = 1e9f);

/// the in-game display's dark glass (HUD, police, navigation): a soft-shadowed slate panel with a hairline rim
void glass(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha = 1);
/// white lettering that stays readable on snow (a soft dark shadow under it), in a CSS line box
float inkLH(Ui& ui, float x, float y, float lh, float size, UiFont f, const vec4& c, const std::string& s, UiAlign a = UiAlign::Left, float tracking = 0);

// ---- the glass family: what every in-game panel and screen is made of
/// its tones: white lettering in three strengths, hairlines, one warm accent, amber for money and work, green for good
namespace tone {
inline const vec4 ink{1, 1, 1, 1}, dim{1, 1, 1, 0.74f}, faint{1, 1, 1, 0.52f}, line{1, 1, 1, 0.12f}, track{1, 1, 1, 0.16f};
inline const vec4 accent{1.0f, 0.353f, 0.278f, 1}, amber{1.0f, 0.757f, 0.353f, 1}, green{0.373f, 0.827f, 0.604f, 1}, sky{0.416f, 0.659f, 1.0f, 1};
inline const vec4 dark{0.078f, 0.137f, 0.227f, 1};     // lettering on white
}
/// the in-game display's unit: grows with the window, slower than the menus' u (0.93 at 1280 x 720, 1.24 at 1080p, 1.84 at 4K)
float hudU(const Ui& ui);
inline float ease(double t) { const float k = t <= 0 ? 0.f : t >= 1 ? 1.f : float(t); return 1 - (1 - k) * (1 - k) * (1 - k); }
/// a denser pane for what is read, not glanced at (boards, shops, tables)
void pane(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha = 1);
/// a small-caps heading, 14u line; returns its width
float heading(Ui& ui, float x, float y, float u, const vec4& c, const std::string& s, UiAlign al = UiAlign::Left);
/// the solid white key (the interaction prompt's): h high; returns its width
float key(Ui& ui, float x, float y, float h, const std::string& label, float alpha = 1);
float keyWidth(Ui& ui, float h, const std::string& label);
/// a list row's ground: k 0..1 = focused (a lit pane with the accent bar), hov: the mouse is on it
void rowBack(Ui& ui, float x, float y, float w, float h, float u, float k, bool hov = false);
/// a button: quiet glass, solid white when focused; kind 1: the screen's main action (amber when idle), 2: a warning
enum class Btn { Plain, Main, Warn };
float buttonWidth(Ui& ui, float minW, float h, float fs, const std::string& label, const std::string& cap = "");
void button(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool focused, Btn kind = Btn::Plain, const std::string& cap = "", float alpha = 1);
/// a pill with small caps in a tone; returns its width (h high)
float chipWidth(const Ui& ui, float h, const std::string& label);
float chip(Ui& ui, float x, float y, float h, const vec4& c, const std::string& label, bool solid = false);
/// a round-ended progress bar
void bar(Ui& ui, float x, float y, float w, float h, float frac, const vec4& c);
/// a darkening from a screen's edge (0 left, 1 right, 2 both and the middle) so that lettering holds on snow
void scrim(Ui& ui, int side, float reach, float alpha);
/// a run's sign: 0 green, 1 blue, 2 red discs, 3 the black one (white rim); r = its radius
void runSign(Ui& ui, float cx, float cy, float r, int diff, const std::string& number = "");
/// the way to go: a dart turned by `ang` (rad, 0 = up, + = right)
void dart(Ui& ui, float cx, float cy, float r, float ang, const vec4& c);
/// a road sign's bent arrow for the next turn (ang: rad, + = right, about +-pi: turn round); s = its box
void turnArrow(Ui& ui, float cx, float cy, float s, float ang, const vec4& c);

} // namespace sl::uiw
