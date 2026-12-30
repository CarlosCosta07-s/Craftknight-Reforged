// Dedicated Experimental Remaster executable host. This process always tries
// the 2.5D presentation when a validated scene matches. It observes game state
// only; unsupported scenes keep the authentic original framebuffer.
//
// Scenes are read from remaster/*.ckscene beside the executable.
// Controls: , and . turn the camera, - and = tilt it, 0 restores the camera's
// angle. A controller's right stick does the same.
#include "remaster_mode.h"

#include "command_menu.h"
#include "community_mods_menu.h"
#include "host_overlay.h"
#include "port_features.h"
#include "remaster/field_runtime.h"
#include "settings_menu.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

namespace craftknight {
namespace {

namespace fs = std::filesystem;

std::vector<std::unique_ptr<field::Scene>> g_scenes;
bool g_scenes_loaded = false;

// The console state of the latest frame.
struct Snapshot {
    field::Scene* scene = nullptr;
    field::Location where;
    std::vector<std::uint8_t> io, vram, palette, oam;
} g_frame;

float g_yaw = 0.0f, g_pitch = 40.0f;
int g_scale = 3;
double g_average_ms = 0.0;
std::vector<std::uint32_t> g_picture;

void load_scenes() {
    if (g_scenes_loaded) return;
    g_scenes_loaded = true;
    char* base = SDL_GetBasePath();
    const fs::path directory = fs::u8path(base ? base : "") / "remaster";
    SDL_free(base);
    std::error_code ec;
    fs::directory_iterator it(directory, ec), end;
    if (ec) {
        std::fprintf(stderr, "[remaster] cannot inspect scene directory %s: %s\\n",
                     directory.string().c_str(), ec.message().c_str());
        return;
    }
    while (it != end) {
        const fs::path scene_path = it->path();
        if (scene_path.extension() == ".ckscene") {
            auto scene = std::make_unique<field::Scene>();
            std::string error;
            if (scene->load(scene_path.string(), &error))
                g_scenes.push_back(std::move(scene));
            else
                std::fprintf(stderr, "[remaster] %s: %s\\n",
                             scene_path.string().c_str(), error.c_str());
        }
        it.increment(ec);
        if (ec) {
            std::fprintf(stderr, "[remaster] scene directory scan stopped: %s\\n",
                         ec.message().c_str());
            break;
        }
    }
    std::fprintf(stderr, "[remaster] %zu scene(s) available\\n", g_scenes.size());
}

int watch(void*, SDL_Event* event) {
    if (event->type != SDL_KEYDOWN || event->key.repeat) return 1;
    if (event->key.keysym.scancode == SDL_SCANCODE_0) {
        g_yaw = 0.0f;
        g_pitch = 40.0f;
    }
    return 1;
}

void move_camera() {
    float turn = 0.0f, tilt = 0.0f;
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    if (keys[SDL_SCANCODE_COMMA]) turn -= 1.0f;
    if (keys[SDL_SCANCODE_PERIOD]) turn += 1.0f;
    if (keys[SDL_SCANCODE_MINUS]) tilt -= 1.0f;
    if (keys[SDL_SCANCODE_EQUALS]) tilt += 1.0f;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        SDL_GameController* pad = SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (!pad) continue;
        const int x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX);
        const int y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
        if (std::abs(x) > 8000) turn += x / 32767.0f;
        if (std::abs(y) > 8000) tilt += y / 32767.0f;
    }
    // The models are built to be seen from the front, so the range is limited.
    g_yaw = std::clamp(g_yaw + turn * 0.8f, -30.0f, 30.0f);
    g_pitch = std::clamp(g_pitch + tilt * 0.5f, 34.0f, 52.0f);
}

void observe(const gbarecomp::PresentationFrameInfo* info) {
    g_frame.scene = nullptr;
    if (!info || !info->io || !info->vram || !info->palette || !info->oam ||
        !info->ewram || !info->iwram || info->io_size < 0x60 ||
        info->vram_size < 0x18000 || info->palette_size < 0x400 ||
        info->oam_size < 0x400 || info->ewram_size < 0x40000 ||
        info->iwram_size < 0x8000)
        return;
    load_scenes();
    field::Location where;
    if (!field::read_location(info->io, info->ewram, info->iwram, where)) return;
    for (const auto& scene : g_scenes) {
        if (!scene->matches(where)) continue;
        g_frame.scene = scene.get();
        g_frame.where = where;
        g_frame.io.assign(info->io, info->io + 0x60);
        g_frame.vram.assign(info->vram, info->vram + 0x18000);
        g_frame.palette.assign(info->palette, info->palette + 0x400);
        g_frame.oam.assign(info->oam, info->oam + 0x400);
        return;
    }
}

void forget() { g_frame.scene = nullptr; }

void draw_picture(gbarecomp::HostOverlay* overlay) {
    if (!g_frame.scene) return;
    if (command_menu_visible() || settings_menu_visible() || community_mods_menu_visible()) return;
    move_camera();
    field::View view;
    view.yaw = g_yaw;
    view.pitch = g_pitch;
    view.width = features::widescreen() ? 284 : 240;
    view.scale = overlay->drawable_height() < 480 ? 2 : g_scale;
    const field::Hardware hardware{g_frame.io.data(), g_frame.vram.data(), g_frame.palette.data(),
                                   g_frame.oam.data()};
    const Uint64 begin = SDL_GetPerformanceCounter();
    g_frame.scene->render(hardware, g_frame.where, view, g_picture);
    const double ms = 1000.0 * (SDL_GetPerformanceCounter() - begin) / SDL_GetPerformanceFrequency();
    // On a slow machine, drop to two output pixels per game pixel and stay there.
    g_average_ms = g_average_ms * 0.95 + ms * 0.05;
    if (g_scale == 3 && g_average_ms > 9.0) g_scale = 2;
    static int frames = 0;
    if (++frames % 300 == 0)
        std::fprintf(stderr, "[remaster] %.1f ms per frame at %dx%d\n", g_average_ms,
                     view.width * view.scale, 160 * view.scale);
    overlay->screen_image(g_picture.data(), view.width * view.scale, 160 * view.scale);
}

void (*g_previous_overlay)(gbarecomp::HostOverlay*) = nullptr;
void (*g_previous_frame)(const gbarecomp::PresentationFrameInfo*) = nullptr;
void (*g_previous_restored)() = nullptr;

void overlay_chain(gbarecomp::HostOverlay* overlay) {
    draw_picture(overlay);
    if (g_previous_overlay) g_previous_overlay(overlay);
}
void frame_chain(const gbarecomp::PresentationFrameInfo* info) {
    observe(info);
    if (g_previous_frame) g_previous_frame(info);
}
void restored_chain() {
    forget();
    if (g_previous_restored) g_previous_restored();
}

}  // namespace

void configure_remaster_mode(gbarecomp::RunOptions& opts) {
    SDL_AddEventWatch(watch, nullptr);
    g_previous_overlay = opts.host_overlay;
    g_previous_frame = opts.presentation_frame;
    g_previous_restored = opts.presentation_restored;
    opts.host_overlay = overlay_chain;
    opts.presentation_frame = frame_chain;
    opts.presentation_restored = restored_chain;
}

}  // namespace craftknight
