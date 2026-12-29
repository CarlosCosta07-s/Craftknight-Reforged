// PC version of the game's Options screen.
//
// The game's own screen keeps running underneath. Its settings (volumes,
// movement, colour, brightness) are only changed by pressing the buttons it
// already understands while reading the values back; guest memory is never
// written. The port's own settings (video, controls, difficulty) go through the
// host and are remembered in craftknight-settings.ini next to keybinds.ini.
//
// Detection: the COMMAND list record stays on page 2, row 3 (Options), stops
// accepting input, and the screen's working volume copies match the saved ones.
#include "settings_menu.h"

#include "command_menu.h"
#include "port_features.h"
#include "gba_bus.h"
#include "gba_io.h"
#include "host_overlay.h"
#include "host_settings.h"
#include "runtime_arm.h"
#include "runtime_bus_bridge.h"
#include "touch_input.h"
#include "ui_kit.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace {
namespace host = gbarecomp::host_settings;
namespace feature = craftknight::features;
using host::Key;

constexpr std::uint16_t kA = 1, kB = 2, kStart = 8, kRight = 1 << 4, kLeft = 1 << 5,
                        kUp = 1 << 6, kDown = 1 << 7, kR = 1 << 8, kL = 1 << 9;
constexpr std::uint32_t kList = 0x03003190u, kPage2 = 0x084FCA64u;
constexpr std::uint32_t kSaved = 0x02000180u, kWorking = 0x03000386u;  // BGM, SE, VOICE
constexpr std::uint32_t kMove = 0x020003ECu, kColor = 0x020003CFu, kBright = 0x020003D0u;
constexpr std::uint32_t kCursor = 0x03000372u;
constexpr int kBrightMax = 8;

bool g_enabled = true, g_visible = false, g_closing = false;
bool g_own_art = false;  // the frames on screen were copied from this screen
int g_age = 0, g_tab = 0, g_row = 0, g_column = 0, g_repeat = 0;
std::uint16_t g_before = 0x03FF, g_block = 0;

// Work still to do on the game's own screen.
struct Order {
    int row = -1, count = 0, tries = 0;
    std::uint16_t key = 0;
} g_order;
std::uint16_t g_key = 0;
int g_hold = 0, g_gap = 0;

// Rebinding: the KEYINPUT bit waiting for a new key or button, or -1.
int g_listen_bit = -1, g_listen_column = 0, g_listen_frames = 0;
bool g_wait_release = false;  // the new binding is still held down
int g_reset_confirm_frames = 0;  // timed second confirmation for clearing bindings

// ---- Remembered choices ----------------------------------------------------

std::map<std::string, int> g_saved;
bool g_applied = false;

std::string settings_path() {
    const std::string dir = host::config_dir();
    return (dir.empty() ? std::string(".") : dir) + "/craftknight-settings.ini";
}

void apply(const std::string& name, int value) {
    if (name == "fullscreen") host::set(Key::Fullscreen, value);
    else if (name == "smooth") host::set(Key::LinearFilter, value);
    else if (name == "integer_scale") host::set(Key::IntegerScale, value);
    else if (name == "scanlines") host::set(Key::Scanlines, value);
    else if (name == "show_fps") host::set(Key::FpsReadout, value);
    else if (name == "volume") host::set(Key::Volume, value);
    else if (name == "fast_forward") host::set(Key::FastForwardSpeed, value);
    else if (name == "widescreen") feature::set_widescreen(value != 0);
    else if (name == "mouse_menus") feature::set_mouse_menus(value != 0);
    else if (name == "difficulty") feature::set_difficulty(std::clamp(value, 0, 2));
}

void apply_saved() {
    if (g_applied || !host::available()) return;
    g_applied = true;
    std::ifstream in(settings_path());
    for (std::string line; std::getline(in, line);) {
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string name = line.substr(0, eq);
        g_saved[name] = std::atoi(line.c_str() + eq + 1);
        apply(name, g_saved[name]);
    }
}

void choose(const std::string& name, int value) {
    apply(name, value);
    g_saved[name] = value;
    std::ofstream out(settings_path(), std::ios::trunc);
    for (const auto& [key, v] : g_saved) out << key << '=' << v << '\n';
}

