#!/usr/bin/env python3
"""Which of the C goes in the stages' blocks, so that nothing ever calls what is not in memory. FILES are the files of one stage
or of a few. A function or a constant of theirs goes in only when all that refers to it is there with it. What anything else
refers to stays in the resident program, with all it needs in turn, but for:
- the calls of ALLOWED, each read and seen to happen in its stage alone;
- the tables of objects every stage shares: what a stage's own lists start through them is followed here, record by record, and
  what is another stage's then stays resident.
A stage's block holds a stop (function_not_here) where its data has the function of another stage, which its lists never reach."""
import re
import struct
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import program

PREFIX = program.build.PREFIX
STAGES = 18
FILES = {"src/objects/stage_03.c": (3,), "src/objects/stage_04.c": (4,), "src/objects/stage_05.c": (0, 5), "src/objects/stage_08.c": (8,),
         "src/objects/stage_09.c": (9,), "src/objects/stage_0a.c": (10,), "src/objects/stage_10.c": (16,),
         "src/objects/stages_0b_0f.c": (11, 12, 13, 14, 15), "src/scenes/ending.c": (17,)}
STOP = "function_not_here"

ALLOWED = {
    # (file, function): where it happens
    ("engine/objects.c", "spawn_group_slot_trigger"),     # a record's kind: followed below
    ("engine/objects.c", "spawn_ice_platform_leader"),
    ("engine/objects.c", "spawn_sand_block_leader"),
    ("engine/objects.c", "spawn_waterfall"),
    ("player/effects.c", "ridden_object_start"),          # spawn_player_ride: stage 8's ride
    ("player/player.c", "spawn_sink_swirl"),              # in quicksand, which are stage 0A's objects
    ("stage/game_modes.c", "icicle_dropper_start"),       # start_stage_09_speech
    ("stage/events.c", "spawn_door_rollers"),             # stage_04_quakes_start
    ("stage/events.c", "build_ending_scene"),             # update_ending, stage 11's
    ("stage/camera.c", "spawn_stage_03_end_pillar"),      # stage 03's end
}
# the group records' kinds that call a stage's function (enum group_spawn_kind)
KINDS = {3: "spawn_group_slot_trigger", 4: "spawn_ice_platform_leader", 5: "spawn_sand_block_leader", 7: "spawn_waterfall"}


def object_name(source):
    return source.replace("/", "__") + ".o"


class Section:
    def __init__(self, path, name, stages):
        self.path, self.name, self.stages = path, name, stages    # stages: where it is, None: always
        self.to, self.symbols = set(), []


def read(paths, stages_of):
    """{(path, section): Section}, 'to' the sections each refers to; and {a symbol: its section}"""
    sections, exported, local, text = {}, {}, {}, {}
    for path in paths:
        text[path] = subprocess.run([PREFIX + "objdump", "-t", "-r", path], check=True, capture_output=True, text=True).stdout
        local[path] = {}
        for line in text[path].splitlines():
            found = re.match(r"([0-9a-f]{8}) (.{7}) (\S+)\t([0-9a-f]+)\s+(?:\.hidden )?(\S+)$", line)
            if not found or found[3].startswith("*") or re.match(r"\.(debug|comment|reginfo|MIPS|pdr|gnu|note|eh_frame)", found[3]):
                continue
            key = path, found[3]
            if key not in sections:
                sections[key] = Section(path, found[3], stages_of(path))
            local[path][found[5]] = key
            if found[2][0] in "gu" or found[2][1] == "w":
                if found[2][1] != "w" or found[5] not in exported:
                    exported[found[5]] = key
            if "F" in found[2] or "O" in found[2]:
                sections[key].symbols.append(found[5])
    for path in paths:
        at = None
        for line in text[path].splitlines():
            found = re.match(r"RELOCATION RECORDS FOR \[(.+)\]:", line)
            if found:
                at = sections.get((path, found[1]))
                continue
            found = re.match(r"[0-9a-f]{8} R_MIPS_\w+\s+(\S+)", line)
            if found and at:
                name = re.sub(r"[+-]0x[0-9a-f]+$", "", found[1])
                key = local[path].get(name) or exported.get(name)
                if key:
                    at.to.add(key)
    return sections, exported


