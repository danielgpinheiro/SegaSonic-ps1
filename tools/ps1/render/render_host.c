/*
 *    render_host.c: the PS1's renderer beside the game's own picture, on the host (segasonic_ps1_headless --ps1-render)
 *
 *    license:BSD-3-Clause
 *    --ps1-render DATA OUT [EVERY]: DATA is build/ps1pack. Each frame is drawn both ways; OUT gets 33 numbers a frame (render.py names
 *    them). --ps1-render-hashes PATH: a line every 32 frames: the frame, its picture's hash as the console's test build makes it,
 *    whether the display is on. --ps1-render-stream BLOCKS FIELDS: with room for so many blocks of sprites, read with so many fields of
 *    delay each time. --ps1-render-missing PATH: what the sets lack, a line each: the set, what it is, its number. --ps1-render-uses
 *    PATH: every sprite asked for: the set, its address | flags << 24, where on the stage's route
 *    (a bit each 2,048 steps), and which characters always played then (Sonic 1, Ray 2, Mighty 4). --ps1-render-at FRAME PATH writes both pictures of a frame (320 x 224, 15 bits, the game's then the PS1's).
 *    --ps1-sets SONGS: nothing drawn, only the sets' changes written in the sound's events (tools/ps1/sound/compare.py). SONGS is
 *    build/ps1pack/songs.txt, for the music to stop as the console's does when the new set lacks its song, or -.
 *    --ps1-render-census DATA: no picture and no GPU, for --ps1-branch: each way's PATH.N.missing is what the sets lack for it, as
 *    --ps1-render-missing, PATH.N.uses as --ps1-render-uses, and PATH.N.ev its sound events (tools/ps1/test/wander.py).
 */
#include "render_host.h"

#include "../../../ports/ps1/render/packets.h"
#include "../../../ports/ps1/render/render.h"
#include "../../../ports/ps1/render/store.h"
#include "gpu_model.h"
#include "game.h"
#include "console.h"
#include "game/port.h"
#include "sound/events_log.h"
#include "video/native.h"
#include "video/picture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#define WORDS  16384u
#define SHOTS  64

void console_songs_stop(uint32_t kept);    /* ports/ps1/sound/jingle.c (sound.h and game.h do not go together) */

static const char *data_path;
static bool only_sets;
static uint32_t songs_of_set[RENDER_SPRITE_SETS];    /* a bit each */
static FILE *output;
static void (*draw_shown)(void), (*sprites_out)(void);
static uint8_t *tiles[RENDER_SPRITE_SETS], *sprites[RENDER_SPRITE_SETS];
static uint32_t sprite_bytes[RENDER_SPRITE_SETS];
static uint32_t set = ~0u, picture, every = 1;
static struct { long frame; const char *path; } shots[SHOTS];
static int shot_count;
static bool census, census_on;    /* --ps1-render-census; within a way */

static const char *missing_path;
static FILE *hashes;
static uint32_t missing[4096][3], missing_count;

void render_missing(bool sprite, uint32_t which)
{
	const uint32_t of = sprite ? set : render_set();

	for (uint32_t i = 0; i < missing_count; i++)
		if (missing[i][0] == of && missing[i][1] == sprite && missing[i][2] == which)
			return;
	if (missing_count < 4096u)
	{
		missing[missing_count][0] = of;
		missing[missing_count][1] = sprite;
		missing[missing_count++][2] = which;
	}
}

/* what was asked for, by set and sprite: a bit for each 2,048 steps of the route it was asked for in, and the characters that
   played every time (all three in a demo, which does not say) */
static const char *uses_path;
static struct { uint32_t key, bins; uint8_t set, always; } uses[16384];

void render_used(uint32_t which)
{
	uint32_t at = (which * 2654435761u ^ set * 40503u) >> 18;

	while (uses[at].bins && (uses[at].key != which || uses[at].set != set))
		at = (at + 1u) & 16383u;
	if (!uses[at].bins)
		uses[at].always = 7;
	uses[at].key = which;
	uses[at].set = (uint8_t)set;
	uses[at].always &= render_characters();
	uses[at].bins |= 1u << (game->scroll_position >> 11);
}

