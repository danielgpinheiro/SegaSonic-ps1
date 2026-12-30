/*
 *    record_unit.c: the sprite frame of every tile number there may be lies in the program's table (REG-008)
 *
 *    license:BSD-3-Clause
 *    What is wrong goes to the standard output, and it ends with 1.
 */
#include "game.h"

#include <stdio.h>

static struct { struct sprite_frame_record record[SPRITE_FRAME_RECORDS + 1u]; } table;
const struct sprite_frame_record *sprite_frame_records = table.record;
static uint32_t across;

const struct sprite_frame_record *sprite_frame_record_across(uint16_t tile)
{
	across = tile;
	return NULL;
}

int main(void)
{
	for (uint32_t tile = 0; tile < 65536u; tile++)
	{
		const struct sprite_frame_record *record;

		across = 0;
		record = sprite_frame_record_by_tile((uint16_t)tile);
		if (record ? record >= table.record + SPRITE_FRAME_RECORDS && record < table.record + 65536u / 8u : across / 8u + 1u >= SPRITE_FRAME_RECORDS + 1u)
			return printf("tile %04X's frame is read past the table's %u records; ", (unsigned)tile, (unsigned)SPRITE_FRAME_RECORDS), 1;
	}
	return 0;
}
