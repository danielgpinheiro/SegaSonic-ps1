#!/usr/bin/env python3
"""Proves the regression tests: each problem of tests/ps1/regress/breaks.py is put back in a copy of the repository, its test has to fail there with its own
message (a test that itself breaks does not count), and to pass again without the problem.
  prove_regress.py [REG-018 ...] [--jobs 3] [--tier fast|full] [--first 0] [--keep]
The copies are git worktrees of HEAD with the tests and tools as they are here, in the workspace's work/worktrees/; build/ is cloned (no disk space of its
own). Nothing here is touched but build/regress/proof.json, the results by number. They are removed at the end (--keep leaves them for the next time)."""
import argparse
import json
import os
import re
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from queue import Empty, SimpleQueue
from threading import Lock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/ps1/regress"))
from breaks import BREAKS, EXE, FULL_BREAKS, HOST    # noqa: E402

WORKSPACE = ROOT.parents[1]
PROOF = ROOT / "build/regress/proof.json"
CLONED = ("bin", "ps1", "ps1pack", "ps1test", "ps1sim", "nugget", "check", "census", "soundcensus", "ps1sound")
said = Lock()


def sh(command, cwd, **env):
    done = subprocess.run([str(part) for part in command], cwd=cwd, capture_output=True, text=True, stdin=subprocess.DEVNULL, env={**os.environ, **env})
    return done.returncode, done.stdout + done.stderr


def copy(number):
    """the copy: laid out as the workspace, so that ../nugget and the emulators are found"""
    base = WORKSPACE / f"work/worktrees/segasonic-prove-{number}"
    here = base / "ports" / ROOT.name
    if not here.exists():
        here.parent.mkdir(parents=True, exist_ok=True)
        for path in (*WORKSPACE.iterdir(), *(WORKSPACE / "ports").iterdir()):
            link = base / path.relative_to(WORKSPACE)
            if path.name not in ("ports", "work", ".git", ROOT.name) and not link.is_symlink():
                link.symlink_to(path.resolve())
        code, text = sh(["git", "worktree", "add", "--detach", here, "HEAD"], ROOT)
        if code:
            sys.exit(text)
        for name in ("assets", "art", "rom"):
            if (ROOT / name).exists():
                (here / name).symlink_to(ROOT / name)
        for line in sh(["git", "submodule", "status"], ROOT)[1].splitlines():
            name = line.split()[1]
            (here / name).rmdir()
            sh(["cp", "-cRp", ROOT / name, here / name], ROOT)
            (here / name / ".git").unlink(missing_ok=True)
        (here / "build").mkdir()
        for name in CLONED:
            if (ROOT / "build" / name).exists():
                sh(["cp", "-cRp", ROOT / "build" / name, here / "build" / name], ROOT)
    else:
        sh(["git", "checkout", "-q", "--detach", sh(["git", "rev-parse", "HEAD"], ROOT)[1].strip()], here)
    for folder in ("tests/ps1/", "tools/ps1/"):
        sh(["rsync", "-a", "--delete", "--exclude", "__pycache__", f"{ROOT}/{folder}", f"{here}/{folder}"], ROOT)
    for step in (*HOST, *EXE):
        code, text = sh(step, here)
        if code:
            sys.exit(f"the copy does not build: {text[-1500:]}")
    return base, here


def remove(base, here):
    sh(["git", "worktree", "remove", "--force", here], ROOT)
    for path in (*(base / "ports").iterdir(), *base.iterdir()):
        if path.is_symlink():
            path.unlink()
    for path in (base / "ports", base):
        path.rmdir()


def test(here, number, tier, drawn):
    out = here / "build/regress/one.json"
    out.parent.mkdir(exist_ok=True)
    out.unlink(missing_ok=True)
    _, text = sh([sys.executable, "tools/ps1/regress.py", tier, "--no-build", "-k", f"REG-{number:03}", "--json", out], here, **({"REGRESS_DRAWN": drawn} if drawn else {}))
    if not out.exists():
        return "ERROR", text[-600:]
    rows = json.loads(out.read_text())
    bad = [row for row in rows if row["state"] not in ("PASS", "KNOWN")]
    return (bad or rows)[0]["state"], (bad or rows)[0]["note"]


