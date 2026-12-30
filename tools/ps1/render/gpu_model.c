/*
 *    gpu_model.c: gpu_model.h
 *
 *    license:BSD-3-Clause
 */
#include "gpu_model.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

uint16_t gpu_vram[512][1024];

static struct { int left, top, right, bottom, x, y; uint32_t page, clut; bool check; } state;

void gpu_upload(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	const uint16_t *pixels = from;

	for (uint32_t row = 0; row < h; row++)
		for (uint32_t column = 0; column < w; column++)
			gpu_vram[(y + row) & 511u][(x + column) & 1023u] = *pixels++;
}

static int coordinate(uint32_t value)
{
	return (int)((value & 0x7FFu) ^ 0x400u) - 0x400;
}

static uint16_t texel(uint32_t page, uint32_t clut, uint32_t u, uint32_t v)
{
	const uint32_t x = (page & 15u) * 64u, y = (page >> 4 & 1u) * 256u + v, cx = (clut & 63u) * 16u, cy = clut >> 6 & 511u;

	if (page >> 7 & 1u)
		return gpu_vram[cy][(cx + (gpu_vram[y][(x + u / 2u) & 1023u] >> (8u * (u & 1u)) & 255u)) & 1023u];
	return gpu_vram[cy][cx + (gpu_vram[y][(x + u / 4u) & 1023u] >> (4u * (u & 3u)) & 15u)];
}

static void put(int x, int y, uint16_t colour, bool blend, uint32_t page)
{
	uint16_t *const to = &gpu_vram[y & 511][x & 1023];
	uint32_t made = 0;

	if (colour == 0u || (state.check && (*to & 0x8000u)))
		return;
	if (!blend || !(colour & 0x8000u))
	{
		*to = colour;
		return;
	}
	for (int shift = 0; shift < 15; shift += 5)
	{
		const int back = *to >> shift & 31, front = colour >> shift & 31;
		int sum;

		switch (page >> 5 & 3u)
		{
			case 0: sum = (back + front) / 2; break;
			case 1: sum = back + front; break;
			case 2: sum = back - front; break;
			default: sum = back + front / 4; break;
		}
		made |= (uint32_t)(sum < 0 ? 0 : sum > 31 ? 31 : sum) << shift;
	}
	*to = (uint16_t)(made | 0x8000u);
}

static void clut_read(uint32_t clut, uint32_t page, struct gpu_cost *cost)
{
	if (clut == state.clut)
		return;
	state.clut = clut;
	cost->ticks += page >> 7 & 1u ? 256u : 16u;
}

/* A textured shape, a texel every (du, dv) / 4096. A quad is two triangles, and the lower one counts its lines from its own corner,
   the last line's 'v1' (as DuckStation's gpu_sw_rasterizer.inl) */
static void shape(int x0, int y0, int w, int h, uint32_t u0, uint32_t v0, int du, int dv, bool quad, uint32_t v1, uint32_t page, uint32_t clut, bool blend,
	struct gpu_cost *cost)
{
	const int64_t slope = quad ? -((((int64_t)w << 32) + h - 1) / h) : 0;

	for (int y = 0; y < h; y++)
	{
		const int line = y0 + y + state.y;

		const int split = quad ? (int)((((int64_t)w << 32) + ((int64_t)1 << 32) - (1 << 11) + y * slope) >> 32) : w;

		if (line < state.top || line > state.bottom)
			continue;
		for (int x = 0; x < w; x++)
		{
			const int column = x0 + x + state.x;

			if (column < state.left || column > state.right)
				continue;
			cost->pixels++;
			put(column, line, texel(page, clut, (uint32_t)(((int)(u0 << 12) + 2048 + x * du) >> 12) & 255u, (uint32_t)((x < split ? (int)(v0 << 12) + 2048 + y * dv : (int)(v1 << 12) + 2048 - (h - y) * dv) >> 12) & 255u),
				blend, page);
		}
	}
	cost->blended += blend;
}

static int inside(int from, int length, int low, int high)
{
	const int first = from > low ? from : low, last = from + length - 1 < high ? from + length - 1 : high;

	return last >= first ? last - first + 1 : 0;
}

