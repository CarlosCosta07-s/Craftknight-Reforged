#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace craftknight::remaster {

enum class RemasterGameplayMemoryRegion : std::uint8_t {
    Ewram,
    Iwram,
    Io
};

struct RemasterGameplayMemoryCondition {
    RemasterGameplayMemoryRegion region=RemasterGameplayMemoryRegion::Ewram;
    std::uint32_t offset=0;
    std::uint8_t width=1;  // 1, 2 or 4 bytes, little-endian.
    std::uint32_t mask=0xff;
    std::uint32_t expected=0;
};

struct RemasterGameplayMemoryStateRule {
    std::string state_id;
    // Every condition must match. Rules are evaluated in declaration order;
    // the first matching rule wins.
    std::vector<RemasterGameplayMemoryCondition> all_of;
};

struct RemasterGameplayMemoryStateProfile {
    std::string fallback_state_id;
    std::vector<RemasterGameplayMemoryStateRule> rules;
};

struct RemasterGameplayMemoryView {
    std::span<const std::uint8_t> ewram;
    std::span<const std::uint8_t> iwram;
    std::span<const std::uint8_t> io;
};

struct RemasterGameplayMemoryStateSample {
    std::string state_id;
    std::size_t matched_rule_index=static_cast<std::size_t>(-1);
    bool used_fallback=true;
};

// Validates a caller-authored, ROM-specific state profile. No addresses,
// bitfields or meanings are inferred by this module.
bool validate_remaster_gameplay_memory_state_profile(
    const RemasterGameplayMemoryStateProfile& profile,
    std::string* error=nullptr);

// Reads only the supplied const memory spans. A profile may contain up to 32
// ordered rules, each with up to 16 ANDed conditions. Output is unchanged on
// invalid profile or out-of-range memory access.
bool sample_remaster_gameplay_memory_state(
    const RemasterGameplayMemoryStateProfile& profile,
    const RemasterGameplayMemoryView& memory,
    RemasterGameplayMemoryStateSample* output,
    std::string* error=nullptr);

}  // namespace craftknight::remaster
