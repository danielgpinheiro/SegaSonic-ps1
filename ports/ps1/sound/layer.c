/*
 *    layer.c: layer.h
 *
 *    license:BSD-3-Clause
 *    The sampled voices are the chip's voices 0 to 7 and the synthesizer's 8 to 19. The chip's own envelopes are not used (a voice's is at
 *    its top as it starts): the synthesizer's four stages are worked out here once a batch, in its own units, and go out as volumes.
 *    How each voice sounds is runtime/src/sampler.c's, its numbers in the chip's units.
 */
#include "layer.h"

#include "game/platform.h"
#include "sound.h"
#include "sound/events_log.h"
#include "sound/schedule.h"
#include "sound_ps1.h"
#include "spu.h"

#include <string.h>

#ifdef __mips__
uint32_t spu_louder;
#endif

#ifndef PS1_SOUND_LOG
#undef SOUND_EVENT_NAMED
#undef SOUND_EVENT
#undef SOUND_EVENT_NONE
#define SOUND_EVENT_NAMED(name, ...) ((void)0)
#define SOUND_EVENT(...) ((void)0)
#define SOUND_EVENT_NONE() ((void)0)
#endif

#define TICK_PASSES    6u
#define SYNTHS         FM_VOICES
#define SILENT         0x3FF     /* an envelope's bottom, 0.09375 dB a step */
#define QUIET          0x380     /* ... past which nothing is heard */
#define RING_VALUES    0x1000u   /* a sampled note let go ends at the next one of these */
#define REWOUND        0x7FFu
#define LFO_BATCH      ((uint32_t)(65536ull * 13850u / 540800u))    /* of the vibrato's cycle (5408 samples), a batch (138.5): 16 bits */
#define BATCH_SAMPLES  277u      /* half samples of the arcade's in a batch */

struct sound_counts sound_counts;

static const uint16_t *places;
static uint32_t keys;    /* the voices that start as the batch ends */

/* ---- when the program runs ---- */

static struct
{
	bool started, running;
	uint32_t to_tick;        /* passes until a tick */
	int32_t boot;            /* passes before the first */
	int32_t to_turn;         /* cycles until the sampled voices' next turn (sound/schedule.h) */
	uint32_t until_batch;    /* sound_until's: passes */
	uint64_t next_pass;
} schedule;

static struct
{
	volatile uint8_t group, number, held;
} asked;

static void envelopes(void);
static void keys_out(void);
static void find_vibrating(void);

/* Most passes find nothing to do, and only what they count moves on. 'quiet' of the next ones are known to; 'behind' went by
   and are not counted yet */
static uint32_t quiet, behind;

static void start_program(void)
{
	schedule.running = true;
	schedule.to_tick = TICK_PASSES;
	schedule.until_batch = SOUND_BATCH;
	sound_reset();
	quiet = behind = 0;
	find_vibrating();
}

/* The FM voices whose vibrato moves, a bit each: only a message or a command changes them */
static uint32_t vibrating;

static void find_vibrating(void)
{
	uint32_t bit = 1u;

	vibrating = 0;
	for (const struct voice *voice = FM_VOICES_START; voice < VOICES_END; voice++, bit <<= 1)
		if (voice->vibrato_depth)
			vibrating |= bit;
}

static void passes_count(void)
{
	if (!behind)
		return;
	schedule.to_turn -= (int32_t)(behind * SOUND_PASS_PERIOD);
	for (sound->vibrato_voice += behind; sound->vibrato_voice >= VOICES_END;)
		sound->vibrato_voice -= FM_VOICES;
	behind = 0;
}

/* up to the sampled voices' turn or a voice whose vibrato moves */
static uint32_t passes_quiet(void)
{
	uint32_t idle;

	if (schedule.to_turn <= (int32_t)SOUND_PASS_PERIOD)
		return 0;
	idle = (uint32_t)(schedule.to_turn - 1) / SOUND_PASS_PERIOD;
	if (vibrating)
	{
		uint32_t apart = 0;

		for (uint32_t left = (vibrating | vibrating << FM_VOICES) >> (sound->vibrato_voice - FM_VOICES_START); !(left & 1u); left >>= 1)
			apart++;
		idle = apart < idle ? apart : idle;
	}
	return idle;
}

