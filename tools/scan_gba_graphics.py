#!/usr/bin/env python3
"""Index local GBA LZ77 streams and recognize title-specific graphic containers.

The tool reads a user-supplied ROM and writes only to a local build directory.
It never embeds ROM bytes or extracted game assets in the repository. Pointer
matches are heuristic and are excluded when the match itself lies inside any
other detected compressed stream. Recognized SC4/SC8/CG4/CG8 headers describe
resource containers; they are not yet a runtime replacement map.

Usage:
    python tools/scan_gba_graphics.py path/to/Swordcraft2.gba \
        --out build/asset-audit --extract
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import Any

EXPECTED_SIZE = 16 * 1024 * 1024
EXPECTED_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"
EXPECTED_CRC32 = 0x1EAC1F48
GBA_ROM_BASE = 0x08000000
ROM_HEADER_END = 0xC0
RESOURCE_HEADER_SIZE = 0x20
RESOURCE_MAGICS = {b"SC4 ", b"SC8 ", b"CG4 ", b"CG8 "}


def _u16(data: bytes, offset: int) -> int:
    return struct.unpack_from("<H", data, offset)[0]


def _u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def _inspect_screen_map(
    data: bytes, width: int, height: int, payload_size: int
) -> dict[str, Any] | None:
    """Recognize plausible SC4/SC8 tile-map payload layouts.

    This is a format hypothesis backed by dimension/length consistency, not
    proof that the resource is used as a GBA BG screen in every scene.
    """
    if width <= 0 or height <= 0 or width % 8 or height % 8:
        return None
    cells_w, cells_h = width // 8, height // 8
    visible_cells = cells_w * cells_h
    layout: str | None = None
    entry_bytes = 0
    stored_w, stored_h = cells_w, cells_h
    row_stride = cells_w

    if payload_size == visible_cells * 2:
        layout = "dense-u16-bg-entries"
        entry_bytes = 2
    elif payload_size == visible_cells:
        layout = "dense-u8-tile-indices"
        entry_bytes = 1
    else:
        # A subset of resources stores the complete GBA text-BG screen block,
        # with a 32x32, 64x32, 32x64 or 64x64 entry layout.
        padded_shapes = ((32, 32), (64, 32), (32, 64), (64, 64))
        matches = [
            (map_w, map_h)
            for map_w, map_h in padded_shapes
            if map_w >= cells_w and map_h >= cells_h
            and payload_size == map_w * map_h * 2
        ]
        if matches:
            stored_w, stored_h = min(matches, key=lambda shape: shape[0] * shape[1])
            row_stride = stored_w
            entry_bytes = 2
            layout = "padded-gba-bg-u16-entries"

    if layout is None:
        return None

    payload = data[RESOURCE_HEADER_SIZE:RESOURCE_HEADER_SIZE + payload_size]
    unique_tiles: set[int] = set()
    palette_banks: set[int] = set()
    max_tile = 0
    hflip_count = 0
    vflip_count = 0
    for y in range(cells_h):
        for x in range(cells_w):
            at = (y * row_stride + x) * entry_bytes
            if at + entry_bytes > len(payload):
                return None
            if entry_bytes == 1:
                tile_index = payload[at]
            else:
                entry = _u16(payload, at)
                tile_index = entry & 0x03FF
                hflip_count += 1 if entry & 0x0400 else 0
                vflip_count += 1 if entry & 0x0800 else 0
                palette_banks.add((entry >> 12) & 0x0F)
            unique_tiles.add(tile_index)
            max_tile = max(max_tile, tile_index)

    result: dict[str, Any] = {
        "layout_hypothesis": layout,
        "entry_bytes": entry_bytes,
        "visible_cells_width": cells_w,
        "visible_cells_height": cells_h,
        "visible_cell_count": visible_cells,
        "stored_cells_width": stored_w,
        "stored_cells_height": stored_h,
        "row_stride_cells": row_stride,
        "unique_tile_indices": len(unique_tiles),
        "tile_index_min": min(unique_tiles) if unique_tiles else 0,
        "tile_index_max": max_tile,
        "palette_bank_ids": sorted(palette_banks),
        "horizontal_flip_entries": hflip_count,
        "vertical_flip_entries": vflip_count,
    }
    return result


def inspect_game_resource(data: bytes) -> dict[str, Any] | None:
    """Describe a recognized 32-byte SC/CG resource header.

    It reports structural checks and conservative screen-map hypotheses.
    It does not infer a final palette-to-character resource pairing or
    claim which menu/scene loads an asset.
    """
    if len(data) < RESOURCE_HEADER_SIZE:
        return None
    magic = data[:4]
    if magic not in RESOURCE_MAGICS:
        return None

    signature = magic[:3].decode("ascii")
    result: dict[str, Any] = {
        "container_magic": signature,
        "container_header_size": RESOURCE_HEADER_SIZE,
        "container_version_word": _u32(data, 4),
    }

    if signature.startswith("SC"):
        width = _u16(data, 0x14)
        height = _u16(data, 0x16)
        payload_size = _u16(data, 0x18)
        payload_size_copy = _u16(data, 0x1A)
        declared_header_size = _u32(data, 0x1C)
        actual_payload_size = len(data) - RESOURCE_HEADER_SIZE
        valid = (
            declared_header_size == RESOURCE_HEADER_SIZE
            and payload_size == payload_size_copy
            and payload_size == actual_payload_size
        )
        result.update({
            "container_family": "screen-data",
            "width_field": width,
            "height_field": height,
            "payload_size": payload_size,
            "payload_size_copy": payload_size_copy,
            "declared_header_size": declared_header_size,
            "container_header_valid": valid,
            "payload_bytes": actual_payload_size,
        })
        if valid:
            map_layout = _inspect_screen_map(
                data, width, height, payload_size
            )
            if map_layout is not None:
                result["screen_map_candidate"] = map_layout
        return result

    bpp = 4 if signature == "CG4" else 8
    tile_data_size = _u32(data, 0x14)
    palette_data_size = _u32(data, 0x18)
    tile_count = _u32(data, 0x1C)
    bytes_per_tile = 32 if bpp == 4 else 64
    palette_offset = RESOURCE_HEADER_SIZE + tile_data_size + 16
    palette_end = palette_offset + palette_data_size
    valid = (
        tile_data_size == tile_count * bytes_per_tile
        and palette_data_size % 2 == 0
        and palette_offset <= len(data)
        and palette_end <= len(data)
    )
    result.update({
        "container_family": "character-graphics",
        "bits_per_pixel": bpp,
        "tile_data_offset": RESOURCE_HEADER_SIZE,
        "tile_data_size": tile_data_size,
        "palette_data_size": palette_data_size,
        "palette_bank_count": palette_data_size // (32 if bpp == 4 else 512),
        "tile_count": tile_count,
        "palette_offset": palette_offset if valid else None,
        "trailing_bytes_after_palette": len(data) - palette_end if valid else None,
        "container_header_valid": valid,
    })
    return result


@dataclass(frozen=True)
class Lz77Block:
    rom_offset: int
    compressed_size: int
    expanded_size: int
    sha1: str
    xrefs: tuple[int, ...]
    resource: dict[str, Any] | None = None

    def to_json(self) -> dict[str, object]:
        record: dict[str, object] = {
            "rom_offset": f"0x{self.rom_offset:06X}",
            "rom_address": f"0x{GBA_ROM_BASE + self.rom_offset:08X}",
            "compressed_size": self.compressed_size,
            "expanded_size": self.expanded_size,
            "sha1": self.sha1,
            "tile_4bpp_aligned": self.expanded_size % 32 == 0,
            "tile_8bpp_aligned": self.expanded_size % 64 == 0,
            "xrefs": [f"0x{item:06X}" for item in self.xrefs],
        }
        if self.resource is not None:
            record["resource"] = self.resource
        return record


def decompress_lz77(data: bytes, offset: int, max_output_size: int) -> tuple[bytes, int] | None:
    """Decode one GBA BIOS LZ77 type-0x10 stream at offset.

    Returns (expanded bytes, compressed bytes consumed), or None for an
    invalid/truncated stream. The decoder enforces input and output bounds.
    """
    if offset < 0 or offset + 4 > len(data) or data[offset] != 0x10:
        return None

    output_size = data[offset + 1] | (data[offset + 2] << 8) | (data[offset + 3] << 16)
    if output_size < 1 or output_size > max_output_size:
        return None

    src = offset + 4
    output = bytearray()
    while len(output) < output_size:
        if src >= len(data):
            return None
        flags = data[src]
        src += 1

        for bit in range(7, -1, -1):
            if len(output) >= output_size:
                break

            if flags & (1 << bit):
                if src + 2 > len(data):
                    return None
                first, second = data[src], data[src + 1]
                src += 2
                length = (first >> 4) + 3
                displacement = (((first & 0x0F) << 8) | second) + 1
                if displacement > len(output):
                    return None
                for _ in range(min(length, output_size - len(output))):
                    output.append(output[-displacement])
            else:
                if src >= len(data):
                    return None
                output.append(data[src])
                src += 1

    return bytes(output), src - offset


def validate_rom(data: bytes) -> tuple[str, int]:
    digest = hashlib.sha1(data).hexdigest()
    crc = zlib.crc32(data) & 0xFFFFFFFF
    if len(data) != EXPECTED_SIZE:
        raise ValueError(
            f"Expected the 16 MiB USA source ROM; received {len(data)} bytes. "
            "Apply no translation patch before this source-asset audit."
        )
    if digest != EXPECTED_SHA1 or crc != EXPECTED_CRC32:
        raise ValueError(
            "ROM identity mismatch. This audit is pinned to the project's "
            f"USA source dump (SHA-1 {EXPECTED_SHA1}, CRC32 {EXPECTED_CRC32:08X}); "
            f"received SHA-1 {digest}, CRC32 {crc:08X}."
        )
    return digest, crc


def scan_blocks(data: bytes, max_output_size: int, min_output_size: int) -> list[tuple[int, int, bytes]]:
    """Find candidate LZ77 streams; preserve overlapping candidates for review."""
    found: list[tuple[int, int, bytes]] = []
    cursor = ROM_HEADER_END
    while True:
        offset = data.find(b"\x10", cursor)
        if offset < 0:
            break
        cursor = offset + 1
        decoded = decompress_lz77(data, offset, max_output_size)
        if decoded is None:
            continue
        expanded, compressed_size = decoded
        if len(expanded) >= min_output_size:
            found.append((offset, compressed_size, expanded))
    return found


def find_pointer_references(
    data: bytes,
    offsets: set[int],
    excluded_ranges: tuple[tuple[int, int], ...] | list[tuple[int, int]] = (),
) -> dict[int, list[int]]:
    """Find aligned pointer-like words outside known compressed stream ranges.

    These remain heuristic raw matches, not proof that executable code uses
    the asset. Excluding compressed payloads removes common false positives
    where unrelated compressed bytes happen to look like a ROM pointer.
    """
    by_address = {GBA_ROM_BASE + offset: offset for offset in offsets}
    refs: dict[int, list[int]] = {offset: [] for offset in offsets}
    ranges = sorted((start, end) for start, end in excluded_ranges if end > start)
    range_index = 0
    for pointer_offset in range(ROM_HEADER_END, len(data) - 3, 4):
        while range_index < len(ranges) and pointer_offset >= ranges[range_index][1]:
            range_index += 1
        if (
            range_index < len(ranges)
            and ranges[range_index][0] <= pointer_offset < ranges[range_index][1]
        ):
            continue
        value = struct.unpack_from("<I", data, pointer_offset)[0] & 0xFFFFFFFE
        target = by_address.get(value)
        if target is not None:
            refs[target].append(pointer_offset)
    return refs


def write_index(
    rom_path: Path,
    output_dir: Path,
    max_output_size: int,
    min_output_size: int,
    extract: bool,
) -> dict[str, object]:
    rom = rom_path.read_bytes()
    sha1, crc32 = validate_rom(rom)
    output_dir.mkdir(parents=True, exist_ok=True)

    candidates = scan_blocks(rom, max_output_size, min_output_size)
    offsets = {offset for offset, _, _ in candidates}
    compressed_ranges = tuple(
        (offset, offset + compressed_size)
        for offset, compressed_size, _ in candidates
    )
    references = find_pointer_references(rom, offsets, compressed_ranges)

    assets_dir = output_dir / "blocks"
    if extract:
        assets_dir.mkdir(parents=True, exist_ok=True)

    blocks: list[Lz77Block] = []
    resource_counts: dict[str, int] = {}
    invalid_resource_headers = 0
    screen_map_layout_counts: dict[str, int] = {}
    for offset, compressed_size, expanded in candidates:
        resource = inspect_game_resource(expanded)
        if resource is not None:
            signature = str(resource["container_magic"])
            resource_counts[signature] = resource_counts.get(signature, 0) + 1
            if not resource["container_header_valid"]:
                invalid_resource_headers += 1
            screen_map = resource.get("screen_map_candidate")
            if isinstance(screen_map, dict):
                layout = str(screen_map.get("layout_hypothesis", "unknown"))
                screen_map_layout_counts[layout] = screen_map_layout_counts.get(layout, 0) + 1
        entry = Lz77Block(
            rom_offset=offset,
            compressed_size=compressed_size,
            expanded_size=len(expanded),
            sha1=hashlib.sha1(expanded).hexdigest(),
            xrefs=tuple(references[offset]),
            resource=resource,
        )
        blocks.append(entry)
        if extract:
            (assets_dir / f"rom_{offset:06X}_{len(expanded):06X}.bin").write_bytes(expanded)

    index = {
        "format_version": 2,
        "source_rom": {
            "filename": rom_path.name,
            "size": len(rom),
            "sha1": sha1,
            "crc32": f"{crc32:08X}",
        },
        "scan": {
            "algorithm": "GBA BIOS LZ77 type 0x10",
            "rom_search_start": f"0x{ROM_HEADER_END:06X}",
            "max_expanded_block_size": max_output_size,
            "minimum_expanded_block_size": min_output_size,
            "candidate_count": len(blocks),
            "resource_container_counts": resource_counts,
            "screen_map_candidate_layout_counts": screen_map_layout_counts,
            "invalid_recognized_resource_headers": invalid_resource_headers,
            "pointer_matches_exclude_compressed_ranges": True,
            "pointer_match_note": (
                "Matches are aligned pointer-like words outside recognized "
                "compressed stream ranges. They are heuristic and still require "
                "code/data-flow confirmation."
            ),
            "extracted_locally": extract,
            "note": (
                "SC4/SC8/CG4/CG8 signatures identify title-specific containers. "
                "They do not establish which menu, scene, or runtime load path "
                "uses a resource; confirm against captures from the running game."
            ),
        },
        "blocks": [block.to_json() for block in blocks],
    }
    index_path = output_dir / "index.json"
    index_path.write_text(json.dumps(index, indent=2) + "\n", encoding="utf-8")
    return index


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom", type=Path, help="User-owned USA source ROM dump")
    parser.add_argument("--out", type=Path, default=Path("build/asset-audit"),
                        help="Local output directory (default: build/asset-audit)")
    parser.add_argument("--max-output", type=int, default=2 * 1024 * 1024,
                        help="Maximum expanded size accepted for one candidate")
    parser.add_argument("--min-output", type=int, default=32,
                        help="Minimum expanded size accepted for one candidate")
    parser.add_argument("--extract", action="store_true",
                        help="Write decoded candidate blocks under OUT/blocks")
    args = parser.parse_args(argv)
    if args.max_output < 1 or args.min_output < 1 or args.min_output > args.max_output:
        parser.error("--min-output and --max-output must be positive and ordered")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        index = write_index(args.rom, args.out, args.max_output, args.min_output, args.extract)
    except (OSError, ValueError) as exc:
        print(f"asset scan failed: {exc}", file=sys.stderr)
        return 2

    print(f"Indexed {index['scan']['candidate_count']} LZ77 candidates.")
    print(f"Recognized resource containers: {index['scan']['resource_container_counts']}")
    print(f"Source SHA-1: {index['source_rom']['sha1']}")
    print(f"Index: {args.out / 'index.json'}")
    if args.extract:
        print(f"Decoded blocks (local only): {args.out / 'blocks'}")
    print("No ROM or decoded asset data was written to the repository.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
