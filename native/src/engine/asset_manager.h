// Asset manager: GLB -> GPU models, cached by name.
// Handles everything our GLBs use: EXT_meshopt_compression (decoded with meshoptimizer), KHR_mesh_quantization
// (normalised integer attributes, unpacked to float), EXT_texture_webp (libwebp) and PNG / JPEG (stb_image),
// skins and animations. Optionally builds extra LODs per primitive with meshoptimizer's simplifier.
#pragma once
#include <functional>
#include "engine/model.h"
#include <memory>
#include <string>
#include <unordered_map>

namespace sl {
class AssetPaths;
namespace platform { class Platform; }

/// How far a model's lighter copies may stray (ModelLoadOptions::lodErrs), shares of its size: a house of 20 m by 1.4 cm,
/// 4, 14, 44 cm and 1.4 m
inline const std::vector<float> STRAYS = {0.0007f, 0.0022f, 0.007f, 0.022f, 0.07f};

struct ModelLoadOptions {
  std::vector<float> lodRatios;   // e.g. {0.15f, 0.03f}: extra LOD index ranges at these triangle ratios
  // (engine/lighten) or by how far each may stray from the full mesh, as shares of the model's size, the finest first: made on
  // workers beside the loading, and drawn from where the stray is less than a pixel, whatever level the caller asks for
  std::vector<float> lodErrs;
  // false: the extra LODs only by the topology-preserving simplifier (what it reaches), never the sloppy one (it melts
  // a Meshy building's walls, roof and windows into overlapping shards seen from afar)
  bool lodSloppy = true;
  bool ignoreEmissive = true;     // Meshy exports bake emissive = 1 with a copy of the albedo: off by default
  int maxTextureSize = 2048;      // larger textures are box-downsampled on load (memory budget, Switch)
  int colorTextureSize = 0;       // > 0: the base colour / emissive maps' own cap (what you see closest: your skier, your
                                  // skis, the plaza's buildings keep their 2048 px colour on Balanced; still under the preset's cap)
  int capFloor = 0;               // > 0: the preset's texture cap never goes under this for the colour maps (a livery's letters, a house's front)
  bool keepShape = false;         // the preset's triangle budget only as far as nothing moves by more than a few cm (houses: no smeared fronts)
  /// (the skiers) a change to a skinned mesh before it goes to the graphics card: 16 floats a vertex (position, normal, uv,
  /// joints, weights); the model has its nodes and skins already
  std::function<void(Model&, std::vector<float>&)> reshape;
  /// (the houses' windows, world/house_windows) a change to one part of a plain mesh before it goes to the graphics card:
  /// its material's name, `stride` floats a vertex (position, normal, uv first) and its triangles; false: left out
  std::function<bool(const std::string&, std::vector<float>&, int, std::vector<uint32_t>&)> part;
  bool keepCpu = false;           // (Phase 7) keep the vertices / indices on the CPU (the cars' wheels are split off)
  // (the cars) never simplified to the triangle budget: seen from 40 cm away inside, a thinned cabin is shards; they
  // get lighter by their own levels of detail far away (game/vehicles)
  bool whole = false;
  bool shell = true;              // its shadow as one piece (engine/shadow_shell); false: a model that is only taken apart (the cars)
  bool solid = false;             // keep the triangles as what stops and carries somebody on foot (world/solid_map)
  // The extra LODs are drawn with per-vertex colours taken from the base colour map instead of the textures
  // (Model::lodMaterials). For Meshy models whose atlas is thousands of tiny UV islands (the gondola cabin): any
  // simplified mesh joins vertices across islands and samples garbage (pink polka-dot cabins down the line).
  bool lodVertexColor = false;
  // With lodVertexColor: the LODs by vertex clustering instead of edge collapses (assets.js clusterDecimate, the
  // trees' "branch soup" of separate pieces an edge-collapse simplifier cannot reduce and the sloppy one shreds):
  // the cluster cells as shares of the mesh's height, one LOD each; positions, normals and colours averaged per
  // cell, snow and needles kept apart
  std::vector<float> lodCluster;
};

class AssetManager {
public:
  AssetManager(platform::Platform& p, gfx::Device& dev, const AssetPaths& paths) : p_(p), dev_(dev), paths_(paths) {}
  /// where block-compressed textures are kept between starts (empty: no cache)
  std::string texCacheDir;
  /// called after each model is loaded (the loading screen: the window answers, the circle turns)
  std::function<void()> onLoaded;
  /// models/<name>.glb from the asset root; nullptr (and a log line) if missing or broken.
  std::shared_ptr<Model> model(const std::string& name, const ModelLoadOptions& opt = {});
  /// Load from an explicit path.
  std::shared_ptr<Model> loadFile(const std::string& path, const std::string& name, const ModelLoadOptions& opt);
  size_t textureBytes() const { return texBytes_; }
  std::string modelPath(const std::string& name) const;
  /// a file's bytes (the platform's reader: the bundle's assets too)
  bool readBytes(const std::string& path, std::vector<uint8_t>& out) const;
  gfx::Device& device() { return dev_; }   // (models built on the side: the crowd people, player/fans_rig)
  /// big pictures come and go with the distance (engine/tex_stream); nullptr: all of them whole, all the time
  class TexStream* stream = nullptr;
  /// (beside the game) a streamed picture handed on instead of added here
  std::function<gfx::Texture(const gfx::TextureDesc&, bool, const std::string&, const struct TexFile&)> streamAdd;
  /// the same loader for a worker thread: its own cache, everything made with `dev` (gfx/defer_device), one picture after
  /// another (the other cores are the game's)
  std::unique_ptr<AssetManager> beside(gfx::Device& dev) const;
  bool gentle = false;
  /// (Phase 7) a cap on every texture's size (the quality preset: 512 on Switch), whatever the load options ask
  int textureCap = 4096;
  int textureScale = 1;            // the models' own colour-map budgets x this (Balanced and up: 2, with block compression)
  float anisotropy = 8;            // anisotropic filtering of the models' maps (16: the GPU's maximum, High and up)
  int triangleBudget = 0;          // (Phase 7, the switch preset's mesh LOD bias) a model over it is simplified to it
  bool compressTextures = false;   // (Phase 7, the switch preset) BC1 / BC3 block compression at load (engine/texcompress)
  bool logLateLoads = false;       // (the hitch hunt) a model first loaded after the world is ready is logged with its ms
  double lateLoadMs = 0;           // ms spent loading models (the frame recorder reads and clears it)

private:
  platform::Platform& p_;
  gfx::Device& dev_;
  const AssetPaths& paths_;
  std::unordered_map<std::string, std::shared_ptr<Model>> cache_;
  std::unordered_map<uint64_t, gfx::Texture> needles_;   // (the forests' one picture and its relief: every tree model carries the same)
  size_t texBytes_ = 0;
};

/// decodes an image file (WebP, PNG, JPEG) to RGBA8 (the UI's pictures: the round logo of the loading screen)
bool decodeImageRGBA(const std::vector<uint8_t>& file, int& w, int& h, std::vector<uint8_t>& rgba);

} // namespace sl
