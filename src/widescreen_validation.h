#pragma once

#include <cstdint>

namespace craftknight::widescreen {

struct MarginPolicy {
    bool publish_tilemap_provider = false;
    bool authored_layers = false;
    bool clip_native_objects = false;
    bool pillarbox = false;
};

constexpr MarginPolicy make_margin_policy(bool requested, bool field_valid) noexcept {
    if (!requested) return {false, false, false, false};
    // OBJ sprites hidden just beyond native X=0..239 must not leak into newly
    // exposed margins. This is safe for the original center: the PPU flag only
    // affects the expanded renderer.
    return {field_valid, field_valid, true, !field_valid};
}

constexpr bool valid_ewram_tilemap_range(std::uint32_t address,
                                        std::uint64_t byte_count) noexcept {
    constexpr std::uint32_t kEwramBegin = 0x02000000u;
    constexpr std::uint32_t kEwramEnd = 0x02040000u;
    if (byte_count == 0 || address < kEwramBegin ||
        address >= kEwramEnd || (address & 1u) != 0) {
        return false;
    }
    return byte_count <= static_cast<std::uint64_t>(kEwramEnd - address);
}

}  // namespace craftknight::widescreen
