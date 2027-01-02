// What the car runs into (Dec 31 2026, the user: "the guardrails break too easily, make crashing more realistic"). Until
// then every hit was a rule: slower than 30 km/h nothing, up to 70 a knock, over it a crash that took four fifths of the
// speed and turned the car some way or other; a guard rail was a wall that went to pieces at a touch of 15 degrees.
// Now it is mechanics. Every hit is an impulse at the place that touches: the car is thrown back, turned about the corner
// it hit with, slides along what it hit. A guard rail gives (world/rail_bend): it takes the speed out of the car over
// the decimetres it is pushed out of line, leads it along and stays bent; it tears only when it can give no more. What a
// hit costs follows from the one thing that counts in life too: by how much it changed the car's speed at once.
#include "core/log.h"
#include "game/drive.h"
#include "world/scenery.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace sl {

namespace {
constexpr double KNOCK_V = 30 / 3.6, GONE = 90;
constexpr double BREAK_V = 8 / 3.6;     // world/breakables.js BREAK_V: a little pole knocked flying (slower: just a bump)
constexpr double BEAM = 0.12;           // m the bumper stands off the beam's line
constexpr double GIVES = 0.06;          // m the beam springs back
constexpr double HOLDS = 1.15;          // m out of line, then it tears
constexpr double RAIL_MU = 0.27;
double railForce(double bent) { return 50e3 + 500e3 * bent; }   // N to push it further: posts leaning, then the beam's pull

using On = VehicleEvent::On;

// drive.js obb(): two boxes overlapping -> normal (from B to A), depth, a contact point
struct BoxHit { double nx, nz, depth, px, pz; };
bool boxesTouch(const Obb& A, const Obb& B, BoxHit& h) {
  double axes[4][2] = {{std::sin(A.yaw), std::cos(A.yaw)}, {std::cos(A.yaw), -std::sin(A.yaw)}, {std::sin(B.yaw), std::cos(B.yaw)}, {std::cos(B.yaw), -std::sin(B.yaw)}};
  double dx = A.x - B.x, dz = A.z - B.z;
  auto rad = [](const Obb& o, double ax, double az) { return o.hd * std::fabs(std::sin(o.yaw) * ax + std::cos(o.yaw) * az) + o.hw * std::fabs(std::cos(o.yaw) * ax - std::sin(o.yaw) * az); };
  double best = 1e30;
  h.nx = h.nz = 0;
  for (auto& a : axes) {
    double dist = dx * a[0] + dz * a[1], ov = rad(A, a[0], a[1]) + rad(B, a[0], a[1]) - std::fabs(dist);
    if (ov <= 0) return false;
    if (ov < best) { best = ov; double sg = dist >= 0 ? 1 : -1; h.nx = a[0] * sg; h.nz = a[1] * sg; }
  }
  auto inside = [](const Obb& o, double x, double z) { double lx = x - o.x, lz = z - o.z; return std::fabs(lx * std::sin(o.yaw) + lz * std::cos(o.yaw)) <= o.hd && std::fabs(lx * std::cos(o.yaw) - lz * std::sin(o.yaw)) <= o.hw; };
  auto corners = [](const Obb& o, double out[4][2]) { double f[2] = {std::sin(o.yaw), std::cos(o.yaw)}, r[2] = {std::cos(o.yaw), -std::sin(o.yaw)}; int k = 0; for (int a : {-1, 1}) for (int b : {-1, 1}) { out[k][0] = o.x + f[0] * o.hd * a + r[0] * o.hw * b; out[k][1] = o.z + f[1] * o.hd * a + r[1] * o.hw * b; k++; } };
  double cA[4][2], cB[4][2];
  corners(A, cA); corners(B, cB);
  double px = 0, pz = 0; int n = 0;
  for (auto& c : cA) if (inside(B, c[0], c[1])) { px += c[0]; pz += c[1]; n++; }
  if (!n) for (auto& c : cB) if (inside(A, c[0], c[1])) { px += c[0]; pz += c[1]; n++; }
  if (!n) { px = (A.x + B.x) / 2; pz = (A.z + B.z) / 2; n = 1; }
  h.depth = best; h.px = px / n; h.pz = pz / n;
  return true;
}

/// per cent of the car a blow costs that changes its speed by dv m/s at once
double costs(double dv) {
  // (Jan 1 2027, the user: "cars break way too early": a good deal tougher, a blow at 100 km/h takes a fifth of it)
  static const double T[][2] = {{0, 0}, {18, 0}, {35, 1}, {50, 3}, {70, 8}, {100, 20}, {130, 38}, {160, 60}, {200, 100}};
  const double k = dv * 3.6;
  for (size_t i = 1; i < sizeof T / sizeof T[0]; i++) if (k < T[i][0]) return T[i - 1][1] + (T[i][1] - T[i - 1][1]) * (k - T[i - 1][0]) / (T[i][0] - T[i - 1][0]);
  return 100;
}
} // namespace

struct Drive::Touch { double x = 0, z = 0, nx = 0, nz = 0, depth = 0, mu = 0.45, harm = 1; On on = On::Wall; };
struct Drive::RailTouch { int rail = -1; double nx = 0, nz = 0, out = 0, bent = 0, pen = 0; bool stiff = false; };   // (out: -1 the car on its inner side, 1 on its outer one)

double Drive::turnMass() const { return d_.spec->mass * (4 * d_.half * d_.half + d_.w * d_.w) / 12; }

