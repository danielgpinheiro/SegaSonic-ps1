/*
 *    spu.h: what the sound layer (layer.c) tells the PS1's sound chip
 *
 *    license:BSD-3-Clause
 *    On the console they are the chip's registers (platform/sound.cpp has the rest of the chip); on the host tools/ps1/sound/spu_model.c.
 */
#ifndef PS1_SOUND_SPU_H
#define PS1_SOUND_SPU_H

#include <stdint.h>

#define SPU_LOUDEST 0x3FFFu
#define SPU_FASTEST 0x3FFFu    /* 0x1000: 44100 values a second */

#ifdef __mips__
#ifndef SPU_REGISTERS    /* (elsewhere in the simulator: tools/ps1/sound/profile.py) */
#define SPU_REGISTERS 0xBF801C00u
#endif
#define SPU_VOICE(voice, at) (*(volatile uint16_t *)(SPU_REGISTERS + (voice) * 16u + (at)))

/* OPTIONS' VOLUME over 5 (the game's own), in 1/256; 0: not over. The chip's own volume can only be less (platform/sound.cpp) */
extern uint32_t spu_louder;

static inline void spu_volume(uint32_t voice, uint32_t left, uint32_t right)
{
	if (spu_louder)
	{
		left = left * spu_louder >> 8;
		right = right * spu_louder >> 8;
		if (left > SPU_LOUDEST)
			left = SPU_LOUDEST;
		if (right > SPU_LOUDEST)
			right = SPU_LOUDEST;
	}
	SPU_VOICE(voice, 0u) = (uint16_t)left;
	SPU_VOICE(voice, 2u) = (uint16_t)right;
}

static inline void spu_pitch(uint32_t voice, uint32_t pitch)
{
	SPU_VOICE(voice, 4u) = (uint16_t)pitch;
}

/* where the voice's sound is, in 8 bytes: heard from the next spu_keys_on on */
static inline void spu_start(uint32_t voice, uint32_t at)
{
	SPU_VOICE(voice, 6u) = (uint16_t)at;
}

/* (the chip looks at them every other sample: two writes within 1,536 cycles are one, the second) */
static inline void spu_keys_on(uint32_t voices)
{
	*(volatile uint16_t *)(SPU_REGISTERS + 0x188u) = (uint16_t)voices;
	*(volatile uint16_t *)(SPU_REGISTERS + 0x18Au) = (uint16_t)(voices >> 16);
}
#else
void spu_volume(uint32_t voice, uint32_t left, uint32_t right);
void spu_pitch(uint32_t voice, uint32_t pitch);
void spu_start(uint32_t voice, uint32_t at);
void spu_keys_on(uint32_t voices);
#endif

#endif
