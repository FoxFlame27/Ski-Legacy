// SKI_LEGACY_DEBUG=uitest: the UI screens that need a situation to show up (a race under way, its results...), drawn
// from sample states so they can be compared with the web game's screenshots without playing up to them.
#include "game/uitest.h"
#include "game/hud.h"
#include "game/racehud.h"
#include "game/carconfigui.h"
#include "game/popups.h"
#include "game/policehud.h"
#include "game/buildmenu.h"
#include "game/shopui.h"
#include "game/jobboardui.h"
#include "game/economy.h"
#include <cmath>

namespace sl {

const std::vector<std::string>& uiTestScreens() {
  static const std::vector<std::string> names = {"hud_free", "hud_ski", "hud_turn", "hud_lift", "hud_arrive", "hud_compass", "hud_drive", "hud_ride", "hud_controls", "hud_big", "hud_small", "hud_trick", "bill", "bill_free", "racehud", "race_start", "race_behind", "race_long", "race_trial", "race_count3", "race_go", "race_notice", "car_paint", "car_wheels", "car_plate", "car_sum", "car_full", "race_third", "race_podium", "race_sting", "race_replay", "race_trick", "race_trick_free", "race_results", "race_results15", "race_results_dnf", "police_pursuit", "police_watch", "police_pullover", "police_search", "police_slam", "police_busted", "police_ticket", "police_jail", "build", "build_deny", "shop", "shop_broke", "shop_trousers", "shop_helmets", "shop_goggles", "shop_kits", "shop_man", "shop_skis", "shop_clerk", "jobboard", "jobboard_detail", "jobboard_current", "racestand", "dialog", "dialog_long", "dialog_garage", "menu_pause", "menu_controls", "menu_stats", "menu_settings", "menu_play", "menu_mp", "menu_main"};
  return names;
}

void uiTestOpen(Menus& menus, const std::string& nm) {
  menus.inGame = true;
  if (nm == "menu_main") { menus.inGame = false; menus.open(Menus::Screen::Main); }
  else if (nm == "menu_pause") menus.open(Menus::Screen::Pause);
  else if (nm == "menu_controls") menus.open(Menus::Screen::Controls);
  else if (nm == "menu_stats") menus.open(Menus::Screen::Stats);
  else if (nm == "menu_settings") menus.open(Menus::Screen::Settings);
  else if (nm == "menu_play") { menus.inGame = false; menus.open(Menus::Screen::PlayMode); }
  else if (nm == "menu_mp") { menus.inGame = false; menus.open(Menus::Screen::Multiplayer); }
  else if (nm.rfind("dialog", 0) == 0) {
    auto opt = [](const char* label, const char* sub, int price = -1, const char* state = "") { DialogOption o; o.label = label; o.sub = sub; o.price = price; o.state = state; return o; };
    Dialog dd;
    if (nm == "dialog_garage") {
      dd.kicker = "Werkstatt"; dd.title = "Your Golf GTI"; dd.say = "A few dents, nothing we can't fix. It will be ready right away.";
      dd.options = {opt("Repair it", "12 % damage", 60), opt("Wash", "free with every repair", 0), opt("Not now", "")};
      dd.options.back().secondary = true;
    } else {
      dd.kicker = "Ticket office \xC2\xB7 Legacy Village"; dd.title = "Lift tickets"; dd.say = "Day pass: every lift, all day. Single rides are sold at the gate too.";
      DialogOption o3 = opt(nm == "dialog" ? "Ten rides" : "Sonnenkopf H\xC3\xBCtte season ticket", "ten single rides, no expiry", nm == "dialog" ? 4000 : 4000000);
      o3.disabled = true;
      DialogOption o4 = opt("Not now", "");
      o4.secondary = true;
      dd.options = {opt("Day pass", "every lift until the lifts close", 120), opt("Single ride", "one ride on any lift", 50), o3, o4};
      if (nm == "dialog_long") dd.options.insert(dd.options.begin() + 3, opt("Owned pass", "your pass is good until midnight, enjoy the mountain", -1, "Day pass active"));
      if (nm == "dialog_long") for (int i = 0; i < 7; i++) dd.options.insert(dd.options.begin() + 4, opt("Another ticket with a name that is far too long for the ticket it is printed on", "and a line under it that goes on and on until nobody reads it any more", 1250 + i));
    }
    menus.openDialog(dd);
  }
}

void uiTestDraw(Ui& ui, const UiNav& nav, const Input& in, const std::string& name, double age, double now) {
  static RaceResults res;
  static std::string resFor;
  auto hudState = [&]() {
    RaceHudState h;
    h.course = "Legacy World Downhill"; h.difficulty = "HARD"; h.rating = "hard";
    h.time = 41.32; h.position = 3; h.total = 15; h.checkpoint = 2; h.checkpoints = 6; h.cpAt = {0.12f, 0.27f, 0.43f, 0.58f, 0.76f, 0.9f};
    h.hasNext = true; h.nextLabel = "GATE"; h.nextDist = 184; h.nextAngle = -24;
    h.toFinish = 4820; h.progress = 0.28; h.speed = 27.4; h.penalty = 0.5;
    h.shownFor = 10 + age;
    h.standings = {{"L. Meier", 0, false}, {"A. Brunner", 0.42, false}, {"You", 1.18, true}, {"K. Oberhofer", 2.6, false}, {"T. Sonnleitner-Hutter", 3.31, false}, {"M. Egger", 5.02, false}, {"F. Huber", 7.9, false}};
    return h;
  };
  if (name.rfind("hud_", 0) == 0) {
    // the free display in each of its situations (settled: the messages a second old)
    static Hud hud;
    static Save sv;
    static std::string shown;
    static double t = 0;
    if (shown != name) { shown = name; hud = Hud(); sv = Save(); sv.tutorial = false; t = 0; }
    using Step = NavGuide::Step;
    HudFrame f;
    f.location = "Panorama"; f.runDiff = 2; f.runNumber = 14; f.hour = 12.3; f.weather = "Clear"; f.skiName = "Village Carver"; f.promptKey = "E";
    sv.money = 2350;
    t += 0.05; sv.clock = t;
    if (name == "hud_free") {
      f.objective = "Ride the gondola up, it's free"; f.prompt = "Ride the Legacy Gondola"; f.forecast = "Snow from 15:00";
      sv.lastDelta = 250; sv.lastDeltaAt = t - 1;
      if (t < 0.06) hud.flash("Day pass active", Hud::Flash::Gold, 0);
    } else if (name == "hud_ski") { f.skiing = true; f.speed = 27.4; if (t < 0.06) hud.flash("Wipeout \xC2\xB7 one more and the rescue helicopter comes", Hud::Flash::Bad, 0); }
    else if (name == "hud_turn") { f.skiing = true; f.speed = 14.2; f.waypoint = true; f.wpLabel = "Panorama Restaurant"; f.nav = {Step::Turn, 1.1, 240, "Tannenweg", "Panorama", 1830}; f.ontoDiff = 1; f.ontoNumber = 7; }
    else if (name == "hud_lift") { f.waypoint = true; f.wpLabel = "Gletscherblick"; f.nav = {Step::Lift, 0, 120, "Hochalm Gondola", "", 4200}; f.location = "Legacy Village"; f.runDiff = -1; }
    else if (name == "hud_arrive") { f.waypoint = true; f.wpDist = 45; f.wpLabel = "Hotel Sonnleitner Alpenresidenz and Wellness"; f.nav.step = Step::Arrive; f.location = "Hochalmstrasse"; f.runDiff = -1; f.runNumber = 0;
      f.prompt = "Ask Maximilian-Alexander for a ride to the upper station"; f.promptKey = "\xE2\x96\xB3"; if (t < 0.06) hud.flash("Your Mercedes-Benz G 63 was towed to the impound (Autohaus car park) \xC2\xB7 -$2,400 \xC2\xB7 repaired, available tomorrow", Hud::Flash::Bad, 0); }
    else if (name == "hud_compass") { f.waypoint = true; f.wpDist = 1240; f.wpAngle = 0.5; f.heading = 0.4; f.wpLabel = "Medical centre"; f.location = "Backcountry"; f.runDiff = -1; }
    else if (name == "hud_drive") { f.speed = 22.6; f.gear = "3"; f.limit = 50; f.damage = 12; f.skiName = "VW Golf GTI"; f.driving = true; f.waypoint = true; f.wpLabel = "Autohaus"; f.nav = {Step::Turn, -1.4, 80, "Panoramastrasse", "Dorfstrasse", 640}; f.location = "Dorfstrasse"; f.runDiff = -1; }
    else if (name == "hud_ride") { f.speedo = false; f.rideHint = "Next stop Gletscher   hold SPACE x8"; f.prompt = "Get off at Hochalm"; f.promptKey = "F"; f.location = "Hochalm Gondola"; f.runDiff = -1; }
    else if (name == "hud_controls") { hud.controlsHint(t - 2); f.objective = "Buy skis at the ski shop in Legacy Village"; f.location = "Legacy Village"; f.runDiff = -1; }
    else if (name == "hud_big" || name == "hud_small") { sv.set("hudScale", name == "hud_big" ? 1.3 : 0.8); f.waypoint = true; f.wpLabel = "Gletscherblick"; f.nav = {Step::Ahead, 0, 640, "Kaiserabfahrt", "Panorama", 2900}; f.ontoDiff = 3; f.ontoNumber = 1; f.objective = "Take the parcel to the Gletscherblick hut before 16:00"; f.prompt = "Open the locker"; sv.money = 1234567; }
    else if (name == "hud_trick") { f.skiing = true; f.speed = 12; hud.trick("Switch Double Backflip Japan Grab", t - 0.9); }
    hud.draw(ui, f, sv, in, t);
  } else if (name == "racehud") {
    RaceHudState h = hudState();
    h.position = 1; h.penalty = 0; h.split = {true, 2, 6, 41.32, -0.84, true, "CHECKPOINT 2", 0.9};
    h.standings = {{"You", 0, true}, {"L. Meier", 0.91, false}, {"A. Brunner", 1.42, false}, {"K. Oberhofer", 2.6, false}, {"T. Sonnleitner-Hutter", 3.31, false}, {"M. Egger", 5.02, false}, {"F. Huber", 7.9, false}};
    drawRaceHud(ui, h);
  } else if (name == "race_start") {          // the first seconds: the course's name, the penalty just given
    RaceHudState h = hudState();
    h.shownFor = 2 + age; h.penalty = age > 0.2 ? 0.5 : 0; h.position = age > 0.2 ? 3 : 4; h.nextLabel = "NEXT"; h.nextAngle = 4; h.checkpoint = 0; h.progress = 0.04; h.toFinish = 6430; h.time = 4.07;
    drawRaceHud(ui, h);
  } else if (name == "race_behind") {         // behind at a checkpoint, with a penalty; two-digit places
    RaceHudState h = hudState();
    h.position = 12; h.time = 83.61; h.penalty = 2.5; h.checkpoint = 4; h.progress = 0.61; h.toFinish = 2610; h.split = {true, 4, 6, 83.61, 1.42, true, "CHECKPOINT 4", 1.2}; h.nextAngle = 62; h.nextDist = 1240; h.speed = 38;
    h.standings.clear();
    for (int i = 0; i < 15; i++) h.standings.push_back({i == 11 ? "You" : "Racer " + std::to_string(i + 1), i * 0.131, i == 11});
    drawRaceHud(ui, h);
  } else if (name == "race_long") {           // long names everywhere, over an hour, in mph
    RaceHudState h = hudState();
    h.course = "Hochalm Gletscherblick Superhard World Championship Downhill"; h.difficulty = h.rating = "Superhard"; h.shownFor = 5; h.time = 3725.4; h.mph = true; h.speed = 41; h.position = 2;
    h.standings = {{"Maximilian-Alexander von Sonnleitner-Hutter", 0, false}, {"You", 74.2, true}, {"Christoph Oberhofer-Brandstaetter", 81.6, false}};
    h.total = 3;
    drawRaceHud(ui, h);
  } else if (name == "race_trial") {          // a practice run: no places
    RaceHudState h = hudState();
    h.trial = true; h.difficulty = "PRACTICE"; h.rating = "easy"; h.standings.clear(); h.penalty = 0; h.checkpoint = 3; h.progress = 0.44; h.toFinish = 3750; h.split = {true, 3, 6, 52.18, 0, false, "CHECKPOINT 3", 1};
    drawRaceHud(ui, h);
  } else if (name == "race_count3" || name == "race_go") {
    RaceHudState h = hudState();
    h.time = 0; h.penalty = 0; h.position = 1; h.speed = 0; h.progress = 0; h.checkpoint = 0; h.toFinish = 6700; h.shownFor = 2;
    h.countdown = name == "race_go" ? "GO" : "3"; h.countdownAge = 0.35;
    drawRaceHud(ui, h);
  } else if (name == "race_notice") {
    RaceHudState h = hudState();
    h.notice = "WRONG WAY"; h.noticeKind = 1; h.noticeAge = 0.6; h.noticeFor = 0;
    h.position = 14; h.standings.clear();
    for (int i = 0; i < 15; i++) h.standings.push_back({i == 13 ? "You" : "Racer " + std::to_string(i + 1), i * 1.37, i == 13});
    drawRaceHud(ui, h);
  } else if (name == "race_trick" || name == "race_trick_free") {
    static Popups pp;
    static Save sv;
    // (always 0.7 s old: the test's frames can take longer than the lettering stays)
    pp = Popups();
    if (name == "race_trick") {
      Hud hud;
      HudFrame f;
      f.inRace = true;
      sv.tutorial = false;
      hud.trick("360 Mute Grab", now - 0.7);
      hud.draw(ui, f, sv, in, now);
      drawRaceHud(ui, hudState());
    } else pp.best("PERSONAL BEST", "Top speed", "112", "KM/H", now - 0.7);
    pp.draw(ui, name == "race_trick", now);
  } else if (name == "race_podium") {
    RaceHudState h = hudState();
    h.time = 70.5; h.penalty = 0;
    h.third.on = true; h.shownFor = -10; h.third.bars = false; h.third.kicker = "PODIUM \xC2\xB7 HARD"; h.third.title = "Legacy World Downhill"; h.third.age = 2; h.third.left = 9;
    h.third.rows = {{1, "L. Meier", "1:09.32", false}, {2, "A. Brunner", "1:09.74", false}, {3, "You", "1:10.50", true}};
    drawRaceHud(ui, h);
  } else if (name == "race_sting") {
    drawStinger(ui, "REPLAY", 0.42);
  } else if (name == "race_replay") {
    RaceHudState h;
    h.third.on = true; h.third.age = 3; h.third.left = 99; h.third.title = ""; h.shownFor = -1;
    ui.rect(0, 0, float(ui.width()), 84 * ui.cssU(), ui_color::hex(0x040a16)); ui.rect(0, float(ui.height()) - 84 * ui.cssU(), float(ui.width()), 84 * ui.cssU(), ui_color::hex(0x040a16));
    drawReplayBadge(ui, "1:09.32", true, 2, now);
  } else if (name.rfind("car_", 0) == 0) {
    static CarCfgView cv;
    static std::string forName;
    if (forName != name) {
      forName = name;
      cv = CarCfgView();
      cv.carLabel = "VW Golf GTI"; cv.carPrice = 11250; cv.cfg.id = "car_vw_golf_gti"; cv.cfg.plate = "OW 57514"; cv.money = 500;
      cv.drag = [](float, float) {};
      if (name == "car_wheels") { cv.step = 1; cv.cfg.paint = "violet"; cv.cfg.rims = "gold"; cv.money = 1234567; }
      if (name == "car_plate") { cv.step = 2; cv.cfg.plate = "SKI-L3GY"; cv.cfg.custom = true; }
      if (name == "car_sum") { cv.step = 3; cv.cfg.paint = "sand"; cv.cfg.rims = "bronze"; cv.cfg.custom = true; cv.cfg.plate = "LEGACY 1"; cv.money = 250000; }
      if (name == "car_full") {
        cv.step = 3; cv.money = 90000; cv.owned = 1; cv.garageMax = 2;
        cv.garage = {{"car_vw_golf_gti", "VS 482211", "VW Golf GTI", "red", 5600, true}, {"car_mercedes_gls", "ZH 90211", "Mercedes-Benz G 63 AMG Brabus 800 Widestar", "mgrey", 152500, false}};
        cv.sellArm = "ZH 90211";
      }
      cv.openedAt = now - 3; cv.swapAt = now - 3; cv.shownStep = cv.step; cv.frames = 5;
      if (name == "car_plate") { cv.typing = true; cv.selAll = false; }
    }
    UiNav nv = nav;
    if (!std::getenv("SKI_LEGACY_UIKEYS")) { nv.confirm = nv.cancel = nv.menu = nv.click = nv.up = nv.down = nv.left = nv.right = nv.tabPrev = nv.tabNext = false; }
    nv.keys.clear(); nv.text.clear();
    if (name == "car_full") cv.scrollTarget = cv.scroll = 1e5f;
    frameCarConfig(ui, nv, in, cv, 0.016, now);
  } else if (name.rfind("bill", 0) == 0) {
    static Popups bp;
    bp.bill("Brought to the medical centre", name == "bill" ? 1500 : 0, 2250, name == "bill" ? 850 : 2350, now - 3);
    bp.draw(ui, false, now);
  } else if (name == "race_third") {
    RaceHudState h = hudState();
    h.time = 0; h.penalty = 0; h.standings.clear(); h.position = 0;
    h.third = {true, "WORLD RACING \xC2\xB7 HARD", "Legacy World Downhill", {{"LENGTH", "6.7 KM"}, {"DROP", "1,450 M"}, {"FIELD", "15"}}, 1.5, 9};
    drawRaceHud(ui, h);
  } else if (name.rfind("race_results", 0) == 0) {
    if (resFor != name) {
      resFor = name;
      res = RaceResults();
      res.courseName = "Legacy World Downhill";
      if (name == "race_results") {
        res.difficulty = res.rating = "Hard"; res.place = 3; res.time = 70.5; res.medal = 2; res.pb = true; res.previousBest = 71.34; res.penalty = 0.5; res.prize = 1880; res.prizeMult = 1.5; res.topSpeed = 34.2;
        res.splits = {{"CHECKPOINT 1", 12.84, -0.21, true}, {"CHECKPOINT 2", 27.6, 0.34, true}, {"CHECKPOINT 3", 41.32, 0.9, true}, {"CHECKPOINT 4", 58.07, 1.02, true}};
        res.rows = {{"L. Meier", 69.32, 0, false, false}, {"A. Brunner", 69.74, 0.42, false, false}, {"You", 70.5, 1.18, true, false}, {"K. Oberhofer", 71.92, 2.6, false, false},
                    {"T. Sonnleitner-Hutter", 72.63, 3.31, false, false}, {"M. Egger", 74.34, 5.02, false, false}, {"F. Huber", 77.2, 7.9, false, false}, {"S. Gruber", NAN, NAN, false, true}};
      } else if (name == "race_results15") {
        static const char* nm[14] = {"L. Meier", "A. Brunner", "K. Oberhofer", "T. Sonnleitner-Hutter", "M. Egger", "F. Huber", "S. Gruber", "P. Wolf", "J. Lang", "R. Moser", "D. Hofer", "N. Bauer", "C. Pichler", "E. Steiner"};
        res.difficulty = res.rating = "Superhard"; res.place = 1; res.time = 222.7; res.medal = 1; res.previousBest = 220.1; res.prize = 11750; res.prizeMult = 2.5; res.topSpeed = 38.9;
        for (int i = 0; i < 9; i++) res.splits.push_back({"CHECKPOINT " + std::to_string(i + 1), 21.4 + i * 23.1, 0.42 - i * 0.18, true});
        for (int i = 0; i < 15; i++) res.rows.push_back({i == 0 ? "You" : nm[i - 1], 222.7 + i * 1.37, i * 1.37, i == 0, false});
        res.choices = {{"ok", "OK", "ENTER"}};
      } else {
        res.difficulty = res.rating = "Medium"; res.place = 0; res.time = NAN; res.dnf = true; res.previousBest = 71.34; res.topSpeed = 21.7; res.splits = {{"CHECKPOINT 1", 14.02, 1.18, true}};
        res.rows = {{"L. Meier", 69.32, 0, false, false}, {"A very long racer name that will not fit the column", 69.74, 0.42, false, false}, {"You", NAN, NAN, true, true}};
      }
      res.shownAt = now - 3;
    }
    frameRaceResults(ui, nav, in, res, now);
  }
  else if (name.rfind("police_", 0) == 0) {
    PoliceHudState H;
    H.now = now; H.radioAge = 1.6; H.t = "1:23"; H.stars = 3; H.cars = 3;
    if (name == "police_pullover") {
      H.stars = 1; H.cars = 1; H.t = "0:07"; H.stage = 1; H.state = "ASKED TO STOP";
      H.msg = "Pull over and stop";
      H.tip = "At the side of the road. Go on and it's a chase.";
      H.radio = "All units: speeding \xC2\xB7 near Legacy Village"; H.near = "45 m";
    } else if (name == "police_search") {
      H.search = H.gain = true; H.state = "SEARCHING"; H.stateCls = "lost"; H.air = true; H.tyres = "2 TYRES FLAT"; H.rb = "ROADBLOCK \xC2\xB7 120 M";
      H.msg = "They lost you \xC2\xB7 stay out of sight"; H.tip = "Hidden until the bar is full, and you are away.";
      H.heli = "The helicopter is searching the area"; H.heliCls = "lost";
      H.esc = "0:12"; H.frac = 0.6; H.near = "LOST YOU \xC2\xB7 215 M"; H.cars = 5; H.stars = 5;
    } else {
      H.hot = true; H.state = "CHASE"; H.stateCls = "hot"; H.air = true;
      H.msg = "Get out of their sight"; H.tip = "Behind a ridge, houses or a wood they lose you.";
      H.heli = "Police helicopter is tracking you"; H.radio = "Suspect fleeing north-east on the Panoramastrasse!";
      H.esc = "0:26"; H.frac = 0.13; H.near = "SEEN \xC2\xB7 35 M";
    }
    if (name == "police_watch") {   // (not stopped yet: a patrol car has seen you; what the loudspeaker says)
      drawSpeedNotice(ui, 84, 50, false, 1, 5);
      drawSaid(ui, "LOUDSPEAKER", "Driver of the red Golf, slow down and stay behind the patrol car until the next lay-by.", 1, 3);
      return;
    }
    if (name == "police_ticket") {
      TicketView T;
      T.when = "14:32"; T.lines = {{"Ran into a car at 40 km/h", "$800"}, {"84 km/h in a 50 zone", "$410"}, {"Not the first time", "$120"}};
      T.total = "$1,330"; T.note = "You have $500: the rest goes on your account."; T.run = "Drive off"; T.runSub = "They come after you. Caught, it is prison.";
      T.selectKey = "ENTER"; T.laterKey = "ESC"; T.age = 2;
      drawTicket(ui, T);
      drawSaid(ui, "OFFICER", "I'm writing you a ticket.", 1, 3);
      return;
    }
    if (name == "police_jail") {
      JailView J;
      J.left = "0:32"; J.reason = "Caught fleeing the police"; J.frac = 0.3; J.tip = "You are let out when the time is up. Sooner: $320 bail, at the cell door.";
      drawJail(ui, J);
      return;
    }
    if (name != "police_busted") drawPoliceHud(ui, H);
    if (name == "police_slam") drawPoliceSlam(ui, "PIT!", "THEY SPUN YOU ROUND", 0.45, 0.8);
    if (name == "police_busted") drawBusted(ui, "ARRESTED", "You were caught by the police", 1.1);
  }
  else if (name.rfind("build", 0) == 0) {
    BuildMenuState S;
    S.money = 10970;
    S.categories = {{"living", "Living room"}, {"kitchen", "Kitchen"}, {"bedroom", "Bedroom"}, {"bath", "Bathroom"}, {"decor", "Decor"}, {"lights", "Lights"}};
    static const char* nm[] = {"Three-Seater Sofa", "Wingback Armchair", "Coffee Table", "Television bench with a very long name", "Rug", "Bookshelf", "Fireplace Stove", "Log Basket", "Kitchen Counter", "Kitchen Sink", "Fridge", "Stove"};
    static const int pr[] = {2400, 900, 650, 800, 350, 1200, 14500, 90, 5200, 1100, 2100, 2900};
    S.thumbs = buildThumbs();   // (loaded by the chalets; the sample cards borrow the first twelve renders)
    for (int i = 0; i < 12; i++) S.items.push_back({S.thumbs && size_t(i) < S.thumbs->ids.size() ? S.thumbs->ids[size_t(i)] : "i" + std::to_string(i), nm[i], i < 8 ? "living" : "kitchen", pr[i]});
    S.hand = S.items[1].id; S.look = true;
    S.status = "Click to buy \xC2\xB7 $900";
    if (name == "build_deny") { S.hand = S.denyId = S.items[6].id; S.denyAge = 0.1; S.status = "It doesn't fit there"; S.statusBad = true; }
    drawBuildMenu(ui, S, in);
  }
  else if (name.rfind("shop", 0) == 0) {
    static ShopView v;
    static std::string vFor;
    if (vFor != name) {
      vFor = name;
      v = ShopView();
      v.title = "Outfits"; v.tabs = {{"JACKETS", "JACKET"}, {"TROUSERS", "TROUSERS"}, {"HELMETS", "HELMET"}, {"GOGGLES", "GOGGLE LENS"}, {"KITS", "FULL KIT"}};
      v.money = name == "shop_broke" ? 500 : 2350;
      v.who = name == "shop_man" ? "drip" : "blue";
      if (name != "shop_clerk" && name != "shop_skis") { v.drag = [](float) {}; v.dragHint = "DRAG TO TURN"; }
      const char* slot = name == "shop_trousers" ? "trousers" : name == "shop_helmets" ? "helmet" : name == "shop_goggles" ? "lens" : "jacket";
      v.tab = name == "shop_trousers" ? 1 : name == "shop_helmets" ? 2 : name == "shop_goggles" ? 3 : name == "shop_kits" ? 4 : 0;
      if (name == "shop_skis") {
        v.title = "Ski Shop"; v.tabs = {{"SKIS", "SKIS"}, {"JACKETS", "JACKET"}, {"TROUSERS", "TROUSERS"}, {"HELMETS", "HELMET"}, {"GOGGLES", "GOGGLE LENS"}};
        for (size_t i = 0; i < kSkiCount; i++) { ShopRow r; r.name = kSkis[i].name; r.sub = "All-round ski"; r.price = kSkis[i].price; r.swatch = 4; r.pic = kSkis[i].model; if (kSkis[i].desc) r.notes.push_back(kSkis[i].desc); r.owned = i < 2; r.worn = i == 0; v.rows.push_back(r); }
        v.focus = 3; v.money = 12350;
      } else if (name == "shop_kits") {
        for (size_t i = 0; i < kOutfitKitCount; i++) { const OutfitKit& q = kOutfitKits[i]; ShopRow r; r.name = q.name; r.sub = q.desc; r.price = q.price; r.swatch = 5; r.stripes = {q.jBase, q.jAccent, q.tBase, q.helmet, q.lens}; v.rows.push_back(r); }
        v.focus = 2;
      } else {
        ShopRow o; o.name = "Original"; o.sub = "The original piece, free"; o.owned = o.worn = true; v.rows.push_back(o);
        for (size_t i = 0; i < kOutfitCount; i++) { const OutfitDef& q = kOutfits[i]; if (std::string(q.slot) != slot) continue; ShopRow r; r.name = q.name; r.sub = q.note; r.price = q.price; r.swatch = 1; r.a = q.base; r.b = q.accent; r.owned = v.rows.size() == 5; v.rows.push_back(r); }
        v.focus = 2;
        if (name == "shop_man") v.focus = 5;
        if (name == "shop_broke") { v.focus = 6; v.rows[6].price = 1450000; v.rows[4].name = "Lagoon Teal with a name far too long for its card"; v.rows[6].name = "Midnight Expedition Anniversary Edition"; v.rows[6].notes = {"This jacket has no second colour panel, so it takes the main colour only"}; }
      }
      v.openedAt = now - 3; v.swapAt = now - 3;
    }
    UiNav quiet;
    quiet.mouse = vec2(-1);
    frameShop(ui, quiet, in, v, 0.016, now);
  }
  else if (name.rfind("jobboard", 0) == 0) {
    static JobBoardView v;
    static std::string vFor;
    if (vFor != name) {
      vFor = name;
      v = JobBoardView();
      v.place = "Legacy Village";
      JobNote a0; a0.id = "a"; a0.type = "delivery"; a0.title = "Fondue cheese to Sonnenkopf H\xC3\xBCtte"; a0.client = "Sonnenkopf H\xC3\xBCtte \xC2\xB7 the chef";
      a0.brief = "We ran out of Gruy\xC3\xA8re before the lunch rush. Bring this wheel up to the chef by the door of Sonnenkopf H\xC3\xBCtte."; a0.reward = 1130; a0.bonus = 300; a0.minutes = "14 min"; a0.diff = 2;
      JobNote b0; b0.id = "b"; b0.type = "rescue"; b0.title = "Skier down \xC2\xB7 Hasenweg"; b0.client = "Ski patrol";
      b0.brief = "Marta went down beside the Hasenweg piste and hurt a knee. Get there fast (look for the crossed skis and the red jacket), load her into the rescue sled and tow it down to the patrol hut without shaking her about."; b0.reward = 2200; b0.bonus = 500; b0.minutes = "16 min"; b0.diff = 2;
      JobNote c0; c0.id = "c"; c0.type = "escort"; c0.title = "Guide Yuki to Adlerhorn H\xC3\xBCtte"; c0.client = "Ski school";
      c0.brief = "Yuki is new to skiing and wants to get to Adlerhorn H\xC3\xBCtte. Lead the way and keep Yuki close: they follow your line."; c0.reward = 1190000; c0.bonus = 200; c0.minutes = "13 min"; c0.diff = 3;
      JobNote t0; t0.id = "taxi"; t0.type = "taxi"; t0.title = "Legacy Taxi \xC2\xB7 drive fares"; t0.client = "Legacy Taxi dispatch";
      t0.brief = "Drive guests round the resort in your own car. Buy a car at the Autohaus first, then come back."; t0.payText = "$150 to 1,500"; t0.bonus = 1; t0.tipText = "up to 25%"; t0.minutes = "per fare"; t0.diff = 1;
      t0.locked = true; t0.lockText = "Buy a car at the Autohaus first"; t0.takeText = "BUY A CAR FIRST";
      v.offers = {a0, b0, c0, t0};
      if (name == "jobboard_detail") { v.detail = 1; v.detailAt = now - 2; }
      if (name == "jobboard_current") { v.hasCurrent = true; v.current = a0; v.current.status = "Cheese \xC2\xB7 Sonnenkopf H\xC3\xBCtte \xC2\xB7 9:42"; v.offers = {b0, c0, t0}; }
      v.openedAt = now - 3;
    }
    UiNav quiet;
    quiet.mouse = vec2(-1);
    frameJobBoard(ui, quiet, in, v, 0.016, now);
  }
  else if (name == "racestand") {
    static RaceStandView v;
    if (v.courses.empty()) {
      v.courses = {{"Sunny Meadow", "A gentle giant slalom over open meadows: the place to learn the gates.", "Easy", 1317, 78.1, 190, 2, 2},
                   {"Black Forest Giant Slalom", "Fast gates between the firs, with two blind crests.", "Medium", 2470, -1, 514, 0, 0},
                   {"Legacy World Downhill", "The World Cup downhill: almost 7 km and 1,400 m of vertical. Forest, cliffs, a tunnel, a gorge bridge and a frozen lake.", "Hard", 6706, -1, 1450, 1, 1},
                   {"Glacier Super-G", "Wide, fast and icy.", "Medium", 2876, -1, 645, 0, 0}, {"Ice Canyon", "A bobsleigh run for skis.", "Medium", 4570, -1, 971, 14, 0},
                   {"Floodlight Slalom", "Short, steep, under the lights.", "Easy", 1540, -1, 285, 0, 0}, {"Big Air Line", "Kickers, one after the other.", "Easy", 5010, -1, 1350, 0, 0},
                   {"Eagle Peak Downhill", "Off the summit ridge and down the open face.", "Hard", 4605, -1, 1137, 3, 3}, {"Devil's Ridge Extreme", "The ridge, the couloir, the cliff band.", "Expert", 4978, -1, 1597, 0, 0}};
      v.i = 2; v.diff = 2; v.openedAt = now - 3;
    }
    UiNav quiet;
    quiet.mouse = vec2(-1);
    frameRaceStand(ui, quiet, in, v, 0.016, now);
  }
  (void)age;
}

} // namespace sl
