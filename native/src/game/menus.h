// The front-end menus and the in-game card dialogs (src/ui/menu.js, the card dialog of src/ui/hud.js, the shops).
//
//   MAIN        PLAY · CONTROLS · STATS · SETTINGS · QUIT (over the live world)
//   PLAY        SINGLEPLAYER · MULTIPLAYER · BACK; then CHOOSE YOUR SKIER the first time (MAN / WOMAN on the 3D
//               showcase, left / right or drag to turn) and START
//   MULTIPLAYER (Phase 6) the server and its worlds (the server's /health), your account: a name to register (typed;
//               the platform's user name suggested) or JOIN A WORLD with the stored one, USE ANOTHER NAME; the pause
//               menu online: the world's players and LEAVE MULTIPLAYER
//   PAUSE       RESUME · CONTROLS · STATS · SETTINGS · MAIN MENU · RETURN TO VILLAGE · QUIT GAME (Esc / Menu / +)
//   SETTINGS    menu.js SET_ROWS: graphics (the six presets, render scale, shadows, brightness, frame rate limit,
//               fullscreen), audio, controls, camera, HUD, player (skier, account, reset progress)
//   CONTROLS    every action with its keyboard key and controller button (Xbox / PlayStation / Switch glyphs, the
//               connected family or a preview), rebinding by capture, resets, and the reference of what each does
//   STATS       the career
//   DIALOG      the card dialog every shop / counter uses: a title, a line, options with price chips (short of money:
//               greyed), tabs (the outfit shop), close
// Navigation: the D-pad / left stick / arrows / W A S D move the focus (held: repeats), confirm / cancel per family
// (Switch: A right / B bottom), Enter / Space / Esc / Backspace, LB / RB or Q / E switch tabs; the mouse hovers, clicks
// and scrolls. The main menu: white paint strokes, blue italic condensed lettering. Everything else is printed matter
// (uikit.h): the pause menu a signpost, settings / controls / stats a booklet, a dialog a spoken line and tickets.
#pragma once
#include "core/input.h"
#include "core/math.h"
#include "engine/ui.h"
#include "game/economy.h"
#include <functional>
#include <string>
#include <vector>

namespace sl {

/// menu input for one frame (game.cpp buildNav)
struct UiNav {
  bool up = false, down = false, left = false, right = false, confirm = false, cancel = false, menu = false;
  bool tabPrev = false, tabNext = false;
  float wheel = 0;
  vec2 mouse{-1};
  bool mouseMoved = false, click = false, mouseDown = false, rightClick = false;
  vec2 stickL{0}, stickR{0};      // analog (trail map pan)
  float zoomIn = 0, zoomOut = 0;  // triggers / keys held (trail map)
  std::vector<platform::Key> keys;    // keys pressed this frame (rebinding)
  std::string text;                   // typed text this frame (UTF-8, while text input is on)
  int padButton = -1;                 // a controller button pressed this frame (rebinding)
  bool usingPad = false;
};

/// builds UiNav from the frame's events and the input state (auto-repeat for held directions)
class NavBuilder {
public:
  UiNav build(const platform::Events& ev, platform::Platform& p, const Input& in, double now);
private:
  double heldSince_[4] = {-1, -1, -1, -1}, lastRep_[4] = {0, 0, 0, 0};
};

struct DialogOption {
  std::string label, sub;
  int price = -1;                 // a $ chip (-1: none, 0: FREE)
  std::string state;              // a state chip (ACTIVE, EQUIPPED, DAY PASS...)
  bool disabled = false, secondary = false;
  uint32_t swatch = 0, swatch2 = 0;   // a colour tile (outfits), 0 = none
  std::function<void()> act;
};
struct Dialog {
  std::string kicker, title, say;
  std::vector<std::string> tabs;
  int tab = 0;
  std::vector<DialogOption> options;
  std::function<void(Dialog&)> rebuild;   // called on open, after every choice and on a tab change
  bool keepOpen = false;               // a choice leaves the dialog open (shops)
};

class Menus {
public:
  enum class Screen { None, Main, PlayMode, Showcase, Controls, Stats, Settings, Pause, Dialog, Confirm, Multiplayer, Custom };
  /// (Phase 6) what the MULTIPLAYER screen shows and does (game.cpp fills it from the session)
  struct Mp {
    std::function<std::string()> account, status, server, health;   // stored name ("" none), the last line, URL, worlds
    std::function<bool()> busy, online;
    std::function<std::vector<std::string>()> players;              // your world: "World 3 · 4/50", then the names
    std::function<void(const std::string& name)> registerName;
    std::function<void()> join, forget, leave, opened, closed;     // (closed: BACK out of the screen)
    std::string suggested;                                          // the name field's first value
  } mp;
  struct Hooks {
    std::function<void()> start, resume, quit, mainMenu, village;
    std::function<void(const std::string& key)> setting;   // a SETTINGS value changed (already in the save)
    std::function<void(const std::string& id)> character;  // the showcase pick (skier_red / skier_blue)
    std::function<void(bool on)> showcase;                  // the 3D showcase on / off
    std::function<void(float dyaw)> spin;                   // drag / stick: turn the showcase skier
    std::function<void()> bindingsChanged;
    std::function<void()> resetProgress;
    struct Record { std::string name; double best = -1; int medal = 0; };   // (medal: 1 gold, 2 silver, 3 bronze)
    std::function<std::vector<Record>()> records;            // STATS: every course with your best time and medal
    std::function<void(const std::string& text, int kind)> flash;   // kind 0 good, 1 bad, 2 gold
    std::function<bool()> adminShown;                        // ("Admin · new": the account Icey27) ADMIN in the pause menu
    std::function<void()> admin;
  };

