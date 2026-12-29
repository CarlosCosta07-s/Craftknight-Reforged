// The port's own switches, so the Options screen can change them while running.
// Each keeps its Mods-page value until the player picks one there.
#pragma once

namespace craftknight::features {
int difficulty();  // 0 normal, 1 hard, 2 very hard
void set_difficulty(int level);
void apply_difficulty();  // call every frame: mod reloads drop the hook
bool widescreen();
void set_widescreen(bool on);
bool mouse_menus();
void set_mouse_menus(bool on);
bool command_menu();
void set_command_menu(bool on);
}  // namespace craftknight::features
