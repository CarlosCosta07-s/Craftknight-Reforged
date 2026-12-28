#include "surface_shading.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace craftknight::remaster;
namespace {
int failures=0;
void check(bool condition,const char* message) {
    if(!condition){std::cerr<<"FAIL: "<<message<<'\n';++failures;}
}
SurfaceFragment front_fragment() {
    SurfaceFragment fragment;
    fragment.world_position={0,0,0};
    fragment.geometric_normal={0,0,1};
    fragment.tangent={1,0,0};
    fragment.bitangent={0,1,0};
    fragment.u=0.25f;
    fragment.v=0.25f;
    fragment.camera_depth=1.0f;
    return fragment;
}
}
int main() {
    std::string error;
    Rgba8 output{};

    SurfaceMaterial flat;
    flat.tint={180,100,40,255};
    SurfaceLighting ambient;
    ambient.directional.direction={0,0,1};
    ambient.directional.ambient=1.0f;
    ambient.directional.diffuse=0.0f;
    check(shade_surface_fragment(flat,ambient,front_fragment(),&output,&error),
          "shades a flat pixel-art material");
    check(output.r==180&&output.g==100&&output.b==40&&output.a==255,
          "ambient-only shading preserves the authored base color");

    SurfaceMaterial textured;
    textured.tint={255,255,255,255};
    textured.albedo.width=2;
    textured.albedo.height=2;
    textured.albedo.pixels={
        {255,0,0,255},{0,255,0,255},
        {0,0,255,255},{255,255,255,255}
    };
    check(shade_surface_fragment(textured,ambient,front_fragment(),&output,&error),
          "samples a pixel-art albedo texture");
    check(output.r==255&&output.g==0&&output.b==0,
          "nearest albedo sampling selects one exact source texel");
    SurfaceFragment other_uv=front_fragment();
    other_uv.u=0.75f;
    check(shade_surface_fragment(textured,ambient,other_uv,&output,&error),
          "samples a second texture texel");
    check(output.r==0&&output.g==255&&output.b==0,
          "nearest sampling does not blend adjacent texture colors");

    SurfaceMaterial bump;
    bump.tint={255,255,255,255};
    bump.tangent_normal.width=1;
    bump.tangent_normal.height=1;
    bump.tangent_normal.pixels={{255,128,128,255}}; // Tangent-space +X.
    SurfaceLighting side_light;
    side_light.directional.direction={1,0,0};
    side_light.directional.ambient=0.0f;
    side_light.directional.diffuse=1.0f;
    check(shade_surface_fragment(bump,side_light,front_fragment(),&output,&error),
          "evaluates a hand-authored tangent-space bump map");
    check(output.r>245&&output.g>245&&output.b>245,
          "bump-map normal responds to a side directional light");

    SurfaceLighting point_lighting;
    point_lighting.directional.ambient=0.0f;
    point_lighting.directional.diffuse=0.0f;
    point_lighting.point_lights.push_back({{0,0,1},{255,200,100,255},2.0f,1.0f});
    SurfaceFragment near_fragment=front_fragment();
    near_fragment.world_position={0,0,0.5f};
    SurfaceFragment far_fragment=front_fragment();
    far_fragment.world_position={0,0,0};
    Rgba8 near_color{},far_color{};
    check(shade_surface_fragment(flat,point_lighting,near_fragment,&near_color,&error),
          "shades a fragment near a local light");
    check(shade_surface_fragment(flat,point_lighting,far_fragment,&far_color,&error),
          "shades a fragment farther from a local light");
    check(near_color.r>far_color.r,
          "point light contribution attenuates with distance");

    SurfaceLighting fog_lighting=ambient;
    fog_lighting.fog.enabled=true;
    fog_lighting.fog.color={20,80,140,255};
    fog_lighting.fog.start_distance=0.0f;
    fog_lighting.fog.density=1.0f;
    SurfaceFragment distant=front_fragment();
    distant.camera_depth=100.0f;
    check(shade_surface_fragment(flat,fog_lighting,distant,&output,&error),
          "applies the atmospheric fog stage");
    check(std::abs(static_cast<int>(output.r)-20)<=1&&
          std::abs(static_cast<int>(output.g)-80)<=1&&
          std::abs(static_cast<int>(output.b)-140)<=1,
          "distant surfaces converge to the authored fog color");

    SurfaceMaterial invalid=flat;
    invalid.bump_strength=1.5f;
    check(!shade_surface_fragment(invalid,ambient,front_fragment(),&output,&error),
          "rejects out-of-range bump strength");
    check(!error.empty(),"invalid material returns a diagnostic");
    SurfaceLighting too_many;
    too_many.point_lights.resize(65);
    check(!validate_surface_lighting(too_many,&error),
          "rejects more than 64 local lights");
    SurfaceTexture bad;
    bad.width=2;bad.height=2;bad.pixels.resize(3);
    check(sample_surface_nearest(bad,0.5f,0.5f).r==255,
          "invalid texture sampling falls back safely");

    if(failures){std::cerr<<failures<<" surface shading test(s) failed\n";return EXIT_FAILURE;}
    std::cout<<"All Eastward-inspired surface shading tests passed\n";
    return EXIT_SUCCESS;
}
