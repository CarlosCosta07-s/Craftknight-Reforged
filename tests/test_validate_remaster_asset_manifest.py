from __future__ import annotations

import hashlib
import json
import tempfile
import unittest
from pathlib import Path

from tools.validate_remaster_asset_manifest import ManifestError, validate_manifest

GAME = "Summon Night: Swordcraft Story 2"
ROM_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"


class RemasterAssetManifestTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        (self.root / "build" / "captures").mkdir(parents=True)
        (self.root / "build" / "assets").mkdir(parents=True)
        (self.root / "build" / "geometry").mkdir(parents=True)
        self.capture_path = self.root / "build/captures/town.json"
        self.capture_path.write_text(
            '{"label":"town","format_version":1}', encoding="utf-8"
        )
        self.evidence_paths = {
            "screenshot": self.root / "build/captures/town.png",
            "vram": self.root / "build/captures/town.vram.bin",
            "palette": self.root / "build/captures/town.pal.bin",
            "oam": self.root / "build/captures/town.oam.bin",
            "io": self.root / "build/captures/town.io.bin",
        }
        for role, evidence_path in self.evidence_paths.items():
            evidence_path.write_bytes(f"evidence-{role}".encode("ascii"))
        self.albedo_path = self.root / "build/assets/wall.png"
        self.albedo_path.write_bytes(b"original-wall-art")
        self.normal_path = self.root / "build/assets/wall-normal.png"
        self.normal_path.write_bytes(b"derived-normal")
        self.mesh_path = self.root / "build/geometry/wall.mesh"
        self.mesh_path.write_bytes(b"mesh-derived-from-map")
        self.manifest_path = self.root / "build/scene-assets.json"

    def tearDown(self) -> None:
        self.temp.cleanup()

    @staticmethod
    def digest(path: Path) -> str:
        return hashlib.sha256(path.read_bytes()).hexdigest()

    def base_manifest(self) -> dict:
        return {
            "format_version": 1,
            "game": GAME,
            "rom": {"sha1": ROM_SHA1, "region": "USA"},
            "captures": [{
                "id": "town_capture",
                "path": "build/captures/town.json",
                "sha256": self.digest(self.capture_path),
                "evidence_files": [
                    {"role": role, "path": path.relative_to(self.root).as_posix(),
                     "sha256": self.digest(path)}
                    for role, path in self.evidence_paths.items()
                ],
            }],
            "assets": [
                {
                    "id": "wall_albedo", "kind": "albedo",
                    "path": "build/assets/wall.png", "sha256": self.digest(self.albedo_path),
                    "source": {
                        "kind": "gba_bg_capture", "capture_id": "town_capture",
                        "background_index": 0, "tile_numbers": [1, 2, 3],
                    },
                },
                {
                    "id": "wall_normal", "kind": "normal_map",
                    "path": "build/assets/wall-normal.png", "sha256": self.digest(self.normal_path),
                    "source": {
                        "kind": "derived_from_original", "capture_id": "town_capture",
                        "parent_asset_ids": ["wall_albedo"],
                        "method": "hand-authored tangent normal derived from original wall pixels",
                    },
                },
            ],
            "geometry": [{
                "id": "wall_mesh", "path": "build/geometry/wall.mesh",
                "sha256": self.digest(self.mesh_path),
                "source": {
                    "kind": "reconstructed_from_original", "capture_id": "town_capture",
                    "parent_asset_ids": ["wall_albedo"],
                },
                "material_asset_ids": ["wall_albedo", "wall_normal"],
            }],
            "materials": [{
                "id": "wall_material", "albedo_asset_id": "wall_albedo",
                "normal_map_asset_id": "wall_normal",
            }],
        }

    def write_manifest(self, data: dict) -> None:
        self.manifest_path.write_text(json.dumps(data), encoding="utf-8")

    def test_accepts_original_art_and_derived_normal_map(self) -> None:
        self.write_manifest(self.base_manifest())
        report = validate_manifest(self.manifest_path, self.root)
        self.assertIn("assets: 2 (all original or derived from original)", report)

    def test_rejects_missing_raw_capture_evidence(self) -> None:
        data = self.base_manifest()
        data["captures"][0]["evidence_files"] = [
            item for item in data["captures"][0]["evidence_files"]
            if item["role"] != "vram"
        ]
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "missing required screenshot/VRAM"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_tampered_raw_capture_region(self) -> None:
        data = self.base_manifest()
        data["captures"][0]["evidence_files"][1]["sha256"] = "0" * 64
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "SHA-256"):
            validate_manifest(self.manifest_path, self.root)

    def _manifest_with_one_bg_tile(self) -> dict:
        data = self.base_manifest()
        tile_path = self.root / "build/assets/bg0-tile-0004-pal-02.png"
        tile_path.write_bytes(b"original-4bpp-bg-tile")
        tile_id = "bg0_tile_0004_pal_02"
        data["assets"].append({
            "id": tile_id,
            "kind": "tile_texture",
            "path": "build/assets/bg0-tile-0004-pal-02.png",
            "sha256": self.digest(tile_path),
            "source": {
                "kind": "gba_bg_capture",
                "capture_id": "town_capture",
                "background_index": 0,
                "tile_numbers": [4],
                "color_depth": "4bpp",
                "palette_bank": 2,
            },
        })
        data["materials"].append({
            "id": "bg0_tile_0004_material",
            "albedo_asset_id": tile_id,
        })
        data["tilemaps"] = [{
            "id": "bg0_tilemap",
            "background_index": 0,
            "priority": 1,
            "width_tiles": 1,
            "height_tiles": 1,
            "scroll": [0, 0],
            "char_base": "0x00000",
            "screen_base": "0x00800",
            "color_depth": "4bpp",
            "cells": [{
                "cell_x": 0,
                "cell_y": 0,
                "tile_number": 4,
                "palette_bank": 2,
                "hflip": True,
                "vflip": False,
                "tile_asset_id": tile_id,
            }],
        }]
        return data

    def test_accepts_tile_texture_linked_to_original_bg_cell(self) -> None:
        data = self._manifest_with_one_bg_tile()
        self.write_manifest(data)
        report = validate_manifest(self.manifest_path, self.root)
        self.assertIn("tilemaps: 1", report)

    def test_rejects_tilemap_cell_linked_to_wrong_original_tile(self) -> None:
        data = self._manifest_with_one_bg_tile()
        data["tilemaps"][0]["cells"][0]["tile_number"] = 5
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "does not match its original tile asset"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_unreferenced_original_tile_texture(self) -> None:
        data = self._manifest_with_one_bg_tile()
        data["tilemaps"][0]["cells"][0]["tile_asset_id"] = None
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "every original BG tile texture"):
            validate_manifest(self.manifest_path, self.root)

    def _append_sprite_source(self, data: dict, screen_x: int | None = 10,
                              screen_y: int | None = 20) -> None:
        sprite_path = self.root / "build/assets/source-sprite.png"
        sprite_path.write_bytes(b"original captured sprite")
        source = {
            "kind": "gba_obj_capture",
            "capture_id": "town_capture",
            "oam_indices": [5],
            "tile_numbers": [17],
            "width": 16,
            "height": 16,
            "color_depth": "4bpp",
            "palette_bank": 2,
            "priority": 1,
            "hflip": True,
            "vflip": False,
        }
        if screen_x is not None:
            source["screen_x"] = screen_x
        if screen_y is not None:
            source["screen_y"] = screen_y
        data["assets"].append({
            "id": "sprite_oam_005",
            "kind": "sprite_texture",
            "path": "build/assets/source-sprite.png",
            "sha256": self.digest(sprite_path),
            "source": source,
        })

    def test_accepts_sprite_with_signed_oam_screen_coordinates(self) -> None:
        data = self.base_manifest()
        self._append_sprite_source(data, -12, -9)
        self.write_manifest(data)
        report = validate_manifest(self.manifest_path, self.root)
        self.assertIn("assets: 3 (all original or derived from original)", report)

    def test_rejects_sprite_without_captured_oam_coordinates(self) -> None:
        data = self.base_manifest()
        self._append_sprite_source(data, None, 20)
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "screen coordinates"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_sprite_with_oam_coordinates_outside_signed_screen_range(self) -> None:
        data = self.base_manifest()
        self._append_sprite_source(data, 256, 20)
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "screen coordinates"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_external_source_kind(self) -> None:
        data = self.base_manifest()
        data["assets"][0]["source"] = {"kind": "external_art", "url": "https://example.com/texture.png"}
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "remote/external|forbidden source"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_asset_outside_build(self) -> None:
        data = self.base_manifest()
        data["assets"][0]["path"] = "../outside.png"
        self.write_manifest(data)
        with self.assertRaises(ManifestError):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_tampered_asset_hash(self) -> None:
        data = self.base_manifest()
        data["assets"][0]["sha256"] = "0" * 64
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "SHA-256"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_normal_map_without_original_parent(self) -> None:
        data = self.base_manifest()
        data["assets"][1]["source"]["parent_asset_ids"] = ["missing"]
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "unknown parent"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_geometry_without_original_reconstruction(self) -> None:
        data = self.base_manifest()
        data["geometry"][0]["source"]["kind"] = "downloaded_model"
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "reconstructed from original"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_wrong_game_identity(self) -> None:
        data = self.base_manifest()
        data["game"] = "Another Game"
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "target game"):
            validate_manifest(self.manifest_path, self.root)

    def test_rejects_wrong_rom_identity(self) -> None:
        data = self.base_manifest()
        data["rom"]["sha1"] = "0" * 40
        self.write_manifest(data)
        with self.assertRaisesRegex(ManifestError, "ROM SHA-1"):
            validate_manifest(self.manifest_path, self.root)


if __name__ == "__main__":
    unittest.main()
