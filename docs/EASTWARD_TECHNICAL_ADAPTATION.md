# Eastward-inspired rendering pipeline for Craftknight Reforged

## Scope and reference

This document adapts publicly described production techniques from Eastward to
Summon Night: Swordcraft Story 2. It does not copy Eastward's assets, characters,
maps, UI, or exact art direction.

Pixpil described Eastward as a 3D game presented with a 2D perspective. Its
artists split pixel-art objects into natural pieces (for example, roof and
wall), rebuilt those pieces as 3D assets, and hand-painted bump maps so the
surfaces respond correctly to lighting. The team also described shader-based
atmosphere, weather, time-of-day, fog, and sunlight effects. We borrow only
these production and rendering techniques—not any visual assets.

The adaptation for this project is not "put the GBA image on a 3D floor". It is
a layered reconstruction of the actual game: preserve Summon Night's original
pixel-art albedo, rebuild geometry from its captured maps and source artwork,
and derive surface-normal information from those same original pixels. No
external artwork or substitute art is permitted.

## Non-negotiable compatibility rules

- Original Mode remains unchanged, stable, and the default.
- Experimental Remaster Mode owns all new geometry, material maps, lighting,
  weather and high-resolution scene buffers.
- The GBA-recompiled game remains authoritative for simulation, movement,
  collision, events, animation state, palette choice, and save data.
- Keep the original camera family for each scene: original exploration
  composition for maps, original lateral composition for battles, and 2D
  presentation for menus/dialogue. Do not impose Eastward's framing on the game.
- Character and NPC artwork remains the original pixel art. It is applied as
  RGBA texture on a world-space plane, uses nearest sampling, and retains its
  source texels, OAM flips, foot anchor and animation frames.
- Every visible art asset must come from the verified Summon Night ROM/captures,
  or be a technical derivative whose parent assets are traceable to those
  originals. This includes sprites, environment textures, UI, fonts, icons,
  decals, albedo, normal/bump maps, emissive masks and surface masks.
- Do not use Eastward assets, other games' art, stock textures, downloaded
  models, external image libraries, AI-generated substitute art, or generic
  texture packs. Eastward is technique-only reference.
- New meshes may be constructed only by reconstructing actual forms and
  placement visible in original game captures/map data. Do not add invented
  buildings, props, patterns or decorations absent from the game.
- Derived textures and extracted game art stay in ignored local build folders.
  Commit tools, schemas, code and provenance metadata, not copyrighted art.

## Asset reconstruction: from flat image to layered 3D object

Each environment asset is separated by its real visual construction, not
arbitrarily sliced:

| Source element | Remaster representation |
|---|---|
| Ground tile / floor | Textured surface mesh aligned to the original map grid |
| Building wall | Wall mesh with original pixel art as albedo |
| Roof | Separate roof mesh/layer with thickness, eaves and correct depth |
| Door / window / sign | Separate plane or shallow geometry with its own albedo and normal map |
| Fence / counter / wall | Geometry with explicit height and occlusion volume |
| Tree / plant | Layered geometry; wind response is presentation-only |
| Water | Textured surface with shader-driven ripple and authored normal variation |
| Lamp / furnace / window | Mesh plus emissive mask and one or more local lights |
| Player / NPC / enemy | Original RGBA sprite texture on a world-space quad |

A house is not represented as one colored cube. It becomes an assembly of wall,
roof, trim, door, windows, signs and foreground pieces. Each layer has a source
asset/capture reference, geometry role, material, local transform, and
occlusion/depth group.

### Material channels

- **Albedo:** original pixel-art color texture. Always nearest-neighbor sampled.
- **Tangent normal / bump:** a per-asset technical map manually authored from,
  or derived from, the original Summon Night albedo. It changes lighting
  response only; no generic or external normal-map texture is allowed.
- **Emissive:** mask/intensity for windows, lamps, furnace openings and magical
  surfaces. Do not make the full texture glow.
- **Occlusion/depth:** identifies which geometry covers a sprite or another
  environment layer.
- **Optional surface masks:** wetness, wind response, or material-specific
  effects, only where a scene needs them.

