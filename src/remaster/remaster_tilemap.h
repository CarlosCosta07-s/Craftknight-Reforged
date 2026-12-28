#pragma once

#include "remaster_texture_catalog.h"

#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

inline constexpr std::uint16_t kNoRemasterTileTexture=0xffffu;

struct RemasterTileCell {
    std::uint16_t tile_number=0;
    std::uint8_t palette_bank=255;
    bool flip_x=false;
    bool flip_y=false;
    std::uint16_t texture_asset_index=kNoRemasterTileTexture;
};

struct RemasterTilemap {
    std::uint8_t background_index=0;
    std::uint8_t color_depth=4;
    std::uint8_t priority=0;  // Captured GBA BG priority; lower values are in front.
    std::uint16_t width_tiles=0;
    std::uint16_t height_tiles=0;
    std::uint16_t scroll_x=0;
    std::uint16_t scroll_y=0;
    std::uint32_t char_base=0;
    std::uint32_t screen_base=0;
    // Row-major cells: y * width_tiles + x.
    std::vector<RemasterTileCell> cells;
};

struct RemasterTilemapCatalog {
    std::string source_rom_sha1;
    std::vector<RemasterTilemap> tilemaps;
};

// One tile spans world_per_tile_x/world_per_tile_y. Their signs and the
// origin are explicit: GBA screen-row direction is not silently assumed to
// equal a world-space positive axis.
struct TilemapWorldMapping {
    Vec3 world_origin{};
    Vec3 world_per_tile_x{1.0f,0.0f,0.0f};
    Vec3 world_per_tile_y{0.0f,-1.0f,0.0f};
    Vec3 front_normal{0.0f,0.0f,1.0f};
};

bool load_remaster_tilemap_catalog(
    const std::string& path,
    const RemasterTextureCatalog& textures,
    RemasterTilemapCatalog* output,
    std::string* error=nullptr);

// Builds a flat, source-aligned environment mesh. It does not invent height,
// wall volume or world coordinates; the caller supplies the calibrated map
// origin and one-tile basis vectors. Empty/transparent cells add no geometry.
bool build_remaster_tilemap_mesh(
    const RemasterTilemap& tilemap,
    const RemasterTextureCatalog& textures,
    const TilemapWorldMapping& mapping,
    Mesh* output_mesh,
    std::vector<SurfaceMaterial>* output_materials,
    std::string* error=nullptr);

}  // namespace craftknight::remaster
