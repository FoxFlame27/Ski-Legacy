#include "world/snowtrails.h"
#include <cstdlib>
#include <cstring>
#include "player/player.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {

void SnowTrails::player(const Player& p) {
  havePlayer_ = true;
  pin_.pos = p.pos; pin_.vel = p.vel; pin_.heading = p.heading;
  pin_.mode = int(p.mode); pin_.air = p.air || p.footJumpY > 0.05; pin_.skis = p.skisOn;
  pin_.edge = p.edge; pin_.plow = p.plow; pin_.sideslip = p.sideslip; pin_.lean = p.lean; pin_.speed = p.speed();
}

// a groove segment from the line's last mark to p (the segments overlap a little: one continuous line)
void SnowTrails::groove(Track& t, const dvec2& p, float hw, float strength, float widen, uint8_t kind, float segLen) {
  if (!t.on || t.last.x > 1e17) { t.last = p; t.on = true; return; }
  dvec2 d = p - t.last;
  double len = glm::length(d);
  if (len < segLen) return;
  if (len > 6) { t.last = p; return; }   // (a teleport / a jump in position)
  TrailStamp s;
  s.pos = (p + t.last) * 0.5;
  s.dir = vec2(float(d.x / len), float(d.y / len));
  s.halfAlong = float(std::max(len * 0.5 + hw * 0.6, len * 0.5 / 0.84));   // (a mark fades over its last 15%: the long ones of a fast run have to overlap by that much, or the line falls apart into beads)
  s.kind = kind;
  s.strength = std::clamp(strength, 0.f, 1.f);
  s.along = float(t.along + len * 0.5);
  s.seed = rnd() * 100;
  if (kind == 0) { s.extra = hw * widen; s.halfAcross = hw * widen * 2.1f; }
  else { s.extra = hw; s.halfAcross = hw * 1.5f; }
  pending_.push_back(s);
  t.along += len;
  t.last = p;
}

// What a ski leaves (Dec 31 2026, the user: "when you turn or brake the ski tracks that you leave behind still show vertical
// instead of adapting to your new position"): everything the whole ski went over since the last mark, the way it really
// lay: a clean groove as long as it runs along itself, a broad scraped band with its scratches along the ski when it slides.
static double smoothT(double x, double a, double b) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
constexpr double SKI_HALF = 0.80, SKI_W = 0.048, SKI_PAD = 0.12;
void SnowTrails::skiSweep(Track& t, const dvec2& p, const dvec2& f, float strength) {
  if (!t.on || t.last.x > 1e17) { t.last = p; t.dir = f; t.on = true; t.seed = rnd() * 100; return; }
  const dvec2 d = p - t.last;
  const double len = glm::length(d), turn = std::atan2(t.dir.x * f.y - t.dir.y * f.x, glm::dot(t.dir, f));
  if (len > 6) { t.last = p; t.dir = f; return; }   // (a teleport / a jump in position)
  if (len < 0.16 && std::fabs(turn) < 0.05) return;
  const int n = std::clamp(int(std::ceil(std::fabs(turn) / 0.08)), 1, 8);
  for (int k = 0; k < n; k++) {
    const double a = turn * (k + 0.5) / n, c = std::cos(a), s = std::sin(a);
    dvec2 u(t.dir.x * c - t.dir.y * s, t.dir.x * s + t.dir.y * c);
    const dvec2 seg = d / double(n);
    const double L = glm::length(seg);
    const dvec2 go = L > 0.004 ? seg / L : u;
    if (glm::dot(u, go) < 0) u = -u;
    // (a carving ski bends along its own arc, and a hand's width of wobble is no skid: its groove stays clean and narrow; a
    // stiff 1.6 m bar stuck its tip and tail out of the bend, a scallop at every mark. Across: (-go.y, go.x), the quad's way)
    double an = std::atan2(go.x * u.y - go.y * u.x, glm::dot(u, go));
    if (an - t.ang > PI / 2) t.ang += PI; else if (t.ang - an > PI / 2) t.ang -= PI;   // (lying right across: either end may lead)
    t.ang += (an - t.ang) * (1 - std::exp(-L / 0.40));
    an = t.ang * smoothT(std::fabs(t.ang), 0.05, 0.20);
    const double ca = std::cos(an), sa = std::sin(an), HL = 0.16 + (SKI_HALF - 0.16) * smoothT(std::fabs(sa), 0.06, 0.32);
    TrailStamp q;
    q.pos = t.last + d * ((k + 0.5) / n);
    q.dir = vec2(go);
    q.halfAlong = float(L * 0.5 + HL * ca + SKI_PAD);
    q.halfAcross = float(HL * std::fabs(sa) + SKI_W * ca + SKI_PAD);
    q.kind = 9; q.strength = std::clamp(strength, 0.f, 1.f);
    q.along = float(std::fmod(t.sweep + L * sa * 0.5, 400.0));
    q.extra = float(std::atan2(sa, ca)); q.seed = t.seed;
    pending_.push_back(q);
    t.sweep = std::fmod(t.sweep + L * sa, 400.0);
  }
  t.last = p; t.dir = f;
}

