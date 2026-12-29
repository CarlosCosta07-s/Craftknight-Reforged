#!/usr/bin/env python3
"""Capture a sequence of live GBA graphics snapshots for sprite analysis.

This is a diagnostic sampler, not a frame-accurate video recorder. Each frame
is a complete screenshot/VRAM/palette/OAM snapshot taken after the previous
capture has finished. The requested interval is a delay between captures.
All output must remain under the repository's ignored build/ directory.
"""
from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import sys
import time
from pathlib import Path
from typing import Any, Callable

# Also runnable as "python tools/<name>.py", as the documentation shows.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from tools.capture_gba_ui_state import capture, safe_label


CaptureFunction = Callable[..., dict[str, Any]]
REGION_SUFFIXES = (".vram.bin", ".pal.bin", ".oam.bin", ".io.bin", ".ewram.bin", ".iwram.bin")


class CaptureSequenceError(ValueError):
    """Raised when a local capture sequence cannot be safely created."""


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _resolve_output_dir(repository_root: Path, output_dir: Path) -> Path:
    root = repository_root.resolve()
    build_root = (root / "build").resolve()
    candidate = output_dir if output_dir.is_absolute() else root / output_dir
    resolved = candidate.resolve()
    if resolved != build_root and build_root not in resolved.parents:
        raise CaptureSequenceError("sequence output must be inside the repository's ignored build/ directory")
    return resolved


def _expected_files(
    output_dir: Path, labels: list[str], sequence_path: Path,
    include_ewram: bool, include_iwram: bool,
) -> list[Path]:
    paths = [sequence_path]
    region_suffixes = [".vram.bin", ".pal.bin", ".oam.bin", ".io.bin"]
    if include_ewram:
        region_suffixes.append(".ewram.bin")
    if include_iwram:
        region_suffixes.append(".iwram.bin")
    for label in labels:
        paths.extend(output_dir / f"{label}{suffix}" for suffix in (".png", ".json", *region_suffixes))
    return paths