/* a command's words, or 0 when it is not known */
static uint32_t command(const uint32_t *at, uint32_t left, struct gpu_cost *cost)
{
	const uint32_t code = at[0] >> 24;
	const bool blend = code & 2u;

	switch (code)
	{
		case 0x00: case 0x01: case 0xE2: return 1;
		case 0xE6: state.check = at[0] >> 1 & 1u; return 1;
		case 0x02:
		{
			const uint32_t colour = (at[0] >> 3 & 31u) | (at[0] >> 11 & 31u) << 5 | (at[0] >> 19 & 31u) << 10;
			const uint32_t w = ((at[2] & 0x3FFu) + 15u) & ~15u, h = at[2] >> 16 & 511u;

			for (uint32_t y = 0; y < h; y++)
				for (uint32_t x = 0; x < w; x++)
					gpu_vram[((at[1] >> 16) + y) & 511u][((at[1] & 0x3F0u) + x) & 1023u] = (uint16_t)colour;
			cost->ticks += 46u + (w / 8u + 9u) * h;
			return 3;
		}
		case 0xA0:
		{
			const uint32_t w = at[2] & 0xFFFFu, h = at[2] >> 16, words = (w * h + 1u) / 2u;

			if (left < 3u + words)
				return 0;
			gpu_upload(at + 3, at[1] & 0xFFFFu, at[1] >> 16, w, h);
			cost->ticks += words;
			return 3u + words;
		}
		case 0xE1: state.page = at[0] & 0x9FFu; return 1;
		case 0xE3: state.left = (int)(at[0] & 0x3FFu); state.top = (int)(at[0] >> 10 & 0x3FFu); return 1;
		case 0xE4: state.right = (int)(at[0] & 0x3FFu); state.bottom = (int)(at[0] >> 10 & 0x3FFu); return 1;
		case 0xE5: state.x = coordinate(at[0]); state.y = coordinate(at[0] >> 11); return 1;
		case 0x65: case 0x67: case 0x75: case 0x77: case 0x7D: case 0x7F:
		{
			const int x = coordinate(at[1]), y = coordinate(at[1] >> 16);
			const int w = code < 0x70u ? (int)(at[3] & 0x3FFu) : code < 0x78u ? 8 : 16, h = code < 0x70u ? (int)(at[3] >> 16 & 0x1FFu) : w;
			const uint32_t across = (uint32_t)inside(x + state.x, w, state.left, state.right), down = (uint32_t)inside(y + state.y, h, state.top, state.bottom);
			uint32_t row = 2u * across;

			clut_read(at[2] >> 16, state.page, cost);
			if ((state.page >> 7 & 1u) && across > 128u)
				row = across + across / 4u * 8u;
			else if ((state.page >> 7 & 1u) && across * down > 2048u)
				row = across + across / 4u * (4u * (128u / across));
			row += blend ? (across + 1u) / 2u : 0u;
			cost->ticks += 16u + row * down;
			cost->rects++;
			if (at[2] & 1u)
				cost->wrong++;    /* (a console draws an odd first column wrong) */
			shape(x, y, w, h, at[2] & 255u, at[2] >> 8 & 255u, 4096, 4096, false, 0, state.page, at[2] >> 16, blend, cost);
			return code < 0x70u ? 4 : 3;
		}
		case 0x2D: case 0x2F:
		{
			const int x0 = coordinate(at[1]), y0 = coordinate(at[1] >> 16), x1 = coordinate(at[7]), y1 = coordinate(at[7] >> 16);
			const int u0 = (int)(at[2] & 255u), v0 = (int)(at[2] >> 8 & 255u), u1 = (int)(at[8] & 255u), v1 = (int)(at[8] >> 8 & 255u);
			const uint32_t page = at[4] >> 16;
			uint32_t pixels;

			if (x1 <= x0 || y1 <= y0 || x1 - x0 > 1023 || y1 - y0 > 511)
			{
				cost->wrong++;
				return 9;
			}
			pixels = (uint32_t)(inside(x0 + state.x, x1 - x0, state.left, state.right) * inside(y0 + state.y, y1 - y0, state.top, state.bottom));
			clut_read(at[2] >> 16, page, cost);
			cost->ticks += 262u + 2u * pixels + (blend ? pixels / 2u : 0u);
			cost->quads++;
			state.page = (state.page & ~0x1FFu) | (page & 0x1FFu);
			shape(x0, y0, x1 - x0, y1 - y0, (uint32_t)u0, (uint32_t)v0, (u1 - u0) * 4096 / (x1 - x0), (v1 - v0) * 4096 / (y1 - y0), true, (uint32_t)v1, page, at[2] >> 16, blend, cost);
			return 9;
		}
		default: return 0;
	}
}

void gpu_run(const uint32_t *base, const uint32_t *first, struct gpu_cost *cost)
{
	const uint32_t *packet = first;

	memset(cost, 0, sizeof *cost);
	state.clut = ~0u;
	state.check = false;
	for (;;)
	{
		const uint32_t size = *packet >> 24, link = *packet & 0xFFFFFFu;

		cost->packets++;
		cost->words += size + 1u;
		cost->longest = size > cost->longest ? size : cost->longest;
		for (uint32_t at = 0; at < size;)
		{
			const uint32_t taken = command(packet + 1 + at, size - at, cost);

			if (!taken || at + taken > size)
			{
				cost->wrong++;
				break;
			}
			at += taken;
		}
		if (link == 0xFFFFFFu)
			return;
		packet = base + link / 4u;
	}
}