// into the mountain: the ground ahead rising steeper than ~40 degrees is a bank of snow the nose digs into
void Drive::terrainHit(double g1) {
  D& d = d_;
  if (d.air || d.crash) return;
  const double sp = std::hypot(d.vx, d.vz);
  if (sp < 4) return;
  const double dx = d.vx / sp, dz = d.vz / sp, ahead = d.half + 0.6;
  const double hint = world_.roadGap && world_.roadGap(d.x, d.z) < 6 ? 1.5 : 4;   // (on a road never the slope over a tunnel's mouth)
  const double gA = (world_.groundHeight(d.x + dx * ahead, d.z + dz * ahead, d.y + hint) - g1) / ahead;
  if (gA < 0.85) return;
  const double vin = sp * gA / std::sqrt(1 + gA * gA), dv = std::min(sp, vin * 1.25);
  d.vx -= dx * dv; d.vz -= dz * dv;
  d.vx *= 0.8; d.vz *= 0.8; d.yawRate *= 0.7;
  blow(-dx * dv, -dz * dv, vin, d.x + dx * d.half, d.z + dz * d.half, On::Snow, 0.6);
}

// trees, rocks, buildings, poles, guard rails: the car as three circles down its middle
void Drive::collide(double now, double dt) {
  D& d = d_;
  const double fx = std::sin(d.yaw), fz = std::cos(d.yaw), R = d.w / 2, sp = std::hypot(d.vx, d.vz);
  Touch hit[24];
  RailTouch rail[3];
  int n = 0, poles = 0, lamps = 0;
  auto touch = [&](double cx, double cz, double nx, double nz, double depth, double r, On on, double mu, double harm) {
    if (n < 24) hit[n++] = {cx - nx * r, cz - nz * r, nx, nz, depth, mu, harm, on};
  };
  const double along[3] = {d.half - R, 0.0, -(d.half - R)};
  for (int i = 0; i < 3; i++) {
    const double cx = d.x + fx * along[i], cz = d.z + fz * along[i];
    if (sp > 0.3) {   // (every bough it brushes breaks or bends, not only the thick of the crown)
      static thread_local std::vector<Tree> near;
      scenery_.boughsAt(cx, cz, R * 0.8, near);
      for (const Tree& t : near) if (treeHits.size() < 8 && std::hypot(cx - t.x, cz - t.z) > R + t.crown) treeHits.push_back({t, dvec3(cx, d.y, cz), dvec3(d.vx, 0, d.vz), false, sp < BOUGH_BREAK_V});
    }
    if (const Tree* t = scenery_.treeAt(cx, cz, R, true)) {
      double dx = cx - t->x, dz = cz - t->z, l = std::hypot(dx, dz);
      if (l < 1e-6) { l = 1; dx = 1; }
      // (Dec 26 2026: the boughs break and only slow it; the stem stops it. A young tree goes down under it)
      const double o = R * 0.8 + t->trunk - l;
      const double vin = -(d.vx * dx + d.vz * dz) / l;
      const bool young = t->type == 4 && sp > 4.5;
      if (sp > 0.3 && treeHits.size() < 8) treeHits.push_back({*t, dvec3(cx, d.y, cz), dvec3(d.vx, 0, d.vz), o > 0 && (vin > 1 || young), sp < BOUGH_BREAK_V});
      if (o > 0 && !young) touch(cx, cz, dx / l, dz / l, o, R * 0.8, On::Tree, 0.5, 1);
      else {   // (boughs that only bend hold it a little more)
        const double k2 = o > 0 ? 0.94 : sp < BOUGH_BREAK_V ? 0.992 : 0.9965;
        d.vx *= k2; d.vz *= k2;
      }
    } else if (const Rock* r = scenery_.rockAt(cx, cz, R, 0.6)) {   // (drive.js: a rock from 0.6 up, as solid as a tree)
      double dx = cx - r->x, dz = cz - r->z, l = std::hypot(dx, dz);
      if (l < 1e-6) { l = 1; dx = 1; }
      if (const double o = R + r->r - l; o > 0) touch(cx, cz, dx / l, dz / l, o, R, On::Rock, 0.5, 1);
    }
    if (railAt(cx, cz, R, dvec2(d.x, d.z), now, rail[i]) && rail[i].stiff) {   // (a tunnel's wall)
      touch(cx, cz, rail[i].nx, rail[i].nz, rail[i].pen, R, On::Wall, 0.35, 1);
      rail[i].rail = -1;
    }
    // (`around`: what the places themselves put up beside the map's own: the chalets' houses and gardens, the workshop)
    const std::vector<int>* near = scenery_.collidersNear(cx, cz);
    const size_t fixed = near ? near->size() : 0;
    {
      for (size_t q = 0; q < fixed + around.size(); q++) {
        const int ci = q < fixed ? (*near)[q] : -1;
        const Collider& c = ci >= 0 ? scenery_.colliders()[size_t(ci)] : around[q - fixed];
        if (c.rail || c.downUntil > now) continue;
        const double size = c.r >= 0 ? c.r : std::max(c.hw, c.hd);
        // a little pole, a sign, a street lamp (over 100 km/h): knocked flying, the car drives on (world/breakables.js)
        if (ci >= 0 && c.brk > 0 && sp > std::max(c.brk, BREAK_V)) {
          const double reach = size + R, dx = c.x - cx, dz = c.z - cz;
          if (dx * dx + dz * dz < reach * reach) { c.downUntil = now + GONE; poles++; if (c.lamp) lamps++; knocked.push_back({ci, false, d.vx, d.vz}); }
          continue;
        }
        if (std::fabs(c.x - cx) > size * 1.42 + R + 0.5 || std::fabs(c.z - cz) > size * 1.42 + R + 0.5) continue;
        if (c.top < 1e29 && d.y > c.top) continue;
        const double harm = c.soft ? 0 : 1;
        const On on = c.soft ? On::Net : On::Wall;
        if (c.r >= 0) {
          const double dx = cx - c.x, dz = cz - c.z, l = std::hypot(dx, dz);
          if (l < c.r + R) touch(cx, cz, l > 1e-3 ? dx / l : 1, l > 1e-3 ? dz / l : 0, c.r + R - l, R, on, 0.45, harm);
        } else {
          // (the nearest point of the box: past a corner the car goes round it, not into the air beside it)
          const double cs = std::cos(-c.rot), sn = std::sin(-c.rot), lx = (cx - c.x) * cs - (cz - c.z) * sn, lz = (cx - c.x) * sn + (cz - c.z) * cs;
          const double ax = std::fabs(lx) - c.hw, az = std::fabs(lz) - c.hd, sx = lx >= 0 ? 1 : -1, sz = lz >= 0 ? 1 : -1;
          if (ax >= R || az >= R) continue;
          double nlx = 0, nlz = 0, o = 0;
          if (ax > 0 && az > 0) { const double l = std::hypot(ax, az); if (l >= R) continue; nlx = sx * ax / l; nlz = sz * az / l; o = R - l; }
          else if (ax > az) { nlx = sx; o = R - ax; }
          else { nlz = sz; o = R - az; }
          const double c2 = std::cos(c.rot), s2 = std::sin(c.rot);
          touch(cx, cz, nlx * c2 - nlz * s2, nlx * s2 + nlz * c2, o, R, on, 0.45, harm);
        }
      }
    }
  }
  if (lamps) {   // a street lamp snapped off: ~15 % of the speed gone and a dent in the nose
    const double l = std::max(1e-6, sp), k = 0.15 * sp;
    d.vx *= 0.85; d.vz *= 0.85;
    blow(-d.vx / l * k, -d.vz / l * k, k, d.x + fx * d.half, d.z + fz * d.half, On::Lamp, 1);
  }
  if (poles) {
    events.push_back({VehicleEvent::Type::Bump, 0.2f, On::Pole});
    const double f = std::max(0.8, 1 - 0.05 * poles);
    d.vx *= f; d.vz *= f; body_.vPitch += 0.05; body_.vRoll += (rnd() - 0.5) * 0.08;
  }
  for (int i = 0; i < 3 && d.on && !d.crash; i++) if (rail[i].rail >= 0) railHit(rail[i], d.x + std::sin(d.yaw) * along[i], d.z + std::cos(d.yaw) * along[i], R, now, dt);
  if (n && d.on) strike(hit, n);
}

