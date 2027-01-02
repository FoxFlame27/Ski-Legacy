#include "world/transport.h"
#include "core/log.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace sl {

namespace {
int64_t gkey(int64_t cx, int64_t cz) { return (cx << 32) ^ (cz & 0xffffffff); }
template <class T> std::vector<T> arr(const nlohmann::json& a, const std::vector<uint8_t>& bin) {
  std::vector<T> out;
  if (!a.is_object()) return out;
  size_t off = a["off"], n = a["n"];
  if (off + n * sizeof(T) > bin.size()) return out;
  out.resize(n);
  std::memcpy(out.data(), bin.data() + off, n * sizeof(T));
  return out;
}
// the steering wheel of a car spec (export_net.mjs steerData)
void parseSteer(const nlohmann::json& c, const std::vector<uint8_t>& bin, CarSpec& s) {
  if (!c.contains("steer") || !c["steer"].is_object()) return;
  const auto& q = c["steer"];
  if (!q.contains("c") || !q.contains("axis") || !q.contains("cen")) return;
  s.steerC = vec3(q["c"][0].get<float>(), q["c"][1].get<float>(), q["c"][2].get<float>());
  s.steerAxis = vec3(q["axis"][0].get<float>(), q["axis"][1].get<float>(), q["axis"][2].get<float>());
  s.steerTilt = q.value("tilt", 0.38f); s.steerRimR = q.value("rimR", 0.185f);
  s.steerTris = arr<float>(q["cen"], bin);
  s.hasSteer = s.steerTris.size() >= 9;
  // (Dec 31 2026) the wheels' own axes, fitted to every model's rim: the old ones were guesses, up to 5 cm and 16 degrees out,
  // and the wheel wobbled when it turned
  struct Fit { const char* name; vec3 c; float tilt, rim, along; };
  static const Fit FITS[] = {
    {"car_audi_etron_gt", {0.3668f, 0.8671f, 0.3822f}, 0.3658f, 0.1875f, -0.0184f}, {"car_audi_rs6", {0.3807f, 0.9029f, 0.4630f}, 0.3940f, 0.1860f, -0.0047f},
    {"car_audi_rs6_full", {0.3805f, 0.9035f, 0.4618f}, 0.3855f, 0.1867f, -0.0046f}, {"car_bmw_x3", {0.3734f, 1.0655f, 0.3072f}, 0.4271f, 0.1861f, 0.0001f},
    {"car_lamborghini_huracan", {0.3600f, 0.7340f, 0.3357f}, 0.3016f, 0.1824f, -0.0248f}, {"car_mercedes_gls", {0.3939f, 1.1698f, 0.6280f}, 0.4223f, 0.1771f, -0.0481f},
    {"car_mercedes_sls", {0.4296f, 0.7574f, -0.1018f}, 0.3058f, 0.1863f, -0.0186f}, {"car_tesla_m3", {0.4617f, 0.8083f, 0.6094f}, 0.2618f, 0.2127f, -0.0010f},
    {"car_tesla_m3_full", {0.4617f, 0.8083f, 0.6094f}, 0.2618f, 0.2128f, -0.0010f}, {"car_toyota_gr_yaris", {0.3277f, 0.9134f, 0.2744f}, 0.4185f, 0.1826f, -0.0105f},
    {"car_vw_golf_gti", {0.3501f, 0.9131f, 0.3028f}, 0.3855f, 0.1895f, -0.0109f}, {"car_vw_golf_gti_full", {0.3501f, 0.9131f, 0.3028f}, 0.3855f, 0.1895f, -0.0109f},
  };
  for (const Fit& f : FITS) if (s.name == f.name) {
    s.steerC = f.c; s.steerTilt = f.tilt; s.steerRimR = f.rim; s.steerAlong = f.along; s.steerFit = true;
    s.steerAxis = vec3(0, -std::sin(f.tilt), std::cos(f.tilt));
  }
}
void parsePlateDrop(const nlohmann::json& c, const std::vector<uint8_t>& bin, std::vector<float>& out) {
  if (c.contains("plateDrop") && c["plateDrop"].is_object()) out = arr<float>(c["plateDrop"], bin);
}
Road readRoad(const nlohmann::json& r, const std::vector<uint8_t>& bin) {
  Road o;
  o.n = r["n"]; o.length = r["length"];
  o.X = arr<float>(r["X"], bin); o.Y = arr<float>(r["Y"], bin); o.Z = arr<float>(r["Z"], bin); o.S = arr<float>(r["S"], bin);
  o.from = r.value("from", -1); o.to = r.value("to", -1);
  o.access = r.value("access", false); o.scenic = r.value("scenic", false); o.depot = r.value("depot", false); o.heli = r.value("heli", false);
  o.ring = r.value("ring", false); o.loop = r.value("loop", false); o.chalet = r.value("chalet", false);
  o.village = r.contains("village");
  if (r.contains("prof")) {
    auto& p = r["prof"];
    o.kmh = arr<int16_t>(p["kmh"], bin); o.limF = arr<float>(p["limF"], bin); o.limB = arr<float>(p["limB"], bin);
    o.vcF = arr<float>(p["vcF"], bin); o.vcB = arr<float>(p["vcB"], bin);
  }
  if (int(o.X.size()) != o.n || int(o.S.size()) != o.n) o.n = 0;
  return o;
}
Transport::Station readStation(const nlohmann::json& s) {
  Transport::Station st;
  st.id = s.value("id", std::string()); st.name = s.value("name", std::string());
  st.course = s["course"].is_string() ? s["course"].get<std::string>() : "";
  st.s = s.value("s", 0.0); st.s0 = s.value("s0", st.s); st.s1 = s.value("s1", st.s);
  st.side = s["side"].is_number() ? s["side"].get<double>() : 1; st.halt = s.value("halt", false); st.underground = s.value("underground", false);
  st.heading = s.value("heading", 0.0);
  st.pos = dvec3(s.value("x", 0.0), s.value("y", 0.0), s.value("z", 0.0));
  if (s["board"].is_array()) { st.board = dvec2(s["board"][0].get<double>(), s["board"][1].get<double>()); st.hasBoard = true; }
  if (s["exit"].is_array()) { st.exit = dvec3(s["exit"][0].get<double>(), s["exit"][1].get<double>(), s["exit"][2].get<double>()); st.hasExit = true; }
  return st;
}
std::vector<Span> spans(const nlohmann::json& a) {
  std::vector<Span> o;
  for (auto& t : a) o.push_back({t["s0"].get<double>(), t["s1"].get<double>(), t.value("end", false)});
  return o;
}
mat4 mat16(const nlohmann::json& a) {
  mat4 m(1);
  if (a.is_array() && a.size() == 16) for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) m[c][r] = a[size_t(c * 4 + r)].get<float>();
  return m;
}
} // namespace

int Road::indexAt(double s) const {
  if (s <= 0 || n < 2) return 0;
  if (s >= S[size_t(n - 1)]) return n - 1;
  int lo = 0, hi = n - 1;
  while (hi - lo > 1) { int m = (lo + hi) >> 1; if (S[size_t(m)] <= s) lo = m; else hi = m; }
  return lo;
}

RoadPoint roadAt(const Road& r, double s) {
  RoadPoint o;
  if (r.n < 2) return o;
  s = clamp(s, 0, double(r.S[size_t(r.n - 1)]));
  int lo = r.indexAt(s), hi = std::min(r.n - 1, lo + 1);
  double t = (s - r.S[size_t(lo)]) / std::max(1e-6, double(r.S[size_t(hi)] - r.S[size_t(lo)]));
  t = clamp(t, 0, 1);
  o.x = r.X[size_t(lo)] + (r.X[size_t(hi)] - r.X[size_t(lo)]) * t;
  o.y = r.Y[size_t(lo)] + (r.Y[size_t(hi)] - r.Y[size_t(lo)]) * t;
  o.z = r.Z[size_t(lo)] + (r.Z[size_t(hi)] - r.Z[size_t(lo)]) * t;
  int a = std::max(0, lo - 1), b = std::min(r.n - 1, hi + 1);
  double dx = r.X[size_t(b)] - r.X[size_t(a)], dz = r.Z[size_t(b)] - r.Z[size_t(a)], l = std::hypot(dx, dz);
  if (l < 1e-9) l = 1;
  o.dx = dx / l; o.dz = dz / l;
  o.grade = (r.Y[size_t(b)] - r.Y[size_t(a)]) / std::max(1e-6, double(r.S[size_t(b)] - r.S[size_t(a)]));
  o.i = lo;
  return o;
}

// ---------------------------------------------------------------- Line
Line::P Line::at(double s) const {
  P o{0, 0, 0, 0, 1, 0};
  if (n < 2) return o;
  int i, j;
  double t;
  if (ring) {
    double f = wrap(s) / step;
    i = int(std::floor(f)) % n; j = (i + 1) % n; t = f - std::floor(f);
  } else {
    double f = clamp(s / step, 0, n - 1.0001);
    i = int(std::floor(f)); j = i + 1; t = f - i;
  }
  o.x = X[size_t(i)] + (X[size_t(j)] - X[size_t(i)]) * t;
  o.y = Y[size_t(i)] + (Y[size_t(j)] - Y[size_t(i)]) * t;
  o.z = Z[size_t(i)] + (Z[size_t(j)] - Z[size_t(i)]) * t;
  double dx = X[size_t(j)] - X[size_t(i)], dz = Z[size_t(j)] - Z[size_t(i)], l = std::hypot(dx, dz);
  if (l < 1e-9) l = 1;
  o.dx = dx / l; o.dz = dz / l;
  o.grade = (Y[size_t(j)] - Y[size_t(i)]) / l;
  return o;
}
void Line::index() {
  grid_.clear();
  const int C = 8;
  const double R = 20, CELL = 64;
  int last = ring ? n : n - 1;
  for (int i0 = 0; i0 < last; i0 += C) {
    int i1 = ring ? (i0 + C) % n : std::min(n - 1, i0 + C);
    double minx = std::min(X[size_t(i0)], X[size_t(i1)]) - R, maxx = std::max(X[size_t(i0)], X[size_t(i1)]) + R;
    double minz = std::min(Z[size_t(i0)], Z[size_t(i1)]) - R, maxz = std::max(Z[size_t(i0)], Z[size_t(i1)]) + R;
    for (int64_t cx = int64_t(std::floor(minx / CELL)); cx <= int64_t(std::floor(maxx / CELL)); cx++)
      for (int64_t cz = int64_t(std::floor(minz / CELL)); cz <= int64_t(std::floor(maxz / CELL)); cz++) grid_[gkey(cx, cz)].push_back(i0);
  }
}
Line::Near Line::nearest(double x, double z, double maxD) const {
  Near out;
  auto it = grid_.find(gkey(int64_t(std::floor(x / 64)), int64_t(std::floor(z / 64))));
  if (it == grid_.end()) return out;
  double best = maxD * maxD;
  for (int i0 : it->second) {
    for (int k = -2; k < 10; k++) {
      int i = i0 + k, j;
      if (ring) { i = (i + n) % n; j = (i + 1) % n; }
      else { if (i < 0 || i >= n - 1) continue; j = i + 1; }
      double ax = X[size_t(i)], az = Z[size_t(i)], ex = X[size_t(j)] - ax, ez = Z[size_t(j)] - az, l2 = ex * ex + ez * ez;
      if (l2 < 1e-12) l2 = 1;
      double t = clamp(((x - ax) * ex + (z - az) * ez) / l2, 0, 1);
      double px = ax + ex * t - x, pz = az + ez * t - z, d = px * px + pz * pz;
      if (d < best) { best = d; out.d = std::sqrt(d); out.s = wrap((i + t) * step); }
    }
  }
  return out;
}

