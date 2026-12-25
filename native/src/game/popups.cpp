#include "game/popups.h"
#include "game/economy.h"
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

// (Dec 25 2026, the user: "remove the score message when you do a trick, just say 360 degree switch"): the trick's name
// alone; a trick that ended in a fall says nothing
void Popups::trick(const std::string& name, int, int, int landed, double now) {
  trickN_++;
  if (landed >= 2 || name.empty()) return;
  trick_ = Card();
  trick_.name = name; trick_.q = std::max(0, landed);
  trick_.at = now; trick_.life = 1.9;
}

void Popups::best(const std::string& kicker, const std::string& title, const std::string& value, const std::string& unit, double now) {
  Card c;
  c.kicker = kicker; c.name = uiw::upper(title); c.value = value; c.tag = unit; c.q = 3; c.best = true;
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

// the trick's name: large white lettering in the upper middle of the picture, settling into place as you land
void Popups::drawTrick(Ui& ui, float top, double now) const {
  const double age = now - trick_.at;
  if (trick_.name.empty() || age < 0 || age > trick_.life + 0.4) return;
  const float u = ui.cssU(), W = float(ui.width()), in = float(std::clamp(age / 0.22, 0.0, 1.0)), out = float(std::clamp((age - trick_.life) / 0.4, 0.0, 1.0));
  const float e = 1 - (1 - in) * (1 - in) * (1 - in), al = std::min(1.f, in * 1.6f) * (1 - out);
  const UiFont F = UiFont::CondItalic;
  float fs = 50 * u * (1.16f - 0.16f * e);
  const float w0 = ui.textWidth(trick_.name, fs, F, 0.01f);
  if (w0 > W * 0.8f) fs *= W * 0.8f / w0;
  const float w = ui.textWidth(trick_.name, fs, F, 0.01f), cy = top + 34 * u - out * 14 * u;
  ui.pushAlpha(al);
  uiw::inkLH(ui, W / 2, cy - fs * 0.6f, fs * 1.2f, fs, F, vec4(1), trick_.name, UiAlign::Center, 0.01f);
  // a thin line under it that runs out from the middle
  const float lw = w * 0.5f * std::min(1.f, float(age / 0.45)), ly = cy + fs * 0.56f;
  ui.rect(W / 2 - lw / 2, ly + 1.5f * u, lw, 2.5f * u, vec4(0.02f, 0.05f, 0.1f, 0.25f));
  ui.rect(W / 2 - lw / 2, ly, lw, 2.5f * u, vec4(1, 1, 1, 0.9f));
  ui.popAlpha();
}

// a personal best: a glass card at the right, what it is over its value
void Popups::drawCard(Ui& ui, const Card& c, float top, double now) const {
  const double age = now - c.at;
  if (age < 0 || age > c.life + 0.45) return;
  const float d = ui.dpr(), u = ui.cssU(), W = float(ui.width()), xs = std::max(11 * d, 11 * u);
  const float in = float(std::clamp(age / 0.35, 0.0, 1.0)), out = float(std::clamp((age - c.life) / 0.4, 0.0, 1.0)), e = 1 - (1 - in) * (1 - in) * (1 - in);
  Ui::Tabular tab(ui);
  const vec4 dim = uiw::tone::dim;
  const float valFs = 38 * u, unitFs = 16 * u, head = 15 * u;
  const float valW = ui.textWidth(c.value, valFs, UiFont::CondItalic), unitW = ui.textWidth(c.tag, unitFs, UiFont::BodySemi);
  const float w = std::max({ui.textWidth(c.kicker, xs, UiFont::BodyHeavy, 0.12f), ui.textWidth(c.name, head, UiFont::BodySemi), valW + 7 * u + unitW}) + 40 * u;
  const float h = 14 * u + xs * 1.3f + 4 * u + head * 1.3f + valFs * 1.1f + 12 * u, x = W - 28 * u - w + 40 * u * (1 - e) + 30 * u * out, y = top;
  ui.pushAlpha(std::min(1.f, in * 2) * (1 - out));
  uiw::glass(ui, x, y, w, h, 12 * u, d);
  float ty = y + 14 * u;
  ui.textLH(x + 20 * u, ty, xs * 1.3f, xs, UiFont::BodyHeavy, uiw::tone::amber, c.kicker, UiAlign::Left, 0.12f); ty += xs * 1.3f + 4 * u;
  ui.textLH(x + 20 * u, ty, head * 1.3f, head, UiFont::BodySemi, dim, c.name); ty += head * 1.3f;
  ui.textLH(x + 20 * u, ty, valFs * 1.1f, valFs, UiFont::CondItalic, white, c.value);
  ui.textLH(x + 20 * u + valW + 7 * u, ty + valFs * 0.42f, unitFs * 1.2f, unitFs, UiFont::BodySemi, dim, c.tag);
  ui.popAlpha();
}

void Popups::draw(Ui& ui, bool inRace, double now) {
  // (the trick under the guide and a flash, in a race under its clock, split and flash; the card between the police card
  // and the speed)
  const float u = ui.cssU(), H = float(ui.height());
  drawTrick(ui, inRace ? 212 * u : 150 * u, now);
  if (!inRace) drawCard(ui, best_, H * 0.5f, now);
}

} // namespace sl
