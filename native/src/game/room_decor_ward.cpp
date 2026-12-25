// The medical centre inside, whole (game/room_decor): the ward with its four beds behind the wide opening, the lobby
// with reception and waiting corner in front of it, where src/game/hospitalroom.js puts them (the walker's obstacles,
// the chairs, the mattress tops, the windows and doors are its own).
#include "game/room_art.h"
#include "game/room_decor.h"
#include "game/room_things.h"
#include "engine/canvas2d.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
using K = RoomKit;
namespace T = room_things;
constexpr float PIf = 3.14159265f, X1 = 7.3f, Z0 = -5.8f, Z1 = 5.8f, H = 3.1f, PA = 1.72f, PB = 1.88f, WT = 0.24f, GLASS = -0.14f;
mat4 at(float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0) { return K::at(x, y, z, yaw, pitch, roll); }

struct Colours {
  vec3 wall = hexColor("#f1ece1"), sage = hexColor("#b7c3b2"), trim = hexColor("#8d9a8c"), white = hexColor("#eceae4"), frame = hexColor("#dfe2e1"), slate = hexColor("#6f7d84"), iron{0.035f, 0.036f, 0.038f},
      chrome{0.80f, 0.81f, 0.82f}, oak{1.0f, 0.97f, 0.93f}, sheet = hexColor("#eff0ed"), quilt = hexColor("#86a5ac"), teal = hexColor("#3f7d80"), ochre = hexColor("#c08a3e"), curtain = hexColor("#d9d3c2"), screen = hexColor("#a9c3c0");
};

// a made bed's quilt: over the mattress's edges, hanging down its sides, tucked in at the foot, soft hollows on top
Geo quilt(float z0, float z1, float lift, float drop, float seed, bool tuck) {
  Geo g;
  const int nx = 56, nz = std::max(10, int((z1 - z0) / 0.03f));
  const float W = 0.452f, R = 0.032f;
  for (int j = 0; j <= nz; j++) for (int i = 0; i <= nx; i++) {
    const float v = float(j) / float(nz), z = z0 + (z1 - z0) * v, a = (float(i) / float(nx) * 2 - 1) * (W + drop), s = a < 0 ? -1.f : 1.f, over = std::max(0.f, std::fabs(a) - W);
    const float e0 = v * (z1 - z0), e1 = (1 - v) * (z1 - z0);
    float thick = lift * std::sqrt(std::clamp(e0 / 0.022f, 0.f, 1.f)) * (tuck ? 1.f : std::sqrt(std::clamp(e1 / 0.022f, 0.f, 1.f)));
    thick *= 1 + 0.20f * std::sin(z * 9.1f + seed) * std::sin(a * 7.3f + seed * 1.7f) + 0.12f * std::sin(z * 23 + a * 15 + seed);
    float x = s * std::min(std::fabs(a), W), y = thick;
    if (over > 0) {
      const float bow = R * PIf / 2, t = std::max(0.f, over - bow), an = std::min(1.f, over / bow) * PIf / 2;
      x = s * (W + (R + thick * 0.55f) * std::sin(an) + t * (0.05f + 0.10f * std::sin(z * 13 + s * 2 + seed) + 0.05f * std::sin(z * 31 + seed)));
      y = thick * std::cos(an) - R * (1 - std::cos(an)) - t;
    }
    if (tuck && e1 < 0.05f) { const float u = 1 - e1 / 0.05f; y -= 0.09f * u * u; }
    g.pos.push_back(vec3(x, y, z)); g.uv.push_back(vec2(a, z));
  }
  for (int j = 0; j < nz; j++) for (int i = 0; i < nx; i++) { const uint32_t a = uint32_t(j * (nx + 1) + i), b = a + uint32_t(nx + 1); g.idx.insert(g.idx.end(), {a, b, a + 1, a + 1, b, b + 1}); }
  g.smoothNormals();
  return g;
}

void bed(K& k, const Colours& C, float bx, float top, float railSide) {
  const mat4 B = at(bx, 0, Z0);
  k.put(Surf::Cloth, K::block(vec3(0.90f, 0.135f, 2.05f), 0.034f, 5), C.sheet, B * at(0, top - 0.0675f, 1.215f));
  k.put(Surf::Cloth, K::cushion(0.62f, 0.135f, 0.40f, bx), C.sheet, B * at(0, top + 0.045f, 0.43f, 0.03f * std::sin(bx * 3), -0.05f));
  // the lying surface, its frame, the two lifting columns, the chassis on its castors
  k.put(Surf::Satin, K::block(vec3(0.92f, 0.030f, 2.08f), 0.010f, 2), C.frame, B * at(0, top - 0.152f, 1.215f));
  for (float s : {-1.f, 1.f}) k.put(Surf::Satin, K::block(vec3(0.036f, 0.070f, 1.96f), 0.012f, 3), C.frame, B * at(s * 0.455f, top - 0.185f, 1.215f));
  for (float z : {0.68f, 1.76f}) {
    k.put(Surf::Plastic, K::block(vec3(0.27f, 0.16f, 0.24f), 0.030f, 4), C.slate, B * at(0, 0.265f, z));
    k.put(Surf::Steel, K::block(vec3(0.20f, 0.13f, 0.17f), 0.012f, 2), C.chrome, B * at(0, 0.37f, z));
    k.put(Surf::Satin, K::block(vec3(0.62f, 0.040f, 0.10f), 0.012f, 2), C.frame, B * at(0, top - 0.19f, z));
  }
  k.put(Surf::Plastic, K::block(vec3(0.46f, 0.085f, 1.70f), 0.034f, 4), C.slate, B * at(0, 0.165f, 1.22f));
  for (float z : {0.40f, 2.02f}) {
    k.put(Surf::Satin, K::block(vec3(0.86f, 0.050f, 0.085f), 0.018f, 3), C.frame, B * at(0, 0.168f, z));
    for (float s : {-1.f, 1.f}) k.castor(B * at(s * 0.385f, 0, z, s * 0.5f + z), 0.060f);
  }
  k.put(Surf::Steel, K::tube(K::bend({{-0.36f, 0.16f, 2.07f}, {-0.36f, 0.10f, 2.13f}, {0.36f, 0.10f, 2.13f}, {0.36f, 0.16f, 2.07f}}, 0.04f), 0.009f, 10), C.chrome, B);   // (the brake bar)
  // the head and foot boards: moulded, an oak panel let in on both faces, a grip over the foot board
  for (int e = 0; e < 2; e++) {
    const float z = e ? 2.31f : 0.115f, y = e ? 0.70f : 0.80f, h = e ? 0.42f : 0.52f;
    k.put(Surf::Plastic, K::plate(K::roundRect(0.97f, h, 0.11f, 10), 0.036f, 0.012f), C.white, B * at(0, y, z));
    k.put(Surf::Oak, K::plate(K::roundRect(0.75f, h - 0.19f, 0.050f, 8), 0.041f, 0.003f), C.oak, B * at(0, y - 0.005f, z));
    for (float s : {-1.f, 1.f}) k.put(Surf::Steel, K::tube({{s * 0.33f, top - 0.21f, z}, {s * 0.33f, y - h * 0.4f, z}}, 0.013f, 12), C.chrome, B);
  }
  k.put(Surf::Steel, K::tube(K::bend({{-0.24f, 0.89f, 2.31f}, {-0.24f, 0.955f, 2.31f}, {0.24f, 0.955f, 2.31f}, {0.24f, 0.89f, 2.31f}}, 0.035f), 0.0115f, 12), C.chrome, B);
  // the side rails, folded down
  for (float s : {-1.f, 1.f}) {
    const float x = s * 0.536f;
    k.put(Surf::Satin, K::tube(K::bend({{x, 0.315f, 1.10f}, {x, 0.315f, 0.56f}, {x, top - 0.085f, 0.56f}, {x, top - 0.085f, 1.64f}, {x, 0.315f, 1.64f}, {x, 0.315f, 1.10f}}, 0.07f), 0.0125f, 12), C.frame, B);
    for (float z : {0.80f, 1.10f, 1.40f}) k.put(Surf::Satin, K::tube({{x, 0.315f, z}, {x, top - 0.085f, z}}, 0.0075f, 10), C.frame, B);
    for (float z : {0.74f, 1.46f}) k.put(Surf::Plastic, K::block(vec3(0.075f, 0.050f, 0.060f), 0.012f, 2), C.slate, B * at(s * 0.500f, 0.385f, z));
  }
  // the hand set on its curly lead, the chart at the foot
  k.put(Surf::Plastic, K::block(vec3(0.024f, 0.155f, 0.056f), 0.011f, 4), C.white, B * at(railSide * 0.562f, 0.49f, 0.84f, 0, 0.05f));
  for (int i = 0; i < 6; i++) k.put(Surf::Plastic, K::block(vec3(0.004f, 0.011f, 0.017f), 0.0018f), i == 5 ? vec3(0.55f, 0.10f, 0.08f) : vec3(0.10f, 0.22f, 0.30f), B * at(railSide * 0.5745f, 0.535f - 0.021f * float(i / 2), 0.828f + 0.024f * float(i % 2), 0, 0.05f));
  k.put(Surf::Plastic, K::tube(K::sag(vec3(railSide * 0.562f, 0.415f, 0.84f), vec3(railSide * 0.47f, 0.40f, 0.62f), 0.10f), 0.0042f, 8), C.iron, B);
  k.put(Surf::Plastic, K::block(vec3(0.235f, 0.320f, 0.007f), 0.003f, 2), C.slate, B * at(0.0f, 0.665f, 2.345f, 0, -0.06f));
  k.put(Surf::Steel, K::block(vec3(0.085f, 0.026f, 0.012f), 0.004f, 2), C.chrome, B * at(0, 0.812f, 2.343f, 0, -0.06f));
}

