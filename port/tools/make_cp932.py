#!/usr/bin/env python3
"""Write port/app/src/cp932_table.h: the characters of code page 932 (Shift_JIS as Windows has it).

    python3 port/tools/make_cp932.py

A row for each lead byte (0x81..0x9F, 0xE0..0xFC), in it a character for each trail byte 0x40..0xFC; 0 for none.
"""
import pathlib


def main() -> None:
    values = []
    for lead in [*range(0x81, 0xA0), *range(0xE0, 0xFD)]:
        for trail in range(0x40, 0xFD):
            try:
                values.append(ord(bytes((lead, trail)).decode("cp932")))
            except (UnicodeDecodeError, TypeError):
                values.append(0)
    lines = [", ".join("0x%04X" % v if v else "0" for v in values[i:i + 16]) for i in range(0, len(values), 16)]
    out = pathlib.Path(__file__).resolve().parents[1] / "app/src/cp932_table.h"
    out.write_text("// Made by port/tools/make_cp932.py.\n#include <stdint.h>\n\nstatic const uint16_t CP932[60 * 189] = {\n    "
                   + ",\n    ".join(lines) + "};\n", encoding="ascii")


if __name__ == "__main__":
    main()
