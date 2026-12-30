/*
 *    Name:        ps1_census.c
 *    Description: what each frame asks of the picture, counted for the PS1 port (tools/ps1/census). Reads only.
 *
 *    license:BSD-3-Clause
 */
#include "game.h"
#include "ps1_census.h"
#include "game/data.h"
#include "game/port.h"
#include "video/frame.h"
#include "video/native.h"
#include "video/picture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SLOTS     (1u << 16)
#define FIELDS    49
#define PER_FRAME 2048
#define LONGEST   300

static const char *const names[FIELDS] = {
	"frame", "stage", "game_mode", "system_mode", "players", "list_sprites", "shown", "unique", "unique_bytes", "raw_bytes",
	"new_prev", "new_60", "win_60", "win_300", "zoomed", "flip_x", "flip_y", "bits8", "indirect", "shadow",
	"opaque", "outside", "from_ram", "list_top", "tiles", "tiles_60", "tiles_new_60", "cells", "planes", "zoom_planes",
	"strips_2", "strips_3", "row_select", "windowed", "line_window", "bitmap", "bitmap_words", "text_cells", "blend", "blend_factor",
	"offsets", "colours_changed", "palettes_changed", "sprite_pixels", "wide", "colour_rows", "bitmap_changed", "sprite_bits", "route"
};

struct seen { uint64_t key; uint32_t number, bytes, raw; int32_t last; uint16_t in_60, in_300; };
static struct seen sprites[SLOTS];
static uint32_t sprite_count;
static uint32_t slot_of[SLOTS];
static uint32_t win_60, win_300;
static struct { uint16_t count; uint32_t slot[PER_FRAME]; } ring[LONGEST];
static struct { int32_t last; uint16_t in_60; } tiles[SLOTS];
static struct { uint16_t count; uint16_t tile[4096]; } tile_ring[60];
static uint32_t tiles_60;
static FILE *frames_file, *keys_file, *trace_file, *tiles_file;
static uint32_t now[FIELDS];
static int32_t at;
static uint8_t colour_row[VIDEO_COLOURS / 16];
static uint16_t colours_before[VIDEO_COLOURS];
static uint16_t bitmap_before[0x10000];

enum { FRAME, STAGE, GAME_MODE_, SYSTEM_MODE_, PLAYERS, LISTED, SHOWN, UNIQUE, UNIQUE_BYTES, RAW_BYTES, NEW_PREV, NEW_60, WIN_60,
	WIN_300, ZOOMED, FLIP_X, FLIP_Y, BITS8, INDIRECT, SHADOW, OPAQUE_, OUTSIDE, FROM_RAM, LIST_TOP, TILES, TILES_60,
	TILES_NEW, CELLS, PLANES, ZOOM_PLANES, STRIPS_2, STRIPS_3, ROW_SELECT, WINDOWED, LINE_WINDOW, BITMAP, BITMAP_WORDS,
	TEXT_CELLS, BLEND, BLEND_FACTOR, OFFSETS, COLOURS, PALETTES, PIXELS, WIDE, COLOUR_ROWS, BITMAP_CHANGED, SPRITE_BITS, ROUTE };

/* the bytes of a frame as the PS1 would hold it: its drawn pixels' box, a row a whole number of halfwords */
static uint32_t trimmed(const struct video_sprite_draw *s)
{
	const int each = s->bits8 ? 4 : 8, bits = 32 / each;
	const uint32_t mask = (1u << bits) - 1u;
	int left = 1 << 20, right = -1, top = 1 << 20, bottom = -1;

	for (int y = 0; y < s->source_height; y++)
		for (int w = 0; w < s->source_width; w++)
		{
			const size_t place = ((size_t)(s->bank << 20) + ((s->address + (uint32_t)(y * s->source_width + w)) & 0xFFFFFu)) * 4u;
			const uint8_t *b;
			uint32_t word;

			if (place + 4u > GAME_SPRITES_SIZE)
				return 0;
			b = &game_sprites[place];
			word = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
			for (int i = 0; i < each; i++)
			{
				const uint32_t pen = word >> (bits * (each - 1 - i)) & mask;

				if (pen == 0 || (s->end_pen && pen == mask && (i == 0 || i == each - 1)))
					continue;
				if (w * each + i < left) left = w * each + i;
				if (w * each + i > right) right = w * each + i;
				if (y < top) top = y;
				bottom = y;
			}
			if (s->end_pen && (word & mask) == mask)
				break;
		}
	if (right < 0)
		return 0;
	return (uint32_t)(((right - left + 1) * bits + 15) / 16 * 2 * (bottom - top + 1));
}

