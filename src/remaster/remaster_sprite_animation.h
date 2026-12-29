#pragma once

#include "gba_sprite_catalog.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

inline constexpr const char* kRemasterSpriteAnimationMagic="SNANIM01";
inline constexpr std::uint16_t kRemasterSpriteAnimationVersion=1;

struct RemasterSpriteAnimationFrame {
    std::uint16_t source_frame_index=0;
    std::uint32_t duration_ms=0;
    std::int16_t screen_x=0;
    std::int16_t screen_y=0;
    std::uint16_t tile_number=0;
    std::uint8_t color_depth=0;
    std::uint8_t palette_bank=255;
    std::uint8_t priority=0;
    bool flip_x=false;
    bool flip_y=false;
    SpriteTexture texture;
};

struct RemasterSpriteAnimationTrack {
    std::uint8_t oam_index=0;
    std::uint8_t segment=0;
    std::uint64_t total_duration_ms=0;
    std::vector<RemasterSpriteAnimationFrame> frames;
};

struct RemasterSpriteAnimationCatalog {
    std::string source_rom_sha1;
    std::vector<RemasterSpriteAnimationTrack> tracks;
};

// Reads the bounded SNANIM01 v1 runtime pack produced by
// tools/pack_gba_animation_tracks.py. The pack is local build output; the
// embedded source identity must be the pinned USA ROM.
bool load_remaster_sprite_animation_catalog(
    const std::string& path,
    RemasterSpriteAnimationCatalog* output,
    std::string* error=nullptr);

// Selects a captured sample by explicit per-frame durations. Looping wraps at
// the clip boundary; non-looping playback holds the final sample indefinitely.
// No capture interval or inferred FPS is consulted.
bool select_remaster_sprite_animation_frame(
    const RemasterSpriteAnimationTrack& track,
    std::uint64_t elapsed_ms,
    bool loop,
    std::size_t* frame_index,
    std::string* error=nullptr);

// Instantiates the selected frame as an ordinary camera-facing PixelSprite.
// Screen OAM coordinates are converted only through the caller's calibrated
// mapping. Source texels remain unchanged and bypass surface lighting/fog.
bool instantiate_remaster_animated_sprite(
    const RemasterSpriteAnimationTrack& track,
    std::uint32_t sprite_id,
    std::uint64_t elapsed_ms,
    bool loop,
    const ScreenWorldMapping& mapping,
    PixelSprite* output,
    std::uint16_t* source_frame_index=nullptr,
    std::string* error=nullptr);

}  // namespace craftknight::remaster
