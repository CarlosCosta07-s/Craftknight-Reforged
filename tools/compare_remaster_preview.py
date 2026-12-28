#!/usr/bin/env python3
"""Create a side-by-side source/preview comparison without stretching pixels.

Both source capture and CPU preview must be local files under ignored build/.
The GBA reference is enlarged with nearest-neighbour sampling to the preview
resolution. Aspect ratio must match exactly; this tool never crops or distorts.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Iterable

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError as exc:  # pragma: no cover - environment dependent
    raise SystemExit(
        "Pillow is required. Run: python -m pip install -r requirements-asset-audit.txt"
    ) from exc

MAX_PANEL_PIXELS = 8 * 1024 * 1024
HEADER_HEIGHT = 32
GUTTER = 4


class PreviewComparisonError(ValueError):
    """Raised when reference/preview inputs or output are invalid."""


def _build_root(root: Path) -> Path:
    try:
        resolved = root.resolve(strict=True)
    except OSError as exc:
        raise PreviewComparisonError(f"repository root is not accessible: {exc}") from exc
    build = (resolved / "build").resolve()
    if not build.is_dir():
        raise PreviewComparisonError("repository build/ directory does not exist")
    return build


def _path_under_build(root: Path, path: Path, label: str, *, must_exist: bool) -> Path:
    build = _build_root(root)
    candidate = path if path.is_absolute() else root.resolve() / path
    try:
        resolved = candidate.resolve(strict=must_exist)
        resolved.relative_to(build)
    except (OSError, ValueError) as exc:
        raise PreviewComparisonError(
            f"{label} must resolve beneath ignored build/: {path}"
        ) from exc
    if resolved == build:
        raise PreviewComparisonError(f"{label} must be a file below build/")
    if must_exist and not resolved.is_file():
        raise PreviewComparisonError(f"{label} is not a regular file: {path}")
    if not must_exist:
        if resolved.exists():
            raise PreviewComparisonError(f"refusing to overwrite existing output: {path}")
        if not resolved.parent.is_dir():
            raise PreviewComparisonError(f"{label} parent directory does not exist: {path.parent}")
    return resolved


def _load_reference(path: Path) -> Image.Image:
    try:
        with Image.open(path) as image:
            if image.format != "PNG" or image.mode not in {"RGB", "RGBA"}:
                raise PreviewComparisonError(
                    f"reference must be an RGB/RGBA PNG, got {image.format}/{image.mode}"
                )
            image.verify()
        with Image.open(path) as image:
            return image.convert("RGB")
    except (OSError, ValueError) as exc:
        if isinstance(exc, PreviewComparisonError):
            raise
        raise PreviewComparisonError(f"cannot read source screenshot: {exc}") from exc


def _load_preview(path: Path) -> Image.Image:
    try:
        with Image.open(path) as image:
            if image.format != "PPM" or image.mode != "RGB":
                raise PreviewComparisonError(
                    f"preview must be an RGB PPM file, got {image.format}/{image.mode}"
                )
            image.verify()
        with Image.open(path) as image:
            return image.convert("RGB")
    except (OSError, ValueError) as exc:
        if isinstance(exc, PreviewComparisonError):
            raise
        raise PreviewComparisonError(f"cannot read CPU preview: {exc}") from exc


def compare_remaster_preview(
    reference_path: Path,
    preview_path: Path,
    output_path: Path,
    repository_root: Path = Path("."),
) -> dict[str, object]:
    root = repository_root.resolve()
    reference_file = _path_under_build(root, reference_path, "source screenshot", must_exist=True)
    preview_file = _path_under_build(root, preview_path, "CPU preview", must_exist=True)
    output_file = _path_under_build(root, output_path, "comparison output", must_exist=False)

    reference = _load_reference(reference_file)
    preview = _load_preview(preview_file)
    ref_width, ref_height = reference.size
    out_width, out_height = preview.size
    if min(ref_width, ref_height, out_width, out_height) < 1:
        raise PreviewComparisonError("reference/preview dimensions must be positive")
    if out_width * out_height > MAX_PANEL_PIXELS:
        raise PreviewComparisonError("preview dimensions exceed the comparison pixel limit")
    if ref_width * out_height != ref_height * out_width:
        raise PreviewComparisonError(
            "reference and preview aspect ratios differ; resize/crop calibration is not inferred"
        )

    enlarged_reference = reference.resize(
        (out_width, out_height), resample=Image.Resampling.NEAREST
    )
    canvas = Image.new(
        "RGB",
        (out_width * 2 + GUTTER, out_height + HEADER_HEIGHT),
        (20, 23, 29),
    )
    draw = ImageDraw.Draw(canvas)
    font = ImageFont.load_default()
    draw.text((8, 9), "Original GBA capture (nearest)", fill=(238, 240, 244), font=font)
    draw.text((out_width + GUTTER + 8, 9), "Experimental CPU preview", fill=(238, 240, 244), font=font)
    canvas.paste(enlarged_reference, (0, HEADER_HEIGHT))
    canvas.paste(preview, (out_width + GUTTER, HEADER_HEIGHT))
    draw.rectangle(
        (out_width, HEADER_HEIGHT, out_width + GUTTER - 1, out_height + HEADER_HEIGHT - 1),
        fill=(72, 80, 92),
    )
    output_file.parent.mkdir(parents=True, exist_ok=True)
    try:
        canvas.save(output_file, format="PNG", optimize=True)
    except OSError as exc:
        raise PreviewComparisonError(f"could not write comparison image: {exc}") from exc

    return {
        "output": output_file.relative_to(root).as_posix(),
        "reference_size": [ref_width, ref_height],
        "preview_size": [out_width, out_height],
        "comparison_size": list(canvas.size),
        "resampling": "nearest",
    }


def parse_args(argv: Iterable[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", required=True, type=Path,
                        help="Original capture PNG under build/")
    parser.add_argument("--preview", required=True, type=Path,
                        help="CPU-rendered preview PPM under build/")
    parser.add_argument("--out", required=True, type=Path,
                        help="New comparison PNG under build/")
    parser.add_argument("--root", type=Path, default=Path("."),
                        help="Repository root")
    return parser.parse_args(argv)


def main(argv: Iterable[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        report = compare_remaster_preview(
            args.reference, args.preview, args.out, args.root
        )
    except (PreviewComparisonError, OSError) as exc:
        print(f"remaster preview comparison failed: {exc}", file=sys.stderr)
        return 2
    print(json.dumps(report, indent=2))
    print("PASS: source capture and CPU preview compared without stretching.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
