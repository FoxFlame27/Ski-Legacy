#include "game/hospital_ward.h"
#include "engine/mesh_kit.h"
#include "game/ui_widgets.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "engine/ui.h"
#include "game/economy.h"
#include "game/people.h"
#include "game/play_data.h"
#include "game/shapes.h"
#include "player/player.h"
#include "world/world.h"

namespace sl {

namespace {
constexpr double BED_LOOK = -0.12, BED_LOW = -0.20, BED_YAW = 1.15;   // (in bed: the look at first, the lowest, to the sides)
// hospitalroom.js: the inside of the walls (the house is 15 x 12 m outside, its walls 0.2 m thick), the ceiling; the
// way out; the beds (their heads to the back wall), the cabinet / chair side of each; a patient's hips
constexpr struct { double x0 = -7.3, x1 = 7.3, z0 = -5.8, z1 = 5.8, H = 3.1; } IN;
constexpr double EXIT_X = 0, EXIT_Z = IN.z1 - 0.15;
constexpr int CAB_SIDE[4] = {1, -1, 1, -1};
constexpr double HIPS_Z = IN.z0 + 1.0, BED_TOP = 0.61;
constexpr double STAFF[2][4] = {{-0.10, IN.z0 + 3.30, -1.60, IN.z0 + 0.6}, {3.45, IN.z0 + 2.6, 2.0, IN.z0 + 0.8}};   // (where, looking at: x, z)
constexpr double WAKE_S = 5.6;   // the eyes opening (hospitalroom.js wake: the lids 3.6 s, the haze 5.2 s)

std::string fmtClock(double s) {
  int v = int(std::max(0.0, std::ceil(s)));
  char b[16];
  std::snprintf(b, sizeof b, "%d:%02d", v / 60, v % 60);
  return b;
}
// CSS ease-in-out (cubic-bezier(0.42, 0, 0.58, 1)) and ease-out (0, 0, 0.58, 1): y at x
double bezier(double x, double x1, double y1, double x2, double y2) {
  double lo = 0, hi = 1, t = x;
  for (int i = 0; i < 24; i++) {
    t = (lo + hi) / 2;
    double bx = 3 * (1 - t) * (1 - t) * t * x1 + 3 * (1 - t) * t * t * x2 + t * t * t;
    if (bx < x) lo = t; else hi = t;
  }
  return 3 * (1 - t) * (1 - t) * t * y1 + 3 * (1 - t) * t * t * y2 + t * t * t;
}
// @keyframes hw-top (translateY in lid heights, the bottom lid mirrored): each stretch eased in and out
double lidShift(double t) {
  static const double K[6][2] = {{0, 0}, {0.16, 0.30}, {0.24, 0.02}, {0.44, 0.62}, {0.52, 0.14}, {1, 1.12}};
  double x = clamp(t / 3.6, 0.0, 1.0);
  for (int i = 0; i < 5; i++) if (x <= K[i + 1][0]) {
    double u = (x - K[i][0]) / (K[i + 1][0] - K[i][0]);
    return K[i][1] + (K[i + 1][1] - K[i][1]) * bezier(u, 0.42, 0, 0.58, 1);
  }
  return 1.12;
}
// The blanket over somebody lying in the bed (its middle at x = 0, the mattress at y = 0, z from the back wall): the
// chest, the hips, the two legs and the feet standing up under it, soft folds between them, its sides hanging over the
// mattress; the sheet turned back over its top edge.
std::shared_ptr<Model> buildBlanket(gfx::Device& dev) {
  auto bump = [](double x, double c, double w) { const double t = (x - c) / w; return std::exp(-t * t); };
  // z measured from the hips toward the feet
  auto body = [&](double x, double z) {
    const double chest = 0.285 * std::pow(std::max(0.0, 1 - std::pow(std::fabs(x) / 0.30, 2.6)), 0.6) * (1 - smoothstep(-0.05, 0.42, z));
    const double hips = 0.225 * std::pow(std::max(0.0, 1 - std::pow(std::fabs(x) / 0.27, 2.4)), 0.6) * bump(z, 0.0, 0.42);
    const double k = smoothstep(0.02, 0.35, z) * (1 - smoothstep(0.86, 1.02, z)), w = 0.115 - 0.02 * z;
    const double legs = (0.185 - 0.05 * z) * std::max(bump(x, 0.115, w), bump(x, -0.115, w)) * k;
    // (the cloth lies in one soft hump over both feet, only a little lower between them)
    const double both = std::pow(std::max(0.0, 1 - std::pow(std::fabs(x) / 0.29, 4)), 0.7);
    const double feet = 0.232 * both * (0.84 + 0.16 * std::max(bump(x, 0.12, 0.09), bump(x, -0.12, 0.09))) * bump(z, 0.88, 0.15);
    return std::max(std::max(chest, hips), std::max(legs, feet));
  };
  const double W = 0.46, Z0 = -0.44, Z1 = 1.16, DROP = 0.20;
  auto surf = [&](double u, double v, double lift) {   // u -1..1 across, v 0..1 from the chest to the feet
    const double z = Z0 + (Z1 - Z0) * v, a = u * (W + DROP), over = std::max(0.0, std::fabs(a) - W), s = a < 0 ? -1 : 1;
    // (the cloth bridges the hollows: the mean of the body around each point, never below the body itself)
    double x = s * std::min(std::fabs(a), W), h = 0, n = 0;
    for (int i = -3; i <= 3; i++) for (int j = -3; j <= 3; j++) { const double w = 1.0 / (1 + i * i + j * j); h += w * body(x + i * 0.035, z + j * 0.035); n += w; }
    h = std::max(body(x, z) + 0.012, h / n + 0.02);
    const double edge = smoothstep(0.30, W, std::fabs(x));
    h += (0.006 * std::sin(z * 23 + x * 9) + 0.005 * std::sin(x * 31 - z * 7 + 1.3) + 0.004 * std::sin(z * 41 + x * 17)) * (1 - 0.6 * edge);
    double y = h * (1 - edge * 0.7) + 0.02, px = x;
    if (over > 0) { const double t = over / DROP; px = s * (W + 0.035 * std::sin(std::min(1.0, t * 1.6) * PI / 2) + 0.010 * std::sin(z * 19) * t); y -= over * (0.75 + 0.25 * t) + 0.006 * std::sin(z * 27 + s) * t; }
    double pz = z;
    if (v > 0.93) { const double t = (v - 0.93) / 0.07; y -= 0.16 * t * t; }   // (tucked in at the foot end)
    return vec3(float(px), float(y + lift), float(pz));
  };
  auto cloth = [&](double v0, double v1, int nx, int nv, double lift) {
    Geo g;
    for (int j = 0; j <= nv; j++) for (int i = 0; i <= nx; i++) {
      const double u = -1 + 2.0 * i / nx, v = v0 + (v1 - v0) * j / nv;
      // (the turned-back sheet: thick and round along both its edges)
      const double r = lift > 0 ? std::sin(PI * std::clamp(double(j) / nv, 0.0, 1.0)) : 1;
      g.pos.push_back(surf(u, v, lift * std::pow(std::max(0.0, r), 0.35)));
      g.uv.push_back(vec2(float(u), float(v)));
    }
    for (int j = 0; j < nv; j++) for (int i = 0; i < nx; i++) {
      const uint32_t a = uint32_t(j * (nx + 1) + i), b = a + 1, c = a + uint32_t(nx + 1), e = c + 1;
      g.idx.insert(g.idx.end(), {a, c, b, b, c, e});
    }
    g.smoothNormals();
    return g;
  };
  auto tint = [](Geo g, const vec3& c) { g.col.assign(g.pos.size(), c); return g; };
  Material wool, linen;
  wool.roughness = 0.96f; wool.metallic = 0; wool.doubleSided = true; wool.vertexColor = linen.vertexColor = true;
  linen.roughness = 0.88f; linen.metallic = 0; linen.doubleSided = true;
  return buildModel(dev, {{tint(cloth(0, 1, 64, 90, 0), hexColor("#7f9fa8")), wool}, {tint(cloth(0, 0.135, 64, 14, 0.018), hexColor("#f1efe9")), linen}}, "hospital-blanket");
}
} // namespace

HospitalWard::HospitalWard(PlayCtx& c, Interiors& rooms, WindowView& win) : c_(c), rooms_(rooms), win_(win) {}

void HospitalWard::load(AssetManager& assets, std::shared_ptr<Model> mesh) {
  mesh_ = std::move(mesh);
  const PlayData* D = c_.data;
  if (!D || !D->ward || !mesh_) { SL_WARN("hospital ward: no data (node native/tools/export_resort.mjs)"); return; }
  const nlohmann::json& j = *D->ward;
  auto m34 = [](const nlohmann::json& a) {
    mat4 M(1);
    if (a.is_array() && a.size() == 12) for (int r = 0; r < 3; r++) for (int cc = 0; cc < 4; cc++) M[cc][r] = a[size_t(r * 4 + cc)].get<float>();
    return M;
  };
  ModelLoadOptions o;
  o.maxTextureSize = 1024;
  if (!c_.dev) for (auto& p : j["props"]) {   // (else the room is built here: decorWard)
    auto m = assets.model(p.value("model", std::string()), o);
    if (m) furn_.push_back({m, m34(p["m"])});
  }
  for (auto& p : j["panes"]) panes_.push_back({m34(p["m"]), p.value("w", 1.f), p.value("h", 1.f)});
  for (auto& q : j["obstacles"]) if (q.size() == 4) obstacles_.push_back({q[0].get<double>(), q[1].get<double>(), q[2].get<double>(), q[3].get<double>()});
  for (auto& ch : j["chairs"]) chairs_.push_back({ch.value("x", 0.0), ch.value("z", 0.0), ch.value("yaw", 0.0), ch.value("y", 0.47), ch.value("bed", 0)});
  for (auto& b : j["beds"]) beds_.push_back(b.get<double>());
  for (auto& b : j["bedTops"]) bedTops_.push_back(b.get<double>());
  if (beds_.size() != 4) beds_ = {-6.0, -2.0, 2.0, 6.0};
  bedTops_.resize(beds_.size(), BED_TOP);
  stay_ = j.value("stay", 20.0);
  blanket_ = buildBlanket(assets.device());
  if (j.contains("door")) { door_ = dvec3(j["door"].value("x", 0.0), 0, j["door"].value("z", 0.0)); doorYaw_ = j["door"].value("yaw", 0.0); hasDoor_ = true; }
  ok_ = true;
  SL_INFO("hospital ward: %zu models, %zu panes, %zu obstacles, %zu chairs, the door outside at (%.1f, %.1f)", furn_.size(), panes_.size(), obstacles_.size(), chairs_.size(), door_.x, door_.z);
}

// the Interiors' room replaced by the game's own (the exported mesh and furniture, the walker's walls and obstacles)
void HospitalWard::build() {
  rooms_.boxes.clear(); rooms_.props.clear(); blanketProp_ = -1; bedProp_.clear();
  rooms_.halfX = vec2(float(IN.x1)); rooms_.halfZ = vec2(float(IN.z1));
  rooms_.ceiling = IN.H;
  rooms_.exitLocal = dvec3(EXIT_X, 0, EXIT_Z);
  rooms_.lightTint = vec3(1.0f, 0.94f, 0.86f);
  rooms_.decor = decor_;
  if (decor_) decor_->yaw = doorYaw_;
  else rooms_.props.push_back({mesh_, mat4(1), dvec3(0), 0, false, vec2(0), false});
  for (const Furn& f : furn_) rooms_.props.push_back({f.model, f.m, dvec3(0), 0, false, vec2(0), false});
  auto solid = [&](double x0, double x1, double z0, double z1) {
    Interiors::Box b;
    b.c = vec3(float((x0 + x1) / 2), 1.0f, float((z0 + z1) / 2)); b.h = vec3(float((x1 - x0) / 2), 1.0f, float((z1 - z0) / 2));
    b.yaw = 0; b.col = vec4(0); b.solid = true; b.emissive = false;
    rooms_.boxes.push_back(b);
  };
  const double T = 0.4;
  solid(IN.x0 - T, IN.x1 + T, IN.z0 - T, IN.z0); solid(IN.x0 - T, IN.x1 + T, IN.z1, IN.z1 + T);
  solid(IN.x0 - T, IN.x0, IN.z0, IN.z1); solid(IN.x1, IN.x1 + T, IN.z0, IN.z1);
  // (the beds: 2.35 m long here, 45 cm shorter than the web game's)
  for (auto& q : obstacles_) solid(q[0], q[1], q[2], decor_ && q[2] < IN.z0 + 0.1 && q[3] > IN.z0 + 2.7 ? IN.z0 + 2.40 : q[3]);
  for (auto& p : STAFF) solid(p[0] - 0.2, p[0] + 0.2, p[1] - 0.2, p[1] + 0.2);
  rooms_.rebuild();
}

// a quilt on every bed but yours
void HospitalWard::makeBeds(int but) {
  bedProp_.assign(beds_.size(), -1); lain_.assign(beds_.size(), -10);
  if (!decor_ || !decor_->bedding) return;
  for (size_t i = 0; i < beds_.size(); i++) {
    if (int(i) == but) continue;
    bedProp_[i] = int(rooms_.props.size());
    rooms_.props.push_back({decor_->bedding, mat4(1), dvec3(0), 0, false, vec2(0), false});
  }
  coverBeds();
}

// (another player lying in one of them: the blanket over them instead of the made quilt)
void HospitalWard::coverBeds() {
  for (size_t i = 0; i < bedProp_.size(); i++) {
    if (bedProp_[i] < 0 || size_t(bedProp_[i]) >= rooms_.props.size()) continue;
    const bool lain = blanket_ && t_ - lain_[i] < 1;
    Interiors::Prop& q = rooms_.props[size_t(bedProp_[i])];
    q.model = lain ? blanket_ : decor_->bedding;
    q.fit = glm::translate(mat4(1), vec3(float(beds_[i]), float(bedTops_[i]), float(lain ? HIPS_Z : IN.z0)));
  }
}

bool HospitalWard::admit(double seconds) {
  if (!ok_ || !hasDoor_) return false;
  if (rooms_.inside()) rooms_.leave();
  // (you are at the door outside, behind the fade: into the bed at the next update)
  pending_ = Role::Patient; pendingSeconds_ = seconds;
  c_.player->skisOn = false;
  return true;
}

bool HospitalWard::visit() {
  if (!ok_ || !hasDoor_ || rooms_.inside() || pending_ != Role::None) return false;
  if (c_.fade) c_.fade();
  c_.player->setSkisOn(false);
  pending_ = Role::Visitor;
  return true;
}

// into the room: lying in your bed (admit), or in at the front doors (visit)
void HospitalWard::enterNow() {
  Role r = pending_;
  pending_ = Role::None;
  if (r == Role::None) return;
  Player& p = *c_.player;
  {
    // hospitalroom.js linkWorld: the room's frame is the house's in the medical centre outdoors (its door 2.2 m out
    // from the front on x = 0), the house itself left out of the view (HOUSE: 15 x 12 m, eaves 1.3 m)
    if (!decor_ && c_.dev) {
      WardPlan plan;
      plan.beds = beds_; plan.tops = bedTops_;
      for (const Chair& ch : chairs_) plan.chairs.push_back(dvec3(ch.x, ch.z, ch.yaw));
      decor_ = decorWard(*c_.dev, c_.fonts, plan);
    }
    std::vector<WindowView::Pane> panes;
    // (the glass stands in the openings, 14 cm behind the wall's face; the web room's was a picture on the wall)
    for (const Pane& q : panes_) panes.push_back({decor_ ? q.m * glm::translate(mat4(1), vec3(0, 0, -0.148f)) : q.m, q.w, q.h});
    const double sy = std::sin(doorYaw_), cy = std::cos(doorYaw_), back = IN.z1 + 0.2 + 2.2;
    WindowView::Place P;
    P.frame = glm::translate(glm::dmat4(1), dvec3(door_.x - sy * back, c_.world->groundHeight(door_.x, door_.z), door_.z - cy * back)) * glm::rotate(glm::dmat4(1), doorYaw_, dvec3(0, 1, 0));
    P.boxC = dvec3(0, 5.525, 0); P.boxH = vec3(float(IN.x1 + 0.2 + 1.4), 5.475f, float(IN.z1 + 0.2 + 0.3));   // (from just over the floor: the ground at the doors stays)
    win_.begin(std::move(panes), [P](const dvec3&) { return P; }, vec3(0.922f, 0.896f, 0.855f));   // (tint 0xf6f3ee)
  }
  rooms_.enter(Interiors::Room::Hospital, [this]() { outside(); });
  build();
  seat_ = -1; discharged_ = false;
  if (r == Role::Patient) {
    // (hospitalroom.js bedIndex: multiplayer: bed pid % 4, so two patients never share one; alone: bed 2)
    role_ = Role::Patient; bed_ = c_.online && !beds_.empty() ? int(unsigned(c_.mpPid) % unsigned(beds_.size())) : 1;
    left_ = std::max(5.0, pendingSeconds_ < 0 ? stay_ : pendingSeconds_);
    makeBeds(bed_);
    stayFull_ = left_;
    notified_ = false; third_ = false;
    if (blanket_) {
      blanketProp_ = int(rooms_.props.size());
      rooms_.props.push_back({blanket_, glm::translate(mat4(1), vec3(float(beds_[size_t(bed_)]), float(bedTops_[size_t(bed_)]), float(HIPS_Z))), dvec3(0), 0, false, vec2(0), false});
    }
    yaw_ = 0; pitch_ = BED_LOOK; tpYaw_ = PI; tpPitch_ = -0.45;   // (looking down along yourself to your feet)
    wakeT_ = 0; flashT_ = 1.6; hasEye_ = false;
    update(0, false);
    SL_INFO("hospital ward: admitted to bed %d for %.0f s", bed_ + 1, left_);
  } else {
    role_ = Role::Visitor; wakeT_ = -1;
    makeBeds(-1);
    // in at the front doors, facing the room
    dvec3 w = rooms_.toWorld(EXIT_X, 0, EXIT_Z - 0.9);
    p.teleport(w.x, w.z, PI);
    p.pos.y = w.y; p.prevPos = p.renderPos = p.pos;
  }
}

// the staff: the nurse at the foot of the bed next to yours, turned to you, the doctor by the third bed
void HospitalWard::addPeople(People& people) const {
  if (role_ == Role::None) return;
  for (int i = 0; i < 2; i++) {
    const int k = people.kind(i == 0 ? "nurse" : "doctor");
    if (k < 0) continue;
    Person q;
    q.kind = k; q.pos = rooms_.toWorld(STAFF[i][0], 0, STAFF[i][1]);
    q.yaw = std::atan2(STAFF[i][2] - STAFF[i][0], STAFF[i][3] - STAFF[i][1]);
    q.anim = PAnim::Idle; q.speed = 0;
    people.add(q);
  }
}

// out of the door: the forecourt, 2 m out from the glass doors, facing away from them
void HospitalWard::outside() {
  bool wasPatient = discharged_;
  role_ = Role::None; seat_ = -1; left_ = 0; wakeT_ = -1; flashT_ = -1; discharged_ = false;
  win_.clear();
  if (hasDoor_) c_.teleport(door_.x, door_.z, doorYaw_, false);
  if (wasPatient) c_.flash("Get well soon \xC2\xB7 ARZT \xC2\xB7 MEDICAL CENTRE", 0);
}

// out of bed: standing beside it on the chair's side, looking along the ward
void HospitalWard::getUp() {
  if (role_ != Role::Patient || left_ > 0) return;
  Player& p = *c_.player;
  int cs = CAB_SIDE[bed_ & 3];
  role_ = Role::Visitor; discharged_ = true; seat_ = -1;
  if (blanketProp_ >= 0 && size_t(blanketProp_) < rooms_.props.size()) { rooms_.props.erase(rooms_.props.begin() + blanketProp_); blanketProp_ = -1; }   // (thrown off)
  dvec3 w = rooms_.toWorld(beds_[size_t(bed_)] + cs * 0.95, 0, IN.z0 + 2.35);
  p.mode = PlayerMode::Walk;
  p.fall = FallState{};
  p.teleport(w.x, w.z, cs > 0 ? 0.6 : -0.6);
  p.pos.y = w.y; p.prevPos = p.renderPos = p.pos;
  p.view = Player::View::First;
  c_.flash("Discharged \xC2\xB7 the way out: the glass doors past reception", 0);
}

double HospitalWard::deck(double x, double z) const {
  if (role_ != Role::Patient) return std::nan("");
  dvec3 l = rooms_.toLocal(dvec3(x, 0, z));
  if (std::fabs(l.x - beds_[size_t(bed_)]) > 0.6 || l.z < IN.z0 - 0.2 || l.z > IN.z0 + 3.0) return std::nan("");
  return rooms_.toWorld(0, bedTops_[size_t(bed_)] + 0.04, 0).y;
}

void HospitalWard::update(double dt, bool input) {
  if (pending_ != Role::None) {
    enterNow();
    return;
  }
  if (role_ == Role::None) return;
  // (thrown out of the room from elsewhere: back to the menu, a teleport)
  if (rooms_.room() != Interiors::Room::Hospital) { role_ = Role::None; seat_ = -1; wakeT_ = -1; return; }
  Player& p = *c_.player;
  t_ += dt;
  coverBeds();
  if (wakeT_ >= 0) wakeT_ += dt;
  if (flashT_ >= 0 && (flashT_ -= dt) < 0) c_.flash("You wake up in the medical centre \xC2\xB7 rest a moment", 0);
  const double sens = 0.0022 * std::max(0.2, c_.save ? c_.save->setting("sensitivity", 1) : 1.0);
  if (role_ == Role::Patient) {
    if (left_ > 0) {
      left_ -= dt;
      if (left_ <= 0) { left_ = 0; c_.flash("You feel fit again \xC2\xB7 press " + c_.K(Action::Interact) + " to get up", 0); }
    }
    if (input && c_.input) {
      Input& in = *c_.input;
      third_ = p.view == Player::View::Third;   // (the game's view toggle: from beside the bed)
      if (third_) {
        tpYaw_ = clamp(tpYaw_ - in.lookX() * sens, PI - 1.5, PI + 1.5);
        tpPitch_ = clamp(tpPitch_ - in.lookY() * sens, -1.2, -0.08);
      } else {
        // lying back on the pillow: the head turns, the body stays (Jan 1 2027, the user: "when you look down you see your
        // cushion when you're lying in the hospital bed, you shouldn't be able to look down")
        yaw_ = clamp(yaw_ - in.lookX() * sens, -BED_YAW, BED_YAW);
        pitch_ = clamp(pitch_ - in.lookY() * sens, BED_LOW, 0.95);
      }
    }
    // your own body lying in your bed: flat on the back, the head on the pillow toward the wall (poseBody)
    dvec3 w = rooms_.toWorld(beds_[size_t(bed_)], bedTops_[size_t(bed_)] + 0.04, HIPS_Z);
    p.mode = PlayerMode::Fall;
    p.pos = p.prevPos = p.renderPos = w;
    p.vel = dvec3(0); p.heading = 0; p.normal = dvec3(0, 1, 0);
    p.air = p.ballistic = false;
    FallState& F = p.fall;
    F.state = FallState::State::Lie; F.kind = FallState::Kind::Slam; F.t = 1; F.lieT = 0; F.getUp = 0; F.ball = 0;
    F.axisHeading = 0; F.pitch = -PI / 2; F.pitchVel = 0; F.hasPitchTarget = false; F.roll = F.rollRest = 0; F.rollVel = 0; F.rollTarget = 0; F.hasRollTarget = true;
    p.fallSide = 1;
  } else if (seat_ >= 0 && input && c_.input) {
    yaw_ -= c_.input->lookX() * sens;
    pitch_ = clamp(pitch_ - c_.input->lookY() * sens, -1.3, 1.2);
  }
}

bool HospitalWard::mpPose(dvec3& pos, double& yaw, bool& patient) const {
  if (role_ == Role::Patient && size_t(bed_) < beds_.size()) { pos = rooms_.toWorld(beds_[size_t(bed_)], bedTops_[size_t(bed_)], HIPS_Z); yaw = 0; patient = true; return true; }
  if (role_ != Role::None && seat_ >= 0) { const Chair& ch = chairs_[size_t(seat_)]; pos = rooms_.toWorld(ch.x, ch.y, ch.z); yaw = ch.yaw; patient = false; return true; }
  return false;
}

dvec3 HospitalWard::patientSpot(double worldX) const {
  const double lx = rooms_.toLocal(dvec3(worldX, 0, 0)).x;
  size_t bed = 0;
  double bd = 1e300;
  for (size_t i = 0; i < beds_.size(); i++) if (std::fabs(lx - beds_[i]) < bd) { bd = std::fabs(lx - beds_[i]); bed = i; }
  if (beds_.empty()) return rooms_.toWorld(lx, BED_TOP + 0.04, HIPS_Z);
  if (bed < lain_.size()) lain_[bed] = t_;
  return rooms_.toWorld(beds_[bed], bedTops_[bed] + 0.04, HIPS_Z);
}

bool HospitalWard::seat(dvec3& pos, dvec3& fwd) const {
  if (role_ == Role::None || seat_ < 0) return false;
  const Chair& ch = chairs_[size_t(seat_)];
  pos = rooms_.toWorld(ch.x, ch.y, ch.z);
  fwd = dvec3(std::sin(ch.yaw), 0, std::cos(ch.yaw));
  return true;
}

bool HospitalWard::camera(Camera& cam) const {
  if (role_ == Role::None) return false;
  if (role_ == Role::Patient) {
    double bx = beds_[size_t(bed_)], top = bedTops_[size_t(bed_)];
    if (third_) {   // beside the bed, looking at you lying in it
      dvec3 c = hasEye_ ? rooms_.toLocal(body_) : dvec3(bx, top + 0.3, HIPS_Z - 0.2);
      double cp = tpPitch_;
      dvec3 e(c.x - std::sin(tpYaw_) * std::cos(cp) * 2.3, c.y - std::sin(cp) * 2.3, c.z - std::cos(tpYaw_) * std::cos(cp) * 2.3);
      e.x = clamp(e.x, IN.x0 + 0.2, IN.x1 - 0.2); e.y = clamp(e.y, 0.4, IN.H - 0.15); e.z = clamp(e.z, IN.z0 + 0.2, 1.8 - 0.2);
      cam.lookAt(rooms_.toWorld(e.x, e.y, e.z), rooms_.toWorld(c.x, c.y, c.z));
    } else {
      // the eyes: over the head on the pillow, lifted clear of the chest, looking down the body to the feet; a slow breath
      dvec3 e = hasEye_ ? rooms_.toLocal(eye_) : dvec3(bx, top + 0.724, IN.z0 + 0.487);
      e.y += std::sin(t_ * 1.3) * 0.006;
      dvec3 dir(std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_));
      dvec3 we = rooms_.toWorld(e.x, e.y, e.z);
      cam.lookAt(we, we + dir);
    }
    cam.fovY = 70; cam.nearZ = 0.05f;
    return true;
  }
  if (seat_ >= 0) {
    const Chair& ch = chairs_[size_t(seat_)];
    dvec3 we = rooms_.toWorld(ch.x - std::sin(ch.yaw) * 0.08, ch.y + 0.72, ch.z - std::cos(ch.yaw) * 0.08);
    dvec3 dir(std::sin(yaw_) * std::cos(pitch_), std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_));
    cam.lookAt(we, we + dir);
    cam.fovY = 70; cam.nearZ = 0.05f;
    return true;
  }
  return false;
}

