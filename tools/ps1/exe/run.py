#!/usr/bin/env python3
"""Plays the tests' scripts on the PS1's program in an emulator, without a window or sound, and compares the state's hashes with the
references of the home version (make test-home). Usage: run.py [--on redux|duckstation] [--ram 2|8] [--jobs N] [--no-build] [SCRIPT ...]
  redux        the stock PCSX-Redux with OpenBIOS, each run its own instance in build/ps1/run
  duckstation  the workspace's DuckStation without a window, with the SCPH-101's BIOS: one at a time, and only when no other runs
Exit 0 when all are the same."""
import argparse
import shutil
import struct
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import disc
import make

ROOT = make.ROOT
EMU = ROOT.parent.parent / "emu"
RUNS = ROOT / "build/ps1/run"
REDUX = Path("/Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux")
DUCK = EMU / "duckstation-gh3-headless/duckstation-regtest"
HEAD, EVERY = 11, 32    # struct ps1_test_run (test_run.hh)

LUA = """local ffi = require('ffi')
PCSX.settings.spu.Mute = true
PCSX.settings.emulator.Mcd1Inserted = false
PCSX.settings.emulator.Mcd2Inserted = false
local ram = ffi.cast('uint8_t*', PCSX.getMemPtr())
local test = ffi.cast('uint32_t*', ram + 0x%x)
local blanks, ended, seen, since = 0, false, 0, 0
listener = PCSX.Events.createEventListener('GPU::Vsync', function()
  blanks = blanks + 1
  if test[0] == 0x52545353 and test[2] ~= seen then
    seen, since = test[2], blanks
  end
  if ended or (not (test[0] == 0x52545353 and test[1] == 1) and blanks < %d and blanks - since < 1500) then return end
  ended = true
  local file = io.open('%s', 'wb')
  file:write(ffi.string(ram, 0x%x))
  file:close()
  print('BLANKS ' .. blanks)
  io.stdout:flush()
  PCSX.quit(0)
end)
"""


def redux(name, image, at, folder, limit, ram):
    (folder / "pcsx.json").write_text('{"SPU": {"Mute": true}, "emulator": {"Mcd1Inserted": false, "Mcd2Inserted": false}}')
    (folder / "run.lua").write_text(LUA % (at & 0x1FFFFFFF, limit, folder / "ram.bin", ram << 20))
    with open(folder / "log.txt", "w") as log:
        return subprocess.run([REDUX, "-cli", "-testmode", "-interpreter", "-portable", folder, "-bios", EMU / "pcsx-redux-16mb/openbios.bin", f"-{ram}mb",
                               "-no-webserver", "-iso", image.with_suffix(".cue"), "-run", "-stdout", "-dofile", folder / "run.lua"],
                              cwd=folder, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, timeout=500).returncode


def duckstation(name, image, at, folder, limit, ram):
    while any(subprocess.run(["pgrep", "-x", other], capture_output=True).returncode == 0 for other in ("DuckStation", "duckstation-regtest")):
        time.sleep(5)    # (another session's)
    settings = {"Main/EmulationSpeed": 0, "GPU/UseThread": "false", "BIOS/SearchDirectory": EMU.parent / "data/bios", "BIOS/PathNTSCU": "SCPH101.BIN",
                "BIOS/PatchFastBoot": "true", "BIOS/TTYLogging": "true", "MemoryCards/Card1Type": "None", "MemoryCards/Card2Type": "None"}
    if ram == 8:
        settings["Console/Enable8MBRAM"] = "true"
    given = [part for key, value in settings.items() for part in ("-setting", f"{key}={value}")]
    with open(folder / "log.txt", "w") as log:
        code = subprocess.run([DUCK, "-frames", str(limit), "-dumpdir", folder, "-renderer", "Software", "-console", "-log", "Info", *given, image.with_suffix(".cue")],
                              cwd=folder, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, timeout=900).returncode
    found = next(folder.rglob("ram.bin"), None)
    if found and found != folder / "ram.bin":
        found.rename(folder / "ram.bin")
    return code


