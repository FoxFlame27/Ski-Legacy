// Back to the piste (the car's own key, U, on your skis): off the runs, stuck between trees or in deep snow, it puts you on
// the nearest run, on its groomed snow, clear of everything that stands there, facing down it. (The user, Dec 31 2026: "add
// a button that resets you back to the piste when you are off piste", "make it like a key like u ... like the car".)
#pragma once
#include "core/math.h"
#include <string>
#include <vector>

namespace sl {

class World;
class Scenery;

namespace to_piste {

struct Line { const std::vector<dvec2>* pts; bool open = true; };   // (a run's middle, from its top down)
struct Spot { bool ok = false; double x = 0, z = 0, heading = 0, away = 0; int run = -1; };

/// where the key would put somebody standing at `from`: the nearest point of any run (one that lies above you counts as
/// farther: nobody walks up), moved toward your side of it, on groomed snow and clear of trees, posts and nets
Spot find(World& world, const Scenery& scenery, const std::vector<Line>& runs, const dvec3& from);

} // namespace to_piste
} // namespace sl
