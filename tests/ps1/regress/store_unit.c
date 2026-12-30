/*
 *    store_unit.c: which blocks of sprites the renderer asks the disc for, and which it lets go (REG-036, REG-037)
 *
 *    license:BSD-3-Clause
 *    Usage: store_unit CASE. What is wrong goes to the standard output, and it ends with 1.
 */
#include "../../../ports/ps1/render/store.c"

#include <stdio.h>
#include <stdlib.h>

#define SLOTS_MADE 4u

static uint8_t slots[SLOTS_MADE * STORE_BLOCK];
static struct { struct head head; struct block block[8]; uint32_t key[8]; uint16_t at[8]; } file;

/* blocks of a frame each, frame N in block N at address 16 * (N + 1) */
static void file_make(uint32_t blocks)
{
	file.head = (struct head){ 0, (uint16_t)blocks, (uint16_t)blocks, 2048, 0 };
	for (uint32_t i = 0; i < blocks; i++)
		file.key[i] = 16u * (i + 1u) << 10 | i;
	/* (the lists lie one after another: as many blocks as there are) */
	memmove((uint8_t *)&file.block[blocks], file.key, sizeof file.key);
	memset((uint8_t *)&file.block[blocks] + 4u * blocks, 0, 2u * blocks);
}

static uint32_t asks(uint32_t frame)
{
	const struct store_frame *found;

	return (uint32_t)store_find(16u * (frame + 1u), 0, &found);
}

/* a character with six animations and room for four: when a rare one is asked for, the most common one stays */
static int common(void)
{
	struct store_read read;
	uint32_t now = 1;

	for (uint32_t i = 0; i < 6u; i++)
		file.block[i] = (struct block){ 1u, 0, 0, { 0, 0 } };
	file_make(6);
	store_open((const uint8_t *)&file, slots, SLOTS_MADE, false);
	store_frame(now, 0, 1);
	while (store_next(&read, 1, false) && now < 50u)
	{
		store_arrived();
		store_frame(++now, 0, 1);
	}
	for (uint32_t i = 0; i < SLOTS_MADE; i++)
		if (asks(i) != STORE_HERE)
			return printf("the character's animation %u of 6, the most common first, was not read; ", (unsigned)i + 1u), 1;
	now += 10;
	store_frame(now, 0, 1);
	if (asks(5) == STORE_HERE)
		return printf("the sixth was there from the start; "), 1;
	if (!store_next(&read, 1, false))
		return printf("nothing goes for one that was asked for; "), 1;
	store_arrived();
	if (asks(5) != STORE_HERE)
		return printf("the one asked for did not come; "), 1;
	if (asks(0) != STORE_HERE)
		return printf("the most common animation went for a rare one; "), 1;
	return 0;
}

static uint8_t wanted(uint32_t route, uint8_t characters, uint32_t bins, uint8_t owner)
{
	file.block[0] = (struct block){ bins, owner, 0, { 0, 0 } };
	file_make(1);
	store_open((const uint8_t *)&file, slots, SLOTS_MADE, false);
	store_frame(1, route, characters);
	return store.want[0];
}

/* read before it is asked for: every character's while nobody plays yet, and what the next two stretches of the route show */
static int ahead(void)
{
	int bad = 0;

	for (uint8_t owner = 0; owner < 3u; owner++)
		if (wanted(0, 0, 1u, owner) != WANT_OWN)
			bad = 1, printf("while nobody plays, character %u's are not wanted as a player's own; ", (unsigned)owner);
	if (wanted(0, 1, 1u, 1) == WANT_NOT)
		bad = 1, printf("a character who may join is not read; ");
	if (wanted(3, 1, 1u << 4, ANYBODY) != WANT_NEXT)
		bad = 1, printf("the next stretch of the route is not read; ");
	if (wanted(3, 1, 1u << 5, ANYBODY) != WANT_LATER)
		bad = 1, printf("the stretch after the next is not read; ");
	if (wanted(3, 1, 1u, ANYBODY) != WANT_NOT)
		bad = 1, printf("a stretch that is over is read; ");
	return bad;
}

int main(int count, char **names)
{
	if (count == 2 && strcmp(names[1], "common") == 0)
		return common();
	if (count == 2 && strcmp(names[1], "ahead") == 0)
		return ahead();
	return 2;
}
