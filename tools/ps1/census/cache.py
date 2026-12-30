#!/usr/bin/env python3
"""Plays the recorded sprite traces through a VRAM cache of whole frames (least recently used out first, by bytes) and gives
what each stage must unpack. 'late': the share of frames over the budget, spread: the same when misses may be unpacked up
to 8 frames early (a perfect prediction). Usage: cache.py [KB ...]"""
import sys
from collections import OrderedDict, defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parent))
import codecs_ps1 as cd
ROOT = Path(__file__).resolve().parents[3]; OUT = ROOT / "build/census"
BUDGET = 5 * 1024    # bytes a frame: 21.4 cycles each is a fifth of the frame

def script(job):
    f, sizes = job
    n = len((OUT / "stage_09.fields").read_text().split())
    d = np.fromfile(f, np.uint32).reshape(-1, n)
    ks = [l.split() for l in f.with_suffix(".keys").read_text().splitlines()]
    size = [int(k[6]) for k in ks]; packed = [cd.PACKED[tuple(k[1:6])] for k in ks]
    t = (np.fromfile(f.with_suffix(".trace"), np.uint32)); ends = np.flatnonzero(t == 0xFFFFFFFF)
    ids = (t & 0xFFFF).tolist()
    miss = np.zeros((len(sizes), len(d)), np.int32)
    for i, room in enumerate(sizes):
        cache, held, at = OrderedDict(), 0, 0
        for fr in range(len(d)):
            e = ends[fr]
            for k in ids[at:e]:
                if k in cache: cache.move_to_end(k)
                else:
                    cache[k] = 1; held += size[k]; miss[i, fr] += size[k]
            at = e + 1
            while held > room * 1024: k, _ = cache.popitem(False); held -= size[k]
    play = np.isin(d[:, 3], (4, 5, 6)); stage = np.where(play, d[:, 1], 0x100 + d[:, 3])
    used = defaultdict(set)
    at = 0
    for fr in range(len(d)):
        used[int(stage[fr])].update(ids[at:ends[fr]]); at = ends[fr] + 1
    whole = {s: (sum(packed[k] for k in v), sum(size[k] for k in v)) for s, v in used.items()}
    return stage, miss, whole, {s: {tuple(ks[k][1:6]) for k in v} for s, v in used.items()}

if __name__ == "__main__":
    sizes = [int(x) for x in sys.argv[1:]] or [200, 340]
    fs = [f for f in sorted(OUT.glob("*.frames")) if not any(m in f.stem for m in cd.MADE_UP)]
    fs.sort(key=lambda f: -f.stat().st_size)
    with ProcessPoolExecutor(6) as pool: res = list(pool.map(script, [(f, sizes) for f in fs]))
    print("| Stage | Packed KB, most in a script | Packed KB, all scripts | " + " | ".join(f"{r} KB: missed KB 99 % / max, frames over 5 KB, the same spread" for r in sizes) + " |")
    print("|---|---|---|" + "---|" * len(sizes))
    for s in sorted({int(x) for r in res for x in np.unique(r[0])}):
        most = max(r[2].get(s, (0, 0))[0] for r in res); every = set().union(*(r[3].get(s, set()) for r in res))
        row = f"| {s:02X} | {most / 1024:.0f} | {sum(cd.PACKED[k] for k in every) / 1024:.0f} |"
        for i in range(len(sizes)):
            m = []; early = []
            for st, miss, *_ in res:
                # a backlog run backwards: what a frame cannot take goes to the ones before it
                v = miss[i]; late = np.zeros(len(v), bool); carry = 0; run = 0
                for fr in range(len(v) - 1, -1, -1):
                    carry = carry + int(v[fr]); left = max(0, carry - BUDGET)
                    run = run + 1 if left else 0; carry = left
                    if run > 8: late[fr] = True; carry = 0; run = 0
                m.append(v[st == s]); early.append(late[st == s])
            m, early = np.concatenate(m), np.concatenate(early)
            row += f" {np.percentile(m, 99) / 1024:.1f} / {m.max() / 1024:.0f}, {100 * np.mean(m > BUDGET):.2f} %, {100 * np.mean(early):.2f} % |"
        print(row)
