// The player's body: player.js's feed of the skier rig (update(): the rig state from the controller, every frame),
// the models (main.js makeRig: your character's _rigged / _anims, the equipped skis, the poles) and drawing.
#include "world/lifts.h"
#include "world/drag_gear.h"
#include "world/snowtrails.h"
#include "game/pageexport.h"
#include "player/body_check.h"
#include "player/skier_rig.h"
#include "player/stick_glove.h"
#include "player/fp_hands.h"
#include "player/outfits.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/renderer.h"
#include "player/player.h"
#include "world/world.h"
#include "engine/mesh_kit.h"
#include <chrono>
#include <cstdio>
#include <unordered_map>

namespace sl {
using namespace three;

namespace {
constexpr double FOOT_LOOK = 0.42;   // (rad) on foot in first person: from this far down on your own body is drawn
std::unordered_map<std::string, std::shared_ptr<RigModel>>& rigModels() { static std::unordered_map<std::string, std::shared_ptr<RigModel>> m; return m; }
std::unordered_map<std::string, std::shared_ptr<RigGear>>& rigGears() { static std::unordered_map<std::string, std::shared_ptr<RigGear>> m; return m; }
/// (Dec 27, "the shoulders are so bulky") the padded jackets a size smaller: the sleeve drawn in round the arm's own
/// bone, most at the shoulder and the upper arm, nothing at the glove; the chest a little flatter; and the arms hung a
/// little closer to the body (the shoulder joint moved in, the mesh with it). Made in the pose the mesh was modelled in.
struct Slim { double shoulder, upper, fore, chest, width, in; };   // what is left of the sleeve's radius, of the chest's depth and width; metres the joint moves in
void slimJacket(Model& md, std::vector<float>& vb, const Slim& k) {
  const Skin& sk = md.skins[0];
  auto jointOf = [&](const char* n) { const int node = md.findNode(n); for (size_t j = 0; j < sk.joints.size(); j++) if (sk.joints[j] == node) return int(j); return -1; };
  auto at = [&](int j) { return dvec3(glm::inverse(glm::dmat4(sk.inverseBind[size_t(j)]))[3]); };   // (where the joint was when the mesh was bound to it)
  const int sp = jointOf("Spine"), sp1 = jointOf("Spine01"), sp2 = jointOf("Spine02");
  if (sp < 0 || sp1 < 0 || sp2 < 0) return;
  const dvec3 top = at(sp), low = at(sp2);
  int arm[2], fore[2], hand[2];
  for (int s = 0; s < 2; s++) {
    const std::string side = s ? "Right" : "Left";
    arm[s] = jointOf((side + "Arm").c_str()); fore[s] = jointOf((side + "ForeArm").c_str()); hand[s] = jointOf((side + "Hand").c_str());
    if (arm[s] < 0 || fore[s] < 0 || hand[s] < 0) return;
  }
  auto ss = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return t * t * (3 - 2 * t); };
  const double unit = glm::distance(at(arm[0]), at(hand[0])) > 10 ? 100 : 1;   // (a metre in the space the mesh was bound in)
  for (size_t v = 0; v + 16 <= vb.size(); v += 16) {
    float* q = &vb[v];
    dvec3 p(q[0], q[1], q[2]);
    double wTorso = 0;
    for (int i = 0; i < 4; i++) { const int j = int(q[8 + i]); if (j == sp || j == sp1 || j == sp2) wTorso += q[12 + i]; }
    // the chest and the back: flatter from the waist up, about the spine
    if (wTorso > 0) {
      const double up = ss(low.y - 0.05 * unit, low.y + 0.16 * unit, p.y) * (1 - ss(top.y + 0.10 * unit, top.y + 0.19 * unit, p.y));
      p.z = low.z + (p.z - low.z) * (1 - (1 - k.chest) * up * wTorso);
      p.x = low.x + (p.x - low.x) * (1 - (1 - k.width) * up * wTorso);
    }
    for (int s = 0; s < 2; s++) {
      const dvec3 a = at(arm[s]), e = at(fore[s]), h = at(hand[s]), ax = glm::normalize(h - a);
      const double t = glm::dot(p - a, ax), len = glm::distance(a, h), el = glm::dot(e - a, ax);
      // (from 9 cm inside the shoulder joint, where the sleeve is set in, to the cuff)
      const double on = ss(-0.09 * unit, 0.01 * unit, t) * (1 - ss(len - 0.10 * unit, len - 0.02 * unit, t));
      if (on <= 0) continue;
      const dvec3 c = a + ax * std::clamp(t, 0.0, len), r = p - c;
      if (glm::length(r) > 0.30 * unit) continue;
      const double left = k.shoulder + (k.upper - k.shoulder) * ss(0.0, 0.07 * unit, t) + (k.fore - k.upper) * ss(el - 0.05 * unit, el + 0.10 * unit, t);
      p = c + r * (1 - (1 - left) * on);
    }
    q[0] = float(p.x); q[1] = float(p.y); q[2] = float(p.z);
  }
  // the shoulder joints moved in (nodes; the clips' own keys for them follow in moveArms)
  for (int s = 0; s < 2; s++) {
    Node& nd = md.nodes[size_t(sk.joints[size_t(arm[s])])];
    const float l = glm::length(nd.t);
    if (l > 5) nd.t *= float(1 - k.in * 100 / l);   // (the skeletons are in centimetres)
  }
}
/// the characters' clips carry the arm joints' places too (always the same one): the new one
void moveArms(Model& anims, const Model& body) {
  for (AnimClip& c : anims.clips)
    for (AnimChannel& ch : c.channels) {
      if (ch.path != AnimChannel::Path::T || (ch.node != "LeftArm" && ch.node != "RightArm")) continue;
      const int n = body.findNode(ch.node);
      if (n < 0) continue;
      const vec3 t = body.nodes[size_t(n)].t;
      for (size_t i = 0; i + 2 < ch.values.size(); i += 3) { ch.values[i] = t.x; ch.values[i + 1] = t.y; ch.values[i + 2] = t.z; }
    }
}
} // namespace

