#pragma once

#include "remaster_tilemap.h"

#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

struct RemasterBackgroundPlacement {
    std::uint8_t background_index=0;
    TilemapWorldMapping world_mapping{};
};

struct RemasterSceneBuildRequest {
    // One calibrated placement for each BG tilemap layer used by this scene.
    std::vector<RemasterBackgroundPlacement> background_layers;
    // OAM screen positions are converted only through this calibrated mapping.
    ScreenWorldMapping sprite_mapping{};
    CameraProfile camera_profile=CameraProfile::OriginalOverworldTopDown;
    Vec3 camera_target{};
    float camera_visible_world_height=16.0f;
    SurfaceLighting lighting{};
    Rgba8 clear_color{23,31,43,255};
};

struct RemasterSceneBuildStats {
    std::uint32_t background_layers_built=0;
    std::uint32_t textured_tile_cells=0;
    std::uint32_t sprites_built=0;
};

// Assemble a CPU reference Scene from source-pinned texture/tilemap catalogs.
// Only captured BG tile cells and captured OBJ sprites are included. No world
// origin, map scale, wall height, roof geometry or sprite location is guessed:
// all coordinate transforms are explicit in the request.
bool build_remaster_scene_from_catalogs(
    const RemasterTextureCatalog& textures,
    const RemasterTilemapCatalog& tilemaps,
    const RemasterSceneBuildRequest& request,
    Scene* output,
    RemasterSceneBuildStats* stats=nullptr,
    std::string* error=nullptr);

}  // namespace craftknight::remaster
