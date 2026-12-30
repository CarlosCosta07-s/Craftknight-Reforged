# First vertical slice — outdoor town prototype

## Scope

The first target is one outdoor town scene from the player's own verified copy of **Summon Night: Swordcraft Story 2**. The exact room/map identifier must be recorded from a live session; do not guess it from a tile atlas or from a screenshot alone.

This prototype belongs exclusively to Experimental Remaster Mode. Original Mode must remain buildable and playable without these files or targets.

## Capture the source scene

1. Build and launch the current original port with the local verified USA ROM.
2. Enable the runtime's read-only TCP diagnostic server (the existing default endpoint is documented in the README).
3. Enter a representative outdoor town scene. Capture a clean frame with the player visible, at least one NPC, building façades, ground/path boundaries, decorative props, and a light source if one exists in that scene.
4. Capture the live graphics state with:

```sh
python tools/capture_gba_ui_state.py --label remaster-town-player-idle --include-ewram
python tools/render_gba_ui_capture.py build/ui-captures/remaster-town-player-idle.json --export-obj-catalog --export-bg-tiles
python tools/build_remaster_capture_manifest.py \
  --capture build/ui-captures/remaster-town-player-idle.json \
  --render build/ui-captures/remaster-town-player-idle-rendered/remaster-town-player-idle.render.json \
  --rom /path/to/your/SummonNight2.gba \
  --out build/remaster-scenes/remaster-town-player-idle/manifest.json
python tools/pack_remaster_textures.py \
  build/remaster-scenes/remaster-town-player-idle/manifest.json \
  --out build/remaster-scenes/remaster-town-player-idle/textures.snrtx \
  --tilemap-out build/remaster-scenes/remaster-town-player-idle/tilemaps.sntm
```

5. Keep the screenshot, VRAM, palettes, OAM, IO registers, EWRAM capture, decoded candidates, `.objtex` catalog, and derived previews in ignored `build/` directories. Never commit the ROM or extracted copyrighted art.


## Ordered animation captures

Use the sequence sampler while the player or an NPC performs one animation:

```sh
python tools/capture_gba_animation_sequence.py \
  --label remaster-town-player-walk --frames 8 --interval-ms 250
```

The tool writes `remaster-town-player-walk-0000.json/png` through the
requested final index, the corresponding raw VRAM/palette/OAM/IO files, and
`remaster-town-player-walk.sequence.json`. Each indexed frame includes
SHA-256 hashes for its screenshot, capture manifest and raw memory dumps.
The sequence index records capture duration and UTC timestamp for each
sample. If a later TCP read fails, the index is written with status
`partial` and retains all completed frames.

The interval is a delay after each complete snapshot, not a fixed sampling
frequency and not synchronization to the GBA's refresh cycle. The full
memory read takes time, so do not infer exact animation frame durations from
the interval value. All outputs stay in ignored `build/`; the helper refuses
to overwrite existing sequence files.

Build conservative OAM-slot tracks and render any missing OBJ samples:

```sh
python tools/analyze_gba_animation_sequence.py \
  build/ui-captures/remaster-town-player-walk.sequence.json --render-missing
```

With `--render-missing`, the tool generates the regular OBJ texture export
for captures without a render manifest, reuses complete existing exports, and
refuses to overwrite a directory that contains partial output.

The analyzer verifies the sequence index, every capture manifest, screenshots,
raw memory dumps, render manifests and exported RGBA textures using their
recorded hashes and dimensions. Its output
`remaster-town-player-walk.animation-tracks.json` stores per-frame OAM index,
tile number, color depth, palette bank, dimensions, position, priority and
flips, together with texture paths and hashes when the OBJ is supported.

A track means only that the same OAM hardware slot was present in consecutive
snapshots. Tile/palette/position changes are retained as frame data rather
than used to guess identity. A missing slot breaks the track into a new
segment. This does not identify a semantic character: a character assembled
from multiple OAM entries remains multiple tracks, and no merge is attempted
by visual similarity or proximity. Affine OBJ are absent from the upstream
renderer; semitransparent OBJ metadata is retained, but its texture is not
exported. The report does not infer exact animation timing or interpolate
missing frames.

