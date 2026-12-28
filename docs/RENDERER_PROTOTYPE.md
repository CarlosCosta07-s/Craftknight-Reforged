# Experimental 2.5D renderer prototype

## Status

A standalone CPU reference renderer exists under src/remaster/software_renderer.*.
It is compiled only by the dedicated experimental CMake subproject and is not
linked into CraftknightReforged. Original Mode continues to use the existing
GBA PPU and host renderer.

## Camera follows the original game

Exploration uses a cardinal **top-down** camera profile. Screen X remains aligned
with the original map X axis, and screen-up remains aligned with map north. The
camera has only a mild elevation to reveal the vertical faces of 3D walls and
buildings; it does not rotate the map diagonally or impose an isometric view.
The exact pitch, zoom, camera target and viewport bounds must be calibrated
against a live capture from the actual game before authoring the first real area.

Combat has a separate **side-scrolling** camera profile because original battles
use a lateral 2D composition. Menus and dialogue remain their own 2D layers.
Do not use one generic camera for every scene.

The two initial profile presets are a starting point for renderer testing, not
claimed measurements of the original GBA camera. A live capture remains the
source of truth for final calibration.

## Sprites are world-space textures

A sprite is a RGBA texture applied to a camera-facing quad in 3D world space.
Its foot position is a world coordinate, and its width/height are measured in
world units. The renderer projects the textured quad and depth-tests its pixels
against the environment.

Texture coordinates use nearest-neighbor sampling only. No bilinear sampling,
xBR, ScaleFX, blur or edge rounding is applied. Alpha is respected; optional
horizontal/vertical flip flags preserve the source OAM transform. Each animated
frame can be supplied as a new texture while retaining the same world anchor
and dimensions. This lets the original character art remain unchanged while
buildings, trees and props gain real geometry and depth.

## Supported renderer features

- Orthographic and perspective projection.
- Cardinal top-down overworld and side-scrolling battle camera profiles.
- Original map axes preserved during exploration; no forced diagonal/isometric rotation.
- Triangle mesh rasterization with a per-pixel depth buffer.
- Ambient plus directional diffuse environment lighting.
- RGBA sprite textures mapped to camera-facing world-space quads with foot anchors and world dimensions.
- Perspective-correct UV interpolation for perspective scenes.
- Nearest-neighbor texture sampling and transparent texels.
- Depth-tested sprite/environment composition.
- Horizontal and vertical texture flips.
- PPM output for deterministic visual inspection.

## Build and run standalone

    cmake -S src/remaster -B build/remaster-prototype -DCMAKE_BUILD_TYPE=Release
    cmake --build build/remaster-prototype --target CraftknightRemasterPrototypeCheck CraftknightRemasterRenderBlockout

The blockout output is build/remaster-prototype/remaster-blockout.ppm. The root
project option CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER defaults to OFF.

## Known limitations

- CPU reference backend only; not the final accelerated in-game renderer.
- Not connected to SDL/window/context or the game's runtime.
- Does not yet parse the live GBA map, OAM or animation state automatically.
- No normal maps, physically based materials, dynamic shadow maps, particles,
  weather, or final color pipeline.
- Sprite billboard orientation is camera-facing for the current 2.5D prototype.
  Directional character facing must be selected from the original game's active
  sprite animation/frame data.
- Geometry crossing the near plane is skipped rather than clipped.
- Debug town geometry and sprite textures are synthetic placeholders, not game
  assets and not a reconstruction of a real Summon Night area.

## Validation

Renderer tests check RGBA texel preservation, nearest sampling, texture flips,
sprite occlusion, invalid texture/mesh/camera rejection, orthographic and
perspective projection, and original-scene camera profiles.
