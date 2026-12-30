/*
 *    verify_sprites.c: the packed sprites against the arcade's graphics, pen by pen
 *
 *    license:BSD-3-Clause
 *    verify_sprites GRAPHICS SPRITES.dir SPRITES.bin: each frame of the directory is unpacked with the console's own decoder
 *    (ports/ps1/common) and every pen the original's drawing would put is looked for in it, and none more. The original's
 *    reading of a row is runtime/src/video_draw.c's draw_sprite_row, without zoom.
 */
#include "../../../ports/ps1/common/lz4_block.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TILES 0x200000u
#define PIECE_BYTES 120u    /* sprites.py's */
#define PIECE_ROWS  240u

struct entry { uint32_t address; uint8_t words, rows, flags, unused; uint32_t place; uint16_t packed, x, y, width, height, end; };

static uint8_t *load(const char *path, size_t *size)
{
	FILE *file = fopen(path, "rb");
	uint8_t *data;

	if (!file)
	{
		fprintf(stderr, "%s: cannot be read\n", path);
		exit(2);
	}
	fseek(file, 0, SEEK_END);
	*size = (size_t)ftell(file);
	rewind(file);
	data = malloc(*size + 1u);
	if (fread(data, 1, *size, file) != *size)
		exit(2);
	fclose(file);
	return data;
}

/* where the byte 'x' of row 'y' is: pieces from the left, then down, a piece's rows together */
static uint32_t place_of(uint32_t x, uint32_t y, uint32_t stride, uint32_t height)
{
	const uint32_t left = x - x % PIECE_BYTES, top = y - y % PIECE_ROWS;
	const uint32_t wide = stride - left < PIECE_BYTES ? stride - left : PIECE_BYTES, high = height - top < PIECE_ROWS ? height - top : PIECE_ROWS;

	return top * stride + left * high + (y - top) * wide + (x - left);
}

/* the pen the original draws at each column of a row, 0 where it draws none */
static void original_row(const uint8_t *graphics, uint32_t address, int words, int bits8, int opaque, uint8_t *pens)
{
	const int each = bits8 ? 4 : 8, bits = 32 / each;
	const uint32_t mask = (1u << bits) - 1u;

	memset(pens, 0, (size_t)(words * each));
	for (int w = 0; w < words; w++)
	{
		const uint8_t *const at = graphics + TILES + (size_t)(address + (uint32_t)w) * 4u;
		const uint32_t word = (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | at[3];

		for (int i = 0; i < each; i++)
		{
			const uint32_t pen = word >> (bits * (each - 1 - i)) & mask;

			if (pen != 0u && (opaque || pen != mask || (i != 0 && i != each - 1)))
				pens[w * each + i] = (uint8_t)pen;
		}
		if (!opaque && (word & mask) == mask)
			return;
	}
}

int main(int argc, char **argv)
{
	static uint8_t unpacked[1 << 17], pens[1024];
	size_t size, data_size;
	const uint8_t *graphics, *directory, *data;
	uint32_t count, wrong = 0, drawn = 0;

	if (argc != 4)
		return 2;
	graphics = load(argv[1], &size);
	directory = load(argv[2], &size);
	data = load(argv[3], &data_size);
	memcpy(&count, directory + 4, 4);
	if (size != 8u + count * 22u)
		return 2;
	for (uint32_t i = 0; i < count; i++)
	{
		const uint8_t *const at = directory + 8u + i * 22u;
		struct entry one;
		const uint8_t *pixels;
		uint32_t bytes, stride;

		memcpy(&one, at, 22);
		bytes = (uint32_t)one.width * one.height / (one.flags & 1u ? 1u : 2u);
		stride = one.flags & 1u ? one.width : one.width / 2u;
		pixels = data + one.place;
		if ((one.packed & 0x7FFFu) != 0u && (one.packed & 0x8000u) == 0u)
		{
			if (lz4_block_unpack(pixels, one.packed, unpacked) != bytes)
			{
				wrong++;
				continue;
			}
			pixels = unpacked;
		}
		for (uint32_t y = 0; y < one.rows; y++)
		{
			const uint32_t columns = one.words * (one.flags & 1u ? 4u : 8u);

			original_row(graphics, one.address + y * one.words, one.words, one.flags & 1, one.flags & 2, pens);
			for (uint32_t x = 0; x < columns || x < (uint32_t)one.x + one.width; x++)
			{
				const uint32_t wanted = x < columns ? pens[x] : 0u;
				uint32_t have = 0;

				if (x >= one.x && x < (uint32_t)one.x + one.width && y >= one.y && y < (uint32_t)one.y + one.height)
				{
					const uint32_t across = x - one.x;

					have = one.flags & 1u ? pixels[place_of(across, y - one.y, stride, one.height)]
						: pixels[place_of(across / 2u, y - one.y, stride, one.height)] >> (across & 1u ? 4 : 0) & 15u;
				}
				drawn += wanted != 0u;
				if (wanted != have)
				{
					fprintf(stderr, "frame %06X (flags %u): row %u column %u is %u, not %u\n", (unsigned)one.address, one.flags, (unsigned)y,
						(unsigned)x, (unsigned)have, (unsigned)wanted);
					wrong++;
					y = one.rows;
					break;
				}
			}
		}
	}
	printf("%u frames, %u pixels drawn: %u wrong\n", (unsigned)count, (unsigned)drawn, (unsigned)wrong);
	return wrong != 0u;
}
