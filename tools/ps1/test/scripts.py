#!/usr/bin/env python3
"""The home version's control scripts: made here, as text for upstream's console build and as binary files for the PS1.

Usage: python3 tools/ps1/test/scripts.py [--out DIR]      (build/ps1test/scripts by default)

A script is a list of (frame, what, ...):
  press INPUT FRAMES    as ports/headless/script.h (start1.., button1..)
  roll PLAYER DX DY     until the next one
  action NAME FRAMES    the console's (up, down, left, right, accept, back, start, jump), or section+ / section-
  stage NUMBER          fades out and starts a stage, as if the one before it were cleared
  heal BITS             meant to fill the players' vitality again, but it writes to the wrong objects (a player n is objects[128 - n]):
                        the walks end early. Kept as it is, for their references; whole stages are played by through_*
The same script always comes out the same: the walks are random numbers with the script's name as their seed."""
import argparse
import random
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "build" / "ps1test" / "scripts"
INPUTS = ["service", "test", "coin1", "coin2", "start1", "start2", "coin3", "start3", "button1", "button2", "button3"]
ACTIONS = ["up", "down", "left", "right", "accept", "back", "start", "jump"]
FULL_HEALTH = 0x18
# stage_order (symbols.txt): the stages by how many are cleared before them
STAGE_ORDER = [7, 6, 5, 8, 9, 0xA, 3, 4, 0x10, 0xC, 0xD, 0xE, 0xF, 0xB, 0x11]
DIRECTIONS = [(1, 0), (1, 1), (0, 1), (-1, 1), (-1, 0), (-1, -1), (0, -1), (1, -1)]
EVENT_NONE, EVENT_NEXT, EVENT_BEFORE, EVENT_STAGE, EVENT_HEAL = range(5)
RUN = struct.Struct("<HHB6bBBB")

MENU = [(700, "action", "start", 4)]
OPTIONS = MENU + [(740, "action", "down", 1), (760, "action", "down", 1), (780, "action", "down", 1),
                  (800, "action", "accept", 1)]
STAGE_SELECT = OPTIONS + [(840 + 30 * line, "action", "down", 1) for line in range(8)] + [(1060, "action", "accept", 1)]
# the map's cursor to each level, from Eggman's console
LEVELS = {
    "opening": [], "volcano": ["right", "up", "right"], "ice": ["up"], "desert": ["right"], "trap": ["right", "up"],
}


def pick(ways):
    events = [(1200 + 40 * step, "action", way, 1) for step, way in enumerate(ways)]
    return STAGE_SELECT + events + [(1330, "action", "accept", 1)]


def join(players):
    events = [(1340 + 20 * n, "press", f"start{n + 1}", 4) for n in range(1, players)]
    return events + [(1440 + 20 * n, "press", f"button{n + 1}", 4) for n in range(players)]


# one player with another character: the chooser turned to it, and the button and all after it that much later
CHOOSER, LATER = {"sonic": 0, "ray": -8, "mighty": 8}, 60


# START GAME: the chooser, a button for each player, then the how to play
WHOLE_FIRST = 999


def start_game(players):
    return MENU + [(740, "action", "accept", 1)] + [(800 + 20 * n, "press", f"start{n + 1}", 4) for n in range(1, players)] + [
        (900 + 20 * n, "press", f"button{n + 1}", 4) for n in range(players)]


def with_character(events, name):
    """a one player play's events for that character"""
    if not CHOOSER[name]:
        return events
    return [(event[0] + LATER if event[0] >= 1440 else event[0], *event[1:]) for event in events] + [
        (1410, "roll", 1, CHOOSER[name], 0), (1445, "roll", 1, 0, 0)]


def entry(stage):
    # (the ending is only ever reached from stage 0B: from another one it finds the wrong tile sets)
    return [(1950, "stage", 0xB), (2150, "stage", 0x11)] if stage == 0x11 else [(1950, "stage", stage)]


