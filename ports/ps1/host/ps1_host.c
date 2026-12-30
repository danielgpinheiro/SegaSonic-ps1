/*
 *    ps1_host.c: ps1_host.h
 *
 *    license:BSD-3-Clause
 */
#include "ps1_host.h"

#include "console.h"
#include "../test/input_script.h"
#include "../test/state_compact.h"
#include "game/data.h"
#include "game/port.h"
#include "game.h"
#include "video/frame.h"
#include "video/native.h"
#include "video/picture.h"
#ifdef SEGASONIC_PS1
#include "../../../tools/ps1/render/render_host.h"
#endif

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static bool playing;
static FILE *hashes, *progress;
static uint32_t controls_given, branch_frame, branch_count, branch_left;
static const char *branch_path;
static long explain_frame = -1;
static const char *explain_path;
static const char *graphics_path;
static void (*draw_shown)(void), (*sprites_out)(void);

#define SPRITES_MOST 2048
static struct video_sprite_draw lists[2][SPRITES_MOST];    /* the list that went out last and the one before: the one shown */
static int counts[2], newest;

static void take_sprite(const struct video_sprite_draw *sprite, void *context)
{
	(void)context;
	if (counts[newest] < SPRITES_MOST)
		lists[newest][counts[newest]++] = *sprite;
}

static void on_sprites_out(void)
{
	sprites_out();
	newest ^= 1;
	counts[newest] = 0;
	video_sprite_list_draws(GAME_SPRITES_SIZE >> 22, take_sprite, NULL);
}

static void explain(void)
{
	static const int switches[][2] = { { VIDEO_LAYER_TEXT, VIDEO_MIX_TEXT }, { 0, VIDEO_MIX_PLANE_0 }, { 1, VIDEO_MIX_PLANE_1 },
		{ 2, VIDEO_MIX_PLANE_2 }, { 3, VIDEO_MIX_PLANE_3 }, { VIDEO_LAYER_BITMAP, VIDEO_MIX_BITMAP },
		{ -1, VIDEO_MIX_SPRITES } };
	static uint32_t whole[PICTURE_HEIGHT][PICTURE_MAX_WIDTH];
	static uint8_t made_of[PICTURE_HEIGHT][320];
	const uint32_t *pixels = picture_frame(NULL);
	FILE *output = fopen(explain_path, "wb");

	if (!output)
		return;
	memset(made_of, 0, sizeof made_of);
	memcpy(whole, pixels, sizeof whole);
	for (size_t index = 0; index < sizeof switches / sizeof switches[0]; index++)
	{
		const bool planes = switches[index][0] >= 0;
		bool *const hidden = &video_state.settings.layer[planes ? switches[index][0] : 0].hidden;
		const bool before = *hidden;

		if (planes)
			*hidden = true;
		else
			picture_leave_out_sprites(true);
		draw_shown();
		*hidden = before;
		picture_leave_out_sprites(false);
		for (int y = 0; y < PICTURE_HEIGHT; y++)
			for (int x = 0; x < 320; x++)
				if (pixels[y * PICTURE_MAX_WIDTH + x] != whole[y][x])
					made_of[y][x] |= (uint8_t)(1u << switches[index][1]);
	}
	draw_shown();
	fwrite(made_of, 1, sizeof made_of, output);
	for (int index = 0; index < counts[newest ^ 1]; index++)
	{
		const struct video_sprite_draw *sprite = &lists[newest ^ 1][index];

		if (sprite->visible)
			fprintf(output, "%d x %d %d y %d %d graphics %u:%06x size %dx%d bits %d color %04x zoom %05x %05x inside %d %d %d %d\n", index,
				sprite->x, sprite->x_end, sprite->y, sprite->y_end, (unsigned)sprite->bank, (unsigned)sprite->address,
				sprite->source_width * (sprite->bits8 ? 4 : 8), sprite->source_height, sprite->bits8 ? 8 : 4, (unsigned)sprite->color,
				(unsigned)sprite->x_zoom, (unsigned)sprite->y_zoom, sprite->inside.left, sprite->inside.right, sprite->inside.top,
				sprite->inside.bottom);
	}
	fclose(output);
}

static void on_shown(void)
{
	draw_shown();
	if (explain_frame == (long)game_frames())
		explain();
}

static void write_graphics(void)
{
	FILE *output = fopen(graphics_path, "wb");

	if (!output || fwrite(game_tiles, 1, GAME_TILES_SIZE, output) != GAME_TILES_SIZE
		|| fwrite(game_sprites, 1, GAME_SPRITES_SIZE, output) != GAME_SPRITES_SIZE)
	{
		fprintf(stderr, "%s: cannot be written\n", graphics_path);
		exit(1);
	}
	fclose(output);
	exit(0);
}

void ps1_host_start(void)
{
	/* (the English lines are in the sprites already: console_run_start) */
#ifndef SEGASONIC_PS1
	console_window_settings.stick_dead_zone = 30;    /* (the reference shows OPTIONS > TRACKBALL as the PS1 has it: DEAD_ZONE_AT_FIRST) */
#endif
	if (graphics_path)
		write_graphics();
#ifdef SEGASONIC_PS1
	render_host_start();
#endif
	if (!explain_path)
		return;
	draw_shown = game_hooks.frame_shown;
	sprites_out = game_hooks.sprites_due;
	if (!draw_shown || !sprites_out)
	{
		fprintf(stderr, "--ps1-explain needs --video-hashes or --video-dump\n");
		exit(1);
	}
	game_hooks.frame_shown = on_shown;
	game_hooks.sprites_due = on_sprites_out;
}