std::shared_ptr<RigModel> rigModel(AssetManager& assets, const std::string& charId, const SkierRig::Ground& ground, const std::string& fileIn,
                                   const std::string& animsIn) {
  const std::string file = fileIn.empty() ? charId + "_rigged" : fileIn, animsName = animsIn == "-" ? charId + "_anims" : animsIn;
  auto& cache = rigModels();
  // (by the file it comes from: the skiers on the slopes go by the same names as your own two. Kept by the name alone,
  // whoever changed from the man to the woman in the menu got the passer-by's body, all three of its copies at once,
  // the light patches of one coming through the other. Dec 30 2026, the user's picture: "why does she look so bugged out")
  const std::string who = charId + "|" + file + "|" + animsName;
  auto it = cache.find(who);
  if (it != cache.end()) return it->second;
  ModelLoadOptions oc;
  oc.maxTextureSize = 1024;
  // (your own two, seen from a few metres all game long: their 2048 px colour map, +17 MB each; the others on the slopes
  // keep 1024 px)
  const bool mine = file == "skier_drip_rigged" || file == "skier_blue_rigged", shell = file.rfind("skier_own_", 0) == 0;
  if (mine || cache.empty()) oc.colorTextureSize = 2048;
  oc.keepCpu = true;   // (the measurements read the skinned vertices; the outfits the albedo)
  // (your own two down jackets the most; the shell jackets on the slopes a little)
  static const bool full = std::getenv("SKI_LEGACY_FULLJACKET") != nullptr;   // (as they were, for comparing)
  if (!full && mine) oc.reshape = [](Model& m, std::vector<float>& v) { slimJacket(m, v, {0.68, 0.70, 0.83, 0.86, 0.92, 0.036}); };
  else if (!full && shell) oc.reshape = [](Model& m, std::vector<float>& v) { slimJacket(m, v, {0.82, 0.80, 0.86, 0.94, 0.97, 0.014}); };
  auto body = assets.loadFile(assets.modelPath(file), file + "#rig", oc);
  ModelLoadOptions oa;
  oa.maxTextureSize = 16;
  std::shared_ptr<Model> anims = animsName.empty() ? nullptr : assets.model(animsName, oa);
  if (body && anims && oc.reshape) moveArms(*anims, *body);
  auto m = std::make_shared<RigModel>();
  if (!body || !m->build(body, anims.get(), [&](double x, double z, double y) { return ground(x, z, y); })) {
    SL_WARN("rig: %s could not be built", charId.c_str());
    cache[who] = nullptr;
    return nullptr;
  }
  m->bindSkiClips(SkiClips::get(assets));
  SL_INFO("rig %s: %zu bones, legs %.3f m, arms %.3f m, hips +-%.3f, back %.3f / seat %.3f, clips %s", charId.c_str(), m->bones.size(), m->legLen, m->armLen,
          m->hipHalfW, m->backDepth, m->seatDepth, m->hasClips ? "idle / walk / run" : "none");
  cache[who] = m;
  return m;
}

std::shared_ptr<RigModel> rigModelApart(AssetManager& assets, const std::string& charId, const std::string& file) {
  ModelLoadOptions o;
  o.maxTextureSize = 1024;
  o.keepCpu = true;
  auto body = assets.loadFile(assets.modelPath(file), file + "#rig", o);
  auto m = std::make_shared<RigModel>();
  if (!body || !m->build(body, nullptr, [](double, double, double) { return 0.0; })) { SL_WARN("rig: %s could not be built", charId.c_str()); return nullptr; }
  m->bindSkiClips(SkiClips::get(assets));
  body->images.clear();
  return m;
}

std::shared_ptr<RigGear> rigGear(AssetManager& assets, const std::string& skiModel, bool poles) {
  std::string key = skiModel + (poles ? "|poles" : "");
  auto& cache = rigGears();
  auto it = cache.find(key);
  if (it != cache.end()) return it->second;
  ModelLoadOptions o;
  o.maxTextureSize = 512;
  if (cache.empty()) o.colorTextureSize = 2048;   // (the first skis loaded are yours, under the camera: +21 MB)
  o.keepCpu = true;
  o.lodRatios = {0.22f, 0.045f};   // (a pair is 30,000 triangles: for the ones at your feet; fifteen racers' at the start were half a million)
  std::shared_ptr<Model> ski = skiModel.empty() ? nullptr : assets.loadFile(assets.modelPath(skiModel), skiModel + "#rig", o);
  if (!ski && !skiModel.empty()) ski = assets.loadFile(assets.modelPath("ski_rental"), "ski_rental#rig", o);
  ModelLoadOptions po;
  po.lodRatios = {0.25f, 0.06f};
  std::shared_ptr<Model> pole = poles ? assets.model("ski_pole", po) : nullptr;
  auto g = std::make_shared<RigGear>();
  g->build(ski, pole);
  cache[key] = g;
  return g;
}

