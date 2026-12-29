#!/usr/bin/env python3
"""Build a provenance-checked remaster scene manifest from a live GBA capture.

The tool does not add geometry or invent artwork. It registers only exact BG
layers and regular OBJ textures exported from the capture renderer.
All referenced data remains under ignored build/ folders.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Any

from PIL import Image

# Also runnable as "python tools/<name>.py", as the documentation shows.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from tools.validate_remaster_asset_manifest import (
    GAME_TITLE,
    ROM_SHA1,
    ManifestError,
    validate_manifest,
)

LABEL_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$")
REQUIRED_REGIONS = ("vram", "palette", "oam", "io")


class CaptureManifestError(ValueError):
    """Raised when capture metadata cannot safely produce a scene manifest."""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def sha1_file(path: Path) -> str:
    digest = hashlib.sha1()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _build_root(root: Path) -> Path:
    return (root.resolve() / "build").resolve()


def _safe_existing_build_file(root: Path, path: Path, label: str) -> Path:
    raw = path if not path.is_absolute() else path
    resolved_root = root.resolve()
    resolved = raw.resolve() if raw.is_absolute() else (resolved_root / raw).resolve()
    build_root = _build_root(root)
    if resolved == build_root or build_root not in resolved.parents:
        raise CaptureManifestError(f"{label} must be inside ignored build/")
    if not resolved.is_file():
        raise CaptureManifestError(f"{label} does not exist: {path}")
    return resolved


def _safe_child_file(root: Path, parent: Path, filename: Any, label: str) -> Path:
    if not isinstance(filename, str) or not filename.strip():
        raise CaptureManifestError(f"{label} filename is missing")
    raw = Path(filename)
    if raw.is_absolute() or ".." in raw.parts:
        raise CaptureManifestError(f"{label} filename must be relative and cannot traverse paths")
    return _safe_existing_build_file(root, parent / raw, label)


def _repo_relative(root: Path, path: Path) -> str:
    return path.resolve().relative_to(root.resolve()).as_posix()


def _verify_png(
    path: Path,
    label: str,
    expected_size: tuple[int, int],
    expected_mode: str,
) -> None:
    try:
        with Image.open(path) as image:
            image.verify()
        with Image.open(path) as image:
            if image.size != expected_size:
                raise CaptureManifestError(
                    f"{label} dimensions {image.size} do not match {expected_size}"
                )
            if image.mode != expected_mode:
                raise CaptureManifestError(
                    f"{label} must use {expected_mode} pixels, got {image.mode}"
                )
    except OSError as exc:
        raise CaptureManifestError(f"{label} is not a readable PNG: {exc}") from exc


def _read_json(path: Path, label: str) -> dict[str, Any]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise CaptureManifestError(f"cannot read {label}: {exc}") from exc
    if not isinstance(data, dict):
        raise CaptureManifestError(f"{label} root must be a JSON object")
    return data


def _capture_evidence(
    root: Path,
    capture_path: Path,
    capture: dict[str, Any],
    render_path: Path,
) -> list[dict[str, str]]:
    evidence: list[dict[str, str]] = []
    screenshot = capture.get("screenshot")
    if not isinstance(screenshot, dict):
        raise CaptureManifestError("capture has no screenshot metadata")
    screenshot_path = _safe_child_file(
        root, capture_path.parent, screenshot.get("file"), "original screenshot"
    )
    width, height = screenshot.get("width"), screenshot.get("height")
    if not isinstance(width, int) or not isinstance(height, int) or width <= 0 or height <= 0:
        raise CaptureManifestError("capture screenshot dimensions are invalid")
    _verify_png(screenshot_path, "original screenshot", (width, height), "RGB")
    evidence.append({
        "role": "screenshot",
        "path": _repo_relative(root, screenshot_path),
        "sha256": sha256_file(screenshot_path),
    })

    regions = capture.get("regions")
    if not isinstance(regions, dict):
        raise CaptureManifestError("capture has no raw GBA regions")
    for region in REQUIRED_REGIONS:
        metadata = regions.get(region)
        if not isinstance(metadata, dict):
            raise CaptureManifestError(f"capture is missing raw {region} region")
        region_path = _safe_child_file(
            root, capture_path.parent, metadata.get("file"), f"raw {region} region"
        )
        expected_bytes = metadata.get("bytes")
        if not isinstance(expected_bytes, int) or expected_bytes != region_path.stat().st_size:
            raise CaptureManifestError(f"raw {region} region byte count does not match")
        evidence.append({
            "role": region,
            "path": _repo_relative(root, region_path),
            "sha256": sha256_file(region_path),
        })

    if "ewram" in regions and isinstance(regions["ewram"], dict):
        metadata = regions["ewram"]
        region_path = _safe_child_file(
            root, capture_path.parent, metadata.get("file"), "raw EWRAM region"
        )
        expected_bytes = metadata.get("bytes")
        if not isinstance(expected_bytes, int) or expected_bytes != region_path.stat().st_size:
            raise CaptureManifestError("raw EWRAM region byte count does not match")
        evidence.append({
            "role": "ewram",
            "path": _repo_relative(root, region_path),
            "sha256": sha256_file(region_path),
        })

    evidence.append({
        "role": "render_metadata",
        "path": _repo_relative(root, render_path),
        "sha256": sha256_file(render_path),
    })
    return evidence


def build_scene_manifest(
    capture_path: Path,
    render_path: Path,
    rom_path: Path,
    output_path: Path,
    repository_root: Path = Path("."),
) -> dict[str, Any]:
    root = repository_root.resolve()
    capture_path = _safe_existing_build_file(root, capture_path, "capture manifest")
    render_path = _safe_existing_build_file(root, render_path, "render metadata")
    rom_path = rom_path.resolve()
    if not rom_path.is_file():
        raise CaptureManifestError(f"local ROM file does not exist: {rom_path}")
    actual_rom_sha1 = sha1_file(rom_path)
    if actual_rom_sha1 != ROM_SHA1:
        raise CaptureManifestError(
            f"ROM SHA-1 does not match the configured USA game: {actual_rom_sha1}"
        )

    capture = _read_json(capture_path, "capture manifest")
    rendered = _read_json(render_path, "render metadata")
    if capture.get("format_version") != 1 or rendered.get("format_version") != 1:
        raise CaptureManifestError("unsupported capture/render manifest format")
    label = capture.get("label")
    if not isinstance(label, str) or not LABEL_RE.fullmatch(label):
        raise CaptureManifestError("capture label is missing or invalid")
    if rendered.get("label") != label or rendered.get("source_capture") != capture_path.name:
        raise CaptureManifestError("render metadata does not describe the selected capture")
    if rendered.get("display_mode") not in (0, 1):
        raise CaptureManifestError("only supported GBA text/tile display modes can be registered")

    capture_id = "live_original_capture"
    capture_record = {
        "id": capture_id,
        "label": label,
        "path": _repo_relative(root, capture_path),
        "sha256": sha256_file(capture_path),
        "evidence_files": _capture_evidence(root, capture_path, capture, render_path),
    }

    assets: list[dict[str, Any]] = []
    material_records: list[dict[str, str]] = []
    tilemap_records: list[dict[str, Any]] = []
    screenshot_meta = capture.get("screenshot")
    expected_scene_size = (screenshot_meta["width"], screenshot_meta["height"])
    seen_bg: set[int] = set()
    backgrounds = rendered.get("backgrounds")
    if not isinstance(backgrounds, list):
        raise CaptureManifestError("render metadata backgrounds must be a list")
    for background in backgrounds:
        if not isinstance(background, dict):
            raise CaptureManifestError("rendered background record must be an object")
        bg = background.get("bg")
        if not isinstance(bg, int) or bg not in range(4) or bg in seen_bg:
            raise CaptureManifestError("rendered BG index is invalid or duplicated")
        seen_bg.add(bg)
        tile_numbers = background.get("tile_numbers")
        if (not isinstance(tile_numbers, list) or not tile_numbers or
                any(not isinstance(tile, int) or tile < 0 or tile > 1023
                    for tile in tile_numbers)):
            raise CaptureManifestError(f"BG{bg} has no valid source tile-number list")
        layer_path = _safe_existing_build_file(
            root, render_path.parent / f"{label}.bg{bg}.png", f"rendered BG{bg} texture"
        )
        _verify_png(layer_path, f"rendered BG{bg} texture", expected_scene_size, "RGBA")
        asset_id = f"bg{bg}_albedo"
        assets.append({
            "id": asset_id,
            "kind": "albedo",
            "path": _repo_relative(root, layer_path),
            "sha256": sha256_file(layer_path),
            "source": {
                "kind": "gba_bg_capture",
                "capture_id": capture_id,
                "background_index": bg,
                "tile_numbers": sorted(set(tile_numbers)),
            },
        })
        material_records.append({
            "id": f"bg{bg}_material",
            "albedo_asset_id": asset_id,
        })

        tile_textures = background.get("tile_textures", [])
        if not isinstance(tile_textures, list):
            raise CaptureManifestError(f"BG{bg} tile_textures must be a list")
        if tile_textures:
            tilemap = background.get("tilemap")
            if not isinstance(tilemap, dict):
                raise CaptureManifestError(f"BG{bg} tile textures require captured tilemap metadata")
            width_tiles = tilemap.get("width_tiles")
            height_tiles = tilemap.get("height_tiles")
            scroll = tilemap.get("scroll")
            color_depth = tilemap.get("color_depth")
            if (not isinstance(width_tiles, int) or isinstance(width_tiles, bool) or
                    not isinstance(height_tiles, int) or isinstance(height_tiles, bool) or
                    width_tiles < 1 or height_tiles < 1 or width_tiles > 64 or
                    height_tiles > 64 or width_tiles * height_tiles > 4096):
                raise CaptureManifestError(f"BG{bg} captured tilemap dimensions are invalid")
            if (not isinstance(scroll, list) or len(scroll) != 2 or
                    any(not isinstance(value, int) or isinstance(value, bool) or
                        value < 0 or value > 511 for value in scroll)):
                raise CaptureManifestError(f"BG{bg} captured tilemap scroll is invalid")
            if color_depth not in {"4bpp", "8bpp"} or color_depth != background.get("color_depth"):
                raise CaptureManifestError(f"BG{bg} tilemap color depth does not match its BG control")

            tile_asset_by_key: dict[tuple[int, int], str] = {}
            for tile_record in tile_textures:
                if not isinstance(tile_record, dict):
                    raise CaptureManifestError(f"BG{bg} tile texture record must be an object")
                tile_number = tile_record.get("tile_number")
                palette_bank = tile_record.get("palette_bank")
                tile_depth = tile_record.get("color_depth")
                tile_asset_id = tile_record.get("asset_id")
                if (not isinstance(tile_number, int) or isinstance(tile_number, bool) or
                        tile_number < 0 or tile_number > 1023):
                    raise CaptureManifestError(f"BG{bg} tile texture has an invalid tile number")
                expected_bank = 255 if color_depth == "8bpp" else range(16)
                if color_depth == "8bpp":
                    valid_bank = palette_bank == 255
                else:
                    valid_bank = (isinstance(palette_bank, int) and
                                  not isinstance(palette_bank, bool) and palette_bank in expected_bank)
                if not valid_bank or tile_depth != color_depth:
                    raise CaptureManifestError(f"BG{bg} tile texture palette/depth metadata is invalid")
                if (not isinstance(tile_asset_id, str) or
                        not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,63}", tile_asset_id)):
                    raise CaptureManifestError(f"BG{bg} tile texture asset id is invalid")
                key = (tile_number, palette_bank)
                if key in tile_asset_by_key:
                    raise CaptureManifestError(f"BG{bg} duplicates a tile/palette texture")
                texture_path = _safe_child_file(
                    root, render_path.parent, tile_record.get("file"),
                    f"BG{bg} tile {tile_number} palette {palette_bank}",
                )
                _verify_png(
                    texture_path, f"BG{bg} tile {tile_number}", (8, 8), "RGBA"
                )
                tile_asset_by_key[key] = tile_asset_id
                assets.append({
                    "id": tile_asset_id,
                    "kind": "tile_texture",
                    "path": _repo_relative(root, texture_path),
                    "sha256": sha256_file(texture_path),
                    "source": {
                        "kind": "gba_bg_capture",
                        "capture_id": capture_id,
                        "background_index": bg,
                        "tile_numbers": [tile_number],
                        "color_depth": color_depth,
                        "palette_bank": palette_bank,
                    },
                })
                material_records.append({
                    "id": f"{tile_asset_id}_material",
                    "albedo_asset_id": tile_asset_id,
                })

            cells = tilemap.get("cells")
            if not isinstance(cells, list) or len(cells) != width_tiles * height_tiles:
                raise CaptureManifestError(f"BG{bg} tilemap cell count is invalid")
            seen_cells: set[tuple[int, int]] = set()
            manifest_cells: list[dict[str, Any]] = []
            for cell in cells:
                if not isinstance(cell, dict):
                    raise CaptureManifestError(f"BG{bg} tilemap cell must be an object")
                cell_x, cell_y = cell.get("cell_x"), cell.get("cell_y")
                tile_number, palette_bank = cell.get("tile_number"), cell.get("palette_bank")
                hflip, vflip = cell.get("hflip"), cell.get("vflip")
                if (not isinstance(cell_x, int) or isinstance(cell_x, bool) or
                        not isinstance(cell_y, int) or isinstance(cell_y, bool) or
                        cell_x not in range(width_tiles) or cell_y not in range(height_tiles) or
                        (cell_x, cell_y) in seen_cells):
                    raise CaptureManifestError(f"BG{bg} tilemap cell coordinates are invalid or duplicated")
                if (not isinstance(tile_number, int) or isinstance(tile_number, bool) or
                        tile_number < 0 or tile_number > 1023 or
                        not isinstance(hflip, bool) or not isinstance(vflip, bool)):
                    raise CaptureManifestError(f"BG{bg} tilemap cell source metadata is invalid")
                if color_depth == "8bpp":
                    if palette_bank != 255:
                        raise CaptureManifestError(f"BG{bg} 8bpp tilemap cell must use palette marker 255")
                elif (not isinstance(palette_bank, int) or isinstance(palette_bank, bool) or
                      palette_bank not in range(16)):
                    raise CaptureManifestError(f"BG{bg} 4bpp tilemap cell palette is invalid")
                tile_asset_id = tile_asset_by_key.get((tile_number, palette_bank))
                declared_asset = cell.get("asset_id")
                if declared_asset != tile_asset_id:
                    raise CaptureManifestError(f"BG{bg} tilemap cell does not match exported source tile")
                seen_cells.add((cell_x, cell_y))
                manifest_cells.append({
                    "cell_x": cell_x,
                    "cell_y": cell_y,
                    "tile_number": tile_number,
                    "palette_bank": palette_bank,
                    "hflip": hflip,
                    "vflip": vflip,
                    "tile_asset_id": tile_asset_id,
                })
            bg_priority = tilemap.get("priority")
            if not isinstance(bg_priority, int) or isinstance(bg_priority, bool) or bg_priority not in range(4):
                raise CaptureManifestError(f"BG{bg} captured tilemap priority is invalid")
            tilemap_records.append({
                "id": f"bg{bg}_tilemap",
                "background_index": bg,
                "priority": bg_priority,
                "width_tiles": width_tiles,
                "height_tiles": height_tiles,
                "scroll": scroll,
                "char_base": tilemap.get("char_base"),
                "screen_base": tilemap.get("screen_base"),
                "color_depth": color_depth,
                "cells": manifest_cells,
            })

    sprite_files = rendered.get("obj_texture_files", [])
    if not isinstance(sprite_files, list):
        raise CaptureManifestError("obj_texture_files must be a list")
    seen_oam: set[int] = set()
    for sprite in sprite_files:
        if not isinstance(sprite, dict):
            raise CaptureManifestError("OBJ texture record must be an object")
        oam_index = sprite.get("oam_index")
        tile_number = sprite.get("tile_number")
        if (not isinstance(oam_index, int) or oam_index not in range(128) or
                oam_index in seen_oam or not isinstance(tile_number, int) or
                tile_number not in range(1024)):
            raise CaptureManifestError("OBJ texture OAM/tile metadata is invalid or duplicated")
        seen_oam.add(oam_index)
        texture_path = _safe_child_file(
            root, render_path.parent, sprite.get("file"), f"OBJ OAM{oam_index} texture"
        )
        width, height = sprite.get("width"), sprite.get("height")
        if (not isinstance(width, int) or isinstance(width, bool) or
                not isinstance(height, int) or isinstance(height, bool) or
                width < 1 or height < 1 or width > 64 or height > 64):
            raise CaptureManifestError(f"OBJ OAM{oam_index} dimensions are invalid")
        screen_x, screen_y = sprite.get("x"), sprite.get("y")
        if (not isinstance(screen_x, int) or isinstance(screen_x, bool) or
                not isinstance(screen_y, int) or isinstance(screen_y, bool) or
                screen_x < -256 or screen_x > 255 or screen_y < -96 or screen_y > 159):
            raise CaptureManifestError(f"OBJ OAM{oam_index} screen position is invalid")
        if sprite.get("color_depth") not in {"4bpp", "8bpp"}:
            raise CaptureManifestError(f"OBJ OAM{oam_index} color depth is invalid")
        _verify_png(texture_path, f"OBJ OAM{oam_index} texture", (width, height), "RGBA")
        asset_id = f"obj_oam_{oam_index:03d}_frame0"
        assets.append({
            "id": asset_id,
            "kind": "sprite_texture",
            "path": _repo_relative(root, texture_path),
            "sha256": sha256_file(texture_path),
            "source": {
                "kind": "gba_obj_capture",
                "capture_id": capture_id,
                "oam_indices": [oam_index],
                "tile_numbers": [tile_number],
                "screen_x": screen_x,
                "screen_y": screen_y,
                "width": width,
                "height": height,
                "color_depth": sprite.get("color_depth"),
                "palette_bank": sprite.get("palette_bank"),
                "priority": sprite.get("priority"),
                "hflip": sprite.get("hflip"),
                "vflip": sprite.get("vflip"),
            },
        })

    if not assets:
        raise CaptureManifestError("capture produced no supported BG or OBJ texture assets")

    result = {
        "format_version": 1,
        "game": GAME_TITLE,
        "rom": {"sha1": actual_rom_sha1, "region": "USA"},
        "captures": [capture_record],
        "assets": assets,
        "geometry": [],
        "materials": material_records,
        "tilemaps": tilemap_records,
        "scene": {
            "id": label,
            "capture_label": label,
            "display_mode": rendered["display_mode"],
            "native_resolution": [capture["screenshot"]["width"],
                                  capture["screenshot"]["height"]],
            "status": "source-assets-only; geometry and depth still require reconstruction",
        },
    }

    output_path = output_path if output_path.is_absolute() else root / output_path
    output_resolved = output_path.resolve()
    build_root = _build_root(root)
    if output_resolved == build_root or build_root not in output_resolved.parents:
        raise CaptureManifestError("scene manifest output must be under ignored build/")
    if output_resolved.exists():
        raise CaptureManifestError("scene manifest already exists; refusing to overwrite it")
    output_resolved.parent.mkdir(parents=True, exist_ok=True)
    temporary = output_resolved.with_name(f".{output_resolved.name}.tmp")
    try:
        temporary.write_text(
            json.dumps(result, indent=2, ensure_ascii=False) + "\n",
            encoding="utf-8",
        )
        temporary.replace(output_resolved)
        validate_manifest(output_resolved, root)
    except (OSError, ManifestError):
        if output_resolved.exists():
            output_resolved.unlink()
        raise
    finally:
        if temporary.exists():
            temporary.unlink()
    return result


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", required=True, type=Path,
                        help="Live GBA capture JSON under build/")
    parser.add_argument("--render", required=True, type=Path,
                        help="Matching .render.json from render_gba_ui_capture.py")
    parser.add_argument("--rom", required=True, type=Path,
                        help="User-owned local USA ROM; only SHA-1 is read")
    parser.add_argument("--out", required=True, type=Path,
                        help="New scene manifest path under build/")
    parser.add_argument("--root", type=Path, default=Path("."))
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        result = build_scene_manifest(
            args.capture, args.render, args.rom, args.out, args.root
        )
    except (CaptureManifestError, ManifestError, OSError, ValueError, KeyError) as exc:
        print(f"remaster capture registration failed: {exc}", file=sys.stderr)
        return 2
    print(f"Created scene manifest for {result['scene']['id']}")
    print(f"Registered {len(result['assets'])} original capture textures.")
    print("PASS: raw capture evidence and all registered textures passed provenance validation.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
