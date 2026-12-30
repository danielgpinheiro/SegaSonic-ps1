/*
 *    tiles.h: where a tile is in VRAM: a halfword for each of a set's, for render.c and cells.S
 *
 *    license:BSD-3-Clause
 */
#ifndef PS1_RENDER_TILES_H
#define PS1_RENDER_TILES_H

#define TILE_EMPTY      0
#define TILE_ABSENT     1          /* not of this set */
#define TILE_HERE       0x200      /* then the first texel's u and v as the GPU has them (their low halves are 0), its page in bits 0-3 */
#define TILE_TURN_AT    10         /* bits 10-11, not 0: the cell's bits 14-15 with which the tile lies turned at the next place */
#define TILE_WHOLE      0x100      /* no hole in it */
#define TILE_TEXEL      0xF0F0
#define TILE_PAGES      9
#define TILE_PAGE_X(n)  (960 - (n) * 64)
#define TILE_PAGE_Y     256

#endif
