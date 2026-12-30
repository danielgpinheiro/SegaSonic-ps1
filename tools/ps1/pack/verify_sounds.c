/*
 *    verify_sounds.c: the sets of sounds for the PS1's sound memory against the game's own samples
 *
 *    license:BSD-3-Clause
 *    verify_sounds DATA CHECK COMMON SET.bin...: each set is put in 512 KB as the console will, and every sound of its
 *    directory played from there as the PS1's sound chip does (its blocks' filters, flags and loop), then compared with
 *    the arcade's values at the same moments: the noise against the sound, in dB. A sound that does not end or loop
 *    where it should, that leaves its set or that is under WORST is an error.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define START   0x1010u
#define MEMORY  0x80000u
#define SAMPLES 175u
#define ZONES   64u
#define WORST   14.0
#define LOOPS   4u

struct check { int known; unsigned place, length, now, eighths, period, new_period, loop; };

static struct check samples[SAMPLES], zones[ZONES];
static uint8_t spu[MEMORY];
static uint8_t *data;
static float played[1 << 18];

static uint8_t *load(const char *path, size_t *size)
{
	FILE *file = fopen(path, "rb");
	uint8_t *bytes;

	if (!file)
		exit(2);
	fseek(file, 0, SEEK_END);
	*size = (size_t)ftell(file);
	rewind(file);
	bytes = malloc(*size + 1u);
	if (fread(bytes, 1, *size, file) != *size)
		exit(2);
	fclose(file);
	return bytes;
}

/* 'count' values as the chip plays them from 'at'; the block a loop goes back to in *repeat (0: it ended). Returns how
   many it played, 0 when it left the set */
static unsigned play(uint32_t at, uint32_t end, unsigned count, uint32_t *repeat)
{
	static const int first[5] = { 0, 60, 115, 98, 122 }, second[5] = { 0, 0, -52, -55, -60 };
	int old = 0, older = 0;
	unsigned made = 0;

	*repeat = 0;
	while (made < count)
	{
		if (at < START || at + 16u > end || (spu[at] >> 4) > 4u || (spu[at] & 15u) > 12u)
			return 0;
		if (spu[at + 1] & 4u)
			*repeat = at;
		for (unsigned i = 0; i < 28u && made < count; i++)
		{
			const int nibble = (int8_t)(uint8_t)((spu[at + 2u + i / 2u] >> (i & 1u ? 4 : 0)) << 4) >> 4;
			int value = nibble * 4096 >> (spu[at] & 15);

			value += (old * first[spu[at] >> 4] + older * second[spu[at] >> 4] + 32) >> 6;
			value = value < -32768 ? -32768 : value > 32767 ? 32767 : value;
			older = old;
			old = value;
			played[made++] = (float)value;
		}
		if (spu[at + 1] & 1u)
		{
			if (!(spu[at + 1] & 2u))
			{
				*repeat = 0;
				return made;
			}
			if (!*repeat)
				return 0;
			at = *repeat;
		}
		else
			at += 16u;
	}
	return made;
}

/* the sound at a place between its values */
static double between(double at, unsigned made)
{
	double sum = 0, weight = 0;
	const int base = (int)floor(at);

	for (int tap = base - 11; tap <= base + 12; tap++)
	{
		const double away = tap - at, taper = cos(away / 13.0 * M_PI / 2);
		const double factor = (fabs(away) < 1e-9 ? 1.0 : sin(M_PI * away) / (M_PI * away)) * taper * taper;

		weight += factor;
		if (tap >= 0 && (unsigned)tap < made)
			sum += played[tap] * factor;
	}
	return sum / weight;
}

static double decibels(double sound, double noise)
{
	return noise <= 0 ? 99.0 : 10.0 * log10(sound / noise);
}

int main(int argc, char **argv)
{
	char line[256];
	size_t size, common;
	unsigned errors = 0, compared = 0, zone_count = 0;
	double worst = 99, mean = 0;
	FILE *list = argc > 4 ? fopen(argv[2], "r") : NULL;

	if (!list)
		return 2;
	data = load(argv[1], &size);
	while (fgets(line, sizeof line, list))
	{
		struct check one = { .known = 1 };
		unsigned number;

		if (sscanf(line, "s %u %u %u %u %u", &number, &one.place, &one.length, &one.now, &one.eighths) == 5)
			samples[number] = one;
		else if (sscanf(line, "z %u %u %u %u %u %u", &number, &one.place, &one.length, &one.period, &one.new_period, &one.loop) == 6)
		{
			zones[number] = one;
			zone_count = number + 1u;
		}
	}
	uint8_t *const shared = load(argv[3], &common);
	for (int set = 4; set < argc; set++)
	{
		uint8_t *const file = load(argv[set], &size);
		uint32_t own;
		uint32_t songs;
		const uint16_t *const table = (const uint16_t *)(file + 16);

		memcpy(&own, file + 4, 4);
		memcpy(&songs, file + 8, 4);
		songs = (songs + 2047u) & ~2047u;
		if (memcmp(file, "SSN2", 4) != 0 || size != 2048u + songs + own || START + common + own > MEMORY)
			return printf("%s: not a set\n", argv[set]), 1;
		memset(spu, 0xFF, sizeof spu);
		memcpy(spu + START, shared, common);
		memcpy(spu + START + common, file + 2048u + songs, own);
		const uint32_t end = START + (uint32_t)common + own;
		for (unsigned i = 0; i < SAMPLES + zone_count; i++)
		{
			const int looped = i >= SAMPLES;
			const struct check *const check = looped ? &zones[i - SAMPLES] : &samples[i];
			uint32_t repeat;
			double sound = 0, noise = 0;

			if (!table[i])
				continue;
			const uint32_t at = table[i] * 8u;
			const unsigned loop = 2u * check->period, length = check->length + (looped ? LOOPS * loop : 0u);
			const double ratio = looped ? (double)check->new_period / check->period : check->eighths / 8.0;
			const unsigned wanted = looped ? (unsigned)(length * ratio) + 16u : check->now + 280u;
			const unsigned made = check->known && wanted < sizeof played / sizeof *played ? play(at, end, wanted, &repeat) : 0u;

			compared++;
			if (!made || (looped ? repeat != at + check->loop * 16u : made < check->now || made >= check->now + 28u))
			{
				printf("%s: %s %02X does not play\n", argv[set], looped ? "zone" : "sample", looped ? i - SAMPLES : i);
				errors++;
				continue;
			}
			for (unsigned value = 0; value < length; value++)
			{
				const unsigned from = value < check->length ? value : check->length - loop + (value - check->length) % loop;
				const uint8_t byte = data[check->place + from];
				const double wants = 256.0 * (looped ? (int8_t)byte : byte & 0x80 ? byte & 0x7F : -(byte & 0x7F));
				const double got = ratio == 1.0 ? played[value] : between(value * ratio, made);

				sound += wants * wants;
				noise += (wants - got) * (wants - got);
			}
			const double level = decibels(sound, noise);
			mean += level;
			if (level < worst)
				worst = level;
			if (level < WORST)
			{
				printf("%s: %s %02X is %.1f dB over its noise\n", argv[set], looped ? "zone" : "sample", looped ? i - SAMPLES : i, level);
				errors++;
			}
		}
		free(file);
	}
	printf("%u sounds in %d sets: %u wrong; the sound over its noise %.1f dB, %.1f at the worst\n", compared, argc - 4, errors,
		mean / compared, worst);
	return errors != 0;
}
