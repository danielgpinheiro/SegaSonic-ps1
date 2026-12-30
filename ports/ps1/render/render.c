/*
 *    render.c: render.h: the layers in the mixer's order, the planes, the characters, the bitmap, the palettes
 *
 *    license:BSD-3-Clause
 *    What each layer shows is as runtime/src/video_lists.c works it out; how it is drawn is the PS1's. VRAM, in halfwords:
 *      x 0-319     the pictures at y 0 and 256, 224 lines; under each, 32 lines of palettes: 16 palettes a line that are the
 *                  game's own 1,024 by number, then 4 more for one that is wanted twice with other colour offsets
 *      x 320-1023  texture pages: tiles from the last page of the lower half back, the characters in the lower half's first
 *                  page, the bitmap in the upper half's left when there is one, and sprites in all the rest (sprites.c)
 */
#include "render.h"

#include "../common/lz4_block.h"
#include "cells.h"
#include "fast.h"
#include "packets.h"
#include "sprites.h"
#include "tiles.h"
#include "video/frame.h"
#include "video/native.h"

#include <string.h>

#define PALETTES        1024u
#define SPARE_PALETTES  256u
#define NO_OFFSETS      2u
#define SLOTS           5u         /* ways a palette is made in one picture: its colour offsets, and bit 15 or not */

#define TILE_BLOCKS     64u        /* of 64 tiles' numbers in a set */

#define TEXT_X          320u       /* 512 characters: 256 x 128 pixels */
#define TEXT_Y          256u
#define BITMAP_X        320u
#define BITMAP_Y        0u
#define BITMAP_WIDTH    164u       /* halfwords: a picture's 320 pixels of 8 bits and what a scroll adds */

#define LEVELS          (2 * VIDEO_MIX_LAYERS + 1)
#define SPRITES_MOST    256u
#define CLIPS_MOST      32u
#define REGIONS_MOST    512u

struct render_counts render_counts;
uint32_t *render_packets;
static uint32_t packet_words;
uint32_t *packet_at, *packet_end;
struct strand uploads_strand;

static struct render_made made;
static struct render_upload uploads[UPLOAD_ROOM];
static uint32_t frame_number;

/* ---- palettes ---- */

static struct
{
	uint16_t of[SLOTS][PALETTES];             /* this frame's, by slot: the GPU's number, 0 not asked for yet */
	uint16_t asked[3 * 160];                  /* those that are not 0, to clear them */
	uint32_t asked_count;
	uint8_t holds[PALETTES];                  /* how the one in VRAM was made: the slot's number then, 0 not at all */
	uint8_t taken[PALETTES];                  /* by this frame, 0 or the slot + 1 */
	struct { uint8_t made; bool clear, shadow, stencil; const int *offsets; } slot[SLOTS];
	uint32_t slots;
	uint8_t set_number[3];
	uint8_t last_number;
	int offsets[3][3];
	uint32_t spare;
} palettes;

static uint32_t palette_at(uint32_t number, uint32_t *x, uint32_t *y)
{
	if (number < PALETTES)
	{
		*x = (number & 15u) * 16u;
		*y = number >> 4;
	}
	else
	{
		*x = 256u + (number & 3u) * 16u;
		*y = (number - PALETTES) >> 2;
	}
	*y += *y < 32u ? RENDER_HEIGHT : RENDER_PICTURE_Y + RENDER_HEIGHT - 32u;
	return *y << 6 | *x >> 4;
}

static uint32_t lit(uint32_t colour, const int *offsets)
{
	uint32_t made_of = 0;

	for (uint32_t channel = 0; channel < 3u; channel++)
	{
		int value = (int)(colour >> (5u * channel) & 31u) + offsets[channel];

		value = value < 0 ? 0 : value > 31 ? 31 : value;
		made_of |= (uint32_t)value << (5u * channel);
	}
	return made_of;
}

/* The slot of a set of colour offsets. 'clear': its colours come without bit 15, which a layer over them looks for.
   'shadow': so too, and the last two pens are the black that halves what is there when it is drawn mixed */
#define STENCIL 0xFFu
static uint32_t slot_for(uint32_t set, bool clear, bool shadow)
{
	const uint8_t made_as = set == STENCIL ? STENCIL : (uint8_t)(palettes.set_number[set] << 2 | shadow << 1 | clear);
	uint32_t slot = 0;

	while (slot < palettes.slots && palettes.slot[slot].made != made_as)
		slot++;
	if (slot == SLOTS)
	{
		render_counts.palette_clash++;
		return 0;
	}
	if (slot == palettes.slots)
	{
		palettes.slots++;
		palettes.slot[slot].made = made_as;
		palettes.slot[slot].clear = clear;
		palettes.slot[slot].shadow = shadow;
		palettes.slot[slot].stencil = set == STENCIL;
		palettes.slot[slot].offsets = set == STENCIL || palettes.set_number[set] == palettes.set_number[NO_OFFSETS] ? NULL : palettes.offsets[set];
	}
	return slot;
}

uint32_t palette_for(uint32_t slot, uint32_t number)
{
	uint32_t x, y, place = number, given;
	const uint16_t *const from = &video_state.colour[number * 16u];
	const int *const offsets = palettes.slot[slot].offsets;
	uint32_t *to;

	if (palettes.of[slot][number])
		return palettes.of[slot][number];
	if (palettes.asked_count == sizeof palettes.asked / sizeof palettes.asked[0])
	{
		render_counts.list_full++;
		return palette_at(number, &x, &y);
	}
	if (palettes.taken[number])
	{
		if (palettes.spare == SPARE_PALETTES)
			palettes.spare = 0, render_counts.palette_clash++;
		place = PALETTES + palettes.spare++;
	}
	given = palette_at(place, &x, &y);
	palettes.of[slot][number] = (uint16_t)given;
	palettes.asked[palettes.asked_count++] = (uint16_t)(slot << 10 | number);
	if (place == number)
	{
		palettes.taken[number] = (uint8_t)(slot + 1u);
		if (palettes.holds[number] == palettes.slot[slot].made && !video_marks.palettes[number])
			return given;
		palettes.holds[number] = palettes.slot[slot].made;
		video_marks.palettes[number] = 0;
	}
	if (!packet_room(12u))
		return given;
	to = packet_add(&uploads_strand, 11u);
	to[0] = GP0_UPLOAD;
	to[1] = XY(x, y);
	to[2] = XY(16, 1);
	for (uint32_t i = 0; i < 8u; i++)
	{
		uint32_t both = offsets ? lit(from[2u * i], offsets) | lit(from[2u * i + 1u], offsets) << 16
			: (from[2u * i] & 0x7FFFu) | (from[2u * i + 1u] & 0x7FFFu) << 16;

		if (!palettes.slot[slot].clear)
			both |= 0x80008000u;    /* (a black with bit 15 is drawn) */
		else
		{
			/* (without it, the darkest blue has to do for black) */
			both |= both & 0xFFFFu ? 0u : 0x400u;
			both |= both >> 16 ? 0u : 0x4000000u;
		}
		to[3u + i] = i ? both : both & 0xFFFF0000u;    /* (pen 0 is a hole) */
	}
	if (palettes.slot[slot].shadow)
		to[10] = 0x80008000u;
	if (palettes.slot[slot].stencil)
	{
		/* (added to what is there it changes nothing but bit 15) */
		to[3] = 0x80000000u;
		for (uint32_t i = 1; i < 8u; i++)
			to[3u + i] = 0x80008000u;
	}
	return given;
}

/* 256 colours: sixteen palettes one after the other, on a line of their own */
static uint32_t palette_of_256(uint32_t slot, uint32_t first)
{
	const uint32_t given = palette_for(slot, first & ~15u);
	uint32_t before = given;

	if (first & 15u)
		render_counts.shifted_8bpp++;
	for (uint32_t i = 1; i < 16u; i++)
	{
		const uint32_t next = palette_for(slot, (first & ~15u) + i);

		if (next != before + 1u)
			render_counts.palette_clash++;
		before = next;
	}
	return given;
}

/* The colour offsets of this frame: a set whose offsets are those of another is that one, none of them is none */
static void palettes_start(void)
{
	const struct video_mixer *const mixer = &video_state.mixer;

	for (uint32_t i = 0; i < palettes.asked_count; i++)
	{
		palettes.of[palettes.asked[i] >> 10][palettes.asked[i] & (PALETTES - 1u)] = 0;
		palettes.taken[palettes.asked[i] & (PALETTES - 1u)] = 0;
	}
	palettes.asked_count = 0;
	palettes.spare = 0;
	palettes.slots = 0;
	for (uint32_t set = 0; set < 2u; set++)
	{
		int offsets[3];

		for (uint32_t channel = 0; channel < 3u; channel++)
			offsets[channel] = (int)((mixer->offset[set][channel] & 63u) ^ 32u) - 32;
		if (!(offsets[0] | offsets[1] | offsets[2]))
			palettes.set_number[set] = palettes.set_number[NO_OFFSETS];
		else if (set == 1u && palettes.set_number[0] != palettes.set_number[NO_OFFSETS]
			&& memcmp(offsets, palettes.offsets[0], sizeof offsets) == 0)
			palettes.set_number[1] = palettes.set_number[0];
		else if (palettes.set_number[set] == palettes.set_number[NO_OFFSETS] || (set == 1u && palettes.set_number[1] == palettes.set_number[0])
			|| memcmp(offsets, palettes.offsets[set], sizeof offsets) != 0)
		{
			if (++palettes.last_number == 63u)
			{
				memset(palettes.holds, 0, sizeof palettes.holds);
				palettes.last_number = 2;
			}
			palettes.set_number[set] = palettes.last_number;
		}
		memcpy(palettes.offsets[set], offsets, sizeof offsets);
	}
}

/* ---- uploads ---- */

