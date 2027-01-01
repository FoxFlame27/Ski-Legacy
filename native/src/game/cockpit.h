// The instruments of the car you drive. Every model brings its own cockpit and its own emblem on the wheel's hub; what
// they show is drawn here, in the places their screens and dials really are: needles, digits, gear, warning lamps, the
// speed limit, a moving map of the roads and the mountain round you, each car in its maker's own manner (the GTI's and
// the RS 6's digital cockpits, the BMW's hexagon scales, the Model 3's one big screen, the Yaris's and the SLS's real
// dials, the Huracan's arch, the e-tron GT's power meter, the GLS's wide glass, the Taycan's curved one: its whole
// inside is a model of its own, Dec 31 2026).
// The still part of a screen is a texture painted once (canvas2d); what moves is one small batch of quads a frame.
#pragma once
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "game/vehicles.h"
#include <array>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sl {
class World;
class Canvas2D;
struct CarDyn;

class Cockpit {
public:
  struct State {
    dvec3 pos{0};
    double yaw = 0, speed = 0, rpm = 0, load = 0, brake = 0, lat = 0, along = 0, slip = 0, damage = 0, boost = 0, steer = 0;
    char gear = 'P';
    int gi = 0;
    bool lights = false, hand = false, crashed = false;
    double start = 9;        // s since you got in
    double hour = 12;
    const CarDyn* dyn = nullptr;
    /// (Dec 31 2026, the user: "make all screens function too") what the weather page shows, and the key that turns the pages
    std::string weather, later, key;
    double wind = 0, snow = 0, wet = 0, icy = 0, clock = 0;   // (clock: s, real time)
    /// the helicopter's (pitch + nose down, roll + right side down, heading 0 .. 2 pi clockwise from north, heights in metres above the sea)
    struct Air { double pitch = 0, roll = 0, heading = 0, alt = 0, agl = 0, climb = 0, rotor = 0, power = 0, fuel = 0.8; bool landed = true; } air;
  };
  Cockpit(VehicleModels& m, const World& w, const Transport& t);
  ~Cockpit();
  /// the car's own instruments made ready (once per car; quick when it is the same one again); vm: its full-detail
  /// model, null when it has only the one
  void use(const std::string& car, const VehicleModel* vm);
  /// (a worker thread, VehicleModels::fetchFull) the same instruments made beside the game; ready(): what all cars share, before it
  void prepare(const std::string& car, const VehicleModel* vm, gfx::Device& dev, AssetManager* assets);
  void ready();
  /// the centre screen's next page: the map, your trip, the car, the weather (every car; kept from car to car)
  void nextPage() { page_ = (page_ + 1) % PAGES; turned_ = 0; }
  int page() const { return page_; }
  void update(double dt, const State& s);
  /// M: the car's frame; wheelTurn: the steering wheel's angle as drawn
  void draw(Renderer& r, const glm::dmat4& M, double wheelTurn, bool fromSeat = true);

private:
  enum Col : uint8_t { White, Grey, Dim, Accent, Accent2, Red, Green, Amber, Dark, Road, Main, Line, NCOL };
  enum Icon : uint8_t { Lamp, Hand, Motor, Frost, Arrow, Pump, Cell, Skid, NICON };
  enum { LAYERS = 6 };
  struct Screen { vec3 o, R, U, N; float bend = 0; };   // (bend: its sides come towards you by bend * a^2)
  struct Glyph { vec2 u0{0}, u1{0}; float w = 0, adv = 0; };
  struct Look {   // one car's instruments
    std::vector<std::shared_ptr<Model>> inside;   // (a car whose whole inside is a model of its own: seen from its seats only)
    std::shared_ptr<Model> insideWheel;           // its steering wheel, round its centre
    Screen s[20];
    std::shared_ptr<Model> panels;            // the glass and the painted faces
    std::shared_ptr<Model> badge;   // (on insideWheel's hub)
    std::shared_ptr<Model> trim, wheelTrim;   // (the Model 3: vents, seams, the steering wheel's scroll wheels; the RS 6: the rings on its hub)
    std::array<vec3, NCOL> col;
    vec3 ambient{0};
    dvec3 lampA{0}, lampB{0};
    vec3 mid{0}, eye{0}, steerC{0}, steerAxis{0, -0.4f, 0.9f};
    std::vector<gfx::Texture> tex;
    float day = 1.2f, night = 0.42f;
  };
  struct Vtx { vec3 p; vec2 uv; };
  struct Seg { float x0, z0, x1, z1; uint8_t kind; };   // 0 contour, 1 every fourth contour, 2 small road, 3 main road