bool PlayerSkier::load(AssetManager& assets, const std::string& colour, const std::string& skiModel) {
  showT_ = 0;
  // (measured at the village plaza, like the JS's first rig at the origin)
  auto m = rigModel(assets, "skier_" + colour, [](double, double, double) { return 0.0; });
  if (!m) return false;
  model_ = m; woman_ = colour == "blue";
  StickGlove::shared().prepare(*m);
  gear_ = rigGear(assets, skiModel, true);
  rig = SkierRig();
  rig.init(model_, gear_, true, true, [](double, double, double) { return 0.0; });
  gen_++;
  dressed_.reset();
  lookKey_.clear(); wornKey_.clear(); dressing_.reset();
  return true;
}

// player.js update(): the rig state, every frame
void PlayerSkier::update(double dt, Player& p, World& world) {
  if (!rig.ready()) return;
  rig.setGround([&world](double x, double z, double y) { return world.standHeight(x, z, y); });
  if (cine.on) {   // (cinecam.js poseRig: the cinematic's pose, the head shown, the gear in world space)
    if (cine.ground) rig.setGround(cine.ground);
    rig.setCarry(false);
    rig.setSkisVisible(cine.skis);
    rig.setHeadHidden(false);
    rig.polesHidden = false;
    if (cine.snap) { cine.snap = false; rig.snapPose(); }
    p.polePlants.clear();
    rig.rootPos = cine.pos;
    rig.update(std::max(1e-4, dt * cine.dtScale), cine.st);
    eyeRigOk = false;
    rig.writePose(pose_);
    return;
  }
  if (!p.dollPose) p.dollPose = [this, &p](DollPose& o) {
    if (!rig.ready() || bed.on || cine.on || showcase || p.fpRig.ok == false) return false;
    rig.readDoll(o);
    const V3 d = V3(p.pos) - rig.rootPos;   // (the picture runs a step behind the physics)
    if (glm::length(d) > 3) return false;
    for (V3* q : {&o.pelvis, &o.chest, &o.head}) *q += d;
    for (int i = 0; i < 2; i++) for (V3* q : {&o.hip[i], &o.knee[i], &o.ankle[i], &o.toe[i], &o.sh[i], &o.el[i], &o.hand[i], &o.tip[i], &o.tail[i]}) *q += d;
    return true;
  };
  RigState& st = state;
  st = RigState{};
  const double sp = p.speed();
  // skis on the feet or strapped to the back (setSkisOn), shown when owned; a gondola's rack takes them while riding
  const bool atDoor = sheltered && p.mode == PlayerMode::Walk;   // (in a room: skis and poles stay in the rack at the door)
  rig.setCarry(p.hasSkis && !p.skisOn && !atDoor);
  bool skisShown = p.hasSkis && !bed.on && !atDoor && (p.mode != PlayerMode::Sit || skisInRide || sled || rack > 0);
  rig.setSkisVisible(skisShown);
  if (!car.on) carFrames_ = 0;
  else if (carFrames_ == 0) rig.snapPose();   // (into the seat at once: no standing up out of the roof while the poses blend)
  if (p.teleportCount != lastTeleport_) { lastTeleport_ = p.teleportCount; rig.snapPose(); }
  switch (p.mode) {
    case PlayerMode::Walk: st.mode = sp > 0.1 ? RigMode::Walk : RigMode::Idle; break;
    case PlayerMode::Ski: st.mode = RigMode::Ski; break;
    case PlayerMode::Fall: st.mode = RigMode::Fall; break;
    case PlayerMode::Sit: st.mode = RigMode::Sit; break;
  }
  st.heading = p.heading + (p.mode == PlayerMode::Ski ? p.yawFx : 0);
  st.crouch = three::clamp(p.crouch + p.absorb + 0.55 * squat, -0.2, 1.1);
  st.lean = p.lean; st.hasEdge = true; st.edge = p.edge; st.tuck = p.tuck; st.plow = p.plow; st.skid = p.skidYaw;
  st.speed = sp;
  st.hasNormal = true;
  st.normal = p.air ? UP : normalize(V3(p.normal));
  st.air = p.air;
  st.rattle = p.mode == PlayerMode::Ski || p.mode == PlayerMode::Fall ? p.rattle() : 0;
  st.flip = p.mode == PlayerMode::Ski ? p.flip : 0;
  st.hasFlipHeading = true; st.flipHeading = p.airTravel();
  // (player.js: the grab and the spin arms follow the trick in the air and ease out after a touchdown)
  grabVis_ = p.air ? p.tricks.grab : std::max(0.0, grabVis_ - dt / 0.12);
  spinVis_ = p.air ? p.tricks.spinVel : spinVis_ * std::exp(-dt * 12);
  st.grabType = GrabType(p.tricks.grabType);
  st.grab = p.mode == PlayerMode::Ski ? grabVis_ : 0;
  st.spinVel = p.mode == PlayerMode::Ski ? spinVis_ : 0;
  st.charge = p.charging && !p.air ? p.charge : 0;
  towW_ += std::clamp((p.towed ? 1.0 : 0.0) - towW_, -dt / 0.5, dt / 0.7);
  st.tow = p.mode == PlayerMode::Ski && !p.air ? towW_ * towW_ * (3 - 2 * towW_) : 0;
  // first person (player.js: view first and not watching a crash): the head folded away, the eye the camera
  const bool fp = p.firstPerson() && !forceThird;
  if (p.mode == PlayerMode::Ski && !p.air) {   // (the skis taken off or put on by hand; the hand going back for a button lift's stick)
    st.change = p.changeK(); st.changeOff = p.changingOff();
    st.reach = reach; st.reachP = V3(reachP); st.reachDn = V3(reachDn); st.drawn = drawn; st.polesOne = polesOne;
  }
  // (on foot. Dec 31 2026, the user: "why don't you see your own body when you look down in 1st person mode": there was only its
  // shadow, since a picture of Dec 25 with the jacket's torn shoulders in front of the eye. Whole now, its arms on: nothing of
  // it is in view until you look down, and then it is all there)
  footEyes_ = fp && p.mode == PlayerMode::Walk && !bed.on && !car.on && !showcase && !cine.on;
  footBody_ = footEyes_ && -p.lookPitch() > (footBody_ ? FOOT_LOOK - 0.08 : FOOT_LOOK);
  st.fpBody = fp && ((st.tow > 0.02 && p.fpBack < 0.14) || (p.liftSeat && p.mode == PlayerMode::Sit) || st.change >= 0 || st.reach > 0.02 || footEyes_);
  st.lookYaw = fp ? p.lookYaw() * 0.5 : 0.95 * glance;   // (the look back over the left shoulder for the chair)
  st.lookPitch = fp ? p.lookPitch() * 0.4 : 0;
  st.hasSeat = p.mode == PlayerMode::Sit;
  st.ease = st.hasSeat && p.liftSeat;
  st.ownSeat = st.hasSeat && (seatHeadHidden || (fp && p.liftSeat));
  st.step = step;
  st.seat = V3(p.renderPos);
  if (p.mode == PlayerMode::Sit && sled) { st.hasSled = true; st.sled = sledShape; }
  else if (p.mode == PlayerMode::Sit && trainSeat > 0) { st.hasBench = true; st.bench.back = -0.20; st.bench.front = 0.25; st.bench.floorY = p.renderPos.y - trainSeat; st.bench.recline = 0; st.bench.wall = trainWall; }
  else if (p.mode == PlayerMode::Sit && p.liftSeat && !onChair) st.cabinBench(p.renderPos.y - (LiftLine::CABIN_FLOOR - LiftLine::CABIN_SEAT));
  st.dangle = p.mode == PlayerMode::Sit && onChair && !sled && !car.on;
  st.bar = st.dangle ? chairBar : 0; st.barGrip[0] = chairGrip[0]; st.barGrip[1] = chairGrip[1];
  st.carry = p.hasSkis && !p.skisOn && !atDoor && (!st.hasBench || st.bench.hangs);
  st.rack = p.hasSkis && !p.skisOn && !atDoor ? rack : 0; st.rackAt = V3(rackAt); st.rackUp = V3(rackUp); st.rackOut = V3(rackOut); st.rackHand = rackHand;
  st.airY = p.mode == PlayerMode::Walk ? p.footJumpY : 0;
  st.footJump = p.mode == PlayerMode::Walk; st.footWind = p.footWindK();   // (the jump on foot: foot_jump.cpp)
  st.fallT = p.fall.t / 0.6; st.fallSide = p.fallSide;
  st.hasFall = p.mode == PlayerMode::Fall;
  st.fall.ball = p.fall.ball; st.fall.getUp = p.fall.getUp; st.fall.pitch = p.fall.pitch; st.fall.roll = p.fall.roll;
  st.hasFallHeading = true; st.fallHeading = p.fall.axisHeading;
  if (p.doll.on()) {
    const DollPose dp = p.doll.pose(p.renderAlpha);
    if (st.hasFall && p.doll.body()) { st.doll = true; st.dollPose = dp; }
    for (int i = 0; i < 2; i++) if (p.skiOut[i]) {
      st.skiLies[i] = true; st.skiLiesP[i] = (dp.tip[i] + dp.tail[i]) * 0.5; st.skiLiesF[i] = dp.tip[i] - dp.tail[i]; st.skiLiesU[i] = dp.skiUp[i];
    }
  }
  st.fallAir = p.mode == PlayerMode::Fall && p.fallAir();
  st.fp = fp ? 1 : 0;
  st.faces = footEyes_;
  if (footEyes_ && std::hypot(p.vel.x, p.vel.z) > 0.3) { const double s = std::sin(p.heading), c = std::cos(p.heading); st.drift = std::atan2(p.vel.z * s - p.vel.x * c, p.vel.x * s + p.vel.z * c); }
  rig.setHeadHidden(bed.on ? bed.hideHead : fp || (seatHeadHidden && p.mode == PlayerMode::Sit));
  // the pole plants the controller asked for (startPolePlant: the root is where the rig stood last frame)
  for (int8_t side : p.polePlants) {
    V3 fw(std::sin(p.heading), 0, std::cos(p.heading));
    rig.startPolePlant(side, fw, glm::cross(fw, UP));
  }
  p.polePlants.clear();
  if (showcase) {   // (the skier select: standing at ease in the village; a wave when you come in or change skier, then the
                    // small gestures of somebody waiting. The web game's stance on skis held poles nobody could see)
    showT_ += dt;
    RigState sc;
    sc.mode = RigMode::Idle; sc.heading = p.heading; sc.hasNormal = true; sc.normal = UP;
    sc.wave = showT_ > 0.5 && showT_ < 3.4;
    st = sc;
    rig.setCarry(false);
    rig.setSkisVisible(false);
    rig.setHeadHidden(false);
  } else showT_ = 0;
  rig.polesHidden = showcase || bed.on || atDoor;
  rig.rootPos = V3(p.renderPos);
  rig.update(dt, st);
  if (bed.on && p.mode == PlayerMode::Fall) rig.bedPose(bed.floor);   // (in a hospital bed: flat on the back, the arms by the side)
  // you at the wheel (drive.js placeRig): fixed to the car (its pitch, roll, bounce), leant back into the backrest,
  // both hands on the wheel at ten to two turning with it, feet to the pedals; inside, the head folded away
  eyeRigOk = false;
  if (car.on && p.mode == PlayerMode::Sit) {
    if (car.passenger) {
      // (carride.js) riding in another player's car: your legs to its footwell, as the others see you (remote.js carLegs)
      SkierRig::SeatLegsOpt o;
      o.driver = car.seat == 0; o.hands = true;
      rig.seatLegs(&car.g, &car.t, car.seat, o);
    } else {
      eyeRig = rig.placeDriver(car.g, car.t, car.steer, car.inside);
      eyeRigOk = true;
    }
    carFrames_++;
  } else if (pilot.shown && p.mode == PlayerMode::Sit) rig.placePilot(pilot.g, pilot.hip, pilot.at, pilot.along, pilot.ahead, pilot.ball);
  // what the first-person camera takes from the pose (player.js reads rig.eyeStable, rig.plant, rig.fpFlipC)
  p.fpRig.ok = true;
  p.fpRig.eyeOff = dvec3(rig.eyeStable - rig.rootPos);
  p.fpRig.plantT[0] = rig.plantT(0); p.fpRig.plantT[1] = rig.plantT(1);
  p.fpRig.hasFlipC = rig.hasFpFlipC;
  p.fpRig.flipCOff = dvec3(rig.fpFlipC - rig.rootPos);
  p.fpRig.bindings = 0;
  for (int s = 0; s < 2 && p.mode == PlayerMode::Ski; s++) for (double z : {0.27, -0.20}) if (rig.skis[s].visible) p.fpRig.binding[p.fpRig.bindings++] = dvec3(rig.skis[s].p + three::applyQ(V3(0, 0.07, z), rig.skis[s].q) - rig.rootPos);
  if (!coatHeld) updateCoat(dt, p, world);
  rig.writePose(pose_);
  if (BodyLog::on()) BodyLog::see(this, rig, pose_);
  fpTow_ = st.fpBody && rig.firstPerson();
}