def started(tables, functions):
    """[(stage, function)]: what each stage's lists start through the tables all stages share"""
    made = set()

    def half(data, at):
        return struct.unpack_from("<H", data, at)[0]

    def functions_in(piece, first, size):
        return [functions[number] for at, number in piece.functions.items() if first <= at < first + size]

    def records(table, stage, size):
        place = tables[table].pointers.get(stage * 4)
        if place:
            piece, at = place
            while at + size <= len(piece.data) and half(piece.data, at) != 0xFFFF:
                yield piece, at
                at += size

    # (the sizes and places of struct type_spawn_record, group_spawn_record, bridge_plank_record..., src/ram.h)
    types, planks = tables["object_types"], tables["stage_object_records_2"]
    for stage in range(STAGES):
        for piece, at in records("stage_spawns_by_type", stage, 14):
            made.update((stage, name) for name in functions_in(types, 8 * half(piece.data, at + 8), 8))
        for piece, at in records("stage_spawns_by_handler", stage, 12):
            made.update((stage, name) for name in functions_in(piece, at, 12))
        for table in ("object_group_spawns", "stage_record_spawns"):
            for piece, at in records(table, stage, 32):
                kind = piece.data[at + 2]
                if table == "object_group_spawns" and kind in KINDS:
                    made.add((stage, KINDS[kind]))
                if at + 24 in piece.pointers:
                    member, first = piece.pointers[at + 24]
                    made.update((stage, name) for name in functions_in(member, first, 28))
                elif table == "stage_record_spawns" and kind in (0, 2, 3):
                    made.update((stage, name) for name in functions_in(planks, 56 * half(piece.data, at + 28), 56))
    return made


def settle(objects, tables, functions):
    """({a file: the sections of it that stay resident}, {a function in a block: its stages}, [why each one stays])"""
    owner = {object_name(source): stages for source, stages in FILES.items()}
    sections, exported = read(objects, lambda path: owner.get(Path(path).name))
    of, why, waiting = defaultdict(set), [], []
    for key, section in sections.items():
        for to in section.to:
            of[to].add(key)

    def stay(section, reason):
        if section.stages is not None:
            section.stages = None
            why.append(f"{section.path.name.split('__')[-1][:-2]} {section.name}: {reason}")
            waiting.append(section)

    lists = started(tables, functions)
    for stage, name in sorted(lists):
        section = sections.get(exported.get(name))
        if section and section.stages is not None and stage not in section.stages:
            stay(section, f"stage {stage:02X}'s lists start {name}")
    for key, section in sections.items():
        for other in sorted(of[key], key=str):
            other = sections[other]
            if section.stages is None or other.name == ".rodata.game_functions":    # (the loader's list, left out by the linker)
                continue
            if other.stages is None:
                file = other.path.name[:-2].replace("__", "/").removeprefix("src/")
                # (the ending's timed spawns, which only the ending goes through)
                if other.name.startswith(".rodata.timed_spawns_") and section.stages == (17,):
                    continue
                if any((file, name) in ALLOWED for name in section.symbols):
                    continue
            elif set(other.stages) <= set(section.stages):
                continue
            stay(section, f"{other.path.name.split('__')[-1][:-2]} {other.name}")
    while waiting:
        section = waiting.pop()
        for to in section.to:
            stay(sections[to], f"{section.name} needs it")
    resident, placed = defaultdict(list), {}
    for (path, name), section in sections.items():
        if Path(path).name in owner:
            if section.stages is None:
                resident[Path(path).name].append(name)
            else:
                placed.update((symbol, section.stages) for symbol in section.symbols)
    return resident, placed, why
