import json
import struct
import tempfile
import unittest
from pathlib import Path

from tools.render_gba_resource_pair import (
    ResourcePairError,
    compose_resource_pair,
    render_pair,
)


def make_screen_resource(entry: int = 0x1400):
    payload = struct.pack("<H", entry)
    header = bytearray(32)
    header[:4] = b"SC4 "
    struct.pack_into("<I", header, 4, 0x504)
    struct.pack_into("<HH", header, 0x14, 8, 8)
    struct.pack_into("<HHI", header, 0x18, 2, 2, 32)
    raw = bytes(header) + payload
    resource = {
        "container_magic": "SC4",
        "container_family": "screen-data",
        "container_header_valid": True,
        "width_field": 8,
        "height_field": 8,
        "payload_size": 2,
        "screen_map_candidate": {
            "layout_hypothesis": "dense-u16-bg-entries",
            "entry_bytes": 2,
            "row_stride_cells": 1,
        },
    }
    return raw, resource


def make_graphics_resource():
    pixels = [
        [0 if (x == 0 and y == 7) else x + 1 for x in range(8)]
        for y in range(8)
    ]
    tile_data = bytearray()
    for row in pixels:
        for x in range(0, 8, 2):
            tile_data.append(row[x] | (row[x + 1] << 4))

    colours = [0] * 16
    colours[1] = 0x001F  # Red.
    colours[8] = 0x7C1F  # Magenta.
    palette = struct.pack("<16H", *colours)
    auxiliary = bytes(range(160, 176))
    header = bytearray(32)
    header[:4] = b"CG4 "
    struct.pack_into("<I", header, 4, 0x504)
    struct.pack_into("<III", header, 0x14, 32, 32, 1)
    raw = bytes(header) + bytes(tile_data) + auxiliary + palette
    resource = {
        "container_magic": "CG4",
        "container_family": "character-graphics",
        "container_header_valid": True,
        "bits_per_pixel": 4,
        "tile_data_offset": 32,
        "tile_data_size": 32,
        "palette_data_size": 32,
        "tile_count": 1,
        "palette_offset": 80,
    }
    match = {
        "rom_offset": "0x000200",
        "container_magic": "CG4",
        "bits_per_pixel": 4,
        "tile_data_bytes": 32,
        "palette_matches": [
            {
                "resource_palette_bank": 0,
                "bg_palette_bank_ids": [1],
                "bg_palette_base_match": False,
                "obj_palette_bank_ids": [1],
                "obj_palette_base_match": False,
            }
        ],
    }
    return raw, resource, match