static uint32_t slot_for(const struct video_sprite_draw *s)
{
	const uint64_t key = 1ull << 63 | (uint64_t)(s->bank << 20 | (s->address & 0xFFFFFu)) << 20 | (uint64_t)s->source_width << 12
		| (uint64_t)s->source_height << 4 | (s->end_pen == 0 ? 2u : 0u) | (s->bits8 ? 1u : 0u);
	uint32_t slot = (uint32_t)(key * 0x9E3779B97F4A7C15ull >> 48);

	while (sprites[slot].key && sprites[slot].key != key)
		slot = (slot + 1u) & (SLOTS - 1u);
	if (!sprites[slot].key)
	{
		sprites[slot].key = key;
		sprites[slot].number = sprite_count;
		slot_of[sprite_count++] = slot;
		sprites[slot].bytes = trimmed(s);
		sprites[slot].raw = (uint32_t)(s->source_width * s->source_height * 4);
		sprites[slot].last = -1000;
		fprintf(keys_file, "%u %06X %d %d %d %d %u\n", sprites[slot].number, (unsigned)(s->bank << 20 | (s->address & 0xFFFFFu)),
			s->source_width, s->source_height, s->bits8 ? 8 : 4, s->end_pen == 0, sprites[slot].bytes);
	}
	return slot;
}

static void on_sprite(const struct video_sprite_draw *s, void *context)
{
	int x0 = s->x_delta > 0 ? s->x : s->x_end + 1, x1 = s->x_delta > 0 ? s->x_end - 1 : s->x;
	int y0 = s->y_delta > 0 ? s->y : s->y_end + 1, y1 = s->y_delta > 0 ? s->y_end - 1 : s->y;
	uint32_t slot;

	(void)context;
	now[LISTED]++;
	if (!s->visible)
		return;
	x0 = x0 > s->inside.left ? x0 : s->inside.left;
	x1 = x1 < s->inside.right ? x1 : s->inside.right;
	y0 = y0 > s->inside.top ? y0 : s->inside.top;
	y1 = y1 < s->inside.bottom ? y1 : s->inside.bottom;
	if (x1 < x0 || y1 < y0)
		return;
	now[SHOWN]++;
	now[PIXELS] += (uint32_t)((x1 - x0 + 1) * (y1 - y0 + 1));
	now[ZOOMED] += s->x_zoom != 0x10000 || s->y_zoom != 0x10000;
	now[FLIP_X] += s->x_delta < 0;
	now[FLIP_Y] += s->y_delta < 0;
	now[BITS8] += s->bits8;
	now[INDIRECT] += s->indirect;
	now[SHADOW] += s->shadow;
	now[OPAQUE_] += s->end_pen == 0;
	now[OUTSIDE] += s->outside.right >= s->outside.left && s->outside.bottom >= s->outside.top
		&& s->outside.left <= x1 && s->outside.right >= x0 && s->outside.top <= y1 && s->outside.bottom >= y0;
	if (s->from_ram)
	{
		now[FROM_RAM]++;
		return;
	}
	slot = slot_for(s);
	{
		const uint32_t traced = sprites[slot].number | (s->x_zoom != 0x10000 || s->y_zoom != 0x10000 ? 1u << 16 : 0u)
			| (s->x_delta < 0 ? 1u << 17 : 0u) | (s->shadow ? 1u << 18 : 0u);
		fwrite(&traced, 4, 1, trace_file);
	}
	if (sprites[slot].last == at)
		return;
	now[UNIQUE]++;
	now[UNIQUE_BYTES] += sprites[slot].bytes;
	now[RAW_BYTES] += sprites[slot].raw;
	if (sprites[slot].last != at - 1)
		now[NEW_PREV] += sprites[slot].bytes;
	if (sprites[slot].in_60++ == 0)
		now[NEW_60] += sprites[slot].bytes, win_60 += sprites[slot].bytes;
	if (sprites[slot].in_300++ == 0)
		win_300 += sprites[slot].bytes;
	sprites[slot].last = at;
	if (ring[at % LONGEST].count < PER_FRAME)
		ring[at % LONGEST].slot[ring[at % LONGEST].count++] = slot;
}

