#include "game/trains.h"
#include "game/people.h"
#include "core/log.h"
#include "engine/canvas2d.h"
#include "engine/mesh_kit.h"
#include "game/ui_widgets.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {

// express.js drawInfo(): the cabin's info screens: the trip (from, to, the stops between, where we are), the next
// stop, the speed. Both lines have them now
namespace {
struct Trip { std::string line; std::vector<std::string> stops; int pos = -1, kmh = 0; bool at = false, departed = false; std::string next; };
constexpr int TRIP_W = 1024, TRIP_H = 256;
// (painted beside the game: engine/live_picture.h)
std::vector<uint8_t> tripScreen(const FontSet& fonts, const Trip& T) {
  const float W = float(TRIP_W), H = float(TRIP_H);
  Canvas2D g(int(W), int(H), &fonts);
  g.scale(2, 2);
  const float w = 512, h = 128;
  const std::string F = "\"Barlow Condensed\"";
  g.fillStyle("#0f1729"); g.fillRect(0, 0, w, h);
  g.textBaseline("alphabetic");
  g.fillStyle("#9fb3e8"); g.font("600 19px " + F); g.textAlign("left");
  {
    // "LEGACY EXPRESS  ->  DEST": the arrow drawn (U+2192 is not in the font; the browser takes it from a fallback)
    const std::string a = uiw::upper(T.line) + "  ", b = "  " + uiw::upper(T.stops.back());
    g.fillText(a, 22, 25);
    const float ax = 22 + g.measureText(a), aw = 17;
    g.strokeStyle("#9fb3e8"); g.lineWidth(1.6f);
    g.beginPath(); g.moveTo(ax + 1, 19); g.lineTo(ax + aw - 1, 19); g.moveTo(ax + aw - 6, 14.5f); g.lineTo(ax + aw - 1, 19); g.lineTo(ax + aw - 6, 23.5f); g.stroke();
    g.fillText(b, ax + aw, 25);
  }
  g.textAlign("right"); g.fillStyle("#ffffff"); g.font("italic 700 24px " + F);
  g.fillText(std::to_string(T.kmh) + " km/h", w - 22, 27);
  g.textAlign("left"); g.fillStyle("#ffb02a"); g.font("600 17px " + F);
  g.fillText(T.at ? (T.departed ? "NOW" : "DEPARTING") : "NEXT STOP", 22, 54);
  g.fillStyle("#ffffff"); g.font("700 30px " + F);
  g.fillText(T.next, 110, 56);
  // the trip: a line with its stops, the part behind us dimmed
  const float x0 = 34, x1 = w - 34, y = 92, m = float(std::max<size_t>(1, T.stops.size() - 1));
  const float done = T.at ? float(T.pos) : float(T.pos) - 0.5f;
  g.lineWidth(5); g.strokeStyle("#33405f"); g.beginPath(); g.moveTo(x0, y); g.lineTo(x1, y); g.stroke();
  g.strokeStyle("#e2231a"); g.beginPath(); g.moveTo(x0, y); g.lineTo(x0 + ((x1 - x0) * std::max(0.f, done)) / m, y); g.stroke();
  for (size_t i = 0; i < T.stops.size(); i++) {
    const float x = x0 + ((x1 - x0) * float(i)) / m;
    const bool end = i == 0 || float(i) == m;
    g.fillStyle(float(i) <= done ? "#e2231a" : "#ffffff"); g.beginPath(); g.arc(x, y, end ? 7 : 5, 0, 7); g.fill();
    if (end) { g.fillStyle("#c9d4ee"); g.font("600 15px " + F); g.textAlign(i == 0 ? "left" : "right"); g.fillText(T.stops[i], i == 0 ? x - 6 : x + 6, y + 26); }
  }
  // (THREE.CanvasTexture: flipY)
  const auto& px = g.pixels();
  std::vector<uint8_t> flip(px.size());
  for (int yy = 0; yy < int(H); yy++) std::memcpy(&flip[size_t(yy) * size_t(W) * 4], &px[size_t(int(H) - 1 - yy) * size_t(W) * 4], size_t(W) * 4);
  return flip;
}
void setScreen(Material& M, gfx::Texture t) {
  M.baseTex = t; M.emissiveTex = t;
  M.baseColor = vec4(1); M.emissive = vec3(0.9f); M.emissiveNight = vec2(1, 0); M.roughness = 0.4f; M.metallic = 0;
}
// (the stations' names without the race's kind: / (Giant Slalom|Slalom|Super-G|Downhill)$/)
std::string stopName(std::string nm) {
  for (const char* suf : {" Giant Slalom", " Slalom", " Super-G", " Downhill"}) {
    const size_t l = std::strlen(suf);
    if (nm.size() >= l && nm.compare(nm.size() - l, l, suf) == 0) { nm.erase(nm.size() - l); break; }
  }
  return nm;
}
// how far a standing train's doors are open: a second after it stopped they slide open, three and a half before it leaves
// they are shut again
// (Dec 29 2026: by the timetable's own time, which online is the server's: where the game stuttered the doors were still
// open at 126 km/h; and rolling they are shut, whatever happened)
constexpr double DOORS_SHUT = 3.5;   // (s before it leaves they begin to close)
double doorsNow(double doors, bool stood, bool stays, double dt) { return std::clamp(doors + std::clamp((stood && stays ? 1.0 : 0.0) - doors, -dt / 1.7, dt / 1.5), 0.0, 1.0); }
// (the side of a car its platform is on: the Wolkenspitzbahn's stations have one, beside the track on their side; the
// Express stops between two, always at the one outside its own track)
int platformSide(const glm::dmat4& M, const Line& line, const Transport::Station* s) {
  const Line::P p = line.at(s ? s->s : line.nearest(M[3][0], M[3][2], 14).s);
  const double off = s ? 3.0 * s->side : 0;
  const double x = (glm::inverse(M) * glm::dvec4(p.x - p.dz * off, M[3][1], p.z + p.dx * off, 1)).x;
  return (s ? x >= 0 : x < 0) ? 1 : -1;
}
} // namespace

void Express::drawInfo(gfx::Device& dev, const FontSet& fonts) {
  Model* cm = models_.rail.coach.infoX.get();
  if (!ride_.on || !cm) return;
  const Train& T = trains_[size_t(ride_.train)];
  const State& st = T.st;
  const auto& S = t_.express.stations;
  const int n = int(S.size());
  const int nextK = !ride_.departed ? ride_.from : st.at >= 0 ? st.at : st.next;
  Trip q;
  q.line = t_.express.name; q.kmh = int(std::floor(st.speed * 3.6 / 5 + 0.5)) * 5; q.at = st.at >= 0; q.departed = ride_.departed;
  for (int k = ride_.from;; k = (k + T.dir + n) % n) {
    if (k == nextK && q.pos < 0) q.pos = int(q.stops.size());
    q.stops.push_back(stopName(S[size_t(k)].name));
    if (k == ride_.to || int(q.stops.size()) > n) break;
  }
  q.next = nextK >= 0 && nextK < n ? stopName(S[size_t(nextK)].name) : std::string();
  const std::string key = q.next + "|" + q.stops.back() + "|" + std::to_string(q.kmh) + "|" + std::to_string(st.at) + "|" + (ride_.departed ? "1" : "0");
  if (info_.show(dev, key, TRIP_W, TRIP_H, [&fonts, q] { return tripScreen(fonts, q); })) setScreen(cm->materials[0], info_.texture());
}

void Railway::drawInfo(gfx::Device& dev, const FontSet& fonts) {
  Model* cm = models_.rail.coach.info.get();
  if (!ride_.on || !cm || ride_.from < 0 || ride_.dest < 0) return;
  const State& st = trains_[size_t(ride_.train)].st;
  const auto& S = t_.rail.stations;
  const int step = ride_.dest >= ride_.from ? 1 : -1;
  Trip q;
  q.line = t_.rail.name; q.kmh = int(std::floor(st.speed * 3.6 / 5 + 0.5)) * 5; q.at = st.at >= 0; q.departed = ride_.departed;
  for (int k = ride_.from;; k += step) {
    if (q.pos < 0 && (st.at >= 0 ? k == st.at : step > 0 ? S[size_t(k)].s > st.s + 1 : S[size_t(k)].s < st.s - 1)) q.pos = int(q.stops.size());
    q.stops.push_back(S[size_t(k)].name);
    if (k == ride_.dest) break;
  }
  if (q.pos < 0) q.pos = int(q.stops.size()) - 1;
  q.next = q.stops[size_t(q.pos)];
  const std::string key = q.next + "|" + q.stops.back() + "|" + std::to_string(q.kmh) + "|" + std::to_string(st.at) + "|" + (ride_.departed ? "1" : "0");
  if (info_.show(dev, key, TRIP_W, TRIP_H, [&fonts, q] { return tripScreen(fonts, q); })) setScreen(cm->materials[0], info_.texture());
}


