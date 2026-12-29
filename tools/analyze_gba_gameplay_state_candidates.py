#!/usr/bin/env python3
"""Find stable, state-specific fields in repeated local GBA RAM captures.

This is a candidate finder, not an automatic reverse-engineering oracle. It
compares repeated snapshots labelled by the operator and reports only fields
whose values are constant within each label and different between labels.
It never writes addresses into the game's runtime profile.
"""
from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import re
import sys
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable

# Also runnable as "python tools/<name>.py", as the documentation shows.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from tools.capture_gba_ui_state import (
    EXPECTED_ROM_CRC32,
    EXPECTED_ROM_SHA1,
    safe_label,
)

STATE_ID = re.compile(r"^[A-Za-z0-9_.-]{1,64}$")
MEMORY_REGIONS = {
    "ewram": (0x02000000, 256 * 1024),
    "iwram": (0x03000000, 32 * 1024),
    "io": (0x04000000, 0x400),
}


class StateAnalysisError(ValueError):
    """Raised when state captures are incomplete, inconsistent or unsafe."""


@dataclass(frozen=True)
class Sample:
    state_id: str
    manifest_path: Path
    regions: dict[str, bytes]
    region_sha256: dict[str, str]


def _sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _safe_build_path(path: Path, root: Path, kind: str) -> Path:
    candidate = path if path.is_absolute() else root / path
    resolved = candidate.resolve()
    build_root = (root / "build").resolve()
    if resolved != build_root and build_root not in resolved.parents:
        raise StateAnalysisError(f"{kind} must be inside the repository's ignored build/ directory")
    if not resolved.is_file():
        raise StateAnalysisError(f"{kind} does not exist or is not a regular file: {path}")
    return resolved


def _load_sample(state_id: str, path: Path, root: Path) -> Sample:
    if not STATE_ID.fullmatch(state_id):
        raise StateAnalysisError(f"invalid state ID {state_id!r}")
    manifest_path = _safe_build_path(path, root, "capture manifest")
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise StateAnalysisError(f"cannot read capture manifest {manifest_path}: {exc}") from exc

    if not isinstance(manifest, dict) or manifest.get("format_version") != 1:
        raise StateAnalysisError(f"unsupported capture manifest: {manifest_path}")
    identity = manifest.get("rom_identity")
    if not isinstance(identity, dict) or (
        identity.get("sha1") != EXPECTED_ROM_SHA1
        or str(identity.get("crc32", "")).upper() != EXPECTED_ROM_CRC32
    ):
        raise StateAnalysisError(
            f"capture {manifest_path.name} is not pinned to the expected USA ROM identity"
        )

    region_metadata = manifest.get("regions")
    if not isinstance(region_metadata, dict):
        raise StateAnalysisError(f"capture {manifest_path.name} has no memory regions")

    region_bytes: dict[str, bytes] = {}
    region_hashes: dict[str, str] = {}
    for region_name, (base, expected_size) in MEMORY_REGIONS.items():
        metadata = region_metadata.get(region_name)
        if not isinstance(metadata, dict):
            raise StateAnalysisError(
                f"capture {manifest_path.name} is missing {region_name}; recapture with "
                "--include-ewram and --include-iwram"
            )
        filename = metadata.get("file")
        expected_base = f"0x{base:08X}"
        if (
            not isinstance(filename, str)
            or not filename
            or Path(filename).name != filename
            or metadata.get("base_address") != expected_base
            or metadata.get("bytes") != expected_size
        ):
            raise StateAnalysisError(
                f"capture {manifest_path.name} has invalid {region_name} metadata"
            )
        region_path = (manifest_path.parent / filename).resolve()
        if region_path.parent != manifest_path.parent.resolve() or not region_path.is_file():
            raise StateAnalysisError(
                f"capture {manifest_path.name} references a missing or external {region_name} file"
            )
        data = region_path.read_bytes()
        if len(data) != expected_size:
            raise StateAnalysisError(
                f"{region_name} in {manifest_path.name} has {len(data)} bytes; "
                f"expected {expected_size}"
            )
        region_bytes[region_name] = data
        region_hashes[region_name] = _sha256(data)

    return Sample(state_id, manifest_path, region_bytes, region_hashes)


