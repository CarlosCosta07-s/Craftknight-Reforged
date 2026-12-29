#!/usr/bin/env python3
"""Pack verified original BG/OBJ PNGs into the local SNRTX001 runtime format.

The pack contains source texture pixels and source metadata only. It does not
create map geometry or infer sprite world coordinates. Keep it under build/.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from pathlib import Path
from typing import Any

from PIL import Image

# Also runnable as "python tools/<name>.py", as the documentation shows.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from tools.validate_remaster_asset_manifest import ManifestError, validate_manifest

MAGIC = b"SNRTX001"
VERSION = 2
TILEMAP_MAGIC = b"SNTMAP01"
TILEMAP_VERSION = 2
MAX_TILEMAPS = 4
MAX_TILEMAP_CELLS = 4096
# Four BG albedo layers + 128 OBJ slots + one unique tile per cell in four
# 64x64 hardware BG maps. The binary field is uint16, with 0xffff reserved.
MAX_ASSETS = 4 + 128 + 4 * MAX_TILEMAP_CELLS
MAX_ID_BYTES = 64
MAX_SOURCE_TILES = 1024
MAX_TEXTURE_PIXELS = 512 * 512
ID_PATTERN = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$")


class TexturePackError(ValueError):
    """Raised when a scene manifest cannot be packed safely."""


def _safe_build_path(root: Path, relative: Any, label: str) -> Path:
    if not isinstance(relative, str) or not relative.strip():
        raise TexturePackError(f"{label} path is missing")
    raw = Path(relative)
    if raw.is_absolute() or ".." in raw.parts or not raw.parts or raw.parts[0] != "build":
        raise TexturePackError(f"{label} must be stored under ignored build/")
    resolved_root = root.resolve()
    build_root = (resolved_root / "build").resolve()
    resolved = (resolved_root / raw).resolve()
    if resolved != build_root and build_root not in resolved.parents:
        raise TexturePackError(f"{label} resolves outside ignored build/")
    if not resolved.is_file():
        raise TexturePackError(f"{label} file does not exist: {relative}")
    return resolved


def _safe_output_path(root: Path, output: Path) -> Path:
    resolved_root = root.resolve()
    resolved = output if output.is_absolute() else resolved_root / output
    resolved = resolved.resolve()
    build_root = (resolved_root / "build").resolve()
    if resolved == build_root or build_root not in resolved.parents:
        raise TexturePackError("texture pack output must be inside ignored build/")
    if resolved.exists():
        raise TexturePackError("texture pack already exists; refusing to overwrite it")
    return resolved


def _png_rgba(path: Path, asset_id: str, kind: str) -> tuple[int, int, bytes]:
    try:
        with Image.open(path) as opened:
            if opened.format != "PNG" or opened.mode != "RGBA":
                raise TexturePackError(
                    f"asset {asset_id} must be an RGBA PNG, not {opened.format}/{opened.mode}"
                )
            opened.verify()
        with Image.open(path) as opened:
            width, height = opened.size
            if width < 1 or height < 1 or width * height > MAX_TEXTURE_PIXELS:
                raise TexturePackError(f"asset {asset_id} dimensions exceed the pack limits")
            if kind == "sprite" and (width > 64 or height > 64):
                raise TexturePackError(f"sprite asset {asset_id} exceeds the 64x64 GBA OBJ limit")
            rgba = opened.tobytes()
    except OSError as exc:
        raise TexturePackError(f"asset {asset_id} is not a readable PNG: {exc}") from exc
    if len(rgba) != width * height * 4:
        raise TexturePackError(f"asset {asset_id} RGBA payload has an unexpected size")
    return width, height, rgba


def _tile_numbers(source: dict[str, Any], asset_id: str) -> list[int]:
    values = source.get("tile_numbers")
    if (not isinstance(values, list) or not values or len(values) > MAX_SOURCE_TILES or
            any(not isinstance(value, int) or isinstance(value, bool) or
                value < 0 or value > 1023 for value in values)):
        raise TexturePackError(f"asset {asset_id} has invalid source tile numbers")
    result = sorted(set(values))
    if len(result) != len(values):
        raise TexturePackError(f"asset {asset_id} repeats source tile numbers")
    return result


def _record_for_asset(root: Path, asset: dict[str, Any]) -> tuple[dict[str, Any], bytes] | None:
    asset_id = asset.get("id")
    if not isinstance(asset_id, str) or not ID_PATTERN.fullmatch(asset_id):
        raise TexturePackError("asset has a missing or invalid id")
    source = asset.get("source")
    if not isinstance(source, dict):
        raise TexturePackError(f"asset {asset_id} has no source metadata")
    source_kind = source.get("kind")
    asset_kind = asset.get("kind")

    # Surface maps are derived technical channels; the first runtime texture
    # bank contains only captured original BG albedo and original OBJ pixels.
    if source_kind == "derived_from_original":
        return None
    screen_x, screen_y = 0, 0
    if asset_kind == "albedo" and source_kind == "gba_bg_capture":
        kind = 1
        source_index = source.get("background_index")
        if not isinstance(source_index, int) or isinstance(source_index, bool) or source_index not in range(4):
            raise TexturePackError(f"BG asset {asset_id} has an invalid background index")
        color_depth, palette_bank, priority, flags = 0, 255, 255, 0
        image_kind = "environment"
    elif asset_kind == "tile_texture" and source_kind == "gba_bg_capture":
        kind = 3
        source_index = source.get("background_index")
        if not isinstance(source_index, int) or isinstance(source_index, bool) or source_index not in range(4):
            raise TexturePackError(f"BG tile asset {asset_id} has an invalid background index")
        depth = source.get("color_depth")
        palette_bank = source.get("palette_bank")
        if depth == "4bpp":
            color_depth = 4
            if not isinstance(palette_bank, int) or isinstance(palette_bank, bool) or palette_bank not in range(16):
                raise TexturePackError(f"4bpp BG tile asset {asset_id} has an invalid palette bank")
        elif depth == "8bpp":
            color_depth = 8
            if palette_bank != 255:
                raise TexturePackError(f"8bpp BG tile asset {asset_id} must use palette marker 255")
        else:
            raise TexturePackError(f"BG tile asset {asset_id} has an unsupported color depth")
        palette_bank = int(palette_bank)
        priority, flags = 255, 0
        image_kind = "tile"
    elif asset_kind == "sprite_texture" and source_kind == "gba_obj_capture":
        kind = 2
        oam_indices = source.get("oam_indices")
        if (not isinstance(oam_indices, list) or len(oam_indices) != 1 or
                not isinstance(oam_indices[0], int) or isinstance(oam_indices[0], bool) or
                oam_indices[0] not in range(128)):
            raise TexturePackError(f"sprite asset {asset_id} must identify exactly one OAM entry")
        source_index = oam_indices[0]
        depth = source.get("color_depth")
        if depth == "4bpp":
            color_depth = 4
            palette_bank = source.get("palette_bank")
            if not isinstance(palette_bank, int) or isinstance(palette_bank, bool) or palette_bank not in range(16):
                raise TexturePackError(f"4bpp sprite asset {asset_id} has an invalid palette bank")
        elif depth == "8bpp":
            color_depth = 8
            if source.get("palette_bank") is not None:
                raise TexturePackError(f"8bpp sprite asset {asset_id} must not declare a palette bank")
            palette_bank = 255
        else:
            raise TexturePackError(f"sprite asset {asset_id} has an unsupported color depth")
        priority = source.get("priority")
        hflip, vflip = source.get("hflip"), source.get("vflip")
        screen_x, screen_y = source.get("screen_x"), source.get("screen_y")
        if (not isinstance(priority, int) or isinstance(priority, bool) or priority not in range(4) or
                not isinstance(hflip, bool) or not isinstance(vflip, bool) or
                not isinstance(screen_x, int) or isinstance(screen_x, bool) or
                not isinstance(screen_y, int) or isinstance(screen_y, bool) or
                screen_x < -256 or screen_x > 255 or screen_y < -96 or screen_y > 159):
            raise TexturePackError(f"sprite asset {asset_id} has invalid OAM metadata/coordinates")
        flags = (1 if hflip else 0) | (2 if vflip else 0)
        image_kind = "sprite"
    else:
        raise TexturePackError(
            f"asset {asset_id} is not a supported original BG albedo or regular OBJ texture"
        )

    tile_numbers = _tile_numbers(source, asset_id)
    if image_kind == "tile" and len(tile_numbers) != 1:
        raise TexturePackError(f"BG tile asset {asset_id} must identify exactly one source tile")
    path = _safe_build_path(root, asset.get("path"), f"texture {asset_id}")
    width, height, rgba = _png_rgba(path, asset_id, image_kind)
    if image_kind == "environment" and (width > 512 or height > 512):
        raise TexturePackError(f"BG asset {asset_id} exceeds the 512x512 limit")
    if image_kind == "tile" and (width != 8 or height != 8):
        raise TexturePackError(f"BG tile asset {asset_id} must be exactly 8x8 pixels")

    record = {
        "id": asset_id,
        "kind": kind,
        "source_index": source_index,
        "screen_x": screen_x,
        "screen_y": screen_y,
        "width": width,
        "height": height,
        "color_depth": color_depth,
        "palette_bank": palette_bank,
        "priority": priority,
        "flags": flags,
        "tile_numbers": tile_numbers,
    }
    return record, rgba


def _u32_from_hex(value: Any, label: str) -> int:
    if not isinstance(value, str) or not re.fullmatch(r"0x[0-9A-Fa-f]{1,8}", value):
        raise TexturePackError(f"{label} must be a hexadecimal 32-bit value")
    return int(value, 16)


def _pack_tilemaps(
    manifest: dict[str, Any],
    records: list[tuple[dict[str, Any], bytes]],
    sha1: str,
) -> bytes:
    tilemaps = manifest.get("tilemaps", [])
    if not isinstance(tilemaps, list):
        raise TexturePackError("scene manifest tilemaps must be a list")
    if not tilemaps:
        return b""
    if len(tilemaps) > MAX_TILEMAPS:
        raise TexturePackError("scene contains more BG tilemaps than the format supports")

    asset_indices = {
        record["id"]: index
        for index, (record, _) in enumerate(records)
        if record["kind"] == 3
    }
    if len(asset_indices) != sum(record["kind"] == 3 for record, _ in records):
        raise TexturePackError("texture catalog has duplicate BG tile asset ids")

    payload = bytearray()
    payload.extend(struct.pack("<8sHH", TILEMAP_MAGIC, TILEMAP_VERSION, len(tilemaps)))
    payload.extend(bytes.fromhex(sha1))
    seen_backgrounds: set[int] = set()

    for tilemap in tilemaps:
        if not isinstance(tilemap, dict):
            raise TexturePackError("tilemap entries must be objects")
        bg_index = tilemap.get("background_index")
        if (not isinstance(bg_index, int) or isinstance(bg_index, bool) or
                bg_index not in range(4) or bg_index in seen_backgrounds):
            raise TexturePackError("tilemap background index is invalid or duplicated")
        seen_backgrounds.add(bg_index)
        width, height = tilemap.get("width_tiles"), tilemap.get("height_tiles")
        if (not isinstance(width, int) or isinstance(width, bool) or
                not isinstance(height, int) or isinstance(height, bool) or
                width < 1 or height < 1 or width > 64 or height > 64 or
                width * height > MAX_TILEMAP_CELLS):
            raise TexturePackError(f"BG{bg_index} tilemap dimensions are invalid")
        priority = tilemap.get("priority")
        if not isinstance(priority, int) or isinstance(priority, bool) or priority not in range(4):
            raise TexturePackError(f"BG{bg_index} tilemap GBA priority is invalid")
        depth = tilemap.get("color_depth")
        if depth not in {"4bpp", "8bpp"}:
            raise TexturePackError(f"BG{bg_index} tilemap color depth is invalid")
        depth_value = 4 if depth == "4bpp" else 8
        scroll = tilemap.get("scroll")
        if (not isinstance(scroll, list) or len(scroll) != 2 or
                any(not isinstance(value, int) or isinstance(value, bool) or
                    value < 0 or value > 511 for value in scroll)):
            raise TexturePackError(f"BG{bg_index} tilemap scroll is invalid")
        char_base = _u32_from_hex(tilemap.get("char_base"), f"BG{bg_index} char_base")
        screen_base = _u32_from_hex(tilemap.get("screen_base"), f"BG{bg_index} screen_base")
        cells = tilemap.get("cells")
        if not isinstance(cells, list) or len(cells) != width * height:
            raise TexturePackError(f"BG{bg_index} tilemap cell count is invalid")
        by_position: dict[tuple[int, int], dict[str, Any]] = {}
        for cell in cells:
            if not isinstance(cell, dict):
                raise TexturePackError(f"BG{bg_index} tilemap cell must be an object")
            x, y = cell.get("cell_x"), cell.get("cell_y")
            if (not isinstance(x, int) or isinstance(x, bool) or
                    not isinstance(y, int) or isinstance(y, bool) or
                    x not in range(width) or y not in range(height) or
                    (x, y) in by_position):
                raise TexturePackError(f"BG{bg_index} tilemap cell coordinate is invalid")
            by_position[(x, y)] = cell

        payload.extend(struct.pack(
            "<BBBBHHHHIII",
            bg_index, depth_value, priority, 0,
            width, height, scroll[0], scroll[1],
            char_base, screen_base, width * height,
        ))
        for y in range(height):
            for x in range(width):
                cell = by_position[(x, y)]
                tile_number = cell.get("tile_number")
                palette_bank = cell.get("palette_bank")
                hflip, vflip = cell.get("hflip"), cell.get("vflip")
                if (not isinstance(tile_number, int) or isinstance(tile_number, bool) or
                        tile_number not in range(1024) or
                        not isinstance(hflip, bool) or not isinstance(vflip, bool)):
                    raise TexturePackError(f"BG{bg_index} tilemap cell has invalid source metadata")
                if depth_value == 4:
                    if (not isinstance(palette_bank, int) or isinstance(palette_bank, bool) or
                            palette_bank not in range(16)):
                        raise TexturePackError(f"BG{bg_index} 4bpp cell has an invalid palette bank")
                elif palette_bank != 255:
                    raise TexturePackError(f"BG{bg_index} 8bpp cell must use palette marker 255")

                asset_id = cell.get("tile_asset_id")
                asset_index = 0xFFFF
                if asset_id is not None:
                    if asset_id not in asset_indices:
                        raise TexturePackError(
                            f"BG{bg_index} cell references a tile texture absent from SNRTX001"
                        )
                    asset_index = asset_indices[asset_id]
                    record = records[asset_index][0]
                    if (record["source_index"] != bg_index or
                            record["tile_numbers"] != [tile_number] or
                            record["palette_bank"] != palette_bank or
                            record["color_depth"] != depth_value):
                        raise TexturePackError(
                            f"BG{bg_index} cell does not match packed source tile {asset_id}"
                        )
                flags = (1 if hflip else 0) | (2 if vflip else 0)
                payload.extend(struct.pack(
                    "<HBBH", tile_number, palette_bank, flags, asset_index
                ))
    return bytes(payload)


def pack_remaster_textures(
    manifest_path: Path,
    output_path: Path,
    repository_root: Path = Path("."),
    tilemap_output_path: Path | None = None,
) -> dict[str, Any]:
    root = repository_root.resolve()
    manifest_file = manifest_path if manifest_path.is_absolute() else root / manifest_path
    manifest_file = manifest_file.resolve()
    _safe_build_path(root, manifest_file.relative_to(root).as_posix(), "scene manifest")
    try:
        validate_manifest(manifest_file, root)
        manifest = json.loads(manifest_file.read_text(encoding="utf-8"))
    except (ManifestError, OSError, json.JSONDecodeError, ValueError) as exc:
        raise TexturePackError(f"scene manifest validation failed: {exc}") from exc

    rom = manifest.get("rom")
    sha1 = rom.get("sha1") if isinstance(rom, dict) else None
    if not isinstance(sha1, str) or not re.fullmatch(r"[0-9a-f]{40}", sha1):
        raise TexturePackError("scene manifest has no valid source ROM SHA-1")

    assets = manifest.get("assets")
    if not isinstance(assets, list):
        raise TexturePackError("scene manifest assets must be a list")
    records: list[tuple[dict[str, Any], bytes]] = []
    for asset in assets:
        if not isinstance(asset, dict):
            raise TexturePackError("scene asset entries must be objects")
        packed = _record_for_asset(root, asset)
        if packed is not None:
            records.append(packed)
    if not records:
        raise TexturePackError("scene manifest contains no supported captured BG/OBJ textures")
    if len(records) > MAX_ASSETS:
        raise TexturePackError("scene contains more captured textures than the format supports")

    seen_ids: set[str] = set()
    seen_sources: set[tuple[int, int, int, int]] = set()
    for record, _ in records:
        if record["id"] in seen_ids:
            raise TexturePackError(f"duplicate texture asset id {record['id']}")
        seen_ids.add(record["id"])
        if record["kind"] == 3:
            source_key = (
                record["kind"], record["source_index"],
                record["tile_numbers"][0], record["palette_bank"],
            )
        else:
            source_key = (record["kind"], record["source_index"], 0, 255)
        if source_key in seen_sources:
            raise TexturePackError("duplicate BG tile/palette slot or duplicate BG/OAM entry")
        seen_sources.add(source_key)

    tilemap_data = _pack_tilemaps(manifest, records, sha1)
    if tilemap_data and tilemap_output_path is None:
        raise TexturePackError(
            "scene manifest contains captured tilemaps; provide --tilemap-out for the SNTMAP01 file"
        )
    if not tilemap_data and tilemap_output_path is not None:
        raise TexturePackError("tilemap output was requested but the scene has no captured BG tilemaps")

    output_file = _safe_output_path(root, output_path)
    tilemap_file = (
        _safe_output_path(root, tilemap_output_path)
        if tilemap_output_path is not None else None
    )
    if tilemap_file is not None and tilemap_file == output_file:
        raise TexturePackError("texture and tilemap outputs must be different files")
    output_file.parent.mkdir(parents=True, exist_ok=True)
    if tilemap_file is not None:
        tilemap_file.parent.mkdir(parents=True, exist_ok=True)

    temporary = output_file.with_name(f".{output_file.name}.tmp")
    tilemap_temporary = (
        tilemap_file.with_name(f".{tilemap_file.name}.tmp")
        if tilemap_file is not None else None
    )
    created_outputs: list[Path] = []
    try:
        with temporary.open("wb") as stream:
            stream.write(struct.pack("<8sHH", MAGIC, VERSION, len(records)))
            stream.write(bytes.fromhex(sha1))
            for record, rgba in records:
                asset_id = record["id"].encode("ascii")
                tiles = record["tile_numbers"]
                stream.write(struct.pack(
                    "<HBBhhHHBBBBHI",
                    len(asset_id),
                    record["kind"],
                    record["source_index"],
                    record["screen_x"],
                    record["screen_y"],
                    record["width"],
                    record["height"],
                    record["color_depth"],
                    record["palette_bank"],
                    record["priority"],
                    record["flags"],
                    len(tiles),
                    len(rgba),
                ))
                stream.write(asset_id)
                for tile in tiles:
                    stream.write(struct.pack("<H", tile))
                stream.write(rgba)
        if tilemap_temporary is not None:
            tilemap_temporary.write_bytes(tilemap_data)
        temporary.replace(output_file)
        created_outputs.append(output_file)
        if tilemap_temporary is not None and tilemap_file is not None:
            tilemap_temporary.replace(tilemap_file)
            created_outputs.append(tilemap_file)
    except OSError:
        for created in created_outputs:
            if created.exists():
                created.unlink()
        raise
    finally:
        for candidate in (temporary, tilemap_temporary):
            if candidate is not None and candidate.exists():
                candidate.unlink()

    return {
        "path": output_file.relative_to(root).as_posix(),
        "tilemap_path": (
            tilemap_file.relative_to(root).as_posix() if tilemap_file is not None else None
        ),
        "source_rom_sha1": sha1,
        "texture_count": len(records),
        "tilemap_count": len(manifest.get("tilemaps", [])),
        "texture_bytes": output_file.stat().st_size,
        "tilemap_bytes": tilemap_file.stat().st_size if tilemap_file is not None else 0,
        "environment_albedo_count": sum(record["kind"] == 1 for record, _ in records),
        "sprite_texture_count": sum(record["kind"] == 2 for record, _ in records),
        "background_tile_count": sum(record["kind"] == 3 for record, _ in records),
        "bytes": output_file.stat().st_size + (
            tilemap_file.stat().st_size if tilemap_file is not None else 0
        ),
    }


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path, help="Validated scene asset manifest under build/")
    parser.add_argument("--out", required=True, type=Path, help="New .snrtx path under build/")
    parser.add_argument("--tilemap-out", type=Path,
                        help="New .sntm path under build/ when captured BG tilemaps exist")
    parser.add_argument("--root", type=Path, default=Path("."))
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        result = pack_remaster_textures(
            args.manifest, args.out, args.root, args.tilemap_out
        )
    except (TexturePackError, OSError, ValueError) as exc:
        print(f"remaster texture packing failed: {exc}", file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    print("PASS: texture pack contains only verified original GBA BG/OBJ pixels.")
    if result["tilemap_path"]:
        print(f"Captured BG tilemaps: {result['tilemap_path']}")
    print("World placement and 3D geometry reconstruction remain separate, calibrated steps.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
