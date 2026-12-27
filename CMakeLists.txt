cmake_minimum_required(VERSION 3.20)
project(CraftknightReforged VERSION 0.0.1 LANGUAGES C CXX)

set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp" CACHE PATH "Shared engine")
set(GBARECOMP_ROM "${CMAKE_CURRENT_SOURCE_DIR}/roms/swordcraft2_usa.gba" CACHE FILEPATH "Your own ROM dump")
include("${GBARECOMP_ROOT}/cmake/GbaGame.cmake")

gbarecomp_add_game(CraftknightReforged
    CONFIG game.toml
    WINDOW_TITLE "Craftknight Reforged"
    SOURCES src/main.cpp)
