#include "widescreen_validation.h"

#include <cstdio>
#include <cstdint>
#include <limits>

namespace {
int failures = 0;
void check(bool condition, const char* label) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        ++failures;
    }
}
}

int main() {
    using craftknight::widescreen::make_margin_policy;
    using craftknight::widescreen::valid_ewram_tilemap_range;

    check(valid_ewram_tilemap_range(0x02000000u, 2), "first EWRAM tile entry");
    check(valid_ewram_tilemap_range(0x0203FFFEu, 2), "last EWRAM tile entry");
    check(!valid_ewram_tilemap_range(0x02040000u, 2), "EWRAM end is exclusive");
    check(!valid_ewram_tilemap_range(0x0203FFFEu, 4), "tilemap cannot cross EWRAM end");
    check(!valid_ewram_tilemap_range(0x0203FFFFu, 1), "16-bit tilemap alignment");
    check(!valid_ewram_tilemap_range(0x01FFFFFFu, 2), "address below EWRAM");
    check(!valid_ewram_tilemap_range(0x02000000u, 0), "empty tilemap");
    check(!valid_ewram_tilemap_range(0xFFFFFFF0u, 0x1000u), "32-bit address overflow attempt");
    check(!valid_ewram_tilemap_range(0x0203FFF0u, std::numeric_limits<std::uint64_t>::max()),
          "oversized range");

    const auto disabled = make_margin_policy(false, true);
    check(!disabled.publish_tilemap_provider && !disabled.authored_layers &&
          !disabled.clip_native_objects && !disabled.pillarbox,
          "disabled feature clears all owned presentation policy");

    const auto invalid_scene = make_margin_policy(true, false);
    check(!invalid_scene.publish_tilemap_provider && !invalid_scene.authored_layers &&
          invalid_scene.clip_native_objects && invalid_scene.pillarbox,
          "invalid scene keeps margins black and clips hidden native sprites");

    const auto valid_scene = make_margin_policy(true, true);
    check(valid_scene.publish_tilemap_provider && valid_scene.authored_layers &&
          valid_scene.clip_native_objects && !valid_scene.pillarbox,
          "validated field enables map margins and clips parked objects");

    if (failures) return 1;
    std::puts("widescreen_validation: PASS");
    return 0;
}
