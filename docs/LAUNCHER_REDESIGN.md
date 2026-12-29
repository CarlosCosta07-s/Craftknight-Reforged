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

- A compact top navigation for Jogar, Configurações, Mods, and Ferramentas. A separate library browser is outside this single-game launcher's current scope.
- A large hero area for the game's own artwork, title, and PC-port identity.
- A clear Player 1 controller panel with the detected device, connection state, and Configure action.
- Supporting information for ROM verification, PC-port status, and game/session details only when those values are available from the runtime.
- A persistent bottom action area with the existing skip-launcher preference and a prominent green JOGAR action.

The desktop layout should reflow at smaller window sizes. The hero and controller panel can stack, but buttons and status must remain readable and reachable. The same palette should carry through the Settings, Mods, and Assist Tools pages.

## Implemented

- Per-game palette at `assets/launcher/theme_game.ini`.
- CMake post-build staging to `assets/theme_game.ini`, read by the pinned `recomp-ui` launcher.
- Optional local artwork inputs:
  - `CRAFTKNIGHT_LAUNCHER_BOXART`: local 24-bit or 32-bit TGA staged as `assets/img/boxart.tga`.
  - `CRAFTKNIGHT_LAUNCHER_BRAND`: local 32-bit TGA staged as `assets/img/brand_game.tga`.

Artwork is not bundled into the public repository. Supply local artwork that you are entitled to use when configuring a build:

```sh
cmake -S . -B build \
  -DCRAFTKNIGHT_LAUNCHER_BOXART=/path/to/your/boxart.tga \
  -DCRAFTKNIGHT_LAUNCHER_BRAND=/path/to/your/brand.tga
```

## Remaining renderer work

The per-game palette and optional assets are integrated, but they do not by themselves rearrange the launcher into the complete game-page composition. The launcher renderer lives in the pinned `recomp-ui` submodule; this repository's `src/ui/` is used for in-game PC menus. The next implementation step is therefore a project-owned launcher-renderer extension/fork or a clean upstream extension point, not edits to the in-game menu files.

That work must preserve the real launcher actions and state: ROM selection and verification, controller discovery/configuration, Settings, Mods, Assist Tools, skip-on-boot persistence, Play, and quit. Any session/build metadata shown must come from real data; omit it rather than display a made-up status or timestamp.

## Validation still required

The files are committed, but the rebuilt Windows executable has not yet been launched here. The next visual validation must check wide and narrow windows, missing and verified ROM states, connected and disconnected controllers, keyboard/gamepad focus, and every existing launcher page. The original game startup and save behavior must remain unchanged.
