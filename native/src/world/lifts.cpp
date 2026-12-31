#include "world/lifts.h"
#include "core/log.h"
#include "core/noise.h"
#include "engine/asset_manager.h"
#include "world/chair_station.h"
#include "world/gondola_station.h"
#include "engine/mesh_kit.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
constexpr double MID_HALF = 9, MID_RAMP = 36, MID_SLOW = 0.1, MID_LEN = 26;
constexpr double CAR_HI = 55, CAR_MID = 110, DETAIL = 60;
double smooth01(double t) { t = clamp(t, 0, 1); return t * t * (3 - 2 * t); }
double smoothstepd(double a, double b, double x) { return smooth01((x - a) / (b - a)); }
double pmod(double a, double m) { return std::fmod(std::fmod(a, m) + m, m); }
}

// ---------------------------------------------------------------- one line (lifts.js LiftLine)
double LiftLine::speedAt(double q) const {
  double v = cfg.speed;
  if (hasDwell) {   // (multiplayer: the station crawl at both ends of the loop)
    const double r = pmod(q, L), d = std::min(r, L - r);
    if (d < dwell.half + dwell.ramp) v *= d < dwell.half ? dwell.slow : dwell.slow + (1 - dwell.slow) * smooth01((d - dwell.half) / dwell.ramp);
  }
  if (!hasMid) return v;
  double d = std::fabs(uOf(q) - mid.u);
  return std::min(v, cfg.speed * (d < MID_HALF ? MID_SLOW : d < MID_HALF + MID_RAMP ? MID_SLOW + (1 - MID_SLOW) * smooth01((d - MID_HALF) / MID_RAMP) : 1));
}
bool LiftLine::inStation(double q) const { return hasMid && std::fabs(uOf(q) - mid.u) < MID_HALF; }

dvec3 LiftLine::cableAt(double u, int sd) const {
  u = clamp(u, 0, L);
  size_t i = 0;
  while (i < supports.size() - 2 && supports[i + 1].x < u) i++;
  const dvec2 a = supports[i], b = supports[i + 1];
  double t = (u - a.x) / ((b.x - a.x) != 0 ? (b.x - a.x) : 1);
  double span = b.x - a.x;
  double sag = !gondola && span < 9 ? 0 : span * (gondola ? 0.012 : 0.015) * 4 * t * (1 - t);
  dvec3 out(B.x + dir.x * u, lerp(a.y, b.y, t) - sag, B.z + dir.y * u);
  if (hasMid) {
    double k = smoothstepd(MID_LEN / 2 + 16, MID_LEN / 2, std::fabs(u - mid.u));
    if (k > 0) out.y = lerp(out.y, mid.y + cfg.stationH, k);
  }
  out.x += sideV.x * sd * cfg.side;
  out.z += sideV.y * sd * cfg.side;
  return out;
}

int LiftLine::carState(double q, dvec3& out, dvec2& f) const {
  q = pmod(q, 2 * L);
  const int sd = q < L ? 1 : -1;
  f = dir * double(sd);
  {
    // round the bullwheel at either end, then a stretch in which it makes up for the turn's length
    const bool top = q > L / 2 && q < 1.5 * L;
    const double r = top ? q - L : q > L ? q - 2 * L : q, A = turnA(), R = cfg.side, d = std::fabs(r);
    if (d < A) {
      const double a = r / R, e = top ? -1 : 1, u = -e * R * std::cos(a), lat = e * R * std::sin(a);
      out = cableAt(top ? L : 0, 1);
      const dvec3 c = top ? T : B;
      out.x = c.x + dir.x * u + sideV.x * lat; out.z = c.z + dir.y * u + sideV.y * lat;
      f = (dir * std::sin(a) + sideV * std::cos(a)) * e;
      return sd;
    }
    if (d < A + TURN_W) { const double u = (d - A) * (A + TURN_W) / TURN_W; out = cableAt(top ? L - u : u, sd); return sd; }
  }
  out = cableAt(sd > 0 ? q : 2 * L - q, sd);
  return sd;
}

void LiftLine::advance(size_t i, double t) {
  const double L2 = 2 * L;
  int n = std::max(1, int(std::ceil(std::fabs(t) * cfg.speed / 2)));
  double h = t / n;
  for (int k = 0; k < n; k++) s[i] = pmod(s[i] + speedAt(s[i]) * h, L2);
}