  Menus(Ui& ui, Save& save, Input& input, platform::Platform& plat) : ui_(ui), save_(save), input_(input), plat_(plat) {}
  Hooks hooks;
  bool inGame = false;              // the pause flavour (BACK goes to pause instead of main)

  void open(Screen s, int dir = 1);
  void close();
  bool isOpen() const { return screen_ != Screen::None; }
  Screen screen() const { return screen_; }
  /// opens a card dialog (rebuild() fills it)
  void openDialog(Dialog d);
  bool dialogOpen() const { return screen_ == Screen::Dialog || screen_ == Screen::Custom; }
  /// a full-screen UI of another system (the race results, the job board, the outfit shop, the racing stand...): the
  /// menus hand it each frame's input and block the game as a card dialog does (no pause); it closes itself (close())
  using CustomFrame = std::function<void(const UiNav& nav, double dt, double now)>;
  void openCustom(CustomFrame frame, std::string name = "custom");
  bool customOpen(const std::string& name = "") const { return screen_ == Screen::Custom && (name.empty() || name == customName_); }
  /// (autotest) the custom screen's focused label, set by the screen each frame
  std::string customFocus;
  /// (autotest) focusLabel() on a custom screen: the screen focuses its own item of that name
  std::function<bool(const std::string& label)> customFocusLabel;
  /// a text field has the focus (the MULTIPLAYER name): game.cpp turns the platform's text input on meanwhile
  bool textFieldFocused() const;
  /// the open dialog rebuilt (an answer from the server came in: the shop's chips follow)
  void refreshDialog() { if (screen_ == Screen::Dialog && dialog_.rebuild) dialog_.rebuild(dialog_); }
  /// the frame: input, then drawing (call between Ui::begin / end)
  void frame(const UiNav& nav, double dt, double now);
  /// (autotest) the focused item's label, and focusing an item by its label
  std::string focusedLabel() const;
  bool focusLabel(const std::string& label);
  /// (autotest / tests) the settings row index of a key
  float u() const { return u_; }
  /// (autotest) where the open list is scrolled to (px)
  float scrollTarget() const { return scrollTarget_; }
  float scrollRoom() const { return std::max(0.f, contentH_ - listH_); }
  std::string loading;              // "Loading the mountain..." while the world builds (main menu spinner)

private:
  struct Item {
    float x = 0, y = 0, w = 0, h = 0;
    std::string label;
    std::function<void()> activate;
    std::function<void(int)> adjust;            // left / right
    std::function<void(float)> clickAt;         // a click at fraction x (sliders, segments)
    bool disabled = false;
    bool inList = false;                        // in the scrolling list (hit only inside its viewport)
    int optCount = 0;                           // a choice row: its options (the select: A opens it)
    std::function<void(int)> pick;              // sets option i
  };
  void drawShade(int mode);
  void drawLogo(bool big);
  void drawHints(const std::vector<std::pair<std::string, std::string>>& hints);
  bool button(float x, float y, float minW, float h, float fontSize, const std::string& label, int seed, std::function<void()> act, bool disabled = false);
  // the printed pieces of the other screens (menupages.cpp; the language: uikit.h)
  vec4 booklet(const std::string& title, const std::vector<std::string>& pages, const std::string& pageTitle);   // the page's box
  bool turnPages(const UiNav& nav);
  int pageOf(const std::string& label) const;
  void plate(float x, float y, float w, float h, float fs, const std::string& text, const std::string& label, std::function<void()> act, bool main, bool disabled = false);
  void footKeys(const std::vector<std::pair<std::string, std::string>>& ks);
  void revealFocus(float over);

