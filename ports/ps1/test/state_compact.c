/*
 *    state_compact.c: state_compact.h
 *
 *    license:BSD-3-Clause
 */
#include "state_compact.h"

#include "game.h"

#include <stddef.h>

#define COUNT_AS(type, member) (sizeof(member) / sizeof(type))

enum { COMPACT_END, COMPACT_VALUE, COMPACT_POINTER, COMPACT_FUNCTION, COMPACT_STRUCT };

typedef struct compact_member compact_member;
struct compact_member
{
	uint32_t offset;
	uint32_t count;
	uint16_t each;
	uint16_t kind;
	const compact_member *inside;
};

#include "state_compact_table.inc"

#define STEP(hash, value) (((hash) ^ (value)) * 0x01000193u)

static uint32_t pointer_number(uintptr_t pointer)
{
	const uintptr_t at = pointer - (uintptr_t)game->objects;

	if (pointer == 0u)
		return 0u;
	return at < sizeof game->objects ? (uint32_t)(at / sizeof game->objects[0]) + 2u : 1u;
}

#ifdef SIM_HASHES    /* (the simulator's programs: the simulator does it, as below) */
#include "sim.h"

static uint32_t hash_members(uint32_t hash, const compact_member *row, const uint8_t *record)
{
	const uint32_t asked[] = { hash, (uint32_t)row, (uint32_t)record, (uint32_t)game->objects,
		sizeof game->objects / sizeof game->objects[0], sizeof game->objects[0] };

	__asm__ volatile ("" : : "r" (asked) : "memory");
	return sim_call((uint32_t)asked, 0, 0, SIM_HASH);
}
#else
static uint32_t hash_members(uint32_t hash, const compact_member *row, const uint8_t *record)
{
	for (; row->count; row++)
	{
		const uint8_t *at = record + row->offset;
		uint32_t left = row->count;

		switch (row->kind)
		{
		case COMPACT_VALUE:
			if (row->each == 1u)
				for (; left; left--, at++)
					hash = STEP(hash, *at);
			else if (row->each == 2u)
				for (; left; left--, at += 2)
					hash = STEP(hash, *(const uint16_t *)at);
			else
				for (; left; left--, at += 4)
					hash = STEP(hash, *(const uint32_t *)at);
			break;
		case COMPACT_POINTER:
			for (; left; left--, at += sizeof(void *))
				hash = STEP(hash, pointer_number(*(const uintptr_t *)at));
			break;
		case COMPACT_FUNCTION:
			for (; left; left--, at += sizeof(void *))
				hash = STEP(hash, *(const uintptr_t *)at != 0u);
			break;
		default:
			for (; left; left--, at += row->each)
				hash = hash_members(hash, row->inside, at);
			break;
		}
	}
	return hash;
}
#endif

uint32_t state_compact_hash(uint32_t parts[COMPACT_PARTS])
{
	const compact_member *row;

	for (int part = 0; part < COMPACT_PARTS; part++)
		parts[part] = 0x811C9DC5u;
	for (row = compact_game; row->count; row++)
	{
		const compact_member one[2] = { *row, { 0, 0, 0, 0, 0 } };
		const int part = row->inside == compact_object ? COMPACT_OBJECTS : row->inside == compact_player ? COMPACT_PLAYERS : COMPACT_REST;

		parts[part] = hash_members(parts[part], one, (const uint8_t *)game);
	}
	return STEP(STEP(parts[COMPACT_OBJECTS], parts[COMPACT_PLAYERS]), parts[COMPACT_REST]);
}
