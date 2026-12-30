# Play modes and experimental isolation

## Product decision

Craftknight Reforged will ship two independent executable targets for the same game:

1. **Original Mode** — the existing port and its current presentation. This is the stable, default mode and must remain available throughout development.
2. **Experimental Remaster Mode** — the optional 2.5D presentation described in [GRAPHICS_REMASTER.md](GRAPHICS_REMASTER.md). It is experimental and must never replace or silently modify Original Mode.

The remaster is a separate application, not a replacement release and not a reason to remove the current port. Both executables are generated from the same game configuration and share the same gameplay source; the remaster target adds its own presentation host. The game logic must not be forked or independently reimplemented.

## Non-negotiable isolation rules

- Original Mode remains the default on new installations.
- Original Mode must keep its existing renderer, GBA framebuffer composition, scene behavior, controls, game timing, save handling, and current settings.
- Experimental Remaster Mode is opt-in and starts only after the player explicitly selects it.
- No remaster-only renderer, shader, camera, asset manifest, lighting system, scene reconstruction code, header, or runtime hook may be compiled into the Original Mode executable.
- The experimental renderer must live behind a separate module/backend boundary. It may observe approved game state, but it must not own or mutate the canonical GBA bus, CPU, PPU state, collision data, scripts, timers, input state, or save data.
- Remaster-specific state (scene caches, meshes, textures, lights, camera interpolation, render targets, and diagnostics) is local presentation state. It is not serialized into original save files or save states.
- If a scene is unsupported, its map data is incomplete, its resources cannot be loaded, or the experimental renderer reports an error, the remaster path must fail closed and display the authentic original frame.
- A failed build, launch, or renderer initialization in the experimental executable must not prevent Original Mode from building or starting.
- No experimental setting may silently change Original Mode settings or the player's existing progress.

## Renderer boundary

The stable executable remains:

`CraftknightReforged → original game logic → existing GBA PPU → original host presentation`

The experimental executable is built independently:

`CraftknightRemaster → same original game logic → read-only presentation snapshot → remaster host → experimental 2.5D renderer`

The shared source of gameplay truth is compiled into each executable. The remaster host is linked only into `CraftknightRemaster`; it cannot write values back into the game simulation. The renderer may read approved frame data and present a reconstructed scene, with the original framebuffer retained as an in-process fallback for unsupported scenes.

The future launcher choice will start one executable or the other. It will not switch renderers inside a running process. Avoid maintaining two divergent copies of the game's CPU, event, collision, battle, inventory, or save logic.

## Mode selection and persistence

When the experimental executable is ready for player-facing testing, the launcher will expose two separate launch actions:

- **Play Original** — starts `CraftknightReforged` and remains the default.
- **Play Remaster (Experimental)** — starts `CraftknightRemaster`.

The launcher must never expose a remaster action when that executable is absent or has not passed its startup and fallback checks. It must not silently replace the stable executable. The player can return to Original Mode by launching its separate executable.

Do not expose the option before the remaster application has a working backend, reliable fallback, and verified save-path compatibility. A placeholder toggle is not acceptable.

If the experimental mode ever introduces actual gameplay-rule changes rather than presentation changes, those changes require a separately reviewed design and separate save compatibility/profile policy. The initial 2.5D remaster must not change gameplay rules.

## Failure containment

The experimental mode must be designed to fail safely:

1. Validate renderer availability before the experimental executable begins presenting remastered scenes.
2. Validate the current scene descriptor and all required assets before using the remaster scene.
3. Keep the original framebuffer available as a complete fallback.
4. Treat missing meshes, invalid scene coordinates, unsupported sprite projections, and resource allocation failures as remaster failures, not as permission to guess.
5. Release only resources owned by the remaster process when that executable exits.
6. On any recoverable rendering failure, keep the original framebuffer visible inside the remaster executable, log the problem, and leave canonical game state untouched.
7. Keep experimental logs and captures separate from normal-mode diagnostics.

The process and core game must not depend on experimental GPU resources. If the renderer cannot create its context or render targets, the original renderer continues normally.

## Repository layout boundary

The experimental implementation lives under `src/remaster/`, including its own `main.cpp` and `host/` adapter. It owns scene manifests, asset metadata, camera, geometry, materials, lighting, sprite compositor, and renderer lifecycle. The stable `src/main.cpp` must not include remaster headers or register remaster callbacks.

Keep `CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP` disabled by default. The stable executable must not compile or link any file from `src/remaster/` and must not depend on generated remaster assets to boot. The offline renderer/test target remains independently optional.

The existing `src/` game hooks and GBA runtime path remain the stable foundation. Existing asset-audit tools may be reused as read-only discovery utilities; remaster-generated geometry and local ROM-derived working files remain in ignored `build/` directories.

## Test gates before enabling the mode selector

- The Original Mode target builds without compiling or linking any remaster module.
- Original Mode boots and plays with no experimental renderer initialized.
- Original Mode output, controls, gameplay, save/load, and frame timing match the established baseline.
- The Remaster target builds and launches as a separate process; failure to build or launch it does not affect Original Mode.
- Missing or invalid experimental assets always show the original frame.
- Deliberately forcing an experimental renderer initialization failure does not prevent Original Mode from booting.
- Deliberately forcing a remaster scene failure returns to Original Mode without changing canonical game state.
- Both executables resolve the same default ROM-adjacent save and state files; custom launcher save paths are also verified before release.
- The experimental module can be disabled or removed without deleting or rewriting Original Mode files.

## Current implementation status

Original Mode is the stable executable. Its entry point and CMake source list contain no remaster host, and the default build does not create the experimental application.

The repository now has an opt-in `CraftknightRemaster` executable with its own `src/remaster/main.cpp` entry point. It reuses the shared title configuration and gameplay source but links `src/remaster/host/remaster_mode.cpp` and the remaster field runtime only into that target. The build option `CRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP` is OFF by default. Automated source-level tests check that the stable target stays free of remaster modules.

The separate C++ CPU reference still contains the presentation contract, mesh/sprite renderer, surface shading, validated BG/OBJ texture and tilemap catalogs, flat tilemap mesh generation, and calibrated scene assembly. An offline preview accepts validated catalogs and calibration files. The previously reported isolated pipeline test result (nine CTest suites and 111 Python tests on commit `01cfa4f`) refers to that earlier renderer state; it is not evidence that the new executable has built or run.

The new executable boundary is an architectural step, not a completed remaster release. The game-window path still needs live scene capture verification, a production GPU backend, broader 3D room reconstruction, reliable fallback checks, and save compatibility tests across both executables. The launcher selector remains hidden until those gates pass. Original Mode continues to build and run independently.
