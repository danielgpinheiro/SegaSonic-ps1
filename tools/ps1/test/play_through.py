#!/usr/bin/env python3
"""Finds controls that play a stage from its start to its end, without the tests' help: a search on the host's program, a few hundred
ways to go on tried from each of the best so far. The plays found are the controls of the scripts through_* (scripts.py), kept in
tests/ps1/through: numbers of ours, no game data.
Usage: play_through.py NAME [--players N] [--character ray|mighty] [--width N] [--tries N] [--until STAGES] [--seed N] [--most FRAMES]
  NAME: a level of scripts.LEVELS, stage_XX (hexadecimal; entered as the scripts stage_* do), or whole: START GAME to the ending
Where nobody lives, or nothing goes on for 4,560 frames, it goes back some hundred frames and tries others, further each time. A whole game's
play up to each stage's end is in build/ps1test/whole_Np.part, which --from goes on from."""
import argparse
import os
import random
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scripts

ROOT = scripts.ROOT
TOOL = Path(os.environ.get("SEARCH_TOOL", ROOT / "build/bin/segasonic_ps1_headless"))
ASSETS = ROOT / "build/bin/segasonic.assets"
CLEARED, SYSTEM, MODE, SCROLL, HEALTH, X, Y, FINISHED, UNLOCKED, END, HEALTH_2, HEALTH_3 = range(12)
STEP = 24                 # frames of one try
QUIET = 190               # tries without progress before it goes back (stage 4's machine breaks by itself after 3,600 frames)
PLAY = 6                  # system_mode in the game
DIRECTIONS = [(1, 0), (0.71, 0.71), (0, 1), (-0.71, 0.71), (-1, 0), (-0.71, -0.71), (0, -1), (0.71, -0.71)]


def start_of(name, players, character="sonic"):
    """(the events up to the play, its first frame)"""
    if character != "sonic":
        events, first = start_of(name, players)
        return scripts.with_character(events, character), first + scripts.LATER
    if name == "whole":
        return scripts.start_game(players), scripts.WHOLE_FIRST + 1
    if name.startswith("stage_"):
        return scripts.pick(["up"]) + scripts.join(players) + scripts.entry(int(name[6:], 16)), 2200
    return scripts.pick(scripts.LEVELS[name]) + scripts.join(players), 1600


def rows(moves, players):
    """a move: (dx, dy, whether it jumps) for each player, or None for frames with start pressed"""
    made = b""
    for move in moves:
        rolls = [value for player in range(3) for value in (move[player][:2] if player < players else (0, 0))]
        jumps = sum(1 << 8 + player for player in range(players) if move[player][2])
        if jumps:
            made += scripts.RUN.pack(6, jumps, 0, *rolls, 0, 0, 0) + scripts.RUN.pack(STEP - 6, 0, 0, *rolls, 0, 0, 0)
        else:
            made += scripts.RUN.pack(STEP, 0, 0, *rolls, 0, 0, 0)
    return made


def text(moves):
    return "".join(" ".join(f"{dx},{dy},{int(jump)}" for dx, dy, jump in move) + "\n" for move in moves)


