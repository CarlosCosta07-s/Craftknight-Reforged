// Optional 16:9 view (284x160) for the field scenes.
//
// The game keeps one complete tilemap per background layer in EWRAM and copies
// the visible window into a 256px VRAM ring. Layer records start at IWRAM
// 0x03002990, 0x34 bytes per BG: +0x00 flags, +0x04 map width/height (pixels),
// +0x08 camera x/y, +0x1C tilemap, +0x20 ring shadow, +0x24 VRAM screenblock.
// The margins are read from those full maps. A scene is widened only while the
// records, the registers and the ring contents agree; anything else (battles,
// menus, cutscenes) is pillarboxed.
#include "widescreen.h"
#include "widescreen_validation.h"

#include "port_features.h"
#include "host_settings.h"

#include "gba_bus.h"
#include "gba_ppu.h"
#include "runtime_bus_bridge.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

namespace {
constexpr int kWidth = 284;                       // 16:9 at 160 lines
constexpr std::uint32_t kLayers = 0x2990u;        // IWRAM offset
constexpr std::uint32_t kLayerSize = 0x34u;

struct Layer {
    const std::uint8_t* map = nullptr;  // EWRAM tilemap
    int width = 0, height = 0;          // pixels
    int x = 0, y = 0;                   // camera matching the scroll registers
    std::uint16_t tile_base = 0;        // added by the game's ring copy
};
Layer g_layers[3];  // index = BG number; only 1 and 2 are used
bool g_requested = true;  // Widescreen is a built-in PC presentation setting.
bool g_settings_loaded = false;

void load_native_setting() {
    if (g_settings_loaded || !gbarecomp::host_settings::available()) return;
    const std::string directory = gbarecomp::host_settings::config_dir();
    // Host settings only know the player's config directory after the window
    // has opened. Leave the lazy load pending until that path is available.
    if (directory.empty()) return;
    g_settings_loaded = true;
    const std::string path = directory + "/craftknight-settings.ini";
    std::ifstream input(path);
    for (std::string line; std::getline(input, line);) {
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        if (line.substr(0, equals) == "widescreen") {
            g_requested = std::atoi(line.c_str() + equals + 1) != 0;
            break;
        }
    }
}

bool wanted() {
    load_native_setting();
    return g_requested;
}

bool adaptive_view_enabled() { return wanted(); }

std::uint16_t u16(const std::uint8_t* p) {
    std::uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
std::uint32_t u32(const std::uint8_t* p) {
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
// Full camera position from the record, corrected to the displayed 9-bit scroll.
int displayed(int camera, int scroll) {
    return camera + (((scroll - camera + 256) & 511) - 256);
}

bool read_layer(int bg, const std::uint8_t* io, const std::uint8_t* ewram,
                const std::uint8_t* iwram, Layer& out) {
    const std::uint8_t* r = iwram + kLayers + kLayerSize * bg;
    const std::uint32_t map = u32(r + 0x1C), shadow = u32(r + 0x20), vram = u32(r + 0x24);
    const std::uint16_t control = u16(io + 0x08 + 2 * bg);
    if (!(u32(r) & 0x4000u) || (control & 0xC080u) ||      // 256x256, 4bpp
        vram != 0x06000000u + ((control >> 8) & 31u) * 0x800u ||
        shadow < 0x03000000u || shadow > 0x03007800u || (shadow & 1u))
        return false;
    out.width = u16(r + 4);
    out.height = u16(r + 6);
    if (out.width < 240 || out.height < 160 || out.width > 4096 || out.height > 4096 ||
        (out.width & 7) || (out.height & 7))
        return false;
    const std::uint64_t map_bytes =
        static_cast<std::uint64_t>(out.width / 8) *
        static_cast<std::uint64_t>(out.height / 8) * sizeof(std::uint16_t);
    if (!craftknight::widescreen::valid_ewram_tilemap_range(map, map_bytes))
        return false;
    out.map = ewram + (map - 0x02000000u);
    out.x = displayed(u16(r + 8), u16(io + 0x10 + 4 * bg));
    out.y = displayed(u16(r + 10), u16(io + 0x12 + 4 * bg));
    if (out.x < 0 || out.y < 0 || out.x + 240 > out.width || out.y + 160 > out.height)
        return false;

    // Eight visible cells must match the ring through one tile base.
    const std::uint8_t* ring = iwram + (shadow - 0x03000000u);
    int matches = 0;
    bool first = true;
    for (int i = 0; i < 8; ++i) {
        const int x = out.x + 12 + (i & 3) * 70, y = out.y + 20 + (i >> 2) * 110;
        const std::uint16_t full = u16(out.map + ((y >> 3) * (out.width >> 3) + (x >> 3)) * 2);
        const std::uint16_t shown = u16(ring + (((y >> 3) & 31) * 32 + ((x >> 3) & 31)) * 2);
        const std::uint16_t base = static_cast<std::uint16_t>(shown - full);
        if (first) { out.tile_base = base; first = false; }
        if (base == out.tile_base) ++matches;
    }
    return matches >= 7;
}

int margin_tile(int bg, int x, int y, std::uint16_t* entry) {
    if (bg == 3) return gba::kWsTilemapKeepWrapped;
    if (bg != 1 && bg != 2) return gba::kWsTilemapUnavailable;  // BG0 is the UI
    const Layer& l = g_layers[bg];
    const int mx = l.x + x, my = l.y + y;
    if (!l.map || mx < 0 || my < 0 || mx >= l.width || my >= l.height)
        return gba::kWsTilemapUnavailable;
    *entry = static_cast<std::uint16_t>(
        u16(l.map + ((my >> 3) * (l.width >> 3) + (mx >> 3)) * 2) + l.tile_base);
    return gba::kWsTilemapReplace;
}

bool valid_field_scene(const std::uint8_t* io, const std::uint8_t* ewram,
                       const std::uint8_t* iwram) {
    if (!io || !ewram || !iwram) return false;
    const std::uint16_t display = u16(io);
    // Mode 0, BG1-3 on, no windows, not force-blanked. The two world maps
    // must both match their live VRAM ring before exposing additional columns.
    return (display & 0xE087u) == 0 && (display & 0x0E00u) == 0x0E00u &&
           read_layer(1, io, ewram, iwram, g_layers[1]) &&
           read_layer(2, io, ewram, iwram, g_layers[2]);
}

void frame(const gbarecomp::ExtendedViewFrameInfo* info) {
    gba::GbaBus* bus = gbarecomp::active_bus();
    const bool field = bus && info && info->io_size >= 0x20 &&
        valid_field_scene(info->io, bus->ewram_ptr(), bus->iwram_ptr());
    const auto policy = craftknight::widescreen::make_margin_policy(wanted(), field);
    gba::g_ws_tilemap_provider = policy.publish_tilemap_provider ? margin_tile : nullptr;
    gba::g_ws_authored_margin_layers = policy.authored_layers ? 1 : 0;
    gba::g_ws_obj_native_clip = policy.clip_native_objects ? 1 : 0;
    gba::g_ws_pillarbox = policy.pillarbox ? 1 : 0;
}

void presentation_request(gbarecomp::RunOptions::PresentationRequest* request) {
    if (!request) return;
    gba::GbaBus* bus = gbarecomp::active_bus();
    const bool field = bus && valid_field_scene(
        bus->io().raw(), bus->ewram_ptr(), bus->iwram_ptr());
    // Keep unsupported battles/menus at their exact native GBA composition.
    // The host's fullscreen presenter fills the desktop without linear filtering.
    request->native_view = !wanted() || !field;
    request->black_bars = false;
}
}  // namespace

GBA_MOD_CONSTRUCTOR(register_craftknight_widescreen) {
    gba_mod_register_reset_callback(reset);
    gba_mod_register_activation_plugin("craftknight.widescreen", activate);
}

namespace craftknight::features {
bool widescreen() { return wanted(); }
void set_widescreen(bool on) {
    load_native_setting();
    g_requested = on;
}
}  // namespace craftknight::features

namespace craftknight {
void configure_widescreen(gbarecomp::RunOptions& opts) {
    opts.max_view_width = kWidth;
    opts.max_resize_view_width = kWidth;
    opts.resize_driven_view = true;
    opts.adaptive_view_enabled_provider = adaptive_view_enabled;
    opts.extended_view_frame = frame;
    opts.presentation_request = presentation_request;
}
}  // namespace craftknight
