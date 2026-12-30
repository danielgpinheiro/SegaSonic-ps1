#!/usr/bin/env python3
"""No note may stay on while the console reads: the game waits then and the sound program does not, so what a song that was cut left on would
sound until the end of the load. Each script's sounds on the host (sound_host 'loads'), 1.5 s of waiting at each set: where a song was cut,
the last quarter of a second is silent.
Usage: loads.py [SCRIPT ...]"""
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import compare

SILENT = 40    # of 32767: a held note is 210 and more


def one(name):
    with tempfile.TemporaryDirectory() as folder:
        _, does = compare.wanted(name, Path(folder), False)
        said = subprocess.run([compare.HOST, compare.PACK, Path(folder) / "ps1.ev", "/dev/null", "loads"], input="\n".join(does) + "\n", check=True,
                              capture_output=True, text=True).stdout
    return name, [line.split()[1:] for line in said.splitlines() if line.startswith("load ")]


def main():
    compare.program()
    cut = wrong = 0
    with ThreadPoolExecutor(6) as pool:
        for name, loads in pool.map(one, sys.argv[1:] or sorted(path.stem for path in compare.SCRIPTS.glob("*.ssi"))):
            for of, songs, *levels in loads:
                cut += songs != "0"
                if songs != "0" and int(levels[-1]) > SILENT:
                    wrong += 1
                    print(f"{name}: set {of}, a note stays on: {' '.join(levels)}")
    print(f"{cut} loads that cut a song, {wrong} with a note left on")
    return wrong != 0 or not cut


if __name__ == "__main__":
    sys.exit(main())
