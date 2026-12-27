#!/usr/bin/env python3
"""Render local, grayscale tile atlases from a Craftknight asset-audit index.

This is a triage aid, not a palette-aware game screenshot renderer. Tile bytes
are visualized in 4bpp and 8bpp interpretations; the correct VRAM palette,
tilemap order, flips, priority, and screen usage still require runtime evidence.

Requires Pillow:
    python -m pip install -r requirements-asset-audit.txt

Example:
    python tools/render_gba_tile_atlas.py \
        --index build/asset-audit/index.json \
        --blocks build/asset-audit/blocks \
        --out build/asset-audit/previews
"""
from __future__ import annotations

import argparse
import html
import json
import math
import re
import sys
from pathlib import Path
from typing import Iterable

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError as exc:  # pragma: no cover - environment dependent
    raise SystemExit(
        "Pillow is required for tile previews. Run: "
        "python -m pip install -r requirements-asset-audit.txt"
    ) from exc


OFFSET_RE = re.compile(r"^0x([0-9A-Fa-f]{1,8})$")


def unpack_4bpp(raw: bytes) -> bytes:
    """Expand GBA 4bpp tile bytes to one 0..15 index per pixel."""
    pixels = bytearray(len(raw) * 2)
    for i, value in enumerate(raw):
        pixels[i * 2] = value & 0x0F
        pixels[i * 2 + 1] = value >> 4
    return bytes(pixels)


