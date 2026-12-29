// Optional PC version of the field COMMAND menu. See command_menu.cpp.
#pragma once
#include "host_overlay.h"
#include "runtime.h"

namespace craftknight {
// Call after configure_mouse_menu: this wraps its input policy.
void configure_command_menu(gbarecomp::RunOptions& opts);
bool command_menu_visible();
void draw_command_menu(gbarecomp::HostOverlay* overlay);
}  // namespace craftknight