static uint8_t *load(const char *format, uint32_t number, uint32_t *bytes)
{
	char name[1024];
	FILE *file;
	uint8_t *data;
	long size;

	snprintf(name, sizeof name, format, data_path, number);
	if (!(file = fopen(name, "rb")))
	{
		fprintf(stderr, "%s: cannot be read (make ps1-data)\n", name);
		exit(1);
	}
	fseek(file, 0, SEEK_END);
	size = ftell(file);
	rewind(file);
	data = malloc((size_t)size + 8u);
	if (fread(data, 1, (size_t)size, file) != (size_t)size)
		exit(1);
	fclose(file);
	if (bytes)
		*bytes = (uint32_t)size;
	return data;
}

void render_upload_now(const void *from, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
	gpu_upload(from, x, y, w, h);
}

/* --ps1-render-stream: only so many blocks of sprites fit, and a disc gives them: a frame of the game a field, 60 a second */
static uint32_t stream_slots, stream_seek, stream_left, stream_reads, stream_sectors;
static uint8_t *stream_memory;
static struct store_read stream_read;

static void stream_copy(void)
{
	for (uint32_t i = 0; i < stream_read.blocks; i++)
	{
		const uint32_t at = (stream_read.sector + i * STORE_SECTORS) * 2048u, left = sprite_bytes[set] - at;

		memcpy(stream_read.to[i], sprites[set] + at, left < STORE_BLOCK ? left : STORE_BLOCK);
	}
	stream_reads++;
	stream_sectors += stream_read.blocks * STORE_SECTORS;
	store_arrived();
}

static void set_open(void)
{
	const uint32_t blocks = store_blocks(sprites[set]), index = store_index_bytes(sprites[set]);

	stream_left = 0;
	if (!stream_slots || blocks * STORE_BLOCK + index <= stream_slots * STORE_BLOCK)
	{
		store_open(sprites[set], sprites[set] + index, blocks, true);
		return;
	}
	/* (the index takes its part of the room) */
	store_open(sprites[set], stream_memory, stream_slots - (index + STORE_BLOCK - 1u) / STORE_BLOCK, false);
	store_frame(0, render_route(), render_characters());
	while (store_next(&stream_read, STORE_READ, true))
		stream_copy();
}

static void stream_frame(void)
{
	/* (with nothing shown the console waits for the disc) */
	if (stream_slots && !video_state.settings.display_on)
	{
		if (stream_left)
			stream_copy();
		stream_left = 0;
		store_frame((uint32_t)game_frames(), render_route(), render_characters());
		while (store_next(&stream_read, STORE_READ, true))
			stream_copy();
		return;
	}
	if (stream_left && --stream_left == 0)
		stream_copy();
	if (stream_slots && !stream_left && store_next(&stream_read, 4u, false))
		stream_left = stream_seek + (stream_read.blocks * STORE_SECTORS * 2u + 4u) / 5u;    /* (150 sectors a second) */
}

static void set_load(void)
{
	static uint8_t work[8192], unpack_room[98304];
	static uint32_t packets[2u * WORDS];
	uint32_t words, unpack;

	if (!render_set_changes(set == ~0u))
		return;
	if (set == ~0u)
		render_sprites_all(load("%s/disc/SPR_ALL.BIN", 0, NULL));
	set = render_sprite_set();
	SOUND_EVENT_NAMED("set", render_set());
	if (!tiles[render_set()])
		tiles[render_set()] = load("%s/tiles_%02x.bin", render_set(), NULL);
	if (!sprites[set])
	{
		sprites[set] = load("%s/disc/SPR_%02X.BIN", set, &sprite_bytes[set]);
	}
	/* (as the console has it: ports/ps1/platform/gpu.cpp) */
	render_memory_needs(render_set(), &words, &unpack);
	render_memory(packets, words, unpack_room, unpack);
	render_tiles_set(tiles[render_set()], work);
	set_open();
}

static uint32_t apart(int a, int b)
{
	return (uint32_t)(a > b ? a - b : b - a);
}

