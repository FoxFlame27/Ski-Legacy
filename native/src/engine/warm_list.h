#pragma once
// The ways the game draws (gfx::Device::warm): program | layout of the points | picture drawn into | state, one a line.
// Noted by the game itself while it played (SKI_LEGACY_WAYS=<file>, see game.cpp), at the lowest quality and at Balanced
// and High; one a graphics card or a quality has no use for is passed over.
namespace sl::shaders {
inline constexpr const char* kWarmList =
#include "engine/warm_list.inc"
    ;
}
