// PC version of the field COMMAND menu.
//
// The game's own menu keeps running underneath and is driven only through the
// buttons it already understands; guest memory is read, never written. Frames,
// parchment, ground, status block and hammer cursor are copied from the running
// game (see ui/ui_kit.h); nothing extracted is stored in this project.
//
// Command lists use record 0 at 0x03003190 (see mouse_menu.cpp); +0x178 points
// to the page's label table, which identifies the two COMMAND pages. Disabled
// labels are drawn with BG palette bank 1.
#include "command_menu.h"
#include "community_mods_menu.h"

#include "port_features.h"
#include "gba_bus.h"
#include "gba_io.h"
#include "host_overlay.h"
#include "runtime_arm.h"
#include "runtime_bus_bridge.h"
#include "touch_input.h"
#include "ui_kit.h"

#include <algorithm>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
constexpr std::uint16_t kA = 1, kB = 2, kStart = 8, kUp = 1 << 6, kDown = 1 << 7;
constexpr std::uint32_t kList = 0x03003190u, kPage1 = 0x084FCA44u, kPage2 = 0x084FCA64u;
constexpr std::uint32_t kCharacter = 0x02001000u, kMoney = 0x02001524u, kPlace = 0x02001528u;

struct Entry {
    const char* label;
    int page, row, y;  // y: centre on the canvas
    const char* help;
};
constexpr int kEntries = 11;
constexpr Entry kMenu[kEntries] = {
    {"Equipment", 1, 0, 150, "Change your gear."},
    {"Weapon", 1, 4, 187, "Choose and check your weapons."},
    {"Magic", 1, 3, 224, "Use magic."},
    {"Support", 1, 1, 261, "Manage your support partner."},
    {"Item", 1, 2, 334, "Use the items in your bag."},
    {"Quest Items", 2, 0, 371, "Look at the important items you carry."},
    {"Techniques", 2, 1, 408, "Review the techniques you know."},
    {"Bestiary", 2, 2, 445, "Records of the enemies you have met."},
    {"Status", 1, 5, 514, "View your name, battle attributes, experience and money."},
    {"Options", 2, 3, 550, "Game, video, controls and difficulty settings."},
    {"Community Mods", 0, -1, 586, "Manage optional mods created by the community."},
};

bool g_visible = false;
bool g_status_visible = false;
int g_selected = 0;
bool g_disabled[2][7] = {};

enum class Pending { None, Select, Close };
Pending g_pending = Pending::None;
std::uint16_t g_key = 0;
int g_hold = 0, g_gap = 0, g_patience = 0, g_unseen = 0;
std::uint16_t g_host_before = 0x03FF;
std::uint16_t g_block = 0;

int current_page() {
    if (bus_read_u8(kList) != 3) return 0;
    const std::uint32_t table = bus_read_u32(kList + 0x178);
    return table == kPage1 ? 1 : table == kPage2 ? 2 : 0;
}

int hovered_entry() {
    int x = 0, y = 0;
    if (!ui::pointer(x, y)) return -1;
    for (int i = 0; i < kEntries; ++i)
        if (x >= 48 && x < 442 && y >= kMenu[i].y - 18 && y < kMenu[i].y + 19) return i;
    return -1;
}

void press(std::uint16_t key, int gap) {
    g_key = key;
    g_hold = 2;
    g_gap = gap;
}

bool disabled(int entry) {
    if (kMenu[entry].page == 0) return false;  // PC-only entry; no guest menu row.
    return g_disabled[kMenu[entry].page - 1][kMenu[entry].row];
}

void read_disabled(int page) {
    const std::uint32_t screen = 0x06000000u + ((bus_read_u16(0x0400000Cu) >> 8) & 31u) * 0x800u;
    const int rows = std::min<int>(bus_read_u8(kList + 7), 7);
    for (int row = 0; row < rows; ++row)
        g_disabled[page - 1][row] = (bus_read_u16(screen + 2u * ((3 + 2 * row) * 32 + 3)) >> 12) == 1;
}

