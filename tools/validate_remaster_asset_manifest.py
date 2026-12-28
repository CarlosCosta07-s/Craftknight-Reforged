#!/usr/bin/env python3
"""Validate provenance for Experimental Remaster Mode scene assets.

All referenced binary art stays in ignored build/ folders. The repository
contains this validator and metadata, never extracted copyrighted game art.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Any

GAME_TITLE = "Summon Night: Swordcraft Story 2"
ROM_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"
ALLOWED_KINDS = {
    "albedo", "sprite_texture", "ui_texture", "tile_texture", "normal_map",
    "height_map", "emissive_mask", "occlusion_mask", "surface_mask",
}
DIRECT_SOURCES = {"gba_obj_capture", "gba_bg_capture"}
DERIVED_SOURCE = "derived_from_original"
HEX_SHA256 = re.compile(r"^[0-9a-f]{64}$")


class ManifestError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise ManifestError(message)


def _reject_remote_values(value: Any, label: str = "manifest") -> None:
    if isinstance(value, dict):
        for key, item in value.items():
            _reject_remote_values(item, f"{label}.{key}")
    elif isinstance(value, list):
        for index, item in enumerate(value):
            _reject_remote_values(item, f"{label}[{index}]")
    elif isinstance(value, str):
        lowered = value.strip().lower()
        _require(
            not lowered.startswith(("http://", "https://", "ftp://", "data:")),
            f"{label} contains a remote/external resource URL",
        )


def _safe_build_file(root: Path, relative: Any, label: str) -> Path:
    _require(isinstance(relative, str) and relative.strip(), f"{label} path is missing")
    raw = Path(relative)
    _require(not raw.is_absolute(), f"{label} path must be relative to the repository")
    _require(".." not in raw.parts, f"{label} path cannot traverse outside the repository")
    _require(raw.parts and raw.parts[0] == "build",
             f"{label} must be stored under ignored build/")
    resolved_root = root.resolve()
    build_root = (resolved_root / "build").resolve()
    resolved = (resolved_root / raw).resolve()
    _require(
        resolved == build_root or build_root in resolved.parents,
        f"{label} resolves outside ignored build/",
    )
    _require(resolved.is_file(), f"{label} file does not exist: {relative}")
    return resolved


def _verify_file(root: Path, relative: Any, expected_sha256: Any, label: str) -> Path:
    path = _safe_build_file(root, relative, label)
    _require(
        isinstance(expected_sha256, str) and HEX_SHA256.fullmatch(expected_sha256),
        f"{label} must declare a lowercase SHA-256 digest",
    )
    actual = hashlib.sha256(path.read_bytes()).hexdigest()
    _require(actual == expected_sha256, f"{label} SHA-256 does not match its file")
    return path


def validate_manifest(manifest_path: Path, root: Path) -> list[str]:
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ManifestError(f"cannot read manifest: {exc}") from exc

    _require(isinstance(manifest, dict), "manifest root must be a JSON object")
    _reject_remote_values(manifest)
    _require(manifest.get("format_version") == 1, "unsupported format_version")
    _require(manifest.get("game") == GAME_TITLE, "manifest is not for the target game")

    rom = manifest.get("rom")
    _require(isinstance(rom, dict), "rom identity is required")
    _require(rom.get("sha1") == ROM_SHA1, "ROM SHA-1 does not match the configured game")
    _require(rom.get("region") == "USA", "unexpected ROM region")

    captures = manifest.get("captures")
    _require(isinstance(captures, list) and captures,
             "at least one original-game capture is required")
    capture_ids: set[str] = set()
    for index, capture in enumerate(captures):
        _require(isinstance(capture, dict), f"captures[{index}] must be an object")
        capture_id = capture.get("id")
        _require(isinstance(capture_id, str) and capture_id and capture_id not in capture_ids,
                 f"captures[{index}] has a missing or duplicate id")
        capture_ids.add(capture_id)
        _verify_file(root, capture.get("path"), capture.get("sha256"),
                     f"capture {capture_id}")
        evidence = capture.get("evidence_files")
        _require(isinstance(evidence, list) and evidence,
                 f"capture {capture_id} must hash its screenshot and raw GBA regions")
        evidence_roles: set[str] = set()
        evidence_paths: set[str] = set()
        for evidence_index, item in enumerate(evidence):
            _require(isinstance(item, dict),
                     f"capture {capture_id} evidence[{evidence_index}] must be an object")
            role = item.get("role")
            _require(isinstance(role, str) and role and role not in evidence_roles,
                     f"capture {capture_id} has missing or duplicate evidence roles")
            evidence_roles.add(role)
            evidence_path = item.get("path")
            _require(isinstance(evidence_path, str) and evidence_path not in evidence_paths,
                     f"capture {capture_id} has missing or duplicate evidence paths")
            evidence_paths.add(evidence_path)
            _verify_file(root, evidence_path, item.get("sha256"),
                         f"capture {capture_id} evidence {role}")
        required_evidence = {"screenshot", "vram", "palette", "oam", "io"}
        _require(required_evidence.issubset(evidence_roles),
                 f"capture {capture_id} is missing required screenshot/VRAM/palette/OAM/IO hashes")

    assets = manifest.get("assets")
    _require(isinstance(assets, list) and assets,
             "at least one original or original-derived asset is required")
    asset_by_id: dict[str, dict[str, Any]] = {}
    for index, asset in enumerate(assets):
        _require(isinstance(asset, dict), f"assets[{index}] must be an object")
        asset_id = asset.get("id")
        _require(isinstance(asset_id, str) and asset_id and asset_id not in asset_by_id,
                 f"assets[{index}] has a missing or duplicate id")
        kind = asset.get("kind")
        _require(kind in ALLOWED_KINDS, f"asset {asset_id} has an unsupported kind")
        _verify_file(root, asset.get("path"), asset.get("sha256"), f"asset {asset_id}")
        source = asset.get("source")
        _require(isinstance(source, dict), f"asset {asset_id} needs source provenance")
        source_kind = source.get("kind")
        if source_kind in DIRECT_SOURCES:
            capture_id = source.get("capture_id")
            _require(capture_id in capture_ids,
                     f"asset {asset_id} references an unknown original capture")
            if source_kind == "gba_obj_capture":
                _require(isinstance(source.get("oam_indices"), list) and source["oam_indices"] and
                         all(isinstance(value, int) and not isinstance(value, bool) and
                             0 <= value < 128 for value in source["oam_indices"]),
                         f"sprite asset {asset_id} must identify valid OAM indices")
                _require(isinstance(source.get("tile_numbers"), list) and source["tile_numbers"] and
                         all(isinstance(value, int) and not isinstance(value, bool) and
                             0 <= value <= 1023 for value in source["tile_numbers"]),
                         f"sprite asset {asset_id} must identify valid source tile numbers")
                _require(kind in {"sprite_texture", "ui_texture"},
                         f"asset {asset_id} cannot use OBJ provenance for kind {kind}")
                if kind == "sprite_texture":
                    screen_x, screen_y = source.get("screen_x"), source.get("screen_y")
                    width, height = source.get("width"), source.get("height")
                    _require(isinstance(screen_x, int) and not isinstance(screen_x, bool) and
                             -256 <= screen_x <= 255 and
                             isinstance(screen_y, int) and not isinstance(screen_y, bool) and
                             -96 <= screen_y <= 159,
                             f"sprite asset {asset_id} must preserve valid captured OAM screen coordinates")
                    _require(isinstance(width, int) and not isinstance(width, bool) and
                             isinstance(height, int) and not isinstance(height, bool) and
                             1 <= width <= 64 and 1 <= height <= 64,
                             f"sprite asset {asset_id} must preserve its original OAM dimensions")
            else:
                _require(isinstance(source.get("background_index"), int) and
                         not isinstance(source.get("background_index"), bool) and
                         0 <= source["background_index"] <= 3,
                         f"BG asset {asset_id} must identify BG0-BG3")
                _require(isinstance(source.get("tile_numbers"), list) and source["tile_numbers"] and
                         all(isinstance(value, int) and not isinstance(value, bool) and
                             0 <= value <= 1023 for value in source["tile_numbers"]),
                         f"BG asset {asset_id} must identify valid source tile numbers")
                _require(kind in {"albedo", "ui_texture", "tile_texture"},
                         f"asset {asset_id} cannot use BG provenance for kind {kind}")
                if kind == "tile_texture":
                    depth = source.get("color_depth")
                    bank = source.get("palette_bank")
                    _require(len(source["tile_numbers"]) == 1 and depth in {"4bpp", "8bpp"},
                             f"BG tile texture {asset_id} must identify one tile and its color depth")
                    _require(
                        (depth == "4bpp" and isinstance(bank, int) and
                         not isinstance(bank, bool) and 0 <= bank <= 15) or
                        (depth == "8bpp" and bank == 255),
                        f"BG tile texture {asset_id} has an invalid palette bank",
                    )
            asset_by_id[asset_id] = asset
        elif source_kind == DERIVED_SOURCE:
            parents = source.get("parent_asset_ids")
            _require(isinstance(parents, list) and parents and
                     all(isinstance(parent, str) and parent for parent in parents),
                     f"derived asset {asset_id} must identify original parent assets")
            _require(isinstance(source.get("method"), str) and source["method"].strip(),
                     f"derived asset {asset_id} must describe its derivation method")
            _require(isinstance(source.get("capture_id"), str) and
                     source["capture_id"] in capture_ids,
                     f"derived asset {asset_id} must reference the original capture used")
            _require(kind in {"normal_map", "height_map", "emissive_mask",
                              "occlusion_mask", "surface_mask", "albedo"},
                     f"asset {asset_id} cannot use derived provenance for this kind")
            asset_by_id[asset_id] = asset
        else:
            raise ManifestError(
                f"asset {asset_id} has forbidden source kind {source_kind!r}; "
                "only original GBA captures or derivatives of original assets are allowed"
            )

    for asset_id, asset in asset_by_id.items():
        source = asset["source"]
        if source["kind"] == DERIVED_SOURCE:
            for parent in source["parent_asset_ids"]:
                _require(parent in asset_by_id,
                         f"derived asset {asset_id} references unknown parent {parent}")
                parent_source = asset_by_id[parent]["source"]["kind"]
                _require(parent_source in DIRECT_SOURCES or parent_source == DERIVED_SOURCE,
                         f"derived asset {asset_id} has an invalid parent {parent}")

    # Resolve the derivation graph and reject cycles or chains with no original root.
    visiting: set[str] = set()
    resolved: set[str] = set()

    def visit(asset_id: str) -> None:
        if asset_id in resolved:
            return
        _require(asset_id not in visiting, f"derived asset cycle includes {asset_id}")
        visiting.add(asset_id)
        source = asset_by_id[asset_id]["source"]
        if source["kind"] == DERIVED_SOURCE:
            for parent in source["parent_asset_ids"]:
                visit(parent)
        visiting.remove(asset_id)
        resolved.add(asset_id)

    for asset_id in asset_by_id:
        visit(asset_id)

    geometry = manifest.get("geometry", [])
    _require(isinstance(geometry, list), "geometry must be a list")
    geometry_ids: set[str] = set()
    for index, item in enumerate(geometry):
        _require(isinstance(item, dict), f"geometry[{index}] must be an object")
        geometry_id = item.get("id")
        _require(isinstance(geometry_id, str) and geometry_id and geometry_id not in geometry_ids,
                 f"geometry[{index}] has a missing or duplicate id")
        geometry_ids.add(geometry_id)
        _verify_file(root, item.get("path"), item.get("sha256"),
                     f"geometry {geometry_id}")
        source = item.get("source")
        _require(isinstance(source, dict) and
                 source.get("kind") == "reconstructed_from_original",
                 f"geometry {geometry_id} must be reconstructed from original game data")
        _require(source.get("capture_id") in capture_ids,
                 f"geometry {geometry_id} must reference a verified original capture")
        parents = source.get("parent_asset_ids")
        _require(isinstance(parents, list) and parents and
                 all(parent in asset_by_id for parent in parents),
                 f"geometry {geometry_id} must reference original/derived source assets")
        material_ids = item.get("material_asset_ids")
        _require(isinstance(material_ids, list) and material_ids,
                 f"geometry {geometry_id} must use material assets from the game")
        for material_id in material_ids:
            _require(material_id in asset_by_id,
                     f"geometry {geometry_id} references unknown material {material_id}")

    tilemaps = manifest.get("tilemaps", [])
    _require(isinstance(tilemaps, list), "tilemaps must be a list")
    tilemap_ids: set[str] = set()
    used_tile_assets: set[str] = set()
    for index, tilemap in enumerate(tilemaps):
        _require(isinstance(tilemap, dict), f"tilemaps[{index}] must be an object")
        tilemap_id = tilemap.get("id")
        _require(isinstance(tilemap_id, str) and tilemap_id and tilemap_id not in tilemap_ids,
                 f"tilemaps[{index}] has a missing or duplicate id")
        tilemap_ids.add(tilemap_id)
        bg_index = tilemap.get("background_index")
        _require(isinstance(bg_index, int) and not isinstance(bg_index, bool) and
                 0 <= bg_index <= 3,
                 f"tilemap {tilemap_id} has an invalid BG index")
        width_tiles, height_tiles = tilemap.get("width_tiles"), tilemap.get("height_tiles")
        _require(isinstance(width_tiles, int) and not isinstance(width_tiles, bool) and
                 isinstance(height_tiles, int) and not isinstance(height_tiles, bool) and
                 1 <= width_tiles <= 64 and 1 <= height_tiles <= 64 and
                 width_tiles * height_tiles <= 4096,
                 f"tilemap {tilemap_id} dimensions are invalid")
        scroll = tilemap.get("scroll")
        _require(isinstance(scroll, list) and len(scroll) == 2 and
                 all(isinstance(value, int) and not isinstance(value, bool) and
                     0 <= value <= 511 for value in scroll),
                 f"tilemap {tilemap_id} scroll is invalid")
        priority = tilemap.get("priority")
        _require(isinstance(priority, int) and not isinstance(priority, bool) and
                 priority in range(4),
                 f"tilemap {tilemap_id} GBA priority is invalid")
        depth = tilemap.get("color_depth")
        _require(depth in {"4bpp", "8bpp"}, f"tilemap {tilemap_id} color depth is invalid")
        cells = tilemap.get("cells")
        _require(isinstance(cells, list) and len(cells) == width_tiles * height_tiles,
                 f"tilemap {tilemap_id} cell count is invalid")
        cell_positions: set[tuple[int, int]] = set()
        for cell_index, cell in enumerate(cells):
            _require(isinstance(cell, dict),
                     f"tilemap {tilemap_id} cell {cell_index} must be an object")
            x, y = cell.get("cell_x"), cell.get("cell_y")
            tile_number, bank = cell.get("tile_number"), cell.get("palette_bank")
            _require(isinstance(x, int) and not isinstance(x, bool) and
                     isinstance(y, int) and not isinstance(y, bool) and
                     0 <= x < width_tiles and 0 <= y < height_tiles and
                     (x, y) not in cell_positions,
                     f"tilemap {tilemap_id} has invalid or duplicate cell coordinates")
            cell_positions.add((x, y))
            _require(isinstance(tile_number, int) and not isinstance(tile_number, bool) and
                     0 <= tile_number <= 1023 and
                     isinstance(cell.get("hflip"), bool) and
                     isinstance(cell.get("vflip"), bool),
                     f"tilemap {tilemap_id} cell source metadata is invalid")
            if depth == "8bpp":
                _require(bank == 255,
                         f"tilemap {tilemap_id} 8bpp cell must use palette marker 255")
            else:
                _require(isinstance(bank, int) and not isinstance(bank, bool) and
                         0 <= bank <= 15,
                         f"tilemap {tilemap_id} 4bpp cell palette is invalid")
            tile_asset_id = cell.get("tile_asset_id")
            if tile_asset_id is not None:
                _require(tile_asset_id in asset_by_id and
                         asset_by_id[tile_asset_id]["kind"] == "tile_texture",
                         f"tilemap {tilemap_id} references an unknown tile texture")
                tile_source = asset_by_id[tile_asset_id]["source"]
                _require(tile_source["kind"] == "gba_bg_capture" and
                         tile_source.get("background_index") == bg_index and
                         tile_source.get("tile_numbers") == [tile_number] and
                         tile_source.get("color_depth") == depth and
                         tile_source.get("palette_bank") == bank,
                         f"tilemap {tilemap_id} cell does not match its original tile asset")
                used_tile_assets.add(tile_asset_id)
    all_tile_assets = {
        asset_id for asset_id, asset in asset_by_id.items()
        if asset["kind"] == "tile_texture"
    }
    _require(all_tile_assets == used_tile_assets,
             "every original BG tile texture must be referenced by a captured tilemap")

    materials = manifest.get("materials", [])
    _require(isinstance(materials, list), "materials must be a list")
    material_ids: set[str] = set()
    for index, material in enumerate(materials):
        _require(isinstance(material, dict), f"materials[{index}] must be an object")
        material_id = material.get("id")
        _require(isinstance(material_id, str) and material_id and material_id not in material_ids,
                 f"materials[{index}] has a missing or duplicate id")
        material_ids.add(material_id)
        albedo_id = material.get("albedo_asset_id")
        _require(albedo_id in asset_by_id and
                 asset_by_id[albedo_id]["kind"] in {"albedo", "sprite_texture", "ui_texture", "tile_texture"},
                 f"material {material_id} needs albedo from original game art")
        for field, expected_kind in (
            ("normal_map_asset_id", "normal_map"),
            ("height_map_asset_id", "height_map"),
            ("emissive_mask_asset_id", "emissive_mask"),
            ("occlusion_mask_asset_id", "occlusion_mask"),
            ("surface_mask_asset_id", "surface_mask"),
        ):
            value = material.get(field)
            if value is not None:
                _require(value in asset_by_id and asset_by_id[value]["kind"] == expected_kind,
                         f"material {material_id} references invalid {expected_kind}")

    return [
        f"captures: {len(capture_ids)}",
        f"assets: {len(asset_by_id)} (all original or derived from original)",
        f"geometry: {len(geometry_ids)} (all reconstructed from original)",
        f"materials: {len(material_ids)}",
        f"tilemaps: {len(tilemap_ids)}",
    ]


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path, help="Scene asset manifest JSON")
    parser.add_argument("--root", type=Path, default=Path("."),
                        help="Repository root; all referenced art must live below build/")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        report = validate_manifest(args.manifest, args.root)
    except ManifestError as exc:
        print(f"remaster asset validation failed: {exc}", file=sys.stderr)
        return 2
    for item in report:
        print(item)
    print("PASS: no external art sources; all scene art traces to the original game.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