def walk(name, start, frames, players=1, sections=0, heal=True):
    """Every player rolls about and jumps; 'sections': the camera goes to the next section so many times, 300 frames
    apart. Upstream's section skip (a debug key) runs off the tables of stages 5 and 6 and past a stage's end: keep to
    the first few sections of the others."""
    generator = random.Random(name)
    events = []
    for player in range(1, players + 1):
        frame = start
        while frame < start + frames:
            dx, dy = generator.choice(DIRECTIONS)
            speed = 0 if generator.random() < 0.1 else generator.randint(4, 12)
            events.append((frame, "roll", player, dx * speed, dy * speed))
            if generator.random() < 0.4:
                events.append((frame + 1, "press", f"button{player}", 4))
            frame += generator.randint(20, 150)
    # a start now and then, for the continues
    for frame in range(start + 900, start + frames, 900):
        events += [(frame + 5 * n, "press", f"start{n + 1}", 4) for n in range(players)]
    if heal:
        events += [(frame, "heal", (1 << players) - 1) for frame in range(start + 7, start + frames, 60)]
    events += [(start + 303 + 300 * n, "action", "section+", 1) for n in range(sections)]
    return events


THROUGH, THROUGH_STEP = ROOT / "tests/ps1/through", 24


def through(path):
    """(events, frames) of a play of a whole stage found by play_through.py: a line each 24 frames, 'dx,dy,jumps' for each player"""
    level, players = path.stem.split("-")[0].rsplit("_", 1)    # (after a "-": what else the play is for)
    players = int(players[0])
    if level == "whole":
        events, frame = start_game(players), WHOLE_FIRST
    elif level.startswith("stage_"):
        events, frame = pick(["up"]) + join(players) + entry(int(level[6:], 16)), 2199
    else:
        events, frame = pick(LEVELS[level]) + join(players), 1599
    for line in path.read_text().splitlines():
        for player, move in enumerate(line.split(), 1):
            dx, dy, jumps = map(int, move.split(","))
            events.append((frame, "roll", player, dx, dy))
            if jumps:
                events.append((frame, "press", f"button{player}", 6))
        frame += THROUGH_STEP
    # (and the start of what comes next)
    events += [(frame, "roll", player, 0, 0) for player in range(1, players + 1)]
    character = path.stem.partition("-")[2]
    if character in CHOOSER:
        return with_character(events, character), frame + 600 + LATER
    return events, frame + 600


def scripts():
    made = {"attract": ([], 16000)}
    made["menus"] = (OPTIONS + [(840 + 40 * n, "action", way, 1) for n, way in enumerate(
        ["right", "left", "down", "right", "down", "left", "down", "down", "down", "accept", "right", "down", "back",
         "back", "down", "accept", "back", "up", "accept", "back", "back", "start", "down", "accept", "back"])], 4000)
    made["trackball"] = (OPTIONS + [(840 + 30 * n, "action", "down", 1) for n in range(5)]
                         + [(1000, "action", "accept", 1), (1100, "action", "accept", 1)]
                         + walk("trackball", 1110, 1500, heal=False) + [(2700, "action", "back", 1)], 3000)
    made["game"] = (MENU + [(740, "action", "accept", 1), (1100, "press", "button1", 4), (1400, "press", "start1", 4)]
                    + walk("game", 1500, 12000), 14000)
    for name, ways in LEVELS.items():
        for players in (1, 2, 3):
            script = f"{name}_{players}p"
            made[script] = (pick(ways) + join(players) + walk(script, 1600, 6000, players), 7700)
    for cleared, stage in enumerate(STAGE_ORDER):
        if stage == 7:
            continue
        for sections in (0,) if stage in (5, 6, 0x11) else (0, 4):
            script = f"stage_{stage:02X}" + ("_sections" if sections else "")
            made[script] = (pick(["up"]) + join(1) + entry(stage)
                            + walk(script, 2200, 6800, 1, sections), 9100)
    for path in sorted(THROUGH.glob("*.txt")):
        made[f"through_{path.stem}"] = events, frames = through(path)
        # (the controls that clear a stage with Sonic do with the others: but for Icy Isle, which has its own plays)
        if path.stem.endswith("_1p") and path.stem != "whole_1p":    # (the whole game is Sonic's: the others have each stage)
            for character in ("ray", "mighty"):
                if not path.with_stem(f"{path.stem}-{character}").exists():
                    made[f"through_{path.stem}-{character}"] = with_character(events, character), frames + LATER
    # TIME ATTACK: the level's controls again, from its own line of the menu to BEST TIMES and the title
    for level, frames in ("ice", 6600), ("trap", 6000):
        events = through(THROUGH / f"{level}_1p.txt")[0]
        made[f"timed_{level}"] = (MENU + [(740, "action", "down", 1), (780, "action", "accept", 1)] + [event for event in events if event not in STAGE_SELECT and event[0] < frames], frames)
    made["death"] = (pick(["up"]) + join(2) + walk("death", 1600, 12000, 2, 0, False), 14000)
    return made