static void run_passes(uint32_t count)
{
	while (count)
	{
		uint32_t here;

		if (schedule.to_tick == 1u)
		{
			if (!asked.held)
				sound_irq();
			schedule.to_tick = TICK_PASSES + 1u;
		}
		here = schedule.to_tick - 1u < count ? schedule.to_tick - 1u : count;
		count -= here;
		schedule.to_tick -= here;
		if (asked.held)
		{
			passes_count();
			schedule.to_turn -= (int32_t)(here * SOUND_PASS_PERIOD);
			quiet = 0;
			continue;
		}
		for (;;)
		{
			const bool changes = sound->midi_queue_count || asked.group;

			if (!changes)
			{
				const uint32_t idle = quiet < here ? quiet : here;

				quiet -= idle;
				behind += idle;
				here -= idle;
			}
			if (!here)
				break;
			here--;
			passes_count();
			schedule.to_turn -= (int32_t)SOUND_PASS_PERIOD;
			sound_main_loop();
			if (changes)
				find_vibrating();
			quiet = passes_quiet();
		}
	}
	passes_count();
}

void sound_batch(void)
{
	if (!schedule.started)
	{
		sound_counts.batches++;    /* (the timer runs: sound.cpp, soundWatch) */
		return;
	}
	if (!schedule.running)
	{
		start_program();
		schedule.boot = (int32_t)(SOUND_BOOT_CYCLES / SOUND_PASS_PERIOD);
	}
	if (schedule.boot > 0)
		schedule.boot -= (int32_t)SOUND_BATCH;
	else
		run_passes(SOUND_BATCH);
	envelopes();
	keys_out();
	sound_counts.batches++;
}

void sound_until(uint64_t until)
{
	if (!schedule.started)
	{
		if (schedule.next_pass < until)
			schedule.next_pass = until;
		return;
	}
	if (!schedule.running)
	{
		schedule.next_pass += SOUND_BOOT_CYCLES + SOUND_PASS_PERIOD;
		start_program();
	}
	while (schedule.next_pass < until)
	{
		uint32_t count = (uint32_t)((uint32_t)(until - schedule.next_pass) + SOUND_PASS_PERIOD - 1u) / SOUND_PASS_PERIOD;

		count = count < schedule.until_batch ? count : schedule.until_batch;
		run_passes(count);
		schedule.next_pass += count * SOUND_PASS_PERIOD;
		schedule.until_batch -= count;
		if (!schedule.until_batch)
		{
			schedule.until_batch = SOUND_BATCH;
			envelopes();
			keys_out();
			sound_counts.batches++;
		}
	}
}

/* ---- the game's side ---- */

void platform_sound_start(void)
{
	schedule.started = true;
}

void platform_sound_command(uint8_t group, uint8_t number)
{
	asked.number = number;
	asked.group = group;    /* (last: the timer may come between the two) */
}

void platform_sound_hold(uint8_t hold)
{
	asked.held = hold;
}

void sound_requests_clear(void)
{
	asked.group = asked.number = 0;
}

uint8_t sound_request_group(void)
{
	return asked.group;
}

uint8_t sound_request_number(void)
{
	return asked.number;
}

void sound_request_taken(void)
{
	SOUND_EVENT_NAMED("request", asked.group, asked.number);
	asked.group = 0;
}

bool sound_held(void)
{
	return asked.held != 0;
}

/* ---- the sampled voices ---- */

static struct
{
	uint32_t position, stop;    /* values of the original's, 11 bits of fraction; stop 0: none */
	uint16_t pitch, at, rate;
	uint8_t level, pan;
	bool sounding;
	/* what the program is told of its end by */
	uint16_t turn_pitch, turn_position, pages;
} sampled[SAMPLED_VOICES];
static uint8_t turn;

