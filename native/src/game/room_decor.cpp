// The ski shop's, the Autohaus's and the chalets' share of game/room_decor: what stands, hangs and lies in them beside
// the exported rooms. (The medical centre: room_decor_ward.cpp.)
#include "game/room_decor.h"
#include "game/play_data.h"
#include "game/room_art.h"
#include "game/room_things.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
using K = RoomKit;
namespace T = room_things;
constexpr float PIf = 3.14159265f;
const vec3 IRON(0.035f, 0.036f, 0.038f), CHROME(0.80f, 0.81f, 0.82f), WHITE(0.80f, 0.79f, 0.76f), OAK(1.0f, 0.97f, 0.93f), DARKOAK(0.34f, 0.20f, 0.115f);
mat4 at(float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0) { return K::at(x, y, z, yaw, pitch, roll); }
struct Rnd { unsigned s; float operator()() { s = s * 1664525u + 1013904223u; return float((s >> 8) & 0xffffffu) / 16777216.f; } };

const vec3 WOOL[8] = {hexColor("#8e2f2a"), hexColor("#2f4a63"), hexColor("#d9cfba"), hexColor("#3f5b4a"), hexColor("#b98338"), hexColor("#5b5f66"), hexColor("#7d93a5"), hexColor("#e4ded2")};

// folded jumpers, one on the other
void jumpers(K& k, const mat4& M, int n, Rnd& r) {
  float y = 0;
  for (int i = 0; i < n; i++) {
    const float h = 0.042f + 0.012f * r();
    const vec3 c = WOOL[int(r() * 8) % 8] * (0.9f + 0.2f * r());
    const mat4 J = M * at(0.008f * (r() - 0.5f), y + h / 2, 0.008f * (r() - 0.5f), 0.05f * (r() - 0.5f));
    k.put(Surf::Cloth, K::block(vec3(0.27f + 0.02f * r(), h, 0.27f), h * 0.46f, 5), c, J);
    k.put(Surf::Cloth, K::tube(K::bend({{-0.055f, h * 0.42f, 0.02f}, {-0.05f, h * 0.55f, -0.075f}, {0.05f, h * 0.55f, -0.075f}, {0.055f, h * 0.42f, 0.02f}}, 0.04f), 0.011f, 8), c * 0.88f, J);   // (the collar)
    y += h * 0.94f;
  }
}
void beanie(K& k, const mat4& M, const vec3& c, const vec3& band) {
  k.put(Surf::Cloth, K::lathe({{0.090f, 0.0f}, {0.104f, 0.006f}, {0.106f, 0.050f}, {0.098f, 0.057f}}, 28), band, M);
  k.put(Surf::Cloth, K::lathe({{0.098f, 0.052f}, {0.103f, 0.085f}, {0.096f, 0.125f}, {0.074f, 0.160f}, {0.040f, 0.180f}, {0.012f, 0.186f}, {0, 0.186f}}, 28), c, M);
  k.put(Surf::Cloth, K::lathe({{0, 0.176f}, {0.020f, 0.180f}, {0.033f, 0.198f}, {0.034f, 0.216f}, {0.022f, 0.234f}, {0, 0.240f}}, 16), band, M);
}
void tin(K& k, const mat4& M, float r, float h, const vec3& c) {
  k.put(Surf::Satin, K::lathe({{0, 0}, {r, 0.0f}, {r, h * 0.70f}}, 24), c, M);
  k.put(Surf::Steel, K::lathe({{r * 1.03f, h * 0.68f}, {r * 1.03f, h * 0.98f}, {r * 0.97f, h}, {0, h}}, 24), CHROME, M);
}
// a wall shelf w wide, d deep, its top at y = 0, its back on z = 0
void shelf(K& k, const mat4& M, float w, float d, const vec3& wood) {
  k.put(Surf::Oak, K::block(vec3(w, 0.034f, d), 0.008f, 3), wood, M * at(0, -0.017f, d / 2));
  for (float s : {-1.f, 1.f}) {
    const float x = s * (w / 2 - 0.14f);
    k.put(Surf::Satin, K::block(vec3(0.028f, 0.20f, 0.006f), 0.002f), IRON, M * at(x, -0.130f, 0.004f));
    k.put(Surf::Satin, K::tube(K::bend({{x, -0.215f, 0.010f}, {x, -0.10f, 0.05f}, {x, -0.042f, d * 0.80f}}, 0.10f, 8), 0.0065f, 8), IRON, M);
    k.put(Surf::Satin, K::block(vec3(0.028f, 0.006f, d * 0.88f), 0.002f), IRON, M * at(x, -0.037f, d * 0.45f));
  }
}

