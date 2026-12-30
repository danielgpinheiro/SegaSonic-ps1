#!/usr/bin/env python3
"""The table of Gate 8: for every stage the console's time a frame and its memory, over all the plays kept by
  run.py --on ON --kind KIND --paced --keep SCRIPT…
which leave the emulator's memory in build/ps1/run. The host's program says which stage and which mode each frame is of.
Usage: stage_table.py [--on duckstation] [--kind test] [--scripts]
Lines are the CPU's, 263 a field; "loads" are the frames of a field or more where the game is not played (a stage's start, a scene's)."""
import argparse
import re
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "test")]
import disc
import make
import run
import scripts

ROOT = make.ROOT
NOT_PLAYED = {0, 1, 2, 4, 7, 8, 14, 15, 23, 24, 27, 29, 30, 32, 33}    # game_mode: starts, map, clear, results, choosers, ending


def progress(name):
    """the host's rows, one a frame: stages cleared, system mode, game mode…"""
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "rows"
        subprocess.run([ROOT / "build/bin/segasonic_ps1_headless", "--ps1-input", disc.SCRIPTS / f"{name}.ssi", "--assets", ROOT / "build/bin/segasonic.assets",
                        "--ps1-progress", out], check=True, capture_output=True, stdin=subprocess.DEVNULL)
        return np.fromfile(out, np.int32).reshape(-1, 12)


def console(folder, at):
    """(the CPU's lines of each frame, free of the two stacks, sprites late, missing, how many frames a kept number is the worst of)"""
    ram = (folder / "ram.bin").read_bytes()
    head = struct.unpack_from(f"<{run.HEAD}I", ram, at)
    frames, wanted, stack, fiber = head[2:6]
    each = 1
    while (wanted - 1) // each >= 16384:
        each *= 2
    lines = np.frombuffer(ram, np.uint8, (frames + each - 1) // each, at + 4 * run.HEAD + 8192)
    return np.repeat(lines, each)[:frames], stack, fiber, head[14], head[15], each


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--on", default="duckstation")
    asked.add_argument("--kind", default="test")
    asked.add_argument("--scripts", action="store_true", help="a row for each play too")
    asked = asked.parse_args()
    at = make.symbols(make.OUT / asked.kind / "segasonic.elf")["ps1_test"] & 0x1FFFFFFF
    start = f"{asked.on}-{asked.kind}-"
    plays = {path.parent.name[len(start):]: path.parent for path in run.RUNS.glob(f"{start}*/ram.bin")}
    plays = {name: path for name, path in plays.items() if (disc.SCRIPTS / f"{name}.ssi").exists()}
    if not plays:
        sys.exit(f"no kept runs of {start}*")
    with ThreadPoolExecutor(4) as pool:
        rows = dict(zip(plays, pool.map(progress, plays)))
    stages, stacks = {}, []
    for name, folder in sorted(plays.items()):
        lines, stack, fiber, late, missing, each = console(folder, at)
        of = rows[name][:len(lines)]
        lines = lines[:len(of)]
        stacks.append((stack, fiber))
        # (a stage's play begins where the game says so; the frame of a mode's change does the load)
        for cleared in np.unique(of[:, 0]):
            if not 0 <= cleared < len(scripts.STAGE_ORDER):
                continue
            played = (of[:, 0] == cleared) & (of[:, 1] == 6) & ~np.isin(of[:, 2], list(NOT_PLAYED))
            if played.sum() < 600:    # (only its start: another play has the whole of it)
                continue
            mine = lines[played]
            entry = (name, mine, int((lines[(of[:, 0] == cleared) & ~played] == 255).sum()), late, missing,
                     np.unique(np.flatnonzero(played)[mine == 255] // each) * each)    # (a long play keeps the worst of 4: counted once)
            stages.setdefault(scripts.STAGE_ORDER[cleared], []).append(entry)
    memory = {}
    for line in (ROOT / "build/ps1pack/sizes.txt").read_text().splitlines():
        if found := re.match(r"stage (\w\w) .*?=\s*(\d+) \|\s*(\d+) \|\s*(\d+) \|", line):
            memory[int(found[1], 16)] = tuple(map(int, found.groups()[1:]))
    print("| Stage | Plays | Frames played | Median | 95 % | 99 % | Worst within a field | Over a field while played | RAM KB | VRAM tiles KB | SPU KB |")
    print("|---|---|---|---|---|---|---|---|---|---|---|")
    for stage in scripts.STAGE_ORDER:
        if stage not in stages:
            print(f"| {stage:02X} | none |")
            continue
        every = np.concatenate([one[1] for one in stages[stage]])
        within = every[every < 255]
        print(f"| {stage:02X} | {len(stages[stage])} | {len(every)} | {np.median(every):.0f} | {np.percentile(every, 95):.0f} | {np.percentile(every, 99):.0f} | {within.max()} | "
              f"{sum(len(one[5]) for one in stages[stage])} | " + " | ".join(map(str, memory.get(stage, ("?",) * 3))) + " |")
    print(f"\n{len(plays)} plays; the least free of the stacks: {min(one[0] for one in stacks)} and {min(one[1] for one in stacks)} bytes")
    if asked.scripts:
        for stage, all_of in stages.items():
            for name, mine, loads, late, missing, slow in all_of:
                print(f"{stage:02X} {name}: median {np.median(mine):.0f}, over a field {len(slow)} {list(map(int, slow[:12]))}, loads {loads}, late {late}, missing {missing}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
