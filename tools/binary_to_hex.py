#!/usr/bin/env python3
from pathlib import Path
import sys

source = Path(sys.argv[1])
output = Path(sys.argv[2])
data = source.read_bytes()
if len(data) % 4:
    raise ValueError("RISC-V text section is not a multiple of 4 bytes")
output.write_text("".join(
    f"{int.from_bytes(data[i:i + 4], 'little'):08x}\n"
    for i in range(0, len(data), 4)
))
