# Experimental 2.5D renderer prototype

## Status

A standalone CPU reference renderer exists under src/remaster/software_renderer.*.
It is compiled only by the dedicated experimental CMake subproject and is not
linked into CraftknightReforged. Original Mode continues to use the existing
GBA PPU and host renderer.

## Camera follows the original game

Exploration uses a fixed cardinal **top-down** camera profile. Screen X remains
aligned with the original map X axis, and screen-up remains aligned with map
north. A long-lens perspective adds restrained depth and scale variation to
3D walls/buildings while preserving map alignment; the camera does not orbit
freely or impose a diagonal isometric view. The exact elevation, lens,
camera target and viewport bounds still require calibration against a live
capture from the actual game before authoring the first real area.

Combat has a separate **side-scrolling** camera profile because original battles
use a lateral 2D composition. Menus and dialogue remain their own 2D layers.
Do not use one generic camera for every scene.

The two initial profile presets are a starting point for renderer testing, not
claimed measurements of the original GBA camera. A live capture remains the
source of truth for final calibration.

## Experimental Remaster fixed top-down HD-2D camera

The real-time field renderer uses a presentation-only camera rig in
`src/remaster/host/remaster_camera.h`. Its direction is fixed to the original
cardinal map axes and its elevation remains fixed at the existing 40-degree
baseline. It does not orbit around the player: a modernized HD-2D image comes
from a long-lens perspective projection, reconstructed 3D depth and stable
following—not from rotating or interactively scaling the map.

- **Composition:** screen-right stays aligned with the original map X axis and
  screen-up stays aligned with map north. The fixed top-down angle preserves
  the original exploration read while allowing building faces and terrain
  height to contribute depth.
- **Perspective:** the live Remaster host uses a long-lens distance of 180
  scene units. Triangle UVs and depth are perspective-correct; world sprites
  scale from their projected foot position while retaining nearest-neighbor
  pixels. The original 2D HUD remains at native screen-space size.
- **Following:** the host camera smoothly follows the authoritative GBA scroll
  with a two-map-pixel dead zone. Large scroll discontinuities snap instead
  of dragging the previous room's camera across a transition.
- **Controls:** camera framing is fixed. There is no user zoom, reset,
  orbit or right-stick camera control; mouse, wheel, keyboard and controller
  inputs are left to the game's own controls.
- **Framing:** the scene uses one calibrated composition per camera profile.
  It does not dynamically magnify or shrink the map, so walkable routes and
  scene edges remain consistent while the player moves.
- **Isolation:** this camera is compiled only into `CraftknightRemaster`.
  It is suspended while native menus are open and never writes game memory,
  changes collision, or alters Original Mode controls.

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

## Importing original GBA sprite textures

The existing capture utilities can export regular tiled OBJ sprites as
individual unflipped RGBA textures, retaining OAM flip flags as metadata:

```sh
python tools/capture_gba_ui_state.py --label town-player-idle --include-ewram
python tools/render_gba_ui_capture.py build/ui-captures/town-player-idle.json --export-obj-catalog
```

This writes a local `town-player-idle.objtex` file in the rendered capture
directory. The binary format is `SNOBJTX1`: capture dimensions plus one record
per visible regular OBJ, containing OAM index, signed screen position, texture
dimensions, source tile, object mode, priority, color depth, palette bank,
horizontal/vertical flip flags, and raw RGBA texels. The source texture is not
pre-flipped; the remaster applies OAM flips through its UVs.

The C++ bridge in `gba_sprite_catalog.*` loads this file into
`GbaSpriteCatalog`. `instantiate_gba_sprites` converts all regular OBJ records
into `PixelSprite` world-texture instances using an explicit
`ScreenWorldMapping` supplied by the scene. The mapping requires the world
point corresponding to screen pixel (0,0), the world displacement per screen
pixel on both axes, and one shared scalar of world units per source sprite texel so the sprite is never stretched. Calibrate it from
the original scene/camera and map scroll; the importer never guesses it.
Feeding raw OAM screen coordinates directly as map coordinates would misplace
sprites.

