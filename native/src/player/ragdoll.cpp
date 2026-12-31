#include "player/ragdoll.h"
#include <algorithm>
#include <cmath>

namespace sl {
using namespace three;
namespace {
constexpr double GRAV = 9.81;
// weights (kg) and how thick the body is there (m)
constexpr double KG[Ragdoll::N] = {13, 17, 5.5, 5, 5, 6, 6, 3.4, 3.4, 1.2, 1.2, 4, 4, 2.4, 2.4, 1.2, 1.2, 1.1, 1.1, 1.0, 1.0};
constexpr double RAD[Ragdoll::N] = {0.125, 0.135, 0.125, 0.11, 0.11, 0.075, 0.075, 0.075, 0.075, 0.06, 0.06, 0.085, 0.085, 0.055, 0.055, 0.05, 0.05, 0.015, 0.015, 0.015, 0.015};
inline double len(const V3& a) { return glm::length(a); }
/// how much of a limit's excess (rad) one pass takes back: a push, not a blow
inline double soft(double a) { return clamp(a * 0.35, -0.045, 0.045); }
}

void Ragdoll::carry(const V3& dv) {
  for (int i = 0; i < N; i++) {
    const int s = i == TipL || i == TaiL ? 0 : i == TipR || i == TaiR ? 1 : -1;
    if (s >= 0 && lost[s]) continue;
    v_[i] += dv;
  }
}

void Ragdoll::start(const DollPose& p, const V3& vel, const V3& spin, double feet, unsigned seed) {
  rnd_ = seed * 7919u + 12345u;
  for (int i = 0; i < 4; i++) rnd();
  x_[Pel] = p.pelvis; x_[Che] = p.chest; x_[Hea] = p.head;
  for (int s = 0; s < 2; s++) {
    x_[HipL + s] = p.hip[s]; x_[KneL + s] = p.knee[s]; x_[AnkL + s] = p.ankle[s]; x_[ToeL + s] = p.toe[s];
    x_[ShoL + s] = p.sh[s]; x_[ElbL + s] = p.el[s]; x_[HanL + s] = p.hand[s];
    ski_[s] = p.ski[s]; lost[s] = false; lostAt[s] = 0; load_[s] = 0; grip_[s] = 0.75 + 0.5 * rnd();
    skiUp_[s] = lastUp_[s] = p.skiUp[s];
    if (ski_[s]) { x_[TipL + s] = p.tip[s]; x_[TaiL + s] = p.tail[s]; }
    else { x_[TipL + s] = x_[ToeL + s]; x_[TaiL + s] = x_[AnkL + s]; }
  }
  auto d = [&](int a, int b) { return len(x_[a] - x_[b]); };
  L_.pc = d(Pel, Che); L_.ch = d(Che, Hea); L_.hh = d(HipL, HipR); L_.ss = d(ShoL, ShoR);
  for (int s = 0; s < 2; s++) {
    L_.thigh[s] = d(HipL + s, KneL + s); L_.shin[s] = d(KneL + s, AnkL + s); L_.foot[s] = d(AnkL + s, ToeL + s); L_.kt[s] = d(KneL + s, ToeL + s);
    L_.upper[s] = d(ShoL + s, ElbL + s); L_.fore[s] = d(ElbL + s, HanL + s);
    if (ski_[s]) {
      L_.tipA[s] = d(TipL + s, AnkL + s); L_.taiA[s] = d(TaiL + s, AnkL + s); L_.tipK[s] = d(TipL + s, KneL + s); L_.taiK[s] = d(TaiL + s, KneL + s);
      L_.len[s] = d(TipL + s, TaiL + s); L_.tipT[s] = d(TipL + s, ToeL + s);
    }
  }
  L_.ph = L_.hh / 2; L_.cs = L_.ss / 2;
  {   // (upright: what the trunk's sides and diagonals are, whatever the pose now)
    const double a = (L_.ss - L_.hh) / 2, b = (L_.ss + L_.hh) / 2;
    for (int s = 0; s < 2; s++) { L_.hs[s] = std::hypot(L_.pc, a); L_.hx[s] = std::hypot(L_.pc, b); }
  }
  double M = 0; com_ = V3(0);
  for (int i = 0; i < N; i++) {
    const bool there = i < TipL || ski_[(i - TipL) % 2];
    w8_[i] = there ? 1 / KG[i] : 0; r_[i] = RAD[i]; in_[i] = false;
    if (there) { com_ += x_[i] * KG[i]; M += KG[i]; }
  }
  com_ /= M;
  double lo = 1e9, hi = -1e9;
  for (int i = 0; i < TipL; i++) { lo = std::min(lo, x_[i].y); hi = std::max(hi, x_[i].y); }
  for (int i = 0; i < N; i++) {
    const double k = clamp((x_[i].y - lo) / std::max(0.3, hi - lo), 0, 1);   // (0 at the feet, 1 at the head)
    const double share = lerp(feet, 1, smoothT(k, 0, 0.55));
    v_[i] = vel * share + glm::cross(spin, x_[i] - com_);
    if (i >= ElbL && i <= HanR) v_[i] += V3(rnd() - 0.5, rnd() - 0.3, rnd() - 0.5) * std::min(3.0, 0.12 * len(vel));
    prev_[i] = last_[i] = x_[i];
  }
  vcom_ = vel; w_ = len(spin); t_ = 0; quiet_ = 0; hit = 0;
  on_ = true; rest_ = false;
}

void Ragdoll::link(int a, int b, double L, double k) {
  const V3 d = x_[b] - x_[a];
  const double l = len(d), w = w8_[a] + w8_[b];
  if (l < 1e-9 || w <= 0) return;
  const V3 c = d * (k * (l - L) / (l * w));
  x_[a] += c * w8_[a]; x_[b] -= c * w8_[b];
}
void Ragdoll::range(int a, int b, double lo, double hi) {
  const double l = len(x_[b] - x_[a]);
  if (l < lo) link(a, b, lo, 0.6); else if (l > hi) link(a, b, hi, 0.6);
}
void Ragdoll::turn(const int* A, int na, const int* B, int nb, const V3& axis, double angle) {
  struct Part { V3 c{0}; double I = 1e-6; } p[2];
  for (int k = 0; k < 2; k++) {
    const int* g = k ? B : A; const int n = k ? nb : na;
    double m = 0;
    for (int i = 0; i < n; i++) if (w8_[g[i]] > 0) { p[k].c += x_[g[i]] / w8_[g[i]]; m += 1 / w8_[g[i]]; }
    p[k].c /= std::max(1e-9, m);
    for (int i = 0; i < n; i++) if (w8_[g[i]] > 0) { const V3 q = x_[g[i]] - p[k].c; p[k].I += (glm::dot(q, q) - glm::dot(q, axis) * glm::dot(q, axis)) / w8_[g[i]]; }
  }
  const double sum = p[0].I + p[1].I;
  for (int k = 0; k < 2; k++) {
    const int* g = k ? B : A; const int n = k ? nb : na;
    const Q q = axisAngle(axis, k ? -angle * p[0].I / sum : angle * p[1].I / sum);
    for (int i = 0; i < n; i++) if (w8_[g[i]] > 0) x_[g[i]] = p[k].c + applyQ(x_[g[i]] - p[k].c, q);
  }
}

// a loose ski. (Dec 31 2026, the user: "make it so your skis dont go to far away always just like 15m": its brake bit where it
// came off, and the body slid on, fifty metres and more at speed) While you slide it slides along with you, and its brake
// bites as it gets ahead; once you lie there it comes down to you if it is above, and stops where it is below.
double Ragdoll::looseMu(int s) const {
  const V3 d = (x_[TipL + s] + x_[TaiL + s]) * 0.5 - (rest_ ? lay_ : com_);
  const double off = std::hypot(d.x, d.z), sp = rest_ ? 0.0 : std::hypot(vcom_.x, vcom_.z);
  if (sp > 1.5) {
    const double ahead = (d.x * vcom_.x + d.z * vcom_.z) / sp;
    return lerp(0.02, 1.3, smoothT(ahead, 1, 7)) + 2.0 * smoothT(ahead, 7, 11);
  }
  // (a cliff above you counts as far as well)
  return d.y > -0.6 - 0.05 * off ? lerp(1.3, 0.02, smoothT(std::hypot(off, 1.5 * std::max(0.0, d.y - 0.7 * off)), 4, 11)) : 1.3;
}
// further off than nine metres nothing takes it any further, and from above or on the flat it comes back that far
void Ragdoll::tether(int s, double h) {
  const V3 c = rest_ ? lay_ : com_, m = (x_[TipL + s] + x_[TaiL + s]) * 0.5;
  V3 to(c.x - m.x, 0, c.z - m.z);
  const double off = len(to);
  if (off < 9) return;
  to /= off;
  const V3 v = (v_[TipL + s] + v_[TaiL + s]) * 0.5 - (rest_ ? V3(0) : vcom_);
  const bool below = m.y - c.y < -0.6 - 0.05 * off;
  const double want = below && off < 14 ? 0.0 : std::min(9.0, (off - 8) * 1.2);
  const double a = std::clamp((want - glm::dot(v, to)) * 4.0, 0.0, 16.0);
  for (int i : {TipL + s, TaiL + s}) v_[i] += to * (a * h);
}

void Ragdoll::loose(double h) {
  for (int s = 0; s < 2; s++) {
    if (!lost[s]) continue;
    const int id[2] = {TipL + s, TaiL + s};
    bool down = false;
    tether(s, h);
    for (int i : id) { v_[i].y -= GRAV * h; prev_[i] = x_[i]; x_[i] += v_[i] * h; }
    for (int it = 0; it < 3; it++) {
      link(id[0], id[1], L_.len[s]);
      for (int i : id) { V3 n(0, 1, 0); const double g = ground ? ground(x_[i].x, x_[i].z, x_[i].y, n) : 0, deep = (g + r_[i] - x_[i].y) * n.y; if (deep > 0) { x_[i] += n * deep; down = true; } }
    }
    const double mu = looseMu(s), keep = down ? std::exp(-h * 4 * mu) : 1, most = mu * GRAV * h;
    for (int i : id) {
      v_[i] = (x_[i] - prev_[i]) / h * keep;
      const double l = len(v_[i]);
      if (down) v_[i] = l > most + 0.02 ? v_[i] * (1 - most / l) : V3(0);
      if (down && l <= most + 0.02) x_[i] = prev_[i];
    }
    const V3 ax = normalize(x_[id[0]] - x_[id[1]]);
    V3 n(0, 1, 0);
    const V3 m = (x_[id[0]] + x_[id[1]]) * 0.5;
    if (ground) ground(m.x, m.z, m.y, n);
    if (down) skiUp_[s] = normalize(vlerp(skiUp_[s], n, 1 - std::exp(-h * 9)));
    skiUp_[s] = normalize(skiUp_[s] - ax * glm::dot(skiUp_[s], ax));
  }
}

void Ragdoll::sub(double h) {
  const double sp = len(vcom_);
  auto energy = [&]() {
    double e = 0;
    for (int i = 0; i < N; i++) if (w8_[i] > 0) e += KG[i] * (0.5 * glm::dot(v_[i], v_[i]) + GRAV * x_[i].y);
    return e;
  };
  for (int s = 0; s < 2; s++) if (lost[s]) tether(s, h);
  const double had = energy();
  for (int i = 0; i < N; i++) {
    if (w8_[i] <= 0) continue;
    v_[i].y -= GRAV * h;
    v_[i] *= std::exp(-h * 0.004 * len(v_[i]));   // (the air)
    prev_[i] = x_[i];
    x_[i] += v_[i] * h;
  }
  // (a limp arm that came to lie on top of the body doesn't balance there: it slides off to the front)
  if (sp < 4) {
    const V3 U = normalize(x_[Che] - x_[Pel]);
    V3 R = (x_[HipR] - x_[HipL]) + (x_[ShoR] - x_[ShoL]);
    R = normalize(R - U * glm::dot(R, U));
    const V3 F = glm::cross(U, R);
    for (int s = 0; s < 2; s++) {
      const int ha = HanL + s, el = ElbL + s;
      const double over = x_[ha].y - std::min(x_[Pel].y, x_[Che].y);
      if (in_[ha] || w8_[ha] <= 0 || over < 0.08) continue;
      V3 to = F + R * (s == 0 ? -0.35 : 0.35);
      to.y = 0;
      const double l = len(to);
      if (l < 0.25) continue;   // (on its back: the arm may rest on the belly)
      to *= smoothT(over, 0.08, 0.2) * 5.0 * h / l;
      x_[ha] += to * h; x_[el] += to * (0.6 * h);   // (the speeds come out of the places at the end of the step)
      x_[Che] -= to * (h * (KG[ha] + 0.6 * KG[el]) / KG[Che]);
    }
  }
  // how much the muscles still hold: a fast tumble is ridden out tucked in, then everything goes limp
  const double tense = smoothT(sp, 3, 11) * (1 - 0.5 * smoothT(t_, 2, 5));
  double push[N] = {};
  V3 nrm[N];
  for (int it = 0; it < 7; it++) {
    link(Pel, Che, L_.pc); link(HipL, HipR, L_.hh); link(ShoL, ShoR, L_.ss);
    for (int s = 0; s < 2; s++) {
      link(Pel, HipL + s, L_.ph); link(Che, ShoL + s, L_.cs);
      range(HipL + s, ShoL + s, L_.hs[s] * 0.80, L_.hs[s] * 1.08);           // (bending sideways, twisting)
      range(HipL + s, ShoR - s, L_.hx[s] * 0.90, L_.hx[s] * 1.05);
      link(HipL + s, KneL + s, L_.thigh[s]); link(KneL + s, AnkL + s, L_.shin[s]);
      link(AnkL + s, ToeL + s, L_.foot[s]); link(KneL + s, ToeL + s, L_.kt[s]);
      link(ShoL + s, ElbL + s, L_.upper[s]); link(ElbL + s, HanL + s, L_.fore[s]);
      if (ski_[s]) {
        link(TipL + s, TaiL + s, L_.len[s]); link(TipL + s, AnkL + s, L_.tipA[s]); link(TaiL + s, AnkL + s, L_.taiA[s]);
        link(TipL + s, KneL + s, L_.tipK[s]); link(TaiL + s, KneL + s, L_.taiK[s]); link(TipL + s, ToeL + s, L_.tipT[s]);
      } else if (lost[s]) link(TipL + s, TaiL + s, L_.len[s]);
    }
    link(Che, Hea, L_.ch);
    // the trunk's own axes: up it, to its right, out of its front
    const V3 U = normalize(x_[Che] - x_[Pel]);
    V3 R = (x_[HipR] - x_[HipL]) + (x_[ShoR] - x_[ShoL]);
    R = normalize(R - U * glm::dot(R, U));
    const V3 F = glm::cross(U, R);
    // the head: no further than 50 degrees off the trunk, less backwards (three forces that balance)
    {
      const V3 hd = x_[Hea] - x_[Che];
      const double along = glm::dot(hd, U), back = -glm::dot(hd, F), r = L_.ch / L_.pc;
      auto shove = [&](const V3& c) {
        const double w = w8_[Hea] + (1 + r) * (1 + r) * w8_[Che] + r * r * w8_[Pel];
        x_[Hea] += c * (w8_[Hea] / w); x_[Che] -= c * ((1 + r) * w8_[Che] / w); x_[Pel] += c * (r * w8_[Pel] / w);
      };
      V3 off = hd - U * along;
      if (along < 0.62 * L_.ch && len(off) > 1e-6) shove(normalize(off) * (-0.4 * (0.62 * L_.ch - along)));
      if (back > 0.45 * L_.ch) shove(F * (0.4 * (back - 0.45 * L_.ch)));
    }
    static const int TRUNK[7] = {Pel, Che, HipL, HipR, ShoL, ShoR, Hea};
    for (int s = 0; s < 2; s++) {
      const int hp = HipL + s, kn = KneL + s, an = AnkL + s, to = ToeL + s;
      const double side = s == 0 ? -1 : 1;
      const int LEG[5] = {kn, an, to, TipL + s, TaiL + s}, THIGH[2] = {hp, kn};
      const int nl = ski_[s] ? 5 : 3;
      // the shin's own axes: up it, out of its front (the toes), to its right
      const V3 shin = normalize(x_[kn] - x_[an]);
      V3 f = x_[to] - x_[an];
      f = normalize(f - shin * glm::dot(f, shin));
      const V3 out = glm::cross(f, shin);
      {   // the knee: a hinge, from straight to 135 degrees
        const V3 th = normalize(x_[hp] - x_[kn]);
        const double flex = std::atan2(-glm::dot(th, f), glm::dot(th, shin));
        double off = 0;
        if (flex < 0.02 && flex > -1.9) off = 0.02 - flex; else if (flex > 2.35 || flex <= -1.9) off = (flex > 0 ? 2.35 - flex : -(flex + 2 * 3.14159265358979 - 2.35));
        if (std::fabs(off) > 1e-4) turn(THIGH, 2, LEG, nl, out, soft(off));
        const double lat = std::asin(clamp(glm::dot(th, out), -1, 1));
        if (std::fabs(lat) > 0.15) turn(THIGH, 2, LEG, nl, f, soft(lat > 0 ? 0.15 - lat : -0.15 - lat));
      }
      {   // the hip: the thigh 25 degrees back at most and 17 across, turned 45 in its socket
        const V3 th = normalize(x_[kn] - x_[hp]);
        const double ext = std::atan2(-glm::dot(th, F), std::max(0.05, -glm::dot(th, U)));
        if (ext > 0.44) turn(THIGH, 2, TRUNK, 7, R, soft(ext - 0.44));
        const double cross = std::asin(clamp(-side * glm::dot(th, R), -1, 1));
        if (cross > 0.30) turn(THIGH, 2, TRUNK, 7, F, -side * soft(cross - 0.30));
        const V3 r2 = R + th * -glm::dot(R, th);
        if (len(r2) > 0.35) {
          const V3 r1 = normalize(r2);
          const double tw = std::atan2(-glm::dot(glm::cross(r1, out), th), glm::dot(r1, out));
          if (std::fabs(tw) > 0.8) turn(LEG, nl, TRUNK, 7, -th, soft(tw > 0 ? 0.8 - tw : -0.8 - tw));
        }
      }
      range(hp, an, (L_.thigh[s] + L_.shin[s]) * 0.38, 10);
      range(kn, Che, 0.30, 10); range(kn, Hea, 0.26, 10);
      range(HanL + s, Pel, 0.17, 10); range(HanL + s, Che, 0.18, 10); range(HanL + s, Hea, 0.17, 10); range(ElbL + s, Pel, 0.16, 10); range(ElbL + s, Che, 0.20, 10);
      range(ShoL + s, HanL + s, 0.17, 10);
      if (it == 0 && tense > 0.01) {   // (once a step, so that the joints' limits have the last word)
        const double kh = len(x_[HanL + s] - x_[Hea]), kk = len(x_[kn] - x_[Che]);
        if (kh > 0.34) link(HanL + s, Hea, 0.34, std::min(1.0, 0.0011 * tense / (kh - 0.34)));
        if (kk > 0.52) link(kn, Che, 0.52, std::min(1.0, 0.0008 * tense / (kk - 0.52)));
      }
    }
    range(KneL, KneR, 0.15, (L_.thigh[0] + L_.thigh[1]) * 0.80);
    range(AnkL, AnkR, 0.16, (L_.thigh[0] + L_.thigh[1]) * 1.25);
    range(HanL, HanR, 0.10, 10);
    // ---- what it lies on and runs into
    for (int i = 0; i < N; i++) {
      if (w8_[i] <= 0) continue;
      if (it == 0) { gn_[i] = V3(0, 1, 0); gy_[i] = ground ? ground(x_[i].x, x_[i].z, x_[i].y, gn_[i]) : 0; gx_[i] = x_[i].x; gz_[i] = x_[i].z; }
      const V3 n = gn_[i];
      const double g = gy_[i] - (n.x * (x_[i].x - gx_[i]) + n.z * (x_[i].z - gz_[i])) / n.y;
      double deep = (g + r_[i] * 0.72 - x_[i].y) * n.y;   // (it presses a little into the snow)
      if (deep > 0) {
        if (it == 0) {   // (what was in there before this step comes out without being thrown)
          const double g0 = gy_[i] - (n.x * (prev_[i].x - gx_[i]) + n.z * (prev_[i].z - gz_[i])) / n.y, was = (g0 + r_[i] * 0.72 - prev_[i].y) * n.y;
          if (was > 0) prev_[i] += n * std::min(was, deep);
        }
        x_[i] += n * deep; push[i] += deep; nrm[i] = n;
      }
      if (solid && it % 3 == 0) {
        V3 q = x_[i], sn(0);
        if (solid(q, r_[i], sn)) {
          if (it == 0) { V3 p0 = prev_[i], s0(0); if (solid(p0, r_[i], s0)) { const V3 out = p0 - prev_[i]; const double l = len(out), c = std::min(l, 0.012); if (l > 1e-9) { prev_[i] += out * (c / l); q = x_[i] + (q - x_[i]) * std::min(1.0, (len(x_[i] - prev_[i]) + 0.02) / std::max(1e-6, len(q - x_[i]))); } } }
          push[i] += len(q - x_[i]); nrm[i] = sn; x_[i] = q;
        }
      }
    }
  }
  // the speeds that came out of it, the snow's drag, the blows
  const double grow = 1 + 1.5 * smoothT(t_, 0.5, 4.0);   // (it digs in: on a steep run too it comes to rest)
  double blow = 0, touching = 0;
  for (int i = 0; i < N; i++) {
    if (w8_[i] <= 0) continue;
    V3 v = (x_[i] - prev_[i]) / h;
    if (push[i] > 0) {
      const V3 n = nrm[i];
      const double into = -glm::dot(v_[i], n);
      V3 vt = v - n * glm::dot(v, n);
      const double l = len(vt);
      double mu = 0.58 * grow;
      if (i >= TipL) {
        const int s = (i - TipL) % 2;
        const V3 ax = normalize(x_[TipL + s] - x_[TaiL + s]);
        const double al = l > 1e-6 ? std::fabs(glm::dot(vt, ax)) / l : 1;
        mu = ski_[s] ? lerp(0.62, 0.08, al * al) : looseMu(s);   // (along it glides, across it bites)
      } else if (i == HanL || i == HanR) mu = 0.6 * grow;
      const double most = mu * push[i] / h;
      vt = l > most ? vt * (1 - most / l) : V3(0);
      vt *= std::exp(-h * (i >= TipL ? (ski_[(i - TipL) % 2] ? 0.1 : 1.2 * looseMu((i - TipL) % 2)) : 0.35));
      v = vt + n * std::max(0.0, glm::dot(v, n)) * 0.6;
      x_[i] = prev_[i] + v * h;
      if (i < TipL && into > 2.2 && !in_[i]) { const double b = into * std::sqrt(KG[i] / 13); if (b > blow) { blow = b; hitAt = x_[i]; } }
      in_[i] = true;
      if (i < TipL) touching += KG[i];
      if (i >= TipL) {   // the binding: what the ski's end is wrenched with
        const int s = (i - TipL) % 2;
        if (ski_[s]) load_[s] += (len(v_[i] - v) * 0.55 + std::max(0.0, into) * 0.25) * 0.5 * (0.12 + 0.88 * smoothT(sp, 3, 24));
      }
    } else if (in_[i]) in_[i] = false;
    v_[i] = v;
  }
  hit = std::max(hit, blow);
  // ---- as one body: its middle, its turning; the joints' own rubbing against it
  double M = 0; V3 c(0), p(0);
  for (int i = 0; i < N; i++) {
    if (w8_[i] <= 0 || (i >= TipL && lost[(i - TipL) % 2])) continue;
    c += x_[i] * KG[i]; p += v_[i] * KG[i]; M += KG[i];
  }
  c /= M; p /= M;
  V3 Lm(0); glm::dmat3 I(0);
  for (int i = 0; i < N; i++) {
    if (w8_[i] <= 0 || (i >= TipL && lost[(i - TipL) % 2])) continue;
    const V3 q = x_[i] - c;
    Lm += glm::cross(q, v_[i] - p) * KG[i];
    const double qq = glm::dot(q, q);
    for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) I[a][b] += KG[i] * ((a == b ? qq : 0) - q[a] * q[b]);
  }
  for (int a = 0; a < 3; a++) I[a][a] += 0.05;
  V3 om = glm::inverse(I) * Lm;
  const double rate = len(om), cap = 13;
  const double rub = std::exp(-h * lerp(5.5, 2.6, smoothT(sp, 2, 12)));
  // (the snow it rolls through takes the turning out of it: a roll or two and it slides, not one cartwheel after another)
  const V3 om2 = (rate > cap ? om * (cap / rate) : om) * std::exp(-h * (0.35 + 5.0 * std::min(1.0, touching / 26)));
  for (int i = 0; i < N; i++) {
    if (w8_[i] <= 0 || (i >= TipL && lost[(i - TipL) % 2])) continue;
    const V3 q = x_[i] - c;
    v_[i] = p + glm::cross(om2, q) + (v_[i] - p - glm::cross(om, q)) * rub;
    const double l = len(v_[i]);
    if (l > 75) v_[i] *= 75 / l;
  }
  {   // no step may leave it with more energy than it had: joints at their limits don't kick
    const double over = energy() - had;
    if (over > 0) {
      double in = 0;
      for (int i = 0; i < N; i++) if (w8_[i] > 0 && !(i >= TipL && lost[(i - TipL) % 2])) { const V3 q = v_[i] - p; in += 0.5 * KG[i] * glm::dot(q, q); }
      const double k = in > 1e-9 ? std::sqrt(std::max(0.0, 1 - over / in)) : 1;
      for (int i = 0; i < N; i++) if (w8_[i] > 0 && !(i >= TipL && lost[(i - TipL) % 2])) v_[i] = p + (v_[i] - p) * k;
    }
  }
  com_ = c; vcom_ = p; w_ = std::min(rate, cap);
  // ---- the skis: which way their tops face; the bindings
  for (int s = 0; s < 2; s++) {
    if (ski_[s]) {
      const V3 ax = normalize(x_[TipL + s] - x_[TaiL + s]);
      V3 up = x_[KneL + s] - x_[AnkL + s];
      up = up - ax * glm::dot(up, ax);
      if (len(up) > 0.05) skiUp_[s] = normalize(up);
      load_[s] *= std::exp(-h * 9);
      if (bindings && load_[s] > 17 * grip_[s] && t_ > 0.03) {
        ski_[s] = false; lost[s] = true; lostAt[s] = t_;
        const V3 kick = skiUp_[s] * -1.2 + V3(rnd() - 0.5, 0.5 + rnd(), rnd() - 0.5) * 1.6;
        v_[TipL + s] += kick + V3(rnd() - 0.5, rnd() * 0.6, rnd() - 0.5) * 2.0; v_[TaiL + s] += kick;
      }
    } else if (lost[s]) {
      const V3 ax = normalize(x_[TipL + s] - x_[TaiL + s]);
      V3 n(0, 1, 0);
      const V3 m = (x_[TipL + s] + x_[TaiL + s]) * 0.5;
      const double g = ground ? ground(m.x, m.z, m.y, n) : 0;
      V3 up = m.y - g < 0.25 ? normalize(vlerp(skiUp_[s], n, 1 - std::exp(-h * 9))) : skiUp_[s];
      skiUp_[s] = normalize(up - ax * glm::dot(up, ax));
    }
  }
}

