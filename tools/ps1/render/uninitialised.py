#!/usr/bin/env python3
"""The renderer's pictures must not depend on what was in memory before: builds the host's program with every local variable begun as
zeros and as a pattern (clang's -ftrivial-auto-var-init), and compares the hashes of all scripts' pictures with the usual build's.
Usage: uninitialised.py [SCRIPT ...]      (after make host, make test-home and make ps1-data)"""
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
OUT, NAME = ROOT / "build/uninitialised", "segasonic_ps1_headless"
SCRIPTS = ROOT / "build/ps1test/scripts"


def hashes(program, script):
    path = program.parent / f"{script}.txt"
    subprocess.run([program, "--ps1-input", SCRIPTS / f"{script}.ssi", "--assets", ROOT / "build/bin/segasonic.assets", "--ps1-render", ROOT / "build/ps1pack",
                    "/dev/null", "--ps1-render-hashes", path], check=True, capture_output=True, stdin=subprocess.DEVNULL)
    lines = path.read_text().splitlines()
    path.unlink()
    return lines


def main():
    programs = [ROOT / "build/bin" / NAME]
    for kind in ("zero", "pattern"):
        folder = OUT / kind
        subprocess.run(["cmake", "-S", ROOT, "-B", folder, "-DCMAKE_BUILD_TYPE=Release", f"-DSONIC_BIN_DIR={folder}/out", f"-DCMAKE_C_FLAGS=-ftrivial-auto-var-init={kind}"],
                       check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["cmake", "--build", folder, "--target", NAME, "-j8"], check=True, stdout=subprocess.DEVNULL)
        programs.append(folder / "out" / NAME)
    scripts, wrong, pictures = sys.argv[1:] or sorted(path.stem for path in SCRIPTS.glob("*.ssi")), 0, 0
    (ROOT / "build/bin").mkdir(exist_ok=True)

    def one(script):
        return script, [hashes(program, script) for program in programs]

    with ThreadPoolExecutor(8) as pool:
        for script, (usual, *others) in pool.map(one, scripts):
            apart = sorted({int(line.split()[0]) for other in others for line in set(usual) ^ set(other)})
            pictures += len(usual)
            if apart:
                wrong += 1
                print(f"{script}: {len(apart)} pictures depend on memory never written: frames {apart[:8]}")
    print(f"{len(scripts) - wrong} of {len(scripts)} scripts the same three times, {pictures} pictures")
    return wrong != 0


if __name__ == "__main__":
    sys.exit(main())