  void atlas();
  void buffers();
  Look build(int kind, const VehicleModel* vm, gfx::Device& dev, AssetManager* assets) const;
  void ownInside(Look& L, const char* car, AssetManager& assets) const;
  void tesla(Look& L, gfx::Device& dev) const;
  void rings(Look& L, const VehicleModel& vm, gfx::Device& dev) const;
  // drawing (metres on the screen's face from its middle: a to the right, b up)
  void on(const Screen& s, float proud = 0.0016f) { cur_ = s; proud_ = proud; }
  vec3 at(float a, float b, int layer) const { return cur_.o + cur_.R * a + cur_.U * b + cur_.N * (proud_ + cur_.bend * a * a + 0.0004f * float(layer + 1)); }
  void quad(int layer, Col c, const vec2 (&p)[4], const vec2 (&uv)[4]);
  void rect(int layer, Col c, float a0, float b0, float a1, float b1);
  void line(int layer, Col c, vec2 p, vec2 q, float w);
  void arc(int layer, Col c, vec2 m, float r0, float r1, float t0, float t1);
  void needle(int layer, Col c, vec2 m, float t, float r0, float r1, float w0, float w1);
  void disc(int layer, Col c, vec2 m, float r);
  void icon(int layer, Col c, Icon i, vec2 m, float size, float turn = 0);
  float text(int layer, Col c, const std::string& s, vec2 p, float h, int align = 1, int font = 1, float slant = 0);
  void number(int layer, Col c, int v, vec2 p, float h, int align = 1, float slant = 0) { text(layer, c, std::to_string(v), p, h, align, 2, slant); }
  void path(int layer, Col c, const std::vector<vec2>& pts, float t0, float t1, float w);
  void limitSign(vec2 p, float r);
  void air(const char* clock);              // the helicopter's gauges
  void turned(int layer, Col c, const std::string& s, vec2 m, float r, float t, float h);   // written round a dial
  void lamps(vec2 p, float size, float gap);
  void map(float a0, float b0, float a1, float b1, float across, float w, Col edge = Dark, Col me = Accent);
  void gatherMap(double dt);
  void pages(float a0, float b0, float a1, float b1);        // the page in place of the map
  void tabs(float a0, float b0, float a1, Col back);         // the names of the pages along its foot, the key
  std::string gearText() const;

  VehicleModels& models_;
  const World& world_;
  const Transport& t_;
  std::string car_;
  std::vector<std::pair<std::string, Look>> looks_;
  std::vector<std::pair<std::string, Look>> coming_;   // (made beside the game, not used yet)
  std::mutex comingM_;
  Look* look_ = nullptr;
  int kind_ = -1;

  gfx::Texture atlas_;
  std::array<Glyph, 128> font_[3];
  std::array<Glyph, NICON> icons_;
  Glyph disc_, solid_, soft_;
  bool made_ = false;

  std::vector<Vtx> ink_[LAYERS][NCOL];
  std::shared_ptr<Model> batch_;
  gfx::Buffer vbo_, ibo_;
  gfx::VertexInput vi_;
  std::vector<uint8_t> bytes_;
  Screen cur_{};
  float proud_ = 0;

  State s_;
  static constexpr int PAGES = 4;
  int page_ = 0;
  double turned_ = 9;
  double tripT_ = 0, top_ = 0, logT_ = 0;
  std::vector<float> log_;   // (the speed every 1.5 s, the last three minutes)
  double rpm_ = 0, kmh_ = 0, power_ = 0, boost_ = 0, fade_ = 0, sweep_ = 0, tick_ = 0, trip_ = 0, blink_ = 0, use_ = 8;
  int shown_ = 0, limit_ = 0, temp_ = 0;
  float gx_ = 0, gz_ = 0;
  // the map round you: contour lines every 25 m of height and the roads, gathered over a few frames
  std::vector<Seg> segs_, next_;
  std::vector<float> grid_;
  dvec2 mapC_{1e9}, nextC_{0};
  int gridAt_ = -1;
};

} // namespace sl