// the wall behind a bed: oak boards, the supply rail with its reading light, sockets, gas outlets, the call set
void bedHead(K& k, const Colours& C, float bx, int n) {
  const mat4 B = at(bx, 0, Z0);
  for (int i = 0; i < 3; i++) k.put(Surf::Oak, K::block(vec3(1.46f, 0.330f, 0.026f), 0.004f, 2), C.oak * (0.96f + 0.03f * float(i)), B * at(0, 0.50f + 0.336f * float(i), 0.013f));
  k.put(Surf::Satin, K::block(vec3(1.54f, 0.150f, 0.085f), 0.022f, 4), C.white, B * at(0, 1.47f, 0.0425f));
  k.put(Surf::Steel, K::block(vec3(1.50f, 0.010f, 0.004f), 0.001f), C.chrome, B * at(0, 1.425f, 0.0855f));
  k.put(Surf::Lamp, K::block(vec3(1.36f, 0.008f, 0.040f), 0.003f), vec3(0.85f), B * at(0, 1.393f, 0.045f));
  k.put(Surf::Lamp, K::block(vec3(1.50f, 0.008f, 0.030f), 0.003f), vec3(0.75f), B * at(0, 1.547f, 0.035f));
  for (int i = 0; i < 3; i++) k.socket(B * at(-0.60f + 0.095f * float(i), 1.482f, 0.0835f));
  static const vec3 GAS[3] = {{0.78f, 0.78f, 0.76f}, {0.72f, 0.56f, 0.08f}, {0.05f, 0.16f, 0.50f}};
  for (int i = 0; i < 3; i++) {
    const mat4 G = B * at(0.30f + 0.115f * float(i), 1.48f, 0.084f, 0, PIf / 2);
    k.put(Surf::Satin, K::lathe({{0.040f, 0}, {0.040f, 0.006f}, {0.034f, 0.010f}, {0.026f, 0.010f}}, 28), GAS[i], G);
    k.put(Surf::Steel, K::lathe({{0.027f, 0.004f}, {0.024f, 0.022f}, {0.016f, 0.024f}, {0.009f, 0.018f}, {0, 0.018f}}, 24), C.chrome, G);
  }
  // the call button on its cord, hung over the rail
  k.put(Surf::Plastic, K::lathe({{0, -0.045f}, {0.014f, -0.040f}, {0.018f, -0.01f}, {0.016f, 0.028f}, {0.006f, 0.040f}, {0, 0.040f}}, 18), C.white, B * at(0.05f, 1.02f, 0.045f));
  k.put(Surf::Plastic, K::lathe({{0.0095f, 0}, {0.009f, 0.004f}, {0, 0.005f}}, 16), vec3(0.62f, 0.03f, 0.03f), B * at(0.05f, 1.015f, 0.0625f, 0, PIf / 2));
  k.put(Surf::Plastic, K::tube({{0.05f, 1.06f, 0.045f}, {0.052f, 1.20f, 0.060f}, {0.047f, 1.33f, 0.088f}, {0.05f, 1.44f, 0.088f}}, 0.0035f, 8), C.white, B);
  k.picture(Surf::Print, room_art::label(k, 72, 72, "#1f5f7c", "#ffffff", std::to_string(n)), 0.13f, 0.13f, B * at(0, 1.79f, 0.0135f));
  k.put(Surf::Satin, K::block(vec3(0.150f, 0.150f, 0.012f), 0.005f, 2), C.white, B * at(0, 1.79f, 0.006f));
}

void cabinet(K& k, const Colours& C, float x, int n) {
  const mat4 M = at(x, 0, Z0 + 0.32f);
  k.put(Surf::Satin, K::block(vec3(0.44f, 0.665f, 0.42f), 0.012f, 3), C.white, M * at(0, 0.445f, 0));
  k.put(Surf::Oak, K::block(vec3(0.475f, 0.028f, 0.455f), 0.012f, 3), C.oak, M * at(0, 0.792f, 0));
  k.put(Surf::Oak, K::block(vec3(0.405f, 0.150f, 0.018f), 0.005f, 2), C.oak, M * at(0, 0.690f, 0.213f));
  k.put(Surf::Satin, K::block(vec3(0.405f, 0.130f, 0.006f), 0.002f), C.slate, M * at(0, 0.540f, 0.2085f));   // (the open shelf)
  k.put(Surf::Oak, K::block(vec3(0.405f, 0.335f, 0.018f), 0.005f, 2), C.oak, M * at(0, 0.295f, 0.213f));
  for (float y : {0.690f, 0.425f}) k.put(Surf::Steel, K::tube(K::bend({{-0.06f, y, 0.218f}, {-0.06f, y, 0.247f}, {0.06f, y, 0.247f}, {0.06f, y, 0.218f}}, 0.015f), 0.0055f, 8), C.chrome, M);
  for (float a : {-1.f, 1.f}) for (float b : {-1.f, 1.f}) k.castor(M * at(a * 0.18f, 0, b * 0.17f, a + b * 0.4f), 0.043f);
  const mat4 S = M * at(0, 0.806f, 0);
  // what lies on it: a carafe and a glass, then something of the patient's own
  k.put(Surf::Glass, K::lathe({{0, 0.002f}, {0.040f, 0.002f}, {0.046f, 0.010f}, {0.046f, 0.12f}, {0.030f, 0.165f}, {0.026f, 0.185f}, {0.030f, 0.205f}, {0.028f, 0.205f}, {0.023f, 0.185f}, {0.027f, 0.165f}, {0.043f, 0.12f}, {0.043f, 0.012f}, {0, 0.010f}}, 28), vec3(0.95f, 1, 1), S * at(-0.13f, 0, -0.10f));
  k.put(Surf::Glass, K::lathe({{0, 0.002f}, {0.026f, 0.002f}, {0.032f, 0.095f}, {0.030f, 0.095f}, {0.025f, 0.008f}, {0, 0.008f}}, 24), vec3(1), S * at(-0.05f, 0, -0.02f));
  if (n % 2 == 0) T::flowers(k, S * at(0.13f, 0, -0.09f), n ? hexColor("#e0a32e") : hexColor("#c4473f"), unsigned(n + 2));
  else {
    k.put(Surf::Cloth, K::block(vec3(0.125f, 0.028f, 0.19f), 0.006f, 2), hexColor("#7a2f2a"), S * at(0.12f, 0.016f, -0.05f, 0.3f));
    k.put(Surf::Cloth, K::block(vec3(0.115f, 0.020f, 0.18f), 0.005f, 2), hexColor("#2e5570"), S * at(0.115f, 0.041f, -0.055f, 0.12f));
  }
  if (n % 3 == 0) {   // (a box of tissues, one pulled up)
    k.put(Surf::Satin, K::block(vec3(0.115f, 0.075f, 0.115f), 0.006f, 2), hexColor("#9dbcc4"), S * at(0.10f, 0.039f, 0.11f, 0.2f));
    k.put(Surf::Cloth, K::drape(0.07f, 0.06f, 0.012f, 2, 1.7f), C.sheet, S * at(0.10f, 0.074f, 0.11f, 0.5f));
  }
}

