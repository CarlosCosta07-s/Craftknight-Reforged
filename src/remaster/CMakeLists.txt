cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(CraftknightExperimentalRemaster LANGUAGES CXX)
endif()
add_library(CraftknightRemasterPrototype STATIC remaster_contract.cpp software_renderer.cpp gba_sprite_catalog.cpp surface_shading.cpp remaster_texture_catalog.cpp remaster_sprite_animation.cpp remaster_gameplay_animation_bridge.cpp remaster_gameplay_memory_state.cpp remaster_tilemap.cpp remaster_scene_builder.cpp remaster_scene_preview_config.cpp)
target_include_directories(CraftknightRemasterPrototype PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(CraftknightRemasterPrototype PUBLIC cxx_std_20)
add_executable(CraftknightRemasterContractTests "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_contract_test.cpp")
target_link_libraries(CraftknightRemasterContractTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterRendererTests "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/software_renderer_test.cpp")
target_link_libraries(CraftknightRemasterRendererTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightGbaSpriteCatalogTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/gba_sprite_catalog_test.cpp")
target_link_libraries(CraftknightGbaSpriteCatalogTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightSurfaceShadingTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/surface_shading_test.cpp")
target_link_libraries(CraftknightSurfaceShadingTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterTextureCatalogTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_texture_catalog_test.cpp")
target_link_libraries(CraftknightRemasterTextureCatalogTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterSpriteAnimationTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_sprite_animation_test.cpp")
target_link_libraries(CraftknightRemasterSpriteAnimationTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterGameplayAnimationBridgeTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_gameplay_animation_bridge_test.cpp")
target_link_libraries(CraftknightRemasterGameplayAnimationBridgeTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterGameplayMemoryStateTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_gameplay_memory_state_test.cpp")
target_link_libraries(CraftknightRemasterGameplayMemoryStateTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterTilemapTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_tilemap_test.cpp")
target_link_libraries(CraftknightRemasterTilemapTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterSceneBuilderTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_scene_builder_test.cpp")
target_link_libraries(CraftknightRemasterSceneBuilderTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterScenePreviewConfigTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_scene_preview_config_test.cpp")
target_link_libraries(CraftknightRemasterScenePreviewConfigTests PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterScenePreview
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/remaster_scene_preview.cpp")
target_link_libraries(CraftknightRemasterScenePreview PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterFieldPreview
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/remaster_field_preview.cpp")
target_link_libraries(CraftknightRemasterFieldPreview PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightRemasterBlockout "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/remaster_blockout_demo.cpp")
target_link_libraries(CraftknightRemasterBlockout PRIVATE CraftknightRemasterPrototype)
add_executable(CraftknightFieldRuntimeTests
    "${CMAKE_CURRENT_SOURCE_DIR}/field_runtime.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/field_runtime_test.cpp")
target_include_directories(CraftknightFieldRuntimeTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_features(CraftknightFieldRuntimeTests PRIVATE cxx_std_17)
# The real-time renderer mixes pixel indices and floats on purpose.
if(NOT MSVC)
    target_compile_options(CraftknightFieldRuntimeTests PRIVATE -Wall -Wextra)
endif()
foreach(target IN ITEMS CraftknightRemasterPrototype CraftknightRemasterContractTests CraftknightRemasterRendererTests CraftknightGbaSpriteCatalogTests CraftknightSurfaceShadingTests CraftknightRemasterTextureCatalogTests CraftknightRemasterSpriteAnimationTests CraftknightRemasterGameplayAnimationBridgeTests CraftknightRemasterGameplayMemoryStateTests CraftknightRemasterTilemapTests CraftknightRemasterSceneBuilderTests CraftknightRemasterScenePreviewConfigTests CraftknightRemasterScenePreview CraftknightRemasterFieldPreview CraftknightRemasterBlockout)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
    endif()
endforeach()
enable_testing()
add_executable(CraftknightRemasterCameraTests
    "${CMAKE_CURRENT_SOURCE_DIR}/../../tests/remaster_camera_test.cpp")
target_include_directories(CraftknightRemasterCameraTests PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/host")
target_compile_features(CraftknightRemasterCameraTests PRIVATE cxx_std_17)
if(NOT MSVC)
    target_compile_options(CraftknightRemasterCameraTests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME CraftknightFieldRuntimeTests COMMAND CraftknightFieldRuntimeTests)
add_test(NAME CraftknightRemasterCameraTests COMMAND CraftknightRemasterCameraTests)
add_test(NAME CraftknightRemasterContractTests COMMAND CraftknightRemasterContractTests)
add_test(NAME CraftknightRemasterRendererTests COMMAND CraftknightRemasterRendererTests)
add_test(NAME CraftknightGbaSpriteCatalogTests COMMAND CraftknightGbaSpriteCatalogTests)
add_test(NAME CraftknightSurfaceShadingTests COMMAND CraftknightSurfaceShadingTests)
add_test(NAME CraftknightRemasterTextureCatalogTests COMMAND CraftknightRemasterTextureCatalogTests)
add_test(NAME CraftknightRemasterSpriteAnimationTests COMMAND CraftknightRemasterSpriteAnimationTests)
add_test(NAME CraftknightRemasterGameplayAnimationBridgeTests COMMAND CraftknightRemasterGameplayAnimationBridgeTests)
add_test(NAME CraftknightRemasterGameplayMemoryStateTests COMMAND CraftknightRemasterGameplayMemoryStateTests)
add_test(NAME CraftknightRemasterTilemapTests COMMAND CraftknightRemasterTilemapTests)
add_test(NAME CraftknightRemasterSceneBuilderTests COMMAND CraftknightRemasterSceneBuilderTests)
add_test(NAME CraftknightRemasterScenePreviewConfigTests COMMAND CraftknightRemasterScenePreviewConfigTests)
add_custom_target(CraftknightRemasterPrototypeCheck
    COMMAND "${CMAKE_CTEST_COMMAND}" --output-on-failure
    DEPENDS CraftknightRemasterCameraTests CraftknightFieldRuntimeTests CraftknightRemasterContractTests CraftknightRemasterRendererTests CraftknightGbaSpriteCatalogTests CraftknightSurfaceShadingTests CraftknightRemasterTextureCatalogTests CraftknightRemasterSpriteAnimationTests CraftknightRemasterGameplayAnimationBridgeTests CraftknightRemasterGameplayMemoryStateTests CraftknightRemasterTilemapTests CraftknightRemasterSceneBuilderTests CraftknightRemasterScenePreviewConfigTests
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    COMMENT "Running isolated remaster safety and software-renderer tests" VERBATIM)
add_custom_target(CraftknightRemasterRenderBlockout
    COMMAND $<TARGET_FILE:CraftknightRemasterBlockout> "${CMAKE_BINARY_DIR}/remaster-blockout.ppm"
    DEPENDS CraftknightRemasterBlockout
    COMMENT "DEBUG ONLY: rendering synthetic placeholder blockout; not remaster art" VERBATIM)
