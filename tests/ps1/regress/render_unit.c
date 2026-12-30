/*
 *    render_unit.c: single pieces of the PS1's renderer with made-up sprites, on the model of the GPU (regress.py: REG-018 to REG-028)
 *
 *    license:BSD-3-Clause
 *    Usage: render_unit CASE. What is wrong goes to the standard output, and it ends with 1.
 */
#include "../../../ports/ps1/render/render.c"

#include "../../../tools/ps1/render/gpu_model.h"

#include <stdio.h>
#include <stdlib.h>

#define PAGE_X    640u
#define PAGE_LINE 256u

/* ---- what sprites.c and the machine give ---- */

struct sparse_frame sparse_frames[SPARSE_FRAMES];
static struct sprite_frame frame_given;

const struct sprite_frame *sprite_frame_get(uint32_t address, uint32_t flags, bool soon)
{
	(void)address, (void)flags, (void)soon;
	return &frame_given;
}
void sprites_power_on(void) {}
void sprites_frame_start(uint32_t frame) { (void)frame; }
uint32_t sprites_cells_taken(void) { return 0; }
void sprites_memory(uint8_t *unpack, uint32_t bytes) { (void)unpack, (void)bytes; }
void sprites_room_take(uint32_t x, uint32_t y, uint32_t w, uint32_t h, bool take) { (void)x, (void)y, (void)w, (void)h, (void)take; }
void render_upload_now(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h) { gpu_upload(from, x, y, w, h); }
void render_missing(bool sprite, uint32_t which) { (void)sprite, (void)which; }

static uint32_t memory[65536];
static struct strand strand;

static void picture_start(void)
{
	uint32_t *to;

	render_packets = packet_at = memory;
	packet_end = memory + sizeof memory / sizeof memory[0] - 64u;
	memset(memory, 0, sizeof memory);
	packet_at++;    /* (link 0 is none) */
	strand_start(&uploads_strand);
	strand_start(&strand);
	to = packet_add(&strand, 7u);
	to[0] = GP0_FLUSH;
	to[1] = 0xE2000000u;
	to[2] = GP0_AREA_START;
	to[3] = GP0_AREA_END | (RENDER_WIDTH - 1u) | (RENDER_HEIGHT - 1u) << 10;
	to[4] = GP0_OFFSET;
	to[5] = GP0_MASK;
	to[6] = 0;
}

static struct gpu_cost picture_draw(void)
{
	struct gpu_cost cost;

	strand_join(&uploads_strand, &strand);
	*uploads_strand.last |= 0xFFFFFFu;
	gpu_run(render_packets, uploads_strand.first, &cost);
	return cost;
}

/* ---- the cases ---- */

/* no pixel of a scaled sprite shows what lies beside its texels: every size, both ways, at the page's edges and inside it */
static int lines(void)
{
	static const int places[] = { 1, 4, 100 };
	uint32_t before = 0;
	int bad = 0;

	for (uint32_t source = 8; source <= 240; source += source < 32 ? 4 : 24)
		for (uint32_t screen = 1; screen <= 500; screen += screen < 64 ? 1 : 7)
			for (uint32_t cut = 0; cut < 2; cut++)
				for (uint32_t place = 0; place < 4; place++)
					for (int mirror = 0; mirror < 2; mirror++)
					{
						const uint32_t at = cut ? source / 4u * 2u : 0, size = source - at;
						const int u = place < 3 ? places[place] : 256 - (int)size;
						struct side side;

						if (screen == source || u + (int)size > 256)
							continue;
						side_find(at, size, screen, source, u, mirror, &side);
						if (side.first >= side.end)
							continue;
						quad_strays(side.from, side.to, side.u_from, side.u_to, side.first, side.end, u, u + (int)size - 1);
						if (render_counts.strays != before && bad++ < 3)
							printf("%u texels from %d on %u pixels, mirrored %d: %u pixels show what lies beside; ", (unsigned)size, u, (unsigned)screen, mirror,
								(unsigned)(render_counts.strays - before));
						before = render_counts.strays;
					}
	return bad;
}

/* the same sides whatever was in memory before */
static int unset(void)
{
	int bad = 0;

	for (uint32_t source = 8; source <= 240; source += 8)
		for (uint32_t screen = 1; screen < source; screen++)
			for (int u = 1; u + (int)source <= 256; u += 16)
				for (int mirror = 0; mirror < 2; mirror++)
				{
					struct side one, other;

					memset(&one, 0x55, sizeof one);
					memset(&other, 0x2A, sizeof other);
					side_find(0, source, screen, source, u, mirror, &one);
					side_find(0, source, screen, source, u, mirror, &other);
					if (memcmp(&one, &other, sizeof one) && bad++ < 3)
						printf("%u texels from %d on %u pixels, mirrored %d, depend on what was in memory; ", (unsigned)source, u, (unsigned)screen, mirror);
				}
	return bad;
}