// a car's wheel, its outer face to +z: the tyre with its tread, a rim of `n` twin spokes
void wheel(K& k, const mat4& M, float R, int n, const vec3& rim) {
  const float w = 0.115f, r = R * 0.72f;
  const mat4 A = M * at(0, 0, 0, 0, PIf / 2);   // (turned round y: its axis to z)
  const vec3 rubber(0.018f, 0.018f, 0.019f);
  k.put(Surf::Plastic, K::lathe({{r * 1.00f, -w * 0.86f}, {R * 0.90f, -w}, {R * 0.965f, -w * 0.93f}, {R * 0.995f, -w * 0.74f}, {R, 0}, {R * 0.995f, w * 0.74f}, {R * 0.965f, w * 0.93f}, {R * 0.90f, w}, {R * 0.80f, w * 1.0f}, {r * 1.00f, w * 0.86f}}, 64), rubber, A);
  for (float y : {-0.55f, -0.18f, 0.18f, 0.55f}) {   // (the grooves: raised bands between them)
    k.put(Surf::Plastic, K::lathe({{R * 0.994f, (y - 0.14f) * w}, {R * 1.012f, (y - 0.12f) * w}, {R * 1.012f, (y + 0.12f) * w}, {R * 0.994f, (y + 0.14f) * w}}, 64), rubber * 1.2f, A);
  }
  k.put(Surf::Steel, K::lathe({{r * 0.99f, w * 0.70f}, {r * 1.035f, w * 0.92f}, {r * 1.02f, w * 0.99f}, {r * 0.985f, w * 0.97f}, {r * 0.955f, w * 0.80f}, {r * 0.93f, w * 0.20f}, {r * 0.92f, -w * 0.8f}}, 64), rim, A);
  for (int i = 0; i < n; i++) for (float o : {-1.f, 1.f}) {
    // (each spoke runs out from the hub, bows toward you and leans away from its twin; deeper than it is wide, set
    // into the rim's bed)
    const float t = R * (n > 6 ? 0.027f : 0.038f), f = 1.6f, back = w * 0.80f - t * f;
    const mat4 S = M * at(0, 0, 0, 0, 0, 2 * PIf * float(i) / float(n)) * glm::scale(mat4(1), vec3(1, 1, f));
    k.put(Surf::Steel, K::tube(K::bend({{o * R * 0.030f, r * 0.12f, (back - w * 0.16f) / f}, {o * R * 0.055f, r * 0.58f, back / f}, {o * R * (n > 6 ? 0.075f : 0.105f), r * 0.965f, (back - w * 0.05f) / f}}, r * 0.6f, 8), t, 14), rim, S);
  }
  k.put(Surf::Steel, K::lathe({{0, w * 0.86f}, {r * 0.10f, w * 0.85f}, {r * 0.17f, w * 0.80f}, {r * 0.21f, w * 0.66f}, {r * 0.21f, w * 0.30f}}, 32), rim, A);
  k.put(Surf::Satin, K::lathe({{0, w * 0.885f}, {r * 0.085f, w * 0.880f}, {r * 0.095f, w * 0.855f}}, 28), IRON, A);
  for (int i = 0; i < 5; i++) { const float a = 2 * PIf * (float(i) + 0.5f) / 5; k.put(Surf::Steel, K::lathe({{r * 0.026f, w * 0.80f}, {r * 0.026f, w * 0.87f}, {0, w * 0.88f}}, 6), CHROME * 0.5f, M * at(std::sin(a) * r * 0.145f, std::cos(a) * r * 0.145f, 0) * at(0, 0, 0, 0, PIf / 2)); }
  k.put(Surf::Steel, K::lathe({{0, -w * 0.10f}, {r * 0.62f, -w * 0.10f}, {r * 0.64f, -w * 0.06f}, {r * 0.64f, w * 0.06f}, {r * 0.60f, w * 0.10f}, {0, w * 0.10f}}, 48), CHROME * 0.55f, A);   // (the brake disc behind)
}

void cup(K& k, const mat4& M, const vec3& c) {
  k.put(Surf::Satin, K::lathe({{0, 0.004f}, {0.020f, 0.002f}, {0.024f, 0.0f}, {0.027f, 0.006f}, {0.036f, 0.030f}, {0.039f, 0.056f}, {0.0375f, 0.058f}, {0.034f, 0.032f}, {0.023f, 0.008f}, {0, 0.007f}}, 26), c, M);
  std::vector<vec3> h;
  for (int i = 0; i <= 8; i++) { const float a = PIf * (float(i) / 8 - 0.5f); h.push_back(vec3(0.033f + 0.020f * std::cos(a), 0.031f + 0.016f * std::sin(a), 0)); }
  k.put(Surf::Satin, K::tube(h, 0.0034f, 8), c, M);
}