namespace {
glm::dmat4 between(const dvec3& a, const dvec3& b) {   // a car between its bogies: +z toward a (the front)
  dvec3 m = (a + b) * 0.5;
  double yaw = std::atan2(a.x - b.x, a.z - b.z), pitch = std::atan2(b.y - a.y, std::hypot(a.x - b.x, a.z - b.z));
  return glm::translate(glm::dmat4(1), m) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), pitch, dvec3(1, 0, 0));
}
} // namespace

// ================================================================ the Wolkenspitzbahn
void Railway::init() {
  if (!t_.rail.ok) return;
  if (models_.rail.coach.ok()) {   // (the carriage's own cushions: how high everybody sits)
    const float y = float(t_.rail.car.floor + TRAIN_SEAT);
    // (and a hand's breadth in from the wall: elbows and boots went through it, 19 cm from the middle of the window seats)
    auto in = [](float x) { const float a = std::fabs(x); return std::copysign(a > 0.8f ? a - 0.08f : a - 0.045f, x); };
    for (vec4& q : t_.rail.seats) { q.y = y; q.x = in(q.x); }
    t_.rail.seat.y = y; t_.rail.seat.x = in(t_.rail.seat.x);
  }
  ncars_ = 2 * t_.rail.units;
  trains_ = {{0.0, {}}, {0.5, {}}};
  t_now_ = t_.rail.cycle * 0.62;
  update(0, false, dvec3(0));
  SL_INFO("railway: %s, %zu trains of %d cars, cycle %.0f s (trip %.0f s)", t_.rail.name.c_str(), trains_.size(), ncars_, t_.rail.cycle, t_.rail.trip);
}

// (Dec 30 2026, the user: "the train kinda lags back") From one point of the grid to the next a train gains or loses speed
// evenly, it does not run through it at one pace: x = how much of the time has gone, v0 and v1 the speeds at its ends.
static double evenly(double x, double v0, double v1) { return v0 + v1 > 1e-6 ? x * (2 * v0 + (v1 - v0) * x) / (v0 + v1) : x; }
// ... and it stands exactly at its platform while the timetable starts at the grid's next point: the up to one metre in
// between goes over the first (and the last) seconds, not in one frame
constexpr double EASE = 10;
static double smooth01(double x) { x = clamp(x, 0, 1); return x * x * (3 - 2 * x); }

double Railway::tripS(double t, bool raw) const {
  const auto& R = t_.rail;
  const double STEP = R.line.step;
  if (raw && t <= 0) return R.i0 * STEP;
  if (raw && t >= R.T[size_t(R.i1)]) return R.i1 * STEP;
  if (t <= 0) return R.tripS0;
  if (t >= R.T[size_t(R.i1)]) return R.tripS1;
  const double ends = raw ? 0 : (R.tripS0 - R.i0 * STEP) * (1 - smooth01(t / EASE)) + (R.tripS1 - R.i1 * STEP) * (1 - smooth01((R.T[size_t(R.i1)] - t) / EASE));
  int lo = R.i0, hi = R.i1;
  while (hi - lo > 1) { int m = (lo + hi) >> 1; if (R.T[size_t(m)] <= t) lo = m; else hi = m; }
  double span = R.T[size_t(hi)] - R.T[size_t(lo)];
  for (auto& st : R.stops) if (st.second == lo) {   // the step that holds a halt's dwell: stand, then roll on
    double travel = STEP / std::max((R.V[size_t(hi)] + R.V[size_t(lo)]) / 2.0, 0.25);
    const double x = clamp((t - R.T[size_t(lo)] - (span - travel)) / travel, 0, 1);
    return (lo + (raw ? x : evenly(x, R.V[size_t(lo)], R.V[size_t(hi)]))) * STEP + ends;
  }
  const double x = span > 0 ? (t - R.T[size_t(lo)]) / span : 0;
  return (lo + (raw ? x : evenly(x, R.V[size_t(lo)], R.V[size_t(hi)]))) * STEP + ends;
}
void Railway::smoothCheck() const {
  if (!t_.rail.ok) return;
  double worst = 0, at = 0, jerk = 0, jat = 0; State a = trainState(0, 0);
  int over = 0;
  for (double t = 1 / 60.0; t < t_.rail.cycle; t += 1 / 60.0) {
    const State b = trainState(t, 0);
    const double off = std::fabs(std::fabs(b.s - a.s) - (a.speed + b.speed) / 120), dv = std::fabs(b.speed - a.speed) * 60;
    if (off > 0.03) over++;
    if (off > worst) { worst = off; at = t; }
    if (dv > jerk) { jerk = dv; jat = t; }
    a = b;
  }
  SL_INFO("[smooth] mountain train: a frame's way off its speed by up to %.2f cm (at %.1f s, %s), %d frames over 3 cm; speed changes by up to %.1f m/s2 (at %.1f s)", worst * 100, at, trainState(at, 0).leg.c_str(), over, jerk, jat);
}
double Railway::speedAt(double s) const { int i = int(std::lround(clamp(s / t_.rail.line.step, 0, t_.rail.line.n - 1))); return t_.rail.V[size_t(i)]; }

// railroute.js trainState: up trip, dwell at the top, down trip, dwell at the bottom; the halts' dwells in the trips
Railway::State Railway::trainState(double t, double phase) const {
  const auto& R = t_.rail;
  State o;
  double T = R.trip, C = R.cycle;
  double u = std::fmod(std::fmod(t / C + phase, 1.0) + 1.0, 1.0) * C;
  if (u < T) { o.s = tripS(u); o.dir = 1; o.leg = "up"; }
  else if (u < T + R.dwellEnd) { o.s = R.tripS1; o.dir = 0; o.leg = "top"; }
  else if (u < 2 * T + R.dwellEnd) { o.s = tripS(2 * T + R.dwellEnd - u); o.dir = -1; o.leg = "down"; }
  else { o.s = R.tripS0; o.dir = 0; o.leg = "bottom"; }
  const double grid = o.dir > 0 ? tripS(u, true) : o.dir < 0 ? tripS(2 * T + R.dwellEnd - u, true) : o.s, slow = o.dir ? speedAt(grid) : 0;
  for (size_t i = 0; i < R.stations.size(); i++) if (std::fabs(grid - R.stations[i].s) < 1.5 && slow < 0.5) o.at = int(i);
  if (o.dir) {   // (its speed as it runs: between the grid's points too)
    const double q = clamp(o.s / R.line.step, 0, double(R.line.n) - 1.001); const size_t a = size_t(q);
    o.speed = R.V[a] + (R.V[a + 1] - R.V[a]) * (q - double(a));
    if (o.at >= 0 && std::fabs(tripS(o.dir > 0 ? u + 0.05 : 2 * T + R.dwellEnd - u - 0.05) - o.s) < 1e-6) o.speed = 0;   // (stands at a halt)
  }
  return o;
}
double Railway::haltArrival(const std::string& id) const {
  for (auto& st : t_.rail.stops) if (st.first == id) return t_.rail.T[size_t(st.second + 1)] - t_.rail.dwellMid;
  return -1;
}
double Railway::boardingU(int st, int dir) const {
  const auto& R = t_.rail;
  double T = R.trip;
  if (st == 0) return R.cycle - 20;
  if (st == int(R.stations.size()) - 1) return T + R.dwellEnd - 20;
  double tA = haltArrival(R.stations[size_t(st)].id);
  return dir > 0 ? tA + R.dwellMid * 0.3 : 2 * T + R.dwellEnd - tA - R.dwellMid * 0.7;
}
bool Railway::windowAt(const std::string& id, bool up, double& u0, double& dur) const {
  if (!t_.rail.ok) return false;
  int want = -1;
  for (size_t i = 0; i < t_.rail.stations.size(); i++) if (t_.rail.stations[i].id == id) want = int(i);
  if (want < 0) return false;
  const double C = t_.rail.cycle, step = 0.25;
  auto inW = [&](double u) {
    const State st = trainState(u, 0);
    return st.at == want && (up ? st.leg == "up" || st.leg == "bottom" : st.leg == "down" || st.leg == "top");
  };
  const int n = int(std::ceil(C / step));
  for (int i = 0; i < n; i++) {
    const double u = i * step;
    if (inW(u) && !inW(u - step)) {
      double d = 0;
      while (d < C && inW(u + d + step)) d += step;
      u0 = u; dur = d + step;
      return true;
    }
  }
  return false;
}
dvec3 Railway::trackPoint(double s, bool loop) const {
  Line::P p = t_.rail.line.at(s);
  double off = loop ? t_.loopOffset(s) : 0;
  return dvec3(p.x - p.dz * off, p.y, p.z + p.dx * off);
}

