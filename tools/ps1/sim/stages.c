/*
 *    stages.c: the linked data's part of logic.elf: only the played stage's block may be read
 *
 *    license:BSD-3-Clause
 */
#include "sim.h"

#include "game.h"
#include "game/assets.h"
#include "game/platform.h"

#include <stdlib.h>

extern uint8_t _stages[], _stages_end[];
extern uint8_t *const stage_blocks[][5];    /* by stage: its block's start, its floors' end, its end; its code and its end (game.ld) */

void game_tables_attach(void)
{
	sim_call((uint32_t)_stages, (uint32_t)_stages_end, 0, SIM_FORBID);
}

void platform_stage_start(uint32_t stage)
{
	static uint32_t last;

	sim_call((uint32_t)stage_blocks[stage][0], (uint32_t)stage_blocks[stage][2], 0, SIM_ALLOW);
	sim_call((uint32_t)stage_blocks[stage][3], (uint32_t)stage_blocks[stage][4], 2, SIM_ALLOW);
	/* (a scene's block leaves the floors of the stage before it: tools/ps1/pack/blocks.py) */
	if (stage < PLATFORM_TITLE)
		last = stage;
	sim_call((uint32_t)stage_blocks[last][0], (uint32_t)stage_blocks[last][1], 1, SIM_ALLOW);
}

void function_not_here(void)
{
	exit(5);
}