// the snow on your clothes (player/snow_coat.h): what this frame put there and what fell off
void PlayerSkier::updateCoat(double dt, Player& p, World& world) {
  SnowCoat& c = rig.coat;
  const bool warm = sheltered || car.on || bed.on;
  const double v = p.speed();
  c.melt(dt, v, warm, SnowCoat::falling > 0.05f);
  if (warm || showcase) return;
  c.sky(dt, SnowCoat::falling);
  const bool onSnow = p.pos.y - world.pisteHeight(p.pos.x, p.pos.z) < 0.6;
  if (!onSnow) return;
  const float soft = std::max(0.f, SnowTrails::softness(world, p.pos.x, p.pos.z));
  if (p.mode == PlayerMode::Ski && !p.air && v > 1.5) c.ski(dt, v, soft, float(std::clamp(p.skidAmt(), 0.0, 1.0)));
  else if (p.mode == PlayerMode::Walk && v > 0.3) c.walk(dt, v, soft);
  if (p.mode != PlayerMode::Fall) c.falling_ = false;
  else {
    const RigModel& m = rig.model();
    if (!c.falling_) { static unsigned crashes = 0; c.crash(unsigned(std::lround(std::fabs(p.pos.x) * 131 + std::fabs(p.pos.z) * 77)) + 7919u * ++crashes); }
    c.lost(int(p.doll.lost[0]) + int(p.doll.lost[1]));
    for (int b = 0; b < RigModel::NB; b++) if (m.b[b] >= 0) { const V3 q(rig.worldMatrix(m.b[b])[3]); c.lie(b, dt, vec3(q), q.y - world.pisteHeight(q.x, q.z), 0.25f + 0.75f * soft); }
    // (which side is down: the way to the ground in the chest's own frame)
    if (m.b[RigModel::spine2] >= 0 && !pose_.joints.empty()) {
      const Model& md = *m.body;
      for (size_t j = 0; j < md.skins[0].joints.size() && j < pose_.joints.size(); j++) if (md.skins[0].joints[j] == m.b[RigModel::spine2]) {
        const glm::dmat3 R = glm::dmat3(glm::mat3_cast(rig.rootQuat())) * glm::dmat3(glm::mat3(pose_.joints[j]));
        const V3 dn = glm::transpose(R) * V3(0, -1, 0);
        c.side(dt, dn.x, dn.z);
        c.roll(vec3(dn));
        break;
      }
    }
    c.lay();
  }
}