// ---- multiplayer (net/transit.js): every car's place from a time T (s, the line's shared timeline), so everyone sees
// the same cabin in the same place. Car k sits where a car leaving s = 0 is after T + k/n of the loop's time
void LiftLine::setDwell(bool on) {
  if (on == hasDwell) return;
  hasDwell = on;
  dwell = on ? (gondola ? Dwell{10, 30, 0.04} : Dwell{4, 14, 0.15}) : Dwell{};   // (lifts.js END_DWELL)
  loopTimes();
  if (!on && s0.size() == s.size()) s = s0;   // (single player again: its spacing back)
}
void LiftLine::loopTimes() {
  const double L2 = 2 * L;
  loopT = LoopT{};
  if (!hasMid && !hasDwell) { loopT.P = L2 / cfg.speed; return; }
  const int steps = int(std::ceil(L2 / 2));
  loopT.steps = steps;
  loopT.times.assign(size_t(steps) + 1, 0.0);
  for (int i = 1; i <= steps; i++) loopT.times[size_t(i)] = loopT.times[size_t(i) - 1] + (L2 / steps) / speedAt((i - 0.5) * (L2 / steps));
  loopT.P = loopT.times[size_t(steps)];
}
double LiftLine::sAfter(double tau) const {
  const double L2 = 2 * L;
  if (loopT.times.empty()) return (tau / loopT.P) * L2;
  int lo = 0, hi = loopT.steps;
  while (hi - lo > 1) { const int m = (lo + hi) >> 1; if (loopT.times[size_t(m)] <= tau) lo = m; else hi = m; }
  double span = loopT.times[size_t(lo) + 1] - loopT.times[size_t(lo)];
  if (span == 0) span = 1;
  return ((lo + (tau - loopT.times[size_t(lo)]) / span) * L2) / loopT.steps;
}
void LiftLine::placeAt(double T) {
  const double P = loopT.P, L2 = 2 * L;
  const size_t n = s.size();
  for (size_t k = 0; k < n; k++) s[k] = std::fmod(sAfter(pmod(T + (P * double(k)) / double(n), P)), L2);
}
LiftLine::Next LiftLine::nextCar(double target) const {
  const double L2 = 2 * L;
  Next best;
  for (size_t i = 0; i < s.size(); i++) {
    const double ahead = pmod(s[i] - target, L2);
    // (one still crawling out of the station: that one)
    const double t = ahead < std::max(1.5, 0.5 * (hasDwell ? dwell.half : 0.0)) ? -ahead / speedAt(s[i]) : travelTime(s[i], pmod(target - s[i], L2));
    if (best.idx < 0 || t < best.t) best = Next{int(i), t};
  }
  return best;
}
int LiftLine::seatCount() const {
  if (gondola) return 6;
  const double w = std::max(carSize.x, carSize.y);
  return std::max(1, std::min(6, int(std::floor((w * 0.85) / 0.62))));
}
int LiftLine::preferredSeat() const {
  static const char* dbg = std::getenv("SKI_LEGACY_SEAT");   // (debug: a cabin's seat for the boarding test's recordings)
  if (gondola) return dbg ? std::clamp(std::atoi(dbg), 0, 5) : 1;
  const int n = seatCount();
  int best = 0;
  for (int k = 0; k < n; k++) if (std::fabs((k - (n - 1) / 2.0) * 0.62 - 0.35) < std::fabs((best - (n - 1) / 2.0) * 0.62 - 0.35)) best = k;
  return best;
}
dvec3 LiftLine::stepIn(size_t car, const dvec3& from, double k, double z) const {
  const dvec2 q = inCabin(car, from);
  auto sm = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); };
  const double e = sm(0, 1, k);
  return cabinAt(car, q.x + (-0.15 - q.x) * e, q.y * (1 - sm(0, 0.42, k)) + z * sm(0.7, 1, k));
}
dvec3 LiftLine::stepOut(size_t car, const dvec2& in, double k) const {
  const dvec2 door(-0.45, 0), out(-2.45, 0);
  const double a = glm::length(door - in), b = glm::length(out - door), e = k * k * (3 - 2 * k), w = e * (a + b);
  const dvec2 p = w < a ? in + (door - in) * (w / a) : door + (out - door) * ((w - a) / b);
  return cabinAt(car, p.x, p.y);
}

float LiftLine::swayOf(size_t i) const { return float(std::sin(s[i] * 0.15 + double(i)) * 0.025 * (inStation(s[i]) ? 0.2 : 1)); }
void LiftLine::rackOf(size_t car, int seat, dvec3& at, dvec3& up, dvec3& out) const {
  const glm::dmat4 M = glm::rotate(glm::rotate(glm::dmat4(1), std::atan2(fwd[car].x, fwd[car].y), dvec3(0, 1, 0)), double(swayOf(car)), dvec3(0, 0, 1));
  const int n = std::clamp(seat, 0, 5);
  at = pos[car] + dvec3(M * glm::dvec4(-1.31, -2.945, n < 3 ? 1.10 - 0.145 * n : -1.10 + 0.145 * (n - 3), 0));
  up = dvec3(M[1]); out = -dvec3(M[0]);
}

Seat LiftLine::seatInto(size_t idx, int n) const {
  Seat st;
  const int sd = side[idx] != 0 ? side[idx] : 1;
  const double fx = fwd[idx].x, fz = fwd[idx].y;
  double lat, along, face = 1;
  if (!gondola) { const int m = seatCount(); lat = (std::min(n, m - 1) - (m - 1) / 2.0) * 0.62; along = 0.1; }
  else { const int b = n >= 3 ? 1 : 0; lat = ((n % 3) - 1) * 0.62; along = b ? 0.95 : -0.95; face = b ? -1 : 1; }
  if (!gondola) along = -0.02;
  // (seat numbers run the same way across on both sides of the line; Dec 30 2026, the user: "they kinda float above it, so when
  // the gondola kinda shakes it doesn't align with their seat": the seat hangs with the car, it was worked out as if it hung still)
  st.pos = hung(idx, -double(sd) * lat, -cfg.seatDrop, along);
  st.fwd = dvec3(fx * face, 0, fz * face);
  return st;
}

void LiftLine::update(double dt, double timeScale, const double* T) {
  if (T) placeAt(*T);   // (multiplayer: from the shared timeline)
  for (size_t i = 0; i < s.size(); i++) {
    if (dt > 0 && !T) {
      if (hasMid || hasDwell) advance(i, dt * timeScale);
      else s[i] = std::fmod(s[i] + cfg.speed * dt * timeScale, 2 * L);
    }
    side[i] = carState(s[i], pos[i], fwd[i]);
  }
}

double LiftLine::travelTime(double s0, double dist) const {
  if (!hasMid && !hasDwell) return dist / cfg.speed;
  double t = 0;
  int n = std::max(1, int(std::ceil(dist / 2)));
  double h = dist / n;
  for (int i = 0; i < n; i++) t += h / speedAt(s0 + h * (i + 0.5));
  return t;
}

LiftLine::Pick LiftLine::pickCar(double target) const {
  const double L2 = 2 * L;
  size_t iB = 0, iA = 0;
  double dB = 1e300, dA = 1e300;
  for (size_t i = 0; i < s.size(); i++) {
    double behind = pmod(target - s[i] + L2, L2), ahead = pmod(L2 - behind, L2);
    if (behind < dB) { dB = behind; iB = i; }
    if (ahead < dA) { dA = ahead; iA = i; }
  }
  double tB = travelTime(s[iB], dB), tA = travelTime(target, dA);
  return tB <= tA ? Pick{iB, tB} : Pick{iA, -tA};
}

Seat LiftLine::seatFor(size_t idx) const {
  Seat st;
  if (!gondola) return seatInto(idx, preferredSeat());
  st.fwd = dvec3(this->fwd[idx].x, 0, this->fwd[idx].y);
  st.pos = hung(idx, 0, -cfg.seatDrop, -0.95);
  return st;
}

