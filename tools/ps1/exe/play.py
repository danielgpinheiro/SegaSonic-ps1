#!/usr/bin/env python3
"""Plays the release program in DuckStation (no window, no sound, the SCPH-101's BIOS), or with --on redux in PCSX-Redux (digital pad only), with a scripted controller, through ports/ps1/platform/pads.cpp,
and says what the game did. Usage: play.py [--on redux] [--pad digital|analog|mouse] [--every N] [--frames N] [--card FILE] FRAME:BUTTON[:FRAMES[:VALUE]] ...
  a frame is a field from the power on; the menu is there from about 1500 on
  BUTTON  digital: Up Down Left Right Cross Circle Square Start ...; analog also LLeft LRight LUp LDown with a VALUE from 0 to 1 (of 127), Analog;
          mouse: Left Right (its buttons), Pointer (sideways) with a VALUE from 0 to 1, given again in each of the FRAMES
  --pads N      so many digital pads, the second in port 2, or with 3 all in a multitap in port 1 (DuckStation); a button of the second or third one
                is written BUTTON@2, BUTTON@3
  --card FILE  a memory card's image in slot 1, which the game may write to
  --moved FIELD ... --  the card is pulled out, put in again... at these (PCSX-Redux)
  --unplugged FIELD ... --  the same for the controller (PCSX-Redux)
  --every N  keeps a picture each N fields in build/ps1/run/play (the game's: they stay there)
A line each second: the stage, the modes, how far it is, and player 1's vitality, place and speed."""
import argparse
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1] / "render")]
import make
import render
import run

ROOT = make.ROOT
KINDS = {"digital": "DigitalController", "analog": "AnalogController", "mouse": "PlayStationMouse"}


def inputs(given, kind, pads=1):
    """DuckStation's, FRAME:PAD:BUTTON:VALUE, by frame"""
    made = []
    for one in given:
        frame, button, *rest = one.split(":")
        frame, many, value = int(frame), int(rest[0]) if rest else 4, rest[1] if len(rest) > 1 else "1"
        button, _, number = button.partition("@")
        pad = {"": 1, "1": 1, "2": 3 if pads == 3 else 2, "3": 4}[number]    # (DuckStation's order: 1A, 2A, 1B, 1C...)
        if button.startswith("Pointer"):
            made += [(frame + at, f"{pad}:{button}:{value}") for at in range(many)]
        else:
            made += [(frame, f"{pad}:{button}:{value}"), (frame + many, f"{pad}:{button}:0")]
    return [f"{frame}:{what}" for frame, what in sorted(made, key=lambda one: one[0])]


NUMBERS = {"cleared": ("cleared_stages", "H"), "system": ("system_mode", "B"), "mode": ("game_mode", "B"), "scroll": ("scroll_position", "H"),
           "health": ("objects[127].health", "b"), "x": ("objects[127].x", "i"), "y": ("objects[127].y", "i"), "vx": ("objects[127].speed_x", "i"),
           "vy": ("objects[127].speed_y", "i"), "roll": ("trackballs[0]", "I"),
           "health2": ("objects[126].health", "b"), "x2": ("objects[126].x", "i"), "health3": ("objects[125].health", "b"), "x3": ("objects[125].x", "i")}


def offsets(folder):
    """{name: (its address, struct's letter)}, asked of the compiler"""
    source, made = folder / "offsets.c", folder / "offsets.s"
    source.write_text('#include "game.h"\n#include <stddef.h>\nconst unsigned at[] = {' + ", ".join(f"offsetof(struct game, {name})" for name, _ in NUMBERS.values()) + "};\n")
    make.build.run([make.build.PREFIX + "gcc", *make.build.FLAGS, "-DSEGASONIC_VIDEO_PACKED", *(f"-I{ROOT / path}" for path in make.build.INCLUDES), "-S", source, "-o", made])
    return [int(line.split()[1], 0) for line in made.read_text().splitlines() if line.split()[:1] == [".word"]]


