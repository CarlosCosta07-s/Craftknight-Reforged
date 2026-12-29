#include "ui_kit.h"

#include "host_settings.h"
#include "jersey15_ttf.h"
#include "runtime_arm.h"

#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace ui {
namespace {
std::vector<std::uint32_t> g_canvas(kWidth * kHeight);
std::vector<std::uint32_t> g_game(240 * 160);
gbarecomp::PresentationLayout g_screen{};
int g_drawable_w = 0, g_drawable_h = 0;
Input g_input;

struct Art {
    ArtSpec spec{};
    std::vector<std::uint32_t> ground, paper;
    std::uint32_t corner[4][36];
    std::uint32_t top[6], bottom[6], left[6], right[6];
    bool ready = false;
} g_art;
std::uint32_t g_hammer[16 * 16];
bool g_have_hammer = false;

int watch(void*, SDL_Event* e) {
    switch (e->type) {
        case SDL_MOUSEMOTION:
            g_input.mouse_x = e->motion.x;
            g_input.mouse_y = e->motion.y;
            g_input.moved = true;
            break;
        case SDL_MOUSEBUTTONDOWN:
            g_input.mouse_x = e->button.x;
            g_input.mouse_y = e->button.y;
            if (e->button.button == SDL_BUTTON_LEFT) g_input.left = true;
            if (e->button.button == SDL_BUTTON_RIGHT) g_input.right = true;
            break;
        case SDL_MOUSEWHEEL: {
            const int direction = e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1;
            g_input.wheel += direction * e->wheel.y;
            break;
        }
        case SDL_KEYDOWN:
            if (e->key.repeat) break;
            g_input.key = e->key.keysym.scancode;
            if (e->key.keysym.scancode == SDL_SCANCODE_Q) g_input.tab = -1;
            if (e->key.keysym.scancode == SDL_SCANCODE_E) g_input.tab = 1;
            break;
        case SDL_CONTROLLERBUTTONDOWN: g_input.button = e->cbutton.button; break;
        case SDL_CONTROLLERAXISMOTION:
            if (e->caxis.value > 20000 || e->caxis.value < -20000) {
                g_input.axis = e->caxis.axis;
                g_input.axis_direction = e->caxis.value > 0 ? 1 : -1;
            }
            break;
    }
    return 1;
}

void blend(int x, int y, std::uint32_t c, int alpha) {
    if (x < 0 || y < 0 || x >= kWidth || y >= kHeight || alpha <= 0) return;
    std::uint32_t& d = g_canvas[y * kWidth + x];
    if (alpha >= 255) {
        d = c | 0xFF000000u;
        return;
    }
    const auto mix = [&](int shift) {
        const int a = (d >> shift) & 255, b = (c >> shift) & 255;
        return static_cast<std::uint32_t>(a + (b - a) * alpha / 255) << shift;
    };
    d = 0xFF000000u | mix(16) | mix(8) | mix(0);
}
void block(int x, int y, int size, std::uint32_t c) {
    for (int j = 0; j < size; ++j)
        for (int i = 0; i < size; ++i) blend(x + i, y + j, c, 255);
}

struct Glyph {
    int w = 0, h = 0, x = 0, y = 0;
    float advance = 0;
    std::vector<unsigned char> alpha;
};
const stbtt_fontinfo& font() {
    static stbtt_fontinfo info;
    static const bool ok = stbtt_InitFont(&info, kJersey15, 0) != 0;
    (void)ok;
    return info;
}
const Glyph& glyph(int px, unsigned char ch) {
    static std::map<int, Glyph> cache;
    auto [it, fresh] = cache.try_emplace(px * 256 + ch);
    Glyph& g = it->second;
    if (fresh) {
        const float scale = stbtt_ScaleForMappingEmToPixels(&font(), static_cast<float>(px));
        int advance = 0, bearing = 0, x0, y0, x1, y1;
        stbtt_GetCodepointHMetrics(&font(), ch, &advance, &bearing);
        stbtt_GetCodepointBitmapBox(&font(), ch, scale, scale, &x0, &y0, &x1, &y1);
        g.advance = advance * scale;
        g.x = x0;
        g.y = y0;
        g.w = x1 - x0;
        g.h = y1 - y0;
        g.alpha.assign(static_cast<std::size_t>(g.w) * g.h, 0);
        if (g.w && g.h)
            stbtt_MakeCodepointBitmap(&font(), g.alpha.data(), g.w, g.h, g.w, scale, scale, ch);
    }
    return g;
}
int cap_height(int px) { return -glyph(px, 'H').y; }

void glyphs(int x, int baseline, int px, const std::string& s, std::uint32_t c) {
    float pen = static_cast<float>(x);
    for (unsigned char ch : s) {
        const Glyph& g = glyph(px, ch);
        const int left = static_cast<int>(pen + 0.5f) + g.x;
        for (int j = 0; j < g.h; ++j)
            for (int i = 0; i < g.w; ++i)
                blend(left + i, baseline + g.y + j, c, g.alpha[j * g.w + i] * (c >> 24) / 255);
        pen += g.advance;
    }
}
}  // namespace

