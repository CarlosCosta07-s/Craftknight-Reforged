#pragma once

#include <cstdint>

namespace craftknight::widescreen {

struct MarginPolicy {
    bool publish_tilemap_provider = false;
    bool authored_layers = false;
    bool pillarbox = true;
};

constexpr MarginPolicy make_margin_policy(bool requested, bool field_valid) noexcept {
    if (!requested) return {false, false, true};
    return {true, field_valid, !field_valid};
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
