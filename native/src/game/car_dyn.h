// What makes one car drive unlike another: its engine (torque over the revs, idle, red line), its gearbox (every gear's
// overall ratio, the shift time), where its weight sits, which axles pull; and the tyres' grip on each surface, the
// same table for your car (game/drive) and the cars in the traffic (game/traffic).
#pragma once
#include <string>

namespace sl {

struct CarDyn {
  const char* name;
  bool electric;
  int gears;
  double ratio[9];                 // gear x final drive (the gearbox's own steps)
  double idle, red;                // rpm (an electric car: the motor's top speed)
  double torque, power;            // N m, W at the crank
  double peakLo, peakHi;           // rpm: full torque from .. to (before it builds up, after it breathes out)
  double lag;                      // s the turbo needs to come up (0: none)
  double shift;                    // s a gear change takes
  double wheel;                    // m, the driven wheel's radius
  double front;                    // share of the weight on the front axle
  double hcg;                      // m, centre of gravity over the road
  double split;                    // share of the drive at the front axle
  double stall;                    // rpm the clutch / converter lets it launch from at full throttle

  /// N m at `rpm`, full throttle, the turbo up
  double torqueAt(double rpm) const;
  /// N at the tyres in gear `gi` at v m/s, full throttle
  double thrust(int gi, double rpm) const { return torqueAt(rpm) * ratio[gi] * 0.88 / wheel; }
  double rpmAt(int gi, double v) const { return v / wheel * ratio[gi] * 60 / 6.283185307179586; }
};

/// a car's figures by its model name ("car_audi_rs6", with or without _full); a plain family car's if it has none
const CarDyn& carDyn(const std::string& name);

/// a surface under a tyre
struct Grip {
  double mu;      // the most a tyre holds, x its load
  double roll;    // rolling / ploughing resistance, x its load
  double rough;   // how much it shakes the car
  double stiff;   // how sharply the tyre answers a slip angle
  double deep;    // 0..1 loose snow the tyres have to push aside (its drag rises with the speed)
  double snow;    // 0..1 how much of what you hear and throw up is snow
  double tar;     // 1 on the ploughed road, 0 off it
};
enum class Ground { Road, Shoulder, Snow, Piste };
/// icy: 0..1 (weather.h) an iced-over road: a little less grip, never a skating rink
Grip gripOf(Ground g, double icy);
/// g eased toward `to` (the tyres roll from one surface onto the next, they are never switched)
void gripToward(Grip& g, const Grip& to, double k);
/// how fast a bend of `latAccel` m/s2 at the planned speed may still be driven: x on the planned speed (1 on a dry road)
double bendFactor(double icy);
/// the braking / pulling away a careful driver uses, x (1 on a dry road)
double paceFactor(double icy);

} // namespace sl
