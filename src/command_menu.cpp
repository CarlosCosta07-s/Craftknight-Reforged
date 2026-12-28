// PC version of the field COMMAND menu.
//
// The game's own menu keeps running underneath and is driven only through the
// buttons it already understands; guest memory is read, never written. Every
// visual comes from the running game: frames, parchment, title, status block
// and hammer cursor are copied from its picture and sprites, and text uses the
// glyphs in the player's own ROM. Nothing extracted is stored in this project.
//
// Command lists use record 0 at 0x03003190 (see mouse_menu.cpp); +0x178 points
// to the page's label table, which identifies the two COMMAND pages. Disabled
// labels are drawn with BG palette bank 1.
#include "command_menu.h"

#include "gba_bus.h"
#include "gba_io.h"
#include "host_overlay.h"
#include "mod_runtime.h"
#include "runtime_arm.h"
#include "runtime_bus_bridge.h"
#include "touch_input.h"

#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
constexpr const char* kPlugin = "craftknight.command-menu";
constexpr std::uint16_t kA = 1, kB = 2, kStart = 8, kUp = 1 << 6, kDown = 1 << 7;
constexpr std::uint32_t kList = 0x03003190u, kPage1 = 0x084FCA44u, kPage2 = 0x084FCA64u;
constexpr std::uint32_t kCharacter = 0x02001000u, kMoney = 0x02001524u, kPlace = 0x02001528u;
constexpr std::uint32_t kGlyphA = 0x08945550u;  // 'A'; 12 rows of 2 bytes, 1bpp
constexpr int kWidth = 320, kHeight = 180;

struct Entry {
    const char* label;
    int page, row, y;
};
constexpr int kEntries = 10;
constexpr Entry kMenu[kEntries] = {
    {"Equipment", 1, 0, 29},   {"Weapon", 1, 4, 40},      {"Magic", 1, 3, 51},
    {"Support", 1, 1, 62},     {"Item", 1, 2, 83},        {"Quest Items", 2, 0, 94},
    {"Techniques", 2, 1, 105}, {"Bestiary", 2, 2, 116},   {"Status", 1, 5, 137},
    {"Options", 2, 3, 148},
};

bool g_enabled = false;
bool g_visible = false;
int g_selected = 0;
bool g_disabled[2][7] = {};

enum class Pending { None, Select, Close };
Pending g_pending = Pending::None;
std::uint16_t g_key = 0;
int g_hold = 0, g_gap = 0, g_patience = 0, g_unseen = 0;
std::uint16_t g_host_before = 0x03FF;
std::uint16_t g_block = 0;

struct Mouse {
    int x = 0, y = 0;
    bool moved = false, left = false, right = false;
} g_mouse;
gbarecomp::PresentationLayout g_screen{};  // where the canvas was last drawn
int g_drawable_w = 0, g_drawable_h = 0;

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
    }
    return 1;
}

int current_page() {
    if (bus_read_u8(kList) != 3) return 0;
    const std::uint32_t table = bus_read_u32(kList + 0x178);
    return table == kPage1 ? 1 : table == kPage2 ? 2 : 0;
}

int hovered_entry() {
    SDL_Window* window = SDL_GetMouseFocus();
    int w = 0, h = 0;
    if (window) SDL_GetWindowSize(window, &w, &h);
    if (w <= 0 || h <= 0 || g_screen.width <= 0 || g_screen.height <= 0) return -1;
    const float dx = g_mouse.x * static_cast<float>(g_drawable_w) / w - g_screen.x;
    const float dy = g_mouse.y * static_cast<float>(g_drawable_h) / h - g_screen.y;
    const int x = static_cast<int>(dx * kWidth / g_screen.width);
    const int y = static_cast<int>(dy * kHeight / g_screen.height);
    for (int i = 0; i < kEntries; ++i)
        if (x >= 8 && x < 116 && y >= kMenu[i].y && y < kMenu[i].y + 11) return i;
    return -1;
}

