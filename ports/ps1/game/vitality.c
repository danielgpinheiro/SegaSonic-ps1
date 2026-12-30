/*
 *    vitality.c: what each player's vitality fell by since the last look, for the vibration (platform/rumble.cpp)
 *
 *    license:BSD-3-Clause
 *    It only reads the game's state.
 */
#include "game.h"

#include "console.h"
#include "vitality.h"

bool vitality_lost(int lost[3])
{
	static int before[3];
	static bool played;
	static uint16_t cleared;
	const bool plays = console_in_game();    /* (not the player select, whose characters go without a hit) */
	const bool same = plays && played && cleared == game->cleared_stages;

	for (int player = 0; player < 3; player++)
	{
		const int now = game->objects[127 - player].health;

		lost[player] = same && now < before[player] ? before[player] - (now > 0 ? now : 0) : 0;
		before[player] = now;
	}
	played = plays;
	cleared = game->cleared_stages;
	return same;
}