float SnowTrails::softness(const World& w, double x, double z) {
  const CorridorHit h = w.corridorAt(x, z);
  float s = 1;
  if (h.any && h.kind == CorridorKind::Piste) s = 0.12f + 0.88f * float(smoothstep(h.w - 1.0, h.w + 3.5, h.d));
  if (w.roadGap) { const double g = w.roadGap(x, z); if (g < 3.4) return -1; s = std::min(s, 0.30f + 0.70f * float(smoothstep(3.4, 8.0, g))); }
  const double pad = w.padInfluence(x, z);   // (the village and the stations: trodden)
  return std::min(s, float(1.0 - 0.72 * std::clamp(pad, 0.0, 1.0)));
}

void SnowTrails::footprint(const dvec2& p, double yaw, float soft, bool left, bool skiBoot, float scale) {
  if (soft < 0) return;
  TrailStamp s;
  s.pos = p;
  // (the toes point out a little)
  const double a = yaw + (left ? 1 : -1) * (0.10 + 0.08 * (rnd() - 0.5));
  s.dir = vec2(float(std::sin(a)), float(std::cos(a)));
  s.halfAlong = 0.36f * scale; s.halfAcross = 0.17f * scale;
  s.kind = skiBoot ? 7 : 6;
  s.strength = 0.10f + 0.66f * soft * (0.85f + 0.3f * rnd());
  s.extra = soft;
  s.seed = (left ? -1.f : 1.f) * (1 + rnd() * 90);
  pending_.push_back(s);
}

// a step's own snow: a few clods off the toe, low and forward, and fine crystals that catch the light. Never a cloud
void SnowTrails::kickUp(const dvec3& at, const dvec2& f, const dvec3& v, float soft, float k) {
  if (soft < 0) return;
  const dvec3 F(f.x, 0, f.y), R(f.y, 0, -f.x);
  const int nc = int((2.0f + 9.0f * soft) * k + rnd()), ng = int((3.0f + 12.0f * soft) * k + rnd());
  for (int i = 0; i < nc && sparks_.size() < 5000; i++) {
    const float a = rnd(), b = rnd();
    Spark s{at + F * (0.05 + 0.10 * a) + R * (0.09 * (b - 0.5)) + dvec3(0, 0.015, 0),
            v * (0.30 + 0.35 * a) + F * (0.25 + 0.9 * double(a * k)) + R * ((b - 0.5) * 0.9) + dvec3(0, 0.35 + (0.55 + 0.6 * soft) * rnd(), 0), 0.9f + 1.4f * rnd(), 0, 0.004f + 0.010f * rnd() * rnd() * (0.5f + soft), rnd() * 6.28f, 0.95f};
    s.kind = 1; s.seed = rnd(); s.grow = 0;
    sparks_.push_back(s);
  }
  for (int i = 0; i < ng && sparks_.size() < 5000; i++) {
    const float a = rnd();
    Spark s{at + F * (0.14 * a) + R * (0.12 * (rnd() - 0.5)) + dvec3(0, 0.02, 0), v * 0.25 + F * (0.2 + 0.7 * a) + R * ((rnd() - 0.5) * 0.7) + dvec3(0, 0.25 + 0.7 * rnd(), 0), 0.5f + 0.7f * rnd(), 0, 0.006f + 0.006f * rnd(), rnd() * 6.28f, 0.8f};
    s.kind = 4; s.seed = rnd(); s.grow = 0;
    sparks_.push_back(s);
  }
}

