#!/usr/bin/env python3
"""Looks for the game's data in every file of every commit, on every branch and tag. The ROM set, the assets made from it, and the PS1's
packed data are cut in pieces of 24 bytes; a file of the history that has one of them at any place is named, but for pieces of few different
values or of plain letters, which anything may have. The hexadecimal numbers of a text are read as bytes too. Pictures are listed: what they show is for a person to say.
Usage: check_history.py [--since COMMIT]     (needs rom/, assets/ and build/ps1pack)"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
PIECE = 24
PICTURES = (b"\x89PNG", b"\xff\xd8\xff", b"GIF8", b"BM", b"RIFF")


def git(*what, data=None):
    return subprocess.run(["git", "-C", ROOT, *what], input=data, capture_output=True, check=True).stdout


def words(data, at=0, step=1):
    """the 8 bytes at each place as a number"""
    raw = np.frombuffer(data, np.uint8)[at:]
    if len(raw) < 8:
        return np.zeros(0, np.uint64)
    return np.lib.stride_tricks.sliding_window_view(raw, 8)[::step].copy().view("<u8").ravel()


def varied(found):
    """which of the numbers have five different bytes or more, and are not plain letters (the alphabet, a name)"""
    parts = np.sort(found.view(np.uint8).reshape(-1, 8), 1)
    return ((np.diff(parts, axis=1) != 0).sum(1) >= 4) & ((parts[:, 0] < 32) | (parts[:, -1] > 126))


def known():
    """every 8th place's number of the game's files; and of the sets with their bytes in twos and fours, as the board reads them"""
    pieces = []
    files = [path for path in (ROOT / "rom").iterdir() if ".ic" in path.name] + [path for path in (ROOT / "assets").rglob("*") if path.suffix in (".png", ".wav", ".mid")] + [
        path for path in (ROOT / "build/ps1pack").rglob("*") if path.suffix.lower() == ".bin"]
    for path in files:
        found = words(path.read_bytes(), 0, 8)
        pieces.append(np.unique(found[varied(found)]))
    return np.unique(np.concatenate(pieces)), len(files)


def hits(data, pieces):
    """places where three numbers in a row are the game's"""
    found = words(data)
    if len(found) < PIECE:
        return []
    place = np.minimum(np.searchsorted(pieces, found), len(pieces) - 1)
    same = pieces[place] == found
    return np.nonzero(same[:-16] & same[8:-8] & same[16:])[0]


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--since", help="only what this commit does not have yet")
    asked = asked.parse_args()
    pieces, files = known()
    # (the check itself: a file of the set, moved by a few bytes, has to be found)
    sample = next(path for path in sorted((ROOT / "rom").glob("*.ic*"))).read_bytes()[4096:12288]
    if not len(hits(b"abc" + sample, pieces)):
        sys.exit("a piece of the ROM set was not found: the check does not work")
    names = {}
    for line in git("rev-list", "--objects", "--all", *(("--not", asked.since) if asked.since else ())).decode(errors="replace").splitlines():
        name, _, path = line.partition(" ")
        names[name] = path
    kinds = git("cat-file", "--batch-check=%(objectname) %(objecttype) %(objectsize)", data="\n".join(names).encode()).decode().split("\n")
    blobs = [line.split()[0] for line in kinds if " blob " in line]
    stream, at, wrong, pictures, bytes_seen = git("cat-file", "--batch", data="\n".join(blobs).encode()), 0, 0, [], 0
    for name in blobs:
        end = stream.index(b"\n", at)
        size = int(stream[at:end].split()[2])
        data = stream[end + 1:end + 1 + size]
        at = end + 2 + size
        bytes_seen += size
        if data.startswith(PICTURES):
            pictures.append(names[name])
        places = hits(data, pieces)
        how = "as it is"
        if not len(places) and b"\0" not in data[:4096]:
            numbers = b"".join(bytes.fromhex(one.decode()) for one in re.findall(rb"(?:0x|\\x|\b)([0-9A-Fa-f]{2})\b", data))
            wide = [np.array([int(one, 16) for one in re.findall(rb"0x([0-9A-Fa-f]{3,4})\b", data)], order).tobytes() for order in ("<u2", ">u2")]
            for form, one in (("as bytes", numbers), ("as words", wide[0]), ("as words", wide[1])):
                if len(places := hits(one, pieces)):
                    how = form
                    break
        if len(places):
            wrong += 1
            print(f"{names[name]} ({name[:10]}): {len(places)} pieces of the game's data {how}, the first at {places[0]}")
    print(f"{len(blobs)} files of the history, {bytes_seen >> 20} MB, against {len(pieces)} pieces of {files} files of the game: {wrong} have some of it")
    print(f"{len(set(pictures))} pictures and sounds: {', '.join(sorted(set(pictures))[:60])}")
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
