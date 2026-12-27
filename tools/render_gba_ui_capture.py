#!/usr/bin/env python3
"""Reconstruct tile-based GBA BG layers and regular OBJ sprites from a capture.

Input is produced by tools/capture_gba_ui_state.py. This diagnostic renderer
uses the captured BGR555 palette and live VRAM/OAM/IO values. It supports text
backgrounds in GBA modes 0 and 1 and non-affine tiled OBJ sprites. Affine BGs,
affine OBJ, bitmap modes, windows, blending, and exact PPU priority composition
are reported but are not guessed.

All output is local under build/ui-captures/<label>-rendered/.
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Any

try:
    from PIL import Image
except ImportError as exc:  # pragma: no cover - environment dependent
    raise SystemExit(
        "Pillow is required. Run: python -m pip install -r requirements-asset-audit.txt"
    ) from exc

SCREEN_W, SCREEN_H = 240, 160
VRAM_BYTES = 96 * 1024
OBJ_VRAM_BASE = 0x10000

OBJ_SIZES = {
    0: ((8, 8), (16, 16), (32, 32), (64, 64)),
    1: ((16, 8), (32, 8), (32, 16), (64, 32)),
    2: ((8, 16), (8, 32), (16, 32), (32, 64)),
}


def u16(data: bytes, offset: int) -> int:
    if offset < 0 or offset + 2 > len(data):
        raise ValueError(f"16-bit read outside buffer at 0x{offset:X}")
    return data[offset] | (data[offset + 1] << 8)


def bgr555(palette: bytes, index: int) -> tuple[int, int, int]:
    raw = u16(palette, index * 2)
    r = raw & 31
    g = (raw >> 5) & 31
    b = (raw >> 10) & 31
    return (r * 255 // 31, g * 255 // 31, b * 255 // 31)


def _screen_dimensions(size_code: int) -> tuple[int, int]:
    return ((256, 256), (512, 256), (256, 512), (512, 512))[size_code & 3]


def _screen_entry_offset(screen_base: int, map_x: int, map_y: int,
                         width_tiles: int, height_tiles: int) -> int:
    tile_x, tile_y = map_x // 8, map_y // 8
    blocks_wide = width_tiles // 32
    screen_block = (tile_x // 32) + (tile_y // 32) * blocks_wide
    in_block = (tile_y % 32) * 32 + (tile_x % 32)
    return screen_base + screen_block * 0x800 + in_block * 2


def render_text_bg(
    vram: bytes,
    palette: bytes,
    io: bytes,
    bg: int,
    width: int = SCREEN_W,
    height: int = SCREEN_H,
) -> tuple[Image.Image, dict[str, Any]]:
    """Render one GBA text/tile BG with live tilemap, scroll, flips and palette."""
    if bg not in range(4):
        raise ValueError("background index must be 0..3")
    if len(vram) != VRAM_BYTES or len(palette) < 512 or len(io) < 0x20:
        raise ValueError("capture region has an unexpected size")

    dispcnt = u16(io, 0x00)
    mode = dispcnt & 7
    if mode == 0:
        pass
    elif mode == 1 and bg <= 1:
        pass
    else:
        raise ValueError(f"BG{bg} is not a supported text background in display mode {mode}")

    bg_enabled = bool(dispcnt & (1 << (8 + bg)))
    control = u16(io, 0x08 + bg * 2)
    priority = control & 3
    char_base = ((control >> 2) & 3) * 0x4000
    color_8bpp = bool(control & (1 << 7))
    screen_base = ((control >> 8) & 31) * 0x800
    size_code = (control >> 14) & 3
    bg_width, bg_height = _screen_dimensions(size_code)
    hofs = u16(io, 0x10 + bg * 4) & 0x1FF
    vofs = u16(io, 0x12 + bg * 4) & 0x1FF
    bytes_per_tile = 64 if color_8bpp else 32

    rgba = bytearray(width * height * 4)
    if bg_enabled:
        for y in range(height):
            map_y = (y + vofs) % bg_height
            for x in range(width):
                map_x = (x + hofs) % bg_width
                entry_off = _screen_entry_offset(
                    screen_base, map_x, map_y, bg_width // 8, bg_height // 8
                )
                if entry_off + 2 > len(vram):
                    continue
                entry = u16(vram, entry_off)
                tile_number = entry & 0x03FF
                hflip = bool(entry & (1 << 10))
                vflip = bool(entry & (1 << 11))
                palette_bank = (entry >> 12) & 15
                px, py = map_x & 7, map_y & 7
                if hflip:
                    px = 7 - px
                if vflip:
                    py = 7 - py

                tile_off = char_base + tile_number * bytes_per_tile
                if color_8bpp:
                    pixel_off = tile_off + py * 8 + px
                    if pixel_off >= len(vram):
                        continue
                    color_index = vram[pixel_off]
                    palette_index = color_index
                else:
                    pixel_off = tile_off + py * 4 + px // 2
                    if pixel_off >= len(vram):
                        continue
                    packed = vram[pixel_off]
                    color_index = (packed >> 4) & 15 if px & 1 else packed & 15
                    palette_index = palette_bank * 16 + color_index

                # Tile index zero is transparent for a text BG.
                if color_index == 0:
                    continue
                r, g, b = bgr555(palette, palette_index)
                dst = (y * width + x) * 4
                rgba[dst:dst + 4] = bytes((r, g, b, 255))

    image = Image.frombytes("RGBA", (width, height), bytes(rgba))
    info = {
        "bg": bg,
        "enabled": bg_enabled,
        "mode": mode,
        "priority": priority,
        "color_depth": "8bpp" if color_8bpp else "4bpp",
        "char_base": f"0x{char_base:05X}",
        "screen_base": f"0x{screen_base:05X}",
        "screen_size": [bg_width, bg_height],
        "scroll": [hofs, vofs],
        "map_size_code": size_code,
    }
    return image, info


def _obj_dimensions(shape: int, size: int) -> tuple[int, int] | None:
    if shape not in OBJ_SIZES:
        return None
    return OBJ_SIZES[shape][size]


def render_obj_layer(
    vram: bytes,
    palette: bytes,
    oam: bytes,
    io: bytes,
    width: int = SCREEN_W,
    height: int = SCREEN_H,
) -> tuple[Image.Image, list[dict[str, Any]], int]:
    """Render regular (non-affine) tiled OBJ sprites into a separate layer."""
    if len(vram) != VRAM_BYTES or len(palette) < 1024 or len(oam) != 1024 or len(io) < 2:
        raise ValueError("capture region has an unexpected size")

    dispcnt = u16(io, 0)
    mapping_1d = bool(dispcnt & (1 << 6))
    canvas = Image.new("RGBA", (width, height), (0, 0, 0, 0))
    sprites: list[dict[str, Any]] = []
    affine_skipped = 0
    draw_items: list[tuple[int, int, Image.Image, int, int, dict[str, Any]]] = []

    for index in range(128):
        attr0 = u16(oam, index * 8)
        attr1 = u16(oam, index * 8 + 2)
        attr2 = u16(oam, index * 8 + 4)

        affine = bool(attr0 & (1 << 8))
        disabled = bool(attr1 & (1 << 9)) and not affine
        if disabled:
            continue
        if affine:
            affine_skipped += 1
            continue

        object_mode = (attr0 >> 10) & 3
        if object_mode in (2, 3):  # OBJ-window and prohibited mode aren't color sprites.
            continue

        shape = (attr0 >> 14) & 3
        size = (attr1 >> 14) & 3
        dimensions = _obj_dimensions(shape, size)
        if dimensions is None:
            continue
        sprite_w, sprite_h = dimensions
        color_8bpp = bool(attr0 & (1 << 13))
        obj_tile_stride = 2 if color_8bpp else 1
        tile_number = attr2 & 0x03FF
        if color_8bpp:
            tile_number &= ~1
        priority = (attr2 >> 10) & 3
        palette_bank = (attr2 >> 12) & 15
        x = attr1 & 0x01FF
        if x >= 256:
            x -= 512
        y = attr0 & 0x00FF
        if y >= 160:
            y -= 256
        hflip = bool(attr1 & (1 << 12))
        vflip = bool(attr1 & (1 << 13))
        tiles_per_row = sprite_w // 8

        rgba = bytearray(sprite_w * sprite_h * 4)
        visible_pixels = 0
        for py in range(sprite_h):
            for px in range(sprite_w):
                sx = sprite_w - 1 - px if hflip else px
                sy = sprite_h - 1 - py if vflip else py
                tile_x, tile_y = sx // 8, sy // 8
                if mapping_1d:
                    obj_tile = tile_number + (tile_y * tiles_per_row + tile_x) * obj_tile_stride
                else:
                    obj_tile = tile_number + tile_y * 32 + tile_x * obj_tile_stride
                # OAM tile numbers are in 32-byte units. An 8bpp tile consumes
                # two consecutive units; its tile number is therefore even.
                tile_off = OBJ_VRAM_BASE + obj_tile * 32
                in_tile = (sy & 7) * 8 + (sx & 7)
                if color_8bpp:
                    src = tile_off + in_tile
                    if src >= len(vram):
                        continue
                    color_index = vram[src]
                    palette_index = 256 + color_index
                else:
                    src = tile_off + in_tile // 2
                    if src >= len(vram):
                        continue
                    packed = vram[src]
                    color_index = (packed >> 4) & 15 if in_tile & 1 else packed & 15
                    palette_index = 256 + palette_bank * 16 + color_index

                if color_index == 0:
                    continue
                r, g, b = bgr555(palette, palette_index)
                dst = (py * sprite_w + px) * 4
                rgba[dst:dst + 4] = bytes((r, g, b, 255))
                visible_pixels += 1

        if visible_pixels == 0:
            continue
        sprite_image = Image.frombytes("RGBA", (sprite_w, sprite_h), bytes(rgba))
        info = {
            "oam_index": index,
            "x": x,
            "y": y,
            "width": sprite_w,
            "height": sprite_h,
            "priority": priority,
            "tile_number": tile_number,
            "color_depth": "8bpp" if color_8bpp else "4bpp",
            "palette_bank": palette_bank if not color_8bpp else None,
            "object_mode": object_mode,
            "hflip": hflip,
            "vflip": vflip,
            "visible_pixels": visible_pixels,
        }
        sprites.append(info)
        # Higher numeric priority is drawn first (behind). On a tie, larger
        # OAM index is drawn first so lower OAM indices remain in front.
        draw_items.append((priority, index, sprite_image, x, y, info))

    # Higher priority numbers and higher OAM indices are drawn first (behind).
    # Lower priority numbers and lower OAM indices therefore remain on top.
    for _, _, sprite_image, x, y, _ in sorted(draw_items, key=lambda item: (-item[0], -item[1])):
        canvas.alpha_composite(sprite_image, (x, y))

    return canvas, sprites, affine_skipped


def load_capture(manifest_path: Path) -> tuple[dict[str, Any], dict[str, bytes]]:
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    root = manifest_path.parent
    regions: dict[str, bytes] = {}
    for name, info in manifest.get("regions", {}).items():
        filename = info.get("file")
        if not isinstance(filename, str):
            raise ValueError(f"capture manifest is missing a filename for {name}")
        data = (root / filename).read_bytes()
        expected = info.get("bytes")
        if not isinstance(expected, int) or len(data) != expected:
            raise ValueError(f"capture region {name} has an unexpected size")
        regions[name] = data
    return manifest, regions


def render_capture(manifest_path: Path, out_dir: Path, scale: int = 3) -> dict[str, Any]:
    manifest, regions = load_capture(manifest_path)
    for name in ("vram", "palette", "oam", "io"):
        if name not in regions:
            raise ValueError(f"capture does not include required region {name}")

    vram, palette, oam, io = (
        regions["vram"], regions["palette"], regions["oam"], regions["io"]
    )
    dispcnt = u16(io, 0)
    mode = dispcnt & 7
    if mode == 0:
        bg_candidates = (0, 1, 2, 3)
    elif mode == 1:
        bg_candidates = (0, 1)
    else:
        bg_candidates = ()

    out_dir.mkdir(parents=True, exist_ok=True)
    label = manifest.get("label", manifest_path.stem)
    layer_images: dict[int, Image.Image] = {}
    bg_info: list[dict[str, Any]] = []
    unsupported = []

    for bg in bg_candidates:
        if not (dispcnt & (1 << (8 + bg))):
            continue
        try:
            image, info = render_text_bg(vram, palette, io, bg)
            layer_images[bg] = image
            bg_info.append(info)
            image.resize((SCREEN_W * scale, SCREEN_H * scale), Image.Resampling.NEAREST).save(
                out_dir / f"{label}.bg{bg}.png"
            )
        except ValueError as exc:
            unsupported.append({"layer": f"BG{bg}", "reason": str(exc)})

    composite = Image.new("RGBA", (SCREEN_W, SCREEN_H), (0, 0, 0, 0))
    for bg, image in sorted(
        layer_images.items(),
        key=lambda item: (
            -int(next(info["priority"] for info in bg_info if info["bg"] == item[0])),
            -item[0],
        ),
        reverse=False,
    ):
        composite.alpha_composite(image)
    composite.resize((SCREEN_W * scale, SCREEN_H * scale), Image.Resampling.NEAREST).save(
        out_dir / f"{label}.bg-composite-approx.png"
    )

    obj_layer, sprites, affine_skipped = render_obj_layer(vram, palette, oam, io)
    obj_layer.resize((SCREEN_W * scale, SCREEN_H * scale), Image.Resampling.NEAREST).save(
        out_dir / f"{label}.obj-layer.png"
    )

    try:
        ppu = manifest.get("runtime_state", {}).get("ppu")
        if ppu is None:
            raise ValueError("no ppu_state was recorded")
    except AttributeError:
        ppu = None

    result = {
        "format_version": 1,
        "label": label,
        "source_capture": manifest_path.name,
        "display_mode": mode,
        "dispcnt": f"0x{dispcnt:04X}",
        "backgrounds": bg_info,
        "sprites": sprites,
        "affine_sprites_skipped": affine_skipped,
        "unsupported_layers": unsupported,
        "limitations": [
            "BG composite is approximate and does not apply WIN0/WIN1, mosaic, blending, or exact PPU inter-layer priority rules.",
            "Affine backgrounds and affine OBJ are not rendered by this diagnostic tool.",
            "Bitmap display modes are not rendered as tile backgrounds.",
            "Use the original captured screenshot as the authoritative visual reference.",
        ],
        "runtime_ppu_state_available": ppu is not None,
    }
    (out_dir / f"{label}.render.json").write_text(
        json.dumps(result, indent=2) + "\n", encoding="utf-8"
    )
    return result


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path, help="Capture JSON manifest from capture_gba_ui_state.py")
    parser.add_argument("--out", type=Path, help="Output directory; default is <capture-label>-rendered")
    parser.add_argument("--scale", type=int, default=3, help="Nearest-neighbour output scale")
    args = parser.parse_args(argv)
    if args.scale < 1 or args.scale > 8:
        parser.error("--scale must be between 1 and 8")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        manifest = json.loads(args.capture.read_text(encoding="utf-8"))
        label = str(manifest.get("label", args.capture.stem))
        out = args.out or (args.capture.parent / f"{label}-rendered")
        result = render_capture(args.capture, out, args.scale)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"capture render failed: {exc}", file=sys.stderr)
        return 2

    print(
        f"Rendered {result['label']}: "
        f"{len(result['backgrounds'])} text BG layers, "
        f"{len(result['sprites'])} regular OBJ sprites."
    )
    print(f"Local render manifest: {out / (result['label'] + '.render.json')}")
    print("Original screenshot remains the authoritative reference.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
