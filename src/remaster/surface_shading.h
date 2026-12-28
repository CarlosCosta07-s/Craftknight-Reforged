#pragma once

#include "remaster_types.h"

#include <string>
#include <vector>

namespace craftknight::remaster {

// Authored pixel texture. Both albedo and bump/normal maps use nearest
// sampling so the source pixel-art surface never becomes bilinearly blurred.
struct SurfaceTexture {
    std::uint16_t width=0,height=0;
    std::vector<Rgba8> pixels;

    bool empty() const noexcept { return width==0&&height==0&&pixels.empty(); }
};

struct SurfaceMaterial {
    SurfaceTexture albedo;
    SurfaceTexture tangent_normal;
    Rgba8 tint{255,255,255,255};
    // 0 = geometric normal only, 1 = full hand-authored tangent normal.
    float bump_strength=1.0f;
    // Adds the albedo back into the lit result; useful for emissive windows.
    float emissive_strength=0.0f;
};

struct SurfacePointLight {
    Vec3 position{};
    Rgba8 color{255,255,255,255};
    float radius=1.0f;
    float intensity=1.0f;
};

struct SurfaceFog {
    bool enabled=false;
    Rgba8 color{128,150,170,255};
    float start_distance=0.0f;
    float density=0.0f;
};

struct SurfaceLighting {
    // Direction points from the surface toward the directional light source.
    DirectionalLight directional{};
    std::vector<SurfacePointLight> point_lights;
    SurfaceFog fog{};
};

// Tangent frame and UV are supplied by the mesh rasterizer. camera_depth is
// view-space distance used only for the optional atmospheric fog stage.
struct SurfaceFragment {
    Vec3 world_position{};
    Vec3 geometric_normal{0.0f,0.0f,1.0f};
    Vec3 tangent{1.0f,0.0f,0.0f};
    Vec3 bitangent{0.0f,1.0f,0.0f};
    float u=0.0f;
    float v=0.0f;
    float camera_depth=0.0f;
};

bool validate_surface_material(const SurfaceMaterial& material,
                               std::string* error=nullptr) noexcept;
bool validate_surface_lighting(const SurfaceLighting& lighting,
                               std::string* error=nullptr) noexcept;

Rgba8 sample_surface_nearest(const SurfaceTexture& texture,
                             float u,float v) noexcept;

// CPU reference implementation of pixel-art surface shading:
// albedo * hand-authored tangent-space bump map * directional/point lights +
// emissive contribution + distance fog. It is designed as the reference for
// the later GPU G-buffer/deferred-lighting implementation.
bool shade_surface_fragment(const SurfaceMaterial& material,
                            const SurfaceLighting& lighting,
                            const SurfaceFragment& fragment,
                            Rgba8* output,
                            std::string* error=nullptr) noexcept;

}  // namespace craftknight::remaster
