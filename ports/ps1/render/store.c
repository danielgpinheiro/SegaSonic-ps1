/*
 *    store.c: store.h
 *
 *    license:BSD-3-Clause
 */
#include "store.h"

#include "sprites.h"

#include <string.h>

#define BLOCKS   256u
#define LOST     240u     /* as many as a file has at most; from here on: frames of the file with all of them, one in a slot */
#define LOSTS    8u
#define NOWHERE  0xFFu
#define ANYBODY  STORE_CHARACTERS
#define ASKED    90u      /* frames a block nobody asks for again is still read for */
#define HOLD     3u       /* frames a block stays that was asked for: the GPU may still take a frame from it */
#define SLOTS    128u
#define IDLE     180u     /* frames without it before a rare animation may go for a common one */
#define RARER    60u      /* frames a character's block is older for each of that character's that is more common */

struct head { uint32_t magic; uint16_t frames, blocks; uint32_t start, unused; };
struct block { uint32_t bins; uint8_t owner, cold, unused[2]; };

static struct
{
	const struct block *block;
	const uint32_t *key;            /* address << 10 | flags << 8 | block */
	const uint16_t *at;             /* in the block, / 4 */
	uint8_t *slots;
	uint32_t blocks, frames, slot_first, slot_count, start;    /* (the slots before slot_first keep what they have) */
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
	uint32_t lost_key[LOSTS], lost_wanted, lost_at;    /* address << 8 | flags */
	uint32_t lost_none, lost_since;                    /* one that was not to be had, and when */
	uint16_t lost_place[LOSTS];
	uint8_t lost_slot;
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

uint32_t store_taken(void)
{
	uint32_t taken = store.slot_first;

	for (uint32_t i = store.slot_first; i < store.slot_count; i++)
		taken += store.holds[i] != NOWHERE;
	return taken;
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
	memset(store.want + LOST, WANT_OWN, LOSTS);
	store.idle = false;
}

void store_open(const uint8_t *index, uint8_t *slots, uint32_t count, bool there)
{
	const struct head *const head = (const struct head *)index;

	store.block = (const struct block *)(head + 1);
	store.key = (const uint32_t *)(store.block + head->blocks);
	store.at = (const uint16_t *)(store.key + head->frames);
	store.blocks = head->blocks < LOST ? head->blocks : LOST;
	store.frames = head->frames;
	store.start = head->start / 2048u;
	store.slots = slots;
	store.slot_count = count < SLOTS ? count : SLOTS;
	store.slot_first = there ? store.blocks : 0;
	for (uint32_t i = 0, turns[4] = { 0 }; i < store.blocks; i++)
		store.turn[i] = store.block[i].owner >= ANYBODY ? 0 : (uint8_t)++turns[store.block[i].owner];
	store.coming_count = 0;
	store.lost_wanted = store.lost_none = 0;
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

/* its number in the lists, or as many as there are */
static uint32_t place_find(uint32_t key)
{
	uint32_t first = 0, end = store.frames;

	while (first < end)
	{
		const uint32_t middle = (first + end) / 2u, at = store.key[middle] >> 8;

		if (at == key)
			return middle;
		if (at < key)
			first = middle + 1u;
		else
			end = middle;
	}
	return store.frames;
}

int store_find(uint32_t address, uint32_t flags, const struct store_frame **frame)
{
	uint32_t place, block, slot;

	store.owner = ANYBODY;
	if (!store.open)
		return STORE_NOT;
	place = place_find(address << 2 | flags);
	if (place == store.frames && (flags & SPRITE_OPAQUE))
		place = place_find(address << 2 | (flags & ~SPRITE_OPAQUE));
	if (place == store.frames)
		return STORE_NOT;
	block = store.key[place] & 0xFFu;
	store.owner = store.block[block].owner;
	slot = store.slot_of[block];
	if (slot == NOWHERE)
	{
		store.asked[block] = store.now;
		store.idle = false;
		for (uint32_t tries = 0; store.wait && slot == NOWHERE && tries < 2u * STORE_READ; tries++)
		{
			store.wait();
			slot = store.slot_of[block];
		}
		if (slot == NOWHERE)
			return STORE_COMES;
	}
	if (slot < SLOTS)
		store.used[slot] = store.now;
	*frame = (const struct store_frame *)(store.slots + slot * STORE_BLOCK + store.at[place] * 4u);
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
	for (uint32_t i = store.slot_first; i < store.slot_count; i++)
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

const struct store_frame *store_lost(uint32_t address, uint32_t flags)
{
	const uint32_t key = address << 8 | flags;

	if (!store.open)
		return NULL;
	for (uint32_t tries = 0;; tries++)
	{
		for (uint32_t i = 0; i < LOSTS; i++)
			if (store.lost_key[i] == key && store.slot_of[LOST + i] != NOWHERE)
			{
				store.used[store.slot_of[LOST + i]] = store.now;
				return (const struct store_frame *)(store.slots + store.slot_of[LOST + i] * STORE_BLOCK + store.lost_place[i] * 4u);
			}
		if (key == store.lost_none && store.now - store.lost_since < ASKED)
			return NULL;
		if (!store.lost_wanted)
			store.lost_wanted = key;
		if (!store.wait || tries == 4u)
			return NULL;
		store.wait();
	}
}

uint32_t store_lost_key(void)
{
	return store.open ? store.lost_wanted : 0;
}

uint8_t *store_lost_slot(void)
{
	uint32_t slot, at = 0;

	/* (the number of one whose slot is another's again, or else the one drawn the longest ago) */
	for (uint32_t i = 0; i < LOSTS; i++)
	{
		if (store.slot_of[LOST + i] == NOWHERE)
		{
			at = i;
			break;
		}
		if (store.used[store.slot_of[LOST + i]] < store.used[store.slot_of[LOST + at]])
			at = i;
	}
	slot = store.slot_of[LOST + at];
	if (slot == NOWHERE)
		slot = slot_take(LOST + at, true);
	else if (store.now - store.used[slot] <= HOLD)
		slot = NOWHERE;
	if (slot == NOWHERE)
		return NULL;
	if (store.holds[slot] != NOWHERE)
		store.slot_of[store.holds[slot]] = NOWHERE;
	store.holds[slot] = (uint8_t)(LOST + at);
	store.used[slot] = store.now;
	store.lost_at = at;
	store.lost_slot = (uint8_t)slot;
	return store.slots + slot * STORE_BLOCK;
}

void store_lost_arrived(uint32_t at, bool found)
{
	if (found)
	{
		store.lost_key[store.lost_at] = store.lost_wanted;
		store.lost_place[store.lost_at] = (uint16_t)(at / 4u);
		store.slot_of[LOST + store.lost_at] = store.lost_slot;
	}
	else
	{
		store.lost_none = store.lost_wanted;
		store.lost_since = store.now;
	}
	store.lost_wanted = 0;
}

struct all_head { uint32_t magic, frames, sectors, start, first[]; };

uint32_t store_all_sector(const uint8_t *first_sector, uint32_t key)
{
	const struct all_head *const head = (const struct all_head *)first_sector;
	uint32_t at = 0;

	while (at + 1u < head->sectors && head->first[at + 1u] <= key)
		at++;
	return 1u + at;
}

uint32_t store_all_place(const uint8_t *index_sector, uint32_t key)
{
	const uint32_t *const entry = (const uint32_t *)index_sector;

	for (uint32_t i = 0; i < 256u; i++)
		if ((entry[i * 2u] << 8 | entry[i * 2u] >> 24) == key)
			return entry[i * 2u + 1u];
	return 0;
}

const struct store_frame *store_all_find(const uint8_t *file, uint32_t address, uint32_t flags)
{
	const uint32_t key = address << 8 | flags;
	uint32_t place = store_all_place(file + store_all_sector(file, key) * 2048u, key);

	if (!place && (flags & SPRITE_OPAQUE))
		place = store_all_place(file + store_all_sector(file, key & ~SPRITE_OPAQUE) * 2048u, key & ~SPRITE_OPAQUE);
	return place ? (const struct store_frame *)(file + place) : NULL;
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