class Search:
    def __init__(self, name, players, character="sonic"):
        events, self.first = start_of(name, players, character)
        whole = scripts.binary_of(events, self.first - 1)
        self.runs, self.players = whole[12:], players
        self.folder = tempfile.TemporaryDirectory()

    def write(self, path, body, frames):
        path.write_bytes(struct.pack("<4sII", b"SSI1", frames, len(body) // scripts.RUN.size) + body)

    def branches(self, moves, ways, number):
        """the last frame's progress for each of the moves in 'ways' played after 'moves' (None: it did not get there)"""
        path = Path(self.folder.name) / str(number)
        frames = self.first + STEP * len(moves)
        self.write(path, self.runs + rows(moves, self.players), frames + STEP)
        for at, way in enumerate(ways):
            self.write(path.with_suffix(f".{at}"), rows([way], self.players), STEP)
        ended = subprocess.run([TOOL, "--ps1-input", path, "--assets", ASSETS, "--ps1-branch", str(frames), path, str(len(ways))], capture_output=True, stdin=subprocess.DEVNULL).returncode
        if ended:
            kept = scripts.OUT.parent / f"crash-{os.getpid()}-{number}.ssi"
            kept.write_bytes(path.read_bytes())
            print(f"the game ended with {ended} within {frames} frames: {kept}", flush=True)
        found = []
        for at in range(len(ways)):
            out = path.with_suffix(f".{at}.rows")
            last = np.fromfile(out, np.int32) if out.exists() else []
            found.append(last if len(last) == 12 else None)
            out.unlink(missing_ok=True)
        return found


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("name")
    asked.add_argument("--players", type=int, default=1)
    asked.add_argument("--character", choices=scripts.CHOOSER, default="sonic")
    asked.add_argument("--width", type=int, default=24)
    asked.add_argument("--tries", type=int, default=12)
    asked.add_argument("--until", type=int, default=1, help="how many stages to clear")
    asked.add_argument("--seed", type=int, default=1)
    asked.add_argument("--most", type=int, default=9000)
    asked.add_argument("--after", type=int, default=600, help="frames left to run after the last stage's end")
    asked.add_argument("--jobs", type=int, default=6)
    asked.add_argument("--from", dest="start", type=Path)
    asked = asked.parse_args()
    whole = asked.name == "whole"
    if whole:
        asked.most = max(asked.most, 150000)
    search, generator = Search(asked.name, asked.players, asked.character), random.Random(f"{asked.name} {asked.players} {asked.seed}")
    still = tuple((0, 0, False) for _ in range(asked.players))
    begun = int(search.branches([], [still], 0)[0][CLEARED])
    best, since, said, falls, furthest, reached_at = [([], (0,))], time.time(), 0, 0, (-1, 0), 0
    if asked.start:
        best = [([tuple(tuple(map(int, move.split(","))) for move in line.split()) for line in asked.start.read_text().splitlines()], (0,))]
        reached_at = len(best[0][0])
    print(f"{asked.name}: from {begun} stages cleared", flush=True)

    def any_move(before):
        def one(player):
            if before and generator.random() < 0.45:
                dx, dy, _ = before[-1][player]
            else:
                way, speed = generator.choice(DIRECTIONS), generator.choice((0, 14, 24, 36, 36))
                dx, dy = round(way[0] * speed), round(way[1] * speed)
            return dx, dy, generator.random() < 0.3
        return tuple(one(player) for player in range(asked.players))

    with ThreadPoolExecutor(asked.jobs) as pool:
        back, step = [], 0
        while len(best[0][0]) * STEP < asked.most:
            if step % 12 == 0:
                back.append(best)
            step += 1
            many = asked.tries if len(best) > 1 else asked.tries * asked.width
            jobs = [(moves, [any_move(moves) for _ in range(min(many, 60))]) for moves, _ in best for _ in range((many + 59) // 60)]
            alive = {}
            for (before, ways), found in zip(jobs, pool.map(lambda job: search.branches(*job[1], job[0]), enumerate(jobs))):
              for way, last in zip(ways, found):
                if last is None:
                    continue
                moves = before + [way]
                cleared, scroll, health = int(last[CLEARED]) - begun, int(last[SCROLL]), int(last[HEALTH])
                over = last[SYSTEM] != PLAY
                if over and not (whole and cleared >= len(scripts.STAGE_ORDER) - 1):
                    continue
                if over or (not whole and cleared >= asked.until):
                    path = ROOT / "tests/ps1/through" / f"{asked.name}_{asked.players}p{'' if asked.character == 'sonic' else '-' + asked.character}.txt"
                    path.parent.mkdir(exist_ok=True)
                    path.write_text(text(moves))
                    print(f"{path}: cleared in {STEP * len(moves)} frames, {time.time() - since:.0f} s")
                    return 0
                if health <= 0 and last[X] | last[Y]:
                    continue
                score = (cleared, scroll + 40 * health + 8 * (int(last[HEALTH_2]) + int(last[HEALTH_3])), generator.random())
                place = (cleared, scroll // 48, int(last[X]) // 48, int(last[Y]) // 48)
                if place not in alive or alive[place][1] < score:
                    alive[place] = (moves, score, last)
            top = max(alive.values(), key=lambda one: one[1]) if alive else None
            if top and (int(top[2][CLEARED]), int(top[2][SCROLL])) > furthest:
                if whole and top[2][CLEARED] > furthest[0]:
                    (scripts.OUT.parent / f"whole_{asked.players}p.part").write_text(text(top[0]))
                furthest, reached_at, falls = (int(top[2][CLEARED]), int(top[2][SCROLL])), len(top[0]), 0
            if not alive or len(best[0][0]) - reached_at > QUIET:
                falls += 1
                if len(back) < 2 or falls > 40:
                    print("nobody lives")
                    return 1
                keep = max(1, len(back) - falls - (0 if not alive else 9))
                print(f"  {'nothing goes on' if alive else 'nobody lives'} after frame {search.first + STEP * len(best[0][0])}: back to {search.first + STEP * len(back[keep - 1][0][0])}", flush=True)
                best, step = back[keep - 1], 0
                del back[keep - 1:]
                reached_at = len(best[0][0]) + 60    # (as far again before it counts)
                continue
            best = [(moves, score) for moves, score, _ in sorted(alive.values(), key=lambda one: one[1], reverse=True)[:asked.width]]
            top = top[2]
            if time.time() - said > 20:
                said = time.time()
                print(f"  frame {search.first + STEP * len(best[0][0])}: cleared {top[CLEARED] - begun}, scroll {top[SCROLL]} of {top[END]}, health {top[HEALTH]}, mode {top[MODE]}, at {top[X]},{top[Y]}; {len(alive)} places, {time.time() - since:.0f} s", flush=True)
    print("not in time")
    return 1


if __name__ == "__main__":
    sys.exit(main())