Integration shape (mapping values below are placeholders, not game calibration):

```cpp
GbaSpriteCatalog catalog;
std::string error;
if (!load_gba_sprite_catalog("build/ui-captures/town-player-idle-rendered/town-player-idle.objtex",
                             &catalog, &error)) {
    // Keep Original Mode; do not present a partially reconstructed scene.
}

ScreenWorldMapping mapping; // Fill from the validated scene/camera calibration.
std::vector<PixelSprite> world_sprites;
if (instantiate_gba_sprites(catalog, mapping, &world_sprites, &error)) {
    scene.sprites.insert(scene.sprites.end(), world_sprites.begin(), world_sprites.end());
}
```

Only normal regular OBJ are exported into the opaque RGBA catalog. Semi-
transparent OBJ are skipped there until the original GBA blend coefficients
are reproduced; affine OBJ are also not included yet. A catalog is one frame
snapshot, not a complete animation. Capture multiple moments and correlate
OAM/tile/palette identities to reconstruct animation frame sets locally.
Keep all catalogs and extracted textures under `build/`, never in Git.

## Original-art-only asset rule

The final remaster must use only art extracted from the user's verified Summon Night ROM/captures. Any new normal/bump/emissive/occlusion texture must be derived from a named original asset. New geometry must reconstruct visible game objects and map data. Eastward contributes techniques only; external game art, stock textures, downloaded models and AI-generated substitute art are prohibited. The synthetic blockout demo is debug-only and must not ship.

## Eastward-inspired material reference module

`surface_shading.*` is now called by the CPU mesh rasterizer for every visible triangle fragment. Mesh vertices carry UVs, normals and tangent frames; each triangle selects a `SurfaceMaterial` by index. The shader samples original-art albedo and tangent normal maps with nearest-neighbor filtering, then applies directional/local lighting, emissive contribution and distance fog. Pixel sprites remain a separate nearest-sampled texture pass and are not softened by the material shader. The planned GPU implementation will reproduce this contract with a G-buffer/deferred-lighting pass. See [EASTWARD_TECHNICAL_ADAPTATION.md](EASTWARD_TECHNICAL_ADAPTATION.md).

## Supported renderer features

- Orthographic and perspective projection.
- Cardinal top-down overworld and side-scrolling battle camera profiles.
- Original map axes preserved during exploration; no forced diagonal/isometric rotation.
- Triangle mesh rasterization with a per-pixel depth buffer.
- Per-vertex UV, normal, tangent and bitangent attributes.
- Per-triangle surface-material selection.
- Nearest-sampled albedo and tangent-normal maps evaluated per fragment.
- Directional and point lighting, emissive contribution and distance fog on mesh surfaces.
- Original RGBA sprite textures on camera-facing world-space quads with foot anchors and nearest sampling.
- Screen-to-ground mapping accepts anisotropic/oblique calibrated axes; source sprite texel scale remains a separate uniform world-space scalar.
- `SNRTX001 v2` texture catalog reader for original BG albedo, palette-specific BG tiles and regular OBJ pixels, including signed OAM screen coordinates.
- `SNTMAP01 v2` tilemap reader that resolves captured cells to exact BG tile/palette assets and retains BG priority.
- Flat BG tilemap mesh generation with caller-supplied world origin, tile X/Y basis and front normal.
- Calibrated scene builder that assembles BG meshes and captured OBJ sprites into one CPU `Scene`.
- Standalone `CraftknightRemasterScenePreview` executable: loads validated `.snrtx`/`.sntm` catalogs plus a strict calibration file, assembles the scene and writes a local PPM preview.
- Unified depth/composition buffer: real camera depth wins first; equal-depth fragments use GBA priority, OBJ-over-BG tie, and OAM/BG index order.
- Transparent cells omitted; horizontal/vertical tile flips preserved through UV coordinates.
- Perspective-correct UV interpolation, alpha testing and depth-tested sprite/environment composition.
- Triangle geometry crossing the camera near plane is clipped with interpolated position, UV, normal and tangent data.
- PPM output for deterministic visual inspection.


