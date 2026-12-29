#!/usr/bin/env python3
"""Validate captured GBA samples and build conservative per-OAM sprite tracks.

Tracks describe hardware OAM-slot continuity across consecutive snapshots.
They are not guesses about semantic characters or limbs: OAM slots can be
reused, and one character may occupy multiple slots. Tile numbers and palette
metadata are retained per observation because they may change during animation.
All inputs and outputs must remain beneath the repository's ignored build/.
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

from tools.render_gba_ui_capture import render_capture


HASH_RE = re.compile(r"^[0-9a-f]{64}$")
REQUIRED_REGIONS = ("vram", "palette", "oam", "io")
SPRITE_FIELDS = (
    "oam_index", "x", "y", "width", "height", "priority", "tile_number",
    "color_depth", "palette_bank", "object_mode", "hflip", "vflip",
    "visible_pixels", "screen_foot_anchor", "catalog_supported",
)


class AnimationAnalysisError(ValueError):
    """Raised when captured animation evidence is incomplete or inconsistent."""


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def repository_root() -> Path:
    return Path(__file__).resolve().parents[1]


def build_root_for(root: Path) -> Path:
    return (root.resolve() / "build").resolve()


def safe_build_file(root: Path, path: Path, label: str) -> Path:
    resolved_root = root.resolve()
    build_root = build_root_for(resolved_root)
    candidate = path if path.is_absolute() else resolved_root / path
    resolved = candidate.resolve()
    if resolved == build_root or build_root not in resolved.parents:
        raise AnimationAnalysisError(f"{label} must resolve inside ignored build/")
    if not resolved.is_file():
        raise AnimationAnalysisError(f"{label} does not exist: {path}")
    return resolved


def safe_relative_file(parent: Path, filename: Any, label: str) -> Path:
    if not isinstance(filename, str) or not filename or filename in (".", ".."):
        raise AnimationAnalysisError(f"{label} filename is missing or invalid")
    relative = Path(filename)
    if relative.is_absolute() or ".." in relative.parts:
        raise AnimationAnalysisError(f"{label} filename cannot be absolute or traverse directories")
    path = (parent / relative).resolve()
    resolved_parent = parent.resolve()
    if path != resolved_parent and resolved_parent not in path.parents:
        raise AnimationAnalysisError(f"{label} resolves outside its frame directory")
    if not path.is_file():
        raise AnimationAnalysisError(f"{label} does not exist: {filename}")
    return path


def read_json(path: Path, label: str) -> dict[str, Any]:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise AnimationAnalysisError(f"cannot read {label}: {exc}") from exc
    if not isinstance(data, dict):
        raise AnimationAnalysisError(f"{label} root must be a JSON object")
    return data


def require_hash(value: Any, label: str) -> str:
    if not isinstance(value, str) or not HASH_RE.fullmatch(value):
        raise AnimationAnalysisError(f"{label} must be a lowercase SHA-256 hash")
    return value


def verify_hash(path: Path, expected: Any, label: str) -> str:
    expected_hash = require_hash(expected, f"{label} SHA-256")
    actual = sha256_file(path)
    if actual != expected_hash:
        raise AnimationAnalysisError(f"{label} SHA-256 does not match the sequence index")
    return actual


def require_int(value: Any, minimum: int, maximum: int, label: str) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or not minimum <= value <= maximum:
        raise AnimationAnalysisError(f"{label} must be an integer from {minimum} to {maximum}")
    return value


def verify_sequence_frame(
    root: Path,
    sequence_dir: Path,
    frame: Any,
    expected_index: int,
    sequence_label: str,
    include_ewram: bool,
) -> tuple[dict[str, Any], Path, Path]:
    if not isinstance(frame, dict):
        raise AnimationAnalysisError(f"sequence frame {expected_index} must be an object")
    index = require_int(frame.get("index"), 0, 119, f"frame {expected_index} index")
    if index != expected_index:
        raise AnimationAnalysisError("sequence frame indices must be contiguous and ordered")
    expected_label = f"{sequence_label}-{index:04d}"
    if frame.get("label") != expected_label:
        raise AnimationAnalysisError(f"frame {index} label does not match its ordered index")

    capture_path = safe_relative_file(sequence_dir, frame.get("capture_manifest"), f"frame {index} capture manifest")
    if capture_path.name != f"{expected_label}.json":
        raise AnimationAnalysisError(f"frame {index} capture manifest filename is inconsistent")
    verify_hash(capture_path, frame.get("capture_manifest_sha256"), f"frame {index} capture manifest")
    capture = read_json(capture_path, f"frame {index} capture manifest")
    if capture.get("format_version") != 1 or capture.get("label") != expected_label:
        raise AnimationAnalysisError(f"frame {index} capture manifest identity is inconsistent")

    screenshot_meta = capture.get("screenshot")
    if not isinstance(screenshot_meta, dict):
        raise AnimationAnalysisError(f"frame {index} capture has no screenshot metadata")
    screenshot_path = safe_relative_file(sequence_dir, frame.get("screenshot"), f"frame {index} screenshot")
    if screenshot_path.name != screenshot_meta.get("file") or screenshot_path.name != f"{expected_label}.png":
        raise AnimationAnalysisError(f"frame {index} screenshot filename is inconsistent")
    verify_hash(screenshot_path, frame.get("screenshot_sha256"), f"frame {index} screenshot")
    width = require_int(screenshot_meta.get("width"), 1, 8192, f"frame {index} screenshot width")
    height = require_int(screenshot_meta.get("height"), 1, 8192, f"frame {index} screenshot height")
    if (frame.get("width"), frame.get("height")) != (width, height):
        raise AnimationAnalysisError(f"frame {index} screenshot dimensions disagree with the sequence index")
    try:
        with Image.open(screenshot_path) as image:
            image.verify()
        with Image.open(screenshot_path) as image:
            if image.mode != "RGB" or image.size != (width, height):
                raise AnimationAnalysisError(f"frame {index} screenshot must be RGB at the recorded dimensions")
    except OSError as exc:
        raise AnimationAnalysisError(f"frame {index} screenshot is not a readable PNG: {exc}") from exc

    capture_regions = capture.get("regions")
    indexed_regions = frame.get("raw_regions")
    if not isinstance(capture_regions, dict) or not isinstance(indexed_regions, list):
        raise AnimationAnalysisError(f"frame {index} has no indexed raw memory regions")
    region_by_name: dict[str, dict[str, Any]] = {}
    for item in indexed_regions:
        if not isinstance(item, dict) or not isinstance(item.get("name"), str):
            raise AnimationAnalysisError(f"frame {index} contains invalid raw-region metadata")
        name = item["name"]
        if name in region_by_name:
            raise AnimationAnalysisError(f"frame {index} duplicates raw region {name}")
        region_by_name[name] = item
    required = REQUIRED_REGIONS + (("ewram",) if include_ewram else ())
    for name in required:
        if name not in region_by_name or name not in capture_regions:
            raise AnimationAnalysisError(f"frame {index} is missing raw {name} evidence")
    for name, indexed in region_by_name.items():
        metadata = capture_regions.get(name)
        if not isinstance(metadata, dict) or metadata.get("file") != indexed.get("file"):
            raise AnimationAnalysisError(f"frame {index} raw {name} metadata does not match the capture")
        region_path = safe_relative_file(sequence_dir, indexed.get("file"), f"frame {index} raw {name} dump")
        expected_bytes = require_int(indexed.get("bytes"), 0, 10_000_000, f"frame {index} raw {name} byte count")
        if metadata.get("bytes") != expected_bytes or region_path.stat().st_size != expected_bytes:
            raise AnimationAnalysisError(f"frame {index} raw {name} byte count is inconsistent")
        verify_hash(region_path, indexed.get("sha256"), f"frame {index} raw {name} dump")
    return capture, capture_path, screenshot_path


def validate_sprite(sprite: Any, frame_index: int) -> dict[str, Any]:
    if not isinstance(sprite, dict):
        raise AnimationAnalysisError(f"frame {frame_index} contains a malformed sprite record")
    result = dict(sprite)
    result["oam_index"] = require_int(sprite.get("oam_index"), 0, 127, "sprite OAM index")
    result["x"] = require_int(sprite.get("x"), -512, 511, "sprite screen X")
    result["y"] = require_int(sprite.get("y"), -256, 255, "sprite screen Y")
    result["width"] = require_int(sprite.get("width"), 1, 64, "sprite width")
    result["height"] = require_int(sprite.get("height"), 1, 64, "sprite height")
    result["priority"] = require_int(sprite.get("priority"), 0, 3, "sprite priority")
    result["tile_number"] = require_int(sprite.get("tile_number"), 0, 1023, "sprite tile number")
    if sprite.get("color_depth") not in ("4bpp", "8bpp"):
        raise AnimationAnalysisError(f"frame {frame_index} sprite has invalid color depth")
    bank = sprite.get("palette_bank")
    if sprite["color_depth"] == "4bpp":
        result["palette_bank"] = require_int(bank, 0, 15, "sprite palette bank")
    elif bank is not None:
        raise AnimationAnalysisError(f"frame {frame_index} 8bpp sprite must not have an OBJ palette bank")
    result["object_mode"] = require_int(sprite.get("object_mode"), 0, 1, "sprite object mode")
    if not isinstance(sprite.get("hflip"), bool) or not isinstance(sprite.get("vflip"), bool):
        raise AnimationAnalysisError(f"frame {frame_index} sprite flip flags must be booleans")
    result["visible_pixels"] = require_int(sprite.get("visible_pixels"), 1, 4096, "sprite visible pixel count")
    if result["visible_pixels"] > result["width"] * result["height"]:
        raise AnimationAnalysisError(f"frame {frame_index} sprite visible pixel count exceeds its dimensions")
    anchor = sprite.get("screen_foot_anchor")
    if (not isinstance(anchor, list) or len(anchor) != 2
            or any(isinstance(value, bool) or not isinstance(value, (int, float)) for value in anchor)):
        raise AnimationAnalysisError(f"frame {frame_index} sprite has an invalid foot anchor")
    expected_anchor = (result["x"] + result["width"] / 2.0, result["y"] + result["height"])
    if any(abs(float(actual) - expected) > 1e-6 for actual, expected in zip(anchor, expected_anchor)):
        raise AnimationAnalysisError(f"frame {frame_index} sprite foot anchor disagrees with its OAM coordinates")
    supported = sprite.get("catalog_supported")
    if not isinstance(supported, bool) or supported != (sprite["object_mode"] == 0):
        raise AnimationAnalysisError(f"frame {frame_index} sprite catalog support flag is inconsistent")
    return result


def load_render_frame(root: Path, sequence_dir: Path, frame_label: str) -> tuple[dict[str, Any], Path]:
    render_dir = sequence_dir / f"{frame_label}-rendered"
    render_path = safe_relative_file(render_dir, f"{frame_label}.render.json", f"{frame_label} render metadata")
    render_path = safe_build_file(root, render_path, f"{frame_label} render metadata")
    rendered = read_json(render_path, f"{frame_label} render metadata")
    if rendered.get("format_version") != 1 or rendered.get("label") != frame_label:
        raise AnimationAnalysisError(f"{frame_label} render metadata identity is inconsistent")
    if rendered.get("source_capture") != f"{frame_label}.json":
        raise AnimationAnalysisError(f"{frame_label} render metadata references another capture")
    if rendered.get("obj_texture_catalog_format") != "SNOBJTX1":
        raise AnimationAnalysisError(f"{frame_label} render metadata has no exported SNOBJTX1 catalog")
    return rendered, render_path


def analyze_animation_sequence(
    sequence_path: Path,
    output_path: Path | None = None,
    root: Path | None = None,
    render_missing: bool = False,
) -> dict[str, Any]:
    """Validate source evidence and assemble consecutive OAM-slot observations."""
    repo_root = (root or repository_root()).resolve()
    sequence_path = safe_build_file(repo_root, sequence_path, "sequence index")
    sequence = read_json(sequence_path, "sequence index")
    if sequence.get("format_version") != 1 or sequence.get("kind") != "gba_capture_sequence":
        raise AnimationAnalysisError("unsupported GBA capture sequence format")
    status = sequence.get("status")
    if status not in ("complete", "partial"):
        raise AnimationAnalysisError("sequence must be complete or partial, not currently capturing")
    label = sequence.get("label")
    if not isinstance(label, str) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,54}", label):
        raise AnimationAnalysisError("sequence label is invalid")
    frames = sequence.get("frames")
    requested = require_int(sequence.get("frame_count_requested"), 2, 120, "requested frame count")
    if not isinstance(frames, list) or not frames or len(frames) > requested:
        raise AnimationAnalysisError("sequence contains no completed frames or too many frames")
    if status == "complete" and len(frames) != requested:
        raise AnimationAnalysisError("a complete sequence must contain every requested frame")
    include_ewram = sequence.get("include_ewram")
    if not isinstance(include_ewram, bool):
        raise AnimationAnalysisError("sequence EWRAM flag is invalid")

    frame_results: list[dict[str, Any]] = []
    tracks: dict[tuple[int, int], dict[str, Any]] = {}
    last_seen: dict[int, int] = {}
    segment_number: dict[int, int] = {}
    texture_root = sequence_path.parent

    for expected_index, frame_record in enumerate(frames):
        capture, capture_path, screenshot_path = verify_sequence_frame(
            repo_root, sequence_path.parent, frame_record, expected_index, label, include_ewram
        )
        frame_label = frame_record["label"]
        render_dir = sequence_path.parent / f"{frame_label}-rendered"
        expected_render_path = render_dir / f"{frame_label}.render.json"
        if not expected_render_path.is_file() and render_missing:
            if render_dir.exists() or render_dir.is_symlink():
                raise AnimationAnalysisError(
                    f"{frame_label} render directory already exists without a complete render manifest; "
                    "refusing to overwrite partial output"
                )
            render_capture(
                capture_path,
                render_dir,
                scale=1,
                export_obj_catalog=True,
                export_bg_tiles=False,
            )
        rendered, render_path = load_render_frame(repo_root, sequence_path.parent, frame_label)
        capture_dimensions = capture["screenshot"]
        if rendered.get("display_mode") not in (0, 1):
            raise AnimationAnalysisError(f"{frame_label} uses an unsupported display mode")
        sprites = rendered.get("sprites")
        if not isinstance(sprites, list):
            raise AnimationAnalysisError(f"{frame_label} render manifest has no sprite list")
        validated_sprites = [validate_sprite(sprite, expected_index) for sprite in sprites]
        oam_indices = [sprite["oam_index"] for sprite in validated_sprites]
        if len(oam_indices) != len(set(oam_indices)):
            raise AnimationAnalysisError(f"{frame_label} render manifest duplicates an OAM index")

        render_dir = render_path.parent
        observations_this_frame: list[dict[str, Any]] = []
        for sprite in sorted(validated_sprites, key=lambda item: item["oam_index"]):
            oam_index = sprite["oam_index"]
            previous_index = last_seen.get(oam_index)
            if previous_index != expected_index - 1:
                segment_number[oam_index] = segment_number.get(oam_index, 0) + 1
            segment = segment_number[oam_index]
            track_key = (oam_index, segment)
            track = tracks.setdefault(track_key, {
                "track_id": f"oam-{oam_index:03d}-segment-{segment:02d}",
                "oam_index": oam_index,
                "segment": segment,
                "first_frame": expected_index,
                "last_frame": expected_index,
                "observations": [],
            })
            last_seen[oam_index] = expected_index

            texture_meta = None
            texture_relative = sprite.get("texture_file")
            if sprite["catalog_supported"]:
                if not isinstance(texture_relative, str):
                    raise AnimationAnalysisError(f"{frame_label} OAM {oam_index} has no exported texture")
                texture_path = safe_relative_file(render_dir, texture_relative, f"{frame_label} OAM {oam_index} texture")
                try:
                    with Image.open(texture_path) as image:
                        image.verify()
                    with Image.open(texture_path) as image:
                        if image.mode != "RGBA" or image.size != (sprite["width"], sprite["height"]):
                            raise AnimationAnalysisError(
                                f"{frame_label} OAM {oam_index} texture dimensions/mode disagree with OAM"
                            )
                except OSError as exc:
                    raise AnimationAnalysisError(f"{frame_label} OAM {oam_index} texture is unreadable") from exc
                texture_meta = {
                    "file": texture_relative,
                    "sha256": sha256_file(texture_path),
                }
            elif texture_relative is not None:
                raise AnimationAnalysisError(f"{frame_label} unsupported OBJ unexpectedly has an exported texture")

            observation = {
                "frame_index": expected_index,
                "frame_label": frame_label,
                "captured_at_utc": frame_record.get("captured_at_utc"),
                "capture_manifest": capture_path.name,
                "render_manifest": render_path.name,
                "oam_index": oam_index,
                "tile_number": sprite["tile_number"],
                "color_depth": sprite["color_depth"],
                "palette_bank": sprite["palette_bank"],
                "object_mode": sprite["object_mode"],
                "width": sprite["width"],
                "height": sprite["height"],
                "x": sprite["x"],
                "y": sprite["y"],
                "priority": sprite["priority"],
                "hflip": sprite["hflip"],
                "vflip": sprite["vflip"],
                "visible_pixels": sprite["visible_pixels"],
                "screen_foot_anchor": sprite["screen_foot_anchor"],
                "catalog_supported": sprite["catalog_supported"],
                "texture": texture_meta,
            }
            track["observations"].append(observation)
            track["last_frame"] = expected_index
            observations_this_frame.append({
                "oam_index": oam_index,
                "tile_number": sprite["tile_number"],
                "color_depth": sprite["color_depth"],
                "palette_bank": sprite["palette_bank"],
                "object_mode": sprite["object_mode"],
                "width": sprite["width"],
                "height": sprite["height"],
                "priority": sprite["priority"],
                "catalog_supported": sprite["catalog_supported"],
            })

        frame_results.append({
            "index": expected_index,
            "label": frame_label,
            "capture_manifest": capture_path.name,
            "capture_manifest_sha256": frame_record["capture_manifest_sha256"],
            "screenshot": screenshot_path.name,
            "screenshot_sha256": frame_record["screenshot_sha256"],
            "render_manifest": render_path.name,
            "render_manifest_sha256": sha256_file(render_path),
            "width": capture_dimensions["width"],
            "height": capture_dimensions["height"],
            "sprite_records": len(validated_sprites),
            "texture_supported_sprites": sum(1 for sprite in validated_sprites if sprite["catalog_supported"]),
            "affine_sprites_skipped": rendered.get("affine_sprites_skipped", 0),
            "semitransparent_sprites_not_textured": rendered.get("obj_catalog_semtransparent_skipped", 0),
            "observations": observations_this_frame,
        })

    track_list: list[dict[str, Any]] = []
    for key in sorted(tracks, key=lambda item: (tracks[item]["first_frame"], item[0], item[1])):
        track = tracks[key]
        observations = track["observations"]
        distinct = {
            field: sorted({str(item[field]) for item in observations})
            for field in ("tile_number", "color_depth", "palette_bank", "width", "height", "priority", "object_mode")
        }
        track_list.append({
            **track,
            "frame_count": len(observations),
            "consecutive": all(
                observations[i]["frame_index"] == observations[i - 1]["frame_index"] + 1
                for i in range(1, len(observations))
            ),
            "texture_supported_for_all_observations": all(item["catalog_supported"] for item in observations),
            "observed_attribute_values": distinct,
            "identity_basis": "same OAM slot in consecutive captures; tile/palette/size/priority remain per-frame attributes",
            "identity_warning": (
                "This is hardware-slot continuity only, not proof of a semantic character. "
                "OAM slots can be reused and one character may occupy multiple slots."
            ),
        })

    result = {
        "format_version": 1,
        "kind": "gba_animation_oam_tracks",
        "sequence_status": status,
        "sequence_label": label,
        "sequence_index": sequence_path.name,
        "sequence_sha256": sha256_file(sequence_path),
        "requested_frames": requested,
        "completed_frames": len(frame_results),
        "frames": frame_results,
        "track_count": len(track_list),
        "tracks": track_list,
        "matching_policy": (
            "Track only the same OAM index across consecutive captured snapshots. "
            "Tile number, palette bank, dimensions, priority, flips and position are retained "
            "as per-frame values, never used as visual guesses."
        ),
        "limitations": [
            "A track identifies an OAM hardware slot, not a semantic character or body part.",
            "A character composed of multiple OAM entries remains multiple tracks; no spatial/appearance-based merge is attempted.",
            "A missing OAM slot breaks continuity; later reappearance starts a new segment.",
            "Affine OBJ are absent from the renderer's sprite list; semitransparent OBJ metadata is retained but has no exported texture.",
            "The capture interval is not frame-accurate timing, so this report does not infer animation FPS or playback duration.",
        ],
        "copyright_notice": "Local analysis of captures derived from the user's own game image. Keep all source and texture files under ignored build/ and do not redistribute them.",
    }

    if output_path is None:
        output_path = sequence_path.parent / f"{label}.animation-tracks.json"
    output_path = safe_build_output(repo_root, output_path, "analysis output")
    if output_path.exists() or output_path.is_symlink():
        raise AnimationAnalysisError(f"refusing to overwrite existing analysis output: {output_path}")
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    return result


def safe_build_output(root: Path, path: Path, label: str) -> Path:
    resolved_root = root.resolve()
    build_root = build_root_for(resolved_root)
    candidate = path if path.is_absolute() else resolved_root / path
    resolved = candidate.resolve()
    if resolved == build_root or build_root not in resolved.parents:
        raise AnimationAnalysisError(f"{label} must resolve inside ignored build/")
    return resolved


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sequence", type=Path, help="Sequence index created by capture_gba_animation_sequence.py")
    parser.add_argument("--out", type=Path, help="Output JSON; default is <sequence-label>.animation-tracks.json beside sequence")
    parser.add_argument(
        "--render-missing",
        action="store_true",
        help="Render missing frame manifests with regular OBJ textures; reuse existing renders and refuse partial directories",
    )
    args = parser.parse_args(argv)
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        result = analyze_animation_sequence(args.sequence, args.out, render_missing=args.render_missing)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"GBA animation sequence analysis failed: {exc}", file=sys.stderr)
        return 2
    print(
        f"Analysed {result['completed_frames']} frame(s): "
        f"{result['track_count']} OAM-slot track segment(s)."
    )
    print("Track identity is hardware OAM continuity, not semantic character recognition.")
    if result["sequence_status"] == "partial":
        print("Warning: the source sequence is partial; results cover completed captures only.")
    print(f"Local analysis: {args.out or args.sequence.parent / (result['sequence_label'] + '.animation-tracks.json')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