static void on_sprites_due(void)
{
	const uint32_t end = 0xFFFFFFFFu;

	/* (as picture_sprites, video_draw.c: the list goes out with the settings of now) */
	video_state.sprites_shown = video_state.settings.sprites;
	at++;
	if (at >= 60)
		for (uint32_t i = 0; i < ring[(at - 60) % LONGEST].count; i++)
		{
			struct seen *s = &sprites[ring[(at - 60) % LONGEST].slot[i]];
			if (--s->in_60 == 0)
				win_60 -= s->bytes;
		}
	for (uint32_t i = 0; i < ring[at % LONGEST].count; i++)
	{
		struct seen *s = &sprites[ring[at % LONGEST].slot[i]];
		if (--s->in_300 == 0)
			win_300 -= s->bytes;
	}
	ring[at % LONGEST].count = 0;
	memset(now, 0, sizeof now);
	video_sprite_list_draws(GAME_SPRITES_SIZE >> 22, on_sprite, NULL);
	fwrite(&end, 4, 1, trace_file);
	for (uint32_t e = 0; e < VIDEO_LIST_ENTRIES; e++)
		if (video_state.list[e].control >> 14 == 3)
		{
			now[LIST_TOP] = e;
			break;
		}
}

static void tile_shown(uint32_t tile, uint32_t colour)
{
	colour_row[colour & (VIDEO_COLOURS / 16 - 1)] = 1;
	tile &= SLOTS - 1u;
	if (tiles[tile].last == at)
		return;
	now[TILES]++;
	tiles[tile].last = at;
	if (tiles[tile].in_60++ == 0)
	{
		const uint32_t row = tile | (uint32_t)(game->stage & 0xFF) << 16 | (uint32_t)game->system_mode << 24;

		now[TILES_NEW]++, tiles_60++;
		fwrite(&row, 4, 1, tiles_file);
	}
	if (tile_ring[at % 60].count < 4096)
		tile_ring[at % 60].tile[tile_ring[at % 60].count++] = (uint16_t)tile;
}

static void plane_cells(int number, const struct video_plane_list *p, int width)
{
	uint32_t before = 0xFFFFFFFFu;
	int strips = 1;

	for (int y = 0; y < PICTURE_HEIGHT; y++)
	{
		if (number >= 2 && y && (p->line[y].x_start != p->line[y - 1].x_start || p->line[y].source_y != p->line[y - 1].source_y + 1))
			strips++;
		for (int x = 0; x < width; x += x + 8 < width ? 8 : width - x > 1 ? width - x - 1 : 1)
		{
			const uint32_t sx = number < 2 ? (p->zoomed.x_start + p->zoomed.x_step * (uint32_t)x) >> 20 & 0x3FFu
				: (uint32_t)(p->line[y].x_start + p->line[y].x_step * x) & 0x3FFu;
			const uint32_t sy = number < 2 ? (p->zoomed.y_start + p->zoomed.y_step * (uint32_t)y) >> 20 & 0x1FFu
				: (uint32_t)p->line[y].source_y & 0x1FFu;
			const uint32_t cell = (uint32_t)(p->pages[(sy >> 8) * 2u + (sx >> 9)] & 0x7Fu) << 9 | (sy >> 4 & 15u) << 5 | (sx >> 4 & 31u);

			if (cell == before)
				continue;
			before = cell;
			{
				const uint16_t word = video_tile_memory_word(cell);
				if (!(y & 15) || y == PICTURE_HEIGHT - 1)
					now[CELLS]++;
				tile_shown((uint32_t)p->bank << 13 | (word & 0x1FFFu), word >> 4 & 0x1FFu);
			}
		}
	}
	if (number >= 2)
		now[STRIPS_2 + number - 2] = (uint32_t)strips;
}