// ---------------------------------------------------------------- all lines
std::shared_ptr<Model> Lifts::part(const std::string& name, std::vector<float> lods, int tex) {
  if (!assets_ || std::getenv("SKI_LEGACY_OLDLIFTS")) return nullptr;
  ModelLoadOptions o;
  if (!lods.empty()) o.lodErrs = STRAYS;
  o.maxTextureSize = tex; o.colorTextureSize = tex;
  return assets_->model("lift/" + name, o);
}

static void pane(Material& q, bool clear) {
  q.baseColor = clear ? vec4(0.60f, 0.70f, 0.74f, 0.035f) : vec4(0.36f, 0.45f, 0.50f, 0.30f);
  q.shading = clear ? 0 : 7;   // (0 and blended: plain glass, nothing but its reflection)
  q.roughness = 0.05f; q.metallic = clear ? 0.f : 0.05f; q.alpha = Material::Alpha::Blend; q.doubleSided = true;
}

bool Lifts::load(gfx::Device& dev, const nlohmann::json& J, const FontSet* fonts, AssetManager* assets) {
  assets_ = assets;
  for (auto& j : J) {
    LiftLine l;
    l.name = j.value("name", std::string("Lift"));
    l.type = j.value("type", std::string("gondola"));
    l.gondola = l.type != "chair";
    l.main = j.value("main", false);
    l.price = j.value("price", 0);
    l.bottomName = j["bottomName"].is_string() ? j["bottomName"].get<std::string>() : "";
    l.topName = j["topName"].is_string() ? j["topName"].get<std::string>() : "";
    auto v3 = [](const nlohmann::json& a) { return dvec3(a[0].get<double>(), a[1].get<double>(), a[2].get<double>()); };
    l.bottom = v3(j["bottom"]); l.top = v3(j["top"]); l.B = v3(j["B"]); l.T = v3(j["T"]);
    l.L = j["L"]; l.yaw = j["yaw"];
    l.dir = dvec2(j["dir"][0].get<double>(), j["dir"][1].get<double>());
    l.sideV = dvec2(-l.dir.y, l.dir.x);
    auto& c = j["cfg"];
    l.cfg.stationH = c["stationH"]; l.cfg.side = c["side"]; l.cfg.speed = c["speed"]; l.cfg.carGap = c["carGap"];
    l.cfg.carH = c["carH"]; l.cfg.seatDrop = c["seatDrop"]; l.cfg.stationSize = c["stationSize"];
    if (j["mid"].is_object()) {
      l.hasMid = true;
      auto& m = j["mid"];
      l.mid.u = m["u"]; l.mid.x = m["x"]; l.mid.y = m["y"]; l.mid.z = m["z"]; l.mid.side = m.value("side", 1);
      l.mid.name = m.value("name", std::string("Mid-station"));
    }
    for (auto& sp : j["supports"]) l.supports.push_back(dvec2(sp[0].get<double>(), sp[1].get<double>()));
    for (auto& q : j["cars"]) l.s.push_back(q.get<double>());
    l.side.assign(l.s.size(), 1);
    l.pos.assign(l.s.size(), dvec3(0));
    l.fwd.assign(l.s.size(), dvec2(0, 1));
    auto ex = [](const nlohmann::json& e) { LiftExit x; if (e.is_object()) { x.x = e["x"]; x.z = e["z"]; x.heading = e["heading"]; } return x; };
    l.exitUp = ex(j["exitUp"]); l.exitDown = ex(j["exitDown"]); l.midExit = ex(j["midExit"]);
    if (j["carSize"].is_array()) l.carSize = dvec2(j["carSize"][0].get<double>(), j["carSize"][1].get<double>());
    if (l.supports.size() < 2) continue;
    if (j.contains("towers")) for (auto& t : j["towers"]) l.towers.push_back({t[0].get<double>(), t[1].get<double>(), t[2].get<double>(), t[3].get<double>(), t.size() > 4 && t[4].get<int>() != 0});
    // (our own cars, chair_station.h: the chair's seats at knee height over the loading mat, four across)
    if (l.gondola) { l.carSize = dvec2(2.72, 2.24); l.cfg.seatDrop = LiftLine::CABIN_SEAT; }   // (the benches' cushions)
    else { l.carSize = dvec2(2.95, 1.2); l.cfg.seatDrop = liftgeo::SEAT_DROP; l.cfg.carH = liftgeo::SEAT_DROP + 0.7; }
    if (l.gondola) {
      // the end stations at ground level (gondola_station.h): the rope low over the platform and level through the hall,
      // then up to the first tower; a cabin every six or seven seconds; you come out at the foot of the exit ramp
      auto& sp = l.supports;
      const double y0 = l.bottom.y + gondgeo::ROPE, y1 = l.top.y + gondgeo::ROPE;
      sp.front().y = y0; sp.back().y = y1;
      if (sp[1].x > gondgeo::FLAT + 4) sp.insert(sp.begin() + 1, dvec2(gondgeo::FLAT, y0));
      if (sp[sp.size() - 2].x < l.L - gondgeo::FLAT - 4) sp.insert(sp.end() - 1, dvec2(l.L - gondgeo::FLAT, y1));
      const size_t n = std::max<size_t>(4, size_t(std::lround(2 * l.L / 96)));
      if (l.s.size() > n) { l.s.resize(n); l.side.resize(n); l.pos.resize(n); l.fwd.resize(n); }
      auto out = [&](LiftExit& e, const dvec3& o, double yaw, double x) { const double c = std::cos(yaw), q = std::sin(yaw), z = gondgeo::FOOT_Z - 2.0; e.x = o.x + x * c + z * q; e.z = o.z - x * q + z * c; };
      out(l.exitUp, l.top, l.yaw + PI, 4.4); out(l.exitDown, l.bottom, l.yaw, 4.4);
    } else {
      // (a chair: level through the station's housing, its seat at knee height all along the mat; then up in a soft bend)
      auto& sp = l.supports;
      constexpr double F = 7.4, BEND = 6;
      const dvec2 a = sp.front(), b = sp[1], c = sp.back();
      if (b.x > F + 2 * BEND) {
        const double k = (b.y - a.y) / (b.x - F - BEND / 2);
        for (int i = 4; i >= 0; i--) { const double u = BEND * i / 4; sp.insert(sp.begin() + 1, dvec2(F + u, a.y + k * u * u / (2 * BEND))); }
      }
      if (sp[sp.size() - 2].x < c.x - F - 4) sp.insert(sp.end() - 1, dvec2(c.x - F, c.y));
    }
    // the cars crawl through both end stations, evenly spaced in time
    l.setDwell(true);
    l.placeAt(0);
    l.s0 = l.s;
    l.update(0, 1);
    lines_.push_back(std::move(l));
  }
  // the cars (chair_station.h): the full model near, a plain one down the line
  size_t nCab = 0, nChair = 0;
  for (auto& l : lines_) (l.gondola ? nCab : nChair) += l.s.size();
  // (the modelled cabin's panes: see-through, with the sky in them)
  auto panes = [](const std::shared_ptr<Model>& m) {
    if (m) for (Material& q : m->materials) if (q.name.rfind("glass", 0) == 0) {
      pane(q, false);
    }
    return m;
  };
  cabin_.model = panes(part("cabin", {0.14f, 0.03f}));
  if (cabin_.model) { door_[0] = panes(part("cabin_door0", {}, 1024)); door_[1] = panes(part("cabin_door1", {}, 1024)); }
  cabin_.far = buildCabin(dev, *fonts);
  if (!cabin_.model || !door_[0] || !door_[1]) { cabin_.model = cabin_.far; door_[0] = door_[1] = nullptr; }
  chair_.model = part("chair", {0.16f, 0.03f});
  if (chair_.model) bar_ = part("chair_bar", {});
  chair_.far = buildChair(dev);
  if (!chair_.model || !bar_) { chair_.model = chair_.far; bar_ = buildChairBar(dev); }
  for (int k = 0; k < 2; k++) if (!door_[k]) door_[k] = buildCabinDoor(dev, k ? 1 : -1);
  {   // (the lamp under the ceiling, lit in the evening: without it a cabin at night was a black box with people in it)
    Material rim, lit;
    rim.baseColor = vec4(0.42f, 0.43f, 0.45f, 1); rim.roughness = 0.45f; rim.metallic = 0.6f;
    lit.baseColor = vec4(0.86f, 0.86f, 0.84f, 1); lit.roughness = 0.6f; lit.metallic = 0; lit.emissive = hexColor("#ffe6bd") * 1.5f; lit.emissiveNight = vec2(0.0f, 1.0f);
    strip_ = buildModel(dev, {{boxGeo(0.10f, 0.016f, 1.50f), rim}, {boxGeo(0.064f, 0.026f, 1.44f), lit}}, "cabin_lamp");
  }
  for (auto [k, n] : {std::pair<CarKind*, size_t>{&cabin_, nCab}, {&chair_, nChair}}) {
    if (!k->model) continue;
    for (int i = 0; i <= CAR_LEVELS; i++) k->lod[i].init(dev, i == CAR_LEVELS && k->far ? *k->far : *k->model, uint32_t(std::max<size_t>(1, n)));
    hasCars_ = true;
  }
  SL_INFO("lifts: %zu lines, %zu cabins, %zu chairs", lines_.size(), nCab, nChair);
  return !lines_.empty();
}

