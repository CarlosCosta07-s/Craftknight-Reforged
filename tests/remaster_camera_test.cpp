#include "remaster/host/remaster_camera.h"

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
    check(near(initial.yaw,0.0f),"default yaw preserves the original cardinal camera");
    check(near(initial.pitch,40.0f),"default pitch preserves the calibrated elevation");
    check(near(initial.zoom,1.0f),"default zoom preserves the original framing");

    CameraInput orbit;
    orbit.orbit_x=1.0f;
    orbit.orbit_y=-1.0f;
    for(int i=0;i<240;++i) camera.update(orbit,1.0f/60.0f,120.0f,80.0f);
    check(camera.pose().yaw>10.0f&&camera.pose().yaw<=CameraRig::kMaximumYaw,
          "orbit input is responsive and clamped to a restrained yaw");
    check(camera.pose().pitch>=CameraRig::kMinimumPitch&&
          camera.pose().pitch<CameraRig::kDefaultPitch,
          "pitch input stays inside the safe exploration range");

    CameraInput reset;
    reset.reset=true;
    for(int i=0;i<180;++i) camera.update(reset,1.0f/60.0f,120.0f,80.0f);
    check(std::fabs(camera.pose().yaw)<0.05f,
          "reset eases yaw back to the original cardinal direction");
    check(near(camera.pose().pitch,CameraRig::kDefaultPitch,0.05f),
          "reset eases pitch back to its default");
    check(near(camera.pose().zoom,1.0f,0.001f),
          "reset returns zoom to the original composition");

    CameraInput zoom;
    zoom.zoom_impulse=1.0f;
    camera.update(zoom,1.0f/60.0f,120.0f,80.0f);
    for(int i=0;i<120;++i) camera.update(CameraInput{},1.0f/60.0f,120.0f,80.0f);
    check(camera.pose().zoom>1.0f&&camera.pose().zoom<=CameraRig::kMaximumZoom,
          "wheel zoom eases toward a bounded closer view");

    CameraInput max_zoom;
    max_zoom.zoom_impulse=8.0f;
    for(int i=0;i<120;++i) camera.update(max_zoom,0.05f,120.0f,80.0f);
    check(camera.pose().zoom<=CameraRig::kMaximumZoom,
          "repeated zoom cannot exceed the configured maximum");
    CameraInput zoom_out;
    zoom_out.zoom_impulse=-8.0f;
    for(int i=0;i<240;++i) camera.update(zoom_out,0.05f,120.0f,80.0f);
    check(camera.pose().zoom>=CameraRig::kMinimumZoom,
          "zoom cannot expose additional unvalidated map edges");

    camera.reset(120.0f,80.0f);
    camera.update(CameraInput{},1.0f/60.0f,124.0f,80.0f);
    check(camera.pose().follow_offset_x<0.0f,
          "follow camera begins easing instead of snapping to every scroll step");
    for(int i=0;i<120;++i) camera.update(CameraInput{},1.0f/60.0f,124.0f,80.0f);
    check(std::fabs(camera.pose().follow_offset_x)<0.01f,
          "follow smoothing converges to the original game camera");

    camera.update(CameraInput{},1.0f/60.0f,500.0f,500.0f);
    check(near(camera.pose().follow_offset_x,0.0f)&&
          near(camera.pose().follow_offset_y,0.0f),
          "large camera discontinuities snap cleanly on room transitions");

    CameraInput drag;
    drag.mouse_delta_x=100.0f;
    drag.mouse_delta_y=50.0f;
    camera.update(drag,1.0f/60.0f,500.0f,500.0f);
    check(camera.pose().yaw<0.0f&&camera.pose().pitch>CameraRig::kDefaultPitch,
          "middle-button drag changes orbit and elevation");

    CameraInput invalid;
    invalid.orbit_x=std::numeric_limits<float>::quiet_NaN();
    invalid.zoom_impulse=std::numeric_limits<float>::infinity();
    camera.update(invalid,std::numeric_limits<float>::quiet_NaN(),500.0f,500.0f);
    check(std::isfinite(camera.pose().yaw)&&std::isfinite(camera.pose().pitch)&&
          std::isfinite(camera.pose().zoom),
          "non-finite input and timing cannot poison camera state");

    return failures==0?0:1;
}
