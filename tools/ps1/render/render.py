#!/usr/bin/env python3
"""Draws the scripts' frames with the PS1's renderer on the host (a model of the GPU) beside the game's own picture, and says how
far apart they are and what they cost.
  render.py [SCRIPT ...]                   a line a script, then the frames furthest apart
  render.py --check [SCRIPT ...]           the same, and fails on what may never happen or on a picture further apart than was accepted
  render.py --stream BLOCKS FIELDS ...     the same with room for so many blocks of 10 KB of sprites, read from a disc that takes so many
                                           fields for each read before its first sector
  render.py --by-stage [SCRIPT ...]        the same by stage
  render.py --show SCRIPT FRAME [FRAME ...]  PNGs in build/ps1render: the game's picture, the PS1's, where they differ, VRAM
  render.py --also [SCRIPT ...]            adds what the sets lack to tools/ps1/pack/also.txt (then: make ps1-data)
Uses the binary scripts of make test-home and the data of make ps1-data. The pictures are the game's: they stay in build/."""
import argparse
import struct
import subprocess
import sys
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
TOOL = ROOT / "build/bin/segasonic_ps1_headless"
OUT = ROOT / "build/ps1render"
SCRIPTS = ROOT / "build/ps1test/scripts"
FIELDS = """frame set apart far sum ticks pixels packets words longest rects quads wrong uploaded uploads late missing tiles_missing loaded
unpacked evicted full cache_full flipped wide unknown plane_flipped shifted_8bpp clash blend blended mode strays""".split()
AT = {name: index for index, name in enumerate(FIELDS)}
FIELD_TICKS = 2 * 564480
SCREEN = 320 * 224


