// The tow truck on a job (Jan 1 2027, the user: "they also don't actually get towed away in the towing truck, fix this"):
// it comes along the road with its amber lamps flashing, goes past the broken car on the free side (or has it pulled to
// the edge first when it lies across the road), stops in front of it, puts its ramps down, winches the car up onto its
// bed and drives off with it. Until then the car simply disappeared as soon as nobody looked.
// The truck: the 508 D recovery truck from the Autohaus yard (src/game/towtruck.js): nose +z, 7.7 m long, 2.7 m wide.
#pragma once
#include "core/math.h"
#include "game/vehicles.h"
#include <functional>
#include <memory>
#include <vector>

namespace sl {
class World;
class Transport;
class Renderer;
class Shapes;
struct Model;
struct Collider;

class TowTruck {
public:
  World* world = nullptr;
  const Transport* transport = nullptr;
  Shapes* shapes = nullptr;
  std::function<std::shared_ptr<Model>()> model;   // (asked for once, when it is first needed)

  enum class Phase : uint8_t { Off, Coming, Clear, Pass, Back, Ramps, Line, Winch, Fold, Leave };
  Phase phase = Phase::Off;
  /// a job: the car as it stands (car -> world), its length and width; eye, look: the camera. False: no road near enough
  bool start(const glm::dmat4& car, double len, double wid, const dvec3& eye, const vec3& look);
  /// where the car stands now, until it is on the hook: somebody may have pushed it aside since the truck set out
  void carStands(const glm::dmat4& car);
  void step(double dt, const dvec3& eye, const std::vector<Obb>& others);
  /// the car is on the hook: where it is now; before that it is still yours to get into
  bool holds() const { return phase == Phase::Clear || (phase >= Phase::Line && phase <= Phase::Leave && !empty_); }
  const glm::dmat4& carM() const { return car_; }
  bool on() const { return phase != Phase::Off; }
  /// gone with the car, out of your sight
  bool finished() const { return done_; }
  /// you drove off with it yourself: the truck leaves without it
  void sendOff();
  void stop() { phase = Phase::Off; done_ = false; }
  double x = 0, y = 0, z = 0, yaw = 0, v = 0;
  Obb box() const { return {x, z, yaw, HALF_W, HALF_L}; }
  /// where the traffic that comes the other way waits while it goes past the car and those behind it: from some seconds before
  /// it pulls out (false: nobody has to)
  bool gate(Obb& o) const;
  double reach() const { return std::hypot(x - at0_.x, z - at0_.z); }
  void fillColliders(std::vector<Collider>& out) const;
  void draw(Renderer& r, const dvec3& cam, double time, double night);

  static constexpr double HALF_L = 3.85, HALF_W = 1.33, DECK = 1.27, BED_Z = -1.21;
private:
  struct P { double x, y, z, s; };
  std::vector<P> way_;            // the road's middle the way it drives, every 2 m
  double s_ = 0, sCar_ = 0, lat_ = 0, t_ = 0, T_ = 1, age_ = 0, stuck_ = 0;
  double passLat_ = 0, endLat_ = 0, stand_ = 0, on_ = 0, out_ = 1e9, carHalf_ = 2.4, carWide_ = 1, u_ = 0, ramp_ = 0, gateT_ = 0, held_ = 0;
  bool empty_ = false, lined_ = false, go_ = false, done_ = false, flip_ = false, tried_ = false;
  dvec3 at0_{0};
  glm::dmat4 car_{1}, from_{1}, to_{1};
  double pitch_ = 0, roll_ = 0;
  std::shared_ptr<Model> truck_;
  void at(double s, dvec3& p, dvec2& d) const;
  void place(double ds);
  void along(double px, double pz, double& s, double& l) const;   // (a place beside its way: how far along, how far right of the middle)
  glm::dmat4 truckM() const;
  glm::dmat4 carAt(double z) const;   // the car on the ground, the ramps or the bed, its middle z along the truck
  glm::dmat4 standing(double px, double pz, double yaw, double hint) const;
  double lateral(double s) const;
  void mix(double k);
  double line() const;   // as far as it drives in its own lane, until the other one is free
  bool closing() const;  // it needs the other lane now, or in a moment
  void look(const std::vector<Obb>& others, bool& queue, bool& clear) const;   // who stands behind the car, and is the other lane empty?
  double plan(const glm::dmat4& car);   // where it stops, which side it goes past on; gives how far off the road's middle the car is
  void haul(double k);
};
}
