# Graphics remaster direction — 2.5D experimental mode

> **Experimental alternate mode:** the existing Original Mode remains the stable default and must not be replaced. The 2.5D renderer is developed independently, selected explicitly, and allowed to fall back to the original frame. See [MODES_AND_ISOLATION.md](MODES_AND_ISOLATION.md).

## Product target

Turn **Summon Night: Swordcraft Story 2** into a genuine PC remaster, not just a larger GBA framebuffer. The visual direction is a carefully integrated 2.5D presentation:

- The environment is rebuilt as a high-resolution 3D scene: ground, streets, buildings, walls, trees, plants, furniture, lamps, and other static or animated props.
- Player characters, NPCs and enemies that are strongest as pixel art remain RGBA textures on camera-facing 2D quads inside the 3D world. They retain the original game's silhouettes, palettes, animation timing, facing frames and hard pixel boundaries.
- The camera follows the original composition by scene: top-down and cardinally aligned during exploration, side-scrolling during battles, and 2D during menus/dialogue. Do not impose a diagonal isometric camera across the whole game.
- Lighting, shadows, weather, and interior light become scene-aware effects rather than a blur or glow filter over the entire screen.
- Menus and HUD are reorganized for modern aspect ratios using the game's own visual language and actual game systems.

The supplied Eastward and other-game references are technique-only. Every visible image, texture, sprite, font, icon, pattern, prop and UI element in the finished remaster must originate in Summon Night: Swordcraft Story 2 or be technically derived from its original art. No Eastward assets, other-game art, stock/downloaded textures, external models, image-library art or AI-generated substitute artwork may be used. New geometry must reconstruct forms confirmed by the original game's captures and map data.

## Eastward-inspired production and rendering pipeline

The detailed technical adaptation, asset decomposition rules, material channels, lighting pipeline, strict original-art rule and provenance validation are documented in [EASTWARD_TECHNICAL_ADAPTATION.md](EASTWARD_TECHNICAL_ADAPTATION.md). The target is a 3D environment with the original game's 2D camera composition and unmodified pixel-art characters, not a generic isometric remake.

## What the references mean for this game

### 1. 3D environments with pixel characters

Rebuild the world around the original walkable map:

- Give buildings real volume: roofs, walls, trims, doors, windows, signs, stairs, and visible side faces.
- Rebuild floors, paths, borders, steps, plants, fences, furniture, and props with clear material separation.
- Keep the original map grid and object placement as the alignment source. Do not move an entrance, trigger, interaction point, or walkable tile to make a screenshot look better.
- Render character sprites as RGBA textures on camera-facing quads in 3D world space. Preserve source frames, alpha, palette, facing direction and OAM flips; use nearest-neighbor sampling and depth testing. Sprites have world-space foot anchors and dimensions, rather than being painted directly at fixed screen coordinates.
- Use explicit depth/occlusion data so a character can walk behind a building edge, tree, counter, or foreground object without being incorrectly drawn on top.

### 2. Widescreen camera and composition

- Target 16:9 first, then validate 16:10 and ultrawide separately.
- Widescreen must reveal additional authored scene content; it must not stretch the existing 4:3 image.
- The camera must not reveal blank map edges, stale tiles, missing objects, or parts of scenes the game never meant to show.
- Keep a 4:3/native framing fallback for unsupported rooms, interiors, transitions, menus, and battle scenes.
- Preserve the original movement grid, collision boundaries, interactable positions, and event triggers.
- Use a fixed, cardinal top-down camera that evolves the original game's composition rather than replacing it with a free-orbit or isometric view. A long-lens perspective may add subtle depth to 3D buildings and terrain while keeping map X/Y alignment stable.
- Smoothly follow the original GBA camera scroll with a small dead zone. Avoid camera shake, exaggerated parallax, or perspective distortion that makes routes and walkable tiles harder to read.
- Keep the camera fixed and presentation-only. It exposes no user zoom, reset or orbit controls and never changes the recompiled game's input state, collision, events or save data.

### 3. Real-time lighting and shadows

Lighting is evaluated in the 3D environment layer:

- Directional environment light with authored time/scene presets.
- Local lights for lamps, forge/furnace areas, windows, and magical or story-specific sources.
- Soft ambient occlusion/contact shadows around buildings, walls, props, and characters.
- Character shadows attached to their ground position, independent of their sprite texture.
- Interior beams or window light only where the actual room geometry supports them.
- Weather effects such as rain, snow, mist, and wet-ground response only in scenes where they fit the game's world and narrative.