// a coffee bar against a wall: its cupboards, the machine, cups, a shelf over it, two stools
void coffeeBar(K& k, const mat4& M, float w) {
  k.put(Surf::Satin, K::block(vec3(w - 0.08f, 0.09f, 0.44f), 0.004f), IRON, M * at(0, 0.045f, 0.23f));
  k.put(Surf::Satin, K::block(vec3(w, 0.80f, 0.50f), 0.006f, 2), vec3(0.055f, 0.060f, 0.064f), M * at(0, 0.49f, 0.25f));
  const int n = 4;
  for (int i = 0; i < n; i++) {
    const float cw = (w - 0.02f) / n, x = -w / 2 + 0.01f + cw * (float(i) + 0.5f);
    k.put(Surf::Oak, K::block(vec3(cw - 0.006f, 0.775f, 0.020f), 0.005f, 2), OAK * 0.86f, M * at(x, 0.49f, 0.509f));
    k.put(Surf::Satin, K::tube(K::bend({{x + (i % 2 ? -1 : 1) * (cw / 2 - 0.045f), 0.60f, 0.518f}, {x + (i % 2 ? -1 : 1) * (cw / 2 - 0.045f), 0.60f, 0.548f}, {x + (i % 2 ? -1 : 1) * (cw / 2 - 0.045f), 0.80f, 0.548f}, {x + (i % 2 ? -1 : 1) * (cw / 2 - 0.045f), 0.80f, 0.518f}}, 0.012f), 0.0055f, 8), IRON, M);
  }
  k.put(Surf::Lino, K::block(vec3(w + 0.05f, 0.040f, 0.565f), 0.009f, 3), vec3(0.16f, 0.165f, 0.17f), M * at(0, 0.910f, 0.275f));
  k.put(Surf::Oak, K::block(vec3(w, 0.52f, 0.018f), 0.004f, 2), OAK * 0.86f, M * at(0, 1.195f, 0.009f));
  const mat4 S = M * at(0, 0.930f, 0);
  // the machine
  const mat4 C = S * at(-w * 0.24f, 0, 0.27f);
  k.put(Surf::Steel, K::block(vec3(0.52f, 0.13f, 0.42f), 0.022f, 4), CHROME * 0.85f, C * at(0, 0.095f, 0));
  k.put(Surf::Steel, K::block(vec3(0.52f, 0.17f, 0.26f), 0.028f, 4), CHROME * 0.85f, C * at(0, 0.355f, -0.08f));
  k.put(Surf::Satin, K::block(vec3(0.48f, 0.16f, 0.12f), 0.010f, 2), IRON, C * at(0, 0.215f, -0.14f));
  k.put(Surf::Satin, K::block(vec3(0.44f, 0.010f, 0.18f), 0.004f), IRON, C * at(0, 0.163f, 0.08f));
  for (int i = 0; i < 12; i++) k.put(Surf::Steel, K::block(vec3(0.42f, 0.005f, 0.006f), 0.002f), CHROME, C * at(0, 0.169f, 0.005f + 0.014f * float(i)));
  for (float s : {-1.f, 1.f}) {
    k.put(Surf::Steel, K::lathe({{0.030f, 0.270f}, {0.036f, 0.268f}, {0.038f, 0.255f}, {0.036f, 0.235f}, {0.030f, 0.226f}, {0, 0.225f}}, 26), CHROME, C * at(s * 0.12f, 0.035f, 0.045f));
    k.put(Surf::Plastic, K::tube({{s * 0.12f, 0.275f, 0.075f}, {s * 0.12f, 0.268f, 0.21f}}, 0.013f, 12), IRON, C);
    k.put(Surf::Steel, K::tube(K::bend({{s * 0.245f, 0.34f, 0.02f}, {s * 0.255f, 0.33f, 0.09f}, {s * 0.248f, 0.19f, 0.13f}}, 0.04f), 0.0048f, 8), CHROME, C);
    k.put(Surf::Steel, K::lathe({{0.030f, 0}, {0.032f, 0.006f}, {0.028f, 0.012f}, {0, 0.012f}}, 24), CHROME, C * at(s * 0.17f, 0.375f, 0.050f, 0, PIf / 2));
    k.put(Surf::Plastic, K::lathe({{0, -0.030f}, {0.012f, -0.027f}, {0.017f, -0.010f}, {0.015f, 0.010f}, {0, 0.012f}}, 16), IRON, C * at(s * 0.225f, 0.43f, 0.062f, 0, PIf / 2));
    for (float x : {-1.f, 1.f}) k.put(Surf::Plastic, K::lathe({{0, 0}, {0.018f, 0}, {0.021f, 0.030f}, {0, 0.031f}}, 14), IRON, C * at(s * 0.21f, 0, x * 0.16f));
  }
  for (int i = 0; i < 9; i++) cup(k, C * at(-0.20f + 0.10f * float(i % 5) + (i > 4 ? 0.05f : 0.f), 0.440f, i > 4 ? -0.02f : -0.125f, 0.7f * float(i)), WHITE);
  cup(k, C * at(-0.12f, 0.172f, 0.050f, 0.5f), WHITE);
  // the grinder, a jar of beans, sugar, a carafe
  const mat4 G = S * at(w * 0.06f, 0, 0.25f);
  k.put(Surf::Satin, K::block(vec3(0.17f, 0.27f, 0.24f), 0.030f, 4), IRON, G * at(0, 0.135f, 0));
  k.put(Surf::Glass, K::lathe({{0.045f, 0.27f}, {0.085f, 0.33f}, {0.090f, 0.44f}, {0.086f, 0.44f}, {0.080f, 0.335f}, {0.042f, 0.275f}}, 30), vec3(1), G);
  k.put(Surf::Cloth, K::lathe({{0.044f, 0.275f}, {0.079f, 0.335f}, {0.082f, 0.385f}, {0.03f, 0.392f}, {0, 0.394f}}, 26), vec3(0.055f, 0.025f, 0.012f), G);
  k.put(Surf::Plastic, K::lathe({{0.093f, 0.438f}, {0.094f, 0.455f}, {0.070f, 0.466f}, {0, 0.468f}}, 30), IRON, G);
  T::flowers(k, S * at(w * 0.43f, 0, 0.30f), hexColor("#d9803a"), 3);
  for (int i = 0; i < 6; i++) cup(k, S * at(w * 0.22f + 0.095f * float(i % 3), 0.058f * float(i / 3), 0.20f, 0.4f + 0.9f * float(i)), i % 2 ? hexColor("#7a8f93") : WHITE);
  // the shelf over it with glasses and tins
  const mat4 F = M * at(w * 0.12f, 1.66f, 0);
  shelf(k, F, w * 0.72f, 0.22f, OAK * 0.86f);
  static const vec3 TIN[4] = {{0.36f, 0.05f, 0.04f}, {0.07f, 0.09f, 0.10f}, {0.55f, 0.42f, 0.18f}, {0.07f, 0.17f, 0.14f}};
  for (int i = 0; i < 4; i++) tin(k, F * at(-w * 0.31f + 0.125f * float(i), 0, 0.11f), 0.052f, 0.13f + 0.03f * float(i % 2), TIN[i]);
  for (int i = 0; i < 5; i++) k.put(Surf::Glass, K::lathe({{0, 0.002f}, {0.028f, 0.002f}, {0.036f, 0.11f}, {0.034f, 0.11f}, {0.027f, 0.010f}, {0, 0.010f}}, 22), vec3(1), F * at(0.09f + 0.090f * float(i), 0, 0.10f + 0.02f * float(i % 2)));
  // the stools
  for (float s : {-1.f, 1.f}) {
    const mat4 B = M * at(s * w * 0.24f, 0, 0.88f, s * 0.4f);
    k.put(Surf::Hide, K::lathe({{0, 0.750f}, {0.13f, 0.748f}, {0.165f, 0.735f}, {0.175f, 0.712f}, {0.168f, 0.690f}, {0.15f, 0.684f}, {0, 0.684f}}, 36), vec3(0.20f, 0.085f, 0.040f), B);
    k.put(Surf::Steel, K::lathe({{0, 0}, {0.195f, 0}, {0.200f, 0.006f}, {0.18f, 0.014f}, {0.05f, 0.028f}, {0.026f, 0.045f}, {0.024f, 0.40f}, {0.016f, 0.405f}, {0.016f, 0.684f}}, 36), CHROME * 0.8f, B);
    std::vector<vec3> ring;
    for (int i = 0; i < 28; i++) { const float a = 2 * PIf * float(i) / 28; ring.push_back(vec3(std::sin(a) * 0.145f, 0.265f, std::cos(a) * 0.145f)); }
    k.put(Surf::Steel, K::tube(ring, 0.0085f, 8, true), CHROME * 0.8f, B);
    for (int i = 0; i < 2; i++) k.put(Surf::Steel, K::tube({{0, 0.265f, 0}, ring[size_t(i * 14 + 3)]}, 0.0065f, 8), CHROME * 0.8f, B);
  }
}
} // namespace