static void sampled_volume(uint32_t voice)
{
	uint32_t left = 0, right = 0;

	if (sampled[voice].sounding && sampled[voice].at)
	{
		const uint32_t level = sampled[voice].level * SOUND_PS1_SAMPLED_GAIN;

		left = (sampled[voice].pan & 15u) * level >> 8;
		right = (uint32_t)(sampled[voice].pan >> 4) * level >> 8;
	}
	spu_volume(voice, left, right);
}

static void sampled_rate(uint32_t voice, uint16_t pitch)
{
	uint32_t rate = (uint32_t)pitch * sampled[voice].rate >> 12;

	sampled[voice].pitch = pitch;
	rate = rate > SPU_FASTEST ? SPU_FASTEST : rate;
	spu_pitch(voice, rate);
}

static void note_missing(uint32_t what)
{
	const uint32_t after = sound_counts.batches - sound_counts.set_batch;

	if (after < 235u)    /* (a second) */
	{
		sound_counts.tails++;
		return;
	}
	sound_counts.missing++;
	sound_counts.missing_after = after;
	sound_counts.missing_what = what;
}

/* The voices of 'sounding' (a bit each) sound, the rest are silent; one that starts, starts from its sample's start */
static void sampled_sounding(uint8_t sounding)
{
	for (uint32_t voice = 0; voice < SAMPLED_VOICES; voice++)
	{
		const bool on = sounding >> voice & 1u;

		if (on == sampled[voice].sounding)
			continue;
		sampled[voice].sounding = on;
		sampled_volume(voice);
		if (!on)
			continue;
		sound_counts.notes++;
		sampled[voice].position = sampled[voice].stop = 0;
		if (!sampled[voice].at)
		{
			note_missing(voice);
			continue;
		}
		spu_start(voice, sampled[voice].at);
		keys |= 1u << voice;
	}
}

void sampled_reset(void)
{
	SOUND_EVENT_NONE();
	sampled_sounding(0);
	turn = 0;
	for (uint32_t voice = 0; voice < SAMPLED_VOICES; voice++)
		sampled[voice].turn_position = REWOUND;
}

void sampled_voice(uint8_t voice)
{
	(void)voice;
	SOUND_EVENT(voice);
}

void sampled_prepare(uint8_t voice)
{
	(void)voice;
	SOUND_EVENT(voice);
}

void sampled_load(uint8_t voice, uint8_t sample, uint8_t sounding)
{
	SOUND_EVENT(voice, sample, sounding);
	voice &= 7u;
	sampled_sounding(sounding);
	sampled[voice].at = places ? places[sample] : 0u;
	sampled[voice].rate = sound_ps1_sample_rates[sample];
	sampled[voice].pages = sound_ps1_sample_pages[sample];
}

void sampled_pitch(uint8_t voice, uint16_t pitch)
{
	SOUND_EVENT(voice, pitch);
	voice &= 7u;
	sampled_rate(voice, pitch);
	sampled[voice].turn_pitch = pitch;
}

void sampled_retune(uint8_t voice, uint16_t pitch)
{
	SOUND_EVENT(voice, pitch);
	voice &= 7u;
	sampled_rate(voice, pitch);
	sampled[voice].turn_position += (uint16_t)(pitch - sampled[voice].turn_pitch);
	sampled[voice].turn_pitch = pitch;
}

void sampled_level(uint8_t voice, uint8_t level)
{
	SOUND_EVENT(voice, level);
	voice &= 7u;
	sampled[voice].level = level;
	sampled_volume(voice);
}

void sampled_pan(uint8_t voice, uint8_t pan)
{
	SOUND_EVENT(voice, pan);
	voice &= 7u;
	sampled[voice].pan = pan;
	sampled_volume(voice);
}

void sampled_note_on(uint8_t voice, uint8_t sounding)
{
	(void)voice;
	SOUND_EVENT(voice, sounding);
	sampled_sounding(sounding);
}

void sampled_cut(uint8_t voice, uint8_t sounding)
{
	SOUND_EVENT(voice, sounding);
	sampled_sounding(sounding);
	sampled[voice & 7u].turn_position = REWOUND;
}

void sampled_note_off(uint8_t voice)
{
	SOUND_EVENT(voice);
	voice &= 7u;
	sampled[voice].stop = ((sampled[voice].position >> 11) | (RING_VALUES - 1u)) + 1u;
	sampled[voice].turn_position = REWOUND;
}

