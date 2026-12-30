// The real-time field renderer must reject what it cannot trust.
#include "field_runtime.h"

#include <cstdio>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <vector>

using namespace craftknight::field;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr, "FAIL: %s\n", what); ++failures; }
}
}  // namespace

int main() {
    Scene scene;
    std::string error;
    check(!scene.load("does-not-exist.ckscene", &error), "missing file is refused");
    { std::ofstream("broken.ckscene", std::ios::binary) << "CKSC\1\0\0\0\2"; }
    check(!scene.load("broken.ckscene", &error), "truncated file is refused");
    check(scene.triangle_count() == 0, "nothing is kept from a refused file");

    std::vector<std::uint8_t> io(0x60, 0), ewram(0x40000, 0), iwram(0x8000, 0);
    Location where;
    check(!read_location(io.data(), ewram.data(), iwram.data(), where), "blank state is no field");
    check(!scene.matches(where), "an empty scene matches nothing");

    // A tilemap pointer past the end of memory must not be followed.
    io[1] = 0x0E;
    for (int bg = 1; bg <= 2; ++bg) {
        std::uint8_t* record = iwram.data() + 0x2990 + 0x34 * bg;
        const std::uint32_t flags = 0x4000, map = 0x0203FFF0;
        const std::uint16_t size = 512;
        std::memcpy(record, &flags, 4);
        std::memcpy(record + 4, &size, 2);
        std::memcpy(record + 6, &size, 2);
        std::memcpy(record + 0x1C, &map, 4);
    }
    check(!read_location(io.data(), ewram.data(), iwram.data(), where), "out of range map is refused");

    // A tiny synthetic scene verifies that cached depth ordering produces the
    // same pixels as a freshly loaded scene after panning, rotation and resize.
    const char* cache_scene_path = "field-runtime-order-cache-test.ckscene";
    {
        std::ofstream out(cache_scene_path, std::ios::binary);
        const auto put = [&out](const auto& value) {
            out.write(reinterpret_cast<const char*>(&value), sizeof(value));
        };
        const std::uint32_t magic = 0x43534B43u, version = 1;
        const std::uint16_t map_size = 256, grid_size = 2;
        const std::uint32_t ground_hash = 0x12345678u, object_hash = 0x87654321u;
        const float stretch = 1.0f, rise = 1.0f;
        put(magic); put(version); put(map_size); put(map_size);
        put(ground_hash); put(object_hash); put(stretch); put(rise);
        put(grid_size); put(grid_size);
        const std::int16_t level = 0;
        for (int i = 0; i < 4; ++i) put(level);
        const std::uint16_t palette_banks = 0;
        put(palette_banks);
        const std::uint32_t palette_total = 0;
        for (int i = 0; i < 3; ++i) put(palette_total);
        const std::uint8_t sky = 0;
        for (int i = 0; i < 3; ++i) put(sky);
        const std::uint16_t texture_count = 1, texture_size = 1;
        put(texture_count); put(texture_size); put(texture_size);
        const std::uint8_t rgba[4] = {200, 100, 50, 255};
        out.write(reinterpret_cast<const char*>(rgba), sizeof(rgba));
        const std::uint32_t triangle_count = 1;
        const std::uint16_t texture_index = 0;
        put(triangle_count); put(texture_index);
        const float vertices[3][5] = {
            {-10.0f, 0.0f, 0.0f, 0.0f, 0.0f},
            { 10.0f, 0.0f, 0.0f, 1.0f, 0.0f},
            {  0.0f, 15.0f, 0.0f, 0.5f, 1.0f},
        };
        for (const auto& vertex : vertices)
            for (float value : vertex) put(value);
        const std::uint16_t cloud_count = 1;
        const std::uint16_t cloud_width = 16, cloud_height = 8;
        const std::int16_t cloud_first_row = 0;
        const float cloud_depth = 24.0f;
        put(cloud_count);
        put(cloud_width);
        put(cloud_height);
        put(cloud_first_row);
        put(cloud_depth);
        std::vector<std::uint8_t> cloud_rgba(
            static_cast<std::size_t>(cloud_width) * cloud_height * 4u);
        for (std::size_t pixel = 0; pixel < cloud_rgba.size(); pixel += 4) {
            cloud_rgba[pixel + 0] = 180;
            cloud_rgba[pixel + 1] = 210;
            cloud_rgba[pixel + 2] = 255;
            cloud_rgba[pixel + 3] = 220;
        }
        out.write(reinterpret_cast<const char*>(cloud_rgba.data()),
                  static_cast<std::streamsize>(cloud_rgba.size()));
        check(static_cast<bool>(out), "synthetic cache scene is written");
    }

    Scene cached_scene, fresh_scene;
    check(cached_scene.load(cache_scene_path, &error), "cache test scene loads");
    check(fresh_scene.load(cache_scene_path, &error), "fresh reference scene loads");
    check(cached_scene.triangle_count() == 1, "cache test scene has one triangle");
    std::vector<std::uint8_t> test_io(0x60, 0), test_vram(0x18000, 0),
        test_palette(0x400, 0), test_oam(0x400, 0);
    const Hardware test_hardware{test_io.data(), test_vram.data(),
        test_palette.data(), test_oam.data()};
    Location initial{256, 256, 0, 0, 0x12345678u, 0x87654321u};
    View test_view;
    test_view.scale = 2;
    test_view.yaw = 0.0f;
    test_view.pitch = 40.0f;
    std::vector<std::uint32_t> cached_pixels, fresh_pixels;
    cached_scene.render(test_hardware, initial, test_view, cached_pixels);
    check(cached_scene.depth_order_rebuild_count() == 1,
          "depth order is built on the first render");
    check(std::find(cached_pixels.begin(), cached_pixels.end(), 0xFFC86432u) != cached_pixels.end(),
          "synthetic triangle is visible in the output");

    Location panned = initial;
    panned.camera_x = 16;
    panned.camera_y = 24;
    cached_scene.render(test_hardware, panned, test_view, cached_pixels);
    fresh_scene.render(test_hardware, panned, test_view, fresh_pixels);
    check(cached_pixels == fresh_pixels,
          "cached order matches a fresh render after camera panning");
    check(cached_scene.depth_order_rebuild_count() == 1,
          "camera panning reuses the static depth order");

    View rotated = test_view;
    rotated.yaw = 13.5f;
    rotated.pitch = 42.5f;
    cached_scene.render(test_hardware, panned, rotated, cached_pixels);
    fresh_scene.render(test_hardware, panned, rotated, fresh_pixels);
    check(cached_pixels == fresh_pixels,
          "reordered scene matches a fresh render after camera rotation");
    check(cached_scene.depth_order_rebuild_count() == 2,
          "camera rotation invalidates and rebuilds the depth order");

    View resized = rotated;
    resized.scale = 3;
    cached_scene.render(test_hardware, panned, resized, cached_pixels);
    fresh_scene.render(test_hardware, panned, resized, fresh_pixels);
    check(cached_pixels == fresh_pixels,
          "cached order matches a fresh render after output resize");
    check(cached_scene.depth_order_rebuild_count() == 2,
          "output scale changes do not rebuild orientation-only ordering");

    const std::vector<std::uint32_t> unzoomed_pixels = cached_pixels;
    View zoomed = resized;
    zoomed.zoom = 1.2f;
    zoomed.target_offset_x = 10.0f;
    zoomed.target_offset_y = -6.0f;
    cached_scene.render(test_hardware, panned, zoomed, cached_pixels);
    fresh_scene.render(test_hardware, panned, zoomed, fresh_pixels);
    check(cached_pixels == fresh_pixels,
          "cached depth order matches a fresh render with zoom and follow offsets");
    check(cached_pixels != unzoomed_pixels,
          "zoom and smoothed follow offsets change the scene composition");
    check(cached_scene.depth_order_rebuild_count() == 2,
          "zoom and follow smoothing do not rebuild orientation-only depth order");

    View hd2d = resized;
    hd2d.yaw = 0.0f;
    hd2d.pitch = 40.0f;
    hd2d.perspective_distance = 180.0f;
    cached_scene.render(test_hardware, panned, hd2d, cached_pixels);
    fresh_scene.render(test_hardware, panned, hd2d, fresh_pixels);
    check(cached_pixels == fresh_pixels,
          "fixed top-down perspective matches a fresh reference render");
    check(cached_pixels != unzoomed_pixels,
          "HD-2D perspective changes geometry projection without a screen filter");
    check(cached_scene.depth_order_rebuild_count() == 3,
          "the fixed top-down angle rebuilds the orientation-only cache once");

    View invalid_lens = hd2d;
    invalid_lens.perspective_distance = -100.0f;
    cached_scene.render(test_hardware, panned, invalid_lens, cached_pixels);
    check(cached_scene.depth_order_rebuild_count() == 3,
          "lens changes do not rebuild the static orientation depth order");
    std::remove(cache_scene_path);

    return failures;
}
