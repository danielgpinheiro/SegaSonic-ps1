/*
 *    sound_host.c: the PS1's sound layer on the host, played by a model of the chip
 *
 *    license:BSD-3-Clause
 *    sound_host PACK EVENTS OUT.pcm [batches]: PACK is build/ps1pack; the standard input has what the game does, a line each in the
 *    order of time, in the game's cycles:
 *        CYCLE r GROUP NUMBER     asks for a sound (hexadecimal)
 *        CYCLE m BYTES S F D      a message for the console's jingle
 *        CYCLE s SET              another set of sounds
 *        CYCLE e                  the end
 *    EVENTS gets the layer's events as upstream's log has them, OUT.pcm the sound: left and right, 32 bits, 44100 a second.
 *    EVENTS.hash: the events' hash after 128, 256... (as ports/ps1/platform/test_run.cpp has them).
 *    'batches': the program runs by batches, as from the console's timer, and not by the game's time.
 *    'loads': the same, and the game waits 1.5 s at each set, as it does while the console reads: a line for each, "load SET songs-cut" and
 *    how loud each quarter of a second of it is.
 */
#include "../../../ports/ps1/sound/layer.h"
#include "game/platform.h"
#include "game/port.h"
#include "sound.h"
#include "sound/events_log.h"
#include "sound/schedule.h"
#include "sound_ps1.h"
#include "spu_model.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *events, *hashes, *output;
static uint64_t now, waited, next_batch, next_strike;
static double power;    /* of what was heard since level_taken */
static uint64_t heard;
static const char *pack;

void sound_log_event(const char *name, const unsigned *values, size_t count)
{
	static uint32_t hash = 0x811C9DC5u, made;

	for (const char *at = name; *at; at++)
		hash = (hash ^ (uint8_t)*at) * 0x01000193u;
	for (size_t index = 1; index < count; index++)
		hash = (hash ^ values[index]) * 0x01000193u;
	if (++made % 128u == 0)
		fwrite(&hash, 4, 1, hashes);
	fprintf(events, "%s", name);
	for (size_t index = 1; index < count; index++)
		fprintf(events, " %X", values[index]);
	fputc('\n', events);
}

static uint8_t *load(const char *name, size_t *size)
{
	char path[1024];
	uint8_t *bytes;
	FILE *file;

	snprintf(path, sizeof path, "%s/%s", pack, name);
	if (!(file = fopen(path, "rb")))
		exit((fprintf(stderr, "no %s\n", path), 2));
	fseek(file, 0, SEEK_END);
	*size = (size_t)ftell(file);
	rewind(file);
	bytes = calloc(1, *size + 4u);
	if (fread(bytes, 1, *size, file) != *size)
		exit(2);
	fclose(file);
	return bytes;
}

static void set_open(unsigned set)
{
	static uint8_t *file, *common;
	static size_t common_size;
	char name[32];
	size_t size;
	uint32_t head[4];

	if (!common)
	{
		common = load("sound_common.bin", &common_size);
		memcpy(spu_memory + SOUND_PS1_START, common, common_size);
	}
	sound_set_leaves(SOUND_PS1_START + (uint32_t)common_size);
	free(file);
	snprintf(name, sizeof name, "sound_%02x.bin", set);
	file = load(name, &size);
	memcpy(head, file, sizeof head);
	sound_places((const uint16_t *)(file + 16));
	sound_songs(head[2] ? (const uint32_t *)(file + 2048) : NULL);
	memcpy(spu_memory + SOUND_PS1_START + common_size, file + 2048 + ((head[2] + 2047u) & ~2047u), head[1]);
}

