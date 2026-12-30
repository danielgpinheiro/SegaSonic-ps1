#!/usr/bin/env python3
"""The tiles each stage needs, for the PS1: those the tile sets of its block map write (all of it, whether a test went
there or not) and those the tests saw beside them (the fixed layers, the scenes). The scripts are read as
src/video/video.c's run_layer_script does.

build/ps1pack/tiles_NN.bin (12: the scenes outside a stage): "SSTL", the tiles, then their numbers (halfwords; a word's
room), a byte each of what they are (1: nothing drawn, 2: no hole in it; bits 2-3: the next one is this one turned, as the
cells with those bits 14-15 show it: its number has bit 15 too; a word's room), then their pixels in the
PS1's order in pieces of 64 tiles, each packed (LZ4) after its size in a word, at a multiple of 4."""
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import program
import sprites

ROOT, OUT = program.ROOT, program.OUT
STAGES = 18
PIECE = 64
SCENES = STAGES               # the file of the scenes
EMPTY, WHOLE = 1, 2
MOST = 9 * 256                # places in VRAM (TILE_PAGES, ports/ps1/render/tiles.h)

OPS = {name: int(code) for name, code in re.findall(r"^\tSCRIPT_(\w+)\s*= (\d+)", (ROOT / "src/video/video.c").read_text(), re.M)}
IN_PLAY = 6    # system_mode


def cells_of(script, words):
    """the cells' words a script writes; 'words' is the script dictionary, which it may change"""
    at, slot, made = 0, 0, set()

    def byte():
        nonlocal at
        at += 1
        return script[at - 1]

    def number():
        return byte() | byte() << 8

    while True:
        code = byte()
        if code < 128:
            made.add(words[code])
        elif code == OPS["SET_CELL"] or code == OPS["SKIP_LONG"]:
            number()
        elif code == OPS["SKIP"]:
            byte()
        elif code in (OPS["FILL"], OPS["FILL_DOWN"], OPS["FILL_DOWN_WIDE"], OPS["FILL_UP"], OPS["REPEAT"]):
            byte()
            made.add(number())
        elif code == OPS["COUNT_UP"] or code == OPS["COUNT_DOWN"]:
            count, first = byte(), number()
            made |= {(first + (i if code == OPS["COUNT_UP"] else -i)) & 0xFFFF for i in range(count)}
        elif code == OPS["BYTES"]:
            count, group = byte(), byte()
            made |= {group << 8 | byte() for _ in range(count)}
        elif code == OPS["WORDS"]:
            made |= {number() for _ in range(byte())}
        elif code == OPS["WORDS_TO_DICTIONARY"]:
            for _ in range(byte()):
                words[slot] = number()
                made.add(words[slot])
                slot = (slot + 1) & 127
        elif code == OPS["CLEAR_PAGES"]:
            number()
            byte()
            made.add(0)
        else:
            return made


def followed(piece, offset, each=4):
    """a list of pointers up to an empty one"""
    while offset in piece.pointers:
        yield piece.pointers[offset]
        offset += each


def stage_sets(tables, stage):
    """[the tiles (with the stage's bank; bits 16-17: turned so) of each of its tile sets]"""
    bank = tables["stage_tile_bank_bits"].data[tables["stage_tile_bank_bits"].starts["stage_tile_bank_bits"] + stage]
    piece, offset = tables["stage_tile_sets"].pointers[stage * 4]
    sets, words = [], [0] * 128
    for at in range(offset, len(piece.data), 4):
        if at not in piece.pointers:
            sets.append(set())
            continue
        listed, first = piece.pointers[at]
        cells = set()
        for script, start in followed(listed, first):
            cells |= cells_of(script.data[start:], words)
        sets.append({bank << 13 | cell & 0x1FFF | cell >> 14 << 16 for cell in cells})
    return sets


def also(kind):
    """{set: the numbers} of also.txt"""
    listed = defaultdict(set)
    for line in Path(__file__).with_name("also.txt").read_text().splitlines():
        if not line.startswith("#") and line.split()[1] == kind:
            listed[int(line.split()[0], 16)].add(int(line.split()[2], 16))
    return listed


def map_sets(tables):
    """{stage: the tile sets its block map names}"""
    maps = tables["stage_block_maps"]
    data = maps.pointers[0][0].data
    starts = [maps.pointers[stage * 4][1] for stage in range(STAGES)]
    ends = {start: end for start, end in zip(sorted(set(starts)), [*sorted(set(starts))[1:], len(data)])}
    return {stage: set(data[start:ends[start]]) for stage, start in enumerate(starts)}