Do not blur sprite textures to simulate lighting. Sprite outlines and pixel boundaries stay crisp. If lighting affects a sprite, use a palette-aware or per-pixel color response that changes brightness without filtering neighboring pixels or altering the sprite silhouette.

### 4. Modern in-game interface

Rebuild the host presentation of menus around the game's real systems:

- Use a widescreen layout with a clear gameplay window and contextual panels.
- Use only the original game's fonts, iconography, colors, borders, motifs, and recognizable menu artwork. Reorganize those existing assets for modern screens; do not replace them with external fonts, icon packs or newly invented visual identity.
- Organize only existing game functions: status, equipment, items, weapon crafting/forge, dialogue choices, shops, saves, and battle commands where those screens actually exist.
- Design selection, focus, tooltips, keyboard, mouse, and controller navigation as one coherent system.
- The interface must remain inside the game presentation. No external developer-looking window or unrelated overlay.
- Do not import Pokémon-specific party, Pokédex, PC, bag, or other feature names. Map the reference's information hierarchy to Summon Night's actual systems.

## Visual target from the supplied references

The camera must reproduce the original game's composition, not the reference game's camera. **Exploration uses a top-down view with the original cardinal map alignment**; only a restrained elevation is added to reveal 3D wall/building height. **Combat keeps its separate side-scrolling camera**, while menus and dialogue remain 2D compositions. The original game is described as top-down during exploration and side-scrolling during battles【turn432122view0】. Exact pitch, focal distance and viewport bounds must be calibrated from a live capture of the actual GBA game. The world remains aligned to the original walkable map, while buildings, roofs, walls, paths, grass, water, cliffs and props gain 3D volume.

- Keep the camera high enough to read map routes while showing façades, roof
  thickness, ledges and vertical surfaces. Use a fixed, long-lens perspective
  that adds subtle scale/depth variation without changing cardinal map
  alignment; tune lens and elevation from live captures rather than using
  dramatic distortion or diagonal isometric yaw.
- Use colorful, clean low-poly geometry with authored surface detail: roof
  tiles, stone seams, grass variation, water ripples, signs, window frames,
  flower beds and layered foliage.
- Keep characters and NPCs as crisp RGBA sprite textures on 3D camera-facing quads. Preserve silhouettes, palettes, native frames and animation timing; do not blur, round or invent sprite pixels.
- Anchor sprites to ground/foot positions and apply correct foreground
  occlusion. Character shadows are separate ground effects, not sprite blur.
- Water and weather may animate in the 3D environment while character pixels
  remain stable.
- Use a dedicated widescreen composition: a large world viewport with
  contextual navigation and information panels. The hierarchy can be inspired
  by the references, but labels, icons, fonts, colors and functions must be
  from Summon Night itself. Do not copy Pokémon-specific features or branding.

The references show the desired relationship between a 3D map and textured 2D
characters. Their camera is not copied: the remaster follows each original
scene's camera family. They do not justify changing gameplay logic, map
collision, events or saves.

## Render backend constraints

The pinned engine has an existing SDL/OpenGL GPU compositor for GBA PPU draw
jobs, but it is not a general-purpose 3D world renderer. Desktop Windows can
use Direct3D 11 in the ordinary host path, while the engine's optional GPU
experiment selects OpenGL; Android's GPU path uses OpenGL ES. The remaster must
not enable that experiment globally or change Original Mode's renderer
selection. See **[RENDER_BACKEND_RESEARCH.md](RENDER_BACKEND_RESEARCH.md)** for
the verified engine details and the proposed isolated GPU probe.

The entire remaster described here belongs to **Experimental Remaster Mode**. It is not the new default and does not replace the original game presentation. It must follow the renderer boundary, selection rules, failure containment, and test gates in [MODES_AND_ISOLATION.md](MODES_AND_ISOLATION.md). Keep the implementation under a dedicated `src/remaster/` module and leave the stable Original Mode independent of those resources.

The current port statically recompiles the GBA program and uses the shared GBA PPU to render its original 2D frame. The current 16:9 field option expands a view to 284x160 only when its full-map checks pass. The current asset-audit tools identify compressed graphics candidates and capture live VRAM, palettes, OAM, registers, and screenshots. They are useful foundations, but they are not yet a complete 3D scene reconstruction pipeline.

