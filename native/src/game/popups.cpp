#include "game/popups.h"
#include "game/economy.h"
#include "game/uikit.h"
#include "game/ui_widgets.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace sl {
using namespace ui_color;

namespace {
constexpr double KMH = 3.6, SPEED_MIN = 50 / KMH, SPEED_STEP = 2 / KMH, SPEED_SETTLE = 4 / KMH, JUMP_MIN = 10, JUMP_STEP = 1, AIR_MIN = 1.2, AIR_STEP = 0.15;
const int MILESTONES_KM[] = {5, 10, 25, 50, 100, 250, 500, 1000};
}

void Popups::trick(const std::string&, int, int, int, double) { trickN_++; }

void Popups::best(const std::string& kicker, const std::string& title, const std::string& value, const std::string& unit, double now) {
  Card c;
  c.kicker = kicker; c.name = title; c.value = value; c.tag = unit; c.q = 3; c.best = true;
  c.at = now; c.life = 2.8; c.seed = 360 + (trickN_++ % 9);
  best_ = c;
}

bool Popups::updateBests(double dt, bool skiing, double speed, bool airIn, double airTime, const dvec3& pos, bool crash, Save& save, bool busy, double now) {
  auto& st = save.stats;
  if (speedBest_ < 0) {
    speedBest_ = st.topSpeed;
    milestoneKm_ = 0;
    for (int km : MILESTONES_KM) if (st.distance >= km * 1000.0) milestoneKm_ = km;
  }
  cooldown_ = std::max(0.0, cooldown_ - dt);
  auto push = [&](Q q) {
    queue_.erase(std::remove_if(queue_.begin(), queue_.end(), [&](const Q& x) { return x.title == q.title; }), queue_.end());
    queue_.push_back(std::move(q));
  };
  const double sp = skiing ? speed : 0;
  // top speed: wait for the peak, then announce it once
  if (busy) { speedBest_ = std::max(speedBest_, sp); peak_ = 0; }
  else if (sp > std::max(SPEED_MIN, speedBest_ + SPEED_STEP) || (peak_ > 0 && sp > peak_)) peak_ = std::max(peak_, sp);
  else if (peak_ > 0 && sp < peak_ - SPEED_SETTLE) {
    speedBest_ = peak_;
    if (skiing) push({"PERSONAL BEST", "TOP SPEED", std::to_string(int(std::lround(peak_ * KMH))), "KM/H", 0});
    peak_ = 0;
  }
  // jumps: the distance over the snow from takeoff to landing, and the time in the air
  const bool air = skiing && airIn;
  if (air && !wasAir_) takeoff_ = dvec2(pos.x, pos.z);
  if (!air && wasAir_ && skiing && !crash) {
    double dist = std::hypot(pos.x - takeoff_.x, pos.z - takeoff_.y), t = airTime;
    if (dist > std::max(4.0, t * 40)) dist = 0;   // moved by a teleport (respawn, lift), not by a jump
    bool jumpPB = dist >= JUMP_MIN && dist >= st.longestJump + JUMP_STEP, airPB = t >= AIR_MIN && t >= st.bestAir + AIR_STEP;
    st.longestJump = std::max(st.longestJump, dist);
    st.bestAir = std::max(st.bestAir, t);
    char b[32];
    std::snprintf(b, sizeof b, "%.1f", t);
    if (jumpPB && !busy) push({"PERSONAL BEST", "LONGEST JUMP", std::to_string(int(std::lround(dist))), "M", 1.2});
    else if (airPB && !busy) push({"PERSONAL BEST", "BIGGEST AIR", b, "SEC", 1.2});
    if (jumpPB || airPB) save.markDirty();
  }
  wasAir_ = air;
  // distance milestones
  for (int km : MILESTONES_KM) if (km > milestoneKm_) {
    if (st.distance >= km * 1000.0) { milestoneKm_ = km; if (!busy) push({"MILESTONE", "DISTANCE SKIED", std::to_string(km), "KM", 0}); }
    break;
  }
  // one card at a time, a short gap between them; never during a race
  for (Q& q : queue_) q.delay = std::max(0.0, q.delay - dt);
  bool shown = false;
  if (!busy && cooldown_ <= 0 && !queue_.empty() && queue_[0].delay <= 0) {
    Q q = queue_.front();
    queue_.erase(queue_.begin());
    best(q.kicker, q.title, q.value, q.unit, now);
    cooldown_ = 3.2;
    shown = true;
  }
  if (busy) queue_.clear();
  return shown;
}

namespace {
/// "TOP SPEED" as a sentence starts
std::string say(const std::string& t) { return t.empty() ? t : uiw::upper(t.substr(0, 1)) + uiw::lower(t.substr(1)); }
}

