#pragma once

#include <cstdint>

namespace craftknight::remaster {

enum class PlayMode : std::uint8_t {
    Original = 0,
    ExperimentalRemaster = 1,
};

enum class SceneKind : std::uint8_t {
    Unknown = 0,
    Overworld,
    Interior,
    Battle,
    Menu,
    Dialogue,
    Cutscene,
};

enum class PresentationPath : std::uint8_t {
    OriginalFramebuffer = 0,
    ExperimentalScene = 1,
};

enum class FallbackReason : std::uint8_t {
    None = 0,
    OriginalModeSelected,
    RendererUnavailable,
    RenderTargetsUnavailable,
    UnknownScene,
    SceneIdentityUnverified,
    MapGridUnverified,
    InvalidWorldBounds,
    GeometryUnavailable,
    RequiredAssetsUnavailable,
    SpriteProjectionUnverified,
    OcclusionDataUnverified,
};

// Presentation metadata only. Build it from a verified scene capture/manifest;
// never use it to drive game collision, events, or other simulation state.
struct SceneDescriptor {
    std::uint32_t scene_id = 0;
    SceneKind kind = SceneKind::Unknown;

    std::uint16_t map_width_tiles = 0;
    std::uint16_t map_height_tiles = 0;
    float tile_world_size = 1.0f;

    bool identity_verified = false;
    bool map_grid_verified = false;
    bool geometry_ready = false;
    bool required_assets_ready = false;
    bool sprite_projection_verified = false;
    bool occlusion_data_verified = false;
    bool widescreen_bounds_verified = false;
};

struct PresentationRequest {
    PlayMode mode = PlayMode::Original;
    bool renderer_ready = false;
    bool render_targets_ready = false;
    bool request_widescreen = false;
};

struct PresentationDecision {
    PresentationPath path = PresentationPath::OriginalFramebuffer;
    FallbackReason fallback_reason = FallbackReason::OriginalModeSelected;
    bool use_widescreen_camera = false;

    constexpr bool uses_experimental_renderer() const noexcept {
        return path == PresentationPath::ExperimentalScene;
    }
};

// Selects a presentation path only. This module has no references to the GBA
// bus, CPU, PPU, input, save system, or mutable simulation state.
PresentationDecision decide_presentation(
    const PresentationRequest& request,
    const SceneDescriptor& scene) noexcept;

const char* fallback_reason_name(FallbackReason reason) noexcept;

}  // namespace craftknight::remaster
