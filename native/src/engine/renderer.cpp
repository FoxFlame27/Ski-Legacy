#include "engine/shadow_shell.h"
#include "engine/own_limbs.h"
#include "engine/renderer.h"
#include "engine/tex_stream.h"
#include "engine/shaders.h"
#include "engine/warm_list.h"
#include "engine/shaders_clouds.h"
#include "core/log.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>

#define STB_EASY_FONT_IMPLEMENTATION
#include <stb_easy_font.h>
#include <cstring>
#include <map>
#include <sstream>
#include <cmath>
#include <glm/gtc/packing.hpp>

namespace sl {

// texture units (every sampler name has its own unit: no two sampler types ever share one)
enum Unit : int { U_BASE = 0, U_MR = 1, U_NORMAL = 2, U_NOISE = 3, U_EMISSIVE = 4, U_SHADOW = 5, U_ENV = 6, U_TRAIL = 7,
                  U_DETAIL = 8, U_SNOW = 9, U_ROCK = 10, U_SKYNOISE = 11, U_DEPTH = 12, U_BLOOM = 13, U_AO = 14, U_GROUND = 15 };

// ---------------------------------------------------------------- camera
void Camera::lookAt(const dvec3& eye, const dvec3& target, const vec3& up) {
  pos = eye;
  vec3 back = glm::normalize(vec3(eye - target));
  vec3 right = glm::normalize(glm::cross(up, back));
  if (!std::isfinite(right.x)) right = vec3(1, 0, 0);
  vec3 u = glm::cross(back, right);
  basis = mat3(right, u, back);
}
mat4 Camera::view() const { return mat4(glm::transpose(basis)); }
mat4 Camera::proj() const { return glm::perspective(glm::radians(fovY), aspect, nearZ, farZ); }

// ---------------------------------------------------------------- instances
std::vector<gfx::VertexAttrib> vertexLayout(const Primitive& p) {
  if (!p.layout.empty()) return p.layout;
  const uint32_t st = p.stride;
  // the packed 28-byte layout (resort.bin's meshes, mesh_kit models)
  if (p.packed)
    return {{0, 0, 3, gfx::AttribType::Float, false, 0, st}, {1, 0, 3, gfx::AttribType::Byte, true, 12, st},
            {2, 0, 2, gfx::AttribType::Float, false, 16, st}, {7, 0, 3, gfx::AttribType::UByte, true, 24, st}};
  std::vector<gfx::VertexAttrib> a = {{0, 0, 3, gfx::AttribType::Float, false, 0, st}, {1, 0, 3, gfx::AttribType::Float, false, 12, st},
                                      {2, 0, 2, gfx::AttribType::Float, false, 24, st}};
  if (p.hasColor) a.push_back({7, 0, 3, gfx::AttribType::Float, false, 32, st});
  return a;
}
void InstanceBatch::init(gfx::Device& d, const Model& m, uint32_t capacity) {
  model_ = &m;
  capacity_ = capacity;
  buf_ = d.createBuffer(gfx::BufferUsage::Vertex, nullptr, sizeof(Inst) * std::min(capacity, 8u), true);   // (upload makes it as big as what comes)
  for (auto& mesh : m.meshes)
    for (auto& p : mesh.primitives) {
      const uint32_t is = sizeof(Inst);
      auto a = vertexLayout(p);
      a.push_back({5, 1, 4, gfx::AttribType::Float, false, 0, is, true});
      a.push_back({6, 1, 4, gfx::AttribType::Float, false, 16, is, true});
      inputs_.push_back(d.createVertexInput(a, {p.vbo, buf_}, p.ibo));
    }
}
void MatrixInstanceBatch::init(gfx::Device& d, const Model& m, uint32_t capacity) {
  model_ = &m;
  capacity_ = std::max(1u, capacity);
  buf_ = d.createBuffer(gfx::BufferUsage::Vertex, nullptr, sizeof(Inst) * std::min(capacity_, 8u), true);
  // (one vertex input per primitive in NODE order, as submitInstances walks them)
  size_t n = 0;
  for (auto& node : m.nodes) if (node.mesh >= 0) n += m.meshes[size_t(node.mesh)].primitives.size();
  inputs_.assign(n, gfx::VertexInput{});
}
gfx::VertexInput MatrixInstanceBatch::input(gfx::Device& d, size_t k, const Primitive& p) const {
  gfx::VertexInput& v = inputs_[k];
  if (!v) {
    const uint32_t is = sizeof(Inst);
    auto a = vertexLayout(p);
    a.push_back({9, 1, 4, gfx::AttribType::Float, false, 0, is, true});
    a.push_back({10, 1, 4, gfx::AttribType::Float, false, 16, is, true});
    a.push_back({11, 1, 4, gfx::AttribType::Float, false, 32, is, true});
    a.push_back({12, 1, 4, gfx::AttribType::Float, false, 48, is, true});
    v = d.createVertexInput(a, {p.vbo, buf_}, p.ibo);
  }
  return v;
}
// (does it matter how near its nearest one stands: for its pictures or for its lighter copies)
static bool byDistance(const Model& m) {
  for (const Material& q : m.materials) if (q.streamed) return true;
  for (const Mesh& e : m.meshes) for (const Primitive& p : e.primitives) if (p.light) return true;
  return false;
}
float MatrixInstanceBatch::nearness(const vec3& o) const {
  if (at_.empty()) return -1;
  float best = 0;
  for (const vec4& a : at_) best = std::max(best, a.w / std::max(0.5f, glm::length(o + vec3(a)) - reach_ * a.w));
  return best;
}
void MatrixInstanceBatch::release(gfx::Device& d) {
  for (gfx::VertexInput v : inputs_) if (v) d.destroy(v);
  if (shell_) d.destroy(shell_);
  if (buf_) d.destroy(buf_);
  inputs_.clear(); buf_ = {}; shell_ = {}; count_ = capacity_ = 0; model_ = nullptr;
}
gfx::VertexInput MatrixInstanceBatch::shellInput(gfx::Device& d, const ShadowShell& s) const {
  if (!shell_ && buf_) {
    const uint32_t is = sizeof(Inst);
    shell_ = d.createVertexInput({{0, 0, 3, gfx::AttribType::Float, false, 0, uint32_t(sizeof(vec3))},
                                  {9, 1, 4, gfx::AttribType::Float, false, 0, is, true}, {10, 1, 4, gfx::AttribType::Float, false, 16, is, true},
                                  {11, 1, 4, gfx::AttribType::Float, false, 32, is, true}}, {s.vbo, buf_}, s.ibo);
  }
  return shell_;
}
void MatrixInstanceBatch::upload(gfx::Device& d, const std::vector<Inst>& inst) {
  count_ = uint32_t(std::min<size_t>(inst.size(), capacity_));
  if (count_) d.replaceBuffer(buf_, inst.data(), count_ * sizeof(Inst));
  at_.clear();
  if (model_ && byDistance(*model_)) {
    reach_ = glm::length(glm::max(glm::abs(model_->bmin), glm::abs(model_->bmax)));
    at_.reserve(count_);
    for (uint32_t i = 0; i < count_; i++) {
      const Inst& q = inst[i];
      const float s2 = std::max({q.r0.x * q.r0.x + q.r1.x * q.r1.x + q.r2.x * q.r2.x, q.r0.y * q.r0.y + q.r1.y * q.r1.y + q.r2.y * q.r2.y, q.r0.z * q.r0.z + q.r1.z * q.r1.z + q.r2.z * q.r2.z});
      at_.push_back(vec4(q.r0.w, q.r1.w, q.r2.w, std::sqrt(s2)));
    }
  }
}
MatrixInstanceBatch::Inst MatrixInstanceBatch::pack(const glm::dmat4& w, const dvec3& o, const vec4& tint) {
  return {vec4(float(w[0][0]), float(w[1][0]), float(w[2][0]), float(w[3][0] - o.x)),
          vec4(float(w[0][1]), float(w[1][1]), float(w[2][1]), float(w[3][1] - o.y)),
          vec4(float(w[0][2]), float(w[1][2]), float(w[2][2]), float(w[3][2] - o.z)), tint};
}
void InstanceBatch::upload(gfx::Device& d, const std::vector<Inst>& inst) {
  count_ = uint32_t(std::min<size_t>(inst.size(), capacity_));
  d.replaceBuffer(buf_, inst.data(), count_ * sizeof(Inst));
}
void ImpostorBatch::init(gfx::Device& d, uint32_t capacity) {
  capacity_ = std::max(1u, capacity);
  const float q[8] = {-1, 0, 1, 0, 1, 1, -1, 1};
  const uint16_t ix[6] = {0, 1, 2, 0, 2, 3};
  quad_ = d.createBuffer(gfx::BufferUsage::Vertex, q, sizeof q);
  idx_ = d.createBuffer(gfx::BufferUsage::Index, ix, sizeof ix);
  buf_ = d.createBuffer(gfx::BufferUsage::Vertex, nullptr, sizeof(Inst) * std::min(capacity_, 8u), true);
  vi_ = d.createVertexInput({{0, 0, 2, gfx::AttribType::Float, false, 0, 8}, {1, 1, 4, gfx::AttribType::Float, false, 0, 32, true},
                             {2, 1, 4, gfx::AttribType::Float, false, 16, 32, true}}, {quad_, buf_}, idx_);
}
void ImpostorBatch::upload(gfx::Device& d, const std::vector<Inst>& inst) {
  count_ = uint32_t(std::min<size_t>(inst.size(), capacity_));
  if (count_) d.replaceBuffer(buf_, inst.data(), count_ * sizeof(Inst));
}

// ---------------------------------------------------------------- set-up
gfx::Program Renderer::build(const char* name, const char* defines, const char* vs, const char* fs, bool lit, const char* extra) {
  char head[640];
  std::snprintf(head, sizeof head, "#version 410 core\n%s\n%s%s%s%s%s#define SL_MAX_LIGHTS %d\n#define SL_FX %d\n#define SL_CASCADES %d\n#define TERRAIN_DETAIL %d\n",
                defines, set_.lowShaders ? "#define SL_LOW 1\n" : "", set_.msaa > 1 ? "#define SL_A2C 1\n" : "", set_.pcss ? "" : "#define SL_NO_PCSS 1\n", snowScan_ ? "#define SL_SCANS 1\n" : "", rockLite_ ? "#define SL_ROCKLITE 1\n" : "", set_.lowShaders ? 8 : 16, set_.fx, std::max(1, nCasc_), set_.terrainDetail);
  std::string h = std::string(head) + shaders::kCommon;
  std::string fsrc = h + (lit ? shaders::kLighting : "") + (extra ? extra : "") + fs;
  gfx::Program p = dev_->createProgram(name, h + vs, fsrc);
  if (p) {
    dev_->useProgram(p);
    dev_->setUniformBlock("Frame", 0);
    dev_->setUniformBlock("Lights", 1); dev_->setUniformBlock("LightCells", 2);
    dev_->setInt("uBase", U_BASE); dev_->setInt("uMR", U_MR); dev_->setInt("uNormalMap", U_NORMAL); dev_->setInt("uNoise", U_NOISE);
    dev_->setInt("uEmissiveMap", U_EMISSIVE); dev_->setInt("uShadowMap", U_SHADOW); dev_->setInt("uEnvMap", U_ENV);
    dev_->setInt("uTrailMap", U_TRAIL); dev_->setInt("uDetail", U_DETAIL); dev_->setInt("uTracks", U_MR); dev_->setInt("uWoods", U_NORMAL); dev_->setInt("uTrees", U_BASE); dev_->setInt("uRaceMap", U_EMISSIVE); dev_->setInt("uSnowTex", U_SNOW); dev_->setInt("uRockTex", U_ROCK);
    dev_->setInt("uSkyNoise", U_SKYNOISE); dev_->setInt("uDepth", U_DEPTH); dev_->setInt("uBloom", U_BLOOM); dev_->setInt("uAO", U_AO);
    dev_->setInt("uHdr", 0); dev_->setInt("uSrc", 0);
    dev_->setInt("uGround", U_GROUND); dev_->setInt("uTrailFine", U_BLOOM);
    dev_->setInt("uShadowRaw", U_GROUND);   // (PCSS, Ultra and up: no program reads both)
  }
  return p;
}

// terrain.js makeNoiseTexture: tileable value-noise fbm (R), its gradient (GB) and a second fbm (A)
void Renderer::makeNoiseTexture() {
  const int S = 256, U = 8;
  auto lattice = [](int seed, int period) {
    std::vector<float> g(size_t(period) * period);
    double x = seed * 9301.0 + 49297.0;
    for (auto& v : g) { x = std::fmod(x * 233280 + 49297, 2147483647.0); v = float(std::fmod(x, 10000.0) / 10000.0); }
    return g;
  };
  auto sample = [](const std::vector<float>& g, int period, double x, double y) {
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    double fx = x - xi, fy = y - yi, ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    auto at = [&](int i, int j) { return g[size_t(((j % period + period) % period) * period + ((i % period + period) % period))]; };
    double a = at(xi, yi), b = at(xi + 1, yi), c = at(xi, yi + 1), d = at(xi + 1, yi + 1);
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
  };
  std::vector<std::vector<float>> A, B;
  for (int o = 0; o < 5; o++) { A.push_back(lattice(1 + o, U << o)); B.push_back(lattice(50 + o, U << o)); }
  auto fbm = [&](const std::vector<std::vector<float>>& c, double x, double y) {
    double s = 0, amp = 0.5, norm = 0;
    for (int o = 0; o < 5; o++) { s += amp * sample(c[size_t(o)], U << o, x * (1 << o), y * (1 << o)); norm += amp; amp *= 0.5; }
    return s / norm;
  };
  std::vector<float> fa(size_t(S) * S);
  std::vector<uint8_t> px(size_t(S) * S * 4);
  for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) {
    double x = double(i) / S * U, y = double(j) / S * U;
    fa[size_t(j) * S + i] = float(fbm(A, x, y));
    px[(size_t(j) * S + i) * 4 + 3] = uint8_t(std::lround(fbm(B, x, y) * 255));
  }
  double k = double(S) / U;
  for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) {
    double dx = (fa[size_t(j) * S + (i + 1) % S] - fa[size_t(j) * S + (i - 1 + S) % S]) * k / 2;
    double dy = (fa[size_t((j + 1) % S) * S + i] - fa[size_t((j - 1 + S) % S) * S + i]) * k / 2;
    size_t o = (size_t(j) * S + i) * 4;
    px[o] = uint8_t(std::lround(fa[size_t(j) * S + i] * 255));
    px[o + 1] = uint8_t(std::lround(std::clamp(0.5 + dx / 6, 0.0, 1.0) * 255));
    px[o + 2] = uint8_t(std::lround(std::clamp(0.5 + dy / 6, 0.0, 1.0) * 255));
  }
  gfx::TextureDesc d;
  d.width = d.height = S;
  d.anisotropy = set_.fx >= 1 ? 16.f : 4.f;   // (the terrain's grain and relief at grazing angles: Balanced and up sharp)
  noise_ = dev_->createTexture(d, px.data());
}

// sky.js makeSkyNoise: tileable value-noise fbm (R, G independent, B ridged) for cirrus, the overcast deck, clouds
void Renderer::makeSkyNoise() {
  const int S = 128, U = 4, OCT = 5;
  auto lattice = [](int seed, int n) {
    std::vector<float> g(size_t(n) * n);
    double x = seed * 7919.0 + 104729.0;
    for (auto& v : g) { x = std::fmod(x * 48271.0, 2147483647.0); v = float(std::fmod(x, 100000.0) / 100000.0); }
    return g;
  };
  auto sample = [](const std::vector<float>& g, int n, double x, double y) {
    int xi = int(std::floor(x)), yi = int(std::floor(y));
    double fx = x - xi, fy = y - yi, ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
    auto at = [&](int i, int j) { return g[size_t(((j % n) + n) % n * n + ((i % n) + n) % n)]; };
    double a = at(xi, yi), b = at(xi + 1, yi), c = at(xi, yi + 1), d = at(xi + 1, yi + 1);
    return a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
  };
  std::vector<std::vector<float>> layers[3];
  const int seeds[3] = {1, 40, 80};
  for (int ch = 0; ch < 3; ch++) for (int o = 0; o < OCT; o++) layers[ch].push_back(lattice(seeds[ch] + o, U << o));
  std::vector<uint8_t> px(size_t(S) * S * 4);
  for (int j = 0; j < S; j++) for (int i = 0; i < S; i++) {
    double x = double(i) / S * U, y = double(j) / S * U;
    size_t o4 = (size_t(j) * S + i) * 4;
    for (int ch = 0; ch < 3; ch++) {
      double s = 0, amp = 0.5, norm = 0;
      for (int o = 0; o < OCT; o++) {
        double v = sample(layers[ch][size_t(o)], U << o, x * (1 << o), y * (1 << o));
        if (ch == 2) v = 1 - std::fabs(v * 2 - 1);
        s += amp * v; norm += amp; amp *= 0.5;
      }
      px[o4 + size_t(ch)] = uint8_t(std::lround(s / norm * 255));
    }
    px[o4 + 3] = 255;
  }
  gfx::TextureDesc d;
  d.width = d.height = S;
  d.anisotropy = 4;
  skyNoise_ = dev_->createTexture(d, px.data());
}

// meshylook.js makeDetailTexture: tileable grain (RG slope, B roughness variation)
void Renderer::makeDetailTexture() {
  const int N = 256;
  uint32_t seed = 0x9e3779b9u;
  auto rnd = [&]() {
    seed += 0x6d2b79f5u;
    uint32_t t = (seed ^ (seed >> 15)) * (1u | seed);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return double((t ^ (t >> 14))) / 4294967296.0;
  };
  auto octave = [&](std::vector<double>& out, int period, double amp) {
    std::vector<double> lat(size_t(period) * period);
    for (auto& v : lat) v = rnd();
    double cell = double(N) / period;
    for (int y = 0; y < N; y++) {
      double fy = y / cell; int y0 = int(std::floor(fy)); double ty = fy - y0, sy = ty * ty * (3 - 2 * ty);
      size_t r0 = size_t(y0 % period) * period, r1 = size_t((y0 + 1) % period) * period;
      for (int x = 0; x < N; x++) {
        double fx = x / cell; int x0 = int(std::floor(fx)); double tx = fx - x0, sx = tx * tx * (3 - 2 * tx);
        size_t c0 = size_t(x0 % period), c1 = size_t((x0 + 1) % period);
        double a = lat[r0 + c0] + (lat[r0 + c1] - lat[r0 + c0]) * sx;
        double b = lat[r1 + c0] + (lat[r1 + c1] - lat[r1 + c0]) * sx;
        out[size_t(y) * N + x] += (a + (b - a) * sy) * amp;
      }
    }
  };
  std::vector<double> h(size_t(N) * N, 0), r(size_t(N) * N, 0);
  octave(h, 4, 0.35); octave(h, 16, 0.3); octave(h, 64, 0.22); octave(h, 128, 0.13);
  octave(r, 8, 0.5); octave(r, 32, 0.3); octave(r, 128, 0.2);
  std::vector<double> gx(size_t(N) * N), gy(size_t(N) * N);
  double rms = 0, rMin = 1e9, rMax = -1e9;
  for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
    size_t i = size_t(y) * N + x;
    gx[i] = h[size_t(y) * N + (x + 1) % N] - h[size_t(y) * N + (x + N - 1) % N];
    gy[i] = h[size_t((y + 1) % N) * N + x] - h[size_t((y + N - 1) % N) * N + x];
    rms += gx[i] * gx[i] + gy[i] * gy[i];
    rMin = std::min(rMin, r[i]); rMax = std::max(rMax, r[i]);
  }
  double k = 0.35 / std::sqrt(rms / (2.0 * N * N) + 1e-12);
  std::vector<uint8_t> d(size_t(N) * N * 4);
  for (size_t i = 0; i < size_t(N) * N; i++) {
    d[i * 4] = uint8_t(std::lround(std::clamp(0.5 + 0.5 * gx[i] * k, 0.0, 1.0) * 255));
    d[i * 4 + 1] = uint8_t(std::lround(std::clamp(0.5 + 0.5 * gy[i] * k, 0.0, 1.0) * 255));
    d[i * 4 + 2] = uint8_t(std::lround((r[i] - rMin) / std::max(1e-9, rMax - rMin) * 255));
    d[i * 4 + 3] = 255;
  }
  gfx::TextureDesc td;
  td.width = td.height = N;
  td.anisotropy = 16;
  detail_ = dev_->createTexture(td, d.data());
}

// The runs' surface (shaders_terrain.h uTracks): what a day's skiers leave on groomed snow. A 32 m tile, x down the
// run: pairs of thin grooves swinging from edge to edge (deeper and wider where the turn is loaded, light as the skis
// change), a few straight ones and some that cross the run, skidded turns that scrape a broad, combed band, and worn
// patches where the corduroy is gone. RG the slope, B the groove, A the scraped snow.
void Renderer::bakeTracks() {
  const int S = set_.detailTex >= 2048 ? 2048 : 1024;
  const float px = 32.f / float(S);
  std::vector<float> H(size_t(S) * size_t(S), 0.f), G(H.size(), 0.f), A(H.size(), 0.f);
  uint32_t seed = 20261;
  auto rnd = [&] { seed = seed * 1664525u + 1013904223u; return float(seed >> 8) / 16777216.f; };
  auto at = [&](int x, int y) { return size_t((y % S + S) % S) * size_t(S) + size_t((x % S + S) % S); };
  // one stamp of a groove: across it (nx, ny), its half width and depth (m), how much it scrapes
  auto stamp = [&](float x, float y, float w, float depth, float scrape, float wS) {
    const float reach = std::max(w * 2.6f, wS) / px + 1;
    const int R = int(std::ceil(reach)), cx = int(std::floor(x / px)), cy = int(std::floor(y / px));
    for (int j = -R; j <= R; j++)
      for (int i = -R; i <= R; i++) {
        const float dx = (float(cx + i) + 0.5f) * px - x, dy = (float(cy + j) + 0.5f) * px - y, d = std::sqrt(dx * dx + dy * dy);
        const size_t k = at(cx + i, cy + j);
        const float g = std::exp(-(d * d) / (w * w)), b = std::exp(-((d - w * 1.9f) * (d - w * 1.9f)) / (w * w * 0.36f));
        H[k] = std::min(H[k], -depth * g) + 0.f;
        if (b > 0.05f && g < 0.2f) H[k] = std::max(H[k], depth * 0.38f * b);
        G[k] = std::max(G[k], g * std::min(1.f, depth / 0.03f));
        if (scrape > 0 && d < wS) A[k] = std::max(A[k], scrape * (1 - d / wS));
      }
  };
  const int N = 54;
  for (int n = 0; n < N; n++) {
    const float kind = rnd();
    const int turns = kind < 0.16f ? 0 : 1 + int(rnd() * 3.2f), wind = kind > 0.86f ? (rnd() < 0.5f ? 1 : -1) : 0;
    const float amp = turns ? (1.0f + 3.6f * rnd()) / (0.6f + 0.4f * float(turns)) : 0.4f * rnd(), ph = rnd() * 6.2832f, ph2 = rnd() * 6.2832f, v0 = rnd() * 32.f;
    const float gap = 0.17f + 0.26f * rnd(), depth = 0.007f + 0.022f * rnd() * rnd(), w = 0.030f + 0.022f * rnd();
    const bool skid = turns > 0 && rnd() < 0.42f;
    // (a track that comes in or runs out: faded over part of the tile)
    const float cut0 = rnd() * 32.f, cutL = rnd() < 0.6f ? 6.f + 14.f * rnd() : 0.f;
    const float k = 6.2832f * float(turns) / 32.f, k2 = 6.2832f / 32.f;
    for (float u = 0; u < 32.f; u += px * 1.1f) {
      const float s = std::sin(u * k + ph), v = v0 + amp * s + 0.7f * std::sin(u * k2 + ph2) + u * float(wind);
      const float dv = amp * k * std::cos(u * k + ph) + 0.7f * k2 * std::cos(u * k2 + ph2) + float(wind), il = 1.f / std::sqrt(1 + dv * dv);
      float load = turns ? 0.25f + 0.75f * std::fabs(s) : 0.6f;
      if (cutL > 0) { float d = std::fmod(u - cut0 + 64.f, 32.f); if (d < cutL) load *= std::max(0.f, std::max(1 - d / 2.f, 1 - (cutL - d) / 2.f)); }
      if (load < 0.04f) continue;
      for (int e = -1; e <= 1; e += 2) {
        const float x = u - dv * il * gap * 0.5f * float(e), y = v + il * gap * 0.5f * float(e);
        // (the outer ski of the turn carries the load)
        const float side = turns ? 0.72f + 0.28f * float(e) * (s > 0 ? 1.f : -1.f) : 0.8f;
        stamp(x, y, w * (0.8f + 0.5f * load), depth * load * side, 0, 0);
      }
      if (skid && load > 0.62f) stamp(u + (rnd() - 0.5f) * 0.1f, v + (s > 0 ? 0.22f : -0.22f) + (rnd() - 0.5f) * 0.5f, 0.018f + 0.02f * rnd(), 0.006f * rnd(), 0.8f * (load - 0.62f) / 0.38f, 0.55f);
    }
  }
  // the worn patches: lumps of loose snow pushed about
  for (int n = 0; n < 34; n++) {
    const float x = rnd() * 32, y = rnd() * 32, rx = 0.8f + 2.6f * rnd(), ry = 0.4f + 1.1f * rnd();
    for (int m = 0; m < 46; m++) {
      const float a = rnd() * 6.2832f, r = std::sqrt(rnd()), X = x + std::cos(a) * r * rx, Y = y + std::sin(a) * r * ry, q = 0.05f + 0.10f * rnd(), h = (rnd() - 0.35f) * 0.018f;
      const int R = int(q * 2 / px) + 1, cx = int(X / px), cy = int(Y / px);
      for (int j = -R; j <= R; j++) for (int i = -R; i <= R; i++) {
        const float dx = float(i) * px, dy = float(j) * px * 1.5f, g = std::exp(-(dx * dx + dy * dy) / (q * q));
        const size_t c = at(cx + i, cy + j);
        H[c] += h * g; A[c] = std::max(A[c], 0.75f * g * (1 - r * 0.5f));
      }
    }
  }
  std::vector<uint8_t> d(H.size() * 4);
  auto u8 = [](float v) { return uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); };
  for (int y = 0; y < S; y++)
    for (int x = 0; x < S; x++) {
      const size_t k = at(x, y);
      const float sx = (H[at(x + 1, y)] - H[at(x - 1, y)]) / (2 * px), sy = (H[at(x, y + 1)] - H[at(x, y - 1)]) / (2 * px);
      d[k * 4] = u8(0.5f + 0.5f * sx); d[k * 4 + 1] = u8(0.5f + 0.5f * sy); d[k * 4 + 2] = u8(G[k]); d[k * 4 + 3] = u8(A[k]);
    }
  gfx::TextureDesc td;
  td.width = td.height = S;
  td.anisotropy = float(dev_->info().maxAnisotropy);
  tracksTex_ = dev_->createTexture(td, d.data());
}

