# Launcher redesign

## Visual direction

The launcher is a game page for a PC release, not a generic emulator settings window. Its visual direction takes high-level cues from the game-detail pages on PlayStation 5, Xbox Series X|S, and Steam: one selected title dominates the screen with its own artwork, the primary action is immediately visible, and useful game/session details sit in compact supporting cards. It does not reproduce platform logos, icons, or exact screen layouts.

The palette is intentionally limited:

- Near-black and deep graphite for the overall canvas.
- Electric blue for navigation, selected states, outlines, and keyboard/controller focus.
- Vivid green for the primary Play action and positive states such as a verified ROM or connected controller.
- White and cool gray for legible text.

Gold, parchment, and medieval ornamental frames are not part of the launcher UI. The game's original fantasy identity should come from its own cover, logo, and background artwork rather than decorative UI borders.

## Main game page

The target page is composed of:

- A compact top navigation for Jogar, Configurações gerais, Ferramentas, and Mods when the community package provider is available. Gameplay options such as difficulty, aspect ratio, and mouse navigation are not launcher settings; they live in the game's own COMMAND/Options screens. A separate library browser is outside this single-game launcher's current scope.
- The Mods page is reserved for community-created data packages. It does not host difficulty, widescreen, mouse navigation, COMMAND, Options, or any other feature already compiled into the game.
- A large game-art/game-information card.
- A supporting Player 1 area with the detected device, connection state, and Configure action.
- Optional system panels under the controller when the active profile provides them.
- A persistent bottom action area with the existing skip-launcher preference and the green JOGAR action.

The page must reflow at smaller window sizes. The hero and controller panels can stack, but buttons and status must remain readable and reachable. The same palette should carry through Settings and system-level Assist Tools.

## Implemented

- Per-game palette at `assets/launcher/theme_game.ini`.
- CMake post-build staging to `assets/theme_game.ini`, read by the pinned `recomp-ui` launcher.
- A Craftknight-only dashboard composition patch in `tools/patch_launcher_ui.py`. CMake builds a generated copy of the pinned ImGui launcher translation unit; the original `recomp-ui` submodule checkout is not modified.
- On wide GBA launcher windows (at least 980 logical pixels), the game/artwork card receives roughly 62% of the available width and the controller plus available system panels are grouped on the right. Both columns fill the available dashboard height; other profiles and narrow windows keep the shared upstream layout.
- The patcher verifies that the required upstream panel declarations and the community Mods navigation still exist before modifying the generated source. Unknown renderer shapes fail closed instead of generating a likely broken build.
- The community Mods navigation and its dashboard spacing remain intact; the title enables the catalog separately through `mod_game_id`.
- A unit test suite covers patch insertion, idempotency, missing upstream panel contracts, responsive sizing, minimum details-column width, optional-panel ordering, and the locked-device behavior.
- CI checks out the exact pinned `recomp-ui` revision and runs the patcher against its real `launcher_imgui.cpp`, in addition to the synthetic unit tests.
- Optional local artwork inputs:
  - `CRAFTKNIGHT_LAUNCHER_BOXART`: local 24-bit or 32-bit TGA staged as `assets/img/boxart.tga`.
  - `CRAFTKNIGHT_LAUNCHER_BRAND`: local 32-bit TGA staged as `assets/img/brand_game.tga`.

To use the supplied cover, place `SummonNight2_BoxArt.tga` at `assets/launcher/SummonNight2_BoxArt.tga`; CMake auto-detects it when no explicit box-art path is set. Alternatively pass an explicit local TGA path:

```sh
cmake -S . -B build \
  -DCRAFTKNIGHT_LAUNCHER_BOXART=/path/to/your/boxart.tga \
  -DCRAFTKNIGHT_LAUNCHER_BRAND=/path/to/your/brand.tga
```

Artwork is not bundled into the public repository. Use locally supplied material that you are entitled to use.

## Remaining work

The first renderer slice creates a responsive two-column game page while retaining the upstream model and the launcher actions needed to select the game and configure system input. It is not yet a full-bleed store-style hero with a separate synopsis, screenshots carousel, or library browser. The native game still needs an in-game Mod Manager comparable to Eidos' title-menu flow; the current first slice exposes package installation and selection in the launcher only. Those elements should be added only when the launcher has reliable data/artwork and real actions to back them.

The next visual pass should refine the game card and supporting cards, then compare the live Windows executable at wide and narrow window sizes. Any future renderer change must preserve ROM selection/verification, controller discovery/configuration, system Settings, Assist Tools, skip-on-boot persistence, Play, quit, and error handling. No placeholder status, session time, install size, or progress indicator should be invented.

## Validation status

The patch-generation script is covered for syntax, insertion, idempotency, fail-closed behavior, preservation of the Mods navigation, and responsive child sizing. CI also generates the patched translation unit from the exact pinned renderer source. The Windows executable has not yet been rebuilt and launched with the new dashboard or a community package, so its visual layout, focus movement, package installation, and controller behavior still require runtime validation.
