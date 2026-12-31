"""Builds the game's C for the PS1's CPU, for programs mipsim runs. The objects stay in build/ps1sim: only what changed
is compiled again."""
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SIM = Path(__file__).resolve().parent
OUT = ROOT / "build" / "ps1sim"
PREFIX = "mipsel-none-elf-"
MIPSIM = ROOT / "build" / "bin" / "mipsim"
FLAGS = ["-std=gnu11", "-march=mips1", "-mabi=32", "-EL", "-msoft-float", "-mno-abicalls", "-fno-pic", "-G0", "-ffreestanding", "-fbuiltin",
         "-fno-common", "-ffunction-sections", "-fdata-sections", "-fno-strict-aliasing", "-fno-stack-protector", "-w",
         "-DSEGASONIC_CONSOLE", "-DSEGASONIC_PS1", '-DSEGASONIC_VERSION="2.0.0"']
INCLUDES = ["tools/ps1/audit/include", "tools/ps1/sim", "runtime/include", "runtime/src", "src", "src/sound", "console", "ports/ps1/test"]
GAME = sorted(path for folder in ("src", "console") for path in (ROOT / folder).rglob("*.c"))


def run(command, **more):
    """A command; when it fails, what it said and the end, without Python's own story."""
    command = [str(part) for part in command]
    more.pop("check", None)
    done = subprocess.run(command, capture_output=True, text=True)
    if done.returncode:
        # (the errors themselves first: a compiler's warnings may be longer than what is told)
        errors = "\n".join(line for line in done.stderr.splitlines() if "error" in line or "undefined reference" in line)
        sys.exit(f"{Path(command[0]).name} ended with {done.returncode}\n{errors[:2000] or done.stderr[-4000:]}")
    return done


def compile_all(sources, name="game", flags=("-Os",), out=OUT, base=FLAGS, includes=INCLUDES):
    """The objects of 'sources', made again when they or what they include changed. C++ by its ending."""
    folder = out / name
    folder.mkdir(parents=True, exist_ok=True)
    stamp = folder / "flags"
    flags = (*flags, f"-ffile-prefix-map={ROOT}/=")    # (__FILE__ in an assertion: the same program from any folder)
    said = " ".join([*base, *includes, *flags])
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
        run([PREFIX + ("g++" if source.suffix == ".cpp" else "gcc"), *base, *flags, *(f"-I{ROOT / path}" for path in includes), "-MMD", "-MF", needs,
                        "-c", source, "-o", made], check=True)
        return made

    with ThreadPoolExecutor(8) as pool:
        made = list(pool.map(one, sources))
    stamp.write_text(said)
    return made


def link(objects, target, at=0x80010000, more=(), script=SIM / "sim.ld"):
    library = run([PREFIX + "gcc", *FLAGS[1:4], "-msoft-float", "-print-libgcc-file-name"]).stdout.strip()
    # (the objects, functions and data nothing reaches are left out)
    run([PREFIX + "ld", "-EL", "--gc-sections", "-T", script, f"--defsym=TEXT_AT={at:#x}", "-o", target, *objects,
                    library, *more], check=True)
    return target


def start():
    """The first instructions, and the calls to the host."""
    made = OUT / "start.o"
    if not made.exists() or made.stat().st_mtime < (SIM / "start.S").stat().st_mtime:
        OUT.mkdir(parents=True, exist_ok=True)
        run([PREFIX + "gcc", "-march=mips1", "-mabi=32", "-EL", "-msoft-float", "-c", SIM / "start.S", "-o", made], check=True)
    return made


# the game with the runtime's part that is not the picture's or the sound's
RUNTIME = [ROOT / "runtime/src" / name for name in ("game.c", "restart.c", "clock.c", "cabinet.c", "saved.c", "tables.c", "game_data.c",
                                                    "video_layer_native.c")]
# the cabinet's test mode: nothing opens it on the PS1 (ports/ps1/game/no_test_mode.c is there instead)
NOT_ON_PS1 = ("test_mode.c", "board_memory_tests.c")
LIBC = ROOT / "ports/ps1/game/libc.c"
TESTS = [ROOT / "ports/ps1/test" / name for name in ("input_script.c", "state_compact.c")]


def logic(flags=("-Os",), name="game"):
    objects = compile_all([*GAME, *RUNTIME, *TESTS, LIBC, SIM / "sim_libc.c", SIM / "logic.c"], name, (*flags, "-DSIM_HASHES"))
    return link([start(), *objects], OUT / f"logic-{name}.elf")


