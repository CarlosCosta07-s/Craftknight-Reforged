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