void Railway::update(double dt, bool fast, const dvec3&) {
  if (trains_.empty()) return;
  double scale = ride_.on && fast ? 6 : 1;
  if (!mpTime && ride_.on && !ride_.departed && settled && scale < 4) { double left = 0; nextTrain(ride_.from, ride_.up, left); if (left > 6) scale = 4; }   // (single player: it does not keep you waiting)
  if (mpTime) t_now_ = std::fmod(mpTime(), t_.rail.cycle * 1000);   // (multiplayer: the shared timeline)
  else t_now_ = std::fmod(t_now_ + dt * scale, t_.rail.cycle * 1000);
  const double el = mpTime && seen_ >= 0 ? std::clamp(t_now_ - seen_, 0.0, 10.0) : dt * scale;
  seen_ = mpTime ? t_now_ : -1;
  for (size_t k = 0; k < trains_.size(); k++) {
    auto& tr = trains_[k];
    int was = tr.st.at;
    tr.st = trainState(t_now_, tr.phase);
    if (tr.st.at >= 0) tr.stop = tr.st.at;
    tr.doors = doorsNow(tr.doors, tr.st.at >= 0 && trainState(t_now_ - 1.0, tr.phase).at == tr.st.at, trainState(t_now_ + DOORS_SHUT, tr.phase).at == tr.st.at, el);
    if (tr.st.at < 0) tr.doors = 0;
    if (was >= 0 && tr.st.at < 0 && dt > 0) { glm::dmat4 M; carMatrix(int(k), 0, M); departures.push_back(dvec3(M[3])); }   // (Phase 7: the horn)
  }
  if (ride_.on && trains_[size_t(ride_.train)].st.at != ride_.from) ride_.departed = true;
}

void Railway::carMatrix(int train, int k, glm::dmat4& M) const {
  const auto& C = t_.rail.car;
  const State& st = trains_[size_t(train)].st;
  bool onLoop = st.dir < 0 && st.s > t_.rail.loop.s0 && st.s < t_.rail.loop.s1;
  double pitch = C.len + C.gap, sc = st.s + ((ncars_ - 1) / 2.0 - k) * pitch;
  bool flip = k % 2 == 1;
  double sF = sc + (flip ? -C.bogie : C.bogie), sB = sc - (flip ? -C.bogie : C.bogie);
  M = between(trackPoint(sF, onLoop), trackPoint(sB, onLoop));
}

// (railway.js seatAt / seatWorldAt) seat n: the cars' seats in turn, in that car's frame as it is drawn now
static bool carSeat(const Transport& T, const glm::dmat4& M, int k, dvec3& pos, double& yaw) {
  const auto& R = T.rail;
  const dvec3 sl = R.seats.empty() ? dvec3(R.seat) : dvec3(R.seats[size_t(k)]);
  const double sy = R.seats.empty() ? R.seatYaw : double(R.seats[size_t(k)].w);
  pos = dvec3(M * glm::dvec4(sl, 1));
  const dvec3 f = dvec3(M * glm::dvec4(std::sin(sy), 0, std::cos(sy), 0));
  yaw = std::atan2(f.x, f.z);
  return true;
}
bool Railway::seatWorld(int train, int n, dvec3& pos, double& yaw) const {
  if (train < 0 || train >= int(trains_.size()) || n < 0) return false;
  const int per = t_.rail.seats.empty() ? 48 : int(t_.rail.seats.size()), car = n / per;
  if (car >= ncars_) return false;
  glm::dmat4 M;
  carMatrix(train, car, M);
  return carSeat(t_, M, t_.rail.seats.empty() ? 0 : n % per, pos, yaw);
}
bool Express::seatWorld(const std::string& id, int n, dvec3& pos, double& yaw) const {
  if (id.size() < 10 || id.compare(0, 8, "express-") != 0 || n < 0) return false;
  const int dir = id[8] == 'e' ? 1 : -1, want = std::atoi(id.c_str() + 9);
  int k = -1;
  for (int i = 0, m = 0; i < int(trains_.size()); i++) if (trains_[size_t(i)].dir == dir && m++ == want) { k = i; break; }
  if (k < 0) return false;
  const int per = t_.rail.seats.empty() ? 48 : int(t_.rail.seats.size()), car = n / per;
  if (car >= 4) return false;
  glm::dmat4 M;
  carMatrix(k, car, M);
  return carSeat(t_, M, t_.rail.seats.empty() ? 0 : n % per, pos, yaw);
}

static double pmod(double a, double m) { return std::fmod(std::fmod(a, m) + m, m); }
// the seat to ask the server for in car `car`: the usual window seat, or, with others aboard, the free one closest to them
static int seatBeside(const Transport::RailData& R, int car, std::vector<int> taken, int after, double door) {
  for (; after > 0; after--) { const int k = seatBeside(R, car, taken, 0, door); if (k < 0) break; taken.push_back(k); }
  const int per = int(R.seats.size());
  if (!per) return car * 48;
  std::vector<char> used(size_t(per), 0);
  std::vector<dvec3> friends;
  std::vector<char> sat(size_t(per), 0);   // (a passenger drawn there)
  if (!R.passengers.empty()) for (const auto& q : R.passengers[size_t(car) % R.passengers.size()]) if (q.seat >= 0 && q.seat < per) sat[size_t(q.seat)] = 1;
  for (int n : taken) if (n / per == car) { used[size_t(n % per)] = 1; friends.push_back(dvec3(R.seats[size_t(n % per)])); }
  int best = -1;
  double bd = 1e18;
  for (int k = 0; k < per; k++) {
    if (used[size_t(k)]) continue;
    const dvec3 p(R.seats[size_t(k)]);
    double d = (door < 1e8 ? 0.12 * std::fabs(p.z - door) : 0.05 * glm::length(p - dvec3(R.seat))) + (sat[size_t(k)] ? 2.5 : 0), n = friends.empty() ? 0 : 1e9;
    for (const dvec3& f : friends) n = std::min(n, glm::length(p - f));
    d += n + (std::fabs(p.x) < 0.8 ? 0.3 : 0);   // (the first takes the window, the next one sits down beside them: nobody climbs over anyone)
    if (d < bd) { bd = d; best = k; }
  }
  return best < 0 ? -1 : car * per + best;
}
int Railway::pickSeat(int after) const { return ride_.on ? seatBeside(t_.rail, ride_.car, taken, after, ride_.door) : -1; }
int Express::pickSeat(int after) const { return ride_.on ? seatBeside(t_.rail, ride_.car, taken, after, ride_.door) : -1; }