// what stands fast: pushed out of it, and an impulse at each place that touches (they share the blow between them)
void Drive::strike(const Touch* t, int n) {
  D& d = d_;
  double sx = 0, sz = 0;
  for (int it = 0; it < 4; it++) for (int i = 0; i < n; i++) { const double o = t[i].depth - (sx * t[i].nx + sz * t[i].nz); if (o > 0) { sx += t[i].nx * o; sz += t[i].nz * o; } }
  const double m = d.spec->mass, I = turnMass(), vx0 = d.vx, vz0 = d.vz;
  double jn[24] = {0}, jt[24] = {0}, want[24] = {0}, into = 0;
  int worst = 0;
  auto speedAt = [&](int i, double& rx, double& rz, double& vx, double& vz) {
    rx = t[i].x - d.x; rz = t[i].z - d.z;
    vx = d.vx + d.yawRate * rz; vz = d.vz - d.yawRate * rx;
  };
  for (int i = 0; i < n; i++) {
    double rx, rz, vx, vz;
    speedAt(i, rx, rz, vx, vz);
    const double vn = vx * t[i].nx + vz * t[i].nz;
    // (steel folds: the harder the blow the less of it comes back)
    if (vn < -0.8) want[i] = -vn * (0.22 - 0.17 * smoothstep(3, 14, -vn));
    if (-vn > into) { into = -vn; worst = i; }
  }
  if (into <= 0) { d.x += sx; d.z += sz; return; }
  for (int it = 0; it < 6; it++) for (int i = 0; i < n; i++) {
    const double nx = t[i].nx, nz = t[i].nz, tx = -nz, tz = nx;
    double rx, rz, vx, vz;
    speedAt(i, rx, rz, vx, vz);
    const double rn = rz * nx - rx * nz, was = jn[i];
    jn[i] = std::max(0.0, was + (want[i] - (vx * nx + vz * nz)) / (1 / m + rn * rn / I));
    d.vx += (jn[i] - was) / m * nx; d.vz += (jn[i] - was) / m * nz; d.yawRate += rn * (jn[i] - was) / I;
    speedAt(i, rx, rz, vx, vz);
    const double rt = rz * tx - rx * tz, wt = jt[i], hold = t[i].mu * jn[i];
    jt[i] = clamp(wt - (vx * tx + vz * tz) / (1 / m + rt * rt / I), -hold, hold);
    d.vx += (jt[i] - wt) / m * tx; d.vz += (jt[i] - wt) / m * tz; d.yawRate += rt * (jt[i] - wt) / I;
  }
  d.x += sx; d.z += sz;
  d.yawRate = clamp(d.yawRate, -4.5, 4.5);
  if (into > 1.2) blow(d.vx - vx0, d.vz - vz0, into, t[worst].x, t[worst].z, t[worst].on, t[worst].harm);
}