// ---------------------------------------------------------------- loading
bool Transport::load(const nlohmann::json& net, const std::vector<uint8_t>& bin) {
  if (!net.is_object()) return false;
  for (auto& r : net["roads"]) roads.push_back(readRoad(r, bin));
  for (auto& r : net["busLegs"]) legs.push_back(readRoad(r, bin));
  for (auto& s : net["stops"]) stops.push_back({s["name"].get<std::string>(), s["x"].get<double>(), s["z"].get<double>(), s.value("heading", 0.0), s.value("noRoad", false)});
  for (auto& q : net["lots"]) {
    Lot L;
    L.name = q.value("name", std::string());
    L.x = q["x"]; L.z = q["z"]; L.y = q["y"]; L.ux = q["ux"]; L.uz = q["uz"]; L.vx = q["vx"]; L.vz = q["vz"]; L.hw = q["hw"]; L.hd = q["hd"]; L.ex = q["ex"]; L.ez = q["ez"];
    L.building = q.value("building", false); L.impound = q.value("impound", false); L.scenic = q.value("scenic", false); L.hospital = q.value("hospital", false); L.depot = q.value("depot", false);
    for (auto& b : q["bays"]) L.bays.push_back({b[0].get<double>(), b[1].get<double>(), b[2].get<double>(), b[3].get<double>()});
    lots.push_back(std::move(L));
  }
  for (auto& j : net["junctions"]) junctions.push_back(dvec2(j[0].get<double>(), j[1].get<double>()));
  for (auto& j : net["laybys"]) laybys.push_back(dvec3(j[0].get<double>(), j[1].get<double>(), j[2].get<double>()));
  for (auto& g : net["rails"]) rails.push_back({g[0].get<double>(), g[1].get<double>(), g[2].get<double>(), g[3].get<double>(), g[4].get<int>() != 0});
  if (net.contains("railSegs") && net["railSegs"].is_object()) railSegs = arr<float>(net["railSegs"], bin);
  if (net.contains("railSeg") && net["railSeg"].is_array() && net["railSeg"].size() == rails.size())
    for (size_t k = 0; k < rails.size(); k++) rails[k].seg = net["railSeg"][k].get<int>();
  for (auto& t : net["roadTunnels"]) {
    RoadTunnel T;
    T.wi = t.value("wi", 4.6); T.hc = t.value("hc", 6.6);
    for (auto& p : t["pts"]) {
      dvec3 q(p[0].get<double>(), p[2].get<double>(), p[1].get<double>());   // (x, floor, z)
      T.pts.push_back(q);
      T.bmin = glm::min(T.bmin, dvec2(q.x, q.z) - dvec2(T.wi + 4)); T.bmax = glm::max(T.bmax, dvec2(q.x, q.z) + dvec2(T.wi + 4));
    }
    if (T.pts.size() > 1) tunnels.push_back(std::move(T));
  }
  for (auto& p : net["parked"]) parked.push_back({p["name"].get<std::string>(), dvec3(p["x"].get<double>(), p["y"].get<double>(), p["z"].get<double>()), p["yaw"].get<double>(), p["length"].get<double>()});
  if (net["autohaus"].is_object()) {
    auto& a = net["autohaus"];
    hasAutohaus = true; autohaus = dvec3(a["x"].get<double>(), a["y"].get<double>(), a["z"].get<double>()); autohausDir = dvec2(a["dirx"].get<double>(), a["dirz"].get<double>());
  }
  if (net.contains("carsFull") && net["carsFull"].is_array())
    for (auto& c : net["carsFull"]) {
      CarSpec s;
      s.name = c["name"]; s.kind = c.value("base", std::string()); s.length = c.value("length", 4.7);
      if (c["size"].is_array()) s.size = vec3(c["size"][0].get<float>(), c["size"][1].get<float>(), c["size"][2].get<float>());
      s.fit = mat16(c["fit"]);
      for (auto& h : c["hide"]) s.hide.push_back(h.get<std::string>());
      for (auto& g : c["glass"]) s.glass.push_back({g["i"].get<int>(), g.value("red", false), g.value("clear", false)});
      parseSteer(c, bin, s);
      parsePlateDrop(c, bin, s.plateTris);
      carsFull.push_back(s);
    }
  for (auto& c : net["cars"]) {
    CarSpec s;
    s.name = c["name"]; s.label = c.value("label", s.name); s.kind = c.value("kind", std::string());
    s.accel = c.value("accel", 5.0); s.top = c.value("top", 55.0); s.electric = c.value("electric", false); s.rev = c.value("rev", 1.0);
    s.mass = c.value("mass", 1700.0); s.drive = c.value("drive", std::string("awd")); s.length = c.value("length", 4.7); s.price = c.value("price", 0.0);
    if (c["size"].is_array()) s.size = vec3(c["size"][0].get<float>(), c["size"][1].get<float>(), c["size"][2].get<float>());
    s.fit = mat16(c["fit"]);
    for (auto& h : c["hide"]) s.hide.push_back(h.get<std::string>());
    for (auto& g : c["glass"]) s.glass.push_back({g["i"].get<int>(), g.value("red", false), g.value("clear", false)});
    if (c.contains("plates") && c["plates"].is_array()) {
      s.hasPlates = true;
      for (auto& p : c["plates"]) {
        if (!p.contains("m") || p["m"].size() != 16) continue;
        glm::dmat4 M(1);
        for (int k = 0; k < 16; k++) M[k / 4][k % 4] = p["m"][size_t(k)].get<double>();
        s.plates.push_back(M);
      }
    }
    parseSteer(c, bin, s);
    parsePlateDrop(c, bin, s.plateTris);
    if (c.contains("lamps") && c["lamps"].is_object()) {
      auto& L = c["lamps"];
      s.lampHalfL = L.value("halfL", 0.f);
      for (auto& p : L["parts"]) {
        CarSpec::LampPart q;
        q.kind = p.value("kind", std::string());
        std::string tier = p.value("tier", std::string("plain"));
        q.tier = tier == "core" ? 0 : tier == "tex" ? 1 : 2;
        q.boost = p.value("boost", 1.f); q.alpha = p.value("alpha", 1.f); q.mat = p.value("mat", -1); q.map = p.value("map", false);
        q.pos = arr<float>(p["P"], bin); q.uv = arr<float>(p["U"], bin); q.idx = arr<uint32_t>(p["I"], bin);
        if (!q.pos.empty() && !q.idx.empty() && q.uv.size() / 2 == q.pos.size() / 3) s.lampParts.push_back(std::move(q));
      }
      if (L["halo"].is_object())
        for (auto it = L["halo"].begin(); it != L["halo"].end(); ++it) {
          std::vector<CarSpec::LampAnchor> list;
          for (auto& a : it.value()) list.push_back({vec3(a["c"][0].get<float>(), a["c"][1].get<float>(), a["c"][2].get<float>()), vec3(a["size"][0].get<float>(), a["size"][1].get<float>(), a["size"][2].get<float>())});
          s.lampHalo.emplace_back(it.key(), std::move(list));
        }
    }
    cars.push_back(std::move(s));
  }
  if (net["bus"].is_object()) {
    auto& b = net["bus"];
    bus.ok = true; bus.model = b.value("model", std::string("ski_bus_micruss")); bus.fit = mat16(b["fit"]);
    auto& B = b["BUS"];
    bus.len = B.value("len", 9.3); bus.width = B.value("width", 2.55); bus.floor = B.value("floor", 0.95); bus.lane = B.value("lane", 1.55);
    bus.cruise = std::min(B.value("cruise", 26.0), 80 / 3.6);   // (80 km/h: a coach on a mountain road)
    bus.acc = B.value("acc", 1.7); bus.brake = B.value("brake", 2.0); bus.lat = B.value("lat", 2.6);
    bus.wheelBase = b.value("wheelBase", 6.8); bus.fleet = b.value("fleet", 8);
    for (auto& g : b["glass"]) if (g.is_number()) busGlass.push_back(g.get<int>());
    for (auto& g : b["paint"]) if (g.is_number()) busPaint.push_back(g.get<int>());
    for (auto& s : b["seats"]) bus.seats.push_back({vec3(s["p"][0].get<float>(), s["p"][1].get<float>(), s["p"][2].get<float>()), s.value("window", false), s.value("side", 1), s.value("row", 0)});
    // (Dec 31 2026, the user: "in the bus half of your body is through the bus wall") the side wall is 15 cm from the middle of a
    // window seat: whoever sits there sits a little nearer the aisle, shoulder, hip and knee inside
    for (auto& s : bus.seats) if (s.window && std::fabs(s.p.x) > 0.8f) s.p.x -= std::copysign(0.075f, s.p.x);
  }
  if (net.contains("fleet") && net["fleet"].is_object()) {
    auto way = [&](const nlohmann::json& w, FleetWay& o) {
      o.X = arr<float>(w["X"], bin); o.Y = arr<float>(w["Y"], bin); o.Z = arr<float>(w["Z"], bin); o.S = arr<float>(w["S"], bin); o.V = arr<float>(w["V"], bin);
      o.ks = arr<float>(w["ks"], bin);
      for (auto& t : w["kt"]) o.kt.push_back(t.get<double>());
      o.length = w.value("length", 0.0); o.sA = w.value("sA", 0.0); o.sB = w.value("sB", 0.0); o.dur = w.value("dur", 0.0);
      for (auto& m : w["marks"]) o.marks.push_back({m.value("s", 0.0), m.value("dwell", 0.0), m.value("t", 0.0), m.value("stop", -1), m.value("depot", false)});
      return !o.X.empty() && o.X.size() == o.S.size() && o.kt.size() == o.ks.size() && !o.marks.empty();
    };
    auto& F = net["fleet"];
    bool ok = true;
    for (auto& b : F["buses"]) {
      FleetBus q;
      q.id = b.value("id", std::string()); q.line = b.value("line", std::string()); q.round = b.value("round", 0); q.to = b.value("to", -1);
      q.cycle = b.value("cycle", 0.0); q.phase = b.value("phase", 0.0);
      ok = ok && way(b["out"], q.out) && way(b["back"], q.back) && q.cycle > 0;
      fleet.buses.push_back(std::move(q));
    }
    if (F.contains("park0") && F["park0"].is_object()) {
      auto& P = F["park0"];
      fleet.parkX = arr<float>(P["X"], bin); fleet.parkY = arr<float>(P["Y"], bin); fleet.parkZ = arr<float>(P["Z"], bin); fleet.parkS = arr<float>(P["S"], bin); fleet.parkS1 = P.value("s1", 0.0);
    }
    fleet.ok = ok && !fleet.buses.empty();
  }
  if (net["rail"].is_object()) {
    auto& r = net["rail"];
    auto& R = rail;
    R.name = r.value("name", std::string("Wolkenspitzbahn"));
    R.line.step = r["step"]; R.line.n = r["n"]; R.line.length = r["length"];
    auto X = arr<float>(r["X"], bin), Y = arr<float>(r["Y"], bin), Z = arr<float>(r["Z"], bin);
    R.line.X.assign(X.begin(), X.end()); R.line.Y.assign(Y.begin(), Y.end()); R.line.Z.assign(Z.begin(), Z.end());
    R.line.index();
    for (auto& s : r["stations"]) R.stations.push_back(readStation(s));
    for (auto& s : r["list"]) for (auto& st : R.stations) if (st.id == s["id"].get<std::string>()) {
      if (s["board"].is_array()) { st.board = dvec2(s["board"][0].get<double>(), s["board"][1].get<double>()); st.hasBoard = true; }
      if (s["exit"].is_array()) { st.exit = dvec3(s["exit"][0].get<double>(), s["exit"][1].get<double>(), s["exit"][2].get<double>()); st.hasExit = true; }
      if (s["name"].is_string()) st.name = s["name"];
    }
    R.tunnels = spans(r["tunnels"]); R.bridges = spans(r["bridges"]);
    for (Span& t : R.tunnels) if (std::fabs(t.s0 - RAIL_MOUTH_OLD) < 1) t.s0 = RAIL_MOUTH;
    for (const auto& [a, b] : {std::pair<double, double>{262, 352}, {3016, 3056}}) {
      RailData::Cut c{a, b, dvec2(1e30), dvec2(-1e30)};
      for (double s = a; s <= b; s += 2) { const Line::P p = R.line.at(s); c.lo = glm::min(c.lo, dvec2(p.x, p.z) - 30.0); c.hi = glm::max(c.hi, dvec2(p.x, p.z) + 30.0); }
      R.cuts.push_back(c);
    }
    if (r["loop"].is_object()) { R.loop.s0 = r["loop"]["s0"]; R.loop.s1 = r["loop"]["s1"]; R.loop.off = r["loop"]["off"]; R.loop.ease = r["loop"]["ease"]; }
    R.V = arr<float>(r["V"], bin); R.T = arr<float>(r["T"], bin);
    R.i0 = r["i0"]; R.i1 = r["i1"]; R.trip = r["trip"]; R.dwellMid = r["dwellMid"]; R.dwellEnd = r["dwellEnd"]; R.dwellBot = r["dwellBot"];
    R.cycle = r["cycle"]; R.tripS0 = r["tripS0"]; R.tripS1 = r["tripS1"];
    for (auto& s : r["stops"]) R.stops.push_back({s["id"].get<std::string>(), s["i"].get<int>()});
    R.units = r.value("units", 2); R.price = r.value("price", 50);
    if (r["car"].is_object()) { auto& c = r["car"]; R.car.len = c["len"]; R.car.half = c["half"]; R.car.hw = c["hw"]; R.car.floor = c["floor"]; R.car.bogie = c["bogie"]; R.car.gap = c["gap"]; R.car.roofTop = c["roofTop"]; }
    if (r["body"].is_object()) { R.bodyFit = mat16(r["body"]["fit"]); R.hasBody = true; }
    if (r["seat"].is_object()) { R.seat = vec3(r["seat"]["p"][0].get<float>(), r["seat"]["p"][1].get<float>(), r["seat"]["p"][2].get<float>()); R.seatYaw = r["seat"]["yaw"]; }
    for (auto& b : r["bogies"]) R.bogies.push_back(vec3(b[0].get<float>(), b[1].get<float>(), b[2].get<float>()));
    if (r.contains("seats") && r["seats"].is_array()) for (auto& q : r["seats"]) if (q.size() >= 4) R.seats.push_back(vec4(q[0].get<float>(), q[1].get<float>(), q[2].get<float>(), q[3].get<float>()));
    if (r.contains("cabin") && r["cabin"].is_object()) {
      auto& c = r["cabin"];
      R.cabin.W = c.value("W", R.cabin.W); R.cabin.HW = c.value("HW", R.cabin.HW); R.cabin.BAYS_Z0 = c.value("BAYS_Z0", R.cabin.BAYS_Z0); R.cabin.BAY = c.value("BAY", R.cabin.BAY);
      R.cabin.CEIL_Y = c.value("CEIL_Y", R.cabin.CEIL_Y); R.cabin.cabZ = c.value("cabZ", R.cabin.cabZ); R.cabin.BAYS_N = c.value("BAYS_N", R.cabin.BAYS_N);
    }
    if (r.contains("passengerLooks")) for (auto& q : r["passengerLooks"]) R.passengerLooks.push_back(q.get<std::string>());
    if (r.contains("passengers") && r["passengers"].is_array()) for (auto& carList : r["passengers"]) {
      std::vector<Transport::RailData::Pax> list;
      for (auto& q : carList) if (q.size() >= 6) list.push_back({q[0].get<int>(), q[1].get<int>(), q[2].get<int>(), q[3].get<int>(), q[4].get<float>(), q[5].get<float>(), q.size() > 6 ? q[6].get<float>() : 0.f, q.size() > 7 ? q[7].get<float>() : 0.5f});
      R.passengers.push_back(std::move(list));
    }
    railModels = r.contains("models") ? &r["models"] : nullptr;
    R.ok = R.line.n > 2 && int(R.V.size()) == R.line.n;
  }
  if (net["express"].is_object()) {
    auto& e = net["express"];
    auto& E = express;
    E.name = e.value("name", std::string("Legacy Express"));
    E.line.ring = true; E.line.step = e["step"]; E.line.n = e["n"]; E.line.length = e["length"];
    auto X = arr<float>(e["X"], bin), Y = arr<float>(e["Y"], bin), Z = arr<float>(e["Z"], bin);
    E.line.X.assign(X.begin(), X.end()); E.line.Y.assign(Y.begin(), Y.end()); E.line.Z.assign(Z.begin(), Z.end());
    E.line.index();
    E.trackOff = e.value("trackOff", 2.3); E.loop = e["loop"]; E.dwell = e.value("dwell", 30.0); E.vmax = e.value("vmax", 125.0); E.price = e.value("price", 75);
    E.fast = e.value("fast", 10.0);
    E.tunnels = spans(e["tunnels"]); E.bridges = spans(e["bridges"]);
    E.V = arr<float>(e["V"], bin); E.T = arr<float>(e["T"], bin);
    if (e.contains("V64") && e["V64"].is_array()) for (const auto& v : e["V64"]) E.V64.push_back(v.get<double>());
    if (E.V64.size() != E.V.size()) { E.V64.assign(E.V.begin(), E.V.end()); SL_WARN("transport: the Legacy Express speed profile only at float precision (re-export the data): it drifts off the web game's timetable online"); }
    for (auto& s : e["stations"]) E.stations.push_back(readStation(s));
    E.ok = E.line.n > 2 && int(E.V.size()) == E.line.n + 1 && !E.stations.empty();
  }
  // grids: lanes (16 m), guardrails (16 m), speed limits (24 m)
  const double LC = 16, PAD = 16;
  for (size_t ri = 0; ri < roads.size(); ri++) {
    const Road& r = roads[ri];
    for (int i = 0; i + 1 < r.n; i++) {
      Seg sg{r.X[size_t(i)], r.Z[size_t(i)], r.X[size_t(i + 1)], r.Z[size_t(i + 1)], int(ri), r.S[size_t(i)]};
      for (int64_t gx = int64_t(std::floor((std::min(sg.ax, sg.bx) - PAD) / LC)); gx <= int64_t(std::floor((std::max(sg.ax, sg.bx) + PAD) / LC)); gx++)
        for (int64_t gz = int64_t(std::floor((std::min(sg.az, sg.bz) - PAD) / LC)); gz <= int64_t(std::floor((std::max(sg.az, sg.bz) + PAD) / LC)); gz++)
          laneGrid_[gkey(gx, gz)].push_back(sg);
    }
    for (int i = 0; i < r.n; i++) limitGrid_[gkey(int64_t(std::floor(r.X[size_t(i)] / 24)), int64_t(std::floor(r.Z[size_t(i)] / 24)))].push_back({int(ri), i});
  }
  findJoints();
  for (size_t k = 0; k < rails.size(); k++) {
    const Guardrail& g = rails[k];
    for (int64_t gx = int64_t(std::floor(std::min(g.ax, g.bx) / 16)); gx <= int64_t(std::floor(std::max(g.ax, g.bx) / 16)); gx++)
      for (int64_t gz = int64_t(std::floor(std::min(g.az, g.bz) / 16)); gz <= int64_t(std::floor(std::max(g.az, g.bz) / 16)); gz++) railGrid_[gkey(gx, gz)].push_back(int(k));
  }
  SL_INFO("transport: %zu roads, %zu bus legs, %zu stops, %zu car parks, %zu guardrail lines, %zu road tunnels, %zu parked cars, %zu car models; rail %s (%zu stations), express %s (%zu stations)",
          roads.size(), legs.size(), stops.size(), lots.size(), rails.size(), tunnels.size(), parked.size(), cars.size(),
          rail.ok ? "ok" : "missing", rail.stations.size(), express.ok ? "ok" : "missing", express.stations.size());
  return !roads.empty();
}

