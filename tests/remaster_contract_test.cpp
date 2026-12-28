#include "remaster_contract.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using craftknight::remaster::FallbackReason;
using craftknight::remaster::PlayMode;
using craftknight::remaster::PresentationPath;
using craftknight::remaster::PresentationRequest;
using craftknight::remaster::SceneDescriptor;
using craftknight::remaster::SceneKind;
using craftknight::remaster::decide_presentation;

namespace {
int failures = 0;

void check(bool condition, const char* name) {
    if (!condition) {
        std::cerr << "FAIL: " << name << '\n';
        ++failures;
    }
}

SceneDescriptor verified_overworld() {
    SceneDescriptor scene;
    scene.scene_id = 0x1001;
    scene.kind = SceneKind::Overworld;
    scene.map_width_tiles = 64;
    scene.map_height_tiles = 48;
    scene.tile_world_size = 1.0f;
    scene.identity_verified = true;
    scene.map_grid_verified = true;
    scene.geometry_ready = true;
    scene.required_assets_ready = true;
    scene.sprite_projection_verified = true;
    scene.occlusion_data_verified = true;
    scene.widescreen_bounds_verified = true;
    return scene;
}

PresentationRequest experimental_request() {
    PresentationRequest request;
    request.mode = PlayMode::ExperimentalRemaster;
    request.renderer_ready = true;
    request.render_targets_ready = true;
    request.request_widescreen = true;
    return request;
}
}  // namespace

int main() {
    const SceneDescriptor valid = verified_overworld();

    // Stable Original Mode wins even if experimental prerequisites exist.
    {
        PresentationRequest request = experimental_request();
        request.mode = PlayMode::Original;
        const auto decision = decide_presentation(request, valid);
        check(decision.path == PresentationPath::OriginalFramebuffer,
              "Original Mode remains the default presentation path");
        check(decision.fallback_reason == FallbackReason::OriginalModeSelected,
              "Original Mode does not depend on remaster readiness");
    }

    // Renderer and scene failures must fail closed to the original image.
    {
        auto request = experimental_request();
        request.renderer_ready = false;
        const auto decision = decide_presentation(request, valid);
        check(decision.path == PresentationPath::OriginalFramebuffer,
              "missing renderer falls back to original frame");
        check(decision.fallback_reason == FallbackReason::RendererUnavailable,
              "missing renderer reports a precise reason");
    }
    {
        auto request = experimental_request();
        request.render_targets_ready = false;
        const auto decision = decide_presentation(request, valid);
        check(decision.fallback_reason == FallbackReason::RenderTargetsUnavailable,
              "missing render targets fall back");
    }
    {
        auto scene = valid;
        scene.kind = SceneKind::Unknown;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::UnknownScene,
              "unknown scene falls back");
    }
    {
        auto scene = valid;
        scene.identity_verified = false;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::SceneIdentityUnverified,
              "unverified scene identity falls back");
    }
    {
        auto scene = valid;
        scene.map_grid_verified = false;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::MapGridUnverified,
              "unverified map grid falls back");
    }
    {
        auto scene = valid;
        scene.map_width_tiles = 0;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::InvalidWorldBounds,
              "empty map bounds fall back");
    }
    {
        auto scene = valid;
        scene.tile_world_size = std::numeric_limits<float>::quiet_NaN();
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::InvalidWorldBounds,
              "non-finite world scale falls back");
    }
    {
        auto scene = valid;
        scene.geometry_ready = false;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::GeometryUnavailable,
              "missing geometry falls back");
    }
    {
        auto scene = valid;
        scene.required_assets_ready = false;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::RequiredAssetsUnavailable,
              "missing assets fall back");
    }
    {
        auto scene = valid;
        scene.sprite_projection_verified = false;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::SpriteProjectionUnverified,
              "unverified sprite projection falls back");
    }
    {
        auto scene = valid;
        scene.occlusion_data_verified = false;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.fallback_reason == FallbackReason::OcclusionDataUnverified,
              "unverified occlusion data falls back");
    }

    // Only fully validated scenes can use the experimental renderer.
    {
        const auto decision = decide_presentation(experimental_request(), valid);
        check(decision.path == PresentationPath::ExperimentalScene,
              "validated overworld can use experimental renderer");
        check(decision.fallback_reason == FallbackReason::None,
              "validated scene has no fallback reason");
        check(decision.use_widescreen_camera,
              "validated overworld may use verified widescreen bounds");
    }
    {
        auto scene = valid;
        scene.kind = SceneKind::Interior;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.path == PresentationPath::ExperimentalScene,
              "validated interior can use experimental renderer");
        check(!decision.use_widescreen_camera,
              "interior does not inherit overworld widescreen authorization");
    }
    {
        auto scene = valid;
        scene.widescreen_bounds_verified = false;
        const auto decision = decide_presentation(experimental_request(), scene);
        check(decision.path == PresentationPath::ExperimentalScene,
              "scene can remaster with native framing");
        check(!decision.use_widescreen_camera,
              "unverified wide bounds keep native framing");
    }

    if (failures != 0) {
        std::cerr << failures << " remaster contract test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout << "All remaster contract tests passed\n";
    return EXIT_SUCCESS;
}