class GbaResourcePairRenderTests(unittest.TestCase):
    def test_composes_tilemap_with_palette_remap_and_horizontal_flip(self):
        screen_raw, screen = make_screen_resource()
        graphics_raw, graphics, match = make_graphics_resource()
        candidate = {
            "bg": 0,
            "graphics_tile_range": [0, 0],
            "tile_index_range_coverage": 1.0,
        }

        image, metadata = compose_resource_pair(
            screen_raw, screen, graphics_raw, graphics, match, candidate
        )

        self.assertEqual(image.size, (8, 8))
        # SC entry uses hardware BG palette bank 1; matcher maps it to CG bank 0.
        self.assertEqual(metadata["palette_bank_remapping"], {"1": 0})
        # Horizontal flip: output x=0 reads source x=7 (magenta, palette index 8).
        self.assertEqual(image.getpixel((0, 0)), (255, 0, 255, 255))
        # Output x=7 reads source x=0 (red, palette index 1).
        self.assertEqual(image.getpixel((7, 0)), (255, 0, 0, 255))
        # Transparent source index zero stays transparent after the vertical row.
        self.assertEqual(image.getpixel((7, 7))[3], 0)
        self.assertEqual(metadata["used_hardware_palette_banks"], [1])
        self.assertEqual(metadata["missing_tiles"], 0)

    def test_rejects_screen_tile_outside_selected_graphics_range(self):
        screen_raw, screen = make_screen_resource(entry=0x1401)  # tile 1
        graphics_raw, graphics, match = make_graphics_resource()
        candidate = {
            "bg": 0,
            "graphics_tile_range": [0, 0],
            "tile_index_range_coverage": 0.0,
        }
        with self.assertRaisesRegex(ResourcePairError, "outside the selected CG resource"):
            compose_resource_pair(
                screen_raw, screen, graphics_raw, graphics, match, candidate
            )

    def test_rejects_unmapped_hardware_palette_bank(self):
        screen_raw, screen = make_screen_resource(entry=0x2400)  # hardware palette 2
        graphics_raw, graphics, match = make_graphics_resource()
        candidate = {
            "bg": 0,
            "graphics_tile_range": [0, 0],
            "tile_index_range_coverage": 1.0,
        }
        with self.assertRaisesRegex(ResourcePairError, "palette banks"):
            compose_resource_pair(
                screen_raw, screen, graphics_raw, graphics, match, candidate
            )

    def test_render_pair_rejects_capture_report_from_another_rom(self):
        screen_raw, screen = make_screen_resource()
        graphics_raw, graphics, graphics_match = make_graphics_resource()
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            blocks = root / "blocks"
            blocks.mkdir()
            (blocks / f"rom_000100_{len(screen_raw):06X}.bin").write_bytes(screen_raw)
            (blocks / f"rom_000200_{len(graphics_raw):06X}.bin").write_bytes(graphics_raw)
            index = {
                "format_version": 2,
                "source_rom": {"sha1": "a" * 40, "crc32": "1EAC1F48"},
                "blocks": [
                    {"rom_offset": "0x000100", "expanded_size": len(screen_raw),
                     "resource": screen},
                    {"rom_offset": "0x000200", "expanded_size": len(graphics_raw),
                     "resource": graphics},
                ],
            }
            matches = {
                "format_version": 2,
                "rom_identity": {"sha1": "b" * 40, "crc32": "1EAC1F48"},
                "same_bg_resource_candidates": [{
                    "screen_rom_offset": "0x000100",
                    "graphics_rom_offset": "0x000200",
                    "bg": 0,
                    "graphics_tile_range": [0, 0],
                    "tile_index_range_coverage": 1.0,
                }],
                "matched_character_graphics": [graphics_match],
            }
            index_path = root / "index.json"
            matches_path = root / "matches.json"
            index_path.write_text(json.dumps(index), encoding="utf-8")
            matches_path.write_text(json.dumps(matches), encoding="utf-8")
            with self.assertRaisesRegex(ResourcePairError, "different ROM"):
                render_pair(
                    index_path, blocks, matches_path, "0x000100", "0x000200",
                    root / "preview.png", bg=0,
                )

    def test_render_pair_requires_capture_report_candidate(self):
        screen_raw, screen = make_screen_resource()
        graphics_raw, graphics, graphics_match = make_graphics_resource()
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            blocks = root / "blocks"
            blocks.mkdir()
            (blocks / f"rom_000100_{len(screen_raw):06X}.bin").write_bytes(screen_raw)
            (blocks / f"rom_000200_{len(graphics_raw):06X}.bin").write_bytes(graphics_raw)
            index = {
                "format_version": 2,
                "source_rom": {"sha1": "a" * 40, "crc32": "1EAC1F48"},
                "blocks": [
                    {"rom_offset": "0x000100", "expanded_size": len(screen_raw),
                     "resource": screen},
                    {"rom_offset": "0x000200", "expanded_size": len(graphics_raw),
                     "resource": graphics},
                ],
            }
            matches = {
                "format_version": 2,
                "rom_identity": {"sha1": "a" * 40, "crc32": "1EAC1F48"},
                "capture_label": "title",
                "same_bg_resource_candidates": [{
                    "screen_rom_offset": "0x000100",
                    "graphics_rom_offset": "0x000200",
                    "bg": 0,
                    "graphics_tile_range": [0, 0],
                    "tile_index_range_coverage": 1.0,
                }],
                "matched_character_graphics": [graphics_match],
            }
            index_path = root / "index.json"
            matches_path = root / "matches.json"
            index_path.write_text(json.dumps(index), encoding="utf-8")
            matches_path.write_text(json.dumps(matches), encoding="utf-8")

            output = root / "preview.png"
            result = render_pair(
                index_path, blocks, matches_path, "0x000100", "0x000200",
                output, bg=0,
            )
            self.assertTrue(output.is_file())
            self.assertTrue(Path(result["sidecar"]).is_file())
            with self.assertRaisesRegex(ResourcePairError, "not present"):
                render_pair(
                    index_path, blocks, matches_path, "0x000100", "0x000200",
                    root / "invalid.png", bg=1,
                )


if __name__ == "__main__":
    unittest.main()
