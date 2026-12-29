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
    SOURCES src/main.cpp src/hard_mode.cpp src/widescreen.cpp src/mouse_menu.cpp src/command_menu.cpp
            src/settings_menu.cpp src/ui/ui_kit.cpp)

# The menu screens: Jersey 15 (SIL OFL) embedded into the executable.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(UI_FONT_HEADER "${CMAKE_CURRENT_BINARY_DIR}/ui-generated/jersey15_ttf.h")
add_custom_command(OUTPUT "${UI_FONT_HEADER}"
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_file.py"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/jersey15/jersey15.ttf"
            "${UI_FONT_HEADER}" kJersey15
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/jersey15/jersey15.ttf"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_file.py"
    VERBATIM)
target_sources(CraftknightReforged PRIVATE "${UI_FONT_HEADER}")
target_include_directories(CraftknightReforged PRIVATE
    src src/ui "${CMAKE_CURRENT_BINARY_DIR}/ui-generated"
    "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/src/third_party")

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


# Full CPU reference renderer and test harness for the experimental remaster.
# OFF by default. This subproject is never linked into CraftknightReforged.
option(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER
    "Build the isolated experimental 2.5D renderer, tests, and debug-only placeholder blockout"
    OFF)

# Isolated presentation contract for the experimental 2.5D remaster.
# OFF by default: the stable game target never compiles or links this module.
option(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_CONTRACT
    "Build the isolated experimental remaster presentation contract and tests"
    OFF)

if(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_CONTRACT AND NOT CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER)
    add_library(CraftknightRemasterContract STATIC
        src/remaster/remaster_contract.cpp)
    target_include_directories(CraftknightRemasterContract
        PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/remaster")
    target_compile_features(CraftknightRemasterContract PUBLIC cxx_std_20)

    add_executable(CraftknightRemasterContractTests
        tests/remaster_contract_test.cpp)
    target_link_libraries(CraftknightRemasterContractTests
        PRIVATE CraftknightRemasterContract)
    target_compile_features(CraftknightRemasterContractTests PRIVATE cxx_std_20)

    if(MSVC)
        target_compile_options(CraftknightRemasterContract PRIVATE /W4)
        target_compile_options(CraftknightRemasterContractTests PRIVATE /W4)
    else()
        target_compile_options(CraftknightRemasterContract PRIVATE
            -Wall -Wextra -Wpedantic)
        target_compile_options(CraftknightRemasterContractTests PRIVATE
            -Wall -Wextra -Wpedantic)
    endif()

    add_custom_target(CraftknightRemasterContractCheck
        COMMAND $<TARGET_FILE:CraftknightRemasterContractTests>
        DEPENDS CraftknightRemasterContractTests
        COMMENT "Checking experimental remaster fallback and scene-validation rules"
        VERBATIM)
endif()

if(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER)
    add_subdirectory(src/remaster)
endif()
