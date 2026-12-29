// Native PC title settings. The Options screen controls these systems directly;
// their preferences are stored in craftknight-settings.ini, not in a mod catalog.
#pragma once

namespace craftknight::features {
int difficulty();  // 0 normal, 1 hard, 2 very hard
void set_difficulty(int level);
bool widescreen();
void set_widescreen(bool on);
bool mouse_menus();
void set_mouse_menus(bool on);
}  // namespace craftknight::features
