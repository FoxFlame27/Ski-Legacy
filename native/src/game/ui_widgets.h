// The pieces the game's screens share: the front-end menus' paper panels and brush buttons (style.css), and the live
// family of everything in the game itself (HUD, races, boards, shops): the graphics of a ski race on television
// and the signs of an Austrian resort. Flat blocks with sharp edges that lean like the lettering, tight on the picture's
// edges; dark bars for what is glanced at, white boards for what is read; no cards, shadows, pills or gradients. The
// trail map and the travel screen keep their softer panels (SoftStyle). Also medals, wrapped text, the key hint rows.
// Everything in drawable pixels; u = Ui::cssU().
#pragma once
#include "engine/ui.h"
#include <string>
#include <utility>
#include <vector>

namespace sl::uiw {

/// upper case (ASCII and the Latin-1 letters: ä ö ü é ...)
std::string upper(const std::string& s);
/// lower case, the same letters
std::string lower(std::string s);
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
/// a key hint row (.hint: keycaps + a label, 22u apart) from x, on a dark strip; returns the x after it
struct Hint { std::vector<std::string> caps; std::string label; };
float hints(Ui& ui, float x, float y, float u, const std::vector<Hint>& hs, const vec4& col = vec4(1, 1, 1, 0.88f), const vec4& border = vec4(1, 1, 1, 0.7f), float maxX = 1e9f);

/// while one is alive the shared pieces below keep the trail map's softer look (rounded dark glass)
struct SoftStyle { SoftStyle(); ~SoftStyle(); };

/// the ground of a small in-game panel: a flat dark block (the map's: a soft-shadowed slate panel)
void glass(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha = 1);
/// a line of its own over the picture, in a CSS line box: white on a dark strip (the map's: soft-shadowed lettering)
float inkLH(Ui& ui, float x, float y, float lh, float size, UiFont f, const vec4& c, const std::string& s, UiAlign a = UiAlign::Left, float tracking = 0);

// ---- the live family: its inks
namespace live {
inline const vec4 ink{0.051f, 0.063f, 0.082f, 1}, ink2{0.133f, 0.153f, 0.188f, 1};             // the bars, their second tone
inline const vec4 white{1, 1, 1, 1}, snow{0.925f, 0.933f, 0.941f, 1};                         // the boards, their second tone
inline const vec4 onInk{0.690f, 0.722f, 0.765f, 1}, onWhite{0.345f, 0.376f, 0.424f, 1};       // quieter lettering on either
inline const vec4 mist{0.836f, 0.849f, 0.864f, 1};                                            // a darker white: rules, the ground under a sample
inline const vec4 red{0.847f, 0.094f, 0.122f, 1}, redDeep{0.568f, 0.083f, 0.108f, 1}, green{0.043f, 0.537f, 0.267f, 1}, blue{0.047f, 0.345f, 0.690f, 1}, yellow{0.988f, 0.780f, 0.063f, 1};
}
/// the lean of every slanted edge: the italic lettering's own (12 degrees), as a share of the height
inline constexpr float LEAN = 0.2126f;
/// a leaning block: x and w along its lower edge, the upper edge LEAN * h further right; an end that does not lean stands
/// upright at x (x + w). Rounded to whole pixels in y, so stacked blocks meet without a seam.
void slab(Ui& ui, float x, float y, float w, float h, const vec4& c, bool leanL = true, bool leanR = true);
/// blocks side by side in one bar, leaning joints between them (a time, its penalty, ...)
struct Seg { float w; vec4 c; };
void strap(Ui& ui, float x, float y, float h, const std::vector<Seg>& segs, bool leanL = false, bool leanR = true);
/// a way sign's board: a point at its left (-1) or right (+1) end
void wayBoard(Ui& ui, float x, float y, float w, float h, const vec4& c, int point);
/// a scale of fine leaning ticks, every `major`th longer; the first `frac` of them in `on`
void scale(Ui& ui, float x, float y, float w, float h, int n, int major, float frac, const vec4& on, const vec4& off);
/// a run's colour: 0 green, 1 blue, 2 red, 3 black
vec4 runColor(int diff);
/// a run's colour as a word: "Green run" ... "Black run"
const char* runName(int diff);
/// the first three's metals: 1 gold, 2 silver, 3 bronze
vec4 metal(int place);
/// a run's marker on a chosen (dark or red) row: the sign on a white field, so that its colour holds
void runSignOn(Ui& ui, float cx, float cy, float r, int diff);
/// LOUD lettering from the game's tables as it is written: "WRONG WAY" -> "Wrong way" (names: "Ice Bridge")
std::string plain(const std::string& s, bool names = false);
/// a sentence that names keys ("Press E to get up", "hold SPACE x8"): each key as its cap; dark: dark caps, on white.
/// Returns the width; size = the lettering's
float keyedWidth(Ui& ui, const std::string& s, float size, UiFont f);
float keyedLH(Ui& ui, float x, float y, float lh, float size, UiFont f, const vec4& c, const std::string& s, bool dark = false, UiAlign al = UiAlign::Left);
/// a course's rating as a run's colour ("Easy" 0, "Medium" 1, "Hard" 2, "Expert" / "Superhard" 3, anything else -1)
int gradeOf(const std::string& rating);
/// a sign's solid arrow turned by `ang` (rad, 0 = up, + = right), s = its length
void wayArrow(Ui& ui, float cx, float cy, float s, float ang, const vec4& c);
/// large lettering straight on the picture with a fine dark edge; wipe 0..1: how much of it is uncovered from the left.
/// y = the middle of its line; returns its width
float edgeText(Ui& ui, float x, float cy, float size, UiFont f, const vec4& c, const std::string& s, UiAlign al = UiAlign::Left, float tracking = 0);
/// a large name that a narrow red bar wipes in and out again (a trick, a checkpoint): age s, life s
void wipeName(Ui& ui, float cx, float cy, float size, const std::string& s, double age, double life, float maxW);
/// what goes on round you, flush with the picture's left edge over the money: a coloured lead, the title and a large
/// value on a dark bar (frac 0..1: how far it is, as a scale; -1 none), a line on white under it
void statusBar(Ui& ui, float u, const vec4& lead, const std::string& title, const std::string& value, const std::string& sub, float frac = -1);
/// what somebody says: a subtitle on the foot line, the speaker's name at its head; age s of dur
void said(Ui& ui, const std::string& who, const std::string& text, double age, double dur);
/// a white board to read from: the full height of the picture's side (x 0, or up to its right edge), a dark head with a
/// red lead block, the title and what stands at its right; returns the y under the head. Everything on it starts BOARD_IN
/// from its edge (x u)
inline constexpr float BOARD_IN = 30;
float board(Ui& ui, float x, float w, float u, const std::string& title, const std::string& sub, const std::string& right, float alpha = 1);
/// a row's ground on a board: k 0..1 = chosen (dark, a red block at its edge), hov: the mouse is on it
void boardRow(Ui& ui, float x, float y, float w, float h, float k, bool hov = false);
/// a tab under a board's head, on the dark strip it stands in: the open one white, one with the board below
void boardTab(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool open, bool hov);
/// a form's line: the label at the left, what is filled in at the right, a rule under it; returns the value's x
float boardLine(Ui& ui, float x, float y, float w, float h, float u, const std::string& label, const std::string& value, const vec4& c = live::ink);
/// a board's button: a flat block, red when chosen, the key at its right; off: greyed; in: where its label starts (px)
void boardButton(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool focused, const std::string& cap = "", bool off = false, float in = 0);

// ---- the shared pieces of the in-game panels and of the map
/// its tones: white lettering in three strengths, hairlines, one warm accent, amber for money and work, green for good
namespace tone {
inline const vec4 ink{1, 1, 1, 1}, dim{1, 1, 1, 0.74f}, faint{1, 1, 1, 0.52f}, line{1, 1, 1, 0.12f}, track{1, 1, 1, 0.16f};
inline const vec4 accent{1.0f, 0.353f, 0.278f, 1}, amber{1.0f, 0.757f, 0.353f, 1}, green{0.373f, 0.827f, 0.604f, 1}, sky{0.416f, 0.659f, 1.0f, 1};
inline const vec4 dark{0.078f, 0.137f, 0.227f, 1};     // lettering on white
}
/// the in-game display's unit: grows with the window, slower than the menus' u (0.93 at 1280 x 720, 1.24 at 1080p, 1.84 at 4K)
float hudU(const Ui& ui);
/// that unit times SETTINGS - HUD size (the HUD tells it every frame): the bars of races, skiing and driving
float liveU(const Ui& ui);
void setHudSize(float k);
/// what the prompt and the ride hint take up at the bottom this frame (px over the foot line): what is said stands on it
void setFootTaken(float h);
float footTaken();
inline float ease(double t) { const float k = t <= 0 ? 0.f : t >= 1 ? 1.f : float(t); return 1 - (1 - k) * (1 - k) * (1 - k); }
/// a denser pane for what is read, not glanced at (boards, shops, tables)
void pane(Ui& ui, float x, float y, float w, float h, float r, float d, float alpha = 1);
/// a short heading, 14u line; returns its width
float heading(Ui& ui, float x, float y, float u, const vec4& c, const std::string& s, UiAlign al = UiAlign::Left);
/// the key to press: a solid square-cut white cap, h high (dark: a dark one, on boards); returns its width
float key(Ui& ui, float x, float y, float h, const std::string& label, float alpha = 1, bool dark = false);
float keyWidth(Ui& ui, float h, const std::string& label);
/// a list row's ground on a dark panel: k 0..1 = focused (lit, with the accent bar), hov: the mouse is on it
void rowBack(Ui& ui, float x, float y, float w, float h, float u, float k, bool hov = false);
/// a button on a dark panel: quiet, solid white when focused; kind 1: the screen's main action, 2: a warning
enum class Btn { Plain, Main, Warn };
float buttonWidth(Ui& ui, float minW, float h, float fs, const std::string& label, const std::string& cap = "");
void button(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, bool focused, Btn kind = Btn::Plain, const std::string& cap = "", float alpha = 1);
/// a small tag in a tone; returns its width (h high)
float chipWidth(const Ui& ui, float h, const std::string& label);
float chip(Ui& ui, float x, float y, float h, const vec4& c, const std::string& label, bool solid = false);
/// how far something is: a scale of fine ticks (the map's: a round-ended bar)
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
