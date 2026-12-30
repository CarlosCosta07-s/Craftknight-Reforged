#!/usr/bin/env python3
"""Capture the live GBA graphics state of the currently visible game screen.

Requires a running Craftknight-Reforged build with the gbarecomp debug TCP
server enabled. Captures are written locally and must never be committed:
VRAM, palette, OAM, and framebuffer bytes are derived from the user's ROM.

Enable the server with a debug.ini beside the executable. The default endpoint
is 127.0.0.1:19842 (see the pinned gbarecomp TCP.md).

Example:
    python tools/capture_gba_ui_state.py --label title-screen
    python tools/capture_gba_ui_state.py --label inventory
    python tools/capture_gba_ui_state.py --label forge --include-ewram
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import re
import socket
import sys
from pathlib import Path
from typing import Any

try:
    from PIL import Image
except ImportError as exc:  # pragma: no cover - environment dependent
    raise SystemExit(
        "Pillow is required to save the framebuffer screenshot. Run: "
        "python -m pip install -r requirements-asset-audit.txt"
    ) from exc


SAFE_LABEL = re.compile(r"[^A-Za-z0-9._-]+")
EXPECTED_ROM_SHA1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"
EXPECTED_ROM_CRC32 = "1EAC1F48"


def safe_label(value: str) -> str:
    """Return a bounded, path-safe capture label."""
    label = SAFE_LABEL.sub("-", value.strip()).strip(".-_")
    if not label:
        raise ValueError("label must contain at least one letter or number")
    return label[:64]


def decode_hex_response(response: dict[str, Any], field: str = "data") -> bytes:
    """Decode one gbarecomp hex-field response, rejecting malformed data."""
    value = response.get(field)
    if not isinstance(value, str):
        raise ValueError(f"TCP response is missing string field {field!r}")
    if len(value) % 2:
        raise ValueError(f"TCP response field {field!r} has an odd number of hex digits")
    try:
        return bytes.fromhex(value)
    except ValueError as exc:
        raise ValueError(f"TCP response field {field!r} is not valid hexadecimal") from exc


class DebugClient:
    """One line-oriented TCP connection to the native gbarecomp debug server."""

    def __init__(self, host: str, port: int, timeout: float = 5.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.settimeout(timeout)
        self.reader = self.sock.makefile("rb")

    def close(self) -> None:
        try:
            self.reader.close()
        finally:
            self.sock.close()

    def request(self, command: str, **fields: Any) -> dict[str, Any]:
        payload = {"cmd": command, **fields}
        encoded = (json.dumps(payload, separators=(",", ":")) + "\n").encode("utf-8")
        if len(encoded) > 8192:
            raise ValueError("TCP request exceeds the documented 8192-byte line limit")
        self.sock.sendall(encoded)
        line = self.reader.readline()
        if not line:
            raise ConnectionError(f"debug server closed connection during {command!r}")
        try:
            response = json.loads(line.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as exc:
            raise ValueError(f"invalid JSON response for command {command!r}") from exc
        if not isinstance(response, dict):
            raise ValueError(f"unexpected TCP response type for {command!r}")
        if response.get("ok") is False:
            raise RuntimeError(f"debug command {command!r} failed: {response.get('error', 'unknown error')}")
        return response


def read_region(
    client: DebugClient,
    command: str,
    base_address: int,
    length: int,
    chunk_size: int = 8192,
) -> bytes:
    """Read a GBA memory region in bounded requests and verify each response."""
    if length < 0 or chunk_size < 1:
        raise ValueError("invalid region length or chunk size")
    result = bytearray()
    for offset in range(0, length, chunk_size):
        count = min(chunk_size, length - offset)
        response = client.request(
            command,
            addr=f"0x{base_address + offset:08X}",
            len=count,
        )
        chunk = decode_hex_response(response)
        if len(chunk) != count:
            raise ValueError(
                f"{command} returned {len(chunk)} bytes; expected {count} "
                f"at offset 0x{offset:X}"
            )
        result.extend(chunk)
    return bytes(result)


def inspect_menu_list_records(iwram: bytes) -> list[dict[str, Any]]:
    """Decode the four known GBA scrolling-list records from an IWRAM snapshot.

    Offsets follow the read-only list contract documented in src/mouse_menu.cpp.
    This reports structural state only; it does not guess item names or values.
    """
    base = 0x3190
    stride = 0x18C
    count = 4
    required = base + (count - 1) * stride + 0x156
    if len(iwram) < required:
        raise ValueError(
            f"IWRAM snapshot is {len(iwram)} bytes; menu-list records require {required}"
        )

    records: list[dict[str, Any]] = []
    for index in range(count):
        offset = base + index * stride
        state = iwram[offset]
        x_tiles = iwram[offset + 2]
        y_tiles = iwram[offset + 3]
        visible_rows = iwram[offset + 7]
        first_item = int.from_bytes(iwram[offset + 0x0A:offset + 0x0C], "little")
        cursor_row = iwram[offset + 0x0C]
        item_count = int.from_bytes(iwram[offset + 0x154:offset + 0x156], "little")

        active = (
            state == 3
            and x_tiles < 30
            and y_tiles < 20
            and 1 <= visible_rows <= 10
            and 1 <= item_count <= 512
        )
        selected_index = first_item + cursor_row
        selection_valid = (
            active
            and first_item < item_count
            and cursor_row < visible_rows
            and selected_index < item_count
        )

        records.append({
            "record_index": index,
            "record_address": f"0x{0x03000000 + offset:08X}",
            "state": state,
            "x_tiles": x_tiles,
            "y_tiles": y_tiles,
            "visible_rows": visible_rows,
            "first_item": first_item,
            "cursor_row": cursor_row,
            "item_count": item_count,
            "active_candidate": active,
            "selected_index": selected_index if selection_valid else None,
        })
    return records


def capture(
    host: str,
    port: int,
    label: str,
    out_dir: Path,
    include_ewram: bool = False,
    include_iwram: bool = False,
    timeout: float = 5.0,
    screenshot: Path | None = None,
) -> dict[str, Any]:
    """Capture graphics plus optional EWRAM/IWRAM for local gameplay-state analysis."""
    clean = safe_label(label)
    out_dir.mkdir(parents=True, exist_ok=True)

    client = DebugClient(host, port, timeout)
    menu_lists: list[dict[str, Any]] | None = None
    try:
        screenshot_name = f"{clean}.png"
        if screenshot is None:
            screenshot_response = client.request("screenshot")
            width, height = screenshot_response.get("w"), screenshot_response.get("h")
            if not isinstance(width, int) or not isinstance(height, int) or width <= 0 or height <= 0:
                raise ValueError("screenshot response has invalid dimensions")
            screenshot_rgb = decode_hex_response(screenshot_response)
            expected = width * height * 3
            if len(screenshot_rgb) != expected:
                raise ValueError(
                    f"screenshot returned {len(screenshot_rgb)} RGB bytes; expected {expected}"
                )
            Image.frombytes("RGB", (width, height), screenshot_rgb).save(out_dir / screenshot_name)
        else:
            # For runs where the server cannot read the picture back: a PNG of
            # the same frame taken outside the game, reduced to native pixels.
            with Image.open(screenshot) as source:
                width, height = 240, 160
                source.convert("RGB").resize((width, height), Image.NEAREST).save(
                    out_dir / screenshot_name)

        regions = {
            "vram": ( "read_vram", 0x06000000, 96 * 1024, f"{clean}.vram.bin"),
            "palette": ("read_pal", 0x05000000, 1024, f"{clean}.pal.bin"),
            "oam": ("read_oam", 0x07000000, 1024, f"{clean}.oam.bin"),
            "io": ("read_io", 0x04000000, 0x400, f"{clean}.io.bin"),
        }
        region_meta: dict[str, dict[str, Any]] = {}
        for name, (command, base, length, filename) in regions.items():
            data = read_region(client, command, base, length)
            (out_dir / filename).write_bytes(data)
            region_meta[name] = {
                "command": command,
                "base_address": f"0x{base:08X}",
                "bytes": len(data),
                "file": filename,
            }

        if include_ewram:
            filename = f"{clean}.ewram.bin"
            data = read_region(client, "read_ewram", 0x02000000, 256 * 1024)
            (out_dir / filename).write_bytes(data)
            region_meta["ewram"] = {
                "command": "read_ewram",
                "base_address": "0x02000000",
                "bytes": len(data),
                "file": filename,
            }

        if include_iwram:
            filename = f"{clean}.iwram.bin"
            data = read_region(client, "read_iwram", 0x03000000, 32 * 1024)
            (out_dir / filename).write_bytes(data)
            region_meta["iwram"] = {
                "command": "read_iwram",
                "base_address": "0x03000000",
                "bytes": len(data),
                "file": filename,
            }
            menu_lists = inspect_menu_list_records(data)

        optional: dict[str, Any] = {}
        for key, command in (("ppu", "ppu_state"), ("registers", "get_registers")):
            try:
                optional[key] = client.request(command)
            except (RuntimeError, ValueError, ConnectionError):
                optional[key] = None

    finally:
        client.close()

    manifest = {
        "format_version": 1,
        "rom_identity": {
            "sha1": EXPECTED_ROM_SHA1,
            "crc32": EXPECTED_ROM_CRC32,
            "game_code": "BSKE",
        },
        "label": clean,
        "captured_at_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "endpoint": f"{host}:{port}",
        "screenshot": {
            "file": screenshot_name,
            "width": width,
            "height": height,
            "format": "RGB PNG",
        },
        "regions": region_meta,
        "menu_lists": menu_lists,
        "runtime_state": optional,
        "copyright_notice": (
            "Local diagnostic capture derived from the user's own game image. "
            "Do not commit these files or redistribute extracted data."
        ),
    }
    manifest_path = out_dir / f"{clean}.json"
    manifest_path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    return manifest


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--label", required=True, help="Screen label, e.g. inventory or forge")
    parser.add_argument("--host", default="127.0.0.1", help="Debug TCP host (default: localhost)")
    parser.add_argument("--port", type=int, default=19842, help="Debug TCP port (default: 19842)")
    parser.add_argument("--timeout", type=float, default=5.0, help="Socket timeout in seconds")
    parser.add_argument("--out", type=Path, default=Path("build/ui-captures"),
                        help="Local capture directory (default: build/ui-captures)")
    parser.add_argument("--include-ewram", action="store_true",
                        help="Also capture 256 KiB EWRAM for later gameplay-state correlation")
    parser.add_argument("--include-iwram", action="store_true",
                        help="Also capture 32 KiB IWRAM for later gameplay-state correlation")
    parser.add_argument("--screenshot", type=Path,
                        help="Use this PNG of the current frame instead of asking the server")
    args = parser.parse_args(argv)
    if not 1 <= args.port <= 65535:
        parser.error("--port must be between 1 and 65535")
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(sys.argv[1:] if argv is None else argv)
    try:
        manifest = capture(
            args.host, args.port, args.label, args.out,
            include_ewram=args.include_ewram,
            include_iwram=args.include_iwram, timeout=args.timeout,
            screenshot=args.screenshot,
        )
    except (OSError, ValueError, RuntimeError, ConnectionError) as exc:
        print(f"UI state capture failed: {exc}", file=sys.stderr)
        print(
            "Launch the game with the native debug server enabled; "
            "default endpoint is 127.0.0.1:19842.",
            file=sys.stderr,
        )
        return 2

    print(f"Captured {manifest['label']} ({manifest['screenshot']['width']}x{manifest['screenshot']['height']}).")
    print(f"Local manifest: {args.out / (manifest['label'] + '.json')}")
    print("Screenshot, VRAM, palette, OAM, IO and any RAM dumps remain local under build/.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
