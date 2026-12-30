#!/usr/bin/env python3
"""Gate 1's proof: the game with a jump one unit (1/65536 of a pixel a frame) faster is caught by check_home's scripts.

Builds the PS1 configuration from a copy of src/ in build/ps1test/altered, with the one number changed, and plays four
scripts with it. Ends with 0 when every one is caught."""
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

import check_home
import scripts

ROOT = scripts.ROOT
WORK = check_home.WORK / "altered"
FILE = "src/player/states.c"
BEFORE, AFTER = "current_object->speed_z = -0x90000;", "current_object->speed_z = -0x90001;"
NAMES = ["volcano_1p", "ice_2p", "stage_03", "game"]


def main():
    source = WORK / "src"
    shutil.rmtree(source, ignore_errors=True)
    shutil.copytree(ROOT / "src", source)    # (with its times: only the altered file is built again)
    altered = WORK / FILE
    text = altered.read_text(encoding="utf-8")
    if text.count(BEFORE) != 1:
        raise SystemExit(f"{FILE}: the jump's speed is not where it was")
    altered.write_text(text.replace(BEFORE, AFTER), encoding="utf-8")
    log = subprocess.run(["cmake", "-S", ROOT, "-B", WORK / "cmake", "-DCMAKE_BUILD_TYPE=Release",
                          f"-DSONIC_DECOMPILED_DIR={source}", f"-DSONIC_BIN_DIR={WORK / 'bin'}",
                          f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY={WORK / 'bin'}"], capture_output=True, text=True)
    if log.returncode == 0:
        log = subprocess.run(["cmake", "--build", WORK / "cmake", "--target", "segasonic_ps1_headless", "-j8"],
                             capture_output=True, text=True)
    if log.returncode:
        raise SystemExit(log.stdout[-2000:] + log.stderr[-2000:])
    made = next(path for path in WORK.rglob("segasonic_ps1_headless") if path.is_file())
    if made.resolve().is_relative_to(check_home.BIN.resolve()):
        raise SystemExit("the altered game went into the real build's folder")
    scripts.write_all(check_home.WORK / "scripts")
    reference = {row.split()[0]: row.split()[1:] for row in check_home.REFERENCE.read_text().splitlines()}
    folder = check_home.WORK / "now"
    folder.mkdir(parents=True, exist_ok=True)
    caught = 0
    with ThreadPoolExecutor(4) as pool:
        for name, now in zip(NAMES, pool.map(lambda name: check_home.play(name, False, folder, made.parent), NAMES)):
            apart = [] if isinstance(now, str) else [
                check_home.first_apart(name, kind) for kind, a, b in zip(check_home.KINDS, now[1:], reference[name][1:]) if a != b]
            caught += any(told.startswith("compact") for told in apart) and any(told.startswith("state") for told in apart)
            print(f"{name}: {now if isinstance(now, str) else '; '.join(apart) or 'NOT CAUGHT'}")
    print(f"a jump one unit faster: caught by {caught} of {len(NAMES)} scripts")
    return 0 if caught == len(NAMES) else 1


if __name__ == "__main__":
    sys.exit(main())