def said(folder):
    lines = [line for line in (folder / "log.txt").read_text(errors="replace").splitlines() if "SEGA" in line or "BLANKS" in line or "psyqo" in line.lower()]
    return " | ".join(lines[-4:])[-600:]


def check(name, folder, at):
    """(whether all is the same, a line of it)"""
    path = folder / "ram.bin"
    if not path.exists():
        return False, f"no memory from the emulator: {said(folder)}"
    ram = path.read_bytes()
    at &= 0x1FFFFFFF
    magic, done, frames, wanted, stack, fiber, heap, cd_lines, sectors, skipped, retried = struct.unpack_from(f"<{HEAD}I", ram, at)
    if magic != 0x52545353:
        return False, f"the test did not start: {said(folder)}"
    hashes = struct.unpack_from("<1024I", ram, at + 4 * HEAD)
    lines = sorted(struct.unpack_from(f"<{max(frames, 1)}H", ram, at + 4 * HEAD + 4096))
    reference = (ROOT / "build/ps1test/reference" / f"{name}.compact").read_text().splitlines()
    apart = next((frame for frame in range(0, frames, EVERY) if hashes[frame // EVERY] != int(reference[frame].split()[0], 16)), None)
    good = done == 1 and apart is None and frames == wanted and frames > 0
    of = len(lines)
    return good, (f"{frames} of {wanted} frames, {'the same' if apart is None else f'apart at frame {apart}'}; lines a frame: median {lines[of // 2]}, 95 % "
                  f"{lines[of * 95 // 100]}, 99 % {lines[of * 99 // 100]}, most {lines[-1]}, over a field {sum(line > 263 for line in lines)}; disc {sectors} sectors in "
                  f"{cd_lines / 15734:.1f} s, skipped {skipped}, tried again {retried}; free of the stacks {stack} and {fiber}, heap {heap}"
                  + ("" if good else f"; {said(folder)}"))


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--on", choices=("redux", "duckstation"), default="redux")
    asked.add_argument("--ram", type=int, default=2)
    asked.add_argument("--jobs", type=int, default=10)
    asked.add_argument("--no-build", action="store_true")
    asked.add_argument("--keep", action="store_true")
    asked.add_argument("scripts", nargs="*")
    asked = asked.parse_args()
    names = asked.scripts or sorted(path.stem for path in disc.SCRIPTS.glob("*.ssi"))
    folder = make.OUT / ("test" if asked.ram == 2 else f"test{asked.ram}")
    if not asked.no_build:
        make.program("test", asked.ram)
    print(make.said(folder), flush=True)
    at = make.symbols(folder / "segasonic.elf")["ps1_test"]
    wrong, mastering = 0, threading.Lock()

    def one(name):
        mine = RUNS / f"{asked.on}-{name}"
        shutil.rmtree(mine, ignore_errors=True)
        mine.mkdir(parents=True)
        with mastering:
            image = disc.test(folder, name)
        frames = struct.unpack_from("<I", (disc.SCRIPTS / f"{name}.ssi").read_bytes(), 4)[0]
        since = time.time()
        try:
            {"redux": redux, "duckstation": duckstation}[asked.on](name, image, at, mine, 3000 + frames if asked.on == "redux" else 1500 + frames * 6 // 10, asked.ram)
        except subprocess.TimeoutExpired:
            return False, f"{name}: out of time; {said(mine)}"
        good, line = check(name, mine, at)
        if good and not asked.keep:
            shutil.rmtree(mine)
            image.unlink()
            image.with_suffix(".cue").unlink()
        return good, f"{name}: {line}; {time.time() - since:.0f} s"

    with ThreadPoolExecutor(1 if asked.on == "duckstation" else asked.jobs) as pool:
        for good, line in pool.map(one, names):
            wrong += not good
            print(line, flush=True)
    print(f"{len(names) - wrong} of {len(names)} scripts the same on {asked.on} with {asked.ram} MB")
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