## C++ animation runtime bridge

Pack the verified tracks for the isolated C++ renderer:

```sh
python tools/pack_gba_animation_tracks.py \
  build/ui-captures/remaster-town-player-walk.animation-tracks.json \
  --rom /path/to/your/SummonNight2.gba \
  --out build/remaster-scenes/remaster-town-player-walk.sna \
  --frame-duration-ms 120
```

The packer requires a complete source sequence and rechecks the USA ROM
SHA-1, capture manifests, screenshots, raw VRAM/palette/OAM/IO dumps, render
manifests and exported texture hashes. Every per-frame observation must match
the original render manifest's OAM slot, tile, dimensions, position, priority,
palette, flips and texture path. Only consecutive regular opaque OBJ tracks
with a texture for every observation are included. Unsupported semitransparent
or affine records are skipped; partial sequences are rejected.

The `--frame-duration-ms` value is supplied explicitly for playback. It is
not copied from `--interval-ms` and must not be interpreted as measured GBA
animation timing. The local binary format is `SNANIM01 v1`; the ROM identity
is embedded and checked again by the C++ loader. Keep the pack under ignored
`build/`.

`src/remaster/remaster_sprite_animation.*` loads the pack, selects an original
sample from elapsed milliseconds, and instantiates a `PixelSprite` through
the caller's calibrated `ScreenWorldMapping`. The helper supports looping or
holding the final sample, preserves RGBA texels, OAM flips, priority and slot
index, and bypasses surface lighting/fog. It does not interpolate between
frames. This is a tested CPU-runtime bridge only: it is not connected to the
game window or the game clock.

### Explicit multi-slot actor assembly

A character can occupy several OAM slots. Grouping is therefore explicit; the
runtime does not infer actor identity from screen proximity, matching palette
or similar textures. Bind the verified track indices to stable runtime sprite
IDs and evaluate the entire actor on one elapsed-time clock:

```cpp
RemasterSpriteAnimationActorDefinition actor;
actor.actor_id = 1;
actor.parts = {{0, 1001}, {1, 1002}}; // track_index, sprite_id

RemasterSpriteAnimationActorPose pose;
if (update_remaster_sprite_animation_actor(
        animation_catalog, actor, elapsed_ms, true,
        scene_mapping, &pose, &error)) {
    apply_remaster_sprite_animation_actor_pose(&scene, pose, &error);
}
```

The actor updater requires every bound track to have the same captured source
frame range and identical per-sample durations. It rejects missing/duplicate
slots, duplicate track bindings, invalid sprite IDs and mismatched timelines
instead of assembling a desynchronized pose. The scene application replaces
the pose's stable sprite IDs and preserves unrelated scene sprites. Track
membership must be established from verified captures; this API does not
recognize a semantic character automatically. It remains an offline CPU
renderer facility, not an in-game actor controller.

## Sprite texture bridge

The capture renderer can export regular OBJ textures in `SNOBJTX1` format.
The remaster C++ bridge loads the catalog and preserves the original source
texture, OAM screen position, dimensions, priority, palette depth and flip
flags. `instantiate_gba_sprites` converts it to world-space sprite textures
using an explicit `ScreenWorldMapping` to translate the captured screen-space
foot anchors into the scene's ground plane.

Calibrate this mapping against the live original scene, its scroll/camera
offset, and known tile-grid positions. Do not assume that OAM X/Y are map
coordinates. The mapping is a per-scene/per-camera calibration.

The initial catalog exports only normal regular OBJ. Semi-transparent OBJ
require correct GBA blend settings; affine OBJ require their matrix transform.
Both remain excluded instead of being approximated incorrectly. A single
capture is one animation instant. Use the ordered capture, OAM-track analysis
and SNANIM01 packing steps above to prepare supported regular OBJ samples for
the isolated C++ player. Do not infer semantic character identity from an
OAM slot alone.

