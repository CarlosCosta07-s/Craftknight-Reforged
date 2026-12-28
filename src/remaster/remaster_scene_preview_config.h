#pragma once

#include "remaster_scene_builder.h"

#include <cstdint>
#include <string>

namespace craftknight::remaster {

struct RemasterScenePreviewConfig {
    std::uint32_t width=960;
    std::uint32_t height=640;
    RemasterSceneBuildRequest scene;
};

// Strict, dependency-free key=value parser. Every coordinate system and scale
// must be specified by the scene author; the parser supplies no calibration.
bool load_remaster_scene_preview_config(
    const std::string& path,
    RemasterScenePreviewConfig* output,
    std::string* error=nullptr);

}  // namespace craftknight::remaster
