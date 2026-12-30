/*
 *    unpack.c: every packed sprite unpacked by the console's lz4_block.S and by lz4_block.c, in the simulator (check_unpack.py)
 *
 *    license:BSD-3-Clause
 *    unpack SPRITES.dir SPRITES.bin: the bytes, their number and the ones around them have to be the same, from any place to any place.
 */
#include "sim.h"
#include "../../../ports/ps1/common/lz4_block.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t lz4_block_unpack_c(const uint8_t *from, uint32_t size, uint8_t *to);

struct entry { uint32_t address; uint8_t words, rows, flags, unused; uint32_t place; uint16_t packed, x, y, width, height, end; };

static uint8_t *load(uint32_t argument)
{
	static char path[512];
	FILE *file;
	uint32_t bytes;
	uint8_t *data;

	sim_call(argument, (uint32_t)path, sizeof path, SIM_ARGUMENT);
	if (!(file = fopen(path, "rb")))
		exit(2);
	fseek(file, 0, SEEK_END);
	bytes = (uint32_t)ftell(file);
	fseek(file, 0, SEEK_SET);
	data = malloc(bytes + 16u);
	fread(data, 1, bytes, file);
	return data;
}

int main(void)
{
	static uint8_t one[131072], other[131072], moved[65536];
	const uint8_t *const table = load(0), *const packed = load(1);
	const uint32_t count = *(const uint32_t *)(table + 4);
	uint32_t in_c = 0, in_s = 0, blocks = 0, bytes = 0, longest = 0;

	for (uint32_t i = 0; i < count; i++)
	{
		struct entry copy, *const entry = &copy;
		const uint32_t from_off = blocks & 3u, to_off = 8u + (blocks >> 2 & 3u), filled = 0xA5u;
		const uint8_t *at;
		uint32_t size, made, before, now;

		memcpy(&copy, table + 8u + 22u * i, 22u);    /* (nothing between them) */
		at = packed + entry->place;
		if (!entry->width || (entry->packed & 0x8000u))
			continue;
		blocks++;
		/* as the renderer has them, whole words, for the time */
		before = sim_call(0, 0, 0, SIM_CYCLES);
		size = lz4_block_unpack_c(at, entry->packed, one + 8);
		now = sim_call(0, 0, 0, SIM_CYCLES);
		in_c += (now - before) >> 8;
		before = now;
		made = lz4_block_unpack(at, entry->packed, other + 8);
		now = sim_call(0, 0, 0, SIM_CYCLES);
		in_s += (now - before) >> 8;
		if (now - before > longest)
			longest = now - before;
		bytes += size;
		if (made != size || memcmp(one + 8, other + 8, size) != 0)
		{
			printf("frame %u: %u bytes, not %u, or others\n", i, made, size);
			return 1;
		}
		/* from and to any place, and nothing written before or after */
		memcpy(moved + from_off, at, entry->packed);
		memset(other, (int)filled, size + 32u);
		made = lz4_block_unpack(moved + from_off, entry->packed, other + to_off);
		if (made != size || memcmp(one + 8, other + to_off, size) != 0)
		{
			printf("frame %u: from %u to %u: other bytes\n", i, from_off, to_off);
			return 1;
		}
		for (uint32_t k = 0; k < 8u; k++)
			if (other[to_off - 1u - k] != filled || other[to_off + size + k] != filled)
			{
				printf("frame %u: from %u to %u: written %u outside\n", i, from_off, to_off, k);
				return 1;
			}
	}
	printf("%u frames the same, %u bytes; a byte: %u.%02u cycles in C, %u.%02u in assembly; the longest frame %u cycles\n", blocks, bytes, in_c / (bytes >> 8),
		in_c * 10u / (bytes >> 8) * 10u % 100u, in_s / (bytes >> 8), in_s * 10u / (bytes >> 8) * 10u % 100u, longest);
	return 0;
}