// the 2048 px snow / rock detail maps, baked on the GPU once (periodic noise, mip-mapped, maximum anisotropy)
void Renderer::bakeTextures() {
  bakeTracks();
  if (woodsScan.w > 1 && woodsScan.px.size() >= size_t(woodsScan.w) * size_t(woodsScan.h) * 4) {   // (the far woods: public/textures/ground/woods.webp)
    gfx::TextureDesc wt; wt.width = woodsScan.w; wt.height = woodsScan.h; wt.anisotropy = std::min(8.f, float(dev_->info().maxAnisotropy));
    woodsTex_ = dev_->createTexture(wt, woodsScan.px.data());
    woodsScan = Surface{};
  }
  if (treesScan.w > 1 && treesScan.px.size() >= size_t(treesScan.w) * size_t(treesScan.h) * 4) {   // (the far forest's trees: far_trees.webp)
    gfx::TextureDesc tt; tt.width = treesScan.w; tt.height = treesScan.h; tt.format = gfx::TexFormat::SRGBA8; tt.wrap = gfx::Wrap::Clamp; tt.anisotropy = 1;
    treesTex_ = dev_->createTexture(tt, treesScan.px.data());
    treesScan = Surface{};
  }
  int S = set_.detailTex;
  if (S <= 0) {
    snowTex_ = rockTex_ = flatN_;
    if (rockLite_) {
      gfx::TextureDesc rt; rt.width = cliffScan.w; rt.height = cliffScan.h; rt.anisotropy = std::min(4.f, float(dev_->info().maxAnisotropy));
      rockTex_ = dev_->createTexture(rt, cliffScan.px.data());
      cliffScan = Surface{};
    }
    return;
  }
  auto bake = [&](const char* name, const char* fs, gfx::RenderTarget& rt, gfx::Texture& tex) {
    gfx::Program p = build(name, "", shaders::kFullscreenVS, fs, false, shaders::kBakeCommon);
    if (!p) { tex = flatN_; return; }
    rt = dev_->createRenderTarget(S, S, true, gfx::TexFormat::RGBA8, false, gfx::TexFormat::Depth24);
    dev_->bindRenderTarget(rt, S, S);
    gfx::PipelineState ps;
    ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
    dev_->setPipeline(ps);
    dev_->useProgram(p);
    dev_->setFloat("uSize", float(S));
    dev_->draw(emptyVi_, 3);
    tex = dev_->renderTargetColor(rt);
    dev_->generateMipmaps(tex);
    dev_->setSampling(tex, gfx::Filter::Trilinear, gfx::Wrap::Repeat, float(dev_->info().maxAnisotropy));
    dev_->destroy(p);
  };
  auto scan = [&](Surface& s, gfx::Texture& tex) {
    if (s.w < 2 || s.h < 2 || s.px.size() < size_t(s.w) * size_t(s.h) * 4) return false;
    while (s.w > S && s.w % 2 == 0 && s.h % 2 == 0) {   // (the preset's size)
      std::vector<uint8_t> o(size_t(s.w / 2) * size_t(s.h / 2) * 4);
      for (int y = 0; y < s.h / 2; y++)
        for (int x = 0; x < s.w / 2; x++)
          for (int c = 0; c < 4; c++) {
            auto p = [&](int i, int j) { return int(s.px[(size_t(y * 2 + j) * size_t(s.w) + size_t(x * 2 + i)) * 4 + size_t(c)]); };
            o[(size_t(y) * size_t(s.w / 2) + size_t(x)) * 4 + size_t(c)] = uint8_t((p(0, 0) + p(1, 0) + p(0, 1) + p(1, 1) + 2) / 4);
          }
      s.px.swap(o); s.w /= 2; s.h /= 2;
    }
    gfx::TextureDesc td;
    td.width = s.w; td.height = s.h;
    td.anisotropy = float(dev_->info().maxAnisotropy);
    tex = dev_->createTexture(td, s.px.data());
    s = Surface{};
    return true;
  };
  if (!snowScan_ || !scan(snowScan, snowTex_)) bake("bake_snow", shaders::kBakeSnowFS, snowRT_, snowTex_);
  if (!snowScan_ || !scan(cliffScan, rockTex_)) bake("bake_rock", shaders::kBakeRockFS, rockRT_, rockTex_);
  dev_->bindRenderTarget({}, w_, h_);
}