// (Dec 31 2026, the user, a picture of a night run: "those snow particles are way too much, make them more realistic and a
// lot less": white cotton clouds stood behind the skis.) Thrown snow is grains: hundreds of small ones that fly and fall,
// and between them a breath of dust you can look through.
void SnowTrails::emitSpray(const dvec3& at, const dvec3& vel, int n, float size, float speed, float up, float low) {
  const int np = int(float(n) * spray_ * 0.34f + rnd());
  for (int i = 0; i < np && sparks_.size() < 5000; i++) {
    dvec3 v = vel * double(0.55f + 0.55f * rnd()) + dvec3((rnd() - 0.5f) * speed, up * (0.3f + 0.7f * rnd()), (rnd() - 0.5f) * speed);
    Spark s{at + dvec3((rnd() - 0.5f) * 0.3f, rnd() * 0.10f, (rnd() - 0.5f) * 0.3f), v, (0.45f + 0.55f * rnd()) * (1 - 0.35f * low), 0, size * (0.55f + 0.5f * rnd()), rnd() * 6.28f, (0.09f + 0.12f * rnd()) * (1 - 0.35f * low)};
    s.seed = rnd(); s.grow = 2.6f + 1.4f * rnd();
    sparks_.push_back(s);
  }
  const int nc = int(float(n) * spray_ * 1.5f + rnd());
  for (int i = 0; i < nc && sparks_.size() < 5000; i++) {
    dvec3 v = vel * double(0.7f + 0.6f * rnd()) + dvec3((rnd() - 0.5f) * speed * 1.4f, up * (0.4f + 1.1f * rnd()), (rnd() - 0.5f) * speed * 1.4f);
    Spark s{at + dvec3((rnd() - 0.5f) * 0.3f, rnd() * 0.08f, (rnd() - 0.5f) * 0.3f), v, 0.35f + rnd() * 0.5f, 0, grain(), rnd() * 6.28f, 0.6f + 0.35f * rnd()};
    s.kind = 1; s.seed = rnd(); s.grow = 0;
    sparks_.push_back(s);
  }
}

// (the user, Dec 29 2026: "make all the leaves on all the trees break super realistic": what came down with the boughs
// stood in the air as cotton balls.) Dust that a bough lets go is spread out from the start, thin, and thins out more as
// it sinks and drifts; in it the grains, which fall.
void SnowTrails::sift(const dvec3& at, const dvec3& vel, int n, float wide) {
  auto off = [&](float w) { const float a = rnd() + rnd() - 1, b = rnd() + rnd() - 1, c = rnd() + rnd() - 1; return dvec3(a, b * 0.8f, c) * double(w); };
  const int np = int(float(n) * spray_ * 1.7f + rnd());
  for (int i = 0; i < np && sparks_.size() < 5000; i++) {
    Spark s{at + off(wide), vel * double(0.35f + 0.8f * rnd()) + off(0.8f), 0.7f + 1.1f * rnd(), 0, 0.12f + 0.18f * rnd(), rnd() * 6.28f, 0.05f + 0.09f * rnd()};
    s.seed = rnd(); s.grow = 3.2f + 2.4f * rnd();
    sparks_.push_back(s);
  }
  const int nc = int(float(n) * spray_ * 4.2f + rnd());
  for (int i = 0; i < nc && sparks_.size() < 5000; i++) {
    Spark s{at + off(wide * 0.9f), vel * double(0.7f + 0.7f * rnd()) + off(1.3f), 0.45f + 0.7f * rnd(), 0, 0.005f + 0.011f * rnd() * rnd() + (rnd() < 0.06f ? 0.014f : 0.f), rnd() * 6.28f, 0.7f + 0.3f * rnd()};
    s.kind = 1; s.seed = rnd(); s.grow = 0;
    sparks_.push_back(s);
  }
}