void monitorStand(K& k, const Colours& C, float x, float bx, int n) {
  const float s = bx > x ? 1.f : -1.f;
  const mat4 M = at(x, 0, -5.42f, s * 0.18f);
  for (int i = 0; i < 2; i++) k.put(Surf::Satin, K::block(vec3(0.46f, 0.028f, 0.046f), 0.012f, 3), C.frame, M * at(0, 0.095f, 0, PIf / 4 + PIf / 2 * float(i)));
  for (int i = 0; i < 4; i++) { const float a = PIf / 4 + PIf / 2 * float(i); k.castor(M * at(std::sin(a) * 0.205f, 0, std::cos(a) * 0.205f, a * 1.7f), 0.034f); }
  k.put(Surf::Steel, K::tube({{0, 0.09f, 0}, {0, 1.28f, 0}}, 0.0165f, 16), C.chrome, M);
  // the wire basket with the cuff and leads
  for (float y : {0.80f, 0.92f}) { std::vector<vec3> p; for (const vec2& q : K::roundRect(0.28f, 0.17f, 0.03f, 4)) p.push_back(vec3(q.x, y, q.y + 0.10f)); k.put(Surf::Steel, K::tube(p, 0.0042f, 8, true), C.chrome, M); }
  for (int i = 0; i < 9; i++) k.put(Surf::Steel, K::tube(K::bend({{-0.128f + 0.032f * float(i), 0.92f, 0.185f}, {-0.128f + 0.032f * float(i), 0.80f, 0.185f}, {-0.128f + 0.032f * float(i), 0.80f, 0.015f}}, 0.01f, 2), 0.0021f, 6), C.chrome, M);
  k.put(Surf::Cloth, K::block(vec3(0.20f, 0.070f, 0.11f), 0.030f, 4), hexColor("#31507a"), M * at(0.01f, 0.842f, 0.10f, 0.2f));
  const mat4 S = M * at(0, 1.40f, 0.03f, 0, -0.14f);
  k.put(Surf::Plastic, K::block(vec3(0.385f, 0.300f, 0.100f), 0.026f, 5), C.white, S);
  k.put(Surf::Plastic, K::plate(K::roundRect(0.345f, 0.252f, 0.012f), 0.008f, 0.003f), C.iron, S * at(0, 0.008f, 0.0495f));
  k.picture(Surf::Screen, room_art::monitor(k, 230, 164, unsigned(n)), 0.322f, 0.230f, S * at(0, 0.009f, 0.0545f));
  k.put(Surf::Plastic, K::tube(K::bend({{-0.10f, 0.145f, -0.01f}, {-0.10f, 0.190f, -0.01f}, {0.10f, 0.190f, -0.01f}, {0.10f, 0.145f, -0.01f}}, 0.025f), 0.011f, 10), C.slate, S);
  for (int i = 0; i < 4; i++) k.put(Surf::Plastic, K::lathe({{0, 0.004f}, {0.006f, 0.003f}, {0.007f, 0}}, 12), i ? vec3(0.30f) : vec3(0.05f, 0.5f, 0.12f), S * at(-0.12f + 0.028f * float(i), -0.134f, 0.050f, 0, PIf / 2));
  // the leads to the bed, the mains cable to the rail
  static const vec3 LEAD[3] = {{0.10f, 0.35f, 0.14f}, {0.05f, 0.05f, 0.055f}, {0.45f, 0.45f, 0.45f}};
  for (int i = 0; i < 3; i++) {
    std::vector<vec3> p = K::sag(vec3(x + s * 0.17f, 1.33f - 0.03f * float(i), -5.37f), vec3(bx - s * 0.40f, 0.645f, -5.02f + 0.10f * float(i)), 0.16f + 0.05f * float(i), 18);
    k.put(Surf::Plastic, K::tube(p, 0.0030f, 7), LEAD[i]);
  }
  k.put(Surf::Plastic, K::tube(K::sag(vec3(x + s * 0.02f, 1.30f, -5.46f), vec3(bx - s * 0.62f, 1.47f, -5.715f), 0.28f, 16), 0.0042f, 8), C.iron);
}

void drip(K& k, const Colours& C, float x, float bx, int n) {
  const float s = bx > x ? 1.f : -1.f;
  const mat4 M = at(x, 0, -4.75f, 0.35f * float(n));
  for (int i = 0; i < 5; i++) {
    const float a = 2 * PIf * float(i) / 5;
    k.put(Surf::Steel, K::tube(K::bend({{0, 0.13f, 0}, {std::sin(a) * 0.09f, 0.12f, std::cos(a) * 0.09f}, {std::sin(a) * 0.25f, 0.078f, std::cos(a) * 0.25f}}, 0.05f), 0.0105f, 10), C.chrome, M);
    k.castor(M * at(std::sin(a) * 0.245f, 0, std::cos(a) * 0.245f, a + 0.8f), 0.029f);
  }
  k.put(Surf::Plastic, K::lathe({{0, 0.10f}, {0.032f, 0.105f}, {0.035f, 0.125f}, {0.026f, 0.155f}, {0.015f, 0.165f}}, 20), C.slate, M);
  k.put(Surf::Steel, K::tube({{0, 0.12f, 0}, {0, 1.32f, 0}}, 0.0125f, 14), C.chrome, M);
  k.put(Surf::Steel, K::tube({{0, 1.28f, 0}, {0, 1.985f, 0}}, 0.0080f, 12), C.chrome, M);
  k.put(Surf::Plastic, K::lathe({{0.013f, 1.27f}, {0.022f, 1.28f}, {0.022f, 1.33f}, {0.010f, 1.345f}}, 18), C.slate, M);
  for (int i = 0; i < 2; i++) k.put(Surf::Steel, K::tube(K::bend({{-0.105f, 2.03f, 0}, {-0.105f, 1.985f, 0}, {0.105f, 1.985f, 0}, {0.105f, 2.03f, 0}}, 0.018f), 0.0042f, 8), C.chrome, M * at(0, 0, 0, PIf / 2 * float(i)));
  // the bag, its label, the chamber, the pump on the pole, the line down to the bed
  k.put(Surf::Glass, K::plate(K::roundRect(0.115f, 0.205f, 0.024f, 6), 0.036f, 0.016f), vec3(0.90f, 0.97f, 1.0f), M * at(0.105f, 1.865f, 0));
  k.put(Surf::Glass, K::plate(K::roundRect(0.100f, 0.140f, 0.020f, 6), 0.028f, 0.012f), vec3(0.80f, 0.92f, 1.0f), M * at(0.105f, 1.838f, 0));
  k.picture(Surf::Print, room_art::label(k, 96, 56, "#f7f9fa", "#1f4f8a", "NaCl 0.9%"), 0.080f, 0.047f, M * at(0.105f, 1.885f, 0.0195f));
  k.put(Surf::Glass, K::lathe({{0.004f, 1.655f}, {0.011f, 1.665f}, {0.011f, 1.720f}, {0.005f, 1.735f}}, 14), vec3(1), M * at(0.105f, 0, 0));
  k.put(Surf::Plastic, K::tube({{0.105f, 1.765f, 0}, {0.105f, 1.735f, 0}}, 0.0035f, 8), C.white, M);
  k.put(Surf::Plastic, K::tube({{0.105f, 1.66f, 0}, {0.106f, 1.52f, 0.02f}, {0.085f, 1.38f, 0.075f}, {0.060f, 1.315f, 0.078f}}, 0.0022f, 7), vec3(0.72f, 0.76f, 0.78f), M);
  k.put(Surf::Plastic, K::block(vec3(0.150f, 0.200f, 0.115f), 0.022f, 4), C.white, M * at(0.03f, 1.205f, 0.055f));
  k.put(Surf::Plastic, K::plate(K::roundRect(0.120f, 0.075f, 0.006f), 0.004f, 0.0015f), C.iron, M * at(0.03f, 1.245f, 0.1135f));
  k.picture(Surf::Screen, room_art::label(k, 96, 52, "#0b2a1c", "#7fe3a2", "125 ml/h"), 0.106f, 0.058f, M * at(0.03f, 1.245f, 0.1160f));
  for (int i = 0; i < 6; i++) k.put(Surf::Plastic, K::block(vec3(0.026f, 0.016f, 0.005f), 0.002f), i == 5 ? vec3(0.10f, 0.45f, 0.16f) : vec3(0.36f, 0.42f, 0.46f), M * at(-0.007f + 0.037f * float(i % 3), 1.176f - 0.027f * float(i / 3), 0.1135f));
  const vec3 from = vec3(M * vec4(0.03f, 1.11f, 0.09f, 1));
  k.put(Surf::Plastic, K::tube(K::sag(from, vec3(bx - s * 0.36f, 0.640f, -4.62f), 0.22f, 20), 0.0022f, 7), vec3(0.72f, 0.76f, 0.78f));
}

