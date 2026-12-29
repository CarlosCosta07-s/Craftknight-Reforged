# Play modes and experimental isolation

## Product decision

Craftknight Reforged will offer two ways to play the same game:

1. **Original Mode** — the existing port and its current presentation. This is the stable, default mode and must remain available throughout development.
2. **Experimental Remaster Mode** — the optional 2.5D presentation described in [GRAPHICS_REMASTER.md](GRAPHICS_REMASTER.md). It is experimental and must never replace or silently modify Original Mode.

The remaster is a separate presentation mode, not a replacement release and not a reason to remove the current port. Both modes initially run the same original game logic and rules. The difference is how the game is presented.

## Non-negotiable isolation rules

- Original Mode remains the default on new installations.
- Original Mode must keep its existing renderer, GBA framebuffer composition, scene behavior, controls, game timing, save handling, and current settings.
- Experimental Remaster Mode is opt-in and starts only after the player explicitly selects it.
- No remaster-only renderer, shader, camera, asset manifest, lighting system, or scene reconstruction code may be required by Original Mode.
- The experimental renderer must live behind a separate module/backend boundary. It may observe approved game state, but it must not own or mutate the canonical GBA bus, CPU, PPU state, collision data, scripts, timers, input state, or save data.
- Remaster-specific state (scene caches, meshes, textures, lights, camera interpolation, render targets, and diagnostics) is local presentation state. It is not serialized into original save files or save states.
- If a scene is unsupported, its map data is incomplete, its resources cannot be loaded, or the experimental renderer reports an error, the remaster path must fail closed and display the authentic original frame.
- A failed or disabled experimental renderer must not prevent Original Mode from starting.
- No experimental setting may silently change Original Mode settings or the player's existing progress.

## Renderer boundary

The stable path remains:

`Original game logic → existing GBA PPU → existing host presentation`

The remaster path is separate:

`Original game logic → read-only presentation snapshot → experimental 2.5D renderer → remaster compositor`

The two paths share only the authoritative game execution and explicitly approved read-only observations. The experimental path cannot write values back into the game simulation.

The renderer selector is the only point where the displayed presentation path changes:

- `original`: use the existing renderer exactly as the current stable port does.
- `experimental_remaster`: request the remaster renderer; if it is unavailable or fails validation, return to the original framebuffer and report a presentation warning.

Avoid duplicating or forking the game simulation. The project should not maintain two divergent copies of the game's CPU, event, collision, battle, inventory, or save logic.

## Mode selection and persistence

When the experimental renderer is ready for interactive testing, offer the choice in the game's own launcher/settings flow:

- **Original Mode (Recommended / Default)**
- **Experimental Remaster Mode (Experimental)**

The selection is a host-side presentation preference, independent from the game's progress save. It must be possible to return to Original Mode without modifying the game save or reinstalling.

Do not expose the option before there is a real working remaster backend and a reliable fallback. A placeholder toggle is not acceptable.

If the experimental mode ever introduces actual gameplay-rule changes rather than presentation changes, those changes require a separately reviewed design and separate save compatibility/profile policy. The initial 2.5D remaster must not change gameplay rules.

## Failure containment

The experimental mode must be designed to fail safely:

1. Validate renderer availability before switching.
2. Validate the current scene descriptor and all required assets before using the remaster scene.
3. Keep the original framebuffer available as a complete fallback.
4. Treat missing meshes, invalid scene coordinates, unsupported sprite projections, and resource allocation failures as remaster failures, not as permission to guess.
5. Release only resources owned by the remaster module when disabling it.
6. On any recoverable failure, switch presentation back to Original Mode without resetting the game or changing its canonical state.
7. Keep experimental logs and captures separate from normal-mode diagnostics.

The process and core game must not depend on experimental GPU resources. If the renderer cannot create its context or render targets, the original renderer continues normally.

## Repository layout boundary

The experimental implementation should be added under a dedicated directory, for example:

`src/remaster/`

It should own its scene manifests, asset metadata, camera, geometry, materials, lighting, sprite compositor, and renderer lifecycle. Existing original-mode source files should receive only a narrow, reviewed dispatch seam when integration becomes necessary.

Keep experimental build targets or feature flags disabled by default until the remaster can be tested without affecting the stable path. Do not make the original executable depend on generated remaster assets to boot.

The existing `src/` game hooks and GBA runtime path remain the stable foundation. Existing asset-audit tools may be reused as read-only discovery utilities; remaster-generated geometry and local ROM-derived working files remain in ignored `build/` directories.

## Test gates before enabling the mode selector

- Original Mode boots and plays with no experimental renderer initialized.
- Original Mode output, controls, gameplay, save/load, and frame timing match the established baseline.
- Experimental Mode can be entered and exited without restarting or resetting game progress, once the integration supports safe live switching.
- Missing or invalid experimental assets always show the original frame.
- Deliberately forcing an experimental renderer initialization failure does not prevent Original Mode from booting.
- Deliberately forcing a remaster scene failure returns to Original Mode without changing canonical game state.
- Save files and save states remain compatible when switching between the two presentation modes.
- The experimental module can be disabled or removed without deleting or rewriting Original Mode files.

## Current implementation status

Original Mode remains the stable implemented mode and is not linked to the
experimental renderer. The separate C++ CPU reference now includes the
presentation contract, mesh/sprite renderer, surface shading, validated BG/
OBJ texture and tilemap catalogs, flat tilemap mesh generation, and calibrated
scene assembly. A unified depth/composition buffer keeps true 3D camera depth
primary and applies GBA BG/OBJ priorities only at equal depth. All remaster
transforms are explicit inputs; screen-to-ground axes may be anisotropic or
oblique, while sprite texel size remains an independent uniform scale. The
tools do not guess screen-to-world scale or terrain height.

An offline CPU preview executable now accepts validated texture/tilemap
catalogs plus a strict calibration file and writes a PPM under ignored
`build/`. This is a development tool only; it is not connected to SDL, the
game runtime, or a player-visible mode selector.
The isolated pipeline passed eight CTest suites and 101 Python tests on commit
`c936a91`. This does not make the remaster a running in-game mode: there is
still no GPU/deferred backend, game-window/runtime integration, live scene
snapshot bridge, complete 3D room reconstruction, or fallback validation
inside the actual game. The player mode selector must remain hidden until those
integration gates pass. Original Mode remains the default and must not depend
on generated remaster assets.
