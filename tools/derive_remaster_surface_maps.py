#!/usr/bin/env python3
"""Derive pixel-art height/normal maps only from verified original game albedo."""
from __future__ import annotations

import argparse
import hashlib
import json
from array import array
import math
import re
import sys
from pathlib import Path
from typing import Any

from PIL import Image

# Also runnable as "python tools/<name>.py", as the documentation shows.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from tools.validate_remaster_asset_manifest import ManifestError, validate_manifest

GAME_TITLE = "Summon Night: Swordcraft Story 2"
ROM_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"
DIRECT_SOURCES = {"gba_obj_capture", "gba_bg_capture"}
ASSET_ID_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$")


class DerivationError(ValueError):
    """Raised when source provenance or image data is not safe to derive from."""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _safe_build_path(root: Path, relative: Any, label: str) -> Path:
    if not isinstance(relative, str) or not relative.strip():
        raise DerivationError(f"{label} path is missing")
    raw = Path(relative)
    if raw.is_absolute() or ".." in raw.parts or not raw.parts or raw.parts[0] != "build":
        raise DerivationError(f"{label} must be a repository-relative path under build/")
    root_resolved = root.resolve()
    build_root = (root_resolved / "build").resolve()
    resolved = (root_resolved / raw).resolve()
    if resolved != build_root and build_root not in resolved.parents:
        raise DerivationError(f"{label} resolves outside ignored build/")
    return resolved


def _safe_manifest_path(path: Path, root: Path) -> Path:
    resolved_root = root.resolve()
    resolved = path.resolve()
    build_root = (resolved_root / "build").resolve()
    if resolved != build_root and build_root not in resolved.parents:
        raise DerivationError("scene manifest must be stored under ignored build/")
    if not resolved.is_file():
        raise DerivationError("scene manifest does not exist")
    return resolved


def _srgb_luminance(pixel: tuple[int, int, int, int]) -> int:
    red, green, blue, alpha = pixel
    luminance = 0.2126 * red + 0.7152 * green + 0.0722 * blue
    return max(0, min(255, round(luminance * alpha / 255.0)))


def _sobel(height: list[int], width: int, image_height: int,
           x: int, y: int) -> tuple[float, float]:
    def at(px: int, py: int) -> int:
        px = min(width - 1, max(0, px))
        py = min(image_height - 1, max(0, py))
        return height[py * width + px]

    top_left, top, top_right = at(x - 1, y - 1), at(x, y - 1), at(x + 1, y - 1)
    middle_left, middle_right = at(x - 1, y), at(x + 1, y)
    bottom_left, bottom, bottom_right = at(x - 1, y + 1), at(x, y + 1), at(x + 1, y + 1)
    grad_x = (-top_left + top_right - 2 * middle_left + 2 * middle_right
              - bottom_left + bottom_right) / 8.0
    grad_y = (-top_left - 2 * top - top_right + bottom_left + 2 * bottom + bottom_right) / 8.0
    return grad_x, grad_y


def _alpha_silhouette_height(
    alpha_values: list[int], width: int, height: int, depth_pixels: float,
) -> list[int]:
    """Build a shallow bevel from the original alpha silhouette only.

    A two-pass  chamfer distance transform uses 3:4 axial/diagonal weights.
    The image border is treated as transparent, so fully opaque tiles still
    receive an edge profile. The original RGBA albedo is never modified.
    """
    infinity = 0x3FFFFFFF
    distances = array("I", (0 if alpha < 128 else infinity for alpha in alpha_values))

    # Seed the opaque side of the image boundary one texel from transparency.
    for y in range(height):
        for x in range(width):
            index = y * width + x
            if alpha_values[index] >= 128 and (
                x == 0 or y == 0 or x == width - 1 or y == height - 1
            ):
                distances[index] = 3

    # Forward pass: left, up, and the two upper diagonals.
    for y in range(height):
        row = y * width
        for x in range(width):
            index = row + x
            best = distances[index]
            if best == 0:
                continue
            if x > 0:
                best = min(best, distances[index - 1] + 3)
            if y > 0:
                best = min(best, distances[index - width] + 3)
                if x > 0:
                    best = min(best, distances[index - width - 1] + 4)
                if x + 1 < width:
                    best = min(best, distances[index - width + 1] + 4)
            distances[index] = best

    # Backward pass: right, down, and the two lower diagonals.
    for y in range(height - 1, -1, -1):
        row = y * width
        for x in range(width - 1, -1, -1):
            index = row + x
            best = distances[index]
            if best == 0:
                continue
            if x + 1 < width:
                best = min(best, distances[index + 1] + 3)
            if y + 1 < height:
                best = min(best, distances[index + width] + 3)
                if x > 0:
                    best = min(best, distances[index + width - 1] + 4)
                if x + 1 < width:
                    best = min(best, distances[index + width + 1] + 4)
            distances[index] = best

    scale = 255.0 / (3.0 * depth_pixels)
    return [
        0 if alpha < 128 else max(0, min(255, round(distance * scale)))
        for alpha, distance in zip(alpha_values, distances)
    ]


