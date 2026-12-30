/*
 *    store.c: store.h
 *
 *    license:BSD-3-Clause
 */
#include "store.h"

#include "sprites.h"

#include <string.h>

#define BLOCKS   256u     /* the most a file has: 1.2 MB is 125 */
#define NOWHERE  0xFFu
#define ANYBODY  STORE_CHARACTERS
#define ASKED    90u      /* frames a block nobody asks for again is still read for */
#define HOLD     3u       /* frames a block stays that was asked for: the GPU may still take a frame from it */
#define SLOTS    128u
#define IDLE     180u     /* frames without it before a rare animation may go for a common one */
#define RARER    60u      /* frames a character's block is older for each of that character's that is more common */

struct head { uint32_t magic; uint16_t frames, blocks; uint32_t start, unused; };
struct block { uint32_t bins; uint8_t owner, cold, unused[2]; };
struct place { uint32_t key; uint16_t at, block; };

static struct
{
	const struct block *block;
	const struct place *place;
	uint8_t *slots;
	uint32_t blocks, frames, slot_count, start;
	uint32_t now, route;
	uint8_t characters, owner;
	void (*wait)(void);
	bool open, idle;                /* idle: nothing to read as things are */
	uint8_t slot_of[BLOCKS];
	uint8_t want[BLOCKS];           /* WANT_ */
	uint8_t turn[BLOCKS];           /* a character's: its place among that one's blocks, the common animations first; 0 the stage's own */
	uint32_t asked[BLOCKS];         /* the frame it was asked for and not there, 0 never */
	uint8_t holds[SLOTS];           /* a slot's block, NOWHERE none */
	uint32_t used[SLOTS];           /* the frame it was last asked for in */
	uint8_t coming[STORE_READ], coming_count;
} store;

/* How much a block is wanted, the least first. OWN: a character's who plays; below the stage's own, so that with three of them, more
   than there is room for, it is their animations not used for the longest that go */
enum { WANT_NOT, WANT_STRANGER, WANT_MAYBE_NEXT, WANT_MAYBE, WANT_OWN, WANT_LATER, WANT_NEXT, WANT_HERE };

uint32_t store_index_bytes(const uint8_t *first_sector)
{
	return ((const struct head *)first_sector)->start;
}

uint32_t store_blocks(const uint8_t *first_sector)
{
	return ((const struct head *)first_sector)->blocks;
}

static uint8_t want_of(const struct block *block)
{
	const uint32_t bins = block->bins >> store.route;    /* bit 0: here, 1: the next stretch, 2: the one after */

	if (!(bins & 7u))
		return WANT_NOT;
	/* (anybody can join at any time, and while nobody plays somebody will) */
	if (block->owner != ANYBODY)
		return !store.characters || (store.characters >> block->owner & 1u) ? (block->cold ? WANT_MAYBE : WANT_OWN) : block->cold ? WANT_NOT : WANT_STRANGER;
	if (bins & 1u)
		return block->cold ? WANT_MAYBE : WANT_HERE;
	if (block->cold)
		return WANT_MAYBE_NEXT;
	return bins & 2u ? WANT_NEXT : WANT_LATER;
}

static void want_all(void)
{
	for (uint32_t i = 0; i < store.blocks; i++)
		store.want[i] = want_of(&store.block[i]);
	store.idle = false;
}

void store_open(const uint8_t *index, uint8_t *slots, uint32_t count, bool there)
{
	const struct head *const head = (const struct head *)index;

	store.block = (const struct block *)(head + 1);
	store.place = (const struct place *)(store.block + head->blocks);
	store.blocks = head->blocks < BLOCKS ? head->blocks : BLOCKS - 1u;
	store.frames = head->frames;
	store.start = head->start / 2048u;
	store.slots = slots;
	store.slot_count = count < store.blocks ? count : store.blocks;
	if (store.slot_count > SLOTS && !there)
		store.slot_count = SLOTS;
	for (uint32_t i = 0, turns[4] = { 0 }; i < store.blocks; i++)
		store.turn[i] = store.block[i].owner >= ANYBODY ? 0 : (uint8_t)++turns[store.block[i].owner];
	store.coming_count = 0;
	store.open = true;
	memset(store.slot_of, NOWHERE, sizeof store.slot_of);
	memset(store.holds, NOWHERE, sizeof store.holds);
	memset(store.asked, 0, sizeof store.asked);
	memset(store.used, 0, sizeof store.used);
	if (there)
		for (uint32_t i = 0; i < store.blocks; i++)
			store.slot_of[i] = (uint8_t)i;
	store.idle = there;
	store.route = ~0u;
}

void store_frame(uint32_t now, uint32_t route, uint8_t characters)
{
	store.now = now;
	if (!store.open || (route == store.route && characters == store.characters))
		return;
	store.route = route;
	store.characters = characters;
	want_all();
}

/* (by address, then flags) */
static const struct place *place_find(const struct place *list, uint32_t end, uint32_t key)
{
	uint32_t first = 0;

	while (first < end)
	{
		const uint32_t middle = (first + end) / 2u, at = list[middle].key;

		if (at == key)
			return &list[middle];
		if ((at << 8 | at >> 24) < (key << 8 | key >> 24))
			first = middle + 1u;
		else
			end = middle;
	}
	return NULL;
}

