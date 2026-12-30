#!/usr/bin/env python3
"""Builds the PS1's program and its disc. Usage: make.py [test|release|debug] [--ram 2|8] [--script NAME ...]
  build/ps1/KIND/segasonic.elf, .exe, stage files; build/ps1/KIND/segasonic.bin and .cue, or one disc a script of the tests
  (build/ps1/test/discs/NAME.bin: the program, the stages' blocks and that script alone).
The SDK (psyqo, in nugget) is a checkout of our own in build/nugget at the commit below."""
import argparse
import fcntl
import hashlib
import re
import struct
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent / "sim"), str(HERE.parent / "pack"), str(HERE)]
import art
import blocks
import build
import disc
import font
import gen_version
import overlays
import prompts

ROOT = build.ROOT
OUT = ROOT / "build/ps1"
NUGGET = ROOT / "build/nugget"
NUGGET_AT = "def3aedeaecc12dd9f879d718c5a564842907a6e"
NUGGET_FROM = (ROOT.parent.parent / "third_party/nugget-sonicrush", "https://github.com/pcsx-redux/nugget.git")
PREFIX = build.PREFIX
# as nugget's common.mk; C++ of the platform, and the game's C as in the simulator (build.FLAGS)
CPP = ["-std=c++20", "-march=mips1", "-mabi=32", "-EL", "-fno-pic", "-mno-shared", "-mno-abicalls", "-msoft-float", "-mno-llsc", "-fno-stack-protector",
       "-ffreestanding", "-ffunction-sections", "-fdata-sections", "-mno-gpopt", "-G0", "-fomit-frame-pointer", "-fno-builtin", "-fno-strict-aliasing",
       "-Wno-attributes", "-Wall", "-fno-exceptions", "-fno-rtti", "-DSEGASONIC_CONSOLE", "-DSEGASONIC_PS1", "-DSEGASONIC_VIDEO_PACKED"]
CPP_INCLUDES = ["build/ps1", "build/ps1pack", "ports/ps1/platform", "ports/ps1/test", "runtime/include", "runtime/src", "src", "console", "build/nugget", "build/nugget/third_party/EASTL/include",
                "build/nugget/third_party/EABase/include/Common"]
OWN_NAMES = ("-Dsnprintf=game_snprintf", "-Dvsnprintf=game_vsnprintf")    # (the SDK has its own)
NOT_ITS_SOUND = (ROOT / "console/jingle.c", ROOT / "src/sound/tables.c")    # (ports/ps1/sound/jingle.c, build/ps1pack/sound_ps1.c)
HEAP_LEAST = 2 * 1024     # (psyqo takes 56 bytes of it at the start, and nobody any later: each test run says how much)
FPU = re.compile(r"^[0-9a-f]+:\t([a-z.0-9]+)[^\n]*\$f[0-9]", re.M)


def nugget():
    """libpsyqo.a of the pinned SDK"""
    if not NUGGET.exists():
        source = next((path for path in NUGGET_FROM if isinstance(path, str) or path.exists()))
        build.run(["git", "clone", "-q", "--no-checkout", source, NUGGET])
        build.run(["git", "-C", NUGGET, "checkout", "-q", NUGGET_AT])
    at = build.run(["git", "-C", NUGGET, "rev-parse", "HEAD"]).stdout.strip()
    if at != NUGGET_AT:
        sys.exit(f"build/nugget is at {at}, not {NUGGET_AT}")
    library = NUGGET / "psyqo/libpsyqo.a"
    if not library.exists():
        build.run(["make", "-s", "-j8", "-C", NUGGET / "psyqo"])
    return library


def flags_of_compiler():
    """(gcc 16 can narrow the read of a hardware register: nugget's common.mk)"""
    known = build.run([PREFIX + "gcc", "-Q", "--help=target", "--help=optimizers"]).stdout
    return ["-fno-fuse-ops-with-volatile-access"] if "-ffuse-ops-with-volatile-access" in known else []


