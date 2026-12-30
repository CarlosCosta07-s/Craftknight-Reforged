import json
import socket
import threading
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

from unittest.mock import patch

from tools.capture_gba_ui_state import (
    DebugClient,
    capture,
    decode_hex_response,
    inspect_menu_list_records,
    read_region,
    safe_label,
)


class CaptureHelpersTests(unittest.TestCase):
    def test_safe_label(self):
        self.assertEqual(safe_label("  Inventory / Items  "), "Inventory-Items")
        with self.assertRaises(ValueError):
            safe_label(" .. / ")

    def test_decode_hex_response(self):
        self.assertEqual(decode_hex_response({"data": "00aBff"}), bytes([0, 0xAB, 0xFF]))
        with self.assertRaises(ValueError):
            decode_hex_response({"data": "0"})
        with self.assertRaises(ValueError):
            decode_hex_response({"data": "zz"})

    def test_inspects_active_gba_menu_list_records_without_guessing_items(self):
        iwram = bytearray(32 * 1024)
        record = 0x3190
        iwram[record] = 3
        iwram[record + 2] = 4
        iwram[record + 3] = 5
        iwram[record + 7] = 6
        iwram[record + 0x0A:record + 0x0C] = (12).to_bytes(2, "little")
        iwram[record + 0x0C] = 2
        iwram[record + 0x154:record + 0x156] = (30).to_bytes(2, "little")

        stale_cursor = record + 0x18C
        iwram[stale_cursor] = 3
        iwram[stale_cursor + 2] = 4
        iwram[stale_cursor + 3] = 5
        iwram[stale_cursor + 7] = 6
        iwram[stale_cursor + 0x0A:stale_cursor + 0x0C] = (2).to_bytes(2, "little")
        iwram[stale_cursor + 0x0C] = 6
        iwram[stale_cursor + 0x154:stale_cursor + 0x156] = (12).to_bytes(2, "little")

        records = inspect_menu_list_records(bytes(iwram))
        self.assertEqual(len(records), 4)
        self.assertTrue(records[0]["active_candidate"])
        self.assertEqual(records[0]["record_address"], "0x03003190")
        self.assertEqual(records[0]["visible_rows"], 6)
        self.assertEqual(records[0]["first_item"], 12)
        self.assertEqual(records[0]["cursor_row"], 2)
        self.assertEqual(records[0]["item_count"], 30)
        self.assertEqual(records[0]["selected_index"], 14)
        self.assertTrue(records[1]["active_candidate"])
        self.assertEqual(records[1]["cursor_row"], 6)
        self.assertEqual(records[1]["visible_rows"], 6)
        self.assertIsNone(records[1]["selected_index"])

    def test_rejects_iwram_snapshot_that_cannot_contain_all_menu_records(self):
        with self.assertRaises(ValueError):
            inspect_menu_list_records(bytes(0x3190))

    def test_debug_client_and_chunked_reads(self):
        requests = []
        server = socket.socket()
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        port = server.getsockname()[1]

        def serve():
            conn, _ = server.accept()
            with conn:
                reader = conn.makefile("rb")
                while True:
                    line = reader.readline()
                    if not line:
                        break
                    request = json.loads(line)
                    requests.append(request)
                    addr = int(request["addr"], 16)
                    length = request["len"]
                    raw = bytes((addr + i) & 0xFF for i in range(length))
                    reply = {"ok": True, "data": raw.hex(), "len": length}
                    conn.sendall((json.dumps(reply) + "\n").encode())

        thread = threading.Thread(target=serve, daemon=True)
        thread.start()
        client = DebugClient("127.0.0.1", port, timeout=2)
        try:
            result = read_region(client, "read_vram", 0x06000000, 10, chunk_size=4)
        finally:
            client.close()
            server.close()
        thread.join(timeout=2)
        self.assertEqual(result, bytes(range(0, 10)))
        self.assertEqual([item["len"] for item in requests], [4, 4, 2])

    def test_capture_includes_verified_rom_identity_and_optional_ram_regions(self):
        requests = []

        class FakeClient:
            def __init__(self, host, port, timeout):
                self.closed = False

            def request(self, command, **fields):
                requests.append((command, fields))
                if command == "screenshot":
                    rgb = bytes(240 * 160 * 3)
                    return {"ok": True, "w": 240, "h": 160, "data": rgb.hex()}
                if command in ("ppu_state", "get_registers"):
                    return {"ok": True}
                address = int(fields["addr"], 16)
                count = fields["len"]
                value = (address >> 24) & 0xFF
                return {"ok": True, "data": (bytes([value]) * count).hex()}

            def close(self):
                self.closed = True

        with TemporaryDirectory() as temp:
            out_dir = Path(temp)
            with patch("tools.capture_gba_ui_state.DebugClient", FakeClient):
                manifest = capture(
                    "127.0.0.1", 19842, "state-sample", out_dir,
                    include_ewram=True, include_iwram=True,
                )

            self.assertEqual(
                manifest["rom_identity"],
                {
                    "sha1": "cbc4382b1fff2e1b2d3112ae8fbf290aec662121",
                    "crc32": "1EAC1F48",
                    "game_code": "BSKE",
                },
            )
            screenshot_path = out_dir / "state-sample.png"
            self.assertTrue(screenshot_path.is_file())
            with Image.open(screenshot_path) as captured:
                self.assertEqual(captured.size, (240, 160))
                self.assertEqual(captured.getpixel((0, 0)), (0, 0, 0))
            self.assertEqual(manifest["regions"]["ewram"]["bytes"], 256 * 1024)
            self.assertEqual(manifest["regions"]["iwram"]["bytes"], 32 * 1024)
            self.assertEqual(manifest["regions"]["iwram"]["base_address"], "0x03000000")
            self.assertEqual((out_dir / "state-sample.iwram.bin").stat().st_size, 32 * 1024)
            self.assertTrue(any(command == "read_iwram" for command, _ in requests))
            self.assertEqual(
                (out_dir / "state-sample.iwram.bin").read_bytes()[0],
                0x03,
            )
            self.assertEqual(len(manifest["menu_lists"]), 4)
            self.assertTrue(all(not item["active_candidate"] for item in manifest["menu_lists"]))

    def test_rejects_tcp_response_with_wrong_length(self):
        requests = []
        server = socket.socket()
        server.bind(("127.0.0.1", 0))
        server.listen(1)
        port = server.getsockname()[1]

        def serve():
            conn, _ = server.accept()
            with conn:
                conn.makefile("rb").readline()
                conn.sendall(b'{"ok":true,"data":"00"}\n')

        thread = threading.Thread(target=serve, daemon=True)
        thread.start()
        client = DebugClient("127.0.0.1", port, timeout=2)
        try:
            with self.assertRaises(ValueError):
                read_region(client, "read_vram", 0x06000000, 4)
        finally:
            client.close()
            server.close()
        thread.join(timeout=2)


if __name__ == "__main__":
    unittest.main()
