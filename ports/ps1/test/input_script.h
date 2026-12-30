/*
 *    input_script.h: the controls of a test run as the PS1 plays them (tools/ps1/test/scripts.py writes the files)
 *
 *    license:BSD-3-Clause
 *    A file: "SSI1", the frames to run (4 bytes), the number of runs (4 bytes), then the runs, little endian.
 */
#ifndef PS1_INPUT_SCRIPT_H
#define PS1_INPUT_SCRIPT_H

#include <stdbool.h>
#include <stdint.h>

/* so many frames with the same controls; the event is for the first of them only */
struct input_run
{
	uint16_t frames;
	uint16_t buttons;       /* pressed: port E's 8 bits, then 1P's, 2P's and 3P's button */
	uint8_t actions;        /* the console's (console_actions.h), held */
	int8_t roll[6];         /* counts a frame: x, y of each player */
	uint8_t event;
	uint8_t argument[2];
};

enum
{
	INPUT_EVENT_NONE,
	INPUT_EVENT_SECTION_NEXT,
	INPUT_EVENT_SECTION_BEFORE,
	INPUT_EVENT_STAGE,      /* fades out and starts the stage after argument[0] cleared ones */
	INPUT_EVENT_HEAL        /* argument[0] of vitality for the players whose bit is in argument[1] */
};

/* false when the bytes are not such a file. They stay the caller's, and have to stay */
bool input_script_open(const uint8_t *bytes, uint32_t size);    /* the file's size */
uint32_t input_script_frames(void);
/* for a file longer than the memory it is read to: the next bytes it takes, and that these are now so many bytes further on */
const uint8_t *input_script_next(void);
void input_script_moved(int32_t bytes);
/* a clock frame's controls onto game_controls and to the console; call it once for each */
void input_script_frame(void);

#endif