/// the guard rail one of the car's circles presses most
bool Drive::railAt(double cx, double cz, double R, const dvec2& mid, double now, RailTouch& best) const {
  for (int gx = int(std::floor((cx - 2.4) / 16)); gx <= int(std::floor((cx + 2.4) / 16)); gx++)
    for (int gz = int(std::floor((cz - 2.4) / 16)); gz <= int(std::floor((cz + 2.4) / 16)); gz++) {
      const auto* cell = t_.railsNear(gx * 16 + 1, gz * 16 + 1);
      if (!cell) continue;
      for (int ri : *cell) {
        const Guardrail& g = t_.rails[size_t(ri)];
        if (g.offUntil > now) continue;
        const double ex = g.bx - g.ax, ez = g.bz - g.az, l = std::hypot(ex, ez);
        if (l < 0.3) continue;
        const double ox = -ez / l, oz = ex / l, off = (cx - g.ax) * ox + (cz - g.az) * oz;
        if (std::fabs(off) > R + BEAM + HOLDS + 0.3) continue;
        const double u = ((cx - g.ax) * ex + (cz - g.az) * ez) / (l * l), t = clamp(u, 0, 1);
        const bool stiff = g.tunnel || g.seg < 0;
        const double bent = stiff ? 0 : bend.at(ri, t);
        // the side the car is on: its middle's, against the beam as it stands now
        const double um = clamp(((mid.x - g.ax) * ex + (mid.y - g.az) * ez) / (l * l), 0, 1);
        const double side = (mid.x - g.ax) * ox + (mid.y - g.az) * oz - (stiff ? 0 : bend.at(ri, um)) < 0 ? -1 : 1;
        double nx = ox * side, nz = oz * side, dist = (off - bent) * side;
        if (u < 0 || u > 1) {   // (past its end: the end itself; where the next section goes on, that one is nearer)
          const double qx = cx - (g.ax + ex * t + ox * bent), qz = cz - (g.az + ez * t + oz * bent), q = std::hypot(qx, qz);
          if (q < 1e-4 || q > R + BEAM) continue;
          nx = qx / q; nz = qz / q; dist = q;
        }
        if (dist < -0.6) continue;   // (astride it, after it tore: nothing to push against any more)
        const double pen = R + BEAM - dist;
        if (pen > best.pen) best = {ri, nx, nz, side, bent, pen, stiff};
      }
    }
  return best.rail >= 0;
}

// online: another player's car, as it stands (game/mp_rails.h): the rails it presses give here as they gave there
double Drive::pressRails(double x, double z, double yaw, double w, double half, double now, dvec2& at) {
  const double R = w / 2, fx = std::sin(yaw), fz = std::cos(yaw);
  double more = 0;
  for (double a : {half - R, 0.0, -(half - R)}) {
    const double cx = x + fx * a, cz = z + fz * a;
    RailTouch T;
    if (!railAt(cx, cz, R, dvec2(x, z), now, T) || T.stiff || T.pen <= GIVES) continue;
    const double way = -T.out * T.bent, deep = std::min(HOLDS + 0.1, way + T.pen - GIVES);
    const dvec2 p(cx - T.nx * R, cz - T.nz * R);
    if (deep < way + 0.004 || !bend.push(t_, p.x, p.y, -T.nx, -T.nz, deep, now)) continue;
    if (deep - way > more) { more = deep - way; at = p; }
  }
  return more;
}

// how deep a circle at (cx, cz) stands in a wall, a fence or a post; (nx, nz): the way out
static double intoThing(const Collider& c, double cx, double cz, double R, double y, double& nx, double& nz) {
  const double size = c.r >= 0 ? c.r : std::max(c.hw, c.hd);
  if (std::fabs(c.x - cx) > size * 1.42 + R + 0.5 || std::fabs(c.z - cz) > size * 1.42 + R + 0.5 || (c.top < 1e29 && y > c.top)) return 0;
  if (c.r >= 0) {
    const double dx = cx - c.x, dz = cz - c.z, l = std::hypot(dx, dz);
    nx = l > 1e-3 ? dx / l : 1; nz = l > 1e-3 ? dz / l : 0;
    return std::max(0.0, c.r + R - l);
  }
  const double cs = std::cos(-c.rot), sn = std::sin(-c.rot), lx = (cx - c.x) * cs - (cz - c.z) * sn, lz = (cx - c.x) * sn + (cz - c.z) * cs;
  const double ax = std::fabs(lx) - c.hw, az = std::fabs(lz) - c.hd, sx = lx >= 0 ? 1 : -1, sz = lz >= 0 ? 1 : -1;
  if (ax >= R || az >= R) return 0;
  double nlx = 0, nlz = 0, o = 0;
  if (ax > 0 && az > 0) { const double l = std::hypot(ax, az); if (l >= R) return 0; nlx = sx * ax / l; nlz = sz * az / l; o = R - l; }
  else if (ax > az) { nlx = sx; o = R - ax; }
  else { nlz = sz; o = R - az; }
  const double c2 = std::cos(c.rot), s2 = std::sin(c.rot);
  nx = nlx * c2 - nlz * s2; nz = nlx * s2 + nlz * c2;
  return o;
}

