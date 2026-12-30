#!/usr/bin/env python3
"""The disc's files by stage, and what each stage takes of the PS1's memories against the budgets (PLAN.md section 5): it
ends with an error when one is over.

build/ps1pack/disc/: a stage's files one after another, as they are read when it starts, then its sprites:
  STAGE_NN.BIN  the stage's code and block (made by the link: ports/ps1)
  TILES_NN.BIN, SOUND_NN.BIN    as tiles.py and sounds.py made them
  SPR_NN.BIN    the sprites in blocks of BLOCK bytes (ports/ps1/render/store.c). "SSP3"; the frames, the blocks (2 bytes each); where
                the first block is in the file; 0. Then 8 bytes a block: where on the route it is wanted (a bit for each 2,048
                steps), whose it is (0 Sonic, 1 Ray, 2 Mighty, 3 anybody's), 1 when no test met its frames, 2 spare. Then the
                frames in the order of their addresses, 4 bytes each: address << 10 | flags << 8 | block, then 2 bytes each: the
                place in the block / 4. A frame: packed bytes | 0x8000 raw, x, y, width / 2, height, 2 spare, its pixels
  SOUND_13.BIN  the scenes' with every song
  SPR_13, SPR_14.BIN    the same for the demos in stages 08 and 09: a demo is always the same play, so exactly its frames
  SPR_ALL.BIN   every frame of the game, the way out for one a set has not: a sector with "SSPA", the frames, the sectors of the
                index, where the first frame is, and address << 8 | flags of each index sector's first; the index, 256 frames a
                sector: address | flags << 24, where it is in the file. No frame of a block's size or less crosses 5 sectors' bounds
12 is the scenes outside a stage. disc.txt: the files in the disc's order. sizes.txt: the table."""
import json
import struct
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import blocks
import overlays
import program
import sprites
import tiles as tile_sets

ROOT, OUT = program.ROOT, program.OUT
DISC, CENSUS = OUT / "disc", ROOT / "build/census"
SETS = 19
DEMOS = {8: 19, 9: 20}         # the demos' own sets of sprites, by stage (ports/ps1/render/sets.c)
SPRITE_SETS = SETS + len(DEMOS)
SECTOR = 2048
MADE_UP = ("poked", "pokes", "crafted", "dead_", "unspawned", "variants", "test_mode")

# KB. RAM: a stage's block, its code and its songs, which lie at the arena's end (180 of data + 40 of overlay). VRAM: what is left for tiles beside
# two pictures of 320 x 224, the palettes (32: phase 0), the sprites' cache and the bitmap.
STAGE_ROOM = 180 + 40
TILE_ROOM = 1024 - 280 - 32 - 340 - 80
TILE_PLAN = 200
SOUND_ROOM = 508
SPRITE_ROOM = 560              # of packed sprites in RAM: over it, a stage streams from the disc
BLOCK = 10240
DISC_ROOM = 650 * 1024


def met(path):
    """{(set, address, opaque): where on the route} of a census script"""
    fields = path.with_suffix(".fields").read_text().split()
    frames = np.fromfile(path, np.uint32).reshape(-1, len(fields))
    keys = [line.split() for line in path.with_suffix(".keys").read_text().splitlines()]
    keys = [(int(key[1], 16), key[5] == "1") for key in keys]
    trace = np.fromfile(path.with_suffix(".trace"), np.uint32)
    ends = np.flatnonzero(trace == 0xFFFFFFFF)[:len(frames)]
    stage, mode, route = (frames[:len(ends), fields.index(name)] for name in ("stage", "system_mode", "route"))
    of_set = np.where(np.isin(mode, (4, 5, 6)), stage, SETS - 1)
    for at, number in DEMOS.items():
        of_set[np.isin(mode, (4, 5)) & (stage == at)] = number
    where = of_set.astype(np.int64) << 32 | (route >> 11).astype(np.int64) << 16
    of = np.searchsorted(ends, np.arange(ends[-1] + 1 if len(ends) else 0))
    listed = trace[:len(of)]
    real = listed != 0xFFFFFFFF
    found = defaultdict(int)
    for row in np.unique(where[of[real]] | (listed[real] & 0xFFFF).astype(np.int64)).tolist():
        found[(row >> 32, *keys[row & 0xFFFF])] |= 1 << (row >> 16 & 0xFFFF)
    return dict(found)


