// `ski_legacy --rig-shots out.png`: the characters on their own (no world), for checking them by eye: your skier
// through the skier rig's poses (standing, walking, running, carving, the tuck, a snowplough, in the air, crashed,
// seated on a chair / a bench / a snowmobile), the outfit bake, and every other character (the six skiers, the eight
// townsfolk) standing, walking and skiing, posed by their own rigs. Writes out_<name>.png.
#include "world/drag_gear.h"
#include "game/pageexport.h"
#include "player/fp_hands.h"
#include "player/skier_rig.h"
#include "player/cabin_driver.h"
#include "player/stick_glove.h"
#include "player/fans_rig.h"
#include "core/log.h"
#include "engine/asset_manager.h"
#include "engine/mesh_kit.h"
#include "engine/renderer.h"
#include "game/people.h"
#include "player/outfits.h"
#include "platform/platform.h"
#include <stb_image_write.h>
#include <cstdlib>
#include <cstring>

namespace sl {
using namespace three;

int rigShots(platform::Platform& plat, gfx::Device& dev, Renderer& renderer, AssetManager& assets, const std::string& png) {
  auto ground = [](double, double, double) { return 0.0; };
  // a snowy floor
  Geo g = boxGeo(60, 0.2f, 60);
  g.translate(0, -0.1f, 0);
  g.col.assign(g.pos.size(), vec3(0.86f, 0.89f, 0.95f));
  Material fm; fm.metallic = 0; fm.roughness = 0.9f; fm.vertexColor = true;
  auto floor = buildModel(dev, {{std::move(g), fm}}, "floor");
  auto shot = [&](const std::string& tag, const dvec3& eye, const dvec3& at, const std::function<void(Renderer&)>& draw) {
    int dw, dh;
    plat.drawableSize(dw, dh);
    renderer.resize(dw, dh);
    Camera cam;
    cam.lookAt(eye, at);
    cam.fovY = 40; cam.nearZ = 0.05f; cam.aspect = float(dw) / float(std::max(1, dh));
    Lighting L;
    renderer.beginFrame(cam, L, at);
    renderer.submitModel(*floor, dvec3(0), mat4(1), nullptr, false);
    draw(renderer);
    renderer.endFrame();
    std::vector<uint8_t> px;
    renderer.readPixels(px);
    std::vector<uint8_t> fl(px.size());
    for (int y = 0; y < dh; y++) std::memcpy(&fl[size_t(y) * dw * 4], &px[size_t(dh - 1 - y) * dw * 4], size_t(dw) * 4);
    size_t dot = png.rfind('.');
    std::string out = (dot == std::string::npos ? png : png.substr(0, dot)) + "_" + tag + ".png";
    if (stbi_write_png(out.c_str(), dw, dh, 4, fl.data(), dw * 4)) SL_INFO("rig-shots: wrote %s", out.c_str());
    plat.swapBuffers();
  };
  // ---- (SKI_LEGACY_RIGSHOTS=people, SKI_LEGACY_WHO=fan_man,skier_red_rigged,...) single people close up: round the body, the face
  // from a metre, eight moments of the walk, the poses of the village (fan_*) or on skis, seated, waiting (the others)
  if (const char* only = std::getenv("SKI_LEGACY_RIGSHOTS"); only && std::string(only) == "people") {
    const char* whoE = std::getenv("SKI_LEGACY_WHO");
    std::string list = whoE ? whoE : "fan_man,fan_woman";
    for (size_t at = 0; at < list.size();) {
      size_t c = list.find(',', at);
      if (c == std::string::npos) c = list.size();
      const std::string nm = list.substr(at, c - at);
      at = c + 1;
      struct Fig { std::shared_ptr<Model> body, skis; Pose pose; dvec3 at; mat4 local; };
      auto drawAll = [](Renderer& r, const std::vector<Fig>& f) {
        for (const Fig& F : f) { if (F.body) r.submitModel(*F.body, F.at, F.local, &F.pose, true); if (F.skis) r.submitModel(*F.skis, F.at, F.local, &F.pose, true); }
      };
      if (nm.rfind("fan_", 0) == 0) {
        std::vector<uint8_t> bytes;
        if (!plat.readFile(assets.modelPath(nm), bytes)) { SL_WARN("rig-shots: no %s", nm.c_str()); continue; }
        auto K = std::make_shared<FanKit>();
        if (!K->build(nm, bytes)) continue;
        auto M = rigModel(assets, nm, ground, nm, std::string());
        K->upload(dev, M ? M->body.get() : nullptr);
        std::vector<std::shared_ptr<FanKit>> kits = {K};
        uint32_t seed = 77;
        FanCrowd crowd;
        crowd.init(kits, 1, [&]() { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); }, {0});
        auto fig = [&](double walk, double wph, double talk, int hold, int carry, double t, dvec3 p, float yaw, int lod) {
          auto& D = crowd.D;
          crowd.calm[0] = 0; crowd.phase[0] = 0; crowd.rate[0] = 1;
          D.walk[0] = float(walk); D.wph[0] = float(wph); D.talk[0] = float(talk); D.hold[0] = uint8_t(hold); D.holdW[0] = hold ? 1.f : 0.f; D.carry[0] = uint8_t(carry);
          D.lookY[0] = 0; D.lookP[0] = 0.02f; crowd.lookY[0] = 0; crowd.lookP[0] = 0;
          crowd.poseDyn(0, t, 0.001);
          Fig F;
          F.body = std::make_shared<Model>(*K->lod[lod]);
          for (auto& m : F.body->materials) m.fanCol = vec4(-1, 0, 0, 1);
          if (carry) F.skis = K->skis[2];
          F.pose.joints.resize(fans::NB);
          for (int b = 0; b < fans::NB; b++) F.pose.joints[size_t(b)] = fans::skinMatrix(crowd.row(0) + b * 12);
          F.at = p; F.local = glm::rotate(mat4(1), yaw, vec3(0, 1, 0));
          return F;
        };
        std::vector<Fig> f;
        const double H = K->height;
        for (int i = 0; i < 5; i++) f.push_back(fig(0, 0, 0, 0, 0, 1.0 + i * 1.3, dvec3((i - 2) * 1.05, 0, 0), float(i * 1.2566 + 0.25), 0));
        shot("p_" + nm + "_1round", dvec3(0, H * 0.62, 3.6), dvec3(0, H * 0.5, 0), [&](Renderer& r) { drawAll(r, f); });
        f.clear(); f.push_back(fig(0, 0, 0, 0, 0, 1, dvec3(-0.36, 0, 0), 0.05f, 0)); f.push_back(fig(0, 0, 0, 0, 0, 1, dvec3(0.36, 0, 0), 0.95f, 0));
        shot("p_" + nm + "_2face", dvec3(0, H * 0.93, 1.25), dvec3(0, H * 0.87, 0), [&](Renderer& r) { drawAll(r, f); });
        f.clear(); for (int i = 0; i < 8; i++) f.push_back(fig(1, i / 8.0, 0, 0, 0, 1, dvec3((i - 3.5) * 0.92, 0, 0), float(PI / 2), 0));
        shot("p_" + nm + "_3walk", dvec3(0, 0.95, 5.2), dvec3(0, H * 0.48, 0), [&](Renderer& r) { drawAll(r, f); });
        f.clear();
        const int hs[7] = {fans::HOLD, fans::PHONE, fans::POINT, fans::POCKET, fans::SHRUG, fans::WATCH, 0};
        for (int i = 0; i < 7; i++) f.push_back(fig(i == 6 ? 1 : 0, 0.3, 0, hs[i], i == 6, 1, dvec3((i - 3) * 1.0, 0, 0), 0.45f, 0));
        shot("p_" + nm + "_4poses", dvec3(0, 1.0, 4.9), dvec3(0, H * 0.5, 0), [&](Renderer& r) { drawAll(r, f); });
        // ---- (Jan 2 2027) standing about: the postures and what the hands do, as the townsfolk (in front) and on the other rig (behind)
        {
          auto put = [&](const float* pal, dvec3 p, float yaw, int lod) {
            Fig F; F.body = std::make_shared<Model>(*K->lod[lod]);
            for (auto& m : F.body->materials) m.fanCol = vec4(-1, 0, 0, 1);
            F.pose.joints.resize(fans::NB);
            for (int b = 0; b < fans::NB; b++) F.pose.joints[size_t(b)] = fans::skinMatrix(pal + b * 12);
            F.at = p; F.local = glm::rotate(mat4(1), yaw, vec3(0, 1, 0));
            f.push_back(F);
          };
          auto set = [&](IdleLife& L, int i) {
            L.begin(5 + uint32_t(i), IdleLife::Grown); L.hold = 1e9; L.sideIn = L.lookIn = L.actIn = 1e9; L.yaw = L.yawTo = 0; L.pitch = L.pitchTo = 0; L.side = L.sideTo = i % 2 ? 0.9 : -0.9;
            L.from = L.to = uint8_t(i < 7 ? i : 0); L.mix = 1;
            if (i >= 7) { L.act = int8_t(i - 7); L.actDur = 4; L.actT = 1.9; }
          };
          auto GG = rigGear(assets, "ski_rental", true);
          std::vector<std::unique_ptr<RigInst>> rigs;
          PeopleKind PK; PK.rig = M; { auto d = std::make_shared<Model>(*M->body); for (Mesh& m : d->meshes) if (m.primitives.size() > 1) m.primitives.resize(1); PK.draw = d; }
          for (int part = 0; part < 2; part++) {
            f.clear(); rigs.clear();
            const int n = part ? 4 : 7;
            for (int j = 0; j < n; j++) {
              const int i = part ? 7 + j : j;
              const dvec3 p((j - (n - 1) / 2.0) * 0.98, 0, 0);
              crowd.life.resize(1); set(crowd.life[0], i);
              crowd.D.walk[0] = crowd.D.talk[0] = crowd.D.holdW[0] = 0; crowd.D.hold[0] = crowd.D.carry[0] = 0; crowd.D.lookY[0] = 0; crowd.D.lookP[0] = 0.02f; crowd.lookY[0] = crowd.lookP[0] = 0;
              crowd.poseDyn(0, 1, 0.05);
              put(crowd.row(0), p, 0.3f, 0);
              auto x = std::make_unique<RigInst>();
              x->rig.init(M, GG, false, false, ground);
              x->rig.giveLife(5, IdleLife::Grown);
              set(x->rig.lifeForTest(), i);
              RigState st; st.heading = 0.3; x->rig.rootPos = V3(p + dvec3(0.45, 0, -1.9));
              for (int q = 0; q < 40; q++) { if (i >= 7) x->rig.lifeForTest().actT = 1.9 - 0.5 + q * 0.0125; x->rig.update(1 / 80.0, st); }
              x->pose_(); rigs.push_back(std::move(x));
            }
            shot("p_" + nm + (part ? "_7hands" : "_6stand"), dvec3(0, 1.15, 5.0), dvec3(0, H * 0.52, -0.6), [&](Renderer& r) { drawAll(r, f); for (auto& x : rigs) drawRig(r, *x, PK, nullptr, 1, true, 3); });
          }
          f.clear(); crowd.life.clear();
          for (int j = 0; j < 10; j++) {   // ---- at the side of a race: claps, over the head, both arms up, waving, a fist; each at two moments
            Watcher w; w.begin(3, nm); w.what = j / 2; w.jumps = true; w.t = 0;
            float pal[fans::NB * 12] = {};
            for (int q = 0; q < 60 + (j % 2) * 9; q++) { w.kTo = 1; w.in = 9; w.pose(*K, 1 / 60.0, 1, true, 0.5, 0, pal); }
            put(pal, dvec3((j % 5 - 2) * 1.25, w.hop, j % 2 ? 0 : -1.7), 0.1f, j % 2);
          }
          shot("p_" + nm + "_8cheer", dvec3(0, 1.3, 5.2), dvec3(0, H * 0.58, -0.6), [&](Renderer& r) { drawAll(r, f); });
        }
        f.clear(); for (int i = 0; i < 3; i++) f.push_back(fig(0.0, 0.3, 0, 0, 0, 1, dvec3((i - 1) * 1.2, 0, 0), 0.4f, i));
        shot("p_" + nm + "_5far", dvec3(0, 1.0, 4.2), dvec3(0, H * 0.5, 0), [&](Renderer& r) { drawAll(r, f); });
        continue;
      }
      // (a rig with its own file name: <who>_rigged or just <who>)
      std::vector<uint8_t> probe;
      const bool own = plat.readFile(assets.modelPath(nm), probe);
      auto M = rigModel(assets, nm, ground, own ? nm : std::string(), own ? std::string() : std::string("-"));
      if (!M) continue;
      PeopleKind K;
      K.rig = M;
      auto d = std::make_shared<Model>(*M->body);
      for (Mesh& m : d->meshes) if (m.primitives.size() > 1) m.primitives.resize(1);
      K.draw = d;
      auto G = rigGear(assets, "ski_rental", true);
      auto pose = [&](RigState st, bool skis, dvec3 p, double frames) {
        auto x = std::make_unique<RigInst>();
        x->rig.init(M, G, true, skis, ground);
        x->rig.setSkisVisible(skis);
        const int n = int(frames);
        for (int fr = 0; fr < n; fr++) {
          V3 fw(std::sin(st.heading), 0, std::cos(st.heading));
          x->rig.rootPos = V3(p) + (st.hasSeat ? V3(0) : fw * (st.speed * (fr - n + 1) / 60.0));
          if (st.hasSeat) st.seat = V3(p);
          x->rig.update(1 / 60.0, st);
        }
        x->pose_();
        return x;
      };
      std::vector<std::unique_ptr<RigInst>> v;
      auto draw = [&](Renderer& r) { for (auto& x : v) drawRig(r, *x, K, G.get(), 1, true); };
      RigState st;
      for (int i = 0; i < 5; i++) { st = {}; st.heading = i * 1.2566 + 0.25; v.push_back(pose(st, false, dvec3((i - 2) * 1.05, 0, 0), 90)); }
      shot("p_" + nm + "_1round", dvec3(0, 1.1, 3.6), dvec3(0, 0.9, 0), draw);
      v.clear(); for (int i = 0; i < 2; i++) { st = {}; st.heading = i ? 0.95 : 0.05; v.push_back(pose(st, false, dvec3(i ? 0.36 : -0.36, 0, 0), 90)); }
      shot("p_" + nm + "_2face", dvec3(0, 1.66, 1.25), dvec3(0, 1.56, 0), draw);
      v.clear(); for (int i = 0; i < 8; i++) { st = {}; st.mode = RigMode::Walk; st.speed = 1.35; st.heading = PI / 2; v.push_back(pose(st, false, dvec3((i - 3.5) * 0.92, 0, 0), 70 + i * 8)); }
      shot("p_" + nm + "_3walk", dvec3(0, 0.95, 5.2), dvec3(0, 0.86, 0), draw);
      v.clear();
      const double leans[4] = {0, 0.55, -0.55, 0};
      for (int i = 0; i < 4; i++) { st = {}; st.mode = RigMode::Ski; st.speed = i == 3 ? 20 : 11; st.lean = leans[i]; st.crouch = 0.3 + std::fabs(leans[i]) * 0.25; st.tuck = i == 3; st.heading = 0.45; v.push_back(pose(st, true, dvec3((i - 1.5) * 1.9, 0, 0), 120)); }
      shot("p_" + nm + "_4ski", dvec3(0, 1.2, 5.6), dvec3(0, 0.7, 0), draw);
      v.clear();
      for (int i = 0; i < 4; i++) {
        st = {}; st.heading = 0.5;
        if (i == 0) { st.mode = RigMode::Sit; st.hasSeat = true; }
        else if (i == 1) { st.mode = RigMode::Idle; st.wave = true; }
        else if (i == 2) { st.mode = RigMode::Walk; st.speed = 3.6; }
        else { st.mode = RigMode::Fall; st.hasFall = true; st.fall.roll = PI / 2; st.hasNormal = true; st.normal = V3(0, 1, 0); }
        v.push_back(pose(st, false, dvec3((i - 1.5) * 1.5, i == 0 ? 0.5 : 0, 0), 110));
      }
      shot("p_" + nm + "_5poses", dvec3(0, 1.2, 4.6), dvec3(0, 0.8, 0), draw);
    }
    return 0;
  }
  // ---- (SKI_LEGACY_RIGSHOTS=skiclips) the animator's clips (player/ski_clips.h) as contact sheets: carving left and
  // right, standing on skis, a jump, a 360, walking, running; SKI_LEGACY_JUMPVIEW=front / back for the other sides
  if (const char* only = std::getenv("SKI_LEGACY_RIGSHOTS"); only && std::string(only) == "skiclips") {
    const char* who = std::getenv("SKI_LEGACY_RIGCHAR");
    auto M = rigModel(assets, who ? who : "skier_red", ground);
    auto G = rigGear(assets, "ski_rental", true);
    if (!M) return 1;
    PeopleKind K;
    K.rig = M; K.draw = M->body;
    const char* view = std::getenv("SKI_LEGACY_JUMPVIEW");
    const std::string vw = view ? view : "side";
    struct Seq { const char* name; double len, every; };
    const Seq seqs[] = {{"carve", 6.0, 0.25}, {"idle", 4.0, 0.5}, {"jump", 2.6, 0.1}, {"spin", 2.6, 0.1}, {"walk", 1.6, 0.1}, {"run", 0.8, 0.05},
      {"glide", 6.0, 0.4}, {"short", 3.4, 0.1}, {"bumps", 1.7, 0.1}, {"push", 1.7, 0.1}};
    // (SKI_LEGACY_SLOPE=15: down a slope of so many degrees, as the pistes are, instead of along the flat)
    const char* slopeE = std::getenv("SKI_LEGACY_SLOPE");
    const double slope = slopeE ? std::atof(slopeE) * PI / 180 : 0, slopeT = std::tan(slope);
    const bool fpv = vw == "fp";   // (through your own eyes, about as Player::updateFirstPerson frames it)
    FpHands hands;
    if (fpv) { hands.load(dev, assets); hands.setColours(vec3(0.02f, 0.022f, 0.026f), vec3(0.62f, 0.02f, 0.015f)); }
    for (const Seq& q : seqs) {
      const std::string nm = q.name;
      if (const char* only2 = std::getenv("SKI_LEGACY_SEQ"); only2 && ("," + std::string(only2) + ",").find("," + nm + ",") == std::string::npos) continue;
      const bool onFoot = nm == "walk" || nm == "run";
      RigInst x;
      const double bumpA = nm == "bumps" ? 0.13 : 0;
      x.rig.init(M, G, true, true, [slopeT, onFoot, bumpA](double gx, double, double) { return onFoot ? 0.0 : -gx * slopeT + bumpA * std::sin(gx * 0.9); });
      x.rig.setSkisVisible(!onFoot);
      x.rig.setCarry(false);
      const double heading = PI / 2, dt = 1 / 120.0;
      double t = -1.0, y = 0, vy = 0, px = 0, spin = 0;
      bool air = false, launched = false;
      V3 popP[5], popV[5];
      double popMax[5] = {0, 0, 0, 0, 0}, popT[5] = {0, 0, 0, 0, 0};
      for (int k = 0; k < 5; k++) popP[k] = popV[k] = V3(0);
      std::vector<std::vector<uint8_t>> tiles;
      int tw = 0, th = 0, nextShot = 0;
      while (t < q.len + 1e-6) {
        RigState st;
        st.heading = heading;
        double speed = 0;
        if (nm == "carve") {   // straight, into a left turn and out, into a right turn and out
          st.mode = RigMode::Ski; speed = 12;
          const double a = t < 0.5 ? 0 : t < 3 ? -std::sin((t - 0.5) / 2.5 * PI) : t < 3.5 ? 0 : std::sin((t - 3.5) / 2.5 * PI);
          st.hasEdge = true; st.edge = a; st.lean = a;
        } else if (nm == "glide") {   // from a standstill up to 90 km/h, straight
          st.mode = RigMode::Ski; speed = std::max(0.0, t) / 6 * 25; st.hasEdge = true;
        } else if (nm == "short") {   // quick short turns at 55 km/h, a pole plant at every change
          st.mode = RigMode::Ski; speed = 15; st.hasEdge = true;
          st.edge = 0.85 * std::sin(t * 2 * PI / 1.7); st.lean = st.edge;
          const double was = 0.85 * std::sin((t - dt) * 2 * PI / 1.7);
          if ((was > 0) != (st.edge > 0)) x.rig.startPolePlant(st.edge > 0 ? 1 : 0, V3(1, 0, 0), V3(0, 0, 1));
        } else if (nm == "bumps") { st.mode = RigMode::Ski; speed = 13; st.hasEdge = true; }
        else if (nm == "push") { st.mode = RigMode::Ski; speed = 2; st.tuck = true; }
        else if (nm == "idle") { st.mode = RigMode::Ski; }
        else if (nm == "jump" || nm == "spin") {   // the charge from 0 for 0.5 s, 1 s in the air, the landing
          st.mode = RigMode::Ski; speed = 10;
          if (t >= 0 && !launched) { if (t >= 0.5) { launched = true; air = true; vy = 4.9; } else st.charge = t / 0.5; }
          if (air) { y += vy * dt; vy -= 9.81 * dt; if (y <= 0) { y = 0; air = false; } }
          st.air = air;
          if (nm == "spin" && air) { st.spinVel = 2 * PI; spin += st.spinVel * dt; }
          st.heading = heading + spin;
        } else { st.mode = RigMode::Walk; speed = nm == "walk" ? 1.2 : 4.2; }
        st.speed = speed;
        if (fpv) { st.fp = 1; x.rig.setHeadHidden(true); }
        px += speed * dt;
        const double gy = onFoot ? 0 : -px * slopeT + bumpA * std::sin(px * 0.9);
        if (!onFoot && !st.air) { const double g1 = -slopeT + bumpA * 0.9 * std::cos(px * 0.9); st.hasNormal = true; st.normal = normalize(V3(-g1, 1, 0)); }
        x.rig.rootPos = V3(px, y + gy, 0);
        x.rig.rootHeading = st.heading;
        x.rig.update(dt, st);
        // (SKI_LEGACY_POPS: no pictures, but where a hand, the head or the hips change their speed in one frame by more
        // than a body can: a pop in the animation. m/s per 1/120 s, against the skis)
        static const bool pops = std::getenv("SKI_LEGACY_POPS") != nullptr;
        if (pops) {
          static const RigModel::B part[5] = {RigModel::hips, RigModel::head, RigModel::lHand, RigModel::rHand, RigModel::lLeg};
          static const char* pn[5] = {"hips", "head", "left hand", "right hand", "left knee"};
          for (int k = 0; k < 5; k++) {
            const V3 at = x.rig.bonePos(part[k]) - x.rig.rootPos, v = (at - popP[k]) / dt;
            const double j = t > -0.7 ? glm::length(v - popV[k]) : 0;
            if (j > popMax[k]) { popMax[k] = j; popT[k] = t; }
            popP[k] = at; popV[k] = v;
            if (t + dt >= q.len + 1e-6) SL_INFO("[pops] %-6s %-10s %.3f m/s at %.2f s", q.name, pn[k], popMax[k], popT[k]);
          }
          t += dt;
          continue;
        }
        const three::Q fq = three::mul(three::mul(three::axisAngle(V3(0, 1, 0), st.heading + PI), three::axisAngle(V3(1, 0, 0), onFoot ? -0.05 : -0.367)), three::axisAngle(V3(0, 0, 1), std::clamp(-st.edge * 0.34, -0.28, 0.28)));
        if (fpv) {
          if (nm == "carve" && std::fabs(t - 3.3) < dt * 0.6) x.rig.startPolePlant(1, V3(1, 0, 0), V3(0, 0, 1));
          SkierRig::FpViewState fs;
          fs.skiing = !onFoot; fs.foot = onFoot; fs.air = air; fs.speed = speed; fs.edge = st.edge; fs.charge = st.charge; fs.rough = 0.25;
          x.rig.updateFpView(dt, x.rig.eyeStable - (onFoot ? V3(0) : V3(std::sin(st.heading), 0, std::cos(st.heading)) * 0.85), fq, fs, hands.armsLoaded());
        }
        t += dt;
        const double shotT = nextShot * q.every;
        if (t < shotT - 1e-6 || shotT > q.len + 1e-6) continue;
        const int reps = nextShot++ == 0 ? 6 : 1;
        x.pose_();
        const dvec3 c(px, 0.45 + gy, 0);
        const bool wide = nm == "jump" || nm == "spin";
        const dvec3 eye = vw == "front" ? c + dvec3(5.2, 0.9, 0.6) : vw == "back" ? c + dvec3(-5.2, 1.2, 0.6) : c + dvec3(0, 0.75, 5.6);
        int dw, dh;
        plat.drawableSize(dw, dh);
        renderer.resize(dw, dh);
        Camera cam;
        cam.lookAt(eye, c + dvec3(0, wide ? 0.95 : 0.45, 0));
        cam.fovY = wide ? 40 : 25; cam.nearZ = 0.05f; cam.aspect = float(dw) / float(std::max(1, dh));
        if (fpv) { cam.pos = dvec3(x.rig.eyeStable) - (onFoot ? dvec3(0) : dvec3(std::sin(st.heading), 0, std::cos(st.heading)) * 0.85); cam.basis = mat3(glm::mat3_cast(fq)); cam.fovY = 78; }
        Lighting L;
        for (int rep = 0; rep < reps; rep++) {
          renderer.beginFrame(cam, L, c);
          renderer.submitModel(*floor, dvec3(px, gy, 0), mat4(glm::mat3_cast(glm::angleAxis(float(-slope), vec3(0, 0, 1)))), nullptr, false);
          if (!fpv) drawRig(renderer, x, K, G.get(), 1, true);
          else for (int k = 0; k < 2 && !onFoot; k++) renderer.submitModel(*G->ski, dvec3(0), mat4(three::compose(x.rig.skis[k].p, x.rig.skis[k].q, V3(1)) * G->skiFit), nullptr, true);
          if (fpv) hands.submit(renderer, x.rig.fpView, G.get());
          renderer.endFrame();
        }
        std::vector<uint8_t> px8;
        renderer.readPixels(px8);
        plat.swapBuffers();
        const int x0 = fpv ? 0 : dw / 4, cw = fpv ? dw : dw / 2;
        tw = cw / 2; th = dh / 2;
        std::vector<uint8_t> tile(size_t(tw) * size_t(th) * 4);
        for (int ty = 0; ty < th; ty++)
          for (int tx = 0; tx < tw; tx++)
            for (int k = 0; k < 4; k++) {
              int sum = 0;
              for (int oy = 0; oy < 2; oy++)
                for (int ox = 0; ox < 2; ox++) sum += px8[(size_t(dh - 1 - (ty * 2 + oy)) * size_t(dw) + size_t(x0 + tx * 2 + ox)) * 4 + size_t(k)];
              tile[(size_t(ty) * size_t(tw) + size_t(tx)) * 4 + size_t(k)] = uint8_t(sum / 4);
            }
        tiles.push_back(std::move(tile));
      }
      const int cols = fpv ? 5 : 9, rows = int((tiles.size() + cols - 1) / cols);
      const size_t rowB = size_t(tw) * cols * 4;
      std::vector<uint8_t> sheet(rowB * size_t(th) * size_t(rows), 40);
      for (size_t k = 0; k < tiles.size(); k++) {
        const size_t cx = k % cols, cy = k / cols;
        for (int ty = 0; ty < th; ty++) std::memcpy(&sheet[(cy * size_t(th) + size_t(ty)) * rowB + cx * size_t(tw) * 4], &tiles[k][size_t(ty) * size_t(tw) * 4], size_t(tw) * 4);
        for (int ty = 0; ty < th; ty++) { const size_t o = (cy * size_t(th) + size_t(ty)) * rowB + cx * size_t(tw) * 4; sheet[o] = sheet[o + 1] = sheet[o + 2] = 20; }
      }
      const size_t dot = png.rfind('.');
      const std::string out = (dot == std::string::npos ? png : png.substr(0, dot)) + "_clips_" + q.name + "_" + vw + ".png";
      if (!tiles.empty() && stbi_write_png(out.c_str(), tw * cols, th * rows, 4, sheet.data(), int(rowB))) SL_INFO("rig-shots: wrote %s (%zu frames)", out.c_str(), tiles.size());
    }
    return 0;
  }
  // ---- (SKI_LEGACY_RIGSHOTS=body) the poses that are not the animator's, close up, each over time and from two sides:
  // standing about, walking, sitting on a chairlift / a bench / a snowmobile, the snowplough, a hockey stop, the three
  // grabs, lying after a crash and getting up. SKI_LEGACY_BODY=sit,bench: only those. out_body_<name>.png
  // SKI_LEGACY_RIGSHOTS=shapes: everybody on skis, close: a column per move (straight, both turns, hard turns, a pole
  // plant, the brake, the plough, in the air, the landing), a row per copy of the body (near, beyond 18 m, and the stands'
  // crowds'). SKI_LEGACY_SHAPES=spin: a 360 and its landing, a moment per column; =fall: a fall and getting up again
  if (const char* only = std::getenv("SKI_LEGACY_RIGSHOTS"); only && std::string(only) == "shapes") {
    const double STEP = 2.6, WIDE = 1.75;
    auto floors = [=](double, double, double y) { return std::floor(y / STEP + 0.35) * STEP; };
    auto G = rigGear(assets, "ski_sport", true);
    const char* who = std::getenv("SKI_LEGACY_WHO");
    std::string W = who ? who : "own_blue,own_red,own_green,own_orange";
    W += ",";
    struct Move { const char* name; double lean, skid, plow, v, plant, air; bool tuck; };
    static const Move MV[] = {{"straight", 0, 0, 0, 12, -1, -1, false}, {"left", -0.55, 0, 0, 13, -1, -1, false}, {"right", 0.55, 0, 0, 13, -1, -1, false}, {"hard left", -1, 0, 0, 20, -1, -1, false},
      {"hard right", 1, 0, 0, 20, -1, -1, false}, {"pole", 0.2, 0, 0, 12, 0.12, -1, false}, {"brake", 0.1, 1.1, 0, 9, -1, -1, false}, {"plough", 0, 0, 1, 3, -1, -1, false},
      {"tuck", 0, 0, 0, 25, -1, -1, true}, {"air", 0, 0, 0, 14, -1, 0.35, false}, {"land", 0, 0, 0, 14, -1, 1.02, false}};
    const char* set = std::getenv("SKI_LEGACY_SHAPES");
    const bool spinS = set && !std::strcmp(set, "spin"), fallS = set && !std::strcmp(set, "fall");
    static const double AT[] = {-0.02, 0.1, 0.25, 0.4, 0.55, 0.7, 0.85, 0.93, 0.98, 1.05, 1.25}, FT[] = {0.12, 0.4, 0.9, 1.35, 1.5, 2.0, 2.45, 2.75, 3.05, 3.4, 3.75};
    for (size_t at = 0; at < W.size();) {
      const size_t e = W.find(',', at);
      const std::string id = W.substr(at, e - at);
      at = e + 1;
      if (id.empty()) continue;
      const bool own = id.rfind("own_", 0) == 0, fan = id.rfind("fan_", 0) == 0;
      auto M = rigModel(assets, id, floors, own ? "skier_" + id : fan ? id : id + "_rigged", own || fan ? "" : id + "_anims");
      if (!M) continue;
      std::vector<std::unique_ptr<RigInst>> xs;
      std::vector<PeopleKind> ks(3);
      for (int c = 0; c < 3; c++) {
        auto d = std::make_shared<Model>(*M->body);
        for (Mesh& m : d->meshes) if (m.primitives.size() > size_t(c)) { Primitive pr = m.primitives[size_t(c)]; m.primitives.assign(1, pr); }
        ks[size_t(c)].rig = M; ks[size_t(c)].draw = d;
      }
      const size_t NM = std::size(MV);
      for (int c = 0; c < 3; c++) for (size_t k = 0; k < NM; k++) {
        const Move& m = MV[k];
        auto x = std::make_unique<RigInst>();
        x->rig.init(M, G, true, true, floors);
        x->rig.snapPose();
        const V3 at0((double(k) - double(NM - 1) / 2) * WIDE, (2 - c) * STEP, 0);
        const int F = 100;
        for (int f = 0; f <= F; f++) {
          RigState st;
          st.mode = RigMode::Ski; st.heading = 0; st.speed = m.v; st.lean = m.lean * std::min(1.0, f / 40.0); st.hasEdge = true; st.edge = st.lean * 0.8;
          st.skid = m.skid * std::min(1.0, f / 40.0); st.plow = m.plow; st.tuck = m.tuck; st.crouch = std::min(0.8, 0.26 + std::fabs(st.lean) * 0.25 + m.v * 0.008);
          st.hasNormal = true; st.normal = normalize(V3(0, 1, 0.25));
          V3 p = at0;
          if (m.air >= 0) { const double T = 0.9, t = m.air - (F - f) / 60.0; if (t > 0 && t < T) { st.air = true; p.y += 4.9 * t * (T - t); } }
          if (spinS) {
            const double T = 0.9, t = AT[k] - (F - f) / 60.0;
            st.lean = st.edge = 0; st.speed = 14; st.skid = st.plow = 0; st.tuck = false; p = at0;
            st.charge = t > -0.3 && t <= 0 ? (t + 0.3) / 0.3 : 0;
            if (t > 0) st.heading = 2 * PI * std::min(1.0, t / T);
            if (t > 0 && t < T) { st.air = true; st.spinVel = 2 * PI / T; p.y += 4.9 * t * (T - t); }
          } else if (fallS) {
            const double t = FT[k] - (F - f) / 60.0, u = three::clamp((t - 2.2) / 1.6, 0.0, 1.0);
            st.lean = st.edge = 0; st.speed = 10; st.skid = st.plow = 0; st.tuck = false; p = at0;
            if (t > 0) {
              st.mode = RigMode::Fall; st.hasFall = true; st.fallSide = 1; st.fallT = t < 1.4 ? t : 3; st.flail = t < 1.4 ? 1 : 0;
              st.fall.roll = PI / 2 * three::clamp(t / 0.35, 0.0, 1.0) * (1 - smoothT(u, 0, 0.62)); st.fall.getUp = u;
            }
          }
          x->rig.rootPos = p;
          if (m.plant >= 0 && !spinS && !fallS && f == F - int(m.plant / 1 * 60)) x->rig.startPolePlant(1, V3(0, 0, 1), V3(-1, 0, 0));
          x->rig.update(1 / 60.0, st);
        }
        x->pose_();
        xs.push_back(std::move(x));
      }
      auto draw = [&](Renderer& r) { for (size_t i = 0; i < xs.size(); i++) drawRig(r, *xs[i], ks[i / NM], G.get(), 1, false); };
      for (int v = 0; v < 3; v++) {
        const double a = v == 0 ? 2.75 : v == 1 ? 0.35 : 1.75;   // (from behind, from ahead, from the side)
        const dvec3 c(0, STEP + 0.75, 0), eye = c + dvec3(std::sin(a) * 30, 3.5, std::cos(a) * 30);
        for (int rep = 0; rep < 2; rep++) {
          int dw, dh;
          plat.drawableSize(dw, dh);
          renderer.resize(dw, dh);
          Camera cam;
          cam.lookAt(eye, c);
          cam.fovY = 16.5f; cam.nearZ = 0.5f; cam.aspect = float(dw) / float(std::max(1, dh));
          Lighting L;
          renderer.beginFrame(cam, L, c);
          draw(renderer);
          renderer.endFrame();
        }
        std::vector<uint8_t> px;
        renderer.readPixels(px);
        int dw, dh;
        plat.drawableSize(dw, dh);
        std::vector<uint8_t> fl(px.size());
        for (int y = 0; y < dh; y++) std::memcpy(&fl[size_t(y) * size_t(dw) * 4], &px[size_t(dh - 1 - y) * size_t(dw) * 4], size_t(dw) * 4);
        const std::string out = png.substr(0, png.rfind('.')) + "_" + id + (v == 0 ? "_back" : v == 1 ? "_front" : "_side") + ".png";
        if (stbi_write_png(out.c_str(), dw, dh, 4, fl.data(), dw * 4)) SL_INFO("rig-shots: wrote %s", out.c_str());
        plat.swapBuffers();
      }
    }
    return 0;
  }
  if (const char* only = std::getenv("SKI_LEGACY_RIGSHOTS"); only && std::string(only) == "body") {
    const char* whoE = std::getenv("SKI_LEGACY_RIGCHAR");
    const char* pickE = std::getenv("SKI_LEGACY_BODY");
    const bool ownEyes = std::getenv("SKI_LEGACY_BODYEYE") != nullptr;   // (looking down at yourself in first person instead: 46 and 69 degrees)
    const std::string pick = pickE ? "," + std::string(pickE) + "," : "";
    auto M = rigModel(assets, whoE ? whoE : "skier_red", ground);
    auto G = rigGear(assets, "ski_rental", true);
    if (!M) return 1;
    CabinDriver driver;
    if (driver.load(renderer.device(), assets)) { StickGlove::shared().take(driver); StickGlove::shared().prepare(*M); }
    PeopleKind K;
    K.rig = M; K.draw = M->body;
    // name, the time of the first picture, the time between two, skis on the feet, carried, the state at time t
    // (n: how many pictures. on < 0: `carry` the whole time; else carried from that second on, or up to it when `carry`)
    struct Seq { const char* name; double t0, every; bool skis, carry; std::function<void(double, RigState&, V3&)> f; int n = 8; double flips = -1; };
    auto onSkis = [](RigState& s) { s.mode = RigMode::Ski; s.hasEdge = true; s.crouch = 0.16; };
    const std::vector<Seq> seqs = {
      // the skis taken off, put on (Player::SKIS_OFF_T / SKIS_ON_T), a chairlift: sitting down, the bar closed and opened, getting up; the button lift
      {"skisoff", 0.7, 0.26, true, false, [=](double t, RigState& s, V3&) { if (t < 0.7 + 5.6) { onSkis(s); if (t > 0.7) { s.change = (t - 0.7) / 5.6; s.changeOff = true; } } else s.mode = RigMode::Idle; }, 24, 0.7 + 5.6},
      {"skison", 0.6, 0.21, true, true, [=](double t, RigState& s, V3&) { if (t < 0.7) { s.mode = RigMode::Idle; return; } onSkis(s); if (t < 0.7 + 4.3) { s.change = (t - 0.7) / 4.3; s.changeOff = false; } }, 24, 0.7},
      {"chair", 0.8, 0.30, true, false, [=](double t, RigState& s, V3& p) { p.y = 0.62; if (t < 1.0 || t > 7.0) { p.y = 0; p.z = t < 1 ? 0.42 : 0.55; onSkis(s); return; } s.mode = RigMode::Sit; s.dangle = true; s.hasSeat = true; s.ease = true; s.seat = p; s.bar = smoothT(t, 2.6, 3.6) * (1 - smoothT(t, 5.2, 6.2)); }, 24},
      {"tow", 0.8, 0.30, true, false, [=](double t, RigState& s, V3& p) { onSkis(s); s.speed = t > 2 ? 2.4 : 0; p.z = t > 2 ? 2.4 * (t - 2) : 0; s.tow = smoothT(t, 1.4, 2.1) * (1 - smoothT(t, 5.6, 6.1)); s.polesOne = t > 1 && t < 5.6; s.crouch = 0.1; }, 24},
      {"skiing", 1.0, 0.30, true, false, [=](double t, RigState& s, V3& p) { onSkis(s); s.speed = 13; p.z = 13 * t; s.lean = 0.75 * std::sin(t * 1.9); s.edge = s.lean * 0.8; s.crouch = std::min(0.8, 0.26 + std::fabs(s.lean) * 0.25 + 0.1); s.tuck = t > 5.4 && t < 7; }, 24},
      {"stand", 1.5, 1.7, false, false, [](double, RigState& s, V3&) { s.mode = RigMode::Idle; }},
      {"wave", 0.6, 0.12, false, true, [](double, RigState& s, V3&) { s.mode = RigMode::Idle; s.wave = true; }},
      {"walk", 1.5, 0.14, false, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Walk; s.speed = 1.5; p.z = 1.5 * t; }},
      {"jog", 1.5, 0.1, false, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Walk; s.speed = 4.2; p.z = 4.2 * t; }},
      {"aside", 1.5, 0.14, false, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Walk; s.speed = 1.5; s.faces = true; s.drift = PI / 2; p.x = -1.5 * t; }},
      {"backwards", 1.5, 0.14, false, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Walk; s.speed = 1.5; s.faces = true; s.drift = PI; p.z = -1.5 * t; }},
      {"round", 0.6, 0.18, false, false, [](double t, RigState& s, V3&) { s.mode = RigMode::Idle; s.faces = true; s.heading = std::clamp(t - 0.7, 0.0, 1.4) * 1.3; }},
      {"sit", 1.5, 1.9, true, false, [](double, RigState& s, V3& p) { s.mode = RigMode::Sit; s.dangle = true; s.hasSeat = true; p.y = 0.9; s.seat = p; }},
      {"bench", 1.5, 1.9, false, false, [](double, RigState& s, V3& p) { s.mode = RigMode::Sit; s.hasSeat = true; p.y = 0.48; s.seat = p; s.hasBench = true; s.bench.back = -0.3; s.bench.front = 0.26; s.bench.floorY = 0; s.bench.recline = 0.15; }},
      {"sled", 1.5, 1.9, false, true, [](double t, RigState& s, V3& p) { s.mode = RigMode::Sit; s.hasSeat = true; p.y = 0.75; s.seat = p; s.hasSled = true; s.sled.grip = V3(0.32, 0.3, 0.62); s.sled.foot = V3(0.24, -0.42, 0.22); s.sled.pivot = 0.55; s.sled.turn = 0.45; s.sled.steer = std::sin(t); }},
      {"plow", 1.5, 0.6, true, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Ski; s.speed = 4; s.plow = 1; s.crouch = 0.3; s.hasEdge = true; p.z = 4 * t; }},
      {"stop", 0.6, 0.15, true, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Ski; const double k = smoothT(t, 0.6, 0.85); s.speed = 9 * (1 - smoothT(t, 0.7, 1.7)); s.skid = 1.25 * k; s.hasEdge = true; s.edge = -0.45 * k; s.lean = s.edge; s.crouch = 0.2 + 0.2 * k; p.z = 6 * std::min(t, 1.2); }},
      {"mute", 1.0, 0.14, true, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Ski; s.speed = 12; s.air = true; p.y = 2.5; s.grabType = GrabType::Mute; s.grab = smoothT(t, 1.0, 1.25) * (1 - smoothT(t, 1.7, 1.9)); }},
      {"safety", 1.0, 0.14, true, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Ski; s.speed = 12; s.air = true; p.y = 2.5; s.grabType = GrabType::Safety; s.grab = smoothT(t, 1.0, 1.25) * (1 - smoothT(t, 1.7, 1.9)); }},
      {"japan", 1.0, 0.14, true, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Ski; s.speed = 12; s.air = true; p.y = 2.5; s.grabType = GrabType::Japan; s.grab = smoothT(t, 1.0, 1.25) * (1 - smoothT(t, 1.7, 1.9)); }},
      {"fall", 0.9, 0.25, true, false, [](double t, RigState& s, V3& p) { if (t < 0.9) { s.mode = RigMode::Ski; s.speed = 10; p.z = 0; return; }
        const double u = t - 0.9; s.mode = RigMode::Fall; s.hasFall = true; s.fallSide = 1; s.fallT = u / 0.6; s.flail = 0.7 * (1 - smoothT(u, 0.2, 0.9)); s.fall.roll = PI / 2 * smoothT(u, 0, 0.6); }},
      {"belly", 0.9, 0.2, true, false, [](double t, RigState& s, V3& p) { s.mode = RigMode::Fall; s.hasFall = true; s.fallSide = 1; s.fallT = 3; s.fall.pitch = PI / 2; p.z = 8 * t; }},
      {"getup", 0.5, 0.2, true, false, [](double t, RigState& s, V3&) { s.mode = RigMode::Fall; s.hasFall = true; s.fallSide = 1; s.fallT = 3; const double g = std::min(1.0, std::max(0.0, (t - 0.5) / 1.3)); s.fall.getUp = g; s.fall.roll = PI / 2 * (1 - smoothT(g, 0.1, 0.75)); }},
    };
    int dw, dh;
    plat.drawableSize(dw, dh);
    renderer.resize(dw, dh);
    const int cols = 8, cw = dh * 2 / 3, tw = cw / 2, th = dh / 2;   // (each picture the middle of the frame, halved)
    bool warm = false;
    for (const Seq& q : seqs) {
      if (!pick.empty() && pick.find("," + std::string(q.name) + ",") == std::string::npos) continue;
      RigInst x;
      x.rig.init(M, G, true, true, ground);
      x.rig.setSkisVisible(q.skis || q.carry);
      x.rig.setCarry(q.carry);
      const size_t rowB = size_t(tw) * cols * 4;
      std::vector<uint8_t> sheet(rowB * size_t(th) * 2 * size_t(q.n / cols), 40);
      const double dt = 1 / 120.0;
      int shotN = 0, tick = 0;
      // (SKI_LEGACY_RIGDUMP=<folder>/: the whole movement as well, 15 a second, for the test page's clips)
      const char* dumpTo = std::getenv("SKI_LEGACY_RIGDUMP");
      pageexport::RigDump dump;
      if (dumpTo) { dump.init = true; dump.f = std::fopen((std::string(dumpTo) + q.name + ".rig").c_str(), "wb"); }
      for (double t = 0; shotN < q.n; t += dt) {
        if (q.flips >= 0) x.rig.setCarry(t >= q.flips ? !q.carry : q.carry);
        RigState st;
        V3 p(0);
        st.hasNormal = true;
        q.f(t, st, p);
        if (ownEyes) { st.fp = 1; st.fpBody = st.mode != RigMode::Ski; st.faces = st.fpBody && !st.hasBench; st.ownSeat = st.hasBench; x.rig.setHeadHidden(true); }
        x.rig.rootPos = p;
        x.rig.update(dt, st);
        if (dump.f && tick++ % 8 == 0) {
          x.pose_();
          mat4 S[2], P[2];
          const V3 o = x.rig.rootPos;
          for (int k = 0; k < 2; k++) { S[k] = mat4(three::compose(x.rig.skis[k].p - o, x.rig.skis[k].q, V3(1)) * G->skiFit); P[k] = mat4(three::compose(x.rig.poles[k].p - o, x.rig.poles[k].q, V3(1)) * G->poleFit); }
          dump.frame(t, dvec3(o), mat4(three::compose(V3(0), x.rig.rootQuat(), V3(1))), x.pose.joints, x.rig.skis[0].visible, S, x.rig.poles[0].visible, P);
        }
        if (t < q.t0 + shotN * q.every) continue;
        x.pose_();
        const dvec3 c(p.x, p.y > 1.5 ? p.y - 0.1 : p.y > 0.3 ? p.y - 0.75 : 0, p.z);
        for (int view = 0; view < 2; view++) {
          Camera cam;
          cam.lookAt(c + (view == 0 ? dvec3(1.5, 1.35, 3.1) : dvec3(3.4, 1.1, 0.1)), c + dvec3(0, 0.88, 0));
          cam.fovY = 38; cam.nearZ = 0.05f; cam.aspect = float(dw) / float(std::max(1, dh));
          if (ownEyes) {   // (Player::updateFirstPerson's eye when you look down)
            static const std::pair<double, double> PV = [] { double a = -0.8, b = -1.2; if (const char* e = std::getenv("SKI_LEGACY_EYEPITCH")) std::sscanf(e, "%lf,%lf", &a, &b); return std::pair<double, double>(a, b); }();
            const double pitch = view == 0 ? PV.first : PV.second;
            auto ss = [](double a, double b, double v) { const double k = std::clamp((v - a) / (b - a), 0.0, 1.0); return k * k * (3 - 2 * k); };
            const double nod = ss(0.45, 1.4, -pitch), k = ss(0.55, 1.25, -pitch), back = st.mode == RigMode::Ski ? 0.85 * (1 - ss(0.5, 1.15, -pitch)) : 0;
            static const double fk = std::getenv("SKI_LEGACY_EYEFWD") ? std::atof(std::getenv("SKI_LEGACY_EYEFWD")) : 1;   // (how much of the way forward)
            static const std::pair<double, double> YV = [] { double a = 0, b = 0; if (const char* e = std::getenv("SKI_LEGACY_EYEYAW")) std::sscanf(e, "%lf,%lf", &a, &b); return std::pair<double, double>(a, b); }();   // (the head turned)
            const double yaw = view == 0 ? YV.first : YV.second;
            const double hd = st.heading;
            const double ahead = (0.085 * nod + 0.16 * k) * fk - back;
            cam.pos = dvec3(x.rig.eyeStable) + dvec3(std::sin(hd) * ahead, -0.03 * nod - 0.05 * k, std::cos(hd) * ahead);
            cam.basis = mat3(glm::mat3_cast(three::mul(three::axisAngle(V3(0, 1, 0), PI + st.heading + yaw), three::axisAngle(V3(1, 0, 0), pitch))));
            cam.fovY = 74;
          }
          // (SKI_LEGACY_BODYHAND=1: the left fist from close by, on a button lift's real stick)
          static const bool handShot = std::getenv("SKI_LEGACY_BODYHAND") != nullptr;
          static std::shared_ptr<Model> stickM = handShot ? assets.model("lift/drag_seat") : nullptr;
          mat4 SM(1); dvec3 stickAt(0);
          if (handShot) {
            V3 at, along, ahead, dn(0);
            const V3 fw(std::sin(st.heading), 0, std::cos(st.heading)), low = x.rig.stickSpot(fw, st.normal, 0, dn);
            const vec3 yy = -vec3(dn), xx = glm::normalize(glm::cross(yy, vec3(fw) + vec3(0, 0.0001f, 0))), zz = glm::cross(xx, yy);
            SM = mat4(vec4(xx, 0), vec4(yy, 0), vec4(zz, 0), vec4(0, 0, 0, 1)); stickAt = dvec3(low - dn * draggear::STICK);
            if (!ownEyes && x.rig.fist(0, at, along, ahead)) {
              const dvec3 to = dvec3(at), side(fw.z, 0, -fw.x), f(fw.x, 0, fw.z);   // (side: to the skier's left)
              cam.lookAt(to + (view == 0 ? side * 0.9 + f * 0.75 + dvec3(0, 0.22, 0) : f * 0.9 - side * 0.75 + dvec3(0, 0.18, 0)), to + dvec3(0, -0.02, 0) - f * 0.06);
              cam.fovY = view == 0 ? 26 : 26;
            }
          }
          Lighting L;
          for (int rep = 0; rep < (warm ? 1 : 6); rep++) {
            renderer.beginFrame(cam, L, c);
            renderer.submitModel(*floor, dvec3(0, 0, c.z), mat4(1), nullptr, false);
            if (stickM && st.tow > 0.5) renderer.submitModel(*stickM, stickAt, SM, nullptr, true);
            drawRig(renderer, x, K, G.get(), 1, true);
            renderer.endFrame();
          }
          warm = true;
          std::vector<uint8_t> px8;
          renderer.readPixels(px8);
          plat.swapBuffers();
          const int x0 = (dw - cw) / 2;
          for (int ty = 0; ty < th; ty++)
            for (int tx = 0; tx < tw; tx++)
              for (int k = 0; k < 4; k++) {
                int sum = 0;
                for (int oy = 0; oy < 2; oy++)
                  for (int ox = 0; ox < 2; ox++) sum += px8[(size_t(dh - 1 - (ty * 2 + oy)) * size_t(dw) + size_t(x0 + tx * 2 + ox)) * 4 + size_t(k)];
                sheet[(size_t((shotN / cols * 2 + view) * th + ty)) * rowB + size_t(shotN % cols * tw + tx) * 4 + size_t(k)] = uint8_t(sum / 4);
              }
        }
        shotN++;
      }
      if (dump.f) std::fclose(dump.f);
      const size_t dot = png.rfind('.');
      const std::string out = (dot == std::string::npos ? png : png.substr(0, dot)) + "_body_" + q.name + ".png";
      if (stbi_write_png(out.c_str(), tw * cols, th * 2 * (q.n / cols), 4, sheet.data(), int(rowB))) SL_INFO("rig-shots: wrote %s", out.c_str());
    }
    return 0;
  }
  // ---- (SKI_LEGACY_RIGSHOTS=jump) the jump on foot (foot_jump.cpp) as frame sequences every 0.1 s, a contact sheet per
  // jump (out_jump_<what>.png: a standing jump, a running jump, a sprinting jump, each with the layer and without it,
  // the web game's walk carried into the air), the Player's own timing: the load, then 4.4 m/s up under 9.81.
  // SKI_LEGACY_JUMPVIEW=front: from ahead at an angle, else from the side
  if (const char* only = std::getenv("SKI_LEGACY_RIGSHOTS"); only && std::string(only) == "jump") {
    auto M = rigModel(assets, "skier_red", ground);
    auto G = rigGear(assets, "ski_rental", true);
    if (!M) return 1;
    PeopleKind K;
    K.rig = M; K.draw = M->body;
    struct Seq { const char* name; double speed; bool layer; };
    const Seq seqs[] = {{"stand", 0, true}, {"stand_js", 0, false}, {"run", 4.2, true}, {"run_js", 4.2, false}, {"sprint", 6.3, true}, {"sprint_js", 6.3, false}};
    const double fromT = -0.3, toT = 1.6, every = 0.1;
    const char* view = std::getenv("SKI_LEGACY_JUMPVIEW");
    const bool front = view && std::string(view) == "front";
    for (const Seq& q : seqs) {
      RigInst x;
      x.rig.init(M, G, true, true, ground);
      x.rig.setSkisVisible(false);
      x.rig.setCarry(false);
      const double heading = PI / 2;   // (along +x)
      const double wind = q.layer ? 0.15 + (0.075 - 0.15) * std::min(1.0, std::max(0.0, (q.speed - 0.8) / 2.2)) : 0;
      const double dt = 1 / 120.0;
      double t = -1.5, y = 0, vy = 0, px = 0;
      bool air = false, launched = false;
      std::vector<std::vector<uint8_t>> tiles;
      int tw = 0, th = 0, nextShot = 0;
      while (t < toT + 1e-6) {
        // the Player's walkTick: the press at t = 0, the load, the take-off, the landing
        double windK = 0;
        if (t >= 0 && !launched) {
          if (t >= wind) { launched = true; air = true; vy = 4.4; }
          else windK = wind > 0 ? t / wind : 0;
        }
        if (air) { y += vy * dt; vy -= 9.81 * dt; if (y <= 0) { y = 0; air = false; } }
        px += q.speed * dt;
        RigState st;
        st.mode = q.speed > 0.1 ? RigMode::Walk : RigMode::Idle;
        st.speed = q.speed; st.heading = heading; st.airY = y;
        st.footJump = q.layer; st.footWind = windK;
        x.rig.rootPos = V3(px, y, 0);
        x.rig.update(dt, st);
        t += dt;
        const double shotT = fromT + nextShot * every;
        if (t < shotT - 1e-6 || shotT > toT + 1e-6) continue;
        const int reps = nextShot++ == 0 ? 6 : 1;   // (the first picture drawn a few times: the renderer warmed up)
        x.pose_();
        const dvec3 c(px, 0.45, 0);   // (framed for the whole jump: the body up to 1 m over the snow)
        const dvec3 eye = front ? c + dvec3(4.2, 0.9, 2.6) : c + dvec3(0, 0.75, 5.6);
        int dw, dh;
        plat.drawableSize(dw, dh);
        renderer.resize(dw, dh);
        Camera cam;
        cam.lookAt(eye, c + dvec3(0, 0.95, 0));
        cam.fovY = 40; cam.nearZ = 0.05f; cam.aspect = float(dw) / float(std::max(1, dh));
        Lighting L;
        for (int rep = 0; rep < reps; rep++) {
          renderer.beginFrame(cam, L, c);
          renderer.submitModel(*floor, dvec3(0), mat4(1), nullptr, false);
          drawRig(renderer, x, K, G.get(), 1, true);
          renderer.endFrame();
        }
        std::vector<uint8_t> px8;
        renderer.readPixels(px8);
        plat.swapBuffers();
        // the middle half of the width (the body), halved
        const int x0 = dw / 4, cw = dw / 2;
        tw = cw / 2; th = dh / 2;
        std::vector<uint8_t> tile(size_t(tw) * size_t(th) * 4);
        for (int ty = 0; ty < th; ty++)
          for (int tx = 0; tx < tw; tx++)
            for (int k = 0; k < 4; k++) {
              int sum = 0;
              for (int oy = 0; oy < 2; oy++)
                for (int ox = 0; ox < 2; ox++) sum += px8[(size_t(dh - 1 - (ty * 2 + oy)) * size_t(dw) + size_t(x0 + tx * 2 + ox)) * 4 + size_t(k)];
              tile[(size_t(ty) * size_t(tw) + size_t(tx)) * 4 + size_t(k)] = uint8_t(sum / 4);
            }
        tiles.push_back(std::move(tile));
      }
      // the sheet: 5 columns; the time as marks in each corner (red: before the press; white: 0.1 s each after it)
      const int cols = 5, rows = int((tiles.size() + cols - 1) / cols);
      const size_t rowB = size_t(tw) * cols * 4;
      std::vector<uint8_t> sheet(rowB * size_t(th) * size_t(rows), 40);
      for (size_t k = 0; k < tiles.size(); k++) {
        const size_t cx = k % cols, cy = k / cols;
        for (int ty = 0; ty < th; ty++) std::memcpy(&sheet[(cy * size_t(th) + size_t(ty)) * rowB + cx * size_t(tw) * 4], &tiles[k][size_t(ty) * size_t(tw) * 4], size_t(tw) * 4);
        const int ticks = int(std::lround(fromT / every)) + int(k);
        for (int d = 0; d < std::abs(ticks); d++)
          for (int oy = 0; oy < 6; oy++)
            for (int ox = 0; ox < 6; ox++) {
              const size_t o = (cy * size_t(th) + 8 + size_t(oy)) * rowB + (cx * size_t(tw) + 8 + size_t(d) * 10 + size_t(ox)) * 4;
              if (o + 3 < sheet.size()) { sheet[o] = 255; sheet[o + 1] = ticks < 0 ? 40 : 255; sheet[o + 2] = ticks < 0 ? 40 : 255; }
            }
        for (int ty = 0; ty < th; ty++) { const size_t o = (cy * size_t(th) + size_t(ty)) * rowB + cx * size_t(tw) * 4; sheet[o] = sheet[o + 1] = sheet[o + 2] = 20; }
      }
      const size_t dot = png.rfind('.');
      const std::string out = (dot == std::string::npos ? png : png.substr(0, dot)) + "_jump_" + q.name + ".png";
      if (!tiles.empty() && stbi_write_png(out.c_str(), tw * cols, th * rows, 4, sheet.data(), int(rowB))) SL_INFO("rig-shots: wrote %s (%zu frames)", out.c_str(), tiles.size());
    }
    return 0;
  }
  // ---- your skier through the poses
  const char* part = std::getenv("SKI_LEGACY_RIGSHOTS");
  const bool walksOnly = part && std::string(part) == "walks";   // (only how everybody walks)
  for (const char* ch : {"skier_red", "skier_blue"}) {
    if (walksOnly) break;
    auto M = rigModel(assets, ch, ground);
    auto G = rigGear(assets, "ski_rental", true);
    if (!M) continue;
    PeopleKind K;
    K.rig = M; K.draw = M->body;
    struct P { const char* name; RigState st; bool carry; double secs; double speed; };
    std::vector<P> poses;
    auto mk = [&](const char* n, RigMode m, double speed, bool carry, double secs, std::function<void(RigState&)> f = nullptr) {
      P p; p.name = n; p.st.mode = m; p.st.speed = speed; p.carry = carry; p.secs = secs; p.speed = speed;
      if (f) f(p.st);
      poses.push_back(p);
    };
    mk("idle", RigMode::Idle, 0, true, 3);
    mk("walk", RigMode::Walk, 1.4, true, 1.3);
    mk("run", RigMode::Walk, 4, true, 1.1);
    mk("ski", RigMode::Ski, 10, false, 1, [](RigState& s) { s.crouch = 0.2; s.hasEdge = true; });
    mk("carve", RigMode::Ski, 15, false, 1.2, [](RigState& s) { s.crouch = 0.28; s.hasEdge = true; s.edge = 0.8; s.lean = 1; });
    mk("tuck", RigMode::Ski, 22, false, 1.2, [](RigState& s) { s.crouch = 0.21; s.tuck = true; s.hasEdge = true; });
    mk("plow", RigMode::Ski, 4, false, 1.2, [](RigState& s) { s.crouch = 0.3; s.plow = 1; s.hasEdge = true; });
    mk("crash", RigMode::Fall, 0, false, 2, [](RigState& s) { s.hasFall = true; s.fall.roll = PI / 2; s.fallSide = 1; });
    mk("chair", RigMode::Sit, 0, false, 1, [](RigState& s) { s.hasSeat = true; s.seat = V3(1.6 * 3.5, 1.4, 0); });
    mk("bench", RigMode::Sit, 0, false, 1, [](RigState& s) { s.hasSeat = true; s.seat = V3(1.6 * 4.5, 0.48, 0); s.hasBench = true; s.bench.back = -0.3; s.bench.front = 0.26; s.bench.floorY = 0; s.bench.recline = 0.15; });
    mk("sled", RigMode::Sit, 0, true, 1, [](RigState& s) { s.hasSeat = true; s.seat = V3(1.6 * 5.5, 0.75, 0); s.hasSled = true; s.sled.grip = V3(0.32, 0.3, 0.62); s.sled.foot = V3(0.24, -0.42, 0.22); s.sled.pivot = 0.55; s.sled.turn = 0.45; s.sled.steer = 0.4; });
    std::vector<RigInst> R(poses.size());
    for (size_t i = 0; i < poses.size(); i++) {
      R[i].rig.init(M, G, true, true, ground);
      R[i].rig.setSkisVisible(true);
      R[i].rig.setCarry(poses[i].carry);
      double x = (double(i) - double(poses.size() - 1) / 2) * 1.6;
      RigState st = poses[i].st;
      st.heading = 0.5;
      int n = int(poses[i].secs * 60);
      for (int f = 0; f < n; f++) {
        V3 fw(std::sin(st.heading), 0, std::cos(st.heading));
        // (walking / skiing: moving along the heading, then placed back at its spot for the picture)
        R[i].rig.rootPos = st.hasSeat ? st.seat : V3(x, 0, 0) + fw * (poses[i].speed * f / 60.0 - poses[i].speed * n / 60.0);
        R[i].rig.update(1 / 60.0, st);
      }
      R[i].pose_();
    }
    shot(std::string(ch) + "_poses", dvec3(0, 2.2, 13), dvec3(0, 0.8, 0), [&](Renderer& r) { for (auto& x : R) drawRig(r, x, K, G.get(), 1, true); });
    for (size_t i = 0; i < poses.size(); i++) {
      dvec3 c(R[i].rig.rootPos);
      shot(std::string(ch) + "_" + poses[i].name, c + dvec3(2.6, 1.5, 3.2), c + dvec3(0, 0.85, 0), [&](Renderer& r) { drawRig(r, R[i], K, G.get(), 1, true); });
    }
    // the outfit of the autotest (and a full kit)
    for (int look = 0; look < 2; look++) {
      std::vector<gfx::Texture> tex;
      OutfitLook Lk = look == 0 ? outfitLookOf("j_sunset", "t_navy", "", "") : outfitLookOf("kit_gold.jacket", "kit_gold.trousers", "kit_gold.helmet", "kit_gold.lens");
      auto dressed = dressModel(dev, *M, Lk, tex);
      PeopleKind D = K;
      if (dressed) D.draw = dressed;
      // (the poses must outlive the frame: the renderer keeps pointers to their joints until endFrame)
      RigInst x, y;
      x.rig.init(M, G, true, true, ground);
      x.rig.setCarry(true);
      for (int f = 0; f < 120; f++) { RigState st; st.mode = RigMode::Idle; st.heading = 0.3; x.rig.update(1 / 60.0, st); }
      x.pose_();
      y.rig.init(M, G, true, true, ground);
      y.rig.setCarry(true);
      y.rig.setSkisVisible(false);
      for (int f = 0; f < 120; f++) { RigState st; st.mode = RigMode::Idle; st.heading = 0.3 + PI; y.rig.rootPos = V3(1.4, 0, -0.6); y.rig.update(1 / 60.0, st); }
      y.pose_();
      shot(std::string(ch) + (look == 0 ? "_outfit" : "_kit"), dvec3(1.2, 1.4, 3.4), dvec3(0.5, 0.95, 0), [&](Renderer& r) {
        drawRig(r, x, D, G.get(), 1, true);
        drawRig(r, y, D, G.get(), 1, true);
      });
      for (auto& t : tex) dev.destroy(t);
    }
  }
  // ---- everyone else
  if (!walksOnly) {
    const char* names[] = {"skier_blue", "skier_red", "skier_green", "skier_orange", "skier_black", "skier_purple", "fan_man", "fan_woman", "fan_elder", "fan_girl", "fan_kid", "fan_lady", "fan_teen", "fan_skier"};
    auto G = rigGear(assets, "ski_rental", false);
    std::vector<RigInst> R;
    std::vector<PeopleKind> Ks;
    for (int row = 0; row < 3; row++)
      for (int i = 0; i < 14; i++) {
        std::string n = names[i];
        bool fan = n.rfind("fan_", 0) == 0;
        auto M = rigModel(assets, n, ground, fan ? n : std::string(), fan ? std::string() : std::string("-"));
        if (!M) continue;
        PeopleKind K;
        K.rig = M;
        auto d = std::make_shared<Model>(*M->body);
        for (Mesh& m : d->meshes) if (m.primitives.size() > 1) m.primitives.resize(1);
        K.draw = d;
        RigInst x;
        x.rig.init(M, G, true, false, ground);
        bool ski = row == 2 && !fan;
        x.rig.setSkisVisible(ski);
        RigState st;
        st.mode = row == 0 ? RigMode::Idle : row == 1 ? RigMode::Walk : (ski ? RigMode::Ski : RigMode::Walk);
        st.speed = row == 0 ? 0 : row == 1 ? 1.3 : ski ? 9 : 3.5;
        st.lean = ski ? 0.5 : 0; st.crouch = ski ? 0.42 : 0;
        st.heading = 0.4;
        double x0 = (i - 7) * 1.2, z0 = -row * 2.5;
        for (int f = 0; f < 90; f++) {
          V3 fw(std::sin(st.heading), 0, std::cos(st.heading));
          x.rig.rootPos = V3(x0, 0, z0) + fw * (st.speed * (f - 90) / 60.0);
          x.rig.update(1 / 60.0, st);
        }
        x.pose_();
        R.push_back(std::move(x));
        Ks.push_back(K);
      }
    shot("everyone", dvec3(0, 3.5, 14), dvec3(0, 0.6, -2.5), [&](Renderer& r) { for (size_t i = 0; i < R.size(); i++) drawRig(r, R[i], Ks[i], G.get(), 1, true); });
    shot("everyone_near", dvec3(-4, 1.6, 4.2), dvec3(-4, 0.9, 0), [&](Renderer& r) { for (size_t i = 0; i < R.size(); i++) drawRig(r, R[i], Ks[i], G.get(), 1, true); });
    shot("everyone_near2", dvec3(4.5, 1.6, 4.2), dvec3(4.5, 0.9, 0), [&](Renderer& r) { for (size_t i = 0; i < R.size(); i++) drawRig(r, R[i], Ks[i], G.get(), 1, true); });
  }
  // ---- the skiers' walk on foot: eight moments of the stride from the front and from the side, per character
  {
    const char* names[] = {"skier_blue", "skier_red", "skier_green", "skier_orange", "skier_black", "skier_purple"};
    auto G = rigGear(assets, "ski_rental", false);
    for (int c = 0; c < 6; c++) {
      auto M = rigModel(assets, names[c], ground, std::string(), std::string("-"));
      if (!M) continue;
      PeopleKind K;
      K.rig = M;
      K.draw = std::make_shared<Model>(*M->body);
      std::vector<RigInst> R;
      for (int a = 0; a < 16; a++) {
        RigInst x;
        x.rig.init(M, G, true, false, ground);
        x.rig.setSkisVisible(false);
        RigState st;
        st.mode = RigMode::Walk; st.speed = 1.35; st.heading = a < 8 ? 0 : PI / 2;
        const V3 at((a % 8 - 3.5) * 1.0, 0, 200 + c * 12 + (a < 8 ? 0 : 4));
        const int nf = 70 + (a % 8) * 8;
        for (int f = 0; f < nf; f++) {
          V3 fw(std::sin(st.heading), 0, std::cos(st.heading));
          x.rig.rootPos = at + fw * (st.speed * (f - nf + 1) / 60.0);
          x.rig.update(1 / 60.0, st);
        }
        double look, lean;
        x.rig.carriage(V3(std::sin(st.heading), 0, std::cos(st.heading)), look, lean);
        if (a >= 8) SL_INFO("rig-shots: %s walking, phase %d: looks %.0f deg up, leans %.0f deg forward", names[c], a - 8, look * 57.3, lean * 57.3);
        x.pose_();
        R.push_back(std::move(x));
      }
      for (int fr = 0; fr < 2; fr++) {
        const double z = 200 + c * 12 + fr * 4;
        shot(std::string(fr ? "skierwalk_" : "skierfront_") + names[c], dvec3(0, 1.0, z + 5.4), dvec3(0, 0.85, z), [&](Renderer& r) {
          for (int a = fr * 8; a < fr * 8 + 8; a++) drawRig(r, R[size_t(a)], K, G.get(), 1, true);
        });
      }
    }
  }
  // ---- the townsfolk as the crowd people draw them (player/fans_rig, fans.js): each character standing, three phases of
  // the walk, talking, a phone, pointing, the watch, the skis on the shoulder; their jacket colours; the three LODs
  {
    std::vector<std::shared_ptr<FanKit>> kits;
    for (const char* n : fans::MODELS) {
      std::vector<uint8_t> bytes;
      if (!plat.readFile(assets.modelPath(n), bytes)) continue;
      auto k = std::make_shared<FanKit>();
      if (!k->build(n, bytes)) continue;
      auto M = rigModel(assets, n, ground, n, std::string());
      k->upload(dev, M ? M->body.get() : nullptr);
      kits.push_back(k);
    }
    struct Act { const char* name; double walk, wph, talk; int hold; int carry; double lookY; };
    const Act acts[] = {{"stand", 0, 0, 0, 0, 0, 0},   {"walk0", 1, 0.0, 0, 0, 0, 0},  {"walk1", 1, 0.25, 0, 0, 0, 0},
                        {"walk2", 1, 0.5, 0, 0, 0, 0}, {"talk", 0, 0, 1, 0, 0, 0.6},  {"phone", 0, 0, 0, fans::PHONE, 0, 0},
                        {"point", 0, 0, 0, fans::POINT, 0, -0.3}, {"watch", 0, 0, 0, fans::WATCH, 0, 0}, {"carry", 1, 0.3, 0, 0, 1, 0},
                        {"lod1", 0, 0, 0, 0, 0, 0}, {"lod2", 0, 0, 0, 0, 0, 0}};
    const int NA = int(sizeof acts / sizeof acts[0]);
    if (!kits.empty()) {
      uint32_t seed = 6612;
      FanCrowd crowd;
      std::vector<int> kitOf;
      for (size_t k = 0; k < kits.size(); k++) for (int a = 0; a < NA; a++) kitOf.push_back(int(k));
      crowd.init(kits, int(kitOf.size()), [&]() { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); }, kitOf);
      struct Fig { std::shared_ptr<Model> body, skis; Pose pose; dvec3 at; mat4 local; };
      std::vector<Fig> figs(kitOf.size());
      for (int i = 0; i < crowd.n; i++) {
        const int k = kitOf[size_t(i)], a = i % NA;
        const Act& A = acts[a];
        auto& D = crowd.D;
        D.walk[size_t(i)] = float(A.walk); D.wph[size_t(i)] = float(A.wph); D.talk[size_t(i)] = float(A.talk); D.hold[size_t(i)] = uint8_t(A.hold);
        D.holdW[size_t(i)] = A.hold ? 1.f : 0.f; D.carry[size_t(i)] = uint8_t(A.carry); D.lookY[size_t(i)] = float(A.lookY); D.lookP[size_t(i)] = A.hold == fans::PHONE ? 0.25f : 0.02f;
        crowd.poseDyn(i, 3.0, 1.0);
        Fig& F = figs[size_t(i)];
        const int l = a == NA - 2 ? 1 : a == NA - 1 ? 2 : 0;
        if (!kits[size_t(k)]->lod[l]) continue;
        F.body = std::make_shared<Model>(*kits[size_t(k)]->lod[l]);
        for (auto& m : F.body->materials) m.fanCol = vec4(crowd.palC[size_t(i) * 8], crowd.palC[size_t(i) * 8 + 1], crowd.palC[size_t(i) * 8 + 2], 1);
        if (A.carry) F.skis = kits[size_t(k)]->skis[size_t(std::max(0, std::min(5, int(crowd.palC[size_t(i) * 8 + 7]))))];
        F.pose.joints.resize(fans::NB);
        for (int b = 0; b < fans::NB; b++) F.pose.joints[size_t(b)] = fans::skinMatrix(crowd.row(i) + b * 12);
        F.at = dvec3((a - (NA - 1) / 2.0) * 1.1, 0, -double(k) * 1.8);
        const float s = crowd.scl[size_t(i) * 2], sy = crowd.scl[size_t(i) * 2 + 1];
        F.local = glm::rotate(mat4(1), 0.35f, vec3(0, 1, 0)) * glm::scale(mat4(1), vec3(s, sy, s));
      }
      auto drawRow = [&](Renderer& r, int only) {
        for (size_t i = 0; i < figs.size(); i++) {
          const Fig& F = figs[i];
          if (!F.body || (only >= 0 && kitOf[i] != only)) continue;
          r.submitModel(*F.body, F.at, F.local, &F.pose, true);
          if (F.skis) r.submitModel(*F.skis, F.at, F.local, &F.pose, true);
        }
      };
      if (walksOnly) for (size_t i = 0; i < kits.size(); i++) kits[i]->logCarriage();
      else {
      shot("townsfolk", dvec3(0, 6.5, 13), dvec3(0, 0.5, -6), [&](Renderer& r) { drawRow(r, -1); });
      for (int row = 0; row < int(kits.size()); row++)
        shot("townsfolk_" + kits[size_t(row)]->name, dvec3(0, 1.6, 6.2 - row * 1.8), dvec3(0, 0.85, -row * 1.8), [&](Renderer& r) { drawRow(r, row); });
      }
    }
    // ---- their walk: eight phases of the cycle from the side (walking to the right) and from the front, per character
    if (!kits.empty()) {
      const int NP = 8;
      uint32_t seed = 991;
      FanCrowd crowd;
      std::vector<int> kitOf;
      for (size_t k = 0; k < kits.size(); k++) for (int a = 0; a < NP * 2; a++) kitOf.push_back(int(k));
      crowd.init(kits, int(kitOf.size()), [&]() { seed = seed * 1664525u + 1013904223u; return double(seed >> 8) / double(1u << 24); }, kitOf);
      struct Fig { std::shared_ptr<Model> body; Pose pose; dvec3 at; mat4 local; };
      std::vector<Fig> figs(kitOf.size());
      for (int i = 0; i < crowd.n; i++) {
        const int k = kitOf[size_t(i)], a = i % (NP * 2), ph = a % NP;
        const bool front = a >= NP;
        auto& D = crowd.D;
        D.walk[size_t(i)] = 1; D.wph[size_t(i)] = float(ph) / NP; D.lookY[size_t(i)] = 0; D.lookP[size_t(i)] = 0.02f;
        crowd.lookY[size_t(i)] = 0;
        crowd.poseDyn(i, 3.0, 1.0);
        Fig& F = figs[size_t(i)];
        if (!kits[size_t(k)]->lod[0]) continue;
        F.body = std::make_shared<Model>(*kits[size_t(k)]->lod[0]);
        for (auto& m : F.body->materials) m.fanCol = vec4(-1, 0, 0, 1);
        F.pose.joints.resize(fans::NB);
        for (int b = 0; b < fans::NB; b++) F.pose.joints[size_t(b)] = fans::skinMatrix(crowd.row(i) + b * 12);
        F.at = dvec3((ph - (NP - 1) / 2.0) * 1.0, 0, 40 + double(k) * 12 + (front ? 4 : 0));
        F.local = glm::rotate(mat4(1), front ? 0.f : float(PI / 2), vec3(0, 1, 0));
      }
      for (int row = 0; row < int(kits.size()); row++)
        for (int fr = 0; fr < 2; fr++) {
          const double z = 40 + row * 12 + fr * 4;
          shot(std::string(fr ? "fanfront_" : "fanwalk_") + kits[size_t(row)]->name, dvec3(0, 1.0, z + 5.4), dvec3(0, 0.85, z), [&](Renderer& r) {
            for (size_t i = 0; i < figs.size(); i++) {
              const Fig& F = figs[i];
              if (F.body && kitOf[i] == row && (int(i) % (NP * 2) >= NP) == (fr == 1)) r.submitModel(*F.body, F.at, F.local, &F.pose, true);
            }
          });
        }
    }
  }
  return 0;
}

} // namespace sl