def script(resident, sizes, ram, arena=None):
    """link.ld with the sections of these objects: 'sizes' None at first (the room's size is not known), then {section: bytes}; 'arena': so much for the
    pictures' data, and no more"""
    files = list(overlays.FILES.items())
    code_of = {stage: number for number, (_, stages) in enumerate(files) for stage in stages}
    names = [f"*{overlays.object_name(source)}" for source, _ in files]
    groups = [*blocks.BLOCKS, *((scene,) for scene in blocks.SCENES)]
    text = (HERE / "link.ld").read_text().replace("RAM_SIZE", f"{ram * 1024 * 1024:#x}").replace("HEAP_LEAST", str(HEAP_LEAST))
    if arena:
        text = text.replace("__arena_end = __ram_top - " + str(HEAP_LEAST), f"__arena_end = __arena_start + {arena}")
    text = text.replace("NOT_STAGES", f"EXCLUDE_FILE({' '.join(names)})")
    for kind in (".text", ".rodata"):
        text = text.replace(f"RESIDENT{kind}", " ".join(f"*{file}({' '.join(mine)})" for file, every in sorted(resident.items())
                                                        if (mine := [name for name in every if name.startswith(kind)])))
    lines, listed, room = [], {}, 0
    for number, name in enumerate(names):
        lines.append(f"\t.code_{number} __room : {{ *{name[1:]}(.text .text.* .rodata .rodata.*) . = ALIGN(16); }} > ram")
    for stages in groups:
        first = stages[0]
        code = f"_{code_of[first]}" if first in code_of else None
        size = (sizes[f".stage_{first:02x}"] + (sizes[f".code{code}"] if code else 0)) if sizes else 0
        if first in blocks.SCENES:
            where = f"__room_end - ALIGN({size}, 2048)"
        else:
            where = f"__room + SIZEOF(.code{code})" if code else "__room"
            room = max(room, size)
        lines.append(f"\t.stage_{first:02x} {where} : {{ _stage_{first:02x} = .; *(.stage_{first:02x}.a.*) _stage_{first:02x}_floors = .; "
                     f"*(.stage_{first:02x}.b.*) . = ALIGN(4); _stage_{first:02x}_end = .; }} > ram")
        for stage in stages:
            begin = "__room" if code else f"_stage_{first:02x}"
            listed[stage] = f"LONG({begin}) LONG(_stage_{first:02x}_end) LONG({disc.number(f'STAGE_{first:02X}.BIN')})"
    for scene in blocks.SCENES if sizes else ():
        lines += [f"\tASSERT(_stage_{stages[0]:02x}_floors <= _stage_{scene:02x}, \"a scene's block is over the floors\")" for stages in blocks.BLOCKS]
    # (one is over another: --no-check-sections)
    text = text.replace("STAGE_LIST", " ".join(listed[stage] for stage in sorted(listed))).replace("STAGES\n", "\n".join(lines) + "\n")
    return text.replace("ROOM_BYTES", str(room))


def sections(elf):
    listed = build.run([PREFIX + "objdump", "-h", elf]).stdout
    return {part[1]: int(part[2], 16) for part in map(str.split, listed.splitlines()) if len(part) > 3 and part[0].isdigit()}


def hold(folder, building=False):
    """The folder's program is this one's until the file it gives is closed, or this program ends: many may play it at once, or one builds it.
    A run whose program was built again meanwhile looked at the new one's addresses in the old one's memory, and said things that were not so"""
    folder.mkdir(parents=True, exist_ok=True)
    lock = open(folder / "lock", "w")
    try:
        fcntl.flock(lock, (fcntl.LOCK_EX if building else fcntl.LOCK_SH) | fcntl.LOCK_NB)
    except BlockingIOError:
        sys.exit(f"build/ps1/{folder.name} is {'played by a run' if building else 'being built'}: wait for it to end" + (", or build a kind of its own (run.py --kind test-NAME)" if building else ""))
    return lock


def program(kind, ram=2):
    """segasonic.elf, segasonic.exe and the stages' files in build/ps1/KIND"""
    folder = OUT / (kind if ram == 2 else f"{kind}{ram}")
    with hold(folder, True):
        return built(kind, ram, folder)


