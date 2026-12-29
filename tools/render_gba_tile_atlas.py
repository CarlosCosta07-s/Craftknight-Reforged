#!/usr/bin/env python3
"""Render resource-aware CG4/CG8 tile previews from a local asset-audit index.

Version-2 indexes render the actual character tile sections with their BGR555
palette data. A selected CG4 palette bank is a diagnostic view, not a complete
screen reconstruction; map pairing, OAM grouping, flips, priority and live
scene usage still require runtime evidence.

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
from typing import Iterable, Sequence

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError as exc:  # pragma: no cover - environment dependent
    raise SystemExit(
        "Pillow is required for tile previews. Run: "
        "python -m pip install -r requirements-asset-audit.txt"
    ) from exc


RESOURCE_HEADER_SIZE = 32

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
    palette_rgb: Sequence[tuple[int, int, int]] | None = None,
) -> Image.Image:
    """Render sequential 8x8 tiles, optionally using the resource's BGR555 palette."""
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
                pixels[target:target + 8] = indices[start:start + 8]
    else:
        indices = raw[:tile_count * 64]
        for tile in range(tile_count):
            tx, ty = (tile % tile_columns) * 8, (tile // tile_columns) * 8
            source = tile * 64
            for y in range(8):
                target = (ty + y) * width + tx
                start = source + y * 8
                pixels[target:target + 8] = indices[start:start + 8]

    if palette_rgb is not None:
        required_colours = 16 if mode == "4bpp" else 256
        if len(palette_rgb) != required_colours:
            raise ValueError(
                f"{mode} palette must contain exactly {required_colours} colours"
            )
        image = Image.frombytes("P", (width, height), bytes(pixels))
        flat_palette: list[int] = []
        for red, green, blue in palette_rgb:
            flat_palette.extend((red, green, blue))
        flat_palette.extend([0] * (768 - len(flat_palette)))
        image.putpalette(flat_palette)
        image = image.convert("RGB")
    else:
        image = Image.frombytes("L", (width, height), bytes(pixels))
        if mode == "4bpp":
            image = image.point(lambda value: value * 17)
        image = image.convert("RGB")

    return image.resize(
        (width * scale, height * scale), Image.Resampling.NEAREST
    )


def decode_bgr555_palette(raw: bytes) -> list[tuple[int, int, int]]:
    """Decode little-endian GBA BGR555 colour words into RGB888."""
    if len(raw) == 0 or len(raw) % 2:
        raise ValueError("BGR555 palette data must contain complete halfwords")
    colours: list[tuple[int, int, int]] = []
    for offset in range(0, len(raw), 2):
        word = raw[offset] | (raw[offset + 1] << 8)
        red = word & 0x1F
        green = (word >> 5) & 0x1F
        blue = (word >> 10) & 0x1F
        colours.append((
            (red * 255 + 15) // 31,
            (green * 255 + 15) // 31,
            (blue * 255 + 15) // 31,
        ))
    return colours


def extract_resource_palette(
    raw: bytes,
    resource: dict[str, object],
    mode: str,
    palette_bank: int = 0,
) -> list[tuple[int, int, int]]:
    """Read one CG4 palette bank or the complete CG8 palette from a resource."""
    if palette_bank < 0:
        raise ValueError("palette bank cannot be negative")
    palette_offset = resource.get("palette_offset")
    palette_size = resource.get("palette_data_size")
    if not isinstance(palette_offset, int) or not isinstance(palette_size, int):
        raise ValueError("resource has no validated palette range")
    if palette_offset < 0 or palette_size < 0 or palette_offset + palette_size > len(raw):
        raise ValueError("resource palette range exceeds the decoded block")

    if mode == "4bpp":
        bytes_per_bank = 16 * 2
        bank_count = palette_size // bytes_per_bank
        if palette_size % bytes_per_bank or palette_bank >= bank_count:
            raise ValueError("requested 4bpp palette bank is unavailable")
        start = palette_offset + palette_bank * bytes_per_bank
        palette_data = raw[start:start + bytes_per_bank]
    elif mode == "8bpp":
        if palette_bank != 0:
            raise ValueError("8bpp CG resources contain one 256-colour palette")
        if palette_size != 256 * 2:
            raise ValueError("8bpp CG palette must contain 256 BGR555 colours")
        palette_data = raw[palette_offset:palette_offset + palette_size]
    else:
        raise ValueError("mode must be '4bpp' or '8bpp'")
    return decode_bgr555_palette(palette_data)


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
    version = index.get("format_version")
    if version not in (1, 2):
        raise ValueError("unsupported asset index format")
    records = index.get("blocks")
    if not isinstance(records, list):
        raise ValueError("asset index has no blocks array")
    if mode not in {"4bpp", "8bpp"}:
        raise ValueError("mode must be '4bpp' or '8bpp'")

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

        resource = record.get("resource")
        candidate_size = expanded
        if version == 2:
            if not isinstance(resource, dict):
                continue
            if resource.get("container_family") != "character-graphics":
                continue
            if resource.get("container_header_valid") is not True:
                continue
            if resource.get("bits_per_pixel") != (4 if mode == "4bpp" else 8):
                continue
            candidate_size = resource.get("tile_data_size", 0)
            tile_count = resource.get("tile_count", 0)
            if not isinstance(candidate_size, int) or not isinstance(tile_count, int):
                continue
            if candidate_size != tile_count * aligned:
                continue
        if candidate_size < min_bytes or candidate_size > max_bytes or candidate_size % aligned:
            continue

        raw_path = blocks_dir / f"rom_{offset:06X}_{expanded:06X}.bin"
        if not raw_path.is_file():
            continue
        if not isinstance(xrefs, list):
            xrefs = []
        item: dict[str, object] = {
            "offset": offset,
            "expanded_size": expanded,
            "compressed_size": compressed,
            "xrefs": xrefs,
            "path": raw_path,
            "sha1": record.get("sha1", ""),
        }
        if isinstance(resource, dict):
            item["resource"] = resource
        candidates.append(item)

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
    palette_bank: int = 0,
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
            resource = item.get("resource")
            selected_palette_bank = palette_bank if mode == "4bpp" else 0
            preview_source = raw
            palette_rgb = None
            preview_tile_limit = max_tiles
            if isinstance(resource, dict):
                tile_offset = resource.get("tile_data_offset", RESOURCE_HEADER_SIZE)
                tile_size = resource.get("tile_data_size")
                tile_count = resource.get("tile_count")
                if not isinstance(tile_offset, int) or not isinstance(tile_size, int):
                    raise ValueError("invalid character-graphics tile range")
                if not isinstance(tile_count, int) or tile_count <= 0:
                    raise ValueError("invalid character-graphics tile count")
                if tile_offset < 0 or tile_size < 0 or tile_offset + tile_size > len(raw):
                    raise ValueError("character-graphics tile range exceeds the decoded block")
                preview_source = raw[tile_offset:tile_offset + tile_size]
                palette_rgb = extract_resource_palette(
                    raw, resource, mode, selected_palette_bank
                )
                preview_tile_limit = min(max_tiles, tile_count)

            preview = tile_preview(
                preview_source, mode, tile_columns, preview_tile_limit, scale,
                palette_rgb=palette_rgb,
            )
            x = margin + (local_index % sheet_columns) * (cell_w + gutter)
            y = margin + (local_index // sheet_columns) * (cell_h + gutter)
            sheet.paste(preview, (x, y))
            offset = int(item["offset"])
            label1 = f"ROM {offset:06X}   {int(item['expanded_size']):,} bytes"
            if isinstance(resource, dict):
                label2 = (
                    f"{resource.get('container_magic')} · "
                    f"{int(resource.get('tile_count', 0)):,} tiles · "
                    f"palette {selected_palette_bank}"
                )
            else:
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
                "palette_bank": selected_palette_bank,
                "container_magic": resource.get("container_magic") if isinstance(resource, dict) else None,
            })

        filename = f"{mode}_contact_{page:03d}.png"
        sheet.save(out_dir / filename, optimize=True)
        sheet_records.append({
            "file": f"{mode}/{filename}",
            "mode": mode,
            "palette_bank": palette_bank if mode == "4bpp" else 0,
            "items": page_items,
        })

    return sheet_records