def make(here, steps):
    for step in steps:
        code, text = sh(step, here)
        if code:
            return text.strip()[-600:]
    return ""


def prove(here, number, tier):
    one, began, kept = (BREAKS if tier == "fast" else FULL_BREAKS)[number], time.time(), {}
    for name, old, new in one.edits:
        path = here / name
        kept.setdefault(path, path.read_bytes())
        text = path.read_text()
        if text.count(old) != 1:
            for path, raw in kept.items():
                path.write_bytes(raw)
            return False, f"the break does not fit {name}: {old[:60]!r} is there {text.count(old)} times"
        path.write_text(text.replace(old, new))
    for name, of in one.data.items():
        path = here / name
        kept.setdefault(path, path.read_bytes())
        path.write_bytes(of(kept[path]))
    time.sleep(1.1)    # (some tools see whole seconds only)
    refused = make(here, one.steps)
    if refused:
        good = bool(one.stops and re.search(one.stops, refused))
        with_it = f"the build refuses it: {refused[-300:]}"
    else:
        state, with_it = test(here, number, tier, one.drawn)
        good = state == "FAIL" and "the test itself" not in with_it and "the build:" not in with_it
        if not good:
            with_it = f"{state} with the problem put back: {with_it}"
    for path, raw in kept.items():
        path.write_bytes(raw)
    time.sleep(1.1)
    if wrong := make(here, one.steps):
        return False, f"does not build again: {wrong}"
    state, without = test(here, number, tier, one.drawn)
    if state not in ("PASS", "KNOWN"):    # (KNOWN: listed as open, and no worse than it was)
        return False, f"{with_it}\n    and without the problem: {state} {without}"
    return good, f"{with_it} ({time.time() - began:.0f} s)"


def main():
    asked = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    asked.add_argument("numbers", nargs="*")
    asked.add_argument("--jobs", type=int, default=3)
    asked.add_argument("--tier", choices=("fast", "full"), default="fast")
    asked.add_argument("--first", type=int, default=0, help="the first copy's number, for a second one of these at the same time")
    asked.add_argument("--keep", action="store_true")
    asked = asked.parse_args()
    if asked.tier == "fast":
        import fast    # noqa: F401
    else:
        import full    # noqa: F401
    import lib
    there = {int(one.number[4:]) for one in lib.TESTS if one.tier == asked.tier}
    numbers = [int(one.removeprefix("REG-")) for one in asked.numbers] or sorted(there & set(BREAKS if asked.tier == "fast" else FULL_BREAKS))
    queue = SimpleQueue()
    for number in numbers:
        queue.put(number)
    results = {}

    def work(index):
        base, here = copy(asked.first + index)
        try:
            while True:
                try:
                    number = queue.get_nowait()
                except Empty:
                    return
                good, text = prove(here, number, asked.tier)
                with said:
                    results[f"REG-{number:03}{' full' if asked.tier == 'full' else ''}"] = {"proven": good, "how": text.replace(str(here), "").replace(str(ROOT), "")}
                    print(f"{'PROVEN  ' if good else 'UNPROVEN'} REG-{number:03}: {text}", flush=True)
        finally:
            if not asked.keep:
                remove(base, here)

    with ThreadPoolExecutor(asked.jobs) as pool:
        for job in [pool.submit(work, index) for index in range(min(asked.jobs, len(numbers)))]:
            job.result()
    PROOF.parent.mkdir(parents=True, exist_ok=True)
    before = json.loads(PROOF.read_text()) if PROOF.exists() else {}
    PROOF.write_text(json.dumps({**before, **results}, indent=1, sort_keys=True))
    bad = [name for name, one in results.items() if not one["proven"]]
    print(f"{len(results) - len(bad)} of {len(results)} proven{': not ' + ', '.join(sorted(bad)) if bad else ''}")
    return bool(bad)


if __name__ == "__main__":
    sys.exit(main())
