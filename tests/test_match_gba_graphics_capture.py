import json
import struct
import tempfile
import unittest
from pathlib import Path

from tools.match_gba_graphics_capture import (
    CaptureMatchError,
    match_resources,
)


ROM_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"
ROM_CRC32 = "1EAC1F48"


def make_sc4_resource() -> bytes:
    payload = struct.pack("<H", 0x1001)  # tile 1, BG palette bank 1
    header = bytearray(32)
    header[:4] = b"SC4 "
    struct.pack_into("<I", header, 4, 0x504)
    struct.pack_into("<HH", header, 0x14, 8, 8)
    struct.pack_into("<HHI", header, 0x18, len(payload), len(payload), 32)
    return bytes(header) + payload


def make_cg4_resource() -> tuple[bytes, bytes, bytes]:
    tiles = bytes(range(1, 65))  # Two unique 4bpp 8x8 tiles.
    auxiliary = bytes(range(160, 176))
    palette = bytes(range(200, 232))  # One 16-colour BGR555 bank.
    header = bytearray(32)
    header[:4] = b"CG4 "
    struct.pack_into("<I", header, 4, 0x504)
    struct.pack_into("<III", header, 0x14, len(tiles), len(palette), 2)
    return bytes(header) + tiles + auxiliary + palette, tiles, palette


def build_fixture(root: Path, rom_sha1: str = ROM_SHA1):
    blocks_dir = root / "blocks"
    capture_dir = root / "capture"
    blocks_dir.mkdir()
    capture_dir.mkdir()

    sc4 = make_sc4_resource()
    cg4, tiles, palette_bank = make_cg4_resource()
    sc4_path = blocks_dir / f"rom_000100_{len(sc4):06X}.bin"
    cg4_path = blocks_dir / f"rom_000200_{len(cg4):06X}.bin"
    sc4_path.write_bytes(sc4)
    cg4_path.write_bytes(cg4)

    index = {
        "format_version": 2,
        "source_rom": {
            "filename": "source.gba",
            "size": 16 * 1024 * 1024,
            "sha1": rom_sha1,
            "crc32": ROM_CRC32,
        },
        "blocks": [
            {
                "rom_offset": "0x000100",
                "expanded_size": len(sc4),
                "resource": {
                    "container_magic": "SC4",
                    "container_family": "screen-data",
                    "container_header_valid": True,
                    "payload_size": 2,
                    "screen_map_candidate": {
                        "layout_hypothesis": "dense-u16-bg-entries",
                        "tile_index_min": 1,
                        "tile_index_max": 1,
                        "palette_bank_ids": [1],
                    },
                },
            },
            {
                "rom_offset": "0x000200",
                "expanded_size": len(cg4),
                "resource": {
                    "container_magic": "CG4",
                    "container_family": "character-graphics",
                    "container_header_valid": True,
                    "bits_per_pixel": 4,
                    "tile_data_offset": 32,
                    "tile_data_size": len(tiles),
                    "palette_data_size": len(palette_bank),
                    "tile_count": 2,
                    "palette_offset": 112,
                },
            },
        ],
    }
    index_path = root / "index.json"
    index_path.write_text(json.dumps(index), encoding="utf-8")

    vram = bytearray(96 * 1024)
    # Active BG0 uses screen block 1 at 0x800 and char base block 0.
    vram[0x800:0x802] = sc4[32:34]
    vram[32:32 + len(tiles)] = tiles
    # The same CG4 tile resource is also resident in OBJ VRAM at tile index 1.
    vram[0x10000 + 32:0x10000 + 32 + len(tiles)] = tiles

    palette_ram = bytearray(1024)
    # Palette bank 1 is present for both BG and OBJ.
    palette_ram[32:64] = palette_bank
    palette_ram[512 + 32:512 + 64] = palette_bank

    io = bytearray(0x400)
    struct.pack_into("<H", io, 0x00, 0x0140)  # BG0 enabled, mode 0, OBJ 1D mapping.
    struct.pack_into("<H", io, 0x08, 0x0100)  # Screen base 1, char base 0, 4bpp.

    oam = bytearray(1024)
    for index in range(128):
        struct.pack_into("<H", oam, index * 8 + 2, 0x0200)  # Disable unused entries.
    struct.pack_into("<H", oam, 0x00, 0x0000)  # Regular 8x8 4bpp OBJ at (0, 0).
    struct.pack_into("<H", oam, 0x02, 0x0000)
    struct.pack_into("<H", oam, 0x04, 0x1001)  # Tile index 1, OBJ palette bank 1.

    (capture_dir / "live.vram.bin").write_bytes(vram)
    (capture_dir / "live.pal.bin").write_bytes(palette_ram)
    (capture_dir / "live.io.bin").write_bytes(io)
    (capture_dir / "live.oam.bin").write_bytes(oam)
    manifest = {
        "format_version": 1,
        "rom_identity": {"sha1": rom_sha1, "crc32": ROM_CRC32},
        "label": "synthetic-test-capture",
        "captured_at_utc": "2026-12-29T00:00:00+00:00",
        "regions": {
            "vram": {"file": "live.vram.bin", "bytes": len(vram)},
            "palette": {"file": "live.pal.bin", "bytes": len(palette_ram)},
            "io": {"file": "live.io.bin", "bytes": len(io)},
            "oam": {"file": "live.oam.bin", "bytes": len(oam)},
        },
    }
    (capture_dir / "live.json").write_text(json.dumps(manifest), encoding="utf-8")
    return index_path, blocks_dir, capture_dir


