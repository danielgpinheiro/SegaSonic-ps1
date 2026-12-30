/*
 *    buttons.c: buttons.h
 *
 *    license:BSD-3-Clause
 */
#include "buttons.h"

#include <stdbool.h>
#include <string.h>

uint8_t buttons_of[BUTTONS_PLAYERS][ACTIONS][BUTTONS_EACH];

static const uint8_t defaults[ACTIONS][BUTTONS_EACH] = {
	[ACTION_UP] = { BUTTON_UP, BUTTON_NONE }, [ACTION_DOWN] = { BUTTON_DOWN, BUTTON_NONE },
	[ACTION_LEFT] = { BUTTON_LEFT, BUTTON_NONE }, [ACTION_RIGHT] = { BUTTON_RIGHT, BUTTON_NONE },
	[ACTION_ACCEPT] = { BUTTON_CROSS, BUTTON_NONE }, [ACTION_BACK] = { BUTTON_CIRCLE, BUTTON_NONE },
	[ACTION_START] = { BUTTON_START, BUTTON_NONE }, [ACTION_JUMP] = { BUTTON_CROSS, BUTTON_SQUARE },
};

void buttons_defaults(int player)
{
	memcpy(buttons_of[player], defaults, sizeof(defaults));
}

/* the menus' ACCEPT may be the jump's button, or Start */
static bool may_share(int one, int other)
{
	return (one == ACTION_ACCEPT && (other == ACTION_JUMP || other == ACTION_START))
		|| (other == ACTION_ACCEPT && (one == ACTION_JUMP || one == ACTION_START));
}

static bool taken_by_other(int player, int action, uint8_t button)
{
	for (int other = 0; other < ACTIONS; other++)
		for (int slot = 0; other != action && !may_share(action, other) && slot < BUTTONS_EACH; slot++)
			if (buttons_of[player][other][slot] == button)
				return true;
	return false;
}

void buttons_bind(int player, int action, uint8_t button)
{
	uint8_t (*const every)[BUTTONS_EACH] = buttons_of[player];
	uint8_t kept[ACTIONS][BUTTONS_EACH];
	const uint8_t had = every[action][0];

	memcpy(kept, every, sizeof(kept));
	every[action][0] = button;
	every[action][1] = BUTTON_NONE;
	for (int other = 0; other < ACTIONS; other++)
	{
		if (other == action || may_share(action, other))
			continue;
		if (every[other][1] == button)
			every[other][1] = BUTTON_NONE;
		if (every[other][0] == button)
		{
			every[other][0] = every[other][1];
			every[other][1] = BUTTON_NONE;
			if (every[other][0] == BUTTON_NONE && had != button && !taken_by_other(player, other, had))
				every[other][0] = had;
		}
		if (other == ACTION_ACCEPT && every[other][0] == BUTTON_NONE)
		{
			memcpy(every, kept, sizeof(kept));
			return;
		}
	}
}

uint32_t buttons_actions(int player, uint32_t held)
{
	uint32_t actions = 0;

	for (int action = 0; action < ACTIONS; action++)
		for (int slot = 0; slot < BUTTONS_EACH; slot++)
			if (buttons_of[player][action][slot] != BUTTON_NONE && (held >> buttons_of[player][action][slot] & 1u))
				actions |= ACTION_BIT(action);
	return actions;
}
