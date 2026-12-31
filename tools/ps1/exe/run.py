#!/usr/bin/env python3
"""Plays the tests' scripts on the PS1's program in an emulator, without a window or sound, and compares the state's hashes with the
references of the home version (make test-home). Usage: run.py [--pictures | --paced] [--on redux|duckstation] [--ram 2|8] [--jobs N] [--no-build] [SCRIPT ...]
  redux        the stock PCSX-Redux with OpenBIOS, each run its own instance in build/ps1/run
  duckstation  the workspace's DuckStation without a window, with the SCPH-101's BIOS: one at a time, and only when no other runs
Exit 0 when all are the same."""
import argparse
import contextlib
import fcntl
import json
import os
import shutil
import struct
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1] / "sound")]
import compare
import disc
import make

ROOT = make.ROOT
EMU = ROOT.parent.parent / "emu"
RUNS = ROOT / "build/ps1/run"
REDUX = Path("/Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux")
DUCK = EMU / "duckstation-gh3-headless/duckstation-regtest"
# two or three play in these: more animations than there is room for, some come late (docs/ps1/STREAMING.md)
SEVERAL = ("_2p", "_3p", "death")
HEAD = 22    # struct ps1_test_run (test_run.hh)

# PCSX-Redux before 2026-12 leaves a value on a listener's stack at each call, and that has room for 65,500: one listener does not hear more fields. Each has a
# stack of its own, so another takes over in time: between two events, for it crashes when a listener goes within one)
FIELDS = """local function eachField(work, most)
  local listen
  function listen()
    local calls = 0
    listener = PCSX.Events.createEventListener('GPU::Vsync', function()
      calls = calls + 1
      if math.fmod(calls, 500) == 1 then io.open('beat', 'w'):close() end    -- (watched() looks at it)
      if calls == (most or 30000) then
        PCSX.nextTick(function()
          listener = nil    -- (its remove() frees it twice)
          collectgarbage()
          collectgarbage()
          listen()
        end)
      end
      work()
    end)
  end
  listen()
end
"""

LUA = FIELDS + """local ffi = require('ffi')
PCSX.settings.spu.Mute = true
PCSX.settings.emulator.Scaler = 10000    -- (percent: as quick as this computer can)
PCSX.settings.emulator.Mcd1Inserted = false
PCSX.settings.emulator.Mcd2Inserted = false
for port = 1, 2 do PCSX.settings.pads[port].PadType = 'Keyboard' end    -- (a keyboard, which it has none of: else it plays with the Mac's own gamepad)
local ram = ffi.cast('uint8_t*', PCSX.getMemPtr())
local test = ffi.cast('uint32_t*', ram + 0x%x)
local blanks, ended, seen, since = 0, false, 0, 0
eachField(function()
  blanks = blanks + 1
  if test[0] == 0x52545353 and test[2] ~= seen then
    seen, since = test[2], blanks
  end
  if ended or (not (test[0] == 0x52545353 and test[1] == 1) and blanks < %d and blanks - since < %d) then return end
  ended = true
  local file = io.open('%s', 'wb')
  file:write(ffi.string(ram, 0x%x))
  file:close()
  print('BLANKS ' .. blanks)
  io.stdout:flush()
  PCSX.quit(0)
end)
"""


def watched(command, **given):
    """runs it; ends it when it stands still: a program that stops leaves the emulator waiting, its messages not written yet. Or when its messages
    are over 64 MB: a program that crashes in a loop writes one each time (112 GB in 6 minutes, once). Or when its script has heard no field for three
    minutes (eachField): nothing else would end it"""
    run, before, idle, beat = subprocess.Popen(command, **given), None, 0, Path(given["cwd"]) / "beat"
    while run.poll() is None and idle < 60 and os.fstat(given["stdout"].fileno()).st_size < 64 << 20 and not (beat.exists() and time.time() - beat.stat().st_mtime > 180):
        time.sleep(1)
        spent = subprocess.run(["ps", "-o", "time=", "-p", str(run.pid)], capture_output=True, text=True).stdout.strip().split(".")[0]
        idle = idle + 1 if spent == before else 0
        before = spent
    run.terminate()
    try:
        return run.wait(20)
    except subprocess.TimeoutExpired:    # (a crashing program's PCSX-Redux does not hear it)
        run.kill()
        return run.wait()


