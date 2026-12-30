#include "field_runtime.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>

namespace craftknight::field {
namespace {

constexpr float kRadians = 3.14159265358979f / 180.0f;
constexpr float kFar = std::numeric_limits<float>::max();

std::uint16_t u16(const std::uint8_t* p) {
    std::uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
std::uint32_t u32(const std::uint8_t* p) {
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
std::uint32_t argb555(std::uint16_t c) {
    const std::uint32_t r = (c & 31u) * 255u / 31u, g = ((c >> 5) & 31u) * 255u / 31u,
                        b = ((c >> 10) & 31u) * 255u / 31u;
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}
std::uint32_t fnv1a(const std::uint8_t* data, std::size_t size) {
    std::uint32_t hash = 0x811C9DC5u;
    for (std::size_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 0x01000193u;
    return hash;
}

float camera_scale(const View& view) {
    const float zoom = std::isfinite(view.zoom)
                           ? std::clamp(view.zoom, 1.0f, 1.25f)
                           : 1.0f;
    return static_cast<float>(std::max(1, view.scale)) * zoom;
}

// Little-endian reader that fails once and stays failed.
struct Reader {
    std::ifstream in;
    bool ok = true;
    template <class T> T get() {
        T value{};
        ok = ok && static_cast<bool>(in.read(reinterpret_cast<char*>(&value), sizeof value));
        return value;
    }
    bool pixels(std::vector<std::uint32_t>& out, int width, int height) {
        if (!ok || width <= 0 || height <= 0 || width > 4096 || height > 4096) return ok = false;
        out.resize(static_cast<std::size_t>(width) * height);
        ok = static_cast<bool>(in.read(reinterpret_cast<char*>(out.data()),
                                       static_cast<std::streamsize>(out.size() * 4)));
        for (auto& p : out)  // file order is R,G,B,A
            p = (p & 0xFF00FF00u) | ((p & 0xFFu) << 16) | ((p >> 16) & 0xFFu);
        return ok;
    }
};

}  // namespace

bool read_location(const std::uint8_t* io, const std::uint8_t* ewram,
                   const std::uint8_t* iwram, Location& out) {
    if (!io || !ewram || !iwram) return false;
    // Mode 0, not blanked, BG1-3 shown, no windows.
    if ((u16(io) & 0xE087u) != 0 || (u16(io) & 0x0E00u) != 0x0E00u) return false;
    for (int bg = 1; bg <= 2; ++bg) {
        const std::uint8_t* record = iwram + 0x2990u + 0x34u * bg;
        const int width = u16(record + 4), height = u16(record + 6);
        const std::uint32_t map = u32(record + 0x1C);
        if (!(u32(record) & 0x4000u) || width < 240 || height < 160 || width > 4096 ||
            height > 4096 || (width & 7) || (height & 7))
            return false;
        const std::size_t bytes = static_cast<std::size_t>(width / 8) * (height / 8) * 2;
        if (map < 0x02000000u || map - 0x02000000u > 0x40000u - bytes) return false;
        const std::uint32_t hash = fnv1a(ewram + (map - 0x02000000u), bytes);
        if (bg == 1) {
            out.object_hash = hash;
            continue;
        }
        out.ground_hash = hash;
        out.map_width = width;
        out.map_height = height;
        // The record's camera, corrected to the displayed 9-bit scroll.
        const int cx = u16(record + 8), cy = u16(record + 10);
        out.camera_x = cx + (((u16(io + 0x18) - cx + 256) & 511) - 256);
        out.camera_y = cy + (((u16(io + 0x1A) - cy + 256) & 511) - 256);
    }
    return true;
}

bool Scene::load(const std::string& path, std::string* error) {
    Reader r{std::ifstream(path, std::ios::binary)};
    const auto fail = [&](const char* why) {
        if (error) *error = why;
        triangles_.clear();
        order_.clear();
        projected_.clear();
        visible_.clear();
        order_valid_ = false;
        return false;
    };
    if (!r.in) return fail("scene file not found");
    if (r.get<std::uint32_t>() != 0x43534B43u || r.get<std::uint32_t>() != 1u)
        return fail("not a version 1 field scene");
    map_width_ = r.get<std::uint16_t>();
    map_height_ = r.get<std::uint16_t>();
    ground_hash_ = r.get<std::uint32_t>();
    object_hash_ = r.get<std::uint32_t>();
    stretch_ = r.get<float>();
    rise_ = r.get<float>();
    grid_width_ = r.get<std::uint16_t>();
    grid_height_ = r.get<std::uint16_t>();
    if (!r.ok || grid_width_ < 2 || grid_height_ < 2 || grid_width_ > 2048 || grid_height_ > 2048)
        return fail("bad height grid");
    levels_.resize(static_cast<std::size_t>(grid_width_) * grid_height_);
    for (auto& level : levels_) level = r.get<std::int16_t>();
    palette_banks_ = r.get<std::uint16_t>();
    for (auto& total : palette_total_) total = r.get<std::uint32_t>();
    for (auto& channel : sky_) channel = r.get<std::uint8_t>();

    textures_.assign(r.get<std::uint16_t>(), {});
    for (auto& t : textures_) {
        t.width = r.get<std::uint16_t>();
        t.height = r.get<std::uint16_t>();
        if (!r.pixels(t.argb, t.width, t.height)) return fail("bad texture");
    }
    const std::uint32_t count = r.get<std::uint32_t>();
    if (!r.ok || count > 200000u) return fail("bad triangle count");
    triangles_.resize(count);
    for (auto& t : triangles_) {
        t.texture = r.get<std::uint16_t>();
        for (auto& v : t.vertex) v = {r.get<float>(), r.get<float>(), r.get<float>(),
                                      r.get<float>(), r.get<float>()};
        if (t.texture >= textures_.size()) return fail("bad texture index");
    }
    clouds_.assign(r.get<std::uint16_t>(), {});
    for (auto& c : clouds_) {
        c.width = r.get<std::uint16_t>();
        c.height = r.get<std::uint16_t>();
        c.first_row = r.get<std::int16_t>();
        c.depth = r.get<float>();
        if (!r.pixels(c.argb, c.width, c.height)) return fail("bad cloud bank");
    }
    if (!r.ok) return fail("truncated scene file");
    order_.clear();
    projected_.clear();
    visible_.clear();
    order_valid_ = false;
    order_rebuild_count_ = 0;
    cloud_columns_.clear();
    return true;
}

bool Scene::matches(const Location& where) const {
    return !triangles_.empty() && where.map_width == map_width_ &&
           where.map_height == map_height_ && where.ground_hash == ground_hash_ &&
           where.object_hash == object_hash_;
}

Scene::Projected Scene::Camera::project(float x, float y, float z) const {
    const float dx = x - target[0], dy = y - target[1], dz = z - target[2];
    const float depth = dx * forward[0] + dy * forward[1] + dz * forward[2];
    float scale = pixels_per_unit;
    float inverse_depth = 0.0f;
    if (perspective_distance > 0.0f) {
        // Long-lens perspective adds depth and a gentle diorama feel without
        // turning the source map into a distorted or freely rotating view.
        const float camera_depth = std::max(perspective_distance * 0.70f,
                                            perspective_distance + depth);
        inverse_depth = 1.0f / camera_depth;
        scale *= perspective_distance * inverse_depth;
    }
    return {half_width + (dx * right[0] + dy * right[1] + dz * right[2]) * scale,
            half_height - (dx * up[0] + dy * up[1] + dz * up[2]) * scale,
            depth, scale, inverse_depth};
}

float Scene::level_at(float px, float py) const {
    const float gx = std::clamp(px / 4.0f, 0.0f, static_cast<float>(grid_width_ - 1));
    const float gy = std::clamp(py / 4.0f, 0.0f, static_cast<float>(grid_height_ - 1));
    const int x = std::min(static_cast<int>(gx), grid_width_ - 2);
    const int y = std::min(static_cast<int>(gy), grid_height_ - 2);
    const float fx = gx - x, fy = gy - y;
    const std::int16_t* row = levels_.data() + static_cast<std::size_t>(y) * grid_width_ + x;
    return (row[0] * (1 - fx) + row[1] * fx) * (1 - fy) +
           (row[grid_width_] * (1 - fx) + row[grid_width_ + 1] * fx) * fy;
}

void Scene::world(float px, float py, float level, float out[3]) const {
    out[0] = (px - map_width_ / 2.0f) / 8.0f;
    out[1] = (map_height_ / 2.0f - py - level) / 8.0f * stretch_;
    out[2] = level / 8.0f * rise_;
}

void Scene::render(const Hardware& hardware, const Location& where, const View& view,
                   std::vector<std::uint32_t>& out) {
    frame_width_ = view.width * view.scale;
    frame_height_ = 160 * view.scale;
    out.resize(static_cast<std::size_t>(frame_width_) * frame_height_);
    colour_ = out.data();
    depth_.assign(out.size(), kFar);

    Camera camera{};
    const float yaw = view.yaw * kRadians, pitch = view.pitch * kRadians;
    const float sp = std::sin(pitch), cp = std::cos(pitch), sy = std::sin(yaw), cy = std::cos(yaw);
    const float forward[3] = {-sp * sy, sp * cy, -cp};
    const float right[3] = {cy, sy, 0.0f};
    const float up[3] = {-sy * cp, cy * cp, sp};
    std::memcpy(camera.forward, forward, sizeof forward);
    std::memcpy(camera.right, right, sizeof right);
    std::memcpy(camera.up, up, sizeof up);
    // Aim at what is in the middle of the game's screen.
    const float centre_x = where.camera_x + 120.0f + view.target_offset_x;
    const float centre_y = where.camera_y + 80.0f + view.target_offset_y;
    world(centre_x, centre_y, level_at(centre_x, centre_y), camera.target);
    camera.pixels_per_unit = 8.0f * camera_scale(view);
    camera.half_width = frame_width_ / 2.0f;
    camera.half_height = frame_height_ / 2.0f;
    camera.perspective_distance =
        std::isfinite(view.perspective_distance)
            ? std::clamp(view.perspective_distance, 0.0f, 2048.0f)
            : 0.0f;

    // Project and cull each frame because the target and viewport can move.
    // The relative depth of static triangles depends only on camera yaw/pitch:
    // moving the target subtracts the same depth offset from every vertex.
    // Therefore the sorted order is reusable until the camera orientation changes.
    projected_.resize(triangles_.size() * 3);
    visible_.resize(triangles_.size());
    for (std::size_t i = 0; i < triangles_.size(); ++i) {
        Projected* p = projected_.data() + i * 3;
        for (int k = 0; k < 3; ++k) {
            const Vertex& v = triangles_[i].vertex[k];
            p[k] = camera.project(v.x, v.y, v.z);
        }
        visible_[i] = static_cast<std::uint8_t>(
            !(std::max({p[0].x, p[1].x, p[2].x}) < 0 ||
              std::min({p[0].x, p[1].x, p[2].x}) > frame_width_ ||
              std::max({p[0].y, p[1].y, p[2].y}) < 0 ||
              std::min({p[0].y, p[1].y, p[2].y}) > frame_height_));
    }

    if (!order_valid_ || order_yaw_ != view.yaw || order_pitch_ != view.pitch) {
        order_.clear();
        order_.reserve(triangles_.size());
        for (std::uint32_t i = 0; i < triangles_.size(); ++i) {
            const Projected* p = projected_.data() + static_cast<std::size_t>(i) * 3;
            order_.push_back({p[0].d + p[1].d + p[2].d, i});
        }
        std::sort(order_.begin(), order_.end());
        order_yaw_ = view.yaw;
        order_pitch_ = view.pitch;
        order_valid_ = true;
        ++order_rebuild_count_;
    }

    // Iterating the cached global order and consulting current visibility keeps
    // camera panning/resizing correct without sorting the visible subset again.
    for (const auto& entry : order_) {
        if (!visible_[entry.second]) continue;
        const Projected* p = projected_.data() + static_cast<std::size_t>(entry.second) * 3;
        const Projected corners[3] = {p[0], p[1], p[2]};
        draw_triangle(corners, triangles_[entry.second]);
    }

    draw_clouds(hardware, view, camera);
    draw_actors(hardware, where, view, camera);

    // The game fades by palette; scale the picture by the same amount.
    std::uint32_t total[3]{};
    for (int bank = 0; bank < 16; ++bank) {
        if (!(palette_banks_ >> bank & 1)) continue;
        for (int i = 1; i < 16; ++i) {
            const std::uint16_t c = u16(hardware.palette + bank * 32 + i * 2);
            total[0] += c & 31u;
            total[1] += (c >> 5) & 31u;
            total[2] += (c >> 10) & 31u;
        }
    }
    std::uint32_t gain[3];  // 8.8 fixed point
    for (int i = 0; i < 3; ++i)
        gain[i] = palette_total_[i] ? std::min(512u, total[i] * 256u / palette_total_[i]) : 256u;
    // And by the blend unit's brighten/darken effect.
    const std::uint16_t blend = u16(hardware.io + 0x50);
    const unsigned mode = (blend >> 6) & 3u;
    const unsigned fade = (mode >= 2 && (blend & 0x06u))
                              ? std::min(16u, static_cast<unsigned>(hardware.io[0x54] & 31u)) : 0u;
    if (fade || gain[0] != 256 || gain[1] != 256 || gain[2] != 256) {
        std::uint8_t table[3][256];
        for (int c = 0; c < 3; ++c)
            for (unsigned v = 0; v < 256; ++v) {
                unsigned x = std::min(255u, v * gain[c] >> 8);
                if (fade) x = mode == 2 ? x + (255 - x) * fade / 16 : x - x * fade / 16;
                table[c][v] = static_cast<std::uint8_t>(x);
            }
        for (auto& p : out)
            p = 0xFF000000u | (table[0][(p >> 16) & 255] << 16) | (table[1][(p >> 8) & 255] << 8) |
                table[2][p & 255];
    }
    draw_interface(hardware, view);
}

void Scene::draw_triangle(const Projected (&p)[3], const Triangle& triangle) {
    const float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
    if (std::fabs(area) < 0.01f) return;
    const float inverse = 1.0f / area;
    const auto gradient = [&](float a, float b, float c, float& dx, float& dy) {
        dx = ((b - a) * (p[2].y - p[0].y) - (c - a) * (p[1].y - p[0].y)) * inverse;
        dy = ((c - a) * (p[1].x - p[0].x) - (b - a) * (p[2].x - p[0].x)) * inverse;
    };
    const Vertex* v = triangle.vertex;
    const bool perspective = p[0].inverse_depth > 0.0f &&
                             p[1].inverse_depth > 0.0f &&
                             p[2].inverse_depth > 0.0f;
    float dx_d = 0.0f, dy_d = 0.0f, dx_u = 0.0f, dy_u = 0.0f;
    float dx_v = 0.0f, dy_v = 0.0f, dx_inverse_depth = 0.0f, dy_inverse_depth = 0.0f;
    gradient(p[0].d, p[1].d, p[2].d, dx_d, dy_d);
    if (perspective) {
        gradient(v[0].u * p[0].inverse_depth,
                 v[1].u * p[1].inverse_depth,
                 v[2].u * p[2].inverse_depth, dx_u, dy_u);
        gradient(v[0].v * p[0].inverse_depth,
                 v[1].v * p[1].inverse_depth,
                 v[2].v * p[2].inverse_depth, dx_v, dy_v);
        gradient(p[0].inverse_depth, p[1].inverse_depth, p[2].inverse_depth,
                 dx_inverse_depth, dy_inverse_depth);
    } else {
        gradient(v[0].u, v[1].u, v[2].u, dx_u, dy_u);
        gradient(v[0].v, v[1].v, v[2].v, dx_v, dy_v);
    }

    const Texture& texture = textures_[triangle.texture];
    const int max_u = texture.width - 1, max_v = texture.height - 1;
    const int first = std::max(0, static_cast<int>(std::ceil(std::min({p[0].y, p[1].y, p[2].y}) - 0.5f)));
    const int last = std::min(frame_height_ - 1,
                              static_cast<int>(std::floor(std::max({p[0].y, p[1].y, p[2].y}) - 0.5f)));
    for (int y = first; y <= last; ++y) {
        const float centre = y + 0.5f;
        float left = kFar, right = -kFar;
        for (int i = 0; i < 3; ++i) {
            const Projected &a = p[i], &b = p[(i + 1) % 3];
            if ((a.y <= centre) == (b.y <= centre)) continue;
            const float x = a.x + (centre - a.y) * (b.x - a.x) / (b.y - a.y);
            left = std::min(left, x);
            right = std::max(right, x);
        }
        const int x0 = std::max(0, static_cast<int>(std::ceil(left - 0.501f)));
        const int x1 = std::min(frame_width_ - 1, static_cast<int>(std::floor(right - 0.499f)));
        if (x0 > x1) continue;
        const float ox = x0 + 0.5f - p[0].x, oy = centre - p[0].y;
        float depth = p[0].d + dx_d * ox + dy_d * oy;
        float inverse_depth = perspective
                                  ? p[0].inverse_depth + dx_inverse_depth * ox + dy_inverse_depth * oy
                                  : 0.0f;
        float u_value = v[0].u + dx_u * ox + dy_u * oy;
        float v_value = v[0].v + dx_v * ox + dy_v * oy;
        float* z = depth_.data() + static_cast<std::size_t>(y) * frame_width_ + x0;
        std::uint32_t* out = colour_ + static_cast<std::size_t>(y) * frame_width_ + x0;
        for (int x = x0; x <= x1; ++x, ++z, ++out) {
            float test_depth = depth;
            float tex_u = u_value;
            float tex_v = v_value;
            if (perspective) {
                if (inverse_depth <= 0.0f) {
                    inverse_depth += dx_inverse_depth;
                    u_value += dx_u;
                    v_value += dx_v;
                    continue;
                }
                test_depth = 1.0f / inverse_depth;
                tex_u /= inverse_depth;
                tex_v /= inverse_depth;
            }
            if (test_depth < *z) {
                const int tu = std::clamp(static_cast<int>(tex_u * 65536.0f), 0, max_u << 16) >> 16;
                const int tv = std::clamp(static_cast<int>(tex_v * 65536.0f), 0, max_v << 16) >> 16;
                const std::uint32_t texel = texture.argb[static_cast<std::size_t>(tv) * texture.width + tu];
                if (texel >= 0x80000000u) {
                    *z = test_depth;
                    *out = texel | 0xFF000000u;
                }
            }
            depth += dx_d;
            inverse_depth += dx_inverse_depth;
            u_value += dx_u;
            v_value += dx_v;
        }
    }
}

void Scene::draw_clouds(const Hardware& hardware, const View& view, const Camera& camera) {
    const int scroll_x = u16(hardware.io + 0x1C), scroll_y = u16(hardware.io + 0x1E);
    const float render_scale = camera_scale(view);
    const float c40 = std::cos(40 * kRadians), s40 = std::sin(40 * kRadians);
    const int view_left = (240 - view.width) / 2;

    struct Bank {
        const Cloud* cloud;
        int shift_x, shift_y, columns_offset;
        float scale;
    };
    Bank banks[8];
    int bank_count = 0;
    for (const Cloud& cloud : clouds_) {
        if (bank_count >= 8) break;
        const float behind[3] = {
            0.0f, s40 * cloud.depth, -c40 * cloud.depth
        };
        float x = 0.0f, y = 0.0f;
        for (int axis = 0; axis < 3; ++axis) {
            x += behind[axis] * camera.right[axis];
            y += behind[axis] * camera.up[axis];
        }

        float perspective = 1.0f;
        if (camera.perspective_distance > 0.0f) {
            const float cloud_depth = std::max(
                camera.perspective_distance * 0.70f,
                camera.perspective_distance + cloud.depth);
            perspective = camera.perspective_distance / cloud_depth;
        }
        banks[bank_count] = {
            &cloud,
            static_cast<int>(std::lround(x * 16.0f * perspective)),
            static_cast<int>(std::lround(-y * 16.0f * perspective)),
            bank_count * frame_width_,
            render_scale * perspective
        };
        ++bank_count;
    }

    cloud_columns_.resize(static_cast<std::size_t>(bank_count) * frame_width_);
    for (int bank = 0; bank < bank_count; ++bank) {
        const Bank& layer = banks[bank];
        for (int x = 0; x < frame_width_; ++x) {
            cloud_columns_[static_cast<std::size_t>(layer.columns_offset) + x] =
                static_cast<int>(std::floor(
                    (view_left + scroll_x + (x + 0.5f) / layer.scale) * 2.0f));
        }
    }

    for (int y = 0; y < frame_height_; ++y) {
        struct Line {
            const std::uint32_t* texels;
            int width, shift, columns_offset;
            float scale;
        };
        Line lines[8];
        int count = 0;
        for (int i = 0; i < bank_count; ++i) {
            const Bank& bank = banks[i];
            const Cloud& cloud = *bank.cloud;
            const int row = static_cast<int>(
                std::floor((scroll_y + (y + 0.5f) / bank.scale) * 2.0f));
            const int local = ((row - bank.shift_y - cloud.first_row * 2) % 512 + 512) % 512;
            if (local < cloud.height) {
                lines[count++] = {
                    cloud.argb.data() + static_cast<std::size_t>(local) * cloud.width,
                    cloud.width, bank.shift_x, bank.columns_offset, bank.scale
                };
            }
        }
        const float* z = depth_.data() + static_cast<std::size_t>(y) * frame_width_;
        std::uint32_t* out = colour_ + static_cast<std::size_t>(y) * frame_width_;
        for (int x = 0; x < frame_width_; ++x) {
            if (z[x] != kFar) continue;
            unsigned r = 0, g = 0, b = 0, remaining = 255;
            for (int i = 0; i < count && remaining > 4; ++i) {
                const int column = cloud_columns_[
                    static_cast<std::size_t>(lines[i].columns_offset) + x];
                const std::uint32_t texel =
                    lines[i].texels[static_cast<unsigned>(column - lines[i].shift) &
                                    static_cast<unsigned>(lines[i].width - 1)];
                const unsigned alpha = texel >> 24;
                if (!alpha) continue;
                r += ((texel >> 16) & 255) * remaining / 255;
                g += ((texel >> 8) & 255) * remaining / 255;
                b += (texel & 255) * remaining / 255;
                remaining = remaining * (255 - alpha) / 255;
            }
            r = std::min(255u, r + sky_[0] * remaining / 255);
            g = std::min(255u, g + sky_[1] * remaining / 255);
            b = std::min(255u, b + sky_[2] * remaining / 255);
            out[x] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
    }
}

namespace {
struct Object {
    int x, y, width, height, tile, palette, priority, index;
    bool eight_bit, hflip, vflip, translucent;
};
constexpr int kSizes[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                 {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                 {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};

bool parse_object(const std::uint8_t* oam, int index, Object& out) {
    const std::uint16_t a = u16(oam + index * 8), b = u16(oam + index * 8 + 2),
                        c = u16(oam + index * 8 + 4);
    const bool affine = a & 0x100;
    const int mode = (a >> 10) & 3, shape = a >> 14;
    if ((!affine && (a & 0x200)) || mode >= 2 || shape == 3) return false;
    out.width = kSizes[shape][b >> 14][0];
    out.height = kSizes[shape][b >> 14][1];
    out.x = b & 511;
    if (out.x >= 256) out.x -= 512;
    out.y = a & 255;
    if (out.y >= 160) out.y -= 256;
    // A double-size affine box is centred on the sprite; drawn unrotated here.
    if (affine && (a & 0x200)) { out.x += out.width / 2; out.y += out.height / 2; }
    out.eight_bit = a & 0x2000;
    out.hflip = !affine && (b & 0x1000);
    out.vflip = !affine && (b & 0x2000);
    out.translucent = mode == 1;
    out.tile = c & 1023;
    out.priority = (c >> 10) & 3;
    out.palette = c >> 12;
    out.index = index;
    return true;
}

// ARGB of one sprite pixel, 0 when transparent.
std::uint32_t object_pixel(const Hardware& hw, const Object& o, bool linear, int x, int y) {
    if (o.hflip) x = o.width - 1 - x;
    if (o.vflip) y = o.height - 1 - y;
    const int step = o.eight_bit ? 2 : 1;
    const int row = linear ? (o.width / 8) * step : 32;
    const int tile = (o.tile + (y / 8) * row + (x / 8) * step) & 1023;
    const std::uint8_t* data = hw.vram + 0x10000 + tile * 32;
    if (o.eight_bit) {
        const std::size_t at = static_cast<std::size_t>(tile) * 32 + (y % 8) * 8 + x % 8;
        if (at >= 0x8000) return 0;
        const int index = hw.vram[0x10000 + at];
        return index ? argb555(u16(hw.palette + 0x200 + index * 2)) : 0;
    }
    const int byte = data[(y % 8) * 4 + (x % 8) / 2];
    const int index = (x & 1) ? byte >> 4 : byte & 15;
    return index ? argb555(u16(hw.palette + 0x200 + (o.palette * 16 + index) * 2)) : 0;
}

std::uint32_t mix(std::uint32_t a, std::uint32_t b) {
    return 0xFF000000u | (((a & 0xFEFEFEu) >> 1) + ((b & 0xFEFEFEu) >> 1));
}
}  // namespace

void Scene::draw_actors(const Hardware& hardware, const Location& where, const View& view,
                        const Camera& camera) {
    const bool linear = u16(hardware.io) & 0x40;
    const int view_left = (240 - view.width) / 2;
    const float c40 = std::cos(40 * kRadians), s40 = std::sin(40 * kRadians);
    struct Placed { float left, right, depth; };
    Placed placed[128];
    int count = 0;
    for (int index = 0; index < 128; ++index) {
        Object o{};
        // Priorities 0 and 1 are interface pieces, drawn over everything later.
        if (!parse_object(hardware.oam, index, o) || o.priority < 2) continue;
        if (o.x + o.width <= view_left || o.x >= view_left + view.width || o.y + o.height <= 0 ||
            o.y >= 160)
            continue;
        const float foot_x = where.camera_x + o.x + o.width / 2.0f;
        const float foot_y = static_cast<float>(where.camera_y + o.y + o.height);
        float point[3];
        world(foot_x, foot_y, level_at(foot_x, foot_y), point);
        const Projected foot = camera.project(point[0], point[1], point[2]);
        const float render_scale = foot.scale / 8.0f;
        const float foot_depth = foot.inverse_depth > 0.0f
                                     ? 1.0f / foot.inverse_depth
                                     : foot.d;
        const bool flat = o.height <= 8;  // shadows lie on the ground
        float depth, per_row = 0.0f;
        if (flat) {
            float back[3];
            world(foot_x, foot_y - 8, level_at(foot_x, foot_y - 8), back);
            const Projected behind = camera.project(back[0], back[1], back[2]);
            const float behind_depth = behind.inverse_depth > 0.0f
                                           ? 1.0f / behind.inverse_depth
                                           : behind.d;
            per_row = (behind_depth - foot_depth) / (8.0f * render_scale);
            depth = foot_depth - 0.2f;
        } else {
            // An upright figure seen at mid-body, so it sorts against solids.
            depth = foot_depth - o.height / 16.0f * (c40 / s40);
        }
        // A later entry never covers an earlier one that it overlaps.
        const int output_width = std::max(1, static_cast<int>(std::lround(o.width * render_scale)));
        const int output_height = std::max(1, static_cast<int>(std::lround(o.height * render_scale)));
        for (int i = 0; i < count; ++i)
            if (foot.x + output_width / 2.0f > placed[i].left &&
                foot.x - output_width / 2.0f < placed[i].right)
                depth = std::max(depth, placed[i].depth + 0.01f);
        const int left = static_cast<int>(std::lround(foot.x - output_width / 2.0f));
        const int top = static_cast<int>(std::lround(foot.y)) - output_height;
        placed[count++] = {static_cast<float>(left), static_cast<float>(left + output_width), depth};
        for (int y = std::max(0, -top); y < output_height && top + y < frame_height_; ++y) {
            const float at = depth + (flat ? per_row * (output_height - y) : 0.0f);
            for (int x = std::max(0, -left); x < output_width && left + x < frame_width_; ++x) {
                const std::size_t pixel = static_cast<std::size_t>(top + y) * frame_width_ + left + x;
                if (at >= depth_[pixel]) continue;
                const int source_x = std::min(o.width - 1,
                    static_cast<int>(static_cast<float>(x) * o.width / output_width));
                const int source_y = std::min(o.height - 1,
                    static_cast<int>(static_cast<float>(y) * o.height / output_height));
                const std::uint32_t texel = object_pixel(hardware, o, linear, source_x, source_y);
                if (!texel) continue;
                colour_[pixel] = o.translucent ? mix(colour_[pixel], texel) : texel;
                if (!o.translucent) depth_[pixel] = at;
            }
        }
    }
}

void Scene::draw_interface(const Hardware& hardware, const View& view) {
    const int view_left = (240 - view.width) / 2;
    const auto put = [&](int gx, int gy, std::uint32_t colour) {
        const int left = (gx - view_left) * view.scale;
        if (left < 0 || left + view.scale > frame_width_) return;
        for (int y = 0; y < view.scale; ++y)
            std::fill_n(colour_ + static_cast<std::size_t>(gy * view.scale + y) * frame_width_ + left,
                        view.scale, colour);
    };
    // BG0 carries the game's text boxes and status displays.
    const std::uint16_t control = u16(hardware.io + 8);
    if ((u16(hardware.io) & 0x100u) && !(control & 0x80u)) {
        const std::uint8_t* chars = hardware.vram + ((control >> 2) & 3) * 0x4000;
        const std::uint8_t* screen = hardware.vram + ((control >> 8) & 31) * 0x800;
        const int sx = u16(hardware.io + 0x10) & 511, sy = u16(hardware.io + 0x12) & 511;
        for (int y = 0; y < 160; ++y) {
            const int my = (y + sy) & 255;
            for (int x = 0; x < 240; ++x) {
                const int mx = (x + sx) & 255;
                const std::uint16_t entry = u16(screen + ((my >> 3) * 32 + (mx >> 3)) * 2);
                const int px = (entry & 0x400) ? 7 - (mx & 7) : mx & 7;
                const int py = (entry & 0x800) ? 7 - (my & 7) : my & 7;
                const std::size_t at = static_cast<std::size_t>(chars - hardware.vram) +
                                       (entry & 1023) * 32 + py * 4 + px / 2;
                if (at >= 0x18000) continue;
                const int index = (px & 1) ? hardware.vram[at] >> 4 : hardware.vram[at] & 15;
                if (index) put(x, y, argb555(u16(hardware.palette + ((entry >> 12) * 16 + index) * 2)));
            }
        }
    }
    const bool linear = u16(hardware.io) & 0x40;
    for (int index = 127; index >= 0; --index) {
        Object o{};
        if (!parse_object(hardware.oam, index, o) || o.priority >= 2) continue;
        for (int y = std::max(0, -o.y); y < o.height && o.y + y < 160; ++y)
            for (int x = 0; x < o.width; ++x) {
                const std::uint32_t texel = object_pixel(hardware, o, linear, x, y);
                if (texel) put(o.x + x, o.y + y, texel);
            }
    }
}

}  // namespace craftknight::field
