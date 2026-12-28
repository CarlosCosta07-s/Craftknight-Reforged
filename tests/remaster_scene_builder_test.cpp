#include "remaster_scene_builder.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace craftknight::remaster;

namespace {
int failures=0;
void check(bool value,const char* message) {
    if(!value){std::cerr<<"FAIL: "<<message<<'\n';++failures;}
}
bool close(float a,float b) {
    return std::abs(a-b)<1.0e-5f;
}
RemasterTextureCatalog make_textures() {
    RemasterTextureCatalog textures;
    textures.source_rom_sha1="cbc4382b1fff2e1b2d3112ae8fbf290aec662121";

    RemasterTextureAsset tile;
    tile.id="bg0_tile_0001_pal_02";
    tile.kind=RemasterTextureKind::BackgroundTile;
    tile.source_index=0;
    tile.color_depth=4;
    tile.palette_bank=2;
    tile.priority=255;
    tile.source_tile_numbers={1};
    tile.texture.width=8;
    tile.texture.height=8;
    tile.texture.pixels.assign(64,{40,70,90,255});
    textures.assets.push_back(tile);

    RemasterTextureAsset second_tile=tile;
    second_tile.id="bg1_tile_0001_pal_02";
    second_tile.source_index=1;
    textures.assets.push_back(second_tile);

    RemasterTextureAsset sprite;
    sprite.id="obj_oam_007_frame0";
    sprite.kind=RemasterTextureKind::Sprite;
    sprite.source_index=7;
    sprite.screen_x=8;
    sprite.screen_y=12;
    sprite.color_depth=8;
    sprite.palette_bank=255;
    sprite.priority=1;
    sprite.source_tile_numbers={33};
    sprite.texture.width=8;
    sprite.texture.height=16;
    sprite.texture.pixels.assign(128,{220,80,40,255});
    textures.assets.push_back(sprite);
    return textures;
}
RemasterTilemapCatalog make_tilemaps() {
    RemasterTilemapCatalog catalog;
    catalog.source_rom_sha1="cbc4382b1fff2e1b2d3112ae8fbf290aec662121";
    RemasterTilemap map;
    map.background_index=0;
    map.color_depth=4;
    map.width_tiles=2;
    map.height_tiles=1;
    map.scroll_x=3;
    map.scroll_y=5;
    map.screen_base=0x800;
    map.cells={
        {1,2,true,false,0},
        {0,0,false,false,kNoRemasterTileTexture}
    };
    map.priority=2;
    catalog.tilemaps.push_back(map);

    RemasterTilemap second_map=map;
    second_map.background_index=1;
    second_map.priority=0;
    second_map.cells[0].texture_asset_index=1;
    catalog.tilemaps.push_back(second_map);
    return catalog;
}
RemasterSceneBuildRequest make_request() {
    RemasterSceneBuildRequest request;
    RemasterBackgroundPlacement layer;
    layer.background_index=0;
    layer.world_mapping.world_origin={10,20,0};
    layer.world_mapping.world_per_tile_x={2,0,0};
    layer.world_mapping.world_per_tile_y={0,-2,0};
    layer.world_mapping.front_normal={0,0,1};
    request.background_layers.push_back(layer);
    RemasterBackgroundPlacement second_layer=layer;
    second_layer.background_index=1;
    second_layer.world_mapping.world_origin={30,20,0};
    request.background_layers.insert(request.background_layers.begin(),second_layer);

    request.sprite_mapping.world_at_screen_origin={0,0,0};
    request.sprite_mapping.world_per_screen_x={0.25f,0,0};
    request.sprite_mapping.world_per_screen_y={0,-0.30f,0};
    request.sprite_mapping.world_units_per_texture_texel=0.25f;
    request.camera_profile=CameraProfile::OriginalOverworldTopDown;
    request.camera_target={11,19,0};
    request.camera_visible_world_height=12.0f;
    request.lighting.directional.direction={0,0,1};
    request.lighting.directional.ambient=1.0f;
    request.lighting.directional.diffuse=0.0f;
    return request;
}
}

