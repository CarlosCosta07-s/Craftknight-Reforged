#!/usr/bin/env python3
"""Correlate decoded SC/CG ROM resources with a live PPU memory capture.

The report contains byte-exact matches only. SC-to-CG links are marked as
same-capture candidates, never as proven asset ownership. Output stays local.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path
from typing import Any

RESOURCE_HEADER_SIZE = 32
MAX_MATCHES_PER_RESOURCE = 16


class CaptureMatchError(ValueError):
    """The scanner index, capture, or resource bytes are inconsistent."""


def find_all(haystack: bytes, needle: bytes, limit: int = MAX_MATCHES_PER_RESOURCE) -> list[int]:
    """Return bounded byte-exact match offsets, including overlapping matches."""
    if not needle:
        raise CaptureMatchError("cannot search for an empty resource")
    if limit < 1:
        raise CaptureMatchError("match limit must be positive")
    matches: list[int] = []
    position = 0
    while len(matches) < limit:
        offset = haystack.find(needle, position)
        if offset < 0:
            break
        matches.append(offset)
        position = offset + 1
    return matches


def _read_capture(capture_dir: Path) -> tuple[dict[str, Any], bytes, bytes]:
    manifests = sorted(capture_dir.glob("*.json"))
    if len(manifests) != 1:
        raise CaptureMatchError(
            "capture directory must contain exactly one capture manifest JSON"
        )
    manifest = json.loads(manifests[0].read_text(encoding="utf-8"))
    regions = manifest.get("regions")
    if not isinstance(regions, dict):
        raise CaptureMatchError("capture manifest has no region table")

    def read_region(name: str) -> bytes:
        region = regions.get(name)
        if not isinstance(region, dict) or not isinstance(region.get("file"), str):
            raise CaptureMatchError(f"capture manifest has no {name} region file")
        file_name = Path(region["file"])
        if file_name.name != str(file_name) or file_name.is_absolute():
            raise CaptureMatchError(f"unsafe {name} region filename")
        data = (capture_dir / file_name).read_bytes()
        expected = region.get("bytes")
        if not isinstance(expected, int) or expected != len(data):
            raise CaptureMatchError(f"{name} region length does not match capture manifest")
        return data

    return manifest, read_region("vram"), read_region("palette")


def _check_identity(index: dict[str, Any], capture: dict[str, Any]) -> None:
    source = index.get("source_rom")
    captured = capture.get("rom_identity")
    if not isinstance(source, dict) or not isinstance(captured, dict):
        raise CaptureMatchError("index or capture manifest is missing ROM identity")
    if (
        source.get("sha1") != captured.get("sha1")
        or str(source.get("crc32", "")).upper() != str(captured.get("crc32", "")).upper()
    ):
        raise CaptureMatchError("asset index and live capture refer to different ROM images")


def _resource_path(blocks_dir: Path, record: dict[str, Any]) -> Path:
    offset_text = record.get("rom_offset")
    expanded = record.get("expanded_size")
    if not isinstance(offset_text, str) or not isinstance(expanded, int) or expanded < 1:
        raise CaptureMatchError("resource index record has invalid block identity")
    try:
        offset = int(offset_text, 16)
    except ValueError as exc:
        raise CaptureMatchError("resource index record has invalid ROM offset") from exc
    return blocks_dir / f"rom_{offset:06X}_{expanded:06X}.bin"


def _palette_matches(
    raw: bytes,
    resource: dict[str, Any],
    palette_ram: bytes,
) -> list[dict[str, Any]]:
    palette_offset = resource.get("palette_offset")
    palette_size = resource.get("palette_data_size")
    bpp = resource.get("bits_per_pixel")
    if not isinstance(palette_offset, int) or not isinstance(palette_size, int):
        return []
    if palette_offset < 0 or palette_size < 1 or palette_offset + palette_size > len(raw):
        return []

    bank_size = 32 if bpp == 4 else 512 if bpp == 8 else 0
    if bank_size == 0 or palette_size % bank_size:
        return []

    matches: list[dict[str, Any]] = []
    for bank in range(palette_size // bank_size):
        bank_bytes = raw[palette_offset + bank * bank_size:
                         palette_offset + (bank + 1) * bank_size]
        found = find_all(palette_ram, bank_bytes)
        if found:
            matches.append({
                "bank": bank,
                "palette_ram_offsets": [f"0x{offset:03X}" for offset in found],
                "bytes": bank_size,
            })
    return matches


def match_resources(
    index_path: Path,
    blocks_dir: Path,
    capture_dir: Path,
    output_path: Path,
) -> dict[str, Any]:
    index = json.loads(index_path.read_text(encoding="utf-8"))
    if index.get("format_version") != 2:
        raise CaptureMatchError("resource capture matching requires index format version 2")
    records = index.get("blocks")
    if not isinstance(records, list):
        raise CaptureMatchError("asset index has no blocks array")

    capture, vram, palette_ram = _read_capture(capture_dir)
    _check_identity(index, capture)

    matched_screens: list[dict[str, Any]] = []
    matched_graphics: list[dict[str, Any]] = []
    for record in records:
        if not isinstance(record, dict):
            continue
        resource = record.get("resource")
        if not isinstance(resource, dict) or resource.get("container_header_valid") is not True:
            continue
        family = resource.get("container_family")
        raw_path = _resource_path(blocks_dir, record)
        if not raw_path.is_file():
            continue
        raw = raw_path.read_bytes()
        rom_offset = record["rom_offset"]
        signature = resource.get("container_magic")

        if family == "screen-data":
            payload_size = resource.get("payload_size")
            if not isinstance(payload_size, int) or payload_size < 1:
                continue
            payload = raw[RESOURCE_HEADER_SIZE:RESOURCE_HEADER_SIZE + payload_size]
            if len(payload) != payload_size or len(payload) > len(vram):
                continue
            matches = find_all(vram, payload)
            if not matches:
                continue
            map_info = resource.get("screen_map_candidate")
            matched_screens.append({
                "rom_offset": rom_offset,
                "container_magic": signature,
                "expanded_size": len(raw),
                "payload_bytes": payload_size,
                "payload_sha1": hashlib.sha1(payload).hexdigest(),
                "vram_offsets": [f"0x{offset:05X}" for offset in matches],
                "screen_map_candidate": map_info,
            })

        elif family == "character-graphics":
            tile_offset = resource.get("tile_data_offset", RESOURCE_HEADER_SIZE)
            tile_size = resource.get("tile_data_size")
            tile_count = resource.get("tile_count")
            bpp = resource.get("bits_per_pixel")
            if (
                not isinstance(tile_offset, int)
                or not isinstance(tile_size, int)
                or not isinstance(tile_count, int)
                or tile_size < 1
                or tile_size > len(vram)
                or tile_offset < 0
                or tile_offset + tile_size > len(raw)
            ):
                continue
            tile_data = raw[tile_offset:tile_offset + tile_size]
            tile_matches = find_all(vram, tile_data)
            palette_matches = _palette_matches(raw, resource, palette_ram)
            if not tile_matches and not palette_matches:
                continue
            matched_graphics.append({
                "rom_offset": rom_offset,
                "container_magic": signature,
                "bits_per_pixel": bpp,
                "tile_count": tile_count,
                "tile_data_bytes": tile_size,
                "tile_data_sha1": hashlib.sha1(tile_data).hexdigest(),
                "tile_vram_offsets": [f"0x{offset:05X}" for offset in tile_matches],
                "palette_matches": palette_matches,
                "full_tile_data_match": bool(tile_matches),
            })

    # These are constrained by the same capture, matching character depth,
    # tile-index coverage and banks that were actually found in captured PAL RAM.
    # They remain candidates: a capture can contain unrelated resident resources.
    associations: list[dict[str, Any]] = []
    for screen in matched_screens:
        map_info = screen.get("screen_map_candidate")
        if not isinstance(map_info, dict):
            continue
        signature = screen.get("container_magic")
        wanted_graphics = "CG4" if signature == "SC4" else "CG8" if signature == "SC8" else ""
        if not wanted_graphics:
            continue
        tile_max = map_info.get("tile_index_max")
        if not isinstance(tile_max, int):
            continue
        required_banks = map_info.get("palette_bank_ids")
        if not isinstance(required_banks, list):
            required_banks = []
        for graphics in matched_graphics:
            if graphics.get("container_magic") != wanted_graphics:
                continue
            if not graphics.get("full_tile_data_match"):
                continue
            tile_count = graphics.get("tile_count")
            if not isinstance(tile_count, int) or tile_count <= tile_max:
                continue
            available_banks = {
                item.get("bank")
                for item in graphics.get("palette_matches", [])
                if isinstance(item, dict)
            }
            if not set(required_banks).issubset(available_banks):
                continue
            associations.append({
                "screen_rom_offset": screen["rom_offset"],
                "graphics_rom_offset": graphics["rom_offset"],
                "reason": "both resources match this capture; tile range and used palette banks are covered",
                "status": "same-capture-compatible-candidate",
            })

    report = {
        "format_version": 1,
        "rom_identity": index.get("source_rom", {}),
        "capture_label": capture.get("label"),
        "capture_timestamp_utc": capture.get("captured_at_utc"),
        "match_method": "byte-exact search in captured VRAM and palette RAM",
        "matched_screen_resources": matched_screens,
        "matched_character_graphics": matched_graphics,
        "same_capture_compatible_candidates": associations,
        "summary": {
            "matched_screen_resources": len(matched_screens),
            "matched_character_graphics": len(matched_graphics),
            "same_capture_compatible_candidates": len(associations),
        },
        "limitations": [
            "A byte match establishes that the resource payload is resident in this capture, not which routine loaded it.",
            "Same-capture compatibility does not prove that a screen map and character resource belong to the same logical scene.",
            "Resources transformed, partially loaded, rearranged or overwritten before capture may not produce an exact match.",
        ],
    }
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--index", required=True, type=Path, help="format-v2 scanner index.json")
    parser.add_argument("--blocks", required=True, type=Path, help="decoded resource block directory")
    parser.add_argument("--capture", required=True, type=Path, help="one capture directory from capture_gba_ui_state.py")
    parser.add_argument("--out", required=True, type=Path, help="output JSON report under build/")
    args = parser.parse_args(argv)
    try:
        report = match_resources(args.index, args.blocks, args.capture, args.out)
    except (OSError, ValueError, json.JSONDecodeError, CaptureMatchError) as exc:
        print(f"resource/capture matching failed: {exc}", file=sys.stderr)
        return 2
    print(f"Matched screen resources: {report['summary']['matched_screen_resources']}")
    print(f"Matched character resources: {report['summary']['matched_character_graphics']}")
    print(f"Same-capture compatible candidates: {report['summary']['same_capture_compatible_candidates']}")
    print(f"Report: {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