def parse_sample_spec(value: str) -> tuple[str, Path]:
    state_id, separator, path = value.partition("=")
    if not separator or not state_id or not path:
        raise argparse.ArgumentTypeError(
            "sample must be STATE_ID=PATH, e.g. idle=build/ui-captures/idle-0000.json"
        )
    if not STATE_ID.fullmatch(state_id):
        raise argparse.ArgumentTypeError("STATE_ID may contain only letters, digits, '.', '_' and '-'")
    return state_id, Path(path)


def _scan_region(
    region_name: str,
    snapshots_by_state: dict[str, list[bytes]],
    max_candidates: int,
) -> list[dict[str, Any]]:
    base_address, region_size = MEMORY_REGIONS[region_name]
    candidates: list[dict[str, Any]] = []
    state_names = sorted(snapshots_by_state)
    states = [(name, snapshots_by_state[name]) for name in state_names]

    for width in (4, 2, 1):
        for offset in range(0, region_size - width + 1, width):
            values_by_state: dict[str, int] = {}
            stable = True
            for state_id, snapshots in states:
                first = int.from_bytes(snapshots[0][offset:offset + width], "little")
                for snapshot in snapshots[1:]:
                    current = int.from_bytes(snapshot[offset:offset + width], "little")
                    if current != first:
                        stable = False
                        break
                if not stable:
                    break
                values_by_state[state_id] = first
            if not stable or len(set(values_by_state.values())) != len(state_names):
                continue

            candidates.append({
                "region": region_name,
                "offset": offset,
                "address": f"0x{base_address + offset:08X}",
                "width": width,
                "mask": f"0x{(1 << (width * 8)) - 1:0{width * 2}X}",
                "values": {
                    state_id: {
                        "decimal": value,
                        "hex": f"0x{value:0{width * 2}X}",
                    }
                    for state_id, value in values_by_state.items()
                },
                "samples_per_state": {
                    state_id: len(snapshots_by_state[state_id])
                    for state_id in state_names
                },
                "evidence": "constant within each label; distinct across all labels",
            })

    # Prefer wider aligned values, then lower offsets for a stable report.
    candidates.sort(key=lambda item: (-item["width"], item["offset"]))
    return candidates[:max_candidates]


