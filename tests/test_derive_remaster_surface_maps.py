from __future__ import annotations

import hashlib
import json
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.derive_remaster_surface_maps import (
    DerivationError,
    derive_maps,
    generate_surface_maps,
)
from tools.validate_remaster_asset_manifest import validate_manifest


GAME = "Summon Night: Swordcraft Story 2"
ROM_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"


class DeriveRemasterSurfaceMapsTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        (self.root / "build/captures").mkdir(parents=True)
        (self.root / "build/assets").mkdir(parents=True)
        capture = self.root / "build/captures/town.json"
        capture.write_text('{"label":"town"}', encoding="utf-8")
        self.capture_hash = self.digest(capture)
        self.evidence_paths = {
            "screenshot": self.root / "build/captures/town.png",
            "vram": self.root / "build/captures/town.vram.bin",
            "palette": self.root / "build/captures/town.pal.bin",
            "oam": self.root / "build/captures/town.oam.bin",
            "io": self.root / "build/captures/town.io.bin",
        }
        for role, evidence_path in self.evidence_paths.items():
            evidence_path.write_bytes(f"source-{role}".encode("ascii"))

        self.albedo_path = self.root / "build/assets/house-wall.png"
        source = Image.new("RGBA", (4, 4), (40, 50, 60, 255))
        source.putpixel((1, 1), (255, 255, 255, 255))
        source.putpixel((2, 1), (190, 100, 60, 255))
        source.putpixel((0, 0), (10, 20, 30, 0))
        source.save(self.albedo_path)
        self.albedo_hash = self.digest(self.albedo_path)
        self.manifest_path = self.root / "build/remaster-scenes/town/manifest.json"
        self.manifest_path.parent.mkdir(parents=True)
        self.manifest_path.write_text(json.dumps({
            "format_version": 1,
            "game": GAME,
            "rom": {"sha1": ROM_SHA1, "region": "USA"},
            "captures": [{
                "id": "town_capture",
                "path": "build/captures/town.json",
                "sha256": self.capture_hash,
                "evidence_files": [
                    {
                        "role": role,
                        "path": path.relative_to(self.root).as_posix(),
                        "sha256": self.digest(path),
                    }
                    for role, path in self.evidence_paths.items()
                ],
            }],
            "assets": [{
                "id": "house_wall_albedo",
                "kind": "albedo",
                "path": "build/assets/house-wall.png",
                "sha256": self.albedo_hash,
                "source": {
                    "kind": "gba_bg_capture",
                    "capture_id": "town_capture",
                    "background_index": 0,
                    "tile_numbers": [12, 13, 14],
                },
            }],
            "geometry": [],
            "materials": [{
                "id": "house_wall",
                "albedo_asset_id": "house_wall_albedo",
            }],
        }, indent=2), encoding="utf-8")

    def tearDown(self) -> None:
        self.temp.cleanup()

    @staticmethod
    def digest(path: Path) -> str:
        return hashlib.sha256(path.read_bytes()).hexdigest()

    def test_derives_height_and_normal_from_original_pixels(self) -> None:
        result = generate_surface_maps(
            self.manifest_path, self.root, "house_wall_albedo",
        )
        height_path = self.root / result["height_path"]
        normal_path = self.root / result["normal_path"]
        self.assertTrue(height_path.is_file())
        self.assertTrue(normal_path.is_file())
        self.assertEqual(self.digest(height_path), result["height_sha256"])
        self.assertEqual(self.digest(normal_path), result["normal_sha256"])
        with Image.open(height_path) as height:
            self.assertEqual(height.mode, "LA")
            self.assertEqual(height.size, (4, 4))
        with Image.open(normal_path) as normal:
            self.assertEqual(normal.mode, "RGBA")
            self.assertEqual(normal.size, (4, 4))
            self.assertEqual(normal.getpixel((0, 0)), (128, 128, 255, 0))
        manifest = json.loads(self.manifest_path.read_text(encoding="utf-8"))
        self.assertEqual(len(manifest["assets"]), 3)
        self.assertEqual(manifest["materials"][0]["normal_map_asset_id"], "house_wall_albedo_normal_v1")
        self.assertEqual(manifest["materials"][0]["height_map_asset_id"], "house_wall_albedo_height_v1")
        self.assertEqual(
            manifest["assets"][2]["source"]["parent_asset_ids"],
            ["house_wall_albedo"],
        )
        report = validate_manifest(self.manifest_path, self.root)
        self.assertIn("assets: 3 (all original or derived from original)", report)

    def test_derivation_is_deterministic(self) -> None:
        with Image.open(self.albedo_path) as source_a:
            height_a, normal_a = derive_maps(source_a, 1.6)
        with Image.open(self.albedo_path) as source_b:
            height_b, normal_b = derive_maps(source_b, 1.6)
        self.assertEqual(height_a.tobytes(), height_b.tobytes())
        self.assertEqual(normal_a.tobytes(), normal_b.tobytes())

    def test_alpha_silhouette_uses_alpha_not_color_and_adds_edge_bevel(self) -> None:
        alpha_a = Image.new("RGBA", (7, 7), (250, 0, 0, 0))
        alpha_b = Image.new("RGBA", (7, 7), (0, 220, 255, 0))
        for y in range(1, 6):
            for x in range(1, 6):
                alpha_a.putpixel((x, y), (255, x * 20, y * 15, 255))
                alpha_b.putpixel((x, y), (x * 7, 255, y * 31, 255))

        height_a, normal_a = derive_maps(
            alpha_a, 1.6, "alpha_silhouette", alpha_depth_pixels=3.0,
        )
        height_b, normal_b = derive_maps(
            alpha_b, 1.6, "alpha_silhouette", alpha_depth_pixels=3.0,
        )
        self.assertEqual(height_a.tobytes(), height_b.tobytes())
        self.assertEqual(normal_a.tobytes(), normal_b.tobytes())
        self.assertEqual(height_a.getpixel((0, 0)), (0, 0))
        self.assertLess(height_a.getpixel((1, 3))[0], height_a.getpixel((3, 3))[0])
        self.assertEqual(normal_a.getpixel((0, 0)), (128, 128, 255, 0))

    def test_generate_manifest_records_alpha_silhouette_derivation(self) -> None:
        result = generate_surface_maps(
            self.manifest_path, self.root, "house_wall_albedo",
            height_source="alpha_silhouette", alpha_depth_pixels=2.5,
        )
        self.assertEqual(result["height_source"], "alpha_silhouette")
        self.assertEqual(result["alpha_depth_pixels"], 2.5)
        manifest = json.loads(self.manifest_path.read_text(encoding="utf-8"))
        methods = [
            item["source"]["method"]
            for item in manifest["assets"]
            if item["kind"] in {"height_map", "normal_map"}
        ]
        self.assertEqual(len(methods), 2)
        self.assertTrue(all("original_albedo_alpha_silhouette_chamfer_v1" in item for item in methods))
        self.assertTrue(all("alpha_depth_pixels=2.5" in item for item in methods))
        validate_manifest(self.manifest_path, self.root)

    def test_rejects_invalid_height_source_and_alpha_depth(self) -> None:
        with self.assertRaisesRegex(DerivationError, "height source"):
            derive_maps(Image.new("RGBA", (2, 2)), 1.0, "guessed")
        with self.assertRaisesRegex(DerivationError, "between 1 and 64"):
            derive_maps(Image.new("RGBA", (2, 2)), 1.0, "alpha_silhouette", 0.0)

    def test_rejects_tampered_source_hash(self) -> None:
        self.albedo_path.write_bytes(self.albedo_path.read_bytes() + b"changed")
        with self.assertRaisesRegex(DerivationError, "SHA-256"):
            generate_surface_maps(self.manifest_path, self.root, "house_wall_albedo")

    def test_rejects_non_original_parent(self) -> None:
        manifest = json.loads(self.manifest_path.read_text(encoding="utf-8"))
        manifest["assets"][0]["source"]["kind"] = "external_asset"
        self.manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
        with self.assertRaisesRegex(DerivationError, "provenance validation failed"):
            generate_surface_maps(self.manifest_path, self.root, "house_wall_albedo")

    def test_rejects_output_outside_build(self) -> None:
        with self.assertRaisesRegex(DerivationError, "under build"):
            generate_surface_maps(
                self.manifest_path, self.root, "house_wall_albedo",
                output_dir="../external",
            )

    def test_rejects_invalid_normal_strength(self) -> None:
        with self.assertRaisesRegex(DerivationError, "between 0 and 8"):
            generate_surface_maps(
                self.manifest_path, self.root, "house_wall_albedo",
                normal_strength=9.0,
            )

    def test_rejects_duplicate_derived_ids(self) -> None:
        generate_surface_maps(self.manifest_path, self.root, "house_wall_albedo")
        with self.assertRaisesRegex(DerivationError, "already exist"):
            generate_surface_maps(self.manifest_path, self.root, "house_wall_albedo")


if __name__ == "__main__":
    unittest.main()
