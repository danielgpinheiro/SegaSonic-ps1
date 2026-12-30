#!/usr/bin/env python3
"""Compares what logic.elf wrote with the reference's compact states. Usage: compare.py SCRIPT [FILE]"""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]


def rows(path):
    data = Path(path).read_bytes()
    return list(struct.iter_unpack("<7I", data))


def first_apart(name, made):
    """None, or (frame, the parts that differ)."""
    reference = (ROOT / "build/ps1test/reference" / f"{name}.compact").read_text().split("\n")
    for frame, row in enumerate(made):
        wanted = [int(word, 16) for word in reference[frame].split()]
        if list(row[:4]) != wanted:
            return frame, [part for part, a, b in zip(("objects", "players", "rest"), row[1:4], wanted[1:]) if a != b]
    return None


if __name__ == "__main__":
    name = sys.argv[1]
    made = rows(sys.argv[2] if len(sys.argv) > 2 else ROOT / "build/ps1sim" / f"{name}.bin")
    if not made:
        sys.exit(f"{name}: no frames")
    apart = first_apart(name, made)
    costs = sorted(row[4] for row in made)
    print(f"{name}: {len(made)} frames, {'the same' if apart is None else f'apart from frame {apart[0]}: ' + ', '.join(apart[1])}; "
          f"cycles median {costs[len(costs) // 2]}, 95 % {costs[len(costs) * 95 // 100]}, most {costs[-1]}")