const CarSpec* Transport::car(const std::string& name) const {
  for (auto& c : cars) if (c.name == name) return &c;
  return nullptr;
}

// ---------------------------------------------------------------- road queries
int Transport::openRails(const std::function<bool(double x, double z)>& run) {
  int n = 0;
  std::vector<dvec2> ends;
  for (Guardrail& g : rails) {
    if (g.tunnel || !(run((g.ax + g.bx) / 2, (g.az + g.bz) / 2) || run(g.ax, g.az) || run(g.bx, g.bz))) continue;
    g.offUntil = 1e18; n++;
    ends.push_back({g.ax, g.az}); ends.push_back({g.bx, g.bz});
  }
  for (size_t k = 0; k + 12 <= railSegs.size(); k += 12) for (size_t e = 0; e < 2; e++)
    for (const dvec2& o : ends) if (std::hypot(railSegs[k + e * 4] - o.x, railSegs[k + e * 4 + 2] - o.y) < 0.4) railSegs[k + e * 4 + 3] = std::max(railSegs[k + e * 4 + 3], 0.66f);
  flareRails(ends);
  return n;
}

// The ends left standing beside an opened stretch lead away from the road over their last 8 m, as real ones do: a car
// that drifts through the gap slides along the rail again instead of standing dead at its end
void Transport::flareRails(const std::vector<dvec2>& ends) {
  const size_t n = railSegs.size() / 12;
  std::vector<uint8_t> open(n, 0);
  for (const Guardrail& g : rails) if (g.seg >= 0 && size_t(g.seg) < n && g.offUntil > 1e17) open[size_t(g.seg)] = 1;
  std::unordered_map<int64_t, std::vector<int>> grid;   // (a section by both its ends, 4 m cells)
  auto endAt = [&](size_t k, int e) { return dvec2(railSegs[k * 12 + size_t(e) * 4], railSegs[k * 12 + size_t(e) * 4 + 2]); };
  auto cell = [](const dvec2& p, int dx, int dz) { return gkey(int64_t(std::floor(p.x / 4)) + dx, int64_t(std::floor(p.y / 4)) + dz); };
  for (size_t k = 0; k < n; k++) if (!open[k]) for (int e = 0; e < 2; e++) grid[cell(endAt(k, e), 0, 0)].push_back(int(k) * 2 + e);
  auto find = [&](const dvec2& p, int not_) {   // the standing section that ends at p
    for (int dx = -1; dx <= 1; dx++) for (int dz = -1; dz <= 1; dz++) {
      auto it = grid.find(cell(p, dx, dz));
      if (it == grid.end()) continue;
      for (int q : it->second) if (q / 2 != not_ && glm::length(endAt(size_t(q / 2), q & 1) - p) < 0.4) return q;
    }
    return -1;
  };
  constexpr double OUT = 1.6, LEN = 8;   // m
  std::vector<uint8_t> done(n * 2, 0);
  std::vector<std::vector<int>> linesOf(n);
  for (size_t i = 0; i < rails.size(); i++) if (rails[i].seg >= 0 && size_t(rails[i].seg) < n) linesOf[size_t(rails[i].seg)].push_back(int(i));
  // one end of a section: `off` m out from the road, turned by `slope` (m out a metre toward the gap)
  auto turn = [&](size_t k, int e, bool gapAtB, double off, double slope) {
    float* s = &railSegs[k * 12];
    dvec2 T(s[8 + e * 2], s[9 + e * 2]);
    const double l = glm::length(T);
    if (l < 1e-6 || done[k * 2 + size_t(e)]) return;
    done[k * 2 + size_t(e)] = 1;
    const dvec2 out(-T.y / l, T.x / l), was = endAt(k, e);
    s[e * 4] += float(out.x * off); s[e * 4 + 2] += float(out.y * off);
    T += out * (l * slope * (gapAtB ? 1.0 : -1.0));
    s[8 + e * 2] = float(T.x); s[9 + e * 2] = float(T.y);
    for (int i : linesOf[k]) {
      Guardrail& g = rails[size_t(i)];
      const bool a = std::hypot(g.ax - was.x, g.az - was.y) < std::hypot(g.bx - was.x, g.bz - was.y);
      (a ? g.ax : g.bx) += out.x * off; (a ? g.az : g.bz) += out.y * off;
      const dvec2 at = a ? dvec2(g.ax, g.az) : dvec2(g.bx, g.bz);
      auto& cellOf = railGrid_[gkey(int64_t(std::floor(at.x / 16)), int64_t(std::floor(at.y / 16)))];
      if (std::find(cellOf.begin(), cellOf.end(), i) == cellOf.end()) cellOf.push_back(i);
    }
  };
  for (const dvec2& p : ends) {
    const int q = find(p, -1);
    if (q < 0) continue;
    const size_t k = size_t(q / 2);
    const int e = q & 1;
    if (done[k * 2 + size_t(e)]) continue;
    const dvec2 inner = endAt(k, 1 - e);
    const int q2 = find(inner, int(k));
    const double in = q2 < 0 ? 0 : 0.5;   // (a section on its own: over its own 4 m)
    turn(k, e, e == 1, q2 < 0 ? OUT * 0.5 : OUT, 2 * OUT / LEN);
    if (q2 < 0) continue;
    turn(k, 1 - e, e == 1, OUT * in * in, 2 * OUT / LEN * in);
    turn(size_t(q2 / 2), q2 & 1, (q2 & 1) == 1, OUT * in * in, 2 * OUT / LEN * in);
  }
}