def uses(frames, of):
    """[{a set's sprites: (where on the route, the characters that always played then)}], and [{an animation: in how many scripts the
    set showed it}]"""
    paths = [p for p in sorted(CENSUS.glob("*.frames")) if not any(word in p.stem for word in MADE_UP)]
    sets, unknown = [{} for _ in range(SPRITE_SETS)], set()
    shown = [defaultdict(int) for _ in range(SPRITE_SETS)]

    def add(where, address, opaque, bins, always):
        if (address, opaque) not in frames:
            opaque = False    # (a frame the same both ways is kept as the plain one: the console asks so too)
        if (address, opaque) not in frames:
            unknown.add(address)    # (made by no game: a crafted test's)
            return
        before = sets[where].get((address, opaque), (0, 7))
        sets[where][address, opaque] = before[0] | bins, before[1] & always

    with ProcessPoolExecutor(6) as pool:
        for found in pool.map(met, paths, chunksize=4):
            for (where, address, opaque), bins in found.items():
                add(where, address, opaque, bins, 7)
            for where, row in {(where, of.get(address, address)) for where, address, _ in found}:
                shown[where][row] += 1
    for line in Path(__file__).with_name("uses.txt").read_text().splitlines():
        if not line.startswith("#"):
            where, key, bins, always = line.split()
            key = int(key, 16)
            add(int(where, 16), key & 0xFFFFFF, bool(key >> 24 & sprites.OPAQUE), int(bins, 16), int(always))
    return sets, shown, unknown


def animations():
    """{address: (sheet, animation)} and {(sheet, animation): its addresses}, of the asset tree's sheets"""
    of, all_of = {}, defaultdict(list)
    for path in sorted((ROOT / "assets/sprites").glob("*/*.json")):
        sheet = json.loads(path.read_text())
        firsts = sorted(row["first"] for row in sheet.get("rows", [])) or [0]
        for number, frame in enumerate(sheet["frames"]):
            address = int(frame["word"], 16)
            row = sheet["sheet"], max((first for first in firsts if first <= number), default=0)
            of.setdefault(address, row)
            all_of[row].append(address)
    return of, all_of


OWNERS = {"sonic": 0, "ray": 1, "mighty": 2}
ANYBODY = 3
ALONE = (1, 2, 0x11, 0x12)     # no stage with characters to choose: the bonus, the ending, the scenes


def spares(met_here, of, all_of, number):
    """[the animations no test met in this stage but a player may]: what the two other characters do where one was seen to do it,
    and all of the stage's own sheets. (What is in no set at all comes from SPR_ALL)"""
    folder = lambda row: row[0].partition("/")[0]    # noqa: E731
    if number in ALONE:
        return set()
    by_sheet = defaultdict(dict)
    for (sheet, first), addresses in all_of.items():
        by_sheet[sheet][first] = len(addresses)
    found = {row for row in all_of if folder(row) in (f"stage_{number:02x}", "stages_0b_0f" if 0x0B <= number <= 0x0F else "")}
    for row in {of[address] for address, _ in met_here if address in of}:
        if folder(row) not in OWNERS:
            continue
        for who in OWNERS:
            twin = f"{who}/{row[0].partition('/')[2]}"
            # (a sheet that is not cut alike in the three: all of it)
            found |= {(twin, row[1])} if by_sheet[twin] == by_sheet[row[0]] else {(twin, first) for first in by_sheet[twin]}
    return found


