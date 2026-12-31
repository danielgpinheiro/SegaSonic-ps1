"""Levels 1 to 3: the program and the disc as they are built, the data, and pieces of the port on this computer. Nothing here starts an emulator."""
import contextlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from lib import (ASSETS, BIN, HERE, OUT, PACK, PS1, ROOT, SCRIPTS, SIMULATOR, Failed, Skipped, code, elf, expect, home, logic, names, need, none_of, once, python, reg, rows, tool,
                 unit_right)

KINDS = ("release", "test")
SMALL_GPU = ("ports/ps1/render/cells.c", "ports/ps1/render/sets.c", "ports/ps1/common/lz4_block.c", "tools/ps1/render/gpu_model.c", "libraries")
# (what no script of the few drawn here shows is drawn by make test-render, all 105)
DRAWN = tuple(os.environ.get("REGRESS_DRAWN", "").split()) or ("menus", "death", "ice_1p", "stage_05", "stage_11", "stage_06", "through_opening_1p", "through_stage_0C_1p", "through_stage_0B_1p-ray", "through_ice_1p", "through_desert_1p")


def text(path):
    return (ROOT / path).read_text()


MASTER = threading.Lock()


@contextlib.contextmanager
def discs_asked_for():
    """[(the image, {name on the disc: file})] of the discs tools/ps1/exe/disc.py would make meanwhile"""
    import disc
    made = []
    with MASTER:
        kept, disc.master = disc.master, lambda folder, image, files: made.append((image, files))
        try:
            yield made
        finally:
            disc.master = kept


# ---- disc ----

@reg(6, "stage_09.bin was written over STAGE_09.BIN, a file of the same disc")
def images_have_names_of_their_own():
    import disc
    need(PS1 / "test/segasonic.exe", SCRIPTS / "menus.ssi")
    with discs_asked_for() as made:
        for path in SCRIPTS.glob("*.ssi"):
            disc.test(PS1 / "test", path.stem)
        disc.whole(PS1 / "release")
    for image, files in made:
        taken = {str(path).lower() for path in files.values()}
        for ending in (".bin", ".cue"):
            expect(str(image.with_suffix(ending)).lower() not in taken, f"the image {image.name} is a file of its own disc on a Mac's disk")


