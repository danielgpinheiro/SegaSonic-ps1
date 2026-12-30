#!/usr/bin/env python3
"""Every sprite frame of the game (its own table of frames, not only those the tests saw) for the PS1: the arcade's end codes
made plain transparency, the empty edges cut off, the pixels in the PS1's order, each frame packed on its own (LZ4).

build/ps1pack/sprites.bin: the packed frames one after another, each at a multiple of 4; sprites.dir: "SSPD", the frames, then
for each, by address then way of drawing: address (bank << 20 | word), words a row, rows, flags (1: 8 bits, 2: opaque),
place, packed bytes (0 at an empty frame), x, y, width and height of what is kept (width in pixels, a multiple of 4 or 2).
One wider than 60 halfwords or higher than 240 rows is in pieces of that, from the left, then down, each piece's rows
together: a texture page has no room for more, and so a piece goes to VRAM as it is (ports/ps1/render/sprites.c).
tools/ps1/pack/verify_sprites.c unpacks them and compares with the graphics, pen by pen."""
import ctypes
import glob
import struct
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import program

ROOT = program.ROOT
OUT = program.OUT
GRAPHICS = OUT / "graphics.bin"    # segasonic_ps1_headless --ps1-graphics: the tiles, then the sprites
TILES = 0x200000
RAW = 1 << 15                       # in the packed bytes: kept as they are
BITS8, OPAQUE = 1, 2
PIECE_BYTES, PIECE_ROWS = 120, 240
ENTRY = "<IBBBxIHHHHH"              # sprites.dir's: address, words, rows, flags, place, packed, x, y, width, height
# the title's Sonic, the only frames of 8 bits a pixel (src/scenes/title.c: SPRITE_8_BITS): where their pixels are
TITLE_8_BITS = ((0x089B04, 0x08D9AC), (0x205170, 0x228540))

lz4 = ctypes.CDLL("/opt/homebrew/lib/liblz4.dylib")
graphics = None


def make_graphics():
    program.OUT.mkdir(parents=True, exist_ok=True)
    tool = ROOT / "build/bin/segasonic_ps1_headless"
    if not GRAPHICS.exists() or GRAPHICS.stat().st_mtime < max(tool.stat().st_mtime, program.ASSETS.stat().st_mtime):
        program.build.run([tool, "--assets", program.ASSETS, "--ps1-graphics", GRAPHICS])


def seen_keys():
    """{(address, words, rows, bits8, opaque)} of phase 0's census (tools/ps1/census), for the ways a frame is drawn"""
    keys = set()
    for path in glob.glob(str(ROOT / "build/census/*.keys")):
        for line in open(path):
            _, address, words, rows, bits, opaque, *_ = line.split()
            keys.add((int(address, 16), int(words), int(rows), int(bits) == 8, opaque == "1"))
    return keys


def frames():
    """[(address, words, rows, 8 bits)] of the game's table, in the order of their addresses"""
    _, tables = program.pieces()
    found = set()
    for width, height, bank, address in struct.iter_unpack("<4H", tables["sprite_frame_records"].data):
        address |= (bank >> 11 & 1 | bank >> 13 & 2) << 20 | (height & 0xF000) << 4
        bits8 = any(first <= address < end for first, end in TITLE_8_BITS)
        words = width // 4 if bits8 else width // 8
        if words and height & 0xFF and words < 64:
            found.add((address, words, height & 0xFF, bits8))
    return sorted(found)


def pens_of(address, words, rows, bits8, opaque):
    """the frame's pens by row; the ones that are not drawn are 0"""
    raw = np.frombuffer(graphics, np.uint8, words * rows * 4, TILES + address * 4).reshape(rows, words * 4)
    pens = raw.copy() if bits8 else np.stack([raw >> 4, raw & 15], 2).reshape(rows, -1)
    each, end = (4, 255) if bits8 else (8, 15)
    if not opaque:
        last = pens[:, each - 1::each] == end
        for y in np.flatnonzero(last.any(1)):
            pens[y, (int(last[y].argmax()) + 1) * each:] = 0
        for edge in (0, each - 1):
            column = pens[:, edge::each]
            column[column == end] = 0
    return pens


def compressed(data):
    room = ctypes.create_string_buffer(len(data) * 2 + 64)
    size = lz4.LZ4_compress_HC(data, room, len(data), len(room), 12)
    return room.raw[:size] if 0 < size < len(data) else None


def convert(key):
    """(key, x, y, width, height, packed bytes, whether they are packed)"""
    global graphics
    if graphics is None:
        graphics = GRAPHICS.read_bytes()
    pens = pens_of(*key)
    rows, columns = np.flatnonzero(pens.any(1)), np.flatnonzero(pens.any(0))
    if not len(rows):
        return key, 0, 0, 0, 0, b"", False
    x, y = int(columns[0]), int(rows[0])
    pens = pens[y:rows[-1] + 1, x:columns[-1] + 1]
    pens = np.pad(pens, ((0, 0), (0, -pens.shape[1] % (2 if key[3] else 4))))
    data = (pens if key[3] else pens[:, 0::2] | pens[:, 1::2] << 4).astype(np.uint8)
    data = b"".join(data[row:row + PIECE_ROWS, at:at + PIECE_BYTES].tobytes()
                    for row in range(0, data.shape[0], PIECE_ROWS) for at in range(0, data.shape[1], PIECE_BYTES))
    packed = compressed(data)
    return key, x, y, pens.shape[1], pens.shape[0], packed or data, packed is not None


def ways(chunk):
    """the frames of 'chunk' both ways; the opaque one is left out when nothing tells them apart"""
    made = []
    for key in chunk:
        plain, opaque = convert((*key, False)), convert((*key, True))
        made.append((plain, opaque, plain[1:] == opaque[1:]))
    return made


def main():
    make_graphics()
    keys, seen = frames(), seen_keys()
    with ProcessPoolExecutor(6) as pool:
        made = [row for part in pool.map(ways, [keys[at:at + 64] for at in range(0, len(keys), 64)]) for row in part]
    chosen, both = [], 0
    for plain, opaque, same in made:
        key = plain[0][:4]
        if same:
            chosen.append((plain, 0))
        else:
            # (both, whatever the tests saw: the disc has room, and the console must not draw the wrong one)
            both += 1
            chosen += [(plain, 0), (opaque, OPAQUE)]
    data, rows, whole = bytearray(), [], 0
    places = {}
    for (key, x, y, width, height, packed, is_packed), flags in chosen:
        if packed and (packed, is_packed) not in places:
            places[packed, is_packed] = len(data)
            data += packed + bytes(-len(packed) % 4)
        whole += width * height // (1 if key[3] else 2)
        assert len(packed) < RAW
        rows.append(struct.pack(ENTRY, key[0], key[1], key[2], flags | (BITS8 if key[3] else 0), places.get((packed, is_packed), 0),
                                len(packed) | (0 if is_packed or not packed else RAW), x, y, width, height))
    (OUT / "sprites.bin").write_bytes(data)
    (OUT / "sprites.dir").write_bytes(b"SSPD" + struct.pack("<I", len(rows)) + b"".join(rows))
    missing = [key for key in seen if key[:4] not in set(keys)]
    print(f"{len(keys)} frames, {len(rows)} kept ({both} both ways, {len(chosen) - len(places)} empty or the same as another), "
          f"{whole / 1024:.0f} KB, packed {len(data) / 1024:.0f} KB; seen in the tests and not in the table: {len(missing)} "
          + " ".join(f"{key[0]:06X}" for key in missing[:9]))


if __name__ == "__main__":
    main()