// ---- The rows of each tab --------------------------------------------------

struct Row {
    std::string label, help, value;
    float meter = -1.0f;
    bool arrows = false;
    std::function<void(int)> adjust;      // Left / Right
    std::function<void()> activate;       // A or click
    std::function<void(float)> set_to;    // click on the meter
    int bind_bit = -1;                    // rebindable control
};

void order(int row, std::uint16_t key, int count) {
    g_order = {row, count, 0, key};
}

Row choice(const std::string& label, const std::string& help, const std::vector<std::string>& names,
           int current, std::function<void(int)> pick, bool wrap = true) {
    const int n = static_cast<int>(names.size());
    Row r{label, help, names[std::clamp(current, 0, n - 1)]};
    r.arrows = true;
    r.adjust = [=](int d) {
        int next = current + d;
        next = wrap ? (next + n) % n : std::clamp(next, 0, n - 1);
        if (next != current) pick(next);
    };
    r.activate = [=] { pick((current + 1) % n); };
    return r;
}
Row toggle(const std::string& label, const std::string& help, bool current, const char* name) {
    return choice(label, help, {"Off", "On"}, current, [name](int v) { choose(name, v); });
}

int steps_of(std::uint32_t volume) { return static_cast<int>((volume * 10 + 2048) / 4096); }

std::vector<Row> game_rows() {
    std::vector<Row> rows;
    static const char* kNames[3] = {"Music", "Sound effects", "Voices"};
    static const char* kHelp[3] = {"Volume of the game's music.", "Volume of the sound effects.",
                                   "Volume of the voice clips."};
    for (int i = 0; i < 3; ++i) {
        const int steps = steps_of(bus_read_u16(kSaved + 2 * i));
        Row r{kNames[i], kHelp[i], std::to_string(steps * 10) + "%"};
        r.meter = steps / 10.0f;
        r.adjust = [=](int d) { order(i, d < 0 ? kLeft : kRight, 1); };
        r.set_to = [=](float f) {
            const int want = static_cast<int>(f * 10 + 0.5f);
            if (want != steps) order(i, want < steps ? kLeft : kRight, std::abs(want - steps));
        };
        rows.push_back(r);
    }
    const int move = bus_read_u8(kMove) ? 1 : 0;
    rows.push_back(choice("Movement", "Walk or run by default.", {"Walk", "Run"}, move,
                          [=](int v) { order(3, v < move ? kLeft : kRight, 1); }, false));
    const int color = std::min<int>(bus_read_u8(kColor), 2);
    rows.push_back(choice("Color mode", "Colors tuned for a kind of screen.",
                          {"GBA", "GBA SP", "TV"}, color,
                          [=](int v) { order(4, v < color ? kLeft : kRight, std::abs(v - color)); },
                          false));
    const int bright = std::min<int>(bus_read_u8(kBright), kBrightMax);
    Row b{"Brightness", "Make the picture lighter.", std::to_string(bright)};
    b.meter = bright / static_cast<float>(kBrightMax);
    b.adjust = [=](int d) { order(5, d < 0 ? kLeft : kRight, 1); };
    b.set_to = [=](float f) {
        const int want = static_cast<int>(f * kBrightMax + 0.5f);
        if (want != bright) order(5, want < bright ? kLeft : kRight, std::abs(want - bright));
    };
    rows.push_back(b);
    Row d{"Restore game defaults", "Reset the options above to the original values."};
    d.activate = [] { order(6, kA, 1); };
    rows.push_back(d);
    return rows;
}

