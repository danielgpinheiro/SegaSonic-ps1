/*
 *    song_alone.c: a sound asked for alone, on the game's own sound program, for a time
 *
 *    license:BSD-3-Clause
 *    song_alone ASSETS GROUP NUMBER SECONDS (the first two hexadecimal): on stdout its events, as 'CYCLE NAME VALUES'. For songs.py.
 */
#include "game/data.h"
#include "game/platform.h"
#include "game/port.h"
#include "sound.h"
#include "sound/events_log.h"
#include "sound/schedule.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static uint64_t now;

void sound_log_open(const char *path) { (void)path; }
void sound_log_tick(void) { }
void sound_log_pass(void) { }

void sound_log_event(const char *name, const unsigned *values, size_t count)
{
	printf("%" PRIu64 " %s", now, name);
	for (size_t index = 1; index < count; index++)
		printf(" %X", values[index]);
	putchar('\n');
}

int main(int argc, char **argv)
{
	const uint64_t field = GAME_CLOCK / 60u;

	if (argc != 5 || game_data_load(argv[1]) != GAME_DATA_LOADED)
		return 2;
	sound_attach();
	sound_power_on();
	platform_sound_start();
	for (unsigned long at = 1, most = strtoul(argv[4], NULL, 10) * 60u; at < most; at++)
	{
		now = at * field;
		if (at == 60u)
			platform_sound_command((uint8_t)strtoul(argv[2], NULL, 16), (uint8_t)strtoul(argv[3], NULL, 16));
		game_hooks.time_passes(now);
	}
	return 0;
}
