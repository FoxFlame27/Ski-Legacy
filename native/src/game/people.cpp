#include "game/people.h"
#include "world/scenery.h"
#include "player/fans_rig.h"
#include "player/stick_glove.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/beside.h"
#include "engine/beside_assets.h"
#include "engine/mesh_kit.h"
#include "engine/quality.h"
#include "engine/renderer.h"
#include "world/scenery.h"
#include "world/drag_lifts.h"
#include "world/world.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <future>

namespace sl {
using three::V3;

namespace {
// characters.js SKIER_MODELS (this order picks the NPCs' looks: npcs.js makeSkier(k) -> others[k % 6])
const char* SKIERS[] = {"skier_blue", "skier_red", "skier_green", "skier_orange", "skier_black", "skier_purple"};
const char* FANS[] = {"fan_man", "fan_woman", "fan_elder", "fan_girl", "fan_kid", "fan_lady", "fan_teen", "fan_skier"};
constexpr double G = 9.81;
double clampd(double x, double a, double b) { return std::max(a, std::min(b, x)); }
double lerpd(double a, double b, double t) { return a + (b - a) * t; }
} // namespace

// ---------------------------------------------------------------- drawing a rig
void drawRig(Renderer& r, const RigInst& R, const PeopleKind& K, const RigGear* gear, double scale, bool shadow, double dist) {
  if (!R.posed || !K.draw) return;
  const SkierRig& g = R.rig;
  const dvec3 o(g.rootPos);
  const V3 carried = g.rootPos - R.posedRoot;   // (the body has moved on since the pose: the gear with it)
  const mat4 S = glm::scale(mat4(1), vec3(float(scale)));
  // (the body in full from close by; its shadow always from the light copy: a shadow's edge shows none of the difference,
  // and the full one went into every shadow map again)
  const bool light = dist > 14 && K.step;
  if (g.bodyVisible) {
    const mat4 B = S * mat4(three::compose(V3(0), g.rootQuat(), V3(1)));
    if (light) r.submitModel(*K.step, o, B, &R.pose, shadow);
    else {
      if (scale != 1 || !K.rig || !StickGlove::shared().submit(r, g, *K.rig, *K.draw, o, B, R.pose, shadow && !K.step)) r.submitModel(*K.draw, o, B, &R.pose, shadow && !K.step);
      if (shadow && K.step) r.submitModel(*K.step, o, B, &R.pose, true, 0, false);
    }
  }
  const int gl = dist < 5 ? 0 : dist < 18 ? 1 : 2;
  if (!gear || !g.gearVisible) return;
  if (g.hasSkis() && gear->ski)
    for (int s = 0; s < 2; s++)
      if (g.skis[s].visible) r.submitModel(*gear->ski, o, S * mat4(three::compose(g.skis[s].p + carried - V3(o), g.skis[s].q, V3(1)) * gear->skiFit), nullptr, shadow, gl);
  if (g.hasPoles() && gear->pole)
    for (int s = 0; s < 2; s++)
      if (g.poles[s].visible) r.submitModel(*gear->pole, o, S * mat4(three::compose(g.poles[s].p + carried - V3(o), g.poles[s].q, V3(1)) * gear->poleFit), nullptr, shadow, gl);
}

// ---------------------------------------------------------------- People
bool People::load(AssetManager& assets, World& world) {
  world_ = &world; assets_ = &assets;
  kinds_.reserve(48);
  auto flat = [](double, double, double) { return 0.0; };
  gears_ = {rigGear(assets, "ski_rental", true), rigGear(assets, "ski_sport", true), rigGear(assets, "ski_pro", true), rigGear(assets, "ski_rental", true)};
  auto addKind = [&](const std::string& name, const std::string& file, const std::string& anims, bool skier) {
    auto rm = rigModel(assets, name, flat, file, anims);
    if (!rm) return -1;
    PeopleKind k;
    k.name = name; k.rig = rm; k.skier = skier;
    if (skier) StickGlove::shared().prepare(*rm);
    // the fans' GLBs carry their vertex-coloured LODs as further primitives of the one skinned mesh (fans.js draws the
    // textured one near): only the first primitive of each mesh is drawn
    auto d = std::make_shared<Model>(*rm->body);
    // (our own people have a textured copy of a quarter of the triangles for further off. Their third copy, a thousand
    // triangles without a texture, each corner on one bone, is for the crowds of the stands only: on skis it was a white
    // figure with its legs grown together and a lump for a back, from 50 m on)
    if (rm->body->findNode("own_rig") >= 0) {
      auto e = std::make_shared<Model>(*rm->body);
      bool all = true;
      for (Mesh& m : e->meshes) { if (m.primitives.size() > 1) { Primitive pr = m.primitives[1]; m.primitives.assign(1, pr); } else all = false; }
      if (all) k.step = e;
    }
    for (Mesh& m : d->meshes) if (m.primitives.size() > 1) m.primitives.resize(1);
    k.draw = d;
    kinds_.push_back(std::move(k));
    return int(kinds_.size()) - 1;
  };
  // (the skiers of the runs and the lifts are our own people; the player's man and woman keep their files and clips)
  static const char* OWN[] = {"skier_own_blue", "skier_own_red", "skier_own_green", "skier_own_orange", "skier_own_black", "skier_own_purple"};
  for (size_t i = 0; i < std::size(SKIERS); i++) {
    const std::string s = SKIERS[i];
    const bool own = std::ifstream(assets.modelPath(OWN[i])).good();
    int k = own ? addKind(s, OWN[i], "", true) : addKind(s, s + "_rigged", s + "_anims", true); if (k >= 0) skierKinds.push_back(k); }
  for (const char* f : FANS) { int k = addKind(f, f, "", false); if (k >= 0) fanKinds.push_back(k); }
  // the townsfolk as fans.js's crowd people (player/fans_rig): baked from the GLBs in parallel, uploaded here
  {
    const double t0 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    std::vector<std::future<std::shared_ptr<FanKit>>> jobs;
    for (const char* f : FANS) {
      std::string path = assets.modelPath(f), name = f;
      jobs.push_back(std::async(std::launch::async, [path, name]() -> std::shared_ptr<FanKit> {
        std::ifstream in(path, std::ios::binary);
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto k = std::make_shared<FanKit>();
        if (bytes.empty() || !k->build(name, bytes)) return nullptr;
        return k;
      }));
    }
    for (size_t i = 0; i < jobs.size(); i++) {
      auto k = jobs[i].get();
      if (!k) { SL_WARN("people: fan kit %s not baked", FANS[i]); continue; }
      int kd = kind(FANS[i]);
      k->upload(assets.device(), kd >= 0 ? kinds_[size_t(kd)].rig->body.get() : nullptr);
      fanKits.push_back(k);
    }
    const double t1 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    SL_INFO("people: %zu crowd characters baked (fans.js: keyframes, LODs, arm weights) in %.0f ms", fanKits.size(), t1 - t0);
  }
  // (the medical centre's staff, the car dealer in indoor clothes)
  for (const char* n : {"nurse", "doctor", "seller"}) if (std::ifstream(assets.modelPath(std::string("fan_") + n)).good()) addKind(n, std::string("fan_") + n, "", false);
  if (fanKinds.empty()) fanKinds = skierKinds;
  SL_INFO("people: %zu characters (%zu skiers, %zu townsfolk), one skier rig each", kinds_.size(), skierKinds.size(), fanKinds.size());
  return !kinds_.empty();
}

int People::own(const std::string& character) {
  const std::string who = character == "skier_red" ? "skier_drip" : character == "skier_blue" ? "skier_blue" : "", name = "own:" + who;
  if (who.empty() || !assets_) return kind(character);
  for (size_t i = 0; i < kinds_.size(); i++) if (kinds_[i].name == name) return int(i);
  PeopleKind k;
  k.name = name; k.skier = true;
  k.rig = rigModel(*assets_, who, [](double, double, double) { return 0.0; });
  if (!k.rig) return kind(character);
  StickGlove::shared().prepare(*k.rig);
  k.draw = k.rig->body;
  kinds_.push_back(std::move(k));
  return int(kinds_.size()) - 1;
}
void People::fetchRacers(Beside& beside) {
  if (racersAsked_ || !assets_) return;
  racersAsked_ = true;
  for (const char* n : {"racer_a", "racer_b", "racer_c", "racer_d", "racer_e", "racer_f", "racer_g", "racer_h"}) {
    if (!std::ifstream(assets_->modelPath(n)).good()) continue;
    auto got = std::make_shared<PeopleKind>();
    got->name = n; got->skier = true;
    beside.add(got->name, [this, got](gfx::DeferDevice& d) {
      const std::unique_ptr<AssetManager> assets = assetsBeside(*assets_, d);
      got->rig = rigModelApart(*assets, got->name, got->name);
      if (!got->rig) return;
      // (its file: the near body, the middle one, the one for crowds, the number's cloth on the near body and on the middle one)
      auto only = [&](size_t body, size_t cloth) {
        auto m = std::make_shared<Model>(*got->rig->body);
        for (Mesh& e : m->meshes) if (e.primitives.size() > cloth) e.primitives = std::vector<Primitive>{e.primitives[body], e.primitives[cloth]};
        return m;
      };
      got->draw = only(0, 3); got->step = only(1, 4);
    }, [this, got] {
      if (!got->rig || !got->draw) return;
      kinds_.push_back(*got);
      racerKinds.push_back(int(kinds_.size()) - 1);
    });
  }
}
void People::fetchTravellers(Beside& beside) {
  if (travellersAsked_ || !assets_) return;
  travellersAsked_ = true;
  for (const char* n : {"trav_a", "trav_b", "trav_c", "trav_d", "trav_e", "trav_f", "trav_g", "trav_h"}) {
    if (!std::ifstream(assets_->modelPath(n)).good()) continue;
    auto got = std::make_shared<PeopleKind>();
    got->name = n; got->skier = false;
    beside.add(got->name, [this, got](gfx::DeferDevice& d) {
      const std::unique_ptr<AssetManager> assets = assetsBeside(*assets_, d);
      got->rig = rigModelApart(*assets, got->name, got->name);
      if (!got->rig) return;
      auto only = [&](size_t body) {   // (its file: the near body, the middle one, the one for crowds)
        auto m = std::make_shared<Model>(*got->rig->body);
        for (Mesh& e : m->meshes) if (e.primitives.size() > body) { const Primitive p = e.primitives[body]; e.primitives.assign(1, p); }
        return m;
      };
      got->draw = only(0); got->step = only(1);
    }, [this, got] {
      if (!got->rig || !got->draw) return;
      kinds_.push_back(*got);
      travellerKinds.push_back(int(kinds_.size()) - 1);
    });
  }
}
std::vector<int> People::riders(uint32_t order, bool skiers) const {
  std::vector<int> cast = travellerKinds;
  cast.insert(cast.end(), fanKinds.begin(), fanKinds.end());
  if (skiers) cast.insert(cast.end(), skierKinds.begin(), skierKinds.end());
  uint32_t h = order;
  for (size_t i = cast.size(); i > 1; i--) { h = h * 1664525u + 1013904223u; std::swap(cast[i - 1], cast[(h >> 16) % i]); }
  return cast;
}
std::shared_ptr<PeopleKind> People::numbered(const PeopleKind& racer, const gfx::Texture& number) {
  auto k = std::make_shared<PeopleKind>(racer);
  for (std::shared_ptr<Model>* m : {&k->draw, &k->step}) if (*m) {
    auto c = std::make_shared<Model>(**m);
    for (Material& q : c->materials) if (q.name == "number") { q.baseTex = number; q.baseColor = vec4(1); }
    *m = c;
  }
  return k;
}
int People::kind(const std::string& name) const {
  for (size_t i = 0; i < kinds_.size(); i++) if (kinds_[i].name == name) return int(i);
  return -1;
}

void People::submit(Renderer& r, const dvec3& cam, int maxDraw, double view) {
  frame_++;
  drawn_ = 0;
  std::vector<std::pair<double, size_t>> order;
  order.reserve(list_.size());
  for (size_t i = 0; i < list_.size(); i++) {
    const Person& p = list_[i];
    if (p.kind < 0 || p.kind >= int(kinds_.size())) continue;
    double d = glm::length(p.pos - cam);
    if (d > view) continue;
    if (!r.visible(p.pos - dvec3(1.5, 0.5, 1.5), p.pos + dvec3(1.5, 2.4, 1.5))) continue;
    order.push_back({d, i});
  }
  std::sort(order.begin(), order.end());
  if (int(order.size()) > maxDraw) order.resize(size_t(maxDraw));
  for (auto& s : slots_) s->used = false;
  const double dt = std::max(1e-4, dt_);
  for (auto& [d, i] : order) {
    const Person& p = list_[i];
    const PeopleKind& K = kinds_[size_t(p.kind)];
    // the rig this person had last frame: same character, close by
    Slot* best = nullptr;
    double bd = 2.5 + 40 * dt;
    for (auto& s : slots_) {
      if (s->used || s->R.kind != p.kind || s->seen < frame_ - 3) continue;
      double e = glm::length(s->last + s->move * dt - p.pos);   // (where it was going: two of a kind close behind each other at speed swapped bodies, and both twitched)
      if (e < bd) { bd = e; best = s.get(); }
    }
    bool fresh = false;
    if (!best) {
      for (auto& s : slots_) if (!s->used && s->seen < frame_ - 3 && (!best || s->seen < best->seen)) best = s.get();
      if (!best) { slots_.push_back(std::make_unique<Slot>()); best = slots_.back().get(); }
      fresh = true;
    }
    Slot& S = *best;
    int gear = p.poles ? 3 : p.kind % 3;   // (stable per character: rental / sport / pro skis)
    if (fresh || S.R.kind != p.kind || S.gear != gear) {
      S.R.kind = p.kind; S.gear = gear;
      S.R.rig = SkierRig();
      World* w = world_;
      S.R.rig.init(K.rig, gears_[size_t(gear)], true, p.poles, [w](double x, double z, double y) { return w ? w->groundHeight(x, z, y) : 0.0; });
      S.R.animAcc = 1;
      S.speed = 0;
      S.last = p.pos;
      S.move = dvec3(0);
    }
    if (fresh || !S.R.rig.lively()) {   // (everybody with habits of their own: the same ones whenever you come back to them)
      const std::string& n = K.name;
      const uint32_t sd = uint32_t(std::lround(p.pos.x * 3.1)) * 73856093u ^ uint32_t(std::lround(p.pos.z * 3.1)) * 19349663u ^ uint32_t(p.kind * 83492791);
      S.R.rig.giveLife(sd, n == "fan_elder" ? IdleLife::Old : n == "fan_kid" ? IdleLife::Child : p.skis ? IdleLife::OnSkis : IdleLife::Grown);
    }
    if (fresh) S.R.rig.snapPose();
    S.used = true;
    double measured = std::hypot(p.pos.x - S.last.x, p.pos.z - S.last.z) / dt;
    if (fresh || measured > 60) measured = 0;
    S.speed = p.speed >= 0 ? p.speed : lerpd(S.speed, measured, 1 - std::exp(-dt * 8));
    S.move = fresh || measured == 0 ? dvec3(0) : (p.pos - S.last) / dt;
    S.last = p.pos;
    S.seen = frame_;
    // the rig state for what the person does
    RigState st;
    st.heading = p.yaw;
    SkierRig& rig = S.R.rig;
    rig.setCarry(p.pack);
    st.step = p.step;
    st.rack = p.pack ? p.rack : 0; st.rackAt = V3(p.rackAt); st.rackUp = V3(p.rackUp); st.rackOut = V3(p.rackOut); st.rackHand = p.rackHand;
    rig.setSkisVisible(p.skis || p.pack);
    switch (p.anim) {
      case PAnim::Idle: case PAnim::Wave: st.mode = RigMode::Idle; st.wave = p.anim == PAnim::Wave; break;
      case PAnim::Walk: case PAnim::Run:   // (the legs go as fast as the person does; not getting anywhere: it stands)
        st.mode = S.speed > 0.12 ? RigMode::Walk : RigMode::Idle; st.speed = S.speed > 0.12 ? S.speed : 0; break;
      case PAnim::Ski: case PAnim::Tuck:
        st.mode = RigMode::Ski; st.speed = p.speed >= 0 ? p.speed : S.speed > 0.2 ? S.speed : 8;
        st.lean = p.lean; st.crouch = p.anim == PAnim::Tuck ? 0.21 : 0.3 + std::fabs(p.lean) * 0.25; st.tuck = p.anim == PAnim::Tuck;
        st.hasNormal = true; st.normal = world_ ? three::normalize(V3(world_->groundNormal(p.pos.x, p.pos.z, p.pos.y + 0.5))) : three::UP;
        break;
      case PAnim::Sit:
        st.mode = RigMode::Sit; st.hasSeat = true; st.dangle = p.car.how == CarSeatRef::None && p.skis; st.ease = p.car.how == CarSeatRef::None;
        if (p.car.how == CarSeatRef::Figure || p.car.how == CarSeatRef::Bench) { st.seat = V3(0); st.heading = 0; }   // (posed at the origin, as the bake)
        else st.seat = V3(p.pos) + three::UP * (p.car.how == CarSeatRef::Seated ? 0 : 0.45);
        if (p.cabin > 0) st.cabinBench(st.seat.y - p.cabin);
        break;
      case PAnim::Lie:
        st.mode = RigMode::Fall; st.hasFall = true; st.fall.roll = PI / 2; st.fallSide = 1;
        st.hasNormal = true; st.normal = three::UP;
        break;
      default: break;
    }
    // animation LOD (npcs.js): posed every frame near, at a lower rate further off
    S.R.animAcc += dt;
    const bool figure = p.anim == PAnim::Sit && p.car.how == CarSeatRef::Figure;
    const bool bench = p.anim == PAnim::Sit && p.car.how == CarSeatRef::Bench;
    if (d < animNear || S.R.animAcc > (d < animNear * 2.5 ? 0.06 : 0.12) || !S.R.posed) {
      if (figure) {   // (carpeople.js bakeOne: the 'sit' pose at the origin, no blend, then seated in the car)
        rig.rootPos = V3(0);
        rig.snapPose();
        rig.update(0, st);
        rig.poseCarFigure(p.car);
      } else if (bench) {   // (railway.js seatPassengers: the 'sit' pose at the origin, then seatpose.js's relaxed pose)
        rig.rootPos = V3(0);
        rig.snapPose();
        rig.update(0, st);
        rig.poseSeated(SkierRig::SeatedKind(std::clamp(p.car.look, 0, 3)), p.car.x, p.car.vary, p.car.wall);
        if (p.car.driver) rig.poseAtWheel(p.car.t.steerC, p.car.t.tilt, p.car.t.rimR, p.car.steer);
      } else {
        rig.rootPos = V3(p.pos);
        rig.update(std::min(S.R.animAcc, 0.25), st);
        // (a car seat: the legs into the footwell, the heels on that car's floor, the hands on the thighs)
        if (p.anim == PAnim::Sit && p.car.how == CarSeatRef::Seated) {
          SkierRig::SeatLegsOpt o;
          o.driver = p.car.driver; o.hands = true;
          rig.seatLegs(&p.car.car, &p.car.t, p.car.seat, o);
        }
      }
      S.R.pose_();
      S.R.animAcc = 0;
    }
    RigInst& R = S.R;
    R.rig.rootPos = V3(p.pos);   // (the body moves on between the poses; the bones keep the last one)
    if (figure) {   // (fill: on its seat, in the car's frame)
      R.rig.rootPos = V3(p.car.car * glm::dvec4(R.rig.carFig.O, 1));
      R.rig.setRootQuat(three::decomposeQ(p.car.car));
    }
    if (bench) {   // (on its seat, in the seat's own frame: it leans with the car)
      R.rig.rootPos = V3(dvec3(p.car.car[3]));
      R.rig.setRootQuat(three::decomposeQ(p.car.car));
    }
    if (p.worn) { PeopleKind D; D.rig = K.rig; D.draw = p.worn; drawRig(r, R, D, gears_[size_t(S.gear)].get(), p.scale, d < 40, d); }
    else drawRig(r, R, K, gears_[size_t(S.gear)].get(), p.scale, d < 40, d);
    drawn_++;
  }
}

// ---------------------------------------------------------------- npcs.js: the resort's skiers and walkers
namespace {
std::vector<dvec2> resample(const std::vector<dvec2>& pts, double step) {
  std::vector<dvec2> out;
  for (size_t i = 0; i + 1 < pts.size(); i++) {
    dvec2 a = pts[i], b = pts[i + 1];
    double l = std::hypot(b.x - a.x, b.y - a.y);
    for (double t = 0; t < l; t += step) out.push_back(a + (b - a) * (t / l));
  }
  return out;
}
const double HOTELS[8][2] = {{62, 34}, {-74, 44}, {100, -34}, {-108, -60}, {22, 92}, {-36, 108}, {118, 70}, {-128, 22}};
const dvec2 RING_C(0, -4);
constexpr double RING = 15;
double wrapA(double a) { a = std::fmod(a, PI * 2); return a > PI ? a - PI * 2 : a < -PI ? a + PI * 2 : a; }
// townsfolk.js places (village.js: the shop faces the plaza; its door ~6 m in front of its centre)
const dvec2 SHOP_OUT(-32.5, -16.5), GONDOLA_OUT(0, -53), MAP_AT(8, -21.6);
dvec2 hotelOut(int i) { double x = HOTELS[i][0], z = HOTELS[i][1], l = std::hypot(x, z); return dvec2(x - x / l * 12.5, z - z / l * 12.5); }
const char* JACKETS[] = {"#d7263d", "#1546c8", "#f6ae2d", "#2a9d8f", "#ffffff", "#111111", "#e76f51", "#7b2cbf", "#ff6b9a", "#3a86ff"};
constexpr double FAR_NEAR = 160, FAR_FADE = 50;
} // namespace

void Npcs::init(People& people, gfx::Device& dev, World& world, const std::vector<std::vector<dvec2>>& pistes, const Quality& q) {
  people_ = &people; world_ = &world; dev_ = &dev;
  qSkiers_ = q.npcSkiers; qWalkers_ = q.npcWalkers; animNear_ = q.animNear;
  people.animNear = q.animNear;
  for (auto& p : pistes) paths_.push_back(resample(p, 1));
  for (auto& p : pistes) { auto r = resample(p, 2); if (r.size() > 60) farPaths_.push_back(std::move(r)); }
  // (Jan 2 2027, the user: "bots can ski up the mountain, they shouldn't be able to go straight up") which pieces of each
  // run go down: a run ends for them where it would climb
  const bool say = std::getenv("SKI_LEGACY_UPHILL") != nullptr;
  auto pieces = [&](const std::vector<std::vector<dvec2>>& P, std::vector<std::vector<dvec2>>& out, const char* what) {
    for (size_t i = 0; i < P.size(); i++) {
      std::vector<dvec2> parts;
      size_t from = 0, low = 0;
      double lowest = 1e18;
      for (size_t k = 0; k < P[i].size(); k++) {
        const double y = world.pisteHeight(P[i][k].x, P[i][k].y);
        if (y < lowest) { lowest = y; low = k; }
        if (y > lowest + CLIMB) {   // (on from the top of that rise)
          if (low > from + 20) parts.push_back({double(from), double(low)});
          size_t t = k;
          double top = y;
          for (size_t q = k; q < P[i].size(); q++) { const double v = world.pisteHeight(P[i][q].x, P[i][q].y); if (v > top) { top = v; t = q; } else if (v < top - CLIMB) break; }
          if (say) SL_INFO("[uphill] %s %zu of %zu points climbs %.1f m from point %zu to %zu, (%.0f, %.0f) to (%.0f, %.0f)", what, i, P[i].size(), top - lowest, low, t, P[i][low].x, P[i][low].y, P[i][t].x, P[i][t].y);
          from = low = k = t; lowest = top;
        }
      }
      if (low > from + 20) parts.push_back({double(from), double(low)});
      out.push_back(std::move(parts));
    }
  };
  pieces(paths_, down_, "run"); pieces(farPaths_, farDown_, "far run");
  // the far figures: skis, legs (dark), jacket (tinted per instance), helmet; one model per jacket colour
  for (int c = 0; c < 10; c++) {
    vec3 tint = glm::mix(hexColor(JACKETS[c]), vec3(1), 0.15f);
    Geo all;
    auto box = [&](float w, float h, float d, float x, float y, float z, const char* col) {
      Geo g = boxGeo(w, h, d);
      g.translate(x, y, z);
      g.col.assign(g.pos.size(), hexColor(col) * tint);
      all.append(g);
    };
    box(0.09f, 0.03f, 1.65f, -0.11f, 0.02f, 0.1f, "#30343c"); box(0.09f, 0.03f, 1.65f, 0.11f, 0.02f, 0.1f, "#30343c");
    box(0.13f, 0.78f, 0.16f, -0.11f, 0.42f, 0.04f, "#1d2230"); box(0.13f, 0.78f, 0.16f, 0.11f, 0.42f, 0.04f, "#1d2230");
    box(0.44f, 0.62f, 0.3f, 0, 1.12f, 0.12f, "#ffffff");
    box(0.22f, 0.24f, 0.24f, 0, 1.55f, 0.2f, "#e8ecf2");
    Material m;
    m.metallic = 0; m.roughness = 1; m.vertexColor = true;
    farModels_.push_back(buildModel(dev, {{std::move(all), m}}, "far-skier"));
  }
  farBatches_.resize(10); farInst_.resize(10); farCap_.assign(10, 0);
  for (const auto& p : farPaths_) farY_.emplace_back(p.size(), vec3(-1e9f));
  int n = int(std::round(60 + 5 * qSkiers_));
  for (int i = 0; i < n && !farPaths_.empty(); i++) { Far f; f.colour = i % 10; spawnFar(f, true); far_.push_back(f); }
  SL_INFO("npcs: up to %d skiers on the pistes, %d walkers in the village, %zu far skiers (animNear %.0f m)", qSkiers_, qWalkers_, far_.size(), animNear_);
}

/// how far down its run a skier at u can go: to where it would climb (its beginning counts as part of the first piece)
double Npcs::downEnd(int path, double u) const {
  if (path < 0 || size_t(path) >= down_.size()) return 1e9;
  for (const dvec2& d : down_[size_t(path)]) if (u < d.y) return u >= d.x - 2 ? d.y : u;
  return double(paths_[size_t(path)].size());
}

void Npcs::spawnFar(Far& o, bool anywhere) {
  o.path = int(rnd() * double(farPaths_.size())) % int(farPaths_.size());
  for (int k = 0; k < 20 && farDown_[size_t(o.path)].empty(); k++) o.path = int(rnd() * double(farPaths_.size())) % int(farPaths_.size());
  o.from = 0; o.to = double(farPaths_[size_t(o.path)].size());
  if (const auto& D = farDown_[size_t(o.path)]; !D.empty()) { const dvec2& d = D[std::min(D.size() - 1, size_t(rnd() * double(D.size())))]; o.from = d.x; o.to = d.y; }
  o.u = o.from + (anywhere ? rnd() * 0.9 : rnd() * 0.3) * std::max(1.0, o.to - o.from - 4);
  o.v = 4 + rnd() * 5; o.amp = 3 + rnd() * 7; o.wave = 22 + rnd() * 26; o.phase = rnd() * 6.28;
  o.heading = 0;
}

std::unique_ptr<RigInst> Npcs::takeRig(int k, int& gear) {
  std::unique_ptr<RigInst> r;
  gear = k % 3;
  if (!pool_.empty()) { r = std::move(pool_.back()); pool_.pop_back(); gear = r->gear; return r; }
  const auto& sk = people_->skierKinds;
  if (sk.empty()) return nullptr;
  r = std::make_unique<RigInst>();
  int kind = sk[size_t(k) % sk.size()];
  r->kind = kind; r->gear = gear;
  World* w = world_;
  // (makeSkier: makeRig(others[k % 6], ['rental', 'sport', 'pro'][k % 3]); native: with poles, the hands are posed to hold them)
  r->rig.init(people_->kindOf(kind).rig, people_->gear(gear), true, true, [w](double x, double z, double y) { return w->groundHeight(x, z, y); });
  { static uint32_t born = 7; born += 7919; r->rig.giveLife(born, IdleLife::OnSkis); }
  return r;
}
void Npcs::releaseRig(std::unique_ptr<RigInst> r) { if (r) r->rig.setCarry(false); if (r && pool_.size() < 16) pool_.push_back(std::move(r)); }

void Npcs::Skier::knock(const dvec3& dv, double spin) {
  if (rest) { rest = false; v = 0; }
  dvec2 q(std::sin(heading) * v + dv.x, std::cos(heading) * v + dv.z);
  v = glm::length(q);
  if (v > 0.3) heading = std::atan2(q.x, q.y);
  thrown = dvec3(q.x, dv.y, q.y); fresh = true; doll.reset();
  fall = 1; ft = 0; fspin = spin; fside = spin >= 0 ? 1 : -1; cool = 6; brake = 0; rate = 0;
}

// One skier's step: where it wants to go (its own line of turns down the run, bent round whoever and whatever is in the
// way), and what the skis let it do: the turn rate is the edge's sideways pull over the speed (as Player::turnRateAt,
// with less of it than you can get: LAT), a tighter bend ahead is braked down for first, the slope and the air do the rest
void Npcs::startDoll(Skier& s, const dvec3& player) {
  int busy = 0;
  for (const Skier& o : skiers_) busy += o.doll ? 1 : 0;
  if (!s.R || (busy >= 5 && !s.hurt) || glm::length(s.pos - player) > 90) return;
  DollPose p;
  s.R->rig.readDoll(p);
  if (glm::length(p.pelvis - V3(s.pos)) > 2.5) return;   // (not posed yet)
  s.doll = std::make_unique<Skier::Doll>();
  s.doll->b.world = world_; s.doll->b.scenery = const_cast<Scenery*>(scenery); s.doll->b.solids = solids;
  s.doll->b.bind(s.doll->d);
  const double sp = glm::length(s.thrown), side = s.fside;
  const V3 d = sp > 0.3 ? V3(s.thrown / sp) : V3(std::sin(s.heading), 0, std::cos(s.heading)), up(0, 1, 0), right = glm::cross(d, up);
  const V3 spin = glm::cross(up, right * side) * clampd(1.2 + sp * 0.2, 1.2, 4.5) + glm::cross(up, d) * clampd(sp * 0.15, 0, 3);
  s.doll->d.start(p, V3(s.thrown), spin, 0.7, unsigned(rnd() * 1e6) + 1);
  if (s.hurt) for (int i = 0; i < 2; i++) s.doll->d.open(i);   // (that hard, no binding holds)
  s.doll->b.look(s.doll->d.centre());
}

void Npcs::moveDoll(Skier& s, double dt) {
  Ragdoll& d = s.doll->d;
  if (s.fall == 3 || s.fall == 4) d.follow(V3(s.pos.x, s.pos.y + 0.6, s.pos.z));
  s.doll->acc = std::min(s.doll->acc + dt, 0.1);
  while (s.doll->acc >= 1 / 120.0) {
    s.doll->acc -= 1 / 120.0;
    if (!d.on()) continue;
    if (d.body()) s.doll->b.look(d.centre());
    d.step(1 / 120.0);
  }
  if (s.fall == 1 || s.fall == 2) {
    const V3 c = d.pose(1).pelvis;
    s.pos = dvec3(c.x, std::max(world_->pisteHeight(c.x, c.z), c.y - 0.95), c.z);
    s.vel = dvec3(d.velocity()); s.v = glm::length(s.vel);
    if (s.fall == 1) { if (d.quiet() > 0.2 || s.ft > 13) { s.fall = 2; s.ft = 0; } return; }
    if (s.hurt ? !s.hung : s.ft < 0.8 + s.face * 1.5) return;   // (hung, still lying: the rescuer is there to help)
    // up: the pose of getting up lies on one side, the head to `fside`
    const DollPose p = d.pose(1);
    V3 h = p.chest - p.pelvis; const V3 U = three::normalize(h), R = (p.hip[1] - p.hip[0]) + (p.sh[1] - p.sh[0]);
    h.y = 0;
    if (glm::length(h) > 0.12) {
      const V3 f = glm::cross(V3(0, 1, 0), three::normalize(h));
      s.fside = glm::dot(f, glm::cross(U, R)) >= 0 ? 1 : -1;
      s.heading = std::atan2(f.x * s.fside, f.z * s.fside);
    }
    s.fall = 3; s.ft = 0; s.v = 0; s.vel = dvec3(0); s.hung = false;
    d.letGo();
    return;
  }
  if (s.fall == 5) return;
  s.pos.y = world_->pisteHeight(s.pos.x, s.pos.z);
  if (s.fall == 3) {
    s.v = 0;
    if (s.ft > 1.55) { s.ft = 0; if (s.hurt) s.fall = 5; else if (d.lost[0] || d.lost[1]) s.fall = 4; else { s.fall = 0; s.lean = 0; s.doll.reset(); s.R ? s.R->rig.setCarry(false) : void(); } }
    return;
  }
  // on foot to the ski, pick it up, the next one, then on again
  int k = -1; double bd = 1e9; V3 to(0);
  for (int i = 0; i < 2; i++) if (d.lost[i]) { const V3 q = d.skiAt(i); const double l = std::hypot(q.x - s.pos.x, q.z - s.pos.z); if (l < bd) { bd = l; k = i; to = q; } }
  if (k < 0 || s.ft > 45) { s.fall = 0; s.ft = 0; s.v = 0; s.lean = 0; s.doll.reset(); if (s.R) s.R->rig.setCarry(false); return; }
  if (bd < 0.7) { d.lost[k] = false; s.v = 0; return; }
  const double want = std::atan2(to.x - s.pos.x, to.z - s.pos.z), dh = std::atan2(std::sin(want - s.heading), std::cos(want - s.heading));
  s.heading += clampd(dh * std::min(1.0, dt * 5), -3 * dt, 3 * dt);
  s.v = lerpd(s.v, 1.25 * std::max(0.2, std::cos(dh)), std::min(1.0, dt * 4));
  s.pos.x += std::sin(s.heading) * s.v * dt; s.pos.z += std::cos(s.heading) * s.v * dt;
  s.pos.y = world_->pisteHeight(s.pos.x, s.pos.z);
  s.vel = dvec3(std::sin(s.heading) * s.v, 0, std::cos(s.heading) * s.v);
}

/// The rescuer is with skier `id`: up again. Then in the harness on the rope, the seat there. Then in the cabin: gone.
void Npcs::helpUp(int id) { if (Skier* s = hurtOne(id)) { if (s->doll) s->hung = true; else { s->fall = 3; s->ft = 0; } } }
void Npcs::hang(int id, const dvec3& seat, double yaw) { if (Skier* s = hurtOne(id)) { s->fall = 5; s->hung = true; s->pos = seat; s->heading = yaw; s->v = 0; s->vel = dvec3(0); } }
void Npcs::taken(int id) {
  for (size_t i = 0; i < skiers_.size(); i++) if (skiers_[i].hurt == id) {
    if (skiers_[i].R) skiers_[i].R->rig.setSkisVisible(true);
    releaseRig(std::move(skiers_[i].R));
    skiers_.erase(skiers_.begin() + long(i));
    return;
  }
}

/// You run into skier s: a brush pushes you both, a real hit puts them down, and one at over 100 km/h so badly that they
/// stay there until the rescue helicopter comes. true: they fell.
bool Npcs::hitByYou(Skier& s, const dvec3& player) {
  const dvec2 d(player.x - s.pos.x, player.z - s.pos.z);
  if (!playerSkis || s.hurt || glm::length(d) >= 0.85 || std::fabs(player.y - s.pos.y) >= 2) return false;
  const double c = glm::length(dvec2(s.vel.x - playerVel.x, s.vel.z - playerVel.z));
  if (s.rest && c < 1.5) return false;   // (you stand beside them)
  if (!bump.on) bumps++;
  bump = {true, (s.vel - playerVel) * 0.4, c};
  if (c <= 3) return false;
  const bool bad = onHurt && glm::length(playerVel) > 100 / 3.6 && c > 40 / 3.6;
  s.knock((playerVel - s.vel) * 0.55, rnd() < 0.5 ? 3 : -3);
  fallen++;
  if (bad) { s.hurt = ++hurts_; SL_INFO("npcs: you hit skier %d at %.0f km/h (%.0f between you): the rescue helicopter comes for them", s.hurt, glm::length(playerVel) * 3.6, c * 3.6); onHurt(s.hurt); }
  return true;
}

void Npcs::moveSkier(Skier& s, double dt, const dvec3& player) {
  constexpr double LAT = 8.0, TURN = 1.35, BRAKE = 4.2;
  const auto& P = paths_[size_t(s.path)];
  const int n = int(P.size());
  dt = std::min(dt, 0.1);
  s.cool = std::max(0.0, s.cool - dt);
  // how far along its run it is: the nearest point of the line near where it was
  {
    int best = int(s.u); double bd = 1e18;
    for (int i = std::max(0, int(s.u) - 3); i <= std::min(n - 2, int(s.u) + 12); i++) { const double d = std::hypot(P[size_t(i)].x - s.pos.x, P[size_t(i)].y - s.pos.z); if (d < bd) { bd = d; best = i; } }
    s.u = std::max(s.u, double(best));
  }
  if (s.fall) {
    s.ft += dt;
    if (s.fresh) { s.fresh = false; startDoll(s, player); }
    if (s.doll) { moveDoll(s, dt); return; }
    if (s.fall == 1) {   // tumbling, then sliding out on its side: the snow brakes it, the slope pulls
      const double hx = std::sin(s.heading), hz = std::cos(s.heading);
      const double sl = (world_->pisteHeight(s.pos.x - hx, s.pos.z - hz) - world_->pisteHeight(s.pos.x + hx, s.pos.z + hz)) / 2;
      s.v = std::max(0.0, s.v + (9.81 * clampd(sl, -0.6, 0.6) - 0.52 * 9.81) * dt);
      s.heading += s.fspin * std::exp(-s.ft * 1.6) * dt * std::min(1.0, s.v / 4);
      s.pos.x += hx * s.v * dt; s.pos.z += hz * s.v * dt;
      if (s.v < 0.25 && s.ft > 0.7) { s.fall = 2; s.ft = 0; s.v = 0; }
    } else if (s.fall == 2) { if (!s.hurt && s.ft > 1.6 + s.face * 2) { s.fall = 3; s.ft = 0; } }
    else if (s.fall == 5) return;
    else if (s.ft > 1.7) { s.fall = s.hurt ? 5 : 0; s.ft = 0; s.v = 0; s.lean = 0; }
    s.pos.y = world_->pisteHeight(s.pos.x, s.pos.z);
    s.vel = dvec3(std::sin(s.heading) * s.v, 0, std::cos(s.heading) * s.v);
    return;
  }
  // (in a lane through the forest they swing no wider than it is)
  const dvec2 mid = P[size_t(std::clamp(int(s.u + 6), 0, n - 1))];
  // (its run goes on to the lift: there it runs out straight and stops behind whoever waits)
  const double end = downEnd(s.path, s.u), left = dragOf(s.path) < 0 ? std::min(n - 1.0, end) - s.u : 1e9;
  const double rw = world_->runAt(mid.x, mid.y).w, amp = (rw > 4 ? std::min(s.amp, std::max(1.5, rw - 4.5)) : s.amp) * clampd((left - 4) / 24, 0, 1);
  auto line = [&](double u, double off) {
    const int i = std::clamp(int(u), 0, n - 2);
    const dvec2 a = P[size_t(i)], b = P[size_t(i + 1)], t = b - a;
    const double l = std::max(1e-6, glm::length(t));
    return a + t * clampd(u - i, 0, 1) + dvec2(-t.y, t.x) / l * (std::sin(u / s.wave * 6.283 + s.phase) * amp + off);
  };
  const dvec2 p(s.pos.x, s.pos.z), f(std::sin(s.heading), std::cos(s.heading)), rt(f.y, -f.x);   // (rt: toward +heading)
  // whoever is downhill has right of way: slow down behind them and pass wide
  double away = 0, room = 1e9, ease = 0;   // (ease: how much of its speed it takes off to let somebody pass)
  auto avoid = [&](const dvec2& q, const dvec2& qv, double r) {
    const dvec2 d = q - p;
    const double ahead = glm::dot(d, f), side = glm::dot(d, rt), look = 5 + s.v * 1.5;
    if (ahead < -0.5 || ahead > look) return;
    const double t = clampd(ahead / std::max(1.0, s.v - glm::dot(qv, f)), 0, 2), sd = side + glm::dot(qv, rt) * t, need = r + 0.9;
    if (std::fabs(sd) > need) return;
    away += (sd >= 0 ? -1 : 1) * (need - std::fabs(sd) + 0.4) * (1 - ahead / look * 0.6);
    if (std::fabs(sd) < r * 0.8) room = std::min(room, std::max(0.0, ahead - r) + std::max(0.0, glm::dot(qv, f)) * 0.8);
  };
  for (const Skier& o : skiers_) {
    if (&o == &s || std::fabs(o.pos.x - s.pos.x) > 32 || std::fabs(o.pos.z - s.pos.z) > 32) continue;
    avoid(dvec2(o.pos.x, o.pos.z), dvec2(o.vel.x, o.vel.z), 1.1);
    // (two side by side swinging toward each other: where they come closest in the next seconds, not only what is ahead.
    // Each turns away from the other; the one uphill checks its speed too and lets the other go first)
    const dvec2 d(o.pos.x - s.pos.x, o.pos.z - s.pos.z), w(o.vel.x - s.vel.x, o.vel.z - s.vel.z);
    const double ww = glm::dot(w, w), T = 2.6;
    if (ww < 0.5 || o.fall == 2 || o.fall == 4) continue;
    const double t = clampd(-glm::dot(d, w) / ww, 0, T), near = glm::length(d + w * t), need = 2.6;
    if (t <= 0 || near >= need) continue;
    const double sd = glm::dot(d, rt), urge = (1 - t / T) * (need - near + 0.8);
    away += (sd >= 0 ? -1 : 1) * urge * 2.4;
    const bool yields = std::fabs(o.u - s.u) > 0.5 ? s.u < o.u : &s > &o;
    if (yields) ease = std::max(ease, clampd(1.3 * (1 - t / T), 0, 1));
  }
  avoid(dvec2(player.x, player.z), dvec2(playerVel.x, playerVel.z), 1.5);
  if (scenery)
    for (double a : {3.0, 7.0, 12.0}) {
      const dvec2 q = p + f * a;
      if (const auto* T = scenery->treeAt(q.x, q.y, 1.0, false)) avoid(dvec2(T->x, T->z), dvec2(0), 1.0);
    }
  // (the crossing's red lamps: who can still stop does)
  // the way to a point of its line a second or so ahead
  const double L = clampd(s.v * 1.0, 4.5, 15);
  const dvec2 to = line(std::min(double(n - 2), s.u + L), 0) - p;
  double want = std::atan2(to.x, to.y) + clampd(away * 0.35, -0.9, 0.9), dh = want - s.heading;
  dh = std::atan2(std::sin(dh), std::cos(dh));
  const double cap = std::min(TURN, LAT / std::max(1.0, s.v)), ask = 2 * std::sin(clampd(dh, -1.5, 1.5)) * std::max(2.0, s.v) / std::max(4.5, glm::length(to));
  s.rate += clampd(clampd(ask, -cap, cap) - s.rate, -2.5 * dt, 2.5 * dt);   // (from one edge over to the other takes its time)
  s.rate = clampd(s.rate, -cap, cap);
  // the speed the turn asked for allows, its own pace, the room ahead
  double vt = s.maxV;
  const double k = std::fabs(ask) / std::max(2.0, s.v);
  if (k > 0.01) vt = std::min(vt, std::sqrt(LAT * 0.85 / k));
  if (ease > 0) vt = std::min(vt, std::max(2.0, s.v * (1 - 0.55 * ease)));
  if (room < 1e8) vt = std::min(vt, std::sqrt(2 * BRAKE * 0.7 * std::max(0.0, room - 1.0)));
  if (left < 80) vt = std::min(vt, std::sqrt(2 * 1.9 * std::max(0.0, left - 4)));
  const double sl = (world_->pisteHeight(s.pos.x - f.x, s.pos.z - f.y) - world_->pisteHeight(s.pos.x + f.x, s.pos.z + f.y)) / 2;
  const double g = 9.81 * sl / std::sqrt(1 + sl * sl) - 0.04 * 9.81 - 0.0032 * s.v * s.v - 0.012 * s.v * std::fabs(s.rate);
  const double over = clampd((s.v - vt) / 1.5, 0, 1);
  s.brake += clampd(over - s.brake, -2.5 * dt, 4 * dt);
  s.v = std::max(0.0, s.v + (g - s.brake * BRAKE - std::max(0.0, s.brake > 0.5 ? g : 0.0)) * dt);
  if (s.v < 1.6 && room > 4 && over <= 0 && left > 5 && sl > -0.05) s.v = std::min(1.6, s.v + 1.2 * dt);   // (a push of the poles, on the flat: never up a slope)
  else if (s.v < 0.3 && sl <= -0.05) s.stay += dt;
  // the skis brake by standing across the way: a little in a turn, far across only to stop. They come round to the other
  // side through flat, never at once (it was brake x the turn's sign: the skis jumped by 90 degrees between two pictures)
  const double hard = s.brake > 0.8 && vt < 2.5 ? 0.45 : 0, side = std::fabs(s.rate) > 0.15 ? sign(s.rate) : s.skidSide;
  if (side != s.skidSide && std::fabs(s.skid) < 0.08) s.skidSide = side;
  const double across = side == s.skidSide ? s.skidSide * s.brake * (0.12 + 0.22 * std::min(1.0, std::fabs(s.rate) / 0.35) + hard) : 0;
  if (left < 14 && s.v < 0.4) s.stay += dt;
  s.skid += clampd(across - s.skid, -1.6 * dt, 1.6 * dt);
  s.heading += s.rate * dt;
  worstLat = std::max(worstLat, s.v * std::fabs(s.rate));
  const double lat = s.v * s.rate;
  s.lean = lerpd(s.lean, clampd(-lat / 9.0, -1, 1), 1 - std::exp(-dt * 6));
  s.pos.x += std::sin(s.heading) * s.v * dt; s.pos.z += std::cos(s.heading) * s.v * dt;
  s.pos.y = world_->pisteHeight(s.pos.x, s.pos.z);
  s.vel = dvec3(std::sin(s.heading) * s.v, 0, std::cos(s.heading) * s.v);
  // contacts: a brush only checks them, a real hit puts them down
  auto meet = [&](const dvec3& q, const dvec3& qv, double r) { const dvec3 d(q.x - s.pos.x, 0, q.z - s.pos.z); return glm::length(d) < r && std::fabs(q.y - s.pos.y) < 2 ? glm::length(dvec2(s.vel.x - qv.x, s.vel.z - qv.z)) : -1.0; };
  if (s.cool <= 0) {
    for (Skier& o : skiers_) {
      if (&o == &s || o.hurt) continue;
      const double c = meet(o.pos, o.vel, 0.75);
      if (c < 0) continue;
      const dvec3 dv = (o.vel - s.vel) * 0.5;
      if (c > 5) { o.knock(-dv, -2.5); s.knock(dv, 2.5); fallen += 2; hitSkier++; if (std::getenv("SKI_LEGACY_NPCFALL")) SL_INFO("[npcfall] two skiers: %.1f m/s, u %.0f / %.0f of path %d / %d, rest %d / %d", c, s.u, o.u, s.path, o.path, int(s.rest), int(o.rest)); return; }
      s.v *= std::exp(-dt * 5);
    }
    if (hitByYou(s, player)) return;
    if (scenery && s.v > 3) if (scenery->treeAt(s.pos.x, s.pos.z, 0.35, false)) { if (std::getenv("SKI_LEGACY_NPCFALL")) SL_INFO("[npcfall] a tree: %.1f m/s at (%.0f, %.0f), half width %.1f, u %.0f of path %d", s.v, s.pos.x, s.pos.z, rw, s.u, s.path); s.knock(-s.vel * 0.9, 2); fallen++; hitTree++; }
  }
}

int Npcs::dragOf(int path) const {
  if (drags && path >= 0) for (size_t k = 0; k < drags->lines().size(); k++) if (drags->lines()[k].run == path) return int(k);
  return -1;
}
// At a button lift: up the queue one behind the other, onto the next free plate, pulled up on their skis, and at the top
// off down the short run again
void Npcs::moveDrag(size_t i, double dt, const dvec3& player) {
  Skier& s = skiers_[i];
  const size_t li = size_t(s.drag);
  auto& l = drags->lines()[li];
  dt = std::min(dt, 0.1);
  s.lean *= std::exp(-dt * 6); s.brake = 0; s.skid *= std::exp(-dt * 6); s.rate = 0;
  if (s.plate >= 0) {
    const DragLifts::Tow t = drags->tow(li, s.plate);
    const dvec3 d = t.pos - s.pos;
    const double k = 1 - std::exp(-dt * 3.2);
    s.v += (DragLifts::SPEED - s.v) * (1 - std::exp(-dt * 2.5));
    s.pos.x += d.x * k + std::sin(t.heading) * s.v * dt * (1 - k); s.pos.z += d.z * k + std::cos(t.heading) * s.v * dt * (1 - k);
    s.heading += wrapA(t.heading - s.heading) * (1 - std::exp(-dt * 5));
    if (t.top) { drags->release(li, s.plate); s.drag = s.plate = -1; s.u = 1; s.v = DragLifts::SPEED; s.path = l.run; }
  } else {
    int place = drags->active() && drags->myWait() > 0 && std::hypot(player.x - l.load().x, player.z - l.load().y) < 12 ? 1 : 0;
    for (size_t k = 0; k < i; k++) if (skiers_[k].drag == s.drag && skiers_[k].plate < 0) place++;
    const dvec2 q = l.track(DragLifts::Line::LOAD - 1.7 * place, place ? 0.12 * std::sin(double(i) * 2.3) : 0.0), d(q.x - s.pos.x, q.y - s.pos.z);
    const double dist = glm::length(d), want = std::min(2.6, dist * 1.2);
    s.v += clampd(want - s.v, -4 * dt, 2 * dt);
    if (dist > 0.05) { s.pos.x += d.x / dist * std::min(dist, s.v * dt); s.pos.z += d.y / dist * std::min(dist, s.v * dt); }
    const double to = dist > 1.4 ? std::atan2(d.x, d.y) : l.yaw;
    s.heading += clampd(wrapA(to - s.heading), -2.2 * dt, 2.2 * dt);
    if (place == 0 && dist < 0.35 && std::fabs(wrapA(l.yaw - s.heading)) < 0.25) if (const int h = drags->nextFree(li); h >= 0) { s.plate = h; drags->take(li, h, DragLifts::Skier); }
  }
  s.pos.y = world_->pisteHeight(s.pos.x, s.pos.z);
  s.vel = dvec3(std::sin(s.heading) * s.v, 0, std::cos(s.heading) * s.v);
}

// Somebody new on the pistes near p: most alone, many in twos and threes down the same run, now and then a ski class in
// a snake behind its teacher, and some standing at the edge of the run, having a rest or waiting for the others
// (filling: you have only just come here, by lift, car or travel, so the run is already busy)
int Npcs::runAt(const dvec3& p, double& at) const {
  int mine = -1;
  double best = 70;
  for (size_t i = 0; i < paths_.size(); i++)
    for (size_t u = 0; u < paths_[i].size(); u += 5) {
      const double d = std::hypot(paths_[i][u].x - p.x, paths_[i][u].y - p.z);
      if (d < best) { best = d; mine = int(i); at = double(u); }
    }
  return mine;
}
int Npcs::crowd(int mine) const {
  auto hash = [](int k) { const double h = std::sin(k * 127.1 + 11.7) * 43758.5453; return h - std::floor(h); };
  const int most = std::min(maxSkiers, qSkiers_);
  double n = 3.5;   // (off the runs: whoever can be seen from here)
  if (mine >= 0) {
    const double kind = hash(mine), t = clock_ / 150 + kind * 40;
    const int k = int(std::floor(t));
    const double f = t - k, wave = lerpd(hash(k * 31 + mine * 7), hash((k + 1) * 31 + mine * 7), f * f * (3 - 2 * f));
    if (dragOf(mine) >= 0) n = 6 + 4 * wave;          // (a beginners' hill)
    else if (kind < 0.25) n = 1 + 2.2 * wave;         // (one or two)
    else if (kind < 0.80) n = 3 + 4.5 * wave;         // (a few: most runs, most of the time)
    else n = most * (0.55 + 0.45 * wave);             // (where everybody goes)
  }
  return std::clamp(int(std::round(n * (0.25 + 0.75 * dayFactor_))), 1, std::max(1, most));
}

void Npcs::spawnSkier(const dvec3& p, bool filling, const Where& w) {
  if (paths_.empty()) return;
  // every place on the runs round about; the run you are on yourself gets most of them, above and below you
  struct Spot { int path; size_t u; };
  std::vector<Spot> own, others;
  int mine = -1;
  double best = 70;
  for (size_t i = 0; i < paths_.size(); i++)
    for (size_t u = 14; u + 66 < paths_[i].size(); u += 5) {
      const double d = std::hypot(paths_[i][u].x - p.x, paths_[i][u].y - p.z);
      if (d < best) { best = d; mine = int(i); }
    }
  const double least = filling ? 26 : 90;
  for (size_t i = 0; i < paths_.size(); i++) {
    if (paths_[i].size() < 100) continue;
    for (size_t u = 14; u + 66 < paths_[i].size(); u += 5) {
      if (downEnd(int(i), double(u)) < double(u) + 60) continue;
      const double d = std::hypot(paths_[i][u].x - p.x, paths_[i][u].y - p.z);
      if (d > least && d < 320) (int(i) == mine ? own : others).push_back({int(i), u});
    }
  }
  if (w.path >= 0) {
    own.clear(); others.clear();
    for (size_t u = 14; u + 66 < paths_[size_t(w.path)].size(); u += 5) if (double(u) >= w.from && double(u) <= w.to && downEnd(w.path, double(u)) > double(u) + 60) own.push_back({w.path, u});
  }
  const std::vector<Spot>& from = own.empty() || (!others.empty() && rnd() > 0.62) ? others : own;
  if (from.empty()) return;
  {
    const Spot at = from[std::min(from.size() - 1, size_t(rnd() * double(from.size())))];
    const int pi = at.path;
    const auto& path = paths_[size_t(pi)];
    const size_t u = at.u;
    const dvec2 q = path[u];
    const double what = rnd();
    const bool rest = what < 0.20 && w.room > 1 && w.path < 0, lesson = !rest && what < 0.30 && w.room >= 5 && w.path < 0;
    const int n = std::min(std::max(1, w.room), lesson ? 5 : rest ? 2 + int(rnd() * 2.5) : what < 0.62 ? 1 : what < 0.88 ? 2 : 3);
    const double v = w.pace > 0 ? w.pace * 0.8 : 3 + rnd() * 4, amp = lesson ? 6 : 4 + rnd() * 8, wave = lesson ? 34 : 26 + rnd() * 30, phase = rnd() * 6.28, maxV = w.pace > 0 ? w.pace : lesson ? 5.5 : 7 + rnd() * 9;
    const double side = rnd() < 0.5 ? -1 : 1, rw = world_->runAt(q.x, q.y).w, edge = rw > 4 ? std::max(3.0, rw - 1.4 - rnd() * 1.4) : 9 + rnd() * 3;
    for (int k = 0; k < n; k++) {
      Skier s;
      s.R = takeRig(int(rnd() * 6), s.gear);
      if (!s.R) return;
      s.R->rig.setSkisVisible(true);
      s.R->rig.setCarry(false);
      s.R->animAcc = 1;
      s.path = pi; s.u = std::max(1.0, double(u) - k * (lesson ? 5.0 : rest ? 1.7 : 6 + rnd() * 7)); s.v = v; s.amp = amp; s.wave = wave; s.maxV = maxV;
      s.phase = lesson ? phase : phase + (rnd() - 0.5) * 2.2;   // (a class follows its teacher's own line)
      s.rest = rest; s.side = side * (edge + (rnd() - 0.5) * 1.6); s.face = rnd();
      {   // (each at its own place on its own line, already under way: the whole group used to start on one spot and fell over each other)
        const int i = std::clamp(int(s.u), 0, int(path.size()) - 2);
        const dvec2 pa = path[size_t(i)], pb = path[size_t(i + 1)], t = pb - pa;
        const double l = std::max(1e-6, glm::length(t)), room = rw > 4 ? std::min(amp, std::max(1.5, rw - 4.5)) : amp;
        const dvec2 at0 = pa + t * clampd(s.u - i, 0, 1) + dvec2(-t.y, t.x) / l * (std::sin(s.u / s.wave * 6.283 + s.phase) * room);
        s.pos = dvec3(at0.x, world_->pisteHeight(at0.x, at0.y), at0.y);
        s.heading = std::atan2(t.x, t.y);
        s.vel = dvec3(std::sin(s.heading) * s.v, 0, std::cos(s.heading) * s.v);
      }
      if (const int dl = dragOf(pi); dl >= 0) {   // (a beginners' hill: gentle and slow, and half of them are on their way up)
        s.maxV = std::min(s.maxV, 5.2); s.amp = std::min(s.amp, 6.5); s.v = std::min(s.v, 3.5);
        if (!rest && rnd() < 0.55) if (const int h = drags->freeOnTheWay(size_t(dl), p, least); h >= 0) {
          drags->take(size_t(dl), h, DragLifts::Skier);
          s.drag = dl; s.plate = h; s.pos = drags->tow(size_t(dl), h).pos; s.heading = drags->lines()[size_t(dl)].yaw; s.v = DragLifts::SPEED;
        }
      }
      skiers_.push_back(std::move(s));
    }
    return;
  }
}

std::vector<dvec2> Npcs::route(const dvec2& from, const dvec2& to) {
  double lane = (rnd() - 0.5) * 1.8;
  if (world_->village().loaded()) return world_->village().route(from, to, lane);   // (along the village's streets)
  auto ang = [](const dvec2& p) { return std::atan2(p.y - RING_C.y, p.x - RING_C.x); };
  auto ringPt = [&](double a) { return dvec2(RING_C.x + std::cos(a) * (RING + lane), RING_C.y + std::sin(a) * (RING + lane)); };
  double a0 = ang(from), a1 = ang(to);
  double r0 = glm::length(from - RING_C), r1 = glm::length(to - RING_C);
  std::vector<dvec2> pts;
  if (std::fabs(wrapA(a1 - a0)) < 0.5 || (r0 < RING + 4 && r1 < RING + 4 && std::fabs(wrapA(a1 - a0)) < 1.2)) { pts.push_back(to); return pts; }
  if (r0 > RING + 2) pts.push_back(ringPt(a0));
  double da = wrapA(a1 - a0);
  int steps = std::max(1, int(std::ceil(std::fabs(da) / 0.3)));
  for (int k = 1; k < steps; k++) pts.push_back(ringPt(a0 + da * k / steps));
  if (r1 > RING + 2) pts.push_back(ringPt(a1));
  pts.push_back(to);
  return pts;
}

void Npcs::ensureWalkers(const dvec3& p) {
  bool inVillage = std::hypot(p.x, p.z) < 500;
  if (inVillage && walkers_.empty()) {
    for (int i = 0; i < qWalkers_; i++) {
      Walker w;
      int gear = 0;
      w.R = takeRig(i + 3, gear);
      if (!w.R) return;
      bool carry = i % 2 == 0;
      w.R->rig.setSkisVisible(carry);
      w.R->rig.setCarry(carry);
      double a = rnd() * 6.28, r = 14 + rnd() * 2;
      w.pos = dvec3(std::cos(a) * r, 0, std::sin(a) * r - 4);
      w.wait = rnd() * 4; w.heading = rnd() * 6.28; w.speed = 0; w.carry = carry;
      w.pace = 1.2 + 0.25 * double((i * 7) % 5) / 4;   // (each at a pace of its own, all of them a walk: 1.2 .. 1.45 m/s)
      walkers_.push_back(std::move(w));
    }
  } else if (!inVillage && !walkers_.empty()) {
    for (auto& w : walkers_) releaseRig(std::move(w.R));
    walkers_.clear();
  }
}

void Npcs::update(double dt, const dvec3& playerPos, const dvec3& camPos, double dayFactor) {
  dayFactor_ = dayFactor;
  cam_ = camPos;
  if (off) {
    for (auto& s : skiers_) { if (drags && s.drag >= 0 && s.plate >= 0) drags->release(size_t(s.drag), s.plate); releaseRig(std::move(s.R)); }
    for (auto& w : walkers_) releaseRig(std::move(w.R));
    skiers_.clear(); walkers_.clear();
    return;
  }
  if (dt <= 0) return;
  ensureWalkers(playerPos);
  // ---- the far skiers
  for (auto& o : far_) {
    if (o.path < 0) continue;
    o.u += (o.v * dt) / 2;
    if (o.u >= std::min(o.to, double(farPaths_[size_t(o.path)].size())) - 3) spawnFar(o, false);
  }
  clock_ += dt;
  double at = 0;
  const int mine = runAt(playerPos, at);
  const int want = crowd(mine);
  logT_ += dt;
  if (logT_ > 10) {
    logT_ = 0;
    double nearest = 1e9;
    for (auto& s : skiers_) nearest = std::min(nearest, glm::length(s.pos - playerPos));
    SL_INFO("npcs: %zu skiers on the pistes (want %d, nearest %.0f m), %zu walkers, %zu drawn; hardest turn %.1f m/s2, %d fell, %d ran into you", skiers_.size(), want, skiers_.empty() ? 0.0 : nearest,
            walkers_.size(), drawn_, worstLat, fallen, bumps);
  }
  spawnTimer_ -= dt;
  if (glm::length(playerPos - fillAt_) > 400 || (skiers_.empty() && spawnTimer_ <= 0)) {
    // (come from somewhere else in one go: everybody is on the runs already)
    for (int k = 0; k < 24 && int(skiers_.size()) < want; k++) spawnSkier(playerPos, true, {want - int(skiers_.size())});
    alone_ = 0;
  }
  const dvec3 vel = glm::length(playerPos - fillAt_) < 20 ? (playerPos - fillAt_) / dt : dvec3(0);
  fillAt_ = playerPos;
  if (int(skiers_.size()) < want && spawnTimer_ <= 0) { spawnTimer_ = want > 9 ? 0.6 : 2.0; spawnSkier(playerPos, false, {want - int(skiers_.size())}); }
  // nobody within sight for a while: somebody comes down the run behind you, quick enough to go past - or, when you are
  // the quick one, is on their way down it further on
  {
    double nearest = 1e9;
    for (const Skier& s : skiers_) nearest = std::min(nearest, glm::length(s.pos - playerPos));
    alone_ = mine < 0 || nearest < 110 ? 0 : alone_ + dt;
    if (alone_ > 7) {
      const double v = std::hypot(vel.x, vel.z);
      if (v > 12) spawnSkier(playerPos, false, {1 + int(rnd() * 1.6), mine, at + 130, at + 240, 0});
      else spawnSkier(playerPos, false, {1 + int(rnd() * 1.6), mine, at - 120, at - 60, std::max(8.0, v + 4)});
      alone_ = 0;
    }
  }
  for (int i = int(skiers_.size()) - 1; i >= 0; i--) {
    Skier& s = skiers_[size_t(i)];
    const auto& P = paths_[size_t(s.path)];
    size_t iu = size_t(std::floor(s.u));
    double dP = glm::length(s.pos - playerPos);
    if (s.drag < 0 && !s.rest && !s.hurt && iu + 3 >= P.size() && dP <= 520) if (const int dl = dragOf(s.path); dl >= 0) {   // (down: round to the lift again)
      int q = 0;
      for (const Skier& o : skiers_) q += o.drag == dl && o.plate < 0;
      if (q < 6) { s.drag = dl; s.plate = -1; s.fall = 0; }
    }
    // (whoever has come down to the lift stands there a while, and is gone when you look away: never before your eyes)
    const bool unseen = dP > 60 || (glm::length(playerPos - cam_) > 1.5 && glm::dot(s.pos - cam_, playerPos - cam_) < 0);
    if ((!s.hurt && ((s.drag < 0 && iu + 3 >= P.size()) || (s.stay > 5 && unseen) || s.stay > 120 || (int(skiers_.size()) > want + 4 && dP > 200))) || dP > 520) {
      if (s.drag >= 0 && s.plate >= 0) drags->release(size_t(s.drag), s.plate);
      releaseRig(std::move(s.R));
      skiers_.erase(skiers_.begin() + i);
      continue;
    }
    if (s.rest && s.cool <= 0) hitByYou(s, playerPos);   // (you went right through whoever stood there)
    if (s.rest) {   // (standing at the edge of the run, turned to the others, looking down it now and then)
      const dvec2 c0 = P[iu], c1 = P[iu + 1];
      double tx = c1.x - c0.x, tz = c1.y - c0.y, tl = std::hypot(tx, tz);
      if (tl == 0) tl = 1;
      const double x = c0.x - tz / tl * s.side, z = c0.y + tx / tl * s.side;
      const double down = std::atan2(tx, tz), across = std::atan2(tz / tl * s.side, -tx / tl * s.side);   // (skis across the slope, the body to the run)
      s.heading = s.face < 0.5 ? across + (s.face - 0.25) * 0.9 : down + (s.side > 0 ? 1 : -1) * (1.2 + s.face * 0.3);
      s.pos = dvec3(x, world_->pisteHeight(x, z), z);
      s.R->rig.rootPos = V3(s.pos);
      s.R->animAcc += dt;
      const double d = glm::length(s.pos - playerPos);
      if (d < animNear_ || s.R->animAcc > (d < animNear_ * 2.5 ? 0.06 : 0.12)) {
        RigState st;
        st.mode = RigMode::Ski; st.heading = s.heading; st.crouch = 0.1; st.speed = 0;
        st.hasNormal = true; st.normal = three::normalize(V3(world_->groundNormal(x, z, s.pos.y + 0.5)));
        s.R->rig.update(s.R->animAcc, st);
        s.R->pose_();
        s.R->animAcc = 0;
      }
      continue;
    }
    if (dt > 0) { if (s.drag >= 0) moveDrag(size_t(i), dt, playerPos); else moveSkier(s, dt, playerPos); }
    static const bool uphill = std::getenv("SKI_LEGACY_UPHILL") != nullptr;
    if (uphill) {   // (debug: whoever gets up the mountain without a lift)
      static double most = 0, seen = 0, toldAt = 0;
      if (s.drag >= 0 || s.hurt || s.doll) s.low = s.pos.y;
      s.low = std::min(s.low, s.pos.y);
      seen += dt;
      if (s.pos.y - s.low > most) { most = s.pos.y - s.low; if (most > 1) SL_INFO("[uphill] on run %d at (%.0f, %.0f) %.1f m above the lowest it has been", s.path, s.pos.x, s.pos.z, most); }
      if (seen > toldAt + 600) { toldAt = seen; SL_INFO("[uphill] %.0f skier-minutes: the highest climb %.2f m", seen / 60, most); }
    }
    const dvec3 np = s.pos;
    const double x = np.x, z = np.z;
    double turn = sign(std::round(s.lean * 2));
    if (!s.fall && turn != 0 && turn != s.lastTurn) {
      V3 fw(std::sin(s.heading), 0, std::cos(s.heading));
      s.R->rig.startPolePlant(turn < 0 ? 0 : 1, fw, glm::cross(fw, three::UP));
    }
    s.lastTurn = turn;
    double d = glm::length(s.pos - playerPos);
    s.R->animAcc += dt;
    s.R->rig.rootPos = V3(np);
    if (d < animNear_ || s.R->animAcc > (d < animNear_ * 2.5 ? 0.06 : 0.12)) {
      RigState st;
      s.R->rig.coat.skier(float(s.face), s.fall ? 1 : 0, s.fside > 0 ? 1.f : -1.f);   // (the snow on their clothes too)
      st.mode = RigMode::Ski; st.heading = s.heading; st.crouch = clampd(0.26 + std::fabs(s.lean) * 0.25 + s.v * 0.008 + s.brake * 0.12, 0, 0.8); st.lean = s.lean; st.speed = s.v;
      st.hasEdge = true; st.edge = clampd(s.lean * 0.8, -1, 1);
      // (the hand goes to the lift's stick and lets go of it again in half a second, as the player's does: it was there from one frame to the next)
      s.towK += clampd((s.drag >= 0 && s.plate >= 0 ? 1 : 0) - s.towK, -s.R->animAcc / 0.5, s.R->animAcc / 0.5);
      if (s.drag >= 0) st.crouch = 0.12;
      if (!s.fall) st.tow = s.towK * s.towK * (3 - 2 * s.towK);
      st.skid = s.skid; if (s.v < 4.5) st.plow = s.brake * clampd((4.5 - s.v) / 1.5, 0, 1);
      if (s.doll) {
        const DollPose dp = s.doll->d.pose(clampd(s.doll->acc * 120, 0, 1));
        s.R->rig.setCarry(s.fall == 4);
        if (s.fall == 5) { st = RigState{}; st.mode = s.hung ? RigMode::Sit : RigMode::Idle; st.heading = s.heading; }
        else if (s.fall == 4) { st = RigState{}; st.mode = s.v > 0.1 ? RigMode::Walk : RigMode::Idle; st.heading = s.heading; st.speed = s.v; st.carry = true; }
        else {
          st.mode = RigMode::Fall; st.hasFall = true; st.fallSide = s.fside > 0 ? 1 : -1; st.fallT = 3;
          st.fall.getUp = s.fall == 3 ? clampd(s.ft / 1.5, 0, 1) : 0;
          st.fall.roll = s.fside * PI / 2 * (1 - three::smoothT(st.fall.getUp, 0, 0.62));   // (up off the side as he rises, as the player does: they rose lying down and flipped upright in one frame)
          st.hasFallHeading = true; st.fallHeading = s.heading;
          if (s.doll->d.body()) { st.doll = true; st.dollPose = dp; }
        }
        for (int i = 0; i < 2; i++) if (s.doll->d.lost[i]) {
          st.skiLies[i] = true; st.skiLiesP[i] = (dp.tip[i] + dp.tail[i]) * 0.5; st.skiLiesF[i] = dp.tip[i] - dp.tail[i]; st.skiLiesU[i] = dp.skiUp[i];
        }
      } else if (s.fall == 5) {
        s.R->rig.setSkisVisible(false);
        st = RigState{}; st.mode = s.hung ? RigMode::Sit : RigMode::Idle; st.heading = s.heading;
      } else if (s.fall) {
        const double u = s.fall == 3 ? clampd(s.ft / 1.6, 0, 1) : 0;
        st.mode = RigMode::Fall; st.hasFall = true; st.fallSide = s.fside > 0 ? 1 : -1; st.fallT = s.fall == 1 ? s.ft : 3;
        st.flail = s.fall == 1 ? clampd(s.v / 9, 0, 1) : 0;
        st.fall.roll = s.fside * PI / 2 * clampd(s.fall == 1 ? s.ft / 0.35 : 1, 0, 1) * (1 - three::smoothT(u, 0, 0.62)); st.fall.getUp = u;
      }
      st.hasNormal = true; st.normal = three::normalize(V3(world_->groundNormal(x, z, np.y + 0.5)));
      s.R->rig.update(s.R->animAcc, st);
      if (s.drag >= 0 && s.plate >= 0) drags->seat(size_t(s.drag), s.plate, dvec3(s.R->rig.plateSpot(V3(std::sin(s.heading), 0, std::cos(s.heading))) - V3(np)));
      s.R->pose_();
      s.R->animAcc = 0;
    }
  }
  for (auto& w : walkers_) {
    if (!w.hasTarget) {
      w.wait -= dt;
      w.speed = lerpd(w.speed, 0, std::min(1.0, dt * 6));
      // (the last half step carries the body on: the legs still walk while the speed runs out)
      if (w.speed > 0.02) { w.pos.x += std::sin(w.heading) * w.speed * dt; w.pos.z += std::cos(w.heading) * w.speed * dt; }
      if (w.wait <= 0) {
        std::vector<dvec2> opts;
        if (w.carry) opts = {GONDOLA_OUT, SHOP_OUT, MAP_AT};
        else opts = {SHOP_OUT, dvec2(26.5, 6 + rnd() * 10), MAP_AT, GONDOLA_OUT};
        // (the hotels' doors: the native village's own, world/village.h; else village.js's eight)
        if (world_->village().loaded()) for (const VillageDoor& d : world_->village().hotels()) opts.push_back(d.out);
        else for (int h = 0; h < 8; h++) opts.push_back(hotelOut(h));
        dvec2 to = opts[size_t(rnd() * double(opts.size())) % opts.size()];
        w.route = route(dvec2(w.pos.x, w.pos.z), to);
        w.target = w.route.front();
        w.route.erase(w.route.begin());
        w.hasTarget = true;
      }
    } else {
      double dx = w.target.x - w.pos.x, dz = w.target.y - w.pos.z, dd = std::hypot(dx, dz);
      if (dd < (!w.route.empty() ? 1.6 : 1)) {
        if (!w.route.empty()) { w.target = w.route.front(); w.route.erase(w.route.begin()); }
        else { w.hasTarget = false; w.wait = 2 + rnd() * 6; }
      } else {
        double want2 = std::atan2(dx, dz);
        double dh = want2 - w.heading;
        dh = std::atan2(std::sin(dh), std::cos(dh));
        // (turning at no more than a walker can: 2.6 rad/s; and slower on foot the sharper the turn, so that nobody
        // strides off sideways in an arc and comes round)
        w.heading += std::max(-dt * 2.6, std::min(dt * 2.6, dh * std::min(1.0, dt * 4)));
        w.speed = lerpd(w.speed, w.pace * std::max(0.3, std::cos(dh)), std::min(1.0, dt * 3));
        w.pos.x += std::sin(w.heading) * w.speed * dt;
        w.pos.z += std::cos(w.heading) * w.speed * dt;
      }
    }
    w.pos.y = world_->pisteHeight(w.pos.x, w.pos.z);
    double wd = glm::length(w.pos - playerPos);
    w.R->animAcc += dt;
    w.R->rig.rootPos = V3(w.pos);
    if (wd < animNear_ || w.R->animAcc > (wd < animNear_ * 2.5 ? 0.06 : 0.12)) {
      RigState st;
      st.mode = w.speed > 0.1 ? RigMode::Walk : RigMode::Idle; st.heading = w.heading; st.speed = w.speed;
      st.hasNormal = true;
      w.R->rig.update(w.R->animAcc, st);
      w.R->pose_();
      w.R->animAcc = 0;
    }
  }
}

void Npcs::near(const dvec3& p, double r, std::vector<dvec3>& out) const {
  for (auto& s : skiers_) if (std::fabs(s.pos.x - p.x) < r && std::fabs(s.pos.z - p.z) < r) out.push_back(s.pos);
  for (auto& w : walkers_) if (std::fabs(w.pos.x - p.x) < r && std::fabs(w.pos.z - p.z) < r) out.push_back(w.pos);
}

void Npcs::submit(Renderer& r, const dvec3& cam) {
  drawn_ = 0;
  if (off) return;
  auto drawOne = [&](const RigInst& R, int gear) {
    const dvec3 p(R.rig.rootPos);
    double d = glm::length(p - cam);
    if (d > 400 || !R.posed) return;
    if (!r.visible(p - dvec3(1.5, 0.5, 1.5), p + dvec3(1.5, 2.4, 1.5))) return;
    drawRig(r, R, people_->kindOf(R.kind), people_->gear(gear).get(), 1, d < 40, d);
    drawn_++;
  };
  for (auto& s : skiers_) if (s.R) drawOne(*s.R, s.R->gear);
  for (auto& w : walkers_) if (w.R) drawOne(*w.R, w.R->gear);
  // the far skiers (hidden near the camera, where the rigs are; fewer out at night)
  int active = int(std::round(double(far_.size()) * (0.2 + 0.8 * dayFactor_)));
  for (auto& L : farInst_) L.clear();
  dvec3 mn(1e30), mx(-1e30);
  for (size_t i = 0; i < far_.size(); i++) {
    Far& o = far_[i];
    if (o.path < 0) continue;
    const auto& P = farPaths_[size_t(o.path)];
    size_t i0 = size_t(std::min(std::max(0.0, std::floor(o.u)), double(P.size() - 2)));
    double f = clampd(o.u - double(i0), 0, 1);
    dvec2 c0 = P[i0], c1 = P[i0 + 1];
    double tx = c1.x - c0.x, tz = c1.y - c0.y, tl = std::hypot(tx, tz);
    if (tl == 0) tl = 1;
    double nx = -tz / tl, nz = tx / tl;
    double ph = (o.u * 2) / o.wave * 6.283 + o.phase, lat = std::sin(ph) * o.amp, dl = std::cos(ph) * o.amp * 6.283 / o.wave;
    double x = c0.x + tx * f + nx * lat, z = c0.y + tz * f + nz * lat;
    // (the ground worked out anew for all of them every frame was a tenth of the time skiing took)
    constexpr double SIDE = 10;
    auto ground = [&](size_t i, double nx, double nz) {
      vec3& q = farY_[size_t(o.path)][i];
      if (q.x < -1e8f) for (int k = 0; k < 3; k++) q[k] = float(world_->pisteHeight(P[i].x + nx * SIDE * (k - 1), P[i].y + nz * SIDE * (k - 1)));
      const double s = clampd(lat / SIDE, -1, 1);
      return s < 0 ? double(q.y) + (q.y - q.x) * s : double(q.y) + (q.z - q.y) * s;
    };
    const double far2 = (x - cam.x) * (x - cam.x) + (z - cam.z) * (z - cam.z);
    o.heading = std::atan2(tx / tl + nx * dl * 0.5, tz / tl + nz * dl * 0.5);
    if (int(i) >= active || far2 > 4500.0 * 4500.0) continue;
    const double y = ground(i0, nx, nz) * (1 - f) + ground(i0 + 1, nx, nz) * f;
    double d = glm::length(dvec3(x, y, z) - cam);
    double k = clampd((d - FAR_NEAR) / FAR_FADE, 0, 1);
    if (k <= 0 || !r.visible(dvec3(x - 1.2, y - 0.5, z - 1.2), dvec3(x + 1.2, y + 2.4, z + 1.2))) continue;
    V3 fw(std::sin(o.heading), 0, std::cos(o.heading));
    three::Q q = three::mul(three::axisAngle(fw, -std::cos(ph) * 0.35), three::axisAngle(three::UP, o.heading));
    glm::dmat4 M = three::compose(V3(x, y, z), q, V3(k * 1.05));
    farInst_[size_t(o.colour)].push_back(MatrixInstanceBatch::pack(M, cam));
    mn = glm::min(mn, dvec3(x, y, z)); mx = glm::max(mx, dvec3(x, y, z));
  }
  for (size_t c = 0; c < farInst_.size(); c++) {
    auto& L = farInst_[c];
    if (L.empty() || !farModels_[c]) continue;
    if (L.size() > farCap_[c]) {
      farCap_[c] = uint32_t(std::max<size_t>(32, L.size() * 2));
      farBatches_[c].release(*dev_);
      farBatches_[c].init(*dev_, *farModels_[c], farCap_[c]);
    }
    farBatches_[c].upload(*dev_, L);
    r.submitInstances(farBatches_[c], cam, 0, false);
  }
}

// (the townsfolk, PeopleSim: game/townsfolk.cpp)

} // namespace sl