/* (as runtime/src/sound_layer.c's: the pages it counts are the original's) */
int sampled_stream(void)
{
	const uint8_t number = turn;

	if (schedule.to_turn > 0)
		return -1;
	do
		schedule.to_turn += (int32_t)SOUND_TURN_PERIOD;
	while (schedule.to_turn <= 0);
	if (sound->voices[number].flags >> 6 & 1u)
	{
		uint32_t position = (uint16_t)(sampled[number].turn_position + sampled[number].turn_pitch), pages = 0;

		if (position & 0x1000u)
		{
			pages = 4;
			position &= ~0x1800u;
		}
		else if (position & 0x800u)
		{
			pages = 2;
			position &= ~0x800u;
		}
		sampled[number].turn_position = (uint16_t)position;
		for (; pages; pages--)
			if (--sampled[number].pages == 0u)
			{
				SOUND_EVENT_NAMED("sample_end", number);
				return number;
			}
	}
	turn = (uint8_t)((number + 1u) % SAMPLED_VOICES);
	return -1;
}

/* a batch's time for those that sound: one let go is silent at its place */
static void sampled_move(void)
{
	for (uint32_t voice = 0; voice < SAMPLED_VOICES; voice++)
	{
		if (!sampled[voice].sounding || !sampled[voice].at)
			continue;
		sampled[voice].position += sampled[voice].pitch * BATCH_SAMPLES >> 1;
		if (sampled[voice].stop && sampled[voice].position >> 11 >= sampled[voice].stop)
		{
			sampled[voice].stop = 0;
			spu_volume(voice, 0, 0);
			sampled[voice].at = 0;
		}
	}
}

/* ---- the synthesizer's ---- */

/* 2^(-n / 64) in 15 bits */
static const uint16_t power_of_half[64] =
{
	32768, 32415, 32066, 31720, 31379, 31041, 30706, 30376, 30048, 29725, 29405, 29088,
	28774, 28464, 28158, 27855, 27554, 27258, 26964, 26674, 26386, 26102, 25821, 25543,
	25268, 24995, 24726, 24460, 24196, 23936, 23678, 23423, 23170, 22921, 22674, 22430,
	22188, 21949, 21713, 21479, 21247, 21019, 20792, 20568, 20347, 20127, 19911, 19696,
	19484, 19274, 19066, 18861, 18658, 18457, 18258, 18061, 17867, 17674, 17484, 17296,
	17109, 16925, 16743, 16562
};

/* the vibrato's depths as fractions of 65536 */
static const uint16_t vibrato_depths[8] = { 0, 129, 254, 379, 531, 758, 1517, 3034 };

enum { ATTACK, DECAY, SUSTAIN, RELEASE };

struct strike
{
	uint16_t pitch;
	uint8_t patch, attenuation, sides_and_depth;
};

static struct
{
	bool known, on, waits;    /* known: it has had a note */
	uint8_t stage;
	uint8_t rates[4];
	uint16_t sustain;
	uint8_t total_level;
	int32_t level;            /* the envelope, 8 bits of fraction */
	uint16_t gain;
	uint16_t left, right;     /* what the chip has */
	uint32_t rate;            /* what the chip has */
	const struct sound_ps1_zone *zone;
	uint16_t at;
	struct strike now, next;
} synth[SYNTHS];
static uint8_t queue[SYNTHS];    /* the voices whose note waits, the first first */
static uint32_t queue_count;
static uint32_t lfo;

static uint32_t frequency_of(uint32_t pitch)
{
	return (pitch & 0x7FFu) << (pitch >> 11 & 7u);
}

/* the frequency's octave and top bits, as the synthesizer takes them for its envelopes' speed */
static uint32_t key_code_of(uint32_t pitch)
{
	return (pitch >> 10 & 15u) << 1 | (0xFE80u >> (pitch >> 7 & 15u) & 1u);
}