Normal maps are technical metadata derived from the corresponding original
Summon Night art, not replacement artwork or smoothing filters. They must never
replace the original color texture. Do not run bilinear, xBR, ScaleFX, or blur
on character or albedo textures. Procedural water/foliage motion may transform
only the original game's identified surface textures; it must not introduce
new external patterns.

## Deterministic maps derived from original albedo

Use `tools/derive_remaster_surface_maps.py` to generate height and tangent
normal maps from a verified original albedo already listed in the scene
manifest. The tool first runs the manifest provenance validator, verifies the
capture and source SHA-256 hashes, then processes the exact source PNG pixels.
It creates a luminance height map and a Sobel-gradient tangent normal map at the
same resolution, retaining alpha. No external texture, image, model or pattern
is introduced.

Example:

```sh
python tools/derive_remaster_surface_maps.py build/remaster-scenes/town/manifest.json \
  --source-asset house_wall_albedo --material-id house_wall --normal-strength 1.6
python tools/validate_remaster_asset_manifest.py build/remaster-scenes/town/manifest.json
```

The generated height/normal files stay under `build/remaster-derived/`. Their
asset records identify the original albedo as their parent, record the source
hash and derivation parameters, and are automatically linked to the material
whose albedo asset id was supplied. The tool refuses to overwrite the source
texture, refuses stale output/duplicate IDs, and rejects paths outside
`build/`.

This first algorithm estimates surface relief from pixel luminance. It is
deterministic and useful for a first pass, but color brightness is not a
physical height measurement. Artist review against the captured game asset is
required; manually authored edits are allowed only as edits to this derivative
and must retain the original albedo as provenance.

## Lighting and atmosphere

The final GPU renderer should use a deferred/G-buffer architecture so lights
can be evaluated against reconstructed surfaces without changing the original
game simulation:

1. Geometry pass writes depth, albedo, world position, geometric normal, and
   material channels.
2. Material pass applies the tangent-space normal/bump map.
3. Lighting pass evaluates directional light and local point lights.
4. Atmosphere pass adds distance fog, color grading and, where appropriate,
   light shafts.
5. Composition pass adds pixel sprites, character ground shadows, original or
   remastered UI, then presents the result.

Scene lighting is authored, not applied as a global screen filter. A forge can
have warm local lights; an outdoor map can have a broad directional light;
windows can emit light at night. Fog, rain and time-of-day are scene presets,
not global effects that obscure the game.

The CPU reference module in `surface_shading.*` is integrated into
`SoftwareRenderer::render` for mesh fragments. It samples albedo and
tangent-normal textures with nearest-neighbor filtering, then applies
directional/local lighting, emissive contribution and distance fog. Pixel
sprites remain in a separate unlit texture pass so environment lighting and
fog cannot change their original texels. The accelerated G-buffer renderer and
game-window integration remain separate milestones. The capture pipeline also
exports individual regular OBJ textures and creates a scene manifest that
hashes the screenshot, raw VRAM, palette, OAM, IO and render metadata. A fresh
full-suite run is still required after the latest capture-pipeline additions.

## Sprite integration

The prior GBA sprite-catalog bridge remains the source for regular OBJ frames.
Sprites are not converted to 3D character models. Their RGBA images become
textured world-space planes with the original OAM facing/flip and animation
state. The scene decides the correct world orientation and depth placement;
the pixel texture itself remains untouched.

Lighting on character sprites must be conservative and palette-aware. Character
silhouettes and source colors stay legible. Ground shadows are separate
transparent effects attached to the foot position; they are not a blur or
drop-shadow filter on the sprite.

## Procedural movement

The Eastward interview with its art lead describes programming the motion of
grass and water rather than drawing many independent animation patterns. We
can adapt this as small vertex/UV/shader displacement for water ripples, foliage
sway and subtle environmental motion. The game clock and scene events remain
authoritative; visual motion must not affect collision, timing or deterministic
gameplay.

## First vertical slice

Use one verified outdoor map, captured from the user's own game session. Build
one complete asset family rather than a generic showcase:

