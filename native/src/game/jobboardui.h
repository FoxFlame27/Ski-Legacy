// The job board up close, a white sheet under a dark head (game/ui_widgets.h, the live family): the day's jobs as a list
// on the left (a pictogram of its kind, the title, the time, how hard, the pay), the picked one on the right with its
// client, the brief, Pay / Tip / Time / Difficulty as a form's lines and TAKE THE JOB. The job you are on stands first in the list with CANCEL JOB / KEEP GOING. A locked job
// (the taxi without a car) is dimmed and says why. Arrows / the D-pad pick a job, Enter goes to its buttons and presses
// them, Esc goes back to the list, then closes; a click beside the board closes it.
#pragma once
#include "engine/ui.h"
#include "game/menus.h"
#include <functional>
#include <string>
#include <vector>

namespace sl {

struct JobNote {
  std::string id, type, title, brief, client, payText, tipText, minutes, lockText, takeText, status;
  int reward = 0, bonus = 0, diff = 2;   // diff 1 easy, 2 medium, 3 hard
  bool locked = false;
};
struct JobBoardView {
  std::string place;
  std::vector<JobNote> offers;
  bool hasCurrent = false;
  JobNote current;
  std::function<void(int offer)> take;
  std::function<void()> cancel, closed;
  // state
  int focus = -1;          // with a current job: 0 CANCEL JOB, 1 KEEP GOING, then the notes; else the notes
  int detail = -1, dFocus = 0;
  double openedAt = -1, detailAt = 0;
};
// The RACING stand, the same two columns: the courses on the left (number, name, tagline, the level's sign, your best
// place), the picked course on the right (name, tagline, Length / Drop / Level / Best, the AI difficulty switch, START
// RACE / CLOSE).
// Up / down pick the course, left / right the difficulty, Enter starts, Esc closes.
struct RaceStandView {
  struct C { std::string name, tagline, level; double length = 0, best = -1; int drop = 0, bestPlace = 0, medal = 0; };
  std::vector<C> courses;
  int i = 0, diff = 1;       // diff: 0 easy, 1 medium, 2 hard, 3 superhard
  std::function<void(int course, int diff)> start;
  std::function<void()> closed;
  // state
  double openedAt = -1;
  float scroll = 0, scrollTarget = 0;
  bool reveal = true;
  int frames = 0;
};
bool frameRaceStand(Ui& ui, const UiNav& nav, const Input& in, RaceStandView& v, double dt, double now);

/// one frame: input, then drawing; false once it closed
bool frameJobBoard(Ui& ui, const UiNav& nav, const Input& in, JobBoardView& v, double dt, double now);

/// the sign of a course's level: a run's round marker in its colour
void drawDiffSign(Ui& ui, float cx, float cy, const std::string& level, float u);

} // namespace sl