class GraphicsCaptureMatcherTests(unittest.TestCase):
    def test_matches_screen_map_and_graphics_at_active_bg_registers(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            index, blocks, capture = build_fixture(root)
            report = match_resources(index, blocks, capture, root / "report.json")

            self.assertEqual(report["summary"]["matched_screen_resources"], 1)
            self.assertEqual(
                report["summary"]["screen_resources_at_active_bg_screen_bases"], 1
            )
            self.assertEqual(report["summary"]["matched_character_graphics"], 1)
            self.assertEqual(
                report["summary"]["character_resources_at_active_bg_char_bases"], 1
            )
            self.assertEqual(report["summary"]["same_bg_resource_candidates"], 1)

            screen = report["matched_screen_resources"][0]
            self.assertEqual(screen["active_bg_matches"][0]["bg"], 0)
            self.assertEqual(screen["active_bg_matches"][0]["screen_base"], 0x800)

            graphics = report["matched_character_graphics"][0]
            bg_match = graphics["bg_char_matches"][0]
            self.assertEqual(bg_match["base_tile_index"], 1)
            self.assertEqual(bg_match["bg_palette_bank_ids"], [1])

            self.assertEqual(report["summary"]["character_resources_at_obj_vram"], 1)
            self.assertEqual(report["summary"]["obj_sprite_candidates"], 1)
            obj_match = graphics["obj_sprite_matches"][0]
            self.assertEqual(obj_match["oam_index"], 0)
            self.assertEqual(obj_match["sprite_palette_bank"], 1)
            self.assertEqual(obj_match["resource_tile_data_coverage"], 0.5)
            self.assertEqual(obj_match["status"], "same-capture-obj-tile-and-palette-candidate")

            association = report["same_bg_resource_candidates"][0]
            self.assertEqual(association["bg"], 0)
            self.assertEqual(association["tile_index_range_coverage"], 1.0)
            self.assertEqual(association["status"], "same-live-bg-byte-matched-candidate")
            self.assertTrue((root / "report.json").is_file())

    def test_rejects_capture_from_different_rom(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            index, blocks, capture = build_fixture(root)
            manifest_path = capture / "live.json"
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            manifest["rom_identity"]["sha1"] = "0" * 40
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
            with self.assertRaisesRegex(CaptureMatchError, "different ROM"):
                match_resources(index, blocks, capture, root / "report.json")

    def test_rejects_multiple_capture_manifests(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            index, blocks, capture = build_fixture(root)
            (capture / "extra.json").write_text("{}", encoding="utf-8")
            with self.assertRaisesRegex(CaptureMatchError, "exactly one"):
                match_resources(index, blocks, capture, root / "report.json")

    def test_rejects_mismatched_capture_region_length(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            index, blocks, capture = build_fixture(root)
            manifest_path = capture / "live.json"
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            manifest["regions"]["vram"]["bytes"] += 1
            manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
            with self.assertRaisesRegex(CaptureMatchError, "length"):
                match_resources(index, blocks, capture, root / "report.json")


if __name__ == "__main__":
    unittest.main()
