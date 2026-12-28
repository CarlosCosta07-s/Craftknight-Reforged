#include "remaster_scene_preview_config.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

using namespace craftknight::remaster;

namespace {
int failures=0;
void check(bool value,const char* message) {
    if(!value){std::cerr<<"FAIL: "<<message<<'\n';++failures;}
}
std::string temp_path() {
    const auto stamp=std::chrono::steady_clock::now().time_since_epoch().count();
    return (std::filesystem::temp_directory_path()/
        ("craftknight-scene-preview-"+std::to_string(stamp)+".cfg")).string();
}
void write_text(const std::string& path,const std::string& content) {
    std::ofstream output(path,std::ios::trunc);
    output<<content;
}
const std::string valid_config=
    "# Calibrated values for tests only; never used as game-world defaults.\n"
    "width=640\n"
    "height=480\n"
    "camera=overworld\n"
    "camera_target=0,0,0\n"
    "camera_height=12\n"
    "sprite_origin=1,2,3\n"
    "sprite_pixel_x=0.25,0,0\n"
    "sprite_pixel_y=0,-0.30,0\n"
    "sprite_texel_scale=0.25\n"
    "lighting_direction=0,0,1\n"
    "lighting_ambient=0.8\n"
    "lighting_diffuse=0.2\n"
    "clear_color=12,24,36\n"
    "bg0.enabled=true\n"
    "bg0.origin=10,20,0\n"
    "bg0.tile_x=2,0,0\n"
    "bg0.tile_y=0,-2,0\n"
    "bg0.normal=0,0,1\n"
    "bg1.enabled=false\n";
}

int main() {
    const std::string path=temp_path();
    RemasterScenePreviewConfig config;
    std::string error;

    write_text(path,valid_config);
    check(load_remaster_scene_preview_config(path,&config,&error),
          "loads a complete calibrated scene preview config");
    check(config.width==640&&config.height==480,
          "retains explicit preview resolution");
    check(config.scene.camera_profile==CameraProfile::OriginalOverworldTopDown&&
          config.scene.camera_visible_world_height==12.0f,
          "retains the selected original camera profile and view height");
    check(config.scene.background_layers.size()==1&&
          config.scene.background_layers[0].background_index==0,
          "includes only explicitly enabled BG layers");
    check(config.scene.sprite_mapping.world_units_per_texture_texel==0.25f,
          "retains the explicit per-texel world scale");
    check(config.scene.clear_color.r==12&&config.scene.clear_color.g==24&&
          config.scene.clear_color.b==36,
          "parses optional RGB clear color");

    write_text(path,valid_config+"unknown_option=1\n");
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "rejects unknown configuration keys");

    write_text(path,valid_config+"width=800\n");
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "rejects duplicate configuration keys");

    std::string missing_bg=valid_config;
    const std::string enabled="bg0.enabled=true\n";
    const auto position=missing_bg.find(enabled);
    missing_bg.erase(position,enabled.size());
    write_text(path,missing_bg);
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "does not silently ignore unenabled BG calibration fields");

    std::string disabled_bg=valid_config;
    const std::string bg_fields=
        "bg0.origin=10,20,0\n"
        "bg0.tile_x=2,0,0\n"
        "bg0.tile_y=0,-2,0\n"
        "bg0.normal=0,0,1\n";
    const auto fields=disabled_bg.find(bg_fields);
    disabled_bg.replace(fields,bg_fields.size(),"");
    write_text(path,disabled_bg);
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "requires at least one enabled captured BG layer");

    write_text(path,valid_config+"bg2.enabled=false\nbg2.origin=0,0,0\n");
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "rejects ignored calibration values on disabled BG layers");

    std::string invalid_axis=valid_config;
    const auto axis=invalid_axis.find("sprite_pixel_y=0,-0.30,0");
    invalid_axis.replace(axis,std::string("sprite_pixel_y=0,-0.30,0").size(),
                         "sprite_pixel_y=0,0,0");
    write_text(path,invalid_axis);
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "rejects a degenerate screen-to-ground mapping");
    write_text(path,valid_config);
    check(load_remaster_scene_preview_config(path,&config,&error),
          "accepts foreshortened screen axes with an independent square sprite texel scale");

    std::string bad_camera=valid_config;
    const auto camera=bad_camera.find("camera=overworld");
    bad_camera.replace(camera,std::string("camera=overworld").size(),"camera=isometric");
    write_text(path,bad_camera);
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "rejects camera profiles that do not match the original game");

    std::string bad_resolution=valid_config;
    const auto resolution=bad_resolution.find("width=640");
    bad_resolution.replace(resolution,std::string("width=640").size(),"width=0");
    write_text(path,bad_resolution);
    check(!load_remaster_scene_preview_config(path,&config,&error),
          "rejects invalid preview resolutions");

    std::remove(path.c_str());
    if(failures) {
        std::cerr<<failures<<" scene preview config tests failed\n";
        return 1;
    }
    std::cout<<"All scene preview config tests passed\n";
    return 0;
}
