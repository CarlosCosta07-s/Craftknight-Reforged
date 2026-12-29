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
#include "port_features.h"
#include "settings_menu.h"

#include "runtime_arm.h"
#include "touch_input.h"
#include "ui_kit.h"

#include <SDL.h>

#include <algorithm>

namespace {
constexpr std::uint16_t kA = 1, kB = 2, kUp = 1 << 6, kDown = 1 << 7;

bool g_enabled = true;
bool enabled() { return g_enabled; }

int g_target = -1;       // item the cursor should reach
bool g_confirm = false;  // press A once it is there
std::uint16_t g_key = 0;
int g_hold = 0, g_gap = 0, g_patience = 0;
int g_stepped_from = -1;  // cursor position at the last steering press
int g_scroll_remaining = 0;  // queued list steps from high-resolution wheel events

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
    const float dx = ui::input().mouse_x * static_cast<float>(info.drawable_width) / w;
    const float dy = ui::input().mouse_y * static_cast<float>(info.drawable_height) / h;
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
    const ui::Input& mouse = ui::input();
    if (!enabled() || craftknight::command_menu_visible() ||
        craftknight::settings_menu_visible()) {  // those screens handle the mouse
        g_target = -1;
        g_confirm = false;
        g_hold = g_gap = 0;
        g_scroll_remaining = 0;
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
        g_scroll_remaining = 0;
    }

    if (mouse.moved && hovered >= 0) {
        g_scroll_remaining = 0;
        g_stepped_from = -1;
        g_target = hovered;
        g_patience = 240;
    }
    if (mouse.left) {
        g_scroll_remaining = 0;
        if (hovered >= 0) {
            g_stepped_from = -1;
            g_target = hovered;
            g_confirm = true;
            g_patience = 240;
        } else if (!ready && !g_gap) {
            press(kA);  // dialogue and screens without a list
        }
    }
    if (mouse.right) {
        g_scroll_remaining = 0;
        g_target = -1;
        g_confirm = false;
        press(kB);
    }
    if (mouse.wheel) {
        if (ready) {
            // A single SDL event can represent several wheel/trackpad steps.
            // Queue a bounded amount and feed one original menu press at a time.
            const int delta = std::clamp(mouse.wheel, -12, 12);
            g_scroll_remaining = std::clamp(g_scroll_remaining - delta, -24, 24);
            g_target = -1;
            g_confirm = false;
            g_stepped_from = -1;
        } else if (!g_gap) {
            press(mouse.wheel > 0 ? kUp : kDown);
        }
    }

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

    if (ready && g_target < 0 && g_scroll_remaining != 0 && !g_hold && !g_gap) {
        const bool down = g_scroll_remaining > 0;
        press(down ? kDown : kUp);
        g_scroll_remaining += down ? -1 : 1;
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

}  // namespace

namespace craftknight::features {
bool mouse_menus() { return enabled(); }
void set_mouse_menus(bool on) {
    g_enabled = on;
    ui::watch_input();
}
}  // namespace craftknight::features

namespace craftknight {
void configure_mouse_menu(gbarecomp::RunOptions& opts) {
    g_enabled = true;
    ui::watch_input();
    opts.input_frame = input;
}
}  // namespace craftknight