void Lifts::update(double dt, const dvec3& viewer) {
  wheelA_ = std::fmod(wheelA_ + dt * timeScale * 1.2 / 2.6, 2 * PI);
  for (auto& l : lines_) {
    double mx = (l.bottom.x + l.top.x) / 2, mz = (l.bottom.z + l.top.z) / 2;
    l.near = std::hypot(viewer.x - mx, viewer.z - mz) < 2500 + l.L / 2 || ride_.line == &l;
    if (!l.near) continue;
    // fast-forwarding rides slow to x2 while the rider's cabin crawls through a mid-station (time to get off)
    double ts = ride_.line == &l && l.inStation(l.s[ride_.idx]) ? std::min(timeScale, 2.0) : timeScale;
    if (mpTime_) { const double T = mpTime_(size_t(&l - lines_.data())); l.update(dt, ts, &T); }   // (multiplayer: the line's shared timeline, net/transit.js)
    else l.update(dt, ts);
  }
}

void Lifts::setMp(std::function<double(size_t)> time) {
  mpTime_ = std::move(time);
  if (!mpTime_) for (auto& l : lines_) if (l.s0.size() == l.s.size()) l.s = l.s0;   // (single player again: its spacing back)
}

static double barOpen(const LiftLine& l, double s) { return 1 - smoothstepd(l.loopAt(6), l.loopAt(6) + 9, l.endDist(s)); }
double Lifts::rideBar() const { return ride_.line && !ride_.line->gondola ? 1 - barOpen(*ride_.line, ride_.line->s[ride_.idx]) : 0; }

double Lifts::rideGrip(int hand) const {
  if (!ride_.line || ride_.line->gondola) return hand ? 0.3 : -0.3;
  const LiftLine& l = *ride_.line;
  const int m = l.seatCount(), n = std::min(ride_.seat >= 0 ? ride_.seat : l.preferredSeat(), m - 1), sd = l.side[ride_.idx] != 0 ? l.side[ride_.idx] : 1;
  const double at = (n - (m - 1) / 2.0) * 0.62 * sd;   // (metres right of the chair's middle)
  double best = hand ? 9 : -9;
  for (double g : {-1.17, -0.70, 0.0, 0.70, 1.17}) { const double d = g - at; if (hand ? d > 0.08 && d < best : d < -0.08 && d > best) best = d; }
  return std::fabs(best) > 1 ? (hand ? 0.3 : -0.3) : best;
}