// (the doorways of a whole train on the platform's side: car * 2 + 0 / 1, the nearest to p)
template <class CarM> static int nearestDoor(const dvec3& p, int car0, int car1, const CarM& carM, double* dist) {
  int best = -1;
  double bd = 1e18;
  for (int c = car0; c < car1; c++) {
    glm::dmat4 M;
    carM(c, M);
    const dvec3 q = dvec3(glm::inverse(M) * glm::dvec4(p, 1));
    for (int k = 0; k < 2; k++) {
      const double d = std::hypot(std::max(0.0, std::fabs(q.x) - 1.3), q.z - TRAIN_DOORS[k]);
      if (d < bd) { bd = d; best = c * 2 + k; }
    }
  }
  if (dist) *dist = bd;
  return best;
}
int Railway::doorNear(const dvec3& p, double* dist) const {
  return ride_.on ? nearestDoor(p, 0, ncars_, [&](int c, glm::dmat4& M) { carMatrix(ride_.train, c, M); }, dist) : -1;
}
int Express::doorNear(const dvec3& p, double* dist) const {
  return ride_.on ? nearestDoor(p, 0, 4, [&](int c, glm::dmat4& M) { carMatrix(ride_.train, c, M); }, dist) : -1;
}
// how long the doors of a standing train stay as they are (20 s: or longer)
double Railway::stays(int k) const {
  const Train& tr = trains_[size_t(k)];
  auto there = [&](double t) { return trainState(t_now_ + DOORS_SHUT + t, tr.phase).at == tr.st.at; };
  if (tr.st.at < 0 || !there(0)) return 0;
  double a = 0, b = 20;
  if (there(b)) return b;
  while (b - a > 0.05) { const double m = (a + b) / 2; (there(m) ? a : b) = m; }
  return a;
}
double Express::stays(int k) const { const State& st = trains_[size_t(k)].st; return st.at >= 0 ? std::max(0.0, st.left - DOORS_SHUT) : 0; }
// (Dec 30 2026: walk up to an open door and you get on: the way from p into that doorway; side: the car's side they open on)
template <class CarM, class Side> static dvec2 intoDoor(const dvec3& p, int cars, double r, const CarM& carM, const Side& side) {
  double d = 1e9;
  const int k = nearestDoor(p, 0, cars, carM, &d);
  if (k < 0 || d > r) return dvec2(0);
  glm::dmat4 M;
  carM(k / 2, M);
  const dvec3 q = dvec3(glm::inverse(M) * glm::dvec4(p, 1));
  if (std::fabs(q.y) > 2.6 || q.x * side(M) < 1.2) return dvec2(0);
  const dvec3 a = dvec3(M * glm::dvec4(0, q.y, TRAIN_DOORS[k % 2], 1));
  return {a.x - p.x, a.z - p.z};
}
dvec2 Railway::openDoor(int st, const dvec3& p, double r) const {
  for (size_t i = 0; i < trains_.size(); i++)
    if (trains_[i].st.at == st && trains_[i].doors > DOORS_WIDE && stays(int(i)) > DOORS_LAST)
      if (const dvec2 d = intoDoor(p, ncars_, r, [&](int c, glm::dmat4& M) { carMatrix(int(i), c, M); }, [&](const glm::dmat4& M) { return platformSide(M, t_.rail.line, &t_.rail.stations[size_t(st)]); }); glm::length(d) > 0.1) return d;
  return dvec2(0);
}
dvec2 Express::openDoor(int st, const dvec3& p, double r) const {
  for (size_t i = 0; i < trains_.size(); i++)
    if (trains_[i].st.at == st && trains_[i].doors > DOORS_WIDE && stays(int(i)) > DOORS_LAST)
      if (const dvec2 d = intoDoor(p, 4, r, [&](int c, glm::dmat4& M) { carMatrix(int(i), c, M); }, [&](const glm::dmat4& M) { return platformSide(M, t_.express.line, nullptr); }); glm::length(d) > 0.1) return d;
  return dvec2(0);
}
dvec2 Railway::edge(int st, const dvec3& p) const {
  const Line::Near n = t_.rail.line.nearest(p.x, p.z, 8);
  if (st < 0 || n.d > 3.7 || n.d < 1.5 || std::fabs(n.s - t_.rail.stations[size_t(st)].s) > 34) return dvec2(0);
  const Line::P q = t_.rail.line.at(n.s);
  return {q.x - p.x, q.z - p.z};
}
dvec2 Express::edge(int st, const dvec3& p) const {
  const Line::Near n = t_.express.line.nearest(p.x, p.z, 12);
  if (st < 0 || n.d > 7.3 || n.d < 3.5 || std::fabs(std::remainder(n.s - t_.express.stations[size_t(st)].s, t_.express.line.length)) > 60) return dvec2(0);
  const Line::P q = t_.express.line.at(n.s);
  return {q.x - p.x, q.z - p.z};
}
// (friends getting on together go into the same carriage, each by its door nearest to them)
void Railway::byDoor(const dvec3& p, const std::vector<dvec3>& with) {
  if (!ride_.on) return;
  int d = doorNear(p);
  if (!with.empty()) { const int c = doorNear(with[0]) / 2; d = nearestDoor(p, c, c + 1, [&](int k, glm::dmat4& M) { carMatrix(ride_.train, k, M); }, nullptr); }
  if (d < 0) return;
  ride_.car = d / 2; ride_.door = TRAIN_DOORS[d % 2];
  if (const int s = seatBeside(t_.rail, ride_.car, taken, int(with.size()), ride_.door); s >= 0 && !t_.rail.seats.empty()) ride_.seat = s % int(t_.rail.seats.size());
}
void Express::byDoor(const dvec3& p, const std::vector<dvec3>& with) {
  if (!ride_.on) return;
  int d = doorNear(p);
  if (!with.empty()) { const int c = doorNear(with[0]) / 2; d = nearestDoor(p, c, c + 1, [&](int k, glm::dmat4& M) { carMatrix(ride_.train, k, M); }, nullptr); }
  if (d < 0) return;
  ride_.car = d / 2; ride_.door = TRAIN_DOORS[d % 2];
  if (const int s = seatBeside(t_.rail, ride_.car, taken, int(with.size()), ride_.door); s >= 0 && !t_.rail.seats.empty()) seat_ = s % int(t_.rail.seats.size());
}
bool Railway::doorsOpen(int st, bool up) const {
  const int nst = int(t_.rail.stations.size()), dir = up ? 1 : -1;
  for (size_t k = 0; k < trains_.size(); k++)
    if (const auto& tr = trains_[k]; tr.st.at == st && tr.doors > DOORS_WIDE && (tr.st.dir == dir || st == 0 || st == nst - 1) && stays(int(k)) > DOORS_LAST) return true;
  return false;
}
bool Express::doorsOpen(int from, int to) const {
  const int dir = rideTime(from, to, 1) <= rideTime(from, to, -1) ? 1 : -1;
  for (size_t k = 0; k < trains_.size(); k++)
    if (const auto& tr = trains_[k]; tr.dir == dir && tr.st.at == from && tr.doors > DOORS_WIDE && stays(int(k)) > DOORS_LAST) return true;
  return false;
}
void Railway::bringIn(int st, bool up, double in) {
  if (mpTime || trains_.empty()) return;
  double left = 0;
  const double next = nextTrain(st, up, left);
  if (next < 0 || (next == 0 && left > 12) || (next > 0 && next <= in)) return;
  const int nst = int(t_.rail.stations.size());
  if (st == 0) up = true;
  if (st == nst - 1) up = false;
  double u0 = 0, dur = 0;
  if (!windowAt(t_.rail.stations[size_t(st)].id, up, u0, dur)) return;
  const double C = t_.rail.cycle;
  double best = 1e18;
  for (const auto& tr : trains_) best = std::min(best, pmod(u0 - in - pmod(t_now_ / C + tr.phase, 1.0) * C, C));   // (the soonest one that is not there yet)
  t_now_ += best;
  for (auto& tr : trains_) { tr.st = trainState(t_now_, tr.phase); tr.doors = tr.st.at >= 0 ? 1 : 0; if (tr.st.at >= 0) tr.stop = tr.st.at; }
}
void Express::bringIn(int from, int to, double in) {
  if (mpTime || trains_.empty()) return;
  double left = 0;
  const double next = nextTrain(from, to, left);
  if (next < 0 || (next == 0 && left > 12) || (next > 0 && next <= in)) return;
  const int dir = rideTime(from, to, 1) <= rideTime(from, to, -1) ? 1 : -1;
  const Way& w = way(dir);
  for (const Seg& g : w.segs) {
    if (!g.dwell || g.st != from) continue;
    double best = 1e18;
    for (size_t k = 0; k < trains_.size(); k++) if (trains_[k].dir == dir) best = std::min(best, pmod(g.t0 - in - u(int(k)), w.loop));
    if (best < 1e17) { off_[dir > 0 ? 0 : 1] += best; update(0, false, dvec3(0)); }
    return;
  }
}
void Railway::setRideSeat(int n) {
  const int per = std::max(1, int(t_.rail.seats.size()));
  if (!ride_.on || n < 0 || n / per >= ncars_ || t_.rail.seats.empty()) return;
  ride_.car = n / per; ride_.seat = n % per;
}
void Express::setRideSeat(int n) {
  const int per = std::max(1, int(t_.rail.seats.size()));
  if (!ride_.on || n < 0 || n / per >= 4) return;
  ride_.car = n / per; seat_ = n % per;
}
double Railway::nextTrain(int st, bool up, double& left) const {
  left = 0;
  if (st < 0 || trains_.empty()) return -1;
  if (st == 0) up = true;
  if (st == int(t_.rail.stations.size()) - 1) up = false;
  const std::array<double, 4>* w = nullptr;
  for (const auto& q : windows_) if (int(q[0]) == st && (q[1] > 0) == up) w = &q;
  if (!w) {
    double u0 = 0, dur = 0;
    if (!windowAt(t_.rail.stations[size_t(st)].id, up, u0, dur)) return -1;
    windows_.push_back({double(st), up ? 1.0 : -1.0, u0, dur});
    w = &windows_.back();
  }
  const double C = t_.rail.cycle;
  double best = 1e18;
  for (const auto& tr : trains_) {
    const double u = pmod(t_now_ / C + tr.phase, 1.0) * C, in = pmod(u - (*w)[2], C);
    if (in < (*w)[3]) { left = std::max(left, (*w)[3] - in); best = 0; } else best = std::min(best, C - in);
  }
  return best;
}
double Express::nextTrain(int from, int to, double& left) const {
  left = 0;
  if (trains_.empty() || from == to || from < 0 || to < 0) return -1;
  const int dir = rideTime(from, to, 1) <= rideTime(from, to, -1) ? 1 : -1;
  const Way& w = way(dir);
  double best = 1e18;
  for (const Seg& g : w.segs) {
    if (!g.dwell || g.st != from) continue;
    for (size_t k = 0; k < trains_.size(); k++) {
      if (trains_[k].dir != dir) continue;
      const double in = pmod(u(int(k)) - g.t0, w.loop);
      if (in < g.dur) { left = std::max(left, g.dur - in); best = 0; } else best = std::min(best, w.loop - in);
    }
    break;
  }
  return best > 1e17 ? -1 : best;
}

