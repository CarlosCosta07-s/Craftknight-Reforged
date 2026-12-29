#!/usr/bin/env python3
"""Export the complete field layers of the current area from a live capture.

The GBA screen only holds a 256x256 ring of each layer. The game keeps every
layer's whole tilemap in EWRAM, described by records at IWRAM 0x03002990
(0x34 bytes per BG, see src/widescreen.cpp). This reads those records from a
capture made with --include-ewram --include-iwram and writes one RGBA PNG per
layer. Output is derived from the player's ROM and stays under build/.
"""
from __future__ import annotations

import argparse
import json
import struct
from pathlib import Path

from PIL import Image

RECORDS, RECORD_SIZE = 0x2990, 0x34


def colour(palette: bytes, index: int) -> tuple[int, int, int, int]:
    value = struct.unpack_from("<H", palette, index * 2)[0]
    return tuple(((value >> s) & 31) * 255 // 31 for s in (0, 5, 10)) + (255,)


def tile(vram: bytes, palette: bytes, base: int, entry: int) -> Image.Image:
    image = Image.new("RGBA", (8, 8))
    offset = base + (entry & 1023) * 32
    for y in range(8):
        for x in range(8):
            byte = vram[offset + y * 4 + x // 2]
            index = byte >> 4 if x & 1 else byte & 15
            if index:
                image.putpixel((x, y), colour(palette, (entry >> 12) * 16 + index))
    if entry & 0x400:
        image = image.transpose(Image.FLIP_LEFT_RIGHT)
    if entry & 0x800:
        image = image.transpose(Image.FLIP_TOP_BOTTOM)
    return image


def export(manifest: Path, out: Path) -> dict:
    capture = json.loads(manifest.read_text())
    data = {name: (manifest.parent / meta["file"]).read_bytes()
            for name, meta in capture["regions"].items()}
    ewram, iwram, vram, palette, io = (data[k] for k in ("ewram", "iwram", "vram", "palette", "io"))
    out.mkdir(parents=True, exist_ok=True)
    layers = {}
    for bg in (1, 2):
        record = RECORDS + RECORD_SIZE * bg
        width, height, x, y = struct.unpack_from("<4H", iwram, record + 4)
        tilemap, ring = (struct.unpack_from("<I", iwram, record + o)[0] for o in (0x1C, 0x20))
        control = struct.unpack_from("<H", io, 8 + 2 * bg)[0]
        if control & 0xC080 or not 0x02000000 <= tilemap < 0x02040000:
            raise ValueError(f"BG{bg} is not a 4bpp 256x256 field layer")
        cells = struct.unpack_from(f"<{width // 8 * (height // 8)}H", ewram, tilemap - 0x02000000)
        # The ring copy adds a per-layer tile base; read it off a visible cell.
        def shown(px: int, py: int) -> int:
            return struct.unpack_from("<H", iwram, ring - 0x03000000 +
                                      (((py >> 3) & 31) * 32 + ((px >> 3) & 31)) * 2)[0]
        samples = [(shown(x + 20 + i * 40, y + 80) -
                    cells[((y + 80) >> 3) * (width >> 3) + ((x + 20 + i * 40) >> 3)]) & 0xFFFF
                   for i in range(5)]
        tile_base = max(set(samples), key=samples.count)
        image = Image.new("RGBA", (width, height))
        cache: dict[int, Image.Image] = {}
        for n, cell in enumerate(cells):
            entry = (cell + tile_base) & 0xFFFF
            if entry not in cache:
                cache[entry] = tile(vram, palette, ((control >> 2) & 3) * 0x4000, entry)
            image.paste(cache[entry], (n % (width // 8) * 8, n // (width // 8) * 8))
        image.save(out / f"bg{bg}.png")
        layers[f"bg{bg}"] = {"width": width, "height": height, "camera": [x, y],
                             "priority": control & 3}
    (out / "layers.json").write_text(json.dumps(layers, indent=2) + "\n")
    return layers


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="Capture JSON with EWRAM and IWRAM")
    parser.add_argument("--out", type=Path, required=True, help="Directory under build/")
    args = parser.parse_args()
    print(json.dumps(export(args.capture, args.out)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
