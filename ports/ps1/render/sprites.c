/*
 *    sprites.c: sprites.h
 *
 *    license:BSD-3-Clause
 *    VRAM right of the pictures is 22 texture pages of 64 halfwords x 256 lines; what tiles, characters and the bitmap do not take
 *    of them is the sprites'. A page is 16 x 16 cells; a piece of a frame takes a rectangle of cells inside one page. When there
 *    is no such rectangle, the frames drawn the longest ago go, one by one, until there is.
 */
#include "sprites.h"

#include "fast.h"
#include "store.h"

#include "../common/lz4_block.h"

#include <string.h>

#define FRAMES       384u
#define CHAINS       256u
#define PAGES        22u
#define NONE         0xFFFFu
#define PACKED_RAW   0x8000u

#ifdef __mips__
void *fast_stack_left;
#endif

static struct sprite_frame frames[FRAMES];
static uint16_t chain[CHAINS], newest, oldest, free_frame;
static uint16_t cells[PAGES][16];    /* by page and row: the cells that are free, a bit a column */
static uint16_t free_cells[PAGES];    /* how many they are */
static struct { uint8_t w, h; } full[PAGES];    /* a piece of this size had no room in the page, and nothing was freed there since; w 0: none */
static uint16_t taken[PAGES][16];    /* and those that are not the sprites' */
static uint32_t now, unpacked, put_off;    /* put_off: what this picture left for the next one */
static uint32_t last_index[STORE_CHARACTERS], last_key[STORE_CHARACTERS];    /* a character's frame drawn last */
static const uint8_t *file_all;
static uint8_t *unpack_room;
static uint32_t unpack_bytes;
struct sparse_frame sparse_frames[SPARSE_FRAMES];
static uint16_t sparse_of[SPARSE_FRAMES];    /* the frame each was made for (it may be another's since) */
static uint32_t sparse_next;

static uint32_t chain_of(uint32_t key)
{
	return (key ^ key >> 7 ^ key >> 15) & (CHAINS - 1u);
}

static void cells_mark(uint32_t page, uint32_t column, uint32_t row, uint32_t w, uint32_t h, bool give_back)
{
	const uint16_t bits = (uint16_t)(((1u << w) - 1u) << column);

	if (give_back)
		full[page].w = 0;
	free_cells[page] = (uint16_t)(give_back ? free_cells[page] + w * h : free_cells[page] - w * h);
	for (; h--; row++)
		cells[page][row] = (uint16_t)(give_back ? cells[page][row] | bits : cells[page][row] & ~bits);
}

static void unlink_age(uint32_t index)
{
	const struct sprite_frame *frame = &frames[index];

	if (frame->newer != NONE)
		frames[frame->newer].older = frame->older;
	else
		newest = frame->older;
	if (frame->older != NONE)
		frames[frame->older].newer = frame->newer;
	else
		oldest = frame->newer;
}

static void link_newest(uint32_t index)
{
	frames[index].newer = NONE;
	frames[index].older = newest;
	if (newest != NONE)
		frames[newest].newer = (uint16_t)index;
	else
		oldest = (uint16_t)index;
	newest = (uint16_t)index;
}

static void frame_free(uint32_t index)
{
	struct sprite_frame *frame = &frames[index];
	uint16_t *at = &chain[chain_of(frame->key)];

	while (*at != index)
		at = &frames[*at].next;
	*at = frame->next;
	unlink_age(index);
	for (uint32_t i = 0; i < frame->pieces; i++)
		cells_mark(frame->piece[i].slot_page, frame->piece[i].slot_column, frame->piece[i].slot_row, frame->piece[i].slot_w,
			frame->piece[i].slot_h, true);
	frame->key = 0;
	frame->next = free_frame;
	free_frame = (uint16_t)index;
}

void sprites_power_on(void)
{
	memset(cells, 0, sizeof cells);
	memset(full, 0, sizeof full);
	memset(free_cells, 0, sizeof free_cells);
	memset(taken, 0xFF, sizeof taken);
	for (uint32_t i = 0; i < CHAINS; i++)
		chain[i] = NONE;
	for (uint32_t i = 0; i < FRAMES; i++)
	{
		frames[i].key = 0;
		frames[i].next = (uint16_t)(i + 1u < FRAMES ? i + 1u : NONE);
	}
	free_frame = 0;
	newest = oldest = NONE;
	now = 0;
}

