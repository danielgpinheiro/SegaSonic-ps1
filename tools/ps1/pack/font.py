#!/usr/bin/env python3
"""The small letters of the version on the title and of the debug overlay: 5 x 7 pixels as rectangles of one colour, which take no VRAM.
font.inc for ports/ps1/platform/text.cpp. A rectangle is a halfword: x | y << 3 | width - 1 << 6 | height - 1 << 9."""
import sys
from pathlib import Path

W, H = 5, 7
GLYPHS = {
    "0": "1F 11 11 11 11 11 1F", "1": "04 0C 04 04 04 04 0E", "2": "1F 01 01 1F 10 10 1F", "3": "1F 01 01 1F 01 01 1F",
    "4": "11 11 11 1F 01 01 01", "5": "1F 10 10 1F 01 01 1F", "6": "1F 10 10 1F 11 11 1F", "7": "1F 01 01 01 01 01 01",
    "8": "1F 11 11 1F 11 11 1F", "9": "1F 11 11 1F 01 01 1F", "A": "0E 11 11 1F 11 11 11", "B": "1E 11 11 1E 11 11 1E",
    "C": "0F 10 10 10 10 10 0F", "D": "1E 11 11 11 11 11 1E", "E": "1F 10 10 1E 10 10 1F", "F": "1F 10 10 1E 10 10 10",
    "I": "0E 04 04 04 04 04 0E", "K": "11 11 12 1C 12 11 11", "M": "11 1B 15 15 11 11 11", "N": "11 19 19 15 13 13 11",
    "O": "0E 11 11 11 11 11 0E", "P": "1F 11 11 1F 10 10 10", "R": "1E 11 11 1E 12 11 11", "S": "0F 10 10 0E 01 01 1E",
    "T": "1F 04 04 04 04 04 04", "U": "11 11 11 11 11 11 0E", "V": "11 11 11 11 11 0A 04", "W": "11 11 11 15 15 1B 11",
    "Y": "11 11 0A 04 04 04 04", "/": "01 01 02 04 08 10 10", "-": "00 00 00 0E 00 00 00",
}


def cover(rows):
    """few rectangles that give the letter: the largest of what is left first (they may lie over one another: one colour)"""
    lit = {(x, y) for y, row in enumerate(rows) for x in range(W) if row >> (W - 1 - x) & 1}
    every = [(x, y, w, h, cells) for y in range(H) for x in range(W) for w in range(1, W - x + 1) for h in range(1, H - y + 1)
             if (cells := {(x + i, y + j) for i in range(w) for j in range(h)}) <= lit]
    left, made = set(lit), []
    while left:
        best = max(every, key=lambda one: (len(one[4] & left), -len(one[4])))
        made.append(best[:4])
        left -= best[4]
    return made


def make(out):
    text, starts, listed = "/* made by tools/ps1/pack/font.py */\n", [0], []
    for rows in GLYPHS.values():
        listed += [x | y << 3 | w - 1 << 6 | h - 1 << 9 for x, y, w, h in cover([int(row, 16) for row in rows.split()])]
        starts.append(len(listed))
    of = [list(GLYPHS).index(chr(c)) if chr(c) in GLYPHS else 255 for c in range(32, 96)]
    text += "static const uint8_t s_glyphOf[64] = {" + ", ".join(map(str, of)) + "};    /* from the space on; 255: nothing */\n"
    text += "static const uint8_t s_starts[] = {" + ", ".join(map(str, starts)) + "};\n"
    text += "static const uint16_t s_glyphs[] = {" + ", ".join(f"{one:#x}" for one in listed) + "};\n"
    assert starts[-1] < 256
    if not out.exists() or out.read_text() != text:
        out.write_text(text)


if __name__ == "__main__":
    make(Path(sys.argv[1]))
