#include "game/patrol_drive.h"
#include "world/scenery.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <queue>

namespace sl {

// ------------------------------------------------------------------- the roads joined up
void RoadNet::build(const Transport& T) {
  nodes_.clear(); grid_.clear();
  roads_ = T.roads.size();
  constexpr double STEP = 6;
  std::vector<std::pair<int, int>> ends(T.roads.size(), {-1, -1});
  for (size_t ri = 0; ri < T.roads.size(); ri++) {
    const Road& r = T.roads[ri];
    if (r.n < 2) continue;
    const double L = r.S[size_t(r.n - 1)];
    const int n = std::max(2, int(std::lround(L / STEP)) + 1);
    const int first = int(nodes_.size());
    for (int i = 0; i < n; i++) {
      const RoadPoint q = roadAt(r, L * i / (n - 1));
      nodes_.push_back({q.x, q.y, q.z, q.dx, q.dz, int(ri), i ? first + i - 1 : -1, i + 1 < n ? first + i + 1 : -1, {}});
    }
    ends[ri] = {first, first + n - 1};
    if (r.ring || r.loop) { nodes_[size_t(first)].prev = first + n - 1; nodes_[size_t(first + n - 1)].next = first; }
  }
  for (size_t i = 0; i < nodes_.size(); i++) grid_[key(nodes_[i].x, nodes_[i].z)].push_back(int(i));
  // where two roads meet or cross (a bridge over a road is no crossing)
  auto join = [&](int i, double reach) {
    Node& a = nodes_[size_t(i)];
    std::vector<std::pair<int, std::pair<double, int>>> best;   // road -> (distance, node)
    for (int gx = -1; gx <= 1; gx++) for (int gz = -1; gz <= 1; gz++) {
      const auto it = grid_.find(key(a.x + gx * 24, a.z + gz * 24));
      if (it == grid_.end()) continue;
      for (int j : it->second) {
        const Node& b = nodes_[size_t(j)];
        if (b.road == a.road || std::fabs(b.y - a.y) > 2.6) continue;
        const double d = std::hypot(b.x - a.x, b.z - a.z);
        if (d > reach) continue;
        bool had = false;
        for (auto& q : best) if (q.first == b.road) { had = true; if (d < q.second.first) q.second = {d, j}; }
        if (!had) best.push_back({b.road, {d, j}});
      }
    }
    for (const auto& q : best) {
      const int j = q.second.second;
      if (std::find(a.links.begin(), a.links.end(), j) == a.links.end()) a.links.push_back(j);
      Node& b = nodes_[size_t(j)];
      if (std::find(b.links.begin(), b.links.end(), i) == b.links.end()) b.links.push_back(i);
    }
  };
  for (size_t i = 0; i < nodes_.size(); i++) join(int(i), 4.5);
  for (const auto& e : ends) if (e.first >= 0) { join(e.first, 15); join(e.second, 15); }
}

int RoadNet::nearest(double x, double z, double maxD) const {
  const int R = std::clamp(int(std::ceil(maxD / 24)), 1, 24);
  int best = -1;
  double bd = maxD;
  for (int r = 0; r <= R; r++) {
    if (best >= 0 && bd < (r - 1) * 24.0) break;
    for (int gx = -r; gx <= r; gx++) for (int gz = -r; gz <= r; gz++) {
      if (std::max(std::abs(gx), std::abs(gz)) != r) continue;
      const auto it = grid_.find(key(x + gx * 24, z + gz * 24));
      if (it == grid_.end()) continue;
      for (int j : it->second) { const Node& b = nodes_[size_t(j)]; const double d = std::hypot(b.x - x, b.z - z); if (d < bd) { bd = d; best = j; } }
    }
  }
  return best;
}

bool RoadNet::route(int a, double yaw, int b, std::vector<dvec3>& out) const {
  out.clear();
  if (a < 0 || b < 0) return false;
  const size_t n = nodes_.size();
  std::vector<float> D(n, 1e30f);
  std::vector<int> from(n, -1);
  using E = std::pair<float, int>;
  std::priority_queue<E, std::vector<E>, std::greater<E>> Q;
  const Node& goal = nodes_[size_t(b)];
  auto est = [&](int i) { const Node& q = nodes_[size_t(i)]; return float(std::hypot(q.x - goal.x, q.z - goal.z)); };
  D[size_t(a)] = 0; Q.push({est(a), a});
  const double fx = std::sin(yaw), fz = std::cos(yaw);
  bool got = a == b;
  while (!Q.empty() && !got) {
    const float f = Q.top().first;
    const int i = Q.top().second;
    Q.pop();
    if (i == b) { got = true; break; }
    const Node& p = nodes_[size_t(i)];
    if (f > D[size_t(i)] + est(i) + 0.01f) continue;
    auto to = [&](int j, double extra) {
      if (j < 0) return;
      const Node& q = nodes_[size_t(j)];
      const double dx = q.x - p.x, dz = q.z - p.z;
      double c = std::hypot(dx, dz) + extra;
      if (i == a && dx * fx + dz * fz < 0) c += 45;   // (the other way: turn round first)
      const float d = D[size_t(i)] + float(c);
      if (d < D[size_t(j)]) { D[size_t(j)] = d; from[size_t(j)] = i; Q.push({d + est(j), j}); }
    };
    to(p.prev, 0); to(p.next, 0);
    for (int j : p.links) to(j, 3);
  }
  if (!got) return false;
  std::vector<int> way;
  for (int i = b; i >= 0; i = from[size_t(i)]) { way.push_back(i); if (i == a) break; }
  std::reverse(way.begin(), way.end());
  // in the right-hand lane, the corners rounded
  for (size_t i = 0; i < way.size(); i++) {
    const Node &p = nodes_[size_t(way[i])], &u = nodes_[size_t(way[i ? i - 1 : 0])], &w = nodes_[size_t(way[std::min(i + 1, way.size() - 1)])];
    double dx = w.x - u.x, dz = w.z - u.z, l = std::hypot(dx, dz);
    if (l < 1e-6) { dx = p.dx; dz = p.dz; l = 1; }
    out.push_back(dvec3(p.x - dz / l * 1.6, p.y, p.z + dx / l * 1.6));
  }
  for (int k = 0; k < 2; k++) {
    std::vector<dvec3> q = out;
    for (size_t i = 1; i + 1 < out.size(); i++) q[i] = out[i - 1] * 0.25 + out[i] * 0.5 + out[i + 1] * 0.25;
    out = q;
  }
  return true;
}

// ------------------------------------------------------------------- one car
glm::dmat4 PatrolCar::matrix() const {
  return glm::translate(glm::dmat4(1), pos) * glm::rotate(glm::dmat4(1), yaw, dvec3(0, 1, 0)) * glm::rotate(glm::dmat4(1), pitch + dive_, dvec3(1, 0, 0)) *
         glm::rotate(glm::dmat4(1), roll + lean_, dvec3(0, 0, 1));
}

void PatrolCar::plan(const Order& o, const RoadNet& net) {
  route_.clear(); vmax_.clear(); seg_ = 0;
  routeGoal_ = o.goal; routeT_ = 2.5;
  if (o.direct || !net.ready()) return;
  // (from the road ahead of the bonnet, or the nearest one there is)
  int a = net.nearest(pos.x + std::sin(yaw) * 5, pos.z + std::cos(yaw) * 5, 40);
  if (a < 0) a = net.nearest(pos.x, pos.z, 300);
  const int b = net.nearest(o.goal.x, o.goal.z, 400);
  if (a < 0 || b < 0 || !net.route(a, yaw, b, route_)) { route_.clear(); return; }
  // (the last bit: off the road to the goal itself)
  const double end = std::hypot(route_.back().x - o.goal.x, route_.back().z - o.goal.z);
  onRoad_ = end >= 26;
  if (!onRoad_) { while (route_.size() > 1 && std::hypot(route_.back().x - o.goal.x, route_.back().z - o.goal.z) < 14) route_.pop_back(); route_.push_back(o.goal); }
  // how fast each bend may be taken, and braked for
  const double lat = o.hot ? 6.4 : 3.0, brake = o.hot ? 6.5 : 3.0;
  const size_t n = route_.size();
  vmax_.assign(n, 90);
  for (size_t i = 1; i + 1 < n; i++) {
    const dvec2 p(route_[i - 1].x, route_[i - 1].z), q(route_[i].x, route_[i].z), r(route_[i + 1].x, route_[i + 1].z);
    const double A = glm::length(q - p), B = glm::length(r - q), C = glm::length(r - p), cr = std::fabs((q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x));
    const double k = 2 * cr / std::max(1e-6, A * B * C);
    vmax_[i] = std::max(4.0, std::sqrt(lat / std::max(1e-4, k)));
  }
  if (onRoad_) vmax_[n - 1] = 0;   // (you are off the road: it waits at the roadside nearest to you)
  for (size_t i = n - 1; i-- > 0;) vmax_[i] = std::min(vmax_[i], std::sqrt(vmax_[i + 1] * vmax_[i + 1] + 2 * brake * glm::length(route_[i + 1] - route_[i])));
}

// where the lane is `look` m ahead of the car, and how fast it may go here
bool PatrolCar::along(double look, dvec3& at, double& vmax) {
  if (route_.size() < 2) return false;
  double bd = 1e18, bt = 0;
  size_t bs = seg_;
  for (size_t i = seg_; i + 1 < route_.size() && i < seg_ + 8; i++) {
    const dvec2 a(route_[i].x, route_[i].z), d = dvec2(route_[i + 1].x, route_[i + 1].z) - a;
    const double l2 = std::max(1e-6, glm::dot(d, d)), t = std::clamp(((pos.x - a.x) * d.x + (pos.z - a.y) * d.y) / l2, 0.0, 1.0);
    const double q = std::hypot(a.x + d.x * t - pos.x, a.y + d.y * t - pos.z);
    if (q < bd) { bd = q; bs = i; bt = t; }
  }
  seg_ = bs;
  vmax = std::min(vmax_[bs] + (vmax_[bs + 1] - vmax_[bs]) * bt, 90.0);
  double left = look;
  dvec3 p = route_[bs] + (route_[bs + 1] - route_[bs]) * bt;
  for (size_t i = bs; i + 1 < route_.size(); i++) {
    const double l = glm::length(route_[i + 1] - p);
    if (l >= left) { at = p + (route_[i + 1] - p) * (left / l); return true; }
    left -= l;
    p = route_[i + 1];
  }
  at = p;
  return true;
}

// off the road: the houses, the trees, the walls
void PatrolCar::collide(const Scenery& S) {
  bumped_ = false;
  const double sx = std::sin(yaw), sz = std::cos(yaw), R = HALF_W;
  for (int k = -1; k <= 1; k++) {
    const double cx = pos.x + sx * 1.55 * k, cz = pos.z + sz * 1.55 * k;
    double px = 0, pz = 0;
    if (const Tree* t = S.treeAt(cx, cz, R, false)) {
      const double dx = cx - t->x, dz = cz - t->z, d = std::max(1e-6, std::hypot(dx, dz)), m = double(t->trunk) + R;
      if (d < m) { px += dx / d * (m - d); pz += dz / d * (m - d); }
    }
    if (const auto* near = S.collidersNear(cx, cz)) for (int i : *near) {
      const Collider& c = S.colliders()[size_t(i)];
      if (c.downUntil > 0 || c.top < pos.y + 0.4 || c.brk > 0) continue;
      if (c.r >= 0) {
        const double dx = cx - c.x, dz = cz - c.z, d = std::max(1e-6, std::hypot(dx, dz)), m = c.r + R;
        if (d < m) { px += dx / d * (m - d); pz += dz / d * (m - d); }
        continue;
      }
      if (c.hw <= 0) continue;
      const double y = -c.rot, co = std::cos(y), si = std::sin(y), dx = cx - c.x, dz = cz - c.z, lx = dx * co - dz * si, lz = dx * si + dz * co;
      const double qx = std::clamp(lx, -c.hw, c.hw), qz = std::clamp(lz, -c.hd, c.hd), ex = lx - qx, ez = lz - qz, d = std::hypot(ex, ez);
      if (d >= R || d < 1e-6) continue;
      const double ox = ex / d * (R - d), oz = ez / d * (R - d);
      px += ox * co + oz * si; pz += -ox * si + oz * co;
    }
    const double l = std::hypot(px, pz);
    if (l < 1e-5) continue;
    doing.bumped = true; doing.hx = cx - px / l * R; doing.hz = cz - pz / l * R;
    const double m = std::min(l, 0.6) / l;
    pos.x += px * m; pos.z += pz * m;
    const double into = -(px * sx + pz * sz) / l * (v >= 0 ? 1 : -1);
    if (into > 0.3) { v *= 1 - 0.75 * std::min(1.0, into); bumped_ = true; }
    yaw += std::clamp((px * sz - pz * sx) * 0.12 * k, -0.05, 0.05);
  }
}

void PatrolCar::settle(double dt, World& world, double yawRate) {
  pos.x += kvx_ * dt; pos.z += kvz_ * dt;
  kvx_ *= std::exp(-dt * 2.2); kvz_ *= std::exp(-dt * 2.2);
  const double sx = std::sin(yaw), sz = std::cos(yaw);
  auto h = [&](double x, double z) { return world.groundHeight(pos.x + sz * x + sx * z, pos.z - sx * x + sz * z, pos.y + 1.5); };   // (x: left, z: ahead)
  const double fl = h(0.76, 1.45), fr = h(-0.76, 1.45), bl = h(0.76, -1.45), br = h(-0.76, -1.45);
  pos.y = (fl + fr + bl + br) / 4;
  const double p = -std::atan((fl + fr - bl - br) / 5.8), r = std::atan((fl + bl - fr - br) / 3.04), k = fresh_ ? 1 : 1 - std::exp(-dt * 11);
  pitch += (p - pitch) * k; roll += (r - roll) * k;
  fresh_ = false;
  // on its springs: the nose down under the brakes, out over the wheels in a bend
  const double e = 1 - std::exp(-dt * 6.5);
  dive_ += (std::clamp(-acc_ * 0.0055, -0.035, 0.05) - dive_) * e;
  lean_ += (std::clamp(v * yawRate * 0.0060, -0.05, 0.05) - lean_) * e;
  spin += v * dt / 0.36;
}

void PatrolCar::hold(double dt, World& world) {
  const double was = v;
  v = v > 0 ? std::max(0.0, v - 6.5 * dt) : std::min(0.0, v + 6.5 * dt);
  acc_ = dt > 0 ? (v - was) / dt : 0;
  pos.x += std::sin(yaw) * v * dt; pos.z += std::cos(yaw) * v * dt;
  const double yr = v * std::tan(steer) / WB;
  yaw = wrapPi(yaw + yr * dt);
  settle(dt, world, yr);
  there_ = std::fabs(v) < 0.1;
  route_.clear(); routeT_ = 0;   // (setting off again it looks for its way at once, not across the fields first)
}

void PatrolCar::drive(double dtAll, const Order& o, const RoadNet& net, World& world, const Scenery& scenery, const std::vector<Blocker>& near) {
  if (dtAll <= 0) return;
  hot_ = o.hot;
  const double dist = std::hypot(o.goal.x - pos.x, o.goal.z - pos.z);
  there_ = o.pass <= 0 && dist < std::max(0.5, o.stop) + (there_ ? 1.5 : 0.4);
  if (onRoad_ && !route_.empty() && glm::length(routeGoal_ - o.goal) <= 22 && std::hypot(route_.back().x - pos.x, route_.back().z - pos.z) < 5) {
    // (as near as the road goes)
    const std::vector<dvec3> keep = route_;
    hold(dtAll, world);
    route_ = keep; there_ = true;
    return;
  }
  if (there_) { hold(dtAll, world); there_ = true; return; }
  routeT_ -= dtAll;
  const bool close = o.direct || dist < 34;
  if (close) { route_.clear(); routeT_ = 0; }
  else if (routeT_ <= 0 || route_.empty() || glm::length(routeGoal_ - o.goal) > 22) { if (routeT_ <= 0 || glm::length(routeGoal_ - o.goal) > 22) plan(o, net); }

  const int n = std::max(1, int(std::ceil(dtAll / (1.0 / 50))));
  const double dt = dtAll / n;
  for (int it = 0; it < n; it++) {
    const double d = std::hypot(o.goal.x - pos.x, o.goal.z - pos.z), look = std::clamp(5 + std::fabs(v) * 0.55, 6.0, 42.0);
    dvec3 at = o.goal;
    double vt = o.speed, vBend = 90;
    const bool lane = !close && along(look, at, vBend);
    if (lane) vt = std::min(vt, vBend);
    else if (o.hasFace && d > 1) {   // (up to the spot along the line it is to stand on)
      const double back = std::min(d * 0.55, 13.0);
      at = o.goal - dvec3(std::sin(o.face), 0, std::cos(o.face)) * back;
      const double ahead = (at.x - pos.x) * std::sin(yaw) + (at.z - pos.z) * std::cos(yaw);
      if (ahead < 2.5) at = o.goal;
    }
    if (o.pass <= 0) vt = std::min(vt, std::sqrt(2 * (o.hot ? 6.0 : 3.0) * std::max(0.0, d - std::max(0.3, o.stop))) + 0.25);

    // ---- what stands in the way: looked for along the way the car will really take (its lane through the bend, out
    // round something), against the true footprint of what is there. (A bus at its stop across the road, its box turned
    // by a bend, closed the road: the patrol car stood before it for good, Dec 26 2026)
    const double sx = std::sin(yaw), sz = std::cos(yaw), reach = 9 + std::fabs(v) * 1.5 + v * v / (o.hot ? 14 : 8);
    const dvec2 me(pos.x, pos.z);
    dvec2 e0(0);   // (how far off that line it is now: gone after a few metres)
    const double back = std::clamp(2.5 + std::fabs(v) * 0.6, 3.5, 12.0);
    auto laneAt = [&](double q, dvec2& p, dvec2& dir) {
      dvec3 a, b;
      double vm;
      along(q, a, vm); along(q + 1.5, b, vm);
      dir = dvec2(b.x - a.x, b.z - a.z);
      const double l = glm::length(dir);
      dir = l > 0.05 ? dir / l : dvec2(sx, sz);
      p = dvec2(a.x, a.z);
    };
    if (lane) { dvec2 p, d; laneAt(0, p, d); e0 = me - (p + dvec2(d.y, -d.x) * side_); }
    double slowGap = 1e9, slowV = 0, slowS = 0;
    const Blocker* slow = nullptr;
    dvec2 slowP(0), slowD(0, 1);
    for (double q = HALF_L; q < reach + HALF_L && !slow; q += 1.2) {
      dvec2 p, d(sx, sz);
      if (lane) { laneAt(q, p, d); p += dvec2(d.y, -d.x) * side_ + e0 * std::exp(-q / back); }
      else p = me + d * q + dvec2(sz, -sx) * (q < 25 ? steer * q * q / (2 * WB) : 0.0);
      double nearest = 1e9;
      for (const Blocker& b : near) {
        const dvec2 r(b.x - me.x, b.z - me.y);
        if (r.x * sx + r.y * sz < 0.5) continue;
        const double bs = std::sin(b.yaw), bc = std::cos(b.yaw), dx = p.x - b.x, dz = p.y - b.z, m = HALF_W + (b.person ? 0.7 : 0.25);
        const double ex = std::max(0.0, std::fabs(dx * bc - dz * bs) - b.hw), ez = std::max(0.0, std::fabs(dx * bs + dz * bc) - b.hl), w = std::hypot(ex, ez);
        if (w > m || w > nearest) continue;
        nearest = w; slow = &b; slowS = q; slowP = p; slowD = d;
        slowV = b.v * (bs * d.x + bc * d.y);
      }
    }
    const bool slowMan = slow && slow->person;
    if (slow) {
      slowGap = std::max(0.0, slowS - HALF_L + (slowS > HALF_L + 0.1 ? HALF_W : 0.0));
      doing.man = slowMan; doing.bx = slow->x; doing.bz = slow->z;
      const bool stands = lane && slowV < 0.5 && !o.stay && o.speed > 6;
      vt = std::min(vt, std::max(0.0, slowV) + std::sqrt(2 * (o.hot ? 6.5 : 4.0) * std::max(0.0, slowGap - (stands ? 5.5 : slowMan ? 2.5 : 1.6))));   // (room to swing out round what stands there)
      if (stands && std::fabs(v) < 0.6 && slowGap < 7) manT_ += dt;
      // round it, if nobody comes the other way: on its left, else on its right (measured across the lane, there)
      if (lane) { dvec2 p, d; laneAt(slowS, p, d); slowP = p; slowD = d; }
      const dvec2 L(slowD.y, -slowD.x);
      auto across = [&](const Blocker& b, double& at, double& half, double& on, double& len) {
        const double bs = std::sin(b.yaw), bc = std::cos(b.yaw), c = std::fabs(bs * slowD.x + bc * slowD.y), n = std::fabs(bs * L.x + bc * L.y);
        const dvec2 r(b.x - slowP.x, b.z - slowP.y);
        at = glm::dot(r, L); half = b.hw * c + b.hl * n; on = glm::dot(r, slowD); len = b.hw * n + b.hl * c;
      };
      double cAt, cHalf, cOn, cLen;
      across(*slow, cAt, cHalf, cOn, cLen);
      if (!o.stay && (!slowMan || manT_ > 1.2) && slowV < o.speed - 3 && slowGap < 40) {
        // (what is towards the other side of the road is passed on this side, and a car coming the other way never by
        // swinging out into its lane: they stood nose to nose there and the whole road behind them, Dec 27 2026)
        const bool meets = std::sin(slow->yaw) * slowD.x + std::cos(slow->yaw) * slowD.y < -0.3 && !slowMan && cAt > -0.6;
        const int first = cAt > 0.6 ? 1 : 0;
        for (int j = 0; j < 2; j++) {
          const int k = j ^ first;
          const double off = cAt + (k == 0 ? 1 : -1) * (cHalf + HALF_W + (slowMan ? 0.85 : 0.55));
          if ((k == 0 && meets) || std::fabs(off) > 4.6) { sideWant_ = 0; continue; }
          bool clear = o.hot || k == 0 || std::fabs(off) < 1.3;
          for (const Blocker& b : near) {
            double bAt, bHalf, bOn, bLen;
            if (&b == slow) continue;
            across(b, bAt, bHalf, bOn, bLen);
            const double bv = b.v * (std::sin(b.yaw) * slowD.x + std::cos(b.yaw) * slowD.y);
            if (bOn + bLen < -slowS - 1 || bOn - bLen > 16 + std::fabs(v) * 2 + std::max(0.0, -bv) * 2.5) continue;
            if (std::fabs(bAt - off) < HALF_W + bHalf + 0.2) { clear = false; break; }
          }
          if (clear) { sideWant_ = std::clamp(off, -4.2, 4.2); break; }
          sideWant_ = 0;
        }
      }
      // (no room to swing out: a little back first, with nobody behind)
      if (manT_ > 1.4 && slowGap < 6.5 && rev_ <= 0) {
        bool free = true;
        for (const Blocker& b : near) {
          const double dx = b.x - pos.x, dz = b.z - pos.z, lz = dx * sx + dz * sz, lx = dx * sz - dz * sx;
          free = free && !(lz < 0 && lz > -HALF_L - b.hl - 4.5 && std::fabs(lx) < HALF_W + b.hw + 0.4);
        }
        if (free) { rev_ = slowGap < 3 ? 1.4 : 0.9; revSteer_ = 0; }
        manT_ = free ? 0.3 : 0;
      }
    } else { sideWant_ *= std::exp(-dt * 0.9); manT_ = 0; }
    side_ += std::clamp(sideWant_ - side_, -3.0 * dt, 3.0 * dt);
    if (std::fabs(side_) > 0.05) { at.x += sz * side_; at.z -= sx * side_; }

    // ---- the wheels
    const double alpha = wrapPi(std::atan2(at.x - pos.x, at.z - pos.z) - yaw), far = std::max(3.0, std::hypot(at.x - pos.x, at.z - pos.z));
    double k = 2 * std::sin(alpha) / far, vSigned = vt;
    if (turn_ == 0 && std::fabs(alpha) > 1.95 && d > 9) { turn_ = 1; turnT_ = 0; turnSign_ = alpha >= 0 ? 1 : -1; }
    if (turn_ > 0) {
      // round: forward on full lock, back on the other, until it looks the right way
      turnT_ += dt;
      const double lock = std::tan(0.6) / WB;
      if (std::fabs(v) > 6 && turn_ == 1 && turnT_ < 3) { k = turnSign_ * std::min(lock, 7.5 / (v * v)); vSigned = 3.5; }
      else if (turn_ % 2) { k = turnSign_ * lock; vSigned = o.hot ? 5 : 3.2; if (turnT_ > 1.9 || bumped_) { turn_++; turnT_ = 0; } }
      else { k = turnSign_ * lock; vSigned = o.hot ? -4 : -2.6; if (turnT_ > 1.6 || bumped_) { turn_++; turnT_ = 0; } }
      if (std::fabs(alpha) < 0.7 || turn_ > 9) { turn_ = 0; if (!close) routeT_ = std::min(routeT_, 0.0); }
    } else if (std::fabs(alpha) > 1.5) vSigned = std::min(vSigned, 4.0);
    if (rev_ > 0) { rev_ -= dt; vSigned = -3.5; k = revSteer_; }
    const double grip = o.hot ? 8.0 : 4.5;
    k = std::clamp(k, -std::min(std::tan(0.61) / WB, grip / std::max(1.0, v * v)), std::min(std::tan(0.61) / WB, grip / std::max(1.0, v * v)));
    const double want = std::atan(k * WB) * (v < -0.2 || vSigned < 0 ? -1 : 1);
    steer += std::clamp(want - steer, -2.4 * dt, 2.4 * dt);

    // ---- the pedals
    if (!lane && !close) vSigned = std::min(vSigned, 22.0);
    const double gx = world.height(pos.x + sx * 3, pos.z + sz * 3) - world.height(pos.x, pos.z);   // (steep snow ahead)
    if (gx > 1.25 && !lane) vSigned = std::min(vSigned, gx > 1.9 ? 0.0 : 4.0);
    const double up = o.hot ? 6.8 * (1 - 0.6 * std::min(1.0, std::fabs(v) / 70)) : 2.4, down = o.hot ? 9.0 : 4.2, was = v;
    if (vSigned >= v) v = std::min(vSigned, v + (v < 0 ? down : up) * dt); else v = std::max(vSigned, v - (v > 0 ? down : up) * dt);
    acc_ += ((v - was) / dt - acc_) * (1 - std::exp(-dt * 10));

    const double yr = v * std::tan(steer) / WB;
    yaw = wrapPi(yaw + yr * dt);
    pos.x += std::sin(yaw) * v * dt; pos.z += std::cos(yaw) * v * dt;
    collide(scenery);
    settle(dt, world, yr);
    doing.want = vSigned; doing.gap = slowGap; doing.lane = lane; doing.turn = turn_;
    // ---- wanting to and not getting anywhere: back a little, the wheels the other way
    if (rev_ <= 0 && turn_ == 0 && std::fabs(vSigned) > 1.5 && std::fabs(v) < 0.8 && slowGap > 3) stuck_ += dt; else stuck_ = std::max(0.0, stuck_ - dt * 2);
    if (bumped_) stuck_ += dt * 1.5;
    if (stuck_ > 1.4) { stuck_ = 0; rev_ = 1.3; revSteer_ = (alpha >= 0 ? 1 : -1) * std::tan(0.5) / WB; }
  }
}

} // namespace sl
