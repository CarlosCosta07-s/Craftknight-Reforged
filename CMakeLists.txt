cmake_minimum_required(VERSION 3.20)
project(CraftknightReforged VERSION 0.0.1 LANGUAGES C CXX)

set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp" CACHE PATH "Shared engine")
set(GBARECOMP_ROM "${CMAKE_CURRENT_SOURCE_DIR}/roms/swordcraft2_usa.gba" CACHE FILEPATH "Your own ROM dump")

# Optional host-side pixel-art enhancement filters (xBR and ScaleFX).
# They do not modify the ROM, guest memory, or original game assets.
set(GBARECOMP_ENABLE_PIXEL_FILTERS ON CACHE BOOL "Craftknight pixel smoothing filters" FORCE)

include("${GBARECOMP_ROOT}/cmake/GbaGame.cmake")

gbarecomp_add_game(CraftknightReforged
    CONFIG game.toml
    WINDOW_TITLE "Craftknight Reforged"
    SOURCES src/main.cpp)

# User-selectable, opt-in image smoothing in the launcher's Mods page.
gbarecomp_target_pixel_smoothing(CraftknightReforged
    PACKAGE craftknight.display-enhancements
    FEATURE pixel-smoothing
    PLUGIN craftknight.pixel-smoothing)