void PlayerSkier::updateStanding(double dt, const dvec3& pos, double heading, World& world) {
  if (!rig.ready()) return;
  rig.setGround([&world](double x, double z, double y) { return world.standHeight(x, z, y); });
  RigState& st = state;
  st = RigState{};
  st.mode = RigMode::Idle;
  st.heading = heading;
  st.hasNormal = true; st.normal = UP;
  st.airY = pos.y - world.groundHeight(pos.x, pos.z, pos.y + 0.4);   // (over the floor: the podium's height, interior.js mannequinLift)
  rig.setCarry(false);
  rig.setSkisVisible(false);
  rig.setHeadHidden(false);
  rig.polesHidden = true;
  if (lastTeleport_ != -2) { lastTeleport_ = -2; rig.snapPose(); }   // (the first frame on the podium: no blend from the walk)
  rig.rootPos = V3(pos);
  rig.update(dt, st);
  eyeRigOk = false;
  rig.writePose(pose_);
  if (BodyLog::on()) BodyLog::see(this, rig, pose_);
}

std::string PlayerSkier::zones() const { return model_ ? outfitZonesInfo(*model_) : std::string(); }

void PlayerSkier::readyHands(gfx::Device& dev, AssetManager& assets) {
  if (fpHands_ && fpHands_->loaded()) return;
  if (!fpHands_) fpHands_ = std::make_shared<FpHands>();
  fpColourKey_.clear();
  fpHands_->load(dev, assets);
  if (!fpHands_->driver.loaded()) fpHands_->driver.load(dev, assets);
  fpHands_->arms.takeArms(fpHands_->driver);
  StickGlove::shared().take(fpHands_->driver);
  if (model_) StickGlove::shared().prepare(*model_);
}

