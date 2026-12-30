#!/usr/bin/env python3
"""The pad's buttons for OPTIONS > CONTROLS, from Kenney's Input Prompts Pixel (CC0, ports/sdl/prompts), as rows of one colour:
prompts.inc for ports/ps1/platform/prompts.cpp. A row is a halfword: x | y << 4 | length - 1 << 8 | colour << 12."""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SHEET = ROOT / "ports/sdl/prompts/input_prompts.bmp"
SIZE, CLEAR = 16, 0xFF00FF
# (row, column, the column of the rest of its picture or None), in the order of buttons.h, then the left stick's four ways
PICTURES = [(18, 4, None), (12, 16, None), (14, 16, None), (18, 5, None), (1, 1, None), (1, 2, None), (1, 3, None), (1, 4, None),
            (18, 17, None), (18, 18, None), (18, 19, None), (18, 20, None), (16, 17, 18), (16, 19, 20), (16, 23, 24), (16, 21, 22),
            (12, 9, None), (12, 11, None), (12, 12, None), (12, 10, None)]


def bitmap(path):
    data = path.read_bytes()
    start, _, width, height, _, bits, packed = struct.unpack_from("<IIiiHHI", data, 10)
    if bits not in (24, 32) or packed not in (0, 3):
        sys.exit(f"{path}: {bits} bits, kind {packed}")
    step, line = bits // 8, (width * bits + 31) // 32 * 4
    rows = [[int.from_bytes(data[start + y * line + x * step:][:3], "little") for x in range(width)] for y in range(abs(height))]
    return rows[::-1] if height > 0 else rows


def make(out):
    sheet, colours, rows, starts = bitmap(SHEET), [], [], [0]
    for row, column, over in PICTURES:
        for y in range(SIZE):
            line = sheet[row * SIZE + y]
            pixels = line[column * SIZE:][:SIZE]
            if over is not None:
                pixels = [b if b != CLEAR else a for a, b in zip(pixels, line[over * SIZE:][:SIZE])]
            x = 0
            while x < SIZE:
                end = x + 1
                while end < SIZE and pixels[end] == pixels[x]:
                    end += 1
                if pixels[x] != CLEAR:
                    if pixels[x] not in colours:
                        colours.append(pixels[x])
                    rows.append(x | y << 4 | end - x - 1 << 8 | colours.index(pixels[x]) << 12)
                x = end
        starts.append(len(rows))
    if len(colours) > 16:
        sys.exit(f"{len(colours)} colours")
    swapped = [(c & 0xFF) << 16 | c & 0xFF00 | c >> 16 for c in colours]
    text = "/* made by tools/ps1/pack/prompts.py from Kenney's Input Prompts Pixel (CC0) */\n"
    text += "static const uint32_t s_colours[] = {" + ", ".join(f"{c:#x}" for c in swapped) + "};\n"
    text += "static const uint16_t s_starts[] = {" + ", ".join(map(str, starts)) + "};\n"
    text += "static const uint16_t s_rows[] = {" + ", ".join(f"{r:#x}" for r in rows) + "};\n"
    if not out.exists() or out.read_text() != text:
        out.write_text(text)


if __name__ == "__main__":
    make(Path(sys.argv[1]))