void reception(K& k, const Colours& C, RoomDecor& D) {
  // the counter's front: ribbed oak round both corners between a dark plinth and the slab on top
  const std::vector<vec3> P = K::bend({{-5.75f, 0, 2.80f}, {-4.18f, 0, 2.80f}, {-4.18f, 0, 4.74f}, {-5.75f, 0, 4.74f}}, 0.36f, 12);
  const vec3 out(-4.9f, 0, 0), up(0, 1, 0);
  k.put(Surf::Satin, K::moulding({{-0.045f, 0}, {-0.045f, 0.095f}}, P, up, out), C.iron);
  k.put(Surf::Oak, K::moulding({{-0.045f, 0.095f}, {0.0f, 0.095f}, {0.0f, 1.055f}}, P, up, out), C.oak * 0.62f);
  k.put(Surf::Satin, K::moulding({{0.052f, 1.062f}, {0.058f, 1.068f}, {0.058f, 1.092f}, {0.050f, 1.100f}, {-0.270f, 1.100f}, {-0.278f, 1.092f}, {-0.278f, 1.062f}, {0.052f, 1.062f}}, P, up, out), hexColor("#dcdad2"));
  k.put(Surf::Shade, K::moulding({{0.012f, 1.0605f}, {0.036f, 1.0605f}}, P, up, out), vec3(0.9f));   // (the light under the slab's edge, down the ribs)
  k.put(Surf::Plaster, K::moulding({{-0.028f, 0}, {-0.028f, 1.06f}}, P, up, out), C.wall * 0.8f);
  float total = 0;
  for (size_t i = 0; i + 1 < P.size(); i++) total += glm::length(P[i + 1] - P[i]);
  const int ribs = int(total / 0.050f);
  size_t seg = 0; float past = 0;
  for (int i = 0; i < ribs; i++) {
    const float want = (float(i) + 0.5f) * total / float(ribs);
    while (seg + 2 < P.size() && past + glm::length(P[seg + 1] - P[seg]) < want) { past += glm::length(P[seg + 1] - P[seg]); seg++; }
    const vec3 d = glm::normalize(P[seg + 1] - P[seg]), q = P[seg] + d * (want - past);
    vec3 n(d.z, 0, -d.x);
    k.put(Surf::Oak, K::block(vec3(0.032f, 0.935f, 0.022f), 0.007f, 2), C.oak * (0.93f + 0.07f * std::sin(float(i) * 2.4f)), glm::translate(mat4(1), q + n * 0.009f + vec3(0, 0.575f, 0)) * glm::rotate(mat4(1), std::atan2(n.x, n.z), up));
  }
  // the desk behind it
  k.put(Surf::Oak, K::block(vec3(0.72f, 0.030f, 1.76f), 0.008f, 2), C.oak, at(-4.72f, 0.735f, 3.77f));
  for (float z : {3.02f, 4.52f}) {
    k.put(Surf::Satin, K::block(vec3(0.58f, 0.70f, 0.40f), 0.008f, 2), C.white, at(-4.74f, 0.37f, z));
    for (int i = 0; i < 3; i++) { k.put(Surf::Satin, K::block(vec3(0.014f, 0.21f, 0.37f), 0.004f, 2), C.white, at(-5.036f, 0.61f - 0.225f * float(i), z)); k.put(Surf::Steel, K::block(vec3(0.012f, 0.010f, 0.14f), 0.004f, 2), C.chrome, at(-5.049f, 0.685f - 0.225f * float(i), z)); }
  }
  const mat4 Q = at(-4.70f, 0.750f, 3.62f, -PIf / 2);
  T::computer(k, Q, room_art::desktop(k, 256, 146, "ARZT \xC2\xB7 Medical Centre"));
  T::telephone(k, at(-4.72f, 0.750f, 4.12f, -PIf / 2 + 0.2f));
  T::swivelChair(k, at(-5.55f, 0, 3.72f, PIf / 2 - 0.35f), hexColor("#3d5a66"));
  k.put(Surf::Satin, K::block(vec3(0.21f, 0.012f, 0.297f), 0.002f), hexColor("#f4f2ea"), at(-4.86f, 0.757f, 3.05f, 0.15f));
  k.put(Surf::Plastic, K::lathe({{0, 0.0f}, {0.036f, 0}, {0.038f, 0.10f}, {0.035f, 0.10f}, {0.033f, 0.006f}, {0, 0.006f}}, 20), C.iron, at(-4.62f, 0.75f, 4.42f));
  static const vec3 PEN[4] = {{0.05f, 0.12f, 0.45f}, {0.5f, 0.05f, 0.04f}, {0.03f, 0.03f, 0.03f}, {0.60f, 0.42f, 0.08f}};
  for (int i = 0; i < 4; i++) k.put(Surf::Plastic, K::tube({{0, 0.01f, 0}, {0.022f * std::sin(float(i) * 1.9f), 0.155f, 0.022f * std::cos(float(i) * 1.9f)}}, 0.0036f, 8), PEN[i], at(-4.62f, 0.75f, 4.42f));
  // on the slab: the bell, flowers, leaflets, the disinfectant
  k.put(Surf::Steel, K::lathe({{0.040f, 0}, {0.041f, 0.008f}, {0.035f, 0.012f}, {0.036f, 0.018f}, {0.030f, 0.034f}, {0.016f, 0.044f}, {0.005f, 0.047f}, {0.0045f, 0.056f}, {0, 0.058f}}, 28), vec3(0.86f, 0.72f, 0.42f), at(-4.28f, 1.10f, 3.42f));
  T::flowers(k, at(-4.30f, 1.10f, 4.36f), hexColor("#e6b04a"), 5);
  k.put(Surf::Glass, K::block(vec3(0.11f, 0.16f, 0.24f), 0.004f), vec3(1), at(-4.29f, 1.182f, 3.02f));
  for (int i = 0; i < 2; i++) k.picture(Surf::Print, room_art::magazine(k, 74, 104, unsigned(i)), 0.105f, 0.148f, at(-4.243f, 1.176f, 2.965f + 0.112f * float(i), PIf / 2, -0.14f));
  k.put(Surf::Plastic, K::lathe({{0, 0}, {0.034f, 0}, {0.036f, 0.01f}, {0.036f, 0.12f}, {0.018f, 0.145f}, {0.012f, 0.16f}, {0.012f, 0.175f}, {0, 0.175f}}, 24), vec3(0.62f, 0.76f, 0.80f), at(-4.27f, 1.10f, 3.62f));
  k.put(Surf::Plastic, K::tube(K::bend({{0, 0.17f, 0}, {0, 0.205f, 0}, {0.050f, 0.200f, 0}}, 0.012f), 0.0055f, 10), C.white, at(-4.27f, 1.10f, 3.62f));
  // the files behind the desk: a low cabinet along the partition with rows of binders over it
  k.put(Surf::Satin, K::block(vec3(1.90f, 0.78f, 0.38f), 0.008f, 2), C.white, at(-6.20f, 0.45f, PB + 0.20f));
  k.put(Surf::Oak, K::block(vec3(1.94f, 0.028f, 0.41f), 0.009f, 3), C.oak, at(-6.20f, 0.853f, PB + 0.205f));
  for (int i = 0; i < 4; i++) { k.put(Surf::Satin, K::block(vec3(0.455f, 0.72f, 0.016f), 0.004f, 2), C.white, at(-6.905f + 0.47f * float(i), 0.46f, PB + 0.396f)); k.put(Surf::Steel, K::block(vec3(0.010f, 0.16f, 0.014f), 0.004f, 2), C.chrome, at(-6.905f + 0.47f * float(i) + (i % 2 ? -0.19f : 0.19f), 0.62f, PB + 0.410f)); }
  for (int j = 0; j < 2; j++) {
    const float y = 1.30f + 0.42f * float(j);
    k.put(Surf::Oak, K::block(vec3(1.90f, 0.030f, 0.31f), 0.006f, 2), C.oak, at(-6.20f, y, PB + 0.155f));
    for (float s : {-0.75f, 0.75f}) k.put(Surf::Satin, K::tube(K::bend({{s, y - 0.16f, 0.006f}, {s, y - 0.018f, 0.012f}, {s, y - 0.020f, 0.28f}}, 0.02f), 0.006f, 8), C.iron, at(-6.20f, 0, PB));
    k.books(j ? 1.02f : 1.52f, 0.315f, 0.27f, at(j ? -6.55f : -6.30f, y + 0.016f, PB + 0.29f), unsigned(11 + j), true);
  }
  T::monstera(k, at(-5.60f, 1.734f, PB + 0.16f) * glm::scale(mat4(1), vec3(0.42f)), 0.95f, 21);
  D.solids.push_back({-7.3, -5.2, 1.88, 2.32});
}