void Lifts::submit(Renderer& r, const dvec3& viewer) {
  if (!hasCars_) return;
  {   // (sitting in a cabin: clear panes to look out through, only the reflection at a slant; from outside a little tinted)
    const bool in = ride_.line && ride_.line->gondola && glm::length(ride_.line->pos[ride_.idx] - dvec3(0, 1.8, 0) - viewer) < 1.6;
    if (in != clearPanes_) {
      clearPanes_ = in;
      for (Model* m : {cabin_.model.get(), door_[0].get(), door_[1].get()}) if (m) for (Material& q : m->materials) if (q.name.rfind("glass", 0) == 0) pane(q, in);
    }
  }
  CarKind* kinds[2] = {&cabin_, &chair_};
  std::vector<InstanceBatch::Inst> lists[2][CAR_LEVELS + 1];
  bool casts[2][CAR_LEVELS + 1] = {};
  for (CarKind* k : kinds) if (k->model && k->err.empty()) { k->err = k->model->strays(); for (float& e : k->err) e *= glm::length(vec3(k->fit[0])); }
  for (auto& l : lines_) {
    if (!l.near) continue;
    int kind = l.gondola ? 0 : 1;
    for (size_t i = 0; i < l.s.size(); i++) {
      const dvec3& p = l.pos[i];
      double d2 = glm::dot(p - viewer, p - viewer);
      if (d2 > 3000.0 * 3000.0) continue;
      dvec3 ext(4);
      if (!r.visible(p - ext - dvec3(0, l.cfg.carH, 0), p + ext) && d2 > CAR_HI * CAR_HI) continue;
      const float yaw = float(std::atan2(l.fwd[i].x, l.fwd[i].y));
      const float roll = l.swayOf(i);
      // (it hands over to the plain one in a dithered band, shaders.h vLodFade: a car within it is drawn by both)
      const double d = std::sqrt(d2), b1 = std::max(CAR_MID * 0.16, 4.0);
      const vec4 ps(float(p.x), float(p.y), float(p.z), 1.f);
      if (d < DETAIL) {   // the safety bar (up in the stations) / the sliding doors (open in the stations)
        const mat4 at = glm::rotate(glm::rotate(mat4(1), yaw, vec3(0, 1, 0)), roll, vec3(0, 0, 1));
        const double e = l.endDist(l.s[i]);
        if (kind == 1 && bar_) {
          const float open = float(barOpen(l, l.s[i]));
          r.submitModel(*bar_, p, at * glm::rotate(glm::translate(mat4(1), CHAIR_BAR_HINGE), -2.0f * open, vec3(1, 0, 0)), nullptr, d < 30);
        } else if (kind == 0 && door_[0]) {
          double o = 1 - smoothstepd(8.2, 10, e);
          if (l.hasMid) o = std::max(o, 1 - smoothstepd(5, 8, std::fabs(l.uOf(l.s[i]) - l.mid.u)));
          for (int k = 0; k < 2; k++) r.submitModel(*door_[k], p, glm::translate(at, vec3(-0.05f * float(std::min(1.0, o * 6)), 0, float((k ? 0.6 : -0.6) * o))), nullptr, false);
        }
      }
      const CarKind& K = *kinds[kind];
      if (d < CAR_MID + b1 || !K.far) {   // (as light as it can be without the difference being seen)
        size_t lv = 0;
        const float can = float(std::max(0.0, d - 3)) * r.strayPerMetre();
        while (lv + 1 < std::min<size_t>(K.err.size(), CAR_LEVELS) && K.err[lv + 1] <= can) lv++;
        lists[kind][lv].push_back({ps, vec4(yaw, roll, 0, K.far ? float(CAR_MID) : 0.f)});
        casts[kind][lv] = casts[kind][lv] || d < CAR_HI + 9;
      }
      if (d >= CAR_MID && K.far) lists[kind][CAR_LEVELS].push_back({ps, vec4(yaw, roll, float(CAR_MID), 0)});
    }
  }
  for (int k = 0; k < 2; k++) {
    if (!kinds[k]->model) continue;
    for (int lod = 0; lod <= CAR_LEVELS; lod++) {
      kinds[k]->lod[lod].upload(r.device(), lists[k][lod]);
      r.submitInstances(kinds[k]->lod[lod], kinds[k]->fit, lod == CAR_LEVELS ? 1 : lod, casts[k][lod]);
    }
  }
  for (const Terminal& t : terminals_) {
    const double d = glm::length(t.pos - viewer);
    if (d > 2600) continue;
    const dvec3 ext(t.radius);
    const bool vis = r.visible(t.pos - ext, t.pos + ext), cast = d < 400 && r.castsShadow(t.pos - ext, t.pos + ext);
    if (vis || cast) r.submitModel(*t.model, t.pos, t.local, nullptr, cast, d < 70 + t.radius ? 0 : d < 320 ? 1 : 2, vis);
  }
  if (strip_) for (auto& l : lines_) if (l.gondola && l.near) {   // (the cabins' lamps: the light of the nearest three)
    const float night = r.lighting().night;
    std::vector<std::pair<double, size_t>> by;
    for (size_t i = 0; i < l.pos.size(); i++) if (const double d = glm::length(l.pos[i] - dvec3(0, 1.8, 0) - viewer); d < 160) by.push_back({d, i});
    std::sort(by.begin(), by.end());
    for (size_t n = 0; n < by.size(); n++) {
      const size_t i = by[n].second;
      const mat4 M = glm::rotate(glm::rotate(mat4(1), float(std::atan2(l.fwd[i].x, l.fwd[i].y)), vec3(0, 1, 0)), l.swayOf(i), vec3(0, 0, 1));
      const vec3 up(M[1]);
      r.submitModel(*strip_, l.pos[i] - dvec3(up) * 1.172, M, nullptr, false);
      if (night < 0.03f) continue;
      // (Dec 31 2026, the user: "the light inside the gondola is super dim and you cant see anything": your own cabin is lit like a
      // room, by the strip's two ends and what the light floor and walls throw back up; the others' windows shine up the line)
      const bool own = ride_.line == &l && ride_.idx == i;
      if (own) {
        for (float z : {-0.55f, 0.55f}) {
          PointLight w;
          w.pos = l.pos[i] + dvec3(M * vec4(0, -1.36f, z, 0)); w.color = vec3(1.0f, 0.87f, 0.68f) * (2.5f * night); w.range = 4.2f; w.first = 1e5f;
          r.addLight(w);
          // (the strip's own light goes down: floor, benches and you, black leather and rubber drink a lot of it)
          w.pos = l.pos[i] + dvec3(M * vec4(0, -1.24f, z, 0)); w.color = vec3(1.0f, 0.89f, 0.72f) * (13.f * night); w.range = 5.0f;
          w.dir = -up; w.cosOuter = 0.10f; w.cosInner = 0.80f;
          r.addLight(w);
        }
        PointLight f;
        f.pos = l.pos[i] + dvec3(M * vec4(0, -2.30f, 0, 0)); f.color = vec3(1.0f, 0.86f, 0.70f) * (1.1f * night); f.range = 3.0f; f.first = 1e5f;
        r.addLight(f);
        continue;
      }
      if (n < 4 && by[n].first < 60) {
        PointLight w;
        w.pos = l.pos[i] - dvec3(up) * 1.40; w.color = vec3(1.0f, 0.86f, 0.66f) * (2.6f * night); w.range = 3.0f;
        r.addLight(w);
      }
    }
  }
  if (const float night = r.lighting().night; night > 0.03f) for (auto& l : lines_) if (l.gondola) for (int top = 0; top < 2; top++) {   // (the halls lit in the evening)
    const dvec3 o = top ? l.top : l.bottom;
    if (glm::length(o - viewer) > 170) continue;
    const double yaw = l.yaw + (top ? PI : 0), c = std::cos(yaw), q = std::sin(yaw);
    for (const dvec3& p : {dvec3(-6.2, 4.7, -1.5), dvec3(6.2, 4.7, -1.5), dvec3(-4.2, 4.9, -11.8), dvec3(4.2, 4.9, -11.8)}) {
      PointLight w;
      w.pos = o + dvec3(p.x * c + p.z * q, p.y, -p.x * q + p.z * c); w.color = vec3(1.0f, 0.84f, 0.62f) * (64.f * night); w.range = 16;
      r.addLight(w);
    }
  }
  if (wheel_ && wheelG_) for (auto& l : lines_) {
    if (!l.near) continue;
    for (int k = 0; k < 2; k++) {
      const dvec3 c = l.gondola ? (k ? l.top : l.bottom) + dvec3(0, gondgeo::ROPE, 0) : k ? l.T : l.B;
      const double d = glm::length(c - viewer);
      if (d < 500 && r.visible(c - dvec3(4), c + dvec3(4))) r.submitModel(l.gondola ? *wheelG_ : *wheel_, c, glm::rotate(mat4(1), float(std::fmod(l.yaw + (l.gondola ? wheelA_ * 0.76 : wheelA_), 2 * PI)), vec3(0, 1, 0)), nullptr, d < 60, d < 90 ? 0 : 1);
    }
  }
}