bool Renderer::init(gfx::Device& dev, const RenderSettings& s) {
  dev_ = &dev;
  set_ = s;
  snowScan_ = set_.detailTex > 0 && snowScan.w > 1 && cliffScan.w > 1;   // (both or none: the ground shader samples them differently)
  rockLite_ = set_.detailTex <= 0 && cliffScan.w > 1 && cliffScan.px.size() >= size_t(cliffScan.w) * size_t(cliffScan.h) * 4;
  // (dev: SKI_LEGACY_GFX=noao,noshafts,noclouds,nomsaa,nofxaa,nobloom,notrails,nodetail,cascades=N,fx=N switches the
  // look's parts off for profiling / comparisons)
  if (const char* g = std::getenv("SKI_LEGACY_GFX")) {
    std::string o = g;
    auto has = [&](const char* k) { return o.find(k) != std::string::npos; };
    if (has("noao")) set_.ao = 0;
    if (has("noshafts")) set_.shafts = false;
    if (has("nomsaa")) set_.msaa = 1;
    oldUp_ = has("oldup");
    if (has("nofxaa")) { set_.fxaa = false; set_.sharpen = 0; }
    else if (has("fxaa")) set_.fxaa = true;
    if (has("notrails")) set_.trailSize = 0;
    if (has("nodetail")) set_.detailTex = 0;
    if (has("noclouds")) noClouds_ = true;
    if (has("nomist")) noMist_ = true;
    if (has("noroomao")) dbgNoRoomAo_ = true;
    if (has("aoview")) dbgAoView_ = true;
    if (auto p = o.find("res="); p != std::string::npos) std::sscanf(o.c_str() + p + 4, "%dx%d", &dbgW_, &dbgH_);
    if (has("nograin")) dbgNoGrain_ = true;
    if (has("noplank")) dbgNoPlank_ = true;
    if (has("noprez")) prez_ = false;
    if (has("nopcss")) set_.pcss = false;
    else if (has("pcss")) set_.pcss = true;
    if (has("nopine")) dbgNoPine_ = true;
    if (has("nosolid")) dbgNoSolid_ = true;
    // (dev: SKI_LEGACY_GFX=ab=A+B: every other 20 frames variant B (tdbg defines for the terrain, nosolid, tlast), its
    // main pass timed apart as "main pass B": A/B timings in one run, whatever else the machine is doing)
    if (auto p = o.find("ab="); p != std::string::npos) {
      std::string t = o.substr(p + 3, o.find(',', p) == std::string::npos ? std::string::npos : o.find(',', p) - p - 3), tok;
      std::istringstream is(t);
      abOn_ = true;
      while (std::getline(is, tok, '+')) {
        if (tok == "nosolid") abNoSolid_ = true;
        else if (tok == "tlast") abTlast_ = true;
        else if (tok.rfind("aniso", 0) == 0) abAniso_ = std::atoi(tok.c_str() + 5);
        else if (!tok.empty()) abDefs_ += "#define TDBG_" + tok + " 1\n";
      }
    }
    if (has("terrainfirst")) terrainLast_ = false;
    else if (has("terrainlast")) terrainLast_ = true;
    if (auto p = o.find("tdbg="); p != std::string::npos) {   // (dev: terrain shader parts off, tdbg=A+B -> #define TDBG_A)
      std::string t = o.substr(p + 5, o.find(',', p) == std::string::npos ? std::string::npos : o.find(',', p) - p - 5), tok;
      std::istringstream is(t);
      while (std::getline(is, tok, '+')) if (!tok.empty()) dbgTerrainDefs_ += "#define TDBG_" + tok + " 1\n";
    }
    if (auto p = o.find("mdbg="); p != std::string::npos) dbgMeshDefs_ = "#define SL_MDBG " + o.substr(p + 5, 1) + "\n";   // (dev: what the houses' light is made of)
    if (has("nobloom")) bloomOn = false;
    if (auto p = o.find("cascades="); p != std::string::npos) set_.cascades = std::atoi(o.c_str() + p + 9);
    if (auto p = o.find("fx="); p != std::string::npos) set_.fx = std::atoi(o.c_str() + p + 3);
  }
  set_.cascades = std::clamp(set_.cascades, 1, 4);
  nCasc_ = set_.cascades;
  set_.msaa = std::clamp(set_.msaa, 1, std::max(1, dev.info().maxSamples));
  set_.fx = std::clamp(set_.fx, 0, 4);
  if (set_.lowShaders) { set_.ao = 0; set_.shafts = false; }
  set_.maxLights = std::clamp(set_.maxLights, 0, 16);
  emptyVi_ = dev.createVertexInput({}, {}, {});
  mesh_ = build("mesh", "", shaders::kMeshVS, shaders::kMeshFS, true);
  meshSkin_ = build("mesh_skinned", "#define SKINNED 1", shaders::kMeshVS, shaders::kMeshFS, true);
  meshInst_ = build("mesh_instanced", "#define INSTANCED 1", shaders::kMeshVS, shaders::kMeshFS, true);
  // (the forests: the pine shading alone, only its varyings; SKI_LEGACY_GFX=nopine for A/B runs)
  if (!dbgNoPine_) meshPine_ = build("mesh_pine", "#define INSTANCED 1\n#define SL_PINE 1", shaders::kMeshVS, shaders::kMeshFS, true);
  if (!meshPine_) meshPine_ = meshInst_;
  // (the opaque materials of the props and buildings: the same shading without the discards the LOD fades, the fans'
  // fades, a window view's clip box and the alpha test need; a shader that may discard turns the GPU's hidden-surface
  // removal off for everything it draws)
  if (prez_) {
    meshOpq_ = build("mesh_opaque", "#define SL_PREZ 1", shaders::kMeshVS, shaders::kMeshFS, true);
    meshInstMOpq_ = build("mesh_instmat_opaque", ("#define INSTMAT 1\n#define SL_PREZ 1\n" + dbgMeshDefs_).c_str(), shaders::kMeshVS, shaders::kMeshFS, true);
  }
  if (prez_) {
    meshInstEq_ = build("mesh_pine_eq", "#define INSTANCED 1\n#define SL_PINE 1\n#define SL_PREZ 1", shaders::kMeshVS, shaders::kMeshFS, true);
    preInst_ = build("prepass_pine", "#define INSTANCED 1\n#define SL_PINE 1", shaders::kMeshVS, shaders::kPrepassFS, false);
    if (!meshInstEq_ || !preInst_) prez_ = false;
  }
  meshInstM_ = build("mesh_instmat", "#define INSTMAT 1", shaders::kMeshVS, shaders::kMeshFS, true);
  meshHouse_ = build("mesh_house", "#define INSTMAT 1", shaders::kMeshVS, shaders::kHouseFS, true);   // (the houses' windows)
  depthInstM_ = build("depth_instmat", "#define INSTMAT 1", shaders::kMeshVS, shaders::kDepthFS, false);
  // (what is solid all over casts by its places alone: nothing to look up, nothing that could be left out)
  depthSolid_ = build("depth_solid", "", shaders::kDepthSolidVS, shaders::kDepthSolidFS, false);
  depthSolidM_ = build("depth_solid_instmat", "#define INSTMAT 1", shaders::kDepthSolidVS, shaders::kDepthSolidFS, false);
  depthPineOpq_ = build("depth_pine_solid", "#define INSTANCED 1\n#define SL_PINE 1", shaders::kMeshVS, shaders::kDepthSolidFS, false);
  terrain_ = build("terrain", dbgTerrainDefs_.c_str(), shaders::kTerrainVS, shaders::kTerrainFS, true);
  if (abOn_ && !abDefs_.empty()) terrainB_ = build("terrain_b", (dbgTerrainDefs_ + abDefs_).c_str(), shaders::kTerrainVS, shaders::kTerrainFS, true);
  depthMesh_ = build("depth_mesh", "", shaders::kMeshVS, shaders::kDepthFS, false);
  depthSkin_ = build("depth_skinned", "#define SKINNED 1", shaders::kMeshVS, shaders::kDepthFS, false);
  pineHurt_ = build("mesh_pine_hurt", "#define INSTANCED 1\n#define SL_PINE 1\n#define SL_HURT 1", shaders::kMeshVS, shaders::kMeshFS, true, shaders::kHurtFS);
  depthHurt_ = build("depth_pine_hurt", "#define INSTANCED 1\n#define SL_HURT 1", shaders::kMeshVS, shaders::kDepthFS, false, shaders::kHurtFS);
  depthInst_ = build("depth_instanced", "#define INSTANCED 1", shaders::kMeshVS, shaders::kDepthFS, false);
  depthTerrain_ = build("depth_terrain", "", shaders::kTerrainVS, shaders::kDepthTerrainFS, false);
  sky_ = build("sky", "", shaders::kFullscreenVS, shaders::kSkyFS, true, shaders::kSkyCommon);
  env_p_ = build("env", "", shaders::kFullscreenVS, shaders::kEnvFS, false);
  hud_ = build("hud", "", shaders::kHudVS, shaders::kHudFS, false);
  bloomDown_ = build("bloom_down", "", shaders::kFullscreenVS, shaders::kBloomDownFS, false);
  bloomUp_ = build("bloom_up", "", shaders::kFullscreenVS, shaders::kBloomUpFS, false);
  ao_ = build("gtao", "", shaders::kFullscreenVS, shaders::kAoFS, false, shaders::kDepthCommon);
  aoBlur_ = build("gtao_blur", "", shaders::kFullscreenVS, shaders::kAoBlurFS, false);
  final_ = build("final", "", shaders::kFullscreenVS, shaders::kFinalFS, false);
  fxaa_ = build("fxaa", "", shaders::kFullscreenVS, shaders::kFxaaFS, false);
  upscale_ = build("upscale", "", shaders::kFullscreenVS, shaders::kUpscaleFS, false);
  crisp_ = build("crisp", "", shaders::kFullscreenVS, shaders::kCrispFS, false);
  stamp_ = build("trail_stamp", "", shaders::kStampVS, shaders::kStampFS, false);
  trailFade_ = build("trail_fade", "", shaders::kFullscreenVS, shaders::kTrailFadeFS, false);
  particle_ = build("particles", "", shaders::kParticleVS, shaders::kParticleFS, true);
  impostor_ = build("impostors", "", shaders::kImpostorVS, shaders::kImpostorFS, true);
  snow_ = build("snowfall", "", shaders::kSnowVS, shaders::kSnowFS, false);
  if (!noClouds_) {   // atmosphere.js's cloud scenery (every preset: the cards are capped by quality.clouds)
    cardP_ = build("cloud_cards", "", shaders::kCloudCardVS, shaders::kCloudCardFS, true, shaders::kCloudTerrain);
    deckP_ = build("cloud_deck", "", shaders::kCloudDeckVS, shaders::kCloudDeckFS, true, shaders::kCloudTerrain);
    if (!cardP_ || !deckP_) noClouds_ = true;
  }
  glare_ = set_.fx >= 2 ? build("sun_glare", "", shaders::kGlareVS, shaders::kGlareFS, false) : gfx::Program{};
  if (set_.fx >= 1 && !set_.lowShaders && !noMist_) {
    mist_ = build("mist", "#define SL_NO_PCSS 1", shaders::kFullscreenVS, shaders::kMistFS, true);   // (its unit 15 is the ground map)
  }
  mistUp_ = build("mist_up", "", shaders::kFullscreenVS, shaders::kMistUpFS, false);
  mistBlur_ = build("mist_blur", "", shaders::kFullscreenVS, shaders::kMistBlurFS, false);
  plume_ = build("snow_plume", "#define SL_NO_PCSS 1", shaders::kFullscreenVS, shaders::kPlumeFS, true);
  if (!mistUp_ || !mistBlur_) mist_ = plume_ = {};
  if (plume_ && !volNoise_) {
    const int N = 256;
    std::vector<uint8_t> v(size_t(N) * N * 2), px(size_t(N) * N * 4);
    uint32_t x = 0x2545F491u;
    for (auto& b : v) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; b = uint8_t(x >> 11); }
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
      const size_t o = (size_t(j) * N + size_t(i)), m = (size_t((j + 17) % N) * N + size_t((i + 37) % N));
      px[o * 4] = v[o * 2]; px[o * 4 + 1] = v[m * 2]; px[o * 4 + 2] = v[o * 2 + 1]; px[o * 4 + 3] = v[m * 2 + 1];
    }
    gfx::TextureDesc d;
    d.width = d.height = N; d.filter = gfx::Filter::Linear; d.mipmaps = false; d.anisotropy = 1;
    volNoise_ = dev_->createTexture(d, px.data());
  }
  {   // sunglare.js makeRays: 8 long primaries, 8 short secondaries, 16 fine streaks, jittered
    const float LEN[3][2] = {{0.12f, 0.2f}, {0.06f, 0.1f}, {0.08f, 0.18f}}, WID[3][2] = {{0.016f, 0.024f}, {0.013f, 0.018f}, {0.0045f, 0.0065f}};
    const float INT[3][2] = {{1.4f, 2.0f}, {1.0f, 1.3f}, {0.35f, 0.55f}};
    const int TIER[4] = {0, 2, 1, 2};
    double seed = 11;
    auto rnd = [&]() { seed = std::fmod(seed * 16807, 2147483647.0); return float(seed / 2147483647.0); };
    const float SP = float(2 * PI / 32);
    for (int i = 0; i < 32; i++) {
      int t = TIER[i % 4];
      float a = 0.3f + i * SP + (rnd() - 0.5f) * SP * 0.5f;
      float len = LEN[t][0] + rnd() * (LEN[t][1] - LEN[t][0]), wid = WID[t][0] + rnd() * (WID[t][1] - WID[t][0]);
      rays_[i] = vec4(std::cos(a), std::sin(a), len, wid);
      rayI_[i] = INT[t][0] + rnd() * (INT[t][1] - INT[t][0]);
    }
  }
  if (!depthSolid_ || !depthSolidM_ || !depthPineOpq_) return false;
  if (!mesh_ || !meshSkin_ || !meshInst_ || !meshInstM_ || !depthInstM_ || !terrain_ || !depthMesh_ || !depthSkin_ || !depthInst_ ||
      !depthTerrain_ || !sky_ || !env_p_ || !hud_ || !bloomDown_ || !bloomUp_ || !ao_ || !aoBlur_ || !final_ || !fxaa_ || !upscale_ || !crisp_ || !stamp_ ||
      !trailFade_ || !particle_ || !impostor_) return false;
  lightsUbo_ = dev.createBuffer(gfx::BufferUsage::Uniform, nullptr, 16 + 384 * 16, true);
  cellsUbo_ = dev.createBuffer(gfx::BufferUsage::Uniform, nullptr, 1024 * 16, true);
  frameUbo_ = dev.createBuffer(gfx::BufferUsage::Uniform, nullptr, 4096, true);
  for (auto& b : shadowUbo_) b = dev.createBuffer(gfx::BufferUsage::Uniform, nullptr, 4096, true);
  hudVbo_ = dev.createBuffer(gfx::BufferUsage::Vertex, nullptr, 1 << 16, true);
  hudVi_ = dev.createVertexInput({{0, 0, 2, gfx::AttribType::Float, false, 0, 24}, {1, 0, 4, gfx::AttribType::Float, false, 8, 24}}, {hudVbo_}, {});
  // the shadow atlas: cascades in a 2 x 2 (or 2 x 1) grid
  int cols = nCasc_ > 1 ? 2 : 1, rows = nCasc_ > 2 ? 2 : 1;
  int S = std::min(set_.shadowSize, dev.info().maxTextureSize / cols);
  set_.shadowSize = S;
  atlasW_ = S * cols; atlasH_ = S * rows;
  shadow_ = dev.createRenderTarget(atlasW_, atlasH_, false, gfx::TexFormat::RGBA8, true, gfx::TexFormat::Depth24, true);
  for (int c = 0; c < 4; c++) casc_[c].rect = vec4(float(c % cols) / cols, float(c / cols) / rows, 1.f / cols, 1.f / rows);
  uint8_t w[16] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255};
  uint8_t fl[16] = {128, 128, 255, 255, 128, 128, 255, 255, 128, 128, 255, 255, 128, 128, 255, 255}, bk[16] = {0};
  // (the stand-ins sample like the models' own maps: one sampler state, fewer shader variants on software GL)
  gfx::TextureDesc td; td.width = td.height = 2; td.mipmaps = true; td.filter = gfx::Filter::Trilinear; td.anisotropy = 8;
  white_ = dev.createTexture(td, w);
  flatN_ = dev.createTexture(td, fl);
  blackTex_ = dev.createTexture(td, bk);
  makeNoiseTexture();
  makeSkyNoise();
  makeDetailTexture();
  bakeTextures();
  bakeClouds();
  // the environment map (equirectangular, mips = roughness)
  int E = std::max(32, set_.envSize);
  env_ = dev.createRenderTarget(E, E / 2, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
  envRoom_ = dev.createRenderTarget(E, E / 2, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);   // (an interior's own: frame())
  // the trail map
  if (set_.trailSize > 0) {
    trail_ = dev.createRenderTarget(set_.trailSize, set_.trailSize, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
    dev.setSampling(dev.renderTargetColor(trail_), gfx::Filter::Linear, gfx::Wrap::Repeat, 1);
    dev.bindRenderTarget(trail_, set_.trailSize, set_.trailSize);
    dev.clear(0, 0, 0, 0, true, false);
    const float q[8] = {-1, -1, 1, -1, 1, 1, -1, 1};
    const uint16_t ix[6] = {0, 1, 2, 0, 2, 3};
    stampQuad_ = dev.createBuffer(gfx::BufferUsage::Vertex, q, sizeof q);
    stampIdx_ = dev.createBuffer(gfx::BufferUsage::Index, ix, sizeof ix);
    stampVbo_ = dev.createBuffer(gfx::BufferUsage::Vertex, nullptr, 48 * 1024, true);
    stampVi_ = dev.createVertexInput({{0, 0, 2, gfx::AttribType::Float, false, 0, 8}, {1, 1, 4, gfx::AttribType::Float, false, 0, 48, true},
                                      {2, 1, 4, gfx::AttribType::Float, false, 16, 48, true}, {3, 1, 4, gfx::AttribType::Float, false, 32, 48, true}},
                                     {stampQuad_, stampVbo_}, stampIdx_);
  } else trail_ = {};
  if (trail_ && !set_.lowShaders && set_.trailSize >= 1024) {
    fineN_ = set_.trailSize >= 2048 ? 1536 : 1024; fineRange_ = set_.trailSize >= 2048 ? 16 : 12;
    fine_ = dev.createRenderTarget(fineN_, fineN_, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
    dev.bindRenderTarget(fine_, fineN_, fineN_);
    dev.clear(0, 0, 0, 0, true, false);
    dev.generateMipmaps(dev.renderTargetColor(fine_));
    dev.setSampling(dev.renderTargetColor(fine_), gfx::Filter::Trilinear, gfx::Wrap::Clamp, 4);
  }
  {
    const float q[8] = {-1, -1, 1, -1, 1, 1, -1, 1};
    const uint16_t ix[6] = {0, 1, 2, 0, 2, 3};
    if (!stampQuad_) { stampQuad_ = dev.createBuffer(gfx::BufferUsage::Vertex, q, sizeof q); stampIdx_ = dev.createBuffer(gfx::BufferUsage::Index, ix, sizeof ix); }
    partVbo_ = dev.createBuffer(gfx::BufferUsage::Vertex, nullptr, 48 * 4096, true);
    if (snow_) {   // the flakes' seeds (quality.js flakes: 2500 .. 26000 by preset)
      // (quality.js flakes / crystals: super 2500 / 0, performance 18000 / 160, balanced 16000 / 320, high and up 26000 / 520)
      snowN_ = set_.lowShaders ? 6000 : set_.fx >= 2 ? 17000 : set_.fx >= 1 ? 14000 : 11000;   // (Dec 31 2026, the user: "a lot less": 14000 .. 46000 before)
      crystalN_ = set_.lowShaders ? 0 : set_.fx >= 2 ? 110 : set_.fx >= 1 ? 80 : 50;
      std::vector<float> seeds(size_t(snowN_) * 4);
      uint32_t st = 0x2545F491u;
      auto rnd = [&]() { st ^= st << 13; st ^= st >> 17; st ^= st << 5; return float(st & 0xffffff) / float(0x1000000); };
      for (int i = 0; i < snowN_; i++) { seeds[size_t(i) * 4] = rnd(); seeds[size_t(i) * 4 + 1] = rnd(); seeds[size_t(i) * 4 + 2] = rnd(); seeds[size_t(i) * 4 + 3] = (float(i) + 0.5f) / float(snowN_); }
      snowSeeds_ = dev.createBuffer(gfx::BufferUsage::Vertex, seeds.data(), seeds.size() * sizeof(float));
      snowVi_ = dev.createVertexInput({{0, 0, 2, gfx::AttribType::Float, false, 0, 8}, {1, 1, 4, gfx::AttribType::Float, false, 0, 16, true}}, {stampQuad_, snowSeeds_}, stampIdx_);
    }
    partVi_ = dev.createVertexInput({{0, 0, 2, gfx::AttribType::Float, false, 0, 8}, {1, 1, 4, gfx::AttribType::Float, false, 0, 48, true},
                                     {2, 1, 4, gfx::AttribType::Float, false, 16, 48, true}, {3, 1, 4, gfx::AttribType::Float, false, 32, 48, true}},
                                    {stampQuad_, partVbo_}, stampIdx_);
  }
  SL_INFO("renderer: fx %d, %d shadow cascade(s) of %d px (atlas %dx%d) to %.0f m, MSAA %dx, AO %d, shafts %s, %s, detail maps %d px, trail map %d px over %.0f m",
          set_.fx, nCasc_, S, atlasW_, atlasH_, double(set_.shadowRange), set_.msaa, set_.ao, set_.shafts ? "on" : "off",
          set_.toneMap == 2 ? "PBR Neutral, long shoulder" : set_.toneMap == 1 ? "PBR Neutral" : "ACES", set_.detailTex, set_.trailSize, double(set_.trailRange));
  return true;
}

// The 3D's buffers are made once, for the largest size it may take here (topScale); a smaller picture is drawn into a
// part of them. (Until Dec 31 2026 every change of the 3D's resolution threw all of them away and made new ones, the
// multisampled one of over a hundred megabytes among them: the picture stood still each time.)
void Renderer::resize(int w, int h) {
  w = std::max(1, w); h = std::max(1, h);
  const float top = std::clamp(std::max(set_.renderScale, topScale_), 0.1f, 2.f);
  int tw = std::max(1, int(std::ceil(double(w) * top - 1e-3))), th = std::max(1, int(std::ceil(double(h) * top - 1e-3)));
  if (dbgW_ > 0 && dbgH_ > 0) { tw = int(std::ceil(float(dbgW_) * top)); th = int(std::ceil(float(dbgH_) * top)); }
  const bool screen = !ldr_ || w != w_ || h != h_;
  w_ = w; h_ = h;
  if (!hdr_ || tw != tw_ || th != th_ || screen) {
    frameDrawn_ = false;
    for (gfx::RenderTarget* t : {&hdr_, &msaa_, &depthCopy_, &small_, &mistRT_, &mistRT2_, &aoRaw_, &aoTex_}) if (*t) { dev_->destroy(*t); *t = {}; }
    for (auto& t : bloom_) dev_->destroy(t);
    bloom_.clear(); bloomFull_.clear();
    tw_ = tw; th_ = th;
    hdr_ = dev_->createRenderTarget(tw_, th_, true, gfx::TexFormat::RGBA16F, true, gfx::TexFormat::Depth24);
    depthCopy_ = dev_->createRenderTarget(tw_, th_, false, gfx::TexFormat::RGBA8, true, gfx::TexFormat::Depth24);
    dev_->setSampling(dev_->renderTargetDepth(depthCopy_), gfx::Filter::Nearest, gfx::Wrap::Clamp, 1);
    // (post.js msaaFor: the 8x presets fall back to 4x past ~6 MP: the extra samples cost a lot there for little)
    const int samples = set_.msaa > 4 && double(tw_) * th_ > 6.2e6 ? 4 : set_.msaa;
    if (samples > 1) msaa_ = dev_->createRenderTargetMS(tw_, th_, samples, gfx::TexFormat::RGBA16F, gfx::TexFormat::Depth24);
    if (screen) {
      if (ldr_) dev_->destroy(ldr_);
      ldr_ = dev_->createRenderTarget(w_, h_, true, gfx::TexFormat::RGBA8, false, gfx::TexFormat::Depth24);
    }
    // the bloom chain from half resolution down to ~8 px
    int bw = std::max(1, tw_ / 2), bh = std::max(1, th_ / 2);
    for (int i = 0; i < 7 && bw >= 8 && bh >= 8; i++) {
      bloom_.push_back(dev_->createRenderTarget(bw, bh, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24));
      bloomFull_.push_back({bw, bh});
      bw /= 2; bh /= 2;
    }
    if (mist_ || plume_) {
      mtw_ = std::max(1, tw_ / 2); mth_ = std::max(1, th_ / 2);
      mistRT_ = dev_->createRenderTarget(mtw_, mth_, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
      mistRT2_ = dev_->createRenderTarget(mtw_, mth_, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
      dev_->setSampling(dev_->renderTargetColor(mistRT_), gfx::Filter::Nearest, gfx::Wrap::Clamp, 1);
      dev_->setSampling(dev_->renderTargetColor(mistRT2_), gfx::Filter::Nearest, gfx::Wrap::Clamp, 1);
    }
  }
  fitPart();
  ensureAo();
}

// the part of the buffers this frame's 3D fills
void Renderer::fitPart() {
  int rw = std::max(1, int(float(w_) * set_.renderScale)), rh = std::max(1, int(float(h_) * set_.renderScale));
  if (dbgW_ > 0 && dbgH_ > 0) { rw = int(float(dbgW_) * set_.renderScale); rh = int(float(dbgH_) * set_.renderScale); }
  rw = std::min(rw, tw_); rh = std::min(rh, th_);
  if (rw != rw_ || rh != rh_) frameDrawn_ = false;   // (a held picture was of the other size)
  rw_ = rw; rh_ = rh;
  // (tone-mapped at the 3D's own size, before it is brought up to the screen's; made the first time it is needed)
  if ((rw_ < w_ || rh_ < h_) && !small_) small_ = dev_->createRenderTarget(tw_, th_, true, gfx::TexFormat::RGBA8, false, gfx::TexFormat::Depth24);
  mw_ = std::max(1, rw_ / 2); mh_ = std::max(1, rh_ / 2);
  bloomSize_.clear();
  int bw = std::max(1, rw_ / 2), bh = std::max(1, rh_ / 2);
  for (size_t i = 0; i < bloom_.size(); i++) { bloomSize_.push_back({bw, bh}); bw = std::max(1, bw / 2); bh = std::max(1, bh / 2); }
  const float k = set_.ao >= 2 ? 1.f : 0.5f;
  aw_ = std::max(1, int(float(rw_) * k)); ah_ = std::max(1, int(float(rh_) * k));
}

void Renderer::ensureAo() {
  if (aoRaw_ || !hdr_) return;
  if (set_.ao > 0 || set_.shafts || aoLevel() > 0) {
    const float k = set_.ao >= 2 ? 1.f : 0.5f;
    atw_ = std::max(1, int(float(tw_) * k)); ath_ = std::max(1, int(float(th_) * k));
    aoRaw_ = dev_->createRenderTarget(atw_, ath_, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
    aoTex_ = dev_->createRenderTarget(atw_, ath_, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
    dev_->setSampling(dev_->renderTargetColor(aoRaw_), gfx::Filter::Nearest, gfx::Wrap::Clamp, 1);
  }
}

// (a buffer of W x H of which w x h are in use: xy what a place 0..1 in the picture is multiplied by, zw its last texel)
static vec4 partOf(int w, int h, int W, int H) {
  return vec4(float(w) / float(W), float(h) / float(H), (float(w) - 0.5f) / float(W), (float(h) - 0.5f) / float(H));
}

// the frame's lights: up to 128 of those in view, the strongest near the camera first, and the grid that says which of them
// reach a place (shaders.h slLamps): a surface goes through the few lamps round it, however many stand in the village
void Renderer::uploadLights() {
  struct Cand { float score; const PointLight* l; };
  std::vector<Cand> c;
  c.reserve(lights_.size());
  for (const PointLight& l : lights_) {
    float d = float(glm::length(l.pos - cam_.pos));
    if (d > l.range + 400) continue;
    dvec3 e(l.range);
    if (!visible(l.pos - e, l.pos + e)) continue;
    float lum = l.color.x * 0.3f + l.color.y * 0.6f + l.color.z * 0.1f;
    c.push_back({l.first * lum * l.range / (d + l.range * 0.5f + 1), &l});
  }
  std::sort(c.begin(), c.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });
  const int n = std::min<int>(int(c.size()), 128);
  std::vector<vec4> buf(1 + size_t(n) * 3, vec4(0));
  buf[0] = vec4(float(n), 0, 0, 0);
  for (int i = 0; i < n; i++) {
    const PointLight& l = *c[size_t(i)].l;
    buf[size_t(1 + i * 3)] = vec4(vec3(l.pos - cam_.pos), l.range);
    buf[size_t(2 + i * 3)] = vec4(l.color, l.cosOuter);
    buf[size_t(3 + i * 3)] = vec4(glm::normalize(l.dir + vec3(0, 1e-6f, 0)), l.cosInner);
  }
  dev_->updateBuffer(lightsUbo_, buf.data(), buf.size() * sizeof(vec4));
  lightsUsed_ = n;
  if (n == 0) return;
  constexpr int N = 32;
  constexpr float A = 110.f;
  const size_t most = size_t(std::clamp(set_.maxLights, 1, 16));
  struct Near { float e; uint8_t i; };
  static std::vector<Near> cell;       // (16 a cell, the strongest there first)
  static std::vector<uint8_t> held;
  cell.resize(size_t(N * N * 16)); held.assign(size_t(N * N), 0);
  auto at = [](float x) { return std::clamp(int(x / (std::fabs(x) + A) * 16.f + 16.f), 0, N - 1); };
  auto edge = [](int k) { const float g = std::clamp((float(k) - 16.f) / 16.f, -0.999f, 0.999f); return g * A / (1.f - std::fabs(g)); };   // (where cell k begins)
  for (int i = 0; i < n; i++) {
    const PointLight& l = *c[size_t(i)].l;
    const vec3 p(l.pos - cam_.pos);
    const float lum = l.color.x * 0.3f + l.color.y * 0.6f + l.color.z * 0.1f, r2 = l.range * l.range;
    const int x0 = at(p.x - l.range), x1 = at(p.x + l.range), z0 = at(p.z - l.range), z1 = at(p.z + l.range);
    for (int z = z0; z <= z1; z++) for (int x = x0; x <= x1; x++) {
      const float dx = std::max({edge(x) - p.x, p.x - edge(x + 1), 0.f}), dz = std::max({edge(z) - p.z, p.z - edge(z + 1), 0.f}), d2 = dx * dx + dz * dz;
      if (d2 >= r2) continue;
      const float win = 1.f - d2 * d2 / (r2 * r2), e = l.first * lum * win * win / (d2 + 9.f);
      Near* q = &cell[size_t((z * N + x) * 16)];
      uint8_t& h = held[size_t(z * N + x)];
      size_t k = h;
      if (k == most) { if (e <= q[k - 1].e) continue; k--; } else h++;
      for (; k > 0 && q[k - 1].e < e; k--) q[k] = q[k - 1];
      q[k] = {e, uint8_t(i)};
    }
  }
  std::vector<uint8_t> grid(size_t(N * N * 16), 255);
  for (size_t k = 0; k < held.size(); k++) for (size_t j = 0; j < held[k]; j++) grid[k * 16 + j] = cell[k * 16 + j].i;
  dev_->updateBuffer(cellsUbo_, grid.data(), grid.size());
}

// ---------------------------------------------------------------- the sky model (sky.js Environment.update)
struct FrameBlock {
  mat4 viewProj, view, proj, shadowMat[4];
  vec4 cascadeEnd, cascadeTexel, cascadeRect[4];
  vec4 camPos, camFwd, sunDir, sunColor, hemiSky, hemiGround, fogColor, fogParams;
  vec4 skyZenith, skyMid, skyHorizon, skyGlow, skyHalo, skyHaloBroad, skyDisc, skyBelt, moonGlow, skyWisp, moonDir, trueSun;
  vec4 sh[9];
  vec4 misc, misc2, trail, screen, envGround, cloud;
  vec4 clipA, clipB;
  mat4 portalVP;
  vec4 portalEye;
  mat4 mirrorVP;
  vec4 mirrorEye;
  vec4 misc3;
  vec4 mouth[4], cave;
};

namespace {
const double KEYS[7] = {-0.35, -0.16, -0.05, 0.02, 0.10, 0.24, 0.45};
const vec3 HALO[7] = {{0, 0, 0}, {0, 0, 0}, {0.5f, 0.12f, 0.03f}, {3.0f, 1.0f, 0.25f}, {2.6f, 1.6f, 0.7f}, {1.2f, 1.6f, 2.4f}, {0.15f, 1.3f, 5.2f}};
const vec3 DISC[7] = {{1, 0.3f, 0.1f}, {1, 0.3f, 0.1f}, {1, 0.32f, 0.1f}, {1.0f, 0.42f, 0.14f}, {1.0f, 0.7f, 0.42f}, {1.0f, 0.9f, 0.76f}, {1.0f, 0.97f, 0.93f}};
const vec3 AMB[7] = {{0.10f, 0.14f, 0.28f}, {0.18f, 0.22f, 0.45f}, {0.42f, 0.36f, 0.62f}, {0.52f, 0.48f, 0.78f}, {0.46f, 0.56f, 0.92f}, {0.40f, 0.58f, 1.0f}, {0.38f, 0.58f, 1.0f}};
const float ENVI[7] = {0.6f, 0.8f, 0.9f, 0.95f, 1.0f, 1.0f, 1.0f};
const float ROOM_ENV = 0.35f;   // (an interior: how much of its light comes as the room's own reflection: frame())
const vec3 OVER_HOR{0.700f, 0.820f, 0.990f}, WARM_TINT{1.25f, 0.95f, 0.78f};
double sstep(double a, double b, double x) { double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); }
float lum(const vec3& c) { return c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f; }
vec3 desat(const vec3& c, float s) { float l = lum(c); return vec3(l) + (c - vec3(l)) * s; }
float fsat(float x) { return std::clamp(x, 0.f, 1.f); }
float fsmooth(float a, float b, float x) { float t = fsat((x - a) / (b - a)); return t * t * (3 - 2 * t); }
// (native) the sky as a light source. sky.js lit the world with the palette's own colours (desaturated to 70 %), but
// the palette is graded for display: in linear light the cobalt zenith is ~7x bluer than red (the IBL's zenith
// (0.23, 0.60, 1.66)), so as the only light in the shade it turned shaded snow saturated blue, dark wood navy, and
// ACES skewed the rest toward purple. A clear sky lights like ~11000 K daylight: the palette's brightness with a
// light, unsaturated blue (luminance 1), toward a near-neutral grey under an overcast; the sun / glow keep their hue.
const vec3 SKY_LIGHT{0.86f, 1.015f, 1.266f}, SKY_LIGHT_HOR{0.92f, 1.01f, 1.12f}, OVERCAST_LIGHT{0.97f, 1.0f, 1.05f};
vec3 skyLight(const vec3& c, const vec3& tint, float overcast) { return glm::mix(tint, OVERCAST_LIGHT, overcast) * lum(c); }
} // namespace

void Renderer::computeSky(const Lighting& L, FrameBlock& fb) {
  vec3 sun = glm::length(L.trueSun) > 0.5f ? glm::normalize(L.trueSun) : glm::normalize(L.sunDir);
  double h = sun.y;
  int i = 0;
  while (i < 5 && h > KEYS[i + 1]) i++;
  float f = float(sstep(KEYS[i], KEYS[i + 1], h));
  auto pal = [&](const vec3* a) { return glm::mix(a[i], a[i + 1], f); };
  float overcast = std::clamp(L.overcast, 0.f, 1.f), clearSky = 1 - overcast;
  float dayF = float(sstep(-0.08, 0.12, h)), nightF = float(1 - sstep(-0.18, 0.02, h));
  float lightLevel = float(0.035 + (1 - 0.035) * sstep(-0.2, 0.3, h));
  float warmO = float(sstep(-0.12, 0.02, h) * (1 - sstep(0.05, 0.3, h)));
  vec3 grey = glm::mix(vec3(1), WARM_TINT, warmO * 0.6f) * (lightLevel * (1 - 0.18f * L.snow));
  float dusk = float(sstep(-0.12, 0.0, h) * (1 - sstep(0.04, 0.25, h)));
  float discVis = float(sstep(-0.03, 0.02, h)) * clearSky * clearSky * clearSky;
  float sunVisible = float(sstep(-0.02, 0.03, h)) * std::pow(clearSky, 1.5f) * (1 - std::min(1.f, L.mist + L.frost * 0.3f) * 0.6f);
  bool useMoon = glm::dot(glm::normalize(L.sunDir), sun) < 0.999f;
  float keyI = L.sunIntensity * L.ambientScale;
  float sc = L.interior ? 0.f : 1.f;
  fb.skyZenith = vec4(L.zenith, dusk * clearSky);
  fb.skyMid = vec4(L.mid, 16.f + (4.5f - 16.f) * overcast);
  fb.skyHorizon = vec4(L.horizon, clearSky * clearSky * (1 - nightF) * 0.9f);
  fb.skyGlow = vec4(L.glow, overcast);
  fb.skyHalo = vec4(pal(HALO) * (clearSky * clearSky), set_.fx >= 2 ? clearSky * float(sstep(0.1, 0.0, h) * (1 - sstep(-0.06, -0.16, h))) : 0.f);
  fb.skyHaloBroad = vec4(OVER_HOR * grey * (0.45f * overcast * float(sstep(-0.02, 0.1, h))), set_.fx >= 2 ? clearSky * float(sstep(0.02, 0.25, h)) : 0.f);
  fb.skyDisc = vec4(pal(DISC) * (float(30 + 40 * sstep(0.0, 0.3, h)) * discVis), 1.f);
  fb.skyBelt = vec4(vec3(1.0f, 0.6f, 0.66f) * (lum(L.horizon) * 0.45f), nightF * (1 - overcast));
  vec3 md = glm::length(L.moonDir) > 0.5f ? glm::normalize(L.moonDir) : vec3(0, -1, 0);
  fb.moonGlow = vec4(vec3(0.05f, 0.075f, 0.13f) * (nightF * (1 - overcast * 0.85f) * float(sstep(-0.1, 0.15, md.y))), nightF * (1 - overcast * 0.9f));
  const float cover = 0.f;   // (the native ray-marched cumulus layer and its shadows: replaced by atmosphere.js's clouds)
  fb.skyWisp = vec4(glm::mix(L.horizon, L.glow, 0.35f) * 0.55f + vec3(0.35f * dayF), cover * sc);
  fb.moonDir = vec4(md, nightF);
  fb.trueSun = vec4(sun, dayF * sunVisible);
  // the key light and the ambient: three's HemisphereLight + the IBL (envI) as sky.js sets them
  vec3 hemiC = skyLight(glm::mix(pal(AMB), vec3(0.62f, 0.68f, 0.78f) * (0.15f + 0.85f * dayF), overcast * 0.7f), SKY_LIGHT, overcast);
  vec3 hemiG = glm::mix(hemiC, vec3(0.75f, 0.78f, 0.85f), 0.5f) * 0.6f;
  {   // atmosphere.js updateCloudLight: the clouds' key light (sun or moon), sky ambient (saturated blue on clear days,
      // grey under overcast) and the snow's bounce
    const float over = std::max(L.snow, L.cloud * 0.85f), k = 0.07f + (1 - 0.07f) * dayF;
    const vec3 hc = glm::mix(pal(AMB), vec3(0.62f, 0.68f, 0.78f) * (0.15f + 0.85f * dayF), overcast * 0.7f);
    cSun_ = L.sunColor * (L.sunIntensity * 0.46f);
    cSky_ = glm::mix(vec3(hc.x * hc.x * 1.35f, hc.y * hc.y * 1.45f, hc.z * hc.z * 1.6f) * k, vec3(0.95f, 1.0f, 1.08f) * (k * 0.9f), over * 0.7f);
    cGnd_ = vec3(0.05f, 0.07f, 0.11f) * (k * (1 + 2 * over));
  }
  float hemiI = (0.04f + 0.08f * dayF) * (1 + 1.6f * overcast) * L.ambientScale;
  float envI = (ENVI[i] + (ENVI[i + 1] - ENVI[i]) * f) * (1 + 0.12f * overcast) * L.ambientScale * sc;
  if (L.interior) {
    // (a room has no sky to reflect: its own walls and lamps make the reflections, three's RoomEnvironment that the web
    // rooms set at environmentIntensity ~0.2; without it bare metal and gloss went black: the till, the rails, brass.
    // The hemisphere gives up what the room's reflection adds to the diffuse light, so the room is as bright as before)
    const float give = L.roomEnv > 0 ? 0.f : ROOM_ENV * 0.8f;
    envI = L.roomEnv > 0 ? 1.f : ROOM_ENV;
    fb.hemiSky = vec4(L.sky * float(PI) * (1 - give), envI);
    fb.hemiGround = vec4(L.ground * float(PI) * (1 - give), 1);
  } else {
    fb.hemiSky = vec4(hemiC * hemiI, envI);
    fb.hemiGround = vec4(hemiG * hemiI, std::max(0.05f, sunVisible));
  }
  vec3 key = L.sunColor * keyI;
  envZenith_ = skyLight(glm::mix(L.zenith, L.mid, 0.8f), SKY_LIGHT, overcast) * 1.8f;
  envHorizon_ = skyLight(glm::mix(L.horizon, L.mid, 0.3f), SKY_LIGHT_HOR, overcast) * 0.35f;
  // the ground below: sunlit snow (albedo ~0.85, most of the ground round you) and the sky it reflects. sky.js took
  // 30-40 % of it: the walls, eaves and cars in the shade then saw mostly blue sky; the bright warm-white bounce off
  // the snowfield is what keeps shaded facades neutral in a real snowy valley (the same on every preset)
  float bounce = keyI * std::max(glm::normalize(L.sunDir).y, 0.f) * 0.85f / float(PI);
  vec3 envGround = L.sunColor * (bounce * 0.75f) + envZenith_ * 0.25f;
  envSun_ = useMoon ? vec3(0) : L.sunColor * (keyI * 0.05f);
  envGlow_ = set_.fx >= 1 ? L.glow * (clearSky * (0.08f + 0.45f * dusk) * dayF) : vec3(0);
  if (L.interior) {   // (the room's reflection, envRoom_: the warm walls round you, lighter at the lamps' and windows' height, the floor below)
    roomEnvZ_ = L.sky * 0.85f;
    roomEnvH_ = L.sky * 1.15f + L.sunColor * (keyI * 0.03f);
    envGround = L.ground * 0.9f;
    if (L.roomEnv > 0) {   // (RoomEnvironment: its light panels overhead and at the sides, the grey floor below)
      roomEnvZ_ = vec3(1.25f * L.roomEnv); roomEnvH_ = vec3(L.roomEnv); envGround = vec3(0.6f * L.roomEnv);
    }
  }
  fb.envGround = vec4(envGround, L.mist);
  sunCol_ = key;
  {
    float low = 1.f - float(sstep(0.1, 0.5, h));
    glareCore_ = L.interior ? vec3(0) : pal(DISC) * (sunVisible * (0.45f + 0.55f * low) * float(sstep(-0.02, 0.03, h)));
  }
  // irradiance of the environment as L2 spherical harmonics (the same function the env map draws)
  vec4 sh[9];
  for (auto& s : sh) s = vec4(0);
  if (envI > 0) {
    const int NU = 32, NV = 16;
    double wsum = 0;
    for (int v = 0; v < NV; v++) {
      double th = (v + 0.5) / NV * PI, st = std::sin(th);
      for (int u = 0; u < NU; u++) {
        double ph = (u + 0.5) / NU * 2 * PI;
        vec3 d(float(st * std::sin(ph)), float(std::cos(th)), float(-st * std::cos(ph)));
        float e = d.y;
        vec3 col = L.interior ? glm::mix(roomEnvH_, roomEnvZ_, fsmooth(0.f, 0.65f, e)) : glm::mix(envHorizon_, envZenith_, fsmooth(0.f, 0.65f, e));
        vec2 dh = glm::normalize(vec2(d.x, d.z) + vec2(1e-6f)), shd = glm::normalize(vec2(sun.x, sun.z) + vec2(1e-6f));
        float az = glm::dot(dh, shd) * 0.5f + 0.5f;
        col += envGlow_ * (az * az * az) * std::exp(-std::max(e, 0.f) * 6.f);
        col = glm::mix(col, envGround, fsmooth(0.03f, -0.2f, e));
        float c = std::max(glm::dot(d, sun), 0.f);
        col += envSun_ * (c * c * c * 0.35f + std::pow(c, 24.f) * 0.8f);
        float w = float(st);
        wsum += w;
        float Y[9] = {0.282095f, 0.488603f * d.y, 0.488603f * d.z, 0.488603f * d.x, 1.092548f * d.x * d.y, 1.092548f * d.y * d.z,
                      0.315392f * (3 * d.z * d.z - 1), 1.092548f * d.x * d.z, 0.546274f * (d.x * d.x - d.y * d.y)};
        for (int k = 0; k < 9; k++) sh[k] += vec4(col * (Y[k] * w), 0);
      }
    }
    float norm = float(4 * PI / wsum);
    // (RoomEnvironment's grey studio: in the web room it shows mostly as the sheen on the floor and the varnish at a
    // glance, little as diffuse light: the dark corners stay dark)
    if (L.interior && L.roomEnv > 0) norm *= 0.35f;
    for (int k = 0; k < 9; k++) fb.sh[k] = sh[k] * norm;
  } else for (int k = 0; k < 9; k++) fb.sh[k] = vec4(0);
}

// ---------------------------------------------------------------- shadows: cascades fitted to the view
void Renderer::fitCascades(const dvec3& focus) {
  vec3 ld = glm::normalize(light_.sunDir);
  vec3 upv = std::fabs(ld.y) > 0.99f ? vec3(0, 0, 1) : vec3(0, 1, 0);
  vec3 lx = glm::normalize(glm::cross(upv, ld)), ly = glm::cross(ld, lx);
  shadeDir_ = -ld; shadeFwd_ = cam_.forward();
  shadeK_ = 1.f / std::max(0.08f, ld.y - 0.35f * std::sqrt(std::max(0.f, 1.f - ld.y * ld.y)));   // (the ground may fall away under the shadow: a 35 % slope)
  int S = set_.shadowSize;
  // night: the moon's shadows only matter close by (sky.js halves the frustum)
  float range = set_.shadowRange * (1.f - 0.4f * light_.night);
  auto place = [&](Cascade& c, const dvec3& centerW, double R) {
    double texel = 2 * R / S;
    double fx = glm::dot(dvec3(lx), centerW), fy = glm::dot(dvec3(ly), centerW), fz = glm::dot(dvec3(ld), centerW);
    fx = std::floor(fx / texel) * texel; fy = std::floor(fy / texel) * texel;
    dvec3 cw = dvec3(lx) * fx + dvec3(ly) * fy + dvec3(ld) * fz;
    vec3 center = vec3(cw - cam_.pos);
    float back = float(R) + 2500.f;
    mat4 lview = glm::lookAt(center + ld * back, center, upv);
    mat4 lproj = glm::ortho(float(-R), float(R), float(-R), float(R), 0.5f, back + float(R) + 300.f);
    c.view = lview;
    c.viewProj = lproj * lview;
    c.radius = float(R);
    c.texel = float(texel);
  };
  if (nCasc_ == 1) {
    place(casc_[0], focus, range);
    casc_[0].end = range * 1.15f;
    return;
  }
  float tx = std::tan(glm::radians(cam_.fovY) * 0.5f) * cam_.aspect, ty = std::tan(glm::radians(cam_.fovY) * 0.5f);
  float k2 = tx * tx + ty * ty;
  float n = cam_.nearZ, lambda = 0.82f;
  float prev = n;
  vec3 fwd = cam_.forward();
  for (int c = 0; c < nCasc_; c++) {
    float t = float(c + 1) / nCasc_;
    float fLog = n * std::pow(range / n, t), fLin = n + (range - n) * t;
    float fEnd = lambda * fLog + (1 - lambda) * fLin;
    if (c == 0) fEnd = std::max(fEnd, inPortal_ ? 32.f : 9.f);   // (a window's view draws this one only: the street in front of the glass, or its shadows came and went as you walked)
    else if (inPortal_) fEnd = std::max(fEnd, casc_[c - 1].end * 1.1f);
    float nn = prev, ff = fEnd;
    float cd = std::min(ff, (ff + nn) * (1 + k2) * 0.5f);
    float R = std::sqrt((ff - cd) * (ff - cd) + ff * ff * k2);
    R = std::ceil(R * 4.f) / 4.f;   // (a stable size: the texel grid never changes while turning)
    place(casc_[c], cam_.pos + dvec3(fwd) * double(cd), R);
    casc_[c].end = fEnd;
    prev = fEnd * 0.9f;
  }
}

bool Renderer::inCascade(const Item& it, int c) const {
  if (it.cascade >= 0) return c == it.cascade;
  if (it.cascade == -2) return true;   // (a building: into every cascade, see Resort::submit)
  if (it.sphere.w < 0) {
    if (it.kind == Item::Kind::Instanced) return c <= 1;
    if (it.kind == Item::Kind::InstMat) return c == 0 || (c == 1 && nCasc_ >= 3);
    return true;
  }
  // far cascades skip the small casters (sub-texel there anyway)
  if (c >= 1 && it.kind != Item::Kind::Terrain && it.sphere.w < casc_[c].radius * 0.012f) return false;
  vec3 l = vec3(casc_[c].view * vec4(vec3(it.sphere), 1));
  float r = casc_[c].radius + it.sphere.w;
  return std::fabs(l.x) <= r && std::fabs(l.y) <= r;
}

// ---------------------------------------------------------------- frame
// the portal's targets in place of the frame's (and back): its HDR picture (portal_, kept between pictures), depth copy
// and mist at portalScale of the 3D resolution; every pass of scenePasses then simply works at that size
void Renderer::swapPortalTargets() {
  std::swap(hdr_, portal_); std::swap(depthCopy_, pDepth_); std::swap(mistRT_, pMist_); std::swap(mistRT2_, pMist2_);
  std::swap(rw_, pw_); std::swap(rh_, ph_); std::swap(mw_, pmw_); std::swap(mh_, pmh_);
  // (a window's buffers are always filled)
  std::swap(tw_, ptw_); std::swap(th_, pth_);
  if (!inPortal_) { tw_ = rw_; th_ = rh_; }
}

void Renderer::swapMirrorSet() {
  std::swap(portal_, mirror_.pic); std::swap(pDepth_, mirror_.depth); std::swap(pMist_, mirror_.mist); std::swap(pMist2_, mirror_.mist2);
  std::swap(pw_, mirror_.w); std::swap(ph_, mirror_.h); std::swap(pBaseW_, mirror_.bw); std::swap(pBaseH_, mirror_.bh);
  std::swap(pmw_, mirror_.mw); std::swap(pmh_, mirror_.mh); std::swap(portalIdle_, mirror_.idle); std::swap(portalScale, mirror_.scale);
}

void Renderer::beginMirror(const vec4& ndc, float scale) {
  if (inPortal_ || inMirror_) return;
  if (mirror_.scale != scale) mirror_.bw = 0;   // (made anew at the other size)
  mirror_.scale = scale;
  swapMirrorSet();
  inMirror_ = true;
  setPortalRect(ndc);
}

void Renderer::freePortal() {
  for (gfx::RenderTarget* t : {&portal_, &pDepth_, &pMist_, &pMist2_}) if (*t) { dev_->destroy(*t); *t = {}; }
  pw_ = ph_ = pBaseW_ = pBaseH_ = pmw_ = pmh_ = 0;
}

void Renderer::beginFrame(const Camera& cam, const Lighting& L, const dvec3& focus) {
  if (portalNext_ && !inPortal_) {
    portalNext_ = false;
    // (made anew only when the 3D's size has moved a good way from what they were made for: it changes while you ride)
    if (!portal_ || pScreenW_ != w_ || pScreenH_ != h_ || rw_ * 10 < pBaseW_ * 8 || rw_ * 10 > pBaseW_ * 13) {
      freePortal();
      pBaseW_ = rw_; pBaseH_ = rh_; pScreenW_ = w_; pScreenH_ = h_;
      const float k = std::clamp(portalScale, 0.25f, 1.6f);
      pw_ = std::max(16, int(std::lround(float(rw_) * k))); ph_ = std::max(16, int(std::lround(float(rh_) * k)));
      portal_ = dev_->createRenderTarget(pw_, ph_, true, gfx::TexFormat::RGBA16F, true, gfx::TexFormat::Depth24);
      dev_->setSampling(dev_->renderTargetColor(portal_), gfx::Filter::Linear, gfx::Wrap::Clamp, 1);   // (between pictures looked up by direction)
      pDepth_ = dev_->createRenderTarget(pw_, ph_, false, gfx::TexFormat::RGBA8, true, gfx::TexFormat::Depth24);
      dev_->setSampling(dev_->renderTargetDepth(pDepth_), gfx::Filter::Nearest, gfx::Wrap::Clamp, 1);
      if (mistRT_) {
        pmw_ = std::max(1, pw_ / 2); pmh_ = std::max(1, ph_ / 2);
        pMist_ = dev_->createRenderTarget(pmw_, pmh_, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
        pMist2_ = dev_->createRenderTarget(pmw_, pmh_, true, gfx::TexFormat::RGBA16F, false, gfx::TexFormat::Depth24);
        dev_->setSampling(dev_->renderTargetColor(pMist_), gfx::Filter::Nearest, gfx::Wrap::Clamp, 1);
        dev_->setSampling(dev_->renderTargetColor(pMist2_), gfx::Filter::Nearest, gfx::Wrap::Clamp, 1);
      }
    }
    swapPortalTargets();
    inPortal_ = true;
  }
  cam_ = cam;
  cam_.aspect = float(w_) / float(h_);
  pxPerRad_ = 0.5f * float(h_) / std::tan(glm::radians(std::clamp(cam.fovY, 1.f, 170.f)) * 0.5f);
  lodTol_ = lodPixels * 2.f * std::tan(glm::radians(std::clamp(cam.fovY, 1.f, 170.f)) * 0.5f) / float(std::max(1, rh_));
  light_ = L;
  items_.clear(); multi_.clear();
  lights_.clear();
  hudVerts_.clear();
  if (stamps_.size() > 60000) stamps_.clear();   // (else kept till a trail pass took them: a held frame draws none)
  particles_.clear();
  plumes_.clear();
  // the clock (clouds, wind, twinkle)
  {
    double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    double dtc = lastClock_ >= 0 ? std::min(0.25, now - lastClock_) : 0.0;
    time_ += dtc;
    // (the trees' wind phase: integrated, so a change of the weather's wind speeds the sway up without a jump; the
    // JS runs it on plain time, a storm here a little faster)
    windPhase_ += dtc * (1.0 + 0.5 * std::clamp(double(L.wind), 0.0, 1.0));
    frameClockDt_ = dtc;
    lastClock_ = now;
  }
  viewProj_ = cam_.proj() * cam_.view();
  mat4 m = glm::transpose(viewProj_);
  if (portalRect_ != vec4(-1, -1, 1, 1)) {   // (a portal: culled to the windows' part of the screen)
    const vec4& q = portalRect_;
    mat4 S(1);
    S[0][0] = 2 / std::max(1e-4f, q.z - q.x); S[3][0] = -(q.z + q.x) / std::max(1e-4f, q.z - q.x);
    S[1][1] = 2 / std::max(1e-4f, q.w - q.y); S[3][1] = -(q.w + q.y) / std::max(1e-4f, q.w - q.y);
    m = glm::transpose(S * viewProj_);
  }
  planes_[0] = m[3] + m[0]; planes_[1] = m[3] - m[0]; planes_[2] = m[3] + m[1];
  planes_[3] = m[3] - m[1]; planes_[4] = m[3] + m[2]; planes_[5] = m[3] - m[2];
  for (vec4& p : planes_) p /= std::max(1e-12f, glm::length(vec3(p)));   // (unit normals: sphereVisible's distances in metres)
  fitCascades(focus);

  FrameBlock fb{};
  fb.viewProj = viewProj_;
  fb.view = cam_.view();
  fb.proj = cam_.proj();
  mat4 bias = glm::translate(mat4(1), vec3(0.5f)) * glm::scale(mat4(1), vec3(0.5f));
  for (int c = 0; c < 4; c++) {
    int cc = std::min(c, nCasc_ - 1);
    const vec4& r = casc_[cc].rect;
    mat4 atlas = glm::translate(mat4(1), vec3(r.x, r.y, 0)) * glm::scale(mat4(1), vec3(r.z, r.w, 1));
    fb.shadowMat[c] = atlas * bias * casc_[cc].viewProj;
    fb.cascadeRect[c] = r;
    fb.cascadeEnd[c] = c < nCasc_ ? casc_[c].end : 0.f;
    fb.cascadeTexel[c] = casc_[cc].texel;
  }
  vec3 ld = glm::normalize(L.sunDir);
  fb.camPos = vec4(vec3(cam_.pos), float(time_));
  fb.camFwd = vec4(cam_.forward(), std::tan(glm::radians(cam_.fovY) * 0.5f));
  fb.sunDir = vec4(ld, (shadowsOn && L.sunIntensity > 0.01f) ? 1.f : 0.f);
  bool moon = glm::length(L.trueSun) > 0.5f && glm::dot(ld, glm::normalize(L.trueSun)) < 0.999f;
  fb.sunColor = vec4(L.sunColor * (L.sunIntensity * L.ambientScale), moon ? 0.f : 1.f);
  // (native) the haze as it lights the far terrain: the palette's fog (the sky below the horizon, graded for display:
  // ~10x bluer than red by day, navy at night) at 40 % of its saturation, so distance reads as a light blue-grey
  // aerial perspective and the night haze as dark grey-blue instead of tinting every far slope saturated blue
  fb.fogColor = vec4(desat(L.fog, 0.4f), 1);
  // (with the valley mist pass the weather's mist lies in the valleys as a sea you can look down on: most of
  // sky.js's uniform mist term (mist^2 x 0.0016 at every altitude: the peaks whited out too) is left to it)
  float fogD = L.fogDensity;
  if (mist_ && !L.interior) fogD = std::max(fogD * 0.25f, fogD - 0.72f * L.mist * L.mist * 0.0016f * (1.f - 0.45f * L.clearAir));
  fb.fogParams = vec4(fogD, L.fogFalloff, 1.0f / float(atlasW_), L.exposure);
  computeSky(L, fb);
  fb.misc = vec4(L.night, L.snowCover, float(set_.fx), L.icy);
  // (a 3D drawn below the screen's size: its pictures' finer mip levels, as they'd be seen at the full size)
  fb.misc3 = vec4(rw_ < w_ ? std::max(-1.f, std::log2(float(rw_) / float(w_))) : 0.f, 0, 0, 0);
  fb.misc2 = vec4(1.f, float(windPhase_), L.snow, set_.trailSize > 0 && !L.interior ? 1.f : 0.f);
  // the trail map's window: its centre moves in steps of 1/16 of the map (the strips it leaves are cleared)
  if (set_.trailSize > 0) {
    double S = set_.trailRange, step = S / 16;
    dvec2 c(std::floor(trailFocus_.x / step + 0.5) * step, std::floor(trailFocus_.z / step + 0.5) * step);
    if (trailCenter_.x > 1e17) trailCenter_ = c;
    fb.trail = vec4(float(trailCenter_.x), float(trailCenter_.y), float(1.0 / S), float(S / set_.trailSize));
  }
  fb.screen = vec4(float(rw_), float(rh_), 1.f / float(rw_), 1.f / float(rh_));
  float wind = 1 + L.wind * 3;
  fb.cloud = vec4(2900.f, 4100.f, 7.f * wind, 2.6f * wind);
  {   // the valley mist: morning / evening haze in the floors every day (atmosphere.js uMist), banks in misty weather
    vec3 ts = glm::length(L.trueSun) > 0.5f ? glm::normalize(L.trueSun) : ld;
    float lowSun = 1.f - fsmooth(0.22f, 0.62f, ts.y);
    float amt = std::min(1.f, 0.1f + lowSun * 0.34f + L.mist * 0.9f) * (1.f - 0.9f * L.clearAir) * (L.interior ? 0.f : 1.f);
    float fair = 1.f - fsmooth(0.3f, 0.7f, L.mist);
    mistDrift_ += dvec2(1.5, 0.6) * (double(1 + L.wind * 3) * 0.0011 * 0.6 * frameClockDt_);
    mistDrift_ -= glm::floor(mistDrift_);
    mistP_ = vec4(amt, 24.f + 40.f * L.mist + 30.f * L.frost, float(mistDrift_.x), float(mistDrift_.y));
    // (fair weather: thin bright wisps low in the far valleys; misty: a sea of mist a few hundred metres deep you can
    // still see ~300 m in — sky.js's own fog thickens the air on top; freezing fog: lower and denser)
    float ceilY = 60.f + 200.f * fsmooth(0.2f, 0.9f, L.mist) - 90.f * L.frost;   // (over the valley floors)
    mistP2_ = vec4(fair, set_.fx >= 3 ? 24.f : set_.fx >= 2 ? 16.f : 11.f, 0.0045f + 0.0075f * fair + 0.004f * L.frost, ceilY);
  }
  // (a portal view: the house you stand in is left out: setClipBox)
  fb.clipA = vec4(vec3(clipC_ - cam_.pos), float(std::cos(clipYaw_)));
  fb.clipB = vec4(clipH_, float(std::sin(clipYaw_)));
  fb.portalVP = portalVP_;
  fb.portalEye = vec4(portalEye_, 0);
  fb.mirrorVP = mirrorVP_;
  fb.mirrorEye = vec4(mirrorEye_, 0);
  for (int i = 0; i < 4; i++) fb.mouth[i] = vec4(0);
  for (int i = 0; i < std::min(2, int(caves_.size())); i++) {
    fb.mouth[i * 2] = vec4(vec3(caves_[size_t(i)].p - cam_.pos), caves_[size_t(i)].half);
    fb.mouth[i * 2 + 1] = vec4(caves_[size_t(i)].out, (caveIn_ ? 2.f : 1.f) + (caves_[size_t(i)].low ? 0.25f : 0.f));   // (a quarter more: a low roof, the gallery's)
  }
  fb.cave = vec4(caveLight_, 0);
  dev_->updateBuffer(frameUbo_, &fb, sizeof fb);
  for (int c = 0; c < nCasc_; c++) {
    FrameBlock sb = fb;
    sb.viewProj = casc_[c].viewProj;
    dev_->updateBuffer(shadowUbo_[c], &sb, sizeof sb);
  }
  // the sun on the screen (shafts)
  shaftsK_ = 0;
  if (set_.shafts && !L.interior) {
    vec3 s = glm::length(L.trueSun) > 0.5f ? glm::normalize(L.trueSun) : ld;
    vec4 p = viewProj_ * vec4(s * 1000.f, 1);
    if (p.w > 0.05f) {
      vec2 ndc = vec2(p) / p.w;
      sunUV_ = ndc * 0.5f + 0.5f;
      float vis = fb.trueSun.w * (1 - L.night);
      shaftsK_ = vis * (1 - fsmooth(0.9f, 1.6f, std::max(std::fabs(ndc.x), std::fabs(ndc.y)))) * (moon ? 0.f : 1.f);
    }
  }
}

bool Renderer::visible(const dvec3& bmin, const dvec3& bmax) const {
  vec3 mn = vec3(bmin - cam_.pos), mx = vec3(bmax - cam_.pos);
  for (const vec4& p : planes_) {
    vec3 v(p.x > 0 ? mx.x : mn.x, p.y > 0 ? mx.y : mn.y, p.z > 0 ? mx.z : mn.z);
    if (p.x * v.x + p.y * v.y + p.z * v.z + p.w < 0) return false;
  }
  return true;
}

bool Renderer::boxInCascade(const vec3& mn, const vec3& mx, int k) const {
  vec2 lo(1e30f), hi(-1e30f);
  for (int q = 0; q < 8; q++) {
    const vec3 p((q & 1) ? mx.x : mn.x, (q & 2) ? mx.y : mn.y, (q & 4) ? mx.z : mn.z);
    const vec3 l = vec3(casc_[k].view * vec4(p, 1));
    lo = glm::min(lo, vec2(l)); hi = glm::max(hi, vec2(l));
  }
  const float R = casc_[k].radius;
  return hi.x > -R && lo.x < R && hi.y > -R && lo.y < R;
}

// the box swept `len` along the light: does it meet the view, nearer than `end`
bool Renderer::boxShades(const vec3& mn, const vec3& mx, float len, float end) const {
  const vec3 e = shadeDir_ * len;
  for (int p = 0; p < 4; p++) {
    const vec4& q = planes_[p];
    const vec3 v(q.x > 0 ? mx.x : mn.x, q.y > 0 ? mx.y : mn.y, q.z > 0 ? mx.z : mn.z);
    if (glm::dot(vec3(q), v) + q.w + std::max(0.f, glm::dot(vec3(q), e)) < 0) return false;
  }
  const vec3& f = shadeFwd_;
  const vec3 a(f.x > 0 ? mn.x : mx.x, f.y > 0 ? mn.y : mx.y, f.z > 0 ? mn.z : mx.z), b(f.x > 0 ? mx.x : mn.x, f.y > 0 ? mx.y : mn.y, f.z > 0 ? mx.z : mn.z);
  const float dz = glm::dot(f, e);
  return glm::dot(f, a) + std::min(0.f, dz) <= end * 1.03f && glm::dot(f, b) + std::max(0.f, dz) >= 0;
}

bool Renderer::castsShadow(const dvec3& bmin, const dvec3& bmax) const {
  const vec3 mn = vec3(bmin - cam_.pos), mx = vec3(bmax - cam_.pos);
  // (a window's view draws the nearest cascade only: what shades only the further ones is not submitted for it)
  const int n = inPortal_ ? std::min(nCasc_, 1) : nCasc_;
  // (what hangs high above the snow, a cabin on its rope, shades it further down: 60 m)
  if (n < 1 || !boxShades(mn, mx, std::min(500.f, (mx.y - mn.y + 60.f) * shadeK_), casc_[n - 1].end)) return false;
  for (int c = 0; c < n; c++) if (boxInCascade(mn, mx, c)) return true;
  return false;
}

bool Renderer::groundInCascade(const dvec3& bmin, const dvec3& bmax, int k) const {
  if (k >= (inPortal_ ? std::min(nCasc_, 1) : nCasc_)) return false;
  const vec3 mn = vec3(bmin - cam_.pos), mx = vec3(bmax - cam_.pos);
  return boxInCascade(mn, mx, k) && boxShades(mn, mx, std::clamp((mx.y + 800.f) * shadeK_, 0.f, 4000.f), casc_[k].end);
}

static vec4 boundsSphere(const mat4& M, const vec3& bmin, const vec3& bmax) {
  if (bmin.x > bmax.x) return vec4(0, 0, 0, -1);
  vec3 c = vec3(M * vec4((bmin + bmax) * 0.5f, 1));
  float s = std::max({glm::length(vec3(M[0])), glm::length(vec3(M[1])), glm::length(vec3(M[2]))});
  return vec4(c, glm::length(bmax - bmin) * 0.5f * s);
}

// (a matrix's biggest stretch)
static float sizeOf(const mat4& m) { return std::sqrt(std::max({glm::dot(vec3(m[0]), vec3(m[0])), glm::dot(vec3(m[1]), vec3(m[1])), glm::dot(vec3(m[2]), vec3(m[2]))})); }

// its pictures at the size the screen shows them, and a little finer: walking up to it they are there in time
void Renderer::wantPictures(const Item& it, float share) {
  const float px = it.span >= 0 ? std::min(16384.f, pxPerRad_ * it.span * 1.4f * share) : 16384.f;
  const Material& m = *it.mat;
  if (m.baseTex) stream->want(m.baseTex, px);
  if (m.mrTex) stream->want(m.mrTex, px);
  if (m.normalTex) stream->want(m.normalTex, px);
  if (m.emissiveTex) stream->want(m.emissiveTex, px);
}

// what the frame shows, at its size; what lies beside or behind you (it only casts its shadow) half as fine: turning
// round, you find it nearly sharp already
void Renderer::askPictures() {
  if (!stream || !stream->on()) return;
  for (const Item& it : items_) {
    if (!it.mat || !it.mat->streamed) continue;
    if (it.main) wantPictures(it, 1.f);
    else if (it.span >= 0) wantPictures(it, 0.5f);
  }
  if (stream->waits()) stream->frame(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());   // (tests: there in this very picture)
}

// the lightest of a part's levels from `lod` on that strays no more than `tol` (the part's own space)
static size_t levelFor(const std::vector<Primitive::Lod>& L, int lod, float tol) {
  size_t l = size_t(std::clamp<int>(lod, 0, int(L.size()) - 1));
  while (l + 1 < L.size() && L[l + 1].err > 0 && L[l + 1].err <= tol) l++;
  return l;
}
// (and for its shadow: three times as far, the maps are coarser than the picture; where nothing is known, the next one)
static size_t shadeLevel(const std::vector<Primitive::Lod>& L, size_t lit, float tol, bool next) {
  if (L.size() > 1 && L.back().err > 0) return levelFor(L, int(lit), tol * 3);
  return next ? std::min(lit + 1, L.size() - 1) : lit;
}

void Renderer::submitModel(const Model& m, const dvec3& origin, const mat4& local, const Pose* pose, bool castShadow, int lod, bool visible) {
  mat4 rel = glm::translate(mat4(1), vec3(origin - cam_.pos)) * local;
  // (its shadow as one piece, once that is made: the parts in it then cast nothing by themselves)
  const ShadowShell* sh = castShadow && !pose ? m.castShell() : nullptr;
  size_t k0 = 0;
  for (size_t i = 0; i < m.nodes.size(); i++) {
    const Node& n = m.nodes[i];
    if (n.mesh < 0) continue;
    for (const Primitive& p : m.meshes[size_t(n.mesh)].primitives) {
      const bool inShell = sh && k0 < sh->has.size() && sh->has[k0];
      k0++;
      const auto& LV = p.levels();
      if (inShell && !visible && !m.materialFor(p.material, std::min<int>(lod, int(LV.size()) - 1)).streamed) continue;
      Item it{};
      it.kind = Item::Kind::Mesh;
      it.src = &m;
      it.vi = p.input;
      it.mat = &m.materialFor(p.material, std::min<int>(lod, int(LV.size()) - 1));
      it.skinned = p.skinned && pose && !pose->joints.empty();
      it.joints = it.skinned ? &pose->joints : nullptr;
      it.cut = it.skinned && pose->cut[0].w > 0 ? pose->cut : nullptr;
      it.model = it.skinned ? rel : rel * (pose && pose->global.size() == m.nodes.size() ? pose->global[i] : mat4(1));
      if (!it.skinned && !pose) {
        mat4 g(1);
        for (int k = int(i); k >= 0; k = m.nodes[size_t(k)].parent) {
          const Node& q = m.nodes[size_t(k)];
          g = glm::translate(mat4(1), q.t) * glm::mat4_cast(q.r) * glm::scale(mat4(1), q.s) * g;
        }
        it.model = rel * g;
      }
      it.sphere = it.skinned ? vec4(vec3(rel[3]), 2.5f) : boundsSphere(it.model, p.bmin, p.bmax);
      const float far = std::max(0.f, glm::length(vec3(it.sphere)) - it.sphere.w), size = sizeOf(it.model);
      const float tol = it.sphere.w < 0 ? 0.f : far * lodTol_ / std::max(1e-9f, size);
      const size_t l = levelFor(LV, lod, tol), sl = shadeLevel(LV, l, tol, true);
      it.first = LV[l].first; it.count = LV[l].count;
      it.sFirst = LV[sl].first; it.sCount = LV[sl].count;
      if (it.mat->streamed && p.uvSpan > 0) it.span = p.uvSpan * size / std::max(0.5f, far);
      it.dist = far;
      it.shadow = castShadow && !inShell;
      it.main = visible;
      it.occl = occlusionTag;
      it.layer = int8_t(it.mat && it.mat->roadSnow == 3 ? -2 : blendLayer);   // (a road junction's sheet: under the paving that runs on to it)
      items_.push_back(it);
    }
  }
  if (sh) {
    Item it{};
    it.kind = Item::Kind::Mesh;
    it.src = &m;
    it.vi = sh->input;
    it.mat = &solidMat_;
    it.model = rel;
    it.sphere = boundsSphere(rel, m.bmin, m.bmax);
    const float tol = it.sphere.w < 0 ? 0.f : std::max(0.f, glm::length(vec3(it.sphere)) - it.sphere.w) * lodTol_ / std::max(1e-9f, sizeOf(rel));
    const auto& L = sh->lods[shadeLevel(sh->lods, size_t(std::clamp<int>(lod, 0, int(sh->lods.size()) - 1)), tol, true)];
    it.first = it.sFirst = L.first; it.count = it.sCount = L.count;
    it.shadow = true;
    it.main = false;
    if (L.count) items_.push_back(it);
  }
}

void Renderer::submitHurt(const InstanceBatch& b, const mat4& fit, int lod, bool castShadow, bool visible, int cascade) {
  if (!pineHurt_ || !depthHurt_ || hurt_.empty()) return;
  const size_t a = items_.size();
  submitInstances(b, fit, lod, castShadow, visible, cascade);
  for (size_t i = a; i < items_.size(); i++) items_[i].hurt = true;
}

void Renderer::submitInstances(const InstanceBatch& b, const mat4& fit, int lod, bool castShadow, bool visible, int cascade, bool solid) {
  if (!b.count() || !b.model()) return;
  const Model& m = *b.model();
  size_t k = 0;
  float height = std::max(0.1f, (m.bmax.y - m.bmin.y) * glm::length(vec3(fit[1])));
  for (size_t i = 0; i < m.nodes.size(); i++) {
    if (m.nodes[i].mesh < 0) continue;
    mat4 g(1);
    for (int q = int(i); q >= 0; q = m.nodes[size_t(q)].parent) {
      const Node& nd = m.nodes[size_t(q)];
      g = glm::translate(mat4(1), nd.t) * glm::mat4_cast(nd.r) * glm::scale(mat4(1), nd.s) * g;
    }
    for (const Primitive& p : m.meshes[size_t(m.nodes[i].mesh)].primitives) {
      if (k >= b.inputs().size()) break;
      Item it{};
      it.kind = Item::Kind::Instanced;
      it.src = &m;
      it.vi = b.inputs()[k++];
      const auto& LV = p.levels();
      const auto& L = LV[size_t(std::min<int>(lod, int(LV.size()) - 1))];
      it.first = L.first; it.count = L.count; it.instances = b.count();
      // (the shadow pass draws the next lighter LOD, as submitModel: a 20k-triangle spruce casts as its 8k copy)
      const auto& SL = LV[size_t(std::min<int>(lod + 1, int(LV.size()) - 1))];
      it.sFirst = SL.first; it.sCount = SL.count;
      it.mat = &m.materialFor(p.material, std::min<int>(lod, int(LV.size()) - 1));
      it.model = fit * g;
      it.shadow = castShadow;
      it.main = visible;
      it.cascade = int8_t(cascade);
      it.height = height;
      it.solid = solid;
      items_.push_back(it);
    }
  }
}

void Renderer::submitInstances(const MatrixInstanceBatch& b, const dvec3& origin, int lod, bool castShadow, const Material* matOverride, bool visible, int cascade) {
  if (!b.count() || !b.model()) return;
  const Model& m = *b.model();
  size_t k = 0;
  vec3 o = vec3(origin - cam_.pos);
  const float near = visible || castShadow ? b.nearness(o) : -1.f;
  const ShadowShell* sh = castShadow && !matOverride ? m.castShell() : nullptr;
  auto tolOf = [&](const mat4& g) { return near > 0 ? lodTol_ / (near * std::max(1e-9f, sizeOf(g))) : 0.f; };
  size_t k0 = 0;
  for (size_t i = 0; i < m.nodes.size(); i++) {
    if (m.nodes[i].mesh < 0) continue;
    mat4 g(1);
    for (int q = int(i); q >= 0; q = m.nodes[size_t(q)].parent) {
      const Node& nd = m.nodes[size_t(q)];
      g = glm::translate(mat4(1), nd.t) * glm::mat4_cast(nd.r) * glm::scale(mat4(1), nd.s) * g;
    }
    for (const Primitive& p : m.meshes[size_t(m.nodes[i].mesh)].primitives) {
      if (k >= b.parts()) break;
      const bool inShell = sh && k0 < sh->has.size() && sh->has[k0];
      k0++;
      if (inShell && !visible && !(stream && near >= 0 && p.uvSpan > 0)) { k++; continue; }
      Item it{};
      it.kind = Item::Kind::InstMat;
      it.src = &m;
      it.vi = b.input(*dev_, k++, p);
      const auto& LV = p.levels();
      const float tol = tolOf(g);
      const size_t l = levelFor(LV, lod, tol), sl = shadeLevel(LV, l, tol, cascade == -2);   // (buildings: the light copy casts, as submitModel)
      it.first = LV[l].first; it.count = LV[l].count; it.instances = b.count();
      it.sFirst = LV[sl].first; it.sCount = LV[sl].count;
      it.mat = matOverride ? matOverride : &m.materialFor(p.material, std::min<int>(lod, int(LV.size()) - 1));
      it.model = g;
      if (stream && near >= 0 && p.uvSpan > 0) it.span = p.uvSpan * sizeOf(g) * near;
      it.origin = o;
      it.shadow = castShadow && !inShell && it.mat->alpha != Material::Alpha::Blend;
      it.main = visible;
      it.dist = b.off >= 0 ? b.off : float(lod) * 60.f;
      it.cascade = int8_t(cascade);
      it.layer = int8_t(it.mat && it.mat->roadSnow == 3 ? -2 : blendLayer);   // (a road junction's sheet: under the paving that runs on to it)
      items_.push_back(it);
    }
  }
  if (sh) {
    Item it{};
    it.kind = Item::Kind::InstMat;
    it.src = &m;
    it.vi = b.shellInput(*dev_, *sh);
    const auto& L = sh->lods[shadeLevel(sh->lods, size_t(std::clamp<int>(lod, 0, int(sh->lods.size()) - 1)), tolOf(mat4(1)), cascade == -2)];
    it.first = it.sFirst = L.first; it.count = it.sCount = L.count; it.instances = b.count();
    it.mat = &solidMat_;
    it.origin = o;
    it.shadow = true;
    it.main = false;
    it.cascade = int8_t(cascade);
    if (L.count) items_.push_back(it);
  }
}

void Renderer::submitTerrain(gfx::VertexInput vi, uint32_t indexCount, const dvec3& origin, bool castShadow, bool visible,
                             const dvec3& bmin, const dvec3& bmax, uint32_t firstIndex) {
  Item it{};
  it.kind = Item::Kind::Terrain;
  it.vi = vi; it.count = indexCount; it.first = firstIndex;
  it.origin = vec3(origin - cam_.pos);
  it.shadow = castShadow;
  it.main = visible;
  if (bmax.x > bmin.x) {
    vec3 c = vec3((bmin + bmax) * 0.5 - cam_.pos);
    it.sphere = vec4(c, float(glm::length(bmax - bmin) * 0.5));
  }
  items_.push_back(it);
}

void Renderer::submitLand(gfx::VertexInput vi, const gfx::Device::MultiDraw* d, uint32_t n, const dvec3& hi, int cascade, float push) {
  if (!n) return;
  Item it{};
  it.kind = Item::Kind::Terrain;
  it.vi = vi;
  it.origin = vec3(hi - cam_.pos) + shadeDir_ * push; it.hi = vec3(hi);
  it.shadow = cascade >= 0; it.main = cascade < 0;
  it.cascade = int8_t(cascade);
  it.multi = uint32_t(multi_.size()); it.multiN = n;
  for (uint32_t i = 0; i < n; i++) it.count += d[i].count;
  multi_.insert(multi_.end(), d, d + n);
  items_.push_back(it);
}

void Renderer::submitImpostors(const ImpostorBatch& b, bool castShadow) {
  if (!b.count()) return;
  Item it{};
  it.kind = Item::Kind::Impostor;
  it.vi = b.input(); it.count = 6; it.instances = b.count();
  it.shadow = castShadow;
  items_.push_back(it);
}

void Renderer::setMaterial(const Material& m, bool pine, float height) {
  dev_->bindTexture(U_BASE, m.baseTex ? m.baseTex : white_);
  dev_->bindTexture(U_MR, m.shading == 18 && street_ ? street_ : m.mrTex ? m.mrTex : white_);
  if (m.shading == 18) {
    static const char* AT[3] = {"uStreet0", "uStreet1", "uStreet2"};
    const vec4 none(0);
    for (int i = 0; i < 3; i++) dev_->setVec4(AT[i], glm::value_ptr(street_ ? streetAt_[size_t(i)] : none));
  }
  dev_->bindTexture(U_NORMAL, m.normalTex ? m.normalTex : flatN_);
  dev_->setVec4("uBaseColor", glm::value_ptr(m.baseColor));
  vec4 mat(m.metallic, m.roughness, m.normalScale, m.alpha == Material::Alpha::Mask ? m.alphaCutoff : -1.f);
  dev_->setVec4("uMat", glm::value_ptr(mat));
  vec4 flags(m.baseTex ? 1.f : 0.f, m.mrTex ? 1.f : 0.f, m.normalTex ? 1.f : 0.f, m.doubleSided ? 1.f : 0.f);
  dev_->setVec4("uFlags", glm::value_ptr(flags));
  vec3 em = m.emissive * (m.emissiveNight.x + m.emissiveNight.y * light_.night);
  dev_->setVec3("uEmissive", glm::value_ptr(em));
  dev_->bindTexture(U_EMISSIVE, m.shading == 14 && !m.emissiveTex && m.detailTex ? m.detailTex : m.emissiveTex ? m.emissiveTex : white_);
  vec4 f2(m.ownShade ? 2.f : m.vertexColor ? 1.f : 0.f, m.emissiveTex ? 1.f : 0.f, m.glow, m.colorSqrt ? 1.f : 0.f);
  dev_->setVec4("uFlags2", glm::value_ptr(f2));
  // shading kind: pine (vegetation.js), Meshy detail (meshylook.js), glass
  int kind = 0;
  if (pine || m.shading == 1) kind = 1;
  else if (m.shading == 5) kind = 5;   // (a lamp's emission only: game/scenefx)
  else if (m.shading == 6) kind = 6;   // (the gondola cabin: its painted windows are glass)
  else if (m.shading == 9) kind = 9;   // (a room's window: the portal view by screen position)
  else if (m.shading == 10) kind = 10;   // (heaped snow: lit and grained as the ground's: world/plough_banks, snow_drifts)
  else if (m.shading == 14 && m.cabin) {   // (a car's inside from its own seats: game/cabin)
    kind = 14;
    dev_->setVec4("uCabA", glm::value_ptr(m.cabin->a)); dev_->setVec4("uCabB", glm::value_ptr(m.cabin->b)); dev_->setVec4("uCabC", glm::value_ptr(m.cabin->c)); dev_->setVec4("uCabD", glm::value_ptr(m.cabin->d));
    vec4 e = m.cab;
    if (m.emissiveTex || !m.detailTex) e.z = 0;
    dev_->setVec4("uCabE", glm::value_ptr(e));
  }
  else if (m.shading == 20 && m.cabin) {   // (the snow on a windscreen and what its wipers left of it: game/wipers)
    kind = 20;
    dev_->setVec4("uCabA", glm::value_ptr(m.cabin->a)); dev_->setVec4("uCabB", glm::value_ptr(m.cabin->b)); dev_->setVec4("uCabC", glm::value_ptr(m.cabin->c)); dev_->setVec4("uCabD", glm::value_ptr(m.cabin->d));
    dev_->setVec4("uCabE", glm::value_ptr(m.cab));
  }
  else if (m.shading == 15) kind = 15;   // (icicles)
  else if (m.shading == 17) kind = 17;   // (the stations' paving and the snow on it: world/platforms)
  else if (m.shading == 16) kind = 16;   // (the railways' ballast and the snow in it: world/track_near)
  else if (m.shading == 19) kind = 19;   // (the railways' tunnels: concrete)
  else if (m.shading == 18) kind = 18;   // (the houses' windows: their own program, kHouseFS)
  else if (m.shading == 12) kind = 12;   // (a house's window panes: lit from inside at night, some of them)
  else if (m.shading == 13) kind = 13;   // (the village's streets, their setts and the snow on them: world/village_paving)
  else if (m.shading == 11) kind = 11;   // (the streets' setts: the snow on them by the place in the world)
  else if (m.shading == 4) kind = 4;   // (the mountains' rocks: world/scenery)
  else if (m.shading == 8) kind = 8;   // (the snow on the roads and car parks: bus.js snowCover)
  else if (m.shading == 7) kind = 0;   // (plain standard shading, also when blended: the railcars' cabins, train.js)
  else if (m.alpha == Material::Alpha::Blend && m.roughness < 0.6f) kind = 3;
  else if (m.shading == 2 || (m.shading == 0 && m.baseTex && m.alpha != Material::Alpha::Blend && (m.paint == 0 || m.paint == 3) &&
                              (m.name.empty() || m.name.rfind("Material_", 0) == 0))) kind = 2;
  static const float STR[5] = {0, 0.35f, 0.45f, 0.5f, 0.5f}, FAR[5] = {1, 16, 22, 28, 34};
  vec4 f3(float(m.paint), float(kind), height, m.lumNorm);
  dev_->setVec4("uFlags3", glm::value_ptr(f3));
  vec4 f4(m.clearcoat < 0 ? 0.f : m.paint == 1 && set_.fx >= 1 ? 1.f : m.clearcoat, kind == 2 && !dbgNoGrain_ ? STR[set_.fx] : 0.f, FAR[set_.fx], kind == 2 ? (dbgNoPlank_ ? 0.f : m.bump) : float(m.roadSnow));
  dev_->setVec4("uFlags4", glm::value_ptr(f4));
  dev_->setVec4("uFanBase", glm::value_ptr(m.fanBase));   // (fans.js crowd people: recolour, screen-door fade)
  dev_->setVec4("uFanCol", glm::value_ptr(m.fanCol));
}

// (dev: SKI_LEGACY_TRILOG=1: what the frame's triangles are spent on, by model, the main pass and the shadows apart)
static const bool TRILOG = std::getenv("SKI_LEGACY_TRILOG") != nullptr;
static std::map<std::string, std::array<uint64_t, 3>> triLog, drawLog;
static uint64_t progLog = 0, matLog = 0;
static void triCount(const Model* m, const char* kind, int pass, uint64_t n, const Material* q = nullptr) {
  std::string k = m && !m->name.empty() ? m->name : std::string(kind);
  if (q && !(m && !m->name.empty())) k += "(" + (q->name.empty() ? "sh" + std::to_string(q->shading) + (q->baseTex ? " tex" : "") : q->name) + " " + std::to_string(m ? int((m->bmax.x - m->bmin.x) + (m->bmax.z - m->bmin.z)) / 2 : 0) + "m)";
  triLog[k][size_t(pass)] += n / 3; drawLog[k][size_t(pass)]++;
}
static void triReport() {
  std::vector<std::pair<std::string, std::array<uint64_t, 3>>> v(triLog.begin(), triLog.end());
  auto sum = [](const std::array<uint64_t, 3>& a) { return a[0] + a[1] + a[2]; };
  std::sort(v.begin(), v.end(), [&](const auto& a, const auto& b) { return sum(a.second) > sum(b.second); });
  uint64_t all = 0;
  for (auto& e : v) all += sum(e.second);
  std::string o;
  char b[200];
  for (size_t i = 0; i < v.size() && i < 110; i++) { std::snprintf(b, sizeof b, "  %s %llu+%llu+%llu", v[i].first.c_str(), (unsigned long long)v[i].second[0] / 1000, (unsigned long long)v[i].second[1] / 1000, (unsigned long long)v[i].second[2] / 1000); o += b; }
  SL_INFO("[tris] %lluk (model main+shadows+depth, thousands):%s", (unsigned long long)all / 1000, o.c_str());
  triLog.clear();
  v.assign(drawLog.begin(), drawLog.end());
  std::sort(v.begin(), v.end(), [&](const auto& a, const auto& b) { return sum(a.second) > sum(b.second); });
  std::array<uint64_t, 3> t{};
  for (auto& e : v) for (size_t k = 0; k < 3; k++) t[k] += e.second[k];
  o.clear();
  for (size_t i = 0; i < v.size() && i < 140; i++) { std::snprintf(b, sizeof b, "  %s %llu+%llu+%llu", v[i].first.c_str(), (unsigned long long)v[i].second[0], (unsigned long long)v[i].second[1], (unsigned long long)v[i].second[2]); o += b; }
  SL_INFO("[draws] %llu main + %llu shadows + %llu depth, %zu models, %llu changes of program, %llu of material:%s", (unsigned long long)t[0], (unsigned long long)t[1], (unsigned long long)t[2], v.size(),
          (unsigned long long)progLog, (unsigned long long)matLog, o.c_str());
  drawLog.clear(); progLog = matLog = 0;
}

// what an item is drawn with
gfx::Program Renderer::programOf(const Item& it, bool shadowPass) const {
  if (it.kind == Item::Kind::Terrain) return shadowPass ? depthTerrain_ : abB_ && terrainB_ ? terrainB_ : terrain_;
  if (it.kind == Item::Kind::Impostor) return impostor_;
  const bool opaque = it.mat->alpha == Material::Alpha::Opaque;
  if (it.hurt) return shadowPass ? depthHurt_ : pineHurt_;
  if (it.kind == Item::Kind::Instanced) {
    const bool pine = it.mat->shading == 1;
    if (shadowPass) return pine && opaque ? depthPineOpq_ : depthInst_;
    // (a forest LOD whose instances are all past their fade bands, opaque (the clustered LODs: vertex colours, no alpha
    // map): the pine shading without any discard; the GPU removes the hidden pixels before shading them)
    if (prezItem(it) || (pine && it.solid && !inPortal_ && meshInstEq_ && opaque && !dbgNoSolid_ && !(abB_ && abNoSolid_))) return meshInstEq_;
    return pine ? meshPine_ : meshInst_;
  }
  const bool opq = !shadowPass && !inPortal_ && meshOpq_ && meshInstMOpq_ && opaque && it.mat->fanCol.w >= 1.f && it.mat->fanBase.w >= -0.5f;
  if (it.kind == Item::Kind::InstMat) return shadowPass ? (opaque ? depthSolidM_ : depthInstM_) : it.mat->shading == 18 && meshHouse_ ? meshHouse_ : opq ? meshInstMOpq_ : meshInstM_;
  if (it.skinned) return shadowPass ? depthSkin_ : meshSkin_;
  return shadowPass ? (opaque ? depthSolid_ : depthMesh_) : opq ? meshOpq_ : mesh_;
}

void Renderer::drawItem(const Item& it, bool shadowPass, gfx::PipelineState& ps, gfx::Program& cur, const Item* const* run, int n) {
  auto use = [&](gfx::Program p) { if (p.id != cur.id) { dev_->useProgram(p); cur = p; lastMat_ = nullptr; progLog++; } };
  if (it.kind == Item::Kind::Terrain) {
    const uint32_t was = cur.id;
    use(shadowPass ? depthTerrain_ : abB_ && terrainB_ ? terrainB_ : terrain_);
    if (!shadowPass && was != cur.id) {
      const vec4 tf(float(fineCenter_.x), float(fineCenter_.y), fine_ && !inPortal_ && fineCenter_.x < 1e17 ? float(1.0 / fineRange_) : 0.f, float(fineRange_ / std::max(1, fineN_)));
      dev_->setVec4("uTrailF", glm::value_ptr(tf));
      const bool race = raceMap.on && raceMap.tex;
      const vec4 rm(float(raceMap.at.x), float(raceMap.at.y), race ? 1.f : 0.f, 0.f);
      dev_->setVec4("uRace", glm::value_ptr(rm));
      dev_->bindTexture(U_EMISSIVE, race ? raceMap.tex : blackTex_);
    }
    if (!shadowPass && was != cur.id) dev_->bindTexture(U_MR, tracksTex_), dev_->bindTexture(U_NORMAL, woodsTex_ ? woodsTex_ : blackTex_);   // (the meshes' slot: they bind their own again after a change of program)
    ps.cull = shadowPass ? gfx::Cull::None : gfx::Cull::Back;
    ps.alphaToCoverage = false;
    dev_->setPipeline(ps);
    dev_->setVec3("uOrigin", glm::value_ptr(it.origin));
    dev_->setVec3("uHi", glm::value_ptr(it.hi));
    if (TRILOG) triCount(nullptr, it.multiN ? "ground" : "snow laid on it", shadowPass ? 1 : 0, it.count);
    if (it.multiN) dev_->drawIndexedMulti(it.vi, &multi_[it.multi], it.multiN);
    else dev_->drawIndexed(it.vi, gfx::IndexType::U32, it.count, it.first);
    return;
  }
  if (it.kind == Item::Kind::Impostor) {
    if (shadowPass) return;
    use(impostor_);
    dev_->bindTexture(U_BASE, treesTex_ ? treesTex_ : white_);
    ps.cull = gfx::Cull::None;
    ps.alphaToCoverage = set_.msaa > 1;
    dev_->setPipeline(ps);
    if (TRILOG) triCount(nullptr, "far forest", 0, 6ull * it.instances);
    dev_->drawIndexed(it.vi, gfx::IndexType::U16, 6, 0, it.instances);
    return;
  }
  const bool eq = !shadowPass && prezItem(it);
  bool pine = it.kind == Item::Kind::Instanced && it.mat->shading == 1;
  const gfx::Program p = programOf(it, shadowPass);
  use(p);
  const bool solid = shadowPass && (p.id == depthSolid_.id || p.id == depthSolidM_.id);   // (its places alone)
  if (it.hurt) dev_->setMat4("uHurt[0]", glm::value_ptr(hurt_[0]), 24);
  // (the same material as the draw before, in the same program: its uniforms and textures are still set. A prop's
  // cells, a car's instances, a model's primitives sharing a material follow each other)
  const bool sameMat = it.mat == lastMat_ && pine == lastPine_ && it.height == lastHeight_;
  lastMat_ = it.mat; lastPine_ = pine; lastHeight_ = it.height;
  if (!sameMat) matLog++;
  if (!shadowPass) {
    if (!sameMat) setMaterial(*it.mat, pine, it.height);
    ps.cull = it.mat->doubleSided || it.cut ? gfx::Cull::None : gfx::Cull::Back;
    ps.alphaToCoverage = set_.msaa > 1 && it.mat->alpha == Material::Alpha::Mask;
  } else if (sameMat || solid) {
    ps.cull = gfx::Cull::None;
  } else {
    // alpha-tested foliage casts its shape
    dev_->bindTexture(U_BASE, it.mat->baseTex ? it.mat->baseTex : white_);
    vec4 mat(0, 0, 0, it.mat->alpha == Material::Alpha::Mask ? it.mat->alphaCutoff : -1.f);
    dev_->setVec4("uMat", glm::value_ptr(mat));
    vec4 flags(it.mat->baseTex ? 1.f : 0.f, 0, 0, 0);
    dev_->setVec4("uFlags", glm::value_ptr(flags));
    dev_->setVec4("uBaseColor", glm::value_ptr(it.mat->baseColor));
    ps.cull = gfx::Cull::None;
  }
  if (shadowPass && !sameMat && !solid) {
    vec4 f3(0, pine ? 1.f : 0.f, it.height, 1.f);
    dev_->setVec4("uFlags3", glm::value_ptr(f3));
  }
  const gfx::DepthTest d0 = ps.depth;
  const bool w0 = ps.depthWrite, c0 = ps.alphaToCoverage;
  if (eq) { ps.depth = gfx::DepthTest::Equal; ps.depthWrite = false; ps.alphaToCoverage = false; }
  dev_->setPipeline(ps);
  if (eq) { ps.depth = d0; ps.depthWrite = w0; ps.alphaToCoverage = c0; }
  if (it.kind != Item::Kind::Mesh || it.skinned) dev_->setMat4("uModel", glm::value_ptr(it.model));
  else if (n <= 1) { n = 1; dev_->setMat4("uModels[0]", glm::value_ptr(it.model)); }
  else {
    mat4 M[DRAW_RUN];
    n = std::min(n, DRAW_RUN);
    for (int i = 0; i < n; i++) M[i] = run[i]->model;
    dev_->setMat4("uModels[0]", glm::value_ptr(M[0]), n);
  }
  const uint32_t inst = it.instances * uint32_t(std::max(1, n));
  if (it.kind == Item::Kind::InstMat) dev_->setVec3("uInstOrigin", glm::value_ptr(it.origin));
  if (it.skinned && !shadowPass) {
    static const vec4 none[3] = {vec4(0), vec4(0, 1, 0, 0), vec4(-1)};
    const vec4* c = it.cut ? it.cut : none;
    vec4 j = c[2];
    if (it.cut) {   // (how far your head is turned to the side, 0..1: engine/shaders.h, your own shoulders)
      const vec3 f = cam_.forward(), b(it.model[2]);
      const float t = std::fabs(std::atan2(f.x * b.z - f.z * b.x, f.x * b.x + f.z * b.z));
      j.z = std::max(glm::smoothstep(0.5f, 0.95f, t), ownLimbs.legsOnly);
    }
    dev_->setVec4("uCutA", glm::value_ptr(c[0])); dev_->setVec4("uCutB", glm::value_ptr(c[1])); dev_->setVec4("uCutJ", glm::value_ptr(j));
    dev_->setVec4("uCutArm", glm::value_ptr(ownLimbs.arms)); dev_->setVec4("uCutLeg", glm::value_ptr(ownLimbs.legs));
    dev_->setVec4("uCutShL", glm::value_ptr(ownLimbs.shoulder[0])); dev_->setVec4("uCutShR", glm::value_ptr(ownLimbs.shoulder[1]));
    dev_->setVec4("uCutCoat", glm::value_ptr(it.cut && ownLimbs.legsOnly > 0.5f ? ownLimbs.coat : none[0]));
    dev_->setFloat("uCutArms", it.cut && ownLimbs.legsOnly > 0.5f ? 1.f : 0.f);
    dev_->setVec4("uCutUpL", glm::value_ptr(ownLimbs.along[0])); dev_->setVec4("uCutUpR", glm::value_ptr(ownLimbs.along[1]));
  }
  if (it.skinned && it.joints) dev_->setMat4("uJoints[0]", glm::value_ptr((*it.joints)[0]), int(std::min<size_t>(64, it.joints->size())));
  if (TRILOG) triCount(it.src, "mesh", shadowPass ? 1 : 0, uint64_t(shadowPass && it.sCount ? it.sCount : it.count) * inst, it.mat);
  if (shadowPass && it.sCount) dev_->drawIndexed(it.vi, gfx::IndexType::U32, it.sCount, it.sFirst, inst);
  else dev_->drawIndexed(it.vi, gfx::IndexType::U32, it.count, it.first, inst);
}

bool Renderer::prezItem(const Item& it) const {
  // (only the near trees' alpha-tested crowns: the forest is vertex-bound, the clustered far LODs are not drawn twice)
  return prez_ && !it.hurt && it.kind == Item::Kind::Instanced && it.main && !it.occl && it.mat && it.mat->shading == 1 && it.mat->alpha == Material::Alpha::Mask;
}

// depth only, the coverage of the lit pass (alpha to coverage under MSAA); the culling of the lit pass
void Renderer::drawPrepass(const Item& it, gfx::PipelineState& ps, gfx::Program& cur) {
  if (preInst_.id != cur.id) { dev_->useProgram(preInst_); cur = preInst_; lastMat_ = nullptr; }
  const bool pine = it.mat->shading == 1;
  if (!(it.mat == lastMat_ && pine == lastPine_ && it.height == lastHeight_)) {
    dev_->bindTexture(U_BASE, it.mat->baseTex ? it.mat->baseTex : white_);
    vec4 mat(0, 0, 0, it.mat->alpha == Material::Alpha::Mask ? it.mat->alphaCutoff : -1.f);
    dev_->setVec4("uMat", glm::value_ptr(mat));
    vec4 flags(it.mat->baseTex ? 1.f : 0.f, 0, 0, 0);
    dev_->setVec4("uFlags", glm::value_ptr(flags));
    dev_->setVec4("uBaseColor", glm::value_ptr(it.mat->baseColor));
    vec4 f3(float(it.mat->paint), pine ? 1.f : float(it.mat->shading), it.height, 1.f);
    dev_->setVec4("uFlags3", glm::value_ptr(f3));
  }
  lastMat_ = it.mat; lastPine_ = pine; lastHeight_ = it.height;
  gfx::PipelineState p = ps;
  p.colorWrite = false;
  p.depth = gfx::DepthTest::Less; p.depthWrite = true;
  p.cull = it.mat->doubleSided ? gfx::Cull::None : gfx::Cull::Back;
  p.alphaToCoverage = set_.msaa > 1 && it.mat->alpha == Material::Alpha::Mask;
  dev_->setPipeline(p);
  dev_->setMat4("uModel", glm::value_ptr(it.model));
  if (TRILOG) triCount(it.src, "mesh", 2, uint64_t(it.count) * it.instances, it.mat);
  dev_->drawIndexed(it.vi, gfx::IndexType::U32, it.count, it.first, it.instances);
}

void Renderer::drawShadows(int cascade) {
  gfx::PipelineState ps;
  ps.colorWrite = false; ps.cull = gfx::Cull::None; ps.depthBiasFactor = 1.4f; ps.depthBiasUnits = 2.f;
  gfx::Program cur{};
  lastMat_ = nullptr;
  // the ground, then what casts by its places alone, then the rest (what has holes, the people, the trees)
  order_.clear();
  for (const Item& it : items_) {
    if (!it.shadow || it.kind == Item::Kind::Impostor || (it.mat && it.mat->alpha == Material::Alpha::Blend) || !inCascade(it, cascade)) continue;
    const gfx::Program p = programOf(it, true);
    const uint64_t rank = it.kind == Item::Kind::Terrain ? 0 : p.id == depthSolid_.id ? 1 : p.id == depthSolidM_.id ? 2 : 3 + (p.id & 63);
    order_.push_back({rank << 32 | it.vi.id, it.sCount ? it.sFirst : it.first, &it});
  }
  std::sort(order_.begin(), order_.end(), [](const Order& a, const Order& b) { return a.a != b.a ? a.a < b.a : a.b != b.b ? a.b < b.b : a.it < b.it; });
  drawOrder(true, ps, cur);
}

// the list as it was sorted: a run of the same part and material is one draw
void Renderer::drawOrder(bool shadowPass, gfx::PipelineState& ps, gfx::Program& cur) {
  const Item* run[DRAW_RUN];
  for (size_t i = 0; i < order_.size();) {
    const Item& it = *order_[i].it;
    int n = 1;
    run[0] = &it;
    if (it.kind == Item::Kind::Mesh && !it.skinned)
      for (size_t j = i + 1; j < order_.size() && n < DRAW_RUN; j++) {
        const Item& q = *order_[j].it;
        if (q.kind != Item::Kind::Mesh || q.skinned || q.vi.id != it.vi.id || order_[j].b != order_[i].b || q.count != it.count || q.sCount != it.sCount || (q.mat != it.mat && !(shadowPass && q.mat->alpha == Material::Alpha::Opaque && it.mat->alpha == Material::Alpha::Opaque)) || q.height != it.height) break;
        run[n++] = &q;
      }
    drawItem(it, shadowPass, ps, cur, run, n);
    i += size_t(n);
  }
}

void Renderer::drawItems(bool shadowPass, int cascade) {
  if (shadowPass) { drawShadows(cascade); return; }
  gfx::PipelineState ps;
  gfx::Program cur{};
  lastMat_ = nullptr;
  bool occl = false, prez = false;
  // the ground (the largest occluder, or last), the parts, the far forest, then the transparent ones back to front
  blend_.clear();
  order_.clear();
  // (what each material is nearest at: a small table, by its address)
  if (matSlots_.empty()) matSlots_.resize(4096);
  matSeen_++;
  uint32_t nMat = 0;
  auto slotOf = [&](const Material* m) -> MatSlot& {
    const size_t mask = matSlots_.size() - 1;
    for (size_t h = size_t((uintptr_t(m) >> 4) * 0x9E3779B97F4A7C15ull >> 40) & mask;; h = (h + 1) & mask) {
      MatSlot& s = matSlots_[h];
      if (s.seen != matSeen_) { s = {m, matSeen_, nMat++, 1e30f}; return s; }
      if (s.m == m) return s;
    }
  };
  for (const Item& it : items_) {
    if (!it.main || it.kind == Item::Kind::Terrain || it.kind == Item::Kind::Impostor) continue;
    if (it.mat->alpha == Material::Alpha::Blend) { blend_.push_back(&it); continue; }
    if (it.occl) { occl = true; continue; }
    if (nMat * 2 > matSlots_.size()) {   // (more materials in one picture than ever: a bigger table, from the start again)
      matSlots_.assign(matSlots_.size() * 2, MatSlot{});
      nMat = 0;
      for (const Order& o : order_) { MatSlot& s = slotOf(o.it->mat); s.dist = std::min(s.dist, o.it->dist); }
    }
    MatSlot& s = slotOf(it.mat);
    s.dist = std::min(s.dist, it.dist);
    order_.push_back({0, 0, &it});
    prez = prez || prezItem(it);
  }
  for (Order& o : order_) {
    const Item& it = *o.it;
    const gfx::Program p = programOf(it, false);
    // (the solid ones first, they hide the most; then the windows, what has holes, the people; the forest last)
    const uint64_t rank = p.id == meshInstMOpq_.id ? 0 : p.id == meshOpq_.id ? 1 : p.id == meshHouse_.id ? 2 : p.id == meshInstM_.id ? 3 : p.id == mesh_.id ? 4 : p.id == meshSkin_.id ? 5 : 6;
    if (rank == 6) { o.a = rank << 60; o.b = 0; continue; }   // (in the order they came)
    const MatSlot& s = slotOf(it.mat);
    const uint64_t far = uint64_t(std::clamp(s.dist * 4.f, 0.f, 65535.f));
    o.a = rank << 60 | far << 40 | uint64_t(s.no & 0xffffff) << 8;
    o.b = uint64_t(it.vi.id) << 32 | it.first;
  }
  std::sort(order_.begin(), order_.end(), [](const Order& a, const Order& b) { return a.a != b.a ? a.a < b.a : a.b != b.b ? a.b < b.b : a.it < b.it; });
  auto land = [&] { for (const Item& it : items_) if (it.kind == Item::Kind::Terrain && it.main) drawItem(it, false, ps, cur); };
  const bool last = terrainLast_ != (abB_ && abTlast_);
  if (!last) land();
  if (prez) for (const Item& f : items_) if (prezItem(f)) drawPrepass(f, ps, cur);   // (the forests' depth first, then everything lit)
  drawOrder(false, ps, cur);
  if (last) land();
  for (const Item& it : items_) if (it.kind == Item::Kind::Impostor && it.main) drawItem(it, false, ps, cur);
  // (the windows, last, under an occlusion query: is the view out worth drawing next time)
  if (occl) {
    const int slot = occFrame_ & 3;
    portalIdle_ = 0;   // (the windows' picture is kept while they are drawn)
    if (occState_[slot] == 0) dev_->occlusionBegin(slot);
    for (const Item& it : items_) if (it.occl && it.main && !(it.mat && it.mat->alpha == Material::Alpha::Blend)) drawItem(it, false, ps, cur);
    if (occState_[slot] == 0) { dev_->occlusionEnd(); occState_[slot] = 1; }
  }
}

void Renderer::trailPass() {
  if (!trail_) return;
  const int T = set_.trailSize;
  const double S = set_.trailRange;
  dev_->bindRenderTarget(trail_, T, T);
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
  struct SI { vec4 a, b, c; };
  std::vector<SI> inst;
  auto emit = [&](double cu, double cv, vec2 dir, float hAlong, float hAcross, float kind, float strength, float along, float extra, float seed) {
    // centre in map uv (wrapped), copies across the wrap edges
    double u = cu - std::floor(cu), v = cv - std::floor(cv);
    float ext = std::max(hAlong, hAcross) * 1.5f;
    for (int dy = -1; dy <= 1; dy++)
      for (int dx = -1; dx <= 1; dx++) {
        double uu = u + dx, vv = v + dy;
        if (uu + ext < 0 || uu - ext > 1 || vv + ext < 0 || vv - ext > 1) continue;
        inst.push_back({vec4(float(uu), float(vv), hAlong, hAcross), vec4(dir, kind, strength), vec4(along, float(S), extra, seed)});
      }
  };
  // clear the strips the window left behind
  {
    double step = S / 16;
    dvec2 c(std::floor(trailFocus_.x / step + 0.5) * step, std::floor(trailFocus_.z / step + 0.5) * step);
    if (c != trailCenter_) {
      dvec2 o = trailCenter_;
      if (std::fabs(c.x - o.x) >= S || std::fabs(c.y - o.y) >= S) { dev_->clear(0, 0, 0, 0, true, false); }
      else {
        // x strip: world x between the old and the new far edges, all z
        if (c.x != o.x) {
          double x0 = c.x > o.x ? o.x + S / 2 : c.x - S / 2, x1 = c.x > o.x ? c.x + S / 2 : o.x - S / 2;
          emit((x0 + x1) / 2 / S, c.y / S, vec2(0, 1), 0.5f + 0.01f, float((x1 - x0) / 2 / S), 5, 1, 0, 0, 0);
        }
        if (c.y != o.y) {
          double z0 = c.y > o.y ? o.y + S / 2 : c.y - S / 2, z1 = c.y > o.y ? c.y + S / 2 : o.y - S / 2;
          emit(c.x / S, (z0 + z1) / 2 / S, vec2(1, 0), 0.5f + 0.01f, float((z1 - z0) / 2 / S), 5, 1, 0, 0, 0);
        }
      }
      trailCenter_ = c;
    }
  }
  if (!inst.empty()) {
    ps.blend = gfx::Blend::Opaque;
    dev_->setPipeline(ps);
    dev_->useProgram(stamp_);
    dev_->replaceBuffer(stampVbo_, inst.data(), inst.size() * sizeof(SI));
    dev_->drawIndexed(stampVi_, gfx::IndexType::U16, 6, 0, uint32_t(inst.size()));
    inst.clear();
  }
  // fade: the snow settles and the wind fills the tracks over minutes (faster in a snowfall)
  // (Dec 26 2026: they stay three times as long. Dec 28, "if it snows the snow tracks should go away": in heavy snow a
  // track is half filled after 10 seconds and gone within the minute, in a flurry in three or four)
  const double halfLife = std::max(8.0, 600.0 * std::exp(-5.2 * std::sqrt(std::clamp(double(light_.snow), 0.0, 1.0)))), gone = fadeWas_ >= 0 ? std::max(0.0, gameTime - fadeWas_) : 0.0;   // (all of the time gone by: also what you spent indoors)
  fadeClock_ += gone / halfLife;
  fadeWas_ = gameTime;
  trailFadeT_ += gone;
  if (trailFadeT_ > 0.5) {
    float k = std::pow(0.5f, float(trailFadeT_ / halfLife));
    trailFadeT_ = 0;
    ps.blend = gfx::Blend::Multiply;
    dev_->setPipeline(ps);
    dev_->useProgram(trailFade_);
    vec4 f(k, k, k, std::pow(k, 3.f));
    dev_->setVec4("uFade", glm::value_ptr(f));
    dev_->draw(emptyVi_, 3);
  }
  for (const TrailStamp& s : stamps_) {
    if (std::fabs(s.pos.x - trailCenter_.x) > S / 2 + 2 || std::fabs(s.pos.y - trailCenter_.y) > S / 2 + 2) continue;
    // (a ski's groove never narrower than the map can show, or its line falls apart into beads on the coarse maps of the
    // lean presets; a little shallower for it)
    const float wide = s.kind == 0 ? std::max(1.f, 0.75f * float(S / T) / std::max(0.01f, s.extra)) : 1.f;
    const float more = s.kind == 9 ? std::max(0.f, 2.6f * std::max(0.048f, 1.2f * float(S / T)) - 0.168f) : 0.f;   // (kStampFS: its groove as wide as this map needs)
    float hx = (s.halfAcross * wide + more) / float(S), ha = s.halfAlong / float(S);
    vec2 d = glm::length(s.dir) > 1e-4f ? glm::normalize(s.dir) : vec2(0, 1);
    emit(s.pos.x / S, s.pos.y / S, d, ha, hx, float(s.kind), s.strength / std::sqrt(wide), s.along, s.extra * wide, s.seed);
  }
  if (!inst.empty()) {
    ps.blend = gfx::Blend::Max;
    dev_->setPipeline(ps);
    dev_->useProgram(stamp_);
    dev_->setFloat("uTexel", float(S / T));
    const size_t maxN = 48 * 1024 / sizeof(SI);
    for (size_t i = 0; i < inst.size(); i += maxN) {
      size_t n = std::min(maxN, inst.size() - i);
      dev_->replaceBuffer(stampVbo_, inst.data() + i, n * sizeof(SI));
      dev_->drawIndexed(stampVi_, gfx::IndexType::U16, 6, 0, uint32_t(n));
    }
  }
  if (fine_) trailFine();
  stamps_.clear();
}

// the centimetre-fine map round you: this frame's marks drawn in; where it moves on (and now and then, for the fading)
// all of the marks within it again, from the list
void Renderer::trailFine() {
  struct SI { vec4 a, b, c; };
  constexpr size_t KEEP = 7000;
  const double S = fineRange_, step = S / 12;
  // (ahead of the camera's foot: between the eye and you)
  dvec2 f(trailFocus_.x, trailFocus_.z), e(cam_.pos.x, cam_.pos.z), off = (e - f) * 0.4;
  const double ol = glm::length(off);
  if (ol > S * 0.22) off *= S * 0.22 / ol;
  const dvec2 c(std::floor((f.x + off.x) / step + 0.5) * step, std::floor((f.y + off.y) / step + 0.5) * step);
  const size_t first = marks_.size();
  std::vector<const FineMark*> put;
  static std::vector<FineMark> fresh;
  fresh.clear();
  for (const TrailStamp& s : stamps_) fresh.push_back({s, fadeClock_});
  const bool all = c != fineCenter_ || std::fabs(fadeClock_ - fineBuilt_) > 0.04;
  if (fresh.empty() && !all) return;
  (void)first;
  for (const FineMark& m : fresh) { if (marks_.size() < KEEP) marks_.push_back(m); else { marks_[markAt_] = m; markAt_ = (markAt_ + 1) % KEEP; } }
  fineCenter_ = c;
  if (all) { fineBuilt_ = fadeClock_; for (const FineMark& m : marks_) put.push_back(&m); }
  else for (const FineMark& m : fresh) put.push_back(&m);
  std::vector<SI> inst;
  for (const FineMark* m : put) {
    const TrailStamp& s = m->s;
    const double ext = double(std::max(s.halfAlong, s.halfAcross)) * 1.5;
    const dvec2 d = s.pos - c;
    if (std::fabs(d.x) > S / 2 + ext || std::fabs(d.y) > S / 2 + ext) continue;
    const float k = s.strength * float(std::pow(0.5, fadeClock_ - m->t));
    if (k < 0.01f) continue;
    const vec2 dir = glm::length(s.dir) > 1e-4f ? glm::normalize(s.dir) : vec2(0, 1);
    inst.push_back({vec4(float(d.x / S + 0.5), float(d.y / S + 0.5), s.halfAlong / float(S), s.halfAcross / float(S)), vec4(dir, float(s.kind), k), vec4(s.along, float(S), s.extra, s.seed)});
  }
  dev_->bindRenderTarget(fine_, fineN_, fineN_);
  if (all) dev_->clear(0, 0, 0, 0, true, false);
  if (!inst.empty()) {
    gfx::PipelineState ps;
    ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None; ps.blend = gfx::Blend::Max;
    dev_->setPipeline(ps);
    dev_->useProgram(stamp_);
    dev_->setFloat("uTexel", float(S / fineN_));
    const size_t maxN = 48 * 1024 / sizeof(SI);
    for (size_t i = 0; i < inst.size(); i += maxN) {
      const size_t n = std::min(maxN, inst.size() - i);
      dev_->replaceBuffer(stampVbo_, inst.data() + i, n * sizeof(SI));
      dev_->drawIndexed(stampVi_, gfx::IndexType::U16, 6, 0, uint32_t(n));
    }
  }
  dev_->generateMipmaps(dev_->renderTargetColor(fine_));
}

void Renderer::envPass() {
  int E = std::max(32, set_.envSize);
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
  // (the sky's, always: a window's view of the world uses it; in a room also the room's own, without sun or glow)
  for (int k = 0; k < (light_.interior ? 2 : 1); k++) {
    gfx::RenderTarget& rt = k ? envRoom_ : env_;
    dev_->bindRenderTarget(rt, E, E / 2);
    dev_->setPipeline(ps);
    dev_->useProgram(env_p_);
    const vec3 none(0);
    dev_->setVec3("uEnvZenith", glm::value_ptr(k ? roomEnvZ_ : envZenith_));
    dev_->setVec3("uEnvHorizon", glm::value_ptr(k ? roomEnvH_ : envHorizon_));
    dev_->setVec3("uEnvSun", glm::value_ptr(k ? none : envSun_));
    dev_->setVec3("uEnvGlow", glm::value_ptr(k ? none : envGlow_));
    dev_->draw(emptyVi_, 3);
    gfx::Texture t = dev_->renderTargetColor(rt);
    dev_->generateMipmaps(t);
    static bool sampled[2] = {false, false};
    if (!sampled[k]) { dev_->setSampling(t, gfx::Filter::Trilinear, gfx::Wrap::Repeat, 1); sampled[k] = true; }
  }
}

void Renderer::particlePass() {
  if (particles_.empty()) return;
  struct PI { vec4 a, b, c; };
  std::vector<PI> inst;
  inst.reserve(particles_.size());
  // back to front
  std::sort(particles_.begin(), particles_.end(), [&](const Particle& a, const Particle& b) {
    dvec3 da = a.pos - cam_.pos, db = b.pos - cam_.pos; return glm::dot(da, da) > glm::dot(db, db); });
  for (const Particle& p : particles_) inst.push_back({vec4(vec3(p.pos - cam_.pos), p.size), p.color, vec4(p.rot, p.soft, p.kind, p.seed)});
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::LessEqual; ps.depthWrite = false; ps.cull = gfx::Cull::None; ps.blend = gfx::Blend::Premul;
  dev_->setPipeline(ps);
  dev_->useProgram(particle_);
  vec2 nf(cam_.nearZ, cam_.farZ);
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  const size_t maxN = 4096;
  for (size_t i = 0; i < inst.size(); i += maxN) {
    size_t n = std::min(maxN, inst.size() - i);
    dev_->replaceBuffer(partVbo_, inst.data() + i, n * sizeof(PI));
    dev_->drawIndexed(partVi_, gfx::IndexType::U16, 6, 0, uint32_t(n));
  }
}

void Renderer::snowPass() {
  if (!snow_ || snowN_ <= 0 || snowfall_.amount < 0.003f || light_.interior) return;
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::LessEqual; ps.depthWrite = false; ps.cull = gfx::Cull::None; ps.blend = gfx::Blend::Premul;
  dev_->setPipeline(ps);
  dev_->useProgram(snow_);
  const float B = 46.f;
  vec4 off(std::fmod(snowfall_.drift.x, B * 64.f), std::fmod(snowfall_.drift.y, B * 64.f), std::fmod(snowfall_.drift.z, B * 64.f), std::fmod(snowfall_.time, 3600.f));
  vec4 p(snowfall_.amount, snowfall_.rain, B, 0.f);
  vec4 v(snowfall_.vel, 1.f / 200.f);
  dev_->setVec4("uSnowOff", glm::value_ptr(off));
  dev_->setVec4("uSnowP", glm::value_ptr(p));
  dev_->setVec4("uSnowVel", glm::value_ptr(v));
  {   // (from the camera to the cabin's own box, -1 .. 1; all outside where there is none)
    const dvec3 mid = dvec3(dryLo_ + dryHi_) * 0.5, half = glm::max(dvec3(dryHi_ - dryLo_) * 0.5, dvec3(1e-3));
    const glm::dmat4 M = glm::scale(glm::dmat4(1), 1.0 / half) * glm::translate(glm::dmat4(1), -mid) * glm::inverse(dryM_) * glm::translate(glm::dmat4(1), cam_.pos);
    const mat4 D = dryOn_ ? mat4(M) : mat4(0.f);
    dev_->setMat4("uSnowDry", glm::value_ptr(D));
  }
  // (the flakes are ranked: a snowfall of s draws the first s of the preset's flakes, atmosphere.js aRank < uSnow)
  uint32_t n = uint32_t(std::clamp(int(std::ceil(float(snowN_) * std::min(1.f, snowfall_.amount))), 1, snowN_));
  dev_->drawIndexed(snowVi_, gfx::IndexType::U16, 6, 0, n);
  // atmosphere.js updateCrystals: the nearest flakes, wet clumps tumbling in a 7 m box round the camera (none in rain)
  if (crystalN_ > 0 && snowfall_.amount > 0.004f && snowfall_.rain < 0.5f) {
    vec4 pc(snowfall_.amount, snowfall_.rain, 7.f, float(snowN_) / float(crystalN_));
    dev_->setVec4("uSnowP", glm::value_ptr(pc));
    dev_->drawIndexed(snowVi_, gfx::IndexType::U16, 6, 0, uint32_t(std::min(crystalN_, snowN_)));
  }
}

// ---------------------------------------------------------------- clouds (atmosphere.js)
// The bakes (once): bakeNoise's 256 x 256 fbm and bakeAtlas's eight cloud shapes, ray-marched into the six-way-lit
// impostor atlas (2 x 4 cells of 512 x 256 in two 1024 x 1024 RGBA8 maps, mip-mapped; the JS writes both maps in one
// pass, here one pass each)
void Renderer::bakeClouds() {
  if (noClouds_) return;
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
  gfx::Program np = build("cloud_noise", "", shaders::kFullscreenVS, shaders::kCloudNoiseFS, false);
  gfx::Program bp = build("cloud_bake", "", shaders::kFullscreenVS, shaders::kCloudBakeFS, false);
  if (!np || !bp) { noClouds_ = true; return; }
  cloudNoiseRT_ = dev_->createRenderTarget(256, 256, true, gfx::TexFormat::RGBA8, false, gfx::TexFormat::Depth24);
  dev_->bindRenderTarget(cloudNoiseRT_, 256, 256);
  dev_->setPipeline(ps);
  dev_->useProgram(np);
  const vec2 res(256.f, 256.f);
  dev_->setVec2("uNoiseRes", glm::value_ptr(res));
  dev_->draw(emptyVi_, 3);
  gfx::Texture nt = dev_->renderTargetColor(cloudNoiseRT_);
  dev_->generateMipmaps(nt);
  dev_->setSampling(nt, gfx::Filter::Trilinear, gfx::Wrap::Repeat, 1);
  const int A = 1024;
  const vec2 margin(16.f / 512.f, 12.f / 256.f), size(float(A / 2), float(A / 4));
  const auto& cells = cloudShapes();
  for (int o = 0; o < 2; o++) {
    atlasRT_[o] = dev_->createRenderTarget(A, A, true, gfx::TexFormat::RGBA8, false, gfx::TexFormat::Depth24);
    dev_->bindRenderTarget(atlasRT_[o], A, A);
    dev_->clear(0, 0, 0, 0, true, false);
    dev_->setPipeline(ps);
    dev_->useProgram(bp);
    dev_->setInt("uOut", o);
    dev_->setVec2("uSize", glm::value_ptr(size));
    dev_->setVec2("uMargin", glm::value_ptr(margin));
    for (int i = 0; i < int(cells.size()); i++) {
      const CloudShape& c = cells[size_t(i)];
      const int x = (i % 2) * (A / 2), y = (i / 2) * (A / 4);
      float sph[12 * 16] = {0};
      for (size_t k = 0; k < c.S.size() && k < 48; k++)
        for (int e = 0; e < 4; e++) sph[k * 4 + size_t(e)] = float(c.S[k][size_t(e)]);
      dev_->setMat4("uSph", sph, 12);
      dev_->setInt("uCount", int(c.S.size()));
      dev_->setInt("uKind", c.kind == 2 ? 2 : 0);
      dev_->setFloat("uFlat", c.flat);
      dev_->setFloat("uSeed", float(i) * 7.31f);
      const vec2 org{float(x), float(y)};
      dev_->setVec2("uOrigin", glm::value_ptr(org));
      // the shape's bounding box (+ room for the noise bulges): texels outside are left empty at once
      vec3 box(-0.98f, 0.98f, 0.82f);
      if (c.kind != 2) {
        double x0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const auto& s : c.S) { x0 = std::min(x0, s[0] - s[3] * 1.4); x1 = std::max(x1, s[0] + s[3] * 1.4); y1 = std::max(y1, s[1] + s[3] * c.flat * 1.4); }
        box = vec3(float(std::max(-1.0, x0)), float(std::min(1.0, x1)), float(std::min(1.0, y1)));
      }
      dev_->setVec3("uBox", glm::value_ptr(box));
      dev_->setViewport(x, y, A / 2, A / 4, true);
      dev_->draw(emptyVi_, 3);
    }
    gfx::Texture t = dev_->renderTargetColor(atlasRT_[o]);
    dev_->generateMipmaps(t);
    dev_->setSampling(t, gfx::Filter::Trilinear, gfx::Wrap::Clamp, 1);
  }
  dev_->destroy(np);
  dev_->destroy(bp);
  dev_->bindRenderTarget({}, w_, h_);
  // the cards' quad (x -0.5..0.5, y 0..1: anchored at the cloud base) and their instances; the deck's planes
  const float q[8] = {-0.5f, 0, 0.5f, 0, 0.5f, 1, -0.5f, 1};
  const uint16_t ix[6] = {0, 1, 2, 0, 2, 3};
  cloudQuad_ = dev_->createBuffer(gfx::BufferUsage::Vertex, q, sizeof q);
  cloudIdx_ = dev_->createBuffer(gfx::BufferUsage::Index, ix, sizeof ix);
  cardBuf_ = dev_->createBuffer(gfx::BufferUsage::Vertex, nullptr, 420 * 48, true);
  cardVi_ = dev_->createVertexInput({{0, 0, 2, gfx::AttribType::Float, false, 0, 8}, {1, 1, 4, gfx::AttribType::Float, false, 0, 48, true},
                                     {2, 1, 4, gfx::AttribType::Float, false, 16, 48, true}, {3, 1, 4, gfx::AttribType::Float, false, 32, 48, true}},
                                    {cloudQuad_, cardBuf_}, cloudIdx_);
  deckVi_ = dev_->createVertexInput({{0, 0, 2, gfx::AttribType::Float, false, 0, 8}}, {cloudQuad_}, cloudIdx_);
  // (their samplers: units of their own, the lighting's stay where build() put them)
  dev_->useProgram(cardP_);
  dev_->setInt("uAtlasA", U_BASE); dev_->setInt("uAtlasB", U_MR); dev_->setInt("uCloudTerrain", U_EMISSIVE);
  dev_->setVec2("uMargin", glm::value_ptr(margin));
  dev_->useProgram(deckP_);
  dev_->setInt("uCloudNoise", U_NORMAL); dev_->setInt("uCloudTerrain", U_EMISSIVE);
}

void Renderer::setClouds(const CloudFrame& f) {
  if (noClouds_) return;
  cards_ = f.cards;
  deckCover_ = f.cover; deckH_ = f.cloudH; deckAbove_ = f.deckAbove; deckLean_ = f.lean; deckDrift_ = f.drift;
  if (f.tmapDirty && !f.tmap.empty()) {
    const int n = int(std::lround(std::sqrt(double(f.tmap.size()))));
    std::vector<uint16_t> half(f.tmap.size());
    for (size_t i = 0; i < half.size(); i++) half[i] = glm::packHalf1x16(f.tmap[i]);
    if (cloudTerrain_) dev_->destroy(cloudTerrain_);
    gfx::TextureDesc d;
    d.width = d.height = n; d.format = gfx::TexFormat::R16F; d.filter = gfx::Filter::Linear; d.wrap = gfx::Wrap::Repeat; d.mipmaps = false; d.anisotropy = 1;
    cloudTerrain_ = dev_->createTexture(d, half.data());
  }
}

// The cards (renderOrder 1) and the deck (2 seen from below, 0 from above), after the scene's transparent meshes
void Renderer::cloudPass() {
  if (noClouds_ || light_.interior || !cloudTerrain_) return;
  const bool below = cam_.pos.y < double(deckH_) + 39;
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Less; ps.depthWrite = false; ps.cull = gfx::Cull::None; ps.blend = gfx::Blend::Premul;
  auto cards = [&]() {
    const uint32_t n = uint32_t(std::min<size_t>(cards_.size(), 420));
    if (!n) return;
    cardData_.resize(size_t(n) * 3);
    for (uint32_t i = 0; i < n; i++) {
      const CloudCard& c = cards_[i];
      cardData_[i * 3] = vec4(vec3(c.pos - cam_.pos), c.mirror);
      cardData_[i * 3 + 1] = c.b;
      cardData_[i * 3 + 2] = c.c;
    }
    dev_->replaceBuffer(cardBuf_, cardData_.data(), cardData_.size() * sizeof(vec4));
    dev_->setPipeline(ps);
    dev_->useProgram(cardP_);
    dev_->bindTexture(U_BASE, dev_->renderTargetColor(atlasRT_[0]));
    dev_->bindTexture(U_MR, dev_->renderTargetColor(atlasRT_[1]));
    dev_->bindTexture(U_EMISSIVE, cloudTerrain_);
    dev_->setVec3("uCSun", glm::value_ptr(cSun_)); dev_->setVec3("uCSky", glm::value_ptr(cSky_)); dev_->setVec3("uCGnd", glm::value_ptr(cGnd_));
    dev_->drawIndexed(cardVi_, gfx::IndexType::U16, 6, 0, n);
  };
  auto deck = [&]() {
    if (deckCover_ <= 0.03f) return;
    dev_->setPipeline(ps);
    dev_->useProgram(deckP_);
    dev_->bindTexture(U_NORMAL, dev_->renderTargetColor(cloudNoiseRT_));
    dev_->bindTexture(U_EMISSIVE, cloudTerrain_);
    dev_->setVec3("uCSun", glm::value_ptr(cSun_)); dev_->setVec3("uCSky", glm::value_ptr(cSky_)); dev_->setVec3("uCGnd", glm::value_ptr(cGnd_));
    const vec2 off(float(cam_.pos.x - deckDrift_.x), float(cam_.pos.z - deckDrift_.y));
    dev_->setVec2("uDeckOff", glm::value_ptr(off));
    // the four layers 26 m apart, farthest first (three's transparent sort; the lean presets: the middle two only)
    int order[4] = {0, 1, 2, 3};
    auto dy = [&](int i) { return std::fabs(double(deckH_) + i * 26 - cam_.pos.y); };
    std::sort(order, order + 4, [&](int a, int b) { return dy(a) > dy(b); });
    for (int k = 0; k < 4; k++) {
      const int i = order[k];
      if (deckLean_ && i != 1 && i != 2) continue;
      const vec4 dp(deckCover_, float(i), deckAbove_, 0.f);
      dev_->setVec4("uDeck", glm::value_ptr(dp));
      dev_->setFloat("uDeckY", float(double(deckH_) + i * 26 - cam_.pos.y));
      dev_->drawIndexed(deckVi_, gfx::IndexType::U16, 6, 0, 1);
    }
  };
  if (below) { cards(); deck(); } else { deck(); cards(); }
  lastMat_ = nullptr;   // (units 0-4 were rebound: the next mesh sets its material again)
}

void Renderer::setGroundMap(const std::vector<float>& heights, int n, const dvec2& center, double span) {
  if (!mist_ || n < 2 || heights.size() < size_t(n) * size_t(n)) return;
  // the valley floor's level round every point: the lowest ground within ~770 m, smoothed (the mist sea's base)
  const int R = 8, B = 6;
  std::vector<float> a(heights.begin(), heights.begin() + long(size_t(n) * size_t(n))), b(a.size());
  auto pass = [&](bool minF, int rad, bool horiz) {
    for (int j = 0; j < n; j++)
      for (int i = 0; i < n; i++) {
        float m = minF ? 1e30f : 0.f;
        for (int k = -rad; k <= rad; k++) {
          int ii = std::clamp(horiz ? i + k : i, 0, n - 1), jj = std::clamp(horiz ? j : j + k, 0, n - 1);
          float v = a[size_t(jj) * size_t(n) + size_t(ii)];
          m = minF ? std::min(m, v) : m + v;
        }
        b[size_t(j) * size_t(n) + size_t(i)] = minF ? m : m / float(2 * rad + 1);
      }
    a.swap(b);
  };
  pass(true, R, true); pass(true, R, false); pass(false, B, true); pass(false, B, false);
  std::vector<uint16_t> half(size_t(n) * size_t(n) * 2);
  for (size_t i = 0; i < size_t(n) * size_t(n); i++) { half[i * 2] = glm::packHalf1x16(heights[i]); half[i * 2 + 1] = glm::packHalf1x16(a[i]); }
  if (groundTex_) dev_->destroy(groundTex_);
  gfx::TextureDesc d;
  d.width = d.height = n; d.format = gfx::TexFormat::RG16F; d.filter = gfx::Filter::Trilinear; d.wrap = gfx::Wrap::Clamp; d.anisotropy = 1;
  groundTex_ = dev_->createTexture(d, half.data());
  groundMap_ = vec4(float(center.x), float(center.y), float(1.0 / span), float(n));
}

void Renderer::mistPass() {
  if (!mist_ || !mistRT_ || !groundTex_ || light_.interior || mistP_.x < 0.01f) return;
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
  dev_->bindRenderTarget(mistRT_, mw_, mh_);
  dev_->setPipeline(ps);
  dev_->useProgram(mist_);
  mat4 inv = glm::inverse(viewProj_);
  vec2 nf(cam_.nearZ, cam_.farZ);
  dev_->bindTexture(U_GROUND, groundTex_);
  dev_->setMat4("uInvViewProj", glm::value_ptr(inv));
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  dev_->setVec4("uGroundMap", glm::value_ptr(groundMap_));
  dev_->setVec4("uMist", glm::value_ptr(mistP_));
  dev_->setVec4("uMist2", glm::value_ptr(mistP2_));
  dev_->draw(emptyVi_, 3);
  dev_->bindRenderTarget(mistRT2_, mw_, mh_);
  dev_->setPipeline(ps);
  dev_->useProgram(mistBlur_);
  dev_->bindTexture(0, dev_->renderTargetColor(mistRT_));
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  { const vec2 used{float(mw_), float(mh_)}; dev_->setVec2("uUsed", glm::value_ptr(used)); }
  dev_->draw(emptyVi_, 3);
  dev_->bindRenderTarget(hdr_, rw_, rh_);
  ps.blend = gfx::Blend::Premul;
  dev_->setPipeline(ps);
  dev_->useProgram(mistUp_);
  dev_->bindTexture(0, dev_->renderTargetColor(mistRT2_));
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  { const vec2 used{float(mw_), float(mh_)}; dev_->setVec2("uUsed", glm::value_ptr(used)); }
  dev_->draw(emptyVi_, 3);
}

// the snow guns' plumes (kPlumeFS), far to near into the half-resolution target, only where they show; blurred and
// laid over the picture as the mist is
void Renderer::plumePass() {
  if (plumes_.empty() || !plume_ || !mistRT_ || light_.interior) return;
  std::sort(plumes_.begin(), plumes_.end(), [&](const SnowPlume& a, const SnowPlume& b) { const dvec3 da = a.gun - cam_.pos, db = b.gun - cam_.pos; return glm::dot(da, da) > glm::dot(db, db); });
  struct Draw { const SnowPlume* p; vec3 lo, hi; int x0, y0, x1, y1; vec4 key; float px; };
  std::vector<Draw> list;
  int X0 = mw_, Y0 = mh_, X1 = 0, Y1 = 0;
  for (const SnowPlume& p : plumes_) {
    Draw d;
    d.p = &p;
    const vec3 g = vec3(p.gun - cam_.pos);
    vec3 lo(1e9f), hi(-1e9f);
    for (int i = 0; i < 16; i++) {
      const vec3 c(p.at[i]); const float r = p.at[i].w * 2.0f + 0.1f;
      lo = glm::min(lo, c - vec3(r)); hi = glm::max(hi, c + vec3(r));
      lo.y = std::min(lo.y, std::max(p.st[i].x - 0.4f, c.y - r - 1.4f * (0.25f + 1.05f * p.st[i].z)));
    }
    d.lo = lo + g; d.hi = hi + g;
    // its place on the screen (all of it with the eye inside or a corner behind you)
    vec2 a(1e9f), b(-1e9f);
    bool all = false;
    for (int k = 0; k < 8; k++) {
      const vec4 q = viewProj_ * vec4(k & 1 ? d.hi.x : d.lo.x, k & 2 ? d.hi.y : d.lo.y, k & 4 ? d.hi.z : d.lo.z, 1.f);
      if (q.w < 0.3f) { all = true; continue; }
      const vec2 n = vec2(q) / q.w;
      a = glm::min(a, n); b = glm::max(b, n);
    }
    if (all) { a = vec2(-1); b = vec2(1); }
    a = glm::clamp(a, vec2(-1), vec2(1)); b = glm::clamp(b, vec2(-1), vec2(1));
    if (all && !visible(cam_.pos + dvec3(d.lo), cam_.pos + dvec3(d.hi))) continue;
    d.x0 = std::max(0, int((a.x * 0.5f + 0.5f) * float(mw_)) - 3); d.x1 = std::min(mw_, int((b.x * 0.5f + 0.5f) * float(mw_)) + 4);
    d.y0 = std::max(0, int((a.y * 0.5f + 0.5f) * float(mh_)) - 3); d.y1 = std::min(mh_, int((b.y * 0.5f + 0.5f) * float(mh_)) + 4);
    if (d.x1 - d.x0 < 2 || d.y1 - d.y0 < 2) continue;
    // the strongest light round it shades it: the sun, or a lamp
    const vec3 mid = g + vec3(p.at[8]);
    const float sun = glm::dot(sunCol_, vec3(0.3f, 0.6f, 0.1f)) * 0.8f;
    float best = 0;
    d.key = vec4(light_.sunDir, 0);
    for (const PointLight& l : lights_) {
      const vec3 q = vec3(l.pos - cam_.pos) - mid;
      const float r2 = glm::dot(q, q);
      if (r2 > l.range * l.range) continue;
      const float cs = glm::dot(-q, glm::normalize(l.dir + vec3(0, 1e-6f, 0))) / std::max(1e-3f, std::sqrt(r2));
      const float cone = l.cosOuter < -1.5f ? 1.f : 0.25f + 0.75f * std::clamp((cs - l.cosOuter) / std::max(1e-3f, l.cosInner - l.cosOuter), 0.f, 1.f);
      const float e = glm::dot(l.color, vec3(0.3f, 0.6f, 0.1f)) / (r2 + 1) * cone;
      if (e > best) { best = e; if (e > sun) d.key = vec4(vec3(l.pos - cam_.pos), 1); }
    }
    d.px = float(std::max(d.x1 - d.x0, d.y1 - d.y0));
    X0 = std::min(X0, d.x0); Y0 = std::min(Y0, d.y0); X1 = std::max(X1, d.x1); Y1 = std::max(Y1, d.y1);
    list.push_back(d);
  }
  if (list.empty()) return;
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None; ps.blend = gfx::Blend::Premul;
  dev_->bindRenderTarget(mistRT_, mw_, mh_);
  dev_->setScissor(0, 0, 0, 0);
  dev_->clear(0, 0, 0, 0, true, false);
  dev_->setPipeline(ps);
  dev_->useProgram(plume_);
  const mat4 inv = glm::inverse(viewProj_);
  const vec2 nf(cam_.nearZ, cam_.farZ);
  dev_->bindTexture(0, volNoise_);
  dev_->setMat4("uInvViewProj", glm::value_ptr(inv));
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  const float hi = set_.lowShaders ? 11.f : set_.fx >= 3 ? 34.f : 26.f;
  for (const Draw& d : list) {
    const SnowPlume& p = *d.p;
    float m[8 * 16];
    std::memcpy(m, p.at, 16 * sizeof(vec4)); std::memcpy(m + 64, p.st, 16 * sizeof(vec4));
    dev_->setMat4("uPl", m, 8);
    const vec4 o(vec3(p.gun - cam_.pos), float(std::fmod(p.time, 1024.0)));
    const vec4 h(p.dir, 1.f / std::max(1.f, p.length), std::clamp(std::ceil(d.px * 0.16f), 8.f, hi));
    const vec4 a(d.lo, p.seed), b(d.hi, 0);
    dev_->setVec4("uPlO", glm::value_ptr(o)); dev_->setVec4("uPlH", glm::value_ptr(h));
    dev_->setVec4("uPlA", glm::value_ptr(a)); dev_->setVec4("uPlB", glm::value_ptr(b));
    // (its flanks and its top as straight lines over it: the march keeps to what lies between them)
    vec4 fl(0.4f, 0, 0.4f, 0); vec2 tp(0.4f, 0);
    for (int i = 0; i < 16; i++) {
      const float u = glm::dot(vec2(p.at[i].x, p.at[i].z), p.dir) / std::max(1.f, p.length), s = p.at[i].z * p.dir.x - p.at[i].x * p.dir.y, w = p.at[i].w * 2.4f + 0.05f;
      if (i == 0) { fl.x = fl.z = w; tp.x = w; continue; }
      fl.y = std::max(fl.y, (s + w - fl.x) / std::max(1e-3f, u)); fl.w = std::max(fl.w, (-s + w - fl.z) / std::max(1e-3f, u)); tp.y = std::max(tp.y, (p.at[i].y + w - tp.x) / std::max(1e-3f, u));
    }
    dev_->setVec4("uPlW", glm::value_ptr(fl)); dev_->setVec2("uPlT", glm::value_ptr(tp));
    dev_->setVec4("uPlKey", glm::value_ptr(d.key));
    dev_->setScissor(d.x0, d.y0, d.x1 - d.x0, d.y1 - d.y0);
    dev_->draw(emptyVi_, 3);
  }
  ps.blend = gfx::Blend::Opaque;
  dev_->bindRenderTarget(mistRT2_, mw_, mh_);
  dev_->setScissor(X0, Y0, X1 - X0, Y1 - Y0);
  dev_->setPipeline(ps);
  dev_->useProgram(mistBlur_);
  dev_->bindTexture(0, dev_->renderTargetColor(mistRT_));
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  { const vec2 used{float(mw_), float(mh_)}; dev_->setVec2("uUsed", glm::value_ptr(used)); }
  dev_->draw(emptyVi_, 3);
  dev_->bindRenderTarget(hdr_, rw_, rh_);
  const int x0 = X0 * rw_ / mw_, y0 = Y0 * rh_ / mh_, x1 = X1 * rw_ / mw_, y1 = Y1 * rh_ / mh_;
  dev_->setScissor(x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0));
  ps.blend = gfx::Blend::Premul;
  dev_->setPipeline(ps);
  dev_->useProgram(mistUp_);
  dev_->bindTexture(0, dev_->renderTargetColor(mistRT2_));
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  { const vec2 used{float(mw_), float(mh_)}; dev_->setVec2("uUsed", glm::value_ptr(used)); }
  dev_->draw(emptyVi_, 3);
  dev_->setScissor(0, 0, 0, 0);
}

void Renderer::glarePass() {
  if (!glare_ || glm::length(glareCore_) < 1e-4f) return;
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None; ps.blend = gfx::Blend::Additive;
  dev_->setPipeline(ps);
  dev_->useProgram(glare_);
  dev_->setFloat("uSize", 0.9f);
  for (int i = 0; i < 32; i++) {
    char n[32];
    std::snprintf(n, sizeof n, "uRays[%d]", i); dev_->setVec4(n, glm::value_ptr(rays_[i]));
    std::snprintf(n, sizeof n, "uRayI[%d]", i); dev_->setFloat(n, rayI_[i]);
  }
  dev_->setVec3("uCore", glm::value_ptr(glareCore_));
  vec3 tint(0.75f, 0.9f, 1.0f);
  dev_->setVec3("uHaloTint", glm::value_ptr(tint));
  vec3 f = cam_.forward();
  dev_->setFloat("uRot", std::atan2(f.x, f.z) * 0.35f + cam_.roll);
  dev_->drawIndexed(partVi_, gfx::IndexType::U16, 6, 0, 1);
}

void Renderer::aoPass() {
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
  dev_->bindRenderTarget(aoRaw_, aw_, ah_);
  dev_->setPipeline(ps);
  dev_->useProgram(ao_);
  mat4 P = cam_.proj();
  vec2 nf(cam_.nearZ, cam_.farZ), ip(1.f / P[0][0], 1.f / P[1][1]), ft(1.f / float(rw_), 1.f / float(rh_));
  dev_->setVec2("uNearFar", glm::value_ptr(nf));
  dev_->setVec2("uInvProj", glm::value_ptr(ip));
  dev_->setVec2("uFullTexel", glm::value_ptr(ft));
  const vec4 part = partOf(rw_, rh_, tw_, th_);
  dev_->setVec4("uPart", glm::value_ptr(part));
  // (a room: a tighter radius for its corners and shelves, a little deeper)
  // (Ultra and up outdoors: a wider reach, the sky hidden from the snow round a trunk, a hut's foot, a rock's base,
  // the gully under a cornice: what grounds a thing in the snow)
  const float aoWide = light_.interior ? 1.f : set_.fx >= 4 ? 1.6f : set_.fx >= 3 ? 1.35f : 1.f;
  dev_->setFloat("uRadius", light_.interior ? 0.75f : 1.6f * aoWide);
  dev_->setFloat("uIntensity", light_.interior ? 1.5f : 1.25f);
  dev_->setFloat("uProjScale", P[1][1] * float(rh_) * 0.5f);
  dev_->setFloat("uMaxPx", 110.f * float(rh_) / 1080.f * 1.5f * aoWide);
  dev_->setFloat("uDirs", aoLevel() > 0 ? float(set_.aoDirs) : 0.f);
  dev_->setFloat("uSteps", float(set_.aoSteps));
  dev_->setVec2("uSunUV", glm::value_ptr(sunUV_));
  dev_->setFloat("uShafts", shaftsK_);
  dev_->draw(emptyVi_, 3);
  dev_->bindRenderTarget(aoTex_, aw_, ah_);
  dev_->useProgram(aoBlur_);
  dev_->bindTexture(U_AO, dev_->renderTargetColor(aoRaw_));
  vec2 t(1.f / float(aw_), 1.f / float(ah_));
  dev_->setVec2("uTexel", glm::value_ptr(t));
  dev_->draw(emptyVi_, 3);
}

void Renderer::bloomPass() {
  if (bloom_.empty()) return;
  gfx::PipelineState ps;
  ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
  dev_->useProgram(bloomDown_);
  dev_->setFloat("uThreshold", bloomThreshold);
  gfx::Texture src = dev_->renderTargetColor(hdr_);
  vec2 texel(1.f / float(rw_), 1.f / float(rh_));
  for (size_t i = 0; i < bloom_.size(); i++) {
    dev_->bindRenderTarget(bloom_[i], bloomSize_[i].first, bloomSize_[i].second);
    dev_->setPipeline(ps);
    dev_->bindTexture(0, src);
    dev_->setVec2("uTexel", glm::value_ptr(texel));
    dev_->setFloat("uFirst", i == 0 ? 1.f : 0.f);
    const vec4 part = i == 0 ? partOf(rw_, rh_, tw_, th_) : partOf(bloomSize_[i - 1].first, bloomSize_[i - 1].second, bloomFull_[i - 1].first, bloomFull_[i - 1].second);
    dev_->setVec4("uPart", glm::value_ptr(part));
    dev_->draw(emptyVi_, 3);
    src = dev_->renderTargetColor(bloom_[i]);
    texel = vec2(1.f / float(bloomSize_[i].first), 1.f / float(bloomSize_[i].second));
  }
  dev_->useProgram(bloomUp_);
  ps.blend = gfx::Blend::Additive;
  dev_->setFloat("uRadius", set_.bloomRadius);
  for (int i = int(bloom_.size()) - 1; i > 0; i--) {
    dev_->bindRenderTarget(bloom_[size_t(i - 1)], bloomSize_[size_t(i - 1)].first, bloomSize_[size_t(i - 1)].second);
    dev_->setPipeline(ps);
    dev_->bindTexture(0, dev_->renderTargetColor(bloom_[size_t(i)]));
    vec2 t(1.f / float(bloomSize_[size_t(i)].first), 1.f / float(bloomSize_[size_t(i)].second));
    dev_->setVec2("uTexel", glm::value_ptr(t));
    const vec4 part = partOf(bloomSize_[size_t(i)].first, bloomSize_[size_t(i)].second, bloomFull_[size_t(i)].first, bloomFull_[size_t(i)].second);
    dev_->setVec4("uPart", glm::value_ptr(part));
    dev_->draw(emptyVi_, 3);
  }
}

// the scene into the HDR target: the trail map, the environment, the shadow cascades, the main pass, the sky, the
// transparent meshes, mist, clouds, particles, snowfall (portal: a window's view of the world, without the lens glare)
// (dev: hitchtest) what the frame's drawing took, part by part, on this thread
static double nowMs() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void Renderer::scenePasses(bool portal) {
  double t0 = nowMs();
  auto part = [&](int i) { const double t = nowMs(); partMs[i] += t - t0; t0 = t; };
  if (!portal) for (double& p : partMs) p = 0;
  askPictures();
  uploadLights();
  part(0);
  dev_->bindUniformBuffer(1, lightsUbo_); dev_->bindUniformBuffer(2, cellsUbo_);
  if (!portal) {   // (a window's view: the frame's own trail map and sky light, drawn for the room's pass)
    dev_->gpuPass("trail map");
    trailPass();
    part(1);
    dev_->gpuPass("environment");
    envPass();
  }
  part(2);
  // shadow cascades
  dev_->gpuPass(portal ? "window view: shadow cascades" : "shadow cascades");
  dev_->bindRenderTarget(shadow_, atlasW_, atlasH_);
  dev_->clear(0, 0, 0, 0, false, true);
  if (shadowsOn && light_.sunIntensity > 0.01f) {
    // (a window's view: the nearest cascade only, what stands further out unshadowed: the dearest pass of the view)
    for (int c = 0; c < (portal ? std::min(nCasc_, 1) : nCasc_); c++) {
      const vec4& r = casc_[c].rect;
      dev_->setViewport(int(r.x * float(atlasW_)), int(r.y * float(atlasH_)), int(r.z * float(atlasW_)), int(r.w * float(atlasH_)), true);
      dev_->bindUniformBuffer(0, shadowUbo_[c]);
      drawItems(true, c);
    }
  }
  part(3);
  // main pass (HDR, multisampled on the high presets)
  gfx::RenderTarget main = msaa_ && !portal ? msaa_ : hdr_;   // (a window's view: not multisampled)
  if (abOn_ && !portal) {
    const bool was = abB_;
    abB_ = (++abFrame_ / 20) % 2 == 1;
    if (abAniso_ > 0 && was != abB_) dev_->setSampling(noise_, gfx::Filter::Trilinear, gfx::Wrap::Repeat, abB_ ? float(abAniso_) : 16.f);
  }
  dev_->gpuPass(portal ? "window view: main pass (opaque)" : abB_ ? "main pass B" : "main pass (opaque)");
  dev_->bindRenderTarget(main, rw_, rh_);
  dev_->clear(0, 0, 0, 1, true, true);
  // (a portal: only the windows' part of the screen)
  const int sx0 = std::clamp(int(std::floor((portalRect_.x * 0.5f + 0.5f) * float(rw_))) - 1, 0, rw_), sy0 = std::clamp(int(std::floor((portalRect_.y * 0.5f + 0.5f) * float(rh_))) - 1, 0, rh_);
  const int sx1 = std::clamp(int(std::ceil((portalRect_.z * 0.5f + 0.5f) * float(rw_))) + 1, 0, rw_), sy1 = std::clamp(int(std::ceil((portalRect_.w * 0.5f + 0.5f) * float(rh_))) + 1, 0, rh_);
  auto scissor = [&] { if (portal) dev_->setScissor(sx0, sy0, std::max(1, sx1 - sx0), std::max(1, sy1 - sy0)); };
  scissor();
  dev_->bindUniformBuffer(0, frameUbo_);
  dev_->bindTexture(U_SHADOW, dev_->renderTargetDepth(shadow_));
  if (set_.pcss && set_.fx >= 3 && !set_.lowShaders) dev_->bindDepthRaw(U_GROUND, dev_->renderTargetDepth(shadow_));   // (PCSS's blocker search)
  dev_->bindTexture(U_NOISE, noise_);
  dev_->bindTexture(U_ENV, dev_->renderTargetColor(light_.interior ? envRoom_ : env_));
  dev_->bindTexture(U_TRAIL, trail_ ? dev_->renderTargetColor(trail_) : blackTex_);
  dev_->bindTexture(U_BLOOM, fine_ ? dev_->renderTargetColor(fine_) : blackTex_);   // (the terrain's uTrailFine; the bloom binds its own)
  dev_->bindTexture(U_DETAIL, detail_);
  dev_->bindTexture(U_SNOW, snowTex_);
  dev_->bindTexture(U_ROCK, rockTex_);
  dev_->bindTexture(U_SKYNOISE, skyNoise_);
  drawItems(false, 0);
  part(4);
  // sky behind everything
  dev_->gpuPass(portal ? "window view: sky + transparent" : "sky + transparent");
  if (portal) abB_ = false;
  {
    gfx::PipelineState ps;
    ps.depth = gfx::DepthTest::LessEqual; ps.depthWrite = false; ps.cull = gfx::Cull::None;
    dev_->setPipeline(ps);
    dev_->useProgram(sky_);
    mat4 inv = glm::inverse(viewProj_);
    dev_->setMat4("uInvViewProj", glm::value_ptr(inv));
    dev_->draw(emptyVi_, 3);
  }
  // transparent meshes, back to front
  if (!blend_.empty()) {
    auto dist = [](const Item* it) { vec3 c = it->kind == Item::Kind::InstMat ? it->origin : vec3(it->model[3]); return glm::dot(c, c); };
    // (a room's parts all have the room's own origin: equal distances keep the order they were given in, or its glass and
    // its floor swapped places from one frame to the next)
    std::stable_sort(blend_.begin(), blend_.end(), [&](const Item* a, const Item* b) { return a->layer != b->layer ? a->layer < b->layer : dist(a) > dist(b); });
    gfx::PipelineState ps;
    ps.blend = gfx::Blend::Alpha;
    ps.depthWrite = false;
    gfx::Program cur{};
    lastMat_ = nullptr;
    for (const Item* it : blend_) {
      // (fans.js contact shades: the snow under the crowd people multiplied toward a sky-lit blue, offset toward the camera)
      const bool shade = it->mat && it->mat->fanBase.w < -0.5f;
      const bool add = it->mat && it->mat->additive;
      ps.blend = shade ? gfx::Blend::Multiply : add ? gfx::Blend::Additive : gfx::Blend::Alpha;
      ps.depth = add ? gfx::DepthTest::LessEqual : gfx::DepthTest::Less;
      ps.depthBiasFactor = shade ? -2.f : add ? -1.f : 0.f;
      ps.depthBiasUnits = shade ? -4.f : add ? -3.f : 0.f;
      drawItem(*it, false, ps, cur);
    }
  }
  dev_->gpuPass(portal ? "window view: clouds" : "clouds");
  cloudPass();
  // resolve; the depth copy the post passes and the particles read
  dev_->gpuPass(portal ? "window view: resolve" : "resolve");
  if (msaa_ && !portal) dev_->resolve(msaa_, hdr_, rw_, rh_, true, true);
  dev_->resolve(hdr_, depthCopy_, rw_, rh_, false, true);
  dev_->bindRenderTarget(hdr_, rw_, rh_);
  dev_->bindTexture(U_DEPTH, dev_->renderTargetDepth(depthCopy_));
  dev_->gpuPass(portal ? "window view: mist" : "mist");
  scissor();
  mistPass();
  if (!plumes_.empty()) { dev_->gpuPass(portal ? "window view: snow guns" : "snow guns"); plumePass(); }
  scissor();
  dev_->gpuPass(portal ? "window view: particles + snow + glare" : "particles + snow + glare");
  particlePass();
  snowPass();
  if (!portal) glarePass();
  dev_->setScissor(0, 0, 0, 0);
  part(5);
}

void Renderer::endPortal() {
  if (inPortal_ && !(holdFrame && frameDrawn_)) scenePasses(true);
  if (inPortal_) { swapPortalTargets(); inPortal_ = false; }
  portalNext_ = false;
  clipH_ = vec3(0);
  portalRect_ = vec4(-1, -1, 1, 1);
  portalIdle_ = 0;
  if (inMirror_) { swapMirrorSet(); inMirror_ = false; }
}

// the answer of the oldest frame in the ring (non-blocking: still on the GPU, it is asked again next frame)
void Renderer::readOcclusion() {
  occFrame_++;
  const int slot = occFrame_ & 3;   // (the slot of 4 frames ago, about to be reused)
  if (occState_[slot] == 1) {
    const int r = dev_->occlusionResult(slot);
    if (r < 0) { occFrame_--; return; }   // (not there yet: this frame's queries wait; asked again next frame)
    occSeen_ = r;
    occState_[slot] = 0;
  } else occSeen_ = -1;   // (no windows drawn then: no answer)
}

void Renderer::warmUp(double seconds) {
  const auto t0 = std::chrono::steady_clock::now();
  const bool through = dev_->warm(shaders::kWarmList, warmAt_, seconds);
  warmMs_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  if (through) { warmDue_ = false; SL_INFO("[warm] the programs are ready: %.0f ms", warmMs_); }
}
void Renderer::endFrame() {
  // (holdFrame: a screen transition is covering a move: the scene passes are skipped, the HDR / bloom / AO targets
  // still hold the last frame and the final pass shows it again)
  const bool held = holdFrame && frameDrawn_;
  if (!held) { scenePasses(false); frameDrawn_ = true; }
  dev_->frame++;
  const double ts = nowMs();
  shells::frame(*dev_);   // (the shadows' shapes that were made meanwhile)
  if (stream && !held && !stream->waits()) stream->frame(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
  partMs[6] = nowMs() - ts;
  readOcclusion();
  // (the windows' picture let go of a few seconds after the last room with a view)
  if (portal_ && ++portalIdle_ > 240) freePortal();
  if (mirror_.pic && ++mirror_.idle > 240) { swapMirrorSet(); freePortal(); swapMirrorSet(); }
  if (aoLevel() > 0) ensureAo();
  bool ao = aoRaw_ && (aoLevel() > 0 || shaftsK_ > 0.001f);
  dev_->gpuPass("ao / shafts");
  if (ao && !held) aoPass();
  bool bloom = bloomOn && bloomStrength > 0;
  dev_->gpuPass("bloom");
  if (bloom && !held) bloomPass();
  dev_->gpuPass("tone map + sharpen + HUD");
  // final: tone map + grade (into the LDR target when FXAA / sharpening follow)
  const bool up = small_ && (rw_ < w_ || rh_ < h_) && !oldUp_;   // (the 3D is smaller than the screen: tone-mapped at its size, then brought up and sharpened)
  bool aa = !up && (set_.fxaa || set_.sharpen > 0);
  if (up) dev_->bindRenderTarget(small_, rw_, rh_); else if (aa) dev_->bindRenderTarget(ldr_, w_, h_); else dev_->bindRenderTarget({}, w_, h_);
  {
    gfx::PipelineState ps;
    ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None;
    dev_->setPipeline(ps);
    dev_->useProgram(final_);
    dev_->bindTexture(0, dev_->renderTargetColor(hdr_));
    dev_->bindTexture(U_BLOOM, bloom && !bloom_.empty() ? dev_->renderTargetColor(bloom_[0]) : blackTex_);
    dev_->bindTexture(U_AO, ao ? dev_->renderTargetColor(aoTex_) : white_);
    dev_->setFloat("uExposure", light_.exposure);
    dev_->setInt("uToneMap", light_.toneMap >= 0 ? light_.toneMap : set_.toneMap);
    vec4 p1(bloom ? bloomStrength * 0.42f : 0.f, fx.vignette, fx.streaks, fx.flash);
    vec4 p2(fx.hit, float(time_), ao && aoLevel() > 0 ? (dbgAoView_ ? 2.f : 0.85f) : 0.f, ao ? shaftsK_ * 0.07f : 0.f);
    vec4 p3(float(set_.grade), float(w_) / float(h_), set_.fx >= 1 && !up ? 1.f : 0.f, aa ? 1.f : 0.f);
    dev_->setVec4("uPost", glm::value_ptr(p1));
    dev_->setVec4("uPost2", glm::value_ptr(p2));
    dev_->setVec4("uPost3", glm::value_ptr(p3));
    dev_->setVec3("uSunCol", glm::value_ptr(sunCol_));
    const vec4 pH = partOf(rw_, rh_, tw_, th_), pB = bloom_.empty() ? vec4(1) : partOf(bloomSize_[0].first, bloomSize_[0].second, bloomFull_[0].first, bloomFull_[0].second), pA = ao ? partOf(aw_, ah_, atw_, ath_) : vec4(1);
    dev_->setVec4("uPart", glm::value_ptr(pH)); dev_->setVec4("uPartBloom", glm::value_ptr(pB)); dev_->setVec4("uPartAO", glm::value_ptr(pA));
    dev_->setFloat("uUpscale", !up && (rw_ < w_ || rh_ < h_) ? 1.f : 0.f);
    dev_->draw(emptyVi_, 3);
    if (up) {
      dev_->bindRenderTarget(ldr_, w_, h_);
      dev_->setPipeline(ps);
      dev_->useProgram(upscale_);
      dev_->bindTexture(0, dev_->renderTargetColor(small_));
      vec2 ratio(float(rw_) / float(w_), float(rh_) / float(h_));
      dev_->setVec2("uRatio", glm::value_ptr(ratio));
      const vec2 used{float(rw_), float(rh_)};
      dev_->setVec2("uUsed", glm::value_ptr(used));
      dev_->draw(emptyVi_, 3);
      dev_->bindRenderTarget({}, w_, h_);
      dev_->setPipeline(ps);
      dev_->useProgram(crisp_);
      dev_->bindTexture(0, dev_->renderTargetColor(ldr_));
      dev_->setFloat("uSharpen", 0.87f);
      dev_->setFloat("uDither", set_.fx >= 1 ? 1.f : 0.f);
      dev_->draw(emptyVi_, 3);
    }
    if (aa) {
      dev_->bindRenderTarget({}, w_, h_);
      dev_->setPipeline(ps);
      dev_->useProgram(fxaa_);
      dev_->bindTexture(0, dev_->renderTargetColor(ldr_));
      vec2 t(1.f / float(w_), 1.f / float(h_));
      dev_->setVec2("uTexel", glm::value_ptr(t));
      // (a reduced 3D resolution gets a firmer contrast-adaptive sharpen after its upscale, RCAS-style)
      dev_->setFloat("uSharpen", std::min(1.f, set_.sharpen + (rw_ < w_ ? 0.25f * (1.f - float(rw_) / float(w_)) / 0.4f : 0.f)));
      dev_->setFloat("uAA", set_.fxaa ? 1.f : 0.f);
      dev_->draw(emptyVi_, 3);
    }
  }
  // HUD
  if (!hudVerts_.empty()) {
    gfx::PipelineState ps;
    ps.depth = gfx::DepthTest::Off; ps.depthWrite = false; ps.cull = gfx::Cull::None; ps.blend = gfx::Blend::Alpha;
    dev_->setPipeline(ps);
    dev_->useProgram(hud_);
    vec2 scr = vec2(float(w_), float(h_));
    dev_->setVec2("uScreen", glm::value_ptr(scr));
    dev_->replaceBuffer(hudVbo_, hudVerts_.data(), hudVerts_.size() * sizeof(float));
    dev_->draw(hudVi_, uint32_t(hudVerts_.size() / 6));
  }
  dev_->gpuPass("UI");
  lastDraws_ = dev_->drawCallsThisFrame();
  lastTris_ = dev_->trianglesThisFrame();
  if (TRILOG) triReport();
}

// ---------------------------------------------------------------- HUD
void Renderer::hudRect(float x, float y, float w, float h, const vec4& c) {
  const float v[6][2] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y}, {x + w, y + h}, {x, y + h}};
  for (auto& p : v) { hudVerts_.insert(hudVerts_.end(), {p[0], p[1], c.x, c.y, c.z, c.w}); }
}

void Renderer::hudText(float x, float y, float scale, const vec4& c, const std::string& text) {
  static char buf[60000];
  int quads = stb_easy_font_print(0, 0, const_cast<char*>(text.c_str()), nullptr, buf, sizeof buf);
  const float* q = reinterpret_cast<const float*>(buf);
  for (int i = 0; i < quads; i++) {
    const float* v0 = q + i * 16;
    float px[4], py[4];
    for (int k = 0; k < 4; k++) { px[k] = x + v0[k * 4] * scale; py[k] = y + v0[k * 4 + 1] * scale; }
    const int tri[6] = {0, 1, 2, 0, 2, 3};
    for (int t : tri) hudVerts_.insert(hudVerts_.end(), {px[t], py[t], c.x, c.y, c.z, c.w});
  }
}

float Renderer::hudTextWidth(const std::string& text, float scale) {
  return float(stb_easy_font_width(const_cast<char*>(text.c_str()))) * scale;
}

} // namespace sl