void medicineCabinet(K& k, const Colours& C) {
  const mat4 M = at(-5.60f, 0, PA, PIf);
  const float W = 1.0f, HH = 1.92f, D = 0.42f;
  k.put(Surf::Satin, K::block(vec3(W, 0.09f, D - 0.04f), 0.004f), C.iron, M * at(0, 0.045f, D / 2));
  for (float s : {-1.f, 1.f}) k.put(Surf::Satin, K::block(vec3(0.022f, HH - 0.09f, D), 0.005f, 2), C.white, M * at(s * (W / 2 - 0.011f), 0.09f + (HH - 0.09f) / 2, D / 2));
  k.put(Surf::Satin, K::block(vec3(W, HH - 0.09f, 0.012f), 0.002f), C.white * 0.9f, M * at(0, 0.09f + (HH - 0.09f) / 2, 0.008f));
  k.put(Surf::Satin, K::block(vec3(W + 0.02f, 0.030f, D + 0.02f), 0.008f, 3), C.white, M * at(0, HH, D / 2));
  for (float y : {0.10f, 0.78f, 1.13f, 1.50f}) k.put(Surf::Satin, K::block(vec3(W - 0.04f, 0.018f, D - 0.03f), 0.003f), C.white, M * at(0, y, D / 2 - 0.005f));
  // the goods: boxes, bottles, jars, folded linen, in rows with their gaps
  unsigned s = 5;
  auto rnd = [&s]() { s = s * 1664525u + 1013904223u; return float((s >> 8) & 0xffffffu) / 16777216.f; };
  static const vec3 BOX[7] = {{0.70f, 0.72f, 0.72f}, {0.06f, 0.24f, 0.45f}, {0.60f, 0.16f, 0.10f}, {0.10f, 0.38f, 0.26f}, {0.72f, 0.60f, 0.20f}, {0.66f, 0.70f, 0.74f}, {0.35f, 0.14f, 0.34f}};
  for (int j = 0; j < 3; j++) {
    const float y = j == 0 ? 0.79f : j == 1 ? 1.14f : 1.51f;
    float x = -W / 2 + 0.05f;
    while (x < W / 2 - 0.12f) {
      const float r = rnd();
      if (r < 0.36f) {   // (brown bottles)
        const int n = 2 + int(rnd() * 2);
        for (int i = 0; i < n && x < W / 2 - 0.09f; i++, x += 0.066f) {
          k.put(Surf::Plastic, K::lathe({{0, 0}, {0.026f, 0}, {0.029f, 0.006f}, {0.029f, 0.105f}, {0.013f, 0.132f}, {0.012f, 0.145f}}, 18), vec3(0.16f, 0.055f, 0.015f), M * at(x + 0.03f, y, 0.25f + 0.04f * rnd()));
          k.put(Surf::Plastic, K::lathe({{0.0155f, 0.143f}, {0.0155f, 0.166f}, {0.013f, 0.170f}, {0, 0.170f}}, 16), C.white, M * at(x + 0.03f, y, 0.25f + 0.04f * 0.5f));
          k.put(Surf::Satin, K::lathe({{0.0294f, 0.030f}, {0.0296f, 0.085f}}, 18), vec3(0.75f, 0.74f, 0.68f), M * at(x + 0.03f, y, 0.27f));
        }
      } else if (r < 0.82f) {
        const float bw = 0.07f + 0.10f * rnd(), bh = 0.055f + 0.05f * rnd(), bd = 0.12f + 0.08f * rnd();
        const int n = 1 + int(rnd() * 3);
        const vec3 c = BOX[int(rnd() * 7) % 7];
        for (int i = 0; i < n; i++) {
          const mat4 B = M * at(x + bw / 2, y + bh * (float(i) + 0.5f), 0.33f - bd / 2, 0.05f * (rnd() - 0.5f));
          k.put(Surf::Satin, K::block(vec3(bw, bh - 0.001f, bd), 0.002f), C.white, B);
          k.put(Surf::Satin, K::block(vec3(bw * 0.98f, bh * 0.34f, 0.002f), 0.0005f), c, B * at(0, -bh * 0.18f, bd / 2));
        }
        x += bw + 0.012f;
      } else {   // (folded towels)
        const vec3 c = rnd() < 0.5f ? C.sheet : C.screen;
        for (int i = 0; i < 3; i++) k.put(Surf::Cloth, K::block(vec3(0.21f, 0.045f, 0.26f), 0.020f, 4), c, M * at(x + 0.105f, y + 0.0225f + 0.044f * float(i), 0.21f, 0.03f * (rnd() - 0.5f)));
        x += 0.23f;
      }
    }
  }
  for (float sd : {-1.f, 1.f}) {
    // the doors: solid below, framed glass above
    const float cx = sd * W * 0.25f;
    k.put(Surf::Satin, K::block(vec3(W / 2 - 0.008f, 0.665f, 0.018f), 0.005f, 2), C.white, M * at(cx, 0.438f, D + 0.004f));
    const float w = W / 2 - 0.008f, h = 1.10f, x = w / 2 - 0.04f, y = h / 2 - 0.04f;
    k.put(Surf::Satin, K::moulding({{0, -0.008f}, {0, 0.007f}, {0.002f, 0.009f}, {0.037f, 0.009f}, {0.040f, 0.006f}, {0.040f, -0.008f}}, {{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}}, vec3(0, 0, 1), vec3(-x - 10, 0, 0), true), C.white, M * at(cx, 1.338f, D + 0.004f));
    k.put(Surf::Glass, K::block(vec3(2 * x + 0.01f, 2 * y + 0.01f, 0.004f), 0.001f), vec3(1), M * at(cx, 1.338f, D + 0.004f));
    for (float yy : {0.62f, 1.10f}) k.put(Surf::Steel, K::tube(K::bend({{-sd * 0.030f + 0, yy, D + 0.010f}, {-sd * 0.030f, yy, D + 0.042f}, {-sd * 0.030f, yy + 0.13f, D + 0.042f}, {-sd * 0.030f, yy + 0.13f, D + 0.010f}}, 0.014f), 0.0055f, 8), C.chrome, M * at(cx + sd * (-w / 2 + 0.045f), 0, 0));
  }
}

void cart(K& k, const Colours& C) {
  const mat4 M = at(-3.90f, 0, 1.40f, PIf);
  k.put(Surf::Satin, K::block(vec3(0.66f, 0.70f, 0.47f), 0.018f, 4), C.white, M * at(0, 0.545f, 0));
  k.put(Surf::Plastic, K::block(vec3(0.72f, 0.060f, 0.53f), 0.026f, 4), C.slate, M * at(0, 0.170f, 0));
  for (float a : {-1.f, 1.f}) for (float b : {-1.f, 1.f}) k.castor(M * at(a * 0.28f, 0, b * 0.18f, a * 0.8f + b), 0.055f);
  static const float DH[5] = {0.075f, 0.075f, 0.125f, 0.125f, 0.185f};
  static const vec3 DC[5] = {{0.55f, 0.08f, 0.06f}, {0.70f, 0.50f, 0.08f}, {0.08f, 0.24f, 0.50f}, {0.10f, 0.40f, 0.24f}, {0.36f, 0.40f, 0.42f}};
  float y = 0.865f;
  for (int i = 0; i < 5; i++) {
    const float h = DH[i];
    k.put(Surf::Satin, K::block(vec3(0.60f, h - 0.010f, 0.020f), 0.006f, 3), C.white, M * at(0, y - h / 2, 0.240f));
    k.put(Surf::Plastic, K::block(vec3(0.585f, 0.011f, 0.010f), 0.004f, 2), DC[i], M * at(0, y - 0.013f, 0.2500f));
    k.put(Surf::Plastic, K::block(vec3(0.30f, 0.018f, 0.022f), 0.007f, 3), C.slate, M * at(0, y - 0.034f, 0.2555f));
    y -= h;
  }
  k.put(Surf::Plastic, K::block(vec3(0.72f, 0.030f, 0.52f), 0.013f, 3), C.slate, M * at(0, 0.910f, 0));
  { std::vector<vec3> p; for (const vec2& q : K::roundRect(0.690f, 0.490f, 0.04f, 5)) p.push_back(vec3(q.x, 0.955f, q.y)); k.put(Surf::Steel, K::tube(p, 0.0055f, 8, true), C.chrome, M); }
  for (float a : {-1.f, 1.f}) for (float b : {-1.f, 1.f}) k.put(Surf::Steel, K::tube({{a * 0.33f, 0.92f, b * 0.21f}, {a * 0.33f, 0.955f, b * 0.21f}}, 0.0045f, 8), C.chrome, M);
  k.put(Surf::Steel, K::tube(K::bend({{0.335f, 0.80f, -0.17f}, {0.415f, 0.82f, -0.17f}, {0.415f, 0.82f, 0.17f}, {0.335f, 0.80f, 0.17f}}, 0.03f), 0.012f, 12), C.chrome, M);
  // on top: gloves, a steel dish, swabs, a bottle
  static const vec3 GL[3] = {{0.14f, 0.36f, 0.56f}, {0.30f, 0.46f, 0.34f}, {0.52f, 0.32f, 0.44f}};
  for (int i = 0; i < 3; i++) k.put(Surf::Satin, K::block(vec3(0.24f, 0.062f, 0.12f), 0.004f, 2), GL[i], M * at(-0.20f, 0.957f + 0.063f * float(i), -0.14f, 0.03f * float(i - 1)));
  k.put(Surf::Steel, K::lathe({{0, 0.004f}, {0.075f, 0.004f}, {0.095f, 0.022f}, {0.100f, 0.040f}, {0.104f, 0.040f}, {0.099f, 0.020f}, {0.078f, 0}, {0, 0}}, 36), C.chrome, M * at(0.05f, 0.926f, 0.06f) * glm::scale(mat4(1), vec3(1.25f, 1, 0.8f)));
  k.put(Surf::Glass, K::lathe({{0, 0}, {0.038f, 0}, {0.040f, 0.006f}, {0.040f, 0.10f}, {0.037f, 0.10f}, {0.036f, 0.006f}}, 24), vec3(1), M * at(0.24f, 0.926f, -0.13f));
  k.put(Surf::Cloth, K::lathe({{0, 0.004f}, {0.033f, 0.006f}, {0.034f, 0.060f}, {0.020f, 0.078f}, {0, 0.080f}}, 14), C.sheet, M * at(0.24f, 0.926f, -0.13f));
  k.put(Surf::Plastic, K::lathe({{0, 0}, {0.030f, 0}, {0.032f, 0.008f}, {0.032f, 0.13f}, {0.014f, 0.155f}, {0.012f, 0.175f}, {0, 0.176f}}, 22), vec3(0.62f, 0.76f, 0.80f), M * at(0.10f, 0.926f, -0.15f));
}

