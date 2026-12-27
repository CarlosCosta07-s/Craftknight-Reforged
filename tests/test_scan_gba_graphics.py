import unittest

from tools.scan_gba_graphics import decompress_lz77


class GbaLz77Tests(unittest.TestCase):
    def test_literal_stream(self):
        # Header (size 4), one flag byte, four literal bytes.
        stream = bytes([0x10, 0x04, 0x00, 0x00, 0x00]) + b"GBA!"
        self.assertEqual(decompress_lz77(stream, 0, 1024), (b"GBA!", len(stream)))

    def test_back_reference_stream(self):
        # Three literals followed by a length-3 back-reference at distance 3.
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


if __name__ == "__main__":
    unittest.main()