static void synth_rate(uint32_t voice, int32_t wave)
{
	const uint32_t depth = vibrato_depths[synth[voice].now.sides_and_depth & 7u];
	uint32_t rate = frequency_of(synth[voice].now.pitch) * synth[voice].zone->rate >> 15;

	if (depth)
		rate += (uint32_t)((int32_t)(rate * depth >> 8) * wave >> 16);
	rate = rate > SPU_FASTEST ? SPU_FASTEST : rate;
	if (rate != synth[voice].rate)
	{
		synth[voice].rate = rate;
		spu_pitch(SAMPLED_VOICES + voice, rate);
	}
}

static void synth_volume(uint32_t voice)
{
	/* (the arcade's level is 7 bits: the sum wraps) */
	const uint32_t level = (uint32_t)synth[voice].level >> 8;
	const uint32_t attenuation = level + ((synth[voice].now.attenuation + synth[voice].total_level) & 0x7Fu) * 8u;
	uint32_t volume = 0, left, right;

	if (level < QUIET || synth[voice].on)
		volume = attenuation < 1024u ? (uint32_t)synth[voice].gain * power_of_half[attenuation & 63u] >> (15u + (attenuation >> 6)) : 0u;
	left = synth[voice].now.sides_and_depth & 0x80u ? volume : 0u;
	right = synth[voice].now.sides_and_depth & 0x40u ? volume : 0u;
	if (left != synth[voice].left || right != synth[voice].right)
	{
		synth[voice].left = (uint16_t)left;
		synth[voice].right = (uint16_t)right;
		spu_volume(SAMPLED_VOICES + voice, left, right);
	}
}

static void strike(uint32_t voice)
{
	const struct strike note = synth[voice].next;
	const struct sound_ps1_patch *patch = sound_ps1_patches, *const end = patch + SOUND_PS1_PATCHES;
	const struct sound_ps1_zone *zone;
	uint32_t scaling, rates[4];
	uint16_t at;
	bool other;

	synth[voice].waits = false;
	while (patch < end && patch->number != note.patch)
		patch++;
	sound_counts.notes++;
	zone = &sound_ps1_zones[patch < end ? patch->zone : 0u];
	while (patch < end && zone < &sound_ps1_zones[patch->zone + patch->zones - 1u] && frequency_of(note.pitch) > zone->highest)
		zone++;
	at = patch < end && places ? places[SOUND_PS1_SAMPLES + (uint32_t)(zone - sound_ps1_zones)] : 0u;
	if (!at)
	{
		note_missing(0x10000u | (uint32_t)note.patch << 8 | ((uint32_t)note.pitch >> 8 & 0xFFu));
		return;
	}
	if (!synth[voice].known)
		synth[voice].level = SILENT << 8;
	other = !synth[voice].known || at != synth[voice].at;
	synth[voice].known = true;
	synth[voice].now = note;
	synth[voice].zone = zone;
	synth[voice].at = at;
	synth[voice].gain = (uint16_t)(zone->gain * SOUND_PS1_SYNTH_GAIN >> 8);
	synth[voice].total_level = patch->envelope[0];

	/* the rates with the note's key scaling; the release's 4 bits are a rate of 5, with its lowest one set */
	scaling = key_code_of(note.pitch) >> (patch->envelope[6] ^ 3u);
	rates[ATTACK] = patch->envelope[1] * 2u;
	rates[DECAY] = patch->envelope[2] * 2u;
	rates[SUSTAIN] = patch->envelope[4] * 2u;
	rates[RELEASE] = patch->envelope[5] * 4u + 2u;
	for (uint32_t stage = 0; stage < 4u; stage++)
		synth[voice].rates[stage] = (uint8_t)(!rates[stage] ? 0u : rates[stage] + scaling < 63u ? rates[stage] + scaling : 63u);
	synth[voice].sustain = (uint16_t)((patch->envelope[3] | ((patch->envelope[3] + 1u) & 0x10u)) << 5);

	/* (a key already on is not struck again, as the arcade's; with another sound it has to be) */
	if (!synth[voice].on || other)
	{
		spu_start(SAMPLED_VOICES + voice, at);
		keys |= 1u << (SAMPLED_VOICES + voice);
	}
	if (!synth[voice].on)
	{
		synth[voice].on = true;
		synth[voice].stage = ATTACK;
		if (synth[voice].rates[ATTACK] >= 62u)
			synth[voice].level = 0;
	}
	synth[voice].rate = ~0u;
	synth_rate(voice, 0);
	synth_volume(voice);
}