1. Ground/path tile materials aligned to the original grid.
2. One house split into wall, roof, door, windows, trim and foreground edges.
3. Normal maps for the wall and roof, painted to match their texture details.
4. One local light source if present in the actual captured scene.
5. A small atmosphere preset with fog disabled by default unless the original
   scene supports it.
6. The actual player and one NPC imported as pixel textures.
7. Verified depth/occlusion and original-camera framing.
8. Direct original-vs-remaster screenshots at native, 1080p and 1440p output.

Do not add invented buildings, lights, props, decals, foliage varieties or
patterns just to make the demo look more impressive. Reconstruct only objects
and visual details confirmed by the original game capture/map. If a detail
cannot be verified, omit it or leave the scene in Original Mode.

## Current implementation status

- Implemented earlier: standalone CPU mesh/sprite renderer, nearest-sampled
  world-space sprite quads, original camera profiles, GBA OBJ texture catalog
  export/import, and screen-to-world mapping contract.
- Added: `SurfaceMaterial`, albedo/normal texture sampling, tangent-space bump
  evaluation, directional and local point lighting, emissive contribution,
  distance fog, validation, and tests.
- Added: `SNRTX001 v2` texture packer/reader for provenance-checked original
  BG albedo, palette-specific BG tiles, regular OBJ RGBA pixels and captured
  signed OAM screen positions.
- Added: BG tilemap export from captured VRAM, a manifest binding each cell to
  its original tile/palette texture, and the `SNTMAP01 v2` companion catalog
  with BG priority.
- Added: a C++ tilemap reader and flat grid-mesh builder, plus a scene builder
  that assembles calibrated BG meshes and captured OAM sprites into one CPU
  `Scene`. World transforms remain explicit scene inputs.
- Added: an offline `CraftknightRemasterScenePreview` executable and strict
  key/value calibration parser. It loads the two source-pinned catalogs and
  writes a local PPM without SDL or game-runtime integration.
- Added: a local comparison utility that enlarges the captured GBA
  screenshot with nearest-neighbor and places it beside the CPU preview,
  rejecting aspect-ratio changes instead of stretching the reference.
- Added: unified depth/composition testing. Camera-space 3D depth wins first;
  at equal depth the compositor follows GBA BG/OBJ priority, OBJ-over-BG tie,
  and OAM/BG index ordering.
- Calibrated screen-to-ground mapping now permits anisotropic or oblique
  screen axes, while sprite texels retain an independent uniform world scale.
- The isolated implementation passed eight CTest suites and 101 Python
  tests on commit `c936a91`. This validates the preview-config parser,
  comparison tool and executable build, not an actual captured-area render or
  game integration.
- Synthetic blockout colors and debug sprites are test scaffolding only; they
  are not approved remaster art and must never appear in a representative
  remaster screenshot or release.
- Not yet implemented: GPU/deferred renderer, game-window integration, live
  scene-state bridge, geometry reconstruction for walls/roofs/props, dynamic
  shadows, and complete animation handling for affine/semitransparent OBJ.
- Original Mode remains isolated and must not depend on these modules.


## Mandatory asset provenance gate

Every remastered scene must provide a local JSON asset manifest. Validate it
before loading the scene:

```sh
python tools/validate_remaster_asset_manifest.py build/remaster-scenes/town/manifest.json
python -m unittest discover -s tests -p 'test_validate_remaster_asset_manifest.py' -v
```

The validator checks the game/ROM identity, capture SHA-256 digests, local
build-only asset paths, original GBA BG/OBJ source references, derived-texture
parent chains, reconstructed geometry source references, and material channel
links. It intentionally rejects external URLs and unknown source types. This
is a declared-provenance and integrity gate, not forensic proof that pixels
were not tampered with: a human review against the captured original game is
still required. The initial synthetic renderer blockout remains test-only.

## References

- Game Developer interview with Pixpil programmer Tommo Zhou, October 11, 2021:
  https://www.gamedeveloper.com/art/eastward-s-creators-share-insights-on-making-pixel-art-adventures
- Red Bull interview with Pixpil on deferred lighting and sprite placement:
  https://www.redbull.com/int-en/eastward-interview
- Nintendo DREAM interview with Eastward lead artist Hong Moran, March 21, 2022:
  https://www.ndw.jp/eastward_220321/
