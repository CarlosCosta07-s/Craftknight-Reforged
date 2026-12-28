// Optional "Hard Mode": scales battle damage at the game's apply-damage routine.
//
// 0x08036C30 (THUMB): r0 = combatant, r1 = damage (negative heals). Current HP
// is combatant+0xB0, the combo damage counter combatant+0xC0, and the player is
// the combatant at *(0x03006808)+0x55C. A function hook cannot change r1, so it
// pre-adjusts HP by the difference and lets the original routine run.
#include "mod_function_hooks.h"
#include "mod_runtime.h"
#include "runtime_arm.h"

#include <cstring>

namespace {
constexpr const char* kPlugin = "craftknight.hard-mode";
int g_taken_pct = 100;  // damage the player takes
int g_dealt_pct = 100;  // damage enemies take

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

void activate_hard_mode() {
    const char* level = gba_mod_option_value(
        "craftknight.display-enhancements", "hard-mode", "level");
    const bool very_hard = level && std::strcmp(level, "very-hard") == 0;
    g_taken_pct = very_hard ? 200 : 150;
    g_dealt_pct = very_hard ? 60 : 75;
    gba_mod_set_function_hook_enabled(kPlugin, 1);
}
}  // namespace

GBA_MOD_CONSTRUCTOR(register_craftknight_hard_mode) {
    gba_mod_register_function_entry_plugin(kPlugin, 0x08036C30u, 1, scale_damage);
    gba_mod_register_activation_plugin(kPlugin, activate_hard_mode);
}
