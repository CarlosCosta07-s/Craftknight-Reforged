from __future__ import annotations

import json
import tempfile
import unittest
from pathlib import Path

from tools.analyze_gba_gameplay_state_candidates import (
    MEMORY_REGIONS,
    StateAnalysisError,
    analyze_state_candidates,
)


ROM_ID = {
    "sha1": "cbc4382b1fff2e1b2d3112ae8fbf290aec662121",
    "crc32": "1EAC1F48",
    "game_code": "BSKE",
}


class AnalyzeGameplayStateCandidatesTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.capture_dir = self.root / "build/ui-captures"
        self.capture_dir.mkdir(parents=True)

    def tearDown(self) -> None:
        self.temp.cleanup()

    def make_capture(
        self,
        state: str,
        index: int,
        *,
        status: int,
        iwram_status: int,
        io_status: int,
        volatile: int = 0,
        rom_identity: dict | None = None,
        truncate_region: str | None = None,
    ) -> Path:
        values = {
            "ewram": (0x02000000, 256 * 1024),
            "iwram": (0x03000000, 32 * 1024),
            "io": (0x04000000, 0x400),
        }
        regions = {}
        for name, (base, size) in values.items():
            data = bytearray(size)
            if name == "ewram":
                data[0x20] = status
                data[0x24:0x26] = (0x1100 + status).to_bytes(2, "little")
                data[0x28:0x2c] = (0xAABB0000 + status).to_bytes(4, "little")
                data[0x40] = volatile
            elif name == "iwram":
                data[0x30:0x32] = iwram_status.to_bytes(2, "little")
            else:
                data[0x04] = io_status
            filename = f"{state}-{index}.{name}.bin"
            payload = bytes(data)
            if name == truncate_region:
                payload = payload[:-1]
            (self.capture_dir / filename).write_bytes(payload)
            regions[name] = {
                "command": f"read_{name}",
                "base_address": f"0x{base:08X}",
                "bytes": size,
                "file": filename,
            }
        manifest = {
            "format_version": 1,
            "rom_identity": rom_identity if rom_identity is not None else ROM_ID,
            "label": f"{state}-{index}",
            "captured_at_utc": "2026-12-29T00:00:00+00:00",
            "regions": regions,
        }
        path = self.capture_dir / f"{state}-{index}.json"
        path.write_text(json.dumps(manifest), encoding="utf-8")
        return path

    def samples(self):
        result = []
        for state, values in (
            ("idle", (1, 0x1111, 1)),
            ("walk", (2, 0x2222, 2)),
        ):
            for index in range(2):
                path = self.make_capture(
                    state, index,
                    status=values[0],
                    iwram_status=values[1],
                    io_status=values[2],
                    volatile=index,
                )
                result.append((state, path))
        return result

    def test_finds_stable_distinct_fields_across_all_three_regions(self):
        report = analyze_state_candidates(
            self.samples(),
            Path("build/gameplay-state-candidates.json"),
            repository_root=self.root,
        )
        self.assertEqual(report["status"], "candidate_only_manual_validation_required")
        self.assertEqual(report["rom_identity"], ROM_ID)
        by_region = report["regions"]
        expected = {
            "ewram": (0x20, 1),
            "iwram": (0x30, 2),
            "io": (0x04, 1),
        }
        for region, (offset, width) in expected.items():
            candidates = by_region[region]["candidates"]
            self.assertTrue(
                any(item["offset"] == offset and item["width"] == width for item in candidates),
                f"missing {region} candidate at {offset:#x}",
            )
        self.assertFalse(
            any(item["offset"] == 0x40 for item in by_region["ewram"]["candidates"]),
            "volatile fields must not be reported",
        )
        output = self.root / report["output"]
        self.assertTrue(output.is_file())
        payload = json.loads(output.read_text(encoding="utf-8"))
        self.assertIn("candidate_only_manual_validation_required", payload["status"])
        self.assertNotIn("raw_regions", payload)

    def test_requires_at_least_two_samples_per_state(self):
        samples = self.samples()
        with self.assertRaisesRegex(StateAnalysisError, "at least 2 are required"):
            analyze_state_candidates(
                samples[:-1],
                Path("build/report.json"),
                repository_root=self.root,
            )

    def test_rejects_wrong_rom_identity(self):
        samples = self.samples()
        wrong = self.make_capture(
            "walk", 2, status=2, iwram_status=0x2222, io_status=2,
            rom_identity={"sha1": "0" * 40, "crc32": "00000000", "game_code": "BSKE"},
        )
        samples.append(("walk", wrong))
        with self.assertRaisesRegex(StateAnalysisError, "not pinned"):
            analyze_state_candidates(
                samples, Path("build/report.json"), repository_root=self.root
            )

    def test_rejects_truncated_memory_region(self):
        samples = self.samples()
        truncated = self.make_capture(
            "idle", 2, status=1, iwram_status=0x1111, io_status=1,
            truncate_region="iwram",
        )
        samples.append(("idle", truncated))
        with self.assertRaisesRegex(StateAnalysisError, "expected 32768"):
            analyze_state_candidates(
                samples, Path("build/report.json"), repository_root=self.root
            )

    def test_rejects_capture_outside_ignored_build_directory(self):
        outside = self.root / "captures" / "idle.json"
        outside.parent.mkdir()
        outside.write_text("{}", encoding="utf-8")
        samples = self.samples()
        samples.append(("idle", outside))
        with self.assertRaisesRegex(StateAnalysisError, "inside"):
            analyze_state_candidates(
                samples, Path("build/report.json"), repository_root=self.root
            )

    def test_rejects_output_outside_build_and_overwrite_without_force(self):
        samples = self.samples()
        with self.assertRaisesRegex(StateAnalysisError, "output must be inside"):
            analyze_state_candidates(
                samples, Path("reports/report.json"), repository_root=self.root
            )
        target = self.root / "build/report.json"
        analyze_state_candidates(samples, target, repository_root=self.root)
        with self.assertRaisesRegex(StateAnalysisError, "refusing to overwrite"):
            analyze_state_candidates(samples, target, repository_root=self.root)

    def test_rejects_duplicate_capture_manifest(self):
        samples = self.samples()
        samples.append(samples[0])
        with self.assertRaisesRegex(StateAnalysisError, "supplied more than once"):
            analyze_state_candidates(
                samples, Path("build/report.json"), repository_root=self.root
            )


if __name__ == "__main__":
    unittest.main()