def derive_maps(
    source: Image.Image,
    normal_strength: float,
    height_source: str = "luminance",
    alpha_depth_pixels: float = 4.0,
) -> tuple[Image.Image, Image.Image]:
    if not math.isfinite(normal_strength) or normal_strength < 0.0 or normal_strength > 8.0:
        raise DerivationError("normal strength must be between 0 and 8")
    if height_source not in {"luminance", "alpha_silhouette"}:
        raise DerivationError("height source must be 'luminance' or 'alpha_silhouette'")
    if (
        not math.isfinite(alpha_depth_pixels)
        or alpha_depth_pixels < 1.0
        or alpha_depth_pixels > 64.0
    ):
        raise DerivationError("alpha depth must be between 1 and 64 pixels")
    rgba = source.convert("RGBA")
    width, height = rgba.size
    if width < 1 or height < 1 or width > 4096 or height > 4096 or width * height > 1024 * 1024:
        raise DerivationError("source texture dimensions exceed the 1024x1024-pixel working limit")

    get_flattened = getattr(rgba, "get_flattened_data", None)
    source_pixels = list(get_flattened() if get_flattened is not None else rgba.getdata())
    if height_source == "luminance":
        heights = [_srgb_luminance(pixel) for pixel in source_pixels]
    else:
        heights = _alpha_silhouette_height(
            [pixel[3] for pixel in source_pixels], width, height,
            alpha_depth_pixels,
        )
    height_image = Image.new("LA", (width, height))
    normal_image = Image.new("RGBA", (width, height))
    height_pixels: list[tuple[int, int]] = []
    normal_pixels: list[tuple[int, int, int, int]] = []

    for y in range(height):
        for x in range(width):
            index = y * width + x
            alpha = source_pixels[index][3]
            height_value = heights[index]
            height_pixels.append((height_value, alpha))
            if alpha == 0:
                normal_pixels.append((128, 128, 255, 0))
                continue
            grad_x, grad_y = _sobel(heights, width, height, x, y)
            # Tangent-space convention: red points toward decreasing U and
            # green points toward increasing V. The source albedo is untouched.
            nx = -(grad_x / 255.0) * normal_strength
            ny = (grad_y / 255.0) * normal_strength
            magnitude = math.sqrt(nx * nx + ny * ny + 1.0)
            nx, ny, nz = nx / magnitude, ny / magnitude, 1.0 / magnitude
            normal_pixels.append((
                max(0, min(255, round((nx * 0.5 + 0.5) * 255))),
                max(0, min(255, round((ny * 0.5 + 0.5) * 255))),
                max(0, min(255, round((nz * 0.5 + 0.5) * 255))),
                alpha,
            ))

    height_image.putdata(height_pixels)
    normal_image.putdata(normal_pixels)
    return height_image, normal_image