static void strike_first(void)
{
	const uint32_t voice = queue[0];

	queue_count--;
	for (uint32_t i = 0; i < queue_count; i++)
		queue[i] = queue[i + 1u];
	strike(voice);
}

bool sound_strike_waits(void)
{
	return queue_count != 0u;
}

void sound_strike(void)
{
	if (queue_count)
		strike_first();
	keys_out();
}

/* a voice's envelope a batch on */
static void envelope_move(uint32_t voice)
{
	int32_t level = synth[voice].level;

	if (synth[voice].stage == ATTACK)
	{
		if (level > 0)
		{
			const uint32_t rate = synth[voice].rates[ATTACK];

			level = (int32_t)((uint32_t)level * sound_ps1_attacks[rate] >> 16) - sound_ps1_attack_ends[rate];
		}
		if (level > 0)
		{
			synth[voice].level = level;
			return;
		}
		synth[voice].stage = DECAY;
		synth[voice].level = 0;
		return;
	}
	if (level >= SILENT << 8)
		return;
	level += (int32_t)sound_ps1_decays[synth[voice].rates[synth[voice].stage]];
	if (synth[voice].stage == DECAY && level >= (int32_t)synth[voice].sustain << 8)
	{
		/* (what is left of the batch goes at the next rate; it is not worth working out) */
		synth[voice].stage = SUSTAIN;
		level = (int32_t)synth[voice].sustain << 8;
	}
	synth[voice].level = level < SILENT << 8 ? level : SILENT << 8;
}

static void envelopes(void)
{
	int32_t wave;

	sampled_move();
	/* the vibrato's triangle, -65536 to 65536 */
	lfo = (lfo + LFO_BATCH) & 0xFFFFu;
	wave = (int32_t)((lfo + 0x4000u) & 0xFFFFu);
	wave = (wave < 0x8000 ? wave - 0x4000 : 0xC000 - wave) * 4;
	for (uint32_t voice = 0; voice < SYNTHS; voice++)
	{
		if (!synth[voice].known || (!synth[voice].on && synth[voice].level >= QUIET << 8))
		{
			if (synth[voice].left | synth[voice].right)
				synth_volume(voice);
			continue;
		}
		envelope_move(voice);
		synth_volume(voice);
		if (synth[voice].now.sides_and_depth & 7u)
			synth_rate(voice, wave);
	}
	if (queue_count > sound_counts.strikes_most)
		sound_counts.strikes_most = queue_count;
	if (queue_count)
		strike_first();
}

static void keys_out(void)
{
	if (keys)
		spu_keys_on(keys);
	keys = 0;
}

/* (what a voice is told goes to the note it was asked for last, started or not) */
#define TOLD(voice) (synth[voice].waits ? &synth[voice].next : &synth[voice].now)

static bool synth_of(uint8_t *voice)
{
	*voice = (uint8_t)(*voice - SAMPLED_VOICES);
	return *voice < SYNTHS;
}

void synth_note_on(uint8_t voice, uint16_t pitch, uint8_t patch, uint8_t attenuation, uint8_t sides_and_depth)
{
	SOUND_EVENT(voice, pitch, patch, attenuation, sides_and_depth);
	if (!synth_of(&voice))
		return;
	synth[voice].next = (struct strike){ pitch, patch, attenuation, sides_and_depth };
	if (synth[voice].waits)
	{
		/* (the last in the line again) */
		for (uint32_t i = 0, to = 0; i < queue_count; i++)
			if (queue[i] != voice)
				queue[to++] = queue[i];
		queue_count--;
	}
	synth[voice].waits = true;
	queue[queue_count++] = voice;
}