void press(std::uint16_t key, int gap) {
    g_key = key;
    g_hold = 2;
    g_gap = gap;
}

bool disabled(int entry) { return g_disabled[kMenu[entry].page - 1][kMenu[entry].row]; }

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

    const int page = g_enabled ? current_page() : 0;
    if (page) {
        g_unseen = 0;
        read_disabled(page);
    } else if (g_unseen < 1000) {
        ++g_unseen;
    }
    // Stay up across the few frames in which the game swaps pages.
    g_visible = g_enabled && (page || (g_pending != Pending::None && g_unseen < 40));

    if (!g_visible) {
        g_pending = Pending::None;
        g_mouse.moved = g_mouse.left = g_mouse.right = false;
        // Keys still held from the menu stay hidden until released.
        g_block = static_cast<std::uint16_t>(g_block & ~host);
        bus->io().set_blocked_keyinput(g_block);
    } else {
        g_block = 0x03FF;
        bus->io().set_blocked_keyinput(g_block);
        const int hovered = hovered_entry();
        if (g_pending == Pending::None) {
            if (down & kUp) g_selected = (g_selected + kEntries - 1) % kEntries;
            if (down & kDown) g_selected = (g_selected + 1) % kEntries;
            if (g_mouse.moved && hovered >= 0) g_selected = hovered;
            bool choose = (down & kA) != 0;
            if (g_mouse.left && hovered >= 0) {
                g_selected = hovered;
                choose = true;
            }
            if ((down & (kB | kStart)) || g_mouse.right) {
                g_pending = Pending::Close;
                g_patience = 240;
            } else if (choose && !disabled(g_selected)) {
                g_pending = Pending::Select;
                g_patience = 240;
            }
        } else if (--g_patience < 0) {
            g_pending = Pending::None;
        }
        g_mouse.moved = g_mouse.left = g_mouse.right = false;
        steer(page);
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

constexpr std::uint32_t kInk = 0xFF5A3908u, kShade = 0xFFBD9C6Bu, kRed = 0xFFA32B12u;
constexpr std::uint32_t kFaint = 0xFFAD8C5Au, kLight = 0xFFFFF3C8u, kRim = 0xFFC69C4Au;

std::vector<std::uint32_t> g_canvas(kWidth * kHeight);
std::vector<std::uint32_t> g_game(240 * 160);
std::uint32_t g_hammer[16 * 16];
bool g_have_hammer = false;

void put(int x, int y, std::uint32_t c) {
    if (x >= 0 && y >= 0 && x < kWidth && y < kHeight) g_canvas[y * kWidth + x] = c;
}
std::uint32_t game(int x, int y) { return g_game[y * 240 + x]; }

void rect(int x, int y, int w, int h, std::uint32_t c) {
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) put(x + i, y + j, c);
}

// Parchment from a text-free column of the left panel, mirrored to tile.
void parchment(int x, int y, int w, int h) {
    for (int j = 0; j < h; ++j) {
        for (int i = 0; i < w; ++i) {
            int u = i % 36, v = j % 192;
            if (u >= 18) u = 35 - u;
            if (v >= 96) v = 191 - v;
            put(x + i, y + j, game(98 + u, 24 + v));
        }
    }
}

// The frame of the game's location box, stretched as a nine-patch.
void panel(int x, int y, int w, int h) {
    constexpr int c = 6, left = 6, right = 234, top = 136, bottom = 154;
    parchment(x + c, y + c, w - 2 * c, h - 2 * c);
    for (int j = 0; j < c; ++j) {
        for (int i = 0; i < c; ++i) {
            put(x + i, y + j, game(left + i, top + j));
            put(x + w - c + i, y + j, game(right - c + i, top + j));
            put(x + i, y + h - c + j, game(left + i, bottom - c + j));
            put(x + w - c + i, y + h - c + j, game(right - c + i, bottom - c + j));
        }
        for (int i = c; i < w - c; ++i) {
            put(x + i, y + j, game(200, top + j));
            put(x + i, y + h - c + j, game(200, bottom - c + j));
        }
    }
    for (int j = c; j < h - c; ++j)
        for (int i = 0; i < c; ++i) {
            put(x + i, y + j, game(left + i, 145));
            put(x + w - c + i, y + j, game(right - c + i, 145));
        }
}

