/*
 *    lz4_block.c: lz4_block.h, in C: the host's, and what lz4_block.S is checked against (tools/ps1/sim/check_unpack.py)
 *
 *    license:BSD-3-Clause
 */
#include "lz4_block.h"

static uint32_t length_of(const uint8_t **from, uint32_t length)
{
	uint8_t more;

	if (length == 15u)
		do
		{
			more = *(*from)++;
			length += more;
		} while (more == 255u);
	return length;
}

uint32_t lz4_block_unpack(const uint8_t *from, uint32_t size, uint8_t *to)
{
	const uint8_t *const end = from + size;
	uint8_t *const start = to;

	for (;;)
	{
		const uint8_t token = *from++;
		uint32_t length = length_of(&from, token >> 4);
		const uint8_t *match;

		while (length--)
			*to++ = *from++;
		if (from >= end)
			return (uint32_t)(to - start);
		match = to - (from[0] | from[1] << 8);
		from += 2;
		length = length_of(&from, token & 15u) + 4u;
		while (length--)
			*to++ = *match++;
	}
}
