#!/usr/bin/env python3
"""Low-polygon models for the field preview, shaped and textured by sprites.

Models are described where the original camera sees them: (sx, sy) is a sprite
pixel and d a distance toward that camera, in pixels. Texturing each vertex
with its own (sx, sy) therefore gives the game's picture from that angle. Faces
that camera can never show are not built.
"""
from __future__ import annotations

import math

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage


def outline(mask: np.ndarray) -> list[list[tuple[int, int]]]:
    """Closed pixel-edge loops around a mask, with the inside on the right."""
    padded = np.pad(mask, 1)
    edges: dict[tuple[int, int], list[tuple[int, int]]] = {}
    for y, x in zip(*np.nonzero(mask)):
        x, y = int(x), int(y)
        for dx, dy, start, end in ((0, -1, (x, y), (x + 1, y)),
                                   (1, 0, (x + 1, y), (x + 1, y + 1)),
                                   (0, 1, (x + 1, y + 1), (x, y + 1)),
                                   (-1, 0, (x, y + 1), (x, y))):
            if not padded[y + 1 + dy, x + 1 + dx]:
                edges.setdefault(start, []).append(end)
    loops = []
    while edges:
        start = next(iter(edges))
        loop, point = [], start
        while point in edges:
            following = edges[point].pop()
            if not edges[point]:
                del edges[point]
            loop.append(point)
            point = following
        loops.append(loop)
    return loops


def simplify(loop: list[tuple[int, int]], tolerance: float) -> list[tuple[int, int]]:
    """Douglas-Peucker on a closed loop."""
    if len(loop) < 4:
        return loop

    def reduce(points):
        (ax, ay), (bx, by) = points[0], points[-1]
        length = math.hypot(bx - ax, by - ay) or 1.0
        distances = [abs((bx - ax) * (ay - py) - (ax - px) * (by - ay)) / length
                     for px, py in points[1:-1]]
        if not distances or max(distances) <= tolerance:
            return [points[0], points[-1]]
        split = distances.index(max(distances)) + 1
        return reduce(points[:split + 1])[:-1] + reduce(points[split:])

    half = max(range(len(loop)), key=lambda i: math.dist(loop[0], loop[i]))
    return reduce(loop[:half + 1])[:-1] + reduce(loop[half:] + [loop[0]])[:-1]


