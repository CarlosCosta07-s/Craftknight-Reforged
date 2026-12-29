#include "software_renderer.h"

#include <cstdlib>
#include <iostream>
using namespace craftknight::remaster;

namespace {
int failures=0;
void check(bool ok,const char* name){
    if(!ok){std::cerr<<"FAIL: "<<name<<'\n';++failures;}
}
PixelSprite four_color_sprite(){
    PixelSprite sprite;
    sprite.id=1;
    sprite.texture.width=2;
    sprite.texture.height=2;
    sprite.texture.texels={{255,0,0,255},{0,255,0,255},
                           {0,0,255,255},{255,255,255,255}};
    sprite.foot_position={0,0,0};
    sprite.world_width=2.0f;
    sprite.world_height=2.0f;
    return sprite;
}
Mesh wall(){
    Mesh mesh;
    mesh.vertices={{{-5,-1,0}},{{5,-1,0}},{{5,-1,20}},{{-5,-1,20}}};
    mesh.triangles={{0,1,2,{160,160,160,255}},{0,2,3,{160,160,160,255}}};
    return mesh;
}
Mesh equal_depth_bg(std::uint32_t composition_order,Rgba8 color){
    Mesh mesh;
    mesh.vertices={
        {{-1,0,0}},{{1,0,0}},{{1,2,0}},{{-1,2,0}}
    };
    mesh.triangles={
        {0,1,2,color,kNoSurfaceMaterial,composition_order},
        {0,2,3,color,kNoSurfaceMaterial,composition_order}
    };
    return mesh;
}
Scene equal_depth_composition_scene(){
    Scene scene;
    scene.camera.position={0,0,10};
    scene.camera.target={0,0,0};
    scene.camera.world_up={0,1,0};
    scene.camera.projection=CameraProjection::Orthographic;
    scene.camera.orthographic_height=4.0f;
    scene.lighting.directional.ambient=1.0f;
    scene.lighting.directional.diffuse=0.0f;
    return scene;
}
}