std::shared_ptr<Model> drape(gfx::Device& dev, const std::shared_ptr<Model>& m, const std::function<float(float, float)>& rise) {
  if (!m) return m;
  auto o = std::make_shared<Model>(*m);
  o->bmin = vec3(1e30f); o->bmax = vec3(-1e30f);
  for (Mesh& e : o->meshes) for (Primitive& p : e.primitives) {
    if (!p.cpuVerts || p.stride != 32 || p.skinned) continue;
    std::vector<float> v = *p.cpuVerts;
    p.bmin = vec3(1e30f); p.bmax = vec3(-1e30f);
    for (size_t i = 0; i + 7 < v.size(); i += 8) { v[i + 1] += rise(v[i], v[i + 2]); const vec3 q(v[i], v[i + 1], v[i + 2]); p.bmin = glm::min(p.bmin, q); p.bmax = glm::max(p.bmax, q); }
    o->bmin = glm::min(o->bmin, p.bmin); o->bmax = glm::max(o->bmax, p.bmax);
    p.cpuVerts.reset(); p.cpuIdx.reset();
    p.vbo = dev.createBuffer(gfx::BufferUsage::Vertex, v.data(), v.size() * sizeof(float));
    p.layout.clear();
    p.input = dev.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, 32}, {1, 0, 3, gfx::AttribType::Float, false, 12, 32}, {2, 0, 2, gfx::AttribType::Float, false, 24, 32}}, {p.vbo}, p.ibo);
  }
  return o;
}

// a piece of a lift's boarding place (public/models/lift/): lit lamps and screens, clear glass
std::shared_ptr<Model> boardingPart(AssetManager& assets, const char* n, bool cpu) {
  ModelLoadOptions mo;
  mo.lodErrs = STRAYS; mo.maxTextureSize = mo.colorTextureSize = 2048; mo.keepCpu = cpu;
  auto m = assets.model(std::string("lift/") + n, mo);
  if (!m) { SL_WARN("lift/%s missing", n); return m; }
  m->images.clear();
  for (Material& q : m->materials) {
    const std::string n0 = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
    if (n0.rfind("glass", 0) == 0) { pane(q, false); q.baseColor = vec4(0.50f, 0.60f, 0.65f, 0.16f); }
    else if (n0.rfind("lamp_warm", 0) == 0) { q.emissive = hexColor("#ffdfae") * 2.4f; q.emissiveNight = vec2(0.30f, 1.0f); }
    else if (n0.rfind("lamp_green", 0) == 0) { q.baseColor = vec4(hexColor("#0f5a2c"), 1); q.emissive = hexColor("#1fd866") * 1.3f; q.emissiveNight = vec2(0.8f, 0.9f); }
    else if (n0.rfind("lamp_red", 0) == 0) { q.baseColor = vec4(hexColor("#5a0c0a"), 1); q.emissive = hexColor("#ff1408") * 0.35f; q.emissiveNight = vec2(0.4f, 0.4f); }
    else if (n0.rfind("screen_sign", 0) == 0) { q.emissiveTex = q.baseTex; q.emissive = vec3(1.2f); q.emissiveNight = vec2(0.7f, 0.9f); }
    else if (n0.rfind("screen", 0) == 0) { q.emissive = hexColor("#0d2a1c") * 1.0f; q.emissiveNight = vec2(0.5f, 0.8f); }
    else if (n0 == "sign") { q.shading = 7; q.emissiveTex = q.baseTex; q.emissive = vec3(0.35f); q.emissiveNight = vec2(1.0f, 0.35f); }   // (lit boards: readable in the roof's shade)
  }
  return m;
}

