/*
 *    logic.c: the PS1 build's logic, alone, in mipsim: plays a binary script and writes each frame's state and cost
 *
 *    license:BSD-3-Clause
 *    logic.elf (or linked.elf, SIM_LINKED: the data as the PS1 has it) ASSETS SCRIPT.ssi OUTPUT [FRAMES [STATE]]: a frame is 7 words: the compact state hash and its three parts, then the
 *    cycles and the instructions the frame's logic took (the hash's own are not in them), and a hash of the video's state. No picture and no sound.
 */
#include "sim.h"

#include "console.h"
#include "game.h"
#include "game/data.h"
#include "game/platform.h"
#include "game/port.h"
#include "video/layer.h"
#include "video/native.h"
#include "input_script.h"
#include "state_compact.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SIM_DRAW
/* with the renderer, for its cost (tools/ps1/render/speed.py): the fifth argument is build/ps1pack, and a frame's seventh word is the
   cycles its list took; the profile's cycles are of the lists alone when nothing else is asked for */
#include "../../../ports/ps1/render/render.h"
#include "../../../ports/ps1/render/store.h"

static char data_path[256];
static uint32_t draw_cycles;

void render_upload_now(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h) { (void)from; (void)x; (void)y; (void)w; (void)h; }
void render_missing(bool sprite, uint32_t which) { (void)sprite; (void)which; }

static uint8_t *file_of(const char *kind, uint32_t set, uint32_t *bytes)
{
	static const char digits[] = "0123456789ABCDEF";
	char path[300];
	uint8_t *data;
	FILE *file;
	uint32_t at;

	strcpy(path, data_path);
	strcat(path, "/disc/");
	strcat(path, kind);
	at = (uint32_t)strlen(path);
	path[at] = digits[set >> 4];
	path[at + 1u] = digits[set & 15u];
	strcpy(path + at + 2u, ".BIN");
	if (!(file = fopen(path, "rb")))
		exit(5);
	fseek(file, 0, SEEK_END);
	*bytes = (uint32_t)ftell(file);
	fseek(file, 0, SEEK_SET);
	data = malloc(*bytes + 8u);
	fread(data, 1, *bytes, file);
	fclose(file);
	return data;
}

static void on_shown(void)
{
	static uint32_t packets[2 * 16384], picture;
	static uint8_t unpack[98304], work[8192];
	static bool loaded;
	uint32_t bytes, before;

	if (render_set_changes(!loaded))
	{
		loaded = true;
		render_memory(packets, 16384, unpack, sizeof unpack);
		render_tiles_set(file_of("TILES_", render_set(), &bytes), work);
		{
			uint8_t *const sprites = file_of("SPR_", render_sprite_set(), &bytes);

			store_open(sprites, sprites + store_index_bytes(sprites), store_blocks(sprites), true);
		}
	}
	before = sim_call(0, 0, 0, SIM_CYCLES);
	render_picture((int)picture, console_bitmap_hidden());
	draw_cycles = sim_call(0, 0, 0, SIM_CYCLES) - before;
	picture ^= 1u;
}
#endif

/* (the sound program is not here) */
void platform_sound_start(void) {}
void platform_sound_command(uint8_t group, uint8_t number) { (void)group; (void)number; }
void platform_sound_hold(uint8_t hold) { (void)hold; }

static jmp_buf finished;
static uint32_t frames_wanted, frames_run, cycles_before, instructions_before;
static FILE *output, *state_file;

static void on_controls(void)
{
	input_script_frame();
}

