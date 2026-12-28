#include "surface_shading.h"

#include <algorithm>
#include <cmath>

namespace craftknight::remaster {
namespace {

constexpr float kEpsilon=1.0e-6f;
constexpr std::size_t kMaxTexturePixels=1024u*1024u;
constexpr std::size_t kMaxPointLights=64u;

Vec3 add(Vec3 a,Vec3 b) noexcept {return {a.x+b.x,a.y+b.y,a.z+b.z};}
Vec3 sub(Vec3 a,Vec3 b) noexcept {return {a.x-b.x,a.y-b.y,a.z-b.z};}
Vec3 mul(Vec3 a,float s) noexcept {return {a.x*s,a.y*s,a.z*s};}
float dot(Vec3 a,Vec3 b) noexcept {return a.x*b.x+a.y*b.y+a.z*b.z;}
float length(Vec3 v) noexcept {return std::sqrt(dot(v,v));}
bool finite(Vec3 v) noexcept {
    return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
}
Vec3 normalize(Vec3 v) noexcept {
    const float magnitude=length(v);
    return magnitude>kEpsilon?mul(v,1.0f/magnitude):Vec3{};
}
float clamp01(float value) noexcept {return std::clamp(value,0.0f,1.0f);}
std::uint8_t to_channel(float value) noexcept {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value),0l,255l));
}
bool valid_texture(const SurfaceTexture& texture) noexcept {
    if(texture.empty())return true;
    if(texture.width==0||texture.height==0)return false;
    const std::size_t count=static_cast<std::size_t>(texture.width)*texture.height;
    return count==texture.pixels.size()&&count<=kMaxTexturePixels;
}
void set_error(std::string* error,const char* message) noexcept {
    if(error)*error=message;
}
Vec3 decode_normal(Rgba8 texel) noexcept {
    return normalize({
        static_cast<float>(texel.r)/127.5f-1.0f,
        static_cast<float>(texel.g)/127.5f-1.0f,
        static_cast<float>(texel.b)/127.5f-1.0f
    });
}
Rgba8 multiply_color(Rgba8 a,Rgba8 b) noexcept {
    return {
        to_channel(static_cast<float>(a.r)*static_cast<float>(b.r)/255.0f),
        to_channel(static_cast<float>(a.g)*static_cast<float>(b.g)/255.0f),
        to_channel(static_cast<float>(a.b)*static_cast<float>(b.b)/255.0f),
        to_channel(static_cast<float>(a.a)*static_cast<float>(b.a)/255.0f)
    };
}
float fog_factor(const SurfaceFog& fog,float depth) noexcept {
    if(!fog.enabled||fog.density<=0.0f)return 0.0f;
    const float distance=std::max(0.0f,depth-fog.start_distance);
    return clamp01(1.0f-std::exp(-fog.density*distance));
}
}  // namespace

bool validate_surface_material(const SurfaceMaterial& material,
                               std::string* error) noexcept {
    if(!valid_texture(material.albedo)||!valid_texture(material.tangent_normal)) {
        set_error(error,"surface material contains an invalid texture buffer");
        return false;
    }
    if(!std::isfinite(material.bump_strength)||material.bump_strength<0.0f||
       material.bump_strength>1.0f||!std::isfinite(material.emissive_strength)||
       material.emissive_strength<0.0f||material.emissive_strength>8.0f) {
        set_error(error,"surface material parameters are outside supported limits");
        return false;
    }
    if(error)error->clear();
    return true;
}

bool validate_surface_lighting(const SurfaceLighting& lighting,
                               std::string* error) noexcept {
    if(!finite(lighting.directional.direction)||
       !std::isfinite(lighting.directional.ambient)||
       !std::isfinite(lighting.directional.diffuse)||
       lighting.directional.ambient<0.0f||lighting.directional.ambient>4.0f||
       lighting.directional.diffuse<0.0f||lighting.directional.diffuse>8.0f) {
        set_error(error,"directional lighting parameters are invalid");
        return false;
    }
    if(lighting.directional.diffuse>0.0f&&
       length(lighting.directional.direction)<kEpsilon) {
        set_error(error,"directional light vector cannot be zero");
        return false;
    }
    if(lighting.point_lights.size()>kMaxPointLights) {
        set_error(error,"surface lighting exceeds the 64 point-light limit");
        return false;
    }
    for(const SurfacePointLight& light:lighting.point_lights) {
        if(!finite(light.position)||!std::isfinite(light.radius)||
           !std::isfinite(light.intensity)||light.radius<=0.0f||
           light.radius>4096.0f||light.intensity<0.0f||light.intensity>16.0f) {
            set_error(error,"point light contains invalid position or attenuation values");
            return false;
        }
    }
    if(!std::isfinite(lighting.fog.start_distance)||
       !std::isfinite(lighting.fog.density)||lighting.fog.start_distance<0.0f||
       lighting.fog.density<0.0f||lighting.fog.density>1.0f) {
        set_error(error,"fog parameters are invalid");
        return false;
    }
    if(error)error->clear();
    return true;
}

