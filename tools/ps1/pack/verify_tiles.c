/*
 *    verify_tiles.c: the packed tiles against the arcade's
 *
 *    license:BSD-3-Clause
 *    verify_tiles GRAPHICS TILES.bin...: every pixel of every tile, unpacked with the console's own decoder
 */
#include "../../../ports/ps1/common/lz4_block.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *path)
{
	FILE *file = fopen(path, "rb");
	uint8_t *data;
	size_t size;

	if (!file)
		exit(2);
	fseek(file, 0, SEEK_END);
	size = (size_t)ftell(file);
	rewind(file);
	data = malloc(size + 1u);
	if (fread(data, 1, size, file) != size)
		exit(2);
	fclose(file);
	return data;
}

/* runtime/src/video_draw.c's picture_tile_pen */
static uint8_t original_pen(const uint8_t *graphics, uint32_t tile, uint32_t x, uint32_t y)
{
	static const uint8_t byte_of_pens[8] = { 0, 2, 1, 3, 4, 6, 5, 7 };
	const uint8_t pens = graphics[tile * 128u + y * 8u + byte_of_pens[x >> 1]];

	return x & 1u ? pens & 0x0Fu : pens >> 4;
}

int main(int argc, char **argv)
{
	static uint8_t unpacked[64 * 128 + 64];
	uint32_t tiles = 0, wrong = 0;
	const uint8_t *graphics;

	if (argc < 3)
		return 2;
	graphics = load(argv[1]);
	for (int file = 2; file < argc; file++)
	{
		const uint8_t *const data = load(argv[file]), *at;
		uint32_t count, size;

		memcpy(&count, data + 4, 4);
		at = data + 8 + ((count * 2u + 3u) & ~3u) + ((count + 3u) & ~3u);
		for (uint32_t first = 0; first < count; first += 64u)
		{
			const uint32_t here = count - first < 64u ? count - first : 64u;

			memcpy(&size, at, 4);
			if (lz4_block_unpack(at + 4, size, unpacked) != here * 128u)
				wrong++;
			at += 4u + ((size + 3u) & ~3u);
			for (uint32_t i = 0; i < here; i++, tiles++)
			{
				const uint32_t number = data[8 + (first + i) * 2u] | data[9 + (first + i) * 2u] << 8;
				const uint8_t kind = data[8 + ((count * 2u + 3u) & ~3u) + first + i];
				const uint32_t turned = number & 0x8000u ? data[8 + ((count * 2u + 3u) & ~3u) + first + i - 1u] >> 2 : 0u;
				uint32_t drawn = 0, bad = (number & 0x8000u) && !turned;

				for (uint32_t pixel = 0; pixel < 256u; pixel++)
				{
					const uint8_t wanted = original_pen(graphics, number & 0x7FFFu, (pixel & 15u) ^ (turned & 1u ? 15u : 0u),
						pixel >> 4 ^ (turned & 2u ? 15u : 0u));

					drawn += wanted != 0u;
					bad |= wanted != (unpacked[i * 128u + pixel / 2u] >> (pixel & 1u ? 4 : 0) & 15u);
				}
				wrong += bad || (kind & 3u) != (drawn == 0u ? 1u : drawn == 256u ? 2u : 0u);
			}
		}
	}
	printf("%u tiles: %u wrong\n", (unsigned)tiles, (unsigned)wrong);
	return wrong != 0u;
}
