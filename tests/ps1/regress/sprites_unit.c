/*
 *    sprites_unit.c: the sprites' cells in VRAM while tiles, characters and bitmaps come and go (REG-026): no two things in one cell
 *
 *    license:BSD-3-Clause
 */
#include "../../../ports/ps1/render/sprites.c"

#include <stdio.h>

struct render_counts render_counts;
static struct { struct store_frame head; uint8_t pixels[32768]; } given;

void store_frame(uint32_t at, uint32_t route, uint8_t characters) { (void)at, (void)route, (void)characters; }
uint32_t store_owner(void) { return STORE_CHARACTERS; }
const struct store_frame *store_lost(uint32_t address, uint32_t flags) { (void)address, (void)flags; return NULL; }
const struct store_frame *store_all_find(const uint8_t *file, uint32_t address, uint32_t flags) { (void)file, (void)address, (void)flags; return NULL; }
uint32_t render_route(void) { return 0; }
uint8_t render_characters(void) { return 7; }
uint32_t render_set(void) { return 0; }
void render_missing(bool sprite, uint32_t which) { (void)sprite, (void)which; }
void render_used(uint32_t which) { (void)which; }
bool upload_add(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h) { (void)from, (void)x, (void)y, (void)w, (void)h; return true; }

int store_find(uint32_t address, uint32_t flags, const struct store_frame **frame)
{
	(void)flags;
	given.head = (struct store_frame){ .size = PACKED_RAW, .half_width = (uint8_t)(4u + address * 7u % 56u * 2u), .height = (uint8_t)(8u + address * 13u % 120u) };
	*frame = &given.head;
	return STORE_HERE;
}

/* in each cell one thing at most, and what is free is told as free */
static const char *checked(const bool other[PAGES][256])
{
	static uint16_t owner[PAGES][256];

	memset(owner, 0, sizeof owner);
	for (uint32_t i = 0; i < FRAMES; i++)
		for (uint32_t p = 0; frames[i].key && p < frames[i].pieces; p++)
		{
			const struct sprite_piece *const piece = &frames[i].piece[p];

			for (uint32_t row = piece->slot_row; row < piece->slot_row + piece->slot_h; row++)
				for (uint32_t column = piece->slot_column; column < piece->slot_column + piece->slot_w; column++)
				{
					uint16_t *const cell = &owner[piece->slot_page][row * 16u + column];

					if (*cell)
						return "two sprites lie over one another in VRAM";
					if (other[piece->slot_page][row * 16u + column])
						return "a sprite lies over tiles in VRAM";
					*cell = (uint16_t)(i + 1u);
				}
		}
	for (uint32_t page = 0; page < PAGES; page++)
	{
		uint32_t free = 0;

		for (uint32_t cell = 0; cell < 256u; cell++)
		{
			const bool is_free = cells[page][cell / 16u] >> cell % 16u & 1u;

			free += is_free;
			if (is_free && (owner[page][cell] || other[page][cell]))
				return "a cell in use is told as free";
		}
		if (free != free_cells[page])
			return "the count of a page's free cells is wrong";
	}
	return NULL;
}

int main(void)
{
	static bool other[PAGES][256];
	uint32_t chance = 12345, loaded = 0;

	static uint8_t room[65536];

	sprites_power_on();
	sprites_memory(room, sizeof room);
	sprites_room_take(RENDER_WIDTH, 0, 704, 512, false);
	for (uint32_t step = 1; step < 6000u; step++)
	{
		const char *wrong;

		sprites_frame_start(step);
		chance = chance * 1103515245u + 12345u;
		if (step % 40u == 0)
		{
			/* a set changes: whole pages given back, that were the tiles' or the sprites', and other ones taken */
			const uint32_t page = chance >> 16 & 7u, many = 1u + (chance >> 20 & 3u);
			const bool take = chance >> 24 & 1u;

			sprites_room_take(RENDER_WIDTH + page * 64u, 256, many * 64u, 256, take);
			for (uint32_t i = 0; i < many * 256u; i++)
				other[11u + page + i / 256u][i % 256u] = take;
		}
		for (uint32_t i = 0; i < 3u; i++)
		{
			chance = chance * 1103515245u + 12345u;
			loaded += sprite_frame_get(1u + (chance >> 16) % 900u, 0, false) != NULL;
		}
		if ((wrong = checked((const bool(*)[256])other)))
			return printf("%s, after %u frames; ", wrong, (unsigned)step), 1;
	}
	if (loaded < 10000u)
		return printf("only %u sprites found a place; ", (unsigned)loaded), 1;
	return 0;
}
