#!/usr/bin/env python3
"""The program's data as sections for the linker, which puts them at their addresses: .common (what every stage may read) and
one .stage_NN a block of stages, all at one address, for only one is in memory (tools/ps1/sim/game.ld, ports/ps1/ps1.ld).
A piece is a section of its own, so what nothing reaches is left out. An entry of a table for a stage leads to that
stage's block: it holds only while the block is in memory (platform_stage_start)."""
import hashlib
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import overlays
import program
import usage

build = program.build
OUT = program.OUT
STAGES = 18
# (stage 5 becomes stage 0 without a scene between them: one block for both)
BLOCKS = [(0, 5), *((stage,) for stage in range(1, STAGES) if stage != 5)]
# scenes with a block of their own (platform.h: PLATFORM_TITLE...) and the tables in it
SCENES = {STAGES: ("title_waving_background_script",)}
# only the original's debug panel, which nothing opens, reads it: left out
UNUSED_TABLES = ("scroll_skip_value_lists",)
# read for a stage that is not the one played, or before its block is there; the camera's lists, which it goes on with in the
# ending (stage 17 sets up no view of its own); and the palettes of set 1, the titles'
COMMON_TABLES = ("stage_layer_blending", "stage_name_banners", "stage_link_points", "stage_section_directions_x",
                 "stage_section_directions_y", "stage_section_limits_x", "stage_section_limits_y", "stage_section_ends",
                 "stage_scroll_modes", "stage_fast_scroll_ranges", "stage_section_speeds", "stage_section_follow_speeds")
COMMON_ENTRIES = (("stage_palette_sets", 1),)
# tables whose entries' own records are read before the stage's block is there (where a game starts the next stage): each
# stage has its copy of the record in the common block, and what the record leads to stays in the stage's
HEADED_TABLES = ("stage_restart_points",)
# the game places the players of a new game on the floors of the stage before, whatever scene came between: these are first in a
# stage's block, and a scene's block goes at the end of the room for them
FLOOR_TABLES = ("stage_floor_blocks", "stage_floor_block_bounds", "stage_restart_points")
VARIABLES = OUT / "variables.txt"    # the tables' pointers, whose values are here
MADE = OUT / "game_data.S"


def symbols(elf):
    names = {}
    for line in build.run([build.PREFIX + "nm", elf]).stdout.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[1] in "TDBRtdbr":
            address = int(parts[0], 16)
            if address not in names or parts[1].isupper():
                names[address] = parts[2]
    return names


def blocks(order, tables):
    """[(block's stages, or None for the common one; its pieces)], and the tables with an entry a stage {address: name}"""
    _, by_stage = usage.split(order, tables)
    staged = {piece.address: name for name, piece in by_stage.items() if name not in COMMON_TABLES}
    apart = {*UNUSED_TABLES, *(name for names in SCENES.values() for name in names)}
    roots = [piece for name, piece in tables.items() if piece.address not in staged and name not in apart]
    roots += [by_stage[name].pointers[entry * 4][0] for name, entry in COMMON_ENTRIES]
    common = usage.reach(roots) | set(staged)
    made = [(None, [piece for piece in order if piece.address in common])]
    for stages in BLOCKS:
        starts = [piece.pointers[stage * 4][0] for name, piece in by_stage.items() if piece.address in staged
                  for stage in stages if stage * 4 in piece.pointers]
        heads = {piece.pointers[stage * 4][0].address for name, piece in by_stage.items() if name in HEADED_TABLES for stage in stages}
        mine = usage.reach(starts) - common - heads
        made.append((stages, [piece for piece in order if piece.address in mine]))
    for scene, names in SCENES.items():
        mine = usage.reach([tables[name] for name in names]) - common
        made.append(((scene,), [piece for piece in order if piece.address in mine]))
    return made, staged


GUARD = 0x5AFEBAD5    # (mipsim --guards)


