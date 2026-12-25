#include "game/room_things.h"
#include "engine/canvas2d.h"
#include "game/room_art.h"
#include <algorithm>
#include <cmath>

namespace sl::room_things {

namespace {
using K = RoomKit;
constexpr float PIf = 3.14159265f;
const vec3 IRON(0.035f, 0.036f, 0.038f), CHROME(0.80f, 0.81f, 0.82f), WHITE(0.80f, 0.80f, 0.78f), OAKTINT(1.0f, 0.97f, 0.93f);
mat4 at(float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0) { return K::at(x, y, z, yaw, pitch, roll); }
}

Geo flat(float x0, float x1, float z0, float z1, float y) {
  Geo g;
  g.pos = {vec3(x0, y, z0), vec3(x1, y, z0), vec3(x1, y, z1), vec3(x0, y, z1)};
  g.nor.assign(4, vec3(0, 1, 0));
  g.uv = {vec2(x0, z0), vec2(x1, z0), vec2(x1, z1), vec2(x0, z1)};
  g.idx = {0, 2, 1, 0, 3, 2};
  return g;
}

void ficus(K& k, const mat4& M, float height, unsigned seed) {
  k.pot(0.17f, 0.34f, M, vec3(0.60f, 0.585f, 0.55f));
  k.shrub(height - 0.30f, 0.34f, 130, 0.12f, 0.058f, M * at(0, 0.30f, 0), hexColor("#5c8f4a"), seed);
}
void monstera(K& k, const mat4& M, float height, unsigned seed) {
  k.pot(0.18f, 0.32f, M, vec3(0.085f, 0.095f, 0.10f));
  k.shrub(height - 0.28f, 0.44f, 38, 0.29f, 0.21f, M * at(0, 0.28f, 0), hexColor("#4f8a4c"), seed);
}

void flowers(K& k, const mat4& M, const vec3& bloom, unsigned seed) {
  k.put(Surf::Satin, K::lathe({{0, 0}, {0.030f, 0}, {0.036f, 0.006f}, {0.042f, 0.045f}, {0.036f, 0.090f}, {0.024f, 0.118f}, {0.026f, 0.130f}, {0.0235f, 0.130f}, {0.021f, 0.118f}}, 24), vec3(0.78f, 0.80f, 0.80f), M);
  for (int i = 0; i < 7; i++) {
    const float a = 2.4f * float(i) + float(seed), r = 0.03f + 0.045f * float((i * 3 + int(seed)) % 7) / 6, h = 0.24f + 0.07f * float((i * 5 + int(seed)) % 7) / 6;
    const vec3 tip(std::cos(a) * r, h, std::sin(a) * r);
    k.put(Surf::Satin, K::tube({{0, 0.09f, 0}, {tip.x * 0.35f, h * 0.62f, tip.z * 0.35f}, tip}, 0.0021f, 6), vec3(0.10f, 0.24f, 0.06f), M);
    const mat4 T = M * glm::translate(mat4(1), tip) * at(0, 0, 0, a, 0.35f);
    k.put(Surf::Cloth, K::lathe({{0, -0.004f}, {0.012f, 0.0f}, {0.0185f, 0.012f}, {0.0175f, 0.028f}, {0.011f, 0.040f}, {0.004f, 0.035f}, {0, 0.026f}}, 12), bloom * (0.85f + 0.05f * float(i % 4)), T);
    if (i % 2) k.put(Surf::Leaf, K::leaf(0.13f, 0.026f, 0.9f), vec3(0.16f, 0.36f, 0.12f), M * at(tip.x * 0.3f, 0.12f, tip.z * 0.3f, a + 0.6f, -1.05f));
  }
}

void window(K& k, const mat4& M, float w, float h, float glass, Surf s, const vec3& c, const vec3& sill) {
  // the frame in the reveal, then each casement on it: a rounded section swept round, the corners mitred
  auto ring = [&](float x, float y, float cx, float width, float z0, float z1, float round) {
    const std::vector<vec2> f = {{0, z0}, {0, z1 - round}, {round * 0.3f, z1 - round * 0.3f}, {round, z1}, {width - round, z1}, {width - round * 0.3f, z1 - round * 0.3f}, {width, z1 - round}, {width, z0}};
    k.put(s, K::moulding(f, {{-x, -y, 0}, {-x, y, 0}, {x, y, 0}, {x, -y, 0}}, vec3(0, 0, 1), vec3(-x - 10, 0, 0), true), c, M * at(cx, 0, 0));
  };
  ring(w / 2 - 0.050f, h / 2 - 0.050f, 0, 0.056f, glass - 0.02f, glass + 0.050f, 0.006f);
  const int n = w > 0.95f ? 2 : 1;
  const float in = w - 0.09f, each = in / float(n);
  for (int i = 0; i < n; i++) {
    const float cx = -in / 2 + each * (float(i) + 0.5f);
    ring(each / 2 - 0.055f, h / 2 - 0.045f - 0.055f, cx, 0.053f, glass - 0.02f, glass + 0.064f, 0.008f);
    // (the glazing bead against the glass)
    ring(each / 2 - 0.067f, h / 2 - 0.045f - 0.067f, cx, 0.013f, glass - 0.02f, glass + 0.022f, 0.004f);
  }
  // the handle on the meeting stile
  const float hx = n == 2 ? 0.027f : in / 2 - 0.028f;
  k.put(Surf::Steel, K::plate(K::roundRect(0.026f, 0.13f, 0.012f), 0.008f, 0.003f), CHROME, M * at(hx, -0.06f, glass + 0.068f));
  k.put(Surf::Steel, K::tube(K::bend({{hx, -0.035f, glass + 0.066f}, {hx, -0.035f, glass + 0.108f}, {hx, -0.165f, glass + 0.108f}}, 0.018f), 0.0085f, 10), CHROME, M);
  k.put(Surf::Satin, K::block(vec3(w + 0.08f, 0.032f, 0.055f - glass + 0.02f), 0.009f, 3), sill, M * at(0, -h / 2 - 0.004f, (glass - 0.02f + 0.055f) / 2));
}

void ceilingPanel(K& k, const mat4& M, float w, float d) {
  const std::vector<vec2> f = {{0, 0}, {0, 0.006f}, {0.004f, 0.012f}, {0.014f, 0.013f}, {0.022f, 0.010f}, {0.024f, 0}};
  const float x = w / 2 - 0.022f, z = d / 2 - 0.022f;
  k.put(Surf::Satin, K::moulding(f, {{-x, 0, -z}, {-x, 0, z}, {x, 0, z}, {x, 0, -z}}, vec3(0, -1, 0), vec3(-x - 10, 0, 0), true), WHITE, M);
  k.put(Surf::Lamp, K::block(vec3(w - 0.044f, 0.006f, d - 0.044f), 0.002f), vec3(1), M * at(0, -0.004f, 0));
}
void downlight(K& k, const mat4& M, float r) {
  k.put(Surf::Satin, K::lathe({{r * 0.80f, -0.002f}, {r * 0.86f, -0.005f}, {r * 0.90f, -0.008f}, {r * 1.10f, -0.009f}, {r * 1.18f, -0.005f}, {r * 1.20f, 0}}, 32), WHITE, M);
  k.put(Surf::Lamp, K::lathe({{0, -0.003f}, {r * 0.82f, -0.003f}}, 28), vec3(1.15f), M);
}
void pendant(K& k, const mat4& M, float r, float drop, const vec3& shade) {
  const float H = r * 0.95f, y = -drop;
  k.put(Surf::Satin, K::lathe({{0, 0}, {0.050f, 0}, {0.052f, -0.012f}, {0.040f, -0.026f}, {0, -0.028f}}, 24), IRON, M);
  k.put(Surf::Plastic, K::tube({{0, -0.02f, 0}, {0, y + H * 0.5f + 0.03f, 0}}, 0.0035f, 8), IRON, M);
  k.put(Surf::Satin, K::lathe({{0, 0.05f}, {0.014f, 0.048f}, {0.022f, 0.03f}, {0.022f, -0.03f}, {0, -0.03f}}, 18), IRON, M * at(0, y + H * 0.5f - 0.01f, 0));
  // the shade: a cone frustum of cloth between two rings, lit from inside
  // (or a dark one of steel, light inside)
  k.put(shade.x > 0.2f ? Surf::Shade : Surf::Satin, K::lathe({{r, -H / 2}, {r * 0.99f, -H * 0.45f}, {r * 0.80f, H * 0.46f}, {r * 0.79f, H / 2}}, 40), shade, M * at(0, y, 0));
  k.put(Surf::Shade, K::lathe({{r * 0.965f, -H * 0.44f}, {r * 0.775f, H * 0.44f}}, 40), vec3(0.80f, 0.70f, 0.55f), M * at(0, y, 0));
  if (shade.x <= 0.2f) k.put(Surf::Satin, K::lathe({{0, H / 2}, {r * 0.79f, H / 2}}, 40), shade, M * at(0, y, 0));
  k.put(Surf::Lamp, K::lathe({{0, -0.055f}, {0.022f, -0.050f}, {0.036f, -0.028f}, {0.036f, -0.006f}, {0.020f, 0.022f}, {0.014f, 0.034f}}, 20), vec3(1.4f), M * at(0, y, 0));
}
void smokeDetector(K& k, const mat4& M) {
  k.put(Surf::Plastic, K::lathe({{0, -0.045f}, {0.026f, -0.044f}, {0.034f, -0.034f}, {0.036f, -0.026f}, {0.050f, -0.022f}, {0.054f, -0.012f}, {0.054f, 0}}, 28), WHITE, M);
}

void extinguisher(K& k, const mat4& M) {
  const vec3 red = hexColor("#b8161c");
  k.put(Surf::Satin, K::lathe({{0, 0}, {0.070f, 0.0f}, {0.078f, 0.010f}, {0.080f, 0.03f}, {0.080f, 0.40f}, {0.070f, 0.45f}, {0.045f, 0.485f}, {0.026f, 0.50f}, {0.026f, 0.53f}, {0, 0.53f}}, 32), red, M * at(0, 0, 0.11f));
  k.put(Surf::Plastic, K::lathe({{0.0805f, 0.0f}, {0.0845f, 0.004f}, {0.0845f, 0.028f}, {0.0805f, 0.034f}}, 28), IRON, M * at(0, 0, 0.11f));
  k.put(Surf::Steel, K::block(vec3(0.035f, 0.05f, 0.035f), 0.006f, 2), CHROME, M * at(0, 0.55f, 0.11f));
  k.put(Surf::Plastic, K::block(vec3(0.022f, 0.012f, 0.12f), 0.004f, 2), IRON, M * at(0, 0.585f, 0.145f, 0, -0.14f));
  k.put(Surf::Plastic, K::tube(K::bend({{0.02f, 0.545f, 0.11f}, {0.13f, 0.54f, 0.115f}, {0.11f, 0.20f, 0.115f}}, 0.07f), 0.010f, 10), IRON, M);
  k.put(Surf::Satin, K::block(vec3(0.085f, 0.12f, 0.003f), 0.001f), WHITE, M * at(0, 0.27f, 0.1895f));
  k.put(Surf::Steel, K::block(vec3(0.05f, 0.12f, 0.03f), 0.004f), CHROME * 0.8f, M * at(0, 0.44f, 0.014f));
}

void wallClock(K& k, const mat4& M, float r) {
  k.put(Surf::Satin, K::lathe({{r * 0.95f, 0.012f}, {r * 0.965f, 0.030f}, {r * 1.0f, 0.036f}, {r * 1.05f, 0.030f}, {r * 1.07f, 0.012f}, {r * 1.06f, 0}}, 48), IRON * 1.6f, M * at(0, 0, 0, 0, PIf / 2));
  // (the face: a disc cut out of its square)
  const vec4 a = room_art::clockFace(k, 160);
  const float W = float(k.art().width()), H = float(k.art().height());
  Geo g = K::lathe({{0, 0}, {r * 0.97f, 0}}, 48);
  for (size_t i = 0; i < g.pos.size(); i++) {
    const vec2 q(g.pos[i].x / (r * 2), g.pos[i].z / (r * 2));
    g.uv[i] = vec2((a.x + a.z * (0.5f + q.x)) / W, 1 - (a.y + a.w * (0.5f - q.y)) / H);
  }
  // (turned to face +z: what was along z is up)
  for (size_t i = 0; i < g.pos.size(); i++) { g.pos[i] = vec3(g.pos[i].x, g.pos[i].z, 0.014f); g.nor[i] = vec3(0, 0, 1); }
  k.put(Surf::Print, std::move(g), vec3(1), M);
}

void armchair(K& k, const mat4& M, const vec3& hide, float seat) {
  for (float s : {-1.f, 1.f}) {
    const float x = s * 0.272f;
    k.put(Surf::Oak, K::block(vec3(0.040f, 0.625f, 0.046f), 0.012f, 3), OAKTINT, M * at(x, 0.312f, 0.225f, 0, -0.03f));
    k.put(Surf::Oak, K::block(vec3(0.040f, 0.625f, 0.046f), 0.012f, 3), OAKTINT, M * at(x, 0.312f, -0.235f, 0, 0.07f));
    k.put(Surf::Oak, K::block(vec3(0.056f, 0.030f, 0.560f), 0.013f, 3), OAKTINT, M * at(x, 0.635f, 0.005f, 0, -0.04f));
    k.put(Surf::Oak, K::block(vec3(0.026f, 0.050f, 0.430f), 0.008f, 2), OAKTINT, M * at(x, seat - 0.11f, 0));
    k.put(Surf::Plastic, K::lathe({{0, 0}, {0.017f, 0}, {0.017f, 0.005f}, {0, 0.006f}}, 12), IRON, M * at(x, 0, 0.215f));
  }
  k.put(Surf::Oak, K::block(vec3(0.51f, 0.045f, 0.026f), 0.008f, 2), OAKTINT, M * at(0, seat - 0.11f, 0.215f));
  k.put(Surf::Hide, K::block(vec3(0.505f, 0.085f, 0.52f), 0.032f, 5), hide, M * at(0, seat - 0.0425f, 0.005f));
  k.put(Surf::Hide, K::block(vec3(0.505f, 0.47f, 0.080f), 0.034f, 5), hide, M * at(0, seat + 0.29f, -0.262f, 0, -0.17f));
  // (the piping round the seat and the back)
  for (float y : {seat - 0.010f, seat - 0.075f}) {
    std::vector<vec3> p;
    for (const vec2& q : K::roundRect(0.500f, 0.515f, 0.034f, 5)) p.push_back(vec3(q.x, y, q.y + 0.005f));
    k.put(Surf::Hide, K::tube(p, 0.0042f, 6, true), hide * 0.72f, M);
  }
}

void bench(K& k, const mat4& M, int seats, float seatW, const vec3& hide) {
  const float W = float(seats) * seatW;
  k.put(Surf::Satin, K::block(vec3(W - 0.10f, 0.055f, 0.075f), 0.008f, 2), IRON * 1.5f, M * at(0, 0.335f, -0.02f));
  for (float s : {-1.f, 1.f}) {
    const float x = s * (W / 2 - 0.30f);
    k.put(Surf::Steel, K::tube(K::bend({{x, 0.33f, -0.02f}, {x, 0.045f, -0.02f}}, 0.01f), 0.024f, 14), CHROME, M);
    k.put(Surf::Steel, K::block(vec3(0.055f, 0.024f, 0.50f), 0.010f, 3), CHROME, M * at(x, 0.022f, 0.0f));
  }
  for (int i = 0; i < seats; i++) {
    const float x = -W / 2 + seatW * (float(i) + 0.5f);
    k.put(Surf::Hide, K::block(vec3(seatW - 0.055f, 0.085f, 0.50f), 0.034f, 5), hide, M * at(x, 0.415f, 0.03f, 0, -0.03f));
    k.put(Surf::Hide, K::block(vec3(seatW - 0.055f, 0.42f, 0.075f), 0.032f, 5), hide, M * at(x, 0.675f, -0.225f, 0, -0.16f));
    k.put(Surf::Steel, K::block(vec3(0.045f, 0.36f, 0.012f), 0.004f), CHROME, M * at(x, 0.50f, -0.262f, 0, -0.16f));
  }
  for (int i = 0; i <= seats; i++) {
    const float x = -W / 2 + seatW * float(i);
    k.put(Surf::Steel, K::tube(K::bend({{x, 0.34f, -0.13f}, {x, 0.615f, -0.13f}, {x, 0.615f, 0.21f}, {x, 0.34f, 0.21f}}, 0.05f), 0.0105f, 10), CHROME, M);
    k.put(Surf::Oak, K::block(vec3(0.046f, 0.022f, 0.29f), 0.010f, 3), OAKTINT, M * at(x, 0.632f, 0.04f));
  }
}

void swivelChair(K& k, const mat4& M, const vec3& cloth) {
  for (int i = 0; i < 5; i++) {
    const float a = 2 * PIf * float(i) / 5;
    const mat4 A = M * at(0, 0, 0, a);
    k.put(Surf::Plastic, K::block(vec3(0.042f, 0.030f, 0.27f), 0.012f, 2), IRON, A * at(0, 0.098f, 0.15f, 0, 0.09f));
    k.castor(A * at(0, 0, 0.275f, 0.7f * float(i)), 0.028f);
  }
  k.put(Surf::Steel, K::tube({{0, 0.09f, 0}, {0, 0.40f, 0}}, 0.021f, 14), CHROME, M);
  k.put(Surf::Plastic, K::block(vec3(0.20f, 0.05f, 0.24f), 0.018f, 3), IRON, M * at(0, 0.405f, 0));
  k.put(Surf::Cloth, K::block(vec3(0.48f, 0.08f, 0.47f), 0.036f, 5), cloth, M * at(0, 0.465f, 0.01f));
  k.put(Surf::Plastic, K::tube(K::bend({{0, 0.41f, -0.10f}, {0, 0.43f, -0.28f}, {0, 0.80f, -0.30f}}, 0.09f), 0.016f, 10), IRON, M);
  k.put(Surf::Cloth, K::block(vec3(0.43f, 0.50f, 0.065f), 0.031f, 5), cloth, M * at(0, 0.80f, -0.245f, 0, -0.10f));
  for (float s : {-1.f, 1.f}) {
    k.put(Surf::Plastic, K::tube(K::bend({{s * 0.20f, 0.42f, 0}, {s * 0.285f, 0.43f, 0}, {s * 0.285f, 0.655f, 0}}, 0.04f), 0.013f, 10), IRON, M);
    k.put(Surf::Plastic, K::block(vec3(0.070f, 0.026f, 0.25f), 0.012f, 3), IRON, M * at(s * 0.285f, 0.665f, 0.02f));
  }
}

void roundTable(K& k, const mat4& M, float r, float h) {
  k.put(Surf::Oak, K::plate(K::roundRect(2 * r, 2 * r, r * 0.998f, 14), 0.026f, 0.009f), OAKTINT, M * at(0, h - 0.013f, 0, 0, PIf / 2));
  k.put(Surf::Satin, K::lathe({{0.095f, h - 0.034f}, {0.095f, h - 0.027f}, {0.0f, h - 0.027f}}, 24), IRON, M);
  k.put(Surf::Satin, K::lathe({{0, 0}, {r * 0.62f, 0}, {r * 0.64f, 0.004f}, {r * 0.62f, 0.010f}, {0.05f, 0.018f}, {0.028f, 0.030f}, {0.022f, 0.06f}, {0.022f, h - 0.07f}, {0.034f, h - 0.034f}}, 32), IRON, M);
}

void computer(K& k, const mat4& M, const vec4& screen) {
  const mat4 S = M * at(0, 0.335f, -0.06f, 0, -0.07f);
  k.put(Surf::Plastic, K::plate(K::roundRect(0.56f, 0.34f, 0.012f), 0.022f, 0.006f), IRON, S);
  k.put(Surf::Plastic, K::block(vec3(0.30f, 0.20f, 0.030f), 0.013f, 3), IRON, S * at(0, -0.01f, -0.022f));
  k.picture(Surf::Screen, screen, 0.536f, 0.306f, S * at(0, 0.006f, 0.0125f));
  k.put(Surf::Steel, K::tube(K::bend({{0, 0.33f, -0.095f}, {0, 0.18f, -0.12f}, {0, 0.012f, -0.12f}}, 0.06f), 0.017f, 12), CHROME * 0.7f, M);
  k.put(Surf::Steel, K::plate(K::roundRect(0.23f, 0.17f, 0.03f), 0.008f, 0.003f), CHROME * 0.7f, M * at(0, 0.004f, -0.11f, 0, PIf / 2));
  const mat4 Kb = M * at(-0.03f, 0.009f, 0.17f, 0, 0.05f);
  k.put(Surf::Plastic, K::block(vec3(0.44f, 0.014f, 0.135f), 0.005f, 2), IRON, Kb);
  for (int j = 0; j < 5; j++) for (int i = 0; i < 15; i++) if (j < 4 || i < 3 || i > 10 || i == 5) {
    const bool space = j == 4 && i == 5;
    k.put(Surf::Plastic, K::block(vec3(space ? 0.17f : 0.0235f, 0.006f, 0.0205f), 0.0022f), vec3(0.075f), Kb * at(-0.196f + 0.028f * float(i) + (space ? 0.056f : 0.f), 0.0088f, -0.050f + 0.025f * float(j)));
  }
  k.put(Surf::Plastic, K::block(vec3(0.056f, 0.032f, 0.098f), 0.0155f, 4), IRON * 1.4f, M * at(0.27f, 0.014f, 0.18f, 0.12f));
  k.put(Surf::Plastic, K::tube(K::sag(vec3(0.0f, 0.10f, -0.13f), vec3(-0.22f, 0.012f, -0.20f), 0.05f), 0.003f, 6), IRON, M);
  k.put(Surf::Plastic, K::tube({{0.27f, 0.008f, 0.135f}, {0.25f, 0.004f, 0.06f}, {0.17f, 0.004f, -0.02f}, {0.10f, 0.004f, -0.19f}}, 0.0018f, 6), IRON, M);
}

void telephone(K& k, const mat4& M) {
  k.put(Surf::Plastic, K::block(vec3(0.17f, 0.045f, 0.19f), 0.016f, 3), IRON * 1.3f, M * at(0, 0.026f, 0, 0, 0.12f));
  k.put(Surf::Plastic, K::block(vec3(0.045f, 0.032f, 0.20f), 0.015f, 4), IRON, M * at(-0.052f, 0.064f, 0, 0, 0.12f));
  k.put(Surf::Satin, K::block(vec3(0.075f, 0.004f, 0.036f), 0.001f), vec3(0.22f, 0.30f, 0.26f), M * at(0.034f, 0.0565f, -0.055f, 0, 0.12f));
  for (int j = 0; j < 4; j++) for (int i = 0; i < 3; i++) k.put(Surf::Plastic, K::block(vec3(0.016f, 0.006f, 0.012f), 0.002f), vec3(0.45f), M * at(0.012f + 0.022f * float(i), 0.0525f - 0.0024f * float(j), -0.018f + 0.020f * float(j), 0, 0.12f));
}

void rug(K& k, const mat4& M, float w, float l) {
  // (woven through: thin, its edge rounded over, the short ends fringed)
  Geo g = K::block(vec3(w, 0.012f, l), 0.005f, 2);
  for (size_t i = 0; i < g.pos.size(); i++) g.uv[i] = vec2(g.pos[i].x / w + 0.5f, g.pos[i].z / l + 0.5f);
  k.put(Surf::Rug, std::move(g), vec3(1), M * at(0, 0.0065f, 0));
  const int n = int(w / 0.028f);
  for (float s : {-1.f, 1.f}) for (int i = 0; i < n; i++) {
    const float x = -w / 2 + (float(i) + 0.5f) * w / float(n), j = 0.010f * std::sin(float(i) * 2.7f + s);
    k.put(Surf::Cloth, K::tube({{x, 0.008f, s * (l / 2 - 0.004f)}, {x + j * 0.5f, 0.007f, s * (l / 2 + 0.025f)}, {x + j, 0.004f, s * (l / 2 + 0.052f)}}, 0.0032f, 5), vec3(0.62f, 0.55f, 0.42f), M);
  }
}

} // namespace sl::room_things
