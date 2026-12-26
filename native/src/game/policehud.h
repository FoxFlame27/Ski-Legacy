// The police HUD, in the display's own language (game/ui_widgets.h, the live family), tight on the picture's right edge:
//   the chase       the stars and how near they are, what to do in the colour of how it stands, how long you have to stay
//                   out of their sight with its scale, what else is out for you; down its leaning edge a light that turns
//                   blue and red; their radio under it
//                   before a chase no stars yet: how far it has come (noticed, stop, ticket)
//   the ticket      the officer's form: what you did and what each thing costs, pay or go
//   the cell        the time left, what for, how to get out
//   what is said    the officer's and the loudspeaker's words, a subtitle with his name at its head
//   the slam        a big white word for a hit (PIT!) with a red flash round the screen's edge
//   Arrested        a broad bar across the picture, the lights taking turns at its ends, and why
#pragma once
#include "engine/ui.h"
#include <string>
#include <utility>
#include <vector>

namespace sl {

struct PoliceHudState {
  std::string t;                 // the chase clock "1:23" (not shown: the time that counts is `esc`)
  int stars = 1, cars = 0;
  bool search = false, gain = false, hot = false, air = false;
  std::string state, stateCls;   // the chip (stateCls: "hot" / "lost" / "")
  std::string rb, tyres;         // ROADBLOCK · 120 M / 2 TYRES FLAT ("" hides)
  std::string msg, tip, heli, heliCls, radio;
  double radioAge = 10;          // s since the radio line came in (it types in)
  std::string esc, escOf;        // how long to stay out of their sight, "0:12" ("" hides the escape part)
  double frac = 0;
  std::string near;
  double shownFor = 10;          // s since the box came up (it slides in)
  double now = 0;                // for the blinking
  int stage = -1;                // before a chase: 0 noticed, 1 asked to stop, 2 the stop (-1: a chase, the stars)
};
/// draws the box; returns its top edge (drawable px) so other bottom-left cards can stack over it
float drawPoliceHud(Ui& ui, const PoliceHudState& s);
/// the ticket: its lines (what, $), the sum, the two answers; btn: where they are (x, y, w, h), for the mouse
struct TicketView {
  std::string when, note;        // the clock; a line under the sum
  std::vector<std::pair<std::string, std::string>> lines;
  std::string total, run, runSub, selectKey, laterKey;
  int focus = 0;
  double age = 0;
  vec4 btn[2] = {vec4(0), vec4(0)};
};
void drawTicket(Ui& ui, TicketView& v);
/// in the cell: "0:32", what for, how to get out sooner ("" none); frac: how much of it is done
struct JailView { std::string left, reason, tip, key; double frac = 0, age = 10; };
void drawJail(Ui& ui, const JailView& v);
/// what somebody says: age s of dur
void drawSaid(Ui& ui, const std::string& who, const std::string& text, double age, double dur);
/// a patrol car sees you speeding: slow down and nothing comes of it. ok: you did
void drawSpeedNotice(Ui& ui, int kmh, int limit, bool ok, double age, double left);
/// the big word on a hit: k 0..1 the flash's strength, age s since it started
void drawPoliceSlam(Ui& ui, const std::string& text, const std::string& sub, double age, double k);
/// the ARRESTED moment (bustedBanner): age s since it started (over after ~3.5 s)
void drawBusted(Ui& ui, const std::string& word, const std::string& sub, double age);

} // namespace sl
