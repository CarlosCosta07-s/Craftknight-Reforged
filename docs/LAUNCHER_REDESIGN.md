# Launcher redesign

## Visual target

The launcher should feel like a PC edition of *Summon Night: Swordcraft Story 2*, not a generic emulator dashboard. The approved concept uses a restrained navy background, warm gold borders and highlights, parchment-colored text, and a strong game-art area.

The main dashboard is planned around three clear zones:

- A large game presentation area with the title, PC-port identity, and ROM verification status.
- A Player 1 controller card with the detected controller, connection state, and Configure action.
- A persistent footer with the skip-launcher preference, a real build/status label, and the primary Play action.

The secondary pages retain the existing Settings, Mods, and Assist Tools behavior, but inherit the same palette and visual language. At narrower window sizes, the game-art and controller sections should stack without clipping or compressing controls.

## Implemented in this first slice

- A per-game color file at `assets/launcher/theme_game.ini`.
- A post-build copy step that stages it as `assets/theme_game.ini`, where the pinned `recomp-ui` launcher already looks for per-game theme overrides.
- Optional local TGA artwork inputs:
  - `CRAFTKNIGHT_LAUNCHER_BOXART`: 24-bit or 32-bit TGA copied to `assets/img/boxart.tga`.
  - `CRAFTKNIGHT_LAUNCHER_BRAND`: 32-bit TGA copied to `assets/img/brand_game.tga`.

The artwork paths are optional and are not populated with copyrighted game images in the public repository. Supply artwork that you are entitled to use when configuring a local build. Example:

```sh
cmake -S . -B build \
  -DCRAFTKNIGHT_LAUNCHER_BOXART=/path/to/your/boxart.tga \
  -DCRAFTKNIGHT_LAUNCHER_BRAND=/path/to/your/brand.tga
```

## Still to implement

The palette and optional assets do not, by themselves, create the complete concept layout. The launcher renderer is provided by the pinned `recomp-ui` submodule, while this repository's `src/ui/` code is for in-game PC menus. The next structural slice must therefore change the launcher dashboard renderer through a project-owned extension/fork of that shared UI, rather than trying to reshape the in-game menu code.

That renderer work must preserve the existing ROM verification and file selection, controller detection/configuration, Settings, Mods, Assist Tools, skip-on-boot persistence, and Play/quit behavior. No placeholder control should be added unless it is connected to a real setting or action.

The build/version label in the visual concept is illustrative only; the implementation must display the version supplied by the host, or omit the label when no real version is available.
