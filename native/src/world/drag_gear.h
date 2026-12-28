// The button lift's hanger, for whoever has to stand on it (world/drag_lifts.cpp, player/skier_rig.cpp): metres.
#pragma once
namespace sl::draggear {
constexpr double HOLD = 0.88;                                         // where the hand holds the stick, metres up from its plate: just under its two rings, the arm reaching out
constexpr double ROPE = 5.2, BACK = 1.8;                              // the rope over the snow; how far ahead of its rider the drum runs
constexpr double OUTLET = 1.12, STICK = 1.2445, HOOK = 0.1237;        // lift/drag_seat.glb: (lift/drag_headbox.glb) the cord's outlet under the rope; the stick down to its plate, how far its lower end hooks back under you
} // namespace sl::draggear