## Build and run standalone

    cmake -S src/remaster -B build/remaster-prototype -DCMAKE_BUILD_TYPE=Release
    cmake --build build/remaster-prototype --target CraftknightRemasterPrototypeCheck

The optional `CraftknightRemasterRenderBlockout` target creates a synthetic
placeholder image for renderer debugging only. It is not approved remaster
art, must not be used as a target reference, and must not be shipped. The root
project option CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER defaults to OFF.

## Integrated validation

The dedicated GitHub Actions reference-test workflow passed on commit
`01cfa4f36687f40add030e3a2f2ae362b5e54932`:

- The isolated C++20 CMake project configured and built successfully.
- All nine CTest suites passed, including the calibrated preview-config
  parser and scene builder.
- All 111 Python asset/capture/provenance/texture-packing/preview-comparison tests passed.
- Renderer regressions verify OBJ-over-BG on equal numeric priority, OAM/BG
  index tie order, and true 3D camera depth taking precedence over the 2D key.
- Sprite placement tests allow anisotropic/non-orthogonal
  screen-to-ground basis vectors while preserving a separate square texel
  scale for the original camera-facing character sprites.
- The preview comparison tool enlarges the original screenshot by
  nearest-neighbor, rejects aspect-ratio mismatch and writes side-by-side
  output only below ignored `build/`.

This validates the isolated CPU renderer and resource pipeline only. It does
not mean the renderer is connected to the game window, a complete room has been
reconstructed, or a GPU/deferred backend is available.


## Known limitations

- CPU reference backend only; not the final accelerated in-game renderer.
- Not connected to SDL/window/context or the game's runtime. The preview
  executable is an offline CPU tool, not a live presentation path.
- No calibration is inferred: camera target/height, each BG plane basis, sprite
  screen origin/axes and world-units-per-texel must come from measured captures.
- The sprite catalog bridge parses captured regular OBJ textures/OAM metadata, but does not yet parse the live GBA map or animation state automatically. A local scene-manifest builder registers capture-derived BG/OBJ images and hashes the screenshot, raw VRAM, palette, OAM, IO and render metadata. The `SNRTX001` packer/loader bridges those verified RGBA files into C++ materials and sprites; calibrated world placement is still supplied by the scene builder.
- The `SNTMAP01 v2` companion file preserves the captured BG tilemap,
  source-tile indices and hardware BG priority. `remaster_tilemap.*` builds
  a flat grid mesh only after an explicit world origin, tile X/Y basis and
  front normal are supplied. `remaster_scene_builder.*` assembles validated
  BG layers and OAM sprites, but still requires a calibrated mapping for every
  BG plane and the sprite screen grid. The capture is not proof of the complete
  streamed world map.
- Equal-depth BG/OBJ composition follows GBA priority rules. The renderer still
  treats actual 3D camera depth as primary, so scene geometry must be calibrated
  to represent real foreground/background occlusion.
- CPU material shading is now integrated with the mesh rasterizer, but no GPU
  G-buffer/deferred renderer exists yet. There are no dynamic shadow maps,
  volumetric effects, particles, weather simulation, or final color pipeline.
- Sprite billboard orientation is camera-facing for the current 2.5D prototype.
  Directional character facing must be selected from the original game's active
  sprite animation/frame data.
- The tilemap mesh is flat. Wall/roof/prop volume, vertical occlusion and the
  3D reconstruction of scene objects still require verified original captures.
- Debug town geometry and sprite textures are synthetic placeholders, not game
  assets and not a reconstruction of a real Summon Night area.

## Validation

Renderer tests now also exercise per-triangle material selection, exact albedo
texel sampling through mesh UVs, tangent-normal response to directional light,
and invalid material-index rejection. Existing sprite tests check RGBA texel
preservation, nearest sampling, texture flips, sprite occlusion, invalid
texture/mesh/camera rejection, both projections and original-scene camera profiles. The sprite catalog
test checks binary import, OAM metadata, exact source texels, screen-to-world
mapping, invalid calibration, truncation and trailing-byte rejection.
