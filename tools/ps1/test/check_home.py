#!/usr/bin/env python3
"""Plays the home version's scripts on the PS1 configuration and compares every frame with upstream's console build.

Usage: python3 tools/ps1/test/check_home.py [NAME ...] [--jobs N] [--save]
  (none)   the PS1 configuration with the binary input files, against tests/ps1/home_reference.txt
  --save   writes the reference: upstream's console build with the text scripts. Never from the PS1 configuration.

The reference has a line a script: frames, then SHA-256 of the full state's, the picture's, the sound's and the compact
state's numbers, one a frame. The lists stay in build/ps1test/{reference,now}: with them a difference is told by its
first frame. The compact list is what the console is compared with."""
import argparse
import hashlib
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scripts

ROOT = scripts.ROOT
BIN = ROOT / "build" / "bin"
WORK = ROOT / "build" / "ps1test"
REFERENCE = ROOT / "tests" / "ps1" / "home_reference.txt"
KINDS = {"state": "--state-hashes", "picture": "--video-hashes", "sound": "--sound-hashes", "compact": "--ps1-hashes"}


def play(name, save, folder, bin_folder=BIN):
    lists = {kind: folder / f"{name}.{kind}" for kind in KINDS}
    for path in lists.values():
        path.unlink(missing_ok=True)
    made = WORK / "scripts" / name
    if save:
        command = [BIN / "segasonic_home_headless", "--script", f"{made}.txt", "--actions", f"{made}.actions"]
    else:
        command = [bin_folder / "segasonic_ps1_headless", "--ps1-input", f"{made}.ssi",
                   "--assets", BIN / "segasonic.assets"]
    for kind, option in KINDS.items():
        command += [option, lists[kind]]
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if result.returncode:
        return f"ended with {result.returncode}: {result.stderr.strip()[-200:]}"
    data = {kind: path.read_bytes() for kind, path in lists.items()}
    return [str(data["compact"].count(b"\n"))] + [hashlib.sha256(data[kind]).hexdigest() for kind in KINDS]


def first_apart(name, kind):
    before, now = ((WORK / folder / f"{name}.{kind}") for folder in ("reference", "now"))
    if not before.exists():
        return kind
    rows = list(zip(before.read_bytes().splitlines(), now.read_bytes().splitlines()))
    frame = next((n for n, (a, b) in enumerate(rows) if a != b), len(rows))
    parts = ""
    if kind == "compact" and frame < len(rows):
        a, b = (row.split()[1:] for row in rows[frame])
        parts = " (" + ", ".join(part for part, x, y in zip(("objects", "players", "rest"), a, b) if x != y) + ")"
    return f"{kind} from frame {frame}{parts}"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("names", nargs="*")
    parser.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    parser.add_argument("--save", action="store_true")
    options = parser.parse_args()
    start = time.time()
    made = scripts.write_all(WORK / "scripts")
    names = options.names or list(made)
    unknown = [name for name in names if name not in made]
    if unknown:
        parser.error(f"no script {', '.join(unknown)}")
    folder = WORK / ("reference" if options.save else "now")
    folder.mkdir(parents=True, exist_ok=True)
    reference = {}
    if REFERENCE.exists():
        reference = {row.split()[0]: row.split()[1:] for row in REFERENCE.read_text().splitlines() if row and row[0] != "#"}
    order = sorted(names, key=lambda name: -made[name])
    with ThreadPoolExecutor(options.jobs) as pool:
        found = dict(zip(order, pool.map(lambda name: play(name, options.save, folder), order)))
    bad = 0
    for name in names:
        now = found[name]
        if isinstance(now, str):
            bad += 1
            print(f"{name}: {now}")
        elif options.save:
            reference[name] = now
        elif name not in reference:
            bad += 1
            print(f"{name}: not in the reference")
        elif now != reference[name]:
            bad += 1
            apart = [first_apart(name, kind) for kind, a, b in zip(KINDS, now[1:], reference[name][1:]) if a != b]
            print(f"{name}: {'; '.join(apart)}; {now[0]} of {reference[name][0]} frames")
    if options.save and not bad:
        REFERENCE.write_text("# script frames state picture sound compact: tools/ps1/test/check_home.py --save, from "
                             "upstream's console build\n" + "".join(f"{name} {' '.join(reference[name])}\n"
                                                                    for name in made if name in reference))
    frames = sum(int(now[0]) for now in found.values() if not isinstance(now, str))
    print(f"{len(names) - bad} of {len(names)} scripts {'written' if options.save else 'identical'}, {frames} frames, "
          f"{time.time() - start:.0f} s")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
