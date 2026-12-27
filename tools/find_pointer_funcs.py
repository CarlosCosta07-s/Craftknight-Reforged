#!/usr/bin/env python3
"""Find Thumb functions that are only reached through pointer tables in ROM.

The static finder follows direct calls, so handlers stored in data tables are
missed and end up on the interpreter. This reads YOUR ROM and writes a TOML
fragment of [[extra_func]] entries (addresses only, no game code).

usage: find_pointer_funcs.py <rom.gba> <dispatch_table.cpp> [miss-log.toml.frag]
"""
import re
import struct
import sys

BASE = 0x08000000


def main():
    rom = open(sys.argv[1], "rb").read()
    known = {int(x, 16) for x in re.findall(r"0x(08[0-9A-Fa-f]{6})", open(sys.argv[2]).read())}
    code_end = max(known) + 0x1000

    def u16(a):
        return struct.unpack_from("<H", rom, a - BASE)[0]

    def is_target(v):
        return v & 1 and BASE + 0xC0 <= v - 1 < code_end

    words = struct.unpack("<%dI" % (len(rom) // 4), rom)
    found = set()
    for i, v in enumerate(words):
        if not is_target(v):
            continue
        a = v - 1
        push_lr = u16(a) & 0xFF00 == 0xB500
        # A run of three or more code pointers is a handler table even when the
        # handlers are leaf routines without a push.
        run = 1
        for step in (-1, 1):
            j = i + step
            while 0 <= j < len(words) and run < 3 and is_target(words[j]):
                run += 1
                j += step
        if push_lr or (run >= 3 and u16(a) not in (0x0000, 0xFFFF)):
            found.add(a)

    # Entries the runtime itself reported (return points inside the sound driver
    # have no pointer in ROM).
    if len(sys.argv) > 3:
        for x in re.findall(r"addr = 0x(\w+)", open(sys.argv[3]).read()):
            if int(x, 16) >= BASE:
                found.add(int(x, 16))

    for a in sorted(found - known):
        print('[[extra_func]]\naddr = 0x%08X\nmode = "thumb"\n' % a)
    print("found %d, new %d" % (len(found), len(found - known)), file=sys.stderr)


if __name__ == "__main__":
    main()