/* a piece at its own size shows its own texels, up to the page's last column and line, both ways */
static int edge(void)
{
	static uint16_t page[256][128], colours[256];
	int bad = 0;

	for (uint32_t i = 0; i < 256u; i++)
		colours[i] = (uint16_t)(0x8000u | i);
	for (int down = 0; down < 2; down++)
	{
		for (uint32_t v = 0; v < 256u; v++)
			for (uint32_t u = 0; u < 128u; u++)
				page[v][u] = down ? (uint16_t)(v | v << 8) : (uint16_t)(2u * u | (2u * u + 1u) << 8);
		gpu_upload(page, PAGE_X, PAGE_LINE, 128, 256);
		gpu_upload(colours, 0, 480, 256, 1);
		for (int size = 16; size <= 120; size += 26)
			for (int turned = 0; turned < 2; turned++)
			{
				const int first = 256 - size;

				memset(gpu_vram, 0, 224 * sizeof gpu_vram[0]);
				picture_start();
				if (down)
					quad_add(&strand, 10, 20, 26, 20 + size, 8, turned ? 255 : first, 24, turned ? first - 1 : 256, PAGE_AT(PAGE_X, PAGE_LINE) | PAGE_8BPP, 480u << 6, 0);
				else
					quad_add(&strand, 10, 20, 10 + size, 36, turned ? 255 : first, 8, turned ? first - 1 : 256, 24, PAGE_AT(PAGE_X, PAGE_LINE) | PAGE_8BPP, 480u << 6, 0);
				picture_draw();
				for (int i = 0; i < size; i++)
				{
					const int shown_now = (down ? gpu_vram[20 + i][12] : gpu_vram[22][10 + i]) & 0x7FFF, wanted = turned ? 255 - i : first + i;

					if (shown_now != wanted)
					{
						if (bad++ < 3)
							printf("%s %d of %d, mirrored %d, shows texel %d, not %d; ", down ? "line" : "column", i, size, turned, shown_now, wanted);
						break;
					}
				}
			}
	}
	return bad;
}

/* a sprite of one piece of 'size' texels, its frame's and its own */
static struct sprite sprite_made(uint32_t size, int x, int y, uint32_t w, uint32_t h, uint16_t colour)
{
	frame_given = (struct sprite_frame){ .key = 1, .pieces = 1, .w = (uint16_t)size, .h = (uint16_t)size };
	frame_given.piece[0] = (struct sprite_piece){ .page = PAGE_AT(PAGE_X, PAGE_LINE), .u = 4, .v = 1, .w = (uint8_t)(size - 1u), .h = (uint8_t)(size - 1u) };
	return (struct sprite){ .address = 1, .x = (int16_t)x, .y = (int16_t)y, .w = (uint16_t)w, .h = (uint16_t)h, .source_w = (uint16_t)size, .source_h = (uint16_t)size, .colour = colour };
}

/* two groups of sprites with a layer between them: group 1's are under it */
static void levels_start(void)
{
	memset(&mix, 0, sizeof mix);
	mix.count = 2;
	mix.group_shift = 14;
	mix.group_mask = 1;
	mix.sprite_bits = 0x3FFF;
	mix.group[0].level = 0;
	mix.group[1].level = 1;
	mix.group[1].palette_base = 1;
	mix.erasing_level = ~0u;
	for (int level = 0; level < 2 * mix.count; level++)
		strand_start(&mix.levels[level]);
}

/* a sprite whose window is off the screen sends nothing */
static int window(void)
{
	static struct sprite_list list;
	uint32_t *before;

	list.count = list.clips = 1;
	list.clip[0] = (struct region){ 330, 10, 320, 60 };
	picture_start();
	palettes_start();
	levels_start();
	list.sprite[0] = sprite_made(32, 300, 20, 32, 32, 0);
	before = packet_at;
	draw_sprite(&list, &list.sprite[0], 0, 0, false);
	if (packet_at != before)
		printf("%u words sent for a sprite whose window is 10 pixels right of the screen; ", (unsigned)(packet_at - before));
	return packet_at != before;
}