double Transport::laneDistance(double x, double z) const {
  auto it = laneGrid_.find(gkey(int64_t(std::floor(x / 16)), int64_t(std::floor(z / 16))));
  double d = 1e18;
  if (it == laneGrid_.end()) return d;
  for (const Seg& g : it->second) {
    double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = ex * ex + ez * ez;
    if (l2 < 1e-12) l2 = 1;
    double t = clamp(((x - g.ax) * ex + (z - g.az) * ez) / l2, 0, 1);
    d = std::min(d, std::hypot(g.ax + ex * t - x, g.az + ez * t - z));
  }
  return d;
}
Transport::RoadHit Transport::nearestRoad(double x, double z, double maxD) const {
  RoadHit h;
  auto it = laneGrid_.find(gkey(int64_t(std::floor(x / 16)), int64_t(std::floor(z / 16))));
  if (it == laneGrid_.end()) return h;
  for (const Seg& g : it->second) {
    double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = ex * ex + ez * ez;
    if (l2 < 1e-12) l2 = 1;
    double t = clamp(((x - g.ax) * ex + (z - g.az) * ez) / l2, 0, 1);
    double d = std::hypot(g.ax + ex * t - x, g.az + ez * t - z);
    if (d < h.d && d < maxD) { h.d = d; h.road = g.ri; h.s = g.s + std::sqrt(l2) * t; }
  }
  return h;
}
const RoadTunnel* Transport::inRoadTunnel(double x, double z, double y, double pad) const {
  for (const RoadTunnel& t : tunnels) {
    if (x < t.bmin.x || x > t.bmax.x || z < t.bmin.y || z > t.bmax.y) continue;
    for (size_t i = 0; i + 1 < t.pts.size(); i++) {
      const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
      double ex = b.x - a.x, ez = b.z - a.z, l2 = ex * ex + ez * ez;
      if (l2 < 1e-9) continue;
      double u = clamp(((x - a.x) * ex + (z - a.z) * ez) / l2, 0, 1);
      double d = std::hypot(a.x + ex * u - x, a.z + ez * u - z), floor = a.y + (b.y - a.y) * u;
      if (d < t.wi + pad && y > floor - 1.5 && y < floor + t.hc + pad) return &t;
    }
  }
  return nullptr;
}
double Transport::roadTunnelDepth(double x, double y, double z) const {
  double best = 0;
  for (const RoadTunnel& t : tunnels) {
    if (x < t.bmin.x || x > t.bmax.x || z < t.bmin.y || z > t.bmax.y || t.pts.size() < 2) continue;
    // (path.project: the nearest point of the centre line; its arc length from the first sample, pF0 - 3)
    double bestD = 1e30, at = 0, fl = 0, run = 0, total = 0;
    for (size_t i = 0; i + 1 < t.pts.size(); i++) total += std::hypot(t.pts[i + 1].x - t.pts[i].x, t.pts[i + 1].z - t.pts[i].z);
    for (size_t i = 0; i + 1 < t.pts.size(); i++) {
      const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
      const double ex = b.x - a.x, ez = b.z - a.z, l2 = ex * ex + ez * ez, l = std::sqrt(l2);
      if (l2 < 1e-9) continue;
      const double u = clamp(((x - a.x) * ex + (z - a.z) * ez) / l2, 0, 1);
      const double d = std::hypot(a.x + ex * u - x, a.z + ez * u - z);
      if (d < bestD) { bestD = d; at = run + u * l; fl = a.y + (b.y - a.y) * u; }
      run += l;
    }
    if (bestD > t.wi + 0.6 || y > fl + t.hc + 0.6 || y < fl - 3) continue;
    best = std::max(best, std::min(at, total - at));
  }
  return best;
}
void Transport::roadTunnelLamps(const dvec3& p, double every, int n, std::vector<dvec3>& out) const {
  out.clear();
  for (const RoadTunnel& t : tunnels) {
    if (p.x < t.bmin.x - 30 || p.x > t.bmax.x + 30 || p.z < t.bmin.y - 30 || p.z > t.bmax.y + 30 || t.pts.size() < 2) continue;
    std::vector<std::pair<double, dvec3>> all;
    double run = 0, next = every * 0.5;
    for (size_t i = 0; i + 1 < t.pts.size(); i++) {
      const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
      const double l = std::hypot(b.x - a.x, b.z - a.z);
      while (l > 1e-6 && next <= run + l) {
        const double u = (next - run) / l;
        const dvec3 q = a + (b - a) * u + dvec3(0, t.hc - 0.6, 0);
        all.push_back({glm::length(q - p), q});
        next += every;
      }
      run += l;
    }
    // (the nearest first, and only then: is this tube near at all? Asked before, a tube of more than 400 m had no light in
    // its second half)
    std::sort(all.begin(), all.end(), [](const auto& A, const auto& B) { return A.first < B.first; });
    if (all.empty() || all.front().first > 400) continue;
    for (int k = 0; k < n && k < int(all.size()); k++) out.push_back(all[size_t(k)].second);
    return;
  }
}
bool Transport::roadTunnelBehind(const dvec3& p, const dvec3& fwd, double back, dvec3& out) const {
  for (const RoadTunnel& t : tunnels) {
    if (p.x < t.bmin.x || p.x > t.bmax.x || p.z < t.bmin.y || p.z > t.bmax.y || t.pts.size() < 2) continue;
    std::vector<double> S(t.pts.size(), 0);
    for (size_t i = 1; i < t.pts.size(); i++) S[i] = S[i - 1] + std::hypot(t.pts[i].x - t.pts[i - 1].x, t.pts[i].z - t.pts[i - 1].z);
    double bestD = 1e30, at = 0, fl = 0, dirDot = 0;
    for (size_t i = 0; i + 1 < t.pts.size(); i++) {
      const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
      const double ex = b.x - a.x, ez = b.z - a.z, l2 = ex * ex + ez * ez;
      if (l2 < 1e-9) continue;
      const double u = clamp(((p.x - a.x) * ex + (p.z - a.z) * ez) / l2, 0, 1);
      const double d = std::hypot(a.x + ex * u - p.x, a.z + ez * u - p.z);
      if (d < bestD) { bestD = d; at = S[i] + u * (S[i + 1] - S[i]); fl = a.y + (b.y - a.y) * u; dirDot = ex * fwd.x + ez * fwd.z; }
    }
    if (bestD > t.wi + 1 || p.y > fl + t.hc + 1 || p.y < fl - 3) continue;
    const double s = at + (dirDot > 0 ? -back : back), total = S.back();
    // (past an end: on along the end segment, out of the portal)
    size_t i = 0;
    while (i + 2 < t.pts.size() && S[i + 1] < s) i++;
    const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
    const double l = std::max(1e-6, S[i + 1] - S[i]), u = (std::clamp(s, -60.0, total + 60) - S[i]) / l;
    out = a + (b - a) * u;
    return true;
  }
  return false;
}
bool Transport::roadLevel(double x, double z, double& d, double& y) const {
  const auto it = laneGrid_.find(gkey(int64_t(std::floor(x / 16)), int64_t(std::floor(z / 16))));
  if (it == laneGrid_.end()) return false;
  d = 1e18;
  int road = -1;
  for (const Seg& g : it->second) {
    const Road& r = roads[size_t(g.ri)];
    if (r.village) continue;   // (the village's own: world/village.cpp roadCut)
    double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = ex * ex + ez * ez;
    if (l2 < 1e-12) l2 = 1;
    const double t = clamp(((x - g.ax) * ex + (z - g.az) * ez) / l2, 0, 1), q = std::hypot(g.ax + ex * t - x, g.az + ez * t - z);
    if (q >= d) continue;
    d = q;
    const auto up = std::upper_bound(r.S.begin(), r.S.end(), float(g.s) + 1e-3f);
    const size_t i = size_t(std::clamp<int64_t>(int64_t(up - r.S.begin()) - 1, 0, int64_t(r.Y.size()) - 2));
    y = r.Y[i] + (r.Y[i + 1] - r.Y[i]) * t;
    road = g.ri;
  }
  if (road >= 0) y = levelOn(road, onRoad(road, x, z), x, z);
  return d < 1e17;
}
static double arriving(const Transport& T, int ri, const Transport::OnRoad& o, double x, double z);
void Transport::findJoints() {
  joints.clear(); gates.clear();
  for (Lot& L : lots) L.paved = !L.building && L.name == "Autohaus car park";
  for (size_t ri = 0; ri < roads.size(); ri++) {
    const Road& r = roads[ri];
    if (r.n < 6) continue;
    const bool closed = std::hypot(r.X.front() - r.X.back(), r.Z.front() - r.Z.back()) < 1.0f;
    for (int e = 0; e < 2; e++) {
      const size_t i = e ? size_t(r.n - 1) : 0, k = e ? size_t(r.n - 4) : 3;
      const dvec2 at(r.X[i], r.Z[i]);
      if (!closed) {
        int host = -1; double best = ROAD_HALF; OnRoad on;
        for (size_t q = 0; q < roads.size(); q++) if (q != ri) { const OnRoad o = onRoad(int(q), at.x, at.y); if (o.d < best) { best = o.d; host = int(q); on = o; } }
        if (host >= 0) {
          Joint j; j.side = int(ri); j.host = host; j.at = at; j.in = glm::normalize(dvec2(r.X[k], r.Z[k]) - at);
          const double c = on.t.x * j.in.y - on.t.y * j.in.x;
          j.lean = std::max(0.35, std::fabs(c)); j.turn = c > 0 ? 1 : -1;
          const Road& h = roads[size_t(host)];
          const bool ring = std::hypot(h.X.front() - h.X.back(), h.Z.front() - h.Z.back()) < 1.0f;
          j.butt = !ring && std::min(on.s, h.length - on.s) < 4;
          joints.push_back(j);
        }
      }
      for (size_t l = 0; l < lots.size(); l++) if (!lots[l].building && !lots[l].paved && lotInside(lots[l], at.x, at.y) > 0) gates.push_back({int(l), int(ri), at});
    }
  }
  // the roads' own levels there: whoever drives along their middle is on the surface as it is laid (Transport::levelOn)
  // two joined end to end in a sharp bend: the bend itself nearly flat, or its inside would be as steep as a stair
  std::vector<std::vector<float>> was(roads.size()), to(roads.size());
  for (size_t ri = 0; ri < roads.size(); ri++) was[ri] = to[ri] = roads[ri].Y;
  for (const Joint& j : joints) if (j.butt && j.lean > 0.4) {
    Road& r = roads[size_t(j.side)];
    const bool first = std::hypot(r.X.front() - j.at.x, r.Z.front() - j.at.y) < 0.1;
    const float end = first ? r.Y.front() : r.Y.back();
    for (int i = 0; i < r.n; i++) { const double t = first ? r.S[size_t(i)] : r.length - r.S[size_t(i)]; if (t < 18) r.Y[size_t(i)] = float(end + (was[size_t(j.side)][size_t(i)] - end) * smoothstep(0, 18, t)); }
    to[size_t(j.side)] = r.Y;
  }
  for (size_t ri = 0; ri < roads.size(); ri++) for (int i = 0; i < roads[ri].n; i++) {
    const double x = roads[ri].X[size_t(i)], z = roads[ri].Z[size_t(i)];
    bool by = false;
    for (const Joint& j : joints) by |= j.side == int(ri) && !j.butt && std::fabs(j.at.x - x) < 34 && std::fabs(j.at.y - z) < 34;
    for (const LotGate& g : gates) by |= g.road == int(ri) && std::fabs(g.at.x - x) < 34 && std::fabs(g.at.y - z) < 34;
    if (by) { OnRoad o = onRoad(int(ri), x, z); to[ri][size_t(i)] = float(arriving(*this, int(ri), o, x, z)); }
  }
  double most = 0;
  for (size_t ri = 0; ri < roads.size(); ri++) { roads[ri].Y = to[ri]; for (size_t i = 0; i < to[ri].size(); i++) most = std::max(most, double(std::fabs(to[ri][i] - was[ri][i]))); }
  for (Road& l : legs) for (int i = 0; i < l.n; i++) {   // (and the buses' ways over them)
    const double x = l.X[size_t(i)], z = l.Z[size_t(i)];
    double best = 1.5, up = 0;
    for (const Joint& j : joints) if (std::fabs(j.at.x - x) < 34 && std::fabs(j.at.y - z) < 34) for (int q : {j.side, j.host}) {
      const OnRoad o = onRoad(q, x, z);
      if (o.d >= best) continue;
      const Road& r = roads[size_t(q)];
      const size_t k = size_t(std::clamp<int64_t>(int64_t(std::upper_bound(r.S.begin(), r.S.end(), float(o.s) + 1e-3f) - r.S.begin()) - 1, 0, int64_t(r.Y.size()) - 2));
      const double f = clamp((o.s - r.S[k]) / std::max(1e-3, double(r.S[k + 1] - r.S[k])), 0, 1);
      best = o.d; up = (to[size_t(q)][k] - was[size_t(q)][k]) * (1 - f) + (to[size_t(q)][k + 1] - was[size_t(q)][k + 1]) * f;
    }
    l.Y[size_t(i)] += float(up);
  }
  SL_INFO("transport: %zu places where one road runs into another, %zu into a car park (levelled there by up to %.2f m)", joints.size(), gates.size(), most);
}
Transport::OnRoad Transport::onRoad(int ri, double x, double z) const {
  OnRoad o;
  const auto it = laneGrid_.find(gkey(int64_t(std::floor(x / 16)), int64_t(std::floor(z / 16))));
  if (it == laneGrid_.end()) return o;
  const Road& r = roads[size_t(ri)];
  const Seg* at = nullptr; double u = 0, len = 1;
  for (const Seg& g : it->second) {
    if (g.ri != ri) continue;
    const double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = std::max(1e-9, ex * ex + ez * ez), t = clamp(((x - g.ax) * ex + (z - g.az) * ez) / l2, 0, 1), q = std::hypot(g.ax + ex * t - x, g.az + ez * t - z);
    if (q < o.d) { o.d = q; at = &g; u = t; len = std::sqrt(l2); }
  }
  if (!at) return o;
  o.t = dvec2(at->bx - at->ax, at->bz - at->az) / len;
  o.s = double(at->s) + len * u;
  o.lat = (o.t.x * (z - at->az) - o.t.y * (x - at->ax));
  const size_t i = size_t(std::clamp<int64_t>(int64_t(std::upper_bound(r.S.begin(), r.S.end(), at->s + 1e-3f) - r.S.begin()) - 1, 0, int64_t(r.Y.size()) - 2));
  o.y = r.Y[i] + (r.Y[i + 1] - r.Y[i]) * u;
  // (on the inside of a bend the nearest point jumps from one of the road's pieces to the next: beside the middle its level
  // is that of the pieces round it, the more the nearer they are)
  if (o.d > 0.3) {
    double w = 1, sum = o.y;
    for (const Seg& g : it->second) {
      if (g.ri != ri || &g == at || std::fabs(double(g.s) - o.s) > 14) continue;
      const double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = std::max(1e-9, ex * ex + ez * ez), l = std::sqrt(l2), t = ((x - g.ax) * ex + (z - g.az) * ez) / l2, c = clamp(t, 0, 1);
      const double off = (std::hypot(g.ax + ex * c - x, g.az + ez * c - z) - o.d) / (0.12 * o.d);
      if (off > 5) continue;
      const size_t k = size_t(std::clamp<int64_t>(int64_t(std::upper_bound(r.S.begin(), r.S.end(), g.s + 1e-3f) - r.S.begin()) - 1, 0, int64_t(r.Y.size()) - 2));
      const double v = std::exp(-off);
      sum += (r.Y[k] + (r.Y[k + 1] - r.Y[k]) * clamp(t, -4 / l, 1 + 4 / l)) * v; w += v;
    }
    o.y = sum / w;
  }
  return o;
}
// road `ri` by itself, made to arrive at the level of the road (or the car park) it runs into: what it is off there, it
// makes good over a few metres
static double arriving(const Transport& T, int ri, const Transport::OnRoad& o, double x, double z) {
  constexpr double HALF = Transport::ROAD_HALF;
  const Road& r = T.roads[size_t(ri)];
  auto level = [&](double s) {
    s = clamp(s, 0, r.length);
    const size_t i = size_t(std::clamp<int64_t>(int64_t(std::upper_bound(r.S.begin(), r.S.end(), float(s)) - r.S.begin()) - 1, 0, int64_t(r.Y.size()) - 2));
    return r.Y[i] + (r.Y[i + 1] - r.Y[i]) * clamp((s - r.S[i]) / std::max(1e-3, double(r.S[i + 1] - r.S[i])), 0, 1);
  };
  auto first = [&](const dvec2& at) { return std::hypot(r.X.front() - at.x, r.Z.front() - at.y) < 0.1; };
  double y = o.y;
  for (const Transport::Joint& j : T.joints) {
    if (j.side != ri || j.butt || std::fabs(j.at.x - x) > 34 || std::fabs(j.at.y - z) > 34) continue;
    const Transport::OnRoad h = T.onRoad(j.host, x, z);
    if (h.d > 17) continue;
    if (h.d <= HALF) return h.y;
    const double back = (h.d - HALF) / j.lean;   // (to where this line of it comes to the other's edge)
    // (at a sharp angle the two lie close beside each other for long: on one level as far as that)
    y += (h.y - level(o.s + (first(j.at) ? -back : back))) * (1 - smoothstep(HALF + 5.5 * clamp((0.8 - j.lean) / 0.35, 0, 1), 17, h.d));
  }
  for (const Transport::LotGate& g : T.gates) {
    if (g.road != ri || std::fabs(g.at.x - x) > 34 || std::fabs(g.at.y - z) > 34) continue;
    const Lot& L = T.lots[size_t(g.lot)];
    const double out = -T.lotInside(L, x, z);
    if (out > 16) continue;
    if (out <= 0) return L.y;
    y += (L.y - level(o.s + (first(g.at) ? -out : out))) * (1 - smoothstep(0, 16, out));
  }
  return y;
}
double Transport::levelOn(int ri, const OnRoad& o, double x, double z) const {
  // (each road and car park by its own up to its edges, in the corners between them the more the nearer it is. On the
  // inside of a sharp bend where two are joined end to end, one runs over into the other from middle to middle)
  int near[10], n = 1; bool bend = false;
  near[0] = ri;
  auto add = [&](int q) { if (n < 10 && std::find(near, near + n, q) == near + n) near[n++] = q; };
  for (const Joint& j : joints) if (std::fabs(j.at.x - x) < 34 && std::fabs(j.at.y - z) < 34) { add(j.side); add(j.host); bend |= j.butt && j.lean > 0.4; }
  double w = 0, sum = 0;
  for (int k = 0; k < n; k++) {
    const OnRoad q = k ? onRoad(near[k], x, z) : o;
    if (k && q.d > 16) continue;
    const double a = bend ? q.d : std::max(0.0, q.d - ROAD_HALF), v = 1 / (0.01 + a * a * a * a);
    sum += arriving(*this, near[k], q, x, z) * v; w += v;
  }
  for (const LotGate& g : gates) if (std::find(near, near + n, g.road) != near + n && std::fabs(g.at.x - x) < 34 && std::fabs(g.at.y - z) < 34) {
    const Lot& L = lots[size_t(g.lot)];
    const double a = std::max(0.0, -lotInside(L, x, z)), v = 1 / (0.01 + a * a * a * a);
    if (a < 16) { sum += L.y * v; w += v; }
  }
  return sum / w;
}
double Transport::lotInside(const Lot& L, double x, double z) const {
  const double u = std::fabs((x - L.x) * L.ux + (z - L.z) * L.uz) - L.hw, v = std::fabs((x - L.x) * L.vx + (z - L.z) * L.vz) - L.hd, R = 2.5;   // (its corners ploughed round)
  double in = R - std::hypot(std::max(0.0, u + R), std::max(0.0, v + R)) - std::min(0.0, std::max(u + R, v + R));
  if (in < -6) return in;
  // (a road that passes below or above it: the slope down to that one begins 14 m from its middle, so the corner of the car
  // park that hangs over it lies under the snow)
  if (const auto it = laneGrid_.find(gkey(int64_t(std::floor(x / 16)), int64_t(std::floor(z / 16)))); it != laneGrid_.end())
    for (const Seg& g : it->second) {
      const double ex = g.bx - g.ax, ez = g.bz - g.az, t = clamp(((x - g.ax) * ex + (z - g.az) * ez) / std::max(1e-9, ex * ex + ez * ez), 0, 1), d = std::hypot(g.ax + ex * t - x, g.az + ez * t - z);
      if (d - 14 >= in) continue;
      const Road& r = roads[size_t(g.ri)];
      if (std::fabs(r.Y[size_t(std::clamp(r.indexAt(g.s + 0.01), 0, r.n - 1))] - L.y) < 1.2) continue;
      bool own = false;
      for (const LotGate& q : gates) own |= q.road == g.ri && &lots[size_t(q.lot)] == &L;
      if (!own) in = d - 14;
    }
  return in;
}
namespace {
// a corner's rounding between two edges a and b metres away (outside them)
double rounded(double a, double b) { return -(std::max(Transport::KERB, std::min(a, b)) - std::hypot(std::max(0.0, Transport::KERB - a), std::max(0.0, Transport::KERB - b))); }
}
double Transport::corners(double x, double z, double one) const {
  auto arm = [&](const Joint& j) { const Road& h = roads[size_t(j.host)]; const bool first = std::hypot(h.X.front() - j.at.x, h.Z.front() - j.at.y) < std::hypot(h.X.back() - j.at.x, h.Z.back() - j.at.y);
    return glm::normalize(first ? dvec2(h.X[3], h.Z[3]) - j.at : dvec2(h.X[size_t(h.n - 4)], h.Z[size_t(h.n - 4)]) - j.at); };   // (the way the host leads off from a joint end to end)
  double e = one;
  for (const Joint& j : joints) {
    if (std::fabs(j.at.x - x) > 34 || std::fabs(j.at.y - z) > 34 || (j.butt && j.lean < 0.4)) continue;
    const OnRoad h = onRoad(j.host, x, z), s = onRoad(j.side, x, z);
    if (h.d > ROAD_HALF + KERB || s.d > ROAD_HALF + KERB || h.lat * j.turn < 0 || (j.butt && s.lat * onRoad(j.side, j.at.x + arm(j).x * 6, j.at.y + arm(j).y * 6).lat < 0)) continue;   // (end to end: the inside of the bend alone)
    e = std::max(e, rounded(h.d - ROAD_HALF, s.d - ROAD_HALF));
  }
  return e;
}
double Transport::asphaltGap(double x, double z) const {
  const double d = laneDistance(x, z) - ROAD_HALF;
  return d > KERB ? d : -corners(x, z, -d);   // (on the lanes as well: no jump where the lane's edge runs through a rounded corner)
}
double Transport::inside(double x, double z, double* single) const {
  double one = ROAD_HALF - laneDistance(x, z), e = corners(x, z, one);
  for (size_t l = 0; l < lots.size(); l++) {
    const Lot& L = lots[l];
    if (L.building || L.paved || std::fabs(L.x - x) > L.hw + L.hd + 12 || std::fabs(L.z - z) > L.hw + L.hd + 12) continue;
    const double in = lotInside(L, x, z);
    one = std::max(one, in); e = std::max(e, in);
    if (in > -KERB) for (const LotGate& g : gates) if (g.lot == int(l)) { const OnRoad s = onRoad(g.road, x, z); if (s.d < ROAD_HALF + KERB) e = std::max(e, rounded(-in, s.d - ROAD_HALF)); }
  }
  if (single) *single = one;
  return e;
}
double Transport::ownLane(int ri, double x, double z) const {
  double k = 1;
  for (const Joint& j : joints) {
    if (j.side != ri || j.butt || std::fabs(j.at.x - x) > 34 || std::fabs(j.at.y - z) > 34) continue;
    k = std::min(k, smoothstep(9.0, 15.0, onRoad(j.host, x, z).d));
  }
  return k;
}
bool Transport::tunnelFloor(double x, double z, double y) const {
  constexpr double PAD = 2.2;
  for (const RoadTunnel& t : tunnels) {
    if (x < t.bmin.x - PAD - t.wi || x > t.bmax.x + PAD + t.wi || z < t.bmin.y - PAD - t.wi || z > t.bmax.y + PAD + t.wi) continue;
    for (size_t i = 0; i + 1 < t.pts.size(); i++) {
      const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
      const double ex = b.x - a.x, ez = b.z - a.z, l2 = std::max(1e-9, ex * ex + ez * ez), u = clamp(((x - a.x) * ex + (z - a.z) * ez) / l2, 0, 1);
      if (std::hypot(a.x + ex * u - x, a.z + ez * u - z) < t.wi + PAD && y < a.y + (b.y - a.y) * u + t.hc + 0.5) return true;
    }
  }
  return false;
}
bool Transport::overTunnel(double x, double z, double pad) const {
  for (const RoadTunnel& t : tunnels) {
    if (x < t.bmin.x - pad || x > t.bmax.x + pad || z < t.bmin.y - pad || z > t.bmax.y + pad) continue;
    for (size_t i = 0; i + 1 < t.pts.size(); i++) {
      const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
      const double ex = b.x - a.x, ez = b.z - a.z, l2 = std::max(1e-9, ex * ex + ez * ez), u = clamp(((x - a.x) * ex + (z - a.z) * ez) / l2, 0, 1);
      if (std::hypot(a.x + ex * u - x, a.z + ez * u - z) < t.wi + pad) return true;
    }
  }
  return false;
}
double Transport::roadSurface(const World& world, double x, double z, double mesh, double yHint) const {
  if (roads.empty()) return std::nan("");
  double exactHeight = std::nan("");
  auto exact = [&]() { if (std::isnan(exactHeight)) exactHeight = world.height(x, z); return exactHeight; };
  // in a road tunnel (below its crown: the mountain over it is ridden from above), the tube's floor
  for (const RoadTunnel& t : tunnels) {
    if (x < t.bmin.x || x > t.bmax.x || z < t.bmin.y || z > t.bmax.y) continue;
    // (its nearest piece: in a bend no piece is square to the outer lane's wedge between two of them, and whoever drove
    // through it was up on the mountain for a moment)
    double d = 1e9, floor = 0; bool beyond = false;
    for (size_t i = 0; i + 1 < t.pts.size(); i++) {
      const dvec3 &a = t.pts[i], &b = t.pts[i + 1];
      const double ex = b.x - a.x, ez = b.z - a.z, l2 = ex * ex + ez * ez;
      if (l2 < 1e-9) continue;
      const double v = ((x - a.x) * ex + (z - a.z) * ez) / l2, u = clamp(v, 0, 1), q = std::hypot(a.x + ex * u - x, a.z + ez * u - z);
      if (q < d) { d = q; floor = a.y + (b.y - a.y) * u; beyond = (v < 0 && i == 0) || (v > 1 && i + 2 == t.pts.size()); }
    }
    if (beyond) continue;
    // (whoever is nearer the slope over a shallow tunnel than its road stands on the slope, not down in the tube)
    if (d < t.wi + 3 && yHint < floor + t.hc + 1.2 && floor < exact() - 1.0 && (mesh - floor < 3 || yHint < std::max(floor + 2.6, mesh - 0.6))) return floor + 0.035;
  }
  double d = laneDistance(x, z);
  if (d > ROAD_HALF && d < ROAD_HALF + KERB)   // (the rounded corners of a junction)
    for (const Joint& j : joints) if (std::fabs(j.at.x - x) < 30 && std::fabs(j.at.y - z) < 30) { d = std::min(d, std::max(ROAD_HALF, ROAD_HALF - inside(x, z))); break; }
  if (d > ROAD_HALF + 2) return std::nan("");
  double r = exact() + 0.035;
  {   // (the ground is held 12 cm under the road: World::height)
    double ld = 0, ly = 0;
    if (roadLevel(x, z, ld, ly) && std::min(ld, d) <= ROAD_HALF + 2) {
      const double over = exact() - (ly - 0.12);
      // (at a tunnel's mouth the foot of the cliff stands a hand's breadth across the lanes: whoever drives here is on the road)
      // (and beside a gorge the exact height may already be the gorge's, where the drawn snow still carries the road)
      if (std::fabs(over) < 0.35 || std::fabs(mesh - (ly - 0.12)) < 0.20 || (over > 0 && ld <= ROAD_HALF + 0.5 && yHint < ly + 2.2)) r = ly + 0.04;
    }
  }
  if (d > ROAD_HALF + 0.5) r += (mesh - r) * clamp((d - ROAD_HALF - 0.5) / 1.5, 0, 1);
  // (over a tunnel's mouth the ground falls to the road like a cliff and the drawn snow, 2 m a triangle, spans it: who
  // stands on the snow up there stays on it; cars ask from 1 to 1.5 m over their wheels, so not nearer than that)
  if (mesh - r > 1.9 && yHint > mesh - 0.3) return std::nan("");
  return r;
}
bool Transport::inMouth(double x, double z, double reach) const {
  const auto it = laneGrid_.find(gkey(int64_t(std::floor(x / 16)), int64_t(std::floor(z / 16))));
  if (it == laneGrid_.end()) return false;
  // the nearest point of each road here; one that ends across the way (the far side of a junction) does not count
  int first = -1;
  for (const Seg& g : it->second) {
    if (g.ri == first) continue;
    const double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = std::max(1e-9, ex * ex + ez * ez), t0 = ((x - g.ax) * ex + (z - g.az) * ez) / l2, t = clamp(t0, 0, 1);
    if (std::hypot(g.ax + ex * t - x, g.az + ez * t - z) > reach) continue;
    const Road& r = roads[size_t(g.ri)];
    const bool start = g.ax == r.X[0] && g.az == r.Z[0], end = g.bx == r.X[size_t(r.n - 1)] && g.bz == r.Z[size_t(r.n - 1)];
    if ((start && t0 < 0) || (end && t0 > 1)) continue;
    if (first >= 0) return true;
    first = g.ri;
  }
  return false;
}
bool Transport::onTarmac(double x, double z) const {
  if (roads.empty()) return false;
  if (laneDistance(x, z) < ROAD_HALF + 0.9) return true;
  for (const Lot& L : lots) {
    double dx = x - L.x, dz = z - L.z;
    if (std::fabs(dx * L.ux + dz * L.uz) < L.hw + 0.5 && std::fabs(dx * L.vx + dz * L.vz) < L.hd + 0.5) return true;
    if (std::hypot(x - L.ex, z - L.ez) < 8) return true;
  }
  for (const dvec2& j : junctions) if (std::fabs(j.x - x) < 10 && std::fabs(j.y - z) < 10) return true;
  for (const dvec3& lb : laybys) {
    double fx = std::sin(lb.z), fz = std::cos(lb.z), dx = x - lb.x, dz = z - lb.y;
    if (std::fabs(dx * fx + dz * fz) < 10 && std::fabs(dx * fz - dz * fx) < 3) return true;
  }
  return false;
}
int Transport::speedLimitAt(double x, double z, double maxD) const {
  int64_t cx = int64_t(std::floor(x / 24)), cz = int64_t(std::floor(z / 24));
  double bd = maxD + 2.2;
  int br = -1, bi = 0;
  for (int64_t gx = cx - 1; gx <= cx + 1; gx++)
    for (int64_t gz = cz - 1; gz <= cz + 1; gz++) {
      auto it = limitGrid_.find(gkey(gx, gz));
      if (it == limitGrid_.end()) continue;
      for (auto& [ri, i] : it->second) {
        const Road& r = roads[size_t(ri)];
        double d = std::hypot(r.X[size_t(i)] - x, r.Z[size_t(i)] - z);
        if (d < bd) { bd = d; br = ri; bi = i; }
      }
    }
  if (br < 0 || roads[size_t(br)].kmh.empty()) return 0;
  return roads[size_t(br)].kmh[size_t(bi)];
}
const std::vector<int>* Transport::railsNear(double x, double z) const {
  auto it = railGrid_.find(gkey(int64_t(std::floor(x / 16)), int64_t(std::floor(z / 16))));
  return it == railGrid_.end() ? nullptr : &it->second;
}

