from __future__ import annotations

import hashlib
import json
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from PIL import Image

from tools.analyze_gba_animation_sequence import (
    AnimationAnalysisError,
    analyze_animation_sequence,
)


class AnalyzeGbaAnimationSequenceTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.capture_dir = self.root / "build/ui-captures"
        self.capture_dir.mkdir(parents=True)
        self.sequence_label = "player-walk"
        self.sequence_path = self.capture_dir / f"{self.sequence_label}.sequence.json"
        self.output_path = self.capture_dir / f"{self.sequence_label}.animation-tracks.json"

    def tearDown(self) -> None:
        self.temp.cleanup()

    @staticmethod
    def digest(path: Path) -> str:
        return hashlib.sha256(path.read_bytes()).hexdigest()

    def sprite(
        self,
        oam_index: int = 5,
        tile_number: int = 100,
        x: int = 12,
        y: int = 20,
        object_mode: int = 0,
        width: int = 8,
        height: int = 8,
        palette_bank: int | None = 2,
        color_depth: str = "4bpp",
    ) -> dict:
        return {
            "oam_index": oam_index,
            "x": x,
            "y": y,
            "width": width,
            "height": height,
            "priority": 1,
            "tile_number": tile_number,
            "color_depth": color_depth,
            "palette_bank": palette_bank,
            "object_mode": object_mode,
            "hflip": False,
            "vflip": False,
            "visible_pixels": width * height,
            "screen_foot_anchor": [x + width / 2.0, y + height],
            "catalog_supported": object_mode == 0,
        }

    def make_sequence(self, frames: list[list[dict]], status: str = "complete",
                      include_ewram: bool = False) -> None:
        frame_records = []
        for index, sprites in enumerate(frames):
            label = f"{self.sequence_label}-{index:04d}"
            screenshot_name = f"{label}.png"
            screenshot_path = self.capture_dir / screenshot_name
            Image.new("RGB", (240, 160), (index, 20, 30)).save(screenshot_path)

            region_payloads = {
                "vram": bytes([index, 1, 2, 3]),
                "palette": bytes([index, 4, 5]),
                "oam": bytes([index, 6, 7, 8]),
                "io": bytes([index, 9]),
            }
            if include_ewram:
                region_payloads["ewram"] = bytes([index, 10, 11, 12])
            region_meta = {}
            indexed_regions = []
            for region_name, payload in region_payloads.items():
                filename = f"{label}.{region_name}.bin"
                path = self.capture_dir / filename
                path.write_bytes(payload)
                region_meta[region_name] = {
                    "file": filename, "bytes": len(payload),
                }
                indexed_regions.append({
                    "name": region_name,
                    "file": filename,
                    "bytes": len(payload),
                    "sha256": self.digest(path),
                })

            capture = {
                "format_version": 1,
                "label": label,
                "captured_at_utc": f"2026-12-28T12:00:0{index}+00:00",
                "screenshot": {
                    "file": screenshot_name, "width": 240, "height": 160,
                    "format": "RGB PNG",
                },
                "regions": region_meta,
            }
            capture_path = self.capture_dir / f"{label}.json"
            capture_path.write_text(json.dumps(capture), encoding="utf-8")

            render_dir = self.capture_dir / f"{label}-rendered"
            texture_dir = render_dir / f"{label}.obj-textures"
            texture_dir.mkdir(parents=True)
            rendered_sprites = []
            for sprite_info in sprites:
                sprite_record = dict(sprite_info)
                if sprite_record["catalog_supported"]:
                    texture_name = f"obj-oam-{sprite_record['oam_index']:03d}.png"
                    Image.new(
                        "RGBA", (sprite_record["width"], sprite_record["height"]),
                        (index + 10, sprite_record["oam_index"], 30, 255),
                    ).save(texture_dir / texture_name)
                    sprite_record["texture_file"] = f"{texture_dir.name}/{texture_name}"
                rendered_sprites.append(sprite_record)
            render = {
                "format_version": 1,
                "label": label,
                "source_capture": capture_path.name,
                "display_mode": 0,
                "obj_texture_catalog": f"{label}.objtex",
                "obj_texture_catalog_format": "SNOBJTX1",
                "sprites": rendered_sprites,
                "obj_catalog_semtransparent_skipped": sum(
                    1 for item in sprites if item["object_mode"] == 1
                ),
                "affine_sprites_skipped": 0,
            }
            (render_dir / f"{label}.render.json").write_text(
                json.dumps(render), encoding="utf-8"
            )

            frame_records.append({
                "index": index,
                "label": label,
                "captured_at_utc": capture["captured_at_utc"],
                "capture_manifest": capture_path.name,
                "capture_manifest_sha256": self.digest(capture_path),
                "screenshot": screenshot_name,
                "screenshot_sha256": self.digest(screenshot_path),
                "raw_regions": indexed_regions,
                "width": 240,
                "height": 160,
                "capture_duration_ms": 100.0,
            })

        sequence = {
            "format_version": 1,
            "kind": "gba_capture_sequence",
            "status": status,
            "label": self.sequence_label,
            "frame_count_requested": len(frames) if status == "complete" else len(frames) + 2,
            "include_ewram": include_ewram,
            "frames": frame_records,
        }
        self.sequence_path.write_text(json.dumps(sequence), encoding="utf-8")

    def test_tracks_same_oam_slot_while_tile_and_position_change(self):
        self.make_sequence([
            [self.sprite(tile_number=100, x=10)],
            [self.sprite(tile_number=102, x=12)],
            [self.sprite(tile_number=104, x=14)],
        ])
        # Exercise a flip change without making it part of the track identity.
        render_path = self.capture_dir / "player-walk-0001-rendered/player-walk-0001.render.json"
        rendered = json.loads(render_path.read_text())
        rendered["sprites"][0]["hflip"] = True
        render_path.write_text(json.dumps(rendered), encoding="utf-8")

        result = analyze_animation_sequence(self.sequence_path, self.output_path, self.root)
        self.assertEqual(result["track_count"], 1)
        track = result["tracks"][0]
        self.assertEqual(track["oam_index"], 5)
        self.assertTrue(track["consecutive"])
        self.assertEqual([item["tile_number"] for item in track["observations"]], [100, 102, 104])
        self.assertEqual(track["observed_attribute_values"]["tile_number"], ["100", "102", "104"])
        self.assertTrue(track["texture_supported_for_all_observations"])
        self.assertTrue(all(item["texture"]["sha256"] for item in track["observations"]))
        self.assertTrue(self.output_path.is_file())

    def test_splits_oam_slot_when_it_disappears_between_snapshots(self):
        self.make_sequence([
            [self.sprite()],
            [],
            [self.sprite(tile_number=106)],
        ])
        result = analyze_animation_sequence(self.sequence_path, self.output_path, self.root)
        self.assertEqual(result["track_count"], 2)
        self.assertEqual([track["frame_count"] for track in result["tracks"]], [1, 1])
        self.assertEqual([track["track_id"] for track in result["tracks"]], [
            "oam-005-segment-01", "oam-005-segment-02",
        ])

    def test_keeps_different_oam_slots_as_separate_hardware_tracks(self):
        self.make_sequence([
            [self.sprite(oam_index=3), self.sprite(oam_index=8, x=80)],
            [self.sprite(oam_index=3, tile_number=101), self.sprite(oam_index=8, tile_number=201, x=82)],
        ])
        result = analyze_animation_sequence(self.sequence_path, self.output_path, self.root)
        self.assertEqual(result["track_count"], 2)
        self.assertEqual({track["oam_index"] for track in result["tracks"]}, {3, 8})

    def test_retains_semtransparent_metadata_without_claiming_texture_support(self):
        semi = self.sprite(object_mode=1, palette_bank=2)
        self.make_sequence([[semi], [dict(semi, tile_number=101)]])
        result = analyze_animation_sequence(self.sequence_path, self.output_path, self.root)
        self.assertEqual(result["track_count"], 1)
        track = result["tracks"][0]
        self.assertFalse(track["texture_supported_for_all_observations"])
        self.assertIsNone(track["observations"][0]["texture"])
        self.assertEqual(result["frames"][0]["semitransparent_sprites_not_textured"], 1)

    def test_accepts_partial_sequence_and_labels_result(self):
        self.make_sequence([[self.sprite()], []], status="partial")
        result = analyze_animation_sequence(self.sequence_path, self.output_path, self.root)
        self.assertEqual(result["sequence_status"], "partial")
        self.assertEqual(result["completed_frames"], 2)

    def test_requires_complete_sequences_to_contain_all_requested_frames(self):
        self.make_sequence([[self.sprite()], []])
        sequence = json.loads(self.sequence_path.read_text())
        sequence["frame_count_requested"] = 3
        self.sequence_path.write_text(json.dumps(sequence))
        with self.assertRaisesRegex(AnimationAnalysisError, "every requested frame"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)

    def test_render_missing_generates_only_absent_frame_directories(self):
        self.make_sequence([[self.sprite()], [self.sprite(tile_number=102)]])
        backup_root = self.root / "render-backups"
        backup_root.mkdir()
        for index in range(2):
            label = f"{self.sequence_label}-{index:04d}"
            render_dir = self.capture_dir / f"{label}-rendered"
            shutil.copytree(render_dir, backup_root / render_dir.name)
            shutil.rmtree(render_dir)

        def fake_render(capture_path, out_dir, scale=3, export_obj_catalog=False,
                        export_bg_tiles=False):
            self.assertEqual(scale, 1)
            self.assertTrue(export_obj_catalog)
            self.assertFalse(export_bg_tiles)
            shutil.copytree(backup_root / out_dir.name, out_dir)

        with patch("tools.analyze_gba_animation_sequence.render_capture",
                   side_effect=fake_render) as render:
            result = analyze_animation_sequence(
                self.sequence_path, self.output_path, self.root, render_missing=True
            )
        self.assertEqual(render.call_count, 2)
        self.assertEqual(result["track_count"], 1)

    def test_render_missing_reuses_existing_complete_render_directories(self):
        self.make_sequence([[self.sprite()], [self.sprite(tile_number=102)]])
        with patch("tools.analyze_gba_animation_sequence.render_capture") as render:
            result = analyze_animation_sequence(
                self.sequence_path, self.output_path, self.root, render_missing=True
            )
        render.assert_not_called()
        self.assertEqual(result["completed_frames"], 2)

    def test_render_missing_refuses_partially_existing_directory(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        first_dir = self.capture_dir / "player-walk-0000-rendered"
        (first_dir / "player-walk-0000.render.json").unlink()
        (first_dir / "unfinished.bin").write_bytes(b"keep")
        with patch("tools.analyze_gba_animation_sequence.render_capture") as render:
            with self.assertRaisesRegex(AnimationAnalysisError, "refusing to overwrite partial output"):
                analyze_animation_sequence(
                    self.sequence_path, self.output_path, self.root, render_missing=True
                )
        render.assert_not_called()
        self.assertEqual((first_dir / "unfinished.bin").read_bytes(), b"keep")

    def test_rejects_modified_screenshot_using_sequence_hash(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        (self.capture_dir / "player-walk-0000.png").write_bytes(b"changed")
        with self.assertRaisesRegex(AnimationAnalysisError, "screenshot SHA-256"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)

    def test_rejects_modified_raw_vram_using_sequence_hash(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        (self.capture_dir / "player-walk-0000.vram.bin").write_bytes(b"diff")
        with self.assertRaisesRegex(AnimationAnalysisError, "raw vram dump SHA-256"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)

    def test_rejects_render_manifest_for_another_capture(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        render_path = self.capture_dir / "player-walk-0000-rendered/player-walk-0000.render.json"
        rendered = json.loads(render_path.read_text())
        rendered["source_capture"] = "unrelated.json"
        render_path.write_text(json.dumps(rendered), encoding="utf-8")
        with self.assertRaisesRegex(AnimationAnalysisError, "references another capture"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)

    def test_rejects_missing_obj_texture(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        texture = self.capture_dir / "player-walk-0000-rendered/player-walk-0000.obj-textures/obj-oam-005.png"
        texture.unlink()
        with self.assertRaisesRegex(AnimationAnalysisError, "does not exist"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)

    def test_rejects_duplicate_oam_indices_in_one_frame(self):
        self.make_sequence([[self.sprite(), self.sprite(x=40)], [self.sprite()]])
        with self.assertRaisesRegex(AnimationAnalysisError, "duplicates an OAM index"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)

    def test_rejects_capture_sequence_outside_build(self):
        with self.assertRaisesRegex(AnimationAnalysisError, "inside ignored build"):
            analyze_animation_sequence(self.root / "not-under-build.json", self.output_path, self.root)

    def test_refuses_to_overwrite_analysis_result(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        self.output_path.write_text("preserve", encoding="utf-8")
        with self.assertRaisesRegex(AnimationAnalysisError, "refusing to overwrite"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)
        self.assertEqual(self.output_path.read_text(), "preserve")

    def test_rejects_nonconsecutive_frame_indices(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        sequence = json.loads(self.sequence_path.read_text())
        sequence["frames"][1]["index"] = 3
        self.sequence_path.write_text(json.dumps(sequence))
        with self.assertRaisesRegex(AnimationAnalysisError, "contiguous and ordered"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)

    def test_rejects_texture_whose_dimensions_do_not_match_oam(self):
        self.make_sequence([[self.sprite()], [self.sprite()]])
        texture = self.capture_dir / "player-walk-0000-rendered/player-walk-0000.obj-textures/obj-oam-005.png"
        Image.new("RGBA", (16, 8), (1, 2, 3, 255)).save(texture)
        with self.assertRaisesRegex(AnimationAnalysisError, "dimensions/mode disagree"):
            analyze_animation_sequence(self.sequence_path, self.output_path, self.root)


if __name__ == "__main__":
    unittest.main()