def swatch(image: Image.Image, width: int, height: int) -> Image.Image:
    """The most completely painted small patch, to texture side faces 1:1."""
    width, height = min(width, image.width), min(height, image.height)
    pixels = np.array(image)
    alpha = (pixels[..., 3] > 0).astype(float)
    cover = ndimage.uniform_filter(alpha, (height, width), mode="constant")
    y, x = np.unravel_index(int(cover.argmax()), cover.shape)
    x = min(max(int(x) - width // 2, 0), image.width - width)
    y = min(max(int(y) - height // 2, 0), image.height - height)
    patch = pixels[y:y + height, x:x + width].copy()
    patch[patch[..., 3] == 0] = patch[patch[..., 3] > 0].mean(axis=0).astype(np.uint8)
    return Image.fromarray(patch, "RGBA")


def split_trunk(tree: Image.Image) -> tuple[Image.Image, Image.Image]:
    """Leaves and bark of a tree sprite: bark is where red exceeds green."""
    pixels = np.array(tree)
    bark = (pixels[..., 3] > 0) & (pixels[..., 0].astype(int) > pixels[..., 1].astype(int) + 8)
    leaves, trunk = pixels.copy(), pixels.copy()
    leaves[bark] = 0
    trunk[~bark] = 0
    return Image.fromarray(leaves, "RGBA"), Image.fromarray(trunk, "RGBA")


def tree_model(model: dict, width: int, height: int, frame, face) -> None:
    """A trunk, four root ridges and a crown of leaf clumps.

    frame supplies the three placements; face(texture, tint, corners) emits a
    triangle or quad with corners as (world point, sx, sy).
    """
    cx, cy, rx, ry, rz = model["crown"]

    def surface(sx: float, sy: float) -> float:
        return rz * math.sqrt(max(0.0, 1 - ((sx - cx) / rx) ** 2 - ((sy - cy) / ry) ** 2))

    def crown(sx, sy, d):
        return frame.facing(sx, sy, d, cy), sx, sy

    # Crown body: a coarse dome that carries every leaf pixel.
    # Kept inside the sprite: coordinates past its edge would sample elsewhere.
    columns = [min(max(cx - rx - 2 + i * (2 * rx + 4) / 8, 0), width) for i in range(9)]
    rows = [min(max(cy - ry - 2 + j * (2 * ry + 4) / 6, 0), height) for j in range(7)]
    for x0, x1 in zip(columns, columns[1:]):
        for y0, y1 in zip(rows, rows[1:]):
            face("leaves", 1.0, [crown(x, y, surface(x, y))
                                 for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))])

    ring = [(math.cos(2 * math.pi * i / 9), math.sin(2 * math.pi * i / 9)) for i in range(10)]
    # Leaf clumps painted in the sprite stand proud of the body.
    for x, y, a, b in model["clumps"]:
        bulge = 0.4 * min(a, b)
        apex = crown(x, y, surface(x, y) + bulge + 1)
        rim = [crown(x + a * u, y + b * v, surface(x + a * u, y + b * v) + 0.6) for u, v in ring]
        for first, second in zip(rim, rim[1:]):
            face("leaves", 1.0, [apex, first, second, second])

    # The same clumps again around the sides, so a turned camera sees foliage.
    for side in (-1, 1):
        turn = math.radians(65) * side
        for index, (drop, forward) in enumerate(((-12, -2), (4, 0), (17, 2))):
            x, y, a, b = model["clumps"][index]
            a, b = min(a, 15), min(b, 11)
            centre = (cx + side * (rx - 18), cy + drop, forward - 4)

            def point(u, v, out):
                sx = centre[0] + a * u * math.cos(turn) + out * math.sin(turn)
                d = centre[2] - a * u * math.sin(turn) + out * math.cos(turn)
                return frame.facing(sx, centre[1] + b * v, d, cy), x + a * u, y + b * v

            apex = point(0, 0, 0.45 * min(a, b))
            rim = [point(u, v, 0) for u, v in ring]
            for first, second in zip(rim, rim[1:]):
                face("leaves", 0.9, [apex, first, second, second])

    # Trunk: the front half of a tapered post.
    tx, foot, bottom_radius, top_radius = model["trunk"]

    def bark(angle, sy, radius):
        sx, d = tx + radius * math.cos(angle), radius * math.sin(angle)
        return frame.upright(sx, sy, d), sx, sy

    for i in range(5):
        a0, a1 = math.pi * i / 5, math.pi * (i + 1) / 5
        face("bark", 1.0, [bark(a0, cy, top_radius), bark(a1, cy, top_radius),
                           bark(a1, foot, bottom_radius), bark(a0, foot, bottom_radius)])

    # Roots lie on the ground, each with a low ridge running out to its tip.
    def ground(sx, sy, lift=0.0):
        return frame.ground(sx, sy, lift), sx, sy

    top = foot - 14
    face("bark", 1.0, [ground(0, top, 0.02), ground(width, top, 0.02),
                       ground(width, height, 0.02), ground(0, height, 0.02)])
    for tip_x, tip_y in model["roots"]:
        dx, dy = tip_x - tx, tip_y - (foot - 6)
        length = math.hypot(dx, dy) or 1.0
        nx, ny = -dy / length * 4, dx / length * 4
        spine = (frame.upright(tx + dx * 0.25, foot - 6 + dy * 0.25, 3), tx + dx * 0.25,
                 foot - 6 + dy * 0.25)
        tip = ground(tip_x, tip_y, 0.04)
        for sign in (-1, 1):
            side_point = ground(tx + sign * nx, foot - 2 + sign * ny, 0.04)
            face("bark", 1.0, [spine, side_point, tip, tip])


def beam_model(card: Image.Image, depth: float, side_size: tuple[int, int], frame, face) -> None:
    """A wooden piece: its sprite on the front, simple walls along its outline."""
    w, h = card.size

    def point(sx, sy, d):
        return frame.upright(sx, sy, d)

    face("front", 1.0, [(point(sx, sy, depth / 2), sx, sy)
                        for sx, sy in ((0, 0), (w, 0), (w, h), (0, h))])
    patch_w, patch_h = side_size
    for loop in outline(np.array(card)[..., 3] > 0):
        loop = simplify(loop, 1.2)
        for (ax, ay), (bx, by) in zip(loop, loop[1:] + loop[:1]):
            length = math.hypot(bx - ax, by - ay)
            if length < 1 or (bx - ax) / length < -0.7:
                continue  # faces the ground; the camera never sees under a beam
            pieces = math.ceil(length / patch_h)
            for i in range(pieces):
                p, q = i / pieces, (i + 1) / pieces
                x0, y0 = ax + (bx - ax) * p, ay + (by - ay) * p
                x1, y1 = ax + (bx - ax) * q, ay + (by - ay) * q
                run = length / pieces
                face("side", 0.7, [(point(x0, y0, depth / 2), 0, 0),
                                   (point(x1, y1, depth / 2), 0, run),
                                   (point(x1, y1, -depth / 2), patch_w, run),
                                   (point(x0, y0, -depth / 2), patch_w, 0)])


def slab_model(top: np.ndarray, runs: np.ndarray, patch_size: tuple[int, int], ground, face) -> np.ndarray:
    """Floating stone: its painted top as one face, walls down the painted sides.

    ground(sx, sy, drop) places the point painted at (sx, sy) that hangs drop
    pixels below the walking surface. Returns the pixels the head-on walls show,
    so the caller can leave all others on the top face.
    """
    height, width = top.shape
    face("top", 1.0, [(ground(sx, sy, 0), sx, sy)
                      for sx, sy in ((0, 0), (width, 0), (width, height), (0, height))])
    shown = Image.new("1", (width, height))
    draw = ImageDraw.Draw(shown)
    patch_w, patch_h = patch_size
    labels, count = ndimage.label(top)
    for label in range(1, count + 1):
        part = labels == label
        if part.sum() < 30:
            continue
        ys, xs = np.nonzero(part)
        painted = [runs[y, x] for y, x in zip(ys, xs) if runs[y, x] >= 3]
        typical = float(np.median(painted)) if painted else 6.0

        def thickness(x, y):
            column = min(max(int(x), 0), width - 1)
            window = runs[max(int(y) - 3, 0):int(y) + 2, max(column - 4, 0):column + 5]
            near = window[window >= 3]
            return float(np.median(near)) if near.size else typical * 0.6

        for loop in outline(part):
            loop = simplify(loop, 1.6)
            travelled = 0.0
            for (ax, ay), (bx, by) in zip(loop, loop[1:] + loop[:1]):
                length = math.hypot(bx - ax, by - ay)
                if length < 1:
                    continue
                facing_south = -(bx - ax) / length  # inside is on the right
                if facing_south < -0.3:
                    continue  # far side, never visible
                ta, tb = thickness(ax, ay), thickness(bx, by)
                if facing_south > 0.45:
                    # Seen head on: the painted side pixels fit it exactly.
                    draw.polygon([(ax, ay), (bx, by), (bx, by + tb), (ax, ay + ta)], fill=1)
                    face("painted", 1.0, [(ground(ax, ay, 0), ax, ay), (ground(bx, by, 0), bx, by),
                                          (ground(bx, by + tb, tb), bx, by + tb),
                                          (ground(ax, ay + ta, ta), ax, ay + ta)])
                else:
                    # Seen edge on: repeat a patch of the rock at its own size.
                    u0 = travelled % max(patch_w - min(length, patch_w), 1)
                    u1 = u0 + min(length, patch_w)
                    face("side", 0.82, [(ground(ax, ay, 0), u0, 0), (ground(bx, by, 0), u1, 0),
                                        (ground(bx, by + tb, tb), u1, min(tb, patch_h)),
                                        (ground(ax, ay + ta, ta), u0, min(ta, patch_h))])
                travelled += length
    # One pixel of overlap with the top, so rounding cannot open slits.
    return ndimage.binary_erosion(np.array(shown))
