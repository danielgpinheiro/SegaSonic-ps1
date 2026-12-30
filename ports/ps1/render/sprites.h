/*
 *    sprites.h: the sprites' frames: packed in memory, unpacked into VRAM when they are drawn
 *
 *    license:BSD-3-Clause
 */
#ifndef PS1_RENDER_SPRITES_H
#define PS1_RENDER_SPRITES_H

#include "packets.h"

#define SPRITE_BITS8    1u
#define SPRITE_OPAQUE   2u
#define SPRITE_PIECES   4u
#define PIECE_HALVES    60     /* halfwords of VRAM: a frame wider than this, or taller than 240 lines, is kept in pieces */
#define PIECE_HEIGHT    240

struct sprite_piece
{
	uint16_t page;            /* PAGE_AT with its depth */
	uint8_t u, v;
	uint8_t x, y;             /* its corner in the frame, in units of 8 pixels */
	uint8_t w, h;             /* pixels, one less */
	uint8_t slot_page, slot_column, slot_row, slot_w, slot_h;    /* the slot, in cells */
};

struct sprite_frame
{
	uint32_t key;             /* address | flags << 24; 0 at a free one */
	uint32_t used;            /* the last frame it was drawn in */
	uint16_t next;            /* in its chain */
	uint16_t newer, older;
	uint8_t pieces, owner;    /* the character it is of, or STORE_CHARACTERS */
	uint8_t sparse;           /* its number in sparse_frames and one more, or 0: drawn whole */
	uint8_t x, y;             /* where what is kept is in the whole frame */
	uint16_t w, h;
	struct sprite_piece piece[SPRITE_PIECES];
};

/* a large frame with much of it empty is drawn by parts that hold all there is in it (tools/ps1/pack/sprites.py finds them): the
   first corner and the size less one, in pixels */
struct sprite_part
{
	uint8_t x, y, w, h;
};
#define SPARSE_PARTS    56u
#define SPARSE_FRAMES   16u    /* so many at once; with more, some are drawn whole */
struct sparse_frame
{
	uint32_t count;
	struct sprite_part part[SPARSE_PARTS];
};
extern struct sparse_frame sparse_frames[SPARSE_FRAMES];

void sprites_power_on(void);
void sprites_frame_start(uint32_t frame);
/* The frame of a sprite in VRAM, brought there when it is not ('soon': for the next picture). NULL: not now */
const struct sprite_frame *sprite_frame_get(uint32_t address, uint32_t flags, bool soon);
/* cells that have something, the tiles', the characters' and the bitmap's too: of 128 bytes each */
uint32_t sprites_cells_taken(void);
/* the cells of 16 x 16 pixels (4 halfwords x 16 lines) of a rectangle of VRAM for something else, or back */
void sprites_memory(uint8_t *unpack, uint32_t bytes);
void sprites_room_take(uint32_t x, uint32_t y, uint32_t w, uint32_t h, bool take);
/* render.c: a rectangle for before this frame's list */
bool upload_add(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h);

#endif
