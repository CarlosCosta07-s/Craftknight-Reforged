# USA ROM asset-audit baseline

## Verified source identity

The baseline below was measured from the local USA source dump supplied for
development. The file is intentionally not stored in this repository.

| Field | Value |
|---|---|
| Internal title | `SWORDCRAFT2` |
| Game code | `BSKE` |
| Size | 16,777,216 bytes (16 MiB) |
| SHA-1 | `cbc4382b1fff2e1b2d3112ae8fbf290aec662121` |
| CRC32 | `1EAC1F48` |

The identity matches `game.toml` and the pinned constants in
`tools/scan_gba_graphics.py`.

## Structural scan result

A local, non-exporting audit was run with the same bounded GBA BIOS LZ77
type-`0x10` detection and SC/CG container-validation rules used by the
repository scanner: 32-byte minimum expansion and 2 MiB maximum expansion.
Only counts and source identity were retained; no decoded art was written.
The audit found:

- **2,810** LZ77 candidates.
- **1,454** candidates with recognized title-specific SC/CG resource headers.
- **1,454 / 1,454** recognized resource headers passed the structural checks.

| Container | Family | Count |
|---|---|---:|
| CG4 | 4bpp character graphics and palettes | 612 |
| SC4 | 4bpp screen/tile-map data | 774 |
| CG8 | 8bpp character graphics and palettes | 32 |
| SC8 | 8bpp screen/tile-map data | 36 |

Among the recognized SC resources, the dimension/payload checks produced
these screen-map layout hypotheses:

| Hypothesis | Count |
|---|---:|
| Dense 16-bit BG entries | 735 |
| Padded 64×32 16-bit GBA screen block | 40 |
| Padded 32×32 16-bit GBA screen block | 28 |
| Dense 8-bit tile indices | 7 |

These are format-level hypotheses, not confirmed scene assignments. A valid
SC header does not prove which character set, palette, screen, map, or room
uses it. Raw pointer-like matches are also heuristic and require code/data
flow confirmation.

## Reproduce locally

Run the project scanner against your own verified dump:

```sh
python tools/scan_gba_graphics.py roms/swordcraft2_usa.gba --out build/asset-audit
```

To decode candidate blocks for local inspection only:

```sh
python tools/scan_gba_graphics.py roms/swordcraft2_usa.gba --out build/asset-audit --extract
```

The index and decoded working files belong under ignored `build/` directories.
Do not commit the ROM, decoded graphics, palette data, screenshots, or other
copyrighted game assets.

## What this enables next

The scan establishes that the ROM contains a large population of structurally
valid CG4/SC4 resources, with smaller CG8/SC8 populations. It is a useful
offline discovery inventory for tile atlases and resource-pair candidates.

It does **not** identify the first town scene or prove that a particular
container is currently loaded. The next remaster milestone remains a live
Original Mode capture of a representative outdoor town. The captured BG
registers, VRAM, palette, OAM, EWRAM and screen image must be used to map
visible layers and sprites to the offline candidates before building scene
geometry. This prevents the remaster from assigning the wrong tiles or
inventing missing room data.
