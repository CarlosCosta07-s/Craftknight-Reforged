// Craftknight Reforged: title declaration for the shared gbarecomp host.
#include "command_menu.h"
#include "community_mods_menu.h"
#include "game_entry.h"
#include "hard_mode.h"
#include "mouse_menu.h"
#include "remaster_mode.h"
#include "settings_menu.h"
#include "widescreen.h"

namespace {
void configure_game(gbarecomp::RunOptions& opts, bool /*mobile*/) {
    opts.bios_free_supported = true;
    opts.builtin_game_name = "Summon Night: Swordcraft Story 2";
    opts.builtin_rom_sha1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121";
    opts.builtin_rom_crc32 = 0x1EAC1F48u;
    opts.launcher_region = "USA";
    opts.launcher_game_config = GBARECOMP_DEFAULT_GAME_CONFIG;

    // Expose the community package catalog only. Built-in title features below
    // remain native and do not depend on a package being installed or enabled.
    opts.mod_game_id = "swordcraft2";

    // PC quality-of-life features provided by the engine.
    opts.expose_assist_tools = true;           // in-game menu: speed, rewind, states
    opts.assist_fast_forward_multiplier_default = 4;
    opts.rewind_history_seconds = 30;
    opts.autosave_interval_seconds = 60;       // recover after a crash
    opts.resume_suspend_state_on_launch = true;
    opts.freely_resizable_window = true;

    // Built-in PC features are linked directly into this title executable.
    // They are configured here and controlled by the in-game Options screen.
    craftknight::configure_hard_mode();
    craftknight::configure_widescreen(opts);
    craftknight::configure_mouse_menu(opts);
    craftknight::configure_command_menu(opts);
    craftknight::configure_settings_menu(opts);
    craftknight::configure_community_mods_menu(opts);
    craftknight::configure_remaster_mode(opts);
    opts.launcher_expose_widescreen = false;
    opts.launcher_expose_adaptive_view = false;
}
}  // namespace

namespace gbarecomp {
GameEntry game_entry() { return {configure_game, nullptr}; }
}  // namespace gbarecomp
