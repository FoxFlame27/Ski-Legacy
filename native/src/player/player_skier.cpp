// The player's body: player.js's feed of the skier rig (update(): the rig state from the controller, every frame),
// the models (main.js makeRig: your character's _rigged / _anims, the equipped skis, the poles) and drawing.
#include "world/snowtrails.h"
#include "player/skier_rig.h"
#include "player/fp_hands.h"
#include "player/outfits.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/renderer.h"
#include "player/player.h"
#include "world/world.h"
#include "engine/mesh_kit.h"
#include <cstdio>
#include <unordered_map>

namespace sl {
using namespace three;

namespace {
std::unordered_map<std::string, std::shared_ptr<RigModel>>& rigModels() { static std::unordered_map<std::string, std::shared_ptr<RigModel>> m; return m; }
std::unordered_map<std::string, std::shared_ptr<RigGear>>& rigGears() { static std::unordered_map<std::string, std::shared_ptr<RigGear>> m; return m; }
} // namespace

std::shared_ptr<RigModel> rigModel(AssetManager& assets, const std::string& charId, const SkierRig::Ground& ground, const std::string& fileIn,
                                   const std::string& animsIn) {
  const std::string file = fileIn.empty() ? charId + "_rigged" : fileIn, animsName = animsIn == "-" ? charId + "_anims" : animsIn;
  auto& cache = rigModels();
  auto it = cache.find(charId);
  if (it != cache.end()) return it->second;
  ModelLoadOptions oc;
  oc.maxTextureSize = 1024;
  // (the first character loaded is yours, seen from a few metres all game long: its 2048 px colour map, +17 MB; the
  // others on the slopes keep 1024 px)
  if (cache.empty()) oc.colorTextureSize = 2048;
  oc.keepCpu = true;   // (the measurements read the skinned vertices; the outfits the albedo)
  auto body = assets.loadFile(assets.modelPath(file), file + "#rig", oc);
  ModelLoadOptions oa;
  oa.maxTextureSize = 16;
  std::shared_ptr<Model> anims = animsName.empty() ? nullptr : assets.model(animsName, oa);
  auto m = std::make_shared<RigModel>();
  if (!body || !m->build(body, anims.get(), [&](double x, double z, double y) { return ground(x, z, y); })) {
    SL_WARN("rig: %s could not be built", charId.c_str());
    cache[charId] = nullptr;
    return nullptr;
  }
  m->bindSkiClips(SkiClips::get(assets));
  SL_INFO("rig %s: %zu bones, legs %.3f m, arms %.3f m, hips +-%.3f, back %.3f / seat %.3f, clips %s", charId.c_str(), m->bones.size(), m->legLen, m->armLen,
          m->hipHalfW, m->backDepth, m->seatDepth, m->hasClips ? "idle / walk / run" : "none");
  cache[charId] = m;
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
  std::shared_ptr<Model> ski = skiModel.empty() ? nullptr : assets.loadFile(assets.modelPath(skiModel), skiModel + "#rig", o);
  if (!ski && !skiModel.empty()) ski = assets.loadFile(assets.modelPath("ski_rental"), "ski_rental#rig", o);
  std::shared_ptr<Model> pole = poles ? assets.model("ski_pole", ModelLoadOptions{}) : nullptr;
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
  model_ = m;
  gear_ = rigGear(assets, skiModel, true);
  rig = SkierRig();
  rig.init(model_, gear_, true, true, [](double, double, double) { return 0.0; });
  gen_++;
  dressed_.reset();
  lookKey_.clear();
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
  rig.setCarry(p.hasSkis && !p.skisOn);
  bool skisShown = p.hasSkis && !bed.on && (p.mode != PlayerMode::Sit || skisInRide || sled);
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
  st.crouch = three::clamp(p.crouch + p.absorb, -0.2, 1.1);
  st.lean = p.lean; st.hasEdge = true; st.edge = p.edge; st.tuck = p.tuck; st.plow = p.plow; st.skid = p.skidYaw;
  st.speed = sp;
  st.hasNormal = true;
  st.normal = p.air ? UP : normalize(V3(p.normal));
  st.air = p.air;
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
  st.lookYaw = fp ? p.lookYaw() * 0.5 : 0;
  st.lookPitch = fp ? p.lookPitch() * 0.4 : 0;
  st.hasSeat = p.mode == PlayerMode::Sit;
  st.seat = V3(p.renderPos);
  if (p.mode == PlayerMode::Sit && sled) { st.hasSled = true; st.sled = sledShape; }
  st.dangle = p.mode == PlayerMode::Sit && onChair && !sled && !car.on;
  st.carry = p.hasSkis && !p.skisOn;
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
  rig.polesHidden = showcase || bed.on;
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
  }
  // what the first-person camera takes from the pose (player.js reads rig.eyeStable, rig.plant, rig.fpFlipC)
  p.fpRig.ok = true;
  p.fpRig.eyeOff = dvec3(rig.eyeStable - rig.rootPos);
  p.fpRig.plantT[0] = rig.plantT(0); p.fpRig.plantT[1] = rig.plantT(1);
  p.fpRig.hasFlipC = rig.hasFpFlipC;
  p.fpRig.flipCOff = dvec3(rig.fpFlipC - rig.rootPos);
  if (!coatHeld) updateCoat(dt, p, world);
  rig.writePose(pose_);
  fpTow_ = fp && st.tow > 0.02 && rig.firstPerson();
  if (fpTow_) { fpPose_ = pose_; rig.foldUpper(fpPose_); }
}

