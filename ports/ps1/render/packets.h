/*
 *    packets.h: the GPU's packets in memory, for render.c and sprites.c
 *
 *    license:BSD-3-Clause
 *    A packet is a word with its size and the next one's address, then its commands. One holds 16 words at most: the DMA sends a
 *    whole packet without looking whether the GPU's queue, of 16 words, has room. Packets are added to strands, a strand a
 *    level of the picture; the strands are joined at the end, from the bottom up.
 */
#ifndef PS1_RENDER_PACKETS_H
#define PS1_RENDER_PACKETS_H

#include "render.h"

#define PACKET_WORDS   16u
#define UPLOAD_ROOM    512u

struct strand
{
	uint32_t *first, *last;
};

extern uint32_t *render_packets;        /* a picture's, then the other's */
extern uint32_t *packet_at, *packet_end;
extern struct strand uploads_strand;    /* palettes and characters, sent before all else */

#ifdef __mips__
#define PACKET_LINK(packet)  ((uint32_t)(packet) & 0xFFFFFFu)
#else
#define PACKET_LINK(packet)  ((uint32_t)((packet) - render_packets) * 4u)    /* (the host's model reads them so) */
#endif

/* room for 'words' more words of packets, with their heads */
static inline bool packet_room(uint32_t words)
{
	if (packet_at + words <= packet_end)
		return true;
	render_counts.packets_full++;
	return false;
}

/* a packet of 'words' at the end of a strand: where its commands go (the caller has looked for room) */
static inline uint32_t *packet_add(struct strand *strand, uint32_t words)
{
	uint32_t *const packet = packet_at;

	packet_at += words + 1u;
	*packet = words << 24;
	*strand->last |= PACKET_LINK(packet);
	strand->last = packet;
	return packet + 1;
}

/* a strand with nothing in it */
static inline void strand_start(struct strand *strand)
{
	*packet_at = 0;
	strand->first = strand->last = packet_at++;
}

/* 'after' at the end of 'strand' */
static inline void strand_join(struct strand *strand, const struct strand *after)
{
	*strand->last |= PACKET_LINK(after->first);
	strand->last = after->last;
}

/* GP0 commands */
#define GP0_FLUSH      0x01000000u
#define GP0_FILL       0x02000000u
#define GP0_QUAD       0x2D000000u    /* textured, its colours as they are */
#define GP0_RECT       0x65000000u
#define GP0_RECT_8     0x75000000u
#define GP0_RECT_16    0x7D000000u
#define GP0_BLEND      0x02000000u    /* or'ed to those: what has bit 15 is mixed with what is there */
#define GP0_UPLOAD     0xA0000000u
#define GP0_PAGE       0xE1000000u
#define GP0_AREA_START 0xE3000000u
#define GP0_AREA_END   0xE4000000u
#define GP0_OFFSET     0xE5000000u
#define GP0_MASK       0xE6000000u    /* 2: only where there is no bit 15 */

#define XY(x, y)       ((uint32_t)(uint16_t)(x) | (uint32_t)(y) << 16)
/* a texture page by its halfword column and line: its number is as good for GP0_PAGE as for a quad's corner */
#define PAGE_AT(x, y)  ((uint32_t)(x) >> 6 | (uint32_t)(y) >> 8 << 4)
#define PAGE_8BPP      0x80u
#define PAGE_ADDS      0x20u          /* what is mixed is added */
#define PAGE_KEEP      0x200u         /* GP0_PAGE: dithering bit, left alone */

/* a palette for a sprite or a cell: 'number' of 1024, made as the slot says: the GPU's number of it. render.c */
uint32_t palette_for(uint32_t slot, uint32_t number);

/* An upright quad of a texture from (x0, y0) up to but not (x1, y1). 'u0', 'v0' is the first corner's texel; a direction
   that runs down ends at one texel before its last: -1 is not in the GPU's 8 bits, and then the last column or row
   is drawn on its own */
void quad_add(struct strand *strand, int x0, int y0, int x1, int y1, int u0, int v0, int u1, int v1, uint32_t page, uint32_t palette,
	uint32_t blend);

/* the same, without the call for the many that end inside their page */
static inline void quad_put(struct strand *strand, int x0, int y0, int x1, int y1, int u0, int v0, int u1, int v1, uint32_t page, uint32_t palette,
	uint32_t blend)
{
	uint32_t *to;

	if ((uint32_t)(u0 | v0 | u1 | v1) > 255u || x0 >= x1 || y0 >= y1 || !packet_room(10u))
	{
		quad_add(strand, x0, y0, x1, y1, u0, v0, u1, v1, page, palette, blend);
		return;
	}
	to = packet_add(strand, 9u);
	to[0] = GP0_QUAD | blend;
	to[1] = XY(x0, y0);
	to[2] = (uint32_t)u0 | (uint32_t)v0 << 8 | palette << 16;
	to[3] = XY(x1, y0);
	to[4] = (uint32_t)u1 | (uint32_t)v0 << 8 | page << 16;
	to[5] = XY(x0, y1);
	to[6] = (uint32_t)u0 | (uint32_t)v1 << 8;
	to[7] = XY(x1, y1);
	to[8] = (uint32_t)u1 | (uint32_t)v1 << 8;
}

#endif