// off a carving edge: a low, thin sheet of grains to the outside, most of them under the knee, a little dust in it.
// So much for every metre skied, however many pictures a second there are
void SnowTrails::curtain(const dvec3& from, const dvec3& to, const dvec3& vel, const dvec2& f, const dvec3& out, float k, bool far) {
  const float way = float(std::min(0.8, glm::length(to - from))), dens = spray_ * (far ? 0.4f : 1.f) * way;
  const dvec3 fw(f.x, 0, f.y);
  auto spot = [&]() { return glm::mix(from, to, double(rnd())) + fw * (0.30 - 1.05 * double(rnd())) + out * (0.08 + 0.10 * double(rnd())) + dvec3(0, 0.02, 0); };
  const float soft = world_ ? std::clamp(softness(*world_, to.x, to.z), 0.f, 1.f) : 0.3f;   // (a groomed run gives grains, loose snow dust as well)
  const int np = int((0.5f + (5.5f + 6.f * soft) * k) * dens + rnd());
  for (int i = 0; i < np && sparks_.size() < 5000; i++) {
    const float q = rnd(), hi = rnd();
    const dvec3 v = out * double((1.4f + 2.8f * k) * (0.4f + 0.7f * q)) + vel * double(0.20f + 0.25f * rnd()) + dvec3((rnd() - 0.5f) * 0.6f, (0.35f + 1.2f * k) * (0.2f + hi), (rnd() - 0.5f) * 0.6f);
    Spark s{spot(), v, 0.35f + 0.45f * rnd(), 0, (0.05f + 0.07f * rnd()) * (0.8f + 0.6f * k), rnd() * 6.28f, (0.09f + 0.14f * rnd()) * (0.8f + 0.6f * soft)};
    s.seed = rnd(); s.grow = 3.0f + 1.6f * rnd();
    sparks_.push_back(s);
  }
  if (far) return;
  const int nc = int((3.f + 30.f * k) * dens + rnd());
  for (int i = 0; i < nc && sparks_.size() < 5000; i++) {   // the grains: fast and flat at the edge, a few of them higher
    const float q = rnd(), hi = rnd() * rnd();
    const dvec3 v = out * double((2.0f + 4.4f * k) * (0.35f + 0.8f * q)) + vel * double(0.30f + 0.35f * rnd()) + dvec3((rnd() - 0.5f) * 1.1f, 0.4f + (0.5f + 3.0f * k) * hi, (rnd() - 0.5f) * 1.1f);
    Spark s{spot(), v, 0.30f + 0.45f * rnd(), 0, grain(), rnd() * 6.28f, 0.6f + 0.35f * rnd()};
    s.kind = 1; s.seed = rnd(); s.grow = 0;
    sparks_.push_back(s);
  }
  const int ng = int(2.6f * k * dens + rnd());
  for (int i = 0; i < ng && sparks_.size() < 5000; i++) {   // ice crystals catching the sun
    const dvec3 v = out * double((1.6f + 2.4f * k) * rnd()) + vel * double(0.25f * rnd()) + dvec3((rnd() - 0.5f) * 1.2f, (0.5f + 1.6f * k) * rnd(), (rnd() - 0.5f) * 1.2f);
    Spark s{spot() + dvec3(0, 0.06, 0), v, 0.5f + 0.7f * rnd(), 0, 0.008f + 0.008f * rnd(), rnd() * 6.28f, 0.8f};
    s.kind = 4; s.seed = rnd(); s.grow = 0;
    sparks_.push_back(s);
  }
}