## BG tilemap bridge and flat ground mesh

With `--export-bg-tiles`, the capture renderer exports original 8x8 BG tile
textures as unflipped RGBA PNGs and records each hardware tilemap cell in the
render manifest: tile number, palette bank, horizontal/vertical flip and
captured grid coordinate. Empty/fully transparent tiles remain empty cells.
The manifest builder verifies each tile texture against its source BG/tile/
palette tuple.

The packer writes two local files: `textures.snrtx` (`SNRTX001 v2`)
contains the BG/OBJ pixels and signed OAM screen positions; `tilemaps.sntm`
(`SNTMAP01 v2`) contains the captured grid, scroll, BG priority, VRAM map/
character base offsets and per-cell texture indices. The C++ loaders check
that the embedded USA ROM identity matches and reject cells that point at the
wrong BG, tile, palette or color depth.

`build_remaster_tilemap_mesh` turns only the captured BG cells with visible
source textures into a flat grid-aligned mesh. Its caller must provide a
calibrated world origin, one-tile X/Y vectors and front normal. The sign of
the row direction is explicit; OAM coordinates, scroll offsets and screen
positions are never silently reinterpreted as world coordinates. This builds
a floor/base layer only. It does not create elevations, walls, roofs or props,
and it does not claim that the currently loaded VRAM tilemap is the complete
world map.

`remaster_scene_builder.*` now combines the requested BG tilemap meshes and
captured OBJ sprites into one CPU `Scene`. It applies original BG priority,
OBJ priority, OBJ-over-BG tie rules and OAM/BG index ordering only when camera
depth is equal; true 3D depth remains the primary occlusion rule. The builder
still requires a calibrated world transform for every selected BG layer and
for the OAM screen grid. The screen-to-ground X/Y vectors may be anisotropic
or oblique because of the camera projection; they must be finite and
non-collinear. The separate sprite texel scale is uniform and preserves square
source pixels. No screen coordinate is treated as a world coordinate by
default.

## Offline CPU scene preview

The standalone `CraftknightRemasterScenePreview` target loads the validated
`SNRTX001 v2` and `SNTMAP01 v2` files, builds one CPU `Scene`, and saves a
local PPM. It does not initialize SDL, touch the game's runtime, or change
Original Mode.

Build it with:

```sh
cmake -S src/remaster -B build/remaster-preview -DCMAKE_BUILD_TYPE=Release
cmake --build build/remaster-preview --target CraftknightRemasterScenePreview
```

Create `build/remaster-scenes/remaster-town-player-idle/preview.cfg` with
the following keys. The values below are placeholders: replace every
`CALIBRATE_...` token with measurements from the matching original capture.
The preview parser intentionally rejects these placeholders until replaced.

```ini
width=960
height=640
camera=overworld
camera_target=CALIBRATE_WORLD_X,CALIBRATE_WORLD_Y,CALIBRATE_WORLD_Z
camera_height=CALIBRATE_ORTHOGRAPHIC_HEIGHT
sprite_origin=CALIBRATE_SCREEN_ORIGIN_X,CALIBRATE_SCREEN_ORIGIN_Y,CALIBRATE_SCREEN_ORIGIN_Z
sprite_pixel_x=CALIBRATE_SCREEN_PIXEL_X_X,CALIBRATE_SCREEN_PIXEL_X_Y,CALIBRATE_SCREEN_PIXEL_X_Z
sprite_pixel_y=CALIBRATE_SCREEN_PIXEL_Y_X,CALIBRATE_SCREEN_PIXEL_Y_Y,CALIBRATE_SCREEN_PIXEL_Y_Z
sprite_texel_scale=CALIBRATE_WORLD_UNITS_PER_TEXEL
lighting_direction=CALIBRATE_LIGHT_X,CALIBRATE_LIGHT_Y,CALIBRATE_LIGHT_Z
lighting_ambient=0.8
lighting_diffuse=0.2
bg0.enabled=true
bg0.origin=CALIBRATE_BG0_ORIGIN_X,CALIBRATE_BG0_ORIGIN_Y,CALIBRATE_BG0_ORIGIN_Z
bg0.tile_x=CALIBRATE_BG0_TILE_X_X,CALIBRATE_BG0_TILE_X_Y,CALIBRATE_BG0_TILE_X_Z
bg0.tile_y=CALIBRATE_BG0_TILE_Y_X,CALIBRATE_BG0_TILE_Y_Y,CALIBRATE_BG0_TILE_Y_Z
bg0.normal=CALIBRATE_BG0_NORMAL_X,CALIBRATE_BG0_NORMAL_Y,CALIBRATE_BG0_NORMAL_Z
```

