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

from PIL import Image

PITCH = math.radians(40)          # original view, measured from straight down
SKY = (31, 123, 255)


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


def fill_holes(ground: Image.Image, covered: Image.Image) -> Image.Image:
    """Tiles hidden under objects are blank in the game; repeat a neighbour."""
    out = ground.copy()
    for ty in range(0, out.height, 8):
        for tx in range(0, out.width, 8):
            box = (tx, ty, tx + 8, ty + 8)
            if out.crop(box).getbbox() or not covered.crop(box).getbbox():
                continue
            for step in range(1, 12):
                for sx in (tx - 8 * step, tx + 8 * step):
                    tile = out.crop((sx, ty, sx + 8, ty + 8)) if 0 <= sx < out.width else None
                    if tile and tile.getchannel("A").getextrema() == (255, 255):
                        out.paste(tile, box)
                        break
                else:
                    continue
                break
    return out


def build(map_dir: Path, capture: Path, render: Path, out: Path, yaw_deg: float,
          pitch_deg: float) -> None:
    out.mkdir(parents=True, exist_ok=True)
    layers = json.loads((map_dir / "layers.json").read_text())
    ground = Image.open(map_dir / "bg2.png").convert("RGBA")
    objects = Image.open(map_dir / "bg1.png").convert("RGBA")
    ground = fill_holes(ground, objects)
    width, height = ground.size
    camera_x, camera_y = layers["bg2"]["camera"]
    stretch = 1 / math.cos(PITCH)     # keeps the original proportions on screen

    def world(px: float, py: float, z: float = 0.0) -> tuple[float, float, float]:
        return ((px - width / 2) / 8, (height / 2 - py) / 8 * stretch, z)

    lines: list[str] = []

    def quad(name: str, tint: float, corners) -> None:
        lines.append(f"quad {name} {tint} " +
                     " ".join(f"{x:.4f} {y:.4f} {z:.4f} {u:.5f} {v:.5f}"
                              for (x, y, z), u, v in corners))

    save(ground, out / "ground.rgba")
    quad("ground.rgba", 1.0, [(world(0, 0), 0, 0), (world(width, 0), 1, 0),
                              (world(width, height), 1, 1), (world(0, height), 0, 1)])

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
            if run is not None and (not edge or (x % 64 == 0 and x > run)):
                u0 = (run % 64) / 64
                u1 = u0 + (x - run) / 64
                quad("rock.rgba", 0.62, [(world(run, y), u0, 0), (world(x, y), u1, 0),
                                         (world(x, y, -depth), u1, 1),
                                         (world(run, y, -depth), u0, 1)])
                run = x if edge else None

    # Objects stand up on their lowest row; tall clusters are cut into bands.
    cards = 0
    for left, top, card in components(objects):
        for band in range(0, card.height, 48):
            piece = card.crop((0, band, card.width, min(band + 48, card.height)))
            box = piece.getbbox()
            if not box:
                continue
            piece = piece.crop(box)
            x, y = left + box[0], top + band + box[1]
            save(piece, out / f"card{cards}.rgba")
            fx, fy, fz = world(x + piece.width / 2, y + piece.height)
            lines.append(f"sprite card{cards}.rgba {fx:.4f} {fy:.4f} {fz + 0.02:.4f} "
                         f"{piece.width / 8} {piece.height / 8}")
            cards += 1

    record = json.loads(render.read_text())
    for sprite in record["sprites"]:
        anchor_x, anchor_y = sprite["screen_foot_anchor"]
        if not sprite.get("visible_pixels") or not (0 <= anchor_x <= 240 and 0 <= anchor_y <= 192):
            continue  # unused and off-screen OAM slots
        image = Image.open(render.parent / sprite["texture_file"]).convert("RGBA")
        foot_x = camera_x + sprite["screen_foot_anchor"][0]
        foot_y = camera_y + sprite["screen_foot_anchor"][1]
        save(image, out / f"actor{sprite['oam_index']}.rgba")
        fx, fy, fz = world(foot_x, foot_y)
        lines.append(f"sprite actor{sprite['oam_index']}.rgba {fx:.4f} {fy - 0.3:.4f} "
                     f"{fz + 0.05:.4f} {image.width / 8} {image.height / 8}")

    yaw, pitch = math.radians(yaw_deg), math.radians(pitch_deg)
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
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--render", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--yaw", type=float, default=0.0)
    parser.add_argument("--pitch", type=float, default=math.degrees(PITCH))
    args = parser.parse_args()
    build(args.map, args.capture, args.render, args.out, args.yaw, args.pitch)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