/* the video's state, the same number however it is kept (SEGASONIC_VIDEO_PACKED) */
static uint32_t video_hash(void)
{
	const uint32_t settings = (uint32_t)&video_state.settings;
	uint32_t parts[4];

	/* (its own time is not in the frame's cycles) */
#ifdef SEGASONIC_VIDEO_PACKED
	parts[0] = sim_call((uint32_t)video_state.word, sizeof video_state.word, 0, SIM_HASH_BYTES);
#else
	uint32_t entry;

	parts[0] = sim_call((uint32_t)video_state.page, 0, 0, SIM_HASH_CELLS);
	/* (the packed one keeps the lists from entries 0 and 0x400: only end marks may go in the others) */
	for (entry = 0x200u; entry < VIDEO_LIST_ENTRIES; entry++)
		if (!(entry >= 0x400u && entry < 0x600u) && video_state.list[entry].control != 0u && video_state.list[entry].control != VIDEO_SPRITE_END)
		{
			printf("list entry %x: %04x, frame %u\n", (unsigned)entry, video_state.list[entry].control, (unsigned)frames_run);
			exit(4);
		}
#endif
	parts[1] = sim_call((uint32_t)video_state.colour, sizeof video_state.colour, 0, SIM_HASH_BYTES);
	parts[2] = sim_call((uint32_t)video_list_kept(0u), 0x200u * sizeof video_state.list[0], 0, SIM_HASH_BYTES)
		^ (31u * sim_call((uint32_t)video_list_kept(0x400u), 0x200u * sizeof video_state.list[0], 0, SIM_HASH_BYTES));
	parts[3] = sim_call(settings, (uint32_t)(&video_state + 1) - settings, 0, SIM_HASH_BYTES);
	return ((parts[0] * 31u ^ parts[1]) * 31u ^ parts[2]) * 31u ^ parts[3];
}

static void on_frame_done(void)
{
	uint32_t row[7];

	row[4] = sim_call(0, 0, 0, SIM_CYCLES) - cycles_before;
	row[5] = sim_call(0, 0, 0, SIM_INSTRUCTIONS) - instructions_before;
	row[0] = state_compact_hash(&row[1]);
#ifdef SIM_DRAW
	row[6] = draw_cycles;
#else
	row[6] = video_hash();
#endif
	fwrite(row, 1, sizeof row, output);
	if (++frames_run >= frames_wanted && state_file)
	{
		fwrite(game, 1, sizeof *game, state_file);    /* SIM_STATE: a fifth argument, the last frame's state */
		fclose(state_file);
	}
	if (frames_run >= frames_wanted)
		longjmp(finished, 1);
	cycles_before = sim_call(0, 0, 0, SIM_CYCLES);
	instructions_before = sim_call(0, 0, 0, SIM_INSTRUCTIONS);
}

int main(void)
{
	static char path[512], text[16];
	uint8_t *script;
	uint32_t size;
	FILE *input;

	sim_call(0, (uint32_t)path, sizeof path, SIM_ARGUMENT);
#ifndef SIM_LINKED
	if (game_data_load(path) != GAME_DATA_LOADED)
		return 1;
#endif
	sim_call(1, (uint32_t)path, sizeof path, SIM_ARGUMENT);
	if (!(input = fopen(path, "rb")))
		return 2;
	fseek(input, 0, SEEK_END);
	size = (uint32_t)ftell(input);
	fseek(input, 0, SEEK_SET);
	script = malloc(size);
	if (fread(script, 1, size, input) != size || !input_script_open(script, size))
		return 2;
	fclose(input);
	sim_call(2, (uint32_t)path, sizeof path, SIM_ARGUMENT);
	if (!(output = fopen(path, "wb")))
		return 3;
	frames_wanted = input_script_frames();
	if (sim_call(3, (uint32_t)text, sizeof text, SIM_ARGUMENT))
		for (frames_wanted = 0u, size = 0u; text[size]; size++)
			frames_wanted = frames_wanted * 10u + (uint32_t)(text[size] - '0');
#ifdef SIM_DRAW
	sim_call(4, (uint32_t)data_path, sizeof data_path, SIM_ARGUMENT);
	render_power_on();
	game_hooks.frame_shown = on_shown;
	game_hooks.sprites_due = render_sprites_due;
#else
	if (sim_call(4, (uint32_t)path, sizeof path, SIM_ARGUMENT))
		state_file = fopen(path, "wb");
#endif
	game_hooks.controls_update = on_controls;
	game_hooks.frame_done = on_frame_done;
	game_power_on();
#ifndef SIM_LINKED
	console_prepare_sprites(game_sprites, GAME_SPRITES_SIZE);    /* (linked: done when the sprites are packed) */
#endif
	if (!setjmp(finished))
		game_run();
	fclose(output);
	return 0;
}
