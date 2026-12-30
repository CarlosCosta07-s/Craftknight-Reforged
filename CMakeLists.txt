cmake_minimum_required(VERSION 3.20)
project(CraftknightReforged VERSION 0.0.1 LANGUAGES C CXX)

set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp" CACHE PATH "Shared engine")
set(GBARECOMP_ROM "${CMAKE_CURRENT_SOURCE_DIR}/roms/swordcraft2_usa.gba" CACHE FILEPATH "Your own ROM dump")

# Core PC features are linked directly into this title. The separate Mods
# catalog is reserved for data-only community packages, never core options.
set(GBARECOMP_ENABLE_PIXEL_FILTERS OFF CACHE BOOL "No package-based pixel filters in the native port" FORCE)

include("${GBARECOMP_ROOT}/cmake/GbaGame.cmake")

set(CRAFTKNIGHT_COMMON_TITLE_SOURCES
    src/hard_mode.cpp
    src/widescreen.cpp
    src/mouse_menu.cpp
    src/command_menu.cpp
    src/settings_menu.cpp
    src/community_mods_menu.cpp
    src/ui/ui_kit.cpp
)

# Stable executable: Original Mode only. Do not add files from src/remaster here.
gbarecomp_add_game(CraftknightReforged
    CONFIG game.toml
    WINDOW_TITLE "Craftknight Reforged"
    SOURCES src/main.cpp src/game_config.cpp ${CRAFTKNIGHT_COMMON_TITLE_SOURCES})

# The shared launcher remains the source of truth for ROM, controller,
# system-level settings, and Play behavior. Game-specific features stay in-game. Compile a generated copy of its ImGui translation
# unit with a Craftknight-only dashboard composition; never modify the git
# submodule checkout in place.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(CRAFTKNIGHT_UPSTREAM_LAUNCHER_UI
    "${RECOMP_UI_ROOT}/src/common/backends/imgui/launcher_imgui.cpp")
if(NOT TARGET CraftknightReforged_launcher OR
   NOT EXISTS "${CRAFTKNIGHT_UPSTREAM_LAUNCHER_UI}")
    message(FATAL_ERROR
        "Craftknight's launcher customization requires the pinned recomp-ui ImGui backend")
endif()

set(CRAFTKNIGHT_GENERATED_LAUNCHER_UI
    "${CMAKE_CURRENT_BINARY_DIR}/craftknight-launcher/launcher_imgui.cpp")
set_source_files_properties("${CRAFTKNIGHT_UPSTREAM_LAUNCHER_UI}"
    PROPERTIES HEADER_FILE_ONLY TRUE)
add_custom_command(
    OUTPUT "${CRAFTKNIGHT_GENERATED_LAUNCHER_UI}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
            "${CMAKE_CURRENT_BINARY_DIR}/craftknight-launcher"
    COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_launcher_ui.py"
            --source "${CRAFTKNIGHT_UPSTREAM_LAUNCHER_UI}"
            --output "${CRAFTKNIGHT_GENERATED_LAUNCHER_UI}"
    DEPENDS "${CRAFTKNIGHT_UPSTREAM_LAUNCHER_UI}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_launcher_ui.py"
    COMMENT "Generating Craftknight's console-style game page layout"
    VERBATIM)
target_sources(CraftknightReforged_launcher PRIVATE
    "${CRAFTKNIGHT_GENERATED_LAUNCHER_UI}")
target_include_directories(CraftknightReforged_launcher PRIVATE
    "${RECOMP_UI_ROOT}/src/common/backends/imgui")
target_compile_definitions(CraftknightReforged_launcher PRIVATE
    CRAFTKNIGHT_GAME_HUB_LAYOUT=1)


# Per-game launcher skin. recomp-ui reads the theme from assets/theme_game.ini.
# Optional art stays local to the build; no copyrighted game images are bundled.
set(CRAFTKNIGHT_LAUNCHER_THEME
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/theme_game.ini"
    CACHE FILEPATH "Per-game launcher color overrides")
