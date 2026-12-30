#include "game_config.h"

#include "command_menu.h"
#include "community_mods_menu.h"
#include "game_entry.h"
#include "hard_mode.h"
#include "mouse_menu.h"
#include "settings_menu.h"
#include "widescreen.h"

namespace craftknight {

void configure_game_options(gbarecomp::RunOptions& opts, bool /*mobile*/) {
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
    opts.expose_assist_tools = true;
    opts.assist_fast_forward_multiplier_default = 4;
    opts.rewind_history_seconds = 30;
    opts.autosave_interval_seconds = 60;
    opts.resume_suspend_state_on_launch = true;
    opts.freely_resizable_window = true;

    // These features and their data contracts are shared by both executables.
    // Only the remaster executable installs the experimental presentation host.
    configure_hard_mode();
    configure_widescreen(opts);
    configure_mouse_menu(opts);
    configure_command_menu(opts);
    configure_settings_menu(opts);
    configure_community_mods_menu(opts);
    opts.launcher_expose_widescreen = false;
    opts.launcher_expose_adaptive_view = false;
}

}  // namespace craftknight
