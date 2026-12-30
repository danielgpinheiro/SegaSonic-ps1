#!/usr/bin/env python3
"""Each line of SOUND TEST alone for five minutes, on the PC's sound program and on the PS1's layer with the set the console reads for it
(sound_13.bin): the events must be the same, no sample or patch may be missing, and at the end the PS1 must sound if the PC's program
still plays (the song came round) and be silent if it ended.
Usage: songs.py [SECONDS]"""
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

import compare

CLOCK, FIELD = 16107950, 16107950 // 60
PLAYS = ("sampled_pitch", "synth_note_on", "sampled_load")


def program():
    here, made = Path(__file__).parent, compare.HOST.parent / "song_alone"
    root, libraries = compare.ROOT, [compare.ROOT / f"build/cmake/libsonic_{name}.a" for name in ("game", "data")]
    source = here / "song_alone.c"
    if not made.exists() or made.stat().st_mtime < max(path.stat().st_mtime for path in (source, *libraries)):
        subprocess.run(["cc", "-O2", "-Wall", "-Wextra", *(f"-I{root / folder}" for folder in ("runtime/include", "src", "src/sound")), source, *libraries, "-lpthread",
                        "-o", made], check=True)
    return made


def one(asked):
    group, number, seconds, made = asked
    log = subprocess.run([made, compare.BUILD / "segasonic.assets", f"{group | 0x80:X}", f"{number:X}", str(seconds)], check=True, capture_output=True, text=True).stdout
    events = [line.split(" ", 1) for line in log.splitlines()]
    wanted = [event for _, event in events]
    notes = [int(at) for at, event in events if event.split()[0] in PLAYS]
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        does = f"0 s 13\n{60 * FIELD - FIELD} r {group | 0x80:X} {number:X}\n{seconds * CLOCK} e\n"
        said = subprocess.run([compare.HOST, compare.PACK, folder / "ps1.ev", folder / "ps1.pcm"], input=does, check=True, capture_output=True, text=True).stdout
        mine = (folder / "ps1.ev").read_text().splitlines()
        sound = np.abs(np.memmap(folder / "ps1.pcm", np.int32, "r").reshape(-1, 2)[-20 * compare.RATE:]).max()
    # (the last events of the time may be on one side only)
    common = min(len(wanted), len(mine))
    same = wanted[:common] == mine[:common] and max(len(wanted), len(mine)) - common < 60 and common > 0
    last = max(notes, default=0) / CLOCK
    plays = last > seconds - 10
    missing = int(said.split(" missing")[0].split()[-1])
    good = same and not missing and (sound > 200 if plays else sound < 50)
    how = "comes round" if plays else f"ends at {last:.0f} s"
    apart = "" if same else f" APART at {next((i for i in range(common) if wanted[i] != mine[i]), common)} ({len(wanted)}, {len(mine)})"
    return good, f"{group:X} {number:02X}: {common} events{apart}, {len(notes)} notes, {how}, the PS1's last 20 s at most {sound}, {missing} missing{'' if good else '   WRONG'}"


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 300
    compare.program()
    made = program()
    with ThreadPoolExecutor(5) as pool:
        results = list(pool.map(one, [(1, number, seconds, made) for number in range(10)]))
    for _, line in results:
        print(line)
    good = sum(result[0] for result in results)
    print(f"{good} of {len(results)} songs right")
    return int(good != len(results))


if __name__ == "__main__":
    sys.exit(main())
