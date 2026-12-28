#pragma once

#include "gba_sprite_catalog.h"

#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

enum class RemasterTextureKind : std::uint8_t {
    EnvironmentAlbedo = 1,
    Sprite = 2,
    BackgroundTile = 3,
};

// Local .snrtx records retain enough source metadata to place original
// captures without guessing map/world coordinates. Pixel data is always the
// unflipped RGBA source; OAM flips remain metadata until sprite instantiation.
struct RemasterTextureAsset {
    std::string id;
    RemasterTextureKind kind=RemasterTextureKind::EnvironmentAlbedo;
    std::uint8_t source_index=0;  // GBA BG index or OAM index.
    std::int16_t screen_x=0;      // Captured signed OAM X; zero for non-sprites.
    std::int16_t screen_y=0;      // Captured signed OAM Y; zero for non-sprites.
    std::uint8_t color_depth=0;   // 0 for full BG captures, otherwise 4 or 8 bpp.
    std::uint8_t palette_bank=255;
    std::uint8_t priority=255;
    bool flip_x=false;
    bool flip_y=false;
    std::vector<std::uint16_t> source_tile_numbers;
    SurfaceTexture texture;
};

struct RemasterTextureCatalog {
    std::string source_rom_sha1;
    std::vector<RemasterTextureAsset> assets;
};

inline constexpr const char* kRemasterTextureCatalogMagic="SNRTX001";
inline constexpr std::uint16_t kRemasterTextureCatalogVersion=2;

// Loads only the bounded, local texture-pack format. The embedded ROM identity
// must match the configured Summon Night: Swordcraft Story 2 USA source dump.
bool load_remaster_texture_catalog(const std::string& path,
                                   RemasterTextureCatalog* output,
                                   std::string* error=nullptr);

bool make_environment_surface_material(const RemasterTextureAsset& asset,
                                       SurfaceMaterial* output,
                                       std::string* error=nullptr);

// Sprite position is deliberately supplied by the caller. A calibrated
// capture-to-world mapping is required; this helper never treats OAM X/Y as
// world coordinates.
bool instantiate_remaster_sprite(const RemasterTextureAsset& asset,
                                 std::uint32_t sprite_id,
                                 Vec3 calibrated_foot_position,
                                 float world_units_per_texel,
                                 PixelSprite* output,
                                 std::string* error=nullptr);

bool instantiate_remaster_sprite_from_capture(
    const RemasterTextureAsset& asset,
    std::uint32_t sprite_id,
    const ScreenWorldMapping& mapping,
    PixelSprite* output,
    std::string* error=nullptr);

}  // namespace craftknight::remaster
