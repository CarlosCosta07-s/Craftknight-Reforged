// PC version of the game's Options screen. See settings_menu.cpp.
#pragma once
#include "runtime.h"

namespace craftknight {
// Call after configure_command_menu: this wraps its input policy and owns the
// overlay.
void configure_settings_menu(gbarecomp::RunOptions& opts);
bool settings_menu_visible();
}  // namespace craftknight
