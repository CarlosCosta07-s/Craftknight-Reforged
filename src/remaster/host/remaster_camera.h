// Fixed top-down HD-2D camera for Experimental Remaster Mode.
// The view evolves the original map-aligned camera; it is not a free orbit rig.
// This module changes presentation only and never changes GBA input or state.
#pragma once

#include <algorithm>
#include <cmath>

namespace craftknight::remaster {

struct CameraInput {
    // Positive zoom_rate/impulse zooms in; negative values zoom out.
    float zoom_rate = 0.0f;
    float zoom_impulse = 0.0f;
    bool reset = false;
};

struct CameraPose {
    // These remain fixed to preserve the game's cardinal top-down composition.
    float yaw = 0.0f;
    float pitch = 40.0f;
    float zoom = 1.0f;
    float follow_offset_x = 0.0f;
    float follow_offset_y = 0.0f;
};

class CameraRig {
public:
    static constexpr float kFixedYaw = 0.0f;
    static constexpr float kFixedPitch = 40.0f;
    static constexpr float kMinimumZoom = 1.0f;
    static constexpr float kMaximumZoom = 1.25f;
    static constexpr float kFollowDeadZone = 2.0f;

    void reset(float follow_x, float follow_y) noexcept {
        pose_ = {};
        pose_.yaw = kFixedYaw;
        pose_.pitch = kFixedPitch;
        pose_.zoom = 1.0f;
        target_zoom_ = 1.0f;
        follow_x_ = finite_or_zero(follow_x);
        follow_y_ = finite_or_zero(follow_y);
        initialized_ = true;
    }

    const CameraPose& update(const CameraInput& input, float delta_seconds,
                             float follow_x, float follow_y) noexcept {
        if (!initialized_) reset(follow_x, follow_y);

        const float dt = std::isfinite(delta_seconds)
                             ? std::clamp(delta_seconds, 0.0f, 0.05f)
                             : 0.0f;
        if (input.reset) target_zoom_ = 1.0f;

        const float zoom_rate = finite_clamp(input.zoom_rate, -1.0f, 1.0f);
        const float zoom_impulse = finite_clamp(input.zoom_impulse, -8.0f, 8.0f);
        const float zoom_change = zoom_rate * 0.45f * dt + zoom_impulse * 0.10f;
        target_zoom_ = std::clamp(target_zoom_ * std::exp(zoom_change),
                                  kMinimumZoom, kMaximumZoom);

        // Frame-rate independent easing. Yaw and pitch are deliberately fixed:
        // this is an evolution of the original top-down view, not free orbit.
        const float zoom_alpha = 1.0f - std::exp(-8.5f * dt);
        pose_.zoom += (target_zoom_ - pose_.zoom) * zoom_alpha;
        pose_.yaw = kFixedYaw;
        pose_.pitch = kFixedPitch;

        if (!std::isfinite(follow_x) || !std::isfinite(follow_y)) {
            pose_.follow_offset_x = 0.0f;
            pose_.follow_offset_y = 0.0f;
            return pose_;
        }

        const float dx = follow_x - follow_x_;
        const float dy = follow_y - follow_y_;
        if (dx * dx + dy * dy > 192.0f * 192.0f) {
            // A map/room transition must not drag the old camera across the
            // new scene. Reset follow position without changing zoom.
            follow_x_ = follow_x;
            follow_y_ = follow_y;
        } else {
            const float desired_x = std::fabs(dx) <= kFollowDeadZone
                                        ? follow_x
                                        : follow_x - std::copysign(kFollowDeadZone, dx);
            const float desired_y = std::fabs(dy) <= kFollowDeadZone
                                        ? follow_y
                                        : follow_y - std::copysign(kFollowDeadZone, dy);
            const float follow_alpha = 1.0f - std::exp(-13.0f * dt);
            follow_x_ += (desired_x - follow_x_) * follow_alpha;
            follow_y_ += (desired_y - follow_y_) * follow_alpha;
        }
        pose_.follow_offset_x = follow_x_ - follow_x;
        pose_.follow_offset_y = follow_y_ - follow_y;
        return pose_;
    }

    const CameraPose& pose() const noexcept { return pose_; }

private:
    static float finite_or_zero(float value) noexcept {
        return std::isfinite(value) ? value : 0.0f;
    }

    static float finite_clamp(float value, float minimum, float maximum) noexcept {
        if (!std::isfinite(value)) return 0.0f;
        return std::clamp(value, minimum, maximum);
    }

    CameraPose pose_{};
    float target_zoom_ = 1.0f;
    float follow_x_ = 0.0f;
    float follow_y_ = 0.0f;
    bool initialized_ = false;
};

}  // namespace craftknight::remaster
