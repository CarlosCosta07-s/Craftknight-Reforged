#pragma once

#include "software_renderer.h"

#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

struct CapturedGbaSprite {
    std::uint16_t oam_index=0;
    std::int16_t screen_x=0;
    std::int16_t screen_y=0;
    std::uint16_t tile_number=0;
    std::uint8_t object_mode=0;
    std::uint8_t priority=0;
    std::uint8_t color_depth=4;
    std::uint8_t palette_bank=0;
    bool hflip=false;
    bool vflip=false;
    PixelSprite sprite;
};

struct GbaSpriteCatalog {
    std::uint16_t screen_width=0;
    std::uint16_t screen_height=0;
    std::vector<CapturedGbaSprite> sprites;
};

// Maps the top-left pixel coordinate of a captured GBA frame into the
// remaster world's ground plane. The two screen basis vectors are allowed to
// have different lengths and need not be orthogonal: camera elevation/yaw can
// foreshorten or skew their world-space projection. Both vectors must be finite,
// nonzero and non-collinear. Values are calibrated per scene/camera; this
// mapping never guesses a world position from OAM screen coordinates.
struct ScreenWorldMapping {
    Vec3 world_at_screen_origin{};
    Vec3 world_per_screen_x{1.0f,0.0f,0.0f};
    Vec3 world_per_screen_y{0.0f,-1.0f,0.0f};
    // Independent scalar: keeps each camera-facing source sprite texel square
    // in world units. It is not required to equal either ground basis length.
    float world_units_per_texture_texel=0.05f;
};

bool validate_screen_world_mapping(const ScreenWorldMapping& mapping,
                                   std::string* error=nullptr) noexcept;

bool load_gba_sprite_catalog(const std::string& path,
                             GbaSpriteCatalog* output,
                             std::string* error=nullptr);

bool instantiate_gba_sprite(const CapturedGbaSprite& captured,
                            const ScreenWorldMapping& mapping,
                            PixelSprite* output,
                            std::string* error=nullptr);

bool instantiate_gba_sprites(const GbaSpriteCatalog& catalog,
                             const ScreenWorldMapping& mapping,
                             std::vector<PixelSprite>* output,
                             std::string* error=nullptr);

}  // namespace craftknight::remaster