// (Jan 2 2027, the user: "when you bump into a car it goes through the guardrails": a knocked car slid on over whatever
// was in its way.) It slides in steps of a few centimetres. A guard rail gives under it as under yours and takes its
// speed, but never lets it through; a trunk, a rock, a wall stops it where it touches
void Drive::slide(Sliding& b, double h, double now) {
  const int steps = std::clamp(int(std::ceil(std::max(std::hypot(b.vx, b.vz), std::fabs(b.w) * b.half) * h / 0.08)), 1, 24);
  const double dt = h / steps, R = b.width / 2, I = b.mass * (4 * b.half * b.half + b.width * b.width) / 12;
  constexpr double MOST = HOLDS * 0.7;   // m: as far as it bends under a car without anybody at the wheel
  // (does the way from (x0, z0) to where it is now lead over a rail that still stands)
  auto over = [&](double x0, double z0) {
    const double rx = b.x - x0, rz = b.z - z0;
    if (const auto* cell = t_.railsNear(b.x, b.z)) for (int ri : *cell) {
      const Guardrail& g = t_.rails[size_t(ri)];
      if (g.offUntil > now) continue;
      const double sx = g.bx - g.ax, sz = g.bz - g.az, D = rx * sz - rz * sx;
      if (std::fabs(D) < 1e-12) continue;
      const double k = ((g.ax - x0) * sz - (g.az - z0) * sx) / D, m = ((g.ax - x0) * rz - (g.az - z0) * rx) / D, lap = 0.25 / std::max(1.0, std::hypot(sx, sz));   // (the joint of two sections is no gap)
      if (k >= 0 && k <= 1 && m >= -lap && m <= 1 + lap) return true;
    }
    return false;
  };
  for (int s = 0; s < steps; s++) {
    const double x0 = b.x, z0 = b.z, yaw0 = b.yaw;
    b.x += b.vx * dt; b.z += b.vz * dt; b.yaw = wrapPi(b.yaw + b.w * dt);
    for (double a : {b.half - R, 0.0, -(b.half - R)}) {
      const double cx = b.x + std::sin(b.yaw) * a, cz = b.z + std::cos(b.yaw) * a;
      // held at this end: force F at most (0: whatever it takes), and out of it by `out`
      auto held = [&](double nx, double nz, double out, double F, double mu) {
        const double rx = cx - nx * R - b.x, rz = cz - nz * R - b.z, vx = b.vx + b.w * rz, vz = b.vz - b.w * rx, vn = vx * nx + vz * nz;
        b.x += nx * out; b.z += nz * out;
        if (vn >= 0) return;
        const double tx = -nz, tz = nx, vt = vx * tx + vz * tz, rn = rz * nx - rx * nz, rt = rz * tx - rx * tz, inv = 1 / b.mass + rn * rn / I;
        const double J = F > 0 ? std::min(F * dt, -vn / inv) : -vn / inv, Jt = -clamp(vt / (1 / b.mass + rt * rt / I), -mu * J, mu * J);
        b.vx += (J * nx + Jt * tx) / b.mass; b.vz += (J * nz + Jt * tz) / b.mass;
        b.w = clamp(b.w + (rn * J + rt * Jt) / I, -3.5, 3.5);
      };
      RailTouch T;
      if (railAt(cx, cz, R, dvec2(b.x, b.z), now, T)) {
        if (T.stiff) held(T.nx, T.nz, std::min(T.pen, 0.15), 0, 0.35);   // (out of it bit by bit, here and below: in one go a rock by the road threw it over the rail)
        else {
          const double way = -T.out * T.bent, deep = way + std::max(0.0, T.pen - GIVES);
          if (T.pen > GIVES) bend.push(t_, cx - T.nx * R, cz - T.nz * R, -T.nx, -T.nz, std::min(deep, MOST), now);
          held(T.nx, T.nz, std::max(0.0, deep - MOST), deep >= MOST ? 0 : railForce(std::max(0.0, deep)) * std::min(1.0, T.pen / GIVES), RAIL_MU);
        }
      }
      if (const Tree* t = scenery_.treeAt(cx, cz, R, true); t && t->type != 4) {
        const double dx = cx - t->x, dz = cz - t->z, l = std::max(1e-6, std::hypot(dx, dz)), o = R * 0.8 + t->trunk - l;
        if (o > 0) held(dx / l, dz / l, std::min(o, 0.12), 0, 0.5);
      } else if (const Rock* r = scenery_.rockAt(cx, cz, R, 0.6)) {
        const double dx = cx - r->x, dz = cz - r->z, l = std::max(1e-6, std::hypot(dx, dz)), o = R + r->r - l;
        if (o > 0) held(dx / l, dz / l, std::min(o, 0.12), 0, 0.5);
      }
      double nx = 0, nz = 0;
      auto thing = [&](const Collider& c) { if (c.rail || c.downUntil > now || c.brk > 0) return; if (const double o = intoThing(c, cx, cz, R, b.y, nx, nz); o > 0) held(nx, nz, std::min(o, 0.12), 0, 0.45); };
      if (const std::vector<int>* near = scenery_.collidersNear(cx, cz)) for (int ci : *near) thing(scenery_.colliders()[size_t(ci)]);
      for (const Collider& c : around) thing(c);
    }
    // (squeezed against it from the other side, by a post, a wall, another car: then it stays where it was)
    if (over(x0, z0)) { b.x = x0; b.z = z0; b.yaw = yaw0; b.vx *= -0.1; b.vz *= -0.1; b.w *= 0.3; }
  }
}

