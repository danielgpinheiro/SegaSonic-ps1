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
#include "video/native.h"
#include "input_script.h"
#include "state_compact.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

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

static void on_frame_done(void)
{
	uint32_t row[7];

	row[4] = sim_call(0, 0, 0, SIM_CYCLES) - cycles_before;
	row[5] = sim_call(0, 0, 0, SIM_INSTRUCTIONS) - instructions_before;
	row[0] = state_compact_hash(&row[1]);
	row[6] = sim_call((uint32_t)&video_state, sizeof video_state, 0, SIM_HASH_BYTES);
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
	if (sim_call(4, (uint32_t)path, sizeof path, SIM_ARGUMENT))
		state_file = fopen(path, "wb");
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
