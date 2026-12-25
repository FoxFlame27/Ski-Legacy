// The pictures and signs in the rooms (game/room_decor), drawn: mountain landscapes in print, notices, screens.
#pragma once
#include "core/math.h"
#include <string>
#include <vector>

namespace sl {
class RoomKit;
namespace room_art {
/// a mountain landscape, w x h px; mood: 0 a clear winter day, 1 evening glow, 2 blue hour, 3 a sunny morning with firs
vec4 landscape(RoomKit& k, int w, int h, unsigned seed, int mood);
/// a sign: a coloured ground, a line in capitals and smaller ones under it
vec4 sign(RoomKit& k, int w, int h, const std::string& ground, const std::string& ink, const std::string& title, const std::vector<std::string>& lines, bool cross = false);
vec4 monitor(RoomKit& k, int w, int h, unsigned seed);      // a patient monitor's traces and figures
vec4 desktop(RoomKit& k, int w, int h, const std::string& title);   // a computer's screen: a list of appointments
vec4 clockFace(RoomKit& k, int s);
vec4 exitSign(RoomKit& k, int w, int h);
vec4 chart(RoomKit& k, int w, int h);                       // a temperature chart on a clipboard
vec4 pinboard(RoomKit& k, int w, int h, const std::string& title, const std::vector<std::string>& notes);
vec4 price(RoomKit& k, int w, int h, const std::string& car, const std::string& price, const std::string& paint);
vec4 magazine(RoomKit& k, int w, int h, unsigned seed);
vec4 label(RoomKit& k, int w, int h, const std::string& ground, const std::string& ink, const std::string& text);
}
} // namespace sl