Set `camera=battle` only for a captured side-scrolling combat scene. Repeat
the `bgN.enabled/origin/tile_x/tile_y/normal` fields for each additional
captured BG layer. `sprite_pixel_x` and `sprite_pixel_y` describe the ground-plane
displacement per captured screen pixel. Their lengths may differ because an
elevated camera foreshortens the map's vertical axis. The independent
`sprite_texel_scale` keeps each source sprite texel square in world space.
The two screen basis vectors must be finite and non-collinear; they may
have different lengths and need not be orthogonal. `sprite_texel_scale`
independently sets the square world-space size of each source sprite texel.
Each BG axis defines the measured world vector of one 8x8 tile. No value is
copied from a different room/camera profile.

Run the preview (the executable location varies by CMake generator/platform):

```sh
CraftknightRemasterScenePreview \
  --textures build/remaster-scenes/remaster-town-player-idle/textures.snrtx \
  --tilemaps build/remaster-scenes/remaster-town-player-idle/tilemaps.sntm \
  --config build/remaster-scenes/remaster-town-player-idle/preview.cfg \
  --out build/remaster-scenes/remaster-town-player-idle/preview.ppm
```

All three inputs and the output must resolve beneath ignored `build/`; output
files are not overwritten. The generated PPM is an offline CPU preview, not
evidence that the game window or final GPU renderer is integrated.

Compare that preview with the original captured screenshot:

```sh
python tools/compare_remaster_preview.py \
  --reference build/ui-captures/remaster-town-player-idle.png \
  --preview build/remaster-scenes/remaster-town-player-idle/preview.ppm \
  --out build/remaster-scenes/remaster-town-player-idle/comparison.png
```

The comparison tool requires an RGB/RGBA PNG capture and RGB PPM preview with
the same aspect ratio. It enlarges the source with nearest-neighbor, preserves
the preview dimensions, and writes the two panels side by side. Inputs and
output must remain below ignored `build/`; it refuses to overwrite existing
files and does not crop or distort either panel.
## Evidence required before modeling

The scene is not ready for 3D reconstruction until these are recorded:

- Exact room/map identity and how it was verified.
- Map dimensions, tile size, origin, and world-to-screen coordinate convention.
- Ground tilemap and layer ordering.
- Building, wall, roof, prop, and vegetation asset IDs with their palettes.
- Player and NPC sprite frame, palette, OAM index, tile number, color depth, flip flags, foot-anchor, and screen position.
- Foreground occlusion rules for buildings, trees, counters, and other objects.
- Walkable bounds and collision/interaction positions for alignment only; these must remain owned by the original game.
- Camera limits and all safe content beyond the native 4:3 viewport.
- A direct original-frame PNG for visual comparison.

A candidate compressed block is not an approved asset until it is correlated with the live screen and its palette/role has been identified.

## Remaster blockout acceptance

- The 3D ground aligns to the original tile grid.
- Building footprints and door/entrance positions align to the original map.
- Player/NPC feet land on the correct ground coordinates.
- Sprites use nearest-neighbor sampling, retain their original silhouette, and do not shimmer while moving.
- Depth/occlusion places sprites correctly behind and in front of reconstructed objects.
- No 16:9 expansion is permitted until all exposed map bounds and spawned objects are verified.
- Missing scene data makes the renderer return to the original framebuffer.