set(CRAFTKNIGHT_LAUNCHER_BOXART "" CACHE FILEPATH
    "Optional local 24-bit/32-bit TGA for the launcher game card")
# Drop the supplied cover here to have CMake pick it up automatically. The
# artwork itself is deliberately not bundled in the public repository.
if("${CRAFTKNIGHT_LAUNCHER_BOXART}" STREQUAL "")
    set(_craftknight_default_boxart
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/launcher/SummonNight2_BoxArt.tga")
    if(EXISTS "${_craftknight_default_boxart}")
        set(CRAFTKNIGHT_LAUNCHER_BOXART "${_craftknight_default_boxart}")
    endif()
endif()
set(CRAFTKNIGHT_LAUNCHER_BRAND "" CACHE FILEPATH
    "Optional local 32-bit TGA for the launcher game mark")

if(NOT "${CRAFTKNIGHT_LAUNCHER_THEME}" STREQUAL "")
    if(NOT EXISTS "${CRAFTKNIGHT_LAUNCHER_THEME}")
        message(FATAL_ERROR "Launcher theme not found: ${CRAFTKNIGHT_LAUNCHER_THEME}")
    endif()
    add_custom_command(TARGET CraftknightReforged POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "$<TARGET_FILE_DIR:CraftknightReforged>/assets"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${CRAFTKNIGHT_LAUNCHER_THEME}"
                "$<TARGET_FILE_DIR:CraftknightReforged>/assets/theme_game.ini"
        COMMENT "Staging Craftknight's game-specific launcher theme"
        VERBATIM)
endif()

function(craftknight_resolve_launcher_tga input_variable output_variable label)
    set(_input "${${input_variable}}")
    set(_resolved "")
    if(NOT "${_input}" STREQUAL "")
        if(IS_ABSOLUTE "${_input}")
            set(_resolved "${_input}")
        else()
            get_filename_component(_resolved "${_input}" ABSOLUTE
                BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        endif()
        if(NOT EXISTS "${_resolved}")
            message(FATAL_ERROR "${label} file not found: ${_resolved}")
        endif()
        get_filename_component(_extension "${_resolved}" EXT)
        string(TOLOWER "${_extension}" _extension)
        if(NOT _extension STREQUAL ".tga")
            message(FATAL_ERROR "${label} must be a TGA file: ${_resolved}")
        endif()
    endif()
    set(${output_variable} "${_resolved}" PARENT_SCOPE)
endfunction()

craftknight_resolve_launcher_tga(
    CRAFTKNIGHT_LAUNCHER_BOXART _craftknight_launcher_boxart "Launcher box art")
craftknight_resolve_launcher_tga(
    CRAFTKNIGHT_LAUNCHER_BRAND _craftknight_launcher_brand "Launcher brand mark")

if(NOT "${_craftknight_launcher_boxart}" STREQUAL "")
    add_custom_command(TARGET CraftknightReforged POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "$<TARGET_FILE_DIR:CraftknightReforged>/assets/img"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${_craftknight_launcher_boxart}"
                "$<TARGET_FILE_DIR:CraftknightReforged>/assets/img/boxart.tga"
        COMMENT "Staging local Craftknight launcher box art"
        VERBATIM)
endif()

if(NOT "${_craftknight_launcher_brand}" STREQUAL "")
    add_custom_command(TARGET CraftknightReforged POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "$<TARGET_FILE_DIR:CraftknightReforged>/assets/img"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${_craftknight_launcher_brand}"
                "$<TARGET_FILE_DIR:CraftknightReforged>/assets/img/brand_game.tga"
        COMMENT "Staging local Craftknight launcher brand mark"
        VERBATIM)
endif()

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
    "${GBARECOMP_ROOT}/src/runtime"
    "${RECOMP_UI_ROOT}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/src/third_party")

# Separate experimental application. This target recompiles the same game
# configuration into its own executable and links the remaster host only here.
# It is OFF by default; normal builds produce only the stable Original Mode app.
option(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP
    "Build the separate Experimental Remaster application" OFF)

if(CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP)
    # Keep generated font data target-local as well: CMake generators should
    # not have two executable targets claiming the same generated output.
    set(REMASTER_UI_FONT_HEADER
        "${CMAKE_CURRENT_BINARY_DIR}/remaster-ui-generated/jersey15_ttf.h")
    add_custom_command(OUTPUT "${REMASTER_UI_FONT_HEADER}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory
                "${CMAKE_CURRENT_BINARY_DIR}/remaster-ui-generated"
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_file.py"
                "${CMAKE_CURRENT_SOURCE_DIR}/third_party/jersey15/jersey15.ttf"
                "${REMASTER_UI_FONT_HEADER}" kJersey15
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/jersey15/jersey15.ttf"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_file.py"
        VERBATIM)

    gbarecomp_add_game(CraftknightRemaster
        CONFIG game.toml
        WINDOW_TITLE "Craftknight Reforged - Experimental Remaster"
        SOURCES src/remaster/main.cpp src/game_config.cpp
                ${CRAFTKNIGHT_COMMON_TITLE_SOURCES}
                src/remaster/host/remaster_mode.cpp
                src/remaster/field_runtime.cpp)

    target_sources(CraftknightRemaster PRIVATE "${REMASTER_UI_FONT_HEADER}")
    target_include_directories(CraftknightRemaster PRIVATE
        src src/ui src/remaster
        "${CMAKE_CURRENT_BINARY_DIR}/remaster-ui-generated"
        "${GBARECOMP_ROOT}/src/runtime"
        "${RECOMP_UI_ROOT}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/src/third_party")
    target_compile_definitions(CraftknightRemaster PRIVATE
        CRAFTKNIGHT_EXPERIMENTAL_REMASTER_APP=1)

    # Both applications must use the same Craftknight launcher composition.
    # Reuse the generated translation unit; never edit the recomp-ui submodule.
    target_sources(CraftknightRemaster_launcher PRIVATE
        "${CRAFTKNIGHT_GENERATED_LAUNCHER_UI}")
    target_include_directories(CraftknightRemaster_launcher PRIVATE
        "${RECOMP_UI_ROOT}/src/common/backends/imgui")
    target_compile_definitions(CraftknightRemaster_launcher PRIVATE
        CRAFTKNIGHT_GAME_HUB_LAYOUT=1)

    # Stage the same title theme and optional user-supplied artwork beside
    # the independent remaster executable.
    if(NOT "${CRAFTKNIGHT_LAUNCHER_THEME}" STREQUAL "")
        add_custom_command(TARGET CraftknightRemaster POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "$<TARGET_FILE_DIR:CraftknightRemaster>/assets"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${CRAFTKNIGHT_LAUNCHER_THEME}"
                    "$<TARGET_FILE_DIR:CraftknightRemaster>/assets/theme_game.ini"
            COMMENT "Staging the shared Craftknight launcher theme for Remaster"
            VERBATIM)
    endif()

    if(NOT "${_craftknight_launcher_boxart}" STREQUAL "")
        add_custom_command(TARGET CraftknightRemaster POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "$<TARGET_FILE_DIR:CraftknightRemaster>/assets/img"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${_craftknight_launcher_boxart}"
                    "$<TARGET_FILE_DIR:CraftknightRemaster>/assets/img/boxart.tga"
            COMMENT "Staging local launcher box art for Remaster"
            VERBATIM)
    endif()

    if(NOT "${_craftknight_launcher_brand}" STREQUAL "")
        add_custom_command(TARGET CraftknightRemaster POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "$<TARGET_FILE_DIR:CraftknightRemaster>/assets/img"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "${_craftknight_launcher_brand}"
                    "$<TARGET_FILE_DIR:CraftknightRemaster>/assets/img/brand_game.tga"
            COMMENT "Staging local launcher brand art for Remaster"
            VERBATIM)
    endif()
endif()

# Pixel filtering remains nearest-neighbour in the native PC renderer.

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

# Isolated presentation contract for the experimental remaster.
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
