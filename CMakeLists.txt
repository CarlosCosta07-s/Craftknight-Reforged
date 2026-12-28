cmake_minimum_required(VERSION 3.20)
project(CraftknightReforged VERSION 0.0.1 LANGUAGES C CXX)

set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp" CACHE PATH "Shared engine")
set(GBARECOMP_ROM "${CMAKE_CURRENT_SOURCE_DIR}/roms/swordcraft2_usa.gba" CACHE FILEPATH "Your own ROM dump")

# Legacy optional host-side smoothing filters (xBR and ScaleFX).
# Kept opt-in; the default presentation is crisp nearest-neighbor integer scaling.
# Filters do not modify the ROM, guest memory, or original game assets.
set(GBARECOMP_ENABLE_PIXEL_FILTERS ON CACHE BOOL "Craftknight pixel smoothing filters" FORCE)

include("${GBARECOMP_ROOT}/cmake/GbaGame.cmake")

gbarecomp_add_game(CraftknightReforged
    CONFIG game.toml
    WINDOW_TITLE "Craftknight Reforged"
    SOURCES src/main.cpp src/hard_mode.cpp src/widescreen.cpp src/mouse_menu.cpp)

# Legacy smoothing filters remain explicitly optional in the launcher's Mods page.
gbarecomp_target_pixel_smoothing(CraftknightReforged
    PACKAGE craftknight.display-enhancements
    FEATURE pixel-smoothing
    PLUGIN craftknight.pixel-smoothing)

# Optional asset discovery and local tile-preview pipeline. Neither target
# runs during the normal game build, and all outputs stay under ignored build/.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
add_custom_target(CraftknightAssetAudit
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/scan_gba_graphics.py"
            "${GBARECOMP_ROM}" --out "${CMAKE_CURRENT_BINARY_DIR}/asset-audit" --extract
    DEPENDS "${GBARECOMP_ROM}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/scan_gba_graphics.py"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Indexing local Swordcraft Story 2 graphics candidates"
    VERBATIM)

add_custom_target(CraftknightAssetPreview
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/render_gba_tile_atlas.py"
            --index "${CMAKE_CURRENT_BINARY_DIR}/asset-audit/index.json"
            --blocks "${CMAKE_CURRENT_BINARY_DIR}/asset-audit/blocks"
            --out "${CMAKE_CURRENT_BINARY_DIR}/asset-audit/previews"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Rendering local 4bpp/8bpp tile contact sheets"
    VERBATIM)
add_dependencies(CraftknightAssetPreview CraftknightAssetAudit)

# Reproducible tests for the local asset-audit/capture tools. Requires Pillow
# from requirements-asset-audit.txt; this target does not build or launch the game.
add_custom_target(CraftknightAssetToolTests
    COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${CMAKE_CURRENT_SOURCE_DIR}/tests" -v
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    COMMENT "Running Craftknight asset audit and capture unit tests"
    VERBATIM)
