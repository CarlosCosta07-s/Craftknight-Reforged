#include "remaster_camera.h"

#include <cmath>
#include <cstdio>
#include <limits>

using craftknight::remaster::CameraInput;
using craftknight::remaster::CameraPose;
using craftknight::remaster::CameraRig;

namespace {
int failures=0;
void check(bool condition,const char* message) {
    if(!condition) {
        std::fprintf(stderr,"FAIL: %s\n",message);
        ++failures;
    }
}
bool near(float a,float b,float epsilon=0.001f) {
    return std::fabs(a-b)<=epsilon;
}
}

int main() {
    CameraRig camera;
    camera.reset(120.0f,80.0f);
    const CameraPose& initial=camera.pose();
    check(near(initial.yaw,CameraRig::kFixedYaw),
          "camera begins aligned with the original cardinal map axes");
    check(near(initial.pitch,CameraRig::kFixedPitch),
          "camera preserves the original top-down elevation");
    check(near(initial.zoom,1.0f),
          "camera begins with the original game framing");

    CameraInput zoom;
    zoom.zoom_impulse=1.0f;
    camera.update(zoom,1.0f/60.0f,120.0f,80.0f);
    for(int i=0;i<120;++i)
        camera.update(CameraInput{},1.0f/60.0f,120.0f,80.0f);
    check(camera.pose().zoom>1.0f&&camera.pose().zoom<=CameraRig::kMaximumZoom,
          "zoom wheel eases toward a bounded closer view");

    CameraInput max_zoom;
    max_zoom.zoom_impulse=8.0f;
    for(int i=0;i<120;++i)
        camera.update(max_zoom,0.05f,120.0f,80.0f);
    check(camera.pose().zoom<=CameraRig::kMaximumZoom,
          "repeated zoom cannot exceed the configured maximum");

    CameraInput zoom_out;
    zoom_out.zoom_impulse=-8.0f;
    for(int i=0;i<240;++i)
        camera.update(zoom_out,0.05f,120.0f,80.0f);
    check(camera.pose().zoom>=CameraRig::kMinimumZoom,
          "zoom cannot reveal unvalidated map edges");

    CameraInput reset;
    reset.reset=true;
    for(int i=0;i<180;++i)
        camera.update(reset,1.0f/60.0f,120.0f,80.0f);
    check(near(camera.pose().zoom,1.0f,0.001f),
          "reset eases zoom back to the original framing");
    check(near(camera.pose().yaw,CameraRig::kFixedYaw)&&
          near(camera.pose().pitch,CameraRig::kFixedPitch),
          "camera reset keeps the fixed top-down composition");

    camera.reset(120.0f,80.0f);
    camera.update(CameraInput{},1.0f/60.0f,124.0f,80.0f);
    check(camera.pose().follow_offset_x<0.0f,
          "follow camera eases instead of snapping to each scroll step");
    for(int i=0;i<180;++i)
        camera.update(CameraInput{},1.0f/60.0f,124.0f,80.0f);
    check(near(camera.pose().follow_offset_x,-CameraRig::kFollowDeadZone,0.02f),
          "follow dead zone settles without micro-jitter");

    camera.update(CameraInput{},1.0f/60.0f,500.0f,500.0f);
    check(near(camera.pose().follow_offset_x,0.0f)&&
          near(camera.pose().follow_offset_y,0.0f),
          "large scroll discontinuities snap cleanly on room transitions");

    CameraInput invalid;
    invalid.zoom_rate=std::numeric_limits<float>::quiet_NaN();
    invalid.zoom_impulse=std::numeric_limits<float>::infinity();
    camera.update(invalid,std::numeric_limits<float>::quiet_NaN(),500.0f,500.0f);
    check(std::isfinite(camera.pose().zoom)&&
          std::isfinite(camera.pose().follow_offset_x)&&
          std::isfinite(camera.pose().follow_offset_y),
          "non-finite input and timing cannot poison camera state");
    check(near(camera.pose().yaw,CameraRig::kFixedYaw)&&
          near(camera.pose().pitch,CameraRig::kFixedPitch),
          "the camera never drifts away from the original map alignment");

    return failures==0?0:1;
}
