#!/usr/bin/env python3
"""The game left alone, in PCSX-Redux: logos, title, demos, ranking, again and again. Each 5 seconds its memory is read from outside and what the
game does is compared with the PC's program at the same frame. Usage: idle.py [--on duckstation] [--frames 432000] [--kind release] [--port 8147]
432000 are two hours; PCSX-Redux takes as long, DuckStation some minutes. (play.py cannot: the emulator's Lua stops after 65,000 fields.)"""
import argparse
import json
import shutil
import struct
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parent.parent / "test")]
import make
import play
import run
import scripts

SAME = ("cleared", "system", "mode", "scroll", "health", "x", "y")    # (the PC's rows start with them)
MOST = 20000    # frames between two looks
NEAR = 2    # frames: the memory is read while the game writes it


def result(asked, names, ram, frame, looked, apart, seen):
    late, missing, tiles, loaded, _, _, *full = struct.unpack_from("<10I", ram, names["render_counts"] & 0x1FFFFF)
    lost = struct.unpack_from("<4I", ram, next(value for name, value in names.items() if "g_soundTime" in name) & 0x1FFFFF)[2]
    good = frame >= asked.frames and looked * MOST >= asked.frames and {mode for mode, _ in seen} == {2, 3, 4, 5} and not apart and not missing and not tiles and not any(full)
    for frame_of, row, their in apart[:8]:
        print(f"apart at {frame_of}: {row}, the PC's {their}")
    print(f"{'the same as the PC' if good else 'NOT AS IT SHOULD BE'}: {frame} frames, looked at {looked} times, {len(apart)} apart; modes seen {sorted(seen)}; sprites loaded {loaded}, "
          f"late {late}, missing {missing}, tiles missing {tiles}, full {sum(full)}; the sound's timer lost {lost} times")
    return not good


