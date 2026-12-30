/*
 *    input_script.c: input_script.h
 *
 *    license:BSD-3-Clause
 */
#include "input_script.h"

#include "console.h"
#include "game.h"
#include "game/port.h"

#include <string.h>

#define HEADER   12u
#define RUN      14u

static const uint8_t *next_run;
static uint32_t runs_left, frames_all;
static struct input_run now;
static uint16_t left;
static uint8_t actions_before;

static uint32_t get32(const uint8_t *at)
{
	return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

bool input_script_open(const uint8_t *bytes, uint32_t size)
{
	if (size < HEADER || memcmp(bytes, "SSI1", 4) != 0 || (size - HEADER) / RUN < get32(bytes + 8))
		return false;
	frames_all = get32(bytes + 4);
	runs_left = get32(bytes + 8);
	next_run = bytes + HEADER;
	memset(&now, 0, sizeof now);
	left = 0u;
	actions_before = 0u;
	return true;
}

uint32_t input_script_frames(void)
{
	return frames_all;
}

const uint8_t *input_script_next(void)
{
	return next_run;
}

void input_script_moved(int32_t bytes)
{
	next_run += bytes;
}

static bool take_run(void)
{
	if (runs_left == 0u)
		return false;
	now.frames = (uint16_t)(next_run[0] | next_run[1] << 8);
	now.buttons = (uint16_t)(next_run[2] | next_run[3] << 8);
	now.actions = next_run[4];
	memcpy(now.roll, next_run + 5, 6);
	now.event = next_run[11];
	now.argument[0] = next_run[12];
	now.argument[1] = next_run[13];
	next_run += RUN;
	runs_left--;
	left = now.frames;
	return true;
}

static void run_event(void)
{
	switch (now.event)
	{
	case INPUT_EVENT_SECTION_NEXT:
		console_debug_section(1);
		break;
	case INPUT_EVENT_SECTION_BEFORE:
		console_debug_section(-1);
		break;
	case INPUT_EVENT_STAGE:
		game->cleared_stages = now.argument[0];
		game->stage_start_kind = 0u;
		game->game_mode_timer = 0;
		game->game_mode = 0x1Eu;
		break;
	case INPUT_EVENT_HEAL:
		for (int player = 0; player < 3; player++)
			if (now.argument[1] & 1u << player)
				game->objects[125 + player].health = now.argument[0];
		break;
	default:
		break;
	}
}

void input_script_frame(void)
{
	uint8_t held, pressed;
	uint16_t buttons;
	int roll_x, roll_y;

	if (left == 0u && !take_run())
	{
		memset(&now, 0, sizeof now);
		left = 0xFFFFu;
	}
	if (left == now.frames)
		run_event();
	left--;
	held = now.actions;
	pressed = held & (uint8_t)~actions_before;
	actions_before = held;
	buttons = now.buttons;
	/* (as ports/headless/console_run.c's apply_actions: start is player 1's outside a game or with their prompt up) */
	if ((held & ACTION_BIT(ACTION_START)) && (!console_in_game() || console_start_prompted(0)))
		buttons |= 0x0010u;
	if (held & ACTION_BIT(ACTION_JUMP))
		buttons |= 0x0100u;
	game_controls.port_e = (uint8_t)~buttons;
	game_controls.port_a = (uint8_t)~((buttons >> 8 & 1u) | (buttons >> 8 & 4u));
	game_controls.port_b = (uint8_t)~(buttons >> 9 & 1u);
	for (int player = 0; player < 3; player++)
	{
		game_controls.trackball_x[player] = (uint16_t)(game_controls.trackball_x[player] + now.roll[2 * player]);
		game_controls.trackball_y[player] = (uint16_t)(game_controls.trackball_y[player] + now.roll[2 * player + 1]);
	}
	roll_x = ((held & ACTION_BIT(ACTION_LEFT)) != 0u) - ((held & ACTION_BIT(ACTION_RIGHT)) != 0u);
	roll_y = ((held & ACTION_BIT(ACTION_DOWN)) != 0u) - ((held & ACTION_BIT(ACTION_UP)) != 0u);
	game_controls.trackball_x[0] = (uint16_t)(game_controls.trackball_x[0] + roll_x * console_window_settings.key_roll);
	game_controls.trackball_y[0] = (uint16_t)(game_controls.trackball_y[0] + roll_y * console_window_settings.key_roll);
	if (!console_in_game() && (pressed & ACTION_BIT(ACTION_BACK)))
		console_back();
	console_actions(pressed, held);
}
