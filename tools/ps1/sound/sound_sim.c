/*
 *    sound_sim.c: the PS1's sound layer in the CPU simulator, by batches as from the console's timer: what it costs
 *
 *    license:BSD-3-Clause
 *    sound_sim PACK COMMANDS (tools/ps1/sound/profile.py makes them): records of 16 bytes: the batch it comes before, what (r, m, s, e),
 *    four values. Prints batches, cycles, the dearest batch and strike.
 */
#include "../../../ports/ps1/sound/layer.h"
#include "../sim/sim.h"
#include "game/platform.h"
#include "sound.h"
#include "sound/schedule.h"
#include "sound_ps1.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint8_t file[512 * 1024];
static char path[256];

static void set_open(const char *pack, uint32_t set)
{
	const uint32_t *const head = (const uint32_t *)file;
	FILE *from;

	sound_set_leaves(0);
	snprintf(path, sizeof path, "%s/sound_%02x.bin", pack, (unsigned)set);
	from = fopen(path, "rb");
	fread(file, 1, sizeof file, from);
	fclose(from);
	sound_places((const uint16_t *)(file + 16));
	sound_songs(head[2] ? (const uint32_t *)(file + 2048) : NULL);
}

int main(void)
{
	static char pack[256], played[256];
	struct { uint32_t batch; uint8_t what, value[4], spare[7]; } record;
	uint32_t batch = 0, spent = 0, most = 0, strikes = 0, strike_most = 0, strike_spent = 0;
	FILE *commands;

	sim_call(0, (uint32_t)pack, sizeof pack, SIM_ARGUMENT);
	sim_call(1, (uint32_t)played, sizeof played, SIM_ARGUMENT);
	commands = fopen(played, "rb");
	sound_power_on();
	set_open(pack, SOUND_SETS - 1u);
	platform_sound_start();
	while (fread(&record, sizeof record, 1, commands) == 1)
	{
		for (; batch < record.batch; batch++)
		{
			uint32_t from = sim_call(0, 0, 0, SIM_CYCLES), took;

			sound_batch();
			took = sim_call(0, 0, 0, SIM_CYCLES) - from;
			spent += took / 16u;
			most = took > most ? took : most;
			for (uint32_t i = 0; i < 3u && sound_strike_waits(); i++)
			{
				from = sim_call(0, 0, 0, SIM_CYCLES);
				sound_strike();
				took = sim_call(0, 0, 0, SIM_CYCLES) - from;
				strikes++;
				strike_spent += took / 16u;
				strike_most = took > strike_most ? took : strike_most;
			}
		}
		if (record.what == 'r')
			platform_sound_command(record.value[0], record.value[1]);
		else if (record.what == 'm')
		{
			for (uint32_t i = 0; i < record.value[0]; i++)
				sound->midi_queue[sound->midi_queue_write++] = record.value[1u + i];
			sound->midi_queue_count++;
		}
		else if (record.what == 's')
			set_open(pack, record.value[0]);
	}
	printf("%u batches, %u cycles each, %u at most; %u strikes, %u each, %u at most\n", (unsigned)batch, (unsigned)(spent * 16u / batch), (unsigned)most,
		(unsigned)strikes, (unsigned)(strikes ? strike_spent * 16u / strikes : 0u), (unsigned)strike_most);
	return 0;
}
