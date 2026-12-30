#!/usr/bin/env python3
"""Sound census: samples and patches by stage from the logs of --sound-events (build/soundcensus/*.ev).
Sizes are SPU ADPCM (16 bytes for 28 samples). Usage: sound.py run | report"""
import subprocess, sys
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path
import numpy as np
ROOT = Path(__file__).resolve().parents[3]; EV = ROOT / "build/soundcensus"; CE = ROOT / "build/census"

def script(f):
    n = len((CE / "stage_09.fields").read_text().split())
    d = np.fromfile(CE / (f.stem + ".frames"), np.uint32).reshape(-1, n)
    st = np.where(np.isin(d[:, 3], (4, 5, 6)), d[:, 1], 0x100 + d[:, 3])
    samples, patches, rates, songs = defaultdict(set), defaultdict(set), defaultdict(set), defaultdict(set)
    on_s, on_y, load, best, bs, by = set(), set(), {}, 0, 0, 0
    for l in f.open():
        p = l.split()
        if l[0] == "#" or len(p) < 4: continue
        s = int(st[min(int(p[0]), len(st) - 1)]); e = p[3]; a = p[4:]
        if e == "sampled_load": samples[s].add(int(a[1], 16)); load[a[0]] = int(a[1], 16)
        elif e in ("sampled_pitch", "sampled_retune"):
            if a[0] in load: rates[load[a[0]]].add(int(a[1], 16))
        elif e == "sampled_note_on": on_s.add(a[0])
        elif e in ("sampled_note_off", "sampled_cut"): on_s.discard(a[0])
        elif e == "synth_note_on": patches[s].add(int(a[2], 16)); on_y.add(a[0])
        elif e == "synth_note_off": on_y.discard(a[0])
        elif e == "request": songs[s].add(tuple(a))
        best, bs, by = max(best, len(on_s) + len(on_y)), max(bs, len(on_s)), max(by, len(on_y))
    return samples, patches, rates, songs, best, bs, by

MADE_UP = ("poked", "pokes", "crafted", "dead_", "unspawned", "variants", "test_mode")

def run(program):
    EV.mkdir(parents=True, exist_ok=True)
    scripts = [f for f in sorted((ROOT / "tests/controls").glob("*.txt")) if not any(m in f.stem for m in MADE_UP)]
    for old in EV.glob("*.ev"): old.unlink()
    def one(f):
        r = subprocess.run([program, "--assets", ROOT / "build/bin/segasonic.assets", "--script", f, "--sound-events", EV / (f.stem + ".ev")], capture_output=True)
        return f.stem if r.returncode or not (EV / (f.stem + ".ev")).exists() else None
    with ThreadPoolExecutor(5) as pool: bad = [n for n in pool.map(one, scripts) if n]
    print(len(scripts) - len(bad), "of", len(scripts), "scripts logged", *bad); return bool(bad)

def lengths():
    files = sorted((ROOT / "assets/sound/samples").glob("*")); return files

if __name__ == "__main__":
    if sys.argv[1:2] == ["run"]: sys.exit(run(ROOT / "build/bin/sonic_game_headless"))
    fs = sorted(EV.glob("*.ev"))
    with ProcessPoolExecutor(6) as pool: res = list(pool.map(script, fs))
    S, P, R, Q = (defaultdict(set) for _ in range(4))
    for r in res:
        for a, b in zip((S, P, R, Q), r[:4]):
            for k, v in b.items(): a[k] |= v
    print(len(fs), "scripts; most voices with a note held: all", max(r[4] for r in res), "sampled", max(r[5] for r in res), "synth", max(r[6] for r in res))
    fl = lengths(); print(len(fl), "sample files, e.g.", [x.name for x in fl[:4]], [x.stat().st_size for x in fl[:4]])
    import wave
    size = {}
    for x in fl:
        if x.suffix == ".wav":
            w = wave.open(str(x)); num = x.stem.split("_")[-1]; size[x.stem] = w.getnframes()
    print("samples in all:", sum(size.values()), "bytes of 8 bit ->", sum(-(-v // 28) * 16 for v in size.values()) // 1024, "KB of ADPCM")
    order = sorted(size); print(order[:5], order[-3:])
    def adpcm(k): return sum(-(-size[order[i]] // 28) * 16 for i in k if i < len(order))
    synth = defaultdict(int)
    for x in (ROOT / "assets/sound/synth").glob("*.wav"): synth[int(x.stem.split("_")[1], 16)] += -(-wave.open(str(x)).getnframes() // 28) * 16
    print("all patches", sum(synth.values()) // 1024, "KB; used but with no sample of their number:", sorted(set().union(*P.values()) - synth.keys()))
    for s in sorted(S.keys() | P.keys()):
        print(f"{s:02X} samples {len(S[s]):3} = {adpcm(S[s]) / 1024:6.0f} KB ADPCM; patches {len(P[s]):2} = {sum(synth[k] for k in P[s]) / 1024:4.0f} KB; requests {len(Q[s])}")
    rate = {k: max(v) * 32552 / 2048 for k, v in R.items()}
    print("top rate of a sample (Hz):", sorted(((round(v), k) for k, v in rate.items()), reverse=True)[:6], "used", len(set().union(*S.values())), "of 175")