Input& input() { return g_input; }
void watch_input() {
    static bool watching = false;
    if (!watching) SDL_AddEventWatch(watch, nullptr);
    watching = true;
}
void clear_input() {
    g_input.moved = g_input.left = g_input.right = false;
    g_input.wheel = g_input.tab = g_input.key = 0;
    g_input.button = g_input.axis = -1;
}
bool pointer(int& x, int& y) {
    SDL_Window* window = SDL_GetMouseFocus();
    int w = 0, h = 0;
    if (window) SDL_GetWindowSize(window, &w, &h);
    if (w <= 0 || h <= 0 || g_screen.width <= 0 || g_screen.height <= 0) return false;
    const float dx = g_input.mouse_x * static_cast<float>(g_drawable_w) / w - g_screen.x;
    const float dy = g_input.mouse_y * static_cast<float>(g_drawable_h) / h - g_screen.y;
    x = static_cast<int>(dx * kWidth / g_screen.width);
    y = static_cast<int>(dy * kHeight / g_screen.height);
    return true;
}

bool capture_frame(gbarecomp::HostOverlay* overlay) {
    int w = 0, h = 0;
    const std::uint8_t* rgb = overlay->game_frame(&w, &h);
    // The picture may be 1x or a whole multiple of it, and wider than 240.
    const int k = rgb ? h / 160 : 0;
    if (k < 1 || h != 160 * k || w < 240 * k) return false;
    const int left = (w / k - 240) / 2;
    for (int y = 0; y < 160; ++y)
        for (int x = 0; x < 240; ++x) {
            const std::uint8_t* p = rgb + (static_cast<std::size_t>(y) * k * w + (x + left) * k) * 3;
            g_game[y * 240 + x] = 0xFF000000u | (p[0] << 16) | (p[1] << 8) | p[2];
        }
    return true;
}
std::uint32_t game(int x, int y) { return g_game[y * 240 + x]; }