// ---------------------------------------------------------------- the ski shop: 16 x 8 m of dark timber
std::shared_ptr<RoomDecor> decorShop(gfx::Device& dev, const FontSet* fonts, const RoomDef& d) {
  auto out = std::make_shared<RoomDecor>();
  RoomDecor& D = *out;
  K k(dev, fonts, 1024, 512);
  Rnd r{77};
  const float X = float(d.W / 2), Z = float(d.D / 2);
  k.skirting({{-0.80f, 0, Z}, {-X, 0, Z}, {-X, 0, -Z}, {X, 0, -Z}, {X, 0, Z}, {0.80f, 0, Z}}, vec3(0), 0.13f, Surf::Oak, DARKOAK, false, 0.034f);   // (over the plain boards of the model)

  // jumpers, hats and boxes on two shelves over the jackets
  for (int i = 0; i < 2; i++) {
    const mat4 M = at(-X, 1.74f, i ? 1.62f : -2.42f, PIf / 2);
    const float w = i ? 1.55f : 1.40f;
    shelf(k, M, w, 0.32f, DARKOAK * 1.5f);
    float x = -w / 2 + 0.17f;
    for (int q = 0; q < 2; q++, x += 0.315f) jumpers(k, M * at(x, 0, 0.165f), 3 + q + i % 2, r);
    for (; x < w / 2 - 0.10f; x += 0.235f) beanie(k, M * at(x, 0, 0.17f, 6.f * r()), WOOL[int(r() * 8) % 8], WOOL[int(r() * 8) % 8]);
  }
  // beside the boots: a picture over a narrow shelf of wax, tins and boxed goggles
  {
    const mat4 M = at(X, 0, -0.74f, -PIf / 2);
    k.frame(room_art::landscape(k, 330, 210, 21, 0), 0.86f, 0.56f, M * at(0, 1.56f, 0), DARKOAK * 1.3f, 0.04f);
    const mat4 F = M * at(0, 1.02f, 0);
    shelf(k, F, 0.98f, 0.20f, DARKOAK * 1.5f);
    static const vec3 WAX[5] = {{0.45f, 0.06f, 0.05f}, {0.07f, 0.20f, 0.42f}, {0.60f, 0.44f, 0.08f}, {0.08f, 0.26f, 0.15f}, {0.36f, 0.10f, 0.30f}};
    for (int i = 0; i < 5; i++) tin(k, F * at(-0.42f + 0.088f * float(i), 0, 0.10f), 0.036f, 0.050f + 0.018f * float(i % 2), WAX[i]);
    for (int i = 0; i < 3; i++) tin(k, F * at(-0.376f + 0.088f * float(i), 0.052f, 0.10f), 0.036f, 0.048f, WAX[4 - i]);
    const vec4 g = room_art::label(k, 150, 72, "#15191c", "#f2efe8", "GOGGLES");
    for (int i = 0; i < 4; i++) {
      const mat4 B = F * at(0.14f + 0.205f * float(i % 2), 0.047f + 0.095f * float(i / 2), 0.095f, 0.05f * (r() - 0.5f));
      k.put(Surf::Satin, K::block(vec3(0.195f, 0.093f, 0.115f), 0.004f, 2), vec3(0.030f, 0.034f, 0.038f), B);
      k.picture(Surf::Print, g, 0.175f, 0.075f, B * at(0, 0, 0.0580f));
    }
  }
  // under the shop window: warm pipes and radiators; a basket of poles and a plant by the door
  k.radiator(0.94f, 0.54f, at(-4.72f, 0.17f, Z, PIf), vec3(0.070f, 0.072f, 0.074f));
  k.radiator(1.10f, 0.54f, at(3.30f, 0.17f, Z, PIf), vec3(0.070f, 0.072f, 0.074f));
  {
    const mat4 M = at(-1.18f, 0, 3.42f);
    k.put(Surf::Oak, K::lathe({{0, 0.012f}, {0.140f, 0.012f}, {0.150f, 0}, {0.158f, 0.004f}, {0.176f, 0.40f}, {0.182f, 0.408f}, {0.182f, 0.424f}, {0.172f, 0.430f}, {0.164f, 0.422f}, {0.150f, 0.05f}}, 36), DARKOAK * 1.6f, M);
    for (float y : {0.09f, 0.33f}) k.put(Surf::Satin, K::lathe({{0.160f + y * 0.043f, y - 0.013f}, {0.166f + y * 0.043f, y - 0.010f}, {0.167f + y * 0.043f, y + 0.010f}, {0.161f + y * 0.043f, y + 0.013f}}, 36), IRON, M);
    static const vec3 POLE[4] = {{0.50f, 0.05f, 0.04f}, {0.10f, 0.11f, 0.12f}, {0.08f, 0.22f, 0.46f}, {0.72f, 0.72f, 0.70f}};
    for (int i = 0; i < 8; i++) {
      const float a = 2 * PIf * float(i) / 8 + 0.3f, a2 = a + 0.5f, h = 1.12f + 0.09f * r();
      const vec3 p0(std::cos(a) * 0.075f, 0.03f, std::sin(a) * 0.075f), p1(std::cos(a2) * 0.150f, h, std::sin(a2) * 0.150f), u = glm::normalize(p1 - p0);
      k.put(Surf::Satin, K::tube({p0, p1}, 0.0078f, 10), POLE[i % 4], M);
      k.put(Surf::Plastic, K::tube({p1 - u * 0.02f, p1 + u * 0.115f}, 0.0150f, 12), IRON, M);
      k.put(Surf::Plastic, K::lathe({{0, 0.012f}, {0.022f, 0.008f}, {0.026f, 0}, {0.020f, -0.008f}, {0, -0.010f}}, 14), IRON, M * glm::translate(mat4(1), p1 + u * 0.125f));
      k.put(Surf::Cloth, K::tube(K::bend({p1 + u * 0.10f, p1 + u * 0.02f + vec3(std::cos(a2), 0, std::sin(a2)) * 0.075f, p1 - u * 0.10f + vec3(std::cos(a2), 0, std::sin(a2)) * 0.040f, p1 + u * 0.09f}, 0.03f), 0.0042f, 6), IRON, M);
    }
    D.solids.push_back({-1.37, -0.99, 3.23, 3.61});
  }
  T::ficus(k, at(1.72f, 0, 3.55f), 1.60f, 31);
  D.solids.push_back({1.52, 1.92, 3.35, 3.75});
  D.model = k.build("shop-decor");
  D.small = k.buildSmall("shop-decor-small");
  return out;
}