int main(){
    SoftwareRenderer renderer;
    Image image;
    RenderStats stats;
    std::string error;

    Scene scene;
    configure_original_camera(scene.camera,CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    scene.sprites.push_back(four_color_sprite());
    check(renderer.render(scene,320,240,&image,&stats,&error),"renders textured sprite scene");
    check(stats.sprites_submitted==1&&stats.sprites_drawn==1,"world-space sprite is visible");
    check(image.pixel(151,99)!=nullptr&&image.pixel(151,99)->r==255&&image.pixel(151,99)->g==0,
          "top-left screen sample uses the exact top-left texture texel");
    check(image.pixel(165,99)!=nullptr&&image.pixel(165,99)->g==255&&image.pixel(165,99)->r==0,
          "top-right screen sample uses the exact top-right texture texel");
    check(image.pixel(151,115)!=nullptr&&image.pixel(151,115)->b==255,
          "bottom-left screen sample uses the exact bottom-left texture texel");
    check(image.pixel(165,115)!=nullptr&&image.pixel(165,115)->r==255&&
          image.pixel(165,115)->g==255&&image.pixel(165,115)->b==255,
          "bottom-right screen sample uses the exact bottom-right texture texel");

    Scene alpha_scene;
    configure_original_camera(alpha_scene.camera,CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    alpha_scene.clear_color={12,34,56,255};
    auto alpha_sprite=four_color_sprite();
    alpha_sprite.texture.texels[0].a=0;
    alpha_scene.sprites.push_back(alpha_sprite);
    check(renderer.render(alpha_scene,320,240,&image,&stats,&error),"renders transparent sprite texture");
    check(image.pixel(151,99)!=nullptr&&image.pixel(151,99)->r==12&&
          image.pixel(151,99)->g==34&&image.pixel(151,99)->b==56,
          "transparent texel leaves the 3D scene visible");
    check(stats.sprite_fragments_drawn>0,"textured sprite rasterizes fragments");

    // Transparent environment texels must leave the depth buffer untouched,
    // otherwise trees/foliage cut-outs would hide original character sprites.
    Scene transparent_environment;
    configure_original_camera(transparent_environment.camera,
        CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    SurfaceMaterial cutout_material;
    cutout_material.albedo.width=1;
    cutout_material.albedo.height=1;
    cutout_material.albedo.pixels={{255,255,255,0}};
    transparent_environment.materials.push_back(cutout_material);
    Mesh cutout_wall=wall();
    for(Triangle& triangle:cutout_wall.triangles)triangle.material_index=0;
    transparent_environment.meshes.push_back(cutout_wall);
    transparent_environment.sprites.push_back(four_color_sprite());
    check(renderer.render(transparent_environment,320,240,&image,&stats,&error),
          "renders a transparent environment cut-out in front of a sprite");
    check(stats.sprites_drawn==1,
          "fully transparent environment fragments do not occlude character sprites");
    const Rgba8* through_cutout=image.pixel(151,99);
    check(through_cutout&&through_cutout->r==255&&through_cutout->g==0&&
          through_cutout->b==0,
          "original sprite pixels remain visible through transparent environment texels");

    Scene flipped;
    configure_original_camera(flipped.camera,CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    auto flip_sprite=four_color_sprite();
    flip_sprite.flip_x=true;
    flipped.sprites.push_back(flip_sprite);
    check(renderer.render(flipped,320,240,&image,&stats,&error),"renders horizontally flipped texture");
    check(image.pixel(151,99)!=nullptr&&image.pixel(151,99)->g==255,
          "horizontal flip maps the top-right texel to the top-left screen side");
    check(image.pixel(165,99)!=nullptr&&image.pixel(165,99)->r==255,
          "horizontal flip maps the top-left texel to the top-right screen side");

    Scene occlusion;
    configure_original_camera(occlusion.camera,CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    occlusion.sprites.push_back(four_color_sprite());
    occlusion.meshes.push_back(wall());
    check(renderer.render(occlusion,320,240,&image,&stats,&error),"renders environment occlusion");
    check(stats.sprites_drawn==0,"nearer environment geometry occludes the textured billboard");

    // Perspective geometry crossing the near plane must be clipped rather
    // than discarded as a whole triangle. UV/material interpolation remains
    // valid at the generated intersections.
    Scene near_plane_scene;
    near_plane_scene.camera.position={0,0,0};
    near_plane_scene.camera.target={0,0,1};
    near_plane_scene.camera.world_up={0,1,0};
    near_plane_scene.camera.projection=CameraProjection::Perspective;
    near_plane_scene.camera.vertical_fov_degrees=90.0f;
    near_plane_scene.camera.near_plane=1.0f;
    near_plane_scene.lighting.directional.ambient=1.0f;
    near_plane_scene.lighting.directional.diffuse=0.0f;
    SurfaceMaterial near_material;
    near_material.albedo.width=1;
    near_material.albedo.height=1;
    near_material.albedo.pixels={{220,80,40,255}};
    near_plane_scene.materials.push_back(near_material);
    Mesh crossing_triangle;
    crossing_triangle.vertices={
        {{-0.5f,-0.5f,0.5f},{0,0,-1},{1,0,0},{0,1,0},0.0f,1.0f},
        {{0.8f,-0.6f,2.0f},{0,0,-1},{1,0,0},{0,1,0},1.0f,1.0f},
        {{0.0f,0.8f,2.0f},{0,0,-1},{1,0,0},{0,1,0},0.5f,0.0f}
    };
    crossing_triangle.triangles={{0,1,2,{255,255,255,255},0}};
    near_plane_scene.meshes.push_back(crossing_triangle);
    check(renderer.render(near_plane_scene,64,64,&image,&stats,&error),
          "renders a perspective triangle crossing the camera near plane");
    check(stats.triangles_drawn==1&&stats.material_fragments_shaded>0,
          "near-plane clipping retains the visible portion of crossing geometry");
    bool clipped_color_visible=false;
    for(const Rgba8& pixel:image.pixels) {
        if(pixel.r==220&&pixel.g==80&&pixel.b==40) {
            clipped_color_visible=true;
            break;
        }
    }
    check(clipped_color_visible,
          "clipped triangle keeps its original material on the visible region");

    Scene fully_behind_near_plane=near_plane_scene;
    for(Vertex& vertex:fully_behind_near_plane.meshes[0].vertices)
        vertex.position.z=0.25f;
    check(renderer.render(fully_behind_near_plane,64,64,&image,&stats,&error),
          "accepts a triangle fully behind the near plane without rasterizing it");
    check(stats.material_fragments_shaded==0,
          "fully hidden near-plane geometry produces no fragments");

    Scene invalid;
    configure_original_camera(invalid.camera,CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    PixelSprite bad_texture=four_color_sprite();
    bad_texture.texture.texels.pop_back();
    invalid.sprites.push_back(bad_texture);
    check(!renderer.render(invalid,320,240,&image,&stats,&error),"rejects incomplete sprite texture");
    check(!error.empty(),"invalid texture reports diagnostic");

    Scene bad_mesh;
    configure_original_camera(bad_mesh.camera,CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    Mesh broken;
    broken.vertices={{{0,0,0}}};
    broken.triangles={{0,2,0,{255,0,0,255}}};
    bad_mesh.meshes.push_back(broken);
    check(!renderer.render(bad_mesh,320,240,&image,&stats,&error),"rejects invalid mesh index");

    Scene bad_camera;
    bad_camera.camera.target=bad_camera.camera.position;
    check(!renderer.render(bad_camera,320,240,&image,&stats,&error),"rejects degenerate camera");
    check(!renderer.render(scene,0,240,&image,&stats,&error),"rejects zero-size target");
    check(!renderer.render(scene,4097,240,&image,&stats,&error),"rejects oversized target");

    Camera overworld,battle;
    configure_original_camera(overworld,CameraProfile::OriginalOverworldTopDown,{2,3,0},18.0f);
    configure_original_camera(battle,CameraProfile::OriginalBattleSideScroll,{2,3,0},12.0f);
    check(overworld.position.x==overworld.target.x,"overworld camera stays aligned to original cardinal map axis");
    check(overworld.world_up.y==1.0f&&overworld.world_up.z==0.0f,"overworld camera keeps map north as screen-up");
    check(battle.world_up.z==1.0f&&battle.position.z-battle.target.z<10.0f,
          "battle camera keeps a separate side-scrolling composition");

    Scene side_scene;
    side_scene.camera=battle;
    side_scene.sprites.push_back(four_color_sprite());
    check(renderer.render(side_scene,320,240,&image,&stats,&error),"side-scroll camera profile renders a textured sprite");


    Scene textured_mesh;
    configure_original_camera(textured_mesh.camera,CameraProfile::OriginalOverworldTopDown,{0,0,0},8.0f);
    textured_mesh.lighting.directional.direction={0,0,1};
    textured_mesh.lighting.directional.ambient=1.0f;
    textured_mesh.lighting.directional.diffuse=0.0f;
    SurfaceMaterial pixel_material;
    pixel_material.albedo.width=2;
    pixel_material.albedo.height=2;
    pixel_material.albedo.pixels={{255,0,0,255},{0,255,0,255},
                                  {0,0,255,255},{255,255,255,255}};
    textured_mesh.materials.push_back(pixel_material);
    Mesh textured_quad;
    textured_quad.vertices={
        {{-3,-3,0},{0,0,1},{1,0,0},{0,1,0},0,1},
        {{3,-3,0},{0,0,1},{1,0,0},{0,1,0},1,1},
        {{3,3,0},{0,0,1},{1,0,0},{0,1,0},1,0},
        {{-3,3,0},{0,0,1},{1,0,0},{0,1,0},0,0}
    };
    textured_quad.triangles={{0,1,2,{255,255,255,255},0},
                             {0,2,3,{255,255,255,255},0}};
    textured_mesh.meshes.push_back(textured_quad);
    check(renderer.render(textured_mesh,320,240,&image,&stats,&error),
          "rasterizes a mesh using an original-art albedo material");
    const auto has_color=[&](Rgba8 wanted){
        for(const Rgba8& pixel:image.pixels)
            if(pixel.r==wanted.r&&pixel.g==wanted.g&&pixel.b==wanted.b&&pixel.a==wanted.a)return true;
        return false;
    };
    check(has_color({255,0,0,255})&&has_color({0,255,0,255})&&
          has_color({0,0,255,255})&&has_color({255,255,255,255}),
          "mesh UVs sample exact albedo texels without filtering");
    check(stats.material_fragments_shaded>0,
          "mesh fragments pass through the integrated surface shader");

    Scene flat_light=textured_mesh;
    flat_light.lighting.directional.direction={1,0,0};
    flat_light.lighting.directional.ambient=0.0f;
    flat_light.lighting.directional.diffuse=1.0f;
    flat_light.materials[0].albedo.width=1;
    flat_light.materials[0].albedo.height=1;
    flat_light.materials[0].albedo.pixels={{255,255,255,255}};
    flat_light.materials[0].tangent_normal.width=0;
    flat_light.materials[0].tangent_normal.height=0;
    flat_light.materials[0].tangent_normal.pixels.clear();
    check(renderer.render(flat_light,320,240,&image,&stats,&error),
          "renders a flat material under a side directional light");
    const Rgba8 flat_sample=*image.pixel(160,120);
    Scene bumped_light=flat_light;
    bumped_light.materials[0].tangent_normal.width=1;
    bumped_light.materials[0].tangent_normal.height=1;
    bumped_light.materials[0].tangent_normal.pixels={{255,128,128,255}};
    bumped_light.materials[0].bump_strength=1.0f;
    check(renderer.render(bumped_light,320,240,&image,&stats,&error),
          "renders a tangent-normal mapped mesh");
    const Rgba8 bumped_sample=*image.pixel(160,120);
    check(flat_sample.r<bumped_sample.r&&bumped_sample.r>245,
          "bump map changes per-fragment lighting while keeping the albedo texel");

    Scene invalid_material=textured_mesh;
    invalid_material.meshes[0].triangles[0].material_index=8;
    check(!renderer.render(invalid_material,320,240,&image,&stats,&error),
          "rejects mesh triangle with invalid material index");

    // Environment lighting/fog must never be baked into the original character pixels.
    Scene sprite_pixel_isolation;
    configure_original_camera(sprite_pixel_isolation.camera,
        CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    sprite_pixel_isolation.lighting.directional.direction={1,0,0};
    sprite_pixel_isolation.lighting.directional.ambient=0.0f;
    sprite_pixel_isolation.lighting.directional.diffuse=1.0f;
    sprite_pixel_isolation.lighting.fog.enabled=true;
    sprite_pixel_isolation.lighting.fog.color={8,16,24,255};
    sprite_pixel_isolation.lighting.fog.start_distance=0.0f;
    sprite_pixel_isolation.lighting.fog.density=1.0f;

    SurfaceMaterial isolated_wall_material;
    isolated_wall_material.albedo.width=1;
    isolated_wall_material.albedo.height=1;
    isolated_wall_material.albedo.pixels={{255,255,255,255}};
    isolated_wall_material.tangent_normal.width=1;
    isolated_wall_material.tangent_normal.height=1;
    isolated_wall_material.tangent_normal.pixels={{255,128,128,255}};
    sprite_pixel_isolation.materials.push_back(isolated_wall_material);

    Mesh isolated_wall;
    isolated_wall.vertices={
        {{-5,-5,-2},{0,0,1},{1,0,0},{0,1,0},0,1},
        {{5,-5,-2},{0,0,1},{1,0,0},{0,1,0},1,1},
        {{5,5,-2},{0,0,1},{1,0,0},{0,1,0},1,0},
        {{-5,5,-2},{0,0,1},{1,0,0},{0,1,0},0,0}
    };
    isolated_wall.triangles={{0,1,2,{255,255,255,255},0},
                             {0,2,3,{255,255,255,255},0}};
    sprite_pixel_isolation.meshes.push_back(isolated_wall);
    sprite_pixel_isolation.sprites.push_back(four_color_sprite());
    check(renderer.render(sprite_pixel_isolation,320,240,&image,&stats,&error),
          "renders lit environment and original sprite in the same scene");
    check(stats.material_fragments_shaded>0&&stats.sprite_fragments_drawn>0,
          "both environment material and sprite passes execute");
    const Rgba8* isolated_red=image.pixel(151,99);
    const Rgba8* isolated_green=image.pixel(165,99);
    const Rgba8* isolated_blue=image.pixel(151,115);
    const Rgba8* isolated_white=image.pixel(165,115);
    check(isolated_red&&isolated_red->r==255&&isolated_red->g==0&&isolated_red->b==0,
          "environment light and fog do not alter the original red sprite texel");
    check(isolated_green&&isolated_green->r==0&&isolated_green->g==255&&isolated_green->b==0,
          "environment light and fog do not alter the original green sprite texel");
    check(isolated_blue&&isolated_blue->r==0&&isolated_blue->g==0&&isolated_blue->b==255,
          "environment light and fog do not alter the original blue sprite texel");
    check(isolated_white&&isolated_white->r==255&&isolated_white->g==255&&isolated_white->b==255,
          "environment light and fog do not alter the original white sprite texel");

    Scene obj_priority;
    configure_original_camera(obj_priority.camera,
        CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    PixelSprite obj_back=four_color_sprite();
    obj_back.id=2;
    obj_back.priority=3;
    for(Rgba8& texel:obj_back.texture.texels)texel={0,255,0,255};
    PixelSprite obj_front=four_color_sprite();
    obj_front.id=1;
    obj_front.priority=0;
    for(Rgba8& texel:obj_front.texture.texels)texel={255,0,0,255};
    obj_priority.sprites.push_back(obj_back);
    obj_priority.sprites.push_back(obj_front);
    check(renderer.render(obj_priority,320,240,&image,&stats,&error),
          "renders overlapping sprites using captured GBA OBJ priority");
    const Rgba8* priority_sample=image.pixel(151,99);
    check(priority_sample&&priority_sample->r==255&&priority_sample->g==0,
          "lower GBA priority value remains in front regardless of input vector order");
    check(stats.sprites_submitted==2&&stats.sprites_drawn==1,
          "same-depth lower-priority sprite occludes the background-priority sprite");

    Scene oam_tie_priority;
    configure_original_camera(oam_tie_priority.camera,
        CameraProfile::OriginalOverworldTopDown,{0,0,0},20.0f);
    PixelSprite higher_oam=four_color_sprite();
    higher_oam.id=8;
    higher_oam.priority=1;
    for(Rgba8& texel:higher_oam.texture.texels)texel={0,255,0,255};
    PixelSprite lower_oam=four_color_sprite();
    lower_oam.id=3;
    lower_oam.priority=1;
    for(Rgba8& texel:lower_oam.texture.texels)texel={0,0,255,255};
    oam_tie_priority.sprites.push_back(higher_oam);
    oam_tie_priority.sprites.push_back(lower_oam);
    check(renderer.render(oam_tie_priority,320,240,&image,&stats,&error),
          "renders overlapping same-priority sprites using OAM tie order");
    const Rgba8* oam_tie_sample=image.pixel(151,99);
    check(oam_tie_sample&&oam_tie_sample->r==0&&oam_tie_sample->g==0&&
          oam_tie_sample->b==255,
          "lower OAM index remains in front when OBJ priority is equal");

    Scene obj_over_bg=equal_depth_composition_scene();
    obj_over_bg.meshes.push_back(equal_depth_bg(
        gba_bg_composition_order(0,0),{0,255,0,255}));
    PixelSprite same_priority_obj;
    same_priority_obj.id=1;
    same_priority_obj.oam_index=4;
    same_priority_obj.priority=0;
    same_priority_obj.texture.width=2;
    same_priority_obj.texture.height=2;
    same_priority_obj.texture.texels.assign(4,{255,0,0,255});
    same_priority_obj.foot_position={0,0,0};
    same_priority_obj.world_width=2.0f;
    same_priority_obj.world_height=2.0f;
    obj_over_bg.sprites.push_back(same_priority_obj);
    check(renderer.render(obj_over_bg,320,240,&image,&stats,&error),
          "composites OBJ and BG fragments at identical camera depth");
    const Rgba8* obj_bg_sample=image.pixel(160,60);
    check(obj_bg_sample&&obj_bg_sample->r==255&&obj_bg_sample->g==0,
          "OBJ appears in front of BG when numeric GBA priority is equal");

    Scene bg_over_obj=equal_depth_composition_scene();
    bg_over_obj.meshes.push_back(equal_depth_bg(
        gba_bg_composition_order(0,0),{0,255,0,255}));
    same_priority_obj.priority=1;
    bg_over_obj.sprites.push_back(same_priority_obj);
    check(renderer.render(bg_over_obj,320,240,&image,&stats,&error),
          "composites lower-priority OBJ behind equal-depth BG");
    const Rgba8* bg_obj_sample=image.pixel(160,60);
    check(bg_obj_sample&&bg_obj_sample->r==0&&bg_obj_sample->g==255,
          "BG priority zero occludes OBJ priority one at equal camera depth");

    Scene nearer_sprite_overrides_gba_priority=equal_depth_composition_scene();
    nearer_sprite_overrides_gba_priority.meshes.push_back(equal_depth_bg(
        gba_bg_composition_order(0,0),{0,255,0,255}));
    same_priority_obj.priority=3;
    same_priority_obj.foot_position.z=1.0f;
    nearer_sprite_overrides_gba_priority.sprites.push_back(same_priority_obj);
    check(renderer.render(nearer_sprite_overrides_gba_priority,320,240,&image,&stats,&error),
          "keeps real 3D depth ahead of the secondary GBA priority key");
    const Rgba8* nearer_sprite_sample=image.pixel(160,60);
    check(nearer_sprite_sample&&nearer_sprite_sample->r==255&&
          nearer_sprite_sample->g==0,
          "a physically nearer OBJ can occlude a higher-priority BG surface");

    Scene nearer_bg_overrides_obj_priority=equal_depth_composition_scene();
    Mesh nearer_bg=equal_depth_bg(
        gba_bg_composition_order(0,0),{0,255,0,255});
    for(Vertex& vertex:nearer_bg.vertices)vertex.position.z=1.0f;
    nearer_bg_overrides_obj_priority.meshes.push_back(nearer_bg);
    same_priority_obj.priority=0;
    same_priority_obj.foot_position.z=0.0f;
    nearer_bg_overrides_obj_priority.sprites.push_back(same_priority_obj);
    check(renderer.render(nearer_bg_overrides_obj_priority,320,240,&image,&stats,&error),
          "keeps nearer reconstructed environment geometry in front of a sprite");
    const Rgba8* nearer_bg_sample=image.pixel(160,60);
    check(nearer_bg_sample&&nearer_bg_sample->r==0&&nearer_bg_sample->g==255,
          "3D environment occlusion is not overridden by the GBA OBJ priority key");

    Scene bg_priority_tie=equal_depth_composition_scene();
    Mesh bg1_mesh=equal_depth_bg(
        gba_bg_composition_order(0,1),{0,0,255,255});
    Mesh bg0_mesh=equal_depth_bg(
        gba_bg_composition_order(0,0),{0,255,0,255});
    bg_priority_tie.meshes.push_back(bg1_mesh);
    bg_priority_tie.meshes.push_back(bg0_mesh);
    check(renderer.render(bg_priority_tie,320,240,&image,&stats,&error),
          "composites equal-priority BG layers");
    const Rgba8* bg_tie_sample=image.pixel(160,60);
    check(bg_tie_sample&&bg_tie_sample->r==0&&bg_tie_sample->g==255,
          "BG0 remains in front of BG1 when numeric priority is equal");

    if(failures){
        std::cerr<<failures<<" renderer tests failed\n";
        return EXIT_FAILURE;
    }
    std::cout<<"All textured-sprite and original-camera tests passed\n";
    return EXIT_SUCCESS;
}