def tile_preview(
    raw: bytes,
    mode: str,
    tile_columns: int = 16,
    max_tiles: int = 256,
    scale: int = 2,
) -> Image.Image:
    """Render sequential 8x8 tiles in a grayscale diagnostic palette."""
    if mode not in {"4bpp", "8bpp"}:
        raise ValueError("mode must be '4bpp' or '8bpp'")
    bytes_per_tile = 32 if mode == "4bpp" else 64
    if len(raw) % bytes_per_tile:
        raise ValueError(f"block size is not aligned to {mode} tiles")
    if tile_columns < 1 or max_tiles < 1 or scale < 1:
        raise ValueError("tile_columns, max_tiles, and scale must be positive")

    tile_count = min(len(raw) // bytes_per_tile, max_tiles)
    if tile_count == 0:
        raise ValueError("block does not contain a complete tile")

    rows = math.ceil(tile_count / tile_columns)
    width, height = tile_columns * 8, rows * 8
    pixels = bytearray(width * height)

    if mode == "4bpp":
        indices = unpack_4bpp(raw[:tile_count * 32])
        for tile in range(tile_count):
            tx, ty = (tile % tile_columns) * 8, (tile // tile_columns) * 8
            source = tile * 64
            for y in range(8):
                target = (ty + y) * width + tx
                start = source + y * 8
                pixels[target:target + 8] = bytes(
                    value * 17 for value in indices[start:start + 8]
                )
    else:
        indices = raw[:tile_count * 64]
        for tile in range(tile_count):
            tx, ty = (tile % tile_columns) * 8, (tile // tile_columns) * 8
            source = tile * 64
            for y in range(8):
                target = (ty + y) * width + tx
                start = source + y * 8
                pixels[target:target + 8] = indices[start:start + 8]

    image = Image.frombytes("L", (width, height), bytes(pixels))
    return image.resize((width * scale, height * scale), Image.Resampling.NEAREST).convert("RGB")


def parse_offset(value: object) -> int:
    if not isinstance(value, str):
        raise ValueError(f"invalid ROM offset: {value!r}")
    match = OFFSET_RE.fullmatch(value)
    if not match:
        raise ValueError(f"invalid ROM offset: {value!r}")
    return int(match.group(1), 16)


def load_candidates(
    index_path: Path,
    blocks_dir: Path,
    mode: str,
    min_bytes: int,
    max_bytes: int,
    max_candidates: int,
) -> list[dict[str, object]]:
    index = json.loads(index_path.read_text(encoding="utf-8"))
    if index.get("format_version") != 1:
        raise ValueError("unsupported asset index format")
    records = index.get("blocks")
    if not isinstance(records, list):
        raise ValueError("asset index has no blocks array")

    aligned = 32 if mode == "4bpp" else 64
    candidates: list[dict[str, object]] = []
    for record in records:
        if not isinstance(record, dict):
            continue
        offset = parse_offset(record.get("rom_offset"))
        expanded = record.get("expanded_size")
        compressed = record.get("compressed_size")
        xrefs = record.get("xrefs", [])
        if not isinstance(expanded, int) or not isinstance(compressed, int):
            continue
        if expanded < min_bytes or expanded > max_bytes or expanded % aligned:
            continue
        raw_path = blocks_dir / f"rom_{offset:06X}_{expanded:06X}.bin"
        if not raw_path.is_file():
            continue
        if not isinstance(xrefs, list):
            xrefs = []
        candidates.append({
            "offset": offset,
            "expanded_size": expanded,
            "compressed_size": compressed,
            "xrefs": xrefs,
            "path": raw_path,
            "sha1": record.get("sha1", ""),
        })

    candidates.sort(
        key=lambda item: (
            len(item["xrefs"]),
            item["expanded_size"],
            -item["offset"],
        ),
        reverse=True,
    )
    return candidates[:max_candidates]


def render_sheets(
    candidates: list[dict[str, object]],
    mode: str,
    out_dir: Path,
    tile_columns: int,
    max_tiles: int,
    scale: int,
    sheet_columns: int,
    sheet_rows: int,
) -> list[dict[str, object]]:
    out_dir.mkdir(parents=True, exist_ok=True)
    per_sheet = sheet_columns * sheet_rows
    sheet_records: list[dict[str, object]] = []
    font = ImageFont.load_default()

    for start in range(0, len(candidates), per_sheet):
        page = start // per_sheet + 1
        subset = candidates[start:start + per_sheet]
        tiles_w = tile_columns * 8 * scale
        tiles_h = math.ceil(max_tiles / tile_columns) * 8 * scale
        cell_w, cell_h = tiles_w, tiles_h + 42
        gutter, margin = 12, 12
        sheet_w = margin * 2 + sheet_columns * cell_w + (sheet_columns - 1) * gutter
        sheet_h = margin * 2 + sheet_rows * cell_h + (sheet_rows - 1) * gutter
        sheet = Image.new("RGB", (sheet_w, sheet_h), (24, 27, 34))
        draw = ImageDraw.Draw(sheet)
        page_items = []

        for local_index, item in enumerate(subset):
            raw = Path(item["path"]).read_bytes()
            preview = tile_preview(raw, mode, tile_columns, max_tiles, scale)
            x = margin + (local_index % sheet_columns) * (cell_w + gutter)
            y = margin + (local_index // sheet_columns) * (cell_h + gutter)
            sheet.paste(preview, (x, y))
            offset = int(item["offset"])
            label1 = f"ROM {offset:06X}   {int(item['expanded_size']):,} bytes"
            label2 = f"compressed {int(item['compressed_size']):,}   xrefs {len(item['xrefs'])}"
            draw.text((x, y + tiles_h + 4), label1, fill=(245, 245, 245), font=font)
            draw.text((x, y + tiles_h + 18), label2, fill=(175, 185, 198), font=font)
            page_items.append({
                "rom_offset": f"0x{offset:06X}",
                "expanded_size": item["expanded_size"],
                "compressed_size": item["compressed_size"],
                "xrefs": item["xrefs"],
                "sha1": item["sha1"],
                "source_block": Path(item["path"]).name,
                "preview_cell": local_index,
            })

        filename = f"{mode}_contact_{page:03d}.png"
        sheet.save(out_dir / filename, optimize=True)
        sheet_records.append({
            "file": f"{mode}/{filename}",
            "mode": mode,
            "items": page_items,
        })

    return sheet_records


def write_report(
    out_dir: Path,
    source_rom: dict[str, object],
    sheet_records: list[dict[str, object]],
    counts: dict[str, int],
) -> None:
    payload = {
        "format_version": 1,
        "source_rom": source_rom,
        "preview_counts": counts,
        "palette_note": (
            "Grayscale diagnostic only. Correct GBA BGR555 palettes, palette "
            "banks, tilemap ordering, flips, priority, OAM, and actual scene "
            "usage are not inferred by this report."
        ),
        "sheets": sheet_records,
    }
    (out_dir / "preview_index.json").write_text(
        json.dumps(payload, indent=2) + "\n", encoding="utf-8"
    )

    sections = []
    for sheet in sheet_records:
        cards = []
        for item in sheet["items"]:
            cards.append(
                "<li><strong>{offset}</strong> · {size:,} bytes · "
                "compressed {compressed:,} · {refs} pointer refs</li>".format(
                    offset=html.escape(item["rom_offset"]),
                    size=int(item["expanded_size"]),
                    compressed=int(item["compressed_size"]),
                    refs=len(item["xrefs"]),
                )
            )
        sections.append(
            "<section><h2>{mode} · {file}</h2><img src=\"{file}\" "
            "alt=\"{mode} tile contact sheet\"><ul>{items}</ul></section>".format(
                mode=html.escape(sheet["mode"]),
                file=html.escape(sheet["file"]),
                items="".join(cards),
            )
        )

    page = """<!doctype html>
<html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Craftknight local asset triage</title>
<style>
body{margin:2rem;background:#171a21;color:#e8edf4;font:15px system-ui}
h1,h2{font-weight:650}section{margin:2rem 0;padding:1rem;background:#222833;
border:1px solid #3a4554;border-radius:8px}img{max-width:100%;height:auto;
image-rendering:pixelated}li{margin:.25rem 0;color:#bac5d3}
.note{max-width:70rem;color:#f2ce82}
</style>
<h1>Craftknight-Reforged · local asset triage</h1>
<p class="note">These are grayscale tile interpretations, not approved final
assets. Do not import them into the game UI until their palette, tilemap,
sprite grouping, and screen usage have been verified.</p>
""" + "\n".join(sections) + "\n</html>\n"
    (out_dir / "index.html").write_text(page, encoding="utf-8")


def parse_args(argv: Iterable[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--index", required=True, type=Path, help="Scanner index.json")
    parser.add_argument("--blocks", required=True, type=Path, help="Decoded block directory")
    parser.add_argument("--out", required=True, type=Path, help="Local preview output directory")
    parser.add_argument("--mode", choices=("4bpp", "8bpp", "both"), default="both")
    parser.add_argument("--min-bytes", type=int, default=256)
    parser.add_argument("--max-bytes", type=int, default=65536)
    parser.add_argument("--max-candidates", type=int, default=900)
    parser.add_argument("--tile-columns", type=int, default=16)
    parser.add_argument("--max-tiles", type=int, default=256)
    parser.add_argument("--scale", type=int, default=2)
    parser.add_argument("--sheet-columns", type=int, default=3)
    parser.add_argument("--sheet-rows", type=int, default=3)
    return parser.parse_args(argv)


def main(argv: Iterable[str] | None = None) -> int:
    args = parse_args(argv)
    if min(args.min_bytes, args.max_bytes, args.max_candidates, args.tile_columns,
           args.max_tiles, args.scale, args.sheet_columns, args.sheet_rows) < 1:
        raise SystemExit("all numeric options must be positive")
    if args.min_bytes > args.max_bytes:
        raise SystemExit("--min-bytes cannot exceed --max-bytes")

    try:
        index = json.loads(args.index.read_text(encoding="utf-8"))
        source_rom = index.get("source_rom", {})
        modes = ("4bpp", "8bpp") if args.mode == "both" else (args.mode,)
        all_sheets = []
        counts = {}
        for mode in modes:
            candidates = load_candidates(
                args.index, args.blocks, mode, args.min_bytes,
                args.max_bytes, args.max_candidates,
            )
            counts[mode] = len(candidates)
            all_sheets.extend(render_sheets(
                candidates, mode, args.out / mode, args.tile_columns,
                args.max_tiles, args.scale, args.sheet_columns, args.sheet_rows,
            ))
        write_report(args.out, source_rom, all_sheets, counts)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"asset preview failed: {exc}", file=sys.stderr)
        return 2

    print(f"Rendered candidates: {counts}")
    print(f"Local report: {args.out / 'index.html'}")
    print("Previews are diagnostic only; palette and menu usage are not inferred.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