def write(order, tables, functions, variables, placed, path=None, guards=False):
    made, staged = blocks(order, tables)
    number = {piece.address: index for index, piece in enumerate(order)}
    common = {piece.address for piece in made[0][1]}
    block_of = {stage: stages[0] for stages, _ in made[1:] for stage in stages if stage < STAGES}
    headed = {tables[name].address for name in HEADED_TABLES}
    lines = ["\t.set noreorder"]

    def words_of(piece, ending):
        """a piece's words; 'ending': that of the block's labels, None in the common block"""
        data = piece.data + bytes(-len(piece.data) % 4)
        words = []
        for at in range(0, len(data), 4):
            if at in piece.functions:
                name = functions[piece.functions[at]]
                here = ending and int(ending[1:], 16)
                words.append(overlays.STOP if ending and here not in placed.get(name, (here,)) else name)
                continue
            if at not in piece.pointers:
                words.append(f"{struct.unpack_from('<I', data, at)[0]:#x}")
                continue
            target, offset = piece.pointers[at]
            name = f"p{number[target.address]}"
            if piece.address in staged and at // 4 not in block_of:    # (the 19th stage, which there is not)
                words.append("0")
                continue
            if piece.address in headed:
                name = f"h{at // 4:02x}_{number[target.address]}"
            elif target.address not in common:
                assert piece.address in staged or ending is not None
                name += f"_{block_of[at // 4]:02x}" if piece.address in staged else ending
            words.append(f"{name}+{offset}" if offset else name)
        return words

    def put(section, label, words):
        lines.extend([f'\t.section .{section}.{label}, "aw"', "\t.align 2", f"{label}:"])
        words = words + [f"{GUARD:#x}"] * (16 if guards else 0)
        lines.extend("\t.word " + ",".join(words[i:i + 16]) for i in range(0, len(words), 16))

    floors = usage.reach([target for name in FLOOR_TABLES for target, _ in tables[name].pointers.values()])
    for stages, pieces in made:
        ending = None if stages is None else f"_{stages[0]:02x}"
        for piece in pieces:
            part = "a" if piece.address in floors else "b"
            put("common" if stages is None else f"stage{ending}.{part}", f"p{number[piece.address]}{ending or ''}", words_of(piece, ending))
    for name in HEADED_TABLES:
        for stage in range(STAGES):
            head, _ = tables[name].pointers[stage * 4]
            put("common", f"h{stage:02x}_{number[head.address]}", words_of(head, f"_{block_of[stage]:02x}"))
    for name, piece in tables.items():
        variable = variables[name]
        if name in UNUSED_TABLES:
            continue
        ending = next((f"_{scene:02x}" for scene, names in SCENES.items() if name in names), "")
        lines += [f'\t.section .data.{variable}, "aw"', f"\t.globl {variable}", "\t.align 2", f"{variable}:", f"\t.word p{number[piece.address]}{ending}+{piece.starts[name]}"]
    (path or MADE).write_text("\n".join(lines) + "\n")
    VARIABLES.write_text("\n".join(sorted(set(variables.values()))) + "\n")
    return made


def make(objects, guards=False):
    """The object with the data for the game compiled as 'objects', and which of their sections stay resident ({file: [section]}).
    Made again when the loader's program, the assets or the functions' places changed. Says why a stage's function stays.
    'guards': another one, with 16 words of a mark after each piece, which nothing may read (check_logic.py --guards)."""
    order, tables = program.pieces()
    names = symbols(OUT / "tables0.elf")
    first = program.read(OUT / "tables0.bin")
    functions = [names.get(address, "0") if address else "0" for address in first[3]]
    resident, placed, why = overlays.settle(objects, tables, functions)
    (OUT / "resident.txt").write_text("\n".join(why) + "\n")
    hashed = hashlib.sha256(repr(sorted(placed.items())).encode())
    for path in (program.ASSETS, *sorted(Path(__file__).resolve().parent.glob("*.py")), Path(__file__).resolve().parent / "tables_ps1.c",
                 build.ROOT / "src/table.c", build.ROOT / "src/records.c", build.ROOT / "runtime/src/tables.c"):
        hashed.update(path.read_bytes())
    called = "game_data_guards" if guards else "game_data"
    stamp, made, source = (OUT / f"{called}.{end}" for end in ("stamp", "o", "S"))
    if not (made.exists() and stamp.exists() and stamp.read_text() == hashed.hexdigest()):
        write(order, tables, functions, {name: names[pointer] for name, pointer, _ in first[2]}, placed, source, guards)
        build.run([build.PREFIX + "gcc", "-march=mips1", "-mabi=32", "-EL", "-msoft-float", "-G0", "-c", source, "-o", made])
        stamp.write_text(hashed.hexdigest())
    return made, resident
