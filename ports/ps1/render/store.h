/*
 *    store.h: the packed sprites in memory: which blocks of the set's file are there, and which one is read next
 *
 *    license:BSD-3-Clause
 *    A set's file (tools/ps1/pack/layout.py) is cut into blocks of a few sectors. As many as there is room for are kept, each in a
 *    slot. A block knows where on the stage's route it is wanted and whose it is: what this stretch of the route and the next one
 *    want is read ahead, and a frame asked for whose block is not there is read at once. Who reads is the caller: the machine from
 *    its disc, the host from the file with a disc's delays made up.
 */
#ifndef PS1_RENDER_STORE_H
#define PS1_RENDER_STORE_H

#include <stdbool.h>
#include <stdint.h>

#define STORE_BLOCK    10240u    /* 5 sectors */
#define STORE_SECTORS  5u
#define STORE_READ     8u        /* blocks in one read */

struct store_read
{
	uint32_t sector;                /* of the file */
	uint32_t blocks;
	uint8_t *to[STORE_READ];
};

/* What the drawing finds: 8 bytes, 'parts' words (sprites.h: sprite_part), then the pixels */
struct store_frame
{
	uint16_t size;
	uint8_t x, y, half_width, height, parts, unused;
};
static inline const uint8_t *store_pixels(const struct store_frame *frame)
{
	return (const uint8_t *)(frame + 1) + frame->parts * 4u;
}

/* 'index': the file up to its first block. 'slots' has room for 'count' blocks; with room for all of them they lie one after another
   and 'there' says they are read already (what 'count' is above them is for store_lost). The memory stays the caller's */
void store_open(const uint8_t *index, uint8_t *slots, uint32_t count, bool there);
uint32_t store_index_bytes(const uint8_t *first_sector);
uint32_t store_blocks(const uint8_t *first_sector);
uint32_t store_taken(void);    /* blocks that are in memory */

/* a frame starts: where the route is and who plays */
void store_frame(uint32_t now, uint32_t route, uint8_t characters);

enum { STORE_HERE, STORE_COMES, STORE_NOT };    /* not in the file */
/* whose the frame found last is, there or not: STORE_CHARACTERS and more nobody's */
#define STORE_CHARACTERS 3u
uint32_t store_owner(void);
int store_find(uint32_t address, uint32_t flags, const struct store_frame **frame);

/* A frame the set has not is in the file with all of them (SPR_ALL.BIN), whose index stays on the disc. Whoever reads does so in two
   steps: store_lost_key says which one is wanted (address << 8 | flags, 0: none), then its sectors go to store_lost_slot, and
   store_lost_arrived says where in them it is; or that it is not to be had, and it is not asked for again soon */
const struct store_frame *store_lost(uint32_t address, uint32_t flags);
uint32_t store_lost_key(void);
uint8_t *store_lost_slot(void);
void store_lost_arrived(uint32_t at, bool found);
/* that file: which sector of the index has the key, given the file's first sector; the frame's place in the file, given that one */
uint32_t store_all_sector(const uint8_t *first_sector, uint32_t key);
uint32_t store_all_place(const uint8_t *index_sector, uint32_t key);
/* the same in a copy that is all in memory, or NULL */
const struct store_frame *store_all_find(const uint8_t *file, uint32_t address, uint32_t flags);

/* The next blocks to read (at most 'most'), or false. They are not there before store_arrived. 'needed': only those play cannot go
   on without: asked for, or wanted here */
/* for the tests, where frames go by faster than the disc: called when a frame's block is not there, and reads it */
void store_wait(void (*read_now)(void));
bool store_next(struct store_read *read, uint32_t most, bool needed);
void store_arrived(void);

#endif
