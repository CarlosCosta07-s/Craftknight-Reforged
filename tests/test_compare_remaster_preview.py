from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.compare_remaster_preview import (
    PreviewComparisonError,
    compare_remaster_preview,
)


class CompareRemasterPreviewTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        (self.root / "build/captures").mkdir(parents=True)
        (self.root / "build/previews").mkdir(parents=True)

        self.reference = self.root / "build/captures/source.png"
        source = Image.new("RGB", (2, 2))
        source.putpixel((0, 0), (255, 0, 0))
        source.putpixel((1, 0), (0, 255, 0))
        source.putpixel((0, 1), (0, 0, 255))
        source.putpixel((1, 1), (255, 255, 255))
        source.save(self.reference, format="PNG")

        self.preview = self.root / "build/previews/remaster.ppm"
        render = Image.new("RGB", (4, 4), (12, 34, 56))
        render.save(self.preview, format="PPM")
        self.output = Path("build/previews/comparison.png")

    def tearDown(self) -> None:
        self.temp.cleanup()

    def test_creates_side_by_side_nearest_comparison_without_distortion(self) -> None:
        result = compare_remaster_preview(
            self.reference, self.preview, self.output, self.root
        )
        output_path = self.root / result["output"]
        self.assertTrue(output_path.is_file())
        self.assertEqual(result["reference_size"], [2, 2])
        self.assertEqual(result["preview_size"], [4, 4])
        self.assertEqual(result["comparison_size"], [12, 36])
        self.assertEqual(result["resampling"], "nearest")

        with Image.open(output_path) as image:
            self.assertEqual(image.size, (12, 36))
            # Every original source texel becomes a 2x2 block.
            self.assertEqual(image.getpixel((0, 32)), (255, 0, 0))
            self.assertEqual(image.getpixel((1, 33)), (255, 0, 0))
            self.assertEqual(image.getpixel((2, 32)), (0, 255, 0))
            self.assertEqual(image.getpixel((0, 34)), (0, 0, 255))
            self.assertEqual(image.getpixel((6, 32)), (12, 34, 56))

    def test_rejects_aspect_ratio_mismatch_instead_of_stretching(self) -> None:
        Image.new("RGB", (3, 2), (1, 2, 3)).save(self.reference, format="PNG")
        with self.assertRaisesRegex(PreviewComparisonError, "aspect ratios differ"):
            compare_remaster_preview(
                self.reference, self.preview, self.output, self.root
            )

    def test_rejects_inputs_outside_build(self) -> None:
        outside = self.root / "outside.png"
        Image.new("RGB", (2, 2)).save(outside)
        with self.assertRaisesRegex(PreviewComparisonError, "beneath ignored build"):
            compare_remaster_preview(
                outside, self.preview, self.output, self.root
            )

    def test_rejects_non_png_reference(self) -> None:
        bad_reference = self.root / "build/captures/source.ppm"
        Image.new("RGB", (2, 2)).save(bad_reference, format="PPM")
        with self.assertRaisesRegex(PreviewComparisonError, "reference must be"):
            compare_remaster_preview(
                bad_reference, self.preview, self.output, self.root
            )

    def test_rejects_non_ppm_preview(self) -> None:
        bad_preview = self.root / "build/previews/not-ppm.png"
        Image.new("RGB", (4, 4)).save(bad_preview, format="PNG")
        with self.assertRaisesRegex(PreviewComparisonError, "preview must be"):
            compare_remaster_preview(
                self.reference, bad_preview, self.output, self.root
            )

    def test_refuses_to_overwrite_existing_comparison(self) -> None:
        existing = self.root / self.output
        existing.write_bytes(b"keep existing output")
        with self.assertRaisesRegex(PreviewComparisonError, "refusing to overwrite"):
            compare_remaster_preview(
                self.reference, self.preview, self.output, self.root
            )
        self.assertEqual(existing.read_bytes(), b"keep existing output")


if __name__ == "__main__":
    unittest.main()