Rgba8 sample_surface_nearest(const SurfaceTexture& texture,
                             float u,float v) noexcept {
    if(texture.empty()||!valid_texture(texture)||!std::isfinite(u)||!std::isfinite(v))
        return {255,255,255,255};
    const float sx=clamp01(u)*static_cast<float>(texture.width);
    const float sy=clamp01(v)*static_cast<float>(texture.height);
    const std::uint32_t x=std::min(
        static_cast<std::uint32_t>(texture.width-1),
        static_cast<std::uint32_t>(sx));
    const std::uint32_t y=std::min(
        static_cast<std::uint32_t>(texture.height-1),
        static_cast<std::uint32_t>(sy));
    return texture.pixels[static_cast<std::size_t>(y)*texture.width+x];
}

bool shade_surface_fragment(const SurfaceMaterial& material,
                            const SurfaceLighting& lighting,
                            const SurfaceFragment& fragment,
                            Rgba8* output,
                            std::string* error) noexcept {
    if(output==nullptr) {
        set_error(error,"surface output pointer is null");
        return false;
    }
    if(!validate_surface_material(material,error)||
       !validate_surface_lighting(lighting,error))return false;
    if(!finite(fragment.world_position)||!finite(fragment.geometric_normal)||
       !finite(fragment.tangent)||!finite(fragment.bitangent)||
       !std::isfinite(fragment.u)||!std::isfinite(fragment.v)||
       !std::isfinite(fragment.camera_depth)||fragment.camera_depth<0.0f) {
        set_error(error,"surface fragment contains non-finite or negative values");
        return false;
    }

    Rgba8 albedo=material.albedo.empty()
        ? material.tint
        : multiply_color(sample_surface_nearest(material.albedo,fragment.u,fragment.v),
                         material.tint);
    Vec3 normal=normalize(fragment.geometric_normal);
    if(length(normal)<0.99f) {
        set_error(error,"surface geometric normal is degenerate");
        return false;
    }

    if(!material.tangent_normal.empty()&&material.bump_strength>0.0f) {
        const Vec3 sampled=decode_normal(
            sample_surface_nearest(material.tangent_normal,fragment.u,fragment.v));
        if(length(sampled)<0.5f) {
            set_error(error,"tangent normal texture contains a degenerate normal");
            return false;
        }
        Vec3 tangent=normalize(sub(fragment.tangent,
                                   mul(normal,dot(fragment.tangent,normal))));
        if(length(tangent)<0.99f) {
            set_error(error,"surface tangent is degenerate for the supplied normal");
            return false;
        }
        Vec3 bitangent=normalize(sub(
            sub(fragment.bitangent,mul(normal,dot(fragment.bitangent,normal))),
            mul(tangent,dot(fragment.bitangent,tangent))));
        if(length(bitangent)<0.99f) {
            set_error(error,"surface bitangent is degenerate for the supplied normal");
            return false;
        }
        const Vec3 mapped=normalize(add(
            add(mul(tangent,sampled.x),mul(bitangent,sampled.y)),
            mul(normal,sampled.z)));
        normal=normalize(add(mul(normal,1.0f-material.bump_strength),
                             mul(mapped,material.bump_strength)));
    }

    const Vec3 direction=normalize(lighting.directional.direction);
    const float directional_diffuse=lighting.directional.diffuse*
        std::max(0.0f,dot(normal,direction));
    float red=lighting.directional.ambient+directional_diffuse;
    float green=red;
    float blue=red;

    for(const SurfacePointLight& light:lighting.point_lights) {
        const Vec3 delta=sub(light.position,fragment.world_position);
        const float distance=length(delta);
        if(distance>=light.radius||distance<kEpsilon)continue;
        const Vec3 to_light=mul(delta,1.0f/distance);
        const float lambert=std::max(0.0f,dot(normal,to_light));
        const float range=1.0f-distance/light.radius;
        const float attenuation=light.intensity*range*range*lambert;
        red+=attenuation*static_cast<float>(light.color.r)/255.0f;
        green+=attenuation*static_cast<float>(light.color.g)/255.0f;
        blue+=attenuation*static_cast<float>(light.color.b)/255.0f;
    }

    const float emission=material.emissive_strength;
    const float fog=fog_factor(lighting.fog,fragment.camera_depth);
    const auto light_channel=[&](std::uint8_t source,float illumination,
                                 std::uint8_t fog_channel) noexcept {
        const float lit=static_cast<float>(source)*
                        (std::clamp(illumination,0.0f,8.0f)+emission);
        return to_channel(lit*(1.0f-fog)+static_cast<float>(fog_channel)*fog);
    };
    *output={
        light_channel(albedo.r,red,lighting.fog.color.r),
        light_channel(albedo.g,green,lighting.fog.color.g),
        light_channel(albedo.b,blue,lighting.fog.color.b),
        albedo.a
    };
    if(error)error->clear();
    return true;
}

}  // namespace craftknight::remaster