// the snow on your clothes (player/snow_coat.h): what this frame put there and what fell off
void PlayerSkier::updateCoat(double dt, Player& p, World& world) {
  SnowCoat& c = rig.coat;
  const bool warm = sheltered || car.on || bed.on;
  const double v = p.speed();
  c.melt(dt, v, warm, SnowCoat::falling > 0.05f);
  if (warm || showcase) return;
  c.sky(dt, SnowCoat::falling);
  const bool onSnow = p.pos.y - world.height(p.pos.x, p.pos.z) < 0.6;
  if (!onSnow) return;
  const float soft = std::max(0.f, SnowTrails::softness(world, p.pos.x, p.pos.z));
  if (p.mode == PlayerMode::Ski && !p.air && v > 1.5) c.ski(dt, v, soft, float(std::clamp(p.skidAmt(), 0.0, 1.0)));
  else if (p.mode == PlayerMode::Walk && v > 0.3) c.walk(dt, v, soft);
  else if (p.mode == PlayerMode::Fall) {
    const RigModel& m = rig.model();
    for (int b = 0; b < RigModel::NB; b++) if (m.b[b] >= 0) { const V3 q(rig.worldMatrix(m.b[b])[3]); c.lie(b, dt, q.y - world.height(q.x, q.z), v, 0.35f + 0.65f * soft); }
    // (which side is down: the way to the ground in the chest's own frame)
    if (m.b[RigModel::spine2] >= 0 && !pose_.joints.empty()) {
      const Model& md = *m.body;
      for (size_t j = 0; j < md.skins[0].joints.size() && j < pose_.joints.size(); j++) if (md.skins[0].joints[j] == m.b[RigModel::spine2]) {
        const glm::dmat3 R = glm::dmat3(glm::mat3_cast(rig.rootQuat())) * glm::dmat3(glm::mat3(pose_.joints[j]));
        const V3 dn = glm::transpose(R) * V3(0, -1, 0);
        c.side(dt, dn.x, dn.z);
        break;
      }
    }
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
}

std::string PlayerSkier::zones() const { return model_ ? outfitZonesInfo(*model_) : std::string(); }

// player.js fpViewState + skier.js updateFpView / syncFpArms
void PlayerSkier::updateFpView(double dt, const Camera& cam, const Player& p, gfx::Device& dev, AssetManager& assets) {
  if (!rig.ready()) return;
  SkierRig::FpViewState o;
  fpBack_ = rig.firstPerson() ? p.fpBack : 0;
  fpFoot_ = rig.firstPerson() && p.mode == PlayerMode::Walk && !bed.on && !car.on && !showcase && !cine.on && !forceThird;
  o.skiing = p.view == Player::View::First && p.mode == PlayerMode::Ski && !showcase && !cine.on && !forceThird;
  if (o.skiing) {
    o.speed = p.speed(); o.air = p.air; o.absorb = p.absorb; o.brake = p.skidAmt();
    o.rough = p.groomedAt(p.pos.x, p.pos.z) ? 0.25 : 1;   // (a groomed run is smooth; off it the snow is rough)
    if (state.tow > 0) { o.tow = state.tow; o.fwd = V3(std::sin(state.heading), 0, std::cos(state.heading)); o.stick = rig.stickSpot(o.fwd, state.normal, 0.76, o.stickDown); }
    o.edge = p.edge; o.tuck = p.tuck ? 1 : 0; o.charge = p.charging ? p.charge : 0;
  } else if (p.view == Player::View::First && p.mode == PlayerMode::Walk && !car.on && !showcase && !cine.on && !forceThird) {
    o.foot = true; o.speed = p.speed(); o.air = state.airY > 0.02;
  }
  // the arms in your colours: the sleeve your jacket (the outfit's jacket colour, else the character's own sleeve),
  // the gloves the character's own; follows the shop
  if ((o.skiing || o.foot) && rig.firstPerson() && !(fpHands_ && fpHands_->loaded())) {
    if (!fpHands_) fpHands_ = std::make_shared<FpHands>();
    fpColourKey_.clear();
    fpHands_->load(dev, assets);
  }
  if (fpHands_ && fpHands_->armsLoaded()) {
    std::string key = std::to_string(gen_) + "|" + lookKey_;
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
  // at the wheel of your car, seen from its seat: your own arms, lap and legs (player/cabin_driver.h), in your outfit
  const bool drv = car.on && !car.passenger && car.inside && p.mode == PlayerMode::Sit;
  if (drv && !fpHands_) { fpHands_ = std::make_shared<FpHands>(); fpColourKey_.clear(); }
  if (drv && !fpHands_->driver.loaded()) fpHands_->driver.load(dev, assets);
  if (fpHands_) fpHands_->driving = drv && fpHands_->driver.ok();
  if (fpHands_ && fpHands_->driving) {
    const std::string key = std::to_string(gen_) + "|" + lookKey_;
    if (key != fpHands_->driverKey) {
      fpHands_->driverKey = key;
      auto hex = [](uint32_t c) { char hx[8]; std::snprintf(hx, sizeof hx, "#%06x", unsigned(c & 0xffffff)); return hexColor(hx); };
      vec3 glove = hexColor("#2a2d33"), jacket = hexColor("#1f6fd1"), trousers = hexColor("#23262b"), c;
      if (fpRigColour(*model_, model_->b[RigModel::lHand], c)) glove = c;
      if (look_.jacket) jacket = hex(look_.jBase); else if (fpRigColour(*model_, model_->b[RigModel::lFore], c)) jacket = c;
      if (look_.trousers) trousers = hex(look_.tBase); else if (fpRigColour(*model_, model_->b[RigModel::lUp], c)) trousers = c;
      fpHands_->driver.setColours(jacket, trousers, glove);
    }
    fpHands_->driver.pose(dt, car.g, car.t, std::clamp(-car.steer * 3, -1.75, 1.75), 0);
  }
  const glm::dquat cq = glm::dquat(glm::quat_cast(cam.basis));
  rig.updateFpView(dt, V3(cam.pos), cq, o, fpHands_ && fpHands_->armsLoaded());
}

void PlayerSkier::submit(Renderer& r, bool hideBody) const {
  if (!rig.ready() || (cine.on && !cine.visible)) return;
  const dvec3 o(rig.rootPos);
  mat4 B = mat4(compose(V3(0), rig.rootQuat(), V3(1)));
  const Model& body = dressed_ ? *dressed_ : *model_->body;
  // (in the driver's seat: shown once posed seated, the skis stowed: drive.js rigFrames > 3, gear hidden)
  // (a passenger too: carride.js board, rig.gear.visible = false: your skis stay out of the cabin)
  const bool seated = car.on && (car.passenger || carFrames_ > 0);
  // (first person on skis: the eye sits back over the heels, so your own body would stand in the picture: only its
  // shadow is drawn. Looking down, the eye is over the boots again and the body is there)
  // (on foot, too: with the arms folded away the jacket's shoulders and collar stood in front of the eye as black jagged
  // pieces when you looked down. Dec 25 2026, the user's picture from the medical centre: "this is bad")
  // (at the wheel, seen from the seat: player/cabin_driver.h is the body you see)
  const bool driving = fpHands_ && fpHands_->driving && !hideBody;
  const bool shadowOnly = fpBack_ > 0.14 || fpFoot_ || seatBodyHidden || driving || fpTow_;
  if (!hideBody && !(bed.on && bed.hideBody) && rig.bodyVisible && (!car.on || car.passenger || carFrames_ > 3)) r.submitModel(body, o, B, &pose_, true, 0, !shadowOnly);
  if (driving && carFrames_ > 3) fpHands_->driver.submit(r, true);
  if (fpTow_ && !driving && !hideBody && fpBack_ < 0.14 && !seatBodyHidden) r.submitModel(body, o, B, &fpPose_, false);   // (looking down: your legs, the stick coming up between them)
  if (fpHands_ && !hideBody) fpHands_->submit(r, rig.fpView, gear_.get());
  if (!rig.gearVisible || seated) return;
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
  lookKey_ = L.key();
  for (auto& t : outfitTex_) dev.destroy(t);
  outfitTex_.clear();
  dressed_ = model_ ? dressModel(dev, *model_, L, outfitTex_) : nullptr;
}

void PlayerSkier::applyOutfitIds(gfx::Device& dev, const std::string& jacket, const std::string& trousers, const std::string& helmet, const std::string& lens) {
  OutfitLook L = outfitLookOf(jacket, trousers, helmet, lens);
  look_ = L;
  if (L.key() == lookKey_ && (dressed_ || !L.any())) return;
  lookKey_ = L.key();
  for (auto& t : outfitTex_) dev.destroy(t);
  outfitTex_.clear();
  dressed_ = model_ ? dressModel(dev, *model_, L, outfitTex_) : nullptr;
  if (model_ && L.any())
    SL_INFO("outfit: %s wears %s%s%s%s -> %s (zones: %s)", model_->name.c_str(), jacket.empty() ? "" : (jacket + " ").c_str(), trousers.empty() ? "" : (trousers + " ").c_str(),
            helmet.empty() ? "" : (helmet + " ").c_str(), lens.c_str(), dressed_ ? "baked" : "the original", outfitZonesInfo(*model_).c_str());
}

} // namespace sl