// a personal best, out of the picture's right edge: what it is on green, the figure on white under it
void Popups::drawCard(Ui& ui, const Card& c, float top, double now) const {
  using namespace uiw;
  const double age = now - c.at;
  if (age < 0 || age > c.life + 0.25) return;
  const float u = liveU(ui), W = float(ui.width()), k = ease(age / 0.25) * (1 - ease((age - c.life) / 0.25));
  Ui::Tabular tab(ui);
  const std::string head = say(c.kicker), name = say(c.name), unit = lower(c.tag);
  const float h1 = 30 * u, h2 = 60 * u, vf = 52 * u, uf = 23 * u, nf = 22 * u, edge = 24 * u, pad = 16 * u;
  const float vw = ui.textWidth(c.value, vf, UiFont::CondHeavy), uw = ui.textWidth(unit, uf, UiFont::CondBold), nw = ui.textWidth(name, nf, UiFont::CondBold);
  const float w2 = LEAN * h2 + pad + nw + 18 * u + vw + 6 * u + uw + edge, w1 = std::max(w2 - LEAN * h2, ui.textWidth(head, 21 * u, UiFont::CondBold) + 2 * pad + edge);
  ui.pushTranslate((w2 + 20 * u) * (1 - k), 0);
  slab(ui, W - w1, top, w1, h1, live::green, true, false);
  slab(ui, W - w2, top + h1, w2, h2, live::white, true, false);
  ui.textLH(W - w1 + LEAN * h1 + pad * 0.7f, top, h1, 21 * u, UiFont::CondBold, white, head);
  ui.textLH(W - w2 + LEAN * h2 + pad, top + h1, h2, nf, UiFont::CondBold, live::ink, name);
  const float ux = W - edge - uw;
  ui.textLH(ux - 6 * u, top + h1, h2, vf, UiFont::CondHeavy, live::ink, c.value, UiAlign::Right);
  ui.textLH(ux, top + h1 + 7 * u, h2, uf, UiFont::CondBold, live::onWhite, unit);
  ui.popTransform();
}

void Popups::bill(const std::string& what, int fee, int next, long long left, double now) { bill_ = {what, fee, next, left, now}; }

// (uikit.h: a printed sheet somebody has laid before you, a little askew; it comes up from below and goes the same way)
void Popups::drawBill(Ui& ui, double now) const {
  const double age = now - bill_.at, life = 11;
  if (age < 0 || age > life + 0.25) return;
  Ui::Tabular tab(ui);
  const float k = kit::unit(ui), W = float(ui.width()), H = float(ui.height()), in = kit::settle(age, 0.25) * (1 - kit::settle(age - life, 0.25));
  const float w = 372 * k, headH = 74 * k, pad = 24 * k, lh = 40 * k, footH = 66 * k;
  struct Line { std::string a, b; };
  std::vector<Line> ls;
  if (bill_.fee > 0) { ls = {{"Rescue and treatment", kit::dollars(bill_.fee)}, {"The next time", kit::dollars(bill_.next)}, {"You have left", kit::dollars(bill_.left)}}; }
  else ls = {{"Rescue and treatment", kit::dollars(0)}, {"It was not your fault", ""}};
  const float h = headH + 16 * k + lh * float(ls.size()) + 10 * k + 96 * k + footH, x = W - w - 44 * k, y = std::max(24 * k, (H - h) * 0.42f) + (1 - in) * (H * 0.9f);
  kit::Tilt tilt(ui, x + w / 2, y + h / 2, 1.6f);
  kit::sheet(ui, x, y, w, h, k, kit::white, 2);
  ui.rect(x, y, w, headH, kit::blue);
  const float c = 40 * k, cx = x + pad, cy = y + (headH - c) / 2;   // the white cross
  ui.rect(cx + c * 0.34f, cy, c * 0.32f, c, kit::white);
  ui.rect(cx, cy + c * 0.34f, c, c * 0.32f, kit::white);
  ui.textLH(cx + c + 14 * k, y, headH, 40 * k, UiFont::CondHeavy, kit::white, "Medical centre");
  float ty = y + headH + 16 * k;
  for (const Line& l : ls) {
    ui.textLH(x + pad, ty, lh, 24 * k, UiFont::Cond, kit::ink, l.a);
    ui.textLH(x + w - pad, ty, lh, 26 * k, UiFont::CondBold, kit::ink, l.b, UiAlign::Right);
    ty += lh;
  }
  ty += 10 * k;
  kit::perforation(ui, x, x + w, ty, k, kit::quiet);
  ui.textLH(x + pad, ty, 96 * k, 34 * k, UiFont::CondHeavy, kit::ink, "Total");
  ui.textLH(x + w - pad, ty, 96 * k, 72 * k, UiFont::CondHeavy, kit::ink, kit::dollars(bill_.fee), UiAlign::Right);
  ty += 96 * k;
  kit::barcode(ui, x + pad, ty + 6 * k, 190 * k, footH - 24 * k, kit::ink, 77);
  if (age > 0.9) {   // (stamped once it lies there)
    const float st = kit::settle(age - 0.9, 0.12);
    ui.pushAlpha(st);
    kit::stamp(ui, x + w - pad - 58 * k, ty + 14 * k, (46 + 20 * (1 - st)) * k, bill_.fee > 0 ? "Paid" : "Free", kit::green);
    ui.popAlpha();
  }
}

void Popups::draw(Ui& ui, bool inRace, double now) {
  if (!inRace) drawBill(ui, now);
  if (!inRace) drawCard(ui, best_, float(ui.height()) * 0.5f, now);   // (between the police and the speed)
}

} // namespace sl
