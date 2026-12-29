#!/usr/bin/env python3
"""Pack validated OAM sprite tracks into the local SNANIM01 C++ runtime format.

The tool requires an explicit frame duration because diagnostic capture
intervals are not synchronized with GBA frame timing. Only complete tracks
with exported regular OBJ textures are packed. Copyright-derived outputs stay
under ignored build/ and are never added to source control.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path
from typing import Any

from PIL import Image

# Also runnable as "python tools/<name>.py", as the documentation shows.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from tools.validate_remaster_asset_manifest import ROM_SHA1


MAGIC = b"SNANIM01"
VERSION = 1
HEADER = struct.Struct("<8sHH20s")
TRACK_HEADER = struct.Struct("<BBH")
FRAME_HEADER = struct.Struct("<HIhhHHHBBBBI")
MAX_TRACKS = 128
MAX_FRAMES_PER_TRACK = 120
MAX_TOTAL_FRAMES = 4096
MAX_PACK_BYTES = 64 * 1024 * 1024


class AnimationPackError(ValueError):
    """Raised when source animation evidence cannot be safely packed."""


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


def safe_build_file(root: Path, path: Path, label: str) -> Path:
    resolved_root = root.resolve()
    build_root = (resolved_root / "build").resolve()
    candidate = path if path.is_absolute() else resolved_root / path
    resolved = candidate.resolve()
    if resolved == build_root or build_root not in resolved.parents:
        raise AnimationPackError(f"{label} must resolve inside ignored build/")
    if not resolved.is_file():
        raise AnimationPackError(f"{label} does not exist: {path}")
    return resolved


def safe_child(parent: Path, filename: Any, label: str) -> Path:
    if not isinstance(filename, str) or not filename or filename in (".", ".."):
        raise AnimationPackError(f"{label} filename is missing or invalid")
    relative = Path(filename)
    if relative.is_absolute() or ".." in relative.parts:
        raise AnimationPackError(f"{label} filename cannot be absolute or traverse directories")
    resolved_parent = parent.resolve()
    resolved = (resolved_parent / relative).resolve()
    if resolved == resolved_parent or resolved_parent not in resolved.parents:
        raise AnimationPackError(f"{label} resolves outside its source directory")
    if not resolved.is_file():
        raise AnimationPackError(f"{label} does not exist: {filename}")
    return resolved


def read_json(path: Path, label: str) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise AnimationPackError(f"cannot read {label}: {exc}") from exc
    if not isinstance(value, dict):
        raise AnimationPackError(f"{label} root must be a JSON object")
    return value


def integer(value: Any, minimum: int, maximum: int, label: str) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or not minimum <= value <= maximum:
        raise AnimationPackError(f"{label} must be an integer from {minimum} to {maximum}")
    return value


def verify_hash(path: Path, expected: Any, label: str) -> None:
    if not isinstance(expected, str) or len(expected) != 64:
        raise AnimationPackError(f"{label} SHA-256 is missing or invalid")
    if sha256_file(path) != expected:
        raise AnimationPackError(f"{label} SHA-256 does not match the analysis report")


def verify_source_report(
    root: Path, analysis_path: Path, report: dict[str, Any]
) -> tuple[Path, dict[str, Any], dict[int, dict[str, Any]]]:
    if report.get("format_version") != 1 or report.get("kind") != "gba_animation_oam_tracks":
        raise AnimationPackError("unsupported animation track analysis report")
    if report.get("sequence_status") != "complete":
        raise AnimationPackError("only a complete capture sequence can be packed for runtime playback")
    label = report.get("sequence_label")
    if not isinstance(label, str) or not label or len(label) > 55:
        raise AnimationPackError("analysis report sequence label is invalid")
    sequence_path = safe_child(analysis_path.parent, report.get("sequence_index"), "source sequence index")
    verify_hash(sequence_path, report.get("sequence_sha256"), "source sequence index")
    sequence = read_json(sequence_path, "source sequence index")
    if (sequence.get("format_version") != 1 or
            sequence.get("kind") != "gba_capture_sequence" or
            sequence.get("status") != "complete" or sequence.get("label") != label):
        raise AnimationPackError("source sequence identity or completion status is inconsistent")
    requested = integer(sequence.get("frame_count_requested"), 2, 120, "sequence requested frame count")
    sequence_frames = sequence.get("frames")
    report_frames = report.get("frames")
    if not isinstance(sequence_frames, list) or len(sequence_frames) != requested:
        raise AnimationPackError("source sequence does not contain every requested capture")
    if not isinstance(report_frames, list) or len(report_frames) != len(sequence_frames):
        raise AnimationPackError("analysis report does not describe every source capture")

    rendered_frames: dict[int, dict[str, Any]] = {}
    for index, (source, analysed) in enumerate(zip(sequence_frames, report_frames)):
        if not isinstance(source, dict) or not isinstance(analysed, dict):
            raise AnimationPackError(f"frame {index} index records are invalid")
        if source.get("index") != index or analysed.get("index") != index:
            raise AnimationPackError("source capture and analysis frame indices must be contiguous")
        if source.get("label") != analysed.get("label"):
            raise AnimationPackError(f"frame {index} label does not match the source sequence")
        capture_path = safe_child(sequence_path.parent, source.get("capture_manifest"), f"frame {index} capture manifest")
        verify_hash(capture_path, source.get("capture_manifest_sha256"), f"frame {index} capture manifest")
        if analysed.get("capture_manifest_sha256") != source.get("capture_manifest_sha256"):
            raise AnimationPackError(f"frame {index} analysis does not reference the same capture manifest")
        capture = read_json(capture_path, f"frame {index} capture manifest")
        frame_label = source.get("label")
        if capture.get("format_version") != 1 or capture.get("label") != frame_label:
            raise AnimationPackError(f"frame {index} capture manifest identity is inconsistent")
        screenshot_meta = capture.get("screenshot")
        if not isinstance(screenshot_meta, dict):
            raise AnimationPackError(f"frame {index} capture manifest has no screenshot")
        screenshot_path = safe_child(sequence_path.parent, source.get("screenshot"), f"frame {index} original screenshot")
        if (screenshot_path.name != screenshot_meta.get("file") or
                source.get("screenshot") != analysed.get("screenshot") or
                source.get("screenshot_sha256") != analysed.get("screenshot_sha256")):
            raise AnimationPackError(f"frame {index} screenshot reference is inconsistent")
        verify_hash(screenshot_path, source.get("screenshot_sha256"), f"frame {index} screenshot")
        width = integer(screenshot_meta.get("width"), 1, 8192, f"frame {index} screenshot width")
        height = integer(screenshot_meta.get("height"), 1, 8192, f"frame {index} screenshot height")
        if (source.get("width"), source.get("height")) != (width, height) or (analysed.get("width"), analysed.get("height")) != (width, height):
            raise AnimationPackError(f"frame {index} screenshot dimensions are inconsistent")
        regions = capture.get("regions")
        indexed_regions = source.get("raw_regions")
        if not isinstance(regions, dict) or not isinstance(indexed_regions, list):
            raise AnimationPackError(f"frame {index} raw capture-region metadata is missing")
        seen_regions: set[str] = set()
        required_regions = ("vram", "palette", "oam", "io")
        for item in indexed_regions:
            if not isinstance(item, dict) or not isinstance(item.get("name"), str):
                raise AnimationPackError(f"frame {index} contains malformed raw-region metadata")
            region_name = item["name"]
            if region_name in seen_regions:
                raise AnimationPackError(f"frame {index} duplicates raw region {region_name}")
            seen_regions.add(region_name)
            metadata = regions.get(region_name)
            if not isinstance(metadata, dict) or metadata.get("file") != item.get("file"):
                raise AnimationPackError(f"frame {index} raw {region_name} metadata is inconsistent")
            region_path = safe_child(sequence_path.parent, item.get("file"), f"frame {index} raw {region_name} dump")
            byte_count = integer(item.get("bytes"), 0, 10_000_000, f"frame {index} raw {region_name} byte count")
            if metadata.get("bytes") != byte_count or region_path.stat().st_size != byte_count:
                raise AnimationPackError(f"frame {index} raw {region_name} byte count is inconsistent")
            verify_hash(region_path, item.get("sha256"), f"frame {index} raw {region_name} dump")
        if any(name not in seen_regions for name in required_regions):
            raise AnimationPackError(f"frame {index} is missing required raw GBA regions")
        render_dir = sequence_path.parent / f"{frame_label}-rendered"
        render_path = safe_child(render_dir, analysed.get("render_manifest"), f"frame {index} render manifest")
        verify_hash(render_path, analysed.get("render_manifest_sha256"), f"frame {index} render manifest")
        rendered = read_json(render_path, f"frame {index} render manifest")
        frame_label = source.get("label")
        if (rendered.get("format_version") != 1 or rendered.get("label") != frame_label
                or rendered.get("source_capture") != capture_path.name
                or rendered.get("obj_texture_catalog_format") != "SNOBJTX1"):
            raise AnimationPackError(f"frame {index} render manifest identity/OBJ catalog is inconsistent")
        rendered_frames[index] = rendered
    return sequence_path, sequence, rendered_frames


def _texture_payload(
    sequence_dir: Path,
    observation: dict[str, Any],
    expected_width: int,
    expected_height: int,
    frame_label: str,
) -> bytes:
    texture = observation.get("texture")
    if not isinstance(texture, dict):
        raise AnimationPackError(f"{frame_label} texture metadata is missing")
    render_dir = sequence_dir / f"{frame_label}-rendered"
    texture_path = safe_child(render_dir, texture.get("file"), f"{frame_label} exported OBJ texture")
    verify_hash(texture_path, texture.get("sha256"), f"{frame_label} exported OBJ texture")
    try:
        with Image.open(texture_path) as image:
            image.verify()
        with Image.open(texture_path) as image:
            if image.mode != "RGBA" or image.size != (expected_width, expected_height):
                raise AnimationPackError(f"{frame_label} exported texture dimensions/mode disagree with OAM")
            payload = image.tobytes()
    except OSError as exc:
        raise AnimationPackError(f"{frame_label} exported texture is unreadable: {exc}") from exc
    if len(payload) != expected_width * expected_height * 4:
        raise AnimationPackError(f"{frame_label} exported texture has an invalid RGBA byte count")
    return payload


def _pack_track(
    sequence_dir: Path,
    sequence_label: str,
    rendered_frames: dict[int, dict[str, Any]],
    track: dict[str, Any],
    frame_duration_ms: int,
) -> bytes:
    oam_index = integer(track.get("oam_index"), 0, 127, "track OAM index")
    segment = integer(track.get("segment"), 1, 255, "track segment")
    frame_count = integer(track.get("frame_count"), 2, MAX_FRAMES_PER_TRACK, "track frame count")
    if track.get("consecutive") is not True:
        raise AnimationPackError("only consecutive OAM tracks can be packed")
    if track.get("texture_supported_for_all_observations") is not True:
        raise AnimationPackError("track contains one or more OBJ frames without supported textures")
    observations = track.get("observations")
    if not isinstance(observations, list) or len(observations) != frame_count:
        raise AnimationPackError("track observation count disagrees with frame_count")
    out = bytearray(TRACK_HEADER.pack(oam_index, segment, frame_count))
    previous_frame = None
    for observation in observations:
        if not isinstance(observation, dict):
            raise AnimationPackError("track contains an invalid frame observation")
        frame_index = integer(observation.get("frame_index"), 0, 119, "source animation frame index")
        if previous_frame is not None and frame_index != previous_frame + 1:
            raise AnimationPackError("packed OAM track observations must be consecutive")
        previous_frame = frame_index
        if observation.get("oam_index") != oam_index:
            raise AnimationPackError("track observation changes OAM index")
        frame_label = f"{sequence_label}-{frame_index:04d}"
        if observation.get("frame_label") != frame_label or observation.get("render_manifest") != f"{frame_label}.render.json":
            raise AnimationPackError("track observation does not reference its matching source frame")
        rendered = rendered_frames.get(frame_index)
        if rendered is None:
            raise AnimationPackError(f"{frame_label} has no verified render manifest")
        render_sprites = rendered.get("sprites")
        if not isinstance(render_sprites, list):
            raise AnimationPackError(f"{frame_label} render manifest has no sprite records")
        matches = [item for item in render_sprites
                   if isinstance(item, dict) and item.get("oam_index") == oam_index]
        if len(matches) != 1:
            raise AnimationPackError(f"{frame_label} does not contain exactly one matching OAM sprite")
        source_sprite = matches[0]
        source_fields = {
            "x": observation.get("x"),
            "y": observation.get("y"),
            "width": observation.get("width"),
            "height": observation.get("height"),
            "tile_number": observation.get("tile_number"),
            "priority": observation.get("priority"),
            "color_depth": observation.get("color_depth"),
            "palette_bank": observation.get("palette_bank"),
            "object_mode": observation.get("object_mode"),
            "hflip": observation.get("hflip"),
            "vflip": observation.get("vflip"),
            "catalog_supported": observation.get("catalog_supported"),
            "screen_foot_anchor": observation.get("screen_foot_anchor"),
        }
        if any(source_sprite.get(key) != value for key, value in source_fields.items()):
            raise AnimationPackError(f"{frame_label} OAM {oam_index} observation disagrees with its render manifest")
        if observation.get("render_manifest") != f"{frame_label}.render.json":
            raise AnimationPackError("track observation render-manifest reference is inconsistent")
        x = integer(observation.get("x"), -256, 255, "sprite screen X")
        y = integer(observation.get("y"), -96, 159, "sprite screen Y")
        width = integer(observation.get("width"), 1, 64, "sprite width")
        height = integer(observation.get("height"), 1, 64, "sprite height")
        tile = integer(observation.get("tile_number"), 0, 1023, "sprite tile number")
        priority = integer(observation.get("priority"), 0, 3, "sprite priority")
        depth = observation.get("color_depth")
        if depth == "4bpp":
            color_depth, palette_bank = 4, integer(observation.get("palette_bank"), 0, 15, "4bpp palette bank")
        elif depth == "8bpp":
            color_depth = 8
            if observation.get("palette_bank") is not None:
                raise AnimationPackError("8bpp sprite must not specify a palette bank")
            palette_bank = 255
        else:
            raise AnimationPackError("sprite color depth must be 4bpp or 8bpp")
        if not isinstance(observation.get("hflip"), bool) or not isinstance(observation.get("vflip"), bool):
            raise AnimationPackError("sprite flip flags must be booleans")
        flags = (1 if observation["hflip"] else 0) | (2 if observation["vflip"] else 0)
        if observation.get("catalog_supported") is not True or observation.get("object_mode") != 0:
            raise AnimationPackError("only regular opaque OBJ frames can be packed")
        texture_metadata = observation.get("texture")
        if not isinstance(texture_metadata, dict):
            raise AnimationPackError(f"{frame_label} OAM {oam_index} texture metadata is missing")
        if source_sprite.get("texture_file") != texture_metadata.get("file"):
            raise AnimationPackError(f"{frame_label} OAM {oam_index} texture path disagrees with the render manifest")
        payload = _texture_payload(sequence_dir, observation, width, height, frame_label)
        out.extend(FRAME_HEADER.pack(
            frame_index, frame_duration_ms, x, y, width, height, tile,
            priority, color_depth, palette_bank, flags, len(payload),
        ))
        out.extend(payload)
        if len(out) > MAX_PACK_BYTES:
            raise AnimationPackError("one animation track exceeds the 64 MiB pack limit")
    return bytes(out)


def pack_animation_tracks(
    analysis_path: Path,
    rom_path: Path,
    output_path: Path,
    frame_duration_ms: int,
    root: Path | None = None,
) -> dict[str, Any]:
    repo_root = (root or Path(__file__).resolve().parents[1]).resolve()
    analysis_path = safe_build_file(repo_root, analysis_path, "animation analysis report")
    output_path = safe_build_output(repo_root, output_path, "animation pack output")
    if output_path.exists() or output_path.is_symlink():
        raise AnimationPackError(f"refusing to overwrite existing animation pack: {output_path}")
    frame_duration_ms = integer(frame_duration_ms, 1, 60_000, "frame duration in milliseconds")
    rom_path = rom_path.resolve()
    if not rom_path.is_file() or sha1_file(rom_path) != ROM_SHA1:
        raise AnimationPackError("local ROM SHA-1 does not match the pinned USA game")

    report = read_json(analysis_path, "animation analysis report")
    sequence_path, _, rendered_frames = verify_source_report(repo_root, analysis_path, report)
    tracks = report.get("tracks")
    if not isinstance(tracks, list) or not tracks:
        raise AnimationPackError("analysis report contains no OAM tracks")

    packed_tracks: list[bytes] = []
    skipped_tracks: list[dict[str, Any]] = []
    total_frames = 0
    for track in tracks:
        if not isinstance(track, dict):
            raise AnimationPackError("analysis report contains an invalid track")
        if (track.get("texture_supported_for_all_observations") is not True or
                track.get("consecutive") is not True or
                not isinstance(track.get("frame_count"), int) or track["frame_count"] < 2):
            skipped_tracks.append({
                "track_id": track.get("track_id"),
                "reason": "not a consecutive track with exported textures on every frame",
            })
            continue
        packed_tracks.append(_pack_track(
            sequence_path.parent, report["sequence_label"], rendered_frames,
            track, frame_duration_ms,
        ))
        total_frames += track["frame_count"]
        if len(packed_tracks) > MAX_TRACKS or total_frames > MAX_TOTAL_FRAMES:
            raise AnimationPackError("animation pack exceeds track/frame count limits")
    if not packed_tracks:
        raise AnimationPackError("no eligible regular OBJ animation tracks were found")

    output_path.parent.mkdir(parents=True, exist_ok=True)
    rom_digest = bytes.fromhex(ROM_SHA1)
    with output_path.open("xb") as stream:
        stream.write(HEADER.pack(MAGIC, VERSION, len(packed_tracks), rom_digest))
        for track_bytes in packed_tracks:
            stream.write(track_bytes)
            if stream.tell() > MAX_PACK_BYTES:
                output_path.unlink(missing_ok=True)
                raise AnimationPackError("animation pack exceeds the 64 MiB size limit")

    return {
        "output": output_path,
        "track_count": len(packed_tracks),
        "frame_count": total_frames,
        "frame_duration_ms": frame_duration_ms,
        "skipped_tracks": skipped_tracks,
        "bytes": output_path.stat().st_size,
    }


def safe_build_output(root: Path, path: Path, label: str) -> Path:
    resolved_root = root.resolve()
    build_root = (resolved_root / "build").resolve()
    candidate = path if path.is_absolute() else resolved_root / path
    resolved = candidate.resolve()
    if resolved == build_root or build_root not in resolved.parents:
        raise AnimationPackError(f"{label} must resolve inside ignored build/")
    return resolved


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("analysis", type=Path, help="Validated *.animation-tracks.json report")
    parser.add_argument("--rom", type=Path, required=True, help="Local USA GBA ROM used only for SHA-1 verification")
    parser.add_argument("--out", type=Path, required=True, help="Output .sna pack beneath ignored build/")
    parser.add_argument("--frame-duration-ms", type=int, required=True,
                        help="Explicit playback duration per captured sample (1-60000 ms)")
    args = parser.parse_args(argv)
    if not 1 <= args.frame_duration_ms <= 60_000:
        parser.error("--frame-duration-ms must be between 1 and 60000")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        result = pack_animation_tracks(
            args.analysis, args.rom, args.out, args.frame_duration_ms
        )
    except (OSError, ValueError, AnimationPackError) as exc:
        print(f"GBA animation pack failed: {exc}", file=sys.stderr)
        return 2
    print(
        f"Packed {result['track_count']} OAM track(s), {result['frame_count']} frame(s) "
        f"at {result['frame_duration_ms']} ms per sample."
    )
    print(f"Local SNANIM01 pack: {result['output']} ({result['bytes']} bytes)")
    if result["skipped_tracks"]:
        print(f"Skipped {len(result['skipped_tracks'])} unsupported or incomplete track(s).")
    print("No capture or copyrighted source assets were copied into the repository.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