// your own body without its arms: each folded into its shoulder
const Pose& PlayerSkier::armless() const {
  armless_ = pose_;
  armless_.cut[2].w = 1;   // (the holes they leave are closed with the jacket's cloth: engine/shaders.h, uCutJ)
  const Skin& sk = model_->body->skins[0];
  for (RigModel::B k : {RigModel::lArm, RigModel::rArm}) {
    const int b = model_->b[k];
    size_t at = sk.joints.size();
    for (size_t j = 0; j < sk.joints.size(); j++) if (sk.joints[j] == b) at = j;
    if (b < 0 || at >= pose_.joints.size()) continue;
    const vec3 c(pose_.joints[at] * glm::inverse(sk.inverseBind[at])[3]);
    const mat4 F = glm::translate(mat4(1), c) * glm::scale(mat4(1), vec3(0.002f)) * glm::translate(mat4(1), -c);
    const auto& low = model_->below[size_t(b)];
    for (size_t j = 0; j < sk.joints.size() && j < pose_.joints.size(); j++)
      if (j == at || std::find(low.begin(), low.end(), sk.joints[j]) != low.end()) armless_.joints[j] = F * pose_.joints[j];
  }
  return armless_;
}

// player.js fpViewState + skier.js updateFpView / syncFpArms
void PlayerSkier::updateFpView(double dt, const Camera& cam, const Player& p, gfx::Device& dev, AssetManager& assets) {
  if (!rig.ready()) return;
  SkierRig::FpViewState o;
  fpBack_ = rig.firstPerson() ? p.fpBack : 0;
  fpFoot_ = rig.firstPerson() && p.mode == PlayerMode::Walk && !bed.on && !car.on && !showcase && !cine.on && !forceThird && !footBody_;
  o.skiing = p.view == Player::View::First && p.mode == PlayerMode::Ski && !fpTow_ && !showcase && !cine.on && !forceThird;
  if (o.skiing) {
    o.speed = p.speed(); o.air = p.air; o.absorb = p.absorb; o.brake = p.skidAmt();
    o.rough = p.groomedAt(p.pos.x, p.pos.z) ? 0.25 : 1;   // (a groomed run is smooth; off it the snow is rough)
    if (state.tow > 0) { o.tow = state.tow; o.fwd = V3(std::sin(state.heading), 0, std::cos(state.heading)); o.stick = rig.stickSpot(o.fwd, state.normal, draggear::HOLD, o.stickDown); }
    o.edge = p.edge; o.tuck = p.tuck ? 1 : 0; o.charge = p.charging ? p.charge : 0;
  } else if (p.view == Player::View::First && p.mode == PlayerMode::Walk && !car.on && !showcase && !cine.on && !forceThird) {
    o.foot = true; o.speed = p.speed(); o.air = state.airY > 0.02;
    o.down = smoothT(-p.lookPitch(), FOOT_LOOK - 0.24, FOOT_LOOK - 0.02);   // (the hands in view give way to your own ones)
  }
  // the arms in your colours: the sleeve your jacket (the outfit's jacket colour, else the character's own sleeve),
  // the gloves the character's own; follows the shop
  o.aisle = aisle.on; o.step = aisle.step;
  if (((o.skiing || o.foot) && rig.firstPerson()) || o.aisle > 0) readyHands(dev, assets);
  if (fpHands_ && fpHands_->armsLoaded()) {
    std::string key = std::to_string(gen_) + "|" + wornKey_;
    if (key != fpColourKey_) {
      fpColourKey_ = key;
      vec3 glove = hexColor("#2a2d33"), sleeve = hexColor("#1f6fd1");   // (fpArmMaterial's defaults)
      vec3 c;
      if (fpRigColour(*model_, model_->b[RigModel::lHand], c)) glove = c;
      if (look_.jacket) {
        char hx[8];
        std::snprintf(hx, sizeof hx, "#%06x", unsigned(look_.jBase & 0xffffff));
        sleeve = hexColor(hx);
      } else if (fpRigColour(*model_, model_->b[RigModel::lFore], c)) sleeve = c;
      fpHands_->setColours(glove, sleeve);
    }
  }
  // pulled up by a button lift, seen through your own eyes: the sleeves and gloves of the driver (player/cabin_driver.h) on
  // your own body. Its own arms are made for a few metres away: from half a metre the sleeve was all corners
  fpArms_ = fpTow_ && p.mode == PlayerMode::Ski && (state.tow > 0.02 || state.reach > 0.02) && fpHands_ && fpHands_->arms.ok();
  if (fpArms_) {
    CabinDriver::Arm a[2];
    const V3 fwd(std::sin(state.heading), 0, std::cos(state.heading)), right = normalize(glm::cross(fwd, UP));
    for (int i = 0; i < 2 && fpArms_; i++) {
      V3 at, along, ahead;
      fpArms_ = rig.fist(i, at, along, ahead);
      const V3 sh = rig.bonePos(i ? RigModel::rArm : RigModel::lArm), el = rig.bonePos(i ? RigModel::rFore : RigModel::lFore), wr = rig.bonePos(i ? RigModel::rHand : RigModel::lHand);
      a[i].shoulder = dvec3(sh - rig.rootPos);
      a[i].grip = {dvec3(at - rig.rootPos), dvec3(along), dvec3(ahead)};
      const V3 out = el - (sh + wr) * 0.5;   // (the elbow where the body has it)
      a[i].pole = dvec3(glm::length(out) > 0.02 ? normalize(out) : UP * -0.9 + right * (i ? 0.55 : -0.55));
    }
    const std::string key = std::to_string(gen_) + "|" + wornKey_;
    if (key != fpHands_->armsKey) {
      fpHands_->armsKey = key;
      vec3 glove = hexColor("#2a2d33"), jacket = hexColor("#1f6fd1"), c;
      if (fpRigColour(*model_, model_->b[RigModel::lHand], c)) glove = c;
      if (look_.jacket) { char hx[8]; std::snprintf(hx, sizeof hx, "#%06x", unsigned(look_.jBase & 0xffffff)); jacket = hexColor(hx); }
      else if (fpRigColour(*model_, model_->b[RigModel::lFore], c)) jacket = c;
      fpHands_->arms.setColours(jacket, vec3(0.03f), glove, 0.030f, 0.055f);
    }
    if (fpArms_) fpHands_->arms.poseArms(dt, dvec3(rig.rootPos), dvec3(rig.cutsHead() ? rig.bonePos(RigModel::neck) - rig.bonePos(RigModel::hips) : UP), a);
  }
  if (!fpArms_ && fpHands_) fpHands_->arms.hide();
  // at the wheel of your car, seen from its seat: your own arms, lap and legs (player/cabin_driver.h), in your outfit
  const bool fly = pilot.on && p.mode == PlayerMode::Sit, drv = fly || (car.on && !car.passenger && car.inside && p.mode == PlayerMode::Sit);
  if (drv && !fpHands_) { fpHands_ = std::make_shared<FpHands>(); fpColourKey_.clear(); }
  if (drv && !fpHands_->driver.loaded()) fpHands_->driver.load(dev, assets);
  if (fpHands_) fpHands_->driving = drv && fpHands_->driver.ok();
  if (fpHands_ && fpHands_->driving) {
    const std::string key = std::to_string(gen_) + "|" + wornKey_;
    if (key != fpHands_->driverKey) {
      fpHands_->driverKey = key;
      auto hex = [](uint32_t c) { char hx[8]; std::snprintf(hx, sizeof hx, "#%06x", unsigned(c & 0xffffff)); return hexColor(hx); };
      vec3 glove = hexColor("#2a2d33"), jacket = hexColor("#1f6fd1"), trousers = hexColor("#23262b"), c;
      if (fpRigColour(*model_, model_->b[RigModel::lHand], c)) glove = c;
      if (look_.jacket) jacket = hex(look_.jBase); else if (fpRigColour(*model_, model_->b[RigModel::lFore], c)) jacket = c;
      if (look_.trousers) trousers = hex(look_.tBase); else if (fpRigColour(*model_, model_->b[RigModel::lUp], c)) trousers = c;
      fpHands_->driver.setColours(jacket, trousers, glove);
    }
    if (fly) {
      CabinDriver::Grip h[2];
      for (int i = 0; i < 2; i++) h[i] = {pilot.at[i], pilot.along[i], pilot.ahead[i]};
      fpHands_->driver.posePilot(dt, pilot.g, pilot.cabin, pilot.hip, h, pilot.ball);
    } else fpHands_->driver.pose(dt, car.g, car.t, car.wheel, 0);
  }
  // (Jan 1 2027, the user: "when you turn while skiing you still kinda see your jacket in first person mode": low in a turn the
  // eye comes forward over the boots, and with the boots the whole jacket was drawn. On skis there are legs, boots and hands)
  // (where the jacket ends on either of your two characters, and a spot of their pictures that is trousers: tools' measure)
  rig.coatEdge = woman_ ? vec4(0.645f, 0.4176f, 0.4673f, 0) : vec4(0.865f, 0.7178f, 0.4917f, 0);
  rig.legsOnly = o.skiing && !o.tow && state.change < 0 && state.reach <= 0.02;
  const glm::dquat cq = glm::dquat(glm::quat_cast(cam.basis));
  rig.updateFpView(dt, V3(cam.pos), cq, o, fpHands_ && fpHands_->armsLoaded());
}