def duckstation(folder, mine, frames, where, counter, theirs):
    """the same in DuckStation, with the console's BIOS and far faster: a look each second of the console's"""
    addresses = [counter, *(at for at, _ in where.values())]
    more = [part for at in addresses for part in ("-watch", f"{at:x}:4")]
    code = run.duckstation("idle", folder / "segasonic.bin", 0, mine, frames * 5 // 4 + 2000, 2, {}, more)    # (loads take fields and no frames)
    watched = []
    for number in range(len(addresses)):
        raw = next(mine.rglob(f"watch_{number}.bin")).read_bytes()
        watched.append([raw[12 + at:16 + at] for at in range(0, len(raw) - 15, 16)])
    looked, apart, seen, last = 0, [], set(), 0
    for frame, *values in zip(*watched):
        frame, = struct.unpack("<I", frame)
        if not last < frame < last + MOST:    # (before the program set it to 0; a load)
            continue
        last = frame
        if frame >= len(theirs) - NEAR:
            break
        row = [struct.unpack_from("<" + letter, raw)[0] for (_, letter), raw in zip(where.values(), values)]
        row[5:] = [value >> 16 for value in row[5:]]
        looked += 1
        seen.add(tuple(row[1:3]))
        near = theirs[max(frame - NEAR, 0):frame + NEAR + 1]
        if [name for at, name in enumerate(SAME) if not near[:, at].min() <= row[at] <= near[:, at].max()]:
            apart.append((frame, row, theirs[frame].tolist()))
    if code:
        print(f"the emulator ended with {code}")
    return next(mine.rglob("ram.bin")).read_bytes(), last, looked, apart, seen


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--frames", type=int, default=432000)
    asked.add_argument("--on", choices=("redux", "duckstation"), default="redux")
    asked.add_argument("--kind", default="release")
    asked.add_argument("--port", type=int, default=8147)
    asked = asked.parse_args()
    folder, mine = make.OUT / asked.kind, run.RUNS / ("idle" if asked.on == "redux" else "idle-duckstation")
    held = make.hold(folder)    # (until this ends)
    shutil.rmtree(mine, ignore_errors=True)
    mine.mkdir(parents=True)
    (mine / "idle.ssi").write_bytes(scripts.binary_of([], asked.frames + 1000))
    subprocess.run([make.ROOT / "build/bin/segasonic_ps1_headless", "--ps1-input", mine / "idle.ssi", "--assets", make.ROOT / "build/bin/segasonic.assets",
                    "--ps1-progress", mine / "rows"], check=True, capture_output=True, stdin=subprocess.DEVNULL)
    theirs = np.fromfile(mine / "rows", np.int32).reshape(-1, 12)[:, :len(SAME)]
    names = make.symbols(folder / "segasonic.elf")
    counter = next(value for name, value in names.items() if "g_drawFrame" in name) & 0x1FFFFF    # (the frame that was drawn last)
    state = struct.unpack_from("<I", (folder / "segasonic.exe").read_bytes(), names["game"] - 0x80010000 + 0x800)[0]
    where = {name: (state + offset & 0x1FFFFF, letter) for (name, (_, letter)), offset in zip(play.NUMBERS.items(), play.offsets(mine)) if name in SAME}
    if asked.on == "duckstation":
        return result(asked, names, *duckstation(folder, mine, asked.frames, where, counter, theirs))
    (mine / "pcsx.json").write_text(json.dumps({"SPU": {"Mute": True}, "emulator": {"Mcd1Inserted": False, "Mcd2Inserted": False}}))
    (mine / "run.lua").write_text("PCSX.settings.spu.Mute = true\nPCSX.settings.emulator.Mcd1Inserted = false\nPCSX.settings.emulator.Mcd2Inserted = false\n"
                                  "for port = 1, 2 do PCSX.settings.pads[port].PadType = 'Keyboard' end\n")
    with open(mine / "log.txt", "w") as log:
        emulator = subprocess.Popen([run.REDUX, "-cli", "-testmode", "-interpreter", "-portable", mine, "-bios", run.EMU / "pcsx-redux-16mb/openbios.bin", "-2mb",
                                     "-webserver", "-webserver-port", str(asked.port), "-iso", (folder / "segasonic.bin").with_suffix(".cue"), "-run", "-stdout",
                                     "-dofile", mine / "run.lua"], cwd=mine, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
    looked, apart, frame, since, seen, said = 0, [], 0, time.time(), set(), 0
    try:
        while frame < asked.frames:
            time.sleep(5)
            if emulator.poll() is not None:
                print(f"the emulator ended with {emulator.returncode}")
                break
            try:
                ram = urllib.request.urlopen(f"http://localhost:{asked.port}/api/v1/cpu/ram/raw", timeout=300).read()
            except OSError:
                if time.time() - since > 1800:
                    print("no answer from the emulator")
                    break
                continue
            now = struct.unpack_from("<I", ram, counter)[0]
            if now > frame + MOST:    # (what was in memory before the program set it to 0)
                now = frame
            if now != frame:
                since = time.time()
            elif time.time() - since > 1800:
                print(f"it stands still at frame {frame}")
                break
            if now < frame:
                print(f"from frame {frame} back to {now}")
                break
            frame = now
            if not 0 < frame < asked.frames + 900:
                continue
            row = [struct.unpack_from("<" + letter, ram, at)[0] for at, letter in where.values()]
            row[5:] = [value >> 16 for value in row[5:]]
            looked += 1
            seen.add(tuple(row[1:3]))
            near = theirs[max(frame - NEAR, 0):frame + NEAR + 1]
            wrong = [name for at, name in enumerate(SAME) if not near[:, at].min() <= row[at] <= near[:, at].max()]
            if wrong:
                apart.append((frame, row, theirs[frame].tolist()))
            if frame // 3000 > said:
                said = frame // 3000
                print(f"{frame} frames, {looked} looks, {len(apart)} apart", flush=True)
        (mine / "ram.bin").write_bytes(ram)
    finally:
        emulator.terminate()
        emulator.wait()
    return result(asked, names, ram, frame, looked, apart, seen)


if __name__ == "__main__":
    sys.exit(main())
