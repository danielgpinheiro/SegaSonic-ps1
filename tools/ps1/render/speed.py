#!/usr/bin/env python3
"""What the renderer's lists take of the PS1's CPU, by stage: the simulator's estimate (tools/ps1/sim), of 564,480 cycles a field.
  speed.py [--frames N] [--profile] [SCRIPT ...]     --profile: the renderer's functions by cycles, all scripts together"""
import argparse
import subprocess
import sys
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/ps1/sim"))
import build

OUT = ROOT / "build/ps1sim/drawing-runs"
FIELD = 564480
USUAL = "ice_1p ice_3p attract menus opening_2p desert_3p trap_2p volcano_1p stage_04 stage_05 stage_06 stage_08 stage_0A stage_0C stage_10 stage_11".split()


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--frames", type=int)
    asked.add_argument("--profile", action="store_true")
    asked.add_argument("scripts", nargs="*")
    asked = asked.parse_args()
    build.simulator()
    program = build.drawing()
    OUT.mkdir(parents=True, exist_ok=True)

    def one(name):
        rows, profile = OUT / f"{name}.bin", OUT / f"{name}.profile"
        done = subprocess.run([build.MIPSIM, "--ram", "64", *(["--profile", profile] if asked.profile else []), program, ROOT / "build/bin/segasonic.assets",
                               ROOT / f"build/ps1test/scripts/{name}.ssi", rows, str(asked.frames or 1000000), ROOT / "build/ps1pack"], capture_output=True, text=True)
        if done.returncode:
            sys.exit(f"{name}: ended with {done.returncode}: {done.stderr[-500:]}")
        made = np.fromfile(rows, np.uint32).reshape(-1, 7)
        return name, made[:, 6], made[:, 4], profile.read_text().splitlines() if asked.profile else []

    functions, frames = Counter(), 0
    with ThreadPoolExecutor(10) as pool:
        for name, draw, both, profile in pool.map(one, asked.scripts or USUAL):
            seen = draw[draw > 0]
            print(f"{name:20} a list, % of a field: median {np.median(seen) * 100 / FIELD:5.1f}, 95 % {np.percentile(seen, 95) * 100 / FIELD:5.1f}, most {seen.max() * 100 / FIELD:6.1f}; "
                  f"with the logic: median {np.median(both) * 100 / FIELD:5.1f}, 95 % {np.percentile(both, 95) * 100 / FIELD:5.1f}; over a field {np.mean(both > FIELD) * 100:4.1f} % of the frames")
            frames += len(seen)
            for line in profile[1:]:
                cycles, _, _, function = line.split()
                functions[function] += int(cycles)
    for function, cycles in functions.most_common(25):
        print(f"  {cycles / frames:9.0f} cycles a frame  {function}")


if __name__ == "__main__":
    main()
