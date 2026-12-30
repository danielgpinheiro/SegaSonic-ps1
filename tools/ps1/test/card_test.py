#!/usr/bin/env python3
"""The memory card (ports/ps1/platform/card.cpp) with the release program in an emulator: an empty card, none, a full one, one not formatted,
a file with a damaged copy or two, one pulled out and put back, another one's file (the last two in PCSX-Redux); and that what was saved is there at the next power on. OPTIONS' first line, DIFFICULTY, is changed to
have something to save. Usage: card_test.py [--on redux|duckstation] [--jobs N] [CASE ...]"""
import argparse
import re
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "build/ps1/run/card"
FILE = b"BASLUS-00000SEGASONIC"[:20]
COPIES, HEAD = (4, 36), "<4sHHI16xI"
FEEL, DEAD_ZONE = 12, 32 + 0x180 + 64 + 8    # in a copy: card.cpp's Copy::feel and Kept::stick_dead_zone


def summed(frame):
    total = 0
    for byte in frame[:127]:
        total ^= byte
    return bytes(frame[:127]) + bytes([total])


def formatted(taken=0):
    """a card with 'taken' blocks of another game's"""
    made = bytearray(131072)
    made[0:128] = summed(b"MC" + bytes(126))
    for at in range(1, 16):
        used = at <= taken
        made[at * 128:at * 128 + 128] = summed((b"\x51\0\0\0\0\x20\0\0\xff\xff" + b"BASLUS-99999OTHER%03d" % at if used else b"\xa0\0\0\0\0\0\0\0\xff\xff").ljust(128, b"\0"))
    for at in range(16, 36):
        made[at * 128:at * 128 + 128] = summed(b"\xff\xff\xff\xff\0\0\0\0\xff\xff".ljust(128, b"\0"))
    return bytes(made)


def saved(card):
    """(its block, [each copy: None, or (count, what is kept)])"""
    for at in range(1, 16):
        entry = card[at * 128:at * 128 + 128]
        if entry[0] == 0x51 and entry[10:30] == FILE and summed(entry) == entry:
            found = []
            for first in COPIES:
                raw = card[at * 8192 + first * 128:]
                magic, _, size, count, crc = struct.unpack_from(HEAD, raw)
                kept = raw[32:32 + size]
                found.append((count, kept) if magic == b"SSON" and zlib.crc32(raw[:28] + kept) == crc else None)
            return at, found
    return None, []


def damaged(card, which):
    """the copies' first byte of what is kept, turned: which of them, 'new', 'old' or 'both'"""
    block, copies = saved(card)
    order = sorted(range(2), key=lambda n: copies[n][0] if copies[n] else -1)
    card = bytearray(card)
    for n in {"new": order[1:], "old": order[:1], "both": order}[which]:
        card[block * 8192 + COPIES[n] * 128 + 32] ^= 1
    return bytes(card)


def with_stick(card, feel, dead_zone):
    """the first copy as a program with that Copy::feel and DEAD ZONE wrote it"""
    card, at = bytearray(card), saved(card)[0] * 8192 + COPIES[0] * 128
    size = struct.unpack_from(HEAD, card, at)[2]
    struct.pack_into("<I", card, at + FEEL, feel)
    struct.pack_into("<h", card, at + DEAD_ZONE, dead_zone)
    struct.pack_into("<I", card, at + 28, zlib.crc32(bytes(card[at:at + 28] + card[at + 32:at + 32 + size])))
    return bytes(card)


# to OPTIONS from the menu (START GAME, TIME ATTACK, OPTIONS), DIFFICULTY one up, and back; the question is there a second after
OPTIONS = ["1500:Start", "1560:Down", "1600:Down", "1640:Cross", "1720:Right", "1760:Circle"]
YES, NO = ["1960:Cross"], ["1960:Down", "2000:Cross"]
MORE = 2500


def play(on, name, card, events, frames=2300, every=0, moved=()):
    """the card after it"""
    at = OUT / f"{name}.mcd"
    if card is not None:
        at.write_bytes(card)
    told = subprocess.run([sys.executable, ROOT / "tools/ps1/exe/play.py", "--on", on, f"--name=-card-{name}", "--frames", str(frames), *(("--card", at) if card is not None else ()),
                           *(("--every", str(every)) if every else ()), *(("--moved", *map(str, moved), "--") if moved else ()), *events], capture_output=True, text=True)
    if told.returncode:
        raise RuntimeError(told.stdout[-600:] + told.stderr[-600:])
    # (it goes on in the end, whatever was asked: the last line's system mode is one of the title's, the ranking's or OPTIONS')
    last = [line for line in told.stdout.splitlines() if re.match(r" *\d+  cleared", line)][-1]
    if not re.search(r"system [1-5] ", last):
        raise RuntimeError(f"{name}: it ended elsewhere: {last}")
    return at.read_bytes() if card is not None else None


