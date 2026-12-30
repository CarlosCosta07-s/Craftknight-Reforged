# Static GBA port reference study

**Research date:** 30 December 2026  
**Project:** Craftknight-Reforged — Summon Night: Swordcraft Story 2 (USA)

This document records external, public GBA static-recompilation projects and extracts techniques that are relevant to this port. It is a design and validation reference, not a claim that the features below already work in Craftknight-Reforged.

## 1. What the reference projects demonstrate

The RetroPortingToolKit GBARecomp project lists several public game integrations. The list is useful because the games use different, title-specific presentation strategies rather than a universal "make every GBA game widescreen" switch.

| Reference project | Publicly documented techniques | What we should learn |
|---|---|---|
| [The Legend of Zelda: The Minish Cap](https://github.com/RetroPortingToolKit/MinishCapRecomp) | Adaptive widescreen with room-aware margins; the original 240×160 view remains available. | Expand a scene only when its room data and boundaries prove that extra content is valid. |
| [Mario Kart: Super Circuit](https://github.com/RetroPortingToolKit/MarioKartSuperCircuitRecomp) | Adaptive race view, optional 60 FPS track presentation, higher-resolution track sampling, and two-player link-cable netplay. | Keep enhancements opt-in and title-specific. Track rendering can be enhanced without replacing original sprite and HUD art. |
| [Mega Man Zero](https://github.com/RetroPortingToolKit/MegaManZeroRecomp) | Optional fixed/adaptive expanded stage views up to 480×160; menus retain their native layout. | Treat gameplay view expansion and menu presentation as separate systems. |
| [Dragon Ball Z: The Legacy of Goku / II / Buu's Fury](https://github.com/RetroPortingToolKit/DragonBallZLegacyOfGokuRecomp) · [II](https://github.com/RetroPortingToolKit/DragonBallZLegacyofGokuIIRecomp) · [Buu's Fury](https://github.com/RetroPortingToolKit/DragonBallZBuusFuryRecomp) | Adaptive widescreen; the game integrations widen authored field planes and maintain actor visibility. | A wider camera is not enough: map streaming, entity visibility, and scene boundaries must be handled together. |
| [Super Mario Advance 2](https://github.com/RetroPortingToolKit/SuperMarioAdvance2Recomp) | Scene-aware adaptive widescreen. | Use per-scene capability checks rather than assuming that all maps have safe margins. |
| [Super Mario Advance 4](https://github.com/RetroPortingToolKit/SuperMarioAdvance4Recomp) | Native gameplay, launcher, controller support, and save states. | Keep launcher/device setup and in-game presentation integrated with the native executable. |
| [Pokémon Emerald](https://github.com/RetroPortingToolKit/EmeraldRecomp) | Flash 1M saves, RTC, native gameplay, cable netplay, and initial Wireless Adapter/Union Room support. | Cartridge-specific hardware must be modeled and validated; the fact that a title boots is not proof that all peripheral paths work. |
| [WarioWare: Twisted!](https://github.com/RetroPortingToolKit/WarioWareTwistedRecomp) | Controller motion and phone gyroscope paths. | Host input should map to the original game's actual hardware input model, not shortcuts that bypass it. |
| [Shrek Movie (GBA Video)](https://github.com/RetroPortingToolKit/ShrekGBAVideoRecomp) | Complete movie playback using a 64 MiB Matrix Memory mapper. | The memory-map and cartridge profile are part of compatibility, not just CPU translation. |

The framework's public documentation describes the common pipeline: analyze ARM7TDMI ARM/Thumb code, emit sharded native C++, then compile it with the shared GBA hardware/runtime layer. It explicitly describes adaptive widescreen as a genuinely wider logical view—not stretching, cropping, or zooming—and leaves room/field streaming, sprite clipping, camera policy, menus, and HUD placement to each game integration.  
References: [GBARecomp project](https://github.com/RetroPortingToolKit/gbarecomp), [architecture notes](https://github.com/RetroPortingToolKit/gbarecomp/blob/main/docs/ARCHITECTURE.md).

### Additional useful ports and toolkits

- [GTA Advance Recomp](https://github.com/SlickAmogus/GTAAdvanceRecomp) is a GBARecomp-based PC port with a native scene renderer, keyboard/mouse controls, in-game PC options, and a mouse path for the game's own menus. Its repository separates host controls, mouse-menu support, scene composition, reverse-engineering tools, and launcher code. This is a useful integration reference for PC input and rendering boundaries, although its game engine is different from Swordcraft Story 2.
- [JRickey/gba-recomp](https://github.com/JRickey/gba-recomp) is a separate Rust-based GBA static-recompilation toolkit, not the engine currently pinned by this project. Its published design discusses a faithful hardware-audio baseline and optional higher-quality resampling. This is a research reference only; it is not evidence that its audio path can be dropped into GBARecomp or this title.
- [pret/pokefirered](https://github.com/pret/pokefirered) is a decompilation project, not a static-recompilation port. Its disassembly, symbols, and engine documentation can be useful for general GBA research, but its workflow and artifacts must not be confused with the ARM-to-native-C++ static recompilation used here.

## 2. Implications for the Original Mode

Original Mode remains the correctness baseline. Enhancements must be measured against the exact USA revision identified by the project configuration.

1. **Keep the native frame as the oracle.** Retain the authentic GBA framebuffer and compare direct captures at the same game state. Do not use screenshots of a photographed monitor as the only visual test.
2. **Separate simulation from presentation.** Do not increase or alter game logic timing to make a display target look smoother. Host rendering, scaling, window resize, menu animation, and diagnostics must not change guest input timing, scripts, battle calculations, or saves.
3. **Preserve pixel structure by default.** Nearest-neighbour remains the safe default. Any future high-resolution filtering or reconstruction must be optional and validated against the native image.
4. **Expand the field view only with evidence.** The existing 284×160 field path should remain scene-gated. Do not widen title screens, menus, dialogue, battles, or unsupported rooms just because the desktop window is wide.
5. **Use one input contract everywhere.** Keyboard, gamepad, and mouse navigation should issue the same logical GBA menu actions. Keep focus visible, handle device changes without losing selection, and make back/confirm behavior consistent.
6. **Complete screen families, not isolated widgets.** Capture and validate the whole title/load/save, field menu, status, inventory, equipment, forge, shop, dialogue, battle-command, and battle-result flows. Disabled items, nested pages, confirmation prompts, and transitions count as part of each family.
7. **Do not trade fidelity for a benchmark number.** First record a stable performance baseline; then optimize the measured CPU or renderer bottleneck and compare the output again.

### Menu and launcher direction

The current launcher patch customizes the GBA dashboard at wide sizes while retaining the upstream launch model, controller setup, Mods navigation, Settings, Assist Tools, ROM validation, and Play behavior. The next pass should polish its spacing, artwork hierarchy, scaling, keyboard/controller focus, and narrow-window reflow without replacing working upstream actions.

The launcher currently has one real Play action. A separate Original/Experimental Remaster choice must not be drawn as a decorative or nonfunctional button. Add the two launch actions only when the launcher can verify that both executable targets exist and that the remaster startup/fallback checks passed. Until then, Original remains the default and the experimental executable remains an explicit, separate build/run target.

Game-specific controls belong in the game's native UI, not in the community Mods catalog. Mods remain optional community data packages; built-in display, controls, audio, accessibility, and gameplay-compatible port features must remain native.

## 3. Implications for Experimental Remaster Mode

The remaster is a separate presentation path. Its renderer may observe game state, but it must not modify the canonical GBA simulation, save data, collision, scripts, inventory, or input.

### Implemented CPU-path optimizations and remaining measurements

The live field renderer in `src/remaster/field_runtime.cpp` remains CPU-based. The static triangle depth order is now cached by camera yaw and pitch. When the camera only pans or the output scale changes, the renderer reprojects vertices and recalculates screen visibility but reuses the existing sorted triangle order. This is valid because moving the camera target subtracts the same depth offset from every static vertex, so relative triangle depth order does not change. A yaw or pitch change invalidates the order and rebuilds it. The diagnostic `Scene::depth_order_rebuild_count()` exposes how often this happens.

The cloud renderer now keeps its column lookup and per-cloud shift arrays as scene-owned scratch buffers. Their capacity is reused across frames rather than allocating fresh local vectors every draw. These changes do not alter the original game simulation or the Original Mode executable.

A synthetic C++ regression test compares the cached renderer with a freshly loaded scene after camera panning, camera rotation, and output-scale changes. It also checks that panning and scaling reuse the depth order while rotation rebuilds it. This protects correctness; it does not yet establish a measured frame-time gain on an actual captured Swordcraft scene.

Other candidates to measure—not assumptions to optimize blindly:

- Measure the cost of per-frame projection, visibility culling, and depth-buffer clearing separately.
- Cache palette/fade lookup tables when the palette and blend registers have not changed.
- Avoid rebuilding static scene data when only camera translation or player position changes.
- Measure sprite/actor composition separately from static terrain rasterization.
- Keep dynamic resolution changes stable with a cooldown and explicit quality policy; do not silently blur or distort the GBA sprite textures.
- Profile at 720p, 1080p, 1440p, and 4K. Record mean, median, 95th percentile frame time, output scale, and scene triangle count.

The current executable-side host has an adaptive fallback from 3× to 2× output scale when its moving frame-time average is too high. That is a useful safeguard, not a substitute for a measured frame-time budget or a GPU renderer. The separate CPU reference renderer and the current field-scene runtime should be benchmarked independently.

### Visual correctness gates

- Preserve the original GBA framebuffer as a fallback for any unknown scene or invalid/missing asset.
- Validate camera families separately: top-down/cardinal exploration, side-on battle, and 2D menus/dialogue.
- Preserve original sprite pixels, palette, transparency, flip, frame timing, and depth order.
- Do not let a wider view reveal blank map edges, unstreamed tiles, stale objects, or invalid actor visibility.
- The remaster must keep its own camera, lighting, render-target, cache, and diagnostic state; none of that belongs in the Original Mode executable or original save files.

## 4. Recommended implementation order

1. **Repair and expand automated validation.** Keep both entry points compiling and verify that they share the same native title configuration.
2. **Polish the launcher.** Improve the game page, card proportions, artwork handling, responsive layout, input focus, and error states; do not expose a fake mode-selection button.
3. **Stabilize common PC menus.** Use one focus/input model and test keyboard, mouse, and physical gamepad paths on real windows.
4. **Finish original screen coverage.** Port one complete menu family at a time from verified local captures.
5. **Profile the original runtime.** Measure guest/native dispatch, PPU composition, audio, input, and host presentation independently before changing the pinned engine.
6. **Optimize the remaster's CPU hot path.** Prototype cached depth ordering and lookup tables behind tests; preserve the existing output as a reference.
7. **Add a GPU backend only after the CPU path is a correctness oracle.** Keep backend selection private to the remaster executable and retain fail-closed fallback.
8. **Run cross-platform acceptance.** Test Windows and Linux, different display scales and window sizes, save/load, audio, and long play sessions.

## 5. Compatibility and provenance rules

The port uses a pinned GBARecomp and recomp-ui revision. Do not update either submodule merely because upstream has new features: compare the engine API, patches, licenses, and complete test/build results first. Keep ROMs, BIOS images, extracted game graphics, captures, generated ROM-derived code, and save files out of the public repository. Local inspection/build outputs belong under the ignored `build/` tree.

The source ROM is a user-supplied local build input. The public repository should continue distributing only the integration code, tools, manifests, tests, and build instructions—not the ROM or derived copyrighted game data.
