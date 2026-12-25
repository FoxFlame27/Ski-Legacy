// The sound of the car you drive, made sample by sample on the audio thread: every cylinder fires at its own crank angle
// into its own bank's pipe (the even beat of a four, the off-beat burble of a cross-plane V8, the uneven howl of a
// 90-degree V10, a triple's throb), through manifold, exhaust and silencer, with the intake, the valve gear, the turbo
// and its valve, the pops on the overrun; an electric car's gears and motor and the sound its maker gives it; and what
// every car has: the tyres on tarmac, packed or deep snow and ice, their squeal or scrape, the wind.
// Everything that changes is eased per sample: no clicks, whatever the game thread sends and however rarely.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace sl::audio_detail {

class CarSynth {
public:
  struct Params {
    bool on = false, shift = false, inside = false, horn = false;
    int voice = 0;             // voiceOf(car name)
    float rpm = 800, load = 0, brake = 0, speed = 0;      // m/s
    float firing = 1, crank = 0;                          // 0..1: the engine turning by itself / on the starter
    float slip = 0, squeal = 0, tar = 1, snow = 0, deep = 0;   // the tyres and what they roll on
    float level = 0.22f;
  };
  /// the voice of a car by its model name (0: a plain four)
  static int voiceOf(const std::string& car);
  /// the recording that lends the voice its fine mechanical grain ("" none)
  static const char* recordingOf(int voice);
  static bool electric(int voice);
  static float redline(int voice);

  CarSynth();
  /// adds n samples (stereo); cheap silence once it has faded out
  void render(float* L, float* R, int n, const Params& p, float live);

private:
  struct Filt {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[2] = {0, 0}, z2[2] = {0, 0};
    void lp(float f, float q); void hp(float f, float q); void bp(float f, float q);
    float run(float x, int c = 0) { const float y = b0 * x + z1[c]; z1[c] = b1 * x - a1 * y + z2[c]; z2[c] = b2 * x - a2 * y; return y; }
    void clear() { z1[0] = z1[1] = z2[0] = z2[1] = 0; }
  };
  void load(int voice);
  float combustion();
  float motor();
  float white() { nz_ ^= nz_ << 13; nz_ ^= nz_ >> 17; nz_ ^= nz_ << 5; return float(int32_t(nz_)) * (1.f / 2147483648.f); }
  float uni() { return 0.5f + 0.5f * white(); }

  int voice_ = -1;
  uint32_t nz_ = 0x7f4a7c15u;
  // eased parameters
  float rpm_ = 800, load_ = 0, speed_ = 0, eng_ = 0, bus_ = 0, in_ = 0, slip_ = 0, sq_ = 0, tar_ = 1, snow_ = 0, deep_ = 0, cut_ = 1, horn_ = 0, crank_ = 0, brake_ = 0;
  // the engine
  double cyc_ = 0;              // 0..1 over two turns of the crank
  int next_ = 0;                // the cylinder that fires next
  float s1_[2] = {0, 0}, s2_[2] = {0, 0}, d1_ = 0.98f, d2_ = 0.9f, i1_ = 0, i2_ = 0;
  std::vector<float> head_[2], tail_;
  size_t hp_[2] = {0, 0}, tp_ = 0;
  float hl_[2] = {0, 0}, tl_ = 0, tick_ = 0, hunt_ = 0, huntT_ = 0, pop_ = 0, popWait_ = 0;
  float boost_ = 0, bov_ = 0, wasLoad_ = 0;
  bool wasShift_ = false;
  double wh_ = 0, ev_[6] = {0, 0, 0, 0, 0, 0}, sq1_ = 0, sq2_ = 0, h1_ = 0, h2_ = 0, st_ = 0, lfo_ = 0;
  Filt grit_, dc_, body_[3], lp_, air_, intake_, mech_, turbo_, bovF_, cabin_, boom_, evLp_;
  // the tyres and the air
  Filt rumble_, hiss_, snowLp_, grain_, scrape_, sqF_[2], wind_, outside_, hornF_;
  float grainE_ = 0;
};

} // namespace sl::audio_detail
