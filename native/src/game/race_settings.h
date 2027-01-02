// RACE SETTINGS (Jan 2 2027, the user: "add more settings to races in singleplayer so you can make them way harder"): who you
// race against and how they ride, where you start, the snow, the weather, what a mistake costs. Only for races you ride alone
// against the racers of the game; kept in the save ("raceSetup"). Harder settings pay more.
#pragma once
#include <functional>
#include <string>
#include <vector>

namespace sl {
class Ui;
class Input;
struct UiNav;

struct RaceSetup {
  enum Row { Level, Rivals, Nerve, Faults, Wait, Grid, Snow, Sky, Gate, Fall, ROWS };
  int v[ROWS] = {0, 2, 0, 0, 0, 0, 0, 0, 0, 0};
  int operator[](int r) const { return v[r]; }
  bool operator==(const RaceSetup& o) const { for (int i = 0; i < ROWS; i++) if (v[i] != o.v[i]) return false; return true; }
  /// how many rivals line up
  int rivals() const { return v[Rivals] == 0 ? 5 : v[Rivals] == 1 ? 9 : 14; }
  /// the field (racebots::difficulty 0 .. 5) for a race rated `own`
  int field(int own) const { return v[Level] ? v[Level] - 1 : own; }
  /// the snow holds your edges (1: as always)
  double hold() const { return v[Snow] == 0 ? 1.0 : v[Snow] == 1 ? 0.84 : 0.7; }
  double gatePenalty() const { return v[Gate] == 1 ? 2.0 : 0.5; }
  /// the prize over that of the same field without any of this
  double prize() const;
  /// the ready-made ones: 0 Normal, 1 Hard, 2 Brutal, 3 Legend
  static RaceSetup preset(int i);
  static const char* presetName(int i);
  int presetOf() const;              // (-1: your own mix)
  std::string name() const;          // "Normal" .. "Legend", "Your own"
  std::string inShort() const;       // what differs from Normal, in a few words
  std::string text() const;          // for the save: "0,2,0,..."
  static RaceSetup fromText(const std::string& s);
};

/// the page where you change them
struct RaceSetupView {
  RaceSetup set;
  std::function<std::string(const RaceSetup&)> prize;   // the poster's foot: what a win pays
  std::function<void(const RaceSetup&)> changed;
  std::function<void()> closed;
  int row = 0;
  double openedAt = -1, changedAt = -10;
  int frames = 0;
  std::vector<float> lift;
};
bool frameRaceSetup(Ui& ui, const UiNav& nav, const Input& in, RaceSetupView& v, double dt, double now);

} // namespace sl