static void on_shown(void)
{
	static uint16_t both[2][RENDER_HEIGHT][RENDER_WIDTH];
	const struct render_counts before = render_counts;
	const struct render_made *made;
	struct gpu_cost cost;
	uint32_t row[33] = { 0 }, uploaded = 0;
	int width;
	const uint32_t *pixels;

	draw_shown();
	set_load();
	stream_frame();
	render_picture((int)picture, console_bitmap_hidden());
	made = render_taken();
	for (uint32_t i = 0; i < made->upload_count; i++)
	{
		const struct render_upload *up = &made->uploads[i];

		gpu_upload(up->from, up->x, up->y, up->w, up->h);
		uploaded += up->w * up->h * 2u;
	}
	gpu_run(render_packets, made->list, &cost);
	pixels = picture_frame(&width);
	for (int y = 0; y < RENDER_HEIGHT; y++)
		for (int x = 0; x < RENDER_WIDTH; x++)
		{
			const uint32_t from = pixels[y * PICTURE_MAX_WIDTH + x];
			const int red = from >> 19 & 31, green = from >> 11 & 31, blue = from >> 3 & 31;
			const uint32_t now = gpu_vram[(picture ? RENDER_PICTURE_Y : 0) + y][x];
			const uint32_t far = apart(red, now & 31) + apart(green, now >> 5 & 31) + apart(blue, now >> 10 & 31);

			row[2] += far != 0;
			row[3] += far > 6u;
			row[4] += far;
			both[0][y][x] = (uint16_t)(red | green << 5 | blue << 10);
			both[1][y][x] = now & 0x7FFFu;
		}
	row[0] = (uint32_t)game_frames();
	row[1] = set;
	row[5] = cost.ticks;
	row[6] = cost.pixels;
	row[7] = cost.packets;
	row[8] = made->words;
	row[9] = cost.longest;
	row[10] = cost.rects;
	row[11] = cost.quads;
	row[12] = cost.wrong;
	row[13] = uploaded;
	row[14] = made->upload_count;
	row[15] = render_counts.sprites_late - before.sprites_late;
	row[16] = render_counts.sprites_missing - before.sprites_missing;
	row[17] = render_counts.tiles_missing - before.tiles_missing;
	row[18] = render_counts.sprites_loaded - before.sprites_loaded;
	row[19] = render_counts.bytes_unpacked - before.bytes_unpacked;
	row[20] = render_counts.evicted - before.evicted;
	row[21] = render_counts.packets_full + render_counts.uploads_full + render_counts.list_full + render_counts.clips_full + render_counts.regions_full;
	row[22] = render_counts.cache_full - before.cache_full;
	row[23] = render_counts.flipped_screen - before.flipped_screen;
	row[24] = render_counts.wide - before.wide;
	row[25] = render_counts.indirect + render_counts.from_ram + render_counts.shadows + render_counts.outside;
	row[26] = render_counts.plane_flipped - before.plane_flipped;
	row[27] = render_counts.shifted_8bpp - before.shifted_8bpp;
	row[32] = render_counts.strays - before.strays;
	row[28] = render_counts.palette_clash - before.palette_clash + render_counts.blend_clash - before.blend_clash;
	row[29] = video_state.mixer.blending.on ? video_state.mixer.blending.factor + 1u : 0u;
	row[30] = cost.blended;
	row[31] = game->system_mode;
	if (row[0] % every == 0)
		fwrite(row, sizeof row, 1, output);
	for (int i = 0; i < shot_count; i++)
		if (shots[i].frame == (long)row[0])
		{
			FILE *file = fopen(shots[i].path, "wb");

			if (file)
			{
				fwrite(both, sizeof both, 1, file);
				fwrite(gpu_vram, sizeof gpu_vram, 1, file);
				fclose(file);
			}
		}
	/* (as ports/ps1/platform/gpu.cpp's gpuPictureHash) */
	if (hashes && row[0] % 32u == 0u)
	{
		uint32_t hash = 0x811C9DC5u;

		for (int y = 0; y < RENDER_HEIGHT; y++)
			for (int x = 0; x < RENDER_WIDTH; x += 2)
				hash = (hash ^ (both[1][y][x] | (uint32_t)both[1][y][x + 1] << 16)) * 0x01000193u;
		fprintf(hashes, "%u %08x %u\n", (unsigned)row[0], (unsigned)hash, (unsigned)video_state.settings.display_on);
	}
	picture ^= 1u;
}

static void on_sprites_due(void)
{
	if (sprites_out)
		sprites_out();
	if (output || census_on)
		render_sprites_due();
}

static void on_shown_sets(void)
{
	if (render_set_changes(set == ~0u))
	{
		set = render_sprite_set();
		SOUND_EVENT_NAMED("set", render_set());
		console_songs_stop(songs_of_set[render_set()]);
	}
}

static void on_census(void)
{
	if (!census_on)
		return;
	set_load();
	render_picture((int)picture, console_bitmap_hidden());
	render_taken();
	picture ^= 1u;
}

