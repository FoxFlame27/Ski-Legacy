#include "game/navguide.h"
#include "core/log.h"
#include <algorithm>
#include <cmath>
#include <queue>

namespace sl {

namespace {
constexpr double CELL = 64, STEP = 9;
int64_t key(int x, int z) { return (int64_t(x) << 32) ^ int64_t(uint32_t(z)); }
int cellOf(double v) { return int(std::floor(v / CELL)); }
double turnOf(const dvec2& a, const dvec2& b) { return -wrapPi(std::atan2(b.x, b.y) - std::atan2(a.x, a.y)); }   // (+ = right)
} // namespace

void NavGuide::load(std::vector<Way> ways) {
  ways_ = std::move(ways);
  nodes_.clear(); grid_.clear();
  std::vector<std::pair<int, int>> range(ways_.size());   // first node, count
  for (size_t w = 0; w < ways_.size(); w++) {
    const Way& W = ways_[w];
    range[w].first = int(nodes_.size());
    double acc = 1e9;
    for (size_t i = 0; i < W.pts.size(); i++) {
      if (i) acc += glm::length(W.pts[i] - W.pts[i - 1]);
      if (acc < STEP && i + 1 < W.pts.size()) continue;
      acc = 0;
      grid_[key(cellOf(W.pts[i].x), cellOf(W.pts[i].y))].push_back(int(nodes_.size()));
      nodes_.push_back({W.pts[i], int(w)});
    }
    range[w].second = int(nodes_.size()) - range[w].first;
  }
  out_.assign(nodes_.size(), {}); in_.assign(nodes_.size(), {});
  auto join = [&](int a0, int b0, float c) { out_[size_t(a0)].push_back({b0, c}); in_[size_t(b0)].push_back({a0, c}); };
  for (size_t w = 0; w < ways_.size(); w++) {
    const Kind k = ways_[w].kind;
    const int n0 = range[w].first, n = range[w].second;
    for (int i = 1; i < n; i++) {
      const int a0 = n0 + i - 1, b0 = n0 + i;
      const float c = float(glm::length(nodes_[size_t(b0)].p - nodes_[size_t(a0)].p)) * (k == Kind::Lift ? 0.6f : 1.f);
      join(a0, b0, c);
      if (k == Kind::Road || k == Kind::Ring) join(b0, a0, c);
    }
    if (k == Kind::Ring && n > 2) { const float c = float(glm::length(nodes_[size_t(n0)].p - nodes_[size_t(n0 + n - 1)].p)); join(n0 + n - 1, n0, c); join(n0, n0 + n - 1, c); }
  }
  // ---- where ways meet: along each way the closest approach of every other, once per stretch that runs beside it
  auto isRoad = [&](int w) { return ways_[size_t(w)].kind == Kind::Road || ways_[size_t(w)].kind == Kind::Ring; };
  size_t links = 0;
  auto firstOf = [&](int w) { return range[size_t(w)].first; };
  auto lastOf = [&](int w) { return range[size_t(w)].first + range[size_t(w)].second - 1; };
  for (size_t w = 0; w < ways_.size(); w++) {
    const bool road = isRoad(int(w)), lift = ways_[w].kind == Kind::Lift;
    struct Near { int from = -1, to = -1; double d = 1e9; int last = -1; };
    std::unordered_map<int, Near> run;
    auto flush = [&](const Near& q) {
      if (q.from < 0) return;
      const float c = float(q.d) + (road ? 5.f : 60.f);   // (a run is not left for the few metres it saves)
      join(q.from, q.to, c); join(q.to, q.from, c);
      links++;
    };
    const int n0 = range[w].first, n = range[w].second;
    for (int i = 0; i < n; i++) {
      const bool end = i == 0 || i == n - 1;
      if (lift && !end) continue;
      // (a road's end reaches the lane it joins; between lifts, and from a run's end to one, there is a short walk)
      const double R = road ? (end ? 24 : 8) : lift ? 260 : 26;
      const dvec2 p = nodes_[size_t(n0 + i)].p;
      const int cx = cellOf(p.x), cz = cellOf(p.y), rc = int(std::ceil(R / CELL));
      std::unordered_map<int, std::pair<int, double>> best;
      double least = 1e9;
      for (int x = cx - rc; x <= cx + rc; x++) for (int z = cz - rc; z <= cz + rc; z++) {
        auto it = grid_.find(key(x, z));
        if (it == grid_.end()) continue;
        for (int j : it->second) {
          const int wb = nodes_[size_t(j)].way;
          if (wb == int(w) || isRoad(wb) != road) continue;
          const double dd = glm::length(nodes_[size_t(j)].p - p);
          if (dd > R) continue;
          if (lift) {
            // (on at the bottom: from a run passing by, a run's end, another lift; off at the top: on to a run, a lift's bottom)
            const bool lb = ways_[size_t(wb)].kind == Kind::Lift, fst = j == firstOf(wb), lst = j == lastOf(wb);
            if (i == 0 ? !(lst || (!lb && dd <= 110) || (lb && fst)) : !(fst || (!lb && dd <= 140))) continue;
          }
          auto b0 = best.find(wb);
          if (b0 == best.end() || dd < b0->second.second) best[wb] = {j, dd};
          least = std::min(least, dd);
        }
      }
      for (const auto& kv : best) {
        const int wb = kv.first, j = kv.second.first;
        const double dd = kv.second.second;
        if (road && end && dd > least + 4) continue;   // (at a roundabout: the ring, not the roads across it)
        if (lift) {
          if (i == 0) join(j, n0 + i, float(dd) * 1.5f + 40); else join(n0 + i, j, float(dd) * 1.5f + 5);
          links++;
          continue;
        }
        if (ways_[size_t(wb)].kind == Kind::Lift) continue;   // (joined from the lift's side)
        Near& q = run[wb];
        if (q.from >= 0 && i - q.last > 2) { flush(q); q = Near(); }
        if (dd < q.d) { q.d = dd; q.from = n0 + i; q.to = j; }
        q.last = i;
        if (end) flush(Near{n0 + i, j, dd, i});
      }
    }
    for (const auto& kv : run) flush(kv.second);
  }
  next_.assign(nodes_.size(), -1); cost_.assign(nodes_.size(), 1e18f);
  has_ = false;
  SL_INFO("guide: %zu ways, %zu points, %zu joins", ways_.size(), nodes_.size(), links);
}

bool NavGuide::usable(int way, Mode m) const {
  const Kind k = ways_[size_t(way)].kind;
  return m == Mode::Drive ? k == Kind::Road || k == Kind::Ring : m == Mode::Ski && (k == Kind::Run || k == Kind::Lift);
}

int NavGuide::nearest(const dvec2& p, Mode m, double maxD) const {
  int best = -1;
  double bd = maxD;
  const int rc = int(std::ceil(maxD / CELL)), cx = cellOf(p.x), cz = cellOf(p.y);
  for (int x = cx - rc; x <= cx + rc; x++) for (int z = cz - rc; z <= cz + rc; z++) {
    auto it = grid_.find(key(x, z));
    if (it == grid_.end()) continue;
    for (int j : it->second) {
      if (!usable(nodes_[size_t(j)].way, m)) continue;
      const double dd = glm::length(nodes_[size_t(j)].p - p);
      if (dd < bd) { bd = dd; best = j; }
    }
  }
  return best;
}

std::string NavGuide::roadAt(const dvec2& p, double maxD) const {
  const int n = nearest(p, Mode::Drive, maxD);
  return n < 0 ? std::string() : ways_[size_t(nodes_[size_t(n)].way)].name;
}

// Dijkstra from the mark against the ways' direction: next_ leads there from every point
void NavGuide::search(Mode m, int goal) {
  std::fill(next_.begin(), next_.end(), -1);
  std::fill(cost_.begin(), cost_.end(), 1e18f);
  using Q = std::pair<float, int>;
  std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
  cost_[size_t(goal)] = 0;
  q.push({0.f, goal});
  while (!q.empty()) {
    const Q top = q.top();
    q.pop();
    if (top.first > cost_[size_t(top.second)]) continue;
    for (const Edge& e : in_[size_t(top.second)]) {
      if (!usable(nodes_[size_t(e.to)].way, m)) continue;
      const float c = top.first + e.cost;
      if (c < cost_[size_t(e.to)]) { cost_[size_t(e.to)] = c; next_[size_t(e.to)] = top.second; q.push({c, e.to}); }
    }
  }
}

void NavGuide::follow(const dvec2& pos, const dvec2& fwd, const dvec2& to) {
  route_.clear();
  st_.step = Step::None;
  const bool ski = mode_ == Mode::Ski;
  int n = nearest(pos, mode_, ski ? 90 : 45);
  if (n < 0) return;
  // the point to go on from: near you and well on the way (not simply the nearest: that may lie behind, or on a side road)
  double bc = 1e17;
  {
    const double R = glm::length(nodes_[size_t(n)].p - pos) + 16;
    const int rc = int(std::ceil(R / CELL)), cx = cellOf(pos.x), cz = cellOf(pos.y);
    n = -1;
    for (int x = cx - rc; x <= cx + rc; x++) for (int z = cz - rc; z <= cz + rc; z++) {
      auto it = grid_.find(key(x, z));
      if (it == grid_.end()) continue;
      for (int j : it->second) {
        const int w = nodes_[size_t(j)].way;
        const double dd = glm::length(nodes_[size_t(j)].p - pos);
        if (dd > R || !usable(w, mode_)) continue;
        const double c = dd * 1.3 + double(cost_[size_t(j)]) + (ski && w != way_ ? 120 : 0);
        if (c < bc) { bc = c; n = j; }
      }
    }
  }
  if (ski) {
    // at a lift on the way: ride it (and no wavering between two while you walk up to one)
    int at = -1;
    double ad = 70;
    for (size_t j = 0; j + 1 < nodes_.size(); j++) {
      const int w = nodes_[j].way;
      if (ways_[size_t(w)].kind != Kind::Lift || next_[j] != int(j) + 1 || nodes_[j + 1].way != w) continue;
      const double dd = glm::length(nodes_[j].p - pos) - (w == lift_ ? 60 : 0);
      if (dd < ad && double(cost_[j]) < bc + 200) { ad = dd; at = int(j); }
    }
    lift_ = at < 0 ? -1 : nodes_[size_t(at)].way;
    if (at >= 0) {
      way_ = lift_;
      route_.push_back(pos);
      for (int k = at, guard = 0; k >= 0 && guard < 20000; k = next_[size_t(k)], guard++) route_.push_back(nodes_[size_t(k)].p);
      route_.push_back(to);
      st_.step = Step::Lift; st_.onto = ways_[size_t(lift_)].name; st_.dist = glm::length(nodes_[size_t(at)].p - pos);
      for (size_t i = 1; i < route_.size(); i++) st_.left += glm::length(route_[i] - route_[i - 1]);   // (in metres: the search weighs lifts and changes)
      return;
    }
  }
  if (n < 0) return;
  way_ = nodes_[size_t(n)].way;
  // (past this point already: go on from the next one)
  if (next_[size_t(n)] >= 0) {
    const dvec2 a0 = nodes_[size_t(n)].p, b0 = nodes_[size_t(next_[size_t(n)])].p;
    if (glm::dot(b0 - a0, pos - a0) > 0) n = next_[size_t(n)];
  }
  std::vector<int> way;      // per route point: the way it lies on
  std::vector<double> s;
  route_.push_back(pos); way.push_back(nodes_[size_t(n)].way); s.push_back(0);
  for (int k = n, guard = 0; k >= 0 && guard < 20000; k = next_[size_t(k)], guard++) {
    s.push_back(s.back() + glm::length(nodes_[size_t(k)].p - route_.back()));
    route_.push_back(nodes_[size_t(k)].p); way.push_back(nodes_[size_t(k)].way);
  }
  const double end = s.back();
  route_.push_back(to);
  st_.left = end + glm::length(to - route_[route_.size() - 2]);
  st_.here = ways_[size_t(way[0])].name;
  auto at = [&](double q) {
    q = std::clamp(q, 0.0, end);
    size_t i = 1;
    while (i + 1 < s.size() && s[i] < q) i++;
    const double l = s[i] - s[i - 1], f = l > 1e-6 ? (q - s[i - 1]) / l : 1;
    return route_[i - 1] + (route_[i] - route_[i - 1]) * f;
  };
  auto dirAt = [&](double q0, double q1) { const dvec2 v = at(q1) - at(q0); return v; };
  // the wrong way round on the road
  const dvec2 first = dirAt(3, 22);
  if (mode_ == Mode::Drive && end > 30 && glm::length(first) > 4 && std::fabs(turnOf(fwd, first)) > 2.1) { st_.step = Step::Round; st_.turn = PI; st_.dist = 0; st_.onto = st_.here; return; }
  for (size_t i = 1; i < way.size(); i++) {
    if (way[i] == way[i - 1]) continue;
    const Way& A = ways_[size_t(way[i - 1])];
    const Way* B = &ways_[size_t(way[i])];
    double in = s[i - 1], out = s[i];
    if (B->kind == Kind::Lift) { st_.step = Step::Lift; st_.turn = 0; st_.dist = in; st_.onto = B->name; return; }
    if (A.kind == Kind::Lift) continue;
    size_t j = i;
    if (B->kind == Kind::Ring) {   // (a roundabout is one turn: from the way in to the way out)
      while (j + 1 < way.size() && way[j + 1] == way[i]) j++;
      if (j + 1 >= way.size()) break;
      j++;
      out = s[j]; B = &ways_[size_t(way[j])];
    }
    // (a touch of another way that is left again at once is no turn)
    size_t k = j;
    while (k + 1 < way.size() && way[k + 1] == way[j]) k++;
    if (k + 1 < way.size() && s[k] - s[j] < (ski ? 40 : 12)) { i = k; continue; }
    if (ski && (in < 12 || st_.left - out < 60)) continue;
    if (!ski && B->name == A.name && A.kind != Kind::Ring && B == &ways_[size_t(way[i])]) continue;   // (the same road goes on)
    // (close to it the way you face is the way in: the arrow straightens as you turn)
    const dvec2 va = in < 14 ? fwd : dirAt(in - (ski ? 40 : 24), in - 3), vb = dirAt(out + 3, out + (ski ? 60 : 24));
    i = j;   // (no turn after all: a roundabout driven straight over is passed as a whole)
    if (glm::length(va) < 0.1) continue;
    double t = turnOf(va, vb);
    if (std::fabs(t) < 0.4) {
      if (!ski || B->name == A.name || B->name.empty()) continue;
      t = t < 0 ? -0.6 : 0.6;   // (runs part at a narrow angle: which side is what matters)
    }
    st_.step = Step::Turn; st_.turn = t; st_.dist = in; st_.onto = B->name;
    return;
  }
  st_.step = st_.left < 400 ? Step::Arrive : Step::Ahead;
  st_.turn = 0; st_.dist = st_.left; st_.onto = st_.here;
}

const NavGuide::State& NavGuide::update(double now, Mode mode, const dvec2& pos, const dvec2& fwd, bool mark, const dvec2& to) {
  if (nodes_.empty()) return st_;
  const bool fresh = mode != mode_ || mark != has_ || (mark && glm::length(to - to_) > 6);
  if (!fresh && now - at_ < 0.15 && now >= at_) return st_;
  at_ = now;
  if (fresh) {
    mode_ = mode; has_ = mark; to_ = to;
    way_ = lift_ = -1;
    if (mark && mode != Mode::Off) {
      const int goal = nearest(to, mode, mode == Mode::Drive ? 260 : 160);
      if (goal >= 0) search(mode, goal); else std::fill(cost_.begin(), cost_.end(), 1e18f);
    }
  }
  st_ = State();
  route_.clear();
  if (mode == Mode::Off) return st_;
  const int n = nearest(pos, mode, mode == Mode::Drive ? 9 : 45);
  if (n >= 0) st_.here = ways_[size_t(nodes_[size_t(n)].way)].name;
  if (mark && (mode == Mode::Drive || glm::length(to - pos) > 250)) follow(pos, fwd, to);   // (on skis the last stretch is by the compass)
  return st_;
}

} // namespace sl