// ---------------------------------------------------------------- the Autohaus: the hall of 32 x 17.5 m
std::shared_ptr<RoomDecor> decorShowroom(gfx::Device& dev, const FontSet* fonts, const RoomDef& d) {
  auto out = std::make_shared<RoomDecor>();
  RoomDecor& D = *out;
  K k(dev, fonts, 1024, 1024);
  const float X = float(d.W / 2), Z = float(d.D / 2);
  k.skirting({{-X, 0, Z - 0.33f}, {-X, 0, -Z}, {X, 0, -Z}, {X, 0, Z - 0.33f}}, vec3(0), 0.12f, Surf::Satin, vec3(0.060f, 0.062f, 0.065f), false, 0.036f);

  // the wheels on their wall, left of the front
  const mat4 W = at(-X, 0, 6.85f, PIf / 2);
  k.put(Surf::Oak, K::block(vec3(2.80f, 2.05f, 0.030f), 0.006f, 2), OAK * 0.55f, W * at(0, 1.45f, 0.015f));
  static const vec3 RIM[3] = {{0.62f, 0.63f, 0.65f}, {0.045f, 0.046f, 0.050f}, {0.46f, 0.36f, 0.20f}};
  static const int SPOKES[6] = {5, 7, 6, 10, 5, 8};
  for (int i = 0; i < 6; i++) {
    const mat4 M = W * at(-0.88f + 0.88f * float(i % 3), 1.00f + 0.92f * float(i / 3), 0.17f, 0, 0, 0.35f * float(i));
    wheel(k, M, 0.340f + 0.012f * float(i % 2), SPOKES[i], RIM[(i + i / 3) % 3]);
    k.put(Surf::Steel, K::tube({{0, 0, -0.17f}, {0, 0, 0.0f}}, 0.022f, 12), CHROME * 0.6f, M);
  }
  k.picture(Surf::Print, room_art::sign(k, 420, 70, "#15191c", "#e9e4d8", "FELGEN \xC2\xB7 WHEELS & TYRES", {}), 1.90f, 0.317f, W * at(0, 2.72f, 0.0225f));
  k.put(Surf::Satin, K::block(vec3(1.94f, 0.355f, 0.020f), 0.006f, 2), IRON, W * at(0, 2.72f, 0.011f));
  D.lamps.push_back({vec3(-13.4f, 5.2f, 6.85f), vec3(1.0f, 0.86f, 0.70f) * 58.f, 8, glm::normalize(vec3(-2.6f, -3.6f, 0)), 0.80f, 0.93f});

  // the coffee bar on the right, pictures over it and over the lounge
  const mat4 B = at(X, 0, 0.95f, -PIf / 2);
  coffeeBar(k, B, 2.20f);
  D.solids.push_back({double(X) - 1.10, double(X), -0.15, 2.05});
  k.picture(Surf::Print, room_art::sign(k, 240, 64, "#15191c", "#e6bf74", "KAFFEE BAR", {}), 1.05f, 0.28f, B * at(0, 2.26f, 0.0225f));
  k.put(Surf::Satin, K::block(vec3(1.09f, 0.315f, 0.020f), 0.006f, 2), IRON, B * at(0, 2.26f, 0.011f));
  for (float s : {-0.62f, 0.62f}) {
    T::pendant(k, at(X - 0.62f, 3.30f, 0.95f + s), 0.15f, 1.05f, hexColor("#33383b"));
    k.put(Surf::Satin, K::tube(K::bend({{X, 3.30f, 0.95f + s}, {X - 0.62f, 3.30f, 0.95f + s}}, 0.02f), 0.011f, 10), IRON);   // (the arm it hangs from)
  }
  D.lamps.push_back({vec3(X - 0.75f, 2.35f, 0.95f), vec3(1.0f, 0.78f, 0.54f) * 7.f, 5, vec3(0, -1, 0), 0.05f, 0.70f});
  k.frame(room_art::landscape(k, 500, 280, 33, 1), 2.30f, 1.32f, at(X, 2.55f, 4.90f, -PIf / 2), vec3(0.10f, 0.085f, 0.070f), 0.07f);
  T::rug(k, at(14.30f, 0, 4.90f), 2.30f, 3.20f);
  {   // a floor lamp by the sofa
    const mat4 M = at(15.45f, 0, 6.32f);
    k.put(Surf::Satin, K::lathe({{0, 0}, {0.145f, 0}, {0.150f, 0.006f}, {0.140f, 0.018f}, {0.02f, 0.028f}, {0.012f, 0.045f}, {0.012f, 1.52f}, {0, 1.53f}}, 32), IRON, M);
    k.put(Surf::Shade, K::lathe({{0.215f, 1.40f}, {0.213f, 1.41f}, {0.160f, 1.72f}, {0.158f, 1.73f}}, 40), hexColor("#e6d6b4"), M);
    k.put(Surf::Lamp, K::lathe({{0, 1.49f}, {0.025f, 1.50f}, {0.034f, 1.53f}, {0.020f, 1.57f}, {0, 1.58f}}, 18), vec3(1.2f), M);
    k.put(Surf::Plastic, K::tube({{0.10f, 0.012f, 0.05f}, {0.22f, 0.006f, 0.12f}, {0.36f, 0.006f, 0.05f}, {0.50f, 0.012f, 0.10f}}, 0.0035f, 7), IRON, M);
    D.lamps.push_back({vec3(15.30f, 1.55f, 6.20f), vec3(1.0f, 0.74f, 0.48f) * 4.0f, 6, vec3(0, -1, 0), -2, -2});
    D.solids.push_back({15.28, 15.62, 6.15, 6.49});
  }
  T::ficus(k, at(1.50f, 0, 8.02f), 1.95f, 51); T::ficus(k, at(-5.45f, 0, 8.02f), 1.85f, 52);
  D.solids.push_back({1.30, 1.70, 7.82, 8.22}); D.solids.push_back({-5.65, -5.25, 7.82, 8.22});
  for (float z : {-6.2f, -3.0f, 3.10f}) k.socket(at(X, 0.30f, z, -PIf / 2));
  T::extinguisher(k, at(X, 0.45f, -2.2f, -PIf / 2));
  D.model = k.build("autohaus-decor");
  D.small = k.buildSmall("autohaus-decor-small");
  return out;
}

