// Craftknight Reforged: title declaration for the shared gbarecomp host.
#include "game_entry.h"

namespace {
void configure_game(gbarecomp::RunOptions& opts, bool /*mobile*/) {
    opts.bios_free_supported = true;
    opts.builtin_game_name = "Summon Night: Swordcraft Story 2";
    opts.builtin_rom_sha1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121";
    opts.builtin_rom_crc32 = 0x1EAC1F48u;
    opts.launcher_region = "USA";
    opts.launcher_game_config = GBARECOMP_DEFAULT_GAME_CONFIG;
}
}  // namespace

namespace gbarecomp {
GameEntry game_entry() { return {configure_game, nullptr}; }
}  // namespace gbarecomp
