import struct
import unittest

from tools.scan_gba_graphics import (
    decompress_lz77,
    find_pointer_references,
    inspect_game_resource,
)


class GbaLz77Tests(unittest.TestCase):
    def test_literal_stream(self):
        stream = bytes([0x10, 0x04, 0x00, 0x00, 0x00]) + b"GBA!"
        self.assertEqual(decompress_lz77(stream, 0, 1024), (b"GBA!", len(stream)))

    def test_back_reference_stream(self):
        stream = bytes([0x10, 0x06, 0x00, 0x00, 0x10]) + b"ABC" + bytes([0x00, 0x02])
        self.assertEqual(decompress_lz77(stream, 0, 1024), (b"ABCABC", len(stream)))

    def test_rejects_invalid_back_reference(self):
        stream = bytes([0x10, 0x03, 0x00, 0x00, 0x80, 0x00, 0x00])
        self.assertIsNone(decompress_lz77(stream, 0, 1024))

    def test_rejects_truncated_literal_stream(self):
        stream = bytes([0x10, 0x04, 0x00, 0x00, 0x00, 0x41])
        self.assertIsNone(decompress_lz77(stream, 0, 1024))

    def test_respects_expansion_limit(self):
        stream = bytes([0x10, 0x10, 0x00, 0x00])
        self.assertIsNone(decompress_lz77(stream, 0, 8))


class GameResourceContainerTests(unittest.TestCase):
    @staticmethod
    def sc4_fixture():
        entries = [0x2005, 0x1403] + [0] * 30
        payload = struct.pack("<32H", *entries)
        header = bytearray(32)
        header[:4] = b"SC4 "
        struct.pack_into("<I", header, 4, 0x504)
        struct.pack_into("<HH", header, 0x14, 64, 32)
        struct.pack_into("<HHI", header, 0x18, len(payload), len(payload), 32)
        return bytes(header) + payload

    @staticmethod
    def cg4_fixture():
        tile_bytes = bytes(2 * 32)
        palette = struct.pack("<16H", *range(16))
        header = bytearray(32)
        header[:4] = b"CG4 "
        struct.pack_into("<I", header, 4, 0x504)
        struct.pack_into("<III", header, 0x14, len(tile_bytes), len(palette), 2)
        # Observed title layout includes a 16-byte auxiliary segment between
        # the tiled character bytes and the BGR555 palette.
        return bytes(header) + tile_bytes + bytes(16) + palette

    def test_sc4_screen_container_has_consistent_duplicate_payload_sizes(self):
        resource = inspect_game_resource(self.sc4_fixture())
        self.assertIsNotNone(resource)
        self.assertEqual(resource["container_magic"], "SC4")
        self.assertEqual(resource["container_family"], "screen-data")
        self.assertEqual(resource["width_field"], 64)
        self.assertEqual(resource["height_field"], 32)
        self.assertTrue(resource["container_header_valid"])
        screen_map = resource["screen_map_candidate"]
        self.assertEqual(screen_map["layout_hypothesis"], "dense-u16-bg-entries")
        self.assertEqual(screen_map["tile_index_max"], 5)
        self.assertEqual(screen_map["palette_bank_ids"], [0, 1, 2])
        self.assertEqual(screen_map["horizontal_flip_entries"], 1)
        self.assertEqual(screen_map["vertical_flip_entries"], 1)

    def test_sc4_recognizes_padded_hardware_screen_block(self):
        width, height = 240, 160
        payload = bytes(32 * 32 * 2)
        header = bytearray(32)
        header[:4] = b"SC4 "
        struct.pack_into("<I", header, 4, 0x504)
        struct.pack_into("<HH", header, 0x14, width, height)
        struct.pack_into("<HHI", header, 0x18, len(payload), len(payload), 32)
        resource = inspect_game_resource(bytes(header) + payload)
        self.assertEqual(
            resource["screen_map_candidate"]["layout_hypothesis"],
            "padded-gba-bg-u16-entries",
        )
        self.assertEqual(resource["screen_map_candidate"]["row_stride_cells"], 32)
        self.assertEqual(resource["screen_map_candidate"]["visible_cell_count"], 600)

    def test_sc8_recognizes_dense_byte_tile_index_map(self):
        width, height = 128, 128
        payload = bytes(range(256))
        header = bytearray(32)
        header[:4] = b"SC8 "
        struct.pack_into("<I", header, 4, 0x504)
        struct.pack_into("<HH", header, 0x14, width, height)
        struct.pack_into("<HHI", header, 0x18, len(payload), len(payload), 32)
        resource = inspect_game_resource(bytes(header) + payload)
        self.assertEqual(
            resource["screen_map_candidate"]["layout_hypothesis"],
            "dense-u8-tile-indices",
        )
        self.assertEqual(resource["screen_map_candidate"]["tile_index_max"], 255)

    def test_sc4_rejects_mismatched_duplicate_payload_size(self):
        fixture = bytearray(self.sc4_fixture())
        struct.pack_into("<H", fixture, 0x1A, 63)
        resource = inspect_game_resource(bytes(fixture))
        self.assertFalse(resource["container_header_valid"])

    def test_cg4_character_container_checks_tile_and_palette_bounds(self):
        resource = inspect_game_resource(self.cg4_fixture())
        self.assertIsNotNone(resource)
        self.assertEqual(resource["container_magic"], "CG4")
        self.assertEqual(resource["container_family"], "character-graphics")
        self.assertEqual(resource["bits_per_pixel"], 4)
        self.assertEqual(resource["tile_count"], 2)
        self.assertEqual(resource["palette_data_size"], 32)
        self.assertEqual(resource["palette_offset"], 32 + 64 + 16)
        self.assertEqual(resource["tile_data_offset"], 32)
        self.assertEqual(resource["palette_bank_count"], 1)
        self.assertTrue(resource["container_header_valid"])

    def test_cg4_rejects_tile_count_mismatch(self):
        fixture = bytearray(self.cg4_fixture())
        struct.pack_into("<I", fixture, 0x1C, 3)
        resource = inspect_game_resource(bytes(fixture))
        self.assertFalse(resource["container_header_valid"])

    def test_unrecognized_data_is_not_misclassified(self):
        self.assertIsNone(inspect_game_resource(b"DATA" + bytes(100)))

    def test_pointer_scan_ignores_matches_inside_compressed_streams(self):
        target = 0x200
        data = bytearray(0x240)
        pointer = struct.pack("<I", 0x08000000 + target)
        data[0xC0:0xC4] = pointer
        data[0xD0:0xD4] = pointer
        refs = find_pointer_references(
            bytes(data), {target}, excluded_ranges=[(0xD0, 0xE0)]
        )
        self.assertEqual(refs[target], [0xC0])


if __name__ == "__main__":
    unittest.main()
