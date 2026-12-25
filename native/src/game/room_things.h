// The furniture and fittings several of the rooms share (game/room_decor), built with the RoomKit: +z is their front,
// y = 0 the floor they stand on (or their middle, for what hangs on a wall or from the ceiling).
#pragma once
#include "game/room_kit.h"

namespace sl::room_things {
void ficus(RoomKit& k, const mat4& M, float height, unsigned seed);          // a pot with a small-leaved tree
void monstera(RoomKit& k, const mat4& M, float height, unsigned seed);       // ... with large leaves
void flowers(RoomKit& k, const mat4& M, const vec3& bloom, unsigned seed);   // a small vase, on a table
/// a window's frame and casements in its opening w x h (its middle at 0 on the wall's face), the glass at z = glass, a sill
void window(RoomKit& k, const mat4& M, float w, float h, float glass, Surf s, const vec3& colour, const vec3& sill);
void ceilingPanel(RoomKit& k, const mat4& M, float w, float d);              // a light panel in a tiled ceiling, facing down
void downlight(RoomKit& k, const mat4& M, float r = 0.075f);
void pendant(RoomKit& k, const mat4& M, float r, float drop, const vec3& shade);   // hangs `drop` from the ceiling at y = 0
void smokeDetector(RoomKit& k, const mat4& M);
void extinguisher(RoomKit& k, const mat4& M);                                // on its wall hook, its foot at y = 0
void wallClock(RoomKit& k, const mat4& M, float r);
void armchair(RoomKit& k, const mat4& M, const vec3& hide, float seat = 0.47f);
void bench(RoomKit& k, const mat4& M, int seats, float seatW, const vec3& hide);
void swivelChair(RoomKit& k, const mat4& M, const vec3& cloth);
void roundTable(RoomKit& k, const mat4& M, float r, float h);
void computer(RoomKit& k, const mat4& M, const vec4& screen);                // its screen, keyboard, mouse, the cable, on a desk
void telephone(RoomKit& k, const mat4& M);
void rug(RoomKit& k, const mat4& M, float w, float l);
/// a flat floor or ceiling piece, its texture in metres
Geo flat(float x0, float x1, float z0, float z1, float y);
}
