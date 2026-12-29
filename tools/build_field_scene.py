#!/usr/bin/env python3
"""Turn exported field layers into a first 2.5D scene for the CPU preview.

Everything comes from the game's own pixels. The ground becomes a floating
slab, its southern edges get a side face textured from the area's own rock,
and the object layer and the player stand up as cards. At the original camera
angle the picture matches the 2D composition; other angles show the depth.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
from collections import deque
from pathlib import Path

try:  # supports both direct script execution and "tools.build_field_scene" imports
    from .remaster_area_validation import load_area_config
    from .remaster_camera import camera_pitch_basis
except ImportError:  # pragma: no cover - direct "python tools/..." entry point
    from remaster_area_validation import load_area_config
    from remaster_camera import camera_pitch_basis

import numpy as np
from PIL import Image
from scipy import ndimage

DEFAULT_PITCH_DEGREES = 40.0      # original view, measured from straight down
TREE_LEAN = math.radians(20)      # away from the original camera
SKY = (255, 0, 255)               # key replaced by the cloud pass


def save(image: Image.Image, path: Path) -> None:
    path.write_bytes(struct.pack("<2H", *image.size) + image.tobytes())


def components(image: Image.Image) -> list[tuple[int, int, Image.Image]]:
    alpha = image.getchannel("A").load()
    width, height = image.size
    seen, found = set(), []
    for start in ((x, y) for y in range(height) for x in range(width)):
        if start in seen or not alpha[start]:
            continue
        seen.add(start)
        queue, pixels = deque([start]), []
        while queue:
            x, y = queue.popleft()
            pixels.append((x, y))
            for n in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= n[0] < width and 0 <= n[1] < height and n not in seen and alpha[n]:
                    seen.add(n)
                    queue.append(n)
        xs, ys = [p[0] for p in pixels], [p[1] for p in pixels]
        left, top = min(xs), min(ys)
        card = Image.new("RGBA", (max(xs) - left + 1, max(ys) - top + 1))
        for x, y in pixels:
            card.putpixel((x - left, y - top), image.getpixel((x, y)))
        found.append((left, top, card))
    return found


def is_grass(tile: Image.Image) -> bool:
    pixels = np.array(tile).reshape(-1, 4).astype(int)
    r, g, b, a = pixels.T
    return bool(a.min() == 255 and ((g > r) & (g > b + 60)).mean() > 0.9)


def fill_holes(ground: Image.Image, covered: Image.Image) -> Image.Image:
    """Tiles hidden under objects are blank in the game; repeat nearby grass.

    Only grass is copied: anything else would invent planks or rock there.
    """
    out = ground.copy()
    changed = True
    while changed:  # filled tiles let the next pass reach further in
        changed = False
        for ty in range(0, out.height, 8):
            for tx in range(0, out.width, 8):
                box = (tx, ty, tx + 8, ty + 8)
                if out.crop(box).getbbox() or not covered.crop(box).getbbox():
                    continue
                found = []
                for dx, dy in ((-8, 0), (8, 0), (0, -8), (0, 8)):
                    for step in range(1, 12):
                        x, y = tx + dx * step, ty + dy * step
                        if not (0 <= x < out.width and 0 <= y < out.height):
                            break
                        tile = out.crop((x, y, x + 8, y + 8))
                        if is_grass(tile):
                            found.append((step, tile))
                            break
                # Grass on one side only means the hole is over the sky, not ground.
                if len(found) >= 2:
                    out.paste(min(found, key=lambda item: item[0])[1], box)
                    changed = True
    return out


class Heights:
    """Height of the ground, in map pixels of drawn cliff face.

    A point L pixels high is placed L pixels further south and L / sin(pitch)
    up, so the original camera sees it where the game drew it, whatever L is.
    """

    def __init__(self, regions: list[dict]):
        self.regions = regions
        self.named = {region["name"]: region for region in regions}

    def region(self, px: float, py: float) -> dict | None:
        for region in self.regions:
            if region["x"][0] <= px < region["x"][1] and region["y"][0] <= py < region["y"][1]:
                return region
        return None

    def level(self, region: dict | None, px: float, py: float) -> float:
        if region is None:
            return 0.0
        kind = region["kind"]
        if kind == "cliff":      # flat top, then a vertical face down to the ground
            return min(max(region["bottom"] - py, 0), region["bottom"] - region["top"])
        if kind == "ramp":
            run = region["bottom"] - region["top"]
            return min(max((region["bottom"] - py) / run, 0), 1) * region["height"]
        if kind == "hanging":    # face under a platform that floats over the sky
            return -(py - region["top"])
        t = (px - region["x"][0]) / (region["x"][1] - region["x"][0])
        return ((1 - t) * self.level(self.named[region["from"]], px, py)
                + t * self.level(self.named[region["to"]], px, py))

    def at(self, px: float, py: float) -> float:
        return self.level(self.region(px, py), px, py)


def split_trees(objects: Image.Image, sample: tuple[int, int]):
    """Find every copy of the area's tree, front to back.

    Returns the tree graphic, the positions of its copies and the object layer
    without the pixels those copies explain.
    """
    for left, top, card in components(objects):
        x, y = sample[0] - left, sample[1] - top
        if 0 <= x < card.width and 0 <= y < card.height and card.getpixel((x, y))[3]:
            break
    else:
        raise SystemExit(f"no object at tree sample {sample}")
    layer = np.array(objects)
    tree = np.array(card)
    opaque = tree[..., 3] > 0
    th, tw = opaque.shape
    pad = max(th, tw)
    canvas = np.zeros((layer.shape[0] + 2 * pad, layer.shape[1] + 2 * pad, 4), np.uint8)
    canvas[pad:-pad, pad:-pad] = layer
    inside = np.zeros(canvas.shape[:2], bool)
    inside[pad:-pad, pad:-pad] = True
    claimed = np.zeros_like(inside)
    positions = []
    # Map tiles are 8x8, so copies of a tree sit on the same 8-pixel phase.
    xs = range(pad + (left % 8) - ((pad + 8) // 8) * 8, canvas.shape[1] - tw, 8)
    ys = range(pad + (top % 8) - ((pad + 8) // 8) * 8, canvas.shape[0] - th, 8)
    for y in sorted((v for v in ys if v >= 0), reverse=True):
        for x in (v for v in xs if v >= 0):
            window = (slice(y, y + th), slice(x, x + tw))
            visible = opaque & inside[window] & ~claimed[window]
            count = int(visible.sum())
            if count < 400:
                continue
            same = (canvas[window] == tree).all(axis=2) & visible
            if same.sum() < 0.9 * count:
                continue
            positions.append((x - pad, y - pad))
            claimed[window] |= opaque
    rest = canvas.copy()
    rest[claimed] = 0
    return card, positions, Image.fromarray(rest[pad:-pad, pad:-pad], "RGBA")


def half_thickness(image: Image.Image, radius: float, scale: float) -> np.ndarray:
    """Depth of the volume at every pixel corner, from the silhouette alone.

    Round near the outline, flat once further than `radius` from it.
    """
    opaque = np.pad(np.array(image)[..., 3] > 0, 1)
    inside = ndimage.distance_transform_edt(opaque)[1:-1, 1:-1]
    # A corner is on the outline if any pixel touching it is empty.
    around = np.pad(inside, 1)
    corners = np.minimum.reduce([around[:-1, :-1], around[1:, :-1],
                                 around[:-1, 1:], around[1:, 1:]])
    d = np.minimum(corners, radius)
    return scale * np.sqrt(d * (2 * radius - d))


def stone_faces(ground: Image.Image, area: list[int]):
    """Stone pixels, and per column run the length of its painted dark side."""
    pixels = np.array(ground).astype(int)
    r, g, b, a = (pixels[..., i] for i in range(4))
    stone = ((a > 0) & (abs(r - g) <= 30) & (g - b > 20) & (g - b < 90))
    left, top, right, bottom = area
    stone[:top] = stone[bottom:] = False
    stone[:, :left] = stone[:, right:] = False
    dark = stone & (r + g + b < 420)
    height, width = stone.shape
    # Painted side length under each stone pixel run, per column.
    runs = np.zeros(stone.shape)
    segments = []
    for x in range(width):
        y = height - 1
        while y >= 0:
            if not stone[y, x]:
                y -= 1
                continue
            end = y
            while y >= 0 and stone[y, x]:
                y -= 1
            start, run = y + 1, 0
            while end - run >= start and dark[end - run, x]:
                run += 1
            runs[start:end + 1, x] = min(run, 9)
            segments.append((x, start, end))
    # Cracks and outlines make single columns jump; neighbours must agree or the
    # face breaks into hanging strips when seen from the side.
    smooth = ndimage.median_filter(runs, size=(1, 11))
    columns: dict[int, list[tuple[int, int, int]]] = {}
    for x, start, end in segments:
        run = min(int(smooth[end, x]), end - start)
        columns.setdefault(x, []).append((start, end + 1, run if run >= 3 else 0))
    return stone, columns


def is_wood(card: Image.Image) -> bool:
    pixels = np.array(card).reshape(-1, 4)
    r, g, b = pixels[pixels[:, 3] > 0][:, :3].mean(axis=0)
    return r > g + 30 and g > b


def build(map_dir: Path, area: Path, render: Path, out: Path, yaw_deg: float,
          pitch_deg: float, shape_pitch_deg: float | None = None) -> None:
    """shape_pitch_deg fixes the geometry while the camera tilts (default: pitch_deg)."""
    shape = pitch_deg if shape_pitch_deg is None else shape_pitch_deg
    if not math.isfinite(yaw_deg):
        raise ValueError("camera yaw must be finite")
    camera_pitch_basis(pitch_deg)  # rejects an invalid camera pitch
    stretch, rise = camera_pitch_basis(shape)
    config = load_area_config(area)
    heights = Heights(config["heights"])
    out.mkdir(parents=True, exist_ok=True)
    layers = json.loads((map_dir / "layers.json").read_text())
    ground = Image.open(map_dir / "bg2.png").convert("RGBA")
    objects = Image.open(map_dir / "bg1.png").convert("RGBA")
    width, height = ground.size
    camera_x, camera_y = layers["bg2"]["camera"]

    def world(px: float, py: float, level: float = 0.0,
              z: float = 0.0) -> tuple[float, float, float]:
        return ((px - width / 2) / 8, (height / 2 - py - level) / 8 * stretch,
                level / 8 * rise + z)

    lines: list[str] = []
    yaw, pitch = math.radians(yaw_deg), math.radians(pitch_deg)
    toward_camera = (math.sin(pitch) * math.sin(yaw), -math.sin(pitch) * math.cos(yaw),
                     math.cos(pitch))

    def quad(name: str, tint: float, corners) -> None:
        lines.append(f"quad {name} {tint} " +
                     " ".join(f"{x:.4f} {y:.4f} {z:.4f} {u:.5f} {v:.5f}"
                              for (x, y, z), u, v in corners))

    tree, trees, rest = split_trees(objects, tuple(config["tree_sample"]))
    # Only trees sit on ground; arches and posts often hang over the sky.
    canopy = np.array(objects)
    canopy[np.array(rest)[..., 3] > 0] = 0
    ground = fill_holes(ground, Image.fromarray(canopy, "RGBA"))
    # What is neither a tree nor wood is flat trim; it stays on the ground.
    standing = []
    for left, top, card in components(rest):
        if is_wood(card):
            standing.append((left, top, card))
        else:
            ground.alpha_composite(card, (left, top))

    stones, columns = stone_faces(ground, config.get("stone_area", [0, 0, 0, 0]))
    stone_pixels = np.array(ground)
    stone_pixels[~stones] = 0
    flat = np.array(ground)
    flat[stones] = 0
    ground = Image.fromarray(flat, "RGBA")
    save(Image.fromarray(stone_pixels, "RGBA"), out / "stone.rgba")

    def shared(x: int, end: int, run: int) -> tuple[float, float]:
        """Bottom row and face height where this run meets column x."""
        for _, other_end, other_run in columns.get(x, []):
            if abs(other_end - end) <= 5:
                return (end + other_end) / 2, (run + other_run) / 2
        return end, run

    for x, column in columns.items():
        for start, end, run in column:
            (left_end, left_run), (right_end, right_run) = (shared(x - 1, end, run),
                                                            shared(x + 1, end, run))
            edges = ((x, left_end, left_run), (x + 1, right_end, right_run))
            top = [(world(px, start), px / width, start / height) for px, _, _ in edges]
            lip = [(world(px, e - n), px / width, (e - n) / height) for px, e, n in edges]
            quad("stone.rgba", 1.0, [top[0], top[1], lip[1], lip[0]])
            if left_run or right_run:
                foot = [(world(px, e, -n), px / width, (e - 0.5) / height) for px, e, n in edges]
                quad("stone.rgba", 0.8, [lip[0], lip[1], foot[1], foot[0]])

    save(ground, out / "ground.rgba")
    for top in range(0, height, 8):
        for left in range(0, width, 8):
            if not ground.crop((left, top, left + 8, top + 8)).getbbox():
                continue
            region = heights.region(left + 4, top + 4)
            corners = []
            for px, py in ((left, top), (left + 8, top), (left + 8, top + 8), (left, top + 8)):
                level = heights.level(region, px, py)
                corners.append((world(px, py, level), px / width, py / height))
            quad("ground.rgba", 1.0, corners)

    # Side faces under every southern edge of the ground, from the cliff rock.
    rock = Image.open(map_dir / "bg2.png").convert("RGBA").crop((0, 112, 64, 144))
    save(rock, out / "rock.rgba")
    alpha = ground.getchannel("A").load()
    depth = 3.0
    for y in range(1, height):
        # Only real ledges: jagged outlines of a few pixels would leave fringes.
        ledge = [x < width and alpha[x, y - 1] > 0 and alpha[x, y] == 0 for x in range(width + 1)]
        start = None
        for x, is_edge in enumerate(ledge):
            if is_edge and start is None:
                start = x
            elif not is_edge and start is not None:
                if x - start < 16:
                    ledge[start:x] = [False] * (x - start)
                start = None
        run = None
        for x in range(width + 1):
            edge = ledge[x]
            if edge and run is None:
                run = x
            if run is not None and (not edge or (x % 8 == 0 and x > run)):
                u0 = (run % 64) / 64
                u1 = u0 + (x - run) / 64
                region = heights.region((run + x) / 2, y - 4)
                if region is None or region["kind"] != "hanging":
                    first = heights.level(region, run, y)
                    last = heights.level(region, x, y)
                    quad("rock.rgba", 0.62,
                         [(world(run, y, first), u0, 0), (world(x, y, last), u1, 0),
                          (world(x, y, last, -depth), u1, 1),
                          (world(run, y, first, -depth), u0, 1)])
                run = x if edge else None

    # Trees and wooden pieces are solids standing on their lowest row. The
    # front view from the original camera is still the original graphic: depth
    # is added along that camera's view, which does not move anything on screen.
    reference = math.radians(shape)      # the pitch the shapes are built for
    view = (0.0, -math.sin(reference), math.cos(reference))

    def solid(name: str, image: Image.Image, left: int, top: int,
              depth: np.ndarray, rim: float, lean: float = 0.0) -> None:
        # Screen rows become height along a slightly leaning axis: fully upright
        # solids come out half as tall again when seen from the side.
        axis = (0.0, math.sin(lean), math.cos(lean))
        foot_row = top + image.height
        level = heights.at(left + image.width / 2, min(foot_row, height - 1))
        _, base_y, base_z = world(width / 2, foot_row, level)
        alpha = np.array(image)[..., 3] > 0

        def point(x: int, y: int, offset: float):
            up = (image.height - y) / 8 / math.sin(reference + lean)
            return ((left + x - width / 2) / 8 + view[0] * offset,
                    base_y + axis[1] * up + view[1] * offset,
                    base_z + axis[2] * up + view[2] * offset)

        step = 2
        for y in range(0, image.height, step):
            for x in range(0, image.width, step):
                if not alpha[y:y + step, x:x + step].any():
                    continue
                x1, y1 = min(x + step, image.width), min(y + step, image.height)
                corners = ((x, y), (x1, y), (x1, y1), (x, y1))
                for side, tint in ((1, 1.0), (-1, 0.72)):
                    quad(name, tint, [
                        (point(cx, cy, side * (depth[cy, cx] + rim) / 8),
                         cx / image.width, cy / image.height) for cx, cy in corners])
        if not rim:
            return
        # Extruded pieces need walls along their outline.
        padded = np.pad(alpha, 1)
        for y, x in zip(*np.nonzero(alpha)):
            u, v = (x + 0.5) / image.width, (y + 0.5) / image.height
            for dx, dy, edge in ((-1, 0, ((0, 0), (0, 1))), (1, 0, ((1, 0), (1, 1))),
                                 (0, -1, ((0, 0), (1, 0))), (0, 1, ((0, 1), (1, 1)))):
                if padded[y + 1 + dy, x + 1 + dx]:
                    continue
                (ax, ay), (bx, by) = edge
                quad(name, 0.62, [(point(x + cx, y + cy, side * rim / 8), u, v)
                                  for cx, cy, side in ((ax, ay, 1), (bx, by, 1),
                                                       (bx, by, -1), (ax, ay, -1))])

    save(tree, out / "tree.rgba")
    canopy_depth = half_thickness(tree, 26, 0.8)
    for left, top in trees:
        solid("tree.rgba", tree, left, top, canopy_depth, 0.0, TREE_LEAN)
    for index, (left, top, card) in enumerate(standing):
        save(card, out / f"card{index}.rgba")
        solid(f"card{index}.rgba", card, left, top,
              np.zeros((card.height + 1, card.width + 1)), 4.0)
    print(f"{len(trees)} trees, {len(standing)} wooden pieces, "
          f"{int(stones.sum())} stone pixels")

    record = json.loads(render.read_text())
    for sprite in record["sprites"]:
        anchor_x, anchor_y = sprite["screen_foot_anchor"]
        if not sprite.get("visible_pixels") or not (0 <= anchor_x <= 240 and 0 <= anchor_y <= 192):
            continue  # unused and off-screen OAM slots
        image = Image.open(render.parent / sprite["texture_file"]).convert("RGBA")
        foot_x = camera_x + anchor_x
        foot_y = camera_y + anchor_y
        name = f"actor{sprite['oam_index']}.rgba"
        save(image, out / name)
        if image.height <= 8:  # shadow
            quad(name, 1.0, [(world(px, py, heights.at(px, py), 0.05), u, v)
                             for px, py, u, v in (
                                 (foot_x - image.width / 2, foot_y - image.height, 0, 0),
                                 (foot_x + image.width / 2, foot_y - image.height, 1, 0),
                                 (foot_x + image.width / 2, foot_y, 1, 1),
                                 (foot_x - image.width / 2, foot_y, 0, 1))])
            continue
        fx, fy, fz = world(foot_x, foot_y, heights.at(foot_x, foot_y), 0.05)
        # A camera-facing card has one depth; take that of an upright figure
        # at mid-body so it sorts correctly against the solids around it.
        slide = image.height / 16 / math.tan(reference)
        lines.append(f"sprite {name} {fx + slide * toward_camera[0]:.4f} "
                     f"{fy + slide * toward_camera[1]:.4f} {fz + slide * toward_camera[2]:.4f} "
                     f"{image.width / 8} {image.height / 8}")

    distance = 120.0
    target = world(width / 2, height / 2)
    position = (target[0] + distance * math.sin(pitch) * math.sin(yaw),
                target[1] - distance * math.sin(pitch) * math.cos(yaw),
                target[2] + distance * math.cos(pitch))
    view_height = height / 8 + 4
    header = ["size 960 1280", "clear %d %d %d" % SKY,
              "camera %.3f %.3f %.3f %.3f %.3f %.3f %.3f" % (*position, *target, view_height)]
    (out / "scene.txt").write_text("\n".join(header + lines) + "\n")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--map", type=Path, required=True)
    parser.add_argument("--area", type=Path, required=True,
                        help="relief description, tools/remaster_areas/*.json")
    parser.add_argument("--render", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--yaw", type=float, default=0.0)
    parser.add_argument("--pitch", type=float, default=DEFAULT_PITCH_DEGREES)
    parser.add_argument("--shape-pitch", type=float,
                        help="keep the geometry built for this pitch, so --pitch only moves the camera")
    args = parser.parse_args()
    try:
        build(args.map, args.area, args.render, args.out, args.yaw, args.pitch,
              args.shape_pitch)
    except ValueError as exc:
        parser.error(str(exc))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