def play(name, shots=(), missing=None, uses=None, stream=None):
    OUT.mkdir(parents=True, exist_ok=True)
    out = OUT / f"{name}.rows"
    command = [TOOL, "--ps1-input", SCRIPTS / f"{name}.ssi", "--assets", ROOT / "build/bin/segasonic.assets", "--ps1-render", ROOT / "build/ps1pack", out]
    for frame, path in shots:
        command += ["--ps1-render-at", frame, path]
    if missing:
        command += ["--ps1-render-missing", missing]
    if stream:
        command += ["--ps1-render-stream", *stream]
    if uses:
        command += ["--ps1-render-uses", uses]
    if shots:
        command += ["--frames", max(frame for frame, _ in shots) + 1]
    done = subprocess.run([str(part) for part in command], capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if done.returncode:
        raise SystemExit(f"{name}: ended with {done.returncode}: {done.stderr[-400:]}")
    rows = np.fromfile(out, np.uint32).reshape(-1, len(FIELDS))
    out.unlink()
    return rows


def png(path, pixels):
    """pixels: rows x columns x 3 bytes"""
    h, w, _ = pixels.shape
    raw = b"".join(b"\0" + row.tobytes() for row in pixels)

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def rgb(words):
    return np.stack([(words >> shift & 31) << 3 | (words >> shift & 31) >> 2 for shift in (0, 5, 10)], -1).astype(np.uint8)


def show(name, frames):
    shots = [(frame, OUT / f"{name}-{frame}.raw") for frame in frames]
    play(name, shots)
    for frame, path in shots:
        words = np.fromfile(path, np.uint16)
        both = words[:2 * SCREEN].reshape(2, 224, 320)
        path.unlink()
        far = np.abs(rgb(both[0]).astype(int) - rgb(both[1])).max(-1)
        gap = np.full((224, 4, 3), 128, np.uint8)
        png(path.with_suffix(".png"), np.concatenate([rgb(both[0]), gap, rgb(both[1]), gap, np.repeat(np.minimum(far * 4, 255)[..., None], 3, 2).astype(np.uint8)], 1))
        png(OUT / f"{name}-{frame}-vram.png", rgb(words[2 * SCREEN:].reshape(512, 1024)))
        print(path.with_suffix(".png"))


def line(title, rows):
    def column(name):
        return rows[:, AT[name]].astype(np.int64)

    def percent(name, at, by=1.0):
        return np.percentile(column(name), at) / by

    odd = {name: int(column(name).sum()) for name in ("wrong", "late", "missing", "tiles_missing", "cache_full", "flipped", "wide", "plane_flipped", "shifted_8bpp", "clash", "strays")}
    odd |= {name: int(column(name).max()) for name in ("full", "unknown")}
    apart = column("apart") / SCREEN * 100
    print(f"{title:14} {len(rows):7} | same {100 * (apart == 0).mean():5.1f} % | apart {np.median(apart):5.2f} {np.percentile(apart, 95):6.2f} {apart.max():6.2f} "
          f"| far {percent('far', 50, SCREEN / 100):5.2f} {percent('far', 95, SCREEN / 100):6.2f} | GPU {percent('ticks', 50, FIELD_TICKS / 100):4.0f} "
          f"{percent('ticks', 95, FIELD_TICKS / 100):4.0f} {percent('ticks', 100, FIELD_TICKS / 100):4.0f} % | words {percent('words', 95):6.0f} {percent('words', 100):6.0f} "
          f"| up {percent('uploaded', 99, 1024):5.1f} {percent('uploaded', 100, 1024):5.1f} KB | unpacked {percent('unpacked', 99, 1024):5.1f} | "
          + " ".join(f"{name} {count}" for name, count in odd.items() if count), flush=True)


def also(names):
    """also.txt: the tiles the sets lack. uses.txt: every sprite the scripts ask for, where on the route and who played"""
    folder = ROOT / "tools/ps1/pack"
    with ThreadPoolExecutor(10) as pool:
        list(pool.map(lambda name: play(name, missing=OUT / f"{name}.missing", uses=OUT / f"{name}.uses"), names))
    tiles, sprites = set(), {}
    lines = (folder / "also.txt").read_text().splitlines()
    tiles = {line for line in lines if not line.startswith("#")}
    head = (folder / "uses.txt").read_text().splitlines()
    for line in head:
        if not line.startswith("#"):
            where, key, bins, always = line.split()
            sprites[where, key] = int(bins, 16), int(always)
    before = len(tiles), len(sprites)
    for name in names:
        for path in (OUT / f"{name}.missing", OUT / f"{name}.uses"):
            for line in path.read_text().splitlines():
                part = line.split()
                if part[1] == "tile":
                    tiles.add(line)
                elif part[1] != "sprite":
                    bins, always = sprites.get((part[0], part[1]), (0, 7))
                    sprites[part[0], part[1]] = bins | int(part[2], 16), always & int(part[3])
            path.unlink()
    (folder / "also.txt").write_text("\n".join([line for line in lines if line.startswith("#")] + sorted(tiles)) + "\n")
    (folder / "uses.txt").write_text("\n".join([line for line in head if line.startswith("#")]
                                               + [f"{where} {key} {bins:X} {always}" for (where, key), (bins, always) in sorted(sprites.items())]) + "\n")
    print(f"tiles: {len(tiles) - before[0]} more, {len(tiles)}; sprites: {len(sprites) - before[1]} more, {len(sprites)}")


# never: a sprite or a tile the set lacks, a full table, a command the GPU would take wrong. In % of the screen: what is far apart
# (docs/ps1/RENDER_DIFFS.md), over the frames of a script; of a field: the GPU's time
NEVER = "late missing tiles_missing full cache_full wrong wide unknown plane_flipped shifted_8bpp clash strays".split()
FAR_MEDIAN, FAR_MOST_95, GPU_MOST = 0.5, 3.0, 80.0


def faults(rows):
    found = [f"{name} {int(rows[:, AT[name]].sum())}" for name in NEVER if rows[:, AT[name]].any()]
    far = np.percentile(rows[:, AT["far"]] * 100 / SCREEN, (50, 95))
    ticks = rows[:, AT["ticks"]].max() * 100 / FIELD_TICKS
    if far[0] > FAR_MEDIAN or far[1] > FAR_MOST_95:
        found.append(f"far {far[0]:.2f} / {far[1]:.2f} %")
    if ticks > GPU_MOST:
        found.append(f"GPU {ticks:.0f} %")
    return found


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--by-stage", action="store_true")
    asked.add_argument("--show", action="store_true")
    asked.add_argument("--also", action="store_true")
    asked.add_argument("--stream", nargs=2, metavar=("BLOCKS", "FIELDS"))
    asked.add_argument("--check", action="store_true")
    asked.add_argument("--jobs", type=int, default=10)
    asked.add_argument("scripts", nargs="*")
    asked = asked.parse_args()
    if asked.show:
        return show(asked.scripts[0], [int(frame) for frame in asked.scripts[1:]])
    names = asked.scripts or sorted(path.stem for path in SCRIPTS.glob("*.ssi"))
    if asked.also:
        return also(names)
    print("of the screen's pixels: apart (median, 95 %, most), far: by more than 6 steps of 31 over the three colours; GPU: % of a field (median, 95 %, most)")
    everything, worst, bad = [], [], 0
    with ThreadPoolExecutor(asked.jobs) as pool:
        for name, rows in zip(names, pool.map(lambda name: play(name, stream=asked.stream), names)):
            line(name, rows)
            if asked.stream:
                late = rows[rows[:, AT["late"]] > 0]
                where = {}
                for row in late:
                    where.setdefault(int(row[1]), []).append(int(row[0]))
                print("    late in", {f"{number:02X}": f"{len(at)} frames, first {at[:4]}" for number, at in where.items()})
            if asked.check and faults(rows):
                bad += 1
                print(f"{name}: WRONG: {', '.join(faults(rows))}")
            everything.append(rows)
            top = rows[np.argsort(-rows[:, AT["far"]].astype(np.int64))[:3]]
            worst += [(int(row[AT["far"]]), name, int(row[0]), int(row[1])) for row in top]
    if asked.by_stage:
        rows = np.concatenate(everything)
        for number in np.unique(rows[:, 1]):
            line(f"stage {number:02X}", rows[rows[:, 1] == number])
    print("furthest apart: " + ", ".join(f"{name} {frame} (stage {number:02X}, {100 * far / SCREEN:.0f} %)" for far, name, frame, number in sorted(worst, reverse=True)[:12]))
    if asked.check:
        print(f"{len(names) - bad} of {len(names)} scripts within what was accepted")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