def cases(on):
    """{name: a function that gives what is wrong, or nothing}"""
    empty = formatted()

    def first():
        path = OUT / "first.made"
        if not path.exists():
            path.write_bytes(play(on, "first", empty, OPTIONS + YES))
        return path.read_bytes()

    def create():
        block, copies = saved(first())
        if block != 1 or not copies[0] or copies[1]:
            return f"not the first copy in block 1: {block}, {[copy and copy[0] for copy in copies]}"
        if first()[2 * 8192:] != empty[2 * 8192:]:
            return "another block changed"

    def refused(name, card, events=NO):
        def one():
            if play(on, name, card, OPTIONS + events) != card:
                return "the card changed"
        return one

    def kept():
        # the same card: nothing is asked, DIFFICULTY goes up from what was kept, and the other copy has it
        before = saved(first())[1][0]
        block, copies = saved(play(on, "kept", first(), OPTIONS))
        if not all(copies) or [copy[0] for copy in copies] != [1, 2] or copies[0] != before:
            return f"copies {[copy and copy[0] for copy in copies]}"
        changed = [n for n in range(len(before[1])) if before[1][n] != copies[1][1][n]]
        if not changed:
            return "the same was written again"

    def idle():
        if play(on, "idle", first(), [], 2300) != first():
            return "a card with nothing new to keep was written to"

    def one_damaged():
        two = play(on, "two", first(), OPTIONS)
        card = damaged(two, "new")
        copies = saved(play(on, "one-damaged", card, OPTIONS))[1]
        if not all(copies) or sorted(copy[0] for copy in copies) != [1, 2]:
            return f"copies {[copy and copy[0] for copy in copies]}"

    def renewed():
        copies = saved(play(on, "renewed", damaged(first(), "new"), OPTIONS + YES))[1]
        if not copies[0] or copies[0][0] != 1 or copies[1]:
            return f"copies {[copy and copy[0] for copy in copies]}"

    def stick(name, feel, dead_zone, then):
        """a save's DEAD ZONE, read and written again: the PC's 15 % of an older program becomes the DualShock's, a chosen one stays"""
        def one():
            after = play(on, name, with_stick(first(), feel, dead_zone), OPTIONS)
            at = saved(after)[0] * 8192 + COPIES[1] * 128
            now = struct.unpack_from("<I", after, at + FEEL)[0], struct.unpack_from("<h", after, at + DEAD_ZONE)[0]
            if not all(saved(after)[1]) or now != (1, then):
                return f"feel and dead zone {now}, not {(1, then)}"
        return one

    def pulled():
        # out before OPTIONS and in again before RETRY
        copies = saved(play(on, "pulled", first(), OPTIONS + ["2060:Down", "2100:Cross"], moved=(1600, 2030)))[1]
        if not all(copies) or [copy[0] for copy in copies] != [1, 2]:
            return f"copies {[copy and copy[0] for copy in copies]}"

    def other(name, events):
        # the power on is without it; the card that is put in later has a game of its own
        after = play(on, name, first(), OPTIONS + events, moved=(1, 1400))
        if name == "other-no":
            return "the card changed" if after != first() else None
        copies = saved(after)[1]
        if not all(copies) or [copy[0] for copy in copies] != [1, 2]:
            return f"copies {[copy and copy[0] for copy in copies]}"

    def none():
        play(on, "none", None, OPTIONS + YES)

    moving = {"pulled": pulled, "other-no": lambda: other("other-no", NO), "other-yes": lambda: other("other-yes", YES)} if on == "redux" else {}
    return {"create": create, "empty-no": refused("empty-no", empty), "none": none, "full": refused("full", formatted(15), YES), "bare": refused("bare", bytes(131072), YES),
            "kept": kept, "idle": idle, "one-damaged": one_damaged, "both-damaged-no": lambda: refused("both-damaged-no", damaged(first(), "new"))(), "renewed": renewed,
            "stick-old": stick("stick-old", 0, 15, 30), "stick-old-chosen": stick("stick-old-chosen", 0, 20, 20), "stick-chosen": stick("stick-chosen", 1, 15, 15), **moving}


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--on", choices=("redux", "duckstation"), default="redux")
    asked.add_argument("--jobs", type=int, default=8)
    asked.add_argument("cases", nargs="*")
    asked = asked.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "first.made").unlink(missing_ok=True)
    every = cases(asked.on)
    names = asked.cases or list(every)

    def one(name):
        try:
            return every[name]()
        except (RuntimeError, IndexError, TypeError) as error:
            return repr(error)

    wrong = 0
    first, rest = names[:1], names[1:]    # (the others start from the first one's card)
    with ThreadPoolExecutor(1 if asked.on == "duckstation" else asked.jobs) as pool:
        for some in (first, rest):
            for name, said in zip(some, pool.map(one, some)):
                print(f"{name}: {'as it should be' if not said else said}", flush=True)
                wrong += bool(said)
    print(f"{len(names) - wrong} of {len(names)} cases of the memory card as they should be on {asked.on}")
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
