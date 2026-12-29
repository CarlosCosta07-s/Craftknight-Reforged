#!/usr/bin/env python3
"""Render a capture-validated SC/CG pair into a local colour preview.

Only pairs present in match_gba_graphics_capture.py output are accepted.
The output is diagnostic; it does not modify the game or replace runtime assets.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

try:
    from PIL import Image
except ImportError as exc:  # pragma: no cover
    raise SystemExit(
        "Pillow is required. Run: python -m pip install -r requirements-asset-audit.txt"
    ) from exc

RESOURCE_HEADER_SIZE = 32
MAX_RENDER_PIXELS = 16 * 1024 * 1024


class ResourcePairError(ValueError):
    """A screen/graphics pair is not safe or complete enough to render."""


def _resource_path(blocks_dir: Path, record: dict[str, Any]) -> Path:
    try:
        offset = int(record["rom_offset"], 16)
        size = int(record["expanded_size"])
    except (KeyError, TypeError, ValueError) as exc:
        raise ResourcePairError("invalid resource index record") from exc
    return blocks_dir / f"rom_{offset:06X}_{size:06X}.bin"


def _bgr555(raw: bytes, offset: int) -> tuple[int, int, int]:
    if offset < 0 or offset + 2 > len(raw):
        raise ResourcePairError("palette read is outside the CG resource")
    word = raw[offset] | (raw[offset + 1] << 8)
    red = word & 31
    green = (word >> 5) & 31
    blue = (word >> 10) & 31
    return (
        (red * 255 + 15) // 31,
        (green * 255 + 15) // 31,
        (blue * 255 + 15) // 31,
    )


def _read_tile_indices(tile_data: bytes, local_tile: int, bpp: int) -> list[int]:
    bytes_per_tile = 32 if bpp == 4 else 64
    start = local_tile * bytes_per_tile
    end = start + bytes_per_tile
    if local_tile < 0 or end > len(tile_data):
        raise ResourcePairError(f"screen references missing CG tile {local_tile}")
    raw = tile_data[start:end]
    if bpp == 8:
        return list(raw)
    indices: list[int] = []
    for value in raw:
        indices.append(value & 0x0F)
        indices.append((value >> 4) & 0x0F)
    return indices


def _palette_bank_map(graphics_match: dict[str, Any]) -> dict[int, int]:
    mapping: dict[int, int] = {}
    for item in graphics_match.get("palette_matches", []):
        if not isinstance(item, dict):
            continue
        local_bank = item.get("resource_palette_bank")
        if not isinstance(local_bank, int):
            continue
        for hardware_bank in item.get("bg_palette_bank_ids", []):
            if isinstance(hardware_bank, int):
                mapping.setdefault(hardware_bank, local_bank)
    return mapping


def compose_resource_pair(
    screen_raw: bytes,
    screen_resource: dict[str, Any],
    graphics_raw: bytes,
    graphics_resource: dict[str, Any],
    graphics_match: dict[str, Any],
    candidate: dict[str, Any],
) -> tuple[Image.Image, dict[str, Any]]:
    """Compose one verified-capture candidate map and character resource."""
    if screen_resource.get("container_family") != "screen-data":
        raise ResourcePairError("selected SC resource is not screen-data")
    if screen_resource.get("container_header_valid") is not True:
        raise ResourcePairError("selected SC resource has an invalid header")
    if graphics_resource.get("container_family") != "character-graphics":
        raise ResourcePairError("selected CG resource is not character-graphics")
    if graphics_resource.get("container_header_valid") is not True:
        raise ResourcePairError("selected CG resource has an invalid header")

    map_info = screen_resource.get("screen_map_candidate")
    if not isinstance(map_info, dict) or map_info.get("entry_bytes") != 2:
        raise ResourcePairError(
            "only 16-bit GBA BG tile-map layouts are renderable in this preview"
        )
    width = screen_resource.get("width_field")
    height = screen_resource.get("height_field")
    if not isinstance(width, int) or not isinstance(height, int):
        raise ResourcePairError("SC resource has no valid screen dimensions")
    if width <= 0 or height <= 0 or width % 8 or height % 8:
        raise ResourcePairError("SC dimensions must be positive multiples of 8")
    if width * height > MAX_RENDER_PIXELS:
        raise ResourcePairError("screen resource exceeds the preview pixel limit")

    payload_size = screen_resource.get("payload_size")
    if not isinstance(payload_size, int) or payload_size != len(screen_raw) - RESOURCE_HEADER_SIZE:
        raise ResourcePairError("SC payload size does not match decoded resource")
    payload = screen_raw[RESOURCE_HEADER_SIZE:]
    entry_bytes = int(map_info["entry_bytes"])
    row_stride = map_info.get("row_stride_cells")
    if not isinstance(row_stride, int) or row_stride < width // 8:
        raise ResourcePairError("SC map row stride is invalid")

    bpp = graphics_resource.get("bits_per_pixel")
    tile_count = graphics_resource.get("tile_count")
    tile_offset = graphics_resource.get("tile_data_offset", RESOURCE_HEADER_SIZE)
    tile_size = graphics_resource.get("tile_data_size")
    palette_offset = graphics_resource.get("palette_offset")
    palette_size = graphics_resource.get("palette_data_size")
    if bpp not in (4, 8):
        raise ResourcePairError("CG bit depth must be 4 or 8")
    if not all(isinstance(value, int) for value in (
        tile_count, tile_offset, tile_size, palette_offset, palette_size
    )):
        raise ResourcePairError("CG resource has incomplete tile/palette metadata")
    if tile_count <= 0 or tile_size != tile_count * (32 if bpp == 4 else 64):
        raise ResourcePairError("CG tile count and byte size are inconsistent")
    if tile_offset < 0 or tile_offset + tile_size > len(graphics_raw):
        raise ResourcePairError("CG tile-data range exceeds decoded resource")
    if palette_offset < 0 or palette_offset + palette_size > len(graphics_raw):
        raise ResourcePairError("CG palette range exceeds decoded resource")

    graphics_tile_range = candidate.get("graphics_tile_range")
    if (
        not isinstance(graphics_tile_range, list)
        or len(graphics_tile_range) != 2
        or not all(isinstance(value, int) for value in graphics_tile_range)
    ):
        raise ResourcePairError("capture matcher did not provide a CG tile range")
    base_tile = graphics_tile_range[0]
    if base_tile < 0:
        raise ResourcePairError("capture matcher provided a negative CG base tile")

    palette_map = _palette_bank_map(graphics_match)
    if bpp == 4:
        banks_available = palette_size // 32
        if palette_size % 32:
            raise ResourcePairError("CG4 palette data is not a whole number of banks")
        local_palettes = [
            [
                _bgr555(graphics_raw, palette_offset + bank * 32 + color * 2)
                for color in range(16)
            ]
            for bank in range(banks_available)
        ]
    else:
        if palette_size != 512:
            raise ResourcePairError("CG8 resource must contain exactly 256 BGR555 colors")
        palette_map = {}
        local_palettes = [[
            _bgr555(graphics_raw, palette_offset + color * 2)
            for color in range(256)
        ]]

    cells_w, cells_h = width // 8, height // 8
    if len(payload) < (cells_h - 1) * row_stride * entry_bytes + cells_w * entry_bytes:
        raise ResourcePairError("SC payload is too short for its declared dimensions")

    image = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    used_tiles: set[int] = set()
    used_banks: set[int] = set()
    missing: list[dict[str, int]] = []
    invalid_palettes: set[int] = set()

    for cell_y in range(cells_h):
        for cell_x in range(cells_w):
            entry_at = (cell_y * row_stride + cell_x) * entry_bytes
            entry = payload[entry_at] | (payload[entry_at + 1] << 8)
            screen_tile = entry & 0x03FF
            hflip = bool(entry & 0x0400)
            vflip = bool(entry & 0x0800)
            hardware_palette = (entry >> 12) & 0x0F if bpp == 4 else 0
            local_tile = screen_tile - base_tile
            if local_tile < 0 or local_tile >= tile_count:
                missing.append({"tile": screen_tile, "cell_x": cell_x, "cell_y": cell_y})
                continue

            if bpp == 4:
                local_palette = palette_map.get(hardware_palette)
                if local_palette is None or local_palette >= len(local_palettes):
                    invalid_palettes.add(hardware_palette)
                    continue
                palette = local_palettes[local_palette]
                used_banks.add(hardware_palette)
            else:
                palette = local_palettes[0]

            indices = _read_tile_indices(
                graphics_raw[tile_offset:tile_offset + tile_size], local_tile, bpp
            )
            for pixel_y in range(8):
                for pixel_x in range(8):
                    source_x = 7 - pixel_x if hflip else pixel_x
                    source_y = 7 - pixel_y if vflip else pixel_y
                    colour_index = indices[source_y * 8 + source_x]
                    if colour_index == 0:
                        continue
                    image.putpixel(
                        (cell_x * 8 + pixel_x, cell_y * 8 + pixel_y),
                        (*palette[colour_index], 255),
                    )
            used_tiles.add(screen_tile)

    if invalid_palettes:
        raise ResourcePairError(
            "CG resource does not provide the capture-matched palette banks: "
            + ", ".join(str(bank) for bank in sorted(invalid_palettes))
        )
    if missing:
        raise ResourcePairError(
            f"SC map references {len(missing)} tile cells outside the selected CG resource"
        )

    metadata = {
        "screen_dimensions": [width, height],
        "bg": candidate.get("bg"),
        "graphics_base_tile": base_tile,
        "graphics_tile_count": tile_count,
        "bits_per_pixel": bpp,
        "used_screen_tile_indices": sorted(used_tiles),
        "used_hardware_palette_banks": sorted(used_banks),
        "palette_bank_remapping": {
            str(hardware): local for hardware, local in sorted(palette_map.items())
        },
        "capture_tile_coverage": candidate.get("tile_index_range_coverage"),
        "rendered_cells": cells_w * cells_h,
        "missing_tiles": 0,
        "alpha_zero_is_transparent": True,
    }
    return image, metadata


def render_pair(
    index_path: Path,
    blocks_dir: Path,
    matches_path: Path,
    screen_rom_offset: str,
    graphics_rom_offset: str,
    output_path: Path,
    bg: int | None = None,
) -> dict[str, Any]:
    index = json.loads(index_path.read_text(encoding="utf-8"))
    matches = json.loads(matches_path.read_text(encoding="utf-8"))
    if index.get("format_version") != 2 or matches.get("format_version") != 2:
        raise ResourcePairError("scanner index and capture matcher report must both be format version 2")
    source_identity = index.get("source_rom")
    capture_identity = matches.get("rom_identity")
    if not isinstance(source_identity, dict) or not isinstance(capture_identity, dict):
        raise ResourcePairError("scanner index or capture report is missing ROM identity")
    if (
        source_identity.get("sha1") != capture_identity.get("sha1")
        or str(source_identity.get("crc32", "")).upper()
        != str(capture_identity.get("crc32", "")).upper()
    ):
        raise ResourcePairError("scanner index and capture report refer to different ROM images")

    candidates = [
        item for item in matches.get("same_bg_resource_candidates", [])
        if item.get("screen_rom_offset", "").upper() == screen_rom_offset.upper()
        and item.get("graphics_rom_offset", "").upper() == graphics_rom_offset.upper()
        and (bg is None or item.get("bg") == bg)
    ]
    if not candidates:
        raise ResourcePairError("the selected SC/CG pair is not present in the capture-match report")
    if len(candidates) > 1:
        choices = sorted({int(item["bg"]) for item in candidates})
        raise ResourcePairError(
            "pair has multiple BG candidates; specify --bg from: "
            + ", ".join(str(value) for value in choices)
        )
    candidate = candidates[0]

    records = index.get("blocks")
    if not isinstance(records, list):
        raise ResourcePairError("scanner index has no block records")
    screen_record = next(
        (item for item in records if isinstance(item, dict)
         and item.get("rom_offset", "").upper() == screen_rom_offset.upper()), None
    )
    graphics_record = next(
        (item for item in records if isinstance(item, dict)
         and item.get("rom_offset", "").upper() == graphics_rom_offset.upper()), None
    )
    if screen_record is None or graphics_record is None:
        raise ResourcePairError("selected resource is missing from the scanner index")

    screen_raw = _resource_path(blocks_dir, screen_record).read_bytes()
    graphics_raw = _resource_path(blocks_dir, graphics_record).read_bytes()
    graphics_match = next(
        (
            item for item in matches.get("matched_character_graphics", [])
            if isinstance(item, dict)
            and str(item.get("rom_offset", "")).upper() == graphics_rom_offset.upper()
        ),
        None,
    )
    if graphics_match is None:
        raise ResourcePairError("selected CG resource has no capture match record")

    image, metadata = compose_resource_pair(
        screen_raw,
        screen_record.get("resource", {}),
        graphics_raw,
        graphics_record.get("resource", {}),
        graphics_match,
        candidate,
    )
    output_path.parent.mkdir(parents=True, exist_ok=True)
    image.save(output_path, format="PNG")
    sidecar = output_path.with_suffix(output_path.suffix + ".json")
    sidecar.write_text(json.dumps({
        "format_version": 1,
        "screen_rom_offset": screen_rom_offset,
        "graphics_rom_offset": graphics_rom_offset,
        "capture_label": matches.get("capture_label"),
        "metadata": metadata,
        "limitations": [
            "This preview uses a same-BG candidate from one live capture; it does not prove the resources are owned by one logical scene.",
            "It renders only the validated screen-map rectangle and tile resources; other BGs, OBJ composition, windows, blending and priority are not reconstructed.",
        ],
    }, indent=2) + "\n", encoding="utf-8")
    return {"image": str(output_path), "sidecar": str(sidecar), "metadata": metadata}


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--index", required=True, type=Path)
    parser.add_argument("--blocks", required=True, type=Path)
    parser.add_argument("--matches", required=True, type=Path)
    parser.add_argument("--screen-rom-offset", required=True)
    parser.add_argument("--graphics-rom-offset", required=True)
    parser.add_argument("--bg", type=int)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args(argv)
    try:
        result = render_pair(
            args.index, args.blocks, args.matches,
            args.screen_rom_offset, args.graphics_rom_offset,
            args.out, args.bg,
        )
    except (OSError, ValueError, KeyError, json.JSONDecodeError, ResourcePairError) as exc:
        print(f"resource pair preview failed: {exc}", file=sys.stderr)
        return 2
    print(f"Preview: {result['image']}")
    print(f"Metadata: {result['sidecar']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
