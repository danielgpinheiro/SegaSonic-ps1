/*
 *    cells.c: cells.h, where the CPU is not the PS1's
 *
 *    license:BSD-3-Clause
 */
#include "cells.h"

#ifndef __mips__
#include "packets.h"
#include "tiles.h"

uint32_t cells_run(struct cell_run *run, const uint16_t *const *blocks)
{
	for (; run->at < run->end; run->at++, run->x += 16u, run->bit <<= 1)
	{
		const uint32_t cell = *run->at;
		uint32_t place = blocks[cell >> 6 & 127u][cell & 63u], palette;

		if ((run->hidden & run->bit) || place == TILE_EMPTY)
			continue;
		palette = run->colours[(cell >> run->shift & run->mask) / 2u];
		if (place == TILE_ABSENT || !palette)
			return 1;
		if (place & TILE_WHOLE)
			run->whole |= run->bit;
		if (cell & 0xC000u && (place >> TILE_TURN_AT & 3u) == cell >> 14)
			place += 0x10u;
		else if (cell & 0xC000u)
		{
			*run->turned++ = palette << 16 | (run->x & 0xFFFFu);
			*run->turned++ = cell << 16 | place;
			continue;
		}
		if (!run->head || run->room < 5u)
		{
			if (run->head)
				*run->head = (CELL_PACKET - run->room) << 24 | PACKET_LINK(run->to);
			run->head = run->to++;
			run->room = CELL_PACKET;
		}
		if ((place & 15u) != run->page)
		{
			run->page = place & 15u;
			*run->to++ = GP0_PAGE | PAGE_KEEP | PAGE_AT(TILE_PAGE_X(run->page), TILE_PAGE_Y);
			run->room--;
		}
		run->to[0] = run->rect;
		run->to[1] = (run->x & 0xFFFFu) | run->y;
		run->to[2] = ((place & TILE_TEXEL) + run->down) | palette << 16;
		run->to[3] = run->size;
		run->to += run->size ? 4 : 3;
		run->room -= run->size ? 4 : 3;
	}
	return 0;
}
#endif