std::vector<Row> video_rows() {
    std::vector<Row> rows;
    rows.push_back(choice("Display mode", "Play in a window or fill the screen.",
                          {"Window", "Fullscreen"}, host::get(Key::Fullscreen) ? 1 : 0,
                          [](int v) { choose("fullscreen", v); }));
    rows.push_back(choice("Aspect ratio", "Wide shows more of the map while exploring.",
                          {"Original 3:2", "Wide 16:9"}, feature::widescreen(),
                          [](int v) { choose("widescreen", v); }));
    rows.push_back(toggle("Integer scale", "Keep pixel edges sharp. Fullscreen fills the display using nearest-neighbour sampling.",
                          host::get(Key::IntegerScale), "integer_scale"));
    rows.push_back(toggle("Smooth scaling", "Soften the picture. Needs Integer scale off.",
                          host::get(Key::LinearFilter), "smooth"));
    rows.push_back(toggle("Scanlines", "Darken alternate lines like an old screen.",
                          host::get(Key::Scanlines), "scanlines"));
    rows.push_back(toggle("Show FPS", "Show the frame rate.", host::get(Key::FpsReadout), "show_fps"));
    const int volume = host::get(Key::Volume);
    Row v{"Master volume", "Volume of everything the game plays.", std::to_string(volume) + "%"};
    v.meter = volume / 100.0f;
    v.adjust = [=](int d) { choose("volume", std::clamp(volume + d * 10, 0, 100)); };
    v.set_to = [](float f) { choose("volume", static_cast<int>(f * 10 + 0.5f) * 10); };
    rows.push_back(v);
    return rows;
}

struct Button {
    const char* label;
    int bit;
};
constexpr Button kButtons[] = {{"Confirm (A)", 0}, {"Cancel (B)", 1}, {"L button", 9},
                               {"R button", 8}, {"Start", 3}, {"Select", 2}};
constexpr Button kMovementButtons[] = {{"Move up", 6}, {"Move down", 7},
                                       {"Move left", 5}, {"Move right", 4}};
constexpr int kRestoreControlsRow = 8;  // six buttons, fast-forward, mouse menus

std::string pad_name(int bit) {
    if (!host::pad_available()) return "-";
    const std::string s = host::pad_binding(bit);
    static const std::map<std::string, std::string> kPretty = {
        {"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"}, {"back", "Back"}, {"start", "Start"},
        {"guide", "Guide"}, {"leftshoulder", "LB"}, {"rightshoulder", "RB"},
        {"lefttrigger+", "LT"}, {"righttrigger+", "RT"}, {"leftstick", "LS"}, {"rightstick", "RS"}};
    const auto found = kPretty.find(s);
    return found != kPretty.end() ? found->second : s.empty() ? "-" : s;
}

std::vector<Row> binding_rows(const Button* buttons, int count) {
    std::vector<Row> rows;
    for (int i = 0; i < count; ++i) {
        const Button& b = buttons[i];
        Row r{b.label, std::string("Change the key or button for ") + b.label + "."};
        r.bind_bit = b.bit;
        const int bit = b.bit;
        r.adjust = [](int d) { g_column = d < 0 ? 0 : 1; };
        r.activate = [bit] {
            if (g_column == 1 && !host::pad_available()) return;
            g_listen_bit = bit;
            g_listen_column = g_column;
            g_listen_frames = 360;
        };
        rows.push_back(r);
    }
    return rows;
}

std::vector<Row> control_rows() {
    std::vector<Row> rows = binding_rows(kButtons, static_cast<int>(sizeof(kButtons) / sizeof(kButtons[0])));
    const int speed = std::clamp(host::get(Key::FastForwardSpeed), 2, 10);
    Row f{"Fast forward speed", "Speed while the fast forward key is held.",
          std::to_string(speed) + "x"};
    f.arrows = true;
    f.adjust = [=](int d) { choose("fast_forward", std::clamp(speed + d, 2, 10)); };
    f.activate = [=] { choose("fast_forward", speed >= 10 ? 2 : speed + 1); };
    rows.push_back(f);
    rows.push_back(toggle("Mouse in menus", "Use the mouse in the game's own menus and dialogue.",
                          feature::mouse_menus(), "mouse_menus"));
    Row d{"Restore default controls",
          g_reset_confirm_frames > 0 ? "Press Select again within 3 seconds to confirm."
                                     : "Reset all keyboard and gamepad bindings.",
          g_reset_confirm_frames > 0 ? "Confirm" : "Reset"};
    d.arrows = true;
    d.adjust = [](int) { g_reset_confirm_frames = 0; };  // Left / Right cancels.
    d.activate = [] {
        if (g_reset_confirm_frames > 0) {
            host::reset_bindings();
            g_reset_confirm_frames = 0;
        } else {
            g_reset_confirm_frames = 180;  // Three seconds at 60 Hz.
        }
    };
    rows.push_back(d);
    return rows;
}

