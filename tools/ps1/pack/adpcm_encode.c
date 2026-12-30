/*
 *    adpcm_encode.c: the build's encoder of the PS1's sound samples (tools/ps1/pack/sounds.py loads it as a library)
 *
 *    license:BSD-3-Clause
 *    Blocks of 16 bytes for 28 values: filter << 4 | shift, flags, 28 nibbles. Of each block every filter and shift is
 *    tried, with what the decoder will hold, and the nearest kept.
 */
#include <stdint.h>
#include <string.h>

#define VALUES 28

static const int filters[5][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 } };

static int clamp(int value)
{
	return value < -32768 ? -32768 : value > 32767 ? 32767 : value;
}

/* one block with one filter and shift: the squared error, the nibbles and what the decoder ends with */
static uint64_t attempt(const int16_t *from, int filter, int shift, const int history[2], uint8_t nibbles[VALUES], int after[2],
	uint64_t best)
{
	int old = history[0], older = history[1];
	uint64_t error = 0;

	for (int i = 0; i < VALUES; i++)
	{
		const int guess = (old * filters[filter][0] + older * filters[filter][1] + 32) >> 6;
		const int step = 1 << (12 - shift);
		int nibble = (from[i] - guess + (step >> 1)) >> (12 - shift);

		nibble = nibble < -8 ? -8 : nibble > 7 ? 7 : nibble;
		const int made = clamp(nibble * step + guess);
		const int64_t away = made - from[i];

		error += (uint64_t)(away * away);
		if (error >= best)
			return best;
		nibbles[i] = (uint8_t)(nibble & 15);
		older = old;
		old = made;
	}
	after[0] = old;
	after[1] = older;
	return error;
}

/* 'count' values, a multiple of 28, to count / 28 * 16 bytes. 'loop' is the block the sound goes back to at its end, or
   -1. 'plain': the loop's first block uses no filter, so that it sounds the same however it is come to. The history at
   the end is written to 'last'. The blocks' flags: 4 the loop's start, 3 its end; 1 the end of one with no loop. */
uint64_t adpcm_encode(const int16_t *from, int count, int loop, int plain, uint8_t *to, int last[2])
{
	const int blocks = count / VALUES;
	int history[2] = { 0, 0 };
	uint64_t total = 0;

	for (int block = 0; block < blocks; block++, from += VALUES, to += 16)
	{
		uint64_t best = UINT64_MAX;
		uint8_t kept[VALUES] = { 0 };
		int after[2] = { 0, 0 }, head = 0;

		for (int filter = 0; filter < (plain && block == loop ? 1 : 5); filter++)
			for (int shift = 0; shift <= 12; shift++)
			{
				uint8_t nibbles[VALUES];
				int end[2];
				const uint64_t error = attempt(from, filter, shift, history, nibbles, end, best);

				if (error < best)
				{
					best = error;
					memcpy(kept, nibbles, sizeof kept);
					memcpy(after, end, sizeof after);
					head = filter << 4 | shift;
				}
			}
		total += best;
		memcpy(history, after, sizeof history);
		to[0] = (uint8_t)head;
		to[1] = (uint8_t)((loop >= 0 && block == loop ? 4 : 0) | (block == blocks - 1 ? (loop >= 0 ? 3 : 1) : 0));
		for (int i = 0; i < VALUES / 2; i++)
			to[2 + i] = (uint8_t)(kept[2 * i] | kept[2 * i + 1] << 4);
	}
	memcpy(last, history, sizeof history);
	return total;
}