@reg(7, "an image made over an older one kept the older one's licence")
def an_older_image_leaves_nothing():
    import disc
    if not Path(disc.MKPSXISO).exists():
        raise Skipped("no mkpsxiso")
    if disc.LICENSE:
        raise Skipped("PS1_LICENSE is set: this image has a licence")
    mark = b"an older image's"
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / "segasonic.exe").write_bytes(b"PS-X EXE".ljust(4096, b"\0"))
        (folder / "VERSION.TXT").write_text("0\n")
        image = folder / "image.bin"
        image.write_bytes(mark * (disc.SECTOR * 400 // len(mark)))
        with MASTER:
            disc.master(folder, image, {})
        left = image.read_bytes().count(mark)
    expect(not left, f"{left} pieces of the older image are in the new one")


@reg(70, "a test disc without a file the program needs")
def the_tests_discs_have_every_file():
    import disc
    need(PACK / "disc")
    with discs_asked_for() as made:
        disc.whole(PS1 / "release")
        disc.test(PS1 / "test", "menus", True)
        disc.test(PS1 / "test", "menus")
    whole, pictures, logic_only = (set(files) for _, files in made)
    expect(len(whole) > 60, f"the release has {len(whole)} files: make ps1-data")
    expect(pictures == whole | {"TEST.SSI"}, f"the test's disc lacks {sorted(whole - pictures)}")
    lacks = {name for name in whole - logic_only if not name.startswith(("TILES", "SPR"))}
    expect(not lacks, f"the test's disc without pictures lacks {sorted(lacks)}")


# ---- the program ----

@reg(14, "an instruction of the FPU, which the CPU has not: the program stops with a mouse in the port")
def no_fpu_instructions():
    for kind in KINDS:
        bad = [f"{name}: {line.split(':', 1)[1].strip()}" for name, lines in code(kind).items() for line in lines if re.search(r"\$f\d|\t[cs]wc1|\tm[tf]c1", line)]
        expect(not bad, f"{kind}: {len(bad)}, {bad[:3]}")


@reg(15, "a section of the SDK the linker did not place")
def every_section_is_placed():
    import build
    placed = re.compile(r"\.(header|text|rodata|data|bss|scratchpad|stage_[0-9a-f]{2}|code_\d+)$")
    for kind in KINDS:
        listed = tool(build.PREFIX + "objdump", "-h", elf(kind))[1]
        strange = [name for name, flags in re.findall(r"^\s+\d+ (\S+) .*\n\s+(.*)$", listed, re.M) if "ALLOC" in flags and not placed.match(name)]
        expect(not strange, f"{kind}: {strange}")
        expect(re.search(r"^ \*?\(?.*\.ramtext", (PS1 / kind / "segasonic.map").read_text(), re.M), f"{kind}: the map does not name .ramtext")


@reg(16, "memset and memcpy call themselves without end")
def the_c_library_does_not_call_itself():
    for kind in KINDS:
        there = 0
        for name in ("memset", "memcpy", "memmove", "memcmp", "strlen"):
            lines = code(kind).get(name)
            there += lines is not None
            own = [line for line in lines or () if re.search(rf"\t(jal|j)\t[0-9a-f]+ <{name}>$", line)]
            expect(not own, f"{kind}: {name} calls itself")
        expect(there >= 3, f"{kind}: only {there} of the C library's functions are in the program")


@reg(12, "a stage's code is called while another stage's is in memory")
def resident_code_calls_no_stage():
    import overlays
    for kind in KINDS:
        known = names(kind)
        first, end = known["__room"], known["__room_end"]
        allowed = {known[name] for name in {name for _, name in overlays.ALLOWED} | set(overlays.KINDS.values()) if name in known}
        listed = tool("mipsel-none-elf-objdump", "-d", "--no-show-raw-insn", "-j", ".text", elf(kind))[1]
        # (a call at a function's end is a j)
        calls = [(line.split(":")[0].strip(), int(found[1], 16)) for line in listed.splitlines() if (found := re.search(r"\tj(?:al)?\t(?:0x)?([0-9a-f]+)", line))]
        expect(len(calls) > 3000, f"{kind}: only {len(calls)} calls read")
        bad = [f"{at} calls {to:x}" for at, to in calls if first <= to < end and to not in allowed]
        expect(not bad, f"{kind}: {len(bad)} calls into a stage's room that nobody looked at: {bad[:4]}")


@reg(40, "new code took a block of the sprites' room: 11 to 15 late with one player")
def the_sprites_have_their_room():
    # (a block is 10 KB. A number here is what the sprites were in time with: docs/ps1/STREAMING.md)
    for kind, least in (("release", 688), ("test", 612)):
        known = names(kind)
        left = (known["__arena_end"] - known["__arena_start"]) // 1024
        expect(left >= least, f"{kind}: {left} KB are left for the pictures' data, {least} are needed")


@reg(61, "the user's folder names are in the program, and another folder gives another disc")
def no_folder_names_in_the_program():
    for kind in KINDS:
        for path in (PS1 / kind).glob("*"):
            if path.suffix in (".exe", ".BIN"):
                raw = path.read_bytes()
                for word in (b"/Users/", b"/home/", str(ROOT).encode()):
                    at = raw.find(word)
                    expect(at < 0, f"{kind}/{path.name} has {word.decode()}...")


# ---- what the logic reads ----

@reg(8, "the flame machine's rods are drawn from past the table of the sprites' frames")
def nothing_past_the_frames_table():
    """(no script gets there: every number is asked for)"""
    unit_right("record_unit", ())


@reg(9, "the program stops when Mighty gets out of a trap: a table's empty entry was cut off")
def nothing_past_mightys_animations():
    line = logic("--guards", "through_volcano_1p-mighty").get("through_volcano_1p-mighty", "")
    expect("nothing read past an end" in line, line[:300] or "through_volcano_1p-mighty was not played")


@reg(11, "the game crashes when Mighty leaves a trap")
def mighty_leaves_the_trap():
    lines, said = home("menus", "through_volcano_3p-trapped")
    expect("through_volcano_3p-trapped" not in lines, lines.get("through_volcano_3p-trapped", ""))
    expect("scripts identical" in said, said[-300:])


@reg(78, "Trap Tower does not end: its last roller goes over the floor and does not break it")
def trap_tower_ends():
    import numpy as np
    import scripts
    need(BIN / "segasonic_ps1_headless", ASSETS)
    with tempfile.TemporaryDirectory() as folder:
        play, out = Path(folder) / "play.ssi", Path(folder) / "rows"
        # (a climb quick enough that a vent has left the screen before its fire is over. Not one of the scripts: the disc's sets are made from those)
        events, frames = scripts.through(ROOT / "tests/ps1/regress/plays/trap_1p.txt")
        play.write_bytes(scripts.binary_of(events, frames + 1200))
        tool(BIN / "segasonic_ps1_headless", "--ps1-input", play, "--assets", ASSETS, "--ps1-progress", out)
        rows = np.fromfile(out, np.int32).reshape(-1, 12)
    trap = rows[:, 0] == scripts.STAGE_ORDER.index(3)
    expect((trap & (rows[:, 7] != 0)).any(), "the play does not come to the end of Trap Tower")
    expect((trap & (rows[:, 8] == 0xFF)).any(), "the player is at the end of Trap Tower and the roller never breaks the floor")
    expect(rows[-1, 0] > scripts.STAGE_ORDER.index(3), "Trap Tower is not cleared")


@reg(13, "the title and the ending read the stage before, which is not in memory any more")
def the_title_after_a_stage():
    line = logic("death").get("death", "")
    expect("frames the same" in line, line[:300] or "death was not played")


@reg(17, "two tables of one name became one")
def every_table_has_its_name():
    import program
    need(PACK / "tables0.bin")
    listed = program.read(PACK / "tables0.bin")[2]
    of = {}
    for name, pointer, _ in listed:
        of.setdefault(name, set()).add(pointer)
    twice = [name for name, pointers in of.items() if len(pointers) > 1]
    expect(not twice, f"{twice} are each two tables")
    expect(len([name for name in of if name.rstrip("'") == "text_font"]) == 2, "the game's two text_font are not both there")


# ---- drawing ----

@reg(18, "lines beside a cutscene's sprites")
def scaled_sprites_keep_to_their_texels():
    unit_right("render_unit", SMALL_GPU, "lines")
    none_of("strays", *DRAWN)


@reg(19, "pieces of the picture are missing: a list is full")
def no_list_is_full():
    none_of("full", *DRAWN)


@reg(20, "a mirrored sprite at the edge of a texture page is squeezed by a column")
def the_last_column_of_a_page():
    unit_right("render_unit", SMALL_GPU, "edge")


@reg(21, "a small mirrored sprite is damaged in some builds: a variable read before it is set")
def nothing_unset_is_read():
    unit_right("render_unit", SMALL_GPU, "unset")


@reg(22, "a sprite whose window is off the screen is drawn all the same")
def windows_off_the_screen():
    unit_right("render_unit", SMALL_GPU, "window")


@reg(23, "the GPU waits for ever after an upload with an odd number of halfwords")
def uploads_are_whole_words():
    found = re.search(r"\bupload\w*\(.*?\bwords = ([^;]+);", text("ports/ps1/platform/gpu.cpp"), re.S)
    expect(found, "gpu.cpp's upload has no 'words = ' any more: look at this test")
    for w in range(1, 65):
        for h in range(1, 33):
            words = eval(found[1].replace("/", "//"), {}, {"w": w, "h": h})
            expect(words * 2 >= w * h, f"{w} x {h} halfwords are sent as {words} words")


@reg(24, "a palette's upload was put into a packet that was not finished")
def no_wrong_commands():
    none_of("wrong", *DRAWN)


@reg(25, "a full-screen sprite is missing: the GPU drops a shape over 1023 x 511")
def large_sprites_are_cut():
    unit_right("render_unit", SMALL_GPU, "large")


@reg(26, "sprites lie over one another in VRAM after a change of set")
def one_sprite_a_cell():
    unit_right("sprites_unit", ("ports/ps1/common/lz4_block.c",))


@reg(27, "the title's largest sprites never come: the room to unpack them is too small")
def the_largest_sprites_fit():
    import sprites
    need(PACK / "sprites.dir", PACK / "disc")
    sizes = {(entry[0], entry[3]): (entry[8] * entry[9] // (1 if entry[3] & sprites.BITS8 else 2), entry[5]) for entry in struct.iter_unpack(sprites.ENTRY, (PACK / "sprites.dir").read_bytes()[8:])}
    room = {int(a): int(c) for a, _, c in map(str.split, tool(unit_program(), "needs")[1].splitlines())}
    for number, bytes_ in room.items():
        raw = (PACK / f"disc/SPR_{number:02X}.BIN").read_bytes()
        count, blocks = struct.unpack_from("<2H", raw, 4)
        for key, in struct.iter_unpack("<I", raw[16 + 8 * blocks:16 + 8 * blocks + 4 * count]):
            size, packed = sizes[key >> 10, key >> 8 & 3]
            expect(packed & sprites.RAW or size <= bytes_, f"set {number:02X}: the sprite {key >> 10:06X} is {size} bytes, the room {bytes_}")
    none_of("missing", "menus", "death")


def unit_program():
    from lib import unit
    return unit("render_unit", *SMALL_GPU)


@reg(28, "remains of a sprite that erases others stay in the next picture")
def the_mask_bits_are_cleared():
    unit_right("render_unit", SMALL_GPU, "erased")


@reg(55, "the sparkles at a stage's end take the GPU over a field")
def the_gpu_has_time_to_spare():
    import render
    for name in DRAWN:
        made = rows(name)["ticks"]
        most = made.max() * 100 / render.FIELD_TICKS
        expect(most <= render.GPU_MOST, f"{name}: {most:.0f} % of a field in frame {made.argmax()}, {render.GPU_MOST:.0f} are allowed")


# ---- data ----

@reg(31, "Eggman's lettering is unreadable: its black outline is white")
def eggmans_lines_have_their_outline():
    import sprites
    need(BIN / "segasonic_ps1_headless", ASSETS, PACK / "tables0.bin")
    OUT.mkdir(parents=True, exist_ok=True)
    made = OUT / "graphics.bin"
    tool(BIN / "segasonic_ps1_headless", "--assets", ASSETS, "--ps1-graphics", made)
    sprites.graphics = made.read_bytes()
    made.unlink()
    try:
        with SIMULATOR:
            sprites.check_lines()
    except SystemExit as error:
        raise Failed(str(error)) from None
    if sprites.GRAPHICS.exists():
        expect(sprites.GRAPHICS.read_bytes() == sprites.graphics, "build/ps1pack/graphics.bin is not what the program makes: make ps1-data")


@reg(32, "sprites are missing that no test had met: Ray in stage 0B, the names' entry")
def every_sprite_is_on_the_disc():
    import sprites
    need(PACK / "disc/SPR_ALL.BIN", PACK / "tables0.bin")
    raw = (PACK / "disc/SPR_ALL.BIN").read_bytes()
    count, index = struct.unpack_from("<2I", raw, 4)
    there = {entry & 0xFFFFFF for entry, _ in struct.iter_unpack("<2I", raw[2048:2048 + 8 * count])}
    with SIMULATOR:
        asked = sprites.frames()
    lacks = [f"{address:06X}" for address, *_ in asked if address not in there]
    expect(not lacks, f"{len(lacks)} of the game's sprites are not in SPR_ALL.BIN: {lacks[:6]}")
    none_of("missing", *DRAWN)
    none_of("tiles_missing", *DRAWN)


@reg(33, "every background tile is scrambled")
def the_tiles_are_the_games():
    need(PACK / "graphics.bin", PACK / "tiles_00.bin")
    OUT.mkdir(parents=True, exist_ok=True)
    made = OUT / "verify_tiles"
    tool("cc", "-O2", "-w", ROOT / "tools/ps1/pack/verify_tiles.c", ROOT / "ports/ps1/common/lz4_block.c", "-lm", "-o", made)
    tool(made, PACK / "graphics.bin", *sorted(PACK.glob("tiles_??.bin")))


@reg(34, "a mix of old and new data on the disc: 'the set's sounds'")
def the_disc_has_the_data_that_was_made():
    import disc
    need(PACK / "disc", PS1 / "release/segasonic.bin")
    pairs = [(PACK / "sound_common.bin", "SOUND.BIN")]
    pairs += [(path, f"{path.stem.split('_')[0].upper()}_{path.stem.split('_')[1].upper()}.BIN") for path in [*PACK.glob("tiles_??.bin"), *PACK.glob("sound_??.bin")]]
    expect(len(pairs) > 30, f"only {len(pairs)} files were made")
    for path, name in pairs:
        if (PACK / "disc" / name).exists():
            expect((PACK / "disc" / name).read_bytes() == path.read_bytes(), f"{name} is not {path.name} as it is now: make ps1-data")
    lying = disc.lying(PS1 / "release/segasonic.bin")
    with open(PS1 / "release/segasonic.bin", "rb") as image:
        for path in sorted((PACK / "disc").iterdir()):
            first, size = lying[path.name]
            image.seek(first * disc.SECTOR)
            whole = image.read(-(-size // 2048) * disc.SECTOR)
            on = b"".join(whole[at + 24:at + 24 + 2048] for at in range(0, len(whole), disc.SECTOR))[:size]
            expect(on == path.read_bytes(), f"the release's {path.name} is not the one in build/ps1pack/disc: make ps1")


@reg(35, "the memory card's icon is blue and pink in place of grey")
def a_grey_icon_stays_grey():
    try:
        from PIL import Image
    except ImportError:
        raise Skipped("no Pillow") from None
    import art
    # (greys of 32 kinds, and every third pixel one of many strong colours: a palette of averages mixes them)
    picture = Image.new("RGBA", (16, 16))
    grey = [(x + 2 * y) % 3 != 0 for y in range(16) for x in range(16)]
    picture.putdata([((at * 7 & 0xF8,) * 3 if is_grey else (at * 40 & 0xF8, at * 88 & 0xF8, at * 136 & 0xF8)) + (255,) for at, is_grey in enumerate(grey)])
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "card_icon.png"
        picture.save(path)
        palette, numbers = art.icon(path)
    parts = [(palette[number] & 31, palette[number] >> 5 & 31, palette[number] >> 10 & 31) for number in numbers]
    bad = [part for is_grey, part in zip(grey, parts) if is_grey and max(part) - min(part) > 1]
    expect(not bad, f"{len(bad)} grey pixels have another colour: {bad[:3]}")


# ---- sprites from the disc in time ----

@reg(36, "a character's most common pictures went first, and came late")
def common_animations_stay():
    unit_right("store_unit", (), "common")


@reg(37, "late sprites when a player joins, at a stage's start and in Volcanic Vault")
def what_comes_is_read_before():
    unit_right("store_unit", (), "ahead")


@reg(38, "the tests on the Mac gave the renderer another room than the console has")
def one_function_says_the_room():
    for path in ("ports/ps1/platform/gpu.cpp", "tools/ps1/render/render_host.c"):
        body = text(path)
        expect(len(re.findall(r"\brender_memory_needs\(", body)) == 1 and re.search(r"\brender_memory\(", body), f"{path} does not ask render_memory_needs for the room")
        expect(not re.search(r"render_memory\([^;]*\b\d{4,}", body), f"{path} gives the renderer a room of its own")


# ---- sound ----

def sounds():
    need(BIN / "segasonic_ps1_headless", ASSETS, PACK / "songs.txt", PACK / "sound_ps1.c")


@reg(43, "the last note sounds on while the disc is read")
def no_note_stays_on_in_a_load():
    sounds()
    code_, said = python("tools/ps1/sound/loads.py", good=False)
    expect(code_ == 0, said[-300:])


@reg(44, "the sound stops for good: the timer's target is 0xFFFF, which never comes")
def the_timers_target():
    found = re.search(r"^void target\(uint16_t when\) \{.*\}$", text("ports/ps1/platform/sound.cpp"), re.M)
    expect(found, "sound.cpp's target() is not one line any more: look at this test")
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "target.cpp"
    source.write_text(f"""#include <cstdint>
#include <cstdio>
struct {{ uint32_t target; }} COUNTERS[3];
{found[0]}
int main() {{
    for (uint32_t when = 0; when < 65536; when++) {{
        target(static_cast<uint16_t>(when));
        const uint32_t made = COUNTERS[2].target;
        if (made == 0 || made == 0xFFFF || ((made - when) & 0xFFFF) > 2) return printf("for %u the target is %u; ", when, made), 1;
    }}
}}
""")
    tool("c++", "-std=c++20", "-w", source, "-o", OUT / "target")
    code_, said = tool(OUT / "target", good=False)
    expect(code_ == 0, said)


@reg(46, "the sound's timer waits for a time just after its count goes round, which is missed now and then")
def the_timer_waits_past_the_round():
    source = text("ports/ps1/platform/sound.cpp")
    found = re.search(r"^constexpr uint16_t kRound = .*;\n.*pastTheRound.*$", source, re.M)
    expect(found, "sound.cpp has no pastTheRound() any more: look at this test")
    bare = [line.strip() for line in source.splitlines() if re.search(r"(?<!void )\btarget\((?!pastTheRound)", line)]
    expect(not bare, f"a target set without it: {bare}")
    OUT.mkdir(parents=True, exist_ok=True)
    made = OUT / "round.cpp"
    made.write_text(f"""#include <cstdint>
#include <cstdio>
{found[0]}
int main() {{
    for (uint32_t when = 0; when < 65536; when++) {{
        const uint32_t at = pastTheRound(static_cast<uint16_t>(when));
        if (at < 32 || at == 0xFFFF || ((at - when) & 0xFFFF) > 80) return printf("for %u it waits until %u; ", when, at), 1;
    }}
}}
""")
    tool("c++", "-std=c++20", "-w", made, "-o", OUT / "round")
    code_, said = tool(OUT / "round", good=False)
    expect(code_ == 0, said)


@reg(45, "the sound's timer is taken for stopped, and started again while it runs")
def the_timer_is_let_alone():
    """soundWatch() with made up times: two looks in one field (after a long frame), one just after a set changed, and a timer that does stand still"""
    found = re.search(r"^void ps1::soundWatch\(\) \{\n.*?^\}$", text("ports/ps1/platform/sound.cpp"), re.M | re.S)
    expect(found, "sound.cpp has no soundWatch() any more: look at this test")
    OUT.mkdir(parents=True, exist_ok=True)
    source = OUT / "watch.cpp"
    source.write_text(f"""#include <cstdint>
#include <cstdio>
struct {{ uint32_t value; }} COUNTERS[3];
struct {{ uint32_t batches; }} sound_counts;
uint16_t s_looked;
bool s_timed = true, s_paused = false;
namespace ps1 {{ struct {{ uint32_t lost; }} g_soundTime; void soundWatch(); }}
void goOn() {{ s_looked = static_cast<uint16_t>(COUNTERS[1].value); }}
{found[0]}
static uint32_t look(uint32_t line, uint32_t batches) {{
    COUNTERS[1].value = line & 0xFFFF;
    sound_counts.batches = batches;
    ps1::soundWatch();
    return ps1::g_soundTime.lost;
}}
int main() {{
    look(1000, 10);
    if (look(1263, 14)) return printf("started again in a field with four batches; "), 1;
    if (look(1293, 14)) return printf("started again 30 lines after the last look, with no batch due yet; "), 1;
    look(1526, 18);
    COUNTERS[1].value = 1770;
    goOn();
    if (look(1789, 18)) return printf("started again 19 lines after a set changed; "), 1;
    look(2052, 22);
    if (look(2315, 22) != 1) return printf("a timer that stands still for a field is not started again; "), 1;
    if (look(65500, 30) != 1 || look(65500 + 263, 34) != 1) return printf("started again where the line's counter goes round; "), 1;
}}
""")
    tool("c++", "-std=c++20", "-w", source, "-o", OUT / "watch")
    code_, said = tool(OUT / "watch", good=False)
    expect(code_ == 0, said)


@reg(76, "the first build in a fresh clone fails now and then: several threads compile one library")
def one_thread_compiles():
    _, said = python("tests/ps1/regress/encoder_threads.py")
    expect(said == "1", f"{said[-300:]} threads of six compile adpcm_encode.dylib, some at the same time")


@reg(47, "SOUND TEST is silent for some songs")
def sound_test_has_every_song():
    sounds()
    code_, said = python("tools/ps1/sound/songs.py", good=False)
    expect(code_ == 0, said[-500:])


HEARD = ("menus", "attract", "death", "stage_11", "through_opening_1p")


@once
def compared():
    sounds()
    _, said = python("tools/ps1/sound/compare.py", *HEARD, good=False, timeout=120)
    return said


@reg(48, "the SEGA jingle is 4 semitones off: two instruments are not in the sets")
def the_jingles_instruments():
    said = compared()
    for name in HEARD:
        line = next((line for line in said.splitlines() if line.startswith(name + ":")), "")
        expect(" 0 missing" in line, line[:300] or said[-300:])


@reg(49, "the sound program goes round without end where a set has no song")
def a_set_without_the_song():
    expect(f"{len(HEARD)} of {len(HEARD)} scripts with the same events" in compared(), compared()[-500:])
    host = ROOT / "build/ps1sound/sound_host"    # (compare.py's)
    field = 16107950 // 60
    with tempfile.TemporaryDirectory() as folder:
        for number in range(10):    # (OPTIONS > SOUND TEST's playlists, asked for with a stage's set: it has few of their songs)
            does = f"0 s 5\n{59 * field} r 81 {number:X}\n{1200 * field} e\n"
            try:
                done = subprocess.run([host, PACK, Path(folder) / "events", Path(folder) / "sound"], input=does, capture_output=True, text=True, timeout=20)
            except subprocess.TimeoutExpired:
                raise Failed(f"playlist {number} with stage 05's set: not over after 20 s, for 20 s of play") from None
            expect(done.returncode == 0, f"playlist {number} with stage 05's set: {done.returncode} {done.stderr[-200:]}")


# ---- pads ----

@once
def pads():
    return tool("make", "-s", "test-pads", good=False)


@reg(50, "the cross takes long to get up to speed")
def the_cross_is_quick():
    code_, said = pads()
    expect(code_ == 0, said[-300:])
    found = {name: int(value) for name, value in re.findall(r"(BALL_START|BALL_RISE) = (\d+)", text("ports/ps1/platform/ball.h"))}
    expect(found["BALL_START"] >= 24 and found["BALL_RISE"] <= 4, f"{found}: the user found 12 and 12 late")


@reg(52, "a DualShock's stick at rest rolls the ball: the dead zone is the PC's")
def the_sticks_dead_zone():
    code_, said = pads()
    expect(code_ == 0, said[-300:])
    found = re.search(r"#ifdef SEGASONIC_PS1\n#define DEAD_ZONE_AT_FIRST (\d+)", text("console/console.c"))
    expect(found and int(found[1]) >= 30, f"{found and found[1]} % at first; a DualShock rests up to 38 of 127 from the middle, 30 %")


@reg(53, "the second pad shakes at the end of the player select")
def a_choice_is_no_hit():
    unit_right("vitality_unit", ())


# ---- speed, in the CPU's own cycles ----

@reg(57, "single frames over a field: a large sprite takes 12 cycles a byte to unpack")
def unpacking_is_quick():
    need(PACK / "sprites.dir")
    with SIMULATOR:
        code_, said = python("tools/ps1/sim/check_unpack.py", good=False)
    expect(code_ == 0, said[-300:])
    cycles = float(re.search(r"([\d.]+) in assembly", said)[1])
    expect(cycles <= 7.4, f"{cycles} cycles a byte, 7.2 is what it took")


# ---- building ----

@reg(60, "a fresh clone does not build")
def what_a_fresh_clone_needs():
    """(the clone itself is made in the full command)"""
    make = text("tools/ps1/pack/make.py")
    for word in ('"tools/ps1/census/census.py"', '"tools/ps1/census/sound.py"', '"tools/ps1/test/scripts.py"'):
        expect(word in make, f"make ps1-data does not make what {word} gives")
    listed = tool("git", "ls-files", "tools", "ports", "tests", "CMakeLists.txt", "Makefile")[1].splitlines()
    ours = set(listed)
    for path in listed:
        if path.endswith(".py"):
            for name in re.findall(r"ROOT / \"((?:tools|ports|tests)/[\w./-]+\.\w+)\"", text(path)):
                expect(name in ours or (ROOT / name).is_dir(), f"{path} needs {name}, which is not in git")


@reg(62, "the PC build's menu shows the PS1's version")
def the_menus_picture():
    lines, said = home("menus", "through_volcano_3p-trapped")
    expect("menus" not in lines, lines.get("menus", ""))
    expect("scripts identical" in said, said[-300:])


@reg(63, "the guide names another ROM set than the one the tools take")
def the_guides_rom_set():
    guide = text("docs/ps1/BUILD.md")
    expect("`sonic`" in guide and "Japan, rev. C" in guide, "docs/ps1/BUILD.md does not name MAME's `sonic` (Japan, rev. C)")
    of = re.search(r"of (\d+) files", guide)
    files = set(re.findall(r'^    "([em]pr-[\w.]+)": \(', text("tools/sonic_rom.py"), re.M))
    expect(of and int(of[1]) == len(files), f"the guide says {of and of[1]} files, the tools read {len(files)}")
    for line in re.findall(r"^python3 -m pip install (.+)$", guide, re.M):
        expect("#" not in line.split("  ")[0], f"'{line}' fails in zsh")


@reg(79, "OPTIONS > TRACKBALL: Sonic blinks after he has walked off the screen, and the second time CONTINUE comes")
def nothing_is_lost_in_trackball():
    import numpy as np
    need(BIN / "segasonic_ps1_headless", ASSETS, SCRIPTS / "trackball.ssi")
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "rows"
        tool(BIN / "segasonic_ps1_headless", "--ps1-input", SCRIPTS / "trackball.ssi", "--assets", ASSETS, "--ps1-progress", out, "--video-dir", folder,
             *(part for frame in range(1410, 1426) for part in ("--video-dump", frame)))
        rows = np.fromfile(out, np.int32).reshape(-1, 12)
        pictures = [(Path(folder) / f"frame_{frame}.bmp").read_bytes() for frame in range(1410, 1426)]
    health = rows[1010:2700, 4]
    falls = int((np.diff(health) < 0).sum())
    expect(falls >= 2, f"the script walks Sonic off the screen {falls} times, not twice: the test looks at nothing")
    expect(not ((health[1:] < 16) & (health[:-1] < 16)).any(), "Sonic loses his vitality in TRACKBALL: CONTINUE comes after the second fall")
    # (he stands in the middle then: how much of his blue is there. The pictures are bitmaps of 24 bits, 320 across, from the bottom up)
    blue = [sum(picture[54 + 960 * (223 - y) + 3 * x:][:3] == b"\xd0\0\0" for y in range(85, 130) for x in range(150, 185)) for picture in pictures]
    expect(min(blue) > 50, f"Sonic blinks after he has come back: {blue.count(0)} of {len(blue)} pictures are without him")


# ---- the tests themselves ----

@reg(64, "the reference has the fault it is there to find")
def the_reference_is_upstreams():
    for path in (ROOT / "ports/ps1/host").glob("*.c"):
        expect("console_prepare_sprites(" not in re.sub(r"/\*.*?\*/", "", path.read_text(), flags=re.S), f"{path.name} prepares the sprites a second time, for the reference too")
    need(BIN / "segasonic_home_headless", SCRIPTS / "menus.txt")
    import check_home
    with tempfile.TemporaryDirectory() as folder:
        made = check_home.play("through_stage_0B_1p", True, Path(folder))
    kept = {row.split()[0]: row.split()[1:] for row in check_home.REFERENCE.read_text().splitlines() if row and row[0] != "#"}
    expect(made == kept["through_stage_0B_1p"], "the reference is not what upstream's console build makes of through_stage_0B_1p")


@reg(65, "the state's hashes differ at random: two numbers are taken for an address")
def two_numbers_are_no_address():
    unit_right("state_unit", ("ports/headless/state/state_places.c", "ports/headless/state/state_table.c", "libraries"))


@reg(66, "the scripts die in the first tenth of a stage")
def every_stage_is_played_to_its_end():
    import numpy as np
    import scripts
    need(BIN / "segasonic_ps1_headless", ASSETS)
    cleared = set()
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "rows"
        for path in sorted(SCRIPTS.glob("through_*_1p.ssi")):
            if path.stem.removeprefix("through_") not in {one.stem for one in scripts.THROUGH.glob("*.txt")}:
                continue
            tool(BIN / "segasonic_ps1_headless", "--ps1-input", path, "--assets", ASSETS, "--ps1-progress", out)
            stages = np.fromfile(out, np.int32).reshape(-1, 12)[:, 0]
            # (a stage started by the script itself is no stage cleared)
            set_at = {frame for frame, what, *_ in scripts.scripts()[path.stem][0] if what == "stage"}
            for frame in np.flatnonzero(np.diff(stages) == 1).tolist():
                if not any(abs(frame - at) < 120 for at in set_at):
                    cleared.add(int(stages[frame]))
    lacks = [f"{scripts.STAGE_ORDER[at]:02X}" for at in range(len(scripts.STAGE_ORDER) - 1) if at not in cleared]
    expect(not lacks, f"no script clears stage {', '.join(lacks)}")


@reg(67, "'the same as the PC' with nothing compared")
def nothing_compared_is_no_pass():
    import argparse
    import idle
    import run
    ram = bytes(2 << 20)
    known = {"render_counts": 0x80010000, "g_soundTime": 0x80010100}
    with contextlib.redirect_stdout(None):
        said = idle.result(argparse.Namespace(frames=1000), known, ram, 1000, 0, [], {(2, 0), (3, 0), (4, 0), (5, 0)})
    expect(said, "idle.py passes when it looked at nothing")
    reference = ROOT / "build/ps1test/reference/menus.compact"
    need(reference)
    kept, run.compare.expected = run.compare.expected, lambda name: (0, [])
    try:
        for frames, wanted, what in ((0, 0, "of no frames"), (0, 4001, "that never got to a frame"), (100, 4001, "that stopped half way")):
            with tempfile.TemporaryDirectory() as folder:
                memory = bytearray(1 << 20)
                struct.pack_into(f"<{run.HEAD}I", memory, 0x1000, 0x52545353, 1, frames, wanted, *[0] * (run.HEAD - 5), 32)
                first = [int(row.split()[0], 16) for row in reference.read_text().splitlines()[:frames:32]]
                struct.pack_into(f"<{len(first)}I", memory, 0x1000 + 4 * run.HEAD, *first)
                (Path(folder) / "ram.bin").write_bytes(memory)
                (Path(folder) / "log.txt").write_text("")
                expect(not run.check("menus", Path(folder), 0x1000)[0], f"run.py passes a run {what}")
    finally:
        run.compare.expected = kept


@reg(68, "a check that failed without a word was not reported")
def silent_failures_are_told():
    import check_logic
    with tempfile.TemporaryDirectory() as folder:
        program = Path(folder) / "program"
        program.write_text("#!/bin/sh\nexit 3\n")
        program.chmod(0o755)
        kept, check_logic.build.MIPSIM = check_logic.build.MIPSIM, program
        try:
            said = check_logic.play("none", 8, "none", Path(folder) / "made", None)
        finally:
            check_logic.build.MIPSIM = kept
    expect(said, "check_logic.py takes a program that ended with 3 for one that is right")


@reg(69, "the game plays by itself: the emulator reads the Mac's gamepad")
def no_gamepad_of_the_macs():
    launchers = [path for path in (ROOT / "tools/ps1").rglob("*.py") if re.search(r"\bREDUX, \"-cli\"", path.read_text())]
    expect(len(launchers) >= 3, f"only {len(launchers)} programs start PCSX-Redux: look at this test")
    for path in launchers:
        expect(re.search(r"for port = 1, 2 do PCSX\.settings\.pads\[port\]\.PadType = 'Keyboard' end", path.read_text()), f"{path.relative_to(ROOT)} leaves the Mac's gamepad on")


@reg(71, "a program is built again while a run plays it: its numbers are wrong")
def no_build_under_a_run():
    from lib import make
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        ask = "import sys; from pathlib import Path; sys.path.insert(0, sys.argv[1]); import make; make.hold(Path(sys.argv[2]), sys.argv[3] == 'building')"

        def other(what):
            return tool(sys.executable, "-c", ask, ROOT / "tools/ps1/exe", folder, what, good=False)

        with make.hold(folder):
            expect(other("plays")[0] == 0, "two runs cannot play one program")
            code_, said = other("building")
            expect(code_ != 0 and "played by a run" in said, "a program can be built while a run plays it")
        with make.hold(folder, True):
            expect(other("plays")[0] != 0, "a run can start while its program is built")
        expect(other("building")[0] == 0, "a run that is over still holds its program")
    expect("with hold(folder, True):" in text("tools/ps1/exe/make.py"), "make.program does not hold the folder")
    for name in ("run.py", "idle.py", "play.py"):
        expect("= make.hold(folder)" in text(f"tools/ps1/exe/{name}"), f"{name} does not hold the program it plays")


@reg(77, "two runs of one program at once: one is played with the other's settings")
def one_run_at_a_time_changes_the_program():
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        exe = folder / "segasonic.exe"
        exe.write_bytes(bytes(0x1000))
        ask = """import sys, time; from pathlib import Path; sys.path.insert(0, sys.argv[1]); import run
folder, mine = Path(sys.argv[2]), int(sys.argv[3])
for _ in range(20):
    with run.patched(folder, {0x80010000: mine, 0x80010010: mine}):
        time.sleep(0.005)
        raw = (folder / "segasonic.exe").read_bytes()
        if raw[0x800] != mine or raw[0x810] != mine:
            sys.exit("a run's image is made with another's settings")
"""
        with ThreadPoolExecutor(3) as pool:
            for code_, said in pool.map(lambda mine: tool(sys.executable, "-c", ask, ROOT / "tools/ps1/exe", folder, mine, good=False), (1, 2, 3)):
                expect(code_ == 0, said[-200:])
        expect(exe.read_bytes() == bytes(0x1000), "the program is not as it was after the runs")


@reg(72, "a run ends too early on a busy Mac: its limit is in the Mac's seconds")
def the_limit_is_in_fields():
    import run
    expect("blanks < %d" in run.LUA and not re.search(r"os\.(time|clock)", run.LUA), "run.py's Lua does not count fields")
    body = re.search(r"^def redux\(.*?(?=^def )", text("tools/ps1/exe/run.py"), re.S | re.M)[0]
    expect("timeout" not in body, "run.py ends PCSX-Redux after some of the Mac's seconds")
