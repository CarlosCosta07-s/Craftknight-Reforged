// Optional "Hard Mode": scales battle damage at the game's apply-damage routine.
//
// 0x08036C30 (THUMB): r0 = combatant, r1 = damage (negative heals). Current HP
// is combatant+0xB0, the combo damage counter combatant+0xC0, and the player is
// the combatant at *(0x03006808)+0x55C. A function hook cannot change r1, so it
// pre-adjusts HP by the difference and lets the original routine run.
#include "port_features.h"
#include "mod_function_hooks.h"
#include "runtime_arm.h"

#include <cstring>

namespace {
constexpr const char* kHook = "craftknight.difficulty.damage";
int g_taken_pct = 100;  // damage the player takes
int g_dealt_pct = 100;  // damage enemies take
int g_level = 0;        // persisted by the native PC Options screen

void use_level(int level) {
    g_taken_pct = level == 2 ? 200 : level == 1 ? 150 : 100;
    g_dealt_pct = level == 2 ? 60 : level == 1 ? 75 : 100;
    gba_title_set_function_hook_enabled(kHook, level > 0);
}

int scale_damage(uint32_t, int, ArmCpuState* cpu) {
    const uint32_t unit = cpu->R[0];
    const int32_t damage = static_cast<int32_t>(cpu->R[1]);
    if (damage <= 0 || damage > 99999) return 0;  // healing and refreshes
    const bool player = unit == bus_read_u32(0x03006808u) + 0x55Cu;
    int32_t scaled = (damage * (player ? g_taken_pct : g_dealt_pct) + 50) / 100;
    if (scaled < 1) scaled = 1;
    const uint32_t extra = static_cast<uint32_t>(scaled - damage);
    bus_write_u32(unit + 0xB0u, bus_read_u32(unit + 0xB0u) - extra);
    bus_write_u32(unit + 0xC0u, bus_read_u32(unit + 0xC0u) + extra);
    return 0;  // run the original routine
}

struct RegisterDifficultyHook {
    RegisterDifficultyHook() {
        (void)gba_title_register_function_hook(kHook, 0x08036C30u, 1, scale_damage);
    }
} g_register_difficulty_hook;
}  // namespace

void configure_hard_mode() {
    g_level = 0;
    use_level(g_level);
}

namespace craftknight::features {
int difficulty() { return g_level; }
void set_difficulty(int level) {
    g_level = level < 0 ? 0 : level > 2 ? 2 : level;
    use_level(g_level);
}
void apply_difficulty() {
    use_level(g_level);
}
}  // namespace craftknight::features
