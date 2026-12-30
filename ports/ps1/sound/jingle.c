/*
 *    jingle.c: console_midi_message (console/jingle.h) on the PS1, in the place of console/jingle.c
 *
 *    license:BSD-3-Clause
 *    The same message, but the sound program may run between any two instructions of the game's here: it is held off meanwhile. On
 *    the host each message goes in the log of the sound's events, for tools/ps1/sound/sound_host.c to play it again.
 */
#include "sound.h"

#include "jingle.h"

#ifndef __mips__
#include "game/data.h"
#include "sound/events_log.h"

void console_songs_stop(uint32_t kept);

/* the players in a song that is not one of 'kept' (a bit each) stop, as layer.c's sound_set_leaves has them */
void console_songs_stop(uint32_t kept)
{
	for (struct sequence_player *player = sound->sequence_players; player < sound->sequence_players + SEQUENCE_PLAYERS; player++)
	{
		const uint8_t *from = game_sound + 0xFFFFu;    /* (the short ones, always there, are below) */
		uint32_t in = 32;

		for (uint32_t song = 0; song < 18u; song++)
			if (songs[song] <= player->position && songs[song] > from)
			{
				from = songs[song];
				in = song;
			}
		if ((player->flags & 0x80u) && in < 32u && !(kept >> in & 1u))
			player->flags = 0;
	}
}
#endif

void console_midi_message(uint8_t status, uint8_t first, uint8_t second, int bytes)
{
	const uint8_t message[3] = { status, first, second };
#ifdef __mips__
	uint32_t before;

	__asm__ volatile("mfc0 %0, $12\n\tnop\n\tsrl $1, %0, 1\n\tsll $1, $1, 1\n\tmtc0 $1, $12\n\tnop\n\tnop" : "=r"(before) : : "$1", "memory");
#else
	SOUND_EVENT_NAMED("midi", (unsigned)bytes, status, first, second);
#endif
	for (int i = 0; i < bytes; i++)
		sound->midi_queue[sound->midi_queue_write++] = message[i];
	sound->midi_queue_count++;
#ifdef __mips__
	__asm__ volatile("mtc0 %0, $12\n\tnop\n\tnop" : : "r"(before) : "memory");
#endif
}
