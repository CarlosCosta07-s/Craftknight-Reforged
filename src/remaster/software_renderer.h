#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::remaster {

struct Vec3 { float x=0.0f,y=0.0f,z=0.0f; };
struct Rgba8 { std::uint8_t r=0,g=0,b=0,a=255; };
struct Vertex { Vec3 position; };
struct Triangle { std::uint32_t a=0,b=0,c=0; Rgba8 albedo{}; };
struct Mesh { std::vector<Vertex> vertices; std::vector<Triangle> triangles; };

enum class CameraProjection : std::uint8_t { Perspective, Orthographic };
// The original game uses different compositions for exploration and combat.
// Menus/dialogue remain a separate 2D composition and do not need a 3D camera.
enum class CameraProfile : std::uint8_t {
    OriginalOverworldTopDown,
    OriginalBattleSideScroll,
    Custom
};

struct Camera {
    Vec3 position{0.0f,-9.0f,32.0f};
    Vec3 target{0.0f,0.0f,0.0f};
    // This is the camera's roll/orientation hint, not the map's vertical axis.
    // Top-down exploration uses +Y as screen-up; side-view combat uses +Z.
    Vec3 world_up{0.0f,1.0f,0.0f};
    CameraProjection projection=CameraProjection::Orthographic;
    float vertical_fov_degrees=45.0f;
    float orthographic_height=12.0f;
    float near_plane=0.05f;
};

void configure_original_camera(Camera& camera,CameraProfile profile,
                               Vec3 target,float visible_world_height) noexcept;

// Sprite images are actual textures on camera-facing world-space quads.
// Sampling is deliberately nearest-neighbor only; no bilinear/xBR filtering.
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
    bool flip_x=false;
    bool flip_y=false;
};

struct DirectionalLight {
    Vec3 direction{-0.4f,-0.5f,1.0f};
    float ambient=0.38f;
    float diffuse=0.72f;
};
struct Scene {
    Camera camera{};
    DirectionalLight light{};
    Rgba8 clear_color{23,31,43,255};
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
