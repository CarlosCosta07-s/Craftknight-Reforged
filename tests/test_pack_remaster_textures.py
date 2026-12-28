from __future__ import annotations

import hashlib
import json
import struct
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.pack_remaster_textures import TexturePackError, pack_remaster_textures
from tools.validate_remaster_asset_manifest import ROM_SHA1, validate_manifest


class PackRemasterTexturesTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        (self.root / "build/captures").mkdir(parents=True)
        (self.root / "build/assets").mkdir(parents=True)
        (self.root / "build/scenes/town").mkdir(parents=True)

        self.capture_files = {
            "screenshot": self.root / "build/captures/town.png",
            "vram": self.root / "build/captures/town.vram.bin",
            "palette": self.root / "build/captures/town.pal.bin",
            "oam": self.root / "build/captures/town.oam.bin",
            "io": self.root / "build/captures/town.io.bin",
        }
        Image.new("RGB", (240, 160), (12, 24, 36)).save(self.capture_files["screenshot"])
        for role, path in self.capture_files.items():
            if role != "screenshot":
                path.write_bytes(f"raw-{role}".encode("ascii"))

        self.bg_path = self.root / "build/assets/bg0.png"
        Image.new("RGBA", (16, 16), (40, 50, 60, 255)).save(self.bg_path)
        self.sprite_path = self.root / "build/assets/player.png"
        Image.new("RGBA", (8, 8), (100, 110, 120, 255)).save(self.sprite_path)

        def digest(path: Path) -> str:
            return hashlib.sha256(path.read_bytes()).hexdigest()

        capture_evidence = [
            {
                "role": role,
                "path": path.relative_to(self.root).as_posix(),
                "sha256": digest(path),
            }
            for role, path in self.capture_files.items()
        ]
        self.manifest_path = self.root / "build/scenes/town/manifest.json"
        self.manifest = {
            "format_version": 1,
            "game": "Summon Night: Swordcraft Story 2",
            "rom": {"sha1": ROM_SHA1, "region": "USA"},
            "captures": [{
                "id": "town_capture",
                "path": "build/captures/town.json",
                "sha256": None,
                "evidence_files": capture_evidence,
            }],
            "assets": [
                {
                    "id": "bg0_albedo",
                    "kind": "albedo",
                    "path": "build/assets/bg0.png",
                    "sha256": digest(self.bg_path),
                    "source": {
                        "kind": "gba_bg_capture",
                        "capture_id": "town_capture",
                        "background_index": 0,
                        "tile_numbers": [4, 5, 6],
                    },
                },
                {
                    "id": "obj_oam_003_frame0",
                    "kind": "sprite_texture",
                    "path": "build/assets/player.png",
                    "sha256": digest(self.sprite_path),
                    "source": {
                        "kind": "gba_obj_capture",
                        "capture_id": "town_capture",
                        "oam_indices": [3],
                        "tile_numbers": [12],
                        "color_depth": "8bpp",
                        "palette_bank": None,
                        "priority": 1,
                        "hflip": True,
                        "vflip": False,
                    },
                },
            ],
            "geometry": [],
            "materials": [{"id": "ground", "albedo_asset_id": "bg0_albedo"}],
        }
        capture_manifest = {
            "label": "town",
            "format_version": 1,
            "screenshot": {"file": "town.png"},
            "regions": {
                role: {"file": path.name}
                for role, path in self.capture_files.items()
                if role != "screenshot"
            },
        }
        capture_json = self.root / "build/captures/town.json"
        capture_json.write_text(json.dumps(capture_manifest), encoding="utf-8")
        self.manifest["captures"][0]["sha256"] = digest(capture_json)
        self.manifest_path.write_text(json.dumps(self.manifest, indent=2), encoding="utf-8")
        self.output_path = Path("build/scenes/town/textures.snrtx")

    def tearDown(self) -> None:
        self.temp.cleanup()

    def test_packs_verified_bg_and_obj_pixels_with_source_metadata(self) -> None:
        result = pack_remaster_textures(
            self.manifest_path, self.output_path, self.root
        )
        packed_path = self.root / result["path"]
        packed = packed_path.read_bytes()
        magic, version, count = struct.unpack_from("<8sHH", packed, 0)
        self.assertEqual((magic, version, count), (b"SNRTX001", 1, 2))
        self.assertEqual(packed[12:32], bytes.fromhex(ROM_SHA1))
        self.assertEqual(result["environment_albedo_count"], 1)
        self.assertEqual(result["sprite_texture_count"], 1)

        record_format = "<HBBHHBBBBHI"
        fields = struct.unpack_from(record_format, packed, 32)
        id_length, kind, source_index, width, height = fields[:5]
        color_depth, palette_bank, priority, flags, tile_count, pixel_bytes = fields[5:]
        self.assertEqual(
            (kind, source_index, width, height, color_depth, palette_bank,
             priority, flags, tile_count, pixel_bytes),
            (1, 0, 16, 16, 0, 255, 255, 0, 3, 16 * 16 * 4),
        )
        asset_id = packed[32 + struct.calcsize(record_format):
                          32 + struct.calcsize(record_format) + id_length].decode("ascii")
        self.assertEqual(asset_id, "bg0_albedo")

        report = validate_manifest(self.manifest_path, self.root)
        self.assertIn("assets: 2 (all original or derived from original)", report)

    def test_skips_derived_surface_maps_but_keeps_original_albedo(self) -> None:
        normal = self.root / "build/assets/bg0-normal.png"
        Image.new("RGBA", (16, 16), (128, 128, 255, 255)).save(normal)
        self.manifest["assets"].append({
            "id": "bg0_normal",
            "kind": "normal_map",
            "path": "build/assets/bg0-normal.png",
            "sha256": hashlib.sha256(normal.read_bytes()).hexdigest(),
            "source": {
                "kind": "derived_from_original",
                "capture_id": "town_capture",
                "parent_asset_ids": ["bg0_albedo"],
                "method": "test-only normal derivative",
            },
        })
        self.manifest["materials"][0]["normal_map_asset_id"] = "bg0_normal"
        self.manifest_path.write_text(json.dumps(self.manifest), encoding="utf-8")
        result = pack_remaster_textures(
            self.manifest_path, self.output_path, self.root
        )
        self.assertEqual(result["texture_count"], 2)

    def test_rejects_sprite_priority_outside_gba_range(self) -> None:
        self.manifest["assets"][1]["source"]["priority"] = 4
        self.manifest_path.write_text(json.dumps(self.manifest), encoding="utf-8")
        with self.assertRaisesRegex(TexturePackError, "OAM metadata"):
            pack_remaster_textures(self.manifest_path, self.output_path, self.root)

    def test_rejects_sprite_png_that_is_not_rgba(self) -> None:
        Image.new("RGB", (8, 8), (1, 2, 3)).save(self.sprite_path)
        self.manifest["assets"][1]["sha256"] = hashlib.sha256(
            self.sprite_path.read_bytes()
        ).hexdigest()
        self.manifest_path.write_text(json.dumps(self.manifest), encoding="utf-8")
        with self.assertRaisesRegex(TexturePackError, "RGBA PNG"):
            pack_remaster_textures(self.manifest_path, self.output_path, self.root)

    def test_rejects_output_outside_build(self) -> None:
        with self.assertRaisesRegex(TexturePackError, "inside ignored build"):
            pack_remaster_textures(
                self.manifest_path, Path("../textures.snrtx"), self.root
            )

    def test_refuses_to_overwrite_existing_pack(self) -> None:
        output = self.root / self.output_path
        output.write_bytes(b"existing")
        with self.assertRaisesRegex(TexturePackError, "refusing to overwrite"):
            pack_remaster_textures(self.manifest_path, self.output_path, self.root)

    def test_rejects_unpinned_rom_identity(self) -> None:
        self.manifest["rom"]["sha1"] = "0" * 40
        self.manifest_path.write_text(json.dumps(self.manifest), encoding="utf-8")
        with self.assertRaisesRegex(TexturePackError, "manifest validation failed"):
            pack_remaster_textures(self.manifest_path, self.output_path, self.root)


if __name__ == "__main__":
    unittest.main()