bool upload_add(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	if (made.upload_count == UPLOAD_ROOM)
	{
		render_counts.uploads_full++;
		return false;
	}
	uploads[made.upload_count++] = (struct render_upload){ from, (uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h };
	return true;
}

/* ---- quads ---- */

/* The texel a quad from 'from' to 'to' shows at pixel 'at' of its length, its corners' being 'u0' and 'u1': the GPU counts from the first
   corner in the upper of its two triangles and from the last one in the lower (tools/ps1/render/gpu_model.c) */
struct quad_texels
{
	int first, last, step;
};

static struct quad_texels quad_texels(int length, int u0, int u1)
{
	const int step = (u1 - u0) * 4096 / length;

	return (struct quad_texels){ u0 * 4096 + 2048, u1 * 4096 + 2048 - length * step, step };
}

/* every texel from pixel 'from' to 'to' of it, both in it, is one of 'low' to 'high' */
static bool quad_inside(const struct quad_texels *of, int from, int to, int low, int high)
{
	const int least = of->first < of->last ? of->first : of->last, most = of->first < of->last ? of->last : of->first;
	const int one = from * of->step, other = to * of->step;

	return least + (one < other ? one : other) >= low * 4096 && most + (one < other ? other : one) < (high + 1) * 4096;
}

#ifndef __mips__
static void quad_strays(int from, int to, int u0, int u1, int first, int end, int low, int high)
{
	const struct quad_texels of = quad_texels(to - from, u0, u1 > 255 ? 255 : u1 < 0 ? 0 : u1);

	for (int at = first; at < end; at++)
		render_counts.strays += !quad_inside(&of, at - from, at - from, low, high);
}
#else
#define quad_strays(...) ((void)0)
#endif

void quad_add(struct strand *strand, int x0, int y0, int x1, int y1, int u0, int v0, int u1, int v1, uint32_t page, uint32_t palette,
	uint32_t blend)
{
	uint32_t *to;

	if (u1 < 0)
	{
		const int part = x0 + (x1 - x0) * u0 / (u0 + 1);    /* (at the frame's size, all but one column) */

		if (part > x0)
			quad_add(strand, x0, y0, part, y1, u0, v0, 0, v1, page, palette, blend);
		x0 = part;
		u0 = u1 = 0;
	}
	if (v1 < 0)
	{
		const int part = y0 + (y1 - y0) * v0 / (v0 + 1);

		if (part > y0)
			quad_add(strand, x0, y0, x1, part, u0, v0, u1, 0, page, palette, blend);
		y0 = part;
		v0 = v1 = 0;
	}
	/* (a corner's texel is a byte: a piece that ends at the page's edge has its last column or line apart, or it would be
	   drawn one texel narrower. Only at its own size: measured, a scaled one is nearer to the game without) */
	if (u1 > 255 && x1 - x0 != u1 - u0)
		u1 = 255;
	if (v1 > 255 && y1 - y0 != v1 - v0)
		v1 = 255;
	if (u1 > 255)
	{
		const int part = x0 + (x1 - x0) * (255 - u0) / (u1 - u0);

		if (part > x0)
			quad_add(strand, x0, y0, part, y1, u0, v0, 255, v1, page, palette, blend);
		x0 = part;
		u0 = u1 = 255;
	}
	if (v1 > 255)
	{
		const int part = y0 + (y1 - y0) * (255 - v0) / (v1 - v0);

		if (part > y0)
			quad_add(strand, x0, y0, x1, part, u0, v0, u1, 255, page, palette, blend);
		y0 = part;
		v0 = v1 = 255;
	}
	if (x0 >= x1 || y0 >= y1 || !packet_room(10u))
		return;
	to = packet_add(strand, 9u);
	to[0] = GP0_QUAD | blend;
	to[1] = XY(x0, y0);
	to[2] = (uint32_t)u0 | (uint32_t)v0 << 8 | palette << 16;
	to[3] = XY(x1, y0);
	to[4] = (uint32_t)u1 | (uint32_t)v0 << 8 | page << 16;
	to[5] = XY(x0, y1);
	to[6] = (uint32_t)u0 | (uint32_t)v1 << 8;
	to[7] = XY(x1, y1);
	to[8] = (uint32_t)u1 | (uint32_t)v1 << 8;
}

/* ---- the layers in order ---- */

struct layer
{
	uint8_t index;            /* VIDEO_MIX_ */
	uint8_t priority;
	uint8_t shift;
	uint8_t set;
	uint8_t slot;             /* of palettes */
	uint8_t blend_layers;     /* what it is mixed with where that is the first under it: 0 when none of it can be */
	uint16_t blend_groups;
	uint16_t palette_base;    /* of palettes */
	uint32_t blend;           /* GP0_BLEND or 0: how it is drawn now */
};

static struct
{
	struct layer layers[VIDEO_MIX_LAYERS];    /* from the top down */
	int count;
	struct
	{
		uint8_t level;                        /* how many layers are over the group's sprites */
		uint8_t shift;
		uint8_t slot;
		uint16_t palette_base;
	} group[16];
	uint32_t group_shift, group_mask, sprite_bits;
	bool blends;                              /* some layer does */
	bool erasing;                             /* bit 15 says where sprites of 'erasing_level' may not be: nothing else has it */
	uint32_t erasing_level;
	struct strand levels[LEVELS];             /* 2n: layer n, 2n - 1: the sprites right over it */
} mix;

static uint32_t offsets_of(bool layer_bit, bool layer_flag)
{
	switch ((video_state.mixer.offset_by_flag ? 2 : 0) | (layer_bit ? 1 : 0))
	{
		case 1: return 2;
		case 2: return layer_flag ? 0 : 2;
		default: return layer_flag ? 0 : 1;
	}
}

static const struct { uint8_t shift, mask, base; } groupings[16] = {
	{ 14, 0x00, 0x01 }, { 14, 0x01, 0x02 }, { 13, 0x03, 0x04 }, { 12, 0x07, 0x08 },
	{ 14, 0x01, 0x00 }, { 13, 0x03, 0x00 }, { 12, 0x07, 0x00 }, { 11, 0x0f, 0x00 },
	{ 14, 0x01, 0x00 }, { 13, 0x03, 0x00 }, { 12, 0x07, 0x00 }, { 11, 0x0f, 0x00 },
	{ 13, 0x01, 0x00 }, { 12, 0x03, 0x00 }, { 11, 0x07, 0x00 }, { 10, 0x0f, 0x00 }
};

/* (as runtime/src/video_lists.c) */
static uint16_t groups_blended(uint32_t encoding)
{
	const uint32_t bit = 1u << (encoding & 15u);

	switch (encoding >> 4 & 3u)
	{
		case 0: return (uint16_t)bit;
		case 1: return (uint16_t)(bit | (bit - 1u));
		case 2: return (uint16_t)~(bit - 1u);
		default: return 0xFFFFu;
	}
}

/* A layer that blends does it only where the first thing under it is one of those it blends with; over all else it is as any
   other. What it blends with is drawn with bit 15 in its pixels, the rest without; then the layer is drawn twice: as it is where
   there is no bit 15 (which leaves it there), and mixed half and half everywhere, which changes nothing where it is already */
static bool under_blends(int place, uint32_t bit, uint32_t groups)
{
	for (int over = place - 1; over >= 0; over--)
		if (mix.layers[over].blend_layers)
			return (mix.layers[over].blend_layers & bit) && (mix.layers[over].blend_groups & groups);
	return true;
}

static void find_blends(void)
{
	mix.blends = false;
	for (int place = 0; place < mix.count; place++)
	{
		struct layer *const layer = &mix.layers[place];
		bool any = false;

		if (!layer->blend_layers)
			continue;
		for (int under = place + 1; under < mix.count; under++)
			any |= layer->blend_layers >> mix.layers[under].index & 1u;
		if (layer->blend_layers >> VIDEO_MIX_SPRITES & 1u)
			for (uint32_t group = 0; group <= mix.group_mask; group++)
				any |= mix.group[group].level > place && (layer->blend_groups >> group & 1u);
		if (!any)
			layer->blend_layers = 0;
		mix.blends |= any;
	}
}

static void find_slots(void)
{
	const struct video_mixer *const mixer = &video_state.mixer;

	for (int place = 0; place < mix.count; place++)
	{
		struct layer *const layer = &mix.layers[place];
		bool clear = mix.erasing || !under_blends(place, 1u << layer->index, 0xFFFFu);

		if (clear && layer->blend_layers)
		{
			render_counts.blend_clash++;
			clear = false;
		}
		layer->slot = (uint8_t)slot_for(layer->set, clear, false);
	}
	for (uint32_t group = 0; group <= mix.group_mask; group++)
		mix.group[group].slot = (uint8_t)slot_for(offsets_of(mixer->offset_layer[6], mixer->sprites.offset_flag),
			(mix.erasing && mix.group[group].level != mix.erasing_level) || !under_blends(mix.group[group].level, 1u << VIDEO_MIX_SPRITES, 1u << group), false);
}

static void find_order(bool bitmap_hidden)
{
	static const uint8_t layer_of[] = { VIDEO_LAYER_TEXT, 0, 1, 2, 3, VIDEO_LAYER_BITMAP };
	const struct video_mixer *const mixer = &video_state.mixer;
	const struct video_settings *const settings = &video_state.settings;
	const uint32_t grouping = mixer->sprites.grouping;

	mix.count = 0;
	for (uint32_t index = VIDEO_MIX_TEXT; index <= VIDEO_MIX_BACKDROP; index++)
	{
		const bool backdrop = index == VIDEO_MIX_BACKDROP;
		const struct video_mixing *const mixing = &mixer->layer[backdrop ? 6 : index];
		struct layer layer;
		int place;

		if (index == VIDEO_MIX_SPRITES)
			continue;
		if (!backdrop)
		{
			const struct video_visibility *const seen = &settings->layer[layer_of[index]];

			if (seen->hidden || seen->disabled || mixing->priority == 0 || (index == VIDEO_MIX_PLANE_2 && settings->plane_2_off)
				|| (index == VIDEO_MIX_PLANE_3 && settings->plane_3_off) || (index == VIDEO_MIX_BITMAP && bitmap_hidden))
				continue;
		}
		layer.index = (uint8_t)index;
		layer.priority = (uint8_t)(backdrop ? 1u << 3 : (uint32_t)mixing->priority << 3 | (6u - index));
		layer.palette_base = (uint16_t)(mixing->palette_base << 2);
		layer.shift = mixing->shift;
		layer.blend = 0;
		layer.blend_layers = !backdrop && mixer->blending.on ? mixer->blend[index].layers : 0u;
		layer.blend_groups = backdrop ? 0u : groups_blended(mixer->blend[index].sprite_groups);
		layer.set = (uint8_t)(backdrop ? offsets_of(mixer->offset_layer[8], mixer->offset_backdrop_flag)
			: offsets_of(mixer->offset_layer[index], mixer->blend[index].offset_flag));
		for (place = mix.count++; place > 0 && mix.layers[place - 1].priority < layer.priority; place--)
			mix.layers[place] = mix.layers[place - 1];
		mix.layers[place] = layer;
	}

	mix.group_shift = groupings[grouping].shift;
	mix.group_mask = groupings[grouping].mask;
	mix.sprite_bits = ((1u << mix.group_shift) - 1u) & 0x3FFFu;
	for (uint32_t group = 0; group <= mix.group_mask; group++)
	{
		const struct video_mixing *const mixing = &mixer->group[groupings[grouping].base | group];
		const uint32_t priority = (uint32_t)mixing->priority << 3 | 7u;
		int over = 0;

		while (over < mix.count && priority <= mix.layers[over].priority)
			over++;
		mix.group[group].level = (uint8_t)over;
		mix.group[group].shift = mixing->shift;
		mix.group[group].palette_base = (uint16_t)((mixer->sprites.palette_source != 3 ? mixing->palette_base : mixer->sprites.palette_base) << 2);
	}
	find_blends();
	for (int level = 0; level < 2 * mix.count; level++)
		strand_start(&mix.levels[level]);
}

/* ---- the parts of the picture a layer's windows leave ---- */

struct region { int16_t x0, y0, x1, y1; };
static struct region regions[REGIONS_MOST];

static void region_add(uint32_t *count, int x0, int y0, int x1, int y1)
{
	if (x0 >= x1)
		return;
	/* (the same columns as a part that ends right above) */
	for (uint32_t i = *count; i-- > 0u && i + 4u >= *count;)
		if (regions[i].x0 == x0 && regions[i].x1 == x1 && regions[i].y1 == y0)
		{
			regions[i].y1 = (int16_t)y1;
			return;
		}
	if (*count == REGIONS_MOST)
	{
		render_counts.regions_full++;
		return;
	}
	regions[(*count)++] = (struct region){ (int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1 };
}

/* 'selected': the windows that cut the layer. What is in none of them is drawn when 'outside', what is in one when not */
static uint32_t find_regions(const struct video_visibility *layer, uint32_t selected)
{
	const struct video_settings *const settings = &video_state.settings;
	const bool lines[2] = { settings->lines.line_window[0], settings->lines.line_window[1] };
	const uint32_t table = (uint32_t)settings->lines.table_block * 0x400u;
	struct { int left, right, top, bottom; } window[VIDEO_WINDOWS];
	uint32_t count = 0;

	if (!layer->windowed)
	{
		regions[0] = (struct region){ 0, 0, RENDER_WIDTH, RENDER_HEIGHT };
		return 1;
	}
	for (uint32_t i = 0; i < VIDEO_WINDOWS; i++)
	{
		const uint16_t *const edge = settings->window[i].edge;

		window[i].left = edge[0] & 0x1FF;
		window[i].top = edge[1] & 0xFF;
		window[i].right = (edge[2] & 0x1FF) + 1;
		window[i].bottom = (edge[3] & 0xFF) + 1;
	}
	for (int y = 0, end; y < RENDER_HEIGHT; y = end)
	{
		int from[VIDEO_WINDOWS], to[VIDEO_WINDOWS], here = 0, x = 0;

		end = RENDER_HEIGHT;
		for (uint32_t i = 0; i < VIDEO_WINDOWS; i++)
		{
			int left = window[i].left, right = window[i].right, place;

			if (!(selected >> i & 1u))
				continue;
			if (y < window[i].top)
			{
				end = window[i].top < end ? window[i].top : end;
				continue;
			}
			if (y >= window[i].bottom)
				continue;
			end = window[i].bottom < end ? window[i].bottom : end;
			if ((i == 2u || i == 3u) && lines[i - 2u])
			{
				const uint32_t place_of = table + 0x100u * (i - 2u) + (uint32_t)y;
				const uint32_t first = video_tile_memory_word(place_of), last = video_tile_memory_word(place_of + 0x200u);

				end = y + 1;
				if (first == 0xFFFFu || last == 0xFFFFu)
					continue;
				left = (int)(first & 0x1FFu);
				right = (int)(last & 0x1FFu) + 1;
			}
			right = right > RENDER_WIDTH ? RENDER_WIDTH : right;
			if (left >= right)
				continue;
			for (place = here++; place > 0 && from[place - 1] > left; place--)
			{
				from[place] = from[place - 1];
				to[place] = to[place - 1];
			}
			from[place] = left;
			to[place] = right;
		}
		for (int i = 0; i < here; i++)
		{
			if (layer->outside)
				region_add(&count, x, y, from[i], end);
			else
				region_add(&count, from[i] > x ? from[i] : x, y, to[i], end);
			x = to[i] > x ? to[i] : x;
		}
		if (layer->outside)
			region_add(&count, x, y, RENDER_WIDTH, end);
	}
	return count;
}

/* ---- tiles ---- */

static uint8_t tile_block[4u << 7];                    /* by bank and a tile's number / 64: its block of places, 0 none */
static uint16_t tile_place[TILE_BLOCKS][64];           /* block 0: none of them here */
static uint32_t fast_bank = ~0u;                       /* whose blocks are in the fast memory */

void render_tiles_set(const uint8_t *file, uint8_t *work)
{
	const uint32_t count = *(const uint32_t *)(file + 4);
	const uint16_t *const numbers = (const uint16_t *)(file + 8);
	const uint8_t *const kinds = file + 8 + ((count * 2u + 3u) & ~3u);
	const uint8_t *at = kinds + ((count + 3u) & ~3u);
	uint32_t blocks = 1, pages = (count + 255u) / 256u;

	fast_bank = ~0u;

	memset(tile_block, 0, sizeof tile_block);
	for (uint32_t i = 0; i < 64u; i++)
		tile_place[0][i] = TILE_ABSENT;
	sprites_room_take(TILE_PAGE_X(TILE_PAGES - 1), TILE_PAGE_Y, TILE_PAGES * 64, 256u, false);
	sprites_room_take(TILE_PAGE_X(pages - 1u), TILE_PAGE_Y, pages * 64u, 256u, true);
	for (uint32_t i = 0; i < count; i++)
	{
		const uint32_t block = numbers[i] >> 6;

		if (numbers[i] & 0x8000u)    /* the one before, turned */
			continue;
		if (!tile_block[block])
		{
			for (uint32_t other = 0; other < 64u; other++)
				tile_place[blocks][other] = TILE_ABSENT;
			tile_block[block] = (uint8_t)blocks++;
		}
		tile_place[tile_block[block]][numbers[i] & 63u] = (uint16_t)(kinds[i] & 1u ? TILE_EMPTY : TILE_HERE | (i & 15u) << 4 | (i & 0xF0u) << 8 | i >> 8 | (kinds[i] & 2u ? TILE_WHOLE : 0u)
			| (uint32_t)(kinds[i] >> 2 & 3u) << TILE_TURN_AT);
	}
	/* pieces of 64 tiles, 8 bytes a row one tile under the other: a strip of 4 halfwords x 256 lines holds 16 */
	for (uint32_t first = 0; first < count; first += 64u)
	{
		const uint32_t size = *(const uint32_t *)at, here = count - first < 64u ? count - first : 64u;

		lz4_block_unpack(at + 4, size, work);
		at += 4u + ((size + 3u) & ~3u);
		for (uint32_t i = 0; i < here; i++)
		{
			const uint32_t place = first + i;

			render_upload_now(work + i * 128u, TILE_PAGE_X(place >> 8) + (place & 15u) * 4u, TILE_PAGE_Y + (place & 0xF0u), 4, 16);
		}
	}
}

/* what the loops over the cells look at most, in the CPU's fast memory: the current bank's 128 blocks of places */
#ifdef __mips__
#define FAST_BLOCKS ((const uint16_t **)FAST_MEMORY)
#else
static const uint16_t *fast_blocks[128];
#define FAST_BLOCKS fast_blocks
#endif
/* (a bank's 128 blocks) */
static void bank_choose(uint32_t bank)
{
	if (bank == fast_bank)
		return;
	fast_bank = bank;
	for (uint32_t i = 0; i < 128u; i++)
		FAST_BLOCKS[i] = tile_place[tile_block[bank | i]];
}

/* Where the planes drawn so far, which are over those to come, leave nothing to see: whole tiles, by the cells of the first
   of them. The game's two halves of a stage's floor scroll as one or nearly so, and many of the lower one's cells fall away */
#define COVER_ROWS     64u

static struct
{
	bool any;
	/* of the source, 12.20: a pixel's step, and how far in its cell the picture's corner is */
	uint32_t x_step, y_step, x_in, y_in;
	int rows, columns;             /* cells that are in the picture */
	uint64_t row[COVER_ROWS];
} cover;

struct cover_use
{
	bool looks, marks;
	uint32_t x_in, y_in;
};

/* 'whole': the plane is seen in all of the picture */
static bool cover_wanted;    /* another plane is under the one being drawn */

static struct cover_use cover_start(bool whole, bool mixes, uint32_t x_start, uint32_t x_step, uint32_t y_start, uint32_t y_step)
{
	struct cover_use use = { false, false, x_start & 0xFFFFFFu, y_start & 0xFFFFFFu };

	if (!whole)
		return use;
	if (!cover.any)
	{
		/* (one that mixes leaves what is under it to see) */
		if (mixes || !cover_wanted)
			return use;
		cover.any = true;
		cover.x_step = x_step;
		cover.y_step = y_step;
		cover.x_in = use.x_in;
		cover.y_in = use.y_in;
		cover.columns = (int)((use.x_in + (RENDER_WIDTH - 1u) * x_step) >> 24) + 1;
		cover.rows = (int)((use.y_in + (RENDER_HEIGHT - 1u) * y_step) >> 24) + 1;
		if (cover.columns > 64 || cover.rows > (int)COVER_ROWS)
		{
			cover.any = false;
			return use;
		}
		memset(cover.row, 0, (uint32_t)cover.rows * sizeof cover.row[0]);
		use.marks = true;
		return use;
	}
	use.looks = cover.x_step == x_step && cover.y_step == y_step;
	use.marks = use.looks && cover_wanted && !mixes && cover.x_in == use.x_in && cover.y_in == use.y_in;
	return use;
}

static uint64_t cover_row(int row)
{
	return row < 0 || row >= cover.rows ? ~(uint64_t)0 : cover.columns < 64 ? cover.row[row] | ~(uint64_t)0 << cover.columns : cover.row[row];
}

/* The columns of a plane's row of cells that are hidden: each by the one, two or four of the cover's it lies under. What is
   out of the picture hides */
static uint64_t cover_over(const struct cover_use *use, int row)
{
	uint64_t hidden;

	if (!use->looks)
		return 0;
	hidden = cover_row(cover.y_in < use->y_in ? row - 1 : row);
	if (cover.y_in < use->y_in)
		hidden &= cover_row(row);
	else if (cover.y_in > use->y_in)
		hidden &= cover_row(row + 1);
	if (cover.x_in < use->x_in)
		hidden &= hidden << 1 | 1u;
	else if (cover.x_in > use->x_in)
		hidden &= hidden >> 1 | (uint64_t)1 << 63;
	return hidden;
}

struct plane_draw
{
	const struct layer *layer;
	const uint16_t *resolved;    /* palettes.of the layer's slot */
	uint32_t bank;               /* of tiles, in blocks of 64 */
	uint32_t pages[4];           /* the first cell of each */
	struct strand turned;        /* quads */
	struct strand cells;         /* rectangles */
	struct cell_run run;
};

#ifdef __mips__
#define PLANE_DRAW ((struct plane_draw *)(FAST_MEMORY + FAST_AT_DRAW))
_Static_assert(FAST_AT_DRAW + sizeof(struct plane_draw) <= FAST_BYTES, "the fast memory");
#else
static struct plane_draw plane_drawn;
#define PLANE_DRAW (&plane_drawn)
#endif

/* The packet the rectangles go in is the last thing in the packets' memory while the loop runs: whoever else wants of it
   ends it first */
static void cells_close(struct plane_draw *draw)
{
	struct cell_run *const run = &draw->run;

	if (!run->head)
		return;
	*run->head = (CELL_PACKET - run->room) << 24;
	draw->cells.last = run->head;
	run->head = NULL;
	packet_at = run->to;
}

static void cells_open(struct plane_draw *draw)
{
	struct cell_run *const run = &draw->run;

	/* (the first one is linked now, though it may stay empty) */
	run->to = packet_at;
	*draw->cells.last |= PACKET_LINK(run->to);
	run->head = run->to++;
	run->room = CELL_PACKET;
}

static void tile_missing(uint32_t tile)
{
	render_missing(false, tile);
	render_counts.tiles_missing++;
}

#ifdef SEGASONIC_VIDEO_PACKED
#define CELLS_FROM(at, count) (&video_state.word[(at) & 0xFFFFu])
#else
static const uint16_t *cells_from(uint32_t at, uint32_t count)
{
	static uint16_t row[32];

	for (uint32_t i = 0; i < count; i++)
		row[i] = video_tile_memory_word(at + i);
	return row;
}
#define CELLS_FROM(at, count) cells_from(at, count)
#endif

/* A cell that is mirrored or whose sides are cut */
static void cell_quad(struct plane_draw *draw, uint32_t cell, uint32_t place, uint32_t palette, int x, int y, int x0, int x1, int top, int bottom)
{
	const int left = x < x0 && x0 > 0 ? x0 - x : 0, right = x + 16 > x1 && x1 < RENDER_WIDTH ? x1 - x : 16;
	const int u = (int)(place & 0xF0u), v = (int)(place >> 8 & 0xF0u);

	quad_add(&draw->turned, x + left, y + top, x + right, y + bottom, cell & 0x4000u ? u + 15 - left : u + left,
		cell & 0x8000u ? v + 15 - top : v + top, cell & 0x4000u ? u + 15 - right : u + right,
		cell & 0x8000u ? v + 15 - bottom : v + bottom, PAGE_AT(TILE_PAGE_X(place & 15u), TILE_PAGE_Y), palette, draw->layer->blend);
}

/* A row's mirrored cells whose turned tile is not in VRAM too, whole at their sides: as cell_quad has them */
#ifdef __mips__
#define TURNED ((uint32_t *)(FAST_MEMORY + FAST_AT_TURNED))
#else
static uint32_t turned_cells[2u * 32u];
#define TURNED turned_cells
#endif

static void cells_turned(struct plane_draw *draw, int y, int top, int bottom)
{
	const uint32_t *from = TURNED, *const to_end = draw->run.turned;
	const uint32_t command = GP0_QUAD | draw->layer->blend, above = (uint32_t)(y + top) << 16, below = (uint32_t)(y + bottom) << 16;

	for (; from < to_end; from += 2)
	{
		const uint32_t palette = from[0] & 0xFFFF0000u, x = from[0] & 0xFFFFu, right = (x + 16u) & 0xFFFFu, cell = from[1] >> 16, place = from[1];
		const uint32_t across = place & 0xF0u, down = place >> 8 & 0xF0u, page = PAGE_AT(TILE_PAGE_X(place & 15u), TILE_PAGE_Y) << 16;
		uint32_t u0 = across, u1 = across + 16u, v0 = down + (uint32_t)top, v1 = down + (uint32_t)bottom, *to;

		if (cell & 0x4000u)
		{
			u0 = across + 15u;
			u1 = across - 1u;
		}
		if (cell & 0x8000u)
		{
			v0 = down + 15u - (uint32_t)top;
			v1 = down + 15u - (uint32_t)bottom;
		}
		/* (one that ends at its page's edge is two) */
		if (u1 > 255u || v1 > 255u)
		{
			quad_add(&draw->turned, (int16_t)x, y + top, (int16_t)x + 16, y + bottom, (int)u0, (int)v0, (int)u1, (int)v1, page >> 16, palette >> 16, draw->layer->blend);
			continue;
		}
		if (!packet_room(10u))
			return;
		to = packet_add(&draw->turned, 9u);
		v0 <<= 8;
		v1 <<= 8;
		to[0] = command;
		to[1] = x | above;
		to[2] = u0 | v0 | palette;
		to[3] = right | above;
		to[4] = u1 | v0 | page;
		to[5] = x | below;
		to[6] = u0 | v1;
		to[7] = right | below;
		to[8] = u1 | v1;
	}
}

/* The cells of the part (x0, y0)-(x1, y1) of the picture, the source's (sx, sy) at its corner. Whole cells may lie over
   the part's edges where those are the picture's. (The loop runs a thousand times a frame: every load of it counts) */
static void plane_cells(struct plane_draw *draw, bool whole, int x0, int y0, int x1, int y1, uint32_t sx, uint32_t sy)
{
	const uint32_t blend = draw->layer->blend, base = draw->layer->palette_base, shift = draw->layer->shift + 4u, colours = 0x1FFFu >> shift;
	const struct cover_use use = cover_start(whole, draw->layer->blend_layers, sx << 20, 1u << 20, sy << 20, 1u << 20);
	const bool looks = use.looks || use.marks;
	const int first_x = x0 - (int)(sx & 15u);
	const uint32_t count = (uint32_t)(x1 - first_x + 15) >> 4;
	const uint32_t cut_first = first_x < x0 && x0 > 0, cut_last = x1 < RENDER_WIDTH && ((x1 - first_x) & 15);
	struct cell_run *const run = &draw->run;
	int line = 0;

	run->colours = draw->resolved + base;
	run->shift = shift - 1u;
	run->mask = colours << 1;
	if (base + colours >= PALETTES)
		render_counts.palette_clash++;    /* (no layer's go past the last one) */
	for (int y = y0 - (int)(sy & 15u); y < y1; y += 16, line++)
	{
		const uint32_t row = (sy + (uint32_t)(y - y0) + 15u) & 0x1F0u;    /* (y - y0 is negative for the first) */
		const uint32_t *const pages = &draw->pages[row >> 8 << 1];
		const uint32_t cells = (row >> 4 & 15u) << 5;
		const int top = y < y0 && y0 > 0 ? y0 - y : 0, bottom = y + 16 > y1 && y1 < RENDER_HEIGHT ? y1 - y : 16;
		const bool cut = bottom - top != 16;
		uint32_t column = sx >> 4 & 63u, done = 0;

		if (!packet_room(22u * 12u + PACKET_WORDS))
			return;
		run->rect = (cut ? GP0_RECT : GP0_RECT_16) | blend;
		run->y = (uint32_t)(y + top) << 16;
		run->down = (uint32_t)top << 8;
		run->size = cut ? XY(16, bottom - top) : 0u;
		run->x = (uint32_t)first_x;
		run->bit = looks ? 1u : 0u;
		run->hidden = use.looks ? (uint32_t)cover_over(&use, line) : 0u;
		run->whole = 0;
		run->turned = TURNED;
		if (!run->head)
			cells_open(draw);
		while (done < count)
		{
			/* (as far as the map's page goes, and the cells whose sides are cut alone) */
			const uint32_t at = pages[column >> 5] | cells | (column & 31u);
			uint32_t here = 32u - (column & 31u);
			bool alone = false;

			here = here < count - done ? here : count - done;
			if ((cut_first && done == 0u) || (cut_last && done == count - 1u))
			{
				here = 1;
				alone = true;
			}
			else if (cut_last && done + here == count)
				here--;
			column = (column + here) & 63u;
			done += here;
			run->at = CELLS_FROM(at, here);
			run->end = run->at + here;
			while (alone ? run->at < run->end : cells_run(run, FAST_BLOCKS))
			{
				const uint32_t cell = *run->at, place = FAST_BLOCKS[cell >> 6 & 127u][cell & 63u];
				const uint32_t number = (base + (cell >> shift & colours)) & (PALETTES - 1u);

				if (place > TILE_ABSENT && !(run->hidden & run->bit))
				{
					uint32_t palette;

					cells_close(draw);
					palette = palette_for(draw->layer->slot, number);
					if (alone)
						cell_quad(draw, cell, place, palette, (int)run->x, y, x0, x1, top, bottom);
					cells_open(draw);
					if (!alone)
						continue;    /* (it has its palette now) */
					if (place & TILE_WHOLE)
						run->whole |= run->bit;
				}
				else if (place == TILE_ABSENT)
					tile_missing(draw->bank << 6 | (cell & 0x1FFFu));
				run->at++;
				run->x += 16u;
				run->bit <<= 1;
			}
		}
		packet_at = run->to;
		if (run->turned != TURNED)
		{
			cells_close(draw);
			cells_turned(draw, y, top, bottom);
		}
		if (use.marks)
			cover.row[line] |= run->whole;
	}
}

/* Planes 0 and 1 zoomed: a quad a cell, up to 1,900 of them a frame. Screen column x shows the source's (start + x * step) in
   12.20. A row's columns are the same on every row: worked out once, a word each (the divisions cost more than the rest) */
#define ZOOM_COLUMNS       (RENDER_WIDTH / 4u + 2u)
#define ZOOM_X(one)        ((one) & 0x1FFu)
#define ZOOM_COLUMN(one)   ((one) >> 9 & 63u)
#define ZOOM_U0(one)       ((one) >> 15 & 15u)
#define ZOOM_U1(one)       ((one) >> 19 & 31u)

static uint32_t zoom_side(uint32_t from, int pixels, uint32_t step)
{
	const uint32_t first = from >> 20 & 15u;
	uint32_t end = first + (((uint32_t)pixels * step + 0x80000u) >> 20);

	end = end > 16u ? 16u : end;
	/* (the last pixel must not get to the texel after the cell's: much larger than its source, it would) */
	if (end == 16u && (int)(first * 4096u) + 2048 + (pixels - 1) * ((int)(end - first) * 4096 / pixels) >= 16 * 4096)
		end--;
	return end;
}

static void plane_zoomed(struct plane_draw *draw, bool whole, const struct region *part, uint32_t x_start, uint32_t x_step, uint32_t y_start, uint32_t y_step)
{
	static uint32_t table[ZOOM_COLUMNS + 1u];
	const uint32_t blend = GP0_QUAD | draw->layer->blend, base = draw->layer->palette_base, shift = draw->layer->shift + 4u, colours = 0x1FFFu >> shift;
	const struct cover_use use = cover_start(whole, draw->layer->blend_layers, x_start, x_step, y_start, y_step);
	uint32_t columns = 0, last_number = ~0u, palette = 0;
	int y = part->y0, line = 0;

	x_start &= (1024u << 20) - 1u;
	y_start &= (512u << 20) - 1u;
	for (int x = part->x0; x < part->x1 && columns < ZOOM_COLUMNS;)
	{
		const uint32_t from = x_start + (uint32_t)x * x_step;
		int end = (int)(((((from >> 24) + 1u) << 24) - x_start + x_step - 1u) / x_step);

		end = end > part->x1 ? part->x1 : end;
		table[columns++] = (uint32_t)x | (from >> 24 & 63u) << 9 | (from >> 20 & 15u) << 15 | zoom_side(from, end - x, x_step) << 19;
		x = end;
	}
	table[columns] = (uint32_t)part->x1;
	while (y < part->y1)
	{
		const uint32_t at = y_start + (uint32_t)y * y_step, row = at >> 24 & 31u;
		const uint32_t *const pages = &draw->pages[row >> 4 << 1];
		const uint32_t cells = (row & 15u) << 5;
		int y_end = (int)(((((at >> 24) + 1u) << 24) - y_start + y_step - 1u) / y_step);
		const uint32_t v0 = at >> 20 & 15u;
		const uint64_t hidden = cover_over(&use, line);
		uint32_t skip = (uint32_t)hidden, bit = 1u, found = 0, v1, one = table[0];
		uint64_t whole_here = 0;

		if (!packet_room(columns * 10u))
			return;
		y_end = y_end > part->y1 ? part->y1 : y_end;
		v1 = zoom_side(at, y_end - y, y_step);
		for (uint32_t i = 0; i < columns; i++, bit <<= 1)
		{
			const uint32_t next = table[i + 1u], column = ZOOM_COLUMN(one);
			uint32_t cell, place, number;

			if (!bit)
			{
				/* (past 64 columns nothing hides) */
				bit = i == 32u ? 1u : 0u;
				skip = i == 32u ? (uint32_t)(hidden >> 32) : 0u;
				whole_here |= i == 32u ? found : (uint64_t)found << 32;
				found = 0;
			}
			if (skip & bit)
			{
				one = next;
				continue;
			}
			cell = video_tile_memory_word(pages[column >> 5] | cells | (column & 31u));
			place = FAST_BLOCKS[cell >> 6 & 127u][cell & 63u];
			if (place <= TILE_ABSENT)
			{
				if (place == TILE_ABSENT)
					tile_missing(draw->bank << 6 | (cell & 0x1FFFu));
				one = next;
				continue;
			}
			if (place & TILE_WHOLE)
				found |= bit;
			number = (base + (cell >> shift & colours)) & (PALETTES - 1u);
			if (number != last_number)
			{
				palette = palette_for(draw->layer->slot, number) << 16;
				last_number = number;
				if (!packet_room((columns - i) * 10u))
					return;
			}
			{
				const uint32_t mirror = cell & 0x4000u ? 15u : 0u, over = cell & 0x8000u ? 15u : 0u;
				const uint32_t page = PAGE_AT(TILE_PAGE_X(place & 15u), TILE_PAGE_Y) << 16;
				uint32_t u0 = ZOOM_U0(one), u1 = ZOOM_U1(one), top = v0, bottom = v1;
				uint32_t *to;

				if (mirror | over)
				{
					const int u = (int)(place & 0xF0u), v = (int)(place >> 8 & 0xF0u);

					quad_add(&draw->turned, (int)ZOOM_X(one), y, (int)ZOOM_X(next), y_end, u + (int)(mirror ? 15u - u0 : u0), v + (int)(over ? 15u - top : top),
						u + (int)mirror + (mirror ? -(int)u1 : (int)u1), v + (int)over + (over ? -(int)bottom : (int)bottom), page >> 16, palette >> 16, blend & GP0_BLEND);
					if (!packet_room((columns - i) * 10u))
						return;
					one = next;
					continue;
				}
				u0 += place & 0xF0u;
				u1 += place & 0xF0u;
				u1 -= u1 >> 8;    /* (255 for 256) */
				top += place >> 8 & 0xF0u;
				bottom += place >> 8 & 0xF0u;
				bottom -= bottom >> 8;
				top <<= 8;
				bottom <<= 8;
				to = packet_add(&draw->turned, 9u);
				to[0] = blend;
				to[1] = ZOOM_X(one) | (uint32_t)y << 16;
				to[2] = u0 | top | palette;
				to[3] = ZOOM_X(next) | (uint32_t)y << 16;
				to[4] = u1 | top | page;
				to[5] = ZOOM_X(one) | (uint32_t)y_end << 16;
				to[6] = u0 | bottom;
				to[7] = ZOOM_X(next) | (uint32_t)y_end << 16;
				to[8] = u1 | bottom;
			}
			quad_strays((int)ZOOM_X(one), (int)ZOOM_X(next), (int)ZOOM_U0(one), (int)ZOOM_U1(one), (int)ZOOM_X(one), (int)ZOOM_X(next), 0, 15);
			quad_strays(y, y_end, (int)v0, (int)v1, y, y_end, 0, 15);
			one = next;
		}
		if (use.marks)
			cover.row[line] |= columns > 32u ? whole_here | (columns <= 64u ? (uint64_t)found << 32 : 0u) : found;
		y = y_end;
		line++;
	}
}

/* Parts of planes 2 and 3 as they are cut by windows and by what each line shows. 'x', 'y': the source's at the picture's corner */
struct span
{
	int16_t x0, y0, x1, y1;
	uint16_t x, y;
};

#define SPANS_MOST 512
static struct span spans[SPANS_MOST];
static uint32_t span_count;

static void span_draw(struct plane_draw *draw, bool whole, int x0, int y0, int x1, int y1, const struct span *of)
{
	if (x0 < x1)
		plane_cells(draw, whole && y1 - y0 == RENDER_HEIGHT, x0, y0, x1, y1, of->x + (uint32_t)x0, of->y + (uint32_t)y0);
}

/* The same for a few lines inside one row of cells, a few columns wide: a quad a cell, without what plane_cells prepares */
static void span_side(struct plane_draw *draw, int x0, int y0, int x1, int y1, const struct span *of)
{
	const uint32_t base = draw->layer->palette_base, shift = draw->layer->shift + 4u, colours = 0x1FFFu >> shift;
	const uint32_t sy = of->y + (uint32_t)y0, row = sy >> 4 & 31u;
	const uint32_t *const pages = &draw->pages[row >> 4 << 1];
	const int top = (int)(sy & 15u), bottom = top + y1 - y0;
	uint32_t last_number = ~0u, palette = 0;

	if (x0 >= x1)
		return;
	cells_close(draw);
	for (int x = x0, end; x < x1; x = end)
	{
		const uint32_t sx = of->x + (uint32_t)x, column = sx >> 4 & 63u, left = sx & 15u;
		const uint32_t cell = video_tile_memory_word(pages[column >> 5] | (row & 15u) << 5 | (column & 31u));
		const uint32_t place = FAST_BLOCKS[cell >> 6 & 127u][cell & 63u];
		const uint32_t number = (base + (cell >> shift & colours)) & (PALETTES - 1u);
		const int u = (int)(place & 0xF0u), v = (int)(place >> 8 & 0xF0u);
		int right;

		end = x + 16 - (int)left;
		end = end > x1 ? x1 : end;
		if (place <= TILE_ABSENT)
		{
			if (place == TILE_ABSENT)
				tile_missing(draw->bank << 6 | (cell & 0x1FFFu));
			continue;
		}
		if (number != last_number)
		{
			palette = palette_for(draw->layer->slot, number);
			last_number = number;
		}
		right = (int)left + end - x;
		if (!(cell & 0xC000u) && u + right < 256 && v + bottom < 256 && packet_room(10u))
		{
			const uint32_t u0 = (uint32_t)u + left, u1 = (uint32_t)(u + right), v0 = (uint32_t)(v + top) << 8, v1 = (uint32_t)(v + bottom) << 8;
			const uint32_t above = (uint32_t)y0 << 16, below = (uint32_t)y1 << 16;
			uint32_t *const to = packet_add(&draw->turned, 9u);

			to[0] = GP0_QUAD | draw->layer->blend;
			to[1] = (uint32_t)x | above;
			to[2] = u0 | v0 | palette << 16;
			to[3] = (uint32_t)end | above;
			to[4] = u1 | v0 | PAGE_AT(TILE_PAGE_X(place & 15u), TILE_PAGE_Y) << 16;
			to[5] = (uint32_t)x | below;
			to[6] = u0 | v1;
			to[7] = (uint32_t)end | below;
			to[8] = u1 | v1;
			continue;
		}
		quad_add(&draw->turned, x, y0, end, y1, cell & 0x4000u ? u + 15 - (int)left : u + (int)left, cell & 0x8000u ? v + 15 - top : v + top,
			cell & 0x4000u ? u + 15 - right : u + right, cell & 0x8000u ? v + 15 - bottom : v + bottom, PAGE_AT(TILE_PAGE_X(place & 15u), TILE_PAGE_Y),
			palette, draw->layer->blend);
	}
}

/* A window whose side moves makes a part of each line. What those of a row of cells have in common is drawn as whole cells, and
   line by line what is left at its sides */
static void spans_draw(struct plane_draw *draw, bool whole)
{
	for (uint32_t i = 0; i < span_count; i++)
	{
		struct span *const first = &spans[i], *member[16];
		const int row_end = first->y0 + 16 - ((first->y0 + first->y) & 15);
		int left = first->x0, right = first->x1, y = first->y1;
		uint32_t members = 1;

		if (left >= right)
			continue;
		member[0] = first;
		for (uint32_t j = i + 1u; y < row_end && j < span_count && spans[j].y0 <= y && members < 16u; j++)
		{
			struct span *const one = &spans[j];
			const int l = one->x0 > left ? one->x0 : left, r = one->x1 < right ? one->x1 : right;

			if (one->y0 != y || one->y1 > row_end || one->x != first->x || one->y != first->y || r - l < 32)
				continue;
			left = l;
			right = r;
			y = one->y1;
			member[members++] = one;
		}
		if (left > 0)
			left += -(left + first->x) & 15;
		if (right < RENDER_WIDTH)
			right -= (right + first->x) & 15;
		if (members == 1u || right - left < 16)
		{
			span_draw(draw, whole, first->x0, first->y0, first->x1, first->y1, first);
			continue;
		}
		span_draw(draw, false, left, first->y0, right, y, first);
		for (uint32_t j = 0; j < members; j++)
		{
			struct span *const one = member[j];

			span_side(draw, one->x0, one->y0, left, one->y1, one);
			span_side(draw, right, one->y0, one->x1, one->y1, one);
			one->x1 = one->x0;
		}
	}
	span_count = 0;
}

static int signed_bits(uint32_t value, uint32_t bits)
{
	const uint32_t sign = 1u << (bits - 1u);

	return (int)((value & (2u * sign - 1u)) ^ sign) - (int)sign;
}

static void draw_plane(const struct layer *layer, struct strand *strand)
{
	struct plane_draw *const draw = PLANE_DRAW;
	const struct video_settings *const settings = &video_state.settings;
	const uint32_t number = layer->index - VIDEO_MIX_PLANE_0;
	const struct video_plane *const plane = &settings->plane[number];
	const uint32_t parts = find_regions(&settings->layer[number], plane->windows_selected);
	const bool whole = parts == 1u && regions[0].x0 == 0 && regions[0].y0 == 0 && regions[0].x1 == RENDER_WIDTH && regions[0].y1 == RENDER_HEIGHT;

	*draw = (struct plane_draw){ .layer = layer };
	if (!packet_room(8u))
		return;
	draw->resolved = palettes.of[layer->slot];
	draw->bank = ((settings->external_bank & 1u) << 1 | (settings->tile_bank ? 1u : 0u)) << 7;
	for (uint32_t i = 0; i < 4u; i++)
		draw->pages[i] = (uint32_t)plane->pages[i] << 9;
	draw->run.page = ~0u;
	bank_choose(draw->bank);
	strand_start(&draw->turned);
	strand_start(&draw->cells);
	if (plane->flip)
		render_counts.plane_flipped++;

	if (number < 2u)
	{
		uint32_t x_zoom = plane->zoom_x & 0xFFFu, y_zoom = settings->zoom_y_apart ? plane->zoom_y & 0xFFFu : x_zoom;
		uint32_t x_step, y_step, x_start, y_start;

		x_zoom = x_zoom < 0x80u ? 0x80u : x_zoom;
		y_zoom = y_zoom < 0x80u ? 0x80u : y_zoom;
		x_step = x_zoom == 0x200u ? 1u << 20 : (0x200u << 20) / x_zoom;
		y_step = y_zoom == 0x200u ? 1u << 20 : (0x200u << 20) / y_zoom;
		x_start = ((plane->scroll_x & 0x3FFu) << 20) + ((uint32_t)(plane->scroll_x_fraction & 0xFF00u) << 4);
		y_start = ((plane->scroll_y & 0x1FFu) << 20) + ((uint32_t)(plane->scroll_y_fraction & 0xFE00u) << 4);
		x_start -= (uint32_t)signed_bits(plane->center_x, x_zoom != 0x200u ? 10u : 9u) * x_step;
		y_start -= (uint32_t)signed_bits(plane->center_y, y_zoom != 0x200u ? 10u : 9u) * y_step;
		for (uint32_t i = 0; i < parts; i++)
			if (x_zoom == 0x200u && y_zoom == 0x200u)
				plane_cells(draw, whole, regions[i].x0, regions[i].y0, regions[i].x1, regions[i].y1, (x_start >> 20) + (uint32_t)regions[i].x0,
					(y_start >> 20) + (uint32_t)regions[i].y0);
			else
				plane_zoomed(draw, whole, &regions[i], x_start, x_step, y_start, y_step);
	}
	else
	{
		const uint32_t table = (uint32_t)settings->lines.table_block * 0x400u + 0x100u * (number - 2u);
		const bool line_windows = settings->lines.line_window[number - 2u];
		const bool row_scroll = settings->lines.row_scroll[number - 2u] && !line_windows;
		const bool row_select = settings->lines.row_select[number - 2u] && !line_windows;
		const uint32_t x_scroll = (plane->scroll_x & 0x3FFu) - (plane->center_x & 0x1FFu), y_scroll = plane->scroll_y & 0x1FFu;

		for (uint32_t i = 0; i < parts; i++)
			for (int y = regions[i].y0, end; y < regions[i].y1; y = end)
			{
				uint32_t sx = x_scroll, sy = y_scroll + (uint32_t)y;

				end = regions[i].y1;
				if (row_scroll || row_select)
				{
					const uint32_t scroll = video_tile_memory_word(table + (uint32_t)y) & 0x3FFu;
					const uint32_t select = video_tile_memory_word(table + 0x200u + (uint32_t)y);

					/* (the lines that go on as this one) */
					for (end = y + 1; end < regions[i].y1; end++)
						if ((row_scroll && (video_tile_memory_word(table + (uint32_t)end) & 0x3FFu) != scroll)
							|| (row_select && ((video_tile_memory_word(table + 0x200u + (uint32_t)end) - select - (uint32_t)(end - y)) & 0x1FFu)))
							break;
					sx += row_scroll ? scroll : 0u;
					sy = row_select ? y_scroll + select : sy;
				}
				if (span_count == SPANS_MOST)
					spans_draw(draw, whole);
				spans[span_count++] = (struct span){ regions[i].x0, (int16_t)y, regions[i].x1, (int16_t)end, (uint16_t)(sx & 0x3FFu), (uint16_t)((sy - (uint32_t)y) & 0x1FFu) };
			}
		spans_draw(draw, whole);
	}
	cells_close(draw);
	strand_join(strand, &draw->turned);
	strand_join(strand, &draw->cells);
}

/* ---- characters ---- */

static uint8_t character_known[512];    /* 0 not looked at, 1 blank, 2 in VRAM */
static uint32_t character_bank;
static uint32_t text_page = ~0u, text_rows;    /* the rows with something in them */

static uint32_t character_look(uint32_t character)
{
	const uint32_t first = (character_bank << 9 | character) * 16u;
	uint32_t any = 0, words[8];
	uint32_t *to;

	/* (the high nibble of a byte is the left pixel, on the PS1 the low one) */
	for (uint32_t i = 0; i < 8u; i++)
	{
		const uint32_t word = video_tile_memory_word(first + 2u * i) | (uint32_t)video_tile_memory_word(first + 2u * i + 1u) << 16;

		words[i] = (word >> 4 & 0x0F0F0F0Fu) | (word & 0x0F0F0F0Fu) << 4;
		any |= word;
	}
	if (any && packet_room(12u))
	{
		to = packet_add(&uploads_strand, 11u);
		to[0] = GP0_UPLOAD;
		to[1] = XY(TEXT_X + (character & 31u) * 2u, TEXT_Y + (character >> 5) * 8u);
		to[2] = XY(2, 8);
		memcpy(&to[3], words, sizeof words);
	}
	return character_known[character] = any ? 2 : 1;
}

static void draw_text(const struct layer *layer, struct strand *strand)
{
	const uint32_t bank = video_state.settings.text.font_bank;
	const uint32_t page = (uint32_t)video_state.settings.text.page << 11;
	uint32_t *to = NULL, *head = NULL, left = 0;

	const uint32_t *const looked = (const uint32_t *)(const void *)&video_marks.cells[bank << 9];

	if (page != text_page)
		text_rows = ~0u;
	/* The rows written, 40 cells: 3 marks of 16. (The game's font bank has the map itself in it, as characters nobody shows) */
	for (uint32_t y = 0; y < RENDER_HEIGHT / 8u; y++)
	{
		uint8_t *const marks = &video_marks.cells[(page | y << 6) >> 4];

		for (uint32_t i = 0; i < 3u; i++)
			if (marks[i] & VIDEO_MARK_TEXT)
			{
				text_rows |= 1u << y;
				if (page >> 13 == bank && character_known[((page | y << 6) >> 4 & 511u) + i])
					continue;    /* (seen below) */
				marks[i] &= (uint8_t)~VIDEO_MARK_TEXT;
			}
	}
	/* characters made again: one that was looked at may be another now, a blank one no more */
	for (uint32_t i = 0; i < 128u; i += 4u)
	{
		if (!((looked[i] | looked[i + 1u] | looked[i + 2u] | looked[i + 3u]) & 0x01010101u * VIDEO_MARK_TEXT))
			continue;
		for (uint32_t character = 4u * i; character < 4u * i + 16u; character++)
			if (video_marks.cells[bank << 9 | character] & VIDEO_MARK_TEXT)
			{
				video_marks.cells[bank << 9 | character] &= (uint8_t)~VIDEO_MARK_TEXT;
				if (character_known[character])
					text_rows = ~0u;
				character_known[character] = 0;
			}
	}
	text_page = page;
	if (bank != character_bank)
	{
		text_rows = ~0u;
		character_bank = bank;
		memset(character_known, 0, sizeof character_known);
	}
	if (!packet_room(4u))
		return;
	packet_add(strand, 1u)[0] = GP0_PAGE | PAGE_KEEP | PAGE_AT(TEXT_X, TEXT_Y);
	for (uint32_t y = 0; y < RENDER_HEIGHT / 8u; y++)
	{
		bool some = false;

		if (!(text_rows >> y & 1u))
			continue;
		if (!packet_room(40u * 12u))
			break;
		for (uint32_t x = 0; x < RENDER_WIDTH / 8u; x++)
		{
			const uint32_t cell = video_tile_memory_word(page | y << 6 | x), character = cell & 0x1FFu;
			uint32_t known = character_known[character];

			if (!known)
				known = character_look(character);
			if (known == 1u)
				continue;
			some = true;
			if (!left)
			{
				to = packet_add(strand, 15u);
				head = to - 1;
				left = 5;
			}
			to[0] = GP0_RECT_8 | layer->blend;
			to[1] = XY(x * 8u, y * 8u);
			to[2] = (character & 31u) << 3 | (character >> 5) << 11
				| palette_for(layer->slot, (layer->palette_base + ((cell >> 9) >> layer->shift)) & (PALETTES - 1u)) << 16;
			to += 3;
			left--;
		}
		if (!some)
			text_rows &= ~(1u << y);
	}
	if (left)
		*head = (*head & 0xFFFFFFu) | (15u - 3u * left) << 24;
}

/* ---- the bitmap ---- */

#define BANDS         (RENDER_HEIGHT / 16)
#define BITMAP_BLOCK  32    /* pixels: what is drawn of a band goes by these */

static struct
{
	bool taken;                      /* its place in VRAM is not the sprites' */
	bool bits8;
	uint32_t x_scroll, y_scroll;     /* of what is in VRAM */
	uint16_t drawn[RENDER_HEIGHT];   /* by row: the blocks with something in them */
} bitmap;

static void bitmap_read(bool all, bool bits8, uint32_t x_scroll, uint32_t y_scroll)
{
	const uint32_t row_words = bits8 ? 256u : 128u, in_word = bits8 ? 2u : 4u;
	const uint32_t first = x_scroll / in_word, words = (RENDER_WIDTH + (x_scroll & (in_word - 1u)) + in_word - 1u) / in_word;
	const uint32_t rows = bits8 ? 0xFFu : 0x1FFu;

	for (uint32_t y = 0; y < RENDER_HEIGHT; y++)
	{
		const uint32_t start = ((y + y_scroll) & rows) * row_words;
		uint8_t *const marks = &video_marks.cells[start >> 4];
		uint32_t changed = all, blocks = 0;

		for (uint32_t i = 0; i < row_words / 16u; i++)
			if (marks[i] & VIDEO_MARK_BITMAP)
			{
				marks[i] &= (uint8_t)~VIDEO_MARK_BITMAP;
				changed = 1;
			}
		if (!changed)
			continue;
		for (uint32_t x = 0; x < words; x++)
			if (video_tile_memory_word(start + ((first + x) & (row_words - 1u))))
			{
				blocks |= 1u << (x * in_word / BITMAP_BLOCK);
				x |= BITMAP_BLOCK / in_word - 1u;
			}
		bitmap.drawn[y] = (uint16_t)blocks;
		if (!blocks)
			continue;
#ifdef SEGASONIC_VIDEO_PACKED
		{
			const uint32_t until = first + words <= row_words ? words : row_words - first;

			upload_add(&video_state.word[start + first], BITMAP_X, BITMAP_Y + y, until, 1);
			if (until < words)
				upload_add(&video_state.word[start], BITMAP_X + until, BITMAP_Y + y, words - until, 1);
		}
#else
		{
			static uint16_t copies[RENDER_HEIGHT][BITMAP_WIDTH];

			for (uint32_t x = 0; x < words; x++)
				copies[y][x] = video_tile_memory_word(start + ((first + x) & (row_words - 1u)));
			upload_add(copies[y], BITMAP_X, BITMAP_Y + y, words, 1);
		}
#endif
	}
}

static void bitmap_rect(struct strand *strand, const struct layer *layer, int x, int y, int w, int h, uint32_t palette)
{
	const bool bits8 = bitmap.bits8;
	const uint32_t in_word = bits8 ? 2u : 4u;

	/* (by texture pages of 256 pixels) */
	for (uint32_t u = (uint32_t)x + (bitmap.x_scroll & (in_word - 1u)); w > 0;)
	{
		const int here = w < (int)(256u - (u & 255u)) ? w : (int)(256u - (u & 255u));
		const uint32_t page = PAGE_AT(BITMAP_X + (u >> 8) * (256u / in_word), BITMAP_Y) | (bits8 ? PAGE_8BPP : 0u);
		uint32_t *to;

		if (!packet_room(6u))
			return;
		/* (a rectangle from an odd texel has a wrong first column on a console: the map's part right of its screen) */
		if (u & 1u)
			quad_add(strand, x, y, x + here, y + h, (int)(u & 255u), (int)BITMAP_Y + y, (int)(u & 255u) + here, (int)BITMAP_Y + y + h, page, palette, layer->blend);
		else
		{
			to = packet_add(strand, 5u);
			to[0] = GP0_PAGE | PAGE_KEEP | page;
			to[1] = GP0_RECT | layer->blend;
			to[2] = XY(x, y);
			to[3] = (u & 255u) | (BITMAP_Y + (uint32_t)y) << 8 | palette << 16;
			to[4] = XY(here, h);
		}
		x += here;
		u += (uint32_t)here;
		w -= here;
	}
}

static void draw_bitmap(const struct layer *layer, struct strand *strand)
{
	const struct video_settings *const settings = &video_state.settings;
	const bool bits8 = settings->bitmap_8bpp;
	const uint32_t x_scroll = settings->bitmap.scroll_x & 0x1FFu, y_scroll = settings->bitmap.scroll_y & (bits8 ? 0xFFu : 0x1FFu);
	const uint32_t colour = ((uint32_t)settings->bitmap.palette << 4 & 0x1FF0u) >> 4;
	const bool all = !bitmap.taken || bitmap.bits8 != bits8 || bitmap.x_scroll != x_scroll || bitmap.y_scroll != y_scroll;
	const uint32_t parts = find_regions(&settings->layer[VIDEO_LAYER_BITMAP], 0x10u);
	uint32_t palette = 0;

	if (all)
	{
		if (!bitmap.taken)
			sprites_room_take(BITMAP_X, BITMAP_Y, BITMAP_WIDTH, RENDER_HEIGHT, true);
		bitmap.taken = true;
		bitmap.bits8 = bits8;
		bitmap.x_scroll = x_scroll;
		bitmap.y_scroll = y_scroll;
	}
	bitmap_read(all, bits8, x_scroll, y_scroll);
	for (uint32_t part = 0; part < parts; part++)
		for (int y = regions[part].y0, end; y < regions[part].y1; y = end)
		{
			uint32_t blocks = 0;

			end = (y | 15) + 1 < regions[part].y1 ? (y | 15) + 1 : regions[part].y1;
			for (int row = y; row < end; row++)
				blocks |= bitmap.drawn[row];
			for (int x = regions[part].x0; x < regions[part].x1;)
			{
				const int block = x / BITMAP_BLOCK;
				int to = (block + 1) * BITMAP_BLOCK;

				/* (a scrolled one's blocks begin some pixels before the picture's) */
				if (blocks >> block & 3u)
				{
					while (to < regions[part].x1 && (blocks >> (to / BITMAP_BLOCK) & 3u))
						to += BITMAP_BLOCK;
					to = to < regions[part].x1 ? to : regions[part].x1;
					if (!palette)
						palette = bits8 ? palette_of_256(layer->slot, (layer->palette_base + ((colour & ~15u) >> layer->shift)) & (PALETTES - 1u))
							: palette_for(layer->slot, (layer->palette_base + (colour >> layer->shift)) & (PALETTES - 1u));
					bitmap_rect(strand, layer, x, y, to - x, end - y, palette);
				}
				x = to;
			}
		}
}

/* ---- sprites ---- */

struct sprite
{
	uint32_t address;
	int16_t x, y;             /* its left and top on the screen */
	uint16_t w, h;            /* there */
	uint16_t source_w, source_h;
	uint16_t colour;
	uint8_t flags;            /* SPRITE_ */
	uint8_t flip;             /* bit 0: left to right, bit 1: top to bottom */
	uint8_t clip;
	bool erases;              /* of an earlier one of a higher priority nothing is left where this one is (find_erased) */
	struct region over;       /* then: all those lie in here */
};

static struct sprite_list
{
	uint32_t count, clips;
	struct sprite sprite[SPRITES_MOST];
	struct region clip[CLIPS_MOST];    /* 0: the picture */
} lists[2];
static uint32_t shown;    /* the list the next picture shows; the other went out last */

/* (an entry's eight halfwords are read as four words: a load is what costs) */
typedef uint32_t __attribute__((may_alias)) entry_words;

static struct sprite *take_sprite(const struct sprite_list *list, struct sprite *sprite, const entry_words *entry, uint32_t clip_now, int x_offset, int y_offset)
{
	const uint32_t first = entry[0], size = entry[1], flags = first & 0xFFFFu;
	const uint32_t h = size & 0x3FFu, w = size >> 16 & 0x3FFu, source_h = first >> 24;
	const struct region *const clip = &list->clip[clip_now];
	uint32_t source_w = (first >> 16 & 0x7Eu) * 4u, colours = 0x7FF0u, kind = flags & 0x100u ? SPRITE_OPAQUE : 0u, place, pixels;
	int x, y;

	if (flags & 0x2C00u)
	{
		if (flags & 0x2000u)
			render_counts.indirect++;
		if (flags & 0x400u)
			render_counts.from_ram++;
		if ((flags & 0x800u) && video_state.sprites_shown.shadows)
			render_counts.shadows++;
		if (flags & 0x2400u)
			return sprite;
	}
	if (flags & 0x200u)
	{
		source_w = (first >> 16 & 0x3Fu) * 4u;
		colours = 0x7F00u;
		kind |= SPRITE_BITS8;
	}
	if (!source_w || !source_h || !w || !h)
		return sprite;
	place = entry[2];
	y = (int)(place << 20) >> 20;
	x = (int)(place << 4) >> 20;
	if (flags & 0x10u)
		x += x_offset;
	if (flags & 0x20u)
		y += y_offset;
	/* (0 and 3: its middle is there, 1: its end, 2: its start) */
	if ((flags & 3u) != 2u)
		x -= (flags & 3u) == 1u ? (int)w - 1 : (int)((w - 1u) >> 1);
	if ((flags & 12u) != 8u)
		y -= (flags & 12u) == 4u ? (int)h - 1 : (int)((h - 1u) >> 1);
	if (x >= clip->x1 || y >= clip->y1 || x + (int)w <= clip->x0 || y + (int)h <= clip->y0)
		return sprite;
	if (sprite == list->sprite + SPRITES_MOST)
	{
		render_counts.list_full++;
		return sprite;
	}
	pixels = entry[3];
	sprite->address = (pixels & 0xFFFFu) | (size & 0xF000u) << 4 | (size >> 27 & 1u) << 20 | (size >> 30 & 1u) << 21;
	sprite->x = (int16_t)x;
	sprite->y = (int16_t)y;
	sprite->w = (uint16_t)w;
	sprite->h = (uint16_t)h;
	sprite->source_w = (uint16_t)source_w;
	sprite->source_h = (uint16_t)source_h;
	sprite->colour = (uint16_t)(pixels >> 16 & colours);
	sprite->flags = (uint8_t)kind;
	sprite->flip = (uint8_t)(flags >> 6 & 3u);
	sprite->clip = (uint8_t)clip_now;
	sprite->erases = false;
	return sprite + 1;
}

/* (as video_sprite_list_draws, runtime/src/video_lists.c) */
void render_sprites_due(void)
{
	struct sprite_list *const list = &lists[shown];
	struct sprite *sprite = list->sprite;
	int x_offset = 0, y_offset = 0;
	uint32_t number = 0, clip_now = 0;

	shown ^= 1u;
	video_state.sprites_shown = video_state.settings.sprites;
	if (video_state.sprites_shown.flip)
		render_counts.flipped_screen++;
	list->count = 0;
	list->clips = 1;
	list->clip[0] = (struct region){ 0, 0, RENDER_WIDTH, RENDER_HEIGHT };
	for (uint32_t entries = 0; entries < 1024u; entries++)
	{
		const union video_list_entry *const entry = video_list_kept(number);
		uint32_t command;

		if (!entry)
			goto over;
		command = entry->control;
		switch (command >> 14)
		{
			case 0:
				sprite = take_sprite(list, sprite, (const entry_words *)entry, clip_now, x_offset, y_offset);
				number += (command & 0x3000u) == 0x3000u ? 3u : 1u;
				break;
			case 1:
				if (command & 0x1000u)
				{
					struct region clip = { (int16_t)signed_bits(entry->word[2], 12u), (int16_t)signed_bits(command, 12u),
						(int16_t)(signed_bits(entry->word[3], 12u) + 1), (int16_t)(signed_bits(entry->word[1], 12u) + 1) };

					clip.x0 = clip.x0 < 0 ? 0 : clip.x0;
					clip.y0 = clip.y0 < 0 ? 0 : clip.y0;
					clip.x1 = clip.x1 > RENDER_WIDTH ? RENDER_WIDTH : clip.x1;
					clip.y1 = clip.y1 > RENDER_HEIGHT ? RENDER_HEIGHT : clip.y1;
					for (clip_now = 0; clip_now < list->clips; clip_now++)
						if (memcmp(&list->clip[clip_now], &clip, sizeof clip) == 0)
							break;
					if (clip_now == CLIPS_MOST)
					{
						render_counts.clips_full++;
						clip_now = 0;
					}
					else if (clip_now == list->clips)
						list->clip[list->clips++] = clip;
				}
				if ((command & 0x2000u) && signed_bits(entry->word[7], 12u) >= signed_bits(entry->word[6], 12u)
					&& signed_bits(entry->word[5], 12u) >= signed_bits(entry->word[4], 12u))
					render_counts.outside++;
				number++;
				break;
			case 2:
				if (command & 0x2000u)
				{
					y_offset = signed_bits(entry->word[1], 12u);
					x_offset = signed_bits(entry->word[2], 12u);
				}
				number = command & 0x1FFFu;
				break;
			default:
				goto over;
		}
	}
over:
	list->count = (uint32_t)(sprite - list->sprite);
}

/* where source pixel 'at' of 'source' begins on a screen length of 'screen' */
static int scaled(uint32_t at, uint32_t screen, uint32_t source)
{
	return (int)((at * screen + source - 1u) / source);
}

/* The arcade puts the sprites one over the other whatever their groups: a later one of a lower priority leaves nothing of
   an earlier one of a higher where both are. The game uses it: in the desert a sprite under everything cuts a dune, and a
   pillar of the ice is sent twice, the second time from some line down and under the floor. That one is a shorter
   sprite here (sprite_seen). For the others, the highest level where it happens is drawn from the last sprite to the first,
   only where there is no bit 15 yet; its own sprites leave it, and those of a lower priority put it where they are and
   change nothing else (draw_erased). Nothing under them may have bit 15 then, so it cannot be done while a layer blends */
#define TWINS_APART 4u    /* how many places after the first the second one is looked for */

static uint32_t group_of(const struct sprite *sprite)
{
	return (uint32_t)(sprite->colour | 0x8000u) >> mix.group_shift & mix.group_mask;
}

static inline bool sprites_twin(const struct sprite_list *list, const struct sprite *one, const struct sprite *other)
{
	return other->address == one->address && other < list->sprite + list->count && other->x == one->x && other->y == one->y
		&& other->w == one->w && other->h == one->h && other->flags == one->flags && other->flip == one->flip;
}

static void find_erased(struct sprite_list *list)
{
	uint32_t highest = ~0u;

	mix.erasing = false;
	mix.erasing_level = ~0u;
	for (uint32_t i = 0; i < list->count; i++)
	{
		struct sprite *const sprite = &list->sprite[i];
		const uint32_t level = mix.group[group_of(sprite)].level;
		struct region over;

		if (level <= highest)
		{
			highest = level;
			continue;
		}
		over = (struct region){ RENDER_WIDTH, RENDER_HEIGHT, 0, 0 };
		for (uint32_t j = 0; j < i; j++)
		{
			struct sprite *const under = &list->sprite[j];

			if (mix.group[group_of(under)].level < level && under->x < sprite->x + sprite->w && sprite->x < under->x + under->w
				&& under->y < sprite->y + sprite->h && sprite->y < under->y + under->h && !sprites_twin(list, under, sprite))
			{
				if (mix.blends)
				{
					render_counts.sprites_over++;
					break;
				}
				mix.erasing = sprite->erases = true;
				over.x0 = under->x < over.x0 ? under->x : over.x0;
				over.y0 = under->y < over.y0 ? under->y : over.y0;
				over.x1 = under->x + under->w > over.x1 ? under->x + under->w : over.x1;
				over.y1 = under->y + under->h > over.y1 ? under->y + under->h : over.y1;
				if (mix.group[group_of(under)].level < mix.erasing_level)
					mix.erasing_level = mix.group[group_of(under)].level;
			}
		}
		sprite->over = over;
	}
}

static struct region sprite_seen(const struct sprite_list *list, const struct sprite *sprite)
{
	struct region seen = list->clip[sprite->clip];

	for (uint32_t next = 1; next <= TWINS_APART; next++)
	{
		const struct region *over;

		if (!sprites_twin(list, sprite, sprite + next) || mix.group[group_of(sprite + next)].level <= mix.group[group_of(sprite)].level)
			continue;
		over = &list->clip[sprite[next].clip];

		/* (the later one from some line down) */
		if (over->x0 <= seen.x0 && over->x1 >= seen.x1 && over->y1 >= seen.y1 && over->y0 < seen.y1)
			seen.y1 = over->y0 > seen.y0 ? over->y0 : seen.y0;
	}
	return seen;
}

static void area_set(struct strand *strand, const struct region *area, uint32_t picture_y)
{
	uint32_t *const to = packet_add(strand, 2u);

	to[0] = GP0_AREA_START | (uint32_t)area->x0 | (picture_y + (uint32_t)area->y0) << 10;
	to[1] = GP0_AREA_END | (uint32_t)(area->x1 - 1) | (picture_y + (uint32_t)area->y1 - 1u) << 10;
}

/* One direction of a sprite that is not as large as its source. The arcade shows at pixel n of 'screen' the texel
   n * source / screen, cut to a whole one; the GPU adds half a texel first, and a quad's corners have whole texels only. So
   the quad begins some pixels before the part it is for and ends some after, where the two come together the closest, and the
   drawing area cuts it. (From the far edge when it is mirrored) */
struct side
{
	int first, end;    /* the pixels of the part */
	int from, to;      /* the quad's */
	int u_from, u_to;
};

#define SIDE_MORE 8

static int side_texel(int pixel, uint32_t screen, uint32_t source, int *off)
{
	const int whole = 2 * (int)screen, at = 2 * pixel * (int)source - (int)screen;
	const int texel = at > 0 ? (at + whole - 1) / whole : -(-at / whole);

	*off = texel * whole - at;
	return texel;
}

static void side_find(uint32_t at, uint32_t size, uint32_t screen, uint32_t source, int u, bool mirror, struct side *side)
{
	/* (a pixel further is 'texels' and 'rest' / (2 * screen) texels further: a division is what costs here) */
	const int whole = 2 * (int)screen, texels = (int)(source / screen), rest = 2 * (int)(source % screen);
	struct quad_texels shown;
	int best, off, room, texel;

	side->first = scaled(at, screen, source);
	side->end = scaled(at + size, screen, source);
	/* (when every texel to begin at is before the page: a mirrored sprite much smaller than its source, at the page's edge) */
	side->from = side->first;
	side->u_from = 0;
	best = 1 << 30;
	texel = u - (int)at + side_texel(side->first - mirror, screen, source, &off);
	for (int more = 0; more <= SIDE_MORE && best > (int)screen / 16; more++)
	{
		if (off < best && texel >= 0)
		{
			best = off;
			side->from = side->first - more;
			side->u_from = texel;
		}
		texel -= texels;
		off += rest;
		if (off >= whole)
		{
			off -= whole;
			texel--;
		}
	}
	/* (the last pixel must not get to the texel after the part's: that is another sprite's) */
	room = 2 * ((int)((at + size) * screen) - (side->end - 1) * (int)source);
	best = 1 << 30;
	texel = u - (int)at + side_texel(side->end - mirror, screen, source, &off);
	for (int more = 0; more <= SIDE_MORE && (best > (int)screen / 16 || best >= room); more++)
	{
		if (off < best && (texel <= 255 || more == 0))
		{
			best = off;
			side->to = side->end + more;
			side->u_to = texel;
		}
		texel += texels;
		off -= rest;
		if (off < 0)
		{
			off += whole;
			texel++;
		}
	}
	if (mirror)
	{
		const struct side one = *side;

		side->first = (int)screen - one.end;
		side->end = (int)screen - one.first;
		side->from = (int)screen - one.to;
		side->to = (int)screen - one.from;
		side->u_from = one.u_to > 255 ? 255 : one.u_to;
		side->u_to = one.u_from;
	}
	if (side->first >= side->end)
		return;
	/* (nothing of what lies beside the part in VRAM may show: when the closest does that, or its corner is not a texel of the page,
	   the quad is the part alone, from its first texel to its last. That is half a texel off at most at its ends) */
	shown = quad_texels(side->to > side->from ? side->to - side->from : 1, side->u_from, side->u_to);
	if (side->to <= side->from || side->u_to < 0 || side->u_to > 255
		|| !quad_inside(&shown, side->first - side->from, side->end - 1 - side->from, u, u + (int)size - 1))
	{
		side->from = side->first;
		side->to = side->end;
		side->u_from = mirror ? u + (int)size - 1 : u;
		side->u_to = mirror ? u : u + (int)size - 1;
	}
}

/* A piece of such a sprite: 'x', 'y', 'w', 'h' its part of the source, 'u', 'v' that part's first texel. The drawing area is
   left as the last piece has it */
static void sprite_scaled(struct strand *strand, const struct sprite *sprite, const struct region *clip, uint32_t picture_y, uint32_t x, uint32_t y,
	uint32_t w, uint32_t h, int u, int v, uint32_t page, uint32_t palette, uint32_t blend)
{
	struct side across, down;
	struct region area;

	side_find(x, w, sprite->w, sprite->source_w, u, sprite->flip & 1u, &across);
	if (across.first == across.end)
		return;
	/* (the GPU leaves out what is longer than 1023 x 511) */
	if (across.end - across.first > 1000)
	{
		sprite_scaled(strand, sprite, clip, picture_y, x, y, w / 2u, h, u, v, page, palette, blend);
		sprite_scaled(strand, sprite, clip, picture_y, x + w / 2u, y, w - w / 2u, h, u + (int)(w / 2u), v, page, palette, blend);
		return;
	}
	side_find(y, h, sprite->h, sprite->source_h, v, sprite->flip & 2u, &down);
	if (down.first == down.end)
		return;
	if (down.end - down.first > 490)
	{
		sprite_scaled(strand, sprite, clip, picture_y, x, y, w, h / 2u, u, v, page, palette, blend);
		sprite_scaled(strand, sprite, clip, picture_y, x, y + h / 2u, w, h - h / 2u, u, v + (int)(h / 2u), page, palette, blend);
		return;
	}
	across.first += sprite->x;
	across.end += sprite->x;
	down.first += sprite->y;
	down.end += sprite->y;
	area.x0 = (int16_t)(across.first > clip->x0 ? across.first : clip->x0);
	area.y0 = (int16_t)(down.first > clip->y0 ? down.first : clip->y0);
	area.x1 = (int16_t)(across.end < clip->x1 ? across.end : clip->x1);
	area.y1 = (int16_t)(down.end < clip->y1 ? down.end : clip->y1);
	if (area.x0 >= area.x1 || area.y0 >= area.y1 || !packet_room(16u))
		return;
	quad_strays(sprite->x + across.from, sprite->x + across.to, across.u_from, across.u_to, area.x0, area.x1, u, u + (int)w - 1);
	quad_strays(sprite->y + down.from, sprite->y + down.to, down.u_from, down.u_to, area.y0, area.y1, v, v + (int)h - 1);
	area_set(strand, &area, picture_y);
	quad_add(strand, sprite->x + across.from, sprite->y + down.from, sprite->x + across.to, sprite->y + down.to, across.u_from, down.u_from, across.u_to,
		down.u_to, page, palette, blend);
}

/* 'eraser': not the sprite itself but bit 15 where it is, for one at 'level' */
#define PARTS_SPARE 1024u    /* words left for all else: with less, a frame is drawn whole */

/* a frame drawn by its parts, three in a packet */
static void sprite_parts(struct strand *strand, const struct sparse_frame *of, const struct sprite_piece *piece, int x, int y, uint32_t page, uint32_t palette, uint32_t blend)
{
	const struct sprite_part *part = of->part;

	for (uint32_t left = of->count; left;)
	{
		const uint32_t count = left < 3u ? left : 3u;
		uint32_t *to;

		if (!packet_room(2u + 4u * count))
			return;
		to = packet_add(strand, 1u + 4u * count);
		*to++ = GP0_PAGE | PAGE_KEEP | page;
		left -= count;
		for (uint32_t i = 0; i < count; i++, part++, to += 4)
		{
			to[0] = GP0_RECT | blend;
			to[1] = XY(x + part->x, y + part->y);
			to[2] = (uint32_t)(piece->u + part->x) | (uint32_t)(piece->v + part->y) << 8 | palette << 16;
			to[3] = XY(part->w + 1, part->h + 1);
		}
	}
}

static void draw_sprite(const struct sprite_list *list, const struct sprite *sprite, uint32_t picture_y, uint32_t level, bool eraser)
{
	const uint32_t group = group_of(sprite);
	const uint32_t number = (mix.group[group].palette_base + ((sprite->colour & mix.sprite_bits) >> mix.group[group].shift >> 4)) & (PALETTES - 1u);
	struct region seen = sprite_seen(list, sprite);
	const struct region *const clip = &seen;
	const struct sprite_frame *frame;
	struct strand *strand;
	uint32_t palette, blend = 0, adds = 0;
	bool cut = false;

	/* (it takes away only where something is) */
	if (eraser)
	{
		seen.x0 = sprite->over.x0 > seen.x0 ? sprite->over.x0 : seen.x0;
		seen.y0 = sprite->over.y0 > seen.y0 ? sprite->over.y0 : seen.y0;
		seen.x1 = sprite->over.x1 < seen.x1 ? sprite->over.x1 : seen.x1;
		seen.y1 = sprite->over.y1 < seen.y1 ? sprite->over.y1 : seen.y1;
	}
	/* (under the backdrop, or its window is off the screen: not seen) */
	if (level >= (uint32_t)mix.count || clip->x0 >= clip->x1 || clip->y0 >= clip->y1)
		return;
	frame = sprite_frame_get(sprite->address, sprite->flags, false);
	if (!frame || !frame->pieces)
		return;
	strand = &mix.levels[2u * level + 1u];
	if (eraser)
	{
		palette = sprite->flags & SPRITE_BITS8 ? palette_of_256(slot_for(STENCIL, true, false), number) : palette_for(slot_for(STENCIL, true, false), number);
		blend = GP0_BLEND;
		adds = PAGE_ADDS;
	}
	/* (pens 14 and 15 of the last palette of all darken what is under the sprite) */
	else if ((sprite->colour & mix.sprite_bits) >> 4 == mix.sprite_bits >> 4 && !(sprite->flags & SPRITE_BITS8))
	{
		palette = palette_for(slot_for(offsets_of(video_state.mixer.offset_layer[6], video_state.mixer.sprites.offset_flag), true, true), number);
		blend = GP0_BLEND;
	}
	else
		palette = sprite->flags & SPRITE_BITS8 ? palette_of_256(mix.group[group].slot, number) : palette_for(mix.group[group].slot, number);
	if ((clip->x0 | clip->y0 || clip->x1 != RENDER_WIDTH || clip->y1 != RENDER_HEIGHT) && (sprite->x < clip->x0 || sprite->y < clip->y0 || sprite->x + sprite->w > clip->x1 || sprite->y + sprite->h > clip->y1))
	{
		if (!packet_room(6u))
			return;
		cut = true;
		area_set(strand, clip, picture_y);
	}
	for (uint32_t i = 0; i < frame->pieces; i++)
	{
		const struct sprite_piece *const piece = &frame->piece[i];
		const uint32_t left = frame->x + piece->x * 8u, top = frame->y + piece->y * 8u, w = piece->w + 1u, h = piece->h + 1u;

		if (sprite->w != sprite->source_w || sprite->h != sprite->source_h)
		{
			cut = true;
			sprite_scaled(strand, sprite, clip, picture_y, left, top, w, h, piece->u, piece->v, piece->page | adds, palette, blend);
			continue;
		}
		if (!sprite->flip)
		{
			uint32_t *to;

			if (frame->sparse && packet_at + sparse_frames[frame->sparse - 1u].count * 5u + PARTS_SPARE < packet_end)
			{
				sprite_parts(strand, &sparse_frames[frame->sparse - 1u], piece, sprite->x + (int)left, sprite->y + (int)top, adds | piece->page, palette, blend);
				continue;
			}
			if (!packet_room(6u))
				return;
			to = packet_add(strand, 5u);
			to[0] = GP0_PAGE | PAGE_KEEP | adds | piece->page;
			to[1] = GP0_RECT | blend;
			to[2] = XY(sprite->x + (int)left, sprite->y + (int)top);
			to[3] = piece->u | (uint32_t)piece->v << 8 | palette << 16;
			to[4] = XY(w, h);
			continue;
		}
		{
			const bool mirror = sprite->flip & 1u, over = sprite->flip & 2u;
			const int u = piece->u, v = piece->v;
			const int x0 = sprite->x + (int)(mirror ? sprite->w - left - w : left), y0 = sprite->y + (int)(over ? sprite->h - top - h : top);

			/* (its parts are quads then, of 10 words: only with room to spare) */
			if (frame->sparse && packet_at + sparse_frames[frame->sparse - 1u].count * 10u + PARTS_SPARE < packet_end)
			{
				const struct sparse_frame *const parts = &sparse_frames[frame->sparse - 1u];

				for (uint32_t n = 0; n < parts->count; n++)
				{
					const struct sprite_part *const part = &parts->part[n];
					const int wide = part->w + 1, tall = part->h + 1, pu = u + part->x, pv = v + part->y;
					const int px = mirror ? x0 + (int)w - part->x - wide : x0 + part->x, py = over ? y0 + (int)h - part->y - tall : y0 + part->y;

					quad_put(strand, px, py, px + wide, py + tall, mirror ? pu + wide - 1 : pu, over ? pv + tall - 1 : pv, mirror ? pu - 1 : pu + wide,
						over ? pv - 1 : pv + tall, piece->page | adds, palette, blend);
				}
				continue;
			}
			quad_add(strand, x0, y0, x0 + (int)w, y0 + (int)h, mirror ? u + (int)w - 1 : u, over ? v + (int)h - 1 : v, mirror ? u - 1 : u + (int)w,
				over ? v - 1 : v + (int)h, piece->page | adds, palette, blend);
		}
	}
	if (cut && packet_room(3u))
		area_set(strand, &list->clip[0], picture_y);
}

static void draw_erased(const struct sprite_list *list, uint32_t picture_y)
{
	struct strand *const strand = &mix.levels[2u * mix.erasing_level + 1u];

	if (!packet_room(8u))
		return;
	packet_add(strand, 1u)[0] = GP0_MASK | 2u;
	for (uint32_t i = list->count; i-- > 0u;)
	{
		const struct sprite *const sprite = &list->sprite[i];
		const uint32_t level = mix.group[group_of(sprite)].level;

		if (level == mix.erasing_level)
			draw_sprite(list, sprite, picture_y, level, false);
		else if (sprite->erases && level > mix.erasing_level)
			draw_sprite(list, sprite, picture_y, mix.erasing_level, true);
	}
	if (packet_room(2u))
		packet_add(strand, 1u)[0] = GP0_MASK;
}

/* ---- the picture ---- */

void render_memory(uint32_t *packets, uint32_t words, uint8_t *unpack, uint32_t bytes)
{
	render_packets = packets;
	packet_words = words;
	sprites_memory(unpack, bytes);
}

void render_power_on(void)
{
	memset(&palettes, 0, sizeof palettes);
	palettes.set_number[0] = palettes.set_number[1] = palettes.set_number[NO_OFFSETS] = palettes.last_number = 1;
	memset(&bitmap, 0, sizeof bitmap);
	memset(lists, 0, sizeof lists);
	memset(character_known, 0, sizeof character_known);
	memset(tile_block, 0, sizeof tile_block);
	for (uint32_t i = 0; i < 64u; i++)
		tile_place[0][i] = TILE_ABSENT;
	character_bank = 0;
	fast_bank = text_page = ~0u;
	frame_number = 1;
	shown = 0;
	sprites_power_on();
	sprites_room_take(RENDER_WIDTH, 0, 704, 512, false);
	sprites_room_take(TEXT_X, TEXT_Y, 64, 128, true);
}

static void fill(struct strand *strand, uint32_t colour, uint32_t y, uint32_t h)
{
	uint32_t *const to = packet_add(strand, 3u);

	to[0] = GP0_FILL | (colour & 31u) << 3 | (colour >> 5 & 31u) << 11 | (colour >> 10 & 31u) << 19;
	to[1] = XY(0, y);
	to[2] = XY(RENDER_WIDTH, h);
}

static void draw_backdrop(const struct layer *layer, struct strand *strand, uint32_t picture_y)
{
	const struct video_settings *const settings = &video_state.settings;
	const uint32_t bank = (uint32_t)settings->backdrop.bank << 9;
	uint32_t before = ~0u, from = 0;

	for (uint32_t y = 0; y <= RENDER_HEIGHT; y++)
	{
		const uint32_t pixel = bank + (settings->backdrop.per_line ? (settings->backdrop.first + y) & 0x1FFu : 0u);
		const uint32_t colour = y == RENDER_HEIGHT ? ~0u : lit(video_state.colour[(layer->palette_base * 16u + (pixel >> layer->shift & 0xFFF0u)
			+ (pixel & 15u)) & 0x3FFFu], palettes.offsets[layer->set]);

		if (y && colour != before && packet_room(4u))
		{
			fill(strand, before, picture_y + from, y - from);
			from = y;
		}
		before = colour;
		if (!settings->backdrop.per_line && y == 0u)
			y = RENDER_HEIGHT - 1u;
	}
}

static void draw_layer(const struct layer *layer, struct strand *strand)
{
	switch (layer->index)
	{
		case VIDEO_MIX_TEXT: draw_text(layer, strand); break;
		case VIDEO_MIX_BITMAP: draw_bitmap(layer, strand); break;
		default: draw_plane(layer, strand); break;
	}
}

/* (with the fast memory for its stack: it is most of what a sprite costs) */
static uint32_t sprites_picture_y;

static void draw_sprites(void)
{
	const struct sprite_list *const list = &lists[shown];
	const struct sprite *const end = list->sprite + list->count;
	const uint32_t picture_y = sprites_picture_y;

	for (const struct sprite *sprite = list->sprite; sprite < end; sprite++)
	{
		const uint32_t level = mix.group[group_of(sprite)].level;

		if (level != mix.erasing_level)
			draw_sprite(list, sprite, picture_y, level, false);
	}
	if (mix.erasing)
		draw_erased(list, picture_y);
}

void render_picture(int picture, bool bitmap_hidden)
{
	struct sprite_list *const list = &lists[shown];
	const struct sprite_list *const next = &lists[shown ^ 1u];
	const uint32_t picture_y = picture ? RENDER_PICTURE_Y : 0u;
	uint32_t *const start = render_packets + (picture ? packet_words : 0u);
	struct strand all;
	uint32_t *to;

	packet_at = start;
	packet_end = start + packet_words - 64u;
	made.upload_count = 0;
	made.uploads = uploads;
	frame_number++;
	strand_start(&uploads_strand);
	strand_start(&all);
	to = packet_add(&all, 7u);
	to[0] = GP0_FLUSH;
	to[1] = 0xE2000000u;
	to[2] = GP0_AREA_START | picture_y << 10;
	to[3] = GP0_AREA_END | (RENDER_WIDTH - 1u) | (picture_y + RENDER_HEIGHT - 1u) << 10;
	to[4] = GP0_OFFSET | picture_y << 11;
	to[5] = GP0_MASK;
	to[6] = 0;
	sprites_frame_start(frame_number);
	if (!video_state.settings.display_on)
		fill(&all, 0, picture_y, RENDER_HEIGHT);
	else
	{
		if (video_state.settings.screen_flip)
			render_counts.flipped_screen++;
		if (video_state.settings.wide)
			render_counts.wide++;
		palettes_start();
		find_order(bitmap_hidden);
		find_erased(list);
		find_slots();
		if (bitmap.taken)
		{
			bool drawn = false;

			for (int i = 0; i < mix.count; i++)
				drawn |= mix.layers[i].index == VIDEO_MIX_BITMAP;
			if (!drawn)
			{
				bitmap.taken = false;
				sprites_room_take(BITMAP_X, BITMAP_Y, BITMAP_WIDTH, RENDER_HEIGHT, false);
			}
		}
		/* (from the top down, for what the upper planes hide of the lower) */
		cover.any = false;
		for (int i = 0; i < mix.count; i++)
		{
			struct strand *const strand = &mix.levels[2 * i];
			struct layer *const layer = &mix.layers[i];

			cover_wanted = false;
			for (int under = i + 1; under < mix.count; under++)
				cover_wanted |= mix.layers[under].index >= VIDEO_MIX_PLANE_0 && mix.layers[under].index <= VIDEO_MIX_PLANE_3;
			if (layer->index == VIDEO_MIX_BACKDROP)
				draw_backdrop(layer, strand, picture_y);
			else if (!layer->blend_layers)
				draw_layer(layer, strand);
			else if (packet_room(6u))
			{
				packet_add(strand, 1u)[0] = GP0_MASK | 2u;
				draw_layer(layer, strand);
				packet_add(strand, 1u)[0] = GP0_MASK;
				layer->blend = GP0_BLEND;
				draw_layer(layer, strand);
			}
		}
		sprites_picture_y = picture_y;
		fast_bank = ~0u;
		fast_stack_call(draw_sprites);
		for (int i = mix.count - 1; i >= 0; i--)
		{
			strand_join(&all, &mix.levels[2 * i]);
			strand_join(&all, &mix.levels[2 * i + 1]);
		}
		/* the list that went out last is the next picture's: what it needs may go now */
		for (uint32_t i = 0; i < next->count; i++)
			sprite_frame_get(next->sprite[i].address, next->sprite[i].flags, true);
	}
	strand_join(&uploads_strand, &all);
	*uploads_strand.last |= 0xFFFFFFu;
	made.list = uploads_strand.first;
	made.words = (uint32_t)(packet_at - start);
}

const struct render_made *render_taken(void)
{
	return &made;
}
