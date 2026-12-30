#!/usr/bin/env python3
"""The disc's files by stage, and what each stage takes of the PS1's memories against the budgets (PLAN.md section 5): it
ends with an error when one is over.

build/ps1pack/disc/: a stage's files one after another, as they are read when it starts, then its sprites in the order the
tests met them, so that what is drawn together lies together:
  STAGE_NN.BIN  the stage's block (made by the link: phase 3)
  TILES_NN.BIN, SOUND_NN.BIN    as tiles.py and sounds.py made them
  SPR_NN.BIN    "SSPS", the frames, the first one's place in the file, 0, then 16 bytes a frame in the order of their addresses
                (address | flags << 24, place / 4, packed | 0x8000 raw, x, y, width / 2, height, 2 spare), at a multiple of
                2048 the frames themselves
  SPR_ALL.BIN   the same with every frame of the game: the way out for one no test met in that stage
12 is the scenes outside a stage. disc.txt: the files in the disc's order. sizes.txt: the table."""
import struct
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import program
import sprites

ROOT, OUT = program.ROOT, program.OUT
DISC, CENSUS = OUT / "disc", ROOT / "build/census"
SETS = 19
SECTOR = 2048
MADE_UP = ("poked", "pokes", "crafted", "dead_", "unspawned", "variants", "test_mode")

# KB. RAM: a stage's block, its code and its songs (180 of data + 40 of overlay). VRAM: what is left for tiles beside
# two pictures of 320 x 224, the palettes (32: phase 0), the sprites' cache and the bitmap.
STAGE_ROOM = 180 + 40
TILE_ROOM = 1024 - 280 - 32 - 340 - 80
TILE_PLAN = 200
SOUND_ROOM = 508
SPRITE_ROOM = 700              # of packed sprites in RAM: over it, a stage streams from the disc
DISC_ROOM = 650 * 1024
# the C of one stage or scene, which its block can hold (phase 3's link puts it there)
CODE = {"stage_03": [3], "stage_04": [4], "stage_05": [0], "stage_08": [8], "stage_09": [9], "stage_0a": [10], "stage_10": [16],
        "stages_0b_0f": [11, 12, 13, 14, 15]}


def met(path):
    """{set: the keys of the sprites a script shows in it, in the order it met them}"""
    fields = (CENSUS / "stage_09.fields").read_text().split()
    frames = np.fromfile(path, np.uint32).reshape(-1, len(fields))
    keys = [line.split() for line in path.with_suffix(".keys").read_text().splitlines()]
    trace = np.fromfile(path.with_suffix(".trace"), np.uint32)
    ends = np.flatnonzero(trace == 0xFFFFFFFF)
    stage, mode = frames[:, fields.index("stage")], frames[:, fields.index("system_mode")]
    number = np.where(np.isin(mode, (4, 5, 6)), stage, SETS - 1)
    found = defaultdict(dict)
    first = 0
    for frame, end in enumerate(ends[:len(frames)]):
        listed = found[int(number[frame])]
        for key in (trace[first:end] & 0xFFFF).tolist():
            listed.setdefault(key)
        first = end + 1
    return {where: [(int(keys[k][1], 16), keys[k][5] == "1") for k in listed] for where, listed in found.items()}


def orders():
    """[a set's sprites, those of the script that shows most first, then what each other adds]"""
    paths = [p for p in sorted(CENSUS.glob("*.frames")) if not any(word in p.stem for word in MADE_UP)]
    by_set = defaultdict(list)
    with ProcessPoolExecutor(6) as pool:
        for found in pool.map(met, paths, chunksize=4):
            for where, listed in found.items():
                by_set[where].append(listed)
    made = []
    for where in range(SETS):
        order = {}
        for listed in sorted(by_set[where], key=len, reverse=True):
            for key in listed:
                order.setdefault(key)
        made.append(list(order))
    return made


