import json
import socket
import threading
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

from tools.capture_gba_ui_state import (
    DebugClient,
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