  struct Way { const char* label; std::function<void()> act; float h, fs, minW; };
  void summitSign(const std::vector<Way>& ways);   // (the main menu: the sign at the top of the run)
  void scrMain();
  void scrPlayMode();
  void scrShowcase(const UiNav& nav, double dt);
  void scrPause();
  void scrStats();
  void scrSettings();
  void scrControls();
  void scrDialog();
  void scrConfirm();
  void scrMultiplayer(const UiNav& nav);
  std::string nameField_;
  CustomFrame custom_;
  std::string customName_;
  bool inFrame_ = false, freshOpen_ = false;   // open() from outside frame(): that frame's UiNav is not for the new screen
  bool nameFieldInit_ = false;
  void handle(const UiNav& nav);
  void back();
  void setFocus(int i);
  void controlsCapture(const UiNav& nav);
  void storeBinds();
  void pickChar(int i);

  Ui& ui_;
  Save& save_;
  Input& input_;
  platform::Platform& plat_;
  Screen screen_ = Screen::None;
  std::vector<Item> items_;
  int focus_ = 0, focusPrev_ = -1;
  int selRow_ = -1, selCur_ = 0;   // the open select (a choice row: its cursor), -1 none
  // the focus look eases in and out like the CSS transitions (.brush-btn 0.18 s, .mp-row 0.2 s, .mode-card 0.3 s)
  std::vector<float> focA_;
  float dt_ = 0;
  float focusAmt(int idx, bool foc, float dur = 0.2f);
  std::vector<int> focusStack_;
  float u_ = 1, scroll_ = 0, scrollTarget_ = 0, listTop_ = 0, listH_ = 0, contentH_ = 0;
  float listRight_ = 0;                 // the scroll box's right edge (the scrollbar runs down it)
  bool focusScroll_ = true;             // the focus moved by keys / buttons: scroll it into view (not on a hover or the wheel)
  bool thumbDrag_ = false;              // the scrollbar thumb held
  float thumbGrabY_ = 0, thumbGrabScroll_ = 0;
  void drawScrollbar();
  int page_ = 0, hoverTab_ = -1;
  double pageAt_ = -10, seenPageAt_ = -20;
  std::string pendingLabel_;            // (focusLabel: a row of another page, focused once that page is laid out)
  std::vector<vec4> tabs_;              // the cover's page names (x, y, w, h)
  double t_ = 0, enterT_ = 0;
  int dir_ = 1;
  Dialog dialog_;
  // showcase
  int chi_ = 1;
  vec2 dragLast_{-1};
  // controls
  int ctlCol_ = 0;
  platform::PadFamily ctlFamily_ = platform::PadFamily::Xbox;
  bool ctlFamilyPicked_ = false;
  int captureAction_ = -1, captureCol_ = 0;
  double captureT_ = 0;
  std::string ctlStatus_;
  float refX_ = 1e9f, refScroll_ = 0, refScrollT_ = 0, refMax_ = 0;   // the CONTROLS reference panel scrolls by itself (the wheel over it)
  bool ctlStatusBad_ = false;
  Screen ctlBack_ = Screen::None;
  // confirm
  std::string confirmText_;
  std::function<void()> confirmYes_;
  Screen confirmBack_ = Screen::Settings;
  std::string pendingQuality_;
};

} // namespace sl
