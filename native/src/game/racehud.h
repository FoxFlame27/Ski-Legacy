// The race HUD and the results screen: the graphics of a ski race on television (game/ui_widgets.h, the live family),
// tight on the picture's edges, its middle free.
//   panels     bottom left one bar: the place, the time, and what slides out from behind it: the interval at a checkpoint
//              (green ahead, red behind) and the penalty (yellow); over it the racer ahead and the gap. Top left the course's name
//              for the first seconds and a small tower of the standings (the leader, you between your neighbours), top
//              centre the sign to the next gate, at the right edge the course as a rule down to the finish and the speed
//   overlays   the start lights with 3-2-1-GO, race control's word (WRONG WAY, RESPAWN...), the intro's lower third (the
//              course, its stats) over the letterbox bars
//   results    the timing sheet: a dark head with the course, your place (the first three on their metal), time /
//              personal best / penalties / prize money / top speed and your times at the checkpoints, the field on white
//              (a row each, yours red, DNF rows quieter; a field over 8 gets the compact rows) and the buttons (RETRY R / NEXT ENTER / MENU ESC, or the open-world races' single
//              OK); left / right / A D choose, Enter / Space confirm, Esc, R
#pragma once
#include "engine/ui.h"
#include "game/menus.h"
#include <string>
#include <vector>

namespace sl {

struct RaceHudState {
  std::string course, difficulty;        // (difficulty: the field's)
  std::string rating;                    // the course's own grade, its colour on the bars ("" the race red)
  bool trial = false;                    // a practice run: no position panel
  double time = 0;
  int position = 0, total = 0;
  int checkpoint = 0, checkpoints = 0;
  std::vector<float> cpAt;               // where the checkpoints stand on the course, 0..1 like `progress`
  bool hasNext = false;
  std::string nextLabel = "NEXT";        // NEXT / GATE
  double nextDist = 0, nextAngle = 0;    // m, degrees relative to the view (0 = ahead, + = right)
  double toFinish = -1, progress = 0;    // m, 0..1
  double speed = 0;                      // m/s
  bool mph = false;                      // (SETTINGS - Speed unit)
  double penalty = 0;
  struct Row { std::string name; double gap = 0; bool me = false; };
  std::vector<Row> standings;            // in order
  double shownFor = 10;                  // s since the panels came up (their slide-in)
  // overlays
  std::string countdown;                 // "3" "2" "1" "GO" ("" none)
  double countdownAge = 0;               // s since this numeral came up
  struct Split { bool on = false; int index = 0, total = 0; double split = 0, delta = 0; bool hasDelta = false; std::string name; double age = 0; } split;
  std::string notice;
  int noticeKind = 0;                    // 0 info, 1 bad, 2 good
  double noticeAge = 0, noticeFor = 1.8;
  // the intro's lower third (presentation.js lowerThird)
  struct Third { bool on = false; std::string kicker, title; std::vector<std::pair<std::string, std::string>> stats; double age = 0, left = 9;
                 struct Row { int place = 0; std::string name, time; bool me = false; }; std::vector<Row> rows;   // the podium: the top 3
                 bool bars = true;
                 // per stat (same index as stats, may be shorter): a unit set small after the value (.pl3-stat b small), a
                 // course rating's sign before it (.diff-sign)
                 std::vector<std::string> units, signs; } third;
};
void drawRaceHud(Ui& ui, const RaceHudState& s, float hudScale = 1);
/// the speed at the right edge, over its fine scale (races, skiing, driving); gear: a white block before it ("" none)
/// limit: the road's, km/h, as its round sign beside the bar and the red end of the scale (0 none)
void drawSpeedBar(Ui& ui, double speed, bool mph, const std::string& gear = "", int limit = 0);
/// presentation.js sting(): a dark curtain with the label sweeps across; 0.9 s, covered 36-60 %
void drawStinger(Ui& ui, const std::string& label, double age);
/// presentation.js cinematic() / skipHint(): the letterbox bars (0..1 grown) and "SKIP [SPACE]" in the bottom bar (0..1)
void drawCineBars(Ui& ui, float bars, float skip, const std::string& label, const std::string& key);
/// presentation.js badge(): the REPLAY badge under the top bar (a breathing red dot, the word, the replay's clock, SLOW MOTION)
void drawReplayBadge(Ui& ui, const std::string& time, bool slow, double age, double now);

struct RaceResults {
  std::string courseName, difficulty, rating;
  bool trial = false;
  struct Row { std::string name; double time = 0, gap = 0; bool me = false, dnf = false; };
  std::vector<Row> rows;
  int place = 0;
  double time = 0;
  bool dnf = false;
  int medal = 0;                         // 0 none, 1 gold, 2 silver, 3 bronze
  bool pb = false;
  double previousBest = -1, penalty = 0, prizeMult = 1;
  long long prize = 0, points = 0;
  struct Choice { std::string id, label, key; };   // key: R / ENTER / ESC
  std::vector<Choice> choices;
  // (left empty the display's own log of the run fills them in)
  struct Split { std::string name; double time = 0, delta = 0; bool hasDelta = false; };
  std::vector<Split> splits;
  double topSpeed = 0;                   // m/s
  bool mph = false;
  // state
  int focus = -1;
  double shownAt = -1;
};
/// one frame of the results screen: input, then drawing; returns the chosen id ("" while it is up)
std::string frameRaceResults(Ui& ui, const UiNav& nav, const Input& in, RaceResults& r, double now);

} // namespace sl
