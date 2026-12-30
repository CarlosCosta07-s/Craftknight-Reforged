#include "remaster_camera.h"

#include <cmath>
#include <cstdio>
#include <limits>

using craftknight::remaster::CameraPose;
using craftknight::remaster::CameraRig;

namespace {
int failures = 0;
void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}
bool near(float a, float b, float epsilon = 0.001f) {
    return std::fabs(a - b) <= epsilon;
}
}

int main() {
    CameraRig camera;
    camera.reset(120.0f, 80.0f);
    const CameraPose& initial = camera.pose();
    check(near(initial.yaw, CameraRig::kFixedYaw),
          "camera begins aligned with the original cardinal map axes");
    check(near(initial.pitch, CameraRig::kFixedPitch),
          "camera preserves the fixed top-down elevation");
    check(near(initial.follow_offset_x, 0.0f) &&
          near(initial.follow_offset_y, 0.0f),
          "camera begins with a fixed framing");

    camera.update(1.0f / 60.0f, 124.0f, 80.0f);
    check(camera.pose().follow_offset_x < 0.0f,
          "follow camera eases instead of snapping to each scroll step");
    for (int i = 0; i < 180; ++i)
        camera.update(1.0f / 60.0f, 124.0f, 80.0f);
    check(near(camera.pose().follow_offset_x, -CameraRig::kFollowDeadZone, 0.02f),
          "follow dead zone settles without micro-jitter");

    const float settled_x = camera.pose().follow_offset_x;
    const float settled_y = camera.pose().follow_offset_y;
    for (int i = 0; i < 120; ++i)
        camera.update(1.0f / 60.0f, 124.0f, 80.0f);
    check(near(camera.pose().follow_offset_x, settled_x) &&
          near(camera.pose().follow_offset_y, settled_y),
          "camera framing remains constant while the scene scroll is stationary");
    check(near(camera.pose().yaw, CameraRig::kFixedYaw) &&
          near(camera.pose().pitch, CameraRig::kFixedPitch),
          "camera direction cannot drift during normal following");

    camera.update(1.0f / 60.0f, 500.0f, 500.0f);
    check(near(camera.pose().follow_offset_x, 0.0f) &&
          near(camera.pose().follow_offset_y, 0.0f),
          "large scroll discontinuities snap cleanly on room transitions");

    camera.update(std::numeric_limits<float>::quiet_NaN(),
                  std::numeric_limits<float>::infinity(),
                  std::numeric_limits<float>::quiet_NaN());
    check(std::isfinite(camera.pose().follow_offset_x) &&
          std::isfinite(camera.pose().follow_offset_y),
          "non-finite timing and scroll cannot poison camera state");
    check(near(camera.pose().yaw, CameraRig::kFixedYaw) &&
          near(camera.pose().pitch, CameraRig::kFixedPitch),
          "camera remains fixed after invalid host data");

    return failures == 0 ? 0 : 1;
}
