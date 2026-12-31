"""Level 4: the program in the emulators. PCSX-Redux (OpenBIOS, windowless, several at once) and one DuckStation (the SCPH-101's BIOS), when no other
session runs one; without them, SKIPPED. Times are the emulators' own, not this computer's, and the same each time: the bounds are what was measured
on 2026-12-30, with what is written beside them on top. The programs are kinds of their own (build/ps1/test-regress-*), removed at the end."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import fast
from lib import HERE, PS1, ROOT, SCRIPTS, TESTS, Failed, Open, Skipped, expect, make, need, once, reg, tool

import disc    # noqa: E402  (lib has made their folder known)
import run    # noqa: E402

PLAY = [sys.executable, ROOT / "tools/ps1/exe/run.py"]
WAITS = 180    # s another session's DuckStation is waited for


# ---- who runs when: 10 emulators at once at most ----

class Seats:
    def __init__(self, many):
        self.free, self.turn = many, threading.Condition()

    def take(self, many):
        with self.turn:
            self.turn.wait_for(lambda: self.free >= many)
            self.free -= many

    def give(self, many):
        with self.turn:
            self.free += many
            self.turn.notify_all()


seats = Seats(10)
wanted = {"paced": set(), "cd": set()}


def seated(many, *command, **more):
    seats.take(many)
    try:
        return tool(*command, **more)
    finally:
        seats.give(many)


def uses(**what):
    """what a test takes of a run it shares with others"""
    def add(function):
        function.uses = what
        return function
    return add


def redux_there():
    if not Path(run.REDUX).exists():
        raise Skipped("no PCSX-Redux")
    need(run.EMU / "pcsx-redux-16mb/openbios.bin", SCRIPTS / "menus.ssi")


def played(tests, play):
    """(test, its result) one after another; they run together"""
    for test in tests:
        for group, names in getattr(test.run, "uses", {}).items():
            wanted[group] |= set(names)
    try:
        with ThreadPoolExecutor(len(tests) + 1) as pool:
            if wanted["paced"] and Path(run.REDUX).exists():    # (the longest: it has its seats first)
                pool.submit(group, "paced", "--paced")
                time.sleep(0.5)
            yield from zip(tests, pool.map(play, tests))
    finally:
        for path in (*PS1.glob("test-regress-*"), *(PS1 / "run").glob("*regress-*")):
            shutil.rmtree(path, ignore_errors=True)


@once
def group(kind, *more):
    """{(script, fault): (right, its line)} of one run.py"""
    redux_there()
    names = sorted(wanted[kind])
    results = PS1 / f"run/regress-{kind}.json"
    results.parent.mkdir(exist_ok=True)
    jobs = min(len(names), 9)
    arguments = ["--cd", *names, "--", "menus"] if kind == "cd" else [*more, "--keep", *names]
    seated(jobs, *PLAY, "--kind", f"test-regress-{kind}", "--jobs", jobs, "--results", results, *arguments, good=False)
    made = {(name, fault): (good, line) for name, fault, good, line in json.loads(results.read_text())}
    results.unlink()
    return made


def paced(name):
    """(right, its line, its memory) of a script as it is played, a frame a field"""
    good, line = group("paced", "--paced")[name, None]
    ram = PS1 / f"run/redux-test-regress-paced-{name}/ram.bin"
    expect(ram.exists(), line)
    return good, line, ram.read_bytes()


def number(pattern, line):
    found = re.search(pattern, line)
    expect(found, f"no '{pattern}' in: {line[:300]}")
    return int(found[1])


def fault(what):
    good, line = group("cd")["menus", what]
    expect(good, line)


# ---- the disc ----

@reg(1, "the program stands still in a load after EXIT: the end of a read was lost among the GPU's DMA interrupts", "full")
def no_interrupt_of_the_gpus_dma():
    fields = boot("boot", (), 900, 1020)
    after = [row for row in fields if row.width == 320 and row.height == 224]
    expect(len(after) > 100, "the program did not start")
    bad = [row for row in after if row.dicr & (1 << 18 | 1 << 22)]
    expect(not bad, f"DICR is {bad[0].dicr:08X} in field {bad[0].field}: channel 2 or 6 interrupts" if bad else "")


@reg(2, "psyqo aborts after a read that was given up: 'irq() called with no action'", "full")
@uses(cd=("D 150", "A 20"))
def a_read_given_up():
    fault("D 150")    # (silence, given up at last)
    fault("A 20")     # (in the middle of it: the next sector is there before the Pause's answer)


@reg(3, "a sector is written behind the buffer when the last Pause is refused", "full")
@uses(cd=("P 3",))
def a_refused_pause():
    fault("P 3")


@reg(4, "a damaged sector is used as it is", "full")
@uses(cd=("B 20", "b 5"))
def a_damaged_sector():
    fault("B 20")
    fault("b 5")    # (the check off: it has to go wrong, or this test sees nothing)


@reg(5, "the retry after a drive's error comes at once, and fails for good", "full")
@uses(cd=("E 30", "R 60"))
def a_drives_error():
    fault("E 30")
    fault("R 60")


# ---- the logic, too long for the fast tests ----

@reg(10, "stage 10's colours are read from past its palettes", "full")
def nothing_past_stage_10s_palettes():
    seats.take(1)
    try:
        line = fast.logic("--guards", "--frames", "35500", "through_whole_3p").get("through_whole_3p", "")    # (it read there in frame 35,328)
    finally:
        seats.give(1)
    expect("nothing read past an end" in line, line[:300] or "through_whole_3p was not played")


# ---- the first pictures, the pause, the pads ----

class Field:
    def __init__(self, line):
        self.field, self.width, self.height, self.hash, self.light, self.dicr = (int(part, 16 if at in (3, 5) else 10) for at, part in enumerate(line.split()))


@once
def boot(name, events, first, last):
    """each field of the release from the power on: to 'first' and the last 120. events: ((field, a button's bit, held)...)"""
    redux_there()
    need(PS1 / "release/segasonic.cue")
    mine = PS1 / f"run/regress-{name}"
    shutil.rmtree(mine, ignore_errors=True)
    mine.mkdir(parents=True)
    (mine / "pcsx.json").write_text('{"SPU": {"Mute": true}, "emulator": {"Mcd1Inserted": false, "Mcd2Inserted": false}}')
    listed = ", ".join(f"{{{field}, {bit}, {str(held).lower()}}}" for field, bit, held in events)
    (mine / "run.lua").write_text((HERE / "boot.lua").read_text().replace("{EVENTS}", f"{{{listed}}}").replace("FIRST", str(first)).replace("LAST", str(last)))
    seats.take(1)
    try:
        with open(mine / "log.txt", "w") as log:
            run.watched([run.REDUX, "-cli", "-testmode", "-interpreter", "-portable", mine, "-bios", run.EMU / "pcsx-redux-16mb/openbios.bin", "-2mb", "-no-webserver",
                         "-iso", PS1 / "release/segasonic.cue", "-run", "-stdout", "-dofile", mine / "run.lua"], cwd=mine, stdin=subprocess.DEVNULL, stdout=log,
                        stderr=subprocess.STDOUT)
    finally:
        seats.give(1)
    fields = [Field(line) for line in (mine / "fields.txt").read_text().splitlines() if line.count(" ") == 5]
    expect(fields and fields[-1].field == last, f"PCSX-Redux ended in field {fields[-1].field if fields else 0} of {last}")
    return fields


@reg(30, "the first loading picture jumps 8 lines", "full")
def the_first_picture_has_its_place():
    seen = [row for row in boot("boot", (), 900, 1020) if row.width == 320 and row.light]
    expect(seen, "no picture in 900 fields")
    bad = [row for row in seen if row.height != 224]
    expect(not bad, f"field {bad[0].field} shows a picture with {bad[0].height} lines, not 224" if bad else "")


@once
def paused():
    """(pixels that are not the frame's in grey, those of them in the words' rows, the words' own), where everything moves: half of the picture is
    another in the frame before"""
    redux_there()
    _, said = seated(1, *PLAY, "--kind", "test-regress-pause", "--pause", 1700, "--step", 2, "volcano_1p", good=False)
    found = re.search(r"(\d+) pixels are not the frame's in grey, (\d+) of them beside the words, (\d+) are the words'", said)
    expect(found, said[-300:])
    return tuple(map(int, found.groups()))


@reg(29, "the pause shows the frame before, in grey", "full")
def the_pause_shows_the_frame():
    other, beside, words = paused()
    expect(other == beside and words, f"{other - beside} pixels are not the frame's in grey, {words} are the words'")


@reg(75, "parts of the pause's rows with words stay in colour", "full")
def the_pauses_rows_are_grey():
    _, beside, words = paused()
    expect(beside == 0, f"{beside} pixels beside the words are in colour, in a scene that moves")
    expect(words == 948, f"{words} pixels where the words are are not the frame's in grey, the words have 948 (ice_1p 2500, which stands still, has as many)")


START, DOWN = 3, 6


@reg(50, "the buttons are late: a press is read a field before the logic has it", "full")
def from_a_press_to_the_picture():
    begin = ((1600, START, True), (1604, START, False))    # (the title, then its menu, whose clouds move: the same run without the press tells the press's)
    with ThreadPoolExecutor(2) as pool:
        still, pressed = pool.map(lambda job: boot(*job), (("still", begin, 0, 2600), ("press", (*begin, (2500, DOWN, True), (2506, DOWN, False)), 0, 2600)))
    other = next((one.field for one, two in zip(still, pressed) if one.hash != two.hash), None)
    expect(other, "a press of Down in the menu changes nothing")
    expect(other - 2500 <= 3, f"a press shows after {other - 2500} fields, 3 is what it took")


# ---- the disc in time; the GPU, the CPU and the sound's timer ----

@reg(39, "sprites late in stage 11: too much was put off to the next field", "full")
@uses(paced=("stage_11",))
def the_escapes_sprites_come_in_time():
    good, line, _ = paced("stage_11")
    expect(number(r"sprites late (\d+)", line) == 0, line[:600])
    expect(good, line[:600])


@reg(41, "more sprites late with three players than when it was accepted", "full")
@uses(paced=("ice_3p",))
def late_with_three_players():
    _, line, _ = paced("ice_3p")
    late = number(r"sprites late (\d+)", line)
    expect(late <= 476, f"{late} late, 433 were accepted (a tenth more is let through)")
    if late:
        raise Open(f"{late} late in ice_3p, accepted by the user")


# (the lists' lines, on the program that also compares: median, 95 %, 99 %. 3 lines more are let through: a change of code moves what the cache holds)
LINES = {"ice_1p": (131, 232, 239), "stage_05": (64, 207, 236), "menus": (197, 235, 243)}


def lines_of(name):
    good, line, _ = paced(name)
    found = re.search(r"a list: median (\d+), 95 % (\d+), 99 % (\d+)", line)
    expect(found, line[:400])
    now = tuple(map(int, found.groups()))
    expect(all(one <= most + 3 for one, most in zip(now, LINES[name])), f"{name}: a frame's list takes {now} lines (median, 95 %, 99 %), {LINES[name]} is what it took")
    expect(good, line[:600])


@reg(54, "the zoomed planes and white-outs take over a field", "full")
@uses(paced=("stage_05", "menus"))
def the_planes_are_quick():
    lines_of("stage_05")
    lines_of("menus")


@reg(56, "Icy Isle's worst part takes 118 % of a field", "full")
@uses(paced=("through_ice_1p",))
def mirrored_tiles_are_quick():
    good, line, ram = paced("through_ice_1p")
    lists = make.symbols(PS1 / "test-regress-paced/segasonic.elf")["ps1_test"] % 0x200000 + 4 * run.HEAD + 8192 + 16384
    took = sum(ram[lists + 3900:lists + 4200]) / 300
    expect(took <= 141, f"a list in frames 3900 to 4200 takes {took:.0f} lines, 138 is what it took")
    expect(good, line[:600])


@reg(58, "the text layer's rows are all looked at in every frame", "full")
@uses(paced=("stage_05", "ice_1p"))
def the_text_is_quick():
    lines_of("stage_05")
    lines_of("ice_1p")


@reg(73, "the test's check starts again in every frame", "full")
@uses(paced=("menus",))
def every_frame_is_compared():
    good, line, _ = paced("menus")
    expect("4001 of 4001 frames, the same" in line, line[:300])


# ---- DuckStation, one at a time ----

ONE = threading.Lock()


@once
def duck(*arguments):
    """what a tool said that plays in DuckStation"""
    if not Path(run.DUCK).exists():
        raise Skipped("no DuckStation")
    need(run.EMU.parent / "data/bios/SCPH101.BIN")
    with ONE:
        since = time.time()
        while any(subprocess.run(["pgrep", "-x", name], capture_output=True).returncode == 0 for name in ("DuckStation", "duckstation-regtest")):
            if time.time() - since > WAITS:
                raise Skipped(f"another session's DuckStation ran for {WAITS} s")
            time.sleep(2)
        return seated(1, sys.executable, ROOT / arguments[0], *arguments[1:], good=False)[1]


@once
def whole():
    said = duck("tools/ps1/exe/run.py", "--kind", "test-regress-duck", "--on", "duckstation", "--paced", "through_whole_1p")
    line = next((line for line in said.splitlines() if line.startswith("through_whole_1p:")), "")
    expect(line, said[-400:])
    expect("55840 of 55840 frames, the same" in line and "missing 0, full 0" in line, line[:600])
    return line


@reg(74, "the longest script does not end in PCSX-Redux, whose Lua hears 65,500 fields", "full")
@uses(paced=("through_whole_1p",))
def the_whole_game_for_one():
    good, line, _ = paced("through_whole_1p")
    expect(good and "55840 of 55840 frames, the same" in line and "missing 0, full 0" in line, line[:600])


@reg(74, "PCSX-Redux ends, or its script hears no more, after some ten thousand fields", "full")
def a_script_hears_every_field():
    """(without a game: half a minute)"""
    if not Path(run.REDUX).exists():
        raise Skipped("no PCSX-Redux")
    mine = PS1 / "run/regress-fields"
    mine.mkdir(parents=True, exist_ok=True)
    (mine / "pcsx.json").write_text('{"SPU": {"Mute": true}, "emulator": {"Mcd1Inserted": false, "Mcd2Inserted": false}}')
    (mine / "run.lua").write_text(run.FIELDS + """PCSX.settings.emulator.Scaler = 10000
local heard = 0
eachField(function()
  heard = heard + 1
  if heard == 70000 then
    print('HEARD ' .. heard)
    io.stdout:flush()
    PCSX.quit(0)
  end
end)
""")
    seats.take(1)
    try:
        with open(mine / "log.txt", "w") as log:
            ended = run.watched([run.REDUX, "-cli", "-testmode", "-portable", mine, "-bios", run.EMU / "pcsx-redux-16mb/openbios.bin", "-2mb", "-no-webserver", "-run",
                                 "-stdout", "-dofile", mine / "run.lua"], cwd=mine, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
    finally:
        seats.give(1)
    expect("HEARD 70000" in (mine / "log.txt").read_text(), f"PCSX-Redux ended with {ended} before its script heard 70,000 fields")


@reg(74, "nor is it played in DuckStation", "full")
def the_whole_game_in_duckstation():
    whole()


@reg(42, "sprites late in the whole game for one", "full")
def late_in_the_whole_game():
    late = number(r"sprites late (\d+)", whole())
    expect(late == 0, f"{late} late")


@reg(59, "more frames over a field in the whole game than before", "full")
def frames_over_a_field():
    said = whole()
    over, seen = number(r"over a field (\d+)", said), number(r"seen on the screen (\d+)", said)
    expect(over <= 70, f"{over} frames over a field, its loads with them; 63 is what it was")
    expect(seen <= 14, f"{seen} frames over a field with a picture shown, 11 or 12 is what it was")
    # (run.py names the longest first: such a one would be there)
    expect("of field 2" not in said, "a picture stays for two fields more")
    if seen:
        raise Open(f"{seen} of 55,840 pictures turned while they are shown, no field lost")


@once
def analog():
    return duck("tools/ps1/exe/play.py", "--pad", "analog", "--frames", 9000, "1700:LRight:120:1")


@reg(51, "the stick does nothing until ANALOG is pressed", "full")
def the_stick_is_on_from_the_start():
    said = analog()
    expect("a DualShock's two" in said, said[-300:])
    rolls = {int(field): int(roll) for field, roll in re.findall(r"^ *(\d+)  .* roll (\d+)", said, re.M)}
    expect(rolls[1680] == 0 and rolls[1740] > 0 and rolls[1980] == 0, f"the ball before, with and after the stick: {rolls[1680]}, {rolls[1740]}, {rolls[1980]}")


@reg(46, "the music waits: the sound's timer is not heard of", "full")
@uses(paced=("menus", "ice_1p", "stage_11"))
def the_timers_lost_interrupts():
    lost = {name: number(r"its timer lost (\d+) times", paced(name)[1]) for name in ("menus", "ice_1p", "stage_11")}
    expect(not any(lost.values()), f"in PCSX-Redux: {lost}")
    lost = number(r"the timer lost (\d+) times", analog())
    expect(lost == 0, f"{lost} times in 9,000 fields in DuckStation")


# ---- building ----

@reg(60, "a fresh clone does not build", "full")
def a_fresh_clone_makes_the_disc():
    """as docs/ps1/BUILD.md says it, with the files git has, as they are here. (psyqo is taken from build/nugget: no network)"""
    need(ROOT / "rom", ROOT / "lan" / "CMakeLists.txt", ROOT / "tools/core" / "data_formats.py", ROOT / "build/nugget", disc.MKPSXISO)
    listed = tool("git", "ls-files", "-z")[1].split("\0")
    base = ROOT.parents[1] / "work/worktrees"
    base.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="segasonic-clone-", dir=base) as folder:
        clone = Path(folder) / ROOT.name
        tool("git", "worktree", "add", "--detach", clone, "HEAD")
        try:
            for name in filter(None, listed):
                if (ROOT / name).is_dir():    # (a submodule)
                    shutil.rmtree(clone / name, ignore_errors=True)
                    tool("cp", "-cRp", ROOT / name, clone / name)
                elif (ROOT / name).exists():
                    shutil.copy2(ROOT / name, clone / name)
                else:
                    (clone / name).unlink(missing_ok=True)
            (clone / "build").mkdir()
            tool("cp", "-cRp", ROOT / "build/nugget", clone / "build/nugget")
            seats.take(8)
            try:
                done = subprocess.run([clone / "tools/ps1/make_disc.sh", (ROOT / "rom").resolve()], cwd=clone, capture_output=True, text=True, stdin=subprocess.DEVNULL,
                                      env={**os.environ, "MKPSXISO": str(disc.MKPSXISO)})
            finally:
                seats.give(8)
            expect(done.returncode == 0, f"make_disc.sh ended with {done.returncode}: {(done.stdout + done.stderr)[-1800:]}")
            made = clone / "build/ps1/release/segasonic.bin"
            expect(made.exists() and made.stat().st_size > 30_000_000, "no image")
        finally:
            tool("git", "worktree", "remove", "--force", clone, good=False)
