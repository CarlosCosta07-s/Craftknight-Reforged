#!/usr/bin/env python3
"""Correlate decoded SC/CG ROM resources with a live PPU memory capture.

The report uses byte-exact VRAM/palette matches and active BG register values.
SC-to-CG associations are still labelled candidates, never proven ownership.
Output stays local.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from pathlib import Path
from typing import Any

RESOURCE_HEADER_SIZE = 32
BG_PALETTE_BYTES = 512
OBJ_VRAM_BASE = 0x10000
OBJ_SIZES = {
    0: ((8, 8), (16, 16), (32, 32), (64, 64)),
    1: ((16, 8), (32, 8), (32, 16), (64, 32)),
    2: ((8, 16), (8, 32), (16, 32), (32, 64)),
}
MAX_MATCHES_PER_RESOURCE = 16


class CaptureMatchError(ValueError):
    """The scanner index, capture, or resource bytes are inconsistent."""


def read_u16(data: bytes, offset: int) -> int:
    if offset < 0 or offset + 2 > len(data):
        raise CaptureMatchError(f"16-bit read outside capture at 0x{offset:X}")
    return data[offset] | (data[offset + 1] << 8)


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


def _read_capture(capture_dir: Path) -> tuple[dict[str, Any], bytes, bytes, bytes, bytes]:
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

    return manifest, read_region("vram"), read_region("palette"), read_region("io"), read_region("oam")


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


def _bg_registers(io: bytes) -> list[dict[str, Any]]:
    """Decode active text-BG registers used to constrain SC/CG correlations."""
    if len(io) < 0x20:
        raise CaptureMatchError("IO capture is too short to contain BG control registers")
    dispcnt = read_u16(io, 0x00)
    mode = dispcnt & 0x07
    if mode not in (0, 1):
        return []

    result: list[dict[str, Any]] = []
    for bg in range(4):
        if not (dispcnt & (1 << (8 + bg))):
            continue
        if mode == 1 and bg >= 2:
            continue  # BG2 is affine in mode 1.
        control = read_u16(io, 0x08 + bg * 2)
        size_code = (control >> 14) & 3
        width, height = ((256, 256), (512, 256), (256, 512), (512, 512))[size_code]
        result.append({
            "bg": bg,
            "mode": mode,
            "priority": control & 0x03,
            "char_base": ((control >> 2) & 0x03) * 0x4000,
            "color_8bpp": bool(control & 0x0080),
            "screen_base": ((control >> 8) & 0x1F) * 0x800,
            "size_code": size_code,
            "hardware_map_width": width,
            "hardware_map_height": height,
        })
    return result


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
    """Match CG palette banks only at real 16-colour BG/OBJ bank boundaries."""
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
    if bpp == 4:
        palette_positions = range(0, len(palette_ram) - bank_size + 1, bank_size)
    else:
        palette_positions = (0, BG_PALETTE_BYTES)

    for bank in range(palette_size // bank_size):
        bank_bytes = raw[palette_offset + bank * bank_size:
                         palette_offset + (bank + 1) * bank_size]
        found = [
            offset for offset in palette_positions
            if offset + bank_size <= len(palette_ram)
            and palette_ram[offset:offset + bank_size] == bank_bytes
        ]
        if found:
            matches.append({
                "resource_palette_bank": bank,
                "palette_ram_offsets": [f"0x{offset:03X}" for offset in found],
                "bg_palette_bank_ids": sorted({
                    offset // 32 for offset in found if offset < BG_PALETTE_BYTES
                }) if bpp == 4 else [],
                "bg_palette_base_match": bool(bpp == 8 and 0 in found),
                "obj_palette_bank_ids": sorted({
                    (offset - BG_PALETTE_BYTES) // 32
                    for offset in found if offset >= BG_PALETTE_BYTES
                }) if bpp == 4 else [],
                "obj_palette_base_match": bool(bpp == 8 and BG_PALETTE_BYTES in found),
                "bytes": bank_size,
            })
    return matches


def _active_obj_sprites(oam: bytes, dispcnt: int) -> list[dict[str, Any]]:
    """Decode regular OAM entries into exact OBJ tile-byte row intervals."""
    if len(oam) != 1024:
        raise CaptureMatchError("OAM capture must contain exactly 1024 bytes")
    mapping_1d = bool(dispcnt & (1 << 6))
    sprites: list[dict[str, Any]] = []

    for index in range(128):
        base = index * 8
        attr0 = read_u16(oam, base)
        attr1 = read_u16(oam, base + 2)
        attr2 = read_u16(oam, base + 4)
        if attr0 & (1 << 8):
            continue  # Affine matrix/size interpretation is a separate pass.
        if attr1 & (1 << 9):
            continue

        object_mode = (attr0 >> 10) & 3
        if object_mode in (2, 3):
            continue
        shape = (attr0 >> 14) & 3
        size = (attr1 >> 14) & 3
        if shape not in OBJ_SIZES:
            continue
        width, height = OBJ_SIZES[shape][size]
        color_8bpp = bool(attr0 & (1 << 13))
        tile_stride_units = 2 if color_8bpp else 1
        tile_number = attr2 & 0x03FF
        if color_8bpp:
            tile_number &= ~1
        tiles_per_row = width // 8
        tile_rows = height // 8
        row_stride_units = tiles_per_row * tile_stride_units if mapping_1d else 32
        row_bytes = tiles_per_row * tile_stride_units * 32
        start = OBJ_VRAM_BASE + tile_number * 32
        row_ranges = [
            (
                start + row * row_stride_units * 32,
                start + row * row_stride_units * 32 + row_bytes,
            )
            for row in range(tile_rows)
        ]
        x = attr1 & 0x01FF
        if x >= 256:
            x -= 512
        y = attr0 & 0x00FF
        if y >= 160:
            y -= 256

        sprites.append({
            "oam_index": index,
            "x": x,
            "y": y,
            "width": width,
            "height": height,
            "shape": shape,
            "size_code": size,
            "color_depth": "8bpp" if color_8bpp else "4bpp",
            "object_mode": object_mode,
            "tile_number": tile_number,
            "palette_bank": None if color_8bpp else (attr2 >> 12) & 15,
            "priority": (attr2 >> 10) & 3,
            "hflip": bool(attr1 & (1 << 12)),
            "vflip": bool(attr1 & (1 << 13)),
            "mapping_1d": mapping_1d,
            "row_ranges_bytes": row_ranges,
        })
    return sprites


def _obj_resource_sprite_matches(
    bpp: int,
    tile_data_size: int,
    obj_tile_offsets: list[int],
    obj_sprites: list[dict[str, Any]],
    palette_matches: list[dict[str, Any]],
) -> list[dict[str, Any]]:
    """Join exact OBJ tile residency to sprites whose OAM ranges and palettes use it."""
    results: list[dict[str, Any]] = []
    for resource_start in obj_tile_offsets:
        resource_end = resource_start + tile_data_size
        for sprite in obj_sprites:
            if sprite.get("color_depth") != ("8bpp" if bpp == 8 else "4bpp"):
                continue
            sprite_palette = sprite.get("palette_bank")
            palette_match = (
                any(item.get("obj_palette_base_match") for item in palette_matches)
                if bpp == 8
                else any(
                    sprite_palette in item.get("obj_palette_bank_ids", [])
                    for item in palette_matches
                )
            )
            if not palette_match:
                continue
            intersections: list[list[int]] = []
            covered = 0
            for row_start, row_end in sprite["row_ranges_bytes"]:
                begin = max(resource_start, row_start)
                end = min(resource_end, row_end)
                if begin < end:
                    intersections.append([begin, end])
                    covered += end - begin
            if covered <= 0:
                continue
            results.append({
                "oam_index": sprite["oam_index"],
                "sprite_position": [sprite["x"], sprite["y"]],
                "sprite_dimensions": [sprite["width"], sprite["height"]],
                "sprite_tile_number": sprite["tile_number"],
                "sprite_palette_bank": sprite_palette,
                "sprite_priority": sprite["priority"],
                "sprite_hflip": sprite["hflip"],
                "sprite_vflip": sprite["vflip"],
                "mapping_1d": sprite["mapping_1d"],
                "resource_obj_vram_range": [
                    f"0x{resource_start:05X}", f"0x{resource_end:05X}"
                ],
                "sprite_resource_overlap_ranges": [
                    [f"0x{begin:05X}", f"0x{end:05X}"]
                    for begin, end in intersections
                ],
                "resource_tile_data_coverage": round(covered / tile_data_size, 4),
                "palette_match": True,
                "status": "same-capture-obj-tile-and-palette-candidate",
            })
    return results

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

    capture, vram, palette_ram, io, oam = _read_capture(capture_dir)
    _check_identity(index, capture)
    dispcnt = read_u16(io, 0x00)
    active_bgs = _bg_registers(io)
    active_obj_sprites = _active_obj_sprites(oam, dispcnt)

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
            expected_8bpp = signature == "SC8"
            bg_matches = []
            for bg in active_bgs:
                screen_base = int(bg["screen_base"])
                if bool(bg["color_8bpp"]) != expected_8bpp:
                    continue
                if screen_base + len(payload) > len(vram):
                    continue
                if vram[screen_base:screen_base + len(payload)] != payload:
                    continue
                bg_matches.append({
                    **bg,
                    "screen_payload_match": True,
                    "vram_screen_base": f"0x{screen_base:05X}",
                })
            matched_screens.append({
                "rom_offset": rom_offset,
                "container_magic": signature,
                "expanded_size": len(raw),
                "payload_bytes": payload_size,
                "payload_sha1": hashlib.sha1(payload).hexdigest(),
                "vram_offsets": [f"0x{offset:05X}" for offset in matches],
                "screen_map_candidate": resource.get("screen_map_candidate"),
                "active_bg_matches": bg_matches,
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
            obj_region = vram[OBJ_VRAM_BASE:]
            obj_alignment = 64 if bpp == 8 else 32
            obj_tile_matches = [
                OBJ_VRAM_BASE + offset
                for offset in range(0, len(obj_region) - tile_size + 1, obj_alignment)
                if obj_region[offset:offset + tile_size] == tile_data
            ] if tile_size <= len(obj_region) else []
            if not tile_matches and not obj_tile_matches and not palette_matches:
                continue
            bytes_per_tile = 32 if bpp == 4 else 64
            bg_char_matches: list[dict[str, Any]] = []
            for bg in active_bgs:
                if bool(bg["color_8bpp"]) != (bpp == 8):
                    continue
                char_base = int(bg["char_base"])
                char_limit = min(len(vram), char_base + 1024 * bytes_per_tile)
                # Search the BG's addressable character range directly rather
                # than relying on a capped global hit list; common patterns can
                # occur more than the metadata limit elsewhere in VRAM.
                bg_char_region = vram[char_base:char_limit]
                bg_relative_matches = find_all(
                    bg_char_region, tile_data,
                    limit=max(1, len(bg_char_region) // max(1, tile_size))
                )
                for relative_offset in bg_relative_matches:
                    offset = char_base + relative_offset
                    if (offset - char_base) % bytes_per_tile:
                        continue
                    palette_bg_banks = sorted({
                        bank
                        for palette_match in palette_matches
                        for bank in palette_match["bg_palette_bank_ids"]
                    })
                    palette_bg_base = any(
                        palette_match["bg_palette_base_match"]
                        for palette_match in palette_matches
                    )
                    bg_char_matches.append({
                        "bg": bg["bg"],
                        "char_base": f"0x{char_base:05X}",
                        "vram_tile_data_offset": f"0x{offset:05X}",
                        "base_tile_index": (offset - char_base) // bytes_per_tile,
                        "tile_count": tile_count,
                        "bg_palette_bank_ids": palette_bg_banks,
                        "bg_palette_base_match": palette_bg_base,
                    })
            obj_sprite_matches = _obj_resource_sprite_matches(
                bpp, tile_size, obj_tile_matches, active_obj_sprites, palette_matches
            )
            matched_graphics.append({
                "rom_offset": rom_offset,
                "container_magic": signature,
                "bits_per_pixel": bpp,
                "tile_count": tile_count,
                "tile_data_bytes": tile_size,
                "tile_data_sha1": hashlib.sha1(tile_data).hexdigest(),
                "tile_vram_offsets": [f"0x{offset:05X}" for offset in tile_matches],
                "obj_tile_vram_offsets": [f"0x{offset:05X}" for offset in obj_tile_matches],
                "palette_matches": palette_matches,
                "bg_char_matches": bg_char_matches,
                "obj_sprite_matches": obj_sprite_matches,
                "full_tile_data_match": bool(tile_matches),
                "full_obj_tile_data_match": bool(obj_tile_matches),
            })

    associations: list[dict[str, Any]] = []
    for screen in matched_screens:
        map_info = screen.get("screen_map_candidate")
        if not isinstance(map_info, dict):
            continue
        signature = screen.get("container_magic")
        wanted_graphics = "CG4" if signature == "SC4" else "CG8" if signature == "SC8" else ""
        tile_min = map_info.get("tile_index_min")
        tile_max = map_info.get("tile_index_max")
        if not wanted_graphics or not isinstance(tile_min, int) or not isinstance(tile_max, int):
            continue
        required_banks = set(map_info.get("palette_bank_ids", []))
        for bg in screen.get("active_bg_matches", []):
            if not isinstance(bg, dict):
                continue
            for graphics in matched_graphics:
                if graphics.get("container_magic") != wanted_graphics:
                    continue
                for graphics_bg in graphics.get("bg_char_matches", []):
                    if not isinstance(graphics_bg, dict) or graphics_bg.get("bg") != bg.get("bg"):
                        continue
                    base_tile = graphics_bg["base_tile_index"]
                    tile_end = base_tile + graphics_bg["tile_count"]
                    overlap_start = max(tile_min, base_tile)
                    overlap_end = min(tile_max + 1, tile_end)
                    overlap = max(0, overlap_end - overlap_start)
                    span = max(1, tile_max - tile_min + 1)
                    coverage = overlap / span
                    if coverage <= 0:
                        continue
                    available_banks = set(graphics_bg["bg_palette_bank_ids"])
                    if signature == "SC4" and not required_banks.issubset(available_banks):
                        continue
                    if signature == "SC8" and not graphics_bg["bg_palette_base_match"]:
                        continue
                    associations.append({
                        "screen_rom_offset": screen["rom_offset"],
                        "graphics_rom_offset": graphics["rom_offset"],
                        "bg": bg["bg"],
                        "tile_index_span": [tile_min, tile_max],
                        "graphics_tile_range": [base_tile, tile_end - 1],
                        "tile_index_range_coverage": round(coverage, 4),
                        "required_palette_banks": sorted(required_banks),
                        "matched_palette_banks": sorted(available_banks),
                        "status": "same-live-bg-byte-matched-candidate",
                    })

    report = {
        "format_version": 2,
        "rom_identity": index.get("source_rom", {}),
        "capture_label": capture.get("label"),
        "capture_timestamp_utc": capture.get("captured_at_utc"),
        "bg_configuration": active_bgs,
        "obj_configuration": {
            "mapping_1d": bool(dispcnt & (1 << 6)),
            "regular_sprite_count": len(active_obj_sprites),
            "affine_sprites_skipped": sum(
                1 for index in range(128)
                if read_u16(oam, index * 8) & (1 << 8)
            ),
        },
        "match_method": "byte-exact VRAM/palette matches constrained by active BG registers and regular OAM tile ranges",
        "matched_screen_resources": matched_screens,
        "matched_character_graphics": matched_graphics,
        "same_bg_resource_candidates": associations,
        "summary": {
            "matched_screen_resources": len(matched_screens),
            "screen_resources_at_active_bg_screen_bases": sum(
                bool(item.get("active_bg_matches")) for item in matched_screens
            ),
            "matched_character_graphics": len(matched_graphics),
            "character_resources_at_active_bg_char_bases": sum(
                bool(item.get("bg_char_matches")) for item in matched_graphics
            ),
            "same_bg_resource_candidates": len(associations),
            "character_resources_at_obj_vram": sum(
                bool(item.get("obj_tile_vram_offsets")) for item in matched_graphics
            ),
            "obj_sprite_candidates": sum(
                len(item.get("obj_sprite_matches", [])) for item in matched_graphics
            ),
        },
        "limitations": [
            "A byte match establishes that a resource payload is resident in this capture, not which routine loaded it.",
            "A same-BG candidate still needs review against the decoded tilemap and actual screenshot; several resources may occupy one character block.",
            "Resources transformed, partially loaded, rearranged or overwritten before capture may not produce an exact match.",
            "Affine OBJ entries are skipped; regular tiled OBJ ranges use captured OAM shape, size, 1D/2D mapping, tile index and palette bank.",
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
    print(f"Screen resources at active BG map bases: {report['summary']['screen_resources_at_active_bg_screen_bases']}")
    print(f"Matched character resources: {report['summary']['matched_character_graphics']}")
    print(f"Character resources at active BG char bases: {report['summary']['character_resources_at_active_bg_char_bases']}")
    print(f"Same-BG candidates: {report['summary']['same_bg_resource_candidates']}")
    print(f"Character resources at OBJ VRAM: {report['summary']['character_resources_at_obj_vram']}")
    print(f"OBJ sprite candidates: {report['summary']['obj_sprite_candidates']}")
    print(f"Report: {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
