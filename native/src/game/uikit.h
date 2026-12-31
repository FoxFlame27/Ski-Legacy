// The one language of every menu and panel: THE RESORT PRINTS IT. (Ten lines; every screen is held against them.)
//  1  A panel is a thing the resort could print, sew, hang or hand to you: a price tag, a clothes rail, a notice board, a
//     lift ticket, a road-book page, a bill. Never a "window".
//  2  Material: snow-white card, warm paper, enamel in the royal blue of the main menu, ink, spruce boards. Solid, never
//     see-through; one hard shadow down to the right as of a sheet lying on another; no glow, no outline, no round corner.
//  3  Red is THE action of the screen, once. Piste green / blue / red / black and yellow only where they mean that.
//  4  One typeface, Barlow Condensed: names and titles heavy italic, reading text semibold. The sizes jump (a price 70 to
//     90, a name 40, text 24), nothing under 18 at 1280 x 720.
//  5  The thing itself is the picture: your skier, the car, the jackets, the skis, the rims, at the largest size the
//     screen has. Never an icon of it in a square.
//  6  One screen, one button; it says what it does and what it costs ("Buy for $400").
//  7  What is chosen comes forward: it lifts, grows and turns blue. No bar at its side, no outline.
//  8  A cut slanted like the lettering is a title; a perforated line is where you tear off or pay; a tilt of one or two
//     degrees is a hand that pinned it. Each only for that.
//  9  Your money hangs in the top right corner of every place that takes it.
// 10  Motion is the material's: things hang, drop, are pinned, 150 to 250 ms, once, then hold still.
#pragma once
#include "engine/ui.h"
#include "game/ui_widgets.h"
#include <string>
#include <utility>
#include <vector>

namespace sl { class Input; }
namespace sl::kit {

inline const vec4 white{1, 1, 1, 1}, paper{0.973f, 0.965f, 0.937f, 1}, ink{0.063f, 0.110f, 0.196f, 1}, blue{0.082f, 0.275f, 0.784f, 1}, blueDeep{0.055f, 0.196f, 0.588f, 1};
inline const vec4 red{0.890f, 0.137f, 0.196f, 1}, redDeep{0.722f, 0.078f, 0.133f, 1}, quiet{0.298f, 0.349f, 0.443f, 1}, rule{0.808f, 0.824f, 0.855f, 1}, kraft{0.855f, 0.808f, 0.710f, 1};
inline const vec4 green{0.082f, 0.451f, 0.306f, 1}, yellow{0.957f, 0.792f, 0.263f, 1}, steel{0.62f, 0.66f, 0.71f, 1}, steelDeep{0.28f, 0.32f, 0.38f, 1};
vec4 alpha(const vec4& c, float a);
vec4 mix(const vec4& a, const vec4& b, float k);

/// the page's unit: 1 at 1280 x 720
float unit(const Ui& ui);
/// eased 0..1 over `s` seconds
float settle(double age, double s);
/// a value that follows its goal (list selections): frame-rate independent
void follow(float& v, float goal, double dt, float speed = 14);

// ---- the pictures (public/ui/kit_*.webp + kit.json, made by the picture script: rendered from the game's own models)
void load(gfx::Device* dev, platform::Platform* plat);
/// (photos of single panels: the pictures there and then, not unpacked beside the game)
void waitForPictures(bool on);
bool has(const std::string& name);
/// width / height of a picture (1 when it is missing)
float aspect(const std::string& name);
/// fitted into the box, centred (standing on the box's foot with foot = true)
void picture(Ui& ui, const std::string& name, float x, float y, float w, float h, const vec4& tint = vec4(1), bool foot = false);
/// stretched over the box (its proportions let go), mirrored when `flip`
void stretched(Ui& ui, const std::string& name, float x, float y, float w, float h, bool flip = false);
/// a dyed product: `name`_d in the colour, `name`_a (its second colour: a jacket's lining and sleeve band) in `second`,
/// `name`_f (the parts that keep theirs, the sheen) over it
void product(Ui& ui, const std::string& name, float x, float y, float w, float h, const vec4& colour, bool foot = false, const vec4& second = vec4(0));
/// a wall of upright spruce boards; with its beams (top / bottom) as a notice board has
void wall(Ui& ui, float x, float y, float w, float h, float k, float shade = 1);
void beam(Ui& ui, float x, float y, float w, float h);

// ---- the pieces
/// the hard shadow of a sheet, the sheet
void shadow(Ui& ui, float x, float y, float w, float h, float k, float lift = 1);
void sheet(Ui& ui, float x, float y, float w, float h, float k, const vec4& c = white, float lift = 1);
/// an enamel title: its right end cut like the lettering; returns its width
float bannerWidth(Ui& ui, float fs, const std::string& label, float pad);
float banner(Ui& ui, float x, float y, float h, float fs, const std::string& label, const vec4& c = blue, float pad = -1, const vec4& text = white);
/// your money, right edge xr
void money(Ui& ui, float xr, float y, float k, long long v);
/// the one button: flat red, the label, the key to press on a white cap; off: greyed, says why instead
void action(Ui& ui, float x, float y, float w, float h, float fs, const std::string& label, const std::string& key, bool hot, bool off = false, float press = 0, const vec4& c = red);
/// a perforated line; with half-moon notches at its ends in the ground's colour when notch > 0
void perforation(Ui& ui, float x0, float x1, float y, float k, const vec4& c);
void perforationV(Ui& ui, float x, float y0, float y1, float k, const vec4& c);
/// a ticket's outline: a sheet with a notch bitten out of either side at `cut` (px from its left)
void ticket(Ui& ui, float x, float y, float w, float h, float cut, float k, const vec4& c, float lift = 1);
void barcode(Ui& ui, float x, float y, float w, float h, const vec4& c, unsigned seed);
/// a swing tag: the corners cut at the top, the punched hole, its string up to (sx, sy)
void swingTag(Ui& ui, float x, float y, float w, float h, float k, vec2 string, const vec4& c = white);
/// a rubber stamp, tilted
void stamp(Ui& ui, float cx, float cy, float fs, const std::string& s, const vec4& c, float deg = -9);
/// a tick mark
void tick(Ui& ui, float cx, float cy, float s, float w, const vec4& c);
/// a chevron (dir +1 right, -1 left)
void chevron(Ui& ui, float cx, float cy, float s, float w, const vec4& c, int dir = 1);
/// a steel tube along x, lit from above
void rail(Ui& ui, float x0, float x1, float y, float r);
void post(Ui& ui, float x, float y0, float y1, float r);
/// the keys of the screen, on an ink strip at the foot of the picture, from its left edge
struct Key { std::vector<std::string> caps; std::string what; };
void keys(Ui& ui, float k, const std::vector<Key>& ks, bool right = false);
/// text cut to its width / wrapped; returns the height used
float para(Ui& ui, float x, float y, float w, float fs, float lh, UiFont f, const vec4& c, const std::string& s, int maxLines = 99);
/// the largest size up to fs at which s fits w (not under lo): then cut with an ellipsis
float fitSize(const Ui& ui, std::string& s, float fs, float lo, UiFont f, float w);
/// "JACKETS" -> "Jackets"
std::string word(const std::string& s);
/// "Forward · push" -> "Forward, push"
std::string commas(std::string t);
std::string dollars(long long v);

/// everything drawn while it lives is turned about (cx, cy) by `deg`
struct Tilt { Ui& u; Tilt(Ui& ui, float cx, float cy, float deg); ~Tilt(); };

} // namespace sl::kit