// ---------------------------------------------------------------- track decks
bool Transport::inRailTunnel(double s) const {
  for (const Span& t : rail.tunnels) if (s > t.s0 && s < t.s1) return true;
  return false;
}
bool Transport::inExpressTunnel(double s) const {
  double L = express.line.length;
  for (const Span& t : express.tunnels) {
    double w = express.line.wrap(s);
    if ((w > t.s0 && w < t.s1) || (w - L > t.s0 && w - L < t.s1)) return true;
  }
  return false;
}
double Transport::loopOffset(double s) const {
  const auto& P = rail.loop;
  if (s <= P.s0 || s >= P.s1) return 0;
  return P.off * smoothstep(P.s0, P.s0 + P.ease, s) * (1 - smoothstep(P.s1 - P.ease, P.s1, s));
}
void Transport::readRailLine(const nlohmann::json& net, const std::vector<uint8_t>& bin, Line& line, std::vector<RailStop>& stops) {
  if (!net.contains("rail") || !net["rail"].is_object()) return;
  const auto& r = net["rail"];
  line.step = r["step"]; line.n = r["n"]; line.length = r["length"];
  auto X = arr<float>(r["X"], bin), Y = arr<float>(r["Y"], bin), Z = arr<float>(r["Z"], bin);
  line.X.assign(X.begin(), X.end()); line.Y.assign(Y.begin(), Y.end()); line.Z.assign(Z.begin(), Z.end());
  line.index();
  for (auto& s : r["stations"]) { const Station st = readStation(s); stops.push_back({st.s0, st.s1, st.side}); }
}
std::vector<Span> Transport::readExpressLine(const nlohmann::json& net, const std::vector<uint8_t>& bin, Line& line) {
  if (!net.contains("express") || !net["express"].is_object()) return {};
  const auto& e = net["express"];
  line.ring = true; line.step = e["step"]; line.n = e["n"]; line.length = e["length"];
  auto X = arr<float>(e["X"], bin), Y = arr<float>(e["Y"], bin), Z = arr<float>(e["Z"], bin);
  line.X.assign(X.begin(), X.end()); line.Y.assign(Y.begin(), Y.end()); line.Z.assign(Z.begin(), Z.end());
  line.index();
  return spans(e["bridges"]);
}
// where the ground, as it is with everything on it, lies over the open line: short pieces to cut free (railCut)
void Transport::clearExpress(const std::function<double(double, double)>& ground) {
  if (!express.ok) return;
  const Line& L = express.line;
  express.cuts.clear();
  express.cutGrid.clear();
  auto open = [&](double s) {
    if (inExpressTunnel(s) || inExpressTunnel(s - 5) || inExpressTunnel(s + 5)) return false;
    for (const Station& st : express.stations) for (double w : {L.wrap(s), L.wrap(s) - L.length}) if (std::fabs(w - st.s) < 124) return false;   // (their ground is laid out with the platforms, 240 m long)
    for (const Span& b : express.bridges) for (double w : {L.wrap(s), L.wrap(s) - L.length}) if (w > b.s0 && w < b.s1) return false;
    return true;
  };
  std::vector<std::pair<double, double>> found;
  for (double s = 0; s < L.length; s += 4) {
    if (!open(s)) continue;
    const Line::P p = L.at(s);
    bool over = false;
    for (double o : {-5.0, -2.3, 0.0, 2.3, 5.0}) if (ground(p.x - p.dz * o, p.z + p.dx * o) > p.y - 0.45) { over = true; break; }
    if (!over) continue;
    if (!found.empty() && s - found.back().second < 30) found.back().second = s; else found.push_back({s, s});
  }
  for (auto [a, b] : found) {
    // (room for the ends to run out, but never into a tunnel's hill)
    double s0 = a, s1 = b;
    for (int k = 0; k < 7 && open(s0 - 2) && s0 > 2; k++) s0 -= 2;
    for (int k = 0; k < 7 && open(s1 + 2) && s1 < L.length - 2; k++) s1 += 2;
    RailData::Cut c; c.s0 = s0; c.s1 = s1; c.lo = dvec2(1e18); c.hi = dvec2(-1e18);
    for (double s = s0; s <= s1 + 0.01; s += 2) { const Line::P p = L.at(std::min(s, s1)); c.lo = glm::min(c.lo, dvec2(p.x, p.z) - 26.0); c.hi = glm::max(c.hi, dvec2(p.x, p.z) + 26.0); }
    express.cuts.push_back(c);
  }
  for (size_t k = 0; k < express.cuts.size(); k++) {
    const RailData::Cut& c = express.cuts[k];
    for (int64_t gx = int64_t(std::floor(c.lo.x / 128)); gx <= int64_t(std::floor(c.hi.x / 128)); gx++)
      for (int64_t gz = int64_t(std::floor(c.lo.y / 128)); gz <= int64_t(std::floor(c.hi.y / 128)); gz++) express.cutGrid[gkey(gx, gz)].push_back(int(k));
  }
  std::string where;
  for (const auto& c : express.cuts) where += (where.empty() ? "" : ", ") + std::to_string(int(c.s0)) + "-" + std::to_string(int(c.s1));
  SL_INFO("transport: the Express's line cut free of the ground in %zu places%s%s", express.cuts.size(), where.empty() ? "" : ": ", where.c_str());
}
// (railroute.js shapeRoadbed, once more over the ground as it is now) a cutting down to the line's bed, steeper towards the
// tunnel's mouth, and behind the portal a slope back up to the hillside
double Transport::railCut(double x, double z, double h) const {
  for (const RailData::Cut& c : rail.cuts) {
    if (x < c.lo.x || x > c.hi.x || z < c.lo.y || z > c.hi.y) continue;
    const Line& L = rail.line;
    double bd = 1e18, s = 0, lat = 0;
    const int i0 = std::max(0, int(c.s0 / L.step)), i1 = std::min(L.n - 2, int(c.s1 / L.step));
    for (int i = i0; i <= i1; i++) {
      const double ax = L.X[size_t(i)], az = L.Z[size_t(i)], ex = L.X[size_t(i + 1)] - ax, ez = L.Z[size_t(i + 1)] - az;
      const double t = clamp(((x - ax) * ex + (z - az) * ez) / std::max(1e-9, ex * ex + ez * ez), 0, 1), dx = x - ax - ex * t, dz = z - az - ez * t;
      if (const double d = dx * dx + dz * dz; d < bd) { bd = d; s = (i + t) * L.step; lat = -dx * ez + dz * ex; }
    }
    const double d = std::sqrt(bd);
    if (d > 30 || s <= c.s0 + 0.01 || s >= c.s1 - 0.01) continue;
    const double y = L.at(s).y;
    if (c.s0 < RAIL_MOUTH && c.s1 > RAIL_MOUTH) {
      const double in = s - RAIL_MOUTH;
      if (in < 3.2) {
        const double k = clamp(1 + in / 30, 0, 1);
        return std::min(h, y - 0.72 + std::max(0.0, d - 4.2 - 2.6 * k) * (0.9 + 1.1 * k * k));
      }
      return std::min(h, y + 9.2 + (in - 3.2) * 1.3 + std::max(0.0, d - 11.8) * 2.0);
    }
    const double wide = lat > 0 ? 3.4 * (1 - smoothstep(3040, 3050, s)) : 0;   // (beside the platform's end)
    return std::min(h, y - 0.72 + std::max(0.0, d - 4.2 - wide) * 0.9);
  }
  if (express.cutGrid.empty()) return h;
  const auto cell = express.cutGrid.find(gkey(int64_t(std::floor(x / 128)), int64_t(std::floor(z / 128))));
  if (cell == express.cutGrid.end()) return h;
  for (int k : cell->second) {
    const RailData::Cut& c = express.cuts[size_t(k)];
    if (x < c.lo.x || x > c.hi.x || z < c.lo.y || z > c.hi.y) continue;
    const Line::Near n = express.line.nearest(x, z, 26);
    const double s = express.line.wrap(n.s);
    if (n.d > 26 || s <= c.s0 || s >= c.s1) continue;
    // (down to under the ballast of both tracks, then up to the hillside; the ends run out into the ground as it is)
    double cut = express.line.at(s).y - 0.72 + std::max(0.0, n.d - express.trackOff - 3.2) * 0.9;
    // (under a ski bridge the gallery has its own floor and walls: the ground keeps out of both)
    for (const Span& b : express.covered) if (s > b.s0 && s < b.s1) {
      const double in = smoothstep(0, 3, std::min(s - b.s0, b.s1 - s)), room = express.line.at(s).y - 1.7 + std::max(0.0, n.d - 7.6) * 2.2;
      cut += (std::min(cut, room) - cut) * in;
    }
    const double e = smoothstep(0, 9, std::min(s - c.s0, c.s1 - s));
    if (h > cut) h += (cut - h) * e;
  }
  return h;
}
// railroute.js railDeckHeight: the ballast bed, sleepers, the tunnels' slab, the viaducts' decks, the platforms
double Transport::railDeckHeight(double x, double z) const {
  if (!rail.ok) return std::nan("");
  Line::Near n = rail.line.nearest(x, z, 10);
  if (n.d > 10) return std::nan("");
  double s = n.s;
  Line::P p = rail.line.at(s);
  double lat = (x - p.x) * -p.dz + (z - p.z) * p.dx;
  bool slab = inRailTunnel(s);
  auto trackTop = [&](double a, bool sl) -> double {
    if (a <= 1.05) return -0.17;
    if (sl) return a <= 1.9 ? -0.25 : std::nan("");
    if (a <= 1.45) return -0.19;
    return a <= 2.4 ? -0.19 - (a - 1.45) * 0.56 : std::nan("");
  };
  double top = trackTop(std::fabs(lat), slab);
  double off = loopOffset(s);
  if (off != 0) { double t2 = trackTop(std::fabs(lat - off), false); if (!std::isnan(t2) && (std::isnan(top) || t2 > top)) top = t2; }
  bool bridge = false;
  for (const Span& b : rail.bridges) if (s > b.s0 && s < b.s1) bridge = true;
  if (!slab && bridge && std::fabs(lat) <= 2.7 && (std::isnan(top) || top < -0.4)) top = -0.4;
  for (const Station& st : rail.stations) {
    if (st.underground || s < st.s0 + 1.6 || s > st.s1 - 1.6) continue;
    if (const double e = std::max(st.s0 + 4 - s, s - (st.s1 - 4)); e > 0) {   // (the ramps at its ends)
      if (const double l = lat * st.side; l >= 1.80 && l <= 5.95) top = PLATFORM_TOP - (PLATFORM_TOP + 0.30) * e / 2.4;
      continue;
    }
    double l = lat * st.side;
    if (l >= 1.70 && l <= 5.95) top = PLATFORM_TOP;
  }
  return std::isnan(top) ? top : p.y + top;
}
// expressroute.js expressDeckHeight
double Transport::expressDeckHeight(double x, double z) const {
  if (!express.ok) return std::nan("");
  Line::Near n = express.line.nearest(x, z, 7.5);
  if (n.d > 7.5) return std::nan("");
  double s = n.s;
  if (inExpressTunnel(s)) return std::nan("");
  Line::P p = express.line.at(s);
  double lat = (x - p.x) * -p.dz + (z - p.z) * p.dx, a = std::fabs(lat), TO = express.trackOff, t = std::fabs(a - TO);
  bool bridge = false;
  double w = express.line.wrap(s), L = express.line.length;
  for (const Span& b : express.bridges) if ((w > b.s0 && w < b.s1) || (w - L > b.s0 && w - L < b.s1)) bridge = true;
  double top = std::nan("");
  if (bridge) { if (a <= 6.6) top = t <= 1.2 ? -0.17 : t <= 1.5 || a < TO ? -0.20 : -0.55; }
  else if (a <= TO + 2.4) top = t <= 1.2 ? -0.17 : a <= TO + 1.45 ? -0.19 : -0.19 - (a - TO - 1.45) * 0.56;
  else if (std::fabs(a - TO - 3.9) <= 0.3) top = -0.5;
  return std::isnan(top) ? top : p.y + top;
}

} // namespace sl