// a guard rail, one step of it: how far it is pushed, how hard it pushes back
void Drive::railHit(const RailTouch& T, double cx, double cz, double R, double now, double dt) {
  D& d = d_;
  const double m = d.spec->mass, I = turnMass(), nx = T.nx, nz = T.nz, tx = -nz, tz = nx;
  const double x = cx - nx * R, z = cz - nz * R, rx = x - d.x, rz = z - d.z;
  const double vx = d.vx + d.yawRate * rz, vz = d.vz - d.yawRate * rx, vn = vx * nx + vz * nz, vt = vx * tx + vz * tz, sp = std::hypot(d.vx, d.vz);
  const double way = -T.out * T.bent;   // m it is out of line already the way the car pushes it
  const double deep = way + std::max(0.0, T.pen - GIVES);
  if (d.thruSet && sp > KNOCK_V && d.start - d.thruT < 1.5 && std::hypot(d.x - d.thruX, d.z - d.thruZ) < 12 && T.pen > 0.1) { tear(x, z, now); return; }   // (the rest of the car follows through the gap)
  if (deep > HOLDS && -vn > 2) {
    const double torn = 4 - vn * 0.25;
    blow(nx * torn, nz * torn, -vn, x, z, On::Rail, 1);
    if (d.crash) return;
    tear(x, z, now);
    d.thruSet = true; d.thruX = d.x; d.thruZ = d.z; d.thruT = d.start;
    d.vx *= 0.9; d.vz *= 0.9;
    d.yawRate = clamp(d.yawRate + (rnd() < 0.5 ? -0.4 : 0.4), -2.5, 2.5);
    shake_ = std::max(shake_, 0.8);
    events.push_back({VehicleEvent::Type::Break, float(clamp(0.45 + sp / 60, 0, 1)), On::Rail});
    return;
  }
  if (T.pen > GIVES) bend.push(t_, x, z, -nx, -nz, deep, now);
  // (as it stands in the middle of this step: a fast car pushes it two hands' breadths in one)
  const double F = railForce(std::max(0.0, (way + std::max(way, deep)) / 2)) * std::min(1.0, T.pen / GIVES), rn = rz * nx - rx * nz, inv = 1 / m + rn * rn / I;
  // (it takes the speed out of the car, it never throws it back: what springs back is a hand's breadth)
  const double J = vn < 0 ? std::min(F * dt, -vn / inv) : std::min(F * 0.3 * dt, std::max(0.0, 1.3 - vn) / inv);
  static const bool say = std::getenv("SKI_LEGACY_RAILLOG") != nullptr;
  if (say) SL_INFO("[rail] %d side %+.0f n (%.2f, %.2f) bent %.2f pen %.2f into %.1f along %.1f m/s, F %.0f kN, J %.2f m/s, yaw rate %.2f, harm %.0f", T.rail, T.out, nx, nz, T.bent, T.pen, -vn, vt, F / 1000, J / m, d.yawRate, damage());
  if (J <= 0) return;
  const double rt = rz * tx - rx * tz, Jt = -clamp(vt / (1 / m + rt * rt / I), -RAIL_MU * J, RAIL_MU * J);
  const double dvx = (J * nx + Jt * tx) / m, dvz = (J * nz + Jt * tz) / m;
  d.vx += dvx; d.vz += dvz;
  d.yawRate = clamp(d.yawRate + (rn * J + rt * Jt) / I, -4.5, 4.5) * std::exp(-dt * 1.5);
  blow(dvx, dvz, std::max(0.0, -vn), x, z, On::Rail, 1);
  if (std::fabs(vt) > 0.6) { d.railSlide = std::max(d.railT > 0.1 ? d.railSlide : 0, std::fabs(vt)); d.railT = 0.12; d.footT = 0.6; scrapeAt_ = dvec3(x, d.y + 0.52, z); scrapeN_ = dvec3(nx, 0, nz); }
}

// torn through: the sections beside the hole fly off (game/breakfx), the ones next to them stay bent
void Drive::tear(double x, double z, double now) {
  d_.footT = 0;   // (through it: the ground out there)
  const D& d = d_;
  for (int gx = int(std::floor((x - 6) / 16)); gx <= int(std::floor((x + 6) / 16)); gx++)
    for (int gz = int(std::floor((z - 6) / 16)); gz <= int(std::floor((z + 6) / 16)); gz++) {
      const auto* cell = t_.railsNear(gx * 16 + 1, gz * 16 + 1);
      if (!cell) continue;
      for (int ri : *cell) {
        Guardrail& g = t_.rails[size_t(ri)];
        if (g.tunnel || g.seg < 0 || g.offUntil > now) continue;
        const double ex = g.bx - g.ax, ez = g.bz - g.az, l2 = std::max(1e-6, ex * ex + ez * ez), t = clamp(((x - g.ax) * ex + (z - g.az) * ez) / l2, 0, 1);
        if (std::hypot(g.ax + ex * t - x, g.az + ez * t - z) > 2.6) continue;
        g.offUntil = now + GONE;
        bend.broke(ri, now);
        knocked.push_back({ri, true, d.vx * 0.8, d.vz * 0.8});
      }
    }
}

