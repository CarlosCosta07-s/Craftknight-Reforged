from __future__ import annotations

import hashlib
import json
import struct
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from PIL import Image

from tools.pack_gba_animation_tracks import (
    AnimationPackError,
    FRAME_HEADER,
    HEADER,
    TRACK_HEADER,
    pack_animation_tracks,
)
from tools.validate_remaster_asset_manifest import ROM_SHA1


class PackGbaAnimationTracksTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.capture_dir = self.root / "build/ui-captures"
        self.capture_dir.mkdir(parents=True)
        self.rom = self.root / "SummonNight2.gba"
        self.rom.write_bytes(b"local source placeholder")
        self.analysis_path = self.capture_dir / "walk.animation-tracks.json"
        self.sequence_path = self.capture_dir / "walk.sequence.json"
        self.output_path = self.capture_dir / "walk.sna"

    def tearDown(self) -> None:
        self.temp.cleanup()

    @staticmethod
    def digest(path: Path) -> str:
        return hashlib.sha256(path.read_bytes()).hexdigest()

    def make_fixture(self, *, second_frame_tile: int = 102) -> None:
        source_frames = []
        report_frames = []
        observations = []
        for index, tile in enumerate((100, second_frame_tile)):
            label = f"walk-{index:04d}"
            capture_path = self.capture_dir / f"{label}.json"
            screenshot_name = f"{label}.png"
            screenshot_path = self.capture_dir / screenshot_name
            Image.new("RGB", (240, 160), (index, 20, 30)).save(screenshot_path)
            region_payloads = {
                "vram": bytes((index, 1, 2, 3)),
                "palette": bytes((index, 4, 5)),
                "oam": bytes((index, 6, 7)),
                "io": bytes((index, 8)),
            }
            region_metadata = {}
            raw_region_records = []
            for region_name, payload in region_payloads.items():
                region_name_file = f"{label}.{region_name}.bin"
                region_path = self.capture_dir / region_name_file
                region_path.write_bytes(payload)
                region_metadata[region_name] = {
                    "file": region_name_file, "bytes": len(payload),
                }
                raw_region_records.append({
                    "name": region_name, "file": region_name_file,
                    "bytes": len(payload), "sha256": self.digest(region_path),
                })
            capture_path.write_text(json.dumps({
                "format_version": 1, "label": label,
                "screenshot": {
                    "file": screenshot_name, "width": 240, "height": 160,
                    "format": "RGB PNG",
                },
                "regions": region_metadata,
            }), encoding="utf-8")
            render_dir = self.capture_dir / f"{label}-rendered"
            texture_dir = render_dir / f"{label}.obj-textures"
            texture_dir.mkdir(parents=True)
            texture_name = f"obj-oam-005.png"
            texture_file = texture_dir / texture_name
            Image.new("RGBA", (8, 8), (index + 10, 20, 30, 255)).save(texture_file)
            sprite = {
                "oam_index": 5, "x": 12 + index, "y": 20,
                "width": 8, "height": 8, "priority": 1,
                "tile_number": tile, "color_depth": "4bpp",
                "palette_bank": 2, "object_mode": 0,
                "hflip": bool(index), "vflip": False,
                "visible_pixels": 64,
                "screen_foot_anchor": [16.0 + index, 28],
                "catalog_supported": True,
                "texture_file": f"{label}.obj-textures/{texture_name}",
            }
            render_path = render_dir / f"{label}.render.json"
            render_path.write_text(json.dumps({
                "format_version": 1, "label": label,
                "source_capture": capture_path.name,
                "obj_texture_catalog_format": "SNOBJTX1",
                "sprites": [sprite],
            }), encoding="utf-8")

            source_frames.append({
                "index": index, "label": label,
                "capture_manifest": capture_path.name,
                "capture_manifest_sha256": self.digest(capture_path),
                "screenshot": screenshot_name,
                "screenshot_sha256": self.digest(screenshot_path),
                "raw_regions": raw_region_records,
                "width": 240, "height": 160,
            })
            report_frames.append({
                "index": index,
                "label": label,
                "capture_manifest": capture_path.name,
                "capture_manifest_sha256": self.digest(capture_path),
                "screenshot": screenshot_name,
                "screenshot_sha256": self.digest(screenshot_path),
                "width": 240, "height": 160,
                "render_manifest": render_path.name,
                "render_manifest_sha256": self.digest(render_path),
            })
            observations.append({
                "frame_index": index,
                "frame_label": label,
                "captured_at_utc": f"2026-12-28T12:00:0{index}+00:00",
                "capture_manifest": capture_path.name,
                "render_manifest": render_path.name,
                "oam_index": 5,
                "tile_number": tile,
                "color_depth": "4bpp",
                "palette_bank": 2,
                "object_mode": 0,
                "width": 8,
                "height": 8,
                "x": 12 + index,
                "y": 20,
                "priority": 1,
                "hflip": bool(index),
                "vflip": False,
                "visible_pixels": 64,
                "screen_foot_anchor": [16.0 + index, 28],
                "catalog_supported": True,
                "texture": {
                    "file": sprite["texture_file"],
                    "sha256": self.digest(texture_file),
                },
            })

        sequence = {
            "format_version": 1, "kind": "gba_capture_sequence",
            "status": "complete", "label": "walk",
            "frame_count_requested": 2, "frames": source_frames,
        }
        self.sequence_path.write_text(json.dumps(sequence), encoding="utf-8")
        self.analysis_path.write_text(json.dumps({
            "format_version": 1, "kind": "gba_animation_oam_tracks",
            "sequence_status": "complete", "sequence_label": "walk",
            "sequence_index": self.sequence_path.name,
            "sequence_sha256": self.digest(self.sequence_path),
            "frames": report_frames,
            "tracks": [{
                "track_id": "oam-005-segment-01",
                "oam_index": 5, "segment": 1, "frame_count": 2,
                "consecutive": True,
                "texture_supported_for_all_observations": True,
                "observations": observations,
            }],
        }), encoding="utf-8")

    def pack(self, *, duration: int = 120, output: Path | None = None) -> dict:
        with patch("tools.pack_gba_animation_tracks.sha1_file", return_value=ROM_SHA1):
            return pack_animation_tracks(
                self.analysis_path, self.rom, output or self.output_path,
                duration, self.root,
            )

    def test_writes_valid_binary_track_with_original_rgba_and_timing(self):
        self.make_fixture()
        result = self.pack(duration=120)
        self.assertEqual(result["track_count"], 1)
        self.assertEqual(result["frame_count"], 2)
        self.assertEqual(result["frame_duration_ms"], 120)
        data = self.output_path.read_bytes()
        magic, version, track_count, sha1 = HEADER.unpack_from(data, 0)
        self.assertEqual((magic, version, track_count), (b"SNANIM01", 1, 1))
        self.assertEqual(sha1.hex(), ROM_SHA1)
        oam_index, segment, frame_count = TRACK_HEADER.unpack_from(data, HEADER.size)
        self.assertEqual((oam_index, segment, frame_count), (5, 1, 2))
        cursor = HEADER.size + TRACK_HEADER.size
        frame = FRAME_HEADER.unpack_from(data, cursor)
        self.assertEqual(frame[:11], (0, 120, 12, 20, 8, 8, 100, 1, 4, 2, 0))
        self.assertEqual(frame[11], 8 * 8 * 4)
        cursor += FRAME_HEADER.size
        self.assertEqual(data[cursor:cursor + 4], bytes((10, 20, 30, 255)))

    def test_rejects_rom_with_wrong_sha1(self):
        self.make_fixture()
        with patch("tools.pack_gba_animation_tracks.sha1_file", return_value="0" * 40):
            with self.assertRaisesRegex(AnimationPackError, "ROM SHA-1"):
                pack_animation_tracks(
                    self.analysis_path, self.rom, self.output_path, 120, self.root
                )

    def test_rejects_tampered_sequence_index(self):
        self.make_fixture()
        self.sequence_path.write_text("{}")
        with self.assertRaisesRegex(AnimationPackError, "sequence index SHA-256"):
            self.pack()

    def test_rejects_tampered_exported_texture(self):
        self.make_fixture()
        texture = self.capture_dir / "walk-0000-rendered/walk-0000.obj-textures/obj-oam-005.png"
        Image.new("RGBA", (8, 8), (1, 2, 3, 255)).save(texture)
        with self.assertRaisesRegex(AnimationPackError, "texture SHA-256"):
            self.pack()

    def test_rejects_observation_that_disagrees_with_original_oam_render(self):
        self.make_fixture()
        report = json.loads(self.analysis_path.read_text())
        report["tracks"][0]["observations"][0]["x"] = 200
        self.analysis_path.write_text(json.dumps(report))
        with self.assertRaisesRegex(AnimationPackError, "disagrees with its render manifest"):
            self.pack()

    def test_rejects_partial_sequences_for_runtime_packing(self):
        self.make_fixture()
        report = json.loads(self.analysis_path.read_text())
        report["sequence_status"] = "partial"
        self.analysis_path.write_text(json.dumps(report))
        with self.assertRaisesRegex(AnimationPackError, "complete capture sequence"):
            self.pack()

    def test_skips_tracks_without_exported_textures_and_fails_if_none_remain(self):
        self.make_fixture()
        report = json.loads(self.analysis_path.read_text())
        report["tracks"][0]["texture_supported_for_all_observations"] = False
        self.analysis_path.write_text(json.dumps(report))
        with self.assertRaisesRegex(AnimationPackError, "no eligible regular OBJ"):
            self.pack()

    def test_rejects_output_outside_build(self):
        self.make_fixture()
        with self.assertRaisesRegex(AnimationPackError, "inside ignored build"):
            self.pack(output=self.root / "outside.sna")

    def test_refuses_to_overwrite_existing_pack(self):
        self.make_fixture()
        self.output_path.write_bytes(b"keep")
        with self.assertRaisesRegex(AnimationPackError, "refusing to overwrite"):
            self.pack()
        self.assertEqual(self.output_path.read_bytes(), b"keep")

    def test_rejects_invalid_explicit_frame_duration(self):
        self.make_fixture()
        for duration in (0, 60001, True):
            with self.subTest(duration=duration):
                with self.assertRaisesRegex(AnimationPackError, "frame duration"):
                    self.pack(duration=duration)


if __name__ == "__main__":
    unittest.main()
