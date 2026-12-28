# Eastward-inspired rendering pipeline for Craftknight Reforged

## Scope and reference

This document adapts publicly described production techniques from Eastward to
Summon Night: Swordcraft Story 2. It does not copy Eastward's assets, characters,
maps, UI, or exact art direction.

Pixpil described Eastward as a 3D game presented with a 2D perspective. Its
artists split pixel-art objects into natural pieces (for example, roof and
wall), rebuilt those pieces as 3D assets, and hand-painted bump maps so the
surfaces respond correctly to lighting. The team also described shader-based
atmosphere, weather, time-of-day, fog, and sunlight effects.

The adaptation for this project is not "put the GBA image on a 3D floor". It is
a layered asset reconstruction pipeline: preserve original pixel-art albedo,
create purpose-built geometry behind it, and add authored surface-normal
information for lighting.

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
- Derived textures from the user's ROM remain in local ignored build folders.
  Commit tools, code, schemas, and original newly authored assets only.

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
- **Tangent normal / bump:** hand-authored or derived per-asset normal map. It
  changes the lighting response, not the source albedo or silhouette.
- **Emissive:** mask/intensity for windows, lamps, furnace openings and magical
  surfaces. Do not make the full texture glow.
- **Occlusion/depth:** identifies which geometry covers a sprite or another
  environment layer.
- **Optional surface masks:** wetness, wind response, or material-specific
  effects, only where a scene needs them.

Normal maps are authoring data, not a smoothing filter. They must never replace
the original pixel-art color texture. Do not run bilinear, xBR, ScaleFX, or blur
on character or albedo textures.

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

The current CPU reference module in \`surface_shading.*\` is the first testable
piece of this pipeline. It provides nearest-sampled albedo and tangent-normal
textures, directional light, up to 64 local point lights, emissive contribution,
and distance fog. It is not yet connected to \`SoftwareRenderer::render\` or the
game window. The accelerated G-buffer renderer remains a separate milestone. The surface-shading reference implementation and its test executable were compiled and run in an isolated local C++20 harness with strict warnings and `-Werror`; the tests passed. This does not validate the full updated CMake subproject, GPU renderer, or in-game integration.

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

Do not add invented buildings, lights or props just to make the demo look more
impressive. The first scene must be recognizable as the original location.

## Current implementation status

- Implemented earlier: standalone CPU mesh/sprite renderer, nearest-sampled
  world-space sprite quads, original camera profiles, GBA OBJ texture catalog
  export/import, and screen-to-world mapping contract.
- Added in this stage: \`SurfaceMaterial\`, albedo/normal texture sampling,
  tangent-space bump evaluation, directional light, local point-light
  attenuation, emissive contribution, distance fog, validation, and tests.
- Not yet implemented: the surface shader is not connected to mesh rasterization;
  no asset-layer importer, normal-map authoring tool, G-buffer, GPU deferred
  renderer, volumetric light, or live game-window integration exists yet.
- Original Mode remains isolated and must not depend on any of these modules.

## References

- Game Developer interview with Pixpil programmer Tommo Zhou, October 11, 2021:
  https://www.gamedeveloper.com/art/eastward-s-creators-share-insights-on-making-pixel-art-adventures
- Red Bull interview with Pixpil on deferred lighting and sprite placement:
  https://www.redbull.com/int-en/eastward-interview
- Nintendo DREAM interview with Eastward lead artist Hong Moran, March 21, 2022:
  https://www.ndw.jp/eastward_220321/