void sprites_frame_start(uint32_t frame)
{
	now = frame;
	unpacked = 0;
	put_off = 0;
	store_frame(frame, render_route(), render_characters());
}

uint32_t sprites_cells_taken(void)
{
	uint32_t taken = 0;

	for (uint32_t page = 0; page < PAGES; page++)
		taken += 256u - free_cells[page];
	return taken;
}

void sprites_memory(uint8_t *unpack, uint32_t bytes)
{
	unpack_room = unpack;
	unpack_bytes = bytes;
}

void render_sprites_all(const uint8_t *given)
{
	file_all = given;
}

/* (seldom, and so rather small than quick) */
__attribute__((cold)) void sprites_room_take(uint32_t x, uint32_t y, uint32_t w, uint32_t h, bool take)
{
	const uint32_t first = (x - RENDER_WIDTH) / 4u, end = (x + w - RENDER_WIDTH + 3u) / 4u, top = y / 16u, bottom = (y + h + 15u) / 16u;

	/* the frames with a piece there go first. (Looked for by the cell, a bitmap's room took more than a field) */
	for (uint32_t i = 0; take && i < FRAMES; i++)
		for (uint32_t p = 0; frames[i].key && p < frames[i].pieces; p++)
		{
			const struct sprite_piece *const piece = &frames[i].piece[p];
			const uint32_t column = piece->slot_page % 11u * 16u + piece->slot_column, row = piece->slot_page / 11u * 16u + piece->slot_row;

			if (column < end && column + piece->slot_w > first && row < bottom && row + piece->slot_h > top)
			{
				frame_free(i);
				break;
			}
		}
	for (uint32_t row = top; row < bottom; row++)
		for (uint32_t column = first; column < end; column++)
		{
			const uint32_t page = column / 16u + (row / 16u) * 11u;
			const uint16_t bit = (uint16_t)(1u << (column & 15u));

			if (!take)
			{
				/* (it may have been the sprites' all the time) */
				if (taken[page][row & 15u] & ~cells[page][row & 15u] & bit)
					free_cells[page]++;
				cells[page][row & 15u] |= taken[page][row & 15u] & bit;
				full[page].w = 0;
				taken[page][row & 15u] &= (uint16_t)~bit;
				continue;
			}
			if (taken[page][row & 15u] & bit)
				continue;
			taken[page][row & 15u] |= bit;
			if (cells[page][row & 15u] & bit)
				free_cells[page]--;
			cells[page][row & 15u] &= (uint16_t)~bit;
		}
}

/* A free rectangle for w halfwords x h lines in a page. In a page's first column and first row the piece starts a halfword and a
   line in: a mirrored piece's last texel but one has to be in the page */
static bool slot_find(uint32_t page, uint32_t w, uint32_t h, struct sprite_piece *piece)
{
	const uint16_t *const rows = cells[page];
	const uint32_t columns = (w + 3u) / 4u, lines = (h + 15u) / 16u;
	const uint32_t columns_first = (w + 4u) / 4u, lines_first = (h + 16u) / 16u;

	if (free_cells[page] < columns * lines || columns_first > 16u || lines_first > 16u || (full[page].w && w >= full[page].w && h >= full[page].h))
		return false;
	for (uint32_t row = 0; row + lines <= 16u; row++)
	{
		const uint32_t deep = row ? lines : lines_first;
		uint32_t free = rows[row], runs;

		if (row + deep > 16u)
			break;
		for (uint32_t i = 1; i < deep && free; i++)
			free &= rows[row + i];
		if (!free)
			continue;
		runs = free;
		for (uint32_t i = 1; i < columns; i++)
			runs &= free >> i;
		if ((runs & 1u) && columns_first != columns && !(free >> columns & 1u))
			runs &= ~1u;
		if (!runs)
			continue;
		piece->slot_page = (uint8_t)page;
		piece->slot_row = (uint8_t)row;
		piece->slot_h = (uint8_t)deep;
		for (piece->slot_column = 0; !(runs & 1u); runs >>= 1)
			piece->slot_column++;
		piece->slot_w = (uint8_t)(piece->slot_column ? columns : columns_first);
		cells_mark(page, piece->slot_column, row, piece->slot_w, deep, false);
		return true;
	}
	if (!full[page].w || w * h < (uint32_t)full[page].w * full[page].h)
	{
		full[page].w = (uint8_t)w;
		full[page].h = (uint8_t)h;
	}
	return false;
}

