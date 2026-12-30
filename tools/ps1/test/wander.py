#!/usr/bin/env python3
"""Random play from many places of the whole stage plays, on the host, to find what the sets lack: tiles, sprites and sounds that no
script has met. Nothing is drawn or compared: only what is asked for is kept.
Usage: wander.py [--ways N] [--frames N] [--apart N] [--seed N] [--jobs N] [--write] [PLAY ...]
  PLAY: names of tests/ps1/through (every one, and each one player's with the other characters, by default)
  each --apart frames of a play so many ways to go on, each so many frames long, are played by a process of their own
  --write adds the tiles to tools/ps1/pack/also.txt, the sprites no set has to uses.txt and the sounds to tools/ps1/pack/asked.txt (then: make ps1-data)"""
import argparse
import random
import struct
import subprocess
import sys
import tempfile
import time
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scripts
from play_through import ASSETS, DIRECTIONS, ROOT, STEP, TOOL, rows

PACK, DATA = ROOT / "tools/ps1/pack", ROOT / "build/ps1pack"


def moves_of(generator, players, count):
    """careless play: long runs one way, idling, and sometimes a jump at every step"""
    made, now, left, jumpy = [], [(0, 0)] * players, [0] * players, [0.3] * players
    for _ in range(count):
        for player in range(players):
            if left[player] == 0:
                way, speed = generator.choice(DIRECTIONS), generator.choice((0, 6, 14, 24, 36, 36))
                now[player], left[player] = (round(way[0] * speed), round(way[1] * speed)), generator.choice((1, 1, 2, 4, 8))
                jumpy[player] = generator.choice((0, 0.3, 1))
            left[player] -= 1
        made.append(tuple((*now[player], generator.random() < jumpy[player]) for player in range(players)))
    return made


def one(job):
    """(tiles {(set, number)}, sprites {(set, number): (where on the route, who always played)}, sounds {(set, group, number)}, ways that
    ended early)"""
    name, whole, players, at, ways, frames, seed = job
    generator, tiles, sprites, asked, ended = random.Random(f"{name} {at} {seed}"), set(), {}, set(), 0
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "way"
        path.write_bytes(whole)
        for way in range(ways):
            body = rows(moves_of(generator, players, frames // STEP), players)
            path.with_suffix(f".{way}").write_bytes(struct.pack("<4sII", b"SSI1", frames // STEP * STEP, len(body) // scripts.RUN.size) + body)
        subprocess.run([TOOL, "--ps1-input", path, "--assets", ASSETS, "--sound-events", "/dev/null", "--ps1-render-census", DATA, "--ps1-branch", str(at), path, str(ways)],
                       capture_output=True, stdin=subprocess.DEVNULL)
        for way in range(ways):
            lacks, events = path.with_suffix(f".{way}.missing"), path.with_suffix(f".{way}.ev")
            if not lacks.exists():
                ended += 1
                kept = ROOT / "build/ps1test" / f"wander-{name}-{at}-{seed}-{way}.ssi"
                kept.write_bytes(path.with_suffix(f".{way}").read_bytes())
                continue
            lacks = [line.split() for line in lacks.read_text().splitlines()]
            tiles |= {(where, number) for where, what, number in lacks if what == "tile"}
            lacks = {(where, number) for where, what, number in lacks if what == "sprite"}
            for where, number, bins, always in map(str.split, path.with_suffix(f".{way}.uses").read_text().splitlines()) if lacks else ():
                if (where, number) in lacks:
                    before = sprites.get((where, number), (0, 7))
                    sprites[where, number] = before[0] | int(bins, 16), before[1] & int(always)
            now = None
            for line in events.read_bytes().splitlines():
                if b" request " in line or b" set " in line:
                    what, *values = line.split()[3:]
                    if what == b"set":
                        now = int(values[0], 16)
                    elif what == b"request" and now is not None:
                        asked.add((now, int(values[0], 16) & 0x7F, int(values[1], 16)))
    return tiles, sprites, asked, ended


def plays(names):
    for name, (events, frames) in scripts.scripts().items():
        if name.startswith("through_") and (not names or name[8:] in names or name in names):
            yield name[8:], int(name[8:].split("-")[0][-2]), events, frames


def listed(path):
    lines = path.read_text().splitlines() if path.exists() else []
    return [line for line in lines if line.startswith("#")], {line for line in lines if not line.startswith("#")}


def main():
    asked = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    asked.add_argument("--ways", type=int, default=12)
    asked.add_argument("--frames", type=int, default=720)
    asked.add_argument("--apart", type=int, default=480)
    asked.add_argument("--seed", type=int, default=1)
    asked.add_argument("--jobs", type=int, default=6)
    asked.add_argument("--write", action="store_true")
    asked.add_argument("plays", nargs="*")
    asked = asked.parse_args()
    jobs, since = [], time.time()
    for name, players, events, frames in plays(asked.plays):
        whole, first = scripts.binary_of(events, frames), 2220 if name.startswith("stage_") else 1620
        jobs += [(name, whole, players, at, asked.ways, asked.frames, asked.seed) for at in range(first, frames - 600, asked.apart)]
    random.Random(asked.seed).shuffle(jobs)
    places, sprites, sounds, ended = Counter(), {}, defaultdict(set), 0
    with ThreadPoolExecutor(asked.jobs) as pool:
        for tiles, some, heard, early in pool.map(one, jobs):
            places.update({("tile", *key) for key in tiles} | {("sprite", *key) for key in some})
            ended += early
            for key, (bins, always) in some.items():
                before = sprites.get(key, (0, 7))
                sprites[key] = before[0] | bins, before[1] & always
            for where, *sound in heard:
                sounds[where].add(tuple(sound))
    head, tiles = listed(PACK / "also.txt")
    lacking = {f"{where} tile {number}" for what, where, number in places if what == "tile"}
    for where in sorted({key[1] for key in places}):
        some = {what: [count for key, count in places.items() if key[:2] == (what, where)] for what in ("tile", "sprite")}
        print(f"set {where}: " + "; ".join(f"{len(found)} {what}s not in it, the most met in {max(found)} places" for what, found in some.items() if found))
    sound_head, known = listed(PACK / "asked.txt")
    sounds = {f"{where:02X} {group:02X} {number:02X}" for where, all_of_it in sounds.items() for group, number in all_of_it}
    print(f"{len(jobs)} places, {len(jobs) * asked.ways} ways, {ended} ended early, {time.time() - since:.0f} s; {len(lacking - tiles)} tiles new, "
          f"{len(sounds - known)} sounds asked for that are not in asked.txt")
    if asked.write:
        (PACK / "also.txt").write_text("\n".join(head + sorted(tiles | lacking)) + "\n")
        use_head, uses = listed(PACK / "uses.txt")
        uses = {tuple(line.split()[:2]): line.split()[2:] for line in uses}
        for key, (bins, always) in sprites.items():
            before = uses.get(key, ("0", "7"))
            uses[key] = f"{int(before[0], 16) | bins:X}", str(int(before[1]) & always)
        (PACK / "uses.txt").write_text("\n".join(use_head + [" ".join((*key, *value)) for key, value in sorted(uses.items())]) + "\n")
        (PACK / "asked.txt").write_text("\n".join((sound_head or [
            "# The sounds random play asks for in each set (tools/ps1/test/wander.py --write adds to it; sounds.py reads it): the set, the",
            "# group and the number of the request, hexadecimal."]) + sorted(known | sounds)) + "\n")
    return ended != 0


if __name__ == "__main__":
    sys.exit(main())
