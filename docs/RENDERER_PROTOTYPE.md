# Experimental 2.5D renderer prototype

## Status

A first CPU reference renderer exists under src/remaster/software_renderer.*.
It is compiled only by the dedicated experimental CMake subproject and is not
linked into CraftknightReforged. Original Mode continues to use the existing
GBA PPU and host renderer.

## Capabilities demonstrated

- Perspective camera projection.
- Triangle mesh rasterization with a per-pixel depth buffer.
- Basic ambient plus directional diffuse lighting.
- Pixel sprites drawn in authored integer texel blocks with nearest-neighbor
  sampling and unchanged RGBA source colors.
- Sprite depth testing against the environment so a nearer wall can cover a
  character.
- Validation of render-target limits, camera basis, sprite buffer sizes, and
  mesh indices.
- PPM output for deterministic visual inspection.

## Build and run standalone

    cmake -S src/remaster -B build/remaster-prototype -DCMAKE_BUILD_TYPE=Release
    cmake --build build/remaster-prototype --target CraftknightRemasterPrototypeCheck CraftknightRemasterRenderBlockout

The blockout output is build/remaster-prototype/remaster-blockout.ppm.
When building it as part of the root project, set
CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER=ON; this option defaults
to OFF and does not add the prototype to the stable game executable.

## Current verification

The standalone CMake project builds the core library, contract tests, software
renderer tests, and blockout application. Both CTest suites passed in the
development environment. The software-renderer test binary also passed an
AddressSanitizer/UndefinedBehaviorSanitizer run.

The test scene currently contains 67 visible/submitted triangles and two
temporary debug sprites. These are synthetic placeholders and are not extracted
game assets or a reconstruction of an actual room.

## Known limitations

- This is a CPU reference backend for algorithm validation, not the final
  accelerated in-game renderer.
- It has no SDL/window/context integration, map/scene importer, texture
  materials, dynamic shadow maps, particles, weather, or final color pipeline.
- Sprite size is an authored integer scale and screen position is derived from
  the projected foot anchor. Sprite depth is sampled at that anchor; more
  accurate per-pixel occlusion masks and world-to-screen projection from actual
  game coordinates still need to be implemented.
- Triangles crossing the near plane are skipped instead of clipped. The scene
  authoring/validation layer must keep prototype geometry inside the valid view
  until clipping is added.
- No Summon Night asset or scene data is included. A live capture from the
  player's own game session is required before the actual town scene can be
  reconstructed.