void Ragdoll::step(double dt) {
  if (!on_) return;
  for (int i = 0; i < N; i++) last_[i] = x_[i];
  lastUp_[0] = skiUp_[0]; lastUp_[1] = skiUp_[1];
  if (rest_) { loose(dt); return; }
  sub(dt / 2); sub(dt / 2);
  t_ += dt;
  quiet_ = len(vcom_) < 0.55 && w_ < 1.4 ? quiet_ + dt : 0;
}

DollPose Ragdoll::pose(double a) const {
  auto at = [&](int i) { return vlerp(last_[i], x_[i], a); };
  DollPose p;
  p.pelvis = at(Pel); p.chest = at(Che); p.head = at(Hea);
  for (int s = 0; s < 2; s++) {
    p.hip[s] = at(HipL + s); p.knee[s] = at(KneL + s); p.ankle[s] = at(AnkL + s); p.toe[s] = at(ToeL + s);
    p.sh[s] = at(ShoL + s); p.el[s] = at(ElbL + s); p.hand[s] = at(HanL + s);
    p.tip[s] = at(TipL + s); p.tail[s] = at(TaiL + s);
    p.skiUp[s] = normalize(vlerp(lastUp_[s], skiUp_[s], a)); p.ski[s] = ski_[s];
  }
  return p;
}
} // namespace sl
