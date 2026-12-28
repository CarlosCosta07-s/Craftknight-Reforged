from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from PIL import Image

from tools.build_remaster_capture_manifest import (
    CaptureManifestError,
    build_scene_manifest,
)
from tools.validate_remaster_asset_manifest import ROM_SHA1, validate_manifest


class BuildRemasterCaptureManifestTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.capture_dir = self.root / "build/ui-captures"
        self.render_dir = self.capture_dir / "town-rendered"
        self.sprite_dir = self.render_dir / "town.obj-textures"
        self.sprite_dir.mkdir(parents=True)
        Image.new("RGB", (240, 160), (12, 24, 36)).save(self.capture_dir / "town.png")
        for name, payload in {
            "town.vram.bin": b"vram-data",
            "town.pal.bin": b"palette-data",
            "town.oam.bin": b"oam-data",
            "town.io.bin": b"io-data",
        }.items():
            (self.capture_dir / name).write_bytes(payload)

        self.capture_path = self.capture_dir / "town.json"
        self.capture_path.write_text(json.dumps({
            "format_version": 1,
            "label": "town",
            "screenshot": {
                "file": "town.png", "width": 240, "height": 160,
                "format": "RGB PNG",
            },
            "regions": {
                "vram": {"file": "town.vram.bin", "bytes": len(b"vram-data")},
                "palette": {"file": "town.pal.bin", "bytes": len(b"palette-data")},
                "oam": {"file": "town.oam.bin", "bytes": len(b"oam-data")},
                "io": {"file": "town.io.bin", "bytes": len(b"io-data")},
            },
        }), encoding="utf-8")

        Image.new("RGBA", (240, 160), (20, 40, 60, 255)).save(
            self.render_dir / "town.bg0.png"
        )
        Image.new("RGBA", (8, 8), (255, 0, 0, 255)).save(
            self.sprite_dir / "obj-oam-002.png"
        )
        self.render_path = self.render_dir / "town.render.json"
        self.render_path.write_text(json.dumps({
            "format_version": 1,
            "label": "town",
            "source_capture": "town.json",
            "display_mode": 0,
            "backgrounds": [{"bg": 0, "tile_numbers": [4, 5, 6]}],
            "obj_texture_files": [{
                "file": "town.obj-textures/obj-oam-002.png",
                "oam_index": 2,
                "tile_number": 37,
                "x": 7,
                "y": -3,
                "width": 8,
                "height": 8,
                "color_depth": "8bpp",
                "palette_bank": None,
                "priority": 1,
                "hflip": True,
                "vflip": False,
            }],
        }), encoding="utf-8")
        self.rom_path = self.root / "SummonNight2.gba"
        self.rom_path.write_bytes(b"local-rom-placeholder")
        self.output_path = Path("build/remaster-scenes/town/manifest.json")

    def tearDown(self) -> None:
        self.temp.cleanup()

    def build(self) -> dict:
        with patch(
            "tools.build_remaster_capture_manifest.sha1_file", return_value=ROM_SHA1
        ):
            return build_scene_manifest(
                self.capture_path, self.render_path, self.rom_path,
                self.output_path, self.root,
            )

    def test_registers_original_bg_and_obj_with_raw_evidence_hashes(self) -> None:
        result = self.build()
        self.assertEqual(len(result["assets"]), 2)
        bg = next(item for item in result["assets"] if item["kind"] == "albedo")
        sprite = next(item for item in result["assets"] if item["kind"] == "sprite_texture")
        self.assertEqual(bg["source"]["tile_numbers"], [4, 5, 6])
        self.assertEqual(sprite["source"]["oam_indices"], [2])
        self.assertEqual(sprite["source"]["tile_numbers"], [37])
        self.assertEqual(sprite["source"]["screen_x"], 7)
        self.assertEqual(sprite["source"]["screen_y"], -3)
        self.assertEqual(sprite["source"]["width"], 8)
        self.assertEqual(sprite["source"]["height"], 8)
        roles = {
            item["role"] for item in result["captures"][0]["evidence_files"]
        }
        self.assertTrue({"screenshot", "vram", "palette", "oam", "io", "render_metadata"} <= roles)
        report = validate_manifest(
            self.root / self.output_path, self.root
        )
        self.assertIn("assets: 2 (all original or derived from original)", report)

    def test_registers_original_bg_tiles_and_captured_tilemap_cells(self) -> None:
        tile_dir = self.render_dir / "town.bg0-tiles"
        tile_dir.mkdir()
        tile_path = tile_dir / "bg0-tile-0004-palette-02.png"
        Image.new("RGBA", (8, 8), (0, 0, 255, 255)).save(tile_path)
        tile_asset_id = "bg0_tile_0004_pal_02"
        cells = [{
            "cell_x": x,
            "cell_y": y,
            "tile_number": 4 if (x, y) == (0, 0) else 0,
            "palette_bank": 2 if (x, y) == (0, 0) else 0,
            "hflip": (x, y) == (0, 0),
            "vflip": False,
            "asset_id": tile_asset_id if (x, y) == (0, 0) else None,
            "texture_file": (
                "town.bg0-tiles/bg0-tile-0004-palette-02.png"
                if (x, y) == (0, 0) else None
            ),
        } for y in range(32) for x in range(32)]
        rendered = json.loads(self.render_path.read_text(encoding="utf-8"))
        rendered["backgrounds"][0].update({
            "color_depth": "4bpp",
            "scroll": [3, 5],
            "tilemap": {
                "priority": 1,
                "width_tiles": 32,
                "height_tiles": 32,
                "scroll": [3, 5],
                "char_base": "0x00000",
                "screen_base": "0x00800",
                "color_depth": "4bpp",
                "cells": cells,
            },
            "tile_textures": [{
                "asset_id": tile_asset_id,
                "tile_number": 4,
                "palette_bank": 2,
                "color_depth": "4bpp",
                "file": "town.bg0-tiles/bg0-tile-0004-palette-02.png",
                "width": 8,
                "height": 8,
                "usage_count": 1,
            }],
        })
        self.render_path.write_text(json.dumps(rendered), encoding="utf-8")

        result = self.build()
        tile_asset = next(
            item for item in result["assets"] if item["kind"] == "tile_texture"
        )
        self.assertEqual(tile_asset["id"], tile_asset_id)
        self.assertEqual(tile_asset["source"]["tile_numbers"], [4])
        self.assertEqual(tile_asset["source"]["palette_bank"], 2)
        self.assertEqual(len(result["tilemaps"]), 1)
        tilemap = result["tilemaps"][0]
        self.assertEqual(tilemap["width_tiles"], 32)
        self.assertEqual(tilemap["height_tiles"], 32)
        self.assertEqual(tilemap["priority"], 1)
        self.assertEqual(tilemap["cells"][0]["tile_asset_id"], tile_asset_id)
        self.assertTrue(tilemap["cells"][0]["hflip"])
        self.assertIsNone(tilemap["cells"][1]["tile_asset_id"])
        report = validate_manifest(self.root / self.output_path, self.root)
        self.assertIn("tilemaps: 1", report)

    def test_rejects_rendered_bg_with_wrong_dimensions(self) -> None:
        Image.new("RGBA", (239, 160), (20, 40, 60, 255)).save(
            self.render_dir / "town.bg0.png"
        )
        with self.assertRaisesRegex(CaptureManifestError, "dimensions"):
            self.build()

    def test_rejects_obj_texture_dimensions_that_disagree_with_oam(self) -> None:
        Image.new("RGBA", (16, 8), (255, 0, 0, 255)).save(
            self.sprite_dir / "obj-oam-002.png"
        )
        with self.assertRaisesRegex(CaptureManifestError, "dimensions"):
            self.build()

    def test_rejects_wrong_rom_hash(self) -> None:
        with patch(
            "tools.build_remaster_capture_manifest.sha1_file", return_value="0" * 40
        ):
            with self.assertRaisesRegex(CaptureManifestError, "ROM SHA-1"):
                build_scene_manifest(
                    self.capture_path, self.render_path, self.rom_path,
                    self.output_path, self.root,
                )

    def test_rejects_render_metadata_for_another_capture(self) -> None:
        rendered = json.loads(self.render_path.read_text(encoding="utf-8"))
        rendered["source_capture"] = "different.json"
        self.render_path.write_text(json.dumps(rendered), encoding="utf-8")
        with self.assertRaisesRegex(CaptureManifestError, "does not describe"):
            self.build()

    def test_rejects_raw_region_size_mismatch(self) -> None:
        capture = json.loads(self.capture_path.read_text(encoding="utf-8"))
        capture["regions"]["vram"]["bytes"] += 1
        self.capture_path.write_text(json.dumps(capture), encoding="utf-8")
        with self.assertRaisesRegex(CaptureManifestError, "byte count"):
            self.build()

    def test_rejects_duplicate_oam_assets(self) -> None:
        rendered = json.loads(self.render_path.read_text(encoding="utf-8"))
        rendered["obj_texture_files"].append(dict(rendered["obj_texture_files"][0]))
        self.render_path.write_text(json.dumps(rendered), encoding="utf-8")
        with self.assertRaisesRegex(CaptureManifestError, "duplicated"):
            self.build()

    def test_refuses_to_overwrite_existing_scene_manifest(self) -> None:
        (self.root / self.output_path).parent.mkdir(parents=True)
        (self.root / self.output_path).write_text("existing", encoding="utf-8")
        with self.assertRaisesRegex(CaptureManifestError, "refusing to overwrite"):
            self.build()


if __name__ == "__main__":
    unittest.main()
