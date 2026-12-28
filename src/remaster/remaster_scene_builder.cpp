#include "remaster_scene_builder.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace craftknight::remaster {
namespace {

constexpr const char* kExpectedRomSha1=
    "cbc4382b1fff2e1b2d3112ae8fbf290aec662121";

void set_error(std::string* error,const char* message) {
    if(error)*error=message;
}
bool finite(Vec3 value) noexcept {
    return std::isfinite(value.x)&&std::isfinite(value.y)&&
           std::isfinite(value.z);
}
}  // namespace

bool build_remaster_scene_from_catalogs(
    const RemasterTextureCatalog& textures,
    const RemasterTilemapCatalog& tilemaps,
    const RemasterSceneBuildRequest& request,
    Scene* output,
    RemasterSceneBuildStats* stats,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"remaster scene output pointer is null");
        return false;
    }
    if(textures.source_rom_sha1!=kExpectedRomSha1||
       tilemaps.source_rom_sha1!=textures.source_rom_sha1) {
        set_error(error,"scene texture and tilemap catalogs do not share the pinned USA ROM identity");
        return false;
    }
    if(request.background_layers.empty()||request.background_layers.size()>4||
       request.camera_profile==CameraProfile::Custom||
       !finite(request.camera_target)||
       !std::isfinite(request.camera_visible_world_height)||
       request.camera_visible_world_height<=0.01f||
       request.camera_visible_world_height>4096.0f) {
        set_error(error,"scene camera or background placement request is invalid");
        return false;
    }
    if(!validate_surface_lighting(request.lighting,error))return false;

    Scene assembled;
    assembled.clear_color=request.clear_color;
    assembled.lighting=request.lighting;
    configure_original_camera(
        assembled.camera,request.camera_profile,
        request.camera_target,request.camera_visible_world_height);

    RemasterSceneBuildStats local_stats;
    struct OrderedBackground {
        const RemasterTilemap* tilemap=nullptr;
        const RemasterBackgroundPlacement* placement=nullptr;
    };
    std::vector<OrderedBackground> ordered_backgrounds;
    ordered_backgrounds.reserve(request.background_layers.size());
    std::set<std::uint8_t> placed_backgrounds;
    for(const RemasterBackgroundPlacement& placement:request.background_layers) {
        if(placement.background_index>3||
           !placed_backgrounds.insert(placement.background_index).second) {
            set_error(error,"scene background placement has an invalid or duplicate BG index");
            return false;
        }
        const auto found=std::find_if(
            tilemaps.tilemaps.begin(),tilemaps.tilemaps.end(),
            [&](const RemasterTilemap& map) {
                return map.background_index==placement.background_index;
            });
        if(found==tilemaps.tilemaps.end()) {
            set_error(error,"scene requests a BG tilemap that is not present in the captured catalog");
            return false;
        }
        ordered_backgrounds.push_back({&*found,&placement});
    }

    // Equal-priority GBA backgrounds are ordered BG0, BG1, BG2, BG3.
    // The CPU z-buffer keeps the first equal-depth fragment, so draw the
    // front-most source BG before layers that are behind it.
    std::sort(
        ordered_backgrounds.begin(),ordered_backgrounds.end(),
        [](const OrderedBackground& left,const OrderedBackground& right) noexcept {
            if(left.tilemap->priority!=right.tilemap->priority)
                return left.tilemap->priority<right.tilemap->priority;
            return left.tilemap->background_index<right.tilemap->background_index;
        });

    for(const OrderedBackground& background:ordered_backgrounds) {
        Mesh layer_mesh;
        if(!build_remaster_tilemap_mesh(
               *background.tilemap,textures,background.placement->world_mapping,
               &layer_mesh,&assembled.materials,error)) {
            if(error&&error->empty())
                *error="failed to build captured BG tilemap mesh";
            return false;
        }
        if(layer_mesh.triangles.empty()) {
            set_error(error,"captured BG tilemap contains no mapped visible source tiles");
            return false;
        }
        local_stats.textured_tile_cells+=
            static_cast<std::uint32_t>(layer_mesh.triangles.size()/2u);
        assembled.meshes.push_back(std::move(layer_mesh));
        ++local_stats.background_layers_built;
    }

    for(const RemasterTextureAsset& asset:textures.assets) {
        if(asset.kind!=RemasterTextureKind::Sprite)continue;
        PixelSprite sprite;
        const std::uint32_t sprite_id=
            static_cast<std::uint32_t>(asset.source_index)+1u;
        if(!instantiate_remaster_sprite_from_capture(
               asset,sprite_id,request.sprite_mapping,&sprite,error)) {
            if(error&&error->empty())
                *error="failed to instantiate captured OBJ sprite";
            return false;
        }
        assembled.sprites.push_back(std::move(sprite));
        ++local_stats.sprites_built;
    }

    if(assembled.meshes.empty()||assembled.materials.empty()) {
        set_error(error,"remaster scene has no reconstructed BG surface materials");
        return false;
    }

    *output=std::move(assembled);
    if(stats)*stats=local_stats;
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
