import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.render_gba_tile_atlas import load_candidates, tile_preview, unpack_4bpp


class TileAtlasTests(unittest.TestCase):
    def test_unpack_4bpp_uses_low_nibble_first(self):
        self.assertEqual(unpack_4bpp(bytes([0xA3, 0xF0])), bytes([3, 10, 0, 15]))

    def test_render_4bpp_tile_has_expected_dimensions_and_values(self):
        raw = bytes([0x21] * 32)
        image = tile_preview(raw, "4bpp", tile_columns=1, max_tiles=1, scale=1)
        self.assertEqual(image.size, (8, 8))
        self.assertEqual(image.getpixel((0, 0)), (17, 17, 17))
        self.assertEqual(image.getpixel((1, 0)), (34, 34, 34))

    def test_render_8bpp_tile_uses_byte_indices(self):
        raw = bytes(range(64))
        image = tile_preview(raw, "8bpp", tile_columns=1, max_tiles=1, scale=1)
        self.assertEqual(image.size, (8, 8))
        self.assertEqual(image.getpixel((7, 7)), (63, 63, 63))

    def test_reject_misaligned_tile_data(self):
        with self.assertRaises(ValueError):
            tile_preview(bytes(33), "4bpp")

    def test_load_candidates_filters_by_mode_and_bytes(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            blocks = root / "blocks"
            blocks.mkdir()
            records = [
                {"rom_offset": "0x000100", "expanded_size": 64,
                 "compressed_size": 40, "xrefs": [], "sha1": "a"},
                {"rom_offset": "0x000200", "expanded_size": 96,
                 "compressed_size": 50, "xrefs": ["0x100"], "sha1": "b"},
                {"rom_offset": "0x000300", "expanded_size": 65,
                 "compressed_size": 45, "xrefs": [], "sha1": "c"},
            ]
            import json
            index = root / "index.json"
            index.write_text(json.dumps({"format_version": 1, "blocks": records}))
            (blocks / "rom_000100_000040.bin").write_bytes(bytes(64))
            (blocks / "rom_000200_000060.bin").write_bytes(bytes(96))
            (blocks / "rom_000300_000041.bin").write_bytes(bytes(65))
            result = load_candidates(index, blocks, "4bpp", 32, 100, 50)
            self.assertEqual([item["offset"] for item in result], [0x200, 0x100])
            result8 = load_candidates(index, blocks, "8bpp", 32, 100, 50)
            self.assertEqual([item["offset"] for item in result8], [0x100])


if __name__ == "__main__":
    unittest.main()
