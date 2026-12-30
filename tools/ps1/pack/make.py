#!/usr/bin/env python3
"""The PS1's data out of the game's assets, all of it with one command (make ps1-data): the program's data as linked blocks, the
sprites, the tiles, the sounds; then each checked against the original by a program of its own, and the disc's files with
their sizes against the budgets. It needs the host's build (make host) and the censuses of the tests: build/census
(tools/ps1/census/census.py run) and build/soundcensus (sound.py run), which it makes when they are not there."""
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import program

ROOT, OUT = program.ROOT, program.OUT


def run(name, command, **more):
    began = time.time()
    done = subprocess.run([str(part) for part in command], capture_output=True, text=True, stdin=subprocess.DEVNULL, **more)
    (OUT / f"{name}.log").write_text(done.stdout + done.stderr)
    if done.returncode:
        sys.exit(f"{name} failed:\n{(done.stdout + done.stderr)[-3000:]}")
    print(f"{name} ({time.time() - began:.0f} s): {(done.stdout.strip().splitlines() or ['done'])[-1][:200]}", flush=True)


def script(name):
    run(name, [sys.executable, HERE / f"{name}.py"])


def verify(name, arguments):
    made, source, more = OUT / f"verify_{name}", HERE / f"verify_{name}.c", ROOT / "ports/ps1/common/lz4_block.c"
    sources = [source] if name == "sounds" else [source, more]
    if not made.exists() or made.stat().st_mtime < max(path.stat().st_mtime for path in sources):
        subprocess.run(["cc", "-O2", "-Wall", *sources, "-lm", "-o", made], check=True)
    run(f"verify_{name}", [made, *arguments], cwd=OUT)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    if not list((ROOT / "build/census").glob("*.keys")):
        run("census", [sys.executable, ROOT / "tools/ps1/census/census.py", "run"])
    if not list((ROOT / "build/soundcensus").glob("*.ev")):
        run("census_sound", [sys.executable, ROOT / "tools/ps1/census/sound.py", "run"])
    run("scripts", [sys.executable, ROOT / "tools/ps1/test/scripts.py"])    # (the sounds are those heard in them too)
    script("blocks")    # (first: the others read the program's data as it leaves it)
    with ThreadPoolExecutor(3) as pool:
        list(pool.map(script, ("sprites", "sounds")))
    script("tiles")
    with ThreadPoolExecutor(3) as pool:
        for job in [pool.submit(verify, "sprites", ["graphics.bin", "sprites.dir", "sprites.bin"]),
                    pool.submit(verify, "tiles", ["graphics.bin", *sorted(p.name for p in OUT.glob("tiles_??.bin"))]),
                    pool.submit(verify, "sounds", ["sound_data.bin", "sound_check.txt", "sound_common.bin",
                                                   *sorted(p.name for p in OUT.glob("sound_??.bin"))])]:
            job.result()
    program.build.linked_logic()
    failed = subprocess.run([sys.executable, HERE / "layout.py"]).returncode
    return failed


if __name__ == "__main__":
    sys.exit(main())
