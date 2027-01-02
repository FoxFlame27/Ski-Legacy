// The job board up close (the language: game/uikit.h): the village's notice board fills the picture, spruce boards in a
// timber frame. Every job is a paper card pinned at its right (the title, what and how long, the pay); the picked one,
// drawn forward and blue, is spread out as a sheet at the left: a picture of what it is about, the brief, and on the part
// that is torn off the pay, large, and the one button (Take the job). The job you are on hangs first, its button gives it
// back (asked twice). A closed job (the taxi without a car) is on brown paper and says why.
// Arrows / the D-pad pick a job, Enter takes it, Esc closes; a click picks, a second one takes.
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
  double openedAt = -1, detailAt = 0, nopeAt = -10, clickAt = -10;
  bool sure = false;       // giving the job back: asked once
  std::vector<float> lift; // how far each card has come forward
};
// The RACING stand on the same kind of board: the course's poster with its start number, its length, drop and level, the
// rivals' strength (four words, the chosen one blue) and Start the race; the start list of all courses at the right.
// Up / down pick the course, left / right the difficulty, Enter starts, Esc closes.
struct RaceStandView {
  struct C { std::string name, tagline, level; double length = 0, best = -1; int drop = 0, bestPlace = 0, medal = 0; };
  std::vector<C> courses;
  int i = 0, diff = 1;       // diff: 0 easy, 1 medium, 2 hard, 3 superhard
  std::function<void(int course, int diff)> start;
  std::function<void()> settings;   // the race settings' page (none: no such button)
  std::string setName;              // "Normal", "Brutal" ...
  std::string rivals;               // the rivals the settings name instead of the four words ("World Cup"), "": the words count
  int field = 14;
  std::function<void()> closed;
  // state
  double openedAt = -1;
  float scroll = 0, scrollTarget = 0;
  bool reveal = true;
  int frames = 0;
  double pickAt = -10;
  std::vector<float> lift;
};
bool frameRaceStand(Ui& ui, const UiNav& nav, const Input& in, RaceStandView& v, double dt, double now);

/// one frame: input, then drawing; false once it closed
bool frameJobBoard(Ui& ui, const UiNav& nav, const Input& in, JobBoardView& v, double dt, double now);

} // namespace sl
