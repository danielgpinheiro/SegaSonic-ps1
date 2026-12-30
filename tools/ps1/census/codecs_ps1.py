#!/usr/bin/env python3
"""Tries simple codecs on every sprite frame the census saw, each frame on its own, trimmed and in the PS1's pixel order.
Usage: codecs_ps1.py   (needs build/census from census.py and Homebrew's liblz4)"""
import ctypes, sys, zlib
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import numpy as np
import sonic_rom
ROOT = Path(__file__).resolve().parents[3]
MADE_UP = ("poked", "pokes", "crafted", "dead_", "unspawned", "variants", "test_mode")
lz4 = ctypes.CDLL("/opt/homebrew/lib/liblz4.dylib")

def graphics():
    """the sprite ROM's 32-bit words as the game's pack has them"""
    pack = (ROOT / "build/bin/segasonic.assets").read_bytes()
    from struct import unpack_from
    _, version, _, _, entries, *_ = unpack_from("<4sHHIIIII", pack)
    assert version == 4
    at, out = 28, bytearray(0x1000000); last = 0
    sizes = defaultdict(int)
    for _ in range(entries):
        kind, region, length, place, size = unpack_from("<BBHII", pack, at); at += 12 + length
        if kind == 1: data = bytes([pack[at]]) * size; at += 1
        else: data = pack[at:at + size]; at += size
        sizes[region] += size
        if region == 2: out[place:place + size] = data
    return bytes(out)

def frame(rom, key):
    addr, words, rows, bits, opaque = int(key[0], 16), int(key[1]), int(key[2]), int(key[3]), key[4] == "1"
    raw = np.frombuffer(rom, np.uint8, words * rows * 4, addr * 4).reshape(rows, words * 4)
    if bits == 4: pix = np.stack([raw >> 4, raw & 15], 2).reshape(rows, -1).copy()
    else: pix = raw.copy()
    each = 32 // bits; end = (1 << bits) - 1
    if not opaque:
        for y in range(rows):
            stop = np.flatnonzero(pix[y, each - 1::each] == end)
            if len(stop): pix[y, (stop[0] + 1) * each:] = 0
        for e in (0, each - 1): v = pix[:, e::each]; v[v == end] = 0
    ys, xs = np.flatnonzero(pix.any(1)), np.flatnonzero(pix.any(0))
    if not len(ys): return b"", 0
    pix = pix[ys[0]:ys[-1] + 1, xs[0]:xs[-1] + 1]
    per = 16 // bits; pix = np.pad(pix, ((0, 0), (0, -pix.shape[1] % per)))
    b = (pix[:, 0::2] | pix[:, 1::2] << 4) if bits == 4 else pix
    return b.astype(np.uint8).tobytes(), b.shape[1]

def packbits(d):
    out = i = 0; n = len(d)
    while i < n:
        r = 1
        while i + r < n and r < 128 and d[i + r] == d[i]: r += 1
        if r >= 3 or i + r == n and r > 1: out += 2; i += r; continue
        j = i
        while j < n and j - i < 128 and not (j + 2 < n and d[j] == d[j + 1] == d[j + 2]): j += 1
        out += 1 + j - i; i = j
    return out

def spans(d, width):
    """each row: halfwords skipped and copied, no other packing: the fastest to unpack"""
    h = np.frombuffer(d, np.uint16).reshape(-1, width // 2); out = 0
    for r in h:
        full = r != 0; out += 2 * int(full.sum()) + 1 + 2 * int((np.diff(np.concatenate(([0], full.view(np.int8), [0]))) == 1).sum())
    return out

def l4(d):
    room = ctypes.create_string_buffer(len(d) * 2 + 64)
    return lz4.LZ4_compress_HC(d, room, len(d), len(room), 12)

rom = None
def work(keys):
    global rom
    rom = rom or graphics(); out = []
    for k in keys:
        d, w = frame(rom, k)
        out.append((k, len(d), hash(d), packbits(d) if d else 0, spans(d, w) if d else 0, min(l4(d), len(d)) if d else 0, min(len(zlib.compress(d, 9)) - 6, len(d)) if d else 0))
    return out

def packed_sizes():
    """LZ4 size of every frame, kept in build/census/packed.txt"""
    path = ROOT / "build/census/packed.txt"
    return {tuple(p[:5]): int(p[5]) for p in map(str.split, path.read_text().splitlines())} if path.exists() else {}

PACKED = packed_sizes()

if __name__ == "__main__":
    keys = {}
    for f in (ROOT / "build/census").glob("*.keys"):
        if not any(m in f.stem for m in MADE_UP):
            for l in f.read_text().splitlines(): p = l.split(); keys[tuple(p[1:6])] = int(p[6])
    ks = sorted(keys); parts = [ks[i::64] for i in range(64)]
    with ProcessPoolExecutor(4) as pool: res = [r for part in pool.map(work, parts) for r in part]
    (ROOT / "build/census/packed.txt").write_text("".join(" ".join(r[0]) + f" {r[5]}\n" for r in res))
    bad = [r for r in res if r[1] != keys[r[0]]]
    print(len(res), "frames;", len(bad), "whose size is not the census's", bad[:3])
    tot = [sum(r[i] for r in res) for i in range(1, 7) if i != 2]
    for n, v in zip(("trimmed", "PackBits", "row spans", "LZ4 HC", "deflate (bound)"), tot): print(f"{n:18}{v / 1024:9.0f} KB  {100 * v / tot[0]:5.1f} %")
    print("largest frames (trimmed, LZ4):", sorted(((r[1], r[5], r[0][0]) for r in res), reverse=True)[:6])