def analyze_state_candidates(
    sample_specs: Iterable[tuple[str, Path]],
    output_path: Path,
    repository_root: Path | None = None,
    max_candidates_per_region: int = 256,
    min_samples_per_state: int = 2,
    force: bool = False,
) -> dict[str, Any]:
    root = (repository_root or Path(__file__).resolve().parents[1]).resolve()
    if not 1 <= max_candidates_per_region <= 5000:
        raise StateAnalysisError("max_candidates_per_region must be between 1 and 5000")
    if not 2 <= min_samples_per_state <= 32:
        raise StateAnalysisError("min_samples_per_state must be between 2 and 32")

    specs = list(sample_specs)
    if len(specs) < 2:
        raise StateAnalysisError("at least two labelled capture samples are required")
    groups: dict[str, list[Sample]] = defaultdict(list)
    seen_paths: set[Path] = set()
    for state_id, path in specs:
        sample = _load_sample(state_id, path, root)
        if sample.manifest_path in seen_paths:
            raise StateAnalysisError(f"capture manifest was supplied more than once: {sample.manifest_path}")
        seen_paths.add(sample.manifest_path)
        groups[state_id].append(sample)

    if len(groups) < 2:
        raise StateAnalysisError("at least two distinct state labels are required")
    for state_id, samples in groups.items():
        if len(samples) < min_samples_per_state:
            raise StateAnalysisError(
                f"state {state_id!r} has {len(samples)} samples; "
                f"at least {min_samples_per_state} are required"
            )

    region_reports: dict[str, Any] = {}
    for region_name in MEMORY_REGIONS:
        snapshots = {
            state_id: [sample.regions[region_name] for sample in samples]
            for state_id, samples in groups.items()
        }
        candidates = _scan_region(
            region_name, snapshots, max_candidates_per_region
        )
        region_reports[region_name] = {
            "bytes_scanned": MEMORY_REGIONS[region_name][1],
            "sample_count": sum(len(items) for items in snapshots.values()),
            "candidate_count": len(candidates),
            "candidates": candidates,
        }

    target = _safe_output_path(output_path, root)
    if target.exists() and not force:
        raise StateAnalysisError(
            f"refusing to overwrite existing report: {target}; pass --force to replace it"
        )
    report = {
        "format_version": 1,
        "kind": "gba_gameplay_state_candidate_report",
        "status": "candidate_only_manual_validation_required",
        "generated_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "rom_identity": {
            "sha1": EXPECTED_ROM_SHA1,
            "crc32": EXPECTED_ROM_CRC32,
            "game_code": "BSKE",
        },
        "states": {
            state_id: {
                "sample_count": len(samples),
                "captures": [
                    {
                        "manifest": sample.manifest_path.relative_to(root).as_posix(),
                        "region_sha256": sample.region_sha256,
                    }
                    for sample in samples
                ],
            }
            for state_id, samples in sorted(groups.items())
        },
        "regions": region_reports,
        "limitations": [
            "Candidates are only stable correlations in the supplied labelled captures.",
            "A candidate is not a verified gameplay variable or an approved runtime condition.",
            "Repeat captures in each state and validate transitions before using an address.",
            "No source ROM bytes, screenshots, textures or raw memory dumps are copied into this report.",
        ],
    }
    target.parent.mkdir(parents=True, exist_ok=True)
    temporary = target.with_suffix(target.suffix + ".tmp")
    temporary.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    temporary.replace(target)
    report["output"] = target.relative_to(root).as_posix()
    return report


def _safe_output_path(path: Path, root: Path) -> Path:
    candidate = path if path.is_absolute() else root / path
    resolved = candidate.resolve()
    build_root = (root / "build").resolve()
    if resolved == build_root or build_root not in resolved.parents:
        raise StateAnalysisError("report output must be inside the repository's ignored build/ directory")
    return resolved


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--sample", action="append", type=parse_sample_spec, required=True,
        help="Labelled capture manifest; repeat at least twice per state, e.g. --sample idle=build/ui-captures/idle-0000.json",
    )
    parser.add_argument("--out", type=Path, default=Path("build/gameplay-state-candidates.json"),
                        help="Output JSON report below ignored build/ (default: build/gameplay-state-candidates.json)")
    parser.add_argument("--min-samples-per-state", type=int, default=2,
                        help="Minimum repeated captures per state (2-32; default: 2)")
    parser.add_argument("--limit", type=int, default=256,
                        help="Maximum candidate fields per region (1-5000; default: 256)")
    parser.add_argument("--force", action="store_true", help="Replace an existing report")
    args = parser.parse_args(sys.argv[1:] if argv is None else argv)
    if not 2 <= args.min_samples_per_state <= 32:
        parser.error("--min-samples-per-state must be between 2 and 32")
    if not 1 <= args.limit <= 5000:
        parser.error("--limit must be between 1 and 5000")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        report = analyze_state_candidates(
            args.sample, args.out,
            max_candidates_per_region=args.limit,
            min_samples_per_state=args.min_samples_per_state,
            force=args.force,
        )
    except (OSError, StateAnalysisError) as exc:
        print(f"Gameplay state analysis failed: {exc}", file=sys.stderr)
        return 2

    print("Gameplay-state candidate scan complete (manual verification required).")
    for region, result in report["regions"].items():
        print(f"  {region}: {result['candidate_count']} candidates")
    print(f"Local report: {report['output']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