void synth_retune(uint8_t voice, uint16_t pitch)
{
	SOUND_EVENT(voice, pitch);
	if (!synth_of(&voice))
		return;
	TOLD(voice)->pitch = pitch;
	if (!synth[voice].waits && synth[voice].known)
		synth_rate(voice, 0);
}

void synth_level(uint8_t voice, uint8_t patch, uint8_t attenuation)
{
	(void)patch;
	SOUND_EVENT(voice, patch, attenuation);
	if (synth_of(&voice))
		TOLD(voice)->attenuation = attenuation;
}

void synth_modulation(uint8_t voice, uint8_t sides_and_depth)
{
	SOUND_EVENT(voice, sides_and_depth);
	if (!synth_of(&voice))
		return;
	TOLD(voice)->sides_and_depth = sides_and_depth;
	if (!synth[voice].waits && synth[voice].known && !(sides_and_depth & 7u))
		synth_rate(voice, 0);
}

static void synth_off(uint8_t voice)
{
	if (synth[voice].waits)
	{
		/* (over before it started: its release is heard) */
		for (uint32_t i = 0, to = 0; i < queue_count; i++)
			if (queue[i] != voice)
				queue[to++] = queue[i];
		queue_count--;
		strike(voice);
	}
	synth[voice].on = false;
	synth[voice].stage = RELEASE;
}

void synth_note_off(uint8_t voice)
{
	SOUND_EVENT(voice);
	if (synth_of(&voice))
		synth_off(voice);
}

void synth_pedal_off(uint8_t voice)
{
	SOUND_EVENT(voice);
	if (synth_of(&voice))
		synth_off(voice);
}

/* ---- the layer as a whole ---- */

static void all_notes_off(void)
{
	for (uint8_t voice = 0; voice < SYNTHS; voice++)
		synth_off(voice);
}

void sound_layer_power_on(void)
{
	for (uint32_t voice = 0; voice < VOICES; voice++)
		spu_volume(voice, 0, 0);
	memset(sampled, 0, sizeof sampled);
	memset(synth, 0, sizeof synth);
	queue_count = lfo = keys = 0;
	turn = 0;
}

void sound_power_on(void)
{
	memset(&schedule, 0, sizeof schedule);
	sound_requests_clear();
	platform_sound_hold(0);
	sound_layer_power_on();
}

void sound_tick_connect(void)
{
	SOUND_EVENT_NONE();
}

void sound_layer_open(void)
{
	SOUND_EVENT_NONE();
	all_notes_off();
	sampled_sounding(0);
}

void sound_layer_silence(void)
{
	SOUND_EVENT_NONE();
	all_notes_off();
}

void sound_tick_start(void)
{
	SOUND_EVENT_NONE();
	schedule.to_turn = (int32_t)SOUND_TURN_PERIOD;
}

void sound_tick_taken(void)
{
}

/* ---- the sets ---- */

/* (a text of a byte, a long wait, the end: a playlist that goes round must not find it over at once) */
static const uint8_t no_song[7] = { 0xFF, 0x01, 1, 0, 0x7F, 0xFF, 0x2F };
static uint8_t no_songs[SOUND_SONGS][sizeof no_song];    /* (one each: it is known which one is waited for) */
static const uint8_t *song_places[SOUND_SONGS];
static const uint8_t *songs_from, *songs_to;
/* the players in a song as its set left: they go on in the new set's, from the same place */
static struct
{
	uint8_t song, flags;    /* song: 1 + its number, 0 none */
	uint32_t at;
} left[SEQUENCE_PLAYERS];

#define FIRST_EFFECT_CHANNEL 0xAu    /* the effects' channels, to 0xE; the music has the others */
#define LAST_EFFECT_CHANNEL  0xEu

void sound_music_ends(void)
{
	for (uint32_t number = 0; number < VOICES; number++)
	{
		const uint8_t channel = sound->voices[number].midi_channel;

		if (!sound->voices[number].flags || (channel >= FIRST_EFFECT_CHANNEL && channel <= LAST_EFFECT_CHANNEL))
			continue;
		if (number < SAMPLED_VOICES)
		{
			if (!sampled[number].stop)
				sampled[number].stop = ((sampled[number].position >> 11) | (RING_VALUES - 1u)) + 1u;
			continue;
		}
		if (synth[number - SAMPLED_VOICES].waits)
		{
			uint32_t to = 0;

			for (uint32_t i = 0; i < queue_count; i++)
				if (queue[i] != number - SAMPLED_VOICES)
					queue[to++] = queue[i];
			queue_count = to;
			synth[number - SAMPLED_VOICES].waits = false;
		}
		synth[number - SAMPLED_VOICES].on = false;
		synth[number - SAMPLED_VOICES].stage = RELEASE;
	}
}

