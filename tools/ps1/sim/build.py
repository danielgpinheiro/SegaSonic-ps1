"""Builds the game's C for the PS1's CPU, for programs mipsim runs. The objects stay in build/ps1sim: only what changed
is compiled again."""
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SIM = Path(__file__).resolve().parent
OUT = ROOT / "build" / "ps1sim"
PREFIX = "mipsel-none-elf-"
MIPSIM = ROOT / "build" / "bin" / "mipsim"
FLAGS = ["-std=gnu11", "-march=mips1", "-mabi=32", "-EL", "-msoft-float", "-mno-abicalls", "-fno-pic", "-G0", "-ffreestanding",
         "-fno-common", "-ffunction-sections", "-fdata-sections", "-fno-strict-aliasing", "-fno-stack-protector", "-w",
         "-DSEGASONIC_CONSOLE", "-DSEGASONIC_PS1", '-DSEGASONIC_VERSION="PS1"']
INCLUDES = ["tools/ps1/audit/include", "tools/ps1/sim", "runtime/include", "runtime/src", "src", "src/sound", "console", "ports/ps1/test"]
GAME = sorted(path for folder in ("src", "console") for path in (ROOT / folder).rglob("*.c"))


def compile_all(sources, name="game", flags=("-Os",)):
    """The objects of 'sources', made again when they or what they include changed."""
    folder = OUT / name
    folder.mkdir(parents=True, exist_ok=True)
    stamp = folder / "flags"
    said = " ".join([*FLAGS, *INCLUDES, *flags])
    same = stamp.exists() and stamp.read_text() == said

    def one(source):
        source = Path(source)
        made = folder / (str(source.relative_to(ROOT)).replace("/", "__") + ".o")
        needs = made.with_suffix(".d")
        if same and made.exists() and needs.exists():
            wanted = needs.read_text().replace("\\\n", " ").split(":", 1)[1].split()
            time = made.stat().st_mtime
            if all(os.path.exists(path) and os.stat(path).st_mtime < time for path in wanted):
                return made
        made.unlink(missing_ok=True)
        subprocess.run([PREFIX + "gcc", *FLAGS, *flags, *(f"-I{ROOT / path}" for path in INCLUDES), "-MMD", "-MF", needs,
                        "-c", source, "-o", made], check=True)
        return made

    with ThreadPoolExecutor(8) as pool:
        made = list(pool.map(one, sources))
    stamp.write_text(said)
    return made


def link(objects, target, at=0x80010000, more=()):
    library = subprocess.run([PREFIX + "gcc", *FLAGS[1:4], "-msoft-float", "-print-libgcc-file-name"], capture_output=True, text=True,
                             check=True).stdout.strip()
    # (the objects, functions and data nothing reaches are left out)
    subprocess.run([PREFIX + "ld", "-EL", "--gc-sections", "-T", SIM / "sim.ld", f"--defsym=TEXT_AT={at:#x}", "-o", target, *objects,
                    library, *more], check=True)
    return target


def start():
    """The first instructions, and the calls to the host."""
    made = OUT / "start.o"
    if not made.exists() or made.stat().st_mtime < (SIM / "start.S").stat().st_mtime:
        OUT.mkdir(parents=True, exist_ok=True)
        subprocess.run([PREFIX + "gcc", "-march=mips1", "-mabi=32", "-EL", "-msoft-float", "-c", SIM / "start.S", "-o", made], check=True)
    return made


# the game with the runtime's part that is not the picture's or the sound's
RUNTIME = [ROOT / "runtime/src" / name for name in ("game.c", "restart.c", "clock.c", "cabinet.c", "saved.c", "tables.c", "game_data.c",
                                                    "video_layer_native.c")]
TESTS = [ROOT / "ports/ps1/test" / name for name in ("input_script.c", "state_compact.c")]


def logic(flags=("-Os",), name="game"):
    objects = compile_all([*GAME, *RUNTIME, *TESTS, SIM / "sim_libc.c", SIM / "logic.c"], name, flags)
    return link([start(), *objects], OUT / f"logic-{name}.elf")


def simulator():
    source = SIM / "mipsim.c"
    if not MIPSIM.exists() or MIPSIM.stat().st_mtime < source.stat().st_mtime:
        MIPSIM.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["cc", "-O2", "-Wall", "-o", MIPSIM, source], check=True)
    return MIPSIM
