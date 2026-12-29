#!/usr/bin/env python3
"""Convert a PNG into deterministic, tiled GBA OBJ data.

The .gbaobj output is an offline interchange format for the future, reviewed
runtime sprite adapter. It is not loaded by the game runtime yet.
"""

from __future__ import annotations

import argparse
import struct
import sys
import tempfile
from pathlib import Path
from typing import Sequence

MAGIC = b"CKOBJ\x00\x00\x01"
HEADER = struct.Struct("<8sHHBBHII")
FLAGS_TRANSPARENT_INDEX_ZERO = 0x01
MAX_SOURCE_BYTES = 16 * 1024 * 1024

# GBA OBJ shape/size combinations. Width and height are in pixels.
VALID_OBJ_SIZES = {
    (8, 8), (16, 16), (32, 32), (64, 64),
    (16, 8), (32, 8), (32, 16), (64, 32),
    (8, 16), (8, 32), (16, 32), (32, 64),
}


class SpriteEncodeError(ValueError):
    """The source image cannot be represented as a GBA OBJ sprite."""


def _validate_dimensions(width: int, height: int) -> None:
    if (width, height) not in VALID_OBJ_SIZES:
        raise SpriteEncodeError(
            "dimensions must be a supported GBA OBJ size "
            "(8x8 through 64x64, using a hardware shape/size combination)"
        )


def _bgr555(red: int, green: int, blue: int) -> int:
    """Convert 8-bit RGB channels to the GBA's little-endian BGR555 word."""
    r5 = (red * 31 + 127) // 255
    g5 = (green * 31 + 127) // 255
    b5 = (blue * 31 + 127) // 255
    return r5 | (g5 << 5) | (b5 << 10)


def encode_pixels(
    width: int,
    height: int,
    pixels: Sequence[tuple[int, int, int, int]],
    bpp: int = 4,
) -> bytes:
    """Encode row-major RGBA pixels into a CKOBJ container.

    Transparent pixels use palette index zero. Partial alpha is rejected
    because native GBA OBJ pixels have binary transparency, not per-pixel
    opacity. Palette order is deterministic: first visible occurrence.
    """
    _validate_dimensions(width, height)
    if bpp not in (4, 8):
        raise SpriteEncodeError("bpp must be 4 or 8")
    if len(pixels) != width * height:
        raise SpriteEncodeError("pixel count does not match image dimensions")

    palette_words = [0]  # Index zero is always transparent.
    palette_indices: dict[int, int] = {}
    indexed = bytearray(width * height)
    maximum_entries = 16 if bpp == 4 else 256

    for position, pixel in enumerate(pixels):
        if len(pixel) != 4:
            raise SpriteEncodeError("pixels must be RGBA tuples")
        red, green, blue, alpha = pixel
        if any(not isinstance(channel, int) or channel < 0 or channel > 255
               for channel in pixel):
            raise SpriteEncodeError("RGBA channels must be integers from 0 to 255")
        if alpha == 0:
            indexed[position] = 0
            continue
        if alpha != 255:
            raise SpriteEncodeError(
                "partial alpha is not supported by GBA OBJ; use fully transparent "
                "or fully opaque pixels"
            )

        colour = _bgr555(red, green, blue)
        palette_index = palette_indices.get(colour)
        if palette_index is None:
            palette_index = len(palette_words)
            if palette_index >= maximum_entries:
                limit = maximum_entries - 1
                raise SpriteEncodeError(
                    f"{bpp}bpp palette overflow: at most {limit} opaque colours "
                    "are available because index zero is reserved for transparency"
                )
            palette_indices[colour] = palette_index
            palette_words.append(colour)
        indexed[position] = palette_index

    # GBA character data is tiled in 8x8 blocks, left-to-right then top-to-bottom.
    tile_data = bytearray()
    for tile_y in range(0, height, 8):
        for tile_x in range(0, width, 8):
            for y in range(8):
                row_start = (tile_y + y) * width + tile_x
                if bpp == 8:
                    tile_data.extend(indexed[row_start:row_start + 8])
                else:
                    for x in range(0, 8, 2):
                        left = indexed[row_start + x]
                        right = indexed[row_start + x + 1]
                        tile_data.append(left | (right << 4))

    palette_data = b"".join(struct.pack("<H", word) for word in palette_words)
    header = HEADER.pack(
        MAGIC,
        width,
        height,
        bpp,
        FLAGS_TRANSPARENT_INDEX_ZERO,
        len(palette_words),
        len(tile_data),
        len(palette_data),
    )
    return header + palette_data + bytes(tile_data)


def encode_png_file(source: Path, bpp: int = 4) -> bytes:
    """Read one non-animated PNG through Pillow and encode it as CKOBJ."""
    try:
        from PIL import Image
    except ImportError as exc:  # pragma: no cover - environment dependent
        raise SpriteEncodeError(
            "Pillow is required; install requirements-asset-audit.txt"
        ) from exc

    try:
        if source.stat().st_size > MAX_SOURCE_BYTES:
            raise SpriteEncodeError("source PNG exceeds the 16 MiB input limit")
        with Image.open(source) as image:
            if image.format != "PNG":
                raise SpriteEncodeError("source must be a PNG image")
            if getattr(image, "n_frames", 1) != 1:
                raise SpriteEncodeError("animated PNG files are not supported")
            width, height = image.size
            _validate_dimensions(width, height)
            rgba = image.convert("RGBA")
            rgba.load()
            pixels = list(rgba.getdata())
    except SpriteEncodeError:
        raise
    except Exception as exc:
        raise SpriteEncodeError(f"cannot read source PNG: {exc}") from exc

    return encode_pixels(width, height, pixels, bpp)


def write_atomically(destination: Path, data: bytes) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(
            prefix=destination.name + ".",
            suffix=".tmp",
            dir=destination.parent,
            delete=False,
        ) as handle:
            temporary = Path(handle.name)
            handle.write(data)
            handle.flush()
        temporary.replace(destination)
    except Exception:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
        raise


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path, help="source PNG")
    parser.add_argument("--output", required=True, type=Path, help="destination .gbaobj")
    parser.add_argument("--bpp", choices=("4", "8"), default="4",
                        help="GBA OBJ colour depth (default: 4)")
    args = parser.parse_args(argv)

    try:
        data = encode_png_file(args.input, int(args.bpp))
        write_atomically(args.output, data)
    except (OSError, SpriteEncodeError) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 2

    _magic, width, height, bpp, _flags, palette_count, tile_size, _palette_size = \
        HEADER.unpack_from(data)
    print(
        f"Created {args.output}: {width}x{height}, {bpp}bpp, "
        f"{palette_count - 1} opaque colours, {tile_size} tile bytes"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
