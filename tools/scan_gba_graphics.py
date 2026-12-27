#!/usr/bin/env python3
"""Index local GBA LZ77 resources for Craftknight-Reforged.

The tool reads a user-supplied ROM and writes only to a local build directory.
It never embeds ROM bytes or extracted game assets in the repository. The
initial pass discovers type-0x10 LZ77 streams and ROM pointer references; it
does not claim that every stream is graphics or that every graphics stream is
used by a particular menu. Those classifications require runtime capture and
manual verification against the running game.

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

EXPECTED_SIZE = 16 * 1024 * 1024
EXPECTED_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"
EXPECTED_CRC32 = 0x1EAC1F48
GBA_ROM_BASE = 0x08000000
ROM_HEADER_END = 0xC0


@dataclass(frozen=True)
class Lz77Block:
    rom_offset: int
    compressed_size: int
    expanded_size: int
    sha1: str
    xrefs: tuple[int, ...]

    def to_json(self) -> dict[str, object]:
        return {
            "rom_offset": f"0x{self.rom_offset:06X}",
            "rom_address": f"0x{GBA_ROM_BASE + self.rom_offset:08X}",
            "compressed_size": self.compressed_size,
            "expanded_size": self.expanded_size,
            "sha1": self.sha1,
            "tile_4bpp_aligned": self.expanded_size % 32 == 0,
            "tile_8bpp_aligned": self.expanded_size % 64 == 0,
            "xrefs": [f"0x{item:06X}" for item in self.xrefs],
        }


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


def find_pointer_references(data: bytes, offsets: set[int]) -> dict[int, list[int]]:
    """Find aligned 32-bit ROM pointers to discovered LZ77 stream addresses."""
    by_address = {GBA_ROM_BASE + offset: offset for offset in offsets}
    refs: dict[int, list[int]] = {offset: [] for offset in offsets}
    for pointer_offset in range(ROM_HEADER_END, len(data) - 3, 4):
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
    references = find_pointer_references(rom, offsets)

    assets_dir = output_dir / "blocks"
    if extract:
        assets_dir.mkdir(parents=True, exist_ok=True)

    blocks: list[Lz77Block] = []
    for offset, compressed_size, expanded in candidates:
        entry = Lz77Block(
            rom_offset=offset,
            compressed_size=compressed_size,
            expanded_size=len(expanded),
            sha1=hashlib.sha1(expanded).hexdigest(),
            xrefs=tuple(references[offset]),
        )
        blocks.append(entry)
        if extract:
            (assets_dir / f"rom_{offset:06X}_{len(expanded):06X}.bin").write_bytes(expanded)

    index = {
        "format_version": 1,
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
            "extracted_locally": extract,
            "note": (
                "Candidates are not classified as graphics until decoded and "
                "verified against runtime VRAM/palette/tilemap captures."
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
    print(f"Source SHA-1: {index['source_rom']['sha1']}")
    print(f"Index: {args.out / 'index.json'}")
    if args.extract:
        print(f"Decoded blocks (local only): {args.out / 'blocks'}")
    print("No ROM or decoded asset data was written to the repository.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