def seen_tiles():
    """{stage: the tiles the tests saw in play, whatever scene}, and those of the modes outside a stage"""
    stages, modes = defaultdict(set), defaultdict(set)
    for path in (ROOT / "build/census").glob("*.tiles"):
        if any(word in path.stem for word in ("poked", "pokes", "crafted", "dead_", "unspawned", "variants", "test_mode")):
            continue
        rows = np.unique(np.fromfile(path, np.uint32))
        for row in rows.tolist():
            (stages[row >> 16 & 0xFF] if row >> 24 == IN_PLAY else modes[row >> 24]).add(row & 0xFFFF)
    return stages, modes


def pixels_of(graphics, tiles):
    # (the byte pairs of each half of a row are swapped: runtime/src/video_draw.c, byte_of_pens)
    raw = np.frombuffer(graphics, np.uint8, sprites.TILES).reshape(-1, 16, 8)[sorted(tiles)][:, :, [0, 2, 1, 3, 4, 6, 5, 7]].reshape(-1, 128)
    return (raw >> 4 | raw << 4).astype(np.uint8)


def write(path, graphics, numbers, turned):
    """'turned': {tile: the one way its cells turn it}; as many of them as have room get that picture too"""
    numbers = sorted(numbers)
    pixels = pixels_of(graphics, numbers)
    pens = dict(zip(numbers, np.stack([pixels & 15, pixels >> 4], 2).reshape(len(numbers), 16, 16)))
    twice = [number for number in sorted(turned) if pens[number].any()][:MOST - len(numbers)]
    # (pairs first: the two are side by side)
    placed = [(number, turn) for number in twice for turn in (0, turned[number])] + [(number, 0) for number in numbers if number not in set(twice)]
    shown = np.stack([pens[number][::-1 if turn & 2 else 1, ::-1 if turn & 1 else 1] for number, turn in placed]).reshape(len(placed), 256)
    pixels = shown[:, ::2] | shown[:, 1::2] << 4
    kinds = bytes(EMPTY * int(not tile.any()) | WHOLE * int(tile.all()) | (turned[number] << 2 if at < 2 * len(twice) and not turn else 0)
                  for at, ((number, turn), tile) in enumerate(zip(placed, shown)))
    numbers = [number | (0x8000 if turn else 0) for number, turn in placed]
    listed = b"".join(struct.pack("<H", number) for number in numbers)
    out = bytearray(b"SSTL" + struct.pack("<I", len(numbers)) + listed + bytes(-len(listed) % 4) + kinds + bytes(-len(kinds) % 4))
    for at in range(0, len(numbers), PIECE):
        packed = sprites.compressed(pixels[at:at + PIECE].tobytes(), True)    # (a last piece of a tile or two may grow)
        out += struct.pack("<I", len(packed)) + packed + bytes(-len(packed) % 4)
    path.write_bytes(out)
    return len(out), kinds, len(twice)


def main():
    sprites.make_graphics()
    graphics = sprites.GRAPHICS.read_bytes()
    _, tables = program.pieces()
    stages, modes = seen_tiles()
    named = map_sets(tables)
    sizes, ways = {}, {}
    for stage in range(STAGES):
        sets = stage_sets(tables, stage)
        cells = set().union(*(sets[number] for number in named[stage] if number < len(sets)))
        of_map, ways[stage] = {cell & 0xFFFF for cell in cells}, defaultdict(set)
        for cell in cells:
            if cell >> 16:
                ways[stage][cell & 0xFFFF].add(cell >> 16)
        sizes[stage] = (of_map | stages[stage], len(stages[stage] - of_map))
    sizes[SCENES] = (set().union(*modes.values()), 0)
    for number, more in also("tile").items():
        tiles, beside = sizes[number]
        sizes[number] = tiles | more, beside + len(more - tiles)
    for number, (tiles, beside) in sizes.items():
        # (no stage turns a tile two ways: such a one would be drawn turned by the GPU)
        turned = {tile: min(how) for tile, how in ways.get(number, {}).items() if len(how) == 1}
        size, kinds, twice = write(OUT / f"tiles_{number:02x}.bin", graphics, tiles, turned)
        print(f"{'stage ' + format(number, '02X') if number < STAGES else 'scenes'}: {len(tiles)} tiles, {len(tiles) / 8:.0f} KB, packed "
              f"{size / 1024:.0f} KB; {beside} only seen, not in the map; {kinds.count(EMPTY)} empty, {sum(kind & WHOLE != 0 for kind in kinds)} without a hole, "
              f"{twice} of {len(turned)} turned too")


if __name__ == "__main__":
    main()
