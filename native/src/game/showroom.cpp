#include "game/showroom.h"
#include "engine/beside.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/canvas2d.h"
#include "game/interiors.h"
#include "game/room_decor.h"
#include "game/scenefx.h"
#include "engine/mesh_kit.h"
#include "player/player.h"
#include "world/scenery.h"
#include "world/transport.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>

namespace sl {

namespace {
// carrentalroom.js SHOT: where the configurator's camera looks from, per step (round the car from its nose, pitch, how far)
constexpr double SHOT[4][3] = {{1.05, 0.24, 5.4}, {1.45, 0.06, 4.6}, {PI - 0.3, 0.12, 4.8}, {0.6, 0.22, 5.8}};
// carrental.js YARD.tow: the three TOW bays (lot frame: x, their z), towtruck.js: the truck's box (HALF_W, HALF_L x TRUCK_SCALE)
constexpr double TOW_X = 7.6, TOW_Z[3] = {3.4, 6.9, 10.4}, TRUCK_S = 5.25 / 4.5, TRUCK_HW = 1.17 * TRUCK_S, TRUCK_HL = 3.3 * TRUCK_S;
// carrentalshell.js LAYOUT / carrental.js YARD: the hall's middle in the lot's frame, its depth, the door's x
constexpr double HALL_Z = -7.9, HALL_D = 17.5;
// the hall's box in its own frame (carrentalshell.js: 32 m wide, 17.5 m deep): left out of its windows' view
constexpr double HALL_HW = 16.0;
// a display car's plate (carconfig.js setPlates: a random canton plate each): the same one every time for a model
std::string showPlate(const std::string& id) {
  static const char* CANTONS[] = {"VS", "GR", "BE", "UR", "OW", "TI", "ZH", "LU"};
  uint32_t h = 2166136261u;
  for (char ch : id) h = (h ^ uint8_t(ch)) * 16777619u;
  return std::string(CANTONS[(h >> 5) % 8]) + " " + std::to_string(1000 + (h >> 9) % 899000);
}
} // namespace

const RoomDef* Showroom::def() const { return rooms_.room() == Interiors::Room::Autohaus ? rooms_.def() : nullptr; }
bool Showroom::inside() const { return def() != nullptr; }

std::shared_ptr<Model> Showroom::part(const std::string& key) {
  if (key.empty() || !c_.roomModel) return nullptr;
  auto it = parts_.find(key);
  if (it != parts_.end()) return it->second;
  return parts_[key] = c_.roomModel(key);
}

// A model drawn mirrored (the floor's reflection): its triangles wind the other way round, so every material is drawn
// from both sides (the shader lights the side you see)
std::shared_ptr<Model> Showroom::twoSided(const std::shared_ptr<Model>& m) {
  if (!m) return nullptr;
  auto it = two_.find(m.get());
  if (it != two_.end()) return it->second;
  auto c = std::make_shared<Model>(*m);
  for (Material& q : c->materials) q.doubleSided = true;
  for (Material& q : c->lodMaterials) q.doubleSided = true;
  return two_[m.get()] = c;
}
const Model* Showroom::twoSided(const Model* m) {
  if (!m) return nullptr;
  auto it = two_.find(m);
  if (it != two_.end()) return it->second.get();
  auto c = std::make_shared<Model>(*m);
  for (Material& q : c->materials) q.doubleSided = true;
  for (Material& q : c->lodMaterials) q.doubleSided = true;
  two_[m] = c;
  return c.get();
}

std::string Showroom::displayPaint(const std::string& id) const {
  if (const RoomDef* d = def()) for (const RoomDef::Car& c : d->cars) if (c.id == id) return c.paintId;
  return "white";
}

// ---------------------------------------------------------------- per frame
void Showroom::update(double dt, bool talking, bool configOpen) {
  const RoomDef* d = def();
  if (!d) { if (was_) win_.clear(); was_ = false; if (cfg_.on) endConfigure(); guideId_.clear(); return; }
  const dvec3 p = rooms_.toLocal(c_.player->pos);
  if (!was_) {   // (carrentalroom.js enter: the doors open behind you, the salesman square to the room)
    was_ = true; doorT_ = 1; clerkYaw_ = d->clerkYaw; cfg_ = Cfg{}; guideId_.clear(); t_ = 0;
  }
  t_ += dt;
  if (cfg_.on && !configOpen) endConfigure();
  // the salesman: idle behind the desk, turning to you when you come close or while you talk
  if (d->hasClerk) {
    const bool near = talking || std::hypot(p.x - d->clerkX, p.z - d->clerkZ) < 6;
    const double want = near ? std::atan2(p.x - d->clerkX, p.z - d->clerkZ) : d->clerkYaw;
    clerkYaw_ += wrapPi(want - clerkYaw_) * (1 - std::exp(-dt * 4));
    rooms_.clerkYaw = clerkYaw_;
  }
  // the sliding doors: open as you come near them (and on the way in)
  if (!cfg_.on) {
    const bool nearDoor = !rooms_.upstairs() && p.y < 0.5 && std::fabs(p.x - d->door[0]) < 2.6 && p.z > d->D / 2 - 3.2;
    doorT_ += ((nearDoor ? 1.0 : 0.0) - doorT_) * (1 - std::exp(-dt * 5));
  }
  // the marker: it gives up after a while
  if (!guideId_.empty()) {
    guideT_ += dt; arrowYaw_ += dt * 1.6;
    if (guideT_ > 45) guideId_.clear();
  }
}

// ---------------------------------------------------------------- the salesman's tip
void Showroom::guide(const std::string& id) { guideId_ = id; guideT_ = 0; }

bool Showroom::recommend(uint32_t rnd, Tip& out) {
  const RoomDef* d = def();
  if (!d || d->cars.empty()) return false;
  std::vector<const RoomDef::Car*> pool;
  for (const RoomDef::Car& c : d->cars) if (d->cars.size() < 2 || c.id != lastTip_) pool.push_back(&c);
  const RoomDef::Car& c = *pool[rnd % pool.size()];
  lastTip_ = c.id;
  out.id = c.id; out.label = c.label; out.price = c.price; out.up = c.up;
  guide(c.id);
  return true;
}

// ---------------------------------------------------------------- the configurator's car and camera
void Showroom::configure(const CarCfg& cfg, int step) {
  const RoomDef* d = def();
  if (!d) return;
  int k = -1;
  for (size_t i = 0; i < d->cars.size(); i++) if (d->cars[i].id == cfg.id) { k = int(i); break; }
  if (k < 0) return;
  const bool first = !cfg_.on || cfg_.car != k;
  cfg_.on = true; cfg_.car = k; cfg_.cfg = cfg; cfg_.step = std::clamp(step, 0, 3);
  // (configure: every call puts the camera on the step's shot; dragging starts from there again)
  const double* s = SHOT[cfg_.step];
  cfg_.yaw = s[0]; cfg_.pitch = s[1]; cfg_.dist = s[2];
  if (first) cfg_.snap = true;
  guideId_.clear();
}

void Showroom::orbit(float dx, float dy) {
  if (!cfg_.on) return;
  cfg_.yaw -= dx; cfg_.pitch = clamp(cfg_.pitch + double(dy), 0.02, 0.75); cfg_.dragged = true;
}

void Showroom::endConfigure() { cfg_ = Cfg{}; }

void Showroom::camera(Camera& cam, double dt) {
  const RoomDef* d = def();
  if (!d) return;
  if (!cfg_.on || cfg_.car < 0 || size_t(cfg_.car) >= d->cars.size()) { cam.fovY = 70; return; }   // (on foot: carrentalroom.js's 70 degrees)
  const RoomDef::Car& T = d->cars[size_t(cfg_.car)];
  if (!cfg_.dragged) cfg_.yaw += dt * 0.06;   // (a slow drift round it)
  const double a = T.yaw + cfg_.yaw, y0 = T.up ? T.y : 0;
  // (choosing its wheels: round the front wheel, or the panel stood before it)
  const double fwd = cfg_.step == 1 ? 1.35 : 0, mx = T.x + std::sin(T.yaw) * fwd, mz = T.z + std::cos(T.yaw) * fwd;
  dvec3 pos(mx + std::sin(a) * cfg_.dist * std::cos(cfg_.pitch), y0 + (T.up ? 0 : 0.16) + 0.7 + std::sin(cfg_.pitch) * cfg_.dist, mz + std::cos(a) * cfg_.dist * std::cos(cfg_.pitch));
  pos.x = clamp(pos.x, -d->W / 2 + 0.4, d->W / 2 - 0.4); pos.z = clamp(pos.z, -d->D / 2 + 0.4, d->D / 2 - 0.4);
  if (T.up) pos.y = std::max(y0 + 0.4, std::min(pos.y, d->H + d->RISE * std::max(0.0, 1 - std::fabs(pos.x) / (d->W / 2)) - 0.5));   // (under the roof: ceilingAt)
  else if (pos.z < d->MZ + 0.3) pos.y = std::min(pos.y, d->FL - 0.5);   // (under the mezzanine: below its floor)
  const dvec3 look(mx, y0 + (cfg_.step == 1 ? 0.5 : 0.75), mz);
  if (cfg_.snap) { cfg_.pos = pos; cfg_.at = look; cfg_.snap = false; }
  else { const double k = 1 - std::exp(-dt * 5); cfg_.pos += (pos - cfg_.pos) * k; cfg_.at += (look - cfg_.at) * k; }
  cam.fovY = 45; cam.nearZ = 0.05f;
  // (cfgCamera frames the car right of the panel: setViewOffset(W, H, -0.2 W, 0): what the camera looks at lands 0.4 of
  // the half width right of the middle. The camera here has no view offset: it is turned left by that much instead)
  const double shift = std::atan(0.4 * std::tan(double(cam.fovY) * DEG / 2) * double(cam.aspect));
  const dvec3 f = cfg_.at - cfg_.pos;
  const double cs = std::cos(shift), sn = std::sin(shift);
  const dvec3 f2(f.x * cs + f.z * sn, f.y, -f.x * sn + f.z * cs);
  cam.lookAt(rooms_.toWorld(cfg_.pos.x, cfg_.pos.y, cfg_.pos.z), rooms_.toWorld(cfg_.pos.x + f2.x, cfg_.pos.y + f2.y, cfg_.pos.z + f2.z));
}

// ---------------------------------------------------------------- the information stands
// One screen of 22 x 31 cm on a stand beside every car: its name and its price, lit (rooms/auto_goods: "screen_stele").
std::shared_ptr<Model> Showroom::stands(gfx::Device& dev, const RoomDef& d) {
  struct At { float x, y, z; };   // (the middle of the glass's lower edge, in the hall's frame)
  static constexpr At AT[] = {{-8.62f, 1.071f, 6.686f}, {5.62f, 1.071f, 6.676f}, {-8.87f, 1.071f, 1.866f}, {3.57f, 1.071f, -3.524f}, {5.85f, 1.071f, 1.856f},
                              {-10.45f, 1.071f, -3.114f}, {-2.94f, 1.071f, -3.074f}, {-7.84f, 4.511f, -1.774f}, {-0.22f, 4.511f, -1.774f}, {7.34f, 4.511f, -1.774f}};
  constexpr int CW = 360, CH = 512, NX = 5, NY = 2;
  Canvas2D g(CW * NX, CH * NY, models_.fonts());
  Geo q;
  int cell = 0;
  for (const At& a : AT) {
    const RoomDef::Car* car = nullptr;
    double best = 3.4;   // (the car this stand belongs to: the nearest one on its floor)
    for (const RoomDef::Car& c : d.cars) {
      if (c.up != (a.y > 3)) continue;
      const double e = std::hypot(c.x - a.x, c.z - a.z);
      if (e < best) { best = e; car = &c; }
    }
    if (!car) continue;
    const int cx = cell % NX, cy = cell / NX;
    const float X = float(cx * CW), Y = float(cy * CH), M = 30;
    g.fillStyle("#12161b"); g.fillRect(X, Y, CW, CH);
    g.fillStyle("#d8232a"); g.fillRect(X + M, Y + 40, 46, 7);
    g.textAlign("left"); g.textBaseline("alphabetic");
    // (the maker on one line, the model under it as large as the glass allows)
    const size_t sp = car->label.find(' ');
    const std::string make = sp == std::string::npos ? "" : car->label.substr(0, sp), model = sp == std::string::npos ? car->label : car->label.substr(sp + 1);
    g.fillStyle("#aeb7c0"); g.font("600 40px Barlow"); g.fillText(make, X + M, Y + 104);
    g.fillStyle("#ffffff");
    std::vector<std::string> rows(1);
    g.font("700 58px Barlow");
    for (size_t i = 0; i <= model.size();) {
      size_t e = model.find(' ', i); if (e == std::string::npos) e = model.size();
      const std::string w = model.substr(i, e - i), t = rows.back().empty() ? w : rows.back() + " " + w;
      if (rows.back().empty() || g.measureText(t) <= CW - 2 * M) rows.back() = t; else rows.push_back(w);
      i = e + 1;
    }
    float px = 58;
    for (const std::string& r : rows) while (px > 30) { g.font("700 " + std::to_string(int(px)) + "px Barlow"); if (g.measureText(r) <= CW - 2 * M) break; px -= 2; }
    g.font("700 " + std::to_string(int(px)) + "px Barlow");
    float y = Y + 104 + px + 8;
    for (const std::string& r : rows) { g.fillText(r, X + M, y); y += px + 4; }
    g.fillStyle("#3a434c"); g.fillRect(X + M, Y + 356, CW - 2 * M, 3);
    std::string p = std::to_string(car->price);
    for (int i = int(p.size()) - 3; i > 0; i -= 3) p.insert(size_t(i), ",");
    g.fillStyle("#aeb7c0"); g.font("600 30px Barlow"); g.fillText("Price", X + M, Y + 404);
    g.fillStyle("#ffffff"); g.font("700 60px Barlow"); g.fillText("$" + p, X + M, Y + 464);
    // (the glass leans back by 0.14: 1.5 mm in front of it)
    const vec3 n = glm::normalize(vec3(0, 0.14f, 0.99f)), up = glm::normalize(vec3(0, 0.99f, -0.14f)), o = vec3(a.x, a.y, a.z) + n * 0.0015f + up * 0.008f;
    const float w = 0.105f, h = 0.300f, u0 = X / float(CW * NX), u1 = (X + CW) / float(CW * NX), v0 = 1 - (Y + CH) / float(CH * NY), v1 = 1 - Y / float(CH * NY);
    const uint32_t b = uint32_t(q.pos.size());
    const vec3 P[4] = {o - vec3(w, 0, 0), o + vec3(w, 0, 0), o + vec3(w, 0, 0) + up * h, o - vec3(w, 0, 0) + up * h};
    const vec2 U[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    for (int i = 0; i < 4; i++) { q.pos.push_back(P[i]); q.nor.push_back(n); q.uv.push_back(U[i]); }
    for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) q.idx.push_back(b + i);
    cell++;
  }
  if (!cell) return nullptr;
  const auto& src = g.pixels();
  const size_t row = size_t(g.width()) * 4;
  std::vector<uint8_t> flip(src.size());
  for (int y = 0; y < g.height(); y++) std::copy_n(&src[size_t(g.height() - 1 - y) * row], row, &flip[size_t(y) * row]);
  gfx::TextureDesc t;
  t.width = g.width(); t.height = g.height(); t.format = gfx::TexFormat::SRGBA8; t.pack = true; t.wrap = gfx::Wrap::Clamp; t.anisotropy = 8;
  Material m;
  m.name = "screen_text"; m.baseColor = vec4(1); m.roughness = 0.22f; m.metallic = 0; m.shading = 7;
  m.baseTex = dev.createTexture(t, flip.data()); m.emissiveTex = m.baseTex; m.emissive = vec3(0.75f);
  std::vector<std::pair<Geo, Material>> parts;
  parts.push_back({std::move(q), m});
  return buildModel(dev, parts, "autohaus stands");
}

void Showroom::prepare(Beside& b, SceneFx& sfx) {
  beside_ = &b;
  const RoomDef* d = c_.data && c_.data->autohaus.ok ? &c_.data->autohaus : nullptr;
  if (!d || stands_) return;
  auto got = std::make_shared<std::shared_ptr<Model>>();
  b.add("showroom stands", [this, got, d](gfx::DeferDevice& dev) { *got = stands(dev, *d); }, [this, got] { stands_ = *got; });
  for (const RoomDef::Car& c : d->cars) sfx.plateModel(showPlate(c.id));
}

// ---------------------------------------------------------------- drawing
void Showroom::draw(Renderer& r, SceneFx& sfx, gfx::Device& dev, const Camera& cam) {
  VehicleDraw& vd = vd_;
  const RoomDef* d = def();
  shown_ = 0;
  if (!d) return;
  const dvec3 o = rooms_.toWorld(0, 0, 0);
  const glm::dmat4 O = glm::translate(glm::dmat4(1), o);
  // the floor's reflection: everything once more, upside down under the floor (only with the floor's own tiles to lay
  // over it; from upstairs the mezzanine hides most of it, the same)
  const auto made = rooms_.made();
  if (!floor_ && made && made->floor) {   // (its own floor, polished: 82 % of it over the hall mirrored in it)
    floor_ = std::make_shared<Model>(*made->floor);
    for (auto* mats : {&floor_->materials, &floor_->lodMaterials}) for (Material& q : *mats) { q.alpha = Material::Alpha::Blend; q.baseColor.w = 0.82f; }
  }
  if (!floor_ && !d->floorModel.empty()) floor_ = part(d->floorModel);
  const bool mirror = bool(floor_);
  const glm::dmat4 FLIP = O * glm::scale(glm::dmat4(1), dvec3(1, -1, 1));
  vd.begin(); vdMirror_.begin();
  for (size_t i = 0; i < d->cars.size(); i++) {
    const RoomDef::Car& c = d->cars[i];
    const VehicleModel* vm = models_.car(c.id);
    if (!vm || !vm->ok()) continue;
    vec4 paint = c.paint;
    std::string plate = showPlate(c.id);
    // (the web game's display cars keep their models' own metal under the hall's bright environment map; this renderer
    // lights a room without one, where a bare metal body turns dark: they stand in their paint's finish, as a car you buy)
    vm = models_.dressed(vm, carPaintOf(c.paintId).finish, "orig");
    if (cfg_.on && cfg_.car == int(i)) {   // (your car, live: its paint, rims and plate as you click them)
      paint = paintColor(cfg_.cfg.paint);
      vm = models_.dressed(vm, carPaintOf(cfg_.cfg.paint).finish, cfg_.cfg.rims);
      if (!cfg_.cfg.plate.empty()) plate = cfg_.cfg.plate;
    }
    vd.addCar(*vm, O * c.M, 0, paint);
    CarPose pose;
    pose.vm = vm; pose.M = O * c.M; pose.plate = plate;
    sfx.plates(vd, pose, cfg_.on && cfg_.car == int(i));
    if (mirror) {
      if (vm->split()) {
        vdMirror_.add(twoSided(vm->body.get()), FLIP * c.M, 0, paint);
        for (const auto& w : vm->wheels) vdMirror_.add(twoSided(w.model.get()), FLIP * c.M * glm::translate(glm::dmat4(1), dvec3(w.c)), 0, paint);
      } else vdMirror_.add(twoSided(vm->model.get()), FLIP * c.M * glm::dmat4(vm->fit), 0, paint);
    }
    shown_++;
  }
  vd.submit(r, dev, cam.pos);
  if (made) {
    if (!stands_ && beside_) beside_->finish("showroom stands");
    if (!stands_) stands_ = stands(dev, *d);
    if (stands_) r.submitModel(*stands_, o, mat4(1), nullptr, false);
  }
  // the sliding doors' leaves (setDoors: smoothstep of the eased t)
  const double open = doorT_ * doorT_ * (3 - 2 * doorT_);
  for (const RoomDef::Leaf& l : d->doors)
    if (auto m = part(l.model)) r.submitModel(*m, rooms_.toWorld(l.p.x + l.dir * l.slide * open, l.p.y, l.p.z), mat4(1), nullptr, false);
  // the salesman's marker over the car of the day
  if (!guideId_.empty())
    for (const RoomDef::Car& c : d->cars) {
      if (c.id != guideId_) continue;
      const double y0 = c.up ? c.y : 0, h = c.up ? 1.9 : c.z < d->MZ + 1 ? 1.75 : 2.2;   // (under the mezzanine: lower)
      if (auto m = part(d->markerArrow))
        r.submitModel(*m, rooms_.toWorld(c.x, y0 + 0.2 + h + std::sin(guideT_ * 3) * 0.12, c.z), glm::rotate(mat4(1), float(arrowYaw_), vec3(0, 1, 0)), nullptr, false);
      if (auto m = part(d->markerRing))
        r.submitModel(*m, rooms_.toWorld(c.x, y0 + 0.2, c.z), glm::scale(mat4(1), vec3(c.up ? 1.05f : 1.12f, 1, c.up ? 1.05f : 1.12f)), nullptr, false);
    }
  // (the windows: game/window_view draws them; here their mirror image in the floor. What is seen through the floor
  // first, then its tiles, then the glass standing on it: Renderer::blendLayer)
  if (mirror) {
    r.blendLayer = -2;
    vdMirror_.submit(r, dev, cam.pos);
    win_.draw(r, o, true);
    if (auto room = twoSided(rooms_.roomMesh())) r.submitModel(*room, o, glm::scale(mat4(1), vec3(1, -1, 1)), nullptr, false);
    if (made) for (const auto& m : made->parts) r.submitModel(*twoSided(m), o, glm::scale(mat4(1), vec3(1, -1, 1)), nullptr, false);
    if (rooms_.decor && rooms_.decor->model) r.submitModel(*rooms_.decor->model, o, glm::scale(mat4(1), vec3(1, -1, 1)), nullptr, false);
    r.blendLayer = -1;
    r.submitModel(*floor_, o, mat4(1), nullptr, false);
    r.blendLayer = 0;
  }
}

// ---------------------------------------------------------------- the windows' view
// carrental.js: room.setWorld({ frame: the hall, hide: the hall }): the room's frame is the hall's in the village
void Showroom::requestEnter(std::function<void()> enter) {
  const Transport* t = c_.transport;
  if (t && t->hasAutohaus && c_.data && !c_.data->autohaus.panes.empty()) {
    std::vector<WindowView::Pane> panes;
    for (const RoomDef::Pane& p : c_.data->autohaus.panes) {
      if (p.w < 20) { panes.push_back({p.m, p.w, p.h}); continue; }
      // (the glass front: the web room's one plane 12 cm behind the beam and the piers, 5 cm higher than the beam's
      // underside: within 13 m of it you looked over its top edge into the dark. Here a box closed all round behind the
      // opening: from the floor to just over the beam's underside, its edges inside the beam and the piers)
      constexpr float TOP = 7.12f, SILL = 0.004f, HALF = 15.32f, Z = 8.80f;
      mat4 m = p.m;
      m[3] = vec4(0, (TOP + SILL) / 2, Z, 1);
      panes.push_back({m, HALF * 2, TOP - SILL, 0.5f});
    }
    WindowView::Place P;
    P.frame = glm::translate(glm::dmat4(1), dvec3(t->autohaus)) * glm::rotate(glm::dmat4(1), std::atan2(t->autohausDir.x, t->autohausDir.y), dvec3(0, 1, 0)) * glm::translate(glm::dmat4(1), dvec3(0, 0, HALL_Z));
    // (left out of the view: the hall from its floor up, over the ridge. Not below the floor: the paving in front of the
    // glass lies within the box's depth, and a strip of it was missing along the sill)
    constexpr double LOW = 0.05, HIGH = 14;
    P.boxC = dvec3(0, (LOW + HIGH) / 2, 0); P.boxH = vec3(float(HALL_HW + 0.7), float((HIGH - LOW) / 2), float(HALL_D / 2 + 0.7));
    // (carrentalroom.js PORTAL_FRAG: the view x (0.94, 0.96, 0.97), a clean glass's faint cool tint)
    win_.begin(std::move(panes), [P](const dvec3&) { return P; }, vec3(0.94f, 0.96f, 0.97f));
    win_.rate = 2;   // (the glass front: the web game draws it every frame)
  }
  if (enter) enter();
}

bool Showroom::doorSpot(dvec3& p, dvec2& out) const {
  const Transport* t = c_.transport;
  const RoomDef* d = c_.data && c_.data->autohaus.ok ? &c_.data->autohaus : nullptr;
  if (!t || !t->hasAutohaus || !d) return false;
  const double fx = t->autohausDir.x, fz = t->autohausDir.y, lx = d->door[0], lz = HALL_Z + HALL_D / 2 + 1.3;
  p = dvec3(t->autohaus.x + fz * lx + fx * lz, t->autohaus.y, t->autohaus.z - fx * lx + fz * lz);
  out = dvec2(fx, fz);
  return true;
}

void Showroom::drawOutside(Renderer& r, gfx::Device& dev, const dvec3& cam) {
  const Transport* t = c_.transport;
  const double dist = t && t->hasAutohaus ? glm::length(dvec2(cam.x - t->autohaus.x, cam.z - t->autohaus.z)) : 1e9;
  if (dist > 420) return;
  // the cars on show behind the glass (carrental.js buildOutside showCar: where they stand inside, in their paints)
  if (const RoomDef* d = c_.data && c_.data->autohaus.ok && dist < 260 ? &c_.data->autohaus : nullptr) {
    const double fx0 = t->autohausDir.x, fz0 = t->autohausDir.y;
    const glm::dmat4 H = glm::translate(glm::dmat4(1), dvec3(t->autohaus)) * glm::rotate(glm::dmat4(1), std::atan2(fx0, fz0), dvec3(0, 1, 0)) * glm::translate(glm::dmat4(1), dvec3(0, 0, HALL_Z));
    vd_.begin();
    for (const RoomDef::Car& c : d->cars)
      if (const VehicleModel* vm = models_.dressed(models_.car(c.id), carPaintOf(c.paintId).finish, "orig")) vd_.addCar(*vm, H * c.M, dist < 70 ? 0 : 1, c.paint);
    vd_.submit(r, dev, cam);
    // (the hall behind its glass: its rooms by the light of its lamps, a little of their own)
    const dvec3 hall(H * glm::dvec4(0, 4, 0, 1)), half(20, 9, 20);
    if (dist < 160 && r.visible(hall - half, hall + half))
      if (const auto made = rooms_.made(false)) {
        if (litHall_.empty()) { for (size_t i = 0; i < made->parts.size(); i++) if (i != made->front) litHall_.push_back(ShopModels::lit(made->parts[i], 0.42f)); litHall_.push_back(ShopModels::lit(made->floor, 0.42f)); }
        const dvec3 at(H * glm::dvec4(0, 0.045, 0, 1));
        for (const auto& m : litHall_) r.submitModel(*m, at, glm::rotate(mat4(1), float(std::atan2(fx0, fz0)), vec3(0, 1, 0)), nullptr, false);
      }
  }
  if (!truckTried_) { truckTried_ = true; truck_ = c_.roomModel ? c_.roomModel("towtruck") : nullptr; if (!truck_) SL_WARN("Autohaus: no tow truck model in the play pack"); }
  if (!truck_) return;
  const double fx = t->autohausDir.x, fz = t->autohausDir.y, yaw = std::atan2(fx, fz) + PI / 2;
  for (double lz : TOW_Z) {
    const double x = t->autohaus.x + fz * TOW_X + fx * lz, z = t->autohaus.z - fx * TOW_X + fz * lz;
    // (Nov 17, the user: "the tow trucks are in the ground") the yard's asphalt stands at the hall's floor (the level
    // the move carried), above the ground copied under it: the trucks on the yard, not the ground
    const double g = c_.world->height(x, z), fl = t->autohaus.y, y = (fl > g && fl - g < 2.0) ? fl : g;
    r.submitModel(*truck_, dvec3(x, y + 0.02, z), glm::rotate(mat4(1), float(yaw), vec3(0, 1, 0)), nullptr, true);
  }
}

void Showroom::fillColliders(std::vector<Collider>& out, const dvec3& near) const {
  const Transport* t = c_.transport;
  if (!t || !t->hasAutohaus || glm::length(dvec2(near.x - t->autohaus.x, near.z - t->autohaus.z)) > 120) return;
  const double fx = t->autohausDir.x, fz = t->autohausDir.y, yaw = std::atan2(fx, fz) + PI / 2;
  // (what stands along the hall's outer walls, in the hall's frame, z toward the road: the steel stair with the tyre rack
  // and the heat pumps under it, the reel, gas and bins; the workshop's guard posts; the porch's bench; bicycles, chargers)
  static constexpr double OUT[][4] = {{4.25, 12.5, -10.55, -9.0}, {12.4, 15.85, -10.2, -9.0}, {-13.9, -13.2, -9.55, -9.0}, {-9.8, -8.2, -9.55, -9.0}, {-4.8, -4.1, -9.55, -9.0}, {2.5, 4.25, -10.15, -9.0},
                                      {-17.85, -16.3, -0.95, 3.95}, {-16.72, -16.3, -5.6, -4.2}, {16.3, 16.86, -3.9, -2.7}};
  for (const auto& b : OUT) {
    const double lx = (b[0] + b[1]) / 2, lz = HALL_Z + (b[2] + b[3]) / 2;
    Collider c;
    c.x = t->autohaus.x + fz * lx + fx * lz; c.z = t->autohaus.z - fx * lx + fz * lz;
    c.hw = (b[1] - b[0]) / 2; c.hd = (b[3] - b[2]) / 2; c.rot = -std::atan2(fx, fz);
    out.push_back(c);
  }
  if (!truck_) return;
  for (double lz : TOW_Z) {
    Collider c;
    c.x = t->autohaus.x + fz * TOW_X + fx * lz; c.z = t->autohaus.z - fx * TOW_X + fz * lz;
    c.hw = TRUCK_HW; c.hd = TRUCK_HL; c.rot = -yaw;
    out.push_back(c);
  }
}

} // namespace sl