// a skier's marks for one frame: the two grooves, the spray off the edges / a skid's fan
void SnowTrails::skiMarks(Mover& m, const SkiIn& P) {
  dvec2 f(std::sin(P.heading), std::cos(P.heading)), rt(f.y, -f.x), c(P.pos.x, P.pos.z);
  dvec3 v = P.vel;
  double sp = P.speed;
  // the skis point along the heading; skidding (sideslip) turns them across the travel: a wide scrape
  double slide = std::clamp(std::fabs(P.sideslip) * 1.6 + P.plow * 0.8, 0.0, 1.0);
  float edge = float(std::clamp(std::fabs(P.edge), 0.0, 1.0));
  float depth = std::clamp(0.5f + edge * 0.5f, 0.15f, 1.f) * float(std::min(1.0, 0.4 + sp * 0.15));
  double stance = 0.1 + P.plow * 0.12;
  // (a snowplough: the skis splay into a V, their tails apart)
  for (int i = 0; i < 2; i++) {
    const double sd = i ? -1 : 1;
    if (P.drawn) {   // (yours: exactly where the skis are drawn)
      const dvec3 &q = P.drawn->at[i], &g = P.drawn->dir[i];
      const double gl = std::hypot(g.x, g.z);
      if (gl < 0.3 || (world_ && q.y - world_->height(q.x, q.z) > 0.14)) { m.t[i].on = false; continue; }   // (lifted off the snow)
      skiSweep(m.t[i], dvec2(q.x, q.z), dvec2(g.x, g.z) / gl, depth);
    } else {
      const double a = sd * P.plow * 0.3 + (P.lean >= 0 ? 1 : -1) * std::clamp((std::fabs(P.sideslip) - 0.12) * 0.9, 0.0, 0.6);   // (skidding, the skis point into the turn)
      skiSweep(m.t[i], c + rt * (stance * sd), f * std::cos(a) - rt * std::sin(a), depth);
    }
  }
  m.t[2].on = m.t[3].on = false;
  // spray: off the downhill edges in a hard carve, a fan in a hockey stop / skid
  float carveK = edge * float(std::clamp((sp - 4.5) / 11, 0.0, 1.0));   // (from some 20 km/h: at 30 a real edge already throws powder)
  float skidK = float(slide * std::clamp((sp - 3) / 10, 0.0, 1.0));
  // (dev / screenshots: SKI_LEGACY_DEBUG=spraytest throws the full plumes all the time)
  static const bool sprayTest = [] { const char* e = std::getenv("SKI_LEGACY_DEBUG"); return e && std::strstr(e, "spraytest"); }();
  if (sprayTest) { carveK = 1; skidK = 0.8f; }
  double side = P.lean >= 0 ? 1 : -1;
  dvec3 out = dvec3(rt.x, 0, rt.y) * side;
  // (off the tails, thrown out to the side and left behind: low and behind the skis)
  if (carveK > 0.05) curtain(m.prev, P.pos, v, f, out, carveK, false);
  else if (sp > 9 && rnd() < float(std::clamp((sp - 9) / 18, 0.0, 0.6))) emitSpray(P.pos - dvec3(f.x, 0, f.y) * 0.95, v * 0.10, 1, 0.09f, 0.7f, 0.35f, 0.9f);   // (the wake of a straight run)
  if (skidK > 0.05) {
    dvec3 dir = glm::length(v) > 0.1 ? glm::normalize(v) : dvec3(f.x, 0, f.y);
    const double fastK = std::clamp((sp - 12) / 12, 0.0, 1.0);   // (a hockey stop's fan at walking pace; a skid at speed is left behind)
    // (so much a second, however many pictures there are in it: at 120 a second a stop threw twice the snow it did at 60)
    const double span = std::min(6.0, glm::length(P.pos - m.prev) / sp * 60);
    emitSpray(P.pos + dir * (0.5 - 0.9 * fastK), dir * (sp * (0.55 - 0.4 * fastK)) + out * 1.5, int(skidK * (11 - 6 * fastK) * span + rnd()), 0.16f - 0.04f * float(fastK), 2.2f - 1.0f * float(fastK),
              1.6f + skidK * 1.2f - 1.6f * float(fastK), float(0.35 + 0.65 * fastK));
    if (rnd() < skidK * 0.4f) {   // the thrown snow piles up downhill
      TrailStamp s;
      s.pos = dvec2(P.pos.x + dir.x * (1.2 + rnd()), P.pos.z + dir.z * (1.2 + rnd()));
      s.halfAlong = s.halfAcross = 0.25f + 0.35f * rnd();
      s.kind = 4; s.strength = 0.6f * skidK; s.seed = rnd() * 100;
      pending_.push_back(s);
    }
  }
}

void SnowTrails::skier(int id, const dvec3& pos, const dvec3& vel, double heading, double edge, double sideslip, double lean, double speed, bool grounded) {
  Mover& m = movers_[id | (2 << 24)];
  m.seen = time_;
  if (m.init && glm::length(pos - m.pos) > 6) { for (auto& t : m.t) t.on = false; }   // (a respawn)
  m.prev = m.init ? m.pos : pos;
  m.pos = pos; m.init = true;
  // (skierFX: active = grounded && speed > 0.6)
  if (!grounded || speed <= 0.6) { m.t[0].on = m.t[1].on = false; return; }
  skiMarks(m, {pos, vel, heading, edge, 0, sideslip, lean, speed});
}