int main() {
    const RemasterTextureCatalog textures=make_textures();
    const RemasterTilemapCatalog tilemaps=make_tilemaps();
    const RemasterSceneBuildRequest request=make_request();
    Scene scene;
    RemasterSceneBuildStats stats;
    std::string error;

    check(build_remaster_scene_from_catalogs(
              textures,tilemaps,request,&scene,&stats,&error),
          "assembles original BG tilemap and captured OBJ sprites into one CPU scene");
    check(stats.background_layers_built==2&&stats.textured_tile_cells==2&&
          stats.sprites_built==1,
          "reports the captured layers, visible tiles and sprites");
    check(scene.meshes.size()==2&&scene.meshes[0].vertices.size()==4&&
          scene.meshes[0].triangles.size()==2&&
          scene.meshes[1].vertices.size()==4&&scene.meshes[1].triangles.size()==2,
          "contains one flat grid mesh for each captured BG layer");
    check(scene.meshes[0].vertices[0].position.x==30.0f&&
          scene.meshes[1].vertices[0].position.x==10.0f,
          "draws lower numeric BG priority first even when placements arrive in reverse order");
    check(scene.materials.size()==2&&scene.materials[0].albedo.width==8&&
          scene.materials[1].albedo.width==8,
          "binds original 8x8 BG tile materials in hardware priority order");
    check(scene.sprites.size()==1&&scene.sprites[0].id==8,
          "uses the captured OAM index as the sprite identity");
    if(scene.sprites.size()==1) {
        const PixelSprite& sprite=scene.sprites[0];
        check(close(sprite.foot_position.x,3.0f)&&
              close(sprite.foot_position.y,-8.4f)&&
              close(sprite.foot_position.z,0.0f),
              "maps the captured OAM foot anchor using explicit screen-to-world calibration");
        check(close(sprite.world_width,2.0f)&&close(sprite.world_height,4.0f),
              "preserves source sprite aspect and texel scale");
        check(sprite.priority==1,"preserves captured GBA sprite priority");
    }
    check(scene.camera.orthographic_height==12.0f,
          "uses the requested original-overworld camera family");
    check(scene.lighting.directional.ambient==1.0f,
          "copies the isolated scene lighting configuration");

    // When priorities tie, lower-numbered GBA BG wins (BG0 before BG1).
    RemasterTilemapCatalog tie_priority_maps=tilemaps;
    tie_priority_maps.tilemaps[1].priority=2;
    check(build_remaster_scene_from_catalogs(
              textures,tie_priority_maps,request,&scene,&stats,&error),
          "assembles BG layers with equal hardware priority");
    check(scene.meshes.size()==2&&
          scene.meshes[0].vertices[0].position.x==10.0f&&
          scene.meshes[1].vertices[0].position.x==30.0f,
          "uses BG0-before-BG1 tie order for equal-priority backgrounds");

    RemasterTextureCatalog wrong_rom=textures;
    wrong_rom.source_rom_sha1="0000000000000000000000000000000000000000";
    check(!build_remaster_scene_from_catalogs(
              wrong_rom,tilemaps,request,&scene,&stats,&error),
          "rejects texture/tilemap catalogs with an unpinned ROM identity");

    RemasterSceneBuildRequest missing_layer=request;
    missing_layer.background_layers[0].background_index=2;
    check(!build_remaster_scene_from_catalogs(
              textures,tilemaps,missing_layer,&scene,&stats,&error),
          "fails closed when a requested BG tilemap is absent");

    RemasterSceneBuildRequest duplicate_layer=request;
    duplicate_layer.background_layers.push_back(duplicate_layer.background_layers[0]);
    check(!build_remaster_scene_from_catalogs(
              textures,tilemaps,duplicate_layer,&scene,&stats,&error),
          "rejects duplicate BG layer placements");

    RemasterSceneBuildRequest independent_sprite_scale=request;
    independent_sprite_scale.sprite_mapping.world_units_per_texture_texel=0.5f;
    check(build_remaster_scene_from_catalogs(
              textures,tilemaps,independent_sprite_scale,&scene,&stats,&error),
          "allows square sprite texel scale to differ from ground screen projection");
    if(scene.sprites.size()==1) {
        check(close(scene.sprites[0].world_width,4.0f)&&
              close(scene.sprites[0].world_height,8.0f),
              "changes sprite size uniformly without changing the calibrated ground basis");
    }

    RemasterSceneBuildRequest invalid_sprite_mapping=request;
    invalid_sprite_mapping.sprite_mapping.world_per_screen_y={0.25f,0.0f,0.0f};
    check(!build_remaster_scene_from_catalogs(
              textures,tilemaps,invalid_sprite_mapping,&scene,&stats,&error),
          "rejects collinear screen-to-ground basis vectors");

    RemasterSceneBuildRequest custom_camera=request;
    custom_camera.camera_profile=CameraProfile::Custom;
    check(!build_remaster_scene_from_catalogs(
              textures,tilemaps,custom_camera,&scene,&stats,&error),
          "rejects an unconfigured custom camera instead of guessing its pose");

    if(failures) {
        std::cerr<<failures<<" remaster scene builder test(s) failed\n";
        return EXIT_FAILURE;
    }
    std::cout<<"All remaster scene builder tests passed\n";
    return EXIT_SUCCESS;
}
