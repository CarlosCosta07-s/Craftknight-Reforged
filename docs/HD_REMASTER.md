# HD remaster: display and scaling contract

## Objective

Present **Summon Night: Swordcraft Story 2** cleanly on modern PC displays without changing its gameplay, timing, save data, original assets, or GBA rendering rules. The remaster work in this track is about output resolution, correct aspect handling, and safe viewport expansion—not replacing the game's art direction.

## Rules that must not be broken

- Keep the canonical GBA image and game simulation unchanged. Upscaling is a host-side presentation operation.
- Never scale X and Y independently. The final viewport must preserve the source aspect ratio; unused space becomes letterboxing or pillarboxing.
- Never crop sprites or UI just to fill a wide monitor.
- Treat the overworld, battles, title, dialogue, menus, and transitions as separate scene classes. A wider field camera is not automatically safe for every scene.
- Keep a native-presentation fallback available.
- Do not treat AI-generated per-frame details as authentic HD assets. Temporal inconsistency can make animated sprites flicker or change shape.

## What is already implemented

The game package already includes host-side xBR (4x) and ScaleFX (3x) pixel-art filters. They process the displayed image and do not modify the ROM or guest memory.

Expected filtered surface dimensions:

| Logical view | xBR 4x | ScaleFX 3x |
|---|---:|---:|
| Native 240x160 | 960x640 | 720x480 |
| Field 284x160 (16:9 option) | 1136x640 | 852x480 |

These are larger presentation buffers, not newly authored source art. The filter reconstructs smoother pixel edges; it cannot recover details that were never present in the GBA assets. The host renderer then fits that buffer to the available display while retaining its aspect ratio.

The current field widescreen implementation reads the game's full background maps and exposes a 284x160 view only when its runtime checks pass. Unsupported scenes remain pillarboxed. The mode remains opt-in because the repository currently records testing only in the initial area through the first battle.

## Scene policy

| Scene | Current policy | Remaster rule |
|---|---|---|
| Overworld / exploration | Optional 284x160 | Expand only when full-map data and scene state validate; preserve native height and object positioning. |
| Battles | Native 240x160 | Preserve composition until battle-specific background, sprite, and culling behavior are verified. |
| Title / dialogue / menus | Native 240x160 | Preserve composition and upscale uniformly; do not stretch the interface. |
| Transitions / cutscenes | Native 240x160 | Keep the original framing unless a specific transition is proven safe for wider output. |

## Why the affine internal-resolution path is not enabled here

The pinned engine revision has a separate higher-internal-resolution path for game-approved affine backgrounds. It does not automatically increase the resolution of ordinary tiled backgrounds, sprites, or HUD elements. This game currently uses a Mode 0 field path in the widescreen validation, so enabling the affine-only enhancement would not constitute a whole-game HD remaster.

## Implementation sequence

1. **HD output baseline:** make xBR 4x the first-install default, retain ScaleFX 3x and unfiltered presentation as choices, and keep all filtering host-side.
2. **Aspect-ratio verification:** test 4:3, 16:9, 16:10, ultrawide, fullscreen, and arbitrary window resizing. Compare character proportions and UI edges against the native framebuffer.
3. **Scene coverage:** capture and classify title, dialogue, menus, battles, results, transitions, and multiple overworld areas. Widescreen must remain disabled or fall back safely in unverified scenes.
4. **Viewport expansion:** extend the 16:9 field path only after map bounds, object visibility/spawning, camera edges, and scene transitions pass tests. Consider wider-than-16:9 only after separate validation.
5. **Quality/performance pass:** measure frame time and memory with xBR 4x on modest desktop hardware. Avoid adding higher-cost filters without measured benefit.
6. **Release gate:** verify save/load, gameplay parity, input mapping, and stable output at 720p, 1080p, 1440p, and 4K.

## Acceptance criteria

- No character, tile, font, or interface element changes proportions when resizing.
- No visible sprite clipping, edge shimmer, or frame-to-frame shape changes introduced by the filter.
- The native view remains available and matches the original GBA composition.
- Wider views expose only valid game-authored content; no stale VRAM, wrapped map edges, missing actors, or incorrect camera behavior.
- Battles, menus, dialogue, and transitions keep their own validated framing.
- Presentation settings do not alter canonical game state or save compatibility.

## Current limitation

A high-resolution output mode is not the same as a fully redrawn HD asset set. The current xBR/ScaleFX pipeline makes the existing pixel art display more cleanly at HD desktop resolutions, while retaining the original logical artwork. A true increase in authored detail would require a separate, carefully verified asset-remaster pipeline and is outside this display-scaling phase.