int Railway::stationNear(const dvec3& p) const {
  if (ride_.on) return -1;
  for (size_t i = 0; i < t_.rail.stations.size(); i++) {
    const auto& st = t_.rail.stations[i];
    if (st.hasBoard && std::hypot(p.x - st.board.x, p.z - st.board.y) <= 9) return int(i);
    if (st.underground) continue;
    // (Dec 29 2026: anywhere on its platform, every carriage has its doors)
    const Line::Near nn = t_.rail.line.nearest(p.x, p.z, 10);
    if (nn.d <= 6.2 && nn.d >= 1.5 && nn.s > st.s - 36 && nn.s < st.s + 36 && std::fabs(t_.rail.line.at(nn.s).y - p.y) < 3) return int(i);
  }
  return -1;
}
std::string Railway::label(int st, bool down) const {
  const auto& S = t_.rail.stations;
  if (st == 0) return "Ride the " + t_.rail.name + " to " + S.back().name;
  if (st == int(S.size()) - 1) return "Ride the " + t_.rail.name + " down to Legacy Village";
  return S[size_t(st)].name + " - " + t_.rail.name + (down ? " down to Legacy Village" : " up to " + S.back().name);
}

// board: the timetable jumps so train 0 stands at the platform with its doors open; a window seat in its leading car
bool Railway::trainReady(int st, bool up) const {
  if (!mpTime) return true;
  int nst = int(t_.rail.stations.size());
  if (st == 0) up = true;
  if (st == nst - 1) up = false;
  int dir = up ? 1 : -1;
  for (const auto& tr : trains_) if (tr.st.at == st && (tr.st.dir == dir || st == 0 || st == nst - 1)) return true;
  return false;
}

bool Railway::board(int st, bool up) {
  if (trains_.empty() || st < 0) return false;
  int nst = int(t_.rail.stations.size());
  if (st == 0) up = true;
  if (st == nst - 1) up = false;
  int dir = up ? 1 : -1;
  int train = 0;
  bool there = false;
  for (const auto& tr : trains_) there = there || (tr.st.at == st && tr.doors > 0.2 && (tr.st.dir == dir || st == 0 || st == nst - 1));
  if (mpTime || there) {
    // multiplayer (transit.js): nobody brings or holds a train: the one standing at this platform, going your way
    train = -1;
    for (size_t k = 0; k < trains_.size(); k++)
      if (trains_[k].st.at == st && (trains_[k].st.dir == dir || st == 0 || st == nst - 1)) train = int(k);
    if (train < 0) return false;
  } else {
    double want = boardingU(st, dir), C = t_.rail.cycle;
    double u = std::fmod(std::fmod(t_now_ / C + trains_[0].phase, 1.0) + 1.0, 1.0) * C;
    t_now_ += want - u;
    for (auto& tr : trains_) tr.st = trainState(t_now_, tr.phase);
  }
  ride_ = Ride{};
  resetChase();
  ride_.on = true; ride_.train = train; ride_.car = up ? 0 : ncars_ - 1; ride_.up = up; ride_.from = st; ride_.dest = up ? nst - 1 : 0;
  return true;
}

namespace { constexpr double OFF_AGAIN = 7; }   // (s: enough to walk to the door before it leaves)
TrainRide Railway::ride() const {
  TrainRide r;
  if (!ride_.on) return r;
  r.on = true;
  glm::dmat4 M;
  carMatrix(ride_.train, ride_.car, M);
  const auto& R = t_.rail;
  const bool given = ride_.seat >= 0 && size_t(ride_.seat) < R.seats.size();   // (multiplayer: the server's seat)
  const dvec3 seatL = given ? dvec3(R.seats[size_t(ride_.seat)]) : dvec3(R.seat);
  const double seatYaw = given ? double(R.seats[size_t(ride_.seat)].w) : R.seatYaw;
  r.seat = dvec3(M * glm::dvec4(seatL, 1));
  r.car = M; r.seatLocal = seatL; r.seatYaw = seatYaw; r.doorZ = ride_.door;
  dvec3 f = dvec3(M * glm::dvec4(std::sin(seatYaw), 0, std::cos(seatYaw), 0));
  r.fwd = glm::normalize(dvec3(f.x, 0, f.z) + dvec3(1e-9));
  const State& st = trains_[size_t(ride_.train)].st;
  r.speed = st.speed;
  r.trainPos = dvec3(M[3]); r.trainYaw = std::atan2(M[2][0], M[2][2]);
  if (const int near = st.at >= 0 ? st.at : ride_.dest; near >= 0) {
    r.doorSide = platformSide(M, t_.rail.line, &t_.rail.stations[size_t(near)]);
    r.deck = t_.rail.stations[size_t(near)].underground ? 0.06 : Transport::PLATFORM_TOP;
  }
  r.doors = trains_[size_t(ride_.train)].doors; r.stays = stays(ride_.train);
  r.outdoors = st.at >= 0 && (st.at == 0 || R.stations[size_t(st.at)].halt);   // (the top station lies in the rock: out on its terrace)
  if (ride_.departed && st.at == ride_.dest && st.speed < 0.05) {   // (it stands: still rolling in you were put out at once, without the way through the door)
    const auto& s = R.stations[size_t(ride_.dest)];
    r.arrived = true; r.exit = s.hasExit ? s.exit : dvec3(s.board.x, s.board.y, 0);
    r.hint = s.name + " - arrived";
    return r;
  }
  std::string next = ride_.up ? R.stations.back().name : "Legacy Village";
  if (ride_.up) { for (auto& s : R.stations) if (s.s > st.s + 1) { next = s.name; break; } }
  else for (int i = int(R.stations.size()) - 1; i >= 0; i--) if (R.stations[size_t(i)].s < st.s - 1) { next = R.stations[size_t(i)].name; break; }
  if (ride_.departed && st.at >= 0 && st.speed < 0.05 && R.stations[size_t(st.at)].halt && !ride_.exitSent) { r.atStop = true; r.stop = R.stations[size_t(st.at)].name; }
  char b[200];
  const bool way = r.atStop;
  // (Dec 29 2026) online it keeps to the timetable everyone shares, up to two minutes: until it leaves you can still get off again
  if (!ride_.departed && mpTime && st.at >= 0 && !ride_.exitSent) { double left = 0; nextTrain(ride_.from, ride_.up, left); r.atStop = left > OFF_AGAIN; }
  if (way) {
    const int left = int(std::ceil(r.stays));
    const std::string yours = R.stations[size_t(ride_.dest)].name;
    if (left > 0) std::snprintf(b, sizeof b, "Waiting at %s, goes on in %d s - not the last stop, yours is %s", r.stop.c_str(), left, yours.c_str());
    else std::snprintf(b, sizeof b, "Waiting at %s, goes on now - not the last stop, yours is %s", r.stop.c_str(), yours.c_str());
  }
  else if (!ride_.departed) {
    double left = 0;
    nextTrain(ride_.from, ride_.up, left);
    r.left = left;
    if (left > 0.5) std::snprintf(b, sizeof b, "%s - departing for %s in %.0f s", R.name.c_str(), R.stations[size_t(ride_.dest)].name.c_str(), left);
    else std::snprintf(b, sizeof b, "%s - departing for %s", R.name.c_str(), R.stations[size_t(ride_.dest)].name.c_str());
  }
  else std::snprintf(b, sizeof b, "%s - next stop %s", R.name.c_str(), next.c_str());
  r.hint = b;
  return r;
}
bool Railway::leaveAtStop(dvec3& exit) {
  if (!ride_.on) return false;
  const State& st = trains_[size_t(ride_.train)].st;
  if (st.at < 0 || (ride_.departed && !t_.rail.stations[size_t(st.at)].halt) || ride_.exitSent) return false;
  const auto& s = t_.rail.stations[size_t(st.at)];
  exit = s.hasExit && ride_.departed ? s.exit : dvec3(s.board.x, s.board.y, 0);
  ride_.exitSent = true;
  return true;
}

namespace {
// the passengers of one car as seated people: seatpose.js's relaxed poses (hands on the thighs, in the lap, arms folded,
// over a phone; the head turned to the window or the neighbour), each on its seat in the car's frame
void seatPassengers(People& people, const Transport::RailData& R, size_t car, const glm::dmat4& M, const std::vector<int>& taken) {
  if (R.passengers.empty()) return;
  const double carYaw = std::atan2(M[2][0], M[2][2]);
  // (Dec 30 2026, "why are always the same people in the train": the six skiers were all there was to choose from, four or
  // five of each to a carriage. Everybody there is now, in an order of its own for each carriage, nobody twice before all
  // the others have had their turn; seats next to each other never the same)
  std::vector<int> cast = people.fanKinds;
  cast.insert(cast.end(), people.skierKinds.begin(), people.skierKinds.end());
  uint32_t h = uint32_t(car) * 2654435761u + 977u;
  for (size_t i = cast.size(); i > 1; i--) { h = h * 1664525u + 1013904223u; std::swap(cast[i - 1], cast[(h >> 16) % i]); }
  size_t nth = 0;
  for (const auto& q : R.passengers[car % R.passengers.size()]) {
    const size_t mine = nth++;
    if (q.seat < 0 || size_t(q.seat) >= R.seats.size()) continue;
    if (std::find(taken.begin(), taken.end(), int(car * R.seats.size()) + q.seat) != taken.end()) continue;   // (another player sits there)
    const vec4& st = R.seats[size_t(q.seat)];
    const int kind = cast.empty() ? -1 : cast[mine % cast.size()];
    if (kind < 0) continue;
    Person p;
    p.kind = kind; p.pos = dvec3(M * glm::dvec4(st.x, st.y, st.z, 1)); p.yaw = carYaw + double(st.w) + double(q.yaw);
    p.anim = PAnim::Sit; p.scale = q.scale; p.speed = 0;
    // (baked in the seat's frame: seatpose.js's kind and head turn, the seat's place and heading in the car)
    p.car.how = CarSeatRef::Bench; p.car.look = q.pose; p.car.x = q.turn; p.car.vary = q.vary; p.car.wall = seatWall(st.x, st.w);
    p.car.car = M * glm::translate(glm::dmat4(1), dvec3(st.x, st.y, st.z)) * glm::rotate(glm::dmat4(1), double(st.w) + double(q.yaw), dvec3(0, 1, 0));
    people.add(p);
  }
}
} // namespace

