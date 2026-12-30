#!/usr/bin/env python3
"""Plays the scripts on the host's program built with clang's address and undefined-behaviour checks. Usage: sanitized.py [SCRIPT ...]
A line for each place found, and how many scripts met it. Exit 1 when a script ended before its end."""
import collections
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT, NAME, SCRIPTS = ROOT / "build/sanitized", "segasonic_ps1_headless", ROOT / "build/ps1test/scripts"


def main():
    subprocess.run(["cmake", "-S", ROOT, "-B", OUT, "-DCMAKE_BUILD_TYPE=Release", f"-DSONIC_BIN_DIR={OUT}/out",
                    "-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-sanitize=alignment,shift -g -O1"], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["cmake", "--build", OUT, "--target", NAME, "-j6"], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    names, found, ended = sys.argv[1:] or sorted(path.stem for path in SCRIPTS.glob("*.ssi")), collections.Counter(), []

    def one(name):
        return name, subprocess.run([OUT / "out" / NAME, "--ps1-input", SCRIPTS / f"{name}.ssi", "--assets", ROOT / "build/bin/segasonic.assets"],
                                    capture_output=True, text=True, stdin=subprocess.DEVNULL)

    with ThreadPoolExecutor(6) as pool:
        for name, run in pool.map(one, names):
            found.update({line.split("SegaSonic-ps1/")[-1] for line in run.stderr.splitlines() if "runtime error" in line or "ERROR: Addr" in line})
            if run.returncode:
                ended.append(name)
    for line, many in found.most_common():
        print(f"{many:3d} scripts  {line}")
    print(f"{len(names)} scripts, {len(ended)} ended early {' '.join(ended)}")
    return bool(ended)


if __name__ == "__main__":
    sys.exit(main())
