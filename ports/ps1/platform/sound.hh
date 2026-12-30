/*
 *    sound.hh: the sound chip, a set's sounds and songs in it and in the memory, and the timer the sound program runs from
 *
 *    license:BSD-3-Clause
 *    What the program does and what of it is heard is ports/ps1/sound's (layer.h).
 */
#pragma once
#include <stdint.h>

namespace ps1 {

/* The chip silent, the sounds every set has in it, and the program's time: the timer's, or, for a test whose events are compared,
   the game's own ('timed' false). 'room' is free for as long as it lasts. Nothing without the sounds' files on the disc */
void soundStart(uint8_t *room, bool timed);

/* Another set's: its file (DISC_SOUND(set), DISC_SOUND_ALL) is read to 'room', its songs go to the end of the room, which is 'end'. The bytes they take there */
uint32_t soundSet(uint32_t file, uint8_t *room, uint8_t *end);

/* The pause: the program and the voices stand still, and go on from there; 'fresh': from a program at its start (sound_power_on) */
void soundPause();
void soundGoOn(bool fresh);

/* OPTIONS' VOLUME, 0 to 10: 5 is the game's own */
void soundVolume(int volume);

/* Whether a song was asked for that the set lacks; with the set DISC_SOUND_ALL, which has them all, soundSet starts it */
bool soundLacks();

/* Each field: the timer goes on */
void soundWatch();

struct SoundTime {
    uint32_t spent, longest;    /* of the CPU's clock / 8, in the timer's interrupts, and the longest of them */
    uint32_t lost;              /* times the timer stood still and was started again */
    uint32_t latest;            /* the most a batch was late: a pass of SOUND_BATCH_COUNTS without one would be heard */
};
extern volatile SoundTime g_soundTime;
extern uint32_t g_soundEnd;     /* the chip's memory is taken up to here */

}  // namespace ps1
