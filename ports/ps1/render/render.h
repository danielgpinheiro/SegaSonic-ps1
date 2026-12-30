/*
 *    render.h: the picture on the PS1's GPU: from the native video's state (video/native.h) to a list of GPU commands
 *
 *    license:BSD-3-Clause
 *    Plain C without the machine: ports/ps1/platform/gpu.cpp sends what it makes, and on the host tools/ps1/render draws
 *    it with a model of the GPU and compares it with the game's own picture.
 *
 *    A frame's pieces, in order: render_picture when the game's frame is shown (its layers as they are, and the sprites of the
 *    list that went out the time before last, as the arcade's two buffers do), then render_sprites_due when a new list goes
 *    out. render_taken gives the picture made: its uploads have to be done before its list is sent, and both before the next
 *    render_picture.
 */
#ifndef PS1_RENDER_H
#define PS1_RENDER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct render_upload
{
	const void *from;
	uint16_t x, y, w, h;    /* halfwords of VRAM */
};

struct render_made
{
	uint32_t *list;         /* the first of its linked packets (the DMA's linked list form) */
	const struct render_upload *uploads;
	uint32_t upload_count;
	uint32_t words;         /* of packets */
};

/* What could not be drawn as the original does. All but the first group stay 0 in what the tests play */
struct render_counts
{
	uint32_t sprites_late;        /* a sprite left out, or a character in its frame before: not read yet, or no room to unpack it now */
	uint32_t sprites_missing;     /* a sprite whose frame is not in the set's file */
	uint32_t tiles_missing;
	uint32_t sprites_loaded, bytes_unpacked, evicted;
	uint32_t packets_full, uploads_full, list_full, cache_full, clips_full, regions_full;
	uint32_t flipped_screen, wide, indirect, from_ram, shadows, outside, plane_flipped, shifted_8bpp, palette_clash, blend_clash;
	uint32_t strays;              /* pixels of a scaled sprite or a zoomed plane that show what lies beside its texels in VRAM (counted on the host only) */
	uint32_t sprites_over;        /* one that should leave nothing of an earlier one of a higher priority, while a layer blends */
};
extern struct render_counts render_counts;

/* where the two pictures are */
#define RENDER_WIDTH       320
#define RENDER_HEIGHT      224
#define RENDER_PICTURE_Y   256    /* the second one's; the first is at 0 */

void render_power_on(void);
/* memory for the packets, 'words' for each of the two pictures (3,400 are the most in play, 13,200 in a scene), and for the
   sprites unpacked in a frame (43,440 bytes for the largest). Not between render_picture and the sending of its list */
/* what a set needs of them. The packets: what the tests' scripts made and a quarter more. The sprites unpacked in a frame: the largest
   is 43,440 bytes; a scene, and stage 06, bring several large ones at once */
void render_memory_needs(uint32_t set, uint32_t *words, uint32_t *unpack);
void render_memory(uint32_t *packets, uint32_t words, uint8_t *unpack, uint32_t bytes);
/* the tiles of a stage or of the scenes (tools/ps1/pack: tiles_NN.bin). They go to VRAM at once and the file is not needed after
   it; 'work' is 8 KB for it. (The sprites are store.h's) */
void render_tiles_set(const uint8_t *file, uint8_t *work);
/* the set the game needs, a stage's or RENDER_SCENES: true when it became another one. It does only while the display is off: the
   mode changes a frame before the game turns it off to put the next picture up */
#define RENDER_SCENES      18u
bool render_set_changes(bool first);
uint32_t render_set(void);
/* the sprites' set: the stage's own, or that of the demo there (19 of stage 08, 20 of stage 09), which is all in memory at once */
#define RENDER_SPRITE_SETS 21u
uint32_t render_sprite_set(void);
uint8_t render_characters(void);    /* who plays: a bit each, Sonic, Ray, Mighty */
uint32_t render_route(void);        /* where the stage's route is, by 2,048 steps: 0 to 31 */
/* a file with every frame, for those the set's has not: the host's comparison */
void render_sprites_all(const uint8_t *file);

/* the game's state as it is now, into the picture at 'picture' (0 or 1) */
void render_picture(int picture, bool bitmap_hidden);
/* the list of sprites the game has made goes out */
void render_sprites_due(void);
const struct render_made *render_taken(void);

/* what the machine gives: 'count' halfwords' rectangle to VRAM now, everything sent before being drawn */
void render_upload_now(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
/* told of what the set's files have not: a tile's number, or a sprite's address | flags << 24 */
void render_missing(bool sprite, uint32_t which);
/* the host's only (RENDER_HOST): a sprite was asked for */
void render_used(uint32_t which);

#ifdef __cplusplus
}
#endif

#endif