static bool open_input(const char *path)
{
	FILE *input = fopen(path, "rb");
	uint8_t *bytes;
	long size;

	if (!input)
		return false;
	fseek(input, 0, SEEK_END);
	size = ftell(input);
	rewind(input);
	bytes = (uint8_t *)malloc((size_t)size + 1u);    /* (kept for the run) */
	playing = bytes && fread(bytes, 1, (size_t)size, input) == (size_t)size && input_script_open(bytes, (uint32_t)size);
	fclose(input);
	return playing;
}

int ps1_host_option(int argc, char **argv, int *index)
{
	const char *option = argv[*index], *value = *index + 1 < argc ? argv[*index + 1] : NULL;

	if (value && strcmp(option, "--ps1-input") == 0)
	{
		if (!open_input(value))
		{
			fprintf(stderr, "%s: not an input file\n", value);
			return -1;
		}
	}
	else if (value && strcmp(option, "--ps1-hashes") == 0)
	{
		if (!(hashes = fopen(value, "w")))
			return -1;
	}
	else if (value && strcmp(option, "--ps1-progress") == 0)
	{
		if (!(progress = fopen(value, "wb")))
			return -1;
	}
	else if (value && strcmp(option, "--ps1-branch") == 0 && *index + 3 < argc)
	{
		branch_frame = (uint32_t)atol(value);
		branch_path = argv[++*index + 1];
		branch_count = (uint32_t)atol(argv[++*index + 1]);
	}
	else if (value && strcmp(option, "--ps1-graphics") == 0)
		graphics_path = value;
	else if (value && strcmp(option, "--ps1-explain") == 0 && *index + 2 < argc)
	{
		explain_frame = atol(value);
		explain_path = argv[++*index + 1];
	}
	else
#ifdef SEGASONIC_PS1
		return render_host_option(argc, argv, index);
#else
		return 0;
#endif
	++*index;
	return 1;
}

bool ps1_host_wants_picture(void)
{
#ifdef SEGASONIC_PS1
	return render_host_wants_picture();
#else
	return false;
#endif
}

uint32_t ps1_host_frames(void)
{
	return playing ? input_script_frames() : 0u;
}

/* --ps1-branch: from this frame on so many ways, a process each: PATH.N is what it plays, PATH.N.rows its last frame's progress */
static void branch(void)
{
	fflush(NULL);
	for (uint32_t number = 0; number < branch_count; number++)
		if (fork() == 0)
		{
			char path[1024];

			snprintf(path, sizeof path, "%s.%" PRIu32, branch_path, number);
			if (!open_input(path))
				_exit(1);
			branch_left = input_script_frames();
#ifdef SEGASONIC_PS1
			render_host_branch(path);
#endif
			snprintf(path, sizeof path, "%s.%" PRIu32 ".rows", branch_path, number);
			if (!(progress = fopen(path, "wb")))
				_exit(1);
			return;
		}
	while (wait(NULL) > 0)
		;
	_exit(0);
}

bool ps1_host_controls(void)
{
	if (branch_path && !branch_left && controls_given++ == branch_frame)
		branch();
	if (playing)
		input_script_frame();
	return playing;
}

void ps1_host_frame_done(void)
{
	uint32_t parts[COMPACT_PARTS], hash;

	if (progress)
	{
		const struct object *const one = &game->objects[127];
		const int32_t row[12] = { game->cleared_stages, game->system_mode, game->game_mode, game->scroll_position, one->health, one->x_int, one->y_int,
			game->players_finished[0], game->goal_unlocked, (int32_t)(uint16_t)game->scroll_end, game->objects[126].health, game->objects[125].health };

		if (!branch_left || --branch_left == 0u)
		{
			fwrite(row, sizeof row, 1, progress);
			if (branch_path)
			{
#ifdef SEGASONIC_PS1
				render_host_end();
#endif
				fflush(NULL);
				_exit(0);
			}
		}
	}
	if (!hashes)
		return;
	hash = state_compact_hash(parts);
	fprintf(hashes, "%08" PRIx32 " %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n", hash, parts[COMPACT_OBJECTS],
		parts[COMPACT_PLAYERS], parts[COMPACT_REST]);
}

void ps1_host_end(void)
{
	if (progress)
		fclose(progress);
	if (hashes)
		fclose(hashes);
#ifdef SEGASONIC_PS1
	render_host_end();
#endif
}

#ifdef SEGASONIC_PS1
void (*console_draw_picture)(void) = picture_draw_frame;

/* console.c's own without WIDE */
void console_draw_frame(void)
{
	bool *const hidden = &video_state.settings.layer[VIDEO_LAYER_BITMAP].hidden;
	const bool hide = console_bitmap_hidden();

	if (hide)
		*hidden = true;
	console_draw_picture();
	if (hide)
		*hidden = false;
}
#endif
