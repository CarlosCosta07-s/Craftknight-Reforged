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
import struct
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


def _decode_bg_tile(
    vram: bytes,
    palette: bytes,
    char_base: int,
    tile_number: int,
    color_8bpp: bool,
    palette_bank: int,
) -> Image.Image | None:
    """Decode one unflipped 8x8 BG tile with its exact captured palette."""
    bytes_per_tile = 64 if color_8bpp else 32
    tile_offset = char_base + tile_number * bytes_per_tile
    if tile_offset < 0 or tile_offset + bytes_per_tile > len(vram):
        return None

    rgba = bytearray(8 * 8 * 4)
    visible = False
    for y in range(8):
        for x in range(8):
            if color_8bpp:
                color_index = vram[tile_offset + y * 8 + x]
                palette_index = color_index
            else:
                packed = vram[tile_offset + y * 4 + x // 2]
                color_index = (packed >> 4) & 15 if x & 1 else packed & 15
                palette_index = palette_bank * 16 + color_index
            # GBA text BG color index zero is transparent.
            if color_index == 0:
                continue
            r, g, b = bgr555(palette, palette_index)
            dst = (y * 8 + x) * 4
            rgba[dst:dst + 4] = bytes((r, g, b, 255))
            visible = True
    if not visible:
        return None
    return Image.frombytes("RGBA", (8, 8), bytes(rgba))


def render_text_bg(
    vram: bytes,
    palette: bytes,
    io: bytes,
    bg: int,
    width: int = SCREEN_W,
    height: int = SCREEN_H,
    tile_texture_dir: Path | None = None,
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
    used_tile_numbers: set[int] = set()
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
                used_tile_numbers.add(tile_number)
                r, g, b = bgr555(palette, palette_index)
                dst = (y * width + x) * 4
                rgba[dst:dst + 4] = bytes((r, g, b, 255))

    tilemap_info: dict[str, Any] | None = None
    tile_texture_records: list[dict[str, Any]] = []
    if tile_texture_dir is not None and bg_enabled:
        tile_texture_dir.mkdir(parents=True, exist_ok=True)
        cell_records: list[dict[str, Any]] = []
        decoded_tiles: dict[tuple[int, int], Image.Image | None] = {}
        texture_names: dict[tuple[int, int], str] = {}
        usage_counts: dict[tuple[int, int], int] = {}

        # Export the hardware BG tilemap, not just the 240x160 camera crop.
        # This is still the currently loaded VRAM map/ring buffer, not proof of
        # the game's complete world map; scroll and dimensions stay explicit.
        for tile_y in range(bg_height // 8):
            for tile_x in range(bg_width // 8):
                map_x = tile_x * 8
                map_y = tile_y * 8
                entry_off = _screen_entry_offset(
                    screen_base, map_x, map_y, bg_width // 8, bg_height // 8
                )
                if entry_off + 2 > len(vram):
                    raise ValueError(f"BG{bg} tilemap entry is outside captured VRAM")
                entry = u16(vram, entry_off)
                tile_number = entry & 0x03FF
                hflip = bool(entry & (1 << 10))
                vflip = bool(entry & (1 << 11))
                palette_bank = (entry >> 12) & 15 if not color_8bpp else 255
                key = (tile_number, palette_bank)
                if key not in decoded_tiles:
                    decoded_tiles[key] = _decode_bg_tile(
                        vram, palette, char_base, tile_number,
                        color_8bpp, palette_bank if not color_8bpp else 0,
                    )
                tile_image = decoded_tiles[key]
                texture_file = None
                asset_id = None
                if tile_image is not None:
                    tile_numbers_in_use = used_tile_numbers
                    tile_numbers_in_use.add(tile_number)
                    usage_counts[key] = usage_counts.get(key, 0) + 1
                    filename = (
                        f"bg{bg}-tile-{tile_number:04d}-palette-{palette_bank:02d}.png"
                    )
                    texture_file = f"{tile_texture_dir.name}/{filename}"
                    asset_id = f"bg{bg}_tile_{tile_number:04d}_pal_{palette_bank:02d}"
                    texture_names[key] = texture_file
                cell_records.append({
                    "cell_x": tile_x,
                    "cell_y": tile_y,
                    "tile_number": tile_number,
                    "palette_bank": palette_bank,
                    "hflip": hflip,
                    "vflip": vflip,
                    "asset_id": asset_id,
                    "texture_file": texture_file,
                })

        for key, tile_image in decoded_tiles.items():
            if tile_image is None:
                continue
            filename = texture_names[key].split("/", 1)[1]
            tile_image.save(tile_texture_dir / filename, format="PNG")
            tile_number, palette_bank = key
            tile_texture_records.append({
                "asset_id": f"bg{bg}_tile_{tile_number:04d}_pal_{palette_bank:02d}",
                "tile_number": tile_number,
                "palette_bank": palette_bank,
                "color_depth": "8bpp" if color_8bpp else "4bpp",
                "file": texture_names[key],
                "width": 8,
                "height": 8,
                "usage_count": usage_counts.get(key, 0),
            })
        tile_texture_records.sort(
            key=lambda item: (item["tile_number"], item["palette_bank"])
        )
        tilemap_info = {
            "priority": priority,
            "width_tiles": bg_width // 8,
            "height_tiles": bg_height // 8,
            "scroll": [hofs, vofs],
            "char_base": f"0x{char_base:05X}",
            "screen_base": f"0x{screen_base:05X}",
            "color_depth": "8bpp" if color_8bpp else "4bpp",
            "cells": cell_records,
        }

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
        "tile_numbers": sorted(used_tile_numbers),
    }
    if tilemap_info is not None:
        info["tilemap"] = tilemap_info
        info["tile_textures"] = tile_texture_records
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
    catalog_path: Path | None = None,
    sprite_texture_dir: Path | None = None,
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
    catalog_items: list[tuple[dict[str, Any], Image.Image]] = []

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
                # Decode the unflipped source texture. OAM flip flags are kept
                # as metadata and applied later by the remaster's UV mapping.
                sx = px
                sy = py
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
        source_texture = Image.frombytes("RGBA", (sprite_w, sprite_h), bytes(rgba))
        sprite_image = source_texture
        if hflip:
            sprite_image = sprite_image.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        if vflip:
            sprite_image = sprite_image.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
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
            "screen_foot_anchor": [x + sprite_w / 2.0, y + sprite_h],
            "catalog_supported": object_mode == 0,
        }
        sprites.append(info)
        # Semi-transparent OBJ requires the GBA BLDCNT/BLDALPHA compositor.
        # Do not silently bake it as opaque into the remaster texture catalog.
        if object_mode == 0:
            catalog_items.append((info, source_texture))
        # Higher numeric priority is drawn first (behind). On a tie, larger
        # OAM index is drawn first so lower OAM indices remain in front.
        draw_items.append((priority, index, sprite_image, x, y, info))

    # Higher priority numbers and higher OAM indices are drawn first (behind).
    # Lower priority numbers and lower OAM indices therefore remain on top.
    for _, _, sprite_image, x, y, _ in sorted(draw_items, key=lambda item: (-item[0], -item[1])):
        canvas.alpha_composite(sprite_image, (x, y))

    if catalog_path is not None:
        write_obj_texture_catalog(catalog_path, catalog_items)

    if sprite_texture_dir is not None:
        sprite_texture_dir.mkdir(parents=True, exist_ok=True)
        for info, source_texture in catalog_items:
            filename = f"obj-oam-{int(info['oam_index']):03d}.png"
            source_texture.save(sprite_texture_dir / filename, format="PNG")
            info["texture_file"] = f"{sprite_texture_dir.name}/{filename}"

    return canvas, sprites, affine_skipped


def write_obj_texture_catalog(
    catalog_path: Path,
    items: list[tuple[dict[str, Any], Image.Image]],
) -> None:
    """Write decoded, unflipped OBJ RGBA textures in the SNOBJTX1 local format.

    The catalog contains only the visible regular (non-affine) objects from this
    single live frame. It is a local working asset and must not be committed.
    """
    if len(items) > 128:
        raise ValueError("OBJ texture catalog cannot contain more than 128 sprites")
    catalog_path.parent.mkdir(parents=True, exist_ok=True)
    with catalog_path.open("wb") as stream:
        stream.write(struct.pack("<8sHHHH", b"SNOBJTX1", 1, len(items), SCREEN_W, SCREEN_H))
        for info, texture in items:
            width, height = texture.size
            raw = texture.tobytes()
            expected = width * height * 4
            if len(raw) != expected or width > 64 or height > 64:
                raise ValueError("OBJ texture has invalid dimensions or RGBA byte count")
            if info["object_mode"] != 0:
                raise ValueError("only normal OBJ mode can be exported as an opaque texture")
            color_depth = 8 if info["color_depth"] == "8bpp" else 4
            palette_bank = info["palette_bank"] if info["palette_bank"] is not None else 255
            flags = (1 if info["hflip"] else 0) | (2 if info["vflip"] else 0)
            stream.write(struct.pack(
                "<HhhHHHBBBBBI",
                info["oam_index"], info["x"], info["y"], width, height,
                info["tile_number"], info["object_mode"], info["priority"],
                color_depth, palette_bank, flags, len(raw),
            ))
            stream.write(raw)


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


def render_capture(
    manifest_path: Path,
    out_dir: Path,
    scale: int = 3,
    export_obj_catalog: bool = False,
    export_bg_tiles: bool = False,
) -> dict[str, Any]:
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
            bg_tile_dir = out_dir / f"{label}.bg{bg}-tiles" if export_bg_tiles else None
            image, info = render_text_bg(
                vram, palette, io, bg, tile_texture_dir=bg_tile_dir
            )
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

    catalog_path = out_dir / f"{label}.objtex" if export_obj_catalog else None
    sprite_texture_dir = out_dir / f"{label}.obj-textures" if export_obj_catalog else None
    obj_layer, sprites, affine_skipped = render_obj_layer(
        vram, palette, oam, io, catalog_path=catalog_path,
        sprite_texture_dir=sprite_texture_dir,
    )
    obj_layer.resize((SCREEN_W * scale, SCREEN_H * scale), Image.Resampling.NEAREST).save(
        out_dir / f"{label}.obj-layer.png"
    )

    runtime_state = manifest.get("runtime_state")
    ppu = runtime_state.get("ppu") if isinstance(runtime_state, dict) else None

    result = {
        "format_version": 1,
        "label": label,
        "source_capture": manifest_path.name,
        "display_mode": mode,
        "dispcnt": f"0x{dispcnt:04X}",
        "backgrounds": bg_info,
        "bg_tile_textures_exported": sum(
            len(background.get("tile_textures", [])) for background in bg_info
        ),
        "bg_tilemaps_exported": sum(
            1 for background in bg_info if "tilemap" in background
        ),
        "sprites": sprites,
        "obj_texture_catalog": catalog_path.name if catalog_path else None,
        "obj_texture_catalog_format": "SNOBJTX1" if catalog_path else None,
        "obj_catalog_sprites": sum(1 for sprite in sprites if sprite["catalog_supported"]),
        "obj_texture_files": [
            {
                "file": sprite["texture_file"],
                "oam_index": sprite["oam_index"],
                "x": sprite["x"],
                "y": sprite["y"],
                "tile_number": sprite["tile_number"],
                "width": sprite["width"],
                "height": sprite["height"],
                "color_depth": sprite["color_depth"],
                "palette_bank": sprite["palette_bank"],
                "priority": sprite["priority"],
                "hflip": sprite["hflip"],
                "vflip": sprite["vflip"],
            }
            for sprite in sprites if "texture_file" in sprite
        ],
        "obj_catalog_semtransparent_skipped": sum(
            1 for sprite in sprites if sprite["object_mode"] == 1
        ) if export_obj_catalog else 0,
        "affine_sprites_skipped": affine_skipped,
        "unsupported_layers": unsupported,
        "limitations": [
            "BG composite is approximate and does not apply WIN0/WIN1, mosaic, blending, or exact PPU inter-layer priority rules.",
            "Affine backgrounds and affine OBJ are not rendered by this diagnostic tool.",
            "Semitransparent OBJ are previewed separately but omitted from the remaster texture catalog until GBA blend coefficients are supported.",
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
    parser.add_argument(
        "--export-obj-catalog",
        action="store_true",
        help="Export decoded regular OBJ textures and OAM metadata to a local .objtex catalog",
    )
    parser.add_argument(
        "--export-bg-tiles",
        action="store_true",
        help="Export unflipped RGBA BG tile textures and the captured hardware tilemap",
    )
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
        result = render_capture(
            args.capture, out, args.scale,
            export_obj_catalog=args.export_obj_catalog,
            export_bg_tiles=args.export_bg_tiles,
        )
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"capture render failed: {exc}", file=sys.stderr)
        return 2

    print(
        f"Rendered {result['label']}: "
        f"{len(result['backgrounds'])} text BG layers, "
        f"{len(result['sprites'])} regular OBJ sprites."
    )
    print(f"Local render manifest: {out / (result['label'] + '.render.json')}")
    if result["obj_texture_catalog"]:
        print(f"Local OBJ texture catalog: {out / result['obj_texture_catalog']}")
    if result["bg_tile_textures_exported"]:
        print(
            f"Exported {result['bg_tile_textures_exported']} BG tile textures "
            f"across {result['bg_tilemaps_exported']} captured tilemaps."
        )
    print("Original screenshot remains the authoritative reference.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