// (how far a carriage is from the camera: from its middle line)
static double carDist(const glm::dmat4& M, const dvec3& cam, double half) {
  const dvec3 d = cam - dvec3(M[3]), f(M[2]);
  return glm::length(d - f * std::clamp(glm::dot(d, f), -half, half));
}
static constexpr double NOSE_Z = 8.79, NOSE_Y = 0.68;   // (the coupler head at a carriage's nose)
static constexpr double PASSENGERS = 42;   // (that near they are seen through the windows)

void Railway::addPeople(People& people, const dvec3& cam) const {
  for (size_t t = 0; t < trains_.size(); t++) {
    std::vector<int> held; bool asked = false;
    for (int k = 0; k < ncars_; k++) {
      glm::dmat4 M;
      carMatrix(int(t), k, M);
      const bool own = ride_.on && ride_.train == int(t);
      if (!(own && insideView && ride_.car == k) && carDist(M, cam, t_.rail.car.half) > (own && insideView ? 16 : PASSENGERS)) continue;
      if (!asked) { asked = true; held = own ? taken : takenOn ? takenOn(int(t)) : std::vector<int>(); }
      seatPassengers(people, t_.rail, size_t(k), M, held);
    }
  }
}

void Express::addPeople(People& people, const dvec3& cam) const {
  for (size_t t = 0; t < trains_.size(); t++) {
    std::vector<int> held; bool asked = false;
    const bool own = ride_.on && ride_.train == int(t);
    if (!own && trains_[t].st.speed > 25) continue;   // (rushing by)
    for (int c = 0; c < 4; c++) {
      glm::dmat4 M;
      carMatrix(int(t), c, M);
      if (!(own && insideView && c == ride_.car) && carDist(M, cam, t_.rail.car.half) > (own && insideView ? 16 : PASSENGERS)) continue;
      if (!asked) { asked = true; held = own ? taken : takenOn ? takenOn(int(t)) : std::vector<int>(); }
      seatPassengers(people, t_.rail, size_t(c), M, held);
    }
  }
}

void Railway::addDraw(VehicleDraw& draw, const dvec3& cam) const {
  for (size_t t = 0; t < trains_.size(); t++)
    for (int k = 0; k < ncars_; k++) {
      glm::dmat4 M;
      carMatrix(int(t), k, M);
      double d = glm::length(dvec3(M[3]) - cam);
      if (d > 4500) continue;
      bool riding = ride_.on && ride_.train == int(t) && ride_.car == k;
      if (models_.rail.coach.ok() && (d < 900 || riding)) {
        const Train& tr = trains_[t];
        models_.drawCoach(draw, M, cam, false, riding && insideView, tr.doors, tr.doors > 0 && tr.stop >= 0 ? platformSide(M, t_.rail.line, &t_.rail.stations[size_t(tr.stop)]) : 0);
        if (k % 2 == 1 && k + 1 < ncars_ && d < 90 && models_.rail.coach.coupler) {   // (the next unit's nose is right behind this one's: coupled)
          glm::dmat4 N;
          carMatrix(int(t), k + 1, N);
          const double e = glm::dot(dvec3(N[3]) - dvec3(M[3]), dvec3(M[2])) > 0 ? NOSE_Z : -NOSE_Z, g = glm::dot(dvec3(M[3]) - dvec3(N[3]), dvec3(N[2])) > 0 ? NOSE_Z : -NOSE_Z;
          const dvec3 a = dvec3(M * glm::dvec4(0, NOSE_Y, e, 1)), b = dvec3(N * glm::dvec4(0, NOSE_Y, g, 1));
          const dvec3 z = glm::normalize(b - a), x = glm::normalize(glm::cross(dvec3(M[1]), z)), m = (a + b) * 0.5;
          draw.add(models_.rail.coach.coupler.get(), glm::dmat4(glm::dvec4(x, 0), glm::dvec4(glm::cross(z, x), 0), glm::dvec4(z, 0), glm::dvec4(m, 1)), d < 25 ? 0 : 1);
        }
        continue;
      }
      if (d > 220 && !riding) { if (models_.rail.lo) draw.add(models_.rail.lo.get(), M, 0); continue; }
      if (riding && insideView && models_.rail.cabin) { draw.add(models_.rail.cabin.get(), M, 0); continue; }
      if (models_.rail.body.ok()) draw.add(models_.rail.body.model.get(), M * glm::dmat4(models_.rail.body.fit), 0);
      else if (models_.rail.cabin) draw.add(models_.rail.cabin.get(), M, 0);
      if (models_.rail.frame) draw.add(models_.rail.frame.get(), M, 0);
      if (models_.rail.bogie) for (const vec3& b : t_.rail.bogies) draw.add(models_.rail.bogie.get(), M * glm::translate(glm::dmat4(1), dvec3(b)), 0);
    }
}
void Railway::fillColliders(std::vector<Collider>& out, const dvec3& near) const {
  const auto& C = t_.rail.car;
  for (size_t t = 0; t < trains_.size(); t++)
    for (int k = 0; k < ncars_; k++) {
      if (ride_.on && ride_.train == int(t)) continue;
      glm::dmat4 M;
      carMatrix(int(t), k, M);
      if (glm::length(dvec3(M[3]) - near) > 60) continue;
      if (near.y < M[3][1] - 2.5) continue;   // (trainstop.js CarColliders.add: well below its floor, e.g. under a viaduct)
      Collider c;
      c.x = M[3][0]; c.z = M[3][2]; c.hw = C.hw; c.hd = C.half + C.gap / 2; c.rot = -std::atan2(M[2][0], M[2][2]); c.top = M[3][1] + C.roofTop;
      out.push_back(c);
    }
}

// ================================================================ the Legacy Express
void Express::init() {
  const auto& E = t_.express;
  if (!E.ok) return;
  const int n = E.line.n;
  const double STEP = E.line.step;
  Tm_.assign(size_t(n + 1), 0);   // pure running time from the hall at each sample (+s)
  for (int i = 1; i <= n; i++) Tm_[size_t(i)] = Tm_[size_t(i - 1)] + STEP / std::max((E.V64[size_t(i)] + E.V64[size_t(i - 1)]) / 2.0, 0.3);
  for (auto& st : E.stations) idx_.push_back(int(std::lround(st.s / STEP)));
  int ns = int(E.stations.size());
  auto build = [&](int dir) {
    Way w;
    w.dir = dir;
    std::vector<int> order;
    if (dir > 0) for (int k = 0; k < ns; k++) order.push_back(k);
    else { order.push_back(0); for (int k = ns - 1; k >= 1; k--) order.push_back(k); }
    double t = 0;
    for (size_t j = 0; j < order.size(); j++) {
      int a = order[j], b = order[(j + 1) % order.size()];
      w.segs.push_back({true, a, a, a, 0, 0, t, E.dwell}); t += E.dwell;
      int ia = idx_[size_t(a)], ib = idx_[size_t(b)];
      if (dir > 0 && ib == 0) ib = n;
      if (dir < 0 && ia == 0) ia = n;
      double dur = std::fabs(Tm_[size_t(ib)] - Tm_[size_t(ia)]);
      w.segs.push_back({false, -1, a, b, ia, ib, t, dur}); t += dur;
    }
    w.loop = t;
    return w;
  };
  up_ = build(1); down_ = build(-1);
  const int PER_DIR = 8;
  for (int dir : {1, -1}) for (int k = 0; k < PER_DIR; k++) trains_.push_back({dir, double(k) / PER_DIR + (dir > 0 ? 0 : 0.5 / PER_DIR), {}});
  update(0, false, dvec3(0));
  SL_INFO("express: %s, %zu trains, %zu stations, a round %.0f s", E.name.c_str(), trains_.size(), E.stations.size(), up_.loop);
}

