#!/usr/bin/env python3
"""Write a binary file as a C++ byte array: embed_file.py INPUT OUTPUT NAME."""
import sys
from pathlib import Path

source, target, name = sys.argv[1:4]
data = Path(source).read_bytes()
lines = [",".join(str(b) for b in data[i:i + 24]) + "," for i in range(0, len(data), 24)]
Path(target).parent.mkdir(parents=True, exist_ok=True)
Path(target).write_text(
    f"// Generated from {Path(source).name}. Do not edit.\n#pragma once\n"
    f"constexpr unsigned char {name}[] = {{\n" + "\n".join(lines) + "\n};\n")