void SnowTrails::vehicle(int id, const dvec3& pos, double yaw, int kind) {
  Mover& m = movers_[id | (1 << 24)];
  m.seen = time_;
  m.prev = m.init ? m.pos : pos;
  m.pos = pos; m.yaw = yaw; m.init = true;
  dvec2 f(std::sin(yaw), std::cos(yaw)), r(f.y, -f.x);
  dvec2 c(pos.x, pos.z);
  if (kind == 1) {
    // snowmobile: the track under the seat, the two front skis
    groove(m.t[0], c - f * 0.9, 0.24f, 0.9f, 1.f, 2, 0.3f);
    groove(m.t[1], c + f * 0.95 + r * 0.48, 0.05f, 0.7f, 1.f, 0, 0.25f);
    groove(m.t[2], c + f * 0.95 - r * 0.48, 0.05f, 0.7f, 1.f, 0, 0.25f);
    double sp = glm::length(m.pos - m.prev) * 60;
    if (sp > 3) emitSpray(pos - dvec3(f.x, 0, f.y) * 1.6 + dvec3(0, 0.2, 0), dvec3(-f.x, 0.4, -f.y) * (sp * 0.25), int(sp * 0.25), 0.18f, 1.5f, 1.6f);
  } else {
    groove(m.t[0], c + r * 0.78 - f * 0.2, 0.105f, 0.6f, 1.f, 3, 0.3f);
    groove(m.t[1], c - r * 0.78 - f * 0.2, 0.105f, 0.6f, 1.f, 3, 0.3f);
  }
}

void SnowTrails::npc(int id, const dvec3& pos, bool skis) {
  Mover& m = movers_[id];
  m.seen = time_;
  m.npcSkis = skis;
  if (!m.init) { m.pos = m.prev = pos; m.init = true; m.fresh = false; return; }
  m.pos = pos;
  m.fresh = true;
}

void SnowTrails::stepNpc(Mover& m, double dt) {
  dvec3 pos = m.pos;
  dvec2 d(pos.x - m.prev.x, pos.z - m.prev.z);
  m.prev = pos;
  double len = glm::length(d);
  if (len > 5) { for (auto& t : m.t) t.on = false; return; }
  double sp = dt > 1e-4 ? len / dt : 0;
  const double was = m.yaw;
  if (len > 1e-4) m.yaw = std::atan2(d.x, d.y);
  dvec2 f(std::sin(m.yaw), std::cos(m.yaw)), r(f.y, -f.x), c(pos.x, pos.z);
  if (m.npcSkis || sp > 3.2) {
    groove(m.t[0], c + r * 0.1, 0.045f, 0.75f, 1.f, 0);
    groove(m.t[1], c - r * 0.1, 0.045f, 0.75f, 1.f, 0);
    // (the bots' own spray, off the outer edge of their turns)
    if (len > 1e-4 && dt > 1e-4) {
      double w = std::remainder(m.yaw - was, 2 * PI) / dt;
      m.turn += (std::clamp(w, -3.0, 3.0) - m.turn) * std::min(1.0, dt * 6);
      const double far2 = glm::length(pos - focus_), k = std::clamp(std::fabs(m.turn) * sp / 9 - 0.12, 0.0, 0.9);
      if (far2 < 90 && k > 0.03 && sp > 4 && (far2 < 40 || rnd() < 0.5f)) curtain(pos - dvec3(d.x, 0, d.y), pos, dvec3(d.x, 0, d.y) / dt, f, dvec3(r.x, 0, r.y) * (m.turn > 0 ? -1.0 : 1.0), float(k), far2 > 30);
    }
  } else if (len > 0.002) {
    m.stepAcc += len;
    if (m.stepAcc > 0.68) {
      m.stepAcc = 0;
      m.foot ^= 1;
      if (world_ && glm::length(pos - focus_) < 45) footprint(c + r * (m.foot ? 0.10 : -0.10), m.yaw, softness(*world_, c.x, c.y), !m.foot, false);
    }
  }
}

