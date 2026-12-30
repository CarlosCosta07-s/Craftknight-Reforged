// Real-time 2.5D view of a baked field scene, drawn entirely on the CPU.
//
// Reads the game's state and never writes it. The camera is orthographic, so
// texturing is affine and a frame costs about as much as the pixels it covers.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace craftknight::field {

// What one frame needs from the console, copied or borrowed by the caller.
struct Hardware {
    const std::uint8_t* io = nullptr;       // at least 0x60 bytes
    const std::uint8_t* vram = nullptr;     // 0x18000 bytes
    const std::uint8_t* palette = nullptr;  // 0x400 bytes
    const std::uint8_t* oam = nullptr;      // 0x400 bytes
};

// Where the game is, taken from its own layer records.
struct Location {
    int map_width = 0, map_height = 0;
    int camera_x = 0, camera_y = 0;
    std::uint32_t ground_hash = 0, object_hash = 0;
};

// False unless both world layers of a field area are live.
bool read_location(const std::uint8_t* io, const std::uint8_t* ewram,
                   const std::uint8_t* iwram, Location& out);

struct View {
    float yaw = 0.0f;     // degrees, 0 = the game's own angle
    float pitch = 40.0f;  // degrees from straight down
    float zoom = 1.0f;    // presentation-only scene zoom; 1.0 preserves original framing
    float target_offset_x = 0.0f;  // smoothed host follow offset in map pixels
    float target_offset_y = 0.0f;
    // Zero keeps the old orthographic reference view. Positive values enable a
    // mild perspective lens with this camera distance, in scene world units.
    float perspective_distance = 0.0f;
    int scale = 3;        // output pixels per game pixel
    int width = 240;      // game pixels across (284 for 16:9)
};

class Scene {
public:
    bool load(const std::string& path, std::string* error);
    bool matches(const Location& where) const;
    // Fills out with width*scale x 160*scale ARGB pixels.
    void render(const Hardware& hardware, const Location& where, const View& view,
                std::vector<std::uint32_t>& out);
    std::size_t triangle_count() const { return triangles_.size(); }
    // Diagnostic: increments only when the static depth order is rebuilt.
    std::size_t depth_order_rebuild_count() const { return order_rebuild_count_; }

private:
    struct Texture { int width = 0, height = 0; std::vector<std::uint32_t> argb; };
    struct Vertex { float x, y, z, u, v; };
    struct Triangle { std::uint16_t texture; Vertex vertex[3]; };
    struct Cloud { int width = 0, height = 0, first_row = 0; float depth = 0;
                   std::vector<std::uint32_t> argb; };  // premultiplied
    struct Projected {
        float x, y, d, scale;
        float inverse_depth;
    };
    struct Camera {
        float right[3], up[3], forward[3], target[3];
        float pixels_per_unit, half_width, half_height, perspective_distance;
        Projected project(float x, float y, float z) const;
    };

    float level_at(float px, float py) const;
    void world(float px, float py, float level, float out[3]) const;
    void draw_clouds(const Hardware& hardware, const View& view, const Camera& camera);
    void draw_triangle(const Projected (&p)[3], const Triangle& triangle);
    void draw_actors(const Hardware& hardware, const Location& where, const View& view,
                     const Camera& camera);
    void draw_interface(const Hardware& hardware, const View& view);

    int map_width_ = 0, map_height_ = 0;
    std::uint32_t ground_hash_ = 0, object_hash_ = 0;
    float stretch_ = 1.0f, rise_ = 1.0f;
    int grid_width_ = 0, grid_height_ = 0;
    std::vector<std::int16_t> levels_;
    std::uint16_t palette_banks_ = 0;
    std::uint32_t palette_total_[3]{};
    std::uint8_t sky_[3]{};
    std::vector<Texture> textures_;
    std::vector<Triangle> triangles_;
    std::vector<Cloud> clouds_;

    // Per-frame buffers, kept to avoid allocating while playing.
    int frame_width_ = 0, frame_height_ = 0;
    std::uint32_t* colour_ = nullptr;
    std::vector<float> depth_;
    std::vector<std::pair<float, std::uint32_t>> order_;
    std::vector<Projected> projected_;
    std::vector<std::uint8_t> visible_;
    bool order_valid_ = false;
    float order_yaw_ = 0.0f, order_pitch_ = 0.0f;
    std::size_t order_rebuild_count_ = 0;

    // Scratch storage for per-frame cloud projection; resize() retains capacity.
    std::vector<std::pair<int, int>> cloud_shifts_;
    std::vector<int> cloud_columns_;
};

}  // namespace craftknight::field
