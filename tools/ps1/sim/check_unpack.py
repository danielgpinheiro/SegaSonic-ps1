#!/usr/bin/env python3
"""The console's unpacker (ports/ps1/common/lz4_block.S) against the C one on every packed sprite, in the simulator, and what both cost."""
import subprocess
import sys

import build

ROOT = build.ROOT


def main():
    build.simulator()
    objects = build.compile_all([build.LIBC, build.SIM / "sim_libc.c", build.SIM / "unpack.c", ROOT / "ports/ps1/common/lz4_block.S"], "unpack", ("-O2",))
    objects += build.compile_all([ROOT / "ports/ps1/common/lz4_block.c"], "unpack-c", ("-O2", "-Dlz4_block_unpack=lz4_block_unpack_c"))
    program = build.link([build.start(), *objects], build.OUT / "unpack.elf")
    return subprocess.run([build.MIPSIM, "--ram", "64", program, ROOT / "build/ps1pack/sprites.dir", ROOT / "build/ps1pack/sprites.bin"]).returncode


if __name__ == "__main__":
    sys.exit(main())