// other cars and the buses (drive.js bash): pushed apart, an impulse when closing; the other car knocked aside
void Drive::bash() {
  D& d = d_;
  if (!d.on) return;
  static thread_local std::vector<OtherBody> others;
  others.clear();
  if (gatherOthers) gatherOthers(others);
  for (size_t i = 0; i < parked.size(); i++) {
    const Parked& e = parked[i];
    if (e.driving || std::fabs(e.x - d.x) > 12 || std::fabs(e.z - d.z) > 12) continue;
    OtherBody o; o.box = {e.x, e.z, e.yaw, 0.97, e.length / 2}; o.vx = e.svx; o.vz = e.svz; o.w = e.sw; o.mass = e.spec ? e.spec->mass : 1700; o.kind = 2; o.id = int(i);
    others.push_back(o);
  }
  const double m1 = d.spec->mass, I1 = turnMass();
  Obb A{d.x, d.z, d.yaw, d.w / 2, d.half};
  for (const OtherBody& B : others) {
    BoxHit hit;
    if (!boxesTouch(A, B.box, hit)) continue;
    const double m2 = B.mass, I2 = (m2 * (4 * B.box.hd * B.box.hd + 4 * B.box.hw * B.box.hw)) / 12;
    const double r1x = hit.px - d.x, r1z = hit.pz - d.z, r2x = hit.px - B.box.x, r2z = hit.pz - B.box.z;
    const bool bus = B.kind == 1;
    const double w2 = bus ? 0 : B.w;
    const double vx = d.vx + d.yawRate * r1z - (B.vx + w2 * r2z), vz = d.vz - d.yawRate * r1x - (B.vz - w2 * r2x);
    const double vn = vx * hit.nx + vz * hit.nz;
    const bool bashed = -vn > 1.3, moves = bashed && !bus;
    const double share = moves ? m2 / (m1 + m2) : 1;
    d.x += hit.nx * hit.depth * share; d.z += hit.nz * hit.depth * share;
    A.x = d.x; A.z = d.z;
    if (vn >= 0) continue;
    const double er = 0.22 - 0.16 * smoothstep(3, 14, -vn), tx = -hit.nz, tz = hit.nx;
    const double rn1 = r1z * hit.nx - r1x * hit.nz, rn2 = r2z * hit.nx - r2x * hit.nz, rt1 = r1z * tx - r1x * tz, rt2 = r2z * tx - r2x * tz;
    const double J = (-(1 + er) * vn) / (1 / m1 + (moves ? 1 / m2 + rn2 * rn2 / I2 : 0) + rn1 * rn1 / I1);
    const double Jt = -clamp((vx * tx + vz * tz) / (1 / m1 + (moves ? 1 / m2 + rt2 * rt2 / I2 : 0) + rt1 * rt1 / I1), -0.35 * J, 0.35 * J);
    const double jx = J * hit.nx + Jt * tx, jz = J * hit.nz + Jt * tz;
    d.vx += jx / m1; d.vz += jz / m1;
    d.yawRate = clamp(d.yawRate + (rn1 * J + rt1 * Jt) / I1, -4.5, 4.5);
    if (!bashed) continue;
    if (!bus) {
      const double dvx = -jx / m2, dvz = -jz / m2, dw = clamp(-(rn2 * J + rt2 * Jt) / I2, -3.5, 3.5);
      if (B.kind == 2) {
        Parked& e = parked[size_t(B.id)];
        e.svx = B.vx + dvx; e.svz = B.vz + dvz; e.sw = w2 + dw; e.x -= hit.nx * hit.depth * (1 - share); e.z -= hit.nz * hit.depth * (1 - share);
        if (const double dv = std::hypot(dvx, dvz) * 3.6; dv > 14 && !e.wreckPose) dentOf(e, B.box.yaw, r2x, r2z, clamp(dv / 90, 0.08, 1));   // (the other one has its dent too)
      } else if (onKnock) onKnock(B, B.vx + dvx, B.vz + dvz, w2 + dw);
    }
    blow(jx / m1, jz / m1, -vn, hit.px, hit.pz, On::Car, 1);
    if (d.crash) return;
  }
}

// a blow of (dvx, dvz) m/s at (x, z), into it at `into` m/s: what it does to the car, what is heard and seen of it.
// A rail's comes in many steps: they count as one
void Drive::blow(double dvx, double dvz, double into, double x, double z, VehicleEvent::On on, double harm) {
  D& d = d_;
  if (!d.on || d.crash) return;
  Parked& e = parked[size_t(d.e)];
  const double dv = std::hypot(dvx, dvz), fx = std::sin(d.yaw), fz = std::cos(d.yaw);
  // thrown forward and to the side on its springs
  body_.vPitch += clamp(-(dvx * fx + dvz * fz) * 0.15, -2.6, 2.6);
  body_.vRoll += clamp((dvx * fz - dvz * fx) * 0.11, -2.2, 2.2);
  shake_ = std::max(shake_, std::min(1.0, dv / 13));
  const bool fresh = now_ - blow_.t > 0.35;
  if (fresh) { blow_ = Blow{}; blow_.t0 = now_; }
  blow_.t = now_;
  // only the impact itself: the speed it came in with, never more than that, and nothing at all from a car that stands
  // against something or is driven along it (Jan 1 2027, the user: "I crashed into the guard rails and stayed there and the
  // damage kept going up": every push of the bent rail had been counted as a blow of its own)
  blow_.in = std::max(blow_.in, into);
  if (into > 1.5 && (fresh || now_ - blow_.t0 < 1.2)) blow_.dv += std::max(0.0, dv - 0.12) * harm;
  // (a rail gives way in steps too small to count one by one: there it is the speed it was met with, a little less than a wall's)
  const double c = costs(std::min(on == On::Rail ? std::max(blow_.dv, blow_.in * 0.85) : blow_.dv, blow_.in * 1.15 * harm));
  if (c > blow_.paid) { e.damage = std::min(100.0, e.damage + c - blow_.paid); blow_.paid = c; }
  // how hard it feels: what stands fast stops it at once, a rail over a few tenths of a second
  const double hard = (on == On::Rail ? into * 0.8 : dv) * 3.6;
  if (hard > 12 && harm > 0 && now_ - blow_.dent > (fresh ? 0 : 0.3)) {
    blow_.dent = now_; hitT_ = now_;
    dentOf(e, d.yaw, x - d.x, z - d.z, clamp(hard / 95, 0.06, 1));
  }
  if (into > 1.2 && now_ - blow_.bang > 0.3) {
    blow_.bang = now_;
    const float a = float(clamp(hard / 105, 0.08, 1));
    const auto type = on == On::Rail ? VehicleEvent::Type::RailHit : harm <= 0 || hard < 15 ? VehicleEvent::Type::Bump : hard < 45 ? VehicleEvent::Type::Knock : VehicleEvent::Type::Crash;
    events.push_back({type, a, on});
    const double l = std::max(1e-6, dv);
    if (hard > 9) bits.push_back({dvec3(x, d.y + 0.5, z), dvec3(d.vx, 0, d.vz), dvec3(dvx / l, 0, dvz / l), std::min(1.0, hard / 100), on, (x - d.x) * fx + (z - d.z) * fz > d.half * 0.5 ? 1 : (x - d.x) * fx + (z - d.z) * fz < -d.half * 0.5 ? -1 : 0});
  }
  if (e.damage >= 100) { const double l = std::max(1e-6, dv); wreck(std::max(hard / 3.6, 12.0), dvx / l, dvz / l); }
}