def text_of(events, frames):
    """The two files upstream's console headless takes."""
    script, actions = [], []
    for frame, what, *rest in sorted(events, key=lambda event: event[0]):
        if what == "press":
            script.append(f"{frame} press {rest[0]} {rest[1]}")
        elif what == "roll":
            script.append(f"{frame} roll {rest[0]} {rest[1]} {rest[2]}")
        elif what == "action":
            actions.append(f"{frame} {rest[0]} {rest[1]}")
        elif what == "stage":
            script += [f"{frame} set cleared_stages = {STAGE_ORDER.index(rest[0]) - 1:#x}",
                       f"{frame} set stage_start_kind = 0x0", f"{frame} set game_mode_timer = 0x0",
                       f"{frame} set game_mode = 0x1E"]
        elif what == "heal":
            script += [f"{frame} set objects[{125 + n}].health = {FULL_HEALTH:#x}" for n in range(3) if rest[0] >> n & 1]
    return "\n".join(script + [f"{frames} end"]) + "\n", "\n".join(actions) + "\n"


def binary_of(events, frames):
    buttons, actions, rolls, special = [0] * frames, [0] * frames, [None] * frames, {}
    for frame, what, *rest in sorted(events, key=lambda event: event[0]):
        if frame >= frames:
            continue
        if what == "press":
            for at in range(frame, min(frames, frame + rest[1])):
                buttons[at] |= 1 << INPUTS.index(rest[0])
        elif what == "roll":
            rolls[frame] = (rolls[frame] or []) + [rest]
        elif what == "action" and rest[0] in ACTIONS:
            for at in range(frame, min(frames, frame + rest[1])):
                actions[at] |= 1 << ACTIONS.index(rest[0])
        else:
            event = {"section+": (EVENT_NEXT, 0, 0), "section-": (EVENT_BEFORE, 0, 0)}.get(rest[0]) if what == "action" else \
                (EVENT_STAGE, STAGE_ORDER.index(rest[0]) - 1, 0) if what == "stage" else (EVENT_HEAL, FULL_HEALTH, rest[0])
            if frame in special:
                raise SystemExit(f"two events in frame {frame}")
            special[frame] = event
    runs, now = [], [0] * 6
    for frame in range(frames):
        for player, dx, dy in rolls[frame] or []:
            now[2 * player - 2: 2 * player] = [dx, dy]
        row = (buttons[frame], actions[frame], *now, *special.get(frame, (EVENT_NONE, 0, 0)))
        if runs and frame not in special and runs[-1][1][:8] == row[:8] and runs[-1][0] < 65000:
            runs[-1][0] += 1
        else:
            runs.append([1, row])
    # (a text script's "end" frame is run too)
    return struct.pack("<4sII", b"SSI1", frames + 1, len(runs)) + b"".join(RUN.pack(count, *row) for count, row in runs)


def write_all(out):
    out.mkdir(parents=True, exist_ok=True)
    made = scripts()
    for name, (events, frames) in made.items():
        script, actions = text_of(events, frames)
        for kind, what in (("txt", script.encode("ascii")), ("actions", actions.encode("ascii")), ("ssi", binary_of(events, frames))):
            path = out / f"{name}.{kind}"
            if not path.exists() or path.read_bytes() != what:    # (what is made out of one is made again when it is newer)
                path.write_bytes(what)
    return {name: frames for name, (_, frames) in made.items()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, default=OUT)
    made = write_all(parser.parse_args().out)
    print(f"{len(made)} scripts, {sum(made.values())} frames")
