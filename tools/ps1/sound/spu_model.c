/*
 *    spu_model.c: the PS1's sound chip for the host, as far as ports/ps1/sound uses it: 24 voices of ADPCM with fixed volumes, no
 *    envelope, reverb or noise
 *
 *    license:BSD-3-Clause
 *    Between a sound's values it takes a straight line over the chip's four-point curve: what is compared by it is level and time.
 */
#include "spu_model.h"

#include "../../../ports/ps1/sound/spu.h"

#include <string.h>

uint8_t spu_memory[SPU_BYTES];

static struct
{
	uint32_t left, right, pitch, start;
	uint32_t at, repeat, place;    /* the block played, the loop's; 28 values of a block, 12 bits of fraction */
	int32_t old, older;
	int32_t value[29];             /* the last of the block before, then this block's */
	bool on;
} voice[24];

void spu_volume(uint32_t number, uint32_t left, uint32_t right)
{
	voice[number].left = left;
	voice[number].right = right;
}

void spu_pitch(uint32_t number, uint32_t pitch)
{
	voice[number].pitch = pitch;
}

void spu_start(uint32_t number, uint32_t at)
{
	voice[number].start = at * 8u;
}

static void block(uint32_t number)
{
	static const int first[5] = { 0, 60, 115, 98, 122 }, second[5] = { 0, 0, -52, -55, -60 };
	const uint8_t *const from = &spu_memory[voice[number].at % SPU_BYTES];
	const int filter = from[0] >> 4 < 5 ? from[0] >> 4 : 0;

	if (from[1] & 4u)
		voice[number].repeat = voice[number].at;
	voice[number].value[0] = voice[number].value[28];
	for (int i = 0; i < 28; i++)
	{
		const int nibble = (int8_t)(uint8_t)((from[2 + i / 2] >> (i & 1 ? 4 : 0)) << 4) >> 4;
		int32_t value = (nibble * 4096 >> (from[0] & 15)) + ((voice[number].old * first[filter] + voice[number].older * second[filter] + 32) >> 6);

		value = value < -32768 ? -32768 : value > 32767 ? 32767 : value;
		voice[number].older = voice[number].old;
		voice[number].old = value;
		voice[number].value[i + 1] = value;
	}
}

void spu_keys_on(uint32_t voices)
{
	for (uint32_t number = 0; number < 24u; number++)
	{
		if (!(voices >> number & 1u))
			continue;
		voice[number].on = true;
		voice[number].at = voice[number].repeat = voice[number].start;
		voice[number].place = 0;
		voice[number].old = voice[number].older = 0;
		memset(voice[number].value, 0, sizeof voice[number].value);
		block(number);
	}
}

void spu_render(int32_t *samples, size_t count)
{
	for (size_t i = 0; i < count; i++)
	{
		int32_t left = 0, right = 0;

		for (uint32_t number = 0; number < 24u; number++)
		{
			const uint32_t place = voice[number].place >> 12;
			int32_t value;

			if (!voice[number].on)
				continue;
			value = voice[number].value[place] + ((voice[number].value[place + 1u] - voice[number].value[place]) * (int32_t)(voice[number].place & 0xFFFu) >> 12);
			left += value * (int32_t)(voice[number].left * 2u) >> 15;
			right += value * (int32_t)(voice[number].right * 2u) >> 15;
			voice[number].place += voice[number].pitch;
			while (voice[number].place >= 28u << 12)
			{
				const uint8_t flags = spu_memory[(voice[number].at + 1u) % SPU_BYTES];

				voice[number].place -= 28u << 12;
				if (!(flags & 1u))
					voice[number].at += 16u;
				else if (flags & 2u)
					voice[number].at = voice[number].repeat;
				else
				{
					voice[number].on = false;
					break;
				}
				block(number);
			}
		}
		samples[2u * i] = left;
		samples[2u * i + 1u] = right;
	}
}
