# Observed GBA graphics resource containers

The local USA-ROM audit recognizes four title-specific signatures inside GBA BIOS LZ77 (type 0x10) streams: SC4, SC8, CG4 and CG8. The scanner records numeric metadata and hashes. Decoded files, contact sheets and VRAM captures remain under the ignored local build/ directory; no ROM bytes or extracted game art are committed.

## Common container boundary

The recognized resources begin with a 32-byte header. The scanner checks the signature, header size where present, duplicated payload-length fields, and the bounds of every declared data range. The observed version word is recorded as raw metadata rather than interpreted as a version contract.

## SC4 / SC8 screen-data candidates

For SC4 and SC8, the observed header contains:

| Offset | Field | Read as |
|---:|---|---|
| 0x14 | width | little-endian u16 |
| 0x16 | height | little-endian u16 |
| 0x18 | payload size | little-endian u16 |
| 0x1A | payload size copy | little-endian u16 |
| 0x1C | header size | little-endian u32; observed value 32 |

Both payload-size fields must agree with the actual bytes following the 32-byte header. When width and height are multiples of eight, the scanner also checks whether the payload length is consistent with one of these candidate layouts:

- dense-u16-bg-entries: one 16-bit entry for each visible 8×8 cell.
- dense-u8-tile-indices: one byte per visible cell.
- padded-gba-bg-u16-entries: a complete 32×32, 64×32, 32×64 or 64×64 GBA text-background map block that contains the visible cell rectangle.

For 16-bit entries, the scanner reports the low 10-bit tile index, horizontal and vertical flip bits, and the high-nibble palette-bank values. Those are the standard GBA text-BG field positions, but the classification remains a layout hypothesis based on the dimensions and byte count. It is not proof that this particular resource is submitted to the PPU as a text BG in every scene.

## CG4 / CG8 character-graphics candidates

For CG4 and CG8, the observed 32-byte header stores:

| Offset | Field | Read as |
|---:|---|---|
| 0x14 | tile-data byte size | little-endian u32 |
| 0x18 | palette-data byte size | little-endian u32 |
| 0x1C | tile count | little-endian u32 |

The tile-data length must equal tile_count × 32 for 4bpp or tile_count × 64 for 8bpp. The observed layout has a 16-byte auxiliary segment between the tile data and the BGR555 palette. The scanner validates that the palette is halfword-aligned and fits entirely inside the decoded resource.

A CG4 palette is stored as one or more 16-colour banks (32 bytes each). A CG8 resource uses a 256-colour palette (512 bytes). The palette words are little-endian GBA BGR555 values.

The local preview tool now renders only recognized CG4/CG8 tile-data sections for index format version 2. It no longer treats the 32-byte resource header, auxiliary bytes or palette as if they were pixels. For CG4, the default preview uses palette bank zero; select another bank with --palette-bank. CG8 uses its single 256-colour palette.

## Current findings on the pinned USA source image

The verified 16 MiB USA image currently yields:

| Signature | Validated containers |
|---|---:|
| SC4 | 774 |
| SC8 | 36 |
| CG4 | 612 |
| CG8 | 32 |

All 810 SC4/SC8 resources have a payload length consistent with one of the three screen-map layout hypotheses above. All 644 CG4/CG8 resources pass the tile-count, tile-data and palette-bound checks. These counts describe containers, not 1,454 independently verified sprites or menu images.

The scanner does not yet establish which SC map uses which CG character resource. It also does not reconstruct screen layering, OAM object grouping, animation frames, tile priority, scene names, or exact runtime load call sites. A tile index and palette-bank histogram is not enough to claim a final asset pair. Those relationships still require correlation with the live VRAM, palette, OAM and screen-state capture from the running game.

## Local workflow

Install the optional preview dependency, scan the exact user-owned source ROM, and render the decoded character graphics:

~~~sh
python -m pip install -r requirements-asset-audit.txt
python tools/scan_gba_graphics.py path/to/SummonNight2.gba --out build/asset-audit --extract
python tools/render_gba_tile_atlas.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --out build/asset-audit/previews --mode both --palette-bank 0
~~~

Use --palette-bank 1, 2, and so on to inspect another CG4 bank. A bank must exist in every resource included in the same sheet; if different resources expose different bank counts, lower --max-candidates or render them in separate runs. The preview remains diagnostic: it does not combine the SC map with the correct CG resource or apply OAM/screen composition.
