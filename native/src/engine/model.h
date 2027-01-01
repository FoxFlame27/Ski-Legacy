// GPU-side model loaded from a glTF / GLB: node hierarchy, meshes (PBR metal/rough materials), skins, animation
// clips. Produced by AssetManager; drawn by Renderer (single instances, skinned, or instanced batches).
#pragma once
#include "core/math.h"
#include "gfx/gfx.h"
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sl {

/// (shading 14) a car's cabin as the light comes into it, in the car's frame (game/cabin.cpp)
struct CabinShape {
  vec4 a{0.78f, 0.95f, 1.40f, 1};        // half the width at the windows, the belt line, the roof, the light's strength
  vec4 b{1.0f, 0.1f, -1.3f, -1.8f};      // z of the windscreen at the belt / at the roof, of the rear window at the roof / at the belt
  vec4 c{0.30f, 0.30f, 0.29f, -0.35f};   // the headlining's colour, z of the pillar behind the front doors
  vec4 d{0};                             // the steering wheel's middle, w: a glass roof
};

struct Material {
  vec4 baseColor{1};
  float metallic = 1, roughness = 1, normalScale = 1, alphaCutoff = 0.5f;
  vec3 emissive{0};
  gfx::Texture baseTex, mrTex, normalTex, emissiveTex;
  gfx::Texture glbEmissiveTex;     // the glTF's own emissive map, kept even when ModelLoadOptions::ignoreEmissive drops it (the rooms: three draws it)
  bool doubleSided = false;
  bool vertexColor = false;        // multiply the base colour by the vertex colour (procedural meshes)
  bool colorSqrt = false;          // the vertex colour is stored as sqrt (8-bit packed meshes): squared in the shader
  bool ownShade = false;           // the vertex colour is no colour but how open the place stands (the cars: the gaps between their panels, the arches, under the sills)
  float glow = 0;                  // village.js addNightGlow: warm bright texels glow at night x this
  vec2 emissiveNight{1, 0};        // emissive x (x + y * night) (lights dim by day, signs lit at night)
  enum class Alpha : uint8_t { Opaque, Mask, Blend } alpha = Alpha::Opaque;
  bool streamed = false;           // one of its pictures is fetched whole only from near by (engine/tex_stream)
  std::string name;                // (Phase 7) the glTF material's name (car paint, wheels)
  int baseImage = -1;              // (Phase 7, keepCpu) index of the base colour image in Model::images
  int mrImage = -1;                // (keepCpu) index of the metallic-roughness image (the outfits' baked finish)
  uint8_t paint = 0;               // (Phase 7) 1: car paint (an instance's tint replaces the colour), 2: livery (red -> tint)
  uint8_t shading = 0;             // renderer (5: a lamp's emission only, see additive; 6: the gondola cabin's glass; 7: plain standard, no Meshy detail and no glass even when blended): 0 automatic (the Meshy detail layer on Meshy materials, glass), 1 pine needles
                                   // (vegetation.js), 2 force the detail layer, 3 plain (no detail layer), 4 rock (snow on top),
                                   // 8 the snow on a road / car park (bus.js snowCover; roadSnow: 1 road, 2 car park / junction mouth)
  uint8_t roadSnow = 0;
  float lumNorm = 1;               // (pines) 1 / mean needle luminance of the texture (vegetation.js uLumNorm)
  float clearcoat = 0;             // a clear coat over the base (car paint gets one on fx >= 1; -1: none, a matt finish)
  float bump = 0;                  // relief from the colour map's own shading (a room's planks: the gaps and the grain), its depth in texels
  bool additive = false;           // shading 5 (a lamp's lit graphics): only its emission, added to the image; an
                                   // instance's tint (a > 0) is the emission's colour x intensity
  // (fans.js, player/fans_rig) the crowd people: the jacket recolour key (the jacket's own hue I, Q, its luma, the cos
  // threshold; z = 0: none) and the person's colour (rgb, r < 0: the model's own) + the screen-door fade (a: 1 solid,
  // 0..1 fading in, < -1.5 the outgoing LOD of a cross-fade)
  vec4 fanBase{0, 0, 0, 1}, fanCol{-1, 0, 0, 1};
  // (shading 14: the car you sit in, seen from inside, game/cabin) the cabin's shape and light, what this material is
  std::shared_ptr<const CabinShape> cabin;
  gfx::Texture detailTex;          // (shading 14) RG: this material's fine grain (slopes), BA: the headlining's knit
  vec4 cab{0};                     // class (0 plastic, 1 leather, 2 fabric, 3 carpet, 4 metal, 5 gloss, 6 glass, 7 mirror), repeats per m, grain strength, 1: the steering wheel
};

/// One draw: a vertex range + index ranges per level of detail (LOD 0 = full; more from meshoptimizer's simplifier).
/// a primitive's triangles kept on the CPU (positions in the mesh's own space): ModelLoadOptions::solid
struct SolidTris { std::vector<vec3> p; std::vector<uint32_t> i; };
struct Primitive {
  gfx::VertexInput input;
  gfx::Buffer vbo, ibo;
  struct Lod { uint32_t first = 0, count = 0; float err = 0; };   // err: how far it strays from the full mesh (metres of the mesh's own space; 0: not known)
  std::vector<Lod> lods;
  // (engine/lighten) the lighter copies whose stray is known, the full mesh first: made on a worker once the model is there
  // (engine/shadow_shell), for all copies of the model at once; until then, and where nobody asked for them: lods
  std::shared_ptr<std::vector<Lod>> light;
  const std::vector<Lod>& levels() const { return light && !light->empty() ? *light : lods; }
  int material = -1;
  bool skinned = false;
  uint32_t tail = 0;                // (extras.tail) the last so many of LOD 0's indices: a ponytail, left out when you look out of this body
  uint32_t stride = 32;             // bytes per vertex: pos, normal, uv (+ rgb colour when hasColor)
  std::vector<gfx::VertexAttrib> layout;   // how the vertex buffer is really laid out (engine/vertex_pack.h); empty: as stride, hasColor and packed say
  bool hasColor = false;
  bool packed = false;              // (Phase 7) the 28-byte layout: pos f32 x3, normal i8 x3 (+pad), uv f32 x2, colour u8 x3 sqrt (+pad)
  vec3 bmin{1e30f}, bmax{-1e30f};   // in the mesh's own space
  float uvSpan = 0;                 // the metres (of the mesh's own space) a picture's whole width covers where it is stretched the most; 0: not known (uvSpanOf)
  // (Phase 7, ModelLoadOptions::keepCpu) the vertices (pos, normal, uv: 8 floats) and LOD 0 indices on the CPU
  std::shared_ptr<std::vector<float>> cpuVerts;    // 8 floats a vertex; skinned: 16 (+ joints, weights)
  std::shared_ptr<std::vector<uint32_t>> cpuIdx;
  std::shared_ptr<const SolidTris> solid;          // (ModelLoadOptions::solid) the shape somebody on foot runs into (world/solid_map)
};
/// Primitive::uvSpan from the triangles (idx: n indices; at, uv: a vertex's place and its place on the picture): the
/// span a sixth of the surface goes beyond
float uvSpanOf(const uint32_t* idx, size_t n, const std::function<vec3(uint32_t)>& at, const std::function<vec2(uint32_t)>& uv);
/// how its vertex buffer is laid out, for another vertex input on the same vertices (renderer.cpp)
std::vector<gfx::VertexAttrib> vertexLayout(const Primitive& p);
/// a decoded texture on the CPU (RGBA8, top row first)
struct CpuImage { int w = 0, h = 0; std::vector<uint8_t> rgba; };
/// (keepCpu) a texture as it lies in its file (WebP, PNG), opened only while somebody reads it: a car's trim, an
/// outfit's cloth, a glove's colour. Kept open beside the graphics card's own copy they were 590 MB
struct PackedImage { std::vector<uint8_t> data; std::string mime; int cap = 4096; };

struct Mesh { std::string name; std::vector<Primitive> primitives; };

struct Node {
  std::string name;
  int parent = -1;
  std::vector<int> children;
  vec3 t{0}; quat r{1, 0, 0, 0}; vec3 s{1};
  int mesh = -1, skin = -1;
};

struct Skin { std::vector<int> joints; std::vector<mat4> inverseBind; };

struct AnimChannel {
  std::string node;            // target node by name (clips retarget onto any model with the same bone names)
  enum class Path : uint8_t { T, R, S } path = Path::T;
  bool step = false;
  std::vector<float> times, values;
};
struct AnimClip { std::string name; float duration = 0; std::vector<AnimChannel> channels; };

/// Pose of a model instance: local TRS per node, then globals and skinning matrices.
struct Pose {
  std::vector<vec3> t, s;
  std::vector<quat> r;
  std::vector<mat4> global;
  std::vector<mat4> joints;    // per joint of skin 0 (global * inverse bind)
  // (your own body through your own eyes) what is cut away: above a plane across the foot of the neck, round its axis, and
  // whatever hangs on the head. cut[0] the neck's foot (in the pose's own space), w how far round it (0: nothing is cut);
  // cut[1] the way up, w how high over the foot it starts; cut[2] the joints of neck and head,
  // w over 0: the arms are folded away into the shoulders, other ones are drawn in their place
  vec4 cut[3] = {vec4(0), vec4(0, 1, 0, 0), vec4(-1)};
};

/// What a whole model casts its shadow as (engine/shadow_shell.h): its solid parts as they stand, their places alone, one
/// run of triangles per level of detail. has: which of its primitives, in the order the renderer walks them, are in it
struct ShadowShell {
  gfx::Buffer vbo, ibo;
  gfx::VertexInput input;
  std::vector<Primitive::Lod> lods;
  std::vector<uint8_t> has;
};

/// a number no other model ever had (an address can come again)
struct ModelId {
  uint64_t n;
  ModelId() : n(next()) {}
  ModelId(const ModelId&) : n(next()) {}
  ModelId& operator=(const ModelId&) { n = next(); return *this; }
  static uint64_t next() { static std::atomic<uint64_t> c{1}; return c++; }
};

struct Model {
  std::string name;
  ModelId id;
  // Its shadow's shape, and the model it was made for: a copy whose parts are moved, hidden or cut away casts part by
  // part again; one that only changes its colours says so with sameShape()
  std::shared_ptr<ShadowShell> shell;
  const Model* shellOf = nullptr;
  void sameShape() { shellOf = this; }
  const ShadowShell* castShell() const { return shell && shellOf == this && shell->input ? shell.get() : nullptr; }
  std::vector<Node> nodes;
  std::vector<int> roots;
  std::vector<Mesh> meshes;
  std::vector<Material> materials;
  bool castsFar = false;  // (a train's shell) its lighter levels cast shadows too
  bool ownLods = false;   // (its levels of detail came with the file: extras.lods)
  std::vector<Material> lodMaterials;   // (ModelLoadOptions::lodVertexColor) per material: what LOD >= 1 draws with
  std::vector<Skin> skins;
  std::vector<AnimClip> clips;
  vec3 bmin{1e30f}, bmax{-1e30f};  // bind pose bounds in model space (all mesh nodes)
  /// the material a primitive draws with at a level of detail
  int lodMaterialFrom = 1;   // (models with their own LODs: the first level lodMaterials are for)
  const Material& materialFor(int index, int lod) const {
    size_t i = size_t(index < 0 ? 0 : index);
    return lod >= lodMaterialFrom && i < lodMaterials.size() ? lodMaterials[i] : materials[i];
  }
  std::vector<std::shared_ptr<const PackedImage>> images;   // (keepCpu) per glTF texture: the colour and the metal-roughness maps
  /// one of them opened, at the size the graphics card has it; nullptr: not kept
  std::shared_ptr<const CpuImage> pixels(int image) const;

  int findNode(const std::string& n) const {
    for (size_t i = 0; i < nodes.size(); i++) if (nodes[i].name == n) return int(i);
    return -1;
  }
  const AnimClip* findClip(const std::string& n) const {
    for (auto& c : clips) if (c.name == n) return &c;
    return nullptr;
  }
  /// The rest pose (node TRS from the file).
  void restPose(Pose& p) const;
  /// Globals + joint matrices from the locals in `p`.
  void finishPose(Pose& p) const;
  /// world.js / assets.js fitModel(): scale so the bounds' `axis` extent (0 x, 1 y, 2 z, 3 max(x, z)) is `size`,
  /// centred on x/z with the bottom on y = 0 (or centred on y too).
  mat4 fitTransform(float size, int axis, bool centerY = false) const;
  /// (engine/lighten) how far each of its levels strays from the full model (its own space, the most of its parts); empty:
  /// not known, or not made yet
  std::vector<float> strays() const;
};

/// Samples `clip` at time `t` (looping) into the pose, blended over what is there with weight `w`.
void sampleClip(const Model& target, const AnimClip& clip, float t, float w, Pose& pose,
                const std::vector<int>& channelNodes);
/// Node index in `target` for each channel of `clip` (-1 if absent): computed once per (model, clip).
std::vector<int> bindClip(const Model& target, const AnimClip& clip);

} // namespace sl
