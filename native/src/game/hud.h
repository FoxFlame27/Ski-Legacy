// The HUD, drawn like the race's graphics and the resort's signs (game/ui_widgets.h, the live family), tight on the
// picture's edges.
//   top left      where you are as a piste marker: the run's colour and number, its name on white; clock and weather
//                 under it, then what there is to do; off the runs the key that takes you back to one
//   top centre    the way to the mark as a sign that points: the next turn, how far, the street, run or lift it takes you
//                 on to (game/navguide.h); without such a way a compass tape with the mark on it. The messages under it
//   bottom left   the money, a change sliding out beside it; the controls board above it (once per save)
//   bottom right  the speed over its scale; the gear and the road's limit when you drive; the skis / car over it
//   bottom centre what the key does here, the ride hint
//   upper middle  a trick's name as you land it
// On the piste it empties itself: moving on skis leaves the speed and the way; the place's name comes up when you turn
// on to another run, what there is to do when it changes, the money when it does. Standing still brings the rest back.
// SETTINGS: HUD full / minimal / off (showSpeedo, showInfo, showMoney, showForecast), HUD size, speed unit, 12 / 24 h
// clock, show FPS.
#pragma once
#include "core/input.h"
#include "engine/ui.h"
#include "game/economy.h"
#include "game/navguide.h"
#include <array>
#include <string>
#include <vector>

namespace sl {

struct HudFrame {
  double speed = 0;                 // m/s
  bool speedo = true;               // (hidden while riding a lift / train)
  std::string location, weather = "Clear", forecast, skiName;
  int runDiff = -1, runNumber = 0;  // the location is a run: its grade and number (else -1)
  std::string gear;                 // driving: what the gear lever says ("3", "R"), the road's limit (km/h, 0 none), the damage (%)
  int limit = 0;
  double damage = 0, sinceHit = 1e9;   // (its damage in per cent, s since the last blow that left a dent)
  std::array<float, 8> hurt{};      // how badly each eighth of it is hurt, from the nose on round over its left side (Drive::hurt)
  double hour = 10;
  std::string prompt, promptKey;    // promptKey: the keycap label (K('interact'))
  std::string objective;
  std::string corner, cornerKey;    // a small hint under them all, its key first ("Back to the piste")
  bool waypoint = false;
  double wpAngle = 0, wpDist = 0;   // angle relative to the view (rad, + = right)
  double heading = 0;               // the view's compass heading (rad, 0 = north, + = clockwise)
  std::string wpLabel;
  NavGuide::State nav;              // the way there (step None: by the compass)
  int ontoDiff = -1, ontoNumber = 0;   // it takes you on to a run: its grade and number
  bool driving = false;             // (the way's sign is a road's blue one)
  bool skiing = false;              // on your skis, on the snow: the HUD clears itself while you move
  std::string rideHint;
  float fps = 0;
  bool inRace = false;              // body.in-race: the race panels replace #info, #money, #waypoint, #speedo, #prompt, #ride-hint
  bool onlyFlash = false;           // body.outfit-open (a full-screen shop): everything but the flash is hidden
  bool hideHint = false;            // no controls card (indoors, on a ride, under a card dialog)
  bool hidePrompt = false;          // a card dialog is up
  bool cinema = false;              // a race's intro, podium or replay runs: no messages, no trick names over it
};

class Hud {
public:
  enum class Flash { Good, Bad, Gold };
  void flash(const std::string& text, Flash kind, double now, double ms = 1800);
  /// a line that goes on counting (metres to your ski, seconds to the next cabin), asked for again and again: it stands
  /// there once, only its words change, and it goes soon after nobody asks for it any more
  void status(const std::string& text, Flash kind, double now);
  /// a trick landed: its name alone, wiped in and out in the upper middle of the picture
  void trick(const std::string& name, double now) { trick_ = name; trickAt_ = now; }
  /// the controls board (hud.js controlsHint): up for `secs`, gone once you set off
  void controlsHint(double now, double secs = 15);
  void draw(Ui& ui, const HudFrame& f, Save& save, const Input& in, double now);
  std::string lastFlash() const { return flashText_; }
private:
  void drawDamage(Ui& ui, const HudFrame& f, float rest, float foot, float dt);
  float damageShown_ = 0;
  std::string trick_;
  double trickAt_ = -10;
  std::string flashText_;
  Flash flashKind_ = Flash::Good;
  double flashUntil_ = -1, flashAt_ = -1, hintAt_ = -1, hintUntil_ = -1;
  bool flashLive_ = false;          // (what stands there is a status)
  float flashW_ = 0;                // (the bar's width, eased as the words change)
  bool hintSeen_ = false;
  std::string obj_;                 // the objective shown, and when it changed (it slides in)
  double objAt_ = -10;
  std::string place_;               // the place shown, and when it changed
  double placeAt_ = -10, last_ = -1, moving_ = 0;
  std::string prompt_, promptKey_;  // the prompt on its way out keeps its words
  float promptK_ = 0;
  std::string corner_, cornerKey_;  // (the small hint, the same way)
  float cornerK_ = 0;
  float quiet_ = 0, navK_ = 0, navW_ = 0, flashY_ = -1;   // (eased: cleared for skiing, the guide's card and its width, the flash's place)
};

} // namespace sl