bool HospitalWard::interact(std::string& prompt, bool pressed) {
  if (!ok_) return false;
  Player& p = *c_.player;
  if (pending_ != Role::None) return true;
  if (role_ == Role::None) {
    // E at the front door outside: visit
    if (!hasDoor_ || rooms_.inside() || p.mode == PlayerMode::Sit || p.mode == PlayerMode::Fall) return false;
    if (std::hypot(p.pos.x - door_.x, p.pos.z - door_.z) < 2.6) {
      prompt = "Visit the medical centre";
      if (pressed) visit();
      return true;
    }
    return false;
  }
  if (role_ == Role::Patient) {
    if (left_ > 0) { prompt = "Resting \xC2\xB7 " + fmtClock(left_); if (pressed) c_.flash("Stay in bed a little longer \xC2\xB7 " + fmtClock(left_), 1); }
    else { prompt = "Get up"; if (pressed) getUp(); }
    return true;
  }
  if (seat_ >= 0) {
    prompt = "Stand up";
    if (pressed) {
      const Chair ch = chairs_[size_t(seat_)];
      seat_ = -1;
      dvec3 w = rooms_.toWorld(ch.x + std::sin(ch.yaw) * -0.55, 0, ch.z + std::cos(ch.yaw) * -0.55 + 0.25);
      p.standUp(w.x, w.z, ch.yaw);
      p.pos.y = w.y; p.prevPos = p.renderPos = p.pos;
      p.view = Player::View::First;
    }
    return true;
  }
  dvec3 l = rooms_.toLocal(p.pos);
  double look = p.heading + p.lookYaw();
  dvec3 dir(std::sin(look), 0, std::cos(look));
  // the way out
  double dx = EXIT_X - l.x, dz = EXIT_Z - l.z, d = std::hypot(dx, dz);
  if (d < 2.0 && (dx * dir.x + dz * dir.z) / std::max(d, 1e-3) > 0.3) {
    prompt = "Leave the medical centre";
    if (pressed) { if (c_.fade) c_.fade(); rooms_.leave(); }
    return true;
  }
  // a visitor's chair
  int best = -1;
  double bd = 1.25;
  for (size_t i = 0; i < chairs_.size(); i++) {
    double cx = chairs_[i].x - l.x, cz = chairs_[i].z - l.z, cd = std::hypot(cx, cz);
    if (cd < bd && (cx * dir.x + cz * dir.z) / std::max(cd, 1e-3) > 0.2) { bd = cd; best = int(i); }
  }
  if (best >= 0) {
    prompt = "Sit down";
    if (pressed) {
      seat_ = best;
      const Chair& ch = chairs_[size_t(best)];
      yaw_ = ch.yaw; pitch_ = -0.1;
      p.sitOn(rooms_.toWorld(ch.x, ch.y, ch.z), dvec3(std::sin(ch.yaw), 0, std::cos(ch.yaw)));
    }
    return true;
  }
  return false;
}