void capture_art(const ArtSpec& s) {
    // The game fades its screens in and out: copy only a picture that is light
    // and has held still for a few presents, so no frame comes out dark.
    static int last = -1, still = 0;
    int light = 0;
    for (int j = 0; j < s.paper_h; ++j)
        for (int i = 0; i < s.paper_w; ++i) {
            const std::uint32_t c = game(s.paper_x + i, s.paper_y + j);
            light += static_cast<int>(((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255)) / 3;
        }
    light /= s.paper_w * s.paper_h;
    still = light == last ? still + 1 : 0;
    last = light;
    if (still < 6 || light < 150) return;
    g_art.spec = s;
    g_art.ground.clear();
    g_art.paper.clear();
    for (int j = 0; j < s.ground_h; ++j)
        for (int i = 0; i < s.ground_w; ++i) g_art.ground.push_back(game(s.ground_x + i, s.ground_y + j));
    for (int j = 0; j < s.paper_h; ++j)
        for (int i = 0; i < s.paper_w; ++i) g_art.paper.push_back(game(s.paper_x + i, s.paper_y + j));
    for (int j = 0; j < 6; ++j)
        for (int i = 0; i < 6; ++i) {
            g_art.corner[0][j * 6 + i] = game(s.left + i, s.top + j);
            g_art.corner[1][j * 6 + i] = game(s.right - 6 + i, s.top + j);
            g_art.corner[2][j * 6 + i] = game(s.left + i, s.bottom - 6 + j);
            g_art.corner[3][j * 6 + i] = game(s.right - 6 + i, s.bottom - 6 + j);
        }
    for (int i = 0; i < 6; ++i) {
        g_art.top[i] = game(s.edge_x, s.top + i);
        g_art.bottom[i] = game(s.edge_x, s.bottom - 6 + i);
        g_art.left[i] = game(s.left + i, s.edge_y);
        g_art.right[i] = game(s.right - 6 + i, s.edge_y);
    }
    g_art.ready = true;
}

bool has_art() { return g_art.ready; }

void find_hammer(int min_x, int max_x) {
    if (g_have_hammer) return;
    static constexpr int kSize[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                           {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                           {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
    const bool linear = (bus_read_u16(0x04000000u) & 0x40) != 0;
    for (std::uint32_t o = 0x07000000u; o < 0x07000400u; o += 8) {
        const std::uint16_t a0 = bus_read_u16(o), a1 = bus_read_u16(o + 2), a2 = bus_read_u16(o + 4);
        const int shape = a0 >> 14, x = a1 & 511, y = a0 & 255;
        if ((a0 & 0x2300) || shape == 3 || x < min_x || x > max_x || y > 140) continue;
        const int w = kSize[shape][a1 >> 14][0], h = kSize[shape][a1 >> 14][1];
        if (w != 16 || h > 16) continue;
        std::fill(std::begin(g_hammer), std::end(g_hammer), 0u);
        for (int j = 0; j < h; ++j) {
            for (int i = 0; i < w; ++i) {
                const int tile = (a2 & 1023) + (j / 8) * (linear ? w / 8 : 32) + i / 8;
                const std::uint8_t byte =
                    bus_read_u8(0x06010000u + tile * 32u + (j % 8) * 4 + (i % 8) / 2);
                const int index = (i & 1) ? byte >> 4 : byte & 15;
                if (!index) continue;
                const std::uint16_t c = bus_read_u16(0x05000200u + ((a2 >> 12) * 16 + index) * 2u);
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

void fill(int x, int y, int w, int h, std::uint32_t c) {
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) blend(x + i, y + j, c, c >> 24);
}
void box(int x, int y, int w, int h, int r, std::uint32_t c) {
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            const int dx = std::max({r - i, i - (w - 1 - r), 0});
            const int dy = std::max({r - j, j - (h - 1 - r), 0});
            if (dx * dx + dy * dy <= r * r) blend(x + i, y + j, c, c >> 24);
        }
}
void framed(int x, int y, int w, int h, std::uint32_t inside, std::uint32_t outline) {
    box(x + 4, y + 4, w, h, 12, 0x667A5A18u);
    box(x, y, w, h, 12, outline);
    box(x + 4, y + 4, w - 8, h - 8, 9, inside);
}

void background() {
    const ArtSpec& s = g_art.spec;
    if (!g_art.ready) {
        fill(0, 0, kWidth, kHeight, 0xFFAD8439u);
        return;
    }
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            g_canvas[y * kWidth + x] = g_art.ground[(y / 4) % s.ground_h * s.ground_w + (x / 4) % s.ground_w];
}

void panel(int x, int y, int w, int h) {
    constexpr int k = 4, c = 6 * k;
    fill(x + 16, y + 16, w - 8, h - 8, 0x55523808u);  // drop shadow
    if (!g_art.ready) {
        framed(x, y, w, h, kCream, kEdge);
        return;
    }
    const ArtSpec& s = g_art.spec;
    const auto mirrored = [](int v, int size) {
        v %= 2 * size;
        return v < size ? v : 2 * size - 1 - v;
    };
    for (int j = c; j < h - c; ++j)
        for (int i = c; i < w - c; ++i)
            blend(x + i, y + j,
                  g_art.paper[mirrored(j / k, s.paper_h) * s.paper_w + mirrored(i / k, s.paper_w)], 255);
    for (int i = c; i < w - c; i += k)
        for (int j = 0; j < 6; ++j) {
            const int n = std::min(k, w - c - i);
            fill(x + i, y + j * k, n, k, g_art.top[j]);
            fill(x + i, y + h - c + j * k, n, k, g_art.bottom[j]);
        }
    for (int j = c; j < h - c; j += k)
        for (int i = 0; i < 6; ++i) {
            const int n = std::min(k, h - c - j);
            fill(x + i * k, y + j, k, n, g_art.left[i]);
            fill(x + w - c + i * k, y + j, k, n, g_art.right[i]);
        }
    for (int j = 0; j < 6; ++j)
        for (int i = 0; i < 6; ++i) {
            block(x + i * k, y + j * k, k, g_art.corner[0][j * 6 + i]);
            block(x + w - c + i * k, y + j * k, k, g_art.corner[1][j * 6 + i]);
            block(x + i * k, y + h - c + j * k, k, g_art.corner[2][j * 6 + i]);
            block(x + w - c + i * k, y + h - c + j * k, k, g_art.corner[3][j * 6 + i]);
        }
}

void hammer(int x, int centre_y) {
    if (!g_have_hammer) {
        arrow(x + 16, centre_y, 1, kDark);
        return;
    }
    for (int j = 0; j < 16; ++j)
        for (int i = 0; i < 16; ++i)
            if (g_hammer[j * 16 + i]) block(x + i * 3, centre_y - 24 + j * 3, 3, g_hammer[j * 16 + i]);
}

void cutout(int sx, int sy, int w, int h, int dx, int dy, int scale,
            const std::unordered_set<std::uint32_t>& behind) {
    // Reuse the flood-fill workspace between frames. The original version
    // allocated two vectors and could enqueue the same border pixel many
    // times on every render of the COMMAND page.
    static std::vector<char> gone;
    static std::vector<int> todo;
    gone.assign(static_cast<std::size_t>(w) * h, 0);
    todo.clear();
    todo.reserve(static_cast<std::size_t>(w) * h);
    const auto add = [&](int p) {
        if (gone[p] || !behind.count(game(sx + p % w, sy + p / w))) return;
        gone[p] = 1;
        todo.push_back(p);
    };
    for (int i = 0; i < w; ++i) {
        add(i);
        add((h - 1) * w + i);
    }
    for (int j = 0; j < h; ++j) {
        add(j * w);
        add(j * w + w - 1);
    }
    while (!todo.empty()) {
        const int p = todo.back();
        todo.pop_back();
        if (p % w > 0) add(p - 1);
        if (p % w < w - 1) add(p + 1);
        if (p >= w) add(p - w);
        if (p < w * (h - 1)) add(p + w);
    }
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            if (!gone[j * w + i]) block(dx + i * scale, dy + j * scale, scale, game(sx + i, sy + j));
}

void meter(int x, int y, int w, int h, float value, std::uint32_t colour) {
    box(x, y, w, h, h / 2, kDark);
    const int inner = static_cast<int>((w - 8) * std::clamp(value, 0.0f, 1.0f) + 0.5f);
    if (inner > 0) box(x + 4, y + 4, std::max(inner, h - 8), h - 8, (h - 8) / 2, colour);
}
void arrow(int x, int centre_y, int direction, std::uint32_t colour) {
    for (int i = 0; i < 18; ++i) {
        const int half = direction > 0 ? 18 - i : i + 1;
        fill(x + i, centre_y - half * 3 / 4, 1, half * 3 / 2, colour);
    }
}

int text_width(const std::string& s, int px) {
    float width = 0;
    for (unsigned char ch : s) width += glyph(px, ch).advance;
    return static_cast<int>(width + 0.5f);
}
void text(int x, int centre_y, int px, const std::string& s, std::uint32_t colour, Align align,
          bool shadow) {
    if (align == Align::Right) x -= text_width(s, px);
    if (align == Align::Center) x -= text_width(s, px) / 2;
    const int baseline = centre_y + cap_height(px) / 2;
    if (shadow) glyphs(x + 3, baseline + 3, px, s, 0x669A7A44u);
    glyphs(x, baseline, px, s, colour);
}
int paragraph(int x, int centre_y, int width, int px, int line, const std::string& s,
              std::uint32_t colour) {
    int lines = 0;
    std::string row;
    std::size_t at = 0;
    while (at <= s.size()) {
        std::size_t end = s.find(' ', at);
        if (end == std::string::npos) end = s.size();
        const std::string word = s.substr(at, end - at);
        const std::string longer = row.empty() ? word : row + " " + word;
        if (!row.empty() && text_width(longer, px) > width) {
            text(x, centre_y + lines++ * line, px, row, colour);
            row = word;
        } else {
            row = longer;
        }
        at = end + 1;
    }
    if (!row.empty()) text(x, centre_y + lines++ * line, px, row, colour);
    return lines;
}
void title(int x, int centre_y, const std::string& s) {
    constexpr int px = 80;
    for (int dy = -6; dy <= 6; dy += 3)
        for (int dx = -6; dx <= 6; dx += 3)
            if (dx * dx + dy * dy <= 45) text(x + dx, centre_y + dy, px, s, kEdge);
    text(x, centre_y, px, s, 0xFFFFFFFFu);
}
int badge(int x, int centre_y, const std::string& s) {
    const int w = text_width(s, 24) + 20;
    box(x, centre_y - 14, w, 28, 8, kDark);
    text(x + 10, centre_y, 24, s, 0xFFFFFFFFu);
    return w;
}
std::string key_name(int bit) {
    const char* name = SDL_GetScancodeName(
        static_cast<SDL_Scancode>(gbarecomp::host_settings::key_binding(bit)));
    if (!name || !*name) return "-";
    const std::string s = name;
    if (s == "Right Shift") return "R. Shift";
    if (s == "Left Shift") return "L. Shift";
    if (s == "Return") return "Enter";
    return s;
}
int hint(int right, int centre_y, const std::string& key, const std::string& label) {
    const int label_x = right - text_width(label, 26);
    text(label_x, centre_y, 26, label, kInk);
    const int x = label_x - 8 - (text_width(key, 24) + 20);
    badge(x, centre_y, key);
    return x;
}

void present(gbarecomp::HostOverlay* overlay) {
    g_drawable_w = overlay->drawable_width();
    g_drawable_h = overlay->drawable_height();
    g_screen = overlay->screen_image(g_canvas.data(), kWidth, kHeight);
}
void hidden() { g_screen = {}; }

}  // namespace ui
