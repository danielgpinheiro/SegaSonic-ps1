#!/usr/bin/env python3
"""The PS1 build's logic on the data as the PS1 has it, in mipsim, against the home version's references, frame by frame:
the game's state (build/ps1test/reference, make test-home) and the video's (the same logic on the assets pack's own data,
kept until the program or the pack changes). Usage: check_logic.py [--frames N] [SCRIPT ...]"""
import argparse
import hashlib
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build
import compare

ROOT = build.ROOT
OUT = build.OUT / "logic"
SCRIPTS = ROOT / "build/ps1test/scripts"
ASSETS = ROOT / "build/bin/segasonic.assets"


def play(program, ram, name, made, frames):
    made.parent.mkdir(parents=True, exist_ok=True)
    done = subprocess.run([build.MIPSIM, "--ram", str(ram), program, ASSETS, SCRIPTS / f"{name}.ssi", made, *([str(frames)] if frames else [])],
                          capture_output=True, text=True)
    return (done.stderr[:1500] or f"ended with {done.returncode}") if done.returncode else ""


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--frames", type=int)
    asked.add_argument("scripts", nargs="*")
    asked = asked.parse_args()
    names = asked.scripts or sorted(path.stem for path in SCRIPTS.glob("*.ssi"))
    build.simulator()
    loader, linked = build.logic(), build.linked_logic()
    of = hashlib.sha256(loader.read_bytes() + ASSETS.read_bytes()).hexdigest()[:12]
    wrong = 0

    def one(name):
        script = hashlib.sha256((SCRIPTS / f"{name}.ssi").read_bytes()).hexdigest()[:8]
        kept = OUT / f"loader-{of}" / f"{name}-{script}-{asked.frames or 'all'}.bin"
        said = ""
        if not kept.exists():
            part = kept.with_suffix(".part")
            said = play(loader, 64, name, part, asked.frames)
            if not said:
                part.rename(kept)
        made = OUT / "linked" / f"{name}.bin"
        said = said or play(linked, 8, name, made, asked.frames)
        if said:
            return False, f"{name}: {said}"
        rows, wanted = compare.rows(made), compare.rows(kept)
        apart = compare.first_apart(name, rows)
        video = next((frame for frame, (a, b) in enumerate(zip(rows, wanted)) if a[6] != b[6]), None)
        costs = sorted(row[4] for row in rows)
        if apart or video is not None or len(rows) != len(wanted) or not rows:
            return False, f"{name}: state {f'apart from frame {apart[0]} ({apart[1]})' if apart else 'the same'}, video " \
                          f"{'the same' if video is None else f'apart from frame {video}'}, {len(rows)} of {len(wanted)} frames"
        return True, f"{name}: {len(rows)} frames the same; cycles median {costs[len(costs) // 2]}, 95 % {costs[len(costs) * 95 // 100]}, " \
                     f"over a frame {sum(cost > 564480 for cost in costs)}, most {costs[-1]}"

    with ThreadPoolExecutor(8) as pool:
        for good, line in pool.map(one, names):
            wrong += not good
            print(line, flush=True)
    print(f"{len(names) - wrong} of {len(names)} scripts the same")
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