std::string HospitalWard::objective() const {
  if (role_ == Role::None) return "";
  if (role_ == Role::Patient)
    return (left_ > 0 ? "Recovering in bed " + std::to_string(bed_ + 1) + " \xC2\xB7 " + fmtClock(left_) : "Fit again \xC2\xB7 press " + c_.K(Action::Interact) + " to get up");   // (no view toggle in a room: always your own eyes)
  if (seat_ >= 0) return "Sitting by the bed \xC2\xB7 " + c_.K(Action::Interact) + " to stand up";
  return "Medical centre \xC2\xB7 visit a patient in the ward, the way out: the glass doors";
}

void HospitalWard::hud(Ui& ui, float u) {
  if (role_ == Role::None) return;
  using namespace ui_color;
  float W = float(ui.width()), H = float(ui.height());
  // ---- the stay, bottom left: the time left and how far it is
  if (role_ == Role::Patient) {
    const bool fit = left_ <= 0;
    uiw::statusBar(ui, uiw::liveU(ui), fit ? uiw::live::green : uiw::live::red, fit ? "Fit again" : "Recovering", fit ? "" : fmtClock(left_),
                   fit ? "Press " + c_.K(Action::Interact) + " to get up and walk out" : "Medical centre, bed " + std::to_string(bed_ + 1) + ". Rest until you are fit.",
                   fit ? -1 : float(std::clamp(1 - left_ / std::max(1.0, stayFull_), 0.0, 1.0)));
  }
  // ---- the eyes opening: dark lids part, blink, open; the room swims into focus
  if (wakeT_ >= 0 && wakeT_ < WAKE_S) {
    // the haze (no blur here: a warm veil thinning out, 5.2 s ease-out)
    double hx = clamp(wakeT_ / 5.2, 0.0, 1.0), he = bezier(hx, 0, 0, 0.58, 1);
    double hazeA = he < 0.6 ? 1 - (he / 0.6) * 0.2 : 0.8 * (1 - (he - 0.6) / 0.4);
    ui.rect(0, 0, W, H, vec4(1.0f, 0.925f, 0.84f, float(0.30 * hazeA)));
    double sh = lidShift(wakeT_);
    if (sh < 1.115) {
      const float lw = W * 1.3f, lh = H * 0.56f, lx = -W * 0.15f, ry = lh * 0.38f;
      const vec4 dark(0.016f, 0.008f, 0.009f, 1);
      for (int s = 0; s < 2; s++) {
        // (top lid: down from the top edge, its lower edge an arc; the bottom one mirrored)
        float off = float(sh) * lh;
        std::vector<vec2> pts;
        auto P = [&](float px, float py) { pts.push_back(s == 0 ? vec2(px, py - off) : vec2(px, H - py + off)); };
        P(lx + lw * 0.5f, 0);
        P(lx, 0); P(lx, lh - ry);
        for (int k = 0; k <= 24; k++) { float a = float(PI) * (1 - k / 24.f); P(lx + lw * 0.5f + std::cos(a) * lw * 0.5f, lh - ry + std::sin(a) * ry); }
        P(lx + lw, 0);
        ui.poly(pts, dark);
      }
    }
  }
  (void)W;
}

void HospitalWard::reset() {
  pending_ = Role::None;
  if (role_ != Role::None) win_.clear();
  role_ = Role::None; seat_ = -1; left_ = 0; wakeT_ = -1; flashT_ = -1; discharged_ = false;
}

} // namespace sl