def generate_surface_maps(
    manifest_path: Path,
    repository_root: Path,
    parent_asset_id: str,
    output_dir: str | None = None,
    normal_strength: float = 1.6,
    material_id: str | None = None,
    height_source: str = "luminance",
    alpha_depth_pixels: float = 4.0,
) -> dict[str, Any]:
    if height_source not in {"luminance", "alpha_silhouette"}:
        raise DerivationError("height source must be 'luminance' or 'alpha_silhouette'")
    if (
        not math.isfinite(alpha_depth_pixels)
        or alpha_depth_pixels < 1.0
        or alpha_depth_pixels > 64.0
    ):
        raise DerivationError("alpha depth must be between 1 and 64 pixels")
    if not ASSET_ID_RE.fullmatch(parent_asset_id):
        raise DerivationError("parent asset id contains unsupported characters")
    if material_id is not None and not ASSET_ID_RE.fullmatch(material_id):
        raise DerivationError("material id contains unsupported characters")
    repository_root = repository_root.resolve()
    manifest_path = _safe_manifest_path(manifest_path, repository_root)

    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise DerivationError(f"cannot read scene manifest: {exc}") from exc
    if not isinstance(manifest, dict) or manifest.get("format_version") != 1:
        raise DerivationError("unsupported or invalid scene manifest")
    if manifest.get("game") != GAME_TITLE:
        raise DerivationError("scene manifest is not for Summon Night: Swordcraft Story 2")
    rom = manifest.get("rom")
    if not isinstance(rom, dict) or rom.get("sha1") != ROM_SHA1 or rom.get("region") != "USA":
        raise DerivationError("scene manifest ROM identity does not match the configured USA game")

    try:
        validate_manifest(manifest_path, repository_root)
    except ManifestError as exc:
        raise DerivationError(f"scene asset provenance validation failed: {exc}") from exc

    captures = manifest["captures"]
    capture_by_id = {item["id"]: item for item in captures}
    assets = manifest["assets"]
    asset_by_id = {item["id"]: item for item in assets}
    parent = asset_by_id.get(parent_asset_id)
    if parent is None:
        raise DerivationError(f"original albedo asset {parent_asset_id!r} was not found")
    if parent.get("kind") != "albedo":
        raise DerivationError("surface-map generation requires a source asset of kind 'albedo'")
    source = parent.get("source")
    if not isinstance(source, dict) or source.get("kind") not in DIRECT_SOURCES:
        raise DerivationError("albedo must originate directly from an original GBA BG/OBJ capture")
    capture_id = source.get("capture_id")
    capture = capture_by_id.get(capture_id)
    if capture is None:
        raise DerivationError("albedo references a capture that is absent from the manifest")

    capture_path = _safe_build_path(repository_root, capture.get("path"), "original capture")
    if sha256_file(capture_path) != capture.get("sha256"):
        raise DerivationError("original capture SHA-256 does not match the manifest")
    source_path = _safe_build_path(repository_root, parent.get("path"), "original albedo")
    source_hash = sha256_file(source_path)
    if source_hash != parent.get("sha256"):
        raise DerivationError("original albedo SHA-256 does not match the manifest")
    if source_path.suffix.lower() != ".png":
        raise DerivationError("source albedo must be a PNG texture")

    height_id = f"{parent_asset_id}_height_v1"
    normal_id = f"{parent_asset_id}_normal_v1"
    existing_ids = set(asset_by_id)
    if height_id in existing_ids or normal_id in existing_ids:
        raise DerivationError("derived asset ids already exist; use a new parent asset id or clean build output")

    materials = manifest.get("materials", [])
    if not isinstance(materials, list):
        raise DerivationError("scene manifest materials must be a list")
    matching = [
        item for item in materials
        if isinstance(item, dict) and item.get("albedo_asset_id") == parent_asset_id
        and (material_id is None or item.get("id") == material_id)
    ]
    if material_id is not None and len(matching) != 1:
        raise DerivationError(f"expected exactly one material {material_id!r} using {parent_asset_id!r}")

    output_relative = output_dir or f"build/remaster-derived/{parent_asset_id}"
    output_root = _safe_build_path(repository_root, output_relative, "derived output directory")
    output_root.mkdir(parents=True, exist_ok=True)
    relative_output = output_root.relative_to(repository_root).as_posix()
    height_name = f"{parent_asset_id}.height.png"
    normal_name = f"{parent_asset_id}.normal.png"
    height_path = output_root / height_name
    normal_path = output_root / normal_name
    if height_path.resolve() == source_path.resolve() or normal_path.resolve() == source_path.resolve():
        raise DerivationError("derived output cannot overwrite the original albedo")
    if height_path.exists() or normal_path.exists():
        raise DerivationError("derived output already exists; remove the stale build output before regenerating")

    try:
        with Image.open(source_path) as opened:
            opened.load()
            height_map, normal_map = derive_maps(
                opened, normal_strength, height_source, alpha_depth_pixels
            )
    except OSError as exc:
        raise DerivationError(f"cannot decode original albedo PNG: {exc}") from exc

    height_temp = output_root / f".{height_name}.tmp"
    normal_temp = output_root / f".{normal_name}.tmp"
    manifest_temp = manifest_path.with_name(f".{manifest_path.name}.tmp")
    try:
        height_map.save(height_temp, format="PNG", optimize=False)
        normal_map.save(normal_temp, format="PNG", optimize=False)
        height_hash = sha256_file(height_temp)
        normal_hash = sha256_file(normal_temp)
        base = Path(relative_output)
        height_relative = (base / height_name).as_posix()
        normal_relative = (base / normal_name).as_posix()

        height_method = (
            "original_albedo_luminance_sobel_v1"
            if height_source == "luminance"
            else (
                "original_albedo_alpha_silhouette_chamfer_v1; "
                f"alpha_depth_pixels={alpha_depth_pixels:.6g}"
            )
        )
        method = (
            f"{height_method}; "
            f"normal_strength={normal_strength:.6g}; "
            "normal_encoding=tangent_rgb_0_255; "
            f"source_sha256={source_hash}"
        )
        additions = [
            {
                "id": height_id, "kind": "height_map",
                "path": height_relative, "sha256": height_hash,
                "source": {
                    "kind": "derived_from_original", "capture_id": capture_id,
                    "parent_asset_ids": [parent_asset_id], "method": method,
                },
            },
            {
                "id": normal_id, "kind": "normal_map",
                "path": normal_relative, "sha256": normal_hash,
                "source": {
                    "kind": "derived_from_original", "capture_id": capture_id,
                    "parent_asset_ids": [parent_asset_id], "method": method,
                },
            },
        ]
        manifest["assets"].extend(additions)
        for material in matching:
            material["height_map_asset_id"] = height_id
            material["normal_map_asset_id"] = normal_id

        manifest_temp.write_text(
            json.dumps(manifest, indent=2, ensure_ascii=False) + "\n",
            encoding="utf-8",
        )
        height_temp.replace(height_path)
        normal_temp.replace(normal_path)
        manifest_temp.replace(manifest_path)
    finally:
        for temporary in (height_temp, normal_temp, manifest_temp):
            if temporary.exists():
                temporary.unlink()

    return {
        "source_asset_id": parent_asset_id,
        "source_sha256": source_hash,
        "height_asset_id": height_id,
        "height_path": height_relative,
        "height_sha256": height_hash,
        "normal_asset_id": normal_id,
        "normal_path": normal_relative,
        "normal_sha256": normal_hash,
        "capture_id": capture_id,
        "material_count_updated": len(matching),
        "normal_strength": normal_strength,
        "height_source": height_source,
        "alpha_depth_pixels": alpha_depth_pixels,
    }


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("manifest", type=Path, help="Existing scene asset manifest under build/")
    parser.add_argument("--root", type=Path, default=Path("."))
    parser.add_argument("--source-asset", required=True, help="Manifest id of the original albedo")
    parser.add_argument("--output-dir", help="Derived output directory under build/")
    parser.add_argument("--normal-strength", type=float, default=1.6)
    parser.add_argument("--material-id", help="Update one material linked to this albedo")
    parser.add_argument(
        "--height-source", choices=("luminance", "alpha_silhouette"),
        default="luminance",
        help="Height source: original pixel luminance or the alpha silhouette (default: luminance)",
    )
    parser.add_argument(
        "--alpha-depth-pixels", type=float, default=4.0,
        help="Silhouette bevel depth in source texels, 1-64 (default: 4)",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        result = generate_surface_maps(
            args.manifest, args.root, args.source_asset, args.output_dir,
            args.normal_strength, args.material_id,
            args.height_source, args.alpha_depth_pixels,
        )
    except (DerivationError, OSError, ValueError) as exc:
        print(f"surface-map derivation failed: {exc}", file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    print(
        "PASS: maps derived only from the verified original Summon Night albedo "
        f"(height source: {result['height_source']})."
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