def _write_sequence(path: Path, manifest: dict[str, Any]) -> None:
    path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def capture_sequence(
    host: str,
    port: int,
    label: str,
    output_dir: Path,
    frame_count: int = 8,
    interval_ms: int = 250,
    include_ewram: bool = False,
    include_iwram: bool = False,
    timeout: float = 5.0,
    repository_root: Path | None = None,
    capture_fn: CaptureFunction = capture,
) -> dict[str, Any]:
    """Capture multiple frames and write a hashed sequence index.

    A partial sequence index is written when a later capture fails so that
    already completed frames remain discoverable and are not mistaken for a
    complete animation.
    """
    if not isinstance(frame_count, int) or not 2 <= frame_count <= 120:
        raise CaptureSequenceError("frame_count must be between 2 and 120")
    if not isinstance(interval_ms, int) or not 0 <= interval_ms <= 10_000:
        raise CaptureSequenceError("interval_ms must be between 0 and 10000")
    if timeout <= 0:
        raise CaptureSequenceError("timeout must be positive")

    clean = safe_label(label)
    if len(clean) > 55:
        raise CaptureSequenceError("sequence label must be at most 55 characters")
    root = repository_root or Path(__file__).resolve().parents[1]
    out_dir = _resolve_output_dir(root, output_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    sequence_path = out_dir / f"{clean}.sequence.json"
    frame_labels = [f"{clean}-{index:04d}" for index in range(frame_count)]
    expected = _expected_files(
        out_dir, frame_labels, sequence_path, include_ewram, include_iwram
    )
    occupied = [path for path in expected if path.exists() or path.is_symlink()]
    if occupied:
        names = ", ".join(path.name for path in occupied[:5])
        raise CaptureSequenceError(f"refusing to overwrite existing capture output: {names}")

    started_at = dt.datetime.now(dt.timezone.utc).isoformat()
    started_clock = time.monotonic()
    frames: list[dict[str, Any]] = []
    sequence_dimensions: tuple[int, int] | None = None
    manifest: dict[str, Any] = {
        "format_version": 1,
        "kind": "gba_capture_sequence",
        "status": "capturing",
        "label": clean,
        "started_at_utc": started_at,
        "endpoint": f"{host}:{port}",
        "frame_count_requested": frame_count,
        "interval_ms": interval_ms,
        "interval_semantics": "delay after each completed capture; not synchronized to GBA frame timing",
        "include_ewram": include_ewram,
        "include_iwram": include_iwram,
        "frames": frames,
        "copyright_notice": (
            "Local diagnostic captures derived from the user's own game image. "
            "Do not commit these files or redistribute extracted data."
        ),
    }

    try:
        for index, frame_label in enumerate(frame_labels):
            capture_started = time.monotonic()
            frame_manifest = capture_fn(
                host, port, frame_label, out_dir,
                include_ewram=include_ewram,
                include_iwram=include_iwram, timeout=timeout,
            )
            capture_elapsed_ms = round((time.monotonic() - capture_started) * 1000, 3)
            if frame_manifest.get("label") != frame_label:
                raise CaptureSequenceError(f"capture returned an unexpected label for frame {index}")
            screenshot = frame_manifest.get("screenshot")
            if not isinstance(screenshot, dict):
                raise CaptureSequenceError(f"capture frame {index} has no screenshot metadata")
            screenshot_file = screenshot.get("file")
            if (not isinstance(screenshot_file, str) or screenshot_file in ("", ".", "..")
                    or Path(screenshot_file).name != screenshot_file):
                raise CaptureSequenceError(f"capture frame {index} has an unsafe screenshot filename")
            width, height = screenshot.get("width"), screenshot.get("height")
            if (not isinstance(width, int) or not isinstance(height, int)
                    or width <= 0 or height <= 0):
                raise CaptureSequenceError(f"capture frame {index} has invalid screenshot dimensions")
            current_dimensions = (width, height)
            if sequence_dimensions is None:
                sequence_dimensions = current_dimensions
            elif current_dimensions != sequence_dimensions:
                raise CaptureSequenceError("screenshot dimensions changed during the capture sequence")
            captured_at = frame_manifest.get("captured_at_utc")
            if not isinstance(captured_at, str) or not captured_at:
                raise CaptureSequenceError(f"capture frame {index} has no UTC timestamp")
            capture_file = out_dir / f"{frame_label}.json"
            screenshot_path = out_dir / screenshot_file
            if not capture_file.is_file() or not screenshot_path.is_file():
                raise CaptureSequenceError(f"capture frame {index} is missing its manifest or screenshot")
            region_metadata = frame_manifest.get("regions")
            if not isinstance(region_metadata, dict):
                raise CaptureSequenceError(f"capture frame {index} has no raw memory region metadata")
            region_hashes: list[dict[str, Any]] = []
            required_regions = ("vram", "palette", "oam", "io")
            if include_ewram:
                required_regions += ("ewram",)
            if include_iwram:
                required_regions += ("iwram",)
            for region_name in required_regions:
                metadata = region_metadata.get(region_name)
                if not isinstance(metadata, dict):
                    raise CaptureSequenceError(
                        f"capture frame {index} is missing raw {region_name} metadata"
                    )
            for region_name, metadata in region_metadata.items():
                if not isinstance(metadata, dict):
                    raise CaptureSequenceError(
                        f"capture frame {index} has invalid {region_name} metadata"
                    )
                region_file = metadata.get("file")
                if (not isinstance(region_file, str) or region_file in ("", ".", "..")
                        or Path(region_file).name != region_file):
                    raise CaptureSequenceError(
                        f"capture frame {index} has an unsafe {region_name} filename"
                    )
                region_path = out_dir / region_file
                expected_bytes = metadata.get("bytes")
                if (not region_path.is_file() or not isinstance(expected_bytes, int)
                        or region_path.stat().st_size != expected_bytes):
                    raise CaptureSequenceError(
                        f"capture frame {index} has an incomplete {region_name} dump"
                    )
                region_hashes.append({
                    "name": region_name,
                    "file": region_file,
                    "bytes": expected_bytes,
                    "sha256": _sha256(region_path),
                })
            frames.append({
                "index": index,
                "label": frame_label,
                "captured_at_utc": captured_at,
                "capture_manifest": capture_file.name,
                "capture_manifest_sha256": _sha256(capture_file),
                "screenshot": screenshot_path.name,
                "screenshot_sha256": _sha256(screenshot_path),
                "raw_regions": region_hashes,
                "width": width,
                "height": height,
                "capture_duration_ms": capture_elapsed_ms,
            })
            if index + 1 < frame_count and interval_ms:
                time.sleep(interval_ms / 1000.0)

        manifest["status"] = "complete"
    except Exception as exc:
        manifest["status"] = "partial"
        manifest["error"] = f"{type(exc).__name__}: {exc}"
        manifest["elapsed_ms"] = round((time.monotonic() - started_clock) * 1000, 3)
        _write_sequence(sequence_path, manifest)
        raise

    manifest["finished_at_utc"] = dt.datetime.now(dt.timezone.utc).isoformat()
    manifest["elapsed_ms"] = round((time.monotonic() - started_clock) * 1000, 3)
    _write_sequence(sequence_path, manifest)
    return manifest


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--label", required=True, help="Base label for this animation sample")
    parser.add_argument("--frames", type=int, default=8, help="Number of snapshots (2-120; default: 8)")
    parser.add_argument("--interval-ms", type=int, default=250,
                        help="Delay after each completed snapshot (0-10000 ms; default: 250)")
    parser.add_argument("--host", default="127.0.0.1", help="Debug TCP host")
    parser.add_argument("--port", type=int, default=19842, help="Debug TCP port")
    parser.add_argument("--timeout", type=float, default=5.0, help="Per-connection timeout in seconds")
    parser.add_argument("--out", type=Path, default=Path("build/ui-captures"),
                        help="Output directory below repository build/ (default: build/ui-captures)")
    parser.add_argument("--include-ewram", action="store_true",
                        help="Capture EWRAM on every frame; increases capture size substantially")
    parser.add_argument("--include-iwram", action="store_true",
                        help="Capture IWRAM on every frame for gameplay-state correlation")
    args = parser.parse_args(argv)
    if not 1 <= args.port <= 65535:
        parser.error("--port must be between 1 and 65535")
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    if not 2 <= args.frames <= 120:
        parser.error("--frames must be between 2 and 120")
    if not 0 <= args.interval_ms <= 10_000:
        parser.error("--interval-ms must be between 0 and 10000")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        result = capture_sequence(
            args.host, args.port, args.label, args.out,
            frame_count=args.frames, interval_ms=args.interval_ms,
            include_ewram=args.include_ewram,
            include_iwram=args.include_iwram, timeout=args.timeout,
        )
    except (OSError, ValueError, RuntimeError, ConnectionError) as exc:
        print(f"GBA capture sequence failed: {exc}", file=sys.stderr)
        return 2

    print(f"Captured {len(result['frames'])}/{result['frame_count_requested']} frames ({result['status']}).")
    print(f"Sequence index: {args.out / (result['label'] + '.sequence.json')}")
    print("Capture files remain local under build/.")
    return 0 if result["status"] == "complete" else 2


if __name__ == "__main__":
    raise SystemExit(main())