std::vector<Row> movement_rows() {
    return binding_rows(kMovementButtons,
                        static_cast<int>(sizeof(kMovementButtons) / sizeof(kMovementButtons[0])));
}

std::vector<Row> play_rows() {
    std::vector<Row> rows;
    rows.push_back(choice("Difficulty", "How tough battles are. Your save file is not changed.",
                          {"Normal", "Hard", "Very Hard"}, feature::difficulty(),
                          [](int v) { choose("difficulty", v); }));
    return rows;
}

constexpr const char* kTabs[5] = {"Game", "Video & Audio", "Controls", "Gameplay", "Movement"};
std::vector<Row> rows_of(int tab) {
    return tab == 0 ? game_rows() : tab == 1 ? video_rows() : tab == 2 ? control_rows() :
           tab == 3 ? play_rows() : movement_rows();
}

// ---- Layout (shared by drawing and the pointer) ----------------------------

constexpr int kRowHeight = 52, kRowX = 48, kRowW = 744;
int row_y(int tab, int row) { return tab == 2 || tab == 4 ? 166 + row * 49 : 134 + row * kRowHeight; }
struct Span {
    int x, w;
};
Span g_tab_span[5];
void place_tabs() {
    int x = 324;
    for (int i = 0; i < 5; ++i) {
        g_tab_span[i] = {x, ui::text_width(kTabs[i], 30) + 40};
        x += g_tab_span[i].w + 10;
    }
}

// ---- Input -----------------------------------------------------------------

bool on_screen() {
    if (bus_read_u8(kList) == 3 || bus_read_u8(kList + 0x0C) != 3 ||
        bus_read_u32(kList + 0x178) != kPage2)
        return false;
    for (int i = 0; i < 3; ++i)
        if (bus_read_u16(kWorking + 2 * i) != bus_read_u16(kSaved + 2 * i)) return false;
    return true;
}

void press(std::uint16_t key) {
    g_key = key;
    g_hold = 2;
    g_gap = 5;
}

// One step of carrying out the pending order on the game's screen.
void steer() {
    if (g_hold || g_gap) return;
    if (g_order.count > 0) {
        const int row = bus_read_u8(kCursor);
        if (++g_order.tries > 40) {
            g_order = {};
        } else if (row != g_order.row) {
            press(row < g_order.row ? kDown : kUp);
        } else {
            press(g_order.key);
            --g_order.count;
        }
    } else if (g_closing) {
        press(kB);
        g_gap = 30;
    }
}

void listen() {
    const ui::Input& in = ui::input();
    const bool cancel = in.right || in.key == SDL_SCANCODE_BACKSPACE ||
                        in.key == SDL_SCANCODE_ESCAPE || --g_listen_frames <= 0;
    if (cancel) {
        g_listen_bit = -1;
        return;
    }
    if (g_listen_column == 0) {
        // F keys and Tab belong to the engine's own shortcuts.
        if (!in.key || in.key == SDL_SCANCODE_TAB ||
            (in.key >= SDL_SCANCODE_F1 && in.key <= SDL_SCANCODE_F12))
            return;
        const int old = host::key_binding(g_listen_bit);
        for (int bit = 0; bit < 10; ++bit)
            if (bit != g_listen_bit && host::key_binding(bit) == in.key) host::bind_key(bit, old);
        host::bind_key(g_listen_bit, in.key);
    } else {
        if (in.button >= 0) host::bind_pad_button(g_listen_bit, in.button);
        else if (in.axis >= SDL_CONTROLLER_AXIS_LEFTX && in.axis < SDL_CONTROLLER_AXIS_MAX)
            host::bind_pad_axis(g_listen_bit, in.axis, in.axis_direction);
        else return;
    }
    g_listen_bit = -1;
    g_wait_release = true;
}