void foldingScreen(K& k, const Colours& C) {
  float x = 3.62f, z = 1.40f;
  for (int i = 0; i < 3; i++) {
    const float a = i % 2 ? 0.24f : -0.24f, w = 0.68f;
    const mat4 M = at(x + std::cos(a) * w / 2, 0, z - std::sin(a) * w / 2, a);
    k.put(Surf::Steel, K::tube(K::bend({{-w / 2 + 0.016f, 0.10f, 0}, {-w / 2 + 0.016f, 1.72f, 0}, {w / 2 - 0.016f, 1.72f, 0}, {w / 2 - 0.016f, 0.10f, 0}}, 0.06f), 0.0125f, 12), C.chrome, M);
    for (float y : {0.28f, 1.64f}) k.put(Surf::Steel, K::tube({{-w / 2 + 0.016f, y, 0}, {w / 2 - 0.016f, y, 0}}, 0.0065f, 10), C.chrome, M);
    k.put(Surf::Cloth, K::drape(w - 0.055f, 1.37f, 0.010f, 9, 0.7f + float(i)), C.screen, M * at(0, 0.275f, 0));
    if (i != 1) for (float s : {-1.f, 1.f}) if ((i == 0) == (s < 0)) { k.put(Surf::Steel, K::block(vec3(0.030f, 0.022f, 0.34f), 0.010f, 3), C.chrome, M * at(s * (w / 2 - 0.016f), 0.078f, 0)); for (float q : {-1.f, 1.f}) k.castor(M * at(s * (w / 2 - 0.016f), 0, q * 0.15f, q), 0.026f); }
    x += std::cos(a) * w; z -= std::sin(a) * w;
  }
}

void privacyCurtain(K& k, const Colours& C, float x, float seed) {
  k.put(Surf::Satin, K::block(vec3(0.024f, 0.030f, 2.95f), 0.006f, 2), C.white, at(x, 2.62f, Z0 + 1.49f));
  for (float z : {-5.35f, -4.35f, -3.10f}) { k.put(Surf::Satin, K::tube({{x, 2.63f, z}, {x, H, z}}, 0.005f, 8), C.white); k.put(Surf::Satin, K::lathe({{0.022f, 0}, {0.022f, -0.005f}, {0.008f, -0.010f}}, 16), C.white, at(x, H, z)); }
  // (drawn back to the wall: deep folds; the netting over it lets the light through)
  k.put(Surf::Cloth, K::drape(0.60f, 1.86f, 0.062f, 9, seed), C.screen, at(x, 0.34f, -5.44f, PIf / 2));
  k.put(Surf::Cloth, K::drape(0.60f, 0.38f, 0.058f, 9, seed), C.sheet, at(x, 2.215f, -5.44f, PIf / 2));
  for (int i = 0; i < 10; i++) k.put(Surf::Plastic, K::block(vec3(0.006f, 0.030f, 0.008f), 0.002f), C.white, at(x, 2.60f, -5.72f + 0.062f * float(i)));
}

void frontDoor(K& k, const Colours& C) {
  const mat4 M = at(0, 0, Z1, PIf);
  const vec3 alu(0.17f, 0.175f, 0.18f);
  const float W = 2.6f, HH = 2.5f, z0 = GLASS - 0.02f, z1 = GLASS + 0.055f;
  auto ring = [&](float cx, float y0, float y1, float w, float t, float zA, float zB) {
    const float x = w / 2 - t, a = y0 + t, b = y1 - t;
    k.put(Surf::Satin, K::moulding({{0, zA}, {0, zB - 0.005f}, {0.005f, zB}, {t - 0.005f, zB}, {t, zB - 0.005f}, {t, zA}}, {{-x, a, 0}, {-x, b, 0}, {x, b, 0}, {x, a, 0}}, vec3(0, 0, 1), vec3(-x - 10, 0, 0), true), alu, M * at(cx, 0, 0));
  };
  ring(0, -0.05f, HH, W, 0.055f, z0, z1);
  for (float s : {-1.f, 1.f}) {
    ring(s * W * 0.25f, 0.012f, HH - 0.055f, W / 2 - 0.05f, 0.062f, z0, z1 - 0.014f);
    k.put(Surf::Steel, K::tube({{s * 0.085f, 0.78f, GLASS + 0.085f}, {s * 0.085f, 1.42f, GLASS + 0.085f}}, 0.013f, 14), C.chrome, M);
    for (float y : {0.84f, 1.36f}) k.put(Surf::Steel, K::tube({{s * 0.085f, y, GLASS + 0.03f}, {s * 0.085f, y, GLASS + 0.085f}}, 0.0075f, 10), C.chrome, M);
    // (the dots that keep you from walking into the glass)
    for (int i = 0; i < 9; i++) k.put(Surf::Satin, K::lathe({{0, 0.0012f}, {0.017f, 0.0012f}, {0.018f, 0}}, 16), vec3(0.75f), M * at(s * (0.26f + 0.10f * float(i)), 1.52f, GLASS + 0.006f, 0, PIf / 2));
  }
  k.put(Surf::Satin, K::block(vec3(W + 0.16f, 0.15f, 0.13f), 0.012f, 3), alu, M * at(0, HH + 0.055f, 0.060f));
  k.put(Surf::Plastic, K::block(vec3(0.24f, 0.055f, 0.065f), 0.018f, 3), C.iron, M * at(0, HH - 0.035f, 0.105f));
  k.put(Surf::Steel, K::block(vec3(W, 0.008f, 0.26f), 0.003f), C.chrome * 0.6f, M * at(0, 0.003f, -0.10f));
  // the lit sign over it, the mat in front
  k.put(Surf::Satin, K::block(vec3(0.44f, 0.22f, 0.048f), 0.010f, 2), C.white, M * at(0, 2.86f, 0.026f));
  k.picture(Surf::Screen, room_art::exitSign(k, 200, 96), 0.415f, 0.198f, M * at(0, 2.86f, 0.0515f));
  k.put(Surf::Cloth, K::block(vec3(2.10f, 0.012f, 1.25f), 0.005f, 2), vec3(0.055f, 0.058f, 0.060f), at(0, 0.006f, Z1 - 0.72f));
  for (int i = 0; i < 26; i++) k.put(Surf::Cloth, K::block(vec3(2.02f, 0.006f, 0.022f), 0.0025f), vec3(0.085f, 0.088f, 0.090f), at(0, 0.0135f, Z1 - 1.30f + 0.0465f * float(i)));
}
} // namespace