static const struct place *place_of(const struct place *list, uint32_t count, uint32_t address, uint32_t flags)
{
	const struct place *found = place_find(list, count, address | flags << 24);

	if (!found && (flags & SPRITE_OPAQUE))
		found = place_find(list, count, address | (flags & ~SPRITE_OPAQUE) << 24);
	return found;
}

const struct store_frame *store_find_in(const uint8_t *file, uint32_t address, uint32_t flags)
{
	const struct head *const head = (const struct head *)file;
	const struct place *const found = place_of((const struct place *)(file + sizeof *head + head->blocks * sizeof(struct block)), head->frames, address, flags);

	return found ? (const struct store_frame *)(file + head->start + found->block * STORE_BLOCK + found->at * 4u) : NULL;
}

int store_find(uint32_t address, uint32_t flags, const struct store_frame **frame)
{
	const struct place *place;
	uint32_t slot;

	store.owner = ANYBODY;
	if (!store.open)
		return STORE_NOT;
	place = place_of(store.place, store.frames, address, flags);
	if (!place)
		return STORE_NOT;
	store.owner = store.block[place->block].owner;
	slot = store.slot_of[place->block];
	if (slot == NOWHERE)
	{
		store.asked[place->block] = store.now;
		store.idle = false;
		for (uint32_t tries = 0; store.wait && slot == NOWHERE && tries < 2u * STORE_READ; tries++)
		{
			store.wait();
			slot = store.slot_of[place->block];
		}
		if (slot == NOWHERE)
			return STORE_COMES;
	}
	if (slot < SLOTS)
		store.used[slot] = store.now;
	*frame = (const struct store_frame *)(store.slots + slot * STORE_BLOCK + place->at * 4u);
	return STORE_HERE;
}

uint32_t store_owner(void)
{
	return store.owner;
}

void store_wait(void (*read_now)(void))
{
	store.wait = read_now;
}

static bool asked(uint32_t block)
{
	return store.asked[block] && store.now - store.asked[block] < ASKED;
}

/* A slot for a block that comes: a free one, or that of the block wanted the least, unless that is as much as this one.
   One that was asked for takes any */
static bool slot_later;    /* one was only in use just now */

static uint32_t slot_take(uint32_t coming, bool is_asked)
{
	const uint32_t want = store.want[coming];
	uint32_t best = NOWHERE, least = 0;

	slot_later = false;
	for (uint32_t i = 0; i < store.slot_count; i++)
	{
		const uint32_t block = store.holds[i];
		uint32_t worth;

		if (block == NOWHERE)
			return i;
		if (store.slot_of[block] != i)
			continue;    /* (being read) */
		if (!is_asked && store.want[block] >= want
			&& (store.want[block] > want || store.turn[block] <= store.turn[coming] + 1u || store.now - store.used[i] < IDLE))
			continue;    /* (as good: but a character's rare animation goes for another's common one) */
		if (store.now - store.used[i] <= HOLD)
		{
			slot_later = true;
			continue;
		}
		/* (the least wanted; of those the one not used for the longest, a rare one before) */
		worth = (uint32_t)(WANT_HERE - store.want[block]) << 28 | ((store.now - store.used[i] + store.turn[block] * RARER) & 0xFFFFFFFu);
		if (best == NOWHERE || worth > least)
		{
			best = i;
			least = worth;
		}
	}
	return best;
}

bool store_next(struct store_read *read, uint32_t most, bool needed)
{
	uint32_t first = BLOCKS, value = 0, best = 0;

	if (!store.open || store.idle || store.coming_count)
		return false;
	most = most < STORE_READ ? most : STORE_READ;
	for (uint32_t i = 0; i < store.blocks; i++)
	{
		/* Of those wanted as much the stage's own first, then the characters' in turn: their common animations are their first blocks */
		const uint32_t worth = asked(i) ? 8u : store.want[i], rank = worth << 8 | (255u - store.turn[i]);

		if (store.slot_of[i] == NOWHERE && worth && rank > best)
		{
			first = i;
			value = worth;
			best = rank;
		}
	}
	if (first == BLOCKS)
	{
		store.idle = !needed;
		return false;
	}
	if (needed && value < WANT_OWN)
		return false;
	read->blocks = 0;
	for (uint32_t i = first; i < store.blocks && read->blocks < most; i++)
	{
		const bool is_asked = asked(i);
		uint32_t slot;

		if (store.slot_of[i] != NOWHERE || (!is_asked && store.want[i] < (value == 8u ? (uint32_t)WANT_OWN : value)))
			break;
		slot = slot_take(i, is_asked);
		if (slot == NOWHERE)
			break;
		if (store.holds[slot] != NOWHERE)
			store.slot_of[store.holds[slot]] = NOWHERE;
		store.holds[slot] = (uint8_t)i;
		store.used[slot] = store.now;
		read->to[read->blocks++] = store.slots + slot * STORE_BLOCK;
		store.coming[store.coming_count++] = (uint8_t)slot;
	}
	if (!read->blocks)
	{
		/* (full of what is wanted as much: until the route goes on or something is asked for) */
		store.idle = value != 8u && !slot_later;
		return false;
	}
	read->sector = store.start + first * STORE_SECTORS;
	return true;
}

void store_arrived(void)
{
	for (uint32_t i = 0; i < store.coming_count; i++)
	{
		const uint32_t slot = store.coming[i], block = store.holds[slot];

		store.slot_of[block] = (uint8_t)slot;
		store.asked[block] = 0;
	}
	store.coming_count = 0;
}
