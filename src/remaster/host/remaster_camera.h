// Fixed top-down HD-2D camera for Experimental Remaster Mode.
// The view evolves the original map-aligned camera; it is not a free orbit rig.
// Framing is fixed: the player has no zoom, reset, or orbit camera controls.
#pragma once

#include <algorithm>
#include <cmath>

namespace craftknight::remaster {

struct CameraPose {
    // These remain fixed to preserve the game's cardinal top-down composition.
    float yaw = 0.0f;
    float pitch = 40.0f;
    float follow_offset_x = 0.0f;
    float follow_offset_y = 0.0f;
};

class CameraRig {
public:
    static constexpr float kFixedYaw = 0.0f;
    static constexpr float kFixedPitch = 40.0f;
    static constexpr float kFollowDeadZone = 2.0f;

    void reset(float follow_x, float follow_y) noexcept {
        pose_ = {};
        pose_.yaw = kFixedYaw;
        pose_.pitch = kFixedPitch;
        follow_x_ = finite_or_zero(follow_x);
        follow_y_ = finite_or_zero(follow_y);
        initialized_ = true;
    }

    const CameraPose& update(float delta_seconds, float follow_x,
                             float follow_y) noexcept {
        if (!initialized_) reset(follow_x, follow_y);

        const float dt = std::isfinite(delta_seconds)
                             ? std::clamp(delta_seconds, 0.0f, 0.05f)
                             : 0.0f;

        // Direction and framing are constants. Only the original game's
        // camera-scroll offset is smoothed by this presentation layer.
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
            // new scene.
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

    CameraPose pose_{};
    float follow_x_ = 0.0f;
    float follow_y_ = 0.0f;
    bool initialized_ = false;
};

}  // namespace craftknight::remaster