void Lifts::buildStations(gfx::Device& dev, World& world, const FontSet& fonts) {
  auto lane = [&](const char* n, bool cpu) { return assets_ && !std::getenv("SKI_LEGACY_OLDLIFTS") ? boardingPart(*assets_, n, cpu) : std::shared_ptr<Model>(); };
  wheel_ = buildBullwheel(dev, 2.6f);
  wheelG_ = buildBullwheel(dev, 3.4f);
  for (int g = 0; g < 2; g++) {
    // (modelled ones, made for the chairlifts' 5.2 m between the ropes: the gondolas' are wider and stouter)
    auto pick = [&](const char* n, std::vector<float> lods, std::shared_ptr<Model> own) { auto m = g ? nullptr : part(n, std::move(lods)); return m ? m : own; };
    TowerSet head{pick("tower_head", {0.22f, 0.05f}, buildLiftTower(dev, g ? 3.4f : 2.6f, g != 0)), {}}, seg{pick("tower_pole", {0.25f, 0.06f}, buildTowerPole(dev, g != 0)), {}},
             foot{pick("tower_foot", {0.25f, 0.06f}, buildTowerFoot(dev, g != 0)), {}}, pad{part("tower_pad", {0.25f, 0.05f}), {}};
    const bool footUp = part("tower_foot", {}) != nullptr;   // (its origin is the pole's flange, on top of the block)
    for (auto& l : lines_) {
      if (l.gondola != (g != 0)) continue;
      for (const auto& t : l.towers) {
        const glm::dmat4 R = glm::rotate(glm::dmat4(1), l.yaw, dvec3(0, 1, 0));
        auto at = [&](double y) { glm::dmat4 M = R; M[3] = glm::dvec4(t.x, y, t.z, 1); return M; };
        head.at.push_back(at(t.rope));
        if (!(t.pad && pad.model)) foot.at.push_back(at(std::min(t.ground, world.height(t.x, t.z)) + (footUp && !g ? 0.95 : 0)));
        if (t.pad && pad.model) {   // (the wrap and its drift, on the snow; wider round a gondola's pole)
          glm::dmat4 M = at(world.height(t.x, t.z)); const double k = g ? 1.45 : 1.0;
          M[0] *= k; M[2] *= k; pad.at.push_back(M);
        }
        for (double y = t.rope - 0.5; y > t.ground - 1; y -= TOWER_SEG) seg.at.push_back(at(y));
      }
    }
    for (TowerSet* s : {&head, &seg, &foot, &pad}) if (!s->at.empty()) towerSets_.push_back(std::move(*s));
  }
  auto put = [&](const std::shared_ptr<Model>& q, const dvec3& at, double yaw) { if (q) terminals_.push_back({q, at, glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)), glm::length(glm::max(glm::abs(q->bmin), glm::abs(q->bmax)))}); };
  // the gondolas: their end stations (the hall, the machine, what stands in it) and the haul rope
  std::vector<std::shared_ptr<Model>> hall;
  for (const char* n : {"gs_floor", "gs_machine", "gs_roof", "gs_frame", "gs_fittings"}) {
    auto m = part(n, {0.3f, 0.08f}, 4096);
    if (!m) { SL_WARN("lift/%s missing", n); continue; }
    for (Material& q : m->materials) {
      const std::string n0 = q.name.rfind("own_", 0) == 0 ? q.name.substr(4) : q.name;
      if (n0.rfind("glass", 0) == 0) { pane(q, false); q.baseColor = vec4(0.50f, 0.60f, 0.65f, 0.14f); }
      else if (n0.rfind("lamp_warm", 0) == 0) { q.emissive = hexColor("#ffdfae") * 2.6f; q.emissiveNight = vec2(0.45f, 1.0f); }
      else if (n0.rfind("lamp_cool", 0) == 0) { q.emissive = hexColor("#e4efff") * 2.2f; q.emissiveNight = vec2(0.40f, 0.9f); }
      else if (n0.rfind("screen", 0) == 0) { q.emissive = hexColor("#12305a") * 1.2f; q.emissiveNight = vec2(0.5f, 0.8f); }
    }
    hall.push_back(std::move(m));
  }
  for (auto& l : lines_) {
    if (!l.gondola) continue;
    for (int top = 0; top < 2; top++) {
      const dvec3 o = top ? l.top : l.bottom;
      const double yaw = l.yaw + (top ? PI : 0);
      for (const auto& m : hall) put(m, o, yaw + PI);   // (modelled looking the other way)
      put(buildGondolaTerminal(dev, fonts, l.name, top ? l.topName : l.bottomName, top != 0), o, yaw);
    }
    const double from = gondgeo::FLAT - 0.2, to = l.L - from;
    const int n = std::max(1, int(std::lround((to - from) / 380)));
    for (int i = 0; i < n; i++) {
      const double a = lerp(from, to, double(i) / n), b = lerp(from, to, double(i + 1) / n);
      const dvec3 c = l.cableAt((a + b) / 2, 1) * 0.5 + l.cableAt((a + b) / 2, -1) * 0.5;
      std::vector<std::vector<vec3>> runs(2);
      const int m = std::max(2, int(std::ceil((b - a) / 7)));
      for (int k = 0; k < 2; k++) for (int q = 0; q <= m; q++) runs[size_t(k)].push_back(vec3(l.cableAt(lerp(a, b, double(q) / m), k ? -1 : 1) - c));
      put(buildHaulRope(dev, runs), c, 0);
    }
  }
  for (auto& l : lines_) {
    if (l.gondola) continue;
    for (int top = 0; top < 2; top++) {
      const dvec3 o = top ? l.top : l.bottom;
      ChairTerminalParams p;
      p.x = o.x; p.y = o.y; p.z = o.z; p.yaw = l.yaw + (top ? PI : 0); p.top = top != 0;
      p.side = float(l.cfg.side); p.ropeY = float(l.cfg.stationH);
      p.name = l.name;
      const auto station = part("station", {0.2f, 0.04f}, 4096);
      p.ownPod = !station;
      auto add = [&](const std::shared_ptr<Model>& q, const dvec3& at, double yaw) { if (q) terminals_.push_back({q, at, glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)), glm::length(glm::max(glm::abs(q->bmin), glm::abs(q->bmax)))}); };
      p.number = 1 + int(&l - lines_.data());
      // the boarding station: roof with its gates, the loading mat, the operator's cabin, benches and the piste map, the nets
      const auto roof = lane("cb_entrance", false), mat = lane("cb_mat", false), hut = lane("cb_cabin", false), seats = lane("cb_furniture", false), boards = lane("cb_signs", true), nets = lane("cb_approach", true);
      p.ownLanes = !(roof && mat && nets);
      add(buildChairTerminal(dev, world, fonts, p), o, p.yaw);
      add(station, o, p.yaw);
      add(hut, o, p.yaw);
      if (top || p.ownLanes) continue;
      for (const auto& m : {roof, mat, seats}) add(m, o, p.yaw);
      const double c = std::cos(p.yaw), q = std::sin(p.yaw);
      auto rise = [&](float x, float z) { return z < 15.5f ? 0.f : float(world.groundHeight(o.x + x * c + z * q, o.z - x * q + z * c) - o.y); };
      for (const auto& m : {nets, boards}) add(drape(dev, m, rise), o, p.yaw);
    }
  }
}

