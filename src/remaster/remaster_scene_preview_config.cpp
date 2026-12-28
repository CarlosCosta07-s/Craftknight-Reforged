#include "remaster_scene_preview_config.h"

#include <array>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string_view>

namespace craftknight::remaster {
namespace {

void set_error(std::string* error,const std::string& message) {
    if(error)*error=message;
}
std::string trim(std::string value) {
    const std::size_t first=value.find_first_not_of(" \t\r\n");
    if(first==std::string::npos)return {};
    const std::size_t last=value.find_last_not_of(" \t\r\n");
    return value.substr(first,last-first+1);
}
bool parse_float(std::string_view input,float* output) {
    if(output==nullptr||input.empty())return false;
    std::string owned(input);
    char* end=nullptr;
    errno=0;
    const float parsed=std::strtof(owned.c_str(),&end);
    if(errno==ERANGE||end==owned.c_str()||*end!='\0'||!std::isfinite(parsed))
        return false;
    *output=parsed;
    return true;
}
bool parse_uint(std::string_view input,std::uint32_t* output) {
    if(output==nullptr||input.empty())return false;
    std::uint32_t value=0;
    for(const char ch:input) {
        if(ch<'0'||ch>'9')return false;
        const std::uint32_t digit=static_cast<std::uint32_t>(ch-'0');
        if(value>(UINT32_MAX-digit)/10u)return false;
        value=value*10u+digit;
    }
    *output=value;
    return true;
}
bool parse_vec3(std::string_view input,Vec3* output) {
    if(output==nullptr)return false;
    std::array<float,3> values{};
    for(std::size_t i=0;i<values.size();++i) {
        const std::size_t comma=input.find(',');
        const std::string_view component=
            comma==std::string_view::npos?input:input.substr(0,comma);
        if(!parse_float(trim(std::string(component)),&values[i]))return false;
        if(i<2) {
            if(comma==std::string_view::npos)return false;
            input.remove_prefix(comma+1);
        } else if(comma!=std::string_view::npos) {
            return false;
        }
    }
    *output={values[0],values[1],values[2]};
    return true;
}
bool parse_bool(std::string_view input,bool* output) {
    if(output==nullptr)return false;
    if(input=="true"){*output=true;return true;}
    if(input=="false"){*output=false;return true;}
    return false;
}
bool known_key(const std::string& key) {
    static const std::array<std::string_view,12> common{{
        "width","height","camera","camera_target","camera_height",
        "sprite_origin","sprite_pixel_x","sprite_pixel_y",
        "sprite_texel_scale","lighting_direction","lighting_ambient",
        "lighting_diffuse"
    }};
    for(const std::string_view item:common)if(key==item)return true;
    if(key=="clear_color")return true;
    for(std::uint8_t bg=0;bg<4;++bg) {
        const std::string prefix="bg"+std::to_string(bg)+".";
        if(key==prefix+"enabled"||key==prefix+"origin"||
           key==prefix+"tile_x"||key==prefix+"tile_y"||
           key==prefix+"normal")return true;
    }
    return false;
}
bool require_vec3(const std::map<std::string,std::string>& values,
                  const std::string& key,Vec3* output,std::string* error) {
    const auto found=values.find(key);
    if(found==values.end()||!parse_vec3(found->second,output)) {
        set_error(error,"missing or invalid calibrated vector: "+key);
        return false;
    }
    return true;
}
bool require_float(const std::map<std::string,std::string>& values,
                   const std::string& key,float* output,std::string* error) {
    const auto found=values.find(key);
    if(found==values.end()||!parse_float(found->second,output)) {
        set_error(error,"missing or invalid numeric value: "+key);
        return false;
    }
    return true;
}
}  // namespace

bool load_remaster_scene_preview_config(
    const std::string& path,
    RemasterScenePreviewConfig* output,
    std::string* error) {
    if(output==nullptr) {
        set_error(error,"preview config output pointer is null");
        return false;
    }
    std::ifstream input(path);
    if(!input) {
        set_error(error,"could not open remaster scene preview config");
        return false;
    }

    std::map<std::string,std::string> values;
    std::string line;
    std::size_t line_number=0;
    while(std::getline(input,line)) {
        ++line_number;
        const std::size_t comment=line.find('#');
        if(comment!=std::string::npos)line.erase(comment);
        line=trim(std::move(line));
        if(line.empty())continue;
        const std::size_t equal=line.find('=');
        if(equal==std::string::npos) {
            set_error(error,"scene config line "+std::to_string(line_number)+
                            " must use key=value syntax");
            return false;
        }
        const std::string key=trim(line.substr(0,equal));
        const std::string value=trim(line.substr(equal+1));
        if(key.empty()||value.empty()||!known_key(key)) {
            set_error(error,"scene config line "+std::to_string(line_number)+
                            " contains an empty or unknown key");
            return false;
        }
        if(!values.emplace(key,value).second) {
            set_error(error,"scene config contains a duplicate key: "+key);
            return false;
        }
    }
    if(input.bad()) {
        set_error(error,"failed while reading remaster scene preview config");
        return false;
    }

    RemasterScenePreviewConfig parsed;
    const auto width=values.find("width");
    const auto height=values.find("height");
    if(width==values.end()||height==values.end()||
       !parse_uint(width->second,&parsed.width)||
       !parse_uint(height->second,&parsed.height)||
       parsed.width==0||parsed.height==0||
       parsed.width>4096||parsed.height>4096||
       static_cast<std::uint64_t>(parsed.width)*parsed.height>16u*1024u*1024u) {
        set_error(error,"preview width/height are missing or exceed renderer limits");
        return false;
    }

    const auto camera=values.find("camera");
    if(camera==values.end()) {
        set_error(error,"scene config requires camera=overworld or camera=battle");
        return false;
    }
    if(camera->second=="overworld") {
        parsed.scene.camera_profile=CameraProfile::OriginalOverworldTopDown;
    } else if(camera->second=="battle") {
        parsed.scene.camera_profile=CameraProfile::OriginalBattleSideScroll;
    } else {
        set_error(error,"camera must be 'overworld' or 'battle'");
        return false;
    }
    if(!require_vec3(values,"camera_target",&parsed.scene.camera_target,error)||
       !require_float(values,"camera_height",
                      &parsed.scene.camera_visible_world_height,error))
        return false;
    if(parsed.scene.camera_visible_world_height<=0.01f||
       parsed.scene.camera_visible_world_height>4096.0f) {
        set_error(error,"camera_height is outside supported bounds");
        return false;
    }

    ScreenWorldMapping sprite_mapping;
    if(!require_vec3(values,"sprite_origin",
                     &sprite_mapping.world_at_screen_origin,error)||
       !require_vec3(values,"sprite_pixel_x",
                     &sprite_mapping.world_per_screen_x,error)||
       !require_vec3(values,"sprite_pixel_y",
                     &sprite_mapping.world_per_screen_y,error)||
       !require_float(values,"sprite_texel_scale",
                      &sprite_mapping.world_units_per_texture_texel,error))
        return false;
    if(!validate_screen_world_mapping(sprite_mapping,error))return false;
    parsed.scene.sprite_mapping=sprite_mapping;

    if(!require_vec3(values,"lighting_direction",
                     &parsed.scene.lighting.directional.direction,error)||
       !require_float(values,"lighting_ambient",
                      &parsed.scene.lighting.directional.ambient,error)||
       !require_float(values,"lighting_diffuse",
                      &parsed.scene.lighting.directional.diffuse,error))
        return false;

    const auto clear=values.find("clear_color");
    if(clear!=values.end()) {
        Vec3 color;
        if(!parse_vec3(clear->second,&color)||
           color.x<0||color.x>255||color.y<0||color.y>255||
           color.z<0||color.z>255||
           std::floor(color.x)!=color.x||std::floor(color.y)!=color.y||
           std::floor(color.z)!=color.z) {
            set_error(error,"clear_color must be three integer channels in range 0..255");
            return false;
        }
        parsed.scene.clear_color={
            static_cast<std::uint8_t>(color.x),
            static_cast<std::uint8_t>(color.y),
            static_cast<std::uint8_t>(color.z),255
        };
    }

    for(std::uint8_t bg=0;bg<4;++bg) {
        const std::string prefix="bg"+std::to_string(bg)+".";
        const auto enabled=values.find(prefix+"enabled");
        const bool has_placement_fields=
            values.find(prefix+"origin")!=values.end()||
            values.find(prefix+"tile_x")!=values.end()||
            values.find(prefix+"tile_y")!=values.end()||
            values.find(prefix+"normal")!=values.end();
        if(enabled==values.end()) {
            if(has_placement_fields) {
                set_error(error,"BG calibration fields require an explicit enabled=true flag: "+prefix);
                return false;
            }
            continue;
        }
        bool active=false;
        if(!parse_bool(enabled->second,&active)) {
            set_error(error,"BG enabled flag must be true or false: "+prefix+"enabled");
            return false;
        }
        if(!active) {
            if(has_placement_fields) {
                set_error(error,"disabled BG layer must not contain calibration values: "+prefix);
                return false;
            }
            continue;
        }
        RemasterBackgroundPlacement placement;
        placement.background_index=bg;
        if(!require_vec3(values,prefix+"origin",
                         &placement.world_mapping.world_origin,error)||
           !require_vec3(values,prefix+"tile_x",
                         &placement.world_mapping.world_per_tile_x,error)||
           !require_vec3(values,prefix+"tile_y",
                         &placement.world_mapping.world_per_tile_y,error)||
           !require_vec3(values,prefix+"normal",
                         &placement.world_mapping.front_normal,error))
            return false;
        parsed.scene.background_layers.push_back(placement);
    }
    if(parsed.scene.background_layers.empty()) {
        set_error(error,"scene config must enable at least one captured BG tilemap");
        return false;
    }
    if(!validate_surface_lighting(parsed.scene.lighting,error))return false;
    *output=std::move(parsed);
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