void sound_places(const uint16_t *given)
{
	places = given;
}

void sound_songs(const uint32_t *given)
{
	for (uint32_t song = 0; song < SOUND_SONGS; song++)
		song_places[song] = sound_ps1_songs[song] ? sound_ps1_songs[song] : given && given[song] ? (const uint8_t *)(given + given[song]) : (const uint8_t *)memcpy(no_songs[song], no_song, sizeof no_song);
	songs = song_places;
	songs_from = (const uint8_t *)given;
	songs_to = songs_from + (given ? given[SOUND_SONGS] : 0u);
	for (uint32_t number = 0; number < SEQUENCE_PLAYERS; number++)
	{
		struct sequence_player *const player = &sound->sequence_players[number];

		if (!left[number].song)
			continue;
		/* (nothing else asked of the player since) */
		if (!player->flags && given && given[left[number].song - 1u])
		{
			player->position = song_places[left[number].song - 1u] + left[number].at;
			player->flags = left[number].flags;
		}
		else if (!player->flags)
		{
			sound_counts.songs_cut++;
			sound_music_ends();
		}
		left[number].song = 0;
	}
}

static bool lacks(uint32_t song, const uint8_t *position)
{
	return position >= no_songs[song] && position < no_songs[song] + sizeof no_song;
}

bool sound_song_lacks(void)
{
	for (uint32_t number = 0; number < SEQUENCE_PLAYERS; number++)
		for (uint32_t song = 0; song < SOUND_SONGS; song++)
			if ((sound->sequence_players[number].flags & 0x80u) && lacks(song, sound->sequence_players[number].position))
				return true;
	return false;
}

void sound_songs_start(void)
{
	for (uint32_t number = 0; number < SEQUENCE_PLAYERS; number++)
	{
		struct sequence_player *const player = &sound->sequence_players[number];

		for (uint32_t song = 0; song < SOUND_SONGS; song++)
			if (lacks(song, player->position) && song_places[song] != no_songs[song])
			{
				player->position = song_places[song];
				player->delta_time = 1;
				break;
			}
	}
}

static void song_leaves(uint32_t number)
{
	struct sequence_player *const player = &sound->sequence_players[number];
	const uint8_t *from = NULL;

	for (uint32_t song = 0; song < SOUND_SONGS; song++)
		if (song_places[song] >= songs_from && song_places[song] <= player->position && song_places[song] > from)
		{
			from = song_places[song];
			left[number].song = (uint8_t)(song + 1u);
		}
	left[number].at = (uint32_t)(player->position - from);
	left[number].flags = player->flags;
	player->flags = 0;
}

void sound_set_leaves(uint32_t common_end)
{
	sound_counts.set_batch = sound_counts.batches;
	for (uint32_t number = 0; number < SEQUENCE_PLAYERS; number++)
	{
		const struct sequence_player *const player = &sound->sequence_players[number];

		if ((player->flags & 0x80u) && player->position >= songs_from && player->position < songs_to)
			song_leaves(number);
	}
	for (uint32_t voice = 0; voice < SAMPLED_VOICES; voice++)
		if (sampled[voice].at * 8u >= common_end)
		{
			sampled[voice].at = 0;
			spu_volume(voice, 0, 0);
		}
	for (uint32_t voice = 0; voice < SYNTHS; voice++)
		if (synth[voice].at * 8u >= common_end)
		{
			synth[voice].at = 0;
			synth[voice].known = synth[voice].on = false;
			synth[voice].left = synth[voice].right = 0;
			spu_volume(SAMPLED_VOICES + voice, 0, 0);
		}
}
