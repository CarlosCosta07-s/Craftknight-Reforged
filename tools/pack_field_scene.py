#!/usr/bin/env python3
"""Bake a built field scene into the single file the game loads.

The file holds pictures derived from the player's ROM: keep it under build/ or
next to a private build, and never commit it.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_field_scene import Heights
from remaster_area_validation import load_area_config
from remaster_camera import camera_pitch_basis
import render_field_clouds as clouds

CLOUD_SCALE = 2       # baked cloud texels per sky pixel
SHAPE_PITCH = 40.0


def fnv1a(data: bytes) -> int:
    value = 0x811C9DC5
    for byte in data:
        value = ((value ^ byte) * 0x01000193) & 0xFFFFFFFF
    return value


def layer_identity(capture: Path, bg: int) -> tuple[int, int, int, bytes]:
    manifest = json.loads(capture.read_text())
    read = lambda name: (capture.parent / manifest["regions"][name]["file"]).read_bytes()
    iwram, ewram = read("iwram"), read("ewram")
    record = 0x2990 + 0x34 * bg
    width, height = struct.unpack_from("<2H", iwram, record + 4)
    tilemap = struct.unpack_from("<I", iwram, record + 0x1C)[0] - 0x02000000
    cells = ewram[tilemap:tilemap + width // 8 * (height // 8) * 2]
    return width, height, fnv1a(cells), cells


def read_scene(scene: Path):
    """Triangles with texel coordinates; textures are tinted up front."""
    textures: list[tuple[int, int, bytes]] = []
    index: dict[tuple[str, str], int] = {}
    triangles = []
    for line in scene.read_text().splitlines():
        words = line.split()
        if words[0] != "quad" or words[1].startswith("actor"):
            continue  # characters come from the running game
        name, tint = words[1], words[2]
        if (name, tint) not in index:
            data = (scene.parent / name).read_bytes()
            width, height = struct.unpack_from("<2H", data)
            pixels = np.frombuffer(data, np.uint8, offset=4).reshape(height, width, 4).copy()
            pixels[..., :3] = (pixels[..., :3] * float(tint)).astype(np.uint8)
            index[(name, tint)] = len(textures)
            textures.append((width, height, pixels.tobytes()))
        texture = index[(name, tint)]
        width, height = textures[texture][:2]
        values = list(map(float, words[3:]))
        corners = [(x, y, z, u * width, v * height)
                   for x, y, z, u, v in (values[i:i + 5] for i in range(0, 20, 5))]
        for triangle in ((0, 1, 2), (0, 2, 3)):
            a, b, c = (np.array(corners[i][:3]) for i in triangle)
            if np.linalg.norm(np.cross(b - a, c - a)) > 1e-6:
                triangles.append((texture, [corners[i] for i in triangle]))
    return textures, triangles


def bake_clouds(capture: Path):
    """Each bank seen head on, ray-marched once so the game only has to blend."""
    cover, blue, white, _ = clouds.load_sky(capture)
    grid = clouds.noise_grid()
    baked = []
    for index, layer in enumerate(clouds.cloud_banks(cover)):
        top, bottom, depth, thickness = layer[:4]
        first, last = max(top - 6, 0), min(bottom + 6, 256)
        width, height = clouds.PERIOD_X * CLOUD_SCALE, (last - first) * CLOUD_SCALE
        rows, cols = np.mgrid[0:height, 0:width]
        sx = (cols.ravel() + 0.5) / CLOUD_SCALE - 0.5
        sy = first + (rows.ravel() + 0.5) / CLOUD_SCALE - 0.5
        colour = np.zeros((sx.size, 3), np.float32)
        remaining = np.ones(sx.size, np.float32)
        reach, steps = thickness * 1.6, clouds.STEPS
        for i in range(steps):
            z = np.full(sx.size, -reach + (i + 0.5) * 2 * reach / steps)
            clouds.march(colour, remaining, layer, index, sx, sy, z,
                         2 * reach / steps, grid, blue, white)
        rgba = np.empty((height, width, 4), np.uint8)
        rgba[..., :3] = np.clip(colour, 0, 255).reshape(height, width, 3)  # premultiplied
        rgba[..., 3] = np.clip((1 - remaining) * 255 + 0.5, 0, 255).reshape(height, width)
        baked.append((first, depth, width, height, rgba.tobytes()))
    return blue, baked


def pack(scene: Path, capture: Path, area: Path, out: Path) -> None:
    config = load_area_config(area)
    heights = Heights(config["heights"])
    width, height, ground_hash, cells = layer_identity(capture, 2)
    object_hash = layer_identity(capture, 1)[2]
    textures, triangles = read_scene(scene)

    # Palette banks the ground uses, to follow the game's fades and tints.
    manifest = json.loads(capture.read_text())
    palette = (capture.parent / manifest["regions"]["palette"]["file"]).read_bytes()
    iwram = (capture.parent / manifest["regions"]["iwram"]["file"]).read_bytes()
    ring = struct.unpack_from("<I", iwram, 0x2990 + 0x34 * 2 + 0x20)[0] - 0x03000000
    banks = 0
    for entry, in struct.iter_unpack("<H", iwram[ring:ring + 2048]):
        banks |= 1 << (entry >> 12)
    totals = [0, 0, 0]
    for bank in range(16):
        if banks >> bank & 1:
            for colour in struct.unpack_from("<15H", palette, bank * 32 + 2):
                for channel in range(3):
                    totals[channel] += colour >> (5 * channel) & 31

    blue, baked = bake_clouds(capture)
    stretch, rise = camera_pitch_basis(SHAPE_PITCH)
    data = bytearray(b"CKSC" + struct.pack("<I2H2I2f", 1, width, height, ground_hash,
                                           object_hash, stretch, rise))
    grid_w, grid_h = width // 4 + 1, height // 4 + 1
    data += struct.pack("<2H", grid_w, grid_h)
    for j in range(grid_h):
        data += struct.pack(f"<{grid_w}h", *(
            round(heights.at(min(i * 4, width - 1), min(j * 4, height - 1)))
            for i in range(grid_w)))
    data += struct.pack("<H3I3B", banks, *totals, *(int(v) for v in blue))
    data += struct.pack("<H", len(textures))
    for w, h, pixels in textures:
        data += struct.pack("<2H", w, h) + pixels
    data += struct.pack("<I", len(triangles))
    for texture, corners in triangles:
        data += struct.pack("<H15f", texture, *(v for corner in corners for v in corner))
    data += struct.pack("<H", len(baked))
    for first, depth, w, h, pixels in baked:
        data += struct.pack("<2Hhf", w, h, first, depth) + pixels
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(data)
    print(f"{out}: {len(triangles)} triangles, {len(textures)} textures, {len(data)} bytes")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scene", type=Path, required=True, help="scene.txt built at pitch 40")
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--area", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    pack(args.scene, args.capture, args.area, args.out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