Express::State Express::trainState(const Way& w, double u) const {
  State o;
  double L = w.loop;
  u = std::fmod(std::fmod(u, L) + L, L);
  size_t k = 0;
  while (k + 1 < w.segs.size() && w.segs[k + 1].t0 <= u) k++;
  const Seg& g = w.segs[k];
  o.seg = int(k); o.u = u;
  if (g.dwell) { o.at = g.st; o.next = g.st; o.speed = 0; o.s = t_.express.stations[size_t(g.st)].s; o.left = g.t0 + g.dur - u; return o; }
  bool fwd = g.ib > g.ia;
  double tau = u - g.t0, target = fwd ? Tm_[size_t(g.ia)] + tau : Tm_[size_t(g.ia)] - tau;
  int lo = std::min(g.ia, g.ib), hi = std::max(g.ia, g.ib);
  while (hi - lo > 1) { int mid = (lo + hi) >> 1; if (Tm_[size_t(mid)] <= target) lo = mid; else hi = mid; }
  double f = clamp((target - Tm_[size_t(lo)]) / std::max(1e-6, Tm_[size_t(hi)] - Tm_[size_t(lo)]), 0, 1);
  const double STEP = t_.express.line.step, V0 = t_.express.V[size_t(lo)], V1 = t_.express.V[size_t(hi)];
  // (stands at its platform, the timetable starts and ends at the grid's next point: see tripS)
  auto short_ = [&](int st, int i) { const double L1 = t_.express.line.length, d = t_.express.stations[size_t(st)].s - i * STEP; return d - L1 * std::round(d / L1); };
  const double ends = short_(g.a, g.ia) * (1 - smooth01(tau / EASE)) + short_(g.b, g.ib) * (1 - smooth01((g.dur - tau) / EASE));
  o.s = t_.express.line.wrap((lo + evenly(f, V0, V1)) * STEP + ends);
  f = evenly(f, V0, V1);
  o.speed = t_.express.V[size_t(lo)] + (t_.express.V[size_t(hi)] - t_.express.V[size_t(lo)]) * f;
  o.at = -1; o.next = g.b;
  return o;
}
void Express::smoothCheck() const {
  if (trains_.empty()) return;
  for (const Way* w : {&up_, &down_}) {
    double worst = 0, at = 0, jerk = 0, jat = 0; int over = 0; State a = trainState(*w, 0);
    for (double t = 1 / 60.0; t < w->loop; t += 1 / 60.0) {
      const State b = trainState(*w, t);
      double d = std::fabs(b.s - a.s); d = std::min(d, std::fabs(t_.express.line.length - d));
      const double off = std::fabs(d - (a.speed + b.speed) / 120), dv = std::fabs(b.speed - a.speed) * 60;
      if (off > 0.03) over++;
      if (off > worst) { worst = off; at = t; }
      if (dv > jerk) { jerk = dv; jat = t; }
      a = b;
    }
    SL_INFO("[smooth] Legacy Express %s: a frame's way off its speed by up to %.2f cm (at %.1f s, seg %d), %d frames over 3 cm; speed changes by up to %.1f m/s2 (at %.1f s)", w->dir > 0 ? "clockwise" : "back", worst * 100, at, trainState(*w, at).seg, over, jerk, jat);
  }
}
double Express::u(int k) const {
  const Train& tr = trains_[size_t(k)];
  double L = way(tr.dir).loop;
  if (mpTime) return std::fmod(std::fmod(mpTime(tr.dir) + tr.phase * L, L) + L, L);   // (multiplayer: the direction's shared timeline)
  return std::fmod(std::fmod(t_now_ + off_[tr.dir > 0 ? 0 : 1] + tr.phase * L, L) + L, L);
}
void Express::update(double dt, bool fast, const dvec3&) {
  if (trains_.empty()) return;
  double scale = ride_.on && fast ? t_.express.fast : 1;
  if (!mpTime && ride_.on && !ride_.departed && settled && trains_[size_t(ride_.train)].st.left > 6) scale = std::max(scale, 4.0);   // (single player: it does not keep you waiting)
  timeScale_ = scale;
  t_now_ = std::fmod(t_now_ + dt * scale, up_.loop * 1000);
  static const char* trainAt = std::getenv("SKI_LEGACY_TRAINAT");   // (debug, "s,seconds": a train passes s of the line so many seconds from now)
  if (double at = 0, in = 0; trainAt && !mpTime && std::sscanf(trainAt, "%lf,%lf", &at, &in) == 2) {
    trainAt = nullptr;
    double best = 1e9, by = 0;
    for (size_t k = 0; k < trains_.size(); k++) if (trains_[k].dir > 0)
      for (double x = 0; x < up_.loop / 8; x += 0.1) if (const double d = std::fabs(std::remainder(trainState(way(1), std::fmod(u(int(k)) + x, up_.loop)).s - at, t_.express.line.length)); d < best) { best = d; by = x; }
    off_[0] += by - in;
    SL_INFO("[express] a train at %.0f in %.0f s (%.1f m off)", at, in, best);
  }
  for (size_t k = 0; k < trains_.size(); k++) {
    int was = trains_[k].st.at;
    Train& tr = trains_[k];
    tr.st = trainState(way(tr.dir), u(int(k)));
    if (tr.st.at >= 0) tr.stop = tr.st.at;
    tr.doors = doorsNow(tr.doors, tr.st.at >= 0 && trainState(way(tr.dir), u(int(k)) - 1.0).at == tr.st.at, trainState(way(tr.dir), u(int(k)) + DOORS_SHUT).at == tr.st.at, mpTime && tr.seen >= 0 ? std::clamp(u(int(k)) - tr.seen, 0.0, 10.0) : dt * scale);
    if (tr.st.at < 0) tr.doors = 0;
    tr.seen = mpTime ? u(int(k)) : -1;
    if (was >= 0 && trains_[k].st.at < 0 && dt > 0) { glm::dmat4 M; carMatrix(int(k), 0, M); departures.push_back(dvec3(M[3])); }   // (Phase 7: the horn)
  }
  if (ride_.on && trains_[size_t(ride_.train)].st.at != ride_.from) ride_.departed = true;
}

double Express::rideTime(int a, int b, int dir) const {
  const auto& E = t_.express;
  const auto& T = E.T;
  int n = E.line.n, ia = idx_[size_t(a)], ib = idx_[size_t(b)];
  auto fwd = [&](int from, int to) { return to >= from ? T[size_t(to)] - T[size_t(from)] : T[size_t(n)] - T[size_t(from)] + T[size_t(to)] + E.dwell; };
  return dir > 0 ? fwd(ia, ib == 0 ? n : ib) - E.dwell : fwd(ib, ia == 0 ? n : ia) - E.dwell;
}

int Express::stationNear(const dvec3& p) const {
  if (ride_.on) return -1;
  const auto& E = t_.express;
  for (size_t i = 0; i < E.stations.size(); i++) {
    const auto& st = E.stations[i];
    if (st.hasBoard && std::hypot(p.x - st.board.x, p.z - st.board.y) <= 12) return int(i);
    // anywhere on its platforms (expressground.js PLATFORM_OFF 7.2 m out, 3 m wide; 240 m long)
    Line::Near nn = E.line.nearest(p.x, p.z, 10);
    if (nn.d <= 9.5 && nn.d >= 3.5) { double ds = std::fabs(std::remainder(nn.s - st.s, E.line.length)); if (ds < 120) return int(i); }
  }
  return -1;
}

bool Express::comes(double s0, double s1, double ahead) const {
  const double L = t_.express.line.length, half = 2 * (t_.rail.car.len + t_.rail.car.gap) + (s1 - s0) / 2, mid = (s0 + s1) / 2;
  ahead *= timeScale_;
  for (size_t k = 0; k < trains_.size(); k++) {
    const Train& tr = trains_[k];
    if (std::fabs(std::remainder(tr.st.s - mid, L)) > half + ahead * 70) continue;
    for (double t = 0; t <= ahead; t += 1) if (std::fabs(std::remainder(trainState(way(tr.dir), u(int(k)) + t).s - mid, L)) < half) return true;
  }
  return false;
}

// board: the quicker way round; the next train that way is brought in to stand at the platform (express.js serve /
// NUDGE: that direction's timetable shifted, its trains keep their spacing), you take a seat in its first car
bool Express::trainReady(int from, int to) const {
  if (!mpTime) return true;
  if (trains_.empty() || from == to || from < 0 || to < 0) return false;
  int dir = rideTime(from, to, 1) <= rideTime(from, to, -1) ? 1 : -1;
  for (const auto& tr : trains_) if (tr.dir == dir && tr.st.at == from && tr.st.left >= 4) return true;
  return false;
}