/* the sound of 'count' values of the chip's */
static void render(uint64_t until)
{
	static uint64_t made;
	const uint64_t due = until / GAME_CLOCK * SPU_RATE + until % GAME_CLOCK * SPU_RATE / GAME_CLOCK;

	while (made < due)
	{
		int32_t samples[2u * 1024u];
		const size_t here = due - made < 1024u ? (size_t)(due - made) : 1024u;

		spu_render(samples, here);
		fwrite(samples, 8, here, output);
		for (size_t i = 0; i < 2u * here; i++)
			power += (double)samples[i] * samples[i];
		heard += 2u * here;
		made += here;
	}
}

static int level_taken(void)
{
	const int level = heard ? (int)sqrt(power / (double)heard) : 0;

	power = 0;
	heard = 0;
	return level;
}

#define BATCH ((uint64_t)SOUND_BATCH * SOUND_PASS_PERIOD)
#define APART ((uint64_t)SOUND_STRIKE_COUNTS * GAME_CLOCK / 4233600u)

static void load_waits(unsigned set, uint32_t cut)
{
	const uint64_t from = now;

	level_taken();
	printf("load %02X %u", set, cut);
	for (uint32_t quarter = 1; quarter <= 6u; quarter++)
	{
		while (now < from + quarter * GAME_CLOCK / 4u)
		{
			const bool strikes = sound_strike_waits() && next_strike < next_batch;

			render(now = strikes ? next_strike : next_batch);
			if (strikes)
			{
				sound_strike();
				next_strike += APART;
				continue;
			}
			sound_batch();
			next_strike = now + APART;
			next_batch += BATCH;
		}
		printf(" %d", level_taken());
	}
	printf("\n");
	waited += now - from;
}

int main(int argc, char **argv)
{
	const bool batches = argc > 4, loads = batches && !strcmp(argv[4], "loads");
	const uint64_t batch = BATCH, apart = APART;
	char line[256];

	if (argc < 4 || !(events = fopen(argv[2], "w")) || !(output = fopen(argv[3], "wb")))
		return 2;
	pack = argv[1];
	snprintf(line, sizeof line, "%s.hash", argv[2]);
	if (!(hashes = fopen(line, "wb")))
		return 2;
	sound_power_on();
	set_open(SOUND_SETS - 1u);
	platform_sound_start();
	while (fgets(line, sizeof line, stdin))
	{
		uint64_t at;
		char what;
		int used;
		unsigned a = 0, b = 0, c = 0, d = 0;

		if (sscanf(line, "%" SCNu64 " %c%n", &at, &what, &used) != 2)
			return 2;
		sscanf(line + used, "%x %x %x %x", &a, &b, &c, &d);
		at += waited;
		/* what comes before it, a batch and a strike after another */
		while (now < at)
		{
			uint64_t next = next_batch < at ? next_batch : at;
			const bool strikes = sound_strike_waits() && next_strike < next;

			if (strikes)
				next = next_strike;
			if (!batches && !strikes)
				sound_until(next);
			render(next);
			now = next;
			if (strikes)
			{
				sound_strike();
				next_strike += apart;
			}
			else if (now == next_batch)
			{
				if (batches)
					sound_batch();
				next_strike = now + apart;
				next_batch += batch;
			}
		}
		if (what == 'r')
			platform_sound_command((uint8_t)a, (uint8_t)b);
		else if (what == 'm')
		{
			const uint8_t message[3] = { (uint8_t)b, (uint8_t)c, (uint8_t)d };

			for (unsigned i = 0; i < a; i++)
				sound->midi_queue[sound->midi_queue_write++] = message[i];
			sound->midi_queue_count++;
		}
		else if (what == 's')
		{
			const uint32_t before = sound_counts.songs_cut;

			set_open(a);
			if (loads)
				load_waits(a, sound_counts.songs_cut - before);
		}
	}
	fclose(events);
	fclose(hashes);
	fclose(output);
	printf("%u batches, %u notes, %u missing, %u at a set's end, %u songs cut, %u notes waited at most\n", sound_counts.batches, sound_counts.notes, sound_counts.missing, sound_counts.tails,
		sound_counts.songs_cut, sound_counts.strikes_most);
	return 0;
}
