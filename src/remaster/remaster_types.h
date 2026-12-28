#pragma once
#include <cstdint>

namespace craftknight::remaster {

struct Vec3 { float x=0.0f,y=0.0f,z=0.0f; };
struct Rgba8 { std::uint8_t r=0,g=0,b=0,a=255; };

struct DirectionalLight {
    Vec3 direction{-0.4f,-0.5f,1.0f};
    float ambient=0.38f;
    float diffuse=0.72f;
};

}  // namespace craftknight::remaster
