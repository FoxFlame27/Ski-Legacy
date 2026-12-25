#include "engine/engine_synth.h"
#include <algorithm>
#include <cmath>

namespace sl::audio_detail {

namespace {
constexpr float SR = 48000, PI2 = 6.28318531f;

struct Body { float f, q, g; };
struct Voice {
  const char* car;
  bool electric;
  int cyl;
  float fire[10];              // crank degrees of 720, in firing order
  uint8_t bank[10];
  float idle, red;
  float spread;                // how unlike each other the cylinders are (the lope)
  float head[2], headFb;       // ms there and back in each bank's manifold, how much comes back
  float tail, tailFb;          // the same for the whole exhaust
  Body body[3];                // the silencer's and the floor pan's own notes
  float lp0, lpRev, lpLoad;    // Hz the silencer lets through: at idle, + with the revs, + with the throttle
  float grit, drive;           // gas noise; how hard it is driven into its limits
  float intake, intakeF;
  float mech;
  float turbo, bov, pops, gain;
  const char* rec;
};

// (RS6 and GLS: cross-plane V8s, 1-5-4-8-6-3-7-2 and 1-5-4-2-6-3-7-8; the SLS the same without turbos through its side
// pipes; the Huracan's 90-degree V10 without split pins fires 54 and 90 degrees apart in turn)
const Voice VOICES[] = {
  {"", false, 4, {0, 180, 360, 540}, {0, 0, 0, 0}, 800, 6500, 0.08f, {3.9f, 3.9f}, 0.32f, 14, 0.26f, {{90, 1.4f, 0.8f}, {200, 1.6f, 0.55f}, {460, 1.3f, 0.3f}},
   400, 1800, 1900, 0.4f, 1.4f, 0.22f, 280, 0.026f, 0.3f, 0.2f, 0, 0.9f, "i4"},
  {"car_vw_golf_gti", false, 4, {0, 180, 360, 540}, {0, 0, 0, 0}, 820, 6800, 0.10f, {3.6f, 3.6f}, 0.38f, 11.5f, 0.30f, {{95, 1.6f, 0.9f}, {210, 2.0f, 0.7f}, {520, 1.4f, 0.45f}},
   520, 2600, 2600, 0.55f, 1.7f, 0.30f, 330, 0.030f, 0.8f, 0.7f, 0.8f, 1, "gti"},
  {"car_audi_rs6", false, 8, {0, 90, 180, 270, 360, 450, 540, 630}, {0, 1, 0, 1, 1, 0, 1, 0}, 680, 6800, 0.16f, {4.4f, 5.0f}, 0.34f, 15, 0.34f, {{72, 1.4f, 1.2f}, {165, 1.6f, 0.8f}, {430, 1.3f, 0.4f}},
   420, 2300, 2500, 0.6f, 2.0f, 0.22f, 260, 0.018f, 0.6f, 0.35f, 1, 1.2f, "v8"},
  {"car_bmw_x3", false, 4, {0, 180, 360, 540}, {0, 0, 0, 0}, 720, 6700, 0.06f, {4.2f, 4.2f}, 0.28f, 16, 0.22f, {{80, 1.3f, 0.8f}, {180, 1.5f, 0.5f}, {420, 1.2f, 0.25f}},
   330, 1500, 1500, 0.32f, 1.2f, 0.18f, 240, 0.022f, 0.45f, 0.2f, 0, 0.8f, "i4"},
  {"car_mercedes_sls", false, 8, {0, 90, 180, 270, 360, 450, 540, 630}, {0, 1, 0, 0, 1, 0, 1, 1}, 780, 7200, 0.24f, {5.2f, 6.1f}, 0.42f, 13, 0.36f, {{88, 1.5f, 1.0f}, {230, 1.7f, 0.9f}, {640, 1.2f, 0.55f}},
   620, 3400, 3200, 0.75f, 2.4f, 0.35f, 300, 0.022f, 0, 0, 1.3f, 1.05f, "v8"},
  {"car_lamborghini_huracan", false, 10, {0, 54, 144, 198, 288, 342, 432, 486, 576, 630}, {0, 1, 0, 1, 0, 1, 0, 1, 0, 1}, 1000, 8500, 0.10f, {2.7f, 2.9f}, 0.40f, 8, 0.32f, {{130, 1.4f, 0.7f}, {390, 1.8f, 0.9f}, {1050, 1.3f, 0.6f}},
   900, 4600, 3800, 0.6f, 2.2f, 0.45f, 520, 0.030f, 0, 0, 1.2f, 1, ""},
  {"car_toyota_gr_yaris", false, 3, {0, 240, 480}, {0, 0, 0}, 950, 7100, 0.12f, {3.4f, 3.4f}, 0.36f, 10, 0.32f, {{85, 1.6f, 0.9f}, {190, 1.8f, 0.8f}, {600, 1.4f, 0.5f}},
   560, 2900, 2500, 0.6f, 1.8f, 0.36f, 380, 0.035f, 1, 1, 0.6f, 0.95f, ""},
  {"car_mercedes_gls", false, 8, {0, 90, 180, 270, 360, 450, 540, 630}, {0, 1, 0, 0, 1, 0, 1, 1}, 640, 6400, 0.10f, {4.8f, 5.3f}, 0.28f, 17, 0.26f, {{66, 1.3f, 1.1f}, {150, 1.5f, 0.6f}, {360, 1.2f, 0.25f}},
   300, 1500, 1500, 0.35f, 1.4f, 0.14f, 210, 0.014f, 0.35f, 0.1f, 0, 1.05f, "v8"},
  {"car_tesla_m3", true, 0, {}, {}, 0, 17900, 0, {1, 1}, 0, 1, 0, {}, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0.8f, ""},
  {"car_audi_etron_gt", true, 1, {}, {}, 0, 16000, 0, {1, 1}, 0, 1, 0, {}, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, ""},
  {"car_porsche_taycan", true, 2, {}, {}, 0, 16000, 0, {1, 1}, 0, 1, 0, {}, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, ""}};
constexpr int N_VOICES = int(sizeof VOICES / sizeof VOICES[0]);
const float ODD[10] = {0.9f, -0.7f, 0.3f, -1.0f, 0.6f, -0.2f, 1.0f, -0.8f, 0.1f, 0.5f};   // (cylinder by cylinder, x spread)
const Voice& V(int i) { return VOICES[i < 0 || i >= N_VOICES ? 0 : i]; }

float clamp01(float x) { return std::clamp(x, 0.f, 1.f); }
float osc(double& ph, float f) { ph += double(f) / SR; ph -= std::floor(ph); return std::sin(PI2 * float(ph)); }
} // namespace

int CarSynth::voiceOf(const std::string& car) {
  for (int i = 1; i < N_VOICES; i++) if (car.rfind(VOICES[i].car, 0) == 0) return i;
  if (car.find("taycan") != std::string::npos) return N_VOICES - 1;
  return 0;
}
const char* CarSynth::recordingOf(int v) { return V(v).rec; }
bool CarSynth::electric(int v) { return V(v).electric; }
float CarSynth::redline(int v) { return V(v).red; }

void CarSynth::Filt::lp(float f, float q) {
  const float w = PI2 * std::clamp(f, 10.f, SR * 0.45f) / SR, c = std::cos(w), al = std::sin(w) / (2 * q), k = 1 / (1 + al);
  b0 = b2 = (1 - c) / 2 * k; b1 = (1 - c) * k; a1 = -2 * c * k; a2 = (1 - al) * k;
}
void CarSynth::Filt::hp(float f, float q) {
  const float w = PI2 * std::clamp(f, 10.f, SR * 0.45f) / SR, c = std::cos(w), al = std::sin(w) / (2 * q), k = 1 / (1 + al);
  b0 = b2 = (1 + c) / 2 * k; b1 = -(1 + c) * k; a1 = -2 * c * k; a2 = (1 - al) * k;
}
void CarSynth::Filt::bp(float f, float q) {
  const float w = PI2 * std::clamp(f, 10.f, SR * 0.45f) / SR, c = std::cos(w), al = std::sin(w) / (2 * q), k = 1 / (1 + al);
  b0 = al * k; b1 = 0; b2 = -b0; a1 = -2 * c * k; a2 = (1 - al) * k;
}

CarSynth::CarSynth() {
  // (room for the longest pipes: a change of car never allocates on the audio thread)
  for (std::vector<float>* p : {&head_[0], &head_[1], &tail_}) p->reserve(size_t(SR * 0.02f));
  load(0);
}

void CarSynth::load(int voice) {
  voice_ = voice;
  const Voice& v = V(voice);
  for (int b = 0; b < 2; b++) { head_[b].assign(size_t(std::max(1.f, v.head[b] * SR / 1000)), 0.f); hp_[b] = 0; s1_[b] = s2_[b] = hl_[b] = 0; }
  tail_.assign(size_t(std::max(1.f, v.tail * SR / 1000)), 0.f);
  tp_ = 0; tl_ = 0; cyc_ = 0; next_ = 0; i1_ = i2_ = 0; boost_ = bov_ = pop_ = tick_ = 0; popWait_ = 0;
  rpm_ = v.idle; load_ = 0; wasLoad_ = 0; wasShift_ = false; cut_ = 1;
  for (Filt* f : {&grit_, &dc_, &body_[0], &body_[1], &body_[2], &lp_, &air_, &intake_, &mech_, &turbo_, &bovF_, &cabin_, &boom_, &evLp_}) f->clear();
  dc_.hp(28, 0.7f); grit_.lp(5200, 0.6f); mech_.bp(3400, 0.8f);
  if (!v.electric) for (int k = 0; k < 3; k++) body_[k].bp(v.body[k].f, v.body[k].q);
}

// one sample of the engine (before the cabin)
float CarSynth::combustion() {
  const Voice& v = V(voice_);
  const float x = clamp01(rpm_ / v.red), hunt = 1 + hunt_ * 0.012f * (1 - x);
  // the crank turns; every cylinder it passes fires, at its exact moment between two samples
  const double step = double(rpm_) * hunt / 120.0 / SR;
  cyc_ += step;
  for (int guard = 0; guard < 3; guard++) {
    const double at = v.fire[next_] / 720.0;
    const double past = cyc_ - at;
    if (past < 0) break;
    const float fr = float(std::min(1.0, past / std::max(1e-9, step)));
    const float a = (1 + v.spread * ODD[next_]) * (1 + white() * (0.17f * (1 - load_) * (1 - x) + 0.05f));
    const int b = v.bank[next_];
    s1_[b] += a * std::pow(d1_, fr); s2_[b] += a * std::pow(d2_, fr);
    i1_ += std::pow(d1_, fr); i2_ += std::pow(d2_, fr);
    tick_ = 1;
    if (++next_ >= v.cyl) { next_ = 0; cyc_ -= 1; }
  }
  if (cyc_ < -0.5) cyc_ += 1;
  const float gas = 1.6f * grit_.run(white()) * v.grit * (0.45f + 0.55f * load_);
  // unburnt fuel lighting in the pipe: on the overrun, and as a gear goes in at full throttle
  pop_ *= 0.9965f;
  float sum = 0;
  for (int b = 0; b < 2; b++) {
    float e = (s1_[b] - s2_[b]) * (1 + gas);
    if (b == 0) e += pop_ * white() * 1.4f;
    s1_[b] *= d1_; s2_[b] *= d2_;
    float& back = head_[b][hp_[b]];
    hl_[b] += (back - hl_[b]) * 0.62f;
    const float y = e - v.headFb * hl_[b];
    back = y;
    if (++hp_[b] >= head_[b].size()) hp_[b] = 0;
    sum += y * (b ? 0.9f : 1.f);
  }
  {
    float& back = tail_[tp_];
    tl_ += (back - tl_) * 0.42f;
    sum -= v.tailFb * tl_;
    back = sum;
    if (++tp_ >= tail_.size()) tp_ = 0;
  }
  const float ex = dc_.run(sum) * (0.62f + 0.38f * load_) * cut_;
  float y = ex * 0.55f;
  for (int k = 0; k < 3; k++) y += body_[k].run(ex) * v.body[k].g;
  y = lp_.run(y) + 0.10f * air_.run(y);
  y = std::tanh(y * v.drive) / std::pow(v.drive, 0.6f);
  // the intake breathing between the exhaust strokes
  const float breath = i1_ - i2_;
  i1_ *= d1_; i2_ *= d2_;
  y -= v.intake * load_ * (0.3f + 0.7f * x) * intake_.run(breath) * cut_;
  // valve gear and injectors
  tick_ *= 0.93f;
  y += mech_.run(white() * tick_) * v.mech * 3 * (1 + 1.5f * x);
  if (v.turbo > 0) {
    y += (osc(wh_, 1900 + 6200 * boost_ * (0.45f + 0.55f * x)) * 0.35f + turbo_.run(white()) * 0.65f) * boost_ * boost_ * 0.030f * v.turbo;
    y += bovF_.run(white()) * bov_ * 0.42f * v.bov;
    bov_ *= 0.99985f;
  }
  // (a real engine's idle is some 20 dB under its full throttle: under the wind and the music it was lost)
  return y * v.gain * (1 + 0.95f * (1 - load_) * (1 - 0.5f * x));
}

// an electric car: the reduction gear's teeth, the motor's poles, the inverter; and the drive sound its maker plays
float CarSynth::motor() {
  const Voice& v = V(voice_);
  const float f = rpm_ / 60, x = clamp01(rpm_ / v.red), pull = 0.25f + 0.75f * std::max(load_, brake_ * 0.8f), roll = clamp01(speed_ / 1.5f);
  auto far = [](float hz) { return 1 / (1 + (hz / 3800) * (hz / 3800)); };   // (the high orders die in the body)
  float y = 0;
  if (v.cyl == 0) {   // Model 3: the quiet one, a clean rising whine
    y += osc(ev_[0], f * 9) * 0.10f * far(f * 9) + osc(ev_[1], f * 27) * 0.055f * far(f * 27) + osc(ev_[2], f * 54.02f) * 0.022f * far(f * 54);
    y = y * pull * roll * (0.35f + 0.65f * std::sqrt(x));
  } else {
    const bool taycan = v.cyl == 2;
    y += osc(ev_[0], f * 8) * 0.07f * far(f * 8) + osc(ev_[1], f * (taycan ? 31 : 24)) * 0.05f * far(f * 27);
    y = y * pull * roll * (0.3f + 0.7f * std::sqrt(x));
    // e-tron GT: a deep organ-like chord that swells with the pedal; Taycan: higher, brighter, sweeping up
    const float base = taycan ? 58 + 118 * std::pow(clamp01(speed_ / 60), 0.7f) + 16 * load_ : 41 + 74 * std::pow(clamp01(speed_ / 60), 0.75f) + 9 * load_;
    const float a = osc(ev_[2], base), b = osc(ev_[3], base * (taycan ? 2.005f : 1.502f)), c = osc(ev_[4], base * (taycan ? 3.01f : 2.006f)), d = osc(ev_[5], base * (taycan ? 5.02f : 4.013f));
    const float chord = std::tanh((a * 0.9f + b * 0.5f + c * 0.42f + d * (taycan ? 0.34f : 0.2f)) * (1.1f + 1.2f * load_));
    y += evLp_.run(chord) * (0.10f + 0.26f * load_) * (0.25f + 0.75f * roll);
  }
  return y * v.gain;
}

void CarSynth::render(float* L, float* R, int n, const Params& p, float live) {
  const float on = p.on ? live : 0.f;
  if (on <= 0 && bus_ < 2e-4f) { bus_ = 0; return; }
  // (another car: the old one's voice is let die away first)
  if (p.voice != voice_ && (bus_ < 1e-3f || eng_ < 1e-3f)) load(p.voice);
  const bool mine = p.voice == voice_;
  const Voice& v = V(voice_);

  // once a block: what the lift of a foot or a gear change sets off, and the filters
  if (!v.electric && p.on) {
    const float x = clamp01(rpm_ / v.red);
    const float want = p.load > 0.25f ? clamp01(p.load * (0.25f + 1.1f * x)) : 0.f;
    boost_ += (want - boost_) * (1 - std::exp(-float(n) / SR / (want > boost_ ? 0.42f : 0.10f)));
    if (wasLoad_ > 0.45f && p.load < 0.25f) { bov_ = std::max(bov_, boost_); wasLoad_ = p.load; }
    wasLoad_ = std::max(p.load, wasLoad_ * std::exp(-float(n) / SR / 0.25f));
    if (p.shift && !wasShift_ && v.pops > 0 && x > 0.45f && load_ > 0.5f) pop_ += 0.55f * v.pops * x;
    wasShift_ = p.shift;
    popWait_ -= float(n) / SR;
    if (popWait_ <= 0 && v.pops > 0 && load_ < 0.08f && x > 0.42f && p.firing > 0.9f) { pop_ += v.pops * (0.25f + 0.5f * uni()) * x; popWait_ = 0.03f + 0.30f * uni() * uni() / v.pops; }
    huntT_ -= float(n) / SR;
    if (huntT_ <= 0) { huntT_ = 0.15f + 0.4f * uni(); hunt_ = white(); }
    const float t1 = (0.0011f + 0.0016f * load_) * (1 - 0.45f * x), t2 = 0.00055f - 0.00035f * load_;
    d1_ = std::exp(-1 / (t1 * SR)); d2_ = std::exp(-1 / (t2 * SR));
    const float cut = v.lp0 + v.lpRev * x * (0.35f + 0.65f * load_) + v.lpLoad * load_ * (0.3f + 0.7f * x);
    lp_.lp(cut, 0.75f); air_.lp(cut * 2.4f, 0.6f);
    intake_.bp(v.intakeF * (1 + 0.5f * x), 1.1f);
    turbo_.bp(2600 + 5200 * boost_, 2.2f); bovF_.bp(900 + 2200 * bov_, 0.7f);
  }
  if (v.electric) evLp_.lp(320 + 900 * load_ + speed_ * 14, 0.7f);
  cabin_.lp(1500 * std::pow(6.f, 1 - in_), 0.6f);   // (9 kHz outside, 1.5 kHz behind the glass)
  boom_.bp(62, 1.1f);
  const float sp = speed_;
  rumble_.bp(92 + sp * 1.3f, 0.7f); hiss_.bp(850 + sp * 9, 0.5f); snowLp_.lp(240 + 260 * snow_ + sp * 5, 0.7f); grain_.bp(1350 + sp * 22, 1.1f); scrape_.bp(1500 + sp * 45, 0.8f);
  wind_.bp(330 + sp * 11, 0.45f); outside_.lp(9000 - 6600 * in_, 0.6f);
  hornF_.bp(600, 0.8f);
  const float sqF = 880 + 300 * sq_ + 40 * std::sin(PI2 * float(lfo_));
  sqF_[0].bp(sqF, 14); sqF_[1].bp(sqF * 1.52f, 12);
  lfo_ += double(n) / SR * 3.7; lfo_ -= std::floor(lfo_);

  auto k = [](float ms) { return 1 - std::exp(-1000 / (ms * SR)); };
  static const float K6 = k(6), K12 = k(12), K25 = k(25), K60 = k(60);
  const float engT = mine ? std::max(p.firing, p.crank * 0.12f) : 0.f, cutT = p.shift && !v.electric ? 0.35f : 1.f;
  const float tone = p.on ? p.rpm : rpm_;
  for (int i = 0; i < n; i++) {
    bus_ += (on * p.level - bus_) * K25;
    rpm_ += (tone - rpm_) * K12; load_ += (p.load - load_) * K25; speed_ += (p.speed - speed_) * K60; brake_ += (p.brake - brake_) * K60;
    eng_ += (engT - eng_) * K25; cut_ += (cutT - cut_) * K6; in_ += ((p.inside ? 1.f : 0.f) - in_) * K60;
    slip_ += (p.slip - slip_) * K25; sq_ += (p.squeal - sq_) * K25; tar_ += (p.tar - tar_) * K60; snow_ += (p.snow - snow_) * K60; deep_ += (p.deep - deep_) * K60;
    horn_ += ((p.horn ? 1.f : 0.f) - horn_) * K6;

    float e = 0;
    if (eng_ > 1e-4f) e = (v.electric ? motor() : combustion()) * eng_;
    if (horn_ > 1e-4f) {
      const float a = osc(h1_, 420), b = osc(h2_, 504);
      e += hornF_.run(std::tanh(a * 3) + std::tanh(b * 3)) * horn_ * 0.28f;
    }
    // (the cabin: the top taken off, the low end rung by the shell)
    e = cabin_.run(e) + boom_.run(e) * 0.5f * in_;

    // the tyres: tarmac roars and hisses, packed snow crunches, loose snow is ploughed with a deep rush
    const float va = speed_ / 35, vv = va * va, lev = va * (0.35f + 0.65f * std::min(1.4f, va));
    if (uni() < (0.0006f + speed_ * 0.00042f) * snow_) grainE_ += 0.5f + 0.9f * uni() * uni();
    grainE_ *= 0.982f;
    const float wet = grainE_ * white();
    const float crunch = grain_.run(wet) * snow_ * (1 - 0.5f * deep_) * std::min(1.f, speed_ / 4) * (0.8f + 0.8f * std::min(1.f, va));
    float side[2];
    for (int c = 0; c < 2; c++) {
      const float w = white();
      float t = (rumble_.run(w, c) * 3.2f + hiss_.run(w, c) * 0.36f) * tar_ * lev;
      t += snowLp_.run(w, c) * lev * (1.0f * snow_ + 2.4f * deep_);
      t += scrape_.run(w, c) * slip_ * std::max(snow_, 1 - tar_) * std::min(1.f, speed_ / 5 + 0.25f) * 0.55f;
      t += wind_.run(w, c) * vv * 0.5f;
      side[c] = t + crunch;
    }
    if (sq_ > 1e-3f) {
      const float w = white();
      const float s = (sqF_[0].run(w * 2.2f + osc(sq1_, sqF) * 0.12f) + sqF_[1].run(w * 1.5f + osc(sq2_, sqF * 1.52f) * 0.05f) * 0.6f) * sq_ * std::min(1.f, speed_ / 3 + 0.2f) * 1.3f;
      side[0] += s; side[1] += s;
    }
    const float quiet = 1 - 0.35f * in_;
    L[i] += (e + outside_.run(side[0], 0) * quiet) * bus_;
    R[i] += (e + outside_.run(side[1], 1) * quiet) * bus_;
  }
}

} // namespace sl::audio_detail