def write_report(
    out_dir: Path,
    source_rom: dict[str, object],
    sheet_records: list[dict[str, object]],
    counts: dict[str, int],
    palette_bank: int = 0,
) -> None:
    payload = {
        "format_version": 2,
        "source_rom": source_rom,
        "preview_counts": counts,
        "palette_note": (
            "Format-v2 CG4/CG8 resources are rendered from their actual tile-data "
            "and BGR555 palette sections. CG4 uses the selected palette bank; CG8 "
            "uses its single 256-colour palette. This does not infer SC screen-map "
            "pairing, tile priority, OAM grouping, animation, or live scene usage."
        ),
        "selected_4bpp_palette_bank": palette_bank,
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
                "compressed {compressed:,} · {refs} pointer-like matches</li>".format(
                    offset=html.escape(item["rom_offset"]),
                    size=int(item["expanded_size"]),
                    compressed=int(item["compressed_size"]),
                    refs=len(item["xrefs"]),
                )
            )
        sections.append(
            "<section><h2>{mode} · {file} · palette bank {bank}</h2><img src=\"{file}\" "
            "alt=\"{mode} colour tile contact sheet\"><ul>{items}</ul></section>".format(
                mode=html.escape(sheet["mode"]),
                file=html.escape(sheet["file"]),
                bank=int(sheet.get("palette_bank", 0)),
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
<p class="note">These colour previews decode CG4/CG8 tile and palette sections.
CG4 shows only the selected palette bank. Scene-map pairing, tile priority,
OAM grouping, animation and actual screen usage remain unverified.</p>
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
    parser.add_argument("--palette-bank", type=int, default=0,
                        help="CG4 palette bank for the colour preview (default: 0)")
    parser.add_argument("--sheet-columns", type=int, default=3)
    parser.add_argument("--sheet-rows", type=int, default=3)
    return parser.parse_args(argv)


def main(argv: Iterable[str] | None = None) -> int:
    args = parse_args(argv)
    if min(args.min_bytes, args.max_bytes, args.max_candidates, args.tile_columns,
           args.max_tiles, args.scale, args.sheet_columns, args.sheet_rows) < 1 or args.palette_bank < 0:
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
                args.palette_bank,
            ))
        write_report(args.out, source_rom, all_sheets, counts, args.palette_bank)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"asset preview failed: {exc}", file=sys.stderr)
        return 2

    print(f"Rendered candidates: {counts}")
    print(f"Local report: {args.out / 'index.html'}")
    print(f"CG4 palette bank: {args.palette_bank}; scene pairing and screen usage remain unverified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