## Renderer prototype now available

A CPU reference renderer now exists in src/remaster/software_renderer.*. It supports
perspective projection, triangle meshes, a depth buffer, basic directional light,
integer nearest-neighbor sprite blocks, and sprite-vs-environment depth testing.
The standalone CMake prototype builds the safety-contract test, renderer test,
and a synthetic town blockout.

This proves the first renderer algorithms in isolation, not an in-game remaster.
The blockout uses placeholder geometry and debug sprites; it is not a captured
Summon Night map, and the CPU backend is not the final accelerated renderer.
See [RENDERER_PROTOTYPE.md](RENDERER_PROTOTYPE.md).

## Remaining GPU integration prerequisite

Before the prototype can appear in the game window, validate a GPU path that
initializes only after Experimental Remaster Mode is selected: create isolated
color/depth targets, draw a depth-tested mesh and nearest-neighbor sprite quad,
compose through the host presentation boundary, and release all resources.
Existing engine GPU code is an SDL/OpenGL compositor for GBA draw jobs, not a
complete 3D scene renderer. Consult [RENDER_BACKEND_RESEARCH.md](RENDER_BACKEND_RESEARCH.md).
Any context or target failure must return to Original Mode.

## What the current code provides

`src/remaster/remaster_contract.*` is the pure C++ presentation gate. It defaults to Original Mode and requires verified scene identity, map grid, world bounds, geometry, required assets, sprite projection, and occlusion data before allowing the experimental path. Widescreen has an additional independent bounds check. The dedicated remaster CI workflow passed on commit `01cfa4f`: all nine
C++ CTest suites and 111 Python asset/capture/provenance/texture-packing/
preview-comparison/animation-pack tests were green. The C++ animation suite also checks synchronized multi-slot actor assembly and safe updates to the CPU scene. The C++ suite includes the `SNRTX001 v2`
and `SNTMAP01 v2` readers, calibrated flat tilemap mesh builder, scene
assembly, and equal-depth BG/OBJ composition rules. These results verify the
isolated CPU renderer and local inspection tools, not an in-game scene or
GPU/window integration.

`src/remaster/software_renderer.*` is a separate CPU reference renderer. The capture renderer exports regular OBJ frames as a local `SNOBJTX1` catalog
and as individual unflipped RGBA PNGs. The scene-manifest builder registers
captured BG layers and OBJ textures with OAM/tile provenance, and hashes the
screenshot, raw VRAM, palette, OAM, IO and render metadata.

The `SNRTX001` packer combines the validated BG and regular OBJ PNGs into one
bounded local binary texture catalog. `remaster_texture_catalog.*` loads this
catalog in C++, converts BG albedo into `SurfaceMaterial`, and converts OBJ
records into `PixelSprite` objects only when given a calibrated world-space
foot position and one world-units-per-texel scale. The pack embeds the pinned
USA ROM SHA-1 and rejects mismatched identities, duplicate BG/OAM slots,
invalid dimensions, malformed metadata, truncated payloads and trailing
bytes. The static bridge preserves OAM flips and source texels and does not
infer map coordinates from screen coordinates. The separate
`remaster_sprite_animation.*` reader supports packed sequences of regular
opaque OBJ with explicit playback duration; it remains disconnected from the
game's window/runtime and game clock. Affine/semitransparent OBJ animation is
still unsupported. The renderer remains a CPU reference backend, not the
final GPU renderer. Original Mode remains unchanged.

## Full-area preview (first result with real game data)

The capture pipeline above now runs end to end on the first field area. Because
the game keeps each layer's complete tilemap in EWRAM, the whole area can be
exported (not only the screen) and turned into a first 2.5D preview:

