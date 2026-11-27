// The hand-animated skiing, walking and running (Morro Motion, Nov 2026): tools/build-ski-anims.py turns the animator's
// .glb (Mixamo skeleton) into public/models/ski_anims.bin, pose tracks no skeleton owns: per frame and body bone the
// bone's turn from the reference T-pose in model space, seen from the skis' heading; where the hips ride over the
// ankles; where the knees point. A character takes them through RigModel::bindSkiClips (its own rest pose with the
// limbs' directions laid on the reference's), the rig through SkierRig::skiClipLayer (poseSki) and the walk / run
// clips of the mixer.
#pragma once
#include "player/three_math.h"
#include <memory>
#include <string>
#include <vector>

namespace sl {
class AssetManager;

struct SkiClips {
  enum { Idle, TurnL, TurnR, Jump, Spin, Walk, Run, NC };
  enum { NB = 20 };   // RigModel::B
  struct Frame {
    three::Q d[NB];
    three::V3 hip{0};        // the hip joints' middle over the ankles' middle (m, x left, y up, z ahead of the skis)
    three::V3 hipsPos{0};    // the hips bone in the clip's own space (the clips on foot)
    three::V3 knee[2];       // where the knees point, off the hip-ankle line (left, right)
  };
  struct Clip {
    double fps = 30, speed = 0;
    std::vector<Frame> f;
    bool ok() const { return f.size() > 1; }
    double dur() const { return f.empty() ? 0 : double(f.size() - 1) / fps; }
  };
  Clip c[NC];
  three::V3 refDir[NB], refNrm[NB];   // the reference pose's bone directions (to the child) / the palms' normals
  double leg = 0.85, hipY = 1;        // the reference skeleton's leg (thigh + shin) and hips height (m)
  /// a carve by how far it leans (0 .. 1 of the clip's deepest): the times going in and coming out of the turn
  struct Turn { std::vector<double> in, out; double tall = 0; } turn[2];

  bool load(const std::vector<uint8_t>& bytes);
  /// clip k at time t (clamped, or wrapped when loop)
  void sample(int k, double t, bool loop, Frame& out) const;
  /// a carve (side 0 left, 1 right) at lean u (0 .. 1), `out` of the way out of the turn mixed in (0 .. 1)
  void sampleTurn(int side, double u, double out, Frame& o) const;
  static void mix(Frame& a, const Frame& b, double t);   // a toward b
  static void mirror(Frame& f);                          // left <-> right
  /// the game's set (ski_anims.bin beside the models), loaded once; null when the file is missing
  static std::shared_ptr<const SkiClips> get(AssetManager& assets);
  /// (--verify-poses and the like: the web game's procedural poses alone)
  static bool& disabled() { static bool d = false; return d; }
};

} // namespace sl
