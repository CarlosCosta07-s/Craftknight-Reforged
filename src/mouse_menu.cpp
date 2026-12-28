// Mouse control for the game's menus, by synthesizing the buttons the game
// already understands. Guest memory is only read.
//
// Scrolling lists share one widget, with 0x18C-byte records from 0x03003190:
// +0x00 state (3 = accepting input), +0x02/+0x03 position in tiles,
// +0x07 visible rows, +0x0A first item shown, +0x0C cursor row,
// +0x154 item count. Rows are 16 pixels tall. A submenu reuses the record with
// its own position. The widget's update function (0x08008C00) only runs while a
// key is pressed, so the records are read directly each frame.
#include "mouse_menu.h"

#include "command_menu.h"

#include "mod_runtime.h"
#include "runtime_arm.h"
#include "touch_input.h"

#include <SDL.h>

namespace {
constexpr const char* kPlugin = "craftknight.mouse-menus";
constexpr std::uint16_t kA = 1, kB = 2, kUp = 1 << 6, kDown = 1 << 7;

bool g_enabled = false;

// Written by the SDL event watch, consumed once per guest frame.
struct Mouse {
    int x = 0, y = 0;  // window coordinates
    bool moved = false, left = false, right = false;
    int wheel = 0;
} g_mouse;

int g_target = -1;       // item the cursor should reach
bool g_confirm = false;  // press A once it is there
std::uint16_t g_key = 0;
int g_hold = 0, g_gap = 0, g_patience = 0;
int g_stepped_from = -1;  // cursor position at the last steering press

int watch(void*, SDL_Event* e) {
    if (!g_enabled) return 1;
    if (e->type == SDL_MOUSEMOTION) {
        g_mouse.x = e->motion.x;
        g_mouse.y = e->motion.y;
        g_mouse.moved = true;
    } else if (e->type == SDL_MOUSEBUTTONDOWN) {
        g_mouse.x = e->button.x;
        g_mouse.y = e->button.y;
        if (e->button.button == SDL_BUTTON_LEFT) g_mouse.left = true;
        if (e->button.button == SDL_BUTTON_RIGHT) g_mouse.right = true;
    } else if (e->type == SDL_MOUSEWHEEL) {
        g_mouse.wheel += e->wheel.y;
    }
    return 1;
}

// Record of the list on screen that accepts input, or 0.
uint32_t active_list() {
    uint32_t found = 0;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint32_t record = 0x03003190u + 0x18Cu * i;
        const int rows = bus_read_u8(record + 7), count = bus_read_u16(record + 0x154);
        if (bus_read_u8(record) == 3 && bus_read_u8(record + 2) < 30 &&
            bus_read_u8(record + 3) < 20 && rows >= 1 && rows <= 10 && count >= 1 && count <= 512)
            found = record;
    }
    return found;
}

// Pointer position in native 240x160 pixels.
bool to_game(const gbarecomp::TouchFrameInfo& info, int& x, int& y) {
    SDL_Window* window = SDL_GetMouseFocus();
    int w = 0, h = 0;
    if (window) SDL_GetWindowSize(window, &w, &h);
    if (w <= 0 || h <= 0 || info.game_rect.width <= 0 || info.game_rect.height <= 0)
        return false;
    const float dx = g_mouse.x * static_cast<float>(info.drawable_width) / w;
    const float dy = g_mouse.y * static_cast<float>(info.drawable_height) / h;
    x = static_cast<int>((dx - info.game_rect.x) * info.view_width / info.game_rect.width) -
        static_cast<int>(info.extra_left);
    y = static_cast<int>((dy - info.game_rect.y) * info.view_height / info.game_rect.height) -
        static_cast<int>(info.extra_top);
    return true;
}

void press(std::uint16_t key) {
    g_key = key;
    g_hold = 2;  // frames down, then frames up, so each press is a new edge
    g_gap = 3;
}

std::uint16_t input(const gbarecomp::TouchFrameInfo* info) {
    if (!g_enabled) return 0x03FF;
    if (craftknight::command_menu_visible()) {  // that screen handles the mouse
        g_mouse = {};
        g_target = -1;
        g_confirm = false;
        g_hold = g_gap = 0;
        return 0x03FF;
    }

    const uint32_t record = active_list();
    const bool ready = record != 0;
    int current = -1, hovered = -1;
    if (ready) {
        const int top = bus_read_u16(record + 0x0A);
        current = top + bus_read_u8(record + 0x0C);
        int x = 0, y = 0;
        if (to_game(*info, x, y)) {
            const int left = bus_read_u8(record + 2) * 8, first = bus_read_u8(record + 3) * 8;
            int rows = bus_read_u8(record + 7);
            const int count = bus_read_u16(record + 0x154);
            if (count - top < rows) rows = count - top;
            if (x >= left - 40 && x < left + 104 && y >= first && y < first + rows * 16)
                hovered = top + (y - first) / 16;
        }
    } else {
        g_target = -1;
        g_confirm = false;
    }

    if (g_mouse.moved && hovered >= 0) {
        g_stepped_from = -1;
        g_target = hovered;
        g_patience = 240;
    }
    if (g_mouse.left) {
        if (hovered >= 0) {
            g_stepped_from = -1;
            g_target = hovered;
            g_confirm = true;
            g_patience = 240;
        } else if (!ready && !g_gap) {
            press(kA);  // dialogue and screens without a list
        }
    }
    if (g_mouse.right) {
        g_target = -1;
        g_confirm = false;
        press(kB);
    }
    if (g_mouse.wheel && !g_gap) {
        g_target = -1;
        press(g_mouse.wheel > 0 ? kUp : kDown);
    }
    g_mouse.moved = g_mouse.left = g_mouse.right = false;
    g_mouse.wheel = 0;

    if (g_target >= 0 && ready && !g_gap) {
        if (--g_patience < 0) {
            g_target = -1;
            g_confirm = false;
        } else if (current != g_target && current != g_stepped_from) {
            g_stepped_from = current;
            press(current < g_target ? kDown : kUp);
        } else {
            // Arrived, or the cursor no longer responds: stop steering.
            if (g_confirm && current == g_target) press(kA);
            g_target = -1;
            g_confirm = false;
        }
    }

    std::uint16_t keys = 0x03FF;
    if (g_hold) {
        --g_hold;
        keys = static_cast<std::uint16_t>(keys & ~g_key);
    } else if (g_gap) {
        --g_gap;
    }
    return keys;
}

void reset() { g_enabled = false; }
void activate() {
    static bool watching = false;
    if (!watching) SDL_AddEventWatch(watch, nullptr);
    watching = true;
    g_enabled = true;
}
}  // namespace

GBA_MOD_CONSTRUCTOR(register_craftknight_mouse_menus) {
    gba_mod_register_reset_callback(reset);
    gba_mod_register_activation_plugin(kPlugin, activate);
}

namespace craftknight {
void configure_mouse_menu(gbarecomp::RunOptions& opts) { opts.input_frame = input; }
}  // namespace craftknight
