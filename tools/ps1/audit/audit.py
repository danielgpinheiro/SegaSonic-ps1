#!/usr/bin/env python3
"""Compiles the game's C for the PS1's CPU (never links) and measures it: code, data, large
buffers, soft-float calls and stack frames, as the home version (SEGASONIC_CONSOLE). Needs no ROM. Usage: audit.py [--flags "..."] [--top N]"""
import argparse, concurrent.futures as cf, os, re, subprocess
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "build/ps1-audit"
PRE = "mipsel-none-elf-"
FLOAT = re.compile(r"^__(add|sub|mul|div|neg|eq|ne|lt|le|gt|ge|unord|cmp|float|fix|extend|trunc)\w*(sf|df)\w*$")

# The drawing threads: the PS1 has none
LEFT_OUT = {"picture_workers.c"}

def run(*a):
    return subprocess.run([str(x) for x in a], capture_output=True, text=True)

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--flags", default="-Os"); p.add_argument("--top", type=int, default=25)
    a = p.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    src = sorted(f for d in ("src", "console", "runtime/src") for f in (ROOT / d).rglob("*.c")
                 if f.name not in LEFT_OUT)
    inc = sorted({d for t in ("src", "console", "runtime") for d in [ROOT / t, *(ROOT / t).rglob("*")] if d.is_dir()})
    base = [PRE + "gcc", "-std=gnu11", "-march=mips1", "-mabi=32", "-EL", "-msoft-float", "-mno-abicalls",
            "-fno-pic", "-G0", "-ffreestanding", "-fno-common", "-ffunction-sections", "-fdata-sections",
            "-fstack-usage", "-w", "-DSEGASONIC_CONSOLE", '-DSEGASONIC_VERSION="audit"', *a.flags.split(), f"-I{ROOT/'tools/ps1/audit/include'}", *(f"-I{d}" for d in inc)]
    def one(f):
        o = OUT / (str(f.relative_to(ROOT)).replace("/", "__")[:-2] + ".o")
        o.unlink(missing_ok=True)
        r = run(*base, "-c", f, "-o", o)
        return f.relative_to(ROOT), o, r.returncode, next((l for l in r.stderr.splitlines() if "error" in l), "")
    with cf.ThreadPoolExecutor(min(6, os.cpu_count() or 2)) as ex:
        res = list(ex.map(one, src))
    bad = [(f, e) for f, _, c, e in res if c]
    parts = defaultdict(lambda: [0, 0, 0, 0]); files = []; big = []; floats = defaultdict(set); stack = []
    for f, o, c, _ in res:
        if c: continue
        t = [0, 0, 0, 0]
        for l in run(PRE + "size", "-A", o).stdout.splitlines():
            m = re.match(r"^(\.\S+)\s+(\d+)", l)
            if not m: continue
            k = {".text": 0, ".rodat": 1, ".data": 2, ".bss": 3}
            for s, i in k.items():
                if m[1].startswith(s): t[i] += int(m[2])
        files.append((sum(t[:3]), str(f), t))
        key = "/".join(f.parts[:2]) if f.parts[0] == "src" and len(f.parts) > 2 else str(f.parent)
        for i in range(4): parts[key][i] += t[i]
        for l in run(PRE + "nm", "-S", o).stdout.splitlines():
            w = l.split()
            if len(w) == 4 and w[2] in "bBdDrR" and int(w[1], 16) >= 8192: big.append((int(w[1], 16), w[2], w[3], str(f)))
            if len(w) == 2 and w[0] == "U" and FLOAT.match(w[1]): floats[str(f)].add(w[1])
        su = o.with_suffix(".su")
        for l in su.read_text().splitlines() if su.exists() else []:
            w = l.split("\t"); stack.append((int(w[1]), w[0].split(":")[-1], str(f), w[2]))
    print(f"flags {a.flags}; {len(src)} files, {len(bad)} did not compile")
    for f, e in bad: print("  NOT COMPILED", f, e[-150:])
    print(f"\n{'part':28}{'text':>10}{'rodata':>9}{'data':>9}{'bss':>10}")
    for k, t in sorted(parts.items()): print(f"{k:28}{t[0]:10}{t[1]:9}{t[2]:9}{t[3]:10}")
    s = [sum(t[i] for k, t in parts.items() if k.startswith("src")) for i in range(4)]
    print(f"{'all of src/':28}{s[0]:10}{s[1]:9}{s[2]:9}{s[3]:10}")
    print("\nlargest files (text rodata data bss)")
    for _, f, t in sorted(files, reverse=True)[:a.top]: print(f"  {f:44}", *t)
    print("\nobjects of 8 KB or more")
    for x in sorted(big, reverse=True): print("  %9d %s %-34s %s" % x)
    print("\nsoft-float calls")
    for f, n in sorted(floats.items()): print("  ", f, *sorted(n))
    print("\nlargest stack frames")
    for x in sorted(stack, reverse=True)[:15]: print("  %6d %-40s %s %s" % x)

main()