def commonness(paths, of):
    """{an animation: in how many scripts it was shown}"""
    seen = defaultdict(set)
    for path in paths:
        for line in path.with_suffix(".keys").read_text().splitlines():
            address = int(line.split()[1], 16)
            seen[of.get(address, address)].add(path.stem)
    return {row: len(scripts) for row, scripts in seen.items()}


def head_of(frame):
    """a frame before its pixels: store.h's store_frame and its parts"""
    _, _, _, _, _, size, x, y, width, height, parts = frame
    return struct.pack("<H4BBx", size, x, y, width // 2, height, len(parts) // 4) + parts


def bytes_of(frame):
    return len(head_of(frame)) + (frame[5] & 0x7FFF)


def blocks_of(met_here, frames, of, all_of, common, spare=()):
    """[(where on the route, whose, 1: no test met them, [keys])]: what is wanted together, together. A character's: the animations
    shown in the most scripts first (in this set, then in all), the order the console reads them in"""
    route = 0
    for bins, _ in met_here.values():
        route |= bins
    steps = bin(route).count("1")
    by_row = defaultdict(int)
    for (address, _), (bins, _) in met_here.items():
        by_row[of.get(address, address)] |= bins
    rows = []

    def add(key, bins, owner, cold):
        # what comes back again and again may come anywhere
        if bin(bins).count("1") >= (min(3, steps) if owner != ANYBODY else max(3, steps / 3)):
            bins = 0xFFFFFFFF
        size = bytes_of(frames[key]) + 3 & ~3
        often = common.get(of.get(key[0], key[0]), (0, 0)) if owner != ANYBODY else (0, 0)
        rows.append(((cold, owner, bins != 0xFFFFFFFF, -often[0], -often[1], bins & -bins, bins.bit_length(), str(of.get(key[0], "")), key), bins, size))

    for key, (bins, always) in met_here.items():
        owner = OWNERS.get(str(of.get(key[0], ("",))[0]).split("/")[0], ANYBODY)
        add(key, by_row[of.get(key[0], key[0])], owner if owner != ANYBODY and always >> owner & 1 else ANYBODY, 0)
    for row in spare:
        by_row[row] |= 0
    for row, bins in by_row.items():
        for address in dict.fromkeys(all_of.get(row, ())):
            if (address, False) in met_here or (address, True) in met_here:
                continue
            for key in ((address, False), (address, True)):
                if key in frames:
                    add(key, bins or 0xFFFFFFFF, OWNERS.get(row[0].split("/")[0], ANYBODY), 1)
    made, now, room = [], None, 0
    for (cold, owner, *_, key), bins, size in sorted(rows, key=lambda row: row[0]):
        if now != (cold, owner) or size > room:
            made.append([0, owner, cold, []])
            now, room = (cold, owner), BLOCK
        made[-1][0] |= bins
        made[-1][3].append(key)
        room -= size
    return made


def sprite_file(frames, made, data):
    """SPR_NN.BIN of those blocks. (One with a frame larger than a block or of one block's list is never read in parts: its blocks are cut anywhere)"""
    whole = len(made) == 1 or any(bytes_of(frames[key]) > BLOCK for _, _, _, keys in made for key in keys)
    body, places = bytearray(), {}
    for number, (_, _, _, keys) in enumerate(made):
        if not whole:
            body += bytes(number * BLOCK - len(body))
        for key in keys:
            _, _, _, _, place, size, x, y, width, height, _ = frames[key]
            assert width % 2 == 0 and max(x, y, width // 2, height) < 256 and key[0] < 1 << 24
            places[key] = len(body)
            body += head_of(frames[key]) + data[place:place + (size & 0x7FFF)]
            body += bytes(-len(body) % 4)
    count = -(-len(body) // BLOCK)
    table = made if not whole else [(0xFFFFFFFF, ANYBODY, 0, None)] * count
    assert count <= 240 and max(key[0] for key in places) < 1 << 22
    start = -(-(16 + 8 * count + 6 * len(places)) // SECTOR) * SECTOR
    head = bytearray(b"SSP3" + struct.pack("<2H2I", len(places), count, start, 0))
    for bins, owner, cold, _ in table:
        head += struct.pack("<I2B2x", bins, owner, cold)
    keys = sorted(places, key=lambda key: (key[0], frames[key][3]))
    head += b"".join(struct.pack("<I", key[0] << 10 | frames[key][3] << 8 | places[key] // BLOCK) for key in keys)
    head += b"".join(struct.pack("<H", places[key] % BLOCK // 4) for key in keys)
    return bytes(head).ljust(start, b"\0") + body + bytes(-len(body) % SECTOR)


def all_file(frames, data):
    """SPR_ALL.BIN"""
    keys = sorted(frames, key=lambda key: (key[0], frames[key][3]))
    index = -(-len(keys) // 256)
    start = (1 + index) * SECTOR
    body, table = bytearray(), bytearray()
    for key in keys:
        _, _, _, flags, place, size, *_ = frames[key]
        bytes_ = bytes_of(frames[key])
        if len(body) % SECTOR + bytes_ > BLOCK:
            body += bytes(-len(body) % SECTOR)
        table += struct.pack("<2I", key[0] | flags << 24, start + len(body))
        body += head_of(frames[key]) + data[place:place + (size & 0x7FFF)]
        body += bytes(-len(body) % 4)
    head = b"SSPA" + struct.pack("<3I", len(keys), index, start) + b"".join(struct.pack("<I", frames[key][3] | key[0] << 8) for key in keys[::256])
    assert len(head) <= SECTOR and len(table) <= index * SECTOR
    return head.ljust(SECTOR, b"\0") + bytes(table).ljust(index * SECTOR, b"\xff") + body + bytes(-len(body) % SECTOR)


def most_wanted(made, characters):
    """the blocks a place of the route wants at most: that stretch's and the next one's"""
    return max(sum(1 for bins, owner, cold, _ in made if not cold and bins >> step & 3 and (owner == ANYBODY or characters >> owner & 1)) for step in range(32))


def sections():
    """{stage: its block's bytes} and {stage: its code's} of the linked logic, and the sections' sizes"""
    listed = subprocess.run([program.build.PREFIX + "objdump", "-h", ROOT / "build/ps1sim/linked-game.elf"], check=True,
                            capture_output=True, text=True).stdout
    sizes = {p[1]: int(p[2], 16) for p in map(str.split, listed.splitlines()) if len(p) > 3 and p[0].isdigit()}
    of_stage = {stage: sizes[f".stage_{stages[0]:02x}"] for stages in blocks.BLOCKS for stage in stages}
    of_stage[SETS - 1] = sizes[f".stage_{SETS - 1:02x}"]
    code = {stage: sizes[f".code_{number}"] for number, stages in enumerate(overlays.FILES.values()) for stage in stages}
    return of_stage, code, sizes


def main():
    DISC.mkdir(parents=True, exist_ok=True)
    raw = (OUT / "sprites.dir").read_bytes()
    frames = {}
    parts, at = (OUT / "sprites.parts").read_bytes(), 0
    for entry in struct.iter_unpack(sprites.ENTRY, raw[8:]):
        end = at + 1 + parts[at] * 4
        frames[entry[0], bool(entry[3] & sprites.OPAQUE)] = (*entry, parts[at + 1:end])
        at = end
    data = (OUT / "sprites.bin").read_bytes()
    of, all_of = animations()
    common = commonness([p for p in CENSUS.glob("*.frames") if not any(word in p.stem for word in MADE_UP)], of)
    sets, shown, unknown = uses(frames, of)
    of_stage, code, sizes = sections()
    lines, disc, over = [], [], []

    def put(name, made):
        (DISC / name).write_bytes(made)
        disc.append((name, len(made)))
        return len(made)

    put("SOUND.BIN", (OUT / "sound_common.bin").read_bytes())
    lines.append("set       block  code songs  = RAM | tiles VRAM | sound SPU | sprites: frames, packed, wanted by 1 and by 3 players | read at the start")
    for number, met_here in enumerate(sets[:SETS]):
        name = f"{number:02X}"
        tiles_raw = (OUT / f"tiles_{number:02x}.bin").read_bytes()
        tiles = struct.unpack_from("<I", tiles_raw, 4)[0] / 8
        sound = (OUT / f"sound_{number:02x}.bin").read_bytes()
        own_sounds, music = struct.unpack_from("<2I", sound, 4)
        spu = (own_sounds + disc[0][1]) / 1024
        own = code.get(number, 0)
        ram = (of_stage[number] + own + music) / 1024
        put(f"TILES_{name}.BIN", tiles_raw)
        put(f"SOUND_{name}.BIN", sound)
        if number == SETS - 1:    # (the scenes have no route)
            met_here = {key: (0xFFFFFFFF, always) for key, (_, always) in met_here.items()}
        made = blocks_of(met_here, frames, of, all_of, {row: (shown[number].get(row, 0), count) for row, count in common.items()}, spares(met_here, of, all_of, number))
        if any(bytes_of(frames[key]) > BLOCK for _, _, _, keys in made for key in keys):    # (all of it in memory: only what is met)
            made = [block for block in made if not block[2]]
        file = sprite_file(frames, made, data)
        packed = put(f"SPR_{name}.BIN", file) / 1024
        wanted = [max(most_wanted(made, who) for who in some) * BLOCK / 1024 for some in ((1, 2, 4), (7,))]
        for what, value, room in (("RAM", ram, STAGE_ROOM), ("tiles", tiles, TILE_ROOM), ("sound", spu, SOUND_ROOM)):
            if value > room:
                over.append(f"{name}: {what} {value:.0f} KB of {room}")
        notes = ("  tiles over the plan's 200: takes the reserve" if tiles > TILE_PLAN else "") + ("  streams" if packed > SPRITE_ROOM else "")
        lines.append(f"{'stage ' + name if number < SETS - 1 else 'scenes  '}  {of_stage[number] / 1024:5.0f} {own / 1024:5.0f} {music / 1024:5.0f}  "
                     f"= {ram:3.0f} | {tiles:10.0f} | {spu:9.0f} | {struct.unpack_from('<H', file, 4)[0]:15}, {packed:6.0f}, {wanted[0]:4.0f}, {wanted[1]:4.0f}             | "
                     f"{ram + len(tiles_raw) / 1024 + (len(sound) - music) / 1024:6.0f}{notes}")
    for stage, number in DEMOS.items():
        size = put(f"SPR_{number:02X}.BIN", sprite_file(frames, [(0xFFFFFFFF, ANYBODY, 0, sorted(sets[number]))], data)) / 1024
        lines.append(f"demo {stage:02X}: {len(sets[number])} sprites, {size:.0f} KB")
        if size > SPRITE_ROOM:
            over.append(f"the demo in stage {stage:02X}: {size:.0f} KB of sprites")
    songs = (OUT / "sound_13.bin").read_bytes()    # (instead of the scenes' own: OPTIONS > SOUND TEST)
    put("SOUND_13.BIN", songs)
    own_sounds, music = struct.unpack_from("<2I", songs, 4)
    ram, spu = (of_stage[SETS - 1] + music) / 1024, (own_sounds + disc[0][1]) / 1024
    lines.append(f"the scenes with every song: {music / 1024:.0f} KB of songs, {ram:.0f} of RAM, {spu:.0f} of sound")
    over += [f"every song: {what} {value:.0f} KB of {room}" for what, value, room in (("RAM", ram, STAGE_ROOM), ("sound", spu, SOUND_ROOM)) if value > room]
    put("SPR_ALL.BIN", all_file(frames, data))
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
        print("  ", *(f"{address:06X}" for address in sorted(unknown)))
    return bool(over)


if __name__ == "__main__":
    sys.exit(main())