static bool slot_make(uint32_t w, uint32_t h, struct sprite_piece *piece)
{
	for (uint32_t page = 0; page < PAGES; page++)
		if (slot_find(page, w, h, piece))
			return true;
	while (oldest != NONE && frames[oldest].used < now)
	{
		const struct sprite_frame gone = frames[oldest];

		frame_free(oldest);
		render_counts.evicted++;
		for (uint32_t i = 0; i < gone.pieces; i++)
			if ((i == 0 || gone.piece[i].slot_page != gone.piece[i - 1u].slot_page) && slot_find(gone.piece[i].slot_page, w, h, piece))
				return true;
	}
	render_counts.cache_full++;
	return false;
}

/* the parts of a frame that is drawn by them, from the file, as the file's block may go before the frame */
static void sparse_keep(uint32_t index, const struct store_frame *from)
{
	const uint32_t number = sparse_next;

	if (!from->parts)
		return;
	if (sparse_of[number] < FRAMES && frames[sparse_of[number]].sparse == number + 1u)
		frames[sparse_of[number]].sparse = 0;
	sparse_frames[number].count = from->parts;
	memcpy(sparse_frames[number].part, from + 1, from->parts * sizeof(struct sprite_part));
	sparse_of[number] = (uint16_t)index;
	frames[index].sparse = (uint8_t)(number + 1u);
	sparse_next = (number + 1u) % SPARSE_FRAMES;
}

/* What a picture unpacks ahead for the next one ends here: the rest waits for that one, which has it to draw. Some large new frames at
   once (16 KB each) are so in two fields, neither longer than a field. But not more than PUT_OFF_BYTES: that one has new ones of its own,
   and no more room to unpack in than this. The escape's (stage 11) fill it alone */
#define SOON_BYTES     12288u
#define PUT_OFF_BYTES  20480u

