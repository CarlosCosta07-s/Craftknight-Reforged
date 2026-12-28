#pragma once

#include "remaster_types.h"
#include "surface_shading.h"

#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

inline constexpr std::uint32_t kNoSurfaceMaterial=0xffffffffu;

struct Vertex {
    Vec3 position{};
    Vec3 normal{};
    Vec3 tangent{};
    Vec3 bitangent{};
    float u=0.0f;
    float v=0.0f;
};
inline constexpr std::uint32_t kNoCompositionOrder=0xffffffffu;

// GBA composition is compared only when 3D camera depth is equal. Within one
// numeric priority: OBJ wins over BG; lower OAM index wins among OBJ; lower
// BG index wins among backgrounds.
constexpr std::uint32_t gba_obj_composition_order(
    std::uint8_t priority,std::uint8_t oam_index) noexcept {
    const std::uint32_t index=oam_index<128u?oam_index:127u;
    return static_cast<std::uint32_t>(priority)*512u+index;
}
constexpr std::uint32_t gba_bg_composition_order(
    std::uint8_t priority,std::uint8_t bg_index) noexcept {
    return static_cast<std::uint32_t>(priority)*512u+256u+bg_index;
}

struct Triangle {
    std::uint32_t a=0,b=0,c=0;
    Rgba8 albedo{};
    std::uint32_t material_index=kNoSurfaceMaterial;
    std::uint32_t composition_order=kNoCompositionOrder;
};
struct Mesh { std::vector<Vertex> vertices; std::vector<Triangle> triangles; };

enum class CameraProjection : std::uint8_t { Perspective, Orthographic };
enum class CameraProfile : std::uint8_t {
    OriginalOverworldTopDown,
    OriginalBattleSideScroll,
    Custom
};

struct Camera {
    Vec3 position{0.0f,-9.0f,32.0f};
    Vec3 target{0.0f,0.0f,0.0f};
    Vec3 world_up{0.0f,1.0f,0.0f};
    CameraProjection projection=CameraProjection::Orthographic;
    float vertical_fov_degrees=45.0f;
    float orthographic_height=12.0f;
    float near_plane=0.05f;
};

void configure_original_camera(Camera& camera,CameraProfile profile,
                               Vec3 target,float visible_world_height) noexcept;

// Original GBA sprite pixels are textures on camera-facing world-space quads.
// The mesh material pipeline below does not filter or relight these textures.
struct SpriteTexture {
    std::uint16_t width=0,height=0;
    std::vector<Rgba8> texels;
};
struct PixelSprite {
    std::uint32_t id=0;
    SpriteTexture texture;
    Vec3 foot_position{};
    float world_width=0.75f;
    float world_height=1.25f;
    std::uint8_t priority=0;  // GBA OBJ priority: lower values render in front.
    std::uint8_t oam_index=255;  // 255 means a non-captured/generic sprite.
    bool flip_x=false;
    bool flip_y=false;
};

struct Scene {
    Camera camera{};
    SurfaceLighting lighting{};
    Rgba8 clear_color{23,31,43,255};
    std::vector<SurfaceMaterial> materials;
    std::vector<Mesh> meshes;
    std::vector<PixelSprite> sprites;
};
struct Image {
    std::uint32_t width=0,height=0;
    std::vector<Rgba8> pixels;
    const Rgba8* pixel(std::uint32_t x,std::uint32_t y) const noexcept;
    Rgba8* pixel(std::uint32_t x,std::uint32_t y) noexcept;
};
struct RenderStats {
    std::uint32_t triangles_submitted=0,triangles_drawn=0;
    std::uint32_t sprites_submitted=0,sprites_drawn=0;
    std::uint64_t sprite_fragments_drawn=0;
    std::uint64_t material_fragments_shaded=0;
};

// Standalone experimental reference backend: no SDL, GBA bus, CPU,
// save-system, or Original Mode dependency.
class SoftwareRenderer {
public:
    bool render(const Scene&,std::uint32_t width,std::uint32_t height,
                Image* output,RenderStats* stats=nullptr,
                std::string* error=nullptr) const;
    static bool write_ppm(const Image&,const std::string& path,
                          std::string* error=nullptr);
};

}  // namespace craftknight::remaster
