#!/usr/bin/env python3
"""Which stages reach each piece of the program's data by the tables that have an entry a stage, and which are common."""
import re
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import program

STAGES = 19    # (18 and one more record, which nothing plays: its pieces are some stage's or go to the common block)


def reach(starts):
    seen, todo = set(), list(starts)
    while todo:
        piece = todo.pop()
        if piece.address not in seen:
            seen.add(piece.address)
            todo += [target for target, _ in piece.pointers.values()]
    return seen


def split(order, tables):
    """{address: the set of stages, or None for the common ones}, and the tables with an entry a stage"""
    by_stage = {}
    for name, piece in tables.items():
        if piece.place is None and len(piece.data) == STAGES * 4 and name.startswith(("stage_", "object_group_spawns", "wall_spawns")):
            by_stage[name] = piece
    roots = [piece for name, piece in tables.items() if name not in by_stage and piece.address not in {p.address for p in by_stage.values()}]
    common = reach(roots)
    stages = defaultdict(set)
    for piece in by_stage.values():
        common.add(piece.address)
        for offset, (target, _) in piece.pointers.items():
            for address in reach([target]):
                stages[address].add(offset // 4)
    return {piece.address: None if piece.address in common else stages.get(piece.address, set()) for piece in order}, by_stage


if __name__ == "__main__":
    order, tables = program.pieces()
    of, by_stage = split(order, tables)
    names = [n for n, p in tables.items() if p.place is None and len(p.data) == 76 and n not in by_stage]
    print("19 entries, not taken by stage:", names)
    print("by stage:", len(by_stage), " ".join(by_stage))
    size = lambda chosen: sum(len(p.data) + 3 & ~3 for p in order if chosen(of[p.address]))
    print("common", size(lambda s: s is None), "unreached", size(lambda s: s == set()))
    for stage in range(STAGES):
        print(f"stage {stage:02X}: {size(lambda s: s and stage in s)}; alone {size(lambda s: s == {stage})}")
    print("in several:", size(lambda s: s and len(s) > 1))
    named = defaultdict(int)
    for name, piece in tables.items():
        if of[piece.address] is None:
            named[name] = len(piece.data)
    for name in sorted(named, key=named.get, reverse=True)[:70]:
        print(named[name], name, end="; ")
