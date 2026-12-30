#!/usr/bin/env python3
"""The regression tests of docs/ps1/REGRESSIONS.md, one a problem that was found once.
  regress.py fast [-k REG-018 ...]    what needs no emulator (make test-fast)
  regress.py full [-k REG-018 ...]    that, and the program in the emulators (make test-full)
  --no-build                          the programs as they are; --json FILE: the results for another program
PASS; FAIL: the problem is back; KNOWN: a problem that is listed as open, still there; SKIPPED: what it needs is not there, it says nothing.
Exit 0 only when none fails and none was left out for a build that failed."""
import argparse
import json
import subprocess
import sys
import time
import traceback
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests/ps1/regress"))
import lib


def build(what):
    """'' or what went wrong"""
    for command in what:
        done = subprocess.run([str(part) for part in command], cwd=ROOT, capture_output=True, text=True, stdin=subprocess.DEVNULL)
        if done.returncode:
            return f"{' '.join(str(part) for part in command[-2:])}: {(done.stdout + done.stderr).strip()[-700:]}"
    return ""


def play(test):
    began = time.time()
    try:
        note = test.run() or ""
        state = "PASS"
        if test.known:
            note = f"listed as open, and it passes: look at the entry. {note}"
    except lib.Skipped as why:
        state, note = "SKIPPED", str(why)
    except lib.Failed as why:
        state, note = "KNOWN" if test.known else "FAIL", f"{test.number} failed: {test.symptom}: {why}"
    except (Exception, SystemExit) as error:    # (a broken test is no pass)
        last = traceback.extract_tb(error.__traceback__)[-1]
        state, note = "FAIL", f"{test.number} failed: {test.symptom}: the test itself: {error!r} ({Path(last.filename).name}:{last.lineno})"
    return state, note, time.time() - began


def main():
    asked = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    asked.add_argument("tier", choices=("fast", "full"))
    asked.add_argument("-k", nargs="+", metavar="REG", help="only these")
    asked.add_argument("--no-build", action="store_true")
    asked.add_argument("--json", type=Path)
    asked.add_argument("--jobs", type=int, default=8)
    asked = asked.parse_args()
    began = time.time()
    import fast    # noqa: F401
    if asked.tier == "full":
        import full    # noqa: F401
    tests = [test for test in lib.TESTS if not asked.k or test.number in asked.k or test.name.split()[1] in asked.k]
    if not tests:
        sys.exit("no such test")
    results = []
    if not asked.no_build:
        missing = "" if lib.ASSETS.exists() else "build/bin/segasonic.assets is not there: docs/ps1/BUILD.md says how it is made from your ROM set"
        steps = [["make", "-s", "host"]] if lib.ASSETS.exists() else []
        if (lib.PACK / "disc").exists() and lib.ASSETS.exists():
            steps += [[sys.executable, "tools/ps1/exe/make.py", "release"], [sys.executable, "tools/ps1/exe/make.py", "test", "--script"]]
        else:
            missing = missing or "build/ps1pack is not there: make ps1-data"
        if missing:
            print(f"without the game's data most tests are SKIPPED: {missing}")
        if wrong := build(steps):
            print(f"FAIL     the build: {wrong}")
            results.append(("build", "FAIL", wrong, time.time() - began))
        print(f"built in {time.time() - began:.0f} s", flush=True)
    if not results:
        with ThreadPoolExecutor(asked.jobs) as pool:
            quick = [test for test in tests if test.tier == "fast"]
            for test, (state, note, took) in zip(quick, pool.map(play, quick)):
                results.append((test.name, state, note, took))
                print(f"{state:8} {test.name}{f': {note}' if note else ''}", flush=True)
        emulated = [test for test in tests if test.tier == "full"]
        if emulated:
            for test, (state, note, took) in full.played(emulated, play):
                results.append((test.name, state, note, took))
                print(f"{state:8} {test.name}{f': {note}' if note else ''}", flush=True)
    count = {state: sum(1 for one in results if one[1] == state) for state in ("PASS", "FAIL", "KNOWN", "SKIPPED")}
    print(f"{asked.tier}: {count['PASS']} passed, {count['FAIL']} failed, {count['KNOWN']} known, {count['SKIPPED']} skipped, {time.time() - began:.0f} s")
    if asked.json:
        asked.json.write_text(json.dumps([dict(zip(("test", "state", "note", "seconds"), one)) for one in results], indent=1))
    return count["FAIL"] != 0


if __name__ == "__main__":
    sys.exit(main())
