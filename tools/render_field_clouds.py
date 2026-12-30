#!/usr/bin/env python3
"""Fill the sky of a field preview with volumetric versions of the game's clouds.

The area's sky layer (BG3) gives the cloud shapes, placement and colours. Each
row of clouds becomes a soft volume at its own depth, so turning the camera
shows thickness and parallax. From the original camera the clouds stay where
the game draws them. Offline development tool.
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
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).resolve().parent))
from render_gba_ui_capture import load_capture, render_text_bg

PITCH = math.radians(40)
KEY = (255, 0, 255)
PERIOD_X = 128        # the game's sky repeats every 128 pixels across
# Sky rows of each cloud bank, its depth (world units behind the area) and the
# half thickness in sky pixels. Larger banks are nearer and thicker.
BANKS = ((48, 90, 44.0, 6.0), (98, 148, 32.0, 10.0), (144, 182, 22.0, 13.0),
         (176, 236, 12.0, 18.0), (222, 250, 6.0, 5.0))
STEPS = 28


def value_noise(x: np.ndarray, y: np.ndarray, z: np.ndarray, grid: np.ndarray) -> np.ndarray:
    size = grid.shape[0]
    xi, yi, zi = (np.floor(v).astype(np.int32) for v in (x, y, z))
    fx, fy, fz = x - xi, y - yi, z - zi
    fx, fy, fz = (f * f * (3 - 2 * f) for f in (fx, fy, fz))
    total = 0.0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                weight = ((fx if dx else 1 - fx) * (fy if dy else 1 - fy) *
                          (fz if dz else 1 - fz))
                total = total + weight * grid[(xi + dx) % size, (yi + dy) % size,
                                              (zi + dz) % size]
    return total


def load_sky(capture: Path):
    manifest, data = load_capture(capture)
    io = bytearray(data["io"])
    hofs, vofs = struct.unpack_from("<2H", io, 0x1C)
    io[0x1C:0x20] = bytes(4)
    image, _ = render_text_bg(data["vram"], data["palette"], bytes(io), 3, 256, 256)
    sky = np.array(image.convert("RGB"), np.float32)
    colours, counts = np.unique(sky.reshape(-1, 3), axis=0, return_counts=True)
    blue = colours[counts.argmax()]
    white = colours[colours.sum(axis=1).argmax()]
    # Every cloud colour lies on the ramp from sky blue to the lightest white.
    ramp = white - blue
    cover = np.clip((sky - blue) @ ramp / (ramp @ ramp), 0, 1)
    return cover[:, :PERIOD_X], blue, white, (hofs % PERIOD_X, vofs % 256)


def noise_grid() -> np.ndarray:
    return np.random.default_rng(7).random((64, 64, 64)).astype(np.float32)


def cloud_banks(cover: np.ndarray) -> list:
    """(top, bottom, depth, thickness, coverage, half thickness), nearest first."""
    found = []
    for top, bottom, depth, thickness in sorted(BANKS, key=lambda b: b[2]):
        bank = np.zeros_like(cover)
        bank[top:bottom] = cover[top:bottom]
        # Feather the cut between banks.
        fade = np.clip(np.minimum(np.arange(256) - top, bottom - np.arange(256)) / 6, 0, 1)
        bank *= fade[:, None]
        tiled = np.tile(bank, (1, 3))
        inside = ndimage.distance_transform_edt(tiled > 0.06)[:, PERIOD_X:2 * PERIOD_X]
        d = np.minimum(inside, thickness)
        half = np.sqrt(d * (2 * thickness - d)).astype(np.float32)
        found.append((top, bottom, depth, thickness, bank, half))
    return found


def march(colour, remaining, layer, index, sx, sy, z, length, grid, blue, white) -> None:
    """Add one ray-march sample of a cloud bank to colour and remaining."""
    _, _, _, thickness, bank, half = layer
    shade = blue + 0.62 * (white - blue)
    n = (value_noise(sx / 7, sy / 7, z / 7 + index * 11, grid) * 0.65 +
         value_noise(sx / 3, sy / 3, z / 3, grid) * 0.35) - 0.5
    xy = [(sy + n * 5) % 256, (sx + n * 7) % PERIOD_X]
    amount = ndimage.map_coordinates(bank, xy, order=1, mode="grid-wrap")
    limit = ndimage.map_coordinates(half, xy, order=1, mode="grid-wrap")
    body = np.clip((limit * (1 + 1.3 * n) - np.abs(z)) / 3 + 0.3, 0, 1) * (amount > 0.02)
    if not body.any():
        return
    # Full alpha along the view equals the painted coverage.
    span = np.maximum(2 * limit, 3)
    alpha = 1 - (1 - np.minimum(amount * 1.05, 0.97)) ** (body * length / span * 1.25)
    # Thin air above a sample lets light in; buried samples sit in shade.
    above = ndimage.map_coordinates(bank, [(xy[0] - 7) % 256, xy[1]], order=1, mode="grid-wrap")
    light = np.clip(0.75 + 1.1 * (amount - above) - z / (8 * thickness) * 0.3, 0, 1)
    sample = shade + light[:, None] * (white - shade)
    colour += (remaining * alpha)[:, None] * sample
    remaining *= 1 - alpha


def render(frame: np.ndarray, capture: Path, map_dir: Path, yaw_deg: float,
           pitch_deg: float) -> np.ndarray:
    cover, blue, white, (hofs, vofs) = load_sky(capture)
    layer = json.loads((map_dir / "layers.json").read_text())["bg2"]
    map_w, map_h, (camera_x, camera_y) = layer["width"], layer["height"], layer["camera"]
    height, width = frame.shape[:2]
    scale = (map_h / 8 + 4) / height                    # world units per pixel

    yaw, pitch = math.radians(yaw_deg), math.radians(pitch_deg)
    forward = -np.array([math.sin(pitch) * math.sin(yaw), -math.sin(pitch) * math.cos(yaw),
                         math.cos(pitch)])
    right = np.cross(forward, (0, 0, 1.0))
    right /= np.linalg.norm(right)
    up = np.cross(right, forward)
    # Axes of the original camera: the frame the clouds are built in.
    axes = np.array([(1, 0, 0), (0, math.cos(PITCH), math.sin(PITCH)),
                     (0, math.sin(PITCH), -math.cos(PITCH))])

    sky_pixels = np.all(frame == KEY, axis=2)
    rows, cols = np.nonzero(sky_pixels)
    offsets = (np.outer((cols + 0.5 - width / 2) * scale, right) +
               np.outer((height / 2 - rows - 0.5) * scale, up))
    origin = offsets @ axes.T                            # in cloud axes
    direction = axes @ forward

    colour = np.zeros((len(rows), 3), np.float32)
    remaining = np.ones(len(rows), np.float32)
    grid = noise_grid()
    for index, bank in enumerate(cloud_banks(cover)):
        _, _, depth, thickness, _, _ = bank
        reach = thickness * 1.6 / 8
        start = (depth - reach - origin[:, 2]) / direction[2]
        step = 2 * reach / direction[2] / STEPS
        for i in range(STEPS):
            point = origin + np.outer(start + (i + 0.5) * step, direction)
            sx = point[:, 0] * 8 + map_w / 2 - camera_x + hofs
            sy = map_h / 2 - point[:, 1] * 8 - camera_y + vofs
            march(colour, remaining, bank, index, sx, sy, (point[:, 2] - depth) * 8,
                  step * 8, grid, blue, white)

    out = frame.copy()
    out[rows, cols] = np.clip(colour + remaining[:, None] * blue, 0, 255).astype(np.uint8)
    return out


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("frame", type=Path, help="preview rendered with the key sky")
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--map", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--yaw", type=float, default=0.0)
    parser.add_argument("--pitch", type=float, default=40.0)
    args = parser.parse_args()
    frame = np.array(Image.open(args.frame).convert("RGB"))
    Image.fromarray(render(frame, args.capture, args.map, args.yaw, args.pitch)).save(args.out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