void Drive::crash(double v, double nx, double nz) {
  D& d = d_;
  if (!d.on || d.crash) return;
  d.vx += nx * v * 0.2; d.vz += nz * v * 0.2;
  blow(nx * v, nz * v, v, d.x - nx * d.half, d.z - nz * d.half, On::Wall, 1);
}

// wrecked: it may roll over (fast or on a steep slope) or spin into the snow; then you are out beside it
void Drive::wreck(double v, double nx, double nz) {
  D& d = d_;
  if (d.crash) return;
  Parked& e0 = parked[size_t(d.e)];
  const double e = 1.5, hard = clamp((v - 19) / 14, 0, 1);
  const double gx = (world_.groundHeight(d.x + e, d.z, d.y + 1) - world_.groundHeight(d.x - e, d.z, d.y + 1)) / (2 * e);
  const double gz = (world_.groundHeight(d.x, d.z + e, d.y + 1) - world_.groundHeight(d.x, d.z - e, d.y + 1)) / (2 * e);
  const bool steep = std::hypot(gx, gz) > 0.42, rolls = (std::hypot(d.vx, d.vz) > 9 || steep) && rnd() < 0.75;
  // (over the side it is thrown to)
  const double left = nx * std::cos(d.yaw) - nz * std::sin(d.yaw), side = std::fabs(left) > 0.25 ? (left > 0 ? -1 : 1) : rnd() < 0.5 ? -1 : 1;
  e0.damage = 100;
  d.crash = true; d.crashT = 0; d.crashRoll = 0; d.crashRollTo = rolls ? side * (rnd() < 0.55 ? PI / 2 : PI) : 0; d.crashRate = 3.2 + rnd() * 1.6;
  if (!rolls) { d.vx *= 0.7; d.vz *= 0.7; }
  d.yawRate = clamp(d.yawRate + side * (0.3 + hard * 0.9), -3.6, 3.6);
  shake_ = 1;
  e0.wrecked = true;
  events.push_back({VehicleEvent::Type::Crash, 1.0f, On::Wall});
  if (onWreck) onWreck(d.e);
}

void Drive::crashStep(double h) {
  D& d = d_;
  const double sp = std::hypot(d.vx, d.vz), dec = 0.9 * 9.81 * h;
  if (sp > dec) { d.vx -= d.vx / sp * dec; d.vz -= d.vz / sp * dec; } else { d.vx = d.vz = 0; }
  d.yawRate *= std::exp(-h * 1.6);
  d.yaw = wrapPi(d.yaw + d.yawRate * h);
  d.x += d.vx * h; d.z += d.vz * h;
  d.y = world_.groundHeight(d.x, d.z, d.y + 1); d.air = false; d.vy = 0;
}

// a dent where it was hit: (rx, rz) from its middle, in the world; into the car's own frame (game/cardamage)
void Drive::dentOf(Parked& e, double yaw, double rx, double rz, double hard) {
  const double c = std::cos(yaw), s = std::sin(yaw);
  const vec3 size = e.vm ? e.vm->size : e.spec ? e.spec->size : vec3(1.9f, 1.5f, 4.7f);
  addDent(e.dents, rx * c - rz * s, rx * s + rz * c, hard, size, rnd() * 100);
}

std::array<float, 8> Drive::hurt() const {
  std::array<float, 8> h{};
  if (!d_.on) return h;
  const Parked& e = parked[size_t(d_.e)];
  const vec3 size = e.vm ? e.vm->size : e.spec ? e.spec->size : vec3(1.9f, 1.5f, 4.7f);
  for (const Dent& D : e.dents) {
    const double a = std::atan2(D.x / size.x, D.z / size.z);   // (0: the nose, + over its left side)
    float& z = h[size_t(int(std::lround(a / (PI / 4))) + 8) % 8];
    z = std::max(z, std::clamp(0.35f + (D.depth - 0.05f) * 3.8f, 0.35f, 1.f));
  }
  if (e.dents.empty() && e.damage > 4) h[0] = float(std::clamp(0.3 + e.damage / 140, 0.3, 1.0));   // (hurt without a dent to show for it: the nose)
  return h;
}

vec3 Drive::paint() const {
  if (!d_.on) return vec3(0.4f);
  const vec4& c = parked[size_t(d_.e)].paint;
  return c.w > 0 ? vec3(c) : vec3(0.42f, 0.43f, 0.45f);
}

} // namespace sl