static void on_frame_shown(void)
{
	static struct video_frame f;
	uint32_t changed[VIDEO_COLOURS / 16] = { 0 };

	if (at < 0)
		return;
	for (uint32_t i = 0; i < tile_ring[at % 60].count; i++)
		if (--tiles[tile_ring[at % 60].tile[i]].in_60 == 0)
			tiles_60--;
	tile_ring[at % 60].count = 0;
	memset(colour_row, 0, sizeof colour_row);
	video_frame_list(&f);
	now[FRAME] = (uint32_t)game_frames();
	now[STAGE] = game->stage;
	now[ROUTE] = game->scroll_position;
	now[GAME_MODE_] = game->game_mode;
	now[SYSTEM_MODE_] = game->system_mode;
	now[PLAYERS] = game->active_player_count;
	now[WIN_60] = win_60;
	now[WIN_300] = win_300;
	now[WIDE] = f.width != 320;
	for (int p = 0; p < 4; p++)
		if (f.plane[p].drawn)
		{
			now[PLANES] |= 1u << p;
			if (p < 2 && (f.plane[p].zoomed.x_step != 1u << 20 || f.plane[p].zoomed.y_step != 1u << 20))
				now[ZOOM_PLANES] |= 1u << p;
			if (video_state.settings.layer[p].windowed)
				now[WINDOWED] |= 1u << p;
			plane_cells(p, &f.plane[p], f.width);
		}
	now[ROW_SELECT] = video_state.settings.lines.row_select[0] | video_state.settings.lines.row_select[1] << 1;
	now[LINE_WINDOW] = video_state.settings.lines.line_window[0] | video_state.settings.lines.line_window[1] << 1;
	now[TILES_60] = tiles_60;
	now[BITMAP] = f.bitmap.drawn ? f.bitmap.bits8 ? 8 : 4 : 0;
	if (f.bitmap.drawn)
		for (int y = 0; y < PICTURE_HEIGHT; y++)
			for (int x = 0; x < f.width; x += f.bitmap.bits8 ? 2 : 4)
			{
				const uint32_t sx = (uint32_t)(x + f.bitmap.x_scroll) & 511u;
				const uint32_t place = f.bitmap.bits8 ? (f.bitmap.row[y] + sx) >> 1 : f.bitmap.row[y] + (sx >> 2);
				const uint16_t word = video_tile_memory_word(place);

				now[BITMAP_WORDS] += word != 0;
				now[BITMAP_CHANGED] += word != bitmap_before[place & 0xFFFFu];
				bitmap_before[place & 0xFFFFu] = word;
			}
	if (f.text_drawn)
		for (uint32_t row = 0; row < 28; row++)
			for (uint32_t column = 0; column < 40; column++)
				now[TEXT_CELLS] += (video_tile_memory_word(VIDEO_TEXT_FIRST_WORD + row * 64u + column) & 0x1FFu) != 0;
	for (int layer = 0; layer < 8; layer++)
	{
		const struct video_mix_layer *l = &f.mix.orders[f.mix.group_mask][layer];
		if (l->index == VIDEO_MIX_BACKDROP)
			break;
		if (l->blend)
			now[BLEND] |= 1u << l->index;
		if (l->offsets < 2 && (f.mix.offsets[l->offsets][0] || f.mix.offsets[l->offsets][1] || f.mix.offsets[l->offsets][2]))
			now[OFFSETS] |= 1u << l->index;
	}
	now[BLEND_FACTOR] = video_state.mixer.blending.on ? (uint32_t)f.mix.blend_factor + 1u : 0u;
	now[SPRITE_BITS] = (uint32_t)f.mix.group_mask + 1u;
	for (int c = 0; c < VIDEO_COLOURS; c++)
		if (video_state.colour[c] != colours_before[c])
			now[COLOURS]++, changed[c / 16] = 1;
	memcpy(colours_before, video_state.colour, sizeof colours_before);
	for (int r = 0; r < VIDEO_COLOURS / 16; r++)
		now[PALETTES] += changed[r], now[COLOUR_ROWS] += colour_row[r];
	fwrite(now, sizeof now, 1, frames_file);
}

static FILE *opened(const char *path, const char *kind)
{
	char name[1024];
	FILE *file;

	snprintf(name, sizeof name, "%s.%s", path, kind);
	if ((file = fopen(name, "wb")) == NULL)
	{
		fprintf(stderr, "%s: cannot be written\n", name);
		exit(1);
	}
	return file;
}

void ps1_census_start(const char *path)
{
	FILE *fields = opened(path, "fields");

	for (int i = 0; i < FIELDS; i++)
		fprintf(fields, "%s\n", names[i]);
	fclose(fields);
	frames_file = opened(path, "frames");
	keys_file = opened(path, "keys");
	trace_file = opened(path, "trace");
	tiles_file = opened(path, "tiles");
	for (uint32_t t = 0; t < SLOTS; t++)
		tiles[t].last = -1000;
	at = -1;
	game_hooks.sprites_due = on_sprites_due;
	game_hooks.frame_shown = on_frame_shown;
}