BITS = {name: bit for bit, name in enumerate("Select L3 R3 Start Up Right Down Left L2 R2 L1 R1 Triangle Circle Cross Square".split())}
LUA = run.FIELDS + """local ffi = require('ffi')
PCSX.settings.spu.Mute = true
PCSX.settings.emulator.Scaler = 10000    -- (percent: as quick as this computer can)
PCSX.settings.emulator.Mcd1Inserted = %s
PCSX.settings.emulator.Mcd2Inserted = false
for port = 1, 2 do PCSX.settings.pads[port].PadType = 'Keyboard' end    -- (a keyboard, which it has none of: else it plays with the Mac's own gamepad)
local ram = ffi.cast('uint8_t*', PCSX.getMemPtr())
local events, places, next_one, field = {%s}, {%s}, 1, 0
local seen = io.open('watch.bin', 'wb')
eachField(function()
  field = field + 1
  for _, at in ipairs({%s}) do if at == field then PCSX.settings.emulator.Mcd1Inserted = not PCSX.settings.emulator.Mcd1Inserted end end
  for _, at in ipairs({%s}) do if at == field then PCSX.settings.pads[1].Connected = not PCSX.settings.pads[1].Connected end end
  while events[next_one] and events[next_one][1] <= field do
    local pad = PCSX.SIO0.slots[1].pads[1]
    if events[next_one][3] then pad.setOverride(events[next_one][2]) else pad.clearOverride(events[next_one][2]) end
    next_one = next_one + 1
  end
  if field %% 60 == 0 then
    seen:write(ffi.string(ffi.new('uint32_t[1]', field), 4))
    for _, place in ipairs(places) do seen:write(ffi.string(ram + place, 4)) end
  end
  if %d > 0 and field %% %d == 0 then
    local shot = PCSX.GPU.takeScreenShot()
    local file = io.open(string.format('frame_%%06d_%%d_%%d_%%d.raw', field, shot.width, shot.height, tonumber(shot.bpp)), 'wb')
    file:write(tostring(shot.data))
    file:close()
  end
  if field == %d then
    local file = io.open('io.bin', 'wb')
    file:write(ffi.string(ffi.cast('uint8_t*', PCSX.getScratchPtr()), 0x2000))
    file:close()
    file = io.open('ram.bin', 'wb')
    file:write(ffi.string(ram, 0x200000))
    file:close()
    seen:close()
    PCSX.quit(0)
  end
end)
"""


