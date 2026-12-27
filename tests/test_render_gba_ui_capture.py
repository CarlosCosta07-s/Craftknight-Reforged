import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.render_gba_ui_capture import bgr555, render_obj_layer, render_text_bg


def set16(buf, offset, value):
    buf[offset] = value & 0xFF
    buf[offset + 1] = (value >> 8) & 0xFF


def make_palette():
    palette = bytearray(1024)
    set16(palette, 2, 0x001F)      # BG palette index 1: red.
    set16(palette, 4, 0x03E0)      # BG palette index 2: green.
    set16(palette, 512 + 2, 0x7C00)  # OBJ palette index 1: blue.
    return bytes(palette)


class GbaCaptureRendererTests(unittest.TestCase):
    def test_bgr555_palette_expansion(self):
        self.assertEqual(bgr555(make_palette(), 1), (255, 0, 0))
        self.assertEqual(bgr555(make_palette(), 2), (0, 255, 0))
        self.assertEqual(bgr555(make_palette(), 257), (0, 0, 255))

    def test_render_text_bg_4bpp_map_tile_and_palette(self):
        vram = bytearray(96 * 1024)
        palette = make_palette()
        io = bytearray(0x400)
        set16(io, 0, 1 << 8)     # Display mode 0, BG0 enabled.
        set16(io, 0x08, 0)       # BG0: char base 0, screen base 0, 4bpp, 256x256.
        set16(vram, 0, 1)        # First map entry selects tile 1.
        vram[32:64] = bytes([0x21] * 32)
        image, info = render_text_bg(bytes(vram), palette, bytes(io), 0)
        self.assertEqual(info["color_depth"], "4bpp")
        self.assertEqual(image.getpixel((0, 0)), (255, 0, 0, 255))
        self.assertEqual(image.getpixel((1, 0)), (0, 255, 0, 255))

    def test_render_disabled_bg_is_transparent(self):
        vram = bytes(96 * 1024)
        io = bytes(0x400)
        image, info = render_text_bg(vram, make_palette(), io, 0)
        self.assertFalse(info["enabled"])
        self.assertEqual(image.getpixel((0, 0))[3], 0)

    def test_render_regular_8bpp_obj(self):
        vram = bytearray(96 * 1024)
        palette = make_palette()
        oam = bytearray(1024)
        io = bytearray(0x400)
        set16(io, 0, 1 << 6)       # OBJ 1D mapping.
        set16(oam, 0, (1 << 13))   # Regular 8bpp square OBJ, 8x8.
        set16(oam, 2, 0)           # Position 0,0; size 0.
        set16(oam, 4, 2)           # Tile 2 (rounded down to even).
        vram[0x10000 + 2 * 64:0x10000 + 3 * 64] = bytes([1] * 64)
        image, sprites, skipped = render_obj_layer(bytes(vram), palette, bytes(oam), bytes(io))
        self.assertEqual(skipped, 0)
        self.assertEqual(len(sprites), 1)
        self.assertEqual(image.getpixel((0, 0)), (0, 0, 255, 255))

    def test_rejects_wrong_capture_sizes(self):
        with self.assertRaises(ValueError):
            render_text_bg(bytes(12), make_palette(), bytes(0x400), 0)


if __name__ == "__main__":
    unittest.main()