void navigate(std::uint16_t held, std::uint16_t down) {
    const ui::Input& in = ui::input();
    if (held & (kUp | kDown | kLeft | kRight)) {
        ++g_repeat;
        if (g_repeat > 24 && g_repeat % 7 == 0) down |= held & (kUp | kDown | kLeft | kRight);
    } else {
        g_repeat = 0;
    }

    place_tabs();
    int tab = g_tab + in.tab;
    if (down & kL) --tab;
    if (down & kR) ++tab;
    int x = 0, y = 0;
    const bool pointed = ui::pointer(x, y);
    if (in.left && pointed && y >= 22 && y < 72)
        for (int i = 0; i < 5; ++i)
            if (x >= g_tab_span[i].x && x < g_tab_span[i].x + g_tab_span[i].w) tab = i;
    tab = (tab + 5) % 5;
    if (tab != g_tab) {
        g_reset_confirm_frames = 0;
        g_tab = tab;
        g_row = 0;
        return;
    }

    if ((down & (kB | kStart)) || in.right) {
        g_reset_confirm_frames = 0;
        g_closing = true;
        return;
    }
    const std::vector<Row> rows = rows_of(g_tab);
    const int n = static_cast<int>(rows.size());
    g_row = std::clamp(g_row, 0, n - 1);
    if (down & kUp) g_row = (g_row + n - 1) % n;
    if (down & kDown) g_row = (g_row + 1) % n;

    int hovered = -1;
    if (pointed && x >= kRowX && x < kRowX + kRowW)
        for (int i = 0; i < n; ++i)
            if (y >= row_y(g_tab, i) - kRowHeight / 2 && y < row_y(g_tab, i) + kRowHeight / 2)
                hovered = i;
    if (hovered >= 0 && (in.moved || in.left)) {
        g_row = hovered;
        if (rows[hovered].bind_bit >= 0) g_column = x >= 610 ? 1 : 0;
    }
    if (g_reset_confirm_frames > 0 &&
        (g_tab != 2 || g_row != kRestoreControlsRow))
        g_reset_confirm_frames = 0;

    // While the game is still applying a change, wait for the new value.
    if (g_order.count > 0) return;
    const Row& r = rows[g_row];
    if (in.wheel && hovered >= 0) {
        // Wheel input follows the focused row: sliders change value, while
        // ordinary options move focus just like Up/Down. Bound trackpad bursts.
        const int wheel_delta = std::clamp(in.wheel, -12, 12);
        const int wheel_steps = wheel_delta > 0 ? wheel_delta : -wheel_delta;
        const int wheel_direction = wheel_delta > 0 ? 1 : -1;
        if (r.meter >= 0 && r.adjust) {
            r.adjust(wheel_direction);  // One change per wheel event; callbacks use a row snapshot.
        } else {
            const int row_direction = -wheel_direction;
            for (int step = 0; step < wheel_steps; ++step)
                g_row = (g_row + n + row_direction) % n;
            g_reset_confirm_frames = 0;
        }
        return;
    }
    if (down & kLeft) {
        if (r.adjust) r.adjust(-1);
    } else if (down & kRight) {
        if (r.adjust) r.adjust(1);
    } else if (down & kA) {
        if (r.activate) r.activate();
    } else if (in.left && hovered >= 0) {
        if (r.meter >= 0 && x >= 440 && x < 690 && r.set_to)
            r.set_to(std::clamp((x - 460) / 210.0f, 0.0f, 1.0f));
        else if (r.arrows && x >= 470 && x < 560) r.adjust(-1);
        else if (r.activate) r.activate();
    }
}

