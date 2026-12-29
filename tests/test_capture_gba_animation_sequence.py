from __future__ import annotations

import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

from PIL import Image

from tools.capture_gba_animation_sequence import (
    CaptureSequenceError,
    capture_sequence,
)


class CaptureGbaAnimationSequenceTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.out_dir = self.root / "build/ui-captures"

    def tearDown(self) -> None:
        self.temp.cleanup()

    def fake_capture(
        self, host, port, label, out_dir,
        include_ewram=False, include_iwram=False, timeout=5.0,
    ):
        screenshot_name = f"{label}.png"
        Image.new("RGB", (240, 160), (12, 34, 56)).save(out_dir / screenshot_name)
        regions = {
            "vram": (".vram.bin", b"vram"),
            "palette": (".pal.bin", b"palette"),
            "oam": (".oam.bin", b"oam"),
            "io": (".io.bin", b"io"),
        }
        region_meta = {}
        for name, (suffix, payload) in regions.items():
            (out_dir / f"{label}{suffix}").write_bytes(payload)
            region_meta[name] = {"file": f"{label}{suffix}", "bytes": len(payload)}
        if include_ewram:
            (out_dir / f"{label}.ewram.bin").write_bytes(b"ewram")
            region_meta["ewram"] = {"file": f"{label}.ewram.bin", "bytes": 5}
        if include_iwram:
            (out_dir / f"{label}.iwram.bin").write_bytes(b"iwram")
            region_meta["iwram"] = {"file": f"{label}.iwram.bin", "bytes": 5}
        manifest = {
            "format_version": 1,
            "rom_identity": {
                "sha1": "cbc4382b1fff2e1b2d3112ae8fbf290aec662121",
                "crc32": "1EAC1F48",
                "game_code": "BSKE",
            },
            "label": label,
            "captured_at_utc": "2026-12-28T12:00:00+00:00",
            "screenshot": {
                "file": screenshot_name, "width": 240, "height": 160, "format": "RGB PNG"
            },
            "regions": region_meta,
        }
        (out_dir / f"{label}.json").write_text(json.dumps(manifest), encoding="utf-8")
        return manifest

    def test_writes_ordered_frames_hashes_and_sequence_index(self):
        result = capture_sequence(
            "127.0.0.1", 19842, "walk-cycle", self.out_dir,
            frame_count=3, interval_ms=10, repository_root=self.root,
            capture_fn=self.fake_capture,
        )
        self.assertEqual(result["status"], "complete")
        self.assertEqual([frame["index"] for frame in result["frames"]], [0, 1, 2])
        self.assertEqual(
            [frame["label"] for frame in result["frames"]],
            ["walk-cycle-0000", "walk-cycle-0001", "walk-cycle-0002"],
        )
        first = result["frames"][0]
        capture_bytes = (self.out_dir / first["capture_manifest"]).read_bytes()
        screenshot_bytes = (self.out_dir / first["screenshot"]).read_bytes()
        self.assertEqual(first["capture_manifest_sha256"], hashlib.sha256(capture_bytes).hexdigest())
        self.assertEqual(first["screenshot_sha256"], hashlib.sha256(screenshot_bytes).hexdigest())
        raw_vram = next(region for region in first["raw_regions"] if region["name"] == "vram")
        self.assertEqual(
            raw_vram["sha256"],
            hashlib.sha256((self.out_dir / raw_vram["file"]).read_bytes()).hexdigest(),
        )
        self.assertEqual(raw_vram["bytes"], 4)
        sequence_path = self.out_dir / "walk-cycle.sequence.json"
        self.assertTrue(sequence_path.is_file())
        self.assertEqual(json.loads(sequence_path.read_text())["frame_count_requested"], 3)

    def test_includes_and_hashes_ewram_when_requested(self):
        result = capture_sequence(
            "127.0.0.1", 19842, "ewram-cycle", self.out_dir,
            frame_count=2, interval_ms=0, include_ewram=True,
            repository_root=self.root, capture_fn=self.fake_capture,
        )
        names = {region["name"] for region in result["frames"][0]["raw_regions"]}
        self.assertIn("ewram", names)

    def test_rejects_requested_ewram_when_capture_omits_it(self):
        def missing_ewram_metadata(*args, **kwargs):
            manifest = self.fake_capture(*args, **kwargs)
            manifest["regions"].pop("ewram", None)
            return manifest

        with self.assertRaisesRegex(CaptureSequenceError, "missing raw ewram"):
            capture_sequence(
                "127.0.0.1", 19842, "missing-ewram", self.out_dir,
                frame_count=2, interval_ms=0, include_ewram=True,
                repository_root=self.root, capture_fn=missing_ewram_metadata,
            )

    def test_includes_and_hashes_iwram_when_requested(self):
        result = capture_sequence(
            "127.0.0.1", 19842, "iwram-cycle", self.out_dir,
            frame_count=2, interval_ms=0, include_iwram=True,
            repository_root=self.root, capture_fn=self.fake_capture,
        )
        names = {region["name"] for region in result["frames"][0]["raw_regions"]}
        self.assertIn("iwram", names)
        sequence = json.loads((self.out_dir / "iwram-cycle.sequence.json").read_text())
        self.assertTrue(sequence["include_iwram"])

    def test_refuses_requested_iwram_when_capture_omits_it(self):
        def missing_iwram_metadata(*args, **kwargs):
            manifest = self.fake_capture(*args, **kwargs)
            manifest["regions"].pop("iwram", None)
            return manifest

        with self.assertRaisesRegex(CaptureSequenceError, "missing raw iwram"):
            capture_sequence(
                "127.0.0.1", 19842, "missing-iwram", self.out_dir,
                frame_count=2, interval_ms=0, include_iwram=True,
                repository_root=self.root, capture_fn=missing_iwram_metadata,
            )

    def test_rejects_screenshot_resolution_changes_between_frames(self):
        def resize_second(*args, **kwargs):
            manifest = self.fake_capture(*args, **kwargs)
            if manifest["label"].endswith("0001"):
                manifest["screenshot"]["width"] = 120
                Image.new("RGB", (120, 160), (90, 80, 70)).save(
                    self.out_dir / manifest["screenshot"]["file"]
                )
                (self.out_dir / f'{manifest["label"]}.json').write_text(
                    json.dumps(manifest), encoding="utf-8"
                )
            return manifest

        with self.assertRaisesRegex(CaptureSequenceError, "dimensions changed"):
            capture_sequence(
                "127.0.0.1", 19842, "resolution-change", self.out_dir,
                frame_count=2, interval_ms=0, repository_root=self.root,
                capture_fn=resize_second,
            )
        index = json.loads(
            (self.out_dir / "resolution-change.sequence.json").read_text()
        )
        self.assertEqual(index["status"], "partial")
        self.assertEqual(len(index["frames"]), 1)

    def test_waits_after_each_completed_frame_except_last(self):
        with patch("tools.capture_gba_animation_sequence.time.sleep") as sleep:
            capture_sequence(
                "127.0.0.1", 19842, "idle", self.out_dir,
                frame_count=4, interval_ms=125, repository_root=self.root,
                capture_fn=self.fake_capture,
            )
        self.assertEqual([call.args[0] for call in sleep.call_args_list], [0.125, 0.125, 0.125])

    def test_records_partial_sequence_when_a_later_capture_fails(self):
        calls = 0

        def fail_on_second(*args, **kwargs):
            nonlocal calls
            calls += 1
            if calls == 2:
                raise ConnectionError("debug server disconnected")
            return self.fake_capture(*args, **kwargs)

        with self.assertRaisesRegex(ConnectionError, "disconnected"):
            capture_sequence(
                "127.0.0.1", 19842, "npc-cycle", self.out_dir,
                frame_count=3, interval_ms=0, repository_root=self.root,
                capture_fn=fail_on_second,
            )
        index = json.loads((self.out_dir / "npc-cycle.sequence.json").read_text())
        self.assertEqual(index["status"], "partial")
        self.assertEqual(len(index["frames"]), 1)
        self.assertIn("debug server disconnected", index["error"])

    def test_refuses_to_overwrite_any_frame_or_sequence_file(self):
        self.out_dir.mkdir(parents=True)
        existing = self.out_dir / "walk-0001.png"
        existing.write_bytes(b"keep")
        capture_fn = Mock(side_effect=self.fake_capture)
        with self.assertRaisesRegex(CaptureSequenceError, "refusing to overwrite"):
            capture_sequence(
                "127.0.0.1", 19842, "walk", self.out_dir,
                frame_count=2, repository_root=self.root, capture_fn=capture_fn,
            )
        capture_fn.assert_not_called()
        self.assertEqual(existing.read_bytes(), b"keep")

    def test_refuses_output_outside_ignored_build_directory(self):
        outside = self.root / "captures"
        with self.assertRaisesRegex(CaptureSequenceError, "inside"):
            capture_sequence(
                "127.0.0.1", 19842, "walk", outside,
                frame_count=2, repository_root=self.root, capture_fn=self.fake_capture,
            )

    def test_rejects_invalid_frame_counts_intervals_and_long_labels(self):
        for kwargs, message in (
            ({"frame_count": 1}, "frame_count"),
            ({"frame_count": 121}, "frame_count"),
            ({"interval_ms": -1}, "interval_ms"),
            ({"interval_ms": 10001}, "interval_ms"),
            ({"label": "x" * 56}, "55 characters"),
        ):
            args = dict(
                host="127.0.0.1", port=19842, label="walk", output_dir=self.out_dir,
                repository_root=self.root, capture_fn=self.fake_capture,
            )
            args.update(kwargs)
            with self.subTest(kwargs=kwargs):
                with self.assertRaisesRegex(CaptureSequenceError, message):
                    capture_sequence(**args)


if __name__ == "__main__":
    unittest.main()