void SnowTrails::update(double dt, Renderer& r, const dvec3& focus, const World* world) {
  time_ += dt;
  focus_ = focus; world_ = world;
  r.trailFocus(focus);
  if (havePlayer_) {
    havePlayer_ = false;
    const PlayerIn& P = pin_;
    Mover& m = you_;
    m.prev = m.init ? m.pos : P.pos;
    m.pos = P.pos; m.init = true;
    dvec2 f(std::sin(P.heading), std::cos(P.heading)), rt(f.y, -f.x), c(P.pos.x, P.pos.z);
    dvec3 v = P.vel;
    double sp = P.speed;
    bool onSnow = !P.air;
    const int SKI = 1, WALK = 0, FALL = 2;
    if (P.mode == SKI && P.skis && onSnow) {
      skiMarks(m, {P.pos, P.vel, P.heading, P.edge, P.plow, P.sideslip, P.lean, P.speed, skis_.on ? &skis_ : nullptr});
      if (wasAir_) {   // landing: a crater of compressed snow, powder thrown up
        TrailStamp s;
        s.pos = c; s.dir = vec2(f); s.halfAlong = 1.0f + 0.25f * rnd(); s.halfAcross = 0.55f + 0.15f * rnd(); s.kind = 8; s.strength = 0.8f; s.seed = rnd() * 100;
        pending_.push_back(s);
        emitSpray(P.pos, v * 0.3, 22, 0.15f, 2.2f, 1.3f, 0.3f);
        // (and a ring pressed out from under the skis on both sides)
        for (double sd : {-1.0, 1.0}) curtain(P.pos - glm::normalize(v + dvec3(0, 0, 1e-6)) * 0.8, P.pos, v, f, dvec3(rt.x, 0, rt.y) * sd, 0.6f, false);
      }
    } else if (P.mode == WALK && onSnow) {
      m.t[0].on = m.t[1].on = false;
      const dvec2 d(P.pos.x - m.prev.x, P.pos.z - m.prev.z);
      const double len = glm::length(d);
      if (feet_.on && world && dt > 1e-5 && len < 1.5) {   // each boot where the rig sets it down
        for (int k = 0; k < 2; k++) {
          FootOn& o = foot_[k];
          const dvec3 q = feet_.p[k];
          const double gy = world->height(q.x, q.z), h = q.y - feet_.ankle - gy, vf = std::hypot(q.x - o.was.x, q.z - o.was.z) / dt;
          o.was = q;
          const dvec2 ff(std::sin(feet_.yaw), std::cos(feet_.yaw));
          const double moved = std::hypot(q.x - o.at.x, q.z - o.at.z);
          if (!o.down && h < 0.035 && vf < std::max(0.45, sp * 0.45) && moved > 0.10) {
            o.down = true; o.at = q;
            const float soft = softness(*world, q.x, q.z);
            footprint(dvec2(q.x, q.z) + ff * 0.050, feet_.yaw, soft, k == 0, feet_.skiBoots);
            if (sp > 2.8) kickUp(dvec3(q.x, gy, q.z) - dvec3(ff.x, 0, ff.y) * 0.05, ff, v * 0.3, soft, 0.55f);   // (a running step throws some as it lands)
          } else if (o.down && (h > 0.050 || moved > 0.16)) {   // the toe leaves the snow: it takes some along
            o.down = false;
            if (moved < 0.8) kickUp(dvec3(o.at.x + ff.x * 0.13, gy, o.at.z + ff.y * 0.13), ff, v, softness(*world, q.x, q.z), float(std::clamp(0.35 + sp * 0.22, 0.4, 1.3)));
          }
        }
      }
    } else if (P.mode == FALL && onSnow) {
      if (fallT_ < 0 || time_ - fallT_ > 0.25) {   // the body ploughs a sitzmark
        fallT_ = time_;
        TrailStamp s;
        const double tilt = (rnd() - 0.5) * 2.2;   // (a tumbling body lies every way across its slide)
        s.pos = c + dvec2(rnd() - 0.5, rnd() - 0.5) * 0.35; s.dir = vec2(f * std::cos(tilt) + rt * std::sin(tilt));
        s.halfAlong = 0.85f + 0.45f * rnd(); s.halfAcross = 0.5f + 0.35f * rnd(); s.kind = 8; s.strength = 0.55f + 0.35f * rnd(); s.seed = rnd() * 100;
        pending_.push_back(s);
        if (sp > 2) emitSpray(P.pos, v * 0.4, 6, 0.2f, 2.f, 1.2f);
      }
      if (sp > 2.5) {   // (snow thrown up on both sides of the sliding, tumbling body)
        const dvec2 tf = glm::normalize(dvec2(v.x, v.z) + dvec2(1e-6, 0)), tr(tf.y, -tf.x);
        const float k = float(std::clamp((sp - 2) / 14, 0.1, 0.9));
        for (double sd : {-1.0, 1.0}) curtain(m.prev, P.pos, v, tf, dvec3(tr.x, 0, tr.y) * sd, k * (0.6f + 0.6f * rnd()), false);
        if (rnd() < k * 0.8f) emitSpray(P.pos + dvec3(0, 0.2, 0), v * 0.35, 3, 0.2f, 1.8f, 1.5f, 0.2f);
      }
      m.t[0].on = m.t[1].on = false;
    } else {
      m.t[0].on = m.t[1].on = false;
    }
    wasAir_ = P.air && P.mode == SKI;
  }
  feet_.on = skis_.on = false;
  for (auto& [id, m] : movers_) if (id < (1 << 24) && m.fresh) { stepNpc(m, dt); m.fresh = false; }
  // forget movers not seen for a while
  for (auto it = movers_.begin(); it != movers_.end();) {
    if (time_ - it->second.seen > 2) it = movers_.erase(it); else ++it;
  }
  for (const TrailStamp& s : pending_) r.trailStamp(s);
  pending_.clear();
  // spray: ballistic with drag, it puffs out and fades; lit by the renderer
  const float g = 9.81f;
  for (size_t i = 0; i < sparks_.size();) {
    Spark& s = sparks_[i];
    s.age += float(dt);
    if (s.age >= s.life) { sparks_[i] = sparks_.back(); sparks_.pop_back(); continue; }
    const bool ice = s.kind > 3.5f, clod = !ice && s.kind > 0.5f;
    double drag = std::exp(-(ice ? 1.8 : clod ? 0.5 : 2.6) * dt);   // (powder stops in the air, clods fly, crystals float down)
    s.v = s.v * drag;
    s.v.y -= g * (ice ? 0.16 : clod ? 1.0 : 0.34) * dt;
    if (!clod) {   // (the air's own eddies carry the dust)
      const double t = time_ * 1.3 + s.seed * 40, a = (ice ? 1.0 : 0.7) * dt;
      s.v += dvec3(std::sin(t + s.p.z * 1.1), 0.35 * std::sin(t * 1.7 + s.p.x), std::cos(t * 0.8 + s.p.x * 1.2)) * a;
    }
    s.p += s.v * dt;
    if (world) {
      double gy = world->height(s.p.x, s.p.z);
      const double lie = clod ? double(s.size) * 0.5 : 0.03;
      if (s.p.y < gy + lie) { s.p.y = gy + lie; s.v.y = std::fabs(s.v.y) * 0.1; const double hold = clod ? std::exp(-dt * 9) : 0.5; s.v.x *= hold; s.v.z *= hold; }
    }
    float k = s.age / s.life;
    Particle p;
    p.pos = s.p;
    p.size = s.size * (s.kind > 0.5f ? 1.f : 1.18f) * (1.f + (1.f - std::exp(-3.2f * k)) * 1.04f * s.grow);   // (billows out at once, then hangs)
    p.color = vec4(0.92f, 0.94f, 0.965f, s.alpha * (1.f - k) * (s.kind > 0.5f ? 1.f : 1.f - 0.6f * k) * std::min(1.f, s.age * 18.f));
    p.rot = s.rot + k;
    p.soft = s.kind > 0.5f ? 0.04f : 0.45f;
    p.kind = s.kind; p.seed = s.seed;
    r.addParticle(p);
    i++;
  }
}

} // namespace sl