std::uint16_t input() {
    gba::GbaBus* bus = gbarecomp::active_bus();
    if (!bus) return 0x03FF;
    apply_saved();
    const std::uint16_t now = bus->io().host_keyinput() & 0x03FF;
    const std::uint16_t held = static_cast<std::uint16_t>(~now & 0x03FF);
    const std::uint16_t down = static_cast<std::uint16_t>(g_before & ~now);
    g_before = now;

    const bool was = g_visible;
    g_visible = g_enabled && on_screen();
    if (!g_visible) {
        g_closing = false;
        g_order = {};
        g_listen_bit = -1;
        g_wait_release = false;
        g_reset_confirm_frames = 0;
        g_age = 0;
    } else {
        if (g_reset_confirm_frames > 0) --g_reset_confirm_frames;
        if (!was) {
            g_row = g_column = 0;
            g_tab = 0;
        }
        ++g_age;
        g_block = 0x03FF;
        if (g_listen_bit >= 0) listen();
        else if (g_wait_release) g_wait_release = held != 0;
        else if (!g_closing && g_age > 2) navigate(held, down);
        if (g_age > 30) steer();  // let the game's screen finish opening
    }

    if (!g_visible) g_block = static_cast<std::uint16_t>(g_block & held);
    if (g_block && !craftknight::command_menu_visible()) bus->io().set_blocked_keyinput(g_block);
    else if (was && !craftknight::command_menu_visible()) bus->io().set_blocked_keyinput(0);

    std::uint16_t keys = 0x03FF;
    if (g_hold) {
        --g_hold;
        keys = static_cast<std::uint16_t>(keys & ~g_key);
    } else if (g_gap) {
        --g_gap;
    }
    return keys;
}

// ---- Drawing ---------------------------------------------------------------

void compose() {
    using ui::Align;
    place_tabs();
    ui::background();
    ui::title(40, 46, "OPTIONS");

    ui::badge(g_tab_span[0].x - 92, 47, "Q / LB");
    for (int i = 0; i < 5; ++i) {
        const Span& s = g_tab_span[i];
        ui::framed(s.x, 22, s.w, 50, i == g_tab ? ui::kCream : ui::kGold, ui::kEdge);
        ui::text(s.x + s.w / 2, 47, 30, kTabs[i], i == g_tab ? ui::kRed : ui::kInk, Align::Center);
    }
    ui::badge(g_tab_span[4].x + g_tab_span[4].w + 12, 47, "E / RB");

    ui::panel(30, 90, 780, 516);
    ui::panel(834, 90, 404, 516);
    ui::panel(30, 626, 1208, 68);

    const std::vector<Row> rows = rows_of(g_tab);
    const int n = static_cast<int>(rows.size());
    const int selected = std::clamp(g_row, 0, n - 1);
    if (g_tab == 2 || g_tab == 4) {
        ui::text(112, 126, 30, "Action", ui::kRed);
        ui::text(450, 126, 30, "Keyboard", ui::kRed);
        ui::text(630, 126, 30, "Gamepad", ui::kRed);
    }
    for (int i = 0; i < n; ++i) {
        const Row& r = rows[i];
        const int y = row_y(g_tab, i);
        const bool chosen = i == selected;
        if (chosen) ui::box(kRowX, y - 24, kRowW, 48, 10, 0x99FFF6D6u);
        ui::text(112, y, 34, r.label, chosen ? ui::kRed : ui::kInk, Align::Left, true);
        if (r.bind_bit >= 0) {
            for (int column = 0; column < 2; ++column) {
                const int x = column ? 630 : 450;
                const bool cell = chosen && column == g_column;
                const bool waiting = g_listen_bit == r.bind_bit && g_listen_column == column;
                if (cell) ui::framed(x - 14, y - 21, 158, 42, ui::kLight, ui::kRim);
                ui::text(x, y, 30,
                         waiting ? "Press..." : column ? pad_name(r.bind_bit) : ui::key_name(r.bind_bit),
                         waiting ? ui::kRed : ui::kInk);
            }
        } else if (r.meter >= 0) {
            ui::meter(460, y - 10, 210, 20, r.meter, 0xFF08C800u);
            ui::text(768, y, 34, r.value, ui::kInk, Align::Right);
        } else if (r.arrows) {
            ui::arrow(500, y, -1, ui::kFaint);
            ui::text(626, y, 32, r.value, ui::kInk, Align::Center);
            ui::arrow(734, y, 1, ui::kFaint);
        }
    }
    ui::hammer(52, row_y(g_tab, selected));

    const auto heading = [](const char* s) { ui::text(862, 130, 38, s, ui::kRed); };
    const auto words = [](int y, const std::string& s) {
        return ui::paragraph(862, y, 350, 29, 34, s, ui::kInk);
    };
    if (g_tab == 0) {
        heading("In the game");
        // The two movement styles, straight from the game's screen.
        ui::cutout(66, 56, 76, 32, 884, 170, 4, {});
        ui::text(960, 318, 28, "Walk", ui::kInk, Align::Center);
        ui::text(1112, 318, 28, "Run", ui::kInk, Align::Center);
        words(364, "These are the original game's options. They are kept in your save data, "
                   "as before.");
    } else if (g_tab == 1) {
        heading("Picture");
        words(178, "Changes apply at once and are remembered on this computer.");
        words(274, "Wide 16:9 applies to exploration. Battles and menus keep black bars.");
    } else if (g_tab == 2) {
        heading("Rebinding");
        words(178, "Select a cell, then press the new key or gamepad button.");
        words(274, "Right click or Backspace cancels.");
        words(360, "Use the Movement tab to remap the four directions.");
        words(456, host::pad_available() ? "Gamepad connected." : "No gamepad connected.");
    } else if (g_tab == 4) {
        heading("Directional input");
        words(178, "Remap Up, Down, Left and Right for keyboard and gamepad.");
        words(274, "For analog sticks, move the stick in the direction requested.");
        words(390, host::pad_available() ? "Gamepad connected." : "No gamepad connected.");
    } else {
        static const char* kLevel[3] = {"Normal", "Hard", "Very Hard"};
        static const int kTaken[3] = {100, 150, 200}, kDealt[3] = {100, 75, 60};
        heading("Damage");
        ui::text(862, 184, 26, "Level", ui::kRed);
        ui::text(1108, 184, 26, "Taken", ui::kRed, Align::Right);
        ui::text(1208, 184, 26, "Dealt", ui::kRed, Align::Right);
        for (int i = 0; i < 3; ++i) {
            const int y = 228 + i * 44;
            if (i == feature::difficulty()) ui::box(854, y - 20, 364, 40, 8, 0x99FFF6D6u);
            ui::text(862, y, 30, kLevel[i], ui::kInk);
            ui::text(1108, y, 30, std::to_string(kTaken[i]) + "%", ui::kInk, Align::Right);
            ui::text(1208, y, 30, std::to_string(kDealt[i]) + "%", ui::kInk, Align::Right);
        }
    }

    ui::text(56, 660, 30, rows[selected].help, ui::kInk);
    const int left = ui::hint(1216, 660, ui::key_name(1) + " / Right click", "Back");
    ui::hint(left - 22, 660, ui::key_name(0) + " / Click", "Select");
}

