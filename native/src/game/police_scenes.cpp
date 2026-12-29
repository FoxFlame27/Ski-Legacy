// The police officer and you: the stop (he walks to your window, says what it is about, writes the ticket), the officer
// after you on foot, the arrest with the handcuffs, the guard at his desk in the station.
#include "game/police.h"
#include "game/police_tuning.h"
#include "game/policehud.h"
#include "core/log.h"
#include "core/prompts.h"
#include "game/drive.h"
#include "game/economy.h"
#include "game/menus.h"
#include "game/people.h"
#include "player/player.h"
#include "player/skier_rig.h"
#include "world/world.h"
#include <algorithm>

namespace sl {
using namespace police;

namespace {
double flat(const dvec3& a, const dvec3& b) { return std::hypot(a.x - b.x, a.z - b.z); }
dvec3 ahead(double yaw) { return dvec3(std::sin(yaw), 0, std::cos(yaw)); }
dvec3 left(double yaw) { return dvec3(std::cos(yaw), 0, -std::sin(yaw)); }
int tens(double v) { return int(std::round(v / 10) * 10); }
}

// ------------------------------------------------------------------- what you did
void Police::offence(const std::string& why, double kmh) {
  Offence o;
  const int k = int(std::lround(kmh));
  const std::string at = " at " + std::to_string(k) + " km/h";
  auto has = [&](const char* s) { return why.find(s) != std::string::npos; };
  if (has("speeding")) {
    const int over = std::max(1, noticeKmh_ - noticeLim_);
    o.text = std::to_string(noticeKmh_) + " km/h in a " + std::to_string(noticeLim_) + " zone";
    o.fine = std::clamp(tens(over * 12.0), 100, 1500); o.minor = over < 30;
  } else if (has("patrol car")) { o.text = "Rammed a patrol car" + at; o.fine = std::min(4000, tens(1500 + 15 * kmh)); }
  else if (has("pedestrian")) { o.text = "Knocked somebody over"; o.fine = std::min(3000, tens(800 + 20 * kmh)); }
  else if (has("bus")) { o.text = "Ran into a bus" + at; o.fine = std::min(2500, tens(500 + 12 * kmh)); }
  else if (has("parked")) { o.text = "Hit a parked car" + at; o.fine = std::min(1800, tens(300 + 8 * kmh)); o.minor = kmh < 35; }
  else if (has("car was rammed")) { o.text = "Ran into a car" + at; o.fine = std::min(2200, tens(400 + 10 * kmh)); o.minor = kmh < 35; }
  else { o.text = "Did not stop for the police"; o.fine = 1000; }
  // (the same thing again within the same drive: the worse of the two)
  auto sort = [](const std::string& t) { return t.find(" zone") != std::string::npos ? std::string("zone") : t.substr(0, 14); };
  for (Offence& q : offences_) if (sort(q.text) == sort(o.text)) { if (o.fine > q.fine) q = o; q.minor = false; return; }
  if (offences_.size() < 4) offences_.push_back(o);
}

int Police::fineTotal(int* extra) const {
  int sum = 0;
  for (const Offence& o : offences_) sum += o.fine;
  if (!sum) sum = 400;
  const nlohmann::json& r = c_.save->data("policeRecord");
  // (they know you: a tenth more for each time before, half as much again at most)
  const int more = tens(sum * std::min(0.5, 0.1 * (r.value("fines", 0) + r.value("arrests", 0))));
  if (extra) *extra = more;
  return sum + more;
}

void Police::say(Unit* who, const std::string& text, double s) {
  sayText_ = text; sayAt_ = c_.now; sayS_ = s;
  sayWho_ = who && who->man && who->man->away() ? "OFFICER" : "LOUDSPEAKER";
  if (who && who->man) who->man->speak(s * 0.86);
}

// ------------------------------------------------------------------- the stop
void Police::stop(double dt) {
  if (lead_ < 0 || size_t(lead_) >= units_.size() || units_[size_t(lead_)].leaving) { pulled_ = false; lead_ = -1; talk_ = Talk::None; return; }
  Unit& u = units_[size_t(lead_)];
  Officer& m = *u.man;
  const dvec3 p = you();
  const bool car = c_.driving && c_.drive;
  talkT_ += dt;
  // where he stands to talk to you: at your window, else an arm's length and a bit in front of you
  dvec3 at = p, face = p, eyes = p + dvec3(0, 1.62, 0);
  double near = 1.45;
  if (car) {
    const double Y = c_.drive->yaw(), hw = c_.drive->halfWidth();
    at = p + left(Y) * (hw + 0.55) + ahead(Y) * 0.05;
    face = p + ahead(Y) * 0.12; eyes = p + left(Y) * 0.36 + ahead(Y) * 0.05 + dvec3(0, 1.12, 0);
    near = 0.28;
  } else if (double hw = 0; besideYou(at, hw)) { near = 0.28; eyes.y = p.y + 1.35; }
  u.duty = Duty::Stop;
  if (talk_ == Talk::Coming) {
    if (m.inCar()) {
      // (it stands; or it cannot get any nearer)
      if (u.car.stopped() && (u.car.there() || talkT_ > (flat(u.car.pos, p) < 45 ? 5 : 12))) m.getOut(false);
      if (talkT_ > 45) { clear("could not get to you"); return; }
      return;
    }
    if (!m.onFoot()) { m.look(eyes); return; }
  }
  if (!m.onFoot()) return;
  const double d = flat(m.pos, at);
  m.go(at, d > 26 ? 2.9 : talk_ == Talk::Coming ? 1.5 : 1.3, near);
  m.face(face); m.look(eyes);
  const bool by = m.there();
  auto hands = [&](OfficerHands h) { m.hands(by ? h : OfficerHands::Free); };
  switch (talk_) {
    case Talk::None: next(Talk::Coming); break;
    case Talk::Coming:
      // (a palm for somebody on foot as he comes up: stay there)
      if (!car && d < 7.5 && d > 2.6) m.hands(OfficerHands::Stop); else m.hands(OfficerHands::Free);
      m.bend(0);
      if (by && m.v < 0.4) { next(Talk::Greet); say(&u, std::string(c_.hour < 11 ? "Good morning" : c_.hour < 17 ? "Good afternoon" : "Good evening") + ". Cantonal police.", 2.1); }
      else if (talkT_ > 80) clear("could not get to you");
      break;
    case Talk::Greet:
      hands(talkT_ < 1.15 ? OfficerHands::Salute : OfficerHands::Free);
      m.bend(car ? three::smoothT(talkT_, 0.9, 1.9) * 0.8 : 0);
      if (talkT_ > 2.2 && by) {
        next(Talk::Reason);
        const Offence* w = nullptr;
        for (const Offence& o : offences_) if (!w || o.fine > w->fine) w = &o;
        const std::string t = w ? w->text : "";
        std::string s = "I have to talk to you about how you drive.";
        if (t.find("zone") != std::string::npos) s = "That was " + t + ".";
        else if (t.find("Rammed") == 0) s = "You hit one of our cars. That is no small matter.";
        else if (t.find("Knocked") == 0) s = "You knocked somebody over back there.";
        else if (t.find("bus") != std::string::npos) s = "You ran into a bus full of people.";
        else if (t.find("parked") != std::string::npos) s = "You hit a parked car and drove on.";
        else if (t.find("Ran into a car") == 0) s = "You ran into another car back there.";
        say(&u, s, 2.9);
      }
      break;
    case Talk::Reason:
      hands(OfficerHands::Talk);
      m.bend(car ? 0.8 : 0);
      if (talkT_ > 3.0 && by) {
        if (warnOnly_) { next(Talk::Warn); say(&u, "I'll leave it at a warning this time. Take it slower, it's icy.", 3.4); }
        else { next(Talk::Write); say(&u, "I'm writing you a ticket.", 1.8); }
      }
      break;
    case Talk::Warn:
      hands(talkT_ < 2.6 ? OfficerHands::Talk : OfficerHands::Free);
      if (talkT_ > 3.5) {
        warnedAt_ = c_.now;
        c_.flash("Only a warning this time", 0);
        u.duty = Duty::Farewell; u.dutyT = 0; m.slip = false;
        clear("warned");
      }
      break;
    case Talk::Write:
    case Talk::Ask: {
      // (he straightens up to write, and looks over at you now and then)
      const double w = std::fmod(talkT_, 9.0);
      hands(talk_ == Talk::Write || w < 6.2 ? OfficerHands::Write : OfficerHands::Belt);
      m.bend(car ? 0.12 : 0);
      if (std::fmod(talkT_, 3.4) < 2.1 && talk_ == Talk::Ask && w < 6.2) m.noLook();
      if (talk_ == Talk::Write) { if (talkT_ > 1.3 && c_.menus && !c_.menus->isOpen()) { next(Talk::Ask); openFine(); } break; }
      if (fineShutT_ < 0 && !fineCard_ && c_.menus && !c_.menus->isOpen()) openFine();
      if (talkT_ > 40 && talkT_ - dt <= 40) say(&u, "Do you want to pay it here, or not?", 2.6);
      if (talkT_ > 100) { c_.flash("The ticket went to your address", 1); paid(fineTotal()); }   // (nobody there: he does not wait for ever)
      break;
    }
  }
}

void Police::paid(int fine) {
  nlohmann::json& r = c_.save->data("policeRecord");
  r["fines"] = r.value("fines", 0) + 1; r["fined"] = r.value("fined", 0) + fine;
  c_.save->markDirty();
  c_.charge(fine);
  if (c_.menus && c_.menus->customOpen("ticket")) c_.menus->close();
  fineOpen_ = fineCard_ = false;
  if (lead_ >= 0 && size_t(lead_) < units_.size()) {
    Unit& u = units_[size_t(lead_)];
    if (u.man->onFoot()) { u.duty = Duty::Farewell; u.dutyT = 0; u.man->slip = true; say(&u, "Thank you. Drive carefully.", 2.4); }
  }
  c_.flash("Fined " + fmtMoney(fine), 1);
  clear("fined");
}

// the slip through the window, a nod, and back to his car
void Police::farewell(Unit& u, double dt) {
  Officer& m = *u.man;
  if (!m.onFoot()) { u.duty = Duty::Back; return; }
  u.dutyT += dt;
  const dvec3 p = you();
  const bool car = c_.driving && c_.drive;
  dvec3 to = m.pos - p;
  to.y = 0;
  const double d = glm::length(to);
  if (d > 1e-3) to /= d;
  m.stay();
  m.face(p); m.look(p + dvec3(0, car ? 1.12 : 1.6, 0));
  m.bend(car && u.dutyT < 1.6 ? 0.6 : 0);
  if (m.slip && u.dutyT < 1.55 && d < 3) m.hands(OfficerHands::Give, car ? p + left(c_.drive->yaw()) * (c_.drive->halfWidth() + 0.02) + dvec3(0, 1.06, 0) : p + to * 0.62 + dvec3(0, 1.08, 0));
  else { m.slip = false; m.hands(u.dutyT < 2.5 ? OfficerHands::Salute : OfficerHands::Free); }
  if (u.dutyT > 2.9 || d > 7) { m.slip = false; u.duty = Duty::Back; }
}

// ------------------------------------------------------------------- the ticket
void Police::openFine() {
  if (!c_.menus) return;
  fineOpen_ = fineCard_ = true; fineShutT_ = -1; ticketFocus_ = 0; ticketFrames_ = 0; ticketAt_ = c_.now;
  c_.menus->openCustom([this](const UiNav& nav, double, double now) { ticketFrame(nav, now); }, "ticket");
  c_.menus->customFocusLabel = [this](const std::string& l) {
    if (l != "Pay the fine" && l != "Drive off") return false;
    ticketFocus_ = l == "Drive off";
    c_.menus->customFocus = l;
    return true;
  };
  c_.menus->customFocus = "Pay the fine";
}

// (drawn by hud(); here only the keys and the mouse)
void Police::ticketFrame(const UiNav& nav, double) {
  if (++ticketFrames_ < 2) return;
  auto over = [&](int i) { const vec4& b = ticketBtn_[i]; return b.z > 0 && nav.mouse.x >= b.x && nav.mouse.x <= b.x + b.z && nav.mouse.y >= b.y && nav.mouse.y <= b.y + b.w; };
  if (nav.up || nav.down) ticketFocus_ = 1 - ticketFocus_;
  if (nav.mouseMoved) for (int i = 0; i < 2; i++) if (over(i)) ticketFocus_ = i;
  c_.menus->customFocus = ticketFocus_ ? "Drive off" : "Pay the fine";
  const bool click = nav.click && (over(0) || over(1));
  if (click) ticketFocus_ = over(1);
  // (a key still held down from driving is no answer)
  if ((nav.confirm && c_.now - ticketAt_ > 0.35) || click) {
    c_.menus->close();
    fineCard_ = false;
    if (ticketFocus_) flee(true); else paid(fineTotal());
    return;
  }
  if (nav.cancel || nav.menu) { c_.menus->close(); fineCard_ = false; fineShutT_ = c_.now; }
}

// fleeing (driving / running off a stop, or on past the last warning): the stop is over, the ticket shut (before, it
// stayed up and the HUD said "Press E to pay the fine" while they were after you: paid or not, you were arrested)
void Police::flee(bool dropOfficers) {
  const bool wasStop = pulled_ || fineOpen_;
  pulled_ = false; fineOpen_ = false; fleeing_ = true; heat_ = std::max(heat_, 2.0);
  talk_ = Talk::None;
  for (Unit& u : units_) if (u.duty == Duty::Stop) {
    // (you run and he stands there: after you; you drive off: back to his car)
    if (!c_.driving && !c_.sledding && u.man->onFoot()) { u.duty = Duty::Run; u.runBest = 1e18; u.dutyT = -1.3; }   // (the pad away first: a head start)
    else u.duty = Duty::Back;
    if (dropOfficers) say(&u, "Hey! Stop!", 1.4);
  }
  lead_ = -1;
  if (fineCard_ && c_.menus && c_.menus->customOpen("ticket")) c_.menus->close();
  fineCard_ = false;
  c_.flash(wasStop ? std::string(c_.driving ? "You drove off" : "You ran off") + " \xC2\xB7 they are after you" : std::string("You did not stop \xC2\xB7 they are after you"), 1);
  slam("WANTED", "", 0);
  prevStars_ = stars();
}

// ------------------------------------------------------------------- after you on foot
double Police::footGap() const {
  double d = -1;
  for (const Unit& u : units_)
    if (u.duty == Duty::Run && u.man->onFoot()) { const double q = flat(u.man->pos, c_.player->pos); d = d < 0 ? q : std::min(d, q); }
  return d;
}

void Police::sendRunner(Unit& u) {
  u.duty = Duty::Run; u.runBest = 1e18; u.dutyT = 0;
  u.man->getOut(true);
  say(&u, "Police! Stay where you are!", 1.8);
}

void Police::runner(Unit& u, double dt) {
  Officer& m = *u.man;
  if (m.inCar()) { m.getOut(true); return; }
  const dvec3 p = you();
  m.look(p + dvec3(0, 1.3, 0));
  if (!m.onFoot()) return;
  if ((u.dutyT += dt) < 0) { m.stay(); m.face(p); m.hands(OfficerHands::Free); m.bend(0); return; }
  const double d = flat(m.pos, p);
  if (d < (c_.sledding && youV_ < 3 ? 2.0 : FOOT_CATCH_R) && !c_.driving && !aboard()) { m.v = std::min(m.v, 2.2); arrest("caught on foot"); return; }
  u.runBest = std::min(u.runBest, d);
  const bool lost = searching_ && unseenT_ > 5;
  if (d > u.runBest + FOOT_LOSE_M || flat(m.pos, u.car.pos) > FOOT_LEASH_M || c_.driving || aboard() || lost || !fleeing_ || rooms_.inside()) {
    u.duty = Duty::Back; footAgainT_ = FOOT_AGAIN_S;
    m.hands(OfficerHands::Free); m.noFace();
    return;
  }
  // (through you, not up to you: he only slows down when you do)
  const dvec3 w = d > 0.05 ? dvec3(p.x - m.pos.x, 0, p.z - m.pos.z) / d : dvec3(0);
  m.go(p + w * 5.0, std::min(FOOT_RUN_V, std::max(1.8, youV_ + 0.8 + d * 1.3)), 0.4);
  m.face(p);
  if (d < 2.3) m.hands(OfficerHands::Reach, p + dvec3(0, 1.25, 0)); else m.hands(OfficerHands::Free);
}

// ------------------------------------------------------------------- the arrest
void Police::arrest(const char* how) {
  if (arrestT_ >= 0) return;
  const int fine = arrestFine();
  arrestT_ = 0; cuffT_ = bannerT_ = -1;
  arrestHow_ = how;
  pulled_ = false; fineOpen_ = false; talk_ = Talk::None; lead_ = -1;
  if (fineCard_ && c_.menus && c_.menus->customOpen("ticket")) c_.menus->close();
  fineCard_ = false;
  nlohmann::json& r = c_.save->data("policeRecord");
  r["arrests"] = r.value("arrests", 0) + 1;
  r["fined"] = r.value("fined", 0) + fine;
  c_.charge(fine);
  c_.save->markDirty();
  c_.flash(std::string("Arrested \xC2\xB7 ") + how + " \xC2\xB7 " + fmtMoney(fine), 1);
  SL_INFO("police: arrested (%s), fine $%d", how, fine);
  // who does it: the one on foot next to you, else the nearest car's
  const dvec3 p = you();
  cuffer_ = -1;
  double bd = 70;
  for (size_t i = 0; i < units_.size(); i++) {
    Unit& u = units_[i];
    if (u.leaving || u.patrol) continue;
    const double d = u.man->away() ? flat(u.man->pos, p) - 15 : flat(u.car.pos, p);
    if (d < bd) { bd = d; cuffer_ = int(i); }
  }
  for (size_t i = 0; i < units_.size(); i++) if (units_[i].duty != Duty::None) units_[i].duty = Duty::Back;
  if (cuffer_ >= 0) units_[size_t(cuffer_)].duty = Duty::Cuffs;
  youYaw_ = c_.player->heading;
}

void Police::arrestStep(double dt) {
  arrestT_ += dt;
  if (c_.player->mode != PlayerMode::Sit) c_.player->vel = dvec3(0);
  const dvec3 p = you();
  dvec3 beside(0);
  double hw = 0;
  const bool car = besideYou(beside, hw);
  if (cuffer_ < 0 || size_t(cuffer_) >= units_.size()) { if (bannerT_ < 0) bannerT_ = 0; }
  else {
    Unit& u = units_[size_t(cuffer_)];
    Officer& m = *u.man;
    m.look(p + dvec3(0, car ? 1.1 : 1.45, 0));
    if (m.at() == Officer::At::ToDoor || m.at() == Officer::At::Open) m.getOut(true);   // (on his way back into the car: round he turns)
    if (m.inCar()) { if (u.car.stopped()) m.getOut(true); }
    else if (m.onFoot() && car) {
      // at your window: the engine off, and out
      const double Y = yourYaw();
      m.go(beside, flat(m.pos, beside) > 4 ? 3.8 : 1.6, 0.3);
      m.face(p);
      if (m.there() && cuffT_ < 0) { cuffT_ = 0; say(&u, "Engine off. You are under arrest.", 2.2); }
      if (cuffT_ >= 0) {
        cuffT_ += dt;
        if (cuffT_ < 1.0) m.hands(OfficerHands::Stop);
        else m.hands(OfficerHands::Reach, p + left(Y) * (c_.sledding ? 0.18 : hw + 0.03) + dvec3(0, c_.sledding ? 1.1 : 1.0, 0));
        m.bend(three::smoothT(cuffT_, 0.8, 1.6) * 0.5);
        if (cuffT_ > 1.7 && bannerT_ < 0) bannerT_ = 0;
      } else m.hands(OfficerHands::Free);
    } else if (m.onFoot()) {
      // round behind you: he turns your back to him on the way, takes your wrists, the handcuffs, a hand on your arm
      const double back = std::atan2(p.x - m.pos.x, p.z - m.pos.z);
      if (cuffT_ < 0) youYaw_ = dampAngle(youYaw_, back, dt * 3.5);
      const dvec3 b = ahead(youYaw_), at = p - b * 0.62;
      if (cuffT_ < 0) {
        const double d = flat(m.pos, at);
        m.go(at, d > 5 ? 4.0 : d > 1.2 ? 2.0 : 1.0, 0.13);
        m.face(p);
        if (flat(m.pos, p) < 1.4) m.hands(OfficerHands::Reach, p + left(youYaw_) * 0.20 + dvec3(0, 1.32, 0)); else m.hands(OfficerHands::Free);
        if ((m.there() && std::fabs(wrapPi(back - youYaw_)) < 0.3) || (arrestT_ > 7 && flat(m.pos, p) < 1.2)) { cuffT_ = 0; say(&u, "You are under arrest.", 2.0); }
      } else {
        cuffT_ += dt;
        m.stay(); m.face(p);
        const dvec3 wrists = p - b * 0.17 + dvec3(0, 0.90, 0);
        if (cuffT_ < 0.75) m.hands(OfficerHands::Reach, wrists);
        else if (cuffT_ < 2.9) { m.hands(OfficerHands::Cuff, wrists); m.cuffs = true; m.look(wrists); }
        else { m.hands(OfficerHands::Hold, p - left(youYaw_) * 0.24 - b * 0.02 + dvec3(0, 1.18, 0)); m.look(p + dvec3(0, 1.5, 0)); }
        if (cuffT_ > 2.3 && bannerT_ < 0) bannerT_ = 0;
      }
    }
  }
  if (!car) poseYou(dt, cuffT_ >= 0);
  if (arrestT_ > 9 && bannerT_ < 0) bannerT_ = 0;   // (whatever keeps him: it is over)
  if (bannerT_ >= 0) bannerT_ += dt;
  stepUnits(dt);
  if (bannerT_ < 3.0) return;
  poseYouEnd();
  const double s = JAIL_S + 8.0 * std::max(0, stars() - 2);
  arrestT_ = cuffT_ = bannerT_ = -1;
  cuffer_ = -1;
  const std::string how = arrestHow_;
  clear("arrested");
  units_.clear();
  jail(s, how);
}

// you, your back turned, your hands behind it (the rig's riding pose: standing, the grips behind the back)
void Police::poseYou(double dt, bool cuffed) {
  Player& pl = *c_.player;
  if (!c_.skier || !c_.skier->loaded() || c_.riding || pl.air || pl.mode == PlayerMode::Fall || pl.mode == PlayerMode::Sit) { poseYouEnd(); return; }
  if (pl.skisOn) pl.setSkisOn(false);
  pl.heading = youYaw_;
  if (!cuffed || c_.skier->rig.firstPerson() || pl.firstPerson()) { poseYouEnd(); return; }
  armK_ = std::min(1.0, armK_ + dt / 0.75);
  const RigModel& M = c_.skier->rig.model();
  const double hips = M.ankleH + M.legLen * 0.985 + M.upLegDrop, seat = hips - 0.1, k = armK_ * armK_ * (3 - 2 * armK_);
  PlayerSkier::Cine& C = c_.skier->cine;
  C.on = C.visible = true; C.skis = false; C.snap = false;
  C.pos = three::V3(pl.pos);
  C.st = RigState();
  C.st.mode = RigMode::Sit; C.st.heading = youYaw_;
  C.st.hasSeat = C.st.hasSled = true;
  C.st.seat = three::V3(pl.pos) + three::V3(0, seat, 0);
  RigState::Sled& S = C.st.sled;
  // (steered right round: the grips' line lies behind the back, the fingers point down and back)
  S.steer = 1; S.turn = PI; S.pivot = 0;
  const double x = 0.26 + (0.055 - 0.26) * k, y = 0.80 + (0.90 - 0.80) * k, z = 0.02 + (-0.17 - 0.02) * k;   // (from beside the thighs to the small of the back)
  S.grip = three::V3(-x, y - 0.04 - seat, -(z + 0.07));
  S.foot = three::V3(0.105, M.ankleH - seat, 0.0);
  cineOn_ = true;
}

void Police::poseYouEnd() {
  if (!cineOn_) return;
  cineOn_ = false; armK_ = 0;
  if (c_.skier) c_.skier->cine = PlayerSkier::Cine();
}

// ------------------------------------------------------------------- the guard in the station
// on his feet at the desk: writes in his book, a hand on the belt, looks up at whoever comes near
void Police::guard(double dt) {
  dvec3 p;
  double yaw = 0;
  if (!rooms_.prisonExported() || !c_.people || c_.people->officer < 0 || !c_.people->kindOf(c_.people->officer).rig || !rooms_.prisonGuard(p, yaw)) { guard_.reset(); return; }
  if (!guard_) {
    guard_ = std::make_unique<OfficerPose>();
    const double y = p.y;
    guard_->init(c_.people->kindOf(c_.people->officer).rig, [y](double, double, double) { return y; });
    guard_->snap();
    guardT_ = 0;
  }
  if (dt <= 0) return;
  guardT_ += dt;
  const dvec3 me = c_.player->pos;
  const double d = flat(p, me), t = std::fmod(guardT_, 21.0);
  OfficerDo D;
  D.pos = p; D.heading = yaw;
  if (d < 7 && (d < 4.5 || t > 8)) { D.hasLook = true; D.look = me + dvec3(0, 1.55, 0); }
  D.hands = d < 3.2 ? OfficerHands::Belt : t < 8 ? OfficerHands::Write : t < 14 ? OfficerHands::Belt : t < 17 ? OfficerHands::Radio : OfficerHands::Free;
  D.speak = D.hands == OfficerHands::Radio && std::fmod(t, 1.7) < 1.1 ? 1 : 0;
  guard_->update(std::min(dt, 0.1), D);
}

} // namespace sl
