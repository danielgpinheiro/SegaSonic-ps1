/*
 *    sets.c: which stage's tiles and sprites the game needs now
 *
 *    license:BSD-3-Clause
 */
#include "render.h"

#include "game.h"
#include "video/native.h"

static uint32_t set, sprite_set;

uint32_t render_set(void)
{
	return set;
}

uint32_t render_sprite_set(void)
{
	return sprite_set;
}

bool render_set_changes(bool first)
{
	const uint32_t wanted = game->system_mode >= 4 && game->system_mode <= 6 && game->stage < RENDER_SCENES ? game->stage : RENDER_SCENES;
	/* (a demo is always the same play: tools/ps1/pack/layout.py, DEMOS) */
	const bool demo = wanted != RENDER_SCENES && game->system_mode != 6;
	const uint32_t sprites = demo && wanted == 8u ? 19u : demo && wanted == 9u ? 20u : wanted;

	if (!first && ((wanted == set && sprites == sprite_set) || video_state.settings.display_on))
		return false;
	set = wanted;
	sprite_set = sprites;
	return true;
}

/* (system_mode 6 is a game; a demo plays all three and does not say so) */
uint8_t render_characters(void)
{
	return game->system_mode == 6 ? game->characters_taken & 7u : 7u;
}

uint32_t render_route(void)
{
	return game->scroll_position >> 11;
}

void render_memory_needs(uint32_t which, uint32_t *words, uint32_t *unpack)
{
	*words = which == 5u ? 16384u : which == RENDER_SCENES ? 10240u : which == 17u || which == 9u ? 8192u : which == 8u || which == 10u || which == 16u ? 6144u : 4096u;
	*unpack = which == RENDER_SCENES ? 98304u : which == 6u ? 65536u : 45056u;
}