A true remaster therefore needs a separate host-side scene renderer and a controlled compositor:

1. **Original game state remains authoritative.** Continue running the recompiled game and its original logic. The GBA framebuffer remains the fallback and reference image.
2. **Scene identification.** Read a small, validated presentation descriptor for the active room/map/scene. Unknown scenes fall back to the original framebuffer.
3. **Scene data.** Build a local scene manifest from verified map metadata, tile IDs, palettes, object positions, collision/walkability information, and identified visual assets. No room should be inferred from an uncorrelated tile atlas alone.
4. **Environment render.** Render the reconstructed 3D environment at the host output resolution, with scene materials, lighting, shadows, and weather.
5. **Sprite render.** Place original pixel sprites on top using the live OAM/sprite state and verified world-to-screen projection. Preserve frame selection, palette, flip, transparency, and depth ordering.
6. **UI/composition.** Draw the appropriate original or remastered UI as a separate layer. Avoid duplicating the original HUD when the remastered UI owns that screen.
7. **Safe fallback.** If scene identity, map data, sprite projection, or asset mapping is invalid, present the authentic GBA frame rather than a partial or misleading reconstruction.

Do not change the canonical GBA simulation, save-state format, collision logic, event scripts, or deterministic gameplay to implement a visual enhancement. All scene geometry, lighting, post-processing, and high-resolution buffers are presentation-only and must be excluded from canonical state and multiplayer hashes.

## Asset workflow and repository policy

The user's own verified ROM is the source used for local asset discovery. The repository should contain tools, code, schemas, and metadata—not the ROM, raw decoded copyrighted graphics, extracted fonts, or screenshots derived from the game.

Use the existing workflow as the starting point:

- `tools/scan_gba_graphics.py` indexes candidate compressed graphics from the local ROM.
- `tools/render_gba_tile_atlas.py` creates local tile previews.
- `tools/capture_gba_ui_state.py` records a live screenshot, VRAM, palettes, OAM, video registers, and optional EWRAM state.
- `tools/render_gba_ui_capture.py` currently reconstructs text-mode BGs and regular tiled OBJ sprites for inspection. It is not a complete scene renderer: affine backgrounds/objects, windows, blending, mosaic, and exact interleaved PPU composition are not fully reconstructed.

Every asset used in a remastered scene must have a manifest entry that records its source identity, source offset or live capture reference, palette, intended role, and validation status. Keep extracted and generated working assets under ignored `build/` directories unless they are original, newly authored material with clear provenance and redistribution rights.

## First vertical slice

The first vertical slice is built and tested only inside Experimental Remaster Mode. Original Mode remains untouched while this prototype is being developed.

Do not attempt to remaster the whole campaign at once. Start with one small, representative outdoor town scene that contains a building, a walkable path, decorative props, the player sprite, at least one NPC, and a visible light source.

The slice is complete only when it demonstrates:

- A 3D reconstruction aligned to the original map grid.
- Correct player/NPC positions and movement relative to original collision and interaction points.
- Correct sprite animation, palette, transparency, and foreground occlusion.
- A stable 16:9 view with no stretching and no missing map content.
- A light source that casts scene-appropriate light and shadows without blurring pixel sprites.
- A native-framebuffer fallback when the scene is not recognized.
- Direct PNG captures for original-vs-remaster comparison.

After that slice passes, expand to interiors, additional towns, dungeons, battle scenes, and story sequences as separate scene families.

## Delivery gates

1. Capture the original game at a representative outdoor map and map all visible layers and objects.
2. Create the scene manifest and coordinate/depth conventions.
3. Build the 3D environment blockout without changing game logic.
4. Integrate original sprites with pixel-perfect sampling and depth occlusion.
5. Implement lighting and shadows with per-scene tuning.
6. Adapt one complete menu family to a widescreen PC layout using Summon Night assets and terminology.
7. Validate transitions, save/load, all input types, and safe fallback.
8. Measure performance at 1080p, 1440p, and 4K before expanding the feature set.

## Definition of done

The project should look and behave like a remastered PC edition of Summon Night: Swordcraft Story 2: dimensional, cleanly lit environments; sharp original-style pixel characters; widescreen framing; and an integrated interface. The game must still play with its original rules, events, collision, save data, and timing.