def redux(folder, image, given, where, frames, every, card, moved, unplugged):
    """[[(field, 4 bytes)] by address]"""
    (folder / "pcsx.json").write_text(json.dumps({"SPU": {"Mute": True}, "emulator": {"Mcd1Inserted": bool(card), "Mcd2Inserted": False}}))
    if card:
        shutil.copyfile(card, folder / "memcard1.mcd")    # (the portable instance's own)
    events = [(int(at), BITS[button], value != "0") for at, _, button, value in (one.split(":") for one in given)]
    (folder / "run.lua").write_text(LUA % (str(bool(card)).lower(), ", ".join(f"{{{at}, {bit}, {str(down).lower()}}}" for at, bit, down in events),
                                           ", ".join(str(address & 0x1FFFFF) for address in where), ", ".join(map(str, moved)), ", ".join(map(str, unplugged)), every, every or 1, frames))
    with open(folder / "log.txt", "w") as log:
        code = run.watched([run.REDUX, "-cli", "-testmode", "-interpreter", "-portable", folder, "-bios", run.EMU / "pcsx-redux-16mb/openbios.bin", "-2mb", "-no-webserver",
                            "-iso", image.with_suffix(".cue"), "-run", "-stdout", "-dofile", folder / "run.lua"], cwd=folder, stdin=subprocess.DEVNULL, stdout=log,
                           stderr=subprocess.STDOUT)
    if card:
        shutil.copyfile(folder / "memcard1.mcd", card)
    raw, size = (folder / "watch.bin").read_bytes(), 4 + 4 * len(where)
    rows = [raw[at:at + size] for at in range(0, len(raw) - size + 1, size)]
    for path in folder.glob("frame_*.raw"):
        _, field, w, h, bpp = path.stem.split("_")
        data, w, h = path.read_bytes(), int(w), int(h)
        if len(data) == w * h * 2:
            pixels = np.frombuffer(data, "<u2").reshape(h, w)
            render.png(folder / f"frame_{field}.png", np.stack([(pixels >> shift & 31) << 3 for shift in (0, 5, 10)], 2).astype(np.uint8))
        path.unlink()
    return code, [[(struct.unpack_from("<I", row)[0], row[4 + 4 * n:8 + 4 * n]) for row in rows] for n in range(len(where))]


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--pad", choices=KINDS, default="digital")
    asked.add_argument("--on", choices=("duckstation", "redux"), default="duckstation")
    asked.add_argument("--frames", type=int, default=0)
    asked.add_argument("--every", type=int, default=0)
    asked.add_argument("--name", default="", help="of the run's folder, for several at once")
    asked.add_argument("--kind", default="release")
    asked.add_argument("--card", type=Path)
    asked.add_argument("--pads", type=int, choices=(1, 2, 3), default=1)
    asked.add_argument("--moved", type=int, nargs="*", default=[])
    asked.add_argument("--unplugged", type=int, nargs="*", default=[])
    asked.add_argument("events", nargs="*")
    asked = asked.parse_args()
    folder = make.OUT / asked.kind
    held = make.hold(folder)    # (until this ends)
    mine = run.RUNS / ("play" if asked.on == "duckstation" else "play-redux" + asked.name)
    shutil.rmtree(mine, ignore_errors=True)
    mine.mkdir(parents=True)
    given = inputs(asked.events, asked.pad, asked.pads)
    frames = asked.frames or max([int(one.split(":")[0]) for one in given], default=1500) + 300
    settings = {"Pad1/Type": KINDS[asked.pad], "Pad1/ForceAnalogOnReset": "false", "Pad1/AnalogDPadInDigitalMode": "false",
                "Pad1/AnalogDeadzone": "0", "Pad1/AnalogSensitivity": "1"}
    if asked.pads == 2:
        settings["Pad2/Type"] = "DigitalController"
    if asked.pads == 3:
        settings |= {"ControllerPorts/MultitapMode": "Port1Only", "Pad3/Type": "DigitalController", "Pad4/Type": "DigitalController"}
    if asked.card:
        settings |= {"MemoryCards/Card1Type": "Shared", "MemoryCards/Card1Path": asked.card.resolve()}
    more = [part for one in given for part in ("-input", one)]
    if asked.every:
        more += ["-dumpinterval", str(asked.every)]
    at = make.symbols(folder / "segasonic.elf")["game"] - 0x80010000 + 0x800
    state = struct.unpack_from("<I", (folder / "segasonic.exe").read_bytes(), at)[0]
    where = [state + offset for offset in offsets(mine)]
    if asked.on == "redux":
        code, watched = redux(mine, folder / "segasonic.bin", given, where, frames, asked.every, asked.card and asked.card.resolve(), asked.moved, asked.unplugged)
    for address in where:
        more += ["-watch", f"{address & 0x1FFFFF:x}:4"]
    if asked.on == "duckstation":
        code = run.duckstation("play", folder / "segasonic.bin", 0, mine, frames, 2, settings, more)
    print(f"ended with {code}, {frames} fields; {len(list(mine.rglob('frame_*.png')))} pictures in {mine}")
    if asked.on == "duckstation":
        watched = []
        for number in range(len(where)):
            path = next(mine.rglob(f"watch_{number}.bin"), None)
            raw = path.read_bytes() if path else b""
            watched.append([(struct.unpack_from("<I", raw, 8 + at)[0], raw[12 + at:16 + at]) for at in range(0, len(raw), 16)])
    seen = [[(field, struct.unpack_from("<" + letter, raw)[0]) for field, raw in rows] for rows, (_, letter) in zip(watched, NUMBERS.values())]
    for row in zip(*seen):
        values = {name: value for name, (_, value) in zip(NUMBERS, row)}
        for name in ("x", "y", "vx", "vy", "x2", "x3"):
            values[name] = round(values[name] / 65536, 2)
        print(f"{row[0][0]:6d}  " + "  ".join(f"{name} {value}" for name, value in values.items()))
    ram = next(mine.rglob("ram.bin"), None)
    if ram:
        kinds, packets, hits = struct.unpack_from("<3I", ram.read_bytes(), next(value for name, value in make.symbols(folder / "segasonic.elf").items() if "g_rumble" in name) & 0x1FFFFF)
        print(f"vibration: {hits} hits, {packets} packets; ports 1 and 2: " + ", ".join(("no motor", "one motor", "a DualShock's two")[kinds >> 8 * port & 3] for port in (0, 1)))
        spent, longest, lost, latest = struct.unpack_from("<4I", ram.read_bytes(), next(value for name, value in make.symbols(folder / "segasonic.elf").items() if "g_soundTime" in name) & 0x1FFFFF)
        print(f"sound: {longest / 4233.6:.2f} ms the longest work, a batch {latest / 4233.6:.2f} ms late at most (one is due each 4.26), the timer lost {lost} times")
    if asked.on == "duckstation":
        print(run.said(mine))
    return code != 0


if __name__ == "__main__":
    sys.exit(main())
