// An asset manager for a piece of work beside the game (engine/beside.h): what it loads goes to the graphics card with
// the work's device, its big pictures into the game's own picture stream.
#pragma once
#include "engine/asset_manager.h"
#include "engine/tex_stream.h"
#include "gfx/defer_device.h"
#include <memory>
#include <string>

namespace sl {

inline std::unique_ptr<AssetManager> assetsBeside(const AssetManager& game, gfx::DeferDevice& d) {
  std::unique_ptr<AssetManager> assets = game.beside(d);
  TexStream* const st = game.stream;
  assets->streamAdd = [st, dev = &d](const gfx::TextureDesc& td, bool srgb, const std::string& file, const TexFile& t) {
    const uint32_t id = dev->reserveId();
    auto q = std::make_shared<TexFile>(t);
    size_t n = 0;
    for (const auto& l : t.levels) n += l.size();
    dev->later(n, [=](gfx::Device& r) { r.nextId(id); st->add(td, srgb, file, *q); });
    return gfx::Texture{id};
  };
  return assets;
}

} // namespace sl
