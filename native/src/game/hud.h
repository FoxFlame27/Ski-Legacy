// The HUD: quiet white lettering on the picture and slim dark glass, so that the mountain stays the main thing.
//   top left      where you are, clock and weather; the objective card under it
//   top centre    the way to the mark: the next turn's arrow, how far, the street, run or lift it takes you on to
//                 (game/navguide.h); without such a way the compass strip with the mark's diamond, its name and
//                 distance. The flash messages below it
//   bottom left   money (the last change beside it), the controls hint card above it (once per save)
//   bottom right  the speed in big thin figures, the unit, the skis / car you are on
//   bottom centre the interaction prompt with its keycap (the key or button in use), the ride hint
// On the piste it empties itself: moving on skis leaves the speed and the way; the place's name comes up when you turn
// on to another run, the objective when it changes, the money when it does. Standing still brings the rest back.
// SETTINGS: HUD full / minimal / off (showSpeedo, showInfo, showMoney, showForecast), HUD size, speed unit, 12 / 24 h
// clock, show FPS.
#pragma once
#include "core/input.h"
#include "engine/ui.h"
#include "game/economy.h"
#include "game/navguide.h"
#include <string>
#include <vector>

namespace sl {

struct HudFrame {
  double speed = 0;                 // m/s
  bool speedo = true;               // (hidden while riding a lift / train)
  std::string location, weather = "Clear", forecast, skiName;
  double hour = 10;
  std::string prompt, promptKey;    // promptKey: the keycap label (K('interact'))
  std::string objective;
  bool waypoint = false;
  double wpAngle = 0, wpDist = 0;   // angle relative to the view (rad, + = right)
  double heading = 0;               // the view's compass heading (rad, 0 = north, + = clockwise)
  std::string wpLabel;
  NavGuide::State nav;              // the way there (step None: by the compass)
  bool skiing = false;              // on your skis, on the snow: the HUD clears itself while you move
  std::string rideHint;
  float fps = 0;
  bool inRace = false;              // body.in-race: the race panels replace #info, #money, #waypoint, #speedo, #prompt, #ride-hint
  bool onlyFlash = false;           // body.outfit-open (a full-screen shop): everything but the flash is hidden
  bool hideHint = false;            // body.wanted: the controls card gives its corner to the WANTED box
  bool hidePrompt = false;          // a card dialog is up
};

class Hud {
public:
  enum class Flash { Good, Bad, Gold };
  void flash(const std::string& text, Flash kind, double now, double ms = 1800);
  /// the controls hint card (hud.js controlsHint): up for `secs`, fades once you set off
  void controlsHint(double now, double secs = 15);
  void draw(Ui& ui, const HudFrame& f, Save& save, const Input& in, double now);
  std::string lastFlash() const { return flashText_; }
private:
  std::string flashText_;
  Flash flashKind_ = Flash::Good;
  double flashUntil_ = -1, flashAt_ = -1, hintAt_ = -1, hintUntil_ = -1;
  bool hintSeen_ = false;
  std::string obj_;                 // the objective shown, and when it changed (it slides in)
  double objAt_ = -10;
  std::string place_;               // the place shown, and when it changed
  double placeAt_ = -10, last_ = -1, moving_ = 0;
  std::string prompt_, promptKey_;  // the prompt on its way out keeps its words
  float promptK_ = 0;
  float quiet_ = 0, navK_ = 0, navW_ = 0, flashY_ = -1;   // (eased: cleared for skiing, the guide's card and its width, the flash's place)
};

} // namespace sl
