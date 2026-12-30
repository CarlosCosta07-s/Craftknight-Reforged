// Smooth presentation-only camera controls for Experimental Remaster Mode.
// This rig never changes game input, map coordinates, or saved state.
#pragma once

#include <algorithm>
#include <cmath>

namespace craftknight::remaster {

struct CameraInput {
    // Normalized continuous input in the range [-1, 1].
    float orbit_x = 0.0f;
    float orbit_y = 0.0f;
    float zoom_rate = 0.0f;
    // Discrete mouse-wheel impulses, positive to zoom in.
    float zoom_impulse = 0.0f;
    // Pixel deltas gathered while the middle mouse button is held.
    float mouse_delta_x = 0.0f;
    float mouse_delta_y = 0.0f;
    bool reset = false;
};

struct CameraPose {
    float yaw = 0.0f;
    float pitch = 40.0f;
    float zoom = 1.0f;
    // Offset from the live GBA camera centre, in original map pixels.
    float follow_offset_x = 0.0f;
    float follow_offset_y = 0.0f;
};

class CameraRig {
public:
    static constexpr float kDefaultYaw = 0.0f;
    static constexpr float kDefaultPitch = 40.0f;
    static constexpr float kMinimumYaw = -18.0f;
    static constexpr float kMaximumYaw = 18.0f;
    static constexpr float kMinimumPitch = 35.0f;
    static constexpr float kMaximumPitch = 50.0f;
    // Zooming out past the original composition can reveal unvalidated map
    // edges. The remaster camera therefore preserves 1.0x as its safe minimum.
    static constexpr float kMinimumZoom = 1.0f;
    static constexpr float kMaximumZoom = 1.35f;

    void reset(float follow_x, float follow_y) noexcept {
        pose_ = {};
        pose_.yaw = kDefaultYaw;
        pose_.pitch = kDefaultPitch;
        pose_.zoom = 1.0f;
        target_yaw_ = kDefaultYaw;
        target_pitch_ = kDefaultPitch;
        target_zoom_ = 1.0f;
        follow_x_ = follow_x;
        follow_y_ = follow_y;
        initialized_ = true;
    }

    const CameraPose& update(const CameraInput& input, float delta_seconds,
                             float follow_x, float follow_y) noexcept {
        if (!initialized_) reset(follow_x, follow_y);

        const float dt = std::isfinite(delta_seconds)
                             ? std::clamp(delta_seconds, 0.0f, 0.05f)
                             : 0.0f;
        if (input.reset) {
            target_yaw_ = kDefaultYaw;
            target_pitch_ = kDefaultPitch;
            target_zoom_ = 1.0f;
        }

        const float orbit_x = finite_clamp(input.orbit_x, -1.0f, 1.0f);
        const float orbit_y = finite_clamp(input.orbit_y, -1.0f, 1.0f);
        const float mouse_x = finite_clamp(input.mouse_delta_x, -1600.0f, 1600.0f);
        const float mouse_y = finite_clamp(input.mouse_delta_y, -1200.0f, 1200.0f);
        target_yaw_ = std::clamp(
            target_yaw_ + orbit_x * 52.0f * dt - mouse_x * 0.16f,
            kMinimumYaw, kMaximumYaw);
        target_pitch_ = std::clamp(
            target_pitch_ + orbit_y * 32.0f * dt + mouse_y * 0.14f,
            kMinimumPitch, kMaximumPitch);

        const float zoom_rate = finite_clamp(input.zoom_rate, -1.0f, 1.0f);
        const float zoom_impulse = finite_clamp(input.zoom_impulse, -8.0f, 8.0f);
        const float zoom_change = zoom_rate * 0.55f * dt + zoom_impulse * 0.12f;
        target_zoom_ = std::clamp(target_zoom_ * std::exp(zoom_change),
                                  kMinimumZoom, kMaximumZoom);

        // Exponential damping makes movement independent of the frame rate.
        const float orbit_alpha = 1.0f - std::exp(-12.0f * dt);
        const float zoom_alpha = 1.0f - std::exp(-9.0f * dt);
        pose_.yaw += (target_yaw_ - pose_.yaw) * orbit_alpha;
        pose_.pitch += (target_pitch_ - pose_.pitch) * orbit_alpha;
        pose_.zoom += (target_zoom_ - pose_.zoom) * zoom_alpha;

        // Smooth the host camera toward the game's authoritative scroll. A
        // large discontinuity is treated as a room transition/teleport.
        if (!std::isfinite(follow_x) || !std::isfinite(follow_y)) {
            pose_.follow_offset_x = 0.0f;
            pose_.follow_offset_y = 0.0f;
        } else {
            const float dx = follow_x - follow_x_;
            const float dy = follow_y - follow_y_;
            if (!initialized_ || dx * dx + dy * dy > 192.0f * 192.0f) {
                follow_x_ = follow_x;
                follow_y_ = follow_y;
            } else {
                const float follow_alpha = 1.0f - std::exp(-15.0f * dt);
                follow_x_ += dx * follow_alpha;
                follow_y_ += dy * follow_alpha;
            }
            pose_.follow_offset_x = follow_x_ - follow_x;
            pose_.follow_offset_y = follow_y_ - follow_y;
        }
        return pose_;
    }

    const CameraPose& pose() const noexcept { return pose_; }

private:
    static float finite_clamp(float value, float minimum, float maximum) noexcept {
        if (!std::isfinite(value)) return 0.0f;
        return std::clamp(value, minimum, maximum);
    }

    CameraPose pose_{};
    float target_yaw_ = kDefaultYaw;
    float target_pitch_ = kDefaultPitch;
    float target_zoom_ = 1.0f;
    float follow_x_ = 0.0f;
    float follow_y_ = 0.0f;
    bool initialized_ = false;
};

}  // namespace craftknight::remaster