void render_host_branch(const char *path)
{
	static char name[1024], used[1024];

	if (!census)
		return;
	census_on = true;
	snprintf(name, sizeof name, "%s.ev", path);
	sound_log_open(name);
	snprintf(name, sizeof name, "%s.missing", path);
	missing_path = name;
	snprintf(used, sizeof used, "%s.uses", path);
	uses_path = used;
}

int render_host_option(int argc, char **argv, int *index)
{
	if (strcmp(argv[*index], "--ps1-render") == 0 && *index + 2 < argc)
	{
		data_path = argv[*index + 1];
		if (!(output = fopen(argv[*index + 2], "wb")))
			return -1;
		*index += 2;
		return 1;
	}
	if (strcmp(argv[*index], "--ps1-render-census") == 0 && *index + 1 < argc)
	{
		data_path = argv[++*index];
		census = true;
		return 1;
	}
	if (strcmp(argv[*index], "--ps1-sets") == 0)
	{
		FILE *const file = *index + 1 < argc ? fopen(argv[*index + 1], "r") : NULL;
		char line[256];

		only_sets = true;
		memset(songs_of_set, -1, sizeof songs_of_set);
		if (++*index >= argc || (!file && strcmp(argv[*index], "-") != 0))
			return -1;
		while (file && fgets(line, sizeof line, file))
		{
			const unsigned long number = strtoul(strtok(line, " \n"), NULL, 10);

			songs_of_set[number] = 0;
			for (const char *song = strtok(NULL, " \n"); song; song = strtok(NULL, " \n"))
				songs_of_set[number] |= 1u << strtoul(song, NULL, 10);
		}
		if (file)
			fclose(file);
		return 1;
	}
	if (strcmp(argv[*index], "--ps1-render-missing") == 0 && *index + 1 < argc)
	{
		missing_path = argv[++*index];
		return 1;
	}
	if (strcmp(argv[*index], "--ps1-render-uses") == 0 && *index + 1 < argc)
	{
		uses_path = argv[++*index];
		return 1;
	}
	if (strcmp(argv[*index], "--ps1-render-stream") == 0 && *index + 2 < argc)
	{
		stream_slots = (uint32_t)atoi(argv[*index + 1]);
		stream_seek = (uint32_t)atoi(argv[*index + 2]);
		stream_memory = malloc(stream_slots * STORE_BLOCK);
		*index += 2;
		return 1;
	}
	if (strcmp(argv[*index], "--ps1-render-hashes") == 0 && *index + 1 < argc)
	{
		if (!(hashes = fopen(argv[++*index], "w")))
			return -1;
		return 1;
	}
	if (strcmp(argv[*index], "--ps1-render-at") == 0 && *index + 2 < argc && shot_count < SHOTS)
	{
		shots[shot_count].frame = atol(argv[*index + 1]);
		shots[shot_count++].path = argv[*index + 2];
		*index += 2;
		return 1;
	}
	return 0;
}

bool render_host_wants_picture(void)
{
	return output != NULL;
}

void render_host_start(void)
{
	if (only_sets)
		game_hooks.frame_shown = on_shown_sets;
	if (census)
	{
		sprites_out = game_hooks.sprites_due;
		game_hooks.frame_shown = on_census;
		game_hooks.sprites_due = on_sprites_due;
		render_power_on();
	}
	if (!output)
		return;
	draw_shown = game_hooks.frame_shown;
	sprites_out = game_hooks.sprites_due;
	game_hooks.frame_shown = on_shown;
	game_hooks.sprites_due = on_sprites_due;
	render_power_on();
}

void render_host_end(void)
{
	if (output)
		fclose(output);
	if (stream_slots)
		fprintf(stderr, "stream: %u reads, %u sectors\n", (unsigned)stream_reads, (unsigned)stream_sectors);
	if (hashes)
		fclose(hashes);
	if (missing_path)
	{
		FILE *file = fopen(missing_path, "w");

		for (uint32_t i = 0; file && i < missing_count; i++)
			fprintf(file, "%02X %s %07X\n", (unsigned)missing[i][0], missing[i][1] ? "sprite" : "tile", (unsigned)missing[i][2]);
		if (file)
			fclose(file);
	}
	if (uses_path)
	{
		FILE *file = fopen(uses_path, "w");

		for (uint32_t i = 0; file && i < 16384u; i++)
			if (uses[i].bins)
				fprintf(file, "%02X %07X %08X %u\n", (unsigned)uses[i].set, (unsigned)uses[i].key, (unsigned)uses[i].bins, (unsigned)uses[i].always);
		if (file)
			fclose(file);
	}
}