def drawing():
    """The logic with the renderer (ports/ps1/render), to measure its lists' cost."""
    objects = compile_all([*GAME, *RUNTIME, *TESTS, LIBC, SIM / "sim_libc.c", SIM / "logic.c"], "drawing", ("-Os", "-DSEGASONIC_VIDEO_PACKED", "-DSIM_DRAW"))
    objects += compile_all([*(ROOT / "ports/ps1/render").glob("*.[cS]"), ROOT / "ports/ps1/common/lz4_block.S"], "drawing-render", ("-O2", "-DSEGASONIC_VIDEO_PACKED"))
    return link([start(), *objects], OUT / "drawing.elf")


def linked_logic(flags=("-Os",), name="game", guards=False):
    """The same on the data as the PS1 has it (tools/ps1/pack/blocks.py): no loader, no assets pack."""
    sys.path.insert(0, str(ROOT / "tools/ps1/pack"))
    import blocks
    import overlays

    sources = [path for path in RUNTIME if path.name not in ("tables.c", "game_data.c")]
    game = [path for path in GAME if path.name not in NOT_ON_PS1] + [ROOT / "ports/ps1/game/no_test_mode.c"]
    objects = compile_all([*game, *sources, *TESTS, LIBC, SIM / "sim_libc.c", SIM / "logic.c", SIM / "stages.c"], f"{name}-linked",
                          (*flags, "-DSIM_LINKED", "-DSIM_HASHES", "-DSEGASONIC_VIDEO_PACKED"))
    data, resident = blocks.make(objects, guards)
    # (the tables' pointers are the data's; the program's own, without a value, give way)
    of_tables = next(path for path in objects if path.name == "src__table.c.o")
    weak = OUT / f"{name}-linked" / "table-weak.o"
    run([PREFIX + "objcopy", f"--weaken-symbols={blocks.VARIABLES}", of_tables, weak])
    objects[objects.index(of_tables)] = weak
    script = OUT / f"{name}-linked" / "game.ld"
    names = {stage: f"{stages[0]:02x}" for stages in [*blocks.BLOCKS, *((scene,) for scene in blocks.SCENES)] for stage in stages}
    codes = {source: f"*{overlays.object_name(source)}" for source in overlays.FILES}
    code_of = {stage: f"_code_{number}" for number, stages in enumerate(overlays.FILES.values()) for stage in stages}
    text = (SIM / "game.ld").read_text().replace("NOT_STAGES", f"EXCLUDE_FILE({' '.join(codes.values())})")
    for kind in (".text", ".rodata"):
        text = text.replace(f"RESIDENT{kind}", " ".join(f"*{file}({' '.join(mine)})" for file, all_of in sorted(resident.items())
                                                        if (mine := [name for name in all_of if name.startswith(kind)])))
    text = text.replace("BLOCKS", " ".join(
        f"LONG(_stage_{names[stage]}) LONG(_stage_{names[stage]}_floors) LONG(_stage_{names[stage]}_end)"
        + (f" LONG({code_of[stage]}) LONG({code_of[stage]}_end)" if stage in code_of else " LONG(0) LONG(0)") for stage in sorted(names)))
    text = text.replace("STAGES", "".join(
        f"\t.stage_{one} : {{ _stage_{one} = .; *(.stage_{one}.a.*) _stage_{one}_floors = .; *(.stage_{one}.b.*) . = ALIGN(4); _stage_{one}_end = .; }} :data\n" for one in sorted(set(names.values())))
        + "".join(f"\t.code_{number} : {{ _code_{number} = .; {of}(.text .text.* .rodata .rodata.*) . = ALIGN(4); _code_{number}_end = .; }} :data\n"
                  for number, of in enumerate(codes.values())))
    script.write_text(text)
    return link([start(), *objects, data], OUT / f"linked-{name}{'-guards' if guards else ''}.elf", script=script)


def simulator():
    source = SIM / "mipsim.c"
    if not MIPSIM.exists() or MIPSIM.stat().st_mtime < source.stat().st_mtime:
        MIPSIM.parent.mkdir(parents=True, exist_ok=True)
        run(["cc", "-O3", "-mcpu=native", "-Wall", "-o", MIPSIM, source], check=True)
    return MIPSIM