std::shared_ptr<RoomDecor> decorWard(gfx::Device& dev, const FontSet* fonts, const WardPlan& plan) {
  auto out = std::make_shared<RoomDecor>();
  RoomDecor& D = *out;
  K k(dev, fonts, 1024, 1536);
  const Colours C;
  const vec3 X(1, 0, 0), Z(0, 0, 1);

  // ---- the walls: white over a sage dado, the windows' and the doors' openings through them; an outer skin, so that
  // the sun comes in through the openings alone
  auto hole = [](float c, float w, float h, float y) { return K::Hole{c - w / 2, c + w / 2, std::max(0.f, y - h / 2), y + h / 2}; };
  const std::vector<K::Hole> back = {hole(-4.6f + X1, 1.2f, 1.2f, 1.8f), hole(X1, 1.2f, 1.2f, 1.8f), hole(4.6f + X1, 1.2f, 1.2f, 1.8f)};
  const std::vector<K::Hole> front = {hole(-5.2f + X1, 1.4f, 1.3f, 1.8f), hole(X1, 2.6f, 2.5f, 1.25f), hole(5.2f + X1, 1.4f, 1.3f, 1.8f)};
  const std::vector<K::Hole> side = {hole(-3.6f - Z0, 1.3f, 1.25f, 1.8f), hole(-Z0, 1.3f, 1.25f, 1.8f), hole(3.6f - Z0, 1.3f, 1.25f, 1.8f)};
  const float LX = 2 * X1, LZ = Z1 - Z0, DADO = 0.94f;
  k.wall({-X1, 0, Z0}, X, Z, LX, H, WT, back, C.wall, C.sage, DADO);
  k.wall({-X1, 0, Z1}, X, -Z, LX, H, WT, front, C.wall, C.sage, DADO);
  k.wall({-X1, 0, Z0}, Z, X, LZ, H, WT, side, C.wall, C.sage, DADO);
  k.wall({X1, 0, Z0}, Z, -X, LZ, H, WT, side, C.wall, C.sage, DADO);
  auto grow = [](std::vector<K::Hole> h) { for (K::Hole& q : h) { q.u0 += WT; q.u1 += WT; } return h; };
  k.wall({-X1 - WT, 0, Z0 - WT}, X, -Z, LX + 2 * WT, H, 0, grow(back), C.wall, C.wall, -1);
  k.wall({-X1 - WT, 0, Z1 + WT}, X, Z, LX + 2 * WT, H, 0, grow(front), C.wall, C.wall, -1);
  k.wall({-X1 - WT, 0, Z0 - WT}, Z, -X, LZ + 2 * WT, H, 0, grow(side), C.wall, C.wall, -1);
  k.wall({X1 + WT, 0, Z0 - WT}, Z, X, LZ + 2 * WT, H, 0, grow(side), C.wall, C.wall, -1);
  const std::vector<K::Hole> arch = {{X1 - 1, X1 + 1, 0, 2.45f}};
  k.wall({-X1, 0, PA}, X, -Z, LX, H, PB - PA, arch, C.wall, C.sage, DADO);
  k.wall({-X1, 0, PB}, X, Z, LX, H, 0, arch, C.wall, C.sage, DADO);

  // ---- the floors: linoleum with a darker border in the ward, oak boards in the lobby; the ceilings
  const float b = 0.24f;
  const vec3 lino = hexColor("#c9cbbd"), border = hexColor("#8fa093");
  k.put(Surf::Lino, T::flat(-X1 + b, X1 - b, Z0 + b, 1.80f - b, 0), lino);
  k.put(Surf::Lino, T::flat(-X1 - WT, -X1 + b, Z0 - WT, 1.80f, 0), border); k.put(Surf::Lino, T::flat(X1 - b, X1 + WT, Z0 - WT, 1.80f, 0), border);
  k.put(Surf::Lino, T::flat(-X1 + b, X1 - b, Z0 - WT, Z0 + b, 0), border); k.put(Surf::Lino, T::flat(-X1 + b, X1 - b, 1.80f - b, 1.80f, 0), border);
  k.put(Surf::Planks, T::flat(-X1 - WT, X1 + WT, 1.80f, Z1 + WT, 0), vec3(1.0f, 0.95f, 0.88f));
  k.put(Surf::Steel, K::block(vec3(2.0f, 0.008f, 0.050f), 0.0035f, 2), C.chrome, at(0, 0.002f, 1.80f));
  k.put(Surf::Board, T::flat(-X1 - WT, X1 + WT, Z0 - WT, 1.80f, H), vec3(0.97f));
  k.put(Surf::Plaster, T::flat(-X1 - WT, X1 + WT, 1.80f, Z1 + WT, H), C.wall);

  // ---- skirting, the oak rail at the dado's top, the lined opening
  const std::vector<vec3> ward = {{-1.09f, 0, PA}, {-X1, 0, PA}, {-X1, 0, Z0}, {X1, 0, Z0}, {X1, 0, PA}, {1.09f, 0, PA}};
  const std::vector<vec3> lobbyL = {{-1.09f, 0, PB}, {-X1, 0, PB}, {-X1, 0, Z1}, {-1.30f, 0, Z1}}, lobbyR = {{1.09f, 0, PB}, {X1, 0, PB}, {X1, 0, Z1}, {1.30f, 0, Z1}};
  const std::vector<vec2> rail = {{0.0f, 0.885f}, {0.020f, 0.887f}, {0.031f, 0.898f}, {0.034f, 0.915f}, {0.034f, 0.965f}, {0.031f, 0.982f}, {0.020f, 0.993f}, {0, 0.995f}};
  int i = 0;
  for (const std::vector<vec3>* p : {&ward, &lobbyL, &lobbyR}) {
    const vec3 mid(i == 0 ? 0.f : i == 1 ? -4.f : 4.f, 0, i == 0 ? -2.f : 3.8f);
    k.skirting(*p, mid, 0.10f, i ? Surf::Oak : Surf::Satin, i ? C.oak * 0.85f : C.trim);
    k.put(Surf::Oak, K::moulding(rail, *p, vec3(0, 1, 0), mid), C.oak);
    i++;
  }
  k.casing(at(0, 0, PA, PIf), 2.0f, 2.45f, 0.085f, Surf::Oak, C.oak);
  k.casing(at(0, 0, PB), 2.0f, 2.45f, 0.085f, Surf::Oak, C.oak);
  for (float s : {-1.f, 1.f}) k.put(Surf::Oak, K::block(vec3(0.016f, 2.45f, PB - PA + 0.004f), 0.003f), C.oak, at(s * 0.992f, 1.225f, 1.80f));
  k.put(Surf::Oak, K::block(vec3(2.0f, 0.016f, PB - PA + 0.004f), 0.003f), C.oak, at(0, 2.442f, 1.80f));

  // ---- windows, curtains, radiators
  struct Win { float x, z, yaw, w, h; };
  const Win wins[] = {{-4.6f, Z0, 0, 1.2f, 1.2f}, {0, Z0, 0, 1.2f, 1.2f}, {4.6f, Z0, 0, 1.2f, 1.2f}, {-5.2f, Z1, PIf, 1.4f, 1.3f}, {5.2f, Z1, PIf, 1.4f, 1.3f},
                      {-X1, -3.6f, PIf / 2, 1.3f, 1.25f}, {-X1, 0, PIf / 2, 1.3f, 1.25f}, {-X1, 3.6f, PIf / 2, 1.3f, 1.25f}, {X1, -3.6f, -PIf / 2, 1.3f, 1.25f}, {X1, 0, -PIf / 2, 1.3f, 1.25f}, {X1, 3.6f, -PIf / 2, 1.3f, 1.25f}};
  int wi = 0;
  for (const Win& q : wins) {
    const mat4 M = at(q.x, 1.8f, q.z, q.yaw);
    T::window(k, M, q.w, q.h, GLASS, Surf::Satin, C.white, C.white);
    // (behind the beds a blind, half rolled up; elsewhere curtains)
    if (wi < 3) {
      k.put(Surf::Cloth, K::block(vec3(q.w - 0.05f, 0.26f, 0.003f), 0.001f), C.curtain, M * at(0, q.h / 2 - 0.17f, GLASS + 0.095f));
      k.put(Surf::Cloth, K::tube({{-q.w / 2 + 0.03f, q.h / 2 - 0.038f, GLASS + 0.105f}, {q.w / 2 - 0.03f, q.h / 2 - 0.038f, GLASS + 0.105f}}, 0.024f, 16), C.curtain, M);
      k.put(Surf::Satin, K::tube({{-q.w / 2 + 0.03f, q.h / 2 - 0.30f, GLASS + 0.095f}, {q.w / 2 - 0.03f, q.h / 2 - 0.30f, GLASS + 0.095f}}, 0.008f, 10), C.white, M);
      k.put(Surf::Plastic, K::tube({{q.w / 2 - 0.05f, q.h / 2 - 0.05f, GLASS + 0.13f}, {q.w / 2 - 0.05f, -0.10f, GLASS + 0.13f}}, 0.0018f, 6), C.white, M);
    } else k.curtains(q.w, q.h, 0.14f, M, q.z > 1.8f ? hexColor("#c9b48c") : C.curtain, 0.27f, 0.10f);
    wi++;
  }
  k.radiator(0.92f, 0.56f, at(0, 0.17f, Z0), C.white);
  for (float s : {-1.f, 1.f}) for (float z : {-3.42f, 0.0f}) k.radiator(1.10f, 0.56f, at(s * X1, 0.17f, z, -s * PIf / 2), C.white);
  k.radiator(1.10f, 0.56f, at(-5.2f, 0.17f, Z1, PIf), C.white);
  k.radiator(1.10f, 0.56f, at(-X1, 0.17f, 3.70f, PIf / 2), C.white);

  // ---- the beds and what stands round them
  static const float CAB[4] = {-5.05f, -2.95f, 2.95f, 5.05f}, MON[4] = {-6.78f, -1.22f, 1.22f, 6.78f};
  for (int n = 0; n < 4; n++) {
    const float bx = size_t(n) < plan.beds.size() ? float(plan.beds[size_t(n)]) : -6.f + 4.f * float(n), top = size_t(n) < plan.tops.size() ? float(plan.tops[size_t(n)]) : 0.61f;
    bed(k, C, bx, top, CAB[n] > bx ? 1.f : -1.f);
    k.picture(Surf::Print, room_art::chart(k, 96, 132), 0.205f, 0.282f, at(bx, 0.650f, Z0 + 2.3495f, 0, -0.06f));
    bedHead(k, C, bx, n + 1);
    cabinet(k, C, CAB[n], n);
    monitorStand(k, C, MON[n], bx, n + 1);
    drip(k, C, MON[n] + (MON[n] > bx ? 0.04f : -0.04f), bx, n + 1);
  }
  for (size_t n = 0; n < plan.chairs.size(); n++) T::armchair(k, at(float(plan.chairs[n].x), 0, float(plan.chairs[n].y), float(plan.chairs[n].z)), n % 2 ? C.ochre : C.teal);
  privacyCurtain(k, C, -4.0f, 1.3f); privacyCurtain(k, C, 4.0f, 2.9f);
  medicineCabinet(k, C);
  cart(k, C);
  foldingScreen(k, C);

  // ---- the lobby
  reception(k, C, D);
  T::bench(k, at(6.98f, 0, 3.60f, -PIf / 2), 3, 0.62f, C.teal);
  T::bench(k, at(4.90f, 0, 5.47f, PIf), 3, 0.62f, C.teal);
  T::roundTable(k, at(6.55f, 0, 5.05f), 0.33f, 0.48f);
  for (int m = 0; m < 3; m++) {
    const mat4 M = at(6.50f + 0.09f * float(m % 2), 0.4815f + 0.0045f * float(m), 4.98f + 0.07f * float(m), 0.5f - 0.6f * float(m));
    k.put(Surf::Satin, K::block(vec3(0.200f, 0.004f, 0.270f), 0.0008f), vec3(0.75f), M * at(0, 0.002f, 0));
    k.picture(Surf::Print, room_art::magazine(k, 104, 140, unsigned(m + 2)), 0.198f, 0.268f, M * at(0, 0.0046f, 0, 0, -PIf / 2));
  }
  frontDoor(k, C);

  // ---- plants
  T::ficus(k, at(-2.05f, 0, 5.35f), 1.75f, 3); T::monstera(k, at(2.05f, 0, 5.35f), 1.35f, 4);
  T::monstera(k, at(-6.80f, 0, 5.30f), 1.45f, 9); T::ficus(k, at(6.85f, 0, 2.33f), 1.70f, 12);
  T::ficus(k, at(-6.80f, 0, 1.22f), 1.55f, 17); T::monstera(k, at(6.85f, 0, 1.27f), 1.25f, 6);
  T::monstera(k, at(0, 0, -5.35f), 1.05f, 8);

  // ---- on the walls
  k.picture(Surf::Print, room_art::sign(k, 460, 190, "#1f5f7c", "#ffffff", "RECEPTION", {"Anmeldung \xC2\xB7 Please report here", "Emergency: 144"}, true), 1.50f, 0.62f, at(-3.10f, 1.92f, PB + 0.0225f));
  k.put(Surf::Satin, K::block(vec3(1.54f, 0.66f, 0.020f), 0.008f, 3), C.white, at(-3.10f, 1.92f, PB + 0.011f));
  k.picture(Surf::Print, room_art::sign(k, 300, 210, "#f4f1e8", "#23414f", "BESUCHSZEIT", {"Visiting hours", "10.00 \xE2\x80\x93 12.00", "14.00 \xE2\x80\x93 19.00"}), 0.72f, 0.504f, at(1.72f, 1.62f, PB + 0.0225f));
  k.put(Surf::Oak, K::block(vec3(0.78f, 0.56f, 0.020f), 0.007f, 3), C.oak, at(1.72f, 1.62f, PB + 0.011f));
  k.frame(room_art::landscape(k, 380, 240, 3, 0), 1.45f, 0.94f, at(3.55f, 1.72f, PB), C.oak * 0.8f, 0.055f);
  k.frame(room_art::landscape(k, 210, 280, 12, 1), 0.62f, 0.80f, at(5.60f, 1.70f, PB), C.oak * 0.8f, 0.05f);
  k.frame(room_art::landscape(k, 360, 220, 7, 3), 1.40f, 0.88f, at(2.10f, 1.78f, PA, PIf), C.oak * 0.8f, 0.055f);
  k.picture(Surf::Print, room_art::pinboard(k, 300, 200, "STATION 1", {"Dienstplan", "Physio 10:30", "Menü der Woche", "Hände waschen!", "Ski-Shuttle"}), 0.94f, 0.627f, at(-2.05f, 1.62f, PA - 0.0165f, PIf));
  { const float x = 0.47f, y = 0.3135f; k.put(Surf::Oak, K::moulding({{-0.004f, 0}, {-0.004f, 0.020f}, {0.002f, 0.024f}, {0.026f, 0.024f}, {0.030f, 0.020f}, {0.030f, 0}}, {{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}}, vec3(0, 0, 1), vec3(-10, 0, 0), true), C.oak, at(-2.05f, 1.62f, PA, PIf)); }
  T::wallClock(k, at(0, 2.80f, PB), 0.145f);
  T::wallClock(k, at(0, 2.80f, PA, PIf), 0.145f);
  for (int c = 0; c < 2; c++) D.clocks.push_back(at(0, 2.80f, c ? PA - 0.022f : PB + 0.022f, c ? PIf : 0.f) * glm::scale(mat4(1), vec3(0.72f)));
  T::extinguisher(k, at(-1.62f, 0.42f, PB)); k.socket(at(1.24f, 1.08f, PB), true); k.socket(at(-1.24f, 1.08f, PA, PIf), true);
  k.socket(at(-1.62f, 0.30f, Z1, PIf)); k.socket(at(X1, 0.30f, 1.95f, -PIf / 2)); k.socket(at(2.95f, 0.30f, PA, PIf));
  // the disinfectant dispenser by the opening
  for (int c = 0; c < 2; c++) {
    const mat4 M = at(c ? 1.24f : -1.24f, 1.36f, c ? PA : PB, c ? PIf : 0.f);
    k.put(Surf::Plastic, K::block(vec3(0.105f, 0.235f, 0.090f), 0.020f, 4), C.white, M * at(0, 0, 0.046f));
    k.put(Surf::Plastic, K::block(vec3(0.075f, 0.018f, 0.12f), 0.007f, 3), C.slate, M * at(0, -0.128f, 0.085f, 0, 0.10f));
    k.put(Surf::Glass, K::block(vec3(0.018f, 0.12f, 0.004f), 0.001f), vec3(0.4f, 0.7f, 0.9f), M * at(0, 0.02f, 0.0925f));
  }

  // ---- the ceiling: light panels in the ward's grid, downlights and two shades in the lobby
  const vec3 day(1.0f, 0.945f, 0.875f), warm(1.0f, 0.80f, 0.58f);
  for (float z : {-3.30f, 0.30f}) for (float x : {-6.0f, -1.8f, 1.8f, 6.0f}) {
    T::ceilingPanel(k, at(x, H, z), 1.2f, 0.6f);
    D.lamps.push_back({vec3(x, H - 0.05f, z), day * 15.f, 9, vec3(0, -1, 0), 0.02f, 0.80f});
  }
  for (float x : {-2.4f, 0.f, 2.4f, 4.4f, 6.2f}) for (float z : {2.9f, 4.7f}) T::downlight(k, at(x, H, z));
  for (float x : {-0.9f, 2.6f, 5.6f}) D.lamps.push_back({vec3(x, H - 0.06f, 3.8f), glm::mix(day, warm, 0.45f) * 15.f, 8, vec3(0, -1, 0), 0.10f, 0.86f});
  for (float z : {3.22f, 4.28f}) {
    T::pendant(k, at(-4.35f, H, z), 0.20f, 1.10f, hexColor("#e8d7b4"));
    D.lamps.push_back({vec3(-4.35f, H - 1.16f, z), warm * 5.5f, 6, vec3(0, -1, 0), 0.10f, 0.75f});
  }
  for (const vec2& p : {vec2(-3.9f, -1.5f), vec2(3.9f, -1.5f), vec2(0.f, 5.1f)}) T::smokeDetector(k, at(p.x, H, p.y));
  for (float x : {-3.9f, 3.9f}) {   // (the air grilles)
    k.put(Surf::Satin, K::block(vec3(0.58f, 0.010f, 0.58f), 0.004f, 2), C.white, at(x, H - 0.005f, -4.5f));
    for (int l = 0; l < 11; l++) k.put(Surf::Satin, K::block(vec3(0.50f, 0.004f, 0.030f), 0.0015f), C.white * 0.8f, at(x, H - 0.014f, -4.5f - 0.22f + 0.044f * float(l), 0, 0.5f));
  }
  k.lampGlow = 2.6f;
  D.model = k.build("ward");
  D.small = k.buildSmall("ward-small");
  D.sun = true;

  K q(dev, fonts, 16, 16);
  q.put(Surf::Cloth, quilt(0.80f, 2.275f, 0.030f, 0.17f, 1.7f, true), C.quilt);
  q.put(Surf::Cloth, quilt(0.72f, 0.98f, 0.044f, 0.175f, 1.7f, false), C.sheet);
  D.bedding = q.build("ward-bedding");
  return out;
}

} // namespace sl