def built(kind, ram, folder):
    disc.header(OUT / "disc_files.h")
    prompts.make(OUT / "prompts.inc")
    art.make(OUT / "art.inc")
    font.make(OUT / "font.inc")
    version = gen_version.version(str(ROOT))
    (folder / "VERSION.TXT").write_text(version + "\n")
    made = f'static const char kVersion[] = "V {version.upper()}";    /* made by tools/ps1/exe/make.py */\n'
    if not (OUT / "version.inc").exists() or (OUT / "version.inc").read_text() != made:
        (OUT / "version.inc").write_text(made)
    library = nugget()
    testing = kind.startswith("test")    # (test-NAME: one of its own, while another runs)
    define = ["-DPS1_TEST"] if testing else ["-DPS1_DEBUG"] if kind == "debug" else []
    game = [path for path in build.GAME if path.name not in build.NOT_ON_PS1 and path not in NOT_ITS_SOUND] + [ROOT / "ports/ps1/game/no_test_mode.c", ROOT / "ports/ps1/game/vitality.c", build.LIBC]
    game += [path for path in build.RUNTIME if path.name not in ("tables.c", "game_data.c")] + (build.TESTS if testing else [])
    objects = build.compile_all(game, "game", ("-Os", "-DSEGASONIC_VIDEO_PACKED", *OWN_NAMES), out=OUT / kind)
    of_tables = next(path for path in objects if path.name == "src__table.c.o")
    weak = of_tables.with_name("table-weak.o")
    data, resident = blocks.make(objects)
    build.run([PREFIX + "objcopy", f"--weaken-symbols={blocks.VARIABLES}", of_tables, weak])
    objects[objects.index(of_tables)] = weak
    objects += build.compile_all([*(ROOT / "ports/ps1/render").glob("*.[cS]"), ROOT / "ports/ps1/common/lz4_block.S", ROOT / "ports/ps1/platform/ball.c",
                                  ROOT / "ports/ps1/platform/buttons.c"], "render", ("-O2", "-DSEGASONIC_VIDEO_PACKED"), out=OUT / kind)
    objects += build.compile_all([*(ROOT / "ports/ps1/sound").glob("*.c"), ROOT / "build/ps1pack/sound_ps1.c"], "sound",
                                 ("-O2", "-DSEGASONIC_VIDEO_PACKED", *(["-DPS1_SOUND_LOG"] if testing else [])), out=OUT / kind,
                                 includes=[*build.INCLUDES, "build/ps1pack"])
    platform = sorted((ROOT / "ports/ps1/platform").glob("*.cpp")) + sorted((ROOT / "ports/ps1/platform").glob("*.S"))
    objects += build.compile_all(platform, "platform", ("-Os", *define, *(["-DPS1_SLOW_DISC"] if kind == "test-slow" else []), *flags_of_compiler()), out=OUT / kind, base=CPP, includes=CPP_INCLUDES)
    gcc = build.run([PREFIX + "gcc", "-march=mips1", "-mabi=32", "-EL", "-msoft-float", "-print-libgcc-file-name"]).stdout.strip()
    elf, where = folder / "segasonic.elf", folder / "link.ld"
    sizes = None
    # (test-room, for run.py --ram 8: the tests' own lists lie above the 2 MB, and the sprites get what the release has for them)
    arena = None
    if kind == "test-room":
        known = symbols(OUT / "release/segasonic.elf")
        arena = known["__arena_end"] - known["__arena_start"]
    for _ in range(2):
        where.write_text(script(resident, sizes, ram, arena))
        build.run([PREFIX + "ld", "-EL", "--gc-sections", "--no-check-sections", "--no-warn-mismatch", "-T", where, "-Map", folder / "segasonic.map", "-o", elf, *objects, data, library, gcc])
        sizes = sections(elf)
    known = (".header", ".text", ".rodata", ".data", ".bss", ".scratchpad", ".stage_", ".code_", ".debug_")
    if strange := [name for name in sizes if not name.startswith(known)]:
        sys.exit(f"sections link.ld does not place: {' '.join(strange)}")
    # (the CPU has no FPU: such an instruction stops the program where it is met, a mouse in the port once)
    if floats := FPU.findall(build.run([PREFIX + "objdump", "-d", "--no-show-raw-insn", elf]).stdout):
        sys.exit(f"{len(floats)} instructions of an FPU: {', '.join(sorted(set(floats))[:8])}")
    build.run([PREFIX + "objcopy", "-O", "binary", "-j", ".header", "-j", ".text", "-j", ".rodata", "-j", ".data", elf, folder / "segasonic.exe"])
    code_of = {stage: number for number, stages in enumerate(overlays.FILES.values()) for stage in stages}
    for stages in [*blocks.BLOCKS, *((scene,) for scene in blocks.SCENES)]:
        first = stages[0]
        parts = ["-j", f".stage_{first:02x}", *(["-j", f".code_{code_of[first]}"] if first in code_of else [])]
        build.run([PREFIX + "objcopy", "-O", "binary", *parts, elf, folder / f"STAGE_{first:02X}.BIN"])
    return folder


def symbols(elf):
    return {part[2]: int(part[0], 16) for part in map(str.split, build.run([PREFIX + "nm", elf]).stdout.splitlines()) if len(part) == 3}


def said(folder):
    """what of the RAM is taken"""
    sizes, names = sections(folder / "segasonic.elf"), symbols(folder / "segasonic.elf")
    left = names["__arena_end"] - names["__arena_start"]
    return (f"{folder.name}: text {sizes['.text'] / 1024:.0f} KB, constants {sizes['.rodata'] / 1024:.0f}, data {sizes['.data'] / 1024:.0f}, "
            f"state {sizes['.bss'] / 1024:.0f}, a stage's room {(names['__room_end'] - names['__room']) / 1024:.0f}, left {left / 1024:.0f} KB")


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("kind", nargs="?", default="release", choices=("test", "release", "debug"))
    asked.add_argument("--ram", type=int, default=2)
    asked.add_argument("--script", nargs="*")
    asked = asked.parse_args()
    folder = program(asked.kind, asked.ram)
    print(said(folder))
    if asked.script is not None:
        for name in asked.script:
            print(disc.test(folder, name))
    else:
        image = disc.whole(folder)
        print(f"{image}: {image.stat().st_size} bytes, sha256 {hashlib.sha256(image.read_bytes()).hexdigest()}")


if __name__ == "__main__":
    main()
