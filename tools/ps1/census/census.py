#!/usr/bin/env python3
"""Graphics census of the PS1 port: plays the control scripts with sonic_game_headless --ps1-census and sums up what
each stage asks for. Usage: census.py run [--jobs N] [--bin DIR] | report   (results in build/census, never in git)"""
import argparse, subprocess, sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "build/census"
# scripts that set the state by hand to reach unused code: not what a game asks for
MADE_UP = ("poked", "pokes", "crafted", "dead_", "unspawned", "variants", "test_mode")
NAMES = {0x03: "Trap Tower", 0x04: "Landslide Limbo", 0x08: "Volcanic Vault", 0x09: "Icy Isle", 0x0A: "Desert Dodge", 0x10: "Wild Water Way"}

def run(a):
    OUT.mkdir(parents=True, exist_ok=True)
    scripts = sorted((ROOT / "tests/controls").glob("*.txt"))
    def one(s):
        r = subprocess.run([a.bin / "sonic_game_headless", "--assets", ROOT / "build/bin/segasonic.assets", "--script", s,
                            "--ps1-census", OUT / s.stem], capture_output=True, text=True)
        return s.stem if r.returncode else None
    with ThreadPoolExecutor(a.jobs) as pool:
        bad = [n for n in pool.map(one, scripts) if n]
    print(len(scripts) - len(bad), "scripts,", len(bad), "failed", *bad)
    return bool(bad)

def report(_):
    fields = (OUT / "stage_09.fields").read_text().split()
    c = {n: i for i, n in enumerate(fields)}
    rows, total, tiles = defaultdict(list), defaultdict(dict), defaultdict(set)
    for f in sorted(OUT.glob("*.frames")):
        if any(m in f.stem for m in MADE_UP): continue
        d = np.fromfile(f, np.uint32).reshape(-1, len(fields))
        # the count of players, 1 at least; stages only while the game or a demo runs
        play = np.isin(d[:, c["system_mode"]], (4, 5, 6))
        key = np.where(play, d[:, c["stage"]], 0x100 + d[:, c["system_mode"]])
        k = [l.split() for l in f.with_suffix(".keys").read_text().splitlines()]
        size = np.array([int(x[6]) for x in k] or [0]); ident = [tuple(x[1:6]) for x in k]
        t = np.fromfile(f.with_suffix(".trace"), np.uint32); ends = np.flatnonzero(t == 0xFFFFFFFF)
        # the lists that went out before the first counted frame stay out of step by none: one list a frame
        frame_of = np.searchsorted(ends, np.arange(len(t)))
        real = (t != 0xFFFFFFFF) & (frame_of < len(d))
        for s in np.unique(key):
            m = key == s
            for p in (1, 2, 3):
                mm = m & (np.clip(d[:, c["players"]], 1, 3) == p)
                if mm.any(): rows[int(s), p].append(d[mm])
            used = np.unique(t[real & m[np.minimum(frame_of, len(d) - 1)]] & 0xFFFF)
            for u in used: total[int(s)][ident[u]] = int(size[u])
        x = np.fromfile(f.with_suffix(".tiles"), np.uint32)
        for v in np.unique(x):
            sm = int(v) >> 24; tiles[int(v) >> 16 & 0xFF if sm in (4, 5, 6) else 0x100 + sm].add(int(v) & 0xFFFF)
    q = lambda d, n, p=100: float(np.percentile(d[:, c[n]], p))
    kb = lambda v: f"{v / 1024:.0f}"
    print("Sprites, trimmed 4-bit (8-bit as they are), KB; frames counted\n")
    print("| Stage | Pl | Frames | On screen 95 % / max | 1 s 95 % / max | 5 s 95 % / max | New in a frame 99 % / max | Whole stage | Sprites 95 % / max |")
    print("|---|---|---|---|---|---|---|---|---|")
    J = {k: np.concatenate(v) for k, v in rows.items()}
    label = lambda s: f"{s:02X} {NAMES.get(s, '')}".strip() if s < 0x100 else f"mode {s - 0x100}"
    for (s, p), d in sorted(J.items()):
        print(f"| {label(s)} | {p} | {len(d)} | {kb(q(d,'unique_bytes',95))} / {kb(q(d,'unique_bytes'))} | {kb(q(d,'win_60',95))} / {kb(q(d,'win_60'))} "
              f"| {kb(q(d,'win_300',95))} / {kb(q(d,'win_300'))} | {kb(q(d,'new_60',99))} / {kb(q(d,'new_60'))} | {kb(sum(total[s].values()))} | {q(d,'shown',95):.0f} / {q(d,'shown'):.0f} |")
    A = defaultdict(list)
    for (s, p), d in J.items(): A[s].append(d)
    A = {s: np.concatenate(v) for s, v in A.items()}
    print("\nTiles, planes and effects (tiles 128 bytes each; shares are of the frames)\n")
    print("| Stage | Tiles on screen max | 1 s max | Whole stage (KB) | Colour rows max | Colours changed 95 % / max | Zoomed plane | Line scroll strips 95 % / max | Row select | Line window | Bitmap | Bitmap words changed 95 % / max |")
    print("|---|---|---|---|---|---|---|---|---|---|---|---|")
    pc = lambda v: f"{100 * np.mean(v):.0f} %"
    for s, d in sorted(A.items()):
        st = np.maximum(d[:, c["strips_2"]], d[:, c["strips_3"]])
        print(f"| {label(s)} | {q(d,'tiles'):.0f} | {q(d,'tiles_60'):.0f} | {len(tiles[s])} ({len(tiles[s]) / 8:.0f}) | {q(d,'colour_rows'):.0f} | {q(d,'colours_changed',95):.0f} / {q(d,'colours_changed'):.0f} "
              f"| {pc(d[:, c['zoom_planes']] > 0)} | {np.percentile(st, 95):.0f} / {st.max()} | {pc(d[:, c['row_select']] > 0)} | {pc(d[:, c['line_window']] > 0)} | {pc(d[:, c['bitmap']] > 0)} | {q(d,'bitmap_changed',95):.0f} / {q(d,'bitmap_changed'):.0f} |")
    D = np.concatenate(list(A.values()))
    print(f"\nAll {len(D)} frames, share with at least one / most in a frame:\n")
    for n in ("zoomed", "flip_x", "flip_y", "bits8", "indirect", "shadow", "opaque", "outside", "from_ram", "blend", "blend_factor", "offsets", "windowed", "wide", "text_cells"):
        v = D[:, c[n]]; print(f"- {n}: {100 * np.mean(v > 0):.2f} % / {v.max()}")
    print(f"- list_top: 95 % {q(D,'list_top',95):.0f}, max {q(D,'list_top'):.0f} of 8192 entries; sprite_pixels: 95 % {q(D,'sprite_pixels',95):.0f}, max {q(D,'sprite_pixels'):.0f} (screen 71,680)")
    print(f"- blend_factor values: {dict(zip(*[x.tolist() for x in np.unique(D[:, c['blend_factor']], return_counts=True)]))}; blend layers: {dict(zip(*[x.tolist() for x in np.unique(D[:, c['blend']], return_counts=True)]))}")
    return 0

p = argparse.ArgumentParser(); p.add_argument("what", choices=("run", "report")); p.add_argument("--jobs", type=int, default=4)
p.add_argument("--bin", type=Path, default=ROOT / "build/bin"); a = p.parse_args(); sys.exit(run(a) if a.what == "run" else report(a))