def sprite_file(frames, keys, data):
    """SPR_NN.BIN of those keys; and the keys the game's own table does not have (made by no game: a crafted test's)"""
    body, places, missing = bytearray(), {}, []
    for key in keys:
        if key not in frames:
            key = key[0], False    # (a frame the same both ways is kept as the plain one: the console asks so too)
        if key in places:
            continue
        if key not in frames:
            missing.append(key)
            continue
        entry = frames[key]
        size = entry[5] & 0x7FFF
        places[key] = len(body)
        body += data[entry[4]:entry[4] + size]
        body += bytes(-len(body) % 4)
    start = -(-(16 + 16 * len(places)) // SECTOR) * SECTOR
    head = bytearray(b"SSPS" + struct.pack("<3I", len(places), start, 0))
    for key in sorted(places):
        address, _, _, flags, _, size, x, y, width, height = frames[key]
        assert width % 2 == 0 and max(x, y, width // 2, height) < 256 and address < 1 << 24
        head += struct.pack("<2IH4B2x", address | flags << 24, places[key] // 4, size, x, y, width // 2, height)
    return bytes(head).ljust(start, b"\0") + body, missing


def sections():
    """{stage: its block's bytes} of the linked logic, and the C's bytes by file"""
    import blocks
    folder = ROOT / "build/ps1sim/game-linked"
    listed = subprocess.run([program.build.PREFIX + "objdump", "-h", ROOT / "build/ps1sim/linked-game.elf"], check=True,
                            capture_output=True, text=True).stdout
    sizes = {p[1]: int(p[2], 16) for p in map(str.split, listed.splitlines()) if len(p) > 3 and p[0].isdigit()}
    of_stage = {stage: sizes[f".stage_{stages[0]:02x}"] for stages in blocks.BLOCKS for stage in stages}
    of_stage[SETS - 1] = sizes[f".stage_{SETS - 1:02x}"]
    code = {}
    for name in CODE:
        path = folder / f"src__objects__{name}.c.o"
        code[name] = int(subprocess.run([program.build.PREFIX + "size", path], check=True, capture_output=True, text=True).stdout.splitlines()[1].split()[0])
    return of_stage, code, sizes


def main():
    DISC.mkdir(parents=True, exist_ok=True)
    raw = (OUT / "sprites.dir").read_bytes()
    frames = {}
    for entry in struct.iter_unpack(sprites.ENTRY, raw[8:]):
        frames[entry[0], bool(entry[3] & sprites.OPAQUE)] = entry
    data = (OUT / "sprites.bin").read_bytes()
    songs = {int(line.split()[0]): list(map(int, line.split()[1:])) for line in (OUT / "songs.txt").read_text().splitlines()}
    song_bytes = {int(line.split()[0]): int(line.split()[1]) for line in (OUT / "song_sizes.txt").read_text().splitlines()}
    of_stage, code, sizes = sections()
    lines, disc, over, unknown = [], [], [], set()

    def put(name, made):
        (DISC / name).write_bytes(made)
        disc.append((name, len(made)))
        return len(made)

    put("SOUND.BIN", (OUT / "sound_common.bin").read_bytes())
    lines.append("set       block  code songs  = RAM | tiles VRAM | sound SPU | sprites: frames, packed | read at the start")
    for number, keys in enumerate(orders()):
        name = f"{number:02X}"
        tiles_raw = (OUT / f"tiles_{number:02x}.bin").read_bytes()
        tiles = struct.unpack_from("<I", tiles_raw, 4)[0] / 8
        sound = (OUT / f"sound_{number:02x}.bin").read_bytes()
        spu = (struct.unpack_from("<I", sound, 4)[0] + disc[0][1]) / 1024
        own = sum(size for file, size in code.items() if number in CODE[file])
        music = sum(song_bytes[song] for song in songs[number])
        ram = (of_stage[number] + own + music) / 1024
        put(f"TILES_{name}.BIN", tiles_raw)
        put(f"SOUND_{name}.BIN", sound)
        made, missing = sprite_file(frames, keys, data)
        unknown.update(missing)
        packed = put(f"SPR_{name}.BIN", made) / 1024
        for what, value, room in (("RAM", ram, STAGE_ROOM), ("tiles", tiles, TILE_ROOM), ("sound", spu, SOUND_ROOM)):
            if value > room:
                over.append(f"{name}: {what} {value:.0f} KB of {room}")
        notes = ("  tiles over the plan's 200: takes the reserve" if tiles > TILE_PLAN else "") + ("  streams" if packed > SPRITE_ROOM else "")
        lines.append(f"{'stage ' + name if number < SETS - 1 else 'scenes  '}  {of_stage[number] / 1024:5.0f} {own / 1024:5.0f} {music / 1024:5.0f}  "
                     f"= {ram:3.0f} | {tiles:10.0f} | {spu:9.0f} | {struct.unpack_from('<I', made, 4)[0]:15}, {packed:6.0f} | "
                     f"{ram + len(tiles_raw) / 1024 + len(sound) / 1024:6.0f}{notes}")
    made, _ = sprite_file(frames, sorted(frames), data)
    put("SPR_ALL.BIN", made)
    total = sum(-(-size // SECTOR) * SECTOR for _, size in disc) / 1024
    if total > DISC_ROOM:
        over.append(f"the disc: {total:.0f} KB")
    lines.append(f"rooms: RAM {STAGE_ROOM}, tiles {TILE_ROOM}, sound {SOUND_ROOM} KB; the data in every stage: {sizes['.common'] / 1024:.0f} KB; "
                 f"the disc's files: {total / 1024:.1f} MB; sprites shown that are not in the game's table: {len(unknown)}")
    lines += [f"OVER {one}" for one in over] or ["nothing is over its room"]
    (OUT / "disc.txt").write_text("".join(f"{name} {size}\n" for name, size in disc))
    (OUT / "sizes.txt").write_text("\n".join(lines) + "\n")
    print("\n".join(lines))
    if unknown:
        print("  ", *(f"{address:06X}" for address, _ in sorted(unknown)))
    return bool(over)


if __name__ == "__main__":
    sys.exit(main())