bool Express::board(int from, int to) {
  if (trains_.empty() || from == to || from < 0 || to < 0) return false;
  int dir = rideTime(from, to, 1) <= rideTime(from, to, -1) ? 1 : -1;
  const Way& w = way(dir);
  const Seg* dw = nullptr;
  for (const Seg& g : w.segs) if (g.dwell && g.st == from) { dw = &g; break; }
  if (!dw) return false;
  double want = dw->t0 + dw->dur - 15, L = w.loop, best = 1e18;
  int bk = -1;
  for (size_t k = 0; k < trains_.size(); k++) {
    if (trains_[k].dir != dir) continue;
    double d = std::remainder(want - u(int(k)), L);
    if (std::fabs(d) < std::fabs(best)) { best = d; bk = int(k); }
  }
  bool there = false;
  for (const auto& tr : trains_) there = there || (tr.dir == dir && tr.st.at == from && tr.doors > 0.2 && tr.st.left >= 4);
  if (mpTime || there) {
    // multiplayer: the train standing at this platform now (at least 4 s before it leaves, transit.js BOARD_MIN)
    bk = -1;
    for (size_t k = 0; k < trains_.size(); k++)
      if (trains_[k].dir == dir && trains_[k].st.at == from && trains_[k].st.left >= 4) bk = int(k);
    if (bk < 0) return false;
  } else {
    if (bk < 0) return false;
    off_[dir > 0 ? 0 : 1] += best;
    update(0, false, dvec3(0));
  }
  ride_ = Ride{};
  resetViews();
  ride_.on = true; ride_.train = bk; ride_.from = from; ride_.to = to;
  return true;
}

std::string Express::rideVehicle() const { return ride_.on ? vehicleOf(ride_.train) : ""; }
std::string Express::vehicleOf(int train) const {
  int dir = trains_[size_t(train)].dir, n = 0;
  for (int k = 0; k < train; k++) if (trains_[size_t(k)].dir == dir) n++;
  return std::string("express-") + (dir > 0 ? "e" : "w") + std::to_string(n);
}

void Express::carMatrix(int k, int car, glm::dmat4& M) const {
  const auto& C = t_.rail.car;
  const Train& tr = trains_[size_t(k)];
  const int d = tr.dir;
  static const bool FLIP[4] = {false, true, false, true};
  double pitch = C.len + C.gap, sc = tr.st.s + d * (1.5 - car) * pitch;
  int fwd = FLIP[car] ? -d : d;
  double sF = sc + fwd * C.bogie, sB = sc - fwd * C.bogie;
  auto trackAt = [&](double s) { Line::P p = t_.express.line.at(s); double off = t_.express.trackOff * d; return dvec3(p.x - p.dz * off, p.y, p.z + p.dx * off); };
  M = between(trackAt(sF), trackAt(sB));
}

TrainRide Express::ride() const {
  TrainRide r;
  if (!ride_.on) return r;
  r.on = true;
  glm::dmat4 M;
  carMatrix(ride_.train, ride_.car, M);
  const auto& R = t_.rail;
  const bool moved = seat_ >= 0 && size_t(seat_) < R.seats.size();   // (sat down somewhere else after a walk)
  const dvec3 seatL = moved ? dvec3(R.seats[size_t(seat_)]) : dvec3(R.seat);
  const double seatYaw = moved ? double(R.seats[size_t(seat_)].w) : R.seatYaw;
  r.seat = dvec3(M * glm::dvec4(seatL, 1));
  r.car = M; r.seatLocal = seatL; r.seatYaw = seatYaw; r.doorZ = ride_.door;
  dvec3 f = dvec3(M * glm::dvec4(std::sin(seatYaw), 0, std::cos(seatYaw), 0));
  r.fwd = glm::normalize(dvec3(f.x, 0, f.z) + dvec3(1e-9));
  const State& st = trains_[size_t(ride_.train)].st;
  r.speed = st.speed; r.left = !ride_.departed && st.at >= 0 ? st.left : 0;
  r.trainPos = dvec3(M[3]); r.trainYaw = std::atan2(M[2][0], M[2][2]);
  r.doorSide = platformSide(M, t_.express.line, nullptr); r.deck = Transport::EXPRESS_TOP;
  r.doors = trains_[size_t(ride_.train)].doors; r.stays = stays(ride_.train);
  const auto& S = t_.express.stations;
  if (ride_.departed && st.at == ride_.to) {
    const auto& s = S[size_t(ride_.to)];
    r.arrived = true; r.exit = s.hasExit ? s.exit : dvec3(s.board.x, s.board.y, s.heading);
    r.hint = s.name + " - arrived";
    return r;
  }
  char b[200];
  if (!ride_.departed) std::snprintf(b, sizeof b, "%s to %s - departing in %.0f s", t_.express.name.c_str(), S[size_t(ride_.to)].name.c_str(), st.left);
  else if (st.next < 0 || st.next == ride_.to) std::snprintf(b, sizeof b, "%s to %s", t_.express.name.c_str(), S[size_t(ride_.to)].name.c_str());
  else std::snprintf(b, sizeof b, "%s to %s - next stop %s", t_.express.name.c_str(), S[size_t(ride_.to)].name.c_str(), S[size_t(st.next)].name.c_str());
  if (ride_.departed && st.at >= 0 && st.at != ride_.to) {
    const int left = int(std::ceil(st.left));
    if (left > 0) std::snprintf(b, sizeof b, "Waiting at %s, goes on in %d s - not the last stop, yours is %s", S[size_t(st.at)].name.c_str(), left, S[size_t(ride_.to)].name.c_str());
    else std::snprintf(b, sizeof b, "Waiting at %s, goes on now - not the last stop, yours is %s", S[size_t(st.at)].name.c_str(), S[size_t(ride_.to)].name.c_str());
  }
  r.hint = b;
  if (atStop()) { r.atStop = true; if (ride_.departed) r.stop = S[size_t(st.at)].name; }   // (at a stop on the way, or online before it leaves: E gets you off)
  return r;
}
bool Express::atStop() const {
  if (!ride_.on || ride_.exitSent) return false;
  const State& st = trains_[size_t(ride_.train)].st;
  return st.at >= 0 && (ride_.departed || (mpTime && st.left > OFF_AGAIN));
}
bool Express::leaveAtStop(dvec3& exit) {
  if (!atStop()) return false;
  const auto& s = t_.express.stations[size_t(trains_[size_t(ride_.train)].st.at)];
  exit = s.hasExit ? s.exit : dvec3(s.board.x, s.board.y, s.heading);
  ride_.exitSent = true;
  return true;
}

void Express::addDraw(VehicleDraw& draw, const dvec3& cam) const {
  for (size_t k = 0; k < trains_.size(); k++) {
    glm::dmat4 M0;
    carMatrix(int(k), 0, M0);
    double d0 = glm::length(dvec3(M0[3]) - cam);
    bool mine = ride_.on && ride_.train == int(k);
    if (d0 > 4500 && !mine) continue;
    for (int c = 0; c < 4; c++) {
      glm::dmat4 M;
      carMatrix(int(k), c, M);
      double d = glm::length(dvec3(M[3]) - cam);
      if (models_.rail.coach.ok() && (d0 < 900 || mine)) {
        const Train& tr = trains_[k];
        models_.drawCoach(draw, M, cam, true, mine && c == ride_.car && insideView, tr.doors, tr.doors > 0 && tr.stop >= 0 ? platformSide(M, t_.express.line, nullptr) : 0);
        continue;
      }
      if (d0 > 420 && !mine) {   // (express.js place: the whole train by its distance, the far version in the blue livery)
        if (models_.rail.loExpress) draw.add(models_.rail.loExpress.get(), M, 0, vec4(hexColor("#1546c8"), 1));
        continue;
      }
      if (mine && c == ride_.car && insideView && (models_.rail.cabinExpress || models_.rail.cabin)) { draw.add((models_.rail.cabinExpress ? models_.rail.cabinExpress : models_.rail.cabin).get(), M, 0); continue; }   // (the Express's own furnished cabin)
      // (Phase 7) the Legacy Express in its blue livery (the Wolkenspitzbahn keeps the red)
      if (models_.rail.express.ok()) draw.add(models_.rail.express.model.get(), M * glm::dmat4(models_.rail.express.fit), 0, vec4(hexColor("#1546c8"), 1));
      else if (models_.rail.body.ok()) draw.add(models_.rail.body.model.get(), M * glm::dmat4(models_.rail.body.fit), 0);
      if (models_.rail.frame) draw.add(models_.rail.frame.get(), M, 0);
      if (models_.rail.bogie && d < 200) for (const vec3& b : t_.rail.bogies) draw.add(models_.rail.bogie.get(), M * glm::translate(glm::dmat4(1), dvec3(b)), 0);
    }
  }
}
void Express::fillColliders(std::vector<Collider>& out, const dvec3& near) const {
  const auto& C = t_.rail.car;
  for (size_t k = 0; k < trains_.size(); k++) {
    if (ride_.on && ride_.train == int(k)) continue;
    for (int c = 0; c < 4; c++) {
      glm::dmat4 M;
      carMatrix(int(k), c, M);
      if (glm::length(dvec3(M[3]) - near) > 60) continue;
      if (near.y < M[3][1] - 2.5) continue;   // (trainstop.js CarColliders.add: well below its floor, e.g. under a viaduct)
      Collider col;
      col.x = M[3][0]; col.z = M[3][2]; col.hw = C.hw; col.hd = C.half + C.gap / 2; col.rot = -std::atan2(M[2][0], M[2][2]); col.top = M[3][1] + C.roofTop;
      out.push_back(col);
    }
  }
}

} // namespace sl