double Lifts::roomUnder(double x, double z, double ground) const {
  double room = 1e9;
  bool any = false;
  for (const LiftLine& l : lines_) {
    const double dx = x - l.B.x, dz = z - l.B.z, u = dx * l.dir.x + dz * l.dir.y, lat = std::fabs(dx * l.sideV.x + dz * l.sideV.y);
    if (lat > 24 || u < -30 || u > l.L + 30) continue;
    any = true;
    if (u < 48 || u > l.L - 48 || (l.hasMid && std::fabs(u - l.mid.u) < 48)) { if (lat < 20) return 0; continue; }
    for (const LiftLine::Tower& t : l.towers) if (std::hypot(x - t.x, z - t.z) < 5) return 0;
    if (lat > l.cfg.side + 5.5) continue;
    room = std::min(room, l.cableAt(u, 1).y - l.cfg.carH - (l.gondola ? 4.0 : 5.0) - ground);
  }
  return any ? room : std::nan("");   // (no lift here: a road, a car park, a chalet's plot, cleared like a lift's strip)
}

Lifts::Station Lifts::nearestStation(const dvec3& p) {
  Station best;
  for (auto& l : lines_) {
    double db = std::hypot(p.x - l.bottom.x, p.z - l.bottom.z);
    if (db < best.dist) best = {&l, true, false, db};
    // a chairlift also takes you back down from its top station; a gondola only goes up (Dec 25 2026, the user: "make it
    // so you cant take a gondola back down"): its summit station boards nobody
    double dt = l.gondola ? 1e30 : std::hypot(p.x - l.top.x, p.z - l.top.z);
    if (dt < best.dist) best = {&l, false, false, dt};
    if (l.hasMid) {
      double dm = std::hypot(p.x - l.mid.x, p.z - l.mid.z);
      if (dm < best.dist) best = {&l, true, true, dm};
    }
  }
  return best;
}

Seat Lifts::board(LiftLine& line, bool up, bool atMid, int pickIdx, int seat) {
  atMid = atMid && line.hasMid;
  if (pickIdx >= 0 && size_t(pickIdx) < line.s.size()) {
    if (mpTime_) { const double T = mpTime_(size_t(&line - lines_.data())); line.update(0, 1, &T); }
    ride_ = {&line, size_t(pickIdx), up, !atMid, seat};
    return seat >= 0 ? line.seatInto(size_t(pickIdx), seat) : line.seatFor(size_t(pickIdx));
  }
  const double target = boardTarget(line, up, atMid);
  LiftLine::Pick pk = line.pickCar(target);
  // bring that cabin to the boarding point: the whole loop moves on (or back) by the same time
  if (line.hasMid || line.hasDwell) {
    for (size_t i = 0; i < line.s.size(); i++) line.advance(i, pk.t);
    line.s[pk.idx] = std::fmod(target + 0.5, 2 * line.L);
  } else {
    const double L2 = 2 * line.L, delta = target + 0.5 - line.s[pk.idx];
    for (double& q : line.s) q = pmod(q + delta, L2);
  }
  line.update(0, 1);
  ride_ = {&line, pk.idx, up, !atMid, -1};
  return line.seatFor(pk.idx);
}

Lifts::RideState Lifts::updateRide() {
  RideState rs;
  if (!ride_.line) return rs;
  LiftLine& line = *ride_.line;
  double q = line.s[ride_.idx], L = line.L;
  rs.riding = true;
  rs.seat = ride_.seat >= 0 ? line.seatInto(ride_.idx, ride_.seat) : line.seatFor(ride_.idx);
  const double off = line.loopAt(line.gondola ? gondgeo::ALIGHT_Z : 3.2);   // (a chair: at the unloading line; a cabin: its doors open beside the platform)
  bool arrived = ride_.up ? q >= L - off + ride_.late * line.speedAt(q) : (q >= 2 * L - off || q < 1);
  if (!arrived) {
    if (line.hasMid) {
      if (!line.inStation(q)) ride_.clearOfStop = true;
      else if (ride_.clearOfStop) { rs.atStop = true; rs.stopName = line.mid.name; rs.exit = line.midExit; }
    }
    return rs;
  }
  rs.arrived = true;
  rs.exit = ride_.up ? line.exitUp : line.exitDown;
  ride_ = {};
  return rs;
}

bool Lifts::leaveAtStop(LiftExit& out) {
  if (!ride_.line || !ride_.line->hasMid || !ride_.line->inStation(ride_.line->s[ride_.idx])) return false;
  out = ride_.line->midExit;
  ride_ = {};
  return true;
}

void Lifts::skipRide() {
  if (!ride_.line || mpTime_) return;
  LiftLine& l = *ride_.line;
  const double L2 = 2 * l.L, end = (ride_.up ? l.L : L2) - l.loopAt(3.2) - 1.0, d = end - l.s[ride_.idx];
  if (d <= 0) return;
  const double t = l.travelTime(l.s[ride_.idx], d);
  for (size_t i = 0; i < l.s.size(); i++) l.advance(i, t);
  l.s[ride_.idx] = end;
  l.update(0, 1);
}

double Lifts::rideProgress() const {
  if (!ride_.line) return 0;
  double u = ride_.line->uOf(ride_.line->s[ride_.idx]) / ride_.line->L;
  return ride_.up ? u : 1 - u;
}

} // namespace sl