// One step of driving the game's own menu toward the pending action.
void steer(int page) {
    if (g_pending == Pending::None || !page || g_gap || g_hold) return;
    if (g_pending == Pending::Close) {
        press(kB, 12);
        if (page == 1) g_pending = Pending::None;  // page 2 needs a second press
        return;
    }
    const Entry& target = kMenu[g_selected];
    const int row = bus_read_u8(kList + 0x0C);
    if (page != target.page) {
        if (page == 2) press(kB, 12);
        else if (row != 6) press(row < 6 ? kDown : kUp, 3);
        else press(kA, 12);  // the arrow row opens page 2
    } else if (row != target.row) {
        press(row < target.row ? kDown : kUp, 3);
    } else {
        press(kA, 12);
        g_pending = Pending::None;
    }
}

std::uint16_t input(const gbarecomp::TouchFrameInfo*) {
    gba::GbaBus* bus = gbarecomp::active_bus();
    if (!bus) return 0x03FF;
    const std::uint16_t host = bus->io().host_keyinput() & 0x03FF;
    const std::uint16_t down = static_cast<std::uint16_t>(g_host_before & ~host);  // new presses
    g_host_before = host;

    const int page = current_page();
    if (page) {
        g_unseen = 0;
        read_disabled(page);
    } else if (g_unseen < 1000) {
        ++g_unseen;
    }
    // Stay up across the few frames in which the game swaps pages.
    g_visible = page || (g_pending != Pending::None && g_unseen < 40);

    if (!g_visible) {
        g_pending = Pending::None;
        g_status_visible = false;
        // Keys still held from the menu stay hidden until released.
        g_block = static_cast<std::uint16_t>(g_block & ~host);
        bus->io().set_blocked_keyinput(g_block);
    } else {
        g_block = 0x03FF;
        bus->io().set_blocked_keyinput(g_block);
        const ui::Input& mouse = ui::input();
        if (g_status_visible) {
            int pointer_x = 0, pointer_y = 0;
            const bool pointed = ui::pointer(pointer_x, pointer_y);
            const bool footer_click = mouse.left && pointed && pointer_y >= 626;
            if ((down & (kB | kStart)) || mouse.right || footer_click)
                g_status_visible = false;
        } else if (g_pending == Pending::None) {
            const int hovered = hovered_entry();
            if (down & kUp) g_selected = (g_selected + kEntries - 1) % kEntries;
            if (down & kDown) g_selected = (g_selected + 1) % kEntries;
            if (mouse.moved && hovered >= 0) g_selected = hovered;
            bool choose = (down & kA) != 0;
            if (mouse.left && hovered >= 0) {
                g_selected = hovered;
                choose = true;
            }
            if ((down & (kB | kStart)) || mouse.right) {
                g_pending = Pending::Close;
                g_patience = 240;
            } else if (choose && !disabled(g_selected)) {
                if (kMenu[g_selected].page == 0) {
                    craftknight::open_community_mods_menu();
                    g_pending = Pending::None;
                } else if (g_selected == 8) {
                    // This PC profile page uses only the character fields
                    // already read by COMMAND; the original game state remains
                    // live underneath and is never written.
                    g_status_visible = true;
                    g_pending = Pending::None;
                } else {
                    g_pending = Pending::Select;
                    g_patience = 240;
                }
            }
        } else if (--g_patience < 0) {
            g_pending = Pending::None;
        }
        if (!g_status_visible) steer(page);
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

// ---- Drawing ---------------------------------------------------------------

// A character of the game's Shift-JIS strings, in ASCII.
char ascii(int c) {
    if (c >= 0x824F && c <= 0x8258) return static_cast<char>('0' + c - 0x824F);
    if (c >= 0x8260 && c <= 0x8279) return static_cast<char>('A' + c - 0x8260);
    if (c >= 0x8281 && c <= 0x829A) return static_cast<char>('a' + c - 0x8281);
    switch (c) {
        case 0x8166: return '\'';
        case 0x8143: return ',';
        case 0x8144: return '.';
        case 0x8146: return ':';
        case 0x8148: return '?';
        case 0x8149: return '!';
        case 0x815E: return '/';
        case 0x8169: return '(';
        case 0x816A: return ')';
        case 0x817C: return '-';
        case 0x8195: return '&';
        default: return ' ';
    }
}
std::string guest_string(std::uint32_t address, int limit) {
    std::string out;
    for (int i = 0; i < limit; ++i) {
        const int c = (bus_read_u8(address + 2 * i) << 8) | bus_read_u8(address + 2 * i + 1);
        if (c < 0x8100) break;
        out += ascii(c);
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string fit_text(std::string value, int px, int width) {
    const std::string original = value;
    while (!value.empty() && ui::text_width(value, px) > width) value.pop_back();
    if (value.size() != original.size() && ui::text_width("...", px) <= width)
        value += "...";
    return value;
}

void compose() {
    using ui::Align;
    ui::background();
    ui::title(40, 46, "COMMAND");

    const std::string money = std::to_string(bus_read_u32(kMoney)) + " b";
    ui::framed(1042, 24, 196, 48, ui::kCream, ui::kEdge);
    ui::text(1062, 48, 30, "Money", ui::kRed);
    ui::text(1218, 48, 30, money, ui::kInk, Align::Right);
    const std::string place = guest_string(kPlace, 40);
    const int place_w = std::max(200, ui::text_width(place, 30) + 40);
    ui::framed(1022 - place_w, 24, place_w, 48, ui::kCream, ui::kEdge);
    ui::text(1022 - place_w / 2, 48, 30, place, ui::kInk, Align::Center);

    ui::panel(30, 90, 430, 516);
    ui::panel(490, 90, 748, 516);
    ui::panel(30, 626, 1208, 68);

    const auto header = [](int y, const char* name) {
        ui::text(52, y, 26, name, ui::kRed);
        ui::fill(64 + ui::text_width(name, 26), y, 374 - ui::text_width(name, 26), 3, ui::kGold);
    };
    header(118, "Battle gear");
    header(300, "Bag & records");
    header(484, "System");

    for (int i = 0; i < kEntries; ++i) {
        const Entry& e = kMenu[i];
        const bool chosen = i == g_selected;
        if (chosen) ui::framed(48, e.y - 19, 392, 38, ui::kLight, ui::kRim);
        ui::text(112, e.y, 34, e.label, disabled(i) ? ui::kFaint : chosen ? ui::kRed : ui::kInk,
                 Align::Left, !disabled(i));
    }
    ui::hammer(52, kMenu[g_selected].y);

    // Level, class, HP and the three weapons exactly as the game draws them.
    // The paper background colors do not change while the COMMAND art is
    // active. Cache this tiny palette instead of rebuilding a hash set on
    // every emulated frame.
    static const std::unordered_set<std::uint32_t> paper = [] {
        std::unordered_set<std::uint32_t> colors;
        colors.reserve(64);
        for (int x = 98; x < 116; ++x)
            for (int y = 24; y < 120; ++y) colors.insert(ui::game(x, y));
        return colors;
    }();
    ui::text(524, 132, 46, guest_string(kCharacter + 4, 10), ui::kInk, Align::Left, true);
    ui::cutout(122, 16, 112, 86, 514, 162, 4, paper);

    const auto stat = [](int y, const char* label, std::uint32_t value) {
        ui::framed(984, y, 228, 68, ui::kCream, ui::kGold);
        ui::text(1006, y + 34, 32, label, ui::kRed);
        ui::text(1190, y + 34, 44, std::to_string(value), ui::kInk, Align::Right);
    };
    stat(172, "ATK", bus_read_u16(kCharacter + 0x22));
    stat(252, "DEF", bus_read_u16(kCharacter + 0x2C));
    stat(332, "AGL", bus_read_u16(kCharacter + 0x36));

    const std::uint32_t exp = bus_read_u32(kCharacter + 0x4C);
    const std::uint32_t next = bus_read_u32(kCharacter + 0x50);
    ui::text(524, 532, 32, "EXP", ui::kRed);
    ui::text(1210, 532, 32, std::to_string(exp) + " / " + std::to_string(next), ui::kInk,
             Align::Right);
    ui::meter(524, 554, 686, 20, next ? static_cast<float>(exp) / next : 0.0f, 0xFF08C800u);

    ui::text(56, 660, 30, kMenu[g_selected].help, ui::kInk);
    const int left = ui::hint(1216, 660, ui::key_name(1) + " / Right click", "Back");
    ui::hint(left - 22, 660, ui::key_name(0) + " / Click", "Select");
}

void compose_status() {
    using ui::Align;
    ui::background();
    ui::title(40, 46, "STATUS");

    ui::framed(1042, 24, 196, 48, ui::kCream, ui::kEdge);
    ui::text(1062, 48, 28, "PROFILE", ui::kRed);

    ui::panel(30, 90, 510, 516);
    ui::panel(560, 90, 678, 516);
    ui::panel(30, 626, 1208, 68);

    ui::text(62, 128, 30, "CHARACTER", ui::kRed);
    static const std::unordered_set<std::uint32_t> paper = [] {
        std::unordered_set<std::uint32_t> colors;
        colors.reserve(64);
        for (int x = 98; x < 116; ++x)
            for (int y = 24; y < 120; ++y) colors.insert(ui::game(x, y));
        return colors;
    }();
    ui::cutout(122, 16, 112, 86, 118, 158, 3, paper);

    const std::string name = guest_string(kCharacter + 4, 10);
    ui::framed(64, 454, 442, 92, ui::kCream, ui::kGold);
    ui::text(88, 482, 25, "Name", ui::kRed);
    ui::text(88, 518, 38, fit_text(name.empty() ? "Unknown" : name, 38, 394),
             ui::kInk, Align::Left, true);

    ui::text(594, 128, 30, "BATTLE ATTRIBUTES", ui::kRed);
    const auto stat = [](int x, const char* label, std::uint32_t value) {
        ui::framed(x, 154, 194, 112, ui::kCream, ui::kGold);
        ui::text(x + 18, 184, 24, label, ui::kRed);
        ui::text(x + 174, 230, 48, std::to_string(value), ui::kInk, Align::Right);
    };
    stat(594, "ATK", bus_read_u16(kCharacter + 0x22));
    stat(804, "DEF", bus_read_u16(kCharacter + 0x2C));
    stat(1014, "AGL", bus_read_u16(kCharacter + 0x36));

    const std::uint32_t exp = bus_read_u32(kCharacter + 0x4C);
    const std::uint32_t next = bus_read_u32(kCharacter + 0x50);
    ui::framed(594, 292, 614, 126, ui::kCream, ui::kGold);
    ui::text(620, 326, 28, "EXPERIENCE", ui::kRed);
    ui::text(1182, 326, 32, std::to_string(exp) + " / " + std::to_string(next),
             ui::kInk, Align::Right);
    ui::meter(620, 356, 562, 22, next ? static_cast<float>(exp) / next : 0.0f,
              0xFF08C800u);

    const std::string place = guest_string(kPlace, 40);
    ui::framed(594, 442, 386, 104, ui::kCream, ui::kGold);
    ui::text(620, 474, 25, "Current area", ui::kRed);
    ui::text(620, 514, 32, fit_text(place.empty() ? "Unknown" : place, 32, 338), ui::kInk);

    ui::framed(994, 442, 214, 104, ui::kCream, ui::kGold);
    ui::text(1018, 474, 25, "Money", ui::kRed);
    ui::text(1184, 514, 28, fit_text(std::to_string(bus_read_u32(kMoney)) + " b", 28, 166),
             ui::kInk, Align::Right);

    ui::text(56, 660, 30, "Live character summary. Original game data is unchanged.", ui::kInk);
    const int left = ui::hint(1216, 660, ui::key_name(1) + " / Right click", "Back");
    ui::hint(left - 22, 660, ui::key_name(0) + " / Click", "Return");
}

void draw(gbarecomp::HostOverlay* overlay) {
    if (!g_visible) return;
    // Refresh the art only while the game is really showing a COMMAND page.
    if (current_page() && ui::capture_frame(overlay)) {
        // Parchment and frame of the location box, ground from the strip under it.
        ui::capture_art({2, 156, 236, 4, 98, 24, 18, 96, 6, 136, 234, 154, 200, 145});
        ui::find_hammer(0, 12);
    }
    if (g_status_visible) compose_status();
    else compose();
    ui::present(overlay);
}

std::uint16_t (*g_previous)(const gbarecomp::TouchFrameInfo*) = nullptr;
std::uint16_t chained(const gbarecomp::TouchFrameInfo* info) {
    const std::uint16_t mine = input(info);
    // While this screen is up it alone handles the pointer.
    const std::uint16_t other = g_previous ? g_previous(info) : 0x03FF;
    return g_visible ? mine : static_cast<std::uint16_t>(mine & other);
}
}  // namespace

namespace craftknight {
bool command_menu_visible() { return g_visible; }
void draw_command_menu(gbarecomp::HostOverlay* overlay) { draw(overlay); }
void configure_command_menu(gbarecomp::RunOptions& opts) {
    ui::watch_input();
    g_previous = opts.input_frame;
    opts.input_frame = chained;
}
}  // namespace craftknight

