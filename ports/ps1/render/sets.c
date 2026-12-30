/*
 *    sets.c: which stage's tiles and sprites the game needs now
 *
 *    license:BSD-3-Clause
 */
#include "render.h"

#include "game.h"
#include "video/native.h"

static uint32_t set;

uint32_t render_set(void)
{
	return set;
}

bool render_set_changes(bool first)
{
	const uint32_t wanted = game->system_mode >= 4 && game->system_mode <= 6 && game->stage < RENDER_SCENES ? game->stage : RENDER_SCENES;

	if (!first && (wanted == set || video_state.settings.display_on))
		return false;
	set = wanted;
	return true;
}
