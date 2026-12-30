#!/usr/bin/env python3
"""Compares a picture of the PS1 build with the same frame of the host and says what the first wrong pixel is made of.

Usage: python3 tools/ps1/test/image_diff.py SCRIPT FRAME PICTURE [--save DIFFERENCE.png] [--allow N]
  PICTURE  320 x 224 (.png, .bmp), or 320 x 224 halfwords as the PS1's memory has them (.raw)
  --allow  the most a channel may be apart, in the PS1's 32 levels (0)
Ends with 1 when the pictures differ. Works for any frame of tools/ps1/test/scripts.py's scripts."""
import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scripts

LAYERS = ["text", "plane 0", "plane 1", "plane 2", "plane 3", "bitmap", "sprites"]


def host_frame(script, frame):
    """(224 x 320 x 3 levels of 5 bits, 224 x 320 layer bits, the sprites' lines)"""
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / "script.ssi").write_bytes(scripts.binary_of(*scripts.scripts()[script]))
        command = [scripts.ROOT / "build/bin/segasonic_ps1_headless", "--ps1-input", work / "script.ssi", "--frames",
                   frame + 1, "--video-dump", frame, "--video-dir", work, "--ps1-explain", frame, work / "made"]
        subprocess.run([str(part) for part in command], check=True, stdout=subprocess.DEVNULL)
        picture = levels(work / f"frame_{frame}.bmp")
        made = (work / "made").read_bytes()
    return picture, numpy.frombuffer(made[:224 * 320], numpy.uint8).reshape(224, 320), made[224 * 320:].decode().splitlines()


def levels(path):
    path = Path(path)
    if path.suffix == ".raw":
        words = numpy.fromfile(path, "<u2").reshape(224, 320)
        return numpy.stack([words & 31, words >> 5 & 31, words >> 10 & 31], axis=2).astype(int)
    picture = numpy.asarray(Image.open(path).convert("RGB")).astype(int) >> 3
    if picture.shape != (224, 320, 3):
        raise SystemExit(f"{path}: {picture.shape[1]} x {picture.shape[0]}, not 320 x 224")
    return picture


def sprites_at(lines, x, y):
    found = []
    for line in lines:
        words = line.split()
        x0, x1, y0, y1 = (int(words[n]) for n in (2, 3, 5, 6))
        left, right, top, bottom = (int(word) for word in words[-4:])
        if min(x0, x1) <= x <= max(x0, x1) and min(y0, y1) <= y <= max(y0, y1) and left <= x <= right and top <= y <= bottom:
            found.append(line)
    return found


def explain(good, made, lines, other, allow=0):
    """What differs, as lines of text; none when nothing does."""
    apart = numpy.abs(good - other).max(axis=2) > allow
    if not apart.any():
        return []
    rows, columns = numpy.nonzero(apart)
    y, x = int(rows[0]), int(columns[0])
    layers = [name for bit, name in enumerate(LAYERS) if made[y, x] >> bit & 1] or ["backdrop"]
    out = [f"{len(rows)} pixels differ, in x {columns.min()}-{columns.max()}, y {rows.min()}-{rows.max()}",
           f"first: x {x}, y {y}: host {tuple(good[y, x].tolist())}, here {tuple(other[y, x].tolist())}; made of "
           + ", ".join(layers)]
    if "sprites" in layers:
        out += ["  sprite " + line for line in reversed(sprites_at(lines, x, y))]
    out += [f"  {int((apart & (made >> bit & 1 == 1)).sum())} of them on {name}" for bit, name in enumerate(LAYERS)
            if (apart & (made >> bit & 1 == 1)).any()]
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("script")
    parser.add_argument("frame", type=int)
    parser.add_argument("picture")
    parser.add_argument("--save")
    parser.add_argument("--allow", type=int, default=0)
    options = parser.parse_args()
    good, made, lines = host_frame(options.script, options.frame)
    other = levels(options.picture)
    told = explain(good, made, lines, other, options.allow)
    print("\n".join(told) or "the same picture")
    if options.save:
        apart = (numpy.abs(good - other) * 8).clip(0, 255)
        Image.fromarray(numpy.concatenate([good * 8, other * 8, apart], axis=1).astype(numpy.uint8)).save(options.save)
    return 1 if told else 0


if __name__ == "__main__":
    sys.exit(main())
