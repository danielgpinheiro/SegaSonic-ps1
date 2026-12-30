/*
 *    sound_tables.c: the sound program's own data as its C has it, for tools/ps1/pack/sounds.py
 *
 *    license:BSD-3-Clause
 *    sound_tables ASSETS OUT: OUT is the sound's data as the game holds it (4 MB) then the patches' samples (512 KB); on
 *    stdout the tables sound_data_attach makes of it, as C, but with a place of the data as DATA(offset), and
 *        sample NUMBER offset bytes pages
 *    after "/-samples": 'pages' is how many pages of 256 bytes sampled_stream passes until it says the sample ended.
 */
#include "game/data.h"
#include "sound.h"
#include "sound/samples.h"

#include <stdio.h>

static void bytes(const char *name, const uint8_t *data, unsigned count)
{
	printf("const uint8_t made_%s[%u] = {", name, count);
	for (unsigned i = 0; i < count; i++)
		printf("%s%u,", i % 24u ? "" : "\n\t", data[i]);
	printf("\n};\n");
}

static void numbers(const char *name, const uint16_t *data, unsigned count)
{
	printf("const uint16_t made_%s[%u] = {", name, count);
	for (unsigned i = 0; i < count; i++)
		printf("%s%u,", i % 16u ? "" : "\n\t", data[i]);
	printf("\n};\n");
}

/* (a table of 12 semitones of 16 steps, with those below and above the program may reach: the numbers all of them have) */
static unsigned below(const char *name)
{
	const uint8_t *const table = game_sound_named(name);

	return ((unsigned)(table[0] | table[1] << 8) - (unsigned)(table + 24 - game_sound)) / 2u;
}

int main(int argc, char **argv)
{
	FILE *out;

	if (argc != 3 || game_data_load(argv[1]) != GAME_DATA_LOADED || !(out = fopen(argv[2], "wb")))
		return 2;
	fwrite(game_sound, 1, GAME_SOUND_SIZE, out);
	fwrite(game_synth, 1, GAME_SYNTH_SIZE, out);
	fclose(out);
	sound_data_attach();

	bytes("pcm_channel_bits", pcm_channel_bits, 8);
	bytes("note_codes", note_codes, 192);
	bytes("velocity_levels", velocity_levels, 128);
	bytes("pitch_bend_steps", pitch_bend_steps, 256);
	printf("#define FM_BELOW %u\n#define PCM_BELOW %u\n", below("fm_fnum_tables"), below("pcm_pitch_tables"));
	numbers("fm_fnumbers", fm_fnumbers - below("fm_fnum_tables"), 256);
	numbers("pcm_rates", pcm_rates - below("pcm_pitch_tables"), 576);

	printf("static const struct midi_part made_parts[] = {\n");
	for (unsigned i = 0; i < 101u; i++)
	{
		const struct midi_part *const part = part_templates[0] + i;

		printf("\t{ %u, %u, %u, %u, %d, %d, %u },\n", part->flags, part->midi_channel, part->volume, part->program,
			part->transpose, part->fm_detune, part->effective_volume);
	}
	printf("};\nstatic const struct midi_part *const made_templates[] = {");
	for (unsigned i = 0; i < 13u; i++)
		printf(" made_parts + %u,", (unsigned)(part_templates[i] - part_templates[0]));
	printf(" };\nstatic const struct instrument made_instruments[] = {\n");
	for (unsigned i = 0; i < 37u; i++)
		printf("\t{ %u, %u, %u, %d },\n", instruments[i].flags, instruments[i].sample_or_fm_patch, instruments[i].pan,
			instruments[i].detune);
	printf("};\nstatic const struct drum_kit made_kits[] = {\n");
	for (unsigned i = 0; i < 3u; i++)
	{
		printf("\t{ {");
		for (unsigned note = 0; note < 128u; note++)
			printf("%s{ %u, %u, %u },", note % 8u ? " " : "\n\t\t", drum_kits[i].notes[note].pitch, drum_kits[i].notes[note].pan,
				drum_kits[i].notes[note].sample);
		printf("\n\t} },\n");
	}
	printf("};\nstatic const struct vibrato_preset made_presets[] = {\n");
	for (unsigned i = 0; i < 11u; i++)
		printf("\t{ %u, %u, %u, %u, %u, %u, %u },\n", vibrato_presets[i].delay, vibrato_presets[i].wait, vibrato_presets[i].range,
			vibrato_presets[i].depth, vibrato_presets[i].rise, vibrato_presets[i].fall, vibrato_presets[i].phase);

	/* the playlists' steps: from the first a sound or a jump leads to, to the end of the last (0x238 bytes at most) */
	const struct playlist_step *first = NULL, *last = NULL;
	for (unsigned group = 0; group < SOUND_GROUPS; group++)
		for (unsigned i = 0; i <= sound_groups[group].last_number; i++)
		{
			const struct playlist_step *const step = sound_groups[group].sounds[i].playlist;

			if (step && (!first || step < first))
				first = step;
			if (step && (!last || step > last))
				last = step;
		}
	/* (the last one's own steps: up to the command that ends it or jumps) */
	while (last && last->song < 0xF0u)
		last++;
	printf("};\nstatic const struct playlist_step made_steps[] = {\n");
	for (const struct playlist_step *step = first; step && step <= last; step++)
		if (step->jump)
			printf("\t{ %u, made_steps + %d },\n", step->song, (int)(step->jump - first));
		else
			printf("\t{ %u, 0 },\n", step->song);
	printf("};\nstatic const struct sound_header made_sounds[] = {\n");
	for (unsigned group = 0; group < SOUND_GROUPS; group++)
		for (unsigned i = 0; i <= sound_groups[group].last_number; i++)
		{
			const struct sound_header *const header = &sound_groups[group].sounds[i];

			printf("\t{ %u, ", header->flags);
			if (header->events)
				printf("DATA(%u), 0 },\n", (unsigned)(header->events - game_sound));
			else
				printf("0, made_steps + %d },\n", (int)(header->playlist - first));
		}
	printf("};\nstatic const struct sound_list made_lists[] = {\n");
	for (unsigned group = 0; group < SOUND_GROUPS; group++)
		printf("\t{ %u, made_sounds + %u },\n", sound_groups[group].last_number,
			(unsigned)(sound_groups[group].sounds - sound_groups[0].sounds));
	printf("};\n/-songs\n");
	for (unsigned i = 0; i < 128u; i++)
		printf("song %u %u\n", i, (unsigned)(songs[i] - game_sound));
	printf("/-samples\n");
	for (unsigned i = 0; i < SOUND_SAMPLES; i++)
	{
		unsigned length = 0, pages = 1;

		while (sound_samples[i] + length < GAME_SOUND_SIZE && game_sound[sound_samples[i] + length] != 0xFFu)
			length++;
		while (game_sound[(sound_samples[i] + pages * 256u + 255u) % GAME_SOUND_SIZE] != 0xFFu)
			pages++;
		printf("sample %u %u %u %u\n", i, (unsigned)sound_samples[i], length, pages);
	}
	return 0;
}
