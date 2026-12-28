import json
import struct
import tempfile
import unittest
from pathlib import Path

from PIL import Image

from tools.render_gba_ui_capture import bgr555, render_capture, render_obj_layer, render_text_bg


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
        set16(io, 0x08, 1 << 8)  # BG0: char base 0, screen base 1, 4bpp.
        set16(vram, 0x800, 1)    # First map entry selects tile 1.
        vram[32:64] = bytes([0x21] * 32)
        image, info = render_text_bg(bytes(vram), palette, bytes(io), 0)
        self.assertEqual(info["color_depth"], "4bpp")
        self.assertEqual(info["tile_numbers"], [1])
        self.assertEqual(image.getpixel((0, 0)), (255, 0, 0, 255))
        self.assertEqual(image.getpixel((1, 0)), (0, 255, 0, 255))

    def test_export_bg_tile_textures_and_full_hardware_tilemap(self):
        vram = bytearray(96 * 1024)
        palette = bytearray(make_palette())
        set16(palette, 2 * (2 * 16 + 1), 0x7C00)  # BG palette bank 2, index 1: blue.
        io = bytearray(0x400)
        set16(io, 0, 1 << 8)  # Display mode 0, BG0 enabled.
        set16(io, 0x08, 1 << 8)  # BG0 screen base 1, char base 0, 4bpp.
        set16(vram, 0x800, 1 | (1 << 10) | (2 << 12))  # Tile 1, H-flip, palette 2.
        vram[32:64] = bytes([0x11] * 32)

        with tempfile.TemporaryDirectory() as temp:
            tile_dir = Path(temp) / "bg0-tiles"
            image, info = render_text_bg(
                bytes(vram), bytes(palette), bytes(io), 0,
                tile_texture_dir=tile_dir,
            )
            self.assertEqual(image.getpixel((0, 0)), (0, 0, 255, 255))
            self.assertEqual(info["tile_numbers"], [1])
            self.assertEqual(info["tilemap"]["width_tiles"], 32)
            self.assertEqual(info["tilemap"]["height_tiles"], 32)
            self.assertEqual(len(info["tilemap"]["cells"]), 32 * 32)
            first_cell = info["tilemap"]["cells"][0]
            self.assertEqual(first_cell["tile_number"], 1)
            self.assertEqual(first_cell["palette_bank"], 2)
            self.assertTrue(first_cell["hflip"])
            self.assertFalse(first_cell["vflip"])
            self.assertEqual(first_cell["asset_id"], "bg0_tile_0001_pal_02")
            self.assertIsNone(info["tilemap"]["cells"][1]["asset_id"])

            self.assertEqual(len(info["tile_textures"]), 1)
            texture_record = info["tile_textures"][0]
            self.assertEqual(texture_record["tile_number"], 1)
            self.assertEqual(texture_record["palette_bank"], 2)
            texture_path = tile_dir / "bg0-tile-0001-palette-02.png"
            self.assertTrue(texture_path.is_file())
            with Image.open(texture_path) as tile:
                self.assertEqual(tile.mode, "RGBA")
                self.assertEqual(tile.size, (8, 8))
                self.assertEqual(tile.getpixel((0, 0)), (0, 0, 255, 255))

    def test_export_8bpp_bg_tile_uses_global_palette_marker(self):
        vram = bytearray(96 * 1024)
        palette = bytearray(make_palette())
        set16(palette, 2 * 3, 0x03E0)  # BG palette index 3: green.
        io = bytearray(0x400)
        set16(io, 0, 1 << 8)
        set16(io, 0x08, (1 << 8) | (1 << 7))  # Screen base 1, 8bpp.
        set16(vram, 0x800, 1)
        vram[64:128] = bytes([3] * 64)

        with tempfile.TemporaryDirectory() as temp:
            tile_dir = Path(temp) / "bg0-tiles"
            _, info = render_text_bg(
                bytes(vram), bytes(palette), bytes(io), 0,
                tile_texture_dir=tile_dir,
            )
            self.assertEqual(len(info["tile_textures"]), 1)
            record = info["tile_textures"][0]
            self.assertEqual(record["color_depth"], "8bpp")
            self.assertEqual(record["palette_bank"], 255)
            path = tile_dir / "bg0-tile-0001-palette-255.png"
            with Image.open(path) as tile:
                self.assertEqual(tile.getpixel((0, 0)), (0, 255, 0, 255))

    def test_render_capture_exports_bg_tilemap_and_texture_manifest(self):
        vram = bytearray(96 * 1024)
        palette = bytearray(make_palette())
        io = bytearray(0x400)
        oam = bytearray(1024)
        set16(io, 0, 1 << 8)  # Mode 0, BG0 visible.
        set16(io, 0x08, 1 << 8)  # Screen base 1.
        set16(vram, 0x800, 1)
        vram[32:64] = bytes([0x11] * 32)

        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            capture = root / "town.json"
            regions = {
                "vram": bytes(vram),
                "palette": bytes(palette),
                "oam": bytes(oam),
                "io": bytes(io),
            }
            region_meta = {}
            for name, data in regions.items():
                filename = f"town.{name}.bin"
                (root / filename).write_bytes(data)
                region_meta[name] = {"file": filename, "bytes": len(data)}
            capture.write_text(json.dumps({
                "format_version": 1,
                "label": "town",
                "regions": region_meta,
                "runtime_state": {},
            }), encoding="utf-8")

            output = root / "town-rendered"
            result = render_capture(
                capture, output, export_obj_catalog=True, export_bg_tiles=True
            )
            self.assertEqual(result["bg_tilemaps_exported"], 1)
            self.assertEqual(result["bg_tile_textures_exported"], 1)
            render_json = json.loads(
                (output / "town.render.json").read_text(encoding="utf-8")
            )
            self.assertEqual(render_json["backgrounds"][0]["tilemap"]["width_tiles"], 32)
            self.assertEqual(render_json["backgrounds"][0]["tilemap"]["height_tiles"], 32)
            self.assertEqual(
                render_json["backgrounds"][0]["tile_textures"][0]["asset_id"],
                "bg0_tile_0001_pal_00",
            )
            self.assertTrue(
                (output / "town.bg0-tiles" /
                 "bg0-tile-0001-palette-00.png").is_file()
            )
            self.assertTrue((output / "town.objtex").is_file())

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
        vram[0x10000 + 2 * 32:0x10000 + 4 * 32] = bytes([1] * 64)
        image, sprites, skipped = render_obj_layer(bytes(vram), palette, bytes(oam), bytes(io))
        self.assertEqual(skipped, 0)
        self.assertEqual(len(sprites), 1)
        self.assertEqual(image.getpixel((0, 0)), (0, 0, 255, 255))


    def test_export_obj_texture_catalog_keeps_source_texels_and_oam_flips(self):
        vram = bytearray(96 * 1024)
        palette = bytearray(make_palette())
        set16(palette, 512 + 4, 0x001F)  # OBJ palette index 2: red.
        oam = bytearray(1024)
        io = bytearray(0x400)
        set16(io, 0, 1 << 6)  # OBJ 1D mapping.
        set16(oam, 0, 20 | (1 << 13))  # y=20, regular 8bpp 8x8 OBJ.
        set16(oam, 2, 10 | (1 << 12) | (1 << 13))  # x=10, H/V flip.
        set16(oam, 4, 2)
        tile = bytearray(64)
        tile[0] = 1
        tile[-1] = 2
        start = 0x10000 + 2 * 32
        vram[start:start + 64] = tile

        with tempfile.TemporaryDirectory() as temp:
            catalog_path = Path(temp) / "scene.objtex"
            image, sprites, skipped = render_obj_layer(
                bytes(vram), bytes(palette), bytes(oam), bytes(io),
                catalog_path=catalog_path,
            )
            self.assertEqual(skipped, 0)
            self.assertEqual(len(sprites), 1)
            self.assertEqual(sprites[0]["screen_foot_anchor"], [14.0, 28])
            self.assertTrue(sprites[0]["hflip"])
            self.assertTrue(sprites[0]["vflip"])
            # Preview applies OAM flips, while the exported texture stays unflipped.
            self.assertEqual(image.getpixel((10, 20)), (255, 0, 0, 255))
            packed = catalog_path.read_bytes()
            magic, version, count, screen_w, screen_h = struct.unpack_from("<8sHHHH", packed, 0)
            self.assertEqual((magic, version, count, screen_w, screen_h),
                             (b"SNOBJTX1", 1, 1, 240, 160))
            fields = struct.unpack_from("<HhhHHHBBBBBI", packed, 16)
            oam_index, x, y, width, height, tile_number, object_mode, priority, depth, bank, flags, size = fields
            self.assertEqual((oam_index, x, y, width, height, tile_number), (0, 10, 20, 8, 8, 2))
            self.assertEqual((object_mode, priority, depth, bank, flags), (0, 0, 8, 255, 3))
            self.assertEqual(size, 8 * 8 * 4)
            raw = packed[16 + struct.calcsize("<HhhHHHBBBBBI"):]
            self.assertEqual(raw[:4], bytes((0, 0, 255, 255)))  # Source top-left remains blue.
            self.assertEqual(raw[-4:], bytes((255, 0, 0, 255)))  # Source bottom-right remains red.


    def test_export_4bpp_obj_keeps_palette_bank(self):
        vram = bytearray(96 * 1024)
        palette = bytearray(make_palette())
        set16(palette, 512 + (3 * 16 + 1) * 2, 0x001F)
        oam = bytearray(1024)
        io = bytearray(0x400)
        set16(io, 0, 1 << 6)
        set16(oam, 0, 0)  # Regular 4bpp OBJ, 8x8.
        set16(oam, 2, 4)
        set16(oam, 4, 1 | (3 << 12))  # Tile 1, palette bank 3.
        vram[0x10000 + 32:0x10000 + 64] = bytes([0x11] * 32)
        with tempfile.TemporaryDirectory() as temp:
            catalog_path = Path(temp) / "fourbpp.objtex"
            _, sprites, _ = render_obj_layer(
                bytes(vram), bytes(palette), bytes(oam), bytes(io),
                catalog_path=catalog_path,
            )
            self.assertEqual(len(sprites), 1)
            self.assertEqual(sprites[0]["color_depth"], "4bpp")
            packed = catalog_path.read_bytes()
            fields = struct.unpack_from("<HhhHHHBBBBBI", packed, 16)
            self.assertEqual(fields[8], 4)  # 4bpp depth.
            self.assertEqual(fields[9], 3)  # Palette bank is preserved.
            self.assertEqual(fields[10], 0)  # No flips.

    def test_semtransparent_obj_is_not_exported_as_opaque(self):
        vram = bytearray(96 * 1024)
        palette = make_palette()
        oam = bytearray(1024)
        io = bytearray(0x400)
        set16(io, 0, 1 << 6)
        set16(oam, 0, (1 << 10) | (1 << 13))  # Semi-transparent 8bpp OBJ.
        set16(oam, 2, 0)
        set16(oam, 4, 2)
        vram[0x10000 + 2 * 32:0x10000 + 4 * 32] = bytes([1] * 64)
        with tempfile.TemporaryDirectory() as temp:
            catalog_path = Path(temp) / "semi.objtex"
            _, sprites, _ = render_obj_layer(
                bytes(vram), palette, bytes(oam), bytes(io),
                catalog_path=catalog_path,
            )
            self.assertEqual(len(sprites), 1)
            self.assertEqual(sprites[0]["object_mode"], 1)
            self.assertFalse(sprites[0]["catalog_supported"])
            packed = catalog_path.read_bytes()
            self.assertEqual(struct.unpack_from("<8sHHHH", packed, 0),
                             (b"SNOBJTX1", 1, 0, 240, 160))
            self.assertEqual(len(packed), 16)

    def test_export_individual_obj_textures_for_scene_manifest(self):
        vram = bytearray(96 * 1024)
        palette = make_palette()
        oam = bytearray(1024)
        io = bytearray(0x400)
        set16(io, 0, 1 << 6)
        set16(oam, 0, (1 << 13))  # Regular 8bpp square OBJ, 8x8.
        set16(oam, 2, 7 | (3 << 12))  # x=7, H/V flip.
        set16(oam, 4, 2)
        vram[0x10000 + 2 * 32:0x10000 + 4 * 32] = bytes([1] * 64)

        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            catalog_path = root / "scene.objtex"
            texture_dir = root / "scene.obj-textures"
            _, sprites, _ = render_obj_layer(
                bytes(vram), palette, bytes(oam), bytes(io),
                catalog_path=catalog_path, sprite_texture_dir=texture_dir,
            )
            self.assertEqual(len(sprites), 1)
            self.assertEqual(sprites[0]["texture_file"], "scene.obj-textures/obj-oam-000.png")
            texture_path = texture_dir / "obj-oam-000.png"
            self.assertTrue(texture_path.is_file())
            with Image.open(texture_path) as texture:
                self.assertEqual(texture.size, (8, 8))
                self.assertEqual(texture.getpixel((0, 0)), (0, 0, 255, 255))
            self.assertTrue(catalog_path.is_file())

    def test_rejects_wrong_capture_sizes(self):
        with self.assertRaises(ValueError):
            render_text_bg(bytes(12), make_palette(), bytes(0x400), 0)


if __name__ == "__main__":
    unittest.main()