def redux(name, image, at, folder, limit, ram, still=1500):
    (folder / "pcsx.json").write_text('{"SPU": {"Mute": true}, "emulator": {"Mcd1Inserted": false, "Mcd2Inserted": false}}')
    (folder / "run.lua").write_text(LUA % (at & 0x1FFFFFFF, limit, still, folder / "ram.bin", ram << 20))
    with open(folder / "log.txt", "w") as log:
        return watched([REDUX, "-cli", "-testmode", "-interpreter", "-portable", folder, "-bios", EMU / "pcsx-redux-16mb/openbios.bin", f"-{ram}mb",
                               "-no-webserver", "-iso", image.with_suffix(".cue"), "-run", "-stdout", "-dofile", folder / "run.lua"],
                              cwd=folder, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)


def duckstation(name, image, at, folder, limit, ram, others=None, more=()):
    # (another session's, which may have a row of runs: it is ours when it was free for a minute, DUCK_FREE's seconds, or at once when nobody had it)
    others_at = 0
    while (busy := any(subprocess.run(["pgrep", "-x", other], capture_output=True).returncode == 0 for other in ("DuckStation", "duckstation-regtest"))) \
            or time.time() - others_at < float(os.environ.get("DUCK_FREE", 60)):
        others_at = time.time() if busy else others_at
        time.sleep(0.2)
    settings = {"Main/EmulationSpeed": 0, "GPU/UseThread": "false", "BIOS/SearchDirectory": EMU.parent / "data/bios", "BIOS/PathNTSCU": "SCPH101.BIN",
                "BIOS/PatchFastBoot": "true", "BIOS/TTYLogging": "true", "MemoryCards/Card1Type": "None", "MemoryCards/Card2Type": "None", **(others or {})}
    if ram == 8:
        settings["Console/Enable8MBRAM"] = "true"
    given = [part for key, value in settings.items() for part in ("-setting", f"{key}={value}")]
    with open(folder / "log.txt", "w") as log:
        code = subprocess.run([DUCK, "-frames", str(limit), "-dumpdir", folder, "-renderer", "Software", "-console", "-log", "Info", *given, *more, image.with_suffix(".cue")],
                              cwd=folder, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, timeout=max(7200, limit // 5)).returncode
    found = next(folder.rglob("ram.bin"), None)
    if found and found != folder / "ram.bin":
        found.rename(folder / "ram.bin")
    return code


def said(folder):
    lines = [line for line in (folder / "log.txt").read_text(errors="replace").splitlines() if "SEGA" in line or "BLANKS" in line or "psyqo" in line.lower() or "Abort" in line]
    return " | ".join(lines[-4:])[-600:]


def drawn(name, folder):
    """{frame: its picture's hash} as the renderer makes them on the host with the model of the GPU"""
    path = folder / "expected.txt"
    build = ROOT / "build"
    make.build.run([build / "bin/segasonic_ps1_headless", "--ps1-input", disc.SCRIPTS / f"{name}.ssi", "--assets", build / "bin/segasonic.assets",
                    "--ps1-render", build / "ps1pack", "/dev/null", "--ps1-render-hashes", path])
    return {int(frame): int(value, 16) for frame, value, _ in map(str.split, path.read_text().splitlines())}


SLOW = 40    # (test_run.hh: slow)


def runs(frames):
    """frames as "first+how many", the longest runs first"""
    found = []
    for frame in frames:
        if found and frame <= found[-1][0] + found[-1][1] + 1:
            found[-1][1] = frame - found[-1][0] + 1
        else:
            found.append([frame, 1])
    return " ".join(f"{first}+{many}" for first, many in sorted(found, key=lambda run: -run[1])[:12])


def check(name, folder, at, expected=None, fault=None):
    """(whether all is the same, a line of it)"""
    path = folder / "ram.bin"
    if not path.exists():
        return bool(fault and fault[0].islower()), f"no memory from the emulator: {said(folder)}"
    ram = path.read_bytes()
    at &= 0x1FFFFFFF
    magic, done, frames, wanted, stack, fiber, heap, cd_lines, sectors, skipped, retried, errors, bad, hits, *counts = struct.unpack_from(f"<{HEAD}I", ram, at)
    if magic != 0x52545353:
        return False, f"the test did not start: {said(folder)}"
    each, every = 1, counts[-1]    # (a long script's lines are the most of 'each' frames)
    while (wanted - 1) // each >= 16384:
        each *= 2
    hashes = struct.unpack_from("<1024I", ram, at + 4 * HEAD)
    pictures = struct.unpack_from("<1024I", ram, at + 4 * HEAD + 4096)
    lines, draw = (struct.unpack_from(f"<{max((frames + each - 1) // each, 1)}B", ram, at + 4 * HEAD + 8192 + 16384 * of) for of in (0, 1))
    slow = runs([frame * each for frame, value in enumerate(lines) if value == 255])
    lines, draw = sorted(lines), sorted(draw)
    most, over, draw_most, late, missing, full, late_at, _ = counts
    reference = (ROOT / "build/ps1test/reference" / f"{name}.compact").read_text().splitlines()
    apart = next((frame for frame in range(0, frames, every) if hashes[frame // every] != int(reference[frame].split()[0], 16)), None)
    good = done == 1 and apart is None and frames == wanted and frames > 0
    theirs_same = True
    events, unheard, spent, longest, *sounds, tails, lost = struct.unpack_from("<1030I", ram, at + 4 * HEAD + 8192 + 32768)
    seen_late, unfinished, kept = struct.unpack_from("<3I", ram, at + 4 * HEAD + 8192 + 32768 + 4 * 1030)
    # each: the frame, its lines, its list's, the disc's, the line the pictures turned at, the fields the one before stayed, the GPU still drew, something was shown, the set
    overs = [struct.unpack_from("<I4H4B", ram, at + 4 * HEAD + 8192 + 32768 + 4 * 1033 + 16 * i) for i in range(min(kept, SLOW))]
    if expected == {}:    # (played as it is: the sound program runs from the timer)
        heard = f"sound {spent * 8 / 33868800 / (frames / 60) * 100:.1f} % of the CPU, {longest * 8 / 2153:.0f} lines at most, its timer lost {lost} times"
    else:
        asked, theirs = compare.expected(name)
        wrong = next((i for i in range(min(events // 128, len(theirs), 1024)) if sounds[i] != theirs[i]), None)
        heard = f"{events} of {asked} sound events" + (", the same" if wrong is None else f", apart in {wrong * 128}-{wrong * 128 + 127}")
        theirs_same = wrong is None and abs(events - asked) < 128
        good = good and theirs_same
    good = good and not unheard
    # (what the disc did wrong: nothing, in an emulator; with a fault, what the fault is found by)
    found = {"S": skipped, "L": skipped, "D": retried, "A": retried, "E": errors, "R": errors, "B": bad, "P": errors}
    if not fault:
        good = good and not (skipped or retried or errors or bad)
    elif fault[0].islower():
        return bool(hits) and not good, f"{hits} faults, the check off: {'it passed all the same' if good else f'it fails, frame {frames} of {wanted}, the state ' + ('the same' if apart is None else f'apart at frame {apart}') + ('' if theirs_same else ', the sounds apart')}"
    else:
        good = good and bool(hits and found[fault[0]])
    heard += f", {unheard} notes missing" + (f", {tails} of an effect cut by the next stage's sounds" if tails else "")
    of = len(lines)
    seen = ""
    if expected == {}:
        told = sorted(overs, key=lambda row: -row[1])
        slow = f"seen on the screen {seen_late}, by the GPU {unfinished}" + "".join(
            f"; {frame} set {where:02X}: {took} lines, {drew} its list, turned at {turn}{f' of field {fields}' if fields > 1 else ''}{', the GPU not done' if busy else ''}"
            for frame, took, drew, _, turn, fields, busy, _, where in told[:12])
        good = good and not missing and not full and not lost and spent > 0    # (no sound program: it was not played as it is) and (not late or any(part in name for part in SEVERAL))
    if expected is not None:
        there = [(frame, value) for frame, value in expected.items() if frame % every == 0 and frame // every < 1024 and pictures[frame // every]]
        other = [frame for frame, value in there if pictures[frame // every] != value]
        good = good and not other and (len(there) > 0 or not expected)
        seen = (f"; {len(there) - len(other)} of {len(there)} pictures the same{f' (not {other[:8]})' if other else ''}; a list: median {draw[of // 2]}, 95 % {draw[of * 95 // 100]}, "
                f"99 % {draw[of * 99 // 100]}, most {draw_most}; sprites late {late}{f' (the last in frame {late_at})' if late else ''}, missing {missing}, full {full}")
    return good, (f"{frames} of {wanted} frames, {'the same' if apart is None else f'apart at frame {apart}'}; lines a frame: median {lines[of // 2]}, 95 % "
                  f"{lines[of * 95 // 100]}, 99 % {lines[of * 99 // 100]}, most {most}, over a field {over}{f' ({slow})' if slow else ''}{seen}; disc {sectors} sectors in "
                  f"{cd_lines / 15734:.1f} s, skipped {skipped}, tried again {retried}, errors {errors}, bad {bad}{f' ({hits} faults {fault})' if fault else ''}; {heard}; free of the stacks {stack} and {fiber}, heap {heap}"
                  + ("" if good else f"; {said(folder)}"))


@contextlib.contextmanager
def patched(folder, words):
    """{an address in the program's data: another word}, for the images made meanwhile. One run at a time: with two, one's image had the other's words"""
    exe = folder / "segasonic.exe"
    with open(folder / "patch", "w") as turn:
        fcntl.flock(turn, fcntl.LOCK_EX)
        kept = exe.read_bytes()
        made = bytearray(kept)
        for address, word in words.items():
            struct.pack_into("<I", made, address - 0x80010000 + 0x800, word)
        exe.write_bytes(made)
        try:
            yield
        finally:
            exe.write_bytes(kept)


def show_pause(name, frame, step, folder, at, on):
    """build/ps1render/NAME-FRAME-pause-STEP.png: the pause after that frame, and where it is not the host's frame in the PC's grey"""
    sys.path.insert(0, str(ROOT / "tools/ps1/render"))
    import numpy as np
    import render
    mine = RUNS / f"pause-{name}"
    shutil.rmtree(mine, ignore_errors=True)
    mine.mkdir(parents=True)
    names = make.symbols(folder / "segasonic.elf")
    with patched(folder, {names["ps1_test_show"]: step, names["ps1_test_pause"]: frame}):
        image = disc.test(folder, name, True)
    {"redux": redux, "duckstation": duckstation}[on](name, image, at, mine, 3000 + frame * 2, 2)
    render.play(name, [(frame - 1, mine / "host.raw")])
    host = np.fromfile(mine / "host.raw", np.uint16)[render.SCREEN:2 * render.SCREEN].reshape(224, 320).astype(int)
    start = names["__arena_start"] & 0x1FFFFFFF
    console = np.frombuffer((mine / "ram.bin").read_bytes()[start:start + 2 * render.SCREEN], np.uint16).reshape(224, 320) & 0x7FFF
    grey = ((host & 31) * 77 + (host >> 5 & 31) * 150 + (host >> 10 & 31) * 29) * 3 >> 10
    other = console != (grey << 10 | grey << 5 | grey)
    words = np.zeros_like(other)
    for top in (16, 96, 112):
        words[top:top + 8, 120:200] = True
    rows = words.any(1)[:, None] & ~words
    path = render.OUT / f"{name}-{frame}-pause-{step}.png"
    render.png(path, np.concatenate([render.rgb(host.astype(np.uint16)), render.rgb(console), np.repeat((other * 255).astype(np.uint8)[..., None], 3, 2)], 1))
    print(f"{path}: {(other & ~words).sum()} pixels are not the frame's in grey, {(other & rows).sum()} of them beside the words, {(other & words).sum()} are the words'")
    shutil.rmtree(mine)
    image.unlink()
    image.with_suffix(".cue").unlink()
    return (other & ~words).any() or not (other & words).any()


def show(name, frame, folder, at, on):
    """build/ps1render/NAME-FRAME-console.png: the host's model of the picture, the emulator's, where they differ"""
    sys.path.insert(0, str(ROOT / "tools/ps1/render"))
    import numpy as np
    import render
    mine = RUNS / f"show-{name}"
    shutil.rmtree(mine, ignore_errors=True)
    mine.mkdir(parents=True)
    names = make.symbols(folder / "segasonic.elf")
    with patched(folder, {names["ps1_test_show"]: frame}):
        image = disc.test(folder, name, True)
    {"redux": redux, "duckstation": duckstation}[on](name, image, at, mine, 3000 + frame * 2, 2)
    render.play(name, [(frame, mine / "host.raw")])
    host = np.fromfile(mine / "host.raw", np.uint16)[render.SCREEN:2 * render.SCREEN].reshape(224, 320) & 0x7FFF
    start = names["__arena_start"] & 0x1FFFFFFF
    console = np.frombuffer((mine / "ram.bin").read_bytes()[start:start + 2 * render.SCREEN], np.uint16).reshape(224, 320) & 0x7FFF
    other = host != console
    path = render.OUT / f"{name}-{frame}-console.png"
    render.png(path, np.concatenate([render.rgb(host), render.rgb(console), np.repeat((other * 255).astype(np.uint8)[..., None], 3, 2)], 1))
    ys, xs = np.nonzero(other)
    print(f"{path}: {other.sum()} pixels differ" + (f", x {xs.min()}-{xs.max()}, y {ys.min()}-{ys.max()}; first {[(int(x), int(y), hex(host[y, x]), hex(console[y, x])) for x, y in list(zip(xs, ys))[:6]]}" if other.any() else ""))
    shutil.rmtree(mine)
    image.unlink()
    image.with_suffix(".cue").unlink()


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--on", choices=("redux", "duckstation"), default="redux")
    asked.add_argument("--ram", type=int, default=2)
    asked.add_argument("--jobs", type=int, default=10)
    asked.add_argument("--no-build", action="store_true")
    asked.add_argument("--keep", action="store_true")
    asked.add_argument("--pictures", action="store_true", help="draw too, and compare the pictures with the host's")
    asked.add_argument("--paced", action="store_true", help="a frame a field, as it is played: the sprites the disc brings too late are counted")
    asked.add_argument("scripts", nargs="*")
    asked.add_argument("--show", nargs=2, metavar=("SCRIPT", "FRAME"))
    asked.add_argument("--pause", type=int, metavar="FRAME", help="pauses after that frame, goes to EXIT, back to CONTINUE and on: all has to be the same; with --step N the run ends there and its picture is compared")
    asked.add_argument("--step", type=int)
    asked.add_argument("--cd", nargs="+", metavar="FAULT", help='a run for each: what every Nth sector suffers, "S 5": S skipped, L taken so late that the next ones are lost, D the drive is silent from then on, E an error, '
                       "R the drive is not ready, B a wrong bit, P each Nth read\'s Pause is refused; a small letter: the check that finds it is off, and the run is right when it fails. The scripts come after --")
    asked.add_argument("--kind", default="test", help="test-NAME: a program of its own, while another run has the test's")
    asked.add_argument("--results", type=Path, metavar="FILE", help="[[the script, the fault, right, its line]] as JSON, for another program")
    asked = asked.parse_args()
    names = asked.scripts or sorted(path.stem for path in disc.SCRIPTS.glob("*.ssi"))
    folder = make.OUT / (asked.kind if asked.ram == 2 else f"{asked.kind}{asked.ram}")
    if not asked.no_build:
        make.program(asked.kind, asked.ram)
    held = make.hold(folder)    # (until this ends: nobody builds it again meanwhile)
    print(make.said(folder), flush=True)
    names_of = make.symbols(folder / "segasonic.elf")
    at = names_of["ps1_test"]
    if asked.show:
        return show(asked.show[0], int(asked.show[1]), folder, at, asked.on)
    if asked.step is not None:
        return max(show_pause(name, asked.pause, asked.step, folder, at, asked.on) for name in names)
    wrong, mastering = 0, threading.Lock()

    def one(job):
        name, fault = job
        letter, nth = fault.split() if fault else ("-", 0)
        named = f"{name}-cd{ord(letter)}" if fault else name
        mine = RUNS / f"{asked.on}-{asked.kind}-{named}"
        shutil.rmtree(mine, ignore_errors=True)
        mine.mkdir(parents=True)
        with mastering, patched(folder, {names_of["ps1_test_paced"]: int(asked.paced), names_of["ps1_test_pause"]: 0xFFFFFFFE if asked.pause is None else asked.pause,
                                         names_of["ps1_test_cd"]: ord(letter) << 24 | int(nth)}):
            image = disc.test(folder, name, asked.pictures or asked.paced or asked.pause is not None, named)    # (the pause draws)
        frames = struct.unpack_from("<I", (disc.SCRIPTS / f"{name}.ssi").read_bytes(), 4)[0] + (20000 if asked.cd else 0)
        since = time.time()
        try:
            {"redux": redux, "duckstation": duckstation}[asked.on](name, image, at, mine, 3000 + frames * (2 if asked.paced else 1) if asked.on == "redux" else (4000 + frames * 2 if asked.pictures or asked.paced else 1500 + frames * 6 // 10), asked.ram, **({"still": 6000} if fault and asked.on == "redux" else {}))    # (many tries take a load long)
        except subprocess.TimeoutExpired:
            return False, f"{named}: out of time; {said(mine)}"
        good, line = check(name, mine, at, drawn(name, mine) if asked.pictures else {} if asked.paced else None, fault)
        if good and not asked.keep:
            shutil.rmtree(mine)
            image.unlink()
            image.with_suffix(".cue").unlink()
        return good, f"{name}{f' [{fault}]' if fault else ''}: {line}; {time.time() - since:.0f} s"

    with ThreadPoolExecutor(1 if asked.on == "duckstation" else asked.jobs) as pool:
        jobs = [(name, fault) for name in names for fault in asked.cd or [None]]
        results = []
        for (name, fault), (good, line) in zip(jobs, pool.map(one, jobs)):
            wrong += not good
            results.append((name, fault, good, line))
            print(line, flush=True)
        if asked.results:
            asked.results.write_text(json.dumps(results))
    print(f"{len(jobs) - wrong} of {len(jobs)} {'runs with a fault right' if asked.cd else 'scripts the same'} on {asked.on} with {asked.ram} MB")
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
