// Dedicated Experimental Remaster executable host. This process always tries
// the 2.5D presentation when a validated scene matches. It observes game state
// only; unsupported scenes keep the authentic original framebuffer.
//
// Scenes are read from remaster/*.ckscene beside the executable.
// Controls: ,/. orbit, -/= adjust elevation, [/] zoom, 0 reset; hold the middle
// mouse button and drag to orbit, use the wheel to zoom, or use the right stick.
#include "remaster_mode.h"

#include "command_menu.h"
#include "community_mods_menu.h"
#include "host_overlay.h"
#include "port_features.h"
#include "remaster/field_runtime.h"
#include "remaster_camera.h"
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

remaster::CameraRig g_camera;
field::Scene* g_camera_scene = nullptr;
bool g_camera_initialized = false;
bool g_reset_camera = false;
float g_mouse_delta_x = 0.0f, g_mouse_delta_y = 0.0f;
float g_zoom_impulse = 0.0f;
int g_scale = 3;
double g_average_ms = 0.0;
Uint64 g_last_camera_tick = 0;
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
        std::fprintf(stderr, "[remaster] cannot inspect scene directory %s: %s\n",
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
                std::fprintf(stderr, "[remaster] %s: %s\n",
                             scene_path.string().c_str(), error.c_str());
        }
        it.increment(ec);
        if (ec) {
            std::fprintf(stderr, "[remaster] scene directory scan stopped: %s\n",
                         ec.message().c_str());
            break;
        }
    }
    std::fprintf(stderr, "[remaster] %zu scene(s) available\n", g_scenes.size());
}

int watch(void*, SDL_Event* event) {
    if (event->type == SDL_KEYDOWN && !event->key.repeat &&
        event->key.keysym.scancode == SDL_SCANCODE_0) {
        g_reset_camera = true;
    } else if (event->type == SDL_MOUSEMOTION &&
               (event->motion.state & SDL_BUTTON_MMASK) != 0) {
        g_mouse_delta_x += static_cast<float>(event->motion.xrel);
        g_mouse_delta_y += static_cast<float>(event->motion.yrel);
    } else if (event->type == SDL_MOUSEWHEEL) {
        const float direction =
            event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0f : 1.0f;
        g_zoom_impulse += direction * static_cast<float>(event->wheel.y);
    }
    return 1;
}

float normalized_axis(Sint16 raw) {
    const float value = static_cast<float>(raw) / 32767.0f;
    const float magnitude = std::fabs(value);
    constexpr float dead_zone = 0.18f;
    if (magnitude <= dead_zone) return 0.0f;
    return std::copysign((magnitude - dead_zone) / (1.0f - dead_zone), value);
}

float camera_delta_seconds() {
    const Uint64 now = SDL_GetPerformanceCounter();
    if (g_last_camera_tick == 0) {
        g_last_camera_tick = now;
        return 1.0f / 60.0f;
    }
    const Uint64 elapsed = now - g_last_camera_tick;
    g_last_camera_tick = now;
    const double seconds = static_cast<double>(elapsed) /
                           static_cast<double>(SDL_GetPerformanceFrequency());
    return static_cast<float>(std::clamp(seconds, 0.0, 0.05));
}

const remaster::CameraPose& move_camera(float delta_seconds,
                                         const field::Location& where) {
    remaster::CameraInput input;
    const Uint8* keys = SDL_GetKeyboardState(nullptr);
    if (keys[SDL_SCANCODE_COMMA]) input.orbit_x -= 1.0f;
    if (keys[SDL_SCANCODE_PERIOD]) input.orbit_x += 1.0f;
    if (keys[SDL_SCANCODE_MINUS]) input.orbit_y -= 1.0f;
    if (keys[SDL_SCANCODE_EQUALS]) input.orbit_y += 1.0f;
    if (keys[SDL_SCANCODE_LEFTBRACKET]) input.zoom_rate -= 1.0f;
    if (keys[SDL_SCANCODE_RIGHTBRACKET]) input.zoom_rate += 1.0f;

    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        SDL_GameController* pad =
            SDL_GameControllerFromInstanceID(SDL_JoystickGetDeviceInstanceID(i));
        if (!pad) continue;
        input.orbit_x += normalized_axis(
            SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX));
        input.orbit_y += normalized_axis(
            SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY));
    }
    input.orbit_x = std::clamp(input.orbit_x, -1.0f, 1.0f);
    input.orbit_y = std::clamp(input.orbit_y, -1.0f, 1.0f);
    input.mouse_delta_x = g_mouse_delta_x;
    input.mouse_delta_y = g_mouse_delta_y;
    input.zoom_impulse = g_zoom_impulse;
    input.reset = g_reset_camera;

    g_mouse_delta_x = 0.0f;
    g_mouse_delta_y = 0.0f;
    g_zoom_impulse = 0.0f;
    g_reset_camera = false;

    const float follow_x = static_cast<float>(where.camera_x) + 120.0f;
    const float follow_y = static_cast<float>(where.camera_y) + 80.0f;
    if (!g_camera_initialized || g_camera_scene != g_frame.scene) {
        g_camera.reset(follow_x, follow_y);
        g_camera_scene = g_frame.scene;
        g_camera_initialized = true;
    }
    return g_camera.update(input, delta_seconds, follow_x, follow_y);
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

void forget() {
    g_frame.scene = nullptr;
    g_camera_scene = nullptr;
    g_camera_initialized = false;
}

void draw_picture(gbarecomp::HostOverlay* overlay) {
    if (!g_frame.scene) return;
    if (command_menu_visible() || settings_menu_visible() || community_mods_menu_visible()) {
        // Do not let mouse input gathered over a menu rotate/zoom the field
        // when returning to gameplay.
        g_mouse_delta_x = 0.0f;
        g_mouse_delta_y = 0.0f;
        g_zoom_impulse = 0.0f;
        g_reset_camera = false;
        g_last_camera_tick = SDL_GetPerformanceCounter();
        return;
    }
    const remaster::CameraPose& camera =
        move_camera(camera_delta_seconds(), g_frame.where);
    field::View view;
    view.yaw = camera.yaw;
    view.pitch = camera.pitch;
    view.zoom = camera.zoom;
    view.target_offset_x = camera.follow_offset_x;
    view.target_offset_y = camera.follow_offset_y;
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