/// (through your own eyes) the body without the ponytail that lies over the shoulder, right in front of the eye
/// (tools/people/ponytail_own_view.py: the last triangles of the woman's model)
const Model& PlayerSkier::ownView(const Model& whole) const {
  uint32_t tail = 0;
  for (const Mesh& m : whole.meshes) for (const Primitive& p : m.primitives) tail += p.tail;
  if (!tail) return whole;
  if (!ownView_ || ownOf_ != &whole || ownGen_ != wornKey_) {
    ownView_ = std::make_shared<Model>(whole); ownOf_ = &whole; ownGen_ = wornKey_;
    for (Mesh& m : ownView_->meshes) for (Primitive& p : m.primitives)
      if (p.tail && !p.lods.empty() && p.lods[0].count > p.tail) { p.lods.resize(1); p.lods[0].count -= p.tail; p.tail = 0; }
  }
  return *ownView_;
}

void PlayerSkier::submit(Renderer& r, bool hideBody) const {
  if (!rig.ready() || (cine.on && !cine.visible)) return;
  const dvec3 o(rig.rootPos);
  mat4 B = mat4(compose(V3(0), rig.rootQuat(), V3(1)));
  const Model& whole = dressed_ ? *dressed_ : *model_->body;
  const Model& body = rig.headHidden() ? ownView(whole) : whole;
  // (in the driver's seat: shown once posed seated, the skis stowed: drive.js rigFrames > 3, gear hidden)
  // (a passenger too: carride.js board, rig.gear.visible = false: your skis stay out of the cabin)
  const bool seated = car.on && (car.passenger || carFrames_ > 0);
  // (first person on skis: the eye sits back over the heels, so your own body would stand in the picture: only its
  // shadow is drawn. Looking down, the eye is over the boots again and the body is there)
  // (on foot, too, as long as you look ahead)
  // (at the wheel, seen from the seat: player/cabin_driver.h is the body you see)
  const bool driving = fpHands_ && fpHands_->driving && !hideBody;
  const bool shadowOnly = fpBack_ > 0.14 || fpFoot_ || seatBodyHidden || driving || pilot.on;
  if (!hideBody && !(bed.on && bed.hideBody) && rig.bodyVisible && (!car.on || car.passenger || carFrames_ > 3)) {
    // (on a button lift, seen from outside: the sculpted glove round the stick)
    if (fpArms_ || shadowOnly || !StickGlove::shared().submit(r, rig, *model_, body, o, B, pose_, true)) r.submitModel(body, o, B, fpArms_ ? &armless() : &pose_, true, 0, !shadowOnly);
  }
  if (fpArms_ && !hideBody && rig.bodyVisible) fpHands_->arms.submit(r, false);
  if (std::getenv("SKI_LEGACY_RIGDUMP")) {
    mat4 S[2], P[2];
    for (int s = 0; s < 2; s++) {
      S[s] = mat4(compose(rig.skis[s].p - V3(o), rig.skis[s].q, V3(1)) * gear_->skiFit);
      P[s] = mat4(compose(rig.poles[s].p - V3(o), rig.poles[s].q, V3(1)) * gear_->poleFit);
    }
    pageexport::rig().frame(dumpT_ += 1.0, o, B, pose_.joints, rig.gearVisible && !seated && rig.hasSkis() && rig.skis[0].visible, S, rig.gearVisible && !seated && rig.hasPoles() && rig.poles[0].visible, P);
  }
  if (driving && (pilot.on || carFrames_ > 3)) fpHands_->driver.submit(r, true);
  if (fpHands_ && (!hideBody || aisle.on > 0)) fpHands_->submit(r, rig.fpView, gear_.get());
  if (!rig.gearVisible || seated || pilot.on || pilot.shown) return;
  if (rig.hasSkis())
    for (int s = 0; s < 2; s++) {
      if (!rig.skis[s].visible) continue;
      mat4 L = mat4(compose(rig.skis[s].p - V3(o), rig.skis[s].q, V3(1)) * gear_->skiFit);
      r.submitModel(*gear_->ski, o, L, nullptr, true);
    }
  if (rig.hasPoles() && !hideBody)
    for (int s = 0; s < 2; s++) {
      if (!rig.poles[s].visible) continue;
      mat4 L = mat4(compose(rig.poles[s].p - V3(o), rig.poles[s].q, V3(1)) * gear_->poleFit);
      r.submitModel(*gear_->pole, o, L, nullptr, true);
    }
}