// ---------------------------------------------------------------- a chalet (the house frame: y up from the ground outside)
std::shared_ptr<RoomDecor> decorChalet(gfx::Device& dev, const FontSet* fonts, const ChaletRoomDef& d) {
  auto out = std::make_shared<RoomDecor>();
  RoomDecor& D = *out;
  K k(dev, fonts, 1024, 512);
  const float IX = float(d.IX), IZ = float(d.IZ), G = float(d.G), FL = float(d.FL);
  const vec3 wood = vec3(0.62f, 0.44f, 0.29f);
  auto bath = [&](double x, double z, bool up) {
    for (const ChaletRoomDef::Rm& r : d.rooms) if (r.up == up && r.name == "Bathroom") for (const Rect2& q : r.rects) if (x >= q.x0 && x <= q.x1 && z >= q.z0 && z <= q.z1) return true;
    return false;
  };
  // skirting: along both sides of every inner wall (they end at the doorways), then along the house's walls room by room
  for (int lv = 0; lv < 2; lv++) {
    const float y = lv ? FL : G;
    for (const ChaletRoomDef::Seg& s : d.solid[lv]) {
      if (s.half < 0.055 || s.half > 0.07) continue;
      const vec3 a(float(s.ax), y, float(s.az)), b(float(s.bx), y, float(s.bz));
      if (glm::length(b - a) < 0.12f) continue;
      const vec3 n = glm::normalize(glm::cross(vec3(0, 1, 0), b - a)), m = (a + b) * 0.5f;
      for (float f : {-1.f, 1.f}) {
        const vec3 o = n * (f * float(s.half));
        if (bath(m.x + n.x * f * 0.3f, m.z + n.z * f * 0.3f, lv == 1)) continue;
        k.skirting({a + o, b + o}, m + n * f, 0.115f, Surf::Oak, wood, false, 0.018f);
      }
    }
    for (const ChaletRoomDef::Rm& r : d.rooms) {
      if (r.up != (lv == 1) || r.name == "Bathroom") continue;
      for (const Rect2& q : r.rects) {
        auto run = [&](bool alongZ, float c, float a, float b) {   // (cut open at the front door and the terrace door)
          std::vector<vec2> parts{{a, b}};
          auto cut = [&parts](float c0, float c1) {
            std::vector<vec2> n;
            for (const vec2& p : parts) { if (c1 <= p.x || c0 >= p.y) { n.push_back(p); continue; } if (c0 > p.x) n.push_back({p.x, c0}); if (c1 < p.y) n.push_back({c1, p.y}); }
            parts = n;
          };
          if (lv == 0 && alongZ && c * float(d.doorNx) > 0) cut(float(d.doorZ) - 0.72f, float(d.doorZ) + 0.72f);
          if (lv == 0 && !alongZ) for (const RoomDef::Pane& p : d.panes) if (p.h > 1.8f && float(p.m[3].z) * c > 0) cut(p.m[3].x - p.w / 2 - 0.08f, p.m[3].x + p.w / 2 + 0.08f);
          for (const vec2& p : parts) if (p.y - p.x > 0.05f) {
            if (alongZ) k.skirting({{c, y, p.x}, {c, y, p.y}}, vec3(0, y, (p.x + p.y) / 2), 0.115f, Surf::Oak, wood, false, 0.026f);   // (over the plain boards of the model)
            else k.skirting({{p.x, y, c}, {p.y, y, c}}, vec3((p.x + p.y) / 2, y, 0), 0.115f, Surf::Oak, wood, false, 0.026f);
          }
        };
        if (q.x1 > IX - 0.02) run(true, IX, float(q.z0), float(q.z1));
        if (q.x0 < -IX + 0.02) run(true, -IX, float(q.z0), float(q.z1));
        if (q.z1 > IZ - 0.02) run(false, IZ, float(q.x0), float(q.x1));
        if (q.z0 < -IZ + 0.02) run(false, -IZ, float(q.x0), float(q.x1));
      }
    }
  }
  // the windows: linen curtains on an iron rod, a radiator under the sill
  for (const RoomDef::Pane& p : d.panes) {
    const vec3 c(p.m[3]), n = glm::normalize(vec3(p.m[2]));
    const bool up = c.y > (FL + G) / 2 + 1.3f, tall = p.h > 1.8f, onX = std::fabs(n.x) > 0.5f;
    const vec3 wall = onX ? vec3(std::copysign(IX, c.x), c.y, c.z) : vec3(c.x, c.y, std::copysign(IZ, c.z));
    if (bath(wall.x + n.x * 0.3f, wall.z + n.z * 0.3f, up)) continue;
    const float yaw = std::atan2(n.x, n.z);
    const float w = p.w + (tall ? 0.10f : 0.22f), each = 0.25f;
    bool lamp = false;   // (a wall lamp in the curtain's place: none there)
    for (const ChaletRoomDef::Lamp& l : d.lamps) {
      const double across = onX ? std::fabs(l.x - wall.x) : std::fabs(l.z - wall.z), along = onX ? std::fabs(l.z - wall.z) : std::fabs(l.x - wall.x);
      if (l.up == up && across < 0.3 && along < w / 2 + each + 0.12) lamp = true;
    }
    if (!lamp) k.curtains(w, p.h, tall ? 0.10f : 0.17f, glm::translate(mat4(1), wall) * at(0, 0, 0, yaw), up ? hexColor("#a9a890") : hexColor("#c6ae86"), each, 0.11f);
    if (!tall) k.radiator(std::min(0.86f, p.w - 0.06f), up ? 0.44f : 0.50f, glm::translate(mat4(1), vec3(wall.x, (up ? FL : G) + 0.15f, wall.z)) * at(0, 0, 0, yaw));
  }
  // pictures; hooks in the hall, a scarf on one; the mat inside the front door
  const vec3 fr = vec3(0.50f, 0.34f, 0.22f);
  k.frame(room_art::landscape(k, 300, 200, 5, 3), 1.05f, 0.70f, at(-2.05f, G + 1.52f, 1.78f), fr, 0.05f);
  k.frame(room_art::landscape(k, 150, 200, 8, 0), 0.46f, 0.60f, at(-0.72f, G + 1.52f, -0.45f, PIf / 2), fr, 0.045f);
  k.frame(room_art::landscape(k, 200, 150, 14, 1), 0.66f, 0.50f, at(IX, G + 1.52f, -4.78f, -PIf / 2), fr, 0.045f);
  k.frame(room_art::landscape(k, 230, 160, 23, 2), 0.78f, 0.56f, at(0.71f, FL + 1.50f, -1.65f, PIf / 2), fr, 0.045f);
  k.frame(room_art::landscape(k, 230, 160, 27, 0), 0.78f, 0.56f, at(2.05f, FL + 1.50f, -2.86f, PIf), fr, 0.045f);
  k.frame(room_art::landscape(k, 200, 150, 36, 1), 0.66f, 0.50f, at(2.05f, FL + 1.50f, 2.86f), fr, 0.045f);
  {
    const mat4 M = at(2.70f, G + 1.62f, -1.24f);
    k.put(Surf::Oak, K::block(vec3(1.20f, 0.115f, 0.022f), 0.007f, 3), wood, M * at(0, 0, 0.011f));
    for (int i = 0; i < 6; i++) k.put(Surf::Oak, K::lathe({{0, 0}, {0.013f, 0}, {0.0095f, 0.012f}, {0.0085f, 0.050f}, {0.014f, 0.060f}, {0.017f, 0.070f}, {0.013f, 0.079f}, {0, 0.081f}}, 18), wood * 0.8f, M * at(-0.50f + 0.20f * float(i), 0, 0.018f, 0, PIf / 2 - 0.18f));
    // (folded over the peg, one end longer)
    for (float s : {-1.f, 1.f}) k.put(Surf::Cloth, K::drape(0.105f, s > 0 ? 0.78f : 0.62f, 0.011f, 2, 2.0f + s), hexColor("#8e2f2a"), M * at(-0.30f, s > 0 ? -0.765f : -0.605f, 0.062f + s * 0.016f));
    k.put(Surf::Cloth, K::block(vec3(0.105f, 0.030f, 0.052f), 0.014f, 4), hexColor("#8e2f2a"), M * at(-0.30f, 0.012f, 0.062f));
    beanie(k, M * at(0.10f, -0.050f, 0.10f, 0.4f, 0.35f), hexColor("#2f4a63"), hexColor("#d9cfba"));
  }
  k.put(Surf::Cloth, K::block(vec3(0.62f, 0.012f, 0.95f), 0.005f, 2), vec3(0.10f, 0.072f, 0.045f), at(3.22f, G + 0.006f, float(d.doorZ)));
  for (const ChaletRoomDef::Door& q : d.doors) {   // (a switch beside every door, on both sides, by the handle or, where the wall ends there, by the hinge)
    if (q.front) continue;
    const float y = float(q.y0) + 1.08f;
    for (double t : {q.w + 0.17, -0.20}) {
      const double x = q.hx + q.ux * t, z = q.hz + q.uz * t;
      bool wall = false;
      for (const ChaletRoomDef::Seg& g : d.solid[q.up ? 1 : 0]) {
        const double L = std::hypot(g.bx - g.ax, g.bz - g.az);
        if (g.half < 0.055 || g.half > 0.07 || L < 0.12) continue;
        const double u = ((x - g.ax) * (g.bx - g.ax) + (z - g.az) * (g.bz - g.az)) / L, off = std::fabs((x - g.ax) * (g.bz - g.az) - (z - g.az) * (g.bx - g.ax)) / L;
        if (off < 0.02 && u > 0.05 && u < L - 0.05) wall = true;
      }
      if (!wall) continue;
      for (float f : {-1.f, 1.f}) k.socket(at(float(x + q.nx * f * 0.06), y, float(z + q.nz * f * 0.06), std::atan2(float(q.nx) * f, float(q.nz) * f)), true);
      break;
    }
  }
  D.model = k.build("chalet-decor");
  D.small = k.buildSmall("chalet-decor-small");
  return out;
}

} // namespace sl
