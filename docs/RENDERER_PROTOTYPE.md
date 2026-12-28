# Experimental 2.5D renderer prototype

## Status

A standalone CPU reference renderer exists under `src/remaster/software_renderer.*`.
It is compiled only by the dedicated experimental CMake subproject and is not
linked into `CraftknightReforged`. Original Mode continues to use the existing
GBA PPU and host renderer.

## Supported features

- Orthographic elevated 3/4 camera by default; perspective remains an option.
- Triangle mesh rasterization with a per-pixel depth buffer.
- Ambient plus directional diffuse lighting.
- Native pixel sprites drawn in exact integer texel blocks with nearest-neighbor
  sampling and unchanged RGBA source colors.
- Sprite depth testing against environment geometry, so walls can cover
  characters.
- Validation of camera basis, projection parameters, render-target limits,
  sprite buffers, and mesh indices.
- PPM output for deterministic visual inspection.

The orthographic camera keeps the world scale stable with distance, which is
important for tile-based RPG navigation and the visual references supplied for
this remaster. Sprites are still aligned by a world-space foot anchor and
expanded into square pixel blocks.

## Build and run standalone

```sh
cmake -S src/remaster -B build/remaster-prototype -DCMAKE_BUILD_TYPE=Release
cmake --build build/remaster-prototype --target CraftknightRemasterPrototypeCheck CraftknightRemasterRenderBlockout
```

The blockout output is
`build/remaster-prototype/remaster-blockout.ppm`. When building from the root
project, set `CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER=ON`; the option
defaults to OFF and does not add the prototype to the stable game executable.

## Current verification

The standalone CMake project builds the core library, contract tests, software
renderer tests, and blockout application. The renderer test suite checks exact
sprite pixel blocks, environment occlusion, invalid geometry/cameras, fixed
orthographic size across depth, and the optional perspective projection.

The synthetic town blockout contains a tile-aligned grass/stone ground, two
buildings with roofs and doors, a low wall, trees, a water feature, and three
temporary debug sprites. Its camera is elevated and rotated diagonally to show
both the map layout and building side faces, rather than a flat front-facing view. These are placeholders, not game assets or a
reconstruction of an actual Summon Night room.

## Known limitations

- This is a CPU reference backend for algorithm validation, not the final
  accelerated in-game renderer.
- It has no SDL/window/context integration, map/scene importer, texture
  materials, dynamic shadow maps, particles, weather, or final color pipeline.
- Contact shadows are not yet implemented; environment lighting is currently
  a simple per-triangle ambient/directional calculation.
- Sprite size is an authored integer scale and screen position comes from the
  projected foot anchor. Per-pixel occlusion masks and exact world-to-screen
  mapping from live game coordinates still need implementation.
- Triangles crossing the near plane are skipped rather than clipped. Scene
  authoring/validation must keep prototype geometry in front of the near plane
  until clipping is added.
- No Summon Night asset or scene data is included. A live capture from the
  player's own session is required before the real town scene can be rebuilt.