void PlayerSkier::applyOutfit(gfx::Device& dev, const vec4& jacket, const vec4& trousers, const vec4& helmet) {
  // (the game's old call: base colours only) -> the catalogue item of that colour is not known here: the colours as a
  // look with the base as its own accent
  OutfitLook L;
  auto hex = [](const vec4& c) { return (uint32_t(std::lround(c.x * 255)) << 16) | (uint32_t(std::lround(c.y * 255)) << 8) | uint32_t(std::lround(c.z * 255)); };
  if (jacket.w > 0) { L.jacket = true; L.jBase = L.jAccent = hex(jacket); }
  if (trousers.w > 0) { L.trousers = true; L.tBase = L.tAccent = hex(trousers); }
  if (helmet.w > 0) { L.helmet = true; L.hColor = hex(helmet); }
  look_ = L;
  dev_ = &dev;
  if (L.key() == lookKey_) return;
  lookKey_ = wornKey_ = L.key(); dressing_.reset();
  for (auto& t : outfitTex_) dev.destroy(t);
  outfitTex_.clear();
  dressed_ = model_ ? dressModel(dev, *model_, L, outfitTex_) : nullptr;
}

void PlayerSkier::applyOutfitIds(gfx::Device& dev, const std::string& jacket, const std::string& trousers, const std::string& helmet, const std::string& lens, bool now) {
  OutfitLook L = outfitLookOf(jacket, trousers, helmet, lens);
  look_ = L;
  dev_ = &dev;
  if (L.key() == lookKey_ && (dressed_ || dressing_ || !L.any())) return;
  lookKey_ = L.key();
  dressing_.reset();
  if (!now && model_ && L.any()) { dressing_ = startDress(dev, model_, L); return; }
  for (auto& t : outfitTex_) dev.destroy(t);
  outfitTex_.clear();
  wornKey_ = lookKey_;
  dressed_ = model_ ? dressModel(dev, *model_, L, outfitTex_) : nullptr;
  if (model_ && L.any())
    SL_INFO("outfit: %s wears %s%s%s%s -> %s (zones: %s)", model_->name.c_str(), jacket.empty() ? "" : (jacket + " ").c_str(), trousers.empty() ? "" : (trousers + " ").c_str(),
            helmet.empty() ? "" : (helmet + " ").c_str(), lens.c_str(), dressed_ ? "baked" : "the original", outfitZonesInfo(*model_).c_str());
}

void PlayerSkier::changeClothes() {
  if (!dressing_ || !dev_ || !dressing_->ready()) return;
  std::vector<gfx::Texture> tex;
  auto m = finishDress(*dev_, *dressing_, tex);
  dressing_.reset();
  for (auto& t : outfitTex_) dev_->destroy(t);
  outfitTex_ = std::move(tex);
  dressed_ = std::move(m);
  wornKey_ = lookKey_;
}

} // namespace sl