static const struct sprite_frame *frame_load(uint32_t address, uint32_t flags, bool soon)
{
	const uint32_t bits8 = flags & SPRITE_BITS8, piece_width = bits8 ? PIECE_HALVES * 2u : PIECE_HALVES * 4u;
	const struct store_frame *from = NULL;
	const uint8_t *pixels;
	uint32_t w, h, stride, index, size;
	struct sprite_frame *frame;
	const int where = store_find(address, flags, &from);

	if (where == STORE_COMES)
		return NULL;
	if (where == STORE_NOT)
	{
		render_counts.sprites_missing++;
		render_missing(true, address | flags << 24);
		if (!(from = file_all ? store_all_find(file_all, address, flags) : store_lost(address, flags)))
			return NULL;
	}
	w = from->half_width * 2u;
	h = from->height;
	stride = bits8 ? w : w / 2u;
	size = (stride * h + 3u) & ~3u;
	if (unpacked + size > unpack_bytes)
		return NULL;
	if (soon && unpacked >= SOON_BYTES && put_off + size <= PUT_OFF_BYTES && render_set() != 17u)
	{
		put_off += size;
		return NULL;
	}
	if (free_frame == NONE)
	{
		if (frames[oldest].used >= now)
		{
			render_counts.cache_full++;
			return NULL;
		}
		frame_free(oldest);
	}
	index = free_frame;
	frame = &frames[index];
	free_frame = frame->next;
	frame->key = address | flags << 24;
	frame->used = now;
	frame->pieces = 0;
	frame->owner = (uint8_t)store_owner();
	frame->x = from->x;
	frame->y = from->y;
	frame->w = (uint16_t)w;
	frame->h = (uint16_t)h;
	frame->next = chain[chain_of(frame->key)];
	chain[chain_of(frame->key)] = (uint16_t)index;
	link_newest(index);
	frame->sparse = 0;
	if (!w)
		return frame;

	sparse_keep(index, from);
	pixels = store_pixels(from);
	if (!(from->size & PACKED_RAW))
	{
		uint8_t *const to = unpack_room + unpacked;

		render_counts.bytes_unpacked += lz4_block_unpack(pixels, from->size, to);
		pixels = to;
		unpacked += size;
	}
	render_counts.sprites_loaded++;
	for (uint32_t y = 0; y < h; y += PIECE_HEIGHT)
		for (uint32_t x = 0; x < w; x += piece_width)
		{
			struct sprite_piece *const piece = &frame->piece[frame->pieces];
			const uint32_t wide = w - x < piece_width ? w - x : piece_width, tall = h - y < PIECE_HEIGHT ? h - y : PIECE_HEIGHT;
			const uint32_t halves = bits8 ? wide / 2u : wide / 4u;
			uint32_t left, top, page_x, page_y;

			if (!slot_make(halves, tall, piece))
			{
				frame_free(index);
				return NULL;
			}
			page_x = RENDER_WIDTH + piece->slot_page % 11u * 64u;
			page_y = piece->slot_page / 11u * 256u;
			left = piece->slot_column ? piece->slot_column * 4u : 1u;
			top = piece->slot_row ? piece->slot_row * 16u : 1u;
			piece->page = (uint16_t)(PAGE_AT(page_x, page_y) | (bits8 ? PAGE_8BPP : 0u));
			piece->u = (uint8_t)(bits8 ? left * 2u : left * 4u);
			piece->v = (uint8_t)top;
			piece->x = (uint8_t)(x / 8u);
			piece->y = (uint8_t)(y / 8u);
			piece->w = (uint8_t)(wide - 1u);
			piece->h = (uint8_t)(tall - 1u);
			frame->pieces++;
			if (!upload_add(pixels, page_x + left, page_y + top, halves, tall))
			{
				frame_free(index);
				return NULL;
			}
			pixels += halves * 2u * tall;    /* (the pieces lie one after the other: sprites.py) */
		}
	return frame;
}

static const struct sprite_frame *used(uint32_t index)
{
	if (newest != index)
	{
		unlink_age(index);
		link_newest(index);
	}
	frames[index].used = now;
	return &frames[index];
}

static const struct sprite_frame *shown(uint32_t index)
{
	const uint32_t owner = frames[index].owner;

	if (owner < STORE_CHARACTERS)
	{
		last_index[owner] = index;
		last_key[owner] = frames[index].key;
	}
	return used(index);
}

/* (rare, and it may go to the disc: not on the fast stack) */
static struct { uint32_t address, flags; bool soon; const struct sprite_frame *made; } wanted;

static void load_wanted(void)
{
	wanted.made = frame_load(wanted.address, wanted.flags, wanted.soon);
}

static __attribute__((noinline)) const struct sprite_frame *frame_missing(uint32_t address, uint32_t flags, bool soon)
{
	wanted.address = address;
	wanted.flags = flags;
	wanted.soon = soon;
	fast_stack_leave(load_wanted);
	if (!wanted.made && !soon)
	{
		const uint32_t owner = store_owner();

		/* A character is never gone while its frame is read: the one before stays for so long */
		render_counts.sprites_late++;
		if (owner < STORE_CHARACTERS && last_key[owner] && frames[last_index[owner]].key == last_key[owner] && !((last_key[owner] >> 24 ^ flags) & SPRITE_BITS8))
			return shown(last_index[owner]);
	}
	return wanted.made && !soon ? shown((uint32_t)(wanted.made - frames)) : wanted.made;
}

const struct sprite_frame *sprite_frame_get(uint32_t address, uint32_t flags, bool soon)
{
	const uint32_t key = address | flags << 24;

#ifdef RENDER_HOST
	render_used(key);
#endif
	for (uint32_t index = chain[chain_of(key)]; index != NONE; index = frames[index].next)
		if (frames[index].key == key)
		{
			return soon ? used(index) : shown(index);
		}
	return frame_missing(address, flags, soon);
}
