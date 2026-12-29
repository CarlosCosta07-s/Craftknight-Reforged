import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.render_gba_tile_atlas import (
    decode_bgr555_palette,
    extract_resource_palette,
    load_candidates,
    tile_preview,
    unpack_4bpp,
)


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

    def test_colour_preview_uses_actual_4bpp_palette_entries(self):
        raw = bytes([0x21] * 32)
        palette = [(0, 0, 0), (255, 0, 0)] + [(0, 255, 0)] * 14
        image = tile_preview(raw, "4bpp", tile_columns=1, max_tiles=1,
                             scale=1, palette_rgb=palette)
        self.assertEqual(image.getpixel((0, 0)), (255, 0, 0))
        self.assertEqual(image.getpixel((1, 0)), (0, 255, 0))

    def test_decode_bgr555_palette_expands_channels_to_rgb888(self):
        data = bytes.fromhex("1f 00 e0 03 00 7c")
        self.assertEqual(
            decode_bgr555_palette(data),
            [(255, 0, 0), (0, 255, 0), (0, 0, 255)],
        )

    def test_extract_resource_palette_selects_cg4_bank(self):
        import struct
        palette_words = [0] * 16 + [0x03E0] + [0] * 15
        palette = struct.pack("<32H", *palette_words)
        raw = bytes(112) + palette
        resource = {"palette_offset": 112, "palette_data_size": 64}
        decoded = extract_resource_palette(raw, resource, "4bpp", palette_bank=1)
        self.assertEqual(decoded[0], (0, 255, 0))
        with self.assertRaisesRegex(ValueError, "unavailable"):
            extract_resource_palette(raw, resource, "4bpp", palette_bank=2)

    def test_load_candidates_accepts_v2_character_resources_only(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            blocks = root / "blocks"
            blocks.mkdir()
            resource = {
                "container_magic": "CG4",
                "container_family": "character-graphics",
                "container_header_valid": True,
                "bits_per_pixel": 4,
                "tile_data_offset": 32,
                "tile_data_size": 32,
                "palette_data_size": 32,
                "palette_offset": 80,
                "tile_count": 1,
            }
            records = [
                {"rom_offset": "0x000100", "expanded_size": 112,
                 "compressed_size": 84, "xrefs": [], "sha1": "a",
                 "resource": resource},
                {"rom_offset": "0x000200", "expanded_size": 112,
                 "compressed_size": 84, "xrefs": [], "sha1": "b",
                 "resource": {"container_family": "screen-data",
                              "container_header_valid": True}},
                {"rom_offset": "0x000300", "expanded_size": 112,
                 "compressed_size": 84, "xrefs": [], "sha1": "c",
                 "resource": {"container_family": "character-graphics",
                              "container_header_valid": True,
                              "bits_per_pixel": 8, "tile_data_size": 64,
                              "tile_count": 1}},
            ]
            index = root / "index.json"
            import json
            index.write_text(json.dumps({"format_version": 2, "blocks": records}))
            (blocks / "rom_000100_000070.bin").write_bytes(bytes(112))
            (blocks / "rom_000200_000070.bin").write_bytes(bytes(112))
            (blocks / "rom_000300_000070.bin").write_bytes(bytes(112))
            result = load_candidates(index, blocks, "4bpp", 32, 64, 50)
            self.assertEqual([item["offset"] for item in result], [0x100])
            self.assertEqual(result[0]["resource"]["tile_data_size"], 32)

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
