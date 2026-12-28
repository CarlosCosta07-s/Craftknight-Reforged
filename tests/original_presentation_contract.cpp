#include "presentation_layout.h"

#include <cstdio>
#include <cstdlib>

namespace {

void expect_integer_layout(int drawable_width, int drawable_height,
                           int expected_x, int expected_y,
                           int expected_width, int expected_height,
                           int expected_scale, const char* label) {
    const auto layout = gbarecomp::compute_integer_presentation_layout(
        drawable_width, drawable_height, 240, 160);
    if (layout.x != expected_x || layout.y != expected_y ||
        layout.width != expected_width || layout.height != expected_height ||
        layout.integer_scale != expected_scale) {
        std::fprintf(stderr,
                     "%s: got {%d,%d %dx%d scale=%d}, expected "
                     "{%d,%d %dx%d scale=%d}\n",
                     label, layout.x, layout.y, layout.width, layout.height,
                     layout.integer_scale, expected_x, expected_y,
                     expected_width, expected_height, expected_scale);
        std::exit(1);
    }
    if (layout.width > 0 &&
        (layout.width != 240 * expected_scale ||
         layout.height != 160 * expected_scale)) {
        std::fprintf(stderr, "%s: logical pixels are not uniform multiples\n", label);
        std::exit(1);
    }
}

}  // namespace

int main() {
    // Full-HD, QHD and 4K must retain square, uniform source-pixel blocks.
    expect_integer_layout(1920, 1080, 240, 60, 1440, 960, 6, "1080p");
    expect_integer_layout(2560, 1440, 200, 0, 2160, 1440, 9, "1440p");
    expect_integer_layout(3840, 2160, 360, 40, 3120, 2080, 13, "4K");
    expect_integer_layout(1280, 720, 160, 40, 960, 640, 4, "720p");
    expect_integer_layout(1000, 700, 20, 30, 960, 640, 4, "non-standard window");

    // Below native 240x160, preserve the aspect ratio rather than crop.
    const auto small = gbarecomp::compute_integer_presentation_layout(120, 80, 240, 160);
    if (small.x != 0 || small.y != 0 || small.width != 120 ||
        small.height != 80 || small.integer_scale != 0) {
        std::fprintf(stderr, "small-window fallback changed the native aspect ratio\n");
        return 1;
    }

    std::puts("original_presentation_contract: PASS");
    return 0;
}
