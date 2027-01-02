#include "engine/beside.h"
#include "engine/beside_assets.h"
#include "game/chalets.h"
#include "core/log.h"
#include "core/noise.h"
#include "engine/asset_manager.h"
#include "engine/renderer.h"
#include "engine/ui.h"
#include "game/drive.h"
#include "game/economy.h"
#include "game/menus.h"
#include "game/play_data.h"
#include "game/shapes.h"
#include "game/ui_widgets.h"
#include "player/player.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <algorithm>

namespace sl {

namespace {
constexpr double REACH = 6, GRID = 0.25, DOOR_R = 2.3;   // (chalets.js interaction: 2.3 m round the door's spot)
int uiW = 1280, uiH = 720;
double snap(double v, double g = GRID) { return std::round(v / g) * g; }
// placement.js: oriented footprints { x, z, hw, hd, rot } (rot about +y, model front +z)
struct Foot { double x, z, hw, hd, rot; };
void corners(const Foot& f, double out[4][2]) {
  double c = std::cos(f.rot), s = std::sin(f.rot);
  double ux[2] = {c, -s}, uz[2] = {s, c};
  int k = 0;
  for (auto [a, b] : {std::pair{1, 1}, {1, -1}, {-1, -1}, {-1, 1}}) { out[k][0] = f.x + ux[0] * f.hw * a + uz[0] * f.hd * b; out[k][1] = f.z + ux[1] * f.hw * a + uz[1] * f.hd * b; k++; }
}
bool overlap(const Foot& a, const Foot& b, double tol = 0.01) {
  double ca[4][2], cb[4][2];
  corners(a, ca); corners(b, cb);
  for (const Foot* f : {&a, &b}) {
    double c = std::cos(f->rot), s = std::sin(f->rot);
    double axes[2][2] = {{c, -s}, {s, c}};
    for (auto& ax : axes) {
      double a0 = 1e30, a1 = -1e30, b0 = 1e30, b1 = -1e30;
      for (auto& p : ca) { double v = p[0] * ax[0] + p[1] * ax[1]; a0 = std::min(a0, v); a1 = std::max(a1, v); }
      for (auto& p : cb) { double v = p[0] * ax[0] + p[1] * ax[1]; b0 = std::min(b0, v); b1 = std::max(b1, v); }
      if (a1 - tol <= b0 || b1 - tol <= a0) return false;
    }
  }
  return true;
}
bool hitsWall(const Foot& f, const ChaletWall& w, double tol = 0.01) {
  double c = std::cos(f.rot), s = std::sin(f.rot);
  auto loc = [&](double x, double z) { double dx = x - f.x, dz = z - f.z; return std::pair{dx * c + dz * -s, dx * s + dz * c}; };
  auto [px, pz] = loc(w.ax, w.az);
  auto [qx, qz] = loc(w.bx, w.bz);
  double h = w.t / 2 - tol, ex = f.hw + h, ez = f.hd + h, t0 = 0, t1 = 1;
  double P[2][3] = {{px, qx - px, ex}, {pz, qz - pz, ez}};
  for (auto& q : P) {
    double p = q[0], d = q[1], e = q[2];
    if (std::fabs(d) < 1e-9) { if (p < -e || p > e) return false; continue; }
    double a = (-e - p) / d, b = (e - p) / d;
    if (a > b) std::swap(a, b);
    t0 = std::max(t0, a); t1 = std::min(t1, b);
    if (t0 > t1) return false;
  }
  return true;
}
} // namespace

Chalets::Chalets(PlayCtx& c, Interiors& rooms, WindowView& win) : c_(c), rooms_(rooms), win_(win) {}

void Chalets::load(AssetManager& assets, const std::string& publicRoot) {
  buildThumbs(c_.dev, c_.plat);   // (the catalogue's thumbnails: public/ui/furniture_thumbs.webp)
  if (c_.data && c_.plat && c_.dev) houses_.load(assets, *c_.plat, *c_.dev, *c_.data, c_.fonts, publicRoot, [this](double x, double z) { return c_.world->groundHeight(x, z); });
}

bool Chalets::owned() const { return ownedHouse() >= 0; }
int Chalets::insidePlot() const { return inside() && insideHouse_ >= 0 ? c_.data->chalets[size_t(insideHouse_)].id : -1; }
int Chalets::ownedHouse() const {
  const nlohmann::json& ch = c_.save->data("chalet");
  if (!ch.is_object() || !ch.value("owned", false) || !ch.contains("id")) return -1;
  int id = ch["id"].is_number() ? ch["id"].get<int>() : -1;
  for (size_t i = 0; i < c_.data->chalets.size(); i++) if (c_.data->chalets[i].id == id) return int(i);
  return -1;
}
int Chalets::furnitureCount() const {
  const nlohmann::json& ch = c_.save->data("chalet");
  return ch.contains("furniture") && ch["furniture"].is_array() ? int(ch["furniture"].size()) : 0;
}

int Chalets::houseNear(const dvec3& p, double r) const {
  for (size_t i = 0; i < c_.data->chalets.size(); i++) {
    const ChaletHouse& h = c_.data->chalets[i];
    if (std::hypot(p.x - h.doorX, p.z - h.doorZ) < r) return int(i);
  }
  return -1;
}

bool Chalets::buy(int i) {
  if (i < 0 || owned()) return false;
  if (c_.buyChalet) {   // (Phase 6) multiplayer: the server sells it (one each, the plot free) and takes the money
    const ChaletHouse& h = c_.data->chalets[size_t(i)];
    c_.buyChalet(h.id, h.name, [this, i](bool ok) {
      if (!ok) return;
      c_.flash(c_.data->chalets[size_t(i)].name + " is yours \xC2\xB7 it comes empty: go in and press " + c_.K(Action::Furnish) + " to furnish it yourself", 0);
    });
    return false;
  }
  if (!c_.spend(c_.data->chaletPrice)) return false;
  const ChaletHouse& h = c_.data->chalets[size_t(i)];
  nlohmann::json& ch = c_.save->data("chalet");
  ch = {{"id", h.id}, {"name", h.name}, {"owned", true}, {"since", c_.save->day}, {"furniture", nlohmann::json::array()}, {"layout", 3}, {"plan", 2}};
  c_.save->markDirty();
  c_.flash(h.name + " is yours \xC2\xB7 it comes empty: go in and press " + c_.K(Action::Furnish) + " to furnish it yourself", 0);
  SL_INFO("chalets: bought %s for $%d", h.name.c_str(), c_.data->chaletPrice);
  return true;
}

// chalets.js enter(): in at the front door behind a fade; on the way the world round the house is photographed for its
// windows (the web game's live view from where this chalet stands), one frame for each side of each floor
void Chalets::goInside(int i) {
  if (i < 0 || pending_ >= 0 || rooms_.inside()) return;
  const ChaletHouse& h = c_.data->chalets[size_t(i)];
  const ChaletRoomDef& R = c_.data->chaletRoom;
  pending_ = i;
  if (c_.fade) c_.fade();
  c_.player->vel = dvec3(0);
  // (chalets.js enter: room.setWorld({ frame: h.frame, hide: the house }): the room's frame is the house's, the ground
  // floor at 0 here; the house itself is not drawn in the windows' view: draw())
  std::vector<WindowView::Pane> panes;
  if (R.ok && c_.roomModel && c_.roomModel("chalet"))
    for (const RoomDef::Pane& p : R.panes) panes.push_back({glm::translate(mat4(1), vec3(0, float(-R.G), 0)) * p.m, p.w, p.h});
  WindowView::Place P;
  P.frame = glm::translate(glm::dmat4(1), dvec3(h.x, h.y + R.G, h.z)) * glm::rotate(glm::dmat4(1), h.yaw, dvec3(0, 1, 0));
  win_.begin(std::move(panes), [P](const dvec3&) { return P; }, vec3(0.95f, 0.97f, 0.98f));
  enterNow(i);
}

void Chalets::enterNow(int i) {
  const ChaletHouse& h = c_.data->chalets[size_t(i)];
  const ChaletRoomDef& R = c_.data->chaletRoom;
  pending_ = -1;
  insideHouse_ = i;
  // chalets.js leave(): out in front of the steps, facing away from the door
  (void)R;
  const dvec3 front = ChaletHouses::out(h);
  const double ox = front.x, oz = front.y, heading = front.z;
  rooms_.enter(Interiors::Room::Chalet, [this, ox, oz, heading]() {
    build_ = false; vmouse_ = false; insideHouse_ = -1; visiting_ = false; viewing_ = -1;
    win_.clear();
    if (c_.fade) c_.fade();
    c_.teleport(ox, oz, heading, false);
  });
  rebuildFurniture();
}

// chalets.js offer(): the sale's card
void Chalets::offer(int i) {
  const ChaletHouse& h = c_.data->chalets[size_t(i)];
  nlohmann::json& seenList = c_.save->data("chaletViewed", nlohmann::json::array());
  bool seen = false;
  if (seenList.is_array()) for (auto& v : seenList) seen = seen || (v.is_number() && v.get<int>() == h.id);
  Dialog d;
  d.kicker = "Chalet village \xC2\xB7 " + fmtMoney(c_.data->chaletPrice);
  d.title = h.name;
  d.say = "A two-storey chalet on the Chaletweg: entrance hall, open living room and kitchen, two bathrooms and three bedrooms under the roof, a garden and its own parking. "
          "It comes UNFURNISHED: you furnish it yourself (inside, press " + c_.K(Action::Furnish) + " for build mode). Yours for good.";
  DialogOption b; b.label = "Buy this chalet"; b.sub = "Yours for good \xC2\xB7 unfurnished: you furnish it yourself"; b.price = c_.data->chaletPrice;
  b.disabled = c_.save->money < c_.data->chaletPrice;
  b.act = [this, i]() { buy(i); };
  DialogOption l; l.label = "Have a look inside";
  if (seen) { l.sub = "Already viewed \xC2\xB7 one viewing per chalet"; l.disabled = true; }
  else {
    l.sub = "One viewing only \xC2\xB7 empty rooms (unfurnished)";
    l.act = [this, i]() {   // (view(): each chalet can be viewed once)
      const ChaletHouse& hh = c_.data->chalets[size_t(i)];
      nlohmann::json& sl = c_.save->data("chaletViewed", nlohmann::json::array());
      if (!sl.is_array()) sl = nlohmann::json::array();
      sl.push_back(hh.id);
      c_.save->markDirty();
      viewing_ = i;
      goInside(i);
      c_.flash("Viewing " + hh.name + " \xC2\xB7 your one viewing \xC2\xB7 it comes unfurnished: you furnish it yourself", 0);
    };
  }
  DialogOption n; n.label = "Not now"; n.secondary = true;
  d.options = {b, l, n};
  c_.menus->openDialog(d);
}

const Chalets::Fit* Chalets::fitFor(const FurnitureDef& d, bool now) {
  const auto have = [&]() -> const Fit* { for (auto& [k, f] : fits_) if (k == d.id) return &f; return nullptr; };
  if (const Fit* f = have()) return f;
  const std::string file = "furniture/" + d.id;
  ModelLoadOptions o;
  o.maxTextureSize = 512;
  if (beside) {
    if (now) { beside->finish(file); if (const Fit* f = have()) return f; }
    else {
      // (an armchair took 0.28 s, and you stood still for it at the door)
      if (beside->has(file)) return nullptr;
      auto got = std::make_shared<std::shared_ptr<Model>>();
      beside->add(file, [game = c_.assets, file, o, got](gfx::DeferDevice& dev) { *got = assetsBeside(*game, dev)->model(file, o); },
                  [this, id = d.id, got] {
                    if (const FurnitureDef* fd = c_.data->furnitureById(id)) fits_.push_back({id, fitOf(*fd, *got)});
                    rebuildFurniture();
                  }, false);
      return nullptr;
    }
  }
  fits_.push_back({d.id, fitOf(d, c_.assets->model(file, o))});
  return &fits_.back().second;
}

void Chalets::bringFurniture() {
  const nlohmann::json& ch = c_.save->data("chalet");
  if (!ch.value("owned", false) || !ch.contains("furniture") || !ch["furniture"].is_array()) return;
  const int id = ch.value("id", -1);
  for (const ChaletHouse& h : c_.data->chalets) {
    if (h.id != id || std::hypot(h.x - c_.player->pos.x, h.z - c_.player->pos.z) > 140) continue;
    for (auto& r : ch["furniture"]) if (const FurnitureDef* d = c_.data->furnitureById(r.value("id", std::string()))) fitFor(*d, false);
  }
}

Chalets::Fit Chalets::fitOf(const FurnitureDef& d, std::shared_ptr<Model> m) const {
  Fit f;
  f.model = std::move(m);
  vec3 raw = f.model ? f.model->bmax - f.model->bmin : d.size;
  vec3 mid = f.model ? (f.model->bmax + f.model->bmin) * 0.5f : vec3(0);
  float mny = f.model ? f.model->bmin.y : 0;
  // placement.js fitScales: lay a rug modelled standing up flat, turn it when its long side is the other way, height exact
  float dx = raw.x, dy = raw.y, dz = raw.z, w = d.size.x, h = d.size.y, dd = d.size.z;
  bool layFlat = d.flat && dy > dz * 2;
  if (layFlat) std::swap(dy, dz);
  bool turn = (w > dd * 1.3f && dz > dx * 1.3f) || (dd > w * 1.3f && dx > dz * 1.3f);
  if (turn) std::swap(dx, dz);
  vec3 sc;
  if (d.flat) { float s = std::sqrt((w / std::max(dx, 1e-3f)) * (dd / std::max(dz, 1e-3f))); sc = vec3(s, std::min(s, h / std::max(dy, 1e-3f)), s); }
  else {
    float sy = h / std::max(dy, 1e-3f);
    auto cl = [&](float v) { return std::min(sy * 1.3f, std::max(sy * 0.77f, v)); };
    float sz = d.place == "wall" ? std::min(cl(dd / std::max(dz, 1e-3f)), dd / std::max(dz, 1e-3f)) : cl(dd / std::max(dz, 1e-3f));
    sc = vec3(cl(w / std::max(dx, 1e-3f)), sy, sz);
  }
  mat4 R(1);
  if (turn) R = glm::rotate(mat4(1), float(PI / 2), vec3(0, 1, 0));
  if (layFlat) R = R * glm::rotate(mat4(1), float(-PI / 2), vec3(1, 0, 0));
  // centre on x / z, the bottom on y 0 after the rotations; wall items: the back against the wall (z 0)
  vec3 mn(1e30f), mx(-1e30f);
  vec3 b0 = f.model ? f.model->bmin : -d.size * 0.5f, b1 = f.model ? f.model->bmax : d.size * 0.5f;
  for (int k = 0; k < 8; k++) { vec3 p((k & 1) ? b1.x : b0.x, (k & 2) ? b1.y : b0.y, (k & 4) ? b1.z : b0.z); vec3 q = vec3(R * vec4(p, 1)); mn = glm::min(mn, q); mx = glm::max(mx, q); }
  vec3 c = (mn + mx) * 0.5f;
  float zoff = d.place == "wall" ? -mn.z : -c.z;
  f.local = glm::scale(mat4(1), sc) * glm::translate(mat4(1), vec3(-c.x, -mn.y, zoff)) * R;
  f.dims = (mx - mn) * sc;
  (void)mid; (void)mny;
  return f;
}

void Chalets::rebuildFurniture() {
  if (!inside()) return;
  // the room's own props stay; the furniture is re-added from the save
  rooms_.props.clear();
  rooms_.furnitureLamps.clear();
  const nlohmann::json& own = c_.save->data("chalet");
  nlohmann::json guest = {{"furniture", guestFurniture_}};
  const nlohmann::json& ch = visiting_ ? guest : own;   // (Phase 6: visiting, the owner's furniture)
  if (!ch.contains("furniture") || !ch["furniture"].is_array()) return;
  double G = c_.data->chaletPlan.floorY;
  int idx = 0;
  for (auto& r : ch["furniture"]) {
    const FurnitureDef* d = c_.data->furnitureById(r.value("id", std::string()));
    if (!d || idx == moving_) { idx++; continue; }
    const Fit* f = fitFor(*d, false);
    if (!f) { idx++; continue; }   // (it stands there a moment later)
    Interiors::Prop p;
    p.model = f->model; p.fit = f->local;
    p.local = dvec3(r.value("x", 0.0), r.value("y", G) - G, r.value("z", 0.0));
    p.yaw = r.value("rot", 0.0);
    p.solid = !d->flat && d->place == "floor" && !d->small;
    p.half = vec2(f->dims.x / 2, f->dims.z / 2);
    p.lamp = d->light > 0;
    rooms_.props.push_back(p);
    // (build/lamps.js: a lamp that is on joins the room's light pool, at its bulb)
    if (d->light > 0 && r.value("on", true)) {
      const double by = d->place == "ceiling" ? f->dims.y * (1 - d->light) : f->dims.y * d->light;
      rooms_.furnitureLamps.push_back({dvec3(r.value("x", 0.0), r.value("y", G) + by, r.value("z", 0.0)), (d->lux > 0 ? d->lux : 6.0) / 7.5});
    }
    idx++;
  }
}

const PlayData::ChaletPlan& Chalets::storey() const {
  const PlayData& D = *c_.data;
  if (D.chaletPlanUp.rects.empty() || !c_.player) return D.chaletPlan;
  // (the room's frame has the ground floor at 0: the plan's y is that + G)
  const double y = rooms_.toLocal(c_.player->pos).y + D.chaletPlan.floorY;
  return D.chaletPlanUp.floorY <= y + 0.5 ? D.chaletPlanUp : D.chaletPlan;
}

bool Chalets::valid(const FurnitureDef& d, double x, double z, double rot, int skip, double& y) const {
  // (y: over the ground floor, the room's frame; the storey you stand on: buildmode.js currentStorey)
  const auto& P = storey();
  const double base = P.floorY - c_.data->chaletPlan.floorY;
  auto it = std::find_if(fits_.begin(), fits_.end(), [&](auto& e) { return e.first == d.id; });
  vec3 dims = it != fits_.end() ? it->second.dims : d.size;
  y = base + (d.place == "wall" ? d.mount : d.place == "ceiling" ? (P.up ? P.ceilingAt(x, z) - P.floorY : rooms_.ceiling) - dims.y : 0);
  Foot f{x, z, dims.x / 2, dims.z / 2, rot};
  if (d.place == "wall") return true;   // (hung on the wall the ray found)
  double cs[4][2];
  corners(f, cs);
  auto onFloor = [&](double px, double pz) { for (const Rect2& r : P.rects) if (px >= r.x0 - 0.02 && px <= r.x1 + 0.02 && pz >= r.z0 - 0.02 && pz <= r.z1 + 0.02) return true; return false; };
  if (!onFloor(x, z)) return false;
  for (auto& c : cs) if (!onFloor(c[0], c[1])) return false;
  if (d.place == "ceiling") return true;
  for (const ChaletWall& w : P.walls) if (w.y0 - P.floorY < dims.y && hitsWall(f, w)) return false;
  for (const Rect2& b : P.blocks) { Foot bf{(b.x0 + b.x1) / 2, (b.z0 + b.z1) / 2, (b.x1 - b.x0) / 2, (b.z1 - b.z0) / 2, 0}; if (overlap(f, bf)) return false; }
  if (d.flat) return true;
  const nlohmann::json& ch = c_.save->data("chalet");
  int i = 0;
  if (ch.contains("furniture"))
    for (auto& r : ch["furniture"]) {
      if (i++ == skip) continue;
      const FurnitureDef* o = c_.data->furnitureById(r.value("id", std::string()));
      if (!o || o->flat || o->place != "floor") continue;
      if (std::fabs(r.value("y", P.floorY) - P.floorY) > 1.0) continue;   // (another floor's)
      auto jt = std::find_if(fits_.begin(), fits_.end(), [&](auto& e) { return e.first == o->id; });
      vec3 od = jt != fits_.end() ? jt->second.dims : o->size;
      if (overlap(f, Foot{r.value("x", 0.0), r.value("z", 0.0), od.x / 2, od.z / 2, r.value("rot", 0.0)})) {
        if (d.small) { y = base + od.y; return true; }   // (small decor sits on top of furniture)
        return false;
      }
    }
  return true;
}

bool Chalets::place(const std::string& id, double lx, double lz, double rot) {
  const FurnitureDef* d = c_.data->furnitureById(id);
  if (!d || !owned()) return false;
  fitFor(*d);
  double y = 0;
  if (!valid(*d, lx, lz, rot, moving_, y)) return false;
  nlohmann::json& ch = c_.save->data("chalet");
  if (!ch["furniture"].is_array()) ch["furniture"] = nlohmann::json::array();
  double G = c_.data->chaletPlan.floorY;
  nlohmann::json rec = {{"id", id}, {"x", std::round(lx * 1000) / 1000}, {"y", std::round((y + G) * 1000) / 1000}, {"z", std::round(lz * 1000) / 1000}, {"rot", std::round(rot * 1000) / 1000}};
  if (d->light > 0) rec["on"] = true;
  if (moving_ >= 0 && moving_ < int(ch["furniture"].size())) { ch["furniture"][size_t(moving_)] = rec; moving_ = -1; }
  else {
    if (!c_.spend(d->price)) return false;
    ch["furniture"].push_back(rec);
  }
  c_.save->markDirty();
  rebuildFurniture();
  c_.flash(d->name + " placed", 2);
  return true;
}

void Chalets::sell(int i) {
  nlohmann::json& ch = c_.save->data("chalet");
  if (!ch["furniture"].is_array() || i < 0 || i >= int(ch["furniture"].size())) return;
  const FurnitureDef* d = c_.data->furnitureById(ch["furniture"][size_t(i)].value("id", std::string()));
  int refund = d ? int(std::round(d->price * c_.data->sellRefund)) : 0;
  ch["furniture"].erase(size_t(i));
  if (c_.earnFrom) c_.earnFrom(refund, "sell"); else c_.earn(refund);
  c_.save->markDirty();
  rebuildFurniture();
  c_.flash((d ? d->name : std::string("Furniture")) + " sold \xC2\xB7 +" + fmtMoney(refund), 0);
}

void Chalets::toggleBuild() {
  if (!inside()) return;
  if (ownedHouse() != insideHouse_) { c_.flash(visiting_ ? "You are a guest here: only the owner can furnish it" : "Buy this chalet first, then you can furnish it", 1); return; }
  build_ = !build_;
  hand_.clear(); moving_ = -1; vmouse_ = false;
  rebuildFurniture();
}

bool Chalets::interact(std::string& prompt, bool pressed) {
  if (!c_.data || c_.data->chalets.empty()) return false;
  if (inside()) {
    if (build_) return false;
    if (rooms_.chaletExported()) {
      // chaletroom.js update(): the door you look at (or stand in): the front door leads out, the others open / close
      int which = -1;
      const int k = rooms_.chaletDoor(camPos_, camDir_, which);
      if (k == 1) { prompt = "Leave the chalet"; if (pressed) rooms_.leave(); return true; }
      if (k) { prompt = k == 2 ? "Open the door" : "Close the door"; if (pressed) rooms_.chaletUse(which); return true; }
      // (Jan 2 2027, the user: "you alos cant build inside": nothing in the room said how)
      if (ownedHouse() == insideHouse_) { prompt = furnitureCount() ? "Furnish your chalet" : "Furnish your chalet \xC2\xB7 it is still empty"; if (pressed) toggleBuild(); return true; }
      return false;
    }
    if (rooms_.atExit(c_.player->pos)) { prompt = "Leave the chalet"; if (pressed) rooms_.leave(); return true; }
    if (ownedHouse() == insideHouse_) { prompt = "Furnish \xC2\xB7 " + c_.K(Action::Furnish); return false; }
    return false;
  }
  if (rooms_.inside() || pending_ >= 0) return false;
  int i = houseNear(c_.player->pos, DOOR_R);
  if (i < 0) return false;
  const ChaletHouse& h = c_.data->chalets[size_t(i)];
  int mine = ownedHouse();
  // chalets.js interaction(): yours (or the one you are viewing): go in; somebody else's: ask to visit; one each; the sale
  const bool canEnter = mine == i || viewing_ == i;
  std::string other = c_.chaletOwner ? c_.chaletOwner(h.id) : "";
  if (!other.empty() && !canEnter) {
    prompt = h.name + " \xC2\xB7 " + other + "'s chalet \xC2\xB7 ask to visit";
    if (pressed && c_.visitChalet) {
      c_.flash("Asking " + other + " to let you in...", 0);
      c_.visitChalet(h.id, other, [this, i](bool ok, const nlohmann::json& furniture) {
        if (!ok) return;
        guestFurniture_ = furniture.is_array() ? furniture : nlohmann::json::array();
        visiting_ = true;
        goInside(i);
      });
    }
    return true;
  }
  if (canEnter) { prompt = "Go in \xC2\xB7 " + h.name + (mine == i ? " (your chalet)" : ""); if (pressed) goInside(i); return true; }
  if (mine >= 0) {
    const std::string& own = c_.data->chalets[size_t(mine)].name;
    prompt = h.name + " \xC2\xB7 you already own " + own;
    if (pressed) c_.flash("You already own " + own + ": one chalet each", 1);
    return true;
  }
  prompt = h.name + " for sale \xC2\xB7 " + fmtMoney(c_.data->chaletPrice);
  if (pressed) offer(i);
  return true;
}

void Chalets::update(double, const Camera& cam, const UiNav& nav) {
  if (beside && (broughtAt_ -= 1 / 60.0) < 0) { broughtAt_ = 1; bringFurniture(); }
  camPos_ = cam.pos; camDir_ = cam.forward();
  ghostOn_ = false; hover_ = -1;
  if (!inside()) { build_ = false; return; }
  mouse_ = nav.mouse;
  Input& in = *c_.input;
  if (in.takePressed(Action::Furnish)) toggleBuild();
  if (!build_) return;
  const PlayData& D = *c_.data;
  // the catalogue: [ ] browse (across the rooms' tabs)
  std::vector<const FurnitureDef*> items;
  auto catItems = [&](int ci) { std::vector<const FurnitureDef*> v; for (auto& f : D.furniture) if (ci < int(D.categories.size()) && f.category == D.categories[size_t(ci)].first) v.push_back(&f); return v; };
  items = catItems(cat_);
  if (in.takePressed(Action::NextItem)) { if (++item_ >= int(items.size())) { item_ = 0; cat_ = (cat_ + 1) % std::max<int>(1, int(D.categories.size())); } items = catItems(cat_); if (!items.empty()) hand_ = items[size_t(item_)]->id; moving_ = -1; bmReveal_ = true; }
  if (in.takePressed(Action::PrevItem)) { if (--item_ < 0) { cat_ = (cat_ + int(D.categories.size()) - 1) % std::max<int>(1, int(D.categories.size())); items = catItems(cat_); item_ = std::max(0, int(items.size()) - 1); } items = catItems(cat_); if (!items.empty()) hand_ = items[size_t(item_)]->id; moving_ = -1; bmReveal_ = true; }
  if (in.takePressed(Action::Restart)) { hand_.clear(); if (moving_ >= 0) { moving_ = -1; rebuildFurniture(); } }
  if (in.takePressed(Action::VMouse)) { vmouse_ = !vmouse_; cursor_ = vec2(float(uiW) / 2, float(uiH) / 2); }
  // (keyboard + mouse: CURSOR mode, the mouse free; TAB swaps it with LOOK AROUND)
  padNow_ = in.usingGamepad();
  if (!padNow_) for (platform::Key k : nav.keys) if (k == platform::Key::Tab) cursorMode_ = !cursorMode_;
  const bool freeMouse = wantsFreeMouse() && nav.mouse.x >= 0;
  const bool pointing = vmouse_ || freeMouse;
  const vec2 ptr = vmouse_ ? cursor_ : nav.mouse;
  if (pointing) bm_.point(ptr);
  if (in.takePressed(Action::View)) rot_ += PI / 2;
  // the catalogue column (buildmenu.js): the wheel over it scrolls, a click takes a card in hand (the one in hand
  // again: put down) or jumps to a room's tab; elsewhere the wheel turns the piece and a click places it
  const bool overMenu = bm_.over && pointing;
  bool menuClick = false;
  if (overMenu) {
    const float u = float(std::max(1, uiH)) / 800.f;
    if (nav.wheel != 0) bmTarget_ = std::clamp(bmTarget_ - nav.wheel * 60 * u, 0.f, bm_.maxScroll);
    if ((vmouse_ && nav.confirm) || (!vmouse_ && nav.click)) {
      menuClick = true;
      if (bm_.tab >= 0 && size_t(bm_.tab) < bm_.catTop.size()) bmTarget_ = std::clamp(bm_.catTop[size_t(bm_.tab)] - 18 * u, 0.f, bm_.maxScroll);
      else if (bm_.card >= 0 && size_t(bm_.card) < D.furniture.size()) {
        const FurnitureDef& f = D.furniture[size_t(bm_.card)];
        if (hand_ == f.id) hand_.clear();
        else {
          hand_ = f.id; moving_ = -1;
          for (size_t ci = 0; ci < D.categories.size(); ci++) if (D.categories[ci].first == f.category) { cat_ = int(ci); auto v = catItems(cat_); for (size_t k = 0; k < v.size(); k++) if (v[k]->id == f.id) item_ = int(k); }
        }
      }
    }
  } else if (nav.wheel != 0) rot_ += sign(nav.wheel) * 15 * DEG;
  // the aim: the centre dot, or the cursor (the mouse when free, the virtual mouse's left stick)
  if (vmouse_) { cursor_ += vec2(in.moveX(), -in.moveY()) * 9.f; cursor_ = glm::clamp(cursor_, vec2(0), vec2(float(uiW), float(uiH))); }
  vec3 fwd = cam.forward();
  if (pointing) {
    float tx = std::tan(cam.fovY * float(DEG) / 2);
    float nx = (2 * ptr.x / float(uiW) - 1) * tx * cam.aspect, ny = (1 - 2 * ptr.y / float(uiH)) * tx;
    fwd = glm::normalize(fwd + cam.basis[0] * nx + cam.basis[1] * ny);
  }
  dvec3 o = rooms_.toLocal(cam.pos);
  dvec3 d(fwd);
  // the floor point under the aim, within reach (the floor of the storey you stand on)
  const PlayData::ChaletPlan& P = storey();
  const double base = P.floorY - D.chaletPlan.floorY;
  bool hit = d.y < -0.05 && o.y > base;
  double t = hit ? (base - o.y) / d.y : 0;
  if (t > REACH) hit = false;
  dvec3 fp = o + d * t;
  // hovering a placed piece: the first one the aim meets (by where it met the floor, a candle on a table, or before an armchair,
  // could never be pointed at: the big one beside it was taken up, and sold); else the one standing nearest to that place
  const nlohmann::json& ch = c_.save->data("chalet");
  if (ch.contains("furniture") && ch["furniture"].is_array()) {
    double first = REACH + 1, bd = 0.9;
    int i = 0, beside = -1;
    for (auto& r : ch["furniture"]) {
      const double x = r.value("x", 0.0), y = r.value("y", P.floorY), z = r.value("z", 0.0);
      const FurnitureDef* q = i == moving_ || y < P.floorY - 0.3 || y > P.floorY + 2.8 ? nullptr : D.furnitureById(r.value("id", std::string()));
      if (const Fit* f = q ? fitFor(*q, false) : nullptr) {
        const double turn = r.value("rot", 0.0), c = std::cos(turn), s = std::sin(turn), near = q->small ? 0.06 : 0.02, deep = q->place == "wall" ? f->dims.z : f->dims.z / 2;
        const double ox = o.x - x, oz = o.z - z;
        const double from[3] = {ox * c - oz * s, o.y - (y - D.chaletPlan.floorY), ox * s + oz * c}, way[3] = {d.x * c - d.z * s, d.y, d.x * s + d.z * c};
        const double lo[3] = {-f->dims.x / 2 - near, -near, -deep - near}, hi[3] = {f->dims.x / 2 + near, f->dims.y + near, deep + near};
        double in0 = 0, out = first;
        for (int k = 0; k < 3; k++) {
          const double v = std::fabs(way[k]) < 1e-9 ? 1e-9 : way[k], a = (lo[k] - from[k]) / v, b = (hi[k] - from[k]) / v;
          in0 = std::max(in0, std::min(a, b)); out = std::min(out, std::max(a, b));
        }
        if (in0 < out && in0 > 0.05) { first = in0; hover_ = i; }
        if (const double dd = std::hypot(x - fp.x, z - fp.z); hit && dd < bd) { bd = dd; beside = i; }
      }
      i++;
    }
    if (hover_ < 0) hover_ = beside;
  }
  // (the virtual mouse on the catalogue: its click is the card's, never a placement behind the column)
  const bool jump = in.takePressed(Action::Jump);
  bool click = (jump && !(vmouse_ && overMenu)) || (!menuClick && !overMenu && ((vmouse_ && nav.confirm) || (!vmouse_ && nav.click)));
  if (hand_.empty() && hover_ >= 0) {
    if (in.takePressed(Action::Alt)) { sell(hover_); return; }
    if (in.takePressed(Action::Pickup)) { moving_ = hover_; hand_ = ch["furniture"][size_t(hover_)].value("id", std::string()); rot_ = ch["furniture"][size_t(hover_)].value("rot", 0.0); rebuildFurniture(); return; }
    if (in.takePressed(Action::Interact)) {
      nlohmann::json& rec = c_.save->data("chalet")["furniture"][size_t(hover_)];
      if (rec.contains("on")) { rec["on"] = !rec.value("on", true); c_.save->markDirty(); }
    }
  }
  if (hand_.empty()) return;
  const FurnitureDef* fd = D.furnitureById(hand_);
  if (!fd) { hand_.clear(); return; }
  if (!fitFor(*fd, false)) { ghostOn_ = false; return; }
  double gx = snap(fp.x), gz = snap(fp.z), rot = rot_;
  if (fd->place == "wall") {
    // the wall the aim points at (placement.js rayWall): flush on its face, at the item's mount height
    double best = REACH;
    bool any = false;
    for (const ChaletWall& w : P.walls) {
      double ex = w.bx - w.ax, ez = w.bz - w.az, L = std::hypot(ex, ez);
      if (L < 1e-6) continue;
      double nx = -ez / L, nz = ex / L;
      if ((o.x - w.ax) * nx + (o.z - w.az) * nz < 0) { nx = -nx; nz = -nz; }
      double ax = w.ax + nx * w.t / 2, az = w.az + nz * w.t / 2;
      double dn = d.x * nx + d.z * nz;
      if (dn >= -1e-6) continue;
      double tt = ((ax - o.x) * nx + (az - o.z) * nz) / dn;
      if (tt < 0 || tt > best) continue;
      double hx = o.x + d.x * tt, hz = o.z + d.z * tt;
      double s = ((hx - ax) * ex + (hz - az) * ez) / (L * L);
      if (s < 0 || s > 1) continue;
      best = tt; any = true; gx = hx; gz = hz; rot = std::atan2(nx, nz);
    }
    if (!any) return;
    hit = true;
  }
  if (!hit) return;
  double y = 0;
  ghostOk_ = valid(*fd, gx, gz, rot, moving_, y);
  // (too close to a wall or another piece: it slides to the nearest place where it does fit, as your hands would push it there)
  for (double r = 0.1; !ghostOk_ && fd->place != "wall" && r < 0.85; r += 0.1) {
    double best = 1e9, bx = gx, bz = gz, by = y;
    for (int k = 0; k < 16; k++) {
      const double x = fp.x + std::cos(k * PI / 8) * r, z = fp.z + std::sin(k * PI / 8) * r;
      double yy = y;
      const double off = std::hypot(snap(x) - fp.x, snap(z) - fp.z);
      if (off < best && valid(*fd, snap(x), snap(z), rot, moving_, yy)) { best = off; bx = snap(x); bz = snap(z); by = yy; ghostOk_ = true; }
    }
    if (ghostOk_) { gx = bx; gz = bz; y = by; }
  }
  ghostOn_ = true;
  ghost_ = dvec3(gx, y, gz);
  if (fd->place == "wall") rot_ = rot;
  if (click) {
    if (!ghostOk_) { c_.flash("It doesn't fit there", 1); denyId_.clear(); denyAt_ = c_.now; return; }
    const bool buying = moving_ < 0;
    const std::string id = hand_;
    if (!place(hand_, gx, gz, rot)) { if (buying && c_.save->money < fd->price) { denyId_ = id; denyAt_ = c_.now; } }   // (not enough money: the card shakes)
    else if (!buying || c_.save->money < fd->price) hand_.clear();   // (moved: it stands again, and the next click buys no second one)
  }
}

void Chalets::fillColliders(std::vector<Collider>& out) const {
  if (!c_.data || !c_.data->chaletVillage.ok || rooms_.inside()) return;
  const dvec3& p = c_.driving && c_.drive ? c_.drive->pos() : c_.player->pos;
  for (const SiteCollider& q : c_.data->chaletVillage.colliders) {
    if (std::fabs(q.x - p.x) > 40 || std::fabs(q.z - p.z) > 40) continue;
    Collider c;
    c.x = q.x; c.z = q.z;
    if (q.r >= 0) c.r = q.r; else { c.hw = q.hw; c.hd = q.hd; c.rot = q.rot; }
    c.top = q.top;
    out.push_back(c);
  }
}

void Chalets::draw(Renderer& r, const dvec3& cam) {
  if (!c_.data) return;
  const bool out = !rooms_.inside() || win_.outdoors();   // (outdoors, or the world drawn for a room's windows)
  if (out && c_.data->chaletVillage.ok) {
    // chalets.js build(): the gardens (picket fences, sheds, benches, snowmen, spruces), the parking bays and their
    // signs, the house numbers, the street lamps: the web game's own, exported as one model
    const ChaletVillageDef& V = c_.data->chaletVillage;
    if (!village_ && c_.roomModel) if (const auto all = c_.roomModel("chalet_village")) {
      village_ = all;   // (the old houses' number plates: taken out in world/resort)
    }
    const double dv = glm::length(V.at - cam);
    if (village_ && dv < 2500) r.submitModel(*village_, V.at, mat4(1), nullptr, dv < 400);
    // (its Meshy props: each model at the places it stands)
    if (villageInst_.size() != V.inst.size() && c_.roomModel) { villageInst_.clear(); for (const auto& I : V.inst) villageInst_.push_back(c_.roomModel(I.key)); }
    if (dv < 1200)
      for (size_t k = 0; k < V.inst.size() && k < villageInst_.size(); k++) {
        if (!villageInst_[k]) continue;
        for (const mat4& M : V.inst[k].m) {
          const dvec3 p = V.at + dvec3(vec3(M[3]));
          const double d = glm::length(p - cam);
          if (d < 420 && r.visible(p - dvec3(4, 1, 4), p + dvec3(4, 9, 4))) r.submitModel(*villageInst_[k], V.at, M, nullptr, d < 120);
        }
      }
    // the lamps' pools
    const float n = c_.night;
    if (n > 0.2f)
      for (const dvec3& l : V.lamps) if (glm::length(l - cam) < 200) { PointLight q; q.pos = l; q.color = vec3(1.0f, 0.78f, 0.52f) * 55.f * n; q.range = 17; r.addLight(q); }
  }
  if (out) {
    // the houses, and whose they are
    const int mine = ownedHouse();
    std::vector<std::string> others(c_.data->chalets.size());
    if (c_.chaletOwner) for (size_t i = 0; i < others.size(); i++) if (int(i) != mine) others[i] = c_.chaletOwner(c_.data->chalets[i].id);
    houses_.owners(mine, others);
    houses_.draw(r, cam, insideHouse_ >= 0 && win_.outdoors() ? insideHouse_ : -1);   // (its windows' view: without the house itself)
    return;
  }
  if (!inside()) return;
  Shapes& sh = *c_.shapes;
  // lamps that are on glow at their bulb
  const nlohmann::json& ch = c_.save->data("chalet");
  if (ch.contains("furniture") && ch["furniture"].is_array()) {
    double G = c_.data->chaletPlan.floorY;
    for (auto& rec : ch["furniture"]) {
      const FurnitureDef* d = c_.data->furnitureById(rec.value("id", std::string()));
      if (!d || d->light <= 0 || !rec.value("on", true)) continue;
      auto it = std::find_if(fits_.begin(), fits_.end(), [&](auto& e) { return e.first == d->id; });
      vec3 dims = it != fits_.end() ? it->second.dims : d->size;
      double by = d->place == "ceiling" ? dims.y * (1 - d->light) : dims.y * d->light;
      sh.sphere(r, rooms_.toWorld(rec.value("x", 0.0), rec.value("y", G) - G + by, rec.value("z", 0.0)), 0.06, vec4(1, 0.85f, 0.55f, 1), 12);
    }
  }
  // the blueprint ghost (blueprint.js: blue, red when it doesn't fit)
  if (build_ && ghostOn_) {
    const FurnitureDef* fd = c_.data->furnitureById(hand_);
    if (fd) {
      const Fit* f = fitFor(*fd, false);
      if (!f) return;
      vec4 col = ghostOk_ ? vec4(0.2f, 0.5f, 1, 0.4f) : vec4(1, 0.15f, 0.1f, 0.4f);
      dvec3 w = rooms_.toWorld(ghost_.x, ghost_.y, ghost_.z);
      mat4 L = glm::rotate(mat4(1), float(fd->place == "wall" ? rot_ : rot_), vec3(0, 1, 0)) * glm::translate(mat4(1), vec3(0, 0, fd->place == "wall" ? f->dims.z / 2 : 0)) * glm::scale(mat4(1), f->dims) * glm::translate(mat4(1), vec3(-0.5f, 0, -0.5f)) * glm::translate(mat4(1), vec3(0.5f, 0, 0.5f));
      sh.oriented(r, Shapes::Kind::Box, w, L, col, 1.5f, false);
      if (f->model) r.submitModel(*f->model, w, glm::rotate(mat4(1), float(rot_), vec3(0, 1, 0)) * f->local, nullptr, false);
    }
  }
  if (build_ && hover_ >= 0 && hand_.empty() && ch.contains("furniture")) {
    const auto& rec = ch["furniture"][size_t(hover_)];
    double G = c_.data->chaletPlan.floorY;
    sh.cylinder(r, rooms_.toWorld(rec.value("x", 0.0), rec.value("y", G) - G, rec.value("z", 0.0)), 0.6, 0.03, vec4(1, 0.8f, 0.2f, 0.6f), 2, false);
  }
}

void Chalets::hud(Ui& ui, float) {
  uiW = ui.width(); uiH = ui.height();
  if (!build_ || !inside()) { buildAt_ = c_.now; bm_ = BuildMenuLayout(); return; }
  const PlayData& D = *c_.data;
  const float u = ui.cssU(), W = float(ui.width()), H = float(ui.height());
  BuildMenuState S;
  S.thumbs = buildThumbs(c_.dev, c_.plat);
  S.money = c_.save->money;
  S.categories = D.categories;
  for (auto& f : D.furniture) S.items.push_back({f.id, f.name, f.category, f.price});
  S.hand = hand_;
  S.pad = c_.input->usingGamepad(); S.vmouse = vmouse_; S.look = !vmouse_ && !wantsFreeMouse();
  S.pointer = vmouse_ ? cursor_ : vec2(-1);
  S.shownFor = c_.now - buildAt_;
  S.denyId = denyId_; S.denyAge = c_.now - denyAt_;
  // the status strip (buildmode.js): what a click does with the piece in hand, why it does not fit, the piece you point at
  if (const FurnitureDef* fd = hand_.empty() ? nullptr : D.furnitureById(hand_)) {
    if (ghostOn_ && !ghostOk_) { S.status = "It doesn't fit there"; S.statusBad = true; }
    else S.status = moving_ >= 0 ? "Click to put it down" : "Click to buy \xC2\xB7 " + fmtMoney(fd->price);
  } else if (hover_ >= 0) {
    const nlohmann::json& ch = c_.save->data("chalet");
    if (ch.contains("furniture") && size_t(hover_) < ch["furniture"].size())
      if (const FurnitureDef* fd = D.furnitureById(ch["furniture"][size_t(hover_)].value("id", std::string())))
        S.status = fd->name + " \xC2\xB7 " + c_.K(Action::Pickup) + " move \xC2\xB7 " + c_.K(Action::Alt) + " sell +" + fmtMoney(int64_t(std::round(fd->price * D.sellRefund)));
  }
  bmScroll_ += (bmTarget_ - bmScroll_) * 0.25f;
  S.scroll = bmScroll_;
  if (wantsFreeMouse()) S.pointer = mouse_;   // (the free mouse points at the column: game.cpp hands it in through update's nav)
  bm_ = drawBuildMenu(ui, S, *c_.input);
  bmTarget_ = std::clamp(bmTarget_, 0.f, bm_.maxScroll);
  if (bmReveal_ && !hand_.empty()) {   // (scrollIntoView: nearest)
    bmReveal_ = false;
    for (size_t i = 0; i < D.furniture.size() && i < bm_.itemSpan.size(); i++) if (D.furniture[i].id == hand_) {
      if (bm_.itemSpan[i].first < bmTarget_) bmTarget_ = bm_.itemSpan[i].first - 6 * u;
      else if (bm_.itemSpan[i].second > bmTarget_ + bm_.viewH - 30 * u) bmTarget_ = bm_.itemSpan[i].second - bm_.viewH + 30 * u;
    }
  }
  // the aim: a white dot (red where the piece does not fit), or the virtual mouse's cursor; with the free mouse its arrow is the aim
  if (wantsFreeMouse()) return;
  const float d = ui.dpr();
  const vec2 c = vmouse_ ? cursor_ : vec2(W / 2, H / 2);
  ui.circle(c.x, c.y, (vmouse_ ? 6.5f : 5.f) * d, vec4(0.02f, 0.05f, 0.1f, 0.45f));
  ui.circle(c.x, c.y, (vmouse_ ? 5.f : 3.5f) * d, !vmouse_ && ghostOn_ && !ghostOk_ ? uiw::tone::accent : ui_color::white);
}

void Chalets::label(Ui& ui, const Camera& cam) {
  if (rooms_.inside() || pending_ >= 0 || !c_.player) return;
  houses_.label(ui, cam, c_.driving && c_.drive ? c_.drive->pos() : c_.player->pos);
}

std::string Chalets::location() const {
  if (!inside()) return "";
  const std::string name = insideHouse_ >= 0 ? c_.data->chalets[size_t(insideHouse_)].name : std::string("Chalet");
  return rooms_.chaletExported() ? name + " \xC2\xB7 " + rooms_.chaletRoomName() : name;
}

std::string Chalets::objective() const {
  if (build_) return "Furnishing " + (insideHouse_ >= 0 ? c_.data->chalets[size_t(insideHouse_)].name : std::string("your chalet")) + " \xC2\xB7 " + std::to_string(furnitureCount()) + (furnitureCount() == 1 ? " piece" : " pieces");
  return "";
}

} // namespace sl
