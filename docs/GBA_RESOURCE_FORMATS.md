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

The scanner alone does not establish which SC map uses which CG character
resource. A tile index and palette-bank histogram is not enough to claim a
final asset pair. A new capture-correlation pass now checks decoded resource
bytes against a live capture from the running game:

- The SC payload must occur byte-for-byte in captured VRAM at the active BG
  screen-base address, not merely somewhere else in VRAM.
- A CG tile-data range must occur byte-for-byte inside the active BG character
  address range, at a tile-aligned offset and with matching 4bpp/8bpp depth.
- CG4 banks are compared only at actual 16-colour palette boundaries in BG
  or OBJ palette RAM; CG8 palettes are compared at the full 256-colour BG/OBJ
  palette starts.
- A possible SC-to-CG pair is emitted only when both resources match the same
  active BG, the screen's used tile range overlaps the CG range, and required
  BG palette banks are present.

These are same-capture compatibility candidates, not proof of logical ownership.
A frame can have unrelated assets resident at once, and resources can be
partially loaded or transformed before capture. The report keeps byte-match
evidence, BG number, OBJ index, VRAM offsets, tile ranges and palette-bank IDs
separate. Regular OAM entries are decoded for shape, size, position, priority,
flips, palette bank and 1D/2D tile mapping. A sprite candidate is emitted only
when its OAM tile-byte intervals overlap an exact-matched CG block and its
palette bank also matches. Affine OBJ entries are explicitly skipped because
their dimensions and tile ranges depend on affine OAM parameters. Exact
loading routines, animation frame relationships and full screen composition
are also outside this pass.

## Local workflow

Install the optional preview dependency, scan the exact user-owned source ROM,
render decoded character graphics, then capture a real screen with the runtime
debug server enabled (debug.ini, default 127.0.0.1:19842) and correlate it:

~~~sh
python -m pip install -r requirements-asset-audit.txt
python tools/scan_gba_graphics.py path/to/SummonNight2.gba --out build/asset-audit --extract
python tools/render_gba_tile_atlas.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --out build/asset-audit/previews --mode both --palette-bank 0
python tools/capture_gba_ui_state.py --label title-screen
python tools/match_gba_graphics_capture.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --capture build/ui-captures --out build/asset-audit/title-screen-matches.json
python tools/render_gba_resource_pair.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --matches build/asset-audit/title-screen-matches.json --screen-rom-offset 0x... --graphics-rom-offset 0x... --bg 0 --out build/asset-audit/title-screen-pair.png
~~~

Use --palette-bank 1, 2, and so on to inspect another CG4 bank. A bank must
exist in every resource included in the same sheet; if different resources
expose different bank counts, lower --max-candidates or render them in separate
runs. Read the two ROM offsets and BG number from the match report before
running the pair renderer. It will reject pairs absent from that report, apply
the capture-derived CG palette-bank remapping, and fail when a visible tile or
palette bank is unavailable. Its PNG and JSON sidecar remain local under
build/. The result is one BG resource preview, not a complete scene render:
other BGs, windows, blending, priority composition and OBJ overlays are not
assembled into that image.
