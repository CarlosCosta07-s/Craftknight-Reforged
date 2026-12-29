#pragma once

#include "gba_sprite_catalog.h"

#include <cstddef>
#include <cstdint>
#include <memory>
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

// Actor membership is explicit data authored by the caller. OAM proximity,
// texture similarity and palette matches are never used to infer that two
// hardware slots belong to the same character.
struct RemasterSpriteAnimationActorPart {
    std::size_t track_index=0;
    std::uint32_t sprite_id=0;
};

struct RemasterSpriteAnimationActorDefinition {
    std::uint32_t actor_id=0;
    std::vector<RemasterSpriteAnimationActorPart> parts;
};

struct RemasterSpriteAnimationActorPose {
    std::uint32_t actor_id=0;
    std::uint16_t source_frame_index=0;
    std::uint64_t elapsed_ms=0;
    std::vector<PixelSprite> sprites;
};

struct RemasterSpriteAnimationActorClip {
    // Caller-authored state label, for example "idle", "walk" or "attack".
    std::string id;
    std::shared_ptr<const RemasterSpriteAnimationCatalog> catalog;
    RemasterSpriteAnimationActorDefinition actor;
    bool loop=true;
};

// Playback position is owned by the caller and advanced with an explicit
// delta. The active clip ID is stable even if the clip library is reordered.
struct RemasterSpriteAnimationActorPlayer {
    std::uint32_t actor_id=0;
    std::string active_clip_id;
    std::uint64_t elapsed_ms=0;
    bool finished=false;
};

class RemasterSpriteAnimationActorClipLibrary {
public:
    std::uint32_t actor_id() const noexcept { return actor_id_; }
    std::size_t clip_count() const noexcept { return clips_.size(); }
    bool empty() const noexcept { return clips_.empty(); }

private:
    friend bool prepare_remaster_sprite_animation_actor_clip_library(
        const std::vector<RemasterSpriteAnimationActorClip>&,std::uint32_t,
        RemasterSpriteAnimationActorClipLibrary*,std::string*);
    friend bool select_remaster_sprite_animation_actor_clip(
        const RemasterSpriteAnimationActorClipLibrary&,const std::string&,bool,
        RemasterSpriteAnimationActorPlayer*,std::string*);
    friend bool advance_remaster_sprite_animation_actor_player(
        const RemasterSpriteAnimationActorClipLibrary&,std::uint64_t,
        const ScreenWorldMapping&,RemasterSpriteAnimationActorPlayer*,
        RemasterSpriteAnimationActorPose*,std::string*);
    std::uint32_t actor_id_=0;
    std::vector<RemasterSpriteAnimationActorClip> clips_;
    std::vector<std::uint64_t> durations_ms_;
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

// Updates all explicitly bound OAM parts using one shared actor clock. Tracks
// must describe the same captured source-frame interval and frame durations,
// otherwise the actor definition is rejected rather than visually desynced.
bool update_remaster_sprite_animation_actor(
    const RemasterSpriteAnimationCatalog& catalog,
    const RemasterSpriteAnimationActorDefinition& definition,
    std::uint64_t elapsed_ms,
    bool loop,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPose* output,
    std::string* error=nullptr);

// Prepares an actor clip library once, validating all named clips and caching
// measured durations. Retain the result and use its overloads in the frame loop.
bool prepare_remaster_sprite_animation_actor_clip_library(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint32_t actor_id,
    RemasterSpriteAnimationActorClipLibrary* output,
    std::string* error=nullptr);

bool select_remaster_sprite_animation_actor_clip(
    const RemasterSpriteAnimationActorClipLibrary& library,
    const std::string& clip_id,
    bool restart,
    RemasterSpriteAnimationActorPlayer* player,
    std::string* error=nullptr);

bool advance_remaster_sprite_animation_actor_player(
    const RemasterSpriteAnimationActorClipLibrary& library,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    RemasterSpriteAnimationActorPose* output,
    std::string* error=nullptr);

bool update_remaster_sprite_animation_actor_scene(
    const RemasterSpriteAnimationActorClipLibrary& library,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    Scene* scene,
    std::string* error=nullptr);

// Validates a set of caller-named clips for one actor. Every clip must map
// the same stable sprite IDs so changing states cannot leave stale body parts.
bool select_remaster_sprite_animation_actor_clip(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint32_t actor_id,
    const std::string& clip_id,
    bool restart,
    RemasterSpriteAnimationActorPlayer* player,
    std::string* error=nullptr);

// Advances the active clip by caller-supplied elapsed milliseconds and emits
// a synchronized actor pose. Looping clips wrap; one-shots hold their final
// captured frame. No blend or synthetic intermediate pixels are generated.
bool advance_remaster_sprite_animation_actor_player(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    RemasterSpriteAnimationActorPose* output,
    std::string* error=nullptr);

// Advances the selected clip and applies its complete pose to the isolated
// CPU scene. Player state is committed only when scene application succeeds.
bool update_remaster_sprite_animation_actor_scene(
    const std::vector<RemasterSpriteAnimationActorClip>& clips,
    std::uint64_t delta_ms,
    const ScreenWorldMapping& mapping,
    RemasterSpriteAnimationActorPlayer* player,
    Scene* scene,
    std::string* error=nullptr);

// Replaces sprite IDs belonging to the actor pose in an isolated CPU Scene,
// preserving unrelated scene sprites. Part sprite IDs must remain stable.
bool apply_remaster_sprite_animation_actor_pose(
    Scene* scene,
    const RemasterSpriteAnimationActorPose& pose,
    std::string* error=nullptr);

}  // namespace craftknight::remaster
