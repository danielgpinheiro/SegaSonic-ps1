#!/usr/bin/env python3
"""What the sound costs the PS1's CPU, in the simulator (tools/ps1/sim): the cycles of a batch and the functions they go to.
Usage: profile.py [SCRIPT ...]"""
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "sim")]
import build
import compare

ROOT = compare.ROOT


def main():
    compare.program()
    build.simulator()
    clock = int(next(line.split()[2].rstrip("u") for line in (ROOT / "runtime/include/game/port.h").read_text().splitlines() if line.startswith("#define GAME_CLOCK")))
    sources = [HERE / "sound_sim.c", ROOT / "ports/ps1/sound/layer.c", compare.PACK / "sound_ps1.c", *sorted(path for path in (ROOT / "src/sound").glob("*.c") if path.name != "tables.c")]
    objects = build.compile_all(sources, "sound", ("-O2", "-DSPU_REGISTERS=0x80600000u"), includes=[*build.INCLUDES, "build/ps1pack"])
    objects += build.compile_all([build.LIBC, build.SIM / "sim_libc.c"], "sound-libc")
    program = build.link([build.start(), *objects], build.OUT / "sound.elf")
    for name in sys.argv[1:] or ["ice_1p"]:
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            _, does = compare.wanted(name, folder, False)
            made = b""
            for line in does:
                at, what, *values = line.split()
                values = [int(value, 16) for value in values]
                made += struct.pack("<I5B7x", int(int(at) / clock / (18015 * 8 / 33868800)), ord(what), *(values + [0] * 4)[:4])
            (folder / "does").write_bytes(made)
            done = subprocess.run([build.MIPSIM, "--ram", "8", "--profile", folder / "profile", program, compare.PACK, folder / "does"], capture_output=True, text=True)
            if done.returncode:
                sys.exit(done.stdout + done.stderr)
            print(f"{name}: {done.stdout.strip()}")
            batches = int(done.stdout.split()[0])
            for line in (folder / "profile").read_text().splitlines()[1:25]:
                cycles, _, calls, function = line.split()
                print(f"  {int(cycles) / batches:7.0f} a batch, {int(calls) / batches:6.2f} calls  {function}")


if __name__ == "__main__":
    main()
