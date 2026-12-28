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

    if(failures){
        std::cerr<<failures<<" renderer tests failed\n";
        return EXIT_FAILURE;
    }
    std::cout<<"All textured-sprite and original-camera tests passed\n";
    return EXIT_SUCCESS;
}
