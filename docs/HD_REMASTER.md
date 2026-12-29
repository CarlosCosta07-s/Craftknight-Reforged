# HD remaster: pixel-perfect display contract

> **Scope update:** this document defines the pixel-perfect presentation baseline for Original Mode and the fallback frame for Experimental Remaster Mode. The full 2.5D target belongs to the separate experimental mode and is specified in [GRAPHICS_REMASTER.md](GRAPHICS_REMASTER.md). Original Mode remains the stable default and must not depend on the experimental renderer. See [MODES_AND_ISOLATION.md](MODES_AND_ISOLATION.md) for the isolation rules.
 
## Objective

Present **Summon Night: Swordcraft Story 2** sharply on modern PC displays while retaining the original GBA pixel-art shapes. This phase improves display sampling and viewport use; it does not redraw the game's art, modify the ROM, or change gameplay.

## Visual target

The intended result is crisp pixel art:

- Sampling stays nearest-neighbor by default; neighboring source colors are never blended.
- In windowed mode, strict integer scaling keeps source pixels square and uniformly sized.
- In fullscreen mode, the image fills the display. A verified 284x160 field view is naturally 16:9; a native 240x160 fallback is expanded horizontally, so those fallback pixels are wider than tall.
- No xBR, ScaleFX, HQx, blur, glow, or artificial sharpening is applied by default.
- The game-authored image and scene rules remain unchanged; fullscreen fill is a host-side presentation policy.

A photographed monitor can add camera blur, reflections, exposure bloom, and moiré. Visual acceptance must therefore use direct PNG captures from the renderer, not phone photographs alone. Any glow baked into an original game asset must be distinguished from blur introduced by the presentation pipeline.

## Current implementation

The native renderer defaults to nearest texture sampling (`linear_filter = false`) and integer scaling. There is no package or plugin dependency for the default display path.

Game-specific engine patches default `integer_scale` to true. In windowed mode that selects the largest whole-number fit. In fullscreen mode a separate patch uses the complete drawable rectangle while keeping the texture sampler nearest-neighbor; this is the no-outer-bars mode requested for the PC port. The in-game Options menu keeps the setting for players who prefer strict integer fit while windowed. Presentation preferences are stored in `craftknight-settings.ini`, separate from the original save data.

Smoothing add-ons are not part of this PC port. The stable native renderer uses nearest-neighbour sampling.

## What integer scaling means

Windowed mode uses the largest whole-number multiplier that fits the window. Fullscreen mode uses the full output rectangle and nearest-neighbor sampling:

| Logical view | 1080p windowed integer fit | 1080p fullscreen |
|---|---:|---:|
| Native 240x160 | 1440x960 (6x) | 1920x1080 (horizontal expansion) |
| Field 284x160 | 1704x960 (6x) | 1920x1080 (16:9 fit) |

The field view has the correct 16:9 logical aspect. Native 240x160 fallback scenes must be expanded horizontally to remove unused fullscreen areas; the sampling remains crisp, but the pixels are no longer square in that fallback. In windowed mode, integer-fit bars may remain.

## Rules that must not be broken

- Keep the canonical GBA image and simulation unchanged. Upscaling is a host-side presentation operation.
- Do not change guest pixels or game state during host presentation.
- Do not crop sprites or UI to fill a wide monitor.
- Preserve original color values and hard pixel boundaries; fullscreen fallback may change displayed pixel shape, never interpolate colors.
- Treat the overworld, battles, title, dialogue, menus, and transitions as separate scene classes.
- Keep the native-presentation fallback available.
- Do not create per-frame AI details for animated sprites; temporal inconsistency can make shapes flicker.

## Scene policy

| Scene | Current policy | Remaster rule |
|---|---|---|
| Overworld / exploration | 284x160 when full-map data validates | Reveal only verified game-authored margins; preserve native height and object positioning. |
| Battles | Native 240x160 | Preserve gameplay framing; fullscreen host output fills 16:9 with nearest-neighbor. |
| Title / dialogue / menus | Native 240x160 | Keep original logical composition; fullscreen host output fills 16:9 with nearest-neighbor. |
| Transitions / cutscenes | Native 240x160 | Keep original logical framing; fullscreen host output fills 16:9 with nearest-neighbor. |

The native PC Options setting requests widescreen by default. The runtime receives this setting through the title-owned `adaptive_view_enabled_provider`, directly from the in-game settings state. The implementation exposes 284x160 only when the live background-map and ring checks pass. Other scenes retain their native logical view; the fullscreen host presenter then fills the monitor using nearest-neighbor sampling. The widened world still needs visual validation beyond the initial area and first battle.

## Why affine internal resolution is not enabled

The pinned engine's high-resolution path targets game-authorized affine backgrounds. It does not automatically add detail to ordinary tiled backgrounds, sprites, or HUD elements. The current field validation uses a Mode 0 path; enabling the affine-only enhancement would not make the whole game a true HD asset remaster.

