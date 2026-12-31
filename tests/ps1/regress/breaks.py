"""Each problem of docs/ps1/REGRESSIONS.md put back, for tools/ps1/prove_regress.py: the test of that number has to fail with it.
Break(edits, steps, drawn, stops): 'edits' are (file, old text, new text); 'steps' what has to be made again; 'drawn' the scripts to draw;
'stops' a pattern of what a step says when the build itself refuses the problem."""
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

PY = sys.executable
HOST = (("make", "-s", "host"),)
EXE = ((PY, "tools/ps1/exe/make.py", "release"), (PY, "tools/ps1/exe/make.py", "test", "--script"))
RENDER, SPRITES, STORE, SETS = (f"ports/ps1/render/{name}.c" for name in ("render", "sprites", "store", "sets"))
MAKE, RUN, IDLE, PLAY, DISC, LINK = (f"tools/ps1/exe/{name}" for name in ("make.py", "run.py", "idle.py", "play.py", "disc.py", "link.ld"))
PACK = "tools/ps1/pack/"


@dataclass
class Break:
    edits: list
    steps: tuple = ()
    drawn: str = ""
    stops: str = ""
    # {file: a function of its bytes}: data as it must not be
    data: dict = field(default_factory=dict)


def pack(name):
    return ((PY, f"{PACK}{name}.py"),)


def flipped(raw):
    middle = len(raw) // 2
    return raw[:middle] + bytes((raw[middle] ^ 0xFF,)) + raw[middle + 1:]


CD, GPU, GAME, SOUND = (f"ports/ps1/platform/{name}.cpp" for name in ("cd", "gpu", "game", "sound"))