```sh
python tools/capture_gba_ui_state.py --label field-start --include-ewram --include-iwram
python tools/render_gba_ui_capture.py build/ui-captures/field-start.json --export-obj-catalog --scale 1
python tools/export_field_map.py build/ui-captures/field-start.json --out build/remaster-scenes/field-start/map
python tools/build_field_scene.py --map build/remaster-scenes/field-start/map \
  --area tools/remaster_areas/field-start.json \
  --render build/ui-captures/field-start-rendered/field-start.render.json \
  --out build/remaster-scenes/field-start/scene --yaw 28 --pitch 48
build/remaster-prototype/CraftknightRemasterFieldPreview \
  build/remaster-scenes/field-start/scene/scene.txt build/remaster-scenes/field-start/key.ppm
python tools/render_field_clouds.py build/remaster-scenes/field-start/key.ppm \
  --capture build/ui-captures/field-start.json --map build/remaster-scenes/field-start/map \
  --yaw 28 --pitch 48 --out build/remaster-scenes/field-start/view.ppm
```

The scene and cloud tools need NumPy, SciPy and Pillow. The renderer leaves the
sky in a key colour, which the cloud pass replaces.

Run the capture with the game started using `--window --tcp-observe PORT`
(`--tcp` alone stays at frame 0 and ignores `--load-state`). Where the server
cannot return the picture, pass `--screenshot frame.png`.

**Area-profile validation.** Before creating output files, `tools/build_field_scene.py`
validates every region's type, unique name, pixel bounds and dimensions. It rejects
overlapping rectangles (the current first-match height lookup cannot represent
them unambiguously), invalid cliff/ramp intervals, zero-height ramps, missing
blend references and cyclic blend dependencies. This prevents malformed area
files from failing later as division-by-zero or unbounded recursion during
scene construction. The `--pitch` argument now drives both the terrain projection
factors and camera direction; valid pitch values are 1 through 89 degrees. Pass
`--shape-pitch 40` to keep the geometry fixed while `--pitch` only tilts the
camera, as a real 3D view needs.

**Relief.** `tools/remaster_areas/<area>.json` describes by hand, in map pixels,
which parts are raised: cliffs, ramps and faces hanging under floating
platforms. A point raised L pixels is also placed L pixels further south, so the
original camera angle reproduces the game's composition for any L, while other
angles show real walls.

**Models.** `tools/field_models.py` builds low-polygon geometry shaped and
textured by the sprites. A tree is a trunk, four root ridges and a crown of leaf
clumps (`tree_model` in the area file places them in sprite pixels). Arches,
posts and fences are their sprite on the front plus walls along a simplified
outline. A floating stone is its painted top plus walls down the painted sides.
Faces the camera can never show are not built. Every front vertex is textured
with the pixel it covers, so the original angle keeps the game's picture. Ground
hidden under trees is filled with neighbouring grass only. Characters remain
sprites.

**Clouds.** The game's sky layer supplies cloud shapes, placement and colours.
Each bank is ray-marched as a soft volume at its own depth.

**In the game.** `tools/pack_field_scene.py` bakes a built scene into one
`.ckscene` file. The game loads every `remaster/*.ckscene` beside the executable
and draws it with a CPU renderer (no video card needed; one core). F10 turns the
mode on and off (off by default, the choice is saved), `,` and `.` turn the
camera, `-` and `=` tilt it, `0` resets, and the right stick does both. The mode
only reads game state. Menus, unknown areas and changed tilemaps show the
original picture.

```bash
python tools/pack_field_scene.py \
  --scene build/remaster-scenes/field-start/scene-a/scene.txt \
  --capture build/ui-captures/field-start.json \
  --area tools/remaster_areas/field-start.json \
  --out build/remaster-scenes/field-start/field-start.ckscene
```

The scene must be built with `--shape-pitch 40`. The file holds pictures from
the ROM: never commit or share it. `tools/remaster_field_bench.cpp` times the
renderer from a capture; on one core of a cloud VM it took about 3 ms per frame
at 720x480, and about 5 ms inside the game at 852x480. It has not been measured
on an i3 notebook or on Windows.

Status: one area only. The models are made for a camera that turns up to about
45 degrees, and there is no scene lighting or shadow.
