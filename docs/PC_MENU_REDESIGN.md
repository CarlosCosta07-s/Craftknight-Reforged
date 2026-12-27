# PC menu redesign — asset-led implementation

## Product rule

Every player-facing screen should feel like a PC release of **Summon Night:
Swordcraft Story 2**, not like a GBA image stretched to fill a desktop window.
The redesign must preserve the game's visual identity by reusing assets from the
player's own verified USA dump. It must not replace those assets with unrelated
Pokémon features, generic fantasy artwork, or newly invented character art.

The redesign is a presentation layer. It must not silently change game rules,
script timing, inventory values, forge outcomes, battle calculations, save data,
or the underlying static-recompiled game code.

## Scope to inventory and rebuild

The menu inventory must be created from real play sessions and include every
reachable player-facing screen, not only the pause/settings surface:

- Title, name entry, continue/load, and save/confirmation prompts.
- Field menu, character/status pages, inventory, equipment, and item details.
- Weapon selection, weapon information, crafting/forge steps, and results.
- Shops, purchases, sell/confirm flows, and mission/quest information.
- Dialogue choices, partner interactions, and tutorial/notice panels.
- Battle command selection, item/skill selection, battle status, and results.
- Any submenus, nested lists, disabled states, context prompts, and transitions
  discovered during the complete playthrough.

The list is an inventory target, not a claim that each screen has already been
identified in the ROM.

## Original-asset pipeline

The source ROM is a local build input only. The repository must contain tools,
source code, schemas, and tests — never the ROM, decoded graphics, extracted
font atlases, or generated source that embeds those copyrighted bytes.

tools/scan_gba_graphics.py is the first discovery step. It validates the exact
USA source image used by game.toml, indexes candidate GBA BIOS LZ77 type-0x10
streams, records aligned ROM-pointer references, and can export decoded blocks
to a local build/asset-audit/ directory. It deliberately labels those entries
as candidates rather than pretending every stream is a menu texture.

The next asset-analysis pass must correlate each candidate with live graphics
state from the relevant screen:

- VRAM tile data and tilemaps (including the correct 4bpp/8bpp interpretation).
- Background and object palettes, transparency, priority, and tile flips.
- OAM sprite attributes, affine transforms, and sprite grouping.
- Font tile data, glyph metrics, text encoding, and control codes.
- The exact scene/menu state and the source ROM address or runtime memory range.

An asset is not approved for UI use until it has been visually compared with
the running game and its usage has been identified. The atlas/index metadata
must retain the source ROM identity and source offsets so that future builds can
recreate the same assets from a user's own dump.

## PC presentation contract

The native game view and the PC menus are separate concerns. The original game
continues to render and run on its native timing; the PC presentation layer
organizes the same visual material into desktop-friendly screens.

- **Responsive layout:** usable at 16:9, ultrawide, and resizable window sizes;
  no squashing, accidental cropping, or stretching of pixel art.
- **Asset fidelity:** preserve the original palette, outline, iconography, and
  font character. Use nearest-neighbour/integer scaling by default; optional
  xBR/ScaleFX presentation filters remain user-selectable.
- **Mouse:** hover feedback, direct row/card selection, scrollable lists,
  tooltips, and explicit confirmation for destructive or irreversible actions.
- **Keyboard:** visible focus, configurable bindings, predictable Enter/Escape
  behavior, and no loss of existing GBA-equivalent shortcuts.
- **Gamepad:** full directional navigation, accept/back, page navigation, and
  consistent focus retention when moving between mouse and controller.
- **Accessibility:** independent UI scale, legible contrast, adjustable text
  speed where the original engine exposes it, and no information conveyed by
  color alone.
- **Gameplay integrity:** UI navigation must issue the same logical game
  commands as the original menu; it must not write arbitrary guest memory or
  invent game-state shortcuts.

Menus should use responsive PC layouts while field gameplay uses a separately
validated camera/view policy. A 16:9 menu does not prove that the overworld can
safely reveal more tiles. Battle scenes and full-screen transitions may retain
their native composition when no game-authored wide layout is available.

## Settings catalog

PC-only presentation settings belong in the host settings layer and must remain
separate from the game's own save options. The catalog should include, when
implemented and tested:

- Display: windowed/fullscreen, window size, aspect policy, UI scale, and
  original/PC-enhanced menu presentation.
- Graphics: original pixels, optional xBR/ScaleFX filtering, and any future
  high-resolution presentation that has a verified renderer path.
- Input: keyboard remapping, gamepad remapping, mouse navigation, and focus
  preference when multiple devices are active.
- Audio: master volume and independent music/effects controls only if the
  original audio path supports independent channels without changing emulation.
- Accessibility: text speed and other settings only when they can be wired to a
  real game setting or a safe host-side presentation preference.
- Save/system: the runtime's save-state and exit actions, clearly separated
  from the game's own in-world save flow.

Do not expose placeholder toggles. A row must have a real getter, setter/action,
persistence policy, and a test before it appears in the menu.

## Delivery gates

1. Finish the menu/scene inventory and capture a baseline for every screen.
2. Identify and verify the original UI graphics, palettes, font, and tilemaps.
3. Build an asset manifest generated locally from the exact source ROM.
4. Implement the PC-native menu renderer and input/focus model, keeping game
   logic and original save semantics unchanged.
5. Port one complete screen family at a time, starting with the main field menu
   and inventory/equipment, then forge/shop, dialogue, and battle menus.
6. Compare every ported screen with the baseline on Windows and Linux at native,
   16:9, ultrawide, and resized-window layouts.
7. Test keyboard, mouse, and gamepad navigation, localization, save/load,
   screen transitions, and fallback to the authentic original menu.

## Current status

- The exact 16 MiB USA ROM identity used by the project was verified locally.
- The scanner found 2,810 LZ77 candidates; these are not yet classified as UI
  graphics and do not establish which menus use them.
- Five unit tests cover literal decoding, back-references, malformed streams,
  truncation, and the expansion-size limit.
- No ROM, extracted assets, menu screenshots, generated graphics, or font data
  were added to the repository.
- No in-game menu is yet claimed to have been redesigned. The actual redesign
  starts after the screen-to-asset mapping and runtime interaction points are
  verified; guessing offsets would risk corrupting menus and gameplay.
