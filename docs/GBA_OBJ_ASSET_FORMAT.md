# GBA OBJ sprite interchange format

The \`tools/encode_gba_sprite.py\` tool converts one PNG into a deterministic \`.gbaobj\` file. This is a development/interchange artifact for a future, title-reviewed sprite adapter. The game does **not** load \`.gbaobj\` files and the community ZIP builder does **not** accept sprite overrides yet.

## Supported source images

- One static PNG, with one of the GBA OBJ hardware size combinations: \`8x8, 16x16, 32x32, 64x64, 16x8, 32x8, 32x16, 64x32, 8x16, 8x32, 16x32, 32x64\`.
- 4bpp (up to 15 opaque colours plus transparent index zero) or 8bpp (up to 255 opaque colours plus transparent index zero).
- Fully transparent or fully opaque pixels only. Partial alpha is rejected because native OBJ palette indices do not encode per-pixel alpha.
- RGB values are quantized to 5 bits per channel and stored as little-endian BGR555 palette words.
- Palette order is deterministic: the first visible occurrence of each quantized colour receives the next index.

## Container layout

All integers are little-endian. The 24-byte header uses the C/Python format \`<8sHHBBHII\`:

| Field | Type | Meaning |
|---|---|---|
| magic | 8 bytes | \`CKOBJ\\0\\0\\1\` |
| width | u16 | Sprite width in pixels |
| height | u16 | Sprite height in pixels |
| bpp | u8 | 4 or 8 |
| flags | u8 | Bit 0: palette index zero is transparent |
| palette_count | u16 | Number of 16-bit palette entries, including entry zero |
| tile_data_size | u32 | Number of following tile bytes |
| palette_data_size | u32 | Number of palette bytes; exactly \`palette_count * 2\` |

The header is followed by palette words, then tile data. Palette entry zero is reserved for transparency and initialized to BGR555 zero. The first opaque colour uses palette index one.

Character data follows GBA 8x8 tile order: tiles left-to-right, then top-to-bottom; pixels within each tile are row-major. In 4bpp, the left pixel occupies the low nibble and the right pixel the high nibble. In 8bpp, each pixel occupies one byte.

## Conversion

Install the existing local asset-tool dependency and convert a sprite:

\`\`\`sh
python -m pip install -r requirements-asset-audit.txt
python tools/encode_gba_sprite.py --input my-sprite.png --output my-sprite.gbaobj --bpp 4
\`\`\`

Use \`--bpp 8\` for an 8bpp palette. Output is written atomically, so a failed conversion does not leave a partially written file.

## Runtime boundary

The \`.gbaobj\` format is not a generic resource override contract. Before it can be distributed in a community package, the game still needs a verified per-sprite map (source identity, tile/palette layout, dimensions, animation/frame relationships and safe replacement point), an adapter that reads package-owned data, and tests proving the original sprite is restored when the feature is disabled or invalid. The native PPU's bounded presentation overlay is a different interface and must not be described as replacement of an original OBJ.

The converter therefore helps prepare correctly tiled and bounded data, but it does not make an image appear in-game by itself.
