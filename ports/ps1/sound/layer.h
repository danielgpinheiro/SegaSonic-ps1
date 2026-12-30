/*
 *    layer.h: the game's sound program on the PS1: when it runs, and its notes on the sound chip's voices
 *
 *    license:BSD-3-Clause
 *    In the place of upstream's sound_schedule.c, sound_layer.c, sampler.c and sound_data.c. The program's C (src/sound) is upstream's.
 *    Its tick is 3,290 times a second and its main loop's pass six times that: they are run SOUND_BATCH passes together, from a timer
 *    235 times a second (platform/sound.cpp), in the same order as on the PC. What each does is the same but for when it is heard.
 */
#ifndef PS1_SOUND_LAYER_H
#define PS1_SOUND_LAYER_H

#include <stdbool.h>
#include <stdint.h>

#define SOUND_BATCH        84u        /* passes: 14 ticks */
#define SOUND_BATCH_COUNTS 18015u     /* of the PS1's clock / 8: 4.255 ms */
#define SOUND_STRIKE_COUNTS 5723u     /* from a synthesizer's note to the next: 44 samples of the arcade's (sampler.c) */
#define SOUND_SETS         19u        /* the stages, then the scenes */
#define SOUND_SONGS        18u

/* The sounds there are: a halfword for each sample and each zone, where it is in the chip's memory / 8, 0: not there
   (tools/ps1/pack/sounds.py); NULL: none. The songs: SOUND_SONGS places from 'songs' on, 0: none, then their events */
void sound_places(const uint16_t *places);
void sound_songs(const uint32_t *songs);

/* every sound of the set's own silent, and the players of its songs stopped: before another set's data go over them */
void sound_set_leaves(uint32_t common_end);

/* whether a song that the set lacks was asked for; once another set is there, such a song from its start (the timer held) */
bool sound_song_lacks(void);
void sound_songs_start(void);

/* the notes of the music are let go, as their song will not do it any more (the timer held). The program is not told: its events stay
   those of the PC's */
void sound_music_ends(void);

/* One batch; the synthesizer's note that waits longest; whether one does */
void sound_batch(void);
void sound_strike(void);
bool sound_strike_waits(void);

/* the game's own time in place of the timer (the tests): the program up to 'until' (game/port.h, time_passes) */
void sound_until(uint64_t until);

extern struct sound_counts
{
	uint32_t batches, notes, missing;    /* missing: notes whose sound is not in the set */
	uint32_t songs_missing, songs_cut;
	uint32_t tails;                      /* notes missing in the second after a set changed: an effect of the set before ends without them */
	uint32_t strikes_most;
	uint32_t set_batch;                  /* when the last set left */
	uint32_t missing_after, missing_what;    /* the last one missing: batches after that; a sample's place or 0x10000 | patch << 8 | pitch / 256 */
} sound_counts;

#endif