BREAKS = {
    # disc
    6: Break([(DISC, 'folder / "discs" / f"{named or script}.bin"', 'folder / f"{named or script}.bin"')]),
    7: Break([(DISC, "    image.unlink(missing_ok=True)", "    ")]),
    70: Break([(DISC, 'PACKED.glob("SOUND*.BIN"))', 'PACKED.glob("SOUND_??.BIN"))')]),
    # program
    8: Break([("src/game.h", "if (tile >= SPRITE_FRAME_RECORDS * 8u)", "if (tile >= 0x10000u)")]),
    9: Break([(PACK + "program.py", "while piece.data[end:end + 4] == bytes(4):", "while False:")], pack("blocks")),
    # (its test is in full.py)
    10: Break([("src/system/main.c", "if (game->stage == 0x10u && source ==", "if (game->stage == 0xFFu && source ==")]),
    11: Break([("src/player/carried_states.c", "if (current_object->animation != NULL)", "if (true)")], HOST),
    12: Break([(PACK + "overlays.py", "            if other.stages is None:\n                file =", "            if other.stages is None:\n                continue\n                file =")], EXE),
    13: Break([(PACK + "blocks.py", 'FLOOR_TABLES = ("stage_floor_blocks", "stage_floor_block_bounds", "stage_restart_points")', "FLOOR_TABLES = ()")], pack("blocks")),
    14: Break([(MAKE, '"-msoft-float", "-mno-llsc"', '"-mhard-float", "-mno-llsc"'), (MAKE, "if floats := FPU.findall(", "if floats := (lambda text: [])(")], EXE),
    15: Break([(LINK, " .ramtext)", ")"), (MAKE, 'sys.exit(f"sections link.ld', 'print(f"sections link.ld')], EXE),
    16: Break([("ports/ps1/game/libc.c", '#pragma GCC optimize ("no-tree-loop-distribute-patterns")', "")], EXE, stops="stack 8001"),
    78: Break([("src/objects/stage_03.c", "	if (current_object->parent->handler != spiked_roller_update)\n", "")], HOST),
    17: Break([(PACK + "program.py", "while name in used:", "while False:")]),
    40: Break([(RENDER, "#define REGIONS_MOST    512u", "#define REGIONS_MOST    4096u")], EXE),
    61: Break([("tools/ps1/sim/build.py", 'f"-ffile-prefix-map={ROOT}/="', '"-DNO_MAP"')], EXE),
    # drawing
    18: Break([(RENDER, "if (side->to <= side->from || side->u_to < 0 || side->u_to > 255\n\t\t|| !quad_inside(&shown, side->first - side->from, side->end - 1 - side->from, u, u + (int)size - 1))",
                "(void)shown;\n\tif (side->to <= side->from)")], HOST, "through_opening_1p"),
    19: Break([(SETS, "which == 5u ? 16384u", "which == 5u ? 4096u")], HOST, "stage_05"),
    20: Break([(RENDER, "if (u1 > 255 && x1 - x0 != u1 - u0)", "if (u1 > 255)")]),
    21: Break([(RENDER, "	side->from = side->first;\n	side->u_from = 0;\n	best = 1 << 30;", "	best = 1 << 30;")]),
    22: Break([(RENDER, "level >= (uint32_t)mix.count || clip->x0 >= clip->x1 || clip->y0 >= clip->y1", "level >= (uint32_t)mix.count")]),
    23: Break([("ports/ps1/platform/gpu.cpp", "words = (w * h + 1) / 2;", "words = w * h / 2;")]),
    24: Break([(RENDER, "					cells_close(draw);\n					palette = palette_for(draw->layer->slot, number);", "					if (run->head)\n						packet_at = run->to;\n					palette = palette_for(draw->layer->slot, number);\n"
                "					if (run->head)\n						run->room -= (uint32_t)(packet_at - run->to), run->to = packet_at;\n					cells_close(draw);")], HOST, "menus"),
    25: Break([(RENDER, "across.end - across.first > 1000", "across.end - across.first > 100000"), (RENDER, "down.end - down.first > 490", "down.end - down.first > 100000")]),
    26: Break([(SPRITES, "cells[page][row & 15u] |= taken[page][row & 15u] & bit;", "cells[page][row & 15u] |= bit;")]),
    27: Break([(SETS, "which == RENDER_SCENES ? 98304u", "which == RENDER_SCENES ? 16384u")], HOST, "menus"),
    28: Break([(RENDER, "	if (packet_room(2u))\n		packet_add(strand, 1u)[0] = GP0_MASK;\n}", "}")]),
    55: Break([(RENDER, "if (frame->sparse && packet_at + sparse_frames[frame->sparse - 1u].count * 5u", "if (false && packet_at + sparse_frames[frame->sparse - 1u].count * 5u"),
               (RENDER, "if (frame->sparse && packet_at + sparse_frames[frame->sparse - 1u].count * 10u", "if (false && packet_at + sparse_frames[frame->sparse - 1u].count * 10u")], HOST,
              "through_ice_1p through_desert_1p through_opening_1p"),
    # data
    31: Break([("ports/ps1/host/ps1_host.c", "	if (graphics_path)\n", "	console_prepare_sprites(game_sprites, GAME_SPRITES_SIZE);\n	if (graphics_path)\n")], HOST),
    32: Break([(PACK + "layout.py", 'put("SPR_ALL.BIN", all_file(frames, data))', 'put("SPR_ALL.BIN", all_file({key: frames[key] for key in {key for one in uses(frames, animations()[0])[0] for key in one} if key in frames}, data))')],
              pack("layout"), "menus"),
    33: Break([(PACK + "tiles.py", "[0, 2, 1, 3, 4, 6, 5, 7]", "[0, 1, 2, 3, 4, 5, 6, 7]")], pack("tiles")),
    34: Break([], data={"build/ps1pack/disc/SOUND_05.BIN": flipped}),
    35: Break([(PACK + "art.py", "    while len(kinds := sorted(set(pixels) - {0})) > COLOURS:", "    return pens([small.convert(\"RGB\")], [alpha])[0], pens([small.convert(\"RGB\")], [alpha])[1][0]\n    while len(kinds := sorted(set(pixels) - {0})) > COLOURS:")]),
    # sprites in time
    36: Break([(STORE, " + store.turn[block] * RARER", "")]),
    37: Break([(STORE, "return !store.characters || (store.characters", "return (store.characters")]),
    38: Break([("tools/ps1/render/render_host.c", "	render_memory_needs(render_set(), &words, &unpack);", "	words = 16384u;\n	unpack = 98304u;")]),
    # sound
    43: Break([("ports/ps1/sound/layer.c", "			sound_counts.songs_cut++;\n			sound_music_ends();", "			sound_counts.songs_cut++;")]),
    44: Break([("ports/ps1/platform/sound.cpp", "static_cast<uint16_t>(when + 1) < 2 ? 1 : when", "when")]),
    45: Break([(SOUND, "    if (static_cast<uint16_t>(line - s_looked) < 100) return;\n", "")]),
    46: Break([(SOUND, "static_cast<uint16_t>(when + 1) <= kRound ? kRound : when", "when")]),
    47: Break([(PACK + "sounds.py", "for song in range(PLAYLISTS)}", "for song in range(2)}")], pack("sounds")),
    48: Break([(PACK + "sounds.py", 'sorted((ROOT / "build/ps1test/scripts").glob("*.ssi"))', "()")], pack("sounds")),
    49: Break([("ports/ps1/sound/layer.c", "{ 0xFF, 0x01, 1, 0, 0x7F, 0xFF, 0x2F }", "{ 0xFF, 0x2F, 0, 0, 0, 0, 0 }")]),
    # pads
    50: Break([("ports/ps1/platform/ball.h", "BALL_START = 24, BALL_RISE = 4", "BALL_START = 12, BALL_RISE = 12")]),
    52: Break([("console/console.c", "#ifdef SEGASONIC_PS1\n#define DEAD_ZONE_AT_FIRST 30", "#ifdef SEGASONIC_PS1\n#define DEAD_ZONE_AT_FIRST 12")]),
    79: Break([("console/console.c", "	if (game->players[0].object != NULL)\n	{\n		game->players[0].object->health", "	if (false)\n	{\n		game->players[0].object->health")], HOST),
    53: Break([("ports/ps1/game/vitality.c", "const bool plays = console_in_game();", "const bool plays = true;")]),
    # speed
    57: Break([("ports/ps1/common/lz4_block.S", "	sltiu  $at, length, 24\n	beqz   $at, given_long", "	sltiu  $at, length, 30000\n	beqz   $at, given_long"),
               ("ports/ps1/common/lz4_block.S", "	sltiu  $at, length, 24\n	beqz   $at, match_long", "	sltiu  $at, length, 30000\n	beqz   $at, match_long")]),
    # building
    60: Break([(PACK + "make.py", 'ROOT / "tools/ps1/census/sound.py"', 'ROOT / "tools/ps1/census/" / "sounds.py"')]),
    76: Break([(PACK + "sounds.py", "    with _encoder_made:\n", "    if True:\n")]),
    62: Break([("CMakeLists.txt", 'sonic_game_ps1 PUBLIC SEGASONIC_CONSOLE SEGASONIC_PS1 SEGASONIC_VERSION="${PROJECT_VERSION}"', 'sonic_game_ps1 PUBLIC SEGASONIC_CONSOLE SEGASONIC_PS1 SEGASONIC_VERSION="PS1"')], HOST),
    63: Break([("docs/ps1/BUILD.md", "MAME's `sonic` (Japan, rev. C)", "the arcade's `sonic` (World)")]),
    # the tests
    64: Break([("ports/ps1/host/ps1_host.c", "#ifndef SEGASONIC_PS1\n", "#ifndef SEGASONIC_PS1\n	console_prepare_sprites(game_sprites, GAME_SPRITES_SIZE);\n")], HOST),
    65: Break([("ports/headless/state/state_notes.c", "(state_function_of(word) ? 1u : pointer_hash(word))", "pointer_hash(word)")]),
    66: Break([], ((PY, "tools/ps1/test/scripts.py"),), 
              data={f"tests/ps1/through/{name}_1p.txt": lambda raw: raw[:len(raw) // 3].rsplit(b"\n", 1)[0] + b"\n" for name in ("stage_0C", "whole")}),
    67: Break([(RUN, "and frames == wanted and frames > 0", "and frames == wanted"), (IDLE, " and looked * MOST >= asked.frames and {mode for mode, _ in seen} == {2, 3, 4, 5}", "")]),
    68: Break([("tools/ps1/sim/check_logic.py", '(done.stderr[:1500] or f"ended with {done.returncode}") if', "done.stderr[:1500] if")]),
    69: Break([(PLAY, "PadType = 'Keyboard'", "PadType = 'Auto'")]),
    71: Break([(MAKE, "fcntl.LOCK_EX if building else fcntl.LOCK_SH", "fcntl.LOCK_SH")]),
    77: Break([(RUN, "        fcntl.flock(turn, fcntl.LOCK_EX)\n", "")]),
    72: Break([(RUN, " and blanks < %d and", " and os.time() < %d and")]),
}

# the ones of full.py; a number that is in fast.py too has another one there. The emulators' programs are made by the tests themselves
RELEASE = ((PY, "tools/ps1/exe/make.py", "release"),)
EVERY_ROW = Break([(RENDER, "		if (!(text_rows >> y & 1u))\n			continue;", "		text_rows = ~0u;")])

FULL_BREAKS = {
    1: Break([(GPU, "void ps1::gpuStart() {\n    interruptsOff();", "void ps1::gpuStart() {\n    (void)interruptsOff;")], RELEASE),
    2: Break([(CD, "        if (m_abort) return false;\n", "        if (aborted()) return true;\n"),
              (CD, "if (m_abort || m_deaf || getState() != State::READING) return false;", "if (m_abort || getState() != State::READING) return aborted();\n        if (m_deaf) return false;"),
              (CD, "bool end(const psyqo::CDRomDevice::Response &) override { return false; }", "bool end(const psyqo::CDRomDevice::Response &) override { return aborted(); }")]),
    3: Break([(CD, "if (s_read.m_checked == s_job.count) {", "if (s_read.m_checked == s_job.count && !s_read.m_error) {")]),
    4: Break([(CD, "== due.sum || unchecked('b')", "== due.sum || true")]),
    5: Break([(CD, "        m_unclean = true;\n", ""), (CD, "        s_job.rest = kSecond / 2;", "        s_job.rest = 0;"), (CD, "s_read.m_error ? kSecond / 10 : 1", "0")]),
    10: BREAKS.pop(10),
    29: Break([(GPU, "uint32_t ps1::gpuHidden() { return s_picture ^ 1u; }", "uint32_t ps1::gpuHidden() { return s_picture; }")]),
    75: Break([("ports/ps1/platform/pause.cpp", "    if (s_asks.lines) {\n        drawWords(hidden);", "    if (true) {\n        drawWords(hidden);"),
               ("ports/ps1/platform/pause.cpp", "    if (!s_asks.lines) return false;\n", "    if (!s_asks.lines && row == 2) return true;\n")]),
    30: Break([(GPU, "    psyqo::Hardware::GPU::Ctrl = 0x07000000u | 24u | 248u << 10;\n", "")], RELEASE),
    39: Break([(SPRITES, " && render_set() != 17u)", ")")]),
    # (single speed)
    41: Break([(CD, "m_mode = slow ? 0x20 : 0xA0;", "m_mode = 0x20;")]),
    # (the sets as they were made before the whole games were in them)
    42: Break([], pack("layout"), data={PACK + "uses.txt": lambda raw: subprocess.run(["git", "show", "f854e4f:tools/ps1/pack/uses.txt"], capture_output=True, check=True,
                                                                                     cwd=Path(__file__).parent).stdout}),
    46: Break([(SOUND, "static_cast<uint16_t>(when + 1) <= kRound ? kRound : when", "when")]),
    50: Break([(GAME, "    if (s_picture) s_picture();\n    ps1::fiberYield();\n", "    if (s_picture) s_picture();\n"), (GAME, "    ps1::cardFrame();\n}", "    ps1::cardFrame();\n    ps1::fiberYield();\n}")], RELEASE),
    51: Break([("ports/ps1/platform/rumble.cpp", "{0x01, 0x44, 0x00, 0x01}", "{0x01, 0x44, 0x00, 0x00}")], RELEASE),
    54: Break([(RENDER, "				if (mirror | over)", "				if (true)")]),
    # (all of it: the turned copies are not used, and each cell goes the long way)
    56: Break([(RENDER, "		if (u1 > 255u || v1 > 255u)\n		{\n			quad_add(&draw->turned, (int16_t)x", "		if (true)\n		{\n			quad_add(&draw->turned, (int16_t)x"),
              ("ports/ps1/render/cells.S", "	bne	more, some, 8f\n", "	b	8f\n")]),
    58: EVERY_ROW,
    # (the level's pages cell by cell again)
    59: Break([("runtime/src/video_layer_native.c", "#if defined(SEGASONIC_VIDEO_PACKED) && defined(SEGASONIC_PS1)\n	/* Two cells", "#if 0\n	/* Two cells")]),
    60: Break([("tools/ps1/sim/build.py", "    data, resident = blocks.make(objects, guards)\n    # (the tables' pointers are the data's; the program's own, without a value, give way)\n", ""), ("tools/ps1/sim/build.py", "    objects[objects.index(of_tables)] = weak\n", "    objects[objects.index(of_tables)] = weak\n    data, resident = blocks.make(objects, guards)\n")]),
    73: Break([(GAME, "    if (!testPlays()) {\n        soundVolume", "    if (!testOpen()) {\n        soundVolume")]),
    # (the beat's line happens to keep it from ending, too)
    74: Break([(RUN, "if calls == (most or 30000) then", "if calls == (most or 30000000) then"),
               (RUN, "      if math.fmod(calls, 500) == 1 then io.open('beat', 'w'):close() end    -- (watched() looks at it)\n", "")]),
}