## Implementation sequence

1. **Pixel-perfect baseline:** nearest-neighbor sampling, integer scaling on by default, smoothing filters off.
2. **Aspect-ratio verification:** test 4:3, 16:9, 16:10, ultrawide, fullscreen, and arbitrary window resizing. Compare direct captures against the native framebuffer.
3. **Scene coverage:** capture title, dialogue, menus, battles, results, transitions, and multiple overworld areas.
4. **Viewport expansion:** extend field view only after map bounds, object visibility/spawning, camera edges, and scene transitions pass tests.
5. **Quality/performance pass:** measure frame pacing and verify that the default crisp path does not add unnecessary filtering cost.
6. **Release gate:** verify save/load, gameplay parity, input mapping, and stable presentation at 720p, 1080p, 1440p, and 4K.

## Acceptance criteria

- Pixel edges remain hard and square; no smoothing halos or rounded corners appear.
- Every source pixel maps to the same integer-sized block in the default mode.
- Character, tile, font, and interface proportions never change when resizing.
- No visible sprite clipping, edge shimmer, or frame-to-frame shape changes are introduced.
- The native view matches the original GBA composition.
- Wider views expose only valid game-authored content; no stale VRAM, wrapped map edges, missing actors, or incorrect camera behavior.
- Battles, menus, dialogue, and transitions keep their own validated framing.
- Presentation settings do not alter canonical game state or save compatibility.

## Current limitation

Integer upscaling makes existing pixels cleaner and more legible at HD output sizes; it does not invent new source detail. Increasing authored detail would require a separate, carefully verified asset-remaster pipeline and is outside this display-scaling phase.

## Original Mode regression test

Run the project-level presentation check with:

```sh
bash tools/test_original_presentation.sh
```

The script initializes only the pinned engine and its presentation-core submodule,
applies the same local patches as `build.sh`, verifies the default pixel-perfect
settings, and runs the shared SDL presentation tests. It also checks the game's
native 240x160 layout at 720p, 1080p, 1440p, 4K, a non-standard window size, and
a window smaller than the native image.

This is an automated geometry and pixel-copy regression gate. It does not replace
visual validation inside the game: title, dialogue, menus, exploration, battles,
effects, and transitions still need direct PNG captures from real gameplay.

## Original-mode graphics code audit — 2026-12-28

The source review found and corrected two widescreen-path defects:

- The frame callback supplied a tilemap provider but never enabled
  `g_ws_authored_margin_layers`. The GBA PPU intentionally fails closed when
  authored margin layers are not authorized, so the expanded field could stay
  black despite a valid full-map source. The callback now enables authored
  margins only when the Widescreen feature is active and both scene layers pass
  the live map/ring checks. Other scenes remain logically native; fullscreen host presentation fills the monitor without linear filtering.
- Tilemap bounds used a 32-bit `address + size` expression. A wrapped sum could
  make an out-of-range guest address pass the validation check. The new range
  helper validates alignment and the complete tilemap size using subtraction
  within the EWRAM address window.

The reset path now clears the provider it owns and disables authored margins,
preventing a stale field-rendering policy from surviving a feature reset.
Automated checks cover the enabled/disabled/invalid-scene policy and EWRAM
boundary, alignment, empty-range, and overflow cases.

**Still requiring in-game visual validation:** BG3 deliberately keeps its
native wrapped tilemap in the widened margins, and arbitrary OBJ sprites are
not yet independently reconstructed for the extra columns. Their appearance
must be checked in real field scenes before the native widescreen setting is
treated as visually complete. The Original Mode native 240x160 path is not
changed by these fixes.

The automated workflow currently checks geometry and presentation-copy
behavior; it does not replace direct captures of title, dialogue, menus,
exploration, battles, effects, and transitions.

### Follow-up audit: native OBJ sprites at expanded edges — 2026-12-28

The widescreen feature was also missing the engine's opt-in
`g_ws_obj_native_clip` policy. Without it, a game sprite deliberately parked
just beyond native X=0..239 can be rasterized into the newly exposed columns.
The engine already has a focused PPU regression test proving that this flag
hides only those margin pixels and leaves an OBJ inside the native viewport
unchanged.

Craftknight now enables native-object clipping while its widescreen feature is
requested, including invalid/non-field scenes, and clears the flag during
feature reset. In invalid scenes the map provider is no longer published;
the game framebuffer remains on its native scene policy. The project-level policy test covers the enabled,
disabled, and invalid-scene states. The pinned engine's existing PPU test
covers the pixel-level clipping behavior.

BG3 is still intentionally kept on its native wrapped tilemap in the widened
columns. Whether this produces visible repetition depends on the actual BG3
content in each field scene; that requires captured gameplay frames and has not
been changed speculatively.
