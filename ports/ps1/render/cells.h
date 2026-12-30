/*
 *    cells.h: the cells of a plane's row into rectangles: render.c's innermost loop
 *
 *    license:BSD-3-Clause
 *    cells.S on the PS1 (every value in a register), cells.c elsewhere; both do the same.
 */
#ifndef PS1_RENDER_CELLS_H
#define PS1_RENDER_CELLS_H

#define CELL_AT        0     /* struct cell_run's, for cells.S */
#define CELL_END       4
#define CELL_COLOURS   8
#define CELL_SHIFT     12
#define CELL_MASK      16
#define CELL_TO        20
#define CELL_HEAD      24
#define CELL_ROOM      28
#define CELL_PAGE      32
#define CELL_RECT      36
#define CELL_X         40
#define CELL_Y         44
#define CELL_DOWN      48
#define CELL_SIZE      52
#define CELL_HIDDEN    56
#define CELL_BIT       60
#define CELL_WHOLE     64
#define CELL_TURNED    68
#define CELL_KEPT      72

#define CELL_PACKET    15    /* words of a packet: 5 rectangles, or 4 and up to 3 changes of page */

#ifndef __ASSEMBLER__
#include <stdint.h>

struct cell_run
{
	const uint16_t *at, *end;
	const uint16_t *colours;    /* the palettes, from the layer's first: the GPU's numbers, 0 not asked for yet */
	uint32_t shift, mask;       /* a cell >> shift & mask is twice its palette */
	uint32_t *to, *head;        /* where the next word goes, and the packet it is in: 'head' NULL when none is open */
	uint32_t room;              /* words left in the packet */
	uint32_t page;              /* the texture page in force, 0 to 8 */
	uint32_t rect;              /* the rectangles' command */
	uint32_t x, y;              /* y << 16 */
	uint32_t down;              /* lines of the tile that are cut, << 8 */
	uint32_t size;              /* the fourth word of a rectangle that has one, or 0 */
	uint32_t hidden, bit;       /* cells an upper plane hides, and this one's bit; 'bit' 0: none are looked at */
	uint32_t whole;             /* the cells with no hole are added to it */
	uint32_t *turned;           /* where the next mirrored cell is noted: two words, its palette << 16 | x, the cell << 16 | its place */
	uint32_t kept[7];           /* cells.S: the caller's registers */
};

/* From 'at' to 'end': 0 at the end, 1 at a cell that is not for it (not in the set, a palette not asked for).
   There must be room for 6 words a cell */
uint32_t cells_run(struct cell_run *run, const uint16_t *const *blocks);
#endif

#endif