/* the GPU drops what is longer than 1023 x 511 */
static int large(void)
{
	int bad = 0;

	/* (the list's sizes have 10 bits) */
	for (uint32_t screen = 340; screen <= 1023; screen += screen + 61 > 1023 && screen < 1023 ? 1023 - screen : 61)
	{
		const struct region clip = { 0, 0, RENDER_WIDTH, RENDER_HEIGHT };
		const struct sprite sprite = sprite_made(32, -(int)screen / 2 + 160, -(int)screen / 2 + 112, screen, screen, 0);
		struct gpu_cost cost;

		picture_start();
		memset(gpu_vram, 0, 224 * sizeof gpu_vram[0]);
		for (uint32_t v = 0; v < 256u; v++)
			memset(&gpu_vram[PAGE_LINE + v][PAGE_X], 0x11, 128);
		gpu_vram[480][1] = 0x801F;
		sprite_scaled(&strand, &sprite, &clip, 0, 0, 0, 32, 32, 4, 1, PAGE_AT(PAGE_X, PAGE_LINE), 480u << 6, 0);
		cost = picture_draw();
		for (uint32_t i = 0; i < 4u && !bad; i++)
			if (cost.wrong || (gpu_vram[i & 1u ? 223 : 0][i & 2u ? 319 : 0] & 0x7FFF) != 0x1F)
			{
				bad = 1;
				printf("a sprite of %u x %u pixels over the whole screen: %u commands the GPU drops, a corner is empty; ", (unsigned)screen, (unsigned)screen, (unsigned)cost.wrong);
			}
	}
	return bad;
}

/* a later sprite of a lower priority leaves nothing of an earlier one of a higher where both are; and again in the next picture */
static int erased(void)
{
	static struct sprite_list list;
	int bad = 0;

	list.count = 2;
	list.clips = 1;
	list.clip[0] = (struct region){ 0, 0, RENDER_WIDTH, RENDER_HEIGHT };
	list.sprite[0] = sprite_made(32, 100, 100, 32, 32, 0);
	list.sprite[1] = sprite_made(32, 116, 100, 32, 32, 0x4000);
	for (uint32_t v = 0; v < 256u; v++)
		memset(&gpu_vram[PAGE_LINE + v][PAGE_X], 0x11, 128);
	for (int time = 0; time < 3; time++)
	{
		render_power_on();
		picture_start();
		fill(&strand, 0, 0, RENDER_HEIGHT);
		palettes_start();
		levels_start();
		video_state.colour[1] = 0x001F;
		video_state.colour[17] = 0x03E0;
		find_erased(&list);
		palettes.slots = 0;
		mix.group[0].slot = (uint8_t)slot_for(2, mix.erasing && mix.group[0].level != mix.erasing_level, false);
		mix.group[1].slot = (uint8_t)slot_for(2, mix.erasing && mix.group[1].level != mix.erasing_level, false);
		for (uint32_t i = 0; i < 2u; i++)
			if (mix.group[group_of(&list.sprite[i])].level != mix.erasing_level)
				draw_sprite(&list, &list.sprite[i], 0, mix.group[group_of(&list.sprite[i])].level, false);
		if (mix.erasing)
			draw_erased(&list, 0);
		for (int i = mix.count - 1; i >= 0; i--)
		{
			strand_join(&strand, &mix.levels[2 * i]);
			strand_join(&strand, &mix.levels[2 * i + 1]);
		}
		/* (and what comes over them: nothing keeps it out) */
		uint32_t *const over = packet_add(&strand, 5u);

		gpu_vram[511][RENDER_WIDTH + 1] = 0x7C00;    /* (its palette) */
		over[0] = GP0_PAGE | PAGE_KEEP | PAGE_AT(PAGE_X, PAGE_LINE);
		over[1] = GP0_RECT;
		over[2] = XY(96, 126);
		over[3] = (511u << 6 | RENDER_WIDTH / 16u) << 16;
		over[4] = XY(60, 4);
		picture_draw();
		for (int x = 96; x < 156; x++)
			if ((gpu_vram[127][x] & 0x7FFF) != 0x7C00 && !bad++)
				printf("picture %d: what is drawn over them later does not show at %d, 127: %04X; ", time, x, gpu_vram[127][x] & 0x7FFFu);
		if ((gpu_vram[110][105] & 0x7FFF) != 0x001F || (gpu_vram[110][120] & 0x7FFF) != 0x03E0 || (gpu_vram[110][140] & 0x7FFF) != 0x03E0)
		{
			bad = 1;
			printf("picture %d: %04X, %04X, %04X, not the first sprite, then the second twice; ", time, gpu_vram[110][105] & 0x7FFFu, gpu_vram[110][120] & 0x7FFFu, gpu_vram[110][140] & 0x7FFFu);
		}
	}
	return bad;
}

int main(int count, char **names)
{
	static const struct { const char *name; int (*run)(void); } cases[] = { { "lines", lines }, { "unset", unset }, { "edge", edge }, { "window", window }, { "large", large }, { "erased", erased } };

	for (uint32_t i = 0; count == 2 && i < sizeof cases / sizeof cases[0]; i++)
		if (strcmp(cases[i].name, names[1]) == 0)
			return cases[i].run() != 0;
	if (count == 2 && strcmp(names[1], "needs") == 0)
	{
		for (uint32_t set = 0; set <= RENDER_SCENES; set++)
		{
			uint32_t words, unpack;

			render_memory_needs(set, &words, &unpack);
			printf("%u %u %u\n", (unsigned)set, (unsigned)words, (unsigned)unpack);
		}
		return 0;
	}
	return 2;
}
