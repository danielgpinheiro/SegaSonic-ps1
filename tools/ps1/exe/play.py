#!/usr/bin/env python3
"""Plays the release program in DuckStation (no window, no sound, the SCPH-101's BIOS) with a scripted controller, through ports/ps1/platform/pads.cpp,
and says what the game did. Usage: play.py [--pad digital|analog|mouse] [--every N] [--frames N] [--keep] FRAME:BUTTON[:FRAMES[:VALUE]] ...
  a frame is a field from the power on; the menu is there from about 1500 on
  BUTTON  digital: Up Down Left Right Cross Circle Square Start ...; analog also LLeft LRight LUp LDown with a VALUE from 0 to 1;
          mouse: Left Right (its buttons), PointerX with a VALUE from 0 to 1, given again in each of the FRAMES
  --every N  keeps a picture each N fields in build/ps1/run/play (the game's: they stay there)
A line each second: the stage, the modes, how far it is, and player 1's vitality, place and speed."""
import argparse
import shutil
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import disc
import make
import run

ROOT = make.ROOT
KINDS = {"digital": "DigitalController", "analog": "AnalogController", "mouse": "PlayStationMouse"}


def inputs(given, kind):
    """DuckStation's, FRAME:PAD:BUTTON:VALUE, by frame"""
    made = []
    for one in given:
        frame, button, *rest = one.split(":")
        frame, many, value = int(frame), int(rest[0]) if rest else 4, rest[1] if len(rest) > 1 else "1"
        if button.startswith("Pointer"):
            made += [(frame + at, f"1:{button}:{value}") for at in range(many)]
        else:
            made += [(frame, f"1:{button}:{value}"), (frame + many, f"1:{button}:0")]
    return [f"{frame}:{what}" for frame, what in sorted(made, key=lambda one: one[0])]


NUMBERS = {"cleared": ("cleared_stages", "H"), "system": ("system_mode", "B"), "mode": ("game_mode", "B"), "scroll": ("scroll_position", "H"),
           "health": ("objects[127].health", "b"), "x": ("objects[127].x", "i"), "y": ("objects[127].y", "i"), "vx": ("objects[127].speed_x", "i"),
           "vy": ("objects[127].speed_y", "i"), "roll": ("trackballs[0]", "I")}


def offsets(folder):
    """{name: (its address, struct's letter)}, asked of the compiler"""
    source, made = folder / "offsets.c", folder / "offsets.s"
    source.write_text('#include "game.h"\n#include <stddef.h>\nconst unsigned at[] = {' + ", ".join(f"offsetof(struct game, {name})" for name, _ in NUMBERS.values()) + "};\n")
    make.build.run([make.build.PREFIX + "gcc", *make.build.FLAGS, "-DSEGASONIC_VIDEO_PACKED", *(f"-I{ROOT / path}" for path in make.build.INCLUDES), "-S", source, "-o", made])
    return [int(line.split()[1], 0) for line in made.read_text().splitlines() if line.split()[:1] == [".word"]]


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--pad", choices=KINDS, default="digital")
    asked.add_argument("--frames", type=int, default=0)
    asked.add_argument("--every", type=int, default=0)
    asked.add_argument("--kind", default="release")
    asked.add_argument("events", nargs="*")
    asked = asked.parse_args()
    folder = make.OUT / asked.kind
    mine = run.RUNS / "play"
    shutil.rmtree(mine, ignore_errors=True)
    mine.mkdir(parents=True)
    given = inputs(asked.events, asked.pad)
    frames = asked.frames or max([int(one.split(":")[0]) for one in given], default=1500) + 300
    settings = {"Pad1/Type": KINDS[asked.pad], "Pad1/ForceAnalogOnReset": "true", "Pad1/AnalogDeadzone": "0"}
    more = [part for one in given for part in ("-input", one)]
    if asked.every:
        more += ["-dumpinterval", str(asked.every)]
    at = make.symbols(folder / "segasonic.elf")["game"] - 0x80010000 + 0x800
    state = struct.unpack_from("<I", (folder / "segasonic.exe").read_bytes(), at)[0]
    where = [state + offset for offset in offsets(mine)]
    for address in where:
        more += ["-watch", f"{address & 0x1FFFFF:x}:4"]
    code = run.duckstation("play", folder / "segasonic.bin", 0, mine, frames, 2, settings, more)
    print(f"ended with {code}, {frames} fields; {len(list(mine.rglob('frame_*.png')))} pictures in {mine}")
    seen = []
    for number, (_, letter) in enumerate(NUMBERS.values()):
        path = next(mine.rglob(f"watch_{number}.bin"), None)
        raw = path.read_bytes() if path else b""
        seen.append([(struct.unpack_from("<I", raw, 8 + at)[0], struct.unpack_from("<" + letter, raw, 12 + at)[0]) for at in range(0, len(raw), 16)])
    for row in zip(*seen):
        values = {name: value for name, (_, value) in zip(NUMBERS, row)}
        for name in ("x", "y", "vx", "vy"):
            values[name] = round(values[name] / 65536, 2)
        print(f"{row[0][0]:6d}  " + "  ".join(f"{name} {value}" for name, value in values.items()))
    print(run.said(mine))
    return code != 0


if __name__ == "__main__":
    sys.exit(main())
