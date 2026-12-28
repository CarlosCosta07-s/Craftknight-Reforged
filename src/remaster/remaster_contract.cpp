#include "remaster_contract.h"

#include <cmath>

namespace craftknight::remaster {
namespace {

PresentationDecision original(FallbackReason reason) noexcept {
    return {PresentationPath::OriginalFramebuffer, reason, false};
}

bool valid_world_bounds(const SceneDescriptor& scene) noexcept {
    constexpr std::uint16_t kMaxMapDimension = 2048;
    constexpr float kMaxTileWorldSize = 1024.0f;

    return scene.map_width_tiles > 0 &&
           scene.map_height_tiles > 0 &&
           scene.map_width_tiles <= kMaxMapDimension &&
           scene.map_height_tiles <= kMaxMapDimension &&
           std::isfinite(scene.tile_world_size) &&
           scene.tile_world_size > 0.0f &&
           scene.tile_world_size <= kMaxTileWorldSize;
}

}  // namespace

PresentationDecision decide_presentation(
    const PresentationRequest& request,
    const SceneDescriptor& scene) noexcept {
    // Original Mode is the hard default and never depends on renderer readiness.
    if (request.mode != PlayMode::ExperimentalRemaster)
        return original(FallbackReason::OriginalModeSelected);

    if (!request.renderer_ready)
        return original(FallbackReason::RendererUnavailable);
    if (!request.render_targets_ready)
        return original(FallbackReason::RenderTargetsUnavailable);
    if (scene.kind == SceneKind::Unknown || scene.scene_id == 0)
        return original(FallbackReason::UnknownScene);
    if (!scene.identity_verified)
        return original(FallbackReason::SceneIdentityUnverified);
    if (!scene.map_grid_verified)
        return original(FallbackReason::MapGridUnverified);
    if (!valid_world_bounds(scene))
        return original(FallbackReason::InvalidWorldBounds);
    if (!scene.geometry_ready)
        return original(FallbackReason::GeometryUnavailable);
    if (!scene.required_assets_ready)
        return original(FallbackReason::RequiredAssetsUnavailable);
    if (!scene.sprite_projection_verified)
        return original(FallbackReason::SpriteProjectionUnverified);
    if (!scene.occlusion_data_verified)
        return original(FallbackReason::OcclusionDataUnverified);

    // Wide framing is separate authorization. Initially only verified
    // overworld bounds may request a wider camera.
    const bool widescreen = request.request_widescreen &&
                            scene.kind == SceneKind::Overworld &&
                            scene.widescreen_bounds_verified;

    return {PresentationPath::ExperimentalScene, FallbackReason::None, widescreen};
}

const char* fallback_reason_name(FallbackReason reason) noexcept {
    switch (reason) {
        case FallbackReason::None: return "none";
        case FallbackReason::OriginalModeSelected: return "original_mode_selected";
        case FallbackReason::RendererUnavailable: return "renderer_unavailable";
        case FallbackReason::RenderTargetsUnavailable: return "render_targets_unavailable";
        case FallbackReason::UnknownScene: return "unknown_scene";
        case FallbackReason::SceneIdentityUnverified: return "scene_identity_unverified";
        case FallbackReason::MapGridUnverified: return "map_grid_unverified";
        case FallbackReason::InvalidWorldBounds: return "invalid_world_bounds";
        case FallbackReason::GeometryUnavailable: return "geometry_unavailable";
        case FallbackReason::RequiredAssetsUnavailable: return "required_assets_unavailable";
        case FallbackReason::SpriteProjectionUnverified: return "sprite_projection_unverified";
        case FallbackReason::OcclusionDataUnverified: return "occlusion_data_unverified";
    }
    return "unknown_reason";
}

}  // namespace craftknight::remaster
