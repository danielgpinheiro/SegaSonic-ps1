/*
 *    sound_requests.c: what each sound the game can ask for plays: its samples, its patches and their pitches
 *
 *    license:BSD-3-Clause
 *    sound_requests ASSETS: the game's own sound program plays every number of every group alone, from power-on, for
 *    five minutes (a playlist's songs all come round); on stdout a line for each sample and patch a request plays:
 *        GROUP NUMBER s SAMPLE lowest highest      (5.11 rates)
 *        GROUP NUMBER p PATCH lowest highest       (the low 11 bits shifted by the octave)
 *        GROUP NUMBER m SONG 0 1                   (a song's events were read)
 *    It has its own sound_log_event: the layer's events come here and no file is written.
 */
#include "game/data.h"
#include "game/port.h"
#include "game/platform.h"
#include "sound.h"
#include "sound/events_log.h"
#include "sound/samples.h"
#include "sound/schedule.h"

#include <stdio.h>
#include <string.h>

struct range { unsigned low, high; };

static struct range played[2][256];
static unsigned loaded[8], patch_of[32];

void sound_log_open(const char *path) { (void)path; }
#define SONGS_MADE 0x12u    /* (the numbers from here on are all of song 0A) */

static uint8_t songs_read[SONGS_MADE];

/* which song each player is in: the last that starts at or before its place */
void sound_log_tick(void)
{
	for (unsigned player = 0; player < SEQUENCE_PLAYERS; player++)
	{
		const uint8_t *const place = sound->sequence_players[player].position;
		const uint8_t *start = NULL;
		unsigned in = 0;

		if (!place)
			continue;
		for (unsigned song = 0; song < SONGS_MADE; song++)
			if (songs[song] <= place && songs[song] > start)
			{
				start = songs[song];
				in = song;
			}
		if (start && start >= game_sound + 0x10000u)
			songs_read[in] = 1;
	}
}

void sound_log_pass(void) { }

/* a playlist's songs: one of a few events is over before a tick is */
static void songs_of(const struct playlist_step *step)
{
	for (unsigned steps = 0; step && steps < 256u; steps++)
	{
		if (step->song > 0xF0u || !step->song)    /* (F1 and F2, a song by a number the game gives, are in no playlist) */
			return;
		if (step->song == 0xF0u)
			step = step->jump;
		if (step->song < SONGS_MADE && songs[step->song] >= game_sound + 0x10000u)
			songs_read[step->song] = 1;
		step++;
	}
}

static void note(unsigned kind, unsigned number, unsigned pitch)
{
	struct range *const range = &played[kind][number & 0xFFu];

	if (!range->high || pitch < range->low)
		range->low = pitch;
	if (pitch > range->high)
		range->high = pitch;
}

static unsigned frequency(unsigned pitch)
{
	return (pitch & 0x7FFu) << (pitch >> 11 & 7u);
}

/* (the arguments begin at values[1]) */
void sound_log_event(const char *name, const unsigned *values, size_t count)
{
	(void)count;
	if (strcmp(name, "sampled_load") == 0)
		loaded[values[1] & 7u] = values[2];
	else if (strcmp(name, "sampled_pitch") == 0 || strcmp(name, "sampled_retune") == 0)
		note(0, loaded[values[1] & 7u], values[2]);
	else if (strcmp(name, "synth_note_on") == 0)
	{
		patch_of[values[1] & 31u] = values[3];
		note(1, values[3], frequency(values[2]));
	}
	else if (strcmp(name, "synth_retune") == 0)
		note(1, patch_of[values[1] & 31u], frequency(values[2]));
}

int main(int argc, char **argv)
{
	const uint64_t second = GAME_CLOCK;

	if (argc != 2 || game_data_load(argv[1]) != GAME_DATA_LOADED)
		return 2;
	sound_attach();
	for (unsigned group = 0; group < SOUND_GROUPS; group++)
		for (unsigned number = 0; number <= sound_groups[group].last_number; number++)
		{
			memset(played, 0, sizeof played);
			memset(songs_read, 0, sizeof songs_read);
			sound_power_on();
			platform_sound_start();
			game_hooks.time_passes(second);
			platform_sound_command((uint8_t)(group | 0x80u), (uint8_t)number);
			for (unsigned at = 2; at < 300u; at++)
				game_hooks.time_passes(at * second);
			for (unsigned kind = 0; kind < 2; kind++)
				for (unsigned which = 0; which < 256u; which++)
					if (played[kind][which].high)
						printf("%X %02X %c %02X %u %u\n", group, number, kind ? 'p' : 's', which,
							played[kind][which].low, played[kind][which].high);
			if (!(sound_groups[group].sounds[number].flags & 0xE0u))
				songs_of(sound_groups[group].sounds[number].playlist);
			for (unsigned song = 0; song < SONGS_MADE; song++)
				if (songs_read[song])
					printf("%X %02X m %02X 0 1\n", group, number, song);
		}
	return 0;
}
