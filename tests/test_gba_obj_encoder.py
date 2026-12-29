import struct
import unittest

from tools.encode_gba_sprite import (
    HEADER,
    MAGIC,
    SpriteEncodeError,
    encode_pixels,
)


def solid_pixels(width, height, colour=(255, 0, 0, 255)):
    return [colour] * (width * height)


class GbaObjEncoderTests(unittest.TestCase):
    def unpack(self, data):
        magic, width, height, bpp, flags, palette_count, tile_size, palette_size = \
            HEADER.unpack_from(data)
        header_size = HEADER.size
        palette = data[header_size:header_size + palette_size]
        tiles = data[header_size + palette_size:]
        self.assertEqual(magic, MAGIC)
        self.assertEqual(len(tiles), tile_size)
        self.assertEqual(palette_size, palette_count * 2)
        return width, height, bpp, flags, palette_count, palette, tiles

    def test_4bpp_packs_left_pixel_in_low_nibble(self):
        pixels = [(255, 0, 0, 255), (0, 255, 0, 255)] + \
                 solid_pixels(6, 1, (0, 0, 0, 0))
        pixels += solid_pixels(8 * 7, 1, (0, 0, 0, 0))
        data = encode_pixels(8, 8, pixels, 4)
        width, height, bpp, flags, count, palette, tiles = self.unpack(data)
        self.assertEqual((width, height, bpp), (8, 8, 4))
        self.assertEqual(flags, 1)
        self.assertEqual(count, 3)
        self.assertEqual(len(palette), 6)
        self.assertEqual(tiles[0], 0x21)
        self.assertEqual(tiles[1:4], b"\x00\x00\x00")
        self.assertEqual(len(tiles), 32)

    def test_8bpp_uses_one_index_per_pixel(self):
        pixels = [(0, 0, 255, 255), (0, 0, 0, 0)] + \
                 solid_pixels(6, 1, (0, 0, 0, 0))
        pixels += solid_pixels(8 * 7, 1, (0, 0, 0, 0))
        data = encode_pixels(8, 8, pixels, 8)
        width, height, bpp, _flags, count, _palette, tiles = self.unpack(data)
        self.assertEqual((width, height, bpp, count), (8, 8, 8, 2))
        self.assertEqual(tiles[:8], b"\x01\x00\x00\x00\x00\x00\x00\x00")
        self.assertEqual(len(tiles), 64)

    def test_tiles_are_emitted_left_to_right_then_top_to_bottom(self):
        pixels = []
        for _y in range(8):
            pixels.extend([(255, 0, 0, 255)] * 8)
            pixels.extend([(0, 255, 0, 255)] * 8)
        data = encode_pixels(16, 8, pixels, 8)
        *_header, tiles = self.unpack(data)
        self.assertEqual(tiles[:64], bytes([1]) * 64)
        self.assertEqual(tiles[64:], bytes([2]) * 64)

    def test_transparency_is_reserved_at_palette_index_zero(self):
        pixels = [(10, 20, 30, 0), (255, 255, 255, 255)] + \
                 solid_pixels(6, 1, (0, 0, 0, 0))
        pixels += solid_pixels(8 * 7, 1, (0, 0, 0, 0))
        data = encode_pixels(8, 8, pixels, 4)
        *_header, tiles = self.unpack(data)
        self.assertEqual(tiles[0] & 0x0F, 0)
        self.assertEqual(tiles[0] >> 4, 1)

    def test_partial_alpha_is_rejected(self):
        pixels = solid_pixels(8, 8)
        pixels[0] = (255, 0, 0, 127)
        with self.assertRaisesRegex(SpriteEncodeError, "partial alpha"):
            encode_pixels(8, 8, pixels, 4)

    def test_4bpp_rejects_more_than_15_opaque_colours(self):
        pixels = [
            (value * 16, 255 - value * 16, value * 7, 255)
            for value in range(16)
        ]
        pixels.extend([(0, 0, 0, 0)] * (64 - len(pixels)))
        with self.assertRaisesRegex(SpriteEncodeError, "at most 15 opaque"):
            encode_pixels(8, 8, pixels, 4)

    def test_8bpp_rejects_more_than_255_opaque_colours(self):
        pixels = [
            ((value & 31) * 255 // 31,
             ((value >> 5) & 31) * 255 // 31,
             ((value >> 10) & 31) * 255 // 31,
             255)
            for value in range(256)
        ]
        pixels.extend([(0, 0, 0, 0)] * (64 * 64 - len(pixels)))
        with self.assertRaisesRegex(SpriteEncodeError, "at most 255 opaque"):
            encode_pixels(64, 64, pixels, 8)

    def test_non_hardware_obj_dimensions_are_rejected(self):
        with self.assertRaisesRegex(SpriteEncodeError, "supported GBA OBJ size"):
            encode_pixels(24, 8, [(255, 0, 0, 255)] * (24 * 8), 4)

    def test_palette_order_and_output_are_deterministic(self):
        pixels = [
            (255, 0, 0, 255) if index % 2 == 0 else (0, 0, 255, 255)
            for index in range(64)
        ]
        first = encode_pixels(8, 8, pixels, 8)
        second = encode_pixels(8, 8, pixels, 8)
        self.assertEqual(first, second)
        _w, _h, _bpp, _flags, count, palette, _tiles = self.unpack(first)
        self.assertEqual(count, 3)
        self.assertEqual(struct.unpack("<3H", palette)[0], 0)

    def test_supported_hardware_sizes(self):
        sizes = (
            (8, 8), (16, 16), (32, 32), (64, 64),
            (16, 8), (32, 8), (32, 16), (64, 32),
            (8, 16), (8, 32), (16, 32), (32, 64),
        )
        for width, height in sizes:
            with self.subTest(size=(width, height)):
                data = encode_pixels(width, height, solid_pixels(width, height), 4)
                self.assertEqual(HEADER.unpack_from(data)[1:3], (width, height))


if __name__ == "__main__":
    unittest.main()