void draw(gbarecomp::HostOverlay* overlay) {
    apply_saved();
    if (!g_visible) {
        craftknight::draw_command_menu(overlay);
        if (!craftknight::command_menu_visible()) ui::hidden();
        return;
    }
    // Frames and parchment stay the ones copied on the COMMAND screen. Take
    // them from this screen only if it was reached without passing there.
    if (ui::capture_frame(overlay) && g_age > 40 && !g_closing && on_screen()) {
        if (!ui::has_art() || g_own_art) {
            ui::capture_art({100, 1, 100, 8, 200, 30, 32, 100, 4, 12, 236, 156, 200, 100});
            g_own_art = true;
        }
        ui::find_hammer(16, 52);
    }
    compose();
    ui::present(overlay);
}

std::uint16_t (*g_previous)(const gbarecomp::TouchFrameInfo*) = nullptr;
std::uint16_t chained(const gbarecomp::TouchFrameInfo* info) {
    const std::uint16_t other = g_previous ? g_previous(info) : 0x03FF;
    const std::uint16_t mine = input();
    ui::clear_input();
    return g_visible ? mine : static_cast<std::uint16_t>(mine & other);
}
}  // namespace

namespace craftknight {
bool settings_menu_visible() { return g_visible; }
void configure_settings_menu(gbarecomp::RunOptions& opts) {
    g_enabled = true;
    ui::watch_input();
    g_previous = opts.input_frame;
    opts.input_frame = chained;
    opts.host_overlay = draw;
}
}  // namespace craftknight