// Copies a region of the game picture, leaving out the background behind it.
void cutout(int sx, int sy, int w, int h, int dx, int dy,
            const std::unordered_set<std::uint32_t>& behind) {
    std::vector<char> gone(w * h, 0);
    std::vector<int> todo;
    for (int i = 0; i < w; ++i) { todo.push_back(i); todo.push_back((h - 1) * w + i); }
    for (int j = 0; j < h; ++j) { todo.push_back(j * w); todo.push_back(j * w + w - 1); }
    while (!todo.empty()) {
        const int p = todo.back();
        todo.pop_back();
        if (gone[p] || !behind.count(game(sx + p % w, sy + p / w))) continue;
        gone[p] = 1;
        if (p % w > 0) todo.push_back(p - 1);
        if (p % w < w - 1) todo.push_back(p + 1);
        if (p >= w) todo.push_back(p - w);
        if (p < w * (h - 1)) todo.push_back(p + w);
    }
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            if (!gone[j * w + i]) put(dx + i, dy + j, game(sx + i, sy + j));
}

// The cursor is a sprite near the left edge; decode it with its transparency.
void find_hammer() {
    static constexpr int kSize[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                           {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                           {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
    const bool linear = (bus_read_u16(0x04000000u) & 0x40) != 0;
    for (std::uint32_t o = 0x07000000u; o < 0x07000400u; o += 8) {
        const std::uint16_t a0 = bus_read_u16(o), a1 = bus_read_u16(o + 2), a2 = bus_read_u16(o + 4);
        const int shape = a0 >> 14, x = a1 & 511, y = a0 & 255;
        if ((a0 & 0x2300) || shape == 3 || x > 12 || y < 16 || y > 128) continue;
        const int w = kSize[shape][a1 >> 14][0], h = kSize[shape][a1 >> 14][1];
        if (w > 16 || h > 16) continue;
        std::fill(std::begin(g_hammer), std::end(g_hammer), 0u);
        for (int j = 0; j < h; ++j) {
            for (int i = 0; i < w; ++i) {
                const int tile = (a2 & 1023) + (j / 8) * (linear ? w / 8 : 32) + i / 8;
                const std::uint8_t byte =
                    bus_read_u8(0x06010000u + tile * 32u + (j % 8) * 4 + (i % 8) / 2);
                const int index = (i & 1) ? byte >> 4 : byte & 15;
                if (!index) continue;
                const std::uint16_t c =
                    bus_read_u16(0x05000200u + ((a2 >> 12) * 16 + index) * 2u);
                const std::uint32_t r = (c & 31) * 255 / 31, g = ((c >> 5) & 31) * 255 / 31,
                                    b = ((c >> 10) & 31) * 255 / 31;
                const int u = (a1 & 0x1000) ? w - 1 - i : i;
                g_hammer[j * 16 + u] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
        g_have_hammer = true;
        return;
    }
}

// Glyph number in the game's font for a Shift-JIS code, or -1000 for a space.
int glyph(int sjis) {
    if (sjis >= 0x824F && sjis <= 0x8258) return -10 + sjis - 0x824F;
    if (sjis >= 0x8260 && sjis <= 0x8279) return sjis - 0x8260;
    if (sjis >= 0x8281 && sjis <= 0x829A) return 26 + sjis - 0x8281;
    switch (sjis) {
        case 0x8166: return -64;  // apostrophe
        case 0x8143: return -82;  // comma
        case 0x8144: return -81;  // full stop
        case 0x8146: return -79;  // colon
        case 0x8148: return -77;  // question mark
        case 0x8149: return -76;  // exclamation mark
        case 0x815E: return -69;  // slash
        case 0x8169: return -61;
        case 0x816A: return -60;
        case 0x817C: return -48;  // minus
        case 0x8195: return -34;  // ampersand
        default: return -1000;
    }
}

std::vector<int> wide(const std::string& ascii) {
    std::vector<int> out;
    for (char ch : ascii) {
        int c = 0x8140;
        if (ch >= '0' && ch <= '9') c = 0x824F + ch - '0';
        else if (ch >= 'A' && ch <= 'Z') c = 0x8260 + ch - 'A';
        else if (ch >= 'a' && ch <= 'z') c = 0x8281 + ch - 'a';
        else if (ch == '/') c = 0x815E;
        else if (ch == '-') c = 0x817C;
        else if (ch == '&') c = 0x8195;
        else if (ch == '.') c = 0x8144;
        out.push_back(c);
    }
    return out;
}

// A string stored by the game: two-byte codes ending in zero.
std::vector<int> guest_string(std::uint32_t address, int limit) {
    std::vector<int> out;
    for (int i = 0; i < limit; ++i) {
        const int c = (bus_read_u8(address + 2 * i) << 8) | bus_read_u8(address + 2 * i + 1);
        if (c < 0x8100) break;
        out.push_back(c);
    }
    return out;
}

void text(int x, int y, const std::vector<int>& codes, std::uint32_t ink, bool shadow = true) {
    for (std::size_t n = 0; n < codes.size(); ++n) {
        const int g = glyph(codes[n]);
        if (g == -1000) continue;
        const std::uint32_t at = kGlyphA + static_cast<std::uint32_t>(g * 24);
        for (int pass = shadow ? 0 : 1; pass < 2; ++pass)
            for (int j = 0; j < 12; ++j) {
                const int bits = (bus_read_u8(at + 2 * j) << 8) | bus_read_u8(at + 2 * j + 1);
                for (int i = 0; i < 12; ++i)
                    if (bits & (0x8000 >> i))
                        put(x + static_cast<int>(n) * 6 + i + (pass == 0),
                            y + j + (pass == 0), pass ? ink : kShade);
            }
    }
}
void text(int x, int y, const std::string& s, std::uint32_t ink, bool shadow = true) {
    text(x, y, wide(s), ink, shadow);
}
// Right-aligned at `right`.
void number(int right, int y, const std::string& s) {
    text(right - static_cast<int>(s.size()) * 6, y, s, kInk);
}

void compose() {
    // Brown ground from the strip under the location box.
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) put(x, y, game(2 + x % 236, 156 + y % 4));

    std::unordered_set<std::uint32_t> ground, paper;
    for (int x = 2; x < 238; ++x)
        for (int y = 155; y < 160; ++y) ground.insert(game(x, y));
    for (int x = 98; x < 116; ++x)
        for (int y = 24; y < 120; ++y) paper.insert(game(x, y));
    std::unordered_set<std::uint32_t> behind = ground;
    behind.insert(paper.begin(), paper.end());

    panel(6, 16, 112, 148);
    panel(122, 16, 192, 148);
    panel(6, 164, 308, 16);
    cutout(8, 0, 80, 16, 8, 2, behind);      // COMMAND
    cutout(122, 0, 60, 16, 124, 2, behind);  // STATUS

    const auto header = [](int y, const char* name) {
        text(14, y, name, kRed);
        rect(14 + static_cast<int>(std::string(name).size()) * 6 + 4, y + 5,
             std::max(0, 100 - static_cast<int>(std::string(name).size()) * 6), 1, kShade);
    };
    header(19, "Gear");
    header(73, "Bag");
    header(127, "System");

    for (int i = 0; i < kEntries; ++i) {
        const Entry& e = kMenu[i];
        if (i == g_selected) {
            rect(10, e.y, 104, 11, kRim);
            rect(11, e.y + 1, 102, 9, kLight);
        }
        text(28, e.y + 1, e.label, disabled(i) ? kFaint : i == g_selected ? kRed : kInk,
             !disabled(i));
    }
    if (g_have_hammer) {
        const int top = kMenu[g_selected].y - 1;
        for (int j = 0; j < 16; ++j)
            for (int i = 0; i < 16; ++i)
                if (g_hammer[j * 16 + i]) put(11 + i, top + j, g_hammer[j * 16 + i]);
    }

    // Level, class, HP and the three weapons exactly as the game draws them.
    cutout(122, 16, 112, 86, 127, 24, paper);

    const auto line = [](int y, const char* label, std::uint32_t value) {
        text(244, y, label, kRed);
        number(306, y, std::to_string(value));
    };
    text(244, 24, guest_string(kCharacter + 4, 10), kInk);
    rect(244, 36, 62, 1, kShade);
    line(40, "EXP", bus_read_u32(kCharacter + 0x4C));
    line(52, "NEXT", bus_read_u32(kCharacter + 0x50));
    rect(244, 66, 62, 1, kShade);
    line(70, "ATK", bus_read_u16(kCharacter + 0x22));
    line(82, "DEF", bus_read_u16(kCharacter + 0x2C));
    line(94, "AGL", bus_read_u16(kCharacter + 0x36));
    rect(128, 124, 180, 1, kShade);
    text(132, 130, "Money", kRed);
    number(306, 130, std::to_string(bus_read_u32(kMoney)) + " b");
    text(132, 144, guest_string(kPlace, 40).size() > 29 ? guest_string(kPlace, 29)
                                                        : guest_string(kPlace, 40),
         kInk);
    text(14, 166, "X/A/Click: Select", kInk);
    text(188, 166, "Z/B/Right click: Back", kInk);
}

void draw(gbarecomp::HostOverlay* overlay) {
    g_drawable_w = overlay->drawable_width();
    g_drawable_h = overlay->drawable_height();
    if (!g_visible) {
        g_screen = {};
        return;
    }
    int w = 0, h = 0;
    const std::uint8_t* rgb = overlay->game_frame(&w, &h);
    // Refresh the art only while the game is really showing a COMMAND page.
    // The picture may be 1x or a whole multiple of it, and wider than 240.
    const int k = rgb ? h / 160 : 0;
    if (k >= 1 && h == 160 * k && w >= 240 * k && current_page()) {
        const int left = (w / k - 240) / 2;
        for (int y = 0; y < 160; ++y)
            for (int x = 0; x < 240; ++x) {
                const std::uint8_t* p =
                    rgb + (static_cast<std::size_t>(y) * k * w + (x + left) * k) * 3;
                g_game[y * 240 + x] = 0xFF000000u | (p[0] << 16) | (p[1] << 8) | p[2];
            }
        if (!g_have_hammer) find_hammer();
    }
    compose();
    g_screen = overlay->screen_image(g_canvas.data(), kWidth, kHeight);
}

void reset() { g_enabled = false; }
void activate() {
    static bool watching = false;
    if (!watching) SDL_AddEventWatch(watch, nullptr);
    watching = true;
    g_enabled = true;
}

std::uint16_t (*g_previous)(const gbarecomp::TouchFrameInfo*) = nullptr;
std::uint16_t chained(const gbarecomp::TouchFrameInfo* info) {
    const std::uint16_t mine = input(info);
    // While this screen is up it alone handles the pointer.
    const std::uint16_t other = g_previous ? g_previous(info) : 0x03FF;
    return g_visible ? mine : static_cast<std::uint16_t>(mine & other);
}
}  // namespace

GBA_MOD_CONSTRUCTOR(register_craftknight_command_menu) {
    gba_mod_register_reset_callback(reset);
    gba_mod_register_activation_plugin(kPlugin, activate);
}

namespace craftknight {
bool command_menu_visible() { return g_visible; }
void configure_command_menu(gbarecomp::RunOptions& opts) {
    g_previous = opts.input_frame;
    opts.input_frame = chained;
    opts.host_overlay = draw;
}
}  // namespace craftknight
